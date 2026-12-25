/*
 * Plugin links (kennel/kn_link.c, docs/plugin-format.md "Plugin links"): a plugin file publishes a table of its own
 * functions under a name, and any plugin (feature, synth, FX) looks it up. The core checks the table once, when it is
 * published, and keeps nothing but the pointer.
 *
 *   typedef struct { uint32_t size, version; int (*peak)(void); void (*hold)(int on); } hits_kick_v1;
 *   static const hits_kick_v1 kick = { sizeof kick, 1, my_peak, my_hold };
 *   ... OP1_EV_REGISTER:  op1_link_publish("hits.kick", 1, &kick, sizeof kick);
 *   ... anywhere later:   const hits_kick_v1 *k = op1_link_get("hits.kick", 1, sizeof *k);  // 0: not there
 *
 * Publish (a feature file's OP1_EV_REGISTER only; any other time returns OP1_LINK_E_STATE):
 *   - name: "<the file's id>.<what>", at most OP1_LINK_NAME_MAX characters of a-z 0-9 _ . -, with something after
 *     the dot. The id is the publishing file's own (its feature name), so a file can only publish under its own id.
 *   - version >= 1. The table's first word is its size in bytes (= size), the second its version (= version).
 *     Every word after those two is a callback: 0, or a function in the publishing file's own code. Data goes
 *     through a getter function. size is 8.. OP1_LINK_TABLE_MAX, a whole number of words.
 *   - The table lies in the file's initialized image (const or .data, not .bss, never the stack or op1_alloc) and
 *     must not change after publishing.
 *   - At most OP1_LINK_MAX tables in all; a name already published is refused.
 *   - Built-in features (compiled into the core) have no file image and cannot publish.
 * Get (any thread, the audio thread too; read-only, no locks, at most OP1_LINK_MAX short name compares):
 *   - returns 0 until the registry is frozen (after the last feature's OP1_EV_REGISTER, before OP1_EV_BOOT_DONE), so
 *     look up from OP1_EV_BOOT_DONE on, or retry later. Cache the pointer: it never changes once found.
 *   - returns 0 when nothing has that name (the file is missing, switched off, broken or lost a claim), when its
 *     version < min_version or its size < min_size. A consumer works without the link.
 * A core from before plugin links refuses a file that imports these ("an import is not exported by the core").
 * Copyright (C) 2026 Hundekraft. GPL-3.0-or-later with the OP-1 firmware permission (see LICENSE and NOTICE).
 */
#ifndef OP1_LINK_H
#define OP1_LINK_H
#include <stdint.h>

#define OP1_LINK_MAX       16            /* tables in the registry */
#define OP1_LINK_NAME_MAX  23            /* characters in a name */
#define OP1_LINK_TABLE_MAX 256           /* bytes in a table */

enum {
    OP1_LINK_OK = 0,
    OP1_LINK_E_STATE = -1,               /* not in a feature's OP1_EV_REGISTER (or the registry is frozen) */
    OP1_LINK_E_OWNER = -2,               /* the registering feature has no file image (a built-in) */
    OP1_LINK_E_NAME = -3,                /* bad characters or length, or not "<own id>.<what>" */
    OP1_LINK_E_DUP = -4,                 /* the name is published already */
    OP1_LINK_E_FULL = -5,                /* OP1_LINK_MAX tables published already */
    OP1_LINK_E_TABLE = -6,               /* version 0, size, alignment, header words, or outside the file's image */
    OP1_LINK_E_CALLBACK = -7,            /* a callback word is not 0 and not in the file's own code */
};

int op1_link_publish(const char *name, uint16_t version, const void *table, uint32_t size);
const void *op1_link_get(const char *name, uint16_t min_version, uint32_t min_size);

#ifdef OP1_HOST
/* host tests: the image a feature id "has" (its code from base, then data). A host publisher with no image declared
 * here is accepted without the range checks (real functions and tables of a host build lie anywhere); base and
 * image_size 0 declare an id with no file (a built-in: OP1_LINK_E_OWNER). */
void kn_link_host_image(const char *id, uintptr_t base, uint32_t image_size, uint32_t text_size);
#endif
#endif
