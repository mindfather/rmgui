#ifndef RMGUI_MESH_LARGE_PAINT_H
#define RMGUI_MESH_LARGE_PAINT_H

#include "mesh_large.h"
#include "mesh_paint.h"

size_t rmgui_mesh_large_scratch_size(const rmgui_mesh_large_model_t *model,
                                    int width, int height, int supersample);
rmgui_mesh_result_t rmgui_mesh_large_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                                         rmgui_rect_t clip,
                                         const rmgui_mesh_large_instance_t *instance,
                                         const rmgui_mesh_camera_t *camera,
                                         const rmgui_mesh_style_t *style,
                                         void *scratch, size_t scratch_size);

#endif
