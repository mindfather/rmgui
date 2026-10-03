/*
 * image.h — decoding of encoded images into framebuffers: PNG bytes in, a
 * straight-alpha RGBA8 rmgui_fb_t out. The library has no filesystem loader;
 * the caller supplies the bytes.
 */
#ifndef RMGUI_IMAGE_H
#define RMGUI_IMAGE_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"

/* The largest accepted width or height of a decoded image, in pixels. */
#define RMGUI_IMAGE_MAX_DIMENSION 16384

/* The largest accepted width * height of a decoded image, in pixels (a 64
 * MiB framebuffer). */
#define RMGUI_IMAGE_MAX_PIXELS 16777216

/*
 * Decode the PNG in bytes[0, length) into *out: an allocated framebuffer
 * (rmgui_fb_alloc) of the image's width x height, released only by
 * rmgui_fb_free. *out must not hold an allocated framebuffer: it is
 * overwritten, not released.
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
 * default image of an animated PNG is decoded. The PNG CRCs and the zlib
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

#endif /* RMGUI_IMAGE_H */
