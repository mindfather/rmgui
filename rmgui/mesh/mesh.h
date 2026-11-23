#ifndef RMGUI_MESH_H
#define RMGUI_MESH_H

#include <stddef.h>
#include <stdint.h>
#include "fb.h"

typedef struct {
    size_t bytes, json_bytes, json_tokens, json_depth, json_members;
    size_t views, accessors, nodes, meshes, primitives, materials;
    size_t vertices, triangles, channels, keys, name_bytes;
    size_t png_bytes, png_dimension, png_pixels;
    size_t clips, total_keys;
} rmgui_mesh_limits_t;

typedef enum {
    RMGUI_MESH_OK = 0,
    RMGUI_MESH_INVALID = -1,
    RMGUI_MESH_UNSUPPORTED = -2,
    RMGUI_MESH_LIMIT = -3,
    RMGUI_MESH_ARGUMENT = -4,
    RMGUI_MESH_STORAGE = -5,
    RMGUI_MESH_MEMORY = -6
} rmgui_mesh_result_t;

typedef struct {
    float position[3], normal[3], uv[2];
} rmgui_mesh_vertex_t;

typedef struct {
    uint32_t first_vertex, vertex_count, first_index, index_count;
    int material, mesh;
} rmgui_mesh_primitive_t;

typedef struct {
    float color[4];
    int double_sided, blend, textured;
} rmgui_mesh_material_t;

typedef struct {
    float translation[3], rotation[4], scale[3];
    int parent, mesh;
    const char *name;
} rmgui_mesh_node_t;

typedef enum {
    RMGUI_MESH_TRANSLATION,
    RMGUI_MESH_ROTATION,
    RMGUI_MESH_SCALE
} rmgui_mesh_path_t;

typedef struct {
    int node, step;
    rmgui_mesh_path_t path;
    uint32_t key_count;
    float *times;
    float (*values)[4];
} rmgui_mesh_channel_t;

typedef struct {
    const char *name; /* NULL if omitted; name_length excludes the terminator. */
    size_t name_length;
    uint32_t first_channel, channel_count;
    float duration;
} rmgui_mesh_clip_t;

enum { RMGUI_MESH_REST = -2 };

typedef struct {
    uint32_t node_count, mesh_count, primitive_count, material_count;
    uint32_t vertex_count, index_count, triangle_count, draw_count, channel_count;
    uint32_t clip_count;
    size_t storage_size;
    rmgui_mesh_vertex_t *vertices;
    uint16_t *indices;
    rmgui_mesh_primitive_t *primitives;
    rmgui_mesh_material_t *materials;
    rmgui_mesh_node_t *nodes;
    rmgui_mesh_channel_t *channels;
    rmgui_mesh_clip_t *clips;
    rmgui_fb_t atlas;
} rmgui_mesh_model_t;

typedef struct {
    const rmgui_mesh_model_t *model;
    size_t storage_size;
    float (*world)[16], (*scratch)[16];
    float (*uv)[2];
    uint8_t *visible;
} rmgui_mesh_instance_t;

rmgui_mesh_result_t rmgui_mesh_measure(const uint8_t *bytes, size_t length,
                                       const rmgui_mesh_limits_t *limits,
                                       size_t *model_bytes);
rmgui_mesh_result_t rmgui_mesh_load(rmgui_mesh_model_t *out, size_t storage_size,
                                    const uint8_t *bytes, size_t length,
                                    const rmgui_mesh_limits_t *limits);
void rmgui_mesh_release(rmgui_mesh_model_t *model);
size_t rmgui_mesh_instance_size(const rmgui_mesh_model_t *model);
rmgui_mesh_result_t rmgui_mesh_instance_init(rmgui_mesh_instance_t *out,
                                             size_t storage_size,
                                             const rmgui_mesh_model_t *model);
int rmgui_mesh_node_find(const rmgui_mesh_model_t *model, const char *name);
int rmgui_mesh_clip_find(const rmgui_mesh_model_t *model, const char *name);
rmgui_mesh_result_t rmgui_mesh_sample_clip(rmgui_mesh_instance_t *instance,
                                          int clip, float seconds, int loop);
rmgui_mesh_result_t rmgui_mesh_visible(rmgui_mesh_instance_t *instance,
                                       int node, int visible);
rmgui_mesh_result_t rmgui_mesh_badge(rmgui_mesh_instance_t *instance, int count);

#endif /* RMGUI_MESH_H */
