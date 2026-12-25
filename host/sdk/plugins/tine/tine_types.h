/* tine_types.h: the layout of TINE's const data (tine_data.h, written by gen/gen_data.py).
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef TINE_TYPES_H
#define TINE_TYPES_H
#include <stdint.h>

#define TN_NKF 45                 /* keyframes: LUDWIG's 44 over 3.05 s, then one 10 s later (each partial's own slope) */
#define TN_NLMAX 5                /* layers per instrument at most (Rhodes 5, Wurlitzer 4) */
#define TN_KMAX 127               /* harmonics per recording at most (a 256-point table's slots 1..127) */
#define TN_NINST 4                /* Rhodes, Wurlitzer, Pianet, Clavinet */
#define TN_NF 8                   /* free oscillators (inharmonic partials) per voice at most */

typedef struct {                  /* one recording (sampled key x layer) */
    const uint8_t *code;          /* [TN_NKF][N + NI] codes: amplitude 32767 x 2^(-code/16) x S_T, unit norm a keyframe;
                                   * harmonics 1..N, then the NI free oscillators */
    const int16_t *lev;           /* [TN_NKF] log2 of the level (Q11), the zone gain in */
    const uint8_t *ph;            /* [N + NI] phases at the crossfade centre (k / 256 turn, cos, the DC blocker's off) */
    const int32_t *h;             /* [NI] the free oscillators' ratios f / f0, Q16 */
    const int8_t *glide;          /* [ng] the pitch glide, half-cents every 5 ms of the recording's time */
    int32_t lgf;                  /* log2 of its f0 as an 88.2 kHz increment (2^32 a cycle), Q16 */
    int32_t xc;                   /* its crossfade centre, 88.2 kHz samples of its own note (where ph holds) */
    uint32_t soff;                /* the excerpt's byte offset in the instrument's splice pool (BFPD8) */
    uint16_t sn;                  /* excerpt samples at 44.1 kHz */
    uint8_t N, NI;                /* harmonics, free oscillators */
    int16_t slope;                /* log2 Q11 per 64 blocks after the last keyframe (<= 0) */
    int16_t sgain;                /* log2 of the excerpt's scale, Q11 (the excerpt is stored x 2^-sgain) */
    uint16_t ng;                  /* glide steps (0: none) */
    int32_t gmean;                /* the glide's mean over the excerpt up to xc, Q16 (the oscillator phase at the join) */
    int16_t rho;                  /* the splice's correlation with the synth, Q15 (model.py, r = 1) */
    int16_t pull;                 /* the synth's pull to the excerpt's level, log2 Q11 */
    uint8_t key;                  /* its MIDI key (the free oscillators play the splice file's ratios) */
} tn_file_t;

typedef struct {                  /* one instrument */
    const tn_file_t *files;
    const uint8_t *splice;        /* the excerpts, BFPD8 */
    const uint8_t *map;           /* [128][NL] the file each MIDI key plays at each layer (soft -> hard) */
    const uint16_t *rel;          /* [128] the damper's step, log2 Q16 a block */
    uint8_t NL, nfiles;
} tn_inst_t;

typedef struct {                  /* one key-release recording (tine_rel.h, gen/gen_release.py) */
    uint32_t soff;                /* its byte offset in the set's pool (BFPD8, as the excerpts) */
    uint16_t sn;                  /* samples at 44.1 kHz (a fade-out in the data) */
    int16_t sgain;                /* log2 of its scale, Q11 (stored x 2^-sgain; may be negative) */
    int16_t vol;                  /* the sfz's release volume over the note's, log2 Q11 */
    int16_t pad;
    int32_t lgc;                  /* log2 of its key centre's 88.2 kHz increment, Q16 (0: read at its own pitch on every key) */
} tn_rel_t;

typedef struct {                  /* an instrument's release set (all 0: none) */
    const tn_rel_t *r;
    const uint8_t *pool;
    const uint8_t *map;           /* [128] the region of each MIDI key */
    const int16_t *fg;            /* [nfiles] the note file's raw-recording-to-voice gain (log2 Q11, gen_data's excerpt scale) */
} tn_relset_t;
#endif
