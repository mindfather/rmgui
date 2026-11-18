#ifndef RMGUI_GPU_CLOUD_ORB_H
#define RMGUI_GPU_CLOUD_ORB_H

#include "gpu_sokol.h"

typedef struct rmgui_gpu_cloud_orb rmgui_gpu_cloud_orb_t;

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

typedef struct {
    double phase;
    double activity;
} rmgui_gpu_cloud_orb_motion_t;

rmgui_gpu_result_t rmgui_gpu_cloud_orb_create(rmgui_gpu_cloud_orb_t **out,
                                             const rmgui_gpu_desc_t *desc);

void rmgui_gpu_cloud_orb_destroy(rmgui_gpu_cloud_orb_t *g);

rmgui_gpu_cloud_orb_params_t rmgui_gpu_cloud_orb_default_params(float aspect);

rmgui_gpu_result_t rmgui_gpu_cloud_orb_motion_update(
    rmgui_gpu_cloud_orb_motion_t *motion, int hovered, float dt);

void rmgui_gpu_cloud_orb_begin(rmgui_gpu_cloud_orb_t *g,
                              const rmgui_gpu_frame_t *frame);

rmgui_gpu_result_t rmgui_gpu_cloud_orb_draw(rmgui_gpu_cloud_orb_t *g,
    const rmgui_gpu_cloud_orb_params_t *params, rmgui_rect_t dst, rmgui_rect_t clip);

void rmgui_gpu_cloud_orb_end(rmgui_gpu_cloud_orb_t *g);

#endif /* RMGUI_GPU_CLOUD_ORB_H */
