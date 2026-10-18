/* gradient.c — integer multi-stop gradient composites. */
#include "gradient.h"

#include "draw_math.h"

/* Two's-complement wide arithmetic, also used unsigned for magnitudes.
 * Linear dot products need 81 bits for arbitrary framebuffer coordinates. */
typedef struct { uint64_t hi, lo; } rmgui__gradient_wide_t;

static rmgui__gradient_wide_t rmgui__wide_add(rmgui__gradient_wide_t a,
                                            rmgui__gradient_wide_t b)
{
    rmgui__gradient_wide_t s = {a.hi + b.hi, a.lo + b.lo};
    s.hi += s.lo < a.lo;
    return s;
}

static rmgui__gradient_wide_t rmgui__wide_neg(rmgui__gradient_wide_t a)
{
    rmgui__gradient_wide_t n = {~a.hi, ~a.lo};
    return rmgui__wide_add(n, (rmgui__gradient_wide_t){0, 1});
}

static rmgui__gradient_wide_t rmgui__wide_sub(rmgui__gradient_wide_t a,
                                            rmgui__gradient_wide_t b)
{
    return rmgui__wide_add(a, rmgui__wide_neg(b));
}

static int rmgui__wide_less(rmgui__gradient_wide_t a,
                           rmgui__gradient_wide_t b)
{
    return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo);
}

/* b <= 2^32-1; the product fits in 128 bits. */
static rmgui__gradient_wide_t rmgui__wide_mul(rmgui__gradient_wide_t a,
                                            uint32_t b)
{
    uint64_t low = (a.lo & UINT32_MAX) * b;
    uint64_t high = (a.lo >> 32) * b + (low >> 32);
    return (rmgui__gradient_wide_t){a.hi * b + (high >> 32),
                                   (high << 32) | (uint32_t)low};
}

static rmgui__gradient_wide_t rmgui__wide_product(int64_t a, int64_t b)
{
    uint64_t aa = (uint64_t)(a < 0 ? -a : a);
    uint32_t bb = (uint32_t)(b < 0 ? -b : b);
    rmgui__gradient_wide_t p = rmgui__wide_mul(
        (rmgui__gradient_wide_t){0, aa}, bb);
    return (a < 0) != (b < 0) ? rmgui__wide_neg(p) : p;
}

static int rmgui__gradient_valid(const rmgui_gradient_stop_t *s, int count)
{
    if (s == NULL || count < 1 || count > 16)
        return 0;
    for (int i = 1; i < count; ++i)
        if (s[i].pos < s[i - 1].pos)
            return 0;
    return 1;
}

static rmgui_color_t rmgui__gradient_color(const rmgui_gradient_stop_t *s,
                                          int count, uint16_t pos)
{
    int i = 0;
    if (pos < s[0].pos)
        return s[0].color;
    while (i + 1 < count && s[i + 1].pos <= pos)
        ++i;
    if (i + 1 == count || s[i].pos == pos)
        return s[i].color;
    uint32_t d = s[i + 1].pos - s[i].pos, f = pos - s[i].pos;
    rmgui_color_t a = s[i].color, b = s[i + 1].color;
    uint32_t wa = (d - f) * a.a, wb = f * b.a, alpha = wa + wb;
    if (alpha == 0)
        return (rmgui_color_t){0, 0, 0, 0};
    return (rmgui_color_t){
        (uint8_t)(((uint64_t)wa * a.r + (uint64_t)wb * b.r + alpha / 2) / alpha),
        (uint8_t)(((uint64_t)wa * a.g + (uint64_t)wb * b.g + alpha / 2) / alpha),
        (uint8_t)(((uint64_t)wa * a.b + (uint64_t)wb * b.b + alpha / 2) / alpha),
        (uint8_t)((alpha + d / 2) / d)};
}

rmgui_color_t rmgui_gradient_color(const rmgui_gradient_stop_t *stops,
                                    int n_stops, uint16_t pos)
{
    if (!rmgui__gradient_valid(stops, n_stops))
        return (rmgui_color_t){0, 0, 0, 0};
    return rmgui__gradient_color(stops, n_stops, pos);
}

static void rmgui__gradient_blend(uint8_t *px, rmgui_color_t c,
                                 rmgui_draw_mode_t mode)
{
    if (c.a == 0)
        return;
    if (mode == RMGUI_DRAW_MODE_OVER) {
        blend_over(px, c.r, c.g, c.b, c.a);
    } else {
        uint32_t d, s;
        const uint8_t rgba[4] = {c.r, c.g, c.b, 255};
        memcpy(&d, px, sizeof d);
        memcpy(&s, rgba, sizeof s);
        d = premul_add(d, premul_scale(s, c.a));
        memcpy(px, &d, sizeof d);
    }
}

/* Return -1 for refused arguments, 0 for empty, 1 with visible bounds. */
static int rmgui__gradient_begin(const rmgui_fb_t *fb, rmgui_rect_t clip,
                                 rmgui_rect_t rect,
                                 const rmgui_gradient_stop_t *stops, int count,
                                 rmgui_draw_mode_t mode, int bounds[4])
{
    if (fb == NULL || !rmgui__gradient_valid(stops, count) ||
        (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD))
        return -1;
    if (fb->pixels == NULL || rect.w <= 0 || rect.h <= 0 ||
        clip.w <= 0 || clip.h <= 0)
        return 0;
    int64_t x0 = rect.x > clip.x ? rect.x : clip.x;
    int64_t y0 = rect.y > clip.y ? rect.y : clip.y;
    int64_t x1 = (int64_t)rect.x + rect.w, y1 = (int64_t)rect.y + rect.h;
    int64_t cx1 = (int64_t)clip.x + clip.w, cy1 = (int64_t)clip.y + clip.h;
    if (x1 > cx1) x1 = cx1;
    if (y1 > cy1) y1 = cy1;
    return clip_span(x0, x1, fb->width, &bounds[0], &bounds[2]) &&
           clip_span(y0, y1, fb->height, &bounds[1], &bounds[3]);
}

/* A quotient known to be in [0,65535], with the exact remainder. */
static int64_t rmgui__gradient_div(rmgui__gradient_wide_t n,
                                  rmgui__gradient_wide_t d,
                                  rmgui__gradient_wide_t *rem)
{
    uint32_t q = 0;
    for (uint32_t bit = 32768; bit != 0; bit >>= 1) {
        uint32_t candidate = q | bit;
        if (!rmgui__wide_less(n, rmgui__wide_mul(d, candidate)))
            q = candidate;
    }
    *rem = rmgui__wide_sub(n, rmgui__wide_mul(d, q));
    return q;
}

int rmgui_gradient_linear(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t rect,
                          rmgui_draw_point_t from, rmgui_draw_point_t to,
                          const rmgui_gradient_stop_t *stops, int n_stops,
                          rmgui_draw_mode_t mode)
{
    int bounds[4];
    int64_t dx = (int64_t)to.x_q16 - from.x_q16;
    int64_t dy = (int64_t)to.y_q16 - from.y_q16;
    if (dx == 0 && dy == 0)
        return -1;
    int status = rmgui__gradient_begin(fb, clip, rect, stops, n_stops, mode, bounds);
    if (status <= 0)
        return status;
    rmgui__gradient_wide_t length = rmgui__wide_add(
        rmgui__wide_product(dx, dx), rmgui__wide_product(dy, dy));
    rmgui__gradient_wide_t half = {length.hi >> 1,
                                  (length.lo >> 1) | (length.hi << 63)};
    rmgui__gradient_wide_t step = rmgui__wide_product(65536, dx);
    uint64_t advance = (uint64_t)(dx < 0 ? -dx : dx) * UINT64_C(65536) * 65535;
    uint64_t step_q = length.hi == 0 ? advance / length.lo : 0;
    rmgui__gradient_wide_t step_r = {0, length.hi == 0 ? advance % length.lo : advance};
    for (int y = bounds[1]; y < bounds[3]; ++y) {
        rmgui__gradient_wide_t dot = rmgui__wide_add(
            rmgui__wide_product((int64_t)bounds[0] * 65536 + 32768 - from.x_q16, dx),
            rmgui__wide_product((int64_t)y * 65536 + 32768 - from.y_q16, dy));
        rmgui__gradient_wide_t rem = {0, 0};
        int active = 0;
        int64_t q = 0;
        uint8_t *px = fb->pixels + ((size_t)y * (size_t)fb->width +
                                   (size_t)bounds[0]) * 4;
        for (int x = bounds[0]; x < bounds[2]; ++x, px += 4) {
            uint16_t pos;
            if ((dot.hi >> 63) != 0) {
                pos = 0;
                active = 0;
            } else if (!rmgui__wide_less(dot, length)) {
                pos = 65535;
                active = 0;
            } else {
                if (!active) {
                    q = rmgui__gradient_div(rmgui__wide_add(
                        rmgui__wide_mul(dot, 65535), half), length, &rem);
                } else if (dx >= 0) {
                    q += (int64_t)step_q;
                    rem = rmgui__wide_add(rem, step_r);
                    if (!rmgui__wide_less(rem, length)) {
                        rem = rmgui__wide_sub(rem, length);
                        ++q;
                    }
                } else {
                    q -= (int64_t)step_q;
                    if (rmgui__wide_less(rem, step_r)) {
                        rem = rmgui__wide_add(rem, length);
                        --q;
                    }
                    rem = rmgui__wide_sub(rem, step_r);
                }
                pos = (uint16_t)q;
                active = 1;
            }
            rmgui__gradient_blend(px, rmgui__gradient_color(stops, n_stops, pos), mode);
            dot = rmgui__wide_add(dot, step);
        }
    }
    return 0;
}

int rmgui_gradient_radial(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t rect,
                          rmgui_draw_point_t centre, int32_t radius_x_q16,
                          int32_t radius_y_q16,
                          const rmgui_gradient_stop_t *stops, int n_stops,
                          rmgui_draw_mode_t mode)
{
    int bounds[4];
    if (radius_x_q16 <= 0 || radius_y_q16 <= 0)
        return -1;
    int status = rmgui__gradient_begin(fb, clip, rect, stops, n_stops, mode, bounds);
    if (status <= 0)
        return status;
    int64_t rx = radius_x_q16, ry = radius_y_q16;
    int64_t step_q = INT64_C(4294967296) / rx;
    int64_t step_r = INT64_C(4294967296) % rx;
    for (int y = bounds[1]; y < bounds[3]; ++y) {
        int64_t dy = (int64_t)y * 65536 + 32768 - centre.y_q16;
        int outside_y = dy <= -ry || dy >= ry;
        int64_t ny = outside_y ? 0 : floor_div(dy * 65536 + ry / 2, ry);
        int64_t dx = (int64_t)bounds[0] * 65536 + 32768 - centre.x_q16;
        int64_t nx = 0, rem = 0;
        int active = 0;
        uint8_t *px = fb->pixels + ((size_t)y * (size_t)fb->width +
                                   (size_t)bounds[0]) * 4;
        for (int x = bounds[0]; x < bounds[2]; ++x, px += 4, dx += 65536) {
            uint16_t pos = 65535;
            if (!outside_y && dx > -rx && dx < rx) {
                if (!active) {
                    int64_t numerator = dx * 65536 + rx / 2;
                    nx = floor_div(numerator, rx);
                    rem = numerator - nx * rx;
                } else {
                    nx += step_q;
                    rem += step_r;
                    if (rem >= rx) {
                        rem -= rx;
                        ++nx;
                    }
                }
                active = 1;
                int distance = isqrt_bounded(nx * nx + ny * ny, 92682);
                if (distance < 65536)
                    pos = (uint16_t)(((uint64_t)distance * 65535 + 32768) >> 16);
            } else {
                active = 0;
            }
            rmgui__gradient_blend(px, rmgui__gradient_color(stops, n_stops, pos), mode);
        }
    }
    return 0;
}
