#ifndef RMGUI_IMAGE_FILL_INTERNAL_H
#define RMGUI_IMAGE_FILL_INTERNAL_H

#include "image_fill.h"
#include "../gpu/draw_target.h"

/* Source luminance selects low..high; source alpha multiplies endpoint alpha.
 * Geometry, ownership, rounding and refusal rules match image_fill.h. */
int rmgui__draw_nine_patch_ramp_to(rmgui_target_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                               const rmgui_fb_t *sheet, rmgui_rect_t src,
                               const rmgui_nine_patch_t *patch, int scale_percent,
                               rmgui_color_t low, rmgui_color_t high);
int rmgui__draw_tile_ramp_to(rmgui_target_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                         const rmgui_fb_t *sheet, rmgui_rect_t src,
                         int origin_x, int origin_y, int scale_percent,
                         rmgui_color_t low, rmgui_color_t high);

/* Three luminance stops: 0=low, 128=face, 255=high. */
int rmgui__draw_nine_patch_bevel_to(rmgui_target_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                                const rmgui_fb_t *sheet, rmgui_rect_t src,
                                const rmgui_nine_patch_t *patch, int scale_percent,
                                rmgui_color_t low, rmgui_color_t face, rmgui_color_t high);
int rmgui__draw_tile_bevel_to(rmgui_target_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                          const rmgui_fb_t *sheet, rmgui_rect_t src,
                          int origin_x, int origin_y, int scale_percent,
                          rmgui_color_t low, rmgui_color_t face, rmgui_color_t high);

/* Expand one region into straight RGBA without compositing. tile_axes bit 0
 * tiles x and bit 1 tiles y; other axes use endpoint-nearest stretching. */
int rmgui__fill_sprite(rmgui_fb_t *fb, const rmgui_fb_t *sheet, rmgui_rect_t src,
                        unsigned tile_axes, int scale,
                        rmgui_color_t tint, const rmgui_color_t *low,
                        const rmgui_color_t *middle, int origin_x, int origin_y);

#endif
