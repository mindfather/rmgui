/* Bounded heap-backed GLB scenes with 32-bit geometry indices. */
#ifndef RMGUI_MESH_LARGE_H
#define RMGUI_MESH_LARGE_H

#include "mesh.h"

/* Maximum triangles, exported vertices and input bytes in a large scene. */
#define RMGUI_MESH_LARGE_MAX_TRIANGLES 65536
#define RMGUI_MESH_LARGE_MAX_VERTICES 131072
#define RMGUI_MESH_LARGE_MAX_BYTES 8388608

/* Immutable loaded scene. Geometry and atlas are owned allocations; release
 * before reusing the record. Counts bound every array; do not mutate data. */
typedef struct {
    uint32_t node_count, mesh_count, primitive_count, material_count;
    uint32_t vertex_count, index_count, triangle_count, draw_count, channel_count;
    float duration;
    rmgui_mesh_vertex_t *vertices;
    uint32_t *indices;
    rmgui_mesh_primitive_t primitives[RMGUI_MESH_MAX_PRIMITIVES];
    rmgui_mesh_material_t materials[RMGUI_MESH_MAX_MATERIALS];
    rmgui_mesh_node_t nodes[RMGUI_MESH_MAX_NODES];
    rmgui_mesh_channel_t channels[RMGUI_MESH_MAX_CHANNELS];
    rmgui_fb_t atlas;
    int atlas_repeat_u, atlas_repeat_v, atlas_linear;
} rmgui_mesh_large_model_t;

/* Mutable caller-owned pose borrowing a live large model. UV offsets are
 * uniform per primitive; visibility is inherited through parent nodes. */
typedef struct {
    const rmgui_mesh_large_model_t *model;
    float world[RMGUI_MESH_MAX_NODES][16];
    float uv_offset[RMGUI_MESH_MAX_PRIMITIVES][2];
    uint8_t visible[RMGUI_MESH_MAX_NODES];
} rmgui_mesh_large_instance_t;

/* Validate a GLB and report sizeof(rmgui_mesh_large_model_t). Temporary
 * bounded allocations are released; failure leaves *model_bytes unchanged. */
rmgui_mesh_result_t rmgui_mesh_large_measure(const uint8_t *bytes, size_t length,
                                           size_t *model_bytes);
/* Load into an unowned record. Retain exact-sized geometry and atlas storage;
 * failure preserves *out. Supports the legacy subset plus u32 indices,
 * CLAMP_TO_EDGE/REPEAT and nearest/linear base-level sampling (no mipmaps). */
rmgui_mesh_result_t rmgui_mesh_large_load(rmgui_mesh_large_model_t *out,
                                        const uint8_t *bytes, size_t length);
/* Release all retained allocations and zero a loaded/zero record; NULL safe. */
void rmgui_mesh_large_release(rmgui_mesh_large_model_t *model);
/* Set the rest pose, all nodes visible and UV offsets zero. No allocation;
 * failure preserves *out. */
rmgui_mesh_result_t rmgui_mesh_large_instance_init(rmgui_mesh_large_instance_t *out,
                                                 const rmgui_mesh_large_model_t *model);
/* Return the index of an exact node name, or -1 for no match/NULL inputs. */
int rmgui_mesh_large_node_find(const rmgui_mesh_large_model_t *model, const char *name);
/* Evaluate embedded Hover in finite seconds; loop wraps, otherwise clamps.
 * Preserve visibility/UV offsets. No allocation; failure preserves the pose. */
rmgui_mesh_result_t rmgui_mesh_large_sample(rmgui_mesh_large_instance_t *instance,
                                          float seconds, int loop);
/* Override a valid node's visibility; failure preserves the pose. */
rmgui_mesh_result_t rmgui_mesh_large_visible(rmgui_mesh_large_instance_t *instance,
                                           int node, int visible);
/* Clamp the badge count to 0..99 and update digit UV offsets/visibility.
 * Missing named badge nodes returns UNSUPPORTED without changing the pose. */
rmgui_mesh_result_t rmgui_mesh_large_badge(rmgui_mesh_large_instance_t *instance,
                                         int count);

#endif /* RMGUI_MESH_LARGE_H */
