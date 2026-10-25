#ifndef RMGUI_GPU_REPLAY_H
#define RMGUI_GPU_REPLAY_H
#include "draw_target.h"
#ifndef SOKOL_GFX_INCLUDED
#include <sokol_gfx.h>
#endif

/* Replay calls run on the host sg thread. The host owns sg setup/shutdown,
 * passes and commits. Release the replay before sg_shutdown. */
typedef struct rmgui_replay rmgui_replay_t;
/* Failures submit no consuming draws; prepare validates the complete stream
 * before uploads or offscreen passes. REFUSED identifies an unsupported op. */
typedef enum {
    RMGUI_REPLAY_OK, RMGUI_REPLAY_ARGS, RMGUI_REPLAY_STATE,
    RMGUI_REPLAY_STORAGE_EXHAUSTED, RMGUI_REPLAY_INVALID, RMGUI_REPLAY_CHANGED,
    RMGUI_REPLAY_REFUSED, RMGUI_REPLAY_BACKEND, RMGUI_REPLAY_ATLAS_FULL,
    RMGUI_REPLAY_GLYPH_TOO_LARGE
} rmgui_replay_result_t;
/* Fixed storage that prevented prepare from completing; NONE for other errors. */
typedef enum {
    RMGUI_REPLAY_CAPACITY_NONE, RMGUI_REPLAY_CAPACITY_INSTANCES,
    RMGUI_REPLAY_CAPACITY_RESOURCES, RMGUI_REPLAY_CAPACITY_UPLOAD,
    RMGUI_REPLAY_CAPACITY_IMAGES, RMGUI_REPLAY_CAPACITY_ATLAS,
    RMGUI_REPLAY_CAPACITY_STAGING
} rmgui_replay_capacity_t;
/* Last prepare result and used attempt counters, retained through cancel/consume
 * until the next prepare. opcode/command_index identify a stream-local command,
 * including child streams, or RMGUI_CMD_COUNT/SIZE_MAX when none is associated.
 * Resource failures identify the first command using that resource when known.
 * images excludes the white texture and atlas; upload_bytes counts used texture
 * upload staging, not instance/polygon uploads or committed frame statistics. */
typedef struct {
    rmgui_replay_result_t result;
    rmgui_replay_capacity_t capacity;
    unsigned opcode;
    size_t command_index;
    size_t instances, resources, images, upload_bytes;
} rmgui_replay_status_t;
/* Host readback runs outside passes after GPU capture. region uses top-left
 * image coordinates, pixels is replay-owned writable RGBA8 staging with stride
 * bytes per row, not the caller's capture framebuffer.
 * Return OK only after pixels are complete; this callback may synchronize the
 * GPU and stall. It must not commit, allocate replay storage or retain pointers. */
typedef rmgui_replay_result_t (*rmgui_replay_readback_fn)(void *userdata,
    sg_image image, rmgui_rect_t region, void *pixels, size_t stride);
/* One pool tier: count slots of width x height texels. */
typedef struct {
    int width, height;
    size_t count;
} rmgui_replay_pool_t;
/* Create-time capacities; instances bounds GPU instances, resources bounds
 * the stream resource map, upload_bytes bounds growable upload/rollback staging.
 * image_resources bounds per-frame texture bindings (sources, surfaces and
 * external images) independently of glyph resources; zero uses resources, and
 * a nonzero value must not exceed resources.
 * Polygon vertex storage is independent: upload_bytes/sizeof(rmgui_draw_point_t)
 * at create, plus four line-corner vertices per instance, rounded up to 1024 RGBA32F texels.
 * Vertex storage must fit a 1024-wide backend texture and at most 2^24 texels.
 *
 * Texture storage is three independent slot classes, each a list of tiers
 * (pointer borrowed only during create; zero-count tiers are ignored):
 *  image_pools   sampled RGBA8 slots for PINNED_RGBA and SNAPSHOT_RGBA sources;
 *                default one tier of image_resources slots of resource extent.
 *  mask_pools    sampled R8 slots for PINNED_MASK; with no mask slots, masks
 *                use image slots with coverage expanded to RGBA.
 *  surface_pools RGBA8 attachment slots for layer substreams and CAPTURE
 *                outputs; default one tier of image_resources slots of
 *                resource extent.
 * root_width/height size the two destination-read roots used by snapshot and
 * exact-blend streams (both zero: resource extent). Such a stream's frame and
 * every layer surface it renders must fit the roots. resource_width/height
 * must be positive only when a default above uses them.
 * Each binding takes the free slot of least area that fits its extent; a
 * source only uploads its tight extent (sub-rect at the slot origin).
 *
 * Residency: a source whose kind, extent, recorded hash and bytes (compared in
 * full against a CPU copy) equal a slot's committed content binds
 * that slot without upload when it is a least-area fit; identical sources in
 * one frame share one binding. Misses replace the empty or least recently used
 * least-area slot. Content is committed when its upload is issued; failure
 * before that keeps the previous content.
 *
 * Footprint, with I/M/S the image/mask/surface slots, R the root extent,
 * P the polygon texel capacity and V the instance record size:
 *   GPU bytes = atlas_width*atlas_height + 4 + 4*sum_I(w*h) + sum_M(w*h)
 *             + 4*sum_S(w*h) + 8*R.w*R.h + V*instances + 32*P + 2*upload_bytes
 *   CPU bytes = atlas_width*atlas_height + 4*sum_I(w*h) + sum_M(w*h)
 *             + 2*upload_bytes + per-instance and per-resource tables.
 * Core needs 3+|I|+|M|+|S| sg images and 3+|I|+|M|+2|S| views; destination
 * roots add 2 images and 4 views. Host pools must also cover concurrently
 * live replays and other registered family resources. prepare/consume allocate
 * nothing; outside-frame grow may add slots and replace staging and roots.
 * The independent persistent R8 glyph atlas has transparent one-texel gutters. */
typedef struct {
    size_t instances, resources, upload_bytes;
    int atlas_width, atlas_height;
    size_t glyphs;
    int resource_width, resource_height;
    rmgui_replay_readback_fn readback;
    void *readback_userdata;
    size_t image_resources;
    const rmgui_replay_pool_t *image_pools;
    size_t image_pool_count;
    const rmgui_replay_pool_t *mask_pools;
    size_t mask_pool_count;
    const rmgui_replay_pool_t *surface_pools;
    size_t surface_pool_count;
    int root_width, root_height;
} rmgui_replay_desc_t;
/* Desired storage minima for outside-frame growth. Pool lists are borrowed only
 * during grow, with no defaults: omitted classes remain unchanged. Nonempty
 * tiers require positive extents, unique within their class; zero-count tiers
 * are ignored. Counts are minima for that exact extent, not fitting capacity.
 * Zero upload_bytes/root extents retain existing capacities; positive values
 * only increase them. Each root dimension may grow independently. */
typedef struct {
    const rmgui_replay_pool_t *image_pools;
    size_t image_pool_count;
    const rmgui_replay_pool_t *mask_pools;
    size_t mask_pool_count;
    const rmgui_replay_pool_t *surface_pools;
    size_t surface_pool_count;
    size_t upload_bytes;
    int root_width, root_height;
} rmgui_replay_grow_desc_t;
/* Borrowed sampled RGBA8 image replacing CPU upload for one pinned framebuffer
 * identity. Extents must match source and image; view must sample that image's
 * base mip and sole slice. v_up selects bottom-up storage. Host keeps source,
 * pixels, image, view and table immutable/alive until consume/cancel; replay
 * never destroys these handles. SRGB8A8 is not accepted (sampling decodes it). */
typedef struct {
    const rmgui_fb_t *source;
    sg_image image;
    sg_view view;
    int width, height, v_up;
} rmgui_replay_external_t;
/* Per-prepare inputs. width/height are positive device-pixel extents; damage
 * NULL means full extent. Streams without snapshot-requiring commands draw
 * directly and retain arbitrary prior host pixels.
 *
 * Snapshot-requiring streams (CAPTURE) instead render a replay-owned root
 * during prepare, initialized by a valid same-extent single-sample RGBA8 image
 * and its host-owned sampled initial_view. initial_v_up selects bottom-up
 * texture storage (nonzero) versus top-down (zero).
 * Invalid initial requires transparent_initial != 0, explicitly selecting
 * transparent black. Consume REPLACEs the damaged region, overwriting the host
 * pixels there. These streams must fit the destination roots.
 *
 * CAPTURE stages CPU output via readback and commits caller framebuffer bytes
 * only on successful consume. Failed prepare and cancel leave CPU outputs
 * unchanged. CPU readback staging is bounded by desc.upload_bytes.
 * gpu_only_captures is an explicit opt-out table of framebuffer identities:
 * those captures feed later GPU commands but do NOT update CPU pixels. The
 * table (count <= resources) remains immutable/alive until consume/cancel.
 * Missing readback for any CPU-visible capture refuses the entire prefix.
 * exact_blend selects registered integer destination-blending families; those
 * families use the same explicit snapshot/root ownership contract. Zero is the
 * recommended default: fixed-function OVER stays within the documented
 * per-class tolerances without snapshot passes. Nonzero trades destination
 * snapshots and root copies for integer blending of those families. */
/* external_resources replaces uploads only for matching pinned RGBA identities.
 * Every supplied entry must match a stream resource (including child streams);
 * duplicate/stale entries and invalid handles/extents fail before GPU work.
 * Unlisted sources retain normal CPU upload; an external-only placeholder must
 * still contain valid immutable CPU pixels. Missing an intended binding uploads
 * those pixels, not the external image. The table count is bounded by resources. */
typedef struct {
    int width, height;
    const rmgui_rect_t *damage;
    sg_image initial;
    sg_view initial_view;
    int initial_v_up;
    int transparent_initial;
    const rmgui_fb_t *const *gpu_only_captures;
    size_t gpu_only_capture_count;
    int exact_blend;
    const rmgui_replay_external_t *external_resources;
    size_t external_resource_count;
} rmgui_replay_prepare_desc_t;
/* Successful consume commits counters; failed prepare/cancel leave them intact.
 * instances/upload_bytes/resources/glyph_upload_bytes describe the last frame;
 * draws/state_changes/submissions accumulate across successful frames.
 * image_upload_bytes counts the last frame's staged source/mask bytes;
 * resident_hits counts its source bindings served without upload (resident
 * or shared within the frame), resident_misses those uploaded. */
typedef struct {
    size_t instances, upload_bytes, resources, glyph_upload_bytes;
    size_t draws, submissions, state_changes;
    size_t image_upload_bytes, resident_hits, resident_misses;
} rmgui_replay_stats_t;
/* Allocate fixed storage and GPU resources outside passes. Positive capacities
 * are required. Failure leaves *out unchanged. */
rmgui_replay_result_t rmgui_replay_create(rmgui_replay_t **out,
    const rmgui_replay_desc_t *desc);
/* Grow idle replay storage outside passes. STATE while prepared, in a pass, or
 * before the host sg_commit following replay uploads/draws.
 * ARGS identifies malformed/overflowing minima; STORAGE_EXHAUSTED identifies
 * backend extent limits; BACKEND identifies allocation/resource failure.
 * Every failure leaves replay storage, residency, statistics and status intact.
 * Success preserves existing slot images/content, glyph atlas and pipelines.
 * Fixed instance/resource/binding/glyph/atlas/polygon capacities do not change.
 * New resources coexist with old resources until the operation commits; host
 * sg pools and memory budgets must cover that temporary peak. No-op growth
 * allocates nothing. Like create, this runs on the host sg thread. */
rmgui_replay_result_t rmgui_replay_grow(rmgui_replay_t *replay,
    const rmgui_replay_grow_desc_t *desc);
/* Release owned resources outside passes; NULL is a no-op. */
void rmgui_replay_release(rmgui_replay_t *replay);
/* Prepare a sealed stream outside passes. Stream and borrowed sources remain
 * immutable/alive until consume/cancel. Preflight failure releases its stream.
 * damage is NULL for full extent or a device-pixel scissor; empty damage draws
 * nothing. Offscreen isolated layers are prepared before the host pass.
 * After an upload/offscreen draw, host sg_commit precedes another prepare.
 * Consume must precede the next host sg_commit; crossing a commit returns STATE
 * without drawing. Cancel outside the pass to release that expired stream. */
rmgui_replay_result_t rmgui_replay_prepare(rmgui_replay_t *replay,
    rmgui_draw_stream_t *stream, const rmgui_replay_prepare_desc_t *desc);
/* Consume once inside a host RGBA8, no-depth, single-sample pass, allocating
 * nothing. Clobbers pipeline/bindings/uniforms/viewport/scissor. */
rmgui_replay_result_t rmgui_replay_consume(rmgui_replay_t *replay);
/* Cancel outside passes, release the stream and restore atlas residency.
 * After uploads, retry requires the host sg_commit. NULL is a no-op. */
void rmgui_replay_cancel(rmgui_replay_t *replay);
/* Return committed counters, or zero for NULL. */
rmgui_replay_stats_t rmgui_replay_stats(const rmgui_replay_t *replay);
/* Return the last prepare status by value. Before prepare, or for NULL, return
 * ARGS, NONE, no command and zero counters. No borrowed pointers are exposed. */
rmgui_replay_status_t rmgui_replay_status(const rmgui_replay_t *replay);
/* Static opcode name for the last refused operation, or NULL. Retained until
 * the next prepare; no stream or payload pointer is returned. */
const char *rmgui_replay_refused_operation(const rmgui_replay_t *replay);
#endif
