/* text.c — shared paragraph line breaking. Offset and returned
 * endpoints are UTF-8 boundaries; the measure seams are supplied per call. */
#include "text.h"

#include <string.h>

/* Breaks inside a token that alone overflows the line: the largest
 * whole-codepoint prefix that fits, at least one codepoint so the flow
 * always advances. */
static int text_break_anywhere(const char *text, size_t offset, size_t end,
    int font_px, int max_w, rmgui_text_measure_fn measure, const void *userdata,
    char *candidate, rmgui_text_line_t *line)
{
    size_t at = offset, fit = offset;
    int fit_w = 0, fit_h = 0;
    while (at < end) {
        size_t next = at + 1;
        while (next < end && ((unsigned char)text[next] & 0xc0u) == 0x80u)
            ++next;
        char saved = candidate[next - offset];
        candidate[next - offset] = 0;
        int w = 0, h = 0;
        int result = measure(userdata, candidate, font_px, 0, &w, &h);
        candidate[next - offset] = saved;
        if (result || w < 0 || h < 1) return -1;
        if (w > max_w && fit > offset) break;
        fit = next;
        fit_w = w;
        fit_h = h;
        at = next;
        if (w > max_w) break;
    }
    line->end = line->next = fit;
    line->width = fit_w;
    line->height = fit_h;
    return 0;
}

static int text_flow_fallback(const char *text, size_t length, size_t offset,
    int font_px, int max_w, rmgui_text_measure_fn measure, const void *userdata,
    char *candidate, size_t capacity, rmgui_text_line_t *line)
{
    if (!text || !measure || !line || !candidate || offset > length)
        return -1;
    size_t limit = offset;
    while (limit < length && text[limit] != '\n') ++limit;
    if (limit - offset >= capacity)
        return -1;
    memcpy(candidate, text + offset, limit - offset);
    candidate[limit - offset] = 0;
    *line = (rmgui_text_line_t){offset, offset, 0, 0};
    size_t end = offset;
    do {
        while (end < limit && (text[end] == ' ' || text[end] == '\t')) ++end;
        while (end < limit && text[end] != ' ' && text[end] != '\t') ++end;
        char saved = candidate[end - offset];
        candidate[end - offset] = 0;
        int w = 0, h = 0;
        int result = measure(userdata, candidate, font_px, 0, &w, &h);
        candidate[end - offset] = saved;
        if (result || w < 0 || h < 1)
            return -1;
        if (max_w > 0 && w > max_w && line->end > offset) return 0;
        if (max_w > 0 && w > max_w)
            return text_break_anywhere(text, offset, end, font_px, max_w,
                                       measure, userdata, candidate, line);
        line->end = end;
        line->width = w;
        line->height = h;
        size_t next = end;
        while (next < limit && (text[next] == ' ' || text[next] == '\t'))
            ++next;
        line->next = next == limit && limit < length ? limit + 1 : next;
        if (end == limit || (max_w > 0 && w >= max_w)) return 0;
    } while (end < limit);
    return 0;
}

/* The prefix cursor is forward-only, so the in-token scan takes a fresh one
 * of its own rather than rewinding the row's. Same rule as the fallback:
 * largest fitting whole-codepoint prefix, minimum one codepoint. */
static int text_break_anywhere_prefix(
    const char *text, size_t length, size_t offset, size_t end, int font_px,
    int max_w, rmgui_text_prefix_fn prefix, const void *userdata,
    rmgui_text_line_t *line)
{
    rmgui_text_prefix_cursor_t scan;
    size_t at = offset, fit = offset;
    int fit_w = 0, fit_h = 0;
    memset(&scan, 0, sizeof scan);
    while (at < end) {
        size_t next = at + 1;
        while (next < end && ((unsigned char)text[next] & 0xc0u) == 0x80u)
            ++next;
        int w = 0, h = 0;
        if (prefix(userdata, text, length, offset, next, font_px,
                   scan.bytes, &w, &h) != 0 || w < 0 || h < 1)
            return -1;
        if (w > max_w && fit > offset) break;
        fit = next;
        fit_w = w;
        fit_h = h;
        at = next;
        if (w > max_w) break;
    }
    line->end = line->next = fit;
    line->width = fit_w;
    line->height = fit_h;
    return 0;
}

static int text_flow_prefix(
    const char *text, size_t length, size_t offset, int font_px, int max_w,
    rmgui_text_measure_fn measure, rmgui_text_prefix_fn prefix,
    const void *userdata, char *scratch, size_t scratch_capacity,
    rmgui_text_line_t *line)
{
    if (!prefix)
        return text_flow_fallback(text, length, offset, font_px, max_w,
                                  measure, userdata, scratch, scratch_capacity,
                                  line);
    if (!text || !line || offset > length)
        return -1;
    rmgui_text_prefix_cursor_t cursor;
    memset(&cursor, 0, sizeof(cursor));
    *line = (rmgui_text_line_t){offset, offset, 0, 0};
    size_t end = offset;
    do {
        while (end < length && text[end] != '\n' &&
               (text[end] == ' ' || text[end] == '\t'))
            ++end;
        while (end < length && text[end] != '\n' &&
               text[end] != ' ' && text[end] != '\t')
            ++end;
        int w = 0, h = 0;
        if (prefix(userdata, text, length, offset, end, font_px,
                   cursor.bytes, &w, &h) != 0 || w < 0 || h < 1)
            return -1;
        if (max_w > 0 && w > max_w && line->end > offset)
            return 0;
        if (max_w > 0 && w > max_w)
            return text_break_anywhere_prefix(text, length, offset, end,
                font_px, max_w, prefix, userdata, line);
        line->end = end;
        line->width = w;
        line->height = h;
        size_t next = end;
        while (next < length && text[next] != '\n' &&
               (text[next] == ' ' || text[next] == '\t'))
            ++next;
        line->next =
            next < length && text[next] == '\n' ? next + 1 : next;
        if (end == length || (end < length && text[end] == '\n') ||
            (max_w > 0 && w >= max_w))
            return 0;
    } while (end < length);
    return 0;
}

int rmgui_text_flow_line_prefix(
    const char *text, size_t length, size_t offset, int font_px, int max_w,
    rmgui_text_measure_fn measure, rmgui_text_prefix_fn prefix,
    const void *userdata, char *scratch, size_t scratch_capacity,
    rmgui_text_line_t *line)
{
    rmgui_text_line_t result;
    if (!line || text_flow_prefix(text, length, offset, font_px, max_w,
            measure, prefix, userdata, scratch, scratch_capacity, &result) != 0)
        return -1;
    *line = result;
    return 0;
}

int rmgui_text_flow_line(const char *text, size_t length, size_t offset,
    int font_px, int max_w, rmgui_text_measure_fn measure, const void *userdata,
    char *scratch, size_t scratch_capacity, rmgui_text_line_t *line)
{
    return rmgui_text_flow_line_prefix(text, length, offset, font_px, max_w,
        measure, NULL, userdata, scratch, scratch_capacity, line);
}
