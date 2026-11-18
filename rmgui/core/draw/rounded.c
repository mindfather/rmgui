#include "rounded.h"

#include <limits.h>

#include "draw_math.h"

/* Unsigned 128-bit squares of coordinates smaller than 2^41. */
typedef struct { uint64_t hi, lo; } rmgui__wide_t;

static rmgui__wide_t rmgui__square(uint64_t v)
{
    uint64_t a = v >> 32, b = v & UINT32_MAX;
    uint64_t cross = 2 * a * b, low = b * b;
    rmgui__wide_t out = {a * a + (cross >> 32), low + (cross << 32)};
    out.hi += out.lo < low;
    return out;
}

static rmgui__wide_t rmgui__squares(int64_t x, int64_t y)
{
    rmgui__wide_t a = rmgui__square((uint64_t)(x < 0 ? -x : x));
    rmgui__wide_t b = rmgui__square((uint64_t)(y < 0 ? -y : y));
    rmgui__wide_t out = {a.hi + b.hi, a.lo + b.lo};
    out.hi += out.lo < a.lo;
    return out;
}

static int rmgui__compare(rmgui__wide_t a, rmgui__wide_t b)
{
    if (a.hi != b.hi)
        return a.hi > b.hi ? 1 : -1;
    return (a.lo > b.lo) - (a.lo < b.lo);
}

/* Portable 64 x 64 multiplication, and multiplication modulo 2^128.
 * Glow polynomials and their rounding comparisons fit in 126 bits. */
static rmgui__wide_t rmgui__product(uint64_t a, uint64_t b)
{
    uint64_t a0 = a & UINT32_MAX, a1 = a >> 32;
    uint64_t b0 = b & UINT32_MAX, b1 = b >> 32;
    uint64_t t = a0 * b0, w0 = t & UINT32_MAX;
    t = a1 * b0 + (t >> 32);
    uint64_t w1 = t & UINT32_MAX, w2 = t >> 32;
    t = a0 * b1 + w1;
    rmgui__wide_t out = {a1 * b1 + w2 + (t >> 32), (t << 32) + w0};
    return out;
}

static rmgui__wide_t rmgui__scale(rmgui__wide_t value, uint64_t factor)
{
    rmgui__wide_t out = rmgui__product(value.lo, factor);
    out.hi += value.hi * factor;
    return out;
}

typedef struct {
    int64_t left, top, right, bottom, radius[4];
} rmgui__rounded_t;

static rmgui__rounded_t rmgui__geometry(rmgui_rect_t rect,
                                        rmgui_corner_radii_t radii)
{
    int limit = (rect.w < rect.h ? rect.w : rect.h) / 2;
    int values[4] = {radii.top_left, radii.top_right,
                     radii.bottom_right, radii.bottom_left};
    rmgui__rounded_t shape = {(int64_t)rect.x * 256, (int64_t)rect.y * 256,
        ((int64_t)rect.x + rect.w) * 256,
        ((int64_t)rect.y + rect.h) * 256, {0, 0, 0, 0}};
    for (int i = 0; i < 4; ++i)
        shape.radius[i] = (int64_t)(values[i] < 0 ? 0 :
                                    values[i] > limit ? limit : values[i]) * 256;
    return shape;
}

static int64_t rmgui__corner(const rmgui__rounded_t *s, int64_t x, int64_t y,
                             int64_t *qx, int64_t *qy)
{
    int right = 2 * x >= s->left + s->right;
    int bottom = 2 * y >= s->top + s->bottom;
    int corner = bottom ? (right ? 2 : 3) : right;
    int64_t radius = s->radius[corner];
    *qx = right ? x - s->right + radius : s->left + radius - x;
    *qy = bottom ? y - s->bottom + radius : s->top + radius - y;
    return radius;
}

static int rmgui__inside(const rmgui__rounded_t *s, int64_t x, int64_t y)
{
    int64_t dx, dy;
    if (x <= s->left || x >= s->right || y <= s->top || y >= s->bottom)
        return 0;
    int64_t radius = rmgui__corner(s, x, y, &dx, &dy);
    if (dx <= 0 || dy <= 0)
        return 1;
    return rmgui__compare(rmgui__squares(dx, dy),
                           rmgui__square((uint64_t)radius)) < 0;
}

static int rmgui__whole_pixel(const rmgui__rounded_t *s, int64_t x, int64_t y)
{
    return rmgui__inside(s, x + 8, y + 8) &&
           rmgui__inside(s, x + 248, y + 8) &&
           rmgui__inside(s, x + 8, y + 248) &&
           rmgui__inside(s, x + 248, y + 248);
}

static int rmgui__empty_pixel(const rmgui__rounded_t *s, int64_t x, int64_t y)
{
    int64_t cx = (s->left + s->right) / 2;
    int64_t cy = (s->top + s->bottom) / 2;
    int64_t px = cx < x + 8 ? x + 8 : cx > x + 248 ? x + 248 : cx;
    int64_t py = cy < y + 8 ? y + 8 : cy > y + 248 ? y + 248 : cy;
    /* Rounded rectangles are monotone toward their centre on both axes. */
    return !rmgui__inside(s, px, py);
}

static int rmgui__bounds(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t rect,
                         int grow, int *x0, int *y0, int *x1, int *y1)
{
    int64_t left = (int64_t)rect.x - grow, top = (int64_t)rect.y - grow;
    int64_t right = (int64_t)rect.x + rect.w + grow;
    int64_t bottom = (int64_t)rect.y + rect.h + grow;
    if (fb->pixels == NULL || fb->width <= 0 || fb->height <= 0 ||
        rect.w <= 0 || rect.h <= 0 || clip.w <= 0 || clip.h <= 0)
        return 0;
    if (left < clip.x) left = clip.x;
    if (top < clip.y) top = clip.y;
    if (right > (int64_t)clip.x + clip.w) right = (int64_t)clip.x + clip.w;
    if (bottom > (int64_t)clip.y + clip.h) bottom = (int64_t)clip.y + clip.h;
    return clip_span(left, right, fb->width, x0, x1) &&
           clip_span(top, bottom, fb->height, y0, y1);
}

static void rmgui__paint(rmgui_fb_t *fb, int x, int y, rmgui_color_t color,
                         unsigned alpha, rmgui_draw_mode_t mode)
{
    uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
    if (alpha == 0)
        return;
    if (mode == RMGUI_DRAW_MODE_OVER) {
        blend_over(p, color.r, color.g, color.b, (uint8_t)alpha);
    } else {
        unsigned values[4] = {divide_255(color.r * alpha),
            divide_255(color.g * alpha), divide_255(color.b * alpha), alpha};
        for (int i = 0; i < 4; ++i) {
            unsigned sum = p[i] + values[i];
            p[i] = (uint8_t)(sum > 255 ? 255 : sum);
        }
    }
}

int rmgui_rect_inset(rmgui_rect_t rect, rmgui_insets_t insets,
                      rmgui_rect_t *out)
{
    int64_t horizontal = (int64_t)insets.left + insets.right;
    int64_t vertical = (int64_t)insets.top + insets.bottom;
    int64_t x = (int64_t)rect.x + insets.left;
    int64_t y = (int64_t)rect.y + insets.top;
    if (out == NULL || rect.w < 0 || rect.h < 0 ||
        insets.top < 0 || insets.right < 0 ||
        insets.bottom < 0 || insets.left < 0 ||
        horizontal > rect.w || vertical > rect.h ||
        x < INT_MIN || x > INT_MAX || y < INT_MIN || y > INT_MAX)
        return -1;
    *out = (rmgui_rect_t){(int)x, (int)y, rect.w - (int)horizontal,
                          rect.h - (int)vertical};
    return 0;
}

int rmgui_draw_fill_rounded_corners(rmgui_fb_t *fb, rmgui_rect_t clip,
                                     rmgui_rect_t rect,
                                     rmgui_corner_radii_t radii,
                                     rmgui_color_t color,
                                     rmgui_draw_mode_t mode)
{
    int x0, y0, x1, y1;
    if (fb == NULL ||
        (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD))
        return -1;
    if (color.a == 0 || !rmgui__bounds(fb, clip, rect, 0, &x0, &y0, &x1, &y1))
        return 0;
    rmgui__rounded_t shape = rmgui__geometry(rect, radii);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            int64_t sx = (int64_t)x * 256, sy = (int64_t)y * 256;
            unsigned coverage = 256;
            if (!rmgui__whole_pixel(&shape, sx, sy)) {
                if (rmgui__empty_pixel(&shape, sx, sy))
                    continue;
                coverage = 0;
                for (int j = 0; j < 16; ++j)
                    for (int i = 0; i < 16; ++i)
                        coverage += (unsigned)rmgui__inside(&shape,
                            sx + 16 * i + 8, sy + 16 * j + 8);
            }
            rmgui__paint(fb, x, y, color, (color.a * coverage + 128) / 256, mode);
        }
    }
    return 0;
}

int rmgui_draw_border_rect(rmgui_fb_t *fb, rmgui_rect_t clip,
                             rmgui_rect_t rect, rmgui_insets_t widths,
                             rmgui_color_t color, rmgui_draw_mode_t mode)
{
    int x0, y0, x1, y1;
    rmgui_rect_t inner;
    if (fb == NULL ||
        (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD) ||
        rmgui_rect_inset(rect, widths, &inner) != 0)
        return -1;
    if (color.a == 0 || !rmgui__bounds(fb, clip, rect, 0, &x0, &y0, &x1, &y1))
        return 0;
    int64_t right = (int64_t)inner.x + inner.w;
    int64_t bottom = (int64_t)inner.y + inner.h;
    for (int y = y0; y < y1; ++y) {
        int middle = y >= inner.y && y < bottom;
        for (int x = x0; x < x1; ++x) {
            if (middle && x >= inner.x && x < right)
                continue;
            rmgui__paint(fb, x, y, color, color.a, mode);
        }
    }
    return 0;
}

int rmgui_draw_stroke_rounded(rmgui_fb_t *fb, rmgui_rect_t clip,
                               rmgui_rect_t rect, rmgui_corner_radii_t radii,
                               int32_t width_q16, rmgui_color_t color,
                               rmgui_draw_mode_t mode)
{
    int x0, y0, x1, y1;
    int smaller = rect.w < rect.h ? rect.w : rect.h;
    if (fb == NULL || width_q16 <= 0 ||
        (rect.w > 0 && rect.h > 0 && (int64_t)width_q16 > (int64_t)smaller * 32768) ||
        (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD))
        return -1;
    if (color.a == 0 || !rmgui__bounds(fb, clip, rect, 0, &x0, &y0, &x1, &y1))
        return 0;
    rmgui__rounded_t outer = rmgui__geometry(rect, radii), inner = outer;
    int64_t width = ((int64_t)width_q16 + 128) / 256;
    if (width == 0)
        return 0;
    inner.left += width; inner.top += width;
    inner.right -= width; inner.bottom -= width;
    for (int i = 0; i < 4; ++i)
        inner.radius[i] = inner.radius[i] > width ? inner.radius[i] - width : 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            int64_t sx = (int64_t)x * 256, sy = (int64_t)y * 256;
            if (rmgui__whole_pixel(&inner, sx, sy))
                continue;
            if (rmgui__empty_pixel(&outer, sx, sy))
                continue;
            int full = rmgui__whole_pixel(&outer, sx, sy);
            int empty = rmgui__empty_pixel(&inner, sx, sy);
            int coverage = full && empty ? 256 : 0;
            if (!(full && empty))
                for (int j = 0; j < 16; ++j)
                    for (int i = 0; i < 16; ++i) {
                        int64_t px = sx + 16 * i + 8, py = sy + 16 * j + 8;
                        coverage += (full || rmgui__inside(&outer, px, py)) &&
                                    (empty || !rmgui__inside(&inner, px, py));
                    }
            rmgui__paint(fb, x, y, color, (color.a * (unsigned)coverage + 128) / 256, mode);
        }
    }
    return 0;
}

/* Outside distance rounded to Q8; -1 for interior/boundary or beyond B. */
static int64_t rmgui__distance(const rmgui__rounded_t *s,
                               int64_t x, int64_t y, int64_t b)
{
    int64_t qx, qy;
    int64_t radius = rmgui__corner(s, x, y, &qx, &qy);
    if (qx <= 0 || qy <= 0) {
        int64_t d = (qx > qy ? qx : qy) - radius;
        return d > 0 && d < b ? d : -1;
    }
    rmgui__wide_t sum = rmgui__squares(qx, qy);
    if (rmgui__compare(sum, rmgui__square((uint64_t)radius)) <= 0 ||
        rmgui__compare(sum, rmgui__square((uint64_t)(radius + b))) >= 0)
        return -1;
    int64_t low = 0, high = b;
    while (low + 1 < high) {
        int64_t mid = low + (high - low) / 2;
        if (rmgui__compare(rmgui__square((uint64_t)(radius + mid)), sum) <= 0)
            low = mid;
        else
            high = mid;
    }
    if (rmgui__compare(rmgui__squares(2 * qx, 2 * qy),
        rmgui__square((uint64_t)(2 * (radius + low) + 1))) >= 0)
        ++low;
    return low;
}

static unsigned rmgui__glow_alpha(uint64_t b, uint64_t d, unsigned alpha,
                                  rmgui__wide_t denominator)
{
    if (b <= 64 * 256) {
        uint64_t divisor = b * b * b;
        uint64_t numerator = alpha * (b - d) * (b - d) * (b + 2 * d);
        return (unsigned)((numerator + divisor / 2) / divisor);
    }
    rmgui__wide_t numerator = rmgui__scale(
        rmgui__scale(rmgui__square(b - d), b + 2 * d), 2 * alpha);
    unsigned low = 0, high = alpha;
    while (low < high) {
        unsigned mid = low + (high - low) / 2;
        if (rmgui__compare(numerator,
            rmgui__scale(denominator, 2 * mid + 1)) >= 0)
            low = mid + 1;
        else
            high = mid;
    }
    return low;
}

int rmgui_draw_glow_rounded(rmgui_fb_t *fb, rmgui_rect_t clip,
                             rmgui_rect_t rect, rmgui_corner_radii_t radii,
                             int blur, rmgui_color_t color,
                             rmgui_draw_mode_t mode)
{
    int x0, y0, x1, y1;
    if (fb == NULL || blur < 1 ||
        (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD))
        return -1;
    if (color.a == 0 || !rmgui__bounds(fb, clip, rect, blur, &x0, &y0, &x1, &y1))
        return 0;
    rmgui__rounded_t shape = rmgui__geometry(rect, radii);
    int64_t b = (int64_t)blur * 256;
    rmgui__wide_t denominator = rmgui__scale(rmgui__square((uint64_t)b), (uint64_t)b);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            int64_t d = rmgui__distance(&shape, (int64_t)x * 256 + 128,
                                         (int64_t)y * 256 + 128, b);
            if (d < 0 || d >= b)
                continue;
            rmgui__paint(fb, x, y, color,
                rmgui__glow_alpha((uint64_t)b, (uint64_t)d, color.a, denominator), mode);
        }
    return 0;
}
