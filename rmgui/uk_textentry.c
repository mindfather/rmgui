/* uk_textentry.c — the ONE owner of every editable text buffer in the
 * client (#615, #639, #643; split out in #876).
 *
 * Responsibility: bind/adopt, insert/backspace/delete-selection, caret and
 * selection motion, the single wrap/growth/scroll pass
 * (uk_textentry_layout_compute / _layout_text), row scrolling clamped by
 * that same pass, byte-at-point hit testing, and the shared context-menu
 * geometry. The caret is always derived from THIS buffer, never from a
 * published tree, a painter snapshot or a per-frame append; `first`
 * follows the caret and is derived, never retained, so two painters
 * cannot disagree about a text origin or a scroll offset.
 *
 * State/authority owner: none at file scope. The buffer is host storage
 * bound once (uk_textentry_bind); `view_row` is the one retained piece of
 * view state and lives in the caller's struct.
 *
 * Dependencies: libc only, the measure seams supplied per call, the
 * uk_textentry.h vocabulary.
 *
 * Boundary: library-side (rmgui), edit-model only — hosts read `text` and
 * the layout result and never write the bytes themselves. The bug-report
 * description and replay-report note are text-entry *hosts*, not owners.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876).
 */

#include "uk_kernel_internal.h"

#include <string.h>

static int textentry_continuation(const uk_textentry_t *e, size_t at)
{
    return at < e->length && ((unsigned char)e->text[at] & 0xc0u) == 0x80u;
}

size_t uk_textentry_align(const uk_textentry_t *entry, size_t byte)
{
    if (!entry || !entry->text) return 0;
    if (byte > entry->length) return entry->length;
    while (byte && textentry_continuation(entry, byte)) --byte;
    return byte;
}

static void textentry_realign(uk_textentry_t *e)
{
    e->caret = uk_textentry_align(e, e->caret);
    e->anchor = uk_textentry_align(e, e->anchor);
}

void uk_textentry_scroll_to_caret(uk_textentry_t *entry)
{
    if (!entry) return;
    entry->view_row = 0;
    entry->view_explicit = 0;
}

void uk_textentry_bind(uk_textentry_t *entry, char *storage, size_t capacity)
{
    if (!entry) return;
    memset(entry, 0, sizeof *entry);
    if (!storage || !capacity) return;
    entry->text = storage;
    entry->capacity = capacity;
    storage[capacity] = '\0';
    entry->length = 0;
    while (entry->length < capacity && storage[entry->length])
        ++entry->length;
    entry->caret = entry->anchor = entry->length;
    textentry_realign(entry);
}

int uk_textentry_adopt(uk_textentry_t *entry, const char *text, size_t length)
{
    if (!entry || !entry->text || length > entry->capacity ||
        (!text && length)) return -1;
    int changed = length != entry->length ||
        (length && memcmp(entry->text, text, length));
    if (changed) {
        if (length) memmove(entry->text, text, length);
        entry->text[length] = '\0';
        entry->length = length;
    }
    if (entry->caret > length) entry->caret = length;
    if (entry->anchor > length) entry->anchor = length;
    textentry_realign(entry);
    /* A host that re-adopts its own unchanged buffer every frame must not
     * cancel the reader's scroll; only new bytes pull the window back. */
    if (changed) uk_textentry_scroll_to_caret(entry);
    return changed;
}

int uk_textentry_selection(const uk_textentry_t *entry,
    size_t *start, size_t *end)
{
    if (!entry || !entry->text || entry->caret == entry->anchor) return 0;
    size_t first = entry->caret < entry->anchor ? entry->caret : entry->anchor;
    size_t last = entry->caret < entry->anchor ? entry->anchor : entry->caret;
    if (last > entry->length) return 0;
    if (start) *start = first;
    if (end) *end = last;
    return 1;
}

int uk_textentry_delete_selection(uk_textentry_t *entry)
{
    size_t start, end;
    if (!uk_textentry_selection(entry, &start, &end)) return 0;
    memmove(entry->text + start, entry->text + end, entry->length - end);
    entry->length -= end - start;
    entry->text[entry->length] = '\0';
    entry->caret = entry->anchor = start;
    uk_textentry_scroll_to_caret(entry);
    return 1;
}

/* A bounded field accepts what fits and stops on a codepoint boundary: a
 * paste larger than the remaining room fills the field instead of being
 * dropped, and never lands a partial UTF-8 sequence in the buffer. */
int uk_textentry_insert(uk_textentry_t *entry, const char *bytes,
    size_t length)
{
    if (!entry || !entry->text || (!bytes && length)) return -1;
    if (!length) return 0;
    size_t removed = 0, start, end;
    if (uk_textentry_selection(entry, &start, &end)) removed = end - start;
    size_t room = entry->capacity - (entry->length - removed);
    if (length > room) {
        length = room;
        while (length && ((unsigned char)bytes[length] & 0xc0u) == 0x80u)
            --length;
        if (!length) return 0;
    }
    uk_textentry_delete_selection(entry);
    size_t at = uk_textentry_align(entry, entry->caret);
    memmove(entry->text + at + length, entry->text + at, entry->length - at);
    memcpy(entry->text + at, bytes, length);
    entry->length += length;
    entry->text[entry->length] = '\0';
    entry->caret = entry->anchor = at + length;
    uk_textentry_scroll_to_caret(entry);
    return 1;
}

int uk_textentry_backspace(uk_textentry_t *entry)
{
    if (!entry || !entry->text) return -1;
    if (uk_textentry_delete_selection(entry)) return 1;
    size_t at = uk_textentry_align(entry, entry->caret);
    if (!at) return 0;
    size_t previous = at - 1;
    while (previous && textentry_continuation(entry, previous)) --previous;
    memmove(entry->text + previous, entry->text + at, entry->length - at);
    entry->length -= at - previous;
    entry->text[entry->length] = '\0';
    entry->caret = entry->anchor = previous;
    uk_textentry_scroll_to_caret(entry);
    return 1;
}

void uk_textentry_caret_set(uk_textentry_t *entry, size_t byte)
{
    if (!entry || !entry->text) return;
    entry->caret = entry->anchor = uk_textentry_align(entry, byte);
    uk_textentry_scroll_to_caret(entry);
}

void uk_textentry_move(uk_textentry_t *entry, int delta, int edge)
{
    if (!entry || !entry->text) return;
    size_t at = uk_textentry_align(entry, entry->caret);
    if (edge) at = edge < 0 ? 0 : entry->length;
    else if (delta < 0) {
        while (at) {
            --at;
            if (!textentry_continuation(entry, at)) break;
        }
    } else if (delta > 0) {
        if (at < entry->length) {
            ++at;
            while (at < entry->length && textentry_continuation(entry, at))
                ++at;
        }
    }
    entry->caret = entry->anchor = at;
    uk_textentry_scroll_to_caret(entry);
}

void uk_textentry_select_all(uk_textentry_t *entry)
{
    if (!entry || !entry->text) return;
    entry->anchor = 0;
    entry->caret = entry->length;
    uk_textentry_scroll_to_caret(entry);
}

void uk_textentry_select_none(uk_textentry_t *entry)
{
    if (!entry || !entry->text) return;
    entry->anchor = entry->caret = uk_textentry_align(entry, entry->caret);
    entry->dragging = 0;
}

/* Exact span width through the trusted prefix provider when the host has
 * one, otherwise the generic measurer over a bounded copy. Both routes are
 * the same providers the painters use, so a caret and a glyph pen agree. */
static int textentry_span_width(const uk_textentry_metrics_t *m,
    const char *text, size_t length, size_t start, size_t end, void *cursor,
    int *width)
{
    int w = 0, h = 0;
    if (end < start) return -1;
    if (end == start) { *width = 0; return 0; }
    if (m->prefix) {
        if (m->prefix(m->userdata, text, length, start, end, m->font_px,
                      cursor, &w, &h) != 0)
            return -1;
        *width = w;
        return 0;
    }
    char scratch[UK_TEXT_MEASURE_CAP];
    if (end - start >= sizeof scratch) return -1;
    memcpy(scratch, text + start, end - start);
    scratch[end - start] = '\0';
    if (!m->measure ||
        m->measure(m->userdata, scratch, m->font_px, 0, &w, &h) != 0)
        return -1;
    *width = w;
    return 0;
}

int uk_textentry_layout_text(const char *text, size_t length, size_t caret,
    const uk_textentry_metrics_t *metrics, uk_textentry_layout_t *out)
{
    if (!text || !metrics || !out || !metrics->measure ||
        metrics->font_px < 1 || metrics->line_height < 1) return -1;
    memset(out, 0, sizeof *out);
    if (caret > length) caret = length;
    while (caret && ((unsigned char)text[caret] & 0xc0u) == 0x80u) --caret;
    size_t offset = 0;
    size_t caret_line = 0;
    while (out->count < UK_TEXTENTRY_FLOW_LINES) {
        uk_text_line_t line;
        if (uk_text_flow_line_prefix(text, length, offset,
                metrics->font_px, metrics->content_w, metrics->measure,
                metrics->prefix, metrics->userdata, &line) != 0)
            return -1;
        out->lines[out->count].start = offset;
        out->lines[out->count].end = line.end;
        /* A caret sitting on a break belongs to the row it will type into:
         * the row that starts there, unless this is the last row. */
        if (caret >= offset && (caret < line.next || line.next <= offset ||
                                line.next >= length))
            caret_line = out->count;
        ++out->count;
        if (line.next <= offset || line.next >= length) {
            /* A trailing newline opens one more empty row to type into. */
            if (line.next == length && length &&
                text[length - 1] == '\n' &&
                out->count < UK_TEXTENTRY_FLOW_LINES) {
                out->lines[out->count].start = length;
                out->lines[out->count].end = length;
                if (caret == length) caret_line = out->count;
                ++out->count;
            }
            break;
        }
        offset = line.next;
    }
    if (!out->count) {
        out->lines[0].start = out->lines[0].end = 0;
        out->count = 1;
    }
    unsigned min_lines = metrics->min_lines ? metrics->min_lines : 1;
    unsigned max_lines = metrics->max_lines > min_lines ?
        metrics->max_lines : min_lines;
    out->visible = out->count < min_lines ? min_lines : out->count;
    if (out->visible > max_lines) out->visible = max_lines;
    out->caret_line = caret_line < out->count ? caret_line : out->count - 1;
    /* The window is derived from the caret every pass: nothing retained can
     * disagree with the buffer, and the caret is always inside the box. */
    out->first = out->caret_line + 1 > out->visible ?
        out->caret_line + 1 - out->visible : 0;
    if (out->first + out->visible > out->count)
        out->first = out->count > out->visible ? out->count - out->visible : 0;
    out->content_h = (int)out->visible * metrics->line_height;
    uk_text_prefix_cursor_t cursor;
    memset(&cursor, 0, sizeof cursor);
    int width = 0;
    if (textentry_span_width(metrics, text, length,
            out->lines[out->caret_line].start, caret, cursor.bytes, &width))
        return -1;
    out->caret_x = width;
    out->caret_y = (int)(out->caret_line - out->first) * metrics->line_height;
    out->caret_in_view = 1;
    return 0;
}

/* One place moves the window off the caret: a scroll gesture's retained row,
 * clamped against the wrap this pass just produced. The caret offsets follow
 * the same origin, and `caret_in_view` tells the painter when the caret is
 * no longer on a painted row. */
static void textentry_apply_view(uk_textentry_layout_t *out,
    const uk_textentry_metrics_t *metrics, size_t row)
{
    size_t last = out->count > out->visible ? out->count - out->visible : 0;
    if (row > last) row = last;
    out->first = row;
    out->caret_y = ((int)out->caret_line - (int)out->first) *
        metrics->line_height;
    out->caret_in_view = out->caret_line >= out->first &&
        out->caret_line < out->first + out->visible;
}

int uk_textentry_layout_compute(const uk_textentry_t *entry,
    const uk_textentry_metrics_t *metrics, uk_textentry_layout_t *out)
{
    if (!entry || !entry->text) return -1;
    if (uk_textentry_layout_text(entry->text, entry->length,
            uk_textentry_align(entry, entry->caret), metrics, out))
        return -1;
    if (entry->view_explicit) textentry_apply_view(out, metrics,
        entry->view_row);
    return 0;
}

int uk_textentry_scroll_rows(uk_textentry_t *entry,
    const uk_textentry_metrics_t *metrics, int rows)
{
    uk_textentry_layout_t flow;
    if (!entry || !entry->text || !metrics) return -1;
    if (uk_textentry_layout_compute(entry, metrics, &flow)) return -1;
    if (!rows) return 0;
    size_t last = flow.count > flow.visible ? flow.count - flow.visible : 0;
    size_t target;
    if (rows < 0) {
        size_t back = (size_t)(-(long)rows);
        target = flow.first > back ? flow.first - back : 0;
    } else {
        target = flow.first + (size_t)rows;
        if (target > last) target = last;
    }
    if (target == flow.first) return 0;
    entry->view_row = target;
    entry->view_explicit = 1;
    return 1;
}

size_t uk_textentry_byte_at(const uk_textentry_t *entry,
    const uk_textentry_metrics_t *metrics,
    const uk_textentry_layout_t *layout, int dx, int dy)
{
    if (!entry || !entry->text || !metrics || !layout || !layout->count ||
        metrics->line_height < 1) return 0;
    size_t row = dy < 0 ? 0 : (size_t)(dy / metrics->line_height);
    row += layout->first;
    if (row >= layout->count) row = layout->count - 1;
    size_t start = layout->lines[row].start, end = layout->lines[row].end;
    if (dx <= 0) return start;
    uk_text_prefix_cursor_t cursor;
    memset(&cursor, 0, sizeof cursor);
    size_t at = start;
    int previous_width = 0;
    while (at < end) {
        size_t next = at + 1;
        while (next < end && textentry_continuation(entry, next)) ++next;
        int width = 0;
        if (textentry_span_width(metrics, entry->text, entry->length,
                start, next, cursor.bytes, &width))
            return at;
        if (dx < (previous_width + width) / 2) return at;
        previous_width = width;
        at = next;
    }
    return end;
}

uk_rect_t uk_textentry_menu_rect(int x, int y, int bounds_w, int bounds_h)
{
    int w = UK_TEXTENTRY_MENU_WIDTH;
    int h = UK_TEXTENTRY_MENU_ITEMS * UK_TEXTENTRY_MENU_ROW_HEIGHT + 2;
    if (w > bounds_w) w = bounds_w;
    if (h > bounds_h) h = bounds_h;
    if (x + w > bounds_w) x = bounds_w - w;
    if (y + h > bounds_h) y = bounds_h - h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    return (uk_rect_t){x, y, w, h};
}

int uk_textentry_menu_row(uk_rect_t rect, int x, int y)
{
    if (x < rect.x || x >= rect.x + rect.w ||
        y < rect.y || y >= rect.y + rect.h) return -1;
    int row = (y - rect.y - 1) / UK_TEXTENTRY_MENU_ROW_HEIGHT;
    return row >= 0 && row < UK_TEXTENTRY_MENU_ITEMS ? row : -1;
}
