#include "gpu_bench.c"
#include "native_blur.h"
#include <errno.h>
#include <inttypes.h>

#define ATTR_FRAMES 120
#define ATTR_WARMUP 30
#define ATTR_SCENES 5
#define ATTR_VARIANTS 4
#define ATTR_RUNS (2u * INSTANCE_BUDGET)
#define ATTR_OUTPUT_BYTES (8L * 1024L * 1024L - 16384L)

enum { ATTR_GLYPH, ATTR_FRAME_SHADOW, ATTR_OTHER, ATTR_CLASSES };
static const char *const attr_classes[] = {"glyph", "frame-shadow", "other"};
static const char *const attr_variants[] = {
    "baseline", "ablate-glyph", "ablate-frame-shadow", "ablate-other"
};
static const char *const attr_names[] = {
    "synthetic/dense-text-translucent-windows@1x",
    "synthetic/dense-text-translucent-windows@2x",
    "showcase/SKINS@1x", "showcase/BACKDROPS@1x", "showcase/BACKDROPS@2x"
};
static const char *const attr_programs[] = {
    "CHEAP", "PAINT", "POLYGON", "BLUR", "COPY", "FIELD", "GEOMETRY", "EFFECTS"
};
typedef struct {
    size_t instances, runs, classes[ATTR_CLASSES];
    size_t members[RMGUI_NATIVE_PROGRAM_COUNT][256];
    size_t program_classes[RMGUI_NATIVE_PROGRAM_COUNT][ATTR_CLASSES];
} attr_census_t;
typedef struct {
    attr_census_t pre, post;
    size_t passes, dependencies, removed, removed_runs, split_runs;
} attr_facts_t;
typedef struct {
    sg_pass render;
    rmgui__native_pass_t native;
} attr_pass_t;
typedef struct {
    uint64_t ns[ATTR_FRAMES];
    int count, queries, available, disjoint, error, checked, pass;
    uint64_t hash, control_hash, stream_hash;
    size_t different, removed;
    size_t control_draws, control_draw_instances, draws, draw_instances;
    unsigned max_difference;
    native_report reference;
    attr_facts_t facts;
    const char *stage;
} attr_result_t;
static rmgui__native_run_t *attr_runs;
static size_t *attr_map;
static unsigned char *attr_seen, *attr_baseline;
static attr_pass_t attr_passes[1024];
static size_t attr_pass_count;
static attr_result_t attr_results[ATTR_SCENES][ATTR_VARIANTS];
static size_t attr_opcodes[ATTR_SCENES][RMGUI_CMD_COUNT];
static int attr_failed;
typedef void (*attr_query_available_fn)(GLuint, GLenum, GLuint *);
static attr_query_available_fn attr_query_available;
static size_t attr_draws, attr_draw_instances;

static void attr_trace_draw(int base, int vertices, int instances, void *user)
{
    trace_draw(base, vertices, instances, user);
    ++attr_draws;
    if (instances > 0) attr_draw_instances += (size_t)instances;
}

static void attr_trace_draw_ex(int base, int vertices, int instances, int vertex,
    int instance, void *user)
{
    (void)vertex; (void)instance;
    attr_trace_draw(base, vertices, instances, user);
}

static int attr_number(const char *text, int maximum, int minimum, int *out)
{
    char *end = NULL;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno || !*text || *end || value < minimum || value > maximum) return 0;
    *out = (int)value;
    return 1;
}

static int attr_hardware(void)
{
    char lower[sizeof gl_renderer];
    for (size_t i = 0; i < sizeof lower; ++i) {
        char c = gl_renderer[i];
        lower[i] = c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
    }
    return *lower && !strstr(lower, "swiftshader") && !strstr(lower, "llvmpipe") &&
        !strstr(lower, "softpipe") && !strstr(lower, "software") && !strstr(lower, "lavapipe");
}

static int attr_class(const rmgui__native_run_t *run, const rmgui__native_instance_t *v)
{
    unsigned kind = v->flags & RMGUI_NATIVE_KIND_MASK;
    int cheap = run->key.program == RMGUI_NATIVE_PROGRAM_CHEAP;
    if (run->key.program == RMGUI_NATIVE_PROGRAM_PAINT && v->p0[0] < 0) {
        float decoded = -v->p0[0] - 1.0f;
        if (decoded >= 0 && decoded <= RMGUI_NATIVE_QUAD_FRAME_SHADOW &&
            decoded == floorf(decoded)) {
            kind = (unsigned)decoded;
            cheap = 1;
        }
    }
    if ((run->key.program == RMGUI_NATIVE_PROGRAM_FIELD ||
         run->key.program == RMGUI_NATIVE_PROGRAM_GEOMETRY) && kind >= 8 && kind <= 13) {
        kind -= 8;
        cheap = 1;
    }
    if (cheap && kind == RMGUI_NATIVE_QUAD_GLYPH) return ATTR_GLYPH;
    if ((cheap && kind == RMGUI_NATIVE_QUAD_FRAME_SHADOW) ||
        (run->key.program == RMGUI_NATIVE_PROGRAM_BLUR &&
         kind == RMGUI_NATIVE_SURFACE_DISTANCE_FRAME)) return ATTR_FRAME_SHADOW;
    return ATTR_OTHER;
}

static void attr_count(attr_census_t *c, const rmgui__native_run_t *run,
    const rmgui__native_instance_t *v)
{
    ++c->instances;
    ++c->classes[attr_class(run, v)];
    ++c->members[run->key.program][v->flags & RMGUI_NATIVE_KIND_MASK];
    ++c->program_classes[run->key.program][attr_class(run, v)];
}

static int attr_filter(rmgui_native_t *native, int variant, attr_facts_t *facts)
{
    rmgui__native_writer_t *w = &native->writer;
    memset(facts, 0, sizeof *facts);
    if (w->instance_count > INSTANCE_BUDGET || w->run_count > INSTANCE_BUDGET ||
        w->pass_count > 1024 || w->dependency_count > 1024) return 0;
    memset(attr_seen, 0, w->instance_count);
    facts->pre.runs = w->run_count;
    facts->passes = w->pass_count;
    facts->dependencies = w->dependency_count;
    size_t count = 0;
    for (size_t i = 0; i < w->run_count; ++i) {
        const rmgui__native_run_t *run = &w->runs[i];
        if ((unsigned)run->key.program >= RMGUI_NATIVE_PROGRAM_COUNT || !run->count ||
            run->first > w->instance_count || run->count > w->instance_count - run->first)
            return 0;
        attr_map[i] = count;
        size_t start = SIZE_MAX, fragments = 0;
        for (size_t j = run->first; j < run->first + run->count; ++j) {
            if (attr_seen[j]) return 0;
            attr_seen[j] = 1;
            const rmgui__native_instance_t *v = &w->instances[j];
            attr_count(&facts->pre, run, v);
            int omit = variant && attr_class(run, v) == variant - 1;
            if (!omit) {
                attr_count(&facts->post, run, v);
                if (start == SIZE_MAX) start = j;
            }
            if (start != SIZE_MAX && (omit || j + 1 == run->first + run->count)) {
                if (count == ATTR_RUNS) return 0;
                rmgui__native_run_t retained = *run;
                retained.first = start;
                retained.count = j - start + (omit ? 0u : 1u);
                if (run->index_count && retained.count != run->count) return 0;
                attr_runs[count++] = retained;
                ++fragments;
                start = SIZE_MAX;
            }
        }
        if (!fragments) ++facts->removed_runs;
        if (fragments > 1) facts->split_runs += fragments - 1;
    }
    attr_map[w->run_count] = count;
    if (facts->pre.instances != w->instance_count) return 0;
    facts->post.runs = count;
    facts->removed = facts->pre.instances - facts->post.instances;
    if (facts->removed != (variant ? facts->pre.classes[variant - 1] : 0)) return 0;
    for (int c = 0; c < ATTR_CLASSES; ++c)
        if (facts->post.classes[c] != (variant && c == variant - 1 ? 0 : facts->pre.classes[c]))
            return 0;
    for (size_t i = 0; i < w->pass_count; ++i) {
        rmgui__native_pass_t *p = &w->passes[i];
        if (p->first_run > w->run_count || p->run_count > w->run_count - p->first_run)
            return 0;
        size_t end = attr_map[p->first_run + p->run_count];
        p->first_run = attr_map[p->first_run];
        p->run_count = end - p->first_run;
    }
    for (size_t i = 0; i < w->dependency_count; ++i) {
        if (w->dependencies[i].after_run > w->run_count) return 0;
        w->dependencies[i].after_run = attr_map[w->dependencies[i].after_run];
    }
    w->runs = attr_runs;
    w->run_count = count;
    w->run_capacity = ATTR_RUNS;
    return 1;
}

static int attr_schedule(rmgui_native_t *native, gpu_t *gpu)
{
    const rmgui__native_writer_t *w = &native->writer;
    attr_pass_count = 0;
    for (size_t i = 0; i < w->pass_count; ++i) {
        const rmgui__native_pass_t *p = &w->passes[i];
        if (p->target == RMGUI_GPU_SLOT_INVALID) continue;
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(native->store, p->target, &view) || !view.attachment.id)
            return 0;
        int seen = 0;
        for (size_t j = 0; j < attr_pass_count; ++j)
            seen |= attr_passes[j].native.target == p->target;
        if (!seen && p->load) return 0;
        attr_passes[attr_pass_count++] = (attr_pass_t){
            .render = {.attachments.colors[0] = view.attachment,
                .action.colors[0] = {.load_action = p->load ? SG_LOADACTION_LOAD : SG_LOADACTION_CLEAR,
                    .store_action = SG_STOREACTION_STORE, .clear_value = {0, 0, 0, 0}}},
            .native = *p};
    }
    if (attr_pass_count == 1024) return 0;
    attr_passes[attr_pass_count++] = (attr_pass_t){
        .render = {.attachments.colors[0] = gpu->att_r,
            .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
                .store_action = SG_STOREACTION_STORE, .clear_value = {0, 0, 0, 0}}},
        .native = {.target = RMGUI_GPU_SLOT_INVALID}};
    return 1;
}

static void attr_submit(rmgui_native_t *native)
{
    for (size_t i = 0; i < attr_pass_count; ++i) {
        const attr_pass_t *p = &attr_passes[i];
        sg_begin_pass(&p->render);
        if (p->native.target == RMGUI_GPU_SLOT_INVALID) {
            rmgui__native_frame_consume(native);
        } else if (p->native.dependency_count) {
            sg_apply_viewport(0, 0, p->native.width, p->native.height, true);
            sg_apply_scissor_rect(p->native.region.x, p->native.region.y,
                p->native.region.w, p->native.region.h, true);
            rmgui__native_blur_program_draw(native, &p->native);
        } else {
            rmgui__native_backend_draw(native, &p->native);
        }
        sg_end_pass();
    }
}

static int attr_timer_finish(attr_result_t *out, int sample)
{
    end_query(GL_TIME_ELAPSED_EXT_);
    sg_commit();
    glFinish();
    GLuint available = 0;
    GLint disjoint = 0;
    uint64_t ns = 0;
    ++out->queries;
    attr_query_available(timer_query, GL_QUERY_RESULT_AVAILABLE, &available);
    glGetIntegerv(GL_GPU_DISJOINT_EXT_, &disjoint);
    out->disjoint += disjoint != 0;
    if (!available || disjoint || glGetError() != GL_NO_ERROR) return 0;
    ++out->available;
    query_u64(timer_query, GL_QUERY_RESULT, &ns);
    if (glGetError() != GL_NO_ERROR) return 0;
    if (sample) out->ns[out->count++] = ns;
    return 1;
}

static uint64_t attr_stream_hash(const rmgui_draw_stream_t *s)
{
    uint64_t hash = output_hash((const unsigned char *)s->commands,
        s->command_count * sizeof *s->commands);
    return hash ^ output_hash(s->payload, s->payload_bytes);
}

static int attr_frame(const bench_scene_t *s, gpu_t *gpu, rmgui_native_t *native,
    int variant, int iteration, int warmup, attr_result_t *out)
{
    const char *refused = NULL;
    show_native_mode(1);
    rmgui_draw_stream_t *st = record_frame(s, &refused);
    show_native_mode(0);
    if (!st) return 0;
    uint64_t stream_hash = attr_stream_hash(st);
    if (!iteration) out->stream_hash = stream_hash;
    else if (out->stream_hash != stream_hash) { rmgui_target_discard(st); return 0; }
    native->plan_valid = native->plan_instances_valid = 0;
    rmgui_native_prepare_desc_t desc = {.width = s->width, .height = s->height,
        .transparent_initial = 1};
    out->stage = "prepare";
    size_t reads = readback_calls;
    if (rmgui_native_prepare(native, st, &desc) != RMGUI_NATIVE_OK) return 0;
    if (native->pending_stats.cpu_fallbacks || reads != readback_calls) return 0;
    rmgui__native_run_t *original_runs = native->writer.runs;
    size_t original_capacity = native->writer.run_capacity;
    attr_facts_t facts;
    out->stage = "filter";
    int ok = attr_filter(native, variant, &facts);
    if (ok && iteration && memcmp(&facts, &out->facts, sizeof facts)) ok = 0;
    if (ok && !iteration) out->facts = facts;
    if (ok) ok = attr_schedule(native, gpu);
    if (ok) {
        GLint disjoint = 0;
        glFinish();
        glGetIntegerv(GL_GPU_DISJOINT_EXT_, &disjoint);
        out->disjoint += disjoint != 0;
        ok = !disjoint && glGetError() == GL_NO_ERROR;
    }
    if (ok) {
        size_t draws_before = attr_draws, instances_before = attr_draw_instances;
        out->stage = "submit-query";
        begin_query(GL_TIME_ELAPSED_EXT_, timer_query);
        attr_submit(native);
        ok = attr_timer_finish(out, iteration > warmup);
        size_t draws = attr_draws - draws_before;
        size_t instances = attr_draw_instances - instances_before;
        if (!iteration) { out->draws = draws; out->draw_instances = instances; }
        else if (out->draws != draws || out->draw_instances != instances) ok = 0;
        if (reads != readback_calls || native->pending_stats.cpu_fallbacks) ok = 0;
    }
    if (ok && !iteration) {
        out->stage = "image-diagnostic";
        read_output(gpu);
        size_t bytes = (size_t)s->width * s->height * 4;
        out->hash = output_hash(readback_pixels, bytes);
        out->different = different_pixels(attr_baseline, readback_pixels, bytes / 4);
        for (size_t i = 0; i < bytes; ++i) {
            unsigned d = (unsigned)abs((int)attr_baseline[i] - readback_pixels[i]);
            if (d > out->max_difference) out->max_difference = d;
        }
        out->removed = facts.removed;
        out->checked = 1;
        if ((!variant || !facts.removed) && out->different) ok = 0;
    }
    native->writer.runs = original_runs;
    native->writer.run_capacity = original_capacity;
    rmgui_native_cancel(native);
    return ok;
}

static int attr_control(const bench_scene_t *s, gpu_t *gpu, rmgui_native_t *native,
    int variant, attr_result_t *out)
{
    const rmgui_fb_t *cpu = cpu_paint(s);
    size_t bytes = (size_t)s->width * s->height * 4, stride = (size_t)s->width * 4;
    memcpy(reference_pixels, cpu->pixels, bytes);
    frame_times_t times = {0};
    rmgui_native_stats_t counters = {0};
    size_t draws_before = attr_draws, instances_before = attr_draw_instances;
    if (native_frame(s, gpu, native, 1, NULL, &times, &counters) != RMGUI_NATIVE_OK ||
        counters.cpu_fallbacks || !attr_hardware()) return 0;
    out->control_draws = attr_draws - draws_before;
    out->control_draw_instances = attr_draw_instances - instances_before;
    out->control_hash = output_hash(readback_pixels, bytes);
    if (!variant) memcpy(attr_baseline, readback_pixels, bytes);
    else if (memcmp(attr_baseline, readback_pixels, bytes)) return 0;
    for (int y = 0; y < s->height; ++y)
        memcpy(readback_scratch + (size_t)y * stride,
            readback_pixels + (size_t)(s->height - 1 - y) * stride, stride);
    (void)native_bench_compare(result.info.ops, RMGUI_CMD_COUNT, &result.native.aggregate,
        (native_image){reference_pixels, s->width, s->height, stride},
        (native_image){readback_scratch, s->width, s->height, stride}, &out->reference);
    return out->reference.pass;
}

static int attr_scene_open(int scene, bench_scene_t *s)
{
    int scale = scene == 1 || scene == 4 ? 2 : 1;
    *s = (bench_scene_t){.kind = scene < 2 ? KIND_SYNTHETIC : KIND_SHOWCASE,
        .scale = scale, .width = 1180 * scale, .height = 760 * scale};
    copy_string(s->name, sizeof s->name, attr_names[scene]);
    if (scene < 2) return 1;
    if (rmgui_showcase_init(1180, 760, 100) != 0) return 0;
    if (rmgui_showcase_select_scheme("default") != 0 || rmgui_showcase_select_skin("none") != 0 ||
        (scale == 2 && rmgui_showcase_resize(2360, 1520, 200) != 0)) return 0;
    const char *label = scene == 2 ? "SKINS" : "BACKDROPS";
    s->index = -1;
    for (int page = 0; page < rmgui_showcase_page_count(); ++page)
        if (!strcmp(rmgui_showcase_page_label(page), label)) s->index = page;
    return s->index >= 0 && rmgui_showcase_select_page(s->index) == 0 &&
        rmgui_showcase_frame() == 0;
}

static void attr_measure(int scene, int variant, int frames, int warmup)
{
    attr_result_t *out = &attr_results[scene][variant];
    bench_scene_t s;
    gpu_t gpu = {0};
    rmgui_native_t *native = NULL;
    out->stage = "scene";
    int opened = attr_scene_open(scene, &s);
    memset(&result, 0, sizeof result);
    int ok = opened && size_capacity(&s) == 0;
    if (ok && !variant) memcpy(attr_opcodes[scene], result.info.ops, sizeof result.info.ops);
    if (ok && variant && memcmp(attr_opcodes[scene], result.info.ops, sizeof result.info.ops)) ok = 0;
    rmgui_native_storage_desc_t storage = {0};
    out->stage = "pool-storage";
    if (ok) ok = native_pool_storage(&s, &storage, &result.native) == RMGUI_NATIVE_OK;
    out->stage = "create";
    if (ok) ok = gpu_open(&gpu, s.width, s.height, &storage) == RMGUI_NATIVE_OK;
    if (ok) {
        sg_trace_hooks hooks = bench_trace_hooks(0);
        hooks.draw = attr_trace_draw;
        hooks.draw_ex = attr_trace_draw_ex;
        (void)sg_install_trace_hooks(&hooks);
    }
    rmgui_native_desc_t desc = {.storage = storage,
        .vertices = INSTANCE_BUDGET, .indices = 3 * INSTANCE_BUDGET,
        .parameters = INSTANCE_BUDGET, .runs = INSTANCE_BUDGET,
        .passes = 1024, .dependencies = 1024};
    desc.storage.readback = bench_readback;
    if (ok) ok = rmgui_native_create(&native, &desc) == RMGUI_NATIVE_OK;
    out->stage = "ordinary-native-reference";
    if (ok) ok = attr_control(&s, &gpu, native, variant, out);
    for (int i = 0; ok && i <= warmup + frames; ++i)
        ok = attr_frame(&s, &gpu, native, variant, i, warmup, out);
    if (ok && variant) {
        const attr_result_t *baseline = &attr_results[scene][0];
        ok = baseline->pass && !memcmp(&out->facts.pre, &baseline->facts.pre,
            sizeof out->facts.pre) && out->facts.passes == baseline->facts.passes &&
            out->facts.dependencies == baseline->facts.dependencies;
    }
    if (ok) ok = out->count == frames && out->queries == frames + warmup + 1 &&
        out->available == out->queries && !out->disjoint && out->checked &&
        out->reference.pass && (!variant || out->control_hash == attr_results[scene][0].control_hash);
    out->pass = ok;
    out->error = !ok;
    if (ok) out->stage = "complete";
    else attr_failed = 1;
    if (native) rmgui_native_release(native);
    gpu_close(&gpu);
    if (s.kind == KIND_SHOWCASE && g.ready) rmgui_showcase_shutdown();
    printf("ATTRIBUTION scene=%s variant=%s status=%s samples=%d removed=%zu stage=%s\n",
        s.name, attr_variants[variant], ok ? "PASS" : "FAIL", out->count, out->removed, out->stage);
}

static int attr_u64_order(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static void attr_json_census(const attr_census_t *c)
{
    fprintf(json, "{\"instances\":%zu,\"runs\":%zu,\"classes\":{", c->instances, c->runs);
    for (int i = 0; i < ATTR_CLASSES; ++i) {
        if (i) fputc(',', json);
        json_string(attr_classes[i]); fprintf(json, ":%zu", c->classes[i]);
    }
    fputs("},\"program_kind_membership\":[", json);
    int comma = 0;
    for (unsigned p = 0; p < RMGUI_NATIVE_PROGRAM_COUNT; ++p)
        for (unsigned k = 0; k < 256; ++k) {
            if (!c->members[p][k]) continue;
            if (comma++) fputc(',', json);
            fputs("{\"program\":", json); json_string(attr_programs[p]);
            fprintf(json, ",\"encoded_kind\":%u,\"instances\":%zu}", k, c->members[p][k]);
        }
    fputs("],\"program_class_membership\":[", json);
    comma = 0;
    for (unsigned p = 0; p < RMGUI_NATIVE_PROGRAM_COUNT; ++p)
        for (unsigned k = 0; k < ATTR_CLASSES; ++k) {
            if (!c->program_classes[p][k]) continue;
            if (comma++) fputc(',', json);
            fputs("{\"program\":", json); json_string(attr_programs[p]);
            fputs(",\"class\":", json); json_string(attr_classes[k]);
            fprintf(json, ",\"instances\":%zu}", c->program_classes[p][k]);
        }
    fputs("]}", json);
}

static void attr_json_variant(const attr_result_t *r, int variant)
{
    fputs("{\"name\":", json); json_string(attr_variants[variant]);
    fprintf(json, ",\"status\":\"%s\",\"stage\":", r->pass ? "PASS" : "FAIL");
    json_string(r->stage ? r->stage : "unavailable");
    fputs(",\"scope\":\"prepared native draw submission, pass setup/clears and scheduled GPU dependencies; excludes producer, preparation/uploads, CPU reference and image readback; driver/CPU submission starvation may remain\"", json);
    fprintf(json, ",\"timer\":{\"mechanism\":\"GL_TIME_ELAPSED_EXT\",\"available\":%s,"
        "\"queries\":%d,\"available_queries\":%d,\"disjoint\":%d,\"error\":%s,\"samples_ns\":[",
        timer_available && attr_query_available ? "true" : "false", r->queries, r->available,
        r->disjoint, r->error || !r->pass ? "true" : "false");
    for (int i = 0; i < r->count; ++i) fprintf(json, "%s%" PRIu64, i ? "," : "", r->ns[i]);
    fputs("],\"median_ns\":", json);
    if (r->count) {
        uint64_t sorted[ATTR_FRAMES];
        memcpy(sorted, r->ns, (size_t)r->count * sizeof *sorted);
        qsort(sorted, (size_t)r->count, sizeof *sorted, attr_u64_order);
        uint64_t low = sorted[(r->count - 1) / 2], high = sorted[r->count / 2];
        fprintf(json, "%.1f", (double)low / 2.0 + (double)high / 2.0);
    } else fputs("null", json);
    fputs("},\"pre\":", json); attr_json_census(&r->facts.pre);
    fputs(",\"post\":", json); attr_json_census(&r->facts.post);
    fprintf(json, ",\"submission\":{\"ordinary_draws\":%zu,\"ordinary_draw_instances\":%zu,"
        "\"variant_draws\":%zu,\"variant_draw_instances\":%zu},"
        "\"baseline_equals_ordinary\":%s",
        r->control_draws, r->control_draw_instances, r->draws, r->draw_instances,
        !variant && r->checked && !r->different && r->hash == r->control_hash ? "true" : "false");
    fprintf(json, ",\"removed_instances\":%zu,\"removed_runs\":%zu,\"split_runs\":%zu,"
        "\"passes\":%zu,\"dependencies\":%zu,\"correctness\":{\"baseline_reference_pass\":%s,"
        "\"checked\":%s,\"native_only\":%s,\"ordinary_native_fnv1a64\":\"%016" PRIx64 "\","
        "\"record_commands_payload_fnv1a64_xor\":\"%016" PRIx64 "\","
        "\"omitted_class_image\":{\"fnv1a64\":\"%016" PRIx64 "\",\"different_pixels\":%zu,"
        "\"max_channel_difference\":%u},\"reference_mae\":%.9g,\"reference_filtered_mae\":%.9g}}",
        r->facts.removed, r->facts.removed_runs, r->facts.split_runs, r->facts.passes,
        r->facts.dependencies, r->reference.pass ? "true" : "false", r->checked ? "true" : "false",
        r->pass && attr_hardware() ? "true" : "false", r->control_hash, r->stream_hash,
        r->hash, r->different, r->max_difference, r->reference.mae, r->reference.filtered_mae);
}

static int attr_digest(const char *text)
{
    if (!text || strlen(text) != 64) return 0;
    for (size_t i = 0; i < 64; ++i)
        if (!((text[i] >= '0' && text[i] <= '9') || (text[i] >= 'a' && text[i] <= 'f'))) return 0;
    return 1;
}

static void attr_json(const char *dir, int frames, int warmup, const char *digest)
{
    char path[4096];
    FATAL(snprintf(path, sizeof path, "%s/attribution.json", dir) < (int)sizeof path);
    json = fopen(path, "w");
    FATAL(json != NULL);
    fprintf(json, "{\"schema\":1,\"diagnostic_only\":true,\"frames\":%d,\"warmup\":%d,"
        "\"provenance\":\"host receipt binds revision/source/executable\",\"revision\":null,"
        "\"executable_sha256\":", frames, warmup);
    if (digest && attr_digest(digest)) json_string(digest); else fputs("null", json);
    fputs(",\"interpretation\":\"controlled class-omission differences rank candidate work; not isolated shader/fragment instruction cost, a hardware floor, or an ordinary benchmark/E2E acceptance result\","
        "\"reset\":\"fresh showcase and native renderer per variant; ordinary unmodified native control; unchanged producer each frame; native plan cache invalidated; all replay targets cleared before first use; no predecessor output\","
        "\"membership\":\"opcode counts from unchanged recording; class counts from original prepared run/instance data; encoded program/kind counts include carried CHEAP kinds; other omits other instances, not dependency tasks or pass clears\","
        "\"bounds\":{\"max_frames\":120,\"max_warmup\":30,\"scenes\":5,\"variants\":4,"
        "\"replay_intervals_max\":3020,\"ordinary_controls\":20,\"wall_alarm_seconds\":2300,"
        "\"host_timeout_seconds\":2400,\"output_bytes_max\":8388608},\"scenes\":[", json);
    for (int s = 0; s < ATTR_SCENES; ++s) {
        if (s) fputc(',', json);
        fputs("{\"name\":", json); json_string(attr_names[s]);
        fputs(",\"opcode_counts\":[", json);
        for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op)
            fprintf(json, "%s%zu", op ? "," : "", attr_opcodes[s][op]);
        fputs("],\"variants\":[", json);
        for (int v = 0; v < ATTR_VARIANTS; ++v) {
            if (v) fputc(',', json);
            attr_json_variant(&attr_results[s][v], v);
        }
        fputs("]}", json);
    }
    fprintf(json, "],\"status\":\"%s\",\"hardware_native\":%s,\"sokol_errors\":%zu,"
        "\"control_timer_disjoint\":%zu}\n", attr_failed ? "FAIL" : "PASS",
        attr_hardware() ? "true" : "false", sokol_errors, timer_disjoint);
    long bytes = ftell(json);
    FATAL(bytes >= 0 && bytes <= ATTR_OUTPUT_BYTES && !ferror(json));
    FATAL(fclose(json) == 0);
    json = NULL;
}

/** Diagnostic entrypoint: OUTDIR FRAMES WARMUP, 1..120 frames and 0..30 warmup.
 * Returns nonzero for incomplete, non-native, incorrect or unavailable timing. */
int __wrap_main(int argc, char **argv)
{
    int frames = 0, warmup = 0;
    if (argc != 4 || !attr_number(argv[2], ATTR_FRAMES, 1, &frames) ||
        !attr_number(argv[3], ATTR_WARMUP, 0, &warmup)) {
        fputs("usage: test-gpu-attribution OUTDIR FRAMES[1..120] WARMUP[0..30]\n", stderr);
        return 2;
    }
    (void)alarm(2300);
    FATAL(native_bench_self_check());
    big.commands = malloc(BIG_COMMANDS * sizeof *big.commands);
    big.payload = malloc(BIG_PAYLOAD);
    big.resources = calloc(BIG_RESOURCES, sizeof *big.resources);
    frame_pixels = malloc(MAX_BYTES); reference_pixels = malloc(MAX_BYTES);
    readback_pixels = malloc(MAX_BYTES); readback_scratch = malloc(MAX_BYTES);
    attr_baseline = malloc(MAX_BYTES);
    attr_runs = malloc(ATTR_RUNS * sizeof *attr_runs);
    attr_map = malloc((INSTANCE_BUDGET + 1u) * sizeof *attr_map);
    attr_seen = malloc(INSTANCE_BUDGET);
    FATAL(big.commands && big.payload && big.resources && frame_pixels && reference_pixels &&
        readback_pixels && readback_scratch && attr_baseline && attr_runs && attr_map && attr_seen);
    memcpy(lorem_twice, LOREM, sizeof LOREM - 1);
    memcpy(lorem_twice + sizeof LOREM - 1, LOREM, sizeof LOREM);
    context_open();
    attr_query_available = (attr_query_available_fn)eglGetProcAddress("glGetQueryObjectuivEXT");
    write_gpu_json(argv[1]);
    const char *digest = getenv("TESTLAB_EXECUTABLE_SHA256");
    if ((digest && !attr_digest(digest)) || !timer_available || !attr_query_available ||
        !attr_hardware()) attr_failed = 1;
    size_t font_bytes = 0;
    unsigned char *font_data = load_font(RMGUI_BENCH_FONT, &font_bytes);
    FATAL(rmgui_font_init(&font, font_data, font_bytes) == 0);
    if (!attr_failed)
        for (int s = 0; s < ATTR_SCENES; ++s)
            for (int v = 0; v < ATTR_VARIANTS; ++v) attr_measure(s, v, frames, warmup);
    if (sokol_errors || timer_disjoint || glGetError() != GL_NO_ERROR) attr_failed = 1;
    attr_json(argv[1], frames, warmup, digest);
    rmgui_font_fini(&font);
    free(font_data);
    context_close();
    free(attr_seen); free(attr_map); free(attr_runs); free(attr_baseline);
    free(readback_scratch); free(readback_pixels); free(reference_pixels); free(frame_pixels);
    free(big.resources); free(big.payload); free(big.commands);
    (void)alarm(0);
    return attr_failed ? 1 : 0;
}
