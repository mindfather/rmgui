#ifndef RMGUI_CHART_FLAME_H
#define RMGUI_CHART_FLAME_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"
#include "ui_context.h"

typedef struct {
    int32_t parent;
    const char *text;
    uint32_t text_len;
    int32_t value;
} rmgui_chart_frame_t;

void rmgui_chart_flame_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                             rmgui_rect_t clip,
                             const rmgui_style_resolved_t *rs,
                             rmgui_font_t *font, int font_px,
                             const rmgui_chart_frame_t *frames, size_t count,
                             int32_t total);

int rmgui_chart_flame_hit(const rmgui_rect_t *rect,
                          const rmgui_chart_frame_t *frames, size_t count,
                          int32_t total, int x, int y, size_t *idx);

void rmgui_chart_flame_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_style_resolved_t *, rmgui_font_t *, int,
    const rmgui_chart_frame_t *, size_t, int32_t);

/** A flame graph borrowing up to INT32_MAX frames and their label bytes.
 * total is the positive value represented by the whole width. */
typedef struct {
    const rmgui_chart_frame_t *frames;
    size_t count;
    int32_t total;
} rmgui_chart_flame_view_t;

/** Prepare frame labels before recording. CPU targets and contexts
 * without a font need no preparation. Returns 0 or -1 on error. */
int rmgui_chart_flame_prepare(const rmgui_ui_t *ui, const rmgui_chart_flame_view_t *flame);

/** Draw the flame graph. A NULL font omits labels. Returns 0 or -1 for
 * invalid arguments or style; paint errors are reported by the target. */
int rmgui_chart_flame_draw(const rmgui_ui_t *ui, const rmgui_chart_flame_view_t *flame,
                           rmgui_rect_t rect);

typedef struct {
    rmgui_rect_t rect;
    int depth;
} rmgui_chart_flame_cell_t;

typedef struct {
    const rmgui_chart_frame_t *frames;
    const rmgui_chart_flame_cell_t *cells;
    size_t count;
    int width, height;
} rmgui_chart_flame_layout_t;

int rmgui_chart_flame_layout_prepare(rmgui_chart_flame_layout_t *layout,
    const rmgui_chart_flame_view_t *flame, int width, int height,
    rmgui_chart_flame_cell_t *cells, size_t capacity);

void rmgui_chart_flame_paint_prepared(rmgui_fb_t *fb, int x, int y, rmgui_rect_t clip,
    const rmgui_style_resolved_t *rs, rmgui_font_t *font, int font_px,
    const rmgui_chart_flame_layout_t *layout);

void rmgui_chart_flame_paint_prepared_to(rmgui_target_t *target, int x, int y,
    rmgui_rect_t clip, const rmgui_style_resolved_t *rs, rmgui_font_t *font, int font_px,
    const rmgui_chart_flame_layout_t *layout);

int rmgui_chart_flame_hit_prepared(const rmgui_chart_flame_layout_t *layout,
    int x, int y, size_t *idx);

#endif /* RMGUI_CHART_FLAME_H */
