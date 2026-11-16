#include "gpu_mesh.h"
#include "../mesh/mesh_render.h"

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

struct rmgui_gpu_mesh {
    rmgui_mesh_render_model_t view;
    const rmgui_mesh_render_model_t *model;
    mesh_bounds_t bounds;
    float *depths;
    uint8_t *projected;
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
    int draw_count, active, encode_output, surface_mode;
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
    free(g);
}

/* Private retained-mesh surface output: 0 restores color, 1 writes normal/material,
 * 2 depth/slopes. Material tags occupy exact binary32 integers, so this private
 * surface format accepts at most 2^24 - 2 materials. Called outside passes. */
int rmgui__gpu_mesh_surface_mode(rmgui_gpu_mesh_t *g, int mode)
{
    if (!g || mode < 0 || mode > 2 || sg_query_pass_state() != SG_PASSSTATE_NONE ||
        (mode && g->model->material_count > 16777214u)) return -1;
    if (mode)
        for (int i = 0; i < 2; ++i) {
            if (!g->surface_pipelines[i].id) {
                sg_pipeline_desc p = sg_query_pipeline_desc(g->pipelines[i]);
                p.colors[0].pixel_format = SG_PIXELFORMAT_RGBA32F;
                g->surface_pipelines[i] = sg_make_pipeline(&p);
            }
            if (sg_query_pipeline_state(g->surface_pipelines[i]) != SG_RESOURCESTATE_VALID) return -1;
        }
    g->surface_mode = mode;
    return 0;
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
        if (!g->depths || !g->projected) goto fail;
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
        .data.mip_levels[0] = {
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
        sg_pipeline_desc pipeline = {
            .shader = g->shader,
            .layout.buffers[0].stride = sizeof(rmgui_mesh_vertex_t),
            .layout.attrs = {
                {.offset = offsetof(rmgui_mesh_vertex_t, position), .format = SG_VERTEXFORMAT_FLOAT3},
                {.offset = offsetof(rmgui_mesh_vertex_t, normal), .format = SG_VERTEXFORMAT_FLOAT3},
                {.offset = offsetof(rmgui_mesh_vertex_t, uv), .format = SG_VERTEXFORMAT_FLOAT2}
            },
            .index_type = model->large ? SG_INDEXTYPE_UINT32 : SG_INDEXTYPE_UINT16,
            .face_winding = SG_FACEWINDING_CCW,
            .cull_mode = i == 4 ? SG_CULLMODE_FRONT : (i % 2 ? SG_CULLMODE_NONE : SG_CULLMODE_BACK),
            .depth = {.pixel_format = d->depth_format, .compare = SG_COMPAREFUNC_LESS,
                      .write_enabled = i < 2},
            .sample_count = d->sample_count,
            .colors[0] = {
                .pixel_format = d->color_format,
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
        g->pipelines[i] = sg_make_pipeline(&pipeline);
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

static int mesh_depth_valid(const rmgui_gpu_mesh_t *g,
    const rmgui_mesh_render_instance_t *instance, int node, uint32_t index,
    const mesh_vertex_params_t *v, float *depth)
{
    const float *position=g->model->vertices[index].position,*world=instance->world[node];
    float relative[3];
    for (unsigned i=0;i<3;++i)
        relative[i]=world[i]*position[0]+world[4+i]*position[1]+
            world[8+i]*position[2]+world[12+i]-v->eye[i];
    *depth=mesh_dot(relative,v->forward);
    return isfinite(*depth) && *depth>0;
}

static int mesh_collect(rmgui_gpu_mesh_t *g, const rmgui_mesh_render_instance_t *instance,
                        mesh_vertex_params_t *v)
{
    const rmgui_mesh_render_model_t *m = g->model;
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
    g->draw_count = 0;
    for (uint32_t node = 0; node < m->node_count; ++node) {
        int visible = mesh_visible(g, instance, (int)node);
        int bounded=mesh_projection_bounded(g,(int)node,instance,v);
        if (g->projected) memset(g->projected, 0, m->vertex_count);
        for (uint32_t p = 0; p < m->primitive_count; ++p) {
            const rmgui_mesh_primitive_t *primitive = &m->primitives[p];
            if (primitive->mesh != m->nodes[node].mesh) continue;
            float mean = 0;
            int needs_mean = !m->large || mesh_material(m, (int)p)->blend;
            for (uint32_t j = 0; j < primitive->index_count; ++j) {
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
                maximum_depth = fmaxf(maximum_depth, depth);
                if (needs_mean) mean += depth / (float)primitive->index_count;
            }
            if (!isfinite(mean)) return 0;
            if (!visible || !primitive->index_count) continue;
            if ((uint32_t)g->draw_count >= m->draw_count) return 0;
            mesh_draw_t *draw = &g->draws[g->draw_count++];
            *draw = (mesh_draw_t){(int)node, (int)p, mean};
        }
    }
    v->projection[1] = maximum_depth > 0 ? 0.99f / maximum_depth : 1;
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

static void mesh_submit(rmgui_gpu_mesh_t *g, const rmgui_mesh_render_instance_t *instance,
                        const mesh_draw_t *draw, int hull, int width,
                        mesh_vertex_params_t *v, mesh_fragment_params_t *f)
{
    const rmgui_mesh_material_t *material = mesh_material(g->model, draw->primitive);
    const rmgui_mesh_primitive_t *primitive = &g->model->primitives[draw->primitive];
    memcpy(v->world, instance->world[draw->node], sizeof v->world);
    memset(v->normal_world, 0, sizeof v->normal_world);
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 3; ++row)
            v->normal_world[col * 4 + row] = g->normals[draw->node][col * 3 + row];
    v->normal_world[15] = 1;
    memcpy(v->uv_translation, g->uv_translation[draw->primitive], sizeof(float) * 2);
    v->projection[2] = hull ? (float)width : 0;
    memcpy(f->material, material->color, sizeof f->material);
    f->flags[0] = material->textured ? (g->model->large ? 2.0f : 1.0f) : 0.0f;
    f->flags[1] = (float)!!material->blend;
    f->flags[2] = (float)hull;
    if (g->surface_mode) {
        f->flags[3] = (float)(g->surface_mode + 1);
        f->outline[0] = (float)primitive->material + 2.0f;
    }
    const char *name = g->model->nodes[draw->node].name;
    f->atlas_step[2] = material->textured && material->blend &&
        (!strcmp(name, "BadgeDigitOnes") || !strcmp(name, "BadgeDigitTens"));
    int pipeline = hull ? 4 : (!!material->blend * 2 + !!material->double_sided);
    sg_apply_pipeline(g->surface_mode ? g->surface_pipelines[pipeline] : g->pipelines[pipeline]);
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
    uint8_t outline_alpha = rmgui_mesh_render_outline_alpha(style->outline.a, dst.w, dst.h);
    mesh_vertex_params_t v = {0};
    mesh_fragment_params_t f = {0};
    if (!mesh_camera(camera, style, &v, &f)) return RMGUI_GPU_E_ARGS;
    v.destination[0] = (float)dst.x;
    v.destination[1] = (float)dst.y;
    v.destination[2] = (float)dst.w;
    v.destination[3] = (float)dst.h;
    v.target[0] = (float)g->frame.pass_w;
    v.target[1] = (float)g->frame.pass_h;
    v.projection[0] = (float)dst.h / camera->scale;
    v.projection[2] = outline_alpha ? (float)style->outline_width : 0;
    if (!isfinite(v.projection[0]) || v.projection[0] <= 0 || !mesh_collect(g, instance, &v))
        return RMGUI_GPU_E_ARGS;
    rmgui_rect_t visible = mesh_clip(dst, clip, &g->frame);
    if (visible.w <= 0 || visible.h <= 0) return RMGUI_GPU_OK;
    mesh_style_params(g, style, &f);
    f.outline[3] = (float)outline_alpha / 255.0f;
    sg_apply_viewport(0, 0, g->frame.pass_w, g->frame.pass_h, true);
    sg_apply_scissor_rect(visible.x, visible.y, visible.w, visible.h, true);
    for (int i = 0; i < g->draw_count; ++i)
        if (!mesh_material(g->model, g->draws[i].primitive)->blend)
            mesh_submit(g, instance, &g->draws[i], 0, 0, &v, &f);
    if (!g->surface_mode && style->outline_width && outline_alpha)
        for (int i = 0; i < g->draw_count; ++i)
            if (!mesh_material(g->model, g->draws[i].primitive)->blend)
                mesh_submit(g, instance, &g->draws[i], 1, style->outline_width, &v, &f);
    for (int i = 1; i < g->draw_count; ++i) {
        mesh_draw_t draw = g->draws[i];
        int j = i;
        while (j > 0 && g->draws[j - 1].depth < draw.depth) {
            g->draws[j] = g->draws[j - 1];
            --j;
        }
        g->draws[j] = draw;
    }
    for (int i = 0; i < g->draw_count; ++i)
        if (!g->surface_mode && mesh_material(g->model, g->draws[i].primitive)->blend)
            mesh_submit(g, instance, &g->draws[i], 0, 0, &v, &f);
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

rmgui_gpu_result_t rmgui_gpu_mesh_large_draw(rmgui_gpu_mesh_t *g,
                                             const rmgui_mesh_large_instance_t *instance,
                                             rmgui_rect_t dst, rmgui_rect_t clip,
                                             const rmgui_mesh_camera_t *camera,
                                             const rmgui_mesh_style_t *style)
{
    if (!g || !instance || !g->model->large || instance->model != g->model->owner)
        return RMGUI_GPU_E_ARGS;
    rmgui_mesh_render_instance_t pose = {
        .world = (const float (*)[16])instance->world, .uv_offset = (const float (*)[2])instance->uv_offset,
        .visible = instance->visible, .owner = instance, .owner_size = instance->storage_size
    };
    return mesh_draw(g, &pose, dst, clip, camera, style);
}

void rmgui_gpu_mesh_end(rmgui_gpu_mesh_t *g)
{
    if (g) g->active = 0;
}
