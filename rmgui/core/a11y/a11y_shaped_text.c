#include "a11y_shaped_text.h"
#include "font_internal.h"

/* Walk maximal subparts once, rather than treating every continuation byte
 * as invalid: malformed input has the same boundaries as core shaping. */
static int range_boundaries(const rmgui_text_shaped_t *text, size_t start, size_t end)
{
    size_t at = 0;
    if (!text || !text->text || start > end || end > text->length) return 0;
    while (at < end) {
        uint8_t span;
        (void)rmgui__font_decode((const unsigned char *)text->text + at,
            text->length - at, &span);
        if (at < start && span > start - at) return 0;
        at += span;
    }
    return at == end;
}

int rmgui_a11y_text_selection(const rmgui_text_shaped_t *text,
    size_t start, size_t end, rmgui_rect_t *rects, size_t capacity, size_t *count)
{
    if (!count || !range_boundaries(text, start, end)) return -1;
    return rmgui_text_selection(text, start, end, rects, capacity, count);
}

int rmgui_a11y_text_offset(const rmgui_text_shaped_t *text, int x, int y,
    size_t *offset, rmgui_text_affinity_t *affinity)
{
    return rmgui_text_hit(text, x, y, offset, affinity);
}
