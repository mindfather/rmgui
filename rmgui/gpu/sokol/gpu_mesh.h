/* gpu_mesh.h — retained cel meshes in a host-owned sokol render pass. */
#ifndef RMGUI_GPU_MESH_H
#define RMGUI_GPU_MESH_H

#include "gpu_sokol.h"
#include "mesh_paint.h"
#include "mesh_large_paint.h"

/* One immutable model's GPU geometry, atlas and target-specific pipelines.
 * The model is borrowed and must remain live and immutable until destruction.
 * Variable-sized CPU tables are allocated from the actual model counts at
 * creation, not fixed library ceilings. Geometry indices/counts passed to sg
 * draws must fit int; texture/destination dimensions follow the device limits.
 * All operations run on the host sg thread; no sg implementation is supplied. */
typedef struct rmgui_gpu_mesh rmgui_gpu_mesh_t;

/* Upload vertices, indices and atlas once, outside a pass. desc must match the
 * host attachments, including a depth attachment and positive sample count.
 * Returns E_ARGS for invalid model/desc, E_STATE for unavailable sg or an active
 * pass, E_LIMIT for device/budget limits, E_BACKEND for resource failure.
 * Failure preserves *out. No ownership of model or host resources transfers. */
rmgui_gpu_result_t rmgui_gpu_mesh_create(rmgui_gpu_mesh_t **out,
                                         const rmgui_gpu_desc_t *desc,
                                         const rmgui_mesh_model_t *model);

/* Upload a large model with uint32 indices and its declared base-level atlas
 * filter/wrap modes. RGB is sRGB-decoded before bilinear filtering. Same
 * ownership, target, state and transactional output contract as mesh_create. */
rmgui_gpu_result_t rmgui_gpu_mesh_large_create(rmgui_gpu_mesh_t **out,
                                               const rmgui_gpu_desc_t *desc,
                                               const rmgui_mesh_large_model_t *model);

/* Release outside all passes, before sg_shutdown; NULL is safe. */
void rmgui_gpu_mesh_destroy(rmgui_gpu_mesh_t *g);

/* Begin inside a host render pass with depth cleared to 1. Invalid state or
 * dimensions leave the region inactive. The region clobbers pipeline, bindings,
 * uniforms, viewport and scissor; the host must reapply its own state after end.
 * Mesh depth is fitted to each pose; separate draws must use nonoverlapping
 * destination rectangles or independently cleared depth. */
void rmgui_gpu_mesh_begin(rmgui_gpu_mesh_t *g, const rmgui_gpu_frame_t *frame);

/* Draw a pose of the borrowed model with CPU camera, cel, rim and radial-orb
 * semantics. No allocation or geometry/atlas upload. Complete finite, affine,
 * nonsingular pose/camera/style preflight precedes any GPU state changes/draws;
 * E_ARGS refuses invalid arguments, E_STATE an inactive/out-of-pass region,
 * E_BACKEND invalid GPU resources, E_LIMIT excessive dimensions.
 * UV edits must be constant translations per primitive (including badge digits);
 * other UV edits are refused. Empty clip intersections are successful no-ops.
 * Outline is an inverted hull expanded by outline_width device pixels in the
 * projected vertex-normal direction, not the CPU screen-space silhouette and
 * internal-edge algorithm. CPU supersample is validated but host sample_count
 * controls GPU antialiasing. Lighting/atlas decoding is linear. SRGB8A8 targets
 * keep layer blending linear; other color targets receive sRGB-encoded output
 * and therefore blend in encoded space. Transparent target RGB follows hardware
 * blending, not CPU straight-alpha framebuffer presentation. No clouds are drawn. */
rmgui_gpu_result_t rmgui_gpu_mesh_draw(rmgui_gpu_mesh_t *g,
                                       const rmgui_mesh_instance_t *instance,
                                       rmgui_rect_t dst, rmgui_rect_t clip,
                                       const rmgui_mesh_camera_t *camera,
                                       const rmgui_mesh_style_t *style);

/* Draw a large pose using per-primitive UV offsets. Same preflight, pixel and
 * host-pass contract as mesh_draw; use the shared begin/end/destroy lifecycle.
 * No allocation or geometry/atlas upload. */
rmgui_gpu_result_t rmgui_gpu_mesh_large_draw(rmgui_gpu_mesh_t *g,
                                             const rmgui_mesh_large_instance_t *instance,
                                             rmgui_rect_t dst, rmgui_rect_t clip,
                                             const rmgui_mesh_camera_t *camera,
                                             const rmgui_mesh_style_t *style);

/* End without ending the host pass, restoring state or committing. */
void rmgui_gpu_mesh_end(rmgui_gpu_mesh_t *g);

#endif /* RMGUI_GPU_MESH_H */
