/* platter_screen.h: PLATTER's picture (GUI thread), #included by platter_ui.h after its pushes.
 *
 * Rackes's turntable (op-forums; traced and built by gen_svg.py, platter_geom.h) with the four knobs: blue INSTRUMENT
 * (the label is the instrument's name, the needle sits on the stop), green BARK, white WOW, red DUST. While Shift is
 * held the labels and needles show the Shift layer instead: TREMOLO, TONE, DAMPER, BRAKE. Only the frame is SVG
 * (platter.svg, one path: the cached prefix). The still rest of the picture (the knob rings, the record and label
 * circles, the pivot's red ring, the lamps' dim letters) is drawn once into the cached layer (op1_screen_cached_extra);
 * everything that moves is drawn every frame with op1_raster_line from the tables of platter_geom.h, in pieces of at
 * most 15 px, so nothing looks a node up (R246 panics on an id the document lacks):
 *   record   grooves, the mark on the label and the dust turn with pl_view.angle (the angle already follows the speed,
 *            the wow and the brake, so the wow shows as uneven turning and a brake as a slow stop)
 *   arm      the tonearm: on the record while a note sounds (pl_view.arm), swung off to the rest when idle, and
 *            bobbing with the wow while it plays; a black underlay (wide lines) hides what it crosses
 *   grooves  the green arcs brighten with the output level
 *   marks    the six red lines flash on crackles (the audio side counts them), sized by the crackle
 *   dust     specks on the record, one more and brighter as DUST goes up (fixed places)
 *   knobs    each knob's bright slices up to its value, and its needle; the labels (name / Shift layer)
 *   words    the speed 33 / 45 / 78 in the deck's lower right corner; the pedal, phaser and brake lamps lit
 * No float, no libc, no division. With op1_gfx_heavy() the dust and the flashing are dropped.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE).
 * Screen art: Rackes. */
#include "platter_geom.h"
#ifndef OP1_HOST
#define PL_SHIFT (*(volatile uint8_t *)0x01DD7F78)     /* Shift held (the core reads it there too) */
#else
#define PL_SHIFT host_shift
#endif

static int16_t pl_flash[PL_SPARKS];                    /* a mark's brightness above its resting one, 0..256 */
static uint32_t pl_crk_seen, pl_rng = 0x2545F491u;

static const uint8_t *pl_col(int c, int32_t f)         /* colour c x f / 256 (a rotating buffer: the call reads it at once) */
{
    static uint8_t b[32][4];
    static int n;
    uint8_t *o = b[n++ & 31];
    if (f < 0) f = 0; else if (f > 256) f = 256;
    o[0] = (uint8_t)((pl_rgb[c][0] * f) >> 8); o[1] = (uint8_t)((pl_rgb[c][1] * f) >> 8); o[2] = (uint8_t)((pl_rgb[c][2] * f) >> 8);
    o[3] = 0xFF;
    return o;
}

static inline int32_t pl_sin(int32_t a) { return OP1_SINE_TABLE[a & 8191]; }          /* a: 8192 a turn */
static inline int32_t pl_cos(int32_t a) { return OP1_SINE_TABLE[(a + 2048) & 8191]; }

static void pl_ln(void *r, int32_t x0, int32_t y0, int32_t x1, int32_t y1, const uint8_t *c, int32_t w)   /* Q4 px */
{
    op1_pt a = { x0 << 6, y0 << 6 }, b = { x1 << 6, y1 << 6 };
    op1_raster_line(r, &a, &b, w, c);
}

/* heads [h0, h0 + n) of pl_hd, each a polyline; turned by (c, s) Q15 about (px, py) when s is not 0; colour x f / 256
 * (f < 0: the head's own, full) */
static void pl_strokes(void *r, int h0, int n, int32_t px, int32_t py, int32_t c, int32_t s, int32_t f)
{
    for (int i = h0; i < h0 + n; i++) {
        const int a = pl_hd[i][0], m = pl_hd[i][1];
        const uint8_t *rgb = pl_col(pl_hd[i][2], f < 0 ? 256 : f);
        const int32_t w = pl_hd[i][3];
        int32_t ox = 0, oy = 0;
        for (int k = 0; k < m; k++) {
            int32_t x = pl_pt[a + k][0], y = pl_pt[a + k][1];
            if (s || c != 32767) {
                const int32_t dx = x - px, dy = y - py;
                x = px + ((dx * c - dy * s) >> 15); y = py + ((dx * s + dy * c) >> 15);
            }
            if (k) pl_ln(r, ox, oy, x, y, rgb, w);
            ox = x; oy = y;
        }
    }
}

/* the still layer: drawn once into the cached prefix (and after the plain draw where the panel has no cache) */
static void pl_still(void *scr)
{
    (void)scr;
    pl_strokes(op1_raster(), PL_H_STILL, PL_N_STILL, 0, 0, 32767, 0, 256);
}

static void pl_draw_init(void *scr)
{
    (void)scr;
    for (int i = 0; i < PL_SPARKS; i++) pl_flash[i] = 0;
    pl_crk_seen = pl_view.crackles;
}

static void pl_word_draw(void *r, int w)
{
    pl_strokes(r, pl_word[w][0], pl_word[w][1], 0, 0, 32767, 0, 256);
}

/* a knob's lit slices lo..hi-1 (arcs on both rings, in chords of two slices where they line up) and the cap at slice lo.
 * Plain: lo 0, hi n. A knob with a middle (TONE) lights from the middle slice out to the needle, the cap marking the middle */
static void pl_knob(void *r, int k, int n, int bipolar, int32_t sn, int32_t cs)
{
    const int32_t cx = PL_KX[k], cy = PL_KY[k], w = pl_hd[PL_H_STILL][3];
    const uint8_t *col = pl_col(k, 256);
    const int mid = PL_SEGS / 2;
    const int lo = bipolar ? (n < mid ? n : mid) : 0, hi = bipolar ? (n < mid ? mid : n) : n;
    const int cap = bipolar ? mid : 0;
    if (hi > lo || bipolar) pl_ln(r, cx + pl_kxi[cap][0], cy + pl_kxi[cap][1], cx + pl_kxo[cap][0], cy + pl_kxo[cap][1], col, w);
    for (int ring = 0; ring < 2 && hi > lo; ring++) {
        const int16_t (*e)[2] = ring ? pl_kei : pl_keo;
        const int16_t (*x)[2] = ring ? pl_kxi : pl_kxo;
        for (int sl = lo; sl < hi;) {
            const int step = !(sl & 1) && sl + 2 <= hi ? 2 : 1;       /* a chord on an even slice, else one slice */
            const int16_t *p0 = sl & 1 ? x[sl] : e[sl >> 1], *p1 = (sl + step) & 1 ? x[sl + step] : e[(sl + step) >> 1];
            pl_ln(r, cx + p0[0], cy + p0[1], cx + p1[0], cy + p1[1], col, w);
            sl += step;
        }
    }
    int32_t px = 0, py = 0;                                                             /* the needle: two pieces */
    for (int i = 0; i < 2; i++) {
        const int32_t dx = pl_kneedle[i][0], dy = pl_kneedle[i][1];
        const int32_t x = cx + ((dx * cs - dy * sn) >> 15), y = cy + ((dx * sn + dy * cs) >> 15);
        pl_ln(r, i ? px : cx, i ? py : cy, x, y, col, w);
        px = x; py = y;
    }
}

static void pl_draw(void *scr, int dt, int slot)
{
    const pl_view_t v = *(const pl_view_t *)&pl_view;
    const int heavy = op1_gfx_heavy();
    const int shift = PL_SHIFT != 0;
    int16_t kn[4];
    op1_synth_knobs_live(slot, kn);
    const int16_t *w = op1_synth_knobs(slot);

    /* the four values the knobs show: page 1, or the Shift layer */
    int32_t val[4];
    const int inst = pl_inst_play(kn[0]);
    if (!shift) {
        val[0] = (2 * inst + 1) << 12;                                                /* the stop's place: (2 i + 1) / 8 */
        for (int i = 1; i < 4; i++) val[i] = kn[i] < 0 ? 0 : kn[i];
    } else {
        val[0] = w[5] < 0 ? 0 : w[5];
        val[1] = w[6] < 0 ? 0 : w[6];
        val[2] = (w[7] & 127) * 258;
        val[3] = ((w[7] >> 8) & 127) * 258;
    }

    /* the red marks: resting at about a third, a crackle lights two or three of them */
    if (v.crackles != pl_crk_seen) {
        pl_crk_seen = v.crackles;
        if (!heavy) {
            const int amp = 120 + (v.crack_amp >> 8);
            pl_rng ^= pl_rng << 13; pl_rng ^= pl_rng >> 17; pl_rng ^= pl_rng << 5;
            for (int n = 0; n < 2 + (int)((pl_rng >> 29) & 1); n++) {
                const int i = (int)(((pl_rng >> (4 * n + 3)) & 255) * PL_SPARKS >> 8);
                pl_flash[i] = (int16_t)(amp > 176 ? 176 : amp);
            }
        }
    }

    op1_screen_cached_extra(pl_still);
    op1_screen_draw_cached(scr, dt, 0);
    void *r = op1_raster();

    /* the record turns with the platter */
    const int32_t ra = (int32_t)(v.angle >> 19), rs = pl_sin(ra), rc = pl_cos(ra);
    int lf = 112 + (v.level >> 7);                                                    /* the grooves brighten with the level */
    if (lf > 256) lf = 256;
    pl_strokes(r, PL_H_GROOVE, PL_N_GROOVE, PL_REC_X, PL_REC_Y, rc, rs, lf);
    pl_strokes(r, PL_H_MARK, PL_N_MARK, PL_REC_X, PL_REC_Y, rc, rs, 256);

    /* dust: more specks, and brighter, as DUST goes up */
    const int32_t dust = kn[3] < 0 ? 0 : kn[3];
    const int32_t ds = heavy ? 0 : (dust * (PL_SPECKS * 4)) >> 15;
    for (int i = 0; i < PL_SPECKS; i++) {
        int32_t f = ds - 4 * i;
        if (f <= 0) break;
        if (f > 4) f = 4;
        const int32_t dx = pl_speck[i][0] - PL_REC_X, dy = pl_speck[i][1] - PL_REC_Y;
        const int32_t x = PL_REC_X + ((dx * rc - dy * rs) >> 15), y = PL_REC_Y + ((dx * rs + dy * rc) >> 15);
        pl_ln(r, x - 7, y, x + 7, y, pl_col(10, 80 + f * 44), 1664);                  /* a dot, 1.3 px */
    }

    /* the red marks */
    for (int i = 0; i < PL_SPARKS; i++) {
        pl_flash[i] = (int16_t)((pl_flash[i] * 5) >> 3);
        pl_strokes(r, PL_H_SPARK + i, 1, 0, 0, 32767, 0, 80 + (heavy ? 0 : pl_flash[i]));
    }

    /* the knobs, their labels, the speed, the lamps */
    for (int k = 0; k < 4; k++) {
        const int32_t n = (val[k] * PL_SEGS + 16384) >> 15;                            /* slices lit, rounded */
        const int32_t na = (val[k] * PL_SWEEP) >> 15;
        pl_knob(r, k, (int)n, shift && k == 1, pl_sin(na), pl_cos(na));      /* TONE lights out from its middle */
        if (shift) pl_word_draw(r, PL_W_LS0 + k);
        else if (k) pl_word_draw(r, PL_W_LK1 + k - 1);
    }
    if (!shift) pl_word_draw(r, PL_W_LN0 + inst);
    pl_word_draw(r, PL_W_RP0 + (v.rpm < 3 ? v.rpm : 0));
    if (v.pedal) pl_word_draw(r, PL_W_LAMP0);
    if (v.phaser) pl_word_draw(r, PL_W_LAMP1);
    if (v.brake != PL_PLAYING) pl_word_draw(r, PL_W_LAMP2);

    /* the arm follows the needle's work */
    const int32_t arm = v.arm < 0 ? 0 : v.arm;
    const int32_t bob = (((int32_t)v.wow * 14) >> 15) * arm >> 15;                    /* +-14 steps = 0.6 degrees */
    const int32_t aa = -((PL_REST * (32767 - arm)) >> 15) + bob, as = pl_sin(aa), ac = pl_cos(aa);
    pl_strokes(r, PL_H_ABLACK, PL_N_ABLACK, PL_PIV_X, PL_PIV_Y, ac, as, 256);
    pl_strokes(r, PL_H_AOUT, PL_N_AOUT, PL_PIV_X, PL_PIV_Y, ac, as, 256);
}
