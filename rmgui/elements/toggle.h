#ifndef RMGUI_TOGGLE_H
#define RMGUI_TOGGLE_H
#include <stdint.h>
#include "input.h"
#include "style_ext.h"
#include "font.h"
#include "draw_target.h"
#include "motion.h"
#include "ui_context.h"

typedef enum { RMGUI_TOGGLE_OFF, RMGUI_TOGGLE_ON, RMGUI_TOGGLE_MIXED } rmgui_toggle_value_t;
typedef enum { RMGUI_TOGGLE_LABEL_RIGHT, RMGUI_TOGGLE_LABEL_LEFT } rmgui_toggle_label_t;
typedef struct {
    rmgui_toggle_value_t value;
    rmgui_toggle_label_t label_side;
    unsigned char allow_mixed, states, capture, touch, dragged;
    uint32_t touch_id, elapsed_ms, duration_ms;
    int position, start_position, target_position;
    int drag_origin, drag_position;
    rmgui_motion_spring_t spring;
    uint16_t spring_ms;
} rmgui_toggle_t;
int rmgui_toggle_init(rmgui_toggle_t *self, rmgui_toggle_value_t value,
    int allow_mixed, rmgui_toggle_label_t label_side);
int rmgui_toggle_set(rmgui_toggle_t *self, rmgui_toggle_value_t value,
    uint32_t duration_ms, int reduced_motion);
int rmgui_toggle_tick(rmgui_toggle_t *self, uint32_t elapsed_ms, int reduced_motion);
rmgui_size_t rmgui_toggle_measure(const rmgui_font_t *font,
    const rmgui_style_ext_resolved_t *style, const char *label);
rmgui_rect_t rmgui_toggle_track_rect(const rmgui_toggle_t *self,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect);
rmgui_rect_t rmgui_toggle_knob_rect(const rmgui_toggle_t *self,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect);
rmgui_input_result_t rmgui_toggle_input(rmgui_toggle_t *self,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    const rmgui_input_t *in, int reduced_motion);
void rmgui_toggle_paint_to(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_toggle_t *self, const char *label);
void rmgui_toggle_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_toggle_t *self, const char *label);

/** A toggle with a borrowed resolved extension style and an optional borrowed NUL-terminated
 * label. Initialize state with rmgui_toggle_init. */
typedef struct {
    rmgui_toggle_t state;
    const char *label;
    const rmgui_style_ext_resolved_t *style;
} rmgui_toggle_view_t;

/** Route one event at box using the toggle's current resolved style.
 * Invalid input is not consumed; the host owns routing and reduced motion. */
rmgui_input_result_t rmgui_toggle_event(rmgui_toggle_view_t *toggle, rmgui_rect_t box,
    const rmgui_input_t *event, int reduced_motion);

/** Stage the label at the extension's device font size before recording.
 * Returns 0 on success or when no glyphs are needed, -1 on error. */
int rmgui_toggle_prepare(const rmgui_ui_t *ui, const rmgui_toggle_view_t *toggle);

/** Draw at box with the borrowed style. A NULL font omits the label.
 * Returns -1 for invalid arguments or style, otherwise 0; paint errors latch on the target. */
int rmgui_toggle_draw(const rmgui_ui_t *ui, const rmgui_toggle_view_t *toggle, rmgui_rect_t box);
#endif
