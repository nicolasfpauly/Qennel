/* BELLOWS: a sample-free accordion synth engine for the original OP-1 (hundekraft kennel).
 *   blue   BELLOWS  air pressure: soft and breathy .. forceful (loudness, reed drive, attack speed, breath)
 *   green  REEDS    the register: two reeds with the octave below (16', bandoneon) .. two reeds beating gently with
 *                   the octave above (8' + 4', the default) .. beating up to 7 Hz (wet musette), more nasal
 *   white  BODY     wooden body: dry and close .. resonant .. full with a swept ensemble
 *   orange RELEASE  how fast the air leaves the reeds after key-up: 15 ms .. 2.5 s (the stock T2 envelope still
 *                   shapes the level and ends the voice)
 * The DSP is bellows_dsp.c; the screen is bellows_screen.c.
 * Copyright (C) 2026 Nola Drift / SammiBabe666. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE). */
#include "op1_plugin.h"
#include "bellows_dsp.h"

bl_voice_t bl_voices[OP1_VOICES];            /* one per firmware voice; the screen reads them */

static inline int voice_of(void *self)
{
    int i = op1_voice_index(self);
    return i < 0 ? 0 : (i >= OP1_VOICES ? OP1_VOICES - 1 : i);
}

static void bl_on(void *self, const int16_t *params)
{
    int i = voice_of(self);
    (void)params;
    bl_note_on(&bl_voices[i], i);
}

static void bl_off(void *self)
{
    bl_note_off(&bl_voices[voice_of(self)]);
}

static void bl_rnd(void *self, int16_t *out, const int16_t *params)
{
    bl_render(&bl_voices[voice_of(self)], out, params, OP1_PITCH_INC, op1_voice_vel_gain(self), op1_preset_trim(params));
}

const op1_engine_t ENGINE_bellows = { bl_on, bl_rnd, bl_off,
                                      { OP1_PRESS_NONE, OP1_PRESS_NONE, OP1_PRESS_NONE, OP1_PRESS_NONE } };
