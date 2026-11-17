/* Caller-owned transient notification queue, integer time and reflow. */
#ifndef RMGUI_TOAST_H
#define RMGUI_TOAST_H
#include "input.h"
#include "style.h"
#include "draw_target.h"
#include "font.h"
#include "a11y_types.h"
#include "style_ext.h"
#include "motion.h"
/* Severity chooses one caller-resolved extension style. */
typedef enum { RMGUI_TOAST_INFO, RMGUI_TOAST_SUCCESS, RMGUI_TOAST_WARNING,
               RMGUI_TOAST_ERROR } rmgui_toast_severity_t;
/* Stack origin; queued notifications enter at the origin after promotion. */
typedef enum { RMGUI_TOAST_TOP_LEFT, RMGUI_TOAST_TOP_RIGHT,
               RMGUI_TOAST_BOTTOM_LEFT, RMGUI_TOAST_BOTTOM_RIGHT } rmgui_toast_corner_t;
/* Borrowed message/action strings; timeout_ms=0 persists until dismissed.
 * id is nonzero and <=INT_MAX, unique within the queue. Other fields private. */
typedef struct {
    uint32_t id, timeout_ms, remaining_ms;
    const char *text, *action;
    rmgui_toast_severity_t severity;
    rmgui_motion_spring_t motion;
    uint32_t motion_ms;
    uint8_t hovered, placed;
} rmgui_toast_item_t;
/* Zero-initialize or init. Entries [0,count) are FIFO; only the first
 * max_visible age or paint. Capacity has no library-imposed bound. Geometry
 * and durations are caller configuration: width/height>0, gap>=0,
 * reflow_ms bounds each damped-spring transition (0 snaps); reduced_motion
 * also snaps. Q16 stack extents are limited to 32767 pixels. Arrange refuses
 * larger extents unchanged. */
typedef struct {
    rmgui_toast_item_t *items;
    size_t capacity, count, max_visible;
    rmgui_toast_corner_t corner;
    int width, height, gap;
    uint32_t reflow_ms, pressed_id;
    uint8_t reduced_motion, pressed_action;
    rmgui_rect_t viewport;
} rmgui_toast_t;
/* Bind caller slots; max_visible>0 <=capacity. 0 or -1 for invalid/NULL
 * arguments, unchanged. Defaults: top right, 300x64, 8 gap, 180ms reflow. */
int rmgui_toast_init(rmgui_toast_t *, rmgui_toast_item_t *, size_t capacity, size_t max_visible);
/* Append a borrowed notification; duplicates/full/invalid return -1 without
 * mutation. Queue overflow never evicts an existing notification. */
int rmgui_toast_enqueue(rmgui_toast_t *, uint32_t id, const char *text,
    const char *action, rmgui_toast_severity_t, uint32_t timeout_ms);
/* Remove id and compact remaining FIFO items. 0, or -1 missing/invalid. */
int rmgui_toast_dismiss(rmgui_toast_t *, uint32_t id);
/* Set stack viewport/reflow targets. Width/height must fit viewport and Q16
 * stack extent. 0 or -1 invalid, unchanged. Call after queue/config changes. */
int rmgui_toast_arrange(rmgui_toast_t *, rmgui_rect_t viewport);
/* Advance visible unhovered timers and damped-spring reflow; expired
 * items dismiss. Newly promoted items do not consume the current dt. Returns
 * 1 changed, 0 quiet, -1 invalid configuration (unchanged). */
int rmgui_toast_step(rmgui_toast_t *, uint32_t dt_ms);
/* Visible item's current rect; -1 for NULL/queued/out of bounds, unchanged. */
int rmgui_toast_rect(const rmgui_toast_t *, size_t item, rmgui_rect_t *out);
/* Hover pauses timeout. Rightmost height-wide region dismisses; the adjacent
 * width 2*height region activates action, if present. Press/release or focused
 * ENTER activates, DELETE/ESC dismiss. Keyboard item is supplied by caller
 * focus routing. ACTION/CANCEL value is id. NULL yields zero result. */
rmgui_input_result_t rmgui_toast_input(rmgui_toast_t *, size_t keyboard_item,
    const rmgui_input_t *);
/* Paint visible stack with four severity extension styles. CPU/RECORD parity;
 * prepare borrowed message/action glyphs before RECORD. No allocation. */
void rmgui_toast_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t styles[4], rmgui_rect_t clip, const rmgui_toast_t *);
/* CPU equivalent. */
void rmgui_toast_paint(rmgui_fb_t *, rmgui_font_t *,
    const rmgui_style_resolved_t styles[4], rmgui_rect_t clip, const rmgui_toast_t *);
/* Register extension class "toast": background,text,border COLOR properties.
 * Hosts author per-state overlays and severity styles; no builtin class added. */
int rmgui_toast_style_register(rmgui_style_ext_t *, size_t *class_id);
/* ERROR/WARNING are assertive ALERT; others polite STATUS. Queued items are
 * HIDDEN. 0 or -1 invalid arguments/item, out unchanged. */
int rmgui_a11y_from_toast(const rmgui_toast_t *, size_t item, rmgui_a11y_record_t *out);
#endif
