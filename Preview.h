#include <stdint.h>
// Serial calls only. Supply eight knob words, four envelope words and 88200 output samples.
void q_render(int engine, const int16_t *k, const int16_t *env, int octave, int16_t *out);
