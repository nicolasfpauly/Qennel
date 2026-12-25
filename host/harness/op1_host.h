#pragma once
#include <stdint.h>
#include <string.h>
extern int16_t host_sine[8192],host_voice_vel[6],host_voice_env[128],host_knobs[8][8],host_accel[3];
extern int32_t host_pitch_inc[128];
extern uint8_t host_voice_mem[216],host_shift;
extern int host_slot;
extern const uint8_t *host_sample_buffer[8];
extern volatile uint8_t op1_fx_page[3][4],op1_eng_page[4];
extern int16_t host_fx_knobs[3][8],host_fx_meter[3];
extern void *host_fx_scratch[3];
#define OP1_VOICE_BASE ((uintptr_t)host_voice_mem)
#define OP1_VOICE_ENV host_voice_env
#define OP1_VOICE_VEL host_voice_vel
#define OP1_PITCH_INC host_pitch_inc
#define OP1_SINE_TABLE host_sine
#define OP1_SCREEN_SLOT host_slot
#define OP1_TEXT_SIZE 256
static inline const int16_t *op1_synth_knobs(int i){return host_knobs[i&7];}
static inline int op1_current_slot(void){return host_slot;}
static inline const uint8_t *op1_sample_buffer(int i){return host_sample_buffer[i&7];}
static inline const int16_t *op1_sample_data(const uint8_t *b){return (const int16_t *)(b+4160)+8;}
static inline const int16_t *op1_sample_peaks(const uint8_t *b){return (const int16_t *)(b+4);}
extern int16_t host_t2[8];
static inline const volatile int16_t *op1_t2_words(int i){return host_t2;}
#ifdef Q_STRUM
extern const uint8_t q_bank[];
#define STRUM_BANK q_bank
#endif
static inline void *op1_raster(void){return 0;}
#define op1_raster_line(...) ((void)0)
#define op1_screen_draw(...) ((void)0)
#define op1_node_set_transform(...) ((void)0)
