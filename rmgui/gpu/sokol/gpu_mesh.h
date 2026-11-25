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

/* Retained raster-to-texture rendering of a large pose that matches
 * rmgui_mesh_large_paint onto a transparent-black RGBA8 destination. */
typedef struct rmgui_gpu_mesh_raster rmgui_gpu_mesh_raster_t;

typedef struct {
    int max_width, max_height;
    int max_supersample;
    int max_outline_width;
    size_t memory_limit;
} rmgui_gpu_mesh_raster_desc_t;

enum {
    RMGUI_GPU_MESH_RASTER_NEEDS_BACKEND = 1,
    RMGUI_GPU_MESH_RASTER_NEEDS_FLOAT_TARGET = 2,
    RMGUI_GPU_MESH_RASTER_NEEDS_FLOAT_BLEND = 4,
    RMGUI_GPU_MESH_RASTER_NEEDS_DEPTH_TARGET = 8,
    RMGUI_GPU_MESH_RASTER_NEEDS_SIZE = 16,
    RMGUI_GPU_MESH_RASTER_NEEDS_MEMORY = 32
};

typedef struct {
    uint32_t missing;
    int max_side;
    size_t bytes;
} rmgui_gpu_mesh_raster_caps_t;

typedef struct {
    sg_image image;
    sg_view view;
    int width, height, v_up;
} rmgui_gpu_mesh_raster_tile_t;

rmgui_gpu_result_t rmgui_gpu_mesh_raster_query(const rmgui_gpu_mesh_t *mesh,
                                               const rmgui_gpu_mesh_raster_desc_t *desc,
                                               rmgui_gpu_mesh_raster_caps_t *out);

rmgui_gpu_result_t rmgui_gpu_mesh_raster_create(rmgui_gpu_mesh_raster_t **out,
                                                rmgui_gpu_mesh_t *mesh,
                                                const rmgui_gpu_mesh_raster_desc_t *desc);

void rmgui_gpu_mesh_raster_destroy(rmgui_gpu_mesh_raster_t *r);

rmgui_gpu_result_t rmgui_gpu_mesh_raster_prepare(rmgui_gpu_mesh_raster_t *r,
                                                 const rmgui_mesh_large_instance_t *instance,
                                                 int width, int height, rmgui_rect_t clip,
                                                 const rmgui_mesh_camera_t *camera,
                                                 const rmgui_mesh_style_t *style,
                                                 int *rendered);

rmgui_gpu_result_t rmgui_gpu_mesh_raster_tile(const rmgui_gpu_mesh_raster_t *r,
                                              rmgui_gpu_mesh_raster_tile_t *out);

void rmgui_gpu_mesh_end(rmgui_gpu_mesh_t *g);

#endif /* RMGUI_GPU_MESH_H */
