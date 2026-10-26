#ifndef NATIVE_BENCH_TRACE_H
#define NATIVE_BENCH_TRACE_H
#include "native_gpu.h"
#include "native_metrics.h"

/* Return last-frame counters, differencing only cumulative draws/submissions. */
rmgui_native_stats_t native_bench_counters(rmgui_native_stats_t before,
    rmgui_native_stats_t after);
/* Write all exposed bounded native counters as one JSON object. */
void native_bench_counters_print(FILE *out, const rmgui_native_stats_t *stats);
/* Aggregate-only row, in RGBA8 code values; depth is the maximum count of
 * translucent command coverage rectangles at a device pixel, across isolated
 * render scopes (child depths are not added to their parent composition). */
typedef struct {
    size_t translucent_overdraw_depth;
    double mae_ceiling, filtered_mae_ceiling;
} native_bench_aggregate;
/* Census a valid sealed stream and its referenced child scopes without
 * consuming it. Intersect command coverage rectangles with clip and extent;
 * immutable sampled-source alpha, tint and coverage determine translucency.
 * Rectangles conservatively include holes/AA and unknown capture/child alpha.
 * Source summaries are cached by resource and source crop, never by scene.
 * The rectangle difference sweep is O(commands + surface pixels); each unique
 * source crop is scanned once. Temporary storage is O(commands + surface
 * pixels). Returns 0 for invalid stream state, size overflow or allocation
 * failure; output unchanged.
 * The returned ceilings affect aggregate-only comparisons, never class gates. */
int native_bench_aggregate_census(const rmgui_draw_stream_t *stream,
    native_bench_aggregate *aggregate);
/* Compare top-down RGBA8 frames. Homogeneous non-geometric census uses its
 * frozen class; composed/geometry scenes without edge provenance use only the
 * explicit aggregate ceilings. aggregate must come from a successful census
 * of the compared recording. Returns the selected class, or COUNT for the
 * aggregate-only policy; report.pass is the applicable bench gate verdict. */
native_class native_bench_compare(const size_t *ops, size_t count,
    const native_bench_aggregate *aggregate, native_image reference,
    native_image candidate, native_report *report);
/* Exercise counter differencing, census edits/scope isolation, formula
 * boundaries/cap, strict class gates and source-corrupted deep-overdraw frames.
 * Returns 1 only when positive controls pass and both corruptions fail. */
int native_bench_self_check(void);
#endif
