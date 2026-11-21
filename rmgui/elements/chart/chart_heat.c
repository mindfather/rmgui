/* chart_heat.c — the heatmap grid and its two-stop ramp (chart_heat.h). */
#include "chart_heat.h"

#include "draw.h"
#include "ui_internal.h"

rmgui_color_t rmgui_chart_heat_color(const rmgui_style_resolved_t *rs,
                                     int32_t v, int32_t v0, int32_t v1)
{
    rmgui_color_t out = {0, 0, 0, 0};
    if (rs == NULL)
        return out;
    rmgui_color_t bg = rs->background, fg = rs->series[0];
    if (v1 <= v0)
        return bg;
    if (v <= v0)
        return bg;
    if (v >= v1) {
        fg.a = 255;
        return fg;
    }
    int64_t t = (((int64_t)v - v0) * 256) / ((int64_t)v1 - v0); /* 0..255 */
    out.r = (uint8_t)((bg.r * (256 - t) + fg.r * t + 128) >> 8);
    out.g = (uint8_t)((bg.g * (256 - t) + fg.g * t + 128) >> 8);
    out.b = (uint8_t)((bg.b * (256 - t) + fg.b * t + 128) >> 8);
    out.a = 255;
    return out;
}

void rmgui_chart_heat_paint_to(rmgui_target_t *fb, rmgui_rect_t rect,
                            rmgui_rect_t clip,
                            const rmgui_style_resolved_t *rs,
                            const int32_t *cells, size_t rows, size_t cols,
                            int32_t v0, int32_t v1)
{
    if (fb == NULL || rs == NULL || cells == NULL || rows == 0 ||
        cols == 0 || rect.w <= 0 || rect.h <= 0 || v1 <= v0)
        return;
    for (size_t r = 0; r < rows; ++r) {
        int y0 = (int)(rect.y + ((int64_t)r * rect.h) / (int64_t)rows);
        int y1 = (int)(rect.y + ((int64_t)(r + 1) * rect.h) / (int64_t)rows);
        if (y1 <= y0)
            continue;
        for (size_t c = 0; c < cols; ++c) {
            int x0 = (int)(rect.x + ((int64_t)c * rect.w) / (int64_t)cols);
            int x1 = (int)(rect.x + ((int64_t)(c + 1) * rect.w) / (int64_t)cols);
            if (x1 <= x0)
                continue;
            rmgui_rect_t cell = {x0, y0, x1 - x0, y1 - y0};
            cell = rmgui_rect_intersect(cell,
                                        rmgui_rect_intersect(clip, rect));
            rmgui_draw_fill_rect_to(fb, cell,
                rmgui_chart_heat_color(rs, cells[r * cols + c], v0, v1));
        }
    }
}

void rmgui_chart_heat_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                            rmgui_rect_t clip, const rmgui_style_resolved_t *rs,
                            const int32_t *cells, size_t rows, size_t cols,
                            int32_t v0, int32_t v1)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_heat_paint_to(&target, rect, clip, rs, cells, rows, cols, v0, v1);
}

int rmgui_chart_heat_draw(const rmgui_ui_t *ui, const rmgui_chart_heat_view_t *heat,
                          rmgui_rect_t rect)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || heat == NULL || heat->v1 <= heat->v0 ||
        (heat->rows != 0 && heat->cols != 0 &&
         (heat->cells == NULL || heat->rows > SIZE_MAX / heat->cols)) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_chart_heat_paint_to(ui->target, rect, ui->clip, &style, heat->cells, heat->rows,
                              heat->cols, heat->v0, heat->v1);
    return 0;
}
