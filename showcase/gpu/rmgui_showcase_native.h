#ifndef RMGUI_SHOWCASE_NATIVE_H
#define RMGUI_SHOWCASE_NATIVE_H
#include "rmgui_showcase_gpu_pools.h"
#include <rmgui/native_gpu.h>

/* Bounded native geometry/scheduling capacities, retained until recreation. */
typedef struct {
    size_t instances, vertices, indices, parameters, runs, passes, dependencies;
} showcase_native_capacity_t;
/* Derive rounded create-time minima from a sealed frame. Return zero when the
 * bounded showcase capacities cannot hold it; no allocation or GPU work. */
int showcase_native_require(showcase_native_capacity_t *out,
    const rmgui_draw_stream_t *stream);
/* Shared source inventory plus native ordered-root, layer-shadow, blur and
 * minification surfaces. Returns zero when the bounded texture budget fails. */
int showcase_native_pools_require(showcase_pools_t *pools,
    const rmgui_draw_stream_t *stream, const rmgui_replay_external_t *external,
    size_t external_count, int width, int height);
/* Whether existing fixed storage holds a frame's geometry and schedule. */
int showcase_native_cover(const showcase_native_capacity_t *have,
    const showcase_native_capacity_t *need);
/* Build an independent native descriptor from shared texture tiers and fixed
 * frame-derived geometry limits. Native has no in-place grow API: a changed
 * capacity or texture-tier union recreates the object outside passes. */
rmgui_native_desc_t showcase_native_desc(const showcase_pools_t *pools,
    const showcase_native_capacity_t *capacity);
/* Inspection-only CPU reference provenance. Each entry stores contributor,
 * edge and source-translucency census sets, then a final-writer tag: low eight
 * bits are opcode+1 (zero untouched), bit8 unoccluded reference edge,
 * bit9 final source translucency, bit10 a mesh insertion epoch precedes this
 * writer (sticky through OVER, cleared by copies/REPLACE), bit11 the final
 * writer is an actual covered OVER after that insertion, not the insertion.
 * Production frames allocate no comparator storage. */
typedef struct {
    uint16_t *pixels;
    unsigned char *rgba, *reference, *scratch, *over_alpha;
    uint64_t sets[4096][4];
    uint16_t hash[8192];
    size_t count;
    int width, height;
} showcase_native_provenance_t;
/* Create/release viewport-sized comparator storage outside GPU work. */
showcase_native_provenance_t *showcase_native_provenance_create(int width, int height);
void showcase_native_provenance_release(showcase_native_provenance_t *p);
/* Evaluate independent per-command CPU coverage before any stream mutation.
 * Return zero on oracle/storage failure; captures never publish caller bytes. */
int showcase_native_provenance_build(showcase_native_provenance_t *p,
    const rmgui_draw_stream_t *stream,
    rmgui_rect_t (*bounds)(const rmgui_draw_stream_t *, const rmgui_draw_command_t *));
/* Stable recorded-op name for host diagnostics, including appended opcodes. */
const char *showcase_native_op_name(unsigned opcode);
#endif
