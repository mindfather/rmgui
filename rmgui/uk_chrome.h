/* uk_chrome.h — the desktop chrome passenger vocabulary (#876):
 * declaration structs (metrics, window declarations, desktop declaration)
 * and the produced catalog, plus the transactional uk_chrome_catalog
 * entry point implemented in rmgui/uk_chrome.c. Allocation-free desktop
 * chrome geometry: the shell declares only frames, label widths, content
 * minimums and fixed metrics; the kernel produces every rectangle
 * consumed by paint and pointer hit-testing, half-open on their right and
 * bottom edges.
 *
 * State/authority owner: none — pure vocabulary; geometry authority is
 * uk_chrome.c at arrange time.
 *
 * Dependencies: uk_rect_t from uk_kernel.h (mutual include; uk_kernel.h
 * defines uk_rect_t before including this header).
 *
 * Boundary: library-side (rmgui) passenger header; included by uk_kernel.h
 * so consumers need no new include after the #876 move.
 *
 * Provenance: declarations moved byte-verbatim from client/src/uk_kernel.h
 * (#876); guard, doc and include lines are the split's additions.
 */
#ifndef AUTOMUGEN_UK_CHROME_H
#define AUTOMUGEN_UK_CHROME_H

#include "uk_kernel.h"

/* Allocation-free desktop chrome geometry. The shell declares only frames,
 * label widths, content minimums, and fixed metrics; this kernel produces
 * every rectangle consumed by paint and pointer hit-testing. Rectangles are
 * half-open on their right and bottom edges. */
#define UK_CHROME_MAX_WINDOWS 80
#define UK_CHROME_MAX_TRAY_CELLS 3

typedef struct {
    int border;
    int frame_inner_inset;
    int title_h;
    int content_top;
    int close_w, close_h, close_right, close_top, close_face_inset;
    int card_margin, card_close_hit, card_close_face;
    int minimize_gap;
    int resize_grip;
    int resize_edge;
    int title_label_top;
    int font_h;
    int taskbar_y, taskbar_h;
    int taskbar_first_x, taskbar_gap, taskbar_label_pad_x;
    int tray_cell_w;
    size_t tray_count;
    int clock_w, clock_right_pad, clock_label_w;
    uk_rect_t start_orb;
    int cursor_w, cursor_h;
} uk_chrome_metrics_t;

typedef struct {
    uk_rect_t frame;
    int title_label_w;
    int taskbar_desired_w;
    int taskbar_min_w;
    int min_content_w, min_content_h;
    int chrome_kind; /* 0 = standard shell chrome, 1 = rounded card */
} uk_chrome_window_decl_t;

typedef struct {
    uk_rect_t desktop;
    uk_chrome_metrics_t metrics;
    uk_chrome_window_decl_t windows[UK_CHROME_MAX_WINDOWS];
    size_t window_count;
    size_t taskbar_count;
    int cursor_x, cursor_y;
} uk_chrome_decl_t;

typedef struct {
    uk_rect_t frame;
    uk_rect_t frame_inner;
    uk_rect_t title;
    uk_rect_t title_label;
    uk_rect_t content;
    uk_rect_t close_button;
    uk_rect_t close_face;
    uk_rect_t minimize_button;
    uk_rect_t minimize_face;
    uk_rect_t drag_handle;
    uk_rect_t resize_lt, resize_rt, resize_lb, resize_rb;
    uk_rect_t resize_l, resize_t, resize_r, resize_b;
    int min_frame_w, min_frame_h;
    int card_radius; /* nonzero only for card chrome */
} uk_chrome_window_t;

typedef struct {
    uk_rect_t desktop_fill;
    uk_rect_t taskbar;
    uk_rect_t taskbar_cells[UK_CHROME_MAX_WINDOWS];
    uk_rect_t taskbar_labels[UK_CHROME_MAX_WINDOWS];
    uk_rect_t taskbar_separators[UK_CHROME_MAX_WINDOWS];
    size_t taskbar_count;
    uk_rect_t tray;
    uk_rect_t tray_cells[UK_CHROME_MAX_TRAY_CELLS];
    size_t tray_count;
    uk_rect_t clock_cell;
    uk_rect_t clock_label;
    uk_rect_t clock_separator;
    uk_rect_t start_orb;
    uk_rect_t cursor;
    uk_chrome_window_t windows[UK_CHROME_MAX_WINDOWS];
    size_t window_count;
} uk_chrome_catalog_t;

/* Transactional: invalid declarations return -1 without modifying `out`. */
int uk_chrome_catalog(const uk_chrome_decl_t *declaration,
                      uk_chrome_catalog_t *out);

#endif /* AUTOMUGEN_UK_CHROME_H */
