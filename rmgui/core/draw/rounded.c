#include "rounded.h"

#include <limits.h>
#include <math.h>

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

/* rmgui__paint at `alpha` over [x0, x1) x [y0, y1), already inside fb. */
static void rmgui__paint_span(rmgui_fb_t *fb, int x0, int x1, int y0, int y1,
                              rmgui_color_t color, unsigned alpha,
                              rmgui_draw_mode_t mode)
{
    if (x0 >= x1 || y0 >= y1 || alpha == 0)
        return;
    if (mode == RMGUI_DRAW_MODE_OVER) {
        blend_rect(fb, x0, y0, x1, y1, color.r, color.g, color.b, (uint8_t)alpha);
        return;
    }
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            rmgui__paint(fb, x, y, color, alpha, mode);
}

static int64_t rmgui__floor_div(int64_t a, int64_t b)
{
    int64_t q = a / b;
    return q - (a % b != 0 && a < 0);
}

static int64_t rmgui__max64(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

static int rmgui__clamp_int(int64_t v, int low, int high)
{
    return v < low ? low : v > high ? high : (int)v;
}

/*
 * Pixels whose 16 samples (offsets 8 + 16k in Q8) on one axis lie outside
 * every corner square of the shape on that axis, as [x0, x1) and [y0, y1).
 * A pixel in either range has qx <= 0 or qy <= 0 at every sample, so
 * rmgui__inside reduces to the shape's box there.
 */
typedef struct {
    int64_t x0, x1, y0, y1;
} rmgui__box_t;

static rmgui__box_t rmgui__box(const rmgui__rounded_t *s)
{
    const int64_t *r = s->radius;
    rmgui__box_t b;
    b.x0 = -rmgui__floor_div(8 - s->left - rmgui__max64(r[0], r[3]), 256);
    b.x1 = rmgui__floor_div(s->right - rmgui__max64(r[1], r[2]) - 248, 256) + 1;
    b.y0 = -rmgui__floor_div(8 - s->top - rmgui__max64(r[0], r[1]), 256);
    b.y1 = rmgui__floor_div(s->bottom - rmgui__max64(r[2], r[3]) - 248, 256) + 1;
    return b;
}

/* Samples of pixel p on one axis strictly inside (low, high). */
static int rmgui__axis_samples(int64_t p, int64_t low, int64_t high)
{
    int64_t base = p * 256 + 8;
    int64_t first = rmgui__floor_div(low - base, 16) + 1;
    int64_t last = -rmgui__floor_div(base - high, 16) - 1;
    if (first < 0)
        first = 0;
    if (last > 15)
        last = 15;
    return last >= first ? (int)(last - first + 1) : 0;
}

static int64_t rmgui__min64(int64_t a, int64_t b)
{
    return a < b ? a : b;
}

/* The largest m >= 0 with m * m < r * r - q * q, for 0 < q < r < 2^41. The
 * floating-point root is only an estimate; exact squares settle it. */
static int64_t rmgui__chord(int64_t r, int64_t q)
{
    rmgui__wide_t rr = rmgui__square((uint64_t)r), qq = rmgui__square((uint64_t)q);
    rmgui__wide_t value = {rr.hi - qq.hi - (rr.lo < qq.lo), rr.lo - qq.lo};
    int64_t m = (int64_t)sqrt((double)value.hi * 18446744073709551616.0 + (double)value.lo);
    if (m >= r)
        m = r - 1;
    while (m > 0 && rmgui__compare(rmgui__square((uint64_t)m), value) >= 0)
        --m;
    while (rmgui__compare(rmgui__square((uint64_t)(m + 1)), value) < 0)
        ++m;
    return m;
}

/* Samples sx + 8 + 16i (i = 0..15) in [lo, hi]. */
static unsigned rmgui__samples_between(int64_t sx, int64_t lo, int64_t hi)
{
    int64_t first = -rmgui__floor_div(sx + 8 - lo, 16);
    int64_t last = rmgui__floor_div(hi - sx - 8, 16);
    if (first < 0)
        first = 0;
    if (last > 15)
        last = 15;
    return last >= first ? (unsigned)(last - first + 1) : 0;
}

/*
 * Samples sx + 8 + 16i (i = 0..15) on the sample row y for which
 * rmgui__inside(s, x, y) holds, in closed form: per half of the shape the
 * inside samples are one interval, bounded by the box and, where y lies in
 * the corner's rows, by the corner's chord on that row.
 */
static unsigned rmgui__row_samples(const rmgui__rounded_t *s, int64_t sx, int64_t y)
{
    if (y <= s->top || y >= s->bottom)
        return 0;
    int bottom = 2 * y >= s->top + s->bottom;
    int64_t split = -rmgui__floor_div(-(s->left + s->right), 2);
    unsigned count = 0;
    for (int right = 0; right < 2; ++right) {
        int64_t lo = right ? rmgui__max64(s->left + 1, split) : s->left + 1;
        int64_t hi = right ? s->right - 1 : rmgui__min64(s->right - 1, split - 1);
        int64_t r = s->radius[bottom ? (right ? 2 : 3) : right];
        int64_t qy = bottom ? y - s->bottom + r : s->top + r - y;
        if (qy > 0) {
            int64_t m = qy < r ? rmgui__chord(r, qy) : 0;
            if (right)
                hi = rmgui__min64(hi, s->right - r + m);
            else
                lo = rmgui__max64(lo, s->left + r - m);
        }
        count += rmgui__samples_between(sx, lo, hi);
    }
    return count;
}

/* Inside samples of the pixel at Q8 (sx, sy): 256, 0, or the exact count. */
static unsigned rmgui__fill_coverage(const rmgui__rounded_t *s, int64_t sx, int64_t sy)
{
    if (rmgui__whole_pixel(s, sx, sy))
        return 256;
    if (rmgui__empty_pixel(s, sx, sy))
        return 0;
    unsigned coverage = 0;
    for (int j = 0; j < 16; ++j)
        coverage += rmgui__row_samples(s, sx, sy + 16 * j + 8);
    return coverage;
}

/* Samples inside outer and not inside inner of the pixel at Q8 (sx, sy).
 * Every sample inside inner is inside outer, so rows subtract. */
static unsigned rmgui__stroke_coverage(const rmgui__rounded_t *outer,
                                       const rmgui__rounded_t *inner,
                                       int64_t sx, int64_t sy)
{
    if (rmgui__whole_pixel(inner, sx, sy) || rmgui__empty_pixel(outer, sx, sy))
        return 0;
    int full = rmgui__whole_pixel(outer, sx, sy);
    int empty = rmgui__empty_pixel(inner, sx, sy);
    if (full && empty)
        return 256;
    unsigned coverage = 0;
    for (int j = 0; j < 16; ++j) {
        int64_t py = sy + 16 * j + 8;
        coverage += (full ? 16 : rmgui__row_samples(outer, sx, py)) -
                    (empty ? 0 : rmgui__row_samples(inner, sx, py));
    }
    return coverage;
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
    /* The bounds lie inside rect, so a box pixel is whole. */
    rmgui__box_t box = rmgui__box(&shape);
    int bx0 = rmgui__clamp_int(box.x0, x0, x1);
    int bx1 = rmgui__clamp_int(box.x1, bx0, x1);
    int by0 = rmgui__clamp_int(box.y0, y0, y1);
    int by1 = rmgui__clamp_int(box.y1, by0, y1);
    rmgui__paint_span(fb, x0, x1, by0, by1, color, color.a, mode);
    for (int y = y0; y < y1; ++y) {
        if (y == by0 && by0 < by1) {
            y = by1 - 1;
            continue;
        }
        int64_t sy = (int64_t)y * 256;
        for (int x = x0; x < bx0; ++x)
            rmgui__paint(fb, x, y, color,
                (color.a * rmgui__fill_coverage(&shape, (int64_t)x * 256, sy) + 128) / 256, mode);
        rmgui__paint_span(fb, bx0, bx1, y, y + 1, color, color.a, mode);
        for (int x = bx1; x < x1; ++x)
            rmgui__paint(fb, x, y, color,
                (color.a * rmgui__fill_coverage(&shape, (int64_t)x * 256, sy) + 128) / 256, mode);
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
    int ix0 = rmgui__clamp_int(inner.x, x0, x1), ix1 = rmgui__clamp_int(right, ix0, x1);
    for (int y = y0; y < y1; ++y) {
        if (y >= inner.y && y < bottom) {
            rmgui__paint_span(fb, x0, ix0, y, y + 1, color, color.a, mode);
            rmgui__paint_span(fb, ix1, x1, y, y + 1, color, color.a, mode);
        } else {
            rmgui__paint_span(fb, x0, x1, y, y + 1, color, color.a, mode);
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
    /* Where both shapes reduce to boxes the count is exact in closed form:
     * inner's box lies inside outer's, so outer-not-inner samples number
     * cx(outer) * cy(outer) - cx(inner) * cy(inner). Pixels whose samples
     * are all inside inner have no coverage and are skipped. */
    rmgui__box_t ob = rmgui__box(&outer), ib = rmgui__box(&inner);
    for (int y = y0; y < y1; ++y) {
        int64_t sy = (int64_t)y * 256;
        int oy = y >= ob.y0 && y < ob.y1, iy = y >= ib.y0 && y < ib.y1;
        int cyo = rmgui__axis_samples(y, outer.top, outer.bottom);
        int cyi = rmgui__axis_samples(y, inner.top, inner.bottom);
        int skip0 = x1, skip1 = x1;
        if (oy && iy && cyi == 16) {
            skip0 = rmgui__clamp_int(rmgui__floor_div(inner.left - 8, 256) + 1, x0, x1);
            skip1 = rmgui__clamp_int(-rmgui__floor_div(248 - inner.right, 256), skip0, x1);
        }
        for (int x = x0; x < x1; ++x) {
            if (x == skip0 && skip0 < skip1) {
                x = skip1 - 1;
                continue;
            }
            unsigned coverage;
            if ((oy || (x >= ob.x0 && x < ob.x1)) && (iy || (x >= ib.x0 && x < ib.x1)))
                coverage = (unsigned)(rmgui__axis_samples(x, outer.left, outer.right) * cyo -
                                      rmgui__axis_samples(x, inner.left, inner.right) * cyi);
            else
                coverage = rmgui__stroke_coverage(&outer, &inner, (int64_t)x * 256, sy);
            rmgui__paint(fb, x, y, color, (color.a * coverage + 128) / 256, mode);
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
    rmgui__box_t straight = rmgui__box(&shape);
    int bx0 = rmgui__clamp_int(straight.x0, x0, x1);
    int bx1 = rmgui__clamp_int(straight.x1, bx0, x1);
    int left = rmgui__clamp_int(rect.x, x0, x1);
    int right = rmgui__clamp_int((int64_t)rect.x + rect.w, left, x1);
    for (int y = y0; y < y1; ++y) {
        int64_t cy = (int64_t)y * 256 + 128;
        int span0 = bx0, span1 = bx1;
        if (y >= straight.y0 && y < straight.y1) {
            /* Outside the corner rows, the whole silhouette is interior. */
            span0 = left;
            span1 = right;
        } else if (bx0 < bx1) {
            /* Outside the corner columns, distance depends only on y. */
            int64_t d = rmgui__max64(shape.top - cy, cy - shape.bottom);
            if (d > 0 && d < b)
                rmgui__paint_span(fb, bx0, bx1, y, y + 1, color,
                    rmgui__glow_alpha((uint64_t)b, (uint64_t)d, color.a, denominator), mode);
        }
        for (int x = x0; x < x1; ++x) {
            if (x == span0 && span0 < span1) {
                x = span1 - 1;
                continue;
            }
            int64_t d = rmgui__distance(&shape, (int64_t)x * 256 + 128, cy, b);
            if (d >= 0 && d < b)
                rmgui__paint(fb, x, y, color,
                    rmgui__glow_alpha((uint64_t)b, (uint64_t)d, color.a, denominator), mode);
        }
    }
    return 0;
}
