/* platter_parts.h: which instruments PLATTER has (platter_part.h), #included by platter.c before tine_core.h. A sound
 * keeps its instrument's stop; one that isn't installed plays, and shows, the nearest one that is.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef PLATTER_PARTS_H
#define PLATTER_PARTS_H
#include "platter_part.h"

static const pl_part_t *pl_parts[TN_NINST];     /* by TINE's number; 0: not installed (or not looked up yet) */
#define TN_INST(ino) (&pl_parts[ino]->in)
#define TN_RELSET(ino) (&pl_parts[ino]->rel)
#if defined(OP1_HOST) || defined(PL_ALL_PARTS)  /* PL_ALL_PARTS: the bench and cost builds, one image */
#define PL_BUILTIN_PARTS
#include "../tine/tine_rel.h"
static pl_part_t pl_part_host[TN_NINST];        /* these builds hold all four */
static uint8_t pl_host_off;                     /* bit ino: a test's missing instrument */
#endif

/* Which of TINE's instruments each stop plays (0 Rhodes, 1 Wurlitzer, 2 Pianet, 3 Clavinet) */
static const int8_t PL_TN[PL_INSTS] = { 0, 1, 3, 2 };
/* what a missing instrument falls back on, nearest first */
static const uint8_t PL_ALT[PL_INSTS][PL_INSTS - 1] = {
    { PL_WURLI, PL_PIANET, PL_CLAV }, { PL_RHODES, PL_PIANET, PL_CLAV },
    { PL_PIANET, PL_WURLI, PL_RHODES }, { PL_WURLI, PL_RHODES, PL_CLAV } };

/* look up the missing ones (a note's start, a frame): a few short name compares, and nothing once all four are there */
static void pl_parts_find(void)
{
    for (int i = 0; i < TN_NINST; i++) {
#ifdef PL_BUILTIN_PARTS
        pl_part_host[i].in = tn_insts[i]; pl_part_host[i].rel = tn_relsets[i];
        pl_parts[i] = pl_host_off >> i & 1 ? 0 : &pl_part_host[i];
#else
        static const char names[TN_NINST][20] = { "platter_rhodes.data", "platter_wurli.data", "platter_pianet.data", "platter_clav.data" };
        if (pl_parts[i]) continue;
        const pl_part_link *l = (const pl_part_link *)op1_link_get(names[i], PL_PART_VERSION, sizeof *l);
        if (l && l->version == PL_PART_VERSION && l->part) pl_parts[i] = l->part();
#endif
    }
}
static inline int pl_inst_have(int i) { return pl_parts[PL_TN[i]] != 0; }
/* the instrument a stop's word plays now (with none installed: the stop itself, which is silent) */
static int pl_inst_play(int32_t w0)
{
    const int i = pl_inst_of(w0);
    if (pl_inst_have(i)) return i;
    for (int a = 0; a < PL_INSTS - 1; a++) if (pl_inst_have(PL_ALT[i][a])) return PL_ALT[i][a];
    return i;
}
#endif
