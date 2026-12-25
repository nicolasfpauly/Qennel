/* tine_voice.h: TINE's voice kernels and state (included once, by tine.c). Integer only, no libc, no division.
 *
 * Every 128-sample block at 88.2 kHz a voice builds one wave table (256 points below C4, 128 above) from its
 * recording's harmonics and plays it with LUDWIG's oscillator (linear interpolation, the old table crossfaded into the
 * new), plus up to TN_NF free sine oscillators for the inharmonic partials (tine / reed modes, sidebands):
 *   1. magnitudes (tn_mag): each partial's code from the two layers, each layer between its own keyframes (the two
 *      may come from different keys, read at different rates), blended in the log domain, through 2^(-c/16);
 *   2. the harmonics' spectrum (tn_hx): X[k] = amp x the harmonic's fixed phasor (harmonics are exact multiples of
 *      f0, so a phase set at the note start holds); one real inverse FFT (LUDWIG's);
 *   3. the free oscillators (tn_fo): a complex rotation a sample (z = z w), re-anchored every block from a phase
 *      accumulator, summed into fb at 4 x the table's scale (od adds fb >> 4);
 *   4. oscillator + fb, DC blocker and level ramp in one loop (tn_od, LUDWIG's ld_od with fb added).
 * The note starts with the recorded attack (LUDWIG's splice: BFPD8, 4-tap Catmull-Rom read, 10 ms power-normalised
 * crossfade).
 * The Blackfin kernels (tine_kern.S) replace tn_stage_c, tn_s12_c, tn_pack_c, tn_od_c, tn_mag_c, tn_spl_c; the C
 * here is their spec.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef TINE_VOICE_H
#define TINE_VOICE_H
#include <stdint.h>
#include "tine_dsp.h"
#include "tine_types.h"
#include "tine_tables.h"
extern const uint16_t tn_kb[TN_NKF]; extern const uint32_t tn_rcp[TN_NKF];

#define TN_BLK 128
#define TN_TLMAX 256

#ifdef TN_PROF
extern uint32_t tn_pt[8], tn_plast;
#define TN_T(n) do { uint32_t c_; __asm__ volatile ("%0 = CYCLES;" : "=d"(c_)); tn_pt[n] += c_ - tn_plast; tn_plast = c_; } while (0)
#define TN_T0() do { __asm__ volatile ("%0 = CYCLES;" : "=d"(tn_plast)); } while (0)
#else
#define TN_T(n) ((void)0)
#define TN_T0() ((void)0)
#endif

typedef struct {                        /* the L1 lease: the voices' last tables (state) then tables and scratch */
    int16_t tab[6][TN_TLMAX + 2];       /* state: each voice's previous table (3,096 B) */
    uint32_t cs[257];                   /* tn_cs_u */
    uint32_t tw[128];                   /* tn_tw_u */
    int16_t e2[258];                    /* tn_e2 (+1 pad) */
    uint8_t br7[128];
    int16_t X[TN_TLMAX] __attribute__((aligned(4)));        /* TL/2 complex; then the splice's decoded span */
    int16_t tn[TN_TLMAX + 2] __attribute__((aligned(4)));   /* this block's table */
    int16_t amp[TN_KMAX + TN_NF + 2] __attribute__((aligned(4)));
    int16_t fb[TN_BLK] __attribute__((aligned(4)));         /* the free oscillators' block */
    uint32_t cw[256];                                        /* tn_cw_u */
} tn_l1_t;
#define TN_L1_STATE ((uint32_t)sizeof(((tn_l1_t *)0)->tab))

typedef struct {
    const tn_inst_t *in;
    const tn_file_t *fa, *fb, *fs;      /* the layers (fb with weight wl), the splice's */
    int32_t wl;                         /* Q8 */
    int32_t F;                          /* the played increment over OP1_PITCH_INC at the start, Q30 */
    uint32_t A[2], dA[2];               /* each layer's read age (keyframe blocks, Q8) and its step */
    uint16_t ia[2];                     /* their keyframe segments */
    uint32_t nt, ph;                    /* note time (88.2 kHz samples at the platter's speed, Q16); oscillator phase */
    uint16_t K, NI, kset, NA, NB;       /* harmonics played, free oscillators, set up so far; code row lengths */
    uint8_t lgTL, midi, splice, kdone, same, ino, syn, xft;   /* xft: TN_XF_ALT's table phase (tine_core.h) */
    int32_t dcz, gm_prev, gs_prev;
    int32_t law;                        /* the layer law, log2 Q11 */
    int32_t lgs, pull_e, rel, lev, relstep;
    uint32_t sp, sstep;                 /* splice read position, step at the glide's 1 (44.1 kHz samples, Q16) */
    int32_t a0, a1, bs, rho, nx;        /* crossfade window (note samples), the synth's first block, Q15, the join */
    uint32_t phI;
    uint32_t gpos, gstep;               /* glide read position (5 ms steps of the splice file, Q16), its step a block */
    c16 hp[TN_KMAX];                    /* each harmonic's phasor */
    uint32_t fph[TN_NF], fr[TN_NF];     /* free oscillators: phase, ratio (Q16) */
    /* the key-release sound (tine_rel.h; tn_note_release): its recording (0: none), read position and step at speed 1
     * (44.1 kHz samples, Q16), level (log2 Q11, fixed at the release), the level at the note start without the layer law,
     * the time the gate was up (blocks at the platter's speed, Q16), playing (1: from the attack excerpt's end) */
    const tn_rel_t *rr;
    uint32_t rp, rstep;
    int32_t rlg, rbase;
    uint32_t hq;
    uint8_t ron, rpad[3];
} tn_voice_t;

static inline int16_t tn_sat16(int32_t a) { return (int16_t)(a > 32767 ? 32767 : a < -32768 ? -32768 : a); }
static inline int tn_clz(uint32_t x)
{
    int n = 0;
    if (!(x >> 16)) { x <<= 16; n += 16; }
    if (!(x >> 24)) { x <<= 8; n += 8; }
    if (!(x >> 28)) { x <<= 4; n += 4; }
    if (!(x >> 30)) { x <<= 2; n += 2; }
    if (!(x >> 31)) n += 1;
    return n;
}
static int32_t tn_log2(uint32_t x)                                  /* log2(x), Q16 (x > 0) */
{
    const int e = 31 - tn_clz(x);
    const uint32_t m = e >= 16 ? x >> (e - 16) : x << (16 - e);
    const uint32_t i = (m >> 8) & 255, f = m & 255;
    return (e << 16) + (int32_t)(tn_lg[i] + (((tn_lg[i + 1] - tn_lg[i]) * f) >> 8));
}
static uint32_t tn_exp2f(int32_t l)                                 /* 2^(l / 65536), l in [0, 65536), Q30 */
{
    const uint32_t i = (uint32_t)l >> 8, f = (uint32_t)l & 255;
    return tn_x2[i] + (uint32_t)((((uint64_t)(tn_x2[i + 1] - tn_x2[i])) * f) >> 8);
}
static uint32_t tn_exp2(int32_t l)                                  /* 2^(l / 65536) as an integer */
{
    const int32_t e = l >> 16; const uint32_t m = tn_exp2f(l & 0xffff);
    return e >= 30 ? m << (e - 30) : e <= -2 ? 0 : m >> (30 - e);
}
static inline void tn_gain(int32_t lg, int32_t *m, int32_t *sh)    /* gain from log2 Q11: m x 2^-sh */
{
    const int32_t ip = lg >> 11, fq = lg & 2047;
    *m = tn_e2[(2048 - fq) >> 3];
    *sh = 14 - ip;
}

/* ---------------- level: one file's log2 level (Q11) at read age A (Q8 blocks), segment i ---------------- */
static int32_t tn_file_level(const tn_file_t *s, uint32_t A, uint32_t i)
{
    if (i >= TN_NKF - 1) {
        const int32_t ex = (int32_t)((A - ((uint32_t)tn_kb[TN_NKF - 1] << 8)) >> 6);   /* Q2 blocks */
        int32_t l = s->lev[TN_NKF - 1] + (int32_t)(((int64_t)s->slope * ex) >> 8);
        return l < -32768 ? -32768 : l;
    }
    const int32_t wt = (int32_t)(((A - ((uint32_t)tn_kb[i] << 8)) * tn_rcp[i]) >> 16);    /* Q8 */
    return s->lev[i] + (((s->lev[i + 1] - s->lev[i]) * wt) >> 8);
}
static inline uint32_t tn_seg(uint32_t A, uint32_t i)
{
    while (i < TN_NKF - 1 && A >= ((uint32_t)tn_kb[i + 1] << 8)) i++;
    return i;
}
static inline int32_t tn_wt(uint32_t A, uint32_t i)               /* Q8 weight inside segment i (0 after the last) */
{
    return i + 1 < TN_NKF ? (int32_t)(((A - ((uint32_t)tn_kb[i] << 8)) * tn_rcp[i]) >> 16) : 0;
}

/* ---------------- the FFT (LUDWIG's: radix-2 DIT, input bit-reversed, one stage a call) ---------------- */
struct tn_stage { c16 *z; int32_t groups, half; const c16 *tw; int32_t twstep, mode; };
#if defined(__bfin__) && !defined(TN_NO_ASM)
void tn_stage_s(struct tn_stage *);
#define TN_STAGE tn_stage_s
#else
static void tn_stage_c(struct tn_stage *a)
{
    c16 *z = a->z; const int h = a->half, st = a->twstep >> 2;
    for (int g = 0; g < a->groups; g++, z += 2 * h)
        for (int j = 0; j < h; j++) {
            const c16 x = z[j], t = c_cmul(z[j + h], a->tw[j * st]);
            z[j] = c_add(x, t); z[j + h] = c_sub(x, t);
        }
}
#define TN_STAGE tn_stage_c
#endif
struct tn_pack { const c16 *X; c16 *z; const c16 *tw; const uint8_t *br7; int32_t M, twb, rs; };
#if defined(__bfin__) && !defined(TN_NO_ASM)
void tn_pack_s(struct tn_pack *);
#define TN_PACK tn_pack_s
#else
static void tn_pack_c(struct tn_pack *a)
{
    const int M = a->M, st = a->twb >> 2;
    a->z[0] = c_zero();
    for (int k = 1; k < M; k++) {
        const c16 x = a->X[k], y = a->X[M - k];
        const c16 e = c_pack(tn_sat16(c_re(x) + c_re(y)), tn_sat16(c_im(x) - c_im(y)));
        const c16 d = c_pack(tn_sat16(c_re(x) - c_re(y)), tn_sat16(c_im(x) + c_im(y)));
        const c16 o = c_cmul(d, a->tw[k * st]);
        a->z[a->br7[k] >> a->rs] = c_shr(c_pack(tn_sat16(c_re(e) - c_im(o)), tn_sat16(c_im(e) + c_re(o))), 1);
    }
}
#define TN_PACK tn_pack_c
#endif
#if defined(__bfin__) && !defined(TN_NO_ASM)
void tn_s12_s(c16 *z, int32_t M);
#define TN_S12 tn_s12_s
#else
static void tn_s12_c(c16 *z, int32_t M)
{
    for (int g = 0; g < M; g += 4, z += 4) {
        const c16 s0 = c_add(z[0], z[1]), s1 = c_sub(z[0], z[1]), s2 = c_add(z[2], z[3]), s3 = c_sub(z[2], z[3]);
        z[0] = c_add(s0, s2); z[2] = c_sub(s0, s2);
        z[1] = c_pack(tn_sat16(c_re(s1) - c_im(s3)), tn_sat16(c_im(s1) + c_re(s3)));
        z[3] = c_pack(tn_sat16(c_re(s1) + c_im(s3)), tn_sat16(c_im(s1) - c_re(s3)));
    }
}
#define TN_S12 tn_s12_c
#endif
static void tn_rifft(const c16 *X, int lgN, c16 *z, const c16 *tw, const uint8_t *br7)
{
    const int lgM = lgN - 1, M = 1 << lgM;
    struct tn_pack p = { X, z, tw, br7, M, 4 << (8 - lgN), 7 - lgM };
    TN_PACK(&p);
    TN_S12(z, M);
    for (int s = 3; s <= lgM; s++) {
        struct tn_stage a = { z, 1 << (lgM - s), 1 << (s - 1), tw, 4 << (8 - s), 0 };
        TN_STAGE(&a);
    }
}

/* ---------------- oscillator + free oscillators, DC blocker, level ramp ----------------
 * LUDWIG's ld_od with the free oscillators' block fb added: y = sat16(sat16((so (32767 - xw) + sn xw) >> 17) + fb[i]) */
struct tn_od { const int16_t *tn, *to; int16_t *out; uint32_t ph, inc; int32_t z, r, d, osh, sh; const int16_t *fb; };
#if defined(__bfin__) && !defined(TN_NO_ASM)
void tn_od_s(struct tn_od *);
#define TN_OD tn_od_s
#else
static void tn_od_c(struct tn_od *a)
{
    uint32_t ph = a->ph; int32_t xw = 255, z = a->z, r = a->r;
    const int sh = a->sh, fs = 32 - sh;
    for (int i = 0; i < TN_BLK; i++) {
        const uint32_t q = ph >> sh; const int32_t f = (int32_t)((ph << fs) >> 17), g = 32767 - f;
        const int32_t so = (a->to[q] * g + a->to[q + 1] * f) >> 15;
        const int32_t sn = (a->tn[q] * g + a->tn[q + 1] * f) >> 15;
        const int32_t y = tn_sat16(tn_sat16((so * (32767 - xw) + sn * xw) >> 17) + (a->fb[i] >> 4));
        z += y - (z >> 9);
        const int32_t y2 = tn_sat16(y - (z >> 9));
        r += a->d; a->out[i] = tn_sat16((y2 * (r >> 7)) >> a->osh);
        xw += 256; ph += a->inc;
    }
    a->ph = ph; a->z = z; a->r = r;
}
#define TN_OD tn_od_c
#endif

/* ---------------- the splice (LUDWIG's) ---------------- */
struct tn_spl { const int16_t *sb; int16_t *out; int32_t n; uint32_t sp, step; int32_t gm, gs, ws, dws, wy, dwy; const uint32_t *cw; };
#if defined(__bfin__) && !defined(TN_NO_ASM)
void tn_spl_s(struct tn_spl *);
#define TN_SPL tn_spl_s
#else
static void tn_spl_c(struct tn_spl *a)
{
    uint32_t sp = a->sp; int32_t ws = a->ws, wy = a->wy;
    for (int i = 0; i < a->n; i++) {
        const int16_t *p = a->sb + (sp >> 16); const uint32_t *w = a->cw + ((sp >> 9) & 127) * 2;
        int32_t s = (p[0] * (int16_t)w[0] + p[1] * (int16_t)(w[0] >> 16) + p[2] * (int16_t)w[1] + p[3] * (int16_t)(w[1] >> 16)) >> 14;
        s = tn_sat16((s * a->gm) >> a->gs);
        a->out[i] = tn_sat16(((s * (ws >> 9)) >> 14) + ((a->out[i] * (wy >> 9)) >> 14));
        ws += a->dws; wy += a->dwy; sp += a->step;
    }
}
#define TN_SPL tn_spl_c
#endif

/* BFPD8 whole groups (18 bytes: shift, the first sample, 15 second-order residuals) -> 16 samples each, x >> 1 */
#if defined(__bfin__) && !defined(TN_NO_ASM)
void tn_dec16_s(const uint8_t *b, int16_t *o, int32_t groups);
#define TN_DEC16 tn_dec16_s
#else
static void tn_dec16_c(const uint8_t *b, int16_t *o, int32_t groups)
{
    for (; groups > 0; groups--, b += 18, o += 16) {
        const int sh = b[0];
        int32_t x = (int16_t)(b[1] | b[2] << 8), dx = 0;
        o[0] = (int16_t)(x >> 1);
        for (int k = 1; k < 16; k++) { dx += (int32_t)(int8_t)b[2 + k] * (1 << sh); x += dx; o[k] = (int16_t)(x >> 1); }
    }
}
#define TN_DEC16 tn_dec16_c
#endif

/* the release sound's read: tn_spl_c with both weights at 1 (out + s exactly, saturated) */
struct tn_rel { const int16_t *sb; int16_t *out; int32_t n; uint32_t sp, step; int32_t gm, gs; const uint32_t *cw; };
#if defined(__bfin__) && !defined(TN_NO_ASM)
void tn_rel_s(struct tn_rel *);
#define TN_REL tn_rel_s
#else
static void tn_rel_c(struct tn_rel *a)
{
    uint32_t sp = a->sp;
    for (int i = 0; i < a->n; i++) {
        const int16_t *p = a->sb + (sp >> 16); const uint32_t *w = a->cw + ((sp >> 9) & 127) * 2;
        int32_t s = (p[0] * (int16_t)w[0] + p[1] * (int16_t)(w[0] >> 16) + p[2] * (int16_t)w[1] + p[3] * (int16_t)(w[1] >> 16)) >> 14;
        s = tn_sat16((s * a->gm) >> a->gs);
        a->out[i] = tn_sat16(s + a->out[i]);
        sp += a->step;
    }
}
#define TN_REL tn_rel_c
#endif

/* ---------------- magnitudes ----------------
 * per partial q: ca = a0 << 8 + (a1 - a0) wta, cb = b0 << 8 + (b1 - b0) wtb (Q8 codes between each layer's own
 * keyframes), c = ca + ((cb - ca) wl) >> 8, c < 0 -> 0, amp = e2[(c >> 4) & 255] >> (c >> 12) */
struct tn_mag { const uint8_t *a0, *a1, *b0, *b1; int16_t *amp; const int16_t *e2; int32_t K, wta, wtb, wl; };
#if defined(__bfin__) && !defined(TN_NO_ASM)
void tn_mag_s(struct tn_mag *);
#define TN_MAG tn_mag_s
#else
static void tn_mag_c(struct tn_mag *a)
{
    for (int q = 0; q < a->K; q++) {
        const int32_t ca = (a->a0[q] << 8) + (a->a1[q] - a->a0[q]) * a->wta, cb = (a->b0[q] << 8) + (a->b1[q] - a->b0[q]) * a->wtb;
        int32_t c = ca + (((cb - ca) * a->wl) >> 8);
        if (c < 0) c = 0;
        a->amp[q] = (int16_t)((uint16_t)a->e2[(c >> 4) & 255] >> (c >> 12));
    }
}
#define TN_MAG tn_mag_c
#endif

/* the harmonics' spectrum: X[q + 1] = hp[q] x amp[q] (per half, truncated), X[0] and X[K + 1 .. M - 1] = 0 */
static void tn_hx(c16 *X, const c16 *hp, const int16_t *amp, int K, int M)
{
    X[0] = c_zero();
    for (int q = 0; q < K; q++) { const int32_t am = amp[q]; X[q + 1] = c_mul(hp[q], c_pack(am, am)); }
    for (int k = K + 1; k < M; k++) X[k] = c_zero();
}

/* a unit phasor at t (2^32 a turn): LUDWIG's cs table, linear between its 256 steps */
static inline c16 tn_phasor(const c16 *cs, uint32_t t)
{
    const uint32_t ix = t >> 24; const int32_t f = (int32_t)((t >> 9) & 0x7fff);
    const c16 p0 = cs[ix], p1 = cs[ix + 1];
    return c_add(p0, c_mul(c_sub(p1, p0), c_pack(f, f)));
}
/* one free oscillator over the block: z = z w a sample, fb[i] = sat16(fb[i] + re z) (add: 1) or = re z (add: 0) */
#if defined(__bfin__) && !defined(TN_NO_ASM)
void tn_fo_s(int16_t *fb, c16 z, c16 w, int add);
#define TN_FO tn_fo_s
#else
#define TN_FO tn_fo_c
static void tn_fo_c(int16_t *fb, c16 z, c16 w, int add)
{
    if (add) for (int i = 0; i < TN_BLK; i++) { z = c_cmul(z, w); fb[i] = tn_sat16(fb[i] + c_re(z)); }
    else for (int i = 0; i < TN_BLK; i++) { z = c_cmul(z, w); fb[i] = (int16_t)c_re(z); }
}
#endif
#endif
