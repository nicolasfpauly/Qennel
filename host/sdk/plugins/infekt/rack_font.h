/* rack_font.h: the "Red Rack" screens' own bold font (OP1-Emulator docs/design/infekt/spec.md decision 24): labels,
 * values, the LCD (live, R246's raster lines) and the code-drawn logo (into the static-art cache, as pixels).
 * Square pixel-font letters on a grid of half units, 6 units tall like kennel's stroke font (sq_text) and the same
 * 6-unit advance for most glyphs, so a text keeps its size and width. Unlike the stroke font the strokes are whole
 * device pixels laid inside the glyph's box (a stem at the box's left edge grows right, at its right edge grows left,
 * inside ones are centred), so they never spill into the 1-unit gap and every edge falls on a pixel edge: crisp on all
 * three panels. Vertical strokes are wv px, horizontal ones nh px, both from the size (rk_bt_weights): bold where the
 * size leaves a counter of 2 px or more, 1 px below that. Shapes keep the look-alikes apart: G has a top-right stub and
 * a spur clear of its stem and square corners, 6 a full middle bar and a cut top-left corner; I has serifs, 1 a flag and none; O has cut corners,
 * 0 square ones, D cuts only its right ones; S cuts two corners, 5 none.
 * Chars: space, 0-9, A-Z, * + - . / : (others leave a 6-unit gap). Include after seq/seq_text.h (sq_snap, sq_unit,
 * sq_rline). GUI thread; integers only, no libc.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef RACK_FONT_H
#define RACK_FONT_H
#include <stdint.h>

/* per glyph: the char, its box width in half units, the stroke count, then per stroke two points (x << 4 | y, half
 * units: x 0..width, y 0 top .. 12 bottom; left or top point first). A stroke is vertical, horizontal or diagonal.
 * x 14 / 15 on a bar: its end stops at the left / right stem (a cut corner); y 14 / 15 on a stem: it starts under the
 * top bar / stops over the bottom bar. */
#define RB_H 12
static const uint8_t RB_GLYPHS[] = {
    ' ', 8, 0,
    '*', 8, 3, 0x42, 0x4A, 0x04, 0x88, 0x08, 0x84,
    '+', 8, 2, 0x06, 0x86, 0x42, 0x4A,
    '-', 8, 1, 0x06, 0x86,
    '.', 2, 1, 0x1A, 0x1C,
    '/', 8, 1, 0x0C, 0x80,
    ':', 2, 2, 0x12, 0x14, 0x18, 0x1A,
    '0', 10, 4, 0x00, 0xA0, 0x0C, 0xAC, 0x00, 0x0C, 0xA0, 0xAC,
    '1', 6, 2, 0x40, 0x4C, 0x03, 0x40,
    '2', 10, 5, 0x00, 0xA0, 0xA0, 0xA6, 0x06, 0xA6, 0x06, 0x0C, 0x0C, 0xAC,
    '3', 10, 4, 0x00, 0xA0, 0xA0, 0xAC, 0x36, 0xA6, 0x0C, 0xAC,
    '4', 10, 3, 0x00, 0x07, 0x07, 0xA7, 0xA0, 0xAC,
    '5', 10, 5, 0x00, 0xA0, 0x00, 0x06, 0x06, 0xA6, 0xA6, 0xAC, 0x0C, 0xAC,
    '6', 10, 5, 0x0E, 0x0C, 0xE0, 0xA0, 0x06, 0xA6, 0xA6, 0xAC, 0x0C, 0xAC,
    '7', 10, 2, 0x00, 0xA0, 0xA0, 0xAC,
    '8', 10, 5, 0x00, 0xA0, 0x0C, 0xAC, 0x00, 0x0C, 0xA0, 0xAC, 0x06, 0xA6,
    '9', 10, 5, 0x00, 0xA0, 0x00, 0x06, 0x06, 0xA6, 0xA0, 0xAC, 0x0C, 0xAC,
    'A', 10, 4, 0x00, 0xA0, 0x00, 0x0C, 0xA0, 0xAC, 0x06, 0xA6,
    'B', 10, 5, 0x00, 0x0C, 0x00, 0xF0, 0x06, 0xA6, 0x0C, 0xFC, 0xAE, 0xAF,
    'C', 10, 3, 0x00, 0xA0, 0x00, 0x0C, 0x0C, 0xAC,
    'D', 10, 4, 0x00, 0x0C, 0x00, 0xF0, 0x0C, 0xFC, 0xAE, 0xAF,
    'E', 10, 4, 0x00, 0x0C, 0x00, 0xA0, 0x06, 0x86, 0x0C, 0xAC,
    'F', 10, 3, 0x00, 0x0C, 0x00, 0xA0, 0x06, 0x86,
    'G', 10, 6, 0x00, 0xA0, 0xA0, 0xA3, 0x00, 0x0C, 0x0C, 0xAC, 0xA7, 0xAC, 0x67, 0xA7,
    'H', 10, 3, 0x00, 0x0C, 0xA0, 0xAC, 0x06, 0xA6,
    'I', 6, 3, 0x00, 0x60, 0x0C, 0x6C, 0x30, 0x3C,
    'J', 10, 4, 0x40, 0xA0, 0xA0, 0xAC, 0x0C, 0xAC, 0x08, 0x0C,
    'K', 10, 3, 0x00, 0x0C, 0x07, 0xA0, 0x35, 0xAC,
    'L', 10, 2, 0x00, 0x0C, 0x0C, 0xAC,
    'M', 10, 4, 0x00, 0x0C, 0xA0, 0xAC, 0x00, 0x56, 0x56, 0xA0,
    'N', 10, 3, 0x00, 0x0C, 0xA0, 0xAC, 0x00, 0xAC,
    'O', 10, 4, 0xE0, 0xF0, 0xEC, 0xFC, 0x0E, 0x0F, 0xAE, 0xAF,
    'P', 10, 4, 0x00, 0x0C, 0x00, 0xA0, 0xA0, 0xA6, 0x06, 0xA6,
    'Q', 10, 5, 0xE0, 0xF0, 0xEC, 0xFC, 0x0E, 0x0F, 0xAE, 0xAF, 0x68, 0xAC,
    'R', 10, 5, 0x00, 0x0C, 0x00, 0xF0, 0xAE, 0xA6, 0x06, 0xA6, 0x56, 0xAC,
    'S', 10, 5, 0xE0, 0xA0, 0x0E, 0x06, 0x06, 0xA6, 0xA6, 0xAF, 0x0C, 0xFC,
    'T', 10, 2, 0x00, 0xA0, 0x50, 0x5C,
    'U', 10, 3, 0x00, 0x0C, 0xA0, 0xAC, 0x0C, 0xAC,
    'V', 10, 4, 0x00, 0x07, 0xA0, 0xA7, 0x07, 0x5C, 0xA7, 0x5C,
    'W', 10, 5, 0x00, 0x0F, 0xA0, 0xAF, 0x56, 0x5F, 0x2C, 0x3C, 0x7C, 0x8C,
    'X', 10, 2, 0x00, 0xAC, 0xA0, 0x0C,
    'Y', 10, 3, 0x00, 0x56, 0xA0, 0x56, 0x56, 0x5C,
    'Z', 10, 3, 0x00, 0xA0, 0xA0, 0x0C, 0x0C, 0xAC,
    0
};
static uint16_t rb_at[64];                              /* char 32..95 -> offset + 1 into RB_GLYPHS, 0 none */
static uint8_t rb_ready;
static void rb_index(void)
{
    if (rb_ready) return;
    for (uint32_t i = 0; RB_GLYPHS[i]; i += 3 + 2 * RB_GLYPHS[i + 2])
        if (RB_GLYPHS[i] >= 32 && RB_GLYPHS[i] < 96) rb_at[RB_GLYPHS[i] - 32] = (uint16_t)(i + 1);
    rb_ready = 1;
}
static inline const uint8_t *rb_glyph(char ch)          /* -> width, count, strokes; 0: none */
{
    const unsigned k = (unsigned char)ch - 32u;
    return k < 64 && rb_at[k] ? RB_GLYPHS + rb_at[k] : 0;
}
/* a text's width at scale s (Q10 units, without the last glyph's 1-unit gap) */
static __attribute__((unused)) int32_t rk_bw(int32_t s, const char *t)
{
    int32_t h = 0;
    rb_index();
    for (; *t; t++) { const uint8_t *g = rb_glyph(*t); h += (g ? g[0] : 10) + 2; }
    return h ? (h - 2) * s / 2 : 0;
}
/* the stroke weights at scale s on the running panel: vertical wv, horizontal nh, whole px. Bold (u x 1.25 rounded)
 * while a 10-wide box keeps a counter of 2 px; 1 px under that */
static void rk_bt_weights(int32_t s, int32_t bold, int *wv, int *nh)
{
    const int32_t u = (s * op1_dev_scale()) >> 10;     /* Q10 px a unit */
    int v = (int)((u * bold / 1024 + 512) >> 10), h = (int)((u * 9 / 10 + 512) >> 10);
    const int box = (int)((u * 5 + 512) >> 10);
    if (v < 1) v = 1;
    while (v > 1 && box - 2 * v < 2) v--;
    if (h < 1) h = 1;
    if (h > v) h = v;
    *wv = v; *nh = h;
}

/* ---- pixels into the panel (the cached layer only: rk_plate's frame) ---- */
typedef struct { uint16_t *fb; int rows; uint16_t ink, wear; uint32_t seed; int holes; } rb_px_t;
static void rb_px_put(rb_px_t *p, int x, int y)
{
    if (x < 0 || x >= p->rows || y < 0 || y >= 256) return;
    uint32_t h = (uint32_t)(x * 73856093) ^ (uint32_t)(y * 19349663) ^ p->seed;
    h ^= h >> 13; h *= 0x5BD1E995u; h ^= h >> 15;
    if (p->holes && (h & 63) < 2) return;              /* worn through, only on strokes 3 px or wider (1 in 32) */
    p->fb[(p->rows - 1 - x) * 256 + y] = (h >> 8 & 15) < 3 ? p->wear : p->ink;   /* and a darker tone (3 in 16) */
}

/* the strokes of glyph g at (x0, y0) (Q10 device px, on pixel edges): as raster lines (px 0) or pixels (px: the logo) */
static void rb_glyph_draw(void *r, const uint8_t *g, int32_t x0, int32_t y0, int32_t uhx, int32_t uhy, int wv, int nh, const uint8_t *c,
                          rb_px_t *px)
{
    const int gw = g[0], n = g[1];
    const int32_t W = wv << 10, Hh = nh << 10;
    for (int i = 0; i < n; i++) {
        const uint8_t a = g[2 + 2 * i], b = g[3 + 2 * i];
        const int ax = a >> 4, ay = a & 15, bx = b >> 4, by = b & 15;
#define RB_EX(v) ((((v) * uhx + 512) >> 10) << 10)
#define RB_EY(v) ((((v) * uhy + 512) >> 10) << 10)
#define RB_SX(v) ((v) == 0 ? 0 : (v) == gw ? RB_EX(gw) - W : ((((v) * uhx - (wv << 9) + 512) >> 10) << 10))  /* a stem's left */
#define RB_BY(v) ((v) == 0 ? 0 : (v) == RB_H ? RB_EY(RB_H) - Hh : ((((v) * uhy - (nh << 9) + 512) >> 10) << 10))  /* a bar's top */
        int32_t l, t, rr, bt;
        if (ax == bx) {                                 /* vertical */
            l = RB_SX(ax); rr = l + W;
            t = ay == 14 ? Hh : RB_BY(ay); bt = by == 15 ? RB_EY(RB_H) - Hh : RB_BY(by) + Hh;
        } else if (ay == by) {                          /* horizontal */
            t = RB_BY(ay); bt = t + Hh;
            l = ax == 14 ? W : RB_SX(ax); rr = bx == 15 ? RB_EX(gw) - W : RB_SX(bx) + W;
        } else {                                        /* diagonal: centre to centre, wv wide */
            const int32_t cx0 = x0 + RB_SX(ax) + (W >> 1), cy0 = y0 + RB_BY(ay) + (Hh >> 1);
            const int32_t cx1 = x0 + RB_SX(bx) + (W >> 1), cy1 = y0 + RB_BY(by) + (Hh >> 1);
            if (!px) { sq_rline(r, sq_unit(cx0, 1), sq_unit(cy0, 0), sq_unit(cx1, 1), sq_unit(cy1, 0), W, c); continue; }
            /* pixels: a stair of wv-wide runs along the longer axis (pixel centres) */
            const int32_t dx = cx1 - cx0, dy = cy1 - cy0;
            const int hl = px->holes; px->holes = 0;     /* (a hole in a thin diagonal breaks the letter) */
            const int32_t adx = dx < 0 ? -dx : dx, ady = dy < 0 ? -dy : dy;
            if ((ady >> 4) == 0 && (adx >> 4) == 0) continue;
            if (ady >= adx) {
                const int ya = (int)(((cy0 < cy1 ? cy0 : cy1) - (Hh >> 1)) >> 10);   /* to the bars' outer edges */
                const int yb = (int)(((cy0 < cy1 ? cy1 : cy0) + (Hh >> 1) - 1) >> 10);
                const int lo = (int)(x0 >> 10), hi = (int)((x0 + RB_EX(gw) - W) >> 10);
                for (int yy = ya; yy <= yb; yy++) {
                    const int32_t xc = cx0 + (((yy << 10) + 512) - cy0) * (dx >> 4) / (dy >> 4);
                    int xl = (int)((xc - (W >> 1) + 512) >> 10);
                    xl = xl < lo ? lo : xl > hi ? hi : xl;
                    for (int k = 0; k < wv; k++) rb_px_put(px, xl + k, yy);
                }
            } else {
                const int xa = (int)((cx0 < cx1 ? cx0 : cx1) >> 10), xb = (int)(((cx0 < cx1 ? cx1 : cx0)) >> 10);
                for (int xx = xa; xx <= xb; xx++) {
                    const int32_t yc = cy0 + (((xx << 10) + 512) - cx0) * (dy >> 4) / (dx >> 4);
                    const int yt = (int)((yc - (W >> 1) + 512) >> 10);
                    for (int k = 0; k < wv; k++) rb_px_put(px, xx, yt + k);
                }
            }
            px->holes = hl;
            continue;
        }
#undef RB_EX
#undef RB_EY
#undef RB_SX
#undef RB_BY
        l += x0; rr += x0; t += y0; bt += y0;
        if (rr <= l || bt <= t) continue;
        if (px) {
            for (int xx = (int)(l >> 10); xx < (int)(rr >> 10); xx++)
                for (int yy = (int)(t >> 10); yy < (int)(bt >> 10); yy++) rb_px_put(px, xx, yy);
        } else if (rr - l >= bt - t) {
            const int32_t cy = sq_unit((t + bt) >> 1, 0);
            sq_rline(r, sq_unit(l, 1), cy, sq_unit(rr, 1), cy, bt - t, c);
        } else {
            const int32_t cx = sq_unit((l + rr) >> 1, 1);
            sq_rline(r, cx, sq_unit(t, 0), cx, sq_unit(bt, 0), rr - l, c);
        }
    }
}
/* glyph g's box from x (units) to the next glyph's start less the gap, on whole pixels: even gaps whatever the
 * panel's grid. -> the box's left (Q10 px); *uhx: Q10 px a half unit across */
static int32_t rb_box(const uint8_t *g, int32_t x, int32_t adv, int32_t gap, int32_t *uhx)
{
    const int32_t x0 = sq_snap(x, 0, 1), bw = sq_snap(x + adv, 0, 1) - x0 - gap;
    *uhx = (bw < 1024 ? 1024 : bw) / g[0];
    return x0;
}
/* text t, top-left (x, y), scale s (Q10 units; cap 6 s), ink c, bold 1280 (u x 1.25; 1024: thinner): R246's raster
 * lines. -> the x after it (units, the last gap included) */
static __attribute__((unused)) int32_t rk_bt(void *r, int32_t x, int32_t y, int32_t s, const char *t, const uint8_t *c,
                                             int32_t bold)
{
    int wv, nh;
    rb_index();
    rk_bt_weights(s, bold, &wv, &nh);
    const int32_t uh = (s * op1_dev_scale()) >> 11;     /* Q10 px a half unit */
    const int32_t y0 = sq_snap(y, 0, 0), gap = (2 * uh + 512) >> 10 < 1 ? 1024 : ((2 * uh + 512) >> 10) << 10;
    for (; *t; t++) {
        const uint8_t *g = rb_glyph(*t);
        const int32_t adv = ((g ? g[0] : 10) + 2) * s / 2;
        if (g && g[1]) { int32_t uhx; const int32_t x0 = rb_box(g, x, adv, gap, &uhx); rb_glyph_draw(r, g, x0, y0, uhx, uh, wv, nh, c, 0); }
        x += adv;
    }
    return x;
}
/* the same as pixels written into the panel (the cached layer only: rk_live() frames; a record frame draws nothing),
 * worn (some pixels left out, some darker): the logo. Scale sx across, sy down (cap 6 sy); ink, wear: RGB565 */
static __attribute__((unused)) void rk_bt_pixels(uint16_t *fb, int rows, int32_t x, int32_t y, int32_t sx, int32_t sy,
                                                 const char *t, int32_t bold, uint16_t ink, uint16_t wear)
{
    int wv, nh, d;
    rb_index();
    rk_bt_weights(sx, bold, &wv, &d);
    rk_bt_weights(sy, bold, &d, &nh);
    nh = nh < wv ? nh : wv;
    const int32_t uhx = (sx * op1_dev_scale()) >> 11, uhy = (sy * op1_dev_scale()) >> 11;
    const int32_t y0 = sq_snap(y, 0, 0), gap = (2 * uhx + 512) >> 10 < 1 ? 1024 : ((2 * uhx + 512) >> 10) << 10;
    rb_px_t p = { fb, rows, ink, wear, 0x9E3779B9u, wv >= 3 };
    for (; *t; t++) {
        const uint8_t *g = rb_glyph(*t);
        const int32_t adv = ((g ? g[0] : 10) + 2) * sx / 2;
        if (g && g[1]) { int32_t ux; const int32_t x0 = rb_box(g, x, adv, gap, &ux); rb_glyph_draw(0, g, x0, y0, ux, uhy, wv, nh, 0, &p); }
        x += adv;
        p.seed += 0x61C88647u;
    }
}
#endif
