/* platter_ui.h: PLATTER's engine screen glue (GUI thread), #included at the end of platter.c: the knob steps, the
 * Shift layer, the four pushes and the frame heartbeat; the picture is platter_screen.h (pl_draw).
 *
 * Shift + turn (op1_engine_shift, saved with the sound, 0 = the default): blue TREMOLO (word 5), green TONE (word 6),
 * white DAMPER (word 7 bits 0..6), orange BRAKE time (word 7 bits 8..14).
 * Pushes: the core only toggles a knob's page flag on a push (OP1_PRESS_PAGE), so the screen turns the flags into
 * events once a frame and clears them; a page-2 word a turn changed while a flag was up is put back (as kastle):
 *   blue    the sustain pedal (a latch; not saved: a sound never loads with the pedal down)
 *   green   the phaser (word 7 bit 7, saved)
 *   white   the record's speed, 33 -> 45 -> 78 (the engine record's value 0, saved)
 *   orange  the brake (pl_brake_req; not saved: a sound never loads stopped). With the screen gone a stopped
 *           platter starts again by itself (platter_record.h, the heartbeat pl_hb).
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "../../hk/eng_push.h"

static int pl_ui_slot = -1;
static int16_t pl_ui_w[8];

static int pl_rpm_of(int slot)
{
    if (!pl_owner) pl_owner = op1_engine_rec_owner("platter");
    const int16_t *r = op1_engine_record(slot, pl_owner);
    return r ? clampi(r[0], 0, PL_SPEEDS - 1) : PL_33;
}

/* a turn of blue onto an instrument that isn't installed goes on to the next one that is, or back where it came from.
 * Only a turn: a loaded sound (its other words change too) keeps its own stop, so it plays right once the file is there */
static int pl_ui_skip(int slot, int16_t *w)
{
    if (slot != pl_ui_slot || w[0] == pl_ui_w[0]) return 0;
    for (int i = 1; i < 8; i++) if (w[i] != pl_ui_w[i]) return 0;
    const int was = pl_inst_of(pl_ui_w[0]), now = pl_inst_of(w[0]), d = now > was ? 1 : -1;
    if (now == was || pl_inst_have(now)) return 0;
    int i = now;
    while (i >= 0 && i < PL_INSTS && !pl_inst_have(i)) i += d;
    w[0] = i >= 0 && i < PL_INSTS ? (int16_t)((2 * i + 1) * (32768 / (2 * PL_INSTS))) : pl_ui_w[0];
    return 1;
}

/* the pushes, once a frame before drawing; returns the slot's words as they stand */
static void pl_ui_pushes(int slot)
{
    int16_t *w = (int16_t *)op1_synth_knobs(slot);
    const int same = slot == pl_ui_slot && w[4] == pl_ui_w[4];
    pl_parts_find();
    int put = pl_ui_skip(slot, w);
    if (op1_engine_page_get(0) | op1_engine_page_get(1) | op1_engine_page_get(2) | op1_engine_page_get(3)) {
        if (same)                                                  /* a turn while a flag was up: put the words back */
            for (int i = 5; i < 8; i++) if (w[i] != pl_ui_w[i]) { w[i] = pl_ui_w[i]; put = 1; }
        if (op1_engine_page_get(0)) { op1_engine_page_set(0, 0); pl_pedal = (uint8_t)!pl_pedal; }
        if (op1_engine_page_get(1)) { op1_engine_page_set(1, 0); w[7] = (int16_t)(w[7] ^ 0x80); put = 1; }
        if (op1_engine_page_get(2)) {
            op1_engine_page_set(2, 0);
            const int r = pl_rpm_of(slot) + 1;
            int16_t p[1] = { (int16_t)(r >= PL_SPEEDS ? PL_33 : r) };
            op1_engine_record_store(slot, "platter", p, 1);
        }
        if (op1_engine_page_get(3)) { op1_engine_page_set(3, 0); pl_brake_req++; }
    }
    if (put) ENG_PUSH_SET_KNOBS(slot, w);
    for (int i = 0; i < 8; i++) pl_ui_w[i] = w[i];
    pl_ui_slot = slot;
}

#include "platter_screen.h"

static void pl_scr_init(void *scr)
{
    op1_engine_knob_steps(&ENGINE_platter.voice, 0, PL_INSTS);    /* blue: the instrument, one stop a detent */
    op1_engine_shift(&ENGINE_platter.voice, 0, 1);                 /* Shift + blue: TREMOLO (word 5, fine) */
    op1_engine_shift(&ENGINE_platter.voice, 1, 1);                 /* Shift + green: TONE (word 6, fine) */
    op1_engine_shift(&ENGINE_platter.voice, 2, 1);                 /* Shift + white: DAMPER (word 7 bits 0..6) */
    op1_engine_shift(&ENGINE_platter.voice, 3, 1);                 /* Shift + orange: BRAKE (word 7 bits 8..14) */
    pl_draw_init(scr);
}

static void pl_scr_update(void *scr, int dt)
{
    const int slot = OP1_SCREEN_SLOT & 7;
    pl_hb++;
    pl_ui_pushes(slot);
    pl_draw(scr, dt, slot);
}

const op1_screen_t SCREEN_platter = { pl_scr_init, pl_scr_update };
