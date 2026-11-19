#ifndef RMGUI_TARGET_EFFECTS_H
#define RMGUI_TARGET_EFFECTS_H

#include "draw_target.h"

int rmgui_gradient_linear_to(rmgui_target_t *, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_draw_point_t from, rmgui_draw_point_t to,
    const rmgui_gradient_stop_t *, int n_stops, rmgui_draw_mode_t);
int rmgui_gradient_radial_to(rmgui_target_t *, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_draw_point_t centre, int32_t radius_x_q16,
    int32_t radius_y_q16, const rmgui_gradient_stop_t *, int n_stops,
    rmgui_draw_mode_t);
int rmgui_gradient_conic_to(rmgui_target_t *, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_draw_point_t centre, int32_t angle_q16,
    const rmgui_gradient_stop_t *, int n_stops, rmgui_draw_mode_t);
int rmgui_draw_fill_rounded_corners_to(rmgui_target_t *, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_corner_radii_t, rmgui_color_t, rmgui_draw_mode_t);
int rmgui_draw_border_rect_to(rmgui_target_t *, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_insets_t, rmgui_color_t, rmgui_draw_mode_t);
int rmgui_draw_nine_patch_filtered_to(rmgui_target_t *, rmgui_rect_t clip,
    rmgui_rect_t dst, const rmgui_fb_t *, rmgui_rect_t src,
    const rmgui_nine_patch_t *, int scale_percent, rmgui_color_t tint);
int rmgui_draw_tile_filtered_to(rmgui_target_t *, rmgui_rect_t clip,
    rmgui_rect_t dst, const rmgui_fb_t *, rmgui_rect_t src,
    int origin_x, int origin_y, int scale_percent, rmgui_color_t tint);
int rmgui_draw_stroke_rounded_to(rmgui_target_t *, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_corner_radii_t, int32_t width_q16,
    rmgui_color_t, rmgui_draw_mode_t);
int rmgui_draw_glow_rounded_to(rmgui_target_t *, rmgui_rect_t clip,
    rmgui_rect_t rect, rmgui_corner_radii_t, int blur,
    rmgui_color_t, rmgui_draw_mode_t);
void rmgui_backdrop_radial_to(rmgui_target_t *, rmgui_rect_t rect,
    int center_x, int center_y, int radius, const rmgui_backdrop_palette_t *,
    rmgui_draw_mode_t);
void rmgui_backdrop_noise_to(rmgui_target_t *, rmgui_rect_t rect,
    uint32_t seed, int cell_log2, int offset_x, int offset_y,
    const rmgui_backdrop_palette_t *, rmgui_draw_mode_t);
void rmgui_backdrop_tile_to(rmgui_target_t *, rmgui_rect_t rect,
    const rmgui_fb_t *tile, int offset_x, int offset_y, rmgui_draw_mode_t);
void rmgui_backdrop_tile_clipped_to(rmgui_target_t *, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_fb_t *tile, int offset_x, int offset_y,
    rmgui_draw_mode_t);
void rmgui_backdrop_tile_shaped_to(rmgui_target_t *, rmgui_rect_t rect,
    const rmgui_fb_t *tile, int offset_x, int offset_y,
    const rmgui_mask_t *shape, rmgui_draw_mode_t);
void rmgui_backdrop_tile_nine_to(rmgui_target_t *, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_fb_t *tile, int offset_x, int offset_y,
    const rmgui_mask_nine_t *shape, rmgui_draw_mode_t);
void rmgui_draw_emboss_to(rmgui_target_t *, rmgui_rect_t rect,
    const rmgui_mask_t *, int depth_px, rmgui_emboss_direction_t,
    rmgui_emboss_relief_t, rmgui_color_t light, rmgui_color_t dark,
    rmgui_rect_t clip);
void rmgui_particle_paint_to(rmgui_target_t *, rmgui_rect_t clip,
    const rmgui_particle_t *pool, size_t capacity, rmgui_draw_mode_t,
    rmgui_motion_ease_t fade, uint16_t streak_ms);
void rmgui_mask_fill_to(rmgui_target_t *, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mask_t *, rmgui_color_t);
void rmgui_invert_to(rmgui_target_t *, rmgui_rect_t rect, rmgui_rect_t clip);

#endif
