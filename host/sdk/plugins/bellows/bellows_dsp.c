/* BELLOWS reed voice: a light, physically inspired accordion reed model in Q15 fixed point.
 *
 * Per voice, per sample (the voice runs at 44.1 kHz and fills the 88.2 kHz block by linear interpolation):
 *   three free reeds: A and B are band-limited pulses (a free reed lets the air through in a burst each cycle: two
 *   polyBLEP saws, open 49 % .. 33 % of the cycle, so mostly odd harmonics), B tuned sharp of A by a beat of
 *   0.4 .. 7 Hz (dry .. wet musette, set by the beat as a tuner does; 2 Hz at the default); reed C an octave below
 *   (16', bandoneon) low on REEDS, else an octave above (4'), soft and nearly pure: the 8' + 4' register;
 *   breath noise riding on the reeds' opening;
 *   air pressure drives a cubic soft clip (more pressure = louder and richer, then saturating like a real reed);
 *   the radiated sound: a high shelf (+9.5 dB above ~1 kHz), the reed block's low-pass and a resonant chamber
 *   low-pass at ~3.5 kHz, fitted to a recording of a piano accordion's 8' + 4' register; two wooden body formants
 *   (state-variable band-passes) and, high on BODY, a short swept ensemble delay; a DC blocker.
 * Per block (128 samples): pressure follows the key (attack from BELLOWS, fall after key-up from RELEASE), the
 * player's slow bellows push, small flutter, slow reed drift, the flat-then-true pitch of a reed starting to speak and
 * the slight sag of a reed losing air. Amplitude stays with the stock T2 envelope, applied after render.
 *
 * Copyright (C) 2026 Nola Drift / SammiBabe666. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE). */
#include "op1_plugin.h"
#include "bellows_dsp.h"
#include "bellows_tables.h"

#define Q15 32768
#define SIN(i) (S[(i) & 8191])

/* fixed body formants: Chamberlin f = 2 sin(pi fc / 44100), Q15 */
/* the reed chamber, fitted to a reference recording of a piano accordion's 8' + 4' treble register (see TESTING.md) */
#define TILT 2                    /* radiation shelf: y + 2 (y - lowpassed y), +9.5 dB above ~1 kHz */
#define SHELF_A 4300              /* the shelf's corner, ~1 kHz */
#define SVF_F 15000               /* resonant chamber low-pass, ~3.5 kHz */
#define SVF_Q 40000               /* its damping (1.2: a soft shoulder, no ringing) */
#define F1_COEF 1961              /* 420 Hz at 44.1 kHz */
#define F2_COEF 5824              /* 1250 Hz at 44.1 kHz */
#define LFO_INC 1246612u          /* 0.2 Hz per block (689.06 blocks a second) */
#define ENS_INC 3739835u          /* 0.6 Hz per block */
#define ENS_MID 176               /* ensemble centre delay, samples at 44.1 kHz (4 ms) */
#define ENS_DEPTH 66              /* +-1.5 ms */

static inline int32_t clamp(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : (x > hi ? hi : x); }
static inline uint32_t xs32(uint32_t x) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; return x; }

void bl_note_on(bl_voice_t *v, int index)
{
    v->gate = 1;
    v->need_note = 1;
    if (v->alive && v->press > 1024) {
        /* stolen or re-struck while sounding: keep phases, filters and air, so nothing jumps; the reed re-speaks */
        v->sag = -227;                                   /* -6 cents */
        return;
    }
    uint32_t r = v->rng ? v->rng : 0x9E3779B9u ^ ((uint32_t)index * 0x85EBCA6Bu);
    r = xs32(r);
    v->pa = r; r = xs32(r);
    v->pb = r; r = xs32(r);
    v->pc = r; r = xs32(r);
    v->rng = r;
    v->press = 0;
    v->lp = v->lp2 = v->lp3 = v->sh = v->f1l = v->f1b = v->f2l = v->f2b = 0;
    v->dcx = v->dcy = 0;
    v->prev = 0;
    v->nlp = 0;
    v->sag = -454;                                       /* a reed speaks about 12 cents flat for a few ms */
    v->drift = (int32_t)(int16_t)(r >> 16) >> 9;
    v->lfo = r * 7u;
    v->ens = r * 13u;
    v->ens_d = ENS_MID << 8;
    v->ei = 0;
    for (int i = 0; i < BL_ENS_N; i++)
        v->ens_buf[i] = 0;
    v->alive = 1;
}

void bl_note_off(bl_voice_t *v)
{
    v->gate = 0;
}

int bl_note_of_inc(uint32_t inc)
{
    /* 2^30 * 2^((j - 0.5 + f0) / 12), j = 1..12, where f0 = 0.2344 is where the semitones fall inside a binary octave
     * of the phase increment at 88.2 kHz: the mantissa passes j of them -> j semitones above the octave's base */
    static const uint32_t T[12] = { 1120272077u, 1186886921u, 1257462890u, 1332235525u, 1411454371u, 1495383816u,
                                     1584303965u, 1678511581u, 1778321073u, 1884065547u, 1996097915u, 2114792073u };
    if (inc < 0x10000u) return 0;
    int e = 31;
    while (!(inc & 0x80000000u)) { inc <<= 1; e--; }
    uint32_t m = inc >> 1;                                       /* 2^30 .. 2^31 */
    int j = 0;
    while (j < 12 && m >= T[j]) j++;
    int n = 12 * e + j - 223;                                     /* 440 Hz at 88.2 kHz -> 69 */
    return clamp(n, 0, 127);
}

/* 16 x 16 -> 32 bit multiply: one Blackfin instruction (both operands must fit int16). Written as asm on the Blackfin
 * because GCC, once it proves a value is already in int16 range, drops the cast and falls back to the multi-cycle
 * 32 x 32 multiply. */
#ifdef __bfin__
static inline int32_t m16(int32_t a, int32_t b)
{
    int32_t r;
    __asm__("%0 = %h1 * %h2 (IS);" : "=d"(r) : "d"(a), "d"(b));
    return r;
}
#define M16(a, b) m16((a), (b))
#else
#define M16(a, b) ((int32_t)(int16_t)(a) * (int16_t)(b))
#endif

/* kennel: pass 1's inputs for bl_reeds.S (its K_* offsets follow this layout) */
typedef struct {
    const int32_t *inc;
    uint32_t addA, addB, addC, W, dtA, dtA2;
    int32_t rA;
    uint32_t dtC, dtC2;
    int32_t rC, gA, gBn, gCn;
    const int16_t *sine;
    int32_t low;
} bl_reeds_k;
void bl_reeds(const bl_reeds_k *k, uint32_t *ph, int16_t *tmp);

/* kennel: passes 2 and 3's inputs for bl_post.S (its K_* offsets follow this layout; what its loops load per sample
 * sits below offset 64) */
typedef struct {
    int32_t a, q, f, f1, f2, q1, q2, c1, c2, dry, sat;
    uint32_t nr;
    int32_t p0, dp, nz, wg, G, ddq, dq;
} bl_post_k;
void bl_post(const bl_post_k *k, bl_voice_t *v, int16_t *out);

/* polyBLEP correction for a rising sawtooth's jump at phase 0, Q15: added to the naive saw (phase >> 16) - 32768 it
 * makes the saw band-limited. dt = phase step per sample, dt2 = 2 dt, r = 2^30 / (dt >> 12). One compare when far
 * from the jump (almost every sample): the residual is (1 - t)^2, t = distance to the jump in steps, + after it and
 * - before it. */
static inline int32_t blep(uint32_t ph, uint32_t dt, uint32_t dt2, int32_t r)
{
    uint32_t q = ph + dt;
    if (q >= dt2) return 0;
    int32_t x = (int32_t)(q - dt);                                /* -dt .. dt: before .. after the jump */
    int32_t ax = x < 0 ? -x : x;
    int32_t u = 32768 - (((ax >> 12) * r) >> 15);
    int32_t c = (u * u) >> 15;
    return x < 0 ? -c : c;
}

/* a band-limited pulse, Q14: the saw at phase ph minus the saw at ph + w (the -32768s cancel) */
static inline int32_t pulse(uint32_t ph, uint32_t w, uint32_t dt, uint32_t dt2, int32_t r)
{
    uint32_t p2 = ph + w;
    return ((int32_t)(ph >> 16) - (int32_t)(p2 >> 16) + blep(ph, dt, dt2, r) - blep(p2, dt, dt2, r)) >> 2;
}

void bl_render(bl_voice_t *v, int16_t *out, const int16_t *k, const int32_t *inc, int32_t vel, int32_t trim)
{
    const int16_t *S = OP1_SINE_TABLE;
    const int32_t b = clamp(k[0], 0, 32767), g = clamp(k[1], 0, 32767);
    const int32_t w = clamp(k[2], 0, 32767), o = clamp(k[3], 0, 32767);
    v->ticks++;

    /* ---- air: where the pressure goes this block (Q15, 1.0 = the most a player can push) ---- */
    uint32_t r = xs32(v->rng);
    int32_t pt = 10923 + (M16(b, 21845) >> 15);              /* BELLOWS: 0.33 .. 1.0 */
    pt = M16(pt, 22938 + (M16(vel, 9830) >> 15)) >> 15;          /* velocity: 0.7 .. 1.0 */
    v->lfo += LFO_INC;
    pt += M16(pt, M16(SIN(v->lfo >> 19), 819) >> 15) >> 15;       /* the player's slow push, +-2.5 % */
    pt += M16(pt, M16(r >> 16, 197) >> 15) >> 15;                /* flutter, +-0.6 % */
    pt = clamp(pt, 0, 32767);
    const int32_t p0 = v->press;
    int32_t p1;
    if (v->gate) {
        int32_t ka = 1167 + (M16(b, 4272) >> 15);                 /* 40 ms soft .. 8 ms forceful */
        p1 = p0 + (M16(pt - p0, ka) >> 15);
        v->sag = M16(v->sag, 27853) >> 15;                        /* settles to pitch in ~10 ms */
    } else {
        int32_t i = o >> 10, fr = o & 1023;                       /* RELEASE: 15 ms .. 2.5 s */
        int32_t kr = BL_REL_K[i] + (((BL_REL_K[i + 1] - BL_REL_K[i]) * fr) >> 10);
        p1 = M16(p0, kr) >> 15;
        if (p1 < 8) p1 = 0;
        int32_t st = -(M16(23831 - (p1 < 23831 ? p1 : 23831), 1665) >> 17);   /* up to -8 cents as the air goes */
        v->sag += (st - v->sag) >> 3;
    }
    p1 = clamp(p1, 0, 32767);
    v->press = p1;
    v->drift += (int32_t)(int16_t)(r >> 16) >> 9;
    v->drift -= v->drift >> 7;
    v->drift = clamp(v->drift, -114, 114);                        /* +-3 cents */
    r = xs32(r);
    v->rng = r;

    /* ---- reeds: REEDS sets the detune, the third reed and the brightness ---- */
    const int32_t sd = v->sag + v->drift;
    /* musette tuning is set by the beat, not by cents, as an accordion tuner does: B sharp of A by 0.4 Hz (dry) ..
     * 2 Hz (the default, a gentle swing) .. 7 Hz (wet musette), at most 35 cents in the bass */
    const int32_t gg = M16(g, g) >> 15;
    int32_t beat = 38957 + ((gg * 10044) >> 9);                   /* phase step per 44.1 kHz sample, 97392 = 1 Hz */
    const uint32_t i0 = (uint32_t)inc[0];
    const int32_t ih0 = (int32_t)((i0 * 2u) >> 16);
    if (beat > ih0 * 1338) beat = ih0 * 1338;
    const int32_t gB = g < 8192 ? M16(g, 26214) >> 13 : 26214;    /* B's level: 0 .. 0.8 */
    /* the third reed: low on REEDS an octave below (16', bandoneon); from 30 % up an octave above (4'), a soft, nearly
     * pure reed at 0.55 of A's level from 45 %: the 8' + 4' sound of a piano accordion's main treble register */
    const int low = g < 9830;
    const int32_t gC = low ? (9830 - g) * 2 : clamp((g - 9830) * 4, 0, 18000);  /* 0.6 .. 0 .. 0.55 */
    int32_t norm = (int32_t)(((uint32_t)1 << 30) / (uint32_t)(Q15 + gB + gC));            /* Q15 */
    if (norm > 32767) norm = 32767;
    const int32_t gA = norm >> 1, gBn = M16(gB, norm) >> 16, gCn = M16(gC, norm) >> 16;   /* Q14 mix gains */
    const int32_t pmid = (p0 + p1) >> 1;
    const int32_t pf = 18022 + (M16(pmid, 14746) >> 15);          /* 0.55 .. 1 */
    /* a free reed lets the air through in a burst each cycle: a band-limited pulse wave (two polyBLEP saws), open
     * 49 % of the cycle (hollow, nearly only odd harmonics, like a real 8' reed; 48 % at the default) to 33 % at the
     * top of REEDS (nasal) */
    const int32_t g4 = M16(gg, gg) >> 15;
    const uint32_t W = 2104533975u - (uint32_t)g4 * 20972u;
    const uint32_t dtA = (uint32_t)(ih0 << 16) + (uint32_t)(ih0 * sd);   /* the block's phase step per 44.1 kHz sample */
    const int32_t rA = (int32_t)((1u << 30) / ((dtA >> 12) | 1u));   /* 1 / step for the BLEP's position (Q15 out) */
    const uint32_t dtC = low ? dtA >> 1 : dtA;
    const int32_t rC = low ? rA * 2 : rA;
    const uint32_t dtA2 = dtA * 2, dtC2 = dtC * 2;
    const int32_t nz = 1311 + (M16(32767 - b, 5243) >> 15);      /* breath: 0.04 .. 0.2 of the air */

    /* ---- body: WHITE ---- */
    int32_t a = 10000 + (M16(w, 9000) >> 15) + (M16(g, 5000) >> 15);   /* reed block low-pass, ~2.5 .. 6 kHz */
    a = clamp(M16(a, pf) >> 15, 1200, 30000);                    /* darker as the air fails */
    const int32_t q1 = 21845 - (M16(w, 16384) >> 15), q2 = 27307 - (M16(w, 19115) >> 15);
    const int32_t dry = 32767 - (M16(w, 6554) >> 15);
    const int32_t m1 = w >> 1, m2 = M16(w, 26214) >> 15;
    const int32_t wg = w > 16384 ? M16(w - 16384, 22938) >> 15 : 0;
    v->ens += ENS_INC;
    const int32_t d1 = (ENS_MID << 8) + (M16(SIN(v->ens >> 19), ENS_DEPTH) >> 7);   /* Q8 samples, 2.5 .. 5.5 ms */
    int32_t dq = v->ens_d;
    const int32_t ddq = (d1 - dq) >> 6;
    v->ens_d = d1;

    /* ---- level: velocity, preset trim, headroom for six voices ---- */
    int32_t G = ((((19661 + (M16(vel, 13107) >> 15)) * trim) >> 13) * 5400) >> 15;   /* 0.16: headroom for six voices */
    G = clamp(G, 0, 32767);

    /* pitch offsets (speaking, closing, drift, B's detune) as phase steps per 44.1 kHz sample, from the block's first
     * increment: they are a few cents, so a glide within the block does not matter */
    const uint32_t addA = (uint32_t)(ih0 * sd), addB = addA + (uint32_t)beat;
    const uint32_t addC = low ? addA : addA * 2;
    const int32_t c1 = M16(q1, m1) >> 15, c2 = M16(q2, m2) >> 15;  /* formant mix gains with their Q folded in */
    int16_t *tmp = out + BL_BLOCK / 2;                            /* the block's upper half holds 64 work values */

    /* kennel: the three passes below compute exactly what the author's three loops did (test/bl_check.c proves it
     * sample for sample against the original), split into shorter loops that fit the Blackfin's registers: pass 1 is
     * specialised for the 16' and the 4' third reed, passes 2 and 3 each run as two loops through the work values. */

    /* pass 1: the three reeds -> mix (Q14); on the Blackfin bl_reeds.S's bl_reeds, the same arithmetic */
#ifdef __bfin__
    {
        const bl_reeds_k rk = { inc, addA, addB, addC, W, dtA, dtA2, rA, dtC, dtC2, rC, gA, gBn, gCn, S, low };
        bl_reeds(&rk, &v->pa, tmp);
    }
#else
    {
        uint32_t pa = v->pa, pb = v->pb, pc = v->pc;
        if (low) {                                                /* 16' reed: half A's step, a pulse */
            for (int j = 0; j < BL_BLOCK / 2; j++) {
                const uint32_t ic = (uint32_t)inc[2 * j] + (uint32_t)inc[2 * j + 1];
                pa += ic + addA;
                pb += ic + addB;
                pc += (ic >> 1) + addC;
                int32_t ya = pulse(pa, W, dtA, dtA2, rA);
                int32_t yb = pulse(pb, W, dtA, dtA2, rA);
                int32_t yc = pulse(pc, W, dtC, dtC2, rC);
                tmp[j] = (int16_t)((ya * gA + yb * gBn + yc * gCn) >> 14);
            }
        } else {                                                  /* 4' reed: double A's step, a sine */
            for (int j = 0; j < BL_BLOCK / 2; j++) {
                const uint32_t ic = (uint32_t)inc[2 * j] + (uint32_t)inc[2 * j + 1];
                pa += ic + addA;
                pb += ic + addB;
                pc += (ic << 1) + addC;
                int32_t ya = pulse(pa, W, dtA, dtA2, rA);
                int32_t yb = pulse(pb, W, dtA, dtA2, rA);
                int32_t yc = SIN(pc >> 19) >> 1;
                tmp[j] = (int16_t)((ya * gA + yb * gBn + yc * gCn) >> 14);
            }
        }
        v->pa = pa; v->pb = pb; v->pc = pc;
    }
#endif

#ifdef __bfin__
    /* passes 2 and 3 on the Blackfin: bl_post.S's bl_post, the same arithmetic as the C below */
    {
        const bl_post_k pk = { a, SVF_Q, SVF_F, F1_COEF, F2_COEF, q1, q2, c1, c2, dry, (int32_t)0x80010000u, r,
                               p0, (p1 - p0) >> 6, nz, wg, G, ddq, dq };
        bl_post(&pk, v, out);
    }
#else
    /* pass 2a: breath, pressure into the reed's soft clip (the clip's output fits 16 bits: |y| <= 16384) */
    {
        int32_t nlp = v->nlp, p = p0;
        uint32_t nr = r;
        const int32_t dp = (p1 - p0) >> 6;
        for (int j = 0; j < BL_BLOCK / 2; j++) {
            int32_t x = tmp[j];
            nr ^= nr << 13; nr ^= nr >> 17; nr ^= nr << 5;
            nlp += M16(((int32_t)nr >> 18) - nlp, 16000) >> 15;
            x += M16(M16(nlp, 16384 + (x >> 1)) >> 15, nz) >> 15; /* breath through the opening reeds */
            x = clamp(x, -32767, 32767);
            p += dp;
            int32_t u = M16(x, M16(p, 28836) >> 15) >> 14;       /* drive: 1.76 x pressure, Q14 */
            u = clamp(u, -24576, 24576);                          /* +-1.5 */
            int32_t u3 = M16(M16(u, u) >> 15, u) >> 13;
            tmp[j] = (int16_t)(u - (M16(u3, 4855) >> 15));      /* u - 4/27 u^3, Q14 */
        }
        v->nlp = nlp; v->rng = nr;
    }

    /* pass 2b: the radiation shelf and the reed chamber's low-pass (Q14 out) */
    {
        int32_t lp = v->lp, lp2 = v->lp2, lp3 = v->lp3, sh = v->sh;
        for (int j = 0; j < BL_BLOCK / 2; j++) {
            int32_t y = tmp[j];
            /* what the ear gets is the air's rate of change, so the reed is brighter than its airflow: a high shelf
             * (+SHELF_DB above ~1 kHz) gives it its edge in the 1 .. 4 kHz range, then the reed block and grille cut
             * hard above it (three poles) */
            sh += M16(y - sh, SHELF_A) >> 15;
            int32_t z = y + TILT * (y - sh);
            lp += ((z - lp) * a) >> 15;
            lp2 += (SVF_F * lp3) >> 15;                           /* resonant two-pole (lp2 low-pass, lp3 band) */
            lp3 += (SVF_F * (lp - lp2 - ((SVF_Q * lp3) >> 15))) >> 15;
            tmp[j] = (int16_t)clamp(lp2 >> 1, -32767, 32767);     /* half scale: headroom */
        }
        v->lp = lp; v->lp2 = lp2; v->lp3 = lp3; v->sh = sh;
    }

    /* pass 3a: wooden body (two formants) */
    {
        int32_t f1l = v->f1l, f1b = v->f1b, f2l = v->f2l, f2b = v->f2b;
        for (int j = 0; j < BL_BLOCK / 2; j++) {
            int32_t lp = tmp[j];
            /* formant states run past 16 bits at resonance: these products stay 32 x 32 */
            f1l += (F1_COEF * f1b) >> 15;
            f1b += (F1_COEF * (lp - f1l - ((q1 * f1b) >> 15))) >> 15;
            f2l += (F2_COEF * f2b) >> 15;
            f2b += (F2_COEF * (lp - f2l - ((q2 * f2b) >> 15))) >> 15;
            int32_t t = (M16(lp, dry) >> 15) + ((f1b * c1) >> 15) + ((f2b * c2) >> 15);
            tmp[j] = (int16_t)clamp(t, -32767, 32767);
        }
        v->f1l = f1l; v->f1b = f1b; v->f2l = f2l; v->f2b = f2b;
    }

    /* pass 3b: ensemble, DC blocker, level; each value fills two output samples */
    {
        int32_t dcx = v->dcx, dcy = v->dcy, prev = v->prev;
        uint32_t ei = v->ei;
        int16_t *eb = v->ens_buf;
        for (int j = 0; j < BL_BLOCK / 2; j++) {
            int32_t t = tmp[j];                                   /* read before out[2j], out[2j+1] are written */
            eb[ei] = (int16_t)t;
            dq += ddq;
            uint32_t ri = (ei - (uint32_t)(dq >> 8)) & (BL_ENS_N - 1);
            int32_t fr = dq & 255;
            int32_t e = (M16(eb[ri], 256 - fr) + M16(eb[(ri - 1) & (BL_ENS_N - 1)], fr)) >> 8;
            t += M16(e, wg) >> 15;                                /* the ensemble's second reed bank */
            ei = (ei + 1) & (BL_ENS_N - 1);
            dcy += (t - dcx) * 256 - (dcy >> 8);                 /* ~27 Hz DC blocker, state in Q8: no limit cycle */
            dcx = t;
            int32_t o2 = M16(clamp(dcy >> 8, -32767, 32767), G) >> 13;   /* Q14 at half scale -> Q15, level */
            o2 = clamp(o2, -32767, 32767);
            out[2 * j] = (int16_t)((prev + o2) >> 1);
            out[2 * j + 1] = (int16_t)o2;
            prev = o2;
        }
        v->dcx = dcx; v->dcy = dcy; v->prev = prev;
        v->ei = (uint16_t)ei;
    }
#endif
    if (v->need_note) { v->note = (uint8_t)bl_note_of_inc(i0); v->need_note = 0; }
    if (!v->gate && p1 == 0) v->alive = 0;
}
