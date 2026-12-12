#ifndef RMGUI_GPU_MESH_INTERNAL_H
#define RMGUI_GPU_MESH_INTERNAL_H

#include "gpu_mesh.h"

/* Outside a pass, render color and, if supplied, both normal/material and
 * depth/slope views. All targets share the given frame extent and depth view.
 * The pose is borrowed only for this call. */
rmgui_gpu_result_t rmgui__gpu_mesh_large_render_targets(rmgui_gpu_mesh_t *g,
    const rmgui_mesh_large_instance_t *instance, const rmgui_gpu_frame_t *frame,
    rmgui_rect_t dst, const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    sg_view color, sg_view depth, const sg_view surfaces[2]);

#endif
