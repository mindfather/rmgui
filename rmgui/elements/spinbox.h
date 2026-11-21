#ifndef RMGUI_SPINBOX_H
#define RMGUI_SPINBOX_H
#include "field.h"
#include "style_ext.h"
#include "a11y_types.h"
#include "ui_context.h"
typedef struct {
    int64_t minimum, maximum, step, page_step;
    uint32_t repeat_delay_ms, repeat_interval_ms, accelerate_ms, fast_interval_ms;
    uint8_t decimals;
} rmgui_spinbox_config_t;
typedef struct {
    rmgui_field_t field;
    rmgui_spinbox_config_t config;
    const char *suffix;
    int64_t value;
    uint64_t held_ms, next_repeat_ms;
    int8_t hold;
} rmgui_spinbox_t;
typedef struct { rmgui_rect_t field, suffix, increment, decrement; } rmgui_spinbox_geometry_t;
int rmgui_spinbox_init(rmgui_spinbox_t *, char *storage, size_t capacity,
    const rmgui_spinbox_config_t *, int64_t value);
int rmgui_spinbox_set(rmgui_spinbox_t *, int64_t value);
int rmgui_spinbox_commit(rmgui_spinbox_t *);
int rmgui_spinbox_revert(rmgui_spinbox_t *);
int rmgui_spinbox_geometry(rmgui_rect_t, const rmgui_style_ext_resolved_t *,
    rmgui_spinbox_geometry_t *out);
int rmgui_spinbox_layout(const rmgui_spinbox_t *, const rmgui_style_resolved_t *,
    const rmgui_style_ext_resolved_t *, const rmgui_field_metrics_t *,
    rmgui_rect_t, rmgui_field_layout_t *);
rmgui_input_result_t rmgui_spinbox_input(rmgui_spinbox_t *,
    rmgui_field_layout_t *, rmgui_rect_t,
    const rmgui_style_ext_resolved_t *, const rmgui_input_t *);
int rmgui_spinbox_step(rmgui_spinbox_t *, uint32_t dt_ms);
int rmgui_spinbox_a11y(const rmgui_spinbox_t *, const char *name,
    rmgui_a11y_record_t *out);
int rmgui_spinbox_action(rmgui_spinbox_t *, int direction, int64_t value);
void rmgui_spinbox_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, const rmgui_style_ext_resolved_t *,
    rmgui_rect_t, rmgui_rect_t clip, const rmgui_spinbox_t *,
    const rmgui_field_layout_t *, rmgui_field_caret_t);
void rmgui_spinbox_paint(rmgui_fb_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, const rmgui_style_ext_resolved_t *,
    rmgui_rect_t, rmgui_rect_t clip, const rmgui_spinbox_t *,
    const rmgui_field_layout_t *, rmgui_field_caret_t);

/** Borrowed paint inputs for an arranged spinbox. Use the same field style and
 * extension style as for layout, with the layout in target coordinates for drawing. */
typedef struct {
    const rmgui_style_resolved_t *field_style;
    const rmgui_style_ext_resolved_t *style;
    const rmgui_field_layout_t *layout;
} rmgui_spinbox_presentation_t;

/** Stage the current field and suffix before recording. Returns 0 on success or on
 * CPU targets, -1 on error. The field layout must use the UI font. */
int rmgui_spinbox_prepare(const rmgui_ui_t *ui, const rmgui_spinbox_t *spinbox,
    const rmgui_spinbox_presentation_t *presentation);

/** Draw the spinbox; its current layout and UI font are required. Returns -1 for
 * invalid arguments or style, otherwise 0; paint errors latch on the target. */
int rmgui_spinbox_draw(const rmgui_ui_t *ui, const rmgui_spinbox_t *spinbox,
    const rmgui_spinbox_presentation_t *presentation, rmgui_rect_t box, rmgui_field_caret_t caret);
#endif
