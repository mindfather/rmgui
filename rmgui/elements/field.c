/* uk_textentry.c — the ONE owner of every editable text buffer in the
 * client (#615, #639, #643; split out in #876).
 *
 * Responsibility: bind/adopt, insert/backspace/delete-selection, caret and
 * selection motion, the single wrap/growth/scroll pass
 * (rmgui_field_layout / _layout_text), row scrolling clamped by
 * that same pass, byte-at-point hit testing, and the shared context-menu
 * geometry. The caret is always derived from THIS buffer, never from a
 * published tree, a painter snapshot or a per-frame append; `first`
 * follows the caret and is derived, never retained, so two painters
 * cannot disagree about a text origin or a scroll offset.
 *
 * State/authority owner: none at file scope. The buffer is host storage
 * bound once (rmgui_field_bind); `view_row` is the one retained piece of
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

#include "field.h"

#include <string.h>

#include "draw.h"
#include "font.h"
#include "paint.h"
#include "paint_internal.h"

static int textentry_continuation(const rmgui_field_t *e, size_t at)
{
    return at < e->length && ((unsigned char)e->text[at] & 0xc0u) == 0x80u;
}

size_t rmgui_field_align(const rmgui_field_t *entry, size_t byte)
{
    if (!entry || !entry->text) return 0;
    if (byte > entry->length) return entry->length;
    while (byte && textentry_continuation(entry, byte)) --byte;
    return byte;
}

static void textentry_realign(rmgui_field_t *e)
{
    e->caret = rmgui_field_align(e, e->caret);
    e->anchor = rmgui_field_align(e, e->anchor);
}

void rmgui_field_scroll_to_caret(rmgui_field_t *entry)
{
    if (!entry) return;
    entry->view_row = 0;
    entry->view_explicit = 0;
}

void rmgui_field_bind(rmgui_field_t *entry, char *storage, size_t capacity)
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

int rmgui_field_adopt(rmgui_field_t *entry, const char *text, size_t length)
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
    if (changed) rmgui_field_scroll_to_caret(entry);
    return changed;
}

int rmgui_field_selection(const rmgui_field_t *entry,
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

int rmgui_field_delete_selection(rmgui_field_t *entry)
{
    size_t start, end;
    if (!rmgui_field_selection(entry, &start, &end)) return 0;
    memmove(entry->text + start, entry->text + end, entry->length - end);
    entry->length -= end - start;
    entry->text[entry->length] = '\0';
    entry->caret = entry->anchor = start;
    rmgui_field_scroll_to_caret(entry);
    return 1;
}

/* A bounded field accepts what fits and stops on a codepoint boundary: a
 * paste larger than the remaining room fills the field instead of being
 * dropped, and never lands a partial UTF-8 sequence in the buffer. */
int rmgui_field_insert(rmgui_field_t *entry, const char *bytes,
    size_t length)
{
    if (!entry || !entry->text || (!bytes && length)) return -1;
    if (!length) return 0;
    size_t removed = 0, start, end;
    if (rmgui_field_selection(entry, &start, &end)) removed = end - start;
    size_t room = entry->capacity - (entry->length - removed);
    if (length > room) {
        length = room;
        while (length && ((unsigned char)bytes[length] & 0xc0u) == 0x80u)
            --length;
        if (!length) return 0;
    }
    rmgui_field_delete_selection(entry);
    size_t at = rmgui_field_align(entry, entry->caret);
    memmove(entry->text + at + length, entry->text + at, entry->length - at);
    memcpy(entry->text + at, bytes, length);
    entry->length += length;
    entry->text[entry->length] = '\0';
    entry->caret = entry->anchor = at + length;
    rmgui_field_scroll_to_caret(entry);
    return 1;
}

int rmgui_field_backspace(rmgui_field_t *entry)
{
    if (!entry || !entry->text) return -1;
    if (rmgui_field_delete_selection(entry)) return 1;
    size_t at = rmgui_field_align(entry, entry->caret);
    if (!at) return 0;
    size_t previous = at - 1;
    while (previous && textentry_continuation(entry, previous)) --previous;
    memmove(entry->text + previous, entry->text + at, entry->length - at);
    entry->length -= at - previous;
    entry->text[entry->length] = '\0';
    entry->caret = entry->anchor = previous;
    rmgui_field_scroll_to_caret(entry);
    return 1;
}

void rmgui_field_caret_set(rmgui_field_t *entry, size_t byte)
{
    if (!entry || !entry->text) return;
    entry->caret = entry->anchor = rmgui_field_align(entry, byte);
    rmgui_field_scroll_to_caret(entry);
}

void rmgui_field_move(rmgui_field_t *entry, int delta, int edge)
{
    if (!entry || !entry->text) return;
    size_t at = rmgui_field_align(entry, entry->caret);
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
    rmgui_field_scroll_to_caret(entry);
}

void rmgui_field_select_all(rmgui_field_t *entry)
{
    if (!entry || !entry->text) return;
    entry->anchor = 0;
    entry->caret = entry->length;
    rmgui_field_scroll_to_caret(entry);
}

void rmgui_field_select_none(rmgui_field_t *entry)
{
    if (!entry || !entry->text) return;
    entry->anchor = entry->caret = rmgui_field_align(entry, entry->caret);
    entry->dragging = 0;
}

/* Exact span width through the trusted prefix provider when the host has
 * one, otherwise the generic measurer over a bounded copy. Both routes are
 * the same providers the painters use, so a caret and a glyph pen agree. */
static int textentry_span_width(const rmgui_field_metrics_t *m,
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
    char scratch[RMGUI_TEXT_MEASURE_CAP];
    if (end - start >= sizeof scratch) return -1;
    memcpy(scratch, text + start, end - start);
    scratch[end - start] = '\0';
    if (!m->measure ||
        m->measure(m->userdata, scratch, m->font_px, 0, &w, &h) != 0)
        return -1;
    *width = w;
    return 0;
}

int rmgui_field_layout_text(const char *text, size_t length, size_t caret,
    const rmgui_field_metrics_t *metrics, rmgui_field_layout_t *out)
{
    if (!text || !metrics || !out || !metrics->measure ||
        metrics->font_px < 1 || metrics->line_height < 1) return -1;
    memset(out, 0, sizeof *out);
    if (caret > length) caret = length;
    while (caret && ((unsigned char)text[caret] & 0xc0u) == 0x80u) --caret;
    size_t offset = 0;
    size_t caret_line = 0;
    while (out->count < RMGUI_FIELD_FLOW_LINES) {
        rmgui_text_line_t line;
        if (rmgui_text_flow_line_prefix(text, length, offset,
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
                out->count < RMGUI_FIELD_FLOW_LINES) {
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
    rmgui_text_prefix_cursor_t cursor;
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
static void textentry_apply_view(rmgui_field_layout_t *out,
    const rmgui_field_metrics_t *metrics, size_t row)
{
    size_t last = out->count > out->visible ? out->count - out->visible : 0;
    if (row > last) row = last;
    out->first = row;
    out->caret_y = ((int)out->caret_line - (int)out->first) *
        metrics->line_height;
    out->caret_in_view = out->caret_line >= out->first &&
        out->caret_line < out->first + out->visible;
}

int rmgui_field_layout(const rmgui_field_t *entry,
    const rmgui_field_metrics_t *metrics, rmgui_field_layout_t *out)
{
    if (!entry || !entry->text) return -1;
    if (rmgui_field_layout_text(entry->text, entry->length,
            rmgui_field_align(entry, entry->caret), metrics, out))
        return -1;
    if (entry->view_explicit) textentry_apply_view(out, metrics,
        entry->view_row);
    return 0;
}

int rmgui_field_scroll_rows(rmgui_field_t *entry,
    const rmgui_field_metrics_t *metrics, int rows)
{
    rmgui_field_layout_t flow;
    if (!entry || !entry->text || !metrics) return -1;
    if (rmgui_field_layout(entry, metrics, &flow)) return -1;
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

size_t rmgui_field_byte_at(const rmgui_field_t *entry,
    const rmgui_field_metrics_t *metrics,
    const rmgui_field_layout_t *layout, int dx, int dy)
{
    if (!entry || !entry->text || !metrics || !layout || !layout->count ||
        metrics->line_height < 1) return 0;
    size_t row = dy < 0 ? 0 : (size_t)(dy / metrics->line_height);
    row += layout->first;
    if (row >= layout->count) row = layout->count - 1;
    size_t start = layout->lines[row].start, end = layout->lines[row].end;
    if (dx <= 0) return start;
    rmgui_text_prefix_cursor_t cursor;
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

rmgui_rect_t rmgui_field_menu_rect(int x, int y, int bounds_w, int bounds_h)
{
    int w = RMGUI_FIELD_MENU_WIDTH;
    int h = RMGUI_FIELD_MENU_ITEMS * RMGUI_FIELD_MENU_ROW_HEIGHT + 2;
    if (w > bounds_w) w = bounds_w;
    if (h > bounds_h) h = bounds_h;
    if (x + w > bounds_w) x = bounds_w - w;
    if (y + h > bounds_h) y = bounds_h - h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    return (rmgui_rect_t){x, y, w, h};
}

int rmgui_field_menu_row(rmgui_rect_t rect, int x, int y)
{
    if (x < rect.x || x >= rect.x + rect.w ||
        y < rect.y || y >= rect.y + rect.h) return -1;
    int row = (y - rect.y - 1) / RMGUI_FIELD_MENU_ROW_HEIGHT;
    return row >= 0 && row < RMGUI_FIELD_MENU_ITEMS ? row : -1;
}

int rmgui_field_flow(const rmgui_field_t *entry, const char *text,
                         size_t length, size_t caret,
                         rmgui_field_metrics_t *metrics,
                         rmgui_field_layout_t *flow)
{
    if (metrics == NULL || flow == NULL)
        return -1;
    if (entry != NULL ? rmgui_field_layout(entry, metrics, flow)
                      : rmgui_field_layout_text(text, length, caret,
                                                 metrics, flow))
        return -1;
    if (flow->count <= flow->visible ||
        metrics->content_w <= RMGUI_SCROLL_BAR_WIDTH)
        return 0;
    metrics->content_w -= RMGUI_SCROLL_BAR_WIDTH;
    return entry != NULL
               ? rmgui_field_layout(entry, metrics, flow)
               : rmgui_field_layout_text(text, length, caret, metrics,
                                          flow);
}

int rmgui_field_scroll(rmgui_rect_t box, const rmgui_field_layout_t *flow,
                           int line_height, rmgui_scroll_t *out)
{
    if (out == NULL)
        return 0;
    memset(out, 0, sizeof *out);
    if (flow == NULL || line_height < 1 || box.h < 1 || !flow->visible ||
        box.w <= RMGUI_SCROLL_BAR_WIDTH || flow->count <= flow->visible)
        return 0;
    out->axes = RMGUI_SCROLL_AXES_Y;
    out->scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    out->thickness = RMGUI_SCROLL_BAR_WIDTH;
    out->offset_y = (int)flow->first * line_height;
    rmgui_scroll_layout(out, (int)flow->count * line_height,
                           (int)flow->visible * line_height,
                           box.x + box.w - RMGUI_SCROLL_BAR_WIDTH, box.y, box.h);
    return out->bar_w > 0 && out->bar_h > 0;
}

int rmgui_field_scroll_row(const rmgui_scroll_t *bar, int line_height,
                               int x, int y)
{
    int travel;
    int max_offset;
    int target;

    if (bar == NULL || line_height < 1 || bar->bar_w <= 0 ||
        bar->bar_h <= 0 || x < bar->bar_x || x >= bar->bar_x + bar->bar_w)
        return -1;
    travel = bar->bar_h - bar->thumb_h;
    max_offset = bar->content_h - bar->viewport_h;
    if (travel <= 0 || max_offset <= 0)
        return 0;
    target = y - bar->bar_y - bar->thumb_h / 2;
    if (target < 0)
        target = 0;
    if (target > travel)
        target = travel;
    return (int)(((long long)target * max_offset / travel +
                  line_height / 2) / line_height);
}

void rmgui_field_paint_text(rmgui_fb_t *fb, int text_x, int text_y,
                          rmgui_rect_t clip, const char *text,
                          const rmgui_field_layout_t *flow,
                          int line_height, int font_px,
                          rmgui_color_t color, size_t sel_start,
                          size_t sel_end, int caret_visible)
{
    if (fb == NULL || text == NULL || flow == NULL)
        return;
    for (size_t row=flow->first;row<flow->count &&
            row<flow->first+flow->visible;++row) {
        size_t start=flow->lines[row].start, end=flow->lines[row].end;
        int y=text_y+(int)(row-flow->first)*line_height;
        if (end>start) {
            char line[RMGUI_PAINT_LINE_CAP+1];
            size_t bytes=end-start<RMGUI_PAINT_LINE_CAP ? end-start :
                RMGUI_PAINT_LINE_CAP;
            memcpy(line,text+start,bytes);
            line[bytes]=0;
            rmgui_font_draw_scaled_clipped(fb,text_x,y,line,font_px,1.0,
                clip.x,clip.y,clip.w,clip.h,color.r,color.g,color.b,color.a);
        }
        if (sel_end<=sel_start) continue;
        size_t a=sel_start>start?sel_start:start;
        size_t b=sel_end<end?sel_end:end;
        if (a>=b) continue;
        int width=rmgui_font_measure_n(text+start,end-start,font_px);
        int x0=width-rmgui_font_measure_n(text+a,end-a,font_px);
        int x1=width-rmgui_font_measure_n(text+b,end-b,font_px);
        rmgui_rect_t box=rmgui_rect_intersect((rmgui_rect_t){text_x+x0,y,
            x1-x0,line_height},clip);
        int scale=RMGUI_FB_SCALE(fb);
        for (int py=box.y*scale;py<(box.y+box.h)*scale;++py)
            for (int px=box.x*scale;px<(box.x+box.w)*scale;++px) {
                uint8_t *pixel=fb->pixels+((size_t)py*fb->width+px)*4;
                pixel[0]=255-pixel[0];
                pixel[1]=255-pixel[1];
                pixel[2]=255-pixel[2];
            }
    }
    if (!caret_visible) return;
    rmgui__paint_rule(fb, text_x + flow->caret_x, text_y + flow->caret_y, 1,
                   line_height, clip, color);
}
