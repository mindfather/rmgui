/* Private stb JPEG decoder. Framing and dimensions are checked before pixels
 * are allocated; only the fully decoded, oriented result is published. */
#include "image_jpeg.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_PNG
#define STBI_NO_ZLIB
#define STBI_NO_GIF
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS INT_MAX
#define STBI_ASSERT(condition) ((void)0)
#undef STBI_MALLOC
#undef STBI_REALLOC
#undef STBI_REALLOC_SIZED
#undef STBI_FREE
#define STBI_MALLOC(size) malloc(size)
#define STBI_REALLOC(pointer, size) realloc(pointer, size)
#define STBI_REALLOC_SIZED(pointer, old_size, size) realloc(pointer, size)
#define STBI_FREE(pointer) free(pointer)
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

static unsigned exif_u16(const uint8_t *p, int little)
{
    return little ? (unsigned)p[0] | (unsigned)p[1] << 8
                  : (unsigned)p[0] << 8 | p[1];
}

static uint32_t exif_u32(const uint8_t *p, int little)
{
    return little ? (uint32_t)p[0] | (uint32_t)p[1] << 8 |
                       (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24
                  : (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
                       (uint32_t)p[2] << 8 | p[3];
}

static int exif_orientation(const uint8_t *p, size_t n)
{
    if (n < 14 || memcmp(p, "Exif\0\0", 6) != 0)
        return 1;
    p += 6;
    n -= 6;
    int little = p[0] == 'I' && p[1] == 'I';
    if ((!little && !(p[0] == 'M' && p[1] == 'M')) ||
        exif_u16(p + 2, little) != 42)
        return 1;
    uint32_t offset = exif_u32(p + 4, little);
    if (offset > n - 2)
        return 1;
    size_t entries = exif_u16(p + offset, little);
    size_t pos = (size_t)offset + 2;
    if (entries > (n - pos) / 12)
        return 1;
    for (size_t i = 0; i < entries; ++i, pos += 12) {
        const uint8_t *entry = p + pos;
        if (exif_u16(entry, little) == 0x112 &&
            exif_u16(entry + 2, little) == 3 &&
            exif_u32(entry + 4, little) == 1) {
            unsigned value = exif_u16(entry + 8, little);
            return value >= 1 && value <= 8 ? (int)value : 1;
        }
    }
    return 1;
}

static int jpeg_sniff(const uint8_t *bytes, size_t length)
{
    return bytes != NULL && length >= 3 && bytes[0] == 0xff &&
           bytes[1] == 0xd8 && bytes[2] == 0xff;
}

/* Walk both marker segments and byte-stuffed entropy data, through EOI.
 * Unlike stb's tolerant EOF handling, a truncated file is always refused. */
static int jpeg_complete(const uint8_t *bytes, size_t length, int *orientation,
                         int *width, int *height)
{
    size_t pos = 2;
    int scan = 0, saw_scan = 0, saw_frame = 0;
    if (!jpeg_sniff(bytes, length))
        return 0;
    while (pos < length) {
        if (scan) {
            while (pos < length && bytes[pos] != 0xff)
                ++pos;
        }
        if (pos == length || bytes[pos++] != 0xff)
            return 0;
        while (pos < length && bytes[pos] == 0xff)
            ++pos;
        if (pos == length)
            return 0;
        unsigned marker = bytes[pos++];
        if (scan && (marker == 0 || (marker >= 0xd0 && marker <= 0xd7)))
            continue;
        scan = 0;
        if (marker == 0xd9)
            return saw_scan && saw_frame;
        if (marker == 0 || marker == 0xd8 || marker == 1 ||
            (marker >= 0xd0 && marker <= 0xd7) || length - pos < 2)
            return 0;
        size_t segment = (size_t)bytes[pos] * 256 + bytes[pos + 1];
        if (segment < 2 || segment > length - pos)
            return 0;
        if (marker == 0xe1 && segment >= 8 &&
            memcmp(bytes + pos + 2, "Exif\0\0", 6) == 0)
            *orientation = exif_orientation(bytes + pos + 2, segment - 2);
        if (marker == 0xc0 || marker == 0xc1 || marker == 0xc2) {
            if (saw_frame || segment < 8 || bytes[pos + 2] != 8)
                return 0;
            *height = (int)bytes[pos + 3] * 256 + bytes[pos + 4];
            *width = (int)bytes[pos + 5] * 256 + bytes[pos + 6];
            saw_frame = 1;
        }
        pos += segment;
        if (marker == 0xda) {
            scan = 1;
            saw_scan = 1;
        }
    }
    return 0;
}

static int dimensions_accepted(int width, int height,
                               const rmgui_image_limits_t *limits)
{
    if (width <= 0 || height <= 0 || width > limits->max_dimension ||
        height > limits->max_dimension)
        return 0;
    uint64_t pixels = (uint64_t)(unsigned)width * (unsigned)height;
    return pixels <= limits->max_pixels && pixels <= INT_MAX / 4 &&
           pixels <= SIZE_MAX / 4;
}

static int orient_pixels(uint8_t **pixels, int *width, int *height, int orientation)
{
    size_t w = (size_t)*width, h = (size_t)*height;
    if (orientation <= 1)
        return 0;
    if (orientation <= 4) {
        size_t count = w * h;
        for (size_t i = 0; i < count; ++i) {
            size_t x = i % w, y = i / w;
            size_t dx = orientation == 4 ? x : w - 1 - x;
            size_t dy = orientation == 2 ? y : h - 1 - y;
            size_t j = dy * w + dx;
            if (i < j) {
                uint8_t temp[4];
                memcpy(temp, *pixels + i * 4, 4);
                memcpy(*pixels + i * 4, *pixels + j * 4, 4);
                memcpy(*pixels + j * 4, temp, 4);
            }
        }
        return 0;
    }
    /* Transposing a rectangular image needs a separate destination. */
    uint8_t *rotated = malloc(w * h * 4);
    if (rotated == NULL)
        return -1;
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            size_t dx = orientation == 5 || orientation == 8 ? y : h - 1 - y;
            size_t dy = orientation == 5 || orientation == 6 ? x : w - 1 - x;
            memcpy(rotated + (dy * h + dx) * 4,
                   *pixels + (y * w + x) * 4, 4);
        }
    }
    free(*pixels);
    *pixels = rotated;
    *width = (int)h;
    *height = (int)w;
    return 0;
}

int rmgui_image_decode_jpeg(rmgui_fb_t *out, const uint8_t *bytes, size_t length,
                          const rmgui_image_limits_t *limits)
{
    const rmgui_image_limits_t defaults = RMGUI_IMAGE_LIMITS_DEFAULT;
    int width = 0, height = 0, channels, orientation = 1;
    if (limits == NULL)
        limits = &defaults;
    if (out == NULL || bytes == NULL || length > INT_MAX ||
        limits->max_dimension <= 0 || limits->max_pixels == 0 ||
        !jpeg_complete(bytes, length, &orientation, &width, &height) ||
        !dimensions_accepted(width, height, limits))
        return -1;
    stbi__context context;
    stbi__result_info info = {0};
    stbi__start_mem(&context, bytes, (int)length);
    uint8_t *decoded = stbi__jpeg_load(&context, &width, &height, &channels, 4, &info);
    if (decoded == NULL)
        return -1;
    if (!dimensions_accepted(width, height, limits) ||
        orient_pixels(&decoded, &width, &height, orientation) != 0) {
        free(decoded);
        return -1;
    }
    *out = (rmgui_fb_t){width, height, decoded};
    return 0;
}

const rmgui_image_codec_t rmgui_image_codec_jpeg = {
    "jpeg", jpeg_sniff, rmgui_image_decode_jpeg
};
