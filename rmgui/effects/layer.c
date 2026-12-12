/*
 * layer.c — the direct path, the surface path with its affine composite,
 * and the cached distance-falloff shadow mask of layer.h, generated in
 * tiles when the layer's mask cannot hold it. Integer-only Q16 fixed
 * point: every intermediate that can exceed 31 bits is int64_t, and a
 * value that can be negative is divided through floor_div, never shifted.
 */
#include "layer.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#include "draw_internal.h"
#include "draw_math.h"

#define Q16_ONE RMGUI_MOTION_ONE
#define Q16_HALF (RMGUI_MOTION_ONE / 2)
#define QUARTER_TURN_Q16 16384

/* The scale range layer.h states at rmgui_layer_transform_t. */
#define SCALE_MIN_Q16 (RMGUI_MOTION_ONE / 256)
#define SCALE_MAX_Q16 (64 * RMGUI_MOTION_ONE)

/* The mask margin: the falloff reaches 0 at 3 * blur_px outside the rect. */
#define MASK_MARGIN_PER_BLUR 3

enum { PHASE_IDLE, PHASE_DIRECT, PHASE_SURFACE };

/*
 * The map between the source region [0, w) x [0, h) of a source fb and the
 * destination, in Q16: a source point p lands at cd + R S (p - cs); the
 * destination point q samples cs + D (q - cd), D the floored inverse of R S.
 */
typedef struct {
    int64_t cos_q16, sin_q16, scale_x_q16, scale_y_q16;
    int64_t du_dx, du_dy, dv_dx, dv_dy;
    int64_t cs_x, cs_y, cd_x, cd_y;
    int w, h;
} affine_t;

/* The half-open pixel box [x0, x1) x [y0, y1). */
typedef struct {
    int64_t x0, y0, x1, y1;
} box_t;

/* How a sampled source pixel becomes the premultiplied colour put down. */
typedef struct {
    uint32_t tint_px;  /* opaque tint colour; used when tint_a != 0 */
    unsigned tint_a;   /* 0: the source's own colour; else its alpha is coverage */
    unsigned opacity;  /* 0..255 */
    rmgui_draw_mode_t mode;
} ink_t;

static inline uint32_t load_px(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, sizeof v);
    return v;
}

static inline int is_whole_q16(int64_t v)
{
    return ((uint64_t)v & (uint64_t)(Q16_ONE - 1)) == 0;
}

static int scale_valid(int32_t scale_q16)
{
    return scale_q16 >= SCALE_MIN_Q16 && scale_q16 <= SCALE_MAX_Q16;
}

/* Sample coordinates are uint32_t Q16, including a two-pixel apron. */
static int region_valid(int w, int h, int blur)
{
    int64_t grow = 6 * (int64_t)blur + 2;
    return w > 0 && h > 0 && blur >= 0 &&
           w + grow <= UINT16_MAX && h + grow <= UINT16_MAX;
}

static int transform_valid(const rmgui_layer_transform_t *t)
{
    return scale_valid(t->scale_x_q16) && scale_valid(t->scale_y_q16) &&
           (t->filter == RMGUI_LAYER_FILTER_NEAREST ||
            t->filter == RMGUI_LAYER_FILTER_BILINEAR);
}

static int shadow_valid(const rmgui_layer_shadow_t *s, int max_blur_px)
{
    return s->blur_px >= 0 && s->blur_px <= max_blur_px &&
           s->radii.top_left >= 0 && s->radii.top_right >= 0 &&
           s->radii.bottom_right >= 0 && s->radii.bottom_left >= 0 &&
           (s->mode == RMGUI_DRAW_MODE_OVER || s->mode == RMGUI_DRAW_MODE_ADD);
}

/* A whole-pixel translation at scale 1, rotation 0 (mod a turn), opacity 255. */
static int is_direct(const rmgui_layer_transform_t *t)
{
    return t->scale_x_q16 == Q16_ONE && t->scale_y_q16 == Q16_ONE &&
           is_whole_q16(t->rotation_turns_q16) && is_whole_q16(t->offset_x_q16) &&
           is_whole_q16(t->offset_y_q16) && t->opacity == 255;
}

static int casts_shadow(const rmgui_layer_shadow_t *s)
{
    return s != NULL && s->color.a != 0;
}

/* ------------------------------------------------------------ geometry */

/* The element's map: its surface region [0, w) x [0, h) onto rect. */
static affine_t element_affine(rmgui_rect_t rect, const rmgui_layer_transform_t *t)
{
    affine_t m;
    uint32_t turns = (uint32_t)t->rotation_turns_q16 & 0xFFFFu;
    int64_t inv_x = ((int64_t)1 << 32) / t->scale_x_q16;
    int64_t inv_y = ((int64_t)1 << 32) / t->scale_y_q16;
    m.cos_q16 = rmgui_motion_sine((int32_t)((turns + QUARTER_TURN_Q16) & 0xFFFFu));
    m.sin_q16 = rmgui_motion_sine((int32_t)turns);
    m.scale_x_q16 = t->scale_x_q16;
    m.scale_y_q16 = t->scale_y_q16;
    m.du_dx = floor_div(m.cos_q16 * inv_x, Q16_ONE);
    m.du_dy = floor_div(m.sin_q16 * inv_x, Q16_ONE);
    m.dv_dx = -floor_div(m.sin_q16 * inv_y, Q16_ONE);
    m.dv_dy = floor_div(m.cos_q16 * inv_y, Q16_ONE);
    m.cs_x = (int64_t)rect.w * Q16_HALF + t->pivot_x_q16;
    m.cs_y = (int64_t)rect.h * Q16_HALF + t->pivot_y_q16;
    m.cd_x = (int64_t)rect.x * Q16_ONE + m.cs_x + t->offset_x_q16;
    m.cd_y = (int64_t)rect.y * Q16_ONE + m.cs_y + t->offset_y_q16;
    m.w = rect.w;
    m.h = rect.h;
    return m;
}

/* The shadow mask's map: the element's, over the rect grown by 3 * blur and
 * then moved by the shadow offset in destination pixels. */
static affine_t shadow_affine(affine_t m, const rmgui_layer_shadow_t *s)
{
    int margin = MASK_MARGIN_PER_BLUR * s->blur_px;
    m.w += 2 * margin;
    m.h += 2 * margin;
    m.cs_x += (int64_t)margin * Q16_ONE;
    m.cs_y += (int64_t)margin * Q16_ONE;
    m.cd_x += (int64_t)s->offset_x * Q16_ONE;
    m.cd_y += (int64_t)s->offset_y * Q16_ONE;
    return m;
}

/* Inverse sample coordinate of one axis, at destination offsets dx, dy.
 * Keep the two floors separate, including when bounding a clipped pass. */
static inline int64_t sample_axis(int64_t center, int64_t sx, int64_t sy,
                                  int64_t dx, int64_t dy)
{
    return center + floor_div(sx * dx, Q16_ONE) + floor_div(sy * dy, Q16_ONE);
}

static int is_translation(const affine_t *m)
{
    return m->du_dx == Q16_ONE && m->dv_dy == Q16_ONE && m->du_dy == 0 &&
           m->dv_dx == 0 && is_whole_q16(m->cs_x - m->cd_x) &&
           is_whole_q16(m->cs_y - m->cd_y);
}

/* The destination pixels whose centres lie in the bounding box of the
 * source region grown by one source pixel, mapped forward. */
static box_t affine_box(const affine_t *m)
{
    int64_t min_x = INT64_MAX, min_y = INT64_MAX, max_x = INT64_MIN, max_y = INT64_MIN;
    /* A corner's source x depends on its column alone and y on its row, so
     * the four corners share two of each rotated term. */
    int64_t cx[2], sx[2], sy[2], cy[2];
    for (int side = 0; side < 2; ++side) {
        int64_t qx = (int64_t)(side ? m->w + 1 : -1) * Q16_ONE - m->cs_x;
        int64_t qy = (int64_t)(side ? m->h + 1 : -1) * Q16_ONE - m->cs_y;
        int64_t ux = floor_div(qx * m->scale_x_q16, Q16_ONE);
        int64_t uy = floor_div(qy * m->scale_y_q16, Q16_ONE);
        cx[side] = floor_div(m->cos_q16 * ux, Q16_ONE);
        sx[side] = floor_div(m->sin_q16 * ux, Q16_ONE);
        sy[side] = floor_div(m->sin_q16 * uy, Q16_ONE);
        cy[side] = floor_div(m->cos_q16 * uy, Q16_ONE);
    }
    for (int corner = 0; corner < 4; ++corner) {
        int column = corner & 1, row = (corner >> 1) & 1;
        int64_t px = m->cd_x + cx[column] - sy[row];
        int64_t py = m->cd_y + sx[column] + cy[row];
        min_x = px < min_x ? px : min_x;
        max_x = px > max_x ? px : max_x;
        min_y = py < min_y ? py : min_y;
        max_y = py > max_y ? py : max_y;
    }
    box_t box;
    box.x0 = -floor_div(Q16_HALF - min_x, Q16_ONE);
    box.y0 = -floor_div(Q16_HALF - min_y, Q16_ONE);
    box.x1 = floor_div(max_x - Q16_HALF, Q16_ONE) + 1;
    box.y1 = floor_div(max_y - Q16_HALF, Q16_ONE) + 1;
    return box;
}

static box_t box_join(box_t a, box_t b)
{
    a.x0 = b.x0 < a.x0 ? b.x0 : a.x0;
    a.y0 = b.y0 < a.y0 ? b.y0 : a.y0;
    a.x1 = b.x1 > a.x1 ? b.x1 : a.x1;
    a.y1 = b.y1 > a.y1 ? b.y1 : a.y1;
    return a;
}

/* box inside clip and inside [0, width) x [0, height); may come out empty. */
static box_t box_clip(box_t box, rmgui_rect_t clip, int width, int height)
{
    int64_t x0 = clip.x > 0 ? clip.x : 0, y0 = clip.y > 0 ? clip.y : 0;
    int64_t x1 = (int64_t)clip.x + clip.w, y1 = (int64_t)clip.y + clip.h;
    x1 = x1 < width ? x1 : width;
    y1 = y1 < height ? y1 : height;
    box.x0 = box.x0 > x0 ? box.x0 : x0;
    box.y0 = box.y0 > y0 ? box.y0 : y0;
    box.x1 = box.x1 < x1 ? box.x1 : x1;
    box.y1 = box.y1 < y1 ? box.y1 : y1;
    return box;
}

static int clamp_int(int64_t v)
{
    return v < INT_MIN ? INT_MIN : v > INT_MAX ? INT_MAX : (int)v;
}

/* box as a rect. An edge beyond the int range saturates; a span still
 * wider than INT_MAX starts at 0 instead, since no fb pixel lies below 0. */
static rmgui_rect_t rect_from_box(box_t box)
{
    rmgui_rect_t r;
    int64_t x0 = clamp_int(box.x0), y0 = clamp_int(box.y0);
    int64_t x1 = clamp_int(box.x1), y1 = clamp_int(box.y1);
    x0 = x1 - x0 > INT_MAX ? 0 : x0;
    y0 = y1 - y0 > INT_MAX ? 0 : y0;
    r.x = (int)x0;
    r.y = (int)y0;
    r.w = x1 > x0 ? (int)(x1 - x0) : 0;
    r.h = y1 > y0 ? (int)(y1 - y0) : 0;
    return r;
}

/* ------------------------------------------------------------ composite */

static inline uint32_t shade(uint32_t sp, const ink_t *ink)
{
    if (ink->tint_a != 0) {
        unsigned m = divide_255(premul_alpha(sp) * ink->tint_a);
        if (ink->opacity != 255)
            m = divide_255(m * ink->opacity);
        return premul_scale(ink->tint_px, m);
    }
    return ink->opacity == 255 ? sp : premul_scale(sp, ink->opacity);
}

/* An opaque source put OVER replaces the destination: premul_over(d, s)
 * is s + premul_scale(d, 0) = s. */
static inline void put(uint8_t *px, uint32_t sp, rmgui_draw_mode_t mode)
{
    uint32_t d;
    if (sp == 0)
        return;
    if (mode != RMGUI_DRAW_MODE_ADD && premul_alpha(sp) == 255) {
        memcpy(px, &sp, sizeof sp);
        return;
    }
    d = load_px(px);
    d = mode == RMGUI_DRAW_MODE_ADD ? premul_add(d, sp) : premul_over(d, sp);
    memcpy(px, &d, sizeof d);
}

static inline uint32_t tap(const rmgui_fb_t *src, int w, int h, int64_t i, int64_t j)
{
    if (i < 0 || j < 0 || i >= w || j >= h)
        return 0;
    return load_px(src->pixels + ((size_t)j * (size_t)src->width + (size_t)i) * 4u);
}

/*
 * The source colour at (u, v), Q16. Precondition (narrow() in pass_row):
 * NEAREST has 0 <= u < w and 0 <= v < h; BILINEAR has u, v >= -1/2, so the
 * biased coordinates below are non-negative and shift exactly.
 */
static inline uint32_t sample(const rmgui_fb_t *src, int w, int h, int64_t u,
                              int64_t v, rmgui_layer_filter_t filter)
{
    if (filter == RMGUI_LAYER_FILTER_NEAREST)
        return load_px(src->pixels +
                       ((size_t)(v >> 16) * (size_t)src->width + (size_t)(u >> 16)) * 4u);
    int64_t bu = u + Q16_HALF, bv = v + Q16_HALF;
    int64_t i0 = (bu >> 16) - 1, j0 = (bv >> 16) - 1;
    unsigned fx = (unsigned)(bu >> 8) & 255u, fy = (unsigned)(bv >> 8) & 255u;
    uint32_t p00, p10, p01, p11;
    if (i0 >= 0 && j0 >= 0 && i0 + 1 < w && j0 + 1 < h) {
        const uint8_t *p = src->pixels + ((size_t)j0 * (size_t)src->width + (size_t)i0) * 4u;
        size_t stride = (size_t)src->width * 4u;
        p00 = load_px(p);
        p10 = load_px(p + 4);
        p01 = load_px(p + stride);
        p11 = load_px(p + stride + 4);
    } else {
        p00 = tap(src, w, h, i0, j0);
        p10 = tap(src, w, h, i0 + 1, j0);
        p01 = tap(src, w, h, i0, j0 + 1);
        p11 = tap(src, w, h, i0 + 1, j0 + 1);
    }
    return premul_lerp(premul_lerp(p00, p10, fx), premul_lerp(p01, p11, fx), fy);
}

/* Narrows [*k0, *k1) to the k with lo <= a + k*d < hi. */
static void narrow(int64_t a, int64_t d, int64_t lo, int64_t hi, int64_t *k0, int64_t *k1)
{
    int64_t first, end;
    if (d == 0) {
        if (a < lo || a >= hi)
            *k1 = *k0;
        return;
    }
    if (d > 0) {
        first = -floor_div(a - lo, d);
        end = -floor_div(a - hi, d);
    } else {
        first = floor_div(a - hi, -d) + 1;
        end = floor_div(a - lo, -d) + 1;
    }
    *k0 = first > *k0 ? first : *k0;
    *k1 = end < *k1 ? end : *k1;
}

/* A translation by whole pixels: both filters reduce to a copy of the
 * source pixel (x + tx, y + ty). cover is cover_table()'s for a tinted
 * ink, else NULL. */
static void composite_translate(rmgui_fb_t *dst, box_t box, const rmgui_fb_t *src,
                                const affine_t *m, const ink_t *ink, const uint32_t *cover)
{
    int64_t tx = (m->cs_x - m->cd_x) / Q16_ONE, ty = (m->cs_y - m->cd_y) / Q16_ONE;
    box.x0 = box.x0 > -tx ? box.x0 : -tx;
    box.y0 = box.y0 > -ty ? box.y0 : -ty;
    box.x1 = box.x1 < m->w - tx ? box.x1 : m->w - tx;
    box.y1 = box.y1 < m->h - ty ? box.y1 : m->h - ty;
    if (box.x0 >= box.x1)
        return;
    for (int64_t y = box.y0; y < box.y1; ++y) {
        uint8_t *px = dst->pixels + ((size_t)y * (size_t)dst->width + (size_t)box.x0) * 4u;
        const uint8_t *sp = src->pixels +
            ((size_t)(y + ty) * (size_t)src->width + (size_t)(box.x0 + tx)) * 4u;
        for (int64_t x = box.x0; x < box.x1; ++x, px += 4, sp += 4)
            put(px, cover != NULL ? cover[sp[3]] : shade(load_px(sp), ink), ink->mode);
    }
}

/*
 * A tinted ink reads only the sample's alpha: cover[a] is shade() of every
 * pixel of alpha a.
 */
static void cover_table(const ink_t *ink, uint32_t cover[256])
{
    for (unsigned a = 0; a < 256; ++a) {
        const uint8_t rgba[4] = {0, 0, 0, (uint8_t)a};
        uint32_t px;
        memcpy(&px, rgba, sizeof px);
        cover[a] = shade(px, ink);
    }
}

static inline unsigned lerp_alpha(unsigned a, unsigned b, unsigned f)
{
    return (a * (256u - f) + b * f + 128u) >> 8;
}

/* A column's two alpha taps, in independent 16-bit lanes. */
static inline uint32_t alpha_column(const uint8_t *p, size_t stride)
{
    return p[3] | ((uint32_t)p[stride + 3] << 16);
}

static inline unsigned bilinear_columns(uint32_t a, uint32_t b, unsigned fx, unsigned fy)
{
    /* Horizontal lerp first, rounded separately in each lane. */
    uint32_t h = (a * (256u - fx) + b * fx + 0x00800080u) >> 8;
    return lerp_alpha(h & 255u, h >> 16, fy);
}

/* The alpha lane of sample()'s bilinear blend of the 2x2 taps at p; four
 * equal alphas blend to themselves. */
static inline unsigned bilinear_alpha(const uint8_t *p, size_t stride, unsigned fx, unsigned fy)
{
    unsigned a00 = p[3], a10 = p[7], a01 = p[stride + 3], a11 = p[stride + 7];
    if (a00 == a10 && a00 == a01 && a00 == a11)
        return a00;
    unsigned top = lerp_alpha(a00, a10, fx);
    unsigned bottom = lerp_alpha(a01, a11, fx);
    return lerp_alpha(top, bottom, fy);
}

/* sample()'s bilinear blend of the 2x2 taps at p. Four equal taps blend
 * to themselves: per channel (c * (256 - f) + c * f + 128) >> 8 = c. */
static inline uint32_t bilinear_px(const uint8_t *p, size_t stride, unsigned fx, unsigned fy)
{
    uint32_t p00 = load_px(p), p10 = load_px(p + 4);
    uint32_t p01 = load_px(p + stride), p11 = load_px(p + stride + 4);
    if (p00 == p10 && p00 == p01 && p00 == p11)
        return p00;
    return premul_lerp(premul_lerp(p00, p10, fx), premul_lerp(p01, p11, fx), fy);
}


/*
 * One composite: the source region of m put into dst through m with one
 * ink, inside box (affine_box inside the clip and dst). cover is
 * cover_table()'s for a tinted ink, else NULL. An interior_only pass admits
 * only the samples whose every tap lies inside the region.
 */
typedef struct {
    const rmgui_fb_t *src;
    const affine_t *m;
    rmgui_layer_filter_t filter;
    const ink_t *ink;
    const uint32_t *cover;
    box_t box;
    int interior_only;
} pass_t;

/*
 * One destination row of a pass: columns [a0, a1) sample the source as
 * narrow() admits them; of those, [b0, b1) take every tap inside the
 * region (empty: b0 = b1 = a1). (u, v) is the sample of column box.x0.
 */
typedef struct {
    int64_t a0, a1, b0, b1, u, v;
} row_t;

static pass_t pass_make(const rmgui_fb_t *dst, rmgui_rect_t clip, const rmgui_fb_t *src,
                        const affine_t *m, rmgui_layer_filter_t filter, const ink_t *ink,
                        const uint32_t *cover)
{
    pass_t p;
    p.src = src;
    p.m = m;
    p.filter = filter;
    p.ink = ink;
    p.cover = cover;
    p.box = box_clip(affine_box(m), clip, dst->width, dst->height);
    p.interior_only = 0;
    return p;
}

static int box_empty(box_t box)
{
    return box.x0 >= box.x1 || box.y0 >= box.y1;
}

/* Fills *r for row y; 0 when the row samples nothing. */
static int pass_row(const pass_t *p, int64_t y, row_t *r)
{
    const affine_t *m = p->m;
    if (y < p->box.y0 || y >= p->box.y1)
        return 0;
    int64_t margin = p->filter == RMGUI_LAYER_FILTER_BILINEAR ? Q16_HALF : 0;
    int64_t edge = p->interior_only ? margin : -margin;
    int64_t dy = y * Q16_ONE + Q16_HALF - m->cd_y;
    int64_t dx = p->box.x0 * Q16_ONE + Q16_HALF - m->cd_x;
    int64_t u = sample_axis(m->cs_x, m->du_dx, m->du_dy, dx, dy);
    int64_t v = sample_axis(m->cs_y, m->dv_dx, m->dv_dy, dx, dy);
    int64_t k0 = 0, k1 = p->box.x1 - p->box.x0;
    narrow(u, m->du_dx, edge, (int64_t)m->w * Q16_ONE - edge, &k0, &k1);
    narrow(v, m->dv_dx, edge, (int64_t)m->h * Q16_ONE - edge, &k0, &k1);
    if (k0 >= k1)
        return 0;
    int64_t i0 = k0, i1 = k1;
    if (margin != 0 && !p->interior_only) {
        narrow(u, m->du_dx, margin, (int64_t)m->w * Q16_ONE - margin, &i0, &i1);
        narrow(v, m->dv_dx, margin, (int64_t)m->h * Q16_ONE - margin, &i0, &i1);
        if (i0 >= i1)
            i0 = i1 = k1;
    }
    r->a0 = p->box.x0 + k0;
    r->a1 = p->box.x0 + k1;
    r->b0 = p->box.x0 + i0;
    r->b1 = p->box.x0 + i1;
    r->u = u;
    r->v = v;
    return 1;
}

/* An interior coordinate: biased by 1/2 for BILINEAR as in sample(), so
 * the tap origin (c >> 16) - 1 is >= 0; as is for NEAREST. */
static inline uint32_t interior_coord(int64_t c, rmgui_layer_filter_t filter)
{
    return (uint32_t)(filter == RMGUI_LAYER_FILTER_BILINEAR ? c + Q16_HALF : c);
}

/* sample() at interior coordinates (u, v) of the source pixels. */
static inline uint32_t interior_px(const uint8_t *pixels, size_t stride,
                                   rmgui_layer_filter_t filter, uint32_t u, uint32_t v)
{
    if (filter == RMGUI_LAYER_FILTER_NEAREST)
        return load_px(pixels + (size_t)(v >> 16) * stride + (size_t)(u >> 16) * 4u);
    return bilinear_px(pixels + (size_t)((v >> 16) - 1u) * stride + (size_t)((u >> 16) - 1u) * 4u,
                       stride, (u >> 8) & 255u, (v >> 8) & 255u);
}

/* The alpha of sample() at interior coordinates (u, v) of the source pixels. */
static inline unsigned interior_alpha(const uint8_t *pixels, size_t stride,
                                      rmgui_layer_filter_t filter, uint32_t u, uint32_t v)
{
    if (filter == RMGUI_LAYER_FILTER_NEAREST)
        return pixels[(size_t)(v >> 16) * stride + (size_t)(u >> 16) * 4u + 3u];
    return bilinear_alpha(pixels + (size_t)((v >> 16) - 1u) * stride +
                              (size_t)((u >> 16) - 1u) * 4u,
                          stride, (u >> 8) & 255u, (v >> 8) & 255u);
}

/* Consecutive sample columns share the right-hand taps with their neighbour.
 * A zero fraction reduces the filter to a lerp along just the other axis. */
static void span_shadow_translate(const pass_t *p, const uint8_t *top, size_t stride,
                                  unsigned fx, unsigned fy, uint8_t *px, int64_t count)
{
    const uint32_t *cover = p->cover;
    rmgui_draw_mode_t mode = p->ink->mode;
    if (fx == 0) {
        if (fy == 0) {
            for (int64_t x = 0; x < count; ++x, px += 4, top += 4)
                put(px, cover[top[3]], mode);
        } else {
            for (int64_t x = 0; x < count; ++x, px += 4, top += 4)
                put(px, cover[lerp_alpha(top[3], top[stride + 3], fy)], mode);
        }
    } else if (fy == 0) {
        unsigned left = top[3];
        for (int64_t x = 0; x < count; ++x, px += 4, top += 4) {
            unsigned right = top[7];
            put(px, cover[lerp_alpha(left, right, fx)], mode);
            left = right;
        }
    } else {
        uint32_t left = alpha_column(top, stride);
        for (int64_t x = 0; x < count; ++x, px += 4, top += 4) {
            uint32_t right = alpha_column(top + 4, stride);
            put(px, cover[bilinear_columns(left, right, fx, fy)], mode);
            left = right;
        }
    }
}

/* Puts columns [x0, x1) of row r, all interior, at px (column x0). */
static void span_interior(const pass_t *p, const row_t *r, uint8_t *px, int64_t x0, int64_t x1)
{
    size_t stride = (size_t)p->src->width * 4u;
    uint32_t du = (uint32_t)p->m->du_dx, dv = (uint32_t)p->m->dv_dx;
    uint32_t u = interior_coord(r->u + p->m->du_dx * (x0 - p->box.x0), p->filter);
    uint32_t v = interior_coord(r->v + p->m->dv_dx * (x0 - p->box.x0), p->filter);
    if (p->filter == RMGUI_LAYER_FILTER_BILINEAR &&
        p->m->du_dx == Q16_ONE && p->m->dv_dx == 0) {
        const uint8_t *top = p->src->pixels + (size_t)((v >> 16) - 1u) * stride +
                             (size_t)((u >> 16) - 1u) * 4u;
        unsigned fx = (u >> 8) & 255u, fy = (v >> 8) & 255u;
        if (p->cover != NULL) {
            span_shadow_translate(p, top, stride, fx, fy, px, x1 - x0);
            return;
        }
        if (fx == 0) {
            const uint8_t *bottom = top + stride;
            for (int64_t x = x0; x < x1; ++x, px += 4, top += 4, bottom += 4) {
                uint32_t a = load_px(top), b = load_px(bottom);
                put(px, shade(a == b ? a : premul_lerp(a, b, fy), p->ink), p->ink->mode);
            }
            return;
        }
    }
    if (p->cover != NULL) {
        for (int64_t x = x0; x < x1; ++x, px += 4, u += du, v += dv)
            put(px, p->cover[interior_alpha(p->src->pixels, stride, p->filter, u, v)],
                p->ink->mode);
        return;
    }
    for (int64_t x = x0; x < x1; ++x, px += 4, u += du, v += dv)
        put(px, shade(interior_px(p->src->pixels, stride, p->filter, u, v), p->ink), p->ink->mode);
}

/* Puts columns [x0, x1) of row r through sample(), at px (column x0). */
static void span_edge(const pass_t *p, const row_t *r, uint8_t *px, int64_t x0, int64_t x1)
{
    const affine_t *m = p->m;
    int64_t u = r->u + m->du_dx * (x0 - p->box.x0), v = r->v + m->dv_dx * (x0 - p->box.x0);
    for (int64_t x = x0; x < x1; ++x, px += 4, u += m->du_dx, v += m->dv_dx) {
        uint32_t sp = sample(p->src, m->w, m->h, u, v, p->filter);
        put(px, p->cover != NULL ? p->cover[premul_alpha(sp)] : shade(sp, p->ink), p->ink->mode);
    }
}

/* Puts the columns [x0, x1) of row r that it samples into the dst row
 * whose column 0 is at line. */
static void pass_span(const pass_t *p, const row_t *r, uint8_t *line, int64_t x0, int64_t x1)
{
    int64_t lo = x0 > r->a0 ? x0 : r->a0, hi = x1 < r->b0 ? x1 : r->b0;
    if (lo < hi)
        span_edge(p, r, line + lo * 4, lo, hi);
    lo = x0 > r->b0 ? x0 : r->b0;
    hi = x1 < r->b1 ? x1 : r->b1;
    if (lo < hi)
        span_interior(p, r, line + lo * 4, lo, hi);
    lo = x0 > r->b1 ? x0 : r->b1;
    hi = x1 < r->a1 ? x1 : r->a1;
    if (lo < hi)
        span_edge(p, r, line + lo * 4, lo, hi);
}

/* The columns, from the one sampling interior row coordinate v, whose
 * samples v + k dv keep v >> 16 and so read the same two BILINEAR rows. */
static int64_t same_rows(uint32_t v, int64_t dv)
{
    if (dv > 0)
        return (int64_t)(((((uint64_t)(v >> 16) + 1u) << 16) - v + (uint64_t)dv - 1u) /
                         (uint64_t)dv);
    if (dv < 0)
        return (int64_t)((v & 0xFFFFu) / (uint64_t)-dv + 1u);
    return INT64_MAX;
}

/*
 * A flat run: the BILINEAR sample at interior column coordinate u, stepping
 * du > 0, has its four taps equal to c on source rows top and bottom (at
 * columns i = (u >> 16) - 1 and i + 1), and c shades to the opaque `fill`.
 * Of the next `most` (>= 1) columns, all on the same rows, those whose taps
 * stay inside the run of c on both rows each sample c exactly (four equal
 * taps) and put `fill`, which replaces the destination and whatever a
 * shadow would have put under it. Writes that fill from px and returns
 * their count, >= 1: column k reads source columns ((u + k du) >> 16) - 1
 * and + 1, exact (no interior coordinate wraps).
 */
static int64_t flat_fill(const uint8_t *top, const uint8_t *bottom, uint32_t c, uint32_t fill,
                         uint32_t u, uint32_t du, int64_t most, uint8_t *px)
{
    int64_t end = (int64_t)(u >> 16) + 1;
    int64_t need = (int64_t)(((uint64_t)u + (uint64_t)(most - 1) * du) >> 16) + 1;
    uint64_t n = (uint64_t)most, pair = (uint64_t)c * 0x100000001u;
    /* Scan the run of c on both rows as far as the columns read, two at a time. */
    for (; end + 1 < need; end += 2) {
        uint64_t a, b;
        memcpy(&a, top + end * 4, sizeof a);
        memcpy(&b, bottom + end * 4, sizeof b);
        if (a != pair || b != pair)
            break;
    }
    for (; end < need; ++end) {
        if (load_px(top + end * 4) != c || load_px(bottom + end * 4) != c)
            break;
    }
    /* A run ending early keeps the columns with u + k du < end << 16, which
     * holds at k = 0: end > u >> 16. */
    if (end < need)
        n = (((uint64_t)end << 16) - u + du - 1u) / du;
    for (uint64_t k = 0; k < n; ++k)
        memcpy(px + k * 4u, &fill, sizeof fill);
    return (int64_t)n;
}

/* Consecutive bilinear taps for a translucent element and its shadow:
 * the right column becomes the left one on the next pixel. The two maps
 * differ by whole pixels, so they have the same horizontal fraction. */
static void span_fused_translate(const pass_t *s, uint32_t su, uint32_t sv,
    const pass_t *e, uint32_t eu, uint32_t ev, uint8_t *px, int64_t count)
{
    size_t ss = (size_t)s->src->width * 4u, es = (size_t)e->src->width * 4u;
    const uint8_t *st = s->src->pixels + (size_t)((sv >> 16) - 1u) * ss +
                        (size_t)((su >> 16) - 1u) * 4u;
    const uint8_t *et = e->src->pixels + (size_t)((ev >> 16) - 1u) * es +
                        (size_t)((eu >> 16) - 1u) * 4u;
    unsigned fx = (eu >> 8) & 255u, sf = (sv >> 8) & 255u, ef = (ev >> 8) & 255u;
    if (fx != 0) {
        uint32_t sl = alpha_column(st, ss);
        uint32_t tl = load_px(et), bl = load_px(et + es);
        for (int64_t x = 0; x < count; ++x, px += 4, st += 4, et += 4) {
            uint32_t sr = alpha_column(st + 4, ss);
            uint32_t tr = load_px(et + 4), br = load_px(et + es + 4);
            uint32_t ep = premul_lerp(premul_lerp(tl, tr, fx), premul_lerp(bl, br, fx), ef);
            put(px, s->cover[bilinear_columns(sl, sr, fx, sf)], s->ink->mode);
            put(px, shade(ep, e->ink), RMGUI_DRAW_MODE_OVER);
            sl = sr;
            tl = tr;
            bl = br;
        }
        return;
    }
    for (int64_t x = 0; x < count; ++x, px += 4, st += 4, et += 4) {
        uint32_t a = load_px(et), b = load_px(et + es);
        uint32_t ep = shade(a == b ? a : premul_lerp(a, b, ef), e->ink);
        unsigned coverage = lerp_alpha(st[3], st[ss + 3], sf);
        put(px, s->cover[coverage], s->ink->mode);
        put(px, ep, RMGUI_DRAW_MODE_OVER);
    }
}

/*
 * span_fused() for a BILINEAR element stepping du > 0: sample() at the
 * interior taps as bilinear_px, and a sample of four equal taps whose shade
 * is opaque starts a flat_fill().
 */
static void span_fused_runs(const pass_t *s, uint32_t su, uint32_t sv, const pass_t *e,
                            uint32_t eu, uint32_t ev, uint8_t *px, int64_t x0, int64_t x1)
{
    const uint8_t *s_pixels = s->src->pixels, *e_pixels = e->src->pixels;
    size_t s_stride = (size_t)s->src->width * 4u, e_stride = (size_t)e->src->width * 4u;
    rmgui_layer_filter_t s_filter = s->filter;
    const ink_t e_ink = *e->ink;
    rmgui_draw_mode_t s_mode = s->ink->mode;
    const uint32_t *cover = s->cover;
    int64_t e_dv = e->m->dv_dx, rows_left = 0;
    uint32_t sdu = (uint32_t)s->m->du_dx, sdv = (uint32_t)s->m->dv_dx;
    uint32_t edu = (uint32_t)e->m->du_dx, edv = (uint32_t)e->m->dv_dx;
    for (int64_t x = x0, n; x < x1; x += n, px += n * 4, rows_left -= n) {
        const uint8_t *top = e_pixels + (size_t)((ev >> 16) - 1u) * e_stride;
        const uint8_t *p = top + (size_t)((eu >> 16) - 1u) * 4u;
        uint32_t p00 = load_px(p), p10 = load_px(p + 4);
        uint32_t p01 = load_px(p + e_stride), p11 = load_px(p + e_stride + 4);
        int flat = p00 == p10 && p00 == p01 && p00 == p11;
        uint32_t ep = flat ? p00
                           : premul_lerp(premul_lerp(p00, p10, (eu >> 8) & 255u),
                                         premul_lerp(p01, p11, (eu >> 8) & 255u), (ev >> 8) & 255u);
        ep = shade(ep, &e_ink);
        if (flat && premul_alpha(ep) == 255) {
            if (rows_left <= 0)
                rows_left = same_rows(ev, e_dv);
            n = flat_fill(top, top + e_stride, p00, ep, eu, edu,
                          rows_left < x1 - x ? rows_left : x1 - x, px);
        } else {
            if (premul_alpha(ep) != 255)
                put(px, cover[interior_alpha(s_pixels, s_stride, s_filter, su, sv)], s_mode);
            put(px, ep, RMGUI_DRAW_MODE_OVER);
            n = 1;
        }
        su += (uint32_t)n * sdu;
        sv += (uint32_t)n * sdv;
        eu += (uint32_t)n * edu;
        ev += (uint32_t)n * edv;
    }
}

/*
 * Puts columns [x0, x1), interior to both rows, of the shadow pass s and
 * then of the element pass e, at px (column x0). Precondition: e is
 * untinted OVER and s tinted. An element pixel of alpha 255 put OVER
 * replaces the destination, so the shadow is not put under it.
 */
static void span_fused(const pass_t *s, const row_t *sr, const pass_t *e, const row_t *er,
                       uint8_t *px, int64_t x0, int64_t x1)
{
    const uint8_t *s_pixels = s->src->pixels, *e_pixels = e->src->pixels;
    size_t s_stride = (size_t)s->src->width * 4u, e_stride = (size_t)e->src->width * 4u;
    rmgui_layer_filter_t s_filter = s->filter, e_filter = e->filter;
    const ink_t e_ink = *e->ink;
    rmgui_draw_mode_t s_mode = s->ink->mode;
    const uint32_t *cover = s->cover;
    uint32_t sdu = (uint32_t)s->m->du_dx, sdv = (uint32_t)s->m->dv_dx;
    uint32_t edu = (uint32_t)e->m->du_dx, edv = (uint32_t)e->m->dv_dx;
    uint32_t su = interior_coord(sr->u + s->m->du_dx * (x0 - s->box.x0), s_filter);
    uint32_t sv = interior_coord(sr->v + s->m->dv_dx * (x0 - s->box.x0), s_filter);
    uint32_t eu = interior_coord(er->u + e->m->du_dx * (x0 - e->box.x0), e_filter);
    uint32_t ev = interior_coord(er->v + e->m->dv_dx * (x0 - e->box.x0), e_filter);
    if (e_filter == RMGUI_LAYER_FILTER_BILINEAR &&
        s_filter == RMGUI_LAYER_FILTER_BILINEAR && e_ink.opacity != 255 &&
        e->m->du_dx == Q16_ONE && e->m->dv_dx == 0 &&
        s->m->du_dx == Q16_ONE && s->m->dv_dx == 0 && (eu & 0xFF00u) == (su & 0xFF00u)) {
        span_fused_translate(s, su, sv, e, eu, ev, px, x1 - x0);
        return;
    }
    if (e_filter == RMGUI_LAYER_FILTER_BILINEAR && e->m->du_dx > 0) {
        span_fused_runs(s, su, sv, e, eu, ev, px, x0, x1);
        return;
    }
    for (int64_t x = x0; x < x1; ++x, px += 4, su += sdu, sv += sdv, eu += edu, ev += edv) {
        uint32_t ep = shade(interior_px(e_pixels, e_stride, e_filter, eu, ev), &e_ink);
        if (premul_alpha(ep) != 255)
            put(px, cover[interior_alpha(s_pixels, s_stride, s_filter, su, sv)], s_mode);
        put(px, ep, RMGUI_DRAW_MODE_OVER);
    }
}

/* Puts every row of pass p into dst. */
static void pass_rows(rmgui_fb_t *dst, const pass_t *p)
{
    for (int64_t y = p->box.y0; y < p->box.y1; ++y) {
        row_t r;
        if (pass_row(p, y, &r))
            pass_span(p, &r, dst->pixels + (size_t)y * (size_t)dst->width * 4u, INT64_MIN,
                      INT64_MAX);
    }
}

/* 1 when some row of pass p samples its source. */
static int pass_samples(const pass_t *p)
{
    for (int64_t y = p->box.y0; y < p->box.y1; ++y) {
        row_t r;
        if (pass_row(p, y, &r))
            return 1;
    }
    return 0;
}

/* Puts an already clipped pass into dst. */
static void composite_pass(rmgui_fb_t *dst, const pass_t *p)
{
    if (box_empty(p->box))
        return;
    if (is_translation(p->m))
        composite_translate(dst, p->box, p->src, p->m, p->ink, p->cover);
    else
        pass_rows(dst, p);
}

/* Puts the untinted source region of `m` into dst through `m`, inside clip. */
static void composite(rmgui_fb_t *dst, rmgui_rect_t clip, const rmgui_fb_t *src,
                      const affine_t *m, rmgui_layer_filter_t filter, const ink_t *ink)
{
    pass_t p = pass_make(dst, clip, src, m, filter, ink, NULL);
    composite_pass(dst, &p);
}

/*
 * composite() of the shadow pass s and then of the element pass e, rows
 * interleaved: per destination pixel the shadow's put precedes the
 * element's, and where both rows are interior they run fused.
 * Precondition: as span_fused(); neither map is a translation.
 */
static void composite_pair(rmgui_fb_t *dst, const pass_t *s, const pass_t *e)
{
    int64_t y0 = INT64_MAX, y1 = INT64_MIN;
    if (!box_empty(s->box)) {
        y0 = s->box.y0;
        y1 = s->box.y1;
    }
    if (!box_empty(e->box)) {
        y0 = e->box.y0 < y0 ? e->box.y0 : y0;
        y1 = e->box.y1 > y1 ? e->box.y1 : y1;
    }
    for (int64_t y = y0; y < y1; ++y) {
        uint8_t *line = dst->pixels + (size_t)y * (size_t)dst->width * 4u;
        row_t sr, er;
        int has_s = pass_row(s, y, &sr), has_e = pass_row(e, y, &er);
        int64_t f0 = INT64_MAX, f1 = INT64_MAX;
        if (has_s && has_e) {
            int64_t lo = sr.b0 > er.b0 ? sr.b0 : er.b0, hi = sr.b1 < er.b1 ? sr.b1 : er.b1;
            if (lo < hi) {
                f0 = lo;
                f1 = hi;
            }
        }
        if (has_s) {
            pass_span(s, &sr, line, INT64_MIN, f0);
            pass_span(s, &sr, line, f1, INT64_MAX);
        }
        if (f0 < f1)
            span_fused(s, &sr, e, &er, line + f0 * 4, f0, f1);
        if (has_e) {
            pass_span(e, &er, line, INT64_MIN, f0);
            pass_span(e, &er, line, f1, INT64_MAX);
        }
    }
}

/* ------------------------------------------------------------ shadow mask */

/*
 * The coverage, 0..255, at signed distance d from the rounded rect's edge
 * (positive outside) for blur b > 0: 1 - the cumulative quadratic B-spline
 * of support [-3b, 3b], evaluated at x = d / 2b in Q16 and rounded. It is
 * 1/2 at the edge, symmetric about it (c(d) + c(-d) = 1 before rounding),
 * and decreasing over (-3b, 3b), strictly before rounding.
 */
static uint8_t falloff(int64_t d_q8, int b)
{
    const int64_t one = Q16_ONE, half = Q16_ONE / 2, three_halves = 3 * Q16_ONE / 2;
    int64_t x = floor_div(d_q8 * (Q16_ONE / 512), b);
    int64_t ax = x < 0 ? -x : x, cover;
    if (ax >= three_halves) {
        cover = 0;
    } else if (ax >= half) {
        int64_t t = three_halves - ax;
        cover = t * t * t / (6 * one * one);
    } else {
        cover = half - 3 * ax / 4 + ax * ax * ax / (3 * one * one);
    }
    if (x < 0)
        cover = one - cover;
    return (uint8_t)((cover * 255 + half) >> 16);
}

/* floor(sqrt(value)) for 0 <= value < 2^50. */
static int64_t isqrt_floor(int64_t value)
{
    int64_t root = 0;
    for (int64_t bit = (int64_t)1 << 25; bit != 0; bit >>= 1) {
        int64_t t = root + bit;
        if (t * t <= value)
            root = t;
    }
    return root;
}

/* floor(sqrt(value)) for 0 <= value < 2^50, given that it lies in
 * [above - 256, above]. */
static int64_t isqrt_below(int64_t value, int64_t above)
{
    int64_t root = above > 256 ? above - 256 : 0;
    for (int64_t step = 256; step != 0; step >>= 1) {
        int64_t t = root + step;
        if (t * t <= value)
            root = t;
    }
    return root;
}

/*
 * falloff(., b) for a rect of corner radius r, taking the distance as
 * outer_q8 - r_q8. falloff(d, b) is 0 for d >= zero_q8 (there x >= 3/2)
 * and 255 for d <= full_q8 (there x <= -3/2); between, it is evaluated.
 */
typedef struct {
    int b;
    int64_t r_q8, zero_q8, full_q8;
} halo_t;

static halo_t halo_make(int b, int r)
{
    halo_t h;
    h.b = b;
    h.r_q8 = (int64_t)r * 256;
    h.zero_q8 = (int64_t)768 * b;
    h.full_q8 = floor_div(-(int64_t)98303 * b - 1, 128);
    return h;
}

/* falloff() of the distance outer_q8 - r_q8. */
static inline uint8_t halo_at(const halo_t *h, int64_t outer_q8)
{
    int64_t d = outer_q8 - h->r_q8;
    return d >= h->zero_q8 ? 0 : d <= h->full_q8 ? 255 : falloff(d, h->b);
}

/* One pixel of a shaped mask: v, or 0 where a hollow mask's fill covers. */
static inline uint8_t put_mask(uint8_t *px, uint8_t v, int hollow)
{
    if (hollow && px[3] != 0)
        v = 0;
    memset(px, v, 4);
    return v;
}

/*
 * Makes the mask region [0, mw) x [0, mh) hold, for the rect at (margin,
 * margin) of w x h and blur > 0, the falloff of every pixel's signed
 * distance from the rounded rect of radius r (clamped to 0..min(w, h)/2):
 * with doubled lengths so every pixel centre is whole, q = |2p + 1 - m| -
 * (extent - 2r) per axis, the distance in 1/256 px is 128 max(qx, qy) -
 * 256 r, or floor(128 sqrt(qx^2 + qy^2)) - 256 r where both are positive.
 * q depends on |2p + 1 - m| alone, so one quadrant is computed and
 * mirrored. Along a quadrant row qx falls by 2 per pixel, so the root falls
 * by at most 256 and is found from the previous one. A hollow mask is 0 on
 * every pixel rmgui_draw_fill_rounded covers; precondition for hollow: the
 * region holds exactly that rounded fill, opaque.
 */
static void shape_mask(rmgui_fb_t *mask, int margin, int w, int h, int radius, int blur,
                       int hollow)
{
    int mw = w + 2 * margin, mh = h + 2 * margin;
    int r = radius < 0 ? 0 : radius;
    r = r > (w < h ? w : h) / 2 ? (w < h ? w : h) / 2 : r;
    halo_t halo = halo_make(blur, r);
    /* A corner's root: 0 from s_zero up, 255 below s_full. */
    int64_t zero_root = halo.zero_q8 + halo.r_q8, full_root = halo.full_q8 + halo.r_q8;
    int64_t s_zero = zero_root * zero_root;
    int64_t s_full = full_root >= 0 ? (full_root + 1) * (full_root + 1) : 0;
    size_t stride = (size_t)mask->width * 4u;
    for (int y = 0; y < (mh + 1) / 2; ++y) {
        int y2 = mh - 1 - y;
        uint8_t *top = mask->pixels + (size_t)y * stride;
        uint8_t *bottom = mask->pixels + (size_t)y2 * stride;
        int64_t qy = (int64_t)mh - 1 - 2 * (int64_t)y - (h - 2 * (int64_t)r);
        int64_t root = -1, last_outer = INT64_MIN;
        uint8_t last = 0;
        for (int x = 0; x < (mw + 1) / 2; ++x) {
            int x2 = mw - 1 - x;
            int64_t qx = (int64_t)mw - 1 - 2 * (int64_t)x - (w - 2 * (int64_t)r);
            uint8_t v;
            if (qx > 0 && qy > 0) {
                int64_t s = (qx * qx + qy * qy) * 16384;
                if (s >= s_zero || s < s_full) {
                    v = s >= s_zero ? 0 : 255;
                    root = -1;
                } else {
                    root = root < 0 ? isqrt_floor(s) : isqrt_below(s, root);
                    v = halo_at(&halo, root);
                }
            } else {
                int64_t outer = (qx > qy ? qx : qy) * 128;
                if (outer != last_outer) {
                    last_outer = outer;
                    last = halo_at(&halo, outer);
                }
                v = last;
            }
            put_mask(top + (size_t)x * 4u, v, hollow);
            if (x2 != x)
                put_mask(top + (size_t)x2 * 4u, v, hollow);
            if (y2 != y) {
                put_mask(bottom + (size_t)x * 4u, v, hollow);
                if (x2 != x)
                    put_mask(bottom + (size_t)x2 * 4u, v, hollow);
            }
        }
    }
}

static int radii_equal(rmgui_corner_radii_t a, rmgui_corner_radii_t b)
{
    return a.top_left == b.top_left && a.top_right == b.top_right &&
           a.bottom_right == b.bottom_right && a.bottom_left == b.bottom_left;
}

static int radii_uniform(rmgui_corner_radii_t r)
{
    return r.top_left == r.top_right && r.top_left == r.bottom_right &&
           r.top_left == r.bottom_left;
}

static void fill_mask(rmgui_fb_t *mask, rmgui_rect_t clip, rmgui_rect_t rect,
                      rmgui_corner_radii_t radii)
{
    const rmgui_color_t opaque = {255, 255, 255, 255};
    if (radii_uniform(radii)) {
        rmgui__draw_rounded_clip(mask, clip, rect, radii.top_left, opaque);
    } else {
        int result = rmgui_draw_fill_rounded_corners(mask, clip, rect, radii,
            opaque, RMGUI_DRAW_MODE_OVER);
        (void)result; /* A valid framebuffer and OVER cannot be refused. */
    }
}

static int mask_window(rmgui_fb_t *mask, int w, int h, const rmgui_layer_shadow_t *s,
                       int ox, int oy, int bw, int bh);

/* The cache key's blur: blur_px for a shadow, ~blur_px for a hollow glow. */
static int mask_key_blur(const rmgui_layer_shadow_t *s)
{
    return s->mode == RMGUI_DRAW_MODE_ADD ? ~s->blur_px : s->blur_px;
}

/* Makes the layer's mask hold the shaped rounded rect for (w, h, s),
 * rebuilding it only when the cached key differs. */
static void refresh_mask(rmgui_layer_t *layer, int w, int h, const rmgui_layer_shadow_t *s)
{
    int blur = s->blur_px, margin = MASK_MARGIN_PER_BLUR * blur;
    int mw = w + 2 * margin, mh = h + 2 * margin;
    int key_blur = mask_key_blur(s), hollow = s->mode == RMGUI_DRAW_MODE_ADD;
    if (layer->mask_w == w && layer->mask_h == h &&
        radii_equal(layer->mask_radii, s->radii) && layer->mask_blur == key_blur)
        return;
    if (!radii_uniform(s->radii)) {
        mask_window(&layer->mask, w, h, s, 0, 0, mw, mh);
    } else {
        if (hollow || blur == 0) {
            for (int y = 0; y < mh; ++y)
                memset(layer->mask.pixels + (size_t)y * (size_t)layer->mask.width * 4u, 0,
                       (size_t)mw * 4u);
            if (!hollow || blur > 0)
                fill_mask(&layer->mask, (rmgui_rect_t){0, 0, mw, mh},
                          (rmgui_rect_t){margin, margin, w, h}, s->radii);
        }
        if (blur > 0)
            shape_mask(&layer->mask, margin, w, h, s->radii.top_left, blur, hollow);
    }
    layer->mask_w = w;
    layer->mask_h = h;
    layer->mask_radii = s->radii;
    layer->mask_blur = key_blur;
}

static ink_t shadow_ink(const rmgui_layer_shadow_t *s, uint8_t opacity)
{
    const uint8_t rgba[4] = {s->color.r, s->color.g, s->color.b, 255};
    ink_t ink;
    memcpy(&ink.tint_px, rgba, sizeof ink.tint_px);
    ink.tint_a = s->color.a;
    ink.opacity = opacity;
    ink.mode = s->mode;
    return ink;
}

/* |2p + 1 - m| - extent: shape_mask()'s doubled offset of pixel p. */
static int64_t mask_offset(int64_t p, int64_t m, int64_t extent)
{
    int64_t d = 2 * p + 1 - m;
    return (d < 0 ? -d : d) - extent;
}

/* floor(sqrt(value)) for 0 <= value < 2^50, given that it lies within 256
 * of near. */
static int64_t isqrt_near(int64_t value, int64_t near)
{
    if (near * near > value)
        return isqrt_below(value, near);
    int64_t root = near;
    for (int64_t step = 256; step != 0; step >>= 1) {
        int64_t t = root + step;
        if (t * t <= value)
            root = t;
    }
    return root;
}

/* The columns mask_window() tables at a time. */
#define MASK_WINDOW_CHUNK 64

/*
 * Makes the region [0, bw) x [0, bh) of `mask` hold the pixels [ox, ox +
 * bw) x [oy, oy + bh) of the mask refresh_mask() makes for (w, h, s), and 0
 * where they lie outside its region: the same rounded fill and falloff
 * pixels, the latter as shape_mask() defines them from each pixel's doubled
 * offsets (qx, qy). Off the corners a pixel is halo_at() of the larger
 * offset, which, halo_at() falling with distance, is the smaller of the two
 * offsets' values: one per column and one per row. In a corner the root
 * moves by at most 256 per column, as in shape_mask().
 * Returns 0 when the tile is transparent (a zero-blur OVER fill may be
 * reported as nonempty without scanning it).
 */
static int mask_window(rmgui_fb_t *mask, int w, int h, const rmgui_layer_shadow_t *s,
                       int ox, int oy, int bw, int bh)
{
    int blur = s->blur_px, margin = MASK_MARGIN_PER_BLUR * blur;
    int mw = w + 2 * margin, mh = h + 2 * margin, hollow = s->mode == RMGUI_DRAW_MODE_ADD;
    int limit = (w < h ? w : h) / 2;
    int uniform = radii_uniform(s->radii);
    int radii[4] = {s->radii.top_left, s->radii.top_right,
                    s->radii.bottom_right, s->radii.bottom_left};
    halo_t halos[4];
    for (int i = 0; i < (uniform ? 1 : 4); ++i) {
        if (radii[i] > limit) radii[i] = limit;
        halos[i] = halo_make(blur, radii[i]);
    }
    size_t stride = (size_t)mask->width * 4u;
    int x0 = ox < 0 ? -ox : 0, y0 = oy < 0 ? -oy : 0;
    int x1 = mw - ox < bw ? mw - ox : bw, y1 = mh - oy < bh ? mh - oy : bh;
    if (hollow || blur == 0) {
        for (int y = 0; y < bh; ++y)
            memset(mask->pixels + (size_t)y * stride, 0, (size_t)bw * 4u);
        if (hollow == (blur > 0))
            fill_mask(mask, (rmgui_rect_t){0, 0, bw, bh},
                      (rmgui_rect_t){margin - ox, margin - oy, w, h}, s->radii);
        if (blur == 0)
            return !hollow;
    } else if (x0 != 0 || y0 != 0 || x1 != bw || y1 != bh) {
        /* Every interior pixel is overwritten below; only the apron needs
         * clearing. A sampled tile always intersects the mask region. */
        for (int y = 0; y < bh; ++y) {
            uint8_t *line = mask->pixels + (size_t)y * stride;
            if (y < y0 || y >= y1) {
                memset(line, 0, (size_t)bw * 4u);
            } else {
                memset(line, 0, (size_t)x0 * 4u);
                memset(line + (size_t)x1 * 4u, 0, (size_t)(bw - x1) * 4u);
            }
        }
    }
    int corners = uniform ? 1 : 4;
    /* A corner's root: 0 from s_zero up, 255 below s_full (shape_mask()). */
    int64_t s_zero[4], s_full[4];
    for (int corner = 0; corner < corners; ++corner) {
        int64_t zero_root = halos[corner].zero_q8 + halos[corner].r_q8;
        int64_t full_root = halos[corner].full_q8 + halos[corner].r_q8;
        s_zero[corner] = zero_root * zero_root;
        s_full[corner] = full_root >= 0 ? (full_root + 1) * (full_root + 1) : 0;
    }
    unsigned active = 0;
    for (int c0 = x0; c0 < x1; c0 += MASK_WINDOW_CHUNK) {
        int c1 = x1 - c0 < MASK_WINDOW_CHUNK ? x1 : c0 + MASK_WINDOW_CHUNK;
        /* Per column of the chunk, for the corner on its side of the top
         * half [0] and of the bottom half [1]: the doubled offset qx and
         * halo_at() of it. */
        int64_t qx[2][MASK_WINDOW_CHUNK];
        uint8_t column[2][MASK_WINDOW_CHUNK], side[MASK_WINDOW_CHUNK];
        for (int x = c0; x < c1; ++x) {
            int right = 2 * ((int64_t)ox + x) + 1 >= mw;
            int64_t base = mask_offset((int64_t)ox + x, mw, w);
            side[x - c0] = (uint8_t)right;
            for (int half = 0; half < 2; ++half) {
                int corner = uniform ? 0 : half ? (right ? 2 : 3) : right;
                qx[half][x - c0] = base + 2 * (int64_t)radii[corner];
                column[half][x - c0] = halo_at(&halos[corner], qx[half][x - c0] * 128);
            }
        }
        for (int y = y0; y < y1; ++y) {
            uint8_t *line = mask->pixels + (size_t)y * stride;
            int half = 2 * ((int64_t)oy + y) + 1 >= mh;
            int64_t base = mask_offset((int64_t)oy + y, mh, h);
            /* Per side: the corner, the doubled offset qy and halo_at() of it. */
            int corner[2];
            int64_t qy[2];
            uint8_t row[2];
            for (int right = 0; right < 2; ++right) {
                corner[right] = uniform ? 0 : half ? (right ? 2 : 3) : right;
                qy[right] = base + 2 * (int64_t)radii[corner[right]];
                row[right] = halo_at(&halos[corner[right]], qy[right] * 128);
            }
            const int64_t *qxs = qx[half];
            const uint8_t *columns = column[half];
            int64_t root = -1;
            int last = -1;
            for (int x = c0; x < c1; ++x) {
                int right = side[x - c0], k = corner[right];
                int64_t a = qxs[x - c0], b = qy[right];
                uint8_t v;
                if (right != last) {
                    root = -1;
                    last = right;
                }
                if (a > 0 && b > 0) {
                    int64_t sq = (a * a + b * b) * 16384;
                    if (sq >= s_zero[k] || sq < s_full[k]) {
                        v = sq >= s_zero[k] ? 0 : 255;
                        root = -1;
                    } else {
                        root = root < 0 ? isqrt_floor(sq) : isqrt_near(sq, root);
                        v = halo_at(&halos[k], root);
                    }
                } else {
                    root = -1;
                    v = a > b ? columns[x - c0] : row[right];
                }
                active |= put_mask(line + (size_t)x * 4u, v, hollow);
            }
        }
    }
    return active != 0;
}

/* 1 when the layer's mask holds the whole mask of s for a w x h element. */
static int mask_holds(const rmgui_layer_t *layer, int w, int h, const rmgui_layer_shadow_t *s)
{
    int64_t grow = 2 * MASK_MARGIN_PER_BLUR * (int64_t)s->blur_px;
    return layer->mask.pixels != NULL && w + grow <= layer->mask.width &&
           h + grow <= layer->mask.height;
}

/* 1 when the layer can cast s for a w x h element: its mask holds the
 * whole mask, or tiles it (at least 2 x 2, for BILINEAR's second tap). */
static int mask_casts(const rmgui_layer_t *layer, int w, int h, const rmgui_layer_shadow_t *s)
{
    if (layer->mask.pixels == NULL || !region_valid(w, h, s->blur_px))
        return 0;
    return mask_holds(layer, w, h, s) || (layer->mask.width >= 2 && layer->mask.height >= 2);
}

/* The smallest row y in [p->box.y0, p->box.y1) whose sample v in
 * pass_row() is at least `bound`, or p->box.y1. Precondition: v does not
 * vary along a row (dv_dx == 0) and does not fall with y (dv_dy > 0). */
static int64_t first_row(const pass_t *p, int64_t bound)
{
    const affine_t *m = p->m;
    int64_t lo = p->box.y0, hi = p->box.y1;
    while (lo < hi) {
        int64_t y = lo + (hi - lo) / 2;
        int64_t v = m->cs_y + floor_div(m->dv_dy * (y * Q16_ONE + Q16_HALF - m->cd_y), Q16_ONE);
        if (v >= bound) hi = y;
        else lo = y + 1;
    }
    return lo;
}

/*
 * Narrows an interior_only pass's box to the rows whose v pass_row()
 * admits, margin <= v < h - margin, when v does not vary along a row and
 * rises with y: those rows are then one run, and the others sample nothing.
 */
static void pass_narrow_rows(pass_t *p)
{
    const affine_t *m = p->m;
    if (!p->interior_only || m->dv_dx != 0 || m->dv_dy <= 0 || box_empty(p->box))
        return;
    int64_t margin = p->filter == RMGUI_LAYER_FILTER_BILINEAR ? Q16_HALF : 0;
    int64_t y0 = first_row(p, margin), y1 = first_row(p, (int64_t)m->h * Q16_ONE - margin);
    p->box.y0 = y0;
    p->box.y1 = y1 > y0 ? y1 : y0;
}

/* Candidate sample keys, bounded by the extrema of the exact inverse
 * coordinate over the clipped destination. dx/dy endpoints are inclusive. */
static int tile_keys(int64_t center, int64_t sx, int64_t sy, box_t offsets,
                     int keys, int apron, int *first, int *end)
{
    int64_t bias = (int64_t)apron * Q16_HALF;
    int64_t lo = sample_axis(center, sx, sy, sx < 0 ? offsets.x1 : offsets.x0,
                             sy < 0 ? offsets.y1 : offsets.y0);
    int64_t hi = sample_axis(center, sx, sy, sx < 0 ? offsets.x0 : offsets.x1,
                             sy < 0 ? offsets.y0 : offsets.y1);
    lo = floor_div(lo + bias, Q16_ONE);
    hi = floor_div(hi + bias, Q16_ONE) + 1;
    lo = lo < 0 ? 0 : lo;
    hi = hi > keys ? keys : hi;
    if (lo >= hi)
        return 0;
    *first = (int)lo;
    *end = (int)hi;
    return 1;
}

/* All taps of a tile inside the straight horizontal or vertical strip of a
 * rounded fill are covered. A hollow mask is transparent throughout it. */
static int tile_inside_fill(int x, int y, int bw, int bh, int w, int h,
                            rmgui_corner_radii_t r)
{
    if (x < 0 || y < 0 || x + bw > w || y + bh > h)
        return 0;
    int limit = (w < h ? w : h) / 2;
    int left = r.top_left > r.bottom_left ? r.top_left : r.bottom_left;
    int right = r.top_right > r.bottom_right ? r.top_right : r.bottom_right;
    int top = r.top_left > r.top_right ? r.top_left : r.top_right;
    int bottom = r.bottom_left > r.bottom_right ? r.bottom_left : r.bottom_right;
    return (x >= (left < limit ? left : limit) &&
            x + bw <= w - (right < limit ? right : limit)) ||
           (y >= (top < limit ? top : limit) &&
            y + bh <= h - (bottom < limit ? bottom : limit));
}

/*
 * composite() of the mask of s for the element's map `element`, made in
 * tiles of the layer's mask. A destination pixel's sample (u, v) has one
 * key per axis: (u + 1/2) >> 16, whose tap and the one before it BILINEAR
 * reads, or u >> 16, the one pixel NEAREST reads. The whole composite
 * samples keys [0, m + apron) per axis, m the mask's extent and apron 1
 * for BILINEAR, 0 for NEAREST. A tile takes the keys [k, k + n), holds the
 * mask pixels [k - apron, k + n) (0 outside the mask, as tap() reads), and
 * admits only the samples whose every tap lies inside it: exactly those
 * keys. Every tile pass keeps the whole composite's box and its row
 * samples, shifted by the tile's origin, so each pixel of that box takes
 * the whole composite's one put, from one tile.
 */
static void composite_shadow_tiled(rmgui_layer_t *layer, rmgui_fb_t *dst,
                                   const affine_t *element, const affine_t *m, box_t box,
                                   const rmgui_layer_shadow_t *s, rmgui_layer_filter_t filter,
                                   const ink_t *ink)
{
    uint32_t table[256];
    int whole = is_translation(m);
    if (whole)
        filter = RMGUI_LAYER_FILTER_NEAREST; /* Both filters take a single tap here. */
    int apron = filter == RMGUI_LAYER_FILTER_BILINEAR;
    int step_x = layer->mask.width - apron, step_y = layer->mask.height - apron;
    int hollow = s->mode == RMGUI_DRAW_MODE_ADD;
    int margin = MASK_MARGIN_PER_BLUR * s->blur_px;
    if (hollow && margin == 0)
        return;
    box_t offsets = {box.x0 * Q16_ONE + Q16_HALF - m->cd_x,
                     box.y0 * Q16_ONE + Q16_HALF - m->cd_y,
                     (box.x1 - 1) * Q16_ONE + Q16_HALF - m->cd_x,
                     (box.y1 - 1) * Q16_ONE + Q16_HALF - m->cd_y};
    int start_x, start_y, end_x, end_y;
    if (!tile_keys(m->cs_x, m->du_dx, m->du_dy, offsets, m->w + apron, apron, &start_x, &end_x) ||
        !tile_keys(m->cs_y, m->dv_dx, m->dv_dy, offsets, m->h + apron, apron, &start_y, &end_y))
        return;
    int has_cover = 0;
    for (int ky = start_y; ky < end_y; ky += step_y) {
        for (int kx = start_x; kx < end_x; kx += step_x) {
            affine_t tile = *m;
            pass_t p = {&layer->mask, &tile, filter, ink, table, box, 1};
            tile.w = (end_x - kx < step_x ? end_x - kx : step_x) + apron;
            tile.h = (end_y - ky < step_y ? end_y - ky : step_y) + apron;
            if (hollow && tile_inside_fill(kx - apron - margin, ky - apron - margin,
                                          tile.w, tile.h, element->w, element->h, s->radii))
                continue;
            tile.cs_x -= (int64_t)(kx - apron) * Q16_ONE;
            tile.cs_y -= (int64_t)(ky - apron) * Q16_ONE;
            if (!whole) {
                pass_narrow_rows(&p);
                if (!pass_samples(&p))
                    continue;
            }
            layer->mask_w = 0;
            if (!mask_window(&layer->mask, element->w, element->h, s, kx - apron, ky - apron,
                             tile.w, tile.h))
                continue;
            if (!has_cover) {
                cover_table(ink, table);
                has_cover = 1;
            }
            if (whole)
                composite_translate(dst, box, &layer->mask, &tile, ink, table);
            else
                pass_rows(dst, &p);
        }
    }
}

/* The mask of s through the element's map `element`: the cached mask when
 * the layer's holds it, else in tiles. */
static void composite_shadow(rmgui_layer_t *layer, rmgui_fb_t *dst, rmgui_rect_t clip,
                             const affine_t *element, const rmgui_layer_shadow_t *s,
                             const rmgui_layer_transform_t *t)
{
    if (divide_255(s->color.a * (unsigned)t->opacity) == 0)
        return;
    affine_t m = shadow_affine(*element, s);
    ink_t ink = shadow_ink(s, t->opacity);
    uint32_t table[256];
    pass_t p = pass_make(dst, clip, &layer->mask, &m, t->filter, &ink, table);
    if (box_empty(p.box))
        return;
    if (!mask_holds(layer, element->w, element->h, s)) {
        composite_shadow_tiled(layer, dst, element, &m, p.box, s, t->filter, &ink);
        return;
    }
    refresh_mask(layer, element->w, element->h, s);
    if (s->mode == RMGUI_DRAW_MODE_ADD && s->blur_px == 0)
        return;
    cover_table(&ink, table);
    composite_pass(dst, &p);
}

/* The shadow s and then the region of src, through the element's map
 * `element`, src with `ink`. The shadow's map differs from the element's
 * by whole pixels, so either both are translations or neither is. */
static void composite_cast(rmgui_layer_t *layer, rmgui_fb_t *dst, rmgui_rect_t clip,
                           const rmgui_fb_t *src, const affine_t *element,
                           const rmgui_layer_shadow_t *s, const rmgui_layer_transform_t *t,
                           const ink_t *ink)
{
    uint32_t table[256];
    if (is_translation(element) || !mask_holds(layer, element->w, element->h, s) ||
        (s->mode == RMGUI_DRAW_MODE_ADD && s->blur_px == 0) ||
        divide_255(s->color.a * (unsigned)t->opacity) == 0) {
        composite_shadow(layer, dst, clip, element, s, t);
        composite(dst, clip, src, element, t->filter, ink);
        return;
    }
    affine_t m = shadow_affine(*element, s);
    ink_t shadow = shadow_ink(s, t->opacity);
    pass_t ep = pass_make(dst, clip, src, element, t->filter, ink, NULL);
    pass_t sp = pass_make(dst, clip, &layer->mask, &m, t->filter, &shadow, table);
    if (box_empty(sp.box)) {
        composite_pass(dst, &ep);
        return;
    }
    refresh_mask(layer, element->w, element->h, s);
    cover_table(&shadow, table);
    composite_pair(dst, &sp, &ep);
}

/* The surface path's composite: the shadow s (NULL: none) and then the
 * element painted into the region {0, 0, rect.w, rect.h} of src, through
 * t, into dst inside clip. */
static void put_element(rmgui_layer_t *layer, rmgui_fb_t *dst, rmgui_rect_t clip,
                        const rmgui_fb_t *src, rmgui_rect_t rect,
                        const rmgui_layer_transform_t *t, const rmgui_layer_shadow_t *s)
{
    if (t->opacity == 0)
        return;
    affine_t m = element_affine(rect, t);
    ink_t ink = {0, 0, t->opacity, RMGUI_DRAW_MODE_OVER};
    if (s != NULL)
        composite_cast(layer, dst, clip, src, &m, s, t, &ink);
    else
        composite(dst, clip, src, &m, t->filter, &ink);
}

/* ------------------------------------------------------------ public */

int rmgui_layer_alloc(rmgui_layer_t *layer, int max_w, int max_h, int max_blur_px)
{
    rmgui_fb_t surface = {0, 0, NULL}, mask = {0, 0, NULL};
    if (layer == NULL || !region_valid(max_w, max_h, max_blur_px) ||
        layer->surface.pixels != NULL || layer->mask.pixels != NULL)
        return -1;
    int margin = 2 * MASK_MARGIN_PER_BLUR * max_blur_px;
    if (rmgui_fb_alloc(&surface, max_w, max_h) != 0)
        return -1;
    if (rmgui_fb_alloc(&mask, max_w + margin, max_h + margin) != 0) {
        rmgui_fb_free(&surface);
        return -1;
    }
    layer->surface = surface;
    layer->mask = mask;
    layer->mask_w = 0;
    layer->max_blur_px = max_blur_px;
    return 0;
}

void rmgui_layer_free(rmgui_layer_t *layer)
{
    if (layer == NULL)
        return;
    rmgui_fb_free(&layer->surface);
    rmgui_fb_free(&layer->mask);
    memset(layer, 0, sizeof *layer);
}

/* The surface is allocated and at least rect's size; so is the mask. */
static int layer_holds(const rmgui_layer_t *layer, rmgui_rect_t rect)
{
    return layer->surface.pixels != NULL && layer->mask.pixels != NULL &&
           rect.w <= layer->surface.width && rect.h <= layer->surface.height;
}

static void begin_direct(rmgui_layer_t *layer, rmgui_layer_target_t *out)
{
    const rmgui_layer_transform_t *t = &layer->transform;
    int64_t x = (int64_t)layer->rect.x + t->offset_x_q16 / Q16_ONE;
    int64_t y = (int64_t)layer->rect.y + t->offset_y_q16 / Q16_ONE;
    const rmgui_rect_t none = {0, 0, 0, 0};
    out->fb = layer->dst;
    out->rect = layer->rect;
    out->clip = none;
    if (x >= INT_MIN && x <= INT_MAX && y >= INT_MIN && y <= INT_MAX) {
        out->rect.x = (int)x;
        out->rect.y = (int)y;
        out->clip = layer->clip;
    }
    if (layer->shadow.color.a != 0) {
        affine_t m = element_affine(layer->rect, t);
        composite_shadow(layer, layer->dst, layer->clip, &m, &layer->shadow, t);
    }
}

static void begin_surface(rmgui_layer_t *layer, rmgui_layer_target_t *out)
{
    rmgui_rect_t target = {0, 0, layer->rect.w, layer->rect.h};
    for (int y = 0; y < target.h; ++y)
        memset(layer->surface.pixels + (size_t)y * (size_t)layer->surface.width * 4u, 0,
               (size_t)target.w * 4u);
    out->fb = &layer->surface;
    out->rect = target;
    out->clip = target;
}

int rmgui_layer_begin(rmgui_layer_t *layer, rmgui_fb_t *dst, rmgui_rect_t rect,
                      rmgui_rect_t clip, const rmgui_layer_transform_t *transform,
                      const rmgui_layer_shadow_t *shadow, rmgui_layer_target_t *out)
{
    const rmgui_layer_shadow_t none = {0, 0, {0, 0, 0, 0}, 0, {0, 0, 0, 0}, RMGUI_DRAW_MODE_OVER};
    if (layer == NULL || dst == NULL || transform == NULL || out == NULL)
        return -1;
    if (rect.w <= 0 || rect.h <= 0 || !transform_valid(transform) ||
        (shadow != NULL && !shadow_valid(shadow, layer->max_blur_px)))
        return -1;
    if (layer->phase != PHASE_IDLE || dst == &layer->surface || dst == &layer->mask)
        return -1;
    int direct = is_direct(transform), casts = casts_shadow(shadow);
    if (!direct && !layer_holds(layer, rect))
        return -1;
    if (!direct && !region_valid(rect.w, rect.h, 0))
        return -1;
    if (casts && !mask_casts(layer, rect.w, rect.h, shadow))
        return -1;
    layer->dst = dst;
    layer->rect = rect;
    layer->clip = clip;
    layer->transform = *transform;
    layer->shadow = casts ? *shadow : none;
    if (direct) {
        layer->phase = PHASE_DIRECT;
        begin_direct(layer, out);
    } else {
        layer->phase = PHASE_SURFACE;
        begin_surface(layer, out);
    }
    return 0;
}

void rmgui_layer_end(rmgui_layer_t *layer)
{
    if (layer == NULL || (layer->phase != PHASE_DIRECT && layer->phase != PHASE_SURFACE))
        return;
    if (layer->phase == PHASE_SURFACE)
        put_element(layer, layer->dst, layer->clip, &layer->surface, layer->rect,
                    &layer->transform, layer->shadow.color.a != 0 ? &layer->shadow : NULL);
    layer->phase = PHASE_IDLE;
}

/* 1 when a and b share their pixels. */
static int fb_shares(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    return a->pixels != NULL && a->pixels == b->pixels;
}

/* -1 when the composite is refused; else 1 when it casts shadow, 0 when not. */
static int composite_check(const rmgui_layer_t *layer, const rmgui_fb_t *dst, const rmgui_fb_t *src,
                           rmgui_rect_t rect, const rmgui_layer_transform_t *transform,
                           const rmgui_layer_shadow_t *shadow)
{
    if (layer == NULL || dst == NULL || src == NULL || transform == NULL)
        return -1;
    if (!region_valid(rect.w, rect.h, 0) ||
        rect.w > src->width || rect.h > src->height || !transform_valid(transform) ||
        (shadow != NULL && !shadow_valid(shadow, layer->max_blur_px)))
        return -1;
    if (layer->phase != PHASE_IDLE || fb_shares(dst, src) || fb_shares(dst, &layer->surface) ||
        fb_shares(dst, &layer->mask) || fb_shares(src, &layer->mask))
        return -1;
    int casts = casts_shadow(shadow);
    if (casts && !mask_casts(layer, rect.w, rect.h, shadow))
        return -1;
    return casts;
}

int rmgui_layer_composite(rmgui_layer_t *layer, rmgui_fb_t *dst, const rmgui_fb_t *src,
                          rmgui_rect_t rect, rmgui_rect_t clip,
                          const rmgui_layer_transform_t *transform,
                          const rmgui_layer_shadow_t *shadow)
{
    int casts = composite_check(layer, dst, src, rect, transform, shadow);
    if (casts < 0)
        return -1;
    put_element(layer, dst, clip, src, rect, transform, casts ? shadow : NULL);
    return 0;
}

int rmgui__layer_composite_valid(const rmgui_layer_t *layer, const rmgui_fb_t *dst,
                                 const rmgui_fb_t *src, rmgui_rect_t rect,
                                 const rmgui_layer_transform_t *transform,
                                 const rmgui_layer_shadow_t *shadow)
{
    return composite_check(layer, dst, src, rect, transform, shadow) >= 0;
}

int rmgui__layer_shadow(rmgui_layer_t *layer, rmgui_fb_t *dst,
    rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform, const rmgui_layer_shadow_t *shadow)
{
    if (layer == NULL || dst == NULL || transform == NULL || shadow == NULL ||
        !region_valid(rect.w, rect.h, shadow != NULL ? shadow->blur_px : 0) ||
        !transform_valid(transform) || !shadow_valid(shadow, layer->max_blur_px) ||
        layer->phase != PHASE_IDLE || fb_shares(dst, &layer->surface) ||
        fb_shares(dst, &layer->mask))
        return -1;
    if (!casts_shadow(shadow) || transform->opacity == 0)
        return 0;
    if (!mask_casts(layer, rect.w, rect.h, shadow))
        return -1;
    affine_t element = element_affine(rect, transform);
    composite_shadow(layer, dst, clip, &element, shadow, transform);
    return 0;
}

rmgui_rect_t rmgui_layer_bounds(rmgui_rect_t rect, const rmgui_layer_transform_t *transform,
                                const rmgui_layer_shadow_t *shadow, int max_blur_px)
{
    const rmgui_rect_t none = {rect.x, rect.y, 0, 0};
    if (max_blur_px < 0 || transform == NULL || rect.w <= 0 || rect.h <= 0 ||
        !transform_valid(transform) || (shadow != NULL && !shadow_valid(shadow, max_blur_px)))
        return none;
    int casts = casts_shadow(shadow);
    if (!casts && is_direct(transform)) {
        int64_t x = (int64_t)rect.x + transform->offset_x_q16 / Q16_ONE;
        int64_t y = (int64_t)rect.y + transform->offset_y_q16 / Q16_ONE;
        box_t moved = {x - 1, y - 1, x + rect.w + 1, y + rect.h + 1};
        return rect_from_box(moved);
    }
    if (!region_valid(rect.w, rect.h, casts ? shadow->blur_px : 0))
        return none;
    affine_t m = element_affine(rect, transform);
    box_t box = affine_box(&m);
    if (casts) {
        affine_t s = shadow_affine(m, shadow);
        box = box_join(box, affine_box(&s));
    }
    return rect_from_box(box);
}
