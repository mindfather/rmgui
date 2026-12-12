/* GPU benchmark: CPU raster + texture upload versus native record/prepare/consume.
 * Usage: test-gpu-bench OUTDIR FRAMES WARMUP [SCENE-SUBSTRING]. Runs from the
 * repository root (painter font path). Writes OUTDIR/gpu.json and bench.json.
 * RMGUI_BENCH_GPU_BATCH_TIMERS=1 adds gpu-batches.jsonl from separate native
 * diagnostic frames. Ordinary timing series exclude diagnostics.
 * Prints GL_RENDERER and a human table. Exit 0 iff
 * no scene or diagnostic errored or failed; REFUSED/CAPACITY scenes are nonfatal. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#ifndef SOKOL_GLES3
#define SOKOL_GLES3
#endif
#define SOKOL_IMPL
#define SOKOL_TRACE_HOOKS
#include "native_internal.h"
#include "native_frame.h"
#include "gpu_sokol.h"
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_topics.h"
#include "target_effects.h"
#include "target_layer.h"
#include "target_composite.h"
#include "target_native_effects.h"
#include "target_font.h"
#include "target_glyph_internal.h"
#include "image_fill_internal.h"
#include "mask.h"
#include "gpu/rmgui_showcase_gpu_pools.h"
#include "native_bench_trace.h"
#include "gpu/rmgui_showcase_native_mesh.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/perf_event.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "gpu_bench_cpu_work.h"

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

#define FATAL(x) do { if (!(x)) { fprintf(stderr, "FATAL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(2); } } while (0)
#define MAX_SAMPLES 512
#define MAX_W 2360
#define MAX_H 1520
#define MAX_BYTES ((size_t)MAX_W * MAX_H * 4)
#define BIG_COMMANDS 262144u
#define BIG_PAYLOAD (64u * 1024u * 1024u)
#define BIG_RESOURCES 8192u
#define INSTANCE_BUDGET 131072u
#define GL_TIME_ELAPSED_EXT_ 0x88BF
#define RMGUI_BENCH_FONT "assets/fonts/NotoSans-Regular.ttf"
#define GL_GPU_DISJOINT_EXT_ 0x8FBB

static const rmgui_color_t BACKGROUND = {23, 53, 97, 255};
/* Explicit pool slots and their root pair, beyond default image slots. */
static size_t pool_slots(const rmgui_native_storage_desc_t *d)
{
    if (!d->image_pools) return 0;
    size_t n = 2;
    const rmgui_native_pool_t *tiers[] = {d->image_pools, d->mask_pools, d->surface_pools};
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

typedef enum {
    THREAD_PROBE_RECORD,
    THREAD_PROBE_PREPARE,
    THREAD_PROBE_CONSUME,
    THREAD_PROBE_PHASE_COUNT
} thread_probe_phase_t;

static const char *const thread_probe_phase_names[THREAD_PROBE_PHASE_COUNT] = {
    "record", "prepare", "consume"
};

typedef struct {
    struct timespec wall, cpu;
    struct rusage usage;
    uint64_t perf[5];
    unsigned long long oncpu_ns, run_delay_ns, slices;
    int cpu_id, wall_error, cpu_error, usage_error, cpu_id_error, sched_error, perf_error;
} thread_probe_edge_t;

typedef struct {
    thread_probe_edge_t before, after;
    int complete;
} thread_probe_sample_t;

static struct {
    int enabled, frames, count, active, sched_fd, perf_fd, instructions_fd;
    int sched_error, perf_error;
    size_t total;
    FILE *file;
    thread_probe_sample_t *samples;
} thread_probe = {.sched_fd = -1, .perf_fd = -1, .instructions_fd = -1};

static void thread_probe_scene_end(const char *scene);

static int thread_probe_cleanup(void)
{
    int error = 0;
    if (thread_probe.file && fclose(thread_probe.file) != 0) error = errno ? errno : EIO;
    thread_probe.file = NULL;
    int *fds[] = {&thread_probe.instructions_fd, &thread_probe.perf_fd, &thread_probe.sched_fd};
    for (size_t i = 0; i < sizeof fds / sizeof *fds; ++i) {
        if (*fds[i] >= 0 && close(*fds[i]) != 0) error = errno;
        *fds[i] = -1;
    }
    free(thread_probe.samples);
    thread_probe.samples = NULL;
    return error;
}

static void thread_probe_at_exit(void)
{
    if (thread_probe_cleanup()) {
        fputs("THREAD_PROBE cleanup failed\n", stderr);
        _Exit(2);
    }
}

static void thread_probe_open(const char *dir, int frames)
{
    thread_probe.frames = frames;
    FATAL(atexit(thread_probe_at_exit) == 0);
    thread_probe.samples = calloc((size_t)frames * THREAD_PROBE_PHASE_COUNT,
        sizeof *thread_probe.samples);
    FATAL(thread_probe.samples != NULL);
    char path[4096];
    int n = snprintf(path, sizeof path, "%s/probe.jsonl", dir);
    FATAL(n >= 0 && (size_t)n < sizeof path);
    thread_probe.file = fopen(path, "w");
    FATAL(thread_probe.file != NULL);
    thread_probe.sched_fd = open("/proc/thread-self/schedstat", O_RDONLY | O_CLOEXEC);
    if (thread_probe.sched_fd < 0) thread_probe.sched_error = errno;
    struct perf_event_attr attr = {
        .type = PERF_TYPE_HARDWARE, .size = sizeof attr,
        .config = PERF_COUNT_HW_CPU_CYCLES, .disabled = 1, .exclude_hv = 1,
        .read_format = PERF_FORMAT_GROUP | PERF_FORMAT_TOTAL_TIME_ENABLED |
            PERF_FORMAT_TOTAL_TIME_RUNNING
    };
    thread_probe.perf_fd = (int)syscall(SYS_perf_event_open, &attr, 0, -1, -1, PERF_FLAG_FD_CLOEXEC);
    if (thread_probe.perf_fd < 0) thread_probe.perf_error = errno;
    else {
        attr.config = PERF_COUNT_HW_INSTRUCTIONS;
        thread_probe.instructions_fd = (int)syscall(SYS_perf_event_open, &attr,
            0, -1, thread_probe.perf_fd, PERF_FLAG_FD_CLOEXEC);
        if (thread_probe.instructions_fd < 0) thread_probe.perf_error = errno;
        else if (ioctl(thread_probe.perf_fd, PERF_EVENT_IOC_ENABLE, PERF_IOC_FLAG_GROUP) != 0)
            thread_probe.perf_error = errno;
    }
}

static void thread_probe_metadata(thread_probe_edge_t *edge)
{
    edge->sched_error = thread_probe.sched_error;
    if (!edge->sched_error) {
        char text[256], extra;
        ssize_t n = pread(thread_probe.sched_fd, text, sizeof text - 1, 0);
        if (n < 0) edge->sched_error = errno;
        else if (n == 0 || n == (ssize_t)sizeof text - 1) edge->sched_error = EIO;
        else {
            text[n] = '\0';
            if (sscanf(text, "%llu %llu %llu %c", &edge->oncpu_ns,
                &edge->run_delay_ns, &edge->slices, &extra) != 3) edge->sched_error = EPROTO;
        }
    }
    edge->perf_error = thread_probe.perf_error;
    if (!edge->perf_error) {
        ssize_t n = read(thread_probe.perf_fd, edge->perf, sizeof edge->perf);
        if (n < 0) edge->perf_error = errno;
        else if (n != (ssize_t)sizeof edge->perf) edge->perf_error = EIO;
        else if (edge->perf[0] != 2) edge->perf_error = EPROTO;
    }
}

static void thread_probe_thread(thread_probe_edge_t *edge)
{
    if (getrusage(RUSAGE_THREAD, &edge->usage) != 0) edge->usage_error = errno;
    edge->cpu_id = sched_getcpu();
    if (edge->cpu_id < 0) edge->cpu_id_error = errno;
}

static void thread_probe_clocks(thread_probe_edge_t *edge)
{
    if (clock_gettime(CLOCK_MONOTONIC, &edge->wall) != 0) edge->wall_error = errno;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &edge->cpu) != 0) edge->cpu_error = errno;
}

static void thread_probe_begin(int frame, thread_probe_phase_t phase)
{
    FATAL(frame >= 0 && frame < thread_probe.frames);
    FATAL(phase >= THREAD_PROBE_RECORD && phase < THREAD_PROBE_PHASE_COUNT);
    int index = frame * THREAD_PROBE_PHASE_COUNT + phase;
    FATAL(!thread_probe.active && index == thread_probe.count &&
        index < thread_probe.frames * THREAD_PROBE_PHASE_COUNT);
    thread_probe.active = 1;
    thread_probe_sample_t *sample = &thread_probe.samples[index];
    *sample = (thread_probe_sample_t){0};
    thread_probe_metadata(&sample->before);
    thread_probe_thread(&sample->before);
    thread_probe_clocks(&sample->before);
}

static void thread_probe_end(int frame, thread_probe_phase_t phase, int complete)
{
    FATAL(frame >= 0 && frame < thread_probe.frames);
    FATAL(phase >= THREAD_PROBE_RECORD && phase < THREAD_PROBE_PHASE_COUNT);
    int index = frame * THREAD_PROBE_PHASE_COUNT + phase;
    FATAL(thread_probe.active && index == thread_probe.count &&
        index < thread_probe.frames * THREAD_PROBE_PHASE_COUNT);
    thread_probe_sample_t *sample = &thread_probe.samples[index];
    thread_probe_clocks(&sample->after);
    thread_probe_thread(&sample->after);
    thread_probe_metadata(&sample->after);
    sample->complete = complete;
    ++thread_probe.count;
    thread_probe.active = 0;
}

static double thread_probe_elapsed_ms(struct timespec before, struct timespec after)
{
    return (double)(after.tv_sec - before.tv_sec) * 1e3 +
        (double)(after.tv_nsec - before.tv_nsec) / 1e6;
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

#include "gpu_bench_pipeline.h"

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
    int instances, clear, is_pass;
    GLuint pipeline, attachment;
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
static rmgui_native_t *batch_native;
static int native_profile_only, retained_profile_only, retained_capture_only;
static FILE *batch_json;
static size_t batch_diagnostic_failures;
static int batch_json_full;
static size_t batch_json_frames, batch_json_batches, batch_json_omitted_frames, batch_json_omitted_batches;
static size_t batch_log_bytes;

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
        .attachment = batch_attachment};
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
    size_t available = batch_native ? batch_native->writer.instance_count : 0;
    if (batch_first != SIZE_MAX && batch_first <= available && instances > 0 &&
        (size_t)instances <= available - batch_first) {
        record->first = batch_first;
        record->count = (size_t)instances;
    }
}

static void batch_trace_draw_ex(int base, int count, int instances, int vertex, int instance, void *user)
{
    (void)vertex;
    size_t first = batch_first;
    size_t available = batch_native ? batch_native->writer.instance_count : 0;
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
}

static void batch_trace_bindings(const sg_bindings *bindings, void *user)
{
    (void)user;
    batch_boundary();
    batch_first = SIZE_MAX;
    int offset = bindings->vertex_buffer_offsets[1];
    if (batch_native) {
        if (bindings->vertex_buffers[1].id == batch_native->instance_buffer.id && offset >= 0) {
            const rmgui__native_writer_t *w=&batch_native->writer;
            size_t lo=0,hi=w->run_count;
            while (lo<hi) {
                size_t mid=lo+(hi-lo)/2;
                if (w->runs[mid].instance_offset<offset) lo=mid+1;
                else hi=mid;
            }
            if (lo<w->run_count && w->runs[lo].instance_offset==offset) batch_first=w->runs[lo].first;
            else if (lo && w->runs[lo-1].key.program == RMGUI_NATIVE_PROGRAM_CHEAP &&
                offset == w->runs[lo-1].instance_offset + (int)sizeof(rmgui__native_quad_t))
                batch_first = w->runs[lo-1].first + 1;
        }
        return;
    }
}

static void batch_trace_uniforms(int slot, const sg_range *data, void *user)
{
    (void)slot; (void)data; (void)user;
    batch_boundary();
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
enum { KIND_PAINTER, KIND_MIXED, KIND_SYNTHETIC, KIND_SHOWCASE, KIND_CPU_PROFILE_ONLY };
static const char *const KIND_NAMES[] = {
    "painter", "mixed", "synthetic", "showcase", "cpu_profile_only"};
typedef struct {
    int kind, index, scale, width, height;
    char name[96];
} bench_scene_t;

static int mesh_scene(const bench_scene_t *s)
{
    return s->kind == KIND_SHOWCASE &&
        strcmp(rmgui_showcase_page_label(s->index), "Desktop Environment") == 0 &&
        strcmp(rmgui_showcase_skin_name(g.skin), "lion") != 0;
}

static void showcase_scene_name(bench_scene_t *s, int hover)
{
    snprintf(s->name, sizeof s->name, "showcase/%s%s@%dx",
             rmgui_showcase_page_label(s->index), hover ? "-hover" : "", s->scale);
    for (char *p = s->name; *p != '\0'; ++p)
        if (*p == ' ') *p = '-';
}

static int mesh_animated(const bench_scene_t *s)
{
    return mesh_scene(s) && strstr(s->name, "-hover") != NULL;
}

static int gesture_x, gesture_y, gesture_phase;

static void scene_step(const bench_scene_t *s)
{
    if (mesh_animated(s)) (void)rmgui_showcase_advance(17);
    if (strstr(s->name, "-drag-live@") || strstr(s->name, "-resize-live@")) {
        gesture_phase ^= 1;
        rmgui_showcase_pointer_move(gesture_x - gesture_phase * 4 * s->scale,
            gesture_y - gesture_phase * 2 * s->scale);
    }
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

/* All-families mixed frame. */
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
    rmgui_layer_shadow_t shadow = {.offset_x = 7, .offset_y = 5, .radii = {2, 2, 2, 2},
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

static const char *const FILL_NAMES[] = {"solid", "blit", "stretch", "filtered-up",
    "filtered-down", "nine-stretch", "nine-tile", "nine-shade", "masked-rounded"};
static unsigned char fill_source_bytes[2240 * 1400 * 4];
static rmgui_fb_t fill_source = {2240, 1400, fill_source_bytes};
static rmgui_fb_t fill_nearest = {640, 400, fill_source_bytes};
static rmgui_fb_t fill_sprite = {8, 10, fill_source_bytes};
static unsigned char fill_mask_bytes[8 * 10];
static rmgui_mask_t fill_mask = {8, 10, fill_mask_bytes};

static void fill_paint(rmgui_target_t *t, int index)
{
    rmgui_rect_t dst = {0, 0, t->width, t->height}, src = {0, 0, 8, 10};
    rmgui_color_t white = {255, 255, 255, 255};
    rmgui_nine_patch_t patch = {.insets = {1, 1, 1, 1}};
    switch (index) {
    case 1: rmgui_draw_fill_rect_to(t, dst, (rmgui_color_t){37, 113, 197, 255}); break;
    case 2: rmgui_fb_blit_to(t, &fill_nearest, 0, 0); break;
    case 3: rmgui_fb_blit_stretch_to(t, &fill_sprite, dst); break;
    case 4: rmgui_fb_blit_filtered_to(t, &fill_sprite, src, dst, dst); break;
    case 5: rmgui_fb_blit_filtered_to(t, &fill_source,
        (rmgui_rect_t){0, 0, 2240, 1400}, dst, dst); break;
    case 6: case 7:
        patch.tile_center = index == 7;
        FATAL(rmgui_draw_nine_patch_to(t, dst, dst, &fill_sprite, src, &patch, 100, white) == 0);
        break;
    case 8:
        FATAL(rmgui__draw_nine_patch_bevel_to(t, dst, dst, &fill_sprite, src, &patch, 100,
            white, (rmgui_color_t){239, 211, 173, 255}, (rmgui_color_t){41, 67, 97, 255}) == 0);
        break;
    case 9:
        rmgui_fb_composite_to(t, &fill_sprite, src, dst, dst, dst, 24, &fill_mask, dst, 1, white);
        break;
    default: FATAL(0);
    }
}

enum { GUI_ANIM_400 = 10, GUI_EFFECTS_24, GUI_EFFECTS_96,
    GUI_PANES, GUI_CHART, GUI_IMAGES, GUI_ANIM_4000 };
static const char *const GUI_NAMES[] = {"anim-400", "effects-24",
    "effects-96", "panes-24", "chart-4096", "images-200", "anim-4000"};
typedef struct {
    rmgui_draw_stream_t stream;
    rmgui_draw_command_t commands[2];
    rmgui_draw_resource_t resources[1];
    union { max_align_t align; unsigned char bytes[64]; } payload;
} gui_anim_recording_t;
static gui_anim_recording_t gui_anim_children[4000];
static small_recording_t gui_card_children[96];
typedef struct {
    rmgui_draw_stream_t stream;
    rmgui_draw_command_t commands[512];
    rmgui_draw_resource_t resources[96];
    union { max_align_t align; unsigned char bytes[131072]; } payload;
} gui_pane_recording_t;
static gui_pane_recording_t gui_pane_children[24];
static unsigned char gui_child_pixels[320 * 220 * 4];
static rmgui_chart_sample_t gui_samples[4][4096];
static rmgui_chart_series_t gui_series[4];
static unsigned char gui_image_pixels[8][64 * 64 * 4];
static rmgui_fb_t gui_images[8];

static void gui_fixtures(void)
{
    for (int j = 0; j < 4; ++j) {
        rmgui_chart_series_init(&gui_series[j], gui_samples[j], 4096);
        for (int i = 0; i < 4096; ++i) {
            int value = 500 + (int)(280 * sin(i * 0.009 + j) +
                120 * cos(i * 0.023 + j * 2));
            FATAL(rmgui_chart_series_push(&gui_series[j], (uint32_t)i, value) == 0);
        }
    }
    static unsigned char source_pixels[256 * 256 * 4];
    rmgui_fb_t image = {256, 256, source_pixels};
    for (int j = 0; j < 8; ++j) {
        for (int y = 0; y < 256; ++y) for (int x = 0; x < 256; ++x) {
            size_t p = ((size_t)y * 256 + x) * 4;
            source_pixels[p] = (uint8_t)(x + j * 29);
            source_pixels[p + 1] = (uint8_t)(y + j * 47);
            source_pixels[p + 2] = (uint8_t)((x ^ y) + j * 61);
            source_pixels[p + 3] = (uint8_t)(128 + (x + y + j * 13) % 128);
        }
        FATAL(rmgui_image_prepare(&gui_images[j], &image, (rmgui_rect_t){0, 0, 256, 256},
            64, 64, 0, gui_image_pixels[j], sizeof gui_image_pixels[j]) == 0);
    }
}

static rmgui_target_t gui_child_target(rmgui_target_t *parent, int i, int effects)
{
    int width = effects == 2 ? 320 : effects ? 192 : 24;
    int height = effects == 2 ? 220 : effects ? 112 : 24;
    if (parent->kind == RMGUI_TARGET_CPU) {
        static rmgui_fb_t fb;
        fb = (rmgui_fb_t){width, height, gui_child_pixels};
        memset(gui_child_pixels, 0, (size_t)width * height * 4);
        return rmgui_target_cpu(&fb);
    }
    rmgui_draw_stream_t *stream;
    if (effects == 2) {
        gui_pane_recording_t *r = &gui_pane_children[i];
        stream = &r->stream;
        *stream = (rmgui_draw_stream_t){.commands = r->commands, .command_capacity = 512,
            .resources = r->resources, .resource_capacity = 96,
            .payload = r->payload.bytes, .payload_capacity = sizeof r->payload.bytes};
    } else if (effects) {
        small_recording_t *r = &gui_card_children[i];
        stream = &r->stream;
        *stream = (rmgui_draw_stream_t){.commands = r->commands, .command_capacity = 256,
            .resources = r->resources, .resource_capacity = 64,
            .payload = r->payload.bytes, .payload_capacity = sizeof r->payload.bytes};
    } else {
        gui_anim_recording_t *r = &gui_anim_children[i];
        stream = &r->stream;
        *stream = (rmgui_draw_stream_t){.commands = r->commands, .command_capacity = 2,
            .resources = r->resources, .resource_capacity = 1,
            .payload = r->payload.bytes, .payload_capacity = sizeof r->payload.bytes};
    }
    return rmgui_target_record(stream, width, height);
}

/* Animation uses square corners: CPU binary rounded corners and native
 * antialiased rounded corners must not change the layer sampling oracle. */
static void gui_layers_paint(rmgui_target_t *t, int count, int effects)
{
    rmgui_rect_t clip = {0, 0, t->width, t->height};
    for (int i = 0; i < count; ++i) {
        rmgui_target_t child = gui_child_target(t, i, effects);
        rmgui_rect_t rect = {0, 0, child.width, child.height};
        if (effects) {
            if (child.kind == RMGUI_TARGET_RECORD)
                FATAL(rmgui_font_prepare_to(&font, &child, "GPU card", 8, 14) == 0);
            rmgui_color_t top = {79, 139, 211, 255}, bottom = {31, 61, 113, 255};
            rmgui_draw_fill_rounded_to(&child, rect, 12, top);
            rmgui_draw_fill_rounded_to(&child, (rmgui_rect_t){0, 56, 192, 56}, 12, bottom);
            rmgui_gradient_stop_t stops[] = {{0, top}, {65535, bottom}};
            FATAL(rmgui_gradient_linear_to(&child, rect, (rmgui_rect_t){0, 12, 192, 88},
                (rmgui_draw_point_t){0, 12 * 65536}, (rmgui_draw_point_t){0, 99 * 65536},
                stops, 2, RMGUI_DRAW_MODE_OVER) == 0);
            rmgui_font_draw_to(&font, &child, rect, 12, 16, "GPU card", 8, 14,
                (rmgui_color_t){255, 255, 255, 255});
        } else {
            unsigned color = (unsigned)i + 1;
            rmgui_draw_fill_rect_to(&child, rect,
                (rmgui_color_t){color & 255, (color >> 8) & 255, (color >> 16) & 255, 255});
        }
        rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
        transform.opacity = effects ? (uint8_t)(180 + i % 40) : 204;
        transform.offset_x_q16 = 16384 + (i % 8) * 4096;
        transform.offset_y_q16 = 8192 + (i % 6) * 4096;
        rmgui_layer_shadow_t shadow = {0, 4, {12, 12, 12, 12}, 12, {0, 0, 0, 102}, RMGUI_DRAW_MODE_OVER};
        rect.x = (i % 40) * 28; rect.y = (i / 40 % 28) * 28;
        FATAL(rmgui_layer_composite_to(t, &child, rect, clip, &transform,
            effects ? &shadow : NULL) == 0);
    }
}

static void gui_panes_paint(rmgui_target_t *t)
{
    rmgui_rect_t clip = {0, 0, t->width, t->height};
    for (int i = 0; i < 24; ++i) {
        rmgui_target_t child = gui_child_target(t, i, 2);
        rmgui_rect_t local = {0, 0, 320, 220};
        if (child.kind == RMGUI_TARGET_RECORD)
            FATAL(rmgui_font_prepare_to(&font, &child, ascii, 95, 14) == 0);
        rmgui_draw_fill_rect_to(&child, local, (rmgui_color_t){71, 79, 97, 255});
        rmgui_draw_fill_rect_to(&child, (rmgui_rect_t){1, 1, 318, 218},
            (rmgui_color_t){246, 248, 252, 255});
        rmgui_draw_fill_rect_to(&child, (rmgui_rect_t){1, 1, 318, 28},
            (rmgui_color_t){53, 91, 151, 255});
        rmgui_font_draw_to(&font, &child, local, 9, 6, "Overlapping pane", 16,
            14, (rmgui_color_t){255, 255, 255, 255});
        for (int row = 0; row < 8; ++row)
            rmgui_font_draw_to(&font, &child, (rmgui_rect_t){1, 30, 318, 189},
                9, 35 + row * 21, LOREM + (i * 11 + row * 29) % 200, 42, 14,
                (rmgui_color_t){31, 35, 41, 255});
        rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
        transform.opacity = (uint8_t)(180 + i % 40);
        transform.offset_x_q16 = 16384 + (i % 8) * 4096;
        transform.offset_y_q16 = 8192 + (i % 6) * 4096;
        rmgui_layer_shadow_t shadow = {0, 4, {6, 6, 6, 6}, 12, {0, 0, 0, 102}, RMGUI_DRAW_MODE_OVER};
        FATAL(rmgui_layer_composite_to(t, &child, (rmgui_rect_t){
            16 + (i % 6) * 164 + (i / 6) * 13,
            16 + (i / 6) * 160 + (i % 6) * 9, 320, 220},
            clip, &transform, &shadow) == 0);
    }
}

static void gui_paint(rmgui_target_t *t, int index)
{
    rmgui_fb_clear_to(t, (rmgui_color_t){236, 239, 244, 255});
    switch (index) {
    case GUI_ANIM_400: case GUI_ANIM_4000:
        gui_layers_paint(t, index == GUI_ANIM_400 ? 400 : 4000, 0);
        break;
    case GUI_EFFECTS_24: case GUI_EFFECTS_96:
        gui_layers_paint(t, index == GUI_EFFECTS_24 ? 24 : 96, 1);
        break;
    case GUI_PANES: gui_panes_paint(t); break;
    case GUI_CHART: {
        rmgui_rect_t area = {40, 50, 1200, 700};
        rmgui_chart_view_t view = {0, 1000, 0, 4095};
        rmgui_style_resolved_t rs = style(RMGUI_STYLE_CLASS_CHART, 14);
        for (int i = 0; i < 4; ++i)
            rmgui_chart_plot_samples_to(t, area, area, &view, &rs, &gui_series[i], i,
                RMGUI_CHART_PLOT_LINE);
        break;
    }
    case GUI_IMAGES:
        for (int i = 0; i < 200; ++i) {
            rmgui_layout_snapshot_node_t node = {0};
            node.visible = 1;
            node.rect = node.clip = node.image_rect = node.image_clip =
                (rmgui_rect_t){8 + (i % 16) * 76, 8 + (i / 16) * 60, 64, 64};
            rmgui_image_paint_to(t, &gui_images[i % 8], &node, node.rect,
                (rmgui_color_t){255, 255, 255, 255});
        }
        break;
    default: FATAL(0);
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
        else if (s->index >= GUI_ANIM_400) gui_paint(&t, s->index);
        else if (s->index) {
            memset(frame_pixels, 0, (size_t)s->width * s->height * 4);
            fill_paint(&t, s->index);
        } else synthetic_paint(&t, s->scale);
        return &fb;
    }
    default:
        if (mesh_scene(s)) rmgui_showcase_mesh_presenter(0);
        FATAL(rmgui_showcase_repaint() == 0);
        return rmgui_showcase_framebuffer();
    }
}

/* Record one sealed frame; a showcase records only the nodes repainting
 * `region` (the sheet: all). NULL with *refused set on a record-side failure. */
static rmgui_draw_stream_t *record_frame(const bench_scene_t *s, rmgui_rect_t region,
                                         const char **refused)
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
        if (s->index >= GUI_ANIM_400) gui_paint(&t, s->index);
        else if (s->index) fill_paint(&t, s->index);
        else synthetic_paint(&t, s->scale);
        break;
    }
    default: {
        rmgui_target_t t = big_target(s->width, s->height);
        if (mesh_scene(s)) rmgui_showcase_mesh_presenter(1);
        rmgui_rect_t anim;
        if (showcase_target_prepare_region(&t, region) != 0) {
            *refused = big.stream.operation ? big.stream.operation : "showcase-target-prepare";
            return NULL;
        }
        showcase_target_record_region(&t, region);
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


/* ------------------------------------------------------------ GPU state */
typedef struct {
    int width, height, open;
    sg_image out_a, out_r;
    sg_view att_a, att_r;
    rmgui_gpu_t *comp;
    rmgui_gpu_surface_t *surface;
    rmgui_showcase_native_mesh_t *mesh;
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

static rmgui_native_result_t bench_readback(void *user, sg_image image, rmgui_rect_t r,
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
    return glGetError() == GL_NO_ERROR ? RMGUI_NATIVE_OK : RMGUI_NATIVE_BACKEND;
}

static void gpu_close(gpu_t *gpu)
{
    if (!gpu->open) return;
    rmgui_showcase_native_mesh_release(gpu->mesh);
    rmgui_gpu_surface_destroy(gpu->surface);
    rmgui_gpu_destroy(gpu->comp);
    sg_destroy_view(gpu->att_a); sg_destroy_view(gpu->att_r);
    sg_destroy_image(gpu->out_a); sg_destroy_image(gpu->out_r);
    glDeleteFramebuffers(1, &gpu->fbo);
    sg_shutdown();
    gpu->open = 0;
}

static rmgui_native_result_t gpu_open(gpu_t *gpu, int width, int height,
    const rmgui_native_storage_desc_t *desc)
{
    *gpu = (gpu_t){.width = width, .height = height};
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
        sg_query_view_state(gpu->att_r) != SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
    if (rmgui_gpu_create(&gpu->comp, &(rmgui_gpu_desc_t){SG_PIXELFORMAT_RGBA8,
            SG_PIXELFORMAT_NONE, 1}) != RMGUI_GPU_OK ||
        rmgui_gpu_surface_create(gpu->comp, &gpu->surface, width, height) != RMGUI_GPU_OK)
        return RMGUI_NATIVE_BACKEND;
    if (rmgui_showcase_native_mesh_create(&gpu->mesh,
            &(rmgui_showcase_native_mesh_desc_t){.now_ms = mesh_now,
                .draw_count = mesh_draw_count}) != 0) return RMGUI_NATIVE_BACKEND;
    return RMGUI_NATIVE_OK;
}

/* ------------------------------------------------------------ measurement */
typedef struct {
    int run, pass;
    unsigned max[4], worst_diff;
    int worst_x, worst_y;
    double mean;
    size_t differing, compared;
} check_t;


typedef struct {
    int attempted, checked, pass;
    size_t changed_commands;
    rmgui_native_result_t render_result;
    native_report check;
} native_overdraw_control_t;

typedef struct {
    const char *name, *reason;
    int attempted, applicable, pass, negative_detected, cpu_checked, api_only, mesh_damage_excluded;
    rmgui_rect_t damage, production_damage;
    int production_native, transition_count;
    struct {
        int entering, retained;
        rmgui_rect_t production, mesh, damage;
        rmgui_rect_t differing_bounds, outside_bounds;
        uint64_t partial_hash, full_hash, previous_hash;
        size_t differing, outside_differing, outside_changed, changed;
    } transitions[3];
    size_t differing, outside_differing, outside_changed, changed_pixels, negative_differing;
    size_t root_pixels, snapshot_pixels, verification_readbacks;
    uint64_t partial_hash, full_hash, previous_hash;
    native_report cpu_check;
    series_t total, prepare, consume, gpu, snapshot, area;
    series_t instructions, vertex_invocations, fragment_invocations;
    size_t region_count;
    rmgui_rect_t regions[8];
    uint64_t gaussian_requests;
    rmgui_native_stats_t counters;
} retained_run_t;

typedef struct {
    const char *status, *stage;
    rmgui_native_status_t verdict;
    int verdict_valid, checked;
    const char *pool_error;
    int pool_width, pool_height;
    native_class comparison_class;
    native_report check;
    native_bench_aggregate aggregate;
    native_overdraw_control_t overdraw_control;
    uint64_t output_hash;
    series_t record, prepare, consume, total, gpu, wait_sync, cold;
    series_t instructions;
    rmgui__target_glyph_probes_t glyph_probes;
    rmgui_native_stats_t first, steady;
    rmgui_showcase_native_mesh_stats_t mesh_first, mesh_steady;
    size_t mesh_insertions, mesh_cpu_rasterizations;
    int mesh_checked, mesh_pass;
    series_t mesh_prepare, mesh_submit;
    size_t cpu_fallbacks_observed, max_ui_draws, max_glyph_upload_bytes;
    size_t max_image_upload_bytes, max_readbacks;
    size_t max_instances, max_triangles, max_buffer_upload_bytes, max_copied_pixels;
    size_t max_vertex_upload_bytes, max_non_vertex_upload_bytes;
    size_t max_blur_working_pixels, max_blur_taps;
    size_t max_quad_bbox_pixels, max_dependency_pass_pixels;
    uint64_t max_gaussian_sample_requests;
} native_run_t;

typedef struct {
    const char *name, *reason;
    int applicable;
    series_t cpu_total, cpu_step, cpu_gpu, area;
    size_t empty_frames;
    check_t cpu_check;
} damage_run_t;

typedef struct {
    const char *status, *refused_op, *refused_stage, *error;
    stream_info_t info;
    rmgui_native_storage_desc_t desc;
    int damages;
    series_t a_total, a_raster, a_upload, a_draw, a_gpu;
    series_t a_instructions;
    check_t a_check;
    native_run_t native;
    retained_run_t retained[4];
    int retained_count;
    damage_run_t damage[3];
} result_t;
static result_t result;

typedef struct { char name[96]; const char *status; double a, b, prepare, consume, d, gpu_a, gpu_d; } row_t;
static row_t rows[160];
static size_t row_count, failures, refused_scenes, capacity_skips, errors;
static char expected_scene_names[sizeof rows / sizeof *rows][sizeof rows[0].name];
static size_t expected_scene_count;
static size_t native_passed, native_refused, native_capacity, native_failed, native_errors;

static void compare_frame(check_t *c, const unsigned char *reference, const unsigned char *bottom_up,
    int width, int height)
{
    uint64_t sum = 0;
    int worst = -256;
    *c = (check_t){.run = 1, .worst_x = -1, .worst_y = -1};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const unsigned char *a = reference + ((size_t)y * width + x) * 4;
            const unsigned char *b = bottom_up + ((size_t)(height - 1 - y) * width + x) * 4;
            if (a[3] != 255) continue;
            unsigned peak = 0;
            int differ = 0;
            for (int k = 0; k < 4; ++k) {
                unsigned d = (unsigned)abs((int)a[k] - b[k]);
                if (d > c->max[k]) c->max[k] = d;
                if (d > peak) peak = d;
                sum += d;
                differ |= d != 0;
            }
            if ((int)peak > worst) {
                worst = (int)peak;
                c->worst_x = x; c->worst_y = y; c->worst_diff = peak;
            }
            c->differing += (size_t)differ;
            ++c->compared;
        }
    c->mean = c->compared ? (double)sum / ((double)c->compared * 4) : 0;
    c->pass = c->compared > 0 && c->differing == 0;
}

static void finish_gpu(double *gpu_ms, uint64_t *instructions)
{
    sg_commit();
    if (instructions) *instructions = cpu_work_end();
    timer_end();
    glFinish();
    *gpu_ms = timer_read();
}

/* CPU raster + upload of dirty + one textured quad. */
static void present_cpu(gpu_t *gpu, const rmgui_fb_t *fb, rmgui_rect_t dirty, unsigned char *readback,
    double *upload_ms, double *draw_ms, double *gpu_ms, uint64_t *instructions)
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
    finish_gpu(gpu_ms, instructions);
    *upload_ms = t1 - t0;
    *draw_ms = t2 - t1;
}

typedef struct {
    double record, prepare, consume, total, gpu;
    uint64_t instructions;
} frame_times_t;

static const char *result_name(rmgui_native_result_t r)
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

static size_t native_capture_inventory(const rmgui_draw_stream_t *stream,
    const rmgui_fb_t **captures, size_t count, unsigned depth)
{
    FATAL(depth < 16);
    for (size_t i = 0; i < stream->resource_count; ++i) {
        const rmgui_draw_resource_t *r = &stream->resources[i];
        if (r->kind == RMGUI_RESOURCE_SUBSTREAM)
            count = native_capture_inventory(r->borrowed, captures, count, depth + 1);
        if (r->kind != RMGUI_RESOURCE_CAPTURE_RGBA) continue;
        size_t j = 0;
        while (j < count && captures[j] != r->borrowed) ++j;
        if (j == count) {
            FATAL(count < BIG_RESOURCES);
            captures[count++] = r->borrowed;
        }
    }
    return count;
}

static uint64_t output_hash(const unsigned char *pixels, size_t bytes)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < bytes; ++i) {
        hash ^= pixels[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

typedef struct {
    rmgui_rect_t damage;
    sg_image initial;
    sg_view initial_view;
    int mesh_union, production_native;
    rmgui_rect_t mesh_damage;
    rmgui_rect_t regions[8];
    size_t region_count;
} retained_input_t;
static retained_input_t *retained_input;
static int retained_measurement;
static native_run_t evidence_run;

static rmgui_native_result_t native_frame(const bench_scene_t *s, gpu_t *gpu,
    rmgui_native_t *native, int verify, size_t *corrupted,
    frame_times_t *t, rmgui_native_stats_t *c, int probe_frame)
{
    native_run_t *run = batch_native || retained_measurement ? &evidence_run : &result.native;
    rmgui_native_stats_t before = rmgui_native_stats(native);
    int probe = thread_probe.enabled && probe_frame >= 0;
    int count_work = !thread_probe.enabled && probe_frame >= 0;
    if (count_work) cpu_work_begin();
    if (probe) thread_probe_begin(probe_frame, THREAD_PROBE_RECORD);
    double t0 = now_ms();
    if (!verify && !retained_input) scene_step(s);
    const char *refused = NULL;
    show_native_mode(1);
    /* A retained showcase frame without taskbar meshes, whose damage the
     * mesh cannot widen, records only that damage over the initial output. */
    rmgui_rect_t region = {0, 0, s->width, s->height};
    if (retained_input && s->kind == KIND_SHOWCASE && !mesh_scene(s) &&
        rmgui_showcase_mesh_item_count() == 0 &&
        (size_t)retained_input->damage.w * retained_input->damage.h < (size_t)s->width * s->height)
        region = retained_input->damage;
    rmgui_draw_stream_t *stream = record_frame(s, region, &refused);
    show_native_mode(0);
    if (!stream) {
        if (count_work) (void)cpu_work_end();
        if (probe) thread_probe_end(probe_frame, THREAD_PROBE_RECORD, 0);
        if (!corrupted) run->stage = "record";
        return RMGUI_NATIVE_REFUSED;
    }
    if (changed_frames) {
        stream->phase=0;
        rmgui_target_t target=rmgui_target_record(stream,s->width,s->height);
        rmgui_draw_fill_rect_to(&target,changed_frame_rect(s),(rmgui_color_t){251,37,173,255});
        FATAL(rmgui_target_finish(stream)==RMGUI_TARGET_OK);
    }
    double t1 = now_ms();
    if (probe) thread_probe_end(probe_frame, THREAD_PROBE_RECORD, 1);
    if (corrupted) {
        if (!native_corrupt_rect_sources(stream, 0, corrupted) || !*corrupted) {
            rmgui_target_discard(stream);
            return RMGUI_NATIVE_INVALID;
        }
    } else if (verify) FATAL(native_bench_aggregate_census(stream, &run->aggregate));
    if (verify && !corrupted && mesh_scene(s)) FATAL(native_bench_mesh_provenance(stream));
    static const rmgui_fb_t *gpu_only[BIG_RESOURCES];
    size_t capture_count = 0;
    if (s->kind == KIND_MIXED) gpu_only[capture_count++] = &mx_captures[1];
    /* Match the showcase presenter's GPU-only capture ownership. */
    if (s->kind == KIND_SHOWCASE)
        capture_count = native_capture_inventory(stream, gpu_only, 0, 0);
    rmgui_native_prepare_desc_t desc = {.width = s->width, .height = s->height,
        .transparent_initial = 1,
        .gpu_only_captures = capture_count ? gpu_only : NULL,
        .gpu_only_capture_count = capture_count};
    if (retained_input) {
        desc.damage = &retained_input->damage;
        desc.initial = retained_input->initial;
        desc.initial_view = retained_input->initial_view;
        desc.initial_v_up = 1;
    }
    if (s->kind != KIND_CPU_PROFILE_ONLY) timer_begin();
    desc.external_resources = mesh_prepare(gpu, s, &desc.external_resource_count);
    rmgui_showcase_native_mesh_stats_t mesh_stats = rmgui_showcase_native_mesh_stats(gpu->mesh);
    if (retained_input && retained_input->mesh_union) {
        retained_input->mesh_damage = mesh_stats.damage;
        rmgui_rect_t a = retained_input->damage, b = mesh_stats.damage;
        if (a.w <= 0 || a.h <= 0) a = b;
        else if (b.w > 0 && b.h > 0) {
            int right = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
            int bottom = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
            a.x = a.x < b.x ? a.x : b.x; a.y = a.y < b.y ? a.y : b.y;
            a.w = right - a.x; a.h = bottom - a.y;
        }
        retained_input->damage = rmgui_rect_intersect(a,
            (rmgui_rect_t){0, 0, s->width, s->height});
    }
    int retained = retained_input && (!retained_input->production_native ||
        (size_t)retained_input->damage.w * retained_input->damage.h < (size_t)s->width * s->height);
    if (!retained) {
        desc.initial = (sg_image){0};
        desc.initial_view = (sg_view){0};
        desc.initial_v_up = 0;
    }
    if (!corrupted) {
        run->mesh_insertions = desc.external_resource_count;
        run->mesh_cpu_rasterizations += mesh_stats.cpu_rasterizations;
    }
    if (probe) thread_probe_begin(probe_frame, THREAD_PROBE_PREPARE);
    rmgui_native_result_t r = rmgui_native_prepare(native, stream, &desc);
    if (probe) thread_probe_end(probe_frame, THREAD_PROBE_PREPARE, r == RMGUI_NATIVE_OK);
    if (!corrupted) {
        run->verdict = rmgui_native_status(native);
        run->verdict_valid = 1;
    }
    double t2 = now_ms();
    if (r != RMGUI_NATIVE_OK) {
        double ignored;
        if (!corrupted) run->stage = "prepare";
        finish_gpu(&ignored, count_work ? &t->instructions : NULL);
        return r;
    }
    sg_pass output = {.attachments.colors[0] = gpu->att_r,
        .action.colors[0] = {.load_action = retained ? SG_LOADACTION_LOAD : SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE}};
    double t3 = now_ms();
    if (verify) allocation_guard = 1;
    if (probe) thread_probe_begin(probe_frame, THREAD_PROBE_CONSUME);
    r = rmgui_native_begin_and_consume(native, &output,
        retained ? retained_input->regions : NULL, retained ? retained_input->region_count : 0);
    if (probe) thread_probe_end(probe_frame, THREAD_PROBE_CONSUME, r == RMGUI_NATIVE_OK);
    allocation_guard = 0;
    double t4 = now_ms();
    if (r == RMGUI_NATIVE_OK && verify) {
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, s->width, s->height, GL_RGBA, GL_UNSIGNED_BYTE, readback_pixels);
        FATAL(glGetError() == GL_NO_ERROR);
    }
    if (r == RMGUI_NATIVE_OK) sg_end_pass();
    else rmgui_native_cancel(native);
    finish_gpu(&t->gpu, count_work ? &t->instructions : NULL);
    t->record = t1 - t0; t->prepare = t2 - t1; t->consume = t4 - t3;
    t->total = now_ms() - t0;
    *c = native_bench_counters(before, rmgui_native_stats(native));
    if (!corrupted && !verify) run->mesh_steady = mesh_stats;
    if (r != RMGUI_NATIVE_OK && !corrupted) run->stage = "consume";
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
        &ignored_times, &ignored_counters, -1);
    if (control->render_result == RMGUI_NATIVE_OK) {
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

static rmgui_native_result_t native_pool_failure(native_pool_budget_t *b,
    rmgui_native_result_t r, const char *stage, const char *reason, int width, int height)
{
    b->run->stage = stage;
    b->run->pool_error = reason;
    b->run->pool_width = width;
    b->run->pool_height = height;
    b->run->verdict.result = r;
    b->run->verdict.capacity = r == RMGUI_NATIVE_STORAGE_EXHAUSTED ?
        RMGUI_NATIVE_CAPACITY_IMAGES : RMGUI_NATIVE_CAPACITY_NONE;
    return r;
}

static rmgui_native_result_t native_pool_charge(native_pool_budget_t *b,
    int width, int height, int channels, size_t count)
{
    if (width <= 0 || height <= 0 || width > b->max_texture || height > b->max_texture)
        return native_pool_failure(b, RMGUI_NATIVE_STORAGE_EXHAUSTED, "pool-dimensions",
            "surface extent exceeds the backend texture limit", width, height);
    uint64_t bytes = (uint64_t)(unsigned)width * (unsigned)height * (unsigned)channels;
    if (count > (SHOWCASE_POOL_BUDGET_BYTES - b->bytes) / bytes)
        return native_pool_failure(b, RMGUI_NATIVE_STORAGE_EXHAUSTED, "pool-budget",
            "texture pools exceed the 256 MiB showcase pool budget", width, height);
    b->bytes += (size_t)bytes * count;
    return RMGUI_NATIVE_OK;
}

static rmgui_native_result_t native_pool_surface(native_pool_budget_t *b,
    int width, int height, size_t count)
{
    rmgui_native_result_t r = native_pool_charge(b, width, height, 4, count);
    if (r != RMGUI_NATIVE_OK) return r;
    rmgui_native_pool_t *tier = showcase_pool_tier(&b->pools, SHOWCASE_POOL_SURFACE, width, height);
    if (!tier)
        return native_pool_failure(b, RMGUI_NATIVE_STORAGE_EXHAUSTED, "pool-tiers",
            "surface inventory exceeds 64 exact-extent tiers", width, height);
    if (count > SIZE_MAX - tier->count)
        return native_pool_failure(b, RMGUI_NATIVE_STORAGE_EXHAUSTED, "pool-slots",
            "surface slot count overflows size_t", width, height);
    tier->count += count;
    return RMGUI_NATIVE_OK;
}

static rmgui_native_result_t native_pool_payload(native_pool_budget_t *b,
    const rmgui_draw_stream_t *stream, size_t offset, void *out, size_t bytes)
{
    if (offset > stream->payload_bytes || bytes > stream->payload_bytes - offset)
        return native_pool_failure(b, RMGUI_NATIVE_INVALID, "pool-scan",
            "effect payload is outside the sealed stream", 0, 0);
    memcpy(out, stream->payload + offset, bytes);
    return RMGUI_NATIVE_OK;
}

static void native_pool_scratch(native_pool_budget_t *b, int width, int height)
{
    if (width > b->scratch_width) b->scratch_width = width;
    if (height > b->scratch_height) b->scratch_height = height;
}

/* Keep the factor, apron and output mapping identical to native_blur.c. */
static rmgui_native_result_t native_pool_blur(native_pool_budget_t *b,
    int width, int height, float sigma)
{
    if (!isfinite(sigma) || sigma < 0 || sigma > 16384.0f)
        return native_pool_failure(b, RMGUI_NATIVE_REFUSED, "pool-scan",
            "blur sigma is outside native's 0..16384 range", width, height);
    unsigned factor = sigma <= 4 ? 1u : sigma <= 12 ? 2u : 4u;
    while (sigma / factor > 4 && factor < 16384u) factor *= 2;
    int pad = sigma > 0 ? (int)ceil(3.0 * (double)sigma) + 2 * (int)factor : 0;
    int64_t expanded_w = (int64_t)width + 2 * pad, expanded_h = (int64_t)height + 2 * pad;
    if (width <= 0 || height <= 0 || expanded_w > INT_MAX || expanded_h > INT_MAX)
        return native_pool_failure(b, RMGUI_NATIVE_STORAGE_EXHAUSTED, "pool-dimensions",
            "expanded blur extent overflows native surface dimensions", width, height);
    if (sigma > 0) native_pool_scratch(b, (int)expanded_w, (int)expanded_h);
    return native_pool_surface(b, width, height, 1);
}

static rmgui_native_result_t native_pool_explicit(native_pool_budget_t *b,
    const rmgui_draw_stream_t *stream, const rmgui_draw_command_t *cmd)
{
    rmgui_target_blit_args_t blit;
    rmgui_target_blur_args_t args;
    memcpy(&blit, cmd->data, sizeof blit);
    rmgui_native_result_t r = native_pool_payload(b, stream, blit.extra, &args, sizeof args);
    if (r != RMGUI_NATIVE_OK) return r;
    if (cmd->rect.w <= 0 || cmd->rect.h <= 0 || !blit.tint.a || args.mask.w <= 0 || args.mask.h <= 0)
        return RMGUI_NATIVE_OK;
    rmgui_rect_t clip = rmgui_rect_intersect(cmd->clip, args.mask);
    if (args.shape_resource != UINT32_MAX) clip = rmgui_rect_intersect(clip, args.shape_rect);
    clip = rmgui_rect_intersect(clip, (rmgui_rect_t){0, 0, stream->width, stream->height});
    rmgui_rect_t visible = rmgui_rect_intersect(cmd->rect, clip);
    if (visible.w <= 0 || visible.h <= 0) return RMGUI_NATIVE_OK;
    if (cmd->op == RMGUI_CMD_BACKDROP_BLUR) {
        /* Snapshot and reconstructed output coexist; both need an exact ROI slot. */
        r = native_pool_surface(b, blit.src.w, blit.src.h, 1);
        if (r != RMGUI_NATIVE_OK) return r;
    }
    return native_pool_blur(b, blit.src.w, blit.src.h, args.sigma);
}

static rmgui_native_result_t native_pool_minify(native_pool_budget_t *b,
    const rmgui_draw_stream_t *stream, const rmgui_draw_command_t *cmd)
{
    if (cmd->resource >= stream->resource_count)
        return native_pool_failure(b, RMGUI_NATIVE_INVALID, "pool-scan",
            "image source is outside the sealed resource table", 0, 0);
    const rmgui_draw_resource_t *source = &stream->resources[cmd->resource];
    if (source->kind != RMGUI_RESOURCE_SUBSTREAM && source->kind != RMGUI_RESOURCE_CAPTURE_RGBA)
        return RMGUI_NATIVE_OK;
    rmgui_target_blit_args_t blit;
    memcpy(&blit, cmd->data, sizeof blit);
    rmgui_rect_t clip = rmgui_rect_intersect(cmd->clip, cmd->rect);
    if (cmd->op == RMGUI_CMD_COMPOSITE) {
        rmgui_target_composite_args_t args;
        rmgui_native_result_t r = native_pool_payload(b, stream, blit.extra, &args, sizeof args);
        if (r != RMGUI_NATIVE_OK) return r;
        if (args.nearest) return RMGUI_NATIVE_OK;
        clip = rmgui_rect_intersect(clip, args.mask);
        if (args.shape_resource != UINT32_MAX) clip = rmgui_rect_intersect(clip, args.shape_rect);
    }
    if (cmd->op == RMGUI_CMD_BLIT_MASKED) {
        rmgui_target_mask_args_t args;
        rmgui_native_result_t r = native_pool_payload(b, stream, blit.extra, &args, sizeof args);
        if (r != RMGUI_NATIVE_OK) return r;
        clip = rmgui_rect_intersect(clip, args.mask);
    }
    clip = rmgui_rect_intersect(clip, (rmgui_rect_t){0, 0, stream->width, stream->height});
    if (clip.w <= 0 || clip.h <= 0) return RMGUI_NATIVE_OK;
    if (cmd->rect.w <= 0 || cmd->rect.h <= 0 || blit.src.w <= 0 || blit.src.h <= 0 ||
        ((int64_t)blit.src.w <= 2 * (int64_t)cmd->rect.w &&
         (int64_t)blit.src.h <= 2 * (int64_t)cmd->rect.h)) return RMGUI_NATIVE_OK;
    int width = blit.src.w, height = blit.src.h;
    native_pool_scratch(b, width, height);
    for (unsigned level = 0; level < 24 && ((int64_t)width > 2 * (int64_t)cmd->rect.w ||
        (int64_t)height > 2 * (int64_t)cmd->rect.h); ++level) {
        if ((int64_t)width > 2 * (int64_t)cmd->rect.w) width /= 2;
        if ((int64_t)height > 2 * (int64_t)cmd->rect.h) height /= 2;
    }
    return native_pool_surface(b, width, height, 1);
}

static rmgui_native_result_t native_pool_walk(native_pool_budget_t *b,
    const rmgui_draw_stream_t *stream, unsigned depth)
{
    if (!stream || depth == RMGUI_TARGET_LAYER_DEPTH_MAX)
        return native_pool_failure(b, RMGUI_NATIVE_STORAGE_EXHAUSTED, "pool-depth",
            "effect tree exceeds 32 isolated scopes", 0, 0);
    for (size_t i = 0; i < stream->command_count; ++i) {
        const rmgui_draw_command_t *cmd = &stream->commands[i];
        b->run->verdict.opcode = cmd->op;
        b->run->verdict.command_index = i;
        rmgui_native_result_t r = RMGUI_NATIVE_OK;
        if (!depth && !b->ordered_root &&
            (cmd->op == RMGUI_CMD_CAPTURE || cmd->op == RMGUI_CMD_BACKDROP_BLUR)) {
            r = native_pool_surface(b, stream->width, stream->height, 1);
            if (r != RMGUI_NATIVE_OK) return r;
            b->ordered_root = 1;
        }
        switch (cmd->op) {
        case RMGUI_CMD_LAYER_SHADOW: {
            rmgui_target_array_args_t array;
            rmgui_target_layer_shadow_args_t args;
            memcpy(&array, cmd->data, sizeof array);
            r = native_pool_payload(b, stream, array.offset, &args, sizeof args);
            if (r == RMGUI_NATIVE_OK && args.transform.opacity && args.shadow.color.a) {
                int64_t width = (int64_t)cmd->rect.w + 6*(int64_t)args.shadow.blur_px;
                int64_t height = (int64_t)cmd->rect.h + 6*(int64_t)args.shadow.blur_px;
                if (width > INT_MAX || height > INT_MAX)
                    r = native_pool_failure(b, RMGUI_NATIVE_STORAGE_EXHAUSTED, "pool-dimensions",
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
        if (r != RMGUI_NATIVE_OK) return r;
    }
    for (size_t i = 0; i < stream->resource_count; ++i)
        if (stream->resources[i].kind == RMGUI_RESOURCE_SUBSTREAM) {
            rmgui_native_result_t r = native_pool_walk(b, stream->resources[i].borrowed, depth + 1);
            if (r != RMGUI_NATIVE_OK) return r;
        }
    return RMGUI_NATIVE_OK;
}

static rmgui_native_result_t native_pool_storage(const bench_scene_t *scene,
    rmgui_native_storage_desc_t *storage, native_run_t *run)
{
    static native_pool_budget_t budget;
    budget = (native_pool_budget_t){.run = run};
    run->stage = "pool-probe";
    run->verdict = (rmgui_native_status_t){.opcode = RMGUI_CMD_COUNT, .command_index = SIZE_MAX};
    run->verdict_valid = 1;
    const char *refused = NULL;
    show_native_mode(1);
    const char *linear = getenv("RMGUI_BENCH_LINEAR_GLYPH_PROBE");
    run->glyph_probes = (rmgui__target_glyph_probes_t){.linear = linear && !strcmp(linear, "1")};
    rmgui__target_glyph_probes_t *previous = rmgui__target_glyph_probe_scope(&run->glyph_probes);
    rmgui_draw_stream_t *stream = record_frame(scene,
        (rmgui_rect_t){0, 0, scene->width, scene->height}, &refused);
    rmgui__target_glyph_probe_scope(previous);
    show_native_mode(0);
    if (!stream)
        return native_pool_failure(&budget, RMGUI_NATIVE_REFUSED, "pool-probe",
            refused ? refused : "scene recording failed", 0, 0);
    rmgui_native_result_t r = RMGUI_NATIVE_OK;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &budget.max_texture);
    if (!showcase_pools_require(&budget.pools, stream, NULL, 0, scene->width, scene->height))
        r = native_pool_failure(&budget, RMGUI_NATIVE_STORAGE_EXHAUSTED, "pool-probe",
            "native pool probe exceeds the bounded tier or source inventory", 0, 0);
    else {
        r = native_pool_charge(&budget, budget.pools.root_width, budget.pools.root_height, 4, 2);
        for (int c = 0; r == RMGUI_NATIVE_OK && c < SHOWCASE_POOL_CLASSES; ++c)
            for (size_t i = 0; r == RMGUI_NATIVE_OK && i < budget.pools.count[c]; ++i) {
                const rmgui_native_pool_t *tier = &budget.pools.tiers[c][i];
                r = native_pool_charge(&budget, tier->width, tier->height,
                    c == SHOWCASE_POOL_MASK ? 1 : 4, tier->count);
            }
        if (r == RMGUI_NATIVE_OK) r = native_pool_walk(&budget, stream, 0);
        if (r == RMGUI_NATIVE_OK && budget.scratch_width) {
            run->verdict.opcode = RMGUI_CMD_COUNT;
            run->verdict.command_index = SIZE_MAX;
            r = native_pool_surface(&budget, budget.scratch_width, budget.scratch_height, 2);
        }
    }
    rmgui_target_discard(stream);
    if (r == RMGUI_NATIVE_OK) {
        *storage = result.desc;
        storage->instances = INSTANCE_BUDGET;
        showcase_pools_describe(&budget.pools, storage);
        if (scene->kind == KIND_SYNTHETIC && scene->index >= GUI_ANIM_400) {
            size_t slots = 0;
            for (size_t i = 0; i < storage->surface_pool_count; ++i)
                slots += storage->surface_pools[i].count;
            size_t layers = result.info.ops[RMGUI_CMD_LAYER] + 2 * result.info.ops[RMGUI_CMD_LAYER_SHADOW];
            storage->retained_surface_slots = slots < layers ? slots : layers;
        }
        run->verdict_valid = 0;
        run->stage = "create";
    }
    return r;
}

static void native_batch_profile(const bench_scene_t *, gpu_t *, rmgui_native_t *);
static void measure_retained(const bench_scene_t *, gpu_t *, rmgui_native_t *, int, int);
static void bench_hotspot(const char *, int *, int *);
typedef struct {
    size_t quad_bbox_pixels, dependency_pass_pixels;
    uint64_t gaussian_sample_requests;
} native_draw_area_t;
static uint64_t gaussian_sample_requests(const rmgui__native_writer_t *);
static native_draw_area_t native_draw_area(const rmgui_native_t *native);

static void measure_native(const bench_scene_t *s, int frames, int warmup)
{
    gpu_t gpu = {0};
    rmgui_native_t *native = NULL;
    native_run_t *run = retained_profile_only ? &evidence_run : &result.native;
    rmgui_native_storage_desc_t storage = {0};
    rmgui_native_result_t r = native_pool_storage(s, &storage, run);
    if (retained_profile_only) {
        storage.resources += 128;
        storage.glyphs += 128;
    }
    if (r == RMGUI_NATIVE_OK) r = gpu_open(&gpu, s->width, s->height, &storage);
    size_t layer_passes = result.info.ops[RMGUI_CMD_LAYER] +
        result.info.ops[RMGUI_CMD_LAYER_SHADOW] + 1;
    rmgui_native_desc_t desc = {.storage = storage,
        .vertices = INSTANCE_BUDGET, .indices = 3 * INSTANCE_BUDGET,
        .parameters = INSTANCE_BUDGET, .runs = INSTANCE_BUDGET,
        .passes = layer_passes > 1024 ? layer_passes : 1024,
        .dependencies = layer_passes > 1024 ? layer_passes : 1024};
    desc.storage.readback = bench_readback;
    if (r == RMGUI_NATIVE_OK) r = rmgui_native_create(&native, &desc);
    if (retained_profile_only) {
        FATAL(r == RMGUI_NATIVE_OK);
        measure_retained(s, &gpu, native, frames, warmup);
        rmgui_native_release(native); gpu_close(&gpu);
        if (mesh_scene(s)) rmgui_showcase_mesh_presenter(0);
        return;
    }
    if (native_profile_only) {
        batch_native = native;
        for (int i = 0; r == RMGUI_NATIVE_OK && i < warmup + 1; ++i) {
            frame_times_t times = {0};
            rmgui_native_stats_t counters = {0};
            r = native_frame(s, &gpu, native, 0, NULL, &times, &counters, -1);
        }
        if (r == RMGUI_NATIVE_OK) native_batch_profile(s, &gpu, native);
        else ++batch_diagnostic_failures;
        batch_native = NULL;
        rmgui_native_release(native); gpu_close(&gpu);
        if (mesh_scene(s)) rmgui_showcase_mesh_presenter(0);
        return;
    }
    for (int i = 0; r == RMGUI_NATIVE_OK && i < warmup + frames + 2 + changed_frames; ++i) {
        changed_frame_phase=i&1;
        int verify = i >= warmup + frames + 1;
        if (verify) {
            scene_step(s);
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
        int probe_frame = !verify && i > warmup ? i - warmup - 1 : -1;
        r = native_frame(s, &gpu, native, verify, NULL, &t, &c, probe_frame);
        if (r != RMGUI_NATIVE_OK) break;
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
            run->output_hash = output_hash(readback_pixels, (size_t)s->width * s->height * 4);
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
        STEADY_MAX(max_instances, c.instances);
        STEADY_MAX(max_triangles, c.triangles);
        size_t vertices=c.retained_geometry_hits ? 0 :
            native->writer.vertex_count * sizeof *native->writer.vertices;
        size_t total=c.staging_upload_bytes + c.instance_upload_bytes + c.index_upload_bytes;
        FATAL(vertices<=c.staging_upload_bytes);
        STEADY_MAX(max_vertex_upload_bytes, vertices);
        STEADY_MAX(max_non_vertex_upload_bytes, total-vertices);
        STEADY_MAX(max_buffer_upload_bytes, total);
        STEADY_MAX(max_copied_pixels, c.copied_pixels);
        STEADY_MAX(max_blur_working_pixels, c.blur_working_pixels);
        STEADY_MAX(max_blur_taps, c.blur_taps);
        native_draw_area_t area = native_draw_area(native);
        STEADY_MAX(max_quad_bbox_pixels, area.quad_bbox_pixels);
        STEADY_MAX(max_dependency_pass_pixels, area.dependency_pass_pixels);
        STEADY_MAX(max_gaussian_sample_requests, area.gaussian_sample_requests);
#undef STEADY_MAX
        if (t.instructions) add(&run->instructions, (double)t.instructions);
        add(&run->record, t.record); add(&run->prepare, t.prepare);
        add(&run->consume, t.consume); add(&run->total, t.total);
        add(&run->mesh_prepare, run->mesh_steady.prepare_ms);
        add(&run->mesh_submit, run->mesh_steady.draw_submit_ms);
        add(&run->wait_sync, t.total - t.record - t.prepare - t.consume);
        if (t.gpu >= 0) add(&run->gpu, t.gpu);
    }
    if (r == RMGUI_NATIVE_OK && run->checked && run->check.pass && !run->cpu_fallbacks_observed &&
        run->comparison_class == NATIVE_CLASS_COUNT && run->aggregate.translucent_overdraw_depth >= 64)
        native_check_overdraw_control(s, &gpu, native);
    run->status = r == RMGUI_NATIVE_REFUSED ? "REFUSED" :
        r == RMGUI_NATIVE_STORAGE_EXHAUSTED || r == RMGUI_NATIVE_ATLAS_FULL ||
        r == RMGUI_NATIVE_GLYPH_TOO_LARGE ? "CAPACITY" :
        r != RMGUI_NATIVE_OK ? "ERROR" :
        !run->checked || !run->check.pass || run->cpu_fallbacks_observed ||
        run->mesh_cpu_rasterizations || (mesh_scene(s) && (!run->mesh_checked || !run->mesh_pass)) ||
        (run->overdraw_control.attempted && !run->overdraw_control.pass) ? "FAIL" : "PASS";
    if (r == RMGUI_NATIVE_OK) run->stage =
        run->overdraw_control.attempted && !run->overdraw_control.pass ? "overdraw-control" : "complete";
    printf("NATIVE scene=%s native: %s", s->name, run->status);
    if (run->verdict_valid && r != RMGUI_NATIVE_OK)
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
    show_native_mode(1);
    rmgui_draw_stream_t *st = record_frame(s, (rmgui_rect_t){0, 0, s->width, s->height}, &refused);
    show_native_mode(0);
    if (!st) {
        result.status = "REFUSED"; result.refused_stage = "record"; result.refused_op = refused;
        return 1;
    }
    result.info = (stream_info_t){.width = 1, .height = 1};
    stream_info(st, &result.info, 0);
    rmgui_target_discard(st);
    rmgui_native_storage_desc_t *d = &result.desc;
    /* Every stream resource (glyphs included) takes a bind-table entry and
     * an upload record, so resources covers the recursive total. */
    *d = (rmgui_native_storage_desc_t){.instances = result.info.instances + 64,
        .resources = result.info.resources + 4, .glyphs = result.info.glyphs + 16,
        .image_resources = result.info.images + 1,
        .atlas_width = 2048, .atlas_height = 2048,
        .resource_width = result.info.width, .resource_height = result.info.height};
    /* Probe estimates are conservative; only a real prepare reaching this
     * budget is classified as an instance-capacity refusal. */
    if (d->instances > INSTANCE_BUDGET) d->instances = INSTANCE_BUDGET;
    d->upload_bytes = result.info.uploads + upload_size(2048, 2048, 1) +
        d->instances * sizeof(rmgui__native_instance_t);
    printf("STREAM scene=%s commands=%zu resources=%zu glyph_resources=%zu image_resources=%zu "
        "placements=%zu instances_estimate=%zu\n", s->name, result.info.commands, result.info.resources,
        result.info.glyphs, result.info.images, result.info.placements, result.info.instances);
    return 0;
}


static void measure_cpu(const bench_scene_t *s, gpu_t *gpu, int frames, int warmup)
{
    for (int i = 0; i < warmup + frames + 1; ++i) {
        int verify = i == warmup + frames; /* extra verified frame, not measured */
        int count_work = !thread_probe.enabled && i >= warmup && !verify;
        uint64_t instructions = 0;
        if (count_work) cpu_work_begin();
        double t0 = now_ms(), upload, draw, gpu_ms;
        scene_step(s);
        const rmgui_fb_t *fb = cpu_paint(s);
        double t1 = now_ms();
        present_cpu(gpu, fb, (rmgui_rect_t){0, 0, s->width, s->height}, verify ? readback_pixels : NULL,
            &upload, &draw, &gpu_ms, count_work ? &instructions : NULL);
        double t2 = now_ms();
        if (verify) compare_frame(&result.a_check, fb->pixels, readback_pixels, s->width, s->height);
        if (i < warmup || verify) continue;
        if (instructions) add(&result.a_instructions, (double)instructions);
        add(&result.a_total, t2 - t0); add(&result.a_raster, t1 - t0);
        add(&result.a_upload, upload); add(&result.a_draw, draw);
        if (gpu_ms >= 0) add(&result.a_gpu, gpu_ms);
    }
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
    if (strcmp(rmgui_showcase_page_label(g.page), "Desktop Environment") == 0)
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

static double snapshot_output(gpu_t *gpu, GLuint fbo, sg_image source, sg_image destination)
{
    double start = now_ms();
    sg_gl_image_info src = sg_gl_query_image_info(source), dst = sg_gl_query_image_info(destination);
    FATAL(source.id != destination.id);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, gpu->fbo);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
        src.tex[src.active_slot], 0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
        dst.tex[dst.active_slot], 0);
    FATAL(glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    FATAL(glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(0, 0, gpu->width, gpu->height, 0, 0, gpu->width, gpu->height,
        GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glFinish();
    FATAL(glGetError() == GL_NO_ERROR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    sg_reset_state_cache();
    return now_ms() - start;
}

static size_t different_pixels(const unsigned char *a, const unsigned char *b, size_t pixels)
{
    size_t different = 0;
    for (size_t i = 0; i < pixels; ++i) different += memcmp(a + 4 * i, b + 4 * i, 4) != 0;
    return different;
}

static void read_output(gpu_t *gpu)
{
    sg_gl_image_info image = sg_gl_query_image_info(gpu->out_r);
    glBindFramebuffer(GL_FRAMEBUFFER, gpu->fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
        image.tex[image.active_slot], 0);
    FATAL(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, gpu->width, gpu->height, GL_RGBA, GL_UNSIGNED_BYTE, readback_pixels);
    FATAL(glGetError() == GL_NO_ERROR);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    sg_reset_state_cache();
}

static rmgui_rect_t retained_step(const bench_scene_t *s, int which, int live, int isolate,
    retained_input_t *input)
{
    if (mesh_scene(s)) rmgui_showcase_mesh_presenter(!isolate);
    show_native_mode(1);
    rmgui_showcase_record_presenter(&big.stream);
    FATAL(rmgui_showcase_frame() == 0);
    (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
    if (live) scene_step(s);
    else damage_action(which == 0 ? DAMAGE_CARET : DAMAGE_SCROLL);
    FATAL(rmgui_showcase_frame() == 0);
    int x = 0, y = 0, w = 0, h = 0;
    (void)rmgui_showcase_damage(&x, &y, &w, &h);
    if (input && !live && !mesh_scene(s) && !rmgui_showcase_mesh_item_count()) {
        const rmgui_rect_t *regions;
        input->region_count = show_damage_regions((rmgui_rect_t){x, y, w, h}, &regions);
        FATAL(input->region_count <= 8);
        if (input->region_count)
            memcpy(input->regions, regions, input->region_count * sizeof *regions);
    }
    rmgui_showcase_record_presenter(NULL);
    show_native_mode(0);
    return (rmgui_rect_t){x, y, w, h};
}

static void pixel_bounds_add(rmgui_rect_t *bounds, int x, int y)
{
    if (bounds->w <= 0) { *bounds = (rmgui_rect_t){x, y, 1, 1}; return; }
    int right = bounds->x + bounds->w, bottom = bounds->y + bounds->h;
    if (x >= right) right = x + 1;
    if (y >= bottom) bottom = y + 1;
    if (x < bounds->x) bounds->x = x;
    if (y < bounds->y) bounds->y = y;
    bounds->w = right - bounds->x; bounds->h = bottom - bounds->y;
}

static const char *const PRIMARY_DAMAGE_NAMES[] = {
    "tray-hover", "start-hover", "bell-badge-corner", "window-exposure", "animated-hover"
};

static int primary_damage_case(const bench_scene_t *s)
{
    for (int i = 0; i < 5; ++i) {
        char suffix[64];
        snprintf(suffix, sizeof suffix, "-damage-%s@", PRIMARY_DAMAGE_NAMES[i]);
        if (strstr(s->name, suffix)) return i;
    }
    return -1;
}

static void primary_damage_action(const bench_scene_t *s, int which, int phase, int x, int y)
{
    if (which == 3)
        rmgui_showcase_pointer_move(x + phase * 4 * s->scale, y + phase * 2 * s->scale);
    else if (phase) rmgui_showcase_pointer_move(x, y);
    else rmgui_showcase_pointer_leave();
    /* Only the legacy globe uses taskbar elapsed time; period-shell mesh poses
     * are intentionally static. Leave samples pose zero; windows never step. */
    if (phase && which == 4)
        (void)rmgui_showcase_advance(100);
}

/* Real record-presenter damage from actual input, without excluding mesh
 * items, replaying events or changing full-damage policy. native_frame unions
 * the native mesh host's old/new tile bounds before preparing the same frame.
 * Full damage is a legitimate pre-cutover baseline, not an oracle exemption. */
static rmgui_rect_t primary_damage_step(const bench_scene_t *s, int which, int phase,
    int x, int y)
{
    show_native_mode(1);
    rmgui_showcase_mesh_presenter(1);
    rmgui_showcase_record_presenter(&big.stream);
    FATAL(rmgui_showcase_frame() == 0);
    (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
    primary_damage_action(s, which, phase, x, y);
    FATAL(rmgui_showcase_frame() == 0);
    rmgui_rect_t damage = {0};
    (void)rmgui_showcase_damage(&damage.x, &damage.y, &damage.w, &damage.h);
    rmgui_showcase_record_presenter(NULL);
    show_native_mode(0);
    return damage;
}

static void measure_retained(const bench_scene_t *s, gpu_t *gpu, rmgui_native_t *native,
    int frames, int warmup)
{
    int live = strstr(s->name, "-drag-live@") || strstr(s->name, "-resize-live@");
    int selected = primary_damage_case(s);
    int legacy = selected == 4 || strstr(s->name, "Desktop-Environment@");
    int primary = selected >= 0 || legacy || strstr(s->name, "Desktop-Environment-experience-rest@");
    if (strstr(s->name, "Desktop-Environment") && !live && !primary) return;
    const char *page = rmgui_showcase_page_label(s->index);
    if (!live && !primary && strcmp(page, "TEXT_FIELD") && strcmp(page, "SCROLL") && strcmp(page, "LAYOUT")) return;
    size_t pixels = (size_t)s->width * s->height, bytes = pixels * 4;
    unsigned char *previous = malloc(bytes), *partial = malloc(bytes), *full = malloc(bytes);
    FATAL(previous && partial && full);
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    sg_view initial = sg_make_view(&(sg_view_desc){.texture.image = gpu->out_a});
    FATAL(fbo && sg_query_view_state(initial) == SG_RESOURCESTATE_VALID);
    retained_measurement = 1;
    int first = primary ? selected >= 0 ? selected : legacy ? 4 : 0 : live ? 2 : 0;
    int end = primary ? selected >= 0 ? selected + 1 : legacy ? 5 : 4 : live ? 3 : 2;
    for (int which = first; which < end; ++which) {
        retained_run_t *d = &result.retained[result.retained_count++];
        d->attempted = 1;
        d->name = primary ? PRIMARY_DAMAGE_NAMES[which] :
            live ? strstr(s->name, "-drag-live@") ? "live_drag" : "live_resize" :
            which == 0 ? "caret_blink" : "scroll";
        d->pass = 1;
        d->api_only = live;
        d->production_native = primary;
        d->mesh_damage_excluded = live && mesh_scene(s);
        int x = 0, y = 0;
        if (primary) {
            rmgui_showcase_pointer_leave();
            rmgui_showcase_mesh_presenter(1);
            FATAL(rmgui_showcase_frame() == 0);
            if (which == 3) {
                bench_hotspot("desk-title-volume", &x, &y);
                rmgui_showcase_pointer_move(x, y);
                rmgui_showcase_pointer_button(x, y, 1);
            } else {
                int icon = which == 0 ? 1 : which == 2 ? 2 : 0, found = 0;
                for (int j = 0; j < rmgui_showcase_mesh_item_count(); ++j) {
                    rmgui_showcase_mesh_item_t item;
                    FATAL(rmgui_showcase_mesh_item(j, &item) == 0);
                    if (item.icon != icon) continue;
                    x = item.rect.x + (which == 2 ? item.rect.w - 2 * s->scale : item.rect.w / 2);
                    y = item.rect.y + (which == 2 ? 2 * s->scale : item.rect.h / 2);
                    FATAL(which != 2 || item.notification_count > 0);
                    found = 1; break;
                }
                FATAL(found);
            }
        }
        if (!live && !primary && which == 0 && (strcmp(page, "TEXT_FIELD") || focused_node() < 0)) {
            d->reason = "no focused entry"; continue;
        }
        if (!live && !primary && which == 1 && !find_scroll()) { d->reason = "no scroll hotspot"; continue; }
        FATAL(rmgui_showcase_frame() == 0);
        (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
        frame_times_t t = {0};
        rmgui_native_stats_t c = {0};
        if (live) d->production_damage = retained_step(s, which, live, 0, NULL);
        if (primary)
            printf("NATIVE_RETAINED_BASELINE scene=%s case=%s input_kind=%d input_trail_count=%d\n",
                s->name, d->name, (int)g.input.kind, g.input.trail_count);
        FATAL(native_frame(s, gpu, native, 1, NULL, &t, &c, -1) == RMGUI_NATIVE_OK);
        d->verification_readbacks = 1;
        int samples = primary ? 2 : frames < 3 ? frames : 3, skipped = primary ? 1 : warmup ? 1 : 0;
        for (int i = 0; i < samples + skipped; ++i) {
            memcpy(previous, readback_pixels, bytes);
            double copy_ms = snapshot_output(gpu, fbo, gpu->out_r, gpu->out_a);
            retained_input_t input = {.initial = gpu->out_a, .initial_view = initial,
                .mesh_union = primary, .production_native = primary};
            rmgui_rect_t damage = primary ?
                primary_damage_step(s, which, !(i & 1), x, y) :
                retained_step(s, which, live, live, &input);
            if (!live) d->production_damage = damage;
            if (!primary && (damage.w <= 0 || damage.h <= 0)) {
                d->reason = "action produced no damage"; break;
            }
            if (!primary && (size_t)damage.w * damage.h >= pixels) {
                d->reason = "showcase repaints the whole sheet"; break;
            }
            d->applicable = 1;
            d->damage = damage;
            const rmgui_fb_t *cpu = cpu_paint(s);
            memcpy(reference_pixels, cpu->pixels, bytes);
            if (mesh_scene(s)) mesh_oracle(s);
            input.damage = damage;
            retained_input = &input;
            int query = pipeline_stats.handle && i >= skipped;
            if (query) pipeline_stats.begin(pipeline_stats.handle);
            rmgui_native_result_t r = native_frame(s, gpu, native, 0, NULL, &t, &c,
                thread_probe.enabled ? -1 : i - skipped);
            if (query) pipeline_stats_finish();
            retained_input = NULL;
            if (r != RMGUI_NATIVE_OK) { d->pass = 0; d->reason = result_name(r); break; }
            damage = input.damage;
            d->damage = damage;
            if (primary && which == 4 && !(i & 1) &&
                (input.mesh_damage.w <= 0 || input.mesh_damage.h <= 0)) {
                d->pass = 0; d->reason = "animated legacy globe produced no native mesh damage";
            }
            read_output(gpu);
            memcpy(partial, readback_pixels, bytes);
            d->counters = c;
            d->region_count = input.region_count;
            if (input.region_count)
                memcpy(d->regions, input.regions, input.region_count * sizeof *input.regions);
            d->gaussian_requests = gaussian_sample_requests(&native->writer);
            d->root_pixels = 0;
            for (size_t p = 0; p < native->writer.pass_count; ++p) {
                const rmgui__native_pass_t *pass = &native->writer.passes[p];
                if (pass->kind == RMGUI_NATIVE_PASS_UI)
                    d->root_pixels += pass->target == RMGUI_GPU_SLOT_INVALID ? c.damage_pixels :
                        (size_t)pass->region.w * pass->region.h;
            }
            if (i >= skipped) {
                add(&d->total, t.total); add(&d->prepare, t.prepare); add(&d->consume, t.consume);
                if (t.gpu >= 0) add(&d->gpu, t.gpu);
                add(&d->snapshot, copy_ms); add(&d->area, (double)c.damage_pixels);
                if (t.instructions) add(&d->instructions, (double)t.instructions);
                if (query && t.gpu >= 0) {
                    add(&d->vertex_invocations, (double)pipeline_stats_counter(pipeline_stats.vertex));
                    add(&d->fragment_invocations, (double)pipeline_stats_counter(pipeline_stats.fragment));
                }
            }
            FATAL(native_frame(s, gpu, native, 1, NULL, &t, &c, -1) == RMGUI_NATIVE_OK);
            memcpy(full, readback_pixels, bytes);
            size_t differing = 0, outside = 0, unchanged = 0;
            rmgui_rect_t differing_bounds = {0}, outside_bounds = {0};
            for (int y = 0; y < s->height; ++y) for (int x = 0; x < s->width; ++x) {
                size_t at = ((size_t)(s->height - 1 - y) * s->width + x) * 4;
                int differs = memcmp(partial + at, full + at, 4) != 0;
                differing += differs;
                if (differs) pixel_bounds_add(&differing_bounds, x, y);
                int inside = x >= damage.x && y >= damage.y && x < damage.x + damage.w && y < damage.y + damage.h;
                if (inside && input.region_count) {
                    inside = 0;
                    for (size_t j = 0; j < input.region_count; ++j) {
                        rmgui_rect_t rect = input.regions[j];
                        if (x >= rect.x && y >= rect.y && x < rect.x + rect.w && y < rect.y + rect.h) {
                            inside = 1; break;
                        }
                    }
                }
                if (!inside) {
                    outside += differs;
                    if (differs) pixel_bounds_add(&outside_bounds, x, y);
                    unchanged += memcmp(partial + at, previous + at, 4) != 0;
                }
            }
            if (differing > d->differing) d->differing = differing;
            if (outside > d->outside_differing) d->outside_differing = outside;
            if (unchanged > d->outside_changed) d->outside_changed = unchanged;
            d->changed_pixels = different_pixels(previous, full, pixels);
            d->partial_hash = output_hash(partial, bytes);
            d->full_hash = output_hash(full, bytes);
            d->previous_hash = output_hash(previous, bytes);
            d->snapshot_pixels = pixels;
            for (int y = 0; y < s->height; ++y)
                memcpy(readback_scratch + (size_t)y * s->width * 4,
                    partial + (size_t)(s->height - 1 - y) * s->width * 4, (size_t)s->width * 4);
            (void)native_bench_compare(result.info.ops, RMGUI_CMD_COUNT, &evidence_run.aggregate,
                (native_image){reference_pixels, s->width, s->height, (size_t)s->width * 4},
                (native_image){readback_scratch, s->width, s->height, (size_t)s->width * 4}, &d->cpu_check);
            d->cpu_checked = 1;
            d->pass &= !differing && !outside && !unchanged && d->cpu_check.pass;
            if (primary) {
                int at = d->transition_count++;
                FATAL(at < 3);
                d->transitions[at].entering = !(i & 1);
                d->transitions[at].production = d->production_damage;
                d->transitions[at].retained = (size_t)damage.w * damage.h < pixels;
                d->transitions[at].mesh = input.mesh_damage;
                d->transitions[at].damage = damage;
                d->transitions[at].partial_hash = d->partial_hash;
                d->transitions[at].full_hash = d->full_hash;
                d->transitions[at].previous_hash = d->previous_hash;
                d->transitions[at].differing_bounds = differing_bounds;
                d->transitions[at].outside_bounds = outside_bounds;
                if (outside) {
                    const rmgui_layout_snapshot_t *layout = rmgui_layout_snapshot(&g.kernel);
                    for (size_t node = 0; layout && node < layout->node_count; ++node) {
                        rmgui_rect_t overlap = rmgui_rect_intersect(outside_bounds, layout->nodes[node].rect);
                        if (g.roles[node].role != ROLE_STATUS || overlap.w <= 0 || overlap.h <= 0) continue;
                        rmgui_rect_t status = layout->nodes[node].rect;
                        printf("NATIVE_RETAINED_ATTRIBUTION scene=%s step=%d role=STATUS "
                            "status_rect=%d,%d,%d,%d outside_bounds=%d,%d,%d,%d "
                            "input_kind=%d input_trail_count=%d\n", s->name, i,
                            status.x, status.y, status.w, status.h,
                            outside_bounds.x, outside_bounds.y, outside_bounds.w, outside_bounds.h,
                            (int)g.input.kind, g.input.trail_count);
                    }
                }
                d->transitions[at].differing = differing;
                d->transitions[at].outside_differing = outside;
                d->transitions[at].outside_changed = unchanged;
                d->transitions[at].changed = d->changed_pixels;
                d->pass &= d->changed_pixels > 0;
            }
            if (i == samples + skipped - 1) {
                (void)snapshot_output(gpu, fbo, gpu->out_a, gpu->out_r);
                input.damage = (rmgui_rect_t){0, 0, 1, 1};
                input.mesh_union = 0;
                input.region_count = 0;
                retained_input = &input;
                r = native_frame(s, gpu, native, 1, NULL, &t, &c, -1);
                retained_input = NULL;
                d->negative_differing = r == RMGUI_NATIVE_OK ?
                    different_pixels(readback_pixels, full, pixels) : 0;
                d->negative_detected = d->negative_differing > 0;
                d->pass &= d->negative_detected && d->changed_pixels > 0;
            }
            memcpy(readback_pixels, full, bytes);
            d->verification_readbacks += 2 + (i == samples + skipped - 1);
        }
        printf("NATIVE_RETAINED %s scene=%s case=%s applicable=%d rect=%d,%d,%d,%d "
            "differing=%zu outside_differing=%zu outside_changed=%zu changed=%zu "
            "negative_differing=%zu partial=%016llx full=%016llx reason=%s\n",
            !d->applicable ? "SKIP" : d->pass ? "PASS" : "FAIL", s->name, d->name, d->applicable,
            d->damage.x, d->damage.y, d->damage.w, d->damage.h, d->differing, d->outside_differing,
            d->outside_changed, d->changed_pixels, d->negative_differing,
            (unsigned long long)d->partial_hash, (unsigned long long)d->full_hash, d->reason ? d->reason : "-");
        if (primary && which == 3) {
            primary_damage_action(s, which, 0, x, y);
            rmgui_showcase_pointer_button(x, y, 0);
        }
        if (primary) {
            rmgui_showcase_pointer_leave();
            FATAL(rmgui_showcase_frame() == 0);
        }
    }
    retained_measurement = 0;
    sg_destroy_view(initial);
    glDeleteFramebuffers(1, &fbo);
    free(full); free(partial); free(previous);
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
    present_cpu(gpu, fb, (rmgui_rect_t){0, 0, s->width, s->height}, NULL,
        &ignored_upload, &ignored_draw, &ignored_gpu, NULL);
    for (int i = 0; i < warmup + frames + 1; ++i) {
        double t0 = now_ms(), upload, draw, gpu_ms;
        rmgui_rect_t dirty = showcase_step(which);
        double t_step = now_ms();
        fb = rmgui_showcase_framebuffer();
        int last = i == warmup + frames; /* extra verified frame, not timed */
        present_cpu(gpu, fb, dirty, last ? readback_pixels : NULL, &upload, &draw, &gpu_ms, NULL);
        double t1 = now_ms();
        if (last) compare_frame(&d->cpu_check, fb->pixels, readback_pixels, s->width, s->height);
        if (i < warmup || last) continue;
        add(&d->cpu_total, t1 - t0);
        add(&d->cpu_step, t_step - t0);
        if (gpu_ms >= 0) add(&d->cpu_gpu, gpu_ms);
        add(&d->area, (double)dirty.w * dirty.h);
        if (dirty.w <= 0 || dirty.h <= 0) ++d->empty_frames;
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

static void thread_probe_json_u64(const char *key, uint64_t before, uint64_t after, int error)
{
    fprintf(json, ",\"%s\":", key);
    if (error) fputs("null", json);
    else fprintf(json, "%" PRIu64, after - before);
}

static void thread_probe_json_sample(const char *scene, int index, int errors[7])
{
    const thread_probe_sample_t *sample = &thread_probe.samples[index];
    const thread_probe_edge_t *a = &sample->before, *b = &sample->after;
    errors[0] = a->wall_error ? a->wall_error : b->wall_error;
    errors[1] = a->cpu_error ? a->cpu_error : b->cpu_error;
    errors[2] = a->usage_error ? a->usage_error : b->usage_error;
    errors[3] = a->cpu_id_error;
    errors[4] = b->cpu_id_error;
    errors[5] = a->sched_error ? a->sched_error : b->sched_error;
    errors[6] = a->perf_error ? a->perf_error : b->perf_error;
    double wall_ms = thread_probe_elapsed_ms(a->wall, b->wall);
    double cpu_ms = thread_probe_elapsed_ms(a->cpu, b->cpu);
    if (!errors[0] && wall_ms < 0) errors[0] = ERANGE;
    if (!errors[1] && cpu_ms < 0) errors[1] = ERANGE;
    if (!errors[2] && (b->usage.ru_nvcsw < a->usage.ru_nvcsw ||
        b->usage.ru_nivcsw < a->usage.ru_nivcsw || b->usage.ru_minflt < a->usage.ru_minflt ||
        b->usage.ru_majflt < a->usage.ru_majflt)) errors[2] = ERANGE;
    if (!errors[5] && (b->oncpu_ns < a->oncpu_ns || b->run_delay_ns < a->run_delay_ns ||
        b->slices < a->slices)) errors[5] = ERANGE;
    if (!errors[6])
        for (int i = 1; i < 5; ++i)
            if (b->perf[i] < a->perf[i]) errors[6] = ERANGE;
    uint64_t enabled = b->perf[1] - a->perf[1], running = b->perf[2] - a->perf[2];
    if (!errors[6] && running > enabled) errors[6] = ERANGE;
    fputs("{\"scene\":", json); json_string(scene);
    fprintf(json, ",\"schema\":2,\"frame\":%d,\"phase\":\"%s\",\"phase_complete\":%s,\"wall_ms\":",
        index / THREAD_PROBE_PHASE_COUNT, thread_probe_phase_names[index % THREAD_PROBE_PHASE_COUNT],
        sample->complete ? "true" : "false");
    if (errors[0]) fputs("null", json); else fprintf(json, "%.9f", wall_ms);
    fputs(",\"cpu_ms\":", json);
    if (errors[1]) fputs("null", json); else fprintf(json, "%.9f", cpu_ms);
    fprintf(json, ",\"wall_error\":%d,\"cpu_error\":%d,\"rusage_error\":%d",
        errors[0], errors[1], errors[2]);
    thread_probe_json_u64("nvcsw", (uint64_t)a->usage.ru_nvcsw, (uint64_t)b->usage.ru_nvcsw, errors[2]);
    thread_probe_json_u64("nivcsw", (uint64_t)a->usage.ru_nivcsw, (uint64_t)b->usage.ru_nivcsw, errors[2]);
    thread_probe_json_u64("minflt", (uint64_t)a->usage.ru_minflt, (uint64_t)b->usage.ru_minflt, errors[2]);
    thread_probe_json_u64("majflt", (uint64_t)a->usage.ru_majflt, (uint64_t)b->usage.ru_majflt, errors[2]);
    fputs(",\"cpu0\":", json);
    if (errors[3]) fputs("null", json); else fprintf(json, "%d", a->cpu_id);
    fputs(",\"cpu1\":", json);
    if (errors[4]) fputs("null", json); else fprintf(json, "%d", b->cpu_id);
    fprintf(json, ",\"cpu0_error\":%d,\"cpu1_error\":%d,"
        "\"schedstat_available\":%s,\"schedstat_error\":%d",
        errors[3], errors[4], errors[5] ? "false" : "true", errors[5]);
    thread_probe_json_u64("oncpu_ns", a->oncpu_ns, b->oncpu_ns, errors[5]);
    thread_probe_json_u64("run_delay_ns", a->run_delay_ns, b->run_delay_ns, errors[5]);
    thread_probe_json_u64("slices", a->slices, b->slices, errors[5]);
    fprintf(json, ",\"perf_available\":%s,\"perf_error\":%d,\"perf_counts\":\"raw\","
        "\"perf_fully_active\":%s",
        errors[6] ? "false" : "true", errors[6],
        !errors[6] && enabled && running == enabled ? "true" : "false");
    thread_probe_json_u64("cycles", a->perf[3], b->perf[3], errors[6]);
    thread_probe_json_u64("instructions", a->perf[4], b->perf[4], errors[6]);
    thread_probe_json_u64("time_enabled_ns", a->perf[1], b->perf[1], errors[6]);
    thread_probe_json_u64("time_running_ns", a->perf[2], b->perf[2], errors[6]);
    fputs("}\n", json);
}

static void thread_probe_scene_end(const char *scene)
{
    FILE *saved = json;
    json = thread_probe.file;
    int available[7] = {0}, first_error[7] = {0}, complete = !thread_probe.active;
    int expected = thread_probe.frames * THREAD_PROBE_PHASE_COUNT;
    for (int i = 0; i < thread_probe.count; ++i) {
        int errors[7];
        thread_probe_json_sample(scene, i, errors);
        complete &= thread_probe.samples[i].complete;
        for (int k = 0; k < 7; ++k) {
            available[k] += errors[k] == 0;
            if (!first_error[k]) first_error[k] = errors[k];
        }
    }
    int write_error = ferror(json);
    if (fflush(json) != 0) write_error = 1;
    json = saved;
    int summary = printf("PROBE_SUMMARY scene=%s records=%d expected=%d phases=%d complete=%s "
        "wall_available=%d wall_error=%d cpu_available=%d cpu_error=%d "
        "rusage_available=%d rusage_error=%d cpu0_available=%d cpu0_error=%d "
        "cpu1_available=%d cpu1_error=%d schedstat_available=%d schedstat_error=%d "
        "perf_available=%d perf_error=%d write_error=%d\n",
        scene, thread_probe.count, expected, THREAD_PROBE_PHASE_COUNT,
        complete && thread_probe.count == expected ? "true" : "false",
        available[0], first_error[0], available[1], first_error[1],
        available[2], first_error[2], available[3], first_error[3],
        available[4], first_error[4], available[5],
        thread_probe.count ? first_error[5] : thread_probe.sched_error,
        available[6], thread_probe.count ? first_error[6] : thread_probe.perf_error, write_error);
    FATAL(summary >= 0 && fflush(stdout) == 0);
    thread_probe.total += (size_t)thread_probe.count;
    FATAL(!write_error && complete && thread_probe.count == expected);
    thread_probe.count = 0;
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

static void json_work(const char *key, const series_t *s)
{
    summary_t m = summarize(s);
    fprintf(json, "\"%s\":", key);
    if (!m.n) { fputs("null", json); return; }
    fprintf(json, "{\"n\":%d,\"median\":%.1f,\"p95\":%.0f,\"max\":%.0f}",
        m.n, m.median, m.p95, m.max);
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
            FATAL(batch_queries && batch_records);
            gen_queries(BATCH_TIMER_RECORDS * 2, batch_queries);
            batch_timer_available = glGetError() == GL_NO_ERROR;
            for (size_t i = 0; i < BATCH_TIMER_RECORDS * 2u; ++i)
                if (!batch_queries[i]) batch_timer_available = 0;
            batch_timer_reason = batch_timer_available ? NULL : "timestamp query allocation failed";
        } else batch_timer_reason = "GL_TIMESTAMP_EXT has no supported counter bits";
    }
    const char *pipeline_reason = batch_timer_available ? pipeline_stats_open() : batch_timer_reason;
    FATAL(snprintf(path, sizeof path, "%s/gpu-batches.jsonl", dir) < (int)sizeof path);
    batch_json = fopen(path, "w");
    FATAL(batch_json != NULL);
    FILE *saved = json;
    json = batch_json;
    fprintf(json, "{\"schema\":\"rmgui-gpu-batches/1\",\"record\":\"metadata\","
        "\"available\":%s,\"reason\":", batch_timer_available ? "true" : "false");
    json_maybe_string(batch_timer_reason);
    fputs(",\"renderer\":", json); json_string(gl_renderer);
    fputs(",\"pipeline_statistics\":{\"source\":\"GL_INTEL_performance_query\","
        "\"scope\":\"single context, complete native diagnostic frame\",\"available\":", json);
    fputs(pipeline_stats.handle ? "true" : "false", json);
    fputs(",\"reason\":", json); json_maybe_string(pipeline_reason);
    fputs("}", json);
    fprintf(json, ",\"renderer_class\":\"%s\",\"timer\":\"GL_TIMESTAMP_EXT pairs\","
        "\"counter_bits\":%d,\"max_records_per_frame\":%d,\"max_samples_per_scene_mode\":%d,\"max_policies_per_sample\":1,"
        "\"sampling\":\"native diagnostics run after all timing/damage series with independent scene initialization and excluded warmup; no measured warmup, CPU upload or damage frames\","
        "\"draw_span\":\"before sg_draw to next traced GL command\","
        "\"pass_span\":\"before sg_begin_pass to next traced GL command; includes attachment setup and clear\","
        "\"timestamp_span_limit\":\"may include GPU idle awaiting host submission and profiler synchronization; not pure shader execution or isolated clear; ordinary benchmark is authoritative end-to-end\","
        "\"attribution\":\"instance offsets, family-kind flags, paint parameter modes; shade/mask/rounded/nine_tiled counts overlap modes; clip is left/top/right/bottom, or null for CHEAP VGRAD whose rect is effective geometry with no extra clip; bbox areas count half-open pixel centers; blend is native blend enum\","
        "\"serialization\":\"whole-record JSONL prefix; omitted frame/batch counts in final summary\","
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
        "samples_per_mode=%d policies_per_sample=1 json_limit=%u stdout_limit=%u output=%s\n",
        batch_timer_available ? "GL_TIMESTAMP_EXT" : batch_timer_reason,
        batch_renderer_class, BATCH_TIMER_RECORDS, BATCH_TIMER_SAMPLES,
        BATCH_JSON_BYTES, BATCH_LOG_BYTES, path);
    FATAL(count >= 0 && (size_t)count < sizeof line);
    batch_log_line(line);
    batch_log_line("GPU_BATCH_TIMING_CONTRACT spans=pre_call_to_next_trace "
        "includes=attachment_setup,host_submission_gaps,profiler_synchronization "
        "not=pure_shader_or_isolated_clear authoritative_e2e=normal_benchmark\n");
    FATAL(batch_log_bytes < BATCH_LOG_RESERVE / 2u);
}

static void batch_timers_close(void)
{
    if (!batch_timer_enabled) return;
    pipeline_stats_close();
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
    FATAL(fclose(batch_json) == 0);
}

static const rmgui__native_run_t *batch_run(const rmgui_native_t *native,
    const batch_timer_record_t *record)
{
    if (record->is_pass) return NULL;
    for (size_t i = 0; i < native->writer.run_count; ++i) {
        const rmgui__native_run_t *run = &native->writer.runs[i];
        if (record->first >= run->first && record->first - run->first < run->count) return run;
    }
    return NULL;
}

static rmgui__native_instance_t bench_instance(const rmgui__native_writer_t *w,
    const rmgui__native_run_t *run,size_t index)
{
    FATAL(run && index>=run->first && index-run->first<run->count);
    size_t local=index-run->first;
    if (!rmgui__native_compact(run->key.program)) return rmgui__native_full(w,run)[local];
    const rmgui__native_quad_t *quads=rmgui__native_data(w,run->instance_offset);
    const rmgui__native_quad_t *q=&quads[local];
    if (run->key.program==RMGUI_NATIVE_PROGRAM_PAINT) {
        if (!(q->flags&RMGUI_NATIVE_PAINT_IMAGE)) {
            rmgui__native_instance_t v=rmgui__native_expand_quad(*q);
            v.p0[1]=v.p0[0];
            v.p0[0]=-(float)((v.flags&RMGUI_NATIVE_KIND_MASK)+1u);
            return v;
        }
        rmgui__native_instance_t v={.tint=q->tint,.p0={(float)(q->flags&RMGUI_NATIVE_PAINT_ROW_MASK)},
            .resource=(q->flags>>RMGUI_NATIVE_PAINT_SOURCE_SHIFT)&3u};
        memcpy(v.rect,q->rect,sizeof v.rect);
        memcpy(v.clip,q->clip,sizeof v.clip);
        if (q->flags&RMGUI_NATIVE_PAINT_WIDE)
            memcpy(v.uv,w->parameters[q->texels[0]],sizeof v.uv);
        else for (int i=0;i<2;++i) {
            v.uv[i]=(float)(q->texels[i]&65535u);
            v.uv[i+2]=(float)(q->texels[i]>>16);
        }
        return v;
    }
    if ((q->flags&RMGUI_NATIVE_KIND_MASK)<=RMGUI_NATIVE_QUAD_GLYPH)
        return rmgui__native_expand_quad(*q);
    /* The other quad kinds use an already clipped rect. Preserve the
     * entire payload in attribution fingerprints, not as clip coordinates. */
    rmgui__native_instance_t v={.flags=q->flags,.tint=q->tint,
        .clip={q->rect[0],q->rect[1],q->rect[0]+q->rect[2],q->rect[1]+q->rect[3]}};
    memcpy(v.rect,q->rect,sizeof v.rect);
    memcpy(v.p0,q->clip,sizeof v.p0);
    memcpy(v.uv,q->data,sizeof q->data);
    return v;
}

static int instance_has_clip(const rmgui__native_instance_t *v, const rmgui__native_run_t *run)
{
    return !run || run->key.program != RMGUI_NATIVE_PROGRAM_CHEAP ||
        (v->flags & RMGUI_NATIVE_KIND_MASK) != RMGUI_NATIVE_QUAD_VGRAD;
}

static double instance_bbox(const rmgui__native_instance_t *v, const rmgui__native_run_t *run,
    const rmgui_rect_t *scissor)
{
    double x = v->rect[0], y = v->rect[1];
    double right = v->rect[0] + v->rect[2], bottom = v->rect[1] + v->rect[3];
    if (instance_has_clip(v, run)) {
        x = fmax(x, v->clip[0]); y = fmax(y, v->clip[1]);
        right = fmin(right, v->clip[2]); bottom = fmin(bottom, v->clip[3]);
    }
    if (scissor) {
        x = fmax(x, scissor->x); y = fmax(y, scissor->y);
        right = fmin(right, scissor->x + scissor->w);
        bottom = fmin(bottom, scissor->y + scissor->h);
    }
    return fmax(0, ceil(right - .5) - ceil(x - .5)) *
        fmax(0, ceil(bottom - .5) - ceil(y - .5));
}

/* Sum per-pass requests: multiplying total taps by total area would
 * count the other axes, stages and chains again. */
static uint64_t gaussian_pass_requests(const rmgui__native_writer_t *w,
    const rmgui__native_pass_t *pass)
{
    if (pass->kind != RMGUI_NATIVE_PASS_BLUR_H && pass->kind != RMGUI_NATIVE_PASS_BLUR_V) return 0;
    size_t row = w->dependencies[pass->first_dependency].parameter;
    unsigned pairs = (unsigned)w->parameters[row + 3][2];
    return (uint64_t)pass->region.w * pass->region.h * (1 + 2 * pairs);
}

/* Prepared draw coverage, not shader invocations. Overlap counts separately;
 * triangle geometry is separate. Dependency passes draw across the scissor. */
static native_draw_area_t native_draw_area(const rmgui_native_t *native)
{
    const rmgui__native_writer_t *w = &native->writer;
    native_draw_area_t area = {0};
    for (size_t p = 0; p < w->pass_count; ++p) {
        const rmgui__native_pass_t *pass = &w->passes[p];
        if (pass->region.w <= 0 || pass->region.h <= 0) continue;
        if (pass->dependency_count) {
            area.dependency_pass_pixels += (size_t)pass->region.w * pass->region.h;
            area.gaussian_sample_requests += gaussian_pass_requests(w, pass);
            continue;
        }
        for (size_t i = pass->first_run; i < pass->first_run + pass->run_count; ++i) {
            const rmgui__native_run_t *run = &w->runs[i];
            if (run->key.program == RMGUI_NATIVE_PROGRAM_GEOMETRY ||
                run->key.program == RMGUI_NATIVE_PROGRAM_POLYGON) continue;
            FATAL(run->first <= w->instance_count && run->count <= w->instance_count - run->first);
            size_t skip = pass->clear_prefix && i == pass->first_run;
            for (size_t k = skip; k < run->count; ++k) {
                rmgui__native_instance_t v=bench_instance(w,run,run->first+k);
                area.quad_bbox_pixels += (size_t)instance_bbox(&v, run, &pass->region);
            }
        }
    }
    return area;
}

static void batch_bbox_self_check(void)
{
    static const struct {
        unsigned program, kind;
        float rect[4], clip[4];
        double pixels;
    } cases[] = {
        {RMGUI_NATIVE_PROGRAM_CHEAP, RMGUI_NATIVE_QUAD_VGRAD,
            {10, 20, 512, 256}, {.2f, .3f, .4f, 255}, 131072},
        {RMGUI_NATIVE_PROGRAM_PAINT, RMGUI_NATIVE_QUAD_VGRAD,
            {10, 20, 512, 256}, {.2f, .3f, .4f, 255}, 0},
        {RMGUI_NATIVE_PROGRAM_CHEAP, 0,
            {10, 20, 512, 256}, {.2f, .3f, .4f, 255}, 0},
        {RMGUI_NATIVE_PROGRAM_PAINT, RMGUI_NATIVE_QUAD_VGRAD,
            {-.5f, -.5f, 3, 2}, {.5f, -.5f, 2.5f, 1.5f}, 4},
        {RMGUI_NATIVE_PROGRAM_CHEAP, RMGUI_NATIVE_QUAD_VGRAD | 256u,
            {.5f, .5f, 2, 3}, {0, 0, 0, 0}, 6},
        {RMGUI_NATIVE_PROGRAM_CHEAP, RMGUI_NATIVE_QUAD_VGRAD,
            {.75f, .75f, .5f, .5f}, {0, 0, 0, 0}, 0},
        {RMGUI_NATIVE_PROGRAM_CHEAP, RMGUI_NATIVE_QUAD_VGRAD,
            {.25f, .25f, .5f, .5f}, {0, 0, 0, 0}, 1},
        {RMGUI_NATIVE_PROGRAM_CHEAP, RMGUI_NATIVE_QUAD_VGRAD,
            {0, 0, 0, 4}, {0, 0, 0, 0}, 0},
        {RMGUI_NATIVE_PROGRAM_CHEAP, RMGUI_NATIVE_QUAD_VGRAD,
            {2, 2, -1, 4}, {0, 0, 0, 0}, 0},
        {RMGUI_NATIVE_PROGRAM_PAINT, RMGUI_NATIVE_QUAD_VGRAD,
            {0, 0, 4, 4}, {3, 0, 2, 4}, 0},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        rmgui__native_run_t run = {.key = {.program = cases[i].program}};
        rmgui__native_instance_t v = {.flags = cases[i].kind};
        memcpy(v.rect, cases[i].rect, sizeof v.rect);
        memcpy(v.clip, cases[i].clip, sizeof v.clip);
        FATAL(instance_bbox(&v, &run, NULL) == cases[i].pixels);
    }
}

static void batch_attribution(const rmgui_native_t *native, const batch_timer_record_t *record,
    const rmgui__native_run_t *run)
{
    static const char *const names[] = {"blit", "stretch", "filtered", "nine", "tile",
        "promoted_cheap", "shade", "mask", "rounded", "nine_tiled"};
    size_t counts[10] = {0}, large = 0, omitted = 0;
    double areas[10] = {0};
    if (record->is_pass || !run || (run->key.program != RMGUI_NATIVE_PROGRAM_PAINT &&
        run->key.program != RMGUI_NATIVE_PROGRAM_CHEAP)) return;
    int paint = run->key.program == RMGUI_NATIVE_PROGRAM_PAINT;
    for (size_t i = 0; paint && i < record->count; ++i) {
        rmgui__native_instance_t value=bench_instance(&native->writer,run,record->first+i);
        const rmgui__native_instance_t *v=&value;
        double area = instance_bbox(v, run, NULL);
        int mode = 5, shade = 0, mask = 0, rounded = 0;
        if (v->p0[0] >= 0) {
            size_t base = (size_t)v->p0[0];
            FATAL(base < native->writer.parameter_count);
            const float *control = native->writer.parameters[base];
            mode = (int)control[0];
            FATAL(mode >= 0 && mode < 5);
            rounded = control[1] > 0; mask = control[2] > 0;
            shade = mode >= 3 && base + 6 < native->writer.parameter_count &&
                native->writer.parameters[base + 6][3] > 0;
            if (mode == 3 && base + 6 < native->writer.parameter_count &&
                native->writer.parameters[base + 6][1] > 0) { ++counts[9]; areas[9] += area; }
        }
        ++counts[mode]; areas[mode] += area;
        if (shade) { ++counts[6]; areas[6] += area; }
        if (mask) { ++counts[7]; areas[7] += area; }
        if (rounded) { ++counts[8]; areas[8] += area; }
    }
    fputs(",\"paint_members\":[", json);
    int first = 1;
    for (int k = 0; k < 10; ++k) if (counts[k]) {
        fprintf(json, "%s{\"mode\":\"%s\",\"instance_count\":%zu,\"clipped_bbox_pixels\":%.0f}",
            first ? "" : ",", names[k], counts[k], areas[k]);
        first = 0;
    }
    fputs("],\"large\":[", json);
    for (size_t i = 0; i < record->count; ++i) {
        rmgui__native_instance_t value=bench_instance(&native->writer,run,record->first+i);
        const rmgui__native_instance_t *v=&value;
        double area = instance_bbox(v, run, NULL);
        if (area < 65536 && run->key.blend != RMGUI_NATIVE_BLEND_REPLACE) continue;
        if (large >= 64) { ++omitted; continue; }
        const char *mode = !paint ? "cheap" : v->p0[0] < 0 ? names[5] :
            names[(int)native->writer.parameters[(size_t)v->p0[0]][0]];
        fprintf(json, "%s{\"instance\":%zu,\"rect\":[%.4f,%.4f,%.4f,%.4f],\"clip\":",
            large++ ? "," : "", record->first + i, v->rect[0], v->rect[1], v->rect[2], v->rect[3]);
        if (instance_has_clip(v, run))
            fprintf(json, "[%.4f,%.4f,%.4f,%.4f]", v->clip[0], v->clip[1], v->clip[2], v->clip[3]);
        else fputs("null", json);
        fprintf(json, ",\"mode\":\"%s\",\"blend\":%u,\"bbox_pixels\":%.0f}",
            mode, (unsigned)run->key.blend, area);
    }
    fprintf(json, "],\"large_omitted\":%zu", omitted);
}

static uint64_t gaussian_sample_requests(const rmgui__native_writer_t *writer)
{
    uint64_t requests = 0;
    for (size_t i = 0; i < writer->pass_count; ++i)
        requests += gaussian_pass_requests(writer, &writer->passes[i]);
    return requests;
}

static void native_batch_profile(const bench_scene_t *scene, gpu_t *gpu, rmgui_native_t *native)
{
    for (int sample = 0; sample < BATCH_TIMER_SAMPLES; ++sample) {
        batch_native = native;
        batch_count = batch_dropped = batch_pass = 0;
        batch_pending = batch_first = SIZE_MAX;
        batch_pipeline = (sg_pipeline){0};
        batch_attachment = 0;
        size_t errors_before = sokol_errors;
        sg_trace_hooks hooks = bench_trace_hooks(1);
        sg_trace_hooks previous = sg_install_trace_hooks(&hooks);
        frame_times_t times = {0};
        rmgui_native_stats_t counters = {0};
        if (pipeline_stats.handle) pipeline_stats.begin(pipeline_stats.handle);
        rmgui_native_result_t r = native_frame(scene, gpu, native, 0, NULL, &times, &counters, -1);
        batch_boundary();
        if (pipeline_stats.handle) pipeline_stats_finish();
        (void)sg_install_trace_hooks(&previous);
        const char *status = r != RMGUI_NATIVE_OK ? "native_error" :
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
            fputs(",\"pipeline_statistics\":", json);
            if (pipeline_stats.handle && !strcmp(status, "ok")) pipeline_stats_json(json);
            else fputs("null", json);
            fputs(",\"gaussian_sample_requests\":", json);
            if (r == RMGUI_NATIVE_OK) fprintf(json, "%" PRIu64, gaussian_sample_requests(&native->writer));
            else fputs("null", json);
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
                double quad_pixels[256] = {0};
                const rmgui__native_run_t *run = batch_run(native, record);
                for (size_t j = 0; j < record->count; ++j) {
                    rmgui__native_instance_t value=bench_instance(&native->writer,run,record->first+j);
                    const rmgui__native_instance_t *instance=&value;
                    unsigned kind = instance->flags & RMGUI_NATIVE_KIND_MASK;
                    ++kinds[kind];
                    quad_pixels[kind] += instance_bbox(instance, run, NULL);
                }
                int first = 1;
                for (unsigned k = 0; k < 256; ++k) if (kinds[k]) {
                    fprintf(json, "%s{\"family_kind\":%u,\"instance_count\":%zu",
                        first ? "" : ",", k, kinds[k]);
                    if (!strstr(label, "geometry"))
                        fprintf(json, ",\"quad_bbox_pixels\":%.0f", quad_pixels[k]);
                    fputc('}', json);
                    first = 0;
                }
                fputc(']', json);
                batch_attribution(native, record, run);
                fputs(",\"elapsed_gpu_ns\":", json);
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

static void json_check(const char *key, const check_t *c)
{
    fprintf(json, "\"%s\":", key);
    if (!c->run) { fputs("null", json); return; }
    fprintf(json, "{\"status\":\"%s\",\"max_rgba\":[%u,%u,%u,%u],\"mean_abs\":%.6f,"
        "\"differing_pixels\":%zu,\"compared_pixels\":%zu,\"limit_max\":0,\"limit_mean\":0.000,"
        "\"overlap_bound\":false,\"overlap_limit_max\":0,\"pixels_over_class_max\":0,"
        "\"pixels_over_limit\":%zu,\"worst\":{\"x\":%d,\"y\":%d,\"diff\":%u,\"limit\":0}}",
        c->pass ? "PASS" : "FAIL", c->max[0], c->max[1],
        c->max[2], c->max[3], c->mean, c->differing, c->compared, c->differing,
        c->worst_x, c->worst_y, c->worst_diff);
}

static const char *capacity_name(rmgui_native_capacity_t capacity)
{
    static const char *const names[] = {"NONE", "INSTANCES", "RESOURCES", "UPLOAD",
        "IMAGES", "ATLAS", "STAGING"};
    return (unsigned)capacity < sizeof names / sizeof *names ? names[capacity] : "UNKNOWN";
}

/* Per-frame residual, not a subtraction of independently sorted medians:
 * includes pass/commit overhead and waiting for GPU completion via glFinish. */
static void json_phases(const native_run_t *r)
{
    fputs("\"phase_ms\":", json);
    if (!r->total.n) { fputs("null", json); return; }
    fputs("{\"mode\":\"NATIVE\",", json);
    json_stats("record", &r->record); fputc(',', json);
    json_stats("prepare", &r->prepare); fputc(',', json);
    json_stats("consume", &r->consume); fputc(',', json);
    json_stats("gpu", &r->gpu); fputc(',', json);
    json_stats("gpu_wait_and_sync", &r->wait_sync);
    fputc('}', json);
}

static void json_native(const bench_scene_t *s)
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
    fputs(",\"output_fingerprint\":", json);
    if (!r->checked) fputs("null", json);
    else fprintf(json, "{\"algorithm\":\"fnv1a64\",\"value\":\"%016llx\","
        "\"format\":\"RGBA8\",\"row_order\":\"GL-bottom-up\",\"region\":[0,0,%d,%d]}",
        (unsigned long long)r->output_hash, s->width, s->height);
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
    fputc(',', json); json_work("cpu_instructions", &r->instructions);
    const rmgui__target_glyph_probes_t *p = &r->glyph_probes;
    fprintf(json, ",\"glyph_probe\":{\"linear\":%s,\"searches\":%zu,\"hint_probes\":%zu,"
        "\"index_probes\":%zu,\"scan_probes\":%zu,\"build_probes\":%zu,\"indexed_resources\":%zu}",
        p->linear ? "true" : "false", p->searches, p->hint_probes, p->index_probes,
        p->scan_probes, p->build_probes, p->indexed_resources);
    fputs(",\"phase_ms\":{", json);
    json_stats("record", &r->record); fputc(',', json);
    json_stats("prepare", &r->prepare); fputc(',', json);
    json_stats("consume", &r->consume); fputc(',', json);
    json_stats("gpu", &r->gpu); fputc(',', json);
    json_stats("gpu_wait_and_sync", &r->wait_sync);
    fputs("},\"counters_first_frame\":", json);
    if (r->cold.n) native_bench_counters_print(json, &r->first); else fputs("null", json);
    fputs(",\"counters_steady\":", json);
    if (r->total.n) native_bench_counters_print(json, &r->steady); else fputs("null", json);
    fprintf(json, ",\"cpu_fallbacks_observed\":%zu,\"steady_max\":{\"ui_draws\":%zu,"
        "\"glyph_upload_bytes\":%zu,\"image_upload_bytes\":%zu,\"readbacks\":%zu,"
        "\"instances\":%zu,\"triangles\":%zu,\"buffer_upload_bytes\":%zu,\"copied_pixels\":%zu,"
        "\"vertex_upload_bytes\":%zu,\"non_vertex_upload_bytes\":%zu,"
        "\"blur_working_pixels\":%zu,\"blur_taps\":%zu,\"quad_bbox_pixels\":%zu,"
        "\"dependency_pass_pixels\":%zu,\"gaussian_sample_requests\":%" PRIu64 "}",
        r->cpu_fallbacks_observed, r->max_ui_draws, r->max_glyph_upload_bytes,
        r->max_image_upload_bytes, r->max_readbacks, r->max_instances, r->max_triangles,
        r->max_buffer_upload_bytes, r->max_copied_pixels, r->max_vertex_upload_bytes,
        r->max_non_vertex_upload_bytes,
        r->max_blur_working_pixels, r->max_blur_taps,
        r->max_quad_bbox_pixels, r->max_dependency_pass_pixels, r->max_gaussian_sample_requests);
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

static void json_rect(rmgui_rect_t rect)
{
    fprintf(json, "[%d,%d,%d,%d]", rect.x, rect.y, rect.w, rect.h);
}

static void json_retained(void)
{
    fputs(",\"native_retained\":[", json);
    for (int i = 0; i < result.retained_count; ++i) {
        const retained_run_t *d = &result.retained[i];
        fprintf(json, "%s{\"case\":\"%s\",\"applicable\":%s,\"status\":\"%s\",\"reason\":",
            i ? "," : "", d->name, d->applicable ? "true" : "false",
            !d->applicable ? "SKIP" : d->pass ? "PASS" : "FAIL");
        json_maybe_string(d->reason);
        fprintf(json, ",\"damage_provenance\":\"%s\",\"production_probe\":\"%s\","
            "\"production_damage_rect\":[%d,%d,%d,%d],\"production_damage_pixels\":%zu,"
            "\"mesh_excluded_from_api_damage_collection\":%s,"
            "\"performance_scope\":\"%s\"",
            d->production_native ? "showcase-native-presenter-plus-native-mesh-union" :
                d->api_only ? "synthetic-api-only" : "showcase-native-presenter",
            d->api_only ? "preceding independent live action; normal mesh presenter" : "same action",
            d->production_damage.x, d->production_damage.y, d->production_damage.w, d->production_damage.h,
            (size_t)d->production_damage.w * d->production_damage.h,
            d->mesh_damage_excluded ? "true" : "false",
            d->production_native ? "production native frame API exercise; no idle-host claim" :
                "native API only; no product dirty-region savings or idle-host claim");
        if (d->production_native) {
            if (!strcmp(d->name, "animated-hover")) fputs(",\"animation_advance_ms\":100", json);
            fputs(",\"production_native\":true,"
                "\"transition_scope\":\"enter/leave/enter; bell pointer crosses the visible badge corner; "
                "window first PRESS-to-MOVE/return/move exposes old bounds\","
                "\"transitions\":[", json);
            for (int step = 0; step < d->transition_count; ++step) {
                fprintf(json, "%s{\"phase\":\"%s\",\"production_damage_rect\":",
                    step ? "," : "", d->transitions[step].entering ? "enter-or-move" : "leave-or-return");
                json_rect(d->transitions[step].production);
                fputs(",\"native_mesh_damage_rect\":", json);
                json_rect(d->transitions[step].mesh);
                fputs(",\"damage_rect\":", json);
                json_rect(d->transitions[step].damage);
                fprintf(json, ",\"load_action\":\"%s\",\"initial_prior_output\":%s",
                    d->transitions[step].retained ? "LOAD" : "CLEAR",
                    d->transitions[step].retained ? "true" : "false");
                fputs(",\"differing_bounds_top_down\":", json);
                json_rect(d->transitions[step].differing_bounds);
                fputs(",\"outside_damage_differing_bounds_top_down\":", json);
                json_rect(d->transitions[step].outside_bounds);
                fprintf(json, ",\"previous_fnv1a64\":\"%016llx\"",
                    (unsigned long long)d->transitions[step].previous_hash);
                fprintf(json, ",\"partial_fnv1a64\":\"%016llx\",\"full_fnv1a64\":\"%016llx\","
                    "\"differing_pixels\":%zu,\"outside_damage_differing_pixels\":%zu,"
                    "\"outside_damage_changed_pixels\":%zu,\"changed_pixels\":%zu}",
                    (unsigned long long)d->transitions[step].partial_hash,
                    (unsigned long long)d->transitions[step].full_hash,
                    d->transitions[step].differing, d->transitions[step].outside_differing,
                    d->transitions[step].outside_changed, d->transitions[step].changed);
            }
            fputc(']', json);
        }
        if (d->applicable) {
            fprintf(json, ",\"damage_rect\":[%d,%d,%d,%d],\"damage_pixels\":%zu,"
                "\"root_ui_pass_pixels\":%zu,\"snapshot_copy_pixels\":%zu,"
                "\"verification_readbacks\":%zu,\"differing_pixels\":%zu,"
                "\"outside_damage_differing_pixels\":%zu,\"outside_damage_changed_pixels\":%zu,"
                "\"changed_pixels\":%zu,\"negative\":{\"damage_rect\":[0,0,1,1],"
                "\"detected\":%s,\"differing_pixels\":%zu},"
                "\"fingerprint_algorithm\":\"fnv1a64-RGBA8-GL-bottom-up-full-extent\","
                "\"partial_fnv1a64\":\"%016llx\",\"full_fnv1a64\":\"%016llx\","
                "\"previous_fnv1a64\":\"%016llx\",\"cpu_check\":{\"status\":\"%s\","
                "\"mae\":%.9f,\"filtered_mae\":%.9f,\"max_error\":%.9f},",
                d->damage.x, d->damage.y, d->damage.w, d->damage.h,
                d->counters.damage_pixels, d->root_pixels, d->snapshot_pixels,
                d->verification_readbacks, d->differing, d->outside_differing, d->outside_changed,
                d->changed_pixels, d->negative_detected ? "true" : "false", d->negative_differing,
                (unsigned long long)d->partial_hash, (unsigned long long)d->full_hash,
                (unsigned long long)d->previous_hash,
                d->cpu_checked && d->cpu_check.pass ? "PASS" : "FAIL",
                d->cpu_check.mae, d->cpu_check.filtered_mae, d->cpu_check.max_error);
            fprintf(json, "\"samples\":%d,\"gaussian_sample_requests\":%" PRIu64 ",\"damage_regions\":[",
                d->total.n, d->gaussian_requests);
            for (size_t j = 0; j < d->region_count; ++j) {
                if (j) fputc(',', json);
                json_rect(d->regions[j]);
            }
            fputs("],", json);
            json_work("cpu_instructions", &d->instructions); fputc(',', json);
            json_work("vertex_shader_invocations", &d->vertex_invocations); fputc(',', json);
            json_work("fragment_shader_invocations", &d->fragment_invocations); fputc(',', json);
            json_stats("end_to_end", &d->total); fputc(',', json);
            json_stats("prepare", &d->prepare); fputc(',', json);
            json_stats("consume", &d->consume); fputc(',', json);
            json_stats("gpu", &d->gpu); fputc(',', json);
            json_stats("snapshot_copy", &d->snapshot);
            fputs(",\"counters\":", json); native_bench_counters_print(json, &d->counters);
        }
        fputc('}', json);
    }
    fputc(']', json);
}

static void json_scene(const bench_scene_t *s)
{
    const stream_info_t *in = &result.info;
    size_t frame = (size_t)s->width * (size_t)s->height * 4;
    fprintf(json, "%s\n{\"name\":", scene_written++ ? "," : "");
    json_string(s->name);
    fprintf(json, ",\"kind\":\"%s\",\"width\":%d,\"height\":%d,\"dpr\":%d,\"status\":\"%s\",\"refused_op\":",
        KIND_NAMES[s->kind], s->width, s->height, s->scale, result.status);
    json_maybe_string(result.refused_op);
    fputs(",\"refused_stage\":", json); json_maybe_string(result.refused_stage);
    fputs(",\"error\":", json); json_maybe_string(result.error);
    fputs(",\"capacity_kind\":", json);
    json_maybe_string(!strcmp(result.native.status, "CAPACITY") && result.native.verdict_valid ?
        capacity_name(result.native.verdict.capacity) : NULL);
    fputc(',', json); json_phases(&result.native);
    fprintf(json, ",\"stream\":{\"commands\":%zu,\"resources\":%zu,\"image_resources\":%zu,\"glyph_resources\":%zu,"
        "\"payload_bytes\":%zu,\"glyph_placements\":%zu,\"ops\":{", in->commands, in->resources,
        in->images, in->glyphs, in->payload, in->placements);
    int first = 1;
    for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op)
        if (in->ops[op]) { fprintf(json, "%s\"%s\":%zu", first ? "" : ",",
            rmgui__native_op_table[op].name, in->ops[op]); first = 0; }
    fprintf(json, "}},\"memory_estimate_bytes\":{\"gpu\":{\"output_attachments\":%zu,"
        "\"compositor_surface_and_staging\":%zu},\"cpu\":{\"stream_used\":%zu,\"framebuffer\":%zu}}",
        2 * frame, 2 * frame,
        in->commands * sizeof(rmgui_draw_command_t) + in->payload + in->resources * sizeof(rmgui_draw_resource_t),
        frame);
    fprintf(json, ",\"cpu_raster\":{\"samples\":%d,", result.a_total.n);
    json_stats("total", &result.a_total); fputc(',', json);
    json_stats("raster", &result.a_raster); fputc(',', json);
    json_stats("upload_submit", &result.a_upload); fputc(',', json);
    json_stats("draw_submit", &result.a_draw); fputc(',', json);
    json_stats("gpu", &result.a_gpu);
    fputc(',', json); json_work("cpu_instructions", &result.a_instructions);
    fprintf(json, ",\"upload_bytes_per_frame\":%zu,", frame);
    json_check("upload_check", &result.a_check);
    fputs("},\"damage\":[", json);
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
            fputc('}', json);
        }
        fputc('}', json);
    }
    fputc(']', json);
    json_native(s);
    json_retained();
    fputc('}', json);
    fflush(json);
}

/* ------------------------------------------------------------ driver */
static int check_failed(const check_t *c)
{
    return c->run && !c->pass;
}

/* Optional fourth argument: run only scenes whose name contains it (local
 * diagnosis; gpu_bench.sh never filters). */
static const char *scene_filter;

static void retained_probe(const bench_scene_t *s, int frames, int warmup)
{
    uint64_t focus = g.focus_id;
    stream_info_t info = result.info;
    rmgui_native_storage_desc_t storage = result.desc;
    if (strstr(s->name, "-drag-live@") || strstr(s->name, "-resize-live@")) {
        gesture_phase = 0;
        rmgui_showcase_pointer_move(gesture_x, gesture_y);
        FATAL(rmgui_showcase_frame() == 0);
    }
    if (!strcmp(rmgui_showcase_page_label(s->index), "TEXT_FIELD")) {
        int x = 0, y = 0;
        bench_hotspot("live-specimen", &x, &y);
        rmgui_showcase_pointer_move(x, y);
        rmgui_showcase_pointer_button(x, y, 1);
        rmgui_showcase_pointer_button(x, y, 0);
        (void)rmgui_showcase_advance(2000);
        FATAL(rmgui_showcase_frame() == 0);
    }
    FATAL(size_capacity(s) == 0);
    if (retained_capture_only && mesh_scene(s)) mesh_oracle(s);
    retained_profile_only = 1;
    measure_native(s, frames, warmup);
    retained_profile_only = 0;
    result.info = info;
    result.desc = storage;
    if (g.focus_id != focus) {
        g.focus_id = focus;
        g.structure_dirty = 1;
        FATAL(rmgui_showcase_frame() == 0);
        (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
    }
}

static void run_scene(const bench_scene_t *s, int frames, int warmup)
{
    static gpu_t gpu;
    if (!native_profile_only && !retained_capture_only) {
        FATAL(expected_scene_count < sizeof expected_scene_names / sizeof *expected_scene_names);
        snprintf(expected_scene_names[expected_scene_count++], sizeof expected_scene_names[0], "%s", s->name);
    }
    if (scene_filter && (retained_capture_only || thread_probe.enabled ?
        strcmp(s->name, scene_filter) != 0 : !strstr(s->name, scene_filter))) return;
    if (native_profile_only && s->kind == KIND_CPU_PROFILE_ONLY) return;
    memset(&result, 0, sizeof result);
    result.status = "PASS";
    printf("SCENE %s %dx%d\n", s->name, s->width, s->height);
    fflush(stdout);
    const rmgui_fb_t *fb = cpu_paint(s);
    memcpy(reference_pixels, fb->pixels, (size_t)s->width * s->height * 4);
    int sized = size_capacity(s) == 0;
    if (retained_capture_only) {
        FATAL(sized && s->kind == KIND_SHOWCASE &&
            (!strcmp(rmgui_showcase_page_label(s->index), "TEXT_FIELD") ||
             strstr(s->name, "-drag-live@") || strstr(s->name, "-resize-live@") ||
             primary_damage_case(s) >= 0));
        retained_probe(s, frames, warmup);
        FATAL(result.retained_count > 0);
        int bad = 0, applicable = 0;
        for (int i = 0; i < result.retained_count; ++i) {
            applicable += result.retained[i].applicable;
            bad |= result.retained[i].applicable && !result.retained[i].pass;
        }
        bad |= !applicable;
        char name[128];
        FATAL(snprintf(name, sizeof name, "native-retained/%s", s->name) < (int)sizeof name);
        fputs("{\"name\":", json); json_string(name);
        fprintf(json, ",\"status\":\"%s\",\"kind\":\"native-retained\",\"width\":%d,"
            "\"height\":%d,\"dpr\":%d", bad ? "FAIL" : "PASS", s->width, s->height, s->scale);
        json_retained(); fputc('}', json);
        if (bad) { ++failures; ++native_failed; }
        else ++native_passed;
        return;
    }
    if (native_profile_only) {
        if (sized) measure_native(s, frames, warmup); else ++batch_diagnostic_failures;
        return;
    }
    if (sized) measure_native(s, frames, warmup);
    else {
        result.native.status = "REFUSED";
        result.native.stage = "record";
    }
    if (thread_probe.enabled) thread_probe_scene_end(s->name);
    if (sized) {
        result.status = result.native.status;
        result.refused_stage = result.native.stage;
        if (!strcmp(result.native.status, "REFUSED") && result.native.verdict_valid &&
            result.native.verdict.opcode < RMGUI_CMD_COUNT)
            result.refused_op = rmgui__native_op_table[result.native.verdict.opcode].name;
        if (result.native.verdict_valid && result.native.verdict.result != RMGUI_NATIVE_OK)
            result.error = result_name(result.native.verdict.result);
        rmgui_native_result_t opened = gpu_open(&gpu, s->width, s->height, &result.desc);
        if (opened == RMGUI_NATIVE_OK) {
            measure_cpu(s, &gpu, frames, warmup);
            if (s->kind == KIND_SHOWCASE && !strcmp(result.status, "PASS") &&
                !strstr(s->name, "Desktop-Environment-lion-") &&
                !strstr(s->name, "Desktop-Environment-experience-"))
                for (int which = 0; which < 3; ++which)
                    measure_damage(s, &gpu, &result.damage[result.damages++], which, frames, warmup);
        } else {
            result.status = "ERROR";
            result.error = result_name(opened);
        }
        gpu_close(&gpu);
        if (mesh_scene(s)) rmgui_showcase_mesh_presenter(0);
        if (!scene_filter && !strcmp(result.status, "PASS") && s->kind == KIND_SHOWCASE && !changed_frames &&
            (strstr(s->name, "-drag-live@") || strstr(s->name, "-resize-live@") ||
             strstr(s->name, "Desktop-Environment-experience-rest@") ||
             strstr(s->name, "Desktop-Environment@") ||
             !strcmp(rmgui_showcase_page_label(s->index), "TEXT_FIELD") ||
             !strcmp(rmgui_showcase_page_label(s->index), "SCROLL"))) {
            retained_probe(s, frames, warmup);
        }
        int bad = check_failed(&result.a_check);
        for (int i = 0; i < result.damages; ++i)
            bad |= check_failed(&result.damage[i].cpu_check);
        for (int i = 0; i < result.retained_count; ++i)
            bad |= result.retained[i].applicable && !result.retained[i].pass;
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
    for (int i = 0; i < result.damages; ++i) {
        damage_run_t *dm = &result.damage[i];
        if (!dm->applicable) { printf("DAMAGE scene=%s case=%s applicable=no reason=%s\n", s->name, dm->name, dm->reason); continue; }
        summary_t a = summarize(&dm->area), c = summarize(&dm->cpu_total);
        printf("DAMAGE scene=%s case=%s px=%.0f cpu_ms=%.3f cpu_check=%s\n",
            s->name, dm->name, a.median, c.median, dm->cpu_check.pass ? "PASS" : "FAIL");
    }
    json_scene(s);
    FATAL(row_count < sizeof rows / sizeof *rows);
    row_t *row = &rows[row_count++];
    snprintf(row->name, sizeof row->name, "%s", s->name);
    row->status = result.status;
    row->a = summarize(&result.a_total).median;
    row->b = summarize(&result.native.record).median;
    row->prepare = summarize(&result.native.prepare).median;
    row->consume = summarize(&result.native.consume).median;
    row->d = summarize(&result.native.total).median;
    row->gpu_a = summarize(&result.a_gpu).median;
    row->gpu_d = summarize(&result.native.gpu).median;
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
        "native_e2e_ms=%.3f\n", row->name, row->status, row->a, row->b, row->prepare, row->consume, row->d);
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

static void bench_hotspot(const char *name, int *x, int *y)
{
    for (int i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        char found[128];
        const char *center = strstr(line, " center=");
        if (sscanf(line, "hotspot=%127s", found) == 1 && !strcmp(found, name) &&
            center && sscanf(center, " center=%d,%d", x, y) == 2) return;
    }
    FATAL(!"missing benchmark hotspot");
}

static void run_glass_scenes(int frames, int warmup)
{
    static const char *const skins[] = {"lion", "experience"};
    static const char *const states[] = {"rest", "drag", "resize", "settings", "drag-live", "resize-live"};
    for (size_t skin = 0; skin < sizeof skins / sizeof *skins; ++skin)
        for (int scale = 1; scale <= 2; ++scale) {
            FATAL(rmgui_showcase_init(1180 * scale, 760 * scale, 100 * scale) == 0);
            int page = -1;
            for (int i = 0; i < rmgui_showcase_page_count(); ++i)
                if (!strcmp(rmgui_showcase_page_label(i), "Desktop Environment")) page = i;
            FATAL(page >= 0 && rmgui_showcase_select_skin(skins[skin]) == 0 &&
                rmgui_showcase_select_page(page) == 0);
            if (settings_is_open()) settings_toggle();
            rmgui_showcase_pointer_leave();
            (void)rmgui_showcase_advance(2000);
            FATAL(rmgui_showcase_frame() == 0);
            for (size_t state = 0; state < sizeof states / sizeof *states; ++state) {
                int x = 0, y = 0;
                int gesture = state == 1 || state == 2 || state == 4 || state == 5;
                if (state == 4 && settings_is_open()) {
                    settings_toggle();
                    FATAL(rmgui_showcase_frame() == 0);
                }
                if (gesture) {
                    bench_hotspot(state == 1 || state == 4 ? "desk-title-volume" : "desk-resize-volume", &x, &y);
                    rmgui_showcase_pointer_move(x, y);
                    rmgui_showcase_pointer_button(x, y, 1);
                    x += 24 * scale; y += 12 * scale;
                    rmgui_showcase_pointer_move(x, y);
                } else if (state == 3) settings_toggle();
                FATAL(rmgui_showcase_frame() == 0);
                gesture_x = x; gesture_y = y; gesture_phase = 0;
                bench_scene_t s = {KIND_SHOWCASE, page, scale, 1180 * scale, 760 * scale, ""};
                snprintf(s.name, sizeof s.name, "showcase/Desktop-Environment-%s-%s@%dx",
                    skins[skin], states[state], scale);
                run_scene(&s, frames, warmup);
                if (retained_capture_only && skin == 1 && state == 0)
                    for (int which = 0; which < 4; ++which) {
                        snprintf(s.name, sizeof s.name,
                            "showcase/Desktop-Environment-experience-damage-%s@%dx",
                            PRIMARY_DAMAGE_NAMES[which], scale);
                        run_scene(&s, frames, warmup);
                    }
                if (gesture) rmgui_showcase_pointer_button(x, y, 0);
                rmgui_showcase_pointer_leave();
                (void)rmgui_showcase_advance(2000);
                FATAL(rmgui_showcase_frame() == 0);
            }
            rmgui_showcase_shutdown();
        }
}

static void run_cpu_profile_scenes(int frames, int warmup)
{
    for (int scale = 1; scale <= 2; ++scale) {
        FATAL(rmgui_showcase_init(1180 * scale, 760 * scale, 100 * scale) == 0);
        FATAL(rmgui_showcase_select_scheme("default") == 0 &&
            rmgui_showcase_select_skin("none") == 0);
        int page = -1;
        for (int i = 0; i < rmgui_showcase_page_count(); ++i)
            if (!strcmp(rmgui_showcase_page_label(i), "DRAW")) page = i;
        FATAL(page >= 0 && rmgui_showcase_select_page(page) == 0 && rmgui_showcase_frame() == 0);
        int seen = 0, x = 0, y = 0;
        for (int i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
            const char *line = rmgui_showcase_hotspot_line(i);
            if (strncmp(line, "hotspot=page-view ", 18) || seen++ != 4) continue;
            const char *center = strstr(line, "center=");
            FATAL(center && sscanf(center, "center=%d,%d", &x, &y) == 2);
            break;
        }
        FATAL(seen == 5);
        rmgui_showcase_pointer_move(x, y);
        FATAL(rmgui_showcase_frame() == 0);
        rmgui_showcase_pointer_button(x, y, 1);
        rmgui_showcase_pointer_button(x, y, 0);
        FATAL(rmgui_showcase_frame() == 0 && !strcmp(draw_view_label(), "PATHS"));
        rmgui_showcase_pointer_leave();
        FATAL(rmgui_showcase_frame() == 0);
        bench_scene_t s = {KIND_CPU_PROFILE_ONLY, page, scale, 1180 * scale, 760 * scale, ""};
        snprintf(s.name, sizeof s.name, "showcase/DRAW-PATHS@%dx", scale);
        run_scene(&s, frames, warmup);
        rmgui_showcase_shutdown();
    }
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
    for (size_t i = 0; i < sizeof FILL_NAMES / sizeof *FILL_NAMES; ++i) {
        bench_scene_t s = {KIND_SYNTHETIC, (int)i + 1, 1, 640, 400, ""};
        snprintf(s.name, sizeof s.name, "synthetic/fill-%s@1x", FILL_NAMES[i]);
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
            showcase_scene_name(&s, 0);
            run_scene(&s, frames, warmup);
            if (retained_capture_only && mesh_scene(&s)) {
                snprintf(s.name, sizeof s.name, "showcase/Desktop-Environment-damage-animated-hover@%dx", scale);
                run_scene(&s, frames, warmup);
                showcase_scene_name(&s, 0);
            }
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
                showcase_scene_name(&s, 1);
                run_scene(&s, frames, warmup);
                rmgui_showcase_pointer_leave();
            }
        }
    }
    rmgui_showcase_shutdown();
    run_glass_scenes(frames, warmup);
    gui_fixtures();
    for (size_t i = 0; i < sizeof GUI_NAMES / sizeof *GUI_NAMES; ++i) {
        bench_scene_t s = {KIND_SYNTHETIC, GUI_ANIM_400 + (int)i, 1, 1280, 800, ""};
        snprintf(s.name, sizeof s.name, "guibench/%s@1x", GUI_NAMES[i]);
        run_scene(&s, frames, warmup);
        FATAL(rmgui_font_dropped_glyphs(&font) == 0);
    }
    run_cpu_profile_scenes(frames, warmup);
}

static void json_census(void)
{
    fputs(",\"census\":{\"showcase_pages\":[", json);
    for (int page = 0; page < rmgui_showcase_page_count(); ++page) {
        bench_scene_t s = {KIND_SHOWCASE, page, 1, 0, 0, ""};
        showcase_scene_name(&s, 0);
        if (page) fputc(',', json);
        json_string(s.name);
    }
    fputs("],\"expected_scenes\":[", json);
    for (size_t i = 0; i < expected_scene_count; ++i) {
        if (i) fputc(',', json);
        json_string(expected_scene_names[i]);
    }
    fputs("],\"opcode_names\":[", json);
    for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op) {
        if (op) fputc(',', json);
        json_string(rmgui__native_op_table[op].name);
    }
    fputs("]}", json);
}

int main(int argc, char **argv)
{
    if (argc != 4 && argc != 5) {
        fprintf(stderr, "usage: test-gpu-bench OUTDIR FRAMES WARMUP [SCENE-SUBSTRING|native-retained/EXACT-SCENE]\n");
        return 2;
    }
    FATAL(native_bench_self_check());
    batch_bbox_self_check();
    if (argc == 5) scene_filter = argv[4];
    if (scene_filter && !strncmp(scene_filter, "native-retained/", 16)) {
        retained_capture_only = 1;
        scene_filter += 16;
    }
    const char *changed=getenv("RMGUI_BENCH_CHANGED_FRAMES");
    changed_frames=changed && !strcmp(changed,"1");
    const char *batch_timers = getenv("RMGUI_BENCH_GPU_BATCH_TIMERS");
    batch_timer_enabled = batch_timers && !strcmp(batch_timers, "1");
    int retained_pipeline = retained_capture_only && batch_timer_enabled;
    int frames = atoi(argv[2]), warmup = atoi(argv[3]);
    FATAL(frames >= 1 && frames <= MAX_SAMPLES && warmup >= 0 && warmup <= 100);
    const char *probe = getenv("RMGUI_BENCH_THREAD_PROBE");
    thread_probe.enabled = probe && !strcmp(probe, "1");
    if (thread_probe.enabled) {
        FATAL(!retained_capture_only);
        thread_probe_open(argv[1], frames);
    }
    if (retained_capture_only) {
        FATAL(frames == 2 && warmup == 1 && !changed_frames);
        batch_timer_enabled = 0;
        puts("RETAINED_CAPTURE frames=2 warmup=1 native_full_finish=1 "
            "warmup_snapshot_finish=2 warmup_partial_finish=3 warmup_oracle_finish=4 "
            "timed0_snapshot_finish=5 timed0_partial_finish=6 timed0_oracle_finish=7 "
            "timed1_snapshot_finish=8 timed1_partial_finish=9 timed1_oracle_finish=10 "
            "negative_restore_finish=11 negative_partial_finish=12 "
            "native_finish=after_sg_commit no_earlier_finish_inside_native_frame");
    }
    big.commands = malloc(BIG_COMMANDS * sizeof *big.commands);
    big.payload = malloc(BIG_PAYLOAD);
    big.resources = calloc(BIG_RESOURCES, sizeof *big.resources);
    frame_pixels = malloc(MAX_BYTES); reference_pixels = malloc(MAX_BYTES);
    readback_pixels = malloc(MAX_BYTES); readback_scratch = malloc(MAX_BYTES);
    FATAL(big.commands && big.payload && big.resources && frame_pixels && reference_pixels &&
        readback_pixels && readback_scratch);
    memcpy(lorem_twice, LOREM, sizeof LOREM - 1);
    memcpy(lorem_twice + sizeof LOREM - 1, LOREM, sizeof LOREM);
    context_open();
    if (!thread_probe.enabled) cpu_work_open();
    if (retained_pipeline) {
        const char *reason = pipeline_stats_open();
        if (reason) fprintf(stderr, "Retained pipeline counters unavailable: %s\n", reason);
    }
    write_gpu_json(argv[1]);
    batch_timers_open(argv[1]);
    char path[4096];
    FATAL(snprintf(path, sizeof path, "%s/bench.json", argv[1]) < (int)sizeof path);
    json = fopen(path, "w");
    FATAL(json != NULL);
    fprintf(json, "{\"schema\":\"%s\",\"units\":{\"time\":\"ms\",\"memory\":\"bytes\",\"area\":\"device px\"},"
        "\"frames\":%d,\"warmup\":%d,\"clock\":\"CLOCK_MONOTONIC\",\"sync\":\"%s\","
        "\"gpu_timer\":\"%s\",\"renderer\":",
        retained_capture_only ? "rmgui-gpu-retained/1" : "rmgui-gpu-bench/1", frames, warmup,
        retained_capture_only ? "glFinish after every native sg_commit; snapshots separately synchronized" :
            "glFinish after sg_commit, every frame",
        timer_available ? "GL_TIME_ELAPSED_EXT bracketing all GL work of the frame" : "unavailable");
    json_string(gl_renderer);
    if (!thread_probe.enabled) {
        fputs(",\"cpu_work\":{\"event\":\"perf-userspace-retired-instructions\","
            "\"compiler\":", json);
        json_string(__VERSION__);
        fputs(",\"model\":", json);
        json_string(cpu_work_model);
        fprintf(json, ",\"cpu\":%d,\"owned_source_fast_path\":%s}", cpu_work_cpu,
#if RMGUI_OWNED_SOURCE_FAST_PATH
            "true");
#else
            "false");
#endif
    }
    if (changed_frames) fputs(",\"changed_frames\":true",json);
    fputs(",\"scenes\":[", json);

    size_t font_bytes;
    unsigned char *font_data = load_font(RMGUI_BENCH_FONT, &font_bytes);
    FATAL(rmgui_font_init(&font, font_data, font_bytes) == 0);
    fixtures();
    mx_fixtures();
    for (size_t i = 0; i < sizeof fill_source_bytes / 4; ++i) {
        fill_source_bytes[i * 4] = (unsigned char)(i % 251);
        fill_source_bytes[i * 4 + 1] = (unsigned char)((i / 2240) % 241);
        fill_source_bytes[i * 4 + 2] = 113;
        fill_source_bytes[i * 4 + 3] = 255;
    }
    for (int y = 0; y < 10; ++y) for (int x = 0; x < 8; ++x)
        fill_mask_bytes[y * 8 + x] = x == 0 || y == 0 || x == 7 || y == 9 ? 127 : 255;
    /* Settings placement survives showcase shutdown. Replay the same initial
     * geometry, not the final 2x window left behind by the timing series. */
    if (batch_timer_available) settings_report_checkpoint(0);
    run_scenes(frames, warmup);
    cpu_work_close();
    if (cpu_work_error) fprintf(stderr, "CPU_WORK unavailable: %s\n", strerror(cpu_work_error));
    if (retained_capture_only) FATAL(native_passed + native_failed == 1);
    if (batch_timer_available) {
        settings_report_checkpoint(1);
        native_profile_only = 1;
        run_scenes(frames, warmup);
        native_profile_only = 0;
    }
    rmgui_font_fini(&font);
    free(font_data);

    size_t total = retained_capture_only ? 1 : row_count;
    fputs("\n]", json);
    if (!retained_capture_only) json_census();
    fprintf(json, ",\"summary\":{\"scenes\":%zu,\"passed\":%zu,\"failed\":%zu,\"refused\":%zu,"
        "\"capacity\":%zu,\"errors\":%zu,\"timer_disjoint_samples\":%zu,\"sokol_errors\":%zu,"
        "\"native\":{\"passed\":%zu,\"refused\":%zu,\"capacity\":%zu,\"failed\":%zu,\"errors\":%zu}}}\n",
        total, total - failures - refused_scenes - capacity_skips - errors, failures, refused_scenes,
        capacity_skips, errors, timer_disjoint, sokol_errors,
        native_passed, native_refused, native_capacity, native_failed, native_errors);
    FATAL(fclose(json) == 0);
    batch_timers_close();
    if (retained_pipeline) pipeline_stats_close();
    if (thread_probe.enabled) {
        FATAL(thread_probe.total > 0 && thread_probe.count == 0);
        FATAL(thread_probe_cleanup() == 0);
    }
    context_close();

    printf("\n%-44s %-8s %10s %9s %9s %9s %9s %9s %9s %7s\n", "Native scene (median ms)", "status",
        "A:cpu+upl", "B:record", "C:prep", "C:cons", "D:e2e", "gpu(A)", "gpu(D)", "A/D");
    for (size_t i = 0; i < row_count; ++i) {
        const row_t *r = &rows[i];
        printf("%-44s %-8s %10.3f %9.3f %9.3f %9.3f %9.3f %9.3f %9.3f %7.2f\n", r->name, r->status,
            r->a, r->b, r->prepare, r->consume, r->d, r->gpu_a, r->gpu_d, r->d > 0 ? r->a / r->d : 0);
    }
    printf("SUMMARY scenes=%zu failed=%zu refused=%zu capacity=%zu errors=%zu sokol_errors=%zu "
        "timer=%s timer_disjoint=%zu\n", total, failures, refused_scenes, capacity_skips, errors, sokol_errors,
        timer_available ? "GL_TIME_ELAPSED_EXT" : "unavailable", timer_disjoint);
    free(readback_scratch); free(readback_pixels); free(reference_pixels); free(frame_pixels);
    free(big.resources); free(big.payload); free(big.commands);
    return failures || errors || sokol_errors || batch_diagnostic_failures ||
        native_failed || native_errors ? 1 : 0;
}
