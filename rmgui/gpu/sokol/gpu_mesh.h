#ifndef RMGUI_GPU_MESH_H
#define RMGUI_GPU_MESH_H

#include "gpu_sokol.h"
#include "mesh_paint.h"
#include "mesh_large_paint.h"

typedef struct rmgui_gpu_mesh rmgui_gpu_mesh_t;

rmgui_gpu_result_t rmgui_gpu_mesh_create(rmgui_gpu_mesh_t **out,
                                         const rmgui_gpu_desc_t *desc,
                                         const rmgui_mesh_model_t *model);

rmgui_gpu_result_t rmgui_gpu_mesh_large_create(rmgui_gpu_mesh_t **out,
                                               const rmgui_gpu_desc_t *desc,
                                               const rmgui_mesh_large_model_t *model);

void rmgui_gpu_mesh_destroy(rmgui_gpu_mesh_t *g);

void rmgui_gpu_mesh_begin(rmgui_gpu_mesh_t *g, const rmgui_gpu_frame_t *frame);

rmgui_gpu_result_t rmgui_gpu_mesh_draw(rmgui_gpu_mesh_t *g,
                                       const rmgui_mesh_instance_t *instance,
                                       rmgui_rect_t dst, rmgui_rect_t clip,
                                       const rmgui_mesh_camera_t *camera,
                                       const rmgui_mesh_style_t *style);

rmgui_gpu_result_t rmgui_gpu_mesh_large_draw(rmgui_gpu_mesh_t *g,
                                             const rmgui_mesh_large_instance_t *instance,
                                             rmgui_rect_t dst, rmgui_rect_t clip,
                                             const rmgui_mesh_camera_t *camera,
                                             const rmgui_mesh_style_t *style);

void rmgui_gpu_mesh_end(rmgui_gpu_mesh_t *g);

#endif /* RMGUI_GPU_MESH_H */
