/* chart_bars.c — grouped/stacked vertical bars and the horizontal fill
 * row (chart_bars.h). */
#include "chart_bars.h"

#include "draw.h"
#include "ui_internal.h"

/* The i-th of n edges splitting [base, base+w): base + i*w/n in 64 bits. */
static int edge(int base, int w, size_t i, size_t n)
{
    return (int)(base + ((int64_t)i * w) / (int64_t)n);
}

/* `rect` inset by rs->padding_x/y (negative counts as 0); may be empty. */
static rmgui_rect_t plot_area(rmgui_rect_t rect,
                              const rmgui_style_resolved_t *rs)
{
    int px = rs->padding_x > 0 ? rs->padding_x : 0;
    int py = rs->padding_y > 0 ? rs->padding_y : 0;
    rmgui_rect_t plot = {rect.x + px, rect.y + py, rect.w - 2 * px,
                         rect.h - 2 * py};
    if (plot.w < 0)
        plot.w = 0;
    if (plot.h < 0)
        plot.h = 0;
    return plot;
}

/* The horizontal inset each side of a bar keeps: padding_x/2, never so
 * much that a `col_w`-wide column loses its last pixel. */
static int bar_inset(const rmgui_style_resolved_t *rs, int col_w)
{
    int inset = rs->padding_x > 0 ? rs->padding_x / 2 : 0;
    int max = (col_w - 1) / 2;
    return inset > max ? max : inset;
}

/* Bar height in px for a value already clamped to [0, v_max]. */
static int bar_height(int32_t value, int plot_h, int32_t v_max)
{
    return (int)(((int64_t)value * plot_h) / v_max);
}

static void fill_cell(rmgui_target_t *fb, rmgui_rect_t cell, rmgui_rect_t clip,
                      rmgui_rect_t rect, rmgui_color_t color)
{
    cell = rmgui_rect_intersect(cell, rmgui_rect_intersect(clip, rect));
    rmgui_draw_fill_rect_to(fb, cell, color);
}

void rmgui_chart_bars_paint_to(rmgui_target_t *fb, rmgui_rect_t rect,
                            rmgui_rect_t clip,
                            const rmgui_style_resolved_t *rs,
                            const int32_t *values, size_t groups,
                            size_t series_per, int32_t v_max, int stacked)
{
    if (fb == NULL || rs == NULL || values == NULL || groups == 0 ||
        series_per == 0 || v_max <= 0 || rect.w <= 0 || rect.h <= 0)
        return;
    rmgui_rect_t plot = plot_area(rect, rs);
    if (plot.w <= 0 || plot.h <= 0)
        return;
    int bottom = plot.y + plot.h;
    for (size_t g = 0; g < groups; ++g) {
        int gx0 = edge(plot.x, plot.w, g, groups);
        int gx1 = edge(plot.x, plot.w, g + 1, groups);
        if (stacked) {
            int inset = bar_inset(rs, gx1 - gx0);
            int bx0 = gx0 + inset, bx1 = gx1 - inset;
            int64_t cum = 0;
            for (size_t s = 0; s < series_per; ++s) {
                int32_t v = values[g * series_per + s];
                int64_t lo = cum;
                if (v > 0)
                    cum += v;
                int64_t hi = cum > v_max ? v_max : cum;
                if (lo >= hi)
                    continue;
                int y1 = bottom - bar_height((int32_t)lo, plot.h, v_max);
                int y0 = bottom - bar_height((int32_t)hi, plot.h, v_max);
                rmgui_rect_t cell = {bx0, y0, bx1 - bx0, y1 - y0};
                fill_cell(fb, cell, clip, rect, rs->series[s % 6]);
            }
        } else {
            for (size_t s = 0; s < series_per; ++s) {
                int32_t v = values[g * series_per + s];
                if (v <= 0)
                    continue;
                int sx0 = edge(gx0, gx1 - gx0, s, series_per);
                int sx1 = edge(gx0, gx1 - gx0, s + 1, series_per);
                int inset = bar_inset(rs, sx1 - sx0);
                int bx0 = sx0 + inset, bx1 = sx1 - inset;
                if (bx1 <= bx0)
                    continue;
                int h = bar_height(v > v_max ? v_max : v, plot.h, v_max);
                rmgui_rect_t cell = {bx0, bottom - h, bx1 - bx0, h};
                fill_cell(fb, cell, clip, rect, rs->series[s % 6]);
            }
        }
    }
}

void rmgui_chart_bar_h_to(rmgui_target_t *fb, rmgui_rect_t row, rmgui_rect_t clip,
                       const rmgui_style_resolved_t *rs, int32_t value,
                       int32_t v_max, rmgui_color_t fill)
{
    (void)rs;
    if (fb == NULL || v_max <= 0 || value <= 0 || row.w <= 0 || row.h <= 0)
        return;
    if (value > v_max)
        value = v_max;
    /* round(value * row.w / v_max) to the nearest pixel. */
    int w = (int)((2 * (int64_t)value * row.w + v_max) / (2 * (int64_t)v_max));
    rmgui_rect_t cell = {row.x, row.y, w, row.h};
    fill_cell(fb, cell, clip, row, fill);
}

void rmgui_chart_bars_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                            rmgui_rect_t clip, const rmgui_style_resolved_t *rs,
                            const int32_t *values, size_t groups,
                            size_t series_per, int32_t v_max, int stacked)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_bars_paint_to(&target, rect, clip, rs, values, groups, series_per, v_max, stacked);
}

void rmgui_chart_bar_h(rmgui_fb_t *fb, rmgui_rect_t row, rmgui_rect_t clip,
                       const rmgui_style_resolved_t *rs, int32_t value,
                       int32_t v_max, rmgui_color_t fill)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_bar_h_to(&target, row, clip, rs, value, v_max, fill);
}

int rmgui_chart_bars_draw(const rmgui_ui_t *ui, const rmgui_chart_bars_view_t *bars,
                          rmgui_rect_t rect)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || bars == NULL || bars->v_max <= 0 ||
        (bars->groups != 0 && (bars->values == NULL || bars->series_per == 0 ||
                               bars->groups > SIZE_MAX / bars->series_per)) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_chart_bars_paint_to(ui->target, rect, ui->clip, &style, bars->values, bars->groups,
                              bars->series_per, bars->v_max, bars->stacked);
    return 0;
}

int rmgui_chart_bar_h_draw(const rmgui_ui_t *ui, const rmgui_chart_bar_h_view_t *bar,
                           rmgui_rect_t row)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || bar == NULL || bar->v_max <= 0 ||
        bar->series_index < 0 || bar->series_index > 5 ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_chart_bar_h_to(ui->target, row, ui->clip, &style, bar->value, bar->v_max,
                         style.series[bar->series_index]);
    return 0;
}
