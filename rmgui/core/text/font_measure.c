/* font_measure.c — the width entry points: measure, fit, the incremental
 * prefix provider and the layout callback, all folds over the shaping
 * cursor, so they agree with the painter by construction. None writes the
 * font. */
#include "font_cache_internal.h"
#include "text.h"

#include <string.h>

/* The face of `font` when `text` can be shaped with it at `font_px`, else
 * NULL. */
static const rmgui_font_face_t *shaping_face(const rmgui_font_t *font,
                                             const char *text, int font_px)
{
    if (font == NULL || text == NULL || font_px < 1)
        return NULL;
    const rmgui_font_face_t *face = rmgui__font_face(font);
    return rmgui__font_has_face(face) ? face : NULL;
}

/* Folds the shaper over the printable-ASCII codepoints at its offset whose
 * successor is printable ASCII or the end, from the cached advances without
 * decoding, adding each advance to *width while it is at most max_w - *width.
 * The shaper stays at the first codepoint not folded; 0 when its advance
 * would not fit. */
static int ascii_prefix(rmgui_font_shaper_t *shaper, int *width, int max_w)
{
    const rmgui_font_face_t *face = shaper->face;
    const uint16_t *advances = shaper->advances;
    const unsigned char *bytes = shaper->bytes;
    size_t at = shaper->offset, length = shaper->limit;
    int sum = *width, fits = 1;
    while (at < length && bytes[at] - 0x20u <= 0x7eu - 0x20u) {
        int next = -1;
        if (at + 1 < length) {
            if (bytes[at + 1] - 0x20u > 0x7eu - 0x20u)
                break;
            next = (int)(bytes[at + 1] - 0x20u);
        }
        unsigned slot = bytes[at] - 0x20u;
        int advance = rmgui__font_pair_kern(face, slot, next) == 0
            ? advances[slot] : rmgui__font_shaper_advance_uncached(shaper, slot, next);
        if (advance > max_w - sum) {
            fits = 0;
            break;
        }
        sum += advance;
        ++at;
    }
    shaper->offset = at;
    *width = sum;
    return fits;
}

int rmgui_font_measure(const rmgui_font_t *font, const char *text,
                       size_t length, int font_px)
{
    const rmgui_font_face_t *face = shaping_face(font, text, font_px);
    if (face == NULL || length == 0)
        return 0;
    rmgui_font_shaper_t shaper;
    rmgui_font_step_t step;
    int width = 0;
    rmgui__font_shaper_init(&shaper, face, text, 0, length,
                            rmgui__font_face_scale(face, (float)font_px));
    shaper.advances = rmgui__font_advances(font, font_px);
    if (shaper.advances != NULL && !ascii_prefix(&shaper, &width, INT_MAX))
        return INT_MAX;
    while (rmgui__font_shaper_step(&shaper, &step)) {
        if (width > INT_MAX - step.advance)
            return INT_MAX;
        width += step.advance;
    }
    return width;
}

size_t rmgui_font_fit(const rmgui_font_t *font, const char *text,
                      size_t length, int font_px, int max_w)
{
    const rmgui_font_face_t *face = shaping_face(font, text, font_px);
    if (face == NULL || length == 0 || max_w < 0)
        return 0;
    rmgui_font_shaper_t shaper;
    rmgui_font_step_t step;
    int width = 0;
    rmgui__font_shaper_init(&shaper, face, text, 0, length,
                            rmgui__font_face_scale(face, (float)font_px));
    shaper.advances = rmgui__font_advances(font, font_px);
    if (shaper.advances != NULL && !ascii_prefix(&shaper, &width, max_w))
        return shaper.offset;
    size_t fitted = shaper.offset;
    while (rmgui__font_shaper_step(&shaper, &step) &&
           step.advance <= max_w - width) {
        width += step.advance;
        fitted = step.next;
    }
    return fitted;
}

unsigned rmgui__font_metrics_token(rmgui_font_metrics_t *metrics,
    const rmgui_font_face_t *face, unsigned codepoint)
{
    if (!metrics)
        return rmgui__font_face_token(face, codepoint);
    unsigned index = (codepoint ^ (codepoint >> 8)) &
                     (RMGUI_FONT_METRICS_TOKENS - 1u);
    if (metrics->tokens[index].codepoint != codepoint) {
        metrics->tokens[index].token = rmgui__font_face_token(face, codepoint);
        metrics->tokens[index].codepoint = codepoint;
    }
    return metrics->tokens[index].token;
}

/* The cursor behind rmgui_font_measure_prefix: the shaper position over
 * text[start, end) plus the width of every codepoint before the pending
 * one. A zeroed cursor (text == NULL) is unused. */
typedef struct {
    const rmgui_font_t *font;
    const char *text;
    size_t length;
    size_t start;
    size_t offset;
    uint64_t width_before;
    float scale;
    int font_px;
    unsigned slot;
    uint8_t span;
} font_prefix_t;

_Static_assert(sizeof(font_prefix_t) <= sizeof(rmgui_text_prefix_cursor_t),
               "the prefix cursor outgrew rmgui_text_prefix_cursor_t");

static int measure_prefix(rmgui_font_metrics_t *metrics, const void *font,
    const char *text, size_t length, size_t start, size_t end, int font_px,
    void *cursor, int *out_w, int *out_h)
{
    const rmgui_font_face_t *face = shaping_face(font, text, font_px);
    font_prefix_t *state = cursor;
    if (face == NULL || state == NULL || out_w == NULL || out_h == NULL ||
        start > end || end > length)
        return -1;
    rmgui__font_metrics_bind(metrics, font, face, font_px);
    if (state->text == NULL) {
        *state = (font_prefix_t){
            .font = font, .text = text, .length = length, .start = start,
            .offset = start,
            .scale = rmgui__font_face_scale(face, (float)font_px),
            .font_px = font_px
        };
    } else if (state->font != font || state->text != text ||
               state->length != length || state->start != start ||
               state->font_px != font_px ||
               end < state->offset + state->span) {
        return -1;
    }
    rmgui_font_shaper_t shaper;
    rmgui_font_step_t step;
    rmgui__font_shaper_init(&shaper, face, text, state->offset, end,
                            state->scale);
    shaper.metrics = metrics;
    shaper.advances = rmgui__font_advances(font, font_px);
    shaper.slot = state->slot;
    shaper.span = state->span;
    /* Every codepoint with a successor before `end` is final; the last one
     * is measured unkerned and stays pending for a later, longer `end`. */
    while (rmgui__font_shaper_fill(&shaper) &&
           shaper.offset + shaper.span < end &&
           rmgui__font_shaper_step(&shaper, &step))
        state->width_before += (uint64_t)step.advance;
    uint64_t width = state->width_before;
    if (rmgui__font_shaper_fill(&shaper))
        width += (uint64_t)rmgui__font_shaper_advance(&shaper, shaper.slot, -1);
    state->offset = shaper.offset;
    state->slot = shaper.slot;
    state->span = shaper.span;
    *out_w = width > (uint64_t)INT_MAX ? INT_MAX : (int)width;
    *out_h = rmgui_font_line_height(font_px);
    return 0;
}

int rmgui_font_measure_prefix(const void *font, const char *text,
    size_t length, size_t start, size_t end, int font_px, void *cursor,
    int *out_w, int *out_h)
{
    return measure_prefix(NULL, font, text, length, start, end, font_px,
                          cursor, out_w, out_h);
}

void rmgui_font_metrics_init(rmgui_font_metrics_t *metrics,
                              const rmgui_font_t *font)
{
    if (metrics) {
        memset(metrics, 0, sizeof *metrics);
        metrics->font = font;
    }
}

int rmgui_font_metrics_measure_prefix(const void *ud, const char *text,
    size_t length, size_t start, size_t end, int font_px, void *cursor,
    int *out_w, int *out_h)
{
    rmgui_font_metrics_t *metrics = (rmgui_font_metrics_t *)ud;
    if (!metrics)
        return -1;
    return measure_prefix(metrics, metrics->font, text, length, start, end,
                          font_px, cursor, out_w, out_h);
}

int rmgui_font_metrics_measure_layout(const void *ud, const char *text,
    int font_px, int max_w, int *out_w, int *out_h)
{
    rmgui_font_metrics_t *metrics = (rmgui_font_metrics_t *)ud;
    if (!metrics || shaping_face(metrics->font, text, font_px) == NULL ||
        !out_w || !out_h)
        return -1;
    size_t length = strlen(text);
    if (max_w <= 0) {
        rmgui_text_prefix_cursor_t cursor = {0};
        return rmgui_font_metrics_measure_prefix(metrics, text, length, 0,
            length, font_px, cursor.bytes, out_w, out_h);
    }
    int widest = 0, height = 0;
    for (size_t offset = 0;;) {
        rmgui_text_line_t line;
        if (rmgui_text_flow_line_prefix(text, length, offset, font_px, max_w,
                rmgui_font_metrics_measure_layout,
                rmgui_font_metrics_measure_prefix, metrics, NULL, 0, &line) != 0 ||
            height > INT_MAX - line.height)
            return -1;
        if (line.width > widest)
            widest = line.width;
        height += line.height;
        if (line.next <= offset || line.next >= length)
            break;
        offset = line.next;
    }
    *out_w = max_w > 0 && widest > max_w ? max_w : widest;
    *out_h = height;
    return 0;
}

int rmgui_font_measure_layout(const void *font, const char *text,
                              int font_px, int max_w, int *out_w, int *out_h)
{
    if (shaping_face(font, text, font_px) == NULL || out_w == NULL ||
        out_h == NULL)
        return -1;
    size_t length = strlen(text);
    if (max_w <= 0) {
        *out_w = rmgui_font_measure(font, text, length, font_px);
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
                                        rmgui_font_measure_prefix, font,
                                        NULL, 0, &line) != 0 ||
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
