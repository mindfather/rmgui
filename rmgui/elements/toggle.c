#include "toggle.h"
#include <limits.h>
#include <string.h>
#include "paint_internal.h"
#include "ui_internal.h"

static int destination(rmgui_toggle_value_t value)
{
    return value == RMGUI_TOGGLE_ON ? 65535 : value == RMGUI_TOGGLE_MIXED ? 32768 : 0;
}

static int valid(const rmgui_toggle_t *s)
{
    return s != NULL && s->value >= RMGUI_TOGGLE_OFF && s->value <= RMGUI_TOGGLE_MIXED &&
        s->allow_mixed <= 1 && (s->allow_mixed || s->value != RMGUI_TOGGLE_MIXED) &&
        (s->label_side == RMGUI_TOGGLE_LABEL_LEFT || s->label_side == RMGUI_TOGGLE_LABEL_RIGHT) &&
        s->position >= 0 && s->position <= 65535 && s->start_position >= 0 &&
        s->start_position <= 65535 && s->target_position == destination(s->value) &&
        s->elapsed_ms <= s->duration_ms;
}

int rmgui_toggle_init(rmgui_toggle_t *s, rmgui_toggle_value_t value,
    int allow_mixed, rmgui_toggle_label_t label_side)
{
    rmgui_toggle_t initial = {0};
    if (s == NULL || value < RMGUI_TOGGLE_OFF || value > RMGUI_TOGGLE_MIXED ||
        (allow_mixed != 0 && allow_mixed != 1) || (!allow_mixed && value == RMGUI_TOGGLE_MIXED) ||
        (label_side != RMGUI_TOGGLE_LABEL_LEFT && label_side != RMGUI_TOGGLE_LABEL_RIGHT)) return -1;
    initial.value = value; initial.allow_mixed = (unsigned char)allow_mixed;
    initial.label_side = label_side;
    initial.position = initial.start_position = initial.target_position = destination(value);
    if (rmgui_motion_spring_init(&initial.spring, initial.position, 220, 30) != 0)
        return -1;
    *s = initial;
    return 0;
}

static void transition(rmgui_toggle_t *s, uint32_t duration, int reduced)
{
    s->start_position = s->position;
    s->target_position = destination(s->value);
    s->elapsed_ms = 0;
    s->duration_ms = reduced ? 0 : duration;
    s->spring_ms = 0;
    if (rmgui_motion_spring_init(&s->spring, s->position, 220, 30) != 0) return;
    s->spring.target_q16 = s->target_position;
    if (s->duration_ms == 0) s->position = s->target_position;
}

int rmgui_toggle_set(rmgui_toggle_t *s, rmgui_toggle_value_t value,
    uint32_t duration_ms, int reduced_motion)
{
    if (!valid(s) || value < RMGUI_TOGGLE_OFF || value > RMGUI_TOGGLE_MIXED ||
        (value == RMGUI_TOGGLE_MIXED && !s->allow_mixed)) return -1;
    if (s->value != value || s->capture) {
        s->value = value;
        transition(s, duration_ms, reduced_motion);
    } else if (reduced_motion) {
        s->position = s->target_position;
        s->elapsed_ms = s->duration_ms;
    }
    s->capture = s->touch = s->dragged = 0;
    s->states = (unsigned char)(s->states & ~RMGUI_STYLE_STATE_PRESSED);
    return 0;
}

int rmgui_toggle_tick(rmgui_toggle_t *s, uint32_t delta, int reduced_motion)
{
    int before;
    uint64_t elapsed;
    if (!valid(s) || s->capture) return 0;
    before = s->position;
    elapsed = (uint64_t)s->elapsed_ms + delta;
    if (reduced_motion || elapsed >= s->duration_ms) {
        s->elapsed_ms = s->duration_ms;
        s->position = s->target_position;
    } else {
        s->elapsed_ms = (uint32_t)elapsed;
        uint16_t phase = (uint16_t)(elapsed * 500u / s->duration_ms);
        (void)rmgui_motion_spring_step(&s->spring, (uint16_t)(phase - s->spring_ms));
        s->spring_ms = phase;
        s->position = s->spring.value_q16 < 0 ? 0 :
            s->spring.value_q16 > 65535 ? 65535 : s->spring.value_q16;
    }
    return s->position != before;
}

typedef struct { int width, height, inset, gap, font_px, duration; } metrics_t;

static int integer(const rmgui_style_ext_resolved_t *style, const char *name,
    rmgui_style_ext_kind_t kind, int *out)
{
    const rmgui_style_ext_resolved_property_t *p = rmgui_style_ext_get_name(style, name);
    if (p == NULL || p->kind != kind) return 0;
    *out = p->integer;
    return 1;
}

static int metrics(const rmgui_style_ext_resolved_t *style, metrics_t *m)
{
    return style != NULL &&
        integer(style, "track-width", RMGUI_STYLE_EXT_LENGTH, &m->width) &&
        integer(style, "track-height", RMGUI_STYLE_EXT_LENGTH, &m->height) &&
        integer(style, "knob-inset", RMGUI_STYLE_EXT_LENGTH, &m->inset) &&
        integer(style, "label-gap", RMGUI_STYLE_EXT_LENGTH, &m->gap) &&
        integer(style, "font-px", RMGUI_STYLE_EXT_INT, &m->font_px) &&
        integer(style, "transition-ms", RMGUI_STYLE_EXT_INT, &m->duration) &&
        m->height >= 2 && m->width > m->height && m->inset >= 0 &&
        (int64_t)m->inset * 2 < m->height && m->gap >= 0 && m->font_px >= 1 && m->duration >= 0;
}

static int clamp_int(int64_t n) { return n > INT_MAX ? INT_MAX : n < INT_MIN ? INT_MIN : (int)n; }

rmgui_size_t rmgui_toggle_measure(const rmgui_font_t *font,
    const rmgui_style_ext_resolved_t *style, const char *label)
{
    metrics_t m;
    rmgui_size_t size = {0, 0};
    if (!metrics(style, &m)) return size;
    size.w = m.width; size.h = m.height;
    if (font != NULL && label != NULL && *label != '\0') {
        int text_width = rmgui_font_measure(font, label, strlen(label), m.font_px);
        int text_height = rmgui_font_line_height(m.font_px);
        size.w = clamp_int((int64_t)size.w + m.gap + text_width);
        if (text_height > size.h) size.h = text_height;
    }
    return size;
}

static int geometry(rmgui_rect_t r, const metrics_t *m)
{
    return r.w >= m->width && r.h >= m->height &&
        (int64_t)r.x + r.w <= INT_MAX && (int64_t)r.y + r.h <= INT_MAX;
}

static rmgui_rect_t track(const rmgui_toggle_t *s, const metrics_t *m, rmgui_rect_t r)
{
    if (s->label_side == RMGUI_TOGGLE_LABEL_LEFT) r.x += r.w - m->width;
    r.y += (r.h - m->height) / 2;
    r.w = m->width; r.h = m->height;
    return r;
}

static rmgui_rect_t knob(const rmgui_toggle_t *s, const metrics_t *m, rmgui_rect_t r)
{
    r = track(s, m, r);
    r.x += m->inset + (int)((int64_t)(m->width - m->height) * s->position / 65535);
    r.y += m->inset;
    r.w = r.h = m->height - 2 * m->inset;
    return r;
}

rmgui_rect_t rmgui_toggle_track_rect(const rmgui_toggle_t *s,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect)
{
    metrics_t m;
    if (!valid(s) || !metrics(style, &m) || !geometry(rect, &m)) return (rmgui_rect_t){0, 0, 0, 0};
    return track(s, &m, rect);
}

rmgui_rect_t rmgui_toggle_knob_rect(const rmgui_toggle_t *s,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect)
{
    metrics_t m;
    if (!valid(s) || !metrics(style, &m) || !geometry(rect, &m)) return (rmgui_rect_t){0, 0, 0, 0};
    return knob(s, &m, rect);
}

static void flag(rmgui_toggle_t *s, unsigned bit, int on)
{
    s->states = (unsigned char)(on ? s->states | bit : s->states & ~bit);
}

static void cancel(rmgui_toggle_t *s, const metrics_t *m, int reduced)
{
    if (s->capture) transition(s, (uint32_t)m->duration, reduced);
    s->capture = s->touch = s->dragged = 0;
}

rmgui_input_result_t rmgui_toggle_input(rmgui_toggle_t *s,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    const rmgui_input_t *in, int reduced)
{
    metrics_t m;
    rmgui_input_result_t result = {0};
    int pointer = 0, press = 0, release = 0, x = 0, y = 0;
    int before_position, enabled;
    rmgui_toggle_value_t before_value;
    unsigned char before_states;
    if (in == NULL || !valid(s) || !metrics(style, &m) || !geometry(rect, &m)) return result;
    before_position = s->position; before_value = s->value; before_states = s->states;
    enabled = !(s->states & RMGUI_STYLE_STATE_DISABLED);
    if (!enabled) cancel(s, &m, reduced);
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        if (s->capture && s->touch) break;
        x = in->u.pointer.x; y = in->u.pointer.y; pointer = 1;
        press = in->kind == RMGUI_INPUT_KIND_POINTER_PRESS;
        release = in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE;
        break;
    case RMGUI_INPUT_KIND_TOUCH_DOWN:
    case RMGUI_INPUT_KIND_TOUCH_MOVE:
    case RMGUI_INPUT_KIND_TOUCH_UP:
        if (s->capture && (!s->touch || s->touch_id != in->u.touch.id)) break;
        x = in->u.touch.x; y = in->u.touch.y; pointer = 1;
        press = in->kind == RMGUI_INPUT_KIND_TOUCH_DOWN;
        release = in->kind == RMGUI_INPUT_KIND_TOUCH_UP;
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (!s->touch) cancel(s, &m, reduced);
        flag(s, RMGUI_STYLE_STATE_HOVER, 0); break;
    case RMGUI_INPUT_KIND_TOUCH_CANCEL:
        if (s->touch && s->touch_id == in->u.touch.id) cancel(s, &m, reduced);
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
        flag(s, RMGUI_STYLE_STATE_FOCUSED, 1); result.consumed = 1; break;
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        cancel(s, &m, reduced); flag(s, RMGUI_STYLE_STATE_FOCUSED, 0); result.consumed = 1; break;
    case RMGUI_INPUT_KIND_KEY:
        if (enabled && (in->u.key.key == RMGUI_INPUT_KEY_SPACE || in->u.key.key == RMGUI_INPUT_KEY_ENTER)) {
            rmgui_toggle_value_t value = s->value == RMGUI_TOGGLE_ON ? RMGUI_TOGGLE_OFF : RMGUI_TOGGLE_ON;
            (void)rmgui_toggle_set(s, value, (uint32_t)m.duration, reduced);
            result.consumed = 1;
        }
        break;
    default: break;
    }
    if (pointer) {
        int inside = rmgui__paint_contains(rect, x, y);
        flag(s, RMGUI_STYLE_STATE_HOVER, inside);
        result.consumed = (unsigned char)(inside || s->capture);
        if (press && inside && !enabled) result.kind = RMGUI_INPUT_RESULT_REFUSED;
        if (press && inside && enabled && !s->capture) {
            s->capture = 1; s->dragged = 0;
            s->touch = (unsigned char)(in->kind == RMGUI_INPUT_KIND_TOUCH_DOWN);
            if (s->touch) s->touch_id = in->u.touch.id;
            s->drag_origin = x; s->drag_position = s->position;
            flag(s, RMGUI_STYLE_STATE_FOCUSED, 1);
        }
        if (s->capture) {
            int64_t delta = (int64_t)x - s->drag_origin;
            if (delta >= 3 || delta <= -3) s->dragged = 1;
            if (s->dragged) {
                int64_t position = s->drag_position + delta * 65535 / (m.width - m.height);
                s->position = position < 0 ? 0 : position > 65535 ? 65535 : (int)position;
            }
            if (release) {
                rmgui_toggle_value_t value = s->value;
                if (s->dragged) value = s->position >= 32768 ? RMGUI_TOGGLE_ON : RMGUI_TOGGLE_OFF;
                else if (inside) value = s->value == RMGUI_TOGGLE_ON ? RMGUI_TOGGLE_OFF : RMGUI_TOGGLE_ON;
                (void)rmgui_toggle_set(s, value, (uint32_t)m.duration, reduced);
            }
        }
    }
    flag(s, RMGUI_STYLE_STATE_PRESSED, s->capture);
    if (s->value != before_value) { result.kind = RMGUI_INPUT_RESULT_CHANGE; result.value = (int)s->value; }
    result.repaint = (unsigned char)(s->value != before_value || s->position != before_position || s->states != before_states);
    result.captured = s->capture;
    if (enabled && ((s->states & RMGUI_STYLE_STATE_HOVER) || s->capture)) result.cursor = RMGUI_CURSOR_POINTER;
    return result;
}

static const rmgui_style_ext_resolved_property_t *color(
    const rmgui_style_ext_resolved_t *style, const char *name)
{
    const rmgui_style_ext_resolved_property_t *p = rmgui_style_ext_get_name(style, name);
    return p && p->kind == RMGUI_STYLE_EXT_COLOR ? p : NULL;
}

static int paint_toggle(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_toggle_t *s, const char *label)
{
    metrics_t m;
    rmgui_rect_t t, k, text_rect;
    const rmgui_style_ext_resolved_property_t *off, *on, *mixed, *thumb, *border, *text, *focus;
    if (target == NULL || !valid(s) || !metrics(style, &m) || !geometry(rect, &m)) return -1;
    off = color(style, "off"); on = color(style, "on"); mixed = color(style, "mixed");
    thumb = color(style, "knob"); border = color(style, "border"); text = color(style, "text");
    if (!off || !on || !mixed || !thumb || !border || !text) return -1;
    focus = color(style, "focus");
    clip = rmgui_rect_intersect(rect, clip);
    t = track(s, &m, rect); k = knob(s, &m, rect);
    rmgui__paint_rule_to(target, t.x, t.y, t.w, t.h, clip,
        s->value == RMGUI_TOGGLE_ON ? on->color : s->value == RMGUI_TOGGLE_MIXED ? mixed->color : off->color);
    rmgui__paint_outline_to(target, t, clip, border->color);
    rmgui__paint_rule_to(target, k.x, k.y, k.w, k.h, clip, thumb->color);
    rmgui__paint_outline_to(target, k, clip, border->color);
    text_rect = rect;
    if (s->label_side == RMGUI_TOGGLE_LABEL_LEFT)
        text_rect.w = clamp_int((int64_t)t.x - rect.x - m.gap);
    else {
        int64_t start = (int64_t)t.x + t.w + m.gap;
        if (start > (int64_t)rect.x + rect.w) text_rect.w = 0;
        else { text_rect.x = (int)start; text_rect.w = (int)((int64_t)rect.x + rect.w - start); }
    }
    if (text_rect.w > 0 && label != NULL && font != NULL)
        rmgui_paint_text_to(target, font, text_rect, clip, text_rect.x,
            clamp_int((int64_t)rect.y + ((int64_t)rect.h - rmgui_font_line_height(m.font_px)) / 2),
            label, strlen(label), m.font_px, text->color);
    if ((s->states & RMGUI_STYLE_STATE_FOCUSED) && focus)
        rmgui__paint_outline_to(target, rect, clip, focus->color);
    return 0;
}

void rmgui_toggle_paint_to(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_toggle_t *s, const char *label)
{
    (void)paint_toggle(target, font, style, rect, clip, s, label);
}

void rmgui_toggle_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_style_ext_resolved_t *style, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_toggle_t *s, const char *label)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_toggle_paint_to(&target, font, style, rect, clip, s, label);
}

rmgui_input_result_t rmgui_toggle_event(rmgui_toggle_view_t *toggle, rmgui_rect_t box,
    const rmgui_input_t *event, int reduced_motion)
{
    return toggle ? rmgui_toggle_input(&toggle->state, toggle->style, box, event, reduced_motion) :
        (rmgui_input_result_t){0};
}

int rmgui_toggle_prepare(const rmgui_ui_t *ui, const rmgui_toggle_view_t *toggle)
{
    metrics_t m;
    if (!ui || !ui->target || !toggle) return -1;
    if (!rmgui__ui_has_record_font(ui) || !toggle->label || !toggle->label[0]) return 0;
    if (!metrics(toggle->style, &m)) return -1;
    return rmgui__ui_prepare_text(ui, toggle->label, strlen(toggle->label), m.font_px);
}

int rmgui_toggle_draw(const rmgui_ui_t *ui, const rmgui_toggle_view_t *toggle, rmgui_rect_t box)
{
    if (!ui || !toggle) return -1;
    return paint_toggle(ui->target, ui->font, toggle->style, box, ui->clip,
        &toggle->state, toggle->label);
}
