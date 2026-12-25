/* SPDX-License-Identifier: GPL-3.0-only */
/* Copyright (C) 2026 J0KERPACK (InfeKt-FM1, https://github.com/j0kerpack/InfeKt-FM1, 1.26.0, commit 91bb895: the voice's
 * structure, laws and tables this ports). Integer port Copyright (C) 2026 Hundekraft.
 * GPL-3.0 (no "or later"): derived from InfeKt-FM1's firmware/cleaner/engine (synth.c voice_block, sy_voice.c
 * osc_at / vr_filt / vr_amp, synth.c env_step / lfo_shape / matrix). PROVENANCE.md has the row.
 *
 * "infekt": InfeKt-FM1's voice as a kennel synth engine. A sound is a 256-byte single (the Virus-type patch the
 * engine reads); the OP-1 keeps the bytes the voice reads in the sound's engine data (infekt_layout.json), and the
 * knobs move a few of them on top (README.md "Controls"). Per voice call (one of InfeKt's blocks, 1.45 ms; the
 * samples at 44.1 kHz, 64 a call, interpolated to R246's 128 at 88.2 kHz: README.md "Rate"): the control block (envelopes, LFOs, matrix, every value the audio reads) in integers from
 * the generated laws (infekt_tables.h, gen_tables.py), then the samples: osc 1 and 2 (sine / wave - saw - pulse
 * morph, polyBLEP; waves 2..63 from infekt_waves.h), osc 3, sub, noise with colour, ring, FM, sync; filter 1 (two-pole
 * state-variable, serial 6 twice; the analog modes a ladder loop),
 * the saturation stage, filter 2, the routing and balance; the amp envelope (own_envelope: the single's), velocity
 * and patch volume, each part a pass of its own over small buffers. Integers only, no division per sample, no libc.
 * E5 added the wave tables 2..63, filter 1's analog modes 4..7 (the ladder), saturation 6..14, the LFO waves 6..67,
 * clocked LFOs (the OP-1's beat clock), LFO 3's fade and the stretch tuning (README.md "Ported in E5"). Not ported
 * (README.md "Left out"): effects, arp, unison and multi (R246 has its own), the oscillators' measured tick clock (the
 * plain path, as InfeKt under sync and FM), the six-voice gain, the user waves, the detune wander. */
#include "op1_plugin.h"
#include "infekt_layout.h"
#include "infekt_tables.h"
#include "infekt_waves.h"
#include "infekt_click.h"
#include "infekt_clip.h"
#include "infekt_ui.h"

#define PB 128
/* (2026-11-24, the instruction cache) code a steady block doesn't run is kept out of render's hot path, so fewer
 * 32-byte lines of the 16 KB instruction cache hold a block's code: IK_COLD functions go to a section of their own
 * (merge.ld puts it after this file's .text, before the kernels), IK_RARE branches to render's tail (README.md "CPU") */
#ifdef __bfin__
#define IK_COLD __attribute__((noinline, section(".text.ik_cold")))
#else
#define IK_COLD __attribute__((noinline))
#endif
#define IK_RARE(x) __builtin_expect(!!(x), 0)
#define IK_LIKELY(x) __builtin_expect(!!(x), 1)
enum {  /* the single's bytes by name (InfeKt-FM1 synth.c) */
    PORTA = 5, PAN = 10,
    O1_SHAPE = 17, O1_PW, O1_WAVE, O1_SEMI, O1_KF, O2_SHAPE, O2_PW, O2_WAVE, O2_SEMI, O2_DET, O2_FM, O2_SYNC,
    O2_FENV_PITCH, O2_FENV_FM, O2_KF,
    OSC_BAL = 33, SUB_VOL, SUB_SHAPE, OSC_VOL, NOISE_VOL, RING_VOL, NOISE_COL,
    CUT1 = 40, CUT2, RESO1, RESO2, FENV1, FENV2, FKF1, FKF2, FBAL, SAT_TYPE, A50, F1_MODE, F2_MODE, ROUTE,
    FE_A = 54, FE_D, FE_S, FE_ST, FE_R, AE_A, AE_D, AE_S, AE_ST, AE_R,
    L1_RATE = 67, L1_SHAPE, L1_ENV, L1_MODE, L1_SYM, L1_KF, L1_TRIG, L1_O1, L1_O2, L1_PW, L1_RESO, L1_FGAIN,
    L2_RATE = 79, L2_SHAPE, L2_ENV, L2_MODE, L2_SYM, L2_KF, L2_TRIG, L2_SHAPEAMT, L2_FM, L2_CUT1, L2_CUT2, L2_PAN,
    PATCH_VOL = 91, TRANSPOSE = 93,
    B_L3_RATE = PB + 7, B_L3_SHAPE, B_L3_MODE, B_L3_KF, B_L3_DEST, B_L3_AMT, B_L3_FADE,
    B_CLK_L1 = PB + 18, B_CLK_L2, B_CLK_L3 = PB + 21,
    B_FPOL1 = PB + 30, B_FPOL2, B_LINK, B_FBASE, B_FM_MODE, B_INIT_PH, B_PUNCH,
    B_O3_MODE = PB + 41, B_O3_VOL, B_O3_SEMI, B_O3_DET,
    B_V_O1SH = PB + 47, B_V_O2SH, B_V_PW, B_V_FM, B_V_FE1 = PB + 54, B_V_FE2, B_V_RES1, B_V_RES2,
    B_V_AMP = PB + 60, B_L1_DEST = PB + 79, B_L1_AMT, B_L2_DEST, B_L2_AMT
};
/* the matrix destinations -> the byte they move (InfeKt-FM1 synth.c DEST; the effects' and unused ones 0 here) */
static const uint8_t IK_DEST[120] = {
    0, PATCH_VOL, PATCH_VOL, PAN, TRANSPOSE, PORTA, O1_SHAPE, O1_PW, O1_WAVE, O1_SEMI, O1_KF,
    O2_SHAPE, O2_PW, O2_WAVE, O2_SEMI, O2_DET, O2_FM, O2_FENV_PITCH, O2_FENV_FM, O2_KF, OSC_BAL,
    SUB_VOL, OSC_VOL, NOISE_VOL, CUT1, CUT2, RESO1, RESO2, FENV1, FENV2, FKF1, FKF2, FBAL,
    FE_A, FE_D, FE_S, FE_ST, FE_R, AE_A, AE_D, AE_S, AE_ST, AE_R,
    L1_RATE, L1_SYM, L1_O1, L1_O2, L1_PW, L1_RESO, L1_FGAIN, L2_RATE, L2_SYM,
    L2_SHAPEAMT, L2_FM, L2_CUT1, L2_CUT2, L2_PAN, B_L3_RATE, B_L3_AMT, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    B_V_O1SH, B_V_O2SH, B_V_PW, B_V_FM, B_V_FE1, B_V_FE2, B_V_RES1, B_V_RES2, B_V_AMP, 0,
    0, 0, 0, 0, 0, 0, B_INIT_PH, 0, RING_VOL, NOISE_COL, 0,
    0, 0, 0, 0, B_O3_VOL, B_O3_SEMI, B_O3_DET, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static const uint8_t IK_SLOT[9][3] = {{64, 65, 66}, {67, 68, 69}, {67, 70, 71}, {72, 73, 74}, {72, 75, 76},
                                      {72, 77, 78}, {103, 104, 105}, {106, 107, 108}, {109, 110, 111}};

#define Q8(x) ((int32_t)(x) << 8)
#define IK_OUT_G 30800                 /* x 1.88 (+5.5 dB), Q14: INIT's level as the oracle's (L + R) / 2 (test/oracle.py) */
#ifndef IK_LIFT
#define IK_LIFT 2                      /* the output lift (2026-11-24): x 2^IK_LIFT on top of IK_OUT_G, +12.04 dB. A voice at the
                                        * oracle's level played 12-13 dB under the other engines through R246 (native, the phones
                                        * jack: InfeKt's voices sit ~25 dB under its full scale, the OP-1's voices near theirs);
                                        * test/oracle.py builds with -DIK_LIFT=0. Above -6 dBFS the voice soft-clips (ik_sc1: amp_c and the amp kernels) */
#endif
#define C4_INC 12740061u               /* 2^32 x 261.63 / 88200: key 60 in R246's increments */
#define C4V (2u * C4_INC)              /* the same at the voice's 44.1 kHz */
static inline int32_t clampi(int32_t x, int32_t lo, int32_t hi) { return x < lo ? lo : x > hi ? hi : x; }
/* a x b >> sh from 16-bit halves without a 64-bit multiply (libgcc's __muldi3 on the Blackfin): b within int16,
 * sh <= 16 (the FM loop's) */
static inline int32_t m16(int32_t a, int32_t b, int sh) { return (a >> 16) * b * (1 << (16 - sh)) + (((int32_t)(a & 0xFFFF) * b) >> sh); }

/* ---- the sounds: per synth slot, the single as the voices read it (decoded from the engine data on a note-on that
 * finds it changed; no data: INIT) */
/* the matrix's live entries (the nine slots and the LFO 1 / 2 assigns whose source the OP-1 has and whose destination
 * INFEKT reads), in slot order: built once a single is decoded, so the block doesn't scan the 33 bytes */
typedef struct { uint8_t n, src[11], dst[11]; int8_t amt[11]; uint16_t use; uint8_t v6n; } ik_mat_t;   /* v6n: the six-voice gain from this many voices on */
/* ik_mat_t.use (E6, ik_mat_build): which parts of the control block can skip work (IK_MEMO only). Bits 0..2: LFO 1..3
 * read anywhere (an amount off its neutral value or a live matrix destination, or a matrix source); 3..5: LFO 1..3 read
 * by part A; 6: the filter envelope read by part A (osc 2's pitch or FM by it); 7: a matrix source that moves within a
 * note (anything but velocity), or LFO 3's fade-in reaching part A; 8..9: LFO 1 / 2 read by part B; IK_U_HALF: part A may
 * run at half rate (step 5: the LFOs A reads are smooth, sine / triangle / S&G, none on FM, no moving matrix source) */
#define IK_U_DYN 0x80
#define IK_U_HALF 0x400
typedef struct { union { uint8_t raw[OP1_ENGINE_DATA_MAX]; uint32_t rw[OP1_ENGINE_DATA_MAX / 4]; }; int16_t n; uint8_t valid; uint16_t gen; uint8_t p[256]; ik_mat_t mat; } ik_sound_t;
static ik_sound_t ik_snd[8];
static uint32_t ik_owner;
static IK_COLD void ik_mat_build(const uint8_t *p, ik_mat_t *mt);

IK_COLD void ik_decode(const uint8_t *data, int n, uint8_t *p)
{
    for (int i = 0; i < 256; i++) p[i] = IK_INIT[i];
    /* none, or a layout this build doesn't know; version 1 (139 bytes) is version 2's prefix: its tail reads as INIT */
    if (n < 1 + IK_LAYOUT_N || data[0] < 1 || data[0] > IK_LAYOUT_VERSION) return;
    for (int k = 0; k < IK_LAYOUT_N; k++) p[IK_LAYOUT[k]] = data[1 + k] > 127 ? 127 : data[1 + k];
    for (int k = 0; k < IK_NAME_LEN && 1 + IK_LAYOUT_N + k < n; k++) p[IK_NAME_AT + k] = data[1 + IK_LAYOUT_N + k];
    if (data[0] >= 2)
        for (int j = 0; j < IK_TAIL_N && IK_DATA_SIZE_V1 + j < n; j++)
            p[IK_TAIL[j]] = data[IK_DATA_SIZE_V1 + j] > 127 ? 127 : data[IK_DATA_SIZE_V1 + j];
}
IK_COLD int ik_encode(const uint8_t *p, uint8_t *data)
{
    data[0] = IK_LAYOUT_VERSION;
    for (int k = 0; k < IK_LAYOUT_N; k++) data[1 + k] = p[IK_LAYOUT[k]];
    for (int k = 0; k < IK_NAME_LEN; k++) data[1 + IK_LAYOUT_N + k] = p[IK_NAME_AT + k];
    for (int j = 0; j < IK_TAIL_N; j++) data[IK_DATA_SIZE_V1 + j] = p[IK_TAIL[j]];
    return IK_DATA_SIZE;
}
static IK_COLD void ik_sync(int slot)
{
    ik_sound_t *s = &ik_snd[slot & 7];
    uint32_t bw[(OP1_ENGINE_DATA_MAX + 3) / 4];
    uint8_t *b = (uint8_t *)bw;
    if (!ik_owner) ik_owner = op1_engine_rec_owner("infekt");
    const int n = op1_engine_data(slot & 7, ik_owner, b, OP1_ENGINE_DATA_MAX);
    int same = s->valid && n == s->n;
    {                                                    /* (E6: a word at a time; raw is word-aligned) */
        for (int i = 0; same && i < (n >> 2); i++) same = bw[i] == s->rw[i];
        for (int i = n & ~3; same && i < n; i++) same = b[i] == s->raw[i];
    }
    if (same) return;
    for (int i = 0; i < n; i++) s->raw[i] = b[i];
    s->n = (int16_t)n;
    ik_decode(b, n, s->p);
#ifdef IK_HEAVY                        /* (cost measurements only: no data reads as a heavy single, every part on) */
    if (!n) {
        static const uint8_t H[][2] = {{17, 100}, {18, 40}, {22, 90}, {26, 60}, {27, 40}, {33, 64}, {34, 100}, {36, 110},
            {37, 60}, {38, 50}, {39, 30}, {40, 70}, {42, 90}, {41, 80}, {43, 60}, {44, 80}, {45, 60}, {49, 1}, {52, 1},
            {53, 2}, {74, 70}, {77, 80}, {88, 90}, {PB + 41, 2}, {PB + 42, 90}, {PB + 64, 20}, {PB + 65, 24}, {PB + 66, 90}};
        for (unsigned i = 0; i < sizeof H / sizeof H[0]; i++) s->p[H[i][0]] = H[i][1];
#if IK_HEAVY == 2                      /* (E5 part costs: 2 the waves on osc 1-3, morphed with the saws; 3 saturation 7;
                                        * 4 filter 1's mode 7) */
        s->p[O1_WAVE] = 40; s->p[O2_WAVE] = 33; s->p[O1_SHAPE] = 32; s->p[O2_SHAPE] = 32; s->p[B_O3_MODE] = 20;
#elif IK_HEAVY == 3
        s->p[SAT_TYPE] = 7;
#elif IK_HEAVY == 4                    /* 4: filter 1 in analog mode 7 (the ladder, the noise past its input stage) */
        s->p[F1_MODE] = 7;
#elif IK_HEAVY == 5                    /* 5 (E6): INIT with a vibrato (LFO 1 sine on both oscillators), part A moving */
        for (int i = 0; i < 256; i++) s->p[i] = IK_INIT[i];
        s->p[L1_RATE] = 100; s->p[L1_SHAPE] = 0; s->p[L1_O1] = 90; s->p[L1_O2] = 90;
#endif
    }
#endif
    ik_mat_build(s->p, &s->mat);
    s->valid = 1;
    s->gen++;                          /* (part A's memo: a changed single) */
}

#define IK_HE 7                          /* (E7 step 2) the 22.05 kHz path's interpolator delay (44.1 kHz samples), which
                                          * the 44.1 kHz path takes too, so a switch between them doesn't jump in time */
#define IK_HH (7 + IK_HE)                /* the 44.1 kHz history the interpolators read */
#define IK_XB 80                         /* (ik_hot_t.hb: the 22.05 kHz samples in a row from here; infekt_dsp.S XB) */
/* ---- the voices (32-byte voice objects: the state here, by op1_voice_index) */
typedef struct {
    uint32_t p1, p2, p3, ps;           /* phases: osc 1, 2, 3, sub (44.1 kHz steps) */
    int32_t f1[4], f2[2];              /* filter 1 (two stages for serial 6) and 2 states, Q20 */
    int32_t ae, fe;                    /* envelope levels, Q30 */
    int32_t again;                     /* the amp gain the last block ended on, Q25 */
    uint32_t lph[3];                   /* LFO phases */
    int32_t lsh0[3], lsh1[3];          /* S&H / S&G: from, to (Q15) */
    int32_t lfo[3];                    /* the LFOs' output this block, Q15 */
    uint32_t ltri[3][3];               /* the triangles' slopes (ik_lfo_shape) */
    uint32_t rng;
    int32_t nx, ny, nl;                /* noise colour: last input, output; high pass's low pass */
    int32_t velq, vm1q;                /* vel / 127 (Q16), (vel - 1) / 126 (Q15) */
    uint32_t linc;                     /* the R246 increment lkey was taken from */
    int32_t lkey;                      /* log2(linc / C4), Q16 octaves */
    union { int16_t hist[IK_HH]; uint32_t histw[IK_HH / 2]; };   /* the last 14 44.1 kHz samples (the interpolators'
                                                                  * taps and E7's delay), copied as words */
    int32_t emh[4];                    /* the oscillators' top lift: the mix's last two samples (both sides) */
    int16_t vel;                       /* 1..127 */
    uint8_t ast, fst;                  /* stage: 0 idle, 1 attack, 2 decay, 3 sustain, 4 release */
    uint8_t slot, started, gate, ldone;
    int32_t ton;                       /* blocks since the note-on */
    int32_t lad[4], lada;              /* filter 1's analog loop: the stages (Q20), the coefficient the last call ended on (Q30) */
    int32_t sst[2], scnt;              /* saturation 7-14's state (one-poles Q24, the held sample), 9 / 10's count (Q16, -1: take one) */
    int16_t du;                        /* the note's tuning step (InfeKt's TUNE_STEP: the stretch and osc 2's detune), Q15 */
    uint8_t hr;                        /* (E7) the last block's rate: 1 at 22.05 kHz */
    int8_t csg;                        /* the start transient's sign (0 until its first sample) */
    int16_t pmax, aemx;                /* (E7) the loudest block peak since the note-on and the envelope then (Q14) */
    int32_t clk;                       /* the start transient's position in IK_CLK, Q16 (done from (IK_CLK_N - 1) << 16) */
} ik_voice_t;
#ifndef IK_HC_LO
#define IK_HC_LO 22624                   /* (E7 step 2) the cutoff (Q8 steps) whose g (IK_CUTG) is 3 kHz's: the 22.05 kHz
                                          * rate at or under it ... */
#define IK_HC_HI 23472                   /* ... 44.1 kHz again over 3.6 kHz's (5 kHz lost up to 14 dB of the 8-16 kHz band) */
#endif
#define IK_HP_LO 97391000u               /* the oscillators' increment (44.1 kHz) at 1 kHz: 22.05 kHz under it ... */
#define IK_HP_HI 116870000u              /* ... 44.1 kHz again over 1.2 kHz */
#ifndef IK_NO_HALF
#define IK_NO_HALF 0                     /* (-DIK_NO_HALF=1: always 44.1 kHz, the A/B and oracle reference) */
#endif
#ifndef IK_FIN_PK
#define IK_FIN_PK 10                     /* (E7) -70 dBFS: a release whose output can't reach it ends (render) */
#endif
static ik_voice_t *ik_voice_claim(int vi);              /* the voices are in the L1 lease (ik_hot_t, below) */
static volatile uint8_t ik_ast[OP1_VOICES];              /* each voice's amp stage, for finished() (outside the lease) */
static volatile uint8_t ik_rel[OP1_VOICES];
volatile ik_ui_t ik_ui;

static int16_t ik_mxr[OP1_VOICES];                     /* the matrix's random source per voice (Q15, outside the lease) */
static uint32_t ik_blkn;                                 /* the blocks rendered since the load (ik_blk_start) */
static uint32_t ik_lat = 0xFFFFFFFFu;                    /* the fresh voices' block (<< 8) and count in it (FRESH_LAT) */
static uint8_t ik_seen;                  /* the voices rendered since the last block start or struck since (a voice R246
                                          * stops rendering without finished(): a sound or engine switch, isn't counted) */
static uint8_t ik_nstep = 15;                            /* the tuning steps: one a note-on (InfeKt's n0; 1.26.0's TUNE_N0:
                                                          * the first note after the load takes step 15, u = 0.244) */
static uint32_t ik_rand(uint32_t *r) { uint32_t x = *r; x ^= x << 13; x ^= x >> 17; x ^= x << 5; return *r = x ? x : 0x9E3779B9u; }

#define IK_SUB_C 0xC0000000u              /* the sub against osc 1's phase / 2 (InfeKt SUB_C): a note's sub starts there */
#define IK_IPH_SUB 0x40000000u            /* the sub at an osc init phase (1.26.0 IPH_SUB; 1.19.5: 0) */
static IK_COLD void note_on(void *self, const int16_t *q)
{
    (void)q;
    const int vi = op1_voice_index(self);
    ik_voice_t *v = ik_voice_claim(vi);
    const int slot = op1_current_slot();
    ik_sync(slot);
    v->slot = (uint8_t)(slot & 7);
    if (!v->rng) v->rng = 0x12345u + (uint32_t)vi * 0x9E3779B9u;
    const uint8_t *p = ik_snd[v->slot].p;
    v->ast = v->fst = 1;
    v->gate = 1;
    v->ton = 0;
    v->clk = 0; v->csg = 0;            /* the start transient (the punch) from its start */
    v->ldone = 0;
    v->pmax = 0; v->aemx = 0;
    if (v->ae <= 0) {
        v->again = 0; for (int i = 0; i < 4; i++) v->f1[i] = 0;
        v->f2[0] = v->f2[1] = 0; v->started = 0; for (int i = 0; i < IK_HH; i++) v->hist[i] = 0;
        v->hr = 0;                     /* (a zero history needs no switch-over block) */
        for (int i = 0; i < 4; i++) v->emh[i] = 0;
        v->sst[0] = v->sst[1] = 0; v->scnt = -1;
        for (int i = 0; i < 4; i++) v->lad[i] = 0;
        v->lada = 0;
    }
    if (p[B_INIT_PH]) {                /* the osc init phase: the oscillators start at a fixed phase */
        v->p1 = v->p3 = 0; v->p2 = (uint32_t)p[B_INIT_PH] << 25; v->ps = IK_IPH_SUB;   /* (until 2026-12-17 0xC0000000: a quarter of the
                                        * sub's cycle off 1.19.5's 0, read against its renders) */
    } else if (!v->started) {          /* a fresh voice (InfeKt 1.26.0's ptab_take with FRESH_LAT): the fresh voices started
                                        * in one block on a lattice, voice k at P + k S, osc 2 and 3 each a fixed offset
                                        * from osc 1, P, S and the offsets a hash of the block (InfeKt's own; its block
                                        * counts from the load, the note-on's taking effect 2 blocks on: ik_blkn + 2; it
                                        * runs through silence there, here only while a voice renders). Until 1.26.0 /
                                        * 2026-12-17: the first since the load at CLN_PH_FIRST1, each later one 0.38 on */
        const uint32_t bl = ik_blkn + 2;
        uint32_t h[4];
        if (ik_lat >> 8 != (bl & 0xFFFFFFu)) ik_lat = bl << 8;
        const uint32_t k = ik_lat++ & 0xFFu;
        for (int i = 0; i < 4; i++) {
            uint32_t x = (bl + 0x632BE5ABu * (uint32_t)(i + 1)) * 0x9E3779B1u;
            x ^= x >> 15; x *= 0x2C1B3C6Du; x ^= x >> 12; x *= 0x297A2D39u; x ^= x >> 15;
            h[i] = x;
        }
        v->p1 = h[0] + k * h[1];
        v->p2 = v->p1 + h[2];
        v->p3 = v->p1 + h[3];
        v->ps = (v->p1 >> 1) + IK_SUB_C;   /* (until 2026-12-17 without SUB_C: read against 1.26.0's renders) */
    }
    if (!v->started) { v->lph[0] = v->lph[1] = 0x87005000u; v->lph[2] = 0xDC28F5C0u; }   /* LFO1_PH0 / LFO3_PH0 */
    for (int i = 0; i < 2; i++)        /* envelope mode: the cycle restarts at 0 on every note, a fresh voice's too (1.26.0
                                        * lfo_trigger after the start phases: rise, fall, then hold low. Until 2026-12-17 a
                                        * fresh voice kept LFO1_PH0 and ran only the cycle's second half) */
        if (p[i ? L2_ENV : L1_ENV]) v->lph[i] = 0;
    for (int i = 0; i < 2; i++) {      /* key trigger (without envelope mode): the byte is the start phase, (B - 2) / 128 of
                                        * a cycle (1.26.0; B 1 = 127 / 128; until then 0), a fresh voice's too */
        const int tr = p[i ? L2_TRIG : L1_TRIG];
        if (tr && !p[i ? L2_ENV : L1_ENV]) v->lph[i] = (uint32_t)((tr + 126) & 127) << 25;
    }
    v->du = IK_TSTEP[ik_nstep++ & 15];
    {   /* the matrix's sources 27 and up (1.26.0, MX_RND): a value per voice drawn at its note-on, held, -0.5 .. 0.5
         * (InfeKt's hash of the voice's start stamp; here a note-on count. Until 1.26.0 InfeKt read 0.5, INFEKT 0) */
        static uint32_t age;
        uint32_t h = ++age * 0x9E3779B1u + 0x7F4A7C15u;
        h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
        ik_mxr[vi] = (int16_t)((int32_t)(h >> 17) - 16384);
    }
    v->vel = (int16_t)(OP1_VOICE_VEL[vi] >> 8);
    if (v->vel < 1 || v->vel > 127) v->vel = 127;
    v->velq = (v->vel * 33026) >> 6;   /* vel x 65536 / 127 */
    v->vm1q = (v->vel - 1) * 260;      /* (vel - 1) x 32768 / 126 */
    ik_rel[vi] = 0;
    ik_ast[vi] = v->ast;
    ik_seen |= (uint8_t)(1 << vi);
}
static void note_off(void *self) { ik_rel[op1_voice_index(self)] = 1; }
static int finished(void *self) { return ik_ast[op1_voice_index(self)] == 0; }

/* ---- 32-bit helpers for the control block (no 64-bit arithmetic anywhere: libgcc's __muldi3 / __divdi3 are slow) */
/* (a x b) >> sh for a, b in 0 .. 2^31 - 1, sh 16..31, from 16-bit halves (the result must fit 31 bits) */
static inline int32_t bmul(uint32_t a, uint32_t b, int sh)
{
    const uint32_t ah = a >> 16, al = a & 0xFFFF, bh = b >> 16, bl = b & 0xFFFF;
    return (int32_t)(((ah * bh) << (32 - sh)) + ((ah * bl) >> (sh - 16)) + ((al * bh) >> (sh - 16)) + ((al * bl) >> sh));
}
static inline int32_t sbmul(int32_t a, uint32_t b, int sh) { return a < 0 ? -bmul((uint32_t)-a, b, sh) : bmul((uint32_t)a, b, sh); }
/* log2(u) in Q16 octaves (u > 0) */
static int32_t ik_log2(uint32_t u)
{
    int e = 31;
    while (!(u & 0x80000000u)) { u <<= 1; e--; }
    const uint32_t m = u >> 1;                          /* Q30, 1 .. 2 */
    int lo = 0, hi = 256;
    while (hi - lo > 1) { const int mid = (lo + hi) >> 1; if (IK_EXP2[mid] <= m) lo = mid; else hi = mid; }
    const uint32_t a = IK_EXP2[lo], b = IK_EXP2[lo + 1];
    return (e << 16) + (lo << 8) + (int32_t)(((m - a) << 8) / (b - a));   /* (b - a < 2^23) */
}
#define IK_LOG2_C4 1546837                /* ik_log2(C4_INC) */
/* 2^(x / 65536) x base for x in Q16 octaves, base a phase increment; at most 0.49 a sample */
#define INC_MAX 0x7D70A3D7u
static uint32_t ik_exp2_inc(uint32_t base, int32_t x)
{
    const int32_t oct = x >> 16;
    const uint32_t fr = (uint32_t)x & 0xFFFF, i = fr >> 8, f = fr & 255;
    const uint32_t m = IK_EXP2[i] + (((IK_EXP2[i + 1] - IK_EXP2[i]) * f) >> 8);   /* Q30 */
    uint32_t r = (uint32_t)bmul(base > 0x7FFFFFFFu ? 0x7FFFFFFFu : base, m, 30);
    if (oct >= 0) { if (oct > 30 || r > (INC_MAX >> oct)) return INC_MAX; r <<= oct; }
    else r = -oct > 31 ? 0 : r >> -oct;
    return r > INC_MAX ? INC_MAX : r;
}
/* the just scale (ji_semi): semitones Q8 (-48..48) -> cents Q4 */
static int32_t ik_ji(int32_t s8)
{
    const int neg = s8 < 0;
    int32_t a = neg ? -s8 : s8, c = 0;
    while (a >= Q8(12)) { a -= Q8(12); c += 1200 * 16; }
    const int32_t i = a >> 8, f = a & 255;
    c += IK_JI[i] + (((IK_JI[i + 1] - IK_JI[i]) * f) >> 8);
    return neg ? -c : c;
}
/* cents Q4 -> Q16 octaves (x 65536 / 19200) */
static inline int32_t c2oct(int32_t c) { return (c * 3495) >> 10; }
/* a 128-entry table at a Q8 value 0..127 (interpolated) */
static int32_t tab8(const int16_t *t, int32_t v8)
{
    v8 = clampi(v8, 0, Q8(127));
    const int32_t i = v8 >> 8, f = v8 & 255;
    return i >= 127 ? t[127] : t[i] + (((t[i + 1] - t[i]) * f) >> 8);
}
static int32_t tab8w(const int32_t *t, int32_t v8)      /* (steps < 2^23) */
{
    v8 = clampi(v8, 0, Q8(127));
    const int32_t i = v8 >> 8, f = v8 & 255;
    return i >= 127 ? t[127] : t[i] + (((t[i + 1] - t[i]) * f) >> 8);
}
/* the cutoff: steps Q8 (-64..191) -> g at 44.1 kHz, Q26 */
static int32_t ik_cut_g(int32_t c8)
{
    c8 = clampi(c8 + Q8(64), 0, Q8(255) - 1);
    const int32_t i = c8 >> 8, f = c8 & 255;
    const int32_t d = IK_CUTG[i + 1] - IK_CUTG[i];      /* (the top's steps reach 2^27: x f there would overflow) */
    return IK_CUTG[i] + (d < (1 << 23) ? ((d >> 4) * f >> 4) : (d >> 8) * f);
}
/* filter 1's damping at cutoff and resonance (Q8 each) -> k, Q13 */
static int32_t ik_filt_k(int32_t c8, int32_t r8)
{
    c8 = clampi(c8, 0, Q8(127)); r8 = clampi(r8, 0, Q8(127));
    const int32_t ci = c8 >> 8 >= 127 ? 126 : c8 >> 8, cf = c8 - Q8(ci);
    int32_t rj = r8 >> 10; if (rj > 31) rj = 31;
    const int32_t rd = r8 - Q8(rj * 4), rf = rj == 31 ? (rd * 21845) >> 8 : rd << 6;   /* Q16 (the last column 3 apart) */
    const int16_t *a = IK_FILTK + ci * 33, *b = a + 33;
    const int32_t k0 = a[rj] + (((b[rj] - a[rj]) * cf) >> 8), k1 = a[rj + 1] + (((b[rj + 1] - a[rj + 1]) * cf) >> 8);
    return k0 + (((k1 - k0) * (rf >> 2)) >> 14);
}
/* 1 / d for d (Q16) >= 1: Q15 (a normalised table, linear between 65 points) */
static int32_t ik_rcp(uint32_t d16)
{
    int e = 0;
    while (d16 >= (2u << 16)) { d16 >>= 1; e++; }
    const uint32_t x = d16 - 65536, i = x >> 10, f = x & 1023;
    return (IK_RCP[i] + (((IK_RCP[i + 1] - IK_RCP[i]) * (int32_t)f) >> 10)) >> e;
}

/* an LFO's value (Q15) at phase ph, shape, symmetry (Q15, 16384 = symmetric) */
/* the triangle's slopes: 65534 x 2^15 / pk and / (32768 - pk), divided only when pk changes (lt: pk, up, down) */
/* (E7 step 2) g = tan(pi f / 22050) from g44 = tan(pi f / 44100), Q26: 2 g44 / (1 - g44^2) (g44 held at 0.6, 8.6 kHz) */
static int32_t ik_g22(int32_t g26)
{
    const uint32_t g = (uint32_t)(g26 > 40265318 ? 40265318 : g26), g16 = g >> 10, g2 = (g16 * g16) >> 16;
    return bmul(g, (uint32_t)ik_rcp(131072u - 2u * g2) << 3, 16);   /* 4 g / (2 - 2 g^2) */
}
static IK_COLD int32_t ik_lfo_shx(uint32_t ph, int shape, int32_t sym, int32_t sh0, int32_t sh1, uint32_t *lt)
{
    const int32_t t = (int32_t)(ph >> 17);              /* 0..32767 */
    switch (shape) {
    case 1: {                                            /* triangle, the peak at sym */
        const int32_t pk = clampi(sym, 4, 32763);
        if (lt[0] != (uint32_t)pk) { lt[0] = (uint32_t)pk; lt[1] = (65534u << 15) / (uint32_t)pk; lt[2] = (65534u << 15) / (uint32_t)(32768 - pk); }
#define TM(u, r) ((int32_t)((u) * ((r) >> 15) + (((u) * ((r) & 0x7FFF)) >> 15)))   /* u r >> 15, u < 2^15 */
        return t < pk ? -32767 + TM((uint32_t)t, lt[1]) : 32767 - TM((uint32_t)(t - pk), lt[2]);
#undef TM
    }
    case 2: return 32767 - 2 * t;                        /* saw, falling */
    case 3: return t < 16384 ? 32767 : -32767;
    case 4: return sh1;
    case 5: return sh0 + (((sh1 - sh0) * t) >> 15);
    default:
        if (shape >= 6) {                                /* the waves 6..67 (InfeKt's sy_hyb_lfow: 64 points a cycle) */
            const int16_t *w = IK_LFOW + (shape > 67 ? 61 : shape - 6) * 64;
            const int32_t i = (int32_t)(ph >> 26), f = (int32_t)(ph >> 11) & 0x7FFF, a = w[i];
            return a + (((w[(i + 1) & 63] - a) * f) >> 15);
        }
        return -OP1_SINE_TABLE[((ph >> 19) + 2048) & 8191];   /* sine (-cos), the symmetry's bend left out */
    }
}
static inline int32_t ik_lfo_shape(uint32_t ph, int shape, int32_t sym, int32_t sh0, int32_t sh1, uint32_t *lt)
{
    if (!shape) return -OP1_SINE_TABLE[((ph >> 19) + 2048) & 8191];   /* the sine inline, the other shapes out of line */
    return ik_lfo_shx(ph, shape, sym, sh0, sh1, lt);
}

/* the beat clock (op1_beat_clock, read once a call where a clocked LFO renders) for the clocked LFOs: the beats
 * counted where `next` jumps up, modulo 48 (every clock value's cycle divides 48 beats), and the position in the beat,
 * Q16; moving: the clock runs (in_a_room's test: a beat of at least 256 samples, a step, next within the beat). Not
 * moving (no clock, or a stopped tape it follows) the LFOs run free at the beat's rate (inc: a quarter's LFO phase a
 * block, 2^52 / len; 120 BPM without a clock) */
static struct { int32_t next, len, moving; uint32_t beats, pos, inc; } ik_bt;
#define IK_CLK_INC120 12466080u          /* 2 Hz (120 BPM, a quarter) in LFO phase a block */
/* a clocked LFO's phase this block (o: the last block's); the rare paths out of line (E5: the render's code size) */
static IK_COLD uint32_t ik_clk_phase(uint32_t o, int ck)
{
    return ik_bt.moving ? (uint32_t)bmul(ik_bt.beats * 65536u + ik_bt.pos, (uint32_t)IK_CLK_IQ[ck], 16) << 16
                        : o + ((uint32_t)bmul(ik_bt.inc, (uint32_t)IK_CLK_IQ[ck], 16));
}
static IK_COLD void ik_beat(void)
{
    op1_beat_t c;
    op1_beat_clock(&c);
    ik_bt.moving = c.len >= (256 << 14) && c.step > 0 && c.next >= 0 && c.next <= c.len;
    if (c.len < (256 << 14)) { ik_bt.len = 0; ik_bt.inc = IK_CLK_INC120; return; }
    if (c.len != ik_bt.len) ik_bt.inc = (0xFFFFFFFFu / ((uint32_t)c.len >> 9)) << 11;   /* (a division on a tempo change) */
    if (!ik_bt.moving || (c.next == ik_bt.next && c.len == ik_bt.len)) { ik_bt.len = c.len; return; }
    if (c.next > ik_bt.next) ik_bt.beats = ik_bt.beats >= 47 ? 0 : ik_bt.beats + 1;
    ik_bt.next = c.next; ik_bt.len = c.len;
    const uint32_t l16 = (uint32_t)c.len >> 16, q = (uint32_t)c.next / (l16 ? l16 : 1);   /* (a call's one division) */
    ik_bt.pos = q >= 65536 ? 0 : 65535 - q;
}

/* The detune's wander (InfeKt-FM1 synth.c DET_WANDER, dw_tick; 2026-11-24): with osc 2's detune at 1..92 (E(O2_DET)
 * under 92.5) the detune moves around its amount by up to +-0.206 of it, osc 3's (modes 2..67) with it, mirrored: a
 * triangle whose rate (0.318 Hz x 2^(+-0.8), uniform) takes a new target every 2 s +-50 % and follows it with a 0.5 s
 * lag. Two generators, not one a voice: voice 0 has its own, voices 1..5 share the other (InfeKt: the part's first
 * voice slot and the rest). Free running from the load, stepped once a block (as InfeKt, at the block's start here:
 * the first block after the load reads 0, as InfeKt's first), with InfeKt's generator and seed and its draws in its
 * order. Integers: the phase Q32, the rates in phase a block (R246's 1.45 ms block, InfeKt's 128 frames at 88.2 kHz),
 * the timer in 1/256 blocks. The wander, ik_dw_w, in Q15 of the amount. Outside the lease (the lease is full). A voice
 * takes it only while osc 2 or 3 is heard (part B's last gains): part A runs again when it moves a detune by a step */
#define IK_DW_R0 1982113                 /* 0.318 Hz in Q32 phase a block */
#define IK_DW_N 352800                   /* 2 s in 1/256 blocks (and +- half of it) */
#define IK_DW_LAG 6233059                /* a block / 0.5 s, Q31 */
#define IK_DW_K 6750                     /* 0.206 Q15 */
#define IK_DW_OFF Q8(92) + 128           /* E(O2_DET) from 92.5 on: still */
static struct { uint32_t ph; int32_t r, t, n; } ik_dwg[2];
static uint32_t ik_dw_seed = 0x6C8E9CF5u;
static int32_t ik_dw_w[2];               /* this block's, Q15 */
static uint8_t ik_dw_go;                 /* a block has run since the load */
static int8_t ik_lvi = 127;              /* the voice rendered last (R246's voice loop goes 0..5: a lower one starts a block) */
static uint8_t ik_non;                   /* the voices on (releases included) at this block's start (the six-voice gain) */
typedef struct { int32_t t2, df15, t3, d2, d3; uint8_t on, v6; } ik_dwv_t;   /* per voice: part A's detune inputs and
                                         * results (the memo's wander test), the six-voice state part B last used */
static ik_dwv_t ik_dwv[OP1_VOICES];
static int32_t ik_dw_rnd(void) { ik_dw_seed = ik_dw_seed * 1664525u + 1013904223u; return (int32_t)ik_dw_seed; }
/* the part's LFOs (InfeKt synth.c glfo, an LFO's mode 1: A 70 / 82, B 9): one free-running LFO a sound that every voice
 * reads (its phase and its S&H values), without key trigger and not clocked (those stay the voice's); InfeKt steps it
 * every block at the part's rate (no note's step factor), here every block a voice renders, at the rate the last voice
 * reading it set (inc). From the load at LFO1_PH0 / LFO3_PH0, as InfeKt's. Envelope mode on it: InfeKt advances the
 * part's LFO as a free one, so the cycle repeats, unipolar (no end). Outside the lease */
static struct { uint32_t ph[3], inc[3], rng; int32_t sh0[3], sh1[3]; } ik_gl = {
    {0x87005000u, 0x87005000u, 0xDC28F5C0u}, {0, 0, 0}, 0x2F6B1D35u, {0, 0, 0}, {0, 0, 0}};
static IK_COLD void ik_gl_step(void)
{
    for (int i = 0; i < 3; i++) {
        const uint32_t o = ik_gl.ph[i];
        ik_gl.ph[i] = o + ik_gl.inc[i];
        if (ik_gl.ph[i] < o) { ik_gl.sh0[i] = ik_gl.sh1[i]; ik_gl.sh1[i] = ((int32_t)(ik_rand(&ik_gl.rng) >> 17) - 16384) * 2; }
    }
}
static __attribute__((noinline)) void ik_blk_start(void)
{
    if (IK_RARE(ik_gl.inc[0] | ik_gl.inc[1] | ik_gl.inc[2])) ik_gl_step();   /* (once a mode-1 LFO ran) */
    int n = 0;
    for (int i = 0; i < OP1_VOICES; i++) n += ik_ast[i] != 0 && (ik_seen >> i & 1);
    ik_non = (uint8_t)n;
    ik_seen = 0;
    ik_blkn++;
    if (!ik_dw_go) { ik_dw_go = 1; return; }
    for (int i = 0; i < 2; i++) {
        if ((ik_dwg[i].n -= 256) <= 0) {                 /* a new target rate (the first: the phase anywhere) */
            const int32_t r = (int32_t)ik_exp2_inc(IK_DW_R0, sbmul(ik_dw_rnd() >> 1, 52429, 30));   /* x 2^(0.8 u) */
            if (ik_dwg[i].r <= 0) { ik_dwg[i].r = r; ik_dwg[i].ph = 0x80000000u + (uint32_t)ik_dw_rnd(); }
            ik_dwg[i].t = r;
            ik_dwg[i].n = IK_DW_N + sbmul(ik_dw_rnd() >> 1, IK_DW_N / 2, 30);
        }
        ik_dwg[i].r += sbmul(ik_dwg[i].t - ik_dwg[i].r, IK_DW_LAG, 31);
        ik_dwg[i].ph += (uint32_t)ik_dwg[i].r;
        const uint32_t ph = ik_dwg[i].ph, d = ph >= 0x80000000u ? ph - 0x80000000u : 0x80000000u - ph;
        ik_dw_w[i] = ((32768 - (int32_t)(d >> 15)) * IK_DW_K) >> 15;
    }
}

/* envelope step (env_step): lvl Q30; a attack inc, d / r factors, sus Q30, slope mul / add */
static void ik_env(int32_t *lvl, uint8_t *st, int32_t ainc, int32_t dmul, int32_t sus, int32_t smul, int32_t sadd, int32_t rmul)
{
    int32_t l = *lvl;
    switch (*st) {
    case 1:
        if (ainc >= (1 << 30) || l >= (1 << 30) - ainc) { l = 1 << 30; *st = 2; } else l += ainc;
        break;
    case 2:
        l = bmul((uint32_t)l, (uint32_t)dmul, 30);
        if (l <= sus) { l = sus; *st = 3; }
        break;
    case 3:
        if (l > sus + (1 << 20)) l = sus;                /* a sustain moved down: at once (up: the slope's own) */
        if (smul < (1 << 30)) l = bmul((uint32_t)l, (uint32_t)smul, 30);
        else if (sadd && l < 1065151889) { l += sadd; if (l > 1065151889) l = 1065151889; }   /* stops at -0.07 dB */
        else if (l < sus) { l += IK_SUS_UP; if (l > sus) l = sus; }
        break;
    case 4:
        l = bmul((uint32_t)l, (uint32_t)rmul, 30);
        if (l < IK_ENV_END) { l = 0; *st = 0; }
        break;
    default: l = 0; break;
    }
    *lvl = l;
}

/* ---- the sample passes: 64 samples at 44.1 kHz (NS) a call, each part a loop of its own over small buffers, the
 * branches outside the loops. M(a, b, s) = a x b >> s for a signal |a| < 2^27 (Q20: +-128) and a 16-bit b, s >= 12:
 * two 16 x 16 products (the Blackfin's one-cycle multiply) instead of a 32 x 32 one */
#define NS 64
/* (E7 step 2) the sample count of this call's passes: NS at 44.1 kHz, NS / 2 when the voice renders at 22.05 kHz (the
 * kernels read it too: infekt_dsp.S) */
int32_t ik_ns = NS;
static inline int32_t M(int32_t a, int32_t b, int s)
{
    return (((int32_t)(int16_t)(a >> 12) * (int16_t)b) >> (s - 12)) + (((int32_t)(int16_t)(a & 0xFFF) * (int16_t)b) >> s);
}

/* exact 32 x 16 products as the Blackfin's MAC1 forms them (infekt_dsp.S): a's unsigned low half (IS,M), >>> 16 in
 * the accumulator, then the signed high half (IS) added: floor(a c / 2^16) for any int32 a and int16 c, bit for bit */
static inline int32_t K1(int32_t a, int32_t c) { return (a >> 16) * c + (((int32_t)(a & 0xFFFF) * c) >> 16); }
/* floor((a cx + b cy + d cz) / 2^16): the low halves' products summed in the accumulator before its shift */
static inline int32_t K3(int32_t a, int32_t cx, int32_t b, int32_t cy, int32_t d, int32_t cz)
{
    const int64_t lo = (int64_t)(int32_t)((int32_t)(a & 0xFFFF) * cx) + (int64_t)(int32_t)((int32_t)(b & 0xFFFF) * cy)
                     + (int64_t)(int32_t)((int32_t)(d & 0xFFFF) * cz);
    return (a >> 16) * cx + (b >> 16) * cy + (d >> 16) * cz + (int32_t)(lo >> 16);
}
/* floor((a ca + b cb) / 2^16), the low halves' products summed before the shift (MAC1) */
static inline int32_t K2(int32_t a, int32_t ca, int32_t b, int32_t cb)
{
    const int64_t lo = (int64_t)(int32_t)((int32_t)(a & 0xFFFF) * ca) + (int64_t)(int32_t)((int32_t)(b & 0xFFFF) * cb);
    return (a >> 16) * ca + (b >> 16) * cb + (int32_t)(lo >> 16);
}
/* v << n without C's signed-shift rules (the Blackfin's shift) */
#define SL(v, n) ((int32_t)((uint32_t)(int32_t)(v) << (n)))
/* ASHIFT v BY s (s < 0: arithmetic right) */
static inline int32_t ash(int32_t v, int32_t s) { return s >= 0 ? (int32_t)((uint32_t)v << s) : v >> -s; }

#define PK(lo, hi) ((int32_t)(((uint32_t)(uint16_t)(lo)) | ((uint32_t)(hi) << 16)))
#define LO16(w) ((int32_t)(int16_t)(w))
#define HI16(w) ((int32_t)(w) >> 16)

/* one oscillator: the morph ws x wave + wsaw x (S(t) - c S(t + d)), S the falling saw with polyBLEP */
typedef struct {
    uint32_t inc, rdt, d; int32_t ws, wsaw, c, ring; int wave;
    const int16_t *wt;                 /* wave 2..63: its table at the level for inc (infekt_waves.h) */
    uint32_t base;                     /* inc as osc_set left it (osc 2's detune goes on top) */
    int32_t ksh, kpw, kwave, kv; uint32_t kinc;   /* osc_set's inputs the values are for (IK_MEMO; kv: set) */
} ik_osc_t;
/* the control block's cache: a part whose inputs are the last block's keeps its values (the voice's own ik_blk_t).
 * IK_C_LOOP (kern_check.py's reference) recomputes everything, so the check covers the cache too */
#ifdef IK_C_LOOP
#define IK_MEMO 0
#else
#define IK_MEMO 1
#endif
static inline int32_t blep_saw(uint32_t t, uint32_t inc, uint32_t rdt)   /* falling saw 1 - 2t, Q15 */
{
    int32_t s = 32767 - (int32_t)(t >> 16);
    if (t < inc) { const int32_t a = 32768 - (int32_t)((t * rdt) >> 17); s -= (a * a) >> 15; }   /* (t rdt < 2^32: rdt) */
    else { const uint32_t nt = 0u - t; if (nt < inc) { const int32_t a = 32768 - (int32_t)((nt * rdt) >> 17); s += (a * a) >> 15; } }
    return s;
}
/* an oscillator pass (osc_k, infekt_dsp.S's ik_osc_*): y = cws W(t) + cwsaw S(t) - ccw S(t + d) with the gain folded
 * into the coefficients (each x g >> 15, g Q14), out[i] = prev[i] + (y >> 11) (Q20; prev a zero word for the first
 * writer). The phase steps by a stream of {mask, iph, iwin, lim} a sample: t = ((t ^ 2^31) & mask) + iph, ^ 2^31 again
 * (sync: mask 0, iph + 2^31: t = the increment), the
 * polyBLEP window iwin (the increment, at least 4096), lim = (2 iwin) ^ 2^31 (the kernels' window test; INT32_MAX:
 * every sample exact). A held increment is one stream entry read again (step 0). */
typedef struct {
    int32_t cs_ns;                     /* -cws | -cwsaw << 16 (the kernels read the phase as t ^ 2^31) */
    int32_t ccw, d, rdt, k;            /* ccw; d; rdt; k = ccw - cwsaw (the saws' -1 offset) */
    int32_t q30;                       /* 2^30 (the triangle kernels' quarter turn) */
    uint32_t st[4];                    /* a held increment's stream entry */
    int32_t spill, zero;               /* the kernels' iwin spill; the first writer's zero prev word */
    int32_t *out; const int32_t *prev; int32_t pstep;   /* prev's step: 4, or 0 on zero */
    const uint32_t *str; int32_t sstep;                 /* the stream, its step after an entry: 4, or -12 (held) */
    const int16_t *sine;                                /* OP1_SINE_TABLE */
} ik_ok_t;
static void ok_set(ik_ok_t *k, const ik_osc_t *o, int32_t g, int32_t *out, int32_t *prev)
{
    int32_t cws = (o->ws * g) >> 15;
    const int32_t cwsaw = (o->wsaw * g) >> 15, ccw = (((o->c * o->wsaw) >> 14) * g) >> 15;
    if (o->wave == 1) { cws = (cws * 40427) >> 15; if (cws > 32767) cws = 32767; }   /* the triangle's x 1.2337 */
    k->cs_ns = PK(-cws, -cwsaw); k->ccw = ccw; k->d = (int32_t)o->d; k->rdt = (int32_t)o->rdt; k->k = ccw - cwsaw;
    if (o->wave == 1) k->k += 32768 * cws;              /* (the kernels' triangle: 2 |x| - 32768, the -32768 here) */
    k->q30 = 0x40000000;
    k->sine = o->wave >= 2 ? o->wt : OP1_SINE_TABLE;      /* (a wave's table for the sine's: the kernels' P5) */
    k->st[0] = 0xFFFFFFFFu; k->st[1] = k->st[2] = o->inc; k->st[3] = (2u * o->inc) ^ 0x80000000u;
    k->zero = 0; k->out = out; k->prev = prev ? prev : &k->zero; k->pstep = prev ? 4 : 0;
    k->str = k->st; k->sstep = -12;
}
/* the sub square's coefficients exactly (ok_set's x g >> 15 would round them): both saws 4 sg */
static inline void k_sq(ik_ok_t *k, int32_t sg) { k->cs_ns = PK(0, -4 * sg); k->ccw = 4 * sg; k->k = 0; }
static inline void ok_stream(uint32_t *e, uint32_t mask, uint32_t i)
{
    const uint32_t w = i < 4096 ? 4096 : i;
    e[0] = mask; e[1] = i + (mask ? 0 : 0x80000000u); e[2] = w;   /* (the kernels' p' = t ^ 2^31 masked) */ e[3] = w >= 0x80000000u ? 0x7FFFFFFFu : (2u * w) ^ 0x80000000u;
}
/* wave 1: a triangle in phase with the sine, +-32768 (its x 1.2337 is in cws, ok_set): -X(t ^ 2^31), X(p') =
 * 2 min(|int16((p' + 2^30) >> 16)|, 32767) - 32768 as the kernels form it */
static inline int32_t tri16(uint32_t t)
{
    const int32_t x = (int16_t)(((t ^ 0x80000000u) + 0x40000000u) >> 16), a = x < 0 ? (x < -32767 ? 32767 : -x) : x;
    return 32768 - 2 * a;
}
/* waves 2..63: W(t) Q14 from the stored table (T'[j] = -W at p' = t ^ 2^31, infekt_waves.h): -(T0 + (T1 - T0) f >> 15),
 * f = bits 23..9 of the phase, as the kernels form it */
static inline int32_t wtab(const int16_t *w, uint32_t t)
{
    const uint32_t pp = t ^ 0x80000000u;
    const int16_t *a = w + (pp >> 24);
    const int32_t f = (int32_t)((pp << 8) >> 17);
    return -(a[0] + (((a[1] - a[0]) * f) >> 15));
}
static uint32_t osc_c(const ik_ok_t *k, uint32_t t, int tri)   /* tri: 0 the sine, 1 the triangle, 2 a wave (x 2: Q14) */
{
    const int32_t cws = -LO16(k->cs_ns), cwsaw = -HI16(k->cs_ns), ccw = k->ccw;
    const uint32_t d = (uint32_t)k->d, rdt = (uint32_t)k->rdt;
    const uint32_t *e = k->str;
    const int32_t *pv = k->prev;
    for (int i = 0; i < ik_ns; i++) {
        t = (((t ^ 0x80000000u) & e[0]) + e[1]) ^ 0x80000000u;
        const uint32_t w = e[2];
        int32_t y = cws * (tri == 2 ? 2 * wtab(k->sine, t) : tri ? tri16(t) : k->sine[t >> 19]);
        if (cwsaw) y += cwsaw * blep_saw(t, w, rdt);
        if (ccw) y -= ccw * blep_saw(t + d, w, rdt);
        k->out[i] = *pv + (y >> 11);
        pv += k->pstep >> 2; e += k->sstep == 4 ? 4 : 0;
    }
    return t;
}
#if defined(__bfin__) && !defined(IK_C_LOOP)
uint32_t ik_osc_sin(const ik_ok_t *k, uint32_t t);      /* infekt_dsp.S: cwsaw = ccw = 0, no sync */
uint32_t ik_osc_pul(const ik_ok_t *k, uint32_t t);      /* cws = 0, no sync */
uint32_t ik_osc_ssw(const ik_ok_t *k, uint32_t t);      /* ccw = 0, no sync */
uint32_t ik_osc_gen(const ik_ok_t *k, uint32_t t);      /* no sync */
uint32_t ik_osc_geny(const ik_ok_t *k, uint32_t t);     /* any */
uint32_t ik_osc_tri(const ik_ok_t *k, uint32_t t);      /* the same four with the triangle (wave 1) */
uint32_t ik_osc_trs(const ik_ok_t *k, uint32_t t);
uint32_t ik_osc_trg(const ik_ok_t *k, uint32_t t);
uint32_t ik_osc_trgy(const ik_ok_t *k, uint32_t t);
uint32_t ik_osc_tab(const ik_ok_t *k, uint32_t t);      /* the same four with a wave table (waves 2..63) */
uint32_t ik_osc_tbs(const ik_ok_t *k, uint32_t t);
uint32_t ik_osc_tbg(const ik_ok_t *k, uint32_t t);
uint32_t ik_osc_tbgy(const ik_ok_t *k, uint32_t t);
#else
#define ik_osc_sin(k, t) osc_c(k, t, 0)
#define ik_osc_pul(k, t) osc_c(k, t, 0)
#define ik_osc_ssw(k, t) osc_c(k, t, 0)
#define ik_osc_gen(k, t) osc_c(k, t, 0)
#define ik_osc_geny(k, t) osc_c(k, t, 0)
#define ik_osc_tri(k, t) osc_c(k, t, 1)
#define ik_osc_trs(k, t) osc_c(k, t, 1)
#define ik_osc_trg(k, t) osc_c(k, t, 1)
#define ik_osc_trgy(k, t) osc_c(k, t, 1)
#define ik_osc_tab(k, t) osc_c(k, t, 2)
#define ik_osc_tbs(k, t) osc_c(k, t, 2)
#define ik_osc_tbg(k, t) osc_c(k, t, 2)
#define ik_osc_tbgy(k, t) osc_c(k, t, 2)
#endif
/* an oscillator pass with the kernel its coefficients need */
static uint32_t osc_run(const ik_ok_t *k, const ik_osc_t *o, uint32_t t, int sync)
{
    const int w = LO16(k->cs_ns) != 0, s = HI16(k->cs_ns) != 0, c = k->ccw != 0;
    if (o->wave >= 2 && w) {                             /* a wave table */
        if (sync) return ik_osc_tbgy(k, t);
        if (!s && !c) return ik_osc_tab(k, t);
        if (!c) return ik_osc_tbs(k, t);
        return ik_osc_tbg(k, t);
    }
    if (o->wave == 1 && w) {                             /* the triangle */
        if (sync) return ik_osc_trgy(k, t);
        if (!s && !c) return ik_osc_tri(k, t);
        if (!c) return ik_osc_trs(k, t);
        return ik_osc_trg(k, t);
    }
    if (sync) return ik_osc_geny(k, t);
    if (!s && !c) return ik_osc_sin(k, t);
    if (!w) return ik_osc_pul(k, t);                    /* (a saw alone too: shape 64 has c > 0) */
    if (!c) return ik_osc_ssw(k, t);
    return ik_osc_gen(k, t);
}

/* the oscillators' top lift: the polyBLEP at 44.1 kHz rounds the steps over twice the time it does at 88.2 kHz
 * (-2.5 dB at 8 kHz, -9 dB at 16 kHz on a saw against InfeKt at 88.2 kHz); y = x[n-1] + a (2 x[n-1] - x[n] - x[n-2]),
 * a = 0.35: +3.0 dB at 8 kHz, +5.5 at 12.8, +6.8 at 16 (one sample late) */
#if !defined(__bfin__) || defined(IK_C_LOOP)
static void lift_pass(int32_t *x, int32_t *st, int32_t g)   /* y = b + 2 K1(2b - a - c, g) (ik_lift_k), g 0.35 Q15 */
{
    int32_t a = st[0], b = st[1];
    for (int i = 0; i < ik_ns; i++) { const int32_t c = x[i]; x[i] = b + SL(K1((b - a) - (c - b), g), 1); a = b; b = c; }
    st[0] = a; st[1] = b;
}
#else
void ik_lift_k(int32_t *x, int32_t *st, int32_t g);      /* infekt_dsp.S */
#define lift_pass ik_lift_k
#endif

/* the state-variable filter (TPT): hp = (hx x - h s2 - kgh s1), v1 = g hp, bp = v1 + s1, s1 = v1 + bp, lp likewise.
 * The coefficients cx = hx, ch = -h, ck = -kgh in Q14 x 2^hs (hs 0..9, h is small at high cutoffs: its bits kept),
 * hp = K3 shifted by sa = 2 - hs; g = gm 2^-gs (gm 16384..32767), v = K1(., gm) shifted by sg = 16 - gs. Packed as
 * the kernel reads them: cxch = cx | ch << 16, ckgm = ck | gm << 16, sawb = sa | wb << 16 (wb: the band pass's
 * level, Q13), sg. */
typedef struct { int32_t cxch, ckgm, sawb, sg; int mode; } ik_svf_t;
#if !defined(__bfin__) || defined(IK_C_LOOP)
static void svf_pass(const ik_svf_t *f, int32_t *st, const int32_t *x, int32_t *y)
{
    int32_t s1 = st[0], s2 = st[1];
    const int32_t cx = LO16(f->cxch), ch = HI16(f->cxch), ck = LO16(f->ckgm), gm = HI16(f->ckgm);
    const int32_t sa = LO16(f->sawb), wb = HI16(f->sawb), sg = f->sg;
    for (int i = 0; i < ik_ns; i++) {
        const int32_t xi = x[i];
        const int32_t hp = ash(K3(s2, ch, s1, ck, xi, cx), sa);
        const int32_t v1 = ash(K1(hp, gm), sg), bp = v1 + s1;
        const int32_t v2 = ash(K1(bp, gm), sg), lp = v2 + s2;
        s1 = bp + v1; s2 = lp + v2;
        switch (f->mode) {
        case 0: y[i] = lp; break;
        case 1: y[i] = hp; break;
        case 2: y[i] = SL(K1(bp, wb), 3); break;
        default: y[i] = xi + (SL(K1(bp, wb), 3)); break;
        }
    }
    st[0] = s1; st[1] = s2;
}
#else
void ik_svf_k(const ik_svf_t *f, int32_t *st, const int32_t *x, int32_t *y);    /* infekt_dsp.S */
#define svf_pass ik_svf_k
#endif
/* the filter's per-block values from g (Q26), k (Q13), the passband gain pin (Q14), the band pass's level */
static void svf_set(ik_svf_t *f, int32_t g26, int32_t k13, int32_t pin, int32_t wb, int mode)
{
    int32_t g = g26 < 64 ? 64 : g26, gs = 26;
    while (g >= 32768) { g >>= 1; gs--; }               /* gm 16384..32767, gs >= 12 (g < 8) */
    while (g < 16384) { g <<= 1; gs++; }
    const uint32_t g16 = (uint32_t)g26 >> 10, kg16 = g16 + ((uint32_t)k13 << 3);   /* Q16 */
    const int32_t h = ik_rcp(65536u + (uint32_t)bmul(g16, kg16, 16));             /* 1 / (1 + (k + g) g), Q15 */
    int32_t hq = h << 8, hx = (h * pin) >> 6, kgh = bmul(kg16, (uint32_t)h, 16) << 8;   /* Q14 x 2^9 */
    int hs = 9;
    while (hs > 0 && (hq > 32767 || hx > 32767 || kgh > 32767)) { hq >>= 1; hx >>= 1; kgh >>= 1; hs--; }
    hq = hq > 32767 ? 32767 : hq; hx = hx > 32767 ? 32767 : hx; kgh = kgh > 32767 ? 32767 : kgh;
    f->cxch = PK(hx, -hq); f->ckgm = PK(-kgh, g); f->sawb = PK(2 - hs, wb); f->sg = 16 - gs;
    f->mode = mode;
}
/* filter 1's second stage (serial 6, mode 7: FILT_TWO): the same filter without the passband gain (cx = h) */
static inline void svf_two(ik_svf_t *f) { f->cxch = PK(-HI16(f->cxch), HI16(f->cxch)); }

/* filter 1's analog modes 5 / 7 (InfeKt sy_voice.c vr_filt's ladder loop, synth.c lad_set; E5): four one-poles
 * z += a (in - z), the input u = S(v / c) c with v = gin x - k z4 (the last sample's), the stages' inputs S(z / ss) ss,
 * S(t) = t / (1 + t^1.7)^(1 / 1.7); mode 5 takes stage 2, mode 7 stage 4. Q20 throughout; a glides over the call (Q30).
 * S(v / c) c is formed as v R(|v| / c), R(t) = S(t) / t (IK_LAD_R, t < 16 in 1/64 steps read at the step's middle, no
 * interpolation: E6), or +-c S(16) beyond. c = m 2^e (m 1..2): ic = (6 - e) | icm << 16, icm = 1 / m in Q15; the index
 * i = ((|v| >> (e + 10), saturated to 16 bits) icm) >> 19 = floor(64 |v| / c) (16 x 16; a saturated |v| reads i >= 1024,
 * so |v| / c > 16 always takes the limit); lcs = c S(16) Q20. The noise enters past the input stage (gnz x gin x 0.97, its own buffer) */
typedef struct {
    int32_t a, gk;                     /* the coefficient at the call's end, Q30; gin | -k << 16, Q9 each */
    int32_t ic0, lcs0, ic1, lcs1, ic2, lcs2;   /* the input's, stage 2's, stages 3 and 4's limits */
    int32_t gout, gnz, tap;            /* the output gain Q15, the noise's Q9, 1: stage 4 (mode 7) */
    const int16_t *R;                  /* IK_LAD_R (for the kernels) */
} ik_lad_t;
static inline int32_t ladR(int32_t v, int32_t icp, int32_t lcs)
{
    const int32_t av = v < 0 ? -v : v, n = LO16(icp);
    const int32_t sv = n < 0 ? av >> -n : av > (0x7FFFFFFF >> n) ? 0x7FFFFFFF : av << n;   /* (the kernel's ASHIFT (S)) */
    const int32_t i = ((sv >> 16) * HI16(icp)) >> 19;   /* 64 |v| / c */
    if (i >= 1024) return v < 0 ? -lcs : lcs;
    return SL(K1(v, IK_LAD_R[i]), 1);
}
static void ladder_c(const int32_t *x, const int32_t *xn, int32_t *y, const ik_lad_t *L, int32_t *z, int32_t a0)
{
    int32_t z0 = z[0], z1 = z[1], z2 = z[2], z3 = z[3], a = a0;
    const int32_t da = (L->a - a0) >> 6, gin = LO16(L->gk), k = HI16(L->gk);
    for (int i = 0; i < NS; i++) {
        a += da;
        const int32_t a15 = a >> 15;
        int32_t u = ladR(SL(K2(x[i], gin, z3, k), 7), L->ic0, L->lcs0);
        if (xn) u += SL(K1(xn[i], L->gnz), 7);
        z0 += SL(K1(u - z0, a15), 1);
        z1 += SL(K1(ladR(z0, L->ic1, L->lcs1) - z1, a15), 1);
        z2 += SL(K1(ladR(z1, L->ic2, L->lcs2) - z2, a15), 1);
        z3 += SL(K1(ladR(z2, L->ic2, L->lcs2) - z3, a15), 1);
        y[i] = SL(K1(L->tap ? z3 : z1, L->gout), 1);
    }
    z[0] = z0; z[1] = z1; z[2] = z2; z[3] = z3;
}
#if defined(__bfin__) && !defined(IK_C_LOOP)
void ik_lad5(const int32_t *x, const int32_t *xn, int32_t *y, const ik_lad_t *L, int32_t *z, int32_t a0);   /* infekt_dsp.S */
void ik_lad5n(const int32_t *x, const int32_t *xn, int32_t *y, const ik_lad_t *L, int32_t *z, int32_t a0);
void ik_lad7(const int32_t *x, const int32_t *xn, int32_t *y, const ik_lad_t *L, int32_t *z, int32_t a0);
void ik_lad7n(const int32_t *x, const int32_t *xn, int32_t *y, const ik_lad_t *L, int32_t *z, int32_t a0);
static void ladder_k(const int32_t *x, const int32_t *xn, int32_t *y, const ik_lad_t *L, int32_t *z, int32_t a0)
{
    if (L->tap) { if (xn) ik_lad7n(x, xn, y, L, z, a0); else ik_lad7(x, xn, y, L, z, a0); }
    else if (xn) ik_lad5n(x, xn, y, L, z, a0); else ik_lad5(x, xn, y, L, z, a0);
}
#else
#define ladder_k ladder_c
#endif

/* ik_exp2_inc with its last inputs and result */
typedef struct { uint32_t base, r; int32_t x; } ik_e2_t;
/* the per-block values of one voice */
typedef struct {
    ik_osc_t o1, o2, o3;
    int8_t o3_on, fm_mode, fm_saw, sync, sub_tri, n_mode, m1, m2, route, sat, f2on, two, ana;   /* (E6: bytes, the lease) */
    int8_t half, aok;                                    /* (E7 step 2) the rate (1: 22.05 kHz), part A's side of it */
    uint8_t sh105;                                       /* (A) osc 1's shape >= 105 (with an init phase: the transient's sign;
                                                          * here: the bytes' last pad, the lease) */
    uint32_t sub_inc;
    int32_t g1, g2, g3, sub_g, ring_g, noise_g, n_a, n_b, n_hp, n_gain;   /* Q14 gains, Q15 noise coefs */
    int32_t fm_i;                                        /* Q12 */
    ik_svf_t f1, f2;
    ik_lad_t lad;                                        /* filter 1 in an analog mode (ana) */
    int32_t f1g, f1x;                                    /* modes 4 / 6: the oscillators' gain (Q14), the noise alone's (Q14, ng) */
    int32_t klad[4];                                     /* (IK_MEMO) the ladder's inputs */
    int32_t ba, bb, bc;                                  /* routing gains, Q14 */
    int32_t satd, sat5g, sat5b;                          /* saturation: drive row Q8 (types 1-4), 5's slope Q10, height Q15 */
    int32_t sp[3];                                       /* saturation 6-14's values (sat614_set) */
    int32_t amp, ampa;                                   /* the amp gain at the block's end, Q25; its factor (B), Q14 */
    int32_t clkg;                                        /* the start transient's size (B): punch x osc volume x CLK_K, in
                                                          * the mix's units x 2^-4 (Q16 of a unit wave); 0: none */
    int32_t key8, x1, x2, ring8;                         /* part A's values part B reads */
    int32_t fe0;                                         /* the filter envelope a block ago */
    int32_t kkey, kst, kdk2, kdk3;                       /* (IK_MEMO) the key the stretch and detune factors are for */
    ik_e2_t e1, e2, edet, e3;                            /* the cache (IK_MEMO): the pitches */
    int32_t kf1[4], kf2[3];                              /* the filters' inputs: cutoff, resonance, mode (, 1 + serial 6) */
    const uint8_t *a_p; int32_t a_inc, a_fe;             /* (IK_MEMO, E6) part A's inputs last time it ran */
    int16_t a_q[3]; uint16_t a_gen; int32_t a_l[3];
    uint32_t xn[3]; int32_t xd[3], xnf, xdf, xa;          /* (E6 step 5) part A's last increments (osc 1, 2, 3) and FM
                                                          * index, their change a block, the block A ran */
    int32_t b_fe; int16_t b_q[4], b_l[2]; uint8_t b_dirty;   /* (IK_MEMO, E6) part B's the last time it ran; dirty: A ran
                                                          * since (its values B reads may have moved) */
    uint8_t xv;                                          /* part A's runs since the note-on (0..2; next to b_dirty: the lease) */
} ik_blk_t;
/* The voices and their caches are the persistent state and live in the L1 pool's synth partition when the core gives
 * it (op1_l1_claim_state, MONOLIT's way): the core copies them in from ik_home.s and back when another engine takes
 * the partition. render and note_on claim first and use what ik_claim returns for that call only; note_off (ik_rel), finished (ik_ast)
 * and the screen (ik_ui) never touch ik_home. The scratch after the state is written before it is read. */
typedef struct {
    struct {
        ik_voice_t v[OP1_VOICES];
        ik_blk_t bv[OP1_VOICES];                         /* per voice: the cache's keys are the voice's last block */
        int32_t satk[2], satr[2][IK_SAT_PTS];            /* saturation rows blended for a drive (key: type, drive), shared:
                                                          * the voices of one sound read the same row; v | next - v << 16 */
        int32_t satn;                                    /* the slot blended last */
    } __attribute__((aligned(32))) s;
    int32_t buf[4][1 + NS];                              /* the passes' buffers (one voice at a time), each after a pad word
                                                          * (the kernels that store one sample behind write it first) */
    ik_ok_t okb;                                         /* an oscillator pass's parameters */
    uint32_t str[NS][4];                                 /* osc 2's increments under sync / FM */
    union { int16_t hb[IK_XB + 7 + NS / 2 + 1]; uint32_t hbw[(IK_XB + 7 + NS / 2 + 1) / 2]; };   /* the interpolators'
                                                          * input: the history, then this call's; from IK_XB the 22.05 kHz
                                                          * path's samples in a row (E7) */
} ik_hot_t;
#ifdef __bfin__
_Static_assert(sizeof(ik_hot_t) <= 8192 && sizeof(((ik_hot_t *)0)->s) % 32 == 0, "the state first, then the scratch, in OP1_L1_SYNTH");
#endif
static ik_hot_t ik_home __attribute__((aligned(32)));
static int32_t ik_m[256];                                /* the matrix's offsets this block, Q8 (sparse: cleared after) */
static uint8_t ik_mt[11];
static ik_hot_t *ik_claim(void)
{
    ik_hot_t *h = &ik_home;
#ifdef __bfin__
    int fresh;                                           /* nothing to copy ourselves: the scratch is written before it is read */
    ik_hot_t *l = op1_l1_claim_state(OP1_L1_SYNTH, h, sizeof h->s, sizeof *h, &fresh);
    if (l) h = l;
#endif
    return h;
}
static ik_voice_t *ik_voice_claim(int vi) { return &ik_claim()->s.v[vi]; }

static void osc_inc(ik_osc_t *o, uint32_t inc);
static __attribute__((noinline)) void osc_set(ik_osc_t *o, int32_t shape8, int32_t pw8, int wave, uint32_t inc)
{
    /* (E6) the shape's values and the increment's apart: a vibrato moves the increment alone */
    const int same = IK_MEMO && o->kv && o->ksh == shape8 && o->kpw == pw8 && o->kwave == wave;
    if (same && o->kinc == inc) return;
    if (!same) {
        o->ksh = shape8; o->kpw = pw8; o->kwave = wave; o->kv = 1;
        const int32_t sh = clampi(shape8, 0, Q8(127));
        o->ws = tab8(IK_SHAPE_WS, sh); o->wsaw = tab8(IK_SHAPE_WSAW, sh); o->c = tab8(IK_SHAPE_C, sh);
        o->ring = tab8(IK_SHAPE_RING, sh);
        const int32_t pw = clampi(pw8, -Q8(127), Q8(127));
        o->d = 0x80000000u + (uint32_t)pw * 66052u;      /* duty 0.5 + pw / 254 (pw Q8: 2^32 / 254 / 256) */
        o->wave = wave >= 1 && wave <= 63 ? wave : 0;    /* 0 sine; 1 triangle; 2..63 tables (64 and up: the sine) */
    }
    osc_inc(o, inc);
}
/* osc_set's increment part (and part A's half-rate blocks, E6 step 5: an extrapolated increment) */
static void osc_inc(ik_osc_t *o, uint32_t inc)
{
    o->kinc = inc;
    o->inc = inc < 4096 ? 4096 : inc;
    {                                                    /* rdt = 2^32 / inc from the reciprocal table (no division) */
        uint32_t mm = o->inc; int e = 0;
        while (mm >= (2u << 16)) { mm >>= 1; e++; }
        while (mm < (1u << 16)) { mm <<= 1; e--; }
        const uint32_t r = (uint32_t)ik_rcp(mm) << 1;    /* 2^32 / mm, 2^16 .. 2^17 */
        o->rdt = e >= 0 ? r >> e : r << -e;
    }
    o->rdt -= o->rdt >> 6;
    if (o->wave >= 2) {                                  /* the level whose top harmonic stays below 0.45 fs */
        int lv = 0;
        while (lv < IK_WAVE_LV - 1 && o->inc > IK_WAVE_THR[lv]) lv++;
        o->wt = IK_WAVE + ((o->wave - 2) * IK_WAVE_LV + lv) * IK_WAVE_N;
    }
    o->base = o->inc;
}
/* (E7 step 2) an oscillator at 22.05 kHz: twice the increment, half the polyBLEP's 1 / increment, the table's level */
static IK_COLD void ik_osc_half(ik_osc_t *d, const ik_osc_t *o)
{
    *d = *o;
    d->inc = o->inc >= INC_MAX / 2 ? INC_MAX : o->inc << 1;
    d->rdt = o->rdt >> 1;
    if (d->wave >= 2) {
        int lv = 0;
        while (lv < IK_WAVE_LV - 1 && d->inc > IK_WAVE_THR[lv]) lv++;
        d->wt = IK_WAVE + ((d->wave - 2) * IK_WAVE_LV + lv) * IK_WAVE_N;
    }
}
/* ik_exp2_inc with its last inputs and result (ik_e2_t) */
static inline uint32_t exp2_m(ik_e2_t *m, uint32_t base, int32_t x)
{
    if (IK_MEMO && m->base == base && m->x == x && m->r) return m->r;
    m->base = base; m->x = x;
    return m->r = ik_exp2_inc(base, x);
}

/* the balance law (BAL_LAW): the share P of the side the balance moves away from, Q14 */
static int32_t ik_bal_p(int32_t fb8)
{
    const int32_t n = fb8 <= Q8(64) ? Q8(64) - fb8 : fb8 - Q8(64);
    int32_t p = n <= Q8(16) ? 2 * n : n <= Q8(32) ? Q8(32) + 4 * (n - Q8(16)) : Q8(96) + 5 * (n - Q8(32));
    if (fb8 > Q8(126)) p += 5 * (fb8 - Q8(126));
    return p >> 2;                                       /* /256 (Q8 -> Q14 with the 1/256) */
}

/* x / 63 for 0 <= x < 2^21 (x 1040.25 / 65536) */
static inline int32_t d63(int32_t x) { return (x * 1040 + (x >> 2)) >> 16; }

static int ik_mat_dst(const ik_mat_t *mt, int b)
{
    for (int i = 0; i < mt->n; i++) if (mt->dst[i] == b) return 1;
    return 0;
}
static IK_COLD void ik_mat_build(const uint8_t *p, ik_mat_t *mt)
{
    mt->n = 0;
    for (int i = 0; i < 11; i++) {
        int src, dst, amt;
        if (i < 9) { src = p[PB + IK_SLOT[i][0]]; dst = p[PB + IK_SLOT[i][1]]; amt = p[PB + IK_SLOT[i][2]]; }
        else { src = i == 9 ? 21 : 22; dst = p[i == 9 ? B_L1_DEST : B_L2_DEST]; amt = p[i == 9 ? B_L1_AMT : B_L2_AMT]; }
        if (!src || !dst || dst >= 120 || !IK_DEST[dst]) continue;
        if (src < 19 || src == 26) continue;             /* bend, pressure, controllers, key: 0 on the OP-1 (E1) */
        mt->src[mt->n] = (uint8_t)src; mt->dst[mt->n] = IK_DEST[dst];
        mt->amt[mt->n++] = (int8_t)(amt >= 127 ? 64 : amt - 64);
    }
    /* what the block reads (ik_mat_t.use): a byte is live off its neutral value or as a matrix destination */
#define LV(b, z) (p[b] != (z) || dst_of(mt, b))
#define dst_of(mt, b) ik_mat_dst(mt, b)
    int u = 0;
    for (int i = 0; i < mt->n; i++) {
        if (mt->src[i] >= 21 && mt->src[i] <= 23) u |= 1 << (mt->src[i] - 21);
        if (mt->src[i] <= 23) u |= IK_U_DYN;            /* (the envelopes and LFOs move; velocity doesn't) */
    }
    const int a0 = LV(L1_O1, 64) || LV(L1_O2, 64) || LV(L1_PW, 64);
    const int a1 = LV(L2_SHAPEAMT, 64) || LV(L2_FM, 64);
    const int a2 = LV(B_L3_AMT, 0) && p[B_L3_DEST] <= 2;
    if (a0 || LV(L1_RESO, 64) || LV(L1_FGAIN, 64)) u |= 1;
    if (a1 || LV(L2_CUT1, 64) || LV(L2_CUT2, 64) || LV(L2_PAN, 64)) u |= 2;
    if (LV(L1_RESO, 64) || LV(L1_FGAIN, 64)) u |= 0x100;
    if (LV(L2_CUT1, 64) || LV(L2_CUT2, 64) || LV(L2_PAN, 64)) u |= 0x200;
    if (a2) u |= 4;
    u |= (a0 ? 8 : 0) | (a1 ? 16 : 0) | (a2 ? 32 : 0);
    if (LV(O2_FENV_PITCH, 64) || p[O2_FENV_FM] > 64 || dst_of(mt, O2_FENV_FM)) u |= 64;
    if (a2 && p[B_L3_FADE]) u |= IK_U_DYN;               /* (the fade-in moves part A's pitch: no memo) */
    {
        static const uint8_t SH[3] = {L1_SHAPE, L2_SHAPE, B_L3_SHAPE};
        int half = !(u & IK_U_DYN) && !LV(L2_FM, 64);
        for (int i = 0; i < 3; i++)
            if (u & (8 << i) && p[SH[i]] != 0 && p[SH[i]] != 1 && p[SH[i]] != 5) half = 0;   /* (a step overshoots) */
        if (half) u |= IK_U_HALF;
    }
#undef LV
#undef dst_of
    mt->use = (uint16_t)u;
    /* the six-voice gain (InfeKt-FM1 synth.c VC6_GAIN, v6_on; 2026-11-24): the oscillators (osc 1-3, the sub, the start
     * transient; not the noise or the ring) +0.55 dB with 6 voices on (releases included), or fewer when their load
     * reaches V6_L. The load (1.26.0's units, in hundredths; until 2026-12-17 1.19.5's: 54.5, a voice 3 plus 7 or 2 a
     * feature): per voice 3, plus 2.66 for filter 1 modes 4, 5, 7, 0.67 osc 2 heard (balance above 0), 1.04 osc 3, 0.29
     * osc 1's shape 0-63, 0.51 the noise, 0.49 a saturation type (1-14), 0.51 routing 1, 0.38 the ring, 0.29 a slot
     * with a voice's source (19 and up) to destination 22, 0.99 three slots or more with a voice's source; on at
     * voices x load >= 23.36. Filter 1 in mode 6 or the split routing: never. InfeKt's reverb / delay / chorus / phaser
     * / EQ units (the part's, up to 9.8 + 3.06 + 2.64 + 1.63 + 1.44) are its effects' (not the engine's): left out */
    {
        static const uint8_t SL[6][4] = {{64, 65, 0, 0}, {67, 68, 70, 0}, {72, 73, 75, 77}, {103, 104, 0, 0},
                                         {106, 107, 0, 0}, {109, 110, 0, 0}};   /* (a slot's source, its destinations) */
        const int f1m = p[F1_MODE] > 7 ? 7 : p[F1_MODE];
        int c = 300 + (f1m == 4 || f1m == 5 || f1m == 7 ? 266 : 0) + (p[OSC_BAL] ? 67 : 0) + (p[B_O3_MODE] ? 104 : 0)
              + (p[O1_SHAPE] < 64 ? 29 : 0) + (p[NOISE_VOL] ? 51 : 0) + (p[SAT_TYPE] >= 1 && p[SAT_TYPE] <= 14 ? 49 : 0)
              + (p[ROUTE] == 1 ? 51 : 0) + (p[RING_VOL] ? 38 : 0), n = 1, nv = 0, d22 = 0;
        for (int i = 0; i < 6; i++)
            if (p[PB + SL[i][0]] >= 19) {
                nv++;
                for (int k = 1; k < 4 && SL[i][k]; k++) if (p[PB + SL[i][k]] == 22) d22 = 1;
            }
        c += (d22 ? 29 : 0) + (nv >= 3 ? 99 : 0);
        while (n < 6 && n * c < 2336) n++;
        mt->v6n = (uint8_t)(f1m == 6 || p[ROUTE] == 3 ? 7 : n);
    }
}
static ik_mat_t ik_init_mat;                             /* INIT's (a voice rendered before any note-on) */
static uint8_t ik_init_mat_ok;

/* saturation 6-14's values per drive (di = dv - 64, 0..63) and key (InfeKt sat_set; infekt_tables.h) */
static IK_COLD void sat614_set(ik_blk_t *b, int st, int di, int32_t key8)
{
    const int32_t kd = key8 - Q8(60);                    /* (key - 60) Q8 */
    switch (st) {
    case 6: b->sp[0] = IK_SAT6_K[di]; b->sp[1] = IK_SAT6_H[di]; break;
    case 7: b->sp[0] = IK_SAT7_G[di]; b->sp[1] = IK_SAT7_M[di]; break;
    case 8: b->sp[0] = IK_SAT8_C[di]; b->sp[1] = IK_SAT8_E[di]; b->sp[2] = IK_SAT8_Q[di]; break;
    case 9: b->sp[0] = IK_SAT9_LEN[di]; break;
    case 10: {                                           /* x 2 an octave below key 60, / 2 above (1/32 octave steps) */
        const int32_t l2 = IK_SAT10_L2[di] - ((kd * 21845) >> 10);
        const int32_t x = clampi(l2 + (4 << 16), 0, (352 << 11) - 1), j = x >> 11;   /* (1/32 octave, interpolated) */
        b->sp[0] = IK_SAT10_LEN[j] + (((IK_SAT10_LEN[j + 1] - IK_SAT10_LEN[j]) * (x & 2047)) >> 11);   /* (steps < 2^19) */
        break;
    }
    case 11: case 12: {                                  /* the low pass's corner; 12 x 2^((key - 60) / 24) */
        const int32_t l2 = IK_SATT_L2[di] + (st == 12 ? (kd * 10923) >> 10 : 0);
        b->sp[0] = IK_OPA[clampi((l2 - IK_OPA_L0) >> 11, 0, IK_OPA_N - 1)];
        break;
    }
    default: {                                           /* 13, 14: the high pass's corner (14: an octave a step by key) */
        const int32_t uh = di * 21845 + (st == 14 ? (kd * 21845) >> 10 : 0);   /* Q16: di / 3 (+ (key - 60) / 12) */
        const int k = clampi(uh >> 12, 0, 512);
        b->sp[0] = IK_SATH_B0[k]; b->sp[1] = IK_SATH_A1[k];
        break;
    }
    }
}

/* d (Q16, > 0) = m 2^e (m 1..2): (6 - e) | icm << 16, icm = 1 / m in Q15 (16384..32767; ladR's) */
static int32_t ik_icp(uint32_t d16)
{
    int e = 0;
    while (d16 >= (2u << 16)) { d16 >>= 1; e++; }
    while (d16 < (1u << 16)) { d16 <<= 1; e--; }
    const int32_t r = ik_rcp(d16);
    return PK(6 - e, r > 32767 ? 32767 : r);
}
/* the ladder's grids: cutoff 0..127 (ci, cf Q8) x resonance 0, 4 .. 124, 127 (rj, rf Q8); osc volume 64, 72 .. 120, 127
 * (oj, of Q8) */
typedef struct { int ci, rj, oj; int32_t cf, rf, of; } ik_g3_t;
static int32_t g2_16(const int16_t *t, int n, int i, int32_t fi, int j, int32_t fj)   /* t[i][j] bilinear, rows of n */
{
    const int16_t *a = t + i * n + j, *b = a + n;
    const int32_t v0 = a[0] + (((a[1] - a[0]) * fj) >> 8), v1 = b[0] + (((b[1] - b[0]) * fj) >> 8);
    return v0 + (((v1 - v0) * fi) >> 8);
}
static IK_COLD void ik_lad_set(ik_lad_t *L, int32_t c8, int32_t r8, int32_t dv8, int m1)
{
    ik_g3_t g;
    c8 = clampi(c8, 0, Q8(127)); r8 = clampi(r8, 0, Q8(127)); dv8 = clampi(dv8, 0, Q8(63));
    g.ci = c8 >> 8 >= 127 ? 126 : c8 >> 8; g.cf = c8 - Q8(g.ci);
    g.rj = r8 >> 10 > 31 ? 31 : r8 >> 10;
    { const int32_t rd = r8 - Q8(g.rj * 4); g.rf = g.rj == 31 ? (rd * 85) >> 8 : rd >> 2; }
    g.oj = dv8 >> 11 > 7 ? 7 : dv8 >> 11;
    g.of = g.oj == 7 ? ((dv8 - 14336) * 9362) >> 16 : (dv8 - (g.oj << 11)) >> 3;
    {                                                    /* the coefficient, Q30: the differences >> 8 (no overflow) */
        const int32_t *a = IK_LAD_A + g.ci * 33 + g.rj, *b = a + 33;
        const int32_t v0 = a[0] + ((a[1] - a[0]) >> 8) * g.rf, v1 = b[0] + ((b[1] - b[0]) >> 8) * g.rf;
        L->a = v0 + ((v1 - v0) >> 8) * g.cf;
    }
    const int32_t k = g2_16(IK_LAD_K, 33, g.ci, g.cf, g.rj, g.rf);
    const int32_t gc = g2_16(IK_LAD_GC, 9, g.ci, g.cf, g.oj, g.of), gm = g2_16(m1 == 5 ? IK_LAD_G5 : IK_LAD_G7, 9, g.rj, g.rf, g.oj, g.of);
    L->gout = (gc * gm) >> 15;
    const int32_t di = dv8 >> 8, df = dv8 & 255;
    const int32_t gin = di >= 63 ? IK_LAD_GIN[63] : IK_LAD_GIN[di] + (((IK_LAD_GIN[di + 1] - IK_LAD_GIN[di]) * df) >> 8);
    L->gk = PK(gin, -((k + 1) >> 1)); L->gnz = (gin * IK_LAD_NZG) >> 15;   /* (k Q10 -> Q9) */
    const int32_t ri = r8 >> 8 >= 127 ? 126 : r8 >> 8, rfi = r8 - Q8(ri);
    const int32_t *lct = IK_LAD_C + (m1 == 7 ? 128 : 0) + ri;
    const int32_t lc = lct[0] + ((lct[1] - lct[0]) >> 8) * rfi;   /* Q16 */
    L->ic0 = ik_icp((uint32_t)lc); L->lcs0 = bmul((uint32_t)lc, IK_LAD_S16, 16) << 5;   /* Q16 x Q15 -> Q20 */
    const int32_t ss = m1 == 5 ? IK_LAD_SS5 : IK_LAD_SS7[ri] + (((IK_LAD_SS7[ri + 1] - IK_LAD_SS7[ri]) * rfi) >> 8);
    const int32_t ss1 = m1 == 5 ? ss : g2_16(IK_LAD_SS1, 9, g.rj, g.rf, g.oj, g.of);
    L->ic1 = ik_icp((uint32_t)ss1 << 2); L->lcs1 = (ss1 * IK_LAD_S16) >> 9;
    L->ic2 = ik_icp((uint32_t)ss << 2); L->lcs2 = (ss * IK_LAD_S16) >> 9;
    L->tap = m1 == 7;
    L->R = IK_LAD_R;
}

/* filter 1's modes 4 / 6: InfeKt's measured bypasses (F1_STALE): 6 passes the oscillators, 4 nothing (split: osc 1
 * at -21 dB); with the noise on and coloured filter 1 puts out the noise alone (f1x) */
static IK_COLD void ik_f46_set(ik_blk_t *b, int m1, int route, int32_t dvq)
{
    const int32_t ovd = IK_F1X_OVD[(dvq + 128) >> 8 > 63 ? 63 : (dvq + 128) >> 8];
    if (route == 3) b->f1g = m1 == 6 ? 16384 : (((IK_F1X_G4 * ovd) >> 15) + 1) >> 1;
    else if (b->noise_g && b->n_mode) {
        int32_t x = (((IK_F1X_G * 23170) >> 15) * ovd) >> 15;   /* Q14 in the noise's units (x 1 / sqrt 2) */
        if (m1 == 4) x = (x * IK_F1X_G4) >> 15;
        b->f1x = x; b->f1g = 0;
    } else b->f1g = m1 == 6 ? 16384 : 0;
}

/* part B's memo (E6, IK_MEMO): 0 when every input B reads is as the last time it ran: knobs 2 / 3, words 5 / 6, LFO 1 / 2
 * where B reads them, the filter envelope; and A hasn't run since (key, pitches, ring, osc 1's increment; word 7 is in
 * A's key); never under a moving matrix source. Its own function: inline, it cost the voices that never meet it */
/* an extrapolated increment, 4096 .. INC_MAX (step 5) */
static inline uint32_t ik_xinc(uint32_t inc, int32_t d)
{
    const int64_t x = (int64_t)inc + d;
    return x < 4096 ? 4096u : x > (int64_t)INC_MAX ? INC_MAX : (uint32_t)x;
}
/* (E6 step 5) after part A ran: its increments' and FM index's change a block since its last run (ton: this block) */
static __attribute__((noinline)) void ik_xrec(ik_blk_t *b, int32_t ton)
{
    if (ton == 1) b->xv = 0;
    const int32_t nb = ton - b->xa;
    const uint32_t nx[3] = { b->o1.kinc, b->o2.inc, b->o3.kinc };
    for (int i = 0; i < 3; i++) {
        b->xd[i] = b->xv && nb == 1 ? (int32_t)(nx[i] - b->xn[i]) : b->xv && nb == 2 ? (int32_t)(nx[i] - b->xn[i]) >> 1 : 0;
        b->xn[i] = nx[i];
    }
    b->xdf = b->xv && nb == 1 ? b->fm_i - b->xnf : b->xv && nb == 2 ? (b->fm_i - b->xnf) >> 1 : 0;
    b->xnf = b->fm_i;
    b->xa = ton; b->xv = b->xv >= 2 ? 2 : b->xv + 1;
}
/* (step 5) a half-rate block: the increments and FM's index go on along their last change */
static __attribute__((noinline)) void ik_xstep(ik_blk_t *b)
{
    osc_inc(&b->o1, ik_xinc(b->o1.kinc, b->xd[0]));
    b->o2.inc = ik_xinc(b->o2.inc, b->xd[1]);
    if (b->o3_on) osc_inc(&b->o3, ik_xinc(b->o3.kinc, b->xd[2]));
    b->fm_i = b->fm_i + b->xdf < 0 ? 0 : b->fm_i + b->xdf;
}
/* (E7 step 6) the filters' coefficients the last voice computed, for its inputs (b->kf1 / kf2: they decide all of
 * them): six voices of one sound struck together (no key follow) compute them once, not six times. Outside the lease;
 * off in the reference (IK_MEMO), so kern_check compares it */
static struct { int32_t k[4]; ik_svf_t f; uint8_t v; } ik_fc[2];
static __attribute__((noinline)) int ik_fc_get(int i, ik_svf_t *f, const int32_t *k, int n)
{
    if (!IK_MEMO || !ik_fc[i].v) return 0;
    for (int j = 0; j < n; j++) if (ik_fc[i].k[j] != k[j]) return 0;
    *f = ik_fc[i].f;
    return 1;
}
static __attribute__((noinline)) void ik_fc_put(int i, const ik_svf_t *f, const int32_t *k, int n)
{
    for (int j = 0; j < n; j++) ik_fc[i].k[j] = k[j];
    ik_fc[i].f = *f; ik_fc[i].v = 1;
}
/* (E7 step 2) part A's side of the rate after A (or step 5's extrapolation) moved: no FM or sync, the oscillators
 * under 1 kHz (1.2 back); 1 when it changed (part B runs now and picks the rate) */
static __attribute__((noinline)) int ik_aok(ik_blk_t *b)
{
    uint32_t mi = b->o1.inc > b->o2.inc ? b->o1.inc : b->o2.inc;
    if (b->o3_on && b->o3.inc > mi) mi = b->o3.inc;
    const int aok = !b->fm_i && !b->sync && mi <= (b->half ? IK_HP_HI : IK_HP_LO);
    if (aok == b->aok) return 0;
    b->aok = (int8_t)aok;
    return 1;
}
/* (E7 step 2) part B's choice of the rate (b->half): every filter heard a low or band pass under 3 kHz (back over
 * 3.6), no ring, noise, saturation 6.. or analog mode, and part A's side (b->aok); mm: m1 | m2 << 4 | sat << 8 */
static __attribute__((noinline)) int ik_half(ik_blk_t *b, int mm, int32_t c1, int32_t c2)
{
    const int32_t hc = b->half ? IK_HC_HI : IK_HC_LO;
    const int m1 = mm & 15, m2 = (mm >> 4) & 15;
    const int half = !IK_NO_HALF && b->aok && !b->ring_g && !b->noise_g && (m1 == 0 || m1 == 2) && (mm >> 8) <= 5 && c1 <= hc
                     && (!b->f2on || ((m2 == 0 || m2 == 2) && c2 <= hc));
    b->half = (int8_t)half;
    return half;
}
static __attribute__((noinline)) int ik_bmemo(ik_blk_t *b, int u, const ik_voice_t *v, const int16_t *q, int32_t fe15, int all)
{
    const int16_t m0 = u & 0x100 ? (int16_t)v->lfo[0] : 0, m1 = u & 0x200 ? (int16_t)v->lfo[1] : 0;
    if (IK_MEMO && !all && !(u & IK_U_DYN) && !b->b_dirty && b->b_fe == fe15 && b->b_q[0] == q[1] && b->b_q[1] == q[2]
        && b->b_q[2] == q[5] && b->b_q[3] == q[6] && b->b_l[0] == m0 && b->b_l[1] == m1) return 0;
    b->b_dirty = 0; b->b_fe = fe15; b->b_q[0] = q[1]; b->b_q[1] = q[2]; b->b_q[2] = q[5]; b->b_q[3] = q[6];
    b->b_l[0] = m0; b->b_l[1] = m1;
    return 1;
}
/* LFO 3's fade-in: w = (t - delay) / rise, 0..1 */
static IK_COLD int32_t ik_l3_fade(int32_t l3, int32_t ton, int fd)
{
    const int32_t d8 = (ton << 8) - IK_FADE_D[fd];
    const int32_t w = d8 <= 0 ? 0 : d8 >= IK_FADE_R8[fd] ? 32768 : (d8 * IK_FADE_RR[fd]) >> 15;
    return (l3 * (w > 32768 ? 32768 : w)) >> 15;
}
/* osc 3's part A (m3 1..67): e3s E(B_O3_SEMI), d3s its detune less the stretch (dv->d3 - stc) */
static IK_COLD void ik_o3_set(ik_blk_t *b, int m3, int32_t shape2, int32_t pw2, int wv2, uint32_t inc2, int32_t det2c,
                              int32_t e3s, int32_t d3s, int32_t kd)
{
    if (m3 == 1) {
        osc_set(&b->o3, shape2, pw2, wv2, exp2_m(&b->e3, inc2, -c2oct(det2c * 2)));
    } else if (m3 >= 2) {
        const int32_t c3 = ik_ji(clampi(e3s - Q8(64), -Q8(48), Q8(48))) - d3s;
        const uint32_t inc3 = exp2_m(&b->e3, C4V, (kd * 21845 >> 10) + c2oct(c3));
        osc_set(&b->o3, m3 == 2 ? Q8(64) : m3 == 3 ? Q8(127) : 0, 0, m3 == 5 ? 1 : m3 >= 6 && m3 <= 67 ? m3 - 4 : 0, inc3);
    }
}
/* the filter envelope's four bytes with Shift's record on top (0: the single's), packed a byte each */
static IK_COLD uint32_t ik_rec_fe(const int16_t *rec, const uint8_t *p)
{
    int32_t fea = p[FE_A], fed = p[FE_D], fes = p[FE_S], fer = p[FE_R];
#define RV(x, i) if (rec[i] > 0) x = ((rec[i] - 1) * 127 + 62) * 8389 >> 20    /* / 125 */
    RV(fea, 0); RV(fed, 1); RV(fes, 2); RV(fer, 3);
#undef RV
    fea = fea > 127 ? 127 : fea; fed = fed > 127 ? 127 : fed; fes = fes > 127 ? 127 : fes; fer = fer > 127 ? 127 : fer;
    return (uint32_t)fea | (uint32_t)fed << 8 | (uint32_t)fes << 16 | (uint32_t)fer << 24;
}
/* an LFO's sample-and-hold draw (at its wrap, or a clocked one's) */
static IK_COLD void ik_lfo_draw(ik_voice_t *v, int i)
{
    v->lsh0[i] = v->lsh1[i]; v->lsh1[i] = (int32_t)(ik_rand(&v->rng) >> 17) - 16384; v->lsh1[i] *= 2;
}
/* LFO 2 on the pan (A 90; 1.26.0's law, as 1.19.5's; until 2026-12-17 left out): the pan moves by |A 90 - 64|'s steps on
 * InfeKt's PAN_LFO points (0 0, 8 2, 16 4, 32 16, 48 32, 63 64) x LFO 2 (l2 Q15: -1 .. 1, envelope mode 0 .. 2), before
 * the pan law: in mono a level (up to 2 dB down at an edge). dp: E(L2_PAN) - 64, Q8; -> the pan's offset, Q8. Once a part B */
static IK_COLD int32_t ik_pan_lfo(int32_t dp, int32_t l2)
{
    static const int16_t PX[7] = {0, 8, 16, 32, 48, 63, 64}, PY[7] = {0, 2, 4, 16, 32, 64, 64};
    const int32_t ad = dp < 0 ? -dp : dp;
    int k = 0;
    while (k < 5 && ad >= Q8(PX[k + 1])) k++;
    const int32_t st = Q8(PY[k]) + (ad - Q8(PX[k])) * (PY[k + 1] - PY[k]) / (PX[k + 1] - PX[k]);   /* Q8 steps */
    const int32_t pd = (st * l2) >> 15;
    return dp < 0 ? -pd : pd;
}
/* a voice's LFO in mode 1 (no key trigger, not clocked): the part's phase and S&H values (ik_gl), its rate for ik_blk_start */
static IK_COLD void ik_lfo_part(ik_voice_t *v, int i, int rate)
{
    v->lph[i] = ik_gl.ph[i]; v->lsh0[i] = ik_gl.sh0[i]; v->lsh1[i] = ik_gl.sh1[i];
    ik_gl.inc[i] = IK_LFO_INC[rate];
}
/* a clocked LFO's phase this block (the clock read once a call: bt) -> 1 */
static IK_COLD int ik_lfo_clk(ik_voice_t *v, int i, int ck, int bt)
{
    if (!bt) ik_beat();
    const uint32_t o = v->lph[i], n = ik_clk_phase(o, ck);
    v->lph[i] = n;
    if (n < o) ik_lfo_draw(v, i);
    return 1;
}
/* the matrix's live entries (ik_mat_build) into m; -> the touched bytes in ik_mt */
static IK_COLD int ik_mat_run(const ik_voice_t *v, const ik_mat_t *mt, const uint8_t *p, int32_t *m, int vi)
{
    int nt = 0;
    for (int i = 0; i < mt->n; i++) {
        const int src = mt->src[i];
        int32_t s;                                       /* Q15 */
        if (src == 19) s = v->ae >> 15;
        else if (src == 20) s = v->fe >> 15;
        else if (src <= 23) s = v->lfo[src - 21] >> 1;
        else if (src <= 25) s = (v->velq * 32767) >> 16;
        else s = ik_mxr[vi];                         /* (27 and up, 1.26.0: a value per voice, -0.5 .. 0.5) */
        const int b2 = mt->dst[i];
        if (!m[b2]) ik_mt[nt++] = (uint8_t)b2;
        m[b2] += (s * mt->amt[i] * 2) >> 7;              /* 2 steps an amount step, Q8 */
        if (!m[b2]) m[b2] = 1;                           /* (kept as touched) */
    }
    for (int i = 0; i < nt; i++) {                       /* the byte and its offsets limited to 0..127 together */
        const int b2 = ik_mt[i];
        if (b2 == O1_KF || b2 == O2_KF) continue;
        const int32_t e = Q8(p[b2]) + m[b2];
        if (e > Q8(127)) m[b2] = Q8(127) - Q8(p[b2]); else if (e < 0) m[b2] = -Q8(p[b2]);
    }
    return nt;
}
/* the pan law's gain at the position q (Q8, 0 .. 128): 1 - 0.369 q / 64 or 0.631 (128 - q) / 64, the lower (1.26.0
 * PAN_SYM), Q14 */
static int32_t ik_panq(int32_t q8)
{
    const int32_t a = 16384 - ((6046 * q8) >> 14), b = (10338 * (Q8(128) - q8)) >> 14;
    return a < b ? a : b;
}
/* FM_IB at |byte - 64| (Q8, 0 .. 64: 63 and 64 alike), straight between the steps, Q12 */
static IK_COLD int32_t ik_fmib(int32_t a8)
{
    const int32_t i = a8 >> 8;
    return i >= 63 ? IK_FM_IB[63] : IK_FM_IB[i] + (((IK_FM_IB[i + 1] - IK_FM_IB[i]) * (a8 & 255)) >> 8);
}
static void voice_block(ik_voice_t *v, const uint8_t *p, const ik_mat_t *mt, const int16_t *q, ik_blk_t *b, int vi)
{
    int32_t *m = ik_m;
    int nt = 0;
#define E(i) (Q8(p[i]) + m[i])
    /* envelopes and LFOs first (the matrix's sources), then the matrix */
    /* filter envelope from the single, with Shift's record on top (0: the single's) */
    int32_t fea = p[FE_A], fed = p[FE_D], fes = p[FE_S], fer = p[FE_R];
    {
        const int16_t *rec = ik_owner ? op1_engine_record(v->slot, ik_owner) : 0;
        if (IK_RARE(rec)) {
            const uint32_t r = ik_rec_fe(rec, p);
            fea = r & 255; fed = r >> 8 & 255; fes = r >> 16 & 255; fer = r >> 24;
        }
    }
    const int32_t ae_sus = (int32_t)IK_SUS[p[AE_S]] << 15;
    ik_env(&v->ae, &v->ast, IK_ATK[p[AE_A]], IK_T60[p[AE_D]], ae_sus, IK_SLOPE_MUL[p[AE_ST]], IK_SLOPE_ADD[p[AE_ST]], IK_T60[p[AE_R]]);
    ik_env(&v->fe, &v->fst, p[FE_A] == 0 && fea == 0 ? 1 << 30 : IK_FATK[fea], IK_T60[fed], fes * 8454660 + (fes >> 1),   /* fes 2^30 / 127 */
           IK_SLOPE_MUL[p[FE_ST]], IK_SLOPE_ADD[p[FE_ST]], IK_T60[fer]);
    v->ton++;
    {   /* LFOs: per voice; envelope mode a single unipolar cycle at twice the rate. Clocked (clock 1..19, without key
         * trigger and envelope mode): the phase from the OP-1's beat clock, the cycle IK_CLK_IQ beats (phase 0 on the
         * beat; the clock standing or missing: free at its rate, 120 BPM without one). InfeKt-FM1 runs them at its
         * tempo from its own phase instead */
        static const uint8_t RATE[3] = {L1_RATE, L2_RATE, B_L3_RATE}, SHAPE[3] = {L1_SHAPE, L2_SHAPE, B_L3_SHAPE};
        static const uint8_t CLK[3] = {B_CLK_L1, B_CLK_L2, B_CLK_L3}, MODE[3] = {L1_MODE, L2_MODE, B_L3_MODE};
        static const int16_t SYM[3] = {L1_SYM, L2_SYM, -1};
        int bt = 0;
        for (int i = 0; i < 3; i++) {
            const int envm = i < 2 && p[i ? L2_ENV : L1_ENV], trg = i < 2 && p[i ? L2_TRIG : L1_TRIG];
            const int ck = p[CLK[i]], clkd = ck >= 1 && ck <= 19 && !trg && !envm;
            const int32_t sym = SYM[i] < 0 ? 16384 : clampi(16384 + (((Q8(p[SYM[i]]) - Q8(64)) * 128) * 520 >> 16), 0, 32767);
            const int mono = p[MODE[i]] && !trg && !clkd;    /* (the part's LFO, ik_gl) */
            const uint32_t o = v->lph[i];
            if (IK_RARE(clkd)) bt = ik_lfo_clk(v, i, ck, bt);   /* the phase first, then this block's value at it */
            if (IK_RARE(mono)) ik_lfo_part(v, i, p[RATE[i]]);
            if (!IK_MEMO || (mt->use >> i & 1)) {         /* (E6: an LFO nothing reads keeps its phase only) */
                int32_t x = ik_lfo_shape(v->lph[i], p[SHAPE[i]], sym, v->lsh0[i], v->lsh1[i], v->ltri[i]);
                if (envm) x = (v->ldone & (1 << i)) && !mono ? 0 : (x + 32767) >> 1;
                v->lfo[i] = x;
            }
            if (IK_RARE(clkd | mono)) continue;
            uint32_t inc = IK_LFO_INC[p[RATE[i]]];
            /* (1.26.0, LFO_STEP) IK_LFO_INC is the part's (mono-mode) rate; a voice's LFO (mode poly, or key-triggered)
             * runs at it x (1.0293 / 1.0315)(1 + 0.0311 u), u the note's tuning step; rate 127 as it is */
            if (p[RATE[i]] < 127)                         /* (mode 1 without trigger, the part's, went on above) */
                inc = (uint32_t)bmul(inc, (65396u * (uint32_t)(32768 + ((v->du * 1019) >> 15))) >> 15, 16);
            inc <<= envm ? 1 : 0;
            v->lph[i] = o + inc;
            if (IK_RARE(v->lph[i] < o)) {
                if (envm) { v->ldone |= (uint8_t)(1 << i); v->lph[i] = 0xFFFFFFFFu; }
                else ik_lfo_draw(v, i);
            }
        }
    }
    /* the matrix: its live entries (ik_mat_build); sources: the envelopes, the LFOs (half), velocity */
    if (IK_RARE(mt->n)) nt = ik_mat_run(v, mt, p, m, vi);

    /* the knobs: page 1 offsets (centre 16384 = the single), page 2 words, applied as offsets on the bytes */
    const int32_t k0 = q[0] - 16384, k1 = q[1] - 16384, k2 = q[2] - 16384, k3 = q[3] - 16384;
    const int32_t shape_off = k0, pw_off = k0 > 0 ? k0 : 0;                    /* Q8: +-64 shape steps, PW +0..64 */
    const int32_t cut_off = k1;                                                   /* +-64 cutoff steps */
    const int32_t res_off = k2 < 8192 ? k2 : 8192;                                /* -64 .. +32 steps, then the drive */
    const int32_t drive_off = k2 > 8192 ? ((k2 - 8192) * 63) >> 5 : 0;            /* Q8: up to +63 osc volume */
    const int32_t ik_t = k3;                                                      /* -16384 .. 16383 */
    const int16_t w5 = q[5], w6 = q[6], w7 = q[7];
    const int32_t fenv_off = w5 > 0 ? w5 - 16384 : 0;                             /* Q8 steps: +-64 */
    const int r6 = w6 > 0 ? (w6 * 17) >> 15 : 0;                                  /* 0 single, 1..16 route x mode */
    const int32_t sn = w7 & 127, iv = (w7 >> 8) & 127;
    const int32_t sub_off = sn && sn < 64 ? Q8(2 * (64 - sn)) : 0, noise_off = sn > 64 ? Q8(2 * (sn - 64)) : 0;
    const int32_t semi2_off = iv ? Q8(iv - 25) : 0;                               /* -24 .. +24 semitones */

    /* A (the pitches, shapes, FM and osc 3) every block; B (the mix, the filters and the amp's gain) every other block,
     * each voice on its own phase, and every block on a note's first block and while the filter envelope moves more
     * than 1/256 of its range a block (stepped at 2.9 ms, a fast resonant pluck rang up to 10 dB louder; pitch stepped
     * so moved vibrato and FM bands by 2-4 dB). The envelopes, LFOs, matrix and the amp's envelope every block */
    const int32_t dfe = v->fe - b->fe0;
    b->fe0 = v->fe;
    const int all = v->ton == 1 || dfe > (1 << 22) || dfe < -(1 << 22);   /* (the filter envelope moving fast) */
    const int ph = (v->ton + vi) & 1;
    int doB = all || ph;
    const int32_t fe15 = v->fe >> 15;
    /* part A again only when an input it reads moved (E6, IK_MEMO): the single, the key's increment, knobs 1 / 4 and
     * word 7, the LFOs and the filter envelope where A reads them (ik_mat_t.use); never on a note's first block or
     * with a matrix source that moves */
    int doA = 1, sameA;
    {
        const int u = mt->use;
        const uint16_t gen = p == IK_INIT ? 0 : ik_snd[v->slot].gen;
        const int32_t l0 = u & 8 ? v->lfo[0] : 0, l1 = u & 16 ? v->lfo[1] : 0, l2 = u & 32 ? v->lfo[2] : 0;
        const int32_t fa = u & 64 ? fe15 : 0, inc = OP1_PITCH_INC[0];
        sameA = v->ton > 1 && !(u & IK_U_DYN) && b->a_p == p && b->a_gen == gen && b->a_inc == inc
            && b->a_q[0] == q[0] && b->a_q[1] == q[3] && b->a_q[2] == q[7] && b->a_l[0] == l0 && b->a_l[1] == l1
            && b->a_l[2] == l2 && b->a_fe == fa;
        if (sameA && ik_dwv[vi].on) {                    /* the wander: again when it moves a detune by a step (1/16 cent) */
            const ik_dwv_t *d = &ik_dwv[vi];
            const int32_t w = b->g2 || b->ring_g || b->g3 ? ik_dw_w[vi != 0] : 0;
            sameA = ((((d->t2 * (d->df15 + w)) >> 15) * b->kdk2) >> 14) == d->d2
                 && ((((d->t3 * (d->df15 + w)) >> 15) * b->kdk3) >> 14) == d->d3;
        }
        if (IK_MEMO && sameA) {                          /* (as if A ran and found its values unchanged: step 5's record) */
            doA = 0;
            if (u & IK_U_HALF) { b->xd[0] = b->xd[1] = b->xd[2] = b->xdf = 0; b->xa = v->ton; b->xv = b->xv >= 2 ? 2 : b->xv + 1; }
        } else b->b_dirty = 1;
        b->a_p = p; b->a_gen = gen; b->a_inc = inc; b->a_q[0] = q[0]; b->a_q[1] = q[3]; b->a_q[2] = q[7];
        b->a_l[0] = l0; b->a_l[1] = l1; b->a_l[2] = l2; b->a_fe = fa;
    }
    {   /* the six-voice gain (ik_mat_build's v6n): part B again when it turns on or off */
        const uint8_t v6 = ik_non >= mt->v6n;
        if (v6 != ik_dwv[vi].v6) { ik_dwv[vi].v6 = v6; b->b_dirty = 1; }
    }
    if (doB) doB = ik_bmemo(b, mt->use, v, q, fe15, all);   /* part B likewise (ik_bmemo) */
    /* (E6 step 5) part A, when it moves, at half rate: on the other blocks (B's phase) the oscillators' increments and
     * FM's index go on along their last change (extrapolated; the shapes, PW and the rest held 2.9 ms); A runs next block */
    if (doA && !sameA && (mt->use & IK_U_HALF) && v->ton > 2 && b->xv >= 2 && ((v->ton + vi) & 1)) {   /* (sameA: held, in both builds) */
        ik_xstep(b);
        if (ik_aok(b)) doB = 1;
        doA = 0; b->a_p = 0;
    }
    int32_t key8, x1, x2, ring8;
    if (doA) {
        /* pitch: R246's increment is the key (with its glide, bend and tuning); the single's offsets on top. The voice
         * runs at 44.1 kHz: C4V is key 60's increment there (twice R246's 88.2 kHz one) */
        uint32_t inc0 = (uint32_t)OP1_PITCH_INC[0];
        if (inc0 < 4096) inc0 = 4096;
        if (inc0 != v->linc) { v->linc = inc0; v->lkey = ik_log2(inc0) - IK_LOG2_C4; }   /* Q16 octaves re key 60 */
        key8 = Q8(60) + (v->lkey * 12 >> 8) + (E(TRANSPOSE) - Q8(64));  /* Q8 semitones */
        int32_t cents1 = 0, cents2 = 0;                                               /* Q4 */
        {
            int32_t d = E(L1_O1) - Q8(64), a = d < 0 ? -d : d;
            cents1 += ((tab8(IK_LFO_CENTS, a > Q8(64) ? Q8(64) : a) * v->lfo[0]) >> 15) * (d < 0 ? -1 : 1);
            d = E(L1_O2) - Q8(64); a = d < 0 ? -d : d;
            cents2 += ((tab8(IK_LFO_CENTS, a > Q8(64) ? Q8(64) : a) * v->lfo[0]) >> 15) * (d < 0 ? -1 : 1);
            int32_t l3 = (tab8(IK_L3_CENTS, E(B_L3_AMT)) * v->lfo[2]) >> 15;
            if (IK_RARE(p[B_L3_FADE])) l3 = ik_l3_fade(l3, v->ton, p[B_L3_FADE]);   /* the fade-in */
            if (p[B_L3_DEST] <= 1) cents1 += l3;
            if (p[B_L3_DEST] == 1 || p[B_L3_DEST] == 2) cents2 += l3;   /* (1.26.0: 1 moves osc 2 too) */
        }
        /* the stretch (cents by key) x the note's tuning step, or 0.19 + its share by the init phase (InfeKt pitch_st);
         * osc 2's detune x the tuning step's factor (0.8 + 0.2 du; 0.8135 + 0.00155 iph) narrowing up the keyboard */
        const int32_t iph = p[B_INIT_PH];
        if (!(IK_MEMO && b->kkey == key8 && b->kdk2)) {  /* (per key) */
            const int32_t kd60 = Q8(60) - key8;                                       /* (60 - key) Q8 */
            b->kkey = key8;
            b->kst = tab8(IK_STRETCH, clampi(key8, 0, Q8(127)));                      /* Q4 */
            b->kdk2 = (int32_t)ik_exp2_inc(16384, kd60 > 0 ? (kd60 * 5131) >> 10 : (kd60 * 5022) >> 10);   /* / 51.1, / 52.2 */
            b->kdk3 = (int32_t)ik_exp2_inc(16384, kd60 > 0 ? (kd60 * 5201) >> 10 : (kd60 * 4937) >> 10);   /* / 50.4, / 53.1 */
        }
        const int32_t stc = iph ? 3 + ((b->kst * iph * 258) >> 15) : (b->kst * v->du) >> 15;
        cents1 += stc; cents2 += stc;
        const int32_t df15 = iph ? 26657 + 51 * iph : 26214 + ((v->du * 6554) >> 15);
        /* the wander (ik_blk_start) on osc 2's detune factor and osc 3's detune; its inputs kept for part A's memo */
        ik_dwv_t *dv = &ik_dwv[vi];
        const int32_t dw = E(O2_DET) < IK_DW_OFF && (b->g2 || b->ring_g || b->g3) ? ik_dw_w[vi != 0] : 0;   /* (only while
                                         * osc 2 or 3 is heard, by part B's last gains: an unheard one costs no part A) */
        dv->t2 = tab8(IK_DET2, E(O2_DET)); dv->df15 = df15;
        dv->t3 = p[B_O3_MODE] >= 2 ? tab8(IK_DET3, E(B_O3_DET)) : 0;
        dv->on = E(O2_DET) < IK_DW_OFF && (dv->t2 || dv->t3);
        const int32_t det2c = ((((dv->t2 * (df15 + dw)) >> 15) * b->kdk2) >> 14);
        dv->d2 = det2c; dv->d3 = (((dv->t3 * (df15 + dw)) >> 15) * b->kdk3) >> 14;   /* (1.26.0: osc 3's detune x the
                                         * tuning step's factor too, as osc 2's: DET3 x (dk + wander)) */
        /* p = 60 + (key - 60) (kf - 64) / 32 + semi (just) + cents: as Q16 octaves re key 60 */
        const int32_t kd = key8 - Q8(60);
        const int32_t o1 = ((kd * (E(O1_KF) - Q8(64))) >> 13) * 21845 >> 10;          /* Q8 semitones -> Q16 octaves */
        const int32_t o1c = ik_ji(clampi(E(O1_SEMI) - Q8(64), -Q8(48), Q8(48))) + cents1;
        const int32_t o2 = ((kd * (E(O2_KF) - Q8(64))) >> 13) * 21845 >> 10;
        const int32_t o2c = ik_ji(clampi(E(O2_SEMI) - Q8(64) + semi2_off, -Q8(48), Q8(48))) + cents2 + det2c
                          + ((tab8(IK_O2FEP, E(O2_FENV_PITCH)) * fe15 >> 15) * 100 * 16 >> 8);
        x1 = o1 + c2oct(o1c); x2 = o2 + c2oct(o2c);                    /* Q16 octaves re key 60 */
        const uint32_t inc1 = exp2_m(&b->e1, C4V, x1), inc2 = exp2_m(&b->e2, C4V, x2);

        /* shapes, PW, FM */
        int32_t shape1 = E(O1_SHAPE) + shape_off + (((E(B_V_O1SH) - Q8(64)) * v->velq) >> 15);
        int32_t shape2 = E(O2_SHAPE) + shape_off + (((E(B_V_O2SH) - Q8(64)) * v->velq) >> 15);
        b->sh105 = shape1 >= Q8(105);
        {
            const int32_t d = E(L2_SHAPEAMT) - Q8(64);
            shape1 += (d * v->lfo[1]) >> 15; shape2 += (d * v->lfo[1]) >> 15;
        }
        const int32_t vpw = ((((E(B_V_PW) - Q8(64)) * 16644) >> 14) * v->vm1q) >> 14;
        const int32_t lpw = ((E(L1_PW) - Q8(64)) * v->lfo[0]) >> 14;
        /* the waves with the matrix's offsets (InfeKt wave_of): 0 sine, 1 triangle, 2..63 tables; 64 (osc 1's narrow
         * pulse, not ported) and out of range the sine */
        const int wv1 = (E(O1_WAVE) + 128) >> 8, wv2 = (E(O2_WAVE) + 128) >> 8;
        osc_set(&b->o1, shape1, E(O1_PW) + lpw + vpw + pw_off, wv1 > 63 || wv1 < 0 ? 0 : wv1, inc1);
        osc_set(&b->o2, shape2, E(O2_PW) + lpw + vpw + pw_off, wv2 > 63 || wv2 < 0 ? 0 : wv2, inc2);
        int32_t fm8 = E(O2_FM), fms = 16384;                /* (fms: red's left half on LFO 2's and velocity's FM) */
        int32_t det_ex = 0;
        ring8 = E(RING_VOL);
        if (ik_t < 0) {                                       /* red's left half: FM, detune and ring towards none */
            const int32_t s = 16384 + ik_t;
            fm8 = (fm8 * s) >> 14; ring8 = (ring8 * s) >> 14; det_ex = 0; fms = s;
        } else {                                              /* the right half: FM up, then detune, then the ring */
            fm8 += (ik_t * 3 > 16384 ? 16384 : ik_t * 3) * 96 >> 6;
            det_ex = ik_t > 5461 ? ((ik_t - 5461) * 3 > 16384 ? 16384 : (ik_t - 5461) * 3) * 48 >> 6 : 0;
            ring8 += ik_t > 10923 ? (ik_t - 10923) * 3 * 96 >> 6 : 0;
        }
        b->o2.inc = det_ex ? exp2_m(&b->edet, b->o2.base, (det_ex * 218) >> 10) : b->o2.base;   /* cents Q8 -> Q16 octaves */
        fm8 = clampi(fm8, 0, Q8(127));
        /* the FM mode byte: 0-4 as such, 5-12 as 4, 13-127 as 0 (1.26.0; until then every value above 4 was 4) */
        b->fm_mode = p[B_FM_MODE] > 12 ? 0 : p[B_FM_MODE] > 4 ? 4 : p[B_FM_MODE];
        if (b->fm_mode > 3) b->fm_i = tab8w(IK_FM_I4, fm8);   /* (mode 4: the amount alone) */
        else {
            /* the index a sum of indices, each source's own law (1.26.0, InfeKt's fm_law): the amount (FM_IA), the
             * filter envelope (FM_IB, amounts 64-127), LFO 2 x FM_IB(|B 87 - 64|) / 2 and velocity / 127 x FM_IB(|B 178 -
             * 64|), each signed by its byte; a sum below 0 is 0, above 32 is 32. Until 1.26.0 LFO 2 and velocity moved
             * the amount (in amount steps, before FM_IA) */
            const int32_t fb = clampi(E(O2_FENV_FM), Q8(64), Q8(127)) - Q8(64);
            const int32_t i = fb >> 8 >= 63 ? 63 : fb >> 8;
            int32_t x = tab8w(IK_FM_IA, fm8) + ((IK_FM_IB[i] * (fe15 >> 2)) >> 13);
            const int32_t dl = E(L2_FM) - Q8(64), dv = E(B_V_FM) - Q8(64);
            if (IK_RARE(dl || dv)) {
                int32_t y = 0;
                if (dl) { const int32_t a = ik_fmib(dl < 0 ? -dl : dl), t = (a * (v->lfo[1] >> 2)) >> 14; y += dl < 0 ? -t : t; }
                if (dv) { const int32_t a = ik_fmib(dv < 0 ? -dv : dv), t = (a * (v->velq >> 3)) >> 13; y += dv < 0 ? -t : t; }
                x += ((y >> 2) * fms) >> 12;
                if (x < 0) x = 0;
            }
            b->fm_i = x < (32 << 12) ? x : 32 << 12;
        }
        b->fm_saw = clampi(shape1, 0, Q8(127)) >= Q8(64);  /* FM mode 2's modulator: osc 1's wave, or a saw from 64 on */
        b->sync = p[O2_SYNC] != 0;

        /* osc 3: modes 1 (a second osc 2, detune mirrored), 2 saw, 3 pulse, 4 sine, 5 triangle, 6..67 waves 2..63 */
        b->o3_on = p[B_O3_MODE] != 0;
        if (IK_RARE(b->o3_on))
            ik_o3_set(b, p[B_O3_MODE], shape2, E(O2_PW) + lpw + vpw, wv2 > 63 || wv2 < 0 ? 0 : wv2, inc2, det2c,
                      E(B_O3_SEMI), dv->d3 - stc, kd);

        b->key8 = key8; b->x1 = x1; b->x2 = x2; b->ring8 = ring8;
        if (ik_aok(b)) doB = 1;
        if (mt->use & IK_U_HALF) ik_xrec(b, v->ton);   /* (step 5) */
        else if (v->ton == 1) b->xv = 0;
    } else { key8 = b->key8; x1 = b->x1; x2 = b->x2; ring8 = b->ring8; }
    if (doB) {
        /* the mix: balance x osc volume x the high keys' level; sub, noise and ring by the ring's law */
        {
            const int32_t ovol8 = clampi(E(OSC_VOL) + drive_off, 0, Q8(127));
            int32_t ov = tab8(IK_OSCVOL, ovol8);                                        /* Q14 */
            if (ik_dwv[vi].v6) ov = (ov * 17456) >> 14;  /* the six-voice gain: x 1.0654 (+0.55 dB) */
            int32_t hg1 = 16384, hg2 = 16384;
            {
                const int32_t s1 = Q8(60) + (x1 * 12 >> 8) - Q8(96), s2 = Q8(60) + (x2 * 12 >> 8) - Q8(96);
                if (s1 > 0) { const int32_t i = s1 >> 8 >= 47 ? 47 : s1 >> 8; hg1 = IK_HIGAIN[i] + (((IK_HIGAIN[i + 1] - IK_HIGAIN[i]) * (s1 & 255)) >> 8); }
                if (s2 > 0) { const int32_t i = s2 >> 8 >= 47 ? 47 : s2 >> 8; hg2 = IK_HIGAIN[i] + (((IK_HIGAIN[i + 1] - IK_HIGAIN[i]) * (s2 & 255)) >> 8); }
            }
            const int32_t bal = clampi(E(OSC_BAL), 0, Q8(127));
            b->g1 = (((tab8(IK_BAL1, bal) * ov) >> 14) * hg1) >> 14;
            b->g2 = (((tab8(IK_BAL2, bal) * ov) >> 14) * hg2) >> 14;
            b->g1 = b->g1 > 32767 ? 32767 : b->g1; b->g2 = b->g2 > 32767 ? 32767 : b->g2;   /* (the passes' 16-bit gains) */
            b->g3 = 0;
            if (IK_RARE(p[B_O3_MODE] == 1)) { b->g3 = (b->g2 * 17531) >> 14; if (b->g3 > 32767) b->g3 = 32767; }   /* x 1.07 */
            else if (IK_RARE(p[B_O3_MODE] >= 2)) {
                const int32_t v15 = clampi(E(B_O3_VOL), 0, Q8(127)), vv = v15 + (v15 >> 7);   /* vol / 127, Q15 */
                const int32_t o3g = p[B_O3_MODE] == 5 ? (IK_O3_G * 3351) >> 12 : IK_O3_G;     /* Q12 */
                b->g3 = (((vv * o3g) >> 15) * ov) >> 12;
            }
            {   /* the start transient's size (InfeKt blk_cache / voice_block): the punch (B 36: 0 none, 32 / 64 / 96 at
                 * 0.139 / 0.33 / 0.58 of 127, linear between) x the osc volume's level (not the balance) x CLK_K (-0.215) */
                static const int16_t PKQ[5] = { 0, 4555, 10813, 19005, 32767 };   /* Q15 */
                const int32_t pu = p[B_PUNCH] > 127 ? 127 * 4 : p[B_PUNCH] * 4, ip = pu >= 508 ? 3 : (pu * 517) >> 16;   /* (pu / 127, exact) */
                const int32_t pk = PKQ[ip] + (((PKQ[ip + 1] - PKQ[ip]) * (((pu - ip * 127) * 129) >> 7)) >> 7);   /* (/ 127 within 0.1 %) */
                b->clkg = -((((pk * ov) >> 15) * 14090) >> 14);                       /* x 0.86 = 4 x 0.215: Q16 */
            }
            b->sub_g = (((tab8(IK_RINGN, clampi(E(SUB_VOL) + sub_off, 0, Q8(127))) * IK_SUB_G) >> 15) * ov) >> 15;   /* Q14 */
            b->sub_tri = p[SUB_SHAPE] != 0;
            /* the shape's level at a unit fundamental (InfeKt sy_voice.c): the square's height pi / 4, the triangle's
             * pi^2 / 8 (x SUB_TRI_G in the pass) */
            b->sub_g = b->sub_tri ? (b->sub_g * 20214) >> 14 : (b->sub_g * 25736) >> 15;
            b->sub_inc = b->o1.inc >> 1;
            b->ring_g = (tab8(IK_RINGN, clampi(ring8, 0, Q8(127))) * (IK_RING_G127 >> 4)) >> 17;     /* Q14 */
            /* the noise: the same in-band level at 44.1 kHz as InfeKt's white noise at 88.2 kHz: x 1 / sqrt 2 */
            b->noise_g = (((tab8(IK_RINGN, clampi(E(NOISE_VOL) + noise_off, 0, Q8(127))) * IK_NOISE_G) >> 16) * 23170) >> 15;   /* Q14 */
            const int nc = p[NOISE_COL];
            b->n_mode = IK_NMODE[nc]; b->n_a = IK_NLPA[nc]; b->n_b = IK_NLPB[nc]; b->n_hp = IK_NHPA[nc]; b->n_gain = IK_NGAIN[nc];
        }

        /* the drive: the osc volume above 64 (Q8, 0..63; white's top on it) */
        const int32_t dvq = clampi(E(OSC_VOL) + drive_off - Q8(64), 0, Q8(63));
        /* the filters: cutoff in steps (base + envelope + keyfollow + LFO 2 + matrix + green) */
        {
            const int32_t vel = v->vel;
            int32_t vd = E(B_V_FE1) - Q8(64);
            const int32_t sv = v->vm1q;                                                   /* Q15 */
            int32_t vx = (vd * 130) >> 6;                                                 /* x 128 / 63 */
            int32_t velf = vd >= 0 ? 32768 - (vx - ((vx * sv) >> 15)) : 32768 + ((vx * sv) >> 15);
            int32_t fa1 = clampi(E(FENV1) + fenv_off, 0, Q8(127)), fa2 = clampi(E(FENV2) + fenv_off, 0, Q8(127));
            const int32_t fe1 = ((((tab8(IK_FENVG, fa1) * fe15) >> 15) * (velf >> 1)) >> 14) * (p[B_FPOL1] ? 1 : -1);
            const int32_t kt = key8 - Q8(p[B_FBASE]);
            int32_t c1 = E(CUT1) + cut_off + fe1 + ((((E(FKF1) - Q8(64)) * kt) >> 12) * 1101 >> 12);
            int32_t d = E(L2_CUT1) - Q8(64);
            c1 += ((((d * (d < 0 ? -d : d)) >> 10) * 4161) >> 16) * v->lfo[1] >> 15;
            vd = E(B_V_FE2) - Q8(64);
            vx = (vd * 130) >> 6;
            const int32_t vf2 = vd >= 0 ? 32768 - (vx - ((vx * sv) >> 15)) : 32768 + ((vx * sv) >> 15);
            int32_t c2;
            if (IK_RARE(p[B_LINK])) {
                const int32_t dd = E(CUT2) - Q8(64), a = dd < 0 ? -dd : dd;
                int32_t r = a <= Q8(16) ? a >> 1 : a <= Q8(32) ? Q8(8) + (3 * (a - Q8(16)) >> 1) : a <= Q8(48) ? Q8(32) + 2 * (a - Q8(32)) : Q8(64) + 4 * (a - Q8(48));
                c2 = Q8(p[CUT1]) + m[CUT1] + cut_off + (dd < 0 ? -r : r);
            } else c2 = E(CUT2) + cut_off;
            c2 += ((((tab8(IK_FENVG, fa2) * fe15) >> 15) * (vf2 >> 1)) >> 14) * (p[B_FPOL2] ? 1 : -1);
            c2 += (((E(FKF2) - Q8(64)) * kt) >> 12) * 1101 >> 12;
            d = E(L2_CUT2) - Q8(64);
            c2 += ((((d * (d < 0 ? -d : d)) >> 10) * 4161) >> 16) * v->lfo[1] >> 15;

            int route = p[ROUTE] > 3 ? 0 : p[ROUTE], m1 = p[F1_MODE] > 7 ? 7 : p[F1_MODE],   /* (1.26.0: above 7 is 7, was mod 8) */
                m2 = p[F2_MODE] > 3 ? 3 : p[F2_MODE];
            if (r6) { route = (r6 - 1) >> 2; m1 = (r6 - 1) & 3; }                        /* green's page 2 */
            b->route = route; b->m1 = m1; b->m2 = m2;
            const int32_t r1 = clampi(E(RESO1) + res_off + ((E(L1_RESO) - Q8(64)) * v->lfo[0] >> 16)
                                      + ((((E(B_V_RES1) - Q8(64)) * 16644) >> 14) * v->vm1q >> 14), 0, Q8(127));
            const int32_t r2 = clampi(E(RESO2) + res_off + ((((E(B_V_RES2) - Q8(64)) * 16644) >> 14) * v->vm1q >> 14), 0, Q8(127));
            (void)vel;
            const int mm1 = m1 > 3 ? 0 : m1, ana = m1 == 5 || m1 == 7;
            b->ana = ana;
            /* the balance (BAL_LAW) */
            const int32_t fb = clampi(E(FBAL), 0, Q8(127)), pp = ik_bal_p(fb);
            if (route <= 1) {
                if (fb <= Q8(64)) { b->ba = pp; b->bb = 16384 - pp; b->bc = 0; } else { b->ba = 0; b->bb = 16384; b->bc = pp; }
            } else {
                const int32_t gs = route == 3 ? 41337 : 16384;                     /* 2.523, Q14 */
                b->bc = 16384;
                if (fb <= Q8(64)) { b->ba = (gs * (8192 + ((3393 * pp) >> 14))) >> 14; b->bb = (gs * ((16384 - pp) >> 1)) >> 14; }
                else { b->ba = (gs * ((16384 - pp) >> 1)) >> 14; b->bb = (gs * (8192 + ((3393 * pp) >> 14))) >> 14; }
            }
            b->f2on = b->bb != 0;
            /* the saturation stage (types 1-5; 6.. bypassed in E1); its drive: the osc volume above 64 */
            int st = p[SAT_TYPE] > 14 ? 0 : p[SAT_TYPE];
            if (!st && drive_off) st = 1;                    /* white's top drives the first curve when the single has none */
            if (m1 == 5 || m1 == 7) st = 0;                  /* the analog modes bypass the stage (InfeKt) */
            b->sat = st;
            /* (E7 step 2) the rate: 22.05 kHz while every filter heard is a low or band pass under 3 kHz (back over 3.6),
             * with no ring, noise, saturation 6.. or analog mode, and part A's side (b->aok: no FM or sync, the
             * oscillators under 1 kHz) */
            const int half = ik_half(b, m1 | m2 << 4 | st << 8, c1, c2);
            b->f1g = 16384; b->f1x = 0;
            if (IK_RARE(ana)) {                              /* the ladder (and filter 2 a plain SVF beside it) */
                if (!(IK_MEMO && b->klad[0] == c1 && b->klad[1] == r1 && b->klad[2] == dvq && b->klad[3] == m1)) {
                    b->klad[0] = c1; b->klad[1] = r1; b->klad[2] = dvq; b->klad[3] = m1;
                    ik_lad_set(&b->lad, c1, r1, dvq, m1);
                }
            } else if (IK_RARE(m1 == 4 || m1 == 6)) {
                ik_f46_set(b, m1, route, dvq);
            } else if (!(IK_MEMO && b->kf1[0] == c1 && b->kf1[1] == r1 && b->kf1[2] == mm1 && b->kf1[3] == 1 + (route == 1) + 4 * half)) {
                b->kf1[0] = c1; b->kf1[1] = r1; b->kf1[2] = mm1; b->kf1[3] = 1 + (route == 1) + 4 * half;
                if (!ik_fc_get(0, &b->f1, b->kf1, 4)) {     /* (E7 step 6: another voice's, struck in the same chord) */
                    const int32_t k1 = route == 1 ? tab8(IK_K6, r1) : ik_filt_k(c1, r1);
                    const int32_t g1c = ik_cut_g(c1);
                    const int32_t bp1 = mm1 != 2 ? 0 : route == 1 ? (tab8(IK_BP, r1) * IK_BP6[(r1 + 128) >> 8]) >> 14 : tab8(IK_BP, r1);
                    /* (serial 6's band pass: x IK_BP6 on each stage, 1.26.0; it was 1.7-2 dB weak under 20, up to 11.6 dB
                     * loud at 68-110) */
                    svf_set(&b->f1, half ? ik_g22(g1c) : g1c, k1, mm1 == 3 ? 16384 : tab8(IK_PG, r1), mm1 == 2 ? bp1 : -k1, mm1);
                    ik_fc_put(0, &b->f1, b->kf1, 4);
                }
            }
            if (!(IK_MEMO && b->kf2[0] == c2 && b->kf2[1] == r2 && b->kf2[2] == m2 + 1 + 8 * ana + 16 * half)) {
                b->kf2[0] = c2; b->kf2[1] = r2; b->kf2[2] = m2 + 1 + 8 * ana + 16 * half;
                if (ik_fc_get(1, &b->f2, b->kf2, 3)) {
                } else if (IK_RARE(ana)) {                          /* no passband loss, its own damping per resonance */
                    const int32_t k2 = tab8(IK_LAD_K2, r2);
                    svf_set(&b->f2, ik_cut_g(c2), k2, 16384, m2 == 2 ? tab8(IK_LAD_BP2, r2) : -k2, m2);
                } else {
                    const int32_t k2 = ik_filt_k(c2, r2);
                    const int32_t g2c = ik_cut_g(c2);
                    svf_set(&b->f2, half ? ik_g22(g2c) : g2c, k2, m2 == 3 ? 16384 : tab8(IK_PG, r2), m2 == 2 ? tab8(IK_BP, r2) : -k2, m2);
                }
                ik_fc_put(1, &b->f2, b->kf2, 3);
            }
            b->two = !ana && (route == 1 || m1 == 7);
            const int32_t dv = dvq;
            if (IK_RARE(st >= 6)) sat614_set(b, st, (dv + 128) >> 8, key8);
            b->satd = d63(dv * 8);                           /* Q8 row 0..8 */
            const int32_t di = dv >> 8 > 62 ? 62 : dv >> 8;
            b->sat5g = IK_SAT5_G[di] + (((IK_SAT5_G[di + 1] - IK_SAT5_G[di]) * (dv & 255)) >> 8);
            b->sat5b = IK_SAT5_B[di] + (((IK_SAT5_B[di + 1] - IK_SAT5_B[di]) * (dv & 255)) >> 8);
        }

        /* amp: envelope x velocity x volume x LFO 1's gain; mono: the pan law's two sides summed, halved */
        {
            const int32_t va = E(B_V_AMP);
            int32_t ev = Q8(127);
            if (IK_RARE(va > Q8(64))) ev = Q8(127) - ((((127 - v->vel) * (va - Q8(64))) >> 4) * 1040 >> 12);
            else if (IK_RARE(va < Q8(64))) { ev = Q8(127) - (((v->vel - 1) * (Q8(64) - va)) >> 6); if (ev < 1382) ev = 1382; }
            int32_t g = va != Q8(64) ? tab8(IK_VELAMP, ev) : 16384;                    /* Q14 */
            int32_t d = E(L1_FGAIN) - Q8(64);
            if (IK_RARE(d)) {                                /* LFO 1 on the gain: a tremolo between two plateaus */
                /* (envelope mode: the one cycle, 0 .. 32767 here (InfeKt's 0 .. 2), read bipolar, its end at the low
                 * plateau: 1.26.0's lfo1 - 1. Until 2026-12-17 the unipolar value read as such) */
                const int32_t l1 = p[L1_ENV] ? 2 * v->lfo[0] - 32767 : v->lfo[0];
                const int32_t ad = (d < 0 ? -d : d) >> 8, u = d > 0 ? l1 : -l1;
                const int32_t lo = ad <= 16 ? (int32_t)(IK_EXP2[256 - ad * 16] >> 16) : (12288 - (ad << 8)) ;   /* Q14 */
                const int32_t hi = 16384 - ad * 120;          /* ~ -2.1 dB at 16 .. -3.9 at 63 */
                int32_t fg = hi + (((lo - hi) * (32767 - u)) >> 16);
                g = (g * clampi(fg, 0, 16384)) >> 14;
            }
            /* the pan law (1.26.0 PAN_SYM): symmetric about 64, 127 as 128 (silent left); until 2026-12-17 the right half
             * over 63 steps */
            int32_t pan = E(PAN);
            const int32_t dp = E(L2_PAN) - Q8(64);
            if (IK_RARE(dp)) pan += ik_pan_lfo(dp, p[L2_ENV] ? 2 * v->lfo[1] : v->lfo[1]);   /* LFO 2 on the pan (A 90) */
            pan = clampi(pan, 0, Q8(127));
            pan += pan > Q8(126) ? pan - Q8(126) : 0;
            int32_t pl = ik_panq(pan), pr = ik_panq(Q8(128) - pan);
            if (IK_RARE(b->route == 3 && pan != Q8(64))) {
                /* the split's pan (1.26.0 SPLIT_PAN): each side a mono signal panned on its own, filter 1's to 2P - 128,
                 * filter 2's to 2P (P the pan, 127 as 128; the spread T 64: the init's 127, not stored). In mono, each
                 * side x its position's l + r (1 at 0 or 128, 1.262 at 64), against the plain split's 1: on ba and bb
                 * scaled by the larger, which goes into the amp (ba, bb stay under 2^15 for the kernel) */
                const int32_t q0 = clampi(2 * pan - Q8(128), 0, Q8(128)), q1 = clampi(2 * pan, 0, Q8(128));
                const int32_t m0 = ik_panq(q0) + ik_panq(Q8(128) - q0), m1 = ik_panq(q1) + ik_panq(Q8(128) - q1);
                const int32_t mx = m0 > m1 ? m0 : m1;   /* Q14, 16384 .. 20676 */
                b->ba = b->ba * m0 / mx;            /* (< 29229 x 20676: 32 bits; once a part B) */
                b->bb = b->bb * m1 / mx;
                pl = pr = (10338 * mx) >> 14;
            }
            /* 1 / 0.86 (the part's route), the patch volume (Q14), (L + R) / 2, the output gain: Q14 */
            const int32_t pg = tab8(IK_PATCHG, clampi(E(PATCH_VOL), 0, Q8(127)));   /* (the matrix's VOLUME too, by the same
                                         * law: 1.26.0; until 2026-12-17 the matrix's volume was left out) */
            /* the split (route 3) is stereo in InfeKt: filter 1's side on the left, filter 2's on the right, so its
             * (L + R) / 2 has each side at half; INFEKT's mono summed both at full, +6.07 dB on every split oracle case
             * until 2026-12-17 (owner: fix it) */
            const int32_t mono = (pl + pr) >> (b->route == 3 ? 2 : 1);
            int32_t a = (g * mono) >> 14;
            a = (a * pg) >> 14; a = (a * 19051) >> 14; a = (a * IK_OUT_G) >> (14 - IK_LIFT);   /* (<= 19051 x 30800: no overflow) */
            b->ampa = a > 262143 ? 262143 : a;               /* Q14, < 16 (amp Q25 < 2^29: bmul's and the kernel's range) */
        }
    }
    b->amp = bmul((uint32_t)v->ae, (uint32_t)b->ampa, 19);     /* Q30 x Q14 >> 19: Q25 (< 16) */
    for (int i = 0; i < nt; i++) m[ik_mt[i]] = 0;
#undef E
}

/* (E7 step 4) the 88.2 kHz interpolator's taps: a 6-tap half-band (Lagrange: 3, -25, 150 / 256), Q15. R246's 2:1
 * decimator right after weighs the odd samples 0.5 (its own 64-tap half-band takes the even ones): against VAPORA's 8
 * taps (HB0..HB3, still the 22.05 kHz path's) the decimated output's third-octave bands move under 0.4 dB below
 * 15 kHz, 1.0 dB at 20 kHz */
#define HC1 384
#define HC2 (-3200)
#define HC3 19200
/* the 2x interpolator's half-band taps (VAPORA's): the odd outputs between the 44.1 kHz samples, Q15 */
#define HB0 (-109)
#define HB1 1127
#define HB2 (-4523)
#define HB3 19889

static inline int32_t sat16(int32_t x) { return x < -32768 ? -32768 : x > 32767 ? 32767 : x; }
/* amp and the 2x interpolator: h[IK_HH + i] = the amp's ramp (Q25 from g0, + dg a sample) x the filters' output
 * (y >> 6 to 16 bits), saturated; out[2i] = h[i + 3], out[2i + 1] = the half-band over h[i + 1 .. i + 6] (E7: 6 taps;
 * 3.5 samples late, and IK_HE more since E7: h[0 .. IK_HH - 1] is the history). -> the block's peak |h| */
/* (E7 step 4) the amp's ramp normalised once a call: an = amp << e, e = the redundant sign bits of the ramp's larger
 * end (SIGNBITS), o = (((an >> 16) x sat16(y >> 6)) << (8 - e), saturated) >> 16: one 16 x 16 product a sample
 * instead of K1's two (E6: sat16(K1(amp, sat16(y >> 6)) >> 8); the ramp's low bits dropped: within 1 LSB) */
typedef struct { int32_t an, dn, sh; } ik_amp_t;
static inline int ik_sbits(int32_t m) { int e = 0; if (m <= 0) return 31; while (!(m & 0x40000000)) { m <<= 1; e++; } return e; }
static inline void amp_norm(ik_amp_t *a, int32_t amp, int32_t dg, int sh)   /* sh: log2 of the call's samples */
{
    const int32_t end = amp + SL(dg, sh), ae = end < 0 ? -end : end, m = amp > ae ? amp : ae;   /* (amp >= 0; the floor of dg
                                                          * can take the ramp's end a little under 0) */
    const int e = ik_sbits(m);
    a->an = SL(amp, e); a->dn = SL(dg, e); a->sh = 8 - e;
}
static inline int32_t ash_s(int32_t p, int32_t sh)          /* ASHIFT p BY sh (S): saturated left, arithmetic right */
{
    const int32_t lo = (int32_t)0x80000000 >> (sh > 0 ? sh : 0);
    return sh >= 0 ? (p > (0x7FFFFFFF >> sh) ? 0x7FFFFFFF : p < lo ? (int32_t)0x80000000 : SL(p, sh)) : p >> -sh;
}
static inline int32_t amp_p(ik_amp_t *a, int32_t y)        /* the product (the soft clip keeps it in y) */
{
    a->an += a->dn;
    return (a->an >> 16) * sat16(y >> 6);
}
static inline int32_t amp_o(ik_amp_t *a, int32_t p) { return ash_s(p, a->sh) >> 16; }
/* The soft clip at the voice output (2026-11-24, owner: "soft clip, keep +12"; folded into the amp kernels 2026-11-24):
 * the curve on the amp's unsaturated sample o = ASHIFT(p, sh - 2) (S) >> 14 (p the product, sh = a->sh: o is amp_o's
 * value before its saturation, clamped to +-IK_SC_LIM by the shift's), from ik_sc_t (infekt_clip.h, gen_kern.py):
 * identity up to the knee (-6.02 dBFS: bit for bit amp_o there), above it IK_SC_KNEE + S tanh((|o| - knee) / S) to
 * the ceiling, 256 segments interpolated. A call whose peak (amp_o's) passes the knee rewrites its samples with it;
 * t = 0 (IK_LIFT 0: test/oracle.py's level) leaves them as amp_o made them. */
static inline int32_t ik_sc1(int32_t p, int32_t sh, const int32_t *t)
{
    const int32_t u = (ash_s(p, sh - 2) >> 14) + IK_SC_LIM;    /* 0 .. 2 IK_SC_LIM - 1 */
    const int32_t w = t[u >> 10];
    return ((int32_t)(int16_t)w * 1024 + (w >> 16) * (u & 1023)) >> 10;
}
static inline void hb_c(const int16_t *h, int16_t *out)
{
    for (int i = 0; i < NS; i++) {
        const int16_t *w = h + i;
        out[2 * i] = w[3];
        out[2 * i + 1] = (int16_t)sat16((HC1 * (w[1] + w[6]) + HC2 * (w[2] + w[5]) + HC3 * (w[3] + w[4])) >> 15);
    }
}
/* (E7 step 2) the 22.05 kHz path's 2x interpolator: h[m], m = 8, 10 .. 70, between the 22.05 kHz samples at the odd
 * indices around it (VAPORA's half-band at stride 2); x = h + m - 7. up_c2: the same from the samples in a row (xb) */
static inline int16_t up_c(const int16_t *x)
{
    return (int16_t)sat16((HB0 * (x[0] + x[14]) + HB1 * (x[2] + x[12]) + HB2 * (x[4] + x[10]) + HB3 * (x[6] + x[8])) >> 15);
}
static inline int16_t up_c2(const int16_t *x)
{
    return (int16_t)sat16((HB0 * (x[0] + x[7]) + HB1 * (x[1] + x[6]) + HB2 * (x[2] + x[5]) + HB3 * (x[3] + x[4])) >> 15);
}
#if !defined(__bfin__) || defined(IK_C_LOOP)
/* the amp over n samples into h[d], h[d + s] ..; the products into y. -> the peak (amp_o's) */
static int32_t amp_c(int32_t *y, int16_t *h, int n, int s, ik_amp_t *A, const int32_t *t)
{
    int32_t peak = 0;
    for (int i = 0; i < n; i++) {
        const int32_t p = amp_p(A, y[i]), o = amp_o(A, p);
        h[s * i] = (int16_t)o;
        y[i] = p;
        const int32_t a = o < 0 ? -o : o;
        if (a > peak) peak = a;
    }
    if (t && peak > IK_SC_KNEE)
        for (int i = 0; i < n; i++) h[s * i] = (int16_t)ik_sc1(y[i], A->sh, t);
    return peak > 32767 ? 32767 : peak;
}
static int32_t amp_hb(int32_t *y, int16_t *h, int16_t *out, int32_t amp, int32_t dg, const int32_t *t)
{
    ik_amp_t A; amp_norm(&A, amp, dg, 6);
    const int32_t peak = amp_c(y, h + IK_HH, NS, 1, &A, t);
    hb_c(h, out);
    return peak;
}
/* (E7 step 2) the 22.05 kHz path: the amp over NS / 2 samples into the odd indices h[IK_HH + 1 + 2j] (their 44.1 kHz
 * times) and in a row into xb = h + IK_XB (xb[k] = h[1 + 2k], the history's seven first), the interpolator into the
 * even indices 8 .. 70 (72 .. 76 wait for the next call's samples), then hb_c */
static int32_t amp_up(int32_t *y, int16_t *h, int16_t *out, int32_t amp, int32_t dg, const int32_t *t)
{
    int16_t *xb = h + IK_XB;
    for (int k = 0; k < 7; k++) xb[k] = h[1 + 2 * k];
    ik_amp_t A; amp_norm(&A, amp, dg, 5);
    const int32_t peak = amp_c(y, h + IK_HH + 1, NS / 2, 2, &A, t);
    for (int j = 0; j < NS / 2; j++) xb[7 + j] = h[IK_HH + 1 + 2 * j];
    for (int j = 0; j < NS / 2; j++) h[8 + 2 * j] = up_c2(xb + j);
    hb_c(h, out);
    return peak;
}
#else
int32_t ik_amp_hb(int32_t *y, int16_t *h, int16_t *out, int32_t amp, int32_t dg, const int32_t *t);   /* infekt_dsp.S */
int32_t ik_amp_up(int32_t *y, int16_t *h, int16_t *out, int32_t amp, int32_t dg, const int32_t *t);
#define amp_hb ik_amp_hb
#define amp_up ik_amp_up
#endif
/* (E7 step 2) the first 44.1 kHz block after 22.05 kHz ones: h[8], h[10], h[12] (the last 22.05 kHz call left them
 * for its next call's samples) from this call's 44.1 kHz samples at the odd indices, between amp and hb */
#if !defined(__bfin__) || defined(IK_C_LOOP)
static int32_t amp_k(int32_t *y, int16_t *h, int32_t amp, int32_t dg, const int32_t *t)
{
    ik_amp_t A; amp_norm(&A, amp, dg, 6);
    return amp_c(y, h + IK_HH, NS, 1, &A, t);
}
#define hb_k hb_c
#else
int32_t ik_amp_k(int32_t *y, int16_t *h, int32_t amp, int32_t dg, const int32_t *t);   /* infekt_dsp.S */
void ik_hb_k(const int16_t *h, int16_t *out);
#define amp_k ik_amp_k
#define hb_k ik_hb_k
#endif
static IK_COLD int32_t amp_hb_sw(int32_t *y, int16_t *h, int16_t *out, int32_t amp, int32_t dg,
                                                    const int32_t *t)
{
    const int32_t peak = amp_k(y, h, amp, dg, t);
    for (int m = 8; m <= 12; m += 2) h[m] = up_c(h + m - 7);
    hb_k(h, out);
    return peak;
}
#ifdef IK_AMP_TEST
/* (kern_check.py, kern_guest.c's soft clip scenarios) the three amp paths: 0 amp_hb, 1 amp_up, 2 amp_hb_sw */
int32_t ik_amp_test(int path, int32_t *y, int16_t *h, int16_t *out, int32_t amp, int32_t dg, int clip)
{
    const int32_t *t = clip ? ik_sc_t : 0;
    return path == 1 ? amp_up(y, h, out, amp, dg, t) : path == 2 ? amp_hb_sw(y, h, out, amp, dg, t) : amp_hb(y, h, out, amp, dg, t);
}
#endif

/* the start transient (InfeKt-FM1 sy_voice.c, the punch; 2026-11-24): IK_CLK x clkg added to the oscillators' mix
 * (before the noise and filter 1; the split's osc 1 side), read at (f1 / 27.5)^1.3 x 46875 / 44100 table values a
 * sample (f1: osc 1's pitch this block), interpolated; its sign the mix's at the note's first nonzero sample, turned
 * over with an init phase and osc 1's shape from 105 (flip). Only while it runs: a note's first 1..11 calls. */
#define IK_CLK_LC 212992                 /* log2(261.63 / 27.5): key 60 (x1's 0) re 27.5 Hz, Q16 octaves */
#define IK_CLK_FS 5770                   /* log2(46875 / 44100), Q16 octaves */
static __attribute__((noinline)) void click_pass(ik_voice_t *v, const ik_blk_t *b, int32_t *xo, int flip)
{
    const int32_t lg = b->x1 + IK_CLK_LC;                /* log2(f1 / 27.5), Q16 (x1: osc 1's pitch re key 60, part A's) */
    uint32_t r = ik_exp2_inc(65536, lg + m16(lg * 3, 6554, 16) + IK_CLK_FS);   /* table values a sample, Q16 */
    if (r > (1u << 26)) r = 1u << 26;                    /* (the whole table in a sample: t stays far from overflow) */
    const int n = ik_ns;                                 /* (E7: NS / 2 at 22.05 kHz, twice the step) */
    if (n != NS) r <<= 1;
    if (!v->csg) {                                       /* the sign at the transient's first sample (the plain path's) */
        int32_t x0 = 0;
        for (int i = 0; i < n && !x0; i++) if (xo[i] > 1 || xo[i] < -1) x0 = xo[i];
        v->csg = (int8_t)((x0 < 0) ^ flip ? -1 : 1);
    }
    const int32_t g = v->csg < 0 ? -b->clkg : b->clkg;   /* Q16 of a unit wave */
    int32_t t = v->clk;
    for (int i = 0; i < n && t < ((IK_CLK_N - 1) << 16); i++) {
        const int32_t q = t >> 16, c = IK_CLK[q] + (((IK_CLK[q + 1] - IK_CLK[q]) * ((t & 0xFFFF) >> 1)) >> 15);   /* Q12 */
        xo[i] += (g * c) >> 8;                           /* Q16 x Q12 >> 8: the mix's Q20 */
        t += (int32_t)r;
    }
    v->clk = t;
}

/* the mix by the balance and the ring (osc 1 x osc 2, each by its shape's ring factor, Q13, x the ring's gain), from
 * the oscillators at unity: g = { g1 | g2 << 16, r1 | r2 << 16, rg }. E6: 16 x 16 products on the oscillators taken to
 * 16 bits (T = sat16(t >> 6), Q14 +-2): xo = (((T1 g1 + T2 g2) >> 5) + ring) >> 3, ring = ((a c) >> 17) rg, a =
 * sat16((T1 r1) >> 11), c likewise; the split (xs: osc 2's side) xo = (((T1 g1) >> 5) + ring) >> 3, xs = (T2 g2) >> 8 */
static void ring_c(const int32_t *t1, const int32_t *t2, int32_t *xo, int32_t *xs, const int32_t *g)
{
    const int32_t g1 = LO16(g[0]), g2 = HI16(g[0]), r1 = LO16(g[1]), r2 = HI16(g[1]), rg = g[2];
    for (int i = 0; i < ik_ns; i++) {                      /* (E6: 16 x 16, the oscillators at 16 bits, Q14) */
        const int32_t T1 = sat16(t1[i] >> 6), T2 = sat16(t2[i] >> 6);
        const int32_t a = sat16((T1 * r1) >> 11), c = sat16((T2 * r2) >> 11);
        const int32_t r = ((a * c) >> 17) * rg;
        if (xs) { xo[i] = (((T1 * g1) >> 5) + r) >> 3; xs[i] = (T2 * g2) >> 8; }
        else xo[i] = (((T1 * g1 + T2 * g2) >> 5) + r) >> 3;
    }
}
#if defined(__bfin__) && !defined(IK_C_LOOP)
void ik_ring_k(const int32_t *t1, const int32_t *t2, int32_t *xo, const int32_t *g);   /* infekt_dsp.S */
void ik_ring_s(const int32_t *t1, const int32_t *t2, int32_t *xo, const int32_t *g);   /* the split: g[3] = xs */
#define ring_k ik_ring_k
#define ring_s(t1, t2, xo, xs, g) ik_ring_s(t1, t2, xo, g)
#else
#define ring_k(t1, t2, xo, g) ring_c(t1, t2, xo, 0, g)
#define ring_s ring_c
#endif

/* the sub triangle into xo: ps += inc, v = |int16(ps >> 16)| (at most 32767), xo += ((2 v - 32767) c) >> 8; a = { ps,
 * inc, c } (c: the gain x 2.57, Q15 . 8) */
static void subtri_c(int32_t *xo, uint32_t *a)
{
    uint32_t ps = a[0];
    const uint32_t inc = a[1];
    const int32_t c = (int32_t)a[2];
    for (int i = 0; i < ik_ns; i++) {
        ps += inc;
        int32_t u = (int16_t)(ps >> 16);
        u = u < 0 ? (u < -32767 ? 32767 : -u) : u;
        xo[i] += ((2 * u - 32767) * c) >> 8;
    }
    a[0] = ps;
}
#if defined(__bfin__) && !defined(IK_C_LOOP)
void ik_subtri(int32_t *xo, uint32_t *a);                 /* infekt_dsp.S */
#define subtri_k ik_subtri
#else
#define subtri_k subtri_c
#endif

/* the noise into xo: x = xorshift (ik_rand) every other sample, n16 its high half, then its low half (E6); white xo += n16 ng >> 9; colour 1 (the low pass)
 * y = K2(n + nx, na, ny, -nb) << 1, n = the half >> 11 as a 32-bit word (Q20, n16 << 5 and five bits below), xo += K1(y, ng) << 2; colour 2 (the high pass) nl +=
 * K1(n - nl, nh) << 1, xo += K1(n - nl, ng) << 2. s: { rng, nx, ny, nl }, c: { na | -nb << 16, ng, nh } */
static void noise_c(int32_t *xo, uint32_t *s, const int32_t *c, int mode)
{
    uint32_t x = s[0];
    int32_t nx = (int32_t)s[1], ny = (int32_t)s[2], nl = (int32_t)s[3];
    const int32_t na = LO16(c[0]), nbn = HI16(c[0]), ng = c[1], nh = c[2];
    for (int i = 0; i < NS; i++) {
        if (!(i & 1)) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; }   /* (E6: two samples a step, its halves) */
        const int32_t n16 = i & 1 ? (int16_t)x : (int32_t)x >> 16;
        const int32_t n = i & 1 ? (int32_t)(x << 16) >> 11 : (int32_t)x >> 11;   /* (n16 x 32 and five bits below) */
        if (mode == 1) { const int32_t y = SL(K2(n + nx, na, ny, nbn), 1); nx = n; ny = y; xo[i] += SL(K1(y, ng), 2); }
        else if (mode == 2) { nl += SL(K1(n - nl, nh), 1); xo[i] += SL(K1(n - nl, ng), 2); }
        else xo[i] += (n16 * ng) >> 9;
    }
    s[0] = x; s[1] = (uint32_t)nx; s[2] = (uint32_t)ny; s[3] = (uint32_t)nl;
}
#if defined(__bfin__) && !defined(IK_C_LOOP)
void ik_noise0(int32_t *xo, uint32_t *s, const int32_t *c);   /* infekt_dsp.S: white, colour 1, colour 2 */
void ik_noise1(int32_t *xo, uint32_t *s, const int32_t *c);
void ik_noise2(int32_t *xo, uint32_t *s, const int32_t *c);
static void noise_k(int32_t *xo, uint32_t *s, const int32_t *c, int mode)
{ if (mode == 1) ik_noise1(xo, s, c); else if (mode == 2) ik_noise2(xo, s, c); else ik_noise0(xo, s, c); }
#else
#define noise_k noise_c
#endif

/* saturation 1-4: y = (t[ti] + (dt[ti] tf >> 4)) << 7 at tc = clamp((y >> 12) + 512, 0, 1023) = 16 ti + tf (Q20 over
 * -2..2: 65 points, 16 apart; Q13 -> Q20); t: the drive's row blended, v | (next - v) << 16 */
static void sat_c(int32_t *y, const int32_t *t)
{
    for (int i = 0; i < ik_ns; i++) {
        const int32_t tc = clampi((y[i] >> 12) + 512, 0, 1023), w = t[tc >> 4];
        y[i] = SL(LO16(w) + ((HI16(w) * (tc & 15)) >> 4), 7);
    }
}
/* saturation 5: y = clamp(K1(y, sg) << 6, -lim, lim) (sg Q10: y sg / 1024; the shift saturating, as the kernel's) */
static void sat5_c(int32_t *y, int32_t sg, int32_t lim)
{
    for (int i = 0; i < ik_ns; i++) y[i] = clampi(SL(clampi(K1(y[i], sg), -(1 << 24), 1 << 24), 6), -lim, lim);
}
/* saturation 6-14 (InfeKt sy_voice.c's stage; p = ik_blk_t sp, s = the voice's sst / scnt): 6 a sine of the input
 * (the phase y x k, mod 2^32), 7 clip, the lower half's slope, a 19.7 Hz high pass; 8 a quantiser; 9 / 10 a sample
 * hold of p[0] samples (Q16); 11 / 12 a one-pole low pass, 13 / 14 a bilinear high pass (states Q24) */
static void sat6_c(int32_t *y, const int32_t *p)
{
    for (int i = 0; i < NS; i++) y[i] = (OP1_SINE_TABLE[((uint32_t)y[i] * (uint32_t)p[0]) >> 19] * p[1]) >> 10;
}
static void sat7_c(int32_t *y, const int32_t *p, int32_t *s)
{
    int32_t slp = s[0];
    for (int i = 0; i < NS; i++) {
        const int32_t u = clampi(K1(SL(y[i], 2), p[0]), -IK_SAT7_C, IK_SAT7_C), z = u > 0 ? u : K1(SL(u, 2), p[1]);
        slp += SL(K1(SL(z, 4) - slp, IK_SAT7_HP), 1);
        const int32_t d = z - (slp >> 4);
        y[i] = d + K1(d, IK_SAT_VQ1);
    }
    s[0] = slp;
}
static void sat8_c(int32_t *y, const int32_t *p)
{
    for (int i = 0; i < NS; i++) y[i] = ((K1(ash(y[i], p[1]), p[0]) + 32768) >> 16) * p[2];
}
static void sat9_c(int32_t *y, const int32_t *p, int32_t *s, int32_t *cnt)
{
    int32_t c = *cnt, h = s[1];
    if (c < 0) c = p[0] - 65536;                         /* a new note takes its first sample at once */
    for (int i = 0; i < NS; i++) { c += 65536; if (c >= p[0]) { c -= p[0]; h = y[i]; } y[i] = h; }
    *cnt = c; s[1] = h;
}
static void sat11_c(int32_t *y, const int32_t *p, int32_t *s)
{
    int32_t a = s[0];
    for (int i = 0; i < NS; i++) { a += SL(K1(SL(y[i], 4) - a, p[0]), 1); y[i] = a >> 4; }
    s[0] = a;
}
static void sat13_c(int32_t *y, const int32_t *p, int32_t *s)
{
    int32_t y1 = s[0], x1 = s[1];
    for (int i = 0; i < NS; i++) {
        const int32_t x = y[i];
        y1 = SL(K1(SL(x - x1, 4), p[0]), 1) + SL(K1(y1, p[1]), 1);
        x1 = x; y[i] = y1 >> 4;
    }
    s[0] = y1; s[1] = x1;
}
#if defined(__bfin__) && !defined(IK_C_LOOP)
void ik_sat6_k(int32_t *y, const int32_t *p);            /* infekt_dsp.S */
void ik_sat7_k(int32_t *y, const int32_t *p, int32_t *s);
void ik_sat8_k(int32_t *y, const int32_t *p);
void ik_sat9_k(int32_t *y, const int32_t *p, int32_t *s, int32_t *cnt);
void ik_sat11_k(int32_t *y, const int32_t *p, int32_t *s);
void ik_sat13_k(int32_t *y, const int32_t *p, int32_t *s);
#define sat6_k ik_sat6_k
#define sat7_k ik_sat7_k
#define sat8_k ik_sat8_k
#define sat9_k ik_sat9_k
#define sat11_k ik_sat11_k
#define sat13_k ik_sat13_k
#else
#define sat6_k sat6_c
#define sat7_k sat7_c
#define sat8_k sat8_c
#define sat9_k sat9_c
#define sat11_k sat11_c
#define sat13_k sat13_c
#endif
#if defined(__bfin__) && !defined(IK_C_LOOP)
void ik_sat_k(int32_t *y, const int32_t *t);              /* infekt_dsp.S */
void ik_sat5_k(int32_t *y, int32_t sg, int32_t lim);
#define sat_k ik_sat_k
#define sat5_k ik_sat5_k
#else
#define sat_k sat_c
#define sat5_k sat5_c
#endif

/* the routing's blends: z = K2(a, ca, b, cb) << 2 (gains Q14, c = ca | cb << 16; z may be a) */
static void mix2_c(const int32_t *a, const int32_t *b, int32_t *z, int32_t c)
{
    for (int i = 0; i < ik_ns; i++) z[i] = SL(K2(a[i], LO16(c), b[i], HI16(c)), 2);
}
#if defined(__bfin__) && !defined(IK_C_LOOP)
void ik_mix2_k(const int32_t *a, const int32_t *b, int32_t *z, int32_t c);   /* infekt_dsp.S */
#define mix2_k ik_mix2_k
#else
#define mix2_k mix2_c
#endif

/* osc 2's increment stream under sync / FM (ok_stream's entries): osc 1's phase q1 steps by inc1; the modulator x
 * read one sample late (InfeKt's tri1 / wave_at), by kind: 1 / 2 a triangle from osc 1's phase (top at its wrap),
 * unipolar / bipolar (FM modes 0 / 1); 3 a falling saw, 4 a sine, both inverted (mode 2: osc 1's wave, the saw from
 * shape 64 on); 5 a sine (modes 3, 4); 0 none (sync alone). i2 = inc2 + (K1(K1(inc2 >> 4, x) << 1, fm >> 3) << 11);
 * with sync, a wrap of osc 1 starts osc 2 from 0 (mask 0). f = { p1, inc1, inc2, inc2 >> 4, fm >> 3, constants } */
static void fm_prep_c(uint32_t (*e)[4], const int32_t *f, int kind, int sync)
{
    uint32_t p1 = (uint32_t)f[0];
    const uint32_t inc1 = (uint32_t)f[1], inc2 = (uint32_t)f[2];
    for (int i = 0; i < NS; i++) {
        const uint32_t q1 = p1;
        p1 += inc1;
        uint32_t i2 = inc2;
        if (kind) {
            const int32_t u = (int32_t)(q1 >> 17);
            int32_t x;
            if (kind <= 2) { x = (4 * u - 65534 < 0 ? 65534 - 4 * u : 4 * u - 65534) - 32767; if (kind == 1) x = (x + 32767) >> 1; }
            else if (kind == 3) x = 2 * u - 32767;
            else if (kind == 4) x = -OP1_SINE_TABLE[q1 >> 19];
            else x = OP1_SINE_TABLE[q1 >> 19];
            i2 = inc2 + (uint32_t)SL(K1(SL(K1(f[3], x), 1), f[4]), 11);
        }
        ok_stream(e[i], sync && p1 < q1 ? 0 : 0xFFFFFFFFu, i2);   /* sync: from 0 (sync_p0) */
    }
}
#if defined(__bfin__) && !defined(IK_C_LOOP)
void ik_fm_prep(uint32_t (*e)[4], const int32_t *f, int kind, int sync);   /* infekt_dsp.S */
#define fm_prep_k ik_fm_prep
#else
#define fm_prep_k fm_prep_c
#endif

/* the top lift's gain with wave tables (E5): a table (2..63) has no polyBLEP loss, only the interpolator's (its top
 * 2-5 dB under InfeKt's at 88.2 kHz without a lift, 2-3 dB over with the saws' 0.35): the tables weigh 0.175, the
 * saws (and the sub square) 0.35, by their gains; side 1: the split's osc 2 side */
static IK_COLD int32_t ik_lift_g(const ik_blk_t *b, int32_t g1o, int32_t g2o, int route, int side)
{
    const ik_osc_t *os[3] = { &b->o1, &b->o2, &b->o3 };
    const int32_t gs[3] = { g1o, g2o, b->g3 };
    int32_t sw = 0, tw = 0;
    for (int i = 0; i < 3; i++) {
        if (!gs[i] || (i == 2 && !b->o3_on) || (route == 3 && i) != side) continue;
        sw += (((os[i]->wsaw + ((os[i]->c * os[i]->wsaw) >> 14)) >> 2) * gs[i]) >> 14;
        if (os[i]->wave >= 2) tw += ((os[i]->ws >> 2) * gs[i]) >> 14;
    }
    if (!side && b->sub_g && !b->sub_tri) sw += b->sub_g;
    return tw ? (11469 * sw + 5734 * tw) / (sw + tw) : 11469;   /* (a division a call) */
}
#if defined(__bfin__) && !defined(IK_C_LOOP)
void ik_lzero(int32_t *sv);                              /* infekt_dsp.S: L0..L3 saved and zeroed for the kernels */
void ik_lrest(const int32_t *sv);
#endif
/* modes 4 / 6 (E7: out of line, render's code size): the noise alone at f1x as filter 1's output; the oscillators at f1g */
static IK_COLD void ik_f46_noise(const ik_blk_t *b, int32_t *y, const int32_t *nc, const uint32_t *ns)
{
    const int32_t nc2[3] = { nc[0], clampi((b->n_gain * b->f1x) >> 12, 0, 32767), nc[2] };
    uint32_t n2[4] = { ns[0], ns[1], ns[2], ns[3] };
    for (int i = 0; i < NS; i++) y[i] = 0;
    noise_k(y, n2, nc2, b->n_mode);
}
static IK_COLD void ik_f46_copy(const ik_blk_t *b, const int32_t *xo, int32_t *y, int n)
{
    if (b->f1g == 16384) for (int i = 0; i < n; i++) y[i] = xo[i];
    else mix2_k(xo, xo, y, PK(b->f1g, 0));
}
/* saturation 1-4's row for the drive, blended into the older of the two slots (E7: out of line, render's code size) */
static IK_COLD int ik_sat_row(ik_hot_t *H, const ik_blk_t *b, int32_t key)
{
    const int sl = H->s.satn = !H->s.satn;
    H->s.satk[sl] = key;
    int32_t *row = H->s.satr[sl];
    const int16_t *r0 = IK_SAT14 + ((b->sat - 1) * 9 + (b->satd >> 8 > 7 ? 7 : b->satd >> 8)) * IK_SAT_PTS;
    const int32_t sf = b->satd >> 8 >= 8 ? 256 : b->satd & 255;
    const int16_t *r1 = sf < 256 ? r0 + IK_SAT_PTS : r0;
    int32_t prev = 0;
    for (int k = IK_SAT_PTS - 1; k >= 0; k--) {
        const int32_t v = r0[k] + (((r1[k] - r0[k]) * sf) >> 8);
        row[k] = PK(v, k == IK_SAT_PTS - 1 ? 0 : prev - v);
        prev = v;
    }
    return sl;
}
/* (E7 step 2) the oscillators at 22.05 kHz: copies with twice the increments (out of line: render's code size) */
static IK_COLD void ik_half_oscs(const ik_blk_t *b, ik_osc_t *oh, const ik_osc_t **o)
{
    ik_osc_half(&oh[0], &b->o1); ik_osc_half(&oh[1], &b->o2); o[0] = &oh[0]; o[1] = &oh[1];
    if (b->g3) { ik_osc_half(&oh[2], &b->o3); o[2] = &oh[2]; }
}
/* osc 2's increment stream under sync / FM (fm_prep_k) */
static IK_COLD void ik_fm_stream(ik_hot_t *H, const ik_blk_t *b, uint32_t p1s, uint32_t inc1, int32_t fm)
{
    const int fmm = b->fm_mode;
    const int kind = !fm ? 0 : fmm == 0 ? 1 : fmm == 1 ? 2 : fmm == 2 ? (b->fm_saw ? 3 : 4) : 5;
    const int32_t fp[9] = { (int32_t)p1s, (int32_t)inc1, (int32_t)b->o2.inc, (int32_t)(b->o2.inc >> 4),
                            clampi(fm >> 3, 0, 32767), 65534, 32767, 4096, 0x7FFFFFFF };
    fm_prep_k(H->str, fp, kind, b->sync);
    H->okb.str = H->str[0]; H->okb.sstep = 4;
}
/* the lift with wave tables: by the steps' share (ik_lift_g) */
static IK_COLD void ik_lift_w(const ik_blk_t *b, ik_voice_t *v, int32_t *xo, int32_t *xs, int32_t g1o, int32_t g2o, int route)
{
    lift_pass(xo, v->emh, ik_lift_g(b, g1o, g2o, route, 0));
    if (route == 3) lift_pass(xs, v->emh + 2, ik_lift_g(b, g1o, g2o, route, 1));
}
/* the noise into the mix (xo), or past the analog modes' input stage (nzp: xs); modes 4 / 6 also as filter 1's output (y) */
static IK_COLD void ik_noise_blk(ik_voice_t *v, const ik_blk_t *b, int32_t *xo, int32_t *xs, int32_t *y, int nzp)
{
    const int32_t ng = clampi((b->n_gain * b->noise_g) >> 12, 0, 32767);   /* Q14 */
    const int32_t nc[3] = { PK(b->n_a, -b->n_b), ng, b->n_hp };
    uint32_t ns[4] = { v->rng ? v->rng : 0x9E3779B9u, (uint32_t)v->nx, (uint32_t)v->ny, (uint32_t)v->nl };
    if (b->f1x) ik_f46_noise(b, y, nc, ns);            /* modes 4 / 6: the same noise alone, at f1x, as filter 1's output */
    if (nzp) for (int i = 0; i < NS; i++) xs[i] = 0;
    noise_k(nzp ? xs : xo, ns, nc, b->n_mode);
    v->rng = ns[0]; v->nx = (int32_t)ns[1]; v->ny = (int32_t)ns[2]; v->nl = (int32_t)ns[3];
}
/* filter 1's analog modes: the ladder (the noise past its input stage: nzp) */
static IK_COLD void ik_ladder_blk(ik_voice_t *v, const ik_blk_t *b, int32_t *xo, const int32_t *xs, int32_t *y, int nzp)
{
    ladder_k(xo, nzp ? xs : 0, y, &b->lad, v->lad, v->lada ? v->lada : b->lad.a);
    v->lada = b->lad.a;
    if (nzp) mix2_k(xo, xs, xo, PK(16384, 16384));     /* (filter 2 reads the oscillators and the noise) */
}
/* saturation 5..14 */
static IK_COLD void ik_sat_hi(ik_voice_t *v, const ik_blk_t *b, int32_t *y)
{
    if (b->sat == 5) {
        sat5_k(y, b->sat5g, b->sat5b << 5);
        return;
    }
    switch (b->sat) {
    case 6: sat6_k(y, b->sp); break;
    case 7: sat7_k(y, b->sp, v->sst); break;
    case 8: sat8_k(y, b->sp); break;
    case 9: case 10: sat9_k(y, b->sp, v->sst, &v->scnt); break;
    case 11: case 12: sat11_k(y, b->sp, v->sst); break;
    default: sat13_k(y, b->sp, v->sst); break;
    }
}
static void render(void *self, int16_t *out, const int16_t *q)
{
    const int vi = op1_voice_index(self);
    if (vi <= ik_lvi) ik_blk_start();                    /* (a block's first voice: the wander's step, the voices on) */
    ik_lvi = (int8_t)vi;
    ik_seen |= (uint8_t)(1 << vi);
    ik_hot_t *H = ik_claim();
    ik_voice_t *v = &H->s.v[vi];
    ik_blk_t *b = &H->s.bv[vi];
    if (IK_RARE(ik_rel[vi]) && v->ast && v->ast != 4) { v->ast = 4; if (v->fst) v->fst = 4; v->gate = 0; }
    const uint8_t *p = ik_snd[v->slot].p;
    const ik_mat_t *mt = &ik_snd[v->slot].mat;
    if (!ik_snd[v->slot].valid) {
        p = IK_INIT; mt = &ik_init_mat;
        if (IK_RARE(!ik_init_mat_ok)) { ik_mat_build(IK_INIT, &ik_init_mat); ik_init_mat_ok = 1; }
    }
    voice_block(v, p, mt, q, b, vi);
    /* (E7) a release ends early, inaudibly, once its output can't reach -70 dBFS (a block peak of IK_FIN_PK): the
     * loudest peak since the note-on scaled by the envelope since then (pmax ae / aemx; a gate or an LFO that closed
     * the output opens no louder than it was). Not when an LFO reaches part B (the gain, cutoff, resonance) or a matrix
     * source moves: a note released in a closed gate never heard it open (those end at IK_ENV_END, as before). This
     * block then ramps to 0 and finished() reports it */
    if (IK_RARE(v->ast == 4) && !(mt->use & (0x300 | IK_U_DYN)) && IK_RARE(v->pmax * (v->ae >> 16) < IK_FIN_PK * v->aemx)) { v->ast = 0; v->ae = 0; }
#if defined(__bfin__) && !defined(IK_C_LOOP)
    int32_t lsv[4];
    ik_lzero(lsv);
#endif
    int32_t g0 = v->started ? v->again : b->amp, g1 = b->amp;
    if (v->ast == 0) g1 = 0;
    v->again = g1;
    v->started = 1;

    int32_t *t1 = H->buf[0] + 1, *t2 = H->buf[1] + 1, *xo = H->buf[2] + 1, *xs = H->buf[3] + 1;   /* osc 1, osc 2, the mix, the split's side */
    /* (E7 step 2) at 22.05 kHz (b->half, part B's choice): NS / 2 samples, the oscillators at twice their increments */
    const int half = b->half, n = half ? NS / 2 : NS;
    ik_ns = n;
    ik_osc_t oh[3];
    const ik_osc_t *os[3] = { &b->o1, &b->o2, &b->o3 };
    if (half) ik_half_oscs(b, oh, os);
    const ik_osc_t *o1 = os[0], *o2 = os[1], *o3 = os[2];
    const int route = b->route;
    const int32_t g1o = b->g1, g2o = b->g2, rg = b->ring_g, fm = b->fm_i;
    /* the oscillators straight into the mix, their gains in the coefficients (osc_run); with the ring each into a
     * buffer of its own at unity, then mixed (the ring reads both) */
    const int ring = rg != 0;
    int32_t *x2 = route == 3 ? xs : xo;
    int wo = 0, ws = 0;                                  /* xo, xs written */
    ik_ok_t *ok = &H->okb;
    const uint32_t p1s = v->p1, inc1 = b->o1.inc;
    if (g1o || ring) {
        ok_set(ok, o1, ring ? 16384 : g1o, ring ? t1 : xo, 0);
        v->p1 = osc_run(ok, o1, p1s, 0);
        wo = !ring;
    } else v->p1 = p1s + inc1 * NS;
    /* osc 2: plain, or with sync / FM: its increments a sample from osc 1's phase (the stream) */
    if (g2o || ring) {
        int32_t *dst = ring ? t2 : x2;
        const int add = !ring && (route == 3 ? ws : wo);
        ok_set(ok, o2, ring ? 16384 : g2o, dst, add ? dst : 0);
        if (IK_RARE(b->sync || fm)) ik_fm_stream(H, b, p1s, inc1, fm);
        v->p2 = osc_run(ok, o2, v->p2, b->sync);
        if (!ring) { if (route == 3) ws = 1; else wo = 1; }
    } else v->p2 += b->o2.inc * NS;
    if (IK_RARE(ring)) {                                 /* the mix by the balance (the split: osc 2's side apart) */
        const int32_t gg[4] = { PK(g1o, g2o), PK(b->o1.ring, b->o2.ring), rg, (int32_t)(intptr_t)xs };
        if (route == 3) ring_s(t1, t2, xo, xs, gg); else ring_k(t1, t2, xo, gg);
        wo = ws = 1;
    }
    if (!wo) for (int i = 0; i < n; i++) xo[i] = 0;
    if (route == 3 && !ws) for (int i = 0; i < n; i++) xs[i] = 0;
    if (b->g3) {                                         /* osc 3 on osc 2's side */
        ok_set(ok, o3, b->g3, x2, x2);
        v->p3 = osc_run(ok, o3, v->p3, 0);
    }
    if (b->sub_g) {
        const uint32_t isub = b->sub_inc << half, rd = o1->rdt << 1;
        const int32_t sg = b->sub_g;
        uint32_t ps = v->ps;
        if (b->sub_tri) {                                /* x 2.57 (SUB_TRI_G) in the coefficient */
            uint32_t a[3] = { ps, isub, (uint32_t)clampi((sg * 21053) >> 14, 0, 32767) };
            subtri_k(xo, a);
            v->ps = a[0];
        } else {                                         /* the square: two saws half a turn apart, ik_osc_pul's way */
            ik_osc_t so = { .inc = isub, .rdt = rd, .d = 0x80000000u, .wsaw = 4 * sg };   /* (s sg >> 9 = 4 sg s >> 11) */
            ok_set(ok, &so, 32767, xo, xo);
            k_sq(ok, sg);
            v->ps = ik_osc_pul(ok, v->ps);
        }
    } else v->ps += b->sub_inc * NS;
    if (IK_LIKELY((b->o1.wave | b->o2.wave | b->o3.wave) < 2)) {   /* (no wave table: the saws' lift) */
        lift_pass(xo, v->emh, 11469);
        if (route == 3) lift_pass(xs, v->emh + 2, 11469);
    } else ik_lift_w(b, v, xo, xs, g1o, g2o, route);      /* the lift by the steps' share (ik_lift_g) */
    if (v->clk < ((IK_CLK_N - 1) << 16) && b->clkg) click_pass(v, b, xo, p[B_INIT_PH] && b->sh105 && g1o);
    int32_t *y = t1;
    const int nzp = b->ana && route != 3 && b->noise_g;   /* the analog modes: the noise past the input stage (xs) */
    if (IK_RARE(b->noise_g)) ik_noise_blk(v, b, xo, xs, y, nzp);
    /* filter 1 (serial 6 / mode 7: twice, the second stage without the passband gain: FILT_TWO) */
    if (IK_RARE(b->ana)) ik_ladder_blk(v, b, xo, xs, y, nzp);
    else if (IK_RARE(b->m1 >= 4)) {                      /* modes 4 / 6 */
        if (!b->f1x) ik_f46_copy(b, xo, y, n);
    } else {
        v->lada = 0;
        svf_pass(&b->f1, v->f1, xo, y);
        if (b->two) { ik_svf_t f = b->f1; svf_two(&f); svf_pass(&f, v->f1 + 2, y, y); }
    }
    /* the saturation */
    if (b->sat >= 1 && b->sat <= 4) {
        const int32_t key = 1 + b->sat + (b->satd << 4);
        int sl = H->s.satk[0] == key ? 0 : H->s.satk[1] == key ? 1 : -1;
        if (!IK_MEMO || sl < 0) sl = ik_sat_row(H, b, key);   /* the drive's two rows blended once, into the older slot */
        sat_k(y, H->s.satr[sl]);
    } else if (IK_RARE(b->sat >= 5)) ik_sat_hi(v, b, y);
    /* filter 2 and the routing */
    const int32_t ba = b->ba, bb = b->bb, bc = b->bc;
    if (b->f2on) {
        const int32_t *xi = route == 3 ? xs : bc == 0 ? y : bc == 16384 ? xo : t2;
        if (xi == t2) mix2_k(xo, y, t2, PK(bc, 16384 - bc));
        svf_pass(&b->f2, v->f2, xi, t2);
        if (!ba && bb == 16384) { int32_t *z = y; y = t2; t2 = z; }   /* (serial at the balance's end: filter 2 alone) */
        else mix2_k(y, t2, y, PK(ba, bb));
    } else if (ba != 16384) mix2_k(y, y, y, PK(ba, 0));
    /* amp (Q25, a ramp over the call; the filters' output held at +-2 before it), then the 2x interpolator to R246's
     * 88.2 kHz */
    int16_t *h = H->hb;
    for (int i = 0; i < IK_HH / 2; i++) H->hbw[i] = v->histw[i];
    int32_t pk;
    const int32_t *sct = IK_LIFT ? ik_sc_t : 0;          /* the soft clip (none at IK_LIFT 0: test/oracle.py's level) */
    if (half) pk = amp_up(y, h, out, g0, (g1 - g0) >> 5, sct);
    else if (v->hr) pk = amp_hb_sw(y, h, out, g0, (g1 - g0) >> 6, sct);
    else pk = amp_hb(y, h, out, g0, (g1 - g0) >> 6, sct);
    v->hr = (uint8_t)half;
    ik_ns = NS;
    ik_ui.level[vi] = (int16_t)(pk >> IK_LIFT);          /* the screen's level as before the lift */
    if (pk > v->pmax) { v->pmax = (int16_t)pk; v->aemx = (int16_t)(v->ae >> 16); }   /* (output units: IK_FIN_PK in dBFS) */
    if (ik_ui.level[vi] > ik_ui.peak) ik_ui.peak = ik_ui.level[vi]; else ik_ui.peak = (int16_t)(ik_ui.peak - (ik_ui.peak >> 6));
    for (int i = 0; i < IK_HH / 2; i++) v->histw[i] = H->hbw[NS / 2 + i];
    ik_ast[vi] = v->ast;
    ik_ui.gate[vi] = v->ast && v->ast != 4;
    for (int i = 0; i < 4; i++) ik_ui.macro[i] = q[i];
    for (int i = 0; i < 3; i++) ik_ui.page2[i] = q[5 + i];
    ik_ui.fenv[vi] = (int16_t)(v->fe >> 15);
#if defined(__bfin__) && !defined(IK_C_LOOP)
    ik_lrest(lsv);
#endif
}

const op1_engine_env_t ENGINE_infekt = {
    { note_on, render, note_off, { OP1_PRESS_PAGE, OP1_PRESS_NONE, OP1_PRESS_NONE, OP1_PRESS_NONE } },
    finished
};
