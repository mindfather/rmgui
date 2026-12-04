#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_IMPL
#define SOKOL_TRACE_HOOKS
#include "native_internal.h"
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
static rmgui_fb_t *fixture_destination;
static int fixture_glyph_variant;
static int source_output_mode;
static unsigned char expected[W * H * 4], actual[W * H * 4];
static unsigned char source_pixels[8 * 7 * 4], mask_pixels[W * H];
static unsigned char opaque_pixels[3 * 3 * 4];
static unsigned char glyph_pixels[2][12 * 13];
static rmgui_fb_t source = {8, 7, source_pixels};
static rmgui_fb_t opaque_source = {3, 3, opaque_pixels};
static rmgui_mask_t mask = {W, H, mask_pixels};
static const rmgui_color_t background = {31, 67, 109, 113};
static const rmgui_color_t color = {219, 37, 143, 157};
static const rmgui_color_t tint = {183, 229, 151, 173};
static unsigned passes, failures, log_errors;
static size_t traced_draws, traced_states, traced_passes, traced_upload_copies;
static sg_view output_attachment;
#ifdef __EMSCRIPTEN__
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
#else
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface pbuffer = EGL_NO_SURFACE;
#endif
#ifdef GPU_WRAP_ALLOC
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

static inline void result(const char *name, int good)
{
    printf("%s %s\n", good ? "PASS" : "FAIL", name);
    if (good) ++passes; else ++failures;
}

static inline void logger(const char *tag, uint32_t level, uint32_t item,
    const char *message, uint32_t line, const char *file, void *user)
{
    (void)user;
    if (level <= 1) ++log_errors;
    fprintf(stderr, "%s level=%u item=%u %s (%s:%u)\n", tag, (unsigned)level,
        (unsigned)item, message ? message : "", file ? file : "", (unsigned)line);
}

static inline void trace_draw(int base, int count, int instances, void *user)
{
    (void)base; (void)count; (void)instances; (void)user;
    ++traced_draws;
}

static inline void trace_draw_ex(int base, int count, int instances, int vertex,
    int instance, void *user)
{
    (void)vertex; (void)instance;
    trace_draw(base, count, instances, user);
}

static inline void trace_pipeline(sg_pipeline pipeline, void *user)
{
    (void)pipeline; (void)user;
    ++traced_states;
}

static inline void trace_pass(const sg_pass *pass, void *user)
{
    (void)pass; (void)user;
    ++traced_passes;
}

static inline void trace_upload_copy(const sg_copy_buffer_to_image_desc *desc, void *user)
{
    (void)desc; (void)user;
    ++traced_upload_copies;
}

static inline int context_open(void)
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

static inline void context_close(void)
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

static inline rmgui_target_t reset(recording_t *r, int width, int height)
{
    memset(r, 0, sizeof *r);
    r->stream = (rmgui_draw_stream_t){.commands = r->commands,
        .command_capacity = COMMANDS, .resources = r->resources,
        .resource_capacity = RESOURCES, .payload = r->payload.bytes,
        .payload_capacity = PAYLOAD};
    return rmgui_target_record(&r->stream, width, height);
}

static inline void captured_glyph(rmgui_target_t *t, uint64_t identity,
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

static inline void glyph(rmgui_target_t *t, int which, int x, int y)
{
    captured_glyph(t, (uint64_t)(101 + which), glyph_pixels[which], 12, 13, x, y);
}

static inline void layer(rmgui_target_t *t, recording_t *child, int variant)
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

static inline void fixture(recording_t *r, recording_t *child, rmgui_target_op_t op, int variant)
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
        t.antialias = RMGUI_ANTIALIAS_OFF; /* LINE is the Bresenham line */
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

static inline void begin_output(void)
{
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = output_attachment,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE,
            .clear_value = {source_output_mode ? 0 : background.r / 255.0f,
                source_output_mode ? 0 : background.g / 255.0f,
                source_output_mode ? 0 : background.b / 255.0f,
                source_output_mode ? 0 : background.a / 255.0f}}});
}

static inline rmgui_native_result_t consume_output(rmgui_native_t *r)
{
    begin_output();
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard = 1;
#endif
    rmgui_native_result_t code = rmgui_native_consume(r);
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard = 0;
#endif
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, actual);
    sg_end_pass();
    sg_commit();
    return code;
}

static inline error_t measure(void)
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
static inline void initialize_pixels(void)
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
}
