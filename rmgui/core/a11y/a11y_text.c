#include "a11y.h"

#include <limits.h>

static int boundary(const rmgui_field_t *field, size_t offset)
{
    return offset <= field->length &&
        (offset == field->length || ((unsigned char)field->text[offset] & 0xc0u) != 0x80u);
}

static int current(const rmgui_field_t *field, const rmgui_field_layout_t *layout)
{
    return field && layout && field->mask.codepoint == 0 && layout->mask.codepoint == 0 &&
        field->text && field->length <= field->capacity &&
        field->text[field->length] == '\0' && layout->valid &&
        layout->text == field->text && layout->length == field->length &&
        layout->caret == field->caret && layout->anchor == field->anchor &&
        layout->revision == field->revision && layout->rows &&
        layout->metrics.font && layout->metrics.line_height > 0 &&
        layout->metrics.font_px > 0 && layout->count <= RMGUI_FIELD_ROWS_CAP &&
        (size_t)layout->base + layout->count <= layout->rows &&
        boundary(field, field->caret) && boundary(field, field->anchor);
}

int rmgui_a11y_text_range(const rmgui_field_t *field, const rmgui_field_layout_t *layout,
                           rmgui_a11y_text_range_t *out)
{
    rmgui_a11y_text_range_t result = {0};
    if (!out || !current(field, layout))
        return -1;
    result.text = field->text;
    result.length = field->length;
    result.caret = field->caret;
    result.selection_start = field->caret < field->anchor ? field->caret : field->anchor;
    result.selection_end = field->caret > field->anchor ? field->caret : field->anchor;
    result.line_count = layout->rows;
    if (layout->caret_in_view) {
        int64_t x = (int64_t)layout->content.x + layout->caret_x;
        int64_t y = (int64_t)layout->content.y + layout->caret_y;
        if (x < INT_MIN || x > INT_MAX || y < INT_MIN || y > INT_MAX)
            return -1;
        result.caret_rect = (rmgui_rect_t){(int)x, (int)y, 1, layout->metrics.line_height};
    }
    *out = result;
    return 0;
}

static int row_bounds(const rmgui_field_t *field, const rmgui_field_layout_t *layout,
                        size_t index, rmgui_a11y_text_line_t *out)
{
    size_t start = 0, at = 0;
    if (index >= layout->base && index < (size_t)layout->base + layout->count) {
        size_t local = index - layout->base;
        out->start = layout->row[local].start;
        out->end = layout->row[local].end;
        out->next = local + 1 < layout->count ? layout->row[local + 1].start :
            index + 1 < layout->rows ? layout->tail : field->length;
        return 0;
    }
    if (layout->count && index >= (size_t)layout->base + layout->count) {
        start = layout->tail;
        at = (size_t)layout->base + layout->count;
    }
    for (; at <= index; ++at) {
        rmgui_text_line_t line;
        if (start == field->length) {
            if (at != index)
                return -1;
            out->start = out->end = out->next = start;
            return 0;
        }
        if (rmgui_text_flow_line_prefix(field->text, field->length, start,
                layout->metrics.font_px, layout->wrap_w, rmgui_font_measure_layout,
                rmgui_font_measure_prefix, layout->metrics.font, NULL, 0, &line) != 0 ||
            line.next <= start || line.next > field->length)
            return -1;
        if (at == index) {
            out->start = start;
            out->end = line.end;
            out->next = line.next;
            return 0;
        }
        start = line.next;
    }
    return -1;
}

int rmgui_a11y_text_line(const rmgui_field_t *field, const rmgui_field_layout_t *layout,
                          size_t index, rmgui_a11y_text_line_t *out)
{
    rmgui_a11y_text_line_t result = {0};
    rmgui_rect_t shown;
    int64_t y;
    if (!out || !current(field, layout) || index >= layout->rows ||
        row_bounds(field, layout, index, &result) != 0 ||
        result.end < result.start || result.next < result.end ||
        !boundary(field, result.start) || !boundary(field, result.end) ||
        !boundary(field, result.next))
        return -1;
    y = (int64_t)layout->content.y + ((int64_t)index - layout->first) * layout->metrics.line_height;
    if (y < INT_MIN || y > INT_MAX)
        return -1;
    result.rect = (rmgui_rect_t){layout->content.x, (int)y, layout->content.w,
        layout->metrics.line_height};
    shown = rmgui_rect_intersect(result.rect, layout->content);
    result.visible = index >= layout->first && index < (size_t)layout->first + layout->visible &&
        shown.w > 0 && shown.h > 0;
    *out = result;
    return 0;
}
