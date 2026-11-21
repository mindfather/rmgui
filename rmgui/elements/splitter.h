#ifndef RMGUI_SPLITTER_H
#define RMGUI_SPLITTER_H
#include <stddef.h>
#include <stdint.h>
#include "input.h"
#include "layout.h"
#include "style_ext.h"
#include "draw_target.h"
#include "ui_context.h"

typedef enum { RMGUI_SPLITTER_HORIZONTAL, RMGUI_SPLITTER_VERTICAL } rmgui_splitter_axis_t;
typedef struct {
    int minimum, maximum, preferred;
    unsigned char collapsible;
} rmgui_splitter_pane_t;
typedef struct {
    const rmgui_splitter_pane_t *panes;
    int *sizes, *work;
    size_t count, active;
    rmgui_splitter_axis_t axis;
    int gutter, hit_slop, snap, step;
    int drag_origin, drag_size;
    uint32_t touch_id;
    unsigned char states, capture, touch;
} rmgui_splitter_t;
int rmgui_splitter_init(rmgui_splitter_t *self, rmgui_splitter_axis_t axis,
    const rmgui_splitter_pane_t *panes, int *sizes, int *work, size_t count,
    size_t capacity, int gutter, int hit_slop, int snap, int step);
int rmgui_splitter_resize(rmgui_splitter_t *self, int total);
int rmgui_splitter_reset(rmgui_splitter_t *self, int total);
int rmgui_splitter_set(rmgui_splitter_t *self, size_t divider, int leading_size);
rmgui_rect_t rmgui_splitter_pane_rect(const rmgui_splitter_t *self, rmgui_rect_t rect, size_t pane);
rmgui_rect_t rmgui_splitter_divider_rect(const rmgui_splitter_t *self, rmgui_rect_t rect, size_t divider, int hit);
int rmgui_splitter_layout(const rmgui_splitter_t *self,
    rmgui_layout_node_t *container, rmgui_layout_node_t *panes, size_t capacity);
rmgui_input_result_t rmgui_splitter_input(rmgui_splitter_t *self,
    rmgui_rect_t rect, const rmgui_input_t *in);
void rmgui_splitter_paint_to(rmgui_target_t *target,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_splitter_t *self);
void rmgui_splitter_paint(rmgui_fb_t *fb,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_splitter_t *self);

/** Draw dividers in the current arranged box using a borrowed resolved extension style.
 * Returns -1 for invalid arguments or style, otherwise 0; paint errors latch on the target. */
int rmgui_splitter_draw(const rmgui_ui_t *ui, const rmgui_splitter_t *splitter,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t box);
#endif
