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
    if (s == NULL || count < 1)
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
        (uint8_t)((wa * a.r + wb * b.r + alpha / 2) / alpha),
        (uint8_t)((wa * a.g + wb * b.g + alpha / 2) / alpha),
        (uint8_t)((wa * a.b + wb * b.b + alpha / 2) / alpha),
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
    if (c.a == 255 && mode == RMGUI_DRAW_MODE_OVER) {
        memcpy(px, &c, sizeof c);
        return;
    }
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

/* The largest colour numerator is 65535 * 255 * 255 + alpha / 2,
 * below UINT32_MAX. Equal-alpha segments cancel alpha entirely; their
 * invariant divisor admits an exact reciprocal, including d == 1. */
typedef struct {
    uint32_t d;
    uint64_t reciprocal;
    int index;
} rmgui__gradient_segment_t;

static uint8_t rmgui__gradient_channel(uint32_t n,
                                      const rmgui__gradient_segment_t *segment)
{
    uint32_t q = (uint32_t)((n * segment->reciprocal) >> 32);
    return (uint8_t)(q + (n - q * segment->d >= segment->d));
}

static rmgui_color_t rmgui__gradient_color_fast(const rmgui_gradient_stop_t *s,
    int count, uint16_t pos, rmgui__gradient_segment_t *segment)
{
    int i = 0;
    if (pos < s[0].pos)
        return s[0].color;
    while (i + 1 < count && s[i + 1].pos <= pos)
        ++i;
    if (i + 1 == count || s[i].pos == pos)
        return s[i].color;
    rmgui_color_t a = s[i].color, b = s[i + 1].color;
    if (a.a != b.a)
        return rmgui__gradient_color(s + i, 2, pos);
    if (a.a == 0)
        return (rmgui_color_t){0, 0, 0, 0};
    if (segment->index != i) {
        segment->index = i;
        segment->d = s[i + 1].pos - s[i].pos;
        segment->reciprocal = (UINT64_C(1) << 32) / segment->d;
    }
    uint32_t d = segment->d, f = pos - s[i].pos, g = d - f;
    return (rmgui_color_t){
        rmgui__gradient_channel(g * a.r + f * b.r + d / 2, segment),
        rmgui__gradient_channel(g * a.g + f * b.g + d / 2, segment),
        rmgui__gradient_channel(g * a.b + f * b.b + d / 2, segment), a.a};
}

/* Use a single machine word for ordinary axes, retaining the wide path
 * for extreme coordinates. Dividing both dot and length by a shared
 * power of two is exact, not a Q16 approximation. Only row entry divides;
 * interior pixels advance the rounded quotient and its exact remainder. */
static int rmgui__gradient_linear_narrow(rmgui_fb_t *fb, const int bounds[4],
    rmgui_draw_point_t from, int64_t dx, int64_t dy,
    rmgui__gradient_wide_t length,
    const rmgui_gradient_stop_t *stops, int count, rmgui_draw_mode_t mode)
{
    if (length.hi != 0 || length.lo > UINT64_MAX / 65536)
        return 0;
    int64_t corners[4];
    for (int k = 0; k < 4; ++k) {
        int x = bounds[(k & 1) ? 2 : 0] - ((k & 1) != 0);
        int y = bounds[(k & 2) ? 3 : 1] - ((k & 2) != 0);
        rmgui__gradient_wide_t dot = rmgui__wide_add(
            rmgui__wide_product((int64_t)x * 65536 + 32768 - from.x_q16, dx),
            rmgui__wide_product((int64_t)y * 65536 + 32768 - from.y_q16, dy));
        if (dot.hi == 0 && dot.lo <= INT64_MAX / 2)
            corners[k] = (int64_t)dot.lo;
        else if (dot.hi == UINT64_MAX && ~dot.lo <= INT64_MAX / 2)
            corners[k] = -(int64_t)~dot.lo - 1;
        else
            return 0;
    }
    rmgui__gradient_segment_t segment = {0, 0, -1};
    uint64_t d = length.lo, half = d / 2;
    uint64_t advance = (uint64_t)(dx < 0 ? -dx : dx) * 65536 * 65535;
    int64_t step_q = (int64_t)(advance / d);
    uint64_t step_r = advance % d;
    int64_t row_dot = corners[0], step = dx * 65536;
    for (int y = bounds[1]; y < bounds[3]; ++y, row_dot += dy * 65536) {
        uint8_t *px = fb->pixels + ((size_t)y * (size_t)fb->width +
                                   (size_t)bounds[0]) * 4;
        int64_t dot = row_dot, q = 0;
        uint64_t rem = 0;
        int active = 0;
        if (dx == 0) {
            uint16_t pos = dot <= 0 ? 0 : (uint64_t)dot >= d ? 65535 :
                (uint16_t)(((uint64_t)dot * 65535 + half) / d);
            rmgui_color_t c = rmgui__gradient_color_fast(stops, count, pos, &segment);
            if (mode == RMGUI_DRAW_MODE_OVER)
                blend_rect(fb, bounds[0], y, bounds[2], y + 1, c.r, c.g, c.b, c.a);
            else
                for (int x = bounds[0]; x < bounds[2]; ++x, px += 4)
                    rmgui__gradient_blend(px, c, mode);
            continue;
        }
        for (int x = bounds[0]; x < bounds[2]; ++x, px += 4, dot += step) {
            uint16_t pos;
            if (dot < 0) {
                pos = 0;
                active = 0;
            } else if ((uint64_t)dot >= d) {
                pos = 65535;
                active = 0;
            } else {
                if (!active) {
                    uint64_t n = (uint64_t)dot * 65535 + half;
                    q = (int64_t)(n / d);
                    rem = n % d;
                } else if (dx > 0) {
                    q += step_q;
                    rem += step_r;
                    if (rem >= d) { rem -= d; ++q; }
                } else {
                    q -= step_q;
                    if (rem < step_r) { rem += d; --q; }
                    rem -= step_r;
                }
                pos = (uint16_t)q;
                active = 1;
            }
            rmgui__gradient_blend(px,
                rmgui__gradient_color_fast(stops, count, pos, &segment), mode);
        }
    }
    return 1;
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
    int64_t axis_x = dx, axis_y = dy;
    while (((uint64_t)(dx | dy) & 1u) == 0) {
        dx /= 2;
        dy /= 2;
    }
    rmgui__gradient_wide_t length = rmgui__wide_add(
        rmgui__wide_product(dx, axis_x), rmgui__wide_product(dy, axis_y));
    if (rmgui__gradient_linear_narrow(fb, bounds, from, dx, dy, length,
                                     stops, n_stops, mode))
        return 0;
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

/* Vectoring uses Q32 turns and signed division toward zero. Normalization
 * leaves enough headroom for the CORDIC gain and retains sub-Q16 accuracy. */
static uint16_t rmgui__gradient_angle(int64_t dx, int64_t dy)
{
    static const uint32_t turns[31] = {
        0x20000000, 0x12e4051d, 0x09fb385b, 0x051111d4,
        0x028b0d43, 0x0145d7e1, 0x00a2f61e, 0x00517c55,
        0x0028be53, 0x00145f2f, 0x000a2f98, 0x000517cc,
        0x00028be6, 0x000145f3, 0x0000a2fa, 0x0000517d,
        0x000028be, 0x0000145f, 0x00000a30, 0x00000518,
        0x0000028c, 0x00000146, 0x000000a3, 0x00000051,
        0x00000029, 0x00000014, 0x0000000a, 0x00000005,
        0x00000003, 0x00000001, 0x00000001
    };
    if (dy == 0)
        return dx < 0 ? 32768 : 0;
    if (dx == 0)
        return dy < 0 ? 49152 : 16384;
    int64_t x = dx < 0 ? -dx : dx, y = dy < 0 ? -dy : dy;
    while (x < (INT64_C(1) << 59) && y < (INT64_C(1) << 59)) {
        x *= 2;
        y *= 2;
    }
    int64_t angle = 0;
    for (int i = 0; i < 31 && y != 0; ++i) {
        int64_t shifted_x = x >> i;
        int64_t shifted_y = (y > 0 ? y : -y) >> i;
        /* x stays positive; shifting magnitudes retains truncation to zero. */
        x += shifted_y;
        if (y > 0) {
            y -= shifted_x;
            angle += turns[i];
        } else {
            y += shifted_x;
            angle -= turns[i];
        }
    }
    if (dx < 0)
        angle = INT64_C(2147483648) - angle;
    if (dy < 0)
        angle = -angle;
    return (uint16_t)floor_div(angle + 32768, 65536);
}

int rmgui_gradient_conic(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t rect,
                         rmgui_draw_point_t centre, int32_t angle_q16,
                         const rmgui_gradient_stop_t *stops, int n_stops,
                         rmgui_draw_mode_t mode)
{
    int bounds[4];
    int status = rmgui__gradient_begin(fb, clip, rect, stops, n_stops, mode, bounds);
    if (status <= 0)
        return status;
    for (int y = bounds[1]; y < bounds[3]; ++y) {
        int64_t dy = (int64_t)y * 65536 + 32768 - centre.y_q16;
        uint8_t *px = fb->pixels + ((size_t)y * (size_t)fb->width +
                                   (size_t)bounds[0]) * 4;
        for (int x = bounds[0]; x < bounds[2]; ++x, px += 4) {
            int64_t dx = (int64_t)x * 65536 + 32768 - centre.x_q16;
            uint16_t pos = dx == 0 && dy == 0 ? 0 :
                (uint16_t)((uint32_t)rmgui__gradient_angle(dx, dy) -
                           (uint16_t)angle_q16);
            rmgui__gradient_blend(px, rmgui__gradient_color(stops, n_stops, pos), mode);
        }
    }
    return 0;
}
