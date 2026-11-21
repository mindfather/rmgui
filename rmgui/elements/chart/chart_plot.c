/* chart_plot.c — the plot painters: line, area, band, hit, crosshair,
 * legend. Geometry is the suite mapping from chart_plot.h; no floats, no
 * allocation, every loop bounded by the rect, the sample count or `n`. */
#include "chart_plot.h"

#include "draw.h"
#include "paint.h"
#include "ui_internal.h"

#define CHART_ONE_Q16 65536 /* one device px in the aa shapes' Q16 */

/* The suite mapping, x axis: the pixel column of relative t, out-of-window
 * timestamps clamped to the edge columns. Caller checked the view. */
static int view_x(const rmgui_chart_view_t *view, rmgui_rect_t rect, uint32_t t)
{
    int64_t x = rect.x + (int64_t)(int32_t)(t - view->t0) * rect.w /
                           (int64_t)(uint32_t)(view->t1 - view->t0);
    if (x < rect.x)
        x = rect.x;
    if (x > rect.x + rect.w - 1)
        x = rect.x + rect.w - 1;
    return (int)x;
}

/* The suite mapping, value axis inverted: v1 on the top row, v0 on the
 * last row, values outside the view clamped to the edge rows. */
static int view_y(const rmgui_chart_view_t *view, rmgui_rect_t rect, int32_t v)
{
    int64_t clamped = v;
    if (clamped < view->v0)
        clamped = view->v0;
    if (clamped > view->v1)
        clamped = view->v1;
    int64_t y = rect.y + ((int64_t)view->v1 - clamped) * rect.h /
                         ((int64_t)view->v1 - view->v0);
    if (y < rect.y)
        y = rect.y;
    if (y > rect.y + rect.h - 1)
        y = rect.y + rect.h - 1;
    return (int)y;
}

static int view_valid(const rmgui_chart_view_t *view)
{
    return view != NULL && view->v0 < view->v1 && (int32_t)(view->t1 - view->t0) > 0;
}

/* A view/rect pair a painter accepts: ascending window on both axes and a
 * non-empty rect. */
static int view_paintable(const rmgui_chart_view_t *view, rmgui_rect_t rect)
{
    return view_valid(view) && rect.w > 0 && rect.h > 0;
}

/* rs->series[i] with the index held in 0..5 so the read stays in bounds
 * even before the caller's series_index refusal. */
static rmgui_color_t series_color(const rmgui_style_resolved_t *rs, int series_index)
{
    if (series_index < 0)
        series_index = 0;
    if (series_index > 5)
        series_index = 5;
    return rs->series[series_index];
}

/* State common to one plot pass: the paint surface, the mapped colour and
 * the clip-intersect-rect frame every write reduces to. */
typedef struct {
    rmgui_target_t *fb;
    rmgui_rect_t rect, frame;
    const rmgui_chart_view_t *view;
    rmgui_color_t color;
} plot_t;

static plot_t plot_setup(rmgui_target_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                         const rmgui_chart_view_t *view, rmgui_color_t color)
{
    plot_t p = {fb, rect, rmgui_rect_intersect(clip, rect), view, color};
    return p;
}

static int plot_options_valid(int series_index, unsigned flags)
{
    return series_index >= 0 && series_index <= 5 &&
           (flags & ~(RMGUI_CHART_PLOT_LINE | RMGUI_CHART_PLOT_AREA |
                      RMGUI_CHART_PLOT_BAND)) == 0;
}

/* What the plot painters refuse beyond their NULL arguments: an out-of-
 * range series index, unknown flag bits, an empty clip-rect overlap, an
 * empty or inverted view or rect. */
static int plot_refused(const plot_t *p, int series_index, unsigned flags)
{
    return !plot_options_valid(series_index, flags) ||
           p->frame.w <= 0 || p->frame.h <= 0 || !view_paintable(p->view, p->rect);
}

/* A Q16 point at a pixel's centre, clamped where no real framebuffer
 * reaches. The aa shapes are centre-line geometry: a 1 px stroke through
 * (x + 1/2, y + 1/2) fills the pixel's cell [x, x+1) exactly, matching the
 * suite mapping, which yields pixel indices. */
static rmgui_draw_point_t qpx(int x, int y)
{
    if (x > 32766)
        x = 32766;
    if (x < -32766)
        x = -32766;
    if (y > 32766)
        y = 32766;
    if (y < -32766)
        y = -32766;
    rmgui_draw_point_t point = {x * CHART_ONE_Q16 + CHART_ONE_Q16 / 2,
                                y * CHART_ONE_Q16 + CHART_ONE_Q16 / 2};
    return point;
}

/* One filled pixel column, rows [top, rect bottom] reduced to the frame. */
static void fill_below(plot_t p, int x, int top)
{
    if (x < p.frame.x || x >= p.frame.x + p.frame.w)
        return;
    int from = top > p.frame.y ? top : p.frame.y;
    int to = p.rect.y + p.rect.h - 1;
    if (to > p.frame.y + p.frame.h - 1)
        to = p.frame.y + p.frame.h - 1;
    if (from <= to)
        rmgui_draw_vline_to(p.fb, x, from, to - from + 1, p.color);
}

/* A filled row run [x0, x1) at rows [top, bottom], reduced to the frame. */
static void fill_extent(plot_t p, int x0, int x1, int top, int bottom)
{
    if (x0 < p.frame.x)
        x0 = p.frame.x;
    if (x1 > p.frame.x + p.frame.w)
        x1 = p.frame.x + p.frame.w;
    if (top < p.frame.y)
        top = p.frame.y;
    if (bottom > p.frame.y + p.frame.h - 1)
        bottom = p.frame.y + p.frame.h - 1;
    if (x0 < x1 && top <= bottom)
        rmgui_draw_fill_rect_to(p.fb, (rmgui_rect_t){x0, top, x1 - x0, bottom - top + 1},
                             p.color);
}

/* The polyline through the samples' mapped pixels, 1 px BUTT segments, with
 * the work bounded by the plot's pixel width: consecutive samples that map
 * to one pixel column are a run, painted as at most one vertical segment
 * over the run's value extent. The run's entry-side extreme (the one nearer
 * the first sample) is where the connector from the previous column lands,
 * the other extreme is where the connector to the next column leaves from.
 * A run of one or two samples paints exactly the per-sample polyline. */
static void paint_polyline(plot_t p, const rmgui_chart_series_t *series)
{
    size_t count = rmgui_chart_series_count(series);
    int px = 0, py = 0, have = 0;
    size_t i = 0;
    while (i < count) {
        uint32_t t;
        int32_t v;
        if (rmgui_chart_series_at(series, i, &t, &v) != 0)
            return;
        int x = view_x(p.view, p.rect, t);
        int entry = view_y(p.view, p.rect, v);
        int lo = entry, hi = entry;
        for (++i; i < count; ++i) {
            if (rmgui_chart_series_at(series, i, &t, &v) != 0)
                return;
            if (view_x(p.view, p.rect, t) != x)
                break;
            int y = view_y(p.view, p.rect, v);
            if (y < lo)
                lo = y;
            if (y > hi)
                hi = y;
        }
        int first = entry - lo <= hi - entry ? lo : hi;
        int last = first == lo ? hi : lo;
        if (have)
            rmgui_draw_aa_line_to(p.fb, p.frame, qpx(px, py), qpx(x, first), CHART_ONE_Q16,
                               RMGUI_DRAW_CAP_BUTT, p.color, RMGUI_DRAW_MODE_OVER);
        if (first != last)
            rmgui_draw_aa_line_to(p.fb, p.frame, qpx(x, first), qpx(x, last), CHART_ONE_Q16,
                               RMGUI_DRAW_CAP_BUTT, p.color, RMGUI_DRAW_MODE_OVER);
        px = x;
        py = last;
        have = 1;
    }
}

/* Per pixel column between the first and last sample's x, the line's value
 * interpolated in int64 and the rows from its y down to the rect bottom.
 * The line itself the caller paints over it (rmgui_chart_plot_samples
 * handles the ordering). */
static void paint_area(plot_t p, const rmgui_chart_series_t *series)
{
    size_t count = rmgui_chart_series_count(series);
    int px = 0;
    int32_t pv = 0;
    for (size_t i = 0; i < count; ++i) {
        uint32_t t;
        int32_t v;
        if (rmgui_chart_series_at(series, i, &t, &v) != 0)
            return;
        int x = view_x(p.view, p.rect, t);
        if (i > 0 && x > px)
            for (int cx = px + 1; cx < x; ++cx)
                fill_below(p, cx,
                           view_y(p.view, p.rect,
                                  (int32_t)(pv + ((int64_t)v - pv) * (cx - px) /
                                                     (x - px))));
        fill_below(p, x, view_y(p.view, p.rect, v));
        px = x;
        pv = v;
    }
}

/* Per pixel column holding at least one sample, the rows from the column's
 * max value to its min; columns without samples paint nothing. */
static void paint_band(plot_t p, const rmgui_chart_series_t *series)
{
    size_t count = rmgui_chart_series_count(series);
    int open = 0, col = 0, lo = 0, hi = 0;
    for (size_t i = 0; i < count; ++i) {
        uint32_t t;
        int32_t v;
        if (rmgui_chart_series_at(series, i, &t, &v) != 0)
            return;
        int x = view_x(p.view, p.rect, t);
        int y = view_y(p.view, p.rect, v);
        if (!open || x != col) {
            if (open)
                fill_extent(p, col, col + 1, lo, hi);
            col = x;
            lo = hi = y;
            open = 1;
        }
        else {
            if (y < lo)
                lo = y;
            if (y > hi)
                hi = y;
        }
    }
    if (open)
        fill_extent(p, col, col + 1, lo, hi);
}

/* The sample pass: area fill and band under the line, then the line (the
 * AREA contract fills under the line and paints the line over it). */
static void paint_samples_flags(plot_t p, const rmgui_chart_series_t *series,
                                unsigned flags)
{
    if (rmgui_chart_series_count(series) == 0)
        return;
    if ((flags & RMGUI_CHART_PLOT_AREA) != 0)
        paint_area(p, series);
    if ((flags & RMGUI_CHART_PLOT_BAND) != 0)
        paint_band(p, series);
    if ((flags & (RMGUI_CHART_PLOT_LINE | RMGUI_CHART_PLOT_AREA)) != 0)
        paint_polyline(p, series);
}

void rmgui_chart_plot_samples_to(rmgui_target_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                              const rmgui_chart_view_t *view,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_chart_series_t *series, int series_index,
                              unsigned flags)
{
    if (fb == NULL || rs == NULL || series == NULL)
        return;
    plot_t p = plot_setup(fb, rect, clip, view, series_color(rs, series_index));
    if (plot_refused(&p, series_index, flags))
        return;
    paint_samples_flags(p, series, flags);
}

void rmgui_chart_plot_samples(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                              const rmgui_chart_view_t *view,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_chart_series_t *series, int series_index,
                              unsigned flags)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_plot_samples_to(&target, rect, clip, view, rs, series, series_index, flags);
}

/* A column holding no sample reads {0, 0, 0, 0}; the sentinel is refused
 * so downsampled gaps paint nothing. */
static int column_empty(rmgui_chart_column_t col)
{
    return col.min == 0 && col.max == 0;
}

/* Column i's left edge: the suite mapping of its equal t interval. */
static int column_x0(rmgui_rect_t rect, size_t n, size_t i)
{
    return (int)(rect.x + (int64_t)i * rect.w / (int64_t)n);
}

/* Column i's one-past-right edge. */
static int column_x1(rmgui_rect_t rect, size_t n, size_t i)
{
    return (int)(rect.x + (int64_t)(i + 1) * rect.w / (int64_t)n);
}

void rmgui_chart_plot_columns_to(rmgui_target_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                              const rmgui_chart_view_t *view,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_chart_column_t *cols, size_t n,
                              int series_index, unsigned flags)
{
    if (fb == NULL || rs == NULL || cols == NULL || n == 0)
        return;
    plot_t p = plot_setup(fb, rect, clip, view, series_color(rs, series_index));
    if (plot_refused(&p, series_index, flags))
        return;
    if ((flags & RMGUI_CHART_PLOT_AREA) != 0)
        for (size_t i = 0; i < n; ++i) {
            if (column_empty(cols[i]))
                continue;
            int top = view_y(view, rect, cols[i].max);
            for (int x = column_x0(rect, n, i); x < column_x1(rect, n, i); ++x)
                fill_below(p, x, top);
        }
    if ((flags & RMGUI_CHART_PLOT_BAND) != 0)
        for (size_t i = 0; i < n; ++i) {
            if (column_empty(cols[i]))
                continue;
            fill_extent(p, column_x0(rect, n, i), column_x1(rect, n, i),
                        view_y(view, rect, cols[i].max),
                        view_y(view, rect, cols[i].min));
        }
    if ((flags & (RMGUI_CHART_PLOT_LINE | RMGUI_CHART_PLOT_AREA)) != 0) {
        int px = 0, py = 0;
        int have = 0;
        for (size_t i = 0; i < n; ++i) {
            if (column_empty(cols[i]))
                continue;
            int x = column_x0(rect, n, i);
            int y = view_y(view, rect, cols[i].max);
            if (have)
                rmgui_draw_aa_line_to(p.fb, p.frame, qpx(px, py), qpx(x, y),
                                   CHART_ONE_Q16, RMGUI_DRAW_CAP_BUTT, p.color,
                                   RMGUI_DRAW_MODE_OVER);
            px = x;
            py = y;
            have = 1;
        }
    }
}

void rmgui_chart_plot_columns(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                              const rmgui_chart_view_t *view,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_chart_column_t *cols, size_t n,
                              int series_index, unsigned flags)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_plot_columns_to(&target, rect, clip, view, rs, cols, n, series_index, flags);
}

int rmgui_chart_plot_hit(const rmgui_rect_t *rect, const rmgui_chart_view_t *view,
                         const rmgui_chart_series_t *series, int x, size_t *idx)
{
    if (rect == NULL || idx == NULL || series == NULL || !view_paintable(view, *rect))
        return -1;
    if (x < rect->x || x > rect->x + rect->w - 1)
        return -1;
    size_t count = rmgui_chart_series_count(series);
    if (count == 0)
        return -1;
    int best = 0;
    size_t best_idx = 0;
    for (size_t i = 0; i < count; ++i) {
        uint32_t t;
        int32_t v;
        if (rmgui_chart_series_at(series, i, &t, &v) != 0)
            return -1;
        int d = view_x(view, *rect, t) - x;
        if (d < 0)
            d = -d;
        /* strict less keeps the older sample on a tie */
        if (i == 0 || d < best) {
            best = d;
            best_idx = i;
        }
    }
    *idx = best_idx;
    return 0;
}

void rmgui_chart_crosshair_paint_to(rmgui_target_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                                 const rmgui_chart_view_t *view,
                                 const rmgui_style_resolved_t *rs,
                                 const rmgui_chart_series_t *series, size_t idx,
                                 rmgui_font_t *font, int font_px)
{
    /* The host paints its own readout, so the font carries no text here. */
    (void)font;
    (void)font_px;
    if (fb == NULL || rs == NULL || series == NULL || !view_paintable(view, rect))
        return;
    uint32_t t;
    int32_t v;
    if (rmgui_chart_series_at(series, idx, &t, &v) != 0)
        return;
    plot_t p = plot_setup(fb, rect, clip, view, rs->crosshair);
    if (p.frame.w <= 0 || p.frame.h <= 0)
        return;
    int x = view_x(view, rect, t);
    int y = view_y(view, rect, v);
    if (x >= p.frame.x && x < p.frame.x + p.frame.w) {
        int from = rect.y > p.frame.y ? rect.y : p.frame.y;
        int to = rect.y + rect.h - 1;
        if (to > p.frame.y + p.frame.h - 1)
            to = p.frame.y + p.frame.h - 1;
        if (from <= to)
            rmgui_draw_vline_to(fb, x, from, to - from + 1, rs->crosshair);
    }
    rmgui_draw_aa_disc_to(fb, p.frame, qpx(x, y), CHART_ONE_Q16, rs->crosshair,
                       RMGUI_DRAW_MODE_OVER);
}

void rmgui_chart_crosshair_paint(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                                 const rmgui_chart_view_t *view,
                                 const rmgui_style_resolved_t *rs,
                                 const rmgui_chart_series_t *series, size_t idx,
                                 rmgui_font_t *font, int font_px)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_crosshair_paint_to(&target, rect, clip, view, rs, series, idx, font, font_px);
}

void rmgui_chart_legend_paint_to(rmgui_target_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                              const rmgui_style_resolved_t *rs, rmgui_font_t *font,
                              int font_px, const char *const *names,
                              const uint32_t *name_lens, int count)
{
    if (fb == NULL || rs == NULL || font == NULL || names == NULL ||
        name_lens == NULL || count <= 0 || font_px < 1)
        return;
    rmgui_rect_t frame = rmgui_rect_intersect(clip, rect);
    if (frame.w <= 0 || frame.h <= 0)
        return;
    int right = frame.x + frame.w;
    int gap = font_px / 2 > 0 ? font_px / 2 : 1;
    int x = rect.x;
    for (int i = 0; i < count && x + font_px <= right; ++i) {
        rmgui_rect_t swatch = {x, rect.y, font_px, font_px};
        rmgui_rect_t visible = rmgui_rect_intersect(swatch, frame);
        if (visible.w > 0 && visible.h > 0)
            rmgui_draw_fill_rect_to(fb, visible, rs->series[i > 5 ? 5 : i]);
        x += font_px + gap;
        int fit = rmgui_font_fit(font, names[i], name_lens[i], font_px, right - x);
        if (fit > 0) {
            rmgui_paint_text_to(fb, font, rect, clip, x, rect.y, names[i], fit, font_px,
                             rs->text);
            x += rmgui_font_measure(font, names[i], fit, font_px);
        }
        if (fit < (int)name_lens[i])
            break; /* truncated: no room for another entry */
        x += font_px;
    }
}

void rmgui_chart_legend_paint(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                              const rmgui_style_resolved_t *rs, rmgui_font_t *font,
                              int font_px, const char *const *names,
                              const uint32_t *name_lens, int count)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_legend_paint_to(&target, rect, clip, rs, font, font_px, names, name_lens, count);
}

int rmgui_chart_plot_samples_draw(const rmgui_ui_t *ui,
                                  const rmgui_chart_plot_samples_view_t *plot,
                                  rmgui_rect_t rect)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || plot == NULL || plot->series == NULL ||
        !view_valid(plot->view) || !plot_options_valid(plot->series_index, plot->flags) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_chart_plot_samples_to(ui->target, rect, ui->clip, plot->view, &style,
                                plot->series, plot->series_index, plot->flags);
    return 0;
}

int rmgui_chart_plot_columns_draw(const rmgui_ui_t *ui,
                                  const rmgui_chart_plot_columns_view_t *plot,
                                  rmgui_rect_t rect)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || plot == NULL ||
        (plot->columns == NULL && plot->count != 0) ||
        !view_valid(plot->view) || !plot_options_valid(plot->series_index, plot->flags) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_chart_plot_columns_to(ui->target, rect, ui->clip, plot->view, &style,
                                plot->columns, plot->count, plot->series_index, plot->flags);
    return 0;
}

int rmgui_chart_crosshair_draw(const rmgui_ui_t *ui,
                               const rmgui_chart_plot_samples_view_t *plot,
                               size_t index, rmgui_rect_t rect)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || plot == NULL || !view_valid(plot->view) ||
        index >= rmgui_chart_series_count(plot->series) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_chart_crosshair_paint_to(ui->target, rect, ui->clip, plot->view, &style,
                                   plot->series, index, NULL, 0);
    return 0;
}

static int legend_valid(const rmgui_chart_legend_view_t *legend)
{
    return legend != NULL && legend->count >= 0 &&
           (legend->count == 0 || (legend->names != NULL && legend->name_lens != NULL));
}

int rmgui_chart_legend_prepare(const rmgui_ui_t *ui,
                               const rmgui_chart_legend_view_t *legend)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !legend_valid(legend))
        return -1;
    if (!rmgui__ui_has_record_font(ui) || legend->count == 0)
        return 0;
    if (rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    for (int i = 0; i < legend->count; ++i)
        if (rmgui__ui_prepare_text(ui, legend->names[i], legend->name_lens[i], style.font_px) != 0)
            return -1;
    return 0;
}

int rmgui_chart_legend_draw(const rmgui_ui_t *ui, const rmgui_chart_legend_view_t *legend,
                            rmgui_rect_t rect)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !legend_valid(legend) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_chart_legend_paint_to(ui->target, rect, ui->clip, &style, ui->font, style.font_px,
                                legend->names, legend->name_lens, legend->count);
    return 0;
}
