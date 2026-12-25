/* tine_core.h: TINE's voice, independent of the plugin shell (tine.c is a test shell; PLATTER will include this):
 * note start and one block, the layer law, the splice. Included once; the includer includes tine_data.h first.
 *
 *   tn_note_start(v, ino, inc_key, inc_now, vel, bark)   ino 0 Rhodes / 1 Wurlitzer / 2 Pianet / 3 Clavinet; inc_key: the key's pitch (88.2 kHz
 *                                                        increment, R246's target 0xFF8012D4[v], never a glide's
 *                                                        start; it picks the recordings); inc_now: OP1_PITCH_INC now
 *                                                        (the pitch played; pass the same word to tn_note_block every
 *                                                        block, a portamento's slide included); vel 1..127; bark 0..32767
 *   tn_note_block(v, L, tab, out, inc_now, speed, gate)  one 128-sample block at 88.2 kHz, dry and mono; speed: the
 *                                                        platter's factor, Q16 (65536 normal, 0 stopped): it scales
 *                                                        the pitch and the note's time (keyframes, excerpt, glide,
 *                                                        crossfade, damper); returns 1 when the voice is done
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef TINE_CORE_H
#define TINE_CORE_H
#include "tine_voice.h"
#include "tine_rel.h"
#ifndef TN_INST                         /* an includer may keep the instruments elsewhere (PLATTER: a file each) */
#define TN_INST(ino) (&tn_insts[ino])
#define TN_RELSET(ino) (&tn_relsets[ino])
#endif

#define TN_LOUD 3584                    /* LUDWIG's +10.5 dB (log2 Q11) on the 8192 scale */
#define TN_OS_LG2 ((13 << 11) + TN_LOUD) /* log2 of the output scale (Q11): a recording's full scale -> 8192 x 2^1.75 */
#define TN_LG_ST 24576                  /* log2 of the table scale S_T = 4096, Q11 */
#define TN_LGOS ((int32_t)TN_OS_LG2 - TN_LG_ST)
#define TN_RAIL 28672                   /* the synth's block limiter: table peak x gain at most 7/8 of full scale */
#define TN_PULL_DECAY 32295             /* e^(-1.451 ms / 100 ms), Q15 */
#define TN_XF_INV 2435009               /* 2^15 x 2^16 / 882: the 10 ms crossfade's u (Q15) a sample, Q16 */
#define TN_LG20K 1956854                /* log2(20 kHz as an 88.2 kHz increment), Q16 */
#define TN_FLOOR (-31744)               /* -93 dB (log2 Q11): the voice is done */
#define TN_GSTEP 19022                  /* a block (128 / 88200 s) in 5 ms glide steps, Q16 */
#define TN_PCHUNK 48
/* TN_XF_ALT (compile-time, output-changing): during the attack crossfade a voice rebuilds its harmonic table (magnitudes,
 * spectrum, IFFT) every other block; the phase flips every block from the note start, its first value alternating with
 * the note start's order, so a chord struck at once splits its rebuilds between the blocks (3 / 3 for six voices,
 * whichever block each voice's crossfade starts on). A skipped block plays the voice's last table through (the oscillator's
 * crossfade from it to itself), the next rebuild crossfades from it to the new one; the free oscillators, the level and
 * the splice are made every block. On by default (owner's ear to confirm: MR-STFT to the recordings unchanged at 0.01 dB,
 * the residual against 0 at most -51.5 dB of the note over its first 100 ms, arch/tine.md); 0: every block (bit-identical
 * to the voice before the option) */
#ifndef TN_XF_ALT
#define TN_XF_ALT 1
#endif
#if TN_XF_ALT
static uint8_t tn_xf_n;                 /* note starts so far (the first rebuild phase) */
#endif
#define TN_LG440 1595988                /* log2(21426141, A4's increment), Q16: tn_log2's value, checked by the host test */

/* ---------------- the layer law: all of its numbers here, to be set by ear ----------------
 * BARK (0..32767) sets the layer a full-velocity hit lands on: 0 the softest layer, 32767 the hardest. A softer key
 * moves down from there toward the softest layer: position = top x (vel / 127)^1 (TN_VEL_LAYER: Q8 share of the way
 * down at velocity 1, 256 = all of it). The level: each layer's own (tn_law, dB as log2 Q11; the recordings are
 * normalised, so this is ours: the prototype's 20 log10(v / 127) at each layer's sfz velocity centre, Rhodes 24, 60,
 * 84, 103.5, 119.5, Wurlitzer 19, 51.5, 77.5, 108.5, Pianet 41.5, 105; the Clavinet's one take is played as two identical
 * layers on the Pianet's ladder, so BARK and velocity set its level only), blended between the two layers, plus TN_VEL_DB x 20 log10(vel /
 * 127) (Q8: 128 = half of it; the layers already carry most of the loudness). */
static const int16_t tn_law[TN_NINST][TN_NLMAX] = { { -4932, -2211, -1225, -612, -170 }, { -5613, -2653, -1463, -476, -476 },
                                                    { -3300, -561, -561, -561, -561 }, { -3300, -561, -561, -561, -561 } };
#define TN_VEL_LAYER 256
#define TN_VEL_DB 128
static void tn_layer_law(int ino, int NL, int32_t bark, int32_t vel, int32_t *pos, int32_t *lg)
{
    const int32_t top = (bark * ((NL - 1) * 256) + 16384) >> 15;             /* Q8 layers (rounded: 32767 lands on the top) */
    const int32_t down = (((127 - vel) * 516) >> 8) * TN_VEL_LAYER >> 8;     /* Q8 of the way down: (127 - vel) / 126 */
    int32_t p = top - ((top * down) >> 8);
    if (p < 0) p = 0; else if (p > (NL - 1) * 256) p = (NL - 1) * 256;
    *pos = p;
    int i0 = p >> 8; if (i0 > NL - 2) i0 = NL - 2;
    const int32_t wl = p - (i0 << 8);
    const int32_t vl = (tn_log2((uint32_t)vel) - tn_log2(127)) >> 5;         /* log2 (vel / 127), Q11 */
    *lg = tn_law[ino][i0] + (((tn_law[ino][i0 + 1] - tn_law[ino][i0]) * wl) >> 8) + ((vl * TN_VEL_DB) >> 8);
}

/* the glide's factor now (Q30): the splice file's curve at gpos, linear between its 5 ms steps, 1 after it */
static uint32_t tn_glide(const tn_voice_t *v)
{
    const tn_file_t *s = v->fs;
    const uint32_t i = v->gpos >> 16;
    if (!s->ng || i >= s->ng) return 1u << 30;
    const int32_t g0 = s->glide[i], g1 = i + 1 < s->ng ? s->glide[i + 1] : 0, f = (int32_t)((v->gpos >> 8) & 255);
    const int32_t c = g0 * 256 + (g1 - g0) * f;                           /* half-cents, Q8 */
    return tn_exp2((30 << 16) + ((c * 7) >> 6));                          /* log2 Q16 = c / 2400 x 65536 = c x 27.307 */
}

/* the partials' phasors: harmonic k starts where it reaches the excerpt's phase at the played sample nx (the
 * oscillator's phase there is phI); TN_PCHUNK a block from block 1 */
static void tn_partials(tn_voice_t *v, const c16 *cs)
{
    const tn_file_t *s = v->fs;
    int q = v->kset, end = q + TN_PCHUNK < v->K ? q + TN_PCHUNK : v->K;
    for (; q < end; q++) v->hp[q] = tn_phasor(cs, ((uint32_t)s->ph[q] << 24) - (uint32_t)(q + 1) * v->phI);
    v->kset = (uint16_t)q;
    if (q >= v->K) v->kdone = 1;
}

static void tn_note_start(tn_voice_t *v, int ino, uint32_t inc_key, uint32_t inc_now, int32_t vel, int32_t bark)
{
    if (!inc_key) inc_key = inc_now;
    const int32_t lg = tn_log2(inc_key ? inc_key : 1);
    int32_t m = 69 + (((lg - TN_LG440) * 12 + 32768) >> 16);
    if (m < 0) m = 0; else if (m > 127) m = 127;
    v->midi = (uint8_t)m;
    v->F = 1 << 30;   /* the pitch follows inc_now every block (a portamento's slide included); inc_key picks the data.
                       * Stage 1 set F = key / inc_now here, which a glide then multiplied in again: two octaves sharp */
    v->ino = (uint8_t)ino;
    const tn_inst_t *in = TN_INST(ino); v->in = in;
    const int NL = in->NL;
    if (vel < 1 || vel > 127) vel = 127;
    if (bark < 0) bark = 0; else if (bark > 32767) bark = 32767;
    int32_t p, law; tn_layer_law(ino, NL, bark, vel, &p, &law);
    int i0 = p >> 8; if (i0 > NL - 2) i0 = NL - 2;
    int32_t wl = p - (i0 << 8);
    const tn_file_t *fa = &in->files[in->map[m * NL + i0]], *fb = &in->files[in->map[m * NL + i0 + 1]];
    if (wl >= 256) { fa = fb; wl = 0; }
    if (!wl) fb = fa;
    v->fa = fa; v->fb = fb; v->wl = wl;
    v->fs = wl < 128 ? fa : fb;
    v->same = (uint8_t)(fa->key == fb->key);
    v->law = law;
    const uint32_t ra = tn_exp2((16 << 16) + lg - fa->lgf), rb = tn_exp2((16 << 16) + lg - fb->lgf);
    const tn_file_t *fs = v->fs; const uint32_t rs = fs == fa ? ra : rb;
    v->A[0] = v->A[1] = 0; v->ia[0] = v->ia[1] = 0; v->dA[0] = ra >> 8; v->dA[1] = rb >> 8;
    v->NA = (uint16_t)(fa->N + fa->NI); v->NB = (uint16_t)(fb->N + fb->NI);
    /* partials */
    v->lgTL = (uint8_t)(m < 60 ? 8 : 7);
    int K = fa->N < fb->N ? fa->N : fb->N;
    const int M = 1 << (v->lgTL - 1);
    if (K > M - 1) K = M - 1;
    {   const int32_t l = TN_LG20K - lg;                                       /* 20 kHz / f0 */
        const int32_t hm = l <= 0 ? 0 : (int32_t)tn_exp2(l);
        if (K > hm) K = hm; }
    if (K < 1) K = 1;
    v->K = (uint16_t)K; v->kset = 0; v->kdone = 0;
    v->NI = fs->NI;
    /* splice: the recording's first Ls (its own key's register) read at rs, crossfade over its last 10 ms */
    const int fk = fs->key;
    const int32_t Ls = fk < 48 ? 2205 : fk < 84 ? 1764 : 1323;                 /* 44.1 kHz samples of the recording */
    const uint32_t rinv = tn_exp2((16 << 16) + fs->lgf - lg);                 /* 1 / rs, Q16 */
    v->a1 = (int32_t)(((uint32_t)(2 * Ls) * rinv) >> 16);
    v->a0 = v->a1 - 882; if (v->a0 < 0) v->a0 = 0;
    v->bs = (v->a0 >> 7) - 1; if (v->bs < 0) v->bs = 0;
    v->splice = (uint8_t)(rs < 150733);                                       /* r < 2.3: the span (127 x 1.15 + 4, + 30 to whole groups) fits X */
    if (!v->splice) { v->a0 = v->a1 = 0; v->bs = 0; }
    v->sp = 0; v->sstep = rs >> 1;
    v->rho = fs->rho;
    v->pull_e = v->splice ? (int32_t)tn_exp2((15 << 16) + fs->pull * 32) - 32768 : 0;
    {   const uint32_t As0 = (uint32_t)(((uint64_t)(uint32_t)v->a1 * ra) >> 15), As1 = (uint32_t)(((uint64_t)(uint32_t)v->a1 * rb) >> 15);
        const int32_t la = tn_file_level(fa, As0, tn_seg(As0, 0)), lb = tn_file_level(fb, As1, tn_seg(As1, 0));
        const int32_t lbl = la + (((lb - la) * wl) >> 8), ls = fs == fa ? la : lb;
        v->lgs = fs->sgain + (lbl - ls) + v->law + TN_OS_LG2 - (14 << 11); }
    v->nx = (int32_t)(((uint32_t)fs->xc * rinv + 32768u) >> 16);
    /* the oscillator's phase at the join, unwrapped (turns, Q32): the harmonics take it mod 1 (v->phI), but a free
     * oscillator's non-integer ratio needs the whole turns too: (P x fr) = P x int(fr) + (P x frac(fr)) >> 16 */
    uint64_t P;
    {   const uint32_t inc = (uint32_t)(((uint64_t)inc_now * (uint32_t)v->F) >> 30);
        P = (uint64_t)inc * (uint32_t)(((uint64_t)(uint32_t)v->nx * (uint32_t)fs->gmean + 32768u) >> 16);
        v->phI = (uint32_t)P; }
    /* free oscillators: the splice file's ratios, each at the excerpt's phase at nx */
    for (int j = 0; j < v->NI; j++) {
        const uint32_t fr = (uint32_t)fs->h[j];
        v->fr[j] = fr;
        v->fph[j] = ((uint32_t)fs->ph[fs->N + j] << 24) - ((uint32_t)P * (fr >> 16) + (uint32_t)((P * (fr & 0xffff)) >> 16));
    }
    v->gpos = 0; v->gstep = (uint32_t)(((uint64_t)rs * TN_GSTEP) >> 16);
#if TN_XF_ALT
    v->xft = (uint8_t)(tn_xf_n++ & 1);
#endif
    v->ph = 0; v->nt = 0; v->syn = 0; v->dcz = 0; v->rel = 0; v->gm_prev = 0; v->gs_prev = 0; v->lev = -32768;
    v->relstep = in->rel[m];
    /* the key-release sound: the sfz's region of this key, read at the key's pitch over its centre's (the Clavinet) or
     * at its own pitch on every key (the Pianet's pitch_keytrack=0); none where that rate is 2.3 or more (X's span, as
     * the excerpt). Its level: the region's volume over the note's, the note file's raw-to-voice gain (the excerpt's
     * scale), the stored scale; the layer law and the time held come at the release (tn_note_release) */
    v->rr = 0; v->ron = 0; v->hq = 0; v->rp = 0;
    {   const tn_relset_t *R = TN_RELSET(ino);
        if (R->r) {
            const tn_rel_t *r = &R->r[R->map[m]];
            const uint32_t rr = r->lgc ? tn_exp2((16 << 16) + lg - r->lgc) : 65536u;
            if (rr < 150733) {
                v->rr = r; v->rstep = rr >> 1;
                v->rbase = r->vol + R->fg[fs - in->files] + r->sgain + TN_OS_LG2 - (14 << 11);
            }
        } }
}

/* the key let go (the damper falls; call it once, on a real gate-off: not for a voice faded out to make room). The
 * release sound starts at the next block, or where the attack excerpt ends when the note is let go inside it (never two
 * excerpt reads in one block), mixed on top of the voice. Its level is fixed here: the layer law as it is now (a shell's
 * trims added to law count) and the sfz's rt_decay, 6 dB a second the note was held */
static void tn_note_release(tn_voice_t *v)
{
    if (!v->rr || v->ron) return;
    const int32_t lg = v->rbase + v->law - (int32_t)(((uint64_t)v->hq * TN_RT_DECAY) >> 32);
    if (lg < TN_FLOOR) return;
    v->rlg = lg > (1 << 11) + TN_LOUD ? (1 << 11) + TN_LOUD : lg; v->rp = 0; v->ron = 1;
}
/* drop a release sound that has not started yet (a re-struck key's fade); one already playing goes on */
static inline void tn_release_cancel(tn_voice_t *v) { if (v->ron && !v->rp) v->ron = 0; }

/* ---------------- the splice (LUDWIG's ld_decode, ld_xw, ld_splice_mix; positions in note time) ---------------- */
static void tn_decode(const uint8_t *g, int32_t n, int32_t i0, int32_t i1, int16_t *sb)
{
    int32_t i = i0;
    for (; i < 0 && i <= i1; i++) sb[i - i0] = 0;
    while (i <= i1 && i < n) {
        const uint8_t *b = g + (i >> 4) * 18; const int sh = b[0];
        if (!(i & 15) && i + 15 <= i1 && i + 15 < n) {                  /* whole groups: no bounds per sample */
            int32_t m = 1;
            while (i + 16 * m + 15 <= i1 && i + 16 * m + 15 < n) m++;
            TN_DEC16(b, sb + (i - i0), m);
            i += 16 * m; continue;
        }
        int32_t x = (int16_t)(b[1] | b[2] << 8), dx = 0;                 /* second-order: x[k] = x[k-1] + dx + r << sh */
        const int32_t gs = i & ~15;
        for (int k = 0; k < 16 && gs + k <= i1; k++) {
            if (k) { const int32_t r = (int32_t)(int8_t)b[2 + k] * (1 << sh); dx += r; x += dx; }
            if (gs + k >= i) sb[gs + k - i0] = (int16_t)(gs + k < n ? x >> 1 : 0);
        }
        i = gs + 16;
    }
    for (; i <= i1; i++) sb[i - i0] = 0;
}
static void tn_xw(const tn_voice_t *v, int32_t n, int32_t *ws, int32_t *wy)
{
    const int32_t t = n - v->a0;
    const int32_t u = t <= 0 ? 0 : t >= 882 ? 32768 : (t * (TN_XF_INV >> 4)) >> 12;
    const int32_t x = 32768 - ((((32768 - v->rho) * 2) * ((u * (32768 - u)) >> 15)) >> 15);
    const int32_t i = (x - 16384) >> 8, f = (x - 16384) & 255;
    const int32_t y = tn_isq[i] + (((tn_isq[i + 1] - tn_isq[i]) * f) >> 8);
    *ws = ((32768 - u) * y) >> 6; *wy = (u * y) >> 6;
}
/* the block's samples until note time a (88.2 kHz note samples), at speed s (invs = 2^32 / s): clamped to 0 .. 129 */
static inline int32_t tn_until(uint32_t nt, int32_t a, uint32_t invs)
{
    const int64_t d = ((int64_t)a << 16) - (int64_t)nt;
    if (d <= 0) return d < 0 ? -1 : 0;
    const int64_t e = (d * (int64_t)invs) >> 32;
    return e > 129 ? 129 : (int32_t)e;
}
static void tn_splice_mix(tn_voice_t *v, tn_l1_t *L, int16_t *out, uint32_t step, uint32_t s, uint32_t invs)
{
    const tn_file_t *ss = v->fs; const uint8_t *g = v->in->splice + ss->soff; const int32_t n = ss->sn;
    const int32_t i0 = (int32_t)(v->sp >> 16) - 1;
    const int32_t i1 = (int32_t)((v->sp + 127 * step) >> 16) + 2;
    /* decoded whole groups at a time (16-aligned; tn_decode's fast path) into X, free once the table is made */
    const int32_t g0 = i0 & ~15, g1 = i1 | 15;
    int16_t *sb = L->X;
    tn_decode(g, n, g0, g1, sb);
    sb += i0 - g0;
    int32_t lg = v->lgs + (v->rel >> 5); if (lg > (1 << 11) + TN_LOUD) lg = (1 << 11) + TN_LOUD;
    struct tn_spl k = { sb, out, 0, v->sp - ((uint32_t)(i0 + 1) << 16), step, 0, 0, 1 << 23, 0, 0, 0, L->cw };
    tn_gain(lg, &k.gm, &k.gs);
    const int32_t e0 = tn_until(v->nt, v->a0, invs), e1 = tn_until(v->nt, v->a1, invs);   /* segment ends in this block */
    if (e0 > 0) { k.n = e0 > TN_BLK ? TN_BLK : e0; TN_SPL(&k); }
    if (e0 < TN_BLK && e1 > 0) {
        const int32_t s0 = e0 > 0 ? e0 : 0, s1 = e1 < TN_BLK ? e1 : TN_BLK;
        int32_t ws1, wy1;
        tn_xw(v, (int32_t)((v->nt + (uint32_t)s0 * s) >> 16), &k.ws, &k.wy); tn_xw(v, (int32_t)((v->nt + (uint32_t)s1 * s) >> 16), &ws1, &wy1);
        k.dws = (ws1 - k.ws) >> 7; k.dwy = (wy1 - k.wy) >> 7;
        if (s1 - s0 < TN_BLK) { k.dws = (int32_t)(((int64_t)(ws1 - k.ws) * tn_rcp128[s1 - s0]) >> 16); k.dwy = (int32_t)(((int64_t)(wy1 - k.wy) * tn_rcp128[s1 - s0]) >> 16); }
        k.out = out + s0; k.n = s1 - s0; k.sp += (uint32_t)s0 * k.step;
        TN_SPL(&k);
    }
    v->sp += 128 * step;
}

/* the release sound over one block, added to out (the splice's read with both weights at 1, tn_rel: out + s exactly) */
static void tn_rel_mix(tn_voice_t *v, tn_l1_t *L, int16_t *out, uint32_t s)
{
    const tn_rel_t *r = v->rr; const int32_t n = r->sn;
    const uint32_t step = (uint32_t)(((uint64_t)v->rstep * s) >> 16);
    const int32_t i0 = (int32_t)(v->rp >> 16) - 1, i1 = (int32_t)((v->rp + 127 * step) >> 16) + 2;
    if (i0 >= n) { v->ron = 0; return; }                                  /* past its end (faded out in the data) */
    const int32_t g0 = i0 & ~15, g1 = i1 | 15;
    tn_decode(TN_RELSET(v->ino)->pool + r->soff, n, g0, g1, L->X);
    struct tn_rel k = { L->X + (i0 - g0), out, TN_BLK, v->rp - ((uint32_t)(i0 + 1) << 16), step, 0, 0, L->cw };
    tn_gain(v->rlg, &k.gm, &k.gs);
    TN_REL(&k);
    v->rp += 128 * step;
}

/* ---------------- one block of one voice ---------------- */
static int tn_note_block(tn_voice_t *v, tn_l1_t *L, int16_t *tab, int16_t *out, uint32_t inc_now, uint32_t s, int gate)
{
    const uint32_t gq = tn_glide(v);
    const uint32_t inc1 = (uint32_t)(((uint64_t)inc_now * (uint32_t)v->F) >> 30);
    const uint32_t inc = (uint32_t)(((((uint64_t)inc1 * gq) >> 30) * s) >> 16);
    const uint32_t invs = s ? tn_exp2((32 << 16) - tn_log2(s)) : 0xffffffffu;   /* 2^32 / s (65536 at s = 1) */
    const c16 *cs = (const c16 *)(const void *)L->cs;
    const int32_t ns = (int32_t)(v->nt >> 16);                             /* note samples so far */
    int synth = ns >= v->bs * 128;
    if (!v->kdone && (v->nt || !v->splice)) { tn_partials(v, cs); if (synth) while (!v->kdone) tn_partials(v, cs); }
    int32_t pull = 0;
    if (v->pull_e) pull = (tn_log2((uint32_t)(32768 + v->pull_e)) - (15 << 16)) >> 5;
    const int32_t la = tn_file_level(v->fa, v->A[0], v->ia[0]);
    const int32_t lb = v->wl ? tn_file_level(v->fb, v->A[1], v->ia[1]) : la;
    const int32_t lev = la + (((lb - la) * v->wl) >> 8) + v->law + (v->rel >> 5);
    v->lev = lev;
    /* the synth under the floor while a release sound plays on (the attack excerpt done): silent, and its gain past
     * tn_gain's shifts */
    if (synth && v->ron && lev < TN_FLOOR && !(v->splice && ns < v->a1)) synth = 0;
    TN_T(5);
    if (synth) {
        int keep = 0;                                                       /* TN_XF_ALT: play the last table on */
#if TN_XF_ALT
        keep = v->syn && v->xft && v->splice && ns + TN_BLK > v->a0 && ns < v->a1;
#endif
        /* magnitudes: harmonics, then the free oscillators */
        const uint32_t i0 = v->ia[0], i1 = v->ia[1];
        const uint32_t j0 = i0 + 1 < TN_NKF ? i0 + 1 : i0, j1 = i1 + 1 < TN_NKF ? i1 + 1 : i1;
        const uint8_t *a0 = v->fa->code + i0 * v->NA, *a1 = v->fa->code + j0 * v->NA;
        const uint8_t *b0 = v->fb->code + i1 * v->NB, *b1 = v->fb->code + j1 * v->NB;
        const int32_t wta = tn_wt(v->A[0], i0), wtb = tn_wt(v->A[1], i1);
        int16_t *amp = L->amp; const int K = v->K, NI = v->NI;
        struct tn_mag mg = { a0, a1, b0, b1, amp, L->e2, K, wta, wtb, v->wl };
        if (!keep) TN_MAG(&mg);
        if (NI) {
            if (v->same) { mg.a0 = a0 + v->fa->N; mg.a1 = a1 + v->fa->N; mg.b0 = b0 + v->fb->N; mg.b1 = b1 + v->fb->N; }
            else if (v->fs == v->fa) { mg.a0 = mg.b0 = a0 + v->fa->N; mg.a1 = mg.b1 = a1 + v->fa->N; mg.wtb = wta; mg.wl = 0; }
            else { mg.a0 = mg.b0 = b0 + v->fb->N; mg.a1 = mg.b1 = b1 + v->fb->N; mg.wta = wtb; mg.wl = 0; }
            mg.amp = amp + K; mg.K = NI;
            TN_MAG(&mg);
        }
        TN_T(0);
        const int TL = 1 << v->lgTL;
        const int16_t *tt = keep ? tab : L->tn;                             /* this block's table */
        if (!keep) {
            c16 *X = (c16 *)(void *)L->X;
            const int M = 1 << (v->lgTL - 1);
            tn_hx(X, v->hp, amp, v->kdone ? K : 0, M);
            tn_rifft(X, v->lgTL, (c16 *)(void *)L->tn, (const c16 *)(const void *)L->tw, L->br7);
            L->tn[TL] = L->tn[0];
        }
        TN_T(1);
        /* the free oscillators, into fb at 4 x the table's scale (16 x what od adds: od takes fb >> 4). At the table's
         * scale / 4 a quiet partial rotated at 7..70 LSB, and the rounding moved its frequency and level by several dB */
        if (!NI) for (int i = 0; i < TN_BLK / 2; i++) ((uint32_t *)(void *)L->fb)[i] = 0;
        for (int j = 0; j < NI; j++) {
            const uint32_t d = (uint32_t)(((uint64_t)inc * v->fr[j]) >> 16);
            const int32_t a = amp[K + j] > 8191 ? 32767 : amp[K + j] << 2;
            const c16 z = c_mul(tn_phasor(cs, v->fph[j]), c_pack(a, a));
            TN_FO(L->fb, z, tn_phasor(cs, d), j);
            v->fph[j] += d << 7;
        }
        TN_T(2);
        const int first = !v->syn;
        if (first) for (int i = 0; i < (TL + 2) / 2; i++) ((int32_t *)(void *)tab)[i] = ((int32_t *)(void *)L->tn)[i];
        int32_t lg = lev + pull + TN_LGOS, m, sh0; tn_gain(lg, &m, &sh0);
        sh0 -= 2;
        if (((32767 * m) >> (sh0 + 2)) > TN_RAIL) {
            int32_t hi = 0;
            for (int i = 0; i < TL; i++) { const int32_t x = tt[i] < 0 ? -tt[i] : tt[i]; if (x > hi) hi = x; }
            const int32_t est = (hi * m) >> (sh0 + 2);
            if (est > TN_RAIL) { lg -= ((tn_log2((uint32_t)est) - tn_log2(TN_RAIL)) >> 5) + 1; tn_gain(lg, &m, &sh0); sh0 -= 2; }
        }
        const int32_t mp = first ? m : v->gm_prev, sp = first ? sh0 : v->gs_prev;
        v->gm_prev = m; v->gs_prev = sh0;
        int32_t sh = sp < sh0 ? sp : sh0;
        if (sh < 0) sh = 0;
        const int32_t m0 = sp - sh > 15 ? 0 : mp >> (sp - sh), m1 = sh0 - sh > 15 ? 0 : m >> (sh0 - sh);
        if (sh > 31) sh = 31;
        struct tn_od o = { tt, tab, out, v->ph, inc, v->dcz, m0 << 7, m1 - m0, sh, v->lgTL == 8 ? 24 : 25, L->fb };
        TN_OD(&o); v->ph = o.ph; v->dcz = o.z;
        if (!keep) for (int i = 0; i < (TL + 2) / 2; i++) ((int32_t *)(void *)tab)[i] = ((int32_t *)(void *)L->tn)[i];
        v->syn = 1;
        TN_T(3);
    } else {
        v->ph += inc << 7;
        for (int j = 0; j < v->NI; j++) v->fph[j] += (uint32_t)(((uint64_t)inc * v->fr[j]) >> 16) << 7;
    }
    const uint32_t step = (uint32_t)(((uint64_t)v->sstep * s) >> 16);   /* the excerpt has its glide in it (gen_data) */
    if (v->splice && ns < v->a1) tn_splice_mix(v, L, out, step, s, invs);
    else {
        if (!synth) for (int i = 0; i < TN_BLK; i++) out[i] = 0;
        if (v->ron) tn_rel_mix(v, L, out, s);                              /* only once the attack excerpt is done */
    }
    TN_T(4);
#if TN_XF_ALT
    v->xft ^= 1;                                                            /* every block from the note start */
#endif
    if (gate && v->hq < 0xf0000000u) v->hq += s;
    /* advance the note's time by the speed */
    if (v->nt < 0x7f000000u) v->nt += s << 7;   /* stops at ~16,000 note samples: Q16 would wrap at 65,536 (every 512 blocks),
                                                 * and the excerpt, crossfade and synth start all lie well before */
    if (v->splice && (int32_t)(v->nt >> 16) >= v->a1) v->pull_e = (v->pull_e * TN_PULL_DECAY) >> 15;
    v->A[0] += (uint32_t)(((uint64_t)v->dA[0] * s) >> 16); v->A[1] += (uint32_t)(((uint64_t)v->dA[1] * s) >> 16);
    v->ia[0] = (uint16_t)tn_seg(v->A[0], v->ia[0]); v->ia[1] = (uint16_t)tn_seg(v->A[1], v->ia[1]);
    v->gpos += (uint32_t)(((uint64_t)v->gstep * s) >> 16);
    if (!gate) v->rel -= (int32_t)(((uint32_t)v->relstep * s) >> 16);
    return lev < TN_FLOOR && !v->ron;                                       /* a release sound plays to its end */
}
#endif
