/* uk_textflow.c — shared bounded paragraph line breaking and overflow
 * policy (#876).
 *
 * Responsibility: the allocation-free wrap/ellipsis pass every text
 * consumer shares (uk_text_flow_line, uk_text_flow_line_prefix), the
 * overflow axis policy table, and the C-side ellipsis measurer. Offset and
 * returned endpoints are UTF-8 boundaries; runs deliberately are not
 * inputs to the break algorithm.
 *
 * State/authority owner: none at file scope. The prefix cursor is caller
 * storage (uk_text_prefix_cursor_t in uk_kernel.h).
 *
 * Dependencies: libc only, the measure seams (uk_measure_text_fn /
 * uk_measure_text_prefix_fn) supplied per call, and the uk_work_check seam
 * from uk_measure.c through the family header.
 *
 * Boundary: library-side (rmgui), pure text metrics — no rendering, no
 * kernel-object mutation. Editing state belongs to uk_textentry.c.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876).
 */

#include "uk_kernel_internal.h"

#include <string.h>

int uk_clamp_int(int v, int lo, int hi) {
    if (v < lo) return lo;
    return v > hi ? hi : v;
}

int uk_nonneg(int v) { return v < 0 ? 0 : v; }

uk_axis_overflow_t uk_overflow_axis_policy(uk_overflow_t overflow,
                                           int horizontal)
{
    switch (overflow) {
    case UK_OVERFLOW_SCROLL_X:
        return horizontal ? UK_AXIS_OVERFLOW_SCROLL : UK_AXIS_OVERFLOW_CLIP;
    case UK_OVERFLOW_SCROLL_Y:
        return horizontal ? UK_AXIS_OVERFLOW_CLIP : UK_AXIS_OVERFLOW_SCROLL;
    case UK_OVERFLOW_SCROLL_BOTH:
        return UK_AXIS_OVERFLOW_SCROLL;
    case UK_OVERFLOW_WRAP:
        return horizontal ? UK_AXIS_OVERFLOW_WRAP : UK_AXIS_OVERFLOW_CLIP;
    case UK_OVERFLOW_ELLIPSIS:
        return horizontal ? UK_AXIS_OVERFLOW_ELLIPSIS : UK_AXIS_OVERFLOW_CLIP;
    case UK_OVERFLOW_ASSERT_FITS:
        return UK_AXIS_OVERFLOW_ASSERT_FITS;
    case UK_OVERFLOW_CLIP:
    default:
        return UK_AXIS_OVERFLOW_CLIP;
    }
}

int uk_overflow_scroll_x(uk_overflow_t overflow) {
    return uk_overflow_axis_policy(overflow, 1) == UK_AXIS_OVERFLOW_SCROLL;
}

int uk_overflow_scroll_y(uk_overflow_t overflow) {
    return uk_overflow_axis_policy(overflow, 0) == UK_AXIS_OVERFLOW_SCROLL;
}

int uk_text_leaf(uk_node_kind_t kind) {
    return kind == UK_NODE_TEXT || kind == UK_NODE_BUTTON ||
           kind == UK_NODE_SELECTABLE;
}

int uk_call_text_measure(uk_kernel_t *k, const uk_node_t *n,
                             const char *text, int max_w,
                             int *out_w, int *out_h) {
    int w = 0, h = 0;
    if (uk_work_check(k) ||
        k->measure_text(k->measure_text_ud, text, n->font_px, max_w,
                        &w, &h) != 0 ||
        w < 0 || h < 0 || uk_work_check(k))
        return -1;
    *out_w = w;
    *out_h = h;
    return 0;
}

/* Find the widest UTF-8 prefix plus U+2026 that fits. The fixed buffer and
 * boundary table keep measurement deterministic and allocation-free. */
int uk_measure_ellipsis(uk_kernel_t *k, const uk_node_t *n,
                            int max_w, int natural_h,
                            int *out_w, int *out_h,
                            unsigned *out_bytes, unsigned *out_ellipsis) {
    static const char ellipsis[] = "\xE2\x80\xA6";
    size_t boundaries[UK_TEXT_MEASURE_CAP + 1];
    char candidate[UK_TEXT_MEASURE_CAP + sizeof ellipsis];
    const char *text = n->text ? n->text : "";
    size_t len = strlen(text), count = 1, i, lo, hi, best = 0;
    int ew = 0, eh = 0;

    if (out_bytes) *out_bytes = 0;
    if (out_ellipsis) *out_ellipsis = 0;
    if (len >= UK_TEXT_MEASURE_CAP) return -1;
    boundaries[0] = 0;
    for (i = 1; i <= len; ++i)
        if (i == len || ((unsigned char)text[i] & 0xc0u) != 0x80u)
            boundaries[count++] = i;
    if (uk_call_text_measure(k, n, ellipsis, 0, &ew, &eh) != 0) return -1;
    if (max_w <= 0 || ew > max_w) {
        *out_w = uk_nonneg(max_w);
        *out_h = eh > 0 ? eh : natural_h;
        return 0;
    }
    lo = 0;
    hi = count - 1;
    while (lo <= hi) {
        size_t mid = lo + (hi - lo) / 2;
        size_t bytes = boundaries[mid];
        int w = 0, h = 0;
        memcpy(candidate, text, bytes);
        memcpy(candidate + bytes, ellipsis, sizeof ellipsis);
        if (uk_call_text_measure(k, n, candidate, 0, &w, &h) != 0) return -1;
        if (w <= max_w) {
            best = mid;
            lo = mid + 1;
        } else {
            if (mid == 0) break;
            hi = mid - 1;
        }
    }
    i = boundaries[best];
    memcpy(candidate, text, i);
    memcpy(candidate + i, ellipsis, sizeof ellipsis);
    if (uk_call_text_measure(k, n, candidate, 0, out_w, out_h) != 0) return -1;
    if (*out_h == 0) *out_h = natural_h;
    if (out_bytes) *out_bytes = (unsigned)i;
    if (out_ellipsis) *out_ellipsis = 1;
    return 0;
}

/* A token wider than the whole line has no break point to prefer, so the
 * standard text-entry answer is to break inside it: the largest whole-
 * codepoint prefix that fits, and at least one codepoint so the flow always
 * advances. Word boundaries stay preferred -- this runs only when the first
 * token of a row already overflows (#643). */
static int text_break_anywhere(const char *text, size_t offset, size_t end,
    int font_px, int max_w, uk_measure_text_fn measure, void *userdata,
    char *candidate, uk_text_line_t *line)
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
    int font_px, int max_w, uk_measure_text_fn measure, void *userdata,
    uk_text_line_t *line)
{
    char candidate[UK_TEXT_MEASURE_CAP];
    if (!text || !measure || !line || length >= sizeof candidate ||
        offset > length)
        return -1;
    size_t limit = offset;
    while (limit < length && text[limit] != '\n') ++limit;
    memcpy(candidate, text + offset, limit - offset);
    candidate[limit - offset] = 0;
    *line = (uk_text_line_t){offset, offset, 0, 0};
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
    int max_w, uk_measure_text_prefix_fn prefix, void *userdata,
    uk_text_line_t *line)
{
    uk_text_prefix_cursor_t scan;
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

int uk_text_flow_line_prefix(
    const char *text, size_t length, size_t offset, int font_px, int max_w,
    uk_measure_text_fn measure, uk_measure_text_prefix_fn prefix,
    void *userdata, uk_text_line_t *line)
{
    if (!prefix)
        return text_flow_fallback(text, length, offset, font_px, max_w,
                                  measure, userdata, line);
    if (!text || !measure || !line || length >= UK_TEXT_MEASURE_CAP ||
        offset > length)
        return -1;
    uk_text_prefix_cursor_t cursor;
    memset(&cursor, 0, sizeof(cursor));
    *line = (uk_text_line_t){offset, offset, 0, 0};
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

int uk_text_flow_line(const char *text, size_t length, size_t offset,
    int font_px, int max_w, uk_measure_text_fn measure, void *userdata,
    uk_text_line_t *line)
{
    return text_flow_fallback(text, length, offset, font_px, max_w,
                              measure, userdata, line);
}

/* ---- Shared text-entry authority (#615, #639, #643) -------------------- */
