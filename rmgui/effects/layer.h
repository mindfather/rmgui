/* layer.h — paint an element through a visual transform: offset, scale,
 * rotation about a pivot, opacity, and a soft shadow or glow cast by the
 * element's rounded rect. The transform is paint-only: hit testing and
 * layout keep the arranged rect.
 *
 * Protocol: rmgui_layer_begin names where to paint the element (a target
 * fb, rect and clip); the host calls the element's ordinary painter with
 * them; rmgui_layer_end puts the result into the destination. A transform
 * that is a whole-pixel translation at scale 1, rotation 0 and opacity 255
 * paints directly into the destination at the offset rect, so it is
 * byte-identical to plain painting and needs no allocation. Any other
 * transform paints into the layer's surface and is composited at end. An
 * element the surface cannot hold (RMGUI_LAYER_MAX_PX caps it) is painted
 * by the host into an fb of its own and put through rmgui_layer_composite,
 * which takes only the shadow's mask from the layer.
 *
 * Surface contents are premultiplied RGBA: begin clears the target rect to
 * transparent black, and every rmgui draw, paint and element painter
 * accumulates premultiplied colour there. Precondition: every colour
 * channel of every surface pixel stays at most its alpha, so no pixel with
 * alpha < 255 is written verbatim into a surface unless it is already
 * premultiplied. The verbatim writers are rmgui_fb_fill_rect and
 * rmgui_fb_clear (the colour given) and rmgui_fb_blit, rmgui_fb_blit_scaled
 * and rmgui_fb_blit_stretch (every source pixel): a translucent image is
 * blitted into a surface only in premultiplied form. */
#ifndef RMGUI_LAYER_H
#define RMGUI_LAYER_H

#include <stdint.h>

#include "draw.h"
#include "fb.h"
#include "geom.h"
#include "motion.h"

/* Largest element extent per axis at 100%; scaled by the allocation percent. */
#define RMGUI_LAYER_MAX_PX 1024
/* Largest shadow blur radius at 100%; scaled by the allocation percent. */
#define RMGUI_LAYER_BLUR_MAX 16
/*
 * Largest element extent per axis at any scale that rmgui_layer_composite
 * composites, a direct begin casts a shadow for, and rmgui_layer_bounds
 * bounds; the element's own pixels are the caller's, not the layer's.
 */
#define RMGUI_LAYER_SOURCE_MAX_PX 16384

/* Surface sampling for scale and rotation. */
typedef enum {
    RMGUI_LAYER_FILTER_NEAREST,  /* the source pixel containing the sample point */
    RMGUI_LAYER_FILTER_BILINEAR  /* 8-bit-weight two-stage lerp of the 4 nearest; outside the element is transparent */
} rmgui_layer_filter_t;

/*
 * The visual transform of an element arranged at rect r. With C the centre
 * of r plus the pivot, a surface point p lands at
 *   C + offset + R(rotation) * S(scale) * (p - C).
 * Each scale lies in [RMGUI_MOTION_ONE / 256, 64 * RMGUI_MOTION_ONE].
 */
typedef struct {
    int32_t offset_x_q16, offset_y_q16; /* px */
    int32_t scale_x_q16, scale_y_q16;   /* > 0; RMGUI_MOTION_ONE is 1 */
    int32_t rotation_turns_q16;         /* clockwise */
    int32_t pivot_x_q16, pivot_y_q16;   /* px from the centre of the arranged rect */
    uint8_t opacity;                    /* 255 opaque, 0 invisible */
    rmgui_layer_filter_t filter;
} rmgui_layer_transform_t;

/* The identity transform: no offset, scale 1, no rotation, opaque, bilinear. */
#define RMGUI_LAYER_IDENTITY \
    {0, 0, RMGUI_MOTION_ONE, RMGUI_MOTION_ONE, 0, 0, 0, 255, RMGUI_LAYER_FILTER_BILINEAR}

/*
 * A shadow (OVER) or glow (ADD) cast by the rounded rect of the element,
 * `corner_radius` px. With blur_px > 0 its coverage at each pixel is a
 * smooth function of the signed distance d from the pixel centre to the
 * rounded rect: 1/2 on the edge, 1 at d <= -3 * blur_px, 0 at d >=
 * 3 * blur_px and decreasing between (the profile a triple box blur of
 * radius blur_px gives a straight edge), so every point of the halo at
 * one distance, beside a corner or an edge, is equally bright. With
 * blur_px 0 it is the rounded rect as rmgui_draw_fill_rounded fills it. A
 * glow is hollow: 0 on every pixel that fill covers, so on the direct path
 * a glow with no offset lights no pixel of the element's rounded face,
 * whatever the element paints there (a translucent face and its text
 * included); the hole moves with the offset. A glow with blur_px 0 lights
 * nothing. The cast is transformed with the element and then moved by
 * offset_x, offset_y destination pixels. color.a scales its coverage;
 * color.a == 0 casts none.
 */
typedef struct {
    int offset_x, offset_y;
    int corner_radius;
    int blur_px; /* 0..round(RMGUI_LAYER_BLUR_MAX * scale_percent / 100) */
    rmgui_color_t color;
    rmgui_draw_mode_t mode;
} rmgui_layer_shadow_t;

/*
 * Caller-owned layer. All-zero is valid and supports only direct painting
 * without a shadow. `surface` and `mask` belong to the layer: allocated by
 * rmgui_layer_alloc, released by rmgui_layer_free, read-only to the host.
 * `scale_percent` is recorded at allocation and used to validate blur.
 * Every other member is private.
 */
typedef struct {
    rmgui_fb_t surface;
    rmgui_fb_t mask;
    rmgui_fb_t *dst;
    rmgui_rect_t rect, clip;
    rmgui_layer_transform_t transform;
    rmgui_layer_shadow_t shadow;
    /* The cached mask's key; mask_w 0: none. A glow's mask_blur is ~blur_px. */
    int mask_w, mask_h, mask_radius, mask_blur;
    int scale_percent;                         /* 0: unallocated; otherwise 1..400 */
    uint8_t phase;                              /* 0 idle, 1 direct, 2 surface */
} rmgui_layer_t;

/*
 * Allocates the surface (max_w x max_h) and a shadow mask with 6 times the
 * scaled maximum blur added to each axis of an all-zero `layer`. Valid
 * scale_percent is 1..400. Each size must be 1..max(1,
 * round(RMGUI_LAYER_MAX_PX * scale_percent / 100)). Returns 0; -1 leaving
 * *layer unchanged on invalid arguments, an already allocated layer, or
 * allocation failure. Allocation is proportional to the requested sizes.
 */
int rmgui_layer_alloc(rmgui_layer_t *layer, int max_w, int max_h, int scale_percent);

/* Releases both surfaces and zero-fills `layer`. NULL or all-zero: no-op. */
void rmgui_layer_free(rmgui_layer_t *layer);

/* Where rmgui_layer_begin wants the element painted. */
typedef struct {
    rmgui_fb_t *fb;
    rmgui_rect_t rect, clip;
} rmgui_layer_target_t;

/*
 * Starts painting the element arranged at `rect` into `dst` through
 * `transform` (and `shadow`, NULL for none); the result is kept inside
 * `clip` (destination space). Fills *out with where to call the element's
 * painter:
 *   direct  (whole-pixel translation, scale 1, rotation 0, opacity 255):
 *           {dst, rect moved by the offset, clip}; a shadow is composited
 *           into dst now, below the element. A moved rect whose origin
 *           leaves the int range lies outside every fb and gets the empty
 *           clip {0, 0, 0, 0};
 *   surface (anything else): {&layer->surface, {0, 0, rect.w, rect.h},
 *           the same rect}, cleared to transparent black.
 * The shadow mask is the rect grown by 3 * blur_px per side. When the
 * layer's mask holds it, it is rebuilt only when rect.w, rect.h,
 * corner_radius, blur_px or the mode (OVER vs ADD) differ from the cached
 * one; scale is fixed per allocation. A larger mask is generated and
 * composited in tiles of the layer's mask, byte-identical to compositing
 * it whole, and leaves no mask cached.
 * Returns 0. Returns -1, changing nothing, when an argument other than
 * `shadow` is NULL, rect is empty, a scale is outside the transform range,
 * filter, mode or blur_px is out of range for the allocated percent, dst is
 * the layer's own surface or mask, a begin is already open on `layer`, the
 * surface path is needed and the layer is unallocated or smaller than
 * rect, or a shadow is needed and the layer is unallocated, rect exceeds
 * RMGUI_LAYER_SOURCE_MAX_PX on either axis, or the shadow mask must be
 * tiled and the layer's mask is smaller than 2 x 2. An all-zero layer still
 * supports direct painting without a shadow.
 */
int rmgui_layer_begin(rmgui_layer_t *layer, rmgui_fb_t *dst, rmgui_rect_t rect,
                      rmgui_rect_t clip, const rmgui_layer_transform_t *transform,
                      const rmgui_layer_shadow_t *shadow, rmgui_layer_target_t *out);

/*
 * Finishes the open begin: on the surface path, composites the shadow and
 * then the surface into the begin's dst inside its clip (see
 * rmgui_layer_transform_t). Closes the layer. No open begin, or NULL: no-op.
 */
void rmgui_layer_end(rmgui_layer_t *layer);

/*
 * Composites the element arranged at `rect`, already painted into the
 * region {0, 0, rect.w, rect.h} of the caller-owned `src` in the surface's
 * premultiplied form (layer.h's precondition), into `dst` through
 * `transform` and `shadow` (NULL for none), inside `clip`. The result is
 * byte-identical to rmgui_layer_begin's surface path and rmgui_layer_end
 * with a surface holding the same region, for any rect up to
 * RMGUI_LAYER_SOURCE_MAX_PX per axis: src bears the element's memory, so
 * RMGUI_LAYER_MAX_PX does not apply. The layer supplies only the shadow's
 * mask, cached or tiled as rmgui_layer_begin describes; without a shadow
 * an all-zero layer suffices. src is only read. Returns 0. Returns -1,
 * changing nothing, when layer, dst, src or transform is NULL, rect is
 * empty or exceeds RMGUI_LAYER_SOURCE_MAX_PX or src on either axis, the
 * transform or shadow is invalid as for rmgui_layer_begin, dst shares its
 * pixels with src or the layer's surface or mask, src shares its pixels
 * with the layer's mask, a begin is open on `layer`, or a shadow is cast
 * and the layer is unallocated or its mask must be tiled and is smaller
 * than 2 x 2.
 */
int rmgui_layer_composite(rmgui_layer_t *layer, rmgui_fb_t *dst, const rmgui_fb_t *src,
                          rmgui_rect_t rect, rmgui_rect_t clip,
                          const rmgui_layer_transform_t *transform,
                          const rmgui_layer_shadow_t *shadow);

/*
 * The destination rect holding every pixel begin/end or
 * rmgui_layer_composite may write for these arguments (unclipped): the
 * transformed rect grown by one source pixel, joined with the shadow's rect
 * grown by 3 * blur_px, transformed and moved by its offset. `shadow` may
 * be NULL; scale_percent must be 1..400 and governs the blur limit as in
 * rmgui_layer_alloc; rect may be up to RMGUI_LAYER_SOURCE_MAX_PX per axis.
 * Edges beyond the int range saturate, and a span still wider than INT_MAX
 * starts at 0, below which no fb pixel lies. An empty rect, a NULL
 * transform, or invalid arguments give {rect.x, rect.y, 0, 0}. Direct
 * painting without a shadow needs no allocation and permits larger rects.
 */
rmgui_rect_t rmgui_layer_bounds(rmgui_rect_t rect, const rmgui_layer_transform_t *transform,
                                const rmgui_layer_shadow_t *shadow, int scale_percent);

#endif /* RMGUI_LAYER_H */
