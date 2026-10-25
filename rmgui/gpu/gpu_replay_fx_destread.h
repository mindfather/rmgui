#ifndef RMGUI_GPU_REPLAY_FX_DESTREAD_H
#define RMGUI_GPU_REPLAY_FX_DESTREAD_H
#include "gpu_replay.h"

/* Destination blend contract (linear UNORM RGBA8, no sRGB conversion):
 * RECT/PIXEL/HLINE/VLINE/OUTLINE/ROUNDED/LINE, AA OVER, gradients OVER,
 * rounded stroke/glow OVER, masked/shaped BLIT, NINE/TILE/SHADE, GLYPH,
 * radial/noise backdrop OVER, EMBOSS, PARTICLES OVER and MASK_FILL use
 * straight source RGB with integer effective alpha a. RGB =
 * round((a*s + (255-a)*d)/255); alpha = a + round((255-a)*da/255).
 * Fixed factors are SRC_ALPHA/ONE_MINUS_SRC_ALPHA for RGB, and
 * ONE/ONE_MINUS_SRC_ALPHA for alpha. Alpha must NOT be multiplied twice.
 *
 * LAYER/LAYER_SHADOW/COMPOSITE and BACKDROP_TILE OVER use premultiplied
 * source bytes: result = s + round(d*(255-sa)/255), including alpha.
 * Fixed factors ONE/ONE_MINUS_SRC_ALPHA reproduce this equation, subject
 * to implementation-dependent UNORM rounding.
 *
 * Every ADD variant (AA, gradient, rounded stroke/glow, backdrop, particles)
 * first rounds the source RGB times effective alpha to bytes. Add those
 * premultiplied bytes with ONE/ONE and clamp each RGBA channel to 255.
 * SRC_ALPHA/ONE is NOT equivalent: premultiplication rounds before addition.
 * No OVER/ADD variant preserves destination alpha; INVERT alone masks alpha.
 *
 * Fixed-function OVER is not guaranteed integer-exact by GL/WebGL. Select
 * the snapshot integer kernel for a zero-LSB contract; division is the CPU
 * divide_255 rule, (n+128+((n+128)>>8))>>8. Snapshot passes preserve command
 * order, including overlap within one particle or emboss command.
 *
 * REPLACE, VGRAD and copy BLIT do not read destination. Direct-to-host is
 * valid without CAPTURE or a sampling blend implementation: host prior
 * pixels remain visible. Snapshot mode draws the complete logical root;
 * only final REPLACE uses damage. CAPTURE ignores its command clip/damage,
 * preserves alpha verbatim, zeros out-of-root pixels, and has no effect on
 * the current scope. A scope cannot capture parent pixels.
 * CPU-visible capture results are staged during prepare and committed only by
 * successful consume; failed prepare and cancel leave caller pixels intact.
 * With a readback callback, the family reserves desc.upload_bytes readback
 * bytes and desc.image_resources capture plans at create (zero uses resources).
 * Preflight rejects cumulative CPU-visible capture bytes above that bound;
 * GPU-only captures reserve no readback bytes.
 */

/* Private destination surface: physical extent is fixed at create. Logical
 * captures occupy its top-left corner; padding is never part of a resource. */
typedef struct {
    sg_image image;
    sg_view view, attachment;
    int width, height;
} rmgui__destread_surface_t;
/* Caller-owned fixed storage. No function allocates CPU memory. GPU handles
 * are created by create/grow and released outside passes. */
typedef struct {
    rmgui__destread_surface_t root[2], *captures;
    size_t capture_capacity, passes, copies;
    unsigned current;
    int width, height;
    sg_shader shader;
    sg_pipeline replace, invert, straight, premultiplied, additive;
    sg_sampler sampler;
    int active;
} rmgui__destread_t;
/* Create two RGBA8 roots and count capture surfaces, all bounded by positive
 * extents. slots has count writable elements and out is zero-initialized.
 * Failure leaves a partially initialized object releasable by release. */
rmgui_replay_result_t rmgui__destread_create(rmgui__destread_t *out,
    int width, int height, rmgui__destread_surface_t *slots, size_t count,
    int capture_width, int capture_height);
/* Replace both idle roots with larger positive extents outside passes, retaining
 * pipelines and capture surfaces. Failure preserves every original handle.
 * Existing root pixels are scratch and are not copied. No-op allocates nothing. */
rmgui_replay_result_t rmgui__destread_grow(rmgui__destread_t *state, int width, int height);
/* Release initialized GPU handles outside passes. CPU storage remains owned
 * by the caller. NULL is a no-op. */
void rmgui__destread_release(rmgui__destread_t *state);
/* Begin root preparation outside passes. Initial is an immutable RGBA8 image
 * of exactly root extent, or zero only with transparent_initial. Root output
 * is REPLACE, not composite-over. This facility only writes GPU captures;
 * replay hooks invoke the host readback callback for CPU-visible resources. */
rmgui_replay_result_t rmgui__destread_begin(rmgui__destread_t *state,
    sg_view initial, int transparent_initial);
/* Begin with a logical frame no larger than the allocated roots. initial_v_up
 * selects render-target bottom-up storage, otherwise uploaded top-down rows. */
rmgui_replay_result_t rmgui__destread_begin_extent(rmgui__destread_t *state,
    sg_view initial, int transparent_initial, int width, int height, int initial_v_up);
/* Draw INVERT in an active RGBA8 single-sample pass. RGB is complemented;
 * alpha is masked. Effective scissor is rect intersect clip intersect damage
 * intersect framebuffer. width/height are the current pass dimensions. */
void rmgui__destread_invert(rmgui__destread_t *state, int width, int height,
    rmgui_rect_t rect, rmgui_rect_t clip, rmgui_rect_t damage);
/* Copy a root rect in order to a preallocated slot, ignoring command clip and
 * damage as CPU CAPTURE does. Out-of-root pixels are zero. Positive source
 * extent must fit the slot. Returns before any pass mutation on invalid args;
 * the next root segment is active on success. */
rmgui_replay_result_t rmgui__destread_capture(rmgui__destread_t *state,
    size_t slot, rmgui_rect_t source);
/* End the current root segment outside the host pass. */
void rmgui__destread_end(rmgui__destread_t *state);
/* Replace damaged host pixels with the finished root in an active host pass
 * of root extent. Empty damage emits no draw. Never starts/ends host passes. */
void rmgui__destread_consume(rmgui__destread_t *state, rmgui_rect_t damage);
/* End the active root segment and start a spare root containing its snapshot.
 * Return the old root view for integer destination sampling with blending
 * disabled. Coordinates use physical root height minus one minus device y.
 * One full-root copy and one extra pass per call. The pass remains active;
 * subsequent draws must never sample the new root attachment. */
sg_view rmgui__destread_exact_begin(rmgui__destread_t *state);
/* Draw a straight color with one of the fixed blend profiles: 0 REPLACE,
 * 1 straight OVER, 2 premultiplied OVER, 3 premultiplied ADD. Color bytes must
 * already include the CPU kernel's integer coverage/premultiplication. */
void rmgui__destread_solid(rmgui__destread_t *state, int width, int height,
    rmgui_rect_t rect, rmgui_rect_t clip, rmgui_color_t color, unsigned blend);
/* Integer exact texture blend in the active root: mode 1 straight OVER,
 * 2 premultiplied OVER, 3 premultiplied ADD. Source is root-sized RGBA8,
 * bottom-up render-target orientation. Bounds are device coordinates.
 * Uses exact_begin's snapshot and one blended draw; no CPU readback. */
void rmgui__destread_exact(rmgui__destread_t *state, sg_view source,
    rmgui_rect_t bounds, unsigned mode);
/* Fixed-function version of exact using the same source mapping and modes.
 * OVER rounding is backend-dependent; integer ADD with pre-rounded source
 * is exact on RGBA8. The active root attachment must not alias source. */
void rmgui__destread_texture(rmgui__destread_t *state, sg_view source,
    rmgui_rect_t bounds, unsigned mode);
/* Copy between distinct prevalidated surfaces outside passes. Source logical
 * bounds may be smaller than its physical allocation. The copy target's
 * logical extent is source.w/h; padding is cleared to transparent black. */
void rmgui__destread_copy_into(rmgui__destread_t *state,
    const rmgui__destread_surface_t *from, int width, int height,
    const rmgui__destread_surface_t *to, rmgui_rect_t source);
/* Shared root callbacks for snapshot-requiring opcode families. Each family's
 * hook flags selects REPLAY_OP_DESTINATION_SNAPSHOT and these callback values.
 * INVERT registration owns the shared create-time state. */
rmgui_replay_result_t rmgui__replay_destread_prepare_root(rmgui_replay_t *replay);
void rmgui__replay_destread_consume_root(rmgui_replay_t *replay);
/* Borrow the shared root state during a family callback. Lifetime is replay. */
rmgui__destread_t *rmgui__replay_destread_state(rmgui_replay_t *replay);
/* Snapshot the active marker scope. Root markers ping-pong; isolated layers
 * copy to the spare root then resume their own attachment. The returned view
 * uses the roots' physical rows and is never the resumed attachment. */
sg_view rmgui__replay_destread_snapshot(rmgui_replay_t *replay,
    size_t index, int width, int height);
#endif
