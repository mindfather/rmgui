#define _POSIX_C_SOURCE 200809L
#define SOKOL_IMPL
#define SOKOL_TRACE_HOOKS
#include "gpu_replay_internal.h"
#include "gpu_replay_fx_destread.h"
#include "target_effects.h"
#include "target_layer.h"
#include "target_composite.h"
#include "target_font.h"
#include "image_fill_internal.h"
#include "mask.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gpu_replay_tolerances.h"

#define CW 64
#define CH 56
#define W (CW * 5)
#define H (CH * 4)
#define BYTES (W * H * 4)
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
enum { DROP = 1, SOURCE, ORDER, CLIP, FLIP, FILTER, OPACITY };
#define BIT(x) (1u << (x))
#define COMMON (BIT(DROP) | BIT(SOURCE) | BIT(ORDER) | BIT(CLIP) | BIT(OPACITY))
typedef struct { unsigned op, tolerance, controls; const char *name; } case_t;
static const case_t cases[] = {
    {RMGUI_CMD_RECT, RMGUI_CMD_RECT, COMMON, "rect"},
    {RMGUI_CMD_GLYPH, RMGUI_CMD_GLYPH, COMMON, "text-glyphs"},
    {RMGUI_CMD_NINE_SHADE, TOL_PAINTER_IMAGE, COMMON, "nine-shade-skin"},
    {RMGUI_CMD_STROKE_ROUNDED, RMGUI_CMD_STROKE_ROUNDED, COMMON, "stroke-two-overdraw"},
    {RMGUI_CMD_GLOW_ROUNDED, RMGUI_CMD_GLOW_ROUNDED, COMMON, "glow-two-overdraw"},
    {RMGUI_CMD_FRAME_SHADOW, RMGUI_CMD_FRAME_SHADOW, COMMON, "frame-aa-two-overdraw"},
    {RMGUI_CMD_FRAME_SHADOW, TOL_FRAME_SOLID, COMMON, "frame-solid-two-overdraw"},
    {RMGUI_CMD_GRADIENT_LINEAR, RMGUI_CMD_GRADIENT_LINEAR, COMMON, "gradient-linear"},
    {RMGUI_CMD_GRADIENT_RADIAL, RMGUI_CMD_GRADIENT_RADIAL, COMMON, "gradient-radial"},
    {RMGUI_CMD_BACKDROP_RADIAL, RMGUI_CMD_BACKDROP_RADIAL, COMMON, "backdrop-radial"},
    {RMGUI_CMD_BACKDROP_NOISE, RMGUI_CMD_BACKDROP_NOISE, COMMON, "backdrop-noise"},
    {RMGUI_CMD_BACKDROP_TILE, RMGUI_CMD_BACKDROP_TILE, COMMON | BIT(FLIP), "backdrop-tile"},
    {RMGUI_CMD_EMBOSS, RMGUI_CMD_EMBOSS, COMMON, "emboss"},
    {RMGUI_CMD_PARTICLES, RMGUI_CMD_PARTICLES, COMMON, "particles"},
    {RMGUI_CMD_MASK_FILL, RMGUI_CMD_MASK_FILL, COMMON, "mask-fill"},
    {RMGUI_CMD_INVERT, RMGUI_CMD_INVERT, BIT(DROP) | BIT(SOURCE) | BIT(ORDER) | BIT(CLIP), "invert"},
    {RMGUI_CMD_CAPTURE, RMGUI_CMD_CAPTURE, BIT(DROP) | BIT(SOURCE) | BIT(ORDER) | BIT(CLIP) | BIT(FLIP), "capture-later-sample"},
    {RMGUI_CMD_LAYER, RMGUI_CMD_LAYER, COMMON | BIT(FLIP) | BIT(FILTER), "layer"},
    {RMGUI_CMD_LAYER_SHADOW, RMGUI_CMD_LAYER_SHADOW, COMMON | BIT(FLIP) | BIT(FILTER), "layer-shadow"},
    {RMGUI_CMD_COMPOSITE, TOL_PAINTER_IMAGE, COMMON | BIT(FLIP), "composite"}
};
#define CASES (sizeof cases / sizeof *cases)
_Static_assert(CASES == 20, "Every mixed cell is assigned");
typedef struct {
    rmgui_draw_stream_t stream;
    rmgui_draw_command_t commands[256];
    rmgui_draw_resource_t resources[64];
    union { max_align_t align; unsigned char bytes[131072]; } payload;
} recording_t;
static recording_t root, children[2];
static unsigned char direct[BYTES], expected[BYTES], actual[BYTES], baseline[BYTES], raw[BYTES];
static unsigned char scratch[131072], child_bytes[18 * 14 * 4], capture_bytes[3][16 * 12 * 4];
static unsigned char picture_bytes[8 * 7 * 4], flipped_bytes[8 * 7 * 4], mask_bytes[9 * 7], faint_mask_bytes[9 * 7];
static rmgui_fb_t picture = {8, 7, picture_bytes}, flipped = {8, 7, flipped_bytes};
static rmgui_fb_t captures[3] = {{16, 12, capture_bytes[0]}, {16, 12, capture_bytes[1]}, {16, 12, capture_bytes[2]}};
static rmgui_fb_t *captured;
static rmgui_mask_t shape = {9, 7, mask_bytes}, faint_shape = {9, 7, faint_mask_bytes};
static rmgui_backdrop_palette_t palettes[2], faint_palettes[2];
static rmgui_font_t font;
static unsigned char *font_bytes;
static rmgui_replay_t *replay;
static sg_image output_image;
static sg_view attachment;
static unsigned errors;
static int allocation_guard;
static size_t traced_draws, traced_passes, traced_resources;
#ifdef __EMSCRIPTEN__
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
EM_JS(void, renderer_identity, (void), {
    var gl = GL.currentContext.GLctx;
    var ext = gl.getExtension('WEBGL_debug_renderer_info');
    Module.print('GL unmasked renderer=' + (ext ? gl.getParameter(ext.UNMASKED_RENDERER_WEBGL) : 'unavailable'));
})
#else
static EGLDisplay display;
static EGLContext context;
static EGLSurface surface;
#endif
#ifdef REPLAY_WRAP_ALLOC
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void *__wrap_malloc(size_t n) { CHECK(!allocation_guard); return __real_malloc(n); }
void *__wrap_calloc(size_t n, size_t m) { CHECK(!allocation_guard); return __real_calloc(n, m); }
void *__wrap_realloc(void *p, size_t n) { CHECK(!allocation_guard); return __real_realloc(p, n); }
#endif
static void logger(const char *tag, uint32_t level, uint32_t item,
    const char *message, uint32_t line, const char *file, void *user)
{
    (void)item; (void)line; (void)file; (void)user;
    if (level <= 1) ++errors;
    fprintf(stderr, "%s %u %s\n", tag, (unsigned)level, message ? message : "");
}
static void trace_draw(int first, int count, int instances, void *user)
{
    (void)first; (void)count; (void)instances; (void)user; ++traced_draws;
}
static void trace_draw_ex(int first, int count, int instances, int vertex, int instance, void *user)
{
    (void)vertex; (void)instance; trace_draw(first, count, instances, user);
}
static void trace_pass(const sg_pass *pass, void *user)
{
    (void)pass; (void)user; ++traced_passes;
}
#define TRACE_RESOURCE(name, type) \
static void name(type handle, void *user) \
{ (void)handle; (void)user; ++traced_resources; CHECK(!allocation_guard); }
TRACE_RESOURCE(trace_buffer, sg_buffer)
TRACE_RESOURCE(trace_image, sg_image)
TRACE_RESOURCE(trace_sampler, sg_sampler)
TRACE_RESOURCE(trace_shader, sg_shader)
TRACE_RESOURCE(trace_pipeline, sg_pipeline)
TRACE_RESOURCE(trace_view, sg_view)
#define TRACE_MAKE(name, type) \
static void name(const type##_desc *desc, type handle, void *user) \
{ (void)desc; (void)handle; (void)user; ++traced_resources; CHECK(!allocation_guard); }
TRACE_MAKE(trace_make_buffer, sg_buffer)
TRACE_MAKE(trace_make_image, sg_image)
TRACE_MAKE(trace_make_sampler, sg_sampler)
TRACE_MAKE(trace_make_shader, sg_shader)
TRACE_MAKE(trace_make_pipeline, sg_pipeline)
TRACE_MAKE(trace_make_view, sg_view)

static void context_open(void)
{
#ifdef __EMSCRIPTEN__
    EmscriptenWebGLContextAttributes a;
    emscripten_webgl_init_context_attributes(&a);
    a.majorVersion = 2; a.alpha = EM_TRUE; a.depth = EM_FALSE;
    a.stencil = EM_FALSE; a.antialias = EM_FALSE;
    context = emscripten_webgl_create_context("#canvas", &a);
    CHECK(context > 0);
    CHECK(emscripten_webgl_make_context_current(context) == EMSCRIPTEN_RESULT_SUCCESS);
#else
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    CHECK(platform != NULL);
    display = platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    EGLint major, minor, count;
    CHECK(display != EGL_NO_DISPLAY && eglInitialize(display, &major, &minor));
    const EGLint config_args[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
#ifdef SOKOL_GLES3
        EGL_OPENGL_ES3_BIT,
#else
        EGL_OPENGL_BIT,
#endif
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    const EGLint context_args[] = {
#ifdef SOKOL_GLES3
        EGL_CONTEXT_CLIENT_VERSION, 3,
#else
        EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
#endif
        EGL_NONE};
    const EGLint surface_args[] = {EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE};
    EGLConfig config;
#ifdef SOKOL_GLES3
    CHECK(eglBindAPI(EGL_OPENGL_ES_API));
#else
    CHECK(eglBindAPI(EGL_OPENGL_API));
#endif
    CHECK(eglChooseConfig(display, config_args, &config, 1, &count) && count == 1);
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_args);
    surface = eglCreatePbufferSurface(display, config, surface_args);
    CHECK(context != EGL_NO_CONTEXT && surface != EGL_NO_SURFACE);
    CHECK(eglMakeCurrent(display, surface, surface, context));
#endif
    printf("GL version=%s\nGL renderer=%s\nGL vendor=%s\n", glGetString(GL_VERSION),
        glGetString(GL_RENDERER), glGetString(GL_VENDOR));
#ifdef __EMSCRIPTEN__
    renderer_identity();
#endif
}
static void context_close(void)
{
#ifdef __EMSCRIPTEN__
    CHECK(emscripten_webgl_destroy_context(context) == EMSCRIPTEN_RESULT_SUCCESS);
#else
    CHECK(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    CHECK(eglDestroySurface(display, surface)); CHECK(eglDestroyContext(display, context));
    CHECK(eglTerminate(display));
#endif
}
static rmgui_target_t recording(recording_t *r, int width, int height)
{
    memset(r, 0, sizeof *r);
    r->stream = (rmgui_draw_stream_t){.commands = r->commands, .command_capacity = 256,
        .resources = r->resources, .resource_capacity = 64,
        .payload = r->payload.bytes, .payload_capacity = sizeof r->payload.bytes};
    return rmgui_target_record(&r->stream, width, height);
}
static rmgui_rect_t cell(size_t i)
{
    return (rmgui_rect_t){(int)(i % 5) * CW, (int)(i / 5) * CH, CW, CH};
}
static rmgui_color_t ink(int index, int mutation)
{
    rmgui_color_t c = index ? (rmgui_color_t){31, 193, 87, 149} :
        (rmgui_color_t){213, 47, 113, 191};
    if (mutation == SOURCE) { c.r ^= 255; c.g ^= 127; }
    if (mutation == OPACITY) c.a = 37;
    return c;
}
static void layer_paint(rmgui_target_t *t, size_t i, rmgui_rect_t rect,
    rmgui_rect_t clip, int mutation)
{
    memset(child_bytes, 0, sizeof child_bytes);
    rmgui_fb_t fb = {18, 14, child_bytes};
    rmgui_target_t child = t->kind == RMGUI_TARGET_CPU ? rmgui_target_cpu(&fb) :
        recording(&children[i == 18], 18, 14);
    rmgui_draw_fill_rect_to(&child, (rmgui_rect_t){0, 0, 18, 14}, ink(0, mutation));
    rmgui_draw_fill_rect_to(&child, (rmgui_rect_t){1, 1, 6, 4}, (rmgui_color_t){17, 239, 53, 255});
    rmgui_draw_fill_rect_to(&child, (rmgui_rect_t){11, 8, 7, 6}, (rmgui_color_t){31, 61, 229, 173});
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    transform.scale_x_q16 = 98304; transform.scale_y_q16 = 81920;
    transform.offset_x_q16 = 16384; transform.offset_y_q16 = 32768;
    transform.filter = mutation == FILTER ? RMGUI_LAYER_FILTER_NEAREST : RMGUI_LAYER_FILTER_BILINEAR;
    transform.opacity = mutation == OPACITY ? 37 : 183;
    if (mutation == FLIP) transform.rotation_turns_q16 = 32768;
    rmgui_layer_shadow_t shadow = {.offset_x = 7, .offset_y = 5, .corner_radius = 2,
        .blur_px = 4, .color = {19, 31, 71, 173}, .mode = RMGUI_DRAW_MODE_OVER};
    rect.w = 18; rect.h = 14;
    CHECK(rmgui_layer_composite_to(t, &child, rect, clip, &transform, i == 18 ? &shadow : NULL) == 0);
}
static void paint_case(rmgui_target_t *t, size_t i, int mutation)
{
    rmgui_rect_t box = cell(i), clip = {box.x + 8, box.y + 8, 44, 39};
    rmgui_rect_t rect = {box.x + 5, box.y + 7, 45, 35};
    if (mutation == CLIP) { clip.x += 15; clip.w -= 15; }
    rmgui_draw_point_t from = {(box.x + 9) * 65536 + 113, (box.y + 11) * 65536 + 321};
    rmgui_draw_point_t to = {(box.x + 43) * 65536 + 173, (box.y + 35) * 65536 + 711};
    rmgui_corner_radii_t radii = {9, 4, 13, 17};
    rmgui_nine_patch_t nine = {{2, 1, 2, 2}, 1, 1, 0};
    rmgui_rect_t src = {0, 0, 8, 7};
    rmgui_rect_t base = rect;
    int count = cases[i].op == RMGUI_CMD_RECT ||
        (cases[i].op >= RMGUI_CMD_STROKE_ROUNDED &&
         cases[i].op <= RMGUI_CMD_FRAME_SHADOW) ? 2 : 1;
    for (int item = 0; item < count; ++item) {
        int n = mutation == ORDER ? count - 1 - item : item;
        rect = base; rect.x += n * 3; rect.y += n * 2;
        rmgui_color_t c = ink(n, mutation);
        rmgui_gradient_stop_t stops[] = {{0, c}, {23117, ink(!n, mutation)}, {65535, {7, 31, 211, 91}}};
        switch (cases[i].op) {
        case RMGUI_CMD_RECT:
            rmgui_draw_fill_rect_to(t, rmgui_rect_intersect(rect, clip), c); break;
        case RMGUI_CMD_GLYPH:
            rmgui_font_draw_to(&font, t, clip, box.x + 7 + n * 3, box.y + 13 + n * 4,
                mutation == SOURCE ? "BUG" : "GPU", 3, 18, c); break;
        case RMGUI_CMD_NINE_SHADE:
            CHECK(rmgui__draw_nine_patch_bevel_to(t, clip, rect, &picture, src,
                &nine, 173, c, ink(!n, mutation),
                (rmgui_color_t){17, 43, 79, 181}) == 0); break;
        case RMGUI_CMD_STROKE_ROUNDED:
            CHECK(rmgui_draw_stroke_rounded_to(t, clip, rect, radii, 98305, c, RMGUI_DRAW_MODE_OVER) == 0); break;
        case RMGUI_CMD_GLOW_ROUNDED:
            CHECK(rmgui_draw_glow_rounded_to(t, clip, rect, radii, 7, c, RMGUI_DRAW_MODE_OVER) == 0); break;
        case RMGUI_CMD_FRAME_SHADOW:
            rmgui_draw_frame_shadow_to(t, rect, clip, 11, i == 6 ? 0 : 7, c); break;
        case RMGUI_CMD_GRADIENT_LINEAR:
            CHECK(rmgui_gradient_linear_to(t, clip, rect, from, to, stops, 3, RMGUI_DRAW_MODE_OVER) == 0); break;
        case RMGUI_CMD_GRADIENT_RADIAL:
            CHECK(rmgui_gradient_radial_to(t, clip, rect, to, 27 * 65536, 19 * 65536,
                stops, 3, RMGUI_DRAW_MODE_OVER) == 0); break;
        case RMGUI_CMD_BACKDROP_RADIAL:
            rmgui_backdrop_radial_to(t, rmgui_rect_intersect(rect, clip), box.x + 19 + n * 9,
                box.y + 21, 31, mutation == OPACITY ? &faint_palettes[n] :
                &palettes[mutation == SOURCE ? !n : n], RMGUI_DRAW_MODE_OVER); break;
        case RMGUI_CMD_BACKDROP_NOISE:
            rmgui_backdrop_noise_to(t, rmgui_rect_intersect(rect, clip), 0xabcdef09u + (unsigned)n * 919u,
                3, -47, 31, mutation == OPACITY ? &faint_palettes[n] :
                &palettes[mutation == SOURCE ? !n : n], RMGUI_DRAW_MODE_OVER); break;
        case RMGUI_CMD_BACKDROP_TILE:
            rmgui_backdrop_tile_shaped_to(t, rmgui_rect_intersect(rect, clip),
                mutation == FLIP || mutation == SOURCE ? &flipped : &picture,
                -15 + n * 3, 17 - n * 5, mutation == OPACITY ? &faint_shape : &shape, RMGUI_DRAW_MODE_OVER); break;
        case RMGUI_CMD_EMBOSS:
            rmgui_draw_emboss_to(t, rect, &shape, 3, (rmgui_emboss_direction_t)(n ? 5 : 1),
                (rmgui_emboss_relief_t)n, c, ink(!n, mutation), clip); break;
        case RMGUI_CMD_PARTICLES: {
            rmgui_particle_t pool[3];
            for (int p = 0; p < 3; ++p) pool[p] = (rmgui_particle_t){
                .x_q16 = (box.x + 19 + p * 8) * 65536 + 17331,
                .y_q16 = (box.y + 23 + p * 4) * 65536 - 8313,
                .vx_q16 = (83 - p * 27) * 65536, .vy_q16 = (p * 23 - 38) * 65536,
                .spin_turns_q16 = p * 7133, .age_ms = (uint16_t)(p * 53), .life_ms = 721,
                .w = (uint8_t)(17 - p * 2), .h = (uint8_t)(13 - p), .shape = (uint8_t)p, .color = c};
            rmgui_particle_paint_to(t, clip, pool, 3, RMGUI_DRAW_MODE_OVER, RMGUI_MOTION_EASE_IN_OUT_QUAD, 137); break;
        }
        case RMGUI_CMD_MASK_FILL: rmgui_mask_fill_to(t, rect, clip, &shape, c); break;
        case RMGUI_CMD_INVERT:
            if (n == 0) {
                rmgui_draw_fill_rect_to(t, rect, (rmgui_color_t){mutation == SOURCE ? 191 : 37, 71, 109, 255});
                rmgui_invert_to(t, rect, clip);
            }
            break;
        case RMGUI_CMD_CAPTURE:
            if (n == 0) {
                rmgui_rect_t area = {box.x + 5, box.y + 9, 16, 12};
                rmgui_draw_fill_rect_to(t, area, (rmgui_color_t){mutation == SOURCE ? 17 : 211, 37, 83, 255});
                int top = mutation == FLIP ? area.y + 7 : area.y + 2;
                int bottom = mutation == FLIP ? area.y + 1 : area.y + 7;
                rmgui_draw_fill_rect_to(t, (rmgui_rect_t){area.x + 1, top, 5, 3}, (rmgui_color_t){17, 239, 53, 255});
                rmgui_draw_fill_rect_to(t, (rmgui_rect_t){area.x + 9, bottom, 6, 4}, (rmgui_color_t){31, 61, 229, 255});
                if (mutation == CLIP) ++area.x;
                if (mutation != DROP) rmgui_capture_to(t, area, captured);
                rmgui_draw_fill_rect_to(t, area, (rmgui_color_t){71, 13, 193, 255});
                rmgui_fb_composite_to(t, captured, (rmgui_rect_t){0, 0, 16, 12},
                    (rmgui_rect_t){box.x + 29, box.y + 27, 16, 12}, box, box, 0, NULL,
                    box, 0, (rmgui_color_t){255, 255, 255, 255});
            }
            break;
        case RMGUI_CMD_LAYER: case RMGUI_CMD_LAYER_SHADOW:
            if (n == 0) layer_paint(t, i, rect, clip, mutation);
            break;
        case RMGUI_CMD_COMPOSITE:
            rmgui_fb_composite_to(t, mutation == SOURCE || mutation == FLIP ? &flipped : &picture, src, rect, clip,
                rect, 6, &shape, rect, 0, c); break;
        default: CHECK(0);
        }
    }
}
static void scene(rmgui_target_t *t, int changed, int mutation)
{
    if (t->kind == RMGUI_TARGET_RECORD) {
        CHECK(rmgui_font_prepare_to(&font, t, "GPUB", 4, 18) == 0);
    }
    rmgui_fb_clear_to(t, (rmgui_color_t){23, 53, 97, 255});
    for (size_t i = 0; i < CASES; ++i) {
        rmgui_rect_t box = cell(i);
        rmgui_rect_t marker = {box.x + 12, box.y + 15, 31, 24};
        int m = changed == (int)i ? mutation : 0;
        if (m != ORDER) rmgui_draw_fill_rect_to(t, marker, (rmgui_color_t){47, 131, 197, 255});
        if (m != DROP || cases[i].op == RMGUI_CMD_CAPTURE) paint_case(t, i, m);
        if (m == ORDER) rmgui_draw_fill_rect_to(t, marker, (rmgui_color_t){47, 131, 197, 255});
    }
}
static void fixtures(void)
{
    FILE *f = fopen("assets/fonts/NotoSans-Regular.ttf", "rb");
    CHECK(f != NULL && fseek(f, 0, SEEK_END) == 0);
    long bytes = ftell(f); CHECK(bytes > 0 && bytes <= 16 * 1024 * 1024);
    CHECK(fseek(f, 0, SEEK_SET) == 0);
    font_bytes = malloc((size_t)bytes); CHECK(font_bytes != NULL);
    CHECK(fread(font_bytes, 1, (size_t)bytes, f) == (size_t)bytes && fclose(f) == 0);
    CHECK(rmgui_font_init(&font, font_bytes, (size_t)bytes) == 0);
    for (int n = 0; n < 2; ++n) for (int i = 0; i < 256; ++i)
        palettes[n].colors[i] = (rmgui_color_t){(uint8_t)(i * 73 + n * 11),
            (uint8_t)(i * 31 + n * 67), (uint8_t)(i * 113 + n * 19), (uint8_t)(i * 17 + 23)};
    for (int y = 0; y < 7; ++y) for (int x = 0; x < 8; ++x) {
        int i = y * 8 + x; unsigned a = (unsigned)(i * 37 + 11) % 256;
        picture_bytes[i * 4] = (uint8_t)((unsigned)(i * 19 % 256) * a / 255);
        picture_bytes[i * 4 + 1] = (uint8_t)((unsigned)(i * 67 % 256) * a / 255);
        picture_bytes[i * 4 + 2] = (uint8_t)((unsigned)(i * 43 % 256) * a / 255);
        picture_bytes[i * 4 + 3] = (uint8_t)a;
    }
    for (int y = 0; y < 7; ++y) memcpy(flipped_bytes + y * 32, picture_bytes + (6 - y) * 32, 32);
    for (int i = 0; i < 63; ++i) mask_bytes[i] = (uint8_t)(i * 37 + 11);
    for (int i = 0; i < 63; ++i) faint_mask_bytes[i] = (uint8_t)(mask_bytes[i] / 5);
    memcpy(faint_palettes, palettes, sizeof palettes);
    for (int n = 0; n < 2; ++n) for (int i = 0; i < 256; ++i) faint_palettes[n].colors[i].a /= 5;
}
static int backdrop(size_t i)
{
    return cases[i].op >= RMGUI_CMD_BACKDROP_RADIAL && cases[i].op <= RMGUI_CMD_MASK_FILL;
}
static tolerance_t limit(size_t i, int exact)
{
    return exact && backdrop(i) ? tolerances[TOL_EXACT] : tolerances[cases[i].tolerance];
}
static int difference(const unsigned char *a, const unsigned char *b, size_t i, tolerance_t bound, const char *label)
{
    rmgui_rect_t box = cell(i);
    unsigned maximum = 0; size_t sum = 0;
    for (int y = box.y; y < box.y + box.h; ++y) for (int x = box.x; x < box.x + box.w; ++x)
        for (int c = 0; c < 4; ++c) {
            size_t at = ((size_t)y * W + (size_t)x) * 4 + (size_t)c;
            unsigned d = (unsigned)abs((int)a[at] - b[at]);
            if (d > maximum) maximum = d;
            sum += d;
        }
    double mean = (double)sum / (CW * CH * 4);
    if (!strcmp(label, "FAST") && backdrop(i))
        printf("DIAGNOSTIC FAST class=%s measured_max=%u measured_mean=%.9f no-acceptance-bound\n",
            cases[i].name, maximum, mean);
    else
        printf("DIFF %s class=%s max=%u mean=%.9f bound=%u/%.9f\n", label, cases[i].name,
            maximum, mean, bound.maximum, bound.mean);
    return maximum <= bound.maximum && mean <= bound.mean;
}
static void registry(void)
{
    _Static_assert(RMGUI_CMD_TILE_SHADE+1 == 40, "The exact registry retains forty original commands");
    size_t families = 0;
    for (unsigned op = 0; op <= RMGUI_CMD_TILE_SHADE; ++op) {
        const replay_op_hooks_t *hooks = rmgui__replay_op_table[op];
        CHECK(hooks != NULL && hooks->encode != NULL);
        unsigned first = op;
        for (unsigned n = 0; n < op; ++n) if (rmgui__replay_op_table[n] == hooks) { first = n; break; }
        CHECK(replay->family_state[op] == replay->family_state[first]);
        CHECK(replay->family_initialized[op] == (first == op));
        if (hooks->state_bytes) CHECK(replay->family_state[op] != NULL);
        if (first == op) {
            ++families;
            if (hooks->state_bytes) for (unsigned n = 0; n < op; ++n)
                if (rmgui__replay_op_table[n] != hooks && rmgui__replay_op_table[n]->state_bytes)
                    CHECK(replay->family_state[n] != replay->family_state[op]);
        }
    }
    printf("PASS registry entries=40 unique-family-initializations=%zu shared-state-once=yes\n", families);
}
static void render(int exact, int changed, int mutation, int report)
{
    allocation_guard = 1;
    captured = &captures[2];
    memset(captured->pixels, 165, sizeof capture_bytes[2]);
    rmgui_target_t t = recording(&root, W, H);
    scene(&t, changed, mutation);
    CHECK(rmgui_target_finish(&root.stream) == RMGUI_TARGET_OK);
    const rmgui_fb_t *gpu_only[] = {captured};
    size_t draws = traced_draws, passes = traced_passes, resources = traced_resources;
    rmgui__destread_t *destination = rmgui__replay_destread_state(replay);
    rmgui_replay_stats_t before = rmgui_replay_stats(replay);
    rmgui_replay_result_t result = rmgui_replay_prepare(replay, &root.stream,
        &(rmgui_replay_prepare_desc_t){.width = W, .height = H, .transparent_initial = 1,
            .gpu_only_captures = gpu_only, .gpu_only_capture_count = 1, .exact_blend = exact});
    if (result != RMGUI_REPLAY_OK) fprintf(stderr, "prepare=%d refused=%s\n", (int)result,
        rmgui_replay_refused_operation(replay) ? rmgui_replay_refused_operation(replay) : "none");
    CHECK(result == RMGUI_REPLAY_OK);
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = attachment,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR, .store_action = SG_STOREACTION_STORE}});
    CHECK(rmgui_replay_consume(replay) == RMGUI_REPLAY_OK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, raw);
    CHECK(glGetError() == GL_NO_ERROR);
    sg_end_pass(); sg_commit();
    allocation_guard = 0;
    CHECK(resources == traced_resources);
    for (size_t i = 0; i < sizeof capture_bytes[2]; ++i) CHECK(captured->pixels[i] == 165);
    for (int y = 0; y < H; ++y) memcpy(actual + y * W * 4, raw + (H - 1 - y) * W * 4, W * 4);
    if (report) {
        rmgui_replay_stats_t after = rmgui_replay_stats(replay);
        printf("COUNTERS mixed %s draws=%zu state_changes=%zu instances=%zu upload_bytes=%zu offscreen_passes=%zu copies=%zu core_draws=%zu per_frame_allocations=0 resource_creations=0\n",
            exact ? "EXACT" : "FAST", traced_draws - draws, after.state_changes - before.state_changes,
            after.instances, after.upload_bytes, traced_passes - passes - 1,
            destination->copies, after.draws - before.draws);
    }
}
int main(void)
{
    fixtures();
    captured = &captures[0];
    rmgui_fb_t fb = {W, H, direct}; rmgui_target_t cpu = rmgui_target_cpu(&fb);
    scene(&cpu, -1, 0);
    CHECK(rmgui_font_dropped_glyphs(&font) == 0);
    captured = &captures[1];
    rmgui_target_t record = recording(&root, W, H); scene(&record, -1, 0);
    CHECK(rmgui_target_finish(&root.stream) == RMGUI_TARGET_OK);
    fb.pixels = expected;
    CHECK(rmgui_target_submit(&root.stream, &fb, scratch, sizeof scratch) == RMGUI_TARGET_OK);
    CHECK(memcmp(direct, expected, BYTES) == 0);
    printf("PASS mixed direct-painter=CPU-record-replay exact\n");
    context_open();
    sg_setup(&(sg_desc){.environment.defaults = {.color_format = SG_PIXELFORMAT_RGBA8,
        .depth_format = SG_PIXELFORMAT_NONE, .sample_count = 1}, .logger.func = logger,
        .image_pool_size = 256, .view_pool_size = 512, .buffer_pool_size = 128,
        .shader_pool_size = 64, .pipeline_pool_size = 128});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw = trace_draw, .draw_ex = trace_draw_ex,
        .begin_pass = trace_pass, .alloc_buffer = trace_buffer, .alloc_image = trace_image,
        .alloc_sampler = trace_sampler, .alloc_shader = trace_shader,
        .alloc_pipeline = trace_pipeline, .alloc_view = trace_view,
        .make_buffer = trace_make_buffer, .make_image = trace_make_image,
        .make_sampler = trace_make_sampler, .make_shader = trace_make_shader,
        .make_pipeline = trace_make_pipeline, .make_view = trace_make_view});
    output_image = sg_make_image(&(sg_image_desc){.width = W, .height = H,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .sample_count = 1, .usage.color_attachment = true});
    attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = output_image});
    CHECK(sg_query_image_state(output_image) == SG_RESOURCESTATE_VALID);
    CHECK(sg_query_view_state(attachment) == SG_RESOURCESTATE_VALID);
    CHECK(rmgui_replay_create(&replay, &(rmgui_replay_desc_t){.instances = 1024, .resources = 32,
        .upload_bytes = 1048576, .atlas_width = 128, .atlas_height = 128, .glyphs = 16,
        .resource_width = W, .resource_height = H}) == RMGUI_REPLAY_OK);
    registry();
    for (int exact = 0; exact < 2; ++exact) {
        render(exact, -1, 0, 1); memcpy(baseline, actual, BYTES);
        int good_frame = 1;
        for (size_t i = 0; i < CASES; ++i) {
            int good = difference(actual, expected, i, limit(i, exact), exact ? "EXACT" : "FAST");
            if (!exact && backdrop(i)) printf("DIAGNOSTIC FAST %s measured-only no-acceptance-bound\n", cases[i].name);
            else if (!good) good_frame = 0;
        }
        CHECK(good_frame);
        int good_controls = 1;
        for (size_t i = 0; i < CASES; ++i) for (int m = DROP; m <= OPACITY; ++m) {
            if (!(cases[i].controls & BIT(m))) continue;
            render(exact, (int)i, m, 0);
            int rejected = !difference(actual, baseline, i, limit(i, exact), "negative");
            if (!rejected) good_controls = 0;
            printf("%s negative %s class=%s control=%s\n", rejected ? "PASS" : "FAIL",
                exact ? "EXACT" : "FAST", cases[i].name,
                (const char *const[]){"none", "drop", "source", "order", "clip", "flip", "filter", "opacity"}[m]);
        }
        CHECK(good_controls);
    }
    rmgui_replay_release(replay);
    sg_destroy_view(attachment); sg_destroy_image(output_image);
    CHECK(glGetError() == GL_NO_ERROR && errors == 0);
    sg_shutdown(); context_close();
    rmgui_font_fini(&font); free(font_bytes);
    printf("PASS gpu-replay-mixed FAST+EXACT software-backend correctness (not hardware evidence)\n");
    return 0;
}
