#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_IMPL
#include <rmgui/gpu_sokol.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct { unsigned char r, g, b, a; } pixel_t;
typedef struct {
    int w, h;
    sg_image image;
    sg_view attachment, texture;
    unsigned char *actual, *expected;
} target_t;
static unsigned failures, passes, log_errors;
static rmgui_gpu_t *gpu;
static sg_shader host_shader;
static sg_pipeline host_pipeline;
static sg_buffer host_vertices;
static const pixel_t clear_pixel = {31, 67, 109, 255};
static const rmgui_color_t white_tint = {255, 255, 255, 255};
static const rmgui_gpu_desc_t gpu_desc = {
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

static void result(const char *name, int good)
{
    printf("%s %s\n", good ? "PASS" : "FAIL", name);
    if (good) ++passes; else ++failures;
}

static void code(const char *name, rmgui_gpu_result_t actual,
                 rmgui_gpu_result_t expected)
{
    if (actual != expected)
        printf("  result=%d expected=%d\n", (int)actual, (int)expected);
    result(name, actual == expected);
}

static void logger(const char *tag, uint32_t level, uint32_t item,
                   const char *message, uint32_t line, const char *file,
                   void *user_data)
{
    (void)user_data;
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
    attr.majorVersion = 2;
    attr.minorVersion = 0;
    attr.alpha = EM_TRUE;
    attr.depth = EM_FALSE;
    attr.stencil = EM_FALSE;
    attr.antialias = EM_FALSE;
    context = emscripten_webgl_create_context("#canvas", &attr);
    if (context <= 0 || emscripten_webgl_make_context_current(context) != EMSCRIPTEN_RESULT_SUCCESS) {
        fprintf(stderr, "WebGL2 context creation failed: %d\n", (int)context);
        return 0;
    }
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
    const EGLint context_attr[] = {
        EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_NONE
    };
#endif
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform_display =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (get_platform_display)
        display = get_platform_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (display == EGL_NO_DISPLAY || !eglInitialize(display, &major, &minor)) goto error;
    printf("EGL version=%d.%d\n", major, minor);
    if (!eglBindAPI(
#if defined(SOKOL_GLES3)
        EGL_OPENGL_ES_API
#else
        EGL_OPENGL_API
#endif
    )) goto error;
    if (!eglChooseConfig(display, config_attr, &config, 1, &count) || count != 1) goto error;
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attr);
    if (context == EGL_NO_CONTEXT) goto error;
    pbuffer = eglCreatePbufferSurface(display, config, surface_attr);
    if (pbuffer == EGL_NO_SURFACE || !eglMakeCurrent(display, pbuffer, pbuffer, context)) goto error;
#endif
    printf("GL version=%s\nGL renderer=%s\nGL error=0x%x\n",
           (const char *)glGetString(GL_VERSION), (const char *)glGetString(GL_RENDERER),
           (unsigned)glGetError());
    return 1;
#ifndef __EMSCRIPTEN__
error:
    fprintf(stderr, "EGL context creation failed: error=0x%x\n", (unsigned)eglGetError());
    return 0;
#endif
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

static rmgui_rect_t bounds(const target_t *t)
{
    return (rmgui_rect_t){0, 0, t->w, t->h};
}

static int target_create(target_t *t, int w, int h)
{
    memset(t, 0, sizeof *t);
    t->w = w; t->h = h;
    t->actual = malloc((size_t)w * (size_t)h * 4);
    t->expected = malloc((size_t)w * (size_t)h * 4);
    if (!t->actual || !t->expected) return 0;
    t->image = sg_make_image(&(sg_image_desc){
        .width = w, .height = h, .pixel_format = SG_PIXELFORMAT_RGBA8,
        .sample_count = 1, .usage.color_attachment = true
    });
    if (sg_query_image_state(t->image) != SG_RESOURCESTATE_VALID) return 0;
    t->attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = t->image});
    t->texture = sg_make_view(&(sg_view_desc){.texture.image = t->image});
    return sg_query_view_state(t->attachment) == SG_RESOURCESTATE_VALID &&
           sg_query_view_state(t->texture) == SG_RESOURCESTATE_VALID;
}

static void target_destroy(target_t *t)
{
    if (t->texture.id) sg_destroy_view(t->texture);
    if (t->attachment.id) sg_destroy_view(t->attachment);
    if (t->image.id) sg_destroy_image(t->image);
    free(t->actual); free(t->expected);
    memset(t, 0, sizeof *t);
}

static void target_begin(target_t *t, pixel_t bg)
{
    size_t n = (size_t)t->w * (size_t)t->h;
    for (size_t i = 0; i < n; ++i) memcpy(t->expected + i * 4, &bg, 4);
    sg_begin_pass(&(sg_pass){
        .attachments.colors[0] = t->attachment,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE,
            .clear_value = {bg.r / 255.0f, bg.g / 255.0f, bg.b / 255.0f, bg.a / 255.0f}}
    });
}

static void region_begin(const target_t *t)
{
    rmgui_gpu_begin(gpu, &(rmgui_gpu_frame_t){t->w, t->h});
}

static void target_read(target_t *t)
{
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, t->w, t->h, GL_RGBA, GL_UNSIGNED_BYTE, t->actual);
}

static int compare(const target_t *t, const char *name)
{
    unsigned bad = 0;
    for (int y = 0; y < t->h; ++y) {
        for (int x = 0; x < t->w; ++x) {
            const unsigned char *a = t->actual + ((size_t)(t->h - 1 - y) * (size_t)t->w + (size_t)x) * 4;
            const unsigned char *e = t->expected + ((size_t)y * (size_t)t->w + (size_t)x) * 4;
            for (int c = 0; c < 4; ++c) {
                if (abs((int)a[c] - (int)e[c]) > 1) {
                    if (!bad) printf("  pixel=(%d,%d) channel=%d actual=%u expected=%u\n", x, y, c, a[c], e[c]);
                    ++bad;
                }
            }
        }
    }
    if (bad) printf("  mismatching_channels=%u\n", bad);
    result(name, bad == 0);
    return bad == 0;
}

static void target_finish(target_t *t, const char *name)
{
    rmgui_gpu_end(gpu);
    target_read(t);
    sg_end_pass();
    sg_commit();
    (void)compare(t, name);
}

static unsigned char quantize(double v)
{
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (unsigned char)floor(v + 0.5);
}

static void over(unsigned char *dst, const double src[4], rmgui_color_t tint, int premul)
{
    const unsigned char *tc = (const unsigned char *)&tint;
    double alpha = src[3] * tc[3] / (255.0 * 255.0);
    for (int c = 0; c < 3; ++c) {
        double color = src[c] * tc[c] / 255.0;
        dst[c] = quantize(color * (premul ? 1.0 : alpha) + dst[c] * (1.0 - alpha));
    }
    dst[3] = quantize(alpha * 255.0 + dst[3] * (1.0 - alpha));
}

static int clamp_index(int n, int max)
{
    return n < 0 ? 0 : n >= max ? max - 1 : n;
}

static void sample(const unsigned char *picture, int w, int h, double x, double y,
                   int linear, double out[4])
{
    if (!linear) {
        const unsigned char *p = picture + ((size_t)clamp_index((int)floor(y), h) * (size_t)w +
                                                (size_t)clamp_index((int)floor(x), w)) * 4;
        for (int c = 0; c < 4; ++c) out[c] = p[c];
        return;
    }
    x -= 0.5; y -= 0.5;
    int ix = (int)floor(x), iy = (int)floor(y);
    double fx = x - ix, fy = y - iy;
    for (int c = 0; c < 4; ++c) {
        out[c] = 0;
        for (int j = 0; j < 2; ++j)
            for (int i = 0; i < 2; ++i)
                out[c] += picture[((size_t)clamp_index(iy + j, h) * (size_t)w +
                                  (size_t)clamp_index(ix + i, w)) * 4 + (size_t)c] *
                          (i ? fx : 1.0 - fx) * (j ? fy : 1.0 - fy);
    }
}

static void reference(target_t *t, const unsigned char *picture, int w, int h,
                      rmgui_gpu_src_t src, rmgui_rect_t dst, rmgui_rect_t clip,
                      rmgui_color_t tint, int premul, int linear, int mirrored)
{
    for (int y = 0; y < t->h; ++y) {
        for (int x = 0; x < t->w; ++x) {
            if (x < dst.x || y < dst.y || x >= dst.x + dst.w || y >= dst.y + dst.h ||
                x < clip.x || y < clip.y || x >= clip.x + clip.w || y >= clip.y + clip.h) continue;
            double px = src.x + ((x + 0.5 - dst.x) / dst.w) * src.w;
            double py = src.y + ((y + 0.5 - dst.y) / dst.h) * src.h;
            double rgba[4];
            if (mirrored) py = h - py;
            sample(picture, w, h, px, py, linear, rgba);
            over(t->expected + ((size_t)y * (size_t)t->w + (size_t)x) * 4, rgba, tint, premul);
        }
    }
}

static void fill(unsigned char *pixels, int w, int h, pixel_t p)
{
    for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) memcpy(pixels + i * 4, &p, 4);
}

static void surface_cases(void)
{
    target_t t = {0};
    rmgui_gpu_surface_t *s = NULL, *s2 = NULL;
    unsigned char pixels[8 * 8 * 4], pixels2[8 * 8 * 4], retained[sizeof pixels];
    rmgui_fb_t fb = {8, 8, pixels}, fb2 = {8, 8, pixels2};
    const rmgui_rect_t full = {0, 0, 8, 8};
    if (!target_create(&t, 16, 16)) { result("surface-target", 0); goto cleanup; }
    if (rmgui_gpu_surface_create(gpu, &s, 8, 8) != RMGUI_GPU_OK ||
        rmgui_gpu_surface_create(gpu, &s2, 8, 8) != RMGUI_GPU_OK) {
        result("surface-allocation", 0); goto cleanup;
    }
    fill(pixels, 8, 8, (pixel_t){201, 79, 37, 128});
    for (int x = 0; x < 8; ++x) memcpy(pixels + (size_t)x * 4, &(pixel_t){7, 211, 91, 255}, 4);
    code("surface-full-write", rmgui_gpu_surface_write(s, &fb, full), RMGUI_GPU_OK);
    code("surface-second-write-same-frame", rmgui_gpu_surface_write(s, &fb, full), RMGUI_GPU_E_STATE);
    for (int bg = 0; bg < 2; ++bg) {
        target_begin(&t, bg ? (pixel_t){31, 67, 109, 83} : clear_pixel);
        region_begin(&t);
        code("surface-draw", rmgui_gpu_draw_surface(gpu, s, bounds(&t), bounds(&t)), RMGUI_GPU_OK);
        reference(&t, pixels, 8, 8, (rmgui_gpu_src_t){0, 0, 8, 8}, bounds(&t), bounds(&t), white_tint, 0, 0, 0);
        target_finish(&t, bg ? "straight-surface-translucent-background" : "straight-surface-opaque-background");
    }
    memcpy(retained, pixels, sizeof pixels);
    fill(pixels, 8, 8, (pixel_t){255, 0, 255, 255});
    for (int y = 2; y < 5; ++y)
        for (int x = 1; x < 4; ++x) {
            pixel_t p = {9, 220, 53, 255};
            memcpy(pixels + ((size_t)y * 8 + (size_t)x) * 4, &p, 4);
            memcpy(retained + ((size_t)y * 8 + (size_t)x) * 4, &p, 4);
        }
    code("surface-dirty-write", rmgui_gpu_surface_write(s, &fb, (rmgui_rect_t){1, 2, 3, 3}), RMGUI_GPU_OK);
    target_begin(&t, clear_pixel); region_begin(&t);
    code("dirty-retained-draw", rmgui_gpu_draw_surface(gpu, s, bounds(&t), bounds(&t)), RMGUI_GPU_OK);
    reference(&t, retained, 8, 8, (rmgui_gpu_src_t){0, 0, 8, 8}, bounds(&t), bounds(&t), white_tint, 0, 0, 0);
    target_finish(&t, "dirty-rectangle-preserves-unuploaded-pixels");
    target_begin(&t, clear_pixel); region_begin(&t);
    rmgui_rect_t clip = {3, 5, 7, 4};
    code("scissor-draw", rmgui_gpu_draw_surface(gpu, s, bounds(&t), clip), RMGUI_GPU_OK);
    reference(&t, retained, 8, 8, (rmgui_gpu_src_t){0, 0, 8, 8}, bounds(&t), clip, white_tint, 0, 0, 0);
    target_finish(&t, "top-left-scissor");
    fill(pixels2, 8, 8, (pixel_t){35, 81, 233, 192});
    code("second-surface-write", rmgui_gpu_surface_write(s2, &fb2, full), RMGUI_GPU_OK);
    target_begin(&t, clear_pixel); region_begin(&t);
    rmgui_rect_t left = {0, 0, 8, 16}, right = {8, 0, 8, 16};
    code("first-surface-draw", rmgui_gpu_draw_surface(gpu, s, left, bounds(&t)), RMGUI_GPU_OK);
    code("second-surface-draw", rmgui_gpu_draw_surface(gpu, s2, right, bounds(&t)), RMGUI_GPU_OK);
    reference(&t, retained, 8, 8, (rmgui_gpu_src_t){0, 0, 8, 8}, left, bounds(&t), white_tint, 0, 0, 0);
    reference(&t, pixels2, 8, 8, (rmgui_gpu_src_t){0, 0, 8, 8}, right, bounds(&t), white_tint, 0, 0, 0);
    target_finish(&t, "two-independent-retained-surfaces");
cleanup:
    rmgui_gpu_surface_destroy(s2); rmgui_gpu_surface_destroy(s); target_destroy(&t);
}

static void skinny_surface_case(void)
{
    enum { width = 29, height = 389 };
    const rmgui_rect_t full = {0, 0, width, height};
    const rmgui_rect_t dirty = {11, 5, 7, 379};
    const pixel_t retained = {33, 126, 211, 255};
    target_t t = {0};
    rmgui_gpu_surface_t *s = NULL;
    unsigned char pixels[width * height * 4];
    rmgui_fb_t fb = {width, height, pixels};
    if (!target_create(&t, width, height) ||
        rmgui_gpu_surface_create(gpu, &s, width, height) != RMGUI_GPU_OK) {
        result("skinny-surface-resources", 0); goto cleanup;
    }
    fill(pixels, width, height, retained);
    code("skinny-surface-initial-write", rmgui_gpu_surface_write(s, &fb, full), RMGUI_GPU_OK);
    sg_commit();

    fill(pixels, width, height, (pixel_t){255, 0, 255, 255});
    for (int y = dirty.y; y < dirty.y + dirty.h; ++y)
        for (int x = dirty.x; x < dirty.x + dirty.w; ++x) {
            pixel_t p = {(unsigned char)y, (unsigned char)(13 * x), (unsigned char)(x ^ y), 255};
            memcpy(pixels + ((size_t)y * width + (size_t)x) * 4, &p, 4);
        }
    code("skinny-surface-dirty-write", rmgui_gpu_surface_write(s, &fb, dirty), RMGUI_GPU_OK);
    target_begin(&t, clear_pixel); region_begin(&t);
    code("skinny-surface-draw", rmgui_gpu_draw_surface(gpu, s, full, full), RMGUI_GPU_OK);
    fill(t.expected, width, height, retained);
    for (int y = dirty.y; y < dirty.y + dirty.h; ++y) {
        size_t offset = ((size_t)y * width + (size_t)dirty.x) * 4;
        memcpy(t.expected + offset, pixels + offset, (size_t)dirty.w * 4);
    }
    target_finish(&t, "skinny-dirty-rectangle-preserves-outside-pixels");
cleanup:
    rmgui_gpu_surface_destroy(s); target_destroy(&t);
}

static void fixture(unsigned char picture[256], unsigned char storage[256])
{
    const pixel_t quadrants[] = {{255, 0, 0, 255}, {0, 255, 0, 255},
                                  {0, 0, 255, 255}, {255, 255, 255, 255}};
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) {
            pixel_t p = quadrants[(y >= 4 ? 2 : 0) + (x >= 4 ? 1 : 0)];
            if (x == 1 && y == 6) p = (pixel_t){100, 0, 0, 128};
            memcpy(picture + ((size_t)y * 8 + (size_t)x) * 4, &p, 4);
            memcpy(storage + ((size_t)(7 - y) * 8 + (size_t)x) * 4, &p, 4);
        }
}

static void texture_case(const char *name, target_t *t, const unsigned char *picture,
                         rmgui_gpu_texture_t tex, rmgui_rect_t dst,
                         pixel_t bg, rmgui_color_t tint)
{
    target_begin(t, bg); region_begin(t);
    code("external-draw-result", rmgui_gpu_draw_texture(gpu, &tex, dst, bounds(t), tint), RMGUI_GPU_OK);
    reference(t, picture, 8, 8, tex.src, dst, bounds(t), tint,
              tex.alpha == RMGUI_GPU_ALPHA_PREMULTIPLIED, tex.linear, !tex.v_up);
    target_finish(t, name);
}

static void external_cases(void)
{
    target_t t = {0}, atlas = {0};
    unsigned char picture[256], storage[256];
    sg_image image = {0}; sg_view view = {0};
    fixture(picture, storage);
    if (!target_create(&t, 16, 16) || !target_create(&atlas, 8, 8)) {
        result("external-target", 0); goto cleanup;
    }
    image = sg_make_image(&(sg_image_desc){.width = 8, .height = 8,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .data = {storage, sizeof storage}});
    view = sg_make_view(&(sg_view_desc){.texture.image = image});
    if (sg_query_image_state(image) != SG_RESOURCESTATE_VALID || sg_query_view_state(view) != SG_RESOURCESTATE_VALID) {
        result("external-fixture", 0); goto cleanup;
    }
    rmgui_gpu_texture_t tex = {.view = view, .width = 8, .height = 8,
        .src = {0, 0, 8, 8}, .alpha = RMGUI_GPU_ALPHA_PREMULTIPLIED, .v_up = 1};
    texture_case("premul-external-nearest", &t, picture, tex, bounds(&t), clear_pixel, white_tint);
    tex.linear = 1;
    texture_case("premul-external-linear", &t, picture, tex, bounds(&t), clear_pixel, white_tint);
    tex.linear = 0;
    const rmgui_gpu_src_t points[] = {{0, 0, 1, 1}, {4, 4, 1, 1}, {1, 6, 1, 1}};
    const char *names[] = {"nearest-1x1-picture-red", "nearest-1x1-picture-white", "nearest-1x1-premul-transparent"};
    for (int i = 0; i < 3; ++i) {
        tex.src = points[i];
        texture_case(names[i], &t, picture, tex, (rmgui_rect_t){0, 0, 1, 1}, (pixel_t){0, 0, 0, 0}, white_tint);
    }
    texture_case("premul-100-0-0-128-over-31-67-109-is-115-33-54", &t, picture, tex,
                 (rmgui_rect_t){0, 0, 1, 1}, clear_pixel, white_tint);
    tex.v_up = 0;
    texture_case("v-up-zero-mirrors-picture-1-6-to-1-1", &t, picture, tex,
                 (rmgui_rect_t){0, 0, 1, 1}, (pixel_t){0, 0, 0, 0}, white_tint);
    tex.v_up = 1;
    texture_case("premul-tint-alpha-less-than-one", &t, picture, tex, bounds(&t), clear_pixel,
                 (rmgui_color_t){128, 207, 64, 128});
    tex.alpha = RMGUI_GPU_ALPHA_STRAIGHT;
    texture_case("straight-tint-alpha-less-than-one", &t, picture, tex, bounds(&t), clear_pixel,
                 (rmgui_color_t){128, 207, 64, 128});
    tex.alpha = RMGUI_GPU_ALPHA_PREMULTIPLIED;
    for (int q = 0; q < 4; ++q) {
        char name[64];
        tex.src = (rmgui_gpu_src_t){(float)((q % 2) * 4), (float)((q / 2) * 4), 4, 4};
        (void)snprintf(name, sizeof name, "source-quadrant-%d", q);
        texture_case(name, &t, picture, tex, bounds(&t), clear_pixel, white_tint);
    }
    tex.linear = 1; tex.src = (rmgui_gpu_src_t){0, 0, 4, 4};
    texture_case("linear-full-atlas-cell-bleeds-no-automatic-inset", &t, picture, tex, bounds(&t), clear_pixel, white_tint);
    tex.src = (rmgui_gpu_src_t){0.5f, 0.5f, 3, 3};
    texture_case("linear-caller-half-texel-inset-removes-bleed", &t, picture, tex, bounds(&t), clear_pixel, white_tint);
    tex.src = (rmgui_gpu_src_t){0, 0, 8, 8}; tex.linear = 0;
    target_begin(&atlas, (pixel_t){0, 0, 0, 0}); region_begin(&atlas);
    code("atlas-first-host-pass", rmgui_gpu_draw_texture(gpu, &tex, bounds(&atlas), bounds(&atlas), white_tint), RMGUI_GPU_OK);
    reference(&atlas, picture, 8, 8, tex.src, bounds(&atlas), bounds(&atlas), white_tint, 1, 0, 0);
    rmgui_gpu_end(gpu); target_read(&atlas); sg_end_pass();
    (void)compare(&atlas, "atlas-rendered-color-attachment");
    tex.view = atlas.texture;
    target_begin(&t, clear_pixel); region_begin(&t);
    code("atlas-second-host-pass-same-frame", rmgui_gpu_draw_texture(gpu, &tex, bounds(&t), bounds(&t), white_tint), RMGUI_GPU_OK);
    reference(&t, picture, 8, 8, tex.src, bounds(&t), bounds(&t), white_tint, 1, 0, 0);
    target_finish(&t, "render-target-texture-view-same-frame");
cleanup:
    if (view.id) sg_destroy_view(view);
    if (image.id) sg_destroy_image(image);
    target_destroy(&atlas); target_destroy(&t);
}

static void nearest_target_case(rmgui_gpu_texture_t tex, int w, int h)
{
    target_t t = {.w = w, .h = h};
    char name[80];
    (void)snprintf(name, sizeof name, "exact-nearest-3862x2172-to-%dx%d", w, h);
    t.actual = malloc((size_t)w * 4);
    if (!t.actual) { result(name, 0); goto cleanup; }
    t.image = sg_make_image(&(sg_image_desc){
        .width = w, .height = h, .pixel_format = SG_PIXELFORMAT_RGBA8,
        .sample_count = 1, .usage.color_attachment = true
    });
    if (sg_query_image_state(t.image) != SG_RESOURCESTATE_VALID) {
        result(name, 0); goto cleanup;
    }
    t.attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = t.image});
    if (sg_query_view_state(t.attachment) != SG_RESOURCESTATE_VALID) {
        result(name, 0); goto cleanup;
    }
    sg_begin_pass(&(sg_pass){
        .attachments.colors[0] = t.attachment,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE,
            .clear_value = {31 / 255.0f, 67 / 255.0f, 109 / 255.0f, 1}}
    });
    region_begin(&t);
    const rmgui_gpu_result_t status = rmgui_gpu_draw_texture(gpu, &tex, bounds(&t), bounds(&t), white_tint);
    if (status != RMGUI_GPU_OK) {
        code(name, status, RMGUI_GPU_OK);
        rmgui_gpu_end(gpu); sg_end_pass(); sg_commit();
        goto cleanup;
    }
    rmgui_gpu_end(gpu);
    const int y = h - 1;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, 1, GL_RGBA, GL_UNSIGNED_BYTE, t.actual);
    sg_end_pass(); sg_commit();
    unsigned bad = 0;
    for (int x = 0; x < w; ++x) {
        const int sx = (int)(((uint64_t)x * 2 + 1) * (uint64_t)tex.width /
                             ((uint64_t)w * 2));
        const unsigned char expected = (sx & 1) ? 255 : 0;
        const unsigned char *actual = t.actual + (size_t)x * 4;
        if (actual[0] != expected || actual[1] != expected ||
            actual[2] != expected || actual[3] != 255) {
            if (!bad)
                printf("  pixel=(%d,%d) source_x=%d actual=(%u,%u,%u,%u) expected=(%u,%u,%u,255)\n",
                       x, y, sx, actual[0], actual[1], actual[2], actual[3],
                       expected, expected, expected);
            ++bad;
        }
    }
    if (bad) printf("  mismatching_columns=%u\n", bad);
    result(name, bad == 0);
cleanup:
    target_destroy(&t);
}

static void nearest_cases(void)
{
    const int w = 3862, h = 2172;
    unsigned char *pixels = malloc((size_t)w * (size_t)h * 4);
    sg_image image = {0}; sg_view view = {0};
    if (!pixels) { result("exact-nearest-source-allocation", 0); goto cleanup; }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const unsigned char value = (x & 1) ? 255 : 0;
            memcpy(pixels + ((size_t)y * (size_t)w + (size_t)x) * 4,
                   &(pixel_t){value, value, value, 255}, 4);
        }
    image = sg_make_image(&(sg_image_desc){.width = w, .height = h,
        .pixel_format = SG_PIXELFORMAT_RGBA8,
        .data = {pixels, (size_t)w * (size_t)h * 4}});
    if (sg_query_image_state(image) != SG_RESOURCESTATE_VALID) {
        result("exact-nearest-source-image", 0); goto cleanup;
    }
    view = sg_make_view(&(sg_view_desc){.texture.image = image});
    if (sg_query_view_state(view) != SG_RESOURCESTATE_VALID) {
        result("exact-nearest-source-view", 0); goto cleanup;
    }
    const rmgui_gpu_texture_t tex = {.view = view, .width = w, .height = h,
        .src = {0, 0, w, h}, .alpha = RMGUI_GPU_ALPHA_STRAIGHT, .linear = 0, .v_up = 0};
    nearest_target_case(tex, 3862, 2172);
    nearest_target_case(tex, 5120, 2880);
    nearest_target_case(tex, 7680, 4320);
cleanup:
    if (view.id) sg_destroy_view(view);
    if (image.id) sg_destroy_image(image);
    free(pixels);
}

static void nearest_boundary_cases(void)
{
    target_t t = {0};
    unsigned char storage[256];
    sg_image image = {0}; sg_view view = {0};
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) {
            const pixel_t p = {(unsigned char)(x * 29), (unsigned char)(y * 31),
                               (unsigned char)((x + y) * 13), 255};
            memcpy(storage + ((size_t)(7 - y) * 8 + (size_t)x) * 4, &p, 4);
        }
    if (!target_create(&t, 7, 7)) { result("exact-nearest-boundary-target", 0); goto cleanup; }
    image = sg_make_image(&(sg_image_desc){.width = 8, .height = 8,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .data = {storage, sizeof storage}});
    if (sg_query_image_state(image) != SG_RESOURCESTATE_VALID) {
        result("exact-nearest-boundary-image", 0); goto cleanup;
    }
    view = sg_make_view(&(sg_view_desc){.texture.image = image});
    if (sg_query_view_state(view) != SG_RESOURCESTATE_VALID) {
        result("exact-nearest-boundary-view", 0); goto cleanup;
    }
    const struct {
        const char *name;
        rmgui_gpu_src_t src;
        rmgui_rect_t dst, clip;
        int v_up;
    } cases[] = {
        {"exact-nearest-fractional-origin-and-span",
         {0.5f, 0.5f, 3.5f, 3.5f}, bounds(&t), bounds(&t), 1},
        {"exact-nearest-offset-clipped-v-up-zero-integral-boundary",
         {0.5f, 0.5f, 3, 3}, {1, 1, 5, 5}, {2, 2, 3, 3}, 0},
        {"exact-nearest-whole-source-v-up-integral-boundary",
         {1, 1, 4, 4}, {1, 1, 2, 2}, bounds(&t), 1},
        {"exact-nearest-whole-source-v-up-nonzero-remainder",
         {1, 1, 3, 3}, {1, 1, 2, 2}, bounds(&t), 1}
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        const rmgui_gpu_texture_t tex = {.view = view, .width = 8, .height = 8,
            .src = cases[i].src, .alpha = RMGUI_GPU_ALPHA_STRAIGHT,
            .linear = 0, .v_up = cases[i].v_up};
        const rmgui_rect_t dst = cases[i].dst, clip = cases[i].clip;
        target_begin(&t, clear_pixel); region_begin(&t);
        const rmgui_gpu_result_t status = rmgui_gpu_draw_texture(gpu, &tex, dst, clip, white_tint);
        if (status != RMGUI_GPU_OK) {
            code(cases[i].name, status, RMGUI_GPU_OK);
            rmgui_gpu_end(gpu); sg_end_pass(); sg_commit();
            goto cleanup;
        }
        reference(&t, storage, 8, 8, tex.src, dst, clip, white_tint, 0, 0, tex.v_up);
        rmgui_gpu_end(gpu); target_read(&t); sg_end_pass(); sg_commit();
        unsigned bad = 0;
        for (int y = 0; y < t.h; ++y)
            for (int x = 0; x < t.w; ++x) {
                const unsigned char *a = t.actual + ((size_t)(t.h - 1 - y) * (size_t)t.w + (size_t)x) * 4;
                const unsigned char *e = t.expected + ((size_t)y * (size_t)t.w + (size_t)x) * 4;
                if (memcmp(a, e, 4) != 0) {
                    if (!bad)
                        printf("  pixel=(%d,%d) actual=(%u,%u,%u,%u) expected=(%u,%u,%u,%u)\n",
                               x, y, a[0], a[1], a[2], a[3], e[0], e[1], e[2], e[3]);
                    ++bad;
                }
            }
        if (bad) printf("  mismatching_pixels=%u\n", bad);
        result(cases[i].name, bad == 0);
    }
cleanup:
    if (view.id) sg_destroy_view(view);
    if (image.id) sg_destroy_image(image);
    target_destroy(&t);
}

static void nearest_product_guard_case(void)
{
    target_t t = {0};
    unsigned char storage[257 * 4];
    sg_image image = {0}; sg_view view = {0};
    const char *name = "exact-nearest-product-overflow-guard-original-destination";
    for (int x = 0; x < 257; ++x) {
        const pixel_t p = {(unsigned char)x, (unsigned char)(x >> 8), 91, 255};
        memcpy(storage + (size_t)x * 4, &p, 4);
    }
    if (!target_create(&t, 7, 7)) { result(name, 0); goto cleanup; }
    image = sg_make_image(&(sg_image_desc){.width = 257, .height = 1,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .data = {storage, sizeof storage}});
    if (sg_query_image_state(image) != SG_RESOURCESTATE_VALID) {
        result(name, 0); goto cleanup;
    }
    view = sg_make_view(&(sg_view_desc){.texture.image = image});
    if (sg_query_view_state(view) != SG_RESOURCESTATE_VALID) {
        result(name, 0); goto cleanup;
    }
    const rmgui_gpu_texture_t tex = {.view = view, .width = 257, .height = 1,
        .src = {0, 0, 257, 1}, .alpha = RMGUI_GPU_ALPHA_STRAIGHT, .linear = 0, .v_up = 0};
    const rmgui_rect_t dst = {-(8388608 - 7), 0, 8388608, 7};
    target_begin(&t, clear_pixel); region_begin(&t);
    const rmgui_gpu_result_t status = rmgui_gpu_draw_texture(gpu, &tex, dst, bounds(&t), white_tint);
    if (status != RMGUI_GPU_OK) {
        code(name, status, RMGUI_GPU_OK);
        rmgui_gpu_end(gpu); sg_end_pass(); sg_commit();
        goto cleanup;
    }
    reference(&t, storage, 257, 1, tex.src, dst, bounds(&t), white_tint, 0, 0, 0);
    rmgui_gpu_end(gpu); target_read(&t); sg_end_pass(); sg_commit();
    unsigned bad = 0;
    for (int y = 0; y < t.h; ++y) {
        const unsigned char *a = t.actual + (size_t)(t.h - 1 - y) * (size_t)t.w * 4;
        const unsigned char *e = t.expected + (size_t)y * (size_t)t.w * 4;
        if (memcmp(a, e, (size_t)t.w * 4) != 0) {
            if (!bad) printf("  row=%d first_actual=(%u,%u) first_expected=(%u,%u)\n",
                             y, a[0], a[1], e[0], e[1]);
            ++bad;
        }
    }
    if (bad) printf("  mismatching_rows=%u\n", bad);
    result(name, bad == 0);
cleanup:
    if (view.id) sg_destroy_view(view);
    if (image.id) sg_destroy_image(image);
    target_destroy(&t);
}

static int host_setup(void)
{
#if defined(SOKOL_GLES3)
    const char *version = "#version 300 es\nprecision highp float;\n";
#else
    const char *version = "#version 430\n";
#endif
    static const float positions[] = {-1, -1, 3, -1, -1, 3};
    char vs[512], fs[256];
    (void)snprintf(vs, sizeof vs, "%sin vec2 position;void main(){gl_Position=vec4(position,0,1);}", version);
    (void)snprintf(fs, sizeof fs, "%suniform vec4 host_color;out vec4 color;void main(){color=host_color;}", version);
    host_shader = sg_make_shader(&(sg_shader_desc){
        .vertex_func.source = vs, .fragment_func.source = fs,
        .attrs[0] = {.base_type = SG_SHADERATTRBASETYPE_FLOAT, .glsl_name = "position"},
        .uniform_blocks[0] = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .size = 4 * sizeof(float), .layout = SG_UNIFORMLAYOUT_STD140,
            .glsl_uniforms[0] = {.type = SG_UNIFORMTYPE_FLOAT4,
                .array_count = 1, .glsl_name = "host_color"}}
    });
    host_vertices = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(positions)});
    host_pipeline = sg_make_pipeline(&(sg_pipeline_desc){.shader = host_shader,
        .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2,
        .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8,
        .depth.pixel_format = SG_PIXELFORMAT_NONE, .sample_count = 1});
    return sg_query_shader_state(host_shader) == SG_RESOURCESTATE_VALID &&
           sg_query_buffer_state(host_vertices) == SG_RESOURCESTATE_VALID &&
           sg_query_pipeline_state(host_pipeline) == SG_RESOURCESTATE_VALID;
}

static void host_triangle(target_t *t, int x)
{
    sg_apply_viewport(x, 0, 4, 4, true);
    sg_apply_scissor_rect(x, 0, 4, 4, true);
    sg_apply_pipeline(host_pipeline);
    sg_apply_bindings(&(sg_bindings){.vertex_buffers[0] = host_vertices});
    const float green[] = {0, 1, 0, 1};
    sg_apply_uniforms(0, &SG_RANGE(green));
    sg_draw(0, 3, 1);
    for (int y = 0; y < 4; ++y)
        for (int dx = 0; dx < 4; ++dx)
            memcpy(t->expected + ((size_t)y * (size_t)t->w + (size_t)(x + dx)) * 4,
                   &(pixel_t){0, 255, 0, 255}, 4);
}

static void host_state_case(void)
{
    target_t t = {0}; rmgui_gpu_surface_t *s = NULL;
    unsigned char p[4] = {255, 0, 0, 255}; rmgui_fb_t fb = {1, 1, p};
    if (!target_create(&t, 16, 16) || rmgui_gpu_surface_create(gpu, &s, 1, 1) != RMGUI_GPU_OK) {
        result("host-state-resources", 0); goto cleanup;
    }
    code("host-state-upload", rmgui_gpu_surface_write(s, &fb, (rmgui_rect_t){0, 0, 1, 1}), RMGUI_GPU_OK);
    target_begin(&t, clear_pixel);
    host_triangle(&t, 0);
    region_begin(&t);
    rmgui_rect_t dst = {4, 6, 8, 6}, clip = {6, 7, 4, 3};
    code("host-between-triangles-ui", rmgui_gpu_draw_surface(gpu, s, dst, clip), RMGUI_GPU_OK);
    reference(&t, p, 1, 1, (rmgui_gpu_src_t){0, 0, 1, 1}, dst, clip, white_tint, 0, 0, 0);
    rmgui_gpu_end(gpu);
    host_triangle(&t, 12);
    target_read(&t); sg_end_pass(); sg_commit();
    (void)compare(&t, "host-triangle-before-begin-and-after-end-same-pass-state-reapplied");
cleanup:
    rmgui_gpu_surface_destroy(s); target_destroy(&t);
}

static void invalid_cases(void)
{
    target_t t = {0}; rmgui_gpu_surface_t *s = NULL, *unused = NULL;
    unsigned char data[8 * 8 * 6 * 4] = {0};
    sg_image images[3] = {{0}}; sg_view views[3] = {{0}};
    sg_view destroyed = {0}, allocated = {0}, failed = {0};
    sg_image dead_image = {0}; sg_view dead_image_view = {0};
    const rmgui_rect_t full = {0, 0, 8, 8};
    rmgui_fb_t fb = {8, 8, data};
    rmgui_gpu_t *unused_gpu = NULL;
    code("create-null-output", rmgui_gpu_create(NULL, &gpu_desc), RMGUI_GPU_E_ARGS);
    code("create-null-description", rmgui_gpu_create(&unused_gpu, NULL), RMGUI_GPU_E_ARGS);
    rmgui_gpu_desc_t unsupported = gpu_desc;
    unsupported.color_format = SG_PIXELFORMAT_DEPTH;
    code("create-unsupported-color-format", rmgui_gpu_create(&unused_gpu, &unsupported), RMGUI_GPU_E_BACKEND);
    code("surface-null-owner", rmgui_gpu_surface_create(NULL, &unused, 8, 8), RMGUI_GPU_E_ARGS);
    code("surface-empty-size", rmgui_gpu_surface_create(gpu, &unused, 0, 8), RMGUI_GPU_E_ARGS);
    code("surface-null-output", rmgui_gpu_surface_create(gpu, NULL, 8, 8), RMGUI_GPU_E_ARGS);
    code("surface-device-limit", rmgui_gpu_surface_create(gpu, &unused, sg_query_limits().max_image_size_2d + 1, 1), RMGUI_GPU_E_LIMIT);
    code("write-null-surface", rmgui_gpu_surface_write(NULL, &fb, full), RMGUI_GPU_E_ARGS);
    if (!target_create(&t, 8, 8) || rmgui_gpu_surface_create(gpu, &s, 8, 8) != RMGUI_GPU_OK) {
        result("invalid-case-resources", 0); goto cleanup;
    }
    code("write-null-framebuffer", rmgui_gpu_surface_write(s, NULL, full), RMGUI_GPU_E_ARGS);
    code("write-empty-dirty", rmgui_gpu_surface_write(s, &fb, (rmgui_rect_t){0, 0, 0, 8}), RMGUI_GPU_E_ARGS);
    code("write-clipped-empty-dirty", rmgui_gpu_surface_write(s, &fb, (rmgui_rect_t){8, 8, 1, 1}), RMGUI_GPU_E_ARGS);
    rmgui_gpu_texture_t tex = {.view = t.texture, .width = 8, .height = 8,
        .src = {0, 0, 8, 8}, .v_up = 1};
    code("draw-outside-region", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_STATE);
    rmgui_gpu_begin(gpu, &(rmgui_gpu_frame_t){8, 8});
    code("begin-outside-host-pass-stays-inactive", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_STATE);
    const sg_image_type types[] = {SG_IMAGETYPE_2D, SG_IMAGETYPE_3D, SG_IMAGETYPE_CUBE};
    for (int i = 0; i < 3; ++i) {
        images[i] = sg_make_image(&(sg_image_desc){.type = types[i], .width = 8, .height = 8,
            .num_slices = i == 1 ? 2 : i == 2 ? 6 : 1,
            .pixel_format = i == 0 ? SG_PIXELFORMAT_R8 : SG_PIXELFORMAT_RGBA8,
            .data = {data, i == 0 ? 64 : i == 1 ? 512 : sizeof data}});
        views[i] = sg_make_view(&(sg_view_desc){.texture.image = images[i]});
        result("wrong-image-fixture-is-valid", sg_query_image_state(images[i]) == SG_RESOURCESTATE_VALID &&
               sg_query_view_state(views[i]) == SG_RESOURCESTATE_VALID);
    }
    destroyed = sg_make_view(&(sg_view_desc){.texture.image = images[0]});
    sg_destroy_view(destroyed);
    allocated = sg_alloc_view();
    failed = sg_alloc_view();
    sg_fail_view(failed);
    dead_image = sg_make_image(&(sg_image_desc){.width = 8, .height = 8,
        .data = {data, 256}});
    dead_image_view = sg_make_view(&(sg_view_desc){.texture.image = dead_image});
    sg_destroy_image(dead_image); dead_image.id = 0;
    target_begin(&t, clear_pixel);
    code("write-inside-host-pass", rmgui_gpu_surface_write(s, &fb, full), RMGUI_GPU_E_STATE);
    rmgui_gpu_begin(gpu, NULL);
    code("begin-null-frame-stays-inactive", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_STATE);
    region_begin(&t);
    code("draw-unwritten-surface", rmgui_gpu_draw_surface(gpu, s, full, full), RMGUI_GPU_E_STATE);
    code("draw-null-surface", rmgui_gpu_draw_surface(gpu, NULL, full, full), RMGUI_GPU_E_ARGS);
    code("draw-null-texture", rmgui_gpu_draw_texture(gpu, NULL, full, full, white_tint), RMGUI_GPU_E_ARGS);
    tex.view = (sg_view){0};
    code("draw-zero-view", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_VIEW);
    tex.view = destroyed;
    code("draw-destroyed-view", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_VIEW);
    tex.view = allocated;
    code("draw-allocated-uninitialized-view", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_VIEW);
    tex.view = failed;
    code("draw-failed-resource", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_BACKEND);
    tex.view = dead_image_view;
    code("draw-view-with-destroyed-image", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_VIEW);
    tex.view = t.attachment;
    code("draw-attachment-not-texture-view", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_VIEW);
    const char *names[] = {"draw-r8-image", "draw-3d-image", "draw-cube-image"};
    for (int i = 0; i < 3; ++i) {
        tex.view = views[i];
        code(names[i], rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_VIEW);
    }
    tex.view = t.texture;
    tex.src.w = 0;
    code("draw-empty-source", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_ARGS);
    tex.src.w = 8; tex.src.x = -1;
    code("draw-source-outside-image", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_ARGS);
    tex.src.x = 0;
    code("draw-empty-destination", rmgui_gpu_draw_texture(gpu, &tex, (rmgui_rect_t){0}, full, white_tint), RMGUI_GPU_E_ARGS);
    code("draw-empty-clip", rmgui_gpu_draw_texture(gpu, &tex, full, (rmgui_rect_t){0}, white_tint), RMGUI_GPU_E_ARGS);
    tex.width = 7;
    tex.src.w = 7;
    code("draw-wrong-image-dimensions", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_ARGS);
    tex.width = 8; tex.src.w = 8;
    tex.src.x = NAN;
    code("draw-nonfinite-source", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_ARGS);
    tex.src.x = 0;
    code("draw-null-owner", rmgui_gpu_draw_texture(NULL, &tex, full, full, white_tint), RMGUI_GPU_E_ARGS);
    code("draw-clipped-outside-pass", rmgui_gpu_draw_texture(gpu, &tex, full, (rmgui_rect_t){10, 10, 2, 2}, white_tint), RMGUI_GPU_E_ARGS);
    rmgui_gpu_end(gpu);
    code("draw-after-end", rmgui_gpu_draw_texture(gpu, &tex, full, full, white_tint), RMGUI_GPU_E_STATE);
    target_read(&t); sg_end_pass(); sg_commit();
    (void)compare(&t, "rejected-draws-leave-target-unchanged");
cleanup:
    if (allocated.id) sg_destroy_view(allocated);
    if (failed.id) sg_destroy_view(failed);
    if (dead_image_view.id) sg_destroy_view(dead_image_view);
    if (dead_image.id) sg_destroy_image(dead_image);
    for (int i = 0; i < 3; ++i) {
        if (views[i].id) sg_destroy_view(views[i]);
        if (images[i].id) sg_destroy_image(images[i]);
    }
    rmgui_gpu_destroy(unused_gpu); rmgui_gpu_surface_destroy(unused);
    rmgui_gpu_surface_destroy(s); target_destroy(&t);
}

static double wall_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) return 0;
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1000000.0;
}

static void large_case(void)
{
    target_t t = {0}; rmgui_gpu_surface_t *s = NULL;
    const int w = 3840, h = 2160;
    unsigned char *pixels = malloc((size_t)w * (size_t)h * 4);
    rmgui_fb_t fb = {w, h, pixels};
    rmgui_rect_t dirty = {1911, 1073, 17, 13};
    if (!pixels || !target_create(&t, w, h) || rmgui_gpu_surface_create(gpu, &s, w, h) != RMGUI_GPU_OK) {
        result("3840x2160-resources", 0); goto cleanup;
    }
    fill(pixels, w, h, (pixel_t){7, 29, 83, 255});
    double start = wall_ms();
    rmgui_gpu_result_t status = rmgui_gpu_surface_write(s, &fb, bounds(&t));
    double full_ms = wall_ms() - start;
    code("3840x2160-full-upload", status, RMGUI_GPU_OK); sg_commit();
    fill(pixels, w, h, (pixel_t){255, 0, 255, 255});
    for (int y = dirty.y; y < dirty.y + dirty.h; ++y)
        for (int x = dirty.x; x < dirty.x + dirty.w; ++x)
            memcpy(pixels + ((size_t)y * (size_t)w + (size_t)x) * 4, &(pixel_t){241, 131, 19, 255}, 4);
    start = wall_ms(); status = rmgui_gpu_surface_write(s, &fb, dirty);
    double dirty_ms = wall_ms() - start;
    code("3840x2160-dirty-upload", status, RMGUI_GPU_OK);
    printf("INFO surface_write wall_ms full=%.6f dirty=%.6f full_bytes=%zu dirty_bytes=%d (CPU submission; not GPU timing)\n",
           full_ms, dirty_ms, (size_t)w * (size_t)h * 4, dirty.w * dirty.h * 4);
    target_begin(&t, (pixel_t){7, 29, 83, 255}); region_begin(&t);
    code("3840x2160-retained-draw", rmgui_gpu_draw_surface(gpu, s, bounds(&t), bounds(&t)), RMGUI_GPU_OK);
    for (int y = dirty.y; y < dirty.y + dirty.h; ++y)
        for (int x = dirty.x; x < dirty.x + dirty.w; ++x)
            memcpy(t.expected + ((size_t)y * (size_t)w + (size_t)x) * 4, &(pixel_t){241, 131, 19, 255}, 4);
    target_finish(&t, "3840x2160-dirty-only-retains-entire-rest");
cleanup:
    free(pixels); rmgui_gpu_surface_destroy(s); target_destroy(&t);
}

static void showcase_cases(const char *dir)
{
    const int pages[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 11, 13};
    const char *names[] = {"BUTTON", "DROPDOWN-LIST_ROW", "SLIDER", "CHOICE", "TEXT_FIELD", "TAB", "WINDOW", "CONTEXT_MENU", "CHART", "SCROLLBAR", "PROGRESS"};
    for (size_t i = 0; i < sizeof pages / sizeof pages[0]; ++i) {
        target_t t = {0}; rmgui_gpu_surface_t *s = NULL;
        unsigned char *pixels = NULL; FILE *file = NULL;
        char path[1024], name[128];
        (void)snprintf(name, sizeof name, "retained-ui-%s-page-%d", names[i], pages[i]);
        (void)snprintf(path, sizeof path, "%s/page-%d.raw", dir, pages[i]);
        pixels = malloc((size_t)1180 * 760 * 4);
        file = fopen(path, "rb");
        if (!pixels || !file) { result(name, 0); goto cleanup; }
        if (fread(pixels, 1, (size_t)1180 * 760 * 4, file) != (size_t)1180 * 760 * 4 || fgetc(file) != EOF) {
            result(name, 0); goto cleanup;
        }
        if (fclose(file) != 0) { file = NULL; result(name, 0); goto cleanup; }
        file = NULL;
        if (!target_create(&t, 1180, 760) || rmgui_gpu_surface_create(gpu, &s, 1180, 760) != RMGUI_GPU_OK) {
            result(name, 0); goto cleanup;
        }
        rmgui_fb_t fb = {1180, 760, pixels};
        code("retained-ui-upload", rmgui_gpu_surface_write(s, &fb, bounds(&t)), RMGUI_GPU_OK);
        target_begin(&t, clear_pixel); region_begin(&t);
        code("retained-ui-draw", rmgui_gpu_draw_surface(gpu, s, bounds(&t), bounds(&t)), RMGUI_GPU_OK);
        reference(&t, pixels, 1180, 760, (rmgui_gpu_src_t){0, 0, 1180, 760}, bounds(&t), bounds(&t), white_tint, 0, 0, 0);
        target_finish(&t, name);
        (void)snprintf(name, sizeof name, "retained-ui-%s-no-upload-next-frame", names[i]);
        target_begin(&t, clear_pixel); region_begin(&t);
        code("retained-ui-retained-draw", rmgui_gpu_draw_surface(gpu, s, bounds(&t), bounds(&t)), RMGUI_GPU_OK);
        reference(&t, pixels, 1180, 760, (rmgui_gpu_src_t){0, 0, 1180, 760}, bounds(&t), bounds(&t), white_tint, 0, 0, 0);
        target_finish(&t, name);
cleanup:
        if (file) (void)fclose(file);
        free(pixels); rmgui_gpu_surface_destroy(s); target_destroy(&t);
    }
}

static void invalid_upload(void)
{
    target_t t = {0}; rmgui_gpu_surface_t *s = NULL;
    unsigned char pixels[4] = {255, 0, 0, 255}; rmgui_fb_t fb = {1, 1, pixels};
    if (!target_create(&t, 1, 1) || rmgui_gpu_surface_create(gpu, &s, 1, 1) != RMGUI_GPU_OK) {
        result("throwaway-invalid-upload-resources", 0); goto cleanup;
    }
    fprintf(stderr, "THROWAWAY --invalid-upload: deliberately submitting sg_copy_buffer_to_image inside a host pass; validation may terminate this process\n");
    sg_buffer staging = sg_make_buffer(&(sg_buffer_desc){.size = 4,
        .usage = {.staging_buffer = true, .write_transient = true, .copy_src = true}});
    sg_image image = sg_make_image(&(sg_image_desc){.width = 1, .height = 1, .usage.copy_dst = true});
    target_begin(&t, clear_pixel);
    code("throwaway-surface-write-inside-pass", rmgui_gpu_surface_write(s, &fb, (rmgui_rect_t){0, 0, 1, 1}), RMGUI_GPU_E_STATE);
    sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){.src.buffer = staging, .dst.image = image});
    sg_end_pass(); sg_commit(); sg_destroy_image(image); sg_destroy_buffer(staging);
cleanup:
    rmgui_gpu_surface_destroy(s); target_destroy(&t);
}

int main(int argc, char **argv)
{
    const char *showcase_dir = NULL; int invalid = 0, nearest_only = 0;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--showcase-dir") == 0 && i + 1 < argc) showcase_dir = argv[++i];
        else if (strcmp(argv[i], "--invalid-upload") == 0) invalid = 1;
        else if (strcmp(argv[i], "--nearest-only") == 0) nearest_only = 1;
        else { fprintf(stderr, "usage: %s [--showcase-dir DIR] [--invalid-upload] | --nearest-only\n", argv[0]); return 2; }
    }
    if (nearest_only && (invalid || showcase_dir)) {
        fprintf(stderr, "--nearest-only cannot be combined with other selections\n");
        return 2;
    }
    if (!context_open()) { result("host-context", 0); context_close(); return 1; }
    code("create-without-sg-instance", rmgui_gpu_create(&gpu, &gpu_desc), RMGUI_GPU_E_STATE);
    sg_setup(&(sg_desc){.environment.defaults = {
        .color_format = SG_PIXELFORMAT_RGBA8, .depth_format = SG_PIXELFORMAT_NONE,
        .sample_count = 1}, .logger.func = logger});
    if (!sg_isvalid()) { result("sg-setup", 0); context_close(); return 1; }
    if (rmgui_gpu_create(&gpu, &gpu_desc) != RMGUI_GPU_OK || !host_setup()) {
        result("gpu-host-resources", 0); goto cleanup;
    }
    if (invalid) invalid_upload();
    else {
        if (nearest_only) {
            printf("gpu-sokol: selection=nearest-only (showcase and other cases not run)\n");
            nearest_cases(); nearest_boundary_cases();
            nearest_product_guard_case();
        } else {
            surface_cases(); skinny_surface_case(); external_cases();
            nearest_cases(); nearest_boundary_cases();
            nearest_product_guard_case();
            host_state_case(); invalid_cases(); large_case();
            if (showcase_dir) showcase_cases(showcase_dir);
            else result("retained-ui-fixtures-required", 0);
        }
        GLenum error = glGetError();
        printf("GL final error=0x%x\n", (unsigned)error);
        result("GL-no-errors", error == GL_NO_ERROR);
    }
cleanup:
    rmgui_gpu_destroy(gpu);
    if (host_pipeline.id) sg_destroy_pipeline(host_pipeline);
    if (host_shader.id) sg_destroy_shader(host_shader);
    if (host_vertices.id) sg_destroy_buffer(host_vertices);
    sg_shutdown(); context_close();
    if (!invalid) result("sokol-zero-error-and-panic-logs", log_errors == 0);
    printf("gpu-sokol: passed=%u failed=%u\n", passes, failures);
    return failures ? 1 : 0;
}
