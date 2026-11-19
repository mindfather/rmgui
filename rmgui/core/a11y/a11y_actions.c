/* Host intents dispatch only through public layout and element operations. */
#include "a11y.h"
#include "focus.h"
#include "a11y_models_internal.h"
#include "a11y_widgets_internal.h"
#include "a11y_controls_internal.h"

#include <limits.h>
#include <string.h>

static int binding_record(const rmgui_a11y_binding_t *b, rmgui_a11y_record_t *out)
{
    switch (b->kind) {
    case RMGUI_A11Y_ELEMENT_GENERIC:
    case RMGUI_A11Y_ELEMENT_SECTION:
        return rmgui_a11y_from_section(NULL, out);
    case RMGUI_A11Y_ELEMENT_BUTTON:
        return rmgui_a11y_from_button(b->element, NULL, out);
    case RMGUI_A11Y_ELEMENT_CHOICE:
        return rmgui_a11y_from_choice(b->element, b->item, NULL, out);
    case RMGUI_A11Y_ELEMENT_SLIDER:
        return rmgui_a11y_from_slider(b->element, NULL, out);
    case RMGUI_A11Y_ELEMENT_LIST_ROW:
        return rmgui_a11y_from_list_row(b->element, b->item, NULL, out);
    case RMGUI_A11Y_ELEMENT_DROPDOWN:
        return rmgui_a11y_from_dropdown(b->element, NULL, out);
    case RMGUI_A11Y_ELEMENT_TAB:
        return rmgui_a11y_from_tab(b->element, b->item, NULL, out);
    case RMGUI_A11Y_ELEMENT_FIELD:
        return rmgui_a11y_from_field(b->element, NULL, out);
    case RMGUI_A11Y_ELEMENT_PROGRESS:
        return rmgui_a11y_from_progress(b->element, NULL, out);
    case RMGUI_A11Y_ELEMENT_CONTEXT_MENU:
        return rmgui_a11y_from_context_menu(b->element, b->item, NULL, out);
    case RMGUI_A11Y_ELEMENT_WINDOW_FRAME:
        return rmgui_a11y_from_window_frame(b->element, NULL, out);
    case RMGUI_A11Y_ELEMENT_MODEL_LIST:
        return rmgui_a11y_from_list_view(b->element, b->item, NULL, out);
    case RMGUI_A11Y_ELEMENT_TREE:
        return rmgui_a11y_from_tree(b->element, b->item, NULL, out);
    case RMGUI_A11Y_ELEMENT_TABLE:
        return rmgui_a11y_from_table(b->element, b->item, RMGUI_MODEL_NO_ROW, NULL, out);
    case RMGUI_A11Y_ELEMENT_SPLITTER:
    case RMGUI_A11Y_ELEMENT_TOGGLE:
    case RMGUI_A11Y_ELEMENT_SPINBOX:
    case RMGUI_A11Y_ELEMENT_TOOLBAR:
    case RMGUI_A11Y_ELEMENT_MENUBAR:
        return rmgui__a11y_control_record(b, out);
    default:
        return rmgui__a11y_widget_record(b, out);
    }
}

static rmgui_input_result_t send(const rmgui_a11y_binding_t *b, const rmgui_input_t *in)
{
    switch (b->kind) {
    case RMGUI_A11Y_ELEMENT_BUTTON:
        return rmgui_button_input(b->element, b->rect, in);
    case RMGUI_A11Y_ELEMENT_CHOICE:
        return rmgui_choice_input(b->element, b->items, in);
    case RMGUI_A11Y_ELEMENT_SLIDER:
        return rmgui_slider_input(b->element, b->style, b->rect, in);
    case RMGUI_A11Y_ELEMENT_LIST_ROW:
        return rmgui_list_row_input(b->element, b->items, in);
    case RMGUI_A11Y_ELEMENT_DROPDOWN:
        return rmgui_dropdown_input(b->element, b->rect, b->items, in);
    case RMGUI_A11Y_ELEMENT_TAB:
        return rmgui_tab_input(b->element, b->items, in);
    case RMGUI_A11Y_ELEMENT_FIELD:
        return rmgui_field_input(b->element, b->field_layout, b->rect, in);
    case RMGUI_A11Y_ELEMENT_CONTEXT_MENU:
        return rmgui_context_menu_input(b->element, b->style, b->rect, in);
    case RMGUI_A11Y_ELEMENT_WINDOW_FRAME:
        return rmgui_window_frame_input(b->element, b->window, in);
    case RMGUI_A11Y_ELEMENT_SPLITTER:
    case RMGUI_A11Y_ELEMENT_TOGGLE:
    case RMGUI_A11Y_ELEMENT_SPINBOX:
    case RMGUI_A11Y_ELEMENT_TOOLBAR:
    case RMGUI_A11Y_ELEMENT_MENUBAR:
        return rmgui__a11y_control_focus(b, in);
    default:
        return rmgui__a11y_widget_focus(b, in);
    }
}

static int focus_ready(const rmgui_a11y_binding_t *b)
{
    rmgui_a11y_record_t value;
    rmgui_a11y_text_range_t range;
    if (binding_record(b, &value) != 0) return -1;
    switch (b->kind) {
    case RMGUI_A11Y_ELEMENT_CHOICE:
    case RMGUI_A11Y_ELEMENT_LIST_ROW:
    case RMGUI_A11Y_ELEMENT_TAB:
        return b->items != NULL ? 0 : -1;
    case RMGUI_A11Y_ELEMENT_SLIDER:
    case RMGUI_A11Y_ELEMENT_CONTEXT_MENU:
        return b->style != NULL ? 0 : -1;
    case RMGUI_A11Y_ELEMENT_WINDOW_FRAME:
        return b->window != NULL ? 0 : -1;
    case RMGUI_A11Y_ELEMENT_FIELD:
        if (b->field_metrics == NULL || b->field_layout == NULL ||
            b->field_metrics->font != b->field_layout->metrics.font ||
            b->field_metrics->font_px != b->field_layout->metrics.font_px ||
            b->field_metrics->line_height != b->field_layout->metrics.line_height ||
            b->field_metrics->min_rows != b->field_layout->metrics.min_rows ||
            b->field_metrics->scale_percent != b->field_layout->metrics.scale_percent ||
            b->field_metrics->max_rows != b->field_layout->metrics.max_rows ||
            b->field_metrics->style != b->field_layout->metrics.style) return -1;
        return rmgui_a11y_text_range(b->element, b->field_layout, &range);
    default:
        return 0;
    }
}

static int perform_focus(rmgui_layout_t *layout, const rmgui_a11y_binding_t *bindings,
                         size_t count, const rmgui_a11y_binding_t *b,
                         rmgui_input_result_t *out)
{
    const rmgui_a11y_binding_t *previous = NULL;
    const rmgui_layout_snapshot_node_t *node;
    rmgui_input_t in = {0};
    rmgui_input_result_t result = {0}, old = {0};
    size_t index, before, i;
    if (layout == NULL || rmgui_layout_find(layout, b->id, &index) != 0 ||
        focus_ready(b) != 0) return -1;
    if ((b->kind == RMGUI_A11Y_ELEMENT_CHOICE &&
         ((const rmgui_choice_t *)b->element)->focus != b->item) ||
        (b->kind == RMGUI_A11Y_ELEMENT_LIST_ROW &&
         ((const rmgui_list_row_t *)b->element)->focus != b->item) ||
        (b->kind == RMGUI_A11Y_ELEMENT_TAB &&
         ((const rmgui_tab_t *)b->element)->selected != b->item))
        return 1;
    if (rmgui_focus_node(layout, &before) == 0 && before != index) {
        node = rmgui_layout_snapshot_node(layout, before);
        if (node == NULL) return -1;
        for (i = 0; i < count; ++i)
            if (bindings[i].id == node->id) previous = &bindings[i];
        if (previous != NULL && focus_ready(previous) != 0) return -1;
    }
    if (rmgui_focus_set(layout, index) != 0) return -1;
    if (previous != NULL) {
        in.kind = RMGUI_INPUT_KIND_FOCUS_OUT;
        old = send(previous, &in);
    }
    in.kind = RMGUI_INPUT_KIND_FOCUS_IN;
    result = send(b, &in);
    result.consumed = 1;
    result.repaint = (unsigned char)(result.repaint || old.repaint);
    *out = result;
    return 0;
}

static int contains(rmgui_rect_t rect, int x, int y)
{
    return rect.w > 0 && rect.h > 0 && x >= rect.x && y >= rect.y &&
        (int64_t)x < (int64_t)rect.x + rect.w &&
        (int64_t)y < (int64_t)rect.y + rect.h;
}

/* A synthetic click must resolve to the requested item, not an earlier overlap. */
static int press_point(const rmgui_a11y_binding_t *b, rmgui_input_t *in)
{
    rmgui_rect_t rect;
    const rmgui_rect_t *items = b->items;
    size_t index = b->item, count = 0, i;
    if (items == NULL && b->kind != RMGUI_A11Y_ELEMENT_CONTEXT_MENU) return -1;
    switch (b->kind) {
    case RMGUI_A11Y_ELEMENT_CHOICE:
        count = ((const rmgui_choice_t *)b->element)->count;
        break;
    case RMGUI_A11Y_ELEMENT_LIST_ROW:
        count = ((const rmgui_list_row_t *)b->element)->count;
        break;
    case RMGUI_A11Y_ELEMENT_TAB: {
        const rmgui_tab_t *self = b->element;
        if (index < self->first_visible) return -1;
        index -= self->first_visible;
        count = self->visible_count;
        break;
    }
    case RMGUI_A11Y_ELEMENT_CONTEXT_MENU: {
        rmgui_size_t size;
        if (b->style == NULL || b->style->border_width < 0 ||
            b->style->padding_y < 0 || b->style->separator_gap < 0 ||
            b->style->item_height <= 0 ||
            2 * (int64_t)b->style->border_width >= b->rect.w ||
            (int64_t)b->rect.x + b->rect.w > INT_MAX ||
            (int64_t)b->rect.y + b->rect.h > INT_MAX) return -1;
        size = rmgui_context_menu_measure(b->element, b->style);
        if (size.h <= 0 || size.h > b->rect.h) return -1;
        rect = rmgui_context_menu_action_rect(b->element, b->style, b->rect, b->item);
        if (rect.w <= 0 || rect.h <= 0) return -1;
        in->u.pointer.x = rect.x;
        in->u.pointer.y = rect.y;
        return contains(b->rect, rect.x, rect.y) ? 0 : -1;
    }
    default:
        return -1;
    }
    if (index >= count || items[index].w <= 0 || items[index].h <= 0) return -1;
    rect = items[index];
    for (i = 0; i < index; ++i)
        if (contains(items[i], rect.x, rect.y)) return -1;
    in->u.pointer.x = rect.x;
    in->u.pointer.y = rect.y;
    return 0;
}

static int perform_press(const rmgui_a11y_binding_t *b, rmgui_input_result_t *out)
{
    rmgui_input_t in = {0};
    rmgui_input_result_t first, result;
    switch (b->kind) {
    case RMGUI_A11Y_ELEMENT_BUTTON:
    case RMGUI_A11Y_ELEMENT_DROPDOWN:
        in.kind = RMGUI_INPUT_KIND_KEY;
        in.u.key.key = RMGUI_INPUT_KEY_ENTER;
        *out = send(b, &in);
        return 0;
    case RMGUI_A11Y_ELEMENT_WINDOW_FRAME:
        if (b->window == NULL || b->item < RMGUI_WINDOW_FRAME_CONTROL_CLOSE ||
            b->item > RMGUI_WINDOW_FRAME_CONTROL_RESTORE ||
            (b->window->flags & ~RMGUI_WINDOW_FRAME_FLAGS_ALL) != 0 ||
            b->window->maximized > 1) return -1;
        result = rmgui_window_frame_activate(b->element, b->window,
                       (rmgui_window_frame_control_t)b->item);
        if (result.kind == RMGUI_INPUT_RESULT_NONE) return 1;
        *out = result;
        return 0;
    case RMGUI_A11Y_ELEMENT_CHOICE:
    case RMGUI_A11Y_ELEMENT_LIST_ROW:
    case RMGUI_A11Y_ELEMENT_TAB:
    case RMGUI_A11Y_ELEMENT_CONTEXT_MENU:
        if (press_point(b, &in) != 0) return -1;
        in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
        first = send(b, &in);
        in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
        result = send(b, &in);
        result.repaint = (unsigned char)(result.repaint || first.repaint);
        *out = result;
        return 0;
    default:
        return 1;
    }
}

/* Reinitializing a local value deliberately retains live capture and state. */
static int slider_value(rmgui_slider_t *self, int64_t value, rmgui_input_result_t *out)
{
    rmgui_slider_t next;
    rmgui_input_result_t result = {0};
    if (value < self->minimum || value > self->maximum ||
        rmgui_slider_init(&next, self->minimum, self->maximum, value) != 0) return -1;
    result.consumed = 1;
    result.captured = self->capture;
    if (self->value != next.value) {
        result.kind = RMGUI_INPUT_RESULT_CHANGE;
        result.value = next.value;
        result.repaint = 1;
    }
    next.states = self->states;
    next.capture = self->capture;
    *self = next;
    *out = result;
    return 0;
}

static int perform_value(const rmgui_a11y_binding_t *b, const rmgui_a11y_action_t *action,
                         rmgui_input_result_t *out)
{
    rmgui_input_result_t result = {0};
    int64_t value = action->value;
    int direction = action->kind == RMGUI_A11Y_ACTION_INCREMENT ? 1 : -1;
    if (b->kind == RMGUI_A11Y_ELEMENT_SLIDER) {
        rmgui_slider_t *self = b->element;
        if (action->kind != RMGUI_A11Y_ACTION_SET_VALUE) {
            if (direction > 0) value = self->value < self->maximum ? self->value + 1 : self->maximum;
            else value = self->value > self->minimum ? self->value - 1 : self->minimum;
        }
        return slider_value(self, value, out);
    }
    if (b->kind == RMGUI_A11Y_ELEMENT_PROGRESS) {
        rmgui_progress_t *self = b->element;
        uint32_t before = self->value;
        if (action->kind != RMGUI_A11Y_ACTION_SET_VALUE) {
            value = (int64_t)self->value + direction;
            if (value < 0) value = 0;
            if (value > self->maximum) value = self->maximum;
        }
        if (value < 0 || value > UINT32_MAX ||
            rmgui_progress_set_value(self, (uint32_t)value) != 0) return -1;
        result.kind = before != self->value ? RMGUI_INPUT_RESULT_CHANGE : RMGUI_INPUT_RESULT_NONE;
        /* Progress values may exceed the input result's signed int domain. */
        result.value = self->value <= INT_MAX ? (int)self->value : INT_MAX;
        result.repaint = (unsigned char)(before != self->value);
    } else if (b->kind == RMGUI_A11Y_ELEMENT_FIELD &&
               action->kind == RMGUI_A11Y_ACTION_SET_VALUE) {
        rmgui_field_t *self = b->element;
        int changed = action->length != self->length ||
            (action->text != NULL && action->length != 0 &&
             memcmp(action->text, self->text, action->length) != 0);
        if (rmgui_field_adopt(self, action->text, action->length) != 0) return -1;
        result.kind = changed ? RMGUI_INPUT_RESULT_CHANGE : RMGUI_INPUT_RESULT_NONE;
        result.repaint = (unsigned char)changed;
    } else return 1;
    result.consumed = 1;
    *out = result;
    return 0;
}

static int clamp_offset(int64_t value, int maximum)
{
    return value < 0 ? 0 : value > maximum ? maximum : (int)value;
}

static int reveal_offset(int offset, int64_t start, int extent, int viewport, int maximum)
{
    int64_t delta = 0;
    if (start < offset) delta = start - offset;
    else if (start + extent > (int64_t)offset + viewport)
        delta = start + extent - offset - viewport;
    return clamp_offset((int64_t)offset + delta, maximum);
}

static int perform_scroll(rmgui_layout_t *layout, const rmgui_a11y_binding_t *b,
                          rmgui_input_result_t *out)
{
    const rmgui_layout_snapshot_node_t *target, *ancestor, *content;
    rmgui_layout_node_t declaration;
    rmgui_layout_links_t links, children;
    rmgui_scroll_t *scroll;
    rmgui_input_result_t result = {0};
    size_t index, remaining;
    int x, y, changed;
    if (layout == NULL || rmgui_layout_find(layout, b->id, &index) != 0) return -1;
    target = rmgui_layout_snapshot_node(layout, index);
    if (target == NULL || target->id != b->id || target->rect.w <= 0 ||
        target->rect.h <= 0) return -1;
    remaining = layout->node_count;
    links = rmgui_layout_links(layout, index);
    while (links.parent >= 0 && remaining-- > 0) {
        index = (size_t)links.parent;
        if (rmgui_layout_node_get(layout, index, &declaration) != 0) return -1;
        if (declaration.scroll != 0) {
            ancestor = rmgui_layout_snapshot_node(layout, index);
            scroll = rmgui_layout_scroll_state(layout, declaration.scroll);
            children = rmgui_layout_links(layout, index);
            if (children.first_child < 0) return -1;
            content = rmgui_layout_snapshot_node(layout, (size_t)children.first_child);
            if (ancestor == NULL || ancestor->id != declaration.id || content == NULL ||
                scroll == NULL ||
                (unsigned)scroll->axes > RMGUI_SCROLL_AXES_BOTH ||
                scroll->viewport_w < 0 || scroll->viewport_h < 0 ||
                scroll->content_w < 0 || scroll->content_h < 0) return -1;
            if (scroll->states & RMGUI_STYLE_STATE_DISABLED) {
                result.kind = RMGUI_INPUT_RESULT_REFUSED;
                result.consumed = 1;
                *out = result;
                return 0;
            }
            x = reveal_offset(scroll->offset_x, (int64_t)target->rect.x - content->rect.x,
                    target->rect.w, scroll->viewport_w,
                    rmgui_scroll_max_offset(scroll, RMGUI_SCROLL_AXES_X));
            y = reveal_offset(scroll->offset_y, (int64_t)target->rect.y - content->rect.y,
                    target->rect.h, scroll->viewport_h,
                    rmgui_scroll_max_offset(scroll, RMGUI_SCROLL_AXES_Y));
            changed = rmgui_scroll_set_offset(scroll, RMGUI_SCROLL_AXES_X, x);
            changed |= rmgui_scroll_set_offset(scroll, RMGUI_SCROLL_AXES_Y, y);
            result.kind = changed ? RMGUI_INPUT_RESULT_CHANGE : RMGUI_INPUT_RESULT_NONE;
            result.consumed = 1;
            result.repaint = (unsigned char)changed;
            *out = result;
            return 0;
        }
        links = rmgui_layout_links(layout, index);
    }
    return links.parent >= 0 ? -1 : 1;
}

int rmgui_a11y_perform(rmgui_layout_t *layout, const rmgui_a11y_binding_t *bindings,
                       size_t count, uint64_t id, const rmgui_a11y_action_t *action,
                       rmgui_input_result_t *out)
{
    const rmgui_a11y_binding_t *binding = NULL;
    const rmgui_layout_snapshot_node_t *node;
    rmgui_a11y_record_t value;
    rmgui_input_result_t result = {0};
    rmgui_input_t in = {0};
    size_t i, index;
    if (bindings == NULL || action == NULL || out == NULL || id == 0 ||
        (unsigned)action->kind > RMGUI_A11Y_ACTION_ACTIVATE) return -1;
    for (i = 0; i < count; ++i) {
        if (bindings[i].id == 0 ||
            (unsigned)bindings[i].kind > RMGUI_A11Y_ELEMENT_MENUBAR) return -1;
        if (bindings[i].id == id) {
            if (binding != NULL) return -1;
            binding = &bindings[i];
        }
    }
    if (binding == NULL || binding_record(binding, &value) != 0) return -1;
    if ((action->kind == RMGUI_A11Y_ACTION_FOCUS ||
         action->kind == RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW) && layout == NULL &&
        binding->kind != RMGUI_A11Y_ELEMENT_MODEL_LIST &&
        binding->kind != RMGUI_A11Y_ELEMENT_TREE &&
        binding->kind != RMGUI_A11Y_ELEMENT_TABLE) return -1;
    if (layout != NULL && rmgui_layout_find(layout, id, &index) == 0) {
        node = rmgui_layout_snapshot_node(layout, index);
        if (node != NULL && node->id == id && node->a11y != NULL)
            value.states |= node->a11y->states & RMGUI_A11Y_STATE_DISABLED;
    }
    if (value.states & RMGUI_A11Y_STATE_DISABLED) {
        result.kind = RMGUI_INPUT_RESULT_REFUSED;
        result.consumed = 1;
        *out = result;
        return 0;
    }
    if (binding->kind == RMGUI_A11Y_ELEMENT_MODEL_LIST ||
        binding->kind == RMGUI_A11Y_ELEMENT_TREE ||
        binding->kind == RMGUI_A11Y_ELEMENT_TABLE)
        return rmgui__a11y_model_action(binding, action, out);
    if (binding->kind >= RMGUI_A11Y_ELEMENT_SPLITTER &&
        action->kind != RMGUI_A11Y_ACTION_FOCUS &&
        action->kind != RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW)
        return rmgui__a11y_control_action(binding, action, out);
    if (binding->kind >= RMGUI_A11Y_ELEMENT_COMBO &&
        binding->kind <= RMGUI_A11Y_ELEMENT_RICHTEXT &&
        action->kind != RMGUI_A11Y_ACTION_FOCUS &&
        action->kind != RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW)
        return rmgui__a11y_widget_action(binding, action, out);
    switch (action->kind) {
    case RMGUI_A11Y_ACTION_FOCUS:
        return perform_focus(layout, bindings, count, binding, out);
    case RMGUI_A11Y_ACTION_PRESS:
        return perform_press(binding, out);
    case RMGUI_A11Y_ACTION_INCREMENT:
    case RMGUI_A11Y_ACTION_DECREMENT:
    case RMGUI_A11Y_ACTION_SET_VALUE:
        return perform_value(binding, action, out);
    case RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW:
        return perform_scroll(layout, binding, out);
    case RMGUI_A11Y_ACTION_SHOW_MENU:
        if (binding->kind != RMGUI_A11Y_ELEMENT_DROPDOWN) return 1;
        if (((rmgui_dropdown_t *)binding->element)->open) {
            result.consumed = 1;
            *out = result;
        } else {
            in.kind = RMGUI_INPUT_KIND_KEY;
            in.u.key.key = RMGUI_INPUT_KEY_ENTER;
            *out = send(binding, &in);
        }
        return 0;
    case RMGUI_A11Y_ACTION_EXPAND:
    case RMGUI_A11Y_ACTION_COLLAPSE:
    case RMGUI_A11Y_ACTION_SELECT:
    case RMGUI_A11Y_ACTION_ACTIVATE:
        return 1;
    default:
        return -1;
    }
}
