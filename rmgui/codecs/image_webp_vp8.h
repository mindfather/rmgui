#ifndef RMGUI_IMAGE_WEBP_VP8_H
#define RMGUI_IMAGE_WEBP_VP8_H

#include "../core/fb.h"
#include <stdint.h>
#include <stddef.h>

/* Decode a standalone VP8 keyframe payload to owned straight RGBA8.
 * All keyframe prediction, partition, segmentation and filter modes supported.
 * Encoded dimensions are 1..16383; 1/2/4/8 token partitions are accepted.
 * Display scale hints do not resize the encoded image. Allocation is checked
 * against SIZE_MAX; caller-specific byte/pixel limits belong to the wrapper.
 * Scratch: 1.5 bytes per macroblock-padded pixel, two bytes per macroblock,
 * and 13 bytes per macroblock column, plus bounded stack transform state.
 * The output uses four bytes per visible pixel. Chroma uses center-aligned
 * bilinear interpolation and integer BT.601 limited-range conversion.
 * Interframes and reserved profiles/color spaces are refused.
 * On refusal *out is unchanged; success transfers a malloc-compatible block.
 */
int rmgui__webp_vp8(rmgui_fb_t *out, const uint8_t *bytes, size_t length);

#endif
