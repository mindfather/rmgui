#include "rmgui_showcase_chrome.h"

#include <limits.h>
#include <string.h>

showcase_chrome_kind_t showcase_chrome_active(void)
{
    const char *name = rmgui_showcase_skin_name(g.skin);
    if (name != NULL && strcmp(name, "lion") == 0)
        return SHOWCASE_CHROME_TIGER;
    if (name != NULL && strcmp(name, "experience") == 0)
        return SHOWCASE_CHROME_VISTA;
    return SHOWCASE_CHROME_LEGACY;
}

static int scaled(int value, int scale)
{
    int64_t n = ((int64_t)value * scale + 50) / 100;
    return n > INT_MAX ? -1 : (int)n;
}

static int valid_spec(const showcase_chrome_spec_t *s)
{
    return s != NULL && s->kind >= SHOWCASE_CHROME_LEGACY &&
        s->kind <= SHOWCASE_CHROME_VISTA && s->scale_percent > 0 &&
        s->proxy_size >= 0 && s->proxy_gap >= 0 && s->trailing_width >= 0;
}

static int rect(rmgui_rect_t *r, int64_t x, int64_t y, int64_t w, int64_t h)
{
    if (x < INT_MIN || x > INT_MAX || y < INT_MIN || y > INT_MAX ||
        w < 0 || w > INT_MAX || h < 0 || h > INT_MAX ||
        x + w > INT_MAX || y + h > INT_MAX)
        return -1;
    *r = (rmgui_rect_t){(int)x, (int)y, (int)w, (int)h};
    return 0;
}

static int reflow_body(const showcase_chrome_spec_t *s, rmgui_window_frame_window_t *w)
{
    int border = scaled(s->kind == SHOWCASE_CHROME_TIGER ? 5 : 6, s->scale_percent);
    int title = scaled(s->kind == SHOWCASE_CHROME_TIGER ? 23 : 24, s->scale_percent);
    int64_t old_border = (int64_t)w->content.x - w->frame.x;
    int64_t old_top = (int64_t)w->content.y - w->frame.y;
    int64_t old_bottom = (int64_t)w->frame.y + w->frame.h - w->content.y - w->content.h;
    int64_t min_w = (int64_t)w->min_frame_w - 2 * old_border + 2 * border;
    int64_t min_h = (int64_t)w->min_frame_h - old_top - old_bottom + 2 * border + title;
    int line = w->title_label.h;
    if (border <= 0 || title <= 0 || old_border < 0 || old_top < 0 ||
        old_bottom < 0 || min_w < 0 || min_w > INT_MAX || min_h < 0 ||
        min_h > INT_MAX || line < 0)
        return -1;
    if (line > title) line = title;
    if (rect(&w->title, (int64_t)w->frame.x + border, (int64_t)w->frame.y + border,
             (int64_t)w->frame.w - 2 * border, title) != 0 ||
        rect(&w->content, (int64_t)w->frame.x + border, (int64_t)w->frame.y + border + title,
             (int64_t)w->frame.w - 2 * border, (int64_t)w->frame.h - 2 * border - title) != 0)
        return -1;
    w->title_label.y = w->title.y + (title - line) / 2;
    if (s->kind == SHOWCASE_CHROME_TIGER)
        w->title_label.y = w->title.y;
    w->title_label.h = line;
    w->min_frame_w = (int)min_w;
    w->min_frame_h = (int)min_h;
    return 0;
}

int showcase_chrome_reflow(const showcase_chrome_spec_t *s,
                           const rmgui_window_frame_window_t *arranged,
                           int title_width, rmgui_window_frame_window_t *out,
                           rmgui_rect_t *proxy)
{
    rmgui_window_frame_window_t w;
    rmgui_rect_t p = {0, 0, 0, 0};
    int tiger, inset, gap, height, pad, i, count = 0;
    int64_t total = 0, x, left, right, width, unit, minimum;
    unsigned bits[3] = {RMGUI_WINDOW_FRAME_CLOSE, RMGUI_WINDOW_FRAME_MINIMIZE,
                        RMGUI_WINDOW_FRAME_MAXIMIZABLE};
    rmgui_rect_t *buttons[3], *faces[3];
    if (!valid_spec(s) || arranged == NULL || out == NULL || title_width < 0 ||
        (s->proxy_size && proxy == NULL))
        return -1;
    w = *arranged;
    if (w.frame.w <= 0 || w.frame.h <= 0 || w.frame.x > INT_MAX - w.frame.w ||
        w.frame.y > INT_MAX - w.frame.h || w.flags > RMGUI_WINDOW_FRAME_FLAGS_ALL ||
        w.maximized > 1 || (w.maximized &&
        (w.flags & (RMGUI_WINDOW_FRAME_RESIZABLE | RMGUI_WINDOW_FRAME_MAXIMIZABLE)) !=
        (RMGUI_WINDOW_FRAME_RESIZABLE | RMGUI_WINDOW_FRAME_MAXIMIZABLE)))
        return -1;
    if (s->kind == SHOWCASE_CHROME_LEGACY || w.card_radius) {
        *out = w;
        if (proxy != NULL) *proxy = p;
        return 0;
    }
    if (reflow_body(s, &w) != 0)
        return -1;
    tiger = s->kind == SHOWCASE_CHROME_TIGER;
    if (!tiger) {
        bits[1] = RMGUI_WINDOW_FRAME_MAXIMIZABLE;
        bits[2] = RMGUI_WINDOW_FRAME_MINIMIZE;
    }
    inset = scaled(tiger ? 7 : 6, s->scale_percent);
    gap = scaled(tiger ? 7 : 0, s->scale_percent);
    height = scaled(tiger ? 14 : 18, s->scale_percent);
    pad = scaled(6, s->scale_percent);
    if (inset < 0 || gap < 0 || height <= 0 || pad < 0 ||
        s->proxy_size > w.title.h || height > w.title.h ||
        (tiger && scaled(5, s->scale_percent) + height > w.frame.h))
        return -1;
    buttons[0] = &w.close_button;
    buttons[1] = tiger ? &w.minimize_button : &w.maximize_button;
    buttons[2] = tiger ? &w.maximize_button : &w.minimize_button;
    faces[0] = &w.close_face;
    faces[1] = tiger ? &w.minimize_face : &w.maximize_face;
    faces[2] = tiger ? &w.maximize_face : &w.minimize_face;
    for (i = 0; i < 3; ++i) {
        int bw = scaled(tiger ? 14 : i == 0 ? 42 : 24, s->scale_percent);
        if (bw <= 0) return -1;
        *buttons[i] = *faces[i] = (rmgui_rect_t){0, 0, 0, 0};
        if (w.flags & bits[i]) { total += bw; ++count; }
    }
    if (count) total += (int64_t)(count - 1) * gap;
    left = (int64_t)w.frame.x + inset;
    right = (int64_t)w.frame.x + w.frame.w - inset - s->trailing_width;
    if (count) {
        if (tiger) left += total + pad;
        else right -= total + pad;
    }
    unit = (int64_t)title_width + (s->proxy_size ? (int64_t)s->proxy_size + s->proxy_gap : 0);
    minimum = 2 * (int64_t)inset + s->trailing_width + total +
              (count ? pad : 0) + unit;
    if (minimum > INT_MAX || right < left ||
        (s->proxy_size && (int64_t)s->proxy_size + s->proxy_gap > right - left))
        return -1;
    x = tiger ? (int64_t)w.frame.x + inset : (int64_t)w.frame.x + w.frame.w - inset;
    for (i = 0; i < 3; ++i) {
        int bw = scaled(tiger ? 14 : i == 0 ? 42 : 24, s->scale_percent);
        int64_t y = (int64_t)w.frame.y + (tiger ? scaled(5, s->scale_percent) : 0);
        if (!(w.flags & bits[i])) continue;
        if (!tiger) x -= bw;
        if (rect(buttons[i], x, y, bw, height) != 0) return -1;
        *faces[i] = *buttons[i];
        x += tiger ? bw + gap : -gap;
    }
    w.control_group = (rmgui_rect_t){0, 0, 0, 0};
    if (count && rect(&w.control_group,
            tiger ? (int64_t)w.frame.x + inset : (int64_t)w.frame.x + w.frame.w - inset - total,
            (int64_t)w.frame.y + (tiger ? scaled(5, s->scale_percent) : 0), total, height) != 0)
        return -1;
    width = unit < right - left ? unit : right - left;
    x = tiger ? (int64_t)w.frame.x + (w.frame.w - width) / 2 : left;
    if (x < left) x = left;
    if (x > right - width) x = right - width;
    if (s->proxy_size) {
        int64_t y = tiger ? (int64_t)w.title_label.y + (w.title_label.h - s->proxy_size) / 2 :
            (int64_t)w.title.y + (w.title.h - s->proxy_size) / 2;
        if (rect(&p, x, y, s->proxy_size, s->proxy_size) != 0) return -1;
        x += (int64_t)s->proxy_size + s->proxy_gap;
    }
    if (rect(&w.title_label, x, w.title_label.y,
             width - (s->proxy_size ? (int64_t)s->proxy_size + s->proxy_gap : 0),
             w.title_label.h) != 0 ||
        rect(&w.drag_handle, left, w.title.y, right - left, w.title.h) != 0)
        return -1;
    w.controls_side = (uint8_t)tiger;
    w.controls_order = (uint8_t)(tiger ? 0 : 1);
    w.title_alignment = (uint8_t)!tiger;
    if (w.min_frame_w < minimum) w.min_frame_w = (int)minimum;
    *out = w;
    if (proxy != NULL) *proxy = p;
    return 0;
}

static int chrome_style(const rmgui_style_resolved_t *style,
                        const showcase_chrome_spec_t *s, rmgui_style_resolved_t *out)
{
    if (style == NULL || !valid_spec(s)) return -1;
    *out = *style;
    if (s->kind != SHOWCASE_CHROME_LEGACY) {
        int tiger = s->kind == SHOWCASE_CHROME_TIGER;
        out->border_width = scaled(tiger ? 5 : 6, s->scale_percent);
        out->min_height = scaled(tiger ? 23 : 24, s->scale_percent);
        out->title_button_size = scaled(tiger ? 14 : 18, s->scale_percent);
        out->close_size = out->minimize_size = out->maximize_size = 0;
        out->title_button_margin_right = 0;
        out->title_button_gap = 0;
        out->close_gap = out->minimize_gap = out->maximize_gap = -1;
        out->title_button_bevel_width = 0;
        if (out->border_width <= 0 || out->min_height <= 0 || out->title_button_size <= 0)
            return -1;
    }
    return 0;
}

int showcase_chrome_arrange(const rmgui_style_resolved_t *style,
                            const showcase_chrome_spec_t *s, rmgui_rect_t frame,
                            int title_width, unsigned flags, int maximized,
                            rmgui_window_frame_window_t *out, rmgui_rect_t *proxy)
{
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t w;
    if (out == NULL || chrome_style(style, s, &rs) != 0 ||
        SHOW(rmgui_window_frame_arrange)(&rs, frame, title_width, flags, maximized, &w) != 0)
        return -1;
    return showcase_chrome_reflow(s, &w, title_width, out, proxy);
}

rmgui_size_t showcase_chrome_measure(const rmgui_style_resolved_t *style,
                                     const showcase_chrome_spec_t *s, int title_width,
                                     rmgui_size_t content, unsigned flags)
{
    rmgui_style_resolved_t rs;
    rmgui_size_t size, zero = {0, 0};
    rmgui_window_frame_window_t w;
    int64_t width;
    int i, count = 0;
    const unsigned bits[3] = {RMGUI_WINDOW_FRAME_CLOSE, RMGUI_WINDOW_FRAME_MINIMIZE,
                              RMGUI_WINDOW_FRAME_MAXIMIZABLE};
    if (chrome_style(style, s, &rs) != 0 || title_width < 0 || content.w < 0 || content.h < 0)
        return zero;
    size = SHOW(rmgui_window_frame_measure)(&rs, title_width, content, flags);
    if (size.w <= 0 || size.h <= 0 || s->kind == SHOWCASE_CHROME_LEGACY) return size;
    width = 2 * (int64_t)scaled(s->kind == SHOWCASE_CHROME_TIGER ? 7 : 6, s->scale_percent) +
            title_width + s->trailing_width + (s->proxy_size ? (int64_t)s->proxy_size + s->proxy_gap : 0);
    for (i = 0; i < 3; ++i) if (flags & bits[i]) {
        width += scaled(s->kind == SHOWCASE_CHROME_TIGER ? 14 : i == 0 ? 42 : 24, s->scale_percent);
        ++count;
    }
    if (count) width += scaled(6, s->scale_percent) +
        (int64_t)(count - 1) * scaled(s->kind == SHOWCASE_CHROME_TIGER ? 7 : 0, s->scale_percent);
    if (width > INT_MAX) return zero;
    if (size.w < width) size.w = (int)width;
    if (showcase_chrome_arrange(style, s, (rmgui_rect_t){0, 0, size.w, size.h},
                               title_width, flags, 0, &w, &(rmgui_rect_t){0,0,0,0}) != 0)
        return zero;
    return size;
}

int showcase_window_arrange(const rmgui_style_resolved_t *style, rmgui_rect_t frame,
                            int title_width, unsigned flags, int maximized,
                            rmgui_window_frame_window_t *out)
{
    showcase_chrome_spec_t s = {showcase_chrome_active(), g.scale_percent, 0, 0, 0};
    return showcase_chrome_arrange(style, &s, frame, title_width, flags, maximized, out, NULL);
}

rmgui_size_t showcase_window_measure(const rmgui_style_resolved_t *style,
                                     int title_width, rmgui_size_t content, unsigned flags)
{
    showcase_chrome_spec_t s = {showcase_chrome_active(), g.scale_percent, 0, 0, 0};
    return showcase_chrome_measure(style, &s, title_width, content, flags);
}
