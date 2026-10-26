/* list_row.c — the list row element. */
#include "list_row.h"

#include <limits.h>
#include <string.h>

#include "font.h"
#include "paint.h"
#include "paint_internal.h"
#include "skin_internal.h"

int rmgui_list_row_init(rmgui_list_row_t *self, size_t count, size_t selected)
{
    if (self == NULL || count == 0 || count >= RMGUI_LIST_ROW_NONE ||
        (selected >= count && selected != RMGUI_LIST_ROW_NONE))
        return -1;
    self->count = (uint16_t)count;
    self->selected = (uint16_t)selected;
    self->hover = RMGUI_LIST_ROW_NONE;
    self->pressed = RMGUI_LIST_ROW_NONE;
    self->focus = selected != RMGUI_LIST_ROW_NONE ? (uint16_t)selected : 0;
    self->states = 0;
    return 0;
}

rmgui_size_t rmgui_list_row_measure(const rmgui_font_t *font,
                                    const rmgui_style_resolved_t *rs,
                                    const char *label)
{
    rmgui_size_t size = {0, 0};
    int64_t w;

    if (rs == NULL)
        return size;
    w = 2 * ((int64_t)rs->padding_x + RMGUI_PAINT_STROKE_PX) +
        (label != NULL ? rmgui_font_measure(font, label, strlen(label),
                                            rs->font_px)
                      : 0);
    size.w = w > INT_MAX ? INT_MAX : (int)w;
    size.h = rs->min_height;
    return size;
}

void rmgui_list_row_paint_to(rmgui_target_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const char *label)
{
    if (fb == NULL || rs == NULL)
        return;
    if (!rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_LIST_ROW,
                          RMGUI_SKIN_PART_FACE, rs->states, rect, clip,
                          rs->skin_origin_x, rs->skin_origin_y)) {
        rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, rect.h, clip, rs->background);
        rmgui__paint_outline_to(fb, rect, clip, rs->border);
    }
    if (label != NULL)
        rmgui_paint_text_to(fb, font, rect, clip, rect.x + rs->padding_x,
                            rect.y + rs->padding_y, label, strlen(label),
                            rs->font_px, rmgui__skin_label_ink(rs,
                                RMGUI_SKIN_TARGET_LIST_ROW, RMGUI_SKIN_PART_FACE,
                                rs->states));
}

void rmgui_list_row_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const char *label)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_list_row_paint_to(&target, font, rs, rect, clip, label);
}

rmgui_style_states_t rmgui_list_row_states(const rmgui_list_row_t *self,
                                           size_t row)
{
    rmgui_style_states_t states;

    if (self == NULL || row >= self->count)
        return 0;
    states = self->states & RMGUI_STYLE_STATE_DISABLED;
    if (self->selected == row)
        states |= RMGUI_STYLE_STATE_SELECTED;
    if (self->hover == row) {
        states |= RMGUI_STYLE_STATE_HOVER;
        if (self->pressed == row &&
            (self->states & RMGUI_STYLE_STATE_DISABLED) == 0)
            states |= RMGUI_STYLE_STATE_PRESSED;
    }
    if ((self->states & RMGUI_STYLE_STATE_FOCUSED) != 0 && self->focus == row)
        states |= RMGUI_STYLE_STATE_FOCUSED;
    return states;
}

static void list_select(rmgui_list_row_t *self, unsigned row,
                        rmgui_input_result_t *res)
{
    self->focus = (uint16_t)row;
    if (self->selected == row)
        return;
    self->selected = (uint16_t)row;
    res->kind = RMGUI_INPUT_RESULT_CHANGE;
    res->value = (int)row;
}

static void list_pointer(rmgui_list_row_t *self, const rmgui_rect_t *rows,
                         const rmgui_input_t *in, int enabled,
                         rmgui_input_result_t *res)
{
    size_t hit = rmgui__paint_hit(rows, self->count, in->u.pointer.x,
                                  in->u.pointer.y);
    unsigned held = self->pressed;

    self->hover = hit < self->count ? (uint16_t)hit : RMGUI_LIST_ROW_NONE;
    res->consumed = (uint8_t)(hit < self->count || held != RMGUI_LIST_ROW_NONE);
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && hit < self->count &&
        !enabled)
        res->kind = RMGUI_INPUT_RESULT_REFUSED;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        if (hit < self->count && enabled)
            self->pressed = (uint16_t)hit;
        return;
    }
    if (in->kind != RMGUI_INPUT_KIND_POINTER_RELEASE ||
        held == RMGUI_LIST_ROW_NONE)
        return;
    self->pressed = RMGUI_LIST_ROW_NONE;
    if (held == hit)
        list_select(self, held, res);
}

static void list_key(rmgui_list_row_t *self, rmgui_input_key_t key,
                     rmgui_input_result_t *res)
{
    int64_t last = (int64_t)self->count - 1;
    int64_t page = self->count / 10 > 1 ? self->count / 10 : 1;
    int64_t row = self->focus < self->count ? self->focus : 0;

    switch (key) {
    case RMGUI_INPUT_KEY_UP: row -= 1; break;
    case RMGUI_INPUT_KEY_DOWN: row += 1; break;
    case RMGUI_INPUT_KEY_PAGE_UP: row -= page; break;
    case RMGUI_INPUT_KEY_PAGE_DOWN: row += page; break;
    case RMGUI_INPUT_KEY_HOME: row = 0; break;
    case RMGUI_INPUT_KEY_END: row = last; break;
    case RMGUI_INPUT_KEY_ENTER:
    case RMGUI_INPUT_KEY_SPACE:
        res->kind = RMGUI_INPUT_RESULT_ACTIVATE;
        res->value = (int)row;
        res->consumed = 1;
        return;
    default:
        return;
    }
    if (row < 0)
        row = 0;
    if (row > last)
        row = last;
    list_select(self, (unsigned)row, res);
    res->consumed = 1;
}

rmgui_input_result_t rmgui_list_row_input(rmgui_list_row_t *self,
                                          const rmgui_rect_t *rows,
                                          const rmgui_input_t *in)
{
    rmgui_input_result_t res = {RMGUI_INPUT_RESULT_NONE, 0, 0, 0, 0};
    rmgui_list_row_t before;
    int enabled;

    if (self == NULL || rows == NULL || in == NULL || self->count == 0)
        return res;
    before = *self;
    enabled = (self->states & RMGUI_STYLE_STATE_DISABLED) == 0;
    if (!enabled)
        self->pressed = RMGUI_LIST_ROW_NONE;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        list_pointer(self, rows, in, enabled, &res);
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        self->hover = RMGUI_LIST_ROW_NONE;
        self->pressed = RMGUI_LIST_ROW_NONE;
        break;
    case RMGUI_INPUT_KIND_KEY:
        if (enabled)
            list_key(self, in->u.key.key, &res);
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
        self->states = (uint8_t)(self->states | RMGUI_STYLE_STATE_FOCUSED);
        res.consumed = 1;
        break;
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        self->states = (uint8_t)(self->states & ~RMGUI_STYLE_STATE_FOCUSED);
        res.consumed = 1;
        break;
    default:
        break;
    }
    res.captured = self->pressed != RMGUI_LIST_ROW_NONE;
    res.repaint = before.selected != self->selected ||
                  before.hover != self->hover ||
                  before.pressed != self->pressed ||
                  before.focus != self->focus || before.states != self->states;
    return res;
}
