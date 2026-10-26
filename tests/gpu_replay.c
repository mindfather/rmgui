#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_IMPL
#define SOKOL_TRACE_HOOKS
#include "gpu_replay_internal.h"
#include "gpu_replay_fx_destread.h"
#include "mask.h"
#include "image_fill_internal.h"
#include "target_composite.h"
#include "target_layer.h"
#include "target_effects.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <limits.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "gpu_replay_tolerances.h"

#define W 64
#define H 56
#define COMMANDS 512
#define RESOURCES 32
#define PAYLOAD 262144
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

typedef struct {
    rmgui_draw_stream_t stream;
    rmgui_draw_command_t commands[COMMANDS];
    rmgui_draw_resource_t resources[RESOURCES];
    union { max_align_t alignment; unsigned char bytes[PAYLOAD]; } payload;
} recording_t;
typedef struct { unsigned max[4]; size_t differing; double mean; } error_t;
typedef enum { CONTROL_NONE, CONTROL_DROP, CONTROL_SWAP, CONTROL_CLIP,
    CONTROL_COVERAGE, CONTROL_BLEND, CONTROL_STALE } control_t;
static recording_t cpu_record, gpu_record, cpu_child, gpu_child;
static rmgui_fb_t *fixture_destination;
static int fixture_glyph_variant;
static int wrong_blend_control;
static int source_output_mode;
static unsigned char expected[W * H * 4], actual[W * H * 4], scratch[80 * 72 * 4];
static unsigned char source_pixels[8 * 7 * 4], mask_pixels[W * H];
static unsigned char opaque_pixels[3 * 3 * 4];
static unsigned char glyph_pixels[2][12 * 13];
static unsigned char large_glyph_pixels[399 * 315], tall_glyph_pixels[210 * 347];
static rmgui_fb_t source = {8, 7, source_pixels};
static rmgui_fb_t opaque_source = {3, 3, opaque_pixels};
static rmgui_mask_t mask = {W, H, mask_pixels};
static const rmgui_color_t background = {31, 67, 109, 113};
static const rmgui_color_t color = {219, 37, 143, 157};
static const rmgui_color_t tint = {183, 229, 151, 173};
static unsigned passes, failures, log_errors;
static size_t traced_draws, traced_states, traced_passes, traced_upload_copies;
static int painter_mode;
static sg_image painter_initial;
static sg_view painter_initial_view;
static rmgui_replay_stats_t painter_before;
static size_t painter_draw_start, painter_state_start, painter_pass_start, painter_copy_start;
static sg_image output_image;
static sg_view output_attachment;
static rmgui_replay_t *replay;
static rmgui_replay_desc_t replay_capacity;
static const char *const class_names[] = {
    "replace", "rect", "pixel", "hline", "vline", "outline", "rounded", "line",
    "vgrad", "aa-disc", "aa-ring", "aa-line", "aa-polygon", "blit", "blit-scaled",
    "blit-stretch", "blit-filtered", "blit-masked", "blit-shaped", "nine", "tile",
    "glyph", "layer", "composite",
    "gradient-linear", "gradient-radial", "stroke-rounded", "glow-rounded",
    "frame-shadow", "layer-shadow", "backdrop-radial", "backdrop-noise",
    "backdrop-tile", "emboss", "particles", "mask-fill", "invert", "capture",
    "nine-shade", "tile-shade"
};
_Static_assert(sizeof class_names / sizeof *class_names == RMGUI_CMD_TILE_SHADE+1,
    "Every original command class needs a named fixture");
#ifdef __EMSCRIPTEN__
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
#else
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface pbuffer = EGL_NO_SURFACE;
#endif
#ifdef REPLAY_WRAP_ALLOC
static int consume_allocation_guard;
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void *__wrap_malloc(size_t n)
{
    CHECK(!consume_allocation_guard);
    return __real_malloc(n);
}
void *__wrap_calloc(size_t n, size_t m)
{
    CHECK(!consume_allocation_guard);
    return __real_calloc(n, m);
}
void *__wrap_realloc(void *p, size_t n)
{
    CHECK(!consume_allocation_guard);
    return __real_realloc(p, n);
}
#endif

static void result(const char *name, int good)
{
    printf("%s %s\n", good ? "PASS" : "FAIL", name);
    if (good) ++passes; else ++failures;
}

static void logger(const char *tag, uint32_t level, uint32_t item,
    const char *message, uint32_t line, const char *file, void *user)
{
    (void)user;
    if (level <= 1) ++log_errors;
    fprintf(stderr, "%s level=%u item=%u %s (%s:%u)\n", tag, (unsigned)level,
        (unsigned)item, message ? message : "", file ? file : "", (unsigned)line);
}

static void trace_draw(int base, int count, int instances, void *user)
{
    (void)base; (void)count; (void)instances; (void)user;
    ++traced_draws;
}

static void trace_draw_ex(int base, int count, int instances, int vertex,
    int instance, void *user)
{
    (void)vertex; (void)instance;
    trace_draw(base, count, instances, user);
}

static void trace_pipeline(sg_pipeline pipeline, void *user)
{
    (void)pipeline; (void)user;
    ++traced_states;
}

static void trace_pass(const sg_pass *pass, void *user)
{
    (void)pass; (void)user;
    ++traced_passes;
}

static void trace_upload_copy(const sg_copy_buffer_to_image_desc *desc, void *user)
{
    (void)desc; (void)user;
    ++traced_upload_copies;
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
    const EGLint context_attr[] = {EGL_CONTEXT_MAJOR_VERSION, 4,
        EGL_CONTEXT_MINOR_VERSION, 3, EGL_CONTEXT_OPENGL_PROFILE_MASK,
        EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
#endif
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform_display =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (get_platform_display)
        display = get_platform_display(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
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

static rmgui_target_t reset(recording_t *r, int width, int height)
{
    memset(r, 0, sizeof *r);
    r->stream = (rmgui_draw_stream_t){.commands = r->commands,
        .command_capacity = COMMANDS, .resources = r->resources,
        .resource_capacity = RESOURCES, .payload = r->payload.bytes,
        .payload_capacity = PAYLOAD};
    return rmgui_target_record(&r->stream, width, height);
}

static void captured_glyph(rmgui_target_t *t, uint64_t identity,
    const unsigned char *coverage, int width, int height, int x, int y)
{
    if (t->kind == RMGUI_TARGET_CPU) {
        rmgui_rect_t clip = {0, 0, W, H};
        if (fixture_glyph_variant)
            clip = x == 14 ? (rmgui_rect_t){18, 20, 4, 5} : (rmgui_rect_t){35, 21, 5, 6};
        for (int row = 0; row < height; ++row)
            for (int column = 0; column < width; ++column) {
                if (x + column < clip.x || x + column >= clip.x + clip.w ||
                    y + row < clip.y || y + row >= clip.y + clip.h) continue;
                unsigned alpha = ((unsigned)coverage[(size_t)row * (size_t)width + (size_t)column] * 211 + 127) / 255;
                rmgui_draw_pixel_to(t, x + column, y + row,
                    (rmgui_color_t){237, 193, 43, (uint8_t)alpha});
            }
        return;
    }
    uint32_t id = rmgui_target_glyph(t, identity, 42, height,
        coverage, width, height, width, -1, -2);
    CHECK(id != UINT32_MAX);
    rmgui_draw_command_t *c = rmgui_target_command(t, RMGUI_CMD_GLYPH);
    CHECK(c != NULL);
    c->resource = id;
    c->rect = (rmgui_rect_t){x, y, width, height};
    c->clip = (rmgui_rect_t){0, 0, W, H};
    rmgui_target_basic_args_t args = {.color = {237, 193, 43, 211}};
    memcpy(c->data, &args, sizeof args);
    ++t->destination.record->glyph_placements;
}

static void glyph(rmgui_target_t *t, int which, int x, int y)
{
    captured_glyph(t, (uint64_t)(101 + which), glyph_pixels[which], 12, 13, x, y);
}

static void layer(rmgui_target_t *t, recording_t *child, int variant)
{
    unsigned char pixels[80 * 72 * 4] = {0};
    rmgui_fb_t cpu_surface = {variant >= 2 ? (variant == 2 ? 80 : 4) : 18,
        variant >= 2 ? (variant == 2 ? 72 : 4) : 14, pixels};
    if (variant==4) {
        cpu_surface.width=cpu_surface.height=1;
        rmgui_target_t sub=t->kind==RMGUI_TARGET_CPU ?
            rmgui_target_cpu(&cpu_surface) : reset(child,1,1);
        rmgui_draw_fill_rect_to(&sub,(rmgui_rect_t){0,0,1,1},
            (rmgui_color_t){239,41,73,255});
        rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
        transform.pivot_x_q16=INT_MAX;
        transform.offset_x_q16=32769;
        CHECK(rmgui_layer_composite_to(t,&sub,(rmgui_rect_t){0,0,1,1},
            (rmgui_rect_t){0,0,W,H},&transform,NULL)==0);
        return;
    }
    if (variant >= 2) {
        int large = variant == 2;
        rmgui_target_t sub = t->kind == RMGUI_TARGET_CPU ?
            rmgui_target_cpu(&cpu_surface) : reset(child, large ? 80 : 4, large ? 72 : 4);
        rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
        rmgui_rect_t rect;
        if (large) {
            rmgui_draw_fill_rect_to(&sub, (rmgui_rect_t){0, 0, 80, 72},
                (rmgui_color_t){43, 17, 69, 255});
            rmgui_draw_fill_rect_to(&sub, (rmgui_rect_t){64, 4, 16, 68},
                (rmgui_color_t){17, 239, 53, 255});
            rmgui_draw_fill_rect_to(&sub, (rmgui_rect_t){4, 56, 60, 16},
                (rmgui_color_t){31, 61, 229, 255});
            rmgui_draw_fill_rect_to(&sub, (rmgui_rect_t){68, 60, 10, 10},
                (rmgui_color_t){239, 211, 13, 255});
            rect = (rmgui_rect_t){-12, -10, 80, 72};
            transform.scale_x_q16 = transform.scale_y_q16 = 32768;
            transform.offset_x_q16 = -2 * 65536;
            transform.offset_y_q16 = -3 * 65536;
        } else {
            rmgui_draw_fill_rect_to(&sub, (rmgui_rect_t){0, 0, 4, 4},
                (rmgui_color_t){251, 13, 239, 255});
            rmgui_draw_fill_rect_to(&sub, (rmgui_rect_t){0, 0, 2, 2},
                (rmgui_color_t){9, 27, 43, 255});
            rect = (rmgui_rect_t){17, 19, 2, 2};
            transform.offset_x_q16 = 16384;
            transform.offset_y_q16 = 32768;
            transform.filter = RMGUI_LAYER_FILTER_BILINEAR;
        }
        CHECK(rmgui_layer_composite_to(t, &sub, rect,
            (rmgui_rect_t){0, 0, W, H}, &transform, NULL) == 0);
        rmgui_draw_fill_rect_to(t, (rmgui_rect_t){52, 46, 8, 6}, color);
        return;
    }
    rmgui_target_t sub = t->kind == RMGUI_TARGET_CPU ?
        rmgui_target_cpu(&cpu_surface) : reset(child, 18, 14);
    rmgui_draw_fill_rect_to(&sub, (rmgui_rect_t){0, 0, 18, 14}, (rmgui_color_t){199, 37, 11, 191});
    rmgui_draw_fill_rect_to(&sub, (rmgui_rect_t){1, 1, 5, 3}, (rmgui_color_t){17, 239, 53, 255});
    rmgui_draw_fill_rect_to(&sub, (rmgui_rect_t){11, 8, 6, 5}, (rmgui_color_t){31, 61, 229, 173});
    rmgui_target_layer_args_t args = {.transform = RMGUI_LAYER_IDENTITY};
    args.transform.offset_x_q16 = 16384;
    args.transform.offset_y_q16 = -32768;
    args.transform.scale_x_q16 = 81920;
    args.transform.scale_y_q16 = 98304;
    args.transform.rotation_turns_q16 = variant ? 1024 : 0;
    args.transform.pivot_x_q16 = 65536;
    args.transform.opacity = 183;
    args.transform.filter = variant ? RMGUI_LAYER_FILTER_BILINEAR : RMGUI_LAYER_FILTER_NEAREST;
    if (t->kind == RMGUI_TARGET_CPU) {
        rmgui_layer_t direct = {0};
        CHECK(rmgui_layer_composite(&direct, t->destination.cpu, &cpu_surface,
            (rmgui_rect_t){17, 16, 18, 14}, (rmgui_rect_t){13, 9, 32, 32},
            &args.transform, NULL) == 0);
        return;
    }
    CHECK(rmgui_target_finish(&child->stream) == RMGUI_TARGET_OK);
    rmgui_draw_stream_t *s = t->destination.record;
    CHECK(s->resource_count < s->resource_capacity);
    uint32_t id = (uint32_t)s->resource_count++;
    s->resources[id] = (rmgui_draw_resource_t){.kind = RMGUI_RESOURCE_SUBSTREAM,
        .borrowed = &child->stream, .width = 18, .height = 14};
    size_t at = rmgui_target_payload(t, &args, sizeof args, _Alignof(rmgui_target_layer_args_t));
    CHECK(at != SIZE_MAX);
    rmgui_draw_command_t *c = rmgui_target_command(t, RMGUI_CMD_LAYER);
    CHECK(c != NULL);
    c->resource = id;
    c->rect = (rmgui_rect_t){17, 16, 18, 14};
    c->clip = (rmgui_rect_t){13, 9, 32, 32};
    rmgui_target_array_args_t array = {.offset = (uint32_t)at};
    memcpy(c->data, &array, sizeof array);
}

static void fixture(recording_t *r, recording_t *child, rmgui_target_op_t op, int variant)
{
    rmgui_target_t t = reset(r, W, H);
    if (fixture_destination != NULL) t = rmgui_target_cpu(fixture_destination);
    fixture_glyph_variant = variant;
    rmgui_rect_t rect = {-3, 9, 36, 28}, clip = {7, 8, 43, 37}, src = {0, 0, 8, 7};
    rmgui_draw_point_t a = {19 * 65536 + 128, 21 * 65536 + 2304};
    rmgui_draw_point_t b = {43 * 65536 - 512, 35 * 65536 + 127};
    rmgui_draw_point_t points[] = {{5 * 65536 + 1000, 12 * 65536},
        {41 * 65536, 10 * 65536 + 32768}, {48 * 65536, 34 * 65536},
        {21 * 65536 + 256, 42 * 65536}, {14 * 65536, 27 * 65536}};
    rmgui_draw_vgrad_stop_t stops[] = {{-3, {13, 2, 77, 12}},
        {9, {233, 99, 1, 3}}, {31, {0, 42, 149, 0}}};
    rmgui_nine_patch_t nine = {{2, 1, 2, 2}, 1, 1, 0};
    rmgui_draw_mode_t mode = variant == 1 ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
    if (op == RMGUI_CMD_AA_POLYGON && variant >= 2) {
        static const int counts[] = {3,16,17,64,500,17,64,500,4,4,4};
        int index=variant-2;
        CHECK((unsigned)index < sizeof counts/sizeof *counts);
        int count=counts[index];
        rmgui_draw_point_t vertices[500];
        for (int i=0;i<count;++i) {
            double angle=6.2831853071795864769*(double)i/count;
            double radius=index>=5 && index<=7 && (i&1) ? 11.0 : 22.0;
            vertices[i]=(rmgui_draw_point_t){(int32_t)((32+radius*cos(angle))*65536),
                (int32_t)((28+radius*sin(angle))*65536)};
        }
        if (index==8) {
            vertices[0]=(rmgui_draw_point_t){8*65536,8*65536};
            vertices[1]=(rmgui_draw_point_t){52*65536,44*65536};
            vertices[2]=(rmgui_draw_point_t){8*65536,44*65536};
            vertices[3]=(rmgui_draw_point_t){52*65536,8*65536};
        } else if (index==9) {
            vertices[0]=(rmgui_draw_point_t){4*65536,18*65536+32000};
            vertices[1]=(rmgui_draw_point_t){59*65536,18*65536+32768};
            vertices[2]=(rmgui_draw_point_t){59*65536,18*65536+36864};
            vertices[3]=(rmgui_draw_point_t){4*65536,18*65536+36096};
        } else if (index==10) {
            vertices[0]=(rmgui_draw_point_t){INT32_MIN,INT32_MIN};
            vertices[1]=(rmgui_draw_point_t){INT32_MAX,INT32_MIN};
            vertices[2]=(rmgui_draw_point_t){INT32_MAX,INT32_MAX};
            vertices[3]=(rmgui_draw_point_t){INT32_MIN,INT32_MAX};
        }
        rmgui_draw_aa_polygon_to(&t,(rmgui_rect_t){0,0,W,H},vertices,count,color,mode);
        return;
    }
    if (variant >= 2 && op >= RMGUI_CMD_AA_DISC && op <= RMGUI_CMD_AA_LINE) {
        static const int32_t radii[] = {256,16384,32768,65536,131072,524032,524288,8192};
        a = (rmgui_draw_point_t){10 * 65536 + 32768, 10 * 65536 + 32768};
        clip = (rmgui_rect_t){0, 0, W, H};
        int index=variant>=10 ? variant-10 : variant-2;
        CHECK((unsigned)index < sizeof radii / sizeof *radii);
        int32_t radius = radii[index];
        if (op == RMGUI_CMD_AA_DISC)
            rmgui_draw_aa_disc_to(&t, clip, a, radius, color, mode);
        else if (op == RMGUI_CMD_AA_RING)
            rmgui_draw_aa_ring_to(&t, clip, a, radius,
                radius - radius / 4, color, mode);
        else {
            b = (rmgui_draw_point_t){16 * 65536 + 32768, 13 * 65536 + 32768};
            rmgui_draw_aa_line_to(&t, clip, a, b, 2 * radius,
                variant>=10 ? RMGUI_DRAW_CAP_BUTT : RMGUI_DRAW_CAP_ROUND, color, mode);
        }
        CHECK(r->stream.status == RMGUI_TARGET_OK);
        return;
    }
    switch (op) {
    case RMGUI_CMD_REPLACE: rmgui_fb_fill_rect_to(&t, rect, color); break;
    case RMGUI_CMD_RECT: rmgui_draw_fill_rect_to(&t, rect, color); break;
    case RMGUI_CMD_PIXEL:
        rmgui_draw_pixel_to(&t, 13, 17, color);
        rmgui_draw_pixel_to(&t, -1, 0, color); break;
    case RMGUI_CMD_HLINE: rmgui_draw_hline_to(&t, -7, 17, 49, color); break;
    case RMGUI_CMD_VLINE: rmgui_draw_vline_to(&t, 17, -7, 49, color); break;
    case RMGUI_CMD_OUTLINE: rmgui_draw_rect_to(&t, rect, color); break;
    case RMGUI_CMD_ROUNDED: rmgui_draw_fill_rounded_to(&t, rect, 9, color); break;
    case RMGUI_CMD_LINE:
        rmgui_draw_line_to(&t, -11, 47, 57, -3, color);
        rmgui_draw_line_to(&t, 9, 3, 19, 49, color); break;
    case RMGUI_CMD_VGRAD:
        if (variant==1) {
            stops[0].row=INT_MIN; stops[1].row=INT_MAX;
            rmgui_draw_vgrad_to(&t,rect,stops,2);
        } else if (variant==2) {
            stops[0].row=0; stops[1].row=0; stops[2].row=27;
            rmgui_draw_vgrad_to(&t,rect,stops,3);
        } else if (variant==3) {
            stops[0].row=INT_MAX;
            rmgui_draw_vgrad_to(&t,rect,stops,1);
        } else if (variant==4) {
            stops[0].row=INT_MIN; stops[1].row=0; stops[2].row=INT_MAX;
            rect.y=INT_MIN+32; rect.h=INT_MAX;
            rmgui_draw_vgrad_to(&t,rect,stops,3);
        } else if (variant==5) {
            stops[0].row=9; stops[1].row=3;
            rmgui_draw_vgrad_to(&t,rect,stops,3);
        } else rmgui_draw_vgrad_to(&t,rect,stops,3);
        break;
    case RMGUI_CMD_AA_DISC: rmgui_draw_aa_disc_to(&t, clip, a, 14 * 65536 + 127, color, mode); break;
    case RMGUI_CMD_AA_RING: rmgui_draw_aa_ring_to(&t, clip, a, 16 * 65536, 10 * 65536 + 128, color, mode); break;
    case RMGUI_CMD_AA_LINE:
        rmgui_draw_aa_line_to(&t, clip, a, b, 5 * 65536 + 32768,
            variant ? RMGUI_DRAW_CAP_ROUND : RMGUI_DRAW_CAP_BUTT, color, mode); break;
    case RMGUI_CMD_AA_POLYGON: rmgui_draw_aa_polygon_to(&t, clip, points, 5, color, mode); break;
    case RMGUI_CMD_BLIT: rmgui_fb_blit_to(&t, &source, -2, 11); break;
    case RMGUI_CMD_BLIT_SCALED: rmgui_fb_blit_scaled_to(&t, &source, -3, 11, 3); break;
    case RMGUI_CMD_BLIT_STRETCH: rmgui_fb_blit_stretch_to(&t, &source, rect); break;
    case RMGUI_CMD_BLIT_FILTERED:
        if (variant == 1) rect = (rmgui_rect_t){10, 12, 3, 2};
        else if (variant == 2) rect = (rmgui_rect_t){10, 12, 3, 12};
        else if (variant == 3) rect = (rmgui_rect_t){10, 12, 4, 4};
        else if (variant >= 4) {
            rect = (rmgui_rect_t){10, 12, 8, 7};
            clip = (rmgui_rect_t){0, 0, W, H};
            if (variant == 5)
                rmgui_fb_blit_filtered_to(&t, &source, src,
                    (rmgui_rect_t){9, 11, 8, 7}, clip);
        }
        rmgui_fb_blit_filtered_to(&t, &source, src, rect, clip);
        if (variant == 5)
            rmgui_draw_fill_rect_to(&t, (rmgui_rect_t){9, 11, 10, 9}, color);
        break;
    case RMGUI_CMD_BLIT_MASKED:
        if (variant == 1 || variant == 2)
            rect = (rmgui_rect_t){10, 12, 3, variant == 1 ? 2 : 12};
        if (variant == 3) {
            rect = (rmgui_rect_t){10, 12, 3, 3};
            rmgui_fb_blit_masked_to(&t, &opaque_source, (rmgui_rect_t){0, 0, 3, 3},
                rect, clip, rect, 2, (rmgui_color_t){255, 255, 255, 255});
        } else
            rmgui_fb_blit_masked_to(&t, &source, src, rect, clip,
                (rmgui_rect_t){2, 7, 31, 32}, 8, tint);
        break;
    case RMGUI_CMD_BLIT_SHAPED:
        if (variant == 1 || variant == 2)
            rect = (rmgui_rect_t){10, 12, 3, variant == 1 ? 2 : 12};
        rmgui_fb_blit_shaped_to(&t, &source, src, rect, clip, &mask, tint); break;
    case RMGUI_CMD_NINE:
        CHECK(rmgui_draw_nine_patch_to(&t, clip, rect, &source, src, &nine, 125, tint) == 0); break;
    case RMGUI_CMD_TILE:
        CHECK(rmgui_draw_tile_to(&t, clip, rect, &source, src, -5, 13, 150, tint) == 0); break;
    case RMGUI_CMD_NINE_SHADE:
        if (variant)
            CHECK(rmgui__draw_nine_patch_bevel_to(&t, clip, rect, &source, src,
                &nine, 125, color, tint, background) == 0);
        else
            CHECK(rmgui__draw_nine_patch_ramp_to(&t, clip, rect, &source, src,
                &nine, 125, color, tint) == 0);
        break;
    case RMGUI_CMD_TILE_SHADE:
        if (variant)
            CHECK(rmgui__draw_tile_bevel_to(&t, clip, rect, &source, src,
                -5, 13, 150, color, tint, background) == 0);
        else
            CHECK(rmgui__draw_tile_ramp_to(&t, clip, rect, &source, src,
                -5, 13, 150, color, tint) == 0);
        break;
    case RMGUI_CMD_GLYPH:
        glyph(&t, 0, 14, 16); glyph(&t, 1, 32, 18);
        if (variant && t.kind == RMGUI_TARGET_RECORD) {
            r->commands[0].clip=(rmgui_rect_t){18,20,4,5};
            r->commands[1].clip=(rmgui_rect_t){35,21,5,6};
        }
        break;
    case RMGUI_CMD_LAYER: layer(&t, child, variant); break;
    case RMGUI_CMD_COMPOSITE:
        if (variant >= 2) {
            rect = (rmgui_rect_t){10, 12, 3, 3};
            rmgui_fb_composite_to(&t, &opaque_source, (rmgui_rect_t){0, 0, 3, 3},
                rect, clip, rect, 2, NULL, rect, variant == 2,
                (rmgui_color_t){255, 255, 255, 255});
        } else
            rmgui_fb_composite_to(&t,&source,src,rect,clip,
                (rmgui_rect_t){2,7,31,32},8,&mask,
                (rmgui_rect_t){6,4,38,40},variant,tint);
        break;
    default: CHECK(0); break;
    }
    CHECK(r->stream.status == RMGUI_TARGET_OK);
}

static void control_fixture(recording_t *r, recording_t *child,
    rmgui_target_op_t op, control_t control)
{
    fixture(r, child, op, 0);
    r->stream.command_count = 1;
    if (control == CONTROL_CLIP) {
        rmgui_draw_command_t *c = &r->commands[0];
        int x = c->clip.x;
        if (op == RMGUI_CMD_PIXEL) x = 13;
        if (op == RMGUI_CMD_VLINE) x = 17;
        if (op == RMGUI_CMD_GLYPH) x = 14;
        if (op == RMGUI_CMD_AA_LINE) x = 22;
        if (op == RMGUI_CMD_LAYER) x = 24;
        c->clip = (rmgui_rect_t){x, 0, 1, H};
    }
    if (control == CONTROL_SWAP) {
        rmgui_target_t t = {.kind = RMGUI_TARGET_RECORD,
            .width = W, .height = H, .destination.record = &r->stream};
        rmgui_draw_fill_rect_to(&t, (rmgui_rect_t){0, 0, W, H},
            (rmgui_color_t){17, 231, 59, 255});
    }
    if (op != RMGUI_CMD_GLYPH &&
        (control == CONTROL_COVERAGE || control == CONTROL_STALE)) {
        /* Every class also discriminates shared glyph-atlas faults. Binary
         * coverage and opaque color keep exact classes' baselines exact. */
        unsigned char coverage[sizeof glyph_pixels[0]];
        for (size_t i = 0; i < sizeof coverage; ++i)
            coverage[i] = glyph_pixels[0][i] >= 128 ? 255 : 0;
        rmgui_target_t t = {.kind = RMGUI_TARGET_RECORD,
            .width = W, .height = H, .destination.record = &r->stream};
        captured_glyph(&t, 103, coverage, 12, 13, 48, 40);
        rmgui_target_basic_args_t args = {.color = {237, 193, 43, 255}};
        memcpy(r->commands[r->stream.command_count - 1].data, &args, sizeof args);
    }
}

static void mutate(recording_t *r, control_t control)
{
    CHECK(r->stream.phase == 0 && r->stream.command_count > 0);
    switch (control) {
    case CONTROL_NONE: break;
    case CONTROL_DROP: --r->stream.command_count; break;
    case CONTROL_SWAP: {
        CHECK(r->stream.command_count == 2);
        rmgui_draw_command_t tmp = r->commands[0];
        r->commands[0] = r->commands[1]; r->commands[1] = tmp; break;
    }
    case CONTROL_CLIP: ++r->commands[0].clip.x; break;
    case CONTROL_COVERAGE: {
        size_t at = r->commands[0].op == RMGUI_CMD_GLYPH ? 0 : r->stream.command_count - 1;
        rmgui_draw_resource_t *g = &r->resources[r->commands[at].resource];
        for (size_t i = 0; i < g->bytes; ++i) r->payload.bytes[g->offset + i] ^= 255;
        break;
    }
    case CONTROL_BLEND: break;
    case CONTROL_STALE: {
        size_t at = r->commands[0].op == RMGUI_CMD_GLYPH ? 0 : r->stream.command_count - 1;
        rmgui_draw_resource_t *g = &r->resources[r->commands[at].resource];
        CHECK(g->bytes == sizeof glyph_pixels[1]);
        g->identity = 102;
        memcpy(r->payload.bytes + g->offset, glyph_pixels[1], g->bytes);
        break;
    }
    }
}

static void begin_output(void)
{
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = output_attachment,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE,
            .clear_value = {source_output_mode ? 0 : background.r / 255.0f,
                source_output_mode ? 0 : background.g / 255.0f,
                source_output_mode ? 0 : background.b / 255.0f,
                source_output_mode ? 0 : background.a / 255.0f}}});
}

static rmgui_replay_result_t consume_output(rmgui_replay_t *r)
{
    begin_output();
#ifdef REPLAY_WRAP_ALLOC
    consume_allocation_guard = 1;
#endif
    rmgui_replay_result_t code = rmgui_replay_consume(r);
#ifdef REPLAY_WRAP_ALLOC
    consume_allocation_guard = 0;
#endif
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, actual);
    sg_end_pass();
    sg_commit();
    return code;
}

static error_t measure(void)
{
    error_t e = {{0, 0, 0, 0}, 0, 0};
    unsigned long sum = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const unsigned char *a = actual + ((size_t)(H - 1 - y) * W + (size_t)x) * 4;
            const unsigned char *b = expected + ((size_t)y * W + (size_t)x) * 4;
            int different = 0;
            for (int c = 0; c < 4; ++c) {
                unsigned d = (unsigned)abs((int)a[c] - (int)b[c]);
                if (d > e.max[c]) e.max[c] = d;
                if (d != 0) different = 1;
                sum += d;
            }
            e.differing += (size_t)different;
        }
    }
    e.mean = (double)sum / (W * H * 4);
    return e;
}

static int compare_pixels(const char *name, unsigned class_id)
{
    error_t e = measure();
    CHECK(class_id < sizeof tolerances / sizeof *tolerances);
    tolerance_t limit = tolerances[class_id];
    int good = e.max[0] <= limit.maximum && e.max[1] <= limit.maximum &&
        e.max[2] <= limit.maximum && e.max[3] <= limit.maximum && e.mean <= limit.mean;
    printf("DIFF %s mode=%s max_rgba=%u,%u,%u,%u mean_absolute=%.8f differing_pixels=%zu/%d "
        "limit_max=%u limit_mean=%.3f comparison=%s\n", name, painter_mode == 2 ? "EXACT" : "FAST",
        e.max[0], e.max[1], e.max[2], e.max[3], e.mean, e.differing, W * H,
        limit.maximum,limit.mean,good ? "PASS" : "FAIL");
    const char *suffix = strrchr(name, '/');
    if (painter_mode && suffix != NULL && strcmp(suffix, "/direct") == 0) {
        rmgui_replay_stats_t stats = rmgui_replay_stats(replay);
        rmgui__destread_t *root = rmgui__replay_destread_state(replay);
        int snapshot = replay->destination_hooks != NULL;
        printf("AGGREGATE kind=painter scene=%.*s mode=%s exact_root=%s exact_status=%s "
            "draws=%zu state_changes=%zu instances=%zu upload_bytes=%zu "
            "offscreen_passes=%zu root_passes=%zu root_copies=%zu upload_copies=%zu "
            "traced_draws=%zu traced_pipeline_applies=%zu\n",
            (int)(suffix - name), name, painter_mode == 2 ? "EXACT" : "FAST",
            snapshot ? "yes" : "no",
            painter_mode == 2 ? (snapshot ? "active" : "not-applicable") : "not-requested",
            stats.draws - painter_before.draws,
            stats.state_changes - painter_before.state_changes, stats.instances, stats.upload_bytes,
            traced_passes - painter_pass_start - 1, snapshot ? root->passes : 0,
            snapshot ? root->copies : 0, traced_upload_copies - painter_copy_start,
            traced_draws - painter_draw_start, traced_states - painter_state_start);
    }
    return good;
}

static int tight_compare(const char *name)
{
    CHECK(cpu_record.stream.command_count != 0);
    unsigned op=cpu_record.commands[0].op;
    CHECK(op < RMGUI_CMD_COUNT);
    return compare_pixels(name, op);
}

static int compare_records(const char *name)
{
    for (size_t i = 0; i < W * H; ++i) memcpy(expected + i * 4, &background, 4);
    CHECK(rmgui_target_finish(&cpu_record.stream) == RMGUI_TARGET_OK);
    CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
    rmgui_fb_t oracle = {W, H, expected};
    CHECK(rmgui_target_submit(&cpu_record.stream, &oracle, scratch, sizeof scratch) == RMGUI_TARGET_OK);
    rmgui_replay_result_t code = rmgui_replay_prepare(replay, &gpu_record.stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H});
    if (code != RMGUI_REPLAY_OK) {
        printf("FAIL %s prepare=%d (comparison not exercised)\n", name, (int)code);
        ++failures;
        return -1;
    }
    if (strncmp(name,"class/",6)==0) {
        size_t bbox=0,covered=0;
        for (size_t i=replay->root_first;i<replay->draw_count;++i) {
            const replay_draw_t *d=&replay->draws[i];
            bbox+=(size_t)d->vertex.rect[2]*(size_t)d->vertex.rect[3];
        }
        for (size_t i=0;i<W*H;++i)
            covered+=memcmp(expected+i*4,&background,4)!=0;
        printf("RASTER %s bbox_pixels=%zu covered_pixels=%zu instances=%zu\n",
            name,bbox,covered,replay->draw_count-replay->root_first);
    }
    if (wrong_blend_control)
        for (size_t i = replay->root_first; i < replay->draw_count; ++i)
            replay->draws[i].blend = cpu_record.commands[0].op == RMGUI_CMD_VGRAD ?
                REPLAY_ADD : replay->draws[i].blend == REPLAY_REPLACE ? REPLAY_OVER : REPLAY_REPLACE;
    code = consume_output(replay);
    CHECK(code == RMGUI_REPLAY_OK);
    rmgui_replay_stats_t stats = rmgui_replay_stats(replay);
    printf("STATS %s instances=%zu/%zu upload_bytes=%zu/%zu resources=%zu/%zu "
        "glyph_upload_bytes=%zu atlas=%dx%d glyph_slots=%zu draws_total=%zu submissions_total=%zu state_changes_total=%zu\n",
        name, stats.instances, replay_capacity.instances, stats.upload_bytes,
        replay_capacity.upload_bytes, stats.resources, replay_capacity.resources,
        stats.glyph_upload_bytes, replay_capacity.atlas_width, replay_capacity.atlas_height,
        replay_capacity.glyphs, stats.draws, stats.submissions, stats.state_changes);
    return tight_compare(name);
}

static void command_classes(void)
{
    for (int op = RMGUI_CMD_REPLACE; op <= RMGUI_CMD_TILE_SHADE; ++op) {
        if (op > RMGUI_CMD_COMPOSITE && op < RMGUI_CMD_NINE_SHADE) continue;
        int variants = (op >= RMGUI_CMD_AA_DISC && op <= RMGUI_CMD_AA_POLYGON) || op == RMGUI_CMD_LAYER ? 2 : 1;
        if (op == RMGUI_CMD_AA_POLYGON) variants=13;
        if (op == RMGUI_CMD_AA_LINE) variants=18;
        if (op == RMGUI_CMD_BLIT_FILTERED) variants = 4;
        if (op == RMGUI_CMD_NINE_SHADE || op == RMGUI_CMD_TILE_SHADE) variants = 2;
        if (op == RMGUI_CMD_COMPOSITE || op == RMGUI_CMD_GLYPH) variants = 2;
        if (op == RMGUI_CMD_VGRAD) variants = 6;
        for (int variant = 0; variant < variants; ++variant) {
            char name[96];
            (void)snprintf(name, sizeof name, "class/%s/%d", class_names[op], variant);
            fixture(&cpu_record, &cpu_child, (rmgui_target_op_t)op, variant);
            fixture(&gpu_record, &gpu_child, (rmgui_target_op_t)op, variant);
            int match = compare_records(name);
            result(name, match == 1);
            for (size_t i = 0; i < W * H; ++i)
                memcpy(expected + i * 4, &background, 4);
            rmgui_fb_t direct = {W, H, expected};
            fixture_destination = &direct;
            fixture(&cpu_record, &cpu_child, (rmgui_target_op_t)op, variant);
            fixture_destination = NULL;
            (void)snprintf(name, sizeof name, "class-direct/%s/%d", class_names[op], variant);
            result(name, compare_pixels(name, (unsigned)op));
        }
    }
}

static void source_output_tests(void)
{
    for (int op=RMGUI_CMD_AA_DISC;op<=RMGUI_CMD_AA_POLYGON;++op) {
        int variants=op==RMGUI_CMD_AA_POLYGON ? 13 : op==RMGUI_CMD_AA_LINE ? 18 : 10;
        for (int variant=0;variant<variants;++variant) {
            if (variant==1) continue;
            fixture(&gpu_record,&gpu_child,(rmgui_target_op_t)op,variant);
            CHECK(rmgui_target_finish(&gpu_record.stream)==RMGUI_TARGET_OK);
            memset(expected,0,sizeof expected);
            rmgui_fb_t oracle={W,H,expected};
            fixture_destination=&oracle;
            fixture(&cpu_record,&cpu_child,(rmgui_target_op_t)op,variant);
            fixture_destination=NULL;
            CHECK(rmgui_replay_prepare(replay,&gpu_record.stream,
                &(rmgui_replay_prepare_desc_t){.width=W,.height=H})==RMGUI_REPLAY_OK);
            size_t pixels=0;
            for (size_t i=0;i<replay->draw_count;++i) {
                replay_draw_t *d=&replay->draws[i];
                d->blend=REPLAY_REPLACE;
                pixels+=(size_t)d->vertex.rect[2]*(size_t)d->vertex.rect[3];
            }
            source_output_mode=1;
            CHECK(consume_output(replay)==RMGUI_REPLAY_OK);
            source_output_mode=0;
            unsigned maximum=0;
            size_t sum=0,covered=0;
            for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
                const unsigned char *a=actual+((size_t)(H-1-y)*W+(size_t)x)*4;
                const unsigned char *b=expected+((size_t)y*W+(size_t)x)*4;
                unsigned delta=(unsigned)abs((int)a[3]-b[3]);
                if (delta>maximum) maximum=delta;
                sum+=delta;
                if (b[3]) {
                    const unsigned char *ink=(const unsigned char *)&color;
                    ++covered;
                    for (int c=0;c<3;++c) {
                        delta=(unsigned)abs((int)a[c]-ink[c]);
                        if (delta>maximum) maximum=delta;
                        sum+=delta;
                    }
                }
            }
            char name[96];
            (void)snprintf(name,sizeof name,"source/%s/%d",class_names[op],variant);
            printf("SOURCE %s max=%u mean=%.8f covered_pixels=%zu bbox_pixels=%zu "
                "instances=%zu polygon_vertices=%zu blend=REPLACE rgb_scope=nonzero-alpha\n",
                name,maximum,(double)sum/(W*H+3*covered),covered,pixels,
                replay->draw_count,replay->polygon_count);
            result(name,maximum==0 && sum==0);
        }
    }
}

static void image_source_output_tests(void)
{
    static const rmgui_target_op_t operations[]={RMGUI_CMD_BLIT_MASKED,RMGUI_CMD_COMPOSITE};
    unsigned char sampled[W*H*4];
    for (size_t test=0;test<sizeof operations/sizeof *operations;++test) {
        rmgui_target_op_t op=operations[test];
        for (int variant=0;variant<4;++variant) {
            fixture(&gpu_record,&gpu_child,op,variant);
            CHECK(rmgui_target_finish(&gpu_record.stream)==RMGUI_TARGET_OK);
            rmgui_draw_command_t command=gpu_record.commands[0];
            rmgui_target_blit_args_t args;
            memcpy(&args,command.data,sizeof args);
            memset(expected,0,sizeof expected);
            rmgui_fb_t oracle={W,H,expected};
            fixture_destination=&oracle;
            fixture(&cpu_record,&cpu_child,op,variant);
            fixture_destination=NULL;
            memset(sampled,0,sizeof sampled);
            rmgui_fb_t image={W,H,sampled};
            const rmgui_fb_t *input=(op==RMGUI_CMD_BLIT_MASKED ? variant==3 : variant>=2) ?
                &opaque_source : &source;
            int nearest=op==RMGUI_CMD_COMPOSITE && (variant==1 || variant==2);
            if (!nearest) {
                rmgui_fb_blit_filtered(&image,input,args.src,command.rect,command.clip);
            } else {
                for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
                    int dx=x-command.rect.x,dy=y-command.rect.y;
                    if (dx<0 || dy<0 || dx>=command.rect.w || dy>=command.rect.h) continue;
                    int sx=args.src.x+dx*args.src.w/command.rect.w;
                    int sy=args.src.y+dy*args.src.h/command.rect.h;
                    memcpy(sampled+((size_t)y*W+(size_t)x)*4,
                        input->pixels+((size_t)sy*(size_t)input->width+(size_t)sx)*4,4);
                }
            }
            CHECK(rmgui_replay_prepare(replay,&gpu_record.stream,
                &(rmgui_replay_prepare_desc_t){.width=W,.height=H})==RMGUI_REPLAY_OK);
            for (size_t i=0;i<replay->draw_count;++i) replay->draws[i].blend=REPLAY_REPLACE;
            source_output_mode=1;
            CHECK(consume_output(replay)==RMGUI_REPLAY_OK);
            source_output_mode=0;
            unsigned maximum=0;
            size_t sum=0,covered=0;
            for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
                size_t offset=((size_t)y*W+(size_t)x)*4;
                const unsigned char *a=actual+((size_t)(H-1-y)*W+(size_t)x)*4;
                unsigned delta=(unsigned)abs((int)a[3]-expected[offset+3]);
                if (delta>maximum) maximum=delta;
                sum+=delta;
                if (expected[offset+3]) {
                    ++covered;
                    const unsigned char *ink=(const unsigned char *)&args.tint;
                    for (int c=0;c<3;++c) {
                        unsigned channel=((unsigned)sampled[offset+(size_t)c]*ink[c]+127)/255;
                        delta=(unsigned)abs((int)a[c]-(int)channel);
                        if (delta>maximum) maximum=delta;
                        sum+=delta;
                    }
                }
            }
            char name[96];
            (void)snprintf(name,sizeof name,"source/%s/%d",class_names[op],variant);
            printf("SOURCE %s max=%u mean=%.8f covered_pixels=%zu blend=REPLACE "
                "rgb_scope=nonzero-alpha oracle=CPU-filter-and-integer-tint\n",
                name,maximum,(double)sum/(W*H+3*covered),covered);
            result(name,maximum==0 && sum==0);
        }
    }
}

static void repeat_fixture(rmgui_target_t *target, const rmgui_fb_t *sheet,
    rmgui_rect_t src, rmgui_rect_t dst, rmgui_rect_t clip,
    const rmgui_nine_patch_t *patch, int scale, int kind, int origin_x, int origin_y)
{
    rmgui_color_t low={13,229,71,255}, middle={197,23,163,255}, high={41,181,239,255};
    switch (kind) {
    case 0:
        CHECK(rmgui_draw_tile_to(target,clip,dst,sheet,src,origin_x,origin_y,scale,high)==0);
        break;
    case 1:
        CHECK(rmgui__draw_tile_ramp_to(target,clip,dst,sheet,src,
            origin_x,origin_y,scale,low,high)==0);
        break;
    case 2:
        CHECK(rmgui__draw_tile_bevel_to(target,clip,dst,sheet,src,
            origin_x,origin_y,scale,low,middle,high)==0);
        break;
    case 3:
        CHECK(rmgui_draw_nine_patch_to(target,clip,dst,sheet,src,patch,scale,high)==0);
        break;
    case 4:
        CHECK(rmgui__draw_nine_patch_ramp_to(target,clip,dst,sheet,src,
            patch,scale,low,high)==0);
        break;
    case 5:
        CHECK(rmgui__draw_nine_patch_bevel_to(target,clip,dst,sheet,src,
            patch,scale,low,middle,high)==0);
        break;
    }
}

static void repeat_precision_tests(void)
{
    static unsigned char pixels[16250*4];
    replay_draw_t draws[260];
    const unsigned map[]={0};
    for (int axis=0;axis<2;++axis) {
        rmgui_fb_t sheet={axis ? 1 : 16250,axis ? 16250 : 1,pixels};
        rmgui_rect_t rect={0,0,axis ? 1 : 16775000,axis ? 16775000 : 1};
        rmgui_target_t target=reset(&gpu_record,rect.w,rect.h);
        CHECK(rmgui_draw_tile_to(&target,rect,rect,&sheet,
            (rmgui_rect_t){0,0,sheet.width,sheet.height},
            axis ? 0 : -60000,axis ? -60000 : 0,400,
            (rmgui_color_t){255,255,255,255})==0);
        CHECK(rmgui_target_finish(&gpu_record.stream)==RMGUI_TARGET_OK);
        CHECK(gpu_record.stream.command_count==1 && gpu_record.stream.resource_count==1);
        rmgui__gpu_texture_t texture={.width=sheet.width,.height=sheet.height,.channels=4};
        rmgui__gpu_store_t store={.textures=&texture,.texture_count=1};
        rmgui_replay_t encoder={.desc={.instances=260},.draws=draws,
            .store=&store,.width=rect.w,.height=rect.h,.damage=rect};
        CHECK(rmgui__replay_encode(&encoder,&gpu_record.stream,
            &gpu_record.commands[0],map)==RMGUI_REPLAY_OK);
        char name[96];
        (void)snprintf(name,sizeof name,"repeat/exact-span-split/axis-%d",axis);
        result(name,encoder.draw_count==2 &&
            draws[0].vertex.rect[axis]==-60000 &&
            draws[0].vertex.rect[axis+2]==16770000 &&
            draws[1].vertex.rect[axis]==16710000 &&
            draws[1].vertex.rect[axis+2]==65000);
        encoder.draw_count=0;
        if (axis) rect.h=1<<24; else rect.w=1<<24;
        encoder.width=rect.w; encoder.height=rect.h; encoder.damage=rect;
        gpu_record.commands[0].rect=rect;
        gpu_record.commands[0].clip=rect;
        (void)snprintf(name,sizeof name,"repeat/original-last-tile-refusal/axis-%d",axis);
        result(name,rmgui__replay_encode(&encoder,&gpu_record.stream,
            &gpu_record.commands[0],map)==RMGUI_REPLAY_REFUSED && encoder.draw_count==0);
    }
}

static void repeat_region_tests(void)
{
    unsigned char pixels[sizeof source_pixels];
    memcpy(pixels,source_pixels,sizeof pixels);
    for (size_t i=3;i<sizeof pixels;i+=4) pixels[i]=255;
    static const unsigned char levels[]={0,127,128,129,255};
    for (size_t i=0;i<sizeof levels;++i)
        for (size_t channel=0;channel<3;++channel)
            pixels[(2*8+i+1)*4+channel]=levels[i];
    rmgui_fb_t sheet={8,7,pixels}, oracle={W,H,expected};
    for (int test=0;test<448;++test) {
        int scale=test<400 ? test+1 : 125;
        int kind=test<400 ? test%6 : (test-400)/8;
        int variant=test<400 ? (test/6)%8 : (test-400)%8;
        rmgui_rect_t src={1,1,6,5}, dst={-7,-9,70,65}, clip={3,4,51,43};
        rmgui_nine_patch_t patch={{2,1,1,2},1,1,0};
        if (variant==0) dst=(rmgui_rect_t){9,10,1,1};
        if (variant==1) dst=(rmgui_rect_t){4,5,3,2};
        if (variant==3) patch.skip_center=1;
        if (variant==4) patch.tile_edges=0;
        if (variant==5) patch.tile_center=0;
        if (variant==6) {
            src=(rmgui_rect_t){3,2,1,1};
            patch=(rmgui_nine_patch_t){{0,0,0,0},1,1,0};
        }
        rmgui_rect_t damage=variant==7 ? (rmgui_rect_t){0,0,0,0} :
            (variant==2 ? (rmgui_rect_t){11,13,29,23} : (rmgui_rect_t){0,0,W,H});
        static const int origins[][2]={{-101,-73},{101,73},{INT_MIN,INT_MAX},{INT_MAX,INT_MIN}};
        int origin_x=origins[variant%4][0],origin_y=origins[variant%4][1];
        rmgui_target_t target=reset(&gpu_record,W,H);
        repeat_fixture(&target,&sheet,src,dst,clip,&patch,scale,kind,origin_x,origin_y);
        CHECK(rmgui_target_finish(&gpu_record.stream)==RMGUI_TARGET_OK);
        for (size_t i=0;i<W*H;++i) memcpy(expected+i*4,&background,4);
        target=rmgui_target_cpu(&oracle);
        rmgui_rect_t cpu_clip=rmgui_rect_intersect(clip,damage);
        repeat_fixture(&target,&sheet,src,dst,cpu_clip,&patch,scale,kind,origin_x,origin_y);
        CHECK(rmgui_replay_prepare(replay,&gpu_record.stream,
            &(rmgui_replay_prepare_desc_t){.width=W,.height=H,.damage=&damage})==RMGUI_REPLAY_OK);
        size_t instances=replay->draw_count-replay->root_first;
        CHECK(consume_output(replay)==RMGUI_REPLAY_OK);
        error_t error=measure();
        char name[96];
        (void)snprintf(name,sizeof name,"repeat/oracle/kind-%d/scale-%d/variant-%d",kind,scale,variant);
        printf("REPEAT %s instances=%zu differing_pixels=%zu oracle=CPU-opaque-exact\n",
            name,instances,error.differing);
        result(name,error.differing==0 && instances<=(kind<3 ? 1u : 9u));
        if (kind<3) CHECK(instances==(size_t)(variant!=7));
        if (test>=400 && variant==2 && kind>=3) CHECK(instances==1);
    }
    for (int kind=0;kind<6;++kind) {
        for (int size=0;size<(kind<3 ? 2 : 3);++size) {
            rmgui_target_t target=reset(&gpu_record,W,H);
            rmgui_rect_t dst={1,1,size ? W-2 : 7,size ? H-2 : 7};
            rmgui_nine_patch_t patch={{1,1,1,1},1,1,(uint8_t)(size==2)};
            repeat_fixture(&target,&sheet,(rmgui_rect_t){1,1,3,3},dst,
                (rmgui_rect_t){0,0,W,H},&patch,100,kind,-5,13);
            CHECK(rmgui_target_finish(&gpu_record.stream)==RMGUI_TARGET_OK);
            CHECK(rmgui_replay_prepare(replay,&gpu_record.stream,
                &(rmgui_replay_prepare_desc_t){.width=W,.height=H})==RMGUI_REPLAY_OK);
            size_t instances=replay->draw_count-replay->root_first;
            char name[96];
            (void)snprintf(name,sizeof name,"repeat/constant-instances/kind-%d/size-%d",kind,size);
            printf("REPEAT %s instances=%zu extent=%dx%d\n",name,instances,dst.w,dst.h);
            result(name,instances==(kind<3 ? 1u : size==2 ? 8u : 9u));
            rmgui_replay_cancel(replay);
            sg_commit();
        }
    }
    repeat_precision_tests();
}

static void polygon_payload_controls(void)
{
    static const rmgui_draw_point_t triangle[]={
        {65536,65536},{8*65536,65536},{65536,8*65536}};
    for (int variant=2;variant<13;++variant) {
        fixture(&cpu_record,&cpu_child,RMGUI_CMD_AA_POLYGON,variant);
        fixture(&gpu_record,&gpu_child,RMGUI_CMD_AA_POLYGON,variant);
        rmgui_target_array_args_t args;
        memcpy(&args,gpu_record.commands[0].data,sizeof args);
        for (int i=0;i<args.count;++i)
            memcpy(gpu_record.payload.bytes+args.offset+(size_t)i*sizeof triangle[0],
                &triangle[i<2 ? i : 2],sizeof triangle[0]);
        char name[96];
        (void)snprintf(name,sizeof name,"negative/polygon-payload/%d",variant);
        printf("CONTROL polygon_fixture=%d control=replace-geometry expected_comparison=FAIL\n",variant);
        result(name,compare_records(name)==0);
    }
}

static void review_regressions(void)
{
    static const struct {
        const char *name;
        rmgui_target_op_t op;
        int variant;
    } cases[] = {
        {"review/layer-child80x72-scaled-translated", RMGUI_CMD_LAYER, 2},
        {"review/layer-large-pivot-q16-nearest", RMGUI_CMD_LAYER, 4},
        {"review/layer-child4x4-crop2x2-bilinear", RMGUI_CMD_LAYER, 3},
        {"review/masked-downsample8x7-to3x2", RMGUI_CMD_BLIT_MASKED, 1},
        {"review/masked-mixed8x7-to3x12", RMGUI_CMD_BLIT_MASKED, 2},
        {"review/shaped-downsample8x7-to3x2", RMGUI_CMD_BLIT_SHAPED, 1},
        {"review/shaped-mixed8x7-to3x12", RMGUI_CMD_BLIT_SHAPED, 2},
        {"review/masked-rounded3x3-radius2-filtered", RMGUI_CMD_BLIT_MASKED, 3},
        {"review/composite-rounded3x3-radius2-nearest", RMGUI_CMD_COMPOSITE, 2},
        {"review/composite-rounded3x3-radius2-filtered", RMGUI_CMD_COMPOSITE, 3},
        {"review/filtered-identity-transparent-rgb", RMGUI_CMD_BLIT_FILTERED, 4},
        {"review/filtered-overlap-then-translucent-rect", RMGUI_CMD_BLIT_FILTERED, 5},
        {"review/aa-disc-radius-q16-256-centre10.5", RMGUI_CMD_AA_DISC, 2},
        {"review/aa-disc-radius0.25", RMGUI_CMD_AA_DISC, 3},
        {"review/aa-disc-radius0.5", RMGUI_CMD_AA_DISC, 4},
        {"review/aa-disc-radius1", RMGUI_CMD_AA_DISC, 5},
        {"review/aa-disc-radius2", RMGUI_CMD_AA_DISC, 6},
        {"review/aa-ring-thin-radius0.25", RMGUI_CMD_AA_RING, 3},
        {"review/aa-ring-thin-radius0.5", RMGUI_CMD_AA_RING, 4},
        {"review/aa-ring-thin-radius1", RMGUI_CMD_AA_RING, 5},
        {"review/aa-ring-thin-radius2", RMGUI_CMD_AA_RING, 6},
        {"review/aa-line-round-cap-radius0.25", RMGUI_CMD_AA_LINE, 3},
        {"review/aa-line-round-cap-radius0.5", RMGUI_CMD_AA_LINE, 4},
        {"review/aa-line-round-cap-radius1", RMGUI_CMD_AA_LINE, 5},
        {"review/aa-line-round-cap-radius2", RMGUI_CMD_AA_LINE, 6},
        {"review/aa-disc-radius-below8", RMGUI_CMD_AA_DISC, 7},
        {"review/aa-disc-radius8", RMGUI_CMD_AA_DISC, 8},
        {"review/aa-ring-radius-below8", RMGUI_CMD_AA_RING, 7},
        {"review/aa-ring-radius8", RMGUI_CMD_AA_RING, 8},
        {"review/aa-line-cap-radius-below8", RMGUI_CMD_AA_LINE, 7},
        {"review/aa-line-cap-radius8", RMGUI_CMD_AA_LINE, 8}
    };
    CHECK(source_pixels[3] == 0 &&
        (source_pixels[0] != 0 || source_pixels[1] != 0 || source_pixels[2] != 0));
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        fixture(&cpu_record, &cpu_child, cases[i].op, cases[i].variant);
        fixture(&gpu_record, &gpu_child, cases[i].op, cases[i].variant);
        result(cases[i].name, compare_records(cases[i].name) == 1);
    }
    fixture(&cpu_record,&cpu_child,RMGUI_CMD_BLIT_MASKED,3);
    fixture(&gpu_record,&gpu_child,RMGUI_CMD_BLIT_MASKED,3);
    rmgui_target_blit_args_t blit_args;
    rmgui_target_mask_args_t mask_args;
    memcpy(&blit_args,gpu_record.commands[0].data,sizeof blit_args);
    memcpy(&mask_args,gpu_record.stream.payload+blit_args.extra,sizeof mask_args);
    mask_args.radius=0;
    memcpy(gpu_record.stream.payload+blit_args.extra,&mask_args,sizeof mask_args);
    result("negative/small-rounded-mask-removed",
        compare_records("negative/small-rounded-mask-removed")==0);
}

static void negative_controls(void)
{
    static const char *const names[] = {"none", "drop-command", "swap-overlapping",
        "shift-clip-1px", "corrupt-glyph-coverage", "wrong-blend-mode", "stale-glyph-slot"};
    for (int op = 0; op <= RMGUI_CMD_TILE_SHADE; ++op) {
        if (op > RMGUI_CMD_COMPOSITE && op < RMGUI_CMD_NINE_SHADE) continue;
        printf("CONTROL applicability class=%s drop=1 swap=1 clip=1 coverage=1 blend=1 stale=1 "
            "glyph_canary=%d\n", class_names[op], op != RMGUI_CMD_GLYPH);
        for (int control = CONTROL_DROP; control <= CONTROL_STALE; ++control) {
            char name[128];
            (void)snprintf(name, sizeof name, "control-baseline/%s/%s",
                class_names[op], names[control]);
            control_fixture(&cpu_record, &cpu_child, (rmgui_target_op_t)op, (control_t)control);
            control_fixture(&gpu_record, &gpu_child, (rmgui_target_op_t)op, (control_t)control);
            result(name, compare_records(name) == 1);
            control_fixture(&cpu_record, &cpu_child, (rmgui_target_op_t)op, (control_t)control);
            control_fixture(&gpu_record, &gpu_child, (rmgui_target_op_t)op, (control_t)control);
            mutate(&gpu_record, (control_t)control);
            (void)snprintf(name, sizeof name, "negative/%s/%s",
                class_names[op], names[control]);
            wrong_blend_control = control == CONTROL_BLEND;
            int match = compare_records(name);
            wrong_blend_control = 0;
            printf("CONTROL class=%s control=%s expected_comparison=FAIL\n",
                class_names[op], names[control]);
            result(name, match == 0);
        }
    }
}

static int atlas_rectangles_valid(const rmgui_replay_t *r, size_t expected_count)
{
    size_t count = 0;
    for (size_t i = 0; i < r->desc.glyphs; ++i) {
        const rmgui__gpu_glyph_t *g = &r->store->resident_glyphs[i];
        if (!g->occupied) continue;
        ++count;
        if (g->x < 1 || g->y < 1 || g->width <= 0 || g->height <= 0 ||
            g->x + g->width >= r->desc.atlas_width ||
            g->y + g->height >= r->desc.atlas_height) return 0;
        size_t pitch = (size_t)r->desc.atlas_width;
        size_t top = (size_t)(g->y - 1) * pitch;
        size_t bottom = (size_t)(g->y + g->height) * pitch;
        for (int x = g->x - 1; x <= g->x + g->width; ++x)
            if (r->store->atlas_pixels[top + (size_t)x] ||
                r->store->atlas_pixels[bottom + (size_t)x]) return 0;
        for (int y = g->y; y < g->y + g->height; ++y) {
            size_t row = (size_t)y * pitch;
            if (r->store->atlas_pixels[row + (size_t)(g->x - 1)] ||
                r->store->atlas_pixels[row + (size_t)(g->x + g->width)]) return 0;
        }
        for (size_t j = i + 1; j < r->desc.glyphs; ++j) {
            const rmgui__gpu_glyph_t *other = &r->store->resident_glyphs[j];
            if (other->occupied && g->x - 1 < other->x + other->width + 1 &&
                other->x - 1 < g->x + g->width + 1 &&
                g->y - 1 < other->y + other->height + 1 &&
                other->y - 1 < g->y + g->height + 1) return 0;
        }
    }
    return count == expected_count;
}

static void variable_glyph_rectangles(void)
{
    rmgui_replay_t *saved = replay, *variable = NULL;
    rmgui_replay_desc_t saved_capacity = replay_capacity;
    rmgui_replay_desc_t desc = {.instances = 64, .resources = 8,
        .upload_bytes = 1024 * 1024, .atlas_width = 1024, .atlas_height = 512,
        .glyphs = 2, .resource_width = 128, .resource_height = 128};
    CHECK(rmgui_replay_create(&variable, &desc) == RMGUI_REPLAY_OK);
    replay = variable;
    replay_capacity = desc;
    for (int frame = 0; frame < 2; ++frame) {
        rmgui_target_t cpu = reset(&cpu_record, W, H);
        rmgui_target_t gpu = reset(&gpu_record, W, H);
        captured_glyph(&cpu, 1001, large_glyph_pixels, 399, 315, -371, -281);
        captured_glyph(&cpu, 1002, tall_glyph_pixels, 210, 347, 32, -300);
        captured_glyph(&gpu, 1001, large_glyph_pixels, 399, 315, -371, -281);
        captured_glyph(&gpu, 1002, tall_glyph_pixels, 210, 347, 32, -300);
        const char *name = frame ? "atlas-variable/cached-pair" : "atlas-variable/large-pair";
        result(name, compare_records(name) == 1);
        rmgui_replay_stats_t stats = rmgui_replay_stats(variable);
        size_t coverage = sizeof large_glyph_pixels + sizeof tall_glyph_pixels;
        result("atlas-variable/exact-coverage-upload",
            stats.glyph_upload_bytes == (frame ? 0 : coverage));
        result("atlas-variable/two-resources", stats.resources == 2);
        result("atlas-variable/nonoverlap-transparent-gutters",
            atlas_rectangles_valid(variable, 2));
    }
    replay = saved;
    replay_capacity = saved_capacity;
    rmgui_replay_release(variable);
}

static void persistent_glyph_slot(void)
{
    rmgui_replay_t *saved = replay, *single = NULL;
    rmgui_replay_desc_t saved_capacity = replay_capacity;
    rmgui_replay_desc_t desc = {.instances = 64, .resources = 8,
        .upload_bytes = 65536, .atlas_width = 32, .atlas_height = 32, .glyphs = 1,
        .resource_width = 128, .resource_height = 128};
    CHECK(rmgui_replay_create(&single, &desc) == RMGUI_REPLAY_OK);
    replay = single;
    replay_capacity = desc;
    static const int sequence[] = {0, 0, 1, 1, 0, 0, 1};
    for (size_t i = 0; i < sizeof sequence / sizeof *sequence; ++i) {
        rmgui_target_t cpu = reset(&cpu_record, W, H);
        rmgui_target_t gpu = reset(&gpu_record, W, H);
        glyph(&cpu, sequence[i], 19, 17);
        glyph(&gpu, sequence[i], 19, 17);
        char name[96];
        (void)snprintf(name, sizeof name, "atlas-one-slot/frame-%zu-%c", i,
            sequence[i] ? 'B' : 'A');
        result(name, compare_records(name) == 1);
        rmgui_replay_stats_t after = rmgui_replay_stats(single);
        printf("ATLAS one_slot frame=%zu glyph=%c uploaded_coverage_bytes=%zu\n",
            i, sequence[i] ? 'B' : 'A', after.glyph_upload_bytes);
        int miss = i == 0 || sequence[i] != sequence[i - 1];
        result(miss ? "atlas-one-slot/evicted-coverage-restored" : "atlas-one-slot/cached-upload-zero",
            after.glyph_upload_bytes == (miss ? sizeof glyph_pixels[0] : 0));
        result("atlas-one-slot/transparent-gutter", atlas_rectangles_valid(single, 1));
    }
    rmgui_target_t cpu = reset(&cpu_record, W, H);
    rmgui_target_t gpu = reset(&gpu_record, W, H);
    glyph(&cpu, 0, 19, 17);
    glyph(&gpu, 0, 19, 17);
    mutate(&gpu_record, CONTROL_STALE);
    int match = compare_records("negative/stale-glyph-slot");
    puts("CONTROL stale-glyph-slot source_A_substituted_with_cached_B expected_comparison=FAIL");
    result("negative/stale-glyph-slot", match == 0);
    replay = saved;
    replay_capacity = saved_capacity;
    rmgui_replay_release(single);
}

static int stats_equal(rmgui_replay_stats_t a, rmgui_replay_stats_t b)
{
    return a.instances == b.instances && a.upload_bytes == b.upload_bytes &&
        a.resources == b.resources && a.glyph_upload_bytes == b.glyph_upload_bytes &&
        a.draws == b.draws && a.submissions == b.submissions &&
        a.state_changes == b.state_changes;
}

static int released(const recording_t *r, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        const rmgui_draw_resource_t *v = &r->resources[i];
        if (v->borrowed || v->identity || v->offset || v->bytes || v->hash ||
            v->width || v->height || v->stride || v->glyph || v->pixel_size ||
            v->xoff || v->yoff || v->kind != RMGUI_RESOURCE_PINNED_RGBA) return 0;
    }
    return 1;
}

static void cancelled_glyph_residency(void)
{
    rmgui_replay_t *saved = replay, *single = NULL;
    rmgui_replay_desc_t saved_capacity = replay_capacity;
    rmgui_replay_desc_t desc = {.instances = 64, .resources = 8,
        .upload_bytes = 65536, .atlas_width = 32, .atlas_height = 32, .glyphs = 1,
        .resource_width = 128, .resource_height = 128};
    CHECK(rmgui_replay_create(&single, &desc) == RMGUI_REPLAY_OK);
    replay = single;
    replay_capacity = desc;
    rmgui_target_t cpu = reset(&cpu_record, W, H);
    rmgui_target_t gpu = reset(&gpu_record, W, H);
    glyph(&cpu, 0, 19, 17);
    glyph(&gpu, 0, 19, 17);
    result("atlas-cancel/commit-A", compare_records("atlas-cancel/commit-A") == 1);
    rmgui__gpu_glyph_t resident = single->store->resident_glyphs[0];
    unsigned char mirror[32 * 32];
    memcpy(mirror, single->store->atlas_pixels, sizeof mirror);
    rmgui_replay_stats_t before = rmgui_replay_stats(single);
    size_t draws = traced_draws;
    gpu = reset(&gpu_record, W, H);
    glyph(&gpu, 1, 19, 17);
    CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
    CHECK(rmgui_replay_prepare(single, &gpu_record.stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H}) == RMGUI_REPLAY_OK);
    result("atlas-cancel/B-prepared-without-draws",
        traced_draws == draws && single->store->glyph_upload_bytes == sizeof glyph_pixels[1]);
    rmgui_replay_cancel(single);
    result("atlas-cancel/resident-metadata-and-mirror-unchanged",
        memcmp(&resident, &single->store->resident_glyphs[0], sizeof resident) == 0 &&
        memcmp(mirror, single->store->atlas_pixels, sizeof mirror) == 0);
    result("atlas-cancel/no-committed-counters",
        traced_draws == draws && stats_equal(before, rmgui_replay_stats(single)));
    result("atlas-cancel/source-released", released(&gpu_record, 1));
    sg_commit();
    cpu = reset(&cpu_record, W, H);
    gpu = reset(&gpu_record, W, H);
    glyph(&cpu, 0, 19, 17);
    glyph(&gpu, 0, 19, 17);
    result("atlas-cancel/A-pixels-restored", compare_records("atlas-cancel/A-pixels-restored") == 1);
    result("atlas-cancel/A-cache-hit-upload-zero",
        rmgui_replay_stats(single).glyph_upload_bytes == 0);
    result("atlas-cancel/transparent-gutter", atlas_rectangles_valid(single, 1));
    cpu = reset(&cpu_record, W, H);
    gpu = reset(&gpu_record, W, H);
    glyph(&cpu, 1, 19, 17);
    glyph(&gpu, 1, 19, 17);
    before = rmgui_replay_stats(single);
    result("atlas-cancel/retry-B-pixels", compare_records("atlas-cancel/retry-B-pixels") == 1);
    rmgui_replay_stats_t retried = rmgui_replay_stats(single);
    result("atlas-cancel/retry-B-consumed-once", retried.submissions == before.submissions + 1 &&
        retried.glyph_upload_bytes == sizeof glyph_pixels[1]);
    cpu = reset(&cpu_record, W, H);
    gpu = reset(&gpu_record, W, H);
    glyph(&cpu, 1, 19, 17);
    glyph(&gpu, 1, 19, 17);
    result("atlas-cancel/retry-B-cache-hit", compare_records("atlas-cancel/retry-B-cache-hit") == 1 &&
        rmgui_replay_stats(single).glyph_upload_bytes == 0);
    gpu = reset(&gpu_record, W, H);
    glyph(&gpu, 0, 19, 17);
    CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
    before = rmgui_replay_stats(single);
    draws = traced_draws;
    CHECK(rmgui_replay_prepare(single, &gpu_record.stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H}) == RMGUI_REPLAY_OK);
    result("atlas-release/prepared-counters-unchanged", stats_equal(before, rmgui_replay_stats(single)));
    replay = saved;
    replay_capacity = saved_capacity;
    rmgui_replay_release(single);
    result("atlas-release/pending-stream-released-without-draws",
        released(&gpu_record, 1) && traced_draws == draws);
    sg_commit();
}

static void validation_cases(void)
{
    static const char *const names[] = {"unsealed-stream", "command-count-over-capacity",
        "payload-offset-out-of-bounds", "pinned-rgba-changed", "glyph-width-exceeds-atlas-gutter",
        "polygon-payload-out-of-bounds", "filtered-downsample-over-7x",
        "glyph-height-exceeds-atlas-gutter", "sealed-child-width-changed"};
    static const rmgui_replay_result_t expected_codes[] = {RMGUI_REPLAY_STATE,
        RMGUI_REPLAY_INVALID, RMGUI_REPLAY_INVALID, RMGUI_REPLAY_CHANGED,
        RMGUI_REPLAY_GLYPH_TOO_LARGE, RMGUI_REPLAY_INVALID, RMGUI_REPLAY_REFUSED,
        RMGUI_REPLAY_GLYPH_TOO_LARGE, RMGUI_REPLAY_CHANGED};
    for (size_t test = 0; test < sizeof names / sizeof *names; ++test) {
        rmgui_target_t t = reset(&gpu_record, W, H);
        rmgui_draw_fill_rect_to(&t, (rmgui_rect_t){0, 0, W, H}, color);
        rmgui_fb_blit_to(&t, &source, 1, 2);
        if (test == 2) {
            rmgui_draw_vgrad_stop_t stops[] = {{0, {0, 0, 0, 255}},
                {10, {255, 255, 255, 255}}};
            rmgui_draw_vgrad_to(&t, (rmgui_rect_t){4, 5, 19, 17}, stops, 2);
            rmgui_draw_command_t *c = &gpu_record.commands[gpu_record.stream.command_count - 1];
            rmgui_target_array_args_t args;
            memcpy(&args, c->data, sizeof args);
            args.offset = UINT32_MAX;
            memcpy(c->data, &args, sizeof args);
        } else if (test == 4 || test == 7) {
            unsigned char coverage[127];
            memset(coverage, 255, sizeof coverage);
            captured_glyph(&t, 888, coverage, test == 4 ? 127 : 1,
                test == 4 ? 1 : 127, 3, 5);
        } else if (test == 5) {
            rmgui_draw_point_t points[17];
            for (int i = 0; i < 17; ++i)
                points[i] = (rmgui_draw_point_t){(10 + i % 5 * 3) * 65536,
                    (10 + i / 5 * 3) * 65536};
            rmgui_draw_aa_polygon_to(&t, (rmgui_rect_t){0, 0, W, H}, points, 17,
                color, (rmgui_draw_mode_t)0);
            rmgui_draw_command_t *c = &gpu_record.commands[gpu_record.stream.command_count - 1];
            rmgui_target_array_args_t args;
            memcpy(&args, c->data, sizeof args);
            args.offset = UINT32_MAX;
            memcpy(c->data, &args, sizeof args);
        }
        if (test == 6)
            rmgui_fb_blit_filtered_to(&t, &source, (rmgui_rect_t){0, 0, 8, 7},
                (rmgui_rect_t){10, 12, 1, 7}, (rmgui_rect_t){0, 0, W, H});
        if (test==8) layer(&t,&gpu_child,0);
        CHECK(gpu_record.stream.status == RMGUI_TARGET_OK);
        if (test != 0) CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
        if (test == 1) gpu_record.stream.command_count = gpu_record.stream.command_capacity + 1;
        if (test == 3) source_pixels[0] ^= 1;
        if (test==8) ++gpu_child.stream.width;
        size_t resources = gpu_record.stream.resource_count;
        size_t draws = traced_draws;
        rmgui_replay_stats_t before = rmgui_replay_stats(replay);
        rmgui_replay_result_t code = rmgui_replay_prepare(replay, &gpu_record.stream,
            &(rmgui_replay_prepare_desc_t){.width=W,.height=H});
        if (test == 3) source_pixels[0] ^= 1;
        int no_draws = traced_draws == draws;
        int unchanged = stats_equal(before, rmgui_replay_stats(replay));
        int cleared = released(&gpu_record, resources);
        printf("VALIDATION %s code=%d expected=%d no_draws=%d counters_unchanged=%d "
            "resources_cleared=%d resource_entries=%zu\n", names[test], (int)code,
            (int)expected_codes[test], no_draws, unchanged, cleared, resources);
        result(names[test], code == expected_codes[test] && no_draws && unchanged && cleared);
        rmgui_replay_cancel(replay);
        rmgui_target_discard(&gpu_record.stream);
    }
}

static void capacity_case(int kind)
{
    static const char *const names[] = {"capacity/instances-after-prefix",
        "capacity/glyph-metadata-after-prefix", "capacity/resources-after-prefix",
        "capacity/upload-after-prefix", "capacity/spatial-atlas-20-after-prefix",
        "capacity/spatial-atlas-32-after-prefix", "capacity/glyph-too-large-after-prefix"};
    const char *name = names[kind];
    rmgui_replay_result_t expected_code = kind == 6 ? RMGUI_REPLAY_GLYPH_TOO_LARGE :
        (kind == 4 || kind == 5 ? RMGUI_REPLAY_ATLAS_FULL : RMGUI_REPLAY_STORAGE_EXHAUSTED);
    rmgui_replay_desc_t desc = {.instances = kind == 0 ? 2 : 128,
        .resources = kind == 2 ? 1 : 16, .upload_bytes = kind == 3 ? 2048 : 65536,
        .atlas_width = kind == 4 || kind == 6 ? 20 : (kind == 5 ? 32 : 64),
        .atlas_height = kind == 4 || kind == 6 ? 20 : 32,
        .glyphs = kind == 5 ? 5 : 2, .resource_width = 128, .resource_height = 128};
    rmgui_replay_t *small = NULL;
    CHECK(rmgui_replay_create(&small, &desc) == RMGUI_REPLAY_OK);
    rmgui_target_t t = reset(&gpu_record, W, H);
    rmgui_draw_pixel_to(&t, 3, 4, color);
    CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
    CHECK(rmgui_replay_prepare(small, &gpu_record.stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H}) == RMGUI_REPLAY_OK);
    CHECK(consume_output(small) == RMGUI_REPLAY_OK);
    rmgui_replay_stats_t before = rmgui_replay_stats(small);
    CHECK(before.submissions != 0 && before.draws != 0);
    t = reset(&gpu_record, W, H);
    rmgui_draw_fill_rect_to(&t, (rmgui_rect_t){0, 0, W, H}, color);
    rmgui_fb_blit_to(&t, &source, 1, 2);
    if (kind == 1 || kind == 4) {
        glyph(&t, 0, 2, 3);
        glyph(&t, 1, 20, 3);
        if (kind == 1)
            captured_glyph(&t, 999, glyph_pixels[0], 12, 13, 36, 3);
    } else if (kind == 5) {
        for (uint64_t i = 0; i < 5; ++i)
            captured_glyph(&t, 2000 + i, glyph_pixels[0], 12, 13, 3, 5);
    } else if (kind == 6) {
        captured_glyph(&t, 3000, glyph_pixels[0], 21, 1, 3, 5);
    } else if (kind == 2) {
        glyph(&t, 0, 2, 3);
    } else if (kind == 3) {
        rmgui_fb_blit_shaped_to(&t, &source, (rmgui_rect_t){0, 0, 8, 7},
            (rmgui_rect_t){10, 12, 8, 7}, (rmgui_rect_t){0, 0, W, H}, &mask, tint);
    } else rmgui_draw_line_to(&t, 2, 3, 40, 30, color);
    size_t resources = gpu_record.stream.resource_count;
    CHECK(resources > 0);
    CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
    size_t draws_before = traced_draws;
    rmgui_replay_result_t code = rmgui_replay_prepare(small, &gpu_record.stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H});
    printf("CAPACITY %s code=%d expected=%d\n", name, (int)code, (int)expected_code);
    result(name, code == expected_code);
    result("capacity/no-prefix-draws", traced_draws == draws_before);
    result("capacity/committed-counters-unchanged", stats_equal(before, rmgui_replay_stats(small)));
    result("capacity/all-source-entries-released", released(&gpu_record, resources));
    CHECK(consume_output(small) == RMGUI_REPLAY_STATE);
    result("capacity/failed-consume-no-draws", traced_draws == draws_before);
    result("capacity/failed-consume-counters-unchanged", stats_equal(before, rmgui_replay_stats(small)));
    rmgui_replay_cancel(small);
    rmgui_target_discard(&gpu_record.stream);
    t = rmgui_target_record(&gpu_record.stream, W, H);
    rmgui_fb_blit_to(&t, &source, 3, 4);
    CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
    CHECK(rmgui_replay_prepare(small, &gpu_record.stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H}) == RMGUI_REPLAY_OK);
    CHECK(consume_output(small) == RMGUI_REPLAY_OK);
    rmgui_replay_stats_t after = rmgui_replay_stats(small);
    result("capacity/explicit-retry-consumed-once", after.submissions == before.submissions + 1 && after.draws > before.draws);
    result("capacity/retry-source-released", released(&gpu_record, 1));
    rmgui_replay_release(small);
}


static void refused_inputs(void)
{
    static const char *const names[] = {
        "capture-without-readback", "capture-without-initial-root", "invalid-opcode"
    };
    for (size_t test = 0; test < sizeof names / sizeof *names; ++test) {
        rmgui_target_t target = reset(&gpu_record, W, H);
        rmgui_draw_fill_rect_to(&target, (rmgui_rect_t){0, 0, W, H}, color);
        rmgui_fb_blit_to(&target, &source, 2, 3);
        if (test < 2)
            rmgui_capture_to(&target, (rmgui_rect_t){1, 2, 3, 3}, &opaque_source);
        CHECK(gpu_record.stream.status == RMGUI_TARGET_OK);
        CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
        if (test == 2) gpu_record.commands[0].op = RMGUI_CMD_COUNT;
        size_t resources = gpu_record.stream.resource_count, draws = traced_draws;
        rmgui_replay_stats_t before = rmgui_replay_stats(replay);
        const rmgui_fb_t *gpu_only[] = {&opaque_source};
        rmgui_replay_result_t code = rmgui_replay_prepare(replay, &gpu_record.stream,
            &(rmgui_replay_prepare_desc_t){.width=W,.height=H,
                .gpu_only_captures=test == 1 ? gpu_only : NULL,
                .gpu_only_capture_count=test == 1 ? 1 : 0});
        const char *refused = rmgui_replay_refused_operation(replay);
        rmgui_replay_result_t wanted = test == 2 ? RMGUI_REPLAY_INVALID : RMGUI_REPLAY_REFUSED;
        printf("REFUSED input=%s code=%d expected=%d operation=%s no_draws=%d counters_unchanged=%d\n",
            names[test], (int)code, (int)wanted, refused != NULL ? refused : "(null)",
            traced_draws == draws, stats_equal(before, rmgui_replay_stats(replay)));
        result(names[test], code == wanted && (test == 2 || refused != NULL) &&
            traced_draws == draws && stats_equal(before, rmgui_replay_stats(replay)) &&
            released(&gpu_record, resources));
        CHECK(consume_output(replay) == RMGUI_REPLAY_STATE);
        result("refused/failed-consume-no-prefix", traced_draws == draws &&
            stats_equal(before, rmgui_replay_stats(replay)));
        rmgui_replay_cancel(replay);
        CHECK(rmgui_replay_refused_operation(replay) == refused);
    }
}

static void resource_extent_cases(void)
{
    unsigned char bytes[129 * 4];
    memset(bytes, 173, sizeof bytes);
    rmgui_fb_t oversized = {129, 1, bytes};
    for (int child_case = 0; child_case < 2; ++child_case) {
        rmgui_target_t target = reset(&gpu_record, W, H);
        rmgui_draw_fill_rect_to(&target, (rmgui_rect_t){0, 0, W, H}, color);
        if (child_case) {
            rmgui_target_t child = reset(&gpu_child, 129, 1);
            rmgui_draw_fill_rect_to(&child, (rmgui_rect_t){0, 0, 129, 1}, color);
            rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
            CHECK(rmgui_layer_composite_to(&target, &child,
                (rmgui_rect_t){0, 0, 129, 1}, (rmgui_rect_t){0, 0, W, H},
                &transform, NULL) == 0);
        } else rmgui_fb_blit_to(&target, &oversized, 1, 2);
        size_t resources = gpu_record.stream.resource_count, draws = traced_draws;
        CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
        rmgui_replay_stats_t before = rmgui_replay_stats(replay);
        rmgui_replay_result_t code = rmgui_replay_prepare(replay, &gpu_record.stream,
            &(rmgui_replay_prepare_desc_t){.width=W,.height=H});
        result(child_case ? "resource-extent/child-no-prefix" : "resource-extent/source-no-prefix",
            code == RMGUI_REPLAY_STORAGE_EXHAUSTED && draws == traced_draws &&
            stats_equal(before, rmgui_replay_stats(replay)) && released(&gpu_record, resources));
        CHECK(consume_output(replay) == RMGUI_REPLAY_STATE);
        result("resource-extent/failed-consume-zero-draws",
            draws == traced_draws && stats_equal(before, rmgui_replay_stats(replay)));
    }
}

static void damage_cases(void)
{
    const rmgui_rect_t damage[] = {{11, 9, 31, 27}, {7, 5, 0, 0}};
    for (size_t i = 0; i < sizeof damage / sizeof *damage; ++i) {
        rmgui_target_t target = reset(&gpu_record, W, H);
        rmgui_fb_fill_rect_to(&target, (rmgui_rect_t){0, 0, W, H}, color);
        CHECK(rmgui_target_finish(&gpu_record.stream) == RMGUI_TARGET_OK);
        for (size_t pixel = 0; pixel < W * H; ++pixel)
            memcpy(expected + pixel * 4, &background, 4);
        rmgui_fb_t cpu = {W, H, expected};
        rmgui_fb_fill_rect(&cpu, damage[i], color);
        rmgui_replay_stats_t before = rmgui_replay_stats(replay);
        CHECK(rmgui_replay_prepare(replay, &gpu_record.stream,
            &(rmgui_replay_prepare_desc_t){.width=W,.height=H,.damage=&damage[i]}) == RMGUI_REPLAY_OK);
        result("damage/prepare-counters-unchanged", stats_equal(before, rmgui_replay_stats(replay)));
        size_t draws = traced_draws;
        CHECK(consume_output(replay) == RMGUI_REPLAY_OK);
        result(i ? "damage/empty" : "damage/device-scissor", compare_pixels("damage", RMGUI_CMD_REPLACE));
        if (i) result("damage/empty-zero-draws", draws == traced_draws);
    }
}

static void frame_lifetime_and_empty_capacity(void)
{
    rmgui_replay_t *small=NULL;
    rmgui_replay_desc_t desc={.instances=1,.resources=1,.upload_bytes=4096,
        .atlas_width=8,.atlas_height=8,.glyphs=1,.resource_width=8,.resource_height=8};
    CHECK(rmgui_replay_create(&small,&desc)==RMGUI_REPLAY_OK);
    for (int visible=0;visible<2;++visible) {
        rmgui_target_t target=reset(&gpu_record,W,H);
        rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){1,1,3,3},color);
        rmgui_draw_command_t *c=rmgui_target_command(&target,RMGUI_CMD_PIXEL);
        CHECK(c!=NULL);
        c->rect=(rmgui_rect_t){W+1,H+1,1,1};
        rmgui_target_basic_args_t args={.color=color};
        memcpy(c->data,&args,sizeof args);
        CHECK(gpu_record.stream.command_count==2);
        CHECK(rmgui_target_finish(&gpu_record.stream)==RMGUI_TARGET_OK);
        rmgui_rect_t empty={0};
        rmgui_replay_stats_t before=rmgui_replay_stats(small);
        CHECK(rmgui_replay_prepare(small,&gpu_record.stream,
            &(rmgui_replay_prepare_desc_t){.width=W,.height=H,.damage=visible ? NULL : &empty})
            ==RMGUI_REPLAY_OK);
        CHECK(consume_output(small)==RMGUI_REPLAY_OK);
        rmgui_replay_stats_t after=rmgui_replay_stats(small);
        result(visible ? "capacity/invisible-command-does-not-consume-instance" :
            "capacity/empty-damage-multiple-commands-zero-instances",
            after.instances==(size_t)visible && after.draws-before.draws==(size_t)visible);
    }
    rmgui_target_t target=reset(&gpu_record,W,H);
    rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){1,1,3,3},color);
    CHECK(rmgui_target_finish(&gpu_record.stream)==RMGUI_TARGET_OK);
    rmgui_replay_stats_t before=rmgui_replay_stats(small);
    CHECK(rmgui_replay_prepare(small,&gpu_record.stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H})==RMGUI_REPLAY_OK);
    sg_commit();
    size_t draws=traced_draws;
    CHECK(consume_output(small)==RMGUI_REPLAY_STATE);
    result("frame/expired-transient-prefix-not-drawn",traced_draws==draws &&
        stats_equal(before,rmgui_replay_stats(small)));
    rmgui_replay_cancel(small);
    result("frame/expired-stream-explicit-cancel",gpu_record.stream.phase==2);
    rmgui_replay_release(small);
}

static void initialize_pixels(void)
{
    memset(opaque_pixels, 255, sizeof opaque_pixels);
    for (int y = 0; y < 7; ++y)
        for (int x = 0; x < 8; ++x) {
            size_t at = ((size_t)y * 8 + (size_t)x) * 4;
            source_pixels[at] = (unsigned char)(x * 31 + y * 3);
            source_pixels[at + 1] = (unsigned char)(y * 37 + x * 2);
            source_pixels[at + 2] = (unsigned char)(239 - x * 19 - y * 7);
            source_pixels[at + 3] = (unsigned char)((x * 23 + y * 41) & 255);
        }
    for (size_t i = 0; i < sizeof mask_pixels; ++i) mask_pixels[i] = (unsigned char)(i * 13 + 3);
    for (int y = 0; y < 13; ++y)
        for (int x = 0; x < 12; ++x) {
            size_t at = (size_t)y * 12 + (size_t)x;
            glyph_pixels[0][at] = (unsigned char)((x == 2 || y == 3 || (x > 4 && y > 6)) ? 231 : 17);
            glyph_pixels[1][at] = (unsigned char)((x + y > 14 || x == 8) ? 247 : 39);
        }
    for (size_t i = 0; i < sizeof large_glyph_pixels; ++i)
        large_glyph_pixels[i] = (unsigned char)(17 + (i * 29 + i / 399 * 7) % 239);
    for (size_t i = 0; i < sizeof tall_glyph_pixels; ++i)
        tall_glyph_pixels[i] = (unsigned char)(11 + (i * 43 + i / 210 * 13) % 241);
}

static rmgui_replay_result_t painter_prepare(rmgui_replay_t *r,
    rmgui_draw_stream_t *stream, const rmgui_replay_prepare_desc_t *frame)
{
    rmgui_replay_prepare_desc_t desc = *frame;
    desc.exact_blend = painter_mode == 2;
    desc.initial = painter_initial;
    desc.initial_view = painter_initial_view;
    painter_before = rmgui_replay_stats(r);
    painter_draw_start = traced_draws;
    painter_state_start = traced_states;
    painter_pass_start = traced_passes;
    painter_copy_start = traced_upload_copies;
    return rmgui_replay_prepare(r, stream, &desc);
}

#define rmgui_replay_prepare painter_prepare
#include "gpu_replay_painters.c"
#undef rmgui_replay_prepare

int main(void)
{
    initialize_pixels();
    if (!context_open()) {
        result("host-context", 0); context_close(); return 1;
    }
    sg_setup(&(sg_desc){.environment.defaults = {.color_format = SG_PIXELFORMAT_RGBA8,
        .depth_format = SG_PIXELFORMAT_NONE, .sample_count = 1}, .logger.func = logger,
        .image_pool_size=512,.view_pool_size=1024});
    CHECK(sg_isvalid());
    printf("sokol backend=%d\n", (int)sg_query_backend());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw = trace_draw, .draw_ex = trace_draw_ex,
        .apply_pipeline = trace_pipeline, .begin_pass = trace_pass,
        .copy_buffer_to_image = trace_upload_copy});
    output_image = sg_make_image(&(sg_image_desc){.width = W, .height = H,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .sample_count = 1, .usage.color_attachment = true});
    CHECK(sg_query_image_state(output_image) == SG_RESOURCESTATE_VALID);
    output_attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = output_image});
    CHECK(sg_query_view_state(output_attachment) == SG_RESOURCESTATE_VALID);
    rmgui_replay_desc_t desc = {.instances = 8192, .resources = 64,
        .upload_bytes = 1024 * 1024, .atlas_width = 128, .atlas_height = 128, .glyphs = 16,
        .resource_width = 128, .resource_height = 128};
    CHECK(rmgui_replay_create(&replay, &desc) == RMGUI_REPLAY_OK);
    replay_capacity = desc;
    printf("LIMITS instances=%zu resources=%zu upload_bytes=%zu atlas=%dx%d "
        "glyphs=%zu resource_extent=%dx%d instance_stride=%zu\n",
        desc.instances, desc.resources, desc.upload_bytes, desc.atlas_width, desc.atlas_height,
        desc.glyphs, desc.resource_width, desc.resource_height, sizeof(replay_vertex_t));
    for (unsigned op = 0; op <= RMGUI_CMD_TILE_SHADE; ++op) {
        CHECK(rmgui__replay_op_table[op] != NULL);
        CHECK(rmgui__replay_op_table[op]->encode != NULL);
    }
    printf("REGISTRY registered=%u expected=%u\n", (unsigned)RMGUI_CMD_TILE_SHADE+1, (unsigned)RMGUI_CMD_TILE_SHADE+1);
    command_classes();
    source_output_tests();
    image_source_output_tests();
    repeat_region_tests();
    polygon_payload_controls();
    negative_controls();
    persistent_glyph_slot();
    cancelled_glyph_residency();
    variable_glyph_rectangles();
    capacity_case(0);
    capacity_case(1);
    capacity_case(2);
    capacity_case(3);
    capacity_case(4);
    capacity_case(5);
    capacity_case(6);
    validation_cases();
    refused_inputs();
    resource_extent_cases();
    damage_cases();
    frame_lifetime_and_empty_capacity();
    review_regressions();
    unsigned char initial_pixels[W * H * 4];
    for (size_t i = 0; i < W * H; ++i) memcpy(initial_pixels + i * 4, &background, 4);
    painter_initial = sg_make_image(&(sg_image_desc){.width=W,.height=H,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.sample_count=1,
        .data.mip_levels[0]={initial_pixels,sizeof initial_pixels}});
    CHECK(sg_query_image_state(painter_initial) == SG_RESOURCESTATE_VALID);
    painter_initial_view = sg_make_view(&(sg_view_desc){.texture.image=painter_initial});
    CHECK(sg_query_view_state(painter_initial_view) == SG_RESOURCESTATE_VALID);
    for (painter_mode = 1; painter_mode <= 2; ++painter_mode) painter_tests();
    painter_mode = 0;
    sg_destroy_view(painter_initial_view);
    sg_destroy_image(painter_initial);
    rmgui_replay_release(replay);
    sg_destroy_view(output_attachment);
    sg_destroy_image(output_image);
    GLenum error = glGetError();
    printf("GL final error=0x%x traced_draw_calls=%zu\n", (unsigned)error, traced_draws);
    result("GL-no-errors", error == GL_NO_ERROR);
    sg_shutdown();
    context_close();
    result("sokol-zero-error-and-panic-logs", log_errors == 0);
    printf("gpu-replay: passed=%u failed=%u\n", passes, failures);
    return failures ? 1 : 0;
}
