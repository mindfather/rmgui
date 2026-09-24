/* uk_scroll.h — the scroll passenger vocabulary (#876): axes, scrollbar
 * visibility, fixed scrollbar metrics, hit classification and the shared
 * vertical-scroll model struct, plus the standalone uk_scroll_model_*
 * operations implemented in rmgui/uk_query.c (there is no uk_scroll.c
 * unit; ratified in #876). Content, viewport and offset use logical
 * pixels; bar/thumb rectangles use the same half-open coordinates as
 * input.
 *
 * State/authority owner: none — pure vocabulary; a scroll's authority is
 * the kernel side table (uk_scroll_declare/uk_scroll_state) or the
 * caller's own uk_scroll_t for host-painted panes.
 *
 * Dependencies: <stdint.h> (uint64_t state keys); nothing from
 * uk_kernel.h.
 *
 * Boundary: library-side (rmgui) passenger header; included by uk_kernel.h
 * (uk_kernel_t embeds uk_scroll_t by value) so consumers need no new
 * include after the #876 move.
 *
 * Provenance: declarations moved byte-verbatim from client/src/uk_kernel.h
 * (#876); guard, doc and include lines are the split's additions.
 */
#ifndef AUTOMUGEN_UK_SCROLL_H
#define AUTOMUGEN_UK_SCROLL_H

#include <stdint.h>

typedef enum { UK_SCROLL_X, UK_SCROLL_Y, UK_SCROLL_BOTH } uk_scroll_axes_t;
typedef enum { UK_SCROLLBAR_AUTOMATIC, UK_SCROLLBAR_ALWAYS,
               UK_SCROLLBAR_HIDDEN } uk_scrollbar_visibility_t;
enum {
    UK_SCROLLBAR_WIDTH = 14,
    UK_SCROLLBAR_MIN_THUMB = 18,
    UK_SCROLL_WHEEL_STEP = 30
};
typedef enum {
    UK_SCROLL_HIT_NONE = 0,
    UK_SCROLL_HIT_TRACK,
    UK_SCROLL_HIT_THUMB
} uk_scroll_hit_t;
/* Shared vertical-scroll model. Content, viewport, and offset use logical
 * pixels; bar/thumb rectangles use the same half-open coordinates as input. */
typedef struct {
    uint64_t key;
    uk_scroll_axes_t axes;
    uk_scrollbar_visibility_t scrollbar;
    int thickness;
    int offset_x, offset_y;
    int content_w, content_h, viewport_w, viewport_h;
    int bar_x, bar_y, bar_w, bar_h;
    int thumb_x, thumb_y, thumb_w, thumb_h;
    int drag_y, drag_anchor_y;
} uk_scroll_t;

/* Standalone operations shared by kernel-backed and host-painted panes. */
void uk_scroll_model_layout(uk_scroll_t *scroll, int content_height,
                            int viewport_height, int track_x, int track_y,
                            int track_height);
int uk_scroll_model_max_offset(const uk_scroll_t *scroll);
/*
 * Offset moves clamp against the last arrangement and report whether the
 * offset actually moved, so a caller can gate its relayout/repaint on real
 * movement. Returning the resulting offset instead would make every scroll
 * that lands on the top of the content (Home, page/wheel/arrow reaching row
 * zero) indistinguishable from "nothing happened", and such a scroll then
 * never reaches the surface that must repaint it (#386).
 */
int uk_scroll_model_set_offset(uk_scroll_t *scroll, int offset);
int uk_scroll_model_wheel(uk_scroll_t *scroll, int wheel_y);
uk_scroll_hit_t uk_scroll_model_hit_test(const uk_scroll_t *scroll,
                                         int x, int y);
int uk_scroll_model_pointer(uk_scroll_t *scroll, int x, int y,
                            int pressed, int held);

#endif /* AUTOMUGEN_UK_SCROLL_H */
