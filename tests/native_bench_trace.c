#include "native_bench_trace.h"

rmgui_native_stats_t native_bench_counters(rmgui_native_stats_t before,
    rmgui_native_stats_t after)
{
    after.draws -= before.draws;
    after.submissions -= before.submissions;
    return after;
}

static void array_print(FILE *out, const size_t *values, size_t count)
{
    fputc('[', out);
    for (size_t i = 0; i < count; ++i) fprintf(out, "%s%zu", i ? "," : "", values[i]);
    fputc(']', out);
}

void native_bench_counters_print(FILE *out, const rmgui_native_stats_t *s)
{
    fputs("{\"commands\":", out);
    array_print(out, s->commands, RMGUI_NATIVE_OPCODE_CAPACITY);
#define FIELD(name) fprintf(out, ",\"" #name "\":%zu", s->name)
    FIELD(culled_commands); FIELD(instances); FIELD(triangles); FIELD(fringe_vertices);
    FIELD(runs); FIELD(draws); FIELD(submissions);
    FIELD(pipeline_changes); FIELD(binding_changes); FIELD(scissor_changes);
    fputs(",\"flushes\":", out); array_print(out, s->flushes, RMGUI_NATIVE_FLUSH_REASONS);
    FIELD(glyph_hits); FIELD(glyph_misses); FIELD(image_hits); FIELD(image_misses);
    FIELD(compared_bytes); FIELD(hashed_bytes); FIELD(glyph_upload_bytes);
    FIELD(image_upload_bytes); FIELD(staging_upload_bytes); FIELD(instance_upload_bytes);
    FIELD(index_upload_bytes); FIELD(retained_geometry_hits);
    fputs(",\"gpu_bytes\":", out); array_print(out, s->gpu_bytes, RMGUI_NATIVE_MEMORY_CLASSES);
    fputs(",\"peak_gpu_bytes\":", out); array_print(out, s->peak_gpu_bytes, RMGUI_NATIVE_MEMORY_CLASSES);
    FIELD(pool_slots); FIELD(pool_slots_used); FIELD(allocations); FIELD(recreations);
    FIELD(root_copies); FIELD(capture_copies); FIELD(copied_pixels);
    FIELD(layers_rendered); FIELD(layers_reused);
    FIELD(blur_chains); FIELD(blur_levels); FIELD(blur_taps); FIELD(blur_working_pixels);
    FIELD(damage_pixels); FIELD(dependency_pixels); FIELD(readbacks); FIELD(readback_bytes);
    FIELD(cpu_fallbacks); FIELD(mesh_preparations); FIELD(mesh_draws); FIELD(present_draws);
#undef FIELD
    fputc('}', out);
}

native_class native_bench_compare(const size_t *ops, size_t count,
    native_image reference, native_image candidate, native_report *report)
{
    native_class selected = NATIVE_CLASS_COUNT;
    for (size_t i = 0; i < count; ++i) {
        if (!ops[i]) continue;
        if (i >= NATIVE_CLASS_COUNT) { selected = NATIVE_CLASS_COUNT; break; }
        native_policy p = native_tolerances[i].policy;
        if (p == NATIVE_AA || p == NATIVE_LEGACY || p == NATIVE_EFFECT ||
            p == NATIVE_RELIEF || p == NATIVE_SAMPLED) {
            selected = NATIVE_CLASS_COUNT;
            break;
        }
        if (selected == NATIVE_CLASS_COUNT) selected = (native_class)i;
        else if (native_tolerances[selected].policy != p) {
            selected = NATIVE_CLASS_COUNT;
            break;
        }
    }
    /* No synthetic geometry masks or accumulated per-draw error allowances. */
    (void)native_compare(selected == NATIVE_CLASS_COUNT ? NATIVE_REPLACE : selected,
        reference, candidate, NULL, report);
    if (selected == NATIVE_CLASS_COUNT) {
        report->pass = report->pixels != 0 && report->mae <= 2.0 && report->filtered_mae <= 1.0;
        report->failed_metric = report->mae > 2.0 ? "mae" :
            report->filtered_mae > 1.0 ? "filtered_mae" : report->pixels ? "" : "input";
        report->failed_value = report->mae > 2.0 ? report->mae : report->filtered_mae;
        report->failed_threshold = report->mae > 2.0 ? 2.0 : 1.0;
    }
    return selected;
}

int native_bench_self_check(void)
{
    uint8_t reference[64] = {0}, candidate[64] = {0};
    size_t ops[NATIVE_CLASS_COUNT] = {0};
    native_report report;
    native_image a = {reference, 4, 4, 16}, b = {candidate, 4, 4, 16};
    ops[NATIVE_REPLACE] = 1;
    if (native_bench_compare(ops, NATIVE_CLASS_COUNT, a, b, &report) != NATIVE_REPLACE ||
        !report.pass) return 0;
    candidate[0] = 2;
    (void)native_bench_compare(ops, NATIVE_CLASS_COUNT, a, b, &report);
    if (report.pass) return 0;
    candidate[0] = 0;
    ops[NATIVE_GLYPH] = 1;
    if (native_bench_compare(ops, NATIVE_CLASS_COUNT, a, b, &report) != NATIVE_CLASS_COUNT ||
        !report.pass) return 0;
    for (size_t i = 0; i < sizeof candidate; ++i) candidate[i] = 16;
    (void)native_bench_compare(ops, NATIVE_CLASS_COUNT, a, b, &report);
    if (report.pass) return 0;
    rmgui_native_stats_t before = {.draws = 7, .submissions = 2, .instances = 99};
    rmgui_native_stats_t after = {.draws = 12, .submissions = 3, .instances = 4};
    rmgui_native_stats_t delta = native_bench_counters(before, after);
    return delta.draws == 5 && delta.submissions == 1 && delta.instances == 4;
}
