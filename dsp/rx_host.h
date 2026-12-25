#include <math.h>
#include <stdint.h>
#define OP1_BLOCK 128
#define OP1_VOICES 1
extern uint32_t engine_host_pitch[128];
#define OP1_PITCH_INC ((const int32_t *)engine_host_pitch)
static int16_t host_sine[8192];
#define OP1_SINE_TABLE host_sine
static inline int op1_voice_index(const void *v){return 0;}
static inline int op1_voice_vel_gain(const void *v){return 32766;}
static inline int op1_preset_trim(const int16_t *k){return k[7]>0?k[7]:8192;}
