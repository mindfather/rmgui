/* choice.c — the choice element: checkbox and radio groups. */
#include "choice.h"

#include <limits.h>
#include <string.h>

#include "font.h"
#include "paint.h"
#include "paint_internal.h"
#include "skin.h"

/* Base pixels at 100%; style-resolved indicator and font metrics are already
 * device pixels and must not be scaled again. */
static int scaled(int px, int scale_percent)
{
    return (px * scale_percent + 50) / 100;
}

int rmgui_choice_init(rmgui_choice_t *self, rmgui_choice_kind_t kind,
                      size_t count, uint8_t *selected, size_t capacity)
{
    size_t first = RMGUI_CHOICE_NONE, selected_count = 0;
    if (self == NULL || selected == NULL ||
        (kind != RMGUI_CHOICE_KIND_CHECK && kind != RMGUI_CHOICE_KIND_RADIO) ||
        count == 0 || count > INT_MAX || count > capacity)
        return -1;
    for (size_t i = 0; i < count; ++i) {
        if (selected[i] > 1) return -1;
        if (selected[i]) {
            if (first == RMGUI_CHOICE_NONE) first = i;
            ++selected_count;
        }
    }
    if (kind == RMGUI_CHOICE_KIND_RADIO && selected_count != 1) return -1;
    self->kind = (uint8_t)kind;
    self->count = count;
    self->selected = selected;
    self->hover = self->pressed = RMGUI_CHOICE_NONE;
    self->focus = first == RMGUI_CHOICE_NONE ? 0 : first;
    self->states = 0;
    return 0;
}

rmgui_size_t rmgui_choice_measure(const rmgui_font_t *font,
                                  const rmgui_style_resolved_t *rs,
                                  int scale_percent, const char *label)
{
    rmgui_size_t size = {0, 0};
    int64_t width;
    int64_t min_h;

    if (rs == NULL || scale_percent < 1 || scale_percent > 400)
        return size;
    width = (int64_t)scaled(2, scale_percent) + rs->indicator_size +
            scaled(6, scale_percent) + scaled(4, scale_percent) +
            (label != NULL ? rmgui_font_measure(font, label, strlen(label),
                                                rs->font_px)
                           : 0);
    min_h = (int64_t)rs->indicator_size + scaled(4, scale_percent);
    if (width < 0 || width > INT_MAX || min_h < 0 || min_h > INT_MAX)
        return size;
    size.w = (int)width;
    size.h = rs->min_height > min_h ? rs->min_height : (int)min_h;
    return size;
}

/* Filled disc of `radius` centred on (cx, cy): each row spans the widest x
 * with x*x + dy*dy <= radius*radius. */
static void fill_disc(rmgui_target_t *fb, int cx, int cy, int radius,
                      rmgui_rect_t clip, rmgui_color_t color)
{
    int64_t r2 = (int64_t)radius * radius;
    int x = radius;
    int dy;

    for (dy = 0; dy <= radius; ++dy) {
        while (x > 0 && (int64_t)x * x + (int64_t)dy * dy > r2)
            --x;
        rmgui__paint_rule_to(fb, cx - x, cy + dy, 2 * x + 1, 1, clip, color);
        if (dy != 0)
            rmgui__paint_rule_to(fb, cx - x, cy - dy, 2 * x + 1, 1, clip, color);
    }
}

static void paint_radio(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                        rmgui_rect_t box, rmgui_rect_t clip, int scale_percent,
                        int skinned)
{
    int cx = box.x + box.w / 2;
    int cy = box.y + box.w / 2;
    int radius = box.w / 2;
    int rim = scaled(1, scale_percent);

    if (rim < 1) rim = 1;
    if (box.w <= 0) return;
    if (!skinned) {
        fill_disc(fb, cx, cy, radius, clip, rs->border);
        if (radius >= rim)
            fill_disc(fb, cx, cy, radius - rim, clip, rs->background);
    }
    if ((rs->states & RMGUI_STYLE_STATE_SELECTED) != 0 &&
        !rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_CHOICE, RMGUI_SKIN_PART_RADIO_MARK,
                            rs->states, box, clip, rs->skin_origin_x, rs->skin_origin_y))
        fill_disc(fb, cx, cy, box.w / 4, clip, rs->mark);
}

static void paint_check(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                        rmgui_rect_t box, rmgui_rect_t clip, int scale_percent,
                        int skinned)
{
    int size = box.w;
    int stroke = scaled(2, scale_percent);
    int inset = scaled(2, scale_percent);
    int rim = scaled(1, scale_percent);
    int i;

    if (stroke < 1) stroke = 1;
    if (inset < 1) inset = 1;
    if (rim < 1) rim = 1;
    if (size <= 0) return;
    if (!skinned) {
        rmgui__paint_rule_to(fb, box.x, box.y, size, size, clip, rs->border);
        if (size > 2 * rim)
            rmgui__paint_rule_to(fb, box.x + rim, box.y + rim,
                              size - 2 * rim, size - 2 * rim, clip, rs->background);
    }
    if ((rs->states & RMGUI_STYLE_STATE_SELECTED) == 0 ||
        rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_CHOICE, RMGUI_SKIN_PART_CHECK_MARK,
                           rs->states, box, clip, rs->skin_origin_x, rs->skin_origin_y))
        return;
    for (i = 0; i < size / 3; ++i)
        rmgui__paint_rule_to(fb, box.x + inset + i, box.y + size / 2 + i,
                          stroke, stroke, clip, rs->mark);
    for (i = 0; i < size / 2; ++i)
        rmgui__paint_rule_to(fb, box.x + size / 3 + i,
                          box.y + 2 * size / 3 - i, stroke, stroke, clip,
                          rs->mark);
}

rmgui_rect_t rmgui_choice_indicator_rect(const rmgui_style_resolved_t *rs,
                                         int scale_percent, rmgui_rect_t rect)
{
    rmgui_rect_t box = {0, 0, 0, 0};
    int size;

    if (rs == NULL || scale_percent < 1 || scale_percent > 400)
        return box;
    size = rs->indicator_size;
    if (size > rect.h - scaled(4, scale_percent))
        size = rect.h - scaled(4, scale_percent);
    if (size < 0)
        size = 0;
    box.x = rect.x + scaled(2, scale_percent);
    box.y = rect.y + (rect.h - size) / 2;
    box.w = box.h = size;
    return box;
}

void rmgui_choice_paint_to(rmgui_target_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, int scale_percent,
                        rmgui_rect_t rect, rmgui_rect_t clip,
                        rmgui_choice_kind_t kind, const char *label)
{
    rmgui_rect_t visible;
    rmgui_rect_t box;
    int skinned;

    if (fb == NULL || rs == NULL || scale_percent < 1 || scale_percent > 400)
        return;
    visible = rmgui_rect_intersect(rect, clip);
    box = rmgui_choice_indicator_rect(rs, scale_percent, rect);
    skinned = rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_CHOICE,
                               kind == RMGUI_CHOICE_KIND_RADIO ?
                                   RMGUI_SKIN_PART_RADIO_INDICATOR : RMGUI_SKIN_PART_INDICATOR,
                               rs->states, box, visible,
                               rs->skin_origin_x, rs->skin_origin_y);
    if (!skinned && kind == RMGUI_CHOICE_KIND_RADIO)
        skinned = rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_CHOICE,
                                   RMGUI_SKIN_PART_INDICATOR, rs->states, box, visible,
                                   rs->skin_origin_x, rs->skin_origin_y);
    if (kind == RMGUI_CHOICE_KIND_RADIO)
        paint_radio(fb, rs, box, visible, scale_percent, skinned);
    else
        paint_check(fb, rs, box, visible, scale_percent, skinned);
    if (label != NULL)
        rmgui_paint_text_to(fb, font, rect, clip,
                         box.x + box.w + scaled(6, scale_percent),
                         rect.y + (rect.h - rs->line_height) / 2, label,
                         strlen(label), rs->font_px, rs->text);
}

void rmgui_choice_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, int scale_percent,
                        rmgui_rect_t rect, rmgui_rect_t clip,
                        rmgui_choice_kind_t kind, const char *label)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_choice_paint_to(&target, font, rs, scale_percent, rect, clip, kind, label);
}

rmgui_style_states_t rmgui_choice_states(const rmgui_choice_t *self,
                                         size_t option)
{
    rmgui_style_states_t states;

    if (self == NULL || option >= self->count)
        return 0;
    states = self->states & RMGUI_STYLE_STATE_DISABLED;
    if (self->selected[option])
        states |= RMGUI_STYLE_STATE_SELECTED;
    if (self->hover == option) {
        states |= RMGUI_STYLE_STATE_HOVER;
        if (self->pressed == option &&
            (self->states & RMGUI_STYLE_STATE_DISABLED) == 0)
            states |= RMGUI_STYLE_STATE_PRESSED;
    }
    if ((self->states & RMGUI_STYLE_STATE_FOCUSED) != 0 &&
        self->focus == option)
        states |= RMGUI_STYLE_STATE_FOCUSED;
    return states;
}

/* Acts on option `option`: CHECK toggles it, RADIO selects it. Reports
 * CHANGE when the selection changed. */
static void choice_act(rmgui_choice_t *self, size_t option,
                       rmgui_input_result_t *res)
{
    if (self->kind == RMGUI_CHOICE_KIND_RADIO) {
        if (self->selected[option]) return;
        for (size_t i = 0; i < self->count; ++i)
            if (self->selected[i]) { self->selected[i] = 0; break; }
        self->selected[option] = 1;
    } else {
        self->selected[option] ^= 1u;
    }
    res->kind = RMGUI_INPUT_RESULT_CHANGE;
    res->value = (int)option;
}

static void choice_pointer(rmgui_choice_t *self, const rmgui_rect_t *options,
                           const rmgui_input_t *in, int enabled,
                           rmgui_input_result_t *res)
{
    size_t hit = rmgui__paint_hit(options, self->count, in->u.pointer.x,
                                  in->u.pointer.y);
    size_t held = self->pressed;

    self->hover = hit < self->count ? hit : RMGUI_CHOICE_NONE;
    res->consumed = (uint8_t)(hit < self->count || held != RMGUI_CHOICE_NONE);
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && hit < self->count &&
        !enabled)
        res->kind = RMGUI_INPUT_RESULT_REFUSED;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        if (hit < self->count && enabled)
            self->pressed = hit;
        return;
    }
    if (in->kind != RMGUI_INPUT_KIND_POINTER_RELEASE ||
        held == RMGUI_CHOICE_NONE)
        return;
    self->pressed = RMGUI_CHOICE_NONE;
    if (held == hit) {
        self->focus = held;
        choice_act(self, held, res);
    }
}

static void choice_key(rmgui_choice_t *self, rmgui_input_key_t key,
                       rmgui_input_result_t *res)
{
    size_t count = self->count;

    if (self->focus >= count)
        self->focus = 0;
    switch (key) {
    case RMGUI_INPUT_KEY_SPACE:
        choice_act(self, self->focus, res);
        break;
    case RMGUI_INPUT_KEY_LEFT:
    case RMGUI_INPUT_KEY_UP:
        self->focus = ((self->focus + count - 1u) % count);
        if (self->kind == RMGUI_CHOICE_KIND_RADIO)
            choice_act(self, self->focus, res);
        break;
    case RMGUI_INPUT_KEY_RIGHT:
    case RMGUI_INPUT_KEY_DOWN:
        self->focus = ((self->focus + 1u) % count);
        if (self->kind == RMGUI_CHOICE_KIND_RADIO)
            choice_act(self, self->focus, res);
        break;
    default:
        return;
    }
    res->consumed = 1;
}

rmgui_input_result_t rmgui_choice_input(rmgui_choice_t *self,
                                        const rmgui_rect_t *options,
                                        const rmgui_input_t *in)
{
    rmgui_input_result_t res = {0};
    rmgui_choice_t before;
    int enabled;

    if (self == NULL || options == NULL || in == NULL || self->count == 0)
        return res;
    before = *self;
    enabled = (self->states & RMGUI_STYLE_STATE_DISABLED) == 0;
    if (!enabled)
        self->pressed = RMGUI_CHOICE_NONE;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        choice_pointer(self, options, in, enabled, &res);
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        self->hover = RMGUI_CHOICE_NONE;
        self->pressed = RMGUI_CHOICE_NONE;
        break;
    case RMGUI_INPUT_KIND_KEY:
        if (enabled)
            choice_key(self, in->u.key.key, &res);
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
    res.captured = self->pressed != RMGUI_CHOICE_NONE;
    res.repaint = res.kind == RMGUI_INPUT_RESULT_CHANGE ||
                  before.hover != self->hover ||
                  before.pressed != self->pressed ||
                  before.focus != self->focus || before.states != self->states;
    return res;
}
