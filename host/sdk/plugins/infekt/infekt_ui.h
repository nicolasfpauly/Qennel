/* Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
/* INFEKT's engine -> screen state (read-only for the screen; the engine writes it once a render call). Stable: the
 * screen (infekt_screen.c, cf3 "Capsid") is built against it on its own branch; fields are only ever added at the end.
 *   gate[v]   voice v (0..5) holds a key and its amp envelope is not releasing
 *   level[v]  voice v's peak in its last block, 0..32767
 *   peak      the output's peak, falling slowly (a block takes 1/64 of it)
 *   macro[k]  the four page-1 knobs as the voices last heard them (after R246's LFO), 0..32767, 16384 = the single
 *   page2[k]  words 5, 6, 7 (filter env amount, routing x mode, sub/noise | osc 2 interval << 8); [3] unused
 *   fenv[v]   voice v's filter envelope, 0..32767 */
#ifndef INFEKT_UI_H
#define INFEKT_UI_H
#include <stdint.h>
typedef struct {
    uint8_t gate[6];
    int16_t level[6];
    int16_t peak;
    int16_t macro[4];
    int16_t page2[4];
    int16_t fenv[6];
} ik_ui_t;
extern volatile ik_ui_t ik_ui;
#endif
