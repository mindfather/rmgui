/* font_measure.c — the width entry points: measure, fit, the incremental
 * prefix provider and the layout callback, all folds over the shaping
 * cursor, so they agree with the painters by construction. */
#include "font_internal.h"
#include "text.h"

#include <string.h>

int rmgui_font_measure_n(const char *text, size_t len, int pixel_size)
{
    if (text == NULL || len == 0 || !rmgui__font_valid_size(pixel_size) ||
        !rmgui_font_is_ready())
        return 0;
    rmgui_font_shaper_t shaper;
    rmgui_font_step_t step;
    int width = 0;
    rmgui__font_shaper_init(&shaper, text, 0, len,
                            rmgui__font_face_scale((float)pixel_size));
    while (rmgui__font_shaper_step(&shaper, &step)) {
        if (width > INT_MAX - step.advance)
            return INT_MAX;
        width += step.advance;
    }
    return width;
}

int rmgui_font_measure(const char *text, int pixel_size)
{
    return text == NULL ? 0 : rmgui_font_measure_n(text, strlen(text), pixel_size);
}

size_t rmgui_font_fit(const char *text, size_t len, int pixel_size, int max_width)
{
    if (text == NULL || len == 0 || max_width < 0 ||
        !rmgui__font_valid_size(pixel_size) || !rmgui_font_is_ready())
        return 0;
    rmgui_font_shaper_t shaper;
    rmgui_font_step_t step;
    int width = 0;
    size_t fitted = 0;
    rmgui__font_shaper_init(&shaper, text, 0, len,
                            rmgui__font_face_scale((float)pixel_size));
    while (rmgui__font_shaper_step(&shaper, &step) &&
           step.advance <= max_width - width) {
        width += step.advance;
        fitted = step.next;
    }
    return fitted;
}

/* The cursor behind rmgui_font_measure_prefix: the shaper position over
 * text[start, end) plus the width of every codepoint before the pending
 * one. A zeroed cursor (text == NULL) is unused. */
typedef struct {
    const char *text;
    size_t length;
    size_t start;
    size_t offset;
    uint64_t width_before;
    float scale;
    int font_px;
    uint16_t slot;
    uint8_t span;
} font_prefix_t;

_Static_assert(sizeof(font_prefix_t) <= sizeof(rmgui_text_prefix_cursor_t),
               "the prefix cursor outgrew rmgui_text_prefix_cursor_t");

int rmgui_font_measure_prefix(void *userdata, const char *text, size_t length,
                          size_t start, size_t end, int font_px, void *storage,
                          int *out_w, int *out_h)
{
    font_prefix_t *cursor = storage;
    (void)userdata;
    if (!text || !storage || !out_w || !out_h || start > end ||
        end > length || !rmgui__font_valid_size(font_px) ||
        !rmgui_font_is_ready())
        return -1;
    if (cursor->text == NULL) {
        *cursor = (font_prefix_t){
            .text = text, .length = length, .start = start, .offset = start,
            .scale = rmgui__font_face_scale((float)font_px),
            .font_px = font_px
        };
    } else if (cursor->text != text || cursor->length != length ||
               cursor->start != start || cursor->font_px != font_px ||
               end < cursor->offset + cursor->span) {
        return -1;
    }
    rmgui_font_shaper_t shaper;
    rmgui_font_step_t step;
    rmgui__font_shaper_init(&shaper, text, cursor->offset, end, cursor->scale);
    shaper.slot = cursor->slot;
    shaper.span = cursor->span;
    /* Every codepoint with a successor before `end` is final; the last one
     * is measured unkerned and stays pending for a later, longer `end`. */
    while (rmgui__font_shaper_fill(&shaper) &&
           shaper.offset + shaper.span < end &&
           rmgui__font_shaper_step(&shaper, &step))
        cursor->width_before += (uint64_t)step.advance;
    uint64_t width = cursor->width_before;
    if (rmgui__font_shaper_fill(&shaper))
        width += (uint64_t)rmgui__font_shaper_advance(&shaper, shaper.slot, -1);
    cursor->offset = shaper.offset;
    cursor->slot = shaper.slot;
    cursor->span = shaper.span;
    *out_w = width > (uint64_t)INT_MAX ? INT_MAX : (int)width;
    *out_h = rmgui_font_line_height(font_px);
    return 0;
}

int rmgui_font_measure_layout(void *userdata, const char *text,
                          int font_px, int max_w,
                          int *out_w, int *out_h)
{
    (void)userdata;
    if (text == NULL || out_w == NULL || out_h == NULL ||
        !rmgui__font_valid_size(font_px) || !rmgui_font_is_ready())
        return -1;
    size_t length = strlen(text);
    if (max_w <= 0) {
        *out_w = rmgui_font_measure_n(text, length, font_px);
        *out_h = rmgui_font_line_height(font_px);
        return 0;
    }
    /* The lines the paragraph painter flows: one per call while bytes
     * remain, at least one; a line that consumes nothing ends the text. */
    int widest = 0, height = 0;
    for (size_t offset = 0;;) {
        rmgui_text_line_t line;
        if (rmgui_text_flow_line_prefix(text, length, offset, font_px, max_w,
                                        rmgui_font_measure_layout,
                                        rmgui_font_measure_prefix, NULL,
                                        &line) != 0 ||
            height > INT_MAX - line.height)
            return -1;
        widest = line.width > widest ? line.width : widest;
        height += line.height;
        if (line.next <= offset || line.next >= length)
            break;
        offset = line.next;
    }
    *out_w = widest < max_w ? widest : max_w;
    *out_h = height;
    return 0;
}
