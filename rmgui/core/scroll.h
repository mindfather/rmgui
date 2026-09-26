/* scroll.h — the scroll model shared by kernel-backed scroll nodes (the layout
 * kernel embeds rmgui_scroll_t by value) and host-painted panes: axes,
 * scrollbar visibility, the vertical scrollbar geometry, its input function
 * and its painter. Every value is in logical framebuffer pixels; rectangles
 * are half-open like input coordinates. */
#ifndef RMGUI_SCROLL_H
#define RMGUI_SCROLL_H

#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "input.h"

/* Axes a scroll node lets its content move along. */
typedef enum { RMGUI_SCROLL_AXES_X, RMGUI_SCROLL_AXES_Y, RMGUI_SCROLL_AXES_BOTH } rmgui_scroll_axes_t;

/* When the vertical scrollbar is shown: on overflow, always, or never. */
typedef enum { RMGUI_SCROLL_VISIBILITY_AUTOMATIC, RMGUI_SCROLL_VISIBILITY_ALWAYS,
               RMGUI_SCROLL_VISIBILITY_HIDDEN } rmgui_scroll_visibility_t;

/* RMGUI_SCROLL_BAR_WIDTH: width of the vertical scrollbar gutter.
 * RMGUI_SCROLL_MIN_THUMB: smallest thumb height (clamped to the track).
 * RMGUI_SCROLL_WHEEL_STEP: pixels one wheel notch moves the content. */
enum {
    RMGUI_SCROLL_BAR_WIDTH = 14,
    RMGUI_SCROLL_MIN_THUMB = 18,
    RMGUI_SCROLL_WHEEL_STEP = 30
};

/*
 * One scroll state. The declaring owner sets key (kernel state key, 0 for a
 * host pane), axes, scrollbar and thickness; everything else is written by
 * rmgui_scroll_layout / the kernel arrange and by the operations below.
 *   offset_x/offset_y: content displacement, 0..max along each axis;
 *   content_w/h, viewport_w/h: content extent (for a kernel scroll node, its
 *     natural extent on each scrolling axis) and the visible viewport;
 *   bar_*: vertical scrollbar track rect (all zero when no bar is laid out);
 *   thumb_*: thumb rect inside the track;
 *   drag_y: 1 while a thumb/track drag holds the pointer, else 0;
 *   drag_anchor_y: pointer offset from the thumb top during that drag.
 */
typedef struct {
    uint64_t key;
    rmgui_scroll_axes_t axes;
    rmgui_scroll_visibility_t scrollbar;
    int thickness;
    int offset_x, offset_y;
    int content_w, content_h, viewport_w, viewport_h;
    int bar_x, bar_y, bar_w, bar_h;
    int thumb_x, thumb_y, thumb_w, thumb_h;
    int drag_y, drag_anchor_y;
} rmgui_scroll_t;

/*
 * Lay out the vertical model: store content and viewport heights (negative
 * values count as 0), clamp offset_y to the new maximum and place the track at
 * (track_x, track_y) with height track_h and the proportional thumb inside it.
 * With nothing to scroll the bar is zeroed, except that ALWAYS keeps a
 * full-height thumb over a non-empty track. A drag in progress survives unless
 * nothing is left to scroll. No-op for NULL.
 */
void rmgui_scroll_layout(rmgui_scroll_t *self, int content_h, int viewport_h,
                         int track_x, int track_y, int track_h);

/* Largest vertical offset: max(content_h - viewport_h, 0); 0 for NULL. */
int rmgui_scroll_max_offset(const rmgui_scroll_t *self);

/* Clamp `offset` to 0..max, store it as offset_y and re-place the thumb in
 * the current track. Returns 1 when offset_y changed, 0 otherwise (or NULL). */
int rmgui_scroll_set_offset(rmgui_scroll_t *self, int offset);

/*
 * Apply one event.
 *   WHEEL: moves offset_y (offset_x when axes is X) by notches *
 *     RMGUI_SCROLL_WHEEL_STEP, clamped; the host routes wheels by hit test, so
 *     the pointer position is not checked. consumed = 1 only when it moved, so
 *     an unconsumed wheel may chain to an outer scroll.
 *   POINTER_PRESS on the thumb grabs it where pressed; on the track it centres
 *     the thumb under the pointer; either captures. MOVE while captured drags
 *     the thumb; RELEASE or LEAVE ends the capture.
 * CHANGE value = the new offset of the moved axis whenever an offset changed.
 * Other events are not consumed. NULL arguments yield an all-zero result.
 */
rmgui_input_result_t rmgui_scroll_input(rmgui_scroll_t *self, const rmgui_input_t *in);

/*
 * Paint the vertical scrollbar (track, track outline, thumb) in fixed
 * colours, touching only pixels inside `clip` and the framebuffer. Nothing is
 * painted when the track is empty or fb/self is NULL.
 */
void rmgui_scroll_paint(rmgui_fb_t *fb, const rmgui_scroll_t *self, rmgui_rect_t clip);

#endif /* RMGUI_SCROLL_H */
