/* scroll.h — scroll state shared by kernel nodes and independently painted
 * host panes. All coordinates and dimensions are framebuffer pixels. */
#ifndef RMGUI_SCROLL_H
#define RMGUI_SCROLL_H

#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "input.h"

/* Axes along which content may move. */
typedef enum { RMGUI_SCROLL_AXES_X, RMGUI_SCROLL_AXES_Y, RMGUI_SCROLL_AXES_BOTH } rmgui_scroll_axes_t;

/* Visibility policy applied independently to both enabled axes. */
typedef enum { RMGUI_SCROLL_VISIBILITY_AUTOMATIC, RMGUI_SCROLL_VISIBILITY_ALWAYS,
               RMGUI_SCROLL_VISIBILITY_HIDDEN } rmgui_scroll_visibility_t;

/* Bar thickness, minimum thumb length and wheel travel at 100% UI scale. */
enum {
    RMGUI_SCROLL_BAR_WIDTH = 14,
    RMGUI_SCROLL_MIN_THUMB = 18,
    RMGUI_SCROLL_WHEEL_STEP = 30
};

/* A bar's half-open track and thumb, and its pointer capture state. An empty
 * track has zero dimensions and cannot be dragged. */
typedef struct {
    rmgui_rect_t track, thumb;
    int drag_anchor;
    uint8_t dragging;
} rmgui_scroll_bar_t;

/* The owner supplies key (0 for host panes), axes, visibility and a scale in
 * 1..400 before layout. Layout stores nonnegative extents and clamps offsets;
 * each axis has independent geometry and one pointer may capture one bar. */
typedef struct {
    uint64_t key;
    rmgui_scroll_axes_t axes;
    rmgui_scroll_visibility_t scrollbar;
    int scale_percent;
    int offset_x, offset_y;
    int content_w, content_h, viewport_w, viewport_h;
    rmgui_scroll_bar_t horizontal, vertical;
} rmgui_scroll_t;

/* Lay out both bars against the full outer rectangle and the natural content
 * extent. Invalid scale, NULL or empty outer clears bar geometry and drag;
 * offsets remain clamped to their axis' resulting viewport. AUTO resolves
 * coupled gutters, ALWAYS shows enabled bars with nonempty content, HIDDEN
 * reserves no gutter but still allows scrolling. */
void rmgui_scroll_layout(rmgui_scroll_t *self, int content_w, int content_h,
                         rmgui_rect_t outer);

/* Maximum displacement for axis X or Y; zero for NULL, a disabled or invalid axis. */
int rmgui_scroll_max_offset(const rmgui_scroll_t *self, rmgui_scroll_axes_t axis);

/* Clamp and set one axis' displacement, updating its thumb. Return 1 if it
 * changed; zero for NULL, an invalid axis or an unchanged displacement. */
int rmgui_scroll_set_offset(rmgui_scroll_t *self, rmgui_scroll_axes_t axis, int offset);

/* Apply one wheel or pointer event. Wheel detents move both enabled axes
 * independently, with positive detents increasing offsets. A changed result
 * reports Y's offset if Y moved, otherwise X's; clients needing both read
 * the state. Bar pointer presses capture, moves drag, release/leave end capture.
 * A press or move that leaves a captured thumb on the same pixel leaves the
 * offset unchanged.
 * NULL inputs and unrelated events return an all-zero result. */
rmgui_input_result_t rmgui_scroll_input(rmgui_scroll_t *self, const rmgui_input_t *in);

/* Paint both visible tracks and thumbs, clipped to the framebuffer and clip;
 * their shared corner remains untouched. NULL pointers paint nothing. */
void rmgui_scroll_paint(rmgui_fb_t *fb, const rmgui_scroll_t *self, rmgui_rect_t clip);

/* Paint both bars with caller-supplied track, outline and thumb colours.
 * A scheme uses panel/border/border_strong for these roles; a resolved text
 * field uses background/border/text_disabled. Geometry and clipping match
 * rmgui_scroll_paint; NULL paints nothing. */
void rmgui_scroll_paint_colors(rmgui_fb_t *fb, const rmgui_scroll_t *self,
                               rmgui_rect_t clip, rmgui_color_t track,
                               rmgui_color_t outline, rmgui_color_t thumb);

#endif /* RMGUI_SCROLL_H */
