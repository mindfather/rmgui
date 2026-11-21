#ifndef RMGUI_EXAMPLE_WIDGET_PILOT_H
#define RMGUI_EXAMPLE_WIDGET_PILOT_H

/* API experiment. Nothing here is installed or part of the RMGui ABI. */
#include "../../rmgui/core/style/style_internal.h"
#include "../../rmgui/elements/slider_internal.h"
#include <rmgui/button.h>

typedef struct {
    rmgui_button_t state;
    const char *label;           /* Borrowed, NUL-terminated. */
} rmgui_button_view_t;

typedef struct {
    rmgui_slider_t state;
    const int64_t *detents;      /* Borrowed; paint marks, not snap points. */
    size_t detent_count;
} rmgui_slider_view_t;

/* Borrowed by each operation. Input does not need a target, font or clip. */
typedef struct {
    rmgui_target_t *target;
    rmgui_font_t *font;
    rmgui_rect_t clip;
    const rmgui_style_snapshot_t *theme;  /* NULL: built-in */
    int font_px;                         /* 0: 17 */
    int scale_percent;                   /* 0: 100 */
} rmgui_ui_t;

static inline int rmgui_slider_view_init(rmgui_slider_view_t *slider,
    int64_t minimum, int64_t maximum, int64_t value)
{
    if (rmgui_slider_init(&slider->state, minimum, maximum, value) != 0)
        return -1;
    slider->detents = NULL;
    slider->detent_count = 0;
    return 0;
}

/* Clamp a host change and return nonzero when it needs a repaint. */
static inline int rmgui_slider_view_set_value(rmgui_slider_view_t *slider,
    int64_t value)
{
    if (value < slider->state.minimum) value = slider->state.minimum;
    if (value > slider->state.maximum) value = slider->state.maximum;
    if (value == slider->state.value) return 0;
    slider->state.value = value;
    return 1;
}

static inline const rmgui_style_snapshot_t *pilot_theme(const rmgui_ui_t *ui)
{
    return ui->theme ? ui->theme : rmgui_style_builtin();
}

static inline int pilot_scale(const rmgui_ui_t *ui)
{
    return ui->scale_percent ? ui->scale_percent : 100;
}

static inline int pilot_resolve(const rmgui_ui_t *ui, rmgui_style_class_t kind,
    rmgui_style_states_t states, rmgui_style_resolved_t *out)
{
    return rmgui_style_resolve(pilot_theme(ui), kind, states,
        ui->font_px ? ui->font_px : 17, pilot_scale(ui), out);
}

/* Layout still owns the boxes. The host keeps routing capture and focus. */
static inline rmgui_input_result_t rmgui_button_event(rmgui_button_view_t *button,
    rmgui_rect_t box, const rmgui_input_t *event)
{
    return rmgui_button_input(&button->state, box, event);
}

static inline rmgui_input_result_t rmgui_slider_event(const rmgui_ui_t *ui,
    rmgui_slider_view_t *slider, rmgui_rect_t box, const rmgui_input_t *event)
{
    int thumb_width = 0;
    if (event && (event->kind == RMGUI_INPUT_KIND_POINTER_PRESS ||
                  event->kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
                  event->kind == RMGUI_INPUT_KIND_POINTER_RELEASE)) {
        int scale = pilot_scale(ui);
        if (scale < 1 || scale > 400)
            return (rmgui_input_result_t){.kind = RMGUI_INPUT_RESULT_REFUSED};
        thumb_width = rmgui__style_slider_thumb_width(pilot_theme(ui), scale);
    }
    return rmgui__slider_input(&slider->state, thumb_width, box, event);
}

/* A style failure returns -1. Recording failures remain on the target. */
static inline int rmgui_button_draw(const rmgui_ui_t *ui,
    const rmgui_button_view_t *button, rmgui_rect_t box)
{
    rmgui_style_resolved_t style;
    if (pilot_resolve(ui, RMGUI_STYLE_CLASS_BUTTON, button->state.states, &style) != 0)
        return -1;
    rmgui_button_paint_to(ui->target, ui->font, &style, box, ui->clip, button->label);
    return 0;
}

static inline int rmgui_slider_draw(const rmgui_ui_t *ui,
    const rmgui_slider_view_t *slider, rmgui_rect_t box)
{
    rmgui_style_resolved_t style;
    if (pilot_resolve(ui, RMGUI_STYLE_CLASS_SLIDER, slider->state.states, &style) != 0)
        return -1;
    rmgui_slider_paint_to(ui->target, &style, box, ui->clip,
                          &slider->state, slider->detents, slider->detent_count);
    return 0;
}

#endif
