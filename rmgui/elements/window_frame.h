/* uk_chrome.h — the desktop chrome passenger vocabulary (#876):
 * declaration structs (metrics, window declarations, desktop declaration)
 * and the produced catalog, plus the transactional rmgui_window_frame_catalog
 * entry point implemented in rmgui/uk_chrome.c. Allocation-free desktop
 * chrome geometry: the shell declares only frames, label widths, content
 * minimums and fixed metrics; the kernel produces every rectangle
 * consumed by paint and pointer hit-testing, half-open on their right and
 * bottom edges.
 *
 * State/authority owner: none — pure vocabulary; geometry authority is
 * uk_chrome.c at arrange time.
 *
 * Dependencies: rmgui_rect_t from uk_kernel.h (mutual include; uk_kernel.h
 * defines rmgui_rect_t before including this header).
 *
 * Boundary: library-side (rmgui) passenger header; included by uk_kernel.h
 * so consumers need no new include after the #876 move.
 *
 * Provenance: declarations moved byte-verbatim from client/src/uk_kernel.h
 * (#876); guard, doc and include lines are the split's additions.
 */
#ifndef RMGUI_WINDOW_FRAME_H
#define RMGUI_WINDOW_FRAME_H

#include <stddef.h>
#include <stdint.h>

#include "draw.h"
#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"

/* Allocation-free desktop chrome geometry. The shell declares only frames,
 * label widths, content minimums, and fixed metrics; this kernel produces
 * every rectangle consumed by paint and pointer hit-testing. Rectangles are
 * half-open on their right and bottom edges. */
#define RMGUI_WINDOW_FRAME_MAX_WINDOWS 80
#define RMGUI_WINDOW_FRAME_MAX_TRAY_CELLS 3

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
    rmgui_rect_t start_orb;
    int cursor_w, cursor_h;
} rmgui_window_frame_metrics_t;

typedef struct {
    rmgui_rect_t frame;
    int title_label_w;
    int taskbar_desired_w;
    int taskbar_min_w;
    int min_content_w, min_content_h;
    int chrome_kind; /* 0 = standard shell chrome, 1 = rounded card */
} rmgui_window_frame_window_decl_t;

typedef struct {
    rmgui_rect_t desktop;
    rmgui_window_frame_metrics_t metrics;
    rmgui_window_frame_window_decl_t windows[RMGUI_WINDOW_FRAME_MAX_WINDOWS];
    size_t window_count;
    size_t taskbar_count;
    int cursor_x, cursor_y;
} rmgui_window_frame_decl_t;

typedef struct {
    rmgui_rect_t frame;
    rmgui_rect_t frame_inner;
    rmgui_rect_t title;
    rmgui_rect_t title_label;
    rmgui_rect_t content;
    rmgui_rect_t close_button;
    rmgui_rect_t close_face;
    rmgui_rect_t minimize_button;
    rmgui_rect_t minimize_face;
    rmgui_rect_t drag_handle;
    rmgui_rect_t resize_lt, resize_rt, resize_lb, resize_rb;
    rmgui_rect_t resize_l, resize_t, resize_r, resize_b;
    int min_frame_w, min_frame_h;
    int card_radius; /* nonzero only for card chrome */
} rmgui_window_frame_window_t;

typedef struct {
    rmgui_rect_t desktop_fill;
    rmgui_rect_t taskbar;
    rmgui_rect_t taskbar_cells[RMGUI_WINDOW_FRAME_MAX_WINDOWS];
    rmgui_rect_t taskbar_labels[RMGUI_WINDOW_FRAME_MAX_WINDOWS];
    rmgui_rect_t taskbar_separators[RMGUI_WINDOW_FRAME_MAX_WINDOWS];
    size_t taskbar_count;
    rmgui_rect_t tray;
    rmgui_rect_t tray_cells[RMGUI_WINDOW_FRAME_MAX_TRAY_CELLS];
    size_t tray_count;
    rmgui_rect_t clock_cell;
    rmgui_rect_t clock_label;
    rmgui_rect_t clock_separator;
    rmgui_rect_t start_orb;
    rmgui_rect_t cursor;
    rmgui_window_frame_window_t windows[RMGUI_WINDOW_FRAME_MAX_WINDOWS];
    size_t window_count;
} rmgui_window_frame_catalog_t;

/* Transactional: invalid declarations return -1 without modifying `out`. */
int rmgui_window_frame_catalog(const rmgui_window_frame_decl_t *declaration,
                      rmgui_window_frame_catalog_t *out);

/*
 * Shell window chrome for one arranged rmgui_window_frame_window_t: outer and inner
 * frame, the title gradient and label, and the close/minimize faces with
 * their bevels and glyphs. The card-chrome arm stays with the host that owns
 * card windows; everything here is style plus arranged geometry.
 */
void rmgui_window_frame_paint(rmgui_fb_t *fb,
                            const rmgui_window_frame_window_t *chrome,
                            const rmgui_style_resolved_t *t, const char *title,
                            int font_px);

/*
 * The chrome declaration a WINDOW_FRAME record implies: every metric
 * rmgui_window_frame_catalog needs that comes from the style, plus the four the host
 * owns (taskbar height, measured clock label, cursor extent). The tray slot
 * count, window and taskbar counts, desktop rect and cursor position stay
 * the caller's: they are not style. This is the ONE style->chrome mapping.
 */
void rmgui_window_frame_metrics(const rmgui_style_resolved_t *t, int taskbar_h,
                              int clock_label_w, int cursor_w, int cursor_h,
                              rmgui_window_frame_metrics_t *out);

/* The frame painter's draw.h gradient stop, shared with the host's taskbar
 * gradient. */
rmgui_draw_vgrad_stop_t rmgui_window_frame_vgrad_stop(int row, rmgui_color_t color);

#endif /* RMGUI_WINDOW_FRAME_H */
