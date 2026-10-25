#include "gpu_cloud_orb.h"

#include <float.h>
#include <limits.h>
#include <stdint.h>
#include <math.h>
#include <stdlib.h>

#ifndef RMGUI_GPU_CLOUD_ORB_SHADER_HEADER
#define RMGUI_GPU_CLOUD_ORB_SHADER_HEADER "gpu_cloud_orb_glsl430_300es.h"
#endif
#ifndef RMGUI_GPU_CLOUD_ORB_SHADER_DESC
#define RMGUI_GPU_CLOUD_ORB_SHADER_DESC rmgui_gpu_cloud_orb430_orb_shader_desc
#endif
#include RMGUI_GPU_CLOUD_ORB_SHADER_HEADER

_Static_assert(sizeof(rmgui_gpu_cloud_orb_params_t) == 128,
               "cloud orb uniforms must contain exactly eight vec4 values");
_Static_assert(_Alignof(rmgui_gpu_cloud_orb_params_t) == 16,
               "cloud orb uniforms must be 16-byte aligned");

struct rmgui_gpu_cloud_orb {
    sg_shader shader;
    sg_pipeline pipeline;
    sg_buffer vertices;
    rmgui_gpu_frame_t frame;
    int active;
};

static int orb_valid(const rmgui_gpu_cloud_orb_t *g)
{
    return sg_query_shader_state(g->shader) == SG_RESOURCESTATE_VALID &&
           sg_query_pipeline_state(g->pipeline) == SG_RESOURCESTATE_VALID &&
           sg_query_buffer_state(g->vertices) == SG_RESOURCESTATE_VALID;
}

void rmgui_gpu_cloud_orb_destroy(rmgui_gpu_cloud_orb_t *g)
{
    if (!g) return;
    if (sg_isvalid()) {
        if (g->vertices.id) sg_destroy_buffer(g->vertices);
        if (g->pipeline.id) sg_destroy_pipeline(g->pipeline);
        if (g->shader.id) sg_destroy_shader(g->shader);
    }
    free(g);
}

rmgui_gpu_result_t rmgui_gpu_cloud_orb_create(rmgui_gpu_cloud_orb_t **out,
                                             const rmgui_gpu_desc_t *desc)
{
    static const float triangle[] = {-1, -1, 3, -1, -1, 3};
    if (!out || !desc || desc->sample_count <= 0 ||
        desc->color_format <= SG_PIXELFORMAT_NONE ||
        desc->color_format >= _SG_PIXELFORMAT_NUM ||
        desc->depth_format < SG_PIXELFORMAT_NONE ||
        desc->depth_format >= _SG_PIXELFORMAT_NUM)
        return RMGUI_GPU_E_ARGS;
    if (!sg_isvalid() || sg_query_pass_state() != SG_PASSSTATE_NONE)
        return RMGUI_GPU_E_STATE;
    sg_pixelformat_info fmt = sg_query_pixelformat(desc->color_format);
    if (!fmt.render || !fmt.blend || (desc->sample_count > 1 && !fmt.msaa) ||
        (desc->depth_format != SG_PIXELFORMAT_NONE &&
         !sg_query_pixelformat(desc->depth_format).depth))
        return RMGUI_GPU_E_BACKEND;
    const sg_shader_desc *shader = RMGUI_GPU_CLOUD_ORB_SHADER_DESC(sg_query_backend());
    if (!shader) return RMGUI_GPU_E_BACKEND;
    rmgui_gpu_cloud_orb_t *g = calloc(1, sizeof(*g));
    if (!g) return RMGUI_GPU_E_BACKEND;
    g->shader = sg_make_shader(shader);
    if (sg_query_shader_state(g->shader) != SG_RESOURCESTATE_VALID) goto fail;
    g->vertices = sg_make_buffer(&(sg_buffer_desc){
        .data = {triangle, sizeof(triangle)}, .label = "rmgui-gpu-cloud-orb-triangle"
    });
    if (sg_query_buffer_state(g->vertices) != SG_RESOURCESTATE_VALID) goto fail;
    g->pipeline = sg_make_pipeline(&(sg_pipeline_desc){
        .shader = g->shader,
        .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2,
        .depth = {.pixel_format = desc->depth_format, .compare = SG_COMPAREFUNC_ALWAYS},
        .sample_count = desc->sample_count,
        .colors[0] = {
            .pixel_format = desc->color_format,
            .blend = {
                .enabled = true,
                .src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA,
                .dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .src_factor_alpha = SG_BLENDFACTOR_ONE,
                .dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA
            }
        },
        .label = "rmgui-gpu-cloud-orb-linear-straight-alpha"
    });
    if (sg_query_pipeline_state(g->pipeline) != SG_RESOURCESTATE_VALID) goto fail;
    *out = g;
    return RMGUI_GPU_OK;
fail:
    rmgui_gpu_cloud_orb_destroy(g);
    return RMGUI_GPU_E_BACKEND;
}

rmgui_gpu_cloud_orb_params_t rmgui_gpu_cloud_orb_default_params(float aspect)
{
    return (rmgui_gpu_cloud_orb_params_t){
        .camera_origin = {0, 0, 5, 0},
        .camera_right = {1, 0, 0, 0.2867453858f * aspect},
        .camera_up = {0, 1, 0, 0.2867453858f},
        .camera_forward = {0, 0, -1, 0.99f},
        .light_dir = {0.5720775535f, 0.6674238125f, 0.4767312946f, 1.5f},
        .dark_color = {0, 0.2788942635f, 0, 0.025f},
        .light_color = {0.4926873293f, 0.8161742190f, 0.18f, 7.5f},
        .motion = {0, 0, 3.8f, 48}
    };
}

rmgui_gpu_result_t rmgui_gpu_cloud_orb_motion_update(
    rmgui_gpu_cloud_orb_motion_t *motion, int hovered, float dt)
{
    const double tau = 6.283185307179586476925286766559;
    if (!motion || (hovered != 0 && hovered != 1) || !isfinite(dt) || dt < 0 ||
        !isfinite(motion->phase) || motion->phase < 0 || motion->phase >= tau ||
        !isfinite(motion->activity) || motion->activity < 0 || motion->activity > 1)
        return RMGUI_GPU_E_ARGS;
    double next = hovered ? fmin(1.0, motion->activity + (double)dt * 0.5)
        : fmax(0.0, motion->activity - fmin((double)dt, 0.5) * 2.0);
    double midpoint = (motion->activity + next) * 0.5;
    double eased = midpoint * midpoint * (3.0 - 2.0 * midpoint);
    motion->phase = fmod(motion->phase + (double)dt * (0.18 + 0.72 * eased), tau);
    motion->activity = next;
    return RMGUI_GPU_OK;
}

void rmgui_gpu_cloud_orb_begin(rmgui_gpu_cloud_orb_t *g,
                              const rmgui_gpu_frame_t *frame)
{
    if (!g) return;
    g->active = 0;
    if (!frame || frame->pass_w <= 0 || frame->pass_h <= 0 || !sg_isvalid() ||
        sg_query_pass_state() != SG_PASSSTATE_RENDER || !orb_valid(g)) return;
    g->frame = *frame;
    g->active = 1;
}

static int params_valid(const rmgui_gpu_cloud_orb_params_t *p)
{
    const float *fields[] = {p->camera_origin, p->camera_right, p->camera_up,
        p->camera_forward, p->light_dir, p->dark_color, p->light_color, p->motion};
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 4; ++j)
            if (!isfinite(fields[i][j])) return 0;
    if (p->camera_right[3] <= 0 || p->camera_up[3] <= 0 ||
        p->camera_forward[3] < FLT_MIN ||
        (p->light_dir[0] == 0 && p->light_dir[1] == 0 && p->light_dir[2] == 0) ||
        p->motion[1] < 0 || p->motion[1] > 1) return 0;
    double radius = p->camera_forward[3], eye_squared = 0;
    for (int i = 0; i < 3; ++i) {
        double component = (double)p->camera_origin[i] / radius;
        if (fabs(component) > FLT_MAX) return 0;
        float eye = (float)component;
        eye_squared += (double)eye * eye;
    }
    return eye_squared <= FLT_MAX &&
        fmax(0.0, (double)p->light_color[3]) * radius <= FLT_MAX &&
        fmax(0.0, (double)p->dark_color[3]) * radius <= FLT_MAX;
}

rmgui_gpu_result_t rmgui_gpu_cloud_orb_draw(rmgui_gpu_cloud_orb_t *g,
    const rmgui_gpu_cloud_orb_params_t *params, rmgui_rect_t dst, rmgui_rect_t clip)
{
    if (!g || !params || dst.w <= 0 || dst.h <= 0 || clip.w <= 0 || clip.h <= 0 ||
        !params_valid(params)) return RMGUI_GPU_E_ARGS;
    if (!sg_isvalid() || !g->active || sg_query_pass_state() != SG_PASSSTATE_RENDER)
        return RMGUI_GPU_E_STATE;
    if (!orb_valid(g)) return RMGUI_GPU_E_BACKEND;
    int64_t right = (int64_t)dst.x + dst.w;
    int64_t bottom = (int64_t)dst.y + dst.h;
    int64_t flipped_y = (int64_t)g->frame.pass_h - bottom;
    if (right < INT_MIN || right > INT_MAX ||
        bottom < INT_MIN || bottom > INT_MAX ||
        flipped_y < INT_MIN || flipped_y > INT_MAX) return RMGUI_GPU_E_ARGS;
    int max_dimension = sg_query_limits().max_image_size_2d;
    if (dst.w > max_dimension || dst.h > max_dimension) return RMGUI_GPU_E_LIMIT;
    clip = rmgui_rect_intersect(clip, (rmgui_rect_t){0, 0, g->frame.pass_w, g->frame.pass_h});
    clip = rmgui_rect_intersect(clip, dst);
    if (clip.w <= 0 || clip.h <= 0) return RMGUI_GPU_E_ARGS;
    sg_apply_pipeline(g->pipeline);
    sg_apply_bindings(&(sg_bindings){.vertex_buffers[0] = g->vertices});
    sg_apply_uniforms(0, &(sg_range){params, sizeof(*params)});
    sg_apply_viewport(dst.x, dst.y, dst.w, dst.h, true);
    sg_apply_scissor_rect(clip.x, clip.y, clip.w, clip.h, true);
    sg_draw(0, 3, 1);
    return RMGUI_GPU_OK;
}

void rmgui_gpu_cloud_orb_end(rmgui_gpu_cloud_orb_t *g)
{
    if (g) g->active = 0;
}
