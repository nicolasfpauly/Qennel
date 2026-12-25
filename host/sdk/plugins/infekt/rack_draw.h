/* rack_draw.h: the drawing shared by INFEKT's and INFEKT FX's "Red Rack" screens (OP1-Emulator docs/design/infekt/
 * spec.md decisions 15 and 16): the baked plate (gen_rack.py) into the panel's pixels, the dials' LED segments and
 * pointers, the label windows, the green LCD text. Static parts are drawn once into the core's static-art cache
 * (op1_screen_cached_extra: rk_plate and rk_ring_base); the rest is R246's raster lines every drawn frame, which the
 * frame skip hashes by itself (no pixel writes outside the cached function).
 * All four dials draw the same: RK_NSEG segments of one size and spacing round the ring centre, and the same pointer
 * on the cap; the centres are snapped to the running panel's pixel centres, so every dial rasterises alike.
 * GUI thread; integers only, no libc, no division per pixel. Include after op1_plugin.h and seq/seq_text.h.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef RACK_DRAW_H
#define RACK_DRAW_H
#include "plugins/infekt/rack_types.h"
#include "plugins/infekt/rack_font.h"

#define RK_ONE 1024
static const uint8_t RK_COL[4][4] = { { 0x69, 0x8E, 0xFF, 255 }, { 0x00, 0xED, 0x95, 255 }, { 0xFF, 0xFF, 0xFF, 255 },
                                      { 0xFF, 0x3A, 0x5D, 255 } };       /* the encoders: blue, green, white, red */
static const uint8_t RK_GLOW[4][4] = { { 0x30, 0x40, 0x74, 255 }, { 0x00, 0x6A, 0x44, 255 }, { 0x74, 0x72, 0x70, 255 },
                                       { 0x74, 0x1A, 0x2A, 255 } };      /* the same at ~45 %: the glow round a lit one */
static const uint8_t RK_SEG_OFF[4] = { 0x26, 0x22, 0x22, 255 };          /* an unlit segment */
static const uint8_t RK_LABEL[4] = { 0xD8, 0xCF, 0xC4, 255 };            /* the window labels */
static const uint8_t RK_CREAM[4] = { 0xF0, 0xE6, 0xD2, 255 };            /* INFEKT's pointers (the concept's) */
static const uint8_t RK_LCD_INK[4] = { 0x7C, 0xFF, 0x6A, 255 };          /* the LCD: bright green, and its glow */
static const uint8_t RK_LCD_GLOW[4] = { 0x1A, 0x4E, 0x18, 255 };
static const uint8_t RK_LCD_DIM[4] = { 0x6F, 0xD8, 0x6F, 255 };          /* the LCD's second words (labels) */
static const uint8_t RK_SHADOW[4] = { 0x0A, 0x08, 0x08, 255 };

static inline int32_t rk_clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---- the panel's pixels (as the old screens: host_frame565 in the host build) ---- */
#ifdef OP1_HOST
extern uint16_t host_frame565[400 * 256];
__attribute__((weak)) int rk_host_live = 1;           /* tests: 0 = a frame-skip record frame */
static uint16_t *rk_fb(int *rows)
{
    *rows = op1_panel_rows_of(host_screen_scale, 400);
    return host_frame565 + (400 - *rows) * 256;        /* the panel's rows end where fc_frame_json's 400 do */
}
static __attribute__((unused)) int rk_live(void) { return rk_host_live; }
#else
static uint16_t *rk_fb(int *rows)
{
    const uint32_t *r = op1_raster();
    *rows = op1_panel_rows(r);
    return (uint16_t *)(uintptr_t)r[0];
}
static __attribute__((unused)) int rk_live(void) { return op1_raster_live(op1_raster()); }
#endif

/* the plate for the running panel (one of three, by its rows); nothing on an unknown panel. Only in the cached
 * function: on the capturing frame (or every frame where the core can't cache) */
static __attribute__((unused)) void rk_plate(const rk_plate_t *const *plates, int n)
{
    if (!rk_live()) return;                            /* a record frame: the raster is scratch */
    int rows;
    uint16_t *fb = rk_fb(&rows);
    const rk_plate_t *p = 0;
    for (int i = 0; i < n; i++) if (plates[i]->rows == rows) p = plates[i];
    if (!p) return;
    const uint8_t *s = p->runs;
    const uint16_t *pal = p->pal;
    for (int x = 0; x < p->w; x++) {
        uint16_t *d = fb + (rows - 1 - (p->x0 + x)) * 256 + p->y0;
        for (int left = p->h; left > 0; ) {
            const uint32_t b = *s++;
            int k = (int)(b & 15) + 1;
            const uint16_t c = pal[b >> 4];
            left -= k;
            while (k--) *d++ = c;
        }
    }
}

/* ---- the dials ---- */
static __attribute__((unused)) int32_t rk_px(int32_t v, int xa) { return sq_unit(sq_snap(v, 1, xa), xa); }   /* onto a pixel centre */
/* segments lo .. hi - 1 of the ring at (cx, cy) (Q10 units, snapped here) in ink c; glow: a wider dim one under each */
static __attribute__((unused)) void rk_ring(void *r, const int32_t (*seg)[4], int32_t segw, int32_t cx, int32_t cy, int lo, int hi,
                    const uint8_t *c, const uint8_t *glow)
{
    const int32_t s = op1_dev_scale();
    cx = rk_px(cx, 1); cy = rk_px(cy, 0);
    const int32_t w = (segw * s) >> 10;                 /* Q10 device px */
    for (int i = lo; i < hi; i++) {
        if (glow) sq_rline(r, cx + seg[i][0] - (seg[i][0] >> 4), cy + seg[i][1] - (seg[i][1] >> 4),
                           cx + seg[i][2] + (seg[i][2] >> 5), cy + seg[i][3] + (seg[i][3] >> 5), w + 2048, glow);
        sq_line(r, cx + seg[i][0], cy + seg[i][1], cx + seg[i][2], cy + seg[i][3], w, c);
    }
}
/* the pointer on the cap at (cx, cy): v 0..32767 over the ring's arc (300 degrees from the bottom left) */
static __attribute__((unused)) void rk_pointer(void *r, int32_t cx, int32_t cy, int32_t r0, int32_t r1, int32_t v, const uint8_t *c)
{
    cx = rk_px(cx, 1); cy = rk_px(cy, 0);
    const int32_t a = -3413 + ((rk_clamp(v, 0, 32767) * 6827) >> 15);   /* 8192 a turn: -150 .. +150 degrees */
    const int32_t sn = OP1_SINE_TABLE[a & 8191], cs = OP1_SINE_TABLE[(a + 2048) & 8191];
    const int32_t x0 = cx + ((sn * r0) >> 15), y0 = cy - ((cs * r0) >> 15), x1 = cx + ((sn * r1) >> 15), y1 = cy - ((cs * r1) >> 15);
    const int32_t s = op1_dev_scale();
    sq_line(r, x0 + 500, y0 + 600, x1 + 500, y1 + 600, (2200 * s) >> 10, RK_SHADOW);
    sq_line(r, x0, y0, x1, y1, (2200 * s) >> 10, c);
}
/* lit segments for a value 0..32767: every segment whose centre the pointer has reached (the same mapping as
 * rk_pointer: 0 none, 32767 all) */
static __attribute__((unused)) int rk_lit(int32_t v, int nseg) { return (int)((rk_clamp(v, 0, 32767) * nseg + 16384) / 32767); }

/* ---- text (rack_font.h: the Red Rack's own bold font; upper case, digits, * + - . / :, others leave a gap) ---- */
#define RK_BOLD 1280                                    /* stems u x 1.25 (rack_font.h rk_bt_weights) */
/* the scale that fits t into width wd (Q10 units) at most s */
static __attribute__((unused)) int32_t rk_fit(const char *t, int32_t s, int32_t wd)
{
    const int32_t w = rk_bw(s, t);
    if (w <= wd || w <= 0) return s;
    return s * wd / w;
}
/* centred on cx at top y, at most scale s, fitted to wd */
static __attribute__((unused)) void rk_text_c(void *r, int32_t cx, int32_t y, int32_t s, int32_t wd, const char *t, const uint8_t *c)
{
    const int32_t f = rk_fit(t, s, wd);
    if (f < s) y += 3 * (s - f);                        /* fitted: the same middle line */
    rk_bt(r, cx - rk_bw(f, t) / 2, y, f, t, c, RK_BOLD);
}
/* LCD text, left at x (no glow: it doubled the lines a frame); -> the x after it */
static __attribute__((unused)) int32_t rk_lcd(void *r, int32_t x, int32_t y, int32_t s, const char *t, const uint8_t *ink)
{
    return rk_bt(r, x, y, s, t, ink, RK_BOLD);
}
/* a window's label and value, centred: label scale sl, value scale sv (both fitted to the window's width) */
static __attribute__((unused)) void rk_window(void *r, const int32_t *w, const char *lab, const char *val, int32_t sl,
                                              int32_t sv, const uint8_t *vc)
{
    const int32_t cx = (w[0] + w[2]) / 2, wd = w[2] - w[0] - 3 * RK_ONE;
    const int32_t gap = 2300, top = w[1] + ((w[3] - w[1]) - 6 * sl - 6 * sv - gap) / 2;
    if (*lab) rk_text_c(r, cx, top, sl, wd, lab, RK_LABEL);
    if (*val) rk_text_c(r, cx, top + 6 * sl + gap, sv, wd, val, vc);
}
/* the logo in the cached layer (owner decision 24: crisp, code-drawn): text t fitted into box b (Q10 units: x0, y0,
 * x1, y1; cap = the box's height, condensed to its width), bold letters in a worn off-white written as pixels. Only in the cached
 * function, as rk_plate: a record frame draws nothing */
static const uint16_t RK_LOGO_INK = 0xDE77, RK_LOGO_WEAR = 0xB531;   /* #DBCFBB, #B3A68C (RGB565) */
static __attribute__((unused)) void rk_logo(const int32_t *b, const char *t)
{
    if (!rk_live()) return;
    int rows;
    uint16_t *fb = rk_fb(&rows);
    const int32_t sy = (b[3] - b[1]) / 6, wd = b[2] - b[0], w = rk_bw(sy, t);
    const int32_t sx = w > wd ? sy * wd / w : sy;          /* condensed to the box's width, as the concept's letters */
    rk_bt_pixels(fb, rows, (b[0] + b[2] - rk_bw(sx, t)) / 2, b[1], sx, sy, t, 1900, RK_LOGO_INK, RK_LOGO_WEAR);
}
/* upper-case copy of up to n chars (the font has no lower case), trailing spaces dropped */
static __attribute__((unused)) void rk_upper(char *o, const char *s, int n)
{
    int last = 0, i = 0;
    for (; i < n && s[i]; i++) {
        char ch = s[i];
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
        if ((unsigned char)ch < 32 || (unsigned char)ch > 126) ch = ' ';
        o[i] = ch;
        if (ch != ' ') last = i + 1;
    }
    o[last] = 0;
}
static char *rk_num(char *o, int32_t v)               /* signed decimal, '+' for positive when sign */
{
    if (v < 0) { *o++ = '-'; v = -v; }
    char b[12]; int i = 0;
    do { b[i++] = (char)('0' + v % 10); v /= 10; } while (v && i < 11);
    while (i) *o++ = b[--i];
    *o = 0;
    return o;
}
static char *rk_cat(char *o, const char *s) { while (*s) *o++ = *s++; *o = 0; return o; }
#endif
