/* supersaw_yrgr.h - Supersaw's second screen (setting supersaw.screen, 1): yrgr's chainsaw, from his Figma drawing
 * (op1_ui_supersaw, frames supersaw_min / _mid / _max, 2026-12-23; OP1-Emulator docs/design/supersaw-yrgr/). Drawn by
 * code: the body is captured once by the static-art cache, the live parts follow the knobs between his three frames
 * (knob 0 / half / full = min / mid / max):
 *   blue  (detune): the hatch lines on the body, 1 / 4 / 8
 *   green (morph) : the wave on the bar, saw -> square
 *   white (sub)   : the smoke (3 dim puffs .. 7 big white ones) and the handle, leaning back
 *   red   (drive) : the chain's teeth, 2 / 4.3 / 9.1 units high; the chain runs while keys are held
 * Art: yrgr; code: Hundekraft. */
#define YR_W    0x600                                        /* his 1.5 unit stroke */
#define YR_BASE OP1_Q10(114.3)
#define YR_CY   OP1_Q10(88.4)                                /* the bar's middle, its nose's centre */
#define YR_NX   OP1_Q10(285.3)
#define YR_PLX  OP1_Q10(171.4)                               /* the plate's right edge: the chain comes out there */
static const uint8_t YR_BLUE[4]  = { 0x69, 0x8E, 0xFF, 0xFF }, YR_GREEN[4] = { 0x00, 0xED, 0x95, 0xFF },
                     YR_WHITE[4] = { 0xFF, 0xFF, 0xFF, 0xFF }, YR_RED[4]   = { 0xFF, 0x46, 0x44, 0xFF },
                     YR_BLACK[4] = { 0x00, 0x00, 0x00, 0xFF };

/* the still lines, 1/10 unit: colour (0 blue, 1 green, 2 white), points, 0x7FFF ends a line */
#define YR_E 0x7FFF
static const int16_t yr_still[] = {
    0, 765,632, 429,632, 171,1052, 171,1088, 234,1143, 1617,1143, YR_E,              /* rear body, its base */
    0, 288,1049, 491,726, 672,726, 672,1049, 288,1049, YR_E,                         /* the grip's window */
    0, 765,1143, 765,601, 885,485, 1434,485, 1550,601, 1550,632, YR_E,               /* top body */
    0, 765,838, 835,838, YR_E,        0, 1197,838, 1282,838, YR_E,
    0, 1617,632, 1418,632, 1282,765, 1282,1027, 1398,1143, YR_E,                     /* front body */
    1, 499,531, 679,531, 679,588, 499,588, 499,531, YR_E,                            /* the fuel cap */
    1, 546,588, 546,632, YR_E,        1, 632,588, 632,632, YR_E,
    1, 1218,437, 1218,367, 1408,367, 1408,437, YR_E,                                 /* the cap on top */
    1, 1181,437, 1447,437, 1447,485, 1181,485, 1181,437, YR_E,
    1, 765,1143, 1398,1143, YR_E,                                                    /* the engine */
    1, 835,1143, 835,859, 882,812, 1150,812, 1197,859, 1197,1143, YR_E,   1, 1197,1057, 1282,1057, YR_E,
    2, 1619,812, 1619,632, 1714,632, 1714,1143, 1619,1143, 1619,979, YR_E,           /* the plate, open behind the box */
    0, 1399,812, 1674,812, 1674,979, 1399,979, 1399,812, YR_E,
    2, 1714,744, 2853,744, YR_E,      2, 1714,1024, 2853,1024, YR_E,                 /* the bar */
};
static const struct { int16_t x, y; uint8_t r, c; } yr_ring[] = {                    /* 1/10 unit; c 2 white, 3 red */
    { 945, 979, 51, 3 }, { 945, 979, 19, 3 }, { 1085, 979, 51, 3 }, { 1085, 979, 19, 3 },
    { 1478, 895, 44, 3 }, { 1478, 895, 17, 3 }, { 1596, 895, 44, 3 }, { 1596, 895, 17, 3 },
    { 2786, 838, 24, 2 }, { 2880, 838, 24, 2 }, { 2786, 932, 24, 2 }, { 2880, 932, 24, 2 } };

static inline int32_t yr_t(int32_t v) { return v * 512 / 5; }                        /* 1/10 unit -> Q10 */
static void yr_line(void *r, int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t w, const uint8_t *c)
{
    const op1_pt a = { x0, y0 }, b = { x1, y1 };
    op1_raster_line(r, &a, &b, w, c);
}
static void yr_join(void *r, int32_t x0, int32_t y0, int32_t x1, int32_t y1, const uint8_t *c)   /* run on 0.5 unit at both ends: */
{                                                                                    /* R246's lines have butt caps */
    const int32_t dx = x1 - x0, dy = y1 - y0, ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    const int32_t l = ax > ay ? ax + (ay * 3 >> 3) : ay + (ax * 3 >> 3);             /* the length, within 7 % */
    const int32_t ex = l ? dx * 128 / (l >> 2 ? l >> 2 : 1) : 0, ey = l ? dy * 128 / (l >> 2 ? l >> 2 : 1) : 0;
    yr_line(r, x0 - ex, y0 - ey, x1 + ex, y1 + ey, YR_W, c);
}
static void yr_static(void *scr)
{
    static const uint8_t *const col[4] = { YR_BLUE, YR_GREEN, YR_WHITE, YR_RED };
    void *r = op1_raster();
    (void)scr;
    for (unsigned i = 0; i < sizeof yr_still / sizeof *yr_still; i++) {
        const uint8_t *c = col[yr_still[i++]];
        for (; yr_still[i + 2] != YR_E; i += 2)
            yr_join(r, yr_t(yr_still[i]), yr_t(yr_still[i + 1]), yr_t(yr_still[i + 2]), yr_t(yr_still[i + 3]), c);
        i += 2;
    }
    for (unsigned i = 0; i < sizeof yr_ring / sizeof *yr_ring; i++)
        circle(r, yr_t(yr_ring[i].x), yr_t(yr_ring[i].y), yr_t(yr_ring[i].r), col[yr_ring[i].c]);
    for (int a = 0; a < 4096; a += 256) {                                            /* the bar's nose */
        const int32_t R = OP1_Q10(14);
        yr_line(r, YR_NX + (R * tsin(a) >> 15), YR_CY - (R * tcos(a) >> 15),
                YR_NX + (R * tsin(a + 256) >> 15), YR_CY - (R * tcos(a + 256) >> 15), YR_W, YR_WHITE);
    }
}
static int32_t yr3(int32_t lo, int32_t mid, int32_t hi, int32_t k)                   /* his three frames; k Q15 */
{
    return k < 16384 ? lo + (int32_t)((int64_t)(mid - lo) * k >> 14) : mid + (int32_t)((int64_t)(hi - mid) * (k - 16384) >> 14);
}

#define YR_TOP  (YR_NX - YR_PLX)                             /* the chain's path: along the top, round the nose, back below */
#define YR_RAD  OP1_Q10(17.1)
#define YR_NOSE OP1_Q10(53.72)                               /* pi x YR_RAD */
#define YR_P    OP1_Q10(9.4)
static void yr_path(int32_t s, int32_t h, op1_pt *o)         /* s along it, h out from it */
{
    const int32_t R = YR_RAD + h;
    if (s <= YR_TOP) { o->x = YR_PLX + s; o->y = YR_CY - R; return; }
    s -= YR_TOP;
    if (s >= YR_NOSE) { o->x = YR_NX - (s - YR_NOSE); o->y = YR_CY + R; return; }
    const int32_t a = (int32_t)((int64_t)s * 4096 / YR_NOSE);
    o->x = YR_NX + (int32_t)((int64_t)R * tsin(a) >> 15); o->y = YR_CY - (int32_t)((int64_t)R * tcos(a) >> 15);
}
static void yr_chain(void *r, int32_t k, uint32_t phase)
{
    const int32_t end = 2 * YR_TOP + YR_NOSE, lo = OP1_Q10(0.7);
    const int32_t ts[5] = { 0, yr3(OP1_Q10(1.9), OP1_Q10(1.9), 0, k), yr3(OP1_Q10(6), OP1_Q10(6.2), OP1_Q10(4.7), k),
                            yr3(OP1_Q10(5.2), OP1_Q10(4.3), YR_P, k), YR_P };
    const int32_t th[5] = { 0, yr3(OP1_Q10(2), OP1_Q10(4.3), OP1_Q10(9.1), k), yr3(OP1_Q10(1.4), OP1_Q10(3.2), OP1_Q10(4.55), k), 0, 0 };
    for (int32_t s = (int32_t)(phase % (uint32_t)YR_P) - YR_P; s < end; s += YR_P)
        for (int i = 0; i < 4; i++) {
            int32_t s0 = s + ts[i], s1 = s + ts[i + 1], h0 = th[i], h1 = th[i + 1];
            if (s0 == s1 && h0 == h1) continue;
            if (s0 > s1) { int32_t t = s0; s0 = s1; s1 = t; t = h0; h0 = h1; h1 = t; }
            if (s1 <= lo || s0 >= end - lo) continue;
            if (s0 < lo) { h0 += (int32_t)((int64_t)(h1 - h0) * (lo - s0) / (s1 - s0)); s0 = lo; }
            if (s1 > end - lo) { h1 -= (int32_t)((int64_t)(h1 - h0) * (s1 - end + lo) / (s1 - s0)); s1 = end - lo; }
            op1_pt a, b;
            yr_path(s0, h0, &a); yr_path(s1, h1, &b);
            op1_raster_line(r, &a, &b, YR_W, YR_RED);
        }
}
static void yr_wave(void *r, int32_t m)                      /* one shape with the chain() of the first screen */
{
    const int32_t P = OP1_Q10(19.65), y0 = OP1_Q10(93.6), y1 = OP1_Q10(83.3);
    const int32_t rise = (int32_t)((int64_t)P * (32767 - m) >> 15), fall = P - (int32_t)((int64_t)(P / 2) * m >> 15);
    int32_t x = OP1_Q10(185.3);
    for (int i = 0; i < 4; i++, x += P) {
        yr_join(r, x, y0, x + rise, y1, YR_GREEN);
        if (fall - rise > 256) yr_join(r, x + rise, y1, x + fall, y1, YR_GREEN);
        yr_join(r, x + fall, y1, x + fall, y0, YR_GREEN);
        if (P - fall > 256) yr_join(r, x + fall, y0, x + P, y0, YR_GREEN);
    }
}
/* the handle: a tube 7.3 units wide with a black inside, turning as one piece about its foot (129, 105.8). Its middle line
 * from the foot: 57.8 up, a bend of radius 16 over 79.5 degrees, 20.7 along the grip */
typedef struct { int32_t s, c; } yr_rot;
static void yr_h(const yr_rot *q, int32_t x, int32_t y, op1_pt *o)
{
    o->x = OP1_Q10(129) + (int32_t)(((int64_t)x * q->c + (int64_t)y * q->s) >> 15);
    o->y = OP1_Q10(105.8) + (int32_t)(((int64_t)y * q->c - (int64_t)x * q->s) >> 15);
}
#define YR_HB 6                                              /* the bend's pieces */
static void yr_tube(void *r, const yr_rot *q, int32_t off, int32_t w, const uint8_t *c)   /* the middle line moved `off` out of the bend */
{
    op1_pt a, b;
    const int32_t R = OP1_Q10(16) + off;
    yr_h(q, off, 0, &a); yr_h(q, off, -OP1_Q10(58), &b); op1_raster_line(r, &a, &b, w, c);
    const int32_t lap = w > YR_W ? 90 : 16;                  /* the pieces overlap: no slits between their butt ends */
    for (int i = 0; i < YR_HB; i++)
        for (int e = 0; e < 2; e++) {
            const int32_t t = 1809 * (i + e) / YR_HB + (e ? lap : -lap);   /* 79.5 degrees in all */
            yr_h(q, -OP1_Q10(16) + (int32_t)((int64_t)R * tcos(t) >> 15), -OP1_Q10(57.8) - (int32_t)((int64_t)R * tsin(t) >> 15), e ? &b : &a);
            if (e) op1_raster_line(r, &a, &b, w, c);
        }
    const int32_t L = OP1_Q10(20.7);
    yr_h(q, -OP1_Q10(16) + (int32_t)((int64_t)R * tcos(1809) >> 15), -OP1_Q10(57.8) - (int32_t)((int64_t)R * tsin(1809) >> 15), &b);
    yr_h(q, -OP1_Q10(16) + (int32_t)((int64_t)R * tcos(1809) >> 15) - (int32_t)((int64_t)L * tsin(1809) >> 15),
         -OP1_Q10(57.8) - (int32_t)((int64_t)R * tsin(1809) >> 15) - (int32_t)((int64_t)L * tcos(1809) >> 15), &a);
    op1_raster_line(r, &b, &a, w, c);
}
static void yr_cap(void *r, const yr_rot *q, int32_t x, int32_t y, int32_t from)   /* a round end: half a circle from `from` */
{
    op1_pt a, b;
    for (int i = 0; i <= 6; i++) {
        const int32_t t = from + 4096 * i / 6, R = OP1_Q10(3.65);
        yr_h(q, x + (R * tcos(t) >> 15), y + (R * tsin(t) >> 15), &b);
        if (i) op1_raster_line(r, &a, &b, YR_W, YR_WHITE);
        a = b;
    }
}
static void yr_handle(void *r, int32_t k)
{
    const int32_t t = yr3(0, 244, 537, k);                   /* 0 / 10.7 / 23.6 degrees back */
    const yr_rot q = { tsin(t), tcos(t) };
    /* the grip's end, and its direction (away from the bend) */
    const int32_t gx = -OP1_Q10(16) + (OP1_Q10(16) * tcos(1809) >> 15) - (int32_t)((int64_t)OP1_Q10(20.7) * tsin(1809) >> 15);
    const int32_t gy = -OP1_Q10(57.8) - (OP1_Q10(16) * tsin(1809) >> 15) - (int32_t)((int64_t)OP1_Q10(20.7) * tcos(1809) >> 15);
    yr_tube(r, &q, 0, OP1_Q10(7.3), YR_BLACK);
    for (int e = 0; e < 2; e++) {                            /* black under the round ends */
        op1_pt a, b;
        const int32_t ex = e ? gx : 0, ey = e ? gy : 0, dx = e ? -tsin(1809) : 0, dy = e ? -tcos(1809) : 32767;
        yr_h(&q, ex, ey, &a); yr_h(&q, ex + (OP1_Q10(2.6) * dx >> 15), ey + (OP1_Q10(2.6) * dy >> 15), &b);
        op1_raster_line(r, &a, &b, OP1_Q10(5), YR_BLACK);
    }
    yr_tube(r, &q, OP1_Q10(3.65), YR_W, YR_WHITE);
    yr_tube(r, &q, -OP1_Q10(3.65), YR_W, YR_WHITE);
    yr_cap(r, &q, 0, 0, 0);
    yr_cap(r, &q, gx, gy, -1809 - 4096);
    for (int i = 0; i < 5; i++) {                            /* the grip's ribs */
        const int32_t d = OP1_Q10(3.2) + i * OP1_Q10(3.97), nx = OP1_Q10(3.4) * tcos(1809) >> 15, ny = -(OP1_Q10(3.4) * tsin(1809) >> 15);
        const int32_t x = gx + (d * tsin(1809) >> 15), y = gy + (d * tcos(1809) >> 15);
        op1_pt a, b;
        yr_h(&q, x + nx, y + ny, &a); yr_h(&q, x - nx, y - ny, &b);
        op1_raster_line(r, &a, &b, YR_W, YR_WHITE);
    }
}
/* the smoke: each puff at its place in the three frames (1/10 unit: x, y, radius), swaying a little; faster while keys are held */
static const int16_t yr_puff[7][3][3] = {
    { { 530, 472, 19 }, { 530, 473, 18 }, { 527, 459, 27 } }, { { 476, 417, 27 }, { 476, 419, 25 }, { 452, 394, 43 } },
    { { 401, 374, 34 }, { 400, 374, 33 }, { 366, 312, 55 } }, { { 322, 324, 0 }, { 322, 324, 37 }, { 240, 286, 63 } },
    { { 226, 308, 0 }, { 226, 308, 29 }, { 92, 355, 48 } },   { { 236, 218, 0 }, { 236, 218, 44 }, { 240, 144, 53 } },
    { { 139, 226, 0 }, { 139, 226, 25 }, { 110, 182, 75 } } };
static void yr_smoke(void *r, int32_t k)
{
    const int32_t g = yr3(0x5C, 0xA4, 0xFF, k);
    const uint8_t c[4] = { (uint8_t)g, (uint8_t)g, (uint8_t)g, 0xFF };
    for (int i = 0; i < 7; i++) {
        const int16_t (*p)[3] = yr_puff[i];
        const int32_t a = (int32_t)(smoke >> 3) + i * 1170;
        int32_t rad = yr_t(yr3(p[0][2], p[1][2], p[2][2], k));
        if (i > 2 && k < 16384) {                            /* the four that his first frame doesn't have come one by one */
            const int32_t w = k * 2 - (i - 3) * 8192;        /* Q13 */
            rad = w <= 0 ? 0 : w >= 8192 ? yr_t(p[1][2]) : (int32_t)((int64_t)yr_t(p[1][2]) * w >> 13);
        }
        if (rad < 512) continue;
        rad -= (int32_t)((int64_t)rad * (32768 + tsin(a * 2)) >> 20) * 3 / 2;        /* 0..9 % smaller */
        circle(r, yr_t(yr3(p[0][0], p[1][0], p[2][0], k)) + (OP1_Q10(0.7) * tsin(a) >> 15),
               yr_t(yr3(p[0][1], p[1][1], p[2][1], k)) + (OP1_Q10(0.9) * tcos(a) >> 15), rad, c);
    }
}
static void yr_draw(void *scr, int dt, const int16_t *k)
{
    op1_screen_cached_extra(yr_static);
    op1_screen_draw_cached(scr, dt, 0);                      /* the document's one group is hidden: only yr_static's lines */
    void *r = op1_raster();
    const int32_t n = yr3(1024, 4096, 8192, k[0]);           /* the hatches, Q10; the last one grows */
    for (int i = 0; i * 1024 < n; i++) {
        const int32_t x = OP1_Q10(83) + i * OP1_Q10(7.02), l = n - i * 1024 > 1024 ? 1024 : n - i * 1024, d = (int32_t)(9.4 * 1024) * l >> 10;
        yr_line(r, x, OP1_Q10(63.5), x + d, OP1_Q10(63.5) - d, YR_W, YR_BLUE);
    }
    yr_wave(r, k[1]);
    yr_smoke(r, k[2]);
    yr_handle(r, k[2]);
    yr_chain(r, k[3], ph);
}
