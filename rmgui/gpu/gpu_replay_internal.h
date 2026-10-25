#ifndef RMGUI_GPU_REPLAY_INTERNAL_H
#define RMGUI_GPU_REPLAY_INTERNAL_H
#include "gpu_replay.h"

/* GPU instance attributes: rect, straight color, UV texels, and shape parameters. */
typedef struct { float rect[4], color[4], uv[4], p0[4], p1[4], p2[4]; } replay_vertex_t;
/* Shader kind: solid, disc, ring, AA line, polygon, texture, glyph, layer. */
enum { REPLAY_SOLID, REPLAY_DISC, REPLAY_RING, REPLAY_LINE, REPLAY_POLYGON,
    REPLAY_TEXTURE, REPLAY_GLYPH, REPLAY_LAYER };
/* Blend index: replace, straight-over, additive, premultiplied-over. */
enum { REPLAY_REPLACE, REPLAY_OVER, REPLAY_ADD, REPLAY_PREMULTIPLIED };
/* Draw metadata references one compact uploaded instance. Polygon bound is 16. */
typedef struct {
    replay_vertex_t vertex;
    rmgui_rect_t clip;
    unsigned texture, mask, blend, kind;
    int linear, polygon_count;
    float polygon[32];
} replay_draw_t;
/* Prepared texture; R8 coverage and RGBA8 pictures use a single texture view. */
typedef struct {
    sg_image image;
    sg_view view, attachment;
    int width, height, channels, v_up;
} replay_texture_t;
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
 * Registration: one entry per opcode in replay_op_table, defined by the build's
 * gpu_replay_registry.c. A NULL entry refuses the opcode by replay_op_names.
 * New modules define a const replay_op_hooks_t and the integrator changes only
 * that registry, not lifecycle/encoder/backend core. All callbacks receive a
 * validated stream, its current command, and its stream-local resource map.
 * Hooks may use the shared bounded arrays below; no growing storage or hidden
 * globals. Capacities must be rejected before any prepare side effect.
 */
typedef struct replay_op_hooks {
    rmgui_replay_result_t (*preflight)(rmgui_replay_t *,
        const rmgui_draw_stream_t *, const rmgui_draw_command_t *, const unsigned *);
    rmgui_replay_result_t (*encode)(rmgui_replay_t *,
        const rmgui_draw_stream_t *, const rmgui_draw_command_t *, const unsigned *);
    rmgui_replay_result_t (*prepare)(rmgui_replay_t *,
        const rmgui_draw_stream_t *, const rmgui_draw_command_t *, const unsigned *);
    void (*consume)(rmgui_replay_t *, size_t first, size_t count, int width, int height);
} replay_op_hooks_t;
extern const replay_op_hooks_t *const replay_op_table[RMGUI_CMD_COUNT];
extern const char *const replay_op_names[RMGUI_CMD_COUNT];
extern const replay_op_hooks_t replay_core_hooks;

/* All heap storage is allocated by create, never prepare or consume. */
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
    unsigned char *atlas_pixels, *rollback;
    sg_buffer rollback_staging;
    uint64_t atlas_age;
    int atlas_written;
    size_t draw_count, texture_count, upload_used;
    size_t glyph_upload_bytes;
    sg_shader shader;
    sg_pipeline pipelines[4];
    sg_buffer corners, instances, staging;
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
};
/* Initialize GPU resources outside passes. */
rmgui_replay_result_t replay_backend_create(rmgui_replay_t *);
/* Destroy all backend-owned handles outside passes. */
void replay_backend_destroy(rmgui_replay_t *);
/* Upload the prepared compact instance prefix outside passes. */
rmgui_replay_result_t replay_backend_upload(rmgui_replay_t *);
/* Draw a validated range in an active pass at the specified dimensions. */
void replay_backend_draw(rmgui_replay_t *, size_t first, size_t count, int width, int height);
/* Encode one command; map entries identify texture table entries; glyph UV uses atlas. */
rmgui_replay_result_t replay_encode(rmgui_replay_t *, const rmgui_draw_stream_t *,
    const rmgui_draw_command_t *, const unsigned *map);
/* Plan one unique glyph against the pinned working atlas; no GPU writes. */
rmgui_replay_result_t replay_atlas_glyph(rmgui_replay_t *, const rmgui_draw_stream_t *,
    const rmgui_draw_resource_t *, unsigned *);
/* Stage a tightly packed source; NULL creates zero-filled rows. */
rmgui_replay_result_t replay_stage(rmgui_replay_t *, unsigned, int, int, int, int, int,
    const unsigned char *);
#endif
