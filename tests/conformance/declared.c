#include "rmgui/rmgui.h"
#include "rmgui/style_schema.h"
#include "internal.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

rmgui_conf_test_state_name_t rmgui_conf_test_state_name(rmgui_style_states_t states)
{
    rmgui_conf_test_state_name_t out;
    if (rmgui_style_states_name(states, out.text, sizeof out.text) >= sizeof out.text)
        (void)snprintf(out.text, sizeof out.text, "set:%u", states);
    return out;
}

/* The oracle selects authored rows independently of the production resolver;
 * the schema getter follows an authored reference at its current token value. */
static rmgui_color_t declared_color(const rmgui_style_snapshot_t *s, size_t offset)
{
    size_t i;
    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        if (row->offset == offset && row->kind == RMGUI_STYLE_FIELD_KIND_COLOR)
            return rmgui_style_field_color(s, row);
    }
    return (rmgui_color_t){0, 0, 0, 0};
}
#define COLOR(member) declared_color(s, offsetof(rmgui_style_snapshot_t, member))

void rmgui_conf_test_declared(const rmgui_style_snapshot_t *s,
                              rmgui_style_class_t class_id,
                              rmgui_style_states_t st,
                              rmgui_conf_test_declared_t *d)
{
    const int hover = (st & RMGUI_STYLE_STATE_HOVER) != 0;
    const int pressed = (st & RMGUI_STYLE_STATE_PRESSED) != 0;
    const int focused = (st & RMGUI_STYLE_STATE_FOCUSED) != 0;
    const int disabled = (st & RMGUI_STYLE_STATE_DISABLED) != 0;
    const int selected = (st & RMGUI_STYLE_STATE_SELECTED) != 0;
    const int inactive = (st & RMGUI_STYLE_STATE_INACTIVE) != 0;
    /* An inactive window shows its unfocused title whatever its focus bit says. */
    const int title_focused = focused && !inactive;

    memset(d, 0, sizeof *d);
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        d->background = disabled ? COLOR(button.background)
            : pressed ? COLOR(button.background_pressed)
            : (selected || hover) ? COLOR(button.background_hover)
            : COLOR(button.background);
        d->overlay_disabled = disabled ? COLOR(button.overlay_disabled)
                                        : (rmgui_color_t){0};
        d->border = focused ? COLOR(button.border_focused) : COLOR(button.border);
        d->text_disabled = COLOR(colors.border_strong);
        d->text = disabled ? d->text_disabled : COLOR(button.text);
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        d->background = disabled ? COLOR(dropdown.background_disabled)
            : (pressed || selected || hover) ? COLOR(dropdown.background_hover)
            : COLOR(dropdown.background);
        d->border = focused ? COLOR(dropdown.border_focused) : COLOR(dropdown.border);
        d->text_disabled = COLOR(colors.border_strong);
        d->chevron = disabled ? d->text_disabled : COLOR(dropdown.chevron);
        d->text = disabled ? d->text_disabled : COLOR(dropdown.text);
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        d->background = COLOR(slider.track);
        d->track_filled = disabled ? COLOR(slider.thumb_border) : COLOR(slider.track_filled);
        d->thumb = disabled ? COLOR(slider.thumb_border)
            : pressed ? COLOR(slider.thumb_pressed) : COLOR(slider.thumb);
        d->border = focused ? COLOR(slider.thumb_border_focused)
                            : COLOR(slider.thumb_border);
        d->tick = COLOR(slider.tick);
        break;
    case RMGUI_STYLE_CLASS_CHOICE:
        d->background = pressed ? COLOR(choice.indicator_pressed)
            : hover ? COLOR(choice.indicator_hover) : COLOR(choice.indicator);
        d->mark = disabled ? COLOR(choice.text_disabled) : COLOR(choice.mark);
        d->border = focused ? COLOR(choice.indicator_border_focused)
            : disabled ? COLOR(colors.border) : COLOR(choice.indicator_border);
        d->text_disabled = COLOR(choice.text_disabled);
        d->text = disabled ? COLOR(choice.text_disabled) : COLOR(choice.text);
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        d->background = disabled ? COLOR(colors.background)
            : pressed ? COLOR(list_row.background_hover)
            : selected ? COLOR(list_row.background_selected)
            : hover ? COLOR(list_row.background_hover) : COLOR(list_row.background);
        d->text_disabled = COLOR(list_row.text_disabled);
        d->text = disabled ? COLOR(list_row.text_disabled)
            : selected ? COLOR(list_row.text_selected) : COLOR(list_row.text);
        d->border = focused ? COLOR(list_row.border_focused) : COLOR(list_row.border);
        break;
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        d->background = COLOR(text_field.background);
        d->border = focused ? COLOR(text_field.border_focused)
                            : COLOR(text_field.border);
        d->text_disabled = COLOR(text_field.text_disabled);
        d->text_placeholder = COLOR(text_field.text_placeholder);
        d->text = disabled ? COLOR(text_field.text_disabled) : COLOR(text_field.text);
        break;
    case RMGUI_STYLE_CLASS_TAB:
        d->background = disabled ? COLOR(tab.background_disabled)
            : pressed ? COLOR(tab.background_pressed)
            : selected ? COLOR(tab.background_selected)
            : hover ? COLOR(tab.background_hover) : COLOR(tab.background);
        d->text_disabled = COLOR(colors.border_strong);
        d->text = disabled ? d->text_disabled : COLOR(tab.text);
        d->border = focused ? COLOR(tab.border_focused) : COLOR(tab.border);
        break;
    case RMGUI_STYLE_CLASS_WINDOW:
        d->title_highlight = disabled ? COLOR(colors.background)
            : title_focused ? COLOR(window.title_highlight_focused)
            : COLOR(window.title_highlight);
        d->title_top = disabled ? COLOR(colors.background)
            : title_focused ? COLOR(window.title_top_focused) : COLOR(window.title_top);
        d->title_bottom = disabled ? COLOR(colors.background)
            : title_focused ? COLOR(window.title_bottom_focused) : COLOR(window.title_bottom);
        d->background = COLOR(colors.background);
        d->inner_border = COLOR(window.inner_border);
        d->border = COLOR(window.border);
        d->bevel_light = disabled ? COLOR(window.text_disabled) : COLOR(window.bevel_light);
        d->bevel_dark = COLOR(window.bevel_dark);
        d->title_button = COLOR(window.title_button);
        d->title_button_hover = COLOR(window.title_button_hover);
        d->title_button_pressed = COLOR(window.title_button_pressed);
        d->title_button_disabled = COLOR(window.title_button_disabled);
        d->title_button_inactive = COLOR(window.title_button_inactive);
        d->title_button_painted = disabled ? d->title_button_disabled
            : inactive ? d->title_button_inactive : d->title_button;
        d->shadow = COLOR(window.shadow);
        d->text_disabled = COLOR(window.text_disabled);
        d->text = disabled ? d->text_disabled : COLOR(window.text);
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        d->background = COLOR(context_menu.background);
        d->item_background = disabled ? COLOR(colors.background)
            : pressed ? COLOR(context_menu.item_background_pressed)
            : selected ? COLOR(context_menu.item_background_selected)
            : hover ? COLOR(context_menu.item_background_hover)
            : COLOR(context_menu.item_background);
        d->text_disabled = COLOR(context_menu.text_disabled);
        d->text = disabled ? COLOR(context_menu.text_disabled)
            : selected ? COLOR(context_menu.text_selected) : COLOR(context_menu.text);
        d->border = COLOR(context_menu.border);
        d->item_border_focused = COLOR(context_menu.item_border_focused);
        d->separator = COLOR(context_menu.separator);
        break;
    case RMGUI_STYLE_CLASS_CHART:
        d->background = COLOR(chart.background);
        d->border = COLOR(chart.border);
        d->text_disabled = COLOR(colors.border_strong);
        d->text = disabled ? d->text_disabled : COLOR(colors.text);
        d->grid = COLOR(chart.grid);
        d->grid_strong = COLOR(chart.grid_strong);
        d->crosshair = COLOR(chart.crosshair);
        d->series[0] = COLOR(chart.series[0]);
        d->series[1] = COLOR(chart.series[1]);
        d->series[2] = COLOR(chart.series[2]);
        d->series[3] = COLOR(chart.series[3]);
        d->series[4] = COLOR(chart.series[4]);
        d->series[5] = COLOR(chart.series[5]);
        d->up = COLOR(chart.up);
        d->down = COLOR(chart.down);
        break;
    case RMGUI_STYLE_CLASS_PROGRESS:
        d->background = COLOR(progress.track);
        d->fill = disabled ? COLOR(progress.fill_disabled) : COLOR(progress.fill);
        d->border = COLOR(progress.border);
        d->text_disabled = COLOR(colors.border_strong);
        d->text = disabled ? d->text_disabled : COLOR(progress.text);
        break;
    case RMGUI_STYLE_CLASS_SCROLLBAR:
        d->background = COLOR(scrollbar.track);
        d->border = COLOR(scrollbar.border);
        d->thumb_hover = COLOR(scrollbar.thumb_hover);
        d->thumb_pressed = COLOR(scrollbar.thumb_pressed);
        d->thumb_disabled = COLOR(scrollbar.thumb_disabled);
        d->thumb = disabled ? d->thumb_disabled
            : pressed ? d->thumb_pressed
            : hover ? d->thumb_hover : COLOR(scrollbar.thumb);
        d->arrow = COLOR(scrollbar.arrow);
        d->arrow_hover = COLOR(scrollbar.arrow_hover);
        d->arrow_pressed = COLOR(scrollbar.arrow_pressed);
        d->arrow_disabled = COLOR(scrollbar.arrow_disabled);
        d->glyph = COLOR(scrollbar.glyph);
        d->glyph_disabled = COLOR(scrollbar.glyph_disabled);
        d->grip = COLOR(scrollbar.grip);
        break;
    default:
        break;
    }
}
#undef COLOR
