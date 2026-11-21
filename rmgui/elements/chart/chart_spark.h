#ifndef RMGUI_CHART_SPARK_H
#define RMGUI_CHART_SPARK_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "style.h"

#include "chart_series.h"
#include "draw_target.h"
#include "ui_context.h"

void rmgui_chart_spark_paint(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                             const rmgui_style_resolved_t *rs,
                             const rmgui_chart_series_t *series, int series_index,
                             int filled);

void rmgui_chart_spark_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_style_resolved_t *, const rmgui_chart_series_t *, int, int);

/** An auto-fitted sparkline borrowing a live series. The palette index is
 * 0..5; nonzero filled adds the area under the line. */
typedef struct {
    const rmgui_chart_series_t *series;
    int series_index;
    int filled;
} rmgui_chart_spark_view_t;

/** Draw the sparkline. Returns 0 or -1 for invalid arguments or style;
 * paint errors are reported by the target. */
int rmgui_chart_spark_draw(const rmgui_ui_t *ui, const rmgui_chart_spark_view_t *spark,
                           rmgui_rect_t rect);

#endif /* RMGUI_CHART_SPARK_H */
