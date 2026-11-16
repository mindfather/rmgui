#include "image_webp.h"
#include "image_webp_lossless.h"
#include "image_webp_vp8.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static uint32_t webp_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static unsigned webp_u24(const uint8_t *p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16);
}

static int webp_sniff(const uint8_t *bytes, size_t length)
{
    return bytes && length >= 12 && !memcmp(bytes, "RIFF", 4) &&
           !memcmp(bytes + 8, "WEBP", 4);
}

static int webp_dimensions(int width, int height, const rmgui_image_limits_t *limits)
{
    uint64_t pixels;
    if (width <= 0 || height <= 0 || width > limits->max_dimension ||
        height > limits->max_dimension) return -1;
    pixels = (uint64_t)(unsigned)width * (uint64_t)(unsigned)height;
    if (pixels > limits->max_pixels || pixels > SIZE_MAX / 4) return -1;
    return 0;
}

static int webp_alpha(rmgui_fb_t *fb, const uint8_t *bytes, size_t length)
{
    unsigned compression, filter;
    uint32_t *lossless = NULL;
    size_t count = (size_t)fb->width * (size_t)fb->height;
    if (!length) return -1;
    compression = bytes[0] & 3u;
    filter = (bytes[0] >> 2) & 3u;
    if (compression > 1 || (bytes[0] & 0xc0u) ||
        ((bytes[0] >> 4) & 3u) > 1) return -1;
    if (!compression) {
        if (length - 1 != count) return -1;
    } else if (rmgui__webp_lossless(&lossless, bytes + 1, length - 1,
                                   fb->width, fb->height)) return -1;
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            size_t index = (size_t)y * (size_t)fb->width + (size_t)x;
            unsigned value = compression ? (lossless[index] >> 8) & 255u : bytes[1 + index];
            unsigned prediction = 0;
            if (filter && (x || y)) {
                unsigned left = x ? fb->pixels[4 * (index - 1) + 3] : 0;
                unsigned top = y ? fb->pixels[4 * (index - (size_t)fb->width) + 3] : 0;
                if (!y) prediction = left;
                else if (!x) prediction = top;
                else if (filter == 1) prediction = left;
                else if (filter == 2) prediction = top;
                else {
                    unsigned corner = fb->pixels[4 * (index - (size_t)fb->width - 1) + 3];
                    int gradient = (int)left + (int)top - (int)corner;
                    prediction = gradient < 0 ? 0u : gradient > 255 ? 255u : (unsigned)gradient;
                }
            }
            fb->pixels[4 * index + 3] = (uint8_t)(value + prediction);
        }
    free(lossless);
    return 0;
}

int rmgui_image_decode_webp(rmgui_fb_t *out, const uint8_t *bytes, size_t length,
                            const rmgui_image_limits_t *limits)
{
    static const rmgui_image_limits_t defaults = RMGUI_IMAGE_LIMITS_DEFAULT;
    const uint8_t *image = NULL, *alpha = NULL;
    size_t image_length = 0, alpha_length = 0, offset = 12;
    int extended = 0, lossless = 0, width = 0, height = 0;
    int canvas_width = 0, canvas_height = 0;
    rmgui_fb_t decoded = {0};
    if (!out || !webp_sniff(bytes, length)) return -1;
    if (!limits) limits = &defaults;
    if (limits->max_dimension <= 0 || !limits->max_pixels) return -1;
    /* Reject trailing bytes as well as truncated framing. The widened sum
     * cannot wrap even when the caller supplies SIZE_MAX as the length. */
    if ((uint64_t)webp_u32(bytes + 4) + 8 != (uint64_t)length || (length & 1u)) return -1;
    while (offset < length) {
        const uint8_t *tag, *chunk;
        size_t size, padded;
        if (length - offset < 8) return -1;
        tag = bytes + offset;
        size = webp_u32(tag + 4);
        offset += 8;
        if (size > length - offset) return -1;
        padded = size + (size & 1u);
        if (padded < size || padded > length - offset) return -1;
        chunk = bytes + offset;
        if ((size & 1u) && chunk[size]) return -1;
        if (!memcmp(tag, "VP8X", 4)) {
            if (extended || image || alpha || offset != 20 || size < 10 ||
                (chunk[0] & 0xc3u) || chunk[1] || chunk[2] || chunk[3]) return -1;
            extended = 1;
            canvas_width = (int)webp_u24(chunk + 4) + 1;
            canvas_height = (int)webp_u24(chunk + 7) + 1;
            if (webp_dimensions(canvas_width, canvas_height, limits)) return -1;
        } else if (!memcmp(tag, "ANIM", 4) || !memcmp(tag, "ANMF", 4)) {
            return -1;
        } else if (!memcmp(tag, "ALPH", 4)) {
            if (!extended || image || alpha || !size) return -1;
            alpha = chunk;
            alpha_length = size;
        } else if (!memcmp(tag, "VP8 ", 4) || !memcmp(tag, "VP8L", 4)) {
            if (image) return -1;
            image = chunk;
            image_length = size;
            lossless = tag[3] == 'L';
            if (lossless) {
                uint32_t dimensions;
                if (alpha || size < 5 || chunk[0] != 0x2f) return -1;
                dimensions = webp_u32(chunk + 1);
                if (dimensions >> 29) return -1;
                width = (int)(dimensions & 16383u) + 1;
                height = (int)((dimensions >> 14) & 16383u) + 1;
            } else {
                if (size < 10 || (chunk[0] & 1u) ||
                    memcmp(chunk + 3, "\x9d\x01\x2a", 3)) return -1;
                width = (int)(((unsigned)chunk[6] | ((unsigned)chunk[7] << 8)) & 16383u);
                height = (int)(((unsigned)chunk[8] | ((unsigned)chunk[9] << 8)) & 16383u);
            }
            if (webp_dimensions(width, height, limits)) return -1;
            if (extended && (width != canvas_width || height != canvas_height)) return -1;
        } else if (!memcmp(tag, "ICCP", 4) && (image || alpha || !extended)) {
            return -1;
        }
        offset += padded;
    }
    if (!image) return -1;
    if (lossless) {
        uint32_t *argb = NULL;
        size_t count = (size_t)width * (size_t)height;
        if (rmgui__webp_lossless(&argb, image + 5, image_length - 5, width, height)) return -1;
        decoded.width = width;
        decoded.height = height;
        decoded.pixels = (uint8_t *)argb;
        /* In-place conversion: each numeric ARGB word is loaded before its
         * bytes are replaced, independent of the host's byte order. */
        for (size_t i = 0; i < count; ++i) {
            uint32_t color = argb[i];
            decoded.pixels[4 * i] = (uint8_t)(color >> 16);
            decoded.pixels[4 * i + 1] = (uint8_t)(color >> 8);
            decoded.pixels[4 * i + 2] = (uint8_t)color;
            decoded.pixels[4 * i + 3] = (uint8_t)(color >> 24);
        }
    } else {
        if (rmgui__webp_vp8(&decoded, image, image_length)) return -1;
        if (decoded.width != width || decoded.height != height || !decoded.pixels) {
            rmgui_fb_free(&decoded);
            return -1;
        }
        if (alpha && webp_alpha(&decoded, alpha, alpha_length)) {
            rmgui_fb_free(&decoded);
            return -1;
        }
    }
    *out = decoded;
    return 0;
}

const rmgui_image_codec_t rmgui_image_codec_webp = {
    "webp", webp_sniff, rmgui_image_decode_webp
};
