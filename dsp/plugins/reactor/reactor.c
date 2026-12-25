/* Qennel macOS adaptation 2026-12-25: audio only, local host inputs. */
/* Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
/* "reactor": four sine "rods" in a feedback loop. HEAT pushes the loop and COOLING calms it. Each voice keeps a core
 * temperature; past critical the loop gain and the overdrive jump, still in tune with the note (every rod runs at a
 * whole-number multiple of it). Design: OP1-Emulator docs/reactor-design-2026-11-03.md.
 * blue   (knob 0) COOLING: lowpass in the feedback path (12 kHz .. 300 Hz, log) and how fast the core cools
 * green  (knob 1) RADIATION: noise in the loop, and Geiger clicks on the output whose rate rises with temperature
 * white  (knob 2) RODS: rods 2, 3 and 4 (ratios 2, 3, 5) come out one after another over the knob's travel
 * red    (knob 3) HEAT: feedback gain, the overdrive (drive, asymmetry, a darker tone) and the core's heat source
 * Chain: rod 4 -> rod 3 -> rod 2 -> rod 1 (phase modulation, each scaled by its rod level); rod 1's output goes back
 * through the coolant lowpass into every pulled rod's phase. Integers only, no per-sample division.
 * The sample loop is reactor_dsp.h's rx_block_c, and on the Blackfin reactor_kernel.S's rx_block (the same samples).
 * Rate (2026-11-03): a voice call is 128 samples at 88.2 kHz = 1.451 ms (689.06 calls/s). The design is the Mac
 * model's (reactor_demo.c, which ran this code at 44.1 kHz and 2.9 ms calls), so every time and Hz below is that
 * model's, re-derived for 88.2 kHz: per-sample poles are the model's taken in two steps, per-call steps are halved,
 * call counts doubled. */
#include "rx_host.h"
#include "reactor_dsp.h"
#include "reactor_sin.h"



#define T_ONE     65536                   /* temperature Q16: 1.0 = critical */
#define T_LEAVE   52429                   /* leaves critical below 0.8 (hysteresis) */
#define T_MAX     (4 * T_ONE)
#define BOOST_ONE 4096                    /* Q12 */
#ifndef BOOST_CRIT
#define BOOST_CRIT 5734                   /* 1.4x loop gain while critical (2.5x ran the loop into noise) */
#endif
#ifndef LOOP_M
#define LOOP_M    1565                    /* loop phase gain at full HEAT: 1.2 rad */
#endif
#define HELD_FULL 2752                    /* calls to full hold creep, 4.0 s */

typedef struct {
    rx_run   run;          /* the sample loop's state and this block's constants */
    int32_t  temp;         /* core temperature, Q16 */
    int32_t  boost;        /* critical boost, Q12, glides to its target */
    int32_t  rl[3];        /* smoothed levels of rods 2..4, Q15 */
    int32_t  inc0, ks0;    /* cached: the index scale for this pitch */
    int32_t  mean;         /* mean click interval (samples at 88.2 kHz), refreshed every 16 calls */
    uint32_t last;         /* rx_blocks at this voice's last render (the screen: is it sounding) */
    uint16_t held;         /* calls since note on, saturating */
    uint8_t  crit, gate;
    /* the living core and the runaway (2026-11-04) */
    uint8_t  crit0;        /* crit at the last call: the flare starts on the change */
    uint32_t frng;         /* per-call LCG for the flux */
    int16_t  w[4], wt[4];  /* flux: smoothed random walks and their targets, Q15 */
    uint32_t bph;          /* breathing phase */
    int32_t  flare;        /* Q15, 1 on going critical, tau 0.5 s */
    int32_t  strike;       /* Q15, velocity squared at note on, tau 120 ms */
    int32_t  sub;          /* the runaway rod's index (before the pitch scale), glides */
    int32_t  sag;          /* the pitch sag, Q15 of the pitch step (negative), glides */
} rx_voice;
static rx_voice voices[OP1_VOICES];
/* The pitch steps this call, two octaves down (2026-11-12, owner: too bright otherwise): OP1_PITCH_INC >> 2, copied
 * once a call so the kernel and the C loop read the new pitch unchanged (calls render one after another). */
#ifndef RX_OCT_SHIFT
#define RX_OCT_SHIFT 2
#endif
static int32_t rx_inc[OP1_BLOCK];
static volatile uint32_t rx_blocks;    /* voice renders so far */

/* the tone lowpass at 88.2 kHz for the model's 44.1 kHz coefficient a = 20000 + 512 i: 32768 - sqrt((32768 - a) 32768), the
 * same cutoff in Hz (two steps of this pole are one of the model's) */
static const int16_t TONE88[21] = { 12314, 12728, 13151, 13583, 14026, 14479, 14943, 15420, 15911, 16416, 16937, 17476, 18035, 18616, 19222, 19856, 20523, 21228, 21979, 22787, 23666 };
/* one-pole coefficient (Q15) for 12 kHz * (300/12000)^(i/16), i = 0..16: 32768 (1 - exp(-2 pi f / 88200)) */
static const int16_t LP[17] = { 18830, 16148, 13654, 11411, 9443, 7752, 6322, 5129, 4143, 3335, 2677, 2144, 1715,
                                1369, 1092, 870, 693 };
/* 256 * -ln((i + 0.5) / 16): exponential click intervals (mean ~ 1.0) */
static const int16_t NLN[16] = { 887, 606, 475, 389, 325, 273, 231, 194, 162, 133, 108, 85, 63, 43, 25, 8 };

static inline int32_t clampi(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : x > hi ? hi : x; }
/* hold creep, Q14 1.0 .. 1.25 over HELD_FULL calls (4 s) */
static inline int32_t rx_creep(uint32_t held) { return 16384 + (held >= HELD_FULL ? 4096 : (int32_t)(held * 3) >> 1); }

/* rod levels from RODS: rod 2 over the first third of the travel, then rod 3, then rod 4 */
static void rod_targets(int32_t rods, int32_t t[3])
{
    const int32_t x = rods * 3;
    for (int i = 0; i < 3; i++) t[i] = clampi(x - i * 32767, 0, 32767);
}

static void note_on(void *self, const int16_t *q)
{
    rx_voice *v = &voices[op1_voice_index(self)];
    const uint32_t rng = v->run.rng ? v->run.rng : 0x9E3779B9u + (uint32_t)op1_voice_index(self) * 0x85EBCA6Bu;
    static const rx_voice z;
    *v = z;
    v->run.rng = (rng * 1664525u) | 1u;                                   /* odd: the LCG's full period */
    v->run.tab = rx_sin;
    for (int i = 0; i < 16; i++) v->run.nln[i] = NLN[i];
    v->run.next = RX_NO_CLICK;
    v->mean = RX_NO_CLICK;
    v->boost = BOOST_ONE;
    rod_targets(clampi(q[2], 0, 32767), v->rl);
    v->gate = 1;
    v->frng = rng * 22695477u + 1u;
    { const int32_t vg = op1_voice_vel_gain(self); v->strike = (vg * vg) >> 15; }   /* velocity squared */
}

static void note_off(void *self) { voices[op1_voice_index(self)].gate = 0; }

static void render(void *self, int16_t *out, const int16_t *q)
{
    rx_voice *v = &voices[op1_voice_index(self)];
    const int32_t *inc = rx_inc;
    rx_run *r = &v->run;
    { const int32_t *key = OP1_PITCH_INC; for (int i = 0; i < OP1_BLOCK; i++) rx_inc[i] = key[i] >> RX_OCT_SHIFT; }
    const int32_t cool = clampi(q[0], 0, 32767), rad = clampi(q[1], 0, 32767);
    const int32_t rods = clampi(q[2], 0, 32767), heat = clampi(q[3], 0, 32767);
    const int32_t vel = op1_voice_vel_gain(self);

    /* ---- core temperature (once per block) ---- */
    if (v->held == 0) v->temp = (vel * 16384) >> 15;                      /* a hard key press starts warmer */
    {
        const int32_t fuel  = 18022 + ((rods * 14745) >> 15);             /* 0.55 .. 1.0 with the rods pulled */
        const int32_t velf  = 26214 + ((vel * 6553) >> 15);               /* 0.8 .. 1.0 */
        const int32_t creep = rx_creep(v->held);                          /* Q14 1.0 .. 1.25 held */
        int32_t h = heat << 1;                                            /* Q16 */
        h = (h * fuel) >> 15; h = (h * velf) >> 15; h = (h * creep) >> 14;
        const int32_t c = 9830 + ((cool * 55705) >> 15);                  /* 0.15 .. 1.0, Q16 */
        const int32_t loss = ((c >> 4) * (v->temp >> 4)) >> 8;
        v->temp = clampi(v->temp + (((h - loss) * 5 + 512) >> 10), 0, T_MAX);   /* tau = 0.3 s (cool) .. 2 s (hot): 5/1024 a call, rounded */
    }
    if (!v->crit && v->temp > T_ONE) v->crit = 1;
    else if (v->crit && v->temp < T_LEAVE) v->crit = 0;
    {                                                                     /* glide about 45 ms: the model's 1/16 of 2.9 ms is 65/2048 of 1.45 ms */
        const int32_t d = (v->crit ? BOOST_CRIT : BOOST_ONE) - v->boost;   /* (rounded up going up, so it arrives) */
        v->boost += (d > 0 ? d * 65 + 2047 : d * 65) >> 11;
    }
    v->held = v->held < 65535 ? v->held + 1 : 65520;   /* saturates in 65520..65535, so (held & 15) still cycles */
    v->last = ++rx_blocks;

    /* ---- loop settings (once per block) ---- */
    int32_t rt[3]; rod_targets(rods, rt);
    for (int i = 0; i < 3; i++) v->rl[i] += ((rt[i] - v->rl[i]) * 137) >> 10;   /* about 10 ms: the model's 1/4 of 2.9 ms is 137/1024 of 1.45 ms */
    if (inc[0] != v->inc0) {                                              /* tame the index above ~1 kHz of sounding pitch (aliasing) */
        v->inc0 = inc[0];                                                 /* (inc is the lowered pitch: sag and taming follow what is heard) */
        v->ks0 = inc[0] > 50000000 ? 50000000 / (inc[0] >> 12) : 4096;     /* 2^32 * 1027 Hz / 88200 */
    }
    int32_t ks = v->ks0;
    const int32_t boost = v->boost;
    const int32_t ib = BOOST_ONE + (boost - BOOST_ONE) * 2 / 3;           /* rods' index: 1.27x while critical */
    ks = (ks * (2867 + ((clampi(v->temp, 0, T_ONE) * 1229) >> 16))) >> 12;   /* warming up: 0.7x cold .. 1x hot */
    const int32_t cr = clampi(((boost - BOOST_ONE) * 2561) >> 10, 0, 4096);   /* 0 .. 1 (Q12) into critical */

    /* ---- the living core (2026-11-04): movement once per call. Below critical it goes on the rods and a little on
       the loop; while critical it moves after the loop (drive, bias, tone): the critical loop sits at the edge of chaos,
       and a 6 % wobble of its gain or of the rods there turns to noise (Mac model, off-harmonic -32 -> -17 dB) ---- */
    const int32_t calm = 4096 - cr;                                       /* Q12: 1 below critical, 0 in it */
    const int32_t inst = clampi(((clampi(v->temp, 0, T_ONE) - 36045) * 73) >> 6, 0, 32768);   /* 0 at 0.55 .. 1 at critical */
    if ((v->held & ((inst > 24576 || v->crit) ? 7 : inst > 8192 ? 15 : 31)) == 0)   /* flux targets every 46 .. 12 ms */
        for (int i = 0; i < 4; i++) { v->frng = v->frng * 22695477u + 1u; v->wt[i] = (int16_t)((int32_t)(v->frng >> 16) - 32768); }
    for (int i = 0; i < 4; i++) v->w[i] += (v->wt[i] - v->w[i]) >> 5;    /* glide tau 46 ms */
    const int32_t depth = ((1300 + ((inst * 5000) >> 15)) * calm) >> 12;   /* rod flux 4 % cold .. 19 % at the edge */
    v->bph += (30u + (uint32_t)((inst * 310) >> 15)) * 62331u;           /* breathing 0.3 Hz cold .. 3.4 Hz: 0.01 Hz x 2^32 / 689.06 / 100 */
    const int32_t bs = OP1_SINE_TABLE[v->bph >> 19];
    if (v->crit && !v->crit0) v->flare = 32767;                          /* the trip */
    v->crit0 = v->crit;
    v->flare = (v->flare * 32679) >> 15;                                  /* tau 0.5 s */
    v->strike = (v->strike * 32374) >> 15;                                /* tau 120 ms */
    /* Q15 factors: loop gain, rods' index, each rod's flux */
    /* (the strike stays small on the rods: they feed the loop, and 2x there at note on ran it into chaos at Nyquist) */
    const int32_t fmfb = 32768 + (((((1000 + ((inst * 1700) >> 15)) * bs) >> 15) * calm) >> 12) + ((v->flare * 9000) >> 15);
    const int32_t fidx = 32768 + (((((2000 + ((inst * 5000) >> 15)) * bs) >> 15) * calm) >> 12) + ((v->strike * 12000) >> 15)
                         + ((v->flare * 30000) >> 15);
    /* phase offset = s * m << 4, m = beta * 1303.8 (beta in radians, s in Q15) */
    int32_t mfb = (((heat * LOOP_M) >> 15) * boost) >> 12;                  /* loop: up to 1.2 rad, 1.7 rad critical */
    mfb = (mfb * ks) >> 12;
    mfb = (mfb * fmfb) >> 15;
    int32_t mr[3];
    {
        static const int16_t M0[3] = { 2608, 1956, 1565 };                  /* rod 2 -> 1 2.0 rad, 3 -> 2 1.5, 4 -> 3 1.2 */
        for (int i = 0; i < 3; i++) {
            int32_t m = ((((M0[i] * v->rl[i]) >> 15) * ib >> 12) * ks) >> 12;
            m = (m * (32768 + ((depth * v->w[i]) >> 15))) >> 15;
            mr[i] = clampi((m * fidx) >> 15, 0, 32767);
        }
    }
    const int32_t m2 = mr[0], m3 = mr[1], m4 = mr[2];
    /* the coolant runs at half scale (Q14), so its gains are doubled: every per-sample product is 16 x 16 bits */
    const int32_t g1 = mfb << 1, g2 = (mfb * v->rl[0]) >> 14, g3 = (mfb * v->rl[1]) >> 14, g4 = (mfb * v->rl[2]) >> 14;
    const int32_t ci = clampi(cool + ((((cool < 30000 ? 2600 : 0) * v->w[0] >> 15) * calm) >> 12), 0, 32767);   /* the coolant wanders */
    const int32_t a = LP[ci >> 11] + (((LP[(ci >> 11) + 1] - LP[ci >> 11]) * (ci & 2047)) >> 11);
    const int32_t nz = (rad * 4634) >> 15;                                /* noise into the coolant, up to 0.2 x sqrt 2 (Q14): white noise
                                                                             at 88.2 kHz is 3 dB thinner in the band than the model's */
    /* overdrive: x = y * drive into the cubic soft clip 1.5x - 0.5x^3 (clamped at |x| = 1: a full sine reaches the
       knee at every drive >= 1, so it needs no make-up gain), then a one-pole tone lowpass. While critical it throbs
       with the breathing and wanders with the flux. (Its bias, off-centre clipping for even harmonics, went on
       2026-11-04 with its DC step to pay for the runaway rod: the half-rate rod brings the new harmonics.) */
    int32_t drive = 2048 + ((heat * 10240) >> 15);                        /* Q11: 1x .. 6x */
    drive = (drive * (4096 + (cr >> 1))) >> 12;                           /* 1.5x more while critical */
    drive = (drive * (32768 + v->strike)) >> 15;                          /* a hard key barks: up to 2x at note on */
    drive = (drive * (32768 + ((((9000 * bs) >> 15) + ((5000 * v->w[1]) >> 15)) * cr >> 12))) >> 15;
    /* heat darkens half as much as in 3.2 below critical and more once critical; the flare and the strike open it */
    int32_t tone44 = 30000 - ((heat * 3500) >> 15) - ((cr * 5500) >> 12) + (v->flare >> 2) + (v->strike >> 2)
                     + ((((1800 * bs) >> 15) * cr) >> 12);                /* the model's one-pole at 44.1 kHz */
    tone44 = clampi(tone44, 20000, 30000);
    const int32_t ti = (tone44 - 20000) >> 9, tf8 = (tone44 - 20000) & 511;       /* the same Hz at 88.2 kHz (TONE88) */
    const int32_t tone = TONE88[ti] + (((TONE88[ti + 1] - TONE88[ti]) * tf8) >> 9);
    /* ---- the runaway (2026-11-04, the owner's pick D): while critical a rod at half rod 1's pitch phase-modulates it
       (period doubling: an octave-down growl, 0.77 rad, up to 1.5 rad deep in meltdown), and the pitch sags under the
       load (-20 cents at critical, about -60 deep, wobbling with the flux), coming back up as the core cools ---- */
    {
        const int32_t deep = clampi(v->temp - T_ONE, 0, T_ONE);           /* 0 at critical .. 1 at twice it */
        v->sub += (((cr * 1000) >> 12) + (deep >> 6) - v->sub) >> 5;     /* glide 46 ms */
        r->ms8 = (int16_t)clampi((v->sub * ks) >> 9, 0, 32767);           /* x 8: the kernel takes (s0 ms8) >> 15 */
        const int32_t aw = v->w[3] < 0 ? -v->w[3] : v->w[3];
        const int32_t gt = -((cr * 380) >> 12) - (deep >> 7) - ((aw * ((cr * 120) >> 12)) >> 15);   /* Q15 of the step */
        v->sag += (gt - v->sag) >> 7;                                     /* glide 0.19 s */
        r->dinc = ((v->inc0 >> 8) * v->sag) >> 7;                         /* inc x sag (inc0 >> 8 keeps it in 32 bits) */
    }
    /* Geiger rate: 0 .. 60 clicks/s with RADIATION squared, times 0.4 .. 1.6 with the temperature (every 16 calls = 23 ms) */
    if ((v->held & 15) == 1) {
        const int32_t rq = (rad * rad) >> 15;
        const int32_t tf = 13107 + (((clampi(v->temp, 0, 2 * T_ONE) >> 1) * 19661) >> 15);
        const int32_t milli = ((((rq * tf) >> 15) * 1875) >> 10);         /* clicks per 1000 s */
        v->mean = milli > 0 ? clampi(88200000 / milli, 32, 1 << 23) : RX_NO_CLICK;   /* samples at 88.2 kHz, at most 95 s */
    }
    const int32_t mean = v->mean;
    int32_t vg = (((vel * 12256) >> 13) * op1_preset_trim(q)) >> 13;
    if (vg > 65535) vg = 65535;
    const int32_t og = (vg * 7301) >> 15;                                 /* output gain, Q14: -1 dB matches the Mac model */

    r->g4 = (int16_t)g4; r->g3 = (int16_t)g3; r->g2 = (int16_t)g2; r->g1 = (int16_t)g1;
    r->m4 = (int16_t)m4; r->m3 = (int16_t)m3; r->m2 = (int16_t)m2;
    r->nz = (int16_t)nz; r->a = (int16_t)a; r->drive = (int16_t)drive; r->og = (int16_t)og;
    r->tone = (int16_t)tone;
    r->mean4 = mean == RX_NO_CLICK ? 0 : mean >> 4;
    if (mean == RX_NO_CLICK) r->next = RX_NO_CLICK;
    else if (r->next > mean) r->next = mean;
#if defined(__bfin__) && !defined(RX_C)
    rx_ring(r);
    rx_render(r, out, inc, rx_block);
#else
    rx_render(r, out, inc, rx_block_c);
#endif
}


void reactor_note_on(void *v, const int16_t *k){
    for(int i=0;i<8192;i++) host_sine[i]=lrint(32767*sin(2*M_PI*i/8192));
    note_on(v,k);
}
void reactor_render(void *v,int16_t *out,const int16_t *k){render(v,out,k);}
void reactor_note_off(void *v,const int16_t *k){note_off(v);}
