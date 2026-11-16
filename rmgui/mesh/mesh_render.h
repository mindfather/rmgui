#ifndef RMGUI_MESH_RENDER_H
#define RMGUI_MESH_RENDER_H

#include "mesh_large.h"

typedef struct {
    uint32_t node_count, mesh_count, primitive_count, material_count;
    uint32_t vertex_count, index_count, triangle_count, draw_count, channel_count;
    const rmgui_mesh_vertex_t *vertices;
    const uint16_t *indices16;
    const uint32_t *indices32;
    const rmgui_mesh_primitive_t *primitives;
    const rmgui_mesh_material_t *materials;
    const rmgui_mesh_node_t *nodes;
    rmgui_fb_t atlas;
    int atlas_repeat_u, atlas_repeat_v, atlas_linear, large;
    const void *owner;
    size_t owner_size;
} rmgui_mesh_render_model_t;

typedef struct {
    const float (*world)[16];
    const float (*uv)[2];
    const float (*uv_offset)[2];
    const uint8_t *visible;
    const void *owner;
    size_t owner_size;
} rmgui_mesh_render_instance_t;

#define RMGUI_RENDER_MODEL_FIELDS(m) \
    .node_count = (m)->node_count, .mesh_count = (m)->mesh_count, \
    .primitive_count = (m)->primitive_count, .material_count = (m)->material_count, \
    .vertex_count = (m)->vertex_count, .index_count = (m)->index_count, \
    .triangle_count = (m)->triangle_count, .draw_count = (m)->draw_count, \
    .channel_count = (m)->channel_count, .vertices = (m)->vertices, \
    .primitives = (m)->primitives, .materials = (m)->materials, \
    .nodes = (m)->nodes, .atlas = (m)->atlas, .owner = (m), .owner_size = (m)->storage_size

static inline rmgui_mesh_render_model_t rmgui_mesh_render_legacy(const rmgui_mesh_model_t *m)
{
    return (rmgui_mesh_render_model_t){RMGUI_RENDER_MODEL_FIELDS(m), .indices16 = m->indices};
}

static inline rmgui_mesh_render_model_t rmgui_mesh_render_large(const rmgui_mesh_large_model_t *m)
{
    return (rmgui_mesh_render_model_t){RMGUI_RENDER_MODEL_FIELDS(m), .indices32 = m->indices,
        .atlas_repeat_u = m->atlas_repeat_u, .atlas_repeat_v = m->atlas_repeat_v,
        .atlas_linear = m->atlas_linear, .large = 1};
}

static inline uint32_t rmgui_mesh_render_index(const rmgui_mesh_render_model_t *m, uint32_t i)
{
    return m->large ? m->indices32[i] : m->indices16[i];
}

static inline uint8_t rmgui_mesh_render_outline_alpha(uint8_t alpha, int width, int height)
{
    int side = width < height ? width : height;
    if (side >= 48) return alpha;
    if (side <= 32) return 0;
    int fade = side - 32;
    return (uint8_t)(((unsigned)alpha * (unsigned)(fade * fade) + 128u) / 256u);
}

#undef RMGUI_RENDER_MODEL_FIELDS
#endif
