/* scroll.h — scroll state shared by kernel nodes and independently painted
 * host panes. All coordinates and dimensions are framebuffer pixels. */
#ifndef RMGUI_SCROLL_H
#define RMGUI_SCROLL_H

#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"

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

/* Independent half-open scrollbar hit regions; NONE means no held part. */
typedef enum {
    RMGUI_SCROLL_PART_NONE, RMGUI_SCROLL_PART_TRACK_BEFORE,
    RMGUI_SCROLL_PART_TRACK_AFTER, RMGUI_SCROLL_PART_THUMB,
    RMGUI_SCROLL_PART_DECREMENT, RMGUI_SCROLL_PART_INCREMENT
} rmgui_scroll_part_t;
/* Reserve both arrows at opposite ends, together at the start/end, or none. */
typedef enum { RMGUI_SCROLL_ARROWS_NONE, RMGUI_SCROLL_ARROWS_BOTH,
               RMGUI_SCROLL_ARROWS_START, RMGUI_SCROLL_ARROWS_END }
               rmgui_scroll_arrows_t;
/* Track press either jumps into a thumb drag or pages once without repeat. */
typedef enum { RMGUI_SCROLL_TRACK_JUMP,
               RMGUI_SCROLL_TRACK_PAGE } rmgui_scroll_track_action_t;

/* A bar's half-open thumb lane, thumb and separate arrow rectangles.
 * Layout owns geometry; input/step own capture and remaining repeat delay. */
typedef struct {
    rmgui_rect_t track, thumb;
    int drag_anchor;
    uint8_t dragging;
    rmgui_rect_t decrement, increment;
    uint16_t repeat_ms; /* Remaining delay; zero while repeat is inactive. */
    uint8_t hover, pressed; /* rmgui_scroll_part_t */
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
    /* Borrowed, immutable geometry/repeat declaration; NULL uses builtin.
     * Must outlive state use; replace only before layout, never concurrently. */
    const rmgui_style_snapshot_t *style;
    uint8_t states; /* Host-owned DISABLED only; all other bits must be zero. */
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
 * the state. A pointer may capture one bar, either a thumb or a pressed part.
 * Arrow presses step immediately and start a host-driven repeat countdown.
 * Moving outside the held arrow pauses repeat and resets its initial delay.
 * Release/leave/disabled or disappearing geometry cancel capture. An endpoint
 * arrow or disabled inside press is consumed as REFUSED without capture.
 * A press or move that leaves a captured thumb on the same pixel leaves the
 * offset unchanged; the original drag anchor is retained.
 * NULL inputs and unrelated events return an all-zero result. */
rmgui_input_result_t rmgui_scroll_input(rmgui_scroll_t *self, const rmgui_input_t *in);

/* Paint both visible tracks and thumbs, clipped to the framebuffer and clip;
 * their shared corner remains untouched. NULL pointers paint nothing. */
void rmgui_scroll_paint(rmgui_fb_t *fb, const rmgui_scroll_t *self, rmgui_rect_t clip);

/* Paint current parts without re-layout using a SCROLLBAR record resolved
 * at self.scale_percent from the same snapshot as self.style (NULL=builtin).
 * Local colour overrides are permitted. Hover/pressed/endpoint-disabled
 * states are selected per part. DECREMENT/INCREMENT skins replace the full
 * arrow, including its glyph. ARROW_UP/DOWN/LEFT/RIGHT optionally overlay
 * direction glyphs, selected by axis and decrement/increment. Procedural
 * ink is drawn only when neither the full-arrow nor glyph skin is present.
 * Horizontal tracks/thumbs prefer TRACK_HORIZONTAL/THUMB_HORIZONTAL at the
 * exact normalized state and nearest tier; absent art falls back to TRACK/
 * THUMB. Directional declarations contain native horizontal source art:
 * sampling, physical insets and record/replay semantics remain unchanged.
 * NULL required pointers paint nothing. */
void rmgui_scroll_paint_styled(rmgui_fb_t *fb, const rmgui_scroll_t *self,
                              rmgui_rect_t clip,
                              const rmgui_style_resolved_t *rs);

/* Advance a held arrow's repeat countdown by dt_ms, with arithmetic catch-up
 * and saturated offsets. Returns 1 if countdown or offset changes, otherwise
 * 0 (including NULL, dt=0 or no eligible arrow). At an endpoint repeat stops
 * but capture remains until release. Fixed-state time partitions are equal;
 * no timer, allocation or loop per elapsed interval is performed. */
int rmgui_scroll_step(rmgui_scroll_t *self, uint16_t dt_ms);

#endif /* RMGUI_SCROLL_H */
