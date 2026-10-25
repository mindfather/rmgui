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
/* Fixed create-time capacities; instances bounds GPU instances, resources bounds
 * the image bind table, upload_bytes bounds uploads and atlas rollback staging.
 * resource_width/height bound every persistent RGBA8 bind-table slot, including
 * isolated layers and expanded masks. No image is created after create.
 * The independent persistent R8 glyph atlas has transparent one-texel gutters. */
typedef struct {
    size_t instances, resources, upload_bytes;
    int atlas_width, atlas_height;
    size_t glyphs;
    int resource_width, resource_height;
} rmgui_replay_desc_t;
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
 * After an upload/offscreen draw, host sg_commit precedes another prepare. */
rmgui_replay_result_t rmgui_replay_prepare(rmgui_replay_t *replay,
    rmgui_draw_stream_t *stream, int width, int height, const rmgui_rect_t *damage);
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
