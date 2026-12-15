/* Caller-owned decoder registry and framebuffer preparation/painting. */
#include "image.h"
#include "fb_internal.h"
#include "target_composite.h"

#include <string.h>

static int dimensions_fit(int width, int height)
{
    return width > 0 && height > 0 &&
           (uint64_t)width * (uint64_t)height <= SIZE_MAX / RMGUI_FB_BYTES_PER_PIXEL;
}

int rmgui_image_codecs_init(rmgui_image_codecs_t *out,
    const rmgui_image_codec_t **storage, size_t capacity)
{
    if (out == NULL || (storage == NULL && capacity != 0) ||
        capacity > SIZE_MAX / sizeof *storage)
        return -1;
    *out = (rmgui_image_codecs_t){storage, capacity, 0};
    return 0;
}

static int valid_codec(const rmgui_image_codec_t *codec)
{
    return codec != NULL && codec->name != NULL && codec->name[0] != '\0' &&
           codec->sniff != NULL && codec->decode != NULL;
}

int rmgui_image_codecs_add(rmgui_image_codecs_t *registry,
    const rmgui_image_codec_t *codec)
{
    if (registry == NULL || registry->items == NULL ||
        registry->count >= registry->capacity || !valid_codec(codec))
        return -1;
    registry->items[registry->count++] = codec;
    return 0;
}

int rmgui_image_decode(const rmgui_image_codecs_t *registry, rmgui_fb_t *out,
    const uint8_t *bytes, size_t length, const rmgui_image_limits_t *limits)
{
    if (registry == NULL || out == NULL || bytes == NULL || length == 0 ||
        registry->count > registry->capacity ||
        (registry->count != 0 && registry->items == NULL) ||
        (limits != NULL && (limits->max_dimension <= 0 || limits->max_pixels == 0)))
        return -1;
    for (size_t i = 0; i < registry->count; ++i) {
        const rmgui_image_codec_t *codec = registry->items[i];
        if (!valid_codec(codec))
            return -1;
        if (codec->sniff(bytes, length))
            return codec->decode(out, bytes, length, limits);
    }
    return -1;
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
        !dimensions_fit(source->width, source->height) ||
        !dimensions_fit(width, height) ||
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
