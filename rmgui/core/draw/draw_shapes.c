/* draw_shapes.c — outlines, fills, lines, gradients, bevels and the
 * anti-aliased shapes (draw.h). */
#include "draw.h"
#include "draw_internal.h"

#include <limits.h>

#include "draw_math.h"

/*
 * The outline of `r` in rmgui_draw_rect's edge ownership, blended at
 * coverage a: `tl` paints the top run and left interior column, `br` the
 * bottom run and right interior column (their own a is not read).
 * Precondition: fb != NULL, r.w > 0, r.h > 0.
 */
static void outline(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_color_t tl,
                    rmgui_color_t br, uint8_t a)
{
    int64_t right = (int64_t)r.x + r.w;
    int64_t bottom = (int64_t)r.y + r.h;
    blend_rect(fb, r.x, r.y, right, (int64_t)r.y + 1, tl.r, tl.g, tl.b, a);
    if (r.h > 1)
        blend_rect(fb, r.x, bottom - 1, right, bottom, br.r, br.g, br.b, a);
    if (r.h > 2) {
        blend_rect(fb, r.x, (int64_t)r.y + 1, (int64_t)r.x + 1, bottom - 1,
                   tl.r, tl.g, tl.b, a);
        if (r.w > 1)
            blend_rect(fb, right - 1, (int64_t)r.y + 1, right, bottom - 1,
                       br.r, br.g, br.b, a);
    }
}

void rmgui_draw_rect(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_color_t color)
{
    if (fb == NULL || rect.w <= 0 || rect.h <= 0 || color.a == 0)
        return;
    outline(fb, rect, color, color, color.a);
}

void rmgui_draw_fill_rect(rmgui_fb_t *fb, rmgui_rect_t rect,
                          rmgui_color_t color)
{
    if (fb == NULL || rect.w <= 0 || rect.h <= 0 || color.a == 0)
        return;
    blend_rect(fb, rect.x, rect.y, (int64_t)rect.x + rect.w,
               (int64_t)rect.y + rect.h, color.r, color.g, color.b, color.a);
}

void rmgui__draw_rounded_clip(rmgui_fb_t *fb, rmgui_rect_t clip,
                               rmgui_rect_t rect, int radius,
                               rmgui_color_t color)
{
    if (fb == NULL || rect.w <= 0 || rect.h <= 0 || color.a == 0)
        return;
    int max_radius = (rect.w < rect.h ? rect.w : rect.h) / 2;
    if (radius > max_radius)
        radius = max_radius;
    if (radius <= 0) {
        rmgui__draw_fill_clip(fb, clip, rect.x, rect.y,
                                (int64_t)rect.x + rect.w,
                                (int64_t)rect.y + rect.h, color);
        return;
    }
    int left, right, top, bottom;
    if (!rmgui__clip_span(rect.x, (int64_t)rect.x + rect.w, clip.x, clip.w,
                         fb->width, &left, &right) ||
        !rmgui__clip_span(rect.y, (int64_t)rect.y + rect.h, clip.y, clip.h,
                         fb->height, &top, &bottom))
        return;
    int64_t radius_sq = (int64_t)radius * radius;
    for (int py = top; py < bottom; ++py) {
        int64_t row = (int64_t)py - rect.y;
        int64_t edge = row < rect.h - 1 - row ? row : rect.h - 1 - row;
        int64_t inset = 0;
        if (edge < radius) {
            int64_t corner_y = radius - edge;
            inset = radius - isqrt_bounded(radius_sq - corner_y * corner_y, radius);
        }
        rmgui__draw_fill_clip(fb, clip, (int64_t)rect.x + inset, py,
                                (int64_t)rect.x + rect.w - inset,
                                (int64_t)py + 1, color);
    }
}

void rmgui_draw_fill_rounded(rmgui_fb_t *fb, rmgui_rect_t rect, int radius,
                             rmgui_color_t color)
{
    if (fb == NULL)
        return;
    rmgui__draw_rounded_clip(fb, (rmgui_rect_t){0, 0, fb->width, fb->height},
                               rect, radius, color);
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
    int lower;
    ptrdiff_t stride;
} line_axis_t;

void rmgui__draw_line_clip(rmgui_fb_t *fb, rmgui_rect_t clip,
                            int x0, int y0, int x1, int y1, rmgui_color_t color)
{
    if (fb == NULL || color.a == 0)
        return;
    int left, right, top, bottom;
    if (!rmgui__clip_span(0, fb->width, clip.x, clip.w, fb->width,
                         &left, &right) ||
        !rmgui__clip_span(0, fb->height, clip.y, clip.h, fb->height,
                         &top, &bottom))
        return;
    ptrdiff_t row_bytes = (ptrdiff_t)fb->width * RMGUI_FB_BYTES_PER_PIXEL;
    line_axis_t ax = {x0, x1 > x0 ? 1 : -1, (int64_t)x1 - x0, right - left,
                      left, RMGUI_FB_BYTES_PER_PIXEL};
    line_axis_t ay = {y0, y1 > y0 ? 1 : -1, (int64_t)y1 - y0, bottom - top,
                      top, row_bytes};
    if (ax.span < 0)
        ax.span = -ax.span;
    if (ay.span < 0)
        ay.span = -ay.span;
    const line_axis_t *major = ax.span >= ay.span ? &ax : &ay;
    const line_axis_t *minor = major == &ax ? &ay : &ax;

    int64_t lo, hi, minor_lo, minor_hi;
    if (!visible_steps(major->start - major->lower, major->sign, major->span,
                       major->limit, &lo, &hi) ||
        !visible_steps(minor->start - minor->lower, minor->sign, minor->span,
                       minor->limit, &minor_lo, &minor_hi))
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
        blend_over(px, color.r, color.g, color.b, color.a);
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

void rmgui_draw_line(rmgui_fb_t *fb, int x0, int y0, int x1, int y1,
                     rmgui_color_t color)
{
    if (fb == NULL)
        return;
    rmgui__draw_line_clip(fb, (rmgui_rect_t){0, 0, fb->width, fb->height},
                            x0, y0, x1, y1, color);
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
        const rmgui_color_t c = (row <= first->row ? first : last)->color;
        rgba[0] = c.r;
        rgba[1] = c.g;
        rgba[2] = c.b;
        return;
    }
    int i = *segment;
    while (i + 2 < n_stops && row >= stops[i + 1].row)
        ++i;
    *segment = i;
    const rmgui_color_t c0 = stops[i].color;
    const rmgui_color_t c1 = stops[i + 1].color;
    int64_t den = (int64_t)stops[i + 1].row - stops[i].row;
    if (den <= 0) {
        rgba[0] = c0.r;
        rgba[1] = c0.g;
        rgba[2] = c0.b;
        return;
    }
    /* 0 <= num < den, so each channel stays between c0 and c1. */
    int64_t num = row - stops[i].row;
    rgba[0] = (uint8_t)(c0.r + (c1.r - c0.r) * num / den);
    rgba[1] = (uint8_t)(c0.g + (c1.g - c0.g) * num / den);
    rgba[2] = (uint8_t)(c0.b + (c1.b - c0.b) * num / den);
}

rmgui_color_t rmgui_draw_vgrad_color(const rmgui_draw_vgrad_stop_t *stops,
                                     int n_stops, int row)
{
    uint8_t rgba[4];
    int segment = 0;
    if (stops == NULL || n_stops <= 0)
        return (rmgui_color_t){0, 0, 0, 0};
    vgrad_color(stops, n_stops, row, &segment, rgba);
    return (rmgui_color_t){rgba[0], rgba[1], rgba[2], rgba[3]};
}

void rmgui__draw_vgrad_clip(rmgui_fb_t *fb, rmgui_rect_t clip,
                             rmgui_rect_t rect,
                             const rmgui_draw_vgrad_stop_t *stops, int n_stops)
{
    int c0, c1, top, bottom;
    if (fb == NULL || rect.w <= 0 || rect.h <= 0 || stops == NULL ||
        n_stops <= 0 ||
        !rmgui__clip_span(rect.x, (int64_t)rect.x + rect.w, clip.x, clip.w,
                         fb->width, &c0, &c1) ||
        !rmgui__clip_span(rect.y, (int64_t)rect.y + rect.h, clip.y, clip.h,
                         fb->height, &top, &bottom))
        return;
    size_t stride = (size_t)fb->width * RMGUI_FB_BYTES_PER_PIXEL;
    uint8_t *out = fb->pixels + (size_t)top * stride +
                   (size_t)c0 * RMGUI_FB_BYTES_PER_PIXEL;
    int segment = 0;
    for (int py = top; py < bottom; ++py, out += stride) {
        uint8_t rgba[4];
        vgrad_color(stops, n_stops, (int64_t)py - rect.y, &segment, rgba);
        fill_rows(out, stride, (size_t)(c1 - c0), 1, rgba);
    }
}

void rmgui_draw_vgrad(rmgui_fb_t *fb, rmgui_rect_t rect,
                      const rmgui_draw_vgrad_stop_t *stops, int n_stops)
{
    if (fb == NULL)
        return;
    rmgui__draw_vgrad_clip(fb, (rmgui_rect_t){0, 0, fb->width, fb->height},
                             rect, stops, n_stops);
}

void rmgui_draw_bevel_raised(rmgui_fb_t *fb, rmgui_rect_t rect,
                             rmgui_color_t light, rmgui_color_t dark)
{
    if (fb == NULL || rect.w <= 0 || rect.h <= 0)
        return;
    outline(fb, rect, light, dark, 255);
}

void rmgui_draw_bevel_recessed(rmgui_fb_t *fb, rmgui_rect_t rect,
                               rmgui_color_t light, rmgui_color_t dark)
{
    if (fb == NULL || rect.w <= 0 || rect.h <= 0)
        return;
    outline(fb, rect, dark, light, 255);
}

/* ------------------------------------------------- anti-aliased shapes */

/* The pixels an anti-aliased shape may paint: clip within fb, half-open. */
typedef struct {
    int64_t x0, y0, x1, y1;
} aa_box_t;

/* An anti-aliased shape's paint; `opaque` is (r, g, b, 255) as a pixel. */
typedef struct {
    rmgui_color_t color;
    rmgui_draw_mode_t mode;
    uint32_t opaque;
} aa_ink_t;

/* Fills box and ink. Returns 0 when the call paints nothing (draw.h's
 * refusals, or clip and fb do not overlap). */
static int aa_begin(const rmgui_fb_t *fb, rmgui_rect_t clip,
                    rmgui_color_t color, rmgui_draw_mode_t mode,
                    aa_box_t *box, aa_ink_t *ink)
{
    if (fb == NULL || fb->pixels == NULL || color.a == 0 ||
        (mode != RMGUI_DRAW_MODE_OVER && mode != RMGUI_DRAW_MODE_ADD))
        return 0;
    int64_t right = (int64_t)clip.x + clip.w, bottom = (int64_t)clip.y + clip.h;
    box->x0 = clip.x > 0 ? clip.x : 0;
    box->y0 = clip.y > 0 ? clip.y : 0;
    box->x1 = right < fb->width ? right : fb->width;
    box->y1 = bottom < fb->height ? bottom : fb->height;
    const uint8_t rgba[4] = {color.r, color.g, color.b, 255};
    ink->color = color;
    ink->mode = mode;
    memcpy(&ink->opaque, rgba, sizeof ink->opaque);
    return box->x0 < box->x1 && box->y0 < box->y1;
}

/* Pixel row y of a shape: row->in and row->out filled for sample columns
 * [k0, k1). */
typedef void aa_spans_fn(const void *shape, int64_t y, int64_t k0, int64_t k1,
                         cover_row_t *row);

/* Paints `row` (spans filled) on pixel row y. Precondition: y in the box
 * the spans were clamped to. */
static void aa_paint_row(rmgui_fb_t *fb, int64_t y, cover_row_t *row,
                         const aa_ink_t *ink)
{
    if (!cover_row_prepare(row))
        return;
    uint8_t *line = fb->pixels + (size_t)y * (size_t)fb->width * RMGUI_FB_BYTES_PER_PIXEL;
    const rmgui_color_t c = ink->color;
    for (int64_t x = row->first; x < row->end;) {
        int coverage;
        int64_t end = cover_run(row, x, &coverage);
        unsigned alpha = (c.a * (unsigned)coverage + COVER_FULL / 2) / COVER_FULL;
        if (alpha != 0 && ink->mode == RMGUI_DRAW_MODE_OVER) {
            blend_rect(fb, x, y, end, y + 1, c.r, c.g, c.b, (uint8_t)alpha);
        } else if (alpha != 0) {
            uint32_t s = premul_scale(ink->opaque, alpha);
            for (uint8_t *px = line + (size_t)x * RMGUI_FB_BYTES_PER_PIXEL;
                 x < end; ++x, px += RMGUI_FB_BYTES_PER_PIXEL) {
                uint32_t d;
                memcpy(&d, px, sizeof d);
                d = premul_add(d, s);
                memcpy(px, &d, sizeof d);
            }
        }
        x = end;
    }
}

/* Paints the rows of `box` within the Q8 rows [top, bottom] of `shape`. */
static void aa_fill(rmgui_fb_t *fb, const aa_box_t *box, const aa_ink_t *ink,
                    int64_t top, int64_t bottom, aa_spans_fn *spans,
                    const void *shape)
{
    int64_t y0 = floor_div(top, COVER_Q8_ONE);
    int64_t y1 = floor_div(bottom, COVER_Q8_ONE) + 1;
    if (y0 < box->y0)
        y0 = box->y0;
    if (y1 > box->y1)
        y1 = box->y1;
    for (int64_t y = y0; y < y1; ++y) {
        cover_row_t row;
        spans(shape, y, box->x0 * COVER_SUB, box->x1 * COVER_SUB, &row);
        aa_paint_row(fb, y, &row, ink);
    }
}

/* A disc less an optional concentric disc, Q8; inner 0 when none. */
typedef struct {
    int64_t cx, cy, outer, inner;
} aa_ring_t;

static void ring_spans(const void *shape, int64_t y, int64_t k0, int64_t k1,
                       cover_row_t *row)
{
    const aa_ring_t *ring = shape;
    cover_disc_spans(&row->in, ring->cx, ring->cy, ring->outer, y, k0, k1);
    if (ring->inner > 0)
        cover_disc_spans(&row->out, ring->cx, ring->cy, ring->inner, y, k0, k1);
    else
        cover_spans_clear(&row->out);
}

static void paint_ring(rmgui_fb_t *fb, const aa_box_t *box, const aa_ink_t *ink,
                       const aa_ring_t *ring)
{
    aa_fill(fb, box, ink, ring->cy - ring->outer, ring->cy + ring->outer,
            ring_spans, ring);
}

void rmgui_draw_aa_disc(rmgui_fb_t *fb, rmgui_rect_t clip,
                        rmgui_draw_point_t centre, int32_t radius_q16,
                        rmgui_color_t color, rmgui_draw_mode_t mode)
{
    rmgui_draw_aa_ring(fb, clip, centre, radius_q16, 0, color, mode);
}

void rmgui_draw_aa_ring(rmgui_fb_t *fb, rmgui_rect_t clip,
                        rmgui_draw_point_t centre, int32_t outer_q16,
                        int32_t inner_q16, rmgui_color_t color,
                        rmgui_draw_mode_t mode)
{
    aa_box_t box;
    aa_ink_t ink;
    aa_ring_t ring = {cover_q8(centre.x_q16), cover_q8(centre.y_q16),
                      cover_q8(outer_q16), cover_q8(inner_q16)};
    if (ring.outer <= 0 || ring.inner >= ring.outer ||
        !aa_begin(fb, clip, color, mode, &box, &ink))
        return;
    paint_ring(fb, &box, &ink, &ring);
}

/* A convex polygon and, for a ROUND line, the discs of radius `radius`
 * about its two ends (radius 0 when none), Q8, within the Q8 box
 * [left, right] x [top, bottom] that paint_hull fills. */
typedef struct {
    cover_polygon_t polygon;
    int64_t ends[2][2];
    int64_t radius;
    int64_t left, top, right, bottom;
} aa_hull_t;

/* The sample rows are hulled before they are clamped to [k0, k1), so the
 * pixels a clip keeps are the ones the unclipped shape paints there. */
static void hull_spans(const void *shape, int64_t y, int64_t k0, int64_t k1,
                       cover_row_t *row)
{
    const aa_hull_t *hull = shape;
    int64_t first = floor_div(hull->left, COVER_STEP);
    int64_t last = floor_div(hull->right, COVER_STEP) + 1;
    cover_polygon_spans(&row->in, &hull->polygon, y, first, last);
    for (int i = 0; i < 2 && hull->radius > 0; ++i) {
        cover_disc_spans(&row->out, hull->ends[i][0], hull->ends[i][1],
                         hull->radius, y, first, last);
        cover_spans_hull(&row->in, &row->out);
    }
    cover_spans_clamp(&row->in, k0, k1);
    cover_spans_clear(&row->out);
}

static void hull_extend(aa_hull_t *hull, int64_t x, int64_t y)
{
    hull->left = x < hull->left ? x : hull->left;
    hull->right = x > hull->right ? x : hull->right;
    hull->top = y < hull->top ? y : hull->top;
    hull->bottom = y > hull->bottom ? y : hull->bottom;
}

/* Line rectangles have only two lower and two upper edges. Prepare their
 * exact quotient/remainder steps once, including when clipping starts
 * partway down the line; do not re-solve 64 edge inequalities per row. */
static void paint_line_hull(rmgui_fb_t *fb, const aa_box_t *box,
                            const aa_ink_t *ink, const aa_hull_t *hull)
{
    int64_t y0 = floor_div(hull->top, COVER_Q8_ONE);
    int64_t y1 = floor_div(hull->bottom, COVER_Q8_ONE) + 1;
    if (y0 < box->y0)
        y0 = box->y0;
    if (y1 > box->y1)
        y1 = box->y1;
    if (y0 >= y1)
        return;
    int64_t first = floor_div(hull->left, COVER_STEP);
    int64_t last = floor_div(hull->right, COVER_STEP) + 1;
    cover_quad_step_t state;
    cover_quad_step_begin(&state, &hull->polygon, y0, first, last);
    for (int64_t y = y0; y < y1; ++y) {
        cover_row_t row;
        cover_quad_step_spans(&state, &row.in, first, last);
        for (int i = 0; i < 2 && hull->radius > 0; ++i) {
            cover_disc_spans(&row.out, hull->ends[i][0], hull->ends[i][1],
                             hull->radius, y, first, last);
            cover_spans_hull(&row.in, &row.out);
        }
        cover_spans_clamp(&row.in, box->x0 * COVER_SUB, box->x1 * COVER_SUB);
        cover_spans_clear(&row.out);
        aa_paint_row(fb, y, &row, ink);
    }
}

/* Axis-aligned BUTT lines are open boxes; their sample columns are
 * independent of y, so even the stepped sloped-edge work is unnecessary. */
static void box_hull_spans(const void *shape, int64_t y,
                           int64_t k0, int64_t k1, cover_row_t *row)
{
    const aa_hull_t *hull = shape;
    cover_box_spans(&row->in, hull->left, hull->right,
                     hull->top, hull->bottom, y, k0, k1);
    cover_spans_clear(&row->out);
}

/* Paints `hull` after bounding its vertices and discs. */
static void paint_hull(rmgui_fb_t *fb, const aa_box_t *box, const aa_ink_t *ink,
                       aa_hull_t *hull)
{
    int64_t v[2];
    hull->left = hull->top = INT64_MAX;
    hull->right = hull->bottom = INT64_MIN;
    for (int i = 0; i < hull->polygon.count; ++i) {
        cover_vertex(&hull->polygon, i, v);
        hull_extend(hull, v[0], v[1]);
    }
    for (int i = 0; i < 2 && hull->radius > 0; ++i) {
        hull_extend(hull, hull->ends[i][0] - hull->radius, hull->ends[i][1] - hull->radius);
        hull_extend(hull, hull->ends[i][0] + hull->radius, hull->ends[i][1] + hull->radius);
    }
    const int64_t (*vertices)[2] = hull->polygon.q8;
    if (vertices != NULL && hull->radius == 0 &&
        (vertices[0][0] == vertices[1][0] || vertices[0][1] == vertices[1][1]))
        aa_fill(fb, box, ink, hull->top, hull->bottom, box_hull_spans, hull);
    else if (vertices != NULL)
        paint_line_hull(fb, box, ink, hull);
    else
        aa_fill(fb, box, ink, hull->top, hull->bottom, hull_spans, hull);
}

void rmgui_draw_aa_polygon(rmgui_fb_t *fb, rmgui_rect_t clip,
                           const rmgui_draw_point_t *points, int count,
                           rmgui_color_t color, rmgui_draw_mode_t mode)
{
    aa_box_t box;
    aa_ink_t ink;
    aa_hull_t hull = {{points, NULL, count, 0}, {{0, 0}, {0, 0}}, 0, 0, 0, 0, 0};
    if (points == NULL || count < 3 || !aa_begin(fb, clip, color, mode, &box, &ink))
        return;
    hull.polygon.orient = cover_polygon_orient(&hull.polygon);
    if (hull.polygon.orient == 0)
        return;
    paint_hull(fb, &box, &ink, &hull);
}

/* round(a / d), halves away from zero. Precondition: d > 0. */
static int64_t div_round_away(int64_t a, int64_t d)
{
    return a >= 0 ? (a + d / 2) / d : -((-a + d / 2) / d);
}

void rmgui_draw_aa_line(rmgui_fb_t *fb, rmgui_rect_t clip,
                        rmgui_draw_point_t from, rmgui_draw_point_t to,
                        int32_t width_q16, rmgui_draw_cap_t cap,
                        rmgui_color_t color, rmgui_draw_mode_t mode)
{
    aa_box_t box;
    aa_ink_t ink;
    int64_t fx = cover_q8(from.x_q16), fy = cover_q8(from.y_q16);
    int64_t tx = cover_q8(to.x_q16), ty = cover_q8(to.y_q16);
    int64_t h = width_q16 > 0 ? ((int64_t)width_q16 + COVER_Q8_ONE) / (2 * COVER_Q8_ONE) : 0;
    if (h == 0 || (cap != RMGUI_DRAW_CAP_BUTT && cap != RMGUI_DRAW_CAP_ROUND) ||
        !aa_begin(fb, clip, color, mode, &box, &ink))
        return;
    if (fx == tx && fy == ty) {
        aa_ring_t dot = {fx, fy, h, 0};
        if (cap == RMGUI_DRAW_CAP_ROUND)
            paint_ring(fb, &box, &ink, &dot);
        return;
    }
    /* The direction scaled by a power of two to a largest component in
     * [2^23, 2^24], so 64 * its length is exact to 2^-29 relative. */
    int64_t ex = tx - fx, ey = ty - fy;
    while ((ex < 0 ? -ex : ex) < ((int64_t)1 << 23) && (ey < 0 ? -ey : ey) < ((int64_t)1 << 23)) {
        ex *= 2;
        ey *= 2;
    }
    int64_t length64 = isqrt_bounded((ex * ex + ey * ey) * 4096, INT_MAX);
    int64_t nx = div_round_away(-ey * h * 64, length64);
    int64_t ny = div_round_away(ex * h * 64, length64);
    const int64_t corners[4][2] = {
        {fx + nx, fy + ny}, {tx + nx, ty + ny}, {tx - nx, ty - ny}, {fx - nx, fy - ny}};
    aa_hull_t hull = {{NULL, corners, 4, 0}, {{fx, fy}, {tx, ty}},
                      cap == RMGUI_DRAW_CAP_ROUND ? h : 0, 0, 0, 0, 0};
    hull.polygon.orient = cover_polygon_orient(&hull.polygon);
    if (hull.polygon.orient == 0)
        return;
    paint_hull(fb, &box, &ink, &hull);
}
