/* Optional volume renderer; not included by the RMGui umbrella.
 * The host owns sokol's implementation, context, setup/shutdown, passes and
 * commits. All calls use its sg thread; destroy before sg_shutdown.
 */
#ifndef RMGUI_GPU_CLOUD_ORB_H
#define RMGUI_GPU_CLOUD_ORB_H

#include "gpu_sokol.h"

/* Owned shader, pipeline and immutable fullscreen triangle for one target format. */
typedef struct rmgui_gpu_cloud_orb rmgui_gpu_cloud_orb_t;

/* Exactly eight contiguous, 16-byte-aligned vec4 uniforms (128 bytes).
 * Coordinates are model-local; the sphere is centered at zero. Camera axes
 * must be orthonormal; forward points into the scene. All values must be finite.
 * camera_origin.xyz = eye, w unused. camera_right.xyz = right, w = tan(fovY/2)*aspect.
 * camera_up.xyz = up, w = tan(fovY/2). camera_forward.xyz = forward, w = radius > 0.
 * Radius must be a normal float (>= FLT_MIN), and is used without enlargement.
 * eye/radius and its squared length, and radius times nonnegative haze/cloud
 * extinction, must fit in finite float arithmetic; otherwise draw returns E_ARGS.
 * light_dir.xyz = unit vector TOWARD light, w = strength.
 * dark_color.rgb / light_color.rgb = LINEAR RGB; w = haze / cloud extinction
 * in inverse model-local distance. motion = phase radians, activity [0,1],
 * detail scale (shader clamps 1..12), ray steps (shader clamps 16..64).
 */
typedef struct {
    _Alignas(16) float camera_origin[4];
    float camera_right[4];
    float camera_up[4];
    float camera_forward[4];
    float light_dir[4];
    float dark_color[4];
    float light_color[4];
    float motion[4];
} rmgui_gpu_cloud_orb_params_t;

/* Zero initializes idle motion. Phase lies in [0,2*pi); activity in [0,1]. */
typedef struct {
    double phase;
    double activity;
} rmgui_gpu_cloud_orb_motion_t;

/* Allocate outside a host pass. Explicit formats/sample count match that pass.
 * Failure leaves *out unchanged; E_ARGS invalid desc, E_STATE no sg/outside-pass
 * violation, E_BACKEND unsupported target/backend or allocation/resource failure.
 */
rmgui_gpu_result_t rmgui_gpu_cloud_orb_create(rmgui_gpu_cloud_orb_t **out,
                                             const rmgui_gpu_desc_t *desc);

/* Release outside a pass; NULL is a no-op. */
void rmgui_gpu_cloud_orb_destroy(rmgui_gpu_cloud_orb_t *g);

/* Return delivered palette/camera defaults, radius .99, detail 3.8, 48 steps.
 * aspect must be finite and positive; recompute when destination aspect changes.
 * Assign motion.phase/activity to motion[0]/[1] before drawing.
 */
rmgui_gpu_cloud_orb_params_t rmgui_gpu_cloud_orb_default_params(float aspect);

/* Integrate continuous phase and activity: hover rises in 2s, exit falls in .5s.
 * dt is finite, nonnegative seconds. hovered must be 0 or 1. Invalid state or
 * arguments return E_ARGS without mutation; otherwise returns OK.
 */
rmgui_gpu_result_t rmgui_gpu_cloud_orb_motion_update(
    rmgui_gpu_cloud_orb_motion_t *motion, int hovered, float dt);

/* Begin INSIDE the host pass with positive target dimensions. Invalid inputs
 * leave the region inactive. State clobbered through end: pipeline, bindings,
 * uniforms, viewport and scissor. The host reapplies its state afterwards.
 */
void rmgui_gpu_cloud_orb_begin(rmgui_gpu_cloud_orb_t *g,
                              const rmgui_gpu_frame_t *frame);

/* Allocation-free volume draw in top-left, y-down dst/clip device pixels.
 * Nonempty clip intersects dst and target. Failure changes no GPU state or target:
 * E_ARGS for invalid/nonfinite uniforms, empty rectangles, dst endpoints or
 * target-height-minus-dst-bottom outside int range; E_LIMIT for dst dimensions
 * above sg_query_limits().max_image_size_2d (the conservative viewport limit);
 * E_STATE outside an active region/pass, E_BACKEND for lost resources.
 * Uniform input is never mutated.
 * Output is straight LINEAR RGBA; RGB blends SRC_ALPHA/ONE_MINUS_SRC_ALPHA,
 * alpha ONE/ONE_MINUS_SRC_ALPHA. No depth writes or scene-depth intersection.
 * Draw after opaque content and before the transparent shell. The host must use
 * an sRGB attachment or a linear intermediate with a later transfer pass; never
 * blend linear output into an already sRGB-encoded UNORM target.
 */
rmgui_gpu_result_t rmgui_gpu_cloud_orb_draw(rmgui_gpu_cloud_orb_t *g,
    const rmgui_gpu_cloud_orb_params_t *params, rmgui_rect_t dst, rmgui_rect_t clip);

/* Deactivate without ending the host pass or restoring any host state. */
void rmgui_gpu_cloud_orb_end(rmgui_gpu_cloud_orb_t *g);

#endif /* RMGUI_GPU_CLOUD_ORB_H */
