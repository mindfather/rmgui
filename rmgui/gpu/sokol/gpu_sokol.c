#include "gpu_sokol.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef RMGUI_GPU_SHADER_HEADER
#define RMGUI_GPU_SHADER_HEADER "gpu_sokol_glsl430_300es.h"
#endif
#ifndef RMGUI_GPU_SHADER_DESC
#define RMGUI_GPU_SHADER_DESC rmgui_gpu430_quad_shader_desc
#endif
#include RMGUI_GPU_SHADER_HEADER

struct rmgui_gpu {
    sg_shader shader;
    sg_pipeline pipelines[2];
    sg_sampler samplers[2];
    sg_buffer vertices;
    rmgui_gpu_frame_t frame;
    int active;
    int align_rows;
    int origin_top_left;
};

struct rmgui_gpu_surface {
    rmgui_gpu_t *owner;
    sg_image image;
    sg_view view;
    sg_buffer staging;
    int width, height;
    int written;
    uint32_t write_frame;
};

static int outside_pass(void)
{
    return sg_isvalid() && sg_query_pass_state() == SG_PASSSTATE_NONE;
}

static int compositor_valid(const rmgui_gpu_t *g)
{
    return sg_query_shader_state(g->shader) == SG_RESOURCESTATE_VALID &&
           sg_query_pipeline_state(g->pipelines[0]) == SG_RESOURCESTATE_VALID &&
           sg_query_pipeline_state(g->pipelines[1]) == SG_RESOURCESTATE_VALID &&
           sg_query_sampler_state(g->samplers[0]) == SG_RESOURCESTATE_VALID &&
           sg_query_sampler_state(g->samplers[1]) == SG_RESOURCESTATE_VALID &&
           sg_query_buffer_state(g->vertices) == SG_RESOURCESTATE_VALID;
}

void rmgui_gpu_destroy(rmgui_gpu_t *g)
{
    if (!g) return;
    if (sg_isvalid()) {
        if (g->vertices.id) sg_destroy_buffer(g->vertices);
        for (int i = 0; i < 2; ++i) {
            if (g->samplers[i].id) sg_destroy_sampler(g->samplers[i]);
            if (g->pipelines[i].id) sg_destroy_pipeline(g->pipelines[i]);
        }
        if (g->shader.id) sg_destroy_shader(g->shader);
    }
    free(g);
}

rmgui_gpu_result_t rmgui_gpu_create(rmgui_gpu_t **out, const rmgui_gpu_desc_t *d)
{
    static const float corners[] = { 0, 0, 1, 0, 0, 1, 0, 1, 1, 0, 1, 1 };
    if (!out || !d || d->sample_count <= 0 ||
        d->color_format <= SG_PIXELFORMAT_NONE ||
        d->color_format >= _SG_PIXELFORMAT_NUM ||
        d->depth_format < SG_PIXELFORMAT_NONE ||
        d->depth_format >= _SG_PIXELFORMAT_NUM)
        return RMGUI_GPU_E_ARGS;
    if (!outside_pass()) return RMGUI_GPU_E_STATE;
    sg_backend backend = sg_query_backend();
    sg_pixelformat_info fmt = sg_query_pixelformat(d->color_format);
    sg_pixelformat_info rgba = sg_query_pixelformat(SG_PIXELFORMAT_RGBA8);
    if (!fmt.render || !fmt.blend || !rgba.sample || !rgba.filter ||
        (d->sample_count > 1 && !fmt.msaa) ||
        (d->depth_format != SG_PIXELFORMAT_NONE &&
         !sg_query_pixelformat(d->depth_format).depth))
        return RMGUI_GPU_E_BACKEND;
    const sg_shader_desc *shader = RMGUI_GPU_SHADER_DESC(backend);
    if (!shader) return RMGUI_GPU_E_BACKEND;
    rmgui_gpu_t *g = calloc(1, sizeof(*g));
    if (!g) return RMGUI_GPU_E_BACKEND;
    sg_features features = sg_query_features();
    g->align_rows = !features.copy_buffer_to_image_relaxed_bytes_per_row;
    g->origin_top_left = features.origin_top_left;
    g->shader = sg_make_shader(shader);
    if (sg_query_shader_state(g->shader) != SG_RESOURCESTATE_VALID) goto fail;
    g->vertices = sg_make_buffer(&(sg_buffer_desc){
        .data = { corners, sizeof(corners) },
        .label = "rmgui-gpu-corners"
    });
    if (sg_query_buffer_state(g->vertices) != SG_RESOURCESTATE_VALID) goto fail;
    for (int i = 0; i < 2; ++i) {
        g->samplers[i] = sg_make_sampler(&(sg_sampler_desc){
            .min_filter = i ? SG_FILTER_LINEAR : SG_FILTER_NEAREST,
            .mag_filter = i ? SG_FILTER_LINEAR : SG_FILTER_NEAREST,
            .wrap_u = SG_WRAP_CLAMP_TO_EDGE,
            .wrap_v = SG_WRAP_CLAMP_TO_EDGE,
            .label = "rmgui-gpu-sampler"
        });
        if (sg_query_sampler_state(g->samplers[i]) != SG_RESOURCESTATE_VALID)
            goto fail;
        sg_pipeline_desc pipeline = {
            .shader = g->shader,
            .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2,
            .depth.pixel_format = d->depth_format,
            .sample_count = d->sample_count,
            .colors[0] = {
                .pixel_format = d->color_format,
                .blend = {
                    .enabled = true,
                    .src_factor_rgb = i ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_SRC_ALPHA,
                    .dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                    .src_factor_alpha = SG_BLENDFACTOR_ONE,
                    .dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA
                }
            },
            .label = "rmgui-gpu-quad"
        };
        g->pipelines[i] = sg_make_pipeline(&pipeline);
        if (sg_query_pipeline_state(g->pipelines[i]) != SG_RESOURCESTATE_VALID)
            goto fail;
    }
    *out = g;
    return RMGUI_GPU_OK;
fail:
    rmgui_gpu_destroy(g);
    return RMGUI_GPU_E_BACKEND;
}

void rmgui_gpu_surface_destroy(rmgui_gpu_surface_t *s)
{
    if (!s) return;
    if (sg_isvalid()) {
        if (s->view.id) sg_destroy_view(s->view);
        if (s->image.id) sg_destroy_image(s->image);
        if (s->staging.id) sg_destroy_buffer(s->staging);
    }
    free(s);
}

static size_t row_pitch(int width, int align_rows)
{
    size_t bytes = (size_t)width * 4;
    return align_rows ? (bytes + 255) & ~(size_t)255 : bytes;
}

rmgui_gpu_result_t rmgui_gpu_surface_create(rmgui_gpu_t *g,
                                            rmgui_gpu_surface_t **out,
                                            int w, int h)
{
    if (!g || !out || w <= 0 || h <= 0) return RMGUI_GPU_E_ARGS;
    if (!outside_pass()) return RMGUI_GPU_E_STATE;
    if (!compositor_valid(g)) return RMGUI_GPU_E_BACKEND;
    int limit = sg_query_limits().max_image_size_2d;
    if (w > limit || h > limit) return RMGUI_GPU_E_LIMIT;
    size_t pitch = row_pitch(w, g->align_rows);
    if (pitch > INT_MAX || (size_t)h > (size_t)INT_MAX / pitch)
        return RMGUI_GPU_E_LIMIT;
    rmgui_gpu_surface_t *s = calloc(1, sizeof(*s));
    if (!s) return RMGUI_GPU_E_BACKEND;
    s->owner = g;
    s->width = w;
    s->height = h;
    s->image = sg_make_image(&(sg_image_desc){
        .width = w, .height = h,
        .pixel_format = SG_PIXELFORMAT_RGBA8,
        .usage.copy_dst = true,
        .label = "rmgui-gpu-surface"
    });
    if (sg_query_image_state(s->image) != SG_RESOURCESTATE_VALID) goto fail;
    s->view = sg_make_view(&(sg_view_desc){
        .texture.image = s->image,
        .label = "rmgui-gpu-surface-view"
    });
    if (sg_query_view_state(s->view) != SG_RESOURCESTATE_VALID) goto fail;
    s->staging = sg_make_buffer(&(sg_buffer_desc){
        .size = pitch * (size_t)h,
        .usage = { .staging_buffer = true, .write_transient = true, .copy_src = true },
        .label = "rmgui-gpu-staging"
    });
    if (sg_query_buffer_state(s->staging) != SG_RESOURCESTATE_VALID) goto fail;
    *out = s;
    return RMGUI_GPU_OK;
fail:
    rmgui_gpu_surface_destroy(s);
    return RMGUI_GPU_E_BACKEND;
}

enum { SURFACE_STRIPE_BYTES = 4096 };

static void write_surface_stripes(sg_buffer staging, const uint8_t *src,
                                  size_t source_pitch, size_t row_bytes,
                                  size_t pitch, size_t height)
{
    uint8_t stripe[SURFACE_STRIPE_BYTES];
    size_t stripe_rows = sizeof stripe / pitch;
    if (stripe_rows > height) stripe_rows = height;
    /* Initialize only the inter-row padding, once for all stripes. */
    if (pitch != row_bytes)
        for (size_t y = 0; y + 1 < stripe_rows; ++y)
            memset(stripe + y * pitch + row_bytes, 0, pitch - row_bytes);
    for (size_t row = 0; row < height; row += stripe_rows) {
        size_t rows = height - row;
        if (rows > stripe_rows) rows = stripe_rows;
        const uint8_t *data = src + row * source_pitch;
        if (rows > 1) {
            for (size_t y = 0; y < rows; ++y)
                memcpy(stripe + y * pitch, data + y * source_pitch, row_bytes);
            data = stripe;
        }
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data = {data, (rows - 1) * pitch + row_bytes},
            .dst = {.buffer = staging, .offset = row * pitch}
        });
    }
}

rmgui_gpu_result_t rmgui_gpu_surface_write(rmgui_gpu_surface_t *s,
                                           const rmgui_fb_t *fb,
                                           rmgui_rect_t dirty)
{
    if (!s || !fb || !fb->pixels || fb->width != s->width ||
        fb->height != s->height)
        return RMGUI_GPU_E_ARGS;
    if (!outside_pass()) return RMGUI_GPU_E_STATE;
    dirty = rmgui_rect_intersect(dirty, (rmgui_rect_t){0, 0, s->width, s->height});
    if (dirty.w <= 0 || dirty.h <= 0) return RMGUI_GPU_E_ARGS;
    if (sg_query_image_state(s->image) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(s->view) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(s->staging) != SG_RESOURCESTATE_VALID)
        return RMGUI_GPU_E_BACKEND;
    uint32_t frame = sg_query_stats().prev_frame.frame_index;
    if (s->written && s->write_frame == frame) return RMGUI_GPU_E_STATE;
    size_t source_pitch = (size_t)s->width * 4;
    size_t row_bytes = (size_t)dirty.w * 4;
    size_t pitch = row_pitch(dirty.w, s->owner->align_rows);
    const uint8_t *src = fb->pixels + (size_t)dirty.y * source_pitch + (size_t)dirty.x * 4;
    if (dirty.h == 1 || (pitch == source_pitch && dirty.w == s->width)) {
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data = {src, row_bytes * (size_t)dirty.h},
            .dst.buffer = s->staging
        });
    } else if (pitch <= SURFACE_STRIPE_BYTES / 16) {
        // A full stripe replaces at least 16 staging writes. Leave wide rows unpacked.
        write_surface_stripes(s->staging, src, source_pitch, row_bytes, pitch,
                              (size_t)dirty.h);
    } else {
        for (int y = 0; y < dirty.h; ++y) {
            sg_write_buffer_transient(&(sg_write_buffer_desc){
                .src.data = {src + (size_t)y * source_pitch, row_bytes},
                .dst = { .buffer = s->staging, .offset = (size_t)y * pitch }
            });
        }
    }
    sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
        .src = { .buffer = s->staging, .bytes_per_row = (int)pitch,
                 .bytes_per_slice = (int)(pitch * (size_t)dirty.h) },
        .dst = { .image = s->image, .x = dirty.x, .y = dirty.y },
        .size = { .width = dirty.w, .height = dirty.h, .num_slices = 1 }
    });
    s->written = 1;
    s->write_frame = frame;
    return RMGUI_GPU_OK;
}

void rmgui_gpu_begin(rmgui_gpu_t *g, const rmgui_gpu_frame_t *f)
{
    if (!g) return;
    g->active = 0;
    if (!f || f->pass_w <= 0 || f->pass_h <= 0 || !sg_isvalid() ||
        sg_query_pass_state() != SG_PASSSTATE_RENDER || !compositor_valid(g))
        return;
    g->frame = *f;
    g->active = 1;
    sg_apply_viewport(0, 0, f->pass_w, f->pass_h, true);
}

static rmgui_gpu_result_t texture_valid(const rmgui_gpu_texture_t *t)
{
    sg_resource_state state = sg_query_view_state(t->view);
    if (state == SG_RESOURCESTATE_FAILED) return RMGUI_GPU_E_BACKEND;
    if (state != SG_RESOURCESTATE_VALID ||
        sg_query_view_type(t->view) != SG_VIEWTYPE_TEXTURE)
        return RMGUI_GPU_E_VIEW;
    sg_view_desc view = sg_query_view_desc(t->view);
    state = sg_query_image_state(view.texture.image);
    if (state == SG_RESOURCESTATE_FAILED) return RMGUI_GPU_E_BACKEND;
    if (state != SG_RESOURCESTATE_VALID) return RMGUI_GPU_E_VIEW;
    sg_image_desc image = sg_query_image_desc(view.texture.image);
    if (image.type != SG_IMAGETYPE_2D || image.pixel_format != SG_PIXELFORMAT_RGBA8 ||
        image.sample_count != 1 || view.texture.mip_levels.base != 0)
        return RMGUI_GPU_E_VIEW;
    if (t->width != image.width || t->height != image.height)
        return RMGUI_GPU_E_ARGS;
    return RMGUI_GPU_OK;
}

static int exact_whole_texels(const rmgui_gpu_t *g,
                              const rmgui_gpu_texture_t *t, rmgui_rect_t dst)
{
    if (t->linear || g->frame.pass_w > (1 << 23) || g->frame.pass_h > (1 << 23) ||
        dst.w > (1 << 23) || dst.h > (1 << 23) ||
        t->width > (1 << 24) || t->height > (1 << 24) ||
        floorf(t->src.x) != t->src.x || floorf(t->src.y) != t->src.y ||
        floorf(t->src.w) != t->src.w || floorf(t->src.h) != t->src.h)
        return 0;
    return (2 * (uint64_t)dst.w - 1) * (uint64_t)t->src.w <= UINT32_MAX &&
           (2 * (uint64_t)dst.h - 1) * (uint64_t)t->src.h <= UINT32_MAX;
}

rmgui_gpu_result_t rmgui_gpu_draw_texture(rmgui_gpu_t *g,
                                          const rmgui_gpu_texture_t *t,
                                          rmgui_rect_t dst, rmgui_rect_t clip,
                                          rmgui_color_t tint)
{
    if (!g || !t || t->width <= 0 || t->height <= 0 || dst.w <= 0 || dst.h <= 0 ||
        clip.w <= 0 || clip.h <= 0 ||
        (t->alpha != RMGUI_GPU_ALPHA_STRAIGHT && t->alpha != RMGUI_GPU_ALPHA_PREMULTIPLIED) ||
        (t->linear != 0 && t->linear != 1) || (t->v_up != 0 && t->v_up != 1) ||
        !isfinite(t->src.x) || !isfinite(t->src.y) ||
        !isfinite(t->src.w) || !isfinite(t->src.h) ||
        t->src.x < 0 || t->src.y < 0 || t->src.w <= 0 || t->src.h <= 0 ||
        (double)t->src.x + t->src.w > t->width ||
        (double)t->src.y + t->src.h > t->height)
        return RMGUI_GPU_E_ARGS;
    if (!sg_isvalid() || !g->active || sg_query_pass_state() != SG_PASSSTATE_RENDER)
        return RMGUI_GPU_E_STATE;
    if (!compositor_valid(g)) return RMGUI_GPU_E_BACKEND;
    clip = rmgui_rect_intersect(clip, (rmgui_rect_t){0, 0, g->frame.pass_w, g->frame.pass_h});
    rmgui_rect_t visible = rmgui_rect_intersect(dst, clip);
    if (visible.w <= 0 || visible.h <= 0)
        return RMGUI_GPU_E_ARGS;
    rmgui_gpu_result_t result = texture_valid(t);
    if (result != RMGUI_GPU_OK) return result;
    int exact = exact_whole_texels(g, t, dst);
    struct {
        float dst[4], uv_rect[4], target[4], tint[4];
    } params = {
        .dst = {(float)dst.x, (float)dst.y, (float)dst.w, (float)dst.h},
        .uv_rect = {t->src.x / t->width, t->src.y / t->height,
                    t->src.w / t->width, t->src.h / t->height},
        .target = {(float)g->frame.pass_w, (float)g->frame.pass_h, 1.0f, 0},
        .tint = {tint.r / 255.0f, tint.g / 255.0f, tint.b / 255.0f, tint.a / 255.0f}
    };
    struct {
        float sample_dst[4], sample_src[4], sample_image[4], sample_pass[4];
    } sample_params = {
        .sample_dst = {(float)dst.x, (float)dst.y, (float)dst.w, (float)dst.h},
        .sample_src = {t->src.x, t->src.y, t->src.w, t->src.h},
        .sample_image = {(float)t->width, (float)t->height, (float)t->linear, (float)t->v_up},
        .sample_pass = {(float)g->frame.pass_h, (float)g->origin_top_left, (float)exact, 0}
    };
    if (t->v_up) {
        params.uv_rect[1] = 1.0f - params.uv_rect[1];
        params.uv_rect[3] = -params.uv_rect[3];
    }
    sg_apply_pipeline(g->pipelines[t->alpha == RMGUI_GPU_ALPHA_PREMULTIPLIED]);
    sg_apply_bindings(&(sg_bindings){
        .vertex_buffers[0] = g->vertices,
        .views[0] = t->view,
        .samplers[0] = g->samplers[t->linear]
    });
    sg_apply_uniforms(0, &(sg_range){ &params, sizeof(params) });
    sg_apply_uniforms(1, &(sg_range){ &sample_params, sizeof(sample_params) });
    if (exact) clip = visible;
    sg_apply_scissor_rect(clip.x, clip.y, clip.w, clip.h, true);
    sg_draw(0, 6, 1);
    return RMGUI_GPU_OK;
}

rmgui_gpu_result_t rmgui_gpu_draw_surface(rmgui_gpu_t *g,
                                          const rmgui_gpu_surface_t *s,
                                          rmgui_rect_t dst, rmgui_rect_t clip)
{
    if (!g || !s || s->owner != g) return RMGUI_GPU_E_ARGS;
    if (!s->written) return RMGUI_GPU_E_STATE;
    rmgui_gpu_texture_t texture = {
        .view = s->view, .width = s->width, .height = s->height,
        .src = {0, 0, (float)s->width, (float)s->height},
        .alpha = RMGUI_GPU_ALPHA_STRAIGHT
    };
    return rmgui_gpu_draw_texture(g, &texture, dst, clip,
                                   (rmgui_color_t){255, 255, 255, 255});
}

void rmgui_gpu_end(rmgui_gpu_t *g)
{
    if (g) g->active = 0;
}
