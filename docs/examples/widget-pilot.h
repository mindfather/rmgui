#ifndef RMGUI_EXAMPLE_WIDGET_PILOT_H
#define RMGUI_EXAMPLE_WIDGET_PILOT_H

/* API experiment. Nothing here is installed or part of the RMGui ABI. */
#include <rmgui/button.h>
#include <rmgui/slider.h>

typedef struct {
    rmgui_button_t state;
    const char *label;           /* Borrowed, NUL-terminated. */
} pilot_button_t;

typedef struct {
    rmgui_slider_t state;
    const int64_t *detents;      /* Borrowed; paint marks, not snap points. */
    size_t detent_count;
} pilot_slider_t;

typedef struct {
    rmgui_style_resolved_t resolved;
    int valid;
} pilot_style_slot_t;

typedef struct {
    const rmgui_style_snapshot_t *theme;
    int font_px, scale_percent;
    pilot_style_slot_t button, slider;
} pilot_styles_t;

typedef struct {
    pilot_styles_t *styles;
    rmgui_target_t *target;
    rmgui_font_t *font;
    rmgui_rect_t clip;
} pilot_paint_t;

/* Bind once for a theme/font size/scale. The snapshot must stay alive and
 * unchanged until rebound; rebinding also works after an in-place edit.
 * Keep one cache per UI thread and style configuration, not per control. */
static inline void pilot_styles_bind(pilot_styles_t *styles,
    const rmgui_style_snapshot_t *theme, int font_px, int scale_percent)
{
    styles->theme = theme;
    styles->font_px = font_px;
    styles->scale_percent = scale_percent;
    styles->button.valid = styles->slider.valid = 0;
}

static inline const rmgui_style_resolved_t *pilot_style(pilot_styles_t *styles,
    pilot_style_slot_t *slot, rmgui_style_class_t class_id, rmgui_style_states_t states)
{
    if (!slot->valid || slot->resolved.states != states) {
        if (rmgui_style_resolve(styles->theme, class_id, states, styles->font_px,
                                styles->scale_percent, &slot->resolved) != 0)
            return NULL;
        slot->valid = 1;
    }
    return &slot->resolved;
}

/* Layout still owns the boxes. The host keeps routing capture and focus. */
static inline rmgui_input_result_t pilot_button_input(pilot_button_t *button,
    rmgui_rect_t box, const rmgui_input_t *event)
{
    return rmgui_button_input(&button->state, box, event);
}

static inline rmgui_input_result_t pilot_slider_input(pilot_slider_t *slider,
    pilot_styles_t *styles, rmgui_rect_t box, const rmgui_input_t *event)
{
    const rmgui_style_resolved_t *style = pilot_style(styles, &styles->slider,
        RMGUI_STYLE_CLASS_SLIDER, slider->state.states);
    if (!style) return (rmgui_input_result_t){.kind = RMGUI_INPUT_RESULT_REFUSED};
    return rmgui_slider_input(&slider->state, style, box, event);
}

/* A style failure returns -1. Recording failures remain on the target. */
static inline int pilot_button_paint(const pilot_button_t *button,
    const pilot_paint_t *paint, rmgui_rect_t box)
{
    const rmgui_style_resolved_t *style = pilot_style(paint->styles,
        &paint->styles->button, RMGUI_STYLE_CLASS_BUTTON, button->state.states);
    if (!style) return -1;
    rmgui_button_paint_to(paint->target, paint->font, style, box, paint->clip, button->label);
    return 0;
}

static inline int pilot_slider_paint(const pilot_slider_t *slider,
    const pilot_paint_t *paint, rmgui_rect_t box)
{
    const rmgui_style_resolved_t *style = pilot_style(paint->styles,
        &paint->styles->slider, RMGUI_STYLE_CLASS_SLIDER, slider->state.states);
    if (!style) return -1;
    rmgui_slider_paint_to(paint->target, style, box, paint->clip,
                           &slider->state, slider->detents, slider->detent_count);
    return 0;
}

#endif
