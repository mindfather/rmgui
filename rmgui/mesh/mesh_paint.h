#ifndef RMGUI_MESH_PAINT_H
#define RMGUI_MESH_PAINT_H

#include "mesh.h"

typedef struct {
    float position[3], target[3], up[3], scale;
} rmgui_mesh_camera_t;

typedef struct {
    float light[3], threshold[2], bands[3][3];
    float rim_threshold, rim_tint[3];
    rmgui_color_t outline;
    int outline_width, supersample;
    int start_orb;
} rmgui_mesh_style_t;

rmgui_mesh_camera_t rmgui_mesh_camera_default(void);
rmgui_mesh_style_t rmgui_mesh_style_default(void);
rmgui_mesh_style_t rmgui_mesh_style_start_orb(int hovered);
size_t rmgui_mesh_scratch_size(const rmgui_mesh_model_t *model,
    int width, int height, int supersample);
rmgui_mesh_result_t rmgui_mesh_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                                     rmgui_rect_t clip,
                                     const rmgui_mesh_instance_t *instance,
                                     const rmgui_mesh_camera_t *camera,
                                     const rmgui_mesh_style_t *style,
                                     void *scratch, size_t scratch_size);

rmgui_mesh_result_t rmgui_mesh_paint_surface(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t scratch_size);

#endif /* RMGUI_MESH_PAINT_H */
