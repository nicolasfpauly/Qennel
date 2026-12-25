/* rack_types.h: the baked plate of a "Red Rack" screen (INFEKT, INFEKT FX; gen_rack.py writes the data, rack_draw.h
 * draws it). x0, y0: its top-left panel pixel; w x h pixels; rows: the panel it is for (400, 376, 320); pal: 16 RGB565
 * colours; runs: a byte a run down each column in turn, colour index << 4 | (length - 1).
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef RACK_TYPES_H
#define RACK_TYPES_H
#include <stdint.h>
typedef struct { int16_t x0, y0, w, h, rows; const uint16_t *pal; const uint8_t *runs; } rk_plate_t;
#endif
