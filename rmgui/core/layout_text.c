/* layout_text.c — text-leaf measurement through the host callback and the
 * allocation-free ellipsis fit. */
#include "layout_internal.h"

#include <string.h>

int rmgui__layout_measure_text(rmgui_layout_t *k, const rmgui_layout_entry_t *e,
                               const char *text, int max_w, int *out_w, int *out_h)
{
    int w = 0, h = 0;
    const void *ud = e->text_measure_userdata ? e->text_measure_userdata : k->measure_text_ud;
    if (k->measure_text(ud, text, e->font_px, max_w, &w, &h) != 0 ||
        w < 0 || h < 0)
        return -1;
    *out_w = w;
    *out_h = h;
    return 0;
}

/* Binary search over byte offsets, each snapped down to a UTF-8 boundary:
 * the largest boundary whose prefix width plus the U+2026 width fits wins.
 * Candidate prefixes are NUL-terminated in the kernel's text scratch. */
int rmgui__layout_measure_ellipsis(rmgui_layout_t *k, const rmgui_layout_entry_t *e,
                                   int max_w, int natural_h, int *out_w, int *out_h,
                                   unsigned *out_bytes, uint8_t *out_ellipsis)
{
    static const char ellipsis[] = "\xe2\x80\xa6";
    const char *text = e->text ? e->text : "";
    size_t len = strlen(text), lo = 0, hi, best = 0;
    int ellipsis_w = 0, ellipsis_h = 0, best_w, best_h;
    if (len >= RMGUI_TEXT_MEASURE_CAP ||
        rmgui__layout_measure_text(k, e, ellipsis, 0, &ellipsis_w, &ellipsis_h) != 0)
        return -1;
    best_w = ellipsis_w;
    best_h = ellipsis_h;
    *out_bytes = 0;
    *out_ellipsis = 0;
    if (max_w <= 0 || best_w > max_w) {
        *out_w = rmgui__layout_nonneg(max_w);
        *out_h = best_h > 0 ? best_h : natural_h;
        return 0;
    }
    hi = len;
    while (lo <= hi) {
        size_t mid = lo + (hi - lo) / 2, bytes = mid;
        int w = 0, h = 0;
        while (bytes > 0 && bytes < len && ((unsigned char)text[bytes] & 0xc0u) == 0x80u)
            --bytes;
        memcpy(k->text_scratch, text, bytes);
        k->text_scratch[bytes] = '\0';
        if (rmgui__layout_measure_text(k, e, k->text_scratch, 0, &w, &h) != 0)
            return -1;
        if ((int64_t)w + ellipsis_w <= max_w) {
            if (bytes >= best) {
                best = bytes;
                best_w = w + ellipsis_w;
                best_h = h > ellipsis_h ? h : ellipsis_h;
            }
            lo = mid + 1;
        } else {
            if (mid == 0)
                break;
            hi = mid - 1;
        }
    }
    *out_w = best_w;
    *out_h = best_h > 0 ? best_h : natural_h;
    *out_bytes = (unsigned)best;
    *out_ellipsis = 1;
    return 0;
}

int rmgui__layout_measure_text_leaf(rmgui_layout_t *k, const rmgui_layout_entry_t *e,
                                    int max_w, int *out_w, int *out_h)
{
    const char *text = e->text ? e->text : "";
    rmgui_layout_axis_overflow_t x = rmgui__layout_axis_policy(e->overflow, RMGUI_LAYOUT_AXIS_X);
    int natural_w = 0, natural_h = 0;
    unsigned bytes;
    uint8_t shown;
    if (x == RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP && max_w > 0 && max_w != RMGUI__LAYOUT_UNBOUNDED)
        return rmgui__layout_measure_text(k, e, text, max_w, out_w, out_h);
    if (rmgui__layout_measure_text(k, e, text, 0, &natural_w, &natural_h) != 0)
        return -1;
    if (x == RMGUI_LAYOUT_AXIS_OVERFLOW_ELLIPSIS && natural_w > max_w)
        return rmgui__layout_measure_ellipsis(k, e, max_w, natural_h, out_w, out_h,
                                              &bytes, &shown);
    *out_w = natural_w;
    *out_h = natural_h;
    return 0;
}
