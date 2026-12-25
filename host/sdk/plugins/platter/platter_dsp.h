/* platter_dsp.h: PLATTER's small shared helpers (the record stage's table reads). Integers only, no division.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef PLATTER_DSP_H
#define PLATTER_DSP_H
#include <stdint.h>
#include "platter_tables.h"

static inline int32_t pl_tab(const int32_t *t, int32_t i, int32_t f, int sh)   /* packed table, fraction of 2^sh */
{
    const int32_t e = t[i];
    return (int16_t)e + (((e >> 16) * f) >> sh);
}

#endif
