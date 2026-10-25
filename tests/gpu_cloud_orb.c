#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_TRACE_HOOKS
#define SOKOL_IMPL
#include <rmgui/gpu_cloud_orb.h>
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

#ifdef __EMSCRIPTEN__
/* Preserve host readback bytes in the browser gate's dumped document. */
EM_JS(void, rmgui_gpu_test_export_raw,
    (const char *filename, const unsigned char *pixels, int length), {
    var name = UTF8ToString(filename);
    var bytes = HEAPU8.subarray(pixels, pixels + length);
    var binary = "";
    for (var i = 0; i < bytes.length; ++i) binary += String.fromCharCode(bytes[i]);
    var a = document.createElement("a");
    a.download = name;
    a.href = "data:application/octet-stream;base64," + btoa(binary);
    a.textContent = name;
    document.body.appendChild(a);
})
#endif

static unsigned failures, passes, log_errors, draw_calls, uniform_calls, state_calls;
static rmgui_gpu_cloud_orb_t *orb;
static const rmgui_gpu_desc_t desc = {
    .color_format = SG_PIXELFORMAT_RGBA8,
    .depth_format = SG_PIXELFORMAT_NONE, .sample_count = 1
};
#ifdef __EMSCRIPTEN__
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
#else
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface pbuffer = EGL_NO_SURFACE;
#endif

typedef struct {
    int size;
    sg_image image;
    sg_view attachment;
    unsigned char *pixels, *reference;
} target_t;

static void result(const char *name, int good)
{
    printf("%s %s\n", good ? "PASS" : "FAIL", name);
    if (good) ++passes; else ++failures;
}

static void code(const char *name, rmgui_gpu_result_t actual, rmgui_gpu_result_t expected)
{
    if (actual != expected) printf("  result=%d expected=%d\n", (int)actual, (int)expected);
    result(name, actual == expected);
}

static void logger(const char *tag, uint32_t level, uint32_t item,
    const char *message, uint32_t line, const char *file, void *user_data)
{
    (void)user_data;
    if (level <= 1) ++log_errors;
    fprintf(stderr, "%s level=%u item=%u %s (%s:%u)\n", tag, (unsigned)level,
        (unsigned)item, message ? message : "", file ? file : "", (unsigned)line);
}

static void trace_draw(int base, int count, int instances, void *data)
{
    (void)base; (void)count; (void)instances; (void)data;
    ++draw_calls;
}

static void trace_uniforms(int slot, const sg_range *range, void *data)
{
    (void)slot; (void)range; (void)data;
    ++uniform_calls;
}

static void trace_pipeline(sg_pipeline pipeline, void *data)
{
    (void)pipeline; (void)data;
    ++state_calls;
}

static void trace_bindings(const sg_bindings *bindings, void *data)
{
    (void)bindings; (void)data;
    ++state_calls;
}

static void trace_rect(int x, int y, int width, int height, bool top_left, void *data)
{
    (void)x; (void)y; (void)width; (void)height; (void)top_left; (void)data;
    ++state_calls;
}

static int context_open(void)
{
#ifdef __EMSCRIPTEN__
    EmscriptenWebGLContextAttributes attr;
    emscripten_webgl_init_context_attributes(&attr);
    attr.majorVersion = 2; attr.minorVersion = 0;
    attr.alpha = EM_TRUE; attr.depth = EM_FALSE;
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
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE
    };
    const EGLint surface_attr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
#if defined(SOKOL_GLES3)
    const EGLint context_attr[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
#else
    const EGLint context_attr[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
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
    printf("GL version=%s\nGL renderer=%s\n", (const char *)glGetString(GL_VERSION),
        (const char *)glGetString(GL_RENDERER));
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

static int target_create(target_t *t, int size)
{
    t->size = size;
    t->pixels = malloc((size_t)size * (size_t)size * 4);
    t->reference = malloc((size_t)size * (size_t)size * 4);
    if (!t->pixels || !t->reference) return 0;
    t->image = sg_make_image(&(sg_image_desc){.width = size, .height = size,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .usage.color_attachment = true});
    if (sg_query_image_state(t->image) != SG_RESOURCESTATE_VALID) return 0;
    t->attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = t->image});
    return sg_query_view_state(t->attachment) == SG_RESOURCESTATE_VALID;
}

static void target_destroy(target_t *t)
{
    if (t->attachment.id) sg_destroy_view(t->attachment);
    if (t->image.id) sg_destroy_image(t->image);
    free(t->pixels); free(t->reference);
}

static rmgui_rect_t bounds(const target_t *t)
{
    return (rmgui_rect_t){0, 0, t->size, t->size};
}

static void target_begin(target_t *t)
{
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = t->attachment,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE, .clear_value = {0, 0, 0, 0}}});
    rmgui_gpu_cloud_orb_begin(orb, &(rmgui_gpu_frame_t){t->size, t->size});
}

static void target_finish(target_t *t)
{
    rmgui_gpu_cloud_orb_end(orb);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, t->size, t->size, GL_RGBA, GL_UNSIGNED_BYTE, t->pixels);
    sg_end_pass(); sg_commit();
}

static void save_raw(const target_t *t, const char *dir, int activity)
{
    char name[96];
    (void)snprintf(name, sizeof name, "orb%d-phase070-activity%d.rgba", t->size, activity);
#ifdef __EMSCRIPTEN__
    (void)dir;
    rmgui_gpu_test_export_raw(name, t->pixels, t->size * t->size * 4);
#else
    char path[1024];
    int count = snprintf(path, sizeof path, "%s/%s", dir, name);
    if (count < 0 || (size_t)count >= sizeof path) { result("raw-path", 0); return; }
    FILE *file = fopen(path, "wb");
    if (!file) { result("raw-open", 0); return; }
    size_t size = (size_t)t->size * (size_t)t->size * 4;
    int good = fwrite(t->pixels, 1, size, file) == size;
    if (fclose(file) != 0) good = 0;
    result(name, good);
    printf("ARTIFACT %s %dx%d RGBA8 bottom-up premultiplied LINEAR\n", path, t->size, t->size);
#endif
}

static void image_case(int size, const char *dir)
{
    target_t t = {0};
    if (!target_create(&t, size)) { result("orb-target-resources", 0); target_destroy(&t); return; }
    size_t bytes = (size_t)size * (size_t)size * 4;
    rmgui_gpu_cloud_orb_params_t p = rmgui_gpu_cloud_orb_default_params(1);
    p.motion[0] = 0.7f;
    for (int activity = 0; activity < 2; ++activity) {
        p.motion[1] = (float)activity;
        target_begin(&t);
        code("fixed-phase-draw", rmgui_gpu_cloud_orb_draw(orb, &p, bounds(&t), bounds(&t)), RMGUI_GPU_OK);
        target_finish(&t);
        if (activity) result("activity-changes-image-at-fixed-phase", memcmp(t.reference, t.pixels, bytes) != 0);
        unsigned inside = 0, outside_bad = 0, translucent = 0;
        for (int y = 0; y < size; ++y) for (int x = 0; x < size; ++x) {
            const unsigned char *pixel = t.pixels + ((size_t)y * (size_t)size + (size_t)x) * 4;
            double nx = (2.0 * (x + 0.5) / size - 1.0) * p.camera_right[3];
            double ny = (2.0 * (y + 0.5) / size - 1.0) * p.camera_up[3];
            double eye = p.camera_origin[2] / p.camera_forward[3];
            double discriminant = eye * eye / (1.0 + nx * nx + ny * ny) - eye * eye + 1.0;
            if (discriminant <= 0 && (pixel[0] || pixel[1] || pixel[2] || pixel[3])) ++outside_bad;
            if (x > size / 3 && x < size * 2 / 3 && y > size / 3 && y < size * 2 / 3 && pixel[3]) ++inside;
            if (pixel[3] > 0 && pixel[3] < 255) ++translucent;
        }
        result("inside-sphere-nonzero", inside > 0);
        result("outside-sphere-exact-zero", outside_bad == 0);
        result("alpha-has-values-strictly-between-zero-and-one", translucent > 0);
        save_raw(&t, dir, activity);
        memcpy(t.reference, t.pixels, bytes);
        target_begin(&t);
        code("identical-repeat-draw", rmgui_gpu_cloud_orb_draw(orb, &p, bounds(&t), bounds(&t)), RMGUI_GPU_OK);
        target_finish(&t);
        result("repeated-readbacks-bitwise-deterministic", memcmp(t.reference, t.pixels, bytes) == 0);
    }
    target_destroy(&t);
}

static void radius_case(void)
{
    target_t t = {0};
    if (!target_create(&t, 64)) { result("radius-target", 0); target_destroy(&t); return; }
    size_t bytes = (size_t)t.size * (size_t)t.size * 4;
    rmgui_gpu_cloud_orb_params_t p = rmgui_gpu_cloud_orb_default_params(1);
    p.camera_forward[3] = 1;
    p.light_color[3] = 0;
    p.dark_color[3] = 1;
    target_begin(&t);
    code("unit-radius-reference-draw", rmgui_gpu_cloud_orb_draw(orb, &p, bounds(&t), bounds(&t)), RMGUI_GPU_OK);
    target_finish(&t);
    memcpy(t.reference, t.pixels, bytes);
    p.camera_forward[3] = 0.0001f;
    p.camera_origin[2] = 0.0005f;
    p.dark_color[3] = 1 / p.camera_forward[3];
    rmgui_gpu_cloud_orb_params_t before = p;
    target_begin(&t);
    code("sub-millimeter-radius-draw", rmgui_gpu_cloud_orb_draw(orb, &p, bounds(&t), bounds(&t)), RMGUI_GPU_OK);
    target_finish(&t);
    unsigned footprint_differences = 0, nonzero = 0;
    int max_difference = 0;
    for (size_t i = 0; i < bytes; ++i) {
        int difference = abs((int)t.reference[i] - (int)t.pixels[i]);
        if (difference > max_difference) max_difference = difference;
        if (i % 4 == 3) {
            if ((t.reference[i] != 0) != (t.pixels[i] != 0)) ++footprint_differences;
            if (t.pixels[i]) ++nonzero;
        }
    }
    result("scaled-radius-same-projected-footprint", nonzero > 0 && footprint_differences == 0);
    result("scaled-haze-same-optical-thickness", max_difference <= 1);
    result("small-radius-uniforms-unchanged", memcmp(&p, &before, sizeof p) == 0);
    target_destroy(&t);
}

static void motion_cases(void)
{
    rmgui_gpu_cloud_orb_motion_t m = {0};
    code("hover-first-second", rmgui_gpu_cloud_orb_motion_update(&m, 1, 1), RMGUI_GPU_OK);
    result("hover-half-activity-at-1s", m.activity == 0.5 && m.phase > 0);
    code("hover-second-second", rmgui_gpu_cloud_orb_motion_update(&m, 1, 1), RMGUI_GPU_OK);
    result("hover-full-activity-at-2s", m.activity == 1);
    double phase = m.phase;
    code("exit-quarter-second", rmgui_gpu_cloud_orb_motion_update(&m, 0, 0.25f), RMGUI_GPU_OK);
    result("exit-half-activity-continuous-phase", m.activity == 0.5 && m.phase > phase);
    code("exit-half-second", rmgui_gpu_cloud_orb_motion_update(&m, 0, 0.25f), RMGUI_GPU_OK);
    result("exit-zero-activity-at-half-second", m.activity == 0);
    code("long-timestep-wrap", rmgui_gpu_cloud_orb_motion_update(&m, 1, 1000), RMGUI_GPU_OK);
    result("phase-wrap-range", m.phase >= 0 && m.phase < 6.2831853071795864769);
    rmgui_gpu_cloud_orb_motion_t before = m;
    const float invalid_dt[] = {-1, NAN, INFINITY, -INFINITY};
    for (size_t i = 0; i < sizeof invalid_dt / sizeof invalid_dt[0]; ++i) {
        code("invalid-dt-refused", rmgui_gpu_cloud_orb_motion_update(&m, 1, invalid_dt[i]), RMGUI_GPU_E_ARGS);
        result("invalid-dt-no-mutation", memcmp(&m, &before, sizeof m) == 0);
    }
    code("invalid-hover-refused", rmgui_gpu_cloud_orb_motion_update(&m, 2, 1), RMGUI_GPU_E_ARGS);
    result("invalid-hover-no-mutation", memcmp(&m, &before, sizeof m) == 0);
    const rmgui_gpu_cloud_orb_motion_t invalid[] = {{NAN, 0}, {INFINITY, 0}, {-1, 0},
        {6.2831853071795864769, 0}, {0, NAN}, {0, -0.1}, {0, 1.1}};
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        m = invalid[i]; before = m;
        code("invalid-motion-state-refused", rmgui_gpu_cloud_orb_motion_update(&m, 1, 1), RMGUI_GPU_E_ARGS);
        result("invalid-motion-state-no-mutation", memcmp(&m, &before, sizeof m) == 0);
    }
    code("null-motion", rmgui_gpu_cloud_orb_motion_update(NULL, 0, 0), RMGUI_GPU_E_ARGS);
}

static void invalid_cases(void)
{
    target_t t = {0};
    rmgui_gpu_cloud_orb_t *unused = NULL;
    rmgui_gpu_cloud_orb_params_t p = rmgui_gpu_cloud_orb_default_params(1);
    const rmgui_rect_t full = {0, 0, 64, 64};
    if (!target_create(&t, 64)) { result("invalid-target", 0); target_destroy(&t); return; }
    code("null-output", rmgui_gpu_cloud_orb_create(NULL, &desc), RMGUI_GPU_E_ARGS);
    code("null-desc", rmgui_gpu_cloud_orb_create(&unused, NULL), RMGUI_GPU_E_ARGS);
    rmgui_gpu_desc_t unsupported = desc;
    unsupported.depth_format = SG_PIXELFORMAT_RGBA8;
    unused = orb;
    code("nondepth-format-refused", rmgui_gpu_cloud_orb_create(&unused, &unsupported), RMGUI_GPU_E_BACKEND);
    result("backend-refusal-output-unchanged", unused == orb);
    unused = NULL;
    code("draw-outside-region", rmgui_gpu_cloud_orb_draw(orb, &p, full, full), RMGUI_GPU_E_STATE);
    rmgui_gpu_cloud_orb_begin(orb, &(rmgui_gpu_frame_t){64, 64});
    code("begin-outside-pass-inactive", rmgui_gpu_cloud_orb_draw(orb, &p, full, full), RMGUI_GPU_E_STATE);
    target_begin(&t);
    code("create-inside-pass", rmgui_gpu_cloud_orb_create(&unused, &desc), RMGUI_GPU_E_STATE);
    result("failed-create-output-unchanged", unused == NULL);
    unsigned draws_before = draw_calls, uniforms_before = uniform_calls;
    unsigned states_before = state_calls;
    const float nonfinite[] = {NAN, INFINITY, -INFINITY};
    for (int field = 0; field < 8; ++field) for (int component = 0; component < 4; ++component)
        for (int bad = 0; bad < 3; ++bad) {
            p = rmgui_gpu_cloud_orb_default_params(1);
            float *fields[] = {p.camera_origin, p.camera_right, p.camera_up, p.camera_forward,
                p.light_dir, p.dark_color, p.light_color, p.motion};
            fields[field][component] = nonfinite[bad];
            rmgui_gpu_cloud_orb_params_t before = p;
            code("nonfinite-uniform-refused", rmgui_gpu_cloud_orb_draw(orb, &p, full, full), RMGUI_GPU_E_ARGS);
            result("uniform-input-unchanged", memcmp(&p, &before, sizeof p) == 0);
        }
    p = rmgui_gpu_cloud_orb_default_params(1);
    code("null-params", rmgui_gpu_cloud_orb_draw(orb, NULL, full, full), RMGUI_GPU_E_ARGS);
    code("null-owner", rmgui_gpu_cloud_orb_draw(NULL, &p, full, full), RMGUI_GPU_E_ARGS);
    code("empty-dst", rmgui_gpu_cloud_orb_draw(orb, &p, (rmgui_rect_t){0}, full), RMGUI_GPU_E_ARGS);
    code("empty-clip", rmgui_gpu_cloud_orb_draw(orb, &p, full, (rmgui_rect_t){0}), RMGUI_GPU_E_ARGS);
    code("offscreen-clip", rmgui_gpu_cloud_orb_draw(orb, &p, full, (rmgui_rect_t){70, 0, 4, 4}), RMGUI_GPU_E_ARGS);
    const rmgui_rect_t invalid_dst[] = {
        {0, 1, 64, INT_MAX}, {0, INT_MAX, 64, 64},
        {0, INT_MIN, 64, 64}, {INT_MAX, 0, 64, 64},
        {1, 0, INT_MAX, 64}, {INT_MIN, 0, 64, 64}
    };
    for (size_t i = 0; i < sizeof invalid_dst / sizeof invalid_dst[0]; ++i)
        code("unrepresentable-or-offscreen-viewport-refused",
            rmgui_gpu_cloud_orb_draw(orb, &p, invalid_dst[i], full), RMGUI_GPU_E_ARGS);
    int max_dimension = sg_query_limits().max_image_size_2d;
    result("viewport-limit-has-representable-oversize", max_dimension > 0 && max_dimension < INT_MAX);
    if (max_dimension > 0 && max_dimension < INT_MAX) {
        code("oversized-viewport-width-refused", rmgui_gpu_cloud_orb_draw(orb, &p,
            (rmgui_rect_t){0, 0, max_dimension + 1, 64}, full), RMGUI_GPU_E_LIMIT);
        code("oversized-viewport-height-refused", rmgui_gpu_cloud_orb_draw(orb, &p,
            (rmgui_rect_t){0, 0, 64, max_dimension + 1}, full), RMGUI_GPU_E_LIMIT);
        code("negative-y-oversized-viewport-refused", rmgui_gpu_cloud_orb_draw(orb, &p,
            (rmgui_rect_t){0, -max_dimension, 64, max_dimension + 1}, full), RMGUI_GPU_E_LIMIT);
        code("negative-x-oversized-viewport-refused", rmgui_gpu_cloud_orb_draw(orb, &p,
            (rmgui_rect_t){-max_dimension, 0, max_dimension + 1, 64}, full), RMGUI_GPU_E_LIMIT);
    }
    const float invalid_radius[] = {0, -1, FLT_MIN * 0.5f, FLT_MIN};
    for (size_t i = 0; i < sizeof invalid_radius / sizeof invalid_radius[0]; ++i) {
        p = rmgui_gpu_cloud_orb_default_params(1);
        p.camera_forward[3] = invalid_radius[i];
        code("invalid-or-unrepresentable-radius-refused",
            rmgui_gpu_cloud_orb_draw(orb, &p, full, full), RMGUI_GPU_E_ARGS);
    }
    p = rmgui_gpu_cloud_orb_default_params(1);
    p.camera_forward[3] = 1;
    p.camera_origin[2] = FLT_MAX * 0.5f;
    code("normalized-eye-square-overflow-refused",
        rmgui_gpu_cloud_orb_draw(orb, &p, full, full), RMGUI_GPU_E_ARGS);
    p = rmgui_gpu_cloud_orb_default_params(1);
    p.camera_forward[3] = FLT_MAX;
    code("radius-extinction-overflow-refused",
        rmgui_gpu_cloud_orb_draw(orb, &p, full, full), RMGUI_GPU_E_ARGS);
    p.light_color[3] = 0;
    p.dark_color[3] = 2;
    code("radius-haze-overflow-refused",
        rmgui_gpu_cloud_orb_draw(orb, &p, full, full), RMGUI_GPU_E_ARGS);
    p = rmgui_gpu_cloud_orb_default_params(1);
    rmgui_gpu_cloud_orb_begin(orb, NULL);
    code("null-frame-inactive", rmgui_gpu_cloud_orb_draw(orb, &p, full, full), RMGUI_GPU_E_STATE);
    rmgui_gpu_cloud_orb_begin(orb, &(rmgui_gpu_frame_t){0, 64});
    code("empty-frame-inactive", rmgui_gpu_cloud_orb_draw(orb, &p, full, full), RMGUI_GPU_E_STATE);
    rmgui_gpu_cloud_orb_begin(orb, &(rmgui_gpu_frame_t){64, 64});
    rmgui_gpu_cloud_orb_end(orb);
    code("draw-after-end", rmgui_gpu_cloud_orb_draw(orb, &p, full, full), RMGUI_GPU_E_STATE);
    result("refusals-submit-no-draw-uniform-or-state", draw_calls == draws_before &&
        uniform_calls == uniforms_before && state_calls == states_before);
    target_finish(&t);
    unsigned changed = 0;
    for (size_t i = 0; i < (size_t)64 * 64 * 4; ++i) if (t.pixels[i]) ++changed;
    result("refusals-leave-clear-target-unchanged", changed == 0);
    target_destroy(&t);
}

static void clip_case(void)
{
    target_t t = {0};
    if (!target_create(&t, 64)) { result("clip-target", 0); target_destroy(&t); return; }
    rmgui_gpu_cloud_orb_params_t p = rmgui_gpu_cloud_orb_default_params(1);
    p.motion[0] = 0.7f;
    target_begin(&t);
    code("offset-dst-clipped-draw", rmgui_gpu_cloud_orb_draw(orb, &p,
        (rmgui_rect_t){8, 8, 48, 48}, (rmgui_rect_t){30, 0, 34, 64}), RMGUI_GPU_OK);
    target_finish(&t);
    unsigned outside = 0, inside = 0;
    for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
        const unsigned char *pixel = t.pixels + ((size_t)(63 - y) * 64 + (size_t)x) * 4;
        int in = x >= 30 && x < 56 && y >= 8 && y < 56;
        if (!in && (pixel[0] || pixel[1] || pixel[2] || pixel[3])) ++outside;
        if (in && pixel[3]) ++inside;
    }
    result("destination-and-top-left-clip-enforced", outside == 0 && inside > 0);
    target_destroy(&t);
}

int main(int argc, char **argv)
{
    const char *dir = argc == 2 ? argv[1] : "/tmp/GpuMesh";
    if (argc > 2) { fprintf(stderr, "usage: %s [artifact-directory]\n", argv[0]); return 2; }
    motion_cases();
    if (!context_open()) { result("host-context", 0); context_close(); return 1; }
    code("create-without-sg", rmgui_gpu_cloud_orb_create(&orb, &desc), RMGUI_GPU_E_STATE);
    sg_setup(&(sg_desc){.environment.defaults = {.color_format = SG_PIXELFORMAT_RGBA8,
        .depth_format = SG_PIXELFORMAT_NONE, .sample_count = 1}, .logger.func = logger});
    if (!sg_isvalid()) { result("host-sg-setup", 0); context_close(); return 1; }
    (void)sg_install_trace_hooks(&(sg_trace_hooks){
        .draw = trace_draw, .apply_uniforms = trace_uniforms,
        .apply_pipeline = trace_pipeline, .apply_bindings = trace_bindings,
        .apply_viewport = trace_rect, .apply_scissor_rect = trace_rect
    });
    if (rmgui_gpu_cloud_orb_create(&orb, &desc) != RMGUI_GPU_OK) result("orb-create", 0);
    else { invalid_cases(); image_case(64, dir); image_case(256, dir); radius_case(); clip_case(); }
    GLenum error = glGetError();
    printf("GL final error=0x%x\n", (unsigned)error);
    result("GL-no-errors", error == GL_NO_ERROR);
    rmgui_gpu_cloud_orb_destroy(orb);
    sg_shutdown(); context_close();
    result("sokol-zero-error-and-panic-logs", log_errors == 0);
    printf("gpu-cloud-orb: passed=%u failed=%u\n", passes, failures);
    return failures ? 1 : 0;
}
