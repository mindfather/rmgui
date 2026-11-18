#ifndef RMGUI_IMAGE_SVG_H
#define RMGUI_IMAGE_SVG_H

#include "image.h"

typedef enum {
    RMGUI_SVG_MALFORMED = 1, RMGUI_SVG_UNSUPPORTED = 2,
    RMGUI_SVG_STORAGE = 4, RMGUI_SVG_RANGE = 8, RMGUI_SVG_REFERENCE = 16
} rmgui_svg_issue_t;

typedef struct {
    unsigned flags;
    size_t offset, count;
    const char *message;
} rmgui_svg_diagnostic_t;

typedef struct {
    const char *bytes;
    size_t length;
    const void *nodes;
    size_t count;
    double view_box[4], width, height;
    unsigned warnings;
} rmgui_svg_t;

int rmgui_svg_parse(rmgui_svg_t *out, const char *bytes, size_t length,
    void *storage, size_t capacity, int strict, rmgui_svg_diagnostic_t *diagnostic);

int rmgui_svg_paint_to(const rmgui_svg_t *, rmgui_target_t *,
    rmgui_rect_t viewport, rmgui_rect_t clip, void *workspace, size_t capacity,
    rmgui_svg_diagnostic_t *diagnostic);

int rmgui_svg_decode_into(const rmgui_svg_t *, rmgui_fb_t *,
    void *workspace, size_t capacity, rmgui_svg_diagnostic_t *diagnostic);

int rmgui_image_decode_svg(rmgui_fb_t *, const uint8_t *, size_t,
    const rmgui_image_limits_t *);
extern const rmgui_image_codec_t rmgui_image_codec_svg;

#endif
