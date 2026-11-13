/* image.c — PNG decoding (image.h): stb_image, compiled here with internal
 * linkage, so the archive exports no stbi_ symbol. */
#include "image.h"
#include "fb_internal.h"
#include "../gpu/target_composite.h"

#include <limits.h>
#include <stdlib.h>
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
/* The transferred allocation must remain compatible with fb_free/resize,
 * regardless of allocator definitions supplied by a consumer's build. */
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

/* 1 when a width x height image is inside both caps. */
static int dimensions_accepted(int width, int height)
{
    return width > 0 && height > 0 && width <= RMGUI_IMAGE_MAX_DIMENSION &&
           height <= RMGUI_IMAGE_MAX_DIMENSION &&
           (int64_t)width * height <= RMGUI_IMAGE_MAX_PIXELS;
}

/* Check framing through IEND, not checksum values. Subtract before adding so
 * an untrusted chunk length cannot overflow a buffer offset. */
static int png_chunks_complete(const uint8_t *bytes, size_t length)
{
    if (length < 8 ||
        memcmp(bytes, "\x89PNG\r\n\x1a\n", 8) != 0)
        return 0;
    size_t offset = 8;
    while (length - offset >= 12) {
        const uint8_t *chunk = bytes + offset;
        uint32_t payload = (uint32_t)chunk[0] << 24 |
                           (uint32_t)chunk[1] << 16 |
                           (uint32_t)chunk[2] << 8 | chunk[3];
        if (payload > length - offset - 12)
            return 0;
        if (memcmp(chunk + 4, "IEND", 4) == 0)
            return payload == 0;
        offset += (size_t)payload + 12;
    }
    return 0;
}

int rmgui_image_decode_png(rmgui_fb_t *out, const uint8_t *bytes, size_t length)
{
    int width, height, channels;
    if (out == NULL || bytes == NULL || length > INT_MAX ||
        !png_chunks_complete(bytes, length))
        return -1;
    /* Reads the header only: no pixel buffer exists yet. */
    if (!stbi_info_from_memory(bytes, (int)length, &width, &height, &channels) ||
        !dimensions_accepted(width, height))
        return -1;
    stbi__context context;
    stbi__result_info info = {0};
    stbi__start_mem(&context, bytes, (int)length);
    uint8_t *decoded = stbi__png_load(&context, &width, &height, &channels,
                                    RMGUI_FB_BYTES_PER_PIXEL, &info);
    if (decoded == NULL)
        return -1;
    if (!dimensions_accepted(width, height) ||
        (info.bits_per_channel != 8 && info.bits_per_channel != 16)) {
        free(decoded);
        return -1;
    }
    if (info.bits_per_channel == 16) {
        /* The pinned private loader returns native uint16_t samples. Read
         * each sample before overwriting its high-byte output in place.
         * Keep the original allocation: shrinking must not add a refusal. */
        const stbi__uint16 *samples = (const stbi__uint16 *)decoded;
        size_t count = (size_t)width * (size_t)height * RMGUI_FB_BYTES_PER_PIXEL;
        for (size_t i = 0; i < count; ++i)
            decoded[i] = (uint8_t)(samples[i] >> 8);
    }
    *out = (rmgui_fb_t){width, height, decoded};
    return 0;
}

static int valid_fb(const rmgui_fb_t *fb)
{
    return fb != NULL && fb->pixels != NULL && fb->width > 0 && fb->height > 0;
}

int rmgui_image_prepare(rmgui_fb_t *out, const rmgui_fb_t *source,
    rmgui_rect_t source_rect, int width, int height, int nearest,
    void *pixels, size_t capacity)
{
    if (out == NULL || out == source || !valid_fb(source) || pixels == NULL ||
        !dimensions_accepted(source->width, source->height) ||
        !dimensions_accepted(width, height) ||
        source_rect.x < 0 || source_rect.y < 0 ||
        source_rect.w <= 0 || source_rect.h <= 0 ||
        (int64_t)source_rect.x + source_rect.w > source->width ||
        (int64_t)source_rect.y + source_rect.h > source->height)
        return -1;
    size_t bytes = (size_t)width * (size_t)height * RMGUI_FB_BYTES_PER_PIXEL;
    size_t source_bytes = (size_t)source->width * (size_t)source->height *
                          RMGUI_FB_BYTES_PER_PIXEL;
    uintptr_t a = (uintptr_t)pixels, b = (uintptr_t)source->pixels;
    if (capacity < bytes || (a >= b ? a - b < source_bytes : b - a < bytes))
        return -1;
    rmgui_fb_t prepared = {width, height, pixels};
    rmgui_rect_t rect = {0, 0, width, height};
    if (!nearest) {
        rmgui_fb_blit_filtered(&prepared, source, source_rect, rect, rect);
    } else {
        for (int y = 0; y < height; ++y) {
            int sy = source_rect.y + (int)((int64_t)y * source_rect.h / height);
            for (int x = 0; x < width; ++x) {
                int sx = source_rect.x + (int)((int64_t)x * source_rect.w / width);
                memcpy(prepared.pixels + ((size_t)y * (size_t)width + (size_t)x) * 4,
                       source->pixels + ((size_t)sy * (size_t)source->width +
                                         (size_t)sx) * 4, 4);
            }
        }
    }
    *out = prepared;
    return 0;
}

void rmgui_image_paint_to(rmgui_target_t *fb, const rmgui_fb_t *image,
                       const rmgui_layout_snapshot_node_t *node,
                       rmgui_rect_t clip, rmgui_color_t tint)
{
    rmgui_rect_t art, cut, visible;

    if (fb == NULL || !valid_fb(image) ||
        (fb->kind == RMGUI_TARGET_CPU &&
         (!valid_fb(fb->destination.cpu) || fb->destination.cpu == image ||
          fb->destination.cpu->pixels == image->pixels)) ||
        node == NULL || !node->visible || tint.a == 0)
        return;
    art = node->image_rect;
    if (art.w <= 0 || art.h <= 0)
        return;
    cut = rmgui_rect_intersect(art, node->image_clip);
    visible = rmgui_rect_intersect(
        rmgui_rect_intersect(cut, rmgui_rect_intersect(node->clip, clip)),
        (rmgui_rect_t){0, 0, fb->width, fb->height});
    if (visible.w <= 0 || visible.h <= 0)
        return;
    rmgui_fb_composite_to(fb, image,
                        (rmgui_rect_t){0, 0, image->width, image->height},
                        art, visible, node->rect, node->corner_radius,
                        node->shape, node->rect, node->image_scale != 0, tint);
}

void rmgui_image_paint(rmgui_fb_t *fb, const rmgui_fb_t *image,
                       const rmgui_layout_snapshot_node_t *node,
                       rmgui_rect_t clip, rmgui_color_t tint)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_image_paint_to(&target, image, node, clip, tint);
}
