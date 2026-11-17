#include "a11y.h"
#include "a11y_controls_internal.h"
#include <limits.h>

static rmgui_a11y_record_t record(rmgui_a11y_role_t role, const char *name, uint8_t states)
{
    rmgui_a11y_record_t r = {0};
    r.role = role; r.name = name ? name : "";
    r.states = RMGUI_A11Y_STATE_FOCUSABLE;
    if (states & RMGUI_STYLE_STATE_DISABLED) r.states |= RMGUI_A11Y_STATE_DISABLED;
    if (states & RMGUI_STYLE_STATE_FOCUSED) r.states |= RMGUI_A11Y_STATE_FOCUSED;
    if (states & RMGUI_STYLE_STATE_PRESSED) r.states |= RMGUI_A11Y_STATE_PRESSED;
    return r;
}
int rmgui_a11y_from_splitter(const rmgui_splitter_t *s, size_t divider,
    const char *name, rmgui_a11y_record_t *out)
{
    if (!s || !out || !s->panes || !s->sizes || s->count < 2 ||
        s->count > INT_MAX || divider >= s->count - 1) return -1;
    rmgui_a11y_record_t r = record(RMGUI_A11Y_ROLE_SEPARATOR, name, s->states);
    r.has_numeric = 1; r.value = s->sizes[divider];
    r.minimum = s->panes[divider].collapsible ? 0 : s->panes[divider].minimum;
    r.maximum = s->panes[divider].maximum; r.step = s->step;
    r.orientation = s->axis == RMGUI_SPLITTER_HORIZONTAL ?
        RMGUI_A11Y_ORIENTATION_VERTICAL : RMGUI_A11Y_ORIENTATION_HORIZONTAL;
    *out = r; return 0;
}
int rmgui_a11y_from_toggle(const rmgui_toggle_t *s, const char *name,
    rmgui_a11y_record_t *out)
{
    if (!s || !out || s->value < RMGUI_TOGGLE_OFF || s->value > RMGUI_TOGGLE_MIXED ||
        s->allow_mixed > 1 || (s->value == RMGUI_TOGGLE_MIXED && !s->allow_mixed)) return -1;
    rmgui_a11y_record_t r = record(RMGUI_A11Y_ROLE_SWITCH, name, s->states);
    if (s->value == RMGUI_TOGGLE_ON) r.states |= RMGUI_A11Y_STATE_CHECKED;
    if (s->value == RMGUI_TOGGLE_MIXED) r.states |= RMGUI_A11Y_STATE_MIXED;
    *out = r; return 0;
}
int rmgui_a11y_from_spinbox(const rmgui_spinbox_t *s, const char *name,
    rmgui_a11y_record_t *out)
{
    return rmgui_spinbox_a11y(s, name, out);
}
int rmgui_a11y_from_toolbar(const rmgui_toolbar_t *s, size_t item,
    const char *name, rmgui_a11y_record_t *out)
{
    if (!s || !out || !s->items || s->count > INT_MAX ||
        (item != SIZE_MAX && item >= s->count)) return -1;
    rmgui_a11y_record_t r = record(RMGUI_A11Y_ROLE_TOOLBAR, name, s->states);
    r.orientation = s->vertical ? RMGUI_A11Y_ORIENTATION_VERTICAL :
        RMGUI_A11Y_ORIENTATION_HORIZONTAL;
    if (item == SIZE_MAX) r.states &= ~(uint32_t)RMGUI_A11Y_STATE_FOCUSABLE;
    else {
        const rmgui_toolbar_item_t *v = &s->items[item];
        r.role = v->kind == RMGUI_TOOLBAR_SEPARATOR ? RMGUI_A11Y_ROLE_SEPARATOR : RMGUI_A11Y_ROLE_BUTTON;
        if (!name) r.name = v->label;
        if (v->disabled) r.states |= RMGUI_A11Y_STATE_DISABLED;
        if (v->checked) r.states |= RMGUI_A11Y_STATE_CHECKED;
        if (s->focus != item) r.states &= ~(uint32_t)RMGUI_A11Y_STATE_FOCUSED;
        if (v->kind == RMGUI_TOOLBAR_SEPARATOR) r.states &= ~(uint32_t)RMGUI_A11Y_STATE_FOCUSABLE;
        r.pos_in_set = (uint32_t)item + 1; r.set_size = (uint32_t)s->count;
    }
    *out = r; return 0;
}
int rmgui_a11y_from_menubar(const rmgui_menubar_t *s, size_t item,
    const char *name, rmgui_a11y_record_t *out)
{
    if (!s || !out || !s->items || s->count > INT_MAX ||
        (item != SIZE_MAX && item >= s->count)) return -1;
    rmgui_a11y_record_t r = record(RMGUI_A11Y_ROLE_MENUBAR, name, s->states);
    if (item == SIZE_MAX) r.states &= ~(uint32_t)RMGUI_A11Y_STATE_FOCUSABLE;
    else {
        r.role = RMGUI_A11Y_ROLE_MENUITEM;
        if (!name) r.name = s->items[item].label;
        if (s->items[item].disabled) r.states |= RMGUI_A11Y_STATE_DISABLED;
        if (s->focus != item) r.states &= ~(uint32_t)RMGUI_A11Y_STATE_FOCUSED;
        r.states |= s->open == item ? RMGUI_A11Y_STATE_EXPANDED : RMGUI_A11Y_STATE_COLLAPSED;
        r.pos_in_set = (uint32_t)item + 1; r.set_size = (uint32_t)s->count;
    }
    *out = r; return 0;
}
int rmgui_a11y_from_tooltip(const rmgui_tooltip_group_t *group,
    const rmgui_tooltip_t *s, const char *name, rmgui_a11y_record_t *out)
{
    if (!group || !s || !out) return -1;
    rmgui_a11y_record_t r = {0};
    r.role = RMGUI_A11Y_ROLE_TOOLTIP; r.name = name ? name : "";
    if (!rmgui_tooltip_visible(group, s)) r.states = RMGUI_A11Y_STATE_HIDDEN;
    *out = r; return 0;
}
int rmgui__a11y_control_record(const rmgui_a11y_binding_t *b, rmgui_a11y_record_t *out)
{
    switch (b->kind) {
    case RMGUI_A11Y_ELEMENT_SPLITTER: return rmgui_a11y_from_splitter(b->element, b->item, NULL, out);
    case RMGUI_A11Y_ELEMENT_TOGGLE: return rmgui_a11y_from_toggle(b->element, NULL, out);
    case RMGUI_A11Y_ELEMENT_SPINBOX: return rmgui_a11y_from_spinbox(b->element, NULL, out);
    case RMGUI_A11Y_ELEMENT_TOOLBAR: return rmgui_a11y_from_toolbar(b->element, b->item, NULL, out);
    case RMGUI_A11Y_ELEMENT_MENUBAR: return rmgui_a11y_from_menubar(b->element, b->item, NULL, out);
    default: return -1;
    }
}
int rmgui__a11y_control_action(const rmgui_a11y_binding_t *b,
    const rmgui_a11y_action_t *action, rmgui_input_result_t *out)
{
    rmgui_input_result_t r = {0};
    int64_t before, after;
    if (b->kind == RMGUI_A11Y_ELEMENT_TOGGLE) {
        rmgui_toggle_t *s = b->element;
        int64_t value = action->value;
        before = s->value;
        if (action->kind == RMGUI_A11Y_ACTION_PRESS) value = s->value == RMGUI_TOGGLE_ON ? RMGUI_TOGGLE_OFF : RMGUI_TOGGLE_ON;
        else if (action->kind != RMGUI_A11Y_ACTION_SET_VALUE) return 1;
        if (value < RMGUI_TOGGLE_OFF || value > RMGUI_TOGGLE_MIXED ||
            rmgui_toggle_set(s, (rmgui_toggle_value_t)value, 0, 1) != 0) return -1;
        after = s->value;
    } else if (b->kind == RMGUI_A11Y_ELEMENT_SPINBOX) {
        rmgui_spinbox_t *s = b->element;
        int direction = action->kind == RMGUI_A11Y_ACTION_INCREMENT ? 1 :
            action->kind == RMGUI_A11Y_ACTION_DECREMENT ? -1 : 0;
        if (!direction && action->kind != RMGUI_A11Y_ACTION_SET_VALUE) return 1;
        if (!direction && (action->value < INT32_MIN || action->value > INT32_MAX)) return -1;
        before = s->value;
        if (rmgui_spinbox_action(s, direction, direction ? 0 : (int32_t)action->value) != 0) return -1;
        after = s->value;
    } else if (b->kind == RMGUI_A11Y_ELEMENT_SPLITTER) {
        rmgui_splitter_t *s = b->element;
        before = s->sizes[b->item];
        int64_t value = action->kind == RMGUI_A11Y_ACTION_INCREMENT ? before + s->step :
            action->kind == RMGUI_A11Y_ACTION_DECREMENT ? before - s->step : action->value;
        if (action->kind != RMGUI_A11Y_ACTION_INCREMENT &&
            action->kind != RMGUI_A11Y_ACTION_DECREMENT && action->kind != RMGUI_A11Y_ACTION_SET_VALUE) return 1;
        if (value < 0) value = 0;
        if (value > INT_MAX || rmgui_splitter_set(s, b->item, (int)value) != 0) return -1;
        after = s->sizes[b->item];
    } else if (b->kind == RMGUI_A11Y_ELEMENT_MENUBAR) {
        if (action->kind != RMGUI_A11Y_ACTION_PRESS && action->kind != RMGUI_A11Y_ACTION_SHOW_MENU) return 1;
        if (rmgui_menubar_open(b->element, b->item) != 0) return -1;
        r.kind = RMGUI_INPUT_RESULT_OPEN; r.value = (int)b->item;
        r.consumed = r.repaint = 1; *out = r; return 0;
    } else if (b->kind == RMGUI_A11Y_ELEMENT_TOOLBAR) {
        rmgui_toolbar_t *s = b->element;
        rmgui_input_t in = {0};
        if (action->kind == RMGUI_A11Y_ACTION_SHOW_MENU) {
            if (s->visible == s->count) return 1;
            if (s->open) { r.consumed = 1; *out = r; return 0; }
            in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
            in.u.pointer.x = s->chevron.x; in.u.pointer.y = s->chevron.y;
        } else if (action->kind == RMGUI_A11Y_ACTION_PRESS) {
            if (b->item >= s->visible) return 1;
            in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
            in.u.pointer.x = s->rects[b->item].x; in.u.pointer.y = s->rects[b->item].y;
            r = rmgui_toolbar_input(s, (rmgui_rect_t){0}, NULL, &in);
            in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
        } else return 1;
        *out = rmgui_toolbar_input(s, (rmgui_rect_t){0}, NULL, &in); return 0;
    } else return 1;
    r.consumed = 1;
    r.repaint = (uint8_t)(before != after);
    r.kind = before == after ? RMGUI_INPUT_RESULT_NONE : RMGUI_INPUT_RESULT_CHANGE;
    r.value = after > INT_MAX ? INT_MAX : after < INT_MIN ? INT_MIN : (int)after;
    *out = r; return 0;
}

rmgui_input_result_t rmgui__a11y_control_focus(const rmgui_a11y_binding_t *b,
    const rmgui_input_t *in)
{
    rmgui_input_result_t r = {0};
    uint8_t *states = NULL;
    if (b->kind == RMGUI_A11Y_ELEMENT_TOOLBAR)
        return rmgui_toolbar_input(b->element, (rmgui_rect_t){0}, NULL, in);
    if (b->kind == RMGUI_A11Y_ELEMENT_MENUBAR)
        return rmgui_menubar_input(b->element, NULL, (rmgui_rect_t){0}, in);
    if (b->kind == RMGUI_A11Y_ELEMENT_SPLITTER)
        return rmgui_splitter_input(b->element, b->rect, in);
    if (b->kind == RMGUI_A11Y_ELEMENT_TOGGLE)
        states = &((rmgui_toggle_t *)b->element)->states;
    else if (b->kind == RMGUI_A11Y_ELEMENT_SPINBOX)
        states = &((rmgui_spinbox_t *)b->element)->field.states;
    if (states && (in->kind == RMGUI_INPUT_KIND_FOCUS_IN ||
        in->kind == RMGUI_INPUT_KIND_FOCUS_OUT)) {
        uint8_t before = *states;
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN) *states |= RMGUI_STYLE_STATE_FOCUSED;
        else *states &= (uint8_t)~RMGUI_STYLE_STATE_FOCUSED;
        r.repaint = (uint8_t)(before != *states);
        r.consumed = 1;
    }
    return r;
}
