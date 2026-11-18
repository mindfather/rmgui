/* chart_spark.c — the sparkline: rmgui_chart_plot_samples over a view the
 * painter fits to the whole series, so the polyline spans the full rect. */
#include "chart_spark.h"

#include "chart_plot.h"

void rmgui_chart_spark_paint_to(rmgui_target_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                             const rmgui_style_resolved_t *rs,
                             const rmgui_chart_series_t *series, int series_index,
                             int filled)
{
    if (fb == NULL || rs == NULL || series == NULL || series_index < 0 ||
        series_index > 5 || rect.w <= 0 || rect.h <= 0)
        return;
    size_t count = rmgui_chart_series_count(series);
    if (count < 2)
        return;
    uint32_t t0 = 0, t1 = 0;
    int32_t v0 = 0, v1 = 0;
    for (size_t i = 0; i < count; ++i) {
        uint32_t t;
        int32_t v;
        if (rmgui_chart_series_at(series, i, &t, &v) != 0)
            return;
        if (i == 0) {
            t0 = t1 = t;
            v0 = v1 = v;
        }
        else {
            if (v < v0)
                v0 = v;
            if (v > v1)
                v1 = v;
            t1 = t; /* samples are ordered oldest first */
        }
    }
    if (t1 == t0 || v1 == v0)
        return; /* nothing to fit */
    rmgui_chart_view_t view = {v0, v1, t0, t1};
    rmgui_chart_plot_samples_to(fb, rect, clip, &view, rs, series, series_index,
                             filled ? RMGUI_CHART_PLOT_AREA : RMGUI_CHART_PLOT_LINE);
}

void rmgui_chart_spark_paint(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                             const rmgui_style_resolved_t *rs,
                             const rmgui_chart_series_t *series, int series_index,
                             int filled)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_spark_paint_to(&target, rect, clip, rs, series, series_index, filled);
}
