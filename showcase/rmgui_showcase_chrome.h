#ifndef RMGUI_SHOWCASE_CHROME_H
#define RMGUI_SHOWCASE_CHROME_H

#include "rmgui_showcase_internal.h"

/* Period geometry applies only when selected by the caller. The WINDOW
 * geometry exhibit may request its demo explicitly; other pages resolve the
 * active skin, not the exhibit's local demo. Nonperiod skins pass through. */
typedef enum {
    SHOWCASE_CHROME_LEGACY, SHOWCASE_CHROME_TIGER, SHOWCASE_CHROME_VISTA
} showcase_chrome_kind_t;

/* Title reservations in device px. proxy_size=0 omits a proxy. trailing_width
 * reserves shell-only space (Finder collapse pill plus its gap); it must be 0
 * outside that specimen. Nonnegative values; scale_percent must be positive. */
typedef struct {
    showcase_chrome_kind_t kind;
    int scale_percent;
    int proxy_size, proxy_gap, trailing_width;
} showcase_chrome_spec_t;

/* Read-only active-skin mapping; does not inspect WINDOW's local demo state. */
showcase_chrome_kind_t showcase_chrome_active(void);
/* Release the showcase's retained CPU glass work buffer at shutdown. */
void showcase_chrome_shutdown(void);
/* Adapt an already-arranged window, recomputing frame/title/content bands,
 * control faces/group, title free interval/label, drag exclusion and minimum
 * size as one transaction. Labels elide inside the available title interval.
 * Vista uses top-attached close 42x18, minimize/maximize 24x18 logical px,
 * right inset 6, gap 0; absent controls close gaps and restore retains its slot.
 * Tiger uses 14 px lights centred in a 24 px visible title strip, 8 px inset,
 * 7 px gaps and a title/proxy unit centred on the frame, clamped to reservations.
 * Side/bottom borders are Tiger 5/Vista 6 logical px;
 * Vista title is 24 px. CARD geometry remains unchanged. Returns 0, or -1
 * for invalid/nonfitting/overflow geometry, leaving out/proxy unchanged.
 * out may alias arranged. All consumers must use out, never the old geometry. */
int showcase_chrome_reflow(const showcase_chrome_spec_t *spec,
                           const rmgui_window_frame_window_t *arranged,
                           int title_label_width,
                           rmgui_window_frame_window_t *out,
                           rmgui_rect_t *proxy);
/* Arrange through the library then the same reflow transaction. flags and
 * maximized obey rmgui_window_frame_arrange. Returns 0/-1; outputs unchanged
 * on failure. No allocation; proxy may be NULL when proxy_size is zero. */
int showcase_chrome_arrange(const rmgui_style_resolved_t *style,
                            const showcase_chrome_spec_t *spec,
                            rmgui_rect_t frame, int title_label_width,
                            unsigned flags, int maximized,
                            rmgui_window_frame_window_t *out,
                            rmgui_rect_t *proxy);
/* Minimum frame holding content/title/control reservations under the identical
 * adapter. Invalid input/overflow returns {0,0}. No allocation or side effects. */
rmgui_size_t showcase_chrome_measure(const rmgui_style_resolved_t *style,
                                     const showcase_chrome_spec_t *spec,
                                     int title_label_width,
                                     rmgui_size_t content_min, unsigned flags);

#endif
