/* choice.c — the choice element: checkbox and radio groups. */
#include "choice.h"

#include <string.h>

#include "font.h"
#include "paint.h"
#include "paint_internal.h"

/* Option geometry: indicator inset from the option's left edge, gap between
 * indicator and label, and the margin measure adds right of the label. */
#define CHOICE_INDICATOR_X 2
#define CHOICE_LABEL_GAP 6
#define CHOICE_RIGHT_MARGIN 4

int rmgui_choice_init(rmgui_choice_t *self, rmgui_choice_kind_t kind,
                      size_t count, unsigned selected_mask)
{
    unsigned lowest = selected_mask & (0u - selected_mask);

    if (self == NULL ||
        (kind != RMGUI_CHOICE_KIND_CHECK && kind != RMGUI_CHOICE_KIND_RADIO) ||
        count == 0 || count > RMGUI_CHOICE_MAX_OPTIONS ||
        (selected_mask >> count) != 0 ||
        (kind == RMGUI_CHOICE_KIND_RADIO &&
         (selected_mask == 0 || lowest != selected_mask)))
        return -1;
    self->kind = (uint8_t)kind;
    self->count = (uint8_t)count;
    self->selected = (uint8_t)selected_mask;
    self->hover = RMGUI_CHOICE_NONE;
    self->pressed = RMGUI_CHOICE_NONE;
    self->focus = 0;
    while (lowest > 1u) {
        lowest >>= 1;
        ++self->focus;
    }
    self->states = 0;
    return 0;
}

rmgui_size_t rmgui_choice_measure(const rmgui_font_t *font,
                                  const rmgui_style_resolved_t *rs,
                                  const char *label)
{
    rmgui_size_t size = {0, 0};

    if (rs == NULL)
        return size;
    size.w = CHOICE_INDICATOR_X + rs->indicator_size + CHOICE_LABEL_GAP +
             CHOICE_RIGHT_MARGIN +
             (label != NULL ? rmgui_font_measure(font, label, strlen(label),
                                                 rs->font_px)
                           : 0);
    size.h = rs->min_h;
    return size;
}

/* Filled disc of `radius` centred on (cx, cy): each row spans the widest x
 * with x*x + dy*dy <= radius*radius. */
static void fill_disc(rmgui_fb_t *fb, int cx, int cy, int radius,
                      rmgui_rect_t clip, rmgui_color_t color)
{
    int64_t r2 = (int64_t)radius * radius;
    int x = radius;
    int dy;

    for (dy = 0; dy <= radius; ++dy) {
        while (x > 0 && (int64_t)x * x + (int64_t)dy * dy > r2)
            --x;
        rmgui__paint_rule(fb, cx - x, cy + dy, 2 * x + 1, 1, clip, color);
        if (dy != 0)
            rmgui__paint_rule(fb, cx - x, cy - dy, 2 * x + 1, 1, clip, color);
    }
}

static void paint_radio(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                        rmgui_rect_t box, rmgui_rect_t clip)
{
    int cx = box.x + box.w / 2;
    int cy = box.y + box.w / 2;

    fill_disc(fb, cx, cy, box.w / 2, clip, rs->border);
    fill_disc(fb, cx, cy, box.w / 2 - 1, clip, rs->face);
    if ((rs->states & RMGUI_STYLE_STATE_SELECTED) != 0)
        fill_disc(fb, cx, cy, box.w / 4, clip, rs->fill);
}

static void paint_check(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                        rmgui_rect_t box, rmgui_rect_t clip)
{
    int size = box.w;
    int i;

    rmgui__paint_rule(fb, box.x, box.y, size, size, clip, rs->face);
    rmgui__paint_outline(fb, box, clip, rs->border);
    if ((rs->states & RMGUI_STYLE_STATE_SELECTED) == 0)
        return;
    for (i = 0; i < size / 3; ++i)
        rmgui__paint_rule(fb, box.x + 2 + i, box.y + size / 2 + i, 2, 2, clip,
                          rs->fill);
    for (i = 0; i < size / 2; ++i)
        rmgui__paint_rule(fb, box.x + size / 3 + i, box.y + 2 * size / 3 - i,
                          2, 2, clip, rs->fill);
}

void rmgui_choice_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                        rmgui_rect_t clip, rmgui_choice_kind_t kind,
                        const char *label)
{
    rmgui_rect_t visible;
    rmgui_rect_t box;
    int size;

    if (fb == NULL || rs == NULL)
        return;
    visible = rmgui_rect_intersect(rect, clip);
    size = rs->indicator_size;
    if (size > rect.h - 4)
        size = rect.h - 4;
    if (size < 0)
        size = 0;
    box.x = rect.x + CHOICE_INDICATOR_X;
    box.y = rect.y + (rect.h - size) / 2;
    box.w = box.h = size;
    if (kind == RMGUI_CHOICE_KIND_RADIO)
        paint_radio(fb, rs, box, visible);
    else
        paint_check(fb, rs, box, visible);
    if (label != NULL)
        rmgui_paint_text(fb, font, rect, clip, box.x + size + CHOICE_LABEL_GAP,
                         rect.y + (rect.h - rs->line_height) / 2, label,
                         strlen(label), rs->font_px, rs->text);
}

rmgui_style_states_t rmgui_choice_states(const rmgui_choice_t *self,
                                         size_t option)
{
    rmgui_style_states_t states;

    if (self == NULL || option >= self->count)
        return 0;
    states = self->states & RMGUI_STYLE_STATE_DISABLED;
    if ((self->selected >> option) & 1u)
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
static void choice_act(rmgui_choice_t *self, unsigned option,
                       rmgui_input_result_t *res)
{
    unsigned bit = 1u << option;

    if (self->kind == RMGUI_CHOICE_KIND_RADIO) {
        if (self->selected == bit)
            return;
        self->selected = (uint8_t)bit;
    } else {
        self->selected = (uint8_t)(self->selected ^ bit);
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
    unsigned held = self->pressed;

    self->hover = hit < self->count ? (uint8_t)hit : RMGUI_CHOICE_NONE;
    res->consumed = (uint8_t)(hit < self->count || held != RMGUI_CHOICE_NONE);
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        if (hit < self->count && enabled)
            self->pressed = (uint8_t)hit;
        return;
    }
    if (in->kind != RMGUI_INPUT_KIND_POINTER_RELEASE ||
        held == RMGUI_CHOICE_NONE)
        return;
    self->pressed = RMGUI_CHOICE_NONE;
    if (held == hit) {
        self->focus = (uint8_t)held;
        choice_act(self, held, res);
    }
}

static void choice_key(rmgui_choice_t *self, rmgui_input_key_t key,
                       rmgui_input_result_t *res)
{
    unsigned count = self->count;

    if (self->focus >= count)
        self->focus = 0;
    switch (key) {
    case RMGUI_INPUT_KEY_SPACE:
        choice_act(self, self->focus, res);
        break;
    case RMGUI_INPUT_KEY_LEFT:
    case RMGUI_INPUT_KEY_UP:
        self->focus = (uint8_t)((self->focus + count - 1u) % count);
        if (self->kind == RMGUI_CHOICE_KIND_RADIO)
            choice_act(self, self->focus, res);
        break;
    case RMGUI_INPUT_KEY_RIGHT:
    case RMGUI_INPUT_KEY_DOWN:
        self->focus = (uint8_t)((self->focus + 1u) % count);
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
    rmgui_input_result_t res = {RMGUI_INPUT_RESULT_NONE, 0, 0, 0, 0};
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
        if (enabled && (self->states & RMGUI_STYLE_STATE_FOCUSED) != 0)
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
    res.repaint = before.selected != self->selected ||
                  before.hover != self->hover ||
                  before.pressed != self->pressed ||
                  before.focus != self->focus || before.states != self->states;
    return res;
}
