#ifndef RMGUI_MESH_LARGE_H
#define RMGUI_MESH_LARGE_H

#include "mesh.h"

typedef struct {
    uint32_t node_count, mesh_count, primitive_count, material_count;
    uint32_t vertex_count, index_count, triangle_count, draw_count, channel_count;
    uint32_t clip_count;
    size_t storage_size;
    rmgui_mesh_vertex_t *vertices;
    uint32_t *indices;
    rmgui_mesh_primitive_t *primitives;
    rmgui_mesh_material_t *materials;
    rmgui_mesh_node_t *nodes;
    rmgui_mesh_channel_t *channels;
    rmgui_mesh_clip_t *clips;
    rmgui_fb_t atlas;
    int atlas_repeat_u, atlas_repeat_v, atlas_linear;
} rmgui_mesh_large_model_t;

typedef struct {
    const rmgui_mesh_large_model_t *model;
    size_t storage_size;
    float (*world)[16], (*scratch)[16];
    float (*uv_offset)[2];
    uint8_t *visible;
} rmgui_mesh_large_instance_t;

rmgui_mesh_result_t rmgui_mesh_large_measure(const uint8_t *bytes, size_t length,
                                           const rmgui_mesh_limits_t *limits,
                                           size_t *model_bytes);
rmgui_mesh_result_t rmgui_mesh_large_load(rmgui_mesh_large_model_t *out,
                                        size_t storage_size,
                                        const uint8_t *bytes, size_t length,
                                        const rmgui_mesh_limits_t *limits);
void rmgui_mesh_large_release(rmgui_mesh_large_model_t *model);
size_t rmgui_mesh_large_instance_size(const rmgui_mesh_large_model_t *model);
rmgui_mesh_result_t rmgui_mesh_large_instance_init(rmgui_mesh_large_instance_t *out,
                                                 size_t storage_size,
                                                 const rmgui_mesh_large_model_t *model);
int rmgui_mesh_large_node_find(const rmgui_mesh_large_model_t *model, const char *name);
int rmgui_mesh_large_clip_find(const rmgui_mesh_large_model_t *model, const char *name);
rmgui_mesh_result_t rmgui_mesh_large_sample_clip(rmgui_mesh_large_instance_t *instance,
                                                int clip, float seconds, int loop);
rmgui_mesh_result_t rmgui_mesh_large_visible(rmgui_mesh_large_instance_t *instance,
                                           int node, int visible);
rmgui_mesh_result_t rmgui_mesh_large_badge(rmgui_mesh_large_instance_t *instance,
                                         int count);

#endif /* RMGUI_MESH_LARGE_H */
