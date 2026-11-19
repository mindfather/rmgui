/* Allocation-free adapters over public retained element state. */
#include "a11y.h"

#include <limits.h>

static rmgui_a11y_record_t record(rmgui_a11y_role_t role, const char *name)
{
    rmgui_a11y_record_t out = {0};
    out.role = role;
    out.name = name != NULL ? name : "";
    return out;
}

static uint32_t states(rmgui_style_states_t value, int focusable)
{
    uint32_t out = focusable ? RMGUI_A11Y_STATE_FOCUSABLE : 0;
    if (value & RMGUI_STYLE_STATE_FOCUSED) out |= RMGUI_A11Y_STATE_FOCUSED;
    if (value & RMGUI_STYLE_STATE_DISABLED) out |= RMGUI_A11Y_STATE_DISABLED;
    if (value & RMGUI_STYLE_STATE_SELECTED) out |= RMGUI_A11Y_STATE_SELECTED;
    if (value & RMGUI_STYLE_STATE_PRESSED) out |= RMGUI_A11Y_STATE_PRESSED;
    return out;
}

static int index_or_none(size_t value, size_t count, size_t none)
{
    return value < count || value == none;
}

static int group_count(size_t count)
{
    return count > 0 && count <= INT_MAX;
}

int rmgui_a11y_from_button(const rmgui_button_t *self, const char *name,
                           rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t value = record(RMGUI_A11Y_ROLE_BUTTON, name);
    if (self == NULL || out == NULL || self->capture > 1) return -1;
    value.states = states(self->states, 1);
    *out = value;
    return 0;
}

int rmgui_a11y_from_choice(const rmgui_choice_t *self, size_t item,
                           const char *name, rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t value;
    if (self == NULL || out == NULL || !group_count(self->count) ||
        item >= self->count || self->selected == NULL || self->focus >= self->count ||
        self->kind > RMGUI_CHOICE_KIND_RADIO ||
        !index_or_none(self->hover, self->count, RMGUI_CHOICE_NONE) ||
        !index_or_none(self->pressed, self->count, RMGUI_CHOICE_NONE) ||
        self->selected[item] > 1) return -1;
    value = record(self->kind == RMGUI_CHOICE_KIND_RADIO ? RMGUI_A11Y_ROLE_RADIO :
                   RMGUI_A11Y_ROLE_CHECKBOX, name);
    value.states = states(rmgui_choice_states(self, item), 1);
    value.states &= ~(uint32_t)RMGUI_A11Y_STATE_SELECTED;
    if (self->selected[item]) value.states |= RMGUI_A11Y_STATE_CHECKED;
    value.pos_in_set = (uint32_t)item + 1u;
    value.set_size = (uint32_t)self->count;
    *out = value;
    return 0;
}

int rmgui_a11y_from_slider(const rmgui_slider_t *self, const char *name,
                           rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t value = record(RMGUI_A11Y_ROLE_SLIDER, name);
    if (self == NULL || out == NULL || self->minimum >= self->maximum ||
        self->value < self->minimum || self->value > self->maximum ||
        self->capture > 1) return -1;
    value.states = states(self->states, 1);
    value.minimum = self->minimum;
    value.maximum = self->maximum;
    value.value = self->value;
    value.step = 1;
    value.has_numeric = 1;
    value.orientation = RMGUI_A11Y_ORIENTATION_HORIZONTAL;
    *out = value;
    return 0;
}

int rmgui_a11y_from_list_row(const rmgui_list_row_t *self, size_t item,
                             const char *name, rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t value = record(RMGUI_A11Y_ROLE_LISTITEM, name);
    if (self == NULL || out == NULL || !group_count(self->count) ||
        item >= self->count || self->focus >= self->count ||
        !index_or_none(self->selected, self->count, RMGUI_LIST_ROW_NONE) ||
        !index_or_none(self->hover, self->count, RMGUI_LIST_ROW_NONE) ||
        !index_or_none(self->pressed, self->count, RMGUI_LIST_ROW_NONE)) return -1;
    value.states = states(rmgui_list_row_states(self, item), 1);
    value.pos_in_set = (uint32_t)item + 1u;
    value.set_size = (uint32_t)self->count;
    *out = value;
    return 0;
}

int rmgui_a11y_from_dropdown(const rmgui_dropdown_t *self, const char *name,
                             rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t value = record(RMGUI_A11Y_ROLE_COMBOBOX, name);
    if (self == NULL || out == NULL || !group_count(self->count) ||
        self->visible_rows == 0 || self->visible_rows > self->count ||
        self->selected >= self->count || self->highlighted >= self->count ||
        self->first_visible > self->count - self->visible_rows || self->open > 1 ||
        self->capture > 2 ||
        !index_or_none(self->hover, self->count, RMGUI_DROPDOWN_NONE) ||
        !index_or_none(self->pressed, self->count, RMGUI_DROPDOWN_NONE)) return -1;
    value.states = states(self->states, 1) |
        (self->open ? RMGUI_A11Y_STATE_EXPANDED : RMGUI_A11Y_STATE_COLLAPSED);
    value.value = (int64_t)self->selected;
    value.minimum = 0;
    value.maximum = (int64_t)self->count - 1;
    value.step = 1;
    value.has_numeric = 1;
    value.pos_in_set = (uint32_t)self->selected + 1u;
    value.set_size = (uint32_t)self->count;
    *out = value;
    return 0;
}

int rmgui_a11y_from_tab(const rmgui_tab_t *self, size_t item, const char *name,
                        rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t value = record(RMGUI_A11Y_ROLE_TAB, name);
    if (self == NULL || out == NULL || !group_count(self->count) ||
        item >= self->count || self->items == NULL || self->saved_focus == NULL ||
        self->disabled == NULL || self->selected >= self->count ||
        self->visible_count == 0 || self->visible_count > self->count ||
        self->first_visible > self->count - self->visible_count ||
        !index_or_none(self->hover, self->count, RMGUI_TAB_NONE) ||
        !index_or_none(self->pressed, self->count, RMGUI_TAB_NONE)) return -1;
    if (self->disabled[item] > 1 || self->items[item].tab_id == 0 ||
        self->items[item].panel_id == 0 ||
        self->items[item].tab_id == self->items[item].panel_id) return -1;
    value.states = states(rmgui_tab_states(self, item), 1);
    value.pos_in_set = (uint32_t)item + 1u;
    value.set_size = (uint32_t)self->count;
    value.controls.ids = &self->items[item].panel_id;
    value.controls.count = 1;
    *out = value;
    return 0;
}

static int field_valid(const rmgui_field_t *self)
{
    if (self->text == NULL || self->capacity == 0 ||
        self->length > self->capacity || self->caret > self->length ||
        self->anchor > self->length || self->text[self->length] != '\0' ||
        self->multiline > 1 || self->capture > 3)
        return 0;
    return (self->caret == self->length ||
            ((unsigned char)self->text[self->caret] & 0xc0u) != 0x80u) &&
           (self->anchor == self->length ||
            ((unsigned char)self->text[self->anchor] & 0xc0u) != 0x80u);
}

int rmgui_a11y_from_field(const rmgui_field_t *self, const char *name,
                          rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t value;
    if (self == NULL || out == NULL || !field_valid(self)) return -1;
    value = record(RMGUI_A11Y_ROLE_TEXTBOX, name != NULL ? name : self->hint);
    value.states = states(self->states, 1);
    if (self->multiline) value.states |= RMGUI_A11Y_STATE_MULTILINE;
    if (self->mask.codepoint == 0) value.value_text = self->text;
    *out = value;
    return 0;
}

int rmgui_a11y_from_progress(const rmgui_progress_t *self, const char *name,
                             rmgui_a11y_record_t *out)
{
    rmgui_progress_accessibility_t source;
    rmgui_a11y_record_t value;
    if (out == NULL || rmgui_progress_accessibility(self, &source) != 0) return -1;
    value = record(RMGUI_A11Y_ROLE_PROGRESSBAR, name != NULL ? name : source.label);
    value.states = RMGUI_A11Y_STATE_READONLY;
    if (source.indeterminate) value.states |= RMGUI_A11Y_STATE_BUSY;
    value.has_numeric = (uint8_t)!source.indeterminate;
    value.value = source.value;
    value.maximum = source.maximum;
    value.step = 1;
    value.orientation = self->orientation == RMGUI_PROGRESS_VERTICAL ?
        RMGUI_A11Y_ORIENTATION_VERTICAL : RMGUI_A11Y_ORIENTATION_HORIZONTAL;
    *out = value;
    return 0;
}

int rmgui_a11y_from_context_menu(const rmgui_context_menu_t *self, size_t item,
                                 const char *name, rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t value = record(RMGUI_A11Y_ROLE_MENUITEM, name);
    size_t i;
    if (self == NULL || out == NULL || !group_count(self->count) ||
        self->items == NULL || item >= self->count ||
        !index_or_none(self->hover, self->count, RMGUI_CONTEXT_MENU_NONE) ||
        !index_or_none(self->pressed, self->count, RMGUI_CONTEXT_MENU_NONE) ||
        !index_or_none(self->focus, self->count, RMGUI_CONTEXT_MENU_NONE)) return -1;
    for (i = 0; i < self->count; ++i)
        if (self->items[i].label == NULL || self->items[i].disabled > 1 ||
            self->items[i].separator_before > 1) return -1;
    if (name == NULL) value.name = self->items[item].label;
    value.states = states(rmgui_context_menu_states(self, item), 1);
    value.pos_in_set = (uint32_t)item + 1u;
    value.set_size = (uint32_t)self->count;
    *out = value;
    return 0;
}

int rmgui_a11y_from_section(const char *name, rmgui_a11y_record_t *out)
{
    if (out == NULL) return -1;
    *out = record(RMGUI_A11Y_ROLE_GROUP, name);
    return 0;
}

int rmgui_a11y_from_window_frame(const rmgui_window_frame_t *self,
                                 const char *name, rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t value = record(RMGUI_A11Y_ROLE_WINDOW, name);
    if (self == NULL || out == NULL || self->capture > 1 || self->group_hover > 1 ||
        self->hover > RMGUI_WINDOW_FRAME_CONTROL_RESTORE ||
        self->pressed > RMGUI_WINDOW_FRAME_CONTROL_RESTORE) return -1;
    value.states = states(self->states, 1);
    *out = value;
    return 0;
}
