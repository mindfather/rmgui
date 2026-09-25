/* uk_scroll.h — the scroll passenger vocabulary (#876): axes, scrollbar
 * visibility, fixed scrollbar metrics, hit classification and the shared
 * vertical-scroll model struct, plus the standalone uk_scroll_model_*
 * operations implemented in rmgui/uk_query.c (there is no uk_scroll.c
 * unit; ratified in #876). Content, viewport and offset use logical
 * pixels; bar/thumb rectangles use the same half-open coordinates as
 * input.
 *
 * State/authority owner: none — pure vocabulary; a scroll's authority is
 * the kernel side table (rmgui_layout_scroll_declare/rmgui_layout_scroll_state) or the
 * caller's own rmgui_scroll_t for host-painted panes.
 *
 * Dependencies: <stdint.h> (uint64_t state keys); nothing from
 * uk_kernel.h.
 *
 * Boundary: library-side (rmgui) passenger header; included by uk_kernel.h
 * (rmgui_layout_t embeds rmgui_scroll_t by value) so consumers need no new
 * include after the #876 move.
 *
 * Provenance: declarations moved byte-verbatim from client/src/uk_kernel.h
 * (#876); guard, doc and include lines are the split's additions.
 */
#ifndef RMGUI_SCROLL_H
#define RMGUI_SCROLL_H

#include <stdint.h>

#include "fb.h"
#include "geom.h"
#include "input.h"

typedef enum { RMGUI_SCROLL_AXES_X, RMGUI_SCROLL_AXES_Y, RMGUI_SCROLL_AXES_BOTH } rmgui_scroll_axes_t;
typedef enum { RMGUI_SCROLL_VISIBILITY_AUTOMATIC, RMGUI_SCROLL_VISIBILITY_ALWAYS,
               RMGUI_SCROLL_VISIBILITY_HIDDEN } rmgui_scroll_visibility_t;
enum {
    RMGUI_SCROLL_BAR_WIDTH = 14,
    RMGUI_SCROLL_MIN_THUMB = 18,
    RMGUI_SCROLL_WHEEL_STEP = 30
};
typedef enum {
    RMGUI_SCROLL_HIT_NONE = 0,
    RMGUI_SCROLL_HIT_TRACK,
    RMGUI_SCROLL_HIT_THUMB
} rmgui_scroll_hit_t;
/* Shared vertical-scroll model. Content, viewport, and offset use logical
 * pixels; bar/thumb rectangles use the same half-open coordinates as input. */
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

/* Standalone operations shared by kernel-backed and host-painted panes. */
void rmgui_scroll_layout(rmgui_scroll_t *scroll, int content_height,
                            int viewport_height, int track_x, int track_y,
                            int track_height);
int rmgui_scroll_max_offset(const rmgui_scroll_t *scroll);
/*
 * Offset moves clamp against the last arrangement and report whether the
 * offset actually moved, so a caller can gate its relayout/repaint on real
 * movement. Returning the resulting offset instead would make every scroll
 * that lands on the top of the content (Home, page/wheel/arrow reaching row
 * zero) indistinguishable from "nothing happened", and such a scroll then
 * never reaches the surface that must repaint it (#386).
 */
int rmgui_scroll_set_offset(rmgui_scroll_t *scroll, int offset);
int rmgui_scroll_wheel(rmgui_scroll_t *scroll, int wheel_y);
rmgui_scroll_hit_t rmgui_scroll_hit_test(const rmgui_scroll_t *scroll,
                                         int x, int y);
int rmgui_scroll_pointer(rmgui_scroll_t *scroll, int x, int y,
                            int pressed, int held);

/*
 * Scrollbar gutter and thumb for a kernel scroll state. Takes no style record:
 * the moved body paints fixed colours, and a style-driven scrollbar would be a
 * pixel change rather than a move.
 */
void rmgui_scroll_paint(rmgui_fb_t *fb, const rmgui_scroll_t *scroll);

#endif /* RMGUI_SCROLL_H */
