#ifndef RMGUI_SHOWCASE_TARGET_H
#define RMGUI_SHOWCASE_TARGET_H

#include <rmgui/rmgui.h>
#include <rmgui/draw_target.h>
#include <rmgui/target_font.h>
#include <rmgui/target_scroll.h>
#include <rmgui/target_effects.h>
#include <rmgui/target_layer.h>
#include <string.h>

#include <rmgui/backdrop.h>
#include <rmgui/button.h>
#include <rmgui/chart_axis.h>
#include <rmgui/chart_bars.h>
#include <rmgui/chart_candles.h>
#include <rmgui/chart_flame.h>
#include <rmgui/chart_heat.h>
#include <rmgui/chart_plot.h>
#include <rmgui/chart_spark.h>
#include <rmgui/choice.h>
#include <rmgui/context_menu.h>
#include <rmgui/draw.h>
#include <rmgui/dropdown.h>
#include <rmgui/emboss.h>
#include <rmgui/fb.h>
#include <rmgui/field.h>
#include <rmgui/font.h>
#include <rmgui/gradient.h>
#include <rmgui/image.h>
#include <rmgui/image_button.h>
#include <rmgui/image_fill.h>
#include <rmgui/layer.h>
#include <rmgui/list_row.h>
#include <rmgui/mask.h>
#include <rmgui/paint.h>
#include <rmgui/particle.h>
#include <rmgui/progress.h>
#include <rmgui/rounded.h>
#include <rmgui/scroll.h>
#include <rmgui/skin.h>
#include <rmgui/slider.h>
#include <rmgui/tab.h>
#include <rmgui/window_frame.h>

/* Capture the enlarged insertion spans at the sizes emitted by LAND painting. */
static inline int showcase_prepare_landing(rmgui_font_t *font, rmgui_target_t *target,
    const char *text, size_t length, int font_px, const rmgui_field_glyph_t *glyph,
    unsigned count, rmgui_field_glyphs_mode_t mode)
{
    unsigned i;
    if (mode != RMGUI_FIELD_GLYPHS_LAND) return 0;
    for (i = 0; i < count; ++i) {
        const rmgui_field_glyph_t *g = &glyph[i];
        int64_t left, remaining;
        int big;
        if (g->ghost_length != 0 || g->age_ms >= RMGUI_FIELD_GLYPHS_LAND_MS ||
            g->at > length || g->length > length - g->at)
            continue;
        left = 65536 - (int64_t)g->age_ms * 65536 / RMGUI_FIELD_GLYPHS_LAND_MS;
        remaining = (left * left) >> 16;
        big = font_px + (int)(((int64_t)font_px * 50 * remaining / 100 + 32768) >> 16);
        if (rmgui_font_prepare_to(font, target, text + g->at, g->length, big) != 0)
            return -1;
    }
    return 0;
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_fill_rect(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    rmgui_draw_fill_rect_to(target, rect, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_rect(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    rmgui_draw_rect_to(target, rect, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_paint_text(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    rmgui_rect_t r,
    rmgui_rect_t clip,
    int x,
    int y,
    const char *text,
    size_t length,
    int font_px,
    rmgui_color_t color)
{
    if (prepare) {
        if (text != NULL && rmgui_font_prepare_to(font, target, text, length, font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, font_px) != 0) return;
        return;
    }
    rmgui_paint_text_to(target, font, r, clip, x, y, text, length, font_px, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_font_draw(rmgui_font_t *font,
    rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    int x,
    int y,
    const char *text,
    size_t length,
    int font_px,
    rmgui_color_t color)
{
    if (prepare) {
        if (text != NULL && rmgui_font_prepare_to(font, target, text, length, font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, font_px) != 0) return;
        return;
    }
    rmgui_font_draw_to(font, target, clip, x, y, text, length, font_px, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_scroll_paint(rmgui_target_t *target, int prepare,
    const rmgui_scroll_t *self,
    rmgui_rect_t clip)
{
    if (prepare) {
        return;
    }
    rmgui_scroll_paint_to(target, self, clip);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_context_menu_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    const rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT],
    rmgui_rect_t rect,
    rmgui_rect_t clip)
{
    if (prepare) {
        return;
    }
    rmgui_context_menu_paint_to(target, font, rs, actions, rect, clip);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_hline(rmgui_target_t *target, int prepare,
    int x,
    int y,
    int len,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    rmgui_draw_hline_to(target, x, y, len, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_vline(rmgui_target_t *target, int prepare,
    int x,
    int y,
    int len,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    rmgui_draw_vline_to(target, x, y, len, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_fill_rounded(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    int radius,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    rmgui_draw_fill_rounded_to(target, rect, radius, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_line(rmgui_target_t *target, int prepare,
    int x0,
    int y0,
    int x1,
    int y1,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    rmgui_draw_line_to(target, x0, y0, x1, y1, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_vgrad(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    const rmgui_draw_vgrad_stop_t *stops,
    int n_stops)
{
    if (prepare) {
        return;
    }
    rmgui_draw_vgrad_to(target, rect, stops, n_stops);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_fill_rect(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    rmgui_fb_fill_rect_to(target, rect, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_bevel_raised(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_color_t light,
    rmgui_color_t dark)
{
    if (prepare) {
        return;
    }
    rmgui_draw_bevel_raised_to(target, rect, light, dark);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_bevel_recessed(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_color_t light,
    rmgui_color_t dark)
{
    if (prepare) {
        return;
    }
    rmgui_draw_bevel_recessed_to(target, rect, light, dark);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_paint_box(rmgui_target_t *target, int prepare,
    rmgui_rect_t r,
    const rmgui_style_resolved_t *style)
{
    if (prepare) {
        return;
    }
    rmgui_paint_box_to(target, r, style);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_blit(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *src,
    int x,
    int y)
{
    if (prepare) {
        return;
    }
    rmgui_fb_blit_to(target, src, x, y);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_blit_scaled(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *src,
    int x,
    int y,
    int k)
{
    if (prepare) {
        return;
    }
    rmgui_fb_blit_scaled_to(target, src, x, y, k);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_aa_disc(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    rmgui_draw_point_t centre,
    int32_t radius_q16,
    rmgui_color_t color,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return;
    }
    rmgui_draw_aa_disc_to(target, clip, centre, radius_q16, color, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_aa_ring(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    rmgui_draw_point_t centre,
    int32_t outer_q16,
    int32_t inner_q16,
    rmgui_color_t color,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return;
    }
    rmgui_draw_aa_ring_to(target, clip, centre, outer_q16, inner_q16, color, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_aa_line(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    rmgui_draw_point_t from,
    rmgui_draw_point_t to,
    int32_t width_q16,
    rmgui_draw_cap_t cap,
    rmgui_color_t color,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return;
    }
    rmgui_draw_aa_line_to(target, clip, from, to, width_q16, cap, color, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_aa_polygon(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    const rmgui_draw_point_t *points,
    int count,
    rmgui_color_t color,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return;
    }
    rmgui_draw_aa_polygon_to(target, clip, points, count, color, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_pixel(rmgui_target_t *target, int prepare,
    int x,
    int y,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    rmgui_draw_pixel_to(target, x, y, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_button_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const char *label)
{
    if (prepare) {
        if (label != NULL && rmgui_font_prepare_to(font, target, label, strlen(label), rs->font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, rs->font_px) != 0) return;
        return;
    }
    rmgui_button_paint_to(target, font, rs, rect, clip, label);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_blit_stretch(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *src,
    rmgui_rect_t rect)
{
    if (prepare) {
        return;
    }
    rmgui_fb_blit_stretch_to(target, src, rect);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_particle_paint(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    const rmgui_particle_t *pool,
    size_t capacity,
    rmgui_draw_mode_t mode,
    rmgui_motion_ease_t fade,
    uint16_t streak_ms)
{
    if (prepare) {
        return;
    }
    rmgui_particle_paint_to(target, clip, pool, capacity, mode, fade, streak_ms);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline int showcase_rmgui_gradient_linear(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    rmgui_rect_t rect,
    rmgui_draw_point_t from,
    rmgui_draw_point_t to,
    const rmgui_gradient_stop_t *stops,
    int n_stops,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return 0;
    }
    return rmgui_gradient_linear_to(target, clip, rect, from, to, stops, n_stops, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline int showcase_rmgui_gradient_radial(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    rmgui_rect_t rect,
    rmgui_draw_point_t centre,
    int32_t radius_x_q16,
    int32_t radius_y_q16,
    const rmgui_gradient_stop_t *stops,
    int n_stops,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return 0;
    }
    return rmgui_gradient_radial_to(target, clip, rect, centre, radius_x_q16, radius_y_q16, stops, n_stops, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_image_paint(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *image,
    const rmgui_layout_snapshot_node_t *node,
    rmgui_rect_t clip,
    rmgui_color_t tint)
{
    if (prepare) {
        return;
    }
    rmgui_image_paint_to(target, image, node, clip, tint);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_image_button_paint(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *sheet,
    unsigned frame_count,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    rmgui_style_states_t states)
{
    if (prepare) {
        return;
    }
    rmgui_image_button_paint_to(target, sheet, frame_count, rs, rect, clip, states);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_mask_fill(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_mask_t *shape,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    rmgui_mask_fill_to(target, rect, clip, shape, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_blit_filtered(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *src,
    rmgui_rect_t src_rect,
    rmgui_rect_t rect,
    rmgui_rect_t clip)
{
    if (prepare) {
        return;
    }
    rmgui_fb_blit_filtered_to(target, src, src_rect, rect, clip);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_blit_masked(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *src,
    rmgui_rect_t src_rect,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    rmgui_rect_t mask,
    int radius,
    rmgui_color_t tint)
{
    if (prepare) {
        return;
    }
    rmgui_fb_blit_masked_to(target, src, src_rect, rect, clip, mask, radius, tint);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_paint_paragraph(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_layout_snapshot_node_t *node,
    const char *text,
    int font_px,
    rmgui_color_t color)
{
    if (prepare) {
        if (text != NULL && rmgui_font_prepare_to(font, target, text, strlen(text), font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, font_px) != 0) return;
        return;
    }
    rmgui_paint_paragraph_to(target, font, node, text, font_px, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_paint_box_clipped(rmgui_target_t *target, int prepare,
    rmgui_rect_t r,
    rmgui_rect_t clip,
    const rmgui_style_resolved_t *style)
{
    if (prepare) {
        return;
    }
    rmgui_paint_box_clipped_to(target, r, clip, style);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline int showcase_rmgui_layer_begin(rmgui_layer_t *layer,
    rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform,
    const rmgui_layer_shadow_t *shadow,
    rmgui_layer_target_t *out)
{
    if (prepare) {
        return -1;
    }
    if (target->kind != RMGUI_TARGET_CPU) {
        rmgui_target_refuse(target, "rmgui_layer_begin");
        return -1;
    }
    return rmgui_layer_begin(layer, target->destination.cpu, rect, clip, transform, shadow, out);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_backdrop_tile(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    const rmgui_fb_t *tile,
    int offset_x,
    int offset_y,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return;
    }
    rmgui_backdrop_tile_to(target, rect, tile, offset_x, offset_y, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_emboss(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    const rmgui_mask_t *mask,
    int depth_px,
    rmgui_emboss_direction_t direction,
    rmgui_emboss_relief_t relief,
    rmgui_color_t light,
    rmgui_color_t dark,
    rmgui_rect_t clip)
{
    if (prepare) {
        return;
    }
    rmgui_draw_emboss_to(target, rect, mask, depth_px, direction, relief, light, dark, clip);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_progress_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_progress_t *self,
    const char *text)
{
    if (prepare) {
        if (text != NULL && rmgui_font_prepare_to(font, target, text, strlen(text), rs->font_px) != 0) return;
        return;
    }
    rmgui_progress_paint_to(target, font, rs, rect, clip, self, text);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_scroll_paint_styled(rmgui_target_t *target, int prepare,
    const rmgui_scroll_t *self,
    rmgui_rect_t clip,
    const rmgui_style_resolved_t *rs)
{
    if (prepare) {
        return;
    }
    rmgui_scroll_paint_styled_to(target, self, clip, rs);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_blit_shaped(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *src,
    rmgui_rect_t src_rect,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_mask_t *shape,
    rmgui_color_t tint)
{
    if (prepare) {
        return;
    }
    rmgui_fb_blit_shaped_to(target, src, src_rect, rect, clip, shape, tint);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline int showcase_rmgui_draw_nine_patch(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    rmgui_rect_t dst,
    const rmgui_fb_t *sheet,
    rmgui_rect_t src,
    const rmgui_nine_patch_t *patch,
    int scale_percent,
    rmgui_color_t tint)
{
    if (prepare) {
        return 0;
    }
    return rmgui_draw_nine_patch_to(target, clip, dst, sheet, src, patch, scale_percent, tint);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline int showcase_rmgui_draw_tile(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    rmgui_rect_t dst,
    const rmgui_fb_t *sheet,
    rmgui_rect_t src,
    int origin_x,
    int origin_y,
    int scale_percent,
    rmgui_color_t tint)
{
    if (prepare) {
        return 0;
    }
    return rmgui_draw_tile_to(target, clip, dst, sheet, src, origin_x, origin_y, scale_percent, tint);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline int showcase_rmgui_skin_paint(rmgui_target_t *target, int prepare,
    const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t skin_target,
    rmgui_skin_part_t part,
    rmgui_style_states_t states,
    rmgui_rect_t dst,
    rmgui_rect_t clip,
    int origin_x,
    int origin_y)
{
    if (prepare) {
        return 0;
    }
    return rmgui_skin_paint_to(target, rs, skin_target, part, states, dst, clip, origin_x, origin_y);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_window_frame_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window,
    rmgui_rect_t clip,
    const char *title,
    const rmgui_window_frame_t *self)
{
    if (prepare) {
        if (title != NULL && rmgui_font_prepare_to(font, target, title, strlen(title), rs->font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, rs->font_px) != 0) return;
        return;
    }
    rmgui_window_frame_paint_to(target, font, rs, window, clip, title, self);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_field_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_field_t *self,
    const rmgui_field_layout_t *layout,
    rmgui_field_caret_t caret)
{
    if (prepare) {
        unsigned i;
        if (self->text != NULL && rmgui_font_prepare_to(font, target, self->text, self->length, layout->metrics.font_px) != 0) return;
        if (self->hint != NULL && rmgui_font_prepare_to(font, target, self->hint, strlen(self->hint), layout->metrics.font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, layout->metrics.font_px) != 0) return;
        if (self->actions != NULL)
            for (i = 0; i < self->actions->count; ++i) {
                const char *s = self->actions->action[i].label;
                if (s != NULL && rmgui_font_prepare_to(font, target, s, strlen(s), layout->metrics.font_px) != 0) return;
            }
        return;
    }
    rmgui_field_paint_to(target, font, rs, rect, clip, self, layout, caret);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_dropdown_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const char *label)
{
    if (prepare) {
        if (label != NULL && rmgui_font_prepare_to(font, target, label, strlen(label), rs->font_px) != 0) return;
        if (rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, rs->font_px) != 0) return;
        return;
    }
    rmgui_dropdown_paint_to(target, font, rs, rect, clip, label);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_tab_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const char *label)
{
    if (prepare) {
        if (label != NULL && rmgui_font_prepare_to(font, target, label, strlen(label), rs->font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, rs->font_px) != 0) return;
        return;
    }
    rmgui_tab_paint_to(target, font, rs, rect, clip, label);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_tab_paint_shelf(rmgui_target_t *target, int prepare,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t strip,
    rmgui_rect_t clip,
    rmgui_rect_t selected)
{
    if (prepare) {
        return;
    }
    rmgui_tab_paint_shelf_to(target, rs, strip, clip, selected);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_list_row_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const char *label)
{
    if (prepare) {
        if (label != NULL && rmgui_font_prepare_to(font, target, label, strlen(label), rs->font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, rs->font_px) != 0) return;
        return;
    }
    rmgui_list_row_paint_to(target, font, rs, rect, clip, label);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_choice_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    int scale_percent,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    rmgui_choice_kind_t kind,
    const char *label)
{
    if (prepare) {
        if (label != NULL && rmgui_font_prepare_to(font, target, label, strlen(label), rs->font_px) != 0) return;
        if (rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, rs->font_px) != 0) return;
        return;
    }
    rmgui_choice_paint_to(target, font, rs, scale_percent, rect, clip, kind, label);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_slider_paint(rmgui_target_t *target, int prepare,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_slider_t *self,
    const int *detents,
    size_t detent_count)
{
    if (prepare) {
        return;
    }
    rmgui_slider_paint_to(target, rs, rect, clip, self, detents, detent_count);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline int showcase_rmgui_draw_glow_rounded(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    rmgui_rect_t rect,
    rmgui_corner_radii_t radii,
    int blur,
    rmgui_color_t color,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return 0;
    }
    return rmgui_draw_glow_rounded_to(target, clip, rect, radii, blur, color, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline int showcase_rmgui_draw_stroke_rounded(rmgui_target_t *target, int prepare,
    rmgui_rect_t clip,
    rmgui_rect_t rect,
    rmgui_corner_radii_t radii,
    int32_t width_q16,
    rmgui_color_t color,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return 0;
    }
    return rmgui_draw_stroke_rounded_to(target, clip, rect, radii, width_q16, color, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_label_glyphs_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    int font_px,
    int wrap_w,
    const rmgui_label_text_t *label,
    const rmgui_label_glyphs_t *glyphs,
    rmgui_field_glyphs_mode_t mode)
{
    if (prepare) {
        unsigned i;
        if (label->text != NULL && rmgui_font_prepare_to(font, target, label->text, label->length, font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, font_px) != 0) return;
        if (glyphs != NULL)
            for (i = 0; i < glyphs->count; ++i)
                if (rmgui_font_prepare_to(font, target, glyphs->glyph[i].ghost, glyphs->glyph[i].ghost_length, font_px) != 0) return;
        if (glyphs != NULL && glyphs->length == label->length &&
            showcase_prepare_landing(font, target, label->text, label->length, font_px,
                glyphs->glyph, glyphs->count, mode) != 0) return;
        return;
    }
    rmgui_label_glyphs_paint_to(target, font, rect, clip, font_px, wrap_w, label, glyphs, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_clear(rmgui_target_t *target, int prepare,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    rmgui_fb_clear_to(target, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_plot_samples(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_chart_view_t *view,
    const rmgui_style_resolved_t *rs,
    const rmgui_chart_series_t *series,
    int series_index,
    unsigned flags)
{
    if (prepare) {
        return;
    }
    rmgui_chart_plot_samples_to(target, rect, clip, view, rs, series, series_index, flags);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_bars_paint(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_style_resolved_t *rs,
    const int32_t *values,
    size_t groups,
    size_t series_per,
    int32_t v_max,
    int stacked)
{
    if (prepare) {
        return;
    }
    rmgui_chart_bars_paint_to(target, rect, clip, rs, values, groups, series_per, v_max, stacked);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_field_glyphs_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_field_t *self,
    const rmgui_field_layout_t *layout,
    rmgui_field_caret_t caret,
    const rmgui_field_glyphs_t *glyphs,
    rmgui_field_glyphs_mode_t mode)
{
    if (prepare) {
        unsigned i;
        if (self->text != NULL && rmgui_font_prepare_to(font, target, self->text, self->length, layout->metrics.font_px) != 0) return;
        if (self->hint != NULL && rmgui_font_prepare_to(font, target, self->hint, strlen(self->hint), layout->metrics.font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, layout->metrics.font_px) != 0) return;
        if (self->actions != NULL)
            for (i = 0; i < self->actions->count; ++i) {
                const char *s = self->actions->action[i].label;
                if (s != NULL && rmgui_font_prepare_to(font, target, s, strlen(s), layout->metrics.font_px) != 0) return;
            }
        if (glyphs != NULL)
            for (i = 0; i < glyphs->count; ++i)
                if (rmgui_font_prepare_to(font, target, glyphs->glyph[i].ghost, glyphs->glyph[i].ghost_length, layout->metrics.font_px) != 0) return;
        if (glyphs != NULL && glyphs->length == self->length &&
            showcase_prepare_landing(font, target, self->text, self->length,
                layout->metrics.font_px, glyphs->glyph, glyphs->count, mode) != 0) return;
        return;
    }
    rmgui_field_glyphs_paint_to(target, font, rs, rect, clip, self, layout, caret, glyphs, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_window_frame_paint_shadow(rmgui_target_t *target, int prepare,
    const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window,
    rmgui_rect_t clip)
{
    if (prepare) {
        return;
    }
    rmgui_window_frame_paint_shadow_to(target, rs, window, clip);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_backdrop_radial(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    int center_x,
    int center_y,
    int radius,
    const rmgui_backdrop_palette_t *palette,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return;
    }
    rmgui_backdrop_radial_to(target, rect, center_x, center_y, radius, palette, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_backdrop_noise(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    uint32_t seed,
    int cell_log2,
    int offset_x,
    int offset_y,
    const rmgui_backdrop_palette_t *palette,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return;
    }
    rmgui_backdrop_noise_to(target, rect, seed, cell_log2, offset_x, offset_y, palette, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_legend_paint(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_style_resolved_t *rs,
    rmgui_font_t *font,
    int font_px,
    const char *const *names,
    const uint32_t *name_lens,
    int count)
{
    if (prepare) {
        int i;
        for (i = 0; i < count; ++i)
            if (names[i] != NULL && rmgui_font_prepare_to(font, target, names[i], name_lens[i], font_px) != 0) return;
        return;
    }
    rmgui_chart_legend_paint_to(target, rect, clip, rs, font, font_px, names, name_lens, count);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_axis_paint(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_chart_view_t *view,
    const rmgui_style_resolved_t *rs,
    rmgui_font_t *font,
    int font_px)
{
    if (prepare) {
        if (rmgui_font_prepare_to(font, target, "0123456789-+.,eEkKmMgG", 20, font_px) != 0) return;
        return;
    }
    rmgui_chart_axis_paint_to(target, rect, clip, view, rs, font, font_px);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_crosshair_paint(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_chart_view_t *view,
    const rmgui_style_resolved_t *rs,
    const rmgui_chart_series_t *series,
    size_t idx,
    rmgui_font_t *font,
    int font_px)
{
    if (prepare) {
        if (rmgui_font_prepare_to(font, target, "0123456789-+.,eEkKmMgG", 20, font_px) != 0) return;
        return;
    }
    rmgui_chart_crosshair_paint_to(target, rect, clip, view, rs, series, idx, font, font_px);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_plot_columns(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_chart_view_t *view,
    const rmgui_style_resolved_t *rs,
    const rmgui_chart_column_t *cols,
    size_t n,
    int series_index,
    unsigned flags)
{
    if (prepare) {
        return;
    }
    rmgui_chart_plot_columns_to(target, rect, clip, view, rs, cols, n, series_index, flags);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_spark_paint(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_style_resolved_t *rs,
    const rmgui_chart_series_t *series,
    int series_index,
    int filled)
{
    if (prepare) {
        return;
    }
    rmgui_chart_spark_paint_to(target, rect, clip, rs, series, series_index, filled);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_bar_h(rmgui_target_t *target, int prepare,
    rmgui_rect_t row,
    rmgui_rect_t clip,
    const rmgui_style_resolved_t *rs,
    int32_t value,
    int32_t v_max,
    rmgui_color_t fill)
{
    if (prepare) {
        return;
    }
    rmgui_chart_bar_h_to(target, row, clip, rs, value, v_max, fill);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_flame_paint(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_style_resolved_t *rs,
    rmgui_font_t *font,
    int font_px,
    const rmgui_chart_frame_t *frames,
    size_t count,
    int32_t total)
{
    if (prepare) {
        return;
    }
    rmgui_chart_flame_paint_to(target, rect, clip, rs, font, font_px, frames, count, total);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_candles_paint(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_chart_view_t *view,
    const rmgui_style_resolved_t *rs,
    const rmgui_chart_candle_t *candles,
    size_t count)
{
    if (prepare) {
        return;
    }
    rmgui_chart_candles_paint_to(target, rect, clip, view, rs, candles, count);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_chart_heat_paint(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_style_resolved_t *rs,
    const int32_t *cells,
    size_t rows,
    size_t cols,
    int32_t v0,
    int32_t v1)
{
    if (prepare) {
        return;
    }
    rmgui_chart_heat_paint_to(target, rect, clip, rs, cells, rows, cols, v0, v1);
}

/* CPU surface composites require explicit child streams before recording. */
static inline int showcase_rmgui_layer_composite(rmgui_layer_t *layer,
    rmgui_target_t *target, int prepare, const rmgui_fb_t *source,
    rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_layer_transform_t *transform,
    const rmgui_layer_shadow_t *shadow)
{
    if (prepare) return -1;
    if (target->kind != RMGUI_TARGET_CPU) {
        rmgui_target_refuse(target, "rmgui_layer_composite");
        return -1;
    }
    return rmgui_layer_composite(layer, target->destination.cpu, source,
        rect, clip, transform, shadow);
}

#endif
