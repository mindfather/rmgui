#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_TRACE_HOOKS
#define SOKOL_IMPL
#include <rmgui/gpu_mesh.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define TEST_MODEL_BYTES (8u * 1024u * 1024u)
#define TEST_INSTANCE_BYTES (1024u * 1024u)
/* Full-edge maxima include different outline/AA algorithms; interior and
 * feature errors additionally constrain shading, atlas and ordering parity. */
#define GPU_MESH_MAX_INTERIOR_MAE 0.1
static unsigned failures, passes, log_errors;
static unsigned allocation_calls, release_calls;
static int watch_allocations;
static const char *output_directory = "/tmp/GpuMesh/direct";
static FILE *table;
static const rmgui_gpu_desc_t description = {
    .color_format = SG_PIXELFORMAT_SRGB8A8,
    .depth_format = SG_PIXELFORMAT_DEPTH, .sample_count = 1
};
static sg_shader sentinel_shader;
static sg_pipeline sentinel_pipeline;
static sg_buffer sentinel_vertices;
#ifdef __EMSCRIPTEN__
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
#else
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface pbuffer = EGL_NO_SURFACE;
#endif

#ifdef RMGUI_GPU_MESH_WRAP_ALLOC
void *__real_malloc(size_t size);
void *__real_calloc(size_t count, size_t size);
void *__real_realloc(void *pointer, size_t size);
void __real_free(void *pointer);
void *__wrap_malloc(size_t size)
{
    if (watch_allocations) ++allocation_calls;
    return __real_malloc(size);
}
void *__wrap_calloc(size_t count, size_t size)
{
    if (watch_allocations) ++allocation_calls;
    return __real_calloc(count, size);
}
void *__wrap_realloc(void *pointer, size_t size)
{
    if (watch_allocations) ++allocation_calls;
    return __real_realloc(pointer, size);
}
void __wrap_free(void *pointer)
{
    if (watch_allocations) ++release_calls;
    __real_free(pointer);
}
#endif

static void result(const char *name, int good)
{
    printf("%s %s\n", good ? "PASS" : "FAIL", name);
    if (good) ++passes; else ++failures;
}

static void code(const char *name, rmgui_gpu_result_t actual, rmgui_gpu_result_t expected)
{
    if (actual != expected) printf("  actual=%d expected=%d\n", actual, expected);
    result(name, actual == expected);
}

static void *allocate(size_t size)
{
    void *pointer = calloc(1, size);
    if (!pointer) { fprintf(stderr, "allocation failed: %zu\n", size); exit(1); }
    return pointer;
}

static void logger(const char *tag, uint32_t level, uint32_t item,
                   const char *message, uint32_t line, const char *file, void *user)
{
    (void)user;
    if (level <= 1) ++log_errors;
    fprintf(stderr, "%s level=%u item=%u %s (%s:%u)\n", tag,
            (unsigned)level, (unsigned)item, message ? message : "",
            file ? file : "", (unsigned)line);
}

static int context_open(void)
{
#ifdef __EMSCRIPTEN__
    EmscriptenWebGLContextAttributes attr;
    emscripten_webgl_init_context_attributes(&attr);
    attr.majorVersion = 2; attr.minorVersion = 0;
    attr.alpha = EM_TRUE; attr.depth = EM_TRUE;
    attr.stencil = EM_FALSE; attr.antialias = EM_FALSE;
    context = emscripten_webgl_create_context("#canvas", &attr);
    if (context <= 0 || emscripten_webgl_make_context_current(context) != EMSCRIPTEN_RESULT_SUCCESS)
        return 0;
#else
    EGLConfig config;
    EGLint count = 0, major = 0, minor = 0;
    const EGLint config_attr[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
#if defined(SOKOL_GLES3)
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
#else
        EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
#endif
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
        EGL_ALPHA_SIZE, 8, EGL_NONE
    };
    const EGLint surface_attr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
#if defined(SOKOL_GLES3)
    const EGLint context_attr[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
#else
    const EGLint context_attr[] = {EGL_CONTEXT_MAJOR_VERSION, 4,
        EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK,
        EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
#endif
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform_display =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (platform_display)
        display = platform_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) return 0;
    printf("EGL version=%d.%d\n", major, minor);
    if (!eglBindAPI(
#if defined(SOKOL_GLES3)
        EGL_OPENGL_ES_API
#else
        EGL_OPENGL_API
#endif
        )) return 0;
    if (!eglChooseConfig(display, config_attr, &config, 1, &count) || count != 1) return 0;
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attr);
    if (context == EGL_NO_CONTEXT) return 0;
    pbuffer = eglCreatePbufferSurface(display, config, surface_attr);
    if (pbuffer == EGL_NO_SURFACE || !eglMakeCurrent(display, pbuffer, pbuffer, context)) return 0;
#endif
    printf("GL version=%s\nGL renderer=%s\nGL vendor=%s\n",
           (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER),
           (const char *)glGetString(GL_VENDOR));
    return 1;
}

static void context_close(void)
{
#ifdef __EMSCRIPTEN__
    if (context > 0) emscripten_webgl_destroy_context(context);
#else
    if (display != EGL_NO_DISPLAY) {
        (void)eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (pbuffer != EGL_NO_SURFACE) (void)eglDestroySurface(display, pbuffer);
        if (context != EGL_NO_CONTEXT) (void)eglDestroyContext(display, context);
        (void)eglTerminate(display);
    }
#endif
}

static void copy_instance(rmgui_mesh_instance_t *out, const rmgui_mesh_instance_t *source)
{
    memcpy(out, source, source->storage_size);
#define REBASE(field) out->field = (void *)((uint8_t *)out + ((const uint8_t *)source->field - (const uint8_t *)source))
    REBASE(world); REBASE(scratch); REBASE(uv); REBASE(visible);
#undef REBASE
}

typedef struct {
    int size;
    sg_image color, depth;
    sg_view color_view, depth_view;
    rmgui_fb_t cpu;
    unsigned char *gpu;
    void *scratch;
    size_t scratch_size;
} target_t;

static int target_create(target_t *t, int size, const rmgui_mesh_model_t *model)
{
    memset(t, 0, sizeof *t);
    t->size = size;
    t->gpu = allocate((size_t)size * (size_t)size * 4);
    if (rmgui_fb_alloc(&t->cpu, size, size) != 0) return 0;
    t->scratch_size = rmgui_mesh_scratch_size(model, size, size, 2);
    t->scratch = allocate(t->scratch_size ? t->scratch_size : 1);
    t->color = sg_make_image(&(sg_image_desc){.width = size, .height = size,
        .pixel_format = description.color_format, .sample_count = 1,
        .usage.color_attachment = true});
    t->depth = sg_make_image(&(sg_image_desc){.width = size, .height = size,
        .pixel_format = description.depth_format, .sample_count = 1,
        .usage.depth_stencil_attachment = true});
    if (sg_query_image_state(t->color) != SG_RESOURCESTATE_VALID ||
        sg_query_image_state(t->depth) != SG_RESOURCESTATE_VALID) return 0;
    t->color_view = sg_make_view(&(sg_view_desc){.color_attachment.image = t->color});
    t->depth_view = sg_make_view(&(sg_view_desc){.depth_stencil_attachment.image = t->depth});
    return sg_query_view_state(t->color_view) == SG_RESOURCESTATE_VALID &&
           sg_query_view_state(t->depth_view) == SG_RESOURCESTATE_VALID;
}

static void target_destroy(target_t *t)
{
    if (t->depth_view.id) sg_destroy_view(t->depth_view);
    if (t->color_view.id) sg_destroy_view(t->color_view);
    if (t->depth.id) sg_destroy_image(t->depth);
    if (t->color.id) sg_destroy_image(t->color);
    rmgui_fb_free(&t->cpu); free(t->gpu); free(t->scratch);
}

static rmgui_rect_t bounds(const target_t *t)
{
    return (rmgui_rect_t){0, 0, t->size, t->size};
}

static void target_begin(const target_t *t)
{
    sg_begin_pass(&(sg_pass){
        .attachments.colors[0] = t->color_view,
        .attachments.depth_stencil = t->depth_view,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE, .clear_value = {0, 0, 0, 0}},
        .action.depth = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_DONTCARE, .clear_value = 1.0f}
    });
}

static void target_finish(target_t *t)
{
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, t->size, t->size, GL_RGBA, GL_UNSIGNED_BYTE, t->gpu);
    sg_end_pass(); sg_commit();
    size_t row = (size_t)t->size * 4;
    for (int y = 0; y < t->size / 2; ++y)
        for (size_t x = 0; x < row; ++x) {
            size_t a = (size_t)y * row + x, b = (size_t)(t->size - 1 - y) * row + x;
            unsigned char tmp = t->gpu[a]; t->gpu[a] = t->gpu[b]; t->gpu[b] = tmp;
        }
}

static int cpu_paint(target_t *t, const rmgui_mesh_instance_t *instance,
                     const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style)
{
    rmgui_fb_clear(&t->cpu, (rmgui_color_t){0, 0, 0, 0});
    return rmgui_mesh_paint(&t->cpu, bounds(t), bounds(t), instance, camera, style,
                            t->scratch, t->scratch_size) == RMGUI_MESH_OK;
}

static void save_bytes(const char *name, const char *suffix, const void *bytes, size_t size)
{
    char path[512];
    int n = snprintf(path, sizeof path, "%s/%s%s", output_directory, name, suffix);
    if (n < 0 || (size_t)n >= sizeof path) { result("artifact-path", 0); return; }
    FILE *file = fopen(path, "wb");
    if (!file) { result("artifact-open", 0); return; }
    int good = fwrite(bytes, 1, size, file) == size;
    if (fclose(file) != 0) good = 0;
    result(path, good);
}

typedef struct {
    unsigned maximum[4], interior_maximum[4];
    int size;
    double mae, iou, interior_mae;
    size_t interior_pixels;
} metrics_t;

static metrics_t measure(const unsigned char *gpu, const unsigned char *cpu, int size)
{
    metrics_t m = {.size = size};
    size_t intersection = 0, union_count = 0;
    double sum = 0, interior_sum = 0;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            size_t p = ((size_t)y * (size_t)size + (size_t)x) * 4;
            int a = gpu[p+3] >= 128, b = cpu[p+3] >= 128;
            intersection += a && b; union_count += a || b;
            int interior = x >= 2 && y >= 2 && x < size-2 && y < size-2 && cpu[p+3] == 255;
            for (int dy = -2; interior && dy <= 2; ++dy)
                for (int dx = -2; interior && dx <= 2; ++dx) {
                    size_t q = ((size_t)(y+dy) * (size_t)size + (size_t)(x+dx)) * 4;
                    for (int c = 0; c < 4; ++c)
                        if (abs((int)cpu[q+(size_t)c] - cpu[p+(size_t)c]) > 2) interior = 0;
                }
            m.interior_pixels += (size_t)interior;
            for (int c = 0; c < 4; ++c) {
                unsigned d = (unsigned)abs((int)gpu[p+(size_t)c] - cpu[p+(size_t)c]);
                if (d > m.maximum[c]) m.maximum[c] = d;
                sum += d;
                if (interior) {
                    interior_sum += d;
                    if (d > m.interior_maximum[c]) m.interior_maximum[c] = d;
                }
            }
        }
    m.mae = sum / ((double)size * size * 4);
    m.iou = union_count ? (double)intersection / (double)union_count : 0;
    m.interior_mae = m.interior_pixels ? interior_sum / ((double)m.interior_pixels * 4) : -1;
    return m;
}

static int within_bounds(metrics_t m)
{
    double maximum_mae = m.size == 48 ? 8.5 : (m.size == 64 ? 6.3 : 2.0);
    double minimum_iou = m.size == 48 ? 0.90 : (m.size == 64 ? 0.925 : 0.975);
    return m.maximum[0] <= 205 && m.maximum[1] <= 200 && m.maximum[2] <= 215 &&
           m.mae <= maximum_mae && m.iou >= minimum_iou &&
           (!m.interior_pixels || m.interior_mae <= GPU_MESH_MAX_INTERIOR_MAE);
}

/* Convert hardware encoded-premultiplied-linear RGB to the CPU framebuffer's
 * encoded-straight-over-transparent presentation. Alpha is unchanged. */
static void cpu_presentation(unsigned char *pixels, size_t bytes)
{
    for (size_t p = 0; p < bytes; p += 4) {
        float alpha = (float)pixels[p+3] / 255.0f;
        for (size_t c = 0; c < 3; ++c) {
            float value = (float)pixels[p+c] / 255.0f;
            value = value <= 0.04045f ? value / 12.92f : powf((value + 0.055f) / 1.055f, 2.4f);
            value = alpha > 0 ? fminf(1, value / alpha) : 0;
            value = value <= 0.0031308f ? 12.92f * value : 1.055f * powf(value, 1.0f / 2.4f) - 0.055f;
            unsigned channel = (unsigned)floorf(value * 255.0f + 0.5f);
            pixels[p+c] = (unsigned char)((channel * pixels[p+3] + 127u) / 255u);
        }
    }
}

static void compare(target_t *t, const char *name)
{
    size_t bytes = (size_t)t->size * (size_t)t->size * 4;
    save_bytes(name, "-gpu-hardware.raw", t->gpu, bytes);
    cpu_presentation(t->gpu, bytes);
    metrics_t m = measure(t->gpu, t->cpu.pixels, t->size);
    printf("METRIC %s max=%u,%u,%u,%u mae=%.6f iou=%.6f ",
           name, m.maximum[0], m.maximum[1], m.maximum[2], m.maximum[3], m.mae, m.iou);
    if (m.interior_pixels) printf("interior=%.6f pixels=%zu\n", m.interior_mae, m.interior_pixels);
    else puts("interior=N/A pixels=0");
    fprintf(table, "%s\t%d\t%u\t%u\t%u\t%u\t%.9f\t%.9f\t%.9f\t%zu\t%d\t%d\t%d\t%d\n",
            name, t->size, m.maximum[0], m.maximum[1], m.maximum[2], m.maximum[3],
            m.mae, m.iou, m.interior_mae, m.interior_pixels,
            m.interior_pixels ? (int)m.interior_maximum[0] : -1,
            m.interior_pixels ? (int)m.interior_maximum[1] : -1,
            m.interior_pixels ? (int)m.interior_maximum[2] : -1,
            m.interior_pixels ? (int)m.interior_maximum[3] : -1);
    if (t->size == 256) result("large-icon-has-flat-interior-samples", m.interior_pixels > 0);
    result(name, within_bounds(m));
    save_bytes(name, "-cpu.raw", t->cpu.pixels, bytes);
    save_bytes(name, "-gpu.raw", t->gpu, bytes);
    unsigned char *wrong = allocate(bytes);
    result("bounds-reject-missing-render", !within_bounds(measure(wrong, t->cpu.pixels, t->size)));
    for (size_t p = 0; p < bytes; p += 4) {
        for (size_t c = 0; c < 3; ++c) wrong[p+c] = (unsigned char)(255 - t->cpu.pixels[p+c]);
        wrong[p+3] = t->cpu.pixels[p+3];
    }
    result("bounds-reject-wrong-shading", !within_bounds(measure(wrong, t->cpu.pixels, t->size)));
    free(wrong);
}

static void feature_compare(target_t *t, const char *name, const unsigned char *correct,
                            const unsigned char *wrong)
{
    double actual_error = 0, wrong_error = 0;
    size_t pixels = 0, bytes = (size_t)t->size * (size_t)t->size * 4;
    for (size_t p = 0; p < bytes; p += 4) {
        unsigned delta = 0;
        for (size_t c = 0; c < 4; ++c) delta += (unsigned)abs((int)correct[p+c] - wrong[p+c]);
        if (delta < 64) continue;
        ++pixels;
        for (size_t c = 0; c < 4; ++c) {
            actual_error += abs((int)t->gpu[p+c] - correct[p+c]);
            wrong_error += abs((int)wrong[p+c] - correct[p+c]);
        }
    }
    printf("FEATURE %s pixels=%zu actual_l1=%.0f wrong_l1=%.0f ratio=%.6f\n",
           name, pixels, actual_error, wrong_error, wrong_error ? actual_error / wrong_error : 0);
    result(name, pixels > 0 && actual_error < wrong_error * 0.9);
}

static rmgui_gpu_result_t draw(rmgui_gpu_mesh_t *gpu, const rmgui_mesh_instance_t *instance,
                               const target_t *t, const rmgui_mesh_camera_t *camera,
                               const rmgui_mesh_style_t *style)
{
    unsigned allocations = allocation_calls, releases = release_calls;
    watch_allocations = 1;
    rmgui_gpu_result_t status = rmgui_gpu_mesh_draw(gpu, instance, bounds(t), bounds(t), camera, style);
    watch_allocations = 0;
    result("draw-no-allocation-or-free", allocation_calls == allocations && release_calls == releases);
    return status;
}

static int sentinel_setup(void)
{
#if defined(SOKOL_GLES3)
    const char *version = "#version 300 es\nprecision highp float;\n";
#else
    const char *version = "#version 430\n";
#endif
    char vs[256], fs[256];
    static const float vertices[] = {-1, -1, 3, -1, -1, 3};
    (void)snprintf(vs, sizeof vs, "%sin vec2 position;void main(){gl_Position=vec4(position,0,1);}", version);
    (void)snprintf(fs, sizeof fs, "%sout vec4 color;void main(){color=vec4(0,1,0,1);}", version);
    sentinel_shader = sg_make_shader(&(sg_shader_desc){.vertex_func.source = vs,
        .fragment_func.source = fs, .attrs[0] = {.base_type = SG_SHADERATTRBASETYPE_FLOAT,
            .glsl_name = "position"}});
    sentinel_vertices = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(vertices)});
    sentinel_pipeline = sg_make_pipeline(&(sg_pipeline_desc){.shader = sentinel_shader,
        .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2,
        .colors[0].pixel_format = SG_PIXELFORMAT_SRGB8A8,
        .depth.pixel_format = SG_PIXELFORMAT_DEPTH, .sample_count = 1});
    return sg_query_shader_state(sentinel_shader) == SG_RESOURCESTATE_VALID &&
           sg_query_buffer_state(sentinel_vertices) == SG_RESOURCESTATE_VALID &&
           sg_query_pipeline_state(sentinel_pipeline) == SG_RESOURCESTATE_VALID;
}

static void sentinel(int x)
{
    sg_apply_pipeline(sentinel_pipeline);
    sg_apply_viewport(x, 0, 2, 2, true);
    sg_apply_scissor_rect(x, 0, 2, 2, true);
    sg_apply_bindings(&(sg_bindings){.vertex_buffers[0] = sentinel_vertices});
    sg_draw(0, 3, 1);
}

static void invalid_cases(rmgui_gpu_mesh_t *gpu, const rmgui_mesh_model_t *model,
                          rmgui_mesh_instance_t *instance)
{
    target_t t = {0};
    rmgui_mesh_camera_t camera = rmgui_mesh_camera_default();
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    rmgui_mesh_instance_t *saved = allocate(TEST_INSTANCE_BYTES);
    copy_instance(saved, instance);
    if (!target_create(&t, 48, model)) { result("invalid-target", 0); goto done; }
    rmgui_gpu_mesh_t *created = NULL;
    code("create-null-output", rmgui_gpu_mesh_create(NULL, &description, model), RMGUI_GPU_E_ARGS);
    code("create-null-desc", rmgui_gpu_mesh_create(&created, NULL, model), RMGUI_GPU_E_ARGS);
    code("create-null-model", rmgui_gpu_mesh_create(&created, &description, NULL), RMGUI_GPU_E_ARGS);
    rmgui_gpu_desc_t unsupported = description;
    unsupported.depth_format = SG_PIXELFORMAT_RGBA8;
    code("create-nondepth-format", rmgui_gpu_mesh_create(&created, &unsupported, model), RMGUI_GPU_E_BACKEND);
    result("backend-refusal-preserves-output", created == NULL);
    code("draw-outside-region", draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_E_STATE);
    rmgui_gpu_mesh_begin(gpu, &(rmgui_gpu_frame_t){48, 48});
    code("begin-outside-host-pass", draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_E_STATE);
    target_begin(&t);
    code("create-inside-pass", rmgui_gpu_mesh_create(&created, &description, model), RMGUI_GPU_E_STATE);
    result("failed-create-preserves-output", created == NULL);
    rmgui_gpu_mesh_begin(gpu, NULL);
    code("begin-null-frame", draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_E_STATE);
    rmgui_gpu_mesh_begin(gpu, &(rmgui_gpu_frame_t){0, 48});
    code("begin-empty-frame", draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_E_STATE);
    rmgui_gpu_mesh_begin(gpu, &(rmgui_gpu_frame_t){48, 48});
    code("draw-null-owner", draw(NULL, instance, &t, &camera, &style), RMGUI_GPU_E_ARGS);
    code("draw-null-instance", draw(gpu, NULL, &t, &camera, &style), RMGUI_GPU_E_ARGS);
    code("draw-null-camera", draw(gpu, instance, &t, NULL, &style), RMGUI_GPU_E_ARGS);
    code("draw-null-style", draw(gpu, instance, &t, &camera, NULL), RMGUI_GPU_E_ARGS);
    for (unsigned fault = 0; fault < 12; ++fault) {
        rmgui_mesh_camera_t c = camera;
        rmgui_mesh_style_t s = style;
        copy_instance(instance, saved);
        switch (fault) {
        case 0: c.scale = NAN; break;
        case 1: c.scale = 0; break;
        case 2: memcpy(c.target, c.position, sizeof c.target); break;
        case 3: memset(c.up, 0, sizeof c.up); break;
        case 4: c.position[0] = INFINITY; break;
        case 5: instance->world[0][0] = NAN; break;
        case 6: instance->world[0][0] = instance->world[0][1] = instance->world[0][2] = 0; break;
        case 7: instance->world[0][3] = 1; break;
        case 8: s.light[0] = NAN; break;
        case 9: s.threshold[0] = 2; break;
        case 10: s.supersample = 3; break;
        default: instance->model = NULL; break;
        }
        char name[64];
        (void)snprintf(name, sizeof name, "invalid-preflight-%u", fault);
        code(name, draw(gpu, instance, &t, &c, &s), RMGUI_GPU_E_ARGS);
    }
    copy_instance(instance, saved);
    rmgui_mesh_model_t *other = allocate(TEST_MODEL_BYTES);
    memcpy(other, model, sizeof *other);
    instance->model = other;
    code("incompatible-instance", draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_E_ARGS);
    free(other); copy_instance(instance, saved);
    code("empty-destination", rmgui_gpu_mesh_draw(gpu, instance, (rmgui_rect_t){0}, bounds(&t), &camera, &style), RMGUI_GPU_E_ARGS);
    code("oversize-destination", rmgui_gpu_mesh_draw(gpu, instance,
        (rmgui_rect_t){0, 0, sg_query_limits().max_image_size_2d + 1, 48}, bounds(&t),
        &camera, &style), RMGUI_GPU_E_LIMIT);
    code("outside-clip-noop", rmgui_gpu_mesh_draw(gpu, instance, bounds(&t), (rmgui_rect_t){90, 90, 2, 2}, &camera, &style), RMGUI_GPU_OK);
    rmgui_gpu_mesh_end(gpu);
    code("draw-after-end", draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_E_STATE);
    target_finish(&t);
    size_t bytes = (size_t)t.size * (size_t)t.size * 4;
    int untouched = 1;
    for (size_t p = 0; p < bytes; ++p) if (t.gpu[p]) untouched = 0;
    result("all-refusals-preserve-target", untouched);
    target_begin(&t);
    sentinel(0);
    rmgui_gpu_mesh_begin(gpu, &(rmgui_gpu_frame_t){48, 48});
    code("state-handoff-mesh", draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_OK);
    rmgui_gpu_mesh_end(gpu);
    sentinel(46);
    target_finish(&t);
    const unsigned char green[] = {0, 255, 0, 255};
    result("host-state-reapplied-before-and-after", memcmp(t.gpu, green, 4) == 0 &&
           memcmp(t.gpu + 46 * 4, green, 4) == 0);
done:
    target_destroy(&t); free(saved);
}

static unsigned projection_state_calls;

static void projection_viewport(int x, int y, int width, int height, bool top, void *user)
{
    (void)x; (void)y; (void)width; (void)height; (void)top; (void)user;
    ++projection_state_calls;
}

static void projection_pipeline(sg_pipeline pipeline, void *user)
{
    (void)pipeline; (void)user; ++projection_state_calls;
}

static void projection_bindings(const sg_bindings *bindings, void *user)
{
    (void)bindings; (void)user; ++projection_state_calls;
}

static void projection_uniforms(int slot, const sg_range *data, void *user)
{
    (void)slot; (void)data; (void)user; ++projection_state_calls;
}

static void projection_draw(int base, int count, int instances, void *user)
{
    (void)base; (void)count; (void)instances; (void)user; ++projection_state_calls;
}

static void projection_cases(rmgui_gpu_mesh_t *gpu, rmgui_mesh_instance_t *instance)
{
    const rmgui_mesh_model_t *model = instance->model;
    target_t t = {0};
    if (!target_create(&t, 48, model)) {
        result("projection-target", 0); target_destroy(&t); return;
    }
    rmgui_mesh_camera_t camera = {{0,0,5},{0,0,0},{0,1,0},2.4e-37f};
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    style.outline_width = 4;
    sg_trace_hooks previous = sg_install_trace_hooks(&(sg_trace_hooks){
        .apply_viewport = projection_viewport, .apply_scissor_rect = projection_viewport,
        .apply_pipeline = projection_pipeline, .apply_bindings = projection_bindings,
        .apply_uniforms = projection_uniforms, .draw = projection_draw
    });
    for (unsigned fault = 0; fault < 5; ++fault) {
        for (uint32_t node = 0; node < instance->model->node_count; ++node) {
            instance->world[node][0] = instance->world[node][5] = 0.125f;
            instance->world[node][12] = 1;
            instance->world[node][13] = 0;
            instance->world[node][14] = 0;
        }
        rmgui_mesh_camera_t c = camera;
        rmgui_gpu_frame_t frame = {48, 48};
        if (fault == 1) frame.pass_w = 1;
        if (fault == 2) {
            frame.pass_h = 1;
            for (uint32_t node = 0; node < instance->model->node_count; ++node)
                instance->world[node][13] = 1;
        }
        if (fault == 3) {
            c.position[2] = 1.0e-40f; c.target[2] = -1; c.scale = 2.8f;
            instance->world[0][14] = -0.2f;
        }
        if (fault == 4) {
            c.position[2] = FLT_MAX * 0.5f; c.target[2] = 0; c.scale = 2.8f;
        }
        target_begin(&t);
        rmgui_gpu_mesh_begin(gpu, &frame);
        unsigned before = projection_state_calls, errors = log_errors;
        rmgui_gpu_result_t expected = fault == 0 || fault == 4 ? RMGUI_GPU_OK : RMGUI_GPU_E_ARGS;
        static const char *names[] = {"tiny-scale-finite-clip", "clip-x-overflow",
            "clip-y-overflow", "depth-projection-overflow", "finite-extreme-depth"};
        code(names[fault], draw(gpu, instance, &t, &c, &style), expected);
        result("projection-preflight-before-state-or-draw",
            expected == RMGUI_GPU_OK ? projection_state_calls > before : projection_state_calls == before);
        rmgui_gpu_mesh_end(gpu);
        target_finish(&t);
        int untouched = 1;
        for (size_t byte = 0; byte < (size_t)t.size * (size_t)t.size * 4; ++byte)
            if (t.gpu[byte]) untouched = 0;
        if (fault < 4) result("projection-clipped-or-refused-target-unchanged", untouched);
        result("projection-no-gl-or-sokol-error", glGetError() == GL_NO_ERROR && log_errors == errors);
    }
    (void)sg_install_trace_hooks(&previous);
    target_destroy(&t);
}

static void bounded_projection_cases(rmgui_gpu_mesh_t *gpu,
    const rmgui_mesh_model_t *model, const rmgui_mesh_instance_t *pose)
{
    if (model->vertex_count > UINT16_MAX) {
        result("bounded-projection-unused-vertex-capacity",0);
        return;
    }
    rmgui_mesh_model_t *wide = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_instance_t *a=allocate(TEST_INSTANCE_BYTES),*b=allocate(TEST_INSTANCE_BYTES);
    memcpy(wide,model,sizeof *wide);
    wide->storage_size = sizeof *wide;
    wide->vertices = allocate(((size_t)model->vertex_count + 1) * sizeof *wide->vertices);
    memcpy(wide->vertices, model->vertices, model->vertex_count * sizeof *wide->vertices);
    wide->vertices[wide->vertex_count++]=(rmgui_mesh_vertex_t){
        .position={FLT_MAX,FLT_MAX,FLT_MAX},.normal={1,0,0}};
    rmgui_gpu_mesh_t *fallback=NULL;
    target_t t={0};
    size_t bytes=64u*64u*4u;
    unsigned char *reference=allocate(bytes);
    rmgui_mesh_camera_t camera=rmgui_mesh_camera_default();
    rmgui_mesh_style_t style=rmgui_mesh_style_default();
    if (rmgui_gpu_mesh_create(&fallback,&description,wide)!=RMGUI_GPU_OK ||
        !target_create(&t,64, model)) {
        result("bounded-projection-fallback-fixture",0);
        goto done;
    }
    sg_trace_hooks previous=sg_install_trace_hooks(&(sg_trace_hooks){
        .apply_viewport=projection_viewport,.apply_scissor_rect=projection_viewport,
        .apply_pipeline=projection_pipeline,.apply_bindings=projection_bindings,
        .apply_uniforms=projection_uniforms,.draw=projection_draw});
    for (unsigned variant=0;variant<4;++variant) {
        copy_instance(a, pose);
        for (uint32_t node=0;node<model->node_count;++node) {
            if (variant==1) {
                for (unsigned i=0;i<3;++i) {
                    a->world[node][i]*=1.25f;
                    a->world[node][4+i]*=0.75f;
                }
            } else if (variant==2) {
                for (unsigned i=0;i<3;++i) a->world[node][i]*=1.0e-20f;
            } else if (variant==3) a->world[node][14]=100;
        }
        result("extended-pose-init", rmgui_mesh_instance_init(b, TEST_INSTANCE_BYTES, wide) == RMGUI_MESH_OK);
        memcpy(b->world, a->world, model->node_count * sizeof *a->world);
        memcpy(b->uv, a->uv, model->vertex_count * sizeof *a->uv);
        memcpy(b->visible, a->visible, model->node_count);
        b->uv[wide->vertex_count-1][0]=b->uv[wide->vertex_count-1][1]=0;
        rmgui_gpu_mesh_t *renderers[]={gpu,fallback};
        rmgui_mesh_instance_t *instances[]={a,b};
        for (unsigned path=0;path<2;++path) {
            target_begin(&t);
            rmgui_gpu_mesh_begin(renderers[path],&(rmgui_gpu_frame_t){64,64});
            unsigned before=projection_state_calls;
            code("bounded-projection-valid-or-behind-camera",
                draw(renderers[path],instances[path],&t,&camera,&style),
                variant==3 ? RMGUI_GPU_E_ARGS : RMGUI_GPU_OK);
            if (variant==3)
                result("bounded-negative-before-state-or-draw",before==projection_state_calls);
            rmgui_gpu_mesh_end(renderers[path]); target_finish(&t);
            if (!path) memcpy(reference,t.gpu,bytes);
            else result("bounded-and-strict-projection-byte-identical",
                !memcmp(reference,t.gpu,bytes));
        }
    }
    (void)sg_install_trace_hooks(&previous);
done:
    target_destroy(&t); rmgui_gpu_mesh_destroy(fallback);
    free(reference); free(b); free(a); free(wide->vertices); free(wide);
}

static int load_model(rmgui_mesh_model_t *model, const char *name)
{
    char path[256];
    (void)snprintf(path, sizeof path, "assets/tycoon/%s.glb", name);
    FILE *file = fopen(path, "rb");
    if (!file) { result(path, 0); return 0; }
    int good = fseek(file, 0, SEEK_END) == 0;
    long size = good ? ftell(file) : -1;
    good = good && size > 0 && (unsigned long)size <= UINT32_MAX && fseek(file, 0, SEEK_SET) == 0;
    unsigned char *bytes = good ? allocate((size_t)size) : NULL;
    if (good) good = fread(bytes, 1, (size_t)size, file) == (size_t)size;
    if (fclose(file) != 0) good = 0;
    if (good) good = rmgui_mesh_load(model, TEST_MODEL_BYTES, bytes, (size_t)size, NULL) == RMGUI_MESH_OK;
    free(bytes); result(path, good);
    return good;
}

static void image_cases(void)
{
    static const char *icons[] = {"start", "volume", "bell", "bug", "gear"};
    static const int sizes[] = {48, 64, 256};
    static const int counts[] = {0, 7, 12, 99};
    rmgui_mesh_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_instance_t *alternate = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_camera_t camera = rmgui_mesh_camera_default();
    for (size_t icon = 1; icon < COUNT(icons); ++icon) {
        if (!load_model(model, icons[icon])) continue;
        if (icon >= 3 && model->clip_count != 1) {
            result("hover-clip", 0); rmgui_mesh_release(model); continue;
        }
        rmgui_gpu_mesh_t *gpu = NULL;
        if (rmgui_gpu_mesh_create(&gpu, &description, model) != RMGUI_GPU_OK) {
            result("gpu-mesh-create", 0); rmgui_mesh_release(model); continue;
        }
        result("instance-init", rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK);
        if (icon == 1) invalid_cases(gpu, model, instance);
        if (icon == 1) bounded_projection_cases(gpu, model, instance);
        int states = icon == 1 ? 1 : icon == 2 ? 4 : 3;
        for (size_t size = 0; size < COUNT(sizes); ++size) {
            target_t t = {0};
            if (!target_create(&t, sizes[size], model)) {
                result("target-create", 0); target_destroy(&t); continue;
            }
            for (int state = 0; state < states; ++state) {
                result("pose-reset", rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK);
                rmgui_mesh_style_t style = rmgui_mesh_style_default();
                char name[128], frame[32];
                if (icon == 2) {
                    result("badge", rmgui_mesh_badge(instance, counts[state]) == RMGUI_MESH_OK);
                    (void)snprintf(frame, sizeof frame, "badge_%02d", counts[state]);
                } else if (icon >= 3 && state) {
                    result("hover-sample", rmgui_mesh_sample_clip(instance, 0,
                        model->clips[0].duration * (float)state / 4, 0) == RMGUI_MESH_OK);
                    (void)snprintf(frame, sizeof frame, "hover_%s", state == 1 ? "025" : "050");
                } else (void)snprintf(frame, sizeof frame, "rest");
                (void)snprintf(name, sizeof name, "%s_%d_%s", icons[icon], t.size, frame);
                result("cpu-oracle", cpu_paint(&t, instance, &camera, &style));
                target_begin(&t);
                rmgui_gpu_mesh_begin(gpu, &(rmgui_gpu_frame_t){t.size, t.size});
                code("gpu-draw", draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_OK);
                rmgui_gpu_mesh_end(gpu);
                target_finish(&t);
                compare(&t, name);
                if (icon == 2 && state && t.size == 256) {
                    size_t bytes = (size_t)t.size * (size_t)t.size * 4;
                    unsigned char *correct = allocate(bytes);
                    memcpy(correct, t.cpu.pixels, bytes);
                    copy_instance(alternate, instance);
                    result("counterfactual-hide-badge", rmgui_mesh_badge(alternate, 0) == RMGUI_MESH_OK);
                    result("counterfactual-cpu", cpu_paint(&t, alternate, &camera, &style));
                    feature_compare(&t, "reject-missing-badge", correct, t.cpu.pixels);
                    copy_instance(alternate, instance);
                    result("counterfactual-wrong-count", rmgui_mesh_badge(alternate, counts[state] == 99 ? 12 : 99) == RMGUI_MESH_OK);
                    result("counterfactual-cpu", cpu_paint(&t, alternate, &camera, &style));
                    feature_compare(&t, "reject-missing-or-wrong-atlas-digits", correct, t.cpu.pixels);
                    free(correct);
                }
            }
            target_destroy(&t);
        }
        rmgui_gpu_mesh_destroy(gpu); rmgui_mesh_release(model);
    }
    free(alternate); free(instance); free(model);
}

static void put_u32(unsigned char *destination, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) destination[i] = (unsigned char)(value >> (8 * i));
}

static void put_float(unsigned char *destination, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    put_u32(destination, bits);
}

/* Unequal red/blue alpha layers make reversed sorting noncommutative. This
 * independent analytical GLB is loaded once and shared by both renderers. */
static void ordering_case(void)
{
    static const char json[] =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0,1]}],"
        "\"nodes\":[{\"mesh\":0},{\"mesh\":1}],\"buffers\":[{\"byteLength\":280}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":96},"
        "{\"buffer\":0,\"byteOffset\":96,\"byteLength\":96},"
        "{\"buffer\":0,\"byteOffset\":192,\"byteLength\":64},"
        "{\"buffer\":0,\"byteOffset\":256,\"byteLength\":24}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":8,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":8,\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5126,\"count\":8,\"type\":\"VEC2\"},"
        "{\"bufferView\":3,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"},"
        "{\"bufferView\":3,\"byteOffset\":12,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"}],"
        "\"materials\":[{\"doubleSided\":true,\"alphaMode\":\"BLEND\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[1,0,0,0.5]}},"
        "{\"doubleSided\":true,\"alphaMode\":\"BLEND\",\"pbrMetallicRoughness\":{\"baseColorFactor\":[0,0,1,0.5]}}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},\"indices\":3,\"material\":0}]},"
        "{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},\"indices\":4,\"material\":1}]}]}";
    unsigned char glb[4096] = {0};
    size_t json_size = (sizeof json - 1 + 3) & ~(size_t)3;
    size_t length = 12 + 8 + json_size + 8 + 280;
    put_u32(glb, 0x46546c67); put_u32(glb+4, 2); put_u32(glb+8, (uint32_t)length);
    put_u32(glb+12, (uint32_t)json_size); put_u32(glb+16, 0x4e4f534a);
    memset(glb+20, ' ', json_size); memcpy(glb+20, json, sizeof json-1);
    put_u32(glb+20+json_size, 280); put_u32(glb+24+json_size, 0x004e4942);
    unsigned char *binary = glb+28+json_size;
    static const float xy[4][2] = {{-1,-1},{1,-1},{1,1},{-1,1}};
    static const unsigned indices[] = {0,1,2,0,2,3};
    for (unsigned vertex = 0; vertex < 8; ++vertex) {
        put_float(binary+vertex*12, xy[vertex%4][0]);
        put_float(binary+vertex*12+4, xy[vertex%4][1]);
        put_float(binary+vertex*12+8, vertex < 4 ? 0.2f : 0);
        put_float(binary+96+vertex*12+8, 1);
    }
    for (unsigned i = 0; i < 12; ++i) binary[256+i*2] = (unsigned char)(indices[i%6] + (i/6)*4);
    rmgui_mesh_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_gpu_mesh_t *gpu = NULL;
    target_t t = {0};
    rmgui_mesh_camera_t camera = {{0,0,5},{0,0,0},{0,1,0},2.8f};
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    style.outline_width = 0; style.rim_threshold = 0;
    for (int band = 0; band < 3; ++band)
        for (int channel = 0; channel < 3; ++channel) style.bands[band][channel] = 1;
    if (rmgui_mesh_load(model, TEST_MODEL_BYTES, glb, length, NULL) != RMGUI_MESH_OK ||
        rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) != RMGUI_MESH_OK ||
        rmgui_gpu_mesh_create(&gpu, &description, model) != RMGUI_GPU_OK ||
        !target_create(&t, 64, model)) {
        result("ordering-fixture", 0); goto done;
    }
    target_begin(&t);
    glClearColor(0.5f, 0.5f, 0.5f, 0.5f); glClear(GL_COLOR_BUFFER_BIT);
    target_finish(&t);
    printf("SRGB probe rgba=%u,%u,%u,%u expected=188,188,188,128\n",
           t.gpu[0], t.gpu[1], t.gpu[2], t.gpu[3]);
    result("host-srgb-linear-clear-encoded-readback", abs((int)t.gpu[0]-188) <= 1 &&
           abs((int)t.gpu[1]-188) <= 1 && abs((int)t.gpu[2]-188) <= 1 &&
           abs((int)t.gpu[3]-128) <= 1);
    result("ordering-cpu", cpu_paint(&t, instance, &camera, &style));
    target_begin(&t);
    rmgui_gpu_mesh_begin(gpu, &(rmgui_gpu_frame_t){64,64});
    code("ordering-gpu", draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_OK);
    rmgui_gpu_mesh_end(gpu); target_finish(&t);
    compare(&t, "ordering_64_near_red_first");
    unsigned char *correct = allocate(64*64*4);
    memcpy(correct, t.cpu.pixels, 64*64*4);
    instance->world[0][14] = -0.4f;
    result("ordering-counterfactual", cpu_paint(&t, instance, &camera, &style));
    feature_compare(&t, "reject-reversed-transparent-order", correct, t.cpu.pixels);
    free(correct);
    /* Match the depths exactly: blue was collected second and must still
     * blend over red when the sort keys tie. */
    instance->world[1][14] = 0.2f;
    instance->world[0][14] = 0;
    target_begin(&t);
    rmgui_gpu_mesh_begin(gpu, &(rmgui_gpu_frame_t){64,64});
    code("ordering-tied-depth-gpu", draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_OK);
    rmgui_gpu_mesh_end(gpu); target_finish(&t);
    const unsigned char *center = t.gpu + (32 * 64 + 32) * 4;
    result("ordering-tied-depth-stays-in-model-order", center[2] > center[0] && center[0] > 0);
    projection_cases(gpu, instance);
done:
    target_destroy(&t); rmgui_gpu_mesh_destroy(gpu);
    rmgui_mesh_release(model); free(instance); free(model);
}

static unsigned large_draw_calls;

static void large_trace_draw(int base, int count, int instances, void *user)
{
    (void)base; (void)count; (void)instances; (void)user;
    ++large_draw_calls;
}

static rmgui_gpu_result_t large_draw(rmgui_gpu_mesh_t *gpu,
                                     const rmgui_mesh_large_instance_t *instance,
                                     const target_t *t, const rmgui_mesh_camera_t *camera,
                                     const rmgui_mesh_style_t *style)
{
    unsigned allocations = allocation_calls, releases = release_calls;
    watch_allocations = 1;
    rmgui_gpu_result_t status = rmgui_gpu_mesh_large_draw(
        gpu, instance, bounds(t), bounds(t), camera, style);
    watch_allocations = 0;
    result("large-draw-no-allocation-or-free",
        allocation_calls == allocations && release_calls == releases);
    return status;
}

static int large_cpu(target_t *t, const rmgui_mesh_large_instance_t *instance,
                      const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style)
{
    rmgui_fb_clear(&t->cpu, (rmgui_color_t){0, 0, 0, 0});
    return rmgui_mesh_large_paint(&t->cpu, bounds(t), bounds(t), instance, camera,
                                  style, t->scratch, t->scratch_size) == RMGUI_MESH_OK;
}

static void large_scratch(target_t *t, const rmgui_mesh_large_model_t *model, int supersample)
{
    free(t->scratch);
    t->scratch_size = rmgui_mesh_large_scratch_size(model, t->size, t->size, supersample);
    t->scratch = allocate(t->scratch_size);
}

static void large_refusals(target_t *t, rmgui_gpu_mesh_t *gpu,
                            rmgui_mesh_large_instance_t *instance,
                            const rmgui_mesh_camera_t *camera,
                            const rmgui_mesh_style_t *style)
{
    size_t saved_bytes = instance->storage_size;
    void *saved = allocate(saved_bytes);
    memcpy(saved, instance, saved_bytes);
    sg_trace_hooks previous = sg_install_trace_hooks(&(sg_trace_hooks){
        .apply_viewport = projection_viewport, .apply_scissor_rect = projection_viewport,
        .apply_pipeline = projection_pipeline, .apply_bindings = projection_bindings,
        .apply_uniforms = projection_uniforms, .draw = projection_draw
    });
    target_begin(t);
    rmgui_gpu_mesh_begin(gpu, &(rmgui_gpu_frame_t){t->size, t->size});
    for (unsigned fault = 0; fault < 5; ++fault) {
        memcpy(instance, saved, saved_bytes);
        switch (fault) {
        case 0: instance->uv_offset[0][0] = NAN; break;
        case 1: instance->world[0][0] = NAN; break;
        case 2: instance->world[0][3] = 1; break;
        case 3: instance->world[0][0] = instance->world[0][1] = instance->world[0][2] = 0; break;
        default: instance->model = NULL; break;
        }
        unsigned before = projection_state_calls;
        code("large-invalid-pose", large_draw(gpu, instance, t, camera, style), RMGUI_GPU_E_ARGS);
        result("large-refusal-before-state-or-draw", before == projection_state_calls);
        memset(t->cpu.pixels, 73, (size_t)t->size * (size_t)t->size * 4);
        result("large-cpu-invalid-pose",
            rmgui_mesh_large_paint(&t->cpu, bounds(t), bounds(t), instance, camera,
                style, t->scratch, t->scratch_size) != RMGUI_MESH_OK);
        int untouched = 1;
        for (size_t b = 0; b < (size_t)t->size * (size_t)t->size * 4; ++b)
            if (t->cpu.pixels[b] != 73) untouched = 0;
        result("large-cpu-refusal-preserves-framebuffer", untouched);
    }
    memcpy(instance, saved, saved_bytes);
    result("large-cpu-short-scratch", rmgui_mesh_large_paint(&t->cpu,
        bounds(t), bounds(t), instance, camera, style, t->scratch,
        t->scratch_size - 1) == RMGUI_MESH_STORAGE);
    result("large-cpu-geometry-alias-refused", rmgui_mesh_large_paint(&t->cpu,
        bounds(t), bounds(t), instance, camera, style, instance->model->vertices,
        t->scratch_size) == RMGUI_MESH_ARGUMENT);
    rmgui_gpu_mesh_end(gpu);
    target_finish(t);
    int untouched = 1;
    for (size_t b = 0; b < (size_t)t->size * (size_t)t->size * 4; ++b)
        if (t->gpu[b]) untouched = 0;
    result("large-gpu-refusals-preserve-target", untouched);
    free(saved);
    (void)sg_install_trace_hooks(&previous);
}

static void globe_cases(void)
{
    FILE *file = fopen("assets/tycoon/start.glb", "rb");
    rmgui_mesh_large_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_large_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_gpu_mesh_t *gpu = NULL;
    unsigned char *bytes = NULL;
    if (!file) { result("globe-open", 0); goto done; }
    int good = fseek(file, 0, SEEK_END) == 0;
    long size = good ? ftell(file) : -1;
    good = good && size > 0 && (unsigned long)size <= UINT32_MAX &&
        fseek(file, 0, SEEK_SET) == 0;
    if (good) {
        bytes = allocate((size_t)size);
        good = fread(bytes, 1, (size_t)size, file) == (size_t)size;
    }
    if (fclose(file) != 0) good = 0;
    if (!good || rmgui_mesh_large_load(model, TEST_MODEL_BYTES, bytes, (size_t)size, NULL) != RMGUI_MESH_OK) {
        result("globe-load", 0); goto done;
    }
    if (model->clip_count != 1) {
        result("globe-hover-clip", 0); goto done;
    }
    result("globe-48612-triangles-88435-vertices", model->triangle_count == 48612 &&
        model->vertex_count == 88435);
    result("globe-two-opaque-surface-and-recess-draws", model->draw_count == 2 &&
        model->primitive_count == 2 && model->material_count == 2 &&
        model->materials[0].textured && !model->materials[0].blend &&
        !model->materials[1].textured && !model->materials[1].blend);
    result("globe-linear-repeat-srgb-atlas", model->atlas_linear &&
        model->atlas_repeat_u && model->atlas_repeat_v &&
        model->atlas.width == 512 && model->atlas.height == 256);
    if (rmgui_gpu_mesh_large_create(&gpu, &description, model) != RMGUI_GPU_OK) {
        result("globe-gpu-create", 0); goto done;
    }
    rmgui_mesh_camera_t camera = rmgui_mesh_camera_default();
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    style.outline_width = 0;
    style.supersample = 1;
    static const int sizes[] = {48, 64, 256};
    static const char *poses[] = {"rest", "hover_025", "hover_050"};
    for (size_t s = 0; s < COUNT(sizes); ++s) {
        target_t t = {0};
        if (!target_create(&t, sizes[s], NULL)) {
            result("globe-target", 0); target_destroy(&t); continue;
        }
        large_scratch(&t, model, style.supersample);
        result("globe-instance", rmgui_mesh_large_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK);
        if (!s) large_refusals(&t, gpu, instance, &camera, &style);
        for (size_t pose = 0; pose < COUNT(poses); ++pose) {
            result("globe-hover-sample", rmgui_mesh_large_sample_clip(instance, 0,
                model->clips[0].duration * (float)pose / 4.0f, 0) == RMGUI_MESH_OK);
            result("globe-cpu-oracle", large_cpu(&t, instance, &camera, &style));
            target_begin(&t);
            rmgui_gpu_mesh_begin(gpu, &(rmgui_gpu_frame_t){t.size, t.size});
            sg_trace_hooks previous = sg_install_trace_hooks(&(sg_trace_hooks){.draw = large_trace_draw});
            large_draw_calls = 0;
            code("globe-gpu-draw", large_draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_OK);
            result("globe-exactly-two-gpu-draws", large_draw_calls == 2);
            (void)sg_install_trace_hooks(&previous);
            rmgui_gpu_mesh_end(gpu); target_finish(&t);
            char name[80];
            (void)snprintf(name, sizeof name, "start_%d_%s", t.size, poses[pose]);
            compare(&t, name);
        }
        target_destroy(&t);
    }
done:
    rmgui_gpu_mesh_destroy(gpu);
    rmgui_mesh_large_release(model);
    free(bytes); free(instance); free(model);
}

static unsigned char linear_byte(float value)
{
    value = value <= 0.0031308f ? value * 12.92f :
        1.055f * powf(value, 1.0f / 2.4f) - 0.055f;
    return (unsigned char)floorf(value * 255.0f + 0.5f);
}

static void large_seam_cases(void)
{
    rmgui_mesh_large_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_large_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    model->node_count = model->mesh_count = model->primitive_count = model->material_count = 1;
    model->vertex_count = 88435;
    model->index_count = 6; model->triangle_count = 2; model->draw_count = 1;
    model->vertices = allocate((size_t)model->vertex_count * sizeof *model->vertices);
    model->indices = allocate(6 * sizeof *model->indices);
    model->atlas.width = model->atlas.height = 2; model->atlas.pixels = allocate(16);
    static const unsigned char atlas[] = {0,0,0,255, 255,0,0,255, 0,255,0,255, 255,255,255,255};
    memcpy(model->atlas.pixels, atlas, sizeof atlas);
    model->storage_size = sizeof *model;
    model->nodes = allocate(sizeof *model->nodes);
    model->primitives = allocate(sizeof *model->primitives);
    model->materials = allocate(sizeof *model->materials);
    model->nodes[0].name = "";
    model->nodes[0].parent = -1; model->nodes[0].mesh = 0;
    model->nodes[0].rotation[3] = 1;
    model->nodes[0].scale[0] = model->nodes[0].scale[1] = model->nodes[0].scale[2] = 1;
    model->primitives[0] = (rmgui_mesh_primitive_t){0, 88435, 0, 6, 0, 0};
    model->materials[0] = (rmgui_mesh_material_t){{1,1,1,1}, 1, 0, 1};
    static const float xy[4][2] = {{-1,-1},{1,-1},{1,1},{-1,1}};
    static const unsigned corners[] = {0,1,2,0,2,3};
    for (uint32_t v = 0; v < model->vertex_count; ++v) {
        model->vertices[v].normal[2] = 1;
        model->vertices[v].position[0] = 100;
    }
    for (unsigned v = 0; v < 4; ++v) {
        model->vertices[88431 + v].position[0] = xy[v][0];
        model->vertices[88431 + v].position[1] = xy[v][1];
    }
    for (unsigned i = 0; i < 6; ++i) model->indices[i] = 88431 + corners[i];
    rmgui_mesh_camera_t camera = {{0,0,5},{0,0,0},{0,1,0},2.8f};
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    style.outline_width = 0;
    for (int band = 0; band < 3; ++band)
        for (int channel = 0; channel < 3; ++channel) style.bands[band][channel] = 1;
    target_t t = {0};
    if (!target_create(&t, 64, NULL)) { result("u32-seam-target", 0); goto done; }
    large_scratch(&t, model, style.supersample);
    rmgui_gpu_mesh_t *refused = NULL;
    uint32_t valid_index = model->indices[5];
    model->indices[5] = model->vertex_count;
    code("large-invalid-u32-index", rmgui_gpu_mesh_large_create(&refused,
        &description, model), RMGUI_GPU_E_ARGS);
    result("large-create-refusal-preserves-output", refused == NULL);
    model->indices[5] = valid_index;
    model->index_count = (uint32_t)INT_MAX + 1u;
    code("large-over-limit", rmgui_gpu_mesh_large_create(&refused,
        &description, model), RMGUI_GPU_E_LIMIT);
    result("large-limit-preserves-output", refused == NULL);
    model->index_count = 6;
    static const struct {
        float u, v;
        int linear, repeat_u, repeat_v;
        float rgb[3];
    } cases[] = {
        {-0.25f, 0.25f, 0, 1, 1, {1,0,0}},
        {1.25f, 0.75f, 0, 1, 1, {0,1,0}},
        {0.75f, -0.25f, 0, 1, 1, {1,1,1}},
        {0.25f, 1.25f, 0, 1, 1, {0,0,0}},
        {-0.25f, 0.25f, 0, 0, 1, {0,0,0}},
        {0.75f, -0.25f, 0, 1, 0, {1,0,0}},
        {0.0f, 0.0f, 1, 1, 1, {0.5f,0.5f,0.25f}},
        {1.0f, 1.0f, 1, 1, 1, {0.5f,0.5f,0.25f}},
        {-1.0f, 2.0f, 1, 1, 1, {0.5f,0.5f,0.25f}},
        {0.0f, 0.0f, 1, 0, 0, {0,0,0}},
        {1.0f, 1.0f, 1, 0, 0, {1,1,1}},
        {0.5f, 0.5f, 1, 1, 1, {0.5f,0.5f,0.25f}}
    };
    for (size_t c = 0; c < COUNT(cases); ++c) {
        model->atlas_linear = cases[c].linear;
        model->atlas_repeat_u = cases[c].repeat_u;
        model->atlas_repeat_v = cases[c].repeat_v;
        rmgui_gpu_mesh_t *gpu = NULL;
        result("u32-seam-instance", rmgui_mesh_large_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK);
        instance->uv_offset[0][0] = cases[c].u;
        instance->uv_offset[0][1] = cases[c].v;
        code("u32-seam-create", rmgui_gpu_mesh_large_create(&gpu, &description, model), RMGUI_GPU_OK);
        if (!gpu) continue;
        result("u32-seam-cpu", large_cpu(&t, instance, &camera, &style));
        target_begin(&t);
        rmgui_gpu_mesh_begin(gpu, &(rmgui_gpu_frame_t){64,64});
        code("u32-seam-draw", large_draw(gpu, instance, &t, &camera, &style), RMGUI_GPU_OK);
        rmgui_gpu_mesh_end(gpu); target_finish(&t);
        size_t center = (32 * 64 + 32) * 4;
        int correct = t.cpu.pixels[center+3] == 255 && t.gpu[center+3] == 255;
        for (unsigned k = 0; k < 3; ++k) {
            int expected = linear_byte(cases[c].rgb[k]);
            if (abs((int)t.cpu.pixels[center+k] - expected) > 1 ||
                abs((int)t.gpu[center+k] - expected) > 1 ||
                abs((int)t.gpu[center+k] - t.cpu.pixels[center+k]) > 1)
                correct = 0;
        }
        char name[80];
        (void)snprintf(name, sizeof name, "u32-88435-vertices-seam-%zu-linear-%d-wrap-%d%d",
            c, cases[c].linear, cases[c].repeat_u, cases[c].repeat_v);
        result(name, correct);
        rmgui_gpu_mesh_destroy(gpu);
    }
done:
    target_destroy(&t);
    free(model->vertices); free(model->indices); free(model->nodes);
    free(model->primitives); free(model->materials);
    rmgui_mesh_large_release(model); free(instance); free(model);
}

/* ---- raster-to-texture: byte comparison against rmgui_mesh_large_paint ---- */

typedef struct {
    int max_diff, interior_max, exterior_max, edge_max, coverage_max;
    unsigned over_one, interior_pixels, interior_bad, exterior_pixels, exterior_bad;
    unsigned edge_pixels, edge_differing, coverage_flips, gpu_only, cpu_only;
    double iou;
} raster_metrics_t;

static unsigned char *read_file(const char *path, size_t *size)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    unsigned char *bytes = NULL;
    long length = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    if (length > 0 && fseek(file, 0, SEEK_SET) == 0) {
        bytes = allocate((size_t)length);
        if (fread(bytes, 1, (size_t)length, file) != (size_t)length) { free(bytes); bytes = NULL; }
    }
    fclose(file);
    *size = (size_t)length;
    return bytes;
}

static void raster_readback(const rmgui_gpu_mesh_raster_tile_t *tile, unsigned char *out)
{
    GLuint framebuffer = 0;
    sg_gl_image_info info = sg_gl_query_image_info(tile->image);
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           info.tex[info.active_slot], 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, tile->width, tile->height, GL_RGBA, GL_UNSIGNED_BYTE, out);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &framebuffer);
    sg_reset_state_cache();
}

static int channel_diff(const unsigned char *a, const unsigned char *b)
{
    int worst = 0;
    for (int c = 0; c < 4; ++c) {
        int d = abs((int)a[c] - (int)b[c]);
        if (d > worst) worst = d;
    }
    return worst;
}

/* Classes come from the CPU oracle's alpha: a pixel whose 3x3 neighbourhood is
 * all transparent is exterior, all opaque is interior, everything else is edge.
 * Interior and exterior must agree; edge differences are measured and split
 * into coverage flips (one side transparent) and shading differences. */
static raster_metrics_t raster_measure(const unsigned char *gpu, const unsigned char *cpu,
                                       int width, int height)
{
    raster_metrics_t m = {0};
    unsigned inter = 0, uni = 0;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const unsigned char *g = gpu + ((size_t)y * width + x) * 4;
            const unsigned char *c = cpu + ((size_t)y * width + x) * 4;
            int low = 255, high = 0;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
                    int a = cpu[((size_t)ny * width + nx) * 4 + 3];
                    if (a < low) low = a;
                    if (a > high) high = a;
                }
            int d = channel_diff(g, c);
            if (d > m.max_diff) m.max_diff = d;
            if (d > 1) ++m.over_one;
            if (g[3] && c[3]) ++inter;
            if (g[3] || c[3]) ++uni;
            if (high == 0) {
                ++m.exterior_pixels;
                if (d) ++m.exterior_bad;
                if (d > m.exterior_max) m.exterior_max = d;
            } else if (low == 255) {
                ++m.interior_pixels;
                if (d > 1) ++m.interior_bad;
                if (d > m.interior_max) m.interior_max = d;
            } else {
                ++m.edge_pixels;
                if (d) ++m.edge_differing;
                if (d > m.edge_max) m.edge_max = d;
                if (!g[3] != !c[3]) {
                    ++m.coverage_flips;
                    if (g[3]) ++m.gpu_only; else ++m.cpu_only;
                    if (d > m.coverage_max) m.coverage_max = d;
                }
            }
        }
    m.iou = uni ? (double)inter / (double)uni : 1.0;
    return m;
}

/* SwiftShader inside the browser is far slower than llvmpipe: WebGL2 runs a reduced
 * matrix (gate sizes, threshold sizes, every control and contract case). */
#ifdef __EMSCRIPTEN__
#define RASTER_QUICK 1
#else
#define RASTER_QUICK 0
#endif

static FILE *raster_table;

/* The scene pass evaluates the CPU's projection, edge test, weights, depth, slopes and cel
 * shading per sample, so the tile must equal the oracle byte for byte. Measured identical in
 * all 348 native cases (llvmpipe, OpenGL core and ES 3) and all 193 browser cases (Chrome
 * ANGLE on SwiftShader). The wrong-camera and wrong-outline controls must still fail it. */
static int raster_within_bounds(const raster_metrics_t *m)
{
    return m->max_diff == 0 && m->exterior_bad == 0 && m->coverage_flips == 0 &&
           m->iou >= 1.0 &&
           m->interior_pixels + m->exterior_pixels + m->edge_pixels > 0;
}

/* One comparison: oracle on a zeroed RGBA8 rect, GPU tile read back. Returns
 * the metrics; interior and exterior agreement is asserted by the caller. */
static raster_metrics_t raster_compare(rmgui_gpu_mesh_raster_t *raster,
                                       const rmgui_mesh_large_model_t *model,
                                       const rmgui_mesh_large_instance_t *instance,
                                       const char *name, int width, int height, rmgui_rect_t clip,
                                       const rmgui_mesh_camera_t *camera,
                                       const rmgui_mesh_style_t *style, int *rendered)
{
    raster_metrics_t none = {0};
    rmgui_fb_t fb;
    if (rmgui_fb_alloc(&fb, width, height) != 0) { result("raster-fb", 0); return none; }
    rmgui_fb_clear(&fb, (rmgui_color_t){0, 0, 0, 0});
    size_t scratch_size = rmgui_mesh_large_scratch_size(model, width, height, style->supersample);
    void *scratch = allocate(scratch_size);
    int oracle = rmgui_mesh_large_paint(&fb, (rmgui_rect_t){0, 0, width, height}, clip, instance,
                                        camera, style, scratch, scratch_size) == RMGUI_MESH_OK;
    result("raster-cpu-oracle", oracle);
    rmgui_gpu_result_t status = rmgui_gpu_mesh_raster_prepare(raster, instance, width, height,
                                                             clip, camera, style, rendered);
    unsigned char *gpu = allocate((size_t)width * (size_t)height * 4);
    rmgui_gpu_mesh_raster_tile_t tile;
    raster_metrics_t m = none;
    if (status == RMGUI_GPU_OK && rmgui_gpu_mesh_raster_tile(raster, &tile) == RMGUI_GPU_OK &&
        tile.width == width && tile.height == height && !tile.v_up) {
        raster_readback(&tile, gpu);
        m = raster_measure(gpu, fb.pixels, width, height);
        if (raster_table)
            fprintf(raster_table, "%s\t%d\t%d\t%d\t%d\t%u\t%d\t%u\t%u\t%d\t%u\t%u\t%u\t%u\t%u\t%.6f\n",
                    name, width, height, style->supersample, style->outline_width, m.over_one,
                    m.interior_max, m.interior_bad, m.exterior_bad, m.edge_max, m.edge_pixels,
                    m.edge_differing, m.coverage_flips, m.gpu_only, m.cpu_only, m.iou);
        printf("raster %-28s %3dx%-3d S%d o%d max=%d >1=%u interior(max=%d bad=%u/%u) "
               "exterior(bad=%u/%u) edge(%u px, differing=%u max=%d flips=%u gpu-only=%u "
               "cpu-only=%u) iou=%.5f\n", name, width, height, style->supersample,
               style->outline_width, m.max_diff, m.over_one, m.interior_max, m.interior_bad,
               m.interior_pixels, m.exterior_bad, m.exterior_pixels, m.edge_pixels,
               m.edge_differing, m.edge_max, m.coverage_flips, m.gpu_only, m.cpu_only, m.iou);
        if (m.exterior_bad || !raster_within_bounds(&m) || getenv("GPU_MESH_SAVE_ALL")) {
            save_bytes(name, ".gpu.rgba", gpu, (size_t)width * (size_t)height * 4);
            save_bytes(name, ".cpu.rgba", fb.pixels, (size_t)width * (size_t)height * 4);
        }
    } else {
        printf("raster %s prepare/tile status=%d\n", name, (int)status);
        result("raster-prepare", 0);
        m.max_diff = 255; m.interior_bad = m.exterior_bad = 1;
    }
    free(gpu); free(scratch); rmgui_fb_free(&fb);
    return m;
}

/* The tile must equal the oracle byte for byte; the controls prove the check can fail. */
static void raster_expect_exact(const char *name, const raster_metrics_t *m)
{
    char label[160];
    (void)snprintf(label, sizeof label, "raster-%s-byte-exact", name);
    result(label, raster_within_bounds(m));
}

static unsigned raster_uploads, raster_draws;

static void raster_count_upload(void *user) { (void)user; ++raster_uploads; }
static void raster_write_buffer(const sg_write_buffer_desc *d, void *u) { (void)d; raster_count_upload(u); }
static void raster_write_image(const sg_write_image_desc *d, void *u) { (void)d; raster_count_upload(u); }
static void raster_copy_buffer(const sg_copy_buffer_to_buffer_desc *d, void *u) { (void)d; raster_count_upload(u); }
static void raster_copy_image(const sg_copy_buffer_to_image_desc *d, void *u) { (void)d; raster_count_upload(u); }
static void raster_make_buffer(const sg_buffer_desc *d, sg_buffer b, void *u) { (void)d; (void)b; raster_count_upload(u); }
static void raster_make_image(const sg_image_desc *d, sg_image i, void *u) { (void)d; (void)i; raster_count_upload(u); }
static void raster_draw_hook(int base, int count, int instances, void *user)
{
    (void)base; (void)count; (void)instances; (void)user;
    ++raster_draws;
}

typedef struct {
    const char *file;
    rmgui_mesh_large_model_t *model;
    rmgui_mesh_large_instance_t *instance;
    rmgui_gpu_mesh_t *gpu;
    rmgui_gpu_mesh_raster_t *raster;
    unsigned char *bytes;
} raster_asset_t;

static int raster_asset_open(raster_asset_t *a, const char *file, int max_side, int max_ss,
                             int max_outline)
{
    memset(a, 0, sizeof *a);
    a->file = file;
    size_t size = 0;
    a->bytes = read_file(file, &size);
    a->model = allocate(TEST_MODEL_BYTES);
    a->instance = allocate(TEST_INSTANCE_BYTES);
    if (!a->bytes || rmgui_mesh_large_load(a->model, TEST_MODEL_BYTES, a->bytes, size, NULL) != RMGUI_MESH_OK ||
        rmgui_mesh_large_instance_init(a->instance, TEST_INSTANCE_BYTES, a->model) != RMGUI_MESH_OK ||
        rmgui_gpu_mesh_large_create(&a->gpu, &description, a->model) != RMGUI_GPU_OK) return 0;
    rmgui_gpu_mesh_raster_desc_t desc = {.max_width = max_side, .max_height = max_side,
        .max_supersample = max_ss, .max_outline_width = max_outline};
    rmgui_gpu_mesh_raster_caps_t caps;
    code("raster-query", rmgui_gpu_mesh_raster_query(a->gpu, &desc, &caps), RMGUI_GPU_OK);
    printf("raster-caps missing=%u max_side=%d bytes=%zu\n", caps.missing, caps.max_side, caps.bytes);
    code("raster-create", rmgui_gpu_mesh_raster_create(&a->raster, a->gpu, &desc), RMGUI_GPU_OK);
    return a->raster != NULL;
}

static void raster_asset_close(raster_asset_t *a)
{
    rmgui_gpu_mesh_raster_destroy(a->raster);
    rmgui_gpu_mesh_destroy(a->gpu);
    if (a->model) rmgui_mesh_large_release(a->model);
    free(a->bytes); free(a->instance); free(a->model);
}

static void raster_contract_cases(raster_asset_t *a, const rmgui_mesh_camera_t *camera)
{
    const float duration = a->model->clips[0].duration;
    rmgui_mesh_style_t style = rmgui_mesh_style_start_orb(1);
    style.outline_width = 1; style.outline.a = 255; style.supersample = 2;
    const rmgui_rect_t clip = {0, 0, 64, 64};
    int rendered = -1;
    sg_trace_hooks previous = sg_install_trace_hooks(&(sg_trace_hooks){
        .write_buffer_transient = raster_write_buffer, .write_buffer_unsealed = raster_write_buffer,
        .write_image_transient = raster_write_image, .write_image_unsealed = raster_write_image,
        .copy_buffer_to_buffer = raster_copy_buffer, .copy_buffer_to_image = raster_copy_image,
        .make_buffer = raster_make_buffer, .make_image = raster_make_image,
        .draw = raster_draw_hook});
    /* Fresh poses change every frame; none may re-upload geometry, atlas or tiles. */
    for (int k = 0; k < 6; ++k) {
        if (rmgui_mesh_large_sample_clip(a->instance, 0, duration * (0.1f + 0.13f * (float)k), 0) != RMGUI_MESH_OK)
            result("raster-contract-sample", 0);
        raster_uploads = raster_draws = 0;
        code("raster-fresh-pose-prepare", rmgui_gpu_mesh_raster_prepare(a->raster, a->instance,
            64, 64, clip, camera, &style, &rendered), RMGUI_GPU_OK);
        result("raster-fresh-pose-rendered", rendered == 1);
        result("raster-fresh-pose-no-upload-or-resource-creation", raster_uploads == 0);
        result("raster-fresh-pose-eight-draws", raster_draws == 8);
    }
    raster_uploads = raster_draws = 0;
    code("raster-unchanged-prepare", rmgui_gpu_mesh_raster_prepare(a->raster, a->instance,
        64, 64, clip, camera, &style, &rendered), RMGUI_GPU_OK);
    result("raster-unchanged-pose-does-no-work", rendered == 0 && raster_draws == 0 && raster_uploads == 0);
    (void)sg_install_trace_hooks(&previous);

    rmgui_gpu_mesh_raster_tile_t tile;
    unsigned char before[64 * 64 * 4], after[64 * 64 * 4];
    code("raster-tile", rmgui_gpu_mesh_raster_tile(a->raster, &tile), RMGUI_GPU_OK);
    result("raster-tile-size-and-orientation", tile.width == 64 && tile.height == 64 && !tile.v_up);
    raster_readback(&tile, before);
    rmgui_mesh_style_t wide = style; wide.outline_width = 5;
    rmgui_mesh_style_t samples = style; samples.supersample = 8;
    rmgui_mesh_camera_t bad_camera = *camera; bad_camera.scale = 0;
    code("raster-refuse-width", rmgui_gpu_mesh_raster_prepare(a->raster, a->instance, 193, 64, clip, camera, &style, &rendered), RMGUI_GPU_E_ARGS);
    code("raster-refuse-empty", rmgui_gpu_mesh_raster_prepare(a->raster, a->instance, 0, 64, clip, camera, &style, &rendered), RMGUI_GPU_E_ARGS);
    code("raster-refuse-outline-over-desc", rmgui_gpu_mesh_raster_prepare(a->raster, a->instance, 64, 64, clip, camera, &wide, &rendered), RMGUI_GPU_E_ARGS);
    code("raster-refuse-supersample-over-desc", rmgui_gpu_mesh_raster_prepare(a->raster, a->instance, 64, 64, clip, camera, &samples, &rendered), RMGUI_GPU_E_ARGS);
    code("raster-refuse-camera", rmgui_gpu_mesh_raster_prepare(a->raster, a->instance, 64, 64, clip, &bad_camera, &style, &rendered), RMGUI_GPU_E_ARGS);
    code("raster-refuse-null", rmgui_gpu_mesh_raster_prepare(a->raster, NULL, 64, 64, clip, camera, &style, &rendered), RMGUI_GPU_E_ARGS);
    rmgui_mesh_large_instance_t different_model = *a->instance;
    different_model.model = NULL;
    code("raster-refuse-model-at-retained-size", rmgui_gpu_mesh_raster_prepare(a->raster,
        &different_model, 64, 64, clip, camera, &style, &rendered), RMGUI_GPU_E_ARGS);
    float saved = a->instance->world[0][0];
    a->instance->world[0][0] = NAN;
    code("raster-refuse-invalid-dirty-pose", rmgui_gpu_mesh_raster_prepare(a->raster,
        a->instance, 64, 64, clip, camera, &style, &rendered), RMGUI_GPU_E_ARGS);
    a->instance->world[0][0] = saved;
    code("raster-previous-pose-still-retained", rmgui_gpu_mesh_raster_prepare(a->raster,
        a->instance, 64, 64, clip, camera, &style, &rendered), RMGUI_GPU_OK);
    result("raster-restored-pose-not-redrawn", rendered == 0);
    code("raster-tile-after-refusals", rmgui_gpu_mesh_raster_tile(a->raster, &tile), RMGUI_GPU_OK);
    raster_readback(&tile, after);
    result("raster-refusals-preserve-previous-tile", !memcmp(before, after, sizeof before));
    {
        target_t t = {0};
        result("raster-state-target", target_create(&t, 16, NULL));
        target_begin(&t);
        code("raster-refuse-inside-pass", rmgui_gpu_mesh_raster_prepare(a->raster, a->instance,
            64, 64, clip, camera, &style, &rendered), RMGUI_GPU_E_STATE);
        sg_end_pass(); sg_commit();
        target_destroy(&t);
    }
    rmgui_gpu_mesh_raster_caps_t caps;
    rmgui_gpu_mesh_raster_t *refused = (rmgui_gpu_mesh_raster_t *)(uintptr_t)0x1;
    rmgui_gpu_mesh_raster_desc_t desc = {.max_width = 192, .max_height = 192, .max_supersample = 4,
        .max_outline_width = 4, .memory_limit = 1024};
    code("raster-query-over-memory", rmgui_gpu_mesh_raster_query(a->gpu, &desc, &caps), RMGUI_GPU_OK);
    result("raster-query-reports-memory", (caps.missing & RMGUI_GPU_MESH_RASTER_NEEDS_MEMORY) &&
           caps.bytes > 1024);
    code("raster-create-over-memory", rmgui_gpu_mesh_raster_create(&refused, a->gpu, &desc), RMGUI_GPU_E_LIMIT);
    result("raster-create-failure-preserves-output", refused == (rmgui_gpu_mesh_raster_t *)(uintptr_t)0x1);
    desc.memory_limit = 0; desc.max_width = desc.max_height = 1 << 20;
    code("raster-query-over-size", rmgui_gpu_mesh_raster_query(a->gpu, &desc, &caps), RMGUI_GPU_OK);
    result("raster-query-reports-size", caps.missing & RMGUI_GPU_MESH_RASTER_NEEDS_SIZE);
    code("raster-create-over-size", rmgui_gpu_mesh_raster_create(&refused, a->gpu, &desc), RMGUI_GPU_E_LIMIT);
    desc.max_width = desc.max_height = 192; desc.max_supersample = 3;
    code("raster-query-bad-supersample", rmgui_gpu_mesh_raster_query(a->gpu, &desc, &caps), RMGUI_GPU_E_ARGS);
    desc.max_supersample = 2; desc.max_outline_width = 0;
    rmgui_gpu_mesh_raster_t *second = NULL;
    code("raster-second-raster-per-mesh", rmgui_gpu_mesh_raster_create(&second, a->gpu, &desc), RMGUI_GPU_OK);
    rmgui_gpu_mesh_raster_destroy(second);
}

static void raster_clip_cases(raster_asset_t *a, const rmgui_mesh_camera_t *camera)
{
    static const rmgui_rect_t clips[] = {
        {0, 0, 72, 72}, {10, 6, 40, 50}, {-8, -8, 30, 30}, {50, 50, 100, 100},
        {0, 0, 0, 72}, {0, 0, 72, -3}, {71, 71, 1, 1}, {100, 100, 5, 5}
    };
    rmgui_mesh_style_t style = rmgui_mesh_style_start_orb(1);
    style.outline_width = 2; style.outline.a = 255; style.supersample = 2;
    int rendered = 0;
    for (size_t c = 0; c < COUNT(clips); ++c) {
        char name[64];
        (void)snprintf(name, sizeof name, "start_72_clip%zu", c);
        if (rmgui_mesh_large_sample_clip(a->instance, 0, a->model->clips[0].duration * 0.3f, 0) != RMGUI_MESH_OK)
            result("raster-sample-clip", 0);
        raster_metrics_t m = raster_compare(a->raster, a->model, a->instance, name, 72, 72,
                                            clips[c], camera, &style, &rendered);
        raster_expect_exact(name, &m);
        if (clips[c].w <= 0 || clips[c].h <= 0 || clips[c].x >= 72 || clips[c].y >= 72)
            result("raster-empty-clip-is-transparent-black", m.interior_pixels == 0 && m.edge_pixels == 0 &&
                                                              m.exterior_pixels == 72u * 72u);
    }
}

/* The remaining repository assets: the bell's alpha-blended badge digits (textured
 * blend decals), the bug's blended membrane wings, and the gear. */
static void raster_asset_cases(const char *file, const char *label, const int *badges, size_t badge_count)
{
    raster_asset_t a;
    if (!raster_asset_open(&a, file, 96, 4, 2)) {
        result("raster-asset-open", 0); raster_asset_close(&a); return;
    }
    const float duration = a.model->clips[0].duration;
    rmgui_mesh_camera_t camera = rmgui_mesh_camera_default();
    static const int sizes[] = {48, 64, 96};
    int rendered = 0;
    for (size_t b = 0; b < badge_count; ++b)
        for (size_t z = 0; z < (RASTER_QUICK ? 1 : COUNT(sizes)); ++z)
            for (int ss = 1; ss <= 4; ss *= 2)
                for (int outline = 0; outline <= 2; outline += 2) {
                    rmgui_mesh_style_t style = rmgui_mesh_style_default();
                    style.outline_width = outline; style.supersample = ss; style.outline.a = 255;
                    if (rmgui_mesh_large_sample_clip(a.instance, 0, duration * 0.3f, 0) != RMGUI_MESH_OK ||
                        (badges[b] >= 0 && rmgui_mesh_large_badge(a.instance, badges[b]) != RMGUI_MESH_OK))
                        result("raster-asset-pose", 0);
                    char name[80];
                    (void)snprintf(name, sizeof name, "%s_b%d_%d_s%d_o%d", label, badges[b], sizes[z], ss, outline);
                    raster_metrics_t m = raster_compare(a.raster, a.model, a.instance, name, sizes[z],
                        sizes[z], (rmgui_rect_t){0, 0, sizes[z], sizes[z]}, &camera, &style, &rendered);
                    raster_expect_exact(name, &m);
                }
    raster_asset_close(&a);
}

/* The repository's volume asset at the client's gate sizes, orthographic side view. */
static void raster_volume_cases(void)
{
    raster_asset_t a;
    if (!raster_asset_open(&a, "assets/tycoon/volume.glb", 96, 4, 4)) {
        result("raster-volume-open", 0); raster_asset_close(&a); return;
    }
    rmgui_mesh_camera_t camera = {{-8, 0.05f, 0.36f}, {0, 0.05f, 0.36f}, {0, 1, 0}, 3.05f};
    static const int sizes[] = {32, 66, 72, 36, 48, 96};
    int rendered = 0;
    for (size_t z = 0; z < (RASTER_QUICK ? 3 : COUNT(sizes)); ++z)
        for (int ss = 1; ss <= 4; ss *= 2)
            for (int outline = 0; outline <= 2; ++outline) {
                rmgui_mesh_style_t style = rmgui_mesh_style_default();
                style.outline_width = outline; style.supersample = ss;
                char name[64];
                (void)snprintf(name, sizeof name, "volume_%d_s%d_o%d", sizes[z], ss, outline);
                raster_metrics_t m = raster_compare(a.raster, a.model, a.instance, name, sizes[z],
                    sizes[z], (rmgui_rect_t){0, 0, sizes[z], sizes[z]}, &camera, &style, &rendered);
                raster_expect_exact(name, &m);
            }
    raster_asset_close(&a);
}

/* Analytical control: an untextured flat quad whose edges sit at known sub-pixel
 * positions away from every sample centre, so GPU and CPU see identical samples
 * and the resolve, alpha rounding, sRGB quantisation, outline and clip must be
 * byte-exact. Deliberately wrong inputs must be detected. */
static void raster_control_cases(int decal)
{
    raster_asset_t a;
    memset(&a, 0, sizeof a);
    a.model = allocate(TEST_MODEL_BYTES);
    a.instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_large_model_t *model = a.model;
    model->node_count = model->mesh_count = 1;
    model->primitive_count = model->material_count = 2;
    model->vertex_count = 8; model->index_count = 12; model->triangle_count = 4; model->draw_count = 2;
    model->vertices = allocate(8 * sizeof *model->vertices);
    model->indices = allocate(12 * sizeof *model->indices);
    model->atlas.width = model->atlas.height = 2; model->atlas.pixels = allocate(16);
    for (int texel = 0; texel < 4; ++texel) {
        static const unsigned char tint[4] = {255, 210, 120, 255};
        memcpy((unsigned char *)model->atlas.pixels + texel * 4, tint, 4);
    }
    model->storage_size = sizeof *model;
    model->nodes = allocate(sizeof *model->nodes);
    model->primitives = allocate(2 * sizeof *model->primitives);
    model->materials = allocate(2 * sizeof *model->materials);
    model->nodes[0].name = "";
    model->nodes[0].parent = -1; model->nodes[0].mesh = 0;
    model->nodes[0].rotation[3] = 1;
    model->nodes[0].scale[0] = model->nodes[0].scale[1] = model->nodes[0].scale[2] = 1;
    model->primitives[0] = (rmgui_mesh_primitive_t){0, 4, 0, 6, 0, 0};
    model->primitives[1] = (rmgui_mesh_primitive_t){4, 4, 6, 6, 1, 0};
    model->materials[0] = (rmgui_mesh_material_t){{0.7f, 0.35f, 0.2f, 1}, 1, 0, 0};
    model->materials[1] = (rmgui_mesh_material_t){{0.15f, 0.55f, 0.85f, 0.5f}, 1, 1, decal};
    static const float xy[8][3] = {
        {-0.9f, -0.8f, 0}, {0.9f, -0.8f, 0}, {0.9f, 0.85f, 0}, {-0.9f, 0.85f, 0},
        {-0.3f, -0.2f, 0.5f}, {0.95f, -0.2f, 0.5f}, {0.95f, 0.7f, 0.5f}, {-0.3f, 0.7f, 0.5f}};
    static const unsigned corners[] = {0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7};
    for (unsigned v = 0; v < 8; ++v) {
        model->vertices[v].normal[2] = 1;
        for (int axis = 0; axis < 3; ++axis) model->vertices[v].position[axis] = xy[v][axis];
    }
    for (unsigned i = 0; i < 12; ++i) model->indices[i] = corners[i];
    int good = rmgui_mesh_large_instance_init(a.instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK &&
               rmgui_gpu_mesh_large_create(&a.gpu, &description, model) == RMGUI_GPU_OK;
    rmgui_gpu_mesh_raster_desc_t desc = {.max_width = 64, .max_height = 64, .max_supersample = 4,
        .max_outline_width = 4};
    result("raster-control-create", good && rmgui_gpu_mesh_raster_create(&a.raster, a.gpu, &desc) == RMGUI_GPU_OK);
    if (a.raster) {
        rmgui_mesh_camera_t camera = {{0, 0, 5}, {0, 0, 0}, {0, 1, 0}, 2.8f};
        rmgui_mesh_style_t style = rmgui_mesh_style_default();
        for (int band = 0; band < 3; ++band)
            for (int channel = 0; channel < 3; ++channel) style.bands[band][channel] = 1;
        style.outline.a = 255;
        int rendered = 0;
        static const int sizes[][2] = {{64, 64}, {40, 56}, {33, 48}};
        for (size_t z = 0; z < COUNT(sizes); ++z)
            for (int ss = 1; ss <= 4; ss *= 2)
                for (int outline = 0; outline <= 4; outline = outline ? outline * 2 : 1) {
                    style.supersample = ss; style.outline_width = outline;
                    char name[64];
                    (void)snprintf(name, sizeof name, "%s_%dx%d_s%d_o%d", decal ? "decal" : "control",
                                   sizes[z][0], sizes[z][1], ss, outline);
                    raster_metrics_t m = raster_compare(a.raster, model, a.instance, name, sizes[z][0],
                        sizes[z][1], (rmgui_rect_t){0, 0, sizes[z][0], sizes[z][1]}, &camera, &style, &rendered);
                    raster_expect_exact(name, &m);
                }
        style.supersample = 4; style.outline_width = 2;
        raster_metrics_t partial = raster_compare(a.raster, model, a.instance, "control_clip", 64, 64,
            (rmgui_rect_t){9, 5, 41, 37}, &camera, &style, &rendered);
        raster_expect_exact("control_clip", &partial);
        /* Controls: the metric must reject deliberately wrong GPU input. */
        raster_metrics_t good_case = raster_compare(a.raster, model, a.instance, "control_reference", 64, 64,
            (rmgui_rect_t){0, 0, 64, 64}, &camera, &style, &rendered);
        rmgui_mesh_camera_t wrong_camera = camera; wrong_camera.scale = 2.8f * 1.02f;
        rmgui_gpu_mesh_raster_tile_t tile;
        unsigned char *wrong = allocate(64 * 64 * 4), *right = allocate(64 * 64 * 4);
        (void)rmgui_gpu_mesh_raster_prepare(a.raster, a.instance, 64, 64, (rmgui_rect_t){0, 0, 64, 64}, &camera, &style, &rendered);
        (void)rmgui_gpu_mesh_raster_tile(a.raster, &tile); raster_readback(&tile, right);
        (void)rmgui_gpu_mesh_raster_prepare(a.raster, a.instance, 64, 64, (rmgui_rect_t){0, 0, 64, 64}, &wrong_camera, &style, &rendered);
        (void)rmgui_gpu_mesh_raster_tile(a.raster, &tile); raster_readback(&tile, wrong);
        raster_metrics_t scale_control = raster_measure(wrong, right, 64, 64);
        result("raster-control-wrong-camera-detected", good_case.max_diff == 0 && scale_control.max_diff > 0 &&
               (scale_control.edge_differing > 0 || scale_control.coverage_flips > 0));
        rmgui_mesh_style_t wrong_style = style; wrong_style.outline_width = 3;
        (void)rmgui_gpu_mesh_raster_prepare(a.raster, a.instance, 64, 64, (rmgui_rect_t){0, 0, 64, 64}, &camera, &wrong_style, &rendered);
        (void)rmgui_gpu_mesh_raster_tile(a.raster, &tile); raster_readback(&tile, wrong);
        scale_control = raster_measure(wrong, right, 64, 64);
        result("raster-control-wrong-outline-detected", scale_control.max_diff > 0 && scale_control.coverage_flips > 0);
        free(wrong); free(right);
    }
    rmgui_gpu_mesh_raster_destroy(a.raster);
    rmgui_gpu_mesh_destroy(a.gpu);
    free(model->vertices); free(model->indices); free(model->nodes);
    free(model->primitives); free(model->materials);
    rmgui_mesh_large_release(model); free(a.instance); free(model);
}

static void raster_start_cases(void)
{
    raster_asset_t a;
    if (!raster_asset_open(&a, "assets/tycoon/start.glb", 192, 4, 4)) {
        result("raster-start-open", 0); raster_asset_close(&a); return;
    }
    const float duration = a.model->clips[0].duration;
    rmgui_mesh_camera_t camera = rmgui_mesh_camera_default();
    int rendered = 0;
    char name[96];
    static const float phase[] = {0, 0.25f, 0.5f, 0.75f, 7.0f / 60.0f / 4.0f};
    static const int gate[][2] = {{36, 36}, {72, 72}};
    for (size_t s = 0; s < COUNT(gate); ++s)
        for (int orb = 0; orb < (RASTER_QUICK ? 1 : 3); ++orb)
            for (size_t p = 0; p < COUNT(phase); ++p) {
                rmgui_mesh_style_t style = rmgui_mesh_style_start_orb(orb);
                style.outline_width = 0; style.supersample = 4;
                if (rmgui_mesh_large_sample_clip(a.instance, 0, duration * phase[p], 0) != RMGUI_MESH_OK)
                    result("raster-sample-clip", 0);
                (void)snprintf(name, sizeof name, "start_%d_orb%d_pose%zu", gate[s][0], orb, p);
                raster_metrics_t m = raster_compare(a.raster, a.model, a.instance, name,
                    gate[s][0], gate[s][1], (rmgui_rect_t){0, 0, gate[s][0], gate[s][1]},
                    &camera, &style, &rendered);
                raster_expect_exact(name, &m);
            }
    for (int ss = 1; ss <= 4; ss *= 2)
        for (int outline = 0; outline <= 4; outline = outline ? outline * 2 : 1)
            for (size_t z = 0; z < (RASTER_QUICK ? 3 : 6); ++z) {
                static const int sizes[] = {32, 48, 66, 47, 96, 192};
                rmgui_mesh_style_t style = rmgui_mesh_style_start_orb(1);
                style.outline_width = outline; style.supersample = ss;
                style.outline.a = 255;
                if (rmgui_mesh_large_sample_clip(a.instance, 0, duration * 0.375f, 0) != RMGUI_MESH_OK)
                    result("raster-sample-clip", 0);
                (void)snprintf(name, sizeof name, "start_%d_s%d_o%d", sizes[z], ss, outline);
                raster_metrics_t m = raster_compare(a.raster, a.model, a.instance, name,
                    sizes[z], sizes[z], (rmgui_rect_t){0, 0, sizes[z], sizes[z]}, &camera,
                    &style, &rendered);
                raster_expect_exact(name, &m);
            }
    raster_clip_cases(&a, &camera);
    raster_contract_cases(&a, &camera);
    raster_asset_close(&a);
    raster_volume_cases();
    {
        static const int bell_badges[] = {0, 7, 42, 99};
        static const int none[] = {-1};
        raster_asset_cases("assets/tycoon/bell.glb", "bell", bell_badges, COUNT(bell_badges));
        raster_asset_cases("assets/tycoon/bug.glb", "bug", none, COUNT(none));
        raster_asset_cases("assets/tycoon/gear.glb", "gear", none, COUNT(none));
    }
    raster_control_cases(0);
    raster_control_cases(1);
}

int main(int argc, char **argv)
{
    int raster_only = 0;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--output") && i + 1 < argc) output_directory = argv[++i];
        else if (!strcmp(argv[i], "--raster-only")) raster_only = 1;
        else { fprintf(stderr, "usage: gpu_mesh [--raster-only] [--output EXISTING-DIRECTORY]\n"); return 2; }
    }
    char path[512];
    (void)snprintf(path, sizeof path, "%s/metrics.tsv", output_directory);
    table = fopen(path, "w");
    if (!table) { perror(path); return 1; }
    fprintf(table, "case\tsize\tmax_r\tmax_g\tmax_b\tmax_a\trgba_mae\talpha_iou\tinterior_mae\tinterior_pixels\tinterior_max_r\tinterior_max_g\tinterior_max_b\tinterior_max_a\n");
    (void)snprintf(path, sizeof path, "%s/raster.tsv", output_directory);
    raster_table = fopen(path, "w");
    if (!raster_table) { perror(path); return 1; }
    fprintf(raster_table, "case\twidth\theight\tsupersample\toutline\tover_1_lsb\tinterior_max\tinterior_bad\texterior_bad\tedge_max\tedge_pixels\tedge_differing\tcoverage_flips\tgpu_only\tcpu_only\talpha_iou\n");
    puts("BOUNDS maxRGBA<=205,200,215,255; size48 MAE<=8.5 IoU>=.90; size64 MAE<=6.3 IoU>=.925; size256 MAE<=2.0 IoU>=.975; selected flat-interior MAE<=.1");
    puts("GPU raw hardware bytes retained separately; parity RGB = encode(decode(hardwareRGB)/alpha)*alpha, matching CPU encoded-over-transparent presentation; alpha unchanged");
#ifdef RMGUI_GPU_MESH_WRAP_ALLOC
    result("allocation-link-wrappers-enabled", 1);
#else
    result("allocation-link-wrappers-required", 0);
#endif
    if (!context_open()) { result("host-context", 0); goto done; }
    sg_setup(&(sg_desc){.environment.defaults = {.color_format = SG_PIXELFORMAT_SRGB8A8,
        .depth_format = SG_PIXELFORMAT_DEPTH, .sample_count = 1}, .logger.func = logger});
    if (!sg_isvalid()) { result("sg-setup", 0); context_close(); goto done; }
    if (sentinel_setup()) {
        if (raster_only) raster_start_cases();
        else { ordering_case(); image_cases(); globe_cases(); large_seam_cases(); raster_start_cases(); }
    }
    else result("sentinel-setup", 0);
    result("host-gl-no-error", glGetError() == GL_NO_ERROR);
    if (sentinel_pipeline.id) sg_destroy_pipeline(sentinel_pipeline);
    if (sentinel_vertices.id) sg_destroy_buffer(sentinel_vertices);
    if (sentinel_shader.id) sg_destroy_shader(sentinel_shader);
    sg_shutdown(); context_close();
    result("sokol-no-error-logs", log_errors == 0);
done:
    if (fclose(table) != 0 || (raster_table && fclose(raster_table) != 0)) result("metrics-close", 0);
    printf("gpu-mesh: passed=%u failed=%u\n", passes, failures);
    return failures ? 1 : 0;
}
