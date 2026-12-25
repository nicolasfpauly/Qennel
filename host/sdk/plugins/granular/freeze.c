/* Granular's freeze (Granular 0.10.0 by displayname808, op1r-src 6f1e147 keys.c), in the engine on kennel's raw keys
 * (op1_plugin.h OP1_ENG_RAW, plugin.json "raw_keys"; op1r 60's engine key callback). Until 2026-11-26 the companion
 * feature plugins/granfreeze (gesture Shift + red push); since then the gesture and the release keys are op1r's.
 * A red push on the T1 page of a granular sound (synth mode, no sample browser) turns FREEZE on and off; its press and
 * release are taken (Shift or not: the gain is Shift + red turn). While it is on, the key-up of a keyboard key that
 * played a synth note is taken, so VoiceCtl never gets the note off: the voice stays in R246's own envelope (the
 * sound's T2 ADSR, untouched) at its sustain level and the grains keep running. Notes held when it is turned on are
 * frozen when their keys come up; new notes add to the frozen ones (the oldest goes first when the play mode's voices
 * are full); a frozen key pressed again releases just that note. All frozen notes are released (op1_key_up, as latch.c;
 * the key's "sounding" byte 0x01AAD488 is cleared by the swallowed up) by turning it off and, as op1r's keys.c, by a
 * press of SYNTH (0x02), DRUM (0x03), left / right (0x24 / 0x25, octave), mic (0x2B), a sound key (s1..s3 0x2D..0x2F,
 * s4..s8 0x10..0x14) or a plain white push on the T1 page (0x3D, before the sample browser opens), and by a slot change
 * or another engine in the slot (or drum mode). STOP and a mode key (tape, mixer, ...) leave it on, as op1r. Off at
 * boot, not saved (upstream's freeze was not saved either). The T1 page shows "freeze" and a red play head (granular.c).
 * Threads: gr_freeze_key on the KeyHandler (the engine's input), gr_freeze_service on the main loop (OP1_EV_SLOT /
 * _SERVICE; OP1_EV_NOTES_RESET on the reset's thread), gr_freeze_on anywhere. No work in the audio path.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "../../op1_feature.h"
#include "../../op1_synth.h"

#ifdef OP1_HOST /* harness/granular_freeze_test.c sets them; other host builds of granular.c take these */
__attribute__((weak)) uint8_t host_key_sounding[24];
__attribute__((weak)) int32_t host_drum_bank, host_synth_oct, host_engine, host_mode;
__attribute__((weak)) int host_play_mode;    /* host_engine: the slot's engine order, 0 none */
#define KEY_SOUNDING(i) (host_key_sounding[i])
#define DRUM_BANK()     (host_drum_bank)
#define SYNTH_OCTAVE()  (host_synth_oct)
#define PLAY_MODE()     (host_play_mode)
#define ENGINE_ORDER()  (host_engine)
#define MODE()          (host_mode)
#else
#define KEY_SOUNDING(i) (((volatile uint8_t *)0x01AAD488)[i])
#define DRUM_BANK()     (*(volatile int *)0x01DE4C40 == 1)
#define SYNTH_OCTAVE()  (((const volatile int *)0x01DFE4E0)[*(volatile int *)0xFF8016D4 & 7])
#define PLAY_MODE()     (((const volatile int16_t *)(0x01B60EF0 + (*(volatile uint32_t *)0xFF8016D4 & 7) * 16))[4] >> 12)
#define ENGINE_ORDER()  ((int)op1_synth_knobs(*(volatile int *)0xFF8016D4 & 7)[4] - OP1_ENGINE_MAGIC)
#define MODE()          (*(volatile int *)0xFF907D58)                 /* ModeSwitcher: synth 0 */
#endif

#define KEY_RED    0x3E                                /* encoder pushes 0x3B..0x3E: blue, green, white, red */
#define KEY_WHITE  0x3D

enum { NONE, DOWN, FROZEN, DROP };
static uint8_t frozen, state[24], red_taken;
static int32_t note[24];
static uint32_t age[24], ages;
static int me;                                         /* granular's order, from the raw keys (only while it is current) */

static int key_index(int code)                         /* R246's note_key_index 0x019C3322, as latch.c */
{
    static const int8_t idx[0x36] = {
        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,  1,  3,  5,
        -1, -1, -1, -1, -1, -1, 10, 13, 15, 17, 20, 22,  7,  9, 11, 12,
         8, -1, -1, -1, -1, -1, -1,  0,  2,  4,  6, -1, -1, -1, -1, -1,
        14, 16, 18, 19, 21, 23 };
    return code >= 0 && code < 0x36 ? idx[code] : -1;
}
/* op1r keys.c's release keys: SYNTH 0x02, DRUM 0x03, left / right 0x24 / 0x25 (octave), mic 0x2B, the sound keys
 * s4..s8 0x10..0x14 and s1..s3 0x2D..0x2F (docs/firmware/input.md "Key code table") */
static int thaw_key(int code)
{
    return code == 0x02 || code == 0x03 || code == 0x24 || code == 0x25 || code == 0x2B ||
           (code >= 0x10 && code <= 0x14) || (code >= 0x2D && code <= 0x2F);
}
static int is_granular(void) { return me > 0 && ENGINE_ORDER() == me; }
static void release(int i)
{
    if (state[i] != FROZEN) return;
    state[i] = NONE;
    if (!DRUM_BANK()) { op1_note n = { note[i], 0x40, 1, { 0 }, 0 }; op1_key_up(&n); }   /* as R246's key release */
}
static void release_all(void) { for (int i = 0; i < 24; i++) release(i); }
static void forget(void) { for (int i = 0; i < 24; i++) if (state[i] == FROZEN) state[i] = NONE; }
/* the raw keys stop while another sound is current: a key's DOWN / DROP from before may never see its up */
static void unpair(void) { for (int i = 0; i < 24; i++) if (state[i] != FROZEN) state[i] = NONE; }
static int voices(void) { return PLAY_MODE() == 0 ? 6 : 1; }
static void make_room(int i)
{
    int n = 0;
    for (int j = 0; j < 24; j++) n += j != i && (state[j] == FROZEN || state[j] == DOWN);
    while (n >= voices()) {
        int old = -1;
        for (int j = 0; j < 24; j++)
            if (j != i && state[j] == FROZEN && (old < 0 || (int32_t)(age[j] - age[old]) < 0)) old = j;
        if (old < 0) break;
        release(old); n--;
    }
}
static void thaw(void) { frozen = 0; release_all(); }

/* OP1_ENG_RAW (the engine's input): every key event while a granular sound is the current synth slot's -> 1 taken */
int gr_freeze_key(int page, int code, int pressed)
{
    me = ENGINE_ORDER();
    const int i = key_index(code);
    if (i >= 0) {
        if (pressed) {
            if (DRUM_BANK()) return 0;
            if (frozen && state[i] == FROZEN) { release(i); state[i] = DROP; return 1; }
            if (frozen) make_room(i);
            state[i] = DOWN;                                /* R246 plays index + 0x35 + 12 * octave (feature-hooks.md) */
            note[i] = i + 0x35 + 12 * SYNTH_OCTAVE();
            age[i] = ++ages;
            return 0;
        }
        if (state[i] == DROP) { state[i] = NONE; return !KEY_SOUNDING(i); }   /* R246 played this down: its up is R246's */
        if (state[i] != DOWN) return 0;
        state[i] = NONE;
        if (!frozen || DRUM_BANK() || !KEY_SOUNDING(i)) return 0;   /* a sequencer player took the key: no byte */
        KEY_SOUNDING(i) = 0;                               /* what the stock key-up would clear */
        state[i] = FROZEN;
        return 1;
    }
    if (pressed && thaw_key(code)) thaw();
    if (code == KEY_RED && pressed && page == OP1_ENG_T1 && MODE() == 0) {   /* the press and its release are taken */
        red_taken = 1;
        if (frozen) thaw(); else frozen = 1;                      /* no toast (op1r): the page shows "freeze" */
        return 1;
    }
    if (code == KEY_RED && !pressed && red_taken) { red_taken = 0; return 1; }
    if (code == KEY_WHITE && pressed && page == OP1_ENG_T1 && MODE() == 0 && !op1_shift_held()) thaw();   /* op1r: before the browser */
    return 0;
}

/* the engine's service (main loop; NOTES_RESET on the reset's thread) */
void gr_freeze_service(int ev, int32_t arg)
{
    (void)arg;
    if (ev == OP1_EV_NOTES_RESET) forget();
    else if (ev == OP1_EV_SLOT) { frozen = 0; if (DRUM_BANK()) forget(); else release_all(); unpair(); }
    else if (ev == OP1_EV_SERVICE && frozen && (!is_granular() || DRUM_BANK())) {   /* another engine, drum mode: let go */
        frozen = 0;
        if (DRUM_BANK()) forget(); else release_all();
        unpair();
    }
}

int gr_freeze_on(void) { return frozen; }               /* the T1 page's marks (granular.c), the test */
