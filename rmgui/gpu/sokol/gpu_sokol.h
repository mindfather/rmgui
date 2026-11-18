#ifndef RMGUI_GPU_SOKOL_H
#define RMGUI_GPU_SOKOL_H

#ifndef SOKOL_GFX_INCLUDED
#include <sokol_gfx.h>
#endif
#include "fb.h"
#include "geom.h"

typedef struct rmgui_gpu rmgui_gpu_t;

typedef struct rmgui_gpu_surface rmgui_gpu_surface_t;

typedef enum {
    RMGUI_GPU_OK = 0,
    RMGUI_GPU_E_ARGS = -1,
    RMGUI_GPU_E_VIEW = -2,
    RMGUI_GPU_E_STATE = -3,
    RMGUI_GPU_E_LIMIT = -4,
    RMGUI_GPU_E_BACKEND = -5
} rmgui_gpu_result_t;

typedef struct {
    sg_pixel_format color_format;
    sg_pixel_format depth_format;
    int sample_count;
} rmgui_gpu_desc_t;

typedef enum {
    RMGUI_GPU_ALPHA_STRAIGHT,
    RMGUI_GPU_ALPHA_PREMULTIPLIED
} rmgui_gpu_alpha_t;

typedef struct {
    float x, y, w, h;
} rmgui_gpu_src_t;

typedef struct {
    sg_view view;
    int width, height;
    rmgui_gpu_src_t src;
    rmgui_gpu_alpha_t alpha;
    int linear;
    int v_up;
} rmgui_gpu_texture_t;

typedef struct {
    int pass_w, pass_h;
} rmgui_gpu_frame_t;

rmgui_gpu_result_t rmgui_gpu_create(rmgui_gpu_t **out, const rmgui_gpu_desc_t *d);

void rmgui_gpu_destroy(rmgui_gpu_t *g);

rmgui_gpu_result_t rmgui_gpu_surface_create(rmgui_gpu_t *g,
                                            rmgui_gpu_surface_t **out,
                                            int w, int h);

void rmgui_gpu_surface_destroy(rmgui_gpu_surface_t *s);

rmgui_gpu_result_t rmgui_gpu_surface_write(rmgui_gpu_surface_t *s,
                                           const rmgui_fb_t *fb,
                                           rmgui_rect_t dirty);

void rmgui_gpu_begin(rmgui_gpu_t *g, const rmgui_gpu_frame_t *f);

rmgui_gpu_result_t rmgui_gpu_draw_surface(rmgui_gpu_t *g,
                                          const rmgui_gpu_surface_t *s,
                                          rmgui_rect_t dst, rmgui_rect_t clip);

rmgui_gpu_result_t rmgui_gpu_draw_texture(rmgui_gpu_t *g,
                                          const rmgui_gpu_texture_t *t,
                                          rmgui_rect_t dst, rmgui_rect_t clip,
                                          rmgui_color_t tint);

void rmgui_gpu_end(rmgui_gpu_t *g);

#endif /* RMGUI_GPU_SOKOL_H */
