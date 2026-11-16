/* Caller-owned GLB scenes, shareable geometry and caller-owned poses. */
#ifndef RMGUI_MESH_H
#define RMGUI_MESH_H

#include <stddef.h>
#include <stdint.h>
#include "fb.h"

/* Optional hostile-input budgets. Zero means the representation's ceiling.
 * GLB lengths and geometry counts are uint32_t; node, mesh and material
 * indices and draw counts are int and cannot exceed INT_MAX. Triangles are
 * limited to UINT32_MAX / 3 by the index count. PNG dimensions fit int and
 * decoded RGBA bytes fit size_t. name_bytes includes the NUL terminator.
 * Budgets bound input work; callers must choose safe recursion/JSON budgets
 * for untrusted documents. The u16 API exports at most
 * UINT16_MAX + 1 vertices. JSON tokens use unsigned indices, reserving zero
 * and an end sentinel (at most UINT_MAX - 2 tokens). All arena byte sizes
 * must fit size_t; GPU draw index counts additionally fit int. */
typedef struct {
    size_t bytes, json_bytes, json_tokens, json_depth, json_members;
    size_t views, accessors, nodes, meshes, primitives, materials;
    size_t vertices, triangles, channels, keys, name_bytes;
    size_t png_bytes, png_dimension, png_pixels;
} rmgui_mesh_limits_t;

/* Stable results: success, malformed bytes, unsupported glTF feature,
 * exceeded budget, invalid caller argument, insufficient storage, allocation
 * failure. Every failure leaves published records and destination pixels intact;
 * caller scratch contents are unspecified. */
typedef enum {
    /* Operation completed. */
    RMGUI_MESH_OK = 0,
    /* Malformed GLB/JSON/data, or an unrenderable pose. */
    RMGUI_MESH_INVALID = -1,
    /* Valid syntax using a feature outside the supported glTF subset. */
    RMGUI_MESH_UNSUPPORTED = -2,
    /* A documented byte, geometry, tree or animation budget was exceeded. */
    RMGUI_MESH_LIMIT = -3,
    /* NULL, nonfinite or otherwise invalid caller argument. */
    RMGUI_MESH_ARGUMENT = -4,
    /* Caller-provided record or scratch storage is too small. */
    RMGUI_MESH_STORAGE = -5,
    /* A temporary loader allocation failed; PNG decode refusal is INVALID. */
    RMGUI_MESH_MEMORY = -6
} rmgui_mesh_result_t;

/* Renderer-independent vertex: local position, normal and atlas UV. */
typedef struct {
    float position[3], normal[3], uv[2];
} rmgui_mesh_vertex_t;

/* Triangle-list range; indices are absolute offsets into model.vertices.
 * mesh identifies the glTF mesh used by a node; material -1 is opaque white. */
typedef struct {
    uint32_t first_vertex, vertex_count, first_index, index_count;
    int material, mesh;
} rmgui_mesh_primitive_t;

/* Linear RGBA factor; blend selects straight-alpha blending, textured selects
 * the model's sole nearest-sampled PNG atlas. Other materials are opaque. */
typedef struct {
    float color[4];
    int double_sided, blend, textured;
} rmgui_mesh_material_t;

/* Local TRS, normalized XYZW quaternion and int parent/mesh indices (-1 for
 * none). The UTF-8 name borrows storage within the caller's model buffer. */
typedef struct {
    float translation[3], rotation[4], scale[3];
    int parent, mesh;
    const char *name;
} rmgui_mesh_node_t;

/* Animation path values for translation, XYZW rotation and scale. */
typedef enum {
    /* Three-component local translation. */
    RMGUI_MESH_TRANSLATION,
    /* Four-component normalized XYZW local quaternion. */
    RMGUI_MESH_ROTATION,
    /* Three-component local axis scale. */
    RMGUI_MESH_SCALE
} rmgui_mesh_path_t;

/* Strictly increasing finite seconds; STEP when step is nonzero, otherwise
 * linear vectors/shortest-path normalized slerp. Arrays borrow model storage. */
typedef struct {
    int node, step;
    rmgui_mesh_path_t path;
    uint32_t key_count;
    float *times;
    float (*values)[4];
} rmgui_mesh_channel_t;

/* Immutable after loading. All arrays/names/keys borrow the caller's aligned
 * buffer of storage_size bytes, including this header. Atlas pixels alone
 * are library-owned. Do not copy the header to relocate a loaded model.
 * Counts bound all valid entries; draw_count counts scene instances. */
typedef struct {
    uint32_t node_count, mesh_count, primitive_count, material_count;
    uint32_t vertex_count, index_count, triangle_count, draw_count, channel_count;
    float duration;
    size_t storage_size;
    rmgui_mesh_vertex_t *vertices;
    uint16_t *indices;
    rmgui_mesh_primitive_t *primitives;
    rmgui_mesh_material_t *materials;
    rmgui_mesh_node_t *nodes;
    rmgui_mesh_channel_t *channels;
    rmgui_fb_t atlas;
} rmgui_mesh_model_t;

/* Mutable pose borrowing a live immutable model. Column-major world matrices
 * transform column vectors; UVs are a private copy. Visibility is inherited
 * through parents. Different instances may be evaluated/painted independently. */
typedef struct {
    const rmgui_mesh_model_t *model;
    size_t storage_size;
    float (*world)[16], (*scratch)[16];
    float (*uv)[2];
    uint8_t *visible;
} rmgui_mesh_instance_t;

/* Validate and report complete caller model buffer bytes. NULL limits selects
 * representation ceilings; nonzero budgets refuse with LIMIT. Temporary heap
 * allocations are released. Output is unchanged on failure. */
rmgui_mesh_result_t rmgui_mesh_measure(const uint8_t *bytes, size_t length,
                                       const rmgui_mesh_limits_t *limits,
                                       size_t *model_bytes);
/* Decode into caller-owned max_align_t-aligned storage including the header.
 * Pass the measured size as storage_size. Temporary heap storage and PNG
 * decoding allocate; atlas pixels are the sole retained allocation.
 * Refusal preserves the entire caller buffer. NULL limits means type ceilings.
 * One default scene, triangle lists, f32 attributes/u16 indices, TRS,
 * optional Hover LINEAR/STEP animation and one embedded PNG are supported.
 * Textures require explicit CLAMP_TO_EDGE wrapping and nearest filtering;
 * NEAREST_MIPMAP_NEAREST deliberately samples base-level NEAREST (no mipmaps),
 * and omitted filter modes select nearest. Skins, sparse data, external URIs,
 * required extensions and other sampler modes are refused.
 * Named BadgeDigitOnes/Tens meshes must be unshared, with U in [0,1] confined
 * to one atlas cell per primitive; unsupported badge layouts are refused.
 * Embedded PNG decoding inherits image.h's trusted-compressed-stream contract;
 * the loader additionally applies the caller's PNG budgets. */
rmgui_mesh_result_t rmgui_mesh_load(rmgui_mesh_model_t *out, size_t storage_size,
                                    const uint8_t *bytes, size_t length,
                                    const rmgui_mesh_limits_t *limits);
/* Release the atlas and zero a loaded or zero-initialized model. NULL is safe. */
void rmgui_mesh_release(rmgui_mesh_model_t *model);
/* Return complete aligned instance buffer bytes, or zero on overflow/NULL. */
size_t rmgui_mesh_instance_size(const rmgui_mesh_model_t *model);
/* Initialize a caller-owned max_align_t-aligned instance buffer at rest.
 * The model must be loader-validated and immutable. No allocation. Failure
 * preserves the header and published pose; scratch storage is unspecified.
 * The loaded instance cannot be relocated by copying its header. */
rmgui_mesh_result_t rmgui_mesh_instance_init(rmgui_mesh_instance_t *out,
                                             size_t storage_size,
                                             const rmgui_mesh_model_t *model);
/* Find an exact node name, or return -1 for no match/NULL inputs. */
int rmgui_mesh_node_find(const rmgui_mesh_model_t *model, const char *name);
/* Evaluate Hover from the rest TRS without resetting visibility or UVs.
 * Finite time seconds clamps to [0,duration], or wraps if loop != 0.
 * A loop seam maps exactly to the start pose. Rotation components within
 * 1e-6 of zero snap to zero before normalization, making full-turn endpoints
 * exact. No animation means rest pose; a zero-duration single-key animation
 * evaluates its keyed pose at every time. No allocation; failure leaves the
 * published instance unchanged; its scratch array is unspecified. */
rmgui_mesh_result_t rmgui_mesh_sample(rmgui_mesh_instance_t *instance,
                                      float seconds, int loop);
/* Override one node's visibility; hidden parents hide descendants at paint.
 * Refuses an invalid node without changing the instance. */
rmgui_mesh_result_t rmgui_mesh_visible(rmgui_mesh_instance_t *instance,
                                       int node, int visible);
/* Clamp count to 0..99; zero hides NotificationBadge, one digit hides tens.
 * Set private digit U=(digit+local_u)/10 preserving V and immutable model UVs.
 * Refuses a model lacking the three named badge nodes without mutation. */
rmgui_mesh_result_t rmgui_mesh_badge(rmgui_mesh_instance_t *instance, int count);

#endif /* RMGUI_MESH_H */
