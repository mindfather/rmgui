# gpu_cloud_orb.h contracts

Optional volume renderer; not included by the RMGui umbrella.
The host owns sokol's implementation, context, setup/shutdown, passes and
commits. All calls use its sg thread; destroy before sg_shutdown.

## `rmgui_gpu_cloud_orb_t`

Owned shader, pipeline and immutable fullscreen triangle for one target format.

## `rmgui_gpu_cloud_orb_params_t`

Exactly eight contiguous, 16-byte-aligned vec4 uniforms (128 bytes).
Coordinates are model-local; the sphere is centered at zero. Camera axes
must be orthonormal; forward points into the scene. All values must be finite.
camera_origin.xyz = eye, w unused. camera_right.xyz = right, w = tan(fovY/2)*aspect.
camera_up.xyz = up, w = tan(fovY/2). camera_forward.xyz = forward, w = radius &gt; 0.
Radius must be a normal float (&gt;= FLT_MIN), and is used without enlargement.
eye/radius and its squared length, and radius times nonnegative haze/cloud
extinction, must fit in finite float arithmetic; otherwise draw returns E_ARGS.
light_dir.xyz = unit vector TOWARD light, w = strength.
dark_color.rgb / light_color.rgb = LINEAR RGB; w = haze / cloud extinction
in inverse model-local distance. motion = phase radians, activity [0,1],
detail scale (shader clamps 1..12), ray steps (shader clamps 16..64).

## `rmgui_gpu_cloud_orb_motion_t`

Zero initializes idle motion. Phase lies in [0,2*pi); activity in [0,1].

## `rmgui_gpu_cloud_orb_create`

Allocate outside a host pass. Explicit formats/sample count match that pass.
Failure leaves *out unchanged; E_ARGS invalid desc, E_STATE no sg/outside-pass
violation, E_BACKEND unsupported target/backend or allocation/resource failure.

## `rmgui_gpu_cloud_orb_destroy`

Release outside a pass; NULL is a no-op.

## `rmgui_gpu_cloud_orb_default_params`

Return delivered palette/camera defaults, radius .99, detail 3.8, 48 steps.
aspect must be finite and positive; recompute when destination aspect changes.
Assign motion.phase/activity to motion[0]/[1] before drawing.

## `rmgui_gpu_cloud_orb_motion_update`

Integrate continuous phase and activity: hover rises in 2s, exit falls in .5s.
dt is finite, nonnegative seconds. hovered must be 0 or 1. Invalid state or
arguments return E_ARGS without mutation; otherwise returns OK.

## `rmgui_gpu_cloud_orb_begin`

Begin INSIDE the host pass with positive target dimensions. Invalid inputs
leave the region inactive. State clobbered through end: pipeline, bindings,
uniforms, viewport and scissor. The host reapplies its state afterwards.

## `rmgui_gpu_cloud_orb_draw`

Allocation-free volume draw in top-left, y-down dst/clip device pixels.
Nonempty clip intersects dst and target. Failure changes no GPU state or target:
E_ARGS for invalid/nonfinite uniforms, empty rectangles, dst endpoints or
target-height-minus-dst-bottom outside int range; E_LIMIT for dst dimensions
above sg_query_limits().max_image_size_2d (the conservative viewport limit);
E_STATE outside an active region/pass, E_BACKEND for lost resources.
Uniform input is never mutated.
Output is straight LINEAR RGBA; RGB blends SRC_ALPHA/ONE_MINUS_SRC_ALPHA,
alpha ONE/ONE_MINUS_SRC_ALPHA. No depth writes or scene-depth intersection.
Draw after opaque content and before the transparent shell. The host must use
an sRGB attachment or a linear intermediate with a later transfer pass; never
blend linear output into an already sRGB-encoded UNORM target.

## `rmgui_gpu_cloud_orb_end`

Deactivate without ending the host pass or restoring any host state.
