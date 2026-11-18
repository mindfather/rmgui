#ifndef RMGUI_IMAGE_FILL_H
#define RMGUI_IMAGE_FILL_H

#include <stdint.h>

#include "fb.h"

typedef struct {
    int left, top, right, bottom;
} rmgui_nine_insets_t;

typedef struct {
    rmgui_nine_insets_t insets;
    uint8_t tile_edges, tile_center, skip_center;
} rmgui_nine_patch_t;

int rmgui_draw_nine_patch(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                          const rmgui_fb_t *sheet, rmgui_rect_t src,
                          const rmgui_nine_patch_t *patch, int scale_percent,
                          rmgui_color_t tint);

int rmgui_draw_tile(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                    const rmgui_fb_t *sheet, rmgui_rect_t src,
                    int origin_x, int origin_y, int scale_percent,
                    rmgui_color_t tint);

int rmgui_draw_nine_patch_filtered(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                                   const rmgui_fb_t *sheet, rmgui_rect_t src,
                                   const rmgui_nine_patch_t *patch, int scale_percent,
                                   rmgui_color_t tint);

int rmgui_draw_tile_filtered(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                             const rmgui_fb_t *sheet, rmgui_rect_t src,
                             int origin_x, int origin_y, int scale_percent,
                             rmgui_color_t tint);

#endif /* RMGUI_IMAGE_FILL_H */
