/* layout_text.c — the kernel's text-leaf measurement: overflow axis policy,
 * the measure-callback seam and the C-side ellipsis measurer. */
#include "layout_internal.h"

#include <string.h>

int rmgui__layout_clamp(int v, int lo, int hi) {
    if (v < lo) return lo;
    return v > hi ? hi : v;
}

int rmgui__layout_nonneg(int v) { return v < 0 ? 0 : v; }

rmgui_layout_axis_overflow_t rmgui_layout_overflow_axis_policy(rmgui_layout_overflow_t overflow,
                                           int horizontal)
{
    switch (overflow) {
    case RMGUI_LAYOUT_OVERFLOW_SCROLL_X:
        return horizontal ? RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL : RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP;
    case RMGUI_LAYOUT_OVERFLOW_SCROLL_Y:
        return horizontal ? RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP : RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL;
    case RMGUI_LAYOUT_OVERFLOW_SCROLL_BOTH:
        return RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL;
    case RMGUI_LAYOUT_OVERFLOW_WRAP:
        return horizontal ? RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP : RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP;
    case RMGUI_LAYOUT_OVERFLOW_ELLIPSIS:
        return horizontal ? RMGUI_LAYOUT_AXIS_OVERFLOW_ELLIPSIS : RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP;
    case RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS:
        return RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS;
    case RMGUI_LAYOUT_OVERFLOW_CLIP:
    default:
        return RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP;
    }
}

int rmgui__layout_scrolls_x(rmgui_layout_overflow_t overflow) {
    return rmgui_layout_overflow_axis_policy(overflow, 1) == RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL;
}

int rmgui__layout_scrolls_y(rmgui_layout_overflow_t overflow) {
    return rmgui_layout_overflow_axis_policy(overflow, 0) == RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL;
}

int rmgui__layout_is_text_leaf(rmgui_layout_node_kind_t kind) {
    return kind == RMGUI_LAYOUT_NODE_KIND_TEXT || kind == RMGUI_LAYOUT_NODE_KIND_BUTTON ||
           kind == RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
}

int rmgui__layout_measure_text(rmgui_layout_t *k, const rmgui_layout_node_t *n,
                             const char *text, int max_w,
                             int *out_w, int *out_h) {
    int w = 0, h = 0;
    if (rmgui__layout_work_check(k) ||
        k->measure_text(k->measure_text_ud, text, n->font_px, max_w,
                        &w, &h) != 0 ||
        w < 0 || h < 0 || rmgui__layout_work_check(k))
        return -1;
    *out_w = w;
    *out_h = h;
    return 0;
}

/* Find the widest UTF-8 prefix plus U+2026 that fits. The fixed buffer and
 * boundary table keep measurement deterministic and allocation-free. */
int rmgui__layout_measure_ellipsis(rmgui_layout_t *k, const rmgui_layout_node_t *n,
                            int max_w, int natural_h,
                            int *out_w, int *out_h,
                            unsigned *out_bytes, unsigned *out_ellipsis) {
    static const char ellipsis[] = "\xE2\x80\xA6";
    size_t boundaries[RMGUI_TEXT_MEASURE_CAP + 1];
    char candidate[RMGUI_TEXT_MEASURE_CAP + sizeof ellipsis];
    const char *text = n->text ? n->text : "";
    size_t len = strlen(text), count = 1, i, lo, hi, best = 0;
    int ew = 0, eh = 0;

    if (out_bytes) *out_bytes = 0;
    if (out_ellipsis) *out_ellipsis = 0;
    if (len >= RMGUI_TEXT_MEASURE_CAP) return -1;
    boundaries[0] = 0;
    for (i = 1; i <= len; ++i)
        if (i == len || ((unsigned char)text[i] & 0xc0u) != 0x80u)
            boundaries[count++] = i;
    if (rmgui__layout_measure_text(k, n, ellipsis, 0, &ew, &eh) != 0) return -1;
    if (max_w <= 0 || ew > max_w) {
        *out_w = rmgui__layout_nonneg(max_w);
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
        if (rmgui__layout_measure_text(k, n, candidate, 0, &w, &h) != 0) return -1;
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
    if (rmgui__layout_measure_text(k, n, candidate, 0, out_w, out_h) != 0) return -1;
    if (*out_h == 0) *out_h = natural_h;
    if (out_bytes) *out_bytes = (unsigned)i;
    if (out_ellipsis) *out_ellipsis = 1;
    return 0;
}
