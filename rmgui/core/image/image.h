#ifndef RMGUI_IMAGE_H
#define RMGUI_IMAGE_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "layout.h"
#include "draw_target.h"

typedef struct {
    int max_dimension;
    uint64_t max_pixels;
} rmgui_image_limits_t;

#define RMGUI_IMAGE_LIMITS_DEFAULT {16384, UINT64_C(16777216)}

typedef struct {
    const char *name;
    int (*sniff)(const uint8_t *bytes, size_t length);
    int (*decode)(rmgui_fb_t *out, const uint8_t *bytes, size_t length,
                  const rmgui_image_limits_t *limits);
} rmgui_image_codec_t;

typedef struct {
    const rmgui_image_codec_t **items;
    size_t capacity;
    size_t count;
} rmgui_image_codecs_t;

int rmgui_image_codecs_init(rmgui_image_codecs_t *out,
    const rmgui_image_codec_t **storage, size_t capacity);

int rmgui_image_codecs_add(rmgui_image_codecs_t *registry,
    const rmgui_image_codec_t *codec);

int rmgui_image_decode(const rmgui_image_codecs_t *registry, rmgui_fb_t *out,
    const uint8_t *bytes, size_t length, const rmgui_image_limits_t *limits);

extern const rmgui_image_codec_t rmgui_image_codec_png;

int rmgui_image_decode_png(rmgui_fb_t *out, const uint8_t *bytes,
    size_t length, const rmgui_image_limits_t *limits);

int rmgui_image_prepare(rmgui_fb_t *out, const rmgui_fb_t *source,
    rmgui_rect_t source_rect, int width, int height, int nearest,
    void *pixels, size_t capacity);

void rmgui_image_paint(rmgui_fb_t *fb, const rmgui_fb_t *image,
                       const rmgui_layout_snapshot_node_t *node,
                       rmgui_rect_t clip, rmgui_color_t tint);

void rmgui_image_paint_to(rmgui_target_t *, const rmgui_fb_t *,
                          const rmgui_layout_snapshot_node_t *,
                          rmgui_rect_t, rmgui_color_t);

#endif /* RMGUI_IMAGE_H */
