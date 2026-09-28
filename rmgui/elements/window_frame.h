/* window_frame.h — the window frame element (one window's chrome: arrange,
 * measure, paint, control input, move/resize drag) and the desktop chrome
 * catalog a shell host arranges its taskbar, tray, clock, cursor and windows
 * with. Every rectangle is in logical pixels, half-open on its right and
 * bottom edges. */
#ifndef RMGUI_WINDOW_FRAME_H
#define RMGUI_WINDOW_FRAME_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"

/* Largest window count of one catalog declaration. */
#define RMGUI_WINDOW_FRAME_MAX_WINDOWS 80
/* Largest tray cell count of one catalog declaration. */
#define RMGUI_WINDOW_FRAME_MAX_TRAY_CELLS 3

/* A window control; NONE is 0 so a zeroed rmgui_window_frame_t holds none. */
typedef enum {
    RMGUI_WINDOW_FRAME_CONTROL_NONE,
    RMGUI_WINDOW_FRAME_CONTROL_CLOSE,
    RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE
} rmgui_window_frame_control_t;

/* Chrome of one declared window: framed shell window, or rounded card. */
typedef enum {
    RMGUI_WINDOW_FRAME_KIND_STANDARD,
    RMGUI_WINDOW_FRAME_KIND_CARD
} rmgui_window_frame_kind_t;

/*
 * Chrome metrics. Window offsets are from the frame's top-left, desktop
 * offsets from the desktop's top-left. Card percentages refer to the actual
 * card dimensions and are not multiplied by UI scale a second time.
 */
typedef struct {
    int border_width;              /* frame edge thickness, > 0 */
    int inner_border_inset;        /* inner outline inset, > 0 */
    int title_height;              /* title bar height, > 0 */
    int content_top;               /* content top offset, >= border_width + title_height */
    int title_button_width, title_button_height; /* each control size, > 0 */
    int title_button_margin_right; /* frame right edge to close button, >= 0 */
    int title_button_top;          /* control top offset, >= 0 */
    int title_button_bevel_width;  /* face inset, twice <= button dimensions */
    int card_close_margin_right_pct; /* 0..100% of actual card width */
    int card_close_size_pct;       /* 1..100% of actual card height */
    int title_button_gap;          /* gap between controls, >= 0 */
    int resize_corner_size;        /* corner resize grip, > 0 */
    int resize_edge_width;         /* edge resize band, > 0 */
    int title_label_top;           /* label top offset, >= 0 */
    int font_height;               /* label line height, > 0 */
    int taskbar_top, taskbar_height; /* band offset (>= 0) and height (> 0) */
    int taskbar_buttons_left;      /* first taskbar cell offset, >= 0 */
    int taskbar_button_gap;        /* gap after each taskbar cell, >= 0 */
    int taskbar_button_padding_x;  /* taskbar and clock label inset, >= 0 */
    int tray_cell_width;           /* tray cell width, >= 0 */
    int clock_min_width, clock_margin_right; /* clock cell minimum and right margin, >= 0 */
    int clock_label_width;         /* measured clock label width, >= 0 */
    rmgui_rect_t start_orb;        /* offset from taskbar origin; w, h >= 0 */
    int cursor_width, cursor_height; /* cursor sprite dimensions, > 0 */
    size_t tray_count;             /* <= RMGUI_WINDOW_FRAME_MAX_TRAY_CELLS */
} rmgui_window_frame_metrics_t;

/* One declared window of a catalog. */
typedef struct {
    rmgui_rect_t frame;          /* outer frame; w, h >= 0 */
    int title_label_w;           /* measured title width, >= 0 */
    int taskbar_desired_w;       /* taskbar cell width wanted, >= taskbar_min_w */
    int taskbar_min_w;           /* taskbar cell width floor, >= 0 */
    int min_content_w, min_content_h; /* content minimum, >= 0 */
    rmgui_window_frame_kind_t kind;
} rmgui_window_frame_window_decl_t;

/*
 * A desktop declaration: windows[0..window_count) are arranged, the first
 * taskbar_count of them also get taskbar cells.
 */
typedef struct {
    rmgui_rect_t desktop; /* w, h > 0 */
    rmgui_window_frame_metrics_t metrics;
    rmgui_window_frame_window_decl_t windows[RMGUI_WINDOW_FRAME_MAX_WINDOWS];
    size_t window_count;  /* <= RMGUI_WINDOW_FRAME_MAX_WINDOWS */
    size_t taskbar_count; /* <= window_count */
    int cursor_x, cursor_y;
} rmgui_window_frame_decl_t;

/*
 * One arranged window. STANDARD: every rect below; title_label is the
 * declared title width centred on the frame, narrowed and shifted to stay
 * inside the title bar left of the minimize control; a control
 * rmgui_window_frame_remove_control removed has empty rects. CARD: frame,
 * frame_inner and content are the frame, close_button and close_face the
 * card's close control, drag_handle the band left of it, the minimize and
 * title rects are empty and card_radius is nonzero.
 */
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
    rmgui_rect_t resize_lt, resize_rt, resize_lb, resize_rb; /* corner grips */
    rmgui_rect_t resize_l, resize_t, resize_r, resize_b;     /* edge bands */
    int min_frame_w, min_frame_h; /* frame size that holds the content minimum */
    int card_radius;              /* nonzero only for CARD chrome */
} rmgui_window_frame_window_t;

/*
 * An arranged desktop. Taskbar cells beyond the visible ones and tray cells
 * beyond the visible ones are zero-width at their declared position, so
 * indices keep mapping to declarations.
 */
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

/* Retained control state of one window; zero-initialised is the initial
 * state. The host sets or clears RMGUI_STYLE_STATE_DISABLED in `states`. */
typedef struct {
    uint8_t hover;   /* control under the pointer (rmgui_window_frame_control_t) */
    uint8_t pressed; /* control the held press began on */
    uint8_t capture; /* 1 while a press that began inside the frame is held */
    uint8_t states;  /* HOVER/PRESSED/FOCUSED (input), DISABLED (host) */
} rmgui_window_frame_t;

/* A part of an arranged window the pointer can drag: the drag handle moves the
 * frame, a corner grip or edge band resizes it. RESIZE_* follow the resize_*
 * rects of rmgui_window_frame_window_t. NONE is 0 so a zeroed drag is idle. */
typedef enum {
    RMGUI_WINDOW_FRAME_PART_NONE,
    RMGUI_WINDOW_FRAME_PART_MOVE,
    RMGUI_WINDOW_FRAME_PART_RESIZE_L,
    RMGUI_WINDOW_FRAME_PART_RESIZE_T,
    RMGUI_WINDOW_FRAME_PART_RESIZE_R,
    RMGUI_WINDOW_FRAME_PART_RESIZE_B,
    RMGUI_WINDOW_FRAME_PART_RESIZE_LT,
    RMGUI_WINDOW_FRAME_PART_RESIZE_RT,
    RMGUI_WINDOW_FRAME_PART_RESIZE_LB,
    RMGUI_WINDOW_FRAME_PART_RESIZE_RB
} rmgui_window_frame_part_t;

/* One pointer drag of a window, caller-owned; zero-initialised is idle.
 * Written only by rmgui_window_frame_drag. */
typedef struct {
    rmgui_window_frame_part_t part; /* held part; NONE while idle */
    int grab_x, grab_y;             /* pointer at the press */
    rmgui_rect_t start;             /* frame at the press */
} rmgui_window_frame_drag_t;

/*
 * Arranges a whole desktop. When taskbar cells, tray and clock do not fit,
 * cells first shrink to their minimum, then tray cells drop from the end,
 * then the clock, then trailing cells. Returns 0, or -1 (*out unchanged)
 * when an argument is NULL, a declared value is outside its documented
 * range, a window is smaller than its chrome, or a rect overflows int.
 */
int rmgui_window_frame_catalog(const rmgui_window_frame_decl_t *declaration,
                               rmgui_window_frame_catalog_t *out);

/*
 * Arranges one STANDARD window at `frame` with the chrome metrics the
 * WINDOW record `rs` implies and a `title_label_w` wide title. Returns
 * 0, or -1 (*out unchanged) when rs or out is NULL, title_label_w < 0, the
 * record's metrics are invalid, or the frame is smaller than its chrome.
 */
int rmgui_window_frame_arrange(const rmgui_style_resolved_t *rs,
                               rmgui_rect_t frame, int title_label_w,
                               rmgui_window_frame_window_t *out);

/*
 * Smallest frame rmgui_window_frame_arrange accepts whose content holds
 * `content_min` and whose title bar shows a `title_label_w` wide title whole
 * between the frame edge and the controls. Negative inputs count as 0; rs
 * NULL returns {0, 0}.
 */
rmgui_size_t rmgui_window_frame_measure(const rmgui_style_resolved_t *rs,
                                        int title_label_w,
                                        rmgui_size_t content_min);

/*
 * Paints STANDARD chrome of an arranged window: outer and inner outlines,
 * the title gradient, `title` (NULL: none) in `font` cut with "..." to
 * title_label's width and kept left of the leftmost control, and each
 * control whose button rect is not empty (face, bevel and glyph), opaque in
 * rs's colours. A CARD window paints nothing (card chrome is the host's). No
 * pixel outside the intersection of window->frame and clip is written. fb,
 * rs or window NULL paints nothing; a NULL font paints no title.
 */
void rmgui_window_frame_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_window_frame_window_t *window,
                              rmgui_rect_t clip, const char *title);

/*
 * Removes one control from a window rmgui_window_frame_arrange or
 * rmgui_window_frame_catalog arranged with STANDARD chrome: the control's
 * button and face become {0, 0, 0, 0}, so rmgui_window_frame_input and
 * rmgui_window_frame_part_at never hit it and rmgui_window_frame_paint never
 * draws it. A minimize control that stays when the close control goes moves
 * into the close control's rects. The title label is then placed as the
 * arrangement places a `title_label_w` wide title, its right limit the
 * leftmost remaining control or, with none left, the title bar's right edge,
 * so the title takes the freed width. Removing an absent control only places
 * the title label again; arranging the window again restores both controls.
 * Returns 0, or -1 (*window unchanged) when window is NULL, has CARD chrome,
 * `control` is neither CLOSE nor MINIMIZE, or title_label_w < 0.
 */
int rmgui_window_frame_remove_control(rmgui_window_frame_window_t *window,
                                      rmgui_window_frame_control_t control,
                                      int title_label_w);

/*
 * Applies one event to an arranged window. A press inside the frame holds
 * the pointer (PRESSED while it stays inside the frame); releasing it over
 * the control the press began on returns ACTION, value = that
 * rmgui_window_frame_control_t. HOVER follows the pointer over the frame.
 * Keys are not consumed. While DISABLED an inside press returns REFUSED,
 * consumed without capture or action; HOVER and FOCUSED still track.
 * self, window or in NULL returns NONE.
 */
rmgui_input_result_t rmgui_window_frame_input(
    rmgui_window_frame_t *self, const rmgui_window_frame_window_t *window,
    const rmgui_input_t *in);

/*
 * Fills `out` from a WINDOW and a DESKTOP resolved record, plus the host's
 * taskbar height, measured clock label width and cursor size; tray_count is
 * 0. NULL window, desktop or out writes nothing. The host sizes are pixel
 * dimensions and must not be scaled again.
 */
void rmgui_window_frame_metrics(const rmgui_style_resolved_t *window,
                                const rmgui_desktop_style_resolved_t *desktop,
                                int taskbar_height, int clock_label_width,
                                int cursor_width, int cursor_height,
                                rmgui_window_frame_metrics_t *out);

/*
 * The part under (x, y): NONE over the close or minimize control, else the
 * corner grip, else the edge band, else MOVE over drag_handle, else NONE.
 * window NULL returns NONE.
 */
rmgui_window_frame_part_t rmgui_window_frame_part_at(
    const rmgui_window_frame_window_t *window, int x, int y);

/*
 * Applies one pointer event to a drag of `window`. PRESS on a part (see
 * rmgui_window_frame_part_at) starts a drag: consumed and captured; a PRESS
 * while a drag is held is consumed and changes nothing. MOVE or RELEASE while
 * one is held writes *out_frame: the frame at the press moved (MOVE) or with
 * the grabbed edges moved (RESIZE_*) by the pointer's travel since the press.
 * A moving edge stops where the frame would be narrower or lower than
 * min_size (negative counts as 0) or leave `bounds`, and never travels
 * further past a limit its start already crossed; a moved frame is kept
 * inside bounds (its top-left wins when it is larger). A frame that would not
 * fit int is written as window->frame. Returns CHANGE, value = the part, when
 * *out_frame differs from window->frame, else NONE. RELEASE and LEAVE end the
 * drag (consumed). Other events, and a press off every part, are not
 * consumed and leave *out_frame unwritten. Call it beside
 * rmgui_window_frame_input with the same event; a host skips it for a
 * DISABLED window. self, window, in or out_frame NULL, or bounds with w or
 * h <= 0, returns NONE and writes nothing.
 */
rmgui_input_result_t rmgui_window_frame_drag(
    rmgui_window_frame_drag_t *self, const rmgui_window_frame_window_t *window,
    rmgui_size_t min_size, rmgui_rect_t bounds, const rmgui_input_t *in,
    rmgui_rect_t *out_frame);

#endif /* RMGUI_WINDOW_FRAME_H */
