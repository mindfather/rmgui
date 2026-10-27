/* GPU replay benchmark: CPU raster + texture upload versus record/prepare/consume.
 * Usage: test-gpu-bench OUTDIR FRAMES WARMUP [SCENE-SUBSTRING]. Runs from the
 * repository root (painter font path). Writes OUTDIR/gpu.json and bench.json.
 * RMGUI_BENCH_GPU_BATCH_TIMERS=1 adds gpu-batches.jsonl from separate diagnostic
 * frames, including guarded CLEAR/DONTCARE byte-parity pairs. Ordinary timing
 * series exclude diagnostics. Prints GL_RENDERER and a human table. Exit 0 iff
 * no scene or diagnostic errored or failed; REFUSED/CAPACITY scenes are nonfatal. */
#define _POSIX_C_SOURCE 200809L
#ifndef SOKOL_GLES3
#define SOKOL_GLES3
#endif
#define SOKOL_IMPL
#define SOKOL_TRACE_HOOKS
#include "gpu_replay_internal.h"
#include "gpu_replay_fx_destread.h"
#include "native_internal.h"
#include "gpu_sokol.h"
#ifndef RMGUI_GPU_REPLAY_ROUNDED_SHADER_HEADER
#define RMGUI_GPU_REPLAY_ROUNDED_SHADER_HEADER "gpu_replay_fx_rounded_glsl430_300es.h"
#endif
#include RMGUI_GPU_REPLAY_ROUNDED_SHADER_HEADER
#ifndef RMGUI_GPU_GRADIENT_SHADER_HEADER
#define RMGUI_GPU_GRADIENT_SHADER_HEADER "gpu_replay_fx_gradient_glsl430_300es.h"
#endif
#include RMGUI_GPU_GRADIENT_SHADER_HEADER
#include "rmgui_showcase_internal.h"
#include "target_effects.h"
#include "target_layer.h"
#include "target_composite.h"
#include "target_native_effects.h"
#include "target_font.h"
#include "image_fill_internal.h"
#include "mask.h"
#include "gpu/rmgui_showcase_gpu_pools.h"
#include "native_bench_trace.h"
#include "gpu/rmgui_showcase_native_mesh.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* The nine painter scenes of the record oracle, verbatim (static scenes[],
 * font, stream storage and its __wrap_malloc allocation guard). */
#define main target_record_painters_main
#include "target_record_painters.c"
#undef main
#undef W
#undef H
#undef CHECK
#undef FRAME_BYTES
#undef COMMAND_CAP
#undef RESOURCE_CAP
#include "gpu_replay_tolerances.h"

#define FATAL(x) do { if (!(x)) { fprintf(stderr, "FATAL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(2); } } while (0)
#define MAX_SAMPLES 512
#define MAX_W 2360
#define MAX_H 1520
#define MAX_BYTES ((size_t)MAX_W * MAX_H * 4)
#define BIG_COMMANDS 262144u
#define BIG_PAYLOAD (64u * 1024u * 1024u)
#define BIG_RESOURCES 8192u
#define GPU_PERSISTENT_BUDGET ((size_t)1024 * 1024 * 1024)
#define INSTANCE_BUDGET 131072u
#define GL_TIME_ELAPSED_EXT_ 0x88BF
#define RMGUI_BENCH_FONT "assets/fonts/NotoSans-Regular.ttf"
#define GL_GPU_DISJOINT_EXT_ 0x8FBB

static const rmgui_color_t BACKGROUND = {23, 53, 97, 255};
/* Probe recording's per-class slot pools; 0 keeps viewport-extent defaults. */
static showcase_pools_t bench_pools;
static int bench_pools_valid;
/* Explicit pool slots and their root pair, beyond the default image_resources slots. */
static size_t pool_slots(const rmgui_replay_desc_t *d)
{
    if (!d->image_pools) return 0;
    size_t n = 2;
    const rmgui_replay_pool_t *tiers[] = {d->image_pools, d->mask_pools, d->surface_pools};
    const size_t counts[] = {d->image_pool_count, d->mask_pool_count, d->surface_pool_count};
    for (int c = 0; c < SHOWCASE_POOL_CLASSES; ++c)
        for (size_t k = 0; k < counts[c]; ++k) n += tiers[c][k].count;
    return n;
}

/* ------------------------------------------------------------ statistics */
typedef struct { double v[MAX_SAMPLES]; int n; } series_t;
typedef struct { int n; double median, p95, min, max, mean; } summary_t;

static double now_ms(void)
{
    struct timespec ts;
    FATAL(clock_gettime(CLOCK_MONOTONIC, &ts) == 0);
    return (double)ts.tv_sec * 1e3 + (double)ts.tv_nsec / 1e6;
}

static void add(series_t *s, double x)
{
    if (s->n < MAX_SAMPLES) s->v[s->n++] = x;
}

static int by_value(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static summary_t summarize(const series_t *s)
{
    summary_t out = {0, 0, 0, 0, 0, 0};
    static double sorted[MAX_SAMPLES];
    if (s->n == 0) return out;
    memcpy(sorted, s->v, (size_t)s->n * sizeof *sorted);
    qsort(sorted, (size_t)s->n, sizeof *sorted, by_value);
    double sum = 0;
    for (int i = 0; i < s->n; ++i) sum += sorted[i];
    int rank = (95 * s->n + 99) / 100;
    out.n = s->n;
    out.median = s->n % 2 ? sorted[s->n / 2] : (sorted[s->n / 2 - 1] + sorted[s->n / 2]) / 2;
    out.p95 = sorted[rank - 1];
    out.min = sorted[0];
    out.max = sorted[s->n - 1];
    out.mean = sum / s->n;
    return out;
}

/* ------------------------------------------------------------ GL context */
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface pbuffer = EGL_NO_SURFACE;
static char gl_renderer[256], gl_vendor[256], gl_version[256], gl_sl[256], egl_vendor[256], egl_version[64];
typedef void (*gen_queries_fn)(GLsizei, GLuint *);
typedef void (*begin_query_fn)(GLenum, GLuint);
typedef void (*end_query_fn)(GLenum);
typedef void (*query_u64_fn)(GLuint, GLenum, uint64_t *);
static gen_queries_fn gen_queries;
static begin_query_fn begin_query;
static end_query_fn end_query;
static query_u64_fn query_u64;
static GLuint timer_query;
static int timer_available, timer_active;
static size_t timer_disjoint;

static void copy_string(char *dst, size_t cap, const char *src)
{
    snprintf(dst, cap, "%s", src ? src : "");
}

static int has_extension(const char *name)
{
    GLint count = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; ++i) {
        const char *e = (const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i);
        if (e && strcmp(e, name) == 0) return 1;
    }
    return 0;
}

static void context_open(void)
{
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    FATAL(platform != NULL);
    display = platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    EGLint major = 0, minor = 0, count = 0;
    FATAL(display != EGL_NO_DISPLAY && eglInitialize(display, &major, &minor));
    copy_string(egl_vendor, sizeof egl_vendor, eglQueryString(display, EGL_VENDOR));
    copy_string(egl_version, sizeof egl_version, eglQueryString(display, EGL_VERSION));
    const EGLint config_args[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    const EGLint context_args[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    const EGLint surface_args[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLConfig config;
    FATAL(eglBindAPI(EGL_OPENGL_ES_API));
    FATAL(eglChooseConfig(display, config_args, &config, 1, &count) && count == 1);
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_args);
    pbuffer = eglCreatePbufferSurface(display, config, surface_args);
    FATAL(context != EGL_NO_CONTEXT && pbuffer != EGL_NO_SURFACE);
    FATAL(eglMakeCurrent(display, pbuffer, pbuffer, context));
    copy_string(gl_renderer, sizeof gl_renderer, (const char *)glGetString(GL_RENDERER));
    copy_string(gl_vendor, sizeof gl_vendor, (const char *)glGetString(GL_VENDOR));
    copy_string(gl_version, sizeof gl_version, (const char *)glGetString(GL_VERSION));
    copy_string(gl_sl, sizeof gl_sl, (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION));
    if (has_extension("GL_EXT_disjoint_timer_query")) {
        gen_queries = (gen_queries_fn)eglGetProcAddress("glGenQueriesEXT");
        begin_query = (begin_query_fn)eglGetProcAddress("glBeginQueryEXT");
        end_query = (end_query_fn)eglGetProcAddress("glEndQueryEXT");
        query_u64 = (query_u64_fn)eglGetProcAddress("glGetQueryObjectui64vEXT");
        timer_available = gen_queries && begin_query && end_query && query_u64;
    }
    if (timer_available) {
        GLint disjoint = 0;
        gen_queries(1, &timer_query);
        glGetIntegerv(GL_GPU_DISJOINT_EXT_, &disjoint); /* clears the flag */
        timer_available = glGetError() == GL_NO_ERROR && timer_query != 0;
    }
    printf("GL_RENDERER=%s\nGL_VENDOR=%s\nGL_VERSION=%s\nEGL_VERSION=%s EGL_VENDOR=%s\n"
        "GPU_TIMER=%s\n", gl_renderer, gl_vendor, gl_version, egl_version, egl_vendor,
        timer_available ? "GL_EXT_disjoint_timer_query GL_TIME_ELAPSED_EXT" : "unavailable");
    fflush(stdout);
}

static void context_close(void)
{
    (void)eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    (void)eglDestroySurface(display, pbuffer);
    (void)eglDestroyContext(display, context);
    (void)eglTerminate(display);
}

/* Bracket every GL command of one frame; read after glFinish. */
static void timer_begin(void)
{
    timer_active = timer_available;
    if (timer_active) begin_query(GL_TIME_ELAPSED_EXT_, timer_query);
}

static void timer_end(void)
{
    if (timer_active) end_query(GL_TIME_ELAPSED_EXT_);
}

/* After glFinish: GPU ms, or -1 when unavailable or disjoint. */
static double timer_read(void)
{
    if (!timer_active) return -1;
    timer_active = 0;
    uint64_t ns = 0;
    GLint disjoint = 0;
    query_u64(timer_query, GL_QUERY_RESULT, &ns);
    glGetIntegerv(GL_GPU_DISJOINT_EXT_, &disjoint);
    if (disjoint) { ++timer_disjoint; return -1; }
    return (double)ns / 1e6;
}

/* ------------------------------------------------------------ sokol trace */
static size_t traced_draws, traced_pipelines, traced_passes, traced_copies, sokol_errors;
static size_t readback_calls;

static void logger(const char *tag, uint32_t level, uint32_t item, const char *message,
    uint32_t line, const char *file, void *user)
{
    (void)user;
    if (level <= 1) ++sokol_errors;
    fprintf(stderr, "%s level=%u item=%u %s (%s:%u)\n", tag, (unsigned)level, (unsigned)item,
        message ? message : "", file ? file : "", (unsigned)line);
}
static void trace_draw(int b, int c, int i, void *u) { (void)b; (void)c; (void)i; (void)u; ++traced_draws; }
static void trace_draw_ex(int b, int c, int i, int v, int n, void *u) { (void)v; (void)n; trace_draw(b, c, i, u); }
static void trace_pipeline(sg_pipeline p, void *u) { (void)p; (void)u; ++traced_pipelines; }
static void trace_pass(const sg_pass *p, void *u) { (void)p; (void)u; ++traced_passes; }
static void trace_copy(const sg_copy_buffer_to_image_desc *d, void *u) { (void)d; (void)u; ++traced_copies; }

/* Timestamp pairs may coexist with the frame's GL_TIME_ELAPSED query.
 * Trace callbacks precede sokol's GL calls: the next callback closes a draw
 * before any subsequent GL work. Pass-begin spans include attachment setup
 * and the clear, not only the driver's clear instruction. */
#define BATCH_TIMER_RECORDS 8192
#define BATCH_TIMER_SAMPLES 3
#define BATCH_JSON_BYTES (5u * 1024u * 1024u)
#define BATCH_JSON_RESERVE 8192u
#define BATCH_LOG_BYTES (1024u * 1024u)
#define BATCH_LOG_RESERVE 65536u
#define BATCH_LOG_LINE_BYTES 1536
#define GL_TIMESTAMP_EXT_ 0x8E28
#define GL_QUERY_COUNTER_BITS_EXT_ 0x8864
typedef void (*query_counter_fn)(GLuint, GLenum);
typedef void (*get_query_fn)(GLenum, GLenum, GLint *);
typedef void (*delete_queries_fn)(GLsizei, const GLuint *);
typedef struct {
    size_t first, count, pass;
    unsigned opcode;
    int instances, clear, is_pass;
    GLuint pipeline, attachment;
    uint64_t ns;
} batch_timer_record_t;
typedef struct { GLuint id; char label[96]; } batch_timer_label_t;
static int batch_timer_enabled, batch_timer_available, batch_timer_bits;
static const char *batch_timer_reason = "timestamp queries unavailable";
static const char *batch_renderer_class;
static query_counter_fn batch_query_counter;
static delete_queries_fn batch_delete_queries;
static GLuint *batch_queries;
static batch_timer_record_t *batch_records;
static batch_timer_label_t batch_shaders[64], batch_pipelines[128];
static size_t batch_shader_count, batch_pipeline_count;
static size_t batch_count, batch_dropped, batch_pending, batch_pass;
static size_t batch_first;
static sg_pipeline batch_pipeline;
static GLuint batch_attachment;
static unsigned batch_opcode;
static rmgui_replay_t *batch_replay;
static rmgui_native_t *batch_native;
static int native_profile_only;
static FILE *batch_json;
static rmgui_draw_stream_t *batch_pinned_stream;
static int batch_no_clear;
static unsigned char *batch_reference_pixels;
static size_t batch_diagnostic_failures;
static rmgui_draw_stream_t *batch_cloned_streams;
static rmgui_draw_resource_t *batch_cloned_resources;
static size_t batch_clone_capacity, batch_cloned_stream_count, batch_cloned_resource_count;
static int batch_json_full;
static size_t batch_json_frames, batch_json_batches, batch_json_omitted_frames, batch_json_omitted_batches;
static size_t batch_log_bytes, batch_log_lines;
enum { BATCH_BASIC = RMGUI_CMD_COUNT, BATCH_GENERAL, BATCH_INFRASTRUCTURE, BATCH_OUTPUT_CLEAR,
    BATCH_OUTPUT_BEGIN, BATCH_OFFSCREEN_CLEAR, BATCH_OFFSCREEN_BEGIN, BATCH_CATEGORY_COUNT };
typedef struct { uint64_t ns; size_t records, draws, instances; } batch_sum_t;
typedef struct {
    batch_sum_t sums[BATCH_CATEGORY_COUNT];
    size_t samples, valid_samples, eligible_samples, dropped, omitted_frames, omitted_batches;
    unsigned parity_bits;
    const char *status;
} batch_log_totals_t;

static const char *batch_label(const batch_timer_label_t *labels, size_t count, GLuint id)
{
    for (size_t i = 0; i < count; ++i)
        if (labels[i].id == id) return labels[i].label;
    return "unidentified";
}

static void batch_trace_shader(const sg_shader_desc *desc, sg_shader shader, void *user)
{
    (void)user;
    FATAL(batch_shader_count < sizeof batch_shaders / sizeof *batch_shaders);
    batch_timer_label_t *label = &batch_shaders[batch_shader_count++];
    label->id = shader.id;
    copy_string(label->label, sizeof label->label, desc->label);
}

static void batch_trace_make_pipeline(const sg_pipeline_desc *desc, sg_pipeline pipeline, void *user)
{
    (void)user;
    FATAL(batch_pipeline_count < sizeof batch_pipelines / sizeof *batch_pipelines);
    batch_timer_label_t *label = &batch_pipelines[batch_pipeline_count++];
    label->id = pipeline.id;
    copy_string(label->label, sizeof label->label, desc->label ? desc->label :
        batch_label(batch_shaders, batch_shader_count, desc->shader.id));
}

static void batch_boundary(void)
{
    if (batch_pending == SIZE_MAX) return;
    batch_query_counter(batch_queries[batch_pending * 2 + 1], GL_TIMESTAMP_EXT_);
    batch_pending = SIZE_MAX;
}

static batch_timer_record_t *batch_start(void)
{
    batch_boundary();
    if (batch_count == BATCH_TIMER_RECORDS) { ++batch_dropped; return NULL; }
    batch_pending = batch_count++;
    batch_timer_record_t *record = &batch_records[batch_pending];
    *record = (batch_timer_record_t){.first = SIZE_MAX, .pass = batch_pass,
        .opcode = RMGUI_CMD_COUNT, .attachment = batch_attachment};
    batch_query_counter(batch_queries[batch_pending * 2], GL_TIMESTAMP_EXT_);
    return record;
}

static void batch_trace_draw(int base, int count, int instances, void *user)
{
    trace_draw(base, count, instances, user);
    batch_timer_record_t *record = batch_start();
    if (!record) return;
    record->instances = instances;
    record->pipeline = batch_pipeline.id;
    record->opcode = batch_opcode;
    size_t available = batch_native ? batch_native->writer.instance_count :
        batch_replay ? batch_replay->draw_count : 0;
    if (batch_first != SIZE_MAX && batch_first <= available && instances > 0 &&
        (size_t)instances <= available - batch_first) {
        record->first = batch_first;
        record->count = (size_t)instances;
    } else if (!strcmp(batch_label(batch_pipelines, batch_pipeline_count, batch_pipeline.id),
            "rmgui-layer-shadow")) {
        record->opcode = RMGUI_CMD_LAYER_SHADOW;
    }
}

static void batch_trace_draw_ex(int base, int count, int instances, int vertex, int instance, void *user)
{
    (void)vertex;
    size_t first = batch_first;
    size_t available = batch_native ? batch_native->writer.instance_count :
        batch_replay ? batch_replay->draw_count : 0;
    if (batch_first != SIZE_MAX && batch_first <= available && instance >= 0 &&
        (size_t)instance <= available - batch_first)
        batch_first += (size_t)instance;
    else batch_first = SIZE_MAX;
    batch_trace_draw(base, count, instances, user);
    batch_first = first;
}

static void batch_trace_pipeline(sg_pipeline pipeline, void *user)
{
    batch_boundary();
    trace_pipeline(pipeline, user);
    batch_pipeline = pipeline;
    batch_opcode = RMGUI_CMD_COUNT;
}

static void batch_trace_bindings(const sg_bindings *bindings, void *user)
{
    (void)user;
    batch_boundary();
    batch_first = SIZE_MAX;
    batch_opcode = RMGUI_CMD_COUNT;
    int offset = bindings->vertex_buffer_offsets[1];
    if (batch_native) {
        if (bindings->vertex_buffers[1].id == batch_native->instance_buffer.id && offset >= 0 &&
            (size_t)offset % sizeof(rmgui__native_instance_t) == 0 &&
            (size_t)offset / sizeof(rmgui__native_instance_t) < batch_native->writer.instance_count)
            batch_first = (size_t)offset / sizeof(rmgui__native_instance_t);
        return;
    }
    if (bindings->vertex_buffers[1].id == batch_replay->instances.id && offset >= 0 &&
        (size_t)offset % sizeof(replay_vertex_t) == 0 &&
        (size_t)offset / sizeof(replay_vertex_t) < batch_replay->draw_count)
        batch_first = (size_t)offset / sizeof(replay_vertex_t);
}

static void batch_trace_uniforms(int slot, const sg_range *data, void *user)
{
    (void)user;
    batch_boundary();
    const char *label = batch_label(batch_pipelines, batch_pipeline_count, batch_pipeline.id);
    if (!strcmp(label, "rmgui-rounded") && slot == UB_rmgui_fx_rounded_rounded_params) {
        FATAL(data->ptr && data->size == sizeof(rmgui_fx_rounded_rounded_params_t));
        float kind;
        memcpy(&kind, (const unsigned char *)data->ptr +
            offsetof(rmgui_fx_rounded_rounded_params_t, settings), sizeof kind);
        FATAL(kind == 0.0f || kind == 1.0f || kind == 2.0f);
        batch_opcode = kind == 0.0f ? RMGUI_CMD_STROKE_ROUNDED :
            kind == 1.0f ? RMGUI_CMD_GLOW_ROUNDED : RMGUI_CMD_FRAME_SHADOW;
    } else if (!strcmp(label, "rmgui-gradient") && slot == UB_rmgui_gradient_gradient_fragment) {
        FATAL(data->ptr && data->size == sizeof(rmgui_gradient_gradient_fragment_t));
        int radial;
        memcpy(&radial, (const unsigned char *)data->ptr +
            offsetof(rmgui_gradient_gradient_fragment_t, options_bits), sizeof radial);
        FATAL(radial == 0 || radial == 1);
        batch_opcode = radial ? RMGUI_CMD_GRADIENT_RADIAL : RMGUI_CMD_GRADIENT_LINEAR;
    }
}

static void batch_trace_rect(int x, int y, int width, int height, bool top, void *user)
{
    (void)x; (void)y; (void)width; (void)height; (void)top; (void)user;
    batch_boundary();
}

static void batch_trace_pass(const sg_pass *pass, void *user)
{
    trace_pass(pass, user);
    ++batch_pass;
    batch_first = SIZE_MAX;
    batch_pipeline = (sg_pipeline){0};
    batch_opcode = RMGUI_CMD_COUNT;
    batch_attachment = pass->attachments.colors[0].id;
    batch_timer_record_t *record = batch_start();
    if (!record) return;
    record->is_pass = 1;
    record->clear = pass->action.colors[0].load_action == SG_LOADACTION_CLEAR;
}

static void batch_trace_end(void *user)
{
    (void)user;
    batch_boundary();
}

static void batch_trace_copy(const sg_copy_buffer_to_image_desc *desc, void *user)
{
    batch_boundary();
    trace_copy(desc, user);
}

static sg_trace_hooks bench_trace_hooks(int diagnostic)
{
    sg_trace_hooks hooks = {.draw = trace_draw, .draw_ex = trace_draw_ex,
        .apply_pipeline = trace_pipeline, .begin_pass = trace_pass, .copy_buffer_to_image = trace_copy};
    if (batch_timer_enabled) {
        hooks.make_shader = batch_trace_shader;
        hooks.make_pipeline = batch_trace_make_pipeline;
    }
    if (diagnostic) {
        hooks.draw = batch_trace_draw;
        hooks.draw_ex = batch_trace_draw_ex;
        hooks.apply_pipeline = batch_trace_pipeline;
        hooks.begin_pass = batch_trace_pass;
        hooks.copy_buffer_to_image = batch_trace_copy;
        hooks.apply_bindings = batch_trace_bindings;
        hooks.apply_uniforms = batch_trace_uniforms;
        hooks.apply_viewport = batch_trace_rect;
        hooks.apply_scissor_rect = batch_trace_rect;
        hooks.end_pass = batch_trace_end;
        hooks.commit = batch_trace_end;
    }
    return hooks;
}

/* ------------------------------------------------------------ scenes */
enum { KIND_PAINTER, KIND_MIXED, KIND_SYNTHETIC, KIND_SHOWCASE };
static const char *const KIND_NAMES[] = {"painter", "mixed", "synthetic", "showcase"};
typedef struct {
    int kind, index, scale, width, height;
    char name[96];
} bench_scene_t;

static int mesh_scene(const bench_scene_t *s)
{
    return s->kind == KIND_SHOWCASE && strstr(s->name, "/TASKBAR") != NULL;
}

static int mesh_animated(const bench_scene_t *s)
{
    return mesh_scene(s) && strstr(s->name, "-hover") != NULL;
}

static void mesh_step(const bench_scene_t *s)
{
    if (mesh_animated(s)) (void)rmgui_showcase_advance(17);
}

typedef struct {
    rmgui_draw_stream_t stream;
    rmgui_draw_command_t *commands;
    unsigned char *payload;
    rmgui_draw_resource_t *resources;
} big_t;
static big_t big;
static unsigned char *frame_pixels, *reference_pixels, *readback_pixels, *readback_scratch;

static rmgui_target_t big_target(int width, int height)
{
    big.stream = (rmgui_draw_stream_t){.commands = big.commands, .command_capacity = BIG_COMMANDS,
        .resources = big.resources, .resource_capacity = BIG_RESOURCES,
        .payload = big.payload, .payload_capacity = BIG_PAYLOAD};
    return rmgui_target_record(&big.stream, width, height);
}

/* All-families mixed frame: the twenty cells of tests/gpu_replay_mixed.c. */
#define MX_CW 64
#define MX_CH 56
#define MX_W (MX_CW * 5)
#define MX_H (MX_CH * 4)
static const unsigned MX_OPS[20] = {RMGUI_CMD_RECT, RMGUI_CMD_GLYPH, RMGUI_CMD_NINE_SHADE,
    RMGUI_CMD_STROKE_ROUNDED, RMGUI_CMD_GLOW_ROUNDED, RMGUI_CMD_FRAME_SHADOW,
    RMGUI_CMD_FRAME_SHADOW, RMGUI_CMD_GRADIENT_LINEAR, RMGUI_CMD_GRADIENT_RADIAL,
    RMGUI_CMD_BACKDROP_RADIAL, RMGUI_CMD_BACKDROP_NOISE, RMGUI_CMD_BACKDROP_TILE,
    RMGUI_CMD_EMBOSS, RMGUI_CMD_PARTICLES, RMGUI_CMD_MASK_FILL, RMGUI_CMD_INVERT,
    RMGUI_CMD_CAPTURE, RMGUI_CMD_LAYER, RMGUI_CMD_LAYER_SHADOW, RMGUI_CMD_COMPOSITE};
typedef struct {
    rmgui_draw_stream_t stream;
    rmgui_draw_command_t commands[256];
    rmgui_draw_resource_t resources[64];
    union { max_align_t align; unsigned char bytes[131072]; } payload;
} small_recording_t;
static small_recording_t mx_children[2];
static unsigned char mx_child_bytes[18 * 14 * 4], mx_capture_bytes[2][16 * 12 * 4];
static unsigned char mx_picture_bytes[8 * 7 * 4], mx_mask_bytes[9 * 7];
static rmgui_fb_t mx_picture = {8, 7, mx_picture_bytes};
static rmgui_fb_t mx_captures[2] = {{16, 12, mx_capture_bytes[0]}, {16, 12, mx_capture_bytes[1]}};
static rmgui_mask_t mx_shape = {9, 7, mx_mask_bytes};
static rmgui_backdrop_palette_t mx_palettes[2];

static void mx_fixtures(void)
{
    for (int n = 0; n < 2; ++n) for (int i = 0; i < 256; ++i)
        mx_palettes[n].colors[i] = (rmgui_color_t){(uint8_t)(i * 73 + n * 11),
            (uint8_t)(i * 31 + n * 67), (uint8_t)(i * 113 + n * 19), (uint8_t)(i * 17 + 23)};
    for (int i = 0; i < 56; ++i) {
        unsigned a = (unsigned)(i * 37 + 11) % 256;
        mx_picture_bytes[i * 4] = (uint8_t)((unsigned)(i * 19 % 256) * a / 255);
        mx_picture_bytes[i * 4 + 1] = (uint8_t)((unsigned)(i * 67 % 256) * a / 255);
        mx_picture_bytes[i * 4 + 2] = (uint8_t)((unsigned)(i * 43 % 256) * a / 255);
        mx_picture_bytes[i * 4 + 3] = (uint8_t)a;
    }
    for (int i = 0; i < 63; ++i) mx_mask_bytes[i] = (uint8_t)(i * 37 + 11);
}

static rmgui_color_t mx_ink(int index)
{
    return index ? (rmgui_color_t){31, 193, 87, 149} : (rmgui_color_t){213, 47, 113, 191};
}

static void mx_layer(rmgui_target_t *t, size_t i, rmgui_rect_t rect, rmgui_rect_t clip)
{
    memset(mx_child_bytes, 0, sizeof mx_child_bytes);
    rmgui_fb_t fb = {18, 14, mx_child_bytes};
    rmgui_target_t child;
    if (t->kind == RMGUI_TARGET_CPU) {
        child = rmgui_target_cpu(&fb);
    } else {
        small_recording_t *r = &mx_children[i == 18];
        memset(r, 0, sizeof *r);
        r->stream = (rmgui_draw_stream_t){.commands = r->commands, .command_capacity = 256,
            .resources = r->resources, .resource_capacity = 64,
            .payload = r->payload.bytes, .payload_capacity = sizeof r->payload.bytes};
        child = rmgui_target_record(&r->stream, 18, 14);
    }
    rmgui_draw_fill_rect_to(&child, (rmgui_rect_t){0, 0, 18, 14}, mx_ink(0));
    rmgui_draw_fill_rect_to(&child, (rmgui_rect_t){1, 1, 6, 4}, (rmgui_color_t){17, 239, 53, 255});
    rmgui_draw_fill_rect_to(&child, (rmgui_rect_t){11, 8, 7, 6}, (rmgui_color_t){31, 61, 229, 173});
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    transform.scale_x_q16 = 98304; transform.scale_y_q16 = 81920;
    transform.offset_x_q16 = 16384; transform.offset_y_q16 = 32768;
    transform.filter = RMGUI_LAYER_FILTER_BILINEAR;
    transform.opacity = 183;
    rmgui_layer_shadow_t shadow = {.offset_x = 7, .offset_y = 5, .corner_radius = 2,
        .blur_px = 4, .color = {19, 31, 71, 173}, .mode = RMGUI_DRAW_MODE_OVER};
    rect.w = 18; rect.h = 14;
    FATAL(rmgui_layer_composite_to(t, &child, rect, clip, &transform, i == 18 ? &shadow : NULL) == 0);
}

static void mx_cell(rmgui_target_t *t, size_t i, rmgui_fb_t *captured)
{
    rmgui_rect_t box = {(int)(i % 5) * MX_CW, (int)(i / 5) * MX_CH, MX_CW, MX_CH};
    rmgui_rect_t clip = {box.x + 8, box.y + 8, 44, 39}, base = {box.x + 5, box.y + 7, 45, 35};
    rmgui_draw_point_t from = {(box.x + 9) * 65536 + 113, (box.y + 11) * 65536 + 321};
    rmgui_draw_point_t to = {(box.x + 43) * 65536 + 173, (box.y + 35) * 65536 + 711};
    rmgui_corner_radii_t radii = {9, 4, 13, 17};
    rmgui_nine_patch_t nine = {{2, 1, 2, 2}, 1, 1, 0};
    rmgui_rect_t src = {0, 0, 8, 7};
    unsigned op = MX_OPS[i];
    int count = op == RMGUI_CMD_RECT ||
        (op >= RMGUI_CMD_STROKE_ROUNDED && op <= RMGUI_CMD_FRAME_SHADOW) ? 2 : 1;
    for (int n = 0; n < count; ++n) {
        rmgui_rect_t rect = base;
        rect.x += n * 3; rect.y += n * 2;
        rmgui_color_t c = mx_ink(n);
        rmgui_gradient_stop_t stops[] = {{0, c}, {23117, mx_ink(!n)}, {65535, {7, 31, 211, 91}}};
        switch (op) {
        case RMGUI_CMD_RECT: rmgui_draw_fill_rect_to(t, rmgui_rect_intersect(rect, clip), c); break;
        case RMGUI_CMD_GLYPH:
            rmgui_font_draw_to(&font, t, clip, box.x + 7 + n * 3, box.y + 13 + n * 4, "GPU", 3, 18, c);
            break;
        case RMGUI_CMD_NINE_SHADE:
            FATAL(rmgui__draw_nine_patch_bevel_to(t, clip, rect, &mx_picture, src, &nine, 173, c,
                mx_ink(!n), (rmgui_color_t){17, 43, 79, 181}) == 0);
            break;
        case RMGUI_CMD_STROKE_ROUNDED:
            FATAL(rmgui_draw_stroke_rounded_to(t, clip, rect, radii, 98305, c, RMGUI_DRAW_MODE_OVER) == 0);
            break;
        case RMGUI_CMD_GLOW_ROUNDED:
            FATAL(rmgui_draw_glow_rounded_to(t, clip, rect, radii, 7, c, RMGUI_DRAW_MODE_OVER) == 0);
            break;
        case RMGUI_CMD_FRAME_SHADOW: rmgui_draw_frame_shadow_to(t, rect, clip, 11, i == 6 ? 0 : 7, c); break;
        case RMGUI_CMD_GRADIENT_LINEAR:
            FATAL(rmgui_gradient_linear_to(t, clip, rect, from, to, stops, 3, RMGUI_DRAW_MODE_OVER) == 0);
            break;
        case RMGUI_CMD_GRADIENT_RADIAL:
            FATAL(rmgui_gradient_radial_to(t, clip, rect, to, 27 * 65536, 19 * 65536, stops, 3,
                RMGUI_DRAW_MODE_OVER) == 0);
            break;
        case RMGUI_CMD_BACKDROP_RADIAL:
            rmgui_backdrop_radial_to(t, rmgui_rect_intersect(rect, clip), box.x + 19 + n * 9,
                box.y + 21, 31, &mx_palettes[n], RMGUI_DRAW_MODE_OVER);
            break;
        case RMGUI_CMD_BACKDROP_NOISE:
            rmgui_backdrop_noise_to(t, rmgui_rect_intersect(rect, clip), 0xabcdef09u + (unsigned)n * 919u,
                3, -47, 31, &mx_palettes[n], RMGUI_DRAW_MODE_OVER);
            break;
        case RMGUI_CMD_BACKDROP_TILE:
            rmgui_backdrop_tile_shaped_to(t, rmgui_rect_intersect(rect, clip), &mx_picture,
                -15 + n * 3, 17 - n * 5, &mx_shape, RMGUI_DRAW_MODE_OVER);
            break;
        case RMGUI_CMD_EMBOSS:
            rmgui_draw_emboss_to(t, rect, &mx_shape, 3, (rmgui_emboss_direction_t)(n ? 5 : 1),
                (rmgui_emboss_relief_t)n, c, mx_ink(!n), clip);
            break;
        case RMGUI_CMD_PARTICLES: {
            rmgui_particle_t pool[3];
            for (int p = 0; p < 3; ++p) pool[p] = (rmgui_particle_t){
                .x_q16 = (box.x + 19 + p * 8) * 65536 + 17331,
                .y_q16 = (box.y + 23 + p * 4) * 65536 - 8313,
                .vx_q16 = (83 - p * 27) * 65536, .vy_q16 = (p * 23 - 38) * 65536,
                .spin_turns_q16 = p * 7133, .age_ms = (uint16_t)(p * 53), .life_ms = 721,
                .w = (uint8_t)(17 - p * 2), .h = (uint8_t)(13 - p), .shape = (uint8_t)p, .color = c};
            rmgui_particle_paint_to(t, clip, pool, 3, RMGUI_DRAW_MODE_OVER, RMGUI_MOTION_EASE_IN_OUT_QUAD, 137);
            break;
        }
        case RMGUI_CMD_MASK_FILL: rmgui_mask_fill_to(t, rect, clip, &mx_shape, c); break;
        case RMGUI_CMD_INVERT:
            rmgui_draw_fill_rect_to(t, rect, (rmgui_color_t){37, 71, 109, 255});
            rmgui_invert_to(t, rect, clip);
            break;
        case RMGUI_CMD_CAPTURE: {
            rmgui_rect_t area = {box.x + 5, box.y + 9, 16, 12};
            rmgui_draw_fill_rect_to(t, area, (rmgui_color_t){211, 37, 83, 255});
            rmgui_draw_fill_rect_to(t, (rmgui_rect_t){area.x + 1, area.y + 2, 5, 3}, (rmgui_color_t){17, 239, 53, 255});
            rmgui_draw_fill_rect_to(t, (rmgui_rect_t){area.x + 9, area.y + 7, 6, 4}, (rmgui_color_t){31, 61, 229, 255});
            rmgui_capture_to(t, area, captured);
            rmgui_draw_fill_rect_to(t, area, (rmgui_color_t){71, 13, 193, 255});
            rmgui_fb_composite_to(t, captured, (rmgui_rect_t){0, 0, 16, 12},
                (rmgui_rect_t){box.x + 29, box.y + 27, 16, 12}, box, box, 0, NULL, box, 0,
                (rmgui_color_t){255, 255, 255, 255});
            break;
        }
        case RMGUI_CMD_LAYER: case RMGUI_CMD_LAYER_SHADOW: mx_layer(t, i, rect, clip); break;
        case RMGUI_CMD_COMPOSITE:
            rmgui_fb_composite_to(t, &mx_picture, src, rect, clip, rect, 6, &mx_shape, rect, 0, c);
            break;
        default: FATAL(0);
        }
    }
}

static void mx_paint(rmgui_target_t *t, rmgui_fb_t *captured)
{
    if (t->kind == RMGUI_TARGET_RECORD) FATAL(rmgui_font_prepare_to(&font, t, "GPU", 3, 18) == 0);
    rmgui_fb_clear_to(t, (rmgui_color_t){23, 53, 97, 255});
    for (size_t i = 0; i < 20; ++i) {
        rmgui_rect_t box = {(int)(i % 5) * MX_CW, (int)(i / 5) * MX_CH, MX_CW, MX_CH};
        rmgui_draw_fill_rect_to(t, (rmgui_rect_t){box.x + 12, box.y + 15, 31, 24},
            (rmgui_color_t){47, 131, 197, 255});
        mx_cell(t, i, captured);
    }
}

/* Synthetic worst case: a dense text page under 24 translucent shadowed windows. */
static const char LOREM[] = "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do "
    "eiusmod tempor incididunt ut labore et dolore magna aliqua. Ut enim ad minim veniam, "
    "quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat. "
    "Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat "
    "nulla pariatur. Excepteur sint occaecat cupidatat non proident, sunt in culpa qui "
    "officia deserunt mollit anim id est laborum. 0123456789 WgQjy {}[]()<>|/\\?!@#$%^&*";
/* LOREM twice, so every rotated row start has a full line of text after it. */
static char lorem_twice[2 * sizeof LOREM];

static void synthetic_paint(rmgui_target_t *t, int s)
{
    int width = t->width, height = t->height, body = 13 * s;
    rmgui_rect_t all_rect = {0, 0, width, height};
    rmgui_style_resolved_t rs;
    FATAL(rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_WINDOW, 0, 14 * s,
        100 * s, &rs) == 0);
    rs.shadow = (rmgui_color_t){0, 0, 0, 110};
    rs.shadow_blur = 12 * s; rs.shadow_radius = 6 * s; rs.shadow_offset_y = 4 * s;
    if (t->kind == RMGUI_TARGET_RECORD) {
        FATAL(rmgui_font_prepare_to(&font, t, ascii, 95, body) == 0);
        FATAL(rmgui_font_prepare_to(&font, t, ascii, 95, rs.font_px) == 0);
    }
    rmgui_fb_clear_to(t, (rmgui_color_t){236, 239, 244, 255});
    size_t text = sizeof LOREM - 1;
    int line = rmgui_font_line_height(body), row = 0;
    for (int y = 2 * s; y < height; y += line, ++row) {
        size_t start = (size_t)(row * 37) % text;
        size_t length = rmgui_font_fit(&font, lorem_twice + start, text, body, width - 8 * s);
        rmgui_font_draw_to(&font, t, all_rect, 4 * s, y, lorem_twice + start, length, body,
            (rmgui_color_t){31, 35, 41, 255});
    }
    for (int i = 0; i < 24; ++i) {
        char title[48];
        int n = snprintf(title, sizeof title, "Window %02d translucent with shadow", i);
        FATAL(n > 0 && (size_t)n < sizeof title);
        rmgui_rect_t frame = {(i % 6) * width / 7 + (i / 6) * 23 * s,
            (i / 6) * height / 5 + (i % 6) * 13 * s, 300 * s, 210 * s};
        rmgui_window_frame_window_t win;
        FATAL(rmgui_window_frame_arrange(&rs, frame, rmgui_font_measure(&font, title, (size_t)n,
            rs.font_px), FRAME_FLAGS_STANDARD, 0, &win) == 0);
        rmgui_window_frame_paint_shadow_to(t, &rs, &win, all_rect);
        rmgui_draw_fill_rounded_to(t, win.frame, 6 * s, (rmgui_color_t){250, 250, 252, 196});
        rmgui_window_frame_paint_to(t, &font, &rs, &win, all_rect, title, NULL);
        for (int r = 0; r < 12; ++r)
            rmgui_font_draw_to(&font, t, win.content, win.content.x + 3 * s,
                win.content.y + 2 * s + r * line, LOREM + (size_t)(i * 11 + r * 29) % 200, 120,
                body, (rmgui_color_t){19, 23, 61, 230});
    }
}

/* Painter oracle: prepare glyphs as the oracle does, then clear + paint. */
static unsigned char painter_pixels[256 * 192 * 4];

static void painter_prepare(rmgui_target_t *t, const scene_t *scene)
{
    int first = scene->stress ? 12 : 14;
    int last = scene->stress ? 32 : scene->animated ? 21 : 14;
    if (strcmp(scene->name, "chart_plot_samples") != 0 &&
        strcmp(scene->name, "image_nearest_filtered") != 0)
        for (int size = first; size <= last; ++size)
            FATAL(rmgui_font_prepare_to(&font, t, ascii, 95, size) == 0);
    if (scene->stress) FATAL(rmgui_font_prepare_to(&font, t, "Wg", 2, 600) == 0);
}

/* Direct CPU painters into the scene framebuffer. Returns it. */
static const rmgui_fb_t *cpu_paint(const bench_scene_t *s)
{
    static rmgui_fb_t fb;
    switch (s->kind) {
    case KIND_PAINTER: {
        fb = (rmgui_fb_t){256, 192, painter_pixels};
        rmgui_fb_clear(&fb, BACKGROUND);
        paint_sink_t sink = {.fb = &fb, .target = NULL};
        scenes[s->index].paint(&sink);
        return &fb;
    }
    case KIND_MIXED: case KIND_SYNTHETIC: {
        fb = (rmgui_fb_t){s->width, s->height, frame_pixels};
        rmgui_target_t t = rmgui_target_cpu(&fb);
        if (s->kind == KIND_MIXED) mx_paint(&t, &mx_captures[0]);
        else synthetic_paint(&t, s->scale);
        return &fb;
    }
    default:
        if (mesh_scene(s)) rmgui_showcase_mesh_presenter(0);
        FATAL(rmgui_showcase_repaint() == 0);
        return rmgui_showcase_framebuffer();
    }
}

/* Record one sealed frame. NULL with *refused set on a record-side failure. */
static rmgui_draw_stream_t *record_frame(const bench_scene_t *s, const char **refused)
{
    rmgui_draw_stream_t *st = &big.stream;
    *refused = NULL;
    switch (s->kind) {
    case KIND_PAINTER: {
        rmgui_target_t t = reset();
        painter_prepare(&t, &scenes[s->index]);
        rmgui_fb_clear_to(&t, BACKGROUND);
        paint_sink_t sink = {.fb = NULL, .target = &t};
        scenes[s->index].paint(&sink);
        st = &stream;
        break;
    }
    case KIND_MIXED: {
        rmgui_target_t t = big_target(s->width, s->height);
        mx_paint(&t, &mx_captures[1]);
        break;
    }
    case KIND_SYNTHETIC: {
        rmgui_target_t t = big_target(s->width, s->height);
        synthetic_paint(&t, s->scale);
        break;
    }
    default: {
        rmgui_target_t t = big_target(s->width, s->height);
        if (mesh_scene(s)) rmgui_showcase_mesh_presenter(1);
        rmgui_rect_t anim;
        if (rmgui_showcase_target_prepare(&t) != 0) {
            *refused = big.stream.operation ? big.stream.operation : "showcase-target-prepare";
            return NULL;
        }
        showcase_target_record(&t);
        anim_frame_done();
        (void)anim_damage_take(&anim);
        break;
    }
    }
    if (rmgui_target_finish(st) != RMGUI_TARGET_OK) {
        *refused = st->operation ? st->operation : "record-finish";
        return NULL;
    }
    return st;
}

static int batch_full_replace(const bench_scene_t *scene, const rmgui_draw_stream_t *stream)
{
    if (!stream || stream->phase != 1 || stream->status != RMGUI_TARGET_OK ||
        stream->width != scene->width || stream->height != scene->height ||
        !stream->command_count || !stream->commands) return 0;
    const rmgui_draw_command_t *first = &stream->commands[0];
    return first->op == RMGUI_CMD_REPLACE && first->flags == 0 &&
        first->rect.x == 0 && first->rect.y == 0 &&
        first->rect.w == scene->width && first->rect.h == scene->height &&
        first->clip.x == 0 && first->clip.y == 0 &&
        first->clip.w == scene->width && first->clip.h == scene->height;
}

static void batch_clear_policy_self_check(void)
{
    bench_scene_t scene = {.width = 8, .height = 6};
    rmgui_draw_command_t commands[2] = {{
        .op = RMGUI_CMD_REPLACE, .rect = {0, 0, 8, 6}, .clip = {0, 0, 8, 6}}};
    commands[1] = commands[0];
    rmgui_draw_stream_t stream = {.commands = commands, .command_count = 2,
        .command_capacity = 2, .phase = 1, .status = RMGUI_TARGET_OK, .width = 8, .height = 6};
    FATAL(batch_full_replace(&scene, &stream));
    commands[0].op = RMGUI_CMD_RECT;
    FATAL(!batch_full_replace(&scene, &stream));
    commands[0] = commands[1];
    commands[0].flags = 1;
    FATAL(!batch_full_replace(&scene, &stream));
    commands[0] = commands[1];
    commands[0].rect.w = 7;
    FATAL(!batch_full_replace(&scene, &stream));
    commands[0] = commands[1];
    commands[0].clip.h = 5;
    FATAL(!batch_full_replace(&scene, &stream));
    commands[0] = commands[1];
    stream.phase = 2;
    FATAL(!batch_full_replace(&scene, &stream));
    stream.phase = 1;
    stream.width = 7;
    FATAL(!batch_full_replace(&scene, &stream));
}

static void batch_clone_reserve(size_t capacity)
{
    if (capacity <= batch_clone_capacity) return;
    FATAL(capacity < SIZE_MAX / sizeof *batch_cloned_streams &&
        capacity <= SIZE_MAX / sizeof *batch_cloned_resources);
    rmgui_draw_stream_t *streams = malloc((capacity + 1) * sizeof *streams);
    rmgui_draw_resource_t *resources = malloc(capacity * sizeof *resources);
    FATAL(streams && resources);
    free(batch_cloned_streams);
    free(batch_cloned_resources);
    batch_cloned_streams = streams;
    batch_cloned_resources = resources;
    batch_clone_capacity = capacity;
}

/* Each policy consumes independent stream/resource descriptors. Commands and
 * payload share one sealed recording; pinned inputs remain immutable, and
 * capture outputs are produced before use. The original is discarded last. */
static rmgui_draw_stream_t *batch_clone_stream(const rmgui_draw_stream_t *source, unsigned depth)
{
    FATAL(source && source->phase == 1 && depth < RMGUI_TARGET_LAYER_DEPTH_MAX);
    FATAL(batch_cloned_stream_count <= batch_clone_capacity &&
        source->resource_count <= source->resource_capacity &&
        source->resource_count <= batch_clone_capacity - batch_cloned_resource_count);
    rmgui_draw_stream_t *clone = &batch_cloned_streams[batch_cloned_stream_count++];
    *clone = *source;
    clone->resources = batch_cloned_resources + batch_cloned_resource_count;
    clone->resource_capacity = source->resource_count;
    if (source->resource_count) memcpy(clone->resources,
        source->resources, source->resource_count * sizeof *clone->resources);
    batch_cloned_resource_count += source->resource_count;
    for (size_t i = 0; i < clone->resource_count; ++i)
        if (clone->resources[i].kind == RMGUI_RESOURCE_SUBSTREAM)
            clone->resources[i].borrowed = batch_clone_stream(source->resources[i].borrowed, depth + 1);
    return clone;
}

/* ------------------------------------------------------------ stream facts */
typedef struct {
    size_t commands, resources, images, glyphs, payload, placements, instances, uploads;
    int width, height;
    size_t ops[RMGUI_CMD_COUNT];
} stream_info_t;

static size_t upload_size(int width, int height, int channels)
{
    return (((size_t)width * (size_t)channels + 255) & ~(size_t)255) * (size_t)height + 256;
}

static size_t span64(int64_t v) { return (size_t)(v < 0 ? -v : v); }

/* Replay encoder period of a tiled axis (gpu_replay_encode.c period()). */
static size_t tile_period(int count, int scale)
{
    int64_t p = ((int64_t)count * scale + 50) / 100;
    return p < 1 ? 1 : (size_t)p;
}

/* Upper bound of the textured quads fill_region emits for one tiled region. */
static size_t tile_quads(int w, int h, size_t pw, size_t ph)
{
    return ((size_t)(w > 0 ? w : 0) / pw + 2) * ((size_t)(h > 0 ? h : 0) / ph + 2);
}

/* Instance estimate per command, mirroring the core encoder's expansion:
 * Bresenham pixels for LINE, rows for ROUNDED/VGRAD, tile quads for image
 * fills, one instance per other core draw, four per opcode-family item. */
static size_t command_instances(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    size_t h = c->rect.h > 0 ? (size_t)c->rect.h : 1;
    switch (c->op) {
    case RMGUI_CMD_OUTLINE: return 4;
    case RMGUI_CMD_ROUNDED: case RMGUI_CMD_VGRAD: return h + 1;
    case RMGUI_CMD_LINE: {
        size_t dx = span64((int64_t)c->rect.w - c->rect.x), dy = span64((int64_t)c->rect.h - c->rect.y);
        return (dx > dy ? dx : dy) + 1;
    }
    case RMGUI_CMD_TILE: case RMGUI_CMD_TILE_SHADE: case RMGUI_CMD_NINE: case RMGUI_CMD_NINE_SHADE: {
        rmgui_target_blit_args_t a;
        memcpy(&a, c->data, sizeof a);
        int scale;
        if (c->op == RMGUI_CMD_TILE_SHADE || c->op == RMGUI_CMD_NINE_SHADE) {
            rmgui_target_shade_args_t sh;
            FATAL((size_t)a.extra + sizeof sh <= s->payload_bytes);
            memcpy(&sh, s->payload + a.extra, sizeof sh);
            scale = sh.scale;
        } else if (c->op == RMGUI_CMD_TILE) {
            rmgui_target_tile_args_t t;
            FATAL((size_t)a.extra + sizeof t <= s->payload_bytes);
            memcpy(&t, s->payload + a.extra, sizeof t);
            scale = t.scale;
        } else {
            rmgui_target_nine_args_t n;
            FATAL((size_t)a.extra + sizeof n <= s->payload_bytes);
            memcpy(&n, s->payload + a.extra, sizeof n);
            scale = n.scale;
        }
        if (scale < 1) scale = 1;
        rmgui_rect_t v = rmgui_rect_intersect(rmgui_rect_intersect(c->rect, c->clip),
            (rmgui_rect_t){0, 0, s->width, s->height});
        size_t pw = tile_period(a.src.w, scale), ph = tile_period(a.src.h, scale);
        /* Nine-patch cells tile at most along their own axis: center + edges. */
        return tile_quads(v.w, v.h, pw, ph) + 2 * (tile_quads(v.w, 1, pw, 1) + tile_quads(1, v.h, 1, ph)) + 9;
    }
    default: return c->op <= RMGUI_CMD_COMPOSITE ? 1 : 4;
    }
}

static void stream_info(const rmgui_draw_stream_t *s, stream_info_t *o, unsigned depth)
{
    FATAL(depth < RMGUI_TARGET_LAYER_DEPTH_MAX);
    o->commands += s->command_count;
    o->resources += s->resource_count;
    o->payload += s->payload_bytes;
    o->placements += s->glyph_placements;
    for (size_t i = 0; i < s->resource_count; ++i) {
        const rmgui_draw_resource_t *r = &s->resources[i];
        if (r->kind == RMGUI_RESOURCE_GLYPH) {
            ++o->glyphs;
            o->uploads += upload_size(r->width + 2, r->height + 2, 1);
            continue;
        }
        ++o->images;
        if (r->width > o->width) o->width = r->width;
        if (r->height > o->height) o->height = r->height;
        o->uploads += upload_size(r->width, r->height, 4);
        if (r->kind == RMGUI_RESOURCE_SUBSTREAM) stream_info(r->borrowed, o, depth + 1);
    }
    for (size_t i = 0; i < s->command_count; ++i) {
        const rmgui_draw_command_t *c = &s->commands[i];
        FATAL(c->op < RMGUI_CMD_COUNT);
        ++o->ops[c->op];
        /* Draw instances plus one deferred-work entry; both bounded by desc.instances. */
        o->instances += command_instances(s, c) + 1;
    }
}

static unsigned op_flags(unsigned op)
{
    const replay_op_hooks_t *h = rmgui__replay_op_table[op];
    return h ? h->flags : 0;
}

static int has_flag(const stream_info_t *info, unsigned flag)
{
    for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op)
        if (info->ops[op] && (op_flags(op) & flag)) return 1;
    return 0;
}

static tolerance_t join(tolerance_t a, tolerance_t b)
{
    return (tolerance_t){a.maximum > b.maximum ? a.maximum : b.maximum, a.mean > b.mean ? a.mean : b.mean};
}

/* Frame bound: painter-overdraw base joined with every present command class.
 * FAST exact-blend families have no acceptance bound: measured only. */
static tolerance_t scene_bound(const stream_info_t *info, int exact, int *measured_only)
{
    tolerance_t t = tolerances[TOL_PAINTER_AA];
    *measured_only = 0;
    for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op) {
        if (!info->ops[op]) continue;
        if (op_flags(op) & REPLAY_OP_EXACT_BLEND) {
            if (!exact) *measured_only = 1;
            continue;
        }
        t = join(t, tolerances[op]);
        if (op == RMGUI_CMD_COMPOSITE || op == RMGUI_CMD_NINE_SHADE || op == RMGUI_CMD_TILE_SHADE)
            t = join(t, tolerances[TOL_PAINTER_IMAGE]);
        if (op == RMGUI_CMD_FRAME_SHADOW) t = join(t, tolerances[TOL_FRAME_SOLID]);
    }
    return t;
}

/* Per-pixel overlap bound. Straight OVER writes src*a + dst*(1-a), so a
 * destination error is attenuated, never amplified, and each covering
 * non-exact draw adds at most its class maximum; REPLACE and VGRAD reset it.
 * The acceptance maximum at a pixel is max(scene class maximum, sum of the
 * class maxima of the commands whose clipped area covers it); the acceptance
 * mean is max(scene class mean, frame average of the same per-pixel sum of
 * class means). Substreams contribute the sum over all their commands. */
static unsigned char *overlap_limit;
static float *overlap_mean;

typedef struct { unsigned maximum; double mean; } budget_t;

static budget_t stream_budget(const rmgui_draw_stream_t *s, unsigned depth)
{
    FATAL(depth < RMGUI_TARGET_LAYER_DEPTH_MAX);
    budget_t sum = {0, 0};
    for (size_t i = 0; i < s->command_count && sum.maximum < 255; ++i) {
        const rmgui_draw_command_t *c = &s->commands[i];
        sum.maximum += tolerances[c->op].maximum;
        sum.mean += tolerances[c->op].mean;
        if (c->resource < s->resource_count && s->resources[c->resource].kind == RMGUI_RESOURCE_SUBSTREAM) {
            budget_t child = stream_budget(s->resources[c->resource].borrowed, depth + 1);
            sum.maximum += child.maximum;
            sum.mean += child.mean;
        }
    }
    if (sum.maximum > 255) sum.maximum = 255;
    return sum;
}

static rmgui_rect_t command_area(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    rmgui_rect_t r = c->rect;
    switch (c->op) {
    case RMGUI_CMD_PIXEL: r.w = r.h = 1; break;
    case RMGUI_CMD_HLINE: r.h = 1; break;
    case RMGUI_CMD_VLINE: r.h = r.w; r.w = 1; break;
    case RMGUI_CMD_LINE: {
        int x0 = r.x < r.w ? r.x : r.w, x1 = r.x < r.w ? r.w : r.x;
        int y0 = r.y < r.h ? r.y : r.h, y1 = r.y < r.h ? r.h : r.y;
        r = (rmgui_rect_t){x0, y0, x1 - x0 + 1, y1 - y0 + 1};
        break;
    }
    case RMGUI_CMD_GLYPH:
        FATAL(c->resource < s->resource_count);
        r.w = s->resources[c->resource].width; r.h = s->resources[c->resource].height;
        break;
    case RMGUI_CMD_REPLACE: case RMGUI_CMD_RECT: case RMGUI_CMD_OUTLINE: case RMGUI_CMD_ROUNDED:
    case RMGUI_CMD_VGRAD: case RMGUI_CMD_NINE: case RMGUI_CMD_TILE: case RMGUI_CMD_NINE_SHADE:
    case RMGUI_CMD_TILE_SHADE: case RMGUI_CMD_BLIT_STRETCH: case RMGUI_CMD_BLIT_FILTERED:
    case RMGUI_CMD_BLIT_MASKED: case RMGUI_CMD_BLIT_SHAPED: case RMGUI_CMD_COMPOSITE:
    case RMGUI_CMD_MASK_FILL: case RMGUI_CMD_INVERT: break;
    default: r = c->clip; break; /* shapes whose paint may leave rect: shadows, AA, layers */
    }
    return rmgui_rect_intersect(rmgui_rect_intersect(r, c->clip), (rmgui_rect_t){0, 0, s->width, s->height});
}

static void overlap_bounds(const rmgui_draw_stream_t *s)
{
    memset(overlap_limit, 0, (size_t)s->width * (size_t)s->height);
    for (size_t i = 0; i < (size_t)s->width * (size_t)s->height; ++i) overlap_mean[i] = 0.0f;
    for (size_t i = 0; i < s->command_count; ++i) {
        const rmgui_draw_command_t *c = &s->commands[i];
        if (c->op == RMGUI_CMD_CAPTURE) continue;
        budget_t add = {tolerances[c->op].maximum, tolerances[c->op].mean};
        if (c->resource < s->resource_count && s->resources[c->resource].kind == RMGUI_RESOURCE_SUBSTREAM) {
            budget_t child = stream_budget(s->resources[c->resource].borrowed, 1);
            add.maximum += child.maximum;
            add.mean += child.mean;
        }
        int reset = c->op == RMGUI_CMD_REPLACE || c->op == RMGUI_CMD_VGRAD;
        rmgui_rect_t a = command_area(s, c);
        for (int y = a.y; y < a.y + a.h; ++y) {
            unsigned char *row = overlap_limit + (size_t)y * (size_t)s->width;
            float *mean = overlap_mean + (size_t)y * (size_t)s->width;
            for (int x = a.x; x < a.x + a.w; ++x) {
                unsigned v = reset ? add.maximum : row[x] + add.maximum;
                row[x] = (unsigned char)(v < 255 ? v : 255);
                mean[x] = (float)(reset ? add.mean : mean[x] + add.mean);
            }
        }
    }
}

/* ------------------------------------------------------------ GPU state */
typedef struct {
    int width, height, open;
    sg_image out_a, out_r;
    sg_view att_a, att_r;
    rmgui_gpu_t *comp;
    rmgui_gpu_surface_t *surface;
    rmgui_replay_t *replay;
    rmgui_replay_desc_t desc;
    rmgui_showcase_native_mesh_t *mesh;
    int mesh_check;
    GLuint fbo;
} gpu_t;
static GLuint active_readback_fbo;

static double mesh_now(void *user) { (void)user; return now_ms(); }
static size_t mesh_draw_count(void *user) { (void)user; return traced_draws; }

static size_t mesh_items(rmgui_showcase_mesh_item_t *items)
{
    int count = rmgui_showcase_mesh_item_count();
    FATAL(count >= 0 && count <= RMGUI_SHOWCASE_NATIVE_MESH_CAPACITY);
    for (int i = 0; i < count; ++i)
        FATAL(rmgui_showcase_mesh_item(i, &items[i]) == 0);
    return (size_t)count;
}

static const rmgui_native_external_t *mesh_prepare(gpu_t *gpu,
    const bench_scene_t *s, size_t *count)
{
    rmgui_showcase_mesh_item_t items[RMGUI_SHOWCASE_NATIVE_MESH_CAPACITY];
    size_t n = mesh_scene(s) ? mesh_items(items) : 0;
    FATAL(!mesh_scene(s) || n == 5);
    FATAL(rmgui_showcase_native_mesh_prepare(gpu->mesh, items, n) == 0);
    return rmgui_showcase_native_mesh_external(gpu->mesh, count);
}

static void mesh_oracle(const bench_scene_t *s)
{
    rmgui_showcase_mesh_item_t items[RMGUI_SHOWCASE_NATIVE_MESH_CAPACITY];
    rmgui_showcase_mesh_presenter(1);
    FATAL(rmgui_showcase_repaint() == 0);
    size_t count = mesh_items(items);
    GLint bits = 0;
    glGetIntegerv(GL_SUBPIXEL_BITS, &bits);
    const rmgui_fb_t *sheet = rmgui_showcase_framebuffer();
    FATAL(count == 5 && sheet->width == s->width && sheet->height == s->height);
    FATAL(native_bench_mesh_oracle(items, count,
        (native_image){sheet->pixels, sheet->width, sheet->height, (size_t)sheet->width * 4},
        bits));
}

static rmgui_replay_result_t bench_readback(void *user, sg_image image, rmgui_rect_t r,
    void *pixels, size_t stride)
{
    (void)user;
    ++readback_calls;
    sg_gl_image_info info = sg_gl_query_image_info(image);
    sg_image_desc desc = sg_query_image_desc(image);
    glBindFramebuffer(GL_FRAMEBUFFER, active_readback_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
        info.tex[info.active_slot], 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(r.x, desc.height - r.y - r.h, r.w, r.h, GL_RGBA, GL_UNSIGNED_BYTE, readback_scratch);
    for (int y = 0; y < r.h; ++y)
        memcpy((unsigned char *)pixels + (size_t)y * stride,
            readback_scratch + (size_t)(r.h - 1 - y) * (size_t)r.w * 4, (size_t)r.w * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    sg_reset_state_cache();
    return glGetError() == GL_NO_ERROR ? RMGUI_REPLAY_OK : RMGUI_REPLAY_BACKEND;
}

static void gpu_close(gpu_t *gpu)
{
    if (!gpu->open) return;
    rmgui_replay_release(gpu->replay);
    rmgui_showcase_native_mesh_release(gpu->mesh);
    rmgui_gpu_surface_destroy(gpu->surface);
    rmgui_gpu_destroy(gpu->comp);
    sg_destroy_view(gpu->att_a); sg_destroy_view(gpu->att_r);
    sg_destroy_image(gpu->out_a); sg_destroy_image(gpu->out_r);
    glDeleteFramebuffers(1, &gpu->fbo);
    sg_shutdown();
    gpu->open = 0;
    gpu->replay = NULL;
}

static rmgui_replay_result_t gpu_open(gpu_t *gpu, int width, int height,
    const rmgui_replay_desc_t *desc, int with_replay)
{
    *gpu = (gpu_t){.width = width, .height = height, .desc = *desc};
    sg_setup(&(sg_desc){.environment.defaults = {.color_format = SG_PIXELFORMAT_RGBA8,
        .depth_format = SG_PIXELFORMAT_NONE, .sample_count = 1}, .logger.func = logger,
        .image_pool_size = (int)(2 * desc->image_resources + pool_slots(desc) + 64),
        .view_pool_size = (int)(3 * desc->image_resources + 2 * pool_slots(desc) + 64),
        .buffer_pool_size = 256, .shader_pool_size = 64, .pipeline_pool_size = 128,
        .sampler_pool_size = 64});
    FATAL(sg_isvalid());
    gpu->open = 1;
    batch_shader_count = batch_pipeline_count = 0;
    sg_trace_hooks hooks = bench_trace_hooks(0);
    (void)sg_install_trace_hooks(&hooks);
    glGenFramebuffers(1, &gpu->fbo);
    active_readback_fbo = gpu->fbo;
    sg_reset_state_cache();
    sg_image_desc image = {.width = width, .height = height, .pixel_format = SG_PIXELFORMAT_RGBA8,
        .sample_count = 1, .usage.color_attachment = true};
    gpu->out_a = sg_make_image(&image);
    gpu->out_r = sg_make_image(&image);
    gpu->att_a = sg_make_view(&(sg_view_desc){.color_attachment.image = gpu->out_a});
    gpu->att_r = sg_make_view(&(sg_view_desc){.color_attachment.image = gpu->out_r});
    if (sg_query_view_state(gpu->att_a) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(gpu->att_r) != SG_RESOURCESTATE_VALID) return RMGUI_REPLAY_BACKEND;
    if (rmgui_gpu_create(&gpu->comp, &(rmgui_gpu_desc_t){SG_PIXELFORMAT_RGBA8,
            SG_PIXELFORMAT_NONE, 1}) != RMGUI_GPU_OK ||
        rmgui_gpu_surface_create(gpu->comp, &gpu->surface, width, height) != RMGUI_GPU_OK)
        return RMGUI_REPLAY_BACKEND;
    gpu->desc.readback = bench_readback;
    if (rmgui_showcase_native_mesh_create(&gpu->mesh,
            &(rmgui_showcase_native_mesh_desc_t){.now_ms = mesh_now,
                .draw_count = mesh_draw_count}) != 0) return RMGUI_REPLAY_BACKEND;
    return with_replay ? rmgui_replay_create(&gpu->replay, &gpu->desc) : RMGUI_REPLAY_OK;
}

/* ------------------------------------------------------------ measurement */
typedef struct {
    size_t draws, state_changes, submissions, instances, upload_bytes, glyph_upload_bytes, resources;
    size_t image_upload_bytes, resident_hits, resident_misses;
    size_t traced_draws, traced_pipelines, offscreen_passes, upload_copies, root_passes, root_copies, readbacks;
} counters_t;

/* over_uniform: pixels above bound.maximum accepted by the overlap bound;
 * over_limit: pixels above their own limit (any makes the check FAIL);
 * worst: largest channel excess over the pixel limit (or largest diff). */
typedef struct {
    int run, pass, measured_only, overlap;
    unsigned max[4], overlap_max, worst_diff, worst_limit;
    int worst_x, worst_y;
    double mean, mean_limit;
    size_t differing, compared, over_uniform, over_limit;
    tolerance_t bound;
} check_t;

typedef struct {
    int exact;
    series_t record, prepare, consume, total, gpu, wait_sync;
    counters_t first, steady;
    check_t check;
} replay_run_t;

typedef struct {
    int attempted, checked, pass;
    size_t changed_commands;
    rmgui_replay_result_t render_result;
    native_report check;
} native_overdraw_control_t;

typedef struct {
    const char *status, *stage;
    rmgui_replay_status_t verdict;
    int verdict_valid, checked;
    const char *pool_error;
    int pool_width, pool_height;
    native_class comparison_class;
    native_report check;
    native_bench_aggregate aggregate;
    native_overdraw_control_t overdraw_control;
    series_t record, prepare, consume, total, gpu, wait_sync, cold;
    rmgui_native_stats_t first, steady;
    rmgui_showcase_native_mesh_stats_t mesh_first, mesh_steady;
    size_t mesh_insertions, mesh_cpu_rasterizations;
    int mesh_checked, mesh_pass;
    series_t mesh_prepare, mesh_submit;
    size_t cpu_fallbacks_observed, max_ui_draws, max_glyph_upload_bytes;
    size_t max_image_upload_bytes, max_readbacks;
} native_run_t;

typedef struct {
    const char *name, *reason;
    int applicable;
    series_t cpu_total, cpu_step, cpu_gpu, gpu_record, gpu_prepare, gpu_consume, gpu_total, gpu_gpu, area;
    size_t empty_frames;
    check_t cpu_check, gpu_check;
} damage_run_t;

typedef struct {
    const char *status, *refused_op, *refused_stage, *error;
    stream_info_t info;
    rmgui_replay_desc_t desc;
    rmgui_replay_status_t replay_status;
    int replay_status_valid;
    const char *capacity_kind;
    int snapshot, exact_capable, runs, damages;
    series_t a_total, a_raster, a_upload, a_draw, a_gpu;
    check_t a_check;
    replay_run_t run[2];
    native_run_t native;
    damage_run_t damage[3];
} result_t;
static result_t result;

typedef struct { char name[96]; const char *status; double a, b, prepare, consume, d, gpu_a, gpu_d; } row_t;
static row_t rows[160];
static size_t row_count, failures, refused_scenes, capacity_skips, errors;
static size_t native_passed, native_refused, native_capacity, native_failed, native_errors;

/* overlap NULL: uniform bound; else per-pixel max(bound.maximum, overlap_limit[px])
 * and mean limit max(bound.mean, average overlap_mean). */
static void compare_frame(check_t *c, const unsigned char *reference, const unsigned char *bottom_up,
    int width, int height, tolerance_t bound, int measured_only, int opaque_exact,
    const unsigned char *overlap)
{
    uint64_t sum = 0;
    double mean_budget = 0;
    int worst = -256;
    *c = (check_t){.run = 1, .measured_only = measured_only, .bound = bound, .overlap = overlap != NULL,
        .worst_x = -1, .worst_y = -1};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const unsigned char *a = reference + ((size_t)y * width + x) * 4;
            const unsigned char *b = bottom_up + ((size_t)(height - 1 - y) * width + x) * 4;
            if (opaque_exact && a[3] != 255) continue;
            unsigned limit = bound.maximum, peak = 0;
            if (overlap) {
                unsigned o = overlap[(size_t)y * width + x];
                mean_budget += overlap_mean[(size_t)y * width + x];
                if (o > c->overlap_max) c->overlap_max = o;
                if (o > limit) limit = o;
            }
            int differ = 0;
            for (int k = 0; k < 4; ++k) {
                unsigned d = (unsigned)abs((int)a[k] - b[k]);
                if (d > c->max[k]) c->max[k] = d;
                if (d > peak) peak = d;
                sum += d;
                differ |= d != 0;
            }
            if ((int)peak - (int)limit > worst) {
                worst = (int)peak - (int)limit;
                c->worst_x = x; c->worst_y = y; c->worst_diff = peak; c->worst_limit = limit;
            }
            c->over_uniform += (size_t)(peak > bound.maximum && peak <= limit);
            c->over_limit += (size_t)(peak > limit);
            c->differing += (size_t)differ;
            ++c->compared;
        }
    c->mean = c->compared ? (double)sum / ((double)c->compared * 4) : 0;
    c->mean_limit = bound.mean;
    if (c->compared && mean_budget / (double)c->compared > c->mean_limit)
        c->mean_limit = mean_budget / (double)c->compared;
    c->pass = c->compared > 0 && c->over_limit == 0 && c->mean <= c->mean_limit;
}

static void finish_gpu(double *gpu_ms)
{
    sg_commit();
    timer_end();
    glFinish();
    *gpu_ms = timer_read();
}

/* CPU raster + upload of dirty + one textured quad. dirty NULL: full frame. */
static void present_cpu(gpu_t *gpu, const rmgui_fb_t *fb, rmgui_rect_t dirty, unsigned char *readback,
    double *upload_ms, double *draw_ms, double *gpu_ms)
{
    double t0 = now_ms();
    timer_begin();
    if (dirty.w > 0 && dirty.h > 0)
        FATAL(rmgui_gpu_surface_write(gpu->surface, fb, dirty) == RMGUI_GPU_OK);
    double t1 = now_ms();
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = gpu->att_a,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR, .store_action = SG_STOREACTION_STORE,
            .clear_value = {0, 0, 0, 1}}});
    rmgui_rect_t all_rect = {0, 0, gpu->width, gpu->height};
    rmgui_gpu_begin(gpu->comp, &(rmgui_gpu_frame_t){gpu->width, gpu->height});
    FATAL(rmgui_gpu_draw_surface(gpu->comp, gpu->surface, all_rect, all_rect) == RMGUI_GPU_OK);
    rmgui_gpu_end(gpu->comp);
    if (readback) {
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, gpu->width, gpu->height, GL_RGBA, GL_UNSIGNED_BYTE, readback);
    }
    sg_end_pass();
    double t2 = now_ms();
    finish_gpu(gpu_ms);
    *upload_ms = t1 - t0;
    *draw_ms = t2 - t1;
}

typedef struct { double record, prepare, consume, total, gpu; } frame_times_t;

static counters_t counters_since(const gpu_t *gpu, rmgui_replay_stats_t before, size_t draws,
    size_t pipelines, size_t passes, size_t copies, size_t readbacks, int snapshot)
{
    rmgui_replay_stats_t after = rmgui_replay_stats(gpu->replay);
    rmgui__destread_t *root = snapshot ? rmgui__replay_destread_state(gpu->replay) : NULL;
    return (counters_t){.draws = after.draws - before.draws,
        .state_changes = after.state_changes - before.state_changes,
        .submissions = after.submissions - before.submissions, .instances = after.instances,
        .upload_bytes = after.upload_bytes, .glyph_upload_bytes = after.glyph_upload_bytes,
        .resources = after.resources, .image_upload_bytes = after.image_upload_bytes,
        .resident_hits = after.resident_hits, .resident_misses = after.resident_misses,
        .traced_draws = traced_draws - draws,
        .traced_pipelines = traced_pipelines - pipelines,
        .offscreen_passes = traced_passes - passes - 1, .upload_copies = traced_copies - copies,
        .root_passes = root ? root->passes : 0, .root_copies = root ? root->copies : 0,
        .readbacks = readback_calls - readbacks};
}

/* One GPU frame: record, prepare (outside pass), consume (inside pass),
 * sg_commit, glFinish. readback non-NULL also reads the output and asserts
 * consume allocates nothing. */
static rmgui_replay_result_t replay_frame(const bench_scene_t *s, gpu_t *gpu, int exact, const rmgui_rect_t *damage,
    unsigned char *readback, frame_times_t *t, counters_t *counters, const char **refused, const char **stage)
{
    size_t draws = traced_draws, pipelines = traced_pipelines, passes = traced_passes;
    if (readback && mesh_scene(s)) {
        const rmgui_fb_t *fb = cpu_paint(s);
        memcpy(reference_pixels, fb->pixels, (size_t)s->width * s->height * 4);
        mesh_oracle(s);
    }
    size_t copies = traced_copies, readbacks = readback_calls;
    rmgui_replay_stats_t before = rmgui_replay_stats(gpu->replay);
    double t0 = now_ms();
    if (!readback && !damage && !batch_pinned_stream) mesh_step(s);
    rmgui_draw_stream_t *st = batch_pinned_stream ? batch_pinned_stream : record_frame(s, refused);
    if (!st) { *stage = "record"; return RMGUI_REPLAY_REFUSED; }
    double t1 = now_ms(), t1b = t1;
    /* Verified frames bound their own stream; excluded from prepare time. */
    if (readback) {
        overlap_bounds(st);
        if (mesh_scene(s)) FATAL(native_bench_mesh_provenance(st));
        t1b = now_ms();
    }
    const rmgui_fb_t *gpu_only[] = {&mx_captures[1]};
    rmgui_replay_prepare_desc_t desc = {.width = s->width, .height = s->height, .damage = damage,
        .transparent_initial = 1, .exact_blend = exact,
        .gpu_only_captures = s->kind == KIND_MIXED ? gpu_only : NULL,
        .gpu_only_capture_count = s->kind == KIND_MIXED ? 1 : 0};
    if (batch_no_clear)
        FATAL(!damage && batch_pinned_stream == st && batch_full_replace(s, st) &&
            desc.transparent_initial == 1 && !desc.initial.id && !desc.initial_view.id);
    timer_begin();
    size_t external_count = 0;
    const rmgui_native_external_t *external = mesh_prepare(gpu, s, &external_count);
    rmgui_replay_external_t bindings[RMGUI_SHOWCASE_NATIVE_MESH_CAPACITY];
    for (size_t i = 0; i < external_count; ++i) bindings[i] = external[i].binding;
    desc.external_resources = bindings; desc.external_resource_count = external_count;
    rmgui_replay_result_t r = rmgui_replay_prepare(gpu->replay, st, &desc);
    result.replay_status = rmgui_replay_status(gpu->replay);
    result.replay_status_valid = 1;
    double t2 = now_ms();
    if (r != RMGUI_REPLAY_OK) {
        double ignored;
        *stage = "prepare";
        *refused = rmgui_replay_refused_operation(gpu->replay);
        finish_gpu(&ignored);
        return r;
    }
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = gpu->att_r,
        .action.colors[0] = {.load_action = damage ? SG_LOADACTION_LOAD :
            batch_no_clear ? SG_LOADACTION_DONTCARE : SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE}});
    double t3 = now_ms();
    if (readback) allocation_guard = 1;
    r = rmgui_replay_consume(gpu->replay);
    allocation_guard = 0;
    double t4 = now_ms();
    if (r == RMGUI_REPLAY_OK && readback) {
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, s->width, s->height, GL_RGBA, GL_UNSIGNED_BYTE, readback);
    }
    sg_end_pass();
    finish_gpu(&t->gpu);
    double t5 = now_ms();
    if (readback && mesh_scene(s) && r == RMGUI_REPLAY_OK) {
        size_t stride = (size_t)s->width * 4;
        for (int y = 0; y < s->height; ++y)
            memcpy(readback_scratch + (size_t)y * stride,
                readback + (size_t)(s->height - 1 - y) * stride, stride);
        gpu->mesh_check = native_bench_mesh_compare(
            (native_image){reference_pixels, s->width, s->height, stride},
            (native_image){readback_scratch, s->width, s->height, stride}, 0);
        for (int y = 0; y < s->height; ++y)
            memcpy(readback + (size_t)(s->height - 1 - y) * stride,
                readback_scratch + (size_t)y * stride, stride);
    }
    if (r != RMGUI_REPLAY_OK) { *stage = "consume"; return r; }
    t->record = t1 - t0;
    t->prepare = t2 - t1b;
    t->consume = t4 - t3;
    t->total = t5 - t0 - (t1b - t1);
    *counters = counters_since(gpu, before, draws, pipelines, passes, copies, readbacks,
        r == RMGUI_REPLAY_OK && (has_flag(&result.info, REPLAY_OP_DESTINATION_SNAPSHOT) ||
            (exact && has_flag(&result.info, REPLAY_OP_EXACT_BLEND))));
    return RMGUI_REPLAY_OK;
}

static const char *result_name(rmgui_replay_result_t r)
{
    static const char *const names[] = {"OK", "ARGS", "STATE", "STORAGE_EXHAUSTED", "INVALID",
        "CHANGED", "REFUSED", "BACKEND", "ATLAS_FULL", "GLYPH_TOO_LARGE"};
    return (unsigned)r < sizeof names / sizeof *names ? names[r] : "UNKNOWN";
}

/* Verification-only omitted OVER attenuation: suppress partial-alpha RECT
 * commands. Reopen only caller-owned values, never pinned source pixels. */
static int native_corrupt_rect_sources(rmgui_draw_stream_t *stream, unsigned depth,
    size_t *changed)
{
    if (!stream || stream->phase != 1 || depth >= RMGUI_TARGET_LAYER_DEPTH_MAX) return 0;
    stream->phase = 0;
    for (size_t i = 0; i < stream->command_count; ++i) {
        rmgui_draw_command_t *command = &stream->commands[i];
        if (command->op != RMGUI_CMD_RECT) continue;
        rmgui_target_basic_args_t a;
        memcpy(&a, command->data, sizeof a);
        if (!a.color.a || a.color.a == 255) continue;
        a.color.a = 0;
        if (!memcmp(command->data, &a, sizeof a)) continue;
        memcpy(command->data, &a, sizeof a);
        ++*changed;
    }
    for (size_t i = 0; i < stream->resource_count; ++i)
        if (stream->resources[i].kind == RMGUI_RESOURCE_SUBSTREAM &&
            !native_corrupt_rect_sources((rmgui_draw_stream_t *)(void *)stream->resources[i].borrowed,
                depth + 1, changed)) return 0;
    return rmgui_target_finish(stream) == RMGUI_TARGET_OK;
}

static int changed_frames, changed_frame_phase;

static rmgui_rect_t changed_frame_rect(const bench_scene_t *s)
{
    return (rmgui_rect_t){s->width-8+2*changed_frame_phase,s->height-8,2,2};
}

static rmgui_replay_result_t native_frame(const bench_scene_t *s, gpu_t *gpu,
    rmgui_native_t *native, int verify, size_t *corrupted,
    frame_times_t *t, rmgui_native_stats_t *c)
{
    static native_run_t diagnostic;
    native_run_t *run = batch_native ? &diagnostic : &result.native;
    rmgui_native_stats_t before = rmgui_native_stats(native);
    double t0 = now_ms();
    if (!verify) mesh_step(s);
    const char *refused = NULL;
    show_native_mode(1);
    rmgui_draw_stream_t *stream = record_frame(s, &refused);
    show_native_mode(0);
    if (!stream) {
        if (!corrupted) run->stage = "record";
        return RMGUI_REPLAY_REFUSED;
    }
    if (changed_frames) {
        stream->phase=0;
        rmgui_target_t target=rmgui_target_record(stream,s->width,s->height);
        rmgui_draw_fill_rect_to(&target,changed_frame_rect(s),(rmgui_color_t){251,37,173,255});
        FATAL(rmgui_target_finish(stream)==RMGUI_TARGET_OK);
    }
    double t1 = now_ms();
    if (corrupted) {
        if (!native_corrupt_rect_sources(stream, 0, corrupted) || !*corrupted) {
            rmgui_target_discard(stream);
            return RMGUI_REPLAY_INVALID;
        }
    } else if (verify) FATAL(native_bench_aggregate_census(stream, &run->aggregate));
    if (verify && !corrupted && mesh_scene(s)) FATAL(native_bench_mesh_provenance(stream));
    const rmgui_fb_t *gpu_only[] = {&mx_captures[1]};
    rmgui_native_prepare_desc_t desc = {.width = s->width, .height = s->height,
        .transparent_initial = 1,
        .gpu_only_captures = s->kind == KIND_MIXED ? gpu_only : NULL,
        .gpu_only_capture_count = s->kind == KIND_MIXED ? 1 : 0};
    timer_begin();
    desc.external_resources = mesh_prepare(gpu, s, &desc.external_resource_count);
    rmgui_showcase_native_mesh_stats_t mesh_stats = rmgui_showcase_native_mesh_stats(gpu->mesh);
    if (!corrupted) {
        run->mesh_insertions = desc.external_resource_count;
        run->mesh_cpu_rasterizations += mesh_stats.cpu_rasterizations;
    }
    rmgui_replay_result_t r = rmgui_native_prepare(native, stream, &desc);
    if (!corrupted) {
        run->verdict = rmgui_native_status(native);
        run->verdict_valid = 1;
    }
    double t2 = now_ms();
    if (r != RMGUI_REPLAY_OK) {
        double ignored;
        if (!corrupted) run->stage = "prepare";
        finish_gpu(&ignored);
        return r;
    }
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = gpu->att_r,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE}});
    double t3 = now_ms();
    if (verify) allocation_guard = 1;
    r = rmgui_native_consume(native);
    allocation_guard = 0;
    double t4 = now_ms();
    if (r == RMGUI_REPLAY_OK && verify) {
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, s->width, s->height, GL_RGBA, GL_UNSIGNED_BYTE, readback_pixels);
    }
    sg_end_pass();
    finish_gpu(&t->gpu);
    t->record = t1 - t0; t->prepare = t2 - t1; t->consume = t4 - t3;
    t->total = now_ms() - t0;
    *c = native_bench_counters(before, rmgui_native_stats(native));
    if (!corrupted && !verify) run->mesh_steady = mesh_stats;
    if (r != RMGUI_REPLAY_OK && !corrupted) run->stage = "consume";
    return r;
}

static void native_check_overdraw_control(const bench_scene_t *s, gpu_t *gpu,
    rmgui_native_t *native)
{
    native_run_t *run = &result.native;
    native_overdraw_control_t *control = &run->overdraw_control;
    frame_times_t ignored_times = {0};
    rmgui_native_stats_t ignored_counters = {0};
    control->attempted = 1;
    control->render_result = native_frame(s, gpu, native, 1, &control->changed_commands,
        &ignored_times, &ignored_counters);
    if (control->render_result == RMGUI_REPLAY_OK) {
        size_t stride = (size_t)s->width * 4;
        for (int y = 0; y < s->height; ++y)
            memcpy(readback_scratch + (size_t)y * stride,
                readback_pixels + (size_t)(s->height - 1 - y) * stride, stride);
        (void)native_bench_compare(result.info.ops, RMGUI_CMD_COUNT, &run->aggregate,
            (native_image){reference_pixels, s->width, s->height, stride},
            (native_image){readback_scratch, s->width, s->height, stride}, &control->check);
        control->checked = 1;
    }
    control->pass = control->changed_commands && control->checked && !control->check.pass;
    printf("NATIVE_OVERDRAW_NATIVE_CONTROL %s corruption=omitted-over-attenuation "
        "scene=%s D=%zu changed_commands=%zu result=%s "
        "candidate=%s failed_metric=%s",
        control->pass ? "PASS" : "FAIL", s->name, run->aggregate.translucent_overdraw_depth,
        control->changed_commands, result_name(control->render_result),
        control->checked ? control->check.pass ? "PASS" : "FAIL" : "UNCHECKED",
        control->checked ? control->check.failed_metric : "unavailable");
    if (control->checked)
        printf(" failed_value=%.9f failed_threshold=%.9f\n",
            control->check.failed_value, control->check.failed_threshold);
    else puts(" failed_value=unavailable failed_threshold=unavailable");
}

typedef struct {
    showcase_pools_t pools;
    native_run_t *run;
    size_t bytes;
    int scratch_width, scratch_height, max_texture, ordered_root;
} native_pool_budget_t;

static rmgui_replay_result_t native_pool_failure(native_pool_budget_t *b,
    rmgui_replay_result_t r, const char *stage, const char *reason, int width, int height)
{
    b->run->stage = stage;
    b->run->pool_error = reason;
    b->run->pool_width = width;
    b->run->pool_height = height;
    b->run->verdict.result = r;
    b->run->verdict.capacity = r == RMGUI_REPLAY_STORAGE_EXHAUSTED ?
        RMGUI_REPLAY_CAPACITY_IMAGES : RMGUI_REPLAY_CAPACITY_NONE;
    return r;
}

static rmgui_replay_result_t native_pool_charge(native_pool_budget_t *b,
    int width, int height, int channels, size_t count)
{
    if (width <= 0 || height <= 0 || width > b->max_texture || height > b->max_texture)
        return native_pool_failure(b, RMGUI_REPLAY_STORAGE_EXHAUSTED, "pool-dimensions",
            "surface extent exceeds the backend texture limit", width, height);
    uint64_t bytes = (uint64_t)(unsigned)width * (unsigned)height * (unsigned)channels;
    if (count > (SHOWCASE_POOL_BUDGET_BYTES - b->bytes) / bytes)
        return native_pool_failure(b, RMGUI_REPLAY_STORAGE_EXHAUSTED, "pool-budget",
            "texture pools exceed the 256 MiB showcase pool budget", width, height);
    b->bytes += (size_t)bytes * count;
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t native_pool_surface(native_pool_budget_t *b,
    int width, int height, size_t count)
{
    rmgui_replay_result_t r = native_pool_charge(b, width, height, 4, count);
    if (r != RMGUI_REPLAY_OK) return r;
    rmgui_replay_pool_t *tier = showcase_pool_tier(&b->pools, SHOWCASE_POOL_SURFACE, width, height);
    if (!tier)
        return native_pool_failure(b, RMGUI_REPLAY_STORAGE_EXHAUSTED, "pool-tiers",
            "surface inventory exceeds 64 exact-extent tiers", width, height);
    if (count > SIZE_MAX - tier->count)
        return native_pool_failure(b, RMGUI_REPLAY_STORAGE_EXHAUSTED, "pool-slots",
            "surface slot count overflows size_t", width, height);
    tier->count += count;
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t native_pool_payload(native_pool_budget_t *b,
    const rmgui_draw_stream_t *stream, size_t offset, void *out, size_t bytes)
{
    if (offset > stream->payload_bytes || bytes > stream->payload_bytes - offset)
        return native_pool_failure(b, RMGUI_REPLAY_INVALID, "pool-scan",
            "effect payload is outside the sealed stream", 0, 0);
    memcpy(out, stream->payload + offset, bytes);
    return RMGUI_REPLAY_OK;
}

static void native_pool_scratch(native_pool_budget_t *b, int width, int height)
{
    if (width > b->scratch_width) b->scratch_width = width;
    if (height > b->scratch_height) b->scratch_height = height;
}

/* Keep the factor, apron and output mapping identical to native_blur.c. */
static rmgui_replay_result_t native_pool_blur(native_pool_budget_t *b,
    int width, int height, float sigma)
{
    if (!isfinite(sigma) || sigma < 0 || sigma > 16384.0f)
        return native_pool_failure(b, RMGUI_REPLAY_REFUSED, "pool-scan",
            "blur sigma is outside native's 0..16384 range", width, height);
    unsigned factor = sigma <= 4 ? 1u : sigma <= 12 ? 2u : 4u;
    while (sigma / factor > 4 && factor < 16384u) factor *= 2;
    int pad = sigma > 0 ? (int)ceil(3.0 * (double)sigma) + 2 * (int)factor : 0;
    int64_t expanded_w = (int64_t)width + 2 * pad, expanded_h = (int64_t)height + 2 * pad;
    if (width <= 0 || height <= 0 || expanded_w > INT_MAX || expanded_h > INT_MAX)
        return native_pool_failure(b, RMGUI_REPLAY_STORAGE_EXHAUSTED, "pool-dimensions",
            "expanded blur extent overflows native surface dimensions", width, height);
    if (sigma > 0) native_pool_scratch(b, (int)expanded_w, (int)expanded_h);
    return native_pool_surface(b, width, height, 1);
}

static rmgui_replay_result_t native_pool_explicit(native_pool_budget_t *b,
    const rmgui_draw_stream_t *stream, const rmgui_draw_command_t *cmd)
{
    rmgui_target_blit_args_t blit;
    rmgui_target_blur_args_t args;
    memcpy(&blit, cmd->data, sizeof blit);
    rmgui_replay_result_t r = native_pool_payload(b, stream, blit.extra, &args, sizeof args);
    if (r != RMGUI_REPLAY_OK) return r;
    if (cmd->rect.w <= 0 || cmd->rect.h <= 0 || !blit.tint.a || args.mask.w <= 0 || args.mask.h <= 0)
        return RMGUI_REPLAY_OK;
    rmgui_rect_t clip = rmgui_rect_intersect(cmd->clip, args.mask);
    if (args.shape_resource != UINT32_MAX) clip = rmgui_rect_intersect(clip, args.shape_rect);
    clip = rmgui_rect_intersect(clip, (rmgui_rect_t){0, 0, stream->width, stream->height});
    rmgui_rect_t visible = rmgui_rect_intersect(cmd->rect, clip);
    if (visible.w <= 0 || visible.h <= 0) return RMGUI_REPLAY_OK;
    if (cmd->op == RMGUI_CMD_BACKDROP_BLUR) {
        /* Snapshot and reconstructed output coexist; both need an exact ROI slot. */
        r = native_pool_surface(b, blit.src.w, blit.src.h, 1);
        if (r != RMGUI_REPLAY_OK) return r;
    }
    return native_pool_blur(b, blit.src.w, blit.src.h, args.sigma);
}

static rmgui_replay_result_t native_pool_minify(native_pool_budget_t *b,
    const rmgui_draw_stream_t *stream, const rmgui_draw_command_t *cmd)
{
    if (cmd->resource >= stream->resource_count)
        return native_pool_failure(b, RMGUI_REPLAY_INVALID, "pool-scan",
            "image source is outside the sealed resource table", 0, 0);
    const rmgui_draw_resource_t *source = &stream->resources[cmd->resource];
    if (source->kind != RMGUI_RESOURCE_SUBSTREAM && source->kind != RMGUI_RESOURCE_CAPTURE_RGBA)
        return RMGUI_REPLAY_OK;
    rmgui_target_blit_args_t blit;
    memcpy(&blit, cmd->data, sizeof blit);
    rmgui_rect_t clip = rmgui_rect_intersect(cmd->clip, cmd->rect);
    if (cmd->op == RMGUI_CMD_COMPOSITE) {
        rmgui_target_composite_args_t args;
        rmgui_replay_result_t r = native_pool_payload(b, stream, blit.extra, &args, sizeof args);
        if (r != RMGUI_REPLAY_OK) return r;
        if (args.nearest) return RMGUI_REPLAY_OK;
        clip = rmgui_rect_intersect(clip, args.mask);
        if (args.shape_resource != UINT32_MAX) clip = rmgui_rect_intersect(clip, args.shape_rect);
    }
    if (cmd->op == RMGUI_CMD_BLIT_MASKED) {
        rmgui_target_mask_args_t args;
        rmgui_replay_result_t r = native_pool_payload(b, stream, blit.extra, &args, sizeof args);
        if (r != RMGUI_REPLAY_OK) return r;
        clip = rmgui_rect_intersect(clip, args.mask);
    }
    clip = rmgui_rect_intersect(clip, (rmgui_rect_t){0, 0, stream->width, stream->height});
    if (clip.w <= 0 || clip.h <= 0) return RMGUI_REPLAY_OK;
    if (cmd->rect.w <= 0 || cmd->rect.h <= 0 || blit.src.w <= 0 || blit.src.h <= 0 ||
        ((int64_t)blit.src.w <= 2 * (int64_t)cmd->rect.w &&
         (int64_t)blit.src.h <= 2 * (int64_t)cmd->rect.h)) return RMGUI_REPLAY_OK;
    int width = blit.src.w, height = blit.src.h;
    native_pool_scratch(b, width, height);
    for (unsigned level = 0; level < 24 && ((int64_t)width > 2 * (int64_t)cmd->rect.w ||
        (int64_t)height > 2 * (int64_t)cmd->rect.h); ++level) {
        if ((int64_t)width > 2 * (int64_t)cmd->rect.w) width /= 2;
        if ((int64_t)height > 2 * (int64_t)cmd->rect.h) height /= 2;
    }
    return native_pool_surface(b, width, height, 1);
}

static rmgui_replay_result_t native_pool_walk(native_pool_budget_t *b,
    const rmgui_draw_stream_t *stream, unsigned depth)
{
    if (!stream || depth == RMGUI_TARGET_LAYER_DEPTH_MAX)
        return native_pool_failure(b, RMGUI_REPLAY_STORAGE_EXHAUSTED, "pool-depth",
            "effect tree exceeds 32 isolated scopes", 0, 0);
    for (size_t i = 0; i < stream->command_count; ++i) {
        const rmgui_draw_command_t *cmd = &stream->commands[i];
        b->run->verdict.opcode = cmd->op;
        b->run->verdict.command_index = i;
        rmgui_replay_result_t r = RMGUI_REPLAY_OK;
        if (!depth && !b->ordered_root &&
            (cmd->op == RMGUI_CMD_CAPTURE || cmd->op == RMGUI_CMD_BACKDROP_BLUR)) {
            r = native_pool_surface(b, stream->width, stream->height, 1);
            if (r != RMGUI_REPLAY_OK) return r;
            b->ordered_root = 1;
        }
        switch (cmd->op) {
        case RMGUI_CMD_LAYER_SHADOW: {
            rmgui_target_array_args_t array;
            rmgui_target_layer_shadow_args_t args;
            memcpy(&array, cmd->data, sizeof array);
            r = native_pool_payload(b, stream, array.offset, &args, sizeof args);
            if (r == RMGUI_REPLAY_OK && args.transform.opacity && args.shadow.color.a) {
                int64_t width = (int64_t)cmd->rect.w + 6*(int64_t)args.shadow.blur_px;
                int64_t height = (int64_t)cmd->rect.h + 6*(int64_t)args.shadow.blur_px;
                if (width > INT_MAX || height > INT_MAX)
                    r = native_pool_failure(b, RMGUI_REPLAY_STORAGE_EXHAUSTED, "pool-dimensions",
                        "analytic shadow mask extent overflows native dimensions", cmd->rect.w, cmd->rect.h);
                else r = native_pool_surface(b, (int)width, (int)height, 1);
            }
            break;
        }
        case RMGUI_CMD_IMAGE_BLUR: case RMGUI_CMD_BACKDROP_BLUR:
            r = native_pool_explicit(b, stream, cmd);
            break;
        case RMGUI_CMD_BLIT_FILTERED: case RMGUI_CMD_BLIT_MASKED:
        case RMGUI_CMD_BLIT_SHAPED: case RMGUI_CMD_COMPOSITE:
            r = native_pool_minify(b, stream, cmd);
            break;
        default: break;
        }
        if (r != RMGUI_REPLAY_OK) return r;
    }
    for (size_t i = 0; i < stream->resource_count; ++i)
        if (stream->resources[i].kind == RMGUI_RESOURCE_SUBSTREAM) {
            rmgui_replay_result_t r = native_pool_walk(b, stream->resources[i].borrowed, depth + 1);
            if (r != RMGUI_REPLAY_OK) return r;
        }
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t native_pool_storage(const bench_scene_t *scene,
    rmgui_replay_desc_t *storage, native_run_t *run)
{
    static native_pool_budget_t budget;
    budget = (native_pool_budget_t){.run = run};
    run->stage = "pool-probe";
    run->verdict = (rmgui_replay_status_t){.opcode = RMGUI_CMD_COUNT, .command_index = SIZE_MAX};
    run->verdict_valid = 1;
    const char *refused = NULL;
    show_native_mode(1);
    rmgui_draw_stream_t *stream = record_frame(scene, &refused);
    show_native_mode(0);
    if (!stream)
        return native_pool_failure(&budget, RMGUI_REPLAY_REFUSED, "pool-probe",
            refused ? refused : "scene recording failed", 0, 0);
    rmgui_replay_result_t r = RMGUI_REPLAY_OK;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &budget.max_texture);
    if (!showcase_pools_require(&budget.pools, stream, NULL, 0, scene->width, scene->height))
        r = native_pool_failure(&budget, RMGUI_REPLAY_STORAGE_EXHAUSTED, "pool-probe",
            "native pool probe exceeds the bounded tier or source inventory", 0, 0);
    else {
        r = native_pool_charge(&budget, budget.pools.root_width, budget.pools.root_height, 4, 2);
        for (int c = 0; r == RMGUI_REPLAY_OK && c < SHOWCASE_POOL_CLASSES; ++c)
            for (size_t i = 0; r == RMGUI_REPLAY_OK && i < budget.pools.count[c]; ++i) {
                const rmgui_replay_pool_t *tier = &budget.pools.tiers[c][i];
                r = native_pool_charge(&budget, tier->width, tier->height,
                    c == SHOWCASE_POOL_MASK ? 1 : 4, tier->count);
            }
        if (r == RMGUI_REPLAY_OK) r = native_pool_walk(&budget, stream, 0);
        if (r == RMGUI_REPLAY_OK && budget.scratch_width) {
            run->verdict.opcode = RMGUI_CMD_COUNT;
            run->verdict.command_index = SIZE_MAX;
            r = native_pool_surface(&budget, budget.scratch_width, budget.scratch_height, 2);
        }
    }
    rmgui_target_discard(stream);
    if (r == RMGUI_REPLAY_OK) {
        *storage = result.desc;
        storage->instances = INSTANCE_BUDGET;
        showcase_pools_describe(&budget.pools, storage);
        run->verdict_valid = 0;
        run->stage = "create";
    }
    return r;
}

static void native_batch_profile(const bench_scene_t *, gpu_t *, rmgui_native_t *);

static void measure_native(const bench_scene_t *s, int frames, int warmup)
{
    gpu_t gpu = {0};
    rmgui_native_t *native = NULL;
    native_run_t *run = &result.native;
    rmgui_replay_desc_t storage = {0};
    rmgui_replay_result_t r = native_pool_storage(s, &storage, run);
    if (r == RMGUI_REPLAY_OK) r = gpu_open(&gpu, s->width, s->height, &storage, 0);
    rmgui_native_desc_t desc = {.storage = storage,
        .vertices = INSTANCE_BUDGET, .indices = 3 * INSTANCE_BUDGET,
        .parameters = INSTANCE_BUDGET, .runs = INSTANCE_BUDGET,
        .passes = 1024, .dependencies = 1024};
    desc.storage.readback = bench_readback;
    if (r == RMGUI_REPLAY_OK) r = rmgui_native_create(&native, &desc);
    if (native_profile_only) {
        batch_native = native;
        for (int i = 0; r == RMGUI_REPLAY_OK && i < warmup + 1; ++i) {
            frame_times_t times = {0};
            rmgui_native_stats_t counters = {0};
            r = native_frame(s, &gpu, native, 0, NULL, &times, &counters);
        }
        if (r == RMGUI_REPLAY_OK) native_batch_profile(s, &gpu, native);
        else ++batch_diagnostic_failures;
        batch_native = NULL;
        rmgui_native_release(native); gpu_close(&gpu);
        if (mesh_scene(s)) rmgui_showcase_mesh_presenter(0);
        return;
    }
    for (int i = 0; r == RMGUI_REPLAY_OK && i < warmup + frames + 2 + changed_frames; ++i) {
        changed_frame_phase=i&1;
        int verify = i >= warmup + frames + 1;
        if (verify) {
            mesh_step(s);
            const rmgui_fb_t *fb = cpu_paint(s);
            memcpy(reference_pixels, fb->pixels, (size_t)s->width * s->height * 4);
            if (changed_frames) {
                rmgui_fb_t changed={s->width,s->height,reference_pixels};
                rmgui_target_t target=rmgui_target_cpu(&changed);
                rmgui_draw_fill_rect_to(&target,changed_frame_rect(s),(rmgui_color_t){251,37,173,255});
            }
            if (mesh_scene(s)) mesh_oracle(s);
        }
        frame_times_t t = {0};
        rmgui_native_stats_t c = {0};
        r = native_frame(s, &gpu, native, verify, NULL, &t, &c);
        if (r != RMGUI_REPLAY_OK) break;
        run->cpu_fallbacks_observed += c.cpu_fallbacks;
        if (i == 0) {
            run->first = c; run->mesh_first = run->mesh_steady;
            add(&run->cold, t.total); continue;
        }
        if (verify) {
            size_t stride = (size_t)s->width * 4;
            for (int y = 0; y < s->height; ++y)
                memcpy(readback_scratch + (size_t)y * stride,
                    readback_pixels + (size_t)(s->height - 1 - y) * stride, stride);
            if (mesh_scene(s)) {
                run->mesh_checked = 1;
                run->mesh_pass = native_bench_mesh_compare(
                    (native_image){reference_pixels, s->width, s->height, stride},
                    (native_image){readback_scratch, s->width, s->height, stride}, 1);
            }
            run->comparison_class = native_bench_compare(result.info.ops, RMGUI_CMD_COUNT, &run->aggregate,
                (native_image){reference_pixels, s->width, s->height, stride},
                (native_image){readback_scratch, s->width, s->height, stride}, &run->check);
            run->checked = 1;
            if (changed_frames && !run->check.pass) break;
            continue;
        }
        if (i <= warmup) continue;
        run->steady = c;
#define STEADY_MAX(field, value) do { if ((value) > run->field) run->field = (value); } while (0)
        STEADY_MAX(max_ui_draws, c.draws);
        STEADY_MAX(max_glyph_upload_bytes, c.glyph_upload_bytes);
        STEADY_MAX(max_image_upload_bytes, c.image_upload_bytes);
        STEADY_MAX(max_readbacks, c.readbacks);
#undef STEADY_MAX
        add(&run->record, t.record); add(&run->prepare, t.prepare);
        add(&run->consume, t.consume); add(&run->total, t.total);
        add(&run->mesh_prepare, run->mesh_steady.prepare_ms);
        add(&run->mesh_submit, run->mesh_steady.draw_submit_ms);
        add(&run->wait_sync, t.total - t.record - t.prepare - t.consume);
        if (t.gpu >= 0) add(&run->gpu, t.gpu);
    }
    if (r == RMGUI_REPLAY_OK && run->checked && run->check.pass && !run->cpu_fallbacks_observed &&
        run->comparison_class == NATIVE_CLASS_COUNT && run->aggregate.translucent_overdraw_depth >= 64)
        native_check_overdraw_control(s, &gpu, native);
    run->status = r == RMGUI_REPLAY_REFUSED ? "REFUSED" :
        r == RMGUI_REPLAY_STORAGE_EXHAUSTED || r == RMGUI_REPLAY_ATLAS_FULL ||
        r == RMGUI_REPLAY_GLYPH_TOO_LARGE ? "CAPACITY" :
        r != RMGUI_REPLAY_OK ? "ERROR" :
        !run->checked || !run->check.pass || run->cpu_fallbacks_observed ||
        run->mesh_cpu_rasterizations || (mesh_scene(s) && (!run->mesh_checked || !run->mesh_pass)) ||
        (run->overdraw_control.attempted && !run->overdraw_control.pass) ? "FAIL" : "PASS";
    if (r == RMGUI_REPLAY_OK) run->stage =
        run->overdraw_control.attempted && !run->overdraw_control.pass ? "overdraw-control" : "complete";
    printf("NATIVE scene=%s native: %s", s->name, run->status);
    if (run->verdict_valid && r != RMGUI_REPLAY_OK)
        printf("(opcode %u) command_index=%zu", run->verdict.opcode, run->verdict.command_index);
    printf(" stage=%s result=%s", run->stage, result_name(r));
    if (run->pool_error)
        printf(" pool_error=\"%s\" requested_extent=%dx%d",
            run->pool_error, run->pool_width, run->pool_height);
    printf(" median_ms=");
    if (run->total.n) printf("%.3f\n", summarize(&run->total).median);
    else puts("unavailable");
    rmgui_native_release(native);
    gpu_close(&gpu);
    if (mesh_scene(s)) rmgui_showcase_mesh_presenter(0);
    if (changed_frames) {
        const rmgui_fb_t *fb=cpu_paint(s);
        memcpy(reference_pixels,fb->pixels,(size_t)s->width*s->height*4);
    }
}

/* Size create capacities from a probe recording. 0, or nonzero with status set. */
static int size_capacity(const bench_scene_t *s)
{
    const char *refused;
    rmgui_draw_stream_t *st = record_frame(s, &refused);
    if (!st) {
        result.status = "REFUSED"; result.refused_stage = "record"; result.refused_op = refused;
        return 1;
    }
    result.info = (stream_info_t){.width = 1, .height = 1};
    stream_info(st, &result.info, 0);
    /* The showcase presenter's slot policy: exact per-class source/mask/surface
     * extents and viewport-sized roots; viewport-extent defaults otherwise. */
    bench_pools_valid = showcase_pools_require(&bench_pools, st, NULL, 0, s->width, s->height);
    rmgui_target_discard(st);
    result.exact_capable = has_flag(&result.info, REPLAY_OP_EXACT_BLEND);
    result.snapshot = has_flag(&result.info, REPLAY_OP_DESTINATION_SNAPSHOT) || result.exact_capable;
    rmgui_replay_desc_t *d = &result.desc;
    /* Every stream resource (glyphs included) takes a bind-table entry and
     * an upload record, so resources covers the recursive total. */
    *d = (rmgui_replay_desc_t){.instances = result.info.instances + 64,
        .resources = result.info.resources + 4, .glyphs = result.info.glyphs + 16,
        .image_resources = result.info.images + 1,
        .atlas_width = 2048, .atlas_height = 2048,
        .resource_width = result.info.width, .resource_height = result.info.height};
    /* Probe estimates are conservative; only a real prepare reaching this
     * budget is classified as an instance-capacity refusal. */
    if (d->instances > INSTANCE_BUDGET) d->instances = INSTANCE_BUDGET;
    if (result.snapshot) {
        if (d->resource_width < s->width) d->resource_width = s->width;
        if (d->resource_height < s->height) d->resource_height = s->height;
    }
    if (bench_pools_valid) showcase_pools_describe(&bench_pools, d);
    d->upload_bytes = result.info.uploads + upload_size(2048, 2048, 1) +
        d->instances * sizeof(replay_vertex_t);
    printf("STREAM scene=%s commands=%zu resources=%zu glyph_resources=%zu image_resources=%zu "
        "placements=%zu instances_estimate=%zu\n", s->name, result.info.commands, result.info.resources,
        result.info.glyphs, result.info.images, result.info.placements, result.info.instances);
    return 0;
}

/* Descriptor-backed storage: per-class slot pools and destination roots (or
 * two RGBA8 slots per image binding by default), R8 atlas, instance vertices,
 * independent polygon image plus staging, and texture upload plus rollback
 * staging. Family-specific resources are not included. */
typedef struct { size_t slots, atlas, instances, polygon, staging, total; } gpu_estimate_t;
static gpu_estimate_t gpu_estimate(const rmgui_replay_desc_t *d)
{
    gpu_estimate_t e = {
        .slots = d->image_pools ? showcase_pools_bytes(&bench_pools) :
            d->image_resources * (size_t)d->resource_width * (size_t)d->resource_height * 8,
        .atlas = (size_t)d->atlas_width * (size_t)d->atlas_height,
        .instances = d->instances * sizeof(replay_vertex_t),
        .polygon = ((d->upload_bytes / sizeof(rmgui_draw_point_t) + 4 * d->instances + 1023) / 1024) * 1024 * 16,
        .staging = 2 * d->upload_bytes +
            ((d->upload_bytes / sizeof(rmgui_draw_point_t) + 4 * d->instances + 1023) / 1024) * 1024 * 16};
    e.total = e.slots + e.atlas + e.instances + e.polygon + e.staging;
    return e;
}

/* Open GPU state, growing capacities on bounded storage/atlas exhaustion, and
 * run the verified first FAST frame. 0 on success, else status set. */
static int open_verified(const bench_scene_t *s, gpu_t *gpu)
{
    for (int attempt = 0; attempt < 8; ++attempt) {
        if (gpu_estimate(&result.desc).total > GPU_PERSISTENT_BUDGET) {
            result.status = "CAPACITY";
            result.capacity_kind = "BENCH_GPU_MEMORY_BUDGET";
            result.error = "replay persistent GPU estimate exceeds the 1 GiB benchmark budget";
            return 1;
        }
        GLint max_texture = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture);
        size_t polygon_texels = ((result.desc.upload_bytes / sizeof(rmgui_draw_point_t) +
            4 * result.desc.instances + 1023) / 1024) * 1024;
        if (polygon_texels / 1024 > (size_t)max_texture || polygon_texels > ((size_t)1 << 24)) {
            result.status = "CAPACITY";
            result.capacity_kind = "BENCH_POLYGON_TEXTURE_LIMIT";
            result.error = "polygon storage exceeds the backend texture or 2^24 texel limit";
            return 1;
        }
        rmgui_replay_result_t r = gpu_open(gpu, s->width, s->height, &result.desc, 1);
        const char *refused = NULL, *stage = "create";
        if (r == RMGUI_REPLAY_OK) {
            frame_times_t t;
            r = replay_frame(s, gpu, 0, NULL, readback_pixels, &t, &result.run[0].first, &refused, &stage);
        }
        if (r == RMGUI_REPLAY_OK) return 0;
        gpu_close(gpu);
        rmgui_replay_desc_t *d = &result.desc;
        if (r == RMGUI_REPLAY_REFUSED) {
            result.status = "REFUSED"; result.refused_op = refused ? refused : "-";
            result.refused_stage = stage;
            return 1;
        }
        if (r == RMGUI_REPLAY_STORAGE_EXHAUSTED && result.replay_status_valid) {
            switch (result.replay_status.capacity) {
            case RMGUI_REPLAY_CAPACITY_INSTANCES:
                if (d->instances == INSTANCE_BUDGET) {
                    result.status = "CAPACITY";
                    result.capacity_kind = "INSTANCES";
                    result.error = "prepare reached the 131072-instance benchmark budget";
                    result.refused_stage = stage;
                    return 1;
                }
                d->instances *= 2;
                if (d->instances > INSTANCE_BUDGET) d->instances = INSTANCE_BUDGET;
                break;
            case RMGUI_REPLAY_CAPACITY_RESOURCES: d->resources *= 2; break;
            case RMGUI_REPLAY_CAPACITY_IMAGES:
                d->image_resources *= 2;
                for (int c = 0; c < SHOWCASE_POOL_CLASSES; ++c)
                    for (size_t k = 0; k < bench_pools.count[c]; ++k) bench_pools.tiers[c][k].count *= 2;
                break;
            case RMGUI_REPLAY_CAPACITY_ATLAS: d->glyphs *= 2; break;
            case RMGUI_REPLAY_CAPACITY_UPLOAD: case RMGUI_REPLAY_CAPACITY_STAGING:
                d->upload_bytes *= 2; break;
            default:
                result.status = "CAPACITY"; result.capacity_kind = "UNCLASSIFIED";
                result.error = "prepare exhausted storage without a capacity class"; return 1;
            }
            if (d->resources < d->image_resources) d->resources = d->image_resources;
        } else if ((r == RMGUI_REPLAY_ATLAS_FULL || r == RMGUI_REPLAY_GLYPH_TOO_LARGE) &&
                   d->atlas_width < 8192) {
            d->atlas_width *= 2; d->atlas_height *= 2;
            d->upload_bytes += upload_size(d->atlas_width, d->atlas_height, 1);
        } else {
            result.status = "ERROR"; result.error = result_name(r); result.refused_stage = stage;
            return 1;
        }
        fprintf(stderr, "GROW scene=%s stage=%s result=%s instances=%zu resources=%zu upload=%zu atlas=%d\n",
            s->name, stage, result_name(r), d->instances, d->resources, d->upload_bytes, d->atlas_width);
    }
    result.status = "CAPACITY"; result.error = "capacity growth exhausted";
    return 1;
}

static void measure_cpu(const bench_scene_t *s, gpu_t *gpu, int frames, int warmup)
{
    for (int i = 0; i < warmup + frames + 1; ++i) {
        double t0 = now_ms(), upload, draw, gpu_ms;
        mesh_step(s);
        const rmgui_fb_t *fb = cpu_paint(s);
        double t1 = now_ms();
        int verify = i == warmup + frames; /* extra verified frame, not timed */
        present_cpu(gpu, fb, (rmgui_rect_t){0, 0, s->width, s->height}, verify ? readback_pixels : NULL,
            &upload, &draw, &gpu_ms);
        double t2 = now_ms();
        if (verify) compare_frame(&result.a_check, fb->pixels, readback_pixels, s->width, s->height,
            tolerances[RMGUI_CMD_REPLACE], 0, 1, NULL);
        if (i < warmup || verify) continue;
        add(&result.a_total, t2 - t0); add(&result.a_raster, t1 - t0);
        add(&result.a_upload, upload); add(&result.a_draw, draw);
        if (gpu_ms >= 0) add(&result.a_gpu, gpu_ms);
    }
}

static int measure_replay(const bench_scene_t *s, gpu_t *gpu, replay_run_t *run, int frames, int warmup)
{
    for (int i = 0; i < warmup + frames; ++i) {
        frame_times_t t;
        const char *refused = NULL, *stage = NULL;
        rmgui_replay_result_t r = replay_frame(s, gpu, run->exact, NULL, NULL, &t, &run->steady, &refused, &stage);
        if (r != RMGUI_REPLAY_OK) {
            result.status = r == RMGUI_REPLAY_REFUSED ? "REFUSED" : "ERROR";
            result.refused_op = refused; result.refused_stage = stage; result.error = result_name(r);
            return 1;
        }
        if (i < warmup) continue;
        add(&run->record, t.record); add(&run->prepare, t.prepare); add(&run->consume, t.consume);
        add(&run->wait_sync, t.total - t.record - t.prepare - t.consume);
        add(&run->total, t.total);
        if (t.gpu >= 0) add(&run->gpu, t.gpu);
    }
    return 0;
}

/* Verified frame in this mode against a fresh direct-CPU reference. */
static int verify_replay(const bench_scene_t *s, gpu_t *gpu, replay_run_t *run, const unsigned char *reference)
{
    frame_times_t t;
    counters_t c;
    const char *refused = NULL, *stage = NULL;
    rmgui_replay_result_t r = replay_frame(s, gpu, run->exact, NULL, readback_pixels, &t,
        run->exact ? &run->first : &c, &refused, &stage);
    if (r != RMGUI_REPLAY_OK) {
        result.status = r == RMGUI_REPLAY_REFUSED ? "REFUSED" : "ERROR";
        result.refused_op = refused; result.refused_stage = stage; result.error = result_name(r);
        return 1;
    }
    int measured_only;
    tolerance_t bound = scene_bound(&result.info, run->exact, &measured_only);
    compare_frame(&run->check, reference, readback_pixels, s->width, s->height, bound, measured_only, 0,
        overlap_limit);
    if (mesh_scene(s) && !gpu->mesh_check) run->check.pass = 0;
    return 0;
}

/* ------------------------------------------------------------ damage cases */
enum { DAMAGE_FULL, DAMAGE_CARET, DAMAGE_SCROLL };
static const char *const DAMAGE_NAMES[] = {"full_repaint", "caret_blink", "scroll"};
static int scroll_x, scroll_y, scroll_dir;

static void damage_action(int which)
{
    if (which == DAMAGE_FULL) g.damage_full = 1;
    else if (which == DAMAGE_CARET) (void)rmgui_showcase_advance(CARET_HALF_PERIOD_MS);
    else { rmgui_showcase_wheel(scroll_x, scroll_y, 0, scroll_dir); scroll_dir = -scroll_dir; }
}

/* Advance the showcase one state step with its own CPU frame; returns damage. */
static rmgui_rect_t showcase_step(int which)
{
    int x = 0, y = 0, w = 0, h = 0;
    if (strcmp(rmgui_showcase_page_label(g.page), "TASKBAR") == 0)
        rmgui_showcase_mesh_presenter(0);
    damage_action(which);
    FATAL(rmgui_showcase_frame() == 0);
    if (!rmgui_showcase_damage(&x, &y, &w, &h)) return (rmgui_rect_t){0, 0, 0, 0};
    return (rmgui_rect_t){x, y, w, h};
}

static int find_scroll(void)
{
    static const char *const kinds[] = {"scroll-pane", "layout-scroll", "shapes-scroll",
        "scroll-track-y", "doc-thumb", "settings-list"};
    for (size_t k = 0; k < sizeof kinds / sizeof *kinds; ++k)
        for (int i = 0; i < g.hotspot_count; ++i)
            if (strcmp(g.hotspots[i].kind, kinds[k]) == 0) {
                rmgui_rect_t r = g.hotspots[i].rect;
                scroll_x = r.x + r.w / 2; scroll_y = r.y + r.h / 2; scroll_dir = 1;
                return 1;
            }
    return 0;
}

static void measure_damage(const bench_scene_t *s, gpu_t *gpu, damage_run_t *d, int which, int frames, int warmup)
{
    d->name = DAMAGE_NAMES[which];
    (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
    if (which == DAMAGE_CARET && focused_node() < 0) { d->reason = "no focused entry"; return; }
    if (which == DAMAGE_SCROLL && !find_scroll()) { d->reason = "no scroll hotspot"; return; }
    rmgui_rect_t probe = showcase_step(which);
    size_t sheet = (size_t)s->width * (size_t)s->height, area = (size_t)probe.w * (size_t)probe.h;
    if (area == 0) { d->reason = "action produced no damage"; return; }
    if (which != DAMAGE_FULL && area >= sheet) { d->reason = "showcase repaints the whole sheet"; return; }
    d->applicable = 1;
    const rmgui_fb_t *fb = rmgui_showcase_framebuffer();
    double ignored_upload, ignored_draw, ignored_gpu;
    present_cpu(gpu, fb, (rmgui_rect_t){0, 0, s->width, s->height}, NULL, &ignored_upload, &ignored_draw, &ignored_gpu);
    for (int i = 0; i < warmup + frames + 1; ++i) {
        double t0 = now_ms(), upload, draw, gpu_ms;
        rmgui_rect_t dirty = showcase_step(which);
        double t_step = now_ms();
        fb = rmgui_showcase_framebuffer();
        int last = i == warmup + frames; /* extra verified frame, not timed */
        present_cpu(gpu, fb, dirty, last ? readback_pixels : NULL, &upload, &draw, &gpu_ms);
        double t1 = now_ms();
        if (last) compare_frame(&d->cpu_check, fb->pixels, readback_pixels, s->width, s->height,
            tolerances[RMGUI_CMD_REPLACE], 0, 1, NULL);
        if (i < warmup || last) continue;
        add(&d->cpu_total, t1 - t0);
        add(&d->cpu_step, t_step - t0);
        if (gpu_ms >= 0) add(&d->cpu_gpu, gpu_ms);
        add(&d->area, (double)dirty.w * dirty.h);
        if (dirty.w <= 0 || dirty.h <= 0) ++d->empty_frames;
    }
    frame_times_t t;
    counters_t c;
    const char *refused = NULL, *stage = NULL;
    if (replay_frame(s, gpu, 0, NULL, NULL, &t, &c, &refused, &stage) != RMGUI_REPLAY_OK) {
        d->reason = "GPU full frame failed"; d->applicable = 0; return;
    }
    for (int i = 0; i < warmup + frames + 1; ++i) {
        rmgui_rect_t dirty = showcase_step(which);
        int last = i == warmup + frames; /* extra verified frame, not timed */
        if (dirty.w <= 0 || dirty.h <= 0) continue; /* counted by the CPU loop */
        rmgui_replay_result_t r = replay_frame(s, gpu, 0, &dirty, last ? readback_pixels : NULL,
            &t, &c, &refused, &stage);
        if (r != RMGUI_REPLAY_OK) { d->reason = result_name(r); d->applicable = 0; return; }
        if (last) {
            int measured_only;
            tolerance_t bound = scene_bound(&result.info, 0, &measured_only);
            compare_frame(&d->gpu_check, mesh_scene(s) ? reference_pixels :
                rmgui_showcase_framebuffer()->pixels, readback_pixels,
                s->width, s->height, bound, measured_only, 0, overlap_limit);
            if (mesh_scene(s) && !gpu->mesh_check) d->gpu_check.pass = 0;
        }
        if (i < warmup || last) continue;
        add(&d->gpu_record, t.record); add(&d->gpu_prepare, t.prepare);
        add(&d->gpu_consume, t.consume); add(&d->gpu_total, t.total);
        if (t.gpu >= 0) add(&d->gpu_gpu, t.gpu);
    }
}

/* ------------------------------------------------------------ JSON */
static FILE *json;
static int scene_written;

static void json_string(const char *s)
{
    fputc('"', json);
    for (; s && *s; ++s) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') fprintf(json, "\\%c", c);
        else if (c < 0x20) fprintf(json, "\\u%04x", c);
        else fputc(c, json);
    }
    fputc('"', json);
}

static void json_maybe_string(const char *s)
{
    if (s) json_string(s); else fputs("null", json);
}

static void json_stats(const char *key, const series_t *s)
{
    summary_t m = summarize(s);
    fprintf(json, "\"%s\":", key);
    if (!m.n) { fputs("null", json); return; }
    fprintf(json, "{\"n\":%d,\"median_ms\":%.4f,\"p95_ms\":%.4f,\"min_ms\":%.4f,\"max_ms\":%.4f,\"mean_ms\":%.4f}",
        m.n, m.median, m.p95, m.min, m.max, m.mean);
}

static void batch_log_line(const char *line)
{
    size_t bytes = strlen(line);
    FATAL(bytes <= BATCH_LOG_BYTES - batch_log_bytes);
    FATAL(fwrite(line, 1, bytes, stdout) == bytes);
    batch_log_bytes += bytes;
}

static long batch_json_begin_record(void)
{
    if (batch_json_full) return -1;
    long position = ftell(batch_json);
    FATAL(position >= 0);
    return position;
}

static void batch_json_end_record(long start, int frame)
{
    int kept = start >= 0;
    if (kept) {
        long end = ftell(batch_json);
        FATAL(end >= start);
        if ((size_t)end > BATCH_JSON_BYTES - BATCH_JSON_RESERVE) {
            FATAL(fflush(batch_json) == 0);
            FATAL(ftruncate(fileno(batch_json), start) == 0);
            FATAL(fseek(batch_json, start, SEEK_SET) == 0);
            batch_json_full = 1;
            kept = 0;
        }
    }
    if (frame) {
        if (kept) ++batch_json_frames; else ++batch_json_omitted_frames;
    } else {
        if (kept) ++batch_json_batches; else ++batch_json_omitted_batches;
    }
}

static void batch_timers_open(const char *dir)
{
    if (!batch_timer_enabled) return;
    batch_clear_policy_self_check();
    char path[4096], renderer[sizeof gl_renderer];
    copy_string(renderer, sizeof renderer, gl_renderer);
    for (size_t i = 0; renderer[i]; ++i)
        if (renderer[i] >= 'A' && renderer[i] <= 'Z') renderer[i] += 'a' - 'A';
    batch_renderer_class = !renderer[0] ? "unknown" :
        strstr(renderer, "llvmpipe") || strstr(renderer, "softpipe") ||
        strstr(renderer, "swiftshader") || strstr(renderer, "software") ||
        strstr(renderer, "swrast") || !strncmp(renderer, "angle", 5) ||
        !strncmp(renderer, "webkit", 6) || !strncmp(renderer, "webgl", 5) ? "software" : "hardware";
    batch_query_counter = (query_counter_fn)eglGetProcAddress("glQueryCounterEXT");
    get_query_fn get_query = (get_query_fn)eglGetProcAddress("glGetQueryivEXT");
    batch_delete_queries = (delete_queries_fn)eglGetProcAddress("glDeleteQueriesEXT");
    if (timer_available && batch_query_counter && get_query && batch_delete_queries) {
        get_query(GL_TIMESTAMP_EXT_, GL_QUERY_COUNTER_BITS_EXT_, &batch_timer_bits);
        if (glGetError() == GL_NO_ERROR && batch_timer_bits > 0 && batch_timer_bits <= 64) {
            batch_queries = calloc(BATCH_TIMER_RECORDS * 2, sizeof *batch_queries);
            batch_records = calloc(BATCH_TIMER_RECORDS, sizeof *batch_records);
            batch_reference_pixels = malloc(MAX_BYTES);
            FATAL(batch_queries && batch_records && batch_reference_pixels);
            gen_queries(BATCH_TIMER_RECORDS * 2, batch_queries);
            batch_timer_available = glGetError() == GL_NO_ERROR;
            for (size_t i = 0; i < BATCH_TIMER_RECORDS * 2u; ++i)
                if (!batch_queries[i]) batch_timer_available = 0;
            batch_timer_reason = batch_timer_available ? NULL : "timestamp query allocation failed";
        } else batch_timer_reason = "GL_TIMESTAMP_EXT has no supported counter bits";
    }
    FATAL(snprintf(path, sizeof path, "%s/gpu-batches.jsonl", dir) < (int)sizeof path);
    batch_json = fopen(path, "w");
    FATAL(batch_json != NULL);
    FILE *saved = json;
    json = batch_json;
    fprintf(json, "{\"schema\":\"rmgui-gpu-batches/1\",\"record\":\"metadata\","
        "\"available\":%s,\"reason\":", batch_timer_available ? "true" : "false");
    json_maybe_string(batch_timer_reason);
    fputs(",\"renderer\":", json); json_string(gl_renderer);
    fprintf(json, ",\"renderer_class\":\"%s\",\"timer\":\"GL_TIMESTAMP_EXT pairs\","
        "\"counter_bits\":%d,\"max_records_per_frame\":%d,\"max_samples_per_scene_mode\":%d,\"max_policies_per_sample\":2,"
        "\"sampling\":\"replay diagnostics follow their timed mode; native diagnostics run after ALL timing/damage series with independent scene initialization and excluded warmup; replay CLEAR plus eligible DONTCARE; native CLEAR; no measured warmup, CPU upload or damage frames\","
        "\"draw_span\":\"before sg_draw to next traced GL command\","
        "\"pass_span\":\"before sg_begin_pass to next traced GL command; includes attachment setup and clear\","
        "\"timestamp_span_limit\":\"may include GPU idle awaiting host submission and profiler synchronization; not pure shader execution or isolated clear; ordinary benchmark is authoritative end-to-end\","
        "\"opcode_attribution\":\"instance-buffer offsets; rounded settings[0]; gradient options_bits[0]; unique layer-shadow and invert pipelines; capture destination attachments\","
        "\"infrastructure_opcode\":\"null for root presentation and snapshot copies\","
        "\"record_self_check\":\"rounded and gradient records must retain a valid uniform-derived opcode\","
        "\"clear_policy_scope\":\"host output pass only; offscreen pass policies unchanged\","
        "\"clear_elision_predicate\":\"sealed full-frame stream; command[0] REPLACE flags=0; rect and clip exactly viewport; transparent_initial=1; no initial image or damage\","
        "\"clear_elision_self_check\":\"accept full REPLACE; reject preceding draw, flags, partial rect or clip, consumed phase and extent mismatch\","
        "\"clear_pair_source\":\"independent consumed descriptors share one sealed commands/payload recording; no scene recording or advancement between policies\","
        "\"clear_parity\":\"DONTCARE output must byte-match CLEAR output; readbacks occur after frame timer completion\","
        "\"log_reduction\":\"GPU_BATCH_SUMMARY per scene/mode/policy across diagnostic samples; full measured records regardless of raw serialization omission\","
        "\"log_groups\":\"oOP=exact opcode; b=basic mixed; g=general mixed; i=infrastructure; pc/pb=output clear/begin; oc/ob=offscreen clear/begin; tuple=GPU ns/draws/instances/records\","
        "\"serialization\":\"whole-record JSONL prefix; omitted frame/batch counts in final summary; log overflow groups fold into other tuple\","
        "\"json_byte_limit\":%u,\"diagnostic_stdout_byte_limit\":%u}\n",
        batch_renderer_class, batch_timer_bits, BATCH_TIMER_RECORDS, BATCH_TIMER_SAMPLES,
        BATCH_JSON_BYTES, BATCH_LOG_BYTES);
    FATAL(fflush(json) == 0);
    long metadata_bytes = ftell(json);
    FATAL(metadata_bytes >= 0 && (size_t)metadata_bytes <= BATCH_JSON_BYTES - BATCH_JSON_RESERVE);
    FATAL((sizeof rows / sizeof *rows) * 4u * BATCH_LOG_LINE_BYTES +
        BATCH_LOG_RESERVE <= BATCH_LOG_BYTES);
    json = saved;
    char line[8192];
    int count = snprintf(line, sizeof line, "GPU_BATCH_TIMERS=%s renderer_class=%s records=%d "
        "samples_per_mode=%d policies_per_sample=2 json_limit=%u stdout_limit=%u output=%s\n",
        batch_timer_available ? "GL_TIMESTAMP_EXT" : batch_timer_reason,
        batch_renderer_class, BATCH_TIMER_RECORDS, BATCH_TIMER_SAMPLES,
        BATCH_JSON_BYTES, BATCH_LOG_BYTES, path);
    FATAL(count >= 0 && (size_t)count < sizeof line);
    batch_log_line(line);
    batch_log_line("GPU_BATCH_TIMING_CONTRACT spans=pre_call_to_next_trace "
        "includes=attachment_setup,host_submission_gaps,profiler_synchronization "
        "not=pure_shader_or_isolated_clear authoritative_e2e=normal_benchmark\n"
        "GPU_BATCH_SUMMARY_SCHEMA scope=scene_mode_policy groups=oOP|b|g|i|pc|pb|oc|ob:"
        "gpu_ns/draws/instances/records other=omitted_category_totals ns=unavailable_if_any_invalid_sample\n");
    FATAL(batch_log_bytes < BATCH_LOG_RESERVE / 2u);
}

static void batch_timers_close(void)
{
    if (!batch_timer_enabled) return;
    if (batch_queries) batch_delete_queries(BATCH_TIMER_RECORDS * 2, batch_queries);
    long prefix_bytes = ftell(batch_json);
    FATAL(prefix_bytes >= 0);
    char line[512];
    int count = snprintf(line, sizeof line,
        "GPU_BATCH_SERIALIZATION json_prefix_bytes=%ld retained_frames=%zu retained_batches=%zu "
        "omitted_frames=%zu omitted_batches=%zu diagnostic_failures=%zu stdout_bytes_before_summary=%zu\n",
        prefix_bytes, batch_json_frames, batch_json_batches, batch_json_omitted_frames,
        batch_json_omitted_batches, batch_diagnostic_failures, batch_log_bytes);
    FATAL(count >= 0 && (size_t)count < sizeof line);
    batch_log_line(line);
    fprintf(batch_json, "{\"record\":\"summary\",\"diagnostic_failures\":%zu,"
        "\"retained_frames\":%zu,\"retained_batches\":%zu,\"omitted_frames\":%zu,"
        "\"omitted_batches\":%zu,\"json_prefix_bytes\":%ld,\"diagnostic_stdout_bytes\":%zu}\n",
        batch_diagnostic_failures, batch_json_frames, batch_json_batches, batch_json_omitted_frames,
        batch_json_omitted_batches, prefix_bytes, batch_log_bytes);
    FATAL(fflush(batch_json) == 0);
    long final_bytes = ftell(batch_json);
    FATAL(final_bytes >= 0 && (size_t)final_bytes <= BATCH_JSON_BYTES);
    free(batch_records);
    free(batch_queries);
    free(batch_reference_pixels);
    free(batch_cloned_streams);
    free(batch_cloned_resources);
    FATAL(fclose(batch_json) == 0);
}

static const char *batch_kind(unsigned kind)
{
    static const char *const names[] = {"solid", "disc", "ring", "line", "polygon",
        "texture", "glyph", "layer", "vertical-gradient", "shade"};
    return kind < sizeof names / sizeof *names ? names[kind] : "unidentified";
}

static void batch_json_members(const batch_timer_record_t *record)
{
    size_t members[RMGUI_CMD_COUNT][REPLAY_SHADE + 1] = {{0}};
    unsigned opcode = record->opcode, kind = UINT32_MAX;
    for (size_t i = 0; i < record->count; ++i) {
        const replay_draw_t *draw = &batch_replay->draws[record->first + i];
        if (i == 0) { opcode = draw->opcode; kind = draw->kind; }
        else {
            if (opcode != draw->opcode) opcode = RMGUI_CMD_COUNT;
            if (kind != draw->kind) kind = UINT32_MAX;
        }
        if (draw->opcode < RMGUI_CMD_COUNT && draw->kind <= REPLAY_SHADE)
            ++members[draw->opcode][draw->kind];
    }
    fputs(",\"opcode\":", json);
    if (opcode < RMGUI_CMD_COUNT) fprintf(json, "%u", opcode); else fputs("null", json);
    fputs(",\"operation\":", json);
    json_maybe_string(opcode < RMGUI_CMD_COUNT ? rmgui__replay_op_names[opcode] : NULL);
    fputs(",\"kind\":", json);
    json_string(record->count ? kind == UINT32_MAX ? "mixed" : batch_kind(kind) :
        batch_label(batch_pipelines, batch_pipeline_count, record->pipeline));
    fputs(",\"members\":[", json);
    int first = 1;
    for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op)
        for (unsigned k = 0; k <= REPLAY_SHADE; ++k)
            if (members[op][k]) {
                fprintf(json, "%s{\"opcode\":%u,\"operation\":", first ? "" : ",", op);
                json_string(rmgui__replay_op_names[op]);
                fputs(",\"kind\":", json); json_string(batch_kind(k));
                fprintf(json, ",\"instance_count\":%zu}", members[op][k]);
                first = 0;
            }
    fputc(']', json);
}

static void batch_json_identity(const bench_scene_t *scene, int exact, int sample, int dontcare)
{
    fputs("\"scene\":", json); json_string(scene->name);
    fprintf(json, ",\"mode\":\"%s\",\"sample\":%d,\"width\":%d,\"height\":%d,\"dpr\":%d,"
        "\"renderer_class\":\"%s\",\"clear_policy\":\"%s\"", exact ? "EXACT" : "FAST", sample,
        scene->width, scene->height, scene->scale, batch_renderer_class, dontcare ? "DONTCARE" : "CLEAR");
}

static void batch_attribute_record(batch_timer_record_t *record)
{
    if (record->is_pass) return;
    const char *label = batch_label(batch_pipelines, batch_pipeline_count, record->pipeline);
    if (!strcmp(label, "rmgui-rounded"))
        FATAL(record->opcode == RMGUI_CMD_STROKE_ROUNDED ||
            record->opcode == RMGUI_CMD_GLOW_ROUNDED || record->opcode == RMGUI_CMD_FRAME_SHADOW);
    if (!strcmp(label, "rmgui-gradient"))
        FATAL(record->opcode == RMGUI_CMD_GRADIENT_LINEAR || record->opcode == RMGUI_CMD_GRADIENT_RADIAL);
    if (record->count || !batch_replay->family_initialized[RMGUI_CMD_INVERT]) return;
    const rmgui__destread_t *destination = rmgui__replay_destread_state(batch_replay);
    if (record->pipeline == destination->invert.id) record->opcode = RMGUI_CMD_INVERT;
    if (record->pipeline != destination->replace.id ||
        record->attachment == destination->root[0].attachment.id ||
        record->attachment == destination->root[1].attachment.id) return;
    for (size_t i = 0; i < batch_replay->draw_count; ++i) {
        const replay_draw_t *draw = &batch_replay->draws[i];
        if (draw->opcode == RMGUI_CMD_CAPTURE && draw->texture < batch_replay->store->texture_count &&
            batch_replay->store->textures[draw->texture].attachment.id == record->attachment) {
            record->opcode = RMGUI_CMD_CAPTURE;
            break;
        }
    }
}

enum { BATCH_PARITY_FAIL = 1u, BATCH_PARITY_UNAVAILABLE = 2u, BATCH_PARITY_PASS = 4u,
    BATCH_PARITY_REFERENCE = 8u, BATCH_PARITY_NA = 16u };

static void batch_log_accumulate(batch_log_totals_t *totals, const gpu_t *gpu,
    const char *status, const char *parity, int eligible, size_t omitted_frames, size_t omitted_batches)
{
    int valid = !strcmp(status, "ok");
    ++totals->samples;
    totals->valid_samples += (size_t)valid;
    totals->eligible_samples += (size_t)eligible;
    totals->dropped += batch_dropped;
    totals->omitted_frames += omitted_frames;
    totals->omitted_batches += omitted_batches;
    if (!valid && (!totals->status || !strcmp(totals->status, "disjoint"))) totals->status = status;
    totals->parity_bits |= !strcmp(parity, "FAIL") ? BATCH_PARITY_FAIL :
        !strcmp(parity, "UNAVAILABLE") ? BATCH_PARITY_UNAVAILABLE :
        !strcmp(parity, "PASS") ? BATCH_PARITY_PASS :
        !strcmp(parity, "REFERENCE") ? BATCH_PARITY_REFERENCE : BATCH_PARITY_NA;
    for (size_t i = 0; i < batch_count; ++i) {
        const batch_timer_record_t *record = &batch_records[i];
        unsigned category;
        if (record->is_pass) {
            int output = record->attachment == gpu->att_r.id;
            category = output ? record->clear ? BATCH_OUTPUT_CLEAR : BATCH_OUTPUT_BEGIN :
                record->clear ? BATCH_OFFSCREEN_CLEAR : BATCH_OFFSCREEN_BEGIN;
        } else {
            unsigned opcode = record->opcode;
            if (record->count) {
                opcode = batch_replay->draws[record->first].opcode;
                for (size_t j = 1; j < record->count; ++j)
                    if (opcode != batch_replay->draws[record->first + j].opcode) {
                        opcode = RMGUI_CMD_COUNT;
                        break;
                    }
            }
            category = opcode < RMGUI_CMD_COUNT ? opcode : BATCH_INFRASTRUCTURE;
            if (opcode >= RMGUI_CMD_COUNT)
                for (unsigned blend = 0; blend < 4; ++blend) {
                    if (record->pipeline == batch_replay->pipelines[blend].id) category = BATCH_GENERAL;
                    if (record->pipeline == batch_replay->pipelines[4 + blend].id) category = BATCH_BASIC;
                }
        }
        batch_sum_t *sum = &totals->sums[category];
        ++sum->records;
        sum->draws += (size_t)!record->is_pass;
        if (record->instances > 0) sum->instances += (size_t)record->instances;
        if (valid) sum->ns += record->ns;
    }
}

static void batch_log_summary(const bench_scene_t *scene, int exact, int dontcare,
    const batch_log_totals_t *totals)
{
    if (!totals->samples) return;
    static const char *const names[] = {"b", "g", "i", "pc", "pb", "oc", "ob"};
    char line[BATCH_LOG_LINE_BYTES];
    const char *parity = totals->parity_bits & BATCH_PARITY_FAIL ? "FAIL" :
        totals->parity_bits & BATCH_PARITY_UNAVAILABLE ? "UNAVAILABLE" :
        totals->parity_bits == BATCH_PARITY_PASS ? "PASS" :
        totals->parity_bits == BATCH_PARITY_REFERENCE ? "REFERENCE" :
        totals->parity_bits == BATCH_PARITY_NA ? "NOT_APPLICABLE" : "MIXED";
    int count = snprintf(line, sizeof line, "GPU_BATCH_SUMMARY scene=%s mode=%s clear_policy=%s "
        "renderer_class=%s samples=%zu valid_samples=%zu eligible_samples=%zu status=%s clear_parity=%s "
        "query_dropped=%zu raw_omitted=%zu/%zu groups=",
        scene->name, exact ? "EXACT" : "FAST", dontcare ? "DONTCARE" : "CLEAR",
        batch_renderer_class, totals->samples, totals->valid_samples, totals->eligible_samples,
        totals->status ? totals->status : "ok", parity, totals->dropped,
        totals->omitted_frames, totals->omitted_batches);
    FATAL(count >= 0 && (size_t)count < sizeof line - 256u);
    size_t used = (size_t)count, omitted_categories = 0;
    batch_sum_t other = {0};
    for (int pass = 0; pass < 2; ++pass)
        for (unsigned category = 0; category < BATCH_CATEGORY_COUNT; ++category) {
            const batch_sum_t *sum = &totals->sums[category];
            int priority = category >= RMGUI_CMD_COUNT || category == RMGUI_CMD_BACKDROP_TILE ||
                category == RMGUI_CMD_LAYER_SHADOW || category == RMGUI_CMD_FRAME_SHADOW ||
                category == RMGUI_CMD_TILE || category == RMGUI_CMD_TILE_SHADE ||
                category == RMGUI_CMD_NINE_SHADE;
            if (!sum->records || priority != (pass == 0)) continue;
            char opcode[16], ns[32], token[128];
            const char *code;
            if (category < RMGUI_CMD_COUNT) {
                count = snprintf(opcode, sizeof opcode, "o%u", category);
                FATAL(count >= 0 && (size_t)count < sizeof opcode);
                code = opcode;
            } else code = names[category - RMGUI_CMD_COUNT];
            count = totals->status ? snprintf(ns, sizeof ns, "unavailable") :
                snprintf(ns, sizeof ns, "%llu", (unsigned long long)sum->ns);
            FATAL(count >= 0 && (size_t)count < sizeof ns);
            count = snprintf(token, sizeof token, "%s:%s/%zu/%zu/%zu;",
                code, ns, sum->draws, sum->instances, sum->records);
            FATAL(count >= 0 && (size_t)count < sizeof token);
            if (used + (size_t)count < sizeof line - 256u) {
                memcpy(line + used, token, (size_t)count);
                used += (size_t)count;
            } else {
                ++omitted_categories;
                other.ns += sum->ns;
                other.draws += sum->draws;
                other.instances += sum->instances;
                other.records += sum->records;
            }
        }
    char ns[32];
    count = totals->status ? snprintf(ns, sizeof ns, "unavailable") :
        snprintf(ns, sizeof ns, "%llu", (unsigned long long)other.ns);
    FATAL(count >= 0 && (size_t)count < sizeof ns);
    count = snprintf(line + used, sizeof line - used,
        " other=%s/%zu/%zu/%zu omitted_categories=%zu\n",
        ns, other.draws, other.instances, other.records, omitted_categories);
    FATAL(count >= 0 && (size_t)count < sizeof line - used);
    FATAL(batch_log_lines < (sizeof rows / sizeof *rows) * 4u);
    ++batch_log_lines;
    batch_log_line(line);
}

static int batch_timers_frame(const bench_scene_t *scene, gpu_t *gpu, int exact, int sample,
    int eligible, int dontcare, batch_log_totals_t *totals)
{
    batch_replay = gpu->replay;
    batch_count = batch_dropped = batch_pass = 0;
    batch_pending = batch_first = SIZE_MAX;
    batch_pipeline = (sg_pipeline){0};
    batch_opcode = RMGUI_CMD_COUNT;
    batch_attachment = 0;
    size_t errors_before = sokol_errors;
    sg_trace_hooks hooks = bench_trace_hooks(1);
    sg_trace_hooks previous = sg_install_trace_hooks(&hooks);
    frame_times_t times = {0};
    counters_t counters;
    const char *refused = NULL, *stage = NULL;
    FATAL(!batch_no_clear && batch_pinned_stream && (!dontcare || eligible));
    batch_no_clear = dontcare;
    rmgui_replay_result_t r = replay_frame(scene, gpu, exact, NULL, NULL,
        &times, &counters, &refused, &stage);
    batch_no_clear = 0;
    batch_boundary();
    (void)sg_install_trace_hooks(&previous);
    /* replay_frame has finished the GPU and read the outer timer's disjoint flag. */
    for (size_t i = 0; i < batch_count; ++i) {
        uint64_t start = 0, end = 0;
        query_u64(batch_queries[i * 2], GL_QUERY_RESULT, &start);
        query_u64(batch_queries[i * 2 + 1], GL_QUERY_RESULT, &end);
        uint64_t elapsed = end - start;
        if (batch_timer_bits < 64) elapsed &= (UINT64_C(1) << batch_timer_bits) - 1;
        batch_records[i].ns = elapsed;
    }
    const char *status = r != RMGUI_REPLAY_OK ? "replay_error" :
        times.gpu < 0 ? "disjoint" : "ok";
    if (sokol_errors != errors_before) status = "sokol_error";
    if (glGetError() != GL_NO_ERROR) status = "query_error";
    int image_valid = r == RMGUI_REPLAY_OK;
    const char *parity = eligible ? "UNAVAILABLE" : "NOT_APPLICABLE";
    if (eligible && image_valid) {
        unsigned char *pixels = dontcare ? readback_pixels : batch_reference_pixels;
        image_valid = bench_readback(NULL, gpu->out_r,
            (rmgui_rect_t){0, 0, scene->width, scene->height}, pixels,
            (size_t)scene->width * 4) == RMGUI_REPLAY_OK;
        if (!image_valid) status = "readback_error";
        else if (!dontcare) parity = "REFERENCE";
        else if (memcmp(batch_reference_pixels, pixels, (size_t)scene->width * scene->height * 4)) {
            parity = "FAIL";
            status = "parity_error";
        } else parity = "PASS";
    }
    if (strcmp(status, "ok") && strcmp(status, "disjoint")) ++batch_diagnostic_failures;
    FILE *saved = json;
    json = batch_json;
    size_t omitted_frames_before = batch_json_omitted_frames;
    size_t omitted_batches_before = batch_json_omitted_batches;
    long start = batch_json_begin_record();
    if (start >= 0) {
        fputs("{\"record\":\"frame\",", json);
        batch_json_identity(scene, exact, sample, dontcare);
        fprintf(json, ",\"clear_elision_eligible\":%s,\"clear_elision_reason\":\"%s\",\"clear_parity\":\"%s\"",
            eligible ? "true" : "false", eligible ? "command0_full_viewport_replace" :
            "requires_command0_full_viewport_replace_and_clip", parity);
        fprintf(json, ",\"status\":\"%s\",\"replay_result\":\"%s\",\"records\":%zu,"
            "\"dropped_records\":%zu,\"sokol_errors\":%zu,\"output_attachment\":%u,\"frame_gpu_ms\":",
            status, result_name(r), batch_count, batch_dropped, sokol_errors - errors_before,
            (unsigned)gpu->att_r.id);
        if (!strcmp(status, "ok")) fprintf(json, "%.9f", times.gpu); else fputs("null", json);
        fputs("}\n", json);
    }
    batch_json_end_record(start, 1);
    for (size_t i = 0; i < batch_count; ++i) {
        batch_timer_record_t *record = &batch_records[i];
        batch_attribute_record(record);
        start = batch_json_begin_record();
        if (start >= 0) {
            fputs("{\"record\":\"batch\",", json);
            batch_json_identity(scene, exact, sample, dontcare);
            fprintf(json, ",\"index\":%zu,\"pass\":%zu,\"attachment\":%u,\"type\":\"%s\",\"status\":\"%s\","
                "\"draw_count\":%d,\"instance_count\":%d,\"pipeline\":",
                i, record->pass, (unsigned)record->attachment,
                record->is_pass ? record->clear ? "pass_clear" : "pass_begin" : "draw",
                status, record->is_pass ? 0 : 1, record->instances);
            if (record->is_pass) fputs("null", json);
            else json_string(batch_label(batch_pipelines, batch_pipeline_count, record->pipeline));
            if (record->is_pass) fputs(",\"opcode\":null,\"operation\":null,\"kind\":null,\"members\":[]", json);
            else batch_json_members(record);
            fputs(",\"elapsed_gpu_ns\":", json);
            if (!strcmp(status, "ok")) fprintf(json, "%llu", (unsigned long long)record->ns);
            else fputs("null", json);
            fputs("}\n", json);
        }
        batch_json_end_record(start, 0);
    }
    FATAL(fflush(json) == 0);
    json = saved;
    batch_log_accumulate(totals, gpu, status, parity, eligible,
        batch_json_omitted_frames - omitted_frames_before,
        batch_json_omitted_batches - omitted_batches_before);
    batch_replay = NULL;
    return image_valid;
}

static void native_batch_profile(const bench_scene_t *scene, gpu_t *gpu, rmgui_native_t *native)
{
    for (int sample = 0; sample < BATCH_TIMER_SAMPLES; ++sample) {
        batch_native = native;
        batch_count = batch_dropped = batch_pass = 0;
        batch_pending = batch_first = SIZE_MAX;
        batch_pipeline = (sg_pipeline){0};
        batch_opcode = RMGUI_CMD_COUNT;
        batch_attachment = 0;
        size_t errors_before = sokol_errors;
        sg_trace_hooks hooks = bench_trace_hooks(1);
        sg_trace_hooks previous = sg_install_trace_hooks(&hooks);
        frame_times_t times = {0};
        rmgui_native_stats_t counters = {0};
        rmgui_replay_result_t r = native_frame(scene, gpu, native, 0, NULL, &times, &counters);
        batch_boundary();
        (void)sg_install_trace_hooks(&previous);
        const char *status = r != RMGUI_REPLAY_OK ? "native_error" :
            times.gpu < 0 ? "disjoint" : "ok";
        if (sokol_errors != errors_before) status = "sokol_error";
        if (glGetError() != GL_NO_ERROR) status = "query_error";
        if (strcmp(status, "ok") && strcmp(status, "disjoint")) ++batch_diagnostic_failures;
        FILE *saved = json;
        json = batch_json;
        long start = batch_json_begin_record();
        if (start >= 0) {
            fputs("{\"record\":\"frame\",\"scene\":", json); json_string(scene->name);
            fprintf(json, ",\"mode\":\"NATIVE\",\"sample\":%d,\"status\":\"%s\","
                "\"records\":%zu,\"dropped_records\":%zu,\"frame_gpu_ms\":",
                sample, status, batch_count, batch_dropped);
            if (!strcmp(status, "ok")) fprintf(json, "%.9f", times.gpu); else fputs("null", json);
            fputs("}\n", json);
        }
        batch_json_end_record(start, 1);
        for (size_t i = 0; i < batch_count; ++i) {
            batch_timer_record_t *record = &batch_records[i];
            uint64_t begin = 0, end = 0;
            query_u64(batch_queries[i * 2], GL_QUERY_RESULT, &begin);
            query_u64(batch_queries[i * 2 + 1], GL_QUERY_RESULT, &end);
            uint64_t elapsed = end - begin;
            if (batch_timer_bits < 64) elapsed &= (UINT64_C(1) << batch_timer_bits) - 1;
            start = batch_json_begin_record();
            if (start >= 0) {
                fputs("{\"record\":\"batch\",\"scene\":", json); json_string(scene->name);
                fprintf(json, ",\"mode\":\"NATIVE\",\"sample\":%d,\"index\":%zu,"
                    "\"pass\":%zu,\"attachment\":%u,\"type\":\"%s\",\"status\":\"%s\","
                    "\"draw_count\":%d,\"instance_count\":%d,\"pipeline\":",
                    sample, i, record->pass, record->attachment,
                    record->is_pass ? record->clear ? "pass_clear" : "pass_begin" : "draw",
                    status, !record->is_pass, record->instances);
                const char *label = batch_label(batch_pipelines, batch_pipeline_count, record->pipeline);
                if (record->is_pass) fputs("null", json); else json_string(label);
                fputs(",\"members\":[", json);
                size_t kinds[256] = {0};
                for (size_t j = 0; j < record->count; ++j)
                    ++kinds[native->writer.instances[record->first + j].flags & RMGUI_NATIVE_KIND_MASK];
                int first = 1;
                for (unsigned k = 0; k < 256; ++k) if (kinds[k]) {
                    fprintf(json, "%s{\"family_kind\":%u,\"instance_count\":%zu}",
                        first ? "" : ",", k, kinds[k]);
                    first = 0;
                }
                fputs("],\"elapsed_gpu_ns\":", json);
                if (!strcmp(status, "ok")) fprintf(json, "%llu", (unsigned long long)elapsed);
                else fputs("null", json);
                fputs("}\n", json);
            }
            batch_json_end_record(start, 0);
        }
        FATAL(fflush(json) == 0);
        json = saved;
        batch_native = NULL;
    }
}

static void measure_batch_timers(const bench_scene_t *scene, gpu_t *gpu, int exact, int frames)
{
    if (!batch_timer_available) return;
    rmgui_replay_status_t previous_status = result.replay_status;
    int previous_status_valid = result.replay_status_valid;
    size_t previous_disjoint = timer_disjoint;
    int samples = frames < BATCH_TIMER_SAMPLES ? frames : BATCH_TIMER_SAMPLES;
    batch_clone_reserve(result.desc.resources);
    batch_log_totals_t totals[2] = {0};
    for (int sample = 0; sample < samples; ++sample) {
        const char *refused = NULL;
        rmgui_draw_stream_t *stream = record_frame(scene, &refused);
        FATAL(stream != NULL);
        int eligible = batch_full_replace(scene, stream);
        batch_pinned_stream = stream;
        if (eligible) {
            batch_cloned_stream_count = batch_cloned_resource_count = 0;
            batch_pinned_stream = batch_clone_stream(stream, 0);
        }
        int image_valid = batch_timers_frame(scene, gpu, exact, sample, eligible, 0, &totals[0]);
        if (eligible && image_valid) {
            batch_cloned_stream_count = batch_cloned_resource_count = 0;
            batch_pinned_stream = batch_clone_stream(stream, 0);
            image_valid = batch_timers_frame(scene, gpu, exact, sample, 1, 1, &totals[1]);
        }
        batch_pinned_stream = NULL;
        rmgui_target_discard(stream);
        if (!image_valid) break;
    }
    result.replay_status = previous_status;
    result.replay_status_valid = previous_status_valid;
    timer_disjoint = previous_disjoint;
    batch_log_summary(scene, exact, 0, &totals[0]);
    batch_log_summary(scene, exact, 1, &totals[1]);
}

static void json_check(const char *key, const check_t *c)
{
    fprintf(json, "\"%s\":", key);
    if (!c->run) { fputs("null", json); return; }
    fprintf(json, "{\"status\":\"%s\",\"max_rgba\":[%u,%u,%u,%u],\"mean_abs\":%.6f,"
        "\"differing_pixels\":%zu,\"compared_pixels\":%zu,\"limit_max\":%u,\"limit_mean\":%.3f,"
        "\"overlap_bound\":%s,\"overlap_limit_max\":%u,\"pixels_over_class_max\":%zu,"
        "\"pixels_over_limit\":%zu,\"worst\":{\"x\":%d,\"y\":%d,\"diff\":%u,\"limit\":%u}}",
        c->measured_only ? "MEASURED_ONLY" : c->pass ? "PASS" : "FAIL", c->max[0], c->max[1],
        c->max[2], c->max[3], c->mean, c->differing, c->compared, c->bound.maximum, c->mean_limit,
        c->overlap ? "true" : "false", c->overlap_max, c->over_uniform, c->over_limit,
        c->worst_x, c->worst_y, c->worst_diff, c->worst_limit);
}

static void json_counters(const char *key, const counters_t *c)
{
    fprintf(json, "\"%s\":{\"draws\":%zu,\"state_changes\":%zu,\"submissions\":%zu,\"instances\":%zu,"
        "\"upload_bytes\":%zu,\"glyph_upload_bytes\":%zu,\"resources\":%zu,\"image_upload_bytes\":%zu,"
        "\"resident_hits\":%zu,\"resident_misses\":%zu,\"traced_draws\":%zu,"
        "\"traced_pipeline_applies\":%zu,\"offscreen_passes\":%zu,\"upload_copies\":%zu,"
        "\"root_passes\":%zu,\"root_copies\":%zu,\"readbacks\":%zu}", key, c->draws, c->state_changes,
        c->submissions, c->instances, c->upload_bytes, c->glyph_upload_bytes, c->resources,
        c->image_upload_bytes, c->resident_hits, c->resident_misses,
        c->traced_draws, c->traced_pipelines, c->offscreen_passes, c->upload_copies,
        c->root_passes, c->root_copies, c->readbacks);
}

static const char *capacity_name(rmgui_replay_capacity_t capacity)
{
    static const char *const names[] = {"NONE", "INSTANCES", "RESOURCES", "UPLOAD",
        "IMAGES", "ATLAS", "STAGING"};
    return (unsigned)capacity < sizeof names / sizeof *names ? names[capacity] : "UNKNOWN";
}

static void json_replay_status(void)
{
    fputs(",\"capacity_kind\":", json);
    const char *kind = result.capacity_kind;
    if (!kind && !strcmp(result.status, "CAPACITY") && result.replay_status_valid)
        kind = capacity_name(result.replay_status.capacity);
    json_maybe_string(kind);
    fputs(",\"replay_status\":", json);
    if (!result.replay_status_valid) { fputs("null", json); return; }
    const rmgui_replay_status_t *st = &result.replay_status;
    fprintf(json, "{\"result\":\"%s\",\"capacity_kind\":\"%s\",\"operation\":",
        result_name(st->result), capacity_name(st->capacity));
    json_maybe_string(st->opcode < RMGUI_CMD_COUNT ? rmgui__replay_op_names[st->opcode] : NULL);
    fputs(",\"command_index\":", json);
    if (st->command_index == SIZE_MAX) fputs("null", json);
    else fprintf(json, "%zu", st->command_index);
    fprintf(json, ",\"instances\":%zu,\"resources\":%zu,\"images\":%zu,\"upload_bytes\":%zu}",
        st->instances, st->resources, st->images, st->upload_bytes);
}

/* Per-frame residual, not a subtraction of independently sorted medians:
 * includes pass/commit overhead and waiting for GPU completion via glFinish. */
static void json_phases(const replay_run_t *r)
{
    fputs("\"phase_ms\":", json);
    if (!r->total.n) { fputs("null", json); return; }
    fprintf(json, "{\"mode\":\"%s\",", r->exact ? "EXACT" : "FAST");
    json_stats("record", &r->record); fputc(',', json);
    json_stats("prepare", &r->prepare); fputc(',', json);
    json_stats("consume", &r->consume); fputc(',', json);
    json_stats("gpu_wait_and_sync", &r->wait_sync);
    fputc('}', json);
}

static void json_native(void)
{
    const native_run_t *r = &result.native;
    fprintf(json, ",\"native\":{\"mode\":\"NATIVE\",\"status\":\"%s\",\"prepare_verdict\":",
        r->status ? r->status : "REFUSED");
    if (!r->verdict_valid) fputs("null", json);
    else {
        fprintf(json, "{\"result\":\"%s\",\"opcode\":", result_name(r->verdict.result));
        if (r->verdict.opcode < RMGUI_NATIVE_OPCODE_CAPACITY) fprintf(json, "%u", r->verdict.opcode);
        else fputs("null", json);
        fputs(",\"command_index\":", json);
        if (r->verdict.command_index == SIZE_MAX) fputs("null", json);
        else fprintf(json, "%zu", r->verdict.command_index);
        fprintf(json, ",\"capacity_kind\":\"%s\"}", capacity_name(r->verdict.capacity));
    }
    fputs(",\"stage\":", json); json_maybe_string(r->stage);
    fputs(",\"pool_error\":", json);
    if (!r->pool_error) fputs("null", json);
    else {
        fputs("{\"reason\":", json); json_maybe_string(r->pool_error);
        fprintf(json, ",\"width\":%d,\"height\":%d}", r->pool_width, r->pool_height);
    }
    fputc(',', json); json_stats("cold_end_to_end", &r->cold);
    fputc(',', json); json_stats("record", &r->record);
    fputc(',', json); json_stats("prepare", &r->prepare);
    fputc(',', json); json_stats("consume", &r->consume);
    fputc(',', json); json_stats("end_to_end", &r->total);
    fputc(',', json); json_stats("gpu", &r->gpu);
    fputs(",\"phase_ms\":{", json);
    json_stats("record", &r->record); fputc(',', json);
    json_stats("prepare", &r->prepare); fputc(',', json);
    json_stats("consume", &r->consume); fputc(',', json);
    json_stats("gpu_wait_and_sync", &r->wait_sync);
    fputs("},\"counters_first_frame\":", json);
    if (r->cold.n) native_bench_counters_print(json, &r->first); else fputs("null", json);
    fputs(",\"counters_steady\":", json);
    if (r->total.n) native_bench_counters_print(json, &r->steady); else fputs("null", json);
    fprintf(json, ",\"cpu_fallbacks_observed\":%zu,\"steady_max\":{\"ui_draws\":%zu,"
        "\"glyph_upload_bytes\":%zu,\"image_upload_bytes\":%zu,\"readbacks\":%zu}",
        r->cpu_fallbacks_observed, r->max_ui_draws, r->max_glyph_upload_bytes,
        r->max_image_upload_bytes, r->max_readbacks);
    fprintf(json, ",\"mesh\":{\"insertions\":%zu,\"mesh_draws\":%zu,\"conversions\":%zu,"
        "\"uploads\":%zu,\"retained_hits\":%zu,\"cpu_rasterizations\":%zu,\"gpu_ms\":null,"
        "\"gpu_timing\":\"included_in_frame_total\",\"check\":",
        r->mesh_insertions, r->mesh_steady.draws, r->mesh_steady.conversion_draws,
        r->mesh_steady.geometry_uploads, r->mesh_steady.retained_hits, r->mesh_cpu_rasterizations);
    json_maybe_string(r->mesh_checked ? r->mesh_pass ? "PASS" : "FAIL" : NULL);
    fputc(',', json); json_stats("cpu_prepare_ms", &r->mesh_prepare);
    fputc(',', json); json_stats("draw_submit_ms", &r->mesh_submit);
    fprintf(json, ",\"first_frame\":{\"mesh_draws\":%zu,\"conversions\":%zu,\"uploads\":%zu}}",
        r->mesh_first.draws, r->mesh_first.conversion_draws, r->mesh_first.geometry_uploads);
    fputs(",\"check\":", json);
    if (!r->checked) fputs("null", json);
    else {
        fprintf(json, "{\"status\":\"%s\",\"policy\":\"%s\",\"class\":",
            r->check.pass ? "PASS" : "FAIL",
            r->comparison_class == NATIVE_CLASS_COUNT ? "aggregate_only" : "census_class");
        json_maybe_string(r->comparison_class == NATIVE_CLASS_COUNT ? NULL :
            native_tolerances[r->comparison_class].name);
        fprintf(json, ",\"translucent_overdraw_depth\":%zu,\"aggregate_mae_ceiling\":%.9f,"
            "\"aggregate_filtered_mae_ceiling\":%.9f",
            r->aggregate.translucent_overdraw_depth, r->aggregate.mae_ceiling,
            r->aggregate.filtered_mae_ceiling);
        fprintf(json, ",\"mae\":%.9f,\"filtered_mae\":%.9f,\"max_error\":%.9f,"
            "\"filtered_alpha_mae\":%.9f,\"failed_metric\":",
            r->check.mae, r->check.filtered_mae, r->check.max_error, r->check.filtered_alpha_mae);
        json_maybe_string(r->check.failed_metric);
        fprintf(json, ",\"failed_value\":%.9f,\"failed_threshold\":%.9f}",
            r->check.failed_value, r->check.failed_threshold);
    }
    fputs(",\"overdraw_control\":", json);
    const native_overdraw_control_t *control = &r->overdraw_control;
    if (!control->attempted) fputs("null", json);
    else {
        fprintf(json, "{\"status\":\"%s\",\"corruption\":\"omitted-over-attenuation\","
            "\"changed_commands\":%zu,\"render_result\":\"%s\",\"candidate_status\":",
            control->pass ? "PASS" : "FAIL", control->changed_commands, result_name(control->render_result));
        json_maybe_string(control->checked ? control->check.pass ? "PASS" : "FAIL" : NULL);
        fputs(",\"failed_metric\":", json);
        json_maybe_string(control->checked ? control->check.failed_metric : NULL);
        fputs(",\"failed_value\":", json);
        if (control->checked) fprintf(json, "%.9f", control->check.failed_value); else fputs("null", json);
        fputs(",\"failed_threshold\":", json);
        if (control->checked) fprintf(json, "%.9f", control->check.failed_threshold); else fputs("null", json);
        fputc('}', json);
    }
    fputs(",\"class_gpu_profile\":{\"available\":false,"
        "\"reason\":\"family-kind GPU batches are in gpu-batches.jsonl; metric classes are not opcode classes\"}}", json);
}

static void json_scene(const bench_scene_t *s)
{
    const stream_info_t *in = &result.info;
    const rmgui_replay_desc_t *d = &result.desc;
    size_t frame = (size_t)s->width * (size_t)s->height * 4;
    fprintf(json, "%s\n{\"name\":", scene_written++ ? "," : "");
    json_string(s->name);
    fprintf(json, ",\"kind\":\"%s\",\"width\":%d,\"height\":%d,\"dpr\":%d,\"status\":\"%s\",\"refused_op\":",
        KIND_NAMES[s->kind], s->width, s->height, s->scale, result.status);
    json_maybe_string(result.refused_op);
    fputs(",\"refused_stage\":", json); json_maybe_string(result.refused_stage);
    fputs(",\"error\":", json); json_maybe_string(result.error);
    json_replay_status();
    fputc(',', json); json_phases(&result.run[0]);
    fprintf(json, ",\"stream\":{\"commands\":%zu,\"resources\":%zu,\"image_resources\":%zu,\"glyph_resources\":%zu,"
        "\"payload_bytes\":%zu,\"glyph_placements\":%zu,\"ops\":{", in->commands, in->resources,
        in->images, in->glyphs, in->payload, in->placements);
    int first = 1;
    for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op)
        if (in->ops[op]) { fprintf(json, "%s\"%s\":%zu", first ? "" : ",", rmgui__replay_op_names[op], in->ops[op]); first = 0; }
    fprintf(json, "}},\"replay_desc\":{\"instances\":%zu,\"resources\":%zu,\"image_resources\":%zu,\"upload_bytes\":%zu,"
        "\"atlas_width\":%d,\"atlas_height\":%d,\"glyphs\":%zu,\"resource_width\":%d,\"resource_height\":%d}",
        d->instances, d->resources, d->image_resources, d->upload_bytes, d->atlas_width, d->atlas_height, d->glyphs,
        d->resource_width, d->resource_height);
    gpu_estimate_t e = gpu_estimate(d);
    fprintf(json, ",\"memory_estimate_bytes\":{\"gpu\":{\"replay_rgba_slots\":%zu,\"replay_glyph_atlas_r8\":%zu,"
        "\"replay_instance_buffer\":%zu,\"replay_polygon_image\":%zu,\"replay_upload_staging\":%zu,"
        "\"replay_total\":%zu,\"output_attachments\":%zu,"
        "\"compositor_surface_and_staging\":%zu},\"cpu\":{\"replay_upload_and_rollback\":%zu,"
        "\"replay_atlas_shadow\":%zu,\"replay_draws_and_vertices\":%zu,\"stream_used\":%zu,\"framebuffer\":%zu}}",
        e.slots, e.atlas, e.instances, e.polygon, e.staging, e.total, 2 * frame, 2 * frame, 2 * d->upload_bytes,
        (size_t)d->atlas_width * (size_t)d->atlas_height,
        d->instances * (sizeof(replay_vertex_t) + sizeof(replay_draw_t)),
        in->commands * sizeof(rmgui_draw_command_t) + in->payload + in->resources * sizeof(rmgui_draw_resource_t),
        frame);
    fputs(",\"cpu_raster\":{", json);
    json_stats("total", &result.a_total); fputc(',', json);
    json_stats("raster", &result.a_raster); fputc(',', json);
    json_stats("upload_submit", &result.a_upload); fputc(',', json);
    json_stats("draw_submit", &result.a_draw); fputc(',', json);
    json_stats("gpu", &result.a_gpu);
    fprintf(json, ",\"upload_bytes_per_frame\":%zu,", frame);
    json_check("upload_check", &result.a_check);
    fputs("},\"replay\":[", json);
    for (int i = 0; i < result.runs; ++i) {
        replay_run_t *r = &result.run[i];
        fprintf(json, "%s{\"mode\":\"%s\",", i ? "," : "", r->exact ? "EXACT" : "FAST");
        json_stats("record", &r->record); fputc(',', json);
        json_stats("prepare", &r->prepare); fputc(',', json);
        json_stats("consume", &r->consume); fputc(',', json);
        json_stats("end_to_end", &r->total); fputc(',', json);
        json_stats("gpu", &r->gpu); fputc(',', json);
        json_phases(r); fputc(',', json);
        json_counters("counters_first_frame", &r->first); fputc(',', json);
        json_counters("counters_steady", &r->steady); fputc(',', json);
        json_check("check", &r->check);
        fputc('}', json);
    }
    fputs("],\"damage\":[", json);
    for (int i = 0; i < result.damages; ++i) {
        damage_run_t *dm = &result.damage[i];
        fprintf(json, "%s{\"case\":\"%s\",\"applicable\":%s,\"reason\":", i ? "," : "", dm->name,
            dm->applicable ? "true" : "false");
        json_maybe_string(dm->reason);
        if (dm->applicable) {
            summary_t a = summarize(&dm->area);
            fprintf(json, ",\"damage_px_median\":%.0f,\"damage_px_max\":%.0f,\"damage_fraction_median\":%.6f,"
                "\"empty_frames\":%zu,\"cpu\":{", a.median, a.max,
                a.median / ((double)s->width * s->height), dm->empty_frames);
            json_stats("total", &dm->cpu_total); fputc(',', json);
            json_stats("step_state_layout_paint", &dm->cpu_step); fputc(',', json);
            json_stats("gpu", &dm->cpu_gpu); fputc(',', json);
            json_check("upload_check", &dm->cpu_check);
            fputs("},\"replay\":{", json);
            json_stats("record", &dm->gpu_record); fputc(',', json);
            json_stats("prepare", &dm->gpu_prepare); fputc(',', json);
            json_stats("consume", &dm->gpu_consume); fputc(',', json);
            json_stats("end_to_end", &dm->gpu_total); fputc(',', json);
            json_stats("gpu", &dm->gpu_gpu); fputc(',', json);
            json_check("check", &dm->gpu_check);
            fputc('}', json);
        }
        fputc('}', json);
    }
    fputc(']', json);
    json_native();
    fputc('}', json);
    fflush(json);
}

/* ------------------------------------------------------------ driver */
static int check_failed(const check_t *c)
{
    return c->run && !c->measured_only && !c->pass;
}

/* Optional fourth argument: run only scenes whose name contains it (local
 * diagnosis; gpu_bench.sh never filters). */
static const char *scene_filter;

static void run_scene(const bench_scene_t *s, int frames, int warmup)
{
    static gpu_t gpu;
    if (scene_filter && !strstr(s->name, scene_filter)) return;
    memset(&result, 0, sizeof result);
    result.status = "PASS";
    printf("SCENE %s %dx%d\n", s->name, s->width, s->height);
    fflush(stdout);
    const rmgui_fb_t *fb = cpu_paint(s);
    memcpy(reference_pixels, fb->pixels, (size_t)s->width * s->height * 4);
    int sized = size_capacity(s) == 0;
    if (native_profile_only) {
        if (sized) measure_native(s, frames, warmup); else ++batch_diagnostic_failures;
        return;
    }
    if (sized) measure_native(s, frames, warmup);
    else {
        result.native.status = "REFUSED";
        result.native.stage = "record";
    }
    if (sized && open_verified(s, &gpu) == 0) {
        int measured_only;
        tolerance_t bound = scene_bound(&result.info, 0, &measured_only);
        result.run[0].exact = 0;
        compare_frame(&result.run[0].check, reference_pixels, readback_pixels, s->width, s->height,
            bound, measured_only, 0, overlap_limit);
        if (mesh_scene(s) && !gpu.mesh_check) result.run[0].check.pass = 0;
        result.runs = 1;
        if (result.exact_capable) {
            result.run[1].exact = 1;
            result.runs = 2;
        }
        measure_cpu(s, &gpu, frames, warmup);
        for (int i = 0; i < result.runs && !strcmp(result.status, "PASS"); ++i) {
            if (result.run[i].exact && verify_replay(s, &gpu, &result.run[i], reference_pixels)) break;
            if (measure_replay(s, &gpu, &result.run[i], frames, warmup)) break;
        }
        if (!strcmp(result.status, "PASS"))
            for (int i = 0; i < result.runs; ++i)
                measure_batch_timers(s, &gpu, result.run[i].exact, frames);
        if (s->kind == KIND_SHOWCASE && !strcmp(result.status, "PASS"))
            for (int which = 0; which < 3; ++which)
                measure_damage(s, &gpu, &result.damage[result.damages++], which, frames, warmup);
        gpu_close(&gpu);
        if (mesh_scene(s)) rmgui_showcase_mesh_presenter(0);
        int bad = check_failed(&result.a_check);
        for (int i = 0; i < result.runs; ++i) bad |= check_failed(&result.run[i].check);
        for (int i = 0; i < result.damages; ++i)
            bad |= check_failed(&result.damage[i].cpu_check) || check_failed(&result.damage[i].gpu_check);
        if (bad && !strcmp(result.status, "PASS")) result.status = "FAIL";
    }
    if (!strcmp(result.native.status, "PASS")) ++native_passed;
    else if (!strcmp(result.native.status, "REFUSED")) ++native_refused;
    else if (!strcmp(result.native.status, "CAPACITY")) ++native_capacity;
    else if (!strcmp(result.native.status, "FAIL")) ++native_failed;
    else ++native_errors;
    if (!strcmp(result.status, "FAIL")) ++failures;
    else if (!strcmp(result.status, "REFUSED")) ++refused_scenes;
    else if (!strcmp(result.status, "CAPACITY")) ++capacity_skips;
    else if (strcmp(result.status, "PASS")) ++errors;
    if (!strcmp(result.status, "REFUSED"))
        printf("REFUSED scene=%s stage=%s op=%s\n", s->name, result.refused_stage ? result.refused_stage : "-",
            result.refused_op ? result.refused_op : "-");
    for (int i = 0; i < result.runs; ++i) {
        const check_t *c = &result.run[i].check;
        if (c->run) printf("CHECK scene=%s mode=%s status=%s max_rgba=%u,%u,%u,%u mean=%.6f limit=%u/%.3f "
            "overlap_limit_max=%u over_class_max=%zu over_limit=%zu worst=%d,%d:%u/%u\n",
            s->name, result.run[i].exact ? "EXACT" : "FAST",
            c->measured_only ? "MEASURED_ONLY" : c->pass ? "PASS" : "FAIL",
            c->max[0], c->max[1], c->max[2], c->max[3], c->mean, c->bound.maximum, c->mean_limit,
            c->overlap_max, c->over_uniform, c->over_limit, c->worst_x, c->worst_y, c->worst_diff,
            c->worst_limit);
    }
    for (int i = 0; i < result.damages; ++i) {
        damage_run_t *dm = &result.damage[i];
        if (!dm->applicable) { printf("DAMAGE scene=%s case=%s applicable=no reason=%s\n", s->name, dm->name, dm->reason); continue; }
        summary_t a = summarize(&dm->area), c = summarize(&dm->cpu_total), r = summarize(&dm->gpu_total);
        printf("DAMAGE scene=%s case=%s px=%.0f cpu_ms=%.3f replay_ms=%.3f cpu_check=%s gpu_check=%s\n",
            s->name, dm->name, a.median, c.median, r.median, dm->cpu_check.pass ? "PASS" : "FAIL",
            dm->gpu_check.measured_only ? "MEASURED_ONLY" : dm->gpu_check.pass ? "PASS" : "FAIL");
    }
    json_scene(s);
    FATAL(row_count < sizeof rows / sizeof *rows);
    row_t *row = &rows[row_count++];
    snprintf(row->name, sizeof row->name, "%s", s->name);
    row->status = result.status;
    row->a = summarize(&result.a_total).median;
    row->b = summarize(&result.run[0].record).median;
    row->prepare = summarize(&result.run[0].prepare).median;
    row->consume = summarize(&result.run[0].consume).median;
    row->d = summarize(&result.run[0].total).median;
    row->gpu_a = summarize(&result.a_gpu).median;
    row->gpu_d = summarize(&result.run[0].gpu).median;
    const native_run_t *native = &result.native;
    if (native->total.n && result.a_total.n) {
        summary_t a = summarize(&result.a_total), d = summarize(&native->total);
        printf("NATIVE_RESULT scene=%s A=%.4f B=%.4f prepare=%.4f consume=%.4f D=%.4f "
            "gpu_A=%.4f gpu_D=%.4f A_over_D=%.4f p95_ratio=%.4f ui_draws=%zu\n",
            s->name, a.median, summarize(&native->record).median, summarize(&native->prepare).median,
            summarize(&native->consume).median, d.median, summarize(&result.a_gpu).median,
            summarize(&native->gpu).median, d.median > 0 ? a.median / d.median : 0,
            a.p95 > 0 ? d.p95 / a.p95 : 0, native->max_ui_draws);
    }
    printf("RESULT %s status=%s cpu_raster_upload_ms=%.3f record_ms=%.3f prepare_ms=%.3f consume_ms=%.3f "
        "replay_e2e_ms=%.3f\n", row->name, row->status, row->a, row->b, row->prepare, row->consume, row->d);
    fflush(stdout);
}

static void write_gpu_json(const char *dir)
{
    char path[4096];
    FATAL(snprintf(path, sizeof path, "%s/gpu.json", dir) < (int)sizeof path);
    FILE *f = fopen(path, "w");
    FATAL(f != NULL);
    FILE *saved = json;
    json = f;
    fputs("{\"renderer\":", json); json_string(gl_renderer);
    fputs(",\"vendor\":", json); json_string(gl_vendor);
    fputs(",\"version\":", json); json_string(gl_version);
    fputs(",\"shading_language_version\":", json); json_string(gl_sl);
    fputs(",\"egl_vendor\":", json); json_string(egl_vendor);
    fputs(",\"egl_version\":", json); json_string(egl_version);
    fprintf(json, ",\"api\":\"OpenGL ES 3 via EGL_PLATFORM_SURFACELESS_MESA (sokol SOKOL_GLES3)\","
        "\"timer_query\":\"%s\"}\n", timer_available ? "GL_EXT_disjoint_timer_query" : "unavailable");
    FATAL(fclose(f) == 0);
    json = saved;
}

static void run_scenes(int frames, int warmup)
{
    for (size_t i = 0; i < sizeof scenes / sizeof *scenes; ++i) {
        bench_scene_t s = {KIND_PAINTER, (int)i, 1, 256, 192, ""};
        snprintf(s.name, sizeof s.name, "painter/%s", scenes[i].name);
        run_scene(&s, frames, warmup);
        FATAL(rmgui_font_dropped_glyphs(&font) == 0);
    }
    run_scene(&(bench_scene_t){KIND_MIXED, 0, 1, MX_W, MX_H, "mixed/all-families"}, frames, warmup);
    for (int scale = 1; scale <= 2; ++scale) {
        bench_scene_t s = {KIND_SYNTHETIC, 0, scale, 1180 * scale, 760 * scale, ""};
        snprintf(s.name, sizeof s.name, "synthetic/dense-text-translucent-windows@%dx", scale);
        run_scene(&s, frames, warmup);
    }
    FATAL(rmgui_showcase_init(1180, 760, 100) == 0);
    FATAL(rmgui_showcase_select_scheme("default") == 0 && rmgui_showcase_select_skin("none") == 0);
    for (int scale = 1; scale <= 2; ++scale) {
        if (scale == 2) FATAL(rmgui_showcase_resize(2360, 1520, 200) == 0);
        for (int page = 0; page < rmgui_showcase_page_count(); ++page) {
            FATAL(rmgui_showcase_select_page(page) == 0 && rmgui_showcase_frame() == 0);
            const rmgui_fb_t *fb = rmgui_showcase_framebuffer();
            bench_scene_t s = {KIND_SHOWCASE, page, scale, fb->width, fb->height, ""};
            FATAL(fb->width <= MAX_W && fb->height <= MAX_H);
            snprintf(s.name, sizeof s.name, "showcase/%s@%dx", rmgui_showcase_page_label(page), scale);
            run_scene(&s, frames, warmup);
            if (mesh_scene(&s)) {
                rmgui_showcase_mesh_presenter(1);
                FATAL(rmgui_showcase_repaint() == 0);
                rmgui_showcase_mesh_item_t globe;
                int found = 0;
                for (int i = 0; i < rmgui_showcase_mesh_item_count(); ++i) {
                    FATAL(rmgui_showcase_mesh_item(i, &globe) == 0);
                    if (globe.icon == 0) {
                        rmgui_showcase_pointer_move(globe.rect.x + globe.rect.w / 2,
                            globe.rect.y + globe.rect.h / 2);
                        found = 1; break;
                    }
                }
                FATAL(found);
                rmgui_showcase_mesh_presenter(0);
                snprintf(s.name, sizeof s.name, "showcase/TASKBAR-hover@%dx", scale);
                run_scene(&s, frames, warmup);
                rmgui_showcase_pointer_leave();
            }
        }
    }
    rmgui_showcase_shutdown();
}

int main(int argc, char **argv)
{
    if (argc != 4 && argc != 5) {
        fprintf(stderr, "usage: test-gpu-bench OUTDIR FRAMES WARMUP [SCENE-SUBSTRING]\n");
        return 2;
    }
    FATAL(native_bench_self_check());
    if (argc == 5) scene_filter = argv[4];
    const char *changed=getenv("RMGUI_BENCH_CHANGED_FRAMES");
    changed_frames=changed && !strcmp(changed,"1");
    const char *batch_timers = getenv("RMGUI_BENCH_GPU_BATCH_TIMERS");
    batch_timer_enabled = batch_timers && !strcmp(batch_timers, "1");
    int frames = atoi(argv[2]), warmup = atoi(argv[3]);
    FATAL(frames >= 1 && frames <= MAX_SAMPLES && warmup >= 0 && warmup <= 100);
    big.commands = malloc(BIG_COMMANDS * sizeof *big.commands);
    big.payload = malloc(BIG_PAYLOAD);
    big.resources = calloc(BIG_RESOURCES, sizeof *big.resources);
    frame_pixels = malloc(MAX_BYTES); reference_pixels = malloc(MAX_BYTES);
    readback_pixels = malloc(MAX_BYTES); readback_scratch = malloc(MAX_BYTES);
    overlap_limit = malloc((size_t)MAX_W * MAX_H);
    overlap_mean = malloc((size_t)MAX_W * MAX_H * sizeof *overlap_mean);
    FATAL(big.commands && big.payload && big.resources && frame_pixels && reference_pixels &&
        readback_pixels && readback_scratch && overlap_limit && overlap_mean);
    memcpy(lorem_twice, LOREM, sizeof LOREM - 1);
    memcpy(lorem_twice + sizeof LOREM - 1, LOREM, sizeof LOREM);
    context_open();
    write_gpu_json(argv[1]);
    batch_timers_open(argv[1]);
    char path[4096];
    FATAL(snprintf(path, sizeof path, "%s/bench.json", argv[1]) < (int)sizeof path);
    json = fopen(path, "w");
    FATAL(json != NULL);
    fprintf(json, "{\"schema\":\"rmgui-gpu-bench/1\",\"units\":{\"time\":\"ms\",\"memory\":\"bytes\",\"area\":\"device px\"},"
        "\"frames\":%d,\"warmup\":%d,\"clock\":\"CLOCK_MONOTONIC\",\"sync\":\"glFinish after sg_commit, every frame\","
        "\"gpu_timer\":\"%s\",\"renderer\":", frames, warmup,
        timer_available ? "GL_TIME_ELAPSED_EXT bracketing all GL work of the frame" : "unavailable");
    json_string(gl_renderer);
    if (changed_frames) fputs(",\"changed_frames\":true",json);
    fputs(",\"scenes\":[", json);

    size_t font_bytes;
    unsigned char *font_data = load_font(RMGUI_BENCH_FONT, &font_bytes);
    FATAL(rmgui_font_init(&font, font_data, font_bytes) == 0);
    fixtures();
    mx_fixtures();
    run_scenes(frames, warmup);
    if (batch_timer_available) {
        native_profile_only = 1;
        run_scenes(frames, warmup);
        native_profile_only = 0;
    }
    rmgui_font_fini(&font);
    free(font_data);

    size_t total = row_count;
    fprintf(json, "\n],\"summary\":{\"scenes\":%zu,\"passed\":%zu,\"failed\":%zu,\"refused\":%zu,"
        "\"capacity\":%zu,\"errors\":%zu,\"timer_disjoint_samples\":%zu,\"sokol_errors\":%zu,"
        "\"native\":{\"passed\":%zu,\"refused\":%zu,\"capacity\":%zu,\"failed\":%zu,\"errors\":%zu}}}\n",
        total, total - failures - refused_scenes - capacity_skips - errors, failures, refused_scenes,
        capacity_skips, errors, timer_disjoint, sokol_errors,
        native_passed, native_refused, native_capacity, native_failed, native_errors);
    FATAL(fclose(json) == 0);
    batch_timers_close();
    context_close();

    printf("\n%-44s %-8s %10s %9s %9s %9s %9s %9s %9s %7s\n", "FAST replay scene (median ms)", "status",
        "A:cpu+upl", "B:record", "C:prep", "C:cons", "D:e2e", "gpu(A)", "gpu(D)", "A/D");
    for (size_t i = 0; i < row_count; ++i) {
        const row_t *r = &rows[i];
        printf("%-44s %-8s %10.3f %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f %7.2f\n", r->name, r->status,
            r->a, r->b, r->prepare, r->consume, r->d, r->gpu_a, r->gpu_d, r->d > 0 ? r->a / r->d : 0);
    }
    printf("SUMMARY scenes=%zu failed=%zu refused=%zu capacity=%zu errors=%zu sokol_errors=%zu "
        "timer=%s timer_disjoint=%zu\n", total, failures, refused_scenes, capacity_skips, errors, sokol_errors,
        timer_available ? "GL_TIME_ELAPSED_EXT" : "unavailable", timer_disjoint);
    free(overlap_mean); free(overlap_limit);
    free(readback_scratch); free(readback_pixels); free(reference_pixels); free(frame_pixels);
    free(big.resources); free(big.payload); free(big.commands);
    return failures || errors || sokol_errors || batch_diagnostic_failures ||
        native_failed || native_errors ? 1 : 0;
}
