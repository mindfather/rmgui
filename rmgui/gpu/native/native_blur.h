#ifndef RMGUI_NATIVE_BLUR_H
#define RMGUI_NATIVE_BLUR_H
#include "native_frame.h"

/* Task parameter rows: source rect; clamp rect; mode/axisX/axisY/center;
 * four offset/weight pairs; silhouette rect; TL/TR/BR/BL radii. Rectangles
 * use logical top-left texels. EXACT copies transparent RGB and writes zero
 * outside the source. Other modes clamp to the declared ROI before sampling.
 * CONVERT axisX=0 uses the view alpha tag, 1 forces straight, 2 premultiplied.
 * REDUCE preserves the exact 2x source lattice and linear moments.
 * AREA axisX=0 integrates X, 1 integrates Y; axisY=1 converts each straight
 * sample to premultiplied, 2 keeps premultiplied samples. Integer source
 * texels are integrated directly over each destination footprint.
 * GAUSSIAN stores its active positive/negative pair count in row 3.z.
 * LAYER_SHADOW axisX=blur px, axisY=integer hollow flag.
 * Every dependency has one distinct sampled source and destination target. */
enum { RMGUI_NATIVE_BLUR_ROWS=9 };
enum { RMGUI_NATIVE_BLUR_EXACT, RMGUI_NATIVE_BLUR_CONVERT, RMGUI_NATIVE_BLUR_REDUCE,
    RMGUI_NATIVE_BLUR_LAYER_SHADOW, RMGUI_NATIVE_BLUR_GAUSSIAN, RMGUI_NATIVE_BLUR_AREA };
/* Common instance kinds. Affine maps integer device-pixel offsets from the
 * instance-rect origin: p0=(m00,m01,first_u,opacity), p1=(m10,m11,first_v,solid).
 * Solid layers carry the child's opaque RGB in tint, with group alpha.
 * Derivatives and first-pixel origins use the recorded Q16 ownership grid.
 * MASKED uses p0=rounded rect,p1=A8 mapping,resource=radius.
 * DISTANCE_GLOW/FRAME use p0=silhouette rect,p1=TL/TR/BR/BL radii,
 * resource=falloff support px. FRAME and hollow layer mask clamped radii
 * above 2048 refuse before work: their float pixel-row ownership requires
 * exactly representable squared coordinates. */
enum { RMGUI_NATIVE_SURFACE_PLAIN, RMGUI_NATIVE_SURFACE_AFFINE,
    RMGUI_NATIVE_SURFACE_MASKED, RMGUI_NATIVE_SURFACE_SHADOW,
    RMGUI_NATIVE_SURFACE_DISTANCE_GLOW, RMGUI_NATIVE_SURFACE_DISTANCE_FRAME };

/* Parent-owned create-time state and bounded surface/snapshot reservations. */
void **rmgui__native_effect_state(rmgui_native_t *,unsigned);
rmgui_native_result_t rmgui__native_effect_target(rmgui__native_context_t *,
    int,int,rmgui__gpu_slot_id *);
void rmgui__native_effect_target_release(rmgui__native_context_t *,rmgui__gpu_slot_id);
rmgui_native_result_t rmgui__native_effect_snapshot(rmgui__native_context_t *,
    rmgui_rect_t,rmgui__gpu_slot_id *);

/* Emit a COPY task into an already reserved, distinct target. exact preserves
 * all source bytes; conversion produces encoded premultiplied RGBA. */
rmgui_native_result_t rmgui__native_blur_copy(rmgui__native_context_t *,
    rmgui__gpu_slot_id,rmgui_rect_t,rmgui__gpu_slot_id,int,int,int);
/* Only the draw scissor changes; source mapping, target extent and clear stay intact. */
rmgui_native_result_t rmgui__native_blur_copy_scissored(rmgui__native_context_t *,
    rmgui__gpu_slot_id,rmgui_rect_t,rmgui__gpu_slot_id,int,int,int,rmgui_rect_t);
/* Count variance-composing true-paired stages at working sigma in [0,4].
 * Zero returns zero; positive sigma returns ceil((sigma/(8/3))^2), increased
 * only if float-rounded stage support would exceed eight texels per side. */
unsigned rmgui__native_blur_stage_count(float working_sigma);
/* The root planner walks immutable Gaussian commands in reverse painter order.
 * Map future-device demand to output and ordered backdrop or capture reads. */
rmgui_native_result_t rmgui__native_blur_root_roi(const rmgui__native_context_t *,rmgui_rect_t,
    rmgui_rect_t *,rmgui_rect_t *,int *);
rmgui_rect_t rmgui__native_effect_blur_clip(rmgui__native_context_t *,rmgui_rect_t);
/* Make the declared rounded layer-shadow mask with its signed-distance
 * quadratic B-spline falloff and 3*blur halo. Hollow clears the integer face
 * on the source grid before affine filtering. No convolution is scheduled. */
rmgui_native_result_t rmgui__native_blur_layer_shadow(rmgui__native_context_t *,
    rmgui_rect_t,int,int,int,rmgui__gpu_slot_id *,rmgui_rect_t *);
/* Directly area-reduce each source axis whose shrink ratio exceeds two to
 * its final destination extent; leave other axes at source resolution.
 * Returns a zero-origin premultiplied surface and its logical dimensions.
 * At most two axis passes; no reduced axes means one conversion pass.
 * Invalid extents, imprecise/out-of-view ROI and R8 sources are refused.
 * Scheduling uses existing bounded target reservations; no GPU work occurs here. */
rmgui_native_result_t rmgui__native_blur_minify(rmgui__native_context_t *,
    rmgui__gpu_slot_id,rmgui_rect_t,int,int,rmgui__gpu_slot_id *,rmgui_rect_t *);
/* As minify, with an explicit straight/premultiplied source interpretation.
 * This supports the recorded COMPOSITE child-byte contract. R8 is refused. */
rmgui_native_result_t rmgui__native_blur_minify_as(rmgui__native_context_t *,
    rmgui__gpu_slot_id,rmgui_rect_t,int,int,rmgui_native_alpha_t,
    rmgui__gpu_slot_id *,rmgui_rect_t *);
/* Append a tinted premultiplied surface. OVER aliases PREMULTIPLIED;
 * ADD/REPLACE are supported and INVERT refuses before reservations. */
rmgui_native_result_t rmgui__native_surface_composite(rmgui__native_context_t *,
    rmgui__gpu_slot_id,rmgui_rect_t,rmgui_rect_t,rmgui_rect_t,rmgui_color_t,
    rmgui__native_blend_t);
/* Append an isolated layer with float inverse transform and one group opacity. */
rmgui_native_result_t rmgui__native_surface_affine(rmgui__native_context_t *,
    rmgui__gpu_slot_id,int,int,rmgui_rect_t,rmgui_rect_t,
    const rmgui_layer_transform_t *);
/* Composite a transformed declared shadow, applying device-pixel shadow
 * offsets and group opacity once. The mask already owns its rounded hollow;
 * local bounds maps its surface into the element's coordinate system. */
rmgui_native_result_t rmgui__native_surface_shadow(rmgui__native_context_t *,
    rmgui__gpu_slot_id,rmgui_rect_t,rmgui_rect_t,rmgui_rect_t,
    const rmgui_layer_transform_t *,const rmgui_layer_shadow_t *);

/* Create/release only outside passes; draw only inside the scheduled pass. */
rmgui_native_result_t rmgui__native_blur_program_create(rmgui_native_t *);
void rmgui__native_blur_program_release(rmgui_native_t *);
void rmgui__native_blur_program_draw(rmgui_native_t *,const rmgui__native_pass_t *);
void rmgui__native_blur_program_draw_run(rmgui_native_t *,
    const rmgui__native_pass_t *,const rmgui__native_run_t *);
/* Draw a direct copy in an active pass, without touching schedule/storage. */
void rmgui__native_blur_copy_draw(rmgui_native_t *,const rmgui__native_pass_t *,
    rmgui__gpu_slot_id,rmgui_rect_t,int);
#endif
