#ifndef RMGUI_SCROLL_H
#define RMGUI_SCROLL_H

#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "ui_context.h"

typedef enum { RMGUI_SCROLL_AXES_X, RMGUI_SCROLL_AXES_Y, RMGUI_SCROLL_AXES_BOTH } rmgui_scroll_axes_t;

typedef enum { RMGUI_SCROLL_VISIBILITY_AUTOMATIC, RMGUI_SCROLL_VISIBILITY_ALWAYS,
               RMGUI_SCROLL_VISIBILITY_HIDDEN } rmgui_scroll_visibility_t;

enum {
    RMGUI_SCROLL_BAR_WIDTH = 14,
    RMGUI_SCROLL_MIN_THUMB = 18,
    RMGUI_SCROLL_WHEEL_STEP = 30
};

typedef enum {
    RMGUI_SCROLL_PART_NONE, RMGUI_SCROLL_PART_TRACK_BEFORE,
    RMGUI_SCROLL_PART_TRACK_AFTER, RMGUI_SCROLL_PART_THUMB,
    RMGUI_SCROLL_PART_DECREMENT, RMGUI_SCROLL_PART_INCREMENT
} rmgui_scroll_part_t;
typedef enum { RMGUI_SCROLL_ARROWS_NONE, RMGUI_SCROLL_ARROWS_BOTH,
               RMGUI_SCROLL_ARROWS_START, RMGUI_SCROLL_ARROWS_END }
               rmgui_scroll_arrows_t;
typedef enum { RMGUI_SCROLL_TRACK_JUMP,
               RMGUI_SCROLL_TRACK_PAGE } rmgui_scroll_track_action_t;

typedef struct {
    rmgui_rect_t track, thumb;
    int drag_anchor;
    uint8_t dragging;
    rmgui_rect_t decrement, increment;
    uint16_t repeat_ms;
    uint8_t hover, pressed;
} rmgui_scroll_bar_t;

typedef struct {
    uint64_t key;
    rmgui_scroll_axes_t axes;
    rmgui_scroll_visibility_t scrollbar;
    int scale_percent;
    int offset_x, offset_y;
    int content_w, content_h, viewport_w, viewport_h;
    rmgui_scroll_bar_t horizontal, vertical;
    const rmgui_style_snapshot_t *style;
    uint8_t states;
} rmgui_scroll_t;

void rmgui_scroll_layout(rmgui_scroll_t *self, int content_w, int content_h,
                         rmgui_rect_t outer);

int rmgui_scroll_max_offset(const rmgui_scroll_t *self, rmgui_scroll_axes_t axis);

int rmgui_scroll_set_offset(rmgui_scroll_t *self, rmgui_scroll_axes_t axis, int offset);

rmgui_input_result_t rmgui_scroll_input(rmgui_scroll_t *self, const rmgui_input_t *in);

void rmgui_scroll_paint(rmgui_fb_t *fb, const rmgui_scroll_t *self, rmgui_rect_t clip);

void rmgui_scroll_paint_styled(rmgui_fb_t *fb, const rmgui_scroll_t *self,
                              rmgui_rect_t clip,
                              const rmgui_style_resolved_t *rs);

/** Draw the arranged scrollbar(s) with the context's theme and skins.
 * Use the same theme and scale during layout. Returns -1 for a missing
 * context, target, scroll state or invalid style; paint errors latch on the
 * target. No font is required. */
int rmgui_scroll_draw(const rmgui_ui_t *ui, const rmgui_scroll_t *scroll);

int rmgui_scroll_step(rmgui_scroll_t *self, uint16_t dt_ms);

#endif /* RMGUI_SCROLL_H */
