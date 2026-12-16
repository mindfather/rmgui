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
#include "ui_context.h"

typedef enum {
    RMGUI_WINDOW_FRAME_CONTROL_NONE,
    RMGUI_WINDOW_FRAME_CONTROL_CLOSE,
    RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE,
    RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE,
    RMGUI_WINDOW_FRAME_CONTROL_RESTORE
} rmgui_window_frame_control_t;

#define RMGUI_WINDOW_FRAME_CLOSE       0x01u
#define RMGUI_WINDOW_FRAME_MINIMIZE    0x02u
#define RMGUI_WINDOW_FRAME_RESIZABLE   0x04u
#define RMGUI_WINDOW_FRAME_MAXIMIZABLE 0x08u
#define RMGUI_WINDOW_FRAME_FLAGS_ALL   0x0fu

typedef enum {
    RMGUI_WINDOW_FRAME_KIND_STANDARD,
    RMGUI_WINDOW_FRAME_KIND_CARD
} rmgui_window_frame_kind_t;

typedef struct {
    int border_width;
    int inner_border_inset;
    int title_height;
    int content_top;
    int title_button_width, title_button_height;
    int title_button_margin_right;
    int title_button_top;
    int title_button_bevel_width;
    int card_close_margin_right_pct;
    int card_close_size_pct;
    int title_button_gap;
    int resize_corner_size;
    int resize_edge_width;
    int title_label_top;
    int font_height;
    int taskbar_top, taskbar_height;
    int taskbar_buttons_left;
    int taskbar_button_gap;
    int taskbar_button_padding_x;
    int tray_cell_width;
    int clock_min_width, clock_margin_right;
    int clock_label_width;
    rmgui_rect_t start_orb;
    int cursor_width, cursor_height;
    size_t tray_count;
    int controls_side, controls_order;
    int close_size, minimize_size, maximize_size;
    int close_gap, minimize_gap, maximize_gap;
    int title_alignment;
    int opening_radius;
} rmgui_window_frame_metrics_t;

typedef struct {
    rmgui_rect_t frame;
    int title_label_w;
    int taskbar_desired_w;
    int taskbar_min_w;
    int min_content_w, min_content_h;
    rmgui_window_frame_kind_t kind;
    uint8_t flags, maximized;
} rmgui_window_frame_window_decl_t;

typedef struct {
    rmgui_rect_t desktop;
    rmgui_window_frame_metrics_t metrics;
    rmgui_window_frame_window_decl_t *windows;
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
    rmgui_rect_t maximize_button, maximize_face, control_group;
    rmgui_rect_t drag_handle;
    rmgui_rect_t resize_lt, resize_rt, resize_lb, resize_rb;
    rmgui_rect_t resize_l, resize_t, resize_r, resize_b;
    int min_frame_w, min_frame_h;
    int card_radius;
    int opening_radius;
    uint8_t flags, maximized, controls_side, controls_order, title_alignment;
} rmgui_window_frame_window_t;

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

typedef struct {
    uint8_t hover;
    uint8_t pressed;
    uint8_t capture;
    uint8_t states;
    uint8_t group_hover;
} rmgui_window_frame_t;

/** Caption control state and optional borrowed, NUL-terminated title.
 * Zero-initialize state before use. The host owns arrangement and routing. */
typedef struct {
    rmgui_window_frame_t state;
    const char *title;
} rmgui_window_frame_view_t;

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

typedef struct {
    rmgui_window_frame_part_t part;
    int grab_x, grab_y;
    rmgui_rect_t start;
} rmgui_window_frame_drag_t;

typedef struct {
    int aspect_num, aspect_den;
    rmgui_size_t max_size;
    const int *width_steps, *height_steps;
    size_t width_step_count, height_step_count;
} rmgui_window_frame_constraints_t;

typedef struct {
    int64_t x, y, w, h;
} rmgui_window_frame_proposal_t;

int rmgui_window_frame_catalog(const rmgui_window_frame_decl_t *declaration,
                               rmgui_window_frame_catalog_t *out);

int rmgui_window_frame_arrange(const rmgui_style_resolved_t *rs,
                               rmgui_rect_t frame, int title_label_w,
                               unsigned flags, int maximized,
                               rmgui_window_frame_window_t *out);

rmgui_size_t rmgui_window_frame_measure(const rmgui_style_resolved_t *rs,
                                        int title_label_w,
                                        rmgui_size_t content_min,
                                        unsigned flags);

void rmgui_window_frame_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_window_frame_window_t *window,
                              rmgui_rect_t clip, const char *title,
                              const rmgui_window_frame_t *self);

void rmgui_window_frame_paint_to(rmgui_target_t *, rmgui_font_t *,
                                 const rmgui_style_resolved_t *,
                                 const rmgui_window_frame_window_t *,
                                 rmgui_rect_t, const char *,
                                 const rmgui_window_frame_t *);

rmgui_input_result_t rmgui_window_frame_activate(
    const rmgui_window_frame_t *self,
    const rmgui_window_frame_window_t *window,
    rmgui_window_frame_control_t control);

rmgui_rect_t rmgui_window_frame_shadow_bounds(
    const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window);

void rmgui_window_frame_paint_shadow(rmgui_fb_t *fb,
    const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window, rmgui_rect_t clip);
void rmgui_window_frame_paint_shadow_to(rmgui_target_t *,
    const rmgui_style_resolved_t *, const rmgui_window_frame_window_t *, rmgui_rect_t);

void rmgui_window_frame_paint_opening(rmgui_fb_t *fb,
    const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window, rmgui_rect_t clip);
void rmgui_window_frame_paint_opening_to(rmgui_target_t *,
    const rmgui_style_resolved_t *, const rmgui_window_frame_window_t *, rmgui_rect_t);

rmgui_input_result_t rmgui_window_frame_input(
    rmgui_window_frame_t *self, const rmgui_window_frame_window_t *window,
    const rmgui_input_t *in);

void rmgui_window_frame_metrics(const rmgui_style_resolved_t *window,
                                const rmgui_desktop_style_resolved_t *desktop,
                                int taskbar_height, int clock_label_width,
                                int cursor_width, int cursor_height,
                                rmgui_window_frame_metrics_t *out);

rmgui_window_frame_part_t rmgui_window_frame_part_at(
    const rmgui_window_frame_window_t *window, int x, int y);

int rmgui_window_frame_constrain(
    rmgui_window_frame_part_t part, rmgui_rect_t start,
    const rmgui_window_frame_proposal_t *proposed,
    rmgui_size_t min_size, rmgui_rect_t bounds,
    const rmgui_window_frame_constraints_t *constraints, rmgui_rect_t *out_frame);

rmgui_input_result_t rmgui_window_frame_drag(
    rmgui_window_frame_drag_t *self, const rmgui_window_frame_window_t *window,
    rmgui_size_t min_size, rmgui_rect_t bounds,
    const rmgui_window_frame_constraints_t *constraints,
    const rmgui_input_t *in, rmgui_rect_t *out_frame);

/** Route one caption control event against the arranged window. */
rmgui_input_result_t rmgui_window_frame_event(rmgui_window_frame_view_t *frame,
    const rmgui_window_frame_window_t *window, const rmgui_input_t *event);

/** Stage title glyphs for the arranged normal frame before recording, including
 * the fitted suffix when used. CPU targets and omitted titles or fonts need
 * no staging. Returns 0 on success or -1 on error. */
int rmgui_window_frame_prepare(const rmgui_ui_t *ui, const rmgui_window_frame_view_t *frame,
                                const rmgui_window_frame_window_t *window);

/** Draw the arranged normal frame. A NULL font omits the title. Returns -1 for
 * invalid arguments or style, otherwise 0; check the target for paint errors. */
int rmgui_window_frame_draw(const rmgui_ui_t *ui, const rmgui_window_frame_view_t *frame,
                             const rmgui_window_frame_window_t *window);

/** Lay the arranged normal frame's rounded opening corners over content drawn
 * since rmgui_window_frame_draw. Returns -1 for invalid arguments or style,
 * otherwise 0; check the target for paint errors. */
int rmgui_window_frame_draw_opening(const rmgui_ui_t *ui,
    const rmgui_window_frame_view_t *frame, const rmgui_window_frame_window_t *window);

#endif /* RMGUI_WINDOW_FRAME_H */
