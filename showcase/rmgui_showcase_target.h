#ifndef RMGUI_SHOWCASE_TARGET_H
#define RMGUI_SHOWCASE_TARGET_H

#include <rmgui/rmgui.h>
#include <rmgui/draw_target.h>
#include <rmgui/target_font.h>
#include <rmgui/target_scroll.h>
#include <rmgui/target_effects.h>
#include <rmgui/target_layer.h>
#include <rmgui/target_composite.h>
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

const char *exhibit(const char *identifier);

/* Reset caller-backed scope storage before a record frame's prepare pass.
 * The previous frame must already have been submitted or discarded. */
void show_scope_reset(rmgui_target_t *target);
/* Open a record scope with layer_begin semantics: opaque identity/integer
 * translations paint directly; other transforms isolate a transparent child.
 * Return zero and replace target, or -1 with the first bounded error latched.
 * CPU targets remain unchanged, using their existing layer paths. */
int show_scope_begin(rmgui_target_t *target, rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform, const rmgui_layer_shadow_t *shadow);
/* Always isolate a transparent child, including identity transforms.
 * Close with show_scope_end for layer semantics or show_scope_mask_end for
 * straight-RGBA shaped image sampling. */
int show_scope_surface_begin(rmgui_target_t *target, rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform, const rmgui_layer_shadow_t *shadow);
/* Restore the parent, adopting direct commands or compositing an isolated child. */
void show_scope_end(rmgui_target_t *target);
/* Restore the parent and shape-composite its top forced-surface scope, opened
 * with identity transform and no shadow. Borrow shape until frame consumption;
 * CPU targets remain unchanged. Latch recording failures in the root stream. */
void show_scope_mask_end(rmgui_target_t *target, const rmgui_mask_t *shape,
    rmgui_color_t tint);
/* Effective global painting origin; CPU and root targets return zero. */
void show_scope_origin(const rmgui_target_t *target, int *x, int *y);
/* Translate a global destination clip without moving it with direct paint. */
rmgui_rect_t show_scope_clip(const rmgui_target_t *target, rmgui_rect_t rect);
/* Record the window shadow outside an isolated scope on its parent, matching
 * the CPU staging path's untransformed pixels outside the parked source rect. */
void show_scope_window_shadow_overflow(rmgui_target_t *target,
    const rmgui_style_resolved_t *style, const rmgui_window_frame_window_t *window,
    rmgui_rect_t clip);
/* Select native presentation for subsequent record frames: nonzero while an
 * rmgui_native_t presenter consumes the recorded stream, zero for CPU. Set
 * before installing the presenter, whose install forces a
 * full repaint; clear before removing or replacing it. */
void show_native_mode(int enabled);
/* Nonzero only for a RECORD target in native mode: such a frame records
 * procedural and immutable-tile commands instead of composing dynamic CPU
 * surfaces. CPU targets always return zero. */
int show_is_native(const rmgui_target_t *target);
/* Count one actual dynamic CPU surface raster/composition in native mode;
 * CPU mode is ignored. The bounded count saturates at SIZE_MAX. */
void show_native_cpu_surface(void);
/* Dynamic CPU surface raster/composition count since show_scope_reset began
 * the current record frame. Immutable per-look assets are not counted. */
size_t show_native_cpu_surfaces(void);

static inline int show_local_x(const rmgui_target_t *target, int x)
{
    int ox, oy;
    if (target->kind == RMGUI_TARGET_CPU) return x;
    show_scope_origin(target, &ox, &oy);
    return x - ox;
}

static inline int show_local_y(const rmgui_target_t *target, int y)
{
    int ox, oy;
    if (target->kind == RMGUI_TARGET_CPU) return y;
    show_scope_origin(target, &ox, &oy);
    return y - oy;
}

static inline rmgui_rect_t show_local_rect(const rmgui_target_t *target, rmgui_rect_t r)
{
    int ox, oy;
    if (target->kind == RMGUI_TARGET_CPU) return r;
    show_scope_origin(target, &ox, &oy);
    r.x -= ox;
    r.y -= oy;
    return r;
}

static inline rmgui_draw_point_t show_local_point(const rmgui_target_t *target,
    rmgui_draw_point_t p)
{
    int ox, oy;
    if (target->kind == RMGUI_TARGET_CPU) return p;
    show_scope_origin(target, &ox, &oy);
    p.x_q16 = (int32_t)((int64_t)p.x_q16 - (int64_t)ox * 65536);
    p.y_q16 = (int32_t)((int64_t)p.y_q16 - (int64_t)oy * 65536);
    return p;
}

static inline rmgui_scroll_t show_local_scroll(const rmgui_target_t *target,
    const rmgui_scroll_t *self)
{
    rmgui_scroll_t local = *self;
    local.horizontal.track = show_local_rect(target, local.horizontal.track);
    local.horizontal.thumb = show_local_rect(target, local.horizontal.thumb);
    local.horizontal.decrement = show_local_rect(target, local.horizontal.decrement);
    local.horizontal.increment = show_local_rect(target, local.horizontal.increment);
    local.vertical.track = show_local_rect(target, local.vertical.track);
    local.vertical.thumb = show_local_rect(target, local.vertical.thumb);
    local.vertical.decrement = show_local_rect(target, local.vertical.decrement);
    local.vertical.increment = show_local_rect(target, local.vertical.increment);
    return local;
}

static inline rmgui_layout_snapshot_node_t show_local_node(const rmgui_target_t *target,
    const rmgui_layout_snapshot_node_t *node)
{
    rmgui_layout_snapshot_node_t local = *node;
    local.rect = show_local_rect(target, local.rect);
    local.clip = show_scope_clip(target, local.clip);
    local.visual_bounds = show_local_rect(target, local.visual_bounds);
    local.image_rect = show_local_rect(target, local.image_rect);
    local.image_clip = show_scope_clip(target, local.image_clip);
    local.text_x = show_local_x(target, local.text_x);
    local.text_y = show_local_y(target, local.text_y);
    return local;
}

static inline rmgui_field_layout_t show_local_field(const rmgui_target_t *target,
    const rmgui_field_layout_t *layout)
{
    rmgui_field_layout_t local = *layout;
    unsigned i;
    local.box = show_local_rect(target, local.box);
    local.content = show_local_rect(target, local.content);
    for (i = 0; i < RMGUI_FIELD_ACTION_MAX; ++i)
        local.action[i] = show_local_rect(target, local.action[i]);
    local.bar = show_local_scroll(target, &local.bar);
    return local;
}

static inline void show_local_window(rmgui_window_frame_window_t *local,
    const rmgui_target_t *target, const rmgui_window_frame_window_t *window)
{
    *local = *window;
#define SHOW_LOCAL_WINDOW_RECT(member) local->member = show_local_rect(target, local->member)
    SHOW_LOCAL_WINDOW_RECT(frame);
    SHOW_LOCAL_WINDOW_RECT(frame_inner);
    SHOW_LOCAL_WINDOW_RECT(title);
    SHOW_LOCAL_WINDOW_RECT(title_label);
    SHOW_LOCAL_WINDOW_RECT(content);
    SHOW_LOCAL_WINDOW_RECT(close_button);
    SHOW_LOCAL_WINDOW_RECT(close_face);
    SHOW_LOCAL_WINDOW_RECT(minimize_button);
    SHOW_LOCAL_WINDOW_RECT(minimize_face);
    SHOW_LOCAL_WINDOW_RECT(maximize_button);
    SHOW_LOCAL_WINDOW_RECT(maximize_face);
    SHOW_LOCAL_WINDOW_RECT(control_group);
    SHOW_LOCAL_WINDOW_RECT(drag_handle);
    SHOW_LOCAL_WINDOW_RECT(resize_lt);
    SHOW_LOCAL_WINDOW_RECT(resize_rt);
    SHOW_LOCAL_WINDOW_RECT(resize_lb);
    SHOW_LOCAL_WINDOW_RECT(resize_rb);
    SHOW_LOCAL_WINDOW_RECT(resize_l);
    SHOW_LOCAL_WINDOW_RECT(resize_t);
    SHOW_LOCAL_WINDOW_RECT(resize_r);
    SHOW_LOCAL_WINDOW_RECT(resize_b);
#undef SHOW_LOCAL_WINDOW_RECT
}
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
    exhibit("rmgui_draw_fill_rect_to");
    rmgui_draw_fill_rect_to(target, show_local_rect(target, rect), color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_draw_rect(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    exhibit("rmgui_draw_rect_to");
    rmgui_draw_rect_to(target, show_local_rect(target, rect), color);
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
    exhibit("rmgui_paint_text_to");
    rmgui_paint_text_to(target, font, show_local_rect(target, r), show_scope_clip(target, clip), show_local_x(target, x), show_local_y(target, y), text, length, font_px, color);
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
    exhibit("rmgui_font_draw_to");
    rmgui_font_draw_to(font, target, show_scope_clip(target, clip), show_local_x(target, x), show_local_y(target, y), text, length, font_px, color);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_scroll_paint(rmgui_target_t *target, int prepare,
    const rmgui_scroll_t *self,
    rmgui_rect_t clip)
{
    if (prepare) {
        return;
    }
    exhibit("rmgui_scroll_paint_to");
    if (self != NULL && target->kind == RMGUI_TARGET_RECORD) {
        rmgui_scroll_t local = show_local_scroll(target, self);
        rmgui_scroll_paint_to(target, &local, show_scope_clip(target, clip));
    } else rmgui_scroll_paint_to(target, self, clip);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_context_menu_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_context_menu_t *self,
    const rmgui_style_resolved_t *rs,
    const rmgui_style_resolved_t *actions,
    rmgui_rect_t rect,
    rmgui_rect_t clip)
{
    if (self == NULL || (self->count != 0 && actions == NULL)) return;
    if (prepare) {
        size_t i;
        for (i = 0; i < self->count; ++i) {
            const char *label = self->items[i].label;
            if (rmgui_font_prepare_to(font, target, label, strlen(label), actions[i].font_px) != 0 ||
                rmgui_font_prepare_to(font, target, "\xe2\x80\xa6", 3, actions[i].font_px) != 0) return;
        }
        return;
    }
    exhibit("rmgui_context_menu_paint_to");
    rmgui_context_menu_paint_to(target, font, self, rs, actions, show_local_rect(target, rect), show_scope_clip(target, clip));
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
    exhibit("rmgui_draw_hline_to");
    rmgui_draw_hline_to(target, show_local_x(target, x), show_local_y(target, y), len, color);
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
    exhibit("rmgui_draw_vline_to");
    rmgui_draw_vline_to(target, show_local_x(target, x), show_local_y(target, y), len, color);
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
    exhibit("rmgui_draw_fill_rounded_to");
    rmgui_draw_fill_rounded_to(target, show_local_rect(target, rect), radius, color);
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
    exhibit("rmgui_draw_line_to");
    rmgui_draw_line_to(target, show_local_x(target, x0), show_local_y(target, y0), show_local_x(target, x1), show_local_y(target, y1), color);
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
    exhibit("rmgui_draw_vgrad_to");
    rmgui_draw_vgrad_to(target, show_local_rect(target, rect), stops, n_stops);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_fill_rect(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    exhibit("rmgui_fb_fill_rect_to");
    rmgui_fb_fill_rect_to(target, show_local_rect(target, rect), color);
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
    exhibit("rmgui_draw_bevel_raised_to");
    rmgui_draw_bevel_raised_to(target, show_local_rect(target, rect), light, dark);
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
    exhibit("rmgui_draw_bevel_recessed_to");
    rmgui_draw_bevel_recessed_to(target, show_local_rect(target, rect), light, dark);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_paint_box(rmgui_target_t *target, int prepare,
    rmgui_rect_t r,
    const rmgui_style_resolved_t *style)
{
    if (prepare) {
        return;
    }
    exhibit("rmgui_paint_box_to");
    rmgui_paint_box_to(target, show_local_rect(target, r), style);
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
    exhibit("rmgui_fb_blit_to");
    rmgui_fb_blit_to(target, src, show_local_x(target, x), show_local_y(target, y));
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
    exhibit("rmgui_fb_blit_scaled_to");
    rmgui_fb_blit_scaled_to(target, src, show_local_x(target, x), show_local_y(target, y), k);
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
    exhibit("rmgui_draw_aa_disc_to");
    rmgui_draw_aa_disc_to(target, show_scope_clip(target, clip), show_local_point(target, centre), radius_q16, color, mode);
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
    exhibit("rmgui_draw_aa_ring_to");
    rmgui_draw_aa_ring_to(target, show_scope_clip(target, clip), show_local_point(target, centre), outer_q16, inner_q16, color, mode);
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
    exhibit("rmgui_draw_aa_line_to");
    rmgui_draw_aa_line_to(target, show_scope_clip(target, clip), show_local_point(target, from), show_local_point(target, to), width_q16, cap, color, mode);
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
    exhibit("rmgui_draw_aa_polygon_to");
    if (target->kind == RMGUI_TARGET_RECORD && points != NULL && count > 0) {
        rmgui_draw_point_t local[64];
        int i;
        if (count > (int)(sizeof local / sizeof local[0])) {
            rmgui_draw_stream_t *stream = target->destination.record;
            if (stream->status == RMGUI_TARGET_OK) {
                stream->status = RMGUI_TARGET_CAPACITY;
                stream->operation = "showcase polygon points";
            }
            return;
        }
        for (i = 0; i < count; ++i) local[i] = show_local_point(target, points[i]);
        rmgui_draw_aa_polygon_to(target, show_scope_clip(target, clip), local, count, color, mode);
    } else rmgui_draw_aa_polygon_to(target, clip, points, count, color, mode);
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
    exhibit("rmgui_draw_pixel_to");
    rmgui_draw_pixel_to(target, show_local_x(target, x), show_local_y(target, y), color);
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
    exhibit("rmgui_button_paint_to");
    rmgui_button_paint_to(target, font, rs, show_local_rect(target, rect), show_scope_clip(target, clip), label);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_blit_stretch(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *src,
    rmgui_rect_t rect)
{
    if (prepare) {
        return;
    }
    exhibit("rmgui_fb_blit_stretch_to");
    rmgui_fb_blit_stretch_to(target, src, show_local_rect(target, rect));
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
    exhibit("rmgui_particle_paint_to");
    if (target->kind == RMGUI_TARGET_RECORD && pool != NULL) {
        size_t i;
        for (i = 0; i < capacity; ++i) {
            rmgui_particle_t local = pool[i];
            rmgui_draw_point_t p = {local.x_q16, local.y_q16};
            p = show_local_point(target, p);
            local.x_q16 = p.x_q16;
            local.y_q16 = p.y_q16;
            rmgui_particle_paint_to(target, show_scope_clip(target, clip), &local, 1, mode, fade, streak_ms);
        }
    } else rmgui_particle_paint_to(target, clip, pool, capacity, mode, fade, streak_ms);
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
    exhibit("rmgui_gradient_linear_to");
    return rmgui_gradient_linear_to(target, show_scope_clip(target, clip), show_local_rect(target, rect), show_local_point(target, from), show_local_point(target, to), stops, n_stops, mode);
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
    exhibit("rmgui_gradient_radial_to");
    return rmgui_gradient_radial_to(target, show_scope_clip(target, clip), show_local_rect(target, rect), show_local_point(target, centre), radius_x_q16, radius_y_q16, stops, n_stops, mode);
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
    exhibit("rmgui_image_paint_to");
    if (node != NULL && target->kind == RMGUI_TARGET_RECORD) {
        rmgui_layout_snapshot_node_t local = show_local_node(target, node);
        rmgui_image_paint_to(target, image, &local, show_scope_clip(target, clip), tint);
    } else rmgui_image_paint_to(target, image, node, clip, tint);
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
    exhibit("rmgui_image_button_paint_to");
    rmgui_image_button_paint_to(target, sheet, frame_count, rs, show_local_rect(target, rect), show_scope_clip(target, clip), states);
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
    exhibit("rmgui_mask_fill_to");
    rmgui_mask_fill_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), shape, color);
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
    exhibit("rmgui_fb_blit_filtered_to");
    rmgui_fb_blit_filtered_to(target, src, src_rect, show_local_rect(target, rect), show_scope_clip(target, clip));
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
    exhibit("rmgui_fb_blit_masked_to");
    rmgui_fb_blit_masked_to(target, src, src_rect, show_local_rect(target, rect), show_scope_clip(target, clip), show_local_rect(target, mask), radius, tint);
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
    exhibit("rmgui_paint_paragraph_to");
    if (node != NULL && target->kind == RMGUI_TARGET_RECORD) {
        rmgui_layout_snapshot_node_t local = show_local_node(target, node);
        rmgui_paint_paragraph_to(target, font, &local, text, font_px, color);
    } else rmgui_paint_paragraph_to(target, font, node, text, font_px, color);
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
    exhibit("rmgui_paint_box_clipped_to");
    rmgui_paint_box_clipped_to(target, show_local_rect(target, r), show_scope_clip(target, clip), style);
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
    exhibit("rmgui_backdrop_tile_to");
    exhibit("rmgui_backdrop_tile_shaped_to");
    rmgui_backdrop_tile_to(target, show_local_rect(target, rect), tile, offset_x, offset_y, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_backdrop_tile_nine(rmgui_target_t *target, int prepare,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_fb_t *tile,
    int offset_x,
    int offset_y,
    const rmgui_mask_nine_t *shape,
    rmgui_draw_mode_t mode)
{
    if (prepare) {
        return;
    }
    exhibit("rmgui_backdrop_tile_nine_to");
    rmgui_backdrop_tile_nine_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), tile, offset_x, offset_y, shape, mode);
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
    exhibit("rmgui_draw_emboss_to");
    rmgui_draw_emboss_to(target, show_local_rect(target, rect), mask, depth_px, direction, relief, light, dark, show_scope_clip(target, clip));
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
        if (rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, rs->font_px) != 0) return;
        return;
    }
    exhibit("rmgui_progress_paint_to");
    rmgui_progress_paint_to(target, font, rs, show_local_rect(target, rect), show_scope_clip(target, clip), self, text);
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
    exhibit("rmgui_scroll_paint_styled_to");
    if (self != NULL && target->kind == RMGUI_TARGET_RECORD) {
        rmgui_scroll_t local = show_local_scroll(target, self);
        rmgui_scroll_paint_styled_to(target, &local, show_scope_clip(target, clip), rs);
    } else rmgui_scroll_paint_styled_to(target, self, clip, rs);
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
    exhibit("rmgui_fb_blit_shaped_to");
    rmgui_fb_blit_shaped_to(target, src, src_rect, show_local_rect(target, rect), show_scope_clip(target, clip), shape, tint);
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
    exhibit("rmgui_draw_nine_patch_to");
    return rmgui_draw_nine_patch_to(target, show_scope_clip(target, clip), show_local_rect(target, dst), sheet, src, patch, scale_percent, tint);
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
    exhibit("rmgui_draw_tile_to");
    return rmgui_draw_tile_to(target, show_scope_clip(target, clip), show_local_rect(target, dst), sheet, src, show_local_x(target, origin_x), show_local_y(target, origin_y), scale_percent, tint);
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
    exhibit("rmgui_skin_paint_to");
    return rmgui_skin_paint_to(target, rs, skin_target, part, states, show_local_rect(target, dst), show_scope_clip(target, clip), show_local_x(target, origin_x), show_local_y(target, origin_y));
}

/* Handle Experience's live backdrop and title halo; zero leaves other skins
 * to the library painter. No library painting contract is changed. */
int showcase_chrome_paint_vista(rmgui_target_t *target, int prepare,
    rmgui_font_t *font, const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window, rmgui_rect_t clip,
    const char *title, const rmgui_window_frame_t *self);

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_window_frame_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window,
    rmgui_rect_t clip,
    const char *title,
    const rmgui_window_frame_t *self)
{
    if (showcase_chrome_paint_vista(target, prepare, font, rs, window, clip, title, self))
        return;
    if (prepare) {
        if (title != NULL && rmgui_font_prepare_to(font, target, title, strlen(title), rs->font_px) != 0) return;
        if (1 && rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, rs->font_px) != 0) return;
        return;
    }
    exhibit("rmgui_window_frame_paint_to");
    if (window != NULL && target->kind == RMGUI_TARGET_RECORD) {
        rmgui_window_frame_window_t local;
        show_local_window(&local, target, window);
        rmgui_window_frame_paint_to(target, font, rs, &local, show_scope_clip(target, clip), title, self);
    } else rmgui_window_frame_paint_to(target, font, rs, window, clip, title, self);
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
    exhibit("rmgui_field_paint_to");
    if (layout != NULL && target->kind == RMGUI_TARGET_RECORD) {
        rmgui_field_layout_t local = show_local_field(target, layout);
        rmgui_field_paint_to(target, font, rs, show_local_rect(target, rect), show_scope_clip(target, clip), self, &local, caret);
    } else rmgui_field_paint_to(target, font, rs, rect, clip, self, layout, caret);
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
    exhibit("rmgui_dropdown_paint_to");
    rmgui_dropdown_paint_to(target, font, rs, show_local_rect(target, rect), show_scope_clip(target, clip), label);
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
    exhibit("rmgui_tab_paint_to");
    rmgui_tab_paint_to(target, font, rs, show_local_rect(target, rect), show_scope_clip(target, clip), label);
}

/* Segment position follows the retained group's visible order, not pixels. */
static inline rmgui_tab_segment_t showcase_tab_segment(const rmgui_tab_t *tabs, size_t item)
{
    if (tabs->visible_count <= 1)
        return (exhibit("RMGUI_TAB_SEGMENT_SINGLE"), RMGUI_TAB_SEGMENT_SINGLE);
    if (item == tabs->first_visible)
        return (exhibit("RMGUI_TAB_SEGMENT_FIRST"), RMGUI_TAB_SEGMENT_FIRST);
    if (item + 1 == (size_t)tabs->first_visible + tabs->visible_count)
        return (exhibit("RMGUI_TAB_SEGMENT_LAST"), RMGUI_TAB_SEGMENT_LAST);
    return (exhibit("RMGUI_TAB_SEGMENT_MIDDLE"), RMGUI_TAB_SEGMENT_MIDDLE);
}

/* Explicit destination; preparation captures the segment's label once. */
static inline void showcase_rmgui_tab_paint_segment(rmgui_target_t *target, int prepare,
    rmgui_font_t *font, const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
    rmgui_rect_t clip, const char *label, rmgui_tab_segment_t segment)
{
    if (prepare) {
        if (label != NULL && rmgui_font_prepare_to(font, target, label, strlen(label), rs->font_px) != 0) return;
        if (rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, rs->font_px) != 0) return;
        return;
    }
    exhibit("rmgui_tab_paint_segment_to");
    rmgui_tab_paint_segment_to(target, font, rs, show_local_rect(target, rect),
        show_scope_clip(target, clip), label, segment);
}

/* A segmented inventory declares its middle fill explicitly. */
static inline int showcase_tabs_segmented(const rmgui_style_resolved_t *rs)
{
    size_t lo = 0, hi;
    const rmgui_skin_t *entry;
    if (rs->skin == NULL || rs->skin->entries == NULL) return 0;
    hi = rs->skin->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        entry = rs->skin->entries[mid].declaration;
        if (entry->target < RMGUI_SKIN_TARGET_TAB ||
            (entry->target == RMGUI_SKIN_TARGET_TAB && entry->part < RMGUI_SKIN_PART_FILL))
            lo = mid + 1;
        else
            hi = mid;
    }
    if (lo == rs->skin->count) return 0;
    entry = rs->skin->entries[lo].declaration;
    return entry->target == RMGUI_SKIN_TARGET_TAB &&
        (entry->part == RMGUI_SKIN_PART_FILL ||
         entry->part == RMGUI_SKIN_PART_TAB_SEGMENT_FIRST ||
         entry->part == RMGUI_SKIN_PART_TAB_SEGMENT_LAST);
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
    exhibit("rmgui_tab_paint_shelf_to");
    rmgui_tab_paint_shelf_to(target, rs, show_local_rect(target, strip), show_scope_clip(target, clip), show_local_rect(target, selected));
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_section_paint(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const char *title,
    rmgui_section_title_t align)
{
    if (prepare) {
        if (title != NULL && rmgui_font_prepare_to(font, target, title, strlen(title), rs->font_px) != 0) return;
        return;
    }
    exhibit("rmgui_section_paint_to");
    rmgui_section_paint_to(target, font, rs, show_local_rect(target, rect), show_scope_clip(target, clip), title, align);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_section_paint_title(rmgui_target_t *target, int prepare,
    rmgui_font_t *font,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const char *title,
    rmgui_section_title_t align)
{
    if (prepare) {
        if (title != NULL && rmgui_font_prepare_to(font, target, title, strlen(title), rs->font_px) != 0) return;
        return;
    }
    exhibit("rmgui_section_paint_title_to");
    rmgui_section_paint_title_to(target, font, rs, show_local_rect(target, rect), show_scope_clip(target, clip), title, align);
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
    exhibit("rmgui_list_row_paint_to");
    rmgui_list_row_paint_to(target, font, rs, show_local_rect(target, rect), show_scope_clip(target, clip), label);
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
    exhibit("rmgui_choice_paint_to");
    rmgui_choice_paint_to(target, font, rs, scale_percent, show_local_rect(target, rect), show_scope_clip(target, clip), kind, label);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_slider_paint(rmgui_target_t *target, int prepare,
    const rmgui_style_resolved_t *rs,
    rmgui_rect_t rect,
    rmgui_rect_t clip,
    const rmgui_slider_t *self,
    const int64_t *detents,
    size_t detent_count)
{
    if (prepare) {
        return;
    }
    exhibit("rmgui_slider_paint_to");
    rmgui_slider_paint_to(target, rs, show_local_rect(target, rect), show_scope_clip(target, clip), self, detents, detent_count);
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
    exhibit("rmgui_draw_glow_rounded_to");
    return rmgui_draw_glow_rounded_to(target, show_scope_clip(target, clip), show_local_rect(target, rect), radii, blur, color, mode);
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
    exhibit("rmgui_draw_stroke_rounded_to");
    return rmgui_draw_stroke_rounded_to(target, show_scope_clip(target, clip), show_local_rect(target, rect), radii, width_q16, color, mode);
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
    exhibit("rmgui_label_glyphs_paint_to");
    rmgui_label_glyphs_paint_to(target, font, show_local_rect(target, rect), show_scope_clip(target, clip), font_px, wrap_w, label, glyphs, mode);
}

/* Explicit destination; preparation captures glyphs without painting. */
static inline void showcase_rmgui_fb_clear(rmgui_target_t *target, int prepare,
    rmgui_color_t color)
{
    if (prepare) {
        return;
    }
    exhibit("rmgui_fb_clear_to");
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
    exhibit("rmgui_chart_plot_samples_to");
    rmgui_chart_plot_samples_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), view, rs, series, series_index, flags);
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
    exhibit("rmgui_chart_bars_paint_to");
    rmgui_chart_bars_paint_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), rs, values, groups, series_per, v_max, stacked);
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
    exhibit("rmgui_field_glyphs_paint_to");
    if (layout != NULL && target->kind == RMGUI_TARGET_RECORD) {
        rmgui_field_layout_t local = show_local_field(target, layout);
        rmgui_field_glyphs_paint_to(target, font, rs, show_local_rect(target, rect), show_scope_clip(target, clip), self, &local, caret, glyphs, mode);
    } else rmgui_field_glyphs_paint_to(target, font, rs, rect, clip, self, layout, caret, glyphs, mode);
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
    exhibit("rmgui_window_frame_paint_shadow_to");
    if (rs != NULL && window != NULL && rs->shadow.a && rs->skin == NULL)
        exhibit("rmgui_draw_frame_shadow_to");
    if (window != NULL && target->kind == RMGUI_TARGET_RECORD)
        show_scope_window_shadow_overflow(target, rs, window, clip);
    if (window != NULL && target->kind == RMGUI_TARGET_RECORD) {
        rmgui_window_frame_window_t local;
        show_local_window(&local, target, window);
        rmgui_window_frame_paint_shadow_to(target, rs, &local, show_scope_clip(target, clip));
    } else rmgui_window_frame_paint_shadow_to(target, rs, window, clip);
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
    exhibit("rmgui_backdrop_radial_to");
    rmgui_backdrop_radial_to(target, show_local_rect(target, rect), show_local_x(target, center_x), show_local_y(target, center_y), radius, palette, mode);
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
    int ox, oy;
    show_scope_origin(target, &ox, &oy);
    exhibit("rmgui_backdrop_noise_to");
    rmgui_backdrop_noise_to(target, show_local_rect(target, rect), seed, cell_log2, offset_x + ox, offset_y + oy, palette, mode);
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
        if (rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, font_px) != 0) return;
        return;
    }
    exhibit("rmgui_chart_legend_paint_to");
    rmgui_chart_legend_paint_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), rs, font, font_px, names, name_lens, count);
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
        static const char numbers[] = "0123456789-+.,:eEkKmMgG";
        if (rmgui_font_prepare_to(font, target, numbers, sizeof numbers - 1, font_px) != 0) return;
        return;
    }
    exhibit("rmgui_chart_axis_paint_to");
    rmgui_chart_axis_paint_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), view, rs, font, font_px);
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
        static const char numbers[] = "0123456789-+.,:eEkKmMgG";
        if (rmgui_font_prepare_to(font, target, numbers, sizeof numbers - 1, font_px) != 0) return;
        return;
    }
    exhibit("rmgui_chart_crosshair_paint_to");
    rmgui_chart_crosshair_paint_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), view, rs, series, idx, font, font_px);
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
    exhibit("rmgui_chart_plot_columns_to");
    rmgui_chart_plot_columns_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), view, rs, cols, n, series_index, flags);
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
    exhibit("rmgui_chart_spark_paint_to");
    rmgui_chart_spark_paint_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), rs, series, series_index, filled);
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
    exhibit("rmgui_chart_bar_h_to");
    rmgui_chart_bar_h_to(target, show_local_rect(target, row), show_scope_clip(target, clip), rs, value, v_max, fill);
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
        size_t i;
        for (i = 0; frames != NULL && i < count; ++i)
            if (frames[i].text != NULL && rmgui_font_prepare_to(font, target, frames[i].text, frames[i].text_len, font_px) != 0) return;
        if (rmgui_font_prepare_to(font, target, "\xe2\x80\xa6\xef\xbf\xbd", 6, font_px) != 0) return;
        return;
    }
    exhibit("rmgui_chart_flame_paint_to");
    rmgui_chart_flame_paint_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), rs, font, font_px, frames, count, total);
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
    exhibit("rmgui_chart_candles_paint_to");
    rmgui_chart_candles_paint_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), view, rs, candles, count);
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
    exhibit("rmgui_chart_heat_paint_to");
    rmgui_chart_heat_paint_to(target, show_local_rect(target, rect), show_scope_clip(target, clip), rs, cells, rows, cols, v0, v1);
}

/* Straight RGBA source-over, with source coordinates unchanged by scopes. */
static inline void showcase_rmgui_fb_composite(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *source, rmgui_rect_t src_rect, rmgui_rect_t rect,
    rmgui_rect_t clip, rmgui_color_t tint)
{
    if (prepare) return;
    exhibit("rmgui_fb_composite_to");
    rmgui_fb_composite_to(target, source, src_rect, show_local_rect(target, rect),
        show_scope_clip(target, clip), show_local_rect(target, rect), 0, NULL,
        show_local_rect(target, rect), 0, tint);
}


#endif
