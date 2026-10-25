#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_IMPL
#define SOKOL_TRACE_HOOKS
#include "gpu_replay_internal.h"
#include "gpu_replay_fx_destread.h"
#include "rmgui_showcase_internal.h"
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

#define WIDTH 1180
#define HEIGHT 760
#define PIXEL_BYTES ((size_t)WIDTH * HEIGHT * 4)
#define COMMAND_CAPACITY 65536u
#define PAYLOAD_CAPACITY (16u * 1024u * 1024u)
#define RESOURCE_CAPACITY 4096u
#define ARENA_CAPACITY (24u * 1024u * 1024u)
#define SCRATCH_CAPACITY (16u * 1024u * 1024u)
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL showcase %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

#include "gpu_replay_tolerances.h"
static const char *const pages[] = {"BUTTON", "TEXT_FIELD", "TEXT"};
static const char *const controls[] = {"none", "dropped-command", "swapped-order",
    "clip-shift-1px", "corrupt-glyph", "wrong-blend", "stale-slot"};
enum { NORMAL, DROP, SWAP, CLIP, GLYPH, BLEND, STALE, CONTROL_COUNT };
typedef struct { unsigned char *bytes; size_t used; } arena_t;
typedef struct {
    size_t commands, resources, glyphs, instances, uploads;
    int width, height, aa;
} bounds_t;
static const char *active_page;
static const char *active_mode;
static unsigned failures, log_errors;
#ifdef REPLAY_WRAP_ALLOC
static int allocation_guard;
#endif
static size_t traced_draws, traced_states, traced_passes, traced_upload_copies;
#ifdef __EMSCRIPTEN__
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
#else
static EGLDisplay display = EGL_NO_DISPLAY;
static EGLContext context = EGL_NO_CONTEXT;
static EGLSurface pbuffer = EGL_NO_SURFACE;
#endif
#ifdef REPLAY_WRAP_ALLOC
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void *__wrap_malloc(size_t size)
{
    CHECK(!allocation_guard);
    return __real_malloc(size);
}
void *__wrap_calloc(size_t count, size_t size)
{
    CHECK(!allocation_guard);
    return __real_calloc(count, size);
}
void *__wrap_realloc(void *pointer, size_t size)
{
    CHECK(!allocation_guard);
    return __real_realloc(pointer, size);
}
#endif

static void set_allocation_guard(int enabled)
{
#ifdef REPLAY_WRAP_ALLOC
    allocation_guard=enabled;
#else
    (void)enabled;
#endif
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

static void *arena_copy(arena_t *arena, const void *source, size_t bytes)
{
    const size_t alignment = _Alignof(max_align_t);
    size_t offset = (arena->used + alignment - 1) & ~(alignment - 1);
    CHECK(offset <= ARENA_CAPACITY && bytes <= ARENA_CAPACITY - offset);
    void *out = arena->bytes + offset;
    if (bytes != 0) memcpy(out, source, bytes);
    arena->used = offset + bytes;
    return out;
}

static rmgui_draw_stream_t *clone_stream(arena_t *arena,
    const rmgui_draw_stream_t *source, unsigned depth)
{
    CHECK(depth < RMGUI_TARGET_LAYER_DEPTH_MAX && source->phase == 1);
    rmgui_draw_stream_t *out = arena_copy(arena, source, sizeof *source);
    out->commands = arena_copy(arena, source->commands,
        source->command_count * sizeof *source->commands);
    out->command_capacity = source->command_count;
    out->payload = arena_copy(arena, source->payload, source->payload_bytes);
    out->payload_capacity = source->payload_bytes;
    out->resources = arena_copy(arena, source->resources,
        source->resource_count * sizeof *source->resources);
    out->resource_capacity = source->resource_count;
    for (size_t i = 0; i < source->resource_count; ++i) {
        rmgui_draw_resource_t *r = &out->resources[i];
        if (r->kind == RMGUI_RESOURCE_SUBSTREAM) {
            r->borrowed = clone_stream(arena, r->borrowed, depth + 1);
        } else if (r->kind == RMGUI_RESOURCE_PINNED_RGBA) {
            rmgui_fb_t *fb = arena_copy(arena, r->borrowed, sizeof *fb);
            fb->pixels = arena_copy(arena, fb->pixels, r->bytes);
            r->identity = (uint64_t)(uintptr_t)fb->pixels;
            r->borrowed = fb;
        } else if (r->kind == RMGUI_RESOURCE_PINNED_MASK) {
            rmgui_mask_t *mask = arena_copy(arena, r->borrowed, sizeof *mask);
            mask->coverage = arena_copy(arena, mask->coverage, r->bytes);
            r->identity = (uint64_t)(uintptr_t)mask->coverage;
            r->borrowed = mask;
        } else {
            CHECK(r->kind == RMGUI_RESOURCE_SNAPSHOT_RGBA || r->kind == RMGUI_RESOURCE_GLYPH);
        }
    }
    return out;
}

static size_t upload_size(int width, int height, int channels)
{
    return (((size_t)width * (size_t)channels + 255) & ~(size_t)255) * (size_t)height + 256;
}

static int glyph_overdraw(const rmgui_draw_stream_t *s, size_t at)
{
    const rmgui_draw_command_t *a=&s->commands[at];
    if (a->op!=RMGUI_CMD_GLYPH) return 0;
    const rmgui_draw_resource_t *ra=&s->resources[a->resource];
    for (size_t i=0;i<at;++i) {
        const rmgui_draw_command_t *b=&s->commands[i];
        if (b->op!=RMGUI_CMD_GLYPH) continue;
        const rmgui_draw_resource_t *rb=&s->resources[b->resource];
        rmgui_rect_t overlap=rmgui_rect_intersect(a->rect,b->rect);
        overlap=rmgui_rect_intersect(overlap,a->clip);
        overlap=rmgui_rect_intersect(overlap,b->clip);
        for (int y=overlap.y;y<overlap.y+overlap.h;++y)
            for (int x=overlap.x;x<overlap.x+overlap.w;++x) {
                size_t ia=(size_t)(y-a->rect.y)*(size_t)ra->width+(size_t)(x-a->rect.x);
                size_t ib=(size_t)(y-b->rect.y)*(size_t)rb->width+(size_t)(x-b->rect.x);
                if (s->payload[ra->offset+ia] && s->payload[rb->offset+ib]) {
                    printf("COVERAGE page=%s overlapping-glyph-commands=%zu,%zu pixel=%d,%d "
                        "class=AA-composition\n",active_page,i,at,x,y);
                    return 1;
                }
            }
    }
    return 0;
}

static void stream_bounds(const rmgui_draw_stream_t *stream, bounds_t *bounds, unsigned depth)
{
    CHECK(depth < RMGUI_TARGET_LAYER_DEPTH_MAX);
    bounds->commands += stream->command_count;
    bounds->resources += stream->resource_count;
    for (size_t i = 0; i < stream->resource_count; ++i) {
        const rmgui_draw_resource_t *r = &stream->resources[i];
        if (r->kind == RMGUI_RESOURCE_GLYPH) {
            ++bounds->glyphs;
            continue;
        }
        if (r->width > bounds->width) bounds->width = r->width;
        if (r->height > bounds->height) bounds->height = r->height;
        bounds->uploads += upload_size(r->width, r->height, 4);
        if (r->kind == RMGUI_RESOURCE_SUBSTREAM)
            stream_bounds(r->borrowed, bounds, depth + 1);
    }
    for (size_t i = 0; i < stream->command_count; ++i) {
        const rmgui_draw_command_t *c = &stream->commands[i];
        CHECK(c->op <= RMGUI_CMD_COMPOSITE || c->op == RMGUI_CMD_NINE_SHADE ||
            c->op == RMGUI_CMD_TILE_SHADE);
        size_t count = 1;
        if (c->op == RMGUI_CMD_ROUNDED || c->op == RMGUI_CMD_VGRAD)
            count = c->rect.h > 0 ? (size_t)c->rect.h : 1;
        else if (c->op == RMGUI_CMD_LINE) count = WIDTH + HEIGHT;
        else if (c->op == RMGUI_CMD_OUTLINE) count = 4;
        else if (c->op == RMGUI_CMD_NINE || c->op == RMGUI_CMD_NINE_SHADE) count = 9;
        else if (c->op == RMGUI_CMD_TILE || c->op == RMGUI_CMD_TILE_SHADE)
            count = (size_t)WIDTH * HEIGHT;
        if (c->op >= RMGUI_CMD_AA_DISC && c->op <= RMGUI_CMD_AA_POLYGON) bounds->aa = 1;
        if (!bounds->aa && glyph_overdraw(stream,i)) bounds->aa=1;
        bounds->instances += count;
    }
}

static int page_named(const char *name)
{
    for (int i = 0; i < rmgui_showcase_page_count(); ++i)
        if (strcmp(rmgui_showcase_page_label(i), name) == 0) return i;
    return -1;
}

static rmgui_draw_command_t *last_glyph(rmgui_draw_stream_t *stream)
{
    for (size_t i = stream->command_count; i > 0; --i)
        if (stream->commands[i - 1].op == RMGUI_CMD_GLYPH) return &stream->commands[i - 1];
    return NULL;
}

static int mutate(rmgui_draw_stream_t *stream, int control)
{
    rmgui_draw_command_t *glyph = last_glyph(stream);
    if (control == NORMAL || control == BLEND || control == STALE) return 1;
    if (control == CLIP) {
        for (size_t i = 0; i < stream->command_count; ++i) ++stream->commands[i].clip.x;
        return stream->command_count != 0;
    }
    if (glyph == NULL) return 0;
    if (control == DROP) {
        size_t index = (size_t)(glyph - stream->commands);
        memmove(glyph, glyph + 1, (stream->command_count - index - 1) * sizeof *glyph);
        --stream->command_count;
    } else if (control == SWAP) {
        rmgui_draw_command_t *background = NULL;
        for (size_t i = 0; i < stream->command_count; ++i) {
            rmgui_draw_command_t *c = &stream->commands[i];
            if (c->op == RMGUI_CMD_REPLACE && c->rect.x <= glyph->rect.x &&
                c->rect.y <= glyph->rect.y && c->rect.x + c->rect.w >= glyph->rect.x + glyph->rect.w &&
                c->rect.y + c->rect.h >= glyph->rect.y + glyph->rect.h) {
                background = c;
                break;
            }
        }
        if (background == NULL) return 0;
        rmgui_draw_command_t saved = *background;
        *background = *glyph;
        *glyph = saved;
    } else if (control == GLYPH) {
        for (size_t i = 0; i < stream->resource_count; ++i) {
            rmgui_draw_resource_t *r = &stream->resources[i];
            if (r->kind == RMGUI_RESOURCE_GLYPH)
                for (size_t j = 0; j < r->bytes; ++j) stream->payload[r->offset + j] ^= 255;
        }
    }
    return 1;
}

static int mutate_prepared(rmgui_replay_t *replay, int control)
{
    if (control == BLEND) {
        int changed = 0;
        for (size_t i = replay->root_first; i < replay->draw_count; ++i) {
            replay_draw_t *draw = &replay->draws[i];
            if (draw->blend == REPLAY_OVER) {
                draw->blend = REPLAY_REPLACE;
                changed = 1;
            }
        }
        return changed;
    }
    return 1;
}

static int stale_residency(rmgui_replay_t *replay, const rmgui_draw_stream_t *stream)
{
    for (size_t c = 0; c < stream->command_count; ++c) {
        const rmgui_draw_command_t *command = &stream->commands[c];
        if (command->op != RMGUI_CMD_GLYPH) continue;
        const rmgui_draw_resource_t *resource = &stream->resources[command->resource];
        for (size_t i = 0; i < replay->desc.glyphs; ++i) {
            rmgui__gpu_glyph_t *a = &replay->store->resident_glyphs[i];
            if (!a->occupied || a->identity != resource->identity ||
                a->glyph != resource->glyph || a->size != resource->pixel_size) continue;
            for (size_t j = 0; j < replay->desc.glyphs; ++j) {
                rmgui__gpu_glyph_t *b = &replay->store->resident_glyphs[j];
                if (!b->occupied || a->width != b->width || a->height != b->height ||
                    a->hash == b->hash) continue;
                int x = a->x, y = a->y;
                a->x = b->x; a->y = b->y;
                b->x = x; b->y = y;
                return 1;
            }
        }
    }
    return 0;
}

static int compare(const unsigned char *reference, const unsigned char *actual,
    tolerance_t limit, const char *oracle, int control)
{
    unsigned maximum[4] = {0, 0, 0, 0};
    uint64_t sum = 0;
    size_t differing = 0;
    for (int y = 0; y < HEIGHT; ++y)
        for (int x = 0; x < WIDTH; ++x) {
            size_t a = ((size_t)(HEIGHT - 1 - y) * WIDTH + (size_t)x) * 4;
            size_t b = ((size_t)y * WIDTH + (size_t)x) * 4;
            int different = 0;
            for (int c = 0; c < 4; ++c) {
                unsigned delta = (unsigned)abs((int)reference[b + (size_t)c] - actual[a + (size_t)c]);
                if (delta > maximum[c]) maximum[c] = delta;
                sum += delta;
                different |= delta != 0;
            }
            differing += (size_t)different;
        }
    double mean = (double)sum / PIXEL_BYTES;
    int equal = maximum[0] <= limit.maximum && maximum[1] <= limit.maximum &&
        maximum[2] <= limit.maximum && maximum[3] <= limit.maximum && mean <= limit.mean;
    printf("DIFF page=%s mode=%s oracle=%s control=%s max_rgba=%u,%u,%u,%u mean_absolute=%.8f "
        "differing_pixels=%zu/%d limit_max=%u limit_mean=%.3f comparison=%s\n",
        active_page, active_mode, oracle, controls[control], maximum[0], maximum[1], maximum[2], maximum[3],
        mean, differing, WIDTH * HEIGHT, limit.maximum, limit.mean, equal ? "equal" : "different");
    return equal;
}

static void run_page(rmgui_draw_stream_t *record, arena_t *cpu_arena, arena_t *gpu_arena,
    unsigned char *direct, unsigned char *cpu, unsigned char *actual, void *scratch)
{
    const rmgui_fb_t *fb = rmgui_showcase_framebuffer();
    int page = page_named(active_page);
    CHECK(page >= 0 && rmgui_showcase_select_page(page) == 0);
    CHECK(rmgui_showcase_frame() == 0);
    memset(fb->pixels, 0xa5, PIXEL_BYTES);
    CHECK(rmgui_showcase_repaint() == 0);
    memcpy(direct, fb->pixels, PIXEL_BYTES);
    memset(fb->pixels, 0xa5, PIXEL_BYTES);
    rmgui_target_t target = rmgui_target_record(record, WIDTH, HEIGHT);
    CHECK(rmgui_showcase_target_prepare(&target) == 0);
    set_allocation_guard(1);
    showcase_target_record(&target);
    CHECK(rmgui_target_finish(record) == RMGUI_TARGET_OK);
    set_allocation_guard(0);
    for (size_t i = 0; i < PIXEL_BYTES; ++i) CHECK(fb->pixels[i] == 0xa5);
    bounds_t bounds = {.width = 1, .height = 1};
    stream_bounds(record, &bounds, 0);
    CHECK(bounds.glyphs != 0);
    rmgui_replay_desc_t capacity = {.instances = bounds.instances + 16,
        .resources = bounds.resources + 1, .glyphs = bounds.glyphs + 1,
        .atlas_width = 2048, .atlas_height = 2048,
        .resource_width = bounds.width, .resource_height = bounds.height};
    capacity.upload_bytes = bounds.uploads + upload_size(2048, 2048, 1) +
        capacity.instances * sizeof(replay_vertex_t);
    size_t persistent_bytes = capacity.resources * (size_t)capacity.resource_width *
        (size_t)capacity.resource_height * 8;
    CHECK(persistent_bytes < 64u * 1024u * 1024u);
    CHECK(capacity.instances < 131072 && capacity.upload_bytes < 32u * 1024u * 1024u);
    cpu_arena->used = 0;
    rmgui_draw_stream_t *cpu_stream = clone_stream(cpu_arena, record, 0);
    memset(cpu, 0xa5, PIXEL_BYTES);
    rmgui_fb_t cpu_fb = {WIDTH, HEIGHT, cpu};
    set_allocation_guard(1);
    CHECK(rmgui_target_submit(cpu_stream, &cpu_fb, scratch, SCRATCH_CAPACITY) == RMGUI_TARGET_OK);
    set_allocation_guard(0);
    int byte_equal = memcmp(cpu, direct, PIXEL_BYTES) == 0;
    printf("CPU page=%s direct-vs-independent-record-replay=%s commands=%zu resources=%zu glyphs=%zu\n",
        active_page, byte_equal ? "byte-equal" : "DIFFERENT", bounds.commands, bounds.resources, bounds.glyphs);
    if (!byte_equal) ++failures;
    sg_setup(&(sg_desc){.environment.defaults = {.color_format = SG_PIXELFORMAT_RGBA8,
        .depth_format = SG_PIXELFORMAT_NONE, .sample_count = 1}, .logger.func = logger,
        .image_pool_size = (int)(2 * capacity.resources + 7),
        .view_pool_size = (int)(3 * capacity.resources + 9)});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw = trace_draw, .draw_ex = trace_draw_ex,
        .apply_pipeline = trace_pipeline, .begin_pass = trace_pass,
        .copy_buffer_to_image = trace_upload_copy});
    sg_image output = sg_make_image(&(sg_image_desc){.width = WIDTH, .height = HEIGHT,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .sample_count = 1, .usage.color_attachment = true});
    CHECK(sg_query_image_state(output) == SG_RESOURCESTATE_VALID);
    sg_view attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = output});
    CHECK(sg_query_view_state(attachment) == SG_RESOURCESTATE_VALID);
    memset(actual, 0xa5, PIXEL_BYTES);
    sg_image initial = sg_make_image(&(sg_image_desc){.width = WIDTH, .height = HEIGHT,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .sample_count = 1,
        .data.mip_levels[0] = {actual, PIXEL_BYTES}});
    CHECK(sg_query_image_state(initial) == SG_RESOURCESTATE_VALID);
    sg_view initial_view = sg_make_view(&(sg_view_desc){.texture.image = initial});
    CHECK(sg_query_view_state(initial_view) == SG_RESOURCESTATE_VALID);
    rmgui_replay_t *replay = NULL;
    CHECK(rmgui_replay_create(&replay, &capacity) == RMGUI_REPLAY_OK);
    printf("LIMITS page=%s size=%dx%d instances=%zu resources=%zu upload_bytes=%zu "
        "atlas=2048x2048-R8 glyphs=%zu resource_extent=%dx%d persistent_rgba_bytes=%zu "
        "image_pool=%zu view_pool=%zu\n", active_page, WIDTH, HEIGHT,
        capacity.instances, capacity.resources, capacity.upload_bytes, capacity.glyphs,
        capacity.resource_width, capacity.resource_height, persistent_bytes,
        2 * capacity.resources + 7, 3 * capacity.resources + 9);
    tolerance_t limit = tolerances[bounds.aa ? TOL_PAINTER_AA : TOL_PAINTER];
    for (int scenario = 0; scenario <= CONTROL_COUNT; ++scenario) {
        int exact = scenario == 1;
        int control = scenario <= 1 ? NORMAL : scenario - 1;
        active_mode = exact ? "EXACT" : "FAST";
        gpu_arena->used = 0;
        rmgui_draw_stream_t *gpu_stream = clone_stream(gpu_arena, record, 0);
        gpu_stream->phase = 0;
        if (!mutate(gpu_stream, control) ||
            (control == STALE && !stale_residency(replay, gpu_stream))) {
            printf("CONTROL page=%s mode=%s control=%s applicable=no\n",
                active_page, active_mode, controls[control]);
            rmgui_target_discard(gpu_stream);
            continue;
        }
        CHECK(rmgui_target_finish(gpu_stream) == RMGUI_TARGET_OK);
        size_t draw_start = traced_draws, state_start = traced_states;
        size_t pass_start = traced_passes, copy_start = traced_upload_copies;
        rmgui_replay_stats_t before = rmgui_replay_stats(replay);
        set_allocation_guard(1);
        rmgui_replay_result_t result = rmgui_replay_prepare(replay, gpu_stream,
            &(rmgui_replay_prepare_desc_t){.width = WIDTH, .height = HEIGHT,
                .initial = initial, .initial_view = initial_view, .exact_blend = exact});
        set_allocation_guard(0);
        if (result != RMGUI_REPLAY_OK) {
            fprintf(stderr, "FAIL page=%s mode=%s control=%s prepare=%d refused=%s\n", active_page,
                active_mode,
                controls[control], (int)result, rmgui_replay_refused_operation(replay) ?
                rmgui_replay_refused_operation(replay) : "-");
            ++failures;
            sg_commit();
            continue;
        }
        if (!mutate_prepared(replay, control)) {
            printf("CONTROL page=%s mode=%s control=%s applicable=no\n",
                active_page, active_mode, controls[control]);
            rmgui_replay_cancel(replay);
            sg_commit();
            continue;
        }
        sg_begin_pass(&(sg_pass){.attachments.colors[0] = attachment,
            .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
                .store_action = SG_STOREACTION_STORE,
                .clear_value = {165 / 255.0f, 165 / 255.0f, 165 / 255.0f, 165 / 255.0f}}});
        set_allocation_guard(1);
        CHECK(rmgui_replay_consume(replay) == RMGUI_REPLAY_OK);
        set_allocation_guard(0);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, actual);
        sg_end_pass();
        sg_commit();
        rmgui_replay_stats_t stats = rmgui_replay_stats(replay);
        rmgui__destread_t *root = rmgui__replay_destread_state(replay);
        int snapshot = replay->destination_hooks != NULL;
        printf("STATS page=%s mode=%s control=%s commands=%zu instances=%zu upload_bytes=%zu "
            "resources=%zu glyph_upload_bytes=%zu draws=%zu state_changes=%zu "
            "offscreen_passes=%zu root_passes=%zu root_copies=%zu upload_copies=%zu "
            "traced_draws=%zu traced_pipeline_applies=%zu exact_root=%s allocation_guard=%s\n",
            active_page, active_mode, controls[control], bounds.commands, stats.instances, stats.upload_bytes,
            stats.resources, stats.glyph_upload_bytes, stats.draws - before.draws,
            stats.state_changes - before.state_changes, traced_passes - pass_start - 1,
            snapshot ? root->passes : 0, snapshot ? root->copies : 0,
            traced_upload_copies - copy_start, traced_draws - draw_start, traced_states - state_start,
            snapshot ? "yes" : "no",
#ifdef REPLAY_WRAP_ALLOC
            "native-malloc-calloc-realloc-zero");
#else
            "unavailable-WebGL2");
#endif
        if (control == NORMAL)
            printf("AGGREGATE kind=showcase page=%s mode=%s exact_root=%s exact_status=%s "
                "draws=%zu state_changes=%zu instances=%zu upload_bytes=%zu "
                "offscreen_passes=%zu root_passes=%zu root_copies=%zu upload_copies=%zu "
                "traced_draws=%zu traced_pipeline_applies=%zu\n",
                active_page, active_mode, snapshot ? "yes" : "no",
                exact ? (snapshot ? "active" : "not-applicable") : "not-requested",
                stats.draws - before.draws, stats.state_changes - before.state_changes,
                stats.instances, stats.upload_bytes, traced_passes - pass_start - 1,
                snapshot ? root->passes : 0, snapshot ? root->copies : 0,
                traced_upload_copies - copy_start, traced_draws - draw_start, traced_states - state_start);
        int direct_equal = compare(direct, actual, limit, "direct-CPU", control);
        int record_equal = compare(cpu, actual, limit, "independent-CPU-record-replay", control);
        int passed = control == NORMAL ? direct_equal && record_equal : !direct_equal && !record_equal;
        printf("%s page=%s mode=%s control=%s applicable=yes\n",
            passed ? "PASS" : "FAIL", active_page, active_mode, controls[control]);
        if (!passed) ++failures;
    }
    rmgui_replay_release(replay);
    sg_destroy_view(initial_view);
    sg_destroy_image(initial);
    sg_destroy_view(attachment);
    sg_destroy_image(output);
    CHECK(glGetError() == GL_NO_ERROR);
    sg_shutdown();
    rmgui_target_discard(record);
}

int main(void)
{
    rmgui_draw_stream_t record = {0};
    record.commands = malloc(COMMAND_CAPACITY * sizeof *record.commands);
    record.command_capacity = COMMAND_CAPACITY;
    record.payload = malloc(PAYLOAD_CAPACITY);
    record.payload_capacity = PAYLOAD_CAPACITY;
    record.resources = calloc(RESOURCE_CAPACITY, sizeof *record.resources);
    record.resource_capacity = RESOURCE_CAPACITY;
    arena_t cpu_arena = {.bytes = malloc(ARENA_CAPACITY)};
    arena_t gpu_arena = {.bytes = malloc(ARENA_CAPACITY)};
    void *scratch = malloc(SCRATCH_CAPACITY);
    unsigned char *direct = malloc(PIXEL_BYTES), *cpu = malloc(PIXEL_BYTES), *actual = malloc(PIXEL_BYTES);
    CHECK(record.commands && record.payload && record.resources && cpu_arena.bytes && gpu_arena.bytes &&
        scratch && direct && cpu && actual);
    CHECK(context_open());
    CHECK(rmgui_showcase_init(WIDTH, HEIGHT, 100) == 0);
    CHECK(rmgui_showcase_select_scheme("default") == 0);
    CHECK(rmgui_showcase_select_skin("none") == 0);
    printf("MANIFEST driver=tests/gpu_replay_showcase.c pages=BUTTON,TEXT_FIELD,TEXT "
        "cases=3 size=1180x760 skin=none scheme=default oracles=direct-CPU,independent-CPU-record-replay\n");
    for (size_t i = 0; i < sizeof pages / sizeof *pages; ++i) {
        active_page = pages[i];
        run_page(&record, &cpu_arena, &gpu_arena, direct, cpu, actual, scratch);
    }
    rmgui_showcase_shutdown();
    context_close();
    free(actual); free(cpu); free(direct); free(scratch);
    free(gpu_arena.bytes); free(cpu_arena.bytes);
    free(record.resources); free(record.payload); free(record.commands);
    if (log_errors != 0) ++failures;
    printf("gpu-replay-showcase: pages=3 failed=%u sokol_errors=%u\n", failures, log_errors);
    return failures ? 1 : 0;
}
