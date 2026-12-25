/* PLOC 0.6 physical mapping, shared by the engine's controls (ploc_controls.c) and the screen. Preset ABI stays 0.4.
 * 0.7: the controls are the engine's own input (kennel 3.4 SDK, plugin API 2), so the screen no longer publishes a
 * token in the engine page flags for a separate controller file to find. */
#ifndef PLOC6_LINK_H
#define PLOC6_LINK_H
#include <stdint.h>
#include "ploc4_params.h"
/* The knob of the last Shift turn (0x80|knob, 0 for none): written by the controls (KeyHandler), read by the screen,
 * which shows that knob's Shift label while Shift is held. Once a byte in the engine page flags, now the engine's own. */
extern volatile uint8_t ploc_shift_mark;
static inline int p6_clamp(int x){return x<0?0:(x>32767?32767:x);}
static inline int p6_percent(int x){return (p6_clamp(x)*99+16383)/32767;}
static inline int p6_quality_light(int x){return 51+(p6_clamp(x)*204+16383)/32767;}
static inline int p6_impact_light(int x){return 51+(x*204+7)/15;}
static inline int p6_spray_count(int x){return (x*7+7)/15;}
#endif
