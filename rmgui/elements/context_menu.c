/* context_menu.c — context menu geometry, painter and input. */
#include "context_menu.h"

#include <limits.h>
#include <string.h>

#include "paint.h"
#include "paint_internal.h"
#include "skin.h"
#include "skin_internal.h"
#include "ui_internal.h"


static int contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x < (int64_t)r.x + r.w &&
           (int64_t)y < (int64_t)r.y + r.h;
}

static rmgui_input_result_t result(rmgui_input_result_kind_t kind, int value,
                                   int consumed)
{
    rmgui_input_result_t r = {0};
    r.kind = kind;
    r.value = value;
    r.consumed = (unsigned char)consumed;
    r.captured = 0;
    r.repaint = 0;
    return r;
}

static int action_is_enabled(const rmgui_context_menu_t *self, size_t action)
{
    return action < self->count && !self->items[action].disabled;
}

static void reset(rmgui_context_menu_t *self)
{
    self->hover = self->pressed = self->focus = RMGUI_CONTEXT_MENU_NONE;
}

int rmgui_context_menu_init(rmgui_context_menu_t *self,
                            const rmgui_context_menu_item_t *items, size_t count)
{
    rmgui_context_menu_t value = {0};
    size_t i;
    if (self == NULL || count > INT_MAX || (count != 0 && items == NULL))
        return -1;
    for (i = 0; i < count; ++i)
        if (items[i].label == NULL || items[i].disabled > 1 ||
            items[i].separator_before > 1)
            return -1;
    value.items = items;
    value.count = count;
    reset(&value);
    *self = value;
    return 0;
}

const char *rmgui_context_menu_action_label(rmgui_context_menu_action_t action)
{
    static const char *const LABELS[RMGUI_CONTEXT_MENU_ACTION_COUNT] = {
        "Cut", "Copy", "Paste", "Select all"
    };
    return action >= RMGUI_CONTEXT_MENU_ACTION_CUT &&
                   action < RMGUI_CONTEXT_MENU_ACTION_COUNT
               ? LABELS[action] : "";
}

rmgui_size_t rmgui_context_menu_measure(const rmgui_context_menu_t *self,
                                       const rmgui_style_resolved_t *rs)
{
    rmgui_size_t size = {0, 0};
    int64_t w, h;
    size_t i;
    if (self == NULL || rs == NULL)
        return size;
    w = (int64_t)rs->min_width + 2 * ((int64_t)rs->border_width + rs->padding_x);
    h = 2 * ((int64_t)rs->border_width + rs->padding_y) +
        (int64_t)self->count * rs->item_height;
    for (i = 0; i < self->count; ++i)
        if (self->items[i].separator_before)
            h += rs->separator_gap;
    if (w < 0 || w > INT_MAX || h < 0 || h > INT_MAX)
        return size;
    size.w = (int)w;
    size.h = (int)h;
    return size;
}

static rmgui_rect_t row_at(const rmgui_style_resolved_t *rs,
                            rmgui_rect_t menu, int64_t offset)
{
    rmgui_rect_t row = {menu.x, menu.y, 0, 0};
    int64_t x = (int64_t)menu.x + rs->border_width;
    int64_t y = (int64_t)menu.y + rs->border_width + rs->padding_y + offset;
    int64_t w = (int64_t)menu.w - 2 * (int64_t)rs->border_width;
    if (x < INT_MIN || x > INT_MAX || y < INT_MIN || y > INT_MAX || w > INT_MAX)
        return row;
    row.x = (int)x;
    row.y = (int)y;
    row.w = w < 0 ? 0 : (int)w;
    row.h = rs->item_height < 0 ? 0 : rs->item_height;
    return row;
}

rmgui_rect_t rmgui_context_menu_action_rect(const rmgui_context_menu_t *self,
                                            const rmgui_style_resolved_t *rs,
                                            rmgui_rect_t menu, size_t index)
{
    rmgui_rect_t empty = {menu.x, menu.y, 0, 0};
    int64_t offset;
    size_t i;
    if (self == NULL || rs == NULL || index >= self->count)
        return empty;
    offset = (int64_t)index * rs->item_height;
    for (i = 0; i <= index; ++i)
        if (self->items[i].separator_before)
            offset += rs->separator_gap;
    return row_at(rs, menu, offset);
}

rmgui_style_states_t rmgui_context_menu_states(const rmgui_context_menu_t *self,
                                               size_t index)
{
    rmgui_style_states_t states = RMGUI_STYLE_STATE_NORMAL;
    if (self == NULL || index >= self->count)
        return states;
    if (self->hover == index) {
        states |= RMGUI_STYLE_STATE_HOVER;
        if (self->pressed == index)
            states |= RMGUI_STYLE_STATE_PRESSED;
    }
    if (self->focus == index)
        states |= RMGUI_STYLE_STATE_FOCUSED;
    if (!action_is_enabled(self, index) ||
        (self->states & RMGUI_STYLE_STATE_DISABLED))
        states |= RMGUI_STYLE_STATE_DISABLED;
    return states;
}

static void paint_action(rmgui_target_t *fb, rmgui_font_t *font,
                         const rmgui_style_resolved_t *item,
                         rmgui_rect_t row, rmgui_rect_t bound,
                         const char *label)
{
    rmgui_color_t ink = item->text;
    if (rmgui_skin_paint_to(fb, item, RMGUI_SKIN_TARGET_LIST_ROW,
                            RMGUI_SKIN_PART_MENU_ITEM, item->states, row, bound,
                            item->skin_origin_x, item->skin_origin_y)) {
        ink = rmgui__skin_label_ink(item, RMGUI_SKIN_TARGET_LIST_ROW,
                                    RMGUI_SKIN_PART_MENU_ITEM, item->states);
    } else if (!rmgui_skin_paint_to(fb, item, RMGUI_SKIN_TARGET_LIST_ROW,
                          RMGUI_SKIN_PART_FACE, item->states, row, bound,
                          item->skin_origin_x, item->skin_origin_y)) {
        rmgui__paint_rule_to(fb, row.x, row.y, row.w, row.h, bound, item->item_background);
        if ((item->states & RMGUI_STYLE_STATE_FOCUSED) != 0) {
            rmgui__paint_rule_to(fb, row.x, row.y, row.w, 1, bound, item->item_border_focused);
            rmgui__paint_rule_to(fb, row.x, row.y + row.h - 1, row.w, 1, bound,
                              item->item_border_focused);
            rmgui__paint_rule_to(fb, row.x, row.y, 1, row.h, bound, item->item_border_focused);
            rmgui__paint_rule_to(fb, row.x + row.w - 1, row.y, 1, row.h, bound,
                              item->item_border_focused);
        }
    }
    rmgui_paint_text_to(fb, font, row, bound, row.x + item->padding_x,
                     row.y + (row.h - item->line_height) / 2, label,
                     strlen(label), item->font_px, ink);
}

/* The low-level path supplies row styles; the typed path resolves them in place. */
static int menu_paint(rmgui_target_t *fb, rmgui_font_t *font,
    const rmgui_context_menu_t *self, const rmgui_style_resolved_t *rs,
    const rmgui_style_resolved_t *actions, const rmgui_ui_t *ui,
    rmgui_rect_t rect, rmgui_rect_t clip)
{
    rmgui_rect_t bound;
    int border;
    size_t action;
    int64_t offset = 0;

    if (fb == NULL || self == NULL || rs == NULL ||
        (self->count != 0 && actions == NULL && ui == NULL))
        return -1;
    bound = rmgui_rect_intersect(rect, clip);
    if (bound.w <= 0 || bound.h <= 0)
        return 0;
    border = rs->border_width;
    if (!rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_CONTEXT_MENU,
                          RMGUI_SKIN_PART_FACE, rs->states, rect, bound,
                          rs->skin_origin_x, rs->skin_origin_y)) {
        rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, rect.h, bound, rs->background);
        if (border > 0) {
            rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, border, bound, rs->border);
            rmgui__paint_rule_to(fb, rect.x, rect.y + rect.h - border, rect.w, border,
                              bound, rs->border);
            rmgui__paint_rule_to(fb, rect.x, rect.y, border, rect.h, bound, rs->border);
            rmgui__paint_rule_to(fb, rect.x + rect.w - border, rect.y, border, rect.h,
                              bound, rs->border);
        }
    }
    /* Separators precede row painting, as in the original edit menu. */
    for (action = 0; action < self->count; ++action) {
        if (self->items[action].separator_before) {
            offset += rs->separator_gap;
            if (rs->separator_gap > 0) {
                rmgui_rect_t row = row_at(rs, rect, offset);
                rmgui_rect_t separator = {row.x,
                    row.y - (rs->separator_gap + 1) / 2, row.w, 1};
                if (!rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_PANEL,
                    RMGUI_SKIN_PART_FACE, rs->states, separator, bound,
                    rs->skin_origin_x, rs->skin_origin_y))
                    rmgui__paint_rule_to(fb, separator.x, separator.y,
                        separator.w, 1, bound, rs->separator);
            }
        }
        offset += rs->item_height;
    }
    offset = 0;
    for (action = 0; action < self->count; ++action) {
        rmgui_style_resolved_t resolved;
        const rmgui_style_resolved_t *item;
        if (self->items[action].separator_before)
            offset += rs->separator_gap;
        if (actions != NULL) {
            item = &actions[action];
        } else {
            rmgui_style_states_t states = rmgui_context_menu_states(self, action);
            item = rs;
            if (states != rs->states) {
                if (rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CONTEXT_MENU, states, &resolved) != 0)
                    return -1;
                item = &resolved;
            }
        }
        paint_action(fb, font, item, row_at(rs, rect, offset),
                     bound, self->items[action].label);
        offset += rs->item_height;
    }
    return 0;
}

void rmgui_context_menu_paint_to(
    rmgui_target_t *fb, rmgui_font_t *font, const rmgui_context_menu_t *self,
    const rmgui_style_resolved_t *rs, const rmgui_style_resolved_t *actions,
    rmgui_rect_t rect, rmgui_rect_t clip)
{
    (void)menu_paint(fb, font, self, rs, actions, NULL, rect, clip);
}

void rmgui_context_menu_paint(
    rmgui_fb_t *fb, rmgui_font_t *font, const rmgui_context_menu_t *self,
    const rmgui_style_resolved_t *rs, const rmgui_style_resolved_t *actions,
    rmgui_rect_t rect, rmgui_rect_t clip)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_context_menu_paint_to(&target, font, self, rs, actions, rect, clip);
}

/* Action row under (x, y), or RMGUI_CONTEXT_MENU_NONE. */
static size_t action_at(const rmgui_context_menu_t *self,
                         const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                         int x, int y)
{
    size_t action;
    int64_t offset = 0;
    for (action = 0; action < self->count; ++action) {
        if (self->items[action].separator_before)
            offset += rs->separator_gap;
        if (contains(row_at(rs, rect, offset), x, y))
            return action;
        offset += rs->item_height;
    }
    return RMGUI_CONTEXT_MENU_NONE;
}

/* Next enabled index, wrapping; NONE when the menu has no enabled items. */
static size_t step_focus(const rmgui_context_menu_t *self, int down)
{
    size_t action = self->focus, step;
    if (self->count == 0)
        return RMGUI_CONTEXT_MENU_NONE;
    if (action >= self->count)
        action = down ? self->count - 1 : 0;
    for (step = 0; step < self->count; ++step) {
        action = down ? (action + 1) % self->count
                      : (action + self->count - 1) % self->count;
        if (action_is_enabled(self, action))
            return action;
    }
    return RMGUI_CONTEXT_MENU_NONE;
}

static rmgui_input_result_t finish(rmgui_context_menu_t *self,
                                   rmgui_input_result_kind_t kind, int value,
                                   int consumed)
{
    reset(self);
    return result(kind, value, consumed);
}

static rmgui_input_result_t pointer(rmgui_context_menu_t *self,
                                    const rmgui_style_resolved_t *rs,
                                    rmgui_rect_t rect, const rmgui_input_t *in)
{
    int x = in->u.pointer.x;
    int y = in->u.pointer.y;
    int inside = contains(rect, x, y);
    size_t pressed = self->pressed;

    self->hover = inside ? action_at(self, rs, rect, x, y) : RMGUI_CONTEXT_MENU_NONE;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        if (!inside)
            return finish(self, RMGUI_INPUT_RESULT_CANCEL, 0, 0);
        if (self->hover == RMGUI_CONTEXT_MENU_NONE)
            return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
        if (!action_is_enabled(self, self->hover))
            return result(RMGUI_INPUT_RESULT_REFUSED, 0, 1);
        self->pressed = self->hover;
        return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        if (pressed == RMGUI_CONTEXT_MENU_NONE)
            return result(RMGUI_INPUT_RESULT_NONE, 0, inside);
        self->pressed = RMGUI_CONTEXT_MENU_NONE;
        if (self->hover != pressed || !action_is_enabled(self, pressed))
            return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
        return finish(self, RMGUI_INPUT_RESULT_ACTION, self->items[pressed].command, 1);
    default:
        return result(RMGUI_INPUT_RESULT_NONE, 0,
                      inside || pressed != RMGUI_CONTEXT_MENU_NONE);
    }
}

static rmgui_input_result_t key(rmgui_context_menu_t *self,
                                rmgui_input_key_t key)
{
    switch (key) {
    case RMGUI_INPUT_KEY_ESCAPE:
        return finish(self, RMGUI_INPUT_RESULT_CANCEL, 0, 1);
    case RMGUI_INPUT_KEY_ENTER:
    case RMGUI_INPUT_KEY_SPACE:
        if (self->focus == RMGUI_CONTEXT_MENU_NONE ||
            !action_is_enabled(self, self->focus))
            return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
        return finish(self, RMGUI_INPUT_RESULT_ACTION,
                      self->items[self->focus].command, 1);
    case RMGUI_INPUT_KEY_UP:
    case RMGUI_INPUT_KEY_DOWN:
        self->focus = step_focus(self, key == RMGUI_INPUT_KEY_DOWN);
        return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
    case RMGUI_INPUT_KEY_HOME:
    case RMGUI_INPUT_KEY_END:
        self->focus = RMGUI_CONTEXT_MENU_NONE;
        self->focus = step_focus(self, key == RMGUI_INPUT_KEY_HOME);
        return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
    default:
        return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    }
}

static rmgui_input_result_t focus(rmgui_context_menu_t *self, int focused)
{
    if (focused)
        self->states |= RMGUI_STYLE_STATE_FOCUSED;
    else
        self->states &= (uint8_t)~RMGUI_STYLE_STATE_FOCUSED;
    return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
}

static rmgui_input_result_t disabled_input(rmgui_context_menu_t *self,
                                           const rmgui_style_resolved_t *rs,
                                           rmgui_rect_t rect,
                                           const rmgui_input_t *in)
{
    self->pressed = RMGUI_CONTEXT_MENU_NONE;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        self->hover = contains(rect, in->u.pointer.x, in->u.pointer.y)
                          ? action_at(self, rs, rect, in->u.pointer.x,
                                      in->u.pointer.y)
                          : RMGUI_CONTEXT_MENU_NONE;
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
            if (!contains(rect, in->u.pointer.x, in->u.pointer.y))
                return finish(self, RMGUI_INPUT_RESULT_CANCEL, 0, 0);
            return result(RMGUI_INPUT_RESULT_REFUSED, 0, 1);
        }
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        self->hover = RMGUI_CONTEXT_MENU_NONE;
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        return focus(self, in->kind == RMGUI_INPUT_KIND_FOCUS_IN);
    default:
        break;
    }
    return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
}

rmgui_input_result_t rmgui_context_menu_input(rmgui_context_menu_t *self,
                                              const rmgui_style_resolved_t *rs,
                                              rmgui_rect_t rect,
                                              const rmgui_input_t *in)
{
    rmgui_input_result_t r = result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    rmgui_context_menu_t before;

    if (self == NULL || rs == NULL || in == NULL)
        return r;
    before = *self;
    if (self->states & RMGUI_STYLE_STATE_DISABLED) {
        r = disabled_input(self, rs, rect, in);
    } else {
        switch (in->kind) {
        case RMGUI_INPUT_KIND_POINTER_MOVE:
        case RMGUI_INPUT_KIND_POINTER_PRESS:
        case RMGUI_INPUT_KIND_POINTER_RELEASE:
            r = pointer(self, rs, rect, in);
            break;
        case RMGUI_INPUT_KIND_POINTER_LEAVE:
            self->hover = self->pressed = RMGUI_CONTEXT_MENU_NONE;
            break;
        case RMGUI_INPUT_KIND_KEY:
            r = key(self, in->u.key.key);
            break;
        case RMGUI_INPUT_KIND_FOCUS_IN:
        case RMGUI_INPUT_KIND_FOCUS_OUT:
            r = focus(self, in->kind == RMGUI_INPUT_KIND_FOCUS_IN);
            break;
        case RMGUI_INPUT_KIND_WHEEL:
        case RMGUI_INPUT_KIND_TEXT:
            break;
        default:
            break;
        }
    }
    r.captured = self->pressed != RMGUI_CONTEXT_MENU_NONE;
    r.repaint = self->hover != before.hover || self->pressed != before.pressed ||
                self->focus != before.focus || self->states != before.states;
    return r;
}

static int menu_valid(const rmgui_context_menu_t *menu)
{
    return menu != NULL && menu->count <= INT_MAX &&
           (menu->count == 0 || menu->items != NULL);
}

rmgui_input_result_t rmgui_context_menu_event(const rmgui_ui_t *ui,
    rmgui_context_menu_t *menu, rmgui_rect_t box, const rmgui_input_t *event)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || !menu_valid(menu) || event == NULL ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CONTEXT_MENU, menu->states, &style) != 0)
        return (rmgui_input_result_t){.kind = RMGUI_INPUT_RESULT_REFUSED};
    return rmgui_context_menu_input(menu, &style, box, event);
}

int rmgui_context_menu_prepare(const rmgui_ui_t *ui, const rmgui_context_menu_t *menu)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !menu_valid(menu))
        return -1;
    if (ui->target->kind == RMGUI_TARGET_CPU || ui->font == NULL || menu->count == 0)
        return 0;
    /* Row state does not change the font size. */
    if (rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CONTEXT_MENU, menu->states, &style) != 0)
        return -1;
    for (size_t i = 0; i < menu->count; ++i) {
        const char *label = menu->items[i].label;
        if (rmgui__ui_prepare_text(ui, label, strlen(label), style.font_px) != 0)
            return -1;
    }
    return 0;
}

int rmgui_context_menu_draw(const rmgui_ui_t *ui, const rmgui_context_menu_t *menu,
                            rmgui_rect_t box)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || !menu_valid(menu) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_CONTEXT_MENU, menu->states, &style) != 0)
        return -1;
    return menu_paint(ui->target, ui->font, menu, &style, NULL, ui, box, ui->clip);
}
