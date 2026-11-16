/* context_menu.c — context menu geometry, painter and input. */
#include "context_menu.h"

#include <string.h>

#include "paint.h"
#include "paint_internal.h"
#include "skin.h"

#define ACTION_COUNT ((uint8_t)RMGUI_CONTEXT_MENU_ACTION_COUNT)
#define ACTION_MASK ((1u << RMGUI_CONTEXT_MENU_ACTION_COUNT) - 1u)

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

static int action_is_enabled(const rmgui_context_menu_t *self, uint8_t action)
{
    return ((self->disabled >> action) & 1u) == 0;
}

static void reset(rmgui_context_menu_t *self)
{
    self->hover = self->pressed = self->focus = RMGUI_CONTEXT_MENU_NONE;
}

int rmgui_context_menu_init(rmgui_context_menu_t *self, unsigned disabled_mask)
{
    if (self == NULL || (disabled_mask & ~ACTION_MASK) != 0)
        return -1;
    reset(self);
    self->disabled = (uint8_t)disabled_mask;
    self->states = RMGUI_STYLE_STATE_NORMAL;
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

rmgui_size_t rmgui_context_menu_measure(const rmgui_style_resolved_t *rs)
{
    rmgui_size_t size = {0, 0};
    if (rs == NULL)
        return size;
    size.w = rs->min_width + 2 * (rs->border_width + rs->padding_x);
    size.h = 2 * (rs->border_width + rs->padding_y) +
             RMGUI_CONTEXT_MENU_ACTION_COUNT * rs->item_height + rs->separator_gap;
    return size;
}

rmgui_rect_t rmgui_context_menu_action_rect(const rmgui_style_resolved_t *rs,
                                            rmgui_rect_t menu,
                                            rmgui_context_menu_action_t action)
{
    rmgui_rect_t row = {menu.x, menu.y, 0, 0};
    if (rs == NULL || action < RMGUI_CONTEXT_MENU_ACTION_CUT ||
        action >= RMGUI_CONTEXT_MENU_ACTION_COUNT)
        return row;
    row.x += rs->border_width;
    row.y += rs->border_width + rs->padding_y + (int)action * rs->item_height;
    if (action >= RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL)
        row.y += rs->separator_gap;
    row.w = menu.w - 2 * rs->border_width;
    row.h = rs->item_height;
    if (row.w < 0)
        row.w = 0;
    if (row.h < 0)
        row.h = 0;
    return row;
}

rmgui_style_states_t rmgui_context_menu_states(const rmgui_context_menu_t *self,
                                               rmgui_context_menu_action_t action)
{
    rmgui_style_states_t states = RMGUI_STYLE_STATE_NORMAL;

    if (self == NULL || action < RMGUI_CONTEXT_MENU_ACTION_CUT ||
        action >= RMGUI_CONTEXT_MENU_ACTION_COUNT)
        return states;
    if (self->hover == (uint8_t)action) {
        states |= RMGUI_STYLE_STATE_HOVER;
        if (self->pressed == (uint8_t)action)
            states |= RMGUI_STYLE_STATE_PRESSED;
    }
    if (self->focus == (uint8_t)action)
        states |= RMGUI_STYLE_STATE_FOCUSED;
    if (!action_is_enabled(self, (uint8_t)action) ||
        (self->states & RMGUI_STYLE_STATE_DISABLED))
        states |= RMGUI_STYLE_STATE_DISABLED;
    return states;
}

static void paint_action(rmgui_target_t *fb, rmgui_font_t *font,
                         const rmgui_style_resolved_t *item,
                         rmgui_rect_t row, rmgui_rect_t bound,
                         rmgui_context_menu_action_t action)
{
    if (!rmgui_skin_paint_to(fb, item, RMGUI_SKIN_TARGET_LIST_ROW,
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
    const char *label = rmgui_context_menu_action_label(action);
    rmgui_paint_text_to(fb, font, row, bound, row.x + item->padding_x,
                     row.y + (row.h - item->line_height) / 2, label,
                     strlen(label), item->font_px, item->text);
}

void rmgui_context_menu_paint_to(
    rmgui_target_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
    const rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT],
    rmgui_rect_t rect, rmgui_rect_t clip)
{
    rmgui_rect_t bound;
    int border;
    int action;

    if (fb == NULL || rs == NULL || actions == NULL)
        return;
    bound = rmgui_rect_intersect(rect, clip);
    if (bound.w <= 0 || bound.h <= 0)
        return;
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
    if (rs->separator_gap > 0) {
        rmgui_rect_t select_all = rmgui_context_menu_action_rect(
            rs, rect, RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL);
        rmgui_rect_t separator = {rect.x + border,
            select_all.y - (rs->separator_gap + 1) / 2, rect.w - 2 * border, 1};
        if (!rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE,
            rs->states, separator, bound, rs->skin_origin_x, rs->skin_origin_y))
            rmgui__paint_rule_to(fb, rect.x + border,
                              select_all.y - (rs->separator_gap + 1) / 2,
                              rect.w - 2 * border, 1, bound, rs->separator);
    }
    for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action)
        paint_action(fb, font, &actions[action],
                     rmgui_context_menu_action_rect(
                         rs, rect, (rmgui_context_menu_action_t)action),
                     bound, (rmgui_context_menu_action_t)action);
}

void rmgui_context_menu_paint(
    rmgui_fb_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
    const rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT],
    rmgui_rect_t rect, rmgui_rect_t clip)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_context_menu_paint_to(&target, font, rs, actions, rect, clip);
}

/* Action row under (x, y), or RMGUI_CONTEXT_MENU_NONE. */
static uint8_t action_at(const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                         int x, int y)
{
    uint8_t action;
    for (action = 0; action < ACTION_COUNT; ++action)
        if (contains(rmgui_context_menu_action_rect(
                         rs, rect, (rmgui_context_menu_action_t)action),
                     x, y))
            return action;
    return RMGUI_CONTEXT_MENU_NONE;
}

/* Next enabled action from `focus` going down (UP: going up), wrapping;
 * RMGUI_CONTEXT_MENU_NONE when every action is disabled. */
static uint8_t step_focus(const rmgui_context_menu_t *self, int down)
{
    uint8_t start = self->focus;
    uint8_t step;
    uint8_t action;

    if (start == RMGUI_CONTEXT_MENU_NONE)
        start = down ? (uint8_t)(ACTION_COUNT - 1u) : 0;
    for (step = 1; step <= ACTION_COUNT; ++step) {
        action = down ? (uint8_t)((start + step) % ACTION_COUNT)
                      : (uint8_t)((start + ACTION_COUNT - step) % ACTION_COUNT);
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
    uint8_t pressed = self->pressed;

    self->hover = inside ? action_at(rs, rect, x, y) : RMGUI_CONTEXT_MENU_NONE;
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
        return finish(self, RMGUI_INPUT_RESULT_ACTION, pressed, 1);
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
        if (self->focus == RMGUI_CONTEXT_MENU_NONE ||
            !action_is_enabled(self, self->focus))
            return result(RMGUI_INPUT_RESULT_NONE, 0, 1);
        return finish(self, RMGUI_INPUT_RESULT_ACTION, self->focus, 1);
    case RMGUI_INPUT_KEY_UP:
    case RMGUI_INPUT_KEY_DOWN:
        self->focus = step_focus(self, key == RMGUI_INPUT_KEY_DOWN);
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
                          ? action_at(rs, rect, in->u.pointer.x,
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
