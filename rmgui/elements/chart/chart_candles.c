/* chart_candles.c — the candlestick painter (chart_candles.h). */
#include "chart_candles.h"

#include "draw.h"
#include "ui_internal.h"

/* `v` pulled into [view->v0, view->v1]: a bar outside the view paints at
 * the rect's edge instead of outside the rect, and a malformed bar (high
 * < low, low > max(open, close)) clamps the same way — the data is the
 * caller's problem, never a refusal. */
static int32_t clamped(int32_t v, const rmgui_chart_view_t *view)
{
    if (v < view->v0)
        return view->v0;
    if (v > view->v1)
        return view->v1;
    return v;
}

/* The row of `v`, which the caller has already clamped into the view:
 * v1 sits on rect's top row, v0 maps one past its bottom row (the wick
 * and body spans cap themselves at the bottom row). 64-bit throughout:
 * v1 - v reaches 2^32 - 1 and rect.h 2^31 - 1 without overflow. */
static int64_t value_row(int32_t v, const rmgui_chart_view_t *view,
                         rmgui_rect_t rect)
{
    int64_t span = (int64_t)view->v1 - (int64_t)view->v0;
    int64_t down = (int64_t)view->v1 - (int64_t)v;
    return (int64_t)rect.y + down * (int64_t)rect.h / span;
}

/* The rows [top, bot] of the span from value `top_v` down to `bot_v`,
 * with the one-past-the-bottom row of v0 pulled back onto rect's last
 * row. */
static void span_rows(int32_t top_v, int32_t bot_v,
                      const rmgui_chart_view_t *view, rmgui_rect_t rect,
                      int64_t *top, int64_t *bot)
{
    int64_t bottom = (int64_t)rect.y + rect.h - 1;

    *top = value_row(top_v, view, rect);
    *bot = value_row(bot_v, view, rect);
    if (*top > bottom)
        *top = bottom;
    if (*bot > bottom)
        *bot = bottom;
}

/* Blends `ink` over `r` ∩ `clip`; rmgui_draw_fill_rect refuses empty
 * rects and clips to the fb itself. */
static void paint_rect(rmgui_target_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                       rmgui_color_t ink)
{
    rmgui_draw_fill_rect_to(fb, rmgui_rect_intersect(r, clip), ink);
}

void rmgui_chart_candles_paint_to(rmgui_target_t *fb, rmgui_rect_t rect,
                               rmgui_rect_t clip,
                               const rmgui_chart_view_t *view,
                               const rmgui_style_resolved_t *rs,
                               const rmgui_chart_candle_t *candles,
                               size_t count)
{
    if (fb == NULL || rs == NULL || view == NULL || candles == NULL ||
        count == 0 || rect.w <= 0 || rect.h <= 0 ||
        view->v0 >= view->v1 || view->t0 >= view->t1)
        return;

    /* Slot i starts at rect.x + i*rect.w/count and is rect.w/count px
     * wide; the body gives up one gap pixel when slots are wider than a
     * pixel, and a count above rect.w still paints 1px columns. */
    int64_t slot_w = (int64_t)rect.w / (int64_t)count;
    int64_t body_w = slot_w > 1 ? slot_w - 1 : 1;

    for (size_t i = 0; i < count; ++i) {
        const rmgui_chart_candle_t *c = &candles[i];
        /* The colour rule reads the raw close against the raw open; only
         * the geometry clamps. */
        int up = c->close >= c->open;
        int32_t top_v = clamped(up ? c->close : c->open, view);
        int32_t bot_v = clamped(up ? c->open : c->close, view);
        rmgui_color_t ink = up ? rs->up : rs->down;
        int64_t x = (int64_t)rect.x +
                    (int64_t)i * (int64_t)rect.w / (int64_t)count;
        int64_t top, bot;
        rmgui_rect_t r;

        span_rows(clamped(c->high, view), clamped(c->low, view), view,
                  rect, &top, &bot);
        r.x = (int)(x + body_w / 2);
        r.y = (int)top;
        r.w = 1;
        r.h = (int)(bot - top + 1);
        paint_rect(fb, r, clip, ink);

        span_rows(top_v, bot_v, view, rect, &top, &bot);
        r.x = (int)x;
        r.y = (int)top;
        r.w = (int)body_w;
        r.h = (int)(bot - top + 1);
        paint_rect(fb, r, clip, ink);
    }
}

void rmgui_chart_candles_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                               rmgui_rect_t clip, const rmgui_chart_view_t *view,
                               const rmgui_style_resolved_t *rs,
                               const rmgui_chart_candle_t *candles, size_t count)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_chart_candles_paint_to(&target, rect, clip, view, rs, candles, count);
}

int rmgui_chart_candles_draw(const rmgui_ui_t *ui,
                             const rmgui_chart_candles_view_t *candles,
                             rmgui_rect_t rect)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || candles == NULL || candles->view == NULL ||
        (candles->candles == NULL && candles->count != 0) ||
        candles->view->v0 >= candles->view->v1 || candles->view->t0 >= candles->view->t1 ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_chart_candles_paint_to(ui->target, rect, ui->clip, candles->view, &style,
                                 candles->candles, candles->count);
    return 0;
}
