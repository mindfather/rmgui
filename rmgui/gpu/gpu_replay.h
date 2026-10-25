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
/* Host readback runs outside passes after GPU capture. region uses top-left
 * image coordinates, pixels is replay-owned writable RGBA8 staging with stride
 * bytes per row, not the caller's capture framebuffer.
 * Return OK only after pixels are complete; this callback may synchronize the
 * GPU and stall. It must not commit, allocate replay storage or retain pointers. */
typedef rmgui_replay_result_t (*rmgui_replay_readback_fn)(void *userdata,
    sg_image image, rmgui_rect_t region, void *pixels, size_t stride);
/* Fixed create-time capacities; instances bounds GPU instances, resources bounds
 * the image bind table, upload_bytes bounds uploads and atlas rollback staging.
 * Polygon vertex storage is independent: upload_bytes/sizeof(rmgui_draw_point_t)
 * plus four line-corner vertices per instance, rounded up to 1024 RGBA32F texels.
 * Vertex storage must fit a 1024-wide backend texture and at most 2^24 texels.
 * resource_width/height bound every persistent RGBA8 bind-table slot, including
 * isolated layers and expanded masks. Each slot owns an upload image and a
 * separate immutable attachment image (8*width*height bytes total). Core needs
 * 2*resources+3 sg images and 3*resources+3 views; host pools must also cover
 * concurrently live replays and registered family resources. No image/view
 * is created after create.
 * The independent persistent R8 glyph atlas has transparent one-texel gutters. */
typedef struct {
    size_t instances, resources, upload_bytes;
    int atlas_width, atlas_height;
    size_t glyphs;
    int resource_width, resource_height;
    rmgui_replay_readback_fn readback;
    void *readback_userdata;
} rmgui_replay_desc_t;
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
 * pixels there. These streams must fit resource_width/resource_height.
 *
 * CAPTURE stages CPU output via readback and commits caller framebuffer bytes
 * only on successful consume. Failed prepare and cancel leave CPU outputs
 * unchanged. CPU readback staging is bounded by desc.upload_bytes.
 * gpu_only_captures is an explicit opt-out table of framebuffer identities:
 * those captures feed later GPU commands but do NOT update CPU pixels. The
 * table (count <= resources) remains immutable/alive until consume/cancel.
 * Missing readback for any CPU-visible capture refuses the entire prefix.
 * exact_blend selects registered integer destination-blending families; those
 * families use the same explicit snapshot/root ownership contract. */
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
} rmgui_replay_prepare_desc_t;
/* Successful consume commits counters; failed prepare/cancel leave them intact.
 * instances/upload_bytes/resources/glyph_upload_bytes describe the last frame;
 * draws/state_changes/submissions accumulate across successful frames. */
typedef struct {
    size_t instances, upload_bytes, resources, glyph_upload_bytes;
    size_t draws, submissions, state_changes;
} rmgui_replay_stats_t;
/* Allocate fixed storage and GPU resources outside passes. Positive capacities
 * are required. Failure leaves *out unchanged. */
rmgui_replay_result_t rmgui_replay_create(rmgui_replay_t **out,
    const rmgui_replay_desc_t *desc);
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
/* Static opcode name for the last refused operation, or NULL. Retained until
 * the next prepare; no stream or payload pointer is returned. */
const char *rmgui_replay_refused_operation(const rmgui_replay_t *replay);
#endif
