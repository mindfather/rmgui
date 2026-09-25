/* draw_shapes.c — outlines, fills, lines, gradients and bevels (draw.h). */
#include "draw.h"

#include "draw_math.h"

/*
 * The rect (x, y, w, h) outline in rmgui_draw_rect's edge ownership: `tl`
 * paints the top run and left interior column, `br` the bottom run and
 * right interior column. Precondition: w > 0, h > 0.
 */
static void outline(rmgui_fb_t *fb, int x, int y, int w, int h,
                    const uint8_t tl[3], const uint8_t br[3], uint8_t a)
{
    int64_t right = (int64_t)x + w;
    int64_t bottom = (int64_t)y + h;
    blend_rect(fb, x, y, right, (int64_t)y + 1, tl[0], tl[1], tl[2], a);
    if (h > 1)
        blend_rect(fb, x, bottom - 1, right, bottom, br[0], br[1], br[2], a);
    if (h > 2) {
        blend_rect(fb, x, (int64_t)y + 1, (int64_t)x + 1, bottom - 1,
                   tl[0], tl[1], tl[2], a);
        if (w > 1)
            blend_rect(fb, right - 1, (int64_t)y + 1, right, bottom - 1,
                       br[0], br[1], br[2], a);
    }
}

void rmgui_draw_rect(rmgui_fb_t *fb, int x, int y, int w, int h,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (w <= 0 || h <= 0 || a == 0)
        return;
    const uint8_t rgb[3] = {r, g, b};
    outline(fb, x, y, w, h, rgb, rgb, a);
}

void rmgui_draw_fill_rect(rmgui_fb_t *fb, int x, int y, int w, int h,
                    uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (w <= 0 || h <= 0 || a == 0)
        return;
    blend_rect(fb, x, y, (int64_t)x + w, (int64_t)y + h, r, g, b, a);
}

void rmgui_draw_fill_rounded(rmgui_fb_t *fb, int x, int y, int w, int h, int rad,
                       uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (w <= 0 || h <= 0 || a == 0)
        return;
    int max_rad = (w < h ? w : h) / 2;
    if (rad > max_rad)
        rad = max_rad;
    if (rad <= 0) {
        rmgui_draw_fill_rect(fb, x, y, w, h, r, g, b, a);
        return;
    }
    int top, bottom;
    if (!clip_span(y, (int64_t)y + h, fb->height, &top, &bottom))
        return;
    int64_t radius_sq = (int64_t)rad * rad;
    for (int py = top; py < bottom; ++py) {
        int64_t row = (int64_t)py - y;
        int64_t edge = row < h - 1 - row ? row : h - 1 - row;
        int64_t inset = 0;
        if (edge < rad) {
            int64_t corner_y = rad - edge;
            inset = rad - isqrt_bounded(radius_sq - corner_y * corner_y, rad);
        }
        blend_rect(fb, (int64_t)x + inset, py, (int64_t)x + w - inset,
                   (int64_t)py + 1, r, g, b, a);
    }
}

/*
 * floor((a*b + c) / d) exactly, storing the remainder in *rem.
 * Preconditions: 0 < d < 2^35, a < 2^35, b < 2^35, c < 2^35, and the
 * quotient below 2^63. The loop runs at most 2^35 / LINE_CHUNK times.
 */
#define LINE_CHUNK ((uint64_t)1 << 28)
static uint64_t muldiv(uint64_t a, uint64_t b, uint64_t c, uint64_t d,
                       uint64_t *rem)
{
    uint64_t quotient = (a / d) * b + c / d;
    uint64_t remainder = c % d;
    uint64_t a_rem = a % d;
    while (b > 0) {
        uint64_t chunk = b < LINE_CHUNK ? b : LINE_CHUNK;
        uint64_t sum = remainder + a_rem * chunk;
        quotient += sum / d;
        remainder = sum % d;
        b -= chunk;
    }
    *rem = remainder;
    return quotient;
}

/*
 * The steps k in [0, span] for which start + sign*k lies in [0, limit).
 * Returns 1 and stores the inclusive range when non-empty; 0 otherwise.
 */
static int visible_steps(int64_t start, int sign, int64_t span, int limit,
                         int64_t *lo, int64_t *hi)
{
    int64_t first, last;
    if (sign > 0) {
        first = start < 0 ? -start : 0;
        last = (int64_t)limit - 1 - start;
    } else {
        first = start > (int64_t)limit - 1 ? start - ((int64_t)limit - 1) : 0;
        last = start;
    }
    if (last > span)
        last = span;
    if (first > last)
        return 0;
    *lo = first;
    *hi = last;
    return 1;
}

/*
 * One line axis: the start coordinate, the unit step toward the end point,
 * the span |end - start|, the framebuffer extent along it and the pointer
 * step in bytes of one pixel along it.
 */
typedef struct {
    int64_t start;
    int sign;
    int64_t span;
    int limit;
    ptrdiff_t stride;
} line_axis_t;

void rmgui_draw_line(rmgui_fb_t *fb, int x0, int y0, int x1, int y1,
               uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (a == 0)
        return;
    ptrdiff_t row_bytes = (ptrdiff_t)fb->width * RMGUI_FB_BYTES_PER_PIXEL;
    line_axis_t ax = {x0, x1 > x0 ? 1 : -1, (int64_t)x1 - x0, fb->width,
                      RMGUI_FB_BYTES_PER_PIXEL};
    line_axis_t ay = {y0, y1 > y0 ? 1 : -1, (int64_t)y1 - y0, fb->height,
                      row_bytes};
    if (ax.span < 0)
        ax.span = -ax.span;
    if (ay.span < 0)
        ay.span = -ay.span;
    const line_axis_t *major = ax.span >= ay.span ? &ax : &ay;
    const line_axis_t *minor = major == &ax ? &ay : &ax;

    int64_t lo, hi, minor_lo, minor_hi;
    if (!visible_steps(major->start, major->sign, major->span, major->limit,
                       &lo, &hi) ||
        !visible_steps(minor->start, minor->sign, minor->span, minor->limit,
                       &minor_lo, &minor_hi))
        return;
    /* Minor offset at step i: floor((inc*i + span-1) / den), stepped by
     * adding inc to the remainder. */
    uint64_t span = (uint64_t)major->span;
    uint64_t inc = 2 * (uint64_t)minor->span;
    uint64_t den = span > 0 ? 2 * span : 1;
    uint64_t bias = span > 0 ? span - 1 : 0;
    uint64_t unused;
    if (minor_lo > 0) {
        /* First step whose minor offset reaches minor_lo. */
        int64_t first = (int64_t)muldiv(den, (uint64_t)minor_lo - 1,
                                         span + inc, inc, &unused);
        if (first > lo)
            lo = first;
    }
    if ((uint64_t)minor_hi < (uint64_t)minor->span) {
        /* Last step whose minor offset stays at or below minor_hi. */
        int64_t last = (int64_t)muldiv(den, (uint64_t)minor_hi, span + inc,
                                       inc, &unused) - 1;
        if (last < hi)
            hi = last;
    }
    if (lo > hi)
        return;

    uint64_t remainder;
    int64_t minor_offset = (int64_t)muldiv(inc, (uint64_t)lo, bias, den,
                                           &remainder);
    int64_t major_at = major->start + major->sign * lo;
    int64_t minor_at = minor->start + minor->sign * minor_offset;
    int64_t px_x = major == &ax ? major_at : minor_at;
    int64_t px_y = major == &ax ? minor_at : major_at;
    uint8_t *px = fb->pixels + (size_t)px_y * (size_t)row_bytes +
                  (size_t)px_x * RMGUI_FB_BYTES_PER_PIXEL;
    ptrdiff_t major_step = major->sign * major->stride;
    ptrdiff_t minor_step = minor->sign * minor->stride;
    for (int64_t i = lo;; ++i) {
        blend_over(px, r, g, b, a);
        if (i == hi)
            break;
        px += major_step;
        remainder += inc;
        if (remainder >= den) {
            remainder -= den;
            px += minor_step;
        }
    }
}

/*
 * Color of gradient row `row`. *segment is a search hint: 0 on the first
 * call, then the value the previous call left, with `row` never
 * decreasing between calls.
 */
static void vgrad_color(const rmgui_draw_vgrad_stop_t *stops, int n_stops,
                        int64_t row, int *segment, uint8_t rgba[4])
{
    const rmgui_draw_vgrad_stop_t *first = &stops[0];
    const rmgui_draw_vgrad_stop_t *last = &stops[n_stops - 1];
    rgba[3] = 255;
    if (row <= first->row || row >= last->row) {
        const rmgui_draw_vgrad_stop_t *s = row <= first->row ? first : last;
        rgba[0] = s->r;
        rgba[1] = s->g;
        rgba[2] = s->b;
        return;
    }
    int i = *segment;
    while (i + 2 < n_stops && row >= stops[i + 1].row)
        ++i;
    *segment = i;
    const rmgui_draw_vgrad_stop_t *s0 = &stops[i];
    const rmgui_draw_vgrad_stop_t *s1 = &stops[i + 1];
    int64_t den = (int64_t)s1->row - s0->row;
    if (den <= 0) {
        rgba[0] = s0->r;
        rgba[1] = s0->g;
        rgba[2] = s0->b;
        return;
    }
    /* 0 <= num < den, so each channel stays between c0 and c1. */
    int64_t num = row - s0->row;
    rgba[0] = (uint8_t)(s0->r + (s1->r - s0->r) * num / den);
    rgba[1] = (uint8_t)(s0->g + (s1->g - s0->g) * num / den);
    rgba[2] = (uint8_t)(s0->b + (s1->b - s0->b) * num / den);
}

rmgui_color_t rmgui_draw_vgrad_color(const rmgui_draw_vgrad_stop_t *stops,
                                     int n_stops, int row)
{
    uint8_t rgba[4];
    int segment = 0;
    vgrad_color(stops, n_stops, row, &segment, rgba);
    return (rmgui_color_t){rgba[0], rgba[1], rgba[2], rgba[3]};
}

void rmgui_draw_vgrad(rmgui_fb_t *fb, int x, int y, int w, int h,
                const rmgui_draw_vgrad_stop_t *stops, int n_stops)
{
    int c0, c1, top, bottom;
    if (w <= 0 || h <= 0 || stops == NULL || n_stops <= 0 ||
        !clip_span(x, (int64_t)x + w, fb->width, &c0, &c1) ||
        !clip_span(y, (int64_t)y + h, fb->height, &top, &bottom))
        return;
    size_t stride = (size_t)fb->width * RMGUI_FB_BYTES_PER_PIXEL;
    uint8_t *out = fb->pixels + (size_t)top * stride +
                   (size_t)c0 * RMGUI_FB_BYTES_PER_PIXEL;
    int segment = 0;
    for (int py = top; py < bottom; ++py, out += stride) {
        uint8_t rgba[4];
        vgrad_color(stops, n_stops, (int64_t)py - y, &segment, rgba);
        fill_rows(out, stride, (size_t)(c1 - c0), 1, rgba);
    }
}

void rmgui_draw_bevel_raised(rmgui_fb_t *fb, int x, int y, int w, int h,
                       const uint8_t light_rgb[3],
                       const uint8_t dark_rgb[3])
{
    if (w <= 0 || h <= 0 || light_rgb == NULL || dark_rgb == NULL)
        return;
    outline(fb, x, y, w, h, light_rgb, dark_rgb, 255);
}

void rmgui_draw_bevel_recessed(rmgui_fb_t *fb, int x, int y, int w, int h,
                         const uint8_t light_rgb[3],
                         const uint8_t dark_rgb[3])
{
    if (w <= 0 || h <= 0 || light_rgb == NULL || dark_rgb == NULL)
        return;
    outline(fb, x, y, w, h, dark_rgb, light_rgb, 255);
}
