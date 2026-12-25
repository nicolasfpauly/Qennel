/* PLATTER: dusty electric keys (kennel synth engine, platter.knl). Four electric keyboards played off a record: a Rhodes,
 * a Wurlitzer, a Clavinet D6 and a Pianet T, by resynthesis of their recordings (TINE's voice, ../tine: tine_core.h).
 * The record stage on the voices' sum
 * (platter_record.h) adds the amp (preamp, tremolo, presence, phaser), the platter's wow and flutter, the record's age
 * (bandwidth, hiss, rumble, crackle) and a brake that stops the platter and starts it again; the platter's speed
 * reaches the voices, so every note of a chord warps together and a brake slows the notes themselves.
 *
 * Per voice and call (R246 calls 128 samples at 88.2 kHz): TINE's voice plays the recording's attack, then its
 * measured harmonics (a table rebuilt each block) and inharmonic partials; BARK picks the layer a full-velocity key
 * lands on. The engine shapes its
 * own level (own_envelope): the recordings' decay while the key is held, the damper after it (or the sustain pedal,
 * the blue push).
 *
 * Page 1: blue INSTRUMENT (4 stops), green BARK (the layer: soft and round -> hard and barking; the top also pushes the
 * amp's preamp), white WOW (the platter's warp and flutter), orange DUST (the record's age: crackle, hiss, rumble,
 * bandwidth). Shift: blue TREMOLO (rate and depth on one curve), green TONE (dark to bright about a flat centre),
 * white DAMPER (felt -> no damper), orange BRAKE (stop time). Pushes: blue sustain pedal (latch), green phaser, white
 * the record's speed (33 / 45 / 78), orange brake (the platter stops; push again and it starts).
 *
 * Integers only in the audio path; the divisions are per note or per block.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE).
 * Samples (TINE): jRhodes3d by Jeff Learman (CC BY 4.0), Wurlitzer EP200 and Pianet T by Greg Sullivan (CC BY 3.0),
 * the Stevie Clavinet set (licence unknown, used on the owner's decision; TINE's README).
 * Art: the turntable panel by Rackes (op-forums), traced (PROVENANCE.md). */
#if defined(OP1_HOST) && !defined(ENGINE_HOST_TEST)
#define ENGINE_HOST_TEST                     /* host builds: the L1 pool's stubs (no pool) */
#endif
#include "op1_plugin.h"
#include "platter_dsp.h"
#include "platter_view.h"
#include "../tine/tine_voice.h"            /* TINE's resynthesis voice, shared from its folder */
#include "../tine/tine_data.h"            /* the file keeps its two small shared tables; the recordings are the parts' */
#include "platter_parts.h"
#include "../tine/tine_core.h"
#ifndef PL_PROF
#define PL_PROF(n) ((void)0)              /* platter_demo.c PL_PROFILE: cycle stamps per stage */
#endif

static inline int32_t clampi(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline int32_t absi(int32_t a) { return a < 0 ? -a : a; }
static inline int32_t bitlen(uint32_t x)
{
#ifdef __bfin__
    return x >> 31 ? 32 : 31 - (int32_t)__builtin_bfin_norm_fr1x32((int32_t)x);
#else
    return x ? 32 - __builtin_clz(x) : 0;
#endif
}
static inline int32_t knob(const int16_t *k, int i) { return k[i] < 0 ? 0 : k[i]; }

/* a x r, r Q16 (r < 2^32): three 32-bit products, no libgcc. Overflows when the result passes 2^32 (callers check). */
static inline uint32_t mulq16(uint32_t a, uint32_t r)
{
    const uint32_t rh = r >> 16, rl = r & 0xFFFF;
    return a * rh + (a >> 16) * rl + (((a & 0xFFFF) * rl) >> 16);
}
/* 2^(-l), l log2 Q24 (>= 0) -> Q30 */
static int32_t pl_exp2n(int32_t l)
{
    if (l <= 0) return (1 << 30) - 1;
    const int32_t i = l >> 16, n = i >> 8, t = i & 255, f = l & 0xFFFF;
    if (n > 29) return 0;
    const int32_t a = PL_EXP2[t], b = PL_EXP2[t + 1];
    int32_t v = a - ((((a - b) >> 4) * (f >> 4)) >> 8);
    if (v > (1 << 30) - 1) v = (1 << 30) - 1;
    return v >> n;
}
/* 2^(x / 256), x signed Q8 octaves (-16 .. 15 octaves) -> Q16 */
static uint32_t pl_exp2s(int32_t x)
{
    if (x <= -16 * 256) return 0;
    if (x >= 15 * 256) return 0xFFFFFFFFu;
    const int32_t n = x >> 8, t = x & 255;                         /* x = 256 n + t, t >= 0 */
    const uint32_t m = (uint32_t)(PL_EXP2[256 - t]) >> 14;         /* 2^(t / 256 - 1), Q16 */
    return n + 1 >= 0 ? m << (n + 1) : m >> -(n + 1);
}
/* log2(x) Q8 */
static int32_t pl_log2(uint32_t x)
{
    if (!x) return 0;
    const int32_t l = bitlen(x) - 1;
    const uint32_t m = l >= 16 ? x >> (l - 16) : x << (16 - l);    /* 2^16 .. 2^17 - 1 */
    const int32_t i = (int32_t)((m >> 8) & 255), f = (int32_t)(m & 255);
    const int32_t v = PL_LOG2[i] + (((PL_LOG2[i + 1] - PL_LOG2[i]) * f) >> 8);   /* Q16 */
    return (l << 8) + (v >> 8);
}
/* sin of a turn fraction (2^32 = one turn), Q15 */
static inline int32_t pl_sin32(uint32_t ph) { return pl_tab(PL_SIN, (int32_t)(ph >> 22), (int32_t)((ph >> 7) & 0x7FFF), 15); }

/* ---------------- the shared state the record stage publishes (platter_record.h) ---------------- */
static volatile int32_t pl_speed = 65536;     /* the platter's speed for the voices' next block, Q16 */
static volatile uint8_t pl_pedal;             /* the sustain pedal (blue push) */
static volatile uint8_t pl_active;            /* bit v: voice v has a note (set at note_on, cleared when done) */
static uint32_t pl_blk;                       /* blocks (the record stage counts them) */
static volatile uint8_t pl_rend;              /* bit v: voice v rendered sound this block (the sum block clears it) */
static volatile pl_view_t pl_view;

/* ---------------- the instruments ---------------- */
#define INC_C1 1592578u                        /* C1 (32.703 Hz) in R246's 88.2 kHz steps */
#define OC_C4 (3 * 256)                        /* C4 in octaves from C1, Q8 */

/* the amp's preamp drive at BARK 0 and 100 (Q12, clamped to 1.0 .. 4.0x; a row of 0, 0 = no preamp): one preamp for
 * every note, in the record stage, as the modelled voices had it. The Rhodes suitcase's comes in over BARK (unity up to
 * BARK 29 %, then up to 3.4x), the Wurlitzer's is always in (1.0 .. 3.7x), the Clavinet's a little pushed (unity up to
 * 68 %, then up to 1.5x), the Pianet none */
static const int16_t PL_DRV_AB[PL_INSTS][2] = { { 0, 14000 }, { 4096, 15000 }, { 0, 6000 }, { 0, 0 } };

typedef struct {
    tn_voice_t tv;                     /* TINE's voice */
    uint32_t relstep;                  /* the damper's step at DAMPER 0 (the instrument's, by key) */
    uint8_t inst, fresh, held, damped, done, ready, gup, pad;    /* gup: the damper was up last block */
} pl_voice_t;

static pl_voice_t pl_v[OP1_VOICES];

/* The L1 pool's synth partition: one lease (op1_l1_claim_state), TINE's (tn_l1_t: the six voices' last tables as state,
 * then its tables and scratch, 8,176 of 8,192 bytes). Without the pool everything runs on the home copy. */
static tn_l1_t pl_home __attribute__((aligned(32)));
static uint8_t pl_home_ok;
typedef char pl_l1_fits[sizeof(tn_l1_t) <= 8192 && !(TN_L1_STATE & 3) ? 1 : -1];
static void pl_tables_in(tn_l1_t *L)
{
    for (int i = 0; i < 257; i++) L->cs[i] = tn_cs_u[i];
    for (int i = 0; i < 128; i++) L->tw[i] = tn_tw_u[i];
    for (int i = 0; i < 257; i++) L->e2[i] = tn_e2[i];
    for (int i = 0; i < 128; i++) L->br7[i] = tn_br7[i];
    for (int i = 0; i < 256; i++) L->cw[i] = tn_cw_u[i];
}
static tn_l1_t *pl_lease(void)
{
    if (!pl_home_ok) { pl_tables_in(&pl_home); pl_home_ok = 1; }
    int fresh = 0;
    tn_l1_t *L = (tn_l1_t *)op1_l1_claim_state(OP1_L1_SYNTH, &pl_home, TN_L1_STATE, sizeof(tn_l1_t), &fresh);
    if (!L) return &pl_home;
    if (fresh) pl_tables_in(L);
    return L;
}
/* R246's target pitch per voice (the key, never a glide's start; LUDWIG and TINE read it the same way) */
#ifdef OP1_HOST
int32_t pl_host_target[OP1_VOICES];
#define PL_VOICE_TARGET(v) pl_host_target[v]
#else
#define PL_VOICE_TARGET(v) (((const volatile int32_t *)0xFF8012D4)[v])
#endif

/* ---------------- TINE's voices ---------------- */
#define PL_TN_FADE 163840u                     /* a re-struck key's old voice: ~60 dB in 6 ms (log2 Q16 a block) */
/* the level into the amp (log2 Q11, on TINE's layer law): a C4 at BARK 45, velocity 127 peaks on the bus where the
 * modelled voices' did (Rhodes 5,830, Wurlitzer 5,067, Pianet 5,614, Clavinet 10,640 before the chord gain, the OP-1's bus level), so the
 * preamp's clip, the chord gain and the limiter see what they were tuned on */
static const int16_t PL_TN_TRIM[4] = { 3439, 4337, 3984, 4025 };

static void pl_tn_start(pl_voice_t *V, int vi, int ti, const int16_t *k)
{
    uint32_t key = (uint32_t)PL_VOICE_TARGET(vi);
    if (!key) key = (uint32_t)OP1_PITCH_INC[OP1_BLOCK - 1];
    /* the key and the block's increment, as TINE asks: the voice plays OP1_PITCH_INC each block (bend, portamento),
     * so a glide sounds as a glide and ends on the key */
    tn_note_start(&V->tv, ti, key, (uint32_t)OP1_PITCH_INC[OP1_BLOCK - 1], OP1_VOICE_VEL[vi] >> 8, knob(k, 1));
    V->tv.law += PL_TN_TRIM[ti]; V->tv.lgs += PL_TN_TRIM[ti];   /* the synth's level and the attack's, both; the key-release
                                                                 * sound's too (tn_note_release takes law as it is then) */
    V->relstep = V->tv.relstep; V->gup = 1;
    /* a re-struck key: the same tine can't ring twice, so a released voice of the same instrument and key fades (6 ms) */
    for (int i = 0; i < OP1_VOICES; i++) {
        pl_voice_t *o = &pl_v[i];
        if (i == vi || !o->ready || o->done || o->held || o->fresh) continue;
        if (o->inst == V->inst && o->tv.midi == V->tv.midi) o->damped = 2;
    }
}

static void pl_tn_render(pl_voice_t *V, int vi, tn_l1_t *L, int16_t *out, const int16_t *k)
{
    tn_voice_t *v = &V->tv;
    /* the damper: on after the key unless the pedal holds it up (or DAMPER at the top: 124 and up, no damper); DAMPER
     * stretches it, / 2^(d / 16) */
    const int32_t dmp = k[7] & 127;
    int gate = V->held || pl_pedal || dmp >= 124;
    /* the key-release sound (TINE's Pianet and Clavinet) on the damper's fall only: key up, or the pedal let up after
     * it; not on a re-struck key's fade (damped 2), which also drops one still waiting for its attack excerpt's end */
    if (V->damped == 2) { gate = 0; v->relstep = (int32_t)PL_TN_FADE; tn_release_cancel(v); }
    else {
        v->relstep = dmp ? (int32_t)((V->relstep * (uint32_t)(pl_exp2n(dmp << 20) >> 14)) >> 16) : (int32_t)V->relstep;
        if (V->gup && !gate) tn_note_release(v);
    }
    V->gup = (uint8_t)gate;
#if defined(__bfin__)
    uint32_t astat;                                                /* TINE's products round to nearest even */
    __asm__ volatile ("%0 = ASTAT;" : "=d"(astat));
    __asm__ volatile ("R0 = ASTAT; BITCLR(R0, 8); ASTAT = R0;" ::: "R0");
#endif
    /* the platter's speed: pitch and the note's time (its level the record stage takes, once for every voice) */
    const int end = tn_note_block(v, L, L->tab[vi], out, (uint32_t)OP1_PITCH_INC[OP1_BLOCK - 1], (uint32_t)pl_speed, gate);
#if defined(__bfin__)
    __asm__ volatile ("ASTAT = %0;" :: "d"(astat));
#endif
    if (end) { V->done = 1; pl_active &= (uint8_t)~(1u << vi); }
}

/* ---------------- the engine's calls ---------------- */
static int pl_finished(void *self)
{
    pl_voice_t *s = &pl_v[op1_voice_index(self)];
    if (s->done == 1) { s->done = 2; return 1; }
    return 0;
}

static void pl_note_on(void *self, const int16_t *k)
{
    const int vi = op1_voice_index(self);
    pl_voice_t *s = &pl_v[vi];
    (void)k;
    s->fresh = 1; s->held = 1; s->damped = 0; s->done = 0; s->ready = 1;
    pl_active |= (uint8_t)(1u << vi);
}

static void pl_note_off(void *self)
{
    pl_v[op1_voice_index(self)].held = 0;
}

static void pl_render(void *self, int16_t *out, const int16_t *k)
{
    const int vi = op1_voice_index(self);
    pl_voice_t *s = &pl_v[vi];
    if (!s->ready || s->done) {
        for (int i = 0; i < OP1_BLOCK; i++) out[i] = 0;
        return;
    }
    PL_PROF(0);
    tn_l1_t *L = pl_lease();
    if (s->fresh) {                                                /* R246 writes pitch and velocity after note_on */
        s->fresh = 0;
        pl_parts_find();
        s->inst = (uint8_t)pl_inst_play(knob(k, 0));               /* a held note keeps its instrument */
        if (!pl_inst_have(s->inst)) {                              /* no instrument installed: silence */
            s->done = 1; pl_active &= (uint8_t)~(1u << vi);
            for (int i = 0; i < OP1_BLOCK; i++) out[i] = 0;
            return;
        }
        pl_tn_start(s, vi, PL_TN[s->inst], k);
    }
    PL_PROF(6);
    pl_tn_render(s, vi, L, out, k);
    pl_rend |= (uint8_t)(1u << vi);
}

#ifndef PL_NO_RECORD
#include "platter_record.h"
#endif

const op1_engine_sum_t ENGINE_platter = {
    { pl_note_on, pl_render, pl_note_off, { OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_PAGE, OP1_PRESS_PAGE } },
    pl_finished,
#ifndef PL_NO_RECORD
    pl_block,
#else
    0,
#endif
};

#ifndef PL_NO_SCREEN
#include "platter_ui.h"
#endif
