/* BELLOWS: the reed voice, kept apart from the engine descriptor so the same code runs on the OP-1, in the host tests
 * and in the Blackfin simulator benchmark. Integer only; no division or table building in the sample loop.
 * Copyright (C) 2026 Nola Drift / SammiBabe666. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE). */
#ifndef BELLOWS_DSP_H
#define BELLOWS_DSP_H
#include <stdint.h>

#define BL_BLOCK   128            /* samples per render call, at 88.2 kHz (OP1_VOICE_RATE) */
#define BL_ENS_N   256            /* ensemble delay line per voice (5.8 ms at the voice's 44.1 kHz) */

typedef struct {
    uint32_t pa, pb, pc;          /* reed phases: A, its detuned partner B, the octave reed C */
    int32_t  press;               /* air pressure reaching the reeds, Q15 (1.0 = full push) */
    int32_t  lp, lp2, lp3, sh;    /* reed-chamber low-pass (three poles) and the radiation shelf */
    int32_t  f1l, f1b, f2l, f2b;  /* two body formants (state-variable filters) */
    int32_t  dcx, dcy;            /* DC blocker */
    int32_t  nlp;                 /* breath noise colour */
    int32_t  prev;                /* last 44.1 kHz output, for the interpolation */
    int32_t  sag;                 /* pitch offset from speaking and closing, Q16 ratio */
    int32_t  drift;               /* slow reed drift, Q16 ratio */
    uint32_t rng;                 /* per-voice noise */
    uint32_t lfo;                 /* the player's slow bellows push */
    uint32_t ens;                 /* ensemble sweep */
    int32_t  ens_d;               /* ensemble delay last block (Q8 samples) */
    uint16_t ei;                  /* ensemble write index */
    uint8_t  gate, alive, need_note, note;
    uint32_t ticks;               /* render calls: the screen sees a voice is still being rendered */
    int16_t  ens_buf[BL_ENS_N];
} bl_voice_t;

/* voice index (0..5) seeds the voice's own noise and drift */
void bl_note_on(bl_voice_t *v, int index);
void bl_note_off(bl_voice_t *v);
/* out[128]; k = the four knob words (0..32767); inc[128] = per-sample phase increments (2^32 = one cycle at 88.2 kHz);
 * vel = velocity gain Q15; trim = preset trim Q13 (8192 = 1x) */
void bl_render(bl_voice_t *v, int16_t *out, const int16_t *k, const int32_t *inc, int32_t vel, int32_t trim);
/* MIDI note of a phase increment (nearest semitone) */
int bl_note_of_inc(uint32_t inc);

#endif
