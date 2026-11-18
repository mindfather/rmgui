#ifndef RMGUI_NATIVE_GPU_H
#define RMGUI_NATIVE_GPU_H
#include "draw_target.h"
#ifndef SOKOL_GFX_INCLUDED
#include <sokol_gfx.h>
#endif
/* Rounded native output uses fractional anti-aliasing, independently of the
 * integer-coverage CPU renderer and exact command replay. Native rounded
 * acceptance compares independent AA geometry while retaining exact clipping. */

/* Failures submit no consuming draws; prepare validates the complete stream
 * before uploads or offscreen passes. REFUSED identifies an unsupported op. */
typedef enum {
    RMGUI_NATIVE_OK, RMGUI_NATIVE_ARGS, RMGUI_NATIVE_STATE,
    RMGUI_NATIVE_STORAGE_EXHAUSTED, RMGUI_NATIVE_INVALID, RMGUI_NATIVE_CHANGED,
    RMGUI_NATIVE_REFUSED, RMGUI_NATIVE_BACKEND, RMGUI_NATIVE_ATLAS_FULL,
    RMGUI_NATIVE_GLYPH_TOO_LARGE
} rmgui_native_result_t;
/* Fixed storage that prevented prepare from completing; NONE for other errors. */
typedef enum {
    RMGUI_NATIVE_CAPACITY_NONE, RMGUI_NATIVE_CAPACITY_INSTANCES,
    RMGUI_NATIVE_CAPACITY_RESOURCES, RMGUI_NATIVE_CAPACITY_UPLOAD,
    RMGUI_NATIVE_CAPACITY_IMAGES, RMGUI_NATIVE_CAPACITY_ATLAS,
    RMGUI_NATIVE_CAPACITY_STAGING, RMGUI_NATIVE_CAPACITY_GRADIENT_RAMPS
} rmgui_native_capacity_t;
/* Last prepare result and used attempt counters, retained through cancel/consume
 * until the next prepare. opcode/command_index identify a stream-local command,
 * including child streams, or RMGUI_CMD_COUNT/SIZE_MAX when none is associated.
 * Resource failures identify the first command using that resource when known.
 * images excludes the white texture and atlas; upload_bytes counts used texture
 * upload staging, not instance/polygon uploads or committed frame statistics. */
typedef struct {
    rmgui_native_result_t result;
    rmgui_native_capacity_t capacity;
    unsigned opcode;
    size_t command_index;
    size_t instances, resources, images, upload_bytes;
} rmgui_native_status_t;
/* Host readback runs outside passes after GPU capture. region uses top-left
 * image coordinates, pixels is renderer-owned writable RGBA8 staging with stride
 * bytes per row, not the caller's capture framebuffer.
 * Return OK only after pixels are complete; this callback may synchronize the
 * GPU and stall. It must not commit, allocate renderer storage or retain pointers. */
typedef rmgui_native_result_t (*rmgui_native_readback_fn)(void *userdata,
    sg_image image, rmgui_rect_t region, void *pixels, size_t stride);
/* One pool tier: count slots of width x height texels. */
typedef struct {
    int width, height;
    size_t count;
} rmgui_native_pool_t;
/* Fixed create-time storage. instances/resources/upload_bytes bound command,
 * resource-map and upload/rollback staging capacity; image_resources is zero
 * for resources or a positive value no greater than resources.
 * Pool lists are borrowed during create. Image and surface pools default to
 * image_resources slots of resource extent; mask pools default to empty,
 * expanding coverage into image slots. Each source uses the least-area fitting
 * slot. Equal extent/hash/bytes reuse committed residency; misses replace an
 * empty or least-recently-used fitting slot. Sources upload only their extent.
 * The R8 glyph atlas has transparent one-texel gutters. root_width/height
 * default to resource extent when both are zero. All frame storage is fixed;
 * prepare and consume allocate nothing. Host sg pools must cover all live
 * renderer resources and any other host-owned resources. */
typedef struct {
    size_t instances, resources, upload_bytes;
    int atlas_width, atlas_height;
    size_t glyphs;
    int resource_width, resource_height;
    rmgui_native_readback_fn readback;
    void *readback_userdata;
    size_t image_resources;
    const rmgui_native_pool_t *image_pools;
    size_t image_pool_count;
    const rmgui_native_pool_t *mask_pools;
    size_t mask_pool_count;
    const rmgui_native_pool_t *surface_pools;
    size_t surface_pool_count;
    int root_width, root_height;
    /* Maximum retained child/shadow surfaces, zero disables reuse. Entries use
     * existing surface-pool slots and are evicted least-recently-used first.
     * Scratch claims may evict retained contents; retention never adds capacity.
     * Must not exceed the number of declared surface slots. */
    size_t retained_surface_slots;
    /* Physical 1024-texel gradient ramp rows; 0 keeps the parameter-derived
     * legacy bound. Positive values cap that bound, not parameter capacity.
     * Too many distinct ramps in one frame return STORAGE_EXHAUSTED. */
    size_t gradient_ramp_rows;
} rmgui_native_storage_desc_t;
/* Borrowed sampled RGBA8 image replacing CPU upload for one pinned framebuffer
 * identity. Extents must match source and image; view must sample that image's
 * base mip and sole slice. v_up selects bottom-up storage. Host keeps source,
 * pixels, image, view and table immutable/alive until consume/cancel; the renderer
 * never destroys these handles. SRGB8A8 is not accepted (sampling decodes it). */
typedef struct {
    const rmgui_fb_t *source;
    sg_image image;
    sg_view view;
    int width, height, v_up;
} rmgui_native_external_binding_t;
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
 * pinned stream framebuffer; binding extents must match the source and image.
 * The view samples its base mip and sole slice; v_up selects bottom-up storage.
 * representation explicitly describes sampled bytes. */
typedef struct {
    rmgui_native_external_binding_t binding;
    rmgui_native_alpha_t representation;
} rmgui_native_external_t;
/* Fixed capacities, allocated at create. storage bounds residency, atlas,
 * upload and readback; vertices/indices bound polygon tessellation;
 * parameters counts float4 rows;
 * runs/passes/dependencies bound scheduling. All capacities must be positive.
 * Pool lists are borrowed only during create; no frame-time growth occurs.
 * Native image paint additionally reserves one premultiplied RGBA16F base image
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
/* GPU payload reservation (no driver alignment, metadata, handle pools, host
 * targets, external images or CPU arrays):
 * - atlas: atlas_width*atlas_height R8 bytes;
 * - image: 4-byte white texel plus 12*w*h per image slot (RGBA8 + RGBA16F);
 * - mask: w*h per mask slot; layer: 4*w*h per surface slot;
 * - geometry: 192*instances + 16*vertices + 4*indices + 16*parameters,
 *   two upload_bytes staging buffers, image-copy staging (256-byte aligned
 *   8*w rows, or 256 bytes for an empty image pool), three parameter payloads
 *   of 4096*ceil(parameters/256), 8192*ramp_rows, a retained RGBA8 root
 *   (4*root_width*root_height), one 96-byte retained instance and six 48-byte
 *   corner buffers. resources/glyphs/runs/passes/dependencies add CPU storage
 *   only. Pool lists/defaults and root defaults are described above.
 * ramp_rows=min(parameters/2+1,max_image_size_2d,gradient_ramp_rows), omitting
 * the final bound when zero. All are eager: lazily creating ramps, retained
 * root, filtered image copies, parameter textures or surface targets would
 * require changing the allocation-free prepare contract. No such growth occurs. */
typedef struct {
    rmgui_native_storage_desc_t storage;
    size_t vertices, indices, parameters, runs, passes, dependencies;
} rmgui_native_desc_t;
/* Device-pixel frame inputs, borrowed through consume/cancel. damage NULL means
 * full extent. Initial image/view is same-size single-sample encoded RGBA8;
 * transparent_initial explicitly permits an absent image for ordered reads.
 * GPU-only captures suppress CPU publication; the list is a set of recorded
 * capture outputs, so an output a child stream imports may be listed once per
 * resource entry. External representations are mandatory. There is no
 * integer/exact blend or CPU fallback mode. */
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
/* Counter-array extent follows the complete public command vocabulary. */
enum { RMGUI_NATIVE_OPCODE_CAPACITY = RMGUI_CMD_COUNT, RMGUI_NATIVE_MEMORY_CLASSES = 8,
    RMGUI_NATIVE_FLUSH_REASONS = 5 };
/* Last successfully consumed frame, except submissions/draws accumulate.
 * All fields are bounded counters, not runtime timers. Failed prepare/consume
 * and cancel preserve this record. hashed_bytes/compared_bytes saturate at
 * SIZE_MAX and sum byte lengths requested by this renderer's prepare/consume
 * transaction, including consume retries: stream guards, debug pinned
 * validation, glyph coverage, exact residency, plan keys, native
 * field/parameter/uniform caches and fusion tests. Comparisons count requested
 * lengths, not the prefix memcmp actually reads. Pointer-equality shortcuts
 * and scalar key arithmetic/tests count no bytes; release pinned checks hash
 * no bytes. Recorder-owned work before prepare, other renderers,
 * backend/driver internals and copies are excluded.
 * Memory classes: atlas,image,mask,root,blur,layer,mesh,geometry;
 * flush reasons: blend,texture,program,pass barrier,capacity. */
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
    /* layers_reused counts each skipped child render or analytic layer-shadow
     * task, including identical-content sharing within the current prepare. */
    size_t root_copies, capture_copies, copied_pixels, layers_rendered, layers_reused;
    size_t blur_chains, blur_levels, blur_taps, blur_working_pixels;
    size_t damage_pixels, dependency_pixels, readbacks, readback_bytes;
    size_t cpu_fallbacks, mesh_preparations, mesh_draws, present_draws;
} rmgui_native_stats_t;
/* Allocate fixed CPU storage and backend handles outside passes. Positive,
 * overflow-safe capacities required. Failure leaves *out unchanged. */
rmgui_native_result_t rmgui_native_create(rmgui_native_t **out,
    const rmgui_native_desc_t *desc);
/* Pure, allocation-free GPU payload sizing; does not require sg_setup.
 * max_image_size_2d is the backend limit (at least 1024). Uses the same validated
 * layout as create and committed gpu_bytes. Failure leaves out_bytes unchanged.
 * Classes match stats; unused surfaces are layer, retained field root is geometry.
 * Consume may reclassify surface bytes as root/blur without changing the sum.
 * Staging is included: this is not resident VRAM or a promise about driver usage. */
rmgui_native_result_t rmgui_native_storage_bytes(const rmgui_native_desc_t *desc,
    size_t max_image_size_2d, size_t out_bytes[RMGUI_NATIVE_MEMORY_CLASSES]);
/* Release owned handles/storage outside passes; NULL is a no-op. */
void rmgui_native_release(rmgui_native_t *native);
/* Validate the complete sealed tree and all native capabilities before GPU
 * work. No silent fallback. Failure releases the stream and preserves capture
 * outputs. Stream/source/table lifetimes extend through consume/cancel.
 * Uploads/offscreen work require a host commit before another prepare. */
rmgui_native_result_t rmgui_native_prepare(rmgui_native_t *native,
    rmgui_draw_stream_t *stream, const rmgui_native_prepare_desc_t *desc);
/* Consume once inside a host single-sample RGBA8/no-depth pass. No allocation.
 * Crossing a host commit or mutating sealed input refuses before any draws.
 * Successful consume publishes CPU captures and commits frame counters. */
rmgui_native_result_t rmgui_native_consume(rmgui_native_t *native);
/* Cancel outside passes; release input and roll back pending atlas/captures.
 * After GPU work a host commit is still required. NULL is a no-op. */
void rmgui_native_cancel(rmgui_native_t *native);
/* Return committed counters by value, or all zero for NULL. */
rmgui_native_stats_t rmgui_native_stats(const rmgui_native_t *native);
/* Last prepare diagnostic, retained through consume/cancel. Command index is
 * local to the identified opcode's stream. NULL/before prepare returns ARGS,
 * capacity NONE, RMGUI_CMD_COUNT/SIZE_MAX and zero attempted counters. */
rmgui_native_status_t rmgui_native_status(const rmgui_native_t *native);
#endif
