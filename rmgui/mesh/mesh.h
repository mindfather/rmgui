/* mesh.h — bounded GLB scenes, shareable geometry and caller-owned poses. */
#ifndef RMGUI_MESH_H
#define RMGUI_MESH_H

#include <stddef.h>
#include <stdint.h>
#include "fb.h"

/* Maximum nodes and parent-chain depth in an accepted scene. */
#define RMGUI_MESH_MAX_NODES 32
/* Maximum mesh objects and triangle primitives in an accepted scene. */
#define RMGUI_MESH_MAX_PRIMITIVES 16
/* Maximum distinct materials in an accepted scene. */
#define RMGUI_MESH_MAX_MATERIALS 8
/* Maximum triangles across all mesh primitives, before node instancing. */
#define RMGUI_MESH_MAX_TRIANGLES 4096
/* Maximum exported vertices across all primitives. */
#define RMGUI_MESH_MAX_VERTICES 8192
/* Maximum channels in the single optional Hover animation. */
#define RMGUI_MESH_MAX_CHANNELS 16
/* Maximum samples in each animation channel. */
#define RMGUI_MESH_MAX_KEYS 64
/* Maximum UTF-8 name storage including the terminating zero. */
#define RMGUI_MESH_NAME_SIZE 96
/* Maximum GLB byte length. JSON additionally accepts at most 128 KiB,
 * depth 32, 16383 tokens and 256 members per object. Bufferview/accessor
 * tables each accept 128 records. Embedded PNG bytes are capped at 1 MiB,
 * dimensions at 1024 per axis, and decoded pixels at 1048576. */
#define RMGUI_MESH_MAX_BYTES 2097152

/* Stable results: success, malformed bytes, unsupported glTF feature,
 * exceeded budget, invalid caller argument, insufficient storage, allocation
 * failure. Every failure leaves output records and destination pixels intact. */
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

/* Local TRS, normalized XYZW quaternion, parent index (-1 for a root), glTF
 * mesh index (-1 for a group), and a zero-terminated UTF-8 name. */
typedef struct {
    float translation[3], rotation[4], scale[3];
    int parent, mesh;
    char name[RMGUI_MESH_NAME_SIZE];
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

/* A bounded channel; strictly increasing finite seconds, STEP when step is
 * nonzero, otherwise linear vectors/shortest-path normalized slerp rotations. */
typedef struct {
    int node, step;
    rmgui_mesh_path_t path;
    uint32_t key_count;
    float times[RMGUI_MESH_MAX_KEYS];
    float values[RMGUI_MESH_MAX_KEYS][4];
} rmgui_mesh_channel_t;

/* Immutable after loading and shareable across threads. The caller owns this
 * record; atlas pixels alone are library-allocated, released by mesh_release.
 * Counts bound all valid array entries; model data must not be hand-mutated.
 * Geometry budgets count unique primitives, draw_count counts scene instances. */
typedef struct {
    uint32_t node_count, mesh_count, primitive_count, material_count;
    uint32_t vertex_count, index_count, triangle_count, draw_count, channel_count;
    float duration;
    rmgui_mesh_vertex_t vertices[RMGUI_MESH_MAX_VERTICES];
    uint16_t indices[RMGUI_MESH_MAX_TRIANGLES * 3];
    rmgui_mesh_primitive_t primitives[RMGUI_MESH_MAX_PRIMITIVES];
    rmgui_mesh_material_t materials[RMGUI_MESH_MAX_MATERIALS];
    rmgui_mesh_node_t nodes[RMGUI_MESH_MAX_NODES];
    rmgui_mesh_channel_t channels[RMGUI_MESH_MAX_CHANNELS];
    rmgui_fb_t atlas;
} rmgui_mesh_model_t;

/* Mutable pose borrowing a live immutable model. Column-major world matrices
 * transform column vectors; UVs are a private copy. Visibility is inherited
 * through parents. Different instances may be evaluated/painted independently. */
typedef struct {
    const rmgui_mesh_model_t *model;
    float world[RMGUI_MESH_MAX_NODES][16];
    float uv[RMGUI_MESH_MAX_VERTICES][2];
    uint8_t visible[RMGUI_MESH_MAX_NODES];
} rmgui_mesh_instance_t;

/* Validate a GLB and return the caller record size (sizeof model). No retained
 * allocation; PNG validation may temporarily allocate as image_decode_png does.
 * Outputs are unchanged on error. */
rmgui_mesh_result_t rmgui_mesh_measure(const uint8_t *bytes, size_t length,
                                       size_t *model_bytes);
/* Decode caller bytes into an unowned output record with at least storage_size
 * bytes. Temporary bounded heap storage and the existing PNG decoder allocate;
 * atlas pixels are the sole retained allocation. Paint allocates nothing.
 * Refusal preserves *out byte-for-byte.
 * Only one default scene, triangle lists, f32 attributes/u16 indices, TRS,
 * optional Hover LINEAR/STEP animation and one embedded PNG are supported.
 * Textures require explicit CLAMP_TO_EDGE wrapping and nearest filtering;
 * NEAREST_MIPMAP_NEAREST deliberately samples base-level NEAREST (no mipmaps),
 * and omitted filter modes select nearest. Skins, sparse data, external URIs,
 * required extensions and other sampler modes are refused.
 * Named BadgeDigitOnes/Tens meshes must be unshared, with U in [0,1] confined
 * to one atlas cell per primitive; unsupported badge layouts are refused.
 * Embedded PNG decoding inherits image.h's trusted-compressed-stream contract;
 * the loader additionally bounds PNG bytes, dimensions and decoded pixels. */
rmgui_mesh_result_t rmgui_mesh_load(rmgui_mesh_model_t *out, size_t storage_size,
                                    const uint8_t *bytes, size_t length);
/* Release the atlas and zero a loaded or zero-initialized model. NULL is safe. */
void rmgui_mesh_release(rmgui_mesh_model_t *model);
/* Initialize a caller instance at the rest pose, all nodes visible and UVs
 * copied. No allocation. Failure leaves *out unchanged. */
rmgui_mesh_result_t rmgui_mesh_instance_init(rmgui_mesh_instance_t *out,
                                             const rmgui_mesh_model_t *model);
/* Find an exact node name, or return -1 for no match/NULL inputs. */
int rmgui_mesh_node_find(const rmgui_mesh_model_t *model, const char *name);
/* Evaluate Hover from the rest TRS without resetting visibility or UVs.
 * Finite time seconds clamps to [0,duration], or wraps if loop != 0.
 * A loop seam maps exactly to the start pose. Rotation components within
 * 1e-6 of zero snap to zero before normalization, making full-turn endpoints
 * exact. No animation means rest pose; a zero-duration single-key animation
 * evaluates its keyed pose at every time. No allocation; failure leaves the
 * instance unchanged. */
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
