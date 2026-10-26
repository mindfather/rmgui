#ifndef NATIVE_BENCH_TRACE_H
#define NATIVE_BENCH_TRACE_H
#include "native_gpu.h"
#include "native_metrics.h"

/* Return last-frame counters, differencing only cumulative draws/submissions. */
rmgui_native_stats_t native_bench_counters(rmgui_native_stats_t before,
    rmgui_native_stats_t after);
/* Write all exposed bounded native counters as one JSON object. */
void native_bench_counters_print(FILE *out, const rmgui_native_stats_t *stats);
/* Compare top-down RGBA8 frames. Homogeneous non-geometric census uses its
 * frozen class; composed/geometry scenes without edge provenance use only the
 * explicit aggregate ceilings. Returns the selected class, or COUNT for the
 * aggregate-only policy; report.pass is the applicable bench gate verdict. */
native_class native_bench_compare(const size_t *ops, size_t count,
    native_image reference, native_image candidate, native_report *report);
/* Exercise cumulative-counter differencing and strict/aggregate pixel controls. */
int native_bench_self_check(void);
#endif
