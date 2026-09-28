/*
 * layer.c — the direct path, the surface path with its affine composite,
 * and the cached distance-falloff shadow mask of layer.h. Integer-only Q16
 * fixed point: every intermediate that can exceed 31 bits is int64_t, and a
 * value that can be negative is divided through floor_div, never shifted.
 *
 * Magnitudes: a source region is at most LINE_MAX_PX + 2 px wide, a pivot
 * at most 32768 px, and each transform scale in [SCALE_MIN_Q16,
 * SCALE_MAX_Q16]. Source distance stays below 2^31.1 (Q16), destination
 * distance inside a composite box below 2^38.1 (Q16), and inverse-map
 * derivative at most 2^24: every product stays under 2^62.2. A mask
 * distance is below 2^14 doubled px, so its squares stay under 2^43.
 */
#include "layer.h"

#include <limits.h>
#include <stddef.h>
#include <string.h>

#include "draw_math.h"

#define Q16_ONE RMGUI_MOTION_ONE
#define Q16_HALF (RMGUI_MOTION_ONE / 2)
#define QUARTER_TURN_Q16 16384

/* The scale range layer.h states at rmgui_layer_transform_t. */
#define SCALE_MIN_Q16 (RMGUI_MOTION_ONE / 256)
#define SCALE_MAX_Q16 (64 * RMGUI_MOTION_ONE)

/* The mask margin: the falloff reaches 0 at 3 * blur_px outside the rect. */
#define MASK_MARGIN_PER_BLUR 3
/* The longest mask line at the maximum caller scale. */
#define LINE_MAX_PX (4 * RMGUI_LAYER_MAX_PX + 6 * (4 * RMGUI_LAYER_BLUR_MAX))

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

static int percent_valid(int scale_percent)
{
    return scale_percent >= 1 && scale_percent <= 400;
}

static int scaled(int pixels, int scale_percent)
{
    return (pixels * scale_percent + 50) / 100;
}

static int max_extent(int scale_percent)
{
    int extent = scaled(RMGUI_LAYER_MAX_PX, scale_percent);
    return extent > 0 ? extent : 1;
}

static int transform_valid(const rmgui_layer_transform_t *t)
{
    return scale_valid(t->scale_x_q16) && scale_valid(t->scale_y_q16) &&
           (t->filter == RMGUI_LAYER_FILTER_NEAREST ||
            t->filter == RMGUI_LAYER_FILTER_BILINEAR);
}

static int shadow_valid(const rmgui_layer_shadow_t *s, int scale_percent)
{
    return s->blur_px >= 0 && s->blur_px <= scaled(RMGUI_LAYER_BLUR_MAX, scale_percent) &&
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
    for (int corner = 0; corner < 4; ++corner) {
        int64_t qx = (int64_t)((corner & 1) ? m->w + 1 : -1) * Q16_ONE - m->cs_x;
        int64_t qy = (int64_t)((corner & 2) ? m->h + 1 : -1) * Q16_ONE - m->cs_y;
        int64_t sx = floor_div(qx * m->scale_x_q16, Q16_ONE);
        int64_t sy = floor_div(qy * m->scale_y_q16, Q16_ONE);
        int64_t px = m->cd_x + floor_div(m->cos_q16 * sx, Q16_ONE) -
                     floor_div(m->sin_q16 * sy, Q16_ONE);
        int64_t py = m->cd_y + floor_div(m->sin_q16 * sx, Q16_ONE) +
                     floor_div(m->cos_q16 * sy, Q16_ONE);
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

static inline void put(uint8_t *px, uint32_t sp, rmgui_draw_mode_t mode)
{
    uint32_t d;
    if (sp == 0)
        return;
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
 * The source colour at (u, v), Q16. Precondition (narrow() in composite):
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
 * source pixel (x + tx, y + ty). */
static void composite_translate(rmgui_fb_t *dst, box_t box, const rmgui_fb_t *src,
                                const affine_t *m, const ink_t *ink)
{
    int64_t tx = (m->cs_x - m->cd_x) / Q16_ONE, ty = (m->cs_y - m->cd_y) / Q16_ONE;
    box.x0 = box.x0 > -tx ? box.x0 : -tx;
    box.y0 = box.y0 > -ty ? box.y0 : -ty;
    box.x1 = box.x1 < m->w - tx ? box.x1 : m->w - tx;
    box.y1 = box.y1 < m->h - ty ? box.y1 : m->h - ty;
    for (int64_t y = box.y0; y < box.y1; ++y) {
        uint8_t *px = dst->pixels + ((size_t)y * (size_t)dst->width + (size_t)box.x0) * 4u;
        const uint8_t *sp = src->pixels +
            ((size_t)(y + ty) * (size_t)src->width + (size_t)(box.x0 + tx)) * 4u;
        for (int64_t x = box.x0; x < box.x1; ++x, px += 4, sp += 4)
            put(px, shade(load_px(sp), ink), ink->mode);
    }
}

/* Puts the source region of `m` into dst through `m`, inside clip. */
static void composite(rmgui_fb_t *dst, rmgui_rect_t clip, const rmgui_fb_t *src,
                      const affine_t *m, rmgui_layer_filter_t filter, const ink_t *ink)
{
    box_t box = box_clip(affine_box(m), clip, dst->width, dst->height);
    if (box.x0 >= box.x1 || box.y0 >= box.y1)
        return;
    if (is_translation(m)) {
        composite_translate(dst, box, src, m, ink);
        return;
    }
    int64_t margin = filter == RMGUI_LAYER_FILTER_BILINEAR ? Q16_HALF : 0;
    int64_t lo = -margin, hi_u = (int64_t)m->w * Q16_ONE + margin;
    int64_t hi_v = (int64_t)m->h * Q16_ONE + margin;
    for (int64_t y = box.y0; y < box.y1; ++y) {
        int64_t dy = y * Q16_ONE + Q16_HALF - m->cd_y;
        int64_t dx = box.x0 * Q16_ONE + Q16_HALF - m->cd_x;
        int64_t u = m->cs_x + floor_div(m->du_dx * dx, Q16_ONE) + floor_div(m->du_dy * dy, Q16_ONE);
        int64_t v = m->cs_y + floor_div(m->dv_dx * dx, Q16_ONE) + floor_div(m->dv_dy * dy, Q16_ONE);
        int64_t k0 = 0, k1 = box.x1 - box.x0;
        narrow(u, m->du_dx, lo, hi_u, &k0, &k1);
        narrow(v, m->dv_dx, lo, hi_v, &k0, &k1);
        if (k0 >= k1)
            continue;
        u += m->du_dx * k0;
        v += m->dv_dx * k0;
        uint8_t *px = dst->pixels + ((size_t)y * (size_t)dst->width + (size_t)(box.x0 + k0)) * 4u;
        for (int64_t k = k0; k < k1; ++k, px += 4, u += m->du_dx, v += m->dv_dx)
            put(px, shade(sample(src, m->w, m->h, u, v, filter), ink), ink->mode);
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

/*
 * The signed distance, in 1/256 px, from the centre of region pixel (x, y)
 * to the rounded rect [0, w) x [0, h) of radius r (0 <= r <= min(w, h) / 2);
 * negative inside. Lengths are doubled so every pixel centre is whole.
 */
static int64_t rounded_distance_q8(int x, int y, int w, int h, int r)
{
    int64_t ax = 2 * (int64_t)x + 1 - w, ay = 2 * (int64_t)y + 1 - h;
    int64_t qx = (ax < 0 ? -ax : ax) - (w - 2 * (int64_t)r);
    int64_t qy = (ay < 0 ? -ay : ay) - (h - 2 * (int64_t)r);
    int64_t outer;
    if (qx > 0 && qy > 0)
        outer = isqrt_bounded((qx * qx + qy * qy) * 16384, (int)((qx + qy) * 128));
    else
        outer = (qx > qy ? qx : qy) * 128;
    return outer - (int64_t)r * 256;
}

/*
 * Makes the mask region [0, mw) x [0, mh) hold, for the rect at (margin,
 * margin) of w x h: with blur > 0, the falloff of every pixel's distance
 * from the rounded rect; with blur 0, the rounded fill already there. A
 * hollow mask is 0 on every pixel rmgui_draw_fill_rounded covers.
 * Precondition: the region holds exactly that rounded fill, opaque.
 */
static void shape_mask(rmgui_fb_t *mask, int margin, int w, int h, int radius, int blur,
                       int hollow)
{
    int mw = w + 2 * margin, mh = h + 2 * margin;
    int r = radius < 0 ? 0 : radius;
    r = r > (w < h ? w : h) / 2 ? (w < h ? w : h) / 2 : r;
    for (int y = 0; y < mh; ++y) {
        uint8_t *px = mask->pixels + (size_t)y * (size_t)mask->width * 4u;
        for (int x = 0; x < mw; ++x, px += 4) {
            uint8_t v = px[3];
            if (hollow && v != 0)
                v = 0;
            else if (blur > 0)
                v = falloff(rounded_distance_q8(x - margin, y - margin, w, h, r), blur);
            memset(px, v, 4);
        }
    }
}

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
    const rmgui_color_t opaque = {255, 255, 255, 255};
    if (layer->mask_w == w && layer->mask_h == h && layer->mask_radius == s->corner_radius &&
        layer->mask_blur == key_blur)
        return;
    for (int y = 0; y < mh; ++y)
        memset(layer->mask.pixels + (size_t)y * (size_t)layer->mask.width * 4u, 0,
               (size_t)mw * 4u);
    rmgui_draw_fill_rounded(&layer->mask, (rmgui_rect_t){margin, margin, w, h},
                            s->corner_radius, opaque);
    if (blur > 0 || hollow)
        shape_mask(&layer->mask, margin, w, h, s->corner_radius, blur, hollow);
    layer->mask_w = w;
    layer->mask_h = h;
    layer->mask_radius = s->corner_radius;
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

static void composite_shadow(rmgui_layer_t *layer, const affine_t *element)
{
    affine_t m = shadow_affine(*element, &layer->shadow);
    ink_t ink = shadow_ink(&layer->shadow, layer->transform.opacity);
    composite(layer->dst, layer->clip, &layer->mask, &m, layer->transform.filter, &ink);
}

/* ------------------------------------------------------------ public */

int rmgui_layer_alloc(rmgui_layer_t *layer, int max_w, int max_h, int scale_percent)
{
    rmgui_fb_t surface = {0, 0, NULL}, mask = {0, 0, NULL};
    if (layer == NULL || !percent_valid(scale_percent) ||
        layer->surface.pixels != NULL || layer->mask.pixels != NULL)
        return -1;
    int limit = max_extent(scale_percent);
    if (max_w < 1 || max_w > limit || max_h < 1 || max_h > limit)
        return -1;
    int margin = 2 * MASK_MARGIN_PER_BLUR * scaled(RMGUI_LAYER_BLUR_MAX, scale_percent);
    if (rmgui_fb_alloc(&surface, max_w, max_h) != 0)
        return -1;
    if (rmgui_fb_alloc(&mask, max_w + margin, max_h + margin) != 0) {
        rmgui_fb_free(&surface);
        return -1;
    }
    layer->surface = surface;
    layer->mask = mask;
    layer->mask_w = 0;
    layer->scale_percent = scale_percent;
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
        composite_shadow(layer, &m);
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
    const rmgui_layer_shadow_t none = {0, 0, 0, 0, {0, 0, 0, 0}, RMGUI_DRAW_MODE_OVER};
    if (layer == NULL || dst == NULL || transform == NULL || out == NULL)
        return -1;
    if (rect.w <= 0 || rect.h <= 0 || !transform_valid(transform) ||
        (shadow != NULL && !shadow_valid(shadow, layer->scale_percent)))
        return -1;
    if (layer->phase != PHASE_IDLE || dst == &layer->surface || dst == &layer->mask)
        return -1;
    int direct = is_direct(transform), casts = casts_shadow(shadow);
    if ((casts || !direct) && !layer_holds(layer, rect))
        return -1;
    layer->dst = dst;
    layer->rect = rect;
    layer->clip = clip;
    layer->transform = *transform;
    layer->shadow = casts ? *shadow : none;
    if (casts)
        refresh_mask(layer, rect.w, rect.h, shadow);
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
    if (layer->phase == PHASE_SURFACE && layer->transform.opacity != 0) {
        affine_t m = element_affine(layer->rect, &layer->transform);
        ink_t ink = {0, 0, layer->transform.opacity, RMGUI_DRAW_MODE_OVER};
        if (layer->shadow.color.a != 0)
            composite_shadow(layer, &m);
        composite(layer->dst, layer->clip, &layer->surface, &m, layer->transform.filter, &ink);
    }
    layer->phase = PHASE_IDLE;
}

rmgui_rect_t rmgui_layer_bounds(rmgui_rect_t rect, const rmgui_layer_transform_t *transform,
                                const rmgui_layer_shadow_t *shadow, int scale_percent)
{
    const rmgui_rect_t none = {rect.x, rect.y, 0, 0};
    if (!percent_valid(scale_percent) || transform == NULL || rect.w <= 0 || rect.h <= 0 ||
        !transform_valid(transform) || (shadow != NULL && !shadow_valid(shadow, scale_percent)))
        return none;
    int casts = casts_shadow(shadow);
    if (!casts && is_direct(transform)) {
        int64_t x = (int64_t)rect.x + transform->offset_x_q16 / Q16_ONE;
        int64_t y = (int64_t)rect.y + transform->offset_y_q16 / Q16_ONE;
        box_t moved = {x - 1, y - 1, x + rect.w + 1, y + rect.h + 1};
        return rect_from_box(moved);
    }
    if (rect.w > max_extent(scale_percent) || rect.h > max_extent(scale_percent))
        return none;
    affine_t m = element_affine(rect, transform);
    box_t box = affine_box(&m);
    if (casts) {
        affine_t s = shadow_affine(m, shadow);
        box = box_join(box, affine_box(&s));
    }
    return rect_from_box(box);
}
