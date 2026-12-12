#include "gpu_mesh_internal.h"
#include "mesh_render.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef RMGUI_GPU_MESH_SHADER_HEADER
#define RMGUI_GPU_MESH_SHADER_HEADER "gpu_mesh_glsl430_300es.h"
#endif
#ifndef RMGUI_GPU_MESH_SHADER_DESC
#define RMGUI_GPU_MESH_SHADER_DESC rmgui_gpu_mesh430_mesh_shader_desc
#endif
#include RMGUI_GPU_MESH_SHADER_HEADER


typedef struct {
    int node, primitive;
    float depth;
} mesh_draw_t;

typedef struct {
    float world[16], normal_world[16];
    float eye[4], right[4], up[4], forward[4];
    float destination[4], target[4], projection[4], uv_translation[4];
} mesh_vertex_params_t;

typedef struct {
    float light[4], forward[4], right[4], up[4], thresholds[4];
    float bands[3][4], rim[4], material[4], outline[4], flags[4], atlas_step[4];
} mesh_fragment_params_t;

typedef struct { double position, normal_min, normal_max; } mesh_bounds_t;

typedef struct {
    mesh_vertex_params_t v;
    mesh_fragment_params_t f;
    uint8_t outline_alpha;
    int opaque_count, blend_first;
} mesh_plan_t;

struct rmgui_gpu_mesh {
    rmgui_mesh_render_model_t view;
    const rmgui_mesh_render_model_t *model;
    mesh_bounds_t bounds;
    float *depths;
    uint8_t *projected;
    /* Large models: 1 where a primitive's indices reference every vertex of
     * its range, whose depths then bound the primitive exactly. */
    uint8_t *covered;
    sg_shader shader;
    sg_pipeline pipelines[5];
    sg_pipeline surface_pipelines[2];
    sg_buffer vertices, indices;
    sg_image atlas;
    sg_view atlas_view;
    sg_sampler sampler;
    rmgui_gpu_frame_t frame;
    float (*normals)[9];
    float (*uv_translation)[2];
    mesh_draw_t *draws;
    int active, encode_output;
};

static const rmgui_mesh_material_t mesh_white = {{1, 1, 1, 1}, 0, 0, 0};

static int mesh_finite(const float *values, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        if (!isfinite(values[i])) return 0;
    return 1;
}

static float mesh_dot(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void mesh_cross(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static int mesh_normalize(float v[3])
{
    float maximum = fmaxf(fabsf(v[0]), fmaxf(fabsf(v[1]), fabsf(v[2])));
    if (!mesh_finite(v, 3) || maximum == 0) return 0;
    for (int i = 0; i < 3; ++i) v[i] /= maximum;
    float length = sqrtf(mesh_dot(v, v));
    for (int i = 0; i < 3; ++i) v[i] /= length;
    return 1;
}

static int mesh_normal_matrix(const float world[16], float out[9])
{
    if (!mesh_finite(world, 16) || world[3] != 0 || world[7] != 0 ||
        world[11] != 0 || world[15] != 1) return 0;
    mesh_cross(world + 4, world + 8, out);
    mesh_cross(world + 8, world, out + 3);
    mesh_cross(world, world + 4, out + 6);
    float determinant = mesh_dot(world, out);
    if (!isfinite(determinant) || determinant == 0 || !mesh_finite(out, 9)) return 0;
    for (int i = 0; i < 9; ++i) out[i] /= determinant;
    return mesh_finite(out, 9);
}

static const rmgui_mesh_material_t *mesh_material(const rmgui_mesh_render_model_t *m, int p)
{
    int material = m->primitives[p].material;
    return material < 0 ? &mesh_white : &m->materials[material];
}

static rmgui_gpu_result_t mesh_model_valid(const rmgui_mesh_render_model_t *m, mesh_bounds_t *bounds)
{
    if (m->node_count > INT_MAX || m->mesh_count > INT_MAX ||
        m->primitive_count > INT_MAX || m->material_count > INT_MAX ||
        m->draw_count > INT_MAX || m->index_count > INT_MAX ||
        (uint64_t)m->vertex_count * sizeof *m->vertices > SIZE_MAX ||
        (uint64_t)m->index_count * (m->large ? sizeof(uint32_t) : sizeof(uint16_t)) > SIZE_MAX ||
        (!m->large && m->vertex_count > (uint32_t)UINT16_MAX + 1u))
        return RMGUI_GPU_E_LIMIT;
    if (!m->vertex_count || !m->index_count || !m->node_count || !m->vertices ||
        !m->nodes || (m->primitive_count && !m->primitives) ||
        (m->material_count && !m->materials) ||
        !(m->large ? (const void *)m->indices32 : (const void *)m->indices16))
        return RMGUI_GPU_E_ARGS;
    *bounds=(mesh_bounds_t){.normal_min=DBL_MAX};
    for (uint32_t i = 0; i < m->vertex_count; ++i) {
        const float *normal = m->vertices[i].normal;
        if (!mesh_finite(m->vertices[i].position, 3) ||
            !mesh_finite(normal, 3) || (normal[0] == 0 && normal[1] == 0 && normal[2] == 0) ||
            !mesh_finite(m->vertices[i].uv, 2))
            return RMGUI_GPU_E_ARGS;
        double normal_size=0;
        for (unsigned j=0;j<3;++j) {
            bounds->position=fmax(bounds->position,fabs((double)m->vertices[i].position[j]));
            normal_size=fmax(normal_size,fabs((double)normal[j]));
        }
        bounds->normal_min=fmin(bounds->normal_min,normal_size);
        bounds->normal_max=fmax(bounds->normal_max,normal_size);
    }
    for (uint32_t i = 0; i < m->material_count; ++i) {
        const rmgui_mesh_material_t *material = &m->materials[i];
        for (int j = 0; j < 4; ++j)
            if (!isfinite(material->color[j]) || material->color[j] < 0 ||
                material->color[j] > 1) return RMGUI_GPU_E_ARGS;
        if (material->textured && (!m->atlas.pixels || m->atlas.width <= 0 ||
            m->atlas.height <= 0))
            return RMGUI_GPU_E_ARGS;
    }
    uint64_t triangles = 0;
    for (uint32_t i = 0; i < m->primitive_count; ++i) {
        const rmgui_mesh_primitive_t *p = &m->primitives[i];
        if (p->first_vertex > m->vertex_count ||
            p->vertex_count > m->vertex_count - p->first_vertex ||
            p->first_index > m->index_count ||
            p->index_count > m->index_count - p->first_index ||
            p->index_count % 3 || p->material < -1 ||
            p->material >= (int)m->material_count || p->mesh < 0 ||
            p->mesh >= (int)m->mesh_count) return RMGUI_GPU_E_ARGS;
        triangles += p->index_count / 3;
        for (uint32_t j = 0; j < p->index_count; ++j) {
            uint32_t index = rmgui_mesh_render_index(m, p->first_index + j);
            if (index < p->first_vertex || index - p->first_vertex >= p->vertex_count)
                return RMGUI_GPU_E_ARGS;
        }
    }
    if (triangles != m->triangle_count)
        return RMGUI_GPU_E_ARGS;
    for (uint32_t i = 0; i < m->node_count; ++i) {
        if (m->nodes[i].mesh < -1 || m->nodes[i].mesh >= (int)m->mesh_count ||
            !m->nodes[i].name)
            return RMGUI_GPU_E_ARGS;
        int node = (int)i;
        for (uint32_t depth = 0; depth < m->node_count && node >= 0; ++depth) {
            node = m->nodes[node].parent;
            if (node < -1 || node >= (int)m->node_count) return RMGUI_GPU_E_ARGS;
        }
        if (node >= 0) return RMGUI_GPU_E_ARGS;
    }
    if (m->atlas.pixels && (m->atlas.width <= 0 || m->atlas.height <= 0))
        return RMGUI_GPU_E_ARGS;
    return RMGUI_GPU_OK;
}

static int mesh_resources_valid(const rmgui_gpu_mesh_t *g)
{
    if (sg_query_shader_state(g->shader) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(g->vertices) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(g->indices) != SG_RESOURCESTATE_VALID ||
        sg_query_image_state(g->atlas) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(g->atlas_view) != SG_RESOURCESTATE_VALID ||
        sg_query_sampler_state(g->sampler) != SG_RESOURCESTATE_VALID) return 0;
    for (int i = 0; i < 5; ++i)
        if (sg_query_pipeline_state(g->pipelines[i]) != SG_RESOURCESTATE_VALID) return 0;
    return 1;
}

void rmgui_gpu_mesh_destroy(rmgui_gpu_mesh_t *g)
{
    if (!g) return;
    if (sg_isvalid()) {
        for (int i = 0; i < 5; ++i)
            if (g->pipelines[i].id) sg_destroy_pipeline(g->pipelines[i]);
        for (int i = 0; i < 2; ++i)
            if (g->surface_pipelines[i].id) sg_destroy_pipeline(g->surface_pipelines[i]);
        if (g->atlas_view.id) sg_destroy_view(g->atlas_view);
        if (g->atlas.id) sg_destroy_image(g->atlas);
        if (g->sampler.id) sg_destroy_sampler(g->sampler);
        if (g->vertices.id) sg_destroy_buffer(g->vertices);
        if (g->indices.id) sg_destroy_buffer(g->indices);
        if (g->shader.id) sg_destroy_shader(g->shader);
    }
    free(g->depths);
    free(g->projected);
    free(g->normals);
    free(g->uv_translation);
    free(g->draws);
    free(g->covered);
    free(g);
}

/* RGBA32F material tags occupy exact binary32 integers. The private
 * normal/material format allows at most 2^24 - 2 materials. */
static int mesh_surface_pipelines(rmgui_gpu_mesh_t *g)
{
    if (g->model->material_count > 16777214u) return 0;
    for (int i = 0; i < 2; ++i) {
        if (!g->surface_pipelines[i].id) {
            sg_pipeline_desc p = sg_query_pipeline_desc(g->pipelines[i]);
            p.colors[0].pixel_format = SG_PIXELFORMAT_RGBA32F;
            g->surface_pipelines[i] = sg_make_pipeline(&p);
        }
        if (sg_query_pipeline_state(g->surface_pipelines[i]) != SG_RESOURCESTATE_VALID) return 0;
    }
    return 1;
}

static sg_pipeline mesh_make_pipeline(const rmgui_gpu_mesh_t *g, int i,
                                      sg_pixel_format color, sg_pixel_format depth,
                                      int samples)
{
    sg_pipeline_desc pipeline = {
        .shader = g->shader,
        .layout.buffers[0].stride = sizeof(rmgui_mesh_vertex_t),
        .layout.attrs = {
            {.offset = offsetof(rmgui_mesh_vertex_t, position), .format = SG_VERTEXFORMAT_FLOAT3},
            {.offset = offsetof(rmgui_mesh_vertex_t, normal), .format = SG_VERTEXFORMAT_FLOAT3},
            {.offset = offsetof(rmgui_mesh_vertex_t, uv), .format = SG_VERTEXFORMAT_FLOAT2}
        },
        .index_type = g->model->large ? SG_INDEXTYPE_UINT32 : SG_INDEXTYPE_UINT16,
        .face_winding = SG_FACEWINDING_CCW,
        .cull_mode = i == 4 ? SG_CULLMODE_FRONT : (i % 2 ? SG_CULLMODE_NONE : SG_CULLMODE_BACK),
        .depth = {.pixel_format = depth, .compare = SG_COMPAREFUNC_LESS,
                  .write_enabled = i < 2},
        .sample_count = samples,
        .colors[0] = {
            .pixel_format = color,
            .blend = {
                .enabled = i >= 2,
                .src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA,
                .dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .src_factor_alpha = SG_BLENDFACTOR_ONE,
                .dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA
            }
        },
        .label = "rmgui-gpu-mesh-cel"
    };
    return sg_make_pipeline(&pipeline);
}

static rmgui_gpu_result_t mesh_create(rmgui_gpu_mesh_t **out,
                                      const rmgui_gpu_desc_t *d,
                                      const rmgui_mesh_render_model_t *model)
{
    if (!out || !d || !model || d->sample_count <= 0 ||
        d->color_format <= SG_PIXELFORMAT_NONE || d->color_format >= _SG_PIXELFORMAT_NUM ||
        d->depth_format <= SG_PIXELFORMAT_NONE || d->depth_format >= _SG_PIXELFORMAT_NUM)
        return RMGUI_GPU_E_ARGS;
    if (!sg_isvalid() || sg_query_pass_state() != SG_PASSSTATE_NONE)
        return RMGUI_GPU_E_STATE;
    mesh_bounds_t bounds;
    rmgui_gpu_result_t result = mesh_model_valid(model, &bounds);
    if (result != RMGUI_GPU_OK) return result;
    sg_pixelformat_info color = sg_query_pixelformat(d->color_format);
    if (!color.render || !color.blend || (d->sample_count > 1 && !color.msaa) ||
        !sg_query_pixelformat(d->depth_format).depth ||
        !sg_query_pixelformat(SG_PIXELFORMAT_RGBA8).sample)
        return RMGUI_GPU_E_BACKEND;
    int limit = sg_query_limits().max_image_size_2d;
    if (model->atlas.width > limit || model->atlas.height > limit) return RMGUI_GPU_E_LIMIT;
    const sg_shader_desc *shader = RMGUI_GPU_MESH_SHADER_DESC(sg_query_backend());
    if (!shader) return RMGUI_GPU_E_BACKEND;
    rmgui_gpu_mesh_t *g = calloc(1, sizeof *g);
    if (!g) return RMGUI_GPU_E_BACKEND;
    g->view = *model;
    g->model = &g->view;
    g->bounds = bounds;
    if ((uint64_t)model->node_count * sizeof *g->normals > SIZE_MAX ||
        (uint64_t)model->primitive_count * sizeof *g->uv_translation > SIZE_MAX ||
        (uint64_t)model->draw_count * sizeof *g->draws > SIZE_MAX ||
        (uint64_t)model->vertex_count * sizeof *g->depths > SIZE_MAX)
        goto fail;
    g->normals = malloc((size_t)model->node_count * sizeof *g->normals);
    g->uv_translation = malloc((size_t)model->primitive_count * sizeof *g->uv_translation);
    g->draws = malloc((size_t)model->draw_count * sizeof *g->draws);
    if (!g->normals || (model->primitive_count && !g->uv_translation) ||
        (model->draw_count && !g->draws)) goto fail;
    if (model->large) {
        g->depths = malloc((size_t)model->vertex_count * sizeof *g->depths);
        g->projected = malloc(model->vertex_count);
        g->covered = malloc(model->primitive_count ? model->primitive_count : 1);
        if (!g->depths || !g->projected || !g->covered) goto fail;
        for (uint32_t i = 0; i < model->primitive_count; ++i) {
            const rmgui_mesh_primitive_t *p = &model->primitives[i];
            uint8_t *seen = g->projected + p->first_vertex;
            memset(seen, 0, p->vertex_count);
            for (uint32_t j = 0; j < p->index_count; ++j)
                g->projected[rmgui_mesh_render_index(model, p->first_index + j)] = 1;
            g->covered[i] = !memchr(seen, 0, p->vertex_count);
        }
    }
    g->encode_output = d->color_format != SG_PIXELFORMAT_SRGB8A8 &&
                       d->color_format != SG_PIXELFORMAT_SBGR8A8;
    g->shader = sg_make_shader(shader);
    if (sg_query_shader_state(g->shader) != SG_RESOURCESTATE_VALID) goto fail;
    g->vertices = sg_make_buffer(&(sg_buffer_desc){
        .data = {model->vertices, model->vertex_count * sizeof model->vertices[0]},
        .label = "rmgui-gpu-mesh-vertices"
    });
    g->indices = sg_make_buffer(&(sg_buffer_desc){
        .usage.index_buffer = true,
        .data = {model->large ? (const void *)model->indices32 : (const void *)model->indices16,
                 (size_t)model->index_count * (model->large ? sizeof(uint32_t) : sizeof(uint16_t))},
        .label = "rmgui-gpu-mesh-indices"
    });
    if (sg_query_buffer_state(g->vertices) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(g->indices) != SG_RESOURCESTATE_VALID) goto fail;
    static const uint8_t white[4] = {255, 255, 255, 255};
    g->atlas = sg_make_image(&(sg_image_desc){
        .width = model->atlas.pixels ? model->atlas.width : 1,
        .height = model->atlas.pixels ? model->atlas.height : 1,
        .pixel_format = SG_PIXELFORMAT_RGBA8,
        .data = {
            model->atlas.pixels ? model->atlas.pixels : white,
            model->atlas.pixels ? (size_t)model->atlas.width * (size_t)model->atlas.height * 4 : 4
        },
        .label = "rmgui-gpu-mesh-atlas"
    });
    if (sg_query_image_state(g->atlas) != SG_RESOURCESTATE_VALID) goto fail;
    g->atlas_view = sg_make_view(&(sg_view_desc){
        .texture.image = g->atlas, .label = "rmgui-gpu-mesh-atlas-view"
    });
    g->sampler = sg_make_sampler(&(sg_sampler_desc){
        .min_filter = model->atlas_linear ? SG_FILTER_LINEAR : SG_FILTER_NEAREST,
        .mag_filter = model->atlas_linear ? SG_FILTER_LINEAR : SG_FILTER_NEAREST,
        .wrap_u = model->atlas_repeat_u ? SG_WRAP_REPEAT : SG_WRAP_CLAMP_TO_EDGE,
        .wrap_v = model->atlas_repeat_v ? SG_WRAP_REPEAT : SG_WRAP_CLAMP_TO_EDGE,
        .label = "rmgui-gpu-mesh-nearest"
    });
    if (sg_query_view_state(g->atlas_view) != SG_RESOURCESTATE_VALID ||
        sg_query_sampler_state(g->sampler) != SG_RESOURCESTATE_VALID) goto fail;
    for (int i = 0; i < 5; ++i) {
        g->pipelines[i] = mesh_make_pipeline(g, i, d->color_format, d->depth_format,
                                             d->sample_count);
        if (sg_query_pipeline_state(g->pipelines[i]) != SG_RESOURCESTATE_VALID) goto fail;
    }
    *out = g;
    return RMGUI_GPU_OK;
fail:
    rmgui_gpu_mesh_destroy(g);
    return RMGUI_GPU_E_BACKEND;
}

rmgui_gpu_result_t rmgui_gpu_mesh_create(rmgui_gpu_mesh_t **out,
                                         const rmgui_gpu_desc_t *desc,
                                         const rmgui_mesh_model_t *model)
{
    if (!model) return RMGUI_GPU_E_ARGS;
    rmgui_mesh_render_model_t view = rmgui_mesh_render_legacy(model);
    return mesh_create(out, desc, &view);
}

rmgui_gpu_result_t rmgui_gpu_mesh_large_create(rmgui_gpu_mesh_t **out,
                                               const rmgui_gpu_desc_t *desc,
                                               const rmgui_mesh_large_model_t *model)
{
    if (!model) return RMGUI_GPU_E_ARGS;
    rmgui_mesh_render_model_t view = rmgui_mesh_render_large(model);
    return mesh_create(out, desc, &view);
}

void rmgui_gpu_mesh_begin(rmgui_gpu_mesh_t *g, const rmgui_gpu_frame_t *frame)
{
    if (!g) return;
    g->active = 0;
    if (!frame || frame->pass_w <= 0 || frame->pass_h <= 0 || !sg_isvalid() ||
        sg_query_pass_state() != SG_PASSSTATE_RENDER || !mesh_resources_valid(g)) return;
    g->frame = *frame;
    g->active = 1;
}

static int mesh_style_valid(const rmgui_mesh_style_t *s)
{
    if (s->outline_width < 0 || s->outline_width > 4 || s->start_orb < 0 ||
        s->start_orb > 2 || (s->supersample != 1 && s->supersample != 2 && s->supersample != 4) ||
        !mesh_finite(s->light, 3) || !mesh_finite(s->threshold, 2) ||
        s->threshold[0] < -1 || s->threshold[1] > 1 || s->threshold[0] > s->threshold[1] ||
        !isfinite(s->rim_threshold) || s->rim_threshold < 0 || s->rim_threshold > 1)
        return 0;
    for (int i = 0; i < 3; ++i) {
        if (!isfinite(s->rim_tint[i]) || s->rim_tint[i] < 0) return 0;
        for (int j = 0; j < 3; ++j)
            if (!isfinite(s->bands[j][i]) || s->bands[j][i] < 0) return 0;
    }
    return 1;
}

static int mesh_camera(const rmgui_mesh_camera_t *c, const rmgui_mesh_style_t *s,
                       mesh_vertex_params_t *v, mesh_fragment_params_t *f)
{
    if (!mesh_finite(c->position, 3) || !mesh_finite(c->target, 3) ||
        !mesh_finite(c->up, 3) || !isfinite(c->scale) || c->scale <= 0) return 0;
    for (int i = 0; i < 3; ++i) {
        v->eye[i] = c->position[i];
        v->forward[i] = c->target[i] - c->position[i];
        v->up[i] = c->up[i];
        f->light[i] = s->light[i];
    }
    if (!mesh_normalize(v->forward) || !mesh_normalize(v->up) ||
        !mesh_normalize(f->light)) return 0;
    mesh_cross(v->forward, v->up, v->right);
    if (!mesh_normalize(v->right)) return 0;
    mesh_cross(v->right, v->forward, v->up);
    memcpy(f->forward, v->forward, sizeof f->forward);
    memcpy(f->right, v->right, sizeof f->right);
    memcpy(f->up, v->up, sizeof f->up);
    return 1;
}

static int mesh_visible(const rmgui_gpu_mesh_t *g,
                        const rmgui_mesh_render_instance_t *instance, int node)
{
    for (uint32_t depth = 0; depth < g->model->node_count && node >= 0; ++depth) {
        if (!instance->visible[node]) return 0;
        node = g->model->nodes[node].parent;
    }
    return 1;
}

static int mesh_project_valid(const rmgui_gpu_mesh_t *g,
                              const rmgui_mesh_render_instance_t *instance, int node,
                              uint32_t index, const mesh_vertex_params_t *v, float *depth)
{
    const rmgui_mesh_vertex_t *vertex = &g->model->vertices[index];
    const float *world = instance->world[node], *normal_matrix = g->normals[node];
    float relative[3], normal[3];
    for (int i = 0; i < 3; ++i) {
        relative[i] = world[i] * vertex->position[0] + world[4 + i] * vertex->position[1] +
                      world[8 + i] * vertex->position[2] + world[12 + i] - v->eye[i];
        normal[i] = normal_matrix[i] * vertex->normal[0] +
                    normal_matrix[3 + i] * vertex->normal[1] +
                    normal_matrix[6 + i] * vertex->normal[2];
    }
    float maximum = fmaxf(fabsf(normal[0]), fmaxf(fabsf(normal[1]), fabsf(normal[2])));
    if (!mesh_finite(relative, 3) || !mesh_finite(normal, 3) || maximum == 0) return 0;
    for (int i = 0; i < 3; ++i) normal[i] /= maximum;
    *depth = mesh_dot(relative, v->forward);
    float pixel[2] = {
        v->destination[0] + v->destination[2] * 0.5f + mesh_dot(relative, v->right) * v->projection[0],
        v->destination[1] + v->destination[3] * 0.5f - mesh_dot(relative, v->up) * v->projection[0]
    };
    float projected_normal[2] = {mesh_dot(normal, v->right), -mesh_dot(normal, v->up)};
    float length = sqrtf(projected_normal[0] * projected_normal[0] +
                         projected_normal[1] * projected_normal[1]);
    if (!isfinite(*depth) || *depth <= 0 || !mesh_finite(pixel, 2)) return 0;
    for (int i = 0; i < 2; ++i) {
        float clip = pixel[i] / v->target[i] * 2.0f;
        if (!isfinite(i ? 1.0f - clip : clip - 1.0f)) return 0;
        if (length > 0)
            pixel[i] += projected_normal[i] / length * v->projection[2];
        clip = pixel[i] / v->target[i] * 2.0f;
        if (!isfinite(i ? 1.0f - clip : clip - 1.0f)) return 0;
    }
    return 1;
}

static int mesh_projection_bounded(const rmgui_gpu_mesh_t *g, int node,
    const rmgui_mesh_render_instance_t *instance, const mesh_vertex_params_t *v)
{
    const float *world=instance->world[node],*normal=g->normals[node];
    double normal_norm=0,inverse_norm=0,error=0,world_max=0,translation=0,eye=0;
    for (unsigned r=0;r<3;++r) {
        double a=0,b=0,e=0;
        for (unsigned c=0;c<3;++c) {
            a+=fabs((double)normal[c*3+r]);
            b+=fabs((double)world[r*4+c]);
            world_max=fmax(world_max,fabs((double)world[c*4+r]));
            double product=0;
            for (unsigned k=0;k<3;++k)
                product+=(double)normal[k*3+r]*world[k*4+c];
            e+=fabs(product-(r==c ? 1.0 : 0.0));
        }
        normal_norm=fmax(normal_norm,a); inverse_norm=fmax(inverse_norm,b);
        error=fmax(error,e);
        translation=fmax(translation,fabs((double)world[12+r]));
        eye=fmax(eye,fabs((double)v->eye[r]));
    }
    if (!(error<0.25) || !(inverse_norm>0)) return 0;
    double normal_bound=normal_norm*g->bounds.normal_max;
    double normal_lower=g->bounds.normal_min*(1.0-error)/inverse_norm;
    /* The inverse residual bounds every transformed normal away from zero;
     * margins also cover float multiply/add rounding and subnormal loss. */
    if (!(normal_bound<FLT_MAX/64.0) ||
        !(normal_lower>fmax(32.0*FLT_EPSILON*normal_bound,16.0*FLT_MIN))) return 0;
    double relative=3.0*world_max*g->bounds.position+translation+eye;
    double axis=0;
    for (unsigned j=0;j<3;++j)
        axis+=fmax(fabs((double)v->right[j]),
            fmax(fabs((double)v->up[j]),fabs((double)v->forward[j])));
    double pixel=fmax(fabs((double)v->destination[0])+fabs((double)v->destination[2])*0.5,
        fabs((double)v->destination[1])+fabs((double)v->destination[3])*0.5);
    pixel+=relative*axis*fabs((double)v->projection[0])+2.0*fabs((double)v->projection[2]);
    return relative*(axis+1.0)<FLT_MAX/64.0 && pixel<FLT_MAX/64.0;
}

/* A model vertex's depth along the view once posed by world. */
static float mesh_depth(const float *world, const float *position,
                        const float *eye, const float *forward)
{
    float relative[3];
    for (unsigned i=0;i<3;++i)
        relative[i]=world[i]*position[0]+world[4+i]*position[1]+
            world[8+i]*position[2]+world[12+i]-eye[i];
    return mesh_dot(relative,forward);
}

static int mesh_depth_valid(const rmgui_gpu_mesh_t *g,
    const rmgui_mesh_render_instance_t *instance, int node, uint32_t index,
    const mesh_vertex_params_t *v, float *depth)
{
    *depth=mesh_depth(instance->world[node],g->model->vertices[index].position,v->eye,v->forward);
    return isfinite(*depth) && *depth>0;
}

/* Depths of a primitive's whole vertex range, which holds every index it
 * references (mesh_model_valid), into g->depths: 1 when all are valid, with
 * their maximum. */
static int mesh_range_depths(rmgui_gpu_mesh_t *g, const float *pose,
                             const rmgui_mesh_primitive_t *p,
                             const mesh_vertex_params_t *v, float *maximum)
{
    const rmgui_mesh_vertex_t *vertex = g->model->vertices + p->first_vertex;
    float *depth = g->depths + p->first_vertex, top = 0;
    float world[16], eye[3], forward[3];
    int valid = 1;
    memcpy(world, pose, sizeof world);
    memcpy(eye, v->eye, sizeof eye);
    memcpy(forward, v->forward, sizeof forward);
    for (uint32_t i = 0; i < p->vertex_count; ++i) {
        float d = mesh_depth(world, vertex[i].position, eye, forward);
        depth[i] = d;
        if (!(isfinite(d) && d > 0)) valid = 0;
        else if (d > top) top = d;
    }
    *maximum = top;
    return valid;
}

static int mesh_collect(rmgui_gpu_mesh_t *g, const rmgui_mesh_render_instance_t *instance,
                        mesh_plan_t *plan)
{
    const rmgui_mesh_render_model_t *m = g->model;
    const mesh_vertex_params_t *v = &plan->v;
    if (instance->uv)
        for (uint32_t i = 0; i < m->vertex_count; ++i)
            if (!mesh_finite(instance->uv[i], 2)) return 0;
    for (uint32_t i = 0; i < m->node_count; ++i)
        if (!mesh_normal_matrix(instance->world[i], g->normals[i])) return 0;
    for (uint32_t i = 0; i < m->primitive_count; ++i) {
        const rmgui_mesh_primitive_t *p = &m->primitives[i];
        float *offset = g->uv_translation[i];
        if (instance->uv_offset) {
            memcpy(offset, instance->uv_offset[i], sizeof(float) * 2);
            if (!mesh_finite(offset, 2)) return 0;
            if (offset[0] == 0.0f && offset[1] == 0.0f) continue;
            for (uint32_t j = 0; j < p->vertex_count; ++j) {
                for (int k = 0; k < 2; ++k)
                    if (!isfinite(m->vertices[p->first_vertex + j].uv[k] + offset[k]))
                        return 0;
            }
            continue;
        }
        offset[0] = offset[1] = 0;
        if (p->vertex_count) {
            for (int k = 0; k < 2; ++k)
                offset[k] = instance->uv[p->first_vertex][k] - m->vertices[p->first_vertex].uv[k];
        }
        if (!mesh_finite(offset, 2)) return 0;
        for (uint32_t j = 0; j < p->vertex_count; ++j) {
            uint32_t index = p->first_vertex + j;
            for (int k = 0; k < 2; ++k) {
                float expected = m->vertices[index].uv[k] + offset[k];
                if (!isfinite(expected) || fabsf(expected - instance->uv[index][k]) > 0.000002f)
                    return 0;
            }
        }
    }
    float maximum_depth = 0;
    plan->opaque_count = 0;
    plan->blend_first = (int)m->draw_count;
    for (uint32_t node = 0; node < m->node_count; ++node) {
        if (m->nodes[node].mesh < 0) continue;
        int visible = mesh_visible(g, instance, (int)node);
        int bounded=mesh_projection_bounded(g,(int)node,instance,v);
        int ranged = bounded && g->depths;
        const rmgui_mesh_primitive_t *done = NULL;
        float top = 0;
        int valid = 0;
        if (g->projected && !ranged) memset(g->projected, 0, m->vertex_count);
        for (uint32_t p = 0; p < m->primitive_count; ++p) {
            const rmgui_mesh_primitive_t *primitive = &m->primitives[p];
            if (primitive->mesh != m->nodes[node].mesh) continue;
            float mean = 0;
            int needs_mean = visible && mesh_material(m, (int)p)->blend;
            if (ranged) {
                /* Every depth once per vertex; a primitive covering its range
                 * without a mean needs no index walk, others validate and
                 * average what they reference. */
                if (!done || done->first_vertex != primitive->first_vertex ||
                    done->vertex_count != primitive->vertex_count) {
                    valid = mesh_range_depths(g, instance->world[node], primitive, v, &top);
                    done = primitive;
                }
                if (valid && !needs_mean && g->covered[p]) {
                    if (top > maximum_depth) maximum_depth = top;
                } else for (uint32_t j = 0; j < primitive->index_count; ++j) {
                    float depth = g->depths[rmgui_mesh_render_index(m, primitive->first_index + j)];
                    if (!(isfinite(depth) && depth > 0)) return 0;
                    if (depth > maximum_depth) maximum_depth = depth;
                    if (needs_mean) mean += depth / (float)primitive->index_count;
                }
            } else for (uint32_t j = 0; j < primitive->index_count; ++j) {
                float depth;
                uint32_t index = rmgui_mesh_render_index(m, primitive->first_index + j);
                if (g->projected && g->projected[index]) {
                    depth = g->depths[index];
                } else {
                    if (!(bounded ? mesh_depth_valid(g,instance,(int)node,index,v,&depth) :
                        mesh_project_valid(g,instance,(int)node,index,v,&depth))) return 0;
                    if (g->projected) {
                        g->depths[index] = depth;
                        g->projected[index] = 1;
                    }
                }
                if (depth > maximum_depth) maximum_depth = depth;
                if (needs_mean) mean += depth / (float)primitive->index_count;
            }
            if (!isfinite(mean)) return 0;
            if (!visible || !primitive->index_count) continue;
            if (plan->opaque_count >= plan->blend_first) return 0;
            int slot = needs_mean ? --plan->blend_first : plan->opaque_count++;
            g->draws[slot] = (mesh_draw_t){(int)node, (int)p, mean};
        }
    }
    plan->v.projection[1] = maximum_depth > 0 ? 0.99f / maximum_depth : 1;
    return isfinite(v->projection[1]) && v->projection[1] > 0 &&
           isfinite(maximum_depth * v->projection[1]);
}

static float mesh_decode(uint8_t byte)
{
    float value = (float)byte / 255.0f;
    return value <= 0.04045f ? value / 12.92f : powf((value + 0.055f) / 1.055f, 2.4f);
}

static void mesh_style_params(const rmgui_gpu_mesh_t *g, const rmgui_mesh_style_t *s,
                              mesh_fragment_params_t *f)
{
    f->thresholds[0] = s->threshold[0];
    f->thresholds[1] = s->threshold[1];
    f->thresholds[2] = s->rim_threshold;
    f->thresholds[3] = (float)s->start_orb;
    for (int i = 0; i < 3; ++i) {
        memcpy(f->bands[i], s->bands[i], sizeof s->bands[i]);
        f->rim[i] = s->rim_tint[i];
    }
    f->outline[0] = mesh_decode(s->outline.r);
    f->outline[1] = mesh_decode(s->outline.g);
    f->outline[2] = mesh_decode(s->outline.b);
    f->outline[3] = (float)s->outline.a / 255.0f;
    f->flags[3] = (float)g->encode_output;
    f->atlas_step[0] = g->model->atlas.pixels ? 1.0f / (float)g->model->atlas.width : 1;
    f->atlas_step[1] = g->model->atlas.pixels ? 1.0f / (float)g->model->atlas.height : 1;
    f->atlas_step[3] = (float)(!!g->model->atlas_repeat_u +
        2 * !!g->model->atlas_repeat_v + 4 * !!g->model->atlas_linear +
        8 * !!g->model->large);
}

static void raster_submit(rmgui_gpu_mesh_raster_t *r, int mode, const mesh_draw_t *draw,
                          int blend, const rmgui_mesh_primitive_t *primitive,
                          mesh_vertex_params_t *v, mesh_fragment_params_t *f);

static void mesh_submit(rmgui_gpu_mesh_t *g, const rmgui_mesh_render_instance_t *instance,
                        const mesh_draw_t *draw, int width, mesh_plan_t *plan,
                        rmgui_gpu_mesh_raster_t *raster, int mode)
{
    mesh_vertex_params_t *v = &plan->v;
    mesh_fragment_params_t *f = &plan->f;
    int hull = width > 0;
    const rmgui_mesh_material_t *material = mesh_material(g->model, draw->primitive);
    const rmgui_mesh_primitive_t *primitive = &g->model->primitives[draw->primitive];
    memcpy(v->world, instance->world[draw->node], sizeof v->world);
    memset(v->normal_world, 0, sizeof v->normal_world);
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 3; ++row)
            v->normal_world[col * 4 + row] = g->normals[draw->node][col * 3 + row];
    v->normal_world[15] = 1;
    memcpy(v->uv_translation, g->uv_translation[draw->primitive], sizeof(float) * 2);
    v->projection[2] = (float)width;
    memcpy(f->material, material->color, sizeof f->material);
    f->flags[0] = material->textured ? (g->model->large ? 2.0f : 1.0f) : 0.0f;
    f->flags[1] = (float)!!material->blend;
    f->flags[2] = (float)hull;
    if (!raster && mode) {
        f->flags[3] = (float)(mode + 1);
        f->outline[0] = (float)primitive->material + 2.0f;
    }
    const char *name = g->model->nodes[draw->node].name;
    f->atlas_step[2] = material->textured && material->blend &&
        (!strcmp(name, "BadgeDigitOnes") || !strcmp(name, "BadgeDigitTens"));
    if (raster) {
        v->uv_translation[2] = material->double_sided ? 1.0f : 0.0f;
        f->outline[0] = (float)(primitive->material + 2) *
            (material->textured && material->blend ? -1.0f : 1.0f);
        raster_submit(raster, mode, draw, !!material->blend, primitive, v, f);
        return;
    }
    int pipeline = hull ? 4 : (!!material->blend * 2 + !!material->double_sided);
    sg_apply_pipeline(mode ? g->surface_pipelines[pipeline] : g->pipelines[pipeline]);
    sg_apply_bindings(&(sg_bindings){
        .vertex_buffers[0] = g->vertices, .index_buffer = g->indices,
        .views[0] = g->atlas_view, .samplers[0] = g->sampler
    });
    sg_apply_uniforms(0, &(sg_range){v, sizeof *v});
    sg_apply_uniforms(1, &(sg_range){f, sizeof *f});
    sg_draw((int)primitive->first_index, (int)primitive->index_count, 1);
}

static rmgui_rect_t mesh_clip(rmgui_rect_t dst, rmgui_rect_t clip,
                              const rmgui_gpu_frame_t *frame)
{
    int64_t x0 = dst.x > clip.x ? dst.x : clip.x;
    int64_t y0 = dst.y > clip.y ? dst.y : clip.y;
    int64_t x1 = (int64_t)dst.x + dst.w, y1 = (int64_t)dst.y + dst.h;
    if (x1 > (int64_t)clip.x + clip.w) x1 = (int64_t)clip.x + clip.w;
    if (y1 > (int64_t)clip.y + clip.h) y1 = (int64_t)clip.y + clip.h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > frame->pass_w) x1 = frame->pass_w;
    if (y1 > frame->pass_h) y1 = frame->pass_h;
    if (x0 >= x1 || y0 >= y1) return (rmgui_rect_t){0, 0, 0, 0};
    return (rmgui_rect_t){(int)x0, (int)y0, (int)(x1 - x0), (int)(y1 - y0)};
}

/* Complete validation, pose collection and uniform setup: no GPU state is
 * touched, so a refusal here leaves every destination as it was. */
static rmgui_gpu_result_t mesh_plan(rmgui_gpu_mesh_t *g,
                                    const rmgui_mesh_render_instance_t *instance,
                                    const rmgui_gpu_frame_t *frame, rmgui_rect_t dst,
                                    int fade_width, int fade_height,
                                    const rmgui_mesh_camera_t *camera,
                                    const rmgui_mesh_style_t *style, mesh_plan_t *plan)
{
    plan->outline_alpha = rmgui_mesh_render_outline_alpha(style->outline.a, fade_width, fade_height);
    mesh_vertex_params_t *v = &plan->v;
    mesh_fragment_params_t *f = &plan->f;
    *v = (mesh_vertex_params_t){0};
    *f = (mesh_fragment_params_t){0};
    if (!mesh_camera(camera, style, v, f)) return RMGUI_GPU_E_ARGS;
    v->destination[0] = (float)dst.x;
    v->destination[1] = (float)dst.y;
    v->destination[2] = (float)dst.w;
    v->destination[3] = (float)dst.h;
    v->target[0] = (float)frame->pass_w;
    v->target[1] = (float)frame->pass_h;
    v->projection[0] = (float)dst.h / camera->scale;
    v->projection[2] = plan->outline_alpha ? (float)style->outline_width : 0;
    if (!isfinite(v->projection[0]) || v->projection[0] <= 0 || !mesh_collect(g, instance, plan))
        return RMGUI_GPU_E_ARGS;
    mesh_style_params(g, style, f);
    f->outline[3] = (float)plan->outline_alpha / 255.0f;
    return RMGUI_GPU_OK;
}

/* Blended draws grow inward from the back of the scratch array, so both the
 * stable sort and farthest-first submission read that span back to front. */
static void mesh_sort_blended(rmgui_gpu_mesh_t *g, const mesh_plan_t *plan)
{
    int last = (int)g->model->draw_count - 1;
    for (int i = last - 1; i >= plan->blend_first; --i) {
        mesh_draw_t draw = g->draws[i];
        int j = i;
        while (j < last && g->draws[j + 1].depth < draw.depth) {
            g->draws[j] = g->draws[j + 1];
            ++j;
        }
        g->draws[j] = draw;
    }
}

/* Opaque primitives, then host outline hulls, then farthest-first blends.
 * Showcase auxiliary passes stop after opaque. Retained raster auxiliary
 * passes also write blended fragments, with the same ordering as color. */
static void mesh_submit_plan(rmgui_gpu_mesh_t *g, const rmgui_mesh_render_instance_t *instance,
                             const rmgui_mesh_style_t *style, mesh_plan_t *plan,
                             rmgui_gpu_mesh_raster_t *raster, int mode)
{
    for (int i = 0; i < plan->opaque_count; ++i)
        mesh_submit(g, instance, &g->draws[i], 0, plan, raster, mode);
    if (mode && !raster) return;
    if (!raster && style->outline_width && plan->outline_alpha)
        for (int i = 0; i < plan->opaque_count; ++i)
            mesh_submit(g, instance, &g->draws[i], style->outline_width, plan, NULL, 0);
    for (int i = (int)g->model->draw_count - 1; i >= plan->blend_first; --i)
        mesh_submit(g, instance, &g->draws[i], 0, plan, raster, mode);
}

static void mesh_host_viewport(const rmgui_gpu_frame_t *frame, rmgui_rect_t visible)
{
    sg_apply_viewport(0, 0, frame->pass_w, frame->pass_h, true);
    sg_apply_scissor_rect(visible.x, visible.y, visible.w, visible.h, true);
}

static void mesh_begin_target(sg_view color, sg_view depth)
{
    sg_begin_pass(&(sg_pass){.attachments = {.colors[0] = color,
        .depth_stencil = depth}, .action = {.colors[0] = {
            .load_action = SG_LOADACTION_CLEAR, .clear_value = {0, 0, 0, 0}},
            .depth = {.load_action = SG_LOADACTION_CLEAR, .clear_value = 1}}});
}

static rmgui_gpu_result_t mesh_draw(rmgui_gpu_mesh_t *g,
                                    const rmgui_mesh_render_instance_t *instance,
                                       rmgui_rect_t dst, rmgui_rect_t clip,
                                       const rmgui_mesh_camera_t *camera,
                                       const rmgui_mesh_style_t *style)
{
    if (!g || !instance || !camera || !style ||
        dst.w <= 0 || dst.h <= 0 || !mesh_style_valid(style)) return RMGUI_GPU_E_ARGS;
    if (!sg_isvalid() || !g->active || sg_query_pass_state() != SG_PASSSTATE_RENDER)
        return RMGUI_GPU_E_STATE;
    int dimension = sg_query_limits().max_image_size_2d;
    if (dst.w > dimension || dst.h > dimension)
        return RMGUI_GPU_E_LIMIT;
    if (!mesh_resources_valid(g)) return RMGUI_GPU_E_BACKEND;
    mesh_plan_t plan;
    rmgui_gpu_result_t planned = mesh_plan(g, instance, &g->frame, dst, dst.w, dst.h,
                                           camera, style, &plan);
    if (planned != RMGUI_GPU_OK) return planned;
    rmgui_rect_t visible = mesh_clip(dst, clip, &g->frame);
    if (visible.w <= 0 || visible.h <= 0) return RMGUI_GPU_OK;
    mesh_sort_blended(g, &plan);
    mesh_host_viewport(&g->frame, visible);
    mesh_submit_plan(g, instance, style, &plan, NULL, 0);
    return RMGUI_GPU_OK;
}

rmgui_gpu_result_t rmgui_gpu_mesh_draw(rmgui_gpu_mesh_t *g,
                                       const rmgui_mesh_instance_t *instance,
                                       rmgui_rect_t dst, rmgui_rect_t clip,
                                       const rmgui_mesh_camera_t *camera,
                                       const rmgui_mesh_style_t *style)
{
    if (!g || !instance || g->model->large || instance->model != g->model->owner)
        return RMGUI_GPU_E_ARGS;
    rmgui_mesh_render_instance_t pose = {
        .world = (const float (*)[16])instance->world, .uv = (const float (*)[2])instance->uv, .visible = instance->visible,
        .owner = instance, .owner_size = instance->storage_size
    };
    return mesh_draw(g, &pose, dst, clip, camera, style);
}

static int mesh_large_instance_matches(const rmgui_gpu_mesh_t *g,
                                       const rmgui_mesh_large_instance_t *instance)
{
    return g && g->model->large && instance && instance->model == g->model->owner &&
        instance->world && instance->visible && (instance->uv_offset || !g->model->primitive_count);
}

static rmgui_mesh_render_instance_t mesh_large_pose(const rmgui_mesh_large_instance_t *instance)
{
    return (rmgui_mesh_render_instance_t){
        .world = (const float (*)[16])instance->world, .uv_offset = (const float (*)[2])instance->uv_offset,
        .visible = instance->visible, .owner = instance, .owner_size = instance->storage_size
    };
}

rmgui_gpu_result_t rmgui_gpu_mesh_large_draw(rmgui_gpu_mesh_t *g,
                                             const rmgui_mesh_large_instance_t *instance,
                                             rmgui_rect_t dst, rmgui_rect_t clip,
                                             const rmgui_mesh_camera_t *camera,
                                             const rmgui_mesh_style_t *style)
{
    if (!mesh_large_instance_matches(g, instance)) return RMGUI_GPU_E_ARGS;
    rmgui_mesh_render_instance_t pose = mesh_large_pose(instance);
    return mesh_draw(g, &pose, dst, clip, camera, style);
}

rmgui_gpu_result_t rmgui__gpu_mesh_large_render_targets(rmgui_gpu_mesh_t *g,
    const rmgui_mesh_large_instance_t *instance, const rmgui_gpu_frame_t *frame,
    rmgui_rect_t dst, const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    sg_view color, sg_view depth, const sg_view surfaces[2])
{
    if (!mesh_large_instance_matches(g, instance) || !frame ||
        frame->pass_w <= 0 || frame->pass_h <= 0 || !camera || !style ||
        dst.w <= 0 || dst.h <= 0 || !mesh_style_valid(style)) return RMGUI_GPU_E_ARGS;
    if (!sg_isvalid() || sg_query_pass_state() != SG_PASSSTATE_NONE) return RMGUI_GPU_E_STATE;
    int dimension = sg_query_limits().max_image_size_2d;
    if (dst.w > dimension || dst.h > dimension) return RMGUI_GPU_E_LIMIT;
    if (!mesh_resources_valid(g) || sg_query_view_state(color) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(depth) != SG_RESOURCESTATE_VALID ||
        (surfaces && (sg_query_view_state(surfaces[0]) != SG_RESOURCESTATE_VALID ||
                      sg_query_view_state(surfaces[1]) != SG_RESOURCESTATE_VALID)))
        return RMGUI_GPU_E_BACKEND;

    rmgui_mesh_render_instance_t pose = mesh_large_pose(instance);
    mesh_plan_t plan;
    rmgui_gpu_result_t planned = mesh_plan(g, &pose, frame, dst, dst.w, dst.h,
                                           camera, style, &plan);
    if (planned != RMGUI_GPU_OK) return planned;
    if (surfaces && !mesh_surface_pipelines(g)) return RMGUI_GPU_E_BACKEND;

    rmgui_rect_t visible = mesh_clip(dst, dst, frame);
    if (visible.w) mesh_sort_blended(g, &plan);
    for (int mode = 0; mode < (surfaces ? 3 : 1); ++mode) {
        mesh_begin_target(mode ? surfaces[mode - 1] : color, depth);
        if (visible.w) {
            mesh_host_viewport(frame, visible);
            mesh_submit_plan(g, &pose, style, &plan, NULL, mode);
        }
        sg_end_pass();
    }
    return RMGUI_GPU_OK;
}

void rmgui_gpu_mesh_end(rmgui_gpu_mesh_t *g)
{
    if (g) g->active = 0;
}

/* ---- Retained raster-to-texture ------------------------------------------
 * The pose is rasterised at supersample resolution into float surfaces (the
 * same sample centres, orthographic projection, depth rule and cel shading
 * as rmgui_mesh_large_paint), the CPU's depth-edge outline is reproduced
 * from nearest-surface normal/material and depth/slope surfaces, and a
 * resolve pass applies the CPU's sample order, alpha rounding and sRGB
 * quantisation to produce encoded-space premultiplied RGBA8. OpenGL core and
 * OpenGL ES 3 only: the two passes use hand-written GLSL. */

struct rmgui_gpu_mesh_raster {
    rmgui_gpu_mesh_t *mesh;
    rmgui_gpu_mesh_raster_desc_t desc;
    int outline;
    sg_image color, depth, normal, slope, seeds, tile, lut;
    sg_view color_attachment, color_texture, depth_attachment;
    sg_view normal_attachment, normal_texture, slope_attachment, slope_texture;
    sg_view seeds_attachment, seeds_texture, tile_attachment, tile_texture, lut_texture;
    sg_shader seed_shader, resolve_shader, scene_shader;
    sg_pipeline seed_pipeline, resolve_pipeline, scene_pipelines[3];
    sg_buffer triangle, instances;
    sg_sampler sampler;
    uint32_t *first;
    float (*world)[16], (*uv_offset)[2];
    uint8_t *visible;
    rmgui_mesh_camera_t camera;
    rmgui_mesh_style_t style;
    rmgui_rect_t clip;
    int width, height, valid;
};

#define RASTER_VERTEX "in vec2 position;void main(){gl_Position=vec4(position,0,1);}"
#define RASTER_COMMON \
    "uniform sampler2D normals;uniform sampler2D depths;" \
    "uniform vec4 geom;uniform vec4 edge;out vec4 color;" \
    "ivec2 T(ivec2 q){return ivec2(q.x,int(geom.y)-1-q.y);}" \
    "bool in_rect(ivec2 q){return q.x>=0&&q.y>=0&&q.x<int(geom.x)&&q.y<int(geom.y);}" \
    "vec4 normal_at(ivec2 q){return in_rect(q)?texelFetch(normals,T(q),0):vec4(0);}" \
    "vec4 depth_at(ivec2 q){return in_rect(q)?texelFetch(depths,T(q),0):vec4(0);}" \
    "bool depth_edge(vec4 a,vec4 b,ivec2 d){" \
    "float difference=b.x-a.x;vec2 delta=vec2(d);" \
    "float pa=a.y*delta.x+a.z*delta.y;float pb=b.y*delta.x+b.z*delta.y;" \
    "return min(abs(difference-pa),abs(difference-pb))>edge.y;}" \
    "bool marks(ivec2 a,ivec2 b,bool second){" \
    "vec4 na=normal_at(a);vec4 nb=normal_at(b);if(na.w==0.0||nb.w==0.0)return false;" \
    "if(na.w!=nb.w&&(na.w<0.0||nb.w<0.0))return false;" \
    "vec4 da=depth_at(a);vec4 db=depth_at(b);bool de=depth_edge(da,db,b-a);" \
    "bool marked=na.w!=nb.w||de||dot(na.xyz,nb.xyz)<0.5;" \
    "return marked&&((de&&db.x<da.x)==second);}" \
    "bool seed(ivec2 q){return marks(q,q+ivec2(1,0),false)||marks(q,q+ivec2(0,1),false)||" \
    "marks(q-ivec2(1,0),q,true)||marks(q-ivec2(0,1),q,true);}"
#define RASTER_SEED_FRAGMENT RASTER_COMMON \
    "void main(){ivec2 q=ivec2(int(gl_FragCoord.x),int(geom.y)-1-int(gl_FragCoord.y));" \
    "color=vec4(seed(q)?1.0:0.0,0.0,0.0,1.0);}"
#define RASTER_RESOLVE_FRAGMENT \
    "uniform sampler2D colors;uniform sampler2D seeds;uniform sampler2D encode_lut;" \
    "uniform vec4 clipr;uniform vec4 ink;" RASTER_COMMON \
    "bool seed_at(ivec2 q){return in_rect(q)&&texelFetch(seeds,T(q),0).r>0.5;}" \
    "vec4 sample_value(ivec2 q){" \
    "vec4 p=texelFetch(colors,T(q),0);if(edge.z<0.5)return p;" \
    "vec4 n=normal_at(q);bool inside=n.w!=0.0;if(inside&&edge.z<1.5)return p;" \
    "int radius=int(edge.x)-(inside?1:0);int best=1<<20;ivec2 nearest=q;" \
    "for(int y=-radius;y<=radius;++y)for(int x=-radius;x<=radius;++x){" \
    "int distance=x*x+y*y;if(distance>radius*radius||distance>=best)continue;" \
    "ivec2 at=q+ivec2(x,y);" \
    "if(inside?seed_at(at):normal_at(at).w!=0.0){best=distance;nearest=at;}}" \
    "if(best==1<<20)return p;" \
    "if(inside){vec4 other=normal_at(nearest);" \
    "if(n.w!=other.w||dot(n.xyz,other.xyz)<0.9||depth_edge(depth_at(nearest),depth_at(q),q-nearest))return p;}" \
    "return vec4(ink.rgb*ink.a,ink.a)+p*(1.0-ink.a);}" \
    "int encode_byte(float x){int lo=0;int hi=255;" \
    "for(int i=0;i<8;++i){int mid=(lo+hi)/2;" \
    "if(x>=texelFetch(encode_lut,ivec2(mid,0),0).r)lo=mid+1;else hi=mid;}return lo;}" \
    "int divide_255(int v){int b=v+128;return (b+(b>>8))>>8;}" \
    "void main(){ivec2 p=ivec2(gl_FragCoord.xy);" \
    "if(p.x<int(clipr.x)||p.y<int(clipr.y)||p.x>=int(clipr.z)||p.y>=int(clipr.w)){color=vec4(0);return;}" \
    "int s=int(geom.z);vec4 sum=vec4(0);" \
    "for(int j=0;j<s;++j)for(int i=0;i<s;++i)sum+=sample_value(p*s+ivec2(i,j));" \
    "if(sum.a<=0.0){color=vec4(0);return;}" \
    "int a=int(floor(clamp(sum.a/float(s*s),0.0,1.0)*255.0+0.5));" \
    "vec3 linear=clamp(sum.rgb/sum.a,0.0,1.0);" \
    "int r=divide_255(encode_byte(linear.r)*a);int g=divide_255(encode_byte(linear.g)*a);" \
    "int b=divide_255(encode_byte(linear.b)*a);int o=divide_255(255*a);" \
    "color=vec4(float(r),float(g),float(b),float(o))/255.0;}"

/* Scene pass. One instance per model triangle carries the triangle's three
 * vertices; the vertex shader reproduces the CPU rasterizer's float projection
 * and triangle setup, covers the triangle's pixel bounding box, and the
 * fragment shader repeats the CPU's edge test, weights, depth, slopes and cel
 * shading per sample, so nothing depends on rasterizer interpolation, vertex
 * snapping or screen-space derivatives. */
#define SCENE_VERTEX \
    "uniform mat4 world;uniform mat4 normal_world;uniform vec4 eye;uniform vec4 camera_right;" \
    "uniform vec4 camera_up;uniform vec4 camera_forward;uniform vec4 destination;" \
    "uniform vec4 target;uniform vec4 projection;uniform vec4 uv_translation;" \
    "in vec3 p0;in vec3 p1;in vec3 p2;in vec3 n0;in vec3 n1;in vec3 n2;" \
    "in vec2 t0;in vec2 t1;in vec2 t2;" \
    "flat out vec3 sa;flat out vec3 sb;flat out vec3 sc;" \
    "flat out vec3 na;flat out vec3 nb;flat out vec3 nc;" \
    "flat out vec2 ua;flat out vec2 ub;flat out vec2 uc;" \
    "flat out vec4 info;flat out float depth_scale;" \
    "float d3(vec3 a,vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}" \
    "vec3 place(vec3 p){" \
    "vec3 r=world[0].xyz*p.x+world[1].xyz*p.y+world[2].xyz*p.z+world[3].xyz-eye.xyz;" \
    "return vec3(destination.z*0.5+d3(r,camera_right.xyz)*projection.x," \
    "destination.w*0.5-d3(r,camera_up.xyz)*projection.x,d3(r,camera_forward.xyz));}" \
    "vec3 turn(vec3 n){return normal_world[0].xyz*n.x+normal_world[1].xyz*n.y+" \
    "normal_world[2].xyz*n.z;}" \
    "float edge(vec2 a,vec2 b,vec2 p){return (b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x);}" \
    "void main(){" \
    "vec3 s0=place(p0),s1=place(p1),s2=place(p2);" \
    "vec3 m0=turn(n0),m1=turn(n1),m2=turn(n2);" \
    "vec2 q0=t0+uv_translation.xy,q1=t1+uv_translation.xy,q2=t2+uv_translation.xy;" \
    "float area=edge(s0.xy,s1.xy,s2.xy);bool back=area>0.0;" \
    "float state=(area==0.0||(back&&uv_translation.z<0.5))?0.0:(back?2.0:1.0);" \
    "if(area<0.0){vec3 t=s1;s1=s2;s2=t;t=m1;m1=m2;m2=t;vec2 u=q1;q1=q2;q2=u;area=-area;}" \
    "vec2 slope=vec2(((s1.z-s0.z)*(s2.y-s0.y)-(s2.z-s0.z)*(s1.y-s0.y))/area," \
    "((s1.x-s0.x)*(s2.z-s0.z)-(s2.x-s0.x)*(s1.z-s0.z))/area);" \
    "sa=s0;sb=s1;sc=s2;na=m0;nb=m1;nc=m2;ua=q0;ub=q1;uc=q2;" \
    "info=vec4(1.0/area,state,slope);depth_scale=projection.y;" \
    "vec2 lo=min(min(s0.xy,s1.xy),s2.xy),hi=max(max(s0.xy,s1.xy),s2.xy);" \
    "vec2 limit=destination.zw+4.0;" \
    "lo=clamp(floor(lo)-1.0,vec2(-4.0),limit);hi=clamp(ceil(hi)+1.0,vec2(-4.0),limit);" \
    "vec2 c=vec2((gl_VertexID&1)!=0?hi.x:lo.x,(gl_VertexID&2)!=0?hi.y:lo.y);" \
    "gl_Position=state==0.0?vec4(2.0,2.0,2.0,1.0):" \
    "vec4(c.x/target.x*2.0-1.0,1.0-c.y/target.y*2.0,0.0,1.0);}"

#define SCENE_FRAGMENT \
    "uniform sampler2D atlas;uniform sampler2D lut;" \
    "uniform vec4 light;uniform vec4 forward;uniform vec4 right;uniform vec4 up;" \
    "uniform vec4 thresholds;uniform vec4 band_shadow;uniform vec4 band_base;" \
    "uniform vec4 band_highlight;uniform vec4 rim;uniform vec4 material;" \
    "uniform vec4 outline;uniform vec4 flags;uniform vec4 atlas_step;" \
    "flat in vec3 sa;flat in vec3 sb;flat in vec3 sc;" \
    "flat in vec3 na;flat in vec3 nb;flat in vec3 nc;" \
    "flat in vec2 ua;flat in vec2 ub;flat in vec2 uc;" \
    "flat in vec4 info;flat in float depth_scale;out vec4 frag_color;" \
    "float edge(vec2 a,vec2 b,vec2 p){return (b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x);}" \
    "bool top_left(vec2 a,vec2 b){float dy=b.y-a.y;return dy<0.0||(dy==0.0&&b.x>a.x);}" \
    "float table(int row,int i){return texelFetch(lut,ivec2(i,row),0).r;}" \
    "int wrap(int a,int size,bool repeat){return repeat?(a%size+size)%size:clamp(a,0,size-1);}" \
    "vec4 texel(ivec2 q,ivec2 size,int modes){" \
    "q=ivec2(wrap(q.x,size.x,(modes&1)!=0),wrap(q.y,size.y,(modes&2)!=0));" \
    "ivec4 b=ivec4(floor(texelFetch(atlas,q,0)*255.0+0.5));" \
    "return vec4(table(1,b.x),table(1,b.y),table(1,b.z),table(2,b.w));}" \
    "vec4 sample_atlas(vec2 c){ivec2 size=textureSize(atlas,0);int modes=int(atlas_step.w);" \
    "c.x=(modes&1)!=0?c.x-floor(c.x):clamp(c.x,0.0,1.0);" \
    "c.y=(modes&2)!=0?c.y-floor(c.y):clamp(c.y,0.0,1.0);" \
    "vec2 pixel=c*vec2(size);if((modes&4)==0)return texel(ivec2(pixel),size,modes);" \
    "pixel-=vec2(0.5);ivec2 base=ivec2(floor(pixel));vec2 f=pixel-vec2(base);" \
    "vec4 top=texel(base,size,modes)*(1.0-f.x)+texel(base+ivec2(1,0),size,modes)*f.x;" \
    "vec4 bottom=texel(base+ivec2(0,1),size,modes)*(1.0-f.x)+" \
    "texel(base+ivec2(1,1),size,modes)*f.x;" \
    "return top*(1.0-f.y)+bottom*f.y;}" \
    "void main(){if(info.y<0.5)discard;" \
    "vec2 p=vec2(gl_FragCoord.x,light.w-gl_FragCoord.y);" \
    "float e0=edge(sb.xy,sc.xy,p),e1=edge(sc.xy,sa.xy,p),e2=edge(sa.xy,sb.xy,p);" \
    "if(e0<0.0||(e0==0.0&&!top_left(sb.xy,sc.xy)))discard;" \
    "if(e1<0.0||(e1==0.0&&!top_left(sc.xy,sa.xy)))discard;" \
    "if(e2<0.0||(e2==0.0&&!top_left(sa.xy,sb.xy)))discard;" \
    "float w0=e0*info.x,w1=e1*info.x,w2=e2*info.x;" \
    "float depth=sa.z*w0+sb.z*w1+sc.z*w2;if(!(depth>0.0))discard;" \
    "vec3 n=na*w0+nb*w1+nc*w2;" \
    "float big=max(abs(n.x),max(abs(n.y),abs(n.z)));if(!(big>0.0))discard;" \
    "n/=big;n/=sqrt(n.x*n.x+n.y*n.y+n.z*n.z);if(info.y>1.5)n=-n;" \
    "vec4 color;" \
    "if(thresholds.w>0.5){" \
    "float x=n.x*right.x+n.y*right.y+n.z*right.z,y=n.x*up.x+n.y*up.y+n.z*up.z;" \
    "float dx=x+0.22,dy=y-0.26,r2=dx*dx+dy*dy;" \
    "vec3 band=r2<0.28?band_highlight.rgb:(r2<0.82?band_base.rgb:band_shadow.rgb);" \
    "dx=(x+0.34)/0.15;dy=(y-0.40)/0.20;float spot=dx*dx+dy*dy;" \
    "dx=(x+0.06)/0.065;dy=(y-0.60)/0.075;" \
    "bool white=spot<=1.0||dx*dx+dy*dy<=1.0;float hi=thresholds.w>1.5?1.0:0.78;" \
    "color=vec4(white?vec3(hi):band,1.0);" \
    "}else{" \
    "vec2 uv=ua*w0+ub*w1+uc*w2;vec4 tx=vec4(1.0);" \
    "if(flags.x>0.5)tx=sample_atlas(uv);" \
    "if(atlas_step.z>0.5){float a=tx.a;" \
    "a=max(a,sample_atlas(uv+vec2(-2.0*atlas_step.x,0.0)).a);" \
    "a=max(a,sample_atlas(uv+vec2(2.0*atlas_step.x,0.0)).a);" \
    "a=max(a,sample_atlas(uv+vec2(0.0,-2.0*atlas_step.y)).a);" \
    "a=max(a,sample_atlas(uv+vec2(0.0,2.0*atlas_step.y)).a);" \
    "color=vec4(1.0,1.0,1.0,a);" \
    "}else{" \
    "float il=n.x*light.x+n.y*light.y+n.z*light.z;" \
    "vec3 band=il<thresholds.x?band_shadow.rgb:(il<thresholds.y?band_base.rgb:band_highlight.rgb);" \
    "vec3 lin=clamp(material.rgb*tx.rgb*band,0.0,1.0);" \
    "float facing=abs(n.x*forward.x+n.y*forward.y+n.z*forward.z);" \
    "if(thresholds.z>0.0&&1.0-facing>=thresholds.z)lin=clamp(lin+rim.rgb,0.0,1.0);" \
    "color=vec4(lin,flags.y>0.5?material.a*tx.a:1.0);}}" \
    "if(color.a<=0.0)discard;" \
    "gl_FragDepth=depth*depth_scale;" \
    "if(flags.w<1.5)frag_color=vec4(color.rgb*color.a,color.a);" \
    "else if(flags.w<2.5)frag_color=vec4(n,outline.x);" \
    "else frag_color=vec4(depth,info.z,info.w,1.0);}"

static sg_shader raster_shader(const char *fragment_gl, const char *fragment_es,
                               int views, const char *const *names, int resolve)
{
    static const char vertex_gl[] = "#version 330\n" RASTER_VERTEX;
    static const char vertex_es[] = "#version 300 es\nprecision highp float;\n" RASTER_VERTEX;
    int es = sg_query_backend() == SG_BACKEND_GLES3;
    sg_shader_desc d = {
        .vertex_func.source = es ? vertex_es : vertex_gl,
        .fragment_func.source = es ? fragment_es : fragment_gl,
        .attrs[0] = {.base_type = SG_SHADERATTRBASETYPE_FLOAT, .glsl_name = "position"},
        .uniform_blocks[0] = {.stage = SG_SHADERSTAGE_FRAGMENT, .size = resolve ? 64 : 32,
            .glsl_uniforms = {
                {.glsl_name = "geom", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "edge", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = resolve ? "clipr" : NULL, .type = resolve ? SG_UNIFORMTYPE_FLOAT4 : SG_UNIFORMTYPE_INVALID},
                {.glsl_name = resolve ? "ink" : NULL, .type = resolve ? SG_UNIFORMTYPE_FLOAT4 : SG_UNIFORMTYPE_INVALID}}},
        .samplers[0] = {.stage = SG_SHADERSTAGE_FRAGMENT, .sampler_type = SG_SAMPLERTYPE_NONFILTERING}
    };
    for (int i = 0; i < views; ++i) {
        d.views[i].texture = (sg_shader_texture_view){.stage = SG_SHADERSTAGE_FRAGMENT,
            .image_type = SG_IMAGETYPE_2D, .sample_type = SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT};
        d.texture_sampler_pairs[i] = (sg_shader_texture_sampler_pair){
            .stage = SG_SHADERSTAGE_FRAGMENT, .view_slot = i, .sampler_slot = 0,
            .glsl_name = names[i]};
    }
    return sg_make_shader(&d);
}

static sg_shader raster_scene_shader(void)
{
    static const char vertex_gl[] = "#version 330\n" SCENE_VERTEX;
    static const char vertex_es[] = "#version 300 es\nprecision highp float;precision highp int;\n"
        SCENE_VERTEX;
    static const char fragment_gl[] = "#version 330\n" SCENE_FRAGMENT;
    static const char fragment_es[] = "#version 300 es\nprecision highp float;precision highp int;"
        "precision highp sampler2D;\n" SCENE_FRAGMENT;
    static const char *const attributes[9] = {"p0", "p1", "p2", "n0", "n1", "n2", "t0", "t1", "t2"};
    int es = sg_query_backend() == SG_BACKEND_GLES3;
    sg_shader_desc d = {
        .vertex_func.source = es ? vertex_es : vertex_gl,
        .fragment_func.source = es ? fragment_es : fragment_gl,
        .uniform_blocks[0] = {.stage = SG_SHADERSTAGE_VERTEX, .size = sizeof(mesh_vertex_params_t),
            .glsl_uniforms = {
                {.glsl_name = "world", .type = SG_UNIFORMTYPE_MAT4},
                {.glsl_name = "normal_world", .type = SG_UNIFORMTYPE_MAT4},
                {.glsl_name = "eye", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "camera_right", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "camera_up", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "camera_forward", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "destination", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "target", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "projection", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "uv_translation", .type = SG_UNIFORMTYPE_FLOAT4}}},
        .uniform_blocks[1] = {.stage = SG_SHADERSTAGE_FRAGMENT, .size = sizeof(mesh_fragment_params_t),
            .glsl_uniforms = {
                {.glsl_name = "light", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "forward", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "right", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "up", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "thresholds", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "band_shadow", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "band_base", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "band_highlight", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "rim", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "material", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "outline", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "flags", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "atlas_step", .type = SG_UNIFORMTYPE_FLOAT4}}},
        .views[0].texture = {.stage = SG_SHADERSTAGE_FRAGMENT, .image_type = SG_IMAGETYPE_2D,
            .sample_type = SG_IMAGESAMPLETYPE_FLOAT},
        .views[1].texture = {.stage = SG_SHADERSTAGE_FRAGMENT, .image_type = SG_IMAGETYPE_2D,
            .sample_type = SG_IMAGESAMPLETYPE_UNFILTERABLE_FLOAT},
        .samplers[0] = {.stage = SG_SHADERSTAGE_FRAGMENT, .sampler_type = SG_SAMPLERTYPE_FILTERING},
        .samplers[1] = {.stage = SG_SHADERSTAGE_FRAGMENT, .sampler_type = SG_SAMPLERTYPE_NONFILTERING},
        .texture_sampler_pairs[0] = {.stage = SG_SHADERSTAGE_FRAGMENT, .view_slot = 0,
            .sampler_slot = 0, .glsl_name = "atlas"},
        .texture_sampler_pairs[1] = {.stage = SG_SHADERSTAGE_FRAGMENT, .view_slot = 1,
            .sampler_slot = 1, .glsl_name = "lut"}
    };
    for (int i = 0; i < 9; ++i) {
        d.attrs[i].base_type = SG_SHADERATTRBASETYPE_FLOAT;
        d.attrs[i].glsl_name = attributes[i];
    }
    return sg_make_shader(&d);
}

/* 0 opaque colour, 1 blended colour (premultiplied, depth tested only),
 * 2 surface (depth written for every drawn primitive). */
static sg_pipeline raster_scene_pipeline(const rmgui_gpu_mesh_raster_t *r, int variant)
{
    return sg_make_pipeline(&(sg_pipeline_desc){
        .shader = r->scene_shader,
        .layout.buffers[0] = {.stride = 96, .step_func = SG_VERTEXSTEP_PER_INSTANCE},
        .layout.attrs = {
            {.offset = 0, .format = SG_VERTEXFORMAT_FLOAT3},
            {.offset = 12, .format = SG_VERTEXFORMAT_FLOAT3},
            {.offset = 24, .format = SG_VERTEXFORMAT_FLOAT3},
            {.offset = 36, .format = SG_VERTEXFORMAT_FLOAT3},
            {.offset = 48, .format = SG_VERTEXFORMAT_FLOAT3},
            {.offset = 60, .format = SG_VERTEXFORMAT_FLOAT3},
            {.offset = 72, .format = SG_VERTEXFORMAT_FLOAT2},
            {.offset = 80, .format = SG_VERTEXFORMAT_FLOAT2},
            {.offset = 88, .format = SG_VERTEXFORMAT_FLOAT2}
        },
        .primitive_type = SG_PRIMITIVETYPE_TRIANGLE_STRIP,
        .cull_mode = SG_CULLMODE_NONE,
        .depth = {.pixel_format = SG_PIXELFORMAT_DEPTH, .compare = SG_COMPAREFUNC_LESS,
                  .write_enabled = variant != 1},
        .sample_count = 1,
        .colors[0] = {
            .pixel_format = SG_PIXELFORMAT_RGBA32F,
            .blend = {
                .enabled = variant == 1,
                .src_factor_rgb = SG_BLENDFACTOR_ONE,
                .dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .src_factor_alpha = SG_BLENDFACTOR_ONE,
                .dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA
            }
        },
        .label = "rmgui-gpu-mesh-raster-scene"
    });
}

/* Per triangle, in primitive order: three positions, three normals, three
 * texture coordinates (96 bytes). */
static int raster_instances(rmgui_gpu_mesh_raster_t *r)
{
    const rmgui_mesh_render_model_t *m = r->mesh->model;
    uint64_t triangles = m->triangle_count;
    if (triangles > SIZE_MAX / 96) return 0;
    r->first = calloc((size_t)m->primitive_count + 1, sizeof *r->first);
    float *data = malloc(triangles ? (size_t)triangles * 96 : 96);
    if (!r->first || !data) { free(data); return 0; }
    memset(data, 0, triangles ? (size_t)triangles * 96 : 96);
    uint64_t t = 0;
    for (uint32_t p = 0; p < m->primitive_count; ++p) {
        const rmgui_mesh_primitive_t *primitive = &m->primitives[p];
        r->first[p] = (uint32_t)t;
        for (uint32_t i = 0; i + 2 < primitive->index_count; i += 3, ++t) {
            if (t >= triangles) { free(data); return 0; }
            float *record = data + t * 24;
            for (uint32_t k = 0; k < 3; ++k) {
                const rmgui_mesh_vertex_t *v = &m->vertices[
                    rmgui_mesh_render_index(m, primitive->first_index + i + k)];
                memcpy(record + 3 * k, v->position, sizeof v->position);
                memcpy(record + 9 + 3 * k, v->normal, sizeof v->normal);
                memcpy(record + 18 + 2 * k, v->uv, sizeof v->uv);
            }
        }
    }
    r->instances = sg_make_buffer(&(sg_buffer_desc){
        .data = {data, triangles ? (size_t)triangles * 96 : 96},
        .label = "rmgui-gpu-mesh-raster-triangles"});
    free(data);
    return 1;
}

static float raster_encode_byte(float linear)
{
    float value = linear < 0 ? 0 : (linear > 1 ? 1 : linear);
    float encoded = value <= 0.0031308f ? 12.92f * value :
                    1.055f * powf(value, 1.0f / 2.4f) - 0.055f;
    encoded = encoded < 0 ? 0 : (encoded > 1 ? 1 : encoded);
    return floorf(encoded * 255.0f + 0.5f);
}

/* Smallest binary32 whose CPU quantisation reaches each byte value, so the
 * resolve pass never depends on the device's pow() accuracy. */
static void raster_thresholds(float table[256])
{
    for (int byte = 1; byte < 256; ++byte) {
        uint32_t low = 0, high = 0x3f800000u;
        while (low < high) {
            uint32_t middle = low + (high - low) / 2;
            float candidate;
            memcpy(&candidate, &middle, sizeof candidate);
            if (raster_encode_byte(candidate) >= (float)byte) high = middle; else low = middle + 1;
        }
        memcpy(&table[byte - 1], &low, sizeof table[0]);
    }
    table[255] = 3.0e38f;
}

static size_t raster_bytes(const rmgui_gpu_mesh_raster_desc_t *d)
{
    uint64_t w = (uint64_t)d->max_width * (uint64_t)d->max_supersample;
    uint64_t h = (uint64_t)d->max_height * (uint64_t)d->max_supersample;
    if (w > (1u << 20) || h > (1u << 20)) return SIZE_MAX;
    uint64_t per_sample = 16 + 4 + (d->max_outline_width ? 16 + 16 + 4 : 0);
    uint64_t total = w * h * per_sample + (uint64_t)d->max_width * (uint64_t)d->max_height * 4 + 1024;
    return total > SIZE_MAX ? SIZE_MAX : (size_t)total;
}

rmgui_gpu_result_t rmgui_gpu_mesh_raster_query(const rmgui_gpu_mesh_t *g,
                                               const rmgui_gpu_mesh_raster_desc_t *d,
                                               rmgui_gpu_mesh_raster_caps_t *out)
{
    if (!g || !d || !out || !g->model->large || d->max_width <= 0 || d->max_height <= 0 ||
        (d->max_supersample != 1 && d->max_supersample != 2 && d->max_supersample != 4) ||
        d->max_outline_width < 0 || d->max_outline_width > 4) return RMGUI_GPU_E_ARGS;
    if (!sg_isvalid()) return RMGUI_GPU_E_STATE;
    *out = (rmgui_gpu_mesh_raster_caps_t){0};
    sg_backend backend = sg_query_backend();
    if (backend != SG_BACKEND_GLCORE && backend != SG_BACKEND_GLES3)
        out->missing |= RMGUI_GPU_MESH_RASTER_NEEDS_BACKEND;
    sg_pixelformat_info float_color = sg_query_pixelformat(SG_PIXELFORMAT_RGBA32F);
    if (!float_color.render || !sg_query_pixelformat(SG_PIXELFORMAT_R32F).sample ||
        !sg_query_pixelformat(SG_PIXELFORMAT_RGBA8).render)
        out->missing |= RMGUI_GPU_MESH_RASTER_NEEDS_FLOAT_TARGET;
    int blended = 0;
    for (uint32_t i = 0; i < g->model->material_count; ++i)
        blended |= g->model->materials[i].blend != 0;
    if (blended && !float_color.blend) out->missing |= RMGUI_GPU_MESH_RASTER_NEEDS_FLOAT_BLEND;
    if (!sg_query_pixelformat(SG_PIXELFORMAT_DEPTH).depth)
        out->missing |= RMGUI_GPU_MESH_RASTER_NEEDS_DEPTH_TARGET;
    out->max_side = sg_query_limits().max_image_size_2d;
    if ((int64_t)d->max_width * d->max_supersample > out->max_side ||
        (int64_t)d->max_height * d->max_supersample > out->max_side)
        out->missing |= RMGUI_GPU_MESH_RASTER_NEEDS_SIZE;
    out->bytes = raster_bytes(d) + (size_t)g->model->triangle_count * 96;
    if (d->memory_limit && out->bytes > d->memory_limit)
        out->missing |= RMGUI_GPU_MESH_RASTER_NEEDS_MEMORY;
    return RMGUI_GPU_OK;
}

static int raster_image(sg_image *image, sg_view *attachment, sg_view *texture,
                        int width, int height, sg_pixel_format format, int depth)
{
    *image = sg_make_image(&(sg_image_desc){.width = width, .height = height,
        .pixel_format = format, .usage.color_attachment = !depth,
        .usage.depth_stencil_attachment = depth != 0});
    if (depth) *attachment = sg_make_view(&(sg_view_desc){.depth_stencil_attachment.image = *image});
    else *attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = *image});
    if (texture) *texture = sg_make_view(&(sg_view_desc){.texture.image = *image});
    return sg_query_image_state(*image) == SG_RESOURCESTATE_VALID &&
           sg_query_view_state(*attachment) == SG_RESOURCESTATE_VALID &&
           (!texture || sg_query_view_state(*texture) == SG_RESOURCESTATE_VALID);
}

static void raster_release(rmgui_gpu_mesh_raster_t *r)
{
    if (!r) return;
    if (sg_isvalid()) {
        const sg_view views[] = {r->color_attachment, r->color_texture, r->depth_attachment,
            r->normal_attachment, r->normal_texture, r->slope_attachment, r->slope_texture,
            r->seeds_attachment, r->seeds_texture, r->tile_attachment, r->tile_texture,
            r->lut_texture};
        for (size_t i = 0; i < sizeof views / sizeof views[0]; ++i)
            if (views[i].id) sg_destroy_view(views[i]);
        const sg_image images[] = {r->color, r->depth, r->normal, r->slope, r->seeds, r->tile, r->lut};
        for (size_t i = 0; i < sizeof images / sizeof images[0]; ++i)
            if (images[i].id) sg_destroy_image(images[i]);
        if (r->seed_pipeline.id) sg_destroy_pipeline(r->seed_pipeline);
        if (r->resolve_pipeline.id) sg_destroy_pipeline(r->resolve_pipeline);
        if (r->seed_shader.id) sg_destroy_shader(r->seed_shader);
        if (r->resolve_shader.id) sg_destroy_shader(r->resolve_shader);
        for (int i = 0; i < 3; ++i)
            if (r->scene_pipelines[i].id) sg_destroy_pipeline(r->scene_pipelines[i]);
        if (r->scene_shader.id) sg_destroy_shader(r->scene_shader);
        if (r->triangle.id) sg_destroy_buffer(r->triangle);
        if (r->instances.id) sg_destroy_buffer(r->instances);
        if (r->sampler.id) sg_destroy_sampler(r->sampler);
    }
    free(r->first); free(r->world); free(r->uv_offset); free(r->visible);
    free(r);
}

void rmgui_gpu_mesh_raster_destroy(rmgui_gpu_mesh_raster_t *r)
{
    raster_release(r);
}

rmgui_gpu_result_t rmgui_gpu_mesh_raster_create(rmgui_gpu_mesh_raster_t **out,
                                                rmgui_gpu_mesh_t *g,
                                                const rmgui_gpu_mesh_raster_desc_t *d)
{
    if (!out || !g || !d) return RMGUI_GPU_E_ARGS;
    rmgui_gpu_mesh_raster_caps_t caps;
    rmgui_gpu_result_t result = rmgui_gpu_mesh_raster_query(g, d, &caps);
    if (result != RMGUI_GPU_OK) return result;
    if (sg_query_pass_state() != SG_PASSSTATE_NONE || !mesh_resources_valid(g))
        return RMGUI_GPU_E_STATE;
    if (caps.missing & (RMGUI_GPU_MESH_RASTER_NEEDS_SIZE | RMGUI_GPU_MESH_RASTER_NEEDS_MEMORY))
        return RMGUI_GPU_E_LIMIT;
    if (caps.missing) return RMGUI_GPU_E_BACKEND;
    rmgui_gpu_mesh_raster_t *r = calloc(1, sizeof *r);
    if (!r) return RMGUI_GPU_E_BACKEND;
    r->mesh = g; r->desc = *d; r->outline = d->max_outline_width > 0;
    const rmgui_mesh_render_model_t *m = g->model;
    r->world = malloc((size_t)m->node_count * sizeof *r->world);
    r->visible = malloc(m->node_count);
    r->uv_offset = malloc(((size_t)m->primitive_count + 1) * sizeof *r->uv_offset);
    if (!r->world || !r->visible || !r->uv_offset) goto fail;
    int ws = d->max_width * d->max_supersample, hs = d->max_height * d->max_supersample;
    if (!raster_image(&r->color, &r->color_attachment, &r->color_texture, ws, hs,
                      SG_PIXELFORMAT_RGBA32F, 0) ||
        !raster_image(&r->depth, &r->depth_attachment, NULL, ws, hs, SG_PIXELFORMAT_DEPTH, 1) ||
        !raster_image(&r->tile, &r->tile_attachment, &r->tile_texture, d->max_width,
                      d->max_height, SG_PIXELFORMAT_RGBA8, 0)) goto fail;
    if (r->outline &&
        (!raster_image(&r->normal, &r->normal_attachment, &r->normal_texture, ws, hs,
                       SG_PIXELFORMAT_RGBA32F, 0) ||
         !raster_image(&r->slope, &r->slope_attachment, &r->slope_texture, ws, hs,
                       SG_PIXELFORMAT_RGBA32F, 0) ||
         !raster_image(&r->seeds, &r->seeds_attachment, &r->seeds_texture, ws, hs,
                       SG_PIXELFORMAT_RGBA8, 0))) goto fail;
    float tables[3][256];
    raster_thresholds(tables[0]);
    for (int i = 0; i < 256; ++i) {
        tables[1][i] = mesh_decode((uint8_t)i);
        tables[2][i] = (float)i / 255.0f;
    }
    r->lut = sg_make_image(&(sg_image_desc){.width = 256, .height = 3,
        .pixel_format = SG_PIXELFORMAT_R32F, .data = SG_RANGE(tables)});
    r->lut_texture = sg_make_view(&(sg_view_desc){.texture.image = r->lut});
    static const float vertices[] = {-1, -1, 3, -1, -1, 3};
    r->triangle = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(vertices)});
    r->sampler = sg_make_sampler(&(sg_sampler_desc){.min_filter = SG_FILTER_NEAREST,
        .mag_filter = SG_FILTER_NEAREST, .wrap_u = SG_WRAP_CLAMP_TO_EDGE,
        .wrap_v = SG_WRAP_CLAMP_TO_EDGE});
    static const char *const seed_names[] = {"normals", "depths"};
    static const char *const resolve_names[] = {"colors", "normals", "depths", "seeds", "encode_lut"};
    r->seed_shader = raster_shader("#version 330\n" RASTER_SEED_FRAGMENT,
        "#version 300 es\nprecision highp float;precision highp int;precision highp sampler2D;\n"
        RASTER_SEED_FRAGMENT, 2, seed_names, 0);
    r->resolve_shader = raster_shader("#version 330\n" RASTER_RESOLVE_FRAGMENT,
        "#version 300 es\nprecision highp float;precision highp int;precision highp sampler2D;\n"
        RASTER_RESOLVE_FRAGMENT, 5, resolve_names, 1);
    r->seed_pipeline = sg_make_pipeline(&(sg_pipeline_desc){.shader = r->seed_shader,
        .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2, .sample_count = 1,
        .depth.pixel_format = SG_PIXELFORMAT_NONE, .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8});
    r->resolve_pipeline = sg_make_pipeline(&(sg_pipeline_desc){.shader = r->resolve_shader,
        .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2, .sample_count = 1,
        .depth.pixel_format = SG_PIXELFORMAT_NONE, .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8});
    if (sg_query_image_state(r->lut) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(r->lut_texture) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(r->triangle) != SG_RESOURCESTATE_VALID ||
        sg_query_sampler_state(r->sampler) != SG_RESOURCESTATE_VALID ||
        sg_query_shader_state(r->seed_shader) != SG_RESOURCESTATE_VALID ||
        sg_query_shader_state(r->resolve_shader) != SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(r->seed_pipeline) != SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(r->resolve_pipeline) != SG_RESOURCESTATE_VALID) goto fail;
    r->scene_shader = raster_scene_shader();
    if (!raster_instances(r) ||
        sg_query_buffer_state(r->instances) != SG_RESOURCESTATE_VALID ||
        sg_query_shader_state(r->scene_shader) != SG_RESOURCESTATE_VALID) goto fail;
    for (int i = 0; i < 3; ++i) {
        r->scene_pipelines[i] = raster_scene_pipeline(r, i);
        if (sg_query_pipeline_state(r->scene_pipelines[i]) != SG_RESOURCESTATE_VALID) goto fail;
    }
    *out = r;
    return RMGUI_GPU_OK;
fail:
    raster_release(r);
    return RMGUI_GPU_E_BACKEND;
}

static int raster_resources_valid(const rmgui_gpu_mesh_raster_t *r)
{
    const sg_image images[] = {r->color, r->depth, r->tile, r->lut};
    for (size_t i = 0; i < sizeof images / sizeof images[0]; ++i)
        if (sg_query_image_state(images[i]) != SG_RESOURCESTATE_VALID) return 0;
    if (r->outline &&
        (sg_query_image_state(r->normal) != SG_RESOURCESTATE_VALID ||
         sg_query_image_state(r->slope) != SG_RESOURCESTATE_VALID ||
         sg_query_image_state(r->seeds) != SG_RESOURCESTATE_VALID)) return 0;
    for (int i = 0; i < 3; ++i)
        if (sg_query_pipeline_state(r->scene_pipelines[i]) != SG_RESOURCESTATE_VALID) return 0;
    return sg_query_pipeline_state(r->seed_pipeline) == SG_RESOURCESTATE_VALID &&
           sg_query_pipeline_state(r->resolve_pipeline) == SG_RESOURCESTATE_VALID &&
           sg_query_buffer_state(r->triangle) == SG_RESOURCESTATE_VALID &&
           sg_query_buffer_state(r->instances) == SG_RESOURCESTATE_VALID &&
           mesh_resources_valid(r->mesh);
}

static void raster_submit(rmgui_gpu_mesh_raster_t *r, int mode, const mesh_draw_t *draw,
                          int blend, const rmgui_mesh_primitive_t *primitive,
                          mesh_vertex_params_t *v, mesh_fragment_params_t *f)
{
    rmgui_gpu_mesh_t *g = r->mesh;
    f->flags[3] = (float)(mode + 1);
    sg_apply_pipeline(r->scene_pipelines[mode ? 2 : !!blend]);
    sg_apply_bindings(&(sg_bindings){
        .vertex_buffers[0] = r->instances,
        .vertex_buffer_offsets[0] = (int)(r->first[draw->primitive] * 96u),
        .views[0] = g->atlas_view, .views[1] = r->lut_texture,
        .samplers[0] = g->sampler, .samplers[1] = r->sampler
    });
    sg_apply_uniforms(0, &(sg_range){v, sizeof *v});
    sg_apply_uniforms(1, &(sg_range){f, sizeof *f});
    sg_draw(0, 4, (int)(primitive->index_count / 3));
}

static int raster_unchanged(const rmgui_gpu_mesh_raster_t *r,
                            const rmgui_mesh_large_instance_t *instance, int width, int height,
                            rmgui_rect_t clip, const rmgui_mesh_camera_t *camera,
                            const rmgui_mesh_style_t *style)
{
    const rmgui_mesh_render_model_t *m = r->mesh->model;
    return r->valid && r->width == width && r->height == height &&
        !memcmp(&r->clip, &clip, sizeof clip) && !memcmp(&r->camera, camera, sizeof *camera) &&
        !memcmp(&r->style, style, sizeof *style) &&
        !memcmp(r->world, instance->world, (size_t)m->node_count * sizeof *r->world) &&
        !memcmp(r->visible, instance->visible, m->node_count) &&
        (!m->primitive_count || !memcmp(r->uv_offset, instance->uv_offset,
                                       (size_t)m->primitive_count * sizeof *r->uv_offset));
}

static void raster_pass(rmgui_gpu_mesh_raster_t *r, int mode, int ws, int hs,
                        const rmgui_mesh_render_instance_t *pose,
                        const rmgui_mesh_style_t *style, mesh_plan_t *plan)
{
    sg_view target = mode == 0 ? r->color_attachment :
                     mode == 1 ? r->normal_attachment : r->slope_attachment;
    mesh_begin_target(target, r->depth_attachment);
    sg_apply_viewport(0, 0, ws, hs, false);
    sg_apply_scissor_rect(0, 0, ws, hs, false);
    mesh_submit_plan(r->mesh, pose, style, plan, r, mode);
    sg_end_pass();
}

static void raster_fullscreen(rmgui_gpu_mesh_raster_t *r, sg_view target, sg_pipeline pipeline,
                              int width, int height, const sg_view *views, int view_count,
                              const float *uniforms, size_t uniform_bytes)
{
    sg_bindings bindings = {.vertex_buffers[0] = r->triangle, .samplers[0] = r->sampler};
    for (int i = 0; i < view_count; ++i) bindings.views[i] = views[i];
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = target, .action.colors[0] = {
        .load_action = SG_LOADACTION_CLEAR, .clear_value = {0, 0, 0, 0}}});
    sg_apply_pipeline(pipeline);
    sg_apply_viewport(0, 0, width, height, false);
    sg_apply_scissor_rect(0, 0, width, height, false);
    sg_apply_bindings(&bindings);
    sg_apply_uniforms(0, &(sg_range){uniforms, uniform_bytes});
    sg_draw(0, 3, 1);
    sg_end_pass();
}

rmgui_gpu_result_t rmgui_gpu_mesh_raster_prepare(rmgui_gpu_mesh_raster_t *r,
                                                 const rmgui_mesh_large_instance_t *instance,
                                                 int width, int height, rmgui_rect_t clip,
                                                 const rmgui_mesh_camera_t *camera,
                                                 const rmgui_mesh_style_t *style,
                                                 int *rendered)
{
    if (!r || !camera || !style || !rendered || width <= 0 || height <= 0 ||
        width > r->desc.max_width || height > r->desc.max_height ||
        !mesh_large_instance_matches(r->mesh, instance) || !mesh_style_valid(style) ||
        style->supersample > r->desc.max_supersample) return RMGUI_GPU_E_ARGS;
    *rendered = 0;
    if (!sg_isvalid() || sg_query_pass_state() != SG_PASSSTATE_NONE) return RMGUI_GPU_E_STATE;
    if (!raster_resources_valid(r)) return RMGUI_GPU_E_BACKEND;
    /* The mesh owns the immutable geometry upload; the remaining inputs must
     * match the snapshot of a successfully validated and rendered tile. */
    if (raster_unchanged(r, instance, width, height, clip, camera, style)) return RMGUI_GPU_OK;
    rmgui_gpu_mesh_t *g = r->mesh;
    int ws = width * style->supersample, hs = height * style->supersample;
    rmgui_mesh_render_instance_t pose = mesh_large_pose(instance);
    rmgui_gpu_frame_t frame = {ws, hs};
    mesh_plan_t plan;
    rmgui_gpu_result_t planned = mesh_plan(g, &pose, &frame, (rmgui_rect_t){0, 0, ws, hs},
                                           width, height, camera, style, &plan);
    if (planned != RMGUI_GPU_OK) return planned;
    plan.f.light[3] = (float)hs;
    int outline = style->outline_width > 0 && plan.outline_alpha > 0;
    if (outline && (!r->outline || style->outline_width > r->desc.max_outline_width))
        return RMGUI_GPU_E_ARGS;
    mesh_sort_blended(g, &plan);
    raster_pass(r, 0, ws, hs, &pose, style, &plan);
    if (outline) {
        raster_pass(r, 1, ws, hs, &pose, style, &plan);
        raster_pass(r, 2, ws, hs, &pose, style, &plan);
    }
    float tolerance = fmaxf(camera->scale * 0.002f, 1.5f / plan.v.projection[0]);
    int interior = width >= 48 && height >= 48;
    if (outline) {
        float uniforms[8] = {(float)ws, (float)hs, (float)style->supersample, 0,
                             0, tolerance, 0, 0};
        const sg_view views[] = {r->normal_texture, r->slope_texture};
        raster_fullscreen(r, r->seeds_attachment, r->seed_pipeline, ws, hs, views, 2,
                          uniforms, sizeof uniforms);
    }
    int64_t x0 = clip.x > 0 ? clip.x : 0, y0 = clip.y > 0 ? clip.y : 0;
    int64_t x1 = (int64_t)clip.x + clip.w < width ? (int64_t)clip.x + clip.w : width;
    int64_t y1 = (int64_t)clip.y + clip.h < height ? (int64_t)clip.y + clip.h : height;
    if (clip.w <= 0 || clip.h <= 0 || x0 >= x1 || y0 >= y1) x0 = y0 = x1 = y1 = 0;
    float ink[4] = {mesh_decode(style->outline.r), mesh_decode(style->outline.g),
                    mesh_decode(style->outline.b), (float)plan.outline_alpha / 255.0f};
    float uniforms[16] = {(float)ws, (float)hs, (float)style->supersample, 0,
        (float)(style->outline_width * style->supersample), tolerance,
        outline ? (interior ? 2.0f : 1.0f) : 0.0f, 0,
        (float)x0, (float)y0, (float)x1, (float)y1, ink[0], ink[1], ink[2], ink[3]};
    const sg_view views[] = {r->color_texture, outline ? r->normal_texture : r->color_texture,
        outline ? r->slope_texture : r->color_texture,
        outline ? r->seeds_texture : r->color_texture, r->lut_texture};
    raster_fullscreen(r, r->tile_attachment, r->resolve_pipeline, width, height, views, 5,
                      uniforms, sizeof uniforms);
    const rmgui_mesh_render_model_t *m = g->model;
    memcpy(r->world, instance->world, (size_t)m->node_count * sizeof *r->world);
    memcpy(r->visible, instance->visible, m->node_count);
    if (m->primitive_count)
        memcpy(r->uv_offset, instance->uv_offset, (size_t)m->primitive_count * sizeof *r->uv_offset);
    r->camera = *camera; r->style = *style; r->clip = clip;
    r->width = width; r->height = height; r->valid = 1;
    *rendered = 1;
    return RMGUI_GPU_OK;
}

rmgui_gpu_result_t rmgui_gpu_mesh_raster_tile(const rmgui_gpu_mesh_raster_t *r,
                                              rmgui_gpu_mesh_raster_tile_t *out)
{
    if (!r || !out) return RMGUI_GPU_E_ARGS;
    if (!r->valid) return RMGUI_GPU_E_STATE;
    *out = (rmgui_gpu_mesh_raster_tile_t){.image = r->tile, .view = r->tile_texture,
        .width = r->width, .height = r->height, .v_up = 0};
    return RMGUI_GPU_OK;
}
