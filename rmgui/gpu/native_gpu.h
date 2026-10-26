#ifndef RMGUI_NATIVE_GPU_H
#define RMGUI_NATIVE_GPU_H
#include "gpu_replay.h"

/* Independent float GPU renderer. All calls run on the host sg thread; create,
 * prepare, cancel and release run outside passes. Release before sg_shutdown. */
typedef struct rmgui_native rmgui_native_t;
/* Encoded-space source representation; RGBA8 sampling never enables sRGB decode.
 * Straight sources preserve hidden RGB for nearest copy; filtered compositing
 * requires premultiplied data. R8 denotes coverage, not an RGBA color. */
typedef enum {
    RMGUI_NATIVE_STRAIGHT_RGBA, RMGUI_NATIVE_PREMULTIPLIED_RGBA, RMGUI_NATIVE_R8
} rmgui_native_alpha_t;
/* Borrowed image binding, immutable through consume/cancel. source identifies a
 * pinned stream framebuffer; image/view/extents/orientation follow replay's
 * external-image contract. representation explicitly describes sampled bytes. */
typedef struct {
    rmgui_replay_external_t binding;
    rmgui_native_alpha_t representation;
} rmgui_native_external_t;
/* Fixed capacities, allocated at create. storage uses the replay pool, atlas,
 * upload and readback contracts, not its instance format or exact renderer.
 * vertices/indices bound polygon tessellation; parameters counts float4 rows;
 * runs/passes/dependencies bound scheduling. All capacities must be positive.
 * Pool lists are borrowed only during create; no frame-time growth occurs.
 * Native image paint additionally reserves one RGBA16F premultiplied mip chain
 * per image-pool slot, a parameter texture and bounded upload scratch. Nearest
 * copy retains the original straight RGBA8 bytes. Isolated children use pooled
 * transparent premultiplied RGBA8 targets; external reductions and effects
 * reserve bounded surface-pool slots before submitting any GPU work.
 * FRAME_SHADOW and additive LAYER_SHADOW refuse clamped corner radii above
 * 2048, where their pixel-row ownership exceeds exact float geometry.
 * Glow/frame shadows evaluate their declared distance falloff analytically;
 * layer shadows use a source-grid quadratic-B-spline mask. Explicit image
 * and backdrop blur use the bounded Gaussian chain. EMBOSS refuses coordinate
 * or extent magnitudes above 8388607 and nearest-map products above INT32_MAX
 * to retain exact pixel-neighbor ownership. */
typedef struct {
    rmgui_replay_desc_t storage;
    size_t vertices, indices, parameters, runs, passes, dependencies;
} rmgui_native_desc_t;
/* Device-pixel frame inputs, borrowed through consume/cancel. damage NULL means
 * full extent. Initial image/view is same-size single-sample encoded RGBA8;
 * transparent_initial explicitly permits an absent image for ordered reads.
 * GPU-only captures suppress CPU publication. External representations are
 * mandatory. There is no integer/exact blend or CPU fallback mode. */
typedef struct {
    int width, height;
    const rmgui_rect_t *damage;
    sg_image initial;
    sg_view initial_view;
    int initial_v_up, transparent_initial;
    const rmgui_fb_t *const *gpu_only_captures;
    size_t gpu_only_capture_count;
    const rmgui_native_external_t *external_resources;
    size_t external_resource_count;
} rmgui_native_prepare_desc_t;
/* Stable counter-array extent, including the three reserved appended opcodes. */
enum { RMGUI_NATIVE_OPCODE_CAPACITY = 43, RMGUI_NATIVE_MEMORY_CLASSES = 8,
    RMGUI_NATIVE_FLUSH_REASONS = 5 };
/* Last successfully consumed frame, except submissions/draws accumulate.
 * All fields are bounded counters, not runtime timers. Failed prepare/cancel
 * preserve this record. Memory classes: atlas,image,mask,root,blur,layer,mesh,
 * geometry; flush reasons: blend,texture,program,pass barrier,capacity. */
typedef struct {
    size_t commands[RMGUI_NATIVE_OPCODE_CAPACITY], culled_commands;
    size_t instances, triangles, fringe_vertices, runs, draws, submissions;
    size_t pipeline_changes, binding_changes, scissor_changes;
    size_t flushes[RMGUI_NATIVE_FLUSH_REASONS];
    size_t glyph_hits, glyph_misses, image_hits, image_misses;
    size_t compared_bytes, hashed_bytes, glyph_upload_bytes, image_upload_bytes;
    size_t staging_upload_bytes, instance_upload_bytes, index_upload_bytes;
    size_t retained_geometry_hits;
    size_t gpu_bytes[RMGUI_NATIVE_MEMORY_CLASSES];
    size_t peak_gpu_bytes[RMGUI_NATIVE_MEMORY_CLASSES];
    size_t pool_slots, pool_slots_used, allocations, recreations;
    size_t root_copies, capture_copies, copied_pixels, layers_rendered, layers_reused;
    size_t blur_chains, blur_levels, blur_taps, blur_working_pixels;
    size_t damage_pixels, dependency_pixels, readbacks, readback_bytes;
    size_t cpu_fallbacks, mesh_preparations, mesh_draws, present_draws;
} rmgui_native_stats_t;
/* Allocate fixed CPU storage and backend handles outside passes. Positive,
 * overflow-safe capacities required. Failure leaves *out unchanged. */
rmgui_replay_result_t rmgui_native_create(rmgui_native_t **out,
    const rmgui_native_desc_t *desc);
/* Release owned handles/storage outside passes; NULL is a no-op. */
void rmgui_native_release(rmgui_native_t *native);
/* Validate the complete sealed tree and all native capabilities before GPU
 * work. No silent fallback. Failure releases the stream and preserves capture
 * outputs. Stream/source/table lifetimes extend through consume/cancel.
 * Uploads/offscreen work require a host commit before another prepare. */
rmgui_replay_result_t rmgui_native_prepare(rmgui_native_t *native,
    rmgui_draw_stream_t *stream, const rmgui_native_prepare_desc_t *desc);
/* Consume once inside a host single-sample RGBA8/no-depth pass. No allocation.
 * Crossing a host commit or mutating sealed input refuses before any draws.
 * Successful consume publishes CPU captures and commits frame counters. */
rmgui_replay_result_t rmgui_native_consume(rmgui_native_t *native);
/* Cancel outside passes; release input and roll back pending atlas/captures.
 * After GPU work a host commit is still required. NULL is a no-op. */
void rmgui_native_cancel(rmgui_native_t *native);
/* Return committed counters by value, or all zero for NULL. */
rmgui_native_stats_t rmgui_native_stats(const rmgui_native_t *native);
/* Last prepare diagnostic, retained through consume/cancel. Command index is
 * local to the identified opcode's stream. NULL/before prepare returns ARGS,
 * capacity NONE, RMGUI_CMD_COUNT/SIZE_MAX and zero attempted counters. */
rmgui_replay_status_t rmgui_native_status(const rmgui_native_t *native);
#endif
