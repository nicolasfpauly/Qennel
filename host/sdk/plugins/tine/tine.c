/* TINE: a Rhodes (jRhodes3d, Jeff Learman, CC BY 4.0), a Wurlitzer EP200 and a Pianet T (Greg Sullivan, CC BY 3.0) and a
 * Clavinet (Stevie Clavinet, licence unknown, used on the owner's decision: README.md) for the OP-1
 * (kennel synth engine, own envelope), by resynthesis of the recordings, LUDWIG's technique: each key plays its
 * nearest recording's measured harmonics (a wave table rebuilt every block by one inverse FFT) and its strongest
 * inharmonic partials (free sine oscillators), after the recording's own first 30-50 ms. Stage 1: README.md.
 * This file is a test shell: the voice is tine_core.h (PLATTER will include it).
 *
 * Knobs (page 1)
 *   blue   INSTRUMENT  RHODES, WURLI, PIANET, CLAV in quarters (next notes)
 *   green  BARK        the layer a full-velocity key plays: softest .. hardest (tine_core.h tn_layer_law); a softer
 *                      key moves down from there (the OP-1's own keys play 127: the knob alone)
 *   white, orange      not used yet
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#include "op1_plugin.h"
#include "tine_voice.h"
#include "tine_data.h"
#include "tine_core.h"

typedef struct { tn_voice_t v; uint8_t live, gate, done, pad; } tn_slot_t;
tn_slot_t tn_v[OP1_VOICES] __attribute__((aligned(32)));
static tn_l1_t tn_home __attribute__((aligned(32)));
static uint8_t tn_home_ok, tn_seen[OP1_VOICES];
static volatile uint8_t tn_req[OP1_VOICES];
static volatile uint8_t tn_gate[OP1_VOICES];
static int8_t tn_last = 127;
static int16_t tn_k[8];
uint32_t tn_speed = 65536;                                      /* the platter's speed (Q16): 1 in this shell */
#ifdef TN_PROF
uint32_t tn_pt[8], tn_plast;
#endif

static inline int32_t tn_w(const int16_t *p, int i) { return p[i] < 0 ? 0 : p[i]; }

static void tn_tables_in(tn_l1_t *L)
{
    for (int i = 0; i < 257; i++) L->cs[i] = tn_cs_u[i];
    for (int i = 0; i < 128; i++) L->tw[i] = tn_tw_u[i];
    for (int i = 0; i < 257; i++) L->e2[i] = tn_e2[i];
    for (int i = 0; i < 128; i++) L->br7[i] = tn_br7[i];
    for (int i = 0; i < 256; i++) L->cw[i] = tn_cw_u[i];
}
static tn_l1_t *tn_lease(void)
{
    if (!tn_home_ok) { tn_tables_in(&tn_home); tn_home_ok = 1; }
    int fresh = 0;
    tn_l1_t *L = (tn_l1_t *)op1_l1_claim_state(OP1_L1_SYNTH, &tn_home, TN_L1_STATE, sizeof(tn_l1_t), &fresh);
    if (!L) return &tn_home;
    if (fresh) tn_tables_in(L);
    return L;
}
#ifdef OP1_HOST
int32_t tn_host_target[6];
#define TN_VOICE_TARGET(v) tn_host_target[v]
#else
#define TN_VOICE_TARGET(v) (((const volatile int32_t *)0xFF8012D4)[v])
#endif
typedef char tn_l1_fits[sizeof(tn_l1_t) <= 8192 && !(TN_L1_STATE & 3) ? 1 : -1];

/* ---------------- the shell: knob words, R246's per-voice words, the L1 lease ---------------- */
static void tn_start(int vi)
{
    tn_slot_t *S = &tn_v[vi];
    tn_seen[vi] = tn_req[vi];
    const int32_t vel = OP1_VOICE_VEL[vi] >> 8;
    tn_note_start(&S->v, (tn_w(tn_k, 0) * TN_NINST) >> 15, (uint32_t)TN_VOICE_TARGET(vi), (uint32_t)OP1_PITCH_INC[OP1_BLOCK - 1],
                  vel, tn_w(tn_k, 1));
    S->live = 1; S->done = 0; S->gate = 1;
}
static void tn_block(int vi, tn_l1_t *L, int16_t *out)
{
    tn_slot_t *S = &tn_v[vi];
    const uint8_t g = tn_gate[vi];
    if (S->gate && !g) tn_note_release(&S->v);                             /* the key let go: its release sound */
    S->gate = g;
    if (tn_note_block(&S->v, L, L->tab[vi], out, (uint32_t)OP1_PITCH_INC[OP1_BLOCK - 1], tn_speed, S->gate)) S->done = 1;
}

/* ---------------- engine callbacks ---------------- */
static void tn_note_on(void *self, const int16_t *params)
{
    (void)params;
    const int vi = op1_voice_index(self);
    if (vi >= 0 && vi < OP1_VOICES) { tn_req[vi]++; tn_gate[vi] = 1; }
}
static void tn_note_off(void *self)
{
    const int vi = op1_voice_index(self);
    if (vi >= 0 && vi < OP1_VOICES) tn_gate[vi] = 0;
}
static int tn_finished(void *self)
{
    const int vi = op1_voice_index(self);
    if (vi < 0 || vi >= OP1_VOICES) return 1;
    if (tn_v[vi].done && tn_req[vi] == tn_seen[vi]) { tn_v[vi].done = 0; tn_v[vi].live = 0; return 1; }
    return 0;
}
static void tn_render(void *self, int16_t *out, const int16_t *params)
{
    const int vi = op1_voice_index(self);
    if (vi < 0 || vi >= OP1_VOICES) { for (int i = 0; i < OP1_BLOCK; i++) out[i] = 0; return; }
#if defined(__bfin__)
    uint32_t astat;                                                        /* products round to nearest even */
    __asm__ volatile ("%0 = ASTAT;" : "=d"(astat));
    __asm__ volatile ("R0 = ASTAT; BITCLR(R0, 8); ASTAT = R0;" ::: "R0");
#endif
    if (vi <= tn_last) {
        for (int j = 0; j < 8; j++) tn_k[j] = params[j];
    }
    tn_last = (int8_t)vi;
    TN_T0();
    tn_l1_t *L = tn_lease();
    TN_T(6);
    if (tn_req[vi] != tn_seen[vi] || !tn_v[vi].live) tn_start(vi);
    TN_T(7);
    tn_block(vi, L, out);
#if defined(__bfin__)
    __asm__ volatile ("ASTAT = %0;" :: "d"(astat));
#if defined(TN_PROF)
    for (int i = 0; i < 8; i++) ((volatile uint32_t *)0xFFB00800)[i] = tn_pt[i];
#endif
#endif
}

const op1_engine_env_t ENGINE_tine = {
    { tn_note_on, tn_render, tn_note_off, { 0, 0, 0, 0 } },
    tn_finished
};
