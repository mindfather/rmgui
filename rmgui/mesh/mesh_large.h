/* Caller-owned GLB scenes with 32-bit geometry indices. */
#ifndef RMGUI_MESH_LARGE_H
#define RMGUI_MESH_LARGE_H

#include "mesh.h"


/* Immutable loaded scene. Arrays, names and keys borrow this caller-owned,
 * aligned storage_size-byte buffer; atlas pixels alone are library-owned.
 * Release before reuse. A loaded header cannot be relocated by copying. */
typedef struct {
    uint32_t node_count, mesh_count, primitive_count, material_count;
    uint32_t vertex_count, index_count, triangle_count, draw_count, channel_count;
    float duration;
    size_t storage_size;
    rmgui_mesh_vertex_t *vertices;
    uint32_t *indices;
    rmgui_mesh_primitive_t *primitives;
    rmgui_mesh_material_t *materials;
    rmgui_mesh_node_t *nodes;
    rmgui_mesh_channel_t *channels;
    rmgui_fb_t atlas;
    int atlas_repeat_u, atlas_repeat_v, atlas_linear;
} rmgui_mesh_large_model_t;

/* Mutable caller-owned pose borrowing a live large model. UV offsets are
 * uniform per primitive; visibility is inherited through parent nodes. */
typedef struct {
    const rmgui_mesh_large_model_t *model;
    size_t storage_size;
    float (*world)[16], (*scratch)[16];
    float (*uv_offset)[2];
    uint8_t *visible;
} rmgui_mesh_large_instance_t;

/* Validate and report complete aligned model storage bytes. NULL limits uses
 * integer representation ceilings; failure preserves *model_bytes. */
rmgui_mesh_result_t rmgui_mesh_large_measure(const uint8_t *bytes, size_t length,
                                           const rmgui_mesh_limits_t *limits,
                                           size_t *model_bytes);
/* Load transactionally into caller-owned max_align_t-aligned storage including
 * the header. Atlas pixels alone are retained allocations. Supports the u16
 * subset plus u32 indices, repeat wrapping and nearest/linear sampling. */
rmgui_mesh_result_t rmgui_mesh_large_load(rmgui_mesh_large_model_t *out,
                                        size_t storage_size,
                                        const uint8_t *bytes, size_t length,
                                        const rmgui_mesh_limits_t *limits);
/* Release the atlas and zero the header; NULL is safe. */
void rmgui_mesh_large_release(rmgui_mesh_large_model_t *model);
/* Return complete aligned instance buffer bytes, or zero on overflow/NULL. */
size_t rmgui_mesh_large_instance_size(const rmgui_mesh_large_model_t *model);
/* Set rest pose in caller-owned max_align_t-aligned storage including header.
 * Model must be loader-validated and immutable. No allocation; failure preserves
 * the header and published pose, while scratch storage is unspecified. Do not
 * relocate a loaded instance by copying its header. */
rmgui_mesh_result_t rmgui_mesh_large_instance_init(rmgui_mesh_large_instance_t *out,
                                                 size_t storage_size,
                                                 const rmgui_mesh_large_model_t *model);
/* Return the index of an exact node name, or -1 for no match/NULL inputs. */
int rmgui_mesh_large_node_find(const rmgui_mesh_large_model_t *model, const char *name);
/* Evaluate embedded Hover in finite seconds; loop wraps, otherwise clamps.
 * Preserve visibility/UV offsets. No allocation; failure preserves the published
 * pose, while scratch storage is unspecified. */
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
