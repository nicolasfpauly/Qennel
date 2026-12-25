/* platter_view.h: what PLATTER's audio side publishes for its screen (platter_screen.h), and the control layout.
 * The audio thread writes pl_view once a block (the voice-sum block, which also runs with no voice sounding); the GUI
 * thread reads it (a torn read shows one odd frame at worst). The screen reads the knob words itself.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef PLATTER_VIEW_H
#define PLATTER_VIEW_H
#include <stdint.h>

/* blue, page 1: the instrument, four stops (op1_engine_knob_steps; step i's word is (2i + 1) * 32767 / 8) */
enum { PL_RHODES, PL_WURLI, PL_CLAV, PL_PIANET, PL_INSTS };
static const char pl_inst_names[PL_INSTS][8] = { "RHODES", "WURLI", "CLAV", "PIANET" };
static inline int pl_inst_of(int32_t w0) { int i = (int)(((w0 < 0 ? 0 : w0) * PL_INSTS) >> 15); return i > PL_INSTS - 1 ? PL_INSTS - 1 : i; }

/* the record's speeds (white push cycles them; the engine record's value 0) */
enum { PL_33, PL_45, PL_78, PL_SPEEDS };

/* brake states */
enum { PL_PLAYING, PL_BRAKING, PL_STOPPED, PL_STARTING };

typedef struct {
    uint32_t angle;              /* the platter's angle, 2^32 = one turn (follows the speed, the wow and the brake) */
    int32_t speed;               /* the platter's speed now, Q16 (65536 = the record's own speed; 0 stopped) */
    int16_t wow;                 /* the wow's pitch offset now, Q15 of +-30 cents (signed) */
    int16_t level;               /* the output's smoothed peak, 0..32767 */
    int16_t arm;                 /* the tonearm: 0 lifted (idle) .. 32767 on the record (a note playing) */
    int16_t trem;                /* the tremolo's gain now, Q15 (32767 = no dip) */
    uint32_t crackles;           /* +1 per audible crackle (the screen sparks the red marks on a change) */
    int16_t crack_amp;           /* the last crackle's size, 0..32767 */
    uint8_t brake;               /* PL_PLAYING .. PL_STARTING */
    uint8_t rpm;                 /* PL_33, PL_45, PL_78 */
    uint8_t inst;                /* the instrument the newest voice plays */
    uint8_t pedal;               /* the sustain pedal latch (blue push) */
    uint8_t phaser;              /* the phaser (green push) */
    uint8_t voices;              /* bit v: voice v sounding */
    uint32_t seq;                /* +1 per published block */
} pl_view_t;
#endif
