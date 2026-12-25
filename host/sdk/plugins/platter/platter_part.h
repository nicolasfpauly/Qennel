/* platter_part.h: one of PLATTER's instruments as a file of its own (plugins/platter_rhodes, _wurli, _clav, _pianet): a
 * feature that does nothing but hand PLATTER its recordings through a plugin link (op1_link.h: tables hold functions,
 * so the data goes through a getter). The player picks the instruments in the workshop; PLATTER plays the ones there.
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE). */
#ifndef PLATTER_PART_H
#define PLATTER_PART_H
#include "../../op1_link.h"
#include "../tine/tine_types.h"

typedef struct { tn_inst_t in; tn_relset_t rel; } pl_part_t;
#define PL_PART_VERSION 1                       /* up when tine_types.h's layout changes */
typedef struct { uint32_t size, version; const pl_part_t *(*part)(void); } pl_part_link;

/* in a part's .c, after tine_data.h and tine_rel.h; x: tine's suffix (rh wu pi cl), nl: its layers */
#define PL_PART(id, x, nl, ...) \
    static const pl_part_t part = { { tn_files_##x, tn_splice_##x, tn_map_##x, tn_rel_##x, nl, \
                                      sizeof tn_files_##x / sizeof tn_files_##x[0] }, __VA_ARGS__ }; \
    static const pl_part_t *part_get(void) { return &part; } \
    static const pl_part_link link = { sizeof link, PL_PART_VERSION, part_get }; \
    static void part_event(int ev, int32_t arg) \
    { \
        (void)arg; \
        if (ev == OP1_EV_REGISTER) op1_link_publish(#id ".data", PL_PART_VERSION, &link, sizeof link); \
    } \
    const op1_feature_t FEATURE_##id = { .api = OP1_FEATURE_API, .priority = 900, .name = #id, .event = part_event };
#endif
