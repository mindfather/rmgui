/*
 * image.h — decoding of encoded images into framebuffers: PNG bytes in, a
 * straight-alpha RGBA8 rmgui_fb_t out, and painting a decoded image the way
 * the layout kernel placed its IMAGE (or GRAPHIC) node. The library has no
 * filesystem loader; the caller supplies the bytes.
 */
#ifndef RMGUI_IMAGE_H
#define RMGUI_IMAGE_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "layout.h"
#include "draw_target.h"

/* The largest accepted width or height of a decoded image, in pixels. */
#define RMGUI_IMAGE_MAX_DIMENSION 16384

/* The largest accepted width * height of a decoded image, in pixels (a 64
 * MiB framebuffer). */
#define RMGUI_IMAGE_MAX_PIXELS 16777216

/*
 * Decode the PNG in bytes[0, length) into *out: an allocated framebuffer
 * of the image's width x height, released only by rmgui_fb_free. *out must
 * not hold an allocated framebuffer: it is overwritten, not released.
 * The decoder transfers its final allocation without copying. For 16-bit
 * input the RGBA8 pixels are compacted in place; the allocation retains
 * its RGBA16 byte size (up to 128 MiB at the pixel cap).
 *
 * Every PNG colour type and bit depth is accepted: grey, grey + alpha,
 * palette, RGB and RGBA at 1, 2, 4, 8 or 16 bits per channel, interlaced or
 * not. The pixels are R, G, B, A bytes in straight (not premultiplied)
 * alpha, as every fb.h blit and draw.h blend expects:
 *   - grey g becomes (g, g, g);
 *   - a 1/2/4-bit sample is scaled to 8 bits by replicating its bit
 *     pattern (so the largest sample is 255);
 *   - a 16-bit sample keeps its high byte;
 *   - alpha is 255 unless the image carries it: an alpha channel, a
 *     palette entry covered by tRNS, or a tRNS colour key (alpha 0 for the
 *     pixels that equal the key).
 * Gamma, colour-profile and other ancillary chunks are ignored, and only the
 * default image of an animated PNG is decoded. Every chunk through a
 * zero-length IEND must include its complete header, payload and CRC bytes;
 * trailing bytes after IEND are ignored. The PNG CRC values and the zlib
 * checksum are not verified, so damage is detected only where it breaks the
 * chunk structure or the compressed stream.
 *
 * Returns 0. Returns -1, leaving *out unchanged, when out or bytes is NULL,
 * length is 0 or above INT_MAX, the bytes are not a PNG, the PNG is
 * truncated, corrupt or unsupported, its width or height exceeds
 * RMGUI_IMAGE_MAX_DIMENSION or its width * height exceeds
 * RMGUI_IMAGE_MAX_PIXELS (checked from the header, before any pixel buffer
 * is allocated), or an allocation fails.
 *
 * The bytes MUST be trusted: the decoder (stb_image, compiled private to the
 * archive) is not hardened against hostile data. The two caps bound the
 * declared image, not the memory or time a crafted compressed stream can make
 * the decoder use.
 */
int rmgui_image_decode_png(rmgui_fb_t *out, const uint8_t *bytes,
                           size_t length);

/*
 * Prepare an immutable-size RGBA8 snapshot of source_rect from source at
 * width x height. nearest != 0 selects corner-anchored nearest-neighbour;
 * otherwise sampling is exactly rmgui_fb_blit_filtered. Writes into the
 * caller's pixels[0, capacity), requiring width * height * 4 bytes. Source
 * and output dimensions obey RMGUI_IMAGE_MAX_DIMENSION / RMGUI_IMAGE_MAX_PIXELS.
 * No allocation, eviction, source reference or implicit refresh. Reprepare
 * explicitly when source pixels, source_rect, size or filter change.
 *
 * Returns 0 and sets *out to a framebuffer borrowing pixels. Returns -1
 * without changing *out or pixels for invalid geometry, insufficient
 * capacity, NULL arguments or overlapping source and output storage.
 * out must not alias source. The caller owns pixels; do not fb_free/resize
 * this borrowed framebuffer. Paint it using rmgui_image_paint_to with an
 * image_rect of exactly width x height: filtering is then bypassed while
 * tint, rounded corners and shape coverage still apply. RECORD pins this
 * framebuffer and its pixels until submit/discard, as for any image.
 */
int rmgui_image_prepare(rmgui_fb_t *out, const rmgui_fb_t *source,
    rmgui_rect_t source_rect, int width, int height, int nearest,
    void *pixels, size_t capacity);

/*
 * Paint `image`, a straight-alpha RGBA8 framebuffer, into fb as the layout
 * kernel placed it on `node`, a published IMAGE or GRAPHIC snapshot node: the
 * whole image is scaled into node->image_rect and shown only inside
 * node->image_clip, node->clip, `clip` and fb. The pixels are composited by
 * draw.h's straight-over rule.
 *
 * Scaling follows node->image_scale. Zero (every fit but INTEGER_SCALE, and
 * GRAPHIC): the sampling of rmgui_fb_blit_filtered. Nonzero (INTEGER_SCALE):
 * nearest-neighbour, where pixel i of image_rect shows image column
 * floor(i * image->width / image_rect.w), rows likewise, so a rect that is
 * an exact multiple of the image replicates each pixel into a block.
 *
 * The node's cut-out is its rounded node->rect (corner_radius follows
 * rmgui_fb_blit_masked's radius rule), intersected with node->shape when
 * present. The shape is stretched over node->rect by mask.h's nearest-pixel
 * rule, matching the layout hit shape, and multiplies each rounded pixel's
 * alpha. Clipping never shifts either cut-out.
 *
 * `tint` modulates the image as in rmgui_fb_blit_masked; {255, 255, 255,
 * 255} is no tint.
 *
 * Paints nothing when fb or image is NULL or empty, fb == image or they
 * share pixel storage, node is NULL, node->image_rect or the visible area is
 * empty (an unarranged or hidden node), or tint.a is 0. No heap allocation;
 * image and node are borrowed for the call.
 */
void rmgui_image_paint(rmgui_fb_t *fb, const rmgui_fb_t *image,
                       const rmgui_layout_snapshot_node_t *node,
                       rmgui_rect_t clip, rmgui_color_t tint);

/* Explicit destination image paint with identical sampling and masks.
 * RECORD pins image and shape through submit/discard; no allocation.
 * Declare retained revisions first with rmgui_target_source_stamped and
 * rmgui_target_mask_stamped; the painter reuses those resource entries.
 * Resource/capacity failures latch on the stream. */
void rmgui_image_paint_to(rmgui_target_t *, const rmgui_fb_t *,
                          const rmgui_layout_snapshot_node_t *,
                          rmgui_rect_t, rmgui_color_t);

#endif /* RMGUI_IMAGE_H */
