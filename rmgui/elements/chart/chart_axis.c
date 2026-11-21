/* chart_axis.c — 1/2/5 ticks, time labels and the axis grid painter. */
#include "chart_axis.h"

#include <limits.h>

#include "draw.h"
#include "paint.h"
#include "ui_internal.h"

static int64_t floor_div(int64_t a, int64_t d)
{
    int64_t q = a / d;
    return (a % d != 0 && a < 0) ? q - 1 : q;
}

static int64_t ceil_div(int64_t a, int64_t d)
{
    int64_t q = a / d;
    return (a % d != 0 && a > 0) ? q + 1 : q;
}

/* 1 when the window [t0, t1] spans 1 .. INT32_MAX ms in wrapping order. */
static int time_window_valid(uint32_t t0, uint32_t t1)
{
    uint32_t span = t1 - t0;
    return span != 0u && span <= (uint32_t)INT32_MAX;
}

/*
 * The least 1/2/5 step whose multiples in [lo, hi] (lo <= hi, hi - lo <
 * 2^33) number at most max_ticks (>= 1): writes the first multiple and the
 * step, returns the count. A step past hi - lo has at most one multiple, so
 * the search ends by step 10^11.
 */
static int64_t pick_step(int64_t lo, int64_t hi, int max_ticks, int64_t *first,
                         int64_t *step)
{
    static const int64_t mantissa[3] = {1, 2, 5};
    int64_t decade = 1;
    for (int k = 0; k < 12; ++k, decade *= 10)
        for (int m = 0; m < 3; ++m) {
            int64_t s = mantissa[m] * decade;
            int64_t f = ceil_div(lo, s), l = floor_div(hi, s);
            int64_t count = l >= f ? l - f + 1 : 0;
            if (count <= max_ticks) {
                *first = f * s;
                *step = s;
                return count;
            }
        }
    return 0;
}

size_t rmgui_chart_ticks(int32_t v0, int32_t v1, int max_ticks, int32_t *out, size_t cap)
{
    int64_t first, step, count;
    size_t written;
    if (out == NULL || cap == 0u || max_ticks < 1 || v0 >= v1)
        return 0u;
    count = pick_step(v0, v1, max_ticks, &first, &step);
    written = (uint64_t)count < (uint64_t)cap ? (size_t)count : cap;
    for (size_t i = 0; i < written; ++i)
        out[i] = (int32_t)(first + (int64_t)i * step);
    return written;
}

size_t rmgui_chart_time_ticks(uint32_t t0, uint32_t t1, int max_ticks, uint32_t *out,
                              size_t cap)
{
    int64_t first, step, count;
    size_t written;
    if (out == NULL || cap == 0u || max_ticks < 1 || !time_window_valid(t0, t1))
        return 0u;
    count = pick_step(t0, (int64_t)t0 + (uint32_t)(t1 - t0), max_ticks, &first, &step);
    written = (uint64_t)count < (uint64_t)cap ? (size_t)count : cap;
    for (size_t i = 0; i < written; ++i)
        out[i] = (uint32_t)((uint64_t)(first + (int64_t)i * step) & 0xFFFFFFFFu);
    return written;
}

/* Appends the decimal digits of v, at least `width` of them, to label. */
static size_t put_number(char *label, size_t at, uint32_t v, int width)
{
    char digits[10];
    int n = 0;
    do {
        digits[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v != 0u);
    while (n < width)
        digits[n++] = '0';
    while (n > 0)
        label[at++] = digits[--n];
    return at;
}

size_t rmgui_chart_time_label(uint32_t t_ms, char *out, size_t cap)
{
    char label[16];
    size_t length = 0;
    uint32_t seconds = t_ms / 1000u;
    if (out == NULL || cap == 0u)
        return 0u;
    if (seconds >= 3600u) {
        length = put_number(label, length, seconds / 3600u, 1);
        label[length++] = ':';
        length = put_number(label, length, seconds / 60u % 60u, 2);
    } else {
        length = put_number(label, length, seconds / 60u, 1);
    }
    label[length++] = ':';
    length = put_number(label, length, seconds % 60u, 2);
    for (size_t i = 0; i < length && i + 1u < cap; ++i)
        out[i] = label[i];
    out[length < cap ? length : cap - 1u] = '\0';
    return length;
}

/* origin + offset * extent / span floored, moved onto the last of
 * [origin, origin + extent) (offset <= span, extent > 0). */
static int64_t axis_position(int64_t origin, int64_t offset, int64_t span, int extent)
{
    int64_t p = offset * extent / span;
    return origin + (p < extent ? p : extent - 1);
}

/* 1 when v lies in int range, writing it to *out. */
static int to_int(int64_t v, int *out)
{
    if (v < INT_MIN || v > INT_MAX)
        return 0;
    *out = (int)v;
    return 1;
}

static int64_t clamp_ticks(int64_t room)
{
    return room < 1 ? 1 : room > INT_MAX ? INT_MAX : room;
}

void rmgui_chart_axis_paint_to(rmgui_target_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                            const rmgui_chart_view_t *view, const rmgui_style_resolved_t *rs,
                            rmgui_font_t *font, int font_px)
{
    int64_t value_first, value_step, time_first, time_step;
    size_t value_count, time_count;
    rmgui_rect_t target;
    int64_t span;
    int line_height;
    if (fb == NULL || view == NULL || rs == NULL || font == NULL || font_px < 1 ||
        view->v0 >= view->v1 || !time_window_valid(view->t0, view->t1))
        return;
    target = rmgui_rect_intersect(rect, clip);
    if (target.w <= 0 || target.h <= 0)
        return;
    line_height = rmgui_font_line_height(font_px);
    span = (uint32_t)(view->t1 - view->t0);
    value_count = (size_t)pick_step(view->v0, view->v1,
        (int)clamp_ticks(rect.h / (2 * (int64_t)line_height)),
        &value_first, &value_step);
    time_count = (size_t)pick_step(view->t0, (int64_t)view->t0 + span,
        (int)clamp_ticks(rect.w / (6 * (int64_t)font_px)),
        &time_first, &time_step);
    for (size_t i = 0; i < value_count; ++i) {
        int y;
        if (!to_int(axis_position(rect.y, (int64_t)view->v1 - (int32_t)(value_first + (int64_t)i * value_step),
                                  (int64_t)view->v1 - view->v0, rect.h), &y))
            continue;
        rmgui_draw_fill_rect_to(fb, rmgui_rect_intersect((rmgui_rect_t){rect.x, y, rect.w, 1}, target),
                             (int32_t)(value_first + (int64_t)i * value_step) == 0 ? rs->grid_strong : rs->grid);
    }
    for (size_t i = 0; i < time_count; ++i) {
        int x;
        if (!to_int(axis_position(rect.x, (uint32_t)((uint32_t)(time_first + (int64_t)i * time_step) - view->t0), span, rect.w), &x))
            continue;
        rmgui_draw_fill_rect_to(fb, rmgui_rect_intersect((rmgui_rect_t){x, rect.y, 1, rect.h}, target),
                             rs->grid);
    }
    for (size_t i = 0; i < time_count; ++i) {
        char label[16];
        size_t length = rmgui_chart_time_label((uint32_t)(time_first + (int64_t)i * time_step), label, sizeof label);
        int x, y;
        if (!to_int(axis_position(rect.x, (uint32_t)((uint32_t)(time_first + (int64_t)i * time_step) - view->t0), span, rect.w) + 2,
                    &x) ||
            !to_int((int64_t)rect.y + rect.h - line_height, &y))
            continue;
        rmgui_paint_text_to(fb, font, rect, clip, x, y, label, length, font_px, rs->text);
    }
}

void rmgui_chart_axis_paint(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                            const rmgui_chart_view_t *view, const rmgui_style_resolved_t *rs,
                            rmgui_font_t *font, int font_px)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_axis_paint_to(&target, rect, clip, view, rs, font, font_px);
}

int rmgui_chart_axis_prepare(const rmgui_ui_t *ui)
{
    /* Time labels only emit decimal digits and colons. */
    return rmgui__ui_prepare_label(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL,
                                   "0123456789:");
}

int rmgui_chart_axis_draw(const rmgui_ui_t *ui, const rmgui_chart_view_t *view,
                          rmgui_rect_t rect)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || view == NULL || view->v0 >= view->v1 ||
        !time_window_valid(view->t0, view->t1) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_chart_axis_paint_to(ui->target, rect, ui->clip, view, &style, ui->font, style.font_px);
    return 0;
}
