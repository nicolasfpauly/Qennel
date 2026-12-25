/* infekt_screen.c: INFEKT's screen, "Red Rack" (owner-approved 2026-11-24, OP1-Emulator docs/design/infekt/spec.md
 * decision 15 and "Red Rack structure"; concept redesign/chosen/A_engine_21.png): a worn red metal module.
 *   static   the plate (plate_engine.png, baked per panel by gen_rack.py into infekt_rack.h) and the dials' 21 unlit
 *            segments, drawn once into the core's static-art cache (op1_screen_cached_extra; the SVG is empty)
 *   dials    blue SHAPE, green CUTOFF, white RESO, red INFEKT: lit segments in the encoder colour (rack_draw.h, the same
 *            on all four) and a cream pointer on the cap; label and value (0..127) in the window under each
 *   LCD      the sound's name (its eng_data, 10 characters; INIT's "INIT SAW" with none) | the last knob turned and its
 *            value, green
 *   LEDs     six voice LEDs, one green, lit while voice v holds a key (ik_ui.gate)
 * Blue's page 2 (op1_engine_page_get(0)): ENV / FILTER / SUB:NOISE / OSC 2, LCD "PAGE 2" and the filter routing.
 * Shift held: the filter envelope ATTACK / DECAY / SUSTAIN / RELEASE (the record), LCD "FILTER ENV" and the last one
 * turned. Placement: the plate and every live part inside x 2..318, y 3..138 (harness/infekt_screen_test.c on three
 * panels). The frame skip needs nothing here: the plate is cached and the live parts are R246's raster lines, which
 * the core hashes; an idle page draws the same calls and is skipped.
 * GUI thread; integers only, no libc.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#pragma GCC optimize("no-tree-loop-distribute-patterns")          /* the firmware has no memcpy / memset */
#include "op1_plugin.h"
#include "seq/seq_text.h"
#include "plugins/infekt/rack_draw.h"
#include "infekt_rack.h"
#include "infekt_ui.h"
#define IK_FSTEPS 17                             /* green's page 2: 0 the single's, 1..16 routing x filter 1 mode */

#define ONE RK_ONE
#define S_LAB 900                                       /* the window label's scale (cap 5.3 units) */
#define S_VAL 1500                                      /* the window value's (8.8 units) */
#define S_LCD 1150                                      /* the LCD's (6.7 units) */
#define S_LCD2 900
static const rk_plate_t *const PLATES[3] = { &IKR_PLATE_d, &IKR_PLATE_b, &IKR_PLATE_a };
static const char *const LAB1[4] = { "SHAPE", "CUTOFF", "RESO", "INFEKT" };
static const char *const LAB2[4] = { "ENV", "FILTER", "SUB:NOISE", "OSC 2" };
static const char *const LABS[4] = { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" };
static const char *const ROUT[4] = { "SER4", "SER6", "PAR4", "SPLIT" }, *const FMODE[4] = { "LP", "HP", "BP", "BS" };
static const uint8_t LED_ON[4] = { 0x6C, 0xFF, 0x5A, 255 }, LED_GLOW[4] = { 0x2A, 0x6A, 0x22, 255 };

static struct {
    int mode, slot, last_k, last_mode, name_age;
    int16_t prev[3][4];
    int16_t live[4];                                    /* the page-1 values shown, held LIVE_MS (an LFO moves them) */
    int live_ms;
    char name[12];
} ik;

#ifdef OP1_HOST
int infekt_host_name_reads;                             /* tests: op1_engine_data calls */
#endif

static void ik_static(void *scr)                        /* the cached layer: plate, logo and unlit segments */
{
    (void)scr;
    rk_plate(PLATES, 3);
    rk_logo(IKR_LOGO, "INFEKT");                    /* crisp, in code (decision 24) */
    void *r = op1_raster();
    for (int k = 0; k < 4; k++)
        rk_ring(r, IKR_SEG, IKR_SEG_W, IKR_RING[k][0], IKR_RING[k][1], 0, IKR_NSEG, RK_SEG_OFF, 0);
}

/* knob k's value text and ring position (0..32767; *bi: lit from the middle) in mode m */
static int32_t ik_value(int k, int m, const int16_t *mac, const int16_t *p2, const int16_t *fe, char *t, int *bi)
{
    char *o = t;
    *o = 0; *bi = 0;
    if (m == 0) { rk_num(o, rk_clamp(mac[k], 0, 32767) >> 8); return mac[k]; }
    if (m == 2) {
        if (!fe[k]) { rk_cat(o, "PATCH"); return 0; }
        const int32_t v = rk_clamp(((fe[k] - 1) * 127 + 62) / 125, 0, 127);
        rk_num(o, v);
        return v * 32767 / 127;
    }
    if (k == 0) {
        *bi = 1;
        if (!p2[0]) { rk_cat(o, "PATCH"); return 16384; }
        const int32_t v = rk_clamp((p2[0] - 16384) * 99 / 16384, -99, 99);
        if (v > 0) *o++ = '+';
        rk_num(o, v);
        return rk_clamp(p2[0], 0, 32767);
    }
    if (k == 1) {
        const int st = rk_clamp((p2[1] * IK_FSTEPS) >> 15, 0, IK_FSTEPS - 1);
        if (!st) { rk_cat(o, "PATCH"); return 0; }
        o = rk_cat(o, ROUT[((st - 1) >> 2) & 3]); o = rk_cat(o, " "); rk_cat(o, FMODE[(st - 1) & 3]);
        return st * 32767 / (IK_FSTEPS - 1);
    }
    if (k == 2) {
        if (!p2[2]) { rk_cat(o, "PATCH"); return 0; }
        const int32_t n = rk_clamp(p2[2], 0, 127) * 100 / 127;
        o = rk_num(o, 100 - n); o = rk_cat(o, ":"); rk_num(o, n);
        return rk_clamp(p2[2], 0, 127) * 32767 / 127;
    }
    *bi = 1;
    if (!p2[3]) { rk_cat(o, "PATCH"); return 16384; }
    const int32_t iv = rk_clamp(p2[3], 1, 49) - 25;
    if (iv > 0) *o++ = '+';
    rk_num(o, iv);
    return rk_clamp(16384 + iv * 16383 / 24, 0, 32767);
}

/* the sound's name from its data (packed byte 1 + 128 on, 10 characters: infekt_layout.h), or INIT's */
static void ik_name(int slot)
{
    static uint32_t owner;
    uint32_t bw[(OP1_ENGINE_DATA_MAX + 3) / 4];
    uint8_t *b = (uint8_t *)bw;
    if (!owner) owner = op1_engine_rec_owner("infekt");
    const int n = op1_engine_data(slot & 7, owner, b, OP1_ENGINE_DATA_MAX);
#ifdef OP1_HOST
    infekt_host_name_reads++;
#endif
    if (n >= 129 + 10) rk_upper(ik.name, (const char *)b + 129, 10);
    else rk_upper(ik.name, "Init Saw", 10);
    if (!ik.name[0]) rk_upper(ik.name, "Init Saw", 10);
}

extern const op1_engine_env_t ENGINE_infekt;
static void ik_init(void *scr)
{
    (void)scr;
    ik.mode = -1; ik.slot = -1; ik.last_k = -1; ik.name_age = 0;
    /* the controls (README "Controls"): blue's push opens page 2, where green turns word 6 (17 steps), white word 7
     * bits 0..6 (n = 1: 0..127) and red bits 8..14 (49 + the single's 0); Shift + knob steps record 0..3 (filter env A, D, S, R) */
    op1_engine_page_field(&ENGINE_infekt.voice, 1, IK_FSTEPS);
    op1_engine_page_field(&ENGINE_infekt.voice, 2, 1);      /* n = 1: the full 0..127 (the core takes n 0..127 only) */
    op1_engine_page_field(&ENGINE_infekt.voice, 3, 50);
    for (int k = 0; k < 4; k++) op1_engine_shift_record(&ENGINE_infekt.voice, k, 127, k);
}

static void ik_update(void *scr, int dt)
{
    if (dt < 1) dt = 1; else if (dt > 100) dt = 100;
    op1_screen_cached_extra(ik_static);
    op1_screen_draw_cached(scr, dt, 0);                /* the SVG is empty: the cached layer is ik_static's */
    void *r = op1_raster();
    const int slot = OP1_SCREEN_SLOT & 7;
    int16_t mac[4], sv[4], p2[4], fe[4];
    {   /* the rings follow R246's LFO too, but a moving LFO shows a new value ten times a second (each one a render) */
        int16_t lv[4];
        op1_synth_knobs_live(slot, lv);
        const int16_t *w = op1_synth_knobs(slot);
        int turned = slot != ik.slot;
        for (int k = 0; k < 4; k++) turned |= w[k] != ik.prev[0][k];
        if (turned || (ik.live_ms += dt) >= 100) { for (int k = 0; k < 4; k++) ik.live[k] = lv[k]; ik.live_ms = 0; }
        for (int k = 0; k < 4; k++) mac[k] = ik.live[k];
    }
    {
        const int16_t *w = op1_synth_knobs(slot);
        for (int k = 0; k < 4; k++) sv[k] = w[k];      /* saved: what a turn changes ("last turned") */
        p2[0] = w[5]; p2[1] = w[6];
        const int32_t w7 = w[7]; p2[2] = (int16_t)(w7 & 0x7F); p2[3] = (int16_t)((w7 >> 8) & 0x7F);
    }
    {
        static uint32_t owner;
        if (!owner) owner = op1_engine_rec_owner("infekt");
        const int16_t *rec = op1_engine_record(slot, owner);
        for (int k = 0; k < 4; k++) fe[k] = rec ? rec[k] : 0;
    }
    const int mode = op1_shift_held() ? 2 : (op1_engine_page_get(0) & 1) ? 1 : 0;
    /* the name: on a slot change, then about twice a second (it unpacks the data) */
    if (slot != ik.slot || --ik.name_age <= 0) { ik_name(slot); ik.name_age = 16; }
    /* the last knob turned (in this mode), from the saved words */
    const int16_t *src[3] = { sv, p2, fe };
    if (slot != ik.slot) { ik.last_k = -1; for (int m = 0; m < 3; m++) for (int k = 0; k < 4; k++) ik.prev[m][k] = src[m][k]; }
    for (int m = 0; m < 3; m++)
        for (int k = 0; k < 4; k++)
            if (src[m][k] != ik.prev[m][k]) { ik.prev[m][k] = src[m][k]; if (m == mode) { ik.last_k = k; ik.last_mode = m; } }
    ik.slot = slot; ik.mode = mode;

    /* the frame skip: R246 hashes the raster lines drawn below; the shown state goes in as well */
    {
        uint32_t h = 2166136261u;
#define MIXH(x) (h = (h ^ (uint32_t)(x)) * 16777619u)
        MIXH(mode); MIXH(ik.last_k); MIXH(slot);
        for (int k = 0; k < 4; k++) { MIXH(mac[k]); MIXH(p2[k]); MIXH(fe[k]); }
        for (int v = 0; v < 6; v++) MIXH(ik_ui.gate[v]);
        for (const char *c = ik.name; *c; c++) MIXH(*c);
#undef MIXH
        op1_screen_hash(scr, h);
    }
    /* dials and windows */
    const char *const *lab = mode == 2 ? LABS : mode == 1 ? LAB2 : LAB1;
    char vt[4][16];
    for (int k = 0; k < 4; k++) {
        int bi;
        const int32_t v = ik_value(k, mode, mac, p2, fe, vt[k], &bi);
        const int idx = rk_lit(v, IKR_NSEG);
        int lo = 0, hi = idx;
        if (bi) { const int mid = IKR_NSEG / 2; lo = idx < mid ? idx : mid; hi = idx > mid + 1 ? idx : mid + 1; }
        rk_ring(r, IKR_SEG, IKR_SEG_W, IKR_RING[k][0], IKR_RING[k][1], lo, hi, RK_COL[k], RK_GLOW[k]);
        rk_pointer(r, IKR_CAP[k][0], IKR_CAP[k][1], IKR_PTR_R0, IKR_PTR_R1, v, RK_CREAM);
        rk_window(r, IKR_WIN[k], lab[k], vt[k], S_LAB, S_VAL, RK_COL[k]);
    }

    /* the LCD: left the name (or the page), right the last knob turned (or page 2's routing) */
    {
        const int32_t x0 = IKR_LCD[0] + 4 * ONE, x1 = IKR_LCD[2] - 4 * ONE, ym = (IKR_LCD[1] + IKR_LCD[3]) / 2;
        const int32_t y = ym - 3 * S_LCD, y2 = ym - 3 * S_LCD2;
        const char *left = mode == 2 ? "FILTER ENV" : mode == 1 ? "PAGE 2" : ik.name;
        rk_lcd(r, x0, y, rk_fit(left, S_LCD, 84 * ONE), left, RK_LCD_INK);
        const int32_t xd = x0 + 89 * ONE;                  /* the divider, at about 58 % */
        sq_tline(r, xd, IKR_LCD[1] + 4 * ONE, xd, IKR_LCD[3] - 4 * ONE, 2 * ONE, RK_LCD_GLOW);
        sq_tline(r, xd, IKR_LCD[1] + 4 * ONE, xd, IKR_LCD[3] - 4 * ONE, ONE, RK_LCD_DIM);
        const char *l2 = 0, *v2 = 0;
        if (mode == 1) { v2 = vt[1]; }
        else if (ik.last_k >= 0 && ik.last_mode == mode) { l2 = lab[ik.last_k]; v2 = vt[ik.last_k]; }
        if (v2) {
            const int32_t vw = rk_bw(S_LCD, v2);
            int32_t vx = x1 - vw;
            if (l2) {
                const int32_t room = vx - 5 * ONE - (xd + 4 * ONE);
                const int32_t s2 = rk_fit(l2, S_LCD2, room), lw = rk_bw(s2, l2);
                rk_lcd(r, vx - 5 * ONE - lw, y2 + 3 * (S_LCD2 - s2), s2, l2, RK_LCD_DIM);
            } else vx = xd + 4 * ONE + ((x1 - xd - 4 * ONE) - vw) / 2;
            rk_lcd(r, vx, y, S_LCD, v2, RK_LCD_INK);
        }
    }

    /* the voice LEDs */
    {
        const int32_t s = op1_dev_scale(), d = (IKR_LED_R * 2 * s) >> 10;
        for (int v = 0; v < 6; v++) {
            if (!ik_ui.gate[v]) continue;
            const int32_t x = rk_px(IKR_LED[v][0], 1), y = rk_px(IKR_LED[v][1], 0), h = IKR_LED_R;
            sq_rline(r, x - h - 600, y, x + h + 600, y, d + 1400, LED_GLOW);
            sq_rline(r, x - h * 7 / 10, y, x + h * 7 / 10, y, d * 9 / 10, LED_ON);
            sq_rline(r, x, y - h, x, y + h, (d * 6) / 10, LED_ON);
        }
    }
}

const op1_screen_t SCREEN_infekt = { ik_init, ik_update };
