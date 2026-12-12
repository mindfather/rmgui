#ifndef RMGUI_TARGET_GLYPH_INTERNAL_H
#define RMGUI_TARGET_GLYPH_INTERNAL_H

#include "draw_target.h"

/* Optional recorder diagnostics on the calling thread. A linear scope around
 * an entire fresh recording measures the same lookup path without the index. */
typedef struct {
    size_t searches, hint_probes, index_probes, scan_probes;
    size_t build_probes, indexed_resources;
    int linear;
} rmgui__target_glyph_probes_t;
rmgui__target_glyph_probes_t *rmgui__target_glyph_probe_scope(rmgui__target_glyph_probes_t *);

/* Verified font-side hints and capture following a lookup miss. */
int rmgui__target_glyph_at(const rmgui_target_t *, uint64_t, int, int, uint32_t);
uint32_t rmgui__target_find_glyph_hint(const rmgui_target_t *, uint64_t, int, int, uint32_t);
uint32_t rmgui__target_glyph_capture(rmgui_target_t *, uint64_t, int, int,
    const unsigned char *, int, int, int, int, int);

#endif
