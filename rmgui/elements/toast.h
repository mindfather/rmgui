#ifndef RMGUI_TOAST_H
#define RMGUI_TOAST_H
#include "input.h"
#include "style.h"
#include "draw_target.h"
#include "font.h"
#include "a11y_types.h"
#include "style_ext.h"
#include "motion.h"
#include "ui_context.h"
typedef enum { RMGUI_TOAST_INFO, RMGUI_TOAST_SUCCESS, RMGUI_TOAST_WARNING,
               RMGUI_TOAST_ERROR } rmgui_toast_severity_t;
typedef enum { RMGUI_TOAST_TOP_LEFT, RMGUI_TOAST_TOP_RIGHT,
               RMGUI_TOAST_BOTTOM_LEFT, RMGUI_TOAST_BOTTOM_RIGHT } rmgui_toast_corner_t;
typedef struct {
    uint32_t id, timeout_ms, remaining_ms;
    const char *text, *action;
    rmgui_toast_severity_t severity;
    rmgui_motion_spring_t motion;
    uint32_t motion_ms;
    uint8_t hovered, placed;
} rmgui_toast_item_t;
typedef struct {
    rmgui_toast_item_t *items;
    size_t capacity, count, max_visible;
    rmgui_toast_corner_t corner;
    int width, height, gap;
    uint32_t reflow_ms, pressed_id;
    uint8_t reduced_motion, pressed_action;
    rmgui_rect_t viewport;
} rmgui_toast_t;

/** Stage the current arranged messages, actions and close labels before
 * recording. Styles are borrowed, device-resolved and in severity order.
 * CPU targets need no staging. Returns 0 on success or -1 on error. */
int rmgui_toast_prepare(const rmgui_ui_t *, const rmgui_toast_t *,
    const rmgui_style_resolved_t styles[4]);
/** Draw the arranged queue with four device-resolved styles in severity
 * order. Returns -1 for invalid arguments, otherwise 0; paint failures latch
 * on the target. */
int rmgui_toast_draw(const rmgui_ui_t *, const rmgui_toast_t *,
    const rmgui_style_resolved_t styles[4]);

int rmgui_toast_init(rmgui_toast_t *, rmgui_toast_item_t *, size_t capacity, size_t max_visible);
int rmgui_toast_enqueue(rmgui_toast_t *, uint32_t id, const char *text,
    const char *action, rmgui_toast_severity_t, uint32_t timeout_ms);
int rmgui_toast_dismiss(rmgui_toast_t *, uint32_t id);
int rmgui_toast_arrange(rmgui_toast_t *, rmgui_rect_t viewport);
int rmgui_toast_step(rmgui_toast_t *, uint32_t dt_ms);
int rmgui_toast_rect(const rmgui_toast_t *, size_t item, rmgui_rect_t *out);
rmgui_input_result_t rmgui_toast_input(rmgui_toast_t *, size_t keyboard_item,
    const rmgui_input_t *);
void rmgui_toast_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t styles[4], rmgui_rect_t clip, const rmgui_toast_t *);
void rmgui_toast_paint(rmgui_fb_t *, rmgui_font_t *,
    const rmgui_style_resolved_t styles[4], rmgui_rect_t clip, const rmgui_toast_t *);
int rmgui_toast_style_register(rmgui_style_ext_t *, size_t *class_id);
int rmgui_a11y_from_toast(const rmgui_toast_t *, size_t item, rmgui_a11y_record_t *out);
#endif
