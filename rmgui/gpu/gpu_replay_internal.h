#ifndef RMGUI_GPU_REPLAY_INTERNAL_H
#define RMGUI_GPU_REPLAY_INTERNAL_H
#include "gpu_replay.h"

/* The bounded hybrid encoder retains integer-square-root rounded rows and
 * Bresenham pixel instances: their integer tie rules are not portable float
 * rasterization rules. VGRAD stop interpolation and image shading run in shaders. */
/* GPU instance attributes: rect, straight color, UV texels, shape parameters,
 * kind/polygon/filter/slot config and the integral clip rectangle. rect, color,
 * uv and p0 lead the record: effect families read that prefix directly. */
typedef struct {
    float rect[4], color[4], uv[4], p0[4], p1[4], p2[4];
    float config[4], clip[4];
} replay_vertex_t;
/* Shader kind: solid, disc, ring, AA line, polygon, texture, glyph, layer. */
enum { REPLAY_SOLID, REPLAY_DISC, REPLAY_RING, REPLAY_LINE, REPLAY_POLYGON,
    REPLAY_TEXTURE, REPLAY_GLYPH, REPLAY_LAYER, REPLAY_VGRAD, REPLAY_SHADE };
/* Blend index: replace, straight-over, additive, premultiplied-over. */
enum { REPLAY_REPLACE, REPLAY_OVER, REPLAY_ADD, REPLAY_PREMULTIPLIED };
/* Draw metadata references one compact uploaded instance and retained geometry. */
typedef struct {
    replay_vertex_t vertex;
    rmgui_rect_t clip;
    unsigned texture, mask, blend, kind;
    int linear, polygon_count;
    const unsigned char *polygon;
    int32_t corners[8];
    int polygon_orientation;
    const struct replay_op_hooks *hooks;
    unsigned opcode;
    size_t command_index;
} replay_draw_t;
/* Prepared texture; R8 coverage and RGBA8 pictures use a single texture view. */
typedef struct {
    sg_image image;
    sg_view view, attachment;
    int width, height, channels, v_up;
    int allocated_width, allocated_height, allocated_channels;
} replay_texture_t;
/* Source content identity: extent, channels (0: none) and recorded hash. */
typedef struct {
    uint64_t hash;
    int width, height, channels;
} replay_content_t;
/* Create-time pool slot. texture's allocated_* extent is fixed. Source slots
 * mirror committed GPU content in shadow; pending borrows the source staged
 * this prepare until its upload commits. claim is this prepare's binding
 * (0: free) and used the serial of the last claiming prepare. */
typedef struct {
    replay_texture_t texture;
    replay_content_t content, pending_content;
    unsigned char *shadow;
    const unsigned char *pending;
    uint64_t used;
    unsigned claim;
} replay_slot_t;
/* Persistent variable atlas rectangles include one transparent texel per edge. */
typedef struct {
    uint64_t identity, hash, age;
    int glyph, size, width, height, occupied, pinned, x, y;
} replay_glyph_t;
/* Offscreen layer ranges execute in dependency order during prepare. */
typedef struct { size_t first, count; unsigned texture; } replay_layer_t;
/* Staged bounded texture upload, copied only after complete preflight. */
typedef struct {
    size_t offset, pitch;
    unsigned texture;
    int x, y, width, height;
} replay_upload_t;
/* Per-family phase contract: preflight and encode run without GPU side effects;
 * prepare runs outside passes only after EVERY command has passed preflight
 * and encode; consume runs inside a pass and must not allocate or fail.
 * NULL prepare/consume means the family uses shared instance draws only.
 * Private draw lists must preserve their command position, never sort across
 * another command. Destination reads and blend/clip/texture changes break runs.
 *
 * Registration: one entry per opcode in rmgui__replay_op_table, defined by the
 * build's gpu_replay_registry.c. NULL refuses by rmgui__replay_op_names.
 * New modules define a const replay_op_hooks_t and the integrator changes only
 * that registry, not lifecycle/encoder/backend core. All callbacks receive a
 * validated stream, its current command, and its stream-local resource map.
 * Hooks may use the shared bounded arrays below; no growing storage or hidden
 * globals. Capacities must be rejected before any prepare side effect.
 * state_bytes is zero-filled once at create, shared by opcodes referencing the
 * same hook struct, and freed by core after release. Optional create/release
 * own additional fixed GPU/storage resources; cancel rolls back pending state.
 * These callbacks run once per distinct hook struct, outside passes. create
 * must leave partial state releasable on failure. Module phase callbacks obtain
 * their state via rmgui__replay_family_state(g,command->op). No callback may
 * start/end the host consuming pass or commit the host frame.
 */
typedef struct replay_op_hooks {
    rmgui_replay_result_t (*preflight)(rmgui_replay_t *,
        const rmgui_draw_stream_t *, const rmgui_draw_command_t *, const unsigned *);
    rmgui_replay_result_t (*encode)(rmgui_replay_t *,
        const rmgui_draw_stream_t *, const rmgui_draw_command_t *, const unsigned *);
    rmgui_replay_result_t (*prepare)(rmgui_replay_t *,
        const rmgui_draw_stream_t *, const rmgui_draw_command_t *, const unsigned *);
    void (*consume)(rmgui_replay_t *, size_t first, size_t count, int width, int height);
    size_t state_bytes;
    rmgui_replay_result_t (*create)(rmgui_replay_t *, void *state);
    void (*cancel)(rmgui_replay_t *, void *state);
    void (*release)(rmgui_replay_t *, void *state);
    unsigned flags;
    rmgui_replay_result_t (*prepare_root)(rmgui_replay_t *);
    void (*consume_root)(rmgui_replay_t *);
    /* Only the destination-storage owner registers this callback. Transactional:
     * failure changes nothing; called after all core growth allocations succeed. */
    rmgui_replay_result_t (*grow_storage)(rmgui_replay_t *, int, int, size_t);
} replay_op_hooks_t;
/* Requires explicit initial content and replay-owned root preparation. */
enum { REPLAY_OP_DESTINATION_SNAPSHOT = 1u, REPLAY_OP_EXACT_BLEND = 2u };
extern const replay_op_hooks_t *const rmgui__replay_op_table[RMGUI_CMD_COUNT];
extern const char *const rmgui__replay_op_names[RMGUI_CMD_COUNT];
extern const replay_op_hooks_t rmgui__replay_core_hooks;

/* Deferred family work retains no storage beyond the borrowed stream lifetime. */
typedef struct {
    const rmgui_draw_stream_t *stream;
    const rmgui_draw_command_t *command;
    const unsigned *map;
} replay_work_t;

/* Heap storage is allocated by create/grow, never prepare or consume. */
struct rmgui_replay {
    rmgui_replay_desc_t desc;
    rmgui_rect_t damage;
    const char *refused_operation;
    size_t pending_draws, pending_state_changes;
    replay_draw_t *draws;
    replay_vertex_t *vertices;
    replay_texture_t *textures;
    replay_glyph_t *glyphs;
    unsigned char *upload;
    replay_glyph_t *resident_glyphs;
    struct replay_atlas *atlas_index;
    unsigned char *atlas_pixels, *rollback;
    sg_buffer rollback_staging;
    uint64_t atlas_age;
    int atlas_written;
    size_t draw_count, texture_count, upload_used;
    size_t glyph_upload_bytes;
    sg_shader shader, basic_shader;
    sg_pipeline pipelines[8];
    sg_buffer corners, quad_indices, instances, staging;
    sg_sampler samplers[2];
    replay_texture_t atlas, white;
    float y_sign;
    int width, height, ready;
    uint32_t bound_frame;
    int bound_once;
    rmgui_draw_stream_t *stream;
    rmgui_replay_stats_t stats;
    unsigned *resource_map;
    size_t map_count;
    replay_layer_t *layers;
    size_t layer_count, root_first;
    replay_upload_t *uploads;
    size_t upload_count;
    replay_work_t *work;
    size_t work_count;
    float *polygon_pixels;
    size_t polygon_count, polygon_capacity, polygon_upload_bytes;
    sg_image polygon_image;
    sg_view polygon_view;
    sg_buffer polygon_staging;
    void *family_state[RMGUI_CMD_COUNT];
    unsigned char family_initialized[RMGUI_CMD_COUNT];
    rmgui_replay_prepare_desc_t frame;
    const replay_op_hooks_t *destination_hooks;
    /* Slot classes: image [0,mask_first), mask [mask_first,surface_first),
     * surface [surface_first,slot_count). shadow backs source-slot copies. */
    replay_slot_t *slots;
    size_t mask_first, surface_first, slot_count;
    unsigned char *shadow;
    int root_width, root_height;
    uint64_t serial;
    size_t image_upload_bytes, resident_hits, resident_misses;
    rmgui_replay_status_t status;
    const rmgui_draw_stream_t *status_stream;
    size_t status_resource;
};
/* Return this opcode family's create-time state; op is a validated opcode. */
static inline void *rmgui__replay_family_state(rmgui_replay_t *g, unsigned op)
{
    return g->family_state[op];
}
/* Annotate the exact exhausted storage without changing the existing result. */
static inline rmgui_replay_result_t rmgui__replay_capacity(rmgui_replay_t *g,
    rmgui_replay_capacity_t capacity, rmgui_replay_result_t result)
{
    g->status.capacity=capacity;
    return result;
}
/* Initialize GPU resources outside passes. */
rmgui_replay_result_t rmgui__replay_backend_create(rmgui_replay_t *);
/* Destroy all backend-owned handles outside passes. */
void rmgui__replay_backend_destroy(rmgui_replay_t *);
/* Upload the prepared compact instance prefix outside passes. */
rmgui_replay_result_t rmgui__replay_backend_upload(rmgui_replay_t *);
/* Draw a validated range in an active pass at the specified dimensions. */
void rmgui__replay_backend_draw(rmgui_replay_t *, size_t first, size_t count, int width, int height);
/* Encode one command; map entries identify texture table entries; glyph UV uses atlas. */
rmgui_replay_result_t rmgui__replay_encode(rmgui_replay_t *, const rmgui_draw_stream_t *,
    const rmgui_draw_command_t *, const unsigned *map);
/* Plan one unique glyph against the pinned working atlas; no GPU writes. */
rmgui_replay_result_t rmgui__replay_atlas_glyph(rmgui_replay_t *, const rmgui_draw_stream_t *,
    const rmgui_draw_resource_t *, unsigned *);
/* Create-time placement, lookup and recency index for desc->glyphs slots and
 * the desc atlas extent; NULL on allocation failure. Never allocates later. */
struct replay_atlas *rmgui__replay_atlas_create(const rmgui_replay_desc_t *desc);
/* Free the index; NULL-safe. */
void rmgui__replay_atlas_destroy(rmgui_replay_t *);
/* Reset working glyph metadata to resident metadata, dropping index changes
 * made since the last commit. NULL-safe for partially created replays. */
void rmgui__replay_atlas_restore(rmgui_replay_t *);
/* Pin and refresh every resident glyph the stream tree references. */
void rmgui__replay_atlas_pin(rmgui_replay_t *, const rmgui_draw_stream_t *);
/* Accept the working index as resident after the glyph metadata commit. */
void rmgui__replay_atlas_commit(rmgui_replay_t *);
/* Process-local content hash; equal bytes give equal hashes in one process. */
uint64_t rmgui__target_content_hash(const void *bytes, size_t count);
/* rmgui__target_content_hash in debug builds, 0 under NDEBUG: the recorder's
 * pinned-source hash. */
uint64_t rmgui__target_pinned_hash(const void *bytes, size_t count);
/* Stage a tightly packed source; NULL creates zero-filled rows. */
rmgui_replay_result_t rmgui__replay_stage(rmgui_replay_t *, unsigned, int, int, int, int, int,
    const unsigned char *);
#endif
