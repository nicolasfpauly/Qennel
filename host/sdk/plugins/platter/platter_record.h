/* platter_record.h: PLATTER's voice-sum block (op1_engine_sum_t.block): once an audio block on the summed voices
 * (64 samples at 44.1 kHz, after R246's decimator and high-pass, before the synth FX). #included by platter.c.
 *
 *   the platter   its angle at 33 1/3, 45 or 78 rpm (0.556 / 0.75 / 1.3 turns a second); the wow (WOW, white) is the
 *                 record's eccentricity once a turn and its warp twice a turn, with the belt's flutter (7.3 Hz) and a
 *                 slow drift, up to +-30 cents together (a depth of 30 x WOW^1.6: 25 % ~3 cents "sampled", 70 % ~17 cents
 *                 "warped"; the parts seldom line up, so peak to peak is ~1.5 x the depth: 4.7 and 25 cents measured
 *                 natively); the brake (orange push) slows it to a stop at a constant torque over BRAKE (Shift +
 *                 orange: 0.6 s x 2^(v / 40), 0.6 .. 5.4 s) and starts it again in 0.35 s, a little fast at first
 *                 (+1.5 %) before it settles. The speed reaches the voices for their next block (pl_speed): pitch,
 *                 decay and level (a cartridge reads velocity) all follow it.
 *   the amp       tremolo (Shift + blue: 2.2 .. 7.2 Hz and 0 .. 85 % on one curve; the Wurlitzer's own 5.75 Hz
 *                 oscillator with depth only), TONE (Shift + green, two ways about its centre (16,384, flat, bypassed): to the
 *                 left a one-pole low-pass sweeping 18 kHz .. 800 Hz, to the right a resonant presence peak at 3.5 kHz up to +15 dB; every
 *                 instrument), the phaser (green push: four all-pass stages
 *                 swept 300 Hz .. 2.4 kHz at 0.45 Hz, a little feedback, half wet: a Phase 90's colour).
 *   the record    DUST (orange): the bandwidth (two one-pole low-passes, each 18 kHz down to 4 kHz; a 78 at 2.9 kHz),
 *                 a rumble cut (15 .. 120 Hz), a mid push (+3.5 dB at 1.6 kHz at full), hiss (-72 .. -42 dBFS), rumble,
 *                 crackle (3 .. 143 clicks a second, sizes cubed so most are small, a cartridge resonance at 3.5 kHz,
 *                 a few pops) and, past 55 %, a scratch once a turn. The record's noise plays while notes do and fades
 *                 1.5 s after the last one (the needle lifts), so an idle sound prints nothing to tape.
 * Integers only; the divisions are per block.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */

static inline const int16_t *pl_knobs(void) { return op1_synth_knobs(op1_current_slot()); }   /* the built slot's words */

static volatile uint8_t pl_brake_req;         /* +1 per orange push (the screen) */
static volatile uint32_t pl_hb;               /* +1 per screen frame: a brake left alone with the screen gone lets go */
static uint32_t pl_owner;                     /* the engine record's owner key */

static struct {
    uint32_t ang, flut, trem, phs, drift_r;
    int32_t sp;                                /* the motor's speed (brake), Q16 */
    int32_t drift;                             /* slow wow drift, Q15 */
    int32_t tg;                                /* the tremolo's gain at the last block's end, Q15 */
    int32_t act;                               /* the record's noise envelope, Q15 */
    int32_t lp1, lp2, hpl, sh_lp, mid_lp, mid_bp;   /* record EQ */
    int32_t tn_l, tn_b;                        /* TONE's presence peak (a state-variable filter at 3.5 kHz) */
    int32_t ap[4], ax[4], fb;                  /* phaser: all-pass outputs and inputs */
    int32_t h_lp, h_hp, r1, r2;                /* hiss, rumble */
    int32_t c_lp, c_bp, p_lp, p_bp;            /* crackle: the cartridge's ring, a pop's thump */
    uint32_t rnd;
    uint32_t hb_seen, hb_age;
    uint8_t brake, req_seen, catchup;
    int32_t lvl;
    uint32_t idle;                             /* blocks since a voice last rendered */
    int32_t mk;                                /* the level's gain (Q12) at the last block's end */
    int32_t cg, chold;                         /* the chord gain (Q15, 0: unity) and its hold (blocks) */
    int32_t pin;                               /* the block's peak before the chord gain (platter_test reads it) */
    int32_t vsp;                               /* the voices' speed in the last block (the cartridge's level), Q16 */
} R;

/* the level: R246's path after the bus leaves a held note ~20 dB under full scale, so the bus is lifted toward stock FM
 * (-29.3 LUFS at velocity 127 on the emulator's boot volume; the round-1 notes sat at -35..-45) by instrument, Q12:
 * Rhodes +7 dB, Wurlitzer +9, Clavinet +13, Pianet +12. The music only: the record's noise comes after it */
static const int16_t PL_MAKEUP[PL_INSTS] = { 9170, 11543, 18297, 16306 };
/* the chord gain: a chord (or a Clavinet's strike) lifted with the notes passes the bus's 16 bits. Over PL_CHORD_T the
 * gain turns down within the block (it reaches the block's peak in time, no added latency: the voices are rendered
 * before this block), holds for 48 blocks (longer than the lowest note's period) and recovers ~6 dB/s, about a held
 * chord's own decay (BASSO's, 2026-11-13). A single note under the threshold stays at unity. Then the soft limiter:
 * over 16,000 a tanh into the next 10,000, the bus at most 26,000 (R246's path after the bus clips near full scale) */
#define PL_CHORD_T 22000

static void pl_record_reset(void)
{
    uint32_t a = R.ang;
    for (unsigned i = 0; i < sizeof R; i++) ((uint8_t *)&R)[i] = 0;
    R.ang = a;
    R.sp = 65536; R.tg = 32767; R.rnd = 0x1234567u; R.req_seen = pl_brake_req; R.hb_seen = pl_hb;
    pl_pedal = 0;                                  /* a sound in use anew starts with the pedal up */
    pl_speed = 65536;
}

static const uint32_t PL_ROT[PL_SPEEDS] = { 3463086u, 4675046u, 8103414u };   /* a turn a second / 689.06 x 2^32 */

/* a one-pole low-pass with its state in Q12 (no dead band at low corners: a 15 Hz corner moves the state by 1/350 a step) */
static inline int32_t pl_onepole(int32_t *s, int32_t x, int32_t c)
{
    const int32_t d = x * 4096 - *s;
    *s += (d >> 15) * c + (((d & 32767) * c) >> 15);
    return *s >> 12;
}

static void pl_block(int16_t *bus, int fresh)
{
    PL_PROF(0);
    if (fresh) pl_record_reset();
    pl_blk++;
    const int16_t *k = pl_knobs();
    if (!pl_owner) pl_owner = op1_engine_rec_owner("platter");
    const int16_t *rec = op1_engine_record(op1_current_slot(), pl_owner);
    const int rpm = rec ? clampi(rec[0], 0, PL_SPEEDS - 1) : PL_33;
    const int32_t wow = knob(k, 2), dust = knob(k, 3), tremw = knob(k, 5), tonew = knob(k, 6);
    const int32_t w7 = k[7] < 0 ? 0 : k[7];
    const int phaser = (w7 >> 7) & 1, brk_v = (w7 >> 8) & 127;
    const int inst = pl_inst_play(knob(k, 0));

    /* ---- the brake: a push toggles it; with the screen gone (no frames for ~0.9 s) a stopped platter starts ---- */
    if (pl_brake_req != R.req_seen) {
        R.req_seen = pl_brake_req;
        R.brake = R.brake == PL_PLAYING || R.brake == PL_STARTING ? PL_BRAKING : PL_STARTING;
        R.catchup = 0;
    }
    if (pl_hb != R.hb_seen) { R.hb_seen = pl_hb; R.hb_age = 0; }
    else if (R.hb_age < 100000) R.hb_age++;
    if ((R.brake == PL_BRAKING || R.brake == PL_STOPPED) && R.hb_age > 620) R.brake = PL_STARTING;
    if (R.brake == PL_BRAKING) {
        const int32_t nb = (int32_t)((pl_exp2s((brk_v << 8) / 40) * 413u) >> 16);   /* blocks to a stop */
        R.sp -= 65536 / (nb > 1 ? nb : 1) + 1;
        if (R.sp <= 0) { R.sp = 0; R.brake = PL_STOPPED; }
    } else if (R.brake == PL_STARTING) {
        if (!R.catchup) {
            R.sp += 280;                                           /* 0 -> 1.015 in ~0.35 s */
            if (R.sp >= 66519) R.catchup = 1;
        } else {
            R.sp += (65536 - R.sp) >> 5;
            if (absi(R.sp - 65536) < 24) { R.sp = 65536; R.brake = PL_PLAYING; R.catchup = 0; }
        }
    }
    const int32_t sp = R.sp;
    /* the cartridge reads velocity: the voices' sum at the speed they played this block (pl_speed, set a block ago),
     * ramped from the last block's, so a braked platter fades to nothing with its pitch and starts again from it */
    const int32_t vs1 = pl_speed, vs0 = fresh ? vs1 : R.vsp;
    R.vsp = vs1;

    /* ---- the platter's angle and the wow ---- */
    const uint32_t ang0 = R.ang;
    R.ang += mulq16(PL_ROT[rpm], (uint32_t)sp);
    R.flut += (uint32_t)((45508000u >> 8) * (uint32_t)(sp >> 8));  /* 7.3 Hz */
    R.drift_r = R.drift_r * 1664525u + 1013904223u;
    R.drift += (((int32_t)(R.drift_r >> 17) - 16384) - R.drift) >> 9;   /* a slow random walk, Q15-ish */
    int32_t dc = 0;                                                /* the wow's depth, cents Q8: 30 x WOW^1.6 */
    if (wow > 64) {
        const int32_t lw = pl_log2((uint32_t)wow) - (15 << 8);     /* log2(w), Q8, <= 0 */
        dc = (int32_t)((pl_exp2s((lw * 410) >> 8) * 7680u) >> 16);   /* 2^(1.6 lw) x 30 x 256 */
    }
    const int32_t sw = (pl_sin32(R.ang) * 20316 + pl_sin32((R.ang << 1) + 0x35000000u) * 5898) >> 15;   /* 0.62, 0.18 */
    const int32_t fl = (pl_sin32(R.flut) * (1966 + ((wow * 3932) >> 15))) >> 15;   /* 0.06 .. 0.18 */
    const int32_t wv = clampi(sw + fl + ((R.drift * 5243) >> 15), -32767, 32767);   /* Q15 of the depth (drift 0.08 x 2) */
    const int32_t cents = (dc * wv) >> 15;                         /* Q8 */
    int32_t s = (int32_t)(((uint32_t)sp >> 1) * (uint32_t)(32768 + ((cents * 2422) >> 15)) >> 14);   /* 2^(c / 1200) ~ 1 + c / 1731 */
    pl_speed = sp ? s : 0;

    /* ---- the amp: tremolo ---- */
    int32_t depth, rate;                                           /* Q15; blocks per turn as a step (2^32 a turn) */
    if (inst == PL_WURLI) { depth = (tremw * 29491) >> 15; rate = 35840000; }   /* 5.75 Hz */
    else {
        depth = clampi((tremw * 52429) >> 15, 0, 32767) * 27853 >> 15;     /* 1.6 t, at most 0.85 */
        rate = 13712000 + (int32_t)((((uint32_t)tremw * (uint32_t)tremw) >> 15) * 950u);   /* 2.2 + 5 t^2 Hz */
    }
    R.trem += (uint32_t)(((uint32_t)rate >> 8) * (uint32_t)(sp >> 8));
    const int32_t tg1 = tremw ? 32767 - ((depth * ((32767 - pl_sin32(R.trem + 0x40000000u)) >> 1)) >> 15) : 32767;
    const int32_t tg0 = R.tg, dtg = (tg1 - tg0) >> 6;
    R.tg = tg1;

    /* ---- the record's EQ from DUST (and the speed: a 78 is older still) ---- */
    const int32_t d2 = (dust * dust) >> 15;
    int32_t li = 314 - ((dust * 55) >> 15) - ((d2 * 15) >> 15) - (rpm == PL_78 ? 14 : 0);   /* 18 kHz .. 4 kHz (a 78: 2.9 kHz) a pole */
    const int32_t c_lp = PL_OPC[clampi(li, 0, 320)];
    const int32_t c_hp = PL_OPC[clampi(-5 + ((dust * 96) >> 15), 0, 320)];   /* 15 .. 120 Hz */
    const int32_t midg = (d2 * 16384) >> 15;                       /* the mid push, Q15 of the band */
    /* TONE about its centre: a dead band of +-400 words round 16,384 is flat (no filter runs); outside it u is 0 .. 1 (Q15)
     * to the end. Left: a one-pole low-pass, its corner 18 kHz .. 800 Hz on the table's log scale (index 314 .. 170).
     * Right: a band-pass at 3.5 kHz (Q 2) added to the signal, +0 .. +15 dB at its peak, in dB a turn (2^(2.49 u)) */
    int32_t tmode = 0, c_tn = 0, g_tn = 0;
    {
        const int32_t m = tonew - 16384, am = absi(m) - 400;
        if (am > 0) {
            const int32_t u = clampi((am * 4199) >> 11, 0, 32767);   /* x 2.05: the end of the range is 1 */
            if (m < 0) { tmode = 1; c_tn = PL_OPC[314 - ((u * 144) >> 15)]; }
            else { tmode = 2; g_tn = (int32_t)((pl_exp2s((u * 638) >> 15) - 65536u) >> 6); }   /* Q11, (A - 1) / 2 for a peak of 1 + 2 g */
        }
    }

    /* ---- the phaser's all-pass coefficient (a sine sweep over three octaves) ---- */
    int32_t apa = 0;
    if (phaser) {
        R.phs += (uint32_t)((2789000u >> 8) * (uint32_t)(sp >> 8));   /* 0.45 Hz */
        apa = PL_APC[64 + ((192 * (32768 + pl_sin32(R.phs))) >> 16)];
    }

    /* ---- the record's noise: levels from DUST, following the notes ---- */
    const uint8_t rend = pl_rend;
    pl_rend = 0;
    if (rend) R.act += (32767 - R.act) >> 3;
    else R.act -= (R.act >> 10) + (R.act > 0);
    const int32_t nact = (int32_t)(((uint32_t)R.act * (uint32_t)(sp >> 1)) >> 15);   /* Q15, x speed */
    const int32_t hl = (int32_t)((pl_exp2s((dust * 5) >> 7) * 8u) >> 16);         /* 8 .. 256 LSB */
    const int32_t rl = (int32_t)((pl_exp2s((dust * 4) >> 7) * 12u) >> 16);
    const uint32_t thr = dust ? (uint32_t)(3 + ((d2 * 140) >> 15)) * (uint32_t)((97391u * (uint32_t)(sp >> 4)) >> 12) : 0;
    const int32_t camax = (int32_t)((pl_exp2s((dust * 4) >> 7) * 64u) >> 16);   /* 64 .. 1,024 (was 600 .. 9,600: DUST 100 peaked 16 dB over a note, the default at its peak) */
    int scratch = dust > 18022 && (R.ang < ang0) && sp > 6000;     /* a scratch once a turn past 55 % */
    uint32_t cr = 0;
    int32_t camp = 0;

    /* ---- the amp's preamp: one for every note (the Wurlitzer's two-stage preamp, a pushed suitcase): BARK's drive ---- */
    const int32_t bark = knob(k, 1), da = PL_DRV_AB[inst][0], db = PL_DRV_AB[inst][1];
    int32_t drv = da + (((db - da) * bark) >> 15);                 /* an instrument with a preamp keeps it in (unity at
                                                                    * least: no switch as BARK turns), the others have none */
    drv = da || db ? clampi(drv, 4096, 16383) : 0;
    const int32_t dinv = drv ? (4096 * 4096) / drv : 0;

    int32_t pk = 0;
    int32_t tg = tg0;
    static int32_t nz[OP1_FX_BLOCK];
    PL_PROF(7);
    /* the amp: preamp, tremolo, presence, phaser */
    int32_t vg = vs0 << 6;                                         /* Q22 */
    const int32_t dvg = vs1 - vs0;
    for (int j = 0; j < OP1_FX_BLOCK; j++) {
        vg += dvg;
        int32_t x = (bus[j] * (vg >> 7)) >> 15;                    /* Q15 x the speed (<= 1.03) */
        if (drv) {
            const int32_t w = clampi((x * drv) >> 12, -131072, 131071), wu = w + 131072;
            x = (pl_tab(PL_DRV, wu >> 9, wu & 511, 9) * 4 * dinv) >> 12;
        }
        tg += dtg;
        x = (x * tg) >> 15;
        if (tmode == 1) x = pl_onepole(&R.sh_lp, x, c_tn);
        nz[j] = x;
    }
    if (tmode == 2) {                                               /* the presence peak: Chamberlin band-pass at 3.5 kHz, Q 2 */
        int32_t tl = R.tn_l, tb = R.tn_b;
        for (int j = 0; j < OP1_FX_BLOCK; j++) {
            const int32_t x = nz[j];
            tl += (16170 * tb) >> 15;
            tb += (16170 * clampi(x - tl - (tb >> 1), -100000, 100000)) >> 15;
            nz[j] = x + ((g_tn * clampi(tb, -400000, 400000)) >> 11);
        }
        R.tn_l = tl; R.tn_b = tb;
    }
    PL_PROF(8);
    if (phaser) {                                                   /* four all-passes, feedback 0.3, half wet (each difference clamped to +-65536: apa <= 31,396 keeps the product in 32 bits) */
        int32_t a0 = R.ap[0], a1 = R.ap[1], a2 = R.ap[2], a3 = R.ap[3], x0 = R.ax[0], x1 = R.ax[1], x2 = R.ax[2], x3 = R.ax[3];
        int32_t fb = R.fb;
        for (int j = 0; j < OP1_FX_BLOCK; j++) {
            const int32_t u = nz[j] + ((fb * 9830) >> 15);
            int32_t y = x0 + ((clampi(a0 - u, -65536, 65536) * apa) >> 15); x0 = u; a0 = y;
            y = x1 + ((clampi(a1 - a0, -65536, 65536) * apa) >> 15); x1 = a0; a1 = y;
            y = x2 + ((clampi(a2 - a1, -65536, 65536) * apa) >> 15); x2 = a1; a2 = y;
            y = x3 + ((clampi(a3 - a2, -65536, 65536) * apa) >> 15); x3 = a2; a3 = y;
            fb = clampi(a3, -65536, 65536);
            nz[j] = (nz[j] + a3) >> 1;
        }
        R.ap[0] = a0; R.ap[1] = a1; R.ap[2] = a2; R.ap[3] = a3; R.ax[0] = x0; R.ax[1] = x1; R.ax[2] = x2; R.ax[3] = x3; R.fb = fb;
    }
    PL_PROF(9);
    /* the record: bandwidth (two one-poles at the top: no dead band there), the rumble cut (Q12 state), the mid push */
    {
        int32_t l1 = R.lp1, l2 = R.lp2;
        for (int j = 0; j < OP1_FX_BLOCK; j++) {
            l1 += ((nz[j] - l1) * c_lp + 16384) >> 15;              /* rounded: no stuck -1 */
            l2 += ((l1 - l2) * c_lp + 16384) >> 15;
            nz[j] = l2 - pl_onepole(&R.hpl, l2, c_hp);
        }
        R.lp1 = l1; R.lp2 = l2;
        if (midg) {
            int32_t ml = R.mid_lp, mb = R.mid_bp;
            for (int j = 0; j < OP1_FX_BLOCK; j++) {                /* Chamberlin band-pass at 1.6 kHz */
                ml += (7446 * mb) >> 15;
                mb += (7446 * (nz[j] - ml - ((30000 * mb) >> 15))) >> 15;
                nz[j] += (mb * midg) >> 15;
            }
            R.mid_lp = ml; R.mid_bp = mb;
        }
    }
    PL_PROF(10);
    /* the level (a ramp over the block when the instrument changes) */
    {
        const int32_t m1 = PL_MAKEUP[inst], m0 = R.mk ? R.mk : m1, dm = (m1 - m0) >> 6;
        int32_t g = m0;
        for (int j = 0; j < OP1_FX_BLOCK; j++) { g += dm; nz[j] = (nz[j] * g) >> 12; }   /* |nz| < 2^17, g < 2^15 */
        R.mk = m1;
    }
    /* the record's noise, while it plays: hiss, rumble (a sample in 8), crackle */
    if (nact > 16 && dust) {
        uint32_t r = R.rnd;
        int32_t hlp = R.h_lp, hhp = R.h_hp, cl = R.c_lp, cb = R.c_bp, ql = R.p_lp, qb = R.p_bp;
        const int32_t gh = (hl * nact) >> 15, gr = (rl * nact) >> 15;
        int32_t rr = 0;
        for (int j = 0; j < OP1_FX_BLOCK; j++) {
            r = r * 1664525u + 1013904223u;
            const int32_t wn = (int32_t)r >> 20;                    /* +-2048 */
            hlp += ((wn - hlp) * 10600) >> 15;                      /* hiss: ~7 kHz low-pass, 300 Hz high-pass */
            hhp += ((hlp - hhp) * 1400) >> 15;
            if (!(j & 7)) rr = pl_onepole(&R.r2, pl_onepole(&R.r1, wn * 16, 1120), 1120);   /* rumble ~30 Hz, at 5.5 kHz */
            int32_t imp = 0;
            if (r < thr || (scratch && j == 0)) {                   /* crackle */
                const uint32_t u = (r * 2654435761u) >> 17;         /* 0 .. 32767 */
                int32_t a = (int32_t)((((u * u) >> 15) * u) >> 15);
                if (scratch && j == 0) a = 12000 + ((dust - 18022) >> 1);
                a = (a * camax) >> 15;
                imp = (r & 0x10000) ? a : -a;
                if (u > 31800) qb += imp * 2;                       /* a big one: a pop's low thump too */
                cr++;
                if (a > camp) camp = a;
            }
            int32_t n = (((hlp - hhp) * gh) + rr * gr) >> 11;
            if (imp | cl | cb | ql | qb) {                          /* the rings, only while a click rings on */
                cl += (16000 * cb) >> 15;                           /* the cartridge's ring, ~3.5 kHz */
                cb += (16000 * (imp - cl - ((14000 * cb) >> 15))) >> 15;
                ql += (1170 * qb) >> 15;                            /* the pop's thump, ~250 Hz */
                qb += (1170 * (-ql - ((9000 * qb) >> 15))) >> 15;
                n += (((imp >> 1) + cb + (qb >> 2)) * nact) >> 15;
                if (!imp && (uint32_t)(cl + 2) < 5 && (uint32_t)(cb + 2) < 5 && (uint32_t)(ql + 2) < 5 && (uint32_t)(qb + 2) < 5)
                    cl = cb = ql = qb = 0;                          /* rung out (its last LSBs: a stuck +-2) */
            }
            nz[j] += n;
        }
        R.rnd = r; R.h_lp = hlp; R.h_hp = hhp; R.c_lp = cl; R.c_bp = cb; R.p_lp = ql; R.p_bp = qb;
    }
    PL_PROF(11);
    /* the needle up: a stopped platter, or no note for 1.5 s and the record's noise gone: exact silence, the filters at
     * rest (their rounding can't leave a tail or a stuck LSB) */
    if (rend) R.idle = 0; else if (R.idle < 100000) R.idle++;
    if (sp == 0 || (R.idle > 1034 && R.act == 0)) {
        if (sp) {
            R.lp1 = R.lp2 = R.hpl = R.sh_lp = R.mid_lp = R.mid_bp = R.tn_l = R.tn_b = R.fb = 0;
            for (int i = 0; i < 4; i++) R.ap[i] = R.ax[i] = 0;
            R.h_lp = R.h_hp = R.r1 = R.r2 = R.c_lp = R.c_bp = R.p_lp = R.p_bp = 0;
        }
        for (int j = 0; j < OP1_FX_BLOCK; j++) nz[j] = 0;
    }
    {
        int32_t pa = 0, ip = 0;                                    /* the block's peak and where */
        for (int j = 0; j < OP1_FX_BLOCK; j++) { const int32_t a = absi(nz[j]); if (a > pa) { pa = a; ip = j; } }
        R.pin = pa;
        const int32_t cg0 = R.cg ? R.cg : 32768;
        int32_t cg1, cgn = OP1_FX_BLOCK;
        const int32_t need = pa > PL_CHORD_T ? (int32_t)(((uint32_t)PL_CHORD_T << 15) / (uint32_t)pa) : 32768;
        if (need < cg0 - (cg0 >> 2)) { cg1 = need; cgn = ip < 31 ? 32 : ip + 1; R.chold = 48; }   /* down: at need by the
                                                     * peak's sample, over 32 at least (a step was a click; the limiter
                                                     * takes an earlier peak) */
        else if (need < cg0) { cg1 = cg0 - ((cg0 - need) >> 3) - 1; R.chold = 48; }   /* a crest a little over: an eighth */
        else if (R.chold > 0) { R.chold--; cg1 = cg0; }
        else { cg1 = cg0 + (cg0 >> 10) + 1; if (cg1 > need) cg1 = need; }   /* up ~6 dB/s */
        R.cg = cg1;
        const int on = cg0 != 32768 || cg1 != 32768;
        const int32_t dcg = on ? ((cg1 - cg0) * 256) / cgn : 0;    /* (one division a block) */
        int32_t cq = cg0 << 8;
        for (int j = 0; j < OP1_FX_BLOCK; j++) {
            int32_t x = nz[j];
            if (on) {
                cq = j < cgn - 1 ? cq + dcg : cg1 << 8;
                x = (x * (cq >> 12)) >> 11;                        /* |x| < 2^19, the gain Q11 */
            }
            const int32_t a = absi(x);
            if (a > 16000) {                                       /* the soft limiter: tanh past the knee */
                const int32_t q = (a - 16000) * 105, i = q >> 16;   /* tanh((a - 16000) / 10000): i / 16 */
                const int32_t t = i >= 128 ? PL_TANH[128] : PL_TANH[i] + (((PL_TANH[i + 1] - PL_TANH[i]) * ((q >> 4) & 4095)) >> 12);
                const int32_t l = 16000 + ((10000 * t) >> 15);
                x = x < 0 ? -l : l;
            }
            bus[j] = (int16_t)x;
            if (a > pk) pk = a < 32767 ? a : 32767;
        }
    }
    PL_PROF(12);
    R.lvl = pk > R.lvl ? pk : R.lvl - (R.lvl >> 4);

    /* ---- for the screen ---- */
    pl_view.angle = R.ang;
    pl_view.speed = pl_speed;
    pl_view.wow = (int16_t)clampi((cents * 128) / 30, -32767, 32767);
    pl_view.level = (int16_t)R.lvl;
    pl_view.arm = (int16_t)R.act;
    pl_view.trem = (int16_t)tg1;
    if (cr && camp > 7) { pl_view.crackles += cr; pl_view.crack_amp = (int16_t)clampi(camp * 75, 0, 32767); }   /* the screen as before the 2026-11-13 level */
    pl_view.brake = R.brake;
    pl_view.rpm = (uint8_t)rpm;
    pl_view.inst = (uint8_t)inst;
    pl_view.pedal = pl_pedal;
    pl_view.phaser = (uint8_t)phaser;
    pl_view.voices = pl_active;
    pl_view.seq++;
}
