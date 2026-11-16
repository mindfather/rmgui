/* Private WebP lossless entropy and inverse-transform implementation. */
#ifndef RMGUI_IMAGE_WEBP_LOSSLESS_H
#define RMGUI_IMAGE_WEBP_LOSSLESS_H

#include <stddef.h>
#include <stdint.h>

/* Decode a headerless VP8L image stream, including transforms. The caller
 * validates dimensions and allocation limits first. Output is native numeric
 * ARGB (not byte order), owned by the caller and released with free(). */
int rmgui__webp_lossless(uint32_t **out, const uint8_t *bytes, size_t length,
                         int width, int height);

#endif
