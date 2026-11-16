/* window_frame.h — the window frame element (one window's chrome: arrange,
 * measure, paint, control input, move/resize drag) and the desktop chrome
 * catalog a shell host arranges its taskbar, tray, clock, cursor and windows
 * with. Every rectangle and resolved metric is in device pixels, half-open
 * on its right and bottom edges. */
#ifndef RMGUI_WINDOW_FRAME_H
#define RMGUI_WINDOW_FRAME_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "draw_target.h"

/* A window control; NONE is 0 so a zeroed rmgui_window_frame_t holds none. */
typedef enum {
    RMGUI_WINDOW_FRAME_CONTROL_NONE,
    RMGUI_WINDOW_FRAME_CONTROL_CLOSE,
    RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE,
    RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE,
    RMGUI_WINDOW_FRAME_CONTROL_RESTORE
} rmgui_window_frame_control_t;

/* Caption control/capability bits. MAXIMIZABLE without RESIZABLE displays
 * a disabled maximize control; unknown bits are invalid. */
#define RMGUI_WINDOW_FRAME_CLOSE       0x01u
#define RMGUI_WINDOW_FRAME_MINIMIZE    0x02u
#define RMGUI_WINDOW_FRAME_RESIZABLE   0x04u
#define RMGUI_WINDOW_FRAME_MAXIMIZABLE 0x08u
#define RMGUI_WINDOW_FRAME_FLAGS_ALL   0x0fu

/* Chrome of one declared window: framed shell window, or rounded card. */
typedef enum {
    RMGUI_WINDOW_FRAME_KIND_STANDARD,
    RMGUI_WINDOW_FRAME_KIND_CARD
} rmgui_window_frame_kind_t;

/*
 * Chrome metrics are device pixels, except explicitly named percentages and
 * selectors. Window offsets are from the frame's top-left, desktop offsets
 * from the desktop's top-left; card percentages scale actual card dimensions.
 * controls_order is exterior-to-interior: 0 close/minimize/maximize,
 * 1 close/maximize/minimize, 2 minimize/maximize/close,
 * 3 minimize/close/maximize, 4 maximize/minimize/close,
 * 5 maximize/close/minimize. Omitted controls are removed before counting
 * gaps; the final control contributes no gap. RESTORE uses MAXIMIZE's slot.
 * controls_side=0 places right-to-left, 1 left-to-right.
 */
typedef struct {
    int border_width;              /* frame edge thickness, > 0 */
    int inner_border_inset;        /* inner outline inset, > 0 */
    int title_height;              /* title bar height, > 0 */
    int content_top;               /* content top offset, >= border_width + title_height */
    int title_button_width, title_button_height; /* each control size, > 0 */
    int title_button_margin_right; /* chosen outside edge to controls, >= 0 */
    int title_button_top;          /* control top offset, >= 0 */
    int title_button_bevel_width;  /* face inset, twice <= button dimensions */
    int card_close_margin_right_pct; /* 0..100% of actual card width */
    int card_close_size_pct;       /* 1..100% of actual card height */
    int title_button_gap;          /* gap between controls, >= 0 */
    int resize_corner_size;        /* corner resize grip, > 0 */
    int resize_edge_width;         /* edge resize band, > 0 */
    int title_label_top;           /* label top offset, >= 0 */
    int font_height;               /* label line height, > 0 */
    int taskbar_top, taskbar_height; /* band offset and height, >= 0; height 0 declares
                                      * no band: its cells, tray and clock stay empty */
    int taskbar_buttons_left;      /* first taskbar cell offset, >= 0 */
    int taskbar_button_gap;        /* gap after each taskbar cell, >= 0 */
    int taskbar_button_padding_x;  /* taskbar and clock label inset, >= 0 */
    int tray_cell_width;           /* tray cell width, >= 0 */
    int clock_min_width, clock_margin_right; /* clock cell minimum and right margin, >= 0 */
    int clock_label_width;         /* measured clock label width, >= 0 */
    rmgui_rect_t start_orb;        /* offset from taskbar origin; w, h >= 0 */
    int cursor_width, cursor_height; /* cursor sprite dimensions, > 0 */
    size_t tray_count;             /* caller-supplied tray array count */
    int controls_side, controls_order; /* 0 right/1 left; order table 0..5 */
    int close_size, minimize_size, maximize_size; /* 0 inherits width/height */
    int close_gap, minimize_gap, maximize_gap; /* -1 inherits button gap */
    int title_alignment; /* 0 frame-centred then clamped, 1 free-interval left */
} rmgui_window_frame_metrics_t;

/* One declared window of a catalog. */
typedef struct {
    rmgui_rect_t frame;          /* outer frame; w, h >= 0 */
    int title_label_w;           /* measured title width, >= 0 */
    int taskbar_desired_w;       /* taskbar cell width wanted, >= taskbar_min_w */
    int taskbar_min_w;           /* taskbar cell width floor, >= 0 */
    int min_content_w, min_content_h; /* content minimum, >= 0 */
    rmgui_window_frame_kind_t kind;
    /* Maximized is 0/1 and requires RESIZABLE|MAXIMIZABLE. CARD rejects
     * MAXIMIZABLE and keeps only its optional close control. */
    uint8_t flags, maximized;
} rmgui_window_frame_window_decl_t;

/*
 * A desktop declaration: windows[0..window_count) are arranged, the first
 * taskbar_count of them also get taskbar cells.
 */
typedef struct {
    rmgui_rect_t desktop; /* w, h > 0 */
    rmgui_window_frame_metrics_t metrics;
    rmgui_window_frame_window_decl_t *windows; /* borrowed declarations */
    size_t window_count;  /* declaration array length */
    size_t taskbar_count; /* <= window_count */
    int cursor_x, cursor_y;
} rmgui_window_frame_decl_t;

/*
 * One arranged window. Absent control rectangles and unavailable resize
 * bands are empty. title_label is fitted to the free title interval.
 * control_group bounds present controls including gaps; RESTORE uses the
 * maximize rectangles. CARD keeps frame/content, optional close and drag
 * geometry, with empty title/minimize/maximize rects and nonzero card_radius.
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
    rmgui_rect_t maximize_button, maximize_face, control_group;
    rmgui_rect_t drag_handle;
    rmgui_rect_t resize_lt, resize_rt, resize_lb, resize_rb; /* corner grips */
    rmgui_rect_t resize_l, resize_t, resize_r, resize_b;     /* edge bands */
    int min_frame_w, min_frame_h; /* frame size that holds the content minimum */
    int card_radius;              /* nonzero only for CARD chrome */
    uint8_t flags, maximized, controls_side, controls_order, title_alignment;
} rmgui_window_frame_window_t;

/*
 * An arranged desktop. Taskbar cells beyond the visible ones and tray cells
 * beyond the visible ones are zero-width at their declared position, so
 * indices keep mapping to declarations. The host supplies windows, three
 * parallel taskbar arrays, and tray_cells with their respective capacities.
 * Arrays must not overlap declarations, out, or one another and remain
 * alive until the catalog is retired. Capacities need cover only declared
 * counts. Counts above INT_MAX are refused (integer geometry ceiling).
 */
typedef struct {
    rmgui_rect_t desktop_fill;
    rmgui_rect_t taskbar;
    rmgui_rect_t *taskbar_cells;
    rmgui_rect_t *taskbar_labels;
    rmgui_rect_t *taskbar_separators;
    size_t taskbar_capacity;
    size_t taskbar_count;
    rmgui_rect_t tray;
    rmgui_rect_t *tray_cells;
    size_t tray_capacity;
    size_t tray_count;
    rmgui_rect_t clock_cell;
    rmgui_rect_t clock_label;
    rmgui_rect_t clock_separator;
    rmgui_rect_t start_orb;
    rmgui_rect_t cursor;
    rmgui_window_frame_window_t *windows;
    size_t window_capacity;
    size_t window_count;
} rmgui_window_frame_catalog_t;

/* Retained control state of one window; zero-initialised is the initial
 * state. The host sets or clears RMGUI_STYLE_STATE_DISABLED in `states`. */
typedef struct {
    uint8_t hover;   /* control under the pointer (rmgui_window_frame_control_t) */
    uint8_t pressed; /* control the held press began on */
    uint8_t capture; /* 1 while a press that began inside the frame is held */
    uint8_t states;  /* HOVER/PRESSED/FOCUSED (input), DISABLED (host) */
    uint8_t group_hover; /* Pointer inside control_group, including gaps. */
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
 * range, storage is NULL or insufficient, a window is smaller than its chrome, or a rect overflows int.
 */
int rmgui_window_frame_catalog(const rmgui_window_frame_decl_t *declaration,
                               rmgui_window_frame_catalog_t *out);

/*
 * Arranges one STANDARD window at `frame` with the chrome metrics the
 * WINDOW record `rs` implies and a `title_label_w` wide title. flags selects
 * present controls/capabilities; maximized is 0/1 and requires RESIZABLE and
 * MAXIMIZABLE. No resize bands exist if not resizable or if maximized.
 * Returns 0, or -1 (*out unchanged) for NULL, invalid flags/state/metrics,
 * negative title_label_w, overflow, or a frame smaller than its chrome.
 */
int rmgui_window_frame_arrange(const rmgui_style_resolved_t *rs,
                               rmgui_rect_t frame, int title_label_w,
                               unsigned flags, int maximized,
                               rmgui_window_frame_window_t *out);

/*
 * Smallest frame rmgui_window_frame_arrange accepts whose content holds
 * `content_min` and whose title bar shows a `title_label_w` wide title whole
 * between the frame edge and the controls selected by flags, assuming not
 * maximized. Negative dimensions count as 0; NULL rs or invalid flags
 * returns {0, 0}.
 */
rmgui_size_t rmgui_window_frame_measure(const rmgui_style_resolved_t *rs,
                                        int title_label_w,
                                        rmgui_size_t content_min,
                                        unsigned flags);

/*
 * Paints STANDARD chrome of an arranged window: outer and inner outlines,
 * the title gradient, `title` (NULL: none) in `font` cut with "..." to
 * title_label's width and kept inside its free interval, and each present
 * control (face, bevel and glyph). self=NULL selects normal interaction;
 * otherwise hover/press are per control. rs DISABLED/INACTIVE remain
 * orthogonal; glyph-hover-only uses group_hover or rs FOCUSED. group_hover
 * supplies HOVER to every glyph query without changing the other faces.
 * A ROLE_RAMP title selects scheme TEXT or BACKGROUND ink by contrast to its
 * center source sample; other titles retain rs->text. Body ink is unchanged.
 * A CARD paints nothing. No pixel outside window->frame intersect clip is
 * written. NULL fb/rs/window paints nothing; NULL font paints no title.
 */
void rmgui_window_frame_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_window_frame_window_t *window,
                              rmgui_rect_t clip, const char *title,
                              const rmgui_window_frame_t *self);

/* Explicit destination STANDARD chrome, preserving CPU geometry and order.
 * RECORD titles require prepared glyphs, including "..."; sheets remain
 * immutable until submit/discard. No allocation; stream failures latch. */
void rmgui_window_frame_paint_to(rmgui_target_t *, rmgui_font_t *,
                                 const rmgui_style_resolved_t *,
                                 const rmgui_window_frame_window_t *,
                                 rmgui_rect_t, const char *,
                                 const rmgui_window_frame_t *);

/* Activate a present control using the same validation as pointer release.
 * ACTION carries its control (MAXIMIZE becomes RESTORE when maximized).
 * Disabled whole window/capability returns consumed REFUSED; inactive alone
 * remains actionable. NULL, invalid or absent control returns NONE.
 * Hosts route Enter/Space from their own logical caption focus targets. */
rmgui_input_result_t rmgui_window_frame_activate(
    const rmgui_window_frame_t *self,
    const rmgui_window_frame_window_t *window,
    rmgui_window_frame_control_t control);

/* Conservative device bounds of the offset/inset rounded shadow plus glow.
 * Transparent shadow or NULL arguments return an empty rect; overflow is
 * clamped. Damage unions old/new shadow bounds with old/new frame bounds. */
rmgui_rect_t rmgui_window_frame_shadow_bounds(
    const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window);

/* Paint WINDOW/SHADOW over shadow_bounds when bound; otherwise paint the
 * shadow silhouette fill and outer glow. Clipped to fb and clip, before
 * host body and frame paint. NULL or transparent shadow paints nothing.
 * No allocation or pixels outside shadow_bounds are permitted. */
void rmgui_window_frame_paint_shadow(rmgui_fb_t *fb,
    const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window, rmgui_rect_t clip);
/* Explicit shadow destination; skin dispatch precedes the procedural shadow.
 * RECORD pins skin sheets and appends bounded commands; failures latch. */
void rmgui_window_frame_paint_shadow_to(rmgui_target_t *,
    const rmgui_style_resolved_t *, const rmgui_window_frame_window_t *, rmgui_rect_t);

/*
 * Applies one event to an arranged window. A press inside the frame holds
 * the pointer (PRESSED while it stays inside the frame); releasing it over
 * the control the press began on returns ACTION, value = that
 * rmgui_window_frame_control_t through activate. group_hover includes gaps.
 * Keys are host-owned. Disabled whole/capability presses return consumed
 * REFUSED without capture/action; INACTIVE alone remains actionable.
 * Rearrangement removing the captured control cancels it on the next input.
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
 * The part under (x, y): NONE over any present control, even a disabled one,
 * else corner grip, edge band, MOVE over drag_handle, else NONE.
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
