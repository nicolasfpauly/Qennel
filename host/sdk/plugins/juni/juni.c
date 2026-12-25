/* JUNI: a six-voice polysynth in the manner of the early-80s one-DCO polys (kennel synth plugin, juni.knl).
 * Per voice: one DCO (saw, pulse with PWM and a square sub an octave down, all from one phase), a 4-pole ladder
 * low-pass with resonance, a high-pass, and the ensemble chorus built into the voice, after the filter. The ladder and
 * the chorus voicing come from FM-106 / Ultramaster KR-106 (juni_106.h, PROVENANCE.md). T2 is the only envelope:
 * the amp after render, and the filter's sweep through OP1_VOICE_ENV (one envelope for both, as those polys had).
 *
 * Every knob is a macro whose whole travel is usable ("everything is a sweet spot"):
 * blue   (knob 0) TONE: the cutoff, with key tracking so the tone stays even across the keyboard
 * green  (knob 1) SHAPE: a path through curated oscillator mixes, each level-matched:
 *                 saw + sub .. saw .. saw + pulse .. PWM strings .. saw + PWM + sub
 * white  (knob 2) SWEEP: the envelope's amount on the cutoff, and a little resonance with it
 * red    (knob 3) CHORUS: off .. I (slow, deep) .. II (faster) .. I+II (fast, shallow)
 * Shift + turn (2026-11-24; until then page 2 of the encoder pushes, the same words 5..7, so saved sounds keep their
 * values; 0 is the neutral setting):
 * blue   RESONANCE (word 5): added to SWEEP's; the top self-oscillates (above MIDI 48)
 * green  HPF (word 6): flat .. thin (one pole, up to ~800 Hz)
 * white  PWM RATE (word 7): 0.9 Hz .. 7 Hz
 * red    NOISE (record value 0, op1_engine_shift_record, 0 .. 32): white noise mixed into the DCO before the filter, as
 *        the early-80s polys had; no record (every sound saved before) is 0, and 0 leaves the samples as they were
 * The pushes do nothing. Shift + blue / green / white go through the engine's input hook (juni_input): the core's
 * op1_engine_shift would turn white as a 7-bit field of word 7, and PWM RATE is the whole word.
 *
 * The filter (2026-11-15, juni_106.h): a four-stage zero-delay (TPT) ladder; the feedback difference goes through
 * one OTA curve, with a direct input path beside it (FM-106's voicing). The cutoff is JUNI's semitone law, now open to
 * MIDI 132 (16.7 kHz) at the top of TONE and of the envelope's sweep; RESONANCE's top self-oscillates.
 * The chorus (2026-11-15): one delay tap per voice, after the filter, at the classic chorus's measured rates and
 * depths (I 0.51 Hz, II 0.86 Hz, I+II 9.75 Hz, centre 3.5 ms) and its dry : wet ratio 0.863 : 1.257 at the top of
 * CHORUS. A voice is mono, so this is one side of the stereo chorus; the voices' taps alternate sides and each voice's
 * LFO starts at its own phase, so a chord drifts like an ensemble. (Until 2026-11-15: two antiphase taps summed before
 * the filter, whose pitch movements cancel.)
 *
 * Synthesis runs 64 internal samples a call at 44.1 kHz (R246's voice call is 128 samples at 88.2 kHz, 689 calls/s;
 * as Oxbow), control steps every 8 internal samples, and a four-point interpolation makes the 128 voice samples.
 * Rates (2026-11-03): the constants were made for a 22.05 kHz internal rate until then, so on the unit the filter,
 * HPF, PWM and chorus LFOs ran at twice their design and key tracking read the note 12 semitones low (which the
 * octave-high cutoff table hid); FS_INC and gen_tables.py now use 44,100 and NOTE_OFF_Q8 88.2 kHz steps, and the
 * chorus delays are counted at 44.1 kHz (chorus_pass). Instrument state (the LFOs, the macros) advances once per
 * block, from the first voice rendered in it (voices render in ascending order, as EVA and Oxbow do).
 *
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE).
 */
#include "op1_plugin.h"
#include "juni_tables.h"
#include "juni_106.h"

#define NS (OP1_BLOCK / 2)                      /* internal samples per block, 44.1 kHz */
#define CTL 8                                   /* internal samples per control step */
#define NC (NS / CTL)                           /* control steps per block */
#define FS_INC(hz) ((uint32_t)((hz) * 4294967296.0 / 44100.0))   /* LFO phase step per internal sample (44.1 kHz) */
/* PWM RATE's LFO step per internal sample: 0.9 Hz + rate^2 * 6.1 Hz (rate Q15; FS_INC(6.1) in steps of 2^12, so the
 * top stays within 0.1 % of 7 Hz) */
#define PWM_INC(rate) (FS_INC(0.9) + (((uint32_t)(((rate) * (rate)) >> 15) * (uint32_t)(FS_INC(6.1) >> 12)) >> 3))

typedef struct {
    uint32_t p;                                 /* DCO phase at half the note's rate (bit 31 = the sub) */
    int32_t prev;                               /* the previous sample, still open to a polyBLEP correction */
    int32_t z[4];                               /* the ladder's TPT states, 1.0 = 2^16 */
    int32_t hp;                                 /* the high-pass's low-pass state */
    int32_t env0;                               /* the stock envelope at the end of the last block, Q15 */
    int32_t up3, up2, up1;                      /* the upsampler's history */
    int32_t note8;                              /* the note (Q8 semitones), for key tracking */
    int32_t velg;                               /* velocity, Q15 */
    uint32_t nz;                                /* the noise generator (xorshift32) */
    uint8_t fresh;
} voice_t;

static voice_t vc[OP1_VOICES];
static int last_voice = OP1_VOICES;

/* each voice card's small cutoff offset (Q8 semitones, about +-0.3), so a chord isn't six copies */
static const int16_t VCUT8[OP1_VOICES] = {-60, 40, 20, -45, 70, -25};

/* SHAPE's path: saw, pulse, sub levels (Q14, level-matched by ear and RMS) and PWM depth (Q15) at five points */
static const int16_t SHAPE_PTS[5][4] = {
    {  9000,     0, 11000,     0 },             /* saw + sub: round, fat */
    { 20000,     0,  3000,     0 },             /* saw */
    { 10000,  9000,     0,  6000 },             /* saw + pulse, a little PWM */
    {  4000, 13000,     0, 26000 },             /* PWM strings */
    {  8500,  9000,  6500, 22000 },             /* saw + PWM + sub: everything */
};

/* ---- instrument state, once per block */
static int32_t as, ap, ab;                      /* saw, pulse, sub levels, Q14 */
static uint32_t pw_blk;                         /* this block's pulse width (phase offset) */
static uint32_t pwm_ph;
static int32_t pwm_depth;
static uint32_t lfo_s, lfo_f;                   /* chorus LFOs (slow, fast) at the block's start */
static uint32_t inc_s;                          /* slow LFO's step */
static int32_t dep_s, dep_f;                    /* chorus depths, Q8 samples */
static int32_t dry_g, wet_g;                    /* Q15 */
static int32_t cut_base, env_amt, reso_q8, ghp, out_g;
static int32_t nz_g;                            /* NOISE's level, Q15 (0: off, the samples as before) */
#define OUT_G0 17630                            /* the output level at RESONANCE 0, Q15 (level-matched to the old ladder) */
#define OUT_GR 12630                         /* and what resonance takes away (by its square): the singing ladder lands
                                                 * under -2 dBFS */
#ifndef CHO_N
#define CHO_N 28672                             /* the chorus's dry + wet scale at the top (0.875): the level holds within ~0.6 dB */
#endif

static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t knob(const int16_t *k, int i) { return k[i] < 0 ? 0 : k[i]; }

/* (a * b) << 1 for 16-bit a and b: one fractional multiply on Blackfin (a plain int product is a 32 x 32 one) */
#ifdef __bfin__
static inline __attribute__((always_inline)) int32_t fmul(int32_t a, int32_t b)
{ return __builtin_bfin_mult_fr1x32((short)a, (short)b); }
#else
static inline int32_t fmul(int32_t a, int32_t b)
{ int32_t p = (int32_t)(int16_t)a * (int16_t)b; return p == 0x40000000 ? 0x7FFFFFFF : p * 2; }
#endif

/* the bit length of x (0 for 0) */
static inline int32_t bitlen(uint32_t x)
{
#ifdef __bfin__
    return x >> 31 ? 32 : 31 - (int32_t)__builtin_bfin_norm_fr1x32((int32_t)x);
#else
    return x ? 32 - __builtin_clz(x) : 0;
#endif
}

/* triangle, Q15 signed */
static inline int32_t tri(uint32_t ph)
{
    int32_t p = (int32_t)((ph + 0x40000000u) >> 15);
    return p < 65536 ? p - 32768 : 98303 - p;
}

/* a curve between two points by u (0..32767) */
static inline int32_t lerp(int32_t a, int32_t b, int32_t u) { return a + (((b - a) * u) >> 15); }

/* SHAPE -> the saw, pulse, sub levels (Q14) and PWM depth: four segments between the five points */
typedef struct { int32_t s, q, b, pwd; } mix_t;
static void shape_mix(int32_t shape, mix_t *m)
{
    int32_t i = shape >> 13, u = (shape & 8191) << 2;
    if (i > 3) { i = 3; u = 32767; }
    m->s = lerp(SHAPE_PTS[i][0], SHAPE_PTS[i + 1][0], u);
    m->q = lerp(SHAPE_PTS[i][1], SHAPE_PTS[i + 1][1], u);
    m->b = lerp(SHAPE_PTS[i][2], SHAPE_PTS[i + 1][2], u);
    m->pwd = lerp(SHAPE_PTS[i][3], SHAPE_PTS[i + 1][3], u);
}

/* CHORUS: 0 .. 0.1 off, then I fades in (wet c over 0.1 .. 0.35), I -> II, II -> I+II */
typedef struct { uint32_t inc_s; int32_t dep_s, dep_f, c; } chorus_t;
static void chorus_map(int32_t ch, chorus_t *o)
{
    int32_t u;
    o->c = ch < 3277 ? 0 : clampi((ch - 3277) * 4, 0, 32767);
    o->dep_s = 80 * 256; o->dep_f = 0;                              /* depths, Q8 internal samples: 1.8 ms */
    if (ch < 16384) {                                               /* I, then towards II */
        u = ch < 8192 ? 0 : (ch - 8192) << 2;
        o->inc_s = (uint32_t)lerp(FS_INC(0.5) >> 4, FS_INC(0.83) >> 4, u) << 4;
    } else if (ch < 24576) {                                        /* II */
        o->inc_s = FS_INC(0.83);
    } else {                                                        /* II -> I+II */
        u = (ch - 24576) << 2;
        o->inc_s = FS_INC(0.83);
        o->dep_s = lerp(80 * 256, 0, u);
        o->dep_f = lerp(0, 10 * 256, u);                            /* 0.23 ms */
    }
}

/* the audio's CHORUS (2026-11-15, juni_106.h's figures): the same path as chorus_map (which the screen keeps) */
static void chorus_map106(int32_t ch, chorus_t *o)
{
    int32_t u;
    o->c = ch < 3277 ? 0 : clampi((ch - 3277) * 4, 0, 32767);
    o->dep_s = J106_DEP_I; o->dep_f = 0;
    if (ch < 16384) {                                               /* I, then towards II */
        u = ch < 8192 ? 0 : (ch - 8192) << 2;
        o->inc_s = (uint32_t)lerp(FS_INC(J106_HZ_I) >> 4, FS_INC(J106_HZ_II) >> 4, u) << 4;
        o->dep_s = lerp(J106_DEP_I, J106_DEP_II, u);
    } else if (ch < 24576) {                                        /* II */
        o->inc_s = FS_INC(J106_HZ_II);
        o->dep_s = J106_DEP_II;
    } else {                                                        /* II -> I+II */
        u = (ch - 24576) << 2;
        o->inc_s = FS_INC(J106_HZ_II);
        o->dep_s = lerp(J106_DEP_II, 0, u);
        o->dep_f = lerp(0, J106_DEP_III, u);
    }
}

/* NOISE (2026-11-24): Shift + red steps record value 0 of the sound through 0 .. JN_NOISE_N - 1. No record (every sound
 * saved before, other firmware) is 0 */
#define JN_NOISE_N 33
static uint32_t jn_owner;
static int32_t noise_step(int slot)
{
    if (!jn_owner) jn_owner = op1_engine_rec_owner("juni");
    const int16_t *rec = op1_engine_record(slot, jn_owner);
#ifdef JUNI_NOISE_FORCE
    if (!rec) return JUNI_NOISE_FORCE;          /* the cost guest (no records there): NOISE at a set step */
#endif
    const int32_t st = rec ? rec[0] : 0;
    return st < 0 ? 0 : st >= JN_NOISE_N ? JN_NOISE_N - 1 : st;
}
/* a step's level, Q15: st (st + 32) / 2^5, 0 .. 32768 at step 32 (about 1.7 dB under the saw's RMS at the top; fine
 * steps near 0, step 1 at -36 dB) */
static inline int32_t noise_gain(int32_t st) { const int32_t g = (st * (st + 32)) << 4; return g > 32767 ? 32767 : g; }

static volatile uint32_t jn_blocks;             /* for the screen: rendered blocks */
static volatile uint32_t jn_vblk[OP1_VOICES];   /* for the screen: jn_blocks when each voice last sounded */

static void block_shared(const int16_t *k)
{
    int32_t tone = knob(k, 0), shape = knob(k, 1), sweep = knob(k, 2), ch = knob(k, 3);
    int32_t res = knob(k, 5), hpf = knob(k, 6), rate = knob(k, 7), i;
    mix_t m;
    chorus_t co;

    jn_blocks++;
    if ((jn_blocks & 3) == 1) nz_g = noise_gain(noise_step(op1_current_slot()));   /* every 4th block (5.8 ms) */
    shape_mix(shape, &m);
    as = m.s; ap = m.q; ab = m.b; pwm_depth = m.pwd;
    /* PWM: one LFO for the instrument; width 50 % .. 90 % (never thin enough to vanish) */
    pwm_ph += PWM_INC(rate) * NS;
    i = (((tri(pwm_ph) + 32768) >> 1) * pwm_depth) >> 15;
    pw_blk = 0x80000000u + ((uint32_t)(i < 26214 ? i : 26214) << 16);   /* up to +40 % */

    /* TONE: MIDI 36 .. 108 at middle C over 7/8 of the knob, linear in semitones (the ear's scale; as before
     * 2026-11-15); the last 1/8 opens on to MIDI 132 (16.7 kHz). The bottom is dark, never gone */
    cut_base = tone < 28672 ? 36 * 256 + ((tone * (82 * 256)) >> 15) : 27584 + (((tone - 28672) * 1552) >> 10);
    /* SWEEP: the envelope's reach, squared for fine control near zero: 0 .. 60 semitones */
    env_amt = (((sweep * sweep) >> 15) * (60 * 256)) >> 15;
    /* resonance: Shift + blue's, plus up to 35 % with SWEEP, as the ladder's resonance fader 0..127 (Q8). SWEEP's share and
     * the lower part of RESONANCE stop short of self-oscillation (x 0.885 at RESONANCE 0 .. x 1 at the top), so only
     * RESONANCE's top makes the ladder sing on its own */
    i = clampi(res + ((sweep * 11469) >> 15), 0, 32767);
    i = (i * (29000 + ((res * 3767) >> 15))) >> 15;
    reso_q8 = (i * 127) >> 7;
    /* HPF: flat at 0, then a one-pole up to ~800 Hz (3597: 816 Hz at 44.1 kHz); squared so the low end has room */
    ghp = (((hpf * hpf) >> 15) * 3597) >> 15;
    /* the output level: the ladder's input path gives back the bass that resonance takes, and near the top the
     * resonance rings louder than the note (self-oscillation): down by up to 10.9 dB, by the square of the fader */
    out_g = OUT_G0 - ((((reso_q8 * reso_q8) >> 15) * OUT_GR) >> 15);

    lfo_s += inc_s * NS;
    lfo_f += FS_INC(J106_HZ_III) * NS;
    chorus_map106(ch, &co);
    inc_s = co.inc_s; dep_s = co.dep_s; dep_f = co.dep_f;
    /* dry : wet from 1 : 0 to the classic 0.863 : 1.257 at the top of the fade-in, scaled by CHO_N to hold the level */
    wet_g = (co.c * ((J106_WET * CHO_N) >> 15)) >> 15;
    dry_g = 32767 - ((co.c * (32767 - ((J106_DRY * CHO_N) >> 15))) >> 15);
}

/* the polyBLEP event: a jump of h at t (0..32767) before the current sample */
static inline __attribute__((always_inline)) void blep(int32_t *prev, int32_t *cur, int32_t h, int32_t t)
{
    int32_t v = 32767 - t, h16 = h >> 4;
    *prev += (h16 * ((t * t) >> 15)) >> 12;
    *cur -= (h16 * ((v * v) >> 15)) >> 12;
}


/* the event position: t = x / step in 0..32767, by the step's reciprocal (sh, r) */
static inline __attribute__((always_inline)) int32_t frac_of(uint32_t x, uint32_t sh, uint32_t r)
{
    uint32_t t = ((x >> sh) * r) >> 15;
    return t > 32767u ? 32767 : (int32_t)t;
}

/* the DCO through the block into x: the half-rate phase p (bit 31 = the sub), saw and pulse read p << 1.
 * The pulse is saw(ph) - saw(ph + pw), so the mix is (s + q) * saw(ph) - q * saw(ph + pw) + the sub (+-2b):
 * two 16-bit products (s + q < 2^15). Each edge gets a polyBLEP correction, one sample late. */
static void dco_pass(voice_t *v, int32_t *x, const uint32_t *incs, uint32_t pw, uint32_t sh, uint32_t r)
{
    uint32_t p = v->p;
    int32_t prev = v->prev;
    const int32_t sq = as + ap, q = ap, b2 = 2 * ab, hw = -4 * (as + ap), hp = 4 * ap;
    for (int c = 0; c < NC; c++) {
        const uint32_t inc = incs[c], lim = inc << 1;   /* a wrap leaves the phase under one step */
        for (int i = 0; i < CTL; i++) {
            p += inc;
            const uint32_t ph = p << 1;
            const int32_t sub = (int32_t)p < 0 ? b2 : -b2;
            int32_t cur = ((fmul(sq, (int32_t)(ph >> 16) - 32768) - fmul(q, (int32_t)((ph + pw) >> 16) - 32768)) >> 15) + sub;
            int32_t o = prev;
            if (ph < lim)                       /* wrapped: saw and pulse drop, the sub flips */
                blep(&o, &cur, hw + 2 * sub, frac_of(ph, sh, r));
            if (ph + pw < lim)                  /* the pulse rises */
                blep(&o, &cur, hp, frac_of(ph + pw, sh, r));
            prev = cur;
            *x++ = o;
        }
    }
    v->p = p;
    v->prev = prev;
}

/* the chorus, at half rate (22.05 kHz: a BBD's wet signal is dark anyway), after the filter. Per voice the last HIST
 * half-rate samples and this block's 32, in one line (no wrap to mask); each half-rate sample is the mean of two (a gentle
 * anti-alias). One tap (one side of the stereo chorus: even voices +LFO, odd -LFO), linearly interpolated, a ~60 Hz
 * high-pass on the wet (DC and the lowest bass), then interpolated back to 44.1 kHz and mixed with the dry.
 * d: the tap's delay at the steps' starts (and the block's end), Q8 internal samples (44.1 kHz): 154 +- up to 81
 * (3.5 ms +- 1.8 ms), up to 118 half-rate samples back: the 120-sample history (5.4 ms). */
#define JN_CHO_C J106_CHO_C
#define HIST 120
_Static_assert(HIST >= ((JN_CHO_C + J106_DEP_I) >> 9) + 1, "the history holds the longest tap (118) and the sample before it");
#define NH (NS / 2)
#define WET_HP 557                              /* 1 - exp(-2 pi 60 / 22050), Q15 */
static int32_t dline32[OP1_VOICES][(HIST + NH) / 2];        /* int16 samples (x / 4), word-aligned for the copy */
static int32_t wlast[OP1_VOICES];                           /* the last block's last wet sample */
static int32_t whp[OP1_VOICES];                             /* the wet high-pass's state */
static void chorus_pass(int vi, int32_t *x, const int32_t *d)
{
    int16_t *dl = (int16_t *)dline32[vi];
    int32_t w[NH];
    const int32_t dry = dry_g, wet = wet_g;
    for (int j = 0; j < NH; j++)
        dl[HIST + j] = (int16_t)clampi((x[2 * j] + x[2 * j + 1]) >> 3, -32767, 32767);
    int32_t hl = whp[vi];
    for (int c = 0; c < NC; c++) {              /* 4 half-rate samples per step */
        int32_t a = d[c] >> 1;
        const int32_t sa = (d[c + 1] - d[c]) >> 3;
        const int16_t *base = dl + HIST + c * (CTL / 2);
        for (int i = 0; i < CTL / 2; i++) {
            const int16_t *ta = base + i - (a >> 8);                  /* >= dl + 2: delays <= 118 */
            const int32_t a0 = ta[0];
            const int32_t y = a0 * 256 + (ta[-1] - a0) * (a & 255);   /* x / 4, Q8 */
            hl += mq15(y - hl, WET_HP);
            w[c * (CTL / 2) + i] = mq15(y - hl, wet) >> 7;             /* the wet, x / 2 */
            a += sa;
        }
    }
    whp[vi] = hl;
    int32_t wp = wlast[vi];
    for (int j = 0; j < NH; j++) {
        const int32_t wj = w[j];
        x[2 * j] = mq15(x[2 * j], dry) + wp + wj;
        x[2 * j + 1] = mq15(x[2 * j + 1], dry) + 2 * wj;
        wp = wj;
    }
    wlast[vi] = wp;
    int32_t *h = dline32[vi];
    for (int i = 0; i < HIST / 2; i++) h[i] = h[i + NH / 2];   /* keep the last HIST */
}

/* NOISE: white noise (xorshift32, one per voice) added to the DCO's output, before the filter: x += n * g. Only with
 * NOISE above 0 (render skips it at 0) */
static void noise_pass(voice_t *v, int32_t *x, int32_t g)
{
    uint32_t s = v->nz;
    for (int i = 0; i < NS; i++) {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        x[i] += fmul((int32_t)(int16_t)(s >> 16), g) >> 16;   /* +-32767 at the top: the ladder's input stays under 2^17 */
    }
    v->nz = s;
}

/* the ladder (juni_106.h, with its makeup gain) and the HPF (a one-pole high-pass, flat at 0) */
static void ladder_pass(voice_t *v, int32_t *x, const j106_k_t *ks)
{
    j106_ladder(v->z, x, ks, NC);
    const int32_t gh = ghp;
    int32_t hp = v->hp;
    if (gh) {
        for (int i = 0; i < NS; i++) {
            const int32_t y = x[i];
            hp += mq15(y - hp, gh);
            x[i] = y - hp;
        }
    } else hp = 0;
    v->hp = hp;
}

static void juni_render(void *self, int16_t *out, const int16_t *knobs)
{
    const int vi = op1_voice_index(self);
    voice_t *v = &vc[vi];
    int32_t half[NS], da[NC + 1];
    j106_k_t ks[NC];
    uint32_t incs[NC];
    if (vi <= last_voice) block_shared(knobs);
    last_voice = vi;

    uint32_t inc = (uint32_t)OP1_PITCH_INC[0];   /* the 88.2 kHz step: per 44.1 kHz sample it turns p at half the note's rate */
    if (inc > 0x3FFFFFFFu) inc = 0x3FFFFFFFu;
    if (v->fresh) {                             /* the firmware writes pitch and velocity around note_on */
        int32_t L = bitlen(inc) - 1, m, n8;
        v->fresh = 0;
        m = L >= 15 ? (int32_t)(inc >> (L - 15)) : (int32_t)(inc << (15 - L));   /* 2^15 .. 2^16 */
        m -= 32768;
        n8 = 12 * 256 * L + LOG2_Q8[m >> 9] + (((LOG2_Q8[(m >> 9) + 1] - LOG2_Q8[m >> 9]) * (m & 511)) >> 9);
        v->note8 = n8 + NOTE_OFF_Q8;
        v->velg = op1_voice_vel_gain(self);
    }
    /* the event positions: t = x / (2 * inc), by a reciprocal made once per block */
    const uint32_t minc = inc << 1;
    const uint32_t sh = bitlen(minc) > 16 ? (uint32_t)(bitlen(minc) - 16) : 0;
    const uint32_t r = minc >= 32768u ? (1u << 30) / (minc >> sh) : 0;

    /* the filter: key tracking (60 %), velocity (up to -8 semitones), the voice card's offset */
    const int32_t cut0 = cut_base + (((v->note8 - 60 * 256) * 154) >> 8) + (((v->velg - 32767) * 8) >> 7)
                       + VCUT8[vi];
    /* the cutoff never closes more than 10 semitones under the note: TONE's bottom is dark, never gone */
    const int32_t nfloor = clampi(v->note8 - 10 * 256, 24 * 256, CUT_MAX * 256 - 1);
    const int32_t side = vi & 1 ? -1 : 1;      /* the voice's chorus side */
    const int32_t env1 = clampi(OP1_VOICE_ENV[OP1_BLOCK - 1], 0, 32767);
    const int32_t e0 = v->env0, de = env1 - e0;
    v->env0 = env1;

    /* the control steps: pitch (glide and bend move inside the block), cutoff, resonance, the chorus delays */
    const uint32_t vph = (uint32_t)vi * 0x2AAAAAAAu;   /* each voice's chorus LFOs start at their own phase */
    for (int c = 0; c <= NC; c++) {
        if (wet_g) {
            const uint32_t t = lfo_s + vph + inc_s * (uint32_t)(CTL * c);
            const uint32_t tf = lfo_f + vph + FS_INC(J106_HZ_III) * (uint32_t)(CTL * c);
            const int32_t f = tri(tf), fr = (f * (49152 - ((((f * f) >> 15) * 16384) >> 15))) >> 15;   /* 1.5 f - 0.5 f^3 */
            const int32_t m = (dep_s * tri(t) * side + dep_f * fr) >> 15;
            da[c] = JN_CHO_C + m;               /* 3.5 ms +- up to 1.8 ms */
        }
        if (c == NC) break;
        const uint32_t ci = (uint32_t)OP1_PITCH_INC[c * 2 * CTL];
        incs[c] = ci > 0x3FFFFFFFu ? 0x3FFFFFFFu : ci;
        const int32_t env = e0 + ((de * (2 * c + 1)) >> 4);
        int32_t n = clampi(cut0 + ((env * env_amt) >> 15), nfloor, CUT_MAX * 256 - 1);
        const int32_t ni = n >> 8, nf = n & 255;
        /* below MIDI 48 the resonance tapers to 55 %: a low resonant cutoff booms below the notes */
        const int32_t rq = n >= 48 * 256 ? reso_q8 : (reso_q8 * (18022 + (((n - 24 * 256) * 39322) >> 14))) >> 15;
        ladder_coef(&ks[c], CUT_G[ni] + (((CUT_G[ni + 1] - CUT_G[ni]) * nf) >> 8), rq >> 8, KFADE[ni]);
    }

    dco_pass(v, half, incs, pw_blk, sh, r);
    if (nz_g) noise_pass(v, half, nz_g);
    ladder_pass(v, half, ks);
    if (wet_g) chorus_pass(vi, half, da);

    /* level, velocity (75 .. 100 %), then four-point interpolation up to 44.1 kHz */
    const int32_t gain = (out_g * (24576 + (v->velg >> 2))) >> 15;
    int32_t h3 = v->up3, h2 = v->up2, h1 = v->up1;
    for (int i = 0; i < NS; i++) {
        const int32_t y = (clampi(half[i], -262143, 262143) * (gain >> 2)) >> 13;   /* the singing ladder reaches ~85,000 */
        out[2 * i] = op1_sat16(h2);
        out[2 * i + 1] = op1_sat16((-h3 + 9 * h2 + 9 * h1 - y) >> 4);
        h3 = h2; h2 = h1; h1 = y;
    }
    v->up3 = h3; v->up2 = h2; v->up1 = h1;
    jn_vblk[vi] = jn_blocks;
}

static void juni_note_on(void *self, const int16_t *knobs)
{
    const int vi = op1_voice_index(self);
    voice_t *v = &vc[vi];
    (void)knobs;
    v->fresh = 1;
    if (!v->nz) v->nz = 0x9E3779B9u * (uint32_t)(vi + 1);
    if (v->env0 < 64) {                         /* a silent voice starts at rest, not where it stopped */
        v->z[0] = v->z[1] = v->z[2] = v->z[3] = v->hp = 0;
        v->up3 = v->up2 = v->up1 = 0;
        for (int i = 0; i < (HIST + NH) / 2; i++) dline32[vi][i] = 0;
        wlast[vi] = 0; whp[vi] = 0;
    }
}

/* Shift + blue / green / white on the T1 page (KeyHandler): RESONANCE, HPF, PWM RATE, the whole words 5..7, a quarter
 * of R246's delta a tick as page 2 turned them (0 reachable: 0 is each one's neutral). Everything else goes on to the
 * core: plain turns to page 1, Shift + red to NOISE's record step (op1_engine_shift_record, SCREEN_juni's init) */
extern const op1_engine_ext2_t ENGINE_juni;
static int juni_input(int page, int ev, int a, int b)
{
    if (page != OP1_ENG_T1 || ev != OP1_ENG_TURN || a < 0 || a > 2 || !op1_shift_held()) return 0;
    const int16_t *w = op1_synth_knobs(op1_current_slot());
    const int32_t v = clampi((w[5 + a] > 0 ? w[5 + a] : 0) + b / 4, 0, 32767);
    if (v != w[5 + a]) op1_engine_word_set(&ENGINE_juni.ext.voice, 5 + a, v);
    return 1;
}

const op1_engine_ext2_t ENGINE_juni = {
    { { juni_note_on, juni_render, 0, { OP1_PRESS_NONE, OP1_PRESS_NONE, OP1_PRESS_NONE, OP1_PRESS_NONE } }, 0, 0, 0 },
    juni_input, 0, 0 };

/* ======================= screen (GUI thread) =======================
 * juni.svg + juni_geom.h (gen_svg.py, traced from juni-art.png, the owner's mockup A): a midsummer night on a fjord.
 * The SVG holds the still parts and is drawn through the static-art cache; the parts that move with the sound are
 * drawn here from the same trace, in the encoder colours:
 *   blue  TONE    the sun (disc, rays, halo arcs) is the cutoff: TONE plus SWEEP's envelope now (2026-11-24); it
 *                 sinks wholly into the water at 0 and stands high at the top;
 *                 dim at 0, the encoder blue at the default, whiter at the top; the halo grows with it
 *   green SHAPE   the cliffs' ridge lines carry the DCO's waveform (saw, pulse with the PWM, sub) as their teeth
 *   white SWEEP   the bonfire: the mockup's size at the default SWEEP, smaller / taller with it, flaring with the
 *                 voices' envelope; the tongues flicker and sway, the sparks rise
 *   red   CHORUS  the reflection's dashes slide and stretch with the chorus LFOs (rows in opposite phase), and
 *                 with the voices' envelope, so the water moves whenever notes sound
 *   voices        a glint on the water under the sun per sounding voice, as long and white as its envelope
 * The Shift words in the plain scene (words 5..7; page 2 until 2026-11-24): RESONANCE widens, brightens and grows the sun's halo, ringing near the top (the filter close to
 * self-oscillation); HPF thins and dims the green waterlines and breaks them into ever shorter pieces (less weight at
 * the bottom); PWM RATE is the rate of the screen's PWM LFO, which moves the ridge teeth's pulse width and breathes
 * their depth, and makes the fire's sparks fly faster and streak longer (2026-11-24: HPF and PWM RATE read
 * too faintly in a still frame; the ridge teeth are 1.6 x the trace's depth for SHAPE's sake). While Shift is held the
 * Shift layer below draws over the dimmed scene.
 * The screen keeps its own LFO phases (render doesn't run while nothing sounds). */
#include "juni_geom.h"

static const uint8_t C_BLUE[4] = { 0x69, 0x8E, 0xFF, 0xFF }, C_GREEN[4] = { 0x00, 0xED, 0x95, 0xFF };
static const uint8_t C_WHITE[4] = { 0xFF, 0xFF, 0xFF, 0xFF }, C_RED[4] = { 0xFF, 0x3A, 0x5D, 0xFF };
static const uint8_t C_REDDIM[4] = { 0x99, 0x23, 0x38, 0xFF };
static uint32_t s_pwm, s_lfo_s, s_lfo_f, s_lfo_e, s_spark, s_frame;
static int32_t s_flame = 0;                     /* the voices' envelope, smoothed, Q15 */

static inline int32_t ssin(uint32_t ph) { return OP1_SINE_TABLE[ph >> 19]; }   /* phase 2^32 = one turn */
static inline int32_t scos(uint32_t ph) { return OP1_SINE_TABLE[(ph >> 19) + 2048 & 8191]; }

static void ln(void *r, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t w, const uint8_t *c)   /* Q10 */
{
    op1_pt a = { x0, y0 }, b = { x1, y1 };
    op1_raster_line(r, &a, &b, w, c);
}

/* a sun line, cut at the clip line (the sun sets into the fjord); width w (Q10), colour s_sunc */
static uint8_t s_sunc[4], s_haloc[4];
static int32_t s_halow;
static void ln_sky(void *r, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t w, const uint8_t *c)
{
    const int32_t h = JS_SUN_CLIP;
    if (y0 > h && y1 > h) return;
    if (y0 > h) { x0 = x1 + (int32_t)(((int64_t)(x0 - x1) * (h - y1)) / (y0 - y1)); y0 = h; }
    else if (y1 > h) { x1 = x0 + (int32_t)(((int64_t)(x1 - x0) * (h - y0)) / (y1 - y0)); y1 = h; }
    ln(r, x0, y0, x1, y1, w, c);
}

/* a colour between a and b, u Q10 */
static void mixc(uint8_t *o, const uint8_t *a, const uint8_t *b, int32_t u)
{
    for (int i = 0; i < 3; i++) o[i] = (uint8_t)(a[i] + (((b[i] - a[i]) * u) >> 10));
    o[3] = 0xFF;
}

#define DEG10(d) ((uint32_t)(int32_t)(d) * 1193046u)       /* 0.1 degree -> phase units (mod 2^32) */

/* an arc of radius rad (Q10) around (cx, cy) from a0 to a1 (phase units, 0 = up, clockwise), sky only */
static void arc(void *r, int32_t cx, int32_t cy, int32_t rad, uint32_t a0, uint32_t a1, int n, int32_t w,
                const uint8_t *c)
{
    int32_t px = cx + ((rad >> 4) * ssin(a0) >> 11), py = cy - ((rad >> 4) * scos(a0) >> 11);
    for (int i = 1; i <= n; i++) {
        const uint32_t a = a0 + (uint32_t)((int32_t)(a1 - a0) / n * i);
        const int32_t x = cx + ((rad >> 4) * ssin(a) >> 11), y = cy - ((rad >> 4) * scos(a) >> 11);
        ln_sky(r, px, py, x, y, w, c);
        px = x; py = y;
    }
}

/* the voices on the water (2026-11-24, users missed feedback): under the sun one glint a sounding voice, in its own
 * row (voice 0 5 px under the horizon, 4 px apart), as long as that voice's T2 envelope (1.5 .. 10.5 px each side)
 * and whiter with it: how many notes sound and how loud each is now */
static void draw_glints(void *r, const int32_t *venv)
{
    for (int i = 0; i < OP1_VOICES; i++) {
        const int32_t e = venv[i];
        if (e <= 0) continue;
        uint8_t c[4];
        mixc(c, C_BLUE, C_WHITE, e >> 5);
        const int32_t h = OP1_Q10(1) + (OP1_Q10(1) >> 1) + ((e >> 5) * 9);   /* Q10: 1.5 + 9 e px */
        const int32_t y = JS_SUN_CLIP + OP1_Q10(5) + i * OP1_Q10(4);
        ln(r, JS_SUN_X - h, y, JS_SUN_X + h, y, JS_W_BLUE, c);
    }
}

static void draw_sun(void *r, int32_t tone, int32_t res)
{
    static const uint8_t C_BLUEDIM[4] = { 0x22, 0x2F, 0x55, 0xFF };
    /* TONE: wholly under the horizon at 0, the mockup's place at the default (18000), JS_SUN_UP higher at the top */
    const int32_t cx = JS_SUN_X, cy = JS_SUN_Y + (tone < 18000 ? (int32_t)((int64_t)JS_SUN_DOWN * (18000 - tone) / 18000)
                                                              : -(int32_t)((int64_t)JS_SUN_UP * (tone - 18000) / 14767));
    /* its colour: dim at 0, the encoder blue at the default, a third of the way to white at the top */
    if (tone < 18000) mixc(s_sunc, C_BLUEDIM, C_BLUE, tone * 1024 / 18000);
    else mixc(s_sunc, C_BLUE, C_WHITE, (tone - 18000) * 340 / 14767);
    /* the halo: 0.75 .. 1.0 .. 1.04 with TONE, x 1.06 with RESONANCE, ringing (0.015) above 3/4 of it; RESONANCE also
     * widens it (up to 1.6 x) and whitens it (up to 45 %) */
    int32_t gh = tone < 18000 ? 768 + 256 * tone / 18000 : 1024 + 41 * (tone - 18000) / 14767;   /* Q10 */
    gh = (gh * (1024 + 61 * res / 32767)) >> 10;
    if (res > 24576) gh += ((res - 24576) * 15 / 8192) * ssin(s_frame * 0x0B000000u) >> 15;
    s_halow = JS_W_BLUE + JS_W_BLUE * 614 / 1024 * res / 32767;
    mixc(s_haloc, s_sunc, C_WHITE, 460 * res / 32767);
    arc(r, cx, cy, JS_SUN_R, DEG10(-1150), 0, 10, JS_W_BLUE, s_sunc);  /* the disc, in two halves (an arc spans */
    arc(r, cx, cy, JS_SUN_R, 0, DEG10(1150), 10, JS_W_BLUE, s_sunc);   /* under 180 degrees); its foot is cut */
    /* the rays: a little longer with more TONE (the mockup's length at the default) */
    const int32_t g = 870 + (tone >> 7) * 155 / 256 * 2;              /* Q10: 0.87 .. 1.18, 1.0 at the default */
    for (int i = 0; i < JS_NRAYS; i++) {
        const uint32_t a = DEG10(JS_RAY_A[i]);
        const int32_t r0 = JS_RAY_R0[i], r1 = r0 + (((JS_RAY_R1[i] - r0) >> 4) * g >> 6);
        ln_sky(r, cx + ((r0 >> 4) * ssin(a) >> 11), cy - ((r0 >> 4) * scos(a) >> 11),
               cx + ((r1 >> 4) * ssin(a) >> 11), cy - ((r1 >> 4) * scos(a) >> 11), JS_W_BLUE, s_sunc);
    }
    for (int i = 0; i < JS_NARCS; i++) {
        const int32_t span = JS_ARC_A1[i] - JS_ARC_A0[i];
        arc(r, cx, cy, (JS_ARC_R[i] >> 4) * gh >> 6, DEG10(JS_ARC_A0[i]), DEG10(JS_ARC_A1[i]), 2 + span / 60, s_halow,
            s_haloc);
    }
}

/* the ridges: each point pushed out along its normal by the waveform, 0 .. JS_RIDGE_AMP (Q10 px); one line per
 * table step. Levels are normalised once per frame, so the points need no division */
static void draw_ridges(void *r, const mix_t *m, uint32_t pw)
{
    const int32_t amp = ((JS_RIDGE_AMP >> 4) * (1024 + ((tri(s_pwm) * 205) >> 15)) >> 6) * 13 >> 3;   /* breathing: 0.8 .. 1.2; 1.6 x the trace's (2026-11-24: SHAPE read too faintly) */
    const int32_t tot = m->s + m->q + m->b > 0 ? m->s + m->q + m->b : 1;
    const int32_t ls = (m->s << 15) / tot, lq = (m->q << 15) / tot, lb = (m->b << 15) / tot;   /* Q15, sum 1 */
    const uint32_t pwh = pw >> 16;
    for (int k = 0; k < JS_NRIDGES; k++) {
        int32_t px = 0, py = 0;
        for (int i = JS_RIDGE_START[k]; i < JS_RIDGE_START[k + 1]; i++) {
            const uint32_t ph2 = JS_RPH[i], ph = (ph2 << 1) & 0xFFFF;          /* half rate: bit 15 = the sub */
            const int32_t saw = (int32_t)ph - 32768;
            const int32_t pls = ph < 65536 - pwh ? -32768 : 32767;            /* high for the last (1 - pw) */
            const int32_t sub = ph2 & 0x8000 ? 32767 : -32767;
            const int32_t v = (ls * saw + lq * pls + lb * sub) >> 15;          /* -32768 .. 32767 */
            const int32_t off = ((((v + 32768) >> 4) * (amp >> 4)) >> 8) * JS_RWIN[i] >> 8;   /* Q10 */
            const int32_t x = (JS_RX[i] << 6) + ((off * JS_RNX[i]) >> 7), y = (JS_RY[i] << 6) + ((off * JS_RNY[i]) >> 7);
            if (i > JS_RIDGE_START[k]) ln(r, px, py, x, y, JS_W_GREEN, C_GREEN);
            px = x; py = y;
        }
    }
}

/* the bonfire: hs = height scale (Q10), env = the flare (Q15) */
static void draw_fire(void *r, int32_t sweep, int32_t env, int32_t rate)
{
    /* SWEEP: 0.55 at 0, the mockup's 1.0 at the default (11000), 1.3 at the top */
    int32_t hs = sweep < 11000 ? 563 + sweep * 461 / 11000 : 1024 + (sweep - 11000) * 307 / 21767;
    hs += (hs * (env >> 5) >> 10) * 180 >> 10;   /* the envelope: up to 18 % */
    const int32_t ws = 512 + (hs >> 1);                               /* wider as it grows, half as fast */
    const int32_t tk = (1 << 20) / JS_FIRE_H;                         /* Q4 height -> Q20 fraction */
    /* flicker and sway are functions of time and place, not of the stroke, so the traced pieces stay joined */
    const uint32_t t0 = s_frame * 0x05000000u;
    const int32_t sw = (ssin(s_frame * 0x02C00000u) * (600 + (env >> 5))) >> 15;   /* Q10 px at the tips */
    const int32_t fl = 32 + (env >> 10);                                             /* flicker depth, /1024 */
    for (int k = 0; k < JS_NFIRE; k++) {
        const uint8_t *c = JS_FIRE_RED[k] ? C_RED : C_WHITE;
        int32_t px = 0, py = 0;
        for (int i = JS_FIRE_START[k]; i < JS_FIRE_START[k + 1]; i++) {
            const int32_t t = (-JS_FY[i] * tk) >> 10;                /* Q10 height fraction */
            const uint32_t pl = t0 + (uint32_t)JS_FX[i] * 0x00C00000u;
            const int32_t hk = hs + ((hs * fl >> 10) * ssin(pl) >> 15) + ((hs * fl >> 11) * ssin(pl * 3u + 0x1234567u) >> 15);
            const int32_t x = JS_FIRE_X + ((JS_FX[i] * ws) >> 4) + ((sw * (t * t >> 10)) >> 10);
            const int32_t y = JS_FIRE_Y + ((JS_FY[i] * hk) >> 4);
            if (i > JS_FIRE_START[k]) ln(r, px, py, x, y, JS_W_WHITE, c);
            px = x; py = y;
        }
    }
    /* sparks: rise from where the mockup has them, faster with the envelope, then start again lower; PWM RATE
     * (2026-11-24) makes them fly faster (1 .. 3 x) and streak longer (1 .. 2.5 x; the mockup's at 0) */
    s_spark += 0x01000000u + (uint32_t)(rate >> 6) * 0x10000u + (uint32_t)env * 0x200u;
    const int32_t sl = 1024 + rate * 3 / 64;                          /* Q10: 1 .. 2.5 */
    for (int i = 0; i < JS_NSPARKS; i++) {
        const int32_t u = (int32_t)((s_spark + (uint32_t)i * 0x2492492Au) >> 20) * 5;    /* 0 .. 20 px, Q10 */
        const int32_t dx = (ssin(s_spark * 2u + (uint32_t)i * 0x51000000u) * 1500) >> 15;
        const int32_t x0 = JS_FIRE_X + ((JS_SX0[i] * ws) >> 4) + dx, x1 = JS_FIRE_X + ((JS_SX1[i] * ws) >> 4) + dx;
        const int32_t y0 = JS_FIRE_Y + ((JS_SY0[i] * hs) >> 4) - u + OP1_Q10(10);
        int32_t y1 = JS_FIRE_Y + ((JS_SY1[i] * hs) >> 4) - u + OP1_Q10(10);
        int32_t x1s = x1;
        if (sl > 1024) { x1s = x0 + (((x1 - x0) * sl) >> 10); y1 = y0 + (((y1 - y0) * sl) >> 10); }
        if (y0 > JS_SPARK_TOP && y1 > JS_SPARK_TOP) ln(r, x0, y0, x1s, y1, JS_W_WHITE, C_WHITE);
    }
}

/* the reflection: each dash slides (up to 8 px) and stretches (up to 45 %) with the chorus LFOs and the envelope;
 * the rows travel as a wave, neighbours in opposite phase */
static void draw_water(void *r, const chorus_t *co, int32_t env)
{
    const int32_t ks = co->c * (co->dep_s >> 8) / 80;              /* the slow LFO's share, Q15 */
    const int32_t kf = co->c * (co->dep_f >> 8) / 10;              /* the fast one's (I+II) */
    const int32_t ke = env;                                         /* the voices: always some, with or without chorus */
    int32_t amt = ks + kf + ke;
    if (amt > 32767) amt = 32767;
    const uint8_t *c = co->c ? C_RED : C_REDDIM;
    for (int i = 0; i < JS_NDASH; i++) {
        const uint32_t row = JS_DROW[i], ph = row * 0x26000000u + (uint32_t)JS_DX[i] * 0x00090000u;
        const int32_t sgn = row & 1 ? -1 : 1;
        const int32_t sh = sgn * (((OP1_Q10(8) >> 5) * (ks >> 5) >> 5) * tri(s_lfo_s + ph) >> 15)
                         + (((OP1_Q10(2) >> 5) * (kf >> 5) >> 5) * tri(s_lfo_f + ph) >> 15)
                         + sgn * (((OP1_Q10(6) >> 5) * (ke >> 5) >> 5) * tri(s_lfo_e + ph) >> 15);
        const int32_t st = 1024 + ((460 * amt >> 15) * tri(s_lfo_s + s_lfo_e + ph + 0x40000000u) >> 15);   /* Q10 */
        const int32_t cx = (JS_DX[i] << 6) + sh, h = ((JS_DH[i] << 6) >> 4) * st >> 6, y = JS_DY[i] << 6;
        ln(r, cx - h, y, cx + h, y, JS_W_RED, c);
    }
}

/* the green waterlines: HPF thins them to 0.55 of their width and dims them (the bottom loses its weight) */
static void draw_waterlines(void *r, int32_t hpf)
{
    static const uint8_t C_GREENDIM[4] = { 0x00, 0x7A, 0x4C, 0xFF };
    uint8_t c[4];
    mixc(c, C_GREEN, C_GREENDIM, hpf * 1024 / 32767);
    const int32_t w = JS_W_GREEN - JS_W_GREEN * 461 / 1024 * hpf / 32767;
    /* and breaks them up (2026-11-24): 8 px pieces, each drawn for 1 .. 0.25 of its length (the low end cut away) */
    const int32_t keep = 1024 - 768 * hpf / 32767;                       /* Q10 */
    for (int k = 0; k < JS_NWL; k++)
        for (int i = JS_WL_START[k] + 1; i < JS_WL_START[k + 1]; i++) {
            const int32_t x0 = JS_WLX[i - 1] << 6, y0 = JS_WLY[i - 1] << 6, x1 = JS_WLX[i] << 6, y1 = JS_WLY[i] << 6;
            if (hpf < 512) { ln(r, x0, y0, x1, y1, w, c); continue; }
            const int32_t dx = x1 - x0, dy = y1 - y0, len = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
            const int n = len / OP1_Q10(8) + 1;
            for (int j = 0; j < n; j++) {
                const int32_t a = j * 1024 / n, b = a + keep / n;          /* Q10 along the segment */
                ln(r, x0 + (int32_t)((int64_t)dx * a >> 10), y0 + (int32_t)((int64_t)dy * a >> 10),
                   x0 + (int32_t)((int64_t)dx * b >> 10), y0 + (int32_t)((int64_t)dy * b >> 10), w, c);
            }
        }
}

/* ---- the Shift layer (round 3, 2026-11-24, root docs/design/juni-shift/round3-brief.md: concept A, "look into the
 * fjord"; the owner's pick, variant A of root run/juni-shift-round3/mock.py) ----
 * While Shift is held the Shift state is its own composition over a full-canvas black veil (the plain scene, cached
 * art and live parts, fades out under it; once the veil is whole the plain live parts aren't drawn at all), with the
 * horizon at y 62 so the water gets the lower half (juni_shift.h, gen_shift.py: the still geometry):
 *   sky               a dim silhouette of JUNI's cliffs and bonfire, four stars, the small sun on the horizon
 *   the waterline     1 px, bright blue
 *   blue  RESONANCE   the reflected sun (half disc, five short rays inside the first ring) and flat elliptic rings
 *                     round it: 3 faint ones at 0, up to 6 bright, whiter ones at the top, pulsing above 3/4; spacing
 *                     grows outward, brightness falls outward, each with two gaps, cut evenly 115 units either side
 *   green HPF         the reflection's depth: at flat the column of broken dashes under the rings and the cliffs'
 *                     streaks reach the floor; rising HPF erases them from the bottom up to 20 units under the
 *                     waterline (the rings stay)
 *   green streaks     the cliffs' reflection: three-run streaks stepping a pixel down, longer and sparser downward,
 *                     never inside the rings, the column, a mist row or under the streak above (no ladders)
 *   white PWM RATE    glints between the streak rows, swaying sideways at the PWM LFO; the rate sets how far, how long
 *                     and (over 0.4) a one-pixel step in each, and how many flicker off
 *   red   NOISE       1 .. 4 long thin mist ribbons in the lower water, slow drift, never across a ring or the column;
 *                     none at 0
 * Every line 1 px and snapped (sq_linemin(..., 1)): horizontals sit on whole pixel rows. One composition at a time:
 * in, the plain scene fades to black (0.12 s), then the Shift scene fades in (0.15 s); out, the reverse; after the release the part last turned while Shift was held echoes once (0.7 s) in the plain scene,
 * moved down to its horizon. Shift is R246's Shift byte, as Amp and SNAP read it. The root mirror
 * (run/juni-shift-round3/mirror.py) repeats this arithmetic in Python; keep the two together. */
#ifdef OP1_HOST
__attribute__((weak)) uint8_t host_shift;       /* the harness's Shift byte (op1_host.h) */
#define JN_SHIFT host_shift
#else
#define JN_SHIFT (*(volatile uint8_t *)0x01DD7F78)
#endif
#include "../../seq/seq_text.h"                 /* sq_linemin: the Shift layer's 1 px lines on the pixel grid */
#include "juni_shift.h"

#define JW JS_SUN_CLIP                          /* the plain scene's horizon, Q10 (the echo moves down to it) */
#define HW JH_W                                 /* the Shift state's horizon */
#define HF JH_FLOOR                             /* its floor (ink within y 137) */
#define HCX JS_SUN_X
static int32_t s_shp;                           /* the Shift layer's amount, Q10 (0: the plain scene) */
#define SHP_V 455                               /* 0.12 of the 0.27 s: the veil whole, the Shift scene starts */
static int32_t s_echo;                          /* ms left of the release's echo */
static int s_last = -1, s_dirty, s_held;        /* the Shift part turned last (0..3), turned while held, Shift last frame */
static int32_t s_prev[4] = { -1, -1, -1, -1 };
static uint32_t s_mist;                         /* the mist's drift phase */
static int32_t s_u, s_dy, s_px;                 /* the layer's brightness Q10, its y offset (the echo), one pixel in units */
static const uint8_t *const JH_COL[4] = { C_BLUE, C_GREEN, C_WHITE, C_RED };

/* jh_hash: a fixed pseudo-random 0..65535 (gen_shift.py hsh, bit for bit) */
static int32_t jh_hash(uint32_t i, uint32_t k)
{
    uint32_t x = i * 2654435761u + k * 40503u + 12345u;
    x ^= x >> 13;
    x *= 1274126177u;
    x ^= x >> 16;
    return (int32_t)(x & 0xFFFF);
}
static inline int32_t tsin(int32_t i) { return OP1_SINE_TABLE[i & 8191]; }

/* one line at brightness u (Q10) of colour c, times the layer's; moved by s_dy and kept above the floor (the echo) */
static void jl(void *r, int32_t x0, int32_t y0, int32_t x1, int32_t y1, const uint8_t *c, int32_t u)
{
    uint8_t cc[4];
    y0 += s_dy; y1 += s_dy;
    if (y0 > HF && y1 > HF) return;
    if (y0 > HF) { x0 = x1 + (int32_t)(((int64_t)(x0 - x1) * (HF - y1)) / (y0 - y1)); y0 = HF; }
    else if (y1 > HF) { x1 = x0 + (int32_t)(((int64_t)(x1 - x0) * (HF - y0)) / (y1 - y0)); y1 = HF; }
    u = (clampi(u, 0, 1024) * s_u) >> 10;
    for (int i = 0; i < 3; i++) cc[i] = (uint8_t)((c[i] * u) >> 10);
    cc[3] = 0xFF;
    sq_linemin(r, x0, y0, x1, y1, 1024, cc, 1);
}

/* a horizontal line from x0 to x1 kept to x 2.5 .. 317.5, none shorter than 0.8 units */
static void jh(void *r, int32_t x0, int32_t x1, int32_t y, const uint8_t *c, int32_t u)
{
    if (x0 > x1) { const int32_t t = x0; x0 = x1; x1 = t; }
    if (x0 < 2560) x0 = 2560;
    if (x1 > 325120) x1 = 325120;
    if (x1 - x0 >= 819) jl(r, x0, y, x1, y, c, u);
}

/* a line kept to y >= top and to x xlo .. xhi, cut where it leaves */
static void jclip(void *r, int32_t ax, int32_t ay, int32_t bx, int32_t by, const uint8_t *c, int32_t u, int32_t top,
                  int32_t xlo, int32_t xhi)
{
    if (ay < top && by < top) return;
    if (ay != by) {
        if (ay < top) { ax = ax + (int32_t)(((int64_t)(bx - ax) * (top - ay)) / (by - ay)); ay = top; }
        else if (by < top) { bx = bx + (int32_t)(((int64_t)(ax - bx) * (top - by)) / (ay - by)); by = top; }
    }
    if (ax < xlo && bx < xlo) return;
    if (ax > xhi && bx > xhi) return;
    if ((ax < xlo) != (bx < xlo)) {
        const int32_t y = ay + (int32_t)(((int64_t)(by - ay) * (xlo - ax)) / (bx - ax));
        if (ax < xlo) { ax = xlo; ay = y; } else { bx = xlo; by = y; }
    }
    if ((ax > xhi) != (bx > xhi)) {
        const int32_t y = ay + (int32_t)(((int64_t)(by - ay) * (xhi - ax)) / (bx - ax));
        if (ax > xhi) { ax = xhi; ay = y; } else { bx = xhi; by = y; }
    }
    jl(r, ax, ay, bx, by, c, u);
}

/* a veil: black at a (0..255) over the pixel rows from y0 to y1 (Q10 units), in bands of 8 whole rows of the running
 * panel (one line each, edges on pixel edges: no row covered twice) */
static void veil(void *r, int32_t a, int32_t y0, int32_t y1)
{
    const uint8_t c[4] = { 0, 0, 0, (uint8_t)a };
    const int32_t s = op1_dev_scale(), p0 = (y0 * s) >> 20, p1 = (y1 * s) >> 20;
    for (int32_t p = p0; p < p1; p += 8) {
        const int32_t n = p1 - p < 8 ? p1 - p : 8;
        const int32_t y = (((p << 10) + (n << 9)) * 1024 + s / 2) / s;   /* px -> units (sq_unit) */
        ln(r, 0, y, OP1_Q10(320), y, n << 10, c);
    }
}

typedef struct { int n; int32_t rx[6], ry[6], cy[6], share[6], pul[6]; } rings_t;

/* RESONANCE: 3 .. 6 rings (the newest fades in), above 3/4 each pulses (its depth breathes, outward in turn) */
static void rings_now(rings_t *g, int32_t res)
{
    const int32_t n = 3072 + ((3072 * res) >> 15), sing = res > 24576 ? (res - 24576) >> 3 : 0;
    g->n = 0;
    for (int k = 0; k < 6; k++) {
        const int32_t share = clampi(n - k * 1024, 0, 1024);
        if (!share) break;
        const int32_t ph = tsin((int32_t)((s_frame * 0x0A000000u - (uint32_t)k * 0x2C000000u) >> 19));
        const int32_t ry = JH_RY[k] + ((((sing * 819) >> 10) * ph) >> 15);
        g->rx[k] = (ry * 3686) >> 10;                    /* 3.6 x as wide as deep */
        g->ry[k] = ry;
        g->cy[k] = HW + ((ry * 461) >> 10);             /* the centre 0.45 of the depth under the waterline */
        g->share[k] = share;
        g->pul[k] = (ph * sing) >> 15;
        g->n = k + 1;
    }
}

/* inside the outermost ring, scaled by m (Q10)? */
static int inside(const rings_t *g, int32_t x, int32_t y, int32_t m)
{
    const int k = g->n - 1;
    const int64_t a = (int64_t)((g->rx[k] * m) >> 10) >> 4, b = (int64_t)((g->ry[k] * m) >> 10) >> 4;
    const int64_t dx = (x - HCX) >> 4, dy = (y - g->cy[k]) >> 4;
    return dx * dx * b * b + dy * dy * a * a < a * a * b * b;
}

/* the column's half width at y: 17 units under the rings, 0.35 of it at the floor */
static int32_t col_hw(int32_t y)
{
    const int32_t t = (y - HW) * 1024 / (HF - HW);
    return (OP1_Q10(17) * (1024 - ((666 * t) >> 10))) >> 10;
}

static void sh_still(void *r, int part)
{
    for (int i = 0; i < JH_NSEG; i++)
        if (JH_SEGP[i] == part)
            jl(r, JH_SEG[4 * i], JH_SEG[4 * i + 1], JH_SEG[4 * i + 2], JH_SEG[4 * i + 3], JH_COL[JH_SEGC[i]], JH_SEGU[i]);
}

/* blue: the reflected sun and the rings */
static void sh_blue(void *r, const rings_t *g, int32_t res)
{
    static const uint8_t C_RING0[4] = { 0x4A, 0x6C, 0xE0, 0xFF };
    uint8_t c[4];
    sh_still(r, 1);
    mixc(c, C_RING0, C_BLUE, res >= 16384 ? 1024 : res >> 4);
    if (res > 16384) mixc(c, c, C_WHITE, (((res - 16384) >> 5) * 717) >> 10);
    const int32_t top = HW + OP1_Q10(3.5), fa = 563, lo = HCX - OP1_Q10(115), hi = HCX + OP1_Q10(115);
    const int32_t fade = fa + (((1024 - fa) * (res * 3 >= 32768 ? 1024 : (res * 3) >> 5)) >> 10);
    for (int k = 0; k < g->n; k++) {
        const int32_t rx = g->rx[k], ry = g->ry[k], cy = g->cy[k];
        int32_t u = ((1024 - 123 * k) * g->share[k]) >> 10;
        u = (u * (1024 + (g->pul[k] >> 2))) >> 10;
        u = (u * fade) >> 10;
        const int n = 22 + 3 * k, g0 = (2 * k + 3) % n, g1 = (2 * k + 3 + n / 2 + 1) % n;
        int32_t sx[40], sy[40];
        for (int i = 0; i <= n; i++) {
            const int32_t a = i * 8192 / n;
            sx[i] = HCX + (int32_t)(((int64_t)rx * tsin(a)) >> 15);
            sy[i] = cy + (int32_t)(((int64_t)ry * tsin(a + 2048)) >> 15);
        }
        /* pieces: not in a gap, not a crumb just under the waterline, not a steep stub in the upper half; drawn
         * only in runs of three or more (no orphan ticks) */
        int run = 0;
        for (int i = 0; i <= n; i++) {
            int ok = 0;
            if (i < n) {
                const int32_t y0 = sy[i], y1 = sy[i + 1], dx = sx[i + 1] - sx[i], dy = y1 - y0;
                const int32_t ady = dy < 0 ? -dy : dy, adx = dx < 0 ? -dx : dx;
                ok = i != g0 && i != g1 && (y0 > y1 ? y0 : y1) >= top + OP1_Q10(2.5)
                     && !((y0 < y1 ? y0 : y1) < cy && ady * 5 > adx * 6);
            }
            if (ok) { run++; continue; }
            if (run >= 3)
                for (int j = i - run; j < i; j++) jclip(r, sx[j], sy[j], sx[j + 1], sy[j + 1], c, u, top, lo, hi);
            run = 0;
        }
    }
}

/* green: the column under the rings, broken dashes narrowing with depth, blue to green, down to d */
static void sh_column(void *r, const rings_t *g, int32_t d)
{
    const int k = g->n - 1;
    int32_t y = g->cy[k] + g->ry[k] + OP1_Q10(3.5), sp = OP1_Q10(3);
    for (int j = 0; y <= (d < HF ? d : HF); ) {
        const int32_t t = (y - HW) * 1024 / (HF - HW), hw = col_hw(y);
        uint8_t c[4];
        mixc(c, C_BLUE, C_GREEN, clampi(((t - 307) * 5) >> 1, 0, 1024));
        const int32_t u = 973 - ((410 * t) >> 10);
        const int32_t sway = ((tsin((int32_t)((s_frame * 0x01800000u + (uint32_t)j * 0x45000000u) >> 19)) * 922) >> 15)
                             + (((jh_hash(j, 4) - 32768) * 4096) >> 16);
        const int32_t x0 = HCX - ((hw * (717 + ((307 * jh_hash(j, 2)) >> 16))) >> 10) + sway;
        const int32_t x1 = HCX + ((hw * (717 + ((307 * jh_hash(j, 3)) >> 16))) >> 10) + sway;
        const int npc = 1 + ((jh_hash(j, 1) * 3) >> 16);
        int32_t e[4] = { 0, 1024, 1024, 1024 };
        for (int m = 0; m < npc - 1; m++) {              /* the cuts, sorted */
            int32_t v = 205 + ((614 * jh_hash(j, 10 + m)) >> 16), q = m + 1;
            while (q > 1 && e[q - 1] > v) { e[q] = e[q - 1]; q--; }
            e[q] = v;
        }
        e[npc] = 1024;
        for (int m = 0; m < npc; m++) {
            const int32_t b = e[m + 1] - (m < npc - 1 ? 92 : 0);
            jh(r, x0 + (((x1 - x0) * e[m]) >> 10), x0 + (((x1 - x0) * b) >> 10), y, c, u);
        }
        j++;
        y += (sp * (870 + ((307 * jh_hash(j, 6)) >> 16))) >> 10;
        sp = (sp * 1126) >> 10;
    }
}

/* the mist's rows for NOISE step st: 1 .. 4, from the floor up (none at 0) */
static int mist_rows(int32_t st, int32_t *my)
{
    if (st <= 0) return 0;
    const int n = 1 + (st * 4 / 33 < 3 ? st * 4 / 33 : 3);
    for (int k = 0; k < n; k++) my[k] = HF - OP1_Q10(3) - k * OP1_Q10(6.5);
    return n;
}

/* green: the cliffs' streaks (JH_ROW, JH_ST*), down to d, out of the mist rows */
static void sh_streaks(void *r, const rings_t *g, int32_t d, const int32_t *my, int nm)
{
    int32_t ax[8], bx[8], h0[8], h1[8];
    int na = 0;
    const int32_t ccy = g->cy[g->n - 1];
    for (int j = 0; j < JH_NROWS; j++) {
        const int32_t y = JH_ROW[j];
        if (y > d) break;
        int skip = 0;
        for (int k = 0; k < nm; k++) if (y - my[k] < OP1_Q10(2.4) && my[k] - y < OP1_Q10(2.4)) skip = 1;
        if (skip) continue;
        const int32_t t = (y - HW) * 1024 / (HF - HW), u = (819 * (1024 - ((614 * t) >> 10))) >> 10;
        const int32_t sw = (tsin((int32_t)((s_frame * 0x00C00000u + (uint32_t)j * 0x24000000u) >> 19)) * 819) >> 15;
        int32_t last = -OP1_Q10(99), nh = 0;
        for (int i = JH_ST_START[j]; i < JH_ST_START[j + 1]; i++) {
            const int32_t L = JH_STL[i], x0 = JH_STX[i] - (L >> 1) + sw, x1 = JH_STX[i] + (L >> 1) + sw, mid = (x0 + x1) >> 1;
            if (x0 < last + OP1_Q10(3)) continue;
            if (inside(g, x0, y, 1065) || inside(g, x1, y, 1065) || inside(g, mid, y, 1065)) continue;
            if (y > ccy) {
                const int32_t dm = mid - HCX < 0 ? HCX - mid : mid - HCX;
                if (dm < col_hw(y) + (L >> 1) + OP1_Q10(5)) continue;
            }
            int over = 0;                                 /* never under the dash above (no ladders) */
            for (int q = 0; q < na; q++) if (ax[q] < x1 + 1024 && x0 < bx[q] + 1024) over = 1;
            if (over) continue;
            last = x1;
            if (nh < 8) { h0[nh] = x0; h1[nh] = x1; nh++; }   /* the row's spans, for the next row */
            const int32_t a = x0 + (((x1 - x0) * JH_STA[i]) >> 10), b = x0 + (((x1 - x0) * JH_STB[i]) >> 10);
            jh(r, x0, a, y, C_GREEN, u);
            jh(r, a, b, y + s_px, C_GREEN, (u * 870) >> 10);
            jh(r, b, x1, y + 2 * s_px, C_GREEN, (u * 717) >> 10);
        }
        na = nh;
        for (int q = 0; q < nh; q++) { ax[q] = h0[q]; bx[q] = h1[q]; }
    }
}

/* white: PWM RATE's glints between the streak rows */
static void sh_white(void *r, const rings_t *g, int32_t rate, int32_t d)
{
    const int32_t amp = OP1_Q10(0.5) + ((OP1_Q10(5.5) * rate) >> 15), L = OP1_Q10(3) + ((OP1_Q10(5) * rate) >> 15);
    const int32_t thr = 30146 - ((19660 * rate) >> 15);
    for (int i = 0; i < JH_NGLINT; i++) {
        const int32_t y = (JH_ROW[JH_GR[i]] + JH_ROW[JH_GR[i] + 1]) >> 1;
        if (y > d) continue;
        if (tsin((int32_t)((s_pwm * 3u + (uint32_t)i * 0x5E000000u) >> 19)) > thr) continue;   /* flicker off */
        const int32_t x = JH_GX[i] + (int32_t)(((int64_t)amp * tsin((int32_t)((s_pwm + (uint32_t)i * 0x4D000000u) >> 19))) >> 15);
        if (inside(g, x, y, 1085)) continue;
        if (rate < 13107) jh(r, x - (L >> 1), x + (L >> 1), y, C_WHITE, 973);
        else {
            jh(r, x - (L >> 1), x, y, C_WHITE, 973);
            jh(r, x, x + (L >> 1), i & 1 ? y - s_px : y + s_px, C_WHITE, 973);
        }
    }
}

/* red: NOISE's mist ribbons */
static void sh_red(void *r, const rings_t *g, int32_t st, const int32_t *my, int nm)
{
    static const int16_t MX[4] = { 20, 210, 110, 40 };
    for (int k = 0; k < nm; k++) {
        const int32_t y0 = my[k], L = OP1_Q10(80) + OP1_Q10(130) * st / 32;
        const int32_t xs = OP1_Q10(MX[k]) + ((tsin((int32_t)((s_mist + (uint32_t)k * 0x45000000u) >> 19)) * 30720) >> 15);
        const int32_t x0 = xs > OP1_Q10(3) ? xs : OP1_Q10(3), x1 = xs + L < OP1_Q10(317) ? xs + L : OP1_Q10(317);
        const int32_t t = (y0 - HW) * 1024 / (HF - HW), u = ((410 + ((205 * t) >> 10)) * (819 + 205 * st / 32)) >> 10;
        const int32_t cut = col_hw(y0) + OP1_Q10(5);
        int32_t px = 0, py = 0;
        for (int i = 0; i <= 10; i++) {
            const int32_t x = x0 + (x1 - x0) * i / 10;
            const uint32_t ph = (uint32_t)x * 59919u + s_mist * 6u + (uint32_t)k * 0x517CC1B7u;
            const int32_t y = y0 + ((tsin((int32_t)(ph >> 19)) * 1638) >> 15);
            if (i) {
                const int32_t da = px - HCX < 0 ? HCX - px : px - HCX, db = x - HCX < 0 ? HCX - x : x - HCX;
                if (da >= cut && db >= cut && !inside(g, px, py, 1106) && !inside(g, x, y, 1106))
                    jl(r, px, py, x, y, C_RED, u);
            }
            px = x; py = y;
        }
    }
}

/* the Shift parts; mask: bit i the part (0 blue .. 3 red), bit 4 the sky and the waterline */
static void draw_shift(void *r, int mask, int32_t res, int32_t hpf, int32_t rate, int32_t noise)
{
    rings_t g;
    int32_t my[4];
    s_px = (1024 * 1024 + op1_dev_scale() / 2) / op1_dev_scale();
    rings_now(&g, res);
    const int nm = mist_rows(noise, my);
    const int32_t d = HF - (int32_t)(((int64_t)(HF - HW - OP1_Q10(20)) * hpf) >> 15);   /* HPF: the reflection's depth */
    if (mask & 16) sh_still(r, 0);
    if (mask & 1) sh_blue(r, &g, res);
    if (mask & 2) { sh_column(r, &g, d); sh_streaks(r, &g, d, my, nm); }
    if (mask & 4) sh_white(r, &g, rate, d);
    if (mask & 8) sh_red(r, &g, noise, my, nm);
    if (mask & 16) jl(r, OP1_Q10(2.5), HW, OP1_Q10(317.5), HW, C_BLUE, 1024);   /* the waterline */
}

static void juni_screen_init(void *scr)
{
    (void)scr;
    op1_engine_shift_record(&ENGINE_juni.ext.voice, 3, JN_NOISE_N, 0);   /* Shift + red: NOISE (record value 0) */
}

static void juni_screen_update(void *scr, int dt)
{
    int16_t k[4];
    mix_t m;
    chorus_t co;
    op1_synth_knobs_live(OP1_SCREEN_SLOT & 7, k);
    for (int i = 0; i < 4; i++) if (k[i] < 0) k[i] = 0;
    shape_mix(k[1], &m);
    chorus_map(k[3], &co);
    s_frame++;
    /* the screen's LFOs, per frame (~60 a second): one frame = 735 internal samples at 44.1 kHz (the audio's steps) */
    const int16_t *p2 = op1_synth_knobs(OP1_SCREEN_SLOT & 7);         /* Shift words: RESONANCE, HPF, PWM RATE */
    const int32_t res = knob(p2, 5), hpf = knob(p2, 6), rate = knob(p2, 7);
    s_pwm += PWM_INC(rate) * 735u;                                     /* as render */
    s_lfo_s += co.inc_s * 735u;
    s_lfo_f += FS_INC(8.0) * 735u;
    s_lfo_e += FS_INC(1.1) * 735u;
    const int32_t pwi = (((tri(s_pwm) + 32768) >> 1) * m.pwd) >> 15;
    const uint32_t pw = 0x80000000u + ((uint32_t)(pwi < 26214 ? pwi : 26214) << 16);
    /* the loudest sounding voice's envelope (a voice that rendered in the last few blocks sounds) */
    int32_t env = 0, venv[OP1_VOICES];
    const uint32_t blocks = jn_blocks;
    static uint32_t s_seen;                     /* jn_blocks stops with the last voice: its stamps would look fresh */
    const int on = blocks != s_seen;
    s_seen = blocks;
    for (int i = 0; i < OP1_VOICES; i++) {
        venv[i] = blocks - jn_vblk[i] < 8u ? vc[i].env0 : 0;
        if (venv[i] > env) env = venv[i];
        if (!on || venv[i] < 512) venv[i] = 0;  /* the glints: only voices sounding now, and audibly */
    }
    s_flame += (env - s_flame) >> 2;
    /* the sun is the filter (2026-11-24): it stands where TONE puts the cutoff plus SWEEP's envelope now, so it rises
     * on every note and sinks with T2 (render's law: env_amt Q8 semitones at full envelope; 82 semitones over 28672
     * of TONE, so a Q8 semitone is 1.56 TONE units) */
    const int32_t amt = (((k[2] * k[2]) >> 15) * (60 * 256)) >> 15;
    int32_t tone = k[0] + (on ? ((((s_flame * amt) >> 15)) * 400) >> 8 : 0);
    if (tone > 32767) tone = 32767;

    /* the Shift layer, one composition at a time: in, the plain scene fades to black (0.12 s), then the Shift scene
     * fades in (0.15 s); out, the reverse; the part turned last while held echoes after the plain scene is back.
     * s_shp runs 0 .. 1024 over the 0.27 s: below SHP_V the veil grows, above it the Shift scene */
    const int held = JN_SHIFT != 0;
    const int32_t noise = noise_step(OP1_SCREEN_SLOT & 7);
    const int32_t now[4] = { res, hpf, rate, noise };
    for (int i = 0; i < 4; i++) {
        if (s_prev[i] >= 0 && now[i] != s_prev[i] && held) { s_last = i; s_dirty = 1; }
        s_prev[i] = now[i];
    }
    const int32_t ms = dt > 0 && dt < 200 ? dt : 16;
    if (held) { s_shp += ms * 1024 / 270; s_echo = 0; }
    else { s_shp -= ms * 1024 / 270; s_echo = s_echo > ms ? s_echo - ms : 0; }
    s_shp = clampi(s_shp, 0, 1024);
    if (s_held && !held && s_dirty) { s_echo = 1000; s_dirty = 0; }   /* 0.27 s back, then the 0.7 s echo */
    s_held = held;

    op1_screen_draw_cached(scr, dt, 0);                 /* juni.svg is all still: the whole of it is cached */
    void *r = op1_raster();
    if (s_shp < SHP_V) {                                /* under a whole veil the plain live parts aren't drawn */
        draw_waterlines(r, hpf);
        draw_sun(r, tone, res);
        draw_water(r, &co, s_flame);
        draw_glints(r, venv);
        draw_ridges(r, &m, pw);
        draw_fire(r, k[2], s_flame, rate);
    }
    if (!s_shp && !s_echo) return;                     /* the plain scene, exactly */
    s_mist += 0x00C00000u;
    if (s_shp) {
        veil(r, s_shp >= SHP_V ? 255 : s_shp * 255 / SHP_V, 0, OP1_Q10(161));   /* the whole canvas (188 rows on b) */
        if (s_shp > SHP_V) {
            s_u = (s_shp - SHP_V) * 1024 / (1024 - SHP_V); s_dy = 0;
            draw_shift(r, 31, res, hpf, rate, noise);
        }
    } else if (s_echo < 700 && s_last >= 0) {          /* the echo: up in 0.15 s to 70 %, down by 0.7 s, at the plain horizon */
        const int32_t t = 700 - s_echo;
        s_u = t < 150 ? t * 717 / 150 : 717 - (t - 150) * 717 / 550;
        s_dy = JW - HW;
        draw_shift(r, 1 << s_last, res, hpf, rate, noise);
    }
}

const op1_screen_t SCREEN_juni = { juni_screen_init, juni_screen_update };
