#include "ui.h"

#include <string.h>

#include "skin.h"
#include "slider_internal.h"
#include "style_internal.h"
#include "target_font.h"

static const rmgui_style_snapshot_t *theme(const rmgui_ui_t *ui)
{
    return ui != NULL && ui->theme != NULL ? ui->theme : rmgui_style_builtin();
}

static int scale_percent(const rmgui_ui_t *ui)
{
    return ui != NULL && ui->scale_percent != 0 ? ui->scale_percent : 100;
}

static int font_px(const rmgui_ui_t *ui)
{
    return ui->font_px != 0 ? ui->font_px : 17;
}

static int resolve(const rmgui_ui_t *ui, rmgui_style_class_t kind,
                   rmgui_style_states_t states, rmgui_style_resolved_t *out)
{
    const rmgui_style_snapshot_t *snapshot = theme(ui);
    int px = font_px(ui);
    int scale = scale_percent(ui);
    if (ui->skins != NULL)
        return rmgui_style_resolve_with_skins(snapshot, ui->skins, kind, states,
                                              px, scale, out);
    return rmgui_style_resolve(snapshot, kind, states, px, scale, out);
}

int rmgui_slider_view_init(rmgui_slider_view_t *slider, int64_t minimum,
                          int64_t maximum, int64_t value)
{
    if (slider == NULL || rmgui_slider_init(&slider->state, minimum, maximum, value) != 0)
        return -1;
    slider->detents = NULL;
    slider->detent_count = 0;
    return 0;
}

int rmgui_slider_view_set_value(rmgui_slider_view_t *slider, int64_t value)
{
    if (slider == NULL || slider->state.minimum >= slider->state.maximum)
        return 0;
    if (value < slider->state.minimum) value = slider->state.minimum;
    if (value > slider->state.maximum) value = slider->state.maximum;
    if (value == slider->state.value) return 0;
    slider->state.value = value;
    return 1;
}

rmgui_input_result_t rmgui_button_event(rmgui_button_view_t *button, rmgui_rect_t box,
                                       const rmgui_input_t *event)
{
    return rmgui_button_input(button != NULL ? &button->state : NULL, box, event);
}

rmgui_input_result_t rmgui_slider_event(const rmgui_ui_t *ui, rmgui_slider_view_t *slider,
                                       rmgui_rect_t box, const rmgui_input_t *event)
{
    int width = 0;
    if (slider == NULL || event == NULL)
        return (rmgui_input_result_t){0};
    if (event->kind == RMGUI_INPUT_KIND_POINTER_PRESS ||
        event->kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
        event->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
        int scale = scale_percent(ui);
        if (scale < 1 || scale > 400)
            return (rmgui_input_result_t){.kind = RMGUI_INPUT_RESULT_REFUSED};
        width = rmgui__style_slider_thumb_width(theme(ui), scale);
    }
    return rmgui__slider_input(&slider->state, width, box, event);
}

int rmgui_button_prepare(const rmgui_ui_t *ui, const rmgui_button_view_t *button)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || button == NULL)
        return -1;
    if (ui->target->kind == RMGUI_TARGET_CPU || ui->font == NULL ||
        button->label == NULL || button->label[0] == '\0')
        return 0;
    /* Font metrics do not depend on the skin, so don't look up face art here. */
    if (rmgui_style_resolve(theme(ui), RMGUI_STYLE_CLASS_BUTTON, button->state.states,
                            font_px(ui), scale_percent(ui), &style) != 0)
        return -1;
    return rmgui_font_prepare_to(ui->font, ui->target, button->label,
                                 strlen(button->label), style.font_px);
}

int rmgui_button_draw(const rmgui_ui_t *ui, const rmgui_button_view_t *button,
                      rmgui_rect_t box)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || button == NULL ||
        resolve(ui, RMGUI_STYLE_CLASS_BUTTON, button->state.states, &style) != 0)
        return -1;
    rmgui_button_paint_to(ui->target, ui->font, &style, box, ui->clip,
                          ui->font != NULL ? button->label : NULL);
    return 0;
}

int rmgui_slider_draw(const rmgui_ui_t *ui, const rmgui_slider_view_t *slider,
                      rmgui_rect_t box)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || slider == NULL ||
        (slider->detents == NULL && slider->detent_count != 0) ||
        resolve(ui, RMGUI_STYLE_CLASS_SLIDER, slider->state.states, &style) != 0)
        return -1;
    rmgui_slider_paint_to(ui->target, &style, box, ui->clip,
                          &slider->state, slider->detents, slider->detent_count);
    return 0;
}
