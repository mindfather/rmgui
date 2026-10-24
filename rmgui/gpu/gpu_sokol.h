/*
 * gpu_sokol.h — GPU compositing inside a host-owned sokol render pass.
 *
 * The consumer must use sokol_gfx.h commit
 * ba938930bd77e7ebcbe3871740a3e0c9d00c96c0: sokol structs cross this ABI by
 * value. The host owns one sokol_gfx implementation and its backend selection,
 * sg_setup/shutdown, devices, contexts, swapchains, passes and commits.
 * All calls run on that host's sg thread. Creation, destruction and uploads
 * run outside passes. Destroy surfaces before their compositor, and destroy
 * the compositor before sg_shutdown. No call takes ownership of host data.
 */
#ifndef RMGUI_GPU_SOKOL_H
#define RMGUI_GPU_SOKOL_H

#ifndef SOKOL_GFX_INCLUDED
#include <sokol_gfx.h>
#endif
#include "fb.h"
#include "geom.h"

/* One compositor per host sg instance and target attachment configuration. */
typedef struct rmgui_gpu rmgui_gpu_t;

/* Retained straight-alpha RGBA8 UI pixels; initially unwritten. */
typedef struct rmgui_gpu_surface rmgui_gpu_surface_t;

/* Results leave outputs unchanged and submit no draw on failure. */
typedef enum {
    RMGUI_GPU_OK = 0,          /* Operation completed. */
    RMGUI_GPU_E_ARGS = -1,    /* NULL, empty or out-of-range arguments. */
    RMGUI_GPU_E_VIEW = -2,    /* Invalid view or incompatible image. */
    RMGUI_GPU_E_STATE = -3,   /* Invalid sg/pass/region or unwritten surface. */
    RMGUI_GPU_E_LIMIT = -4,   /* Device or addressable size limit exceeded. */
    RMGUI_GPU_E_BACKEND = -5  /* Unsupported backend/format or resource failure. */
} rmgui_gpu_result_t;

/* Must equal the host's consuming pass attachments; sample_count is positive. */
typedef struct {
    sg_pixel_format color_format;
    sg_pixel_format depth_format;
    int sample_count;
} rmgui_gpu_desc_t;

/* RGB blend factors; alpha always uses ONE, ONE_MINUS_SRC_ALPHA. */
typedef enum {
    RMGUI_GPU_ALPHA_STRAIGHT,      /* SRC_ALPHA, ONE_MINUS_SRC_ALPHA. */
    RMGUI_GPU_ALPHA_PREMULTIPLIED  /* ONE, ONE_MINUS_SRC_ALPHA. */
} rmgui_gpu_alpha_t;

/* Picture texel bounds; fractional edges permit caller-specified half-texel insets. */
typedef struct {
    float x, y, w, h;
} rmgui_gpu_src_t;

/*
 * Borrowed VALID texture view of a single-sample 2D RGBA8 image's base mip.
 * width/height must equal the image dimensions. src lies within the picture,
 * x right and y down from picture top. v_up=0 puts picture top at storage
 * row 0; v_up=1 puts it at storage row height-1. UVs are texels / image size;
 * no atlas inset is added. linear selects linear rather than nearest sampling;
 * both clamp to image edges, not src edges, so linear atlas cells can bleed.
 */
typedef struct {
    sg_view view;
    int width, height;
    rmgui_gpu_src_t src;
    rmgui_gpu_alpha_t alpha;
    int linear;
    int v_up;
} rmgui_gpu_texture_t;

/* Target dimensions in device pixels; all dst/clip coordinates are top-left, y down. */
typedef struct {
    int pass_w, pass_h;
} rmgui_gpu_frame_t;

/* Allocate outside a pass; returns E_STATE without valid sg, E_BACKEND on failure. */
rmgui_gpu_result_t rmgui_gpu_create(rmgui_gpu_t **out, const rmgui_gpu_desc_t *d);

/* Release outside a pass, after all surfaces; NULL is a no-op. */
void rmgui_gpu_destroy(rmgui_gpu_t *g);

/* Allocate outside a pass; positive dimensions must fit max_image_size_2d. */
rmgui_gpu_result_t rmgui_gpu_surface_create(rmgui_gpu_t *g,
                                            rmgui_gpu_surface_t **out,
                                            int w, int h);

/* Release outside a pass; NULL is a no-op. */
void rmgui_gpu_surface_destroy(rmgui_gpu_surface_t *s);

/*
 * Upload dirty clipped to the surface, outside a pass, at most once per host
 * frame per surface. fb is borrowed, nonempty and exactly the surface size.
 * Empty clipped dirty returns E_ARGS. Subsequent writes preserve other pixels.
 */
rmgui_gpu_result_t rmgui_gpu_surface_write(rmgui_gpu_surface_t *s,
                                           const rmgui_fb_t *fb,
                                           rmgui_rect_t dirty);

/*
 * Begin a compositing region INSIDE a host render pass. Until end, calls
 * clobber pipeline, bindings, uniforms, viewport and scissor; the host must
 * reapply its own state afterwards. Invalid inputs leave the region inactive.
 */
void rmgui_gpu_begin(rmgui_gpu_t *g, const rmgui_gpu_frame_t *f);

/* Draw a written owned surface straight-over with nearest sampling; 1:1 at its size. */
rmgui_gpu_result_t rmgui_gpu_draw_surface(rmgui_gpu_t *g,
                                          const rmgui_gpu_surface_t *s,
                                          rmgui_rect_t dst, rmgui_rect_t clip);

/*
 * Draw a borrowed texture, tint multiplying all four sampled channels, using
 * its alpha blend mode. dst and clip must be nonempty; clip is intersected
 * with the pass rect. Draws allocate no heap memory. Invalid input draws nothing.
 */
rmgui_gpu_result_t rmgui_gpu_draw_texture(rmgui_gpu_t *g,
                                          const rmgui_gpu_texture_t *t,
                                          rmgui_rect_t dst, rmgui_rect_t clip,
                                          rmgui_color_t tint);

/* End the region without ending the host pass or restoring host state. */
void rmgui_gpu_end(rmgui_gpu_t *g);

#endif /* RMGUI_GPU_SOKOL_H */
