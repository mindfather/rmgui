#ifndef RMGUI_CHART_BARS_H
#define RMGUI_CHART_BARS_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"
#include "ui_context.h"

void rmgui_chart_bars_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                            rmgui_rect_t clip,
                            const rmgui_style_resolved_t *rs,
                            const int32_t *values, size_t groups,
                            size_t series_per, int32_t v_max, int stacked);

void rmgui_chart_bar_h(rmgui_fb_t *fb, rmgui_rect_t row, rmgui_rect_t clip,
                       const rmgui_style_resolved_t *rs, int32_t value,
                       int32_t v_max, rmgui_color_t fill);

void rmgui_chart_bars_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_style_resolved_t *, const int32_t *, size_t, size_t, int32_t, int);
void rmgui_chart_bar_h_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_style_resolved_t *, int32_t, int32_t, rmgui_color_t);

/** A vertical bar chart borrowing groups * series_per group-major values.
 * v_max is positive; nonzero stacked stacks each group's bars. */
typedef struct {
    const int32_t *values;
    size_t groups, series_per;
    int32_t v_max;
    int stacked;
} rmgui_chart_bars_view_t;

/** One horizontal fill row, clamped to [0, v_max] with positive v_max.
 * The palette index is 0..5. */
typedef struct {
    int32_t value, v_max;
    int series_index;
} rmgui_chart_bar_h_view_t;

/** Draw grouped or stacked bars. Returns 0 or -1 for invalid arguments or
 * style; paint errors are reported by the target. */
int rmgui_chart_bars_draw(const rmgui_ui_t *ui, const rmgui_chart_bars_view_t *bars,
                          rmgui_rect_t rect);

/** Draw a horizontal fill row. Returns 0 or -1 for invalid arguments or
 * style; paint errors are reported by the target. */
int rmgui_chart_bar_h_draw(const rmgui_ui_t *ui, const rmgui_chart_bar_h_view_t *bar,
                           rmgui_rect_t row);

#endif /* RMGUI_CHART_BARS_H */
