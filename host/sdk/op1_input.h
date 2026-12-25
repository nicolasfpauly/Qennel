/* Continuous selected-input synth extension. GPL-3.0-or-later with OP-1 firmware permission.
 * A .knl synth with input_engine:true extends its unchanged 16-byte voice prefix.
 * Old cores reject the new flag before executing it. No fake note or per-voice processing.
 */
#ifndef OP1_INPUT_H
#define OP1_INPUT_H
#include "op1_plugin.h"
typedef struct {
    op1_engine_t voice; /* silent ordinary voice callbacks; keyboard never gates the input */
    void (*reset)(int slot, uint32_t rate); /* audio thread: slot -1 deactivates; discard DSP/capture epoch */
    void (*process)(const int16_t *input, int16_t *output, const int16_t *params, uint32_t rate);
    void (*service)(void); /* main loop: bounded nonblocking work, optional */
    const op1_screen_t *tuner; /* optional T2 replacement, same lifetime as the plugin */
} op1_input_engine_t;
int op1_input_tuner_active(void); /* cheap audio/main/Gfx query; only this engine’s T2 */
/* The input engine playing as the current synth sound: its engine number (op1_synth_knobs(slot)[4] - OP1_ENGINE_MAGIC,
 * > 0) while one is selected in the synth slot (play mode 0, an input engine loaded), else 0. The test kn_input_bus
 * makes before it runs an engine's process(); cheap, any thread (an LFO's FX pass reads it to know the synth bus is an
 * input engine's, not voices': HEAVEN'S GATES' VOLUME). Core 3.4 and later (a file that imports it needs that core). */
int op1_input_current(void);
/* INPUT GAIN of the selected source, -12..+24 dB (0 default): kennel trims the input before process() by it (kennel
 * settings "input.gain.<source>", blue on an input engine's T2 page turns it). For a T2 page to show; any thread. */
#ifdef OP1_HOST
__attribute__((weak)) int op1_host_input_gain_db;
static inline int op1_input_gain_db(void) { return op1_host_input_gain_db; }
#else
int op1_input_gain_db(void);
#endif

/* Input observer chain (kennel/kn_input.c, kn_input_obs.h), for features that read or rewrite the selected input
 * (line clock, recording denoise, voice input). Called on the audio thread once per 64-sample block in every play
 * mode: `in` is R246's selected input for the block (input_mono_buf 0xFF800CB4, 64 mono samples) or 0 when the
 * block has none; `source` is core_input_source (0 mic, 1 line, 2 radio, 3 USB audio); `jack` is 1 while a line-in
 * cable is in (0x018B621C); `rate` is the measured block rate (22050 or 44100). Integers only, short.
 * Up to 4 observers run in priority order, registration order within one priority, all on the same block:
 *   OP1_INPUT_REWRITE  first; may rewrite `in` in place (cast away const: it is the buffer itself) and the rest of
 *                      the chain, the monitor and the tape then get the rewritten block. In input mode 0 with an
 *                      input buffer the rewriters run earlier in the block, at core_input_meter's entry, so R246's
 *                      sampler recording and the input meter get the rewritten block too; in other blocks
 *                      (resample mode, no input) they run first at the high-pass with the rest. Same call, same
 *                      arguments, once a block either way.
 *   OP1_INPUT_DEFAULT  op1_input_observe's one slot (the line clock, which also rewrites `in` with one stereo
 *                      channel left out while its clock runs, rebuilt from RX: it replaces any earlier rewrite).
 *   OP1_INPUT_READ     last; reads the block as the monitor and tape get it.
 * Return 1 to keep this block's dry input out of the monitor and the tape (an input engine such as Amp then gets
 * silence): the mute is the OR of every observer's return (a rewriter's from the earlier point too), and every
 * observer still runs. R246's sampler and the input meter take the block before the mute is applied and never see
 * it (they do see a rewrite).
 * op1_input_observe(fn): the default slot, as before the chain: 0 ok, -1 another observer has it (or the chain is
 * full); fn 0 removes the slot's observer. Features using it claim "input:observer" (op1_feature.h).
 * op1_input_observe_at(fn, priority): add fn at OP1_INPUT_REWRITE or OP1_INPUT_READ (OP1_INPUT_DEFAULT acts as
 * op1_input_observe); fn already in the chain moves; 0 ok, -1 bad arguments or the chain is full. No claim.
 * op1_input_unobserve(fn): take fn out; 0 ok, -1 not in the chain.
 * Register at OP1_EV_REGISTER or OP1_EV_BOOT_DONE (main thread, any time: each change is published whole). */
typedef int (*op1_input_observer_fn)(const int16_t *in, int source, int jack, uint32_t rate);
enum { OP1_INPUT_REWRITE = 0, OP1_INPUT_DEFAULT = 1, OP1_INPUT_READ = 2 };
int op1_input_observe(op1_input_observer_fn fn);
int op1_input_observe_at(op1_input_observer_fn fn, int priority);
int op1_input_unobserve(op1_input_observer_fn fn);
#ifndef OP1_HOST
typedef char op1_input_size[(sizeof(op1_input_engine_t)==32)?1:-1];
#endif
#endif
