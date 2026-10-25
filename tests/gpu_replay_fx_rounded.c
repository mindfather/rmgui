#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_IMPL
#include <sokol_gfx.h>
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
#ifdef RMGUI_FX_INTEGRATED
#define rmgui__replay_rounded_hooks rmgui__test_rounded_hooks
#endif
#include "../rmgui/gpu/gpu_replay_fx_rounded.c"
#ifdef RMGUI_FX_INTEGRATED
#undef rmgui__replay_rounded_hooks
static rmgui_replay_t *integrated;
#endif
#include "../rmgui/gpu/target_layer.h"
#include "../rmgui/gpu/target_effects.h"
#include "gpu_replay_tolerances.h"

#define W 83
#define H 79
#define BYTES (W * H * 4)
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#ifndef RMGUI_FX_INTEGRATED
const char *const rmgui__replay_op_names[RMGUI_CMD_COUNT] = {
    [RMGUI_CMD_STROKE_ROUNDED] = "STROKE_ROUNDED",
    [RMGUI_CMD_GLOW_ROUNDED] = "GLOW_ROUNDED",
    [RMGUI_CMD_FRAME_SHADOW] = "FRAME_SHADOW"
};
#endif
static unsigned errors;
static unsigned char direct_pixels[BYTES], replay_pixels[BYTES], actual[BYTES];
static rmgui_draw_command_t commands[4];
static rmgui_draw_resource_t resources[2];
static union { max_align_t alignment; unsigned char bytes[1024]; } payload;
static rmgui_draw_stream_t stream;
static replay_draw_t draws[4];
static rounded_state_t state;
static rmgui_replay_t replay;
static sg_image output_image;
static sg_view attachment;
static sg_pipeline replace_pipeline;
static sg_buffer stale_corners;
#ifdef __EMSCRIPTEN__
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
#else
static EGLDisplay display;
static EGLContext context;
static EGLSurface surface;
#endif

static void logger(const char *tag, uint32_t level, uint32_t item,
    const char *message, uint32_t line, const char *file, void *data)
{
    (void)data;
    if (level <= 1) ++errors;
    fprintf(stderr, "%s %u %u %s %s:%u\n", tag, (unsigned)level, (unsigned)item,
        message ? message : "", file ? file : "", (unsigned)line);
}

static void context_open(void)
{
#ifdef __EMSCRIPTEN__
    EmscriptenWebGLContextAttributes attributes;
    emscripten_webgl_init_context_attributes(&attributes);
    attributes.majorVersion = 2; attributes.minorVersion = 0;
    attributes.alpha = EM_TRUE; attributes.depth = EM_FALSE;
    attributes.stencil = EM_FALSE; attributes.antialias = EM_FALSE;
    context = emscripten_webgl_create_context("#canvas", &attributes);
    CHECK(context > 0);
    CHECK(emscripten_webgl_make_context_current(context) == EMSCRIPTEN_RESULT_SUCCESS);
#else
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    CHECK(platform != NULL);
    display = platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    EGLint major, minor;
    CHECK(display != EGL_NO_DISPLAY && eglInitialize(display, &major, &minor));
    EGLint config_attributes[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE,
#if defined(SOKOL_GLES3)
        EGL_OPENGL_ES3_BIT,
#else
        EGL_OPENGL_BIT,
#endif
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE};
    EGLint context_attributes[] = {
#if defined(SOKOL_GLES3)
        EGL_CONTEXT_CLIENT_VERSION, 3,
#else
        EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5,
        EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
#endif
        EGL_NONE};
    EGLint surface_attributes[] = {EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE};
    EGLConfig config;
    EGLint count;
#if defined(SOKOL_GLES3)
    EGLenum api = EGL_OPENGL_ES_API;
#else
    EGLenum api = EGL_OPENGL_API;
#endif
    CHECK(eglBindAPI(api));
    CHECK(eglChooseConfig(display, config_attributes, &config, 1, &count) && count == 1);
    context = eglCreateContext(display, config, EGL_NO_CONTEXT, context_attributes);
    CHECK(context != EGL_NO_CONTEXT);
    surface = eglCreatePbufferSurface(display, config, surface_attributes);
    CHECK(surface != EGL_NO_SURFACE && eglMakeCurrent(display, surface, surface, context));
#endif
    printf("GL version=%s\nGL renderer=%s\n", (const char *)glGetString(GL_VERSION),
        (const char *)glGetString(GL_RENDERER));
}

static rmgui_target_t record_reset(void)
{
    stream = (rmgui_draw_stream_t){.commands = commands, .command_capacity = 4,
        .resources = resources, .resource_capacity = 2,
        .payload = payload.bytes, .payload_capacity = sizeof payload.bytes};
    return rmgui_target_record(&stream, W, H);
}

static uint32_t glow_alpha_reference(uint32_t b, uint32_t d, uint32_t alpha)
{
    uint64_t denominator = (uint64_t)b * b * b;
    uint64_t numerator = (uint64_t)(b - d) * (b - d) * (b + 2 * d) * alpha;
    return (uint32_t)((numerator + denominator / 2) / denominator);
}

static uint32_t glow_alpha_model(uint32_t b, uint32_t d, uint32_t alpha)
{
    if (((b | d) & 63u) == 0u && b <= 16384 && alpha <= 255) {
        uint32_t rb = b >> 6, rd = d >> 6;
        uint32_t denominator = rb * rb * rb;
        uint32_t delta = rb - rd;
        uint32_t numerator = delta * delta * (rb + 2 * rd) * alpha;
        return (numerator + denominator / 2) / denominator;
    }
    return glow_alpha_reference(b, d, alpha);
}

static void glow_alpha_regression(void)
{
    for (uint32_t b = 1; b <= 256; ++b)
        for (uint32_t d = 0; d < b; ++d)
            for (uint32_t alpha = 0; alpha <= 255; ++alpha)
                CHECK(glow_alpha_model(b * 64, d * 64, alpha) ==
                    glow_alpha_reference(b * 64, d * 64, alpha));
    static const uint32_t bounds[] = {1, 63, 64, 65, 16320, 16383, 16384, 16385, 16448};
    for (size_t i = 0; i < sizeof bounds / sizeof bounds[0]; ++i) {
        uint32_t b = bounds[i];
        int distances[] = {0, 1, 63, 64, 65, (int)b / 2 - 1, (int)b / 2,
            (int)b / 2 + 1, (int)b - 65, (int)b - 64, (int)b - 1};
        for (size_t j = 0; j < sizeof distances / sizeof distances[0]; ++j) {
            if (distances[j] < 0 || (uint32_t)distances[j] >= b) continue;
            uint32_t d = (uint32_t)distances[j];
            for (uint32_t alpha = 0; alpha <= 255; ++alpha)
                CHECK(glow_alpha_model(b, d, alpha) == glow_alpha_reference(b, d, alpha));
        }
    }
    puts("PASS glow alpha: exhaustive reduced b=1..256 d=0..b-1 alpha=0..255; fallback boundaries");
}

static void paint(rmgui_target_t *target, unsigned op, int index, int variant)
{
    rmgui_rect_t rect = {13 + 5 * index, 12 + 3 * index, 45, 43};
    if (variant == 4) rect = (rmgui_rect_t){-7, -3, 52, 49};
    rmgui_rect_t clip = variant & 1 ? (rmgui_rect_t){0, 0, W, H} :
        (rmgui_rect_t){17, 19, 39, 35};
    if (variant == 7) clip = (rmgui_rect_t){17, 19, 39, 35};
    rmgui_corner_radii_t radii = {11, -1, 18, 80};
    if (variant == 6) {
        rect = (rmgui_rect_t){-16320, 4, 32767, 32767};
        radii = (rmgui_corner_radii_t){16383, 16383, 16383, 16383};
    }
    if (variant >= 8) {
        rect = (rmgui_rect_t){64 + index, 31 + 3 * index, 13, 17};
        clip = (rmgui_rect_t){0, 0, W, H};
        radii = (rmgui_corner_radii_t){3, 3, 3, 3};
    }
    rmgui_color_t color = index ? (rmgui_color_t){31, 193, 87, 149} :
        (rmgui_color_t){213, 47, 113, 191};
    if (variant == 5) color.a = 255;
    if (variant == 8 || variant == 9) color.a = 255;
    if (variant == 10) color.a = 1;
    if (variant == 11) color.a = 128;
    rmgui_draw_mode_t mode = variant == 2 ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
    int blur = variant == 3 ? 64 : variant == 5 ? 1 : 9;
    if (variant >= 8) blur = (const int[]){63, 64, 1, 2}[variant - 8];
    if (op == RMGUI_CMD_STROKE_ROUNDED) {
        int width = variant == 3 ? 21 * 65536 : variant == 5 ? 1 : 98305;
        CHECK(rmgui_draw_stroke_rounded_to(target, clip, rect, radii, width, color, mode) == 0);
    } else if (op == RMGUI_CMD_GLOW_ROUNDED)
        CHECK(rmgui_draw_glow_rounded_to(target, clip, rect, radii, blur, color, mode) == 0);
    else rmgui_draw_frame_shadow_to(target, rect, clip,
        variant == 6 ? 16383 : variant == 2 ? 0 : 13,
        variant == 5 || variant == 7 ? 0 : blur, color);
}

static void encode_stream(void)
{
    replay.draw_count = 0;
    replay.damage = (rmgui_rect_t){0, 0, W, H};
    replay.width = W; replay.height = H;
    for (size_t i = 0; i < stream.command_count; ++i) {
        CHECK(preflight(&replay, &stream, &commands[i], NULL) == RMGUI_REPLAY_OK);
        CHECK(encode(&replay, &stream, &commands[i], NULL) == RMGUI_REPLAY_OK);
    }
}

static void render(int mutation, int source)
{
    replay_draw_t saved[4];
    memcpy(saved, draws, sizeof saved);
    size_t count = replay.draw_count;
    sg_buffer corners = replay.corners;
    sg_pipeline pipeline = state.pipelines[0];
    sg_pipeline additive = state.pipelines[1];
    if (mutation == 1) --count;
    if (mutation == 2) { replay_draw_t temp = draws[0]; draws[0] = draws[1]; draws[1] = temp; }
    if (mutation == 3) ++draws[0].clip.x;
    if (mutation == 4) draws[0].vertex.color[3] = 37;
    if (mutation == 5) for (size_t i = 0; i < count; ++i) draws[i].blend = REPLAY_ADD;
    if (mutation == 6) replay.corners = stale_corners;
    if (source) state.pipelines[0] = state.pipelines[1] = replace_pipeline;
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = attachment,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE,
            .clear_value = source ? (sg_color){0, 0, 0, 0} :
                (sg_color){23.0f / 255, 53.0f / 255, 97.0f / 255, 1}}});
    consume(&replay, 0, count, W, H);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    unsigned char pixels[BYTES];
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    for (int y = 0; y < H; ++y)
        memcpy(actual + y * W * 4, pixels + (H - 1 - y) * W * 4, W * 4);
    CHECK(glGetError() == GL_NO_ERROR);
    sg_end_pass(); sg_commit();
    memcpy(draws, saved, sizeof saved);
    replay.corners = corners; state.pipelines[0] = pipeline;
    state.pipelines[1] = additive;
}

static unsigned compare(const unsigned char *expected, unsigned tolerance,
    double *mean)
{
    unsigned maximum = 0;
    unsigned long sum = 0;
    for (size_t i = 0; i < BYTES; ++i) {
        unsigned delta = (unsigned)abs((int)actual[i] - expected[i]);
        if (delta > maximum) maximum = delta;
        sum += delta;
    }
    *mean = (double)sum / BYTES;
    return maximum > tolerance ? maximum : 0;
}

static void fixture(unsigned op, int variant, int negative)
{
    for (size_t i = 0; i < BYTES; i += 4) {
        direct_pixels[i] = 23; direct_pixels[i + 1] = 53;
        direct_pixels[i + 2] = 97; direct_pixels[i + 3] = 255;
    }
    memcpy(replay_pixels, direct_pixels, BYTES);
    rmgui_fb_t direct = {W, H, direct_pixels}, oracle = {W, H, replay_pixels};
    rmgui_target_t cpu = rmgui_target_cpu(&direct), record = record_reset();
    for (int i = 0; i < 2; ++i) { paint(&cpu, op, i, variant); paint(&record, op, i, variant); }
    CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    encode_stream();
    CHECK(rmgui_target_submit(&stream, &oracle, NULL, 0) == RMGUI_TARGET_OK);
    CHECK(memcmp(direct_pixels, replay_pixels, BYTES) == 0);
    render(0, 0);
    double mean;
    tolerance_t tolerance = tolerances[op == RMGUI_CMD_FRAME_SHADOW &&
        (variant == 5 || variant == 7) ? TOL_FRAME_SOLID : op];
    unsigned bad = compare(replay_pixels, tolerance.maximum, &mean);
    if (mean > tolerance.mean) bad = 1;
    unsigned maximum = 0;
    for (size_t i = 0; i < BYTES; ++i) {
        unsigned d = (unsigned)abs((int)actual[i] - replay_pixels[i]);
        if (d > maximum) maximum = d;
    }
    printf("%s %s variant=%d max=%u mean=%.9f direct=replay exact\n",
        bad ? "FAIL" : "PASS", rmgui__replay_op_names[op], variant, maximum, mean);
    CHECK(bad == 0);
    if (negative) for (int mutation = 1; mutation <= 6; ++mutation) {
        render(mutation, 0);
        CHECK(compare(replay_pixels, tolerance.maximum, &mean) != 0 ||
            mean > tolerance.mean);
        printf("PASS negative %s %s\n", rmgui__replay_op_names[op],
            (const char *const[]){"", "drop", "order", "clip+1px", "payload-alpha", "blend", "stale-corners-resource"}[mutation]);
    }
#ifdef RMGUI_FX_INTEGRATED
    record = record_reset();
    for (int i = 0; i < 2; ++i) paint(&record, op, i, variant);
    CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    CHECK(rmgui_replay_prepare(integrated, &stream,
        &(rmgui_replay_prepare_desc_t){.width = W, .height = H}) == RMGUI_REPLAY_OK);
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = attachment,
        .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE,
            .clear_value = {23.0f / 255, 53.0f / 255, 97.0f / 255, 1}}});
    CHECK(rmgui_replay_consume(integrated) == RMGUI_REPLAY_OK);
    unsigned char pixels[BYTES];
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    for (int y = 0; y < H; ++y)
        memcpy(actual + y * W * 4, pixels + (H - 1 - y) * W * 4, W * 4);
    CHECK(glGetError() == GL_NO_ERROR);
    sg_end_pass(); sg_commit();
    CHECK(compare(replay_pixels, tolerance.maximum, &mean) == 0);
    CHECK(mean <= tolerance.mean);
    printf("PASS integrated %s variant=%d mean=%.9f\n", rmgui__replay_op_names[op], variant, mean);
#endif
}

static void source_fixture(unsigned op, int variant)
{
    memset(direct_pixels, 0, BYTES); memset(replay_pixels, 0, BYTES);
    rmgui_fb_t direct = {W, H, direct_pixels}, oracle = {W, H, replay_pixels};
    rmgui_target_t cpu = rmgui_target_cpu(&direct), record = record_reset();
    paint(&cpu, op, 0, variant); paint(&record, op, 0, variant);
    CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    encode_stream();
    CHECK(rmgui_target_submit(&stream, &oracle, NULL, 0) == RMGUI_TARGET_OK);
    CHECK(memcmp(direct_pixels, replay_pixels, BYTES) == 0);
    /* The shader's unblended alpha is the CPU coverage byte, not a float tolerance. */
    render(0, 1);
    unsigned char color[3] = {213, 47, 113};
    for (size_t i = 0; i < BYTES; i += 4) {
        CHECK(actual[i + 3] == replay_pixels[i + 3]);
        for (int c = 0; c < 3; ++c)
            CHECK(actual[i + (size_t)c] == (actual[i + 3] ? color[c] : 0));
    }
    printf("PASS %s source variant=%d max=0 mean=0\n", rmgui__replay_op_names[op], variant);
}

int main(void)
{
    glow_alpha_regression();
    context_open();
    sg_setup(&(sg_desc){.environment = {.defaults = {.color_format = SG_PIXELFORMAT_RGBA8,
        .depth_format = SG_PIXELFORMAT_NONE, .sample_count = 1}}, .logger.func = logger});
    CHECK(sg_isvalid());
#ifdef RMGUI_FX_INTEGRATED
    CHECK(rmgui_replay_create(&integrated, &(rmgui_replay_desc_t){
        .instances = 16, .resources = 4, .upload_bytes = 65536,
        .atlas_width = 64, .atlas_height = 64, .glyphs = 4,
        .resource_width = 128, .resource_height = 128}) == RMGUI_REPLAY_OK);
#endif
    replay.desc.instances = 4; replay.draws = draws;
    replay.family_state[RMGUI_CMD_STROKE_ROUNDED] = &state;
    replay.y_sign = sg_query_features().origin_top_left ? -1.0f : 1.0f;
    CHECK(create(&replay, &state) == RMGUI_REPLAY_OK);
    static const float corners[] = {0,0, 1,0, 0,1, 0,1, 1,0, 1,1};
    static const float stale[] = {0,0, 0.5f,0, 0,1, 0,1, 0.5f,0, 0.5f,1};
    replay.corners = sg_make_buffer(&(sg_buffer_desc){.data = {corners, sizeof corners}});
    stale_corners = sg_make_buffer(&(sg_buffer_desc){.data = {stale, sizeof stale}});
    sg_pipeline_desc pd = {.shader = state.shader,
        .layout = {.buffers[0].stride = 2 * (int)sizeof(float), .attrs[0].format = SG_VERTEXFORMAT_FLOAT2},
        .depth.pixel_format = SG_PIXELFORMAT_NONE, .sample_count = 1,
        .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8};
    replace_pipeline = sg_make_pipeline(&pd);
    output_image = sg_make_image(&(sg_image_desc){.width = W, .height = H,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .sample_count = 1, .usage.color_attachment = true});
    attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = output_image});
    CHECK(sg_query_view_state(attachment) == SG_RESOURCESTATE_VALID);
    for (unsigned op = RMGUI_CMD_STROKE_ROUNDED; op <= RMGUI_CMD_FRAME_SHADOW; ++op)
        for (int variant = 0; variant < 7; ++variant) source_fixture(op, variant);
    source_fixture(RMGUI_CMD_FRAME_SHADOW, 7);
    for (unsigned op = RMGUI_CMD_GLOW_ROUNDED; op <= RMGUI_CMD_FRAME_SHADOW; ++op)
        for (int variant = 8; variant <= 11; ++variant) {
            source_fixture(op, variant);
            fixture(op, variant, 0);
        }
    for (unsigned op = RMGUI_CMD_STROKE_ROUNDED; op <= RMGUI_CMD_FRAME_SHADOW; ++op) {
        for (int variant = 0; variant < 7; ++variant)
            fixture(op, variant, variant == 0);
        if (op == RMGUI_CMD_FRAME_SHADOW) fixture(op, 7, 1);
        rmgui_draw_command_t invalid = {.op = (uint16_t)op, .rect = {32768, 0, 1, 1}};
        CHECK(preflight(&replay, &stream, &invalid, NULL) == RMGUI_REPLAY_REFUSED);
        CHECK(replay.refused_operation == rmgui__replay_op_names[op]);
        rmgui_target_t target = record_reset();
        paint(&target, op, 0, 0);
        CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
        replay.desc.instances = 0; replay.draw_count = 0;
        invalid = commands[0];
        CHECK(encode(&replay, &stream, &invalid, NULL) == RMGUI_REPLAY_STORAGE_EXHAUSTED);
        CHECK(replay.draw_count == 0);
        replay.desc.instances = 4;
        rmgui_target_discard(&stream);
    }
    CHECK(errors == 0);
#ifdef RMGUI_FX_INTEGRATED
    rmgui_replay_release(integrated);
#endif
    sg_destroy_view(attachment); sg_destroy_image(output_image);
    sg_destroy_buffer(stale_corners); sg_destroy_buffer(replay.corners);
    sg_destroy_pipeline(replace_pipeline); release(&replay, &state);
    sg_shutdown();
#ifdef __EMSCRIPTEN__
    emscripten_webgl_destroy_context(context);
#else
    CHECK(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    CHECK(eglDestroySurface(display, surface)); CHECK(eglDestroyContext(display, context));
    CHECK(eglTerminate(display));
#endif
    puts("PASS gpu-replay-fx-rounded: exact source; solid frame <=1 LSB; AA max<=2 mean<=0.25; 24 negative controls");
    return 0;
}
