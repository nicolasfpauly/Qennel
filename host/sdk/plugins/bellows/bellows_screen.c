/* BELLOWS screen: a small wooden button accordion lying on its side (bellows.svg, drawn by tools/gen_screen.py).
 *
 *   breathing : the air pressure the voices are actually rendering opens the bellows (x scale about their centre),
 *               the end boxes travel with them; chords open them a little further. Key-up lets the pressure fall at
 *               the RELEASE rate, so the bellows close as the sound does. A voice the firmware has freed (no render
 *               for 40 ms) counts as closed.
 *   keys      : each sounding note presses its treble button (C D E F G A B C, wrapping by octave; a sharp shares
 *               the button below).
 *   blue      : how far a breath opens them (through the pressure) and the air wisps rising (0..5)
 *   green     : reeds lit in the bass box's six holes (1..6), trembling while air flows
 *   white     : body rings off both ends (0..3)
 *   orange    : the air-valve lever, 0 .. 45 degrees
 *   bars      : live knob values under the four labels (stroke text drawn after the SVG)
 *
 * Copyright (C) 2026 Nola Drift / SammiBabe666. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE). */
#include "op1_plugin.h"
#include "seq/seq_text.h"
#include "bellows_dsp.h"
#include "bellows_geom.h"
#pragma GCC optimize("Os")

extern bl_voice_t bl_voices[OP1_VOICES];

static void *n_bel, *n_lp, *n_rp, *n_valve;
static void *n_air[G_N_AIR], *n_rd[6], *n_lr[3], *n_rr[3], *n_k[G_N_KEYS], *n_kf[G_N_KEYS], *n_bar[4];
static uint32_t last_tick[OP1_VOICES];
static int32_t stale_ms[OP1_VOICES];
static int32_t breath;               /* Q15, smoothed */
static uint32_t clock_ms;
static uint32_t rng = 0x6D2B79F5u;

static const char *const LABEL[4] = { "BELLOWS", "REEDS", "BODY", "RELEASE" };
static const uint8_t LABEL_LEN[4] = { 7, 5, 4, 7 };           /* no strlen: the core exports none */
static const uint8_t COLOR[4][4] = { { 0x69, 0x8E, 0xFF, 0xFF }, { 0x00, 0xED, 0x95, 0xFF },
                                     { 0xFF, 0xFF, 0xFF, 0xFF }, { 0xFF, 0x3A, 0x5D, 0xFF } };
static const uint8_t DIATONIC[12] = { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };

static void name_n(char *b, const char *p, int i) { while (*p) *b++ = *p++; *b++ = (char)('0' + i); *b = 0; }
static void *find(void *scr, const char *p, int i) { char id[8]; name_n(id, p, i); return op1_find_node(scr, id); }

static void put(void *n, int32_t a, int32_t b, int32_t c, int32_t d, int32_t tx, int32_t ty)
{
    if (!n) return;
    int32_t m[9] = { a, b, 0, c, d, 0, tx, ty, 1024 };
    op1_node_set_transform(n, m);
}
static void move(void *n, int32_t dx, int32_t dy) { put(n, 1024, 0, 0, 1024, dx, dy); }
static void vis(void *n, int on) { if (n) op1_node_set_visible(n, on); }
static inline int32_t tsin(int32_t a) { return OP1_SINE_TABLE[a & 8191]; }

static void bs_init(void *scr)
{
    n_bel = op1_find_node(scr, "bel");
    n_lp = op1_find_node(scr, "lp");
    n_rp = op1_find_node(scr, "rp");
    n_valve = op1_find_node(scr, "valve");
    for (int i = 0; i < G_N_AIR; i++) n_air[i] = find(scr, "air", i);
    for (int i = 0; i < 6; i++) n_rd[i] = find(scr, "rd", i);
    for (int i = 0; i < 3; i++) { n_lr[i] = find(scr, "lr", i); n_rr[i] = find(scr, "rr", i); }
    for (int i = 0; i < G_N_KEYS; i++) { n_k[i] = find(scr, "k", i); n_kf[i] = find(scr, "kf", i); }
    for (int i = 0; i < 4; i++) n_bar[i] = find(scr, "bar", i);
}

static void bs_update(void *scr, int dt)
{
    if (dt < 0) dt = 0;
    if (dt > 100) dt = 100;
    clock_ms += (uint32_t)dt;
    int16_t kv[4];
    op1_synth_knobs_live(OP1_SCREEN_SLOT, kv);
    int32_t blue = kv[0], green = kv[1], white = kv[2], orange = kv[3];

    /* ---- what the voices are doing ---- */
    int32_t peak = 0, sounding = 0;
    uint8_t down[G_N_KEYS] = { 0 };
    for (int i = 0; i < OP1_VOICES; i++) {
        const bl_voice_t *v = &bl_voices[i];
        uint32_t t = v->ticks;
        if (t != last_tick[i]) { last_tick[i] = t; stale_ms[i] = 0; }
        else if (stale_ms[i] < 1000) stale_ms[i] += dt;
        if (stale_ms[i] > 40 || !v->alive) continue;           /* freed by the firmware, or silent */
        int32_t p = v->press > 32767 ? 32767 : v->press;
        if (p > peak) peak = p;
        if (p > 1600) sounding++;
        if (v->gate) {
            int n = v->note;
            down[(7 * (n / 12) + DIATONIC[n % 12]) % G_N_KEYS] = 1;
        }
    }
    int32_t target = peak + (sounding > 1 ? (sounding - 1) * 1500 : 0);
    if (target > 32767) target = 32767;
    /* follow up quickly, down at the pressure's own pace (the voices already fall at the RELEASE rate) */
    int32_t k = target > breath ? 9000 : 6000;
    k = (k * dt) >> 4;                                          /* per 16 ms */
    if (k > 32767) k = 32767;
    breath += ((target - breath) * k) >> 15;

    /* ---- bellows and the two ends ---- */
    int32_t s = 1024 + (((G_SMAX_Q10 - 1024) * breath) >> 15);  /* Q10 x scale */
    put(n_bel, s, 0, 0, 1024, G_CX * (1024 - s), 0);
    int32_t dx = G_HALF * (s - 1024);
    move(n_lp, -dx, 0);
    move(n_rp, dx, 0);

    /* ---- air wisps: count from breath and BELLOWS, rising ---- */
    static const uint8_t ORDER[G_N_AIR] = { 2, 1, 3, 0, 4 };
    int32_t amt = (breath * (13107 + ((blue * 19661) >> 15))) >> 15;
    int cnt_air = (amt * 5 * 5 / 4 + 16384) >> 15;
    if (cnt_air > G_N_AIR) cnt_air = G_N_AIR;
    for (int j = 0; j < G_N_AIR; j++) {
        int a = ORDER[j];
        if (j < cnt_air) {
            int32_t x0 = (a - 2) * G_AIR_PITCH;
            int32_t rise = -(int32_t)(((clock_ms * 4 + (uint32_t)a * 380u) % 1000u) * 4096 / 1000);   /* 0..-4 px */
            move(n_air[a], x0 * (s - 1024), rise);
            vis(n_air[a], 1);
        } else
            vis(n_air[a], 0);
    }

    /* ---- reeds: GREEN lights 1..6, trembling with the air ---- */
    int cnt_rd = 1 + ((green * 6) >> 15);
    for (int i = 0; i < 6; i++) {
        if (i < cnt_rd) {
            rng = rng * 1664525u + 1013904223u;
            int32_t j = (((int32_t)(int16_t)(rng >> 16) * 614) >> 15) * breath >> 15;   /* +-0.6 px */
            move(n_rd[i], j, 0);
            vis(n_rd[i], 1);
        } else
            vis(n_rd[i], 0);
    }

    /* ---- body rings: WHITE shows 0..3, pushed out a little by the breath ---- */
    int n_ring = white < 655 ? 0 : 1 + ((white * 3 - 1) >> 15);
    if (n_ring > 3) n_ring = 3;
    for (int i = 0; i < 3; i++) {
        int on = i < n_ring;
        int32_t push = (((int32_t)((clock_ms * 2 + (uint32_t)i * 330u) % 1000u) * 2048 / 1000) * breath) >> 15;
        if (on) { move(n_lr[i], -push, 0); move(n_rr[i], push, 0); }
        vis(n_lr[i], on);
        vis(n_rr[i], on);
    }

    /* ---- the treble buttons follow the notes ---- */
    for (int i = 0; i < G_N_KEYS; i++) {
        move(n_k[i], down[i] ? -3072 : 0, 0);
        vis(n_kf[i], down[i]);
    }

    /* ---- RELEASE: the valve lever, 0 .. -45 degrees about its pivot ---- */
    int32_t ang = -((orange * 1024) >> 15);                    /* 8192 = one turn: 1024 = 45 degrees */
    if (n_valve) op1_node_rotate(n_valve, G_VALVE_X * 1024, G_VALVE_Y * 1024, tsin(ang), tsin(ang + 2048));

    /* ---- value bars: scale x from the left end ---- */
    for (int i = 0; i < 4; i++) {
        int32_t sc = (kv[i] * 1024) >> 15;
        if (sc < 17) sc = 17;
        int32_t x0 = G_COLS[i] - G_BAR_HALF;
        put(n_bar[i], sc, 0, 0, 1024, x0 * (1024 - sc), 0);
    }

    op1_screen_draw(scr, dt);

    /* ---- labels in the core's stroke font, centred over the bars ---- */
    void *ras = op1_raster();
    for (int i = 0; i < 4; i++) {
        int32_t wq = (LABEL_LEN[i] * 6 - 2) * OP1_Q10(1.4);
        sq_text(ras, G_COLS[i] * 1024 - wq / 2, G_LABEL_Y * 1024, OP1_Q10(1.4), LABEL[i], OP1_Q10(1.1), COLOR[i]);
    }
}

const op1_screen_t SCREEN_bellows = { bs_init, bs_update };
