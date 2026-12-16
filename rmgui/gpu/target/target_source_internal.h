#ifndef RMGUI_TARGET_SOURCE_INTERNAL_H
#define RMGUI_TARGET_SOURCE_INTERNAL_H

#include "draw_target.h"

/* Only for private pixel owners. Register before the first use of the image.
 * Retire all borrows before changing pixels, and advance the stamp before
 * publishing them. Public stamped and ordinary pins never get this marker. */
uint32_t rmgui__target_source_owned(rmgui_target_t *, const rmgui_fb_t *,
    const rmgui_source_stamp_t *);

/* rmgui_fb_composite_to for transient pixels: RECORD snapshots src's bytes
 * into the payload instead of pinning them, so src may change or die once
 * this returns. */
void rmgui__fb_composite_snapshot_to(rmgui_target_t *, const rmgui_fb_t *src,
    rmgui_rect_t src_rect, rmgui_rect_t rect, rmgui_rect_t clip,
    rmgui_rect_t rounded_mask, int radius, const rmgui_mask_t *shape,
    rmgui_rect_t shape_rect, int nearest, rmgui_color_t tint);

/* Pinned RGBA resources have no payload offset. Use it for the private tag
 * without changing the public resource layout. */
static inline int rmgui__target_owned_source(const rmgui_draw_resource_t *r)
{
    return r->kind == RMGUI_RESOURCE_PINNED_RGBA && r->offset == 1;
}

static inline int rmgui__target_verify_pixels(const rmgui_draw_resource_t *r)
{
#if RMGUI_VERIFY_PINNED_SOURCES
#if RMGUI_OWNED_SOURCE_FAST_PATH
    return !rmgui__target_owned_source(r);
#else
    (void)r;
    return 1;
#endif
#else
    (void)r;
    return 0;
#endif
}

uint64_t rmgui__target_pinned_hash(const rmgui_draw_resource_t *,
    const void *, size_t *hashed_bytes);

#endif
