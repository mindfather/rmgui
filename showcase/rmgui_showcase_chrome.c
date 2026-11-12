#include "rmgui_showcase_chrome.h"

#include <limits.h>
#include <stdlib.h>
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
    int title = s->kind == SHOWCASE_CHROME_TIGER ?
        scaled(24, s->scale_percent) - border : scaled(24, s->scale_percent);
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
    w->title_label.y = s->kind == SHOWCASE_CHROME_VISTA ?
        w->frame.y + (border + title - line) / 2 :
        w->title.y + (title - line) / 2;
    if (s->kind == SHOWCASE_CHROME_TIGER)
        w->title_label.y = w->frame.y + (border + title - line) / 2;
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
    inset = scaled(tiger ? 8 : 6, s->scale_percent);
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
        int64_t y = (int64_t)w.frame.y +
            (tiger ? (w.content.y - w.frame.y - height) / 2 : 0);
        if (!(w.flags & bits[i])) continue;
        if (!tiger) x -= bw;
        if (rect(buttons[i], x, y, bw, height) != 0) return -1;
        *faces[i] = *buttons[i];
        x += tiger ? bw + gap : -gap;
    }
    w.control_group = (rmgui_rect_t){0, 0, 0, 0};
    if (count && rect(&w.control_group,
            tiger ? (int64_t)w.frame.x + inset : (int64_t)w.frame.x + w.frame.w - inset - total,
            (int64_t)w.frame.y + (tiger ? (w.content.y - w.frame.y - height) / 2 : 0),
            total, height) != 0)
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
        out->min_height = tiger ? scaled(24, s->scale_percent) - out->border_width :
            scaled(24, s->scale_percent);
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
    width = 2 * (int64_t)scaled(s->kind == SHOWCASE_CHROME_TIGER ? 8 : 6, s->scale_percent) +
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

static void *glass_scratch;
static size_t glass_capacity;
static struct {
    int width, height, scale, valid;
    rmgui_rect_t clip;
    rmgui_rect_t source;
    uint64_t stamp;
    size_t capacity;
    unsigned char *pixels;
} glass_cache[24];
static uint64_t glass_stamp;
/* A page has at most five desktop windows, one specimen and Settings. */
static struct {
    rmgui_rect_t source;
    rmgui_fb_t fb;
    size_t capacity;
    uint64_t stamp;
} glass_captures[8];

void showcase_chrome_shutdown(void)
{
    free(glass_scratch);
    glass_scratch = NULL;
    glass_capacity = 0;
    for (size_t i = 0; i < sizeof glass_cache / sizeof glass_cache[0]; ++i)
        free(glass_cache[i].pixels);
    memset(glass_cache, 0, sizeof glass_cache);
    glass_stamp = 0;
    for (size_t i = 0; i < sizeof glass_captures / sizeof glass_captures[0]; ++i)
        free(glass_captures[i].fb.pixels);
    memset(glass_captures, 0, sizeof glass_captures);
}

static rmgui_fb_t *vista_capture_storage(rmgui_rect_t source)
{
    size_t slot = 0, bytes = (size_t)source.w * (size_t)source.h * 4;
    if (source.w <= 0 || source.h <= 0) return NULL;
    for (size_t i = 0; i < sizeof glass_captures / sizeof glass_captures[0]; ++i) {
        if (glass_captures[i].stamp &&
            memcmp(&glass_captures[i].source, &source, sizeof source) == 0) {
            slot = i;
            break;
        }
        if (glass_captures[i].stamp < glass_captures[slot].stamp) slot = i;
    }
    if (bytes > glass_captures[slot].capacity) {
        size_t capacity = (bytes + 1024 * 1024 - 1) / (1024 * 1024) * (1024 * 1024);
        unsigned char *grown = realloc(glass_captures[slot].fb.pixels, capacity);
        if (grown == NULL) {
            note_diagnostic("Aero backdrop capture allocation failed");
            return NULL;
        }
        glass_captures[slot].fb.pixels = grown;
        glass_captures[slot].capacity = capacity;
    }
    glass_captures[slot].source = source;
    glass_captures[slot].fb.width = source.w;
    glass_captures[slot].fb.height = source.h;
    glass_captures[slot].stamp = ++glass_stamp;
    return &glass_captures[slot].fb;
}

static int vista_image_blur(rmgui_target_t *target, const rmgui_blur_desc_t *blur,
                            const rmgui_fb_t *backdrop, rmgui_rect_t captured)
{
    rmgui_blur_desc_t local = *blur;
    rmgui_composite_source_t source = {.kind = RMGUI_COMPOSITE_IMAGE,
        .value.image = backdrop};
    local.source_rect.x -= captured.x;
    local.source_rect.y -= captured.y;
    return rmgui_image_blur_to(target, &source, &local, glass_scratch, glass_capacity);
}

static rmgui_rect_t vista_unchanged(size_t slot, const rmgui_blur_desc_t *blur,
    const rmgui_fb_t *fb, rmgui_rect_t captured)
{
    rmgui_rect_t before = glass_cache[slot].source, after = blur->source_rect;
    int support = (g.scale_percent * 3 + 39) / 40;
    rmgui_rect_t overlap = rmgui_rect_intersect(before, after);
    rmgui_rect_t inside = {overlap.x + support, overlap.y + support,
        overlap.w > 2 * support ? overlap.w - 2 * support : 0,
        overlap.h > 2 * support ? overlap.h - 2 * support : 0};
    rmgui_rect_t previous = glass_cache[slot].clip;
    previous.x += before.x; previous.y += before.y;
    inside = rmgui_rect_intersect(inside, previous);
    inside = rmgui_rect_intersect(inside, blur->clip);
    if (inside.w <= 0 || inside.h <= 0) return (rmgui_rect_t){0, 0, 0, 0};
    rmgui_rect_t halo = {inside.x - support, inside.y - support,
        inside.w + 2 * support, inside.h + 2 * support};
    for (int y = halo.y; y < halo.y + halo.h; ++y) {
        const unsigned char *old = glass_cache[slot].pixels +
            ((size_t)(y - before.y) * (size_t)before.w + (size_t)(halo.x - before.x)) * 4;
        const unsigned char *now = fb->pixels +
            ((size_t)(y - captured.y) * (size_t)fb->width + (size_t)(halo.x - captured.x)) * 4;
        if (memcmp(old, now, (size_t)halo.w * 4) != 0)
            return (rmgui_rect_t){0, 0, 0, 0};
    }
    return inside;
}

static void vista_shift(unsigned char *pixels, rmgui_rect_t before,
    rmgui_rect_t after, rmgui_rect_t area)
{
    for (int row = 0; row < area.h; ++row) {
        int y = area.y + (after.y < before.y ? area.h - 1 - row : row);
        memmove(pixels + ((size_t)(y - after.y) * (size_t)after.w +
                (size_t)(area.x - after.x)) * 4,
            pixels + ((size_t)(y - before.y) * (size_t)before.w +
                (size_t)(area.x - before.x)) * 4, (size_t)area.w * 4);
    }
}

static int vista_cached(rmgui_target_t *target, const rmgui_blur_desc_t *blur,
                        const rmgui_fb_t *fb, rmgui_rect_t captured)
{
    rmgui_rect_t r = blur->source_rect;
    rmgui_rect_t clip = {blur->clip.x - r.x, blur->clip.y - r.y,
        blur->clip.w, blur->clip.h};
    size_t bytes = (size_t)r.w * (size_t)r.h * 4;
    size_t slot = 0;
    int equal = 0;
    size_t reusable_slot = 0;
    rmgui_rect_t reuse = {0, 0, 0, 0};
    if (bytes > 2u * 1024u * 1024u) return 0;
    for (size_t i = 0; i < sizeof glass_cache / sizeof glass_cache[0]; ++i) {
        if (glass_cache[i].stamp < glass_cache[slot].stamp) slot = i;
        if (!glass_cache[i].valid || glass_cache[i].scale != g.scale_percent ||
            glass_cache[i].width != r.w || glass_cache[i].height != r.h ||
            memcmp(&glass_cache[i].clip, &clip, sizeof clip) != 0) continue;
        equal = 1;
        for (int y = 0; y < r.h; ++y) {
            const unsigned char *row = fb->pixels +
                ((size_t)(r.y - captured.y + y) * (size_t)fb->width +
                    (size_t)(r.x - captured.x)) * 4;
            if (memcmp(glass_cache[i].pixels + (size_t)y * (size_t)r.w * 4,
                row, (size_t)r.w * 4) != 0) { equal = 0; break; }
        }
        if (equal) { slot = i; break; }
        rmgui_rect_t unchanged = vista_unchanged(i, blur, fb, captured);
        if ((int64_t)unchanged.w * unchanged.h > (int64_t)reuse.w * reuse.h) {
            reusable_slot = i;
            reuse = unchanged;
        }
    }
    if (!equal && reuse.w > 0) slot = reusable_slot;
    if (glass_cache[slot].capacity < bytes * 2) {
        size_t capacity = (bytes * 2 + 65535) / 65536 * 65536;
        unsigned char *grown = realloc(glass_cache[slot].pixels, capacity);
        if (grown == NULL) return 0;
        glass_cache[slot].pixels = grown;
        glass_cache[slot].capacity = capacity;
        equal = 0;
    }
    unsigned char *saved = glass_cache[slot].pixels;
    glass_cache[slot].stamp = ++glass_stamp;
    if (equal) {
        rmgui_fb_t cached = {r.w, r.h, saved + bytes};
        rmgui_fb_composite_to(target, &cached, (rmgui_rect_t){0, 0, r.w, r.h},
            blur->rect, blur->clip, blur->mask, blur->radius, NULL,
            (rmgui_rect_t){0, 0, 0, 0}, 1, blur->tint);
        return 1;
    }
    if (reuse.w > 0)
        vista_shift(saved + bytes, glass_cache[slot].source, r, reuse);
    for (int y = 0; y < r.h; ++y)
        memcpy(saved + (size_t)y * (size_t)r.w * 4,
            fb->pixels + ((size_t)(r.y - captured.y + y) * (size_t)fb->width +
                (size_t)(r.x - captured.x)) * 4,
            (size_t)r.w * 4);
    rmgui_rect_t visible = rmgui_rect_intersect(blur->clip, r);
    const rmgui_rect_t pieces[] = {
        {visible.x, visible.y, visible.w, reuse.w > 0 ? reuse.y - visible.y : visible.h},
        {visible.x, reuse.y + reuse.h, visible.w, visible.y + visible.h - reuse.y - reuse.h},
        {visible.x, reuse.y, reuse.x - visible.x, reuse.h},
        {reuse.x + reuse.w, reuse.y, visible.x + visible.w - reuse.x - reuse.w, reuse.h}
    };
    size_t count = reuse.w > 0 ? 4 : 1;
    for (size_t i = 0; i < count; ++i) {
        rmgui_rect_t piece = pieces[i];
        if (piece.w <= 0 || piece.h <= 0) continue;
        rmgui_blur_desc_t partial = *blur;
        partial.clip = piece;
        if (vista_image_blur(target, &partial, fb, captured) != 0) {
            glass_cache[slot].valid = 0;
            note_diagnostic("Aero backdrop blur refused");
            return 1;
        }
        for (int y = piece.y; y < piece.y + piece.h; ++y) {
            size_t offset = ((size_t)(y - r.y) * (size_t)r.w + (size_t)(piece.x - r.x)) * 4;
            memcpy(saved + bytes + offset, (unsigned char *)glass_scratch + offset,
                (size_t)piece.w * 4);
        }
    }
    if (reuse.w > 0) {
        rmgui_fb_t cached = {r.w, r.h, saved + bytes};
        rmgui_fb_composite_to(target, &cached, (rmgui_rect_t){0, 0, r.w, r.h},
            blur->rect, reuse, blur->mask, blur->radius, NULL,
            (rmgui_rect_t){0, 0, 0, 0}, 1, blur->tint);
    }
    glass_cache[slot].width = r.w;
    glass_cache[slot].height = r.h;
    glass_cache[slot].scale = g.scale_percent;
    glass_cache[slot].clip = clip;
    glass_cache[slot].source = r;
    glass_cache[slot].valid = 1;
    return 1;
}

static void vista_blur_strip(rmgui_target_t *target, rmgui_rect_t frame,
                             rmgui_rect_t strip, rmgui_rect_t clip,
                             const rmgui_fb_t *backdrop, rmgui_rect_t captured)
{
    int support = (g.scale_percent * 3 + 39) / 40;
    rmgui_rect_t visible = rmgui_rect_intersect(strip, clip);
    rmgui_rect_t source = {visible.x - support, visible.y - support,
        visible.w + 2 * support, visible.h + 2 * support};
    source = rmgui_rect_intersect(source, frame);
    source = rmgui_rect_intersect(source, captured);
    clip = rmgui_rect_intersect(clip, strip);
    rmgui_blur_desc_t blur = {
        .source_rect = source, .rect = source, .clip = clip, .mask = frame,
        .sigma = (float)g.scale_percent * 0.025f,
        .radius = scaled(7, g.scale_percent),
        .tint = {255, 255, 255, 255}
    };
    size_t bytes;
    if (source.w <= 0 || source.h <= 0 || clip.w <= 0 || clip.h <= 0) return;
    bytes = rmgui_blur_scratch_size(source.w, source.h, blur.sigma);
    if (target->kind == RMGUI_TARGET_CPU && bytes > glass_capacity) {
        const size_t quantum = 1024u * 1024u;
        size_t capacity = bytes > SIZE_MAX - (quantum - 1) ? 0 :
            (bytes + quantum - 1) / quantum * quantum;
        void *grown = capacity == 0 ? NULL : realloc(glass_scratch, capacity);
        if (grown == NULL) {
            note_diagnostic("Aero glass scratch allocation failed");
            return;
        }
        glass_scratch = grown;
        glass_capacity = capacity;
    }
    exhibit("rmgui_image_blur_to");
    if (target->kind == RMGUI_TARGET_CPU && vista_cached(target, &blur, backdrop, captured)) return;
    if (vista_image_blur(target, &blur, backdrop, captured) != 0)
        note_diagnostic("Aero backdrop blur refused");
}

static void vista_backdrop(rmgui_target_t *target,
                           const rmgui_window_frame_window_t *w, rmgui_rect_t clip)
{
    rmgui_rect_t frame = show_local_rect(target, w->frame);
    rmgui_rect_t c = show_local_rect(target, w->content);
    const rmgui_rect_t strips[] = {
        {frame.x, frame.y, frame.w, c.y - frame.y},
        {frame.x, c.y + c.h, frame.w, frame.y + frame.h - c.y - c.h},
        {frame.x, c.y, c.x - frame.x, c.h},
        {c.x + c.w, c.y, frame.x + frame.w - c.x - c.w, c.h}
    };
    clip = show_scope_clip(target, clip);
    rmgui_rect_t captured = rmgui_rect_intersect(frame,
        (rmgui_rect_t){0, 0, target->width, target->height});
    if (target->kind == RMGUI_TARGET_CPU) {
        int support = (g.scale_percent * 3 + 39) / 40;
        captured = rmgui_rect_intersect(captured, (rmgui_rect_t){
            clip.x - support, clip.y - support, clip.w + 2 * support, clip.h + 2 * support});
    }
    rmgui_fb_t *backdrop = vista_capture_storage(captured);
    if (backdrop == NULL) return;
    exhibit("rmgui_capture_to");
    int imported = anim_capture_backdrop(target, captured, backdrop);
    if (imported) {
        for (size_t i = 0; i < sizeof strips / sizeof strips[0]; ++i)
            vista_blur_strip(target, frame, strips[i], clip, backdrop, captured);
        return;
    }
    if (target->kind == RMGUI_TARGET_RECORD) {
        rmgui_blur_desc_t blur = {.source_rect = captured, .rect = captured, .clip = clip,
            .mask = frame, .sigma = (float)g.scale_percent * 0.025f,
            .radius = scaled(7, g.scale_percent), .tint = {255, 255, 255, 255}};
        exhibit("rmgui_backdrop_blur_to");
        if (rmgui_backdrop_blur_to(target, &blur, NULL, 0) != 0)
            note_diagnostic("Aero backdrop blur refused");
        rmgui_rect_t client = rmgui_rect_intersect(c, captured);
        rmgui_rect_t source = {client.x - captured.x, client.y - captured.y, client.w, client.h};
        if (client.w > 0 && client.h > 0)
            rmgui_fb_blit_filtered_to(target, backdrop, source, client,
                rmgui_rect_intersect(client, clip));
        return;
    }
    for (size_t i = 0; i < sizeof strips / sizeof strips[0]; ++i)
        vista_blur_strip(target, frame, strips[i], clip, backdrop, captured);
}

static void vista_title(rmgui_target_t *target, rmgui_font_t *font,
                         const rmgui_style_resolved_t *rs, rmgui_rect_t label,
                         rmgui_rect_t clip, const char *title, size_t take,
                         int suffix_x, int dx, int dy, rmgui_color_t color)
{
    static const char ellipsis[] = "\xe2\x80\xa6";
    showcase_rmgui_font_draw(font, target, 0, clip, label.x + dx, label.y + dy,
        title, take, rs->font_px, color);
    if (suffix_x >= 0)
        showcase_rmgui_font_draw(font, target, 0, clip,
            label.x + suffix_x + dx, label.y + dy,
            ellipsis, sizeof ellipsis - 1, rs->font_px, color);
}

int showcase_chrome_paint_vista(rmgui_target_t *target, int prepare,
    rmgui_font_t *font, const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window, rmgui_rect_t clip,
    const char *title, const rmgui_window_frame_t *self)
{
    rmgui_window_frame_window_t local;
    rmgui_rect_t ink;
    rmgui_color_t color, halo;
    int radius, dx, dy, suffix_x = -1;
    size_t length, take;
    if (showcase_chrome_active() == SHOWCASE_CHROME_TIGER && window != NULL &&
        window->card_radius == 0) {
        if (prepare) {
            if (font != NULL && title != NULL &&
                rmgui_font_prepare_to(font, target, title, strlen(title), rs->font_px) != 0)
                note_diagnostic("Aqua title preparation failed");
            return 1;
        }
        show_local_window(&local, target, window);
        local.title = (rmgui_rect_t){local.frame.x, local.frame.y,
            local.frame.w, local.content.y - local.frame.y};
        rmgui_window_frame_paint_to(target, font, rs, &local,
            show_scope_clip(target, clip), title, self);
        return 1;
    }
    if (showcase_chrome_active() != SHOWCASE_CHROME_VISTA || window == NULL ||
        window->card_radius != 0) return 0;
    if (prepare) {
        rmgui_rect_t source = rmgui_rect_intersect(show_local_rect(target, window->frame),
            (rmgui_rect_t){0, 0, target->width, target->height});
        if (source.w > 0 && source.h > 0 && vista_capture_storage(source) == NULL)
            rmgui_target_refuse(target, "Aero backdrop capture allocation");
        if (font != NULL &&
            ((title != NULL && rmgui_font_prepare_to(font, target, title, strlen(title), rs->font_px) != 0) ||
             rmgui_font_prepare_to(font, target, "\xe2\x80\xa6", 3, rs->font_px) != 0))
            note_diagnostic("Aero title preparation failed");
        return 1;
    }
    /* Cached client pixels are opaque; only frame paint samples the backdrop. */
    if (!rect_inside(clip, window->content)) vista_backdrop(target, window, clip);
    show_local_window(&local, target, window);
    exhibit("rmgui_window_frame_paint_to");
    rmgui_window_frame_paint_to(target, font, rs, &local,
        show_scope_clip(target, clip), NULL, self);
    {
        rmgui_rect_t c = window->content;
        const rmgui_rect_t edge[] = {
            {c.x - 1, c.y - 1, c.w + 2, 1},
            {c.x - 1, c.y + c.h, c.w + 2, 1},
            {c.x - 1, c.y, 1, c.h},
            {c.x + c.w, c.y, 1, c.h}
        };
        for (size_t i = 0; i < sizeof edge / sizeof edge[0]; ++i)
            showcase_rmgui_draw_fill_rect(target, 0, rmgui_rect_intersect(edge[i], clip),
                (rmgui_color_t){255, 255, 255, 136});
    }
    if (font == NULL || title == NULL) return 1;
    length = strlen(title);
    take = rmgui_font_fit(font, title, length, rs->font_px, window->title_label.w);
    if (take != length) {
        int dots = rmgui_font_measure(font, "\xe2\x80\xa6", 3, rs->font_px);
        take = rmgui_font_fit(font, title, length, rs->font_px,
            window->title_label.w > dots ? window->title_label.w - dots : 0);
        if (dots <= window->title_label.w)
            suffix_x = rmgui_font_measure(font, title, take, rs->font_px);
    }
    ink = window->title_label;
    radius = scaled(2, g.scale_percent);
    ink.x -= radius; ink.y -= radius;
    ink.w += 2 * radius; ink.h += 2 * radius;
    ink = rmgui_rect_intersect(ink, clip);
    if (ink.w <= 0 || ink.h <= 0) return 1;
    color = rs->text;
    halo = (54 * color.r + 183 * color.g + 19 * color.b < 128 * 256) ?
        (rmgui_color_t){255, 255, 255, 34} : (rmgui_color_t){0, 0, 0, 34};
    halo.a = (uint8_t)((136 + radius * radius / 2) / (radius * radius));
    for (dy = -radius; dy <= radius; ++dy)
        for (dx = -radius; dx <= radius; ++dx) {
            if ((!dx && !dy) || dx * dx + dy * dy > radius * radius) continue;
            vista_title(target, font, rs, window->title_label, ink,
                title, take, suffix_x, dx, dy, halo);
        }
    vista_title(target, font, rs, window->title_label,
        rmgui_rect_intersect(window->title_label, clip), title, take, suffix_x, 0, 0, color);
    return 1;
}
