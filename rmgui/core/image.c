/* image.c — PNG decoding (image.h): stb_image, compiled here with internal
 * linkage, so the archive exports no stbi_ symbol. */
#include "image.h"

#include <limits.h>
#include <string.h>

/* Must precede the stb include: the PNG decoder only, from memory, with no
 * file I/O, no float paths, no SIMD, no failure strings and no assert (a
 * damaged stream is a refusal, never an abort). STBI_NO_GIF is spelled out
 * because the header's declarations are filtered before STBI_ONLY_PNG takes
 * effect, and a declared-but-undefined static is an error under -Werror. stb
 * refuses a width or height above the cap itself, as a second line behind
 * the check in rmgui_image_decode_png. */
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_GIF
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_FAILURE_STRINGS
#define STBI_MAX_DIMENSIONS RMGUI_IMAGE_MAX_DIMENSION
#define STBI_ASSERT(condition) ((void)0)
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

/* 1 when a width x height image is inside both caps. */
static int dimensions_accepted(int width, int height)
{
    return width > 0 && height > 0 && width <= RMGUI_IMAGE_MAX_DIMENSION &&
           height <= RMGUI_IMAGE_MAX_DIMENSION &&
           (int64_t)width * height <= RMGUI_IMAGE_MAX_PIXELS;
}

int rmgui_image_decode_png(rmgui_fb_t *out, const uint8_t *bytes, size_t length)
{
    int width, height, channels;
    if (out == NULL || bytes == NULL || length == 0 || length > INT_MAX)
        return -1;
    /* Reads the header only: no pixel buffer exists yet. */
    if (!stbi_info_from_memory(bytes, (int)length, &width, &height, &channels) ||
        !dimensions_accepted(width, height))
        return -1;
    stbi_uc *decoded =
        stbi_load_from_memory(bytes, (int)length, &width, &height, &channels,
                              RMGUI_FB_BYTES_PER_PIXEL);
    if (decoded == NULL)
        return -1;
    rmgui_fb_t fb = {0, 0, NULL};
    int status = rmgui_fb_alloc(&fb, width, height);
    if (status == 0) {
        memcpy(fb.pixels, decoded,
               (size_t)width * (size_t)height * RMGUI_FB_BYTES_PER_PIXEL);
        *out = fb;
    }
    stbi_image_free(decoded);
    return status;
}
