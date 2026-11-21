/* scroll.c — symmetric scrollbar layout, input and painting. */
#include "scroll.h"

#include <limits.h>
#include <stddef.h>

#include "paint_internal.h"
#include "skin.h"
#include "target_scroll.h"
#include "ui_internal.h"

static int clamp_int(int64_t value, int low, int high)
{
    if (value < low) return low;
    if (value > high) return high;
    return (int)value;
}

static int nonneg(int value) { return value > 0 ? value : 0; }

static int scaled(int pixels, int percent)
{
    int result = (pixels * percent + 50) / 100;
    return result > 0 ? result : 1;
}

static int metrics_at(const rmgui_scroll_t *self, int scale_percent, rmgui_style_resolved_t *rs)
{
    if (rmgui_style_resolve(self->style ? self->style : rmgui_style_builtin(),
        RMGUI_STYLE_CLASS_SCROLLBAR, RMGUI_STYLE_STATE_NORMAL, 14, scale_percent, rs) != 0)
        return -1;
    if (rs->min_thumb_length < 1) rs->min_thumb_length = 1;
    return 0;
}

static int metrics(const rmgui_scroll_t *self, rmgui_style_resolved_t *rs)
{
    return metrics_at(self, self->scale_percent, rs);
}

static int axis_enabled(const rmgui_scroll_t *self, rmgui_scroll_axes_t axis)
{
    return self->axes == axis || self->axes == RMGUI_SCROLL_AXES_BOTH;
}

int rmgui_scroll_max_offset(const rmgui_scroll_t *self, rmgui_scroll_axes_t axis)
{
    if (self == NULL || (axis != RMGUI_SCROLL_AXES_X && axis != RMGUI_SCROLL_AXES_Y) ||
        !axis_enabled(self, axis))
        return 0;
    return clamp_int((int64_t)(axis == RMGUI_SCROLL_AXES_X ? self->content_w : self->content_h) -
                     (axis == RMGUI_SCROLL_AXES_X ? self->viewport_w : self->viewport_h),
                     0, INT_MAX);
}

static rmgui_scroll_bar_t *axis_bar(rmgui_scroll_t *self, rmgui_scroll_axes_t axis)
{
    return axis == RMGUI_SCROLL_AXES_X ? &self->horizontal : &self->vertical;
}

static void cancel_bar(rmgui_scroll_bar_t *bar)
{
    bar->dragging = 0;
    bar->pressed = RMGUI_SCROLL_PART_NONE;
    bar->repeat_ms = 0;
}

static int captured(const rmgui_scroll_bar_t *bar)
{
    return bar->dragging || bar->pressed != RMGUI_SCROLL_PART_NONE;
}

static void clear_bar(rmgui_scroll_bar_t *bar)
{
    *bar = (rmgui_scroll_bar_t){0};
}

static void place_thumb(rmgui_scroll_t *self, rmgui_scroll_axes_t axis, int minimum)
{
    rmgui_scroll_bar_t *bar = axis_bar(self, axis);
    int track = axis == RMGUI_SCROLL_AXES_X ? bar->track.w : bar->track.h;
    int view = axis == RMGUI_SCROLL_AXES_X ? self->viewport_w : self->viewport_h;
    int content = axis == RMGUI_SCROLL_AXES_X ? self->content_w : self->content_h;
    int offset = axis == RMGUI_SCROLL_AXES_X ? self->offset_x : self->offset_y;
    int max_offset = rmgui_scroll_max_offset(self, axis);
    int length, travel, start;

    if (track <= 0 || view <= 0 || content <= 0) {
        clear_bar(bar);
        return;
    }
    length = max_offset == 0 ? track : (int)((int64_t)track * view / content);
    if (length < minimum) length = minimum;
    if (length > track) length = track;
    travel = track - length;
    start = (int)((int64_t)travel * offset / (max_offset ? max_offset : 1));
    bar->thumb = bar->track;
    if (axis == RMGUI_SCROLL_AXES_X) {
        bar->thumb.x = clamp_int((int64_t)bar->track.x + start, INT_MIN, INT_MAX);
        bar->thumb.w = length;
    } else {
        bar->thumb.y = clamp_int((int64_t)bar->track.y + start, INT_MIN, INT_MAX);
        bar->thumb.h = length;
    }
}

static int same_rect(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static rmgui_rect_t axis_slice(rmgui_rect_t full, int horizontal, int start, int length)
{
    if (horizontal) {
        full.x = clamp_int((int64_t)full.x + start, INT_MIN, INT_MAX);
        full.w = length;
    } else {
        full.y = clamp_int((int64_t)full.y + start, INT_MIN, INT_MAX);
        full.h = length;
    }
    return full;
}

static void layout_bar(rmgui_scroll_t *self, rmgui_scroll_axes_t axis,
                        rmgui_rect_t full, const rmgui_style_resolved_t *rs)
{
    rmgui_scroll_bar_t *bar = axis_bar(self, axis);
    rmgui_rect_t old_track = bar->track, old_dec = bar->decrement, old_inc = bar->increment;
    int horizontal = axis == RMGUI_SCROLL_AXES_X;
    int length = horizontal ? full.w : full.h;
    int a = rs->arrow_layout == RMGUI_SCROLL_ARROWS_NONE ? 0 :
        clamp_int(rs->arrow_size, 0, nonneg((length - 1) / 2));
    int start = rs->arrow_layout == RMGUI_SCROLL_ARROWS_START ? 2 * a :
        rs->arrow_layout == RMGUI_SCROLL_ARROWS_END ? 0 : a;
    int dec = rs->arrow_layout == RMGUI_SCROLL_ARROWS_END ? length - 2 * a : 0;
    int inc = rs->arrow_layout == RMGUI_SCROLL_ARROWS_START ? a : length - a;

    bar->decrement = a ? axis_slice(full, horizontal, dec, a) : (rmgui_rect_t){0};
    bar->increment = a ? axis_slice(full, horizontal, inc, a) : (rmgui_rect_t){0};
    bar->track = axis_slice(full, horizontal, a ? start : 0, length - 2 * a);
    if ((self->states & RMGUI_STYLE_STATE_DISABLED) ||
        (bar->pressed == RMGUI_SCROLL_PART_DECREMENT && !same_rect(old_dec, bar->decrement)) ||
        (bar->pressed == RMGUI_SCROLL_PART_INCREMENT && !same_rect(old_inc, bar->increment)) ||
        ((bar->dragging || bar->pressed == RMGUI_SCROLL_PART_TRACK_BEFORE ||
          bar->pressed == RMGUI_SCROLL_PART_TRACK_AFTER) && !same_rect(old_track, bar->track))) {
        cancel_bar(bar);
        bar->hover = RMGUI_SCROLL_PART_NONE;
    }
    place_thumb(self, axis, rs->min_thumb_length);
}

void rmgui_scroll_layout(rmgui_scroll_t *self, int content_w, int content_h,
                         rmgui_rect_t outer)
{
    int width, height, thickness, x_bar, y_bar;
    rmgui_style_resolved_t rs;

    if (self == NULL) return;
    self->content_w = nonneg(content_w);
    self->content_h = nonneg(content_h);
    width = nonneg(outer.w);
    height = nonneg(outer.h);
    if (self->scale_percent < 1 || self->scale_percent > 400 || !width || !height ||
        metrics(self, &rs) != 0) {
        self->viewport_w = width;
        self->viewport_h = height;
        self->offset_x = self->offset_y = 0;
        clear_bar(&self->horizontal);
        clear_bar(&self->vertical);
        return;
    }
    thickness = scaled(RMGUI_SCROLL_BAR_WIDTH, self->scale_percent);
    x_bar = self->scrollbar == RMGUI_SCROLL_VISIBILITY_ALWAYS &&
            axis_enabled(self, RMGUI_SCROLL_AXES_X) && self->content_w > 0;
    y_bar = self->scrollbar == RMGUI_SCROLL_VISIBILITY_ALWAYS &&
            axis_enabled(self, RMGUI_SCROLL_AXES_Y) && self->content_h > 0;
    if (self->scrollbar == RMGUI_SCROLL_VISIBILITY_AUTOMATIC) {
        x_bar = axis_enabled(self, RMGUI_SCROLL_AXES_X) && self->content_w > width;
        y_bar = axis_enabled(self, RMGUI_SCROLL_AXES_Y) && self->content_h > height;
        if (y_bar && axis_enabled(self, RMGUI_SCROLL_AXES_X) &&
            self->content_w > nonneg(width - thickness)) x_bar = 1;
        if (x_bar && axis_enabled(self, RMGUI_SCROLL_AXES_Y) &&
            self->content_h > nonneg(height - thickness)) y_bar = 1;
    }
    self->viewport_w = nonneg(width - (y_bar ? thickness : 0));
    self->viewport_h = nonneg(height - (x_bar ? thickness : 0));
    self->offset_x = axis_enabled(self, RMGUI_SCROLL_AXES_X)
                         ? clamp_int(self->offset_x, 0, rmgui_scroll_max_offset(self, RMGUI_SCROLL_AXES_X)) : 0;
    self->offset_y = axis_enabled(self, RMGUI_SCROLL_AXES_Y)
                         ? clamp_int(self->offset_y, 0, rmgui_scroll_max_offset(self, RMGUI_SCROLL_AXES_Y)) : 0;
    if (x_bar && self->viewport_w > 0 && self->content_w > 0) {
        rmgui_rect_t full = {outer.x,
            clamp_int((int64_t)outer.y + self->viewport_h, INT_MIN, INT_MAX),
            self->viewport_w, nonneg(height - self->viewport_h)};
        layout_bar(self, RMGUI_SCROLL_AXES_X, full, &rs);
    } else clear_bar(&self->horizontal);
    if (y_bar && self->viewport_h > 0 && self->content_h > 0) {
        rmgui_rect_t full = {
            clamp_int((int64_t)outer.x + self->viewport_w, INT_MIN, INT_MAX),
            outer.y, nonneg(width - self->viewport_w), self->viewport_h};
        layout_bar(self, RMGUI_SCROLL_AXES_Y, full, &rs);
    } else clear_bar(&self->vertical);
}

int rmgui_scroll_set_offset(rmgui_scroll_t *self, rmgui_scroll_axes_t axis, int offset)
{
    int *stored, previous;
    rmgui_style_resolved_t rs;
    if (self == NULL || (axis != RMGUI_SCROLL_AXES_X && axis != RMGUI_SCROLL_AXES_Y))
        return 0;
    stored = axis == RMGUI_SCROLL_AXES_X ? &self->offset_x : &self->offset_y;
    previous = *stored;
    *stored = axis_enabled(self, axis)
                  ? clamp_int(offset, 0, rmgui_scroll_max_offset(self, axis)) : 0;
    if (*stored != previous && metrics(self, &rs) == 0)
        place_thumb(self, axis, rs.min_thumb_length);
    return *stored != previous;
}

static rmgui_scroll_part_t hit_test(const rmgui_scroll_bar_t *bar, int x, int y, int horizontal)
{
    if (rmgui__paint_contains(bar->decrement, x, y)) return RMGUI_SCROLL_PART_DECREMENT;
    if (rmgui__paint_contains(bar->increment, x, y)) return RMGUI_SCROLL_PART_INCREMENT;
    if (rmgui__paint_contains(bar->thumb, x, y)) return RMGUI_SCROLL_PART_THUMB;
    if (!rmgui__paint_contains(bar->track, x, y)) return RMGUI_SCROLL_PART_NONE;
    return (horizontal ? x < bar->thumb.x : y < bar->thumb.y)
        ? RMGUI_SCROLL_PART_TRACK_BEFORE : RMGUI_SCROLL_PART_TRACK_AFTER;
}

static int drag_offset(const rmgui_scroll_t *self, rmgui_scroll_axes_t axis, int pointer)
{
    const rmgui_scroll_bar_t *bar = axis == RMGUI_SCROLL_AXES_X ? &self->horizontal : &self->vertical;
    int origin = axis == RMGUI_SCROLL_AXES_X ? bar->track.x : bar->track.y;
    int current = axis == RMGUI_SCROLL_AXES_X ? self->offset_x : self->offset_y;
    int64_t start = axis == RMGUI_SCROLL_AXES_X
                        ? (int64_t)bar->thumb.x - bar->track.x
                        : (int64_t)bar->thumb.y - bar->track.y;
    int travel = axis == RMGUI_SCROLL_AXES_X ? bar->track.w - bar->thumb.w
                                              : bar->track.h - bar->thumb.h;
    int target;
    if (travel <= 0) return current;
    target = clamp_int((int64_t)pointer - origin - bar->drag_anchor, 0, travel);
    if (target == start) return current;
    return (int)((int64_t)target * rmgui_scroll_max_offset(self, axis) / travel);
}

static rmgui_input_result_t change_offset(rmgui_scroll_t *self, rmgui_scroll_axes_t axis,
                                         int offset)
{
    rmgui_input_result_t result = {0};
    result.consumed = result.captured = 1;
    if (rmgui_scroll_set_offset(self, axis, offset)) {
        result.kind = RMGUI_INPUT_RESULT_CHANGE;
        result.value = axis == RMGUI_SCROLL_AXES_X ? self->offset_x : self->offset_y;
        result.repaint = 1;
    }
    return result;
}

static int arrow_part(unsigned part)
{
    return part == RMGUI_SCROLL_PART_DECREMENT || part == RMGUI_SCROLL_PART_INCREMENT;
}

static int endpoint(const rmgui_scroll_t *self, rmgui_scroll_axes_t axis, unsigned part)
{
    int offset = axis == RMGUI_SCROLL_AXES_X ? self->offset_x : self->offset_y;
    int max = rmgui_scroll_max_offset(self, axis);
    return max == 0 || (part == RMGUI_SCROLL_PART_DECREMENT ? offset == 0 : offset == max);
}

static int update_hover(rmgui_scroll_bar_t *bar, unsigned hit,
                         const rmgui_style_resolved_t *rs)
{
    int changed = bar->hover != hit;
    bar->hover = (uint8_t)hit;
    if (arrow_part(bar->pressed) && hit != bar->pressed)
        bar->repeat_ms = rs->repeat_delay_ms;
    return changed;
}

rmgui_input_result_t rmgui_scroll_input(rmgui_scroll_t *self, const rmgui_input_t *in)
{
    rmgui_input_result_t result = {0};
    rmgui_scroll_bar_t *bar;
    rmgui_scroll_axes_t axis;
    rmgui_scroll_part_t hx, hy, hit;
    rmgui_style_resolved_t rs;
    int x_moved = 0, y_moved = 0, current, amount, pointer;

    if (self == NULL || in == NULL) return result;
    if (self->states & RMGUI_STYLE_STATE_DISABLED) {
        cancel_bar(&self->horizontal);
        cancel_bar(&self->vertical);
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS &&
            (hit_test(&self->horizontal, in->u.pointer.x, in->u.pointer.y, 1) ||
             hit_test(&self->vertical, in->u.pointer.x, in->u.pointer.y, 0))) {
            result.kind = RMGUI_INPUT_RESULT_REFUSED;
            result.consumed = 1;
        }
        return result;
    }
    if (metrics(self, &rs) != 0) return result;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_WHEEL:
        if (axis_enabled(self, RMGUI_SCROLL_AXES_X) && in->u.wheel.notches_x)
            x_moved = rmgui_scroll_set_offset(self, RMGUI_SCROLL_AXES_X,
                clamp_int((int64_t)self->offset_x +
                          (int64_t)in->u.wheel.notches_x * scaled(RMGUI_SCROLL_WHEEL_STEP, self->scale_percent),
                          0, INT_MAX));
        if (axis_enabled(self, RMGUI_SCROLL_AXES_Y) && in->u.wheel.notches_y)
            y_moved = rmgui_scroll_set_offset(self, RMGUI_SCROLL_AXES_Y,
                clamp_int((int64_t)self->offset_y +
                          (int64_t)in->u.wheel.notches_y * scaled(RMGUI_SCROLL_WHEEL_STEP, self->scale_percent),
                          0, INT_MAX));
        if (x_moved || y_moved) {
            result.kind = RMGUI_INPUT_RESULT_CHANGE;
            result.value = y_moved ? self->offset_y : self->offset_x;
            result.consumed = result.repaint = 1;
        }
        return result;
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_MOVE:
        hx = hit_test(&self->horizontal, in->u.pointer.x, in->u.pointer.y, 1);
        hy = hit_test(&self->vertical, in->u.pointer.x, in->u.pointer.y, 0);
        result.repaint = (uint8_t)(update_hover(&self->horizontal, hx, &rs) |
                                   update_hover(&self->vertical, hy, &rs));
        if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE) {
            if (!captured(&self->horizontal) && !captured(&self->vertical)) return result;
            axis = captured(&self->horizontal) ? RMGUI_SCROLL_AXES_X : RMGUI_SCROLL_AXES_Y;
            bar = axis_bar(self, axis);
            result.consumed = result.captured = 1;
            if (bar->dragging) {
                rmgui_input_result_t moved = change_offset(self, axis, drag_offset(self, axis,
                    axis == RMGUI_SCROLL_AXES_X ? in->u.pointer.x : in->u.pointer.y));
                moved.repaint |= result.repaint;
                return moved;
            }
            if (arrow_part(bar->pressed)) {
                if (endpoint(self, axis, bar->pressed)) bar->repeat_ms = 0;
                else if (bar->hover == bar->pressed && !bar->repeat_ms)
                    bar->repeat_ms = rs.repeat_delay_ms;
            }
            return result;
        }
        if (captured(&self->horizontal) || captured(&self->vertical)) return result;
        axis = hx != RMGUI_SCROLL_PART_NONE ? RMGUI_SCROLL_AXES_X : RMGUI_SCROLL_AXES_Y;
        hit = hx != RMGUI_SCROLL_PART_NONE ? hx : hy;
        if (hit == RMGUI_SCROLL_PART_NONE) return result;
        bar = axis_bar(self, axis);
        if (arrow_part(hit) && endpoint(self, axis, hit)) {
            result.kind = RMGUI_INPUT_RESULT_REFUSED;
            result.consumed = 1;
            return result;
        }
        cancel_bar(&self->horizontal);
        cancel_bar(&self->vertical);
        bar->pressed = (uint8_t)hit;
        pointer = axis == RMGUI_SCROLL_AXES_X ? in->u.pointer.x : in->u.pointer.y;
        current = axis == RMGUI_SCROLL_AXES_X ? self->offset_x : self->offset_y;
        if (arrow_part(hit)) {
            amount = hit == RMGUI_SCROLL_PART_DECREMENT ? -rs.step_size : rs.step_size;
            result = change_offset(self, axis, clamp_int((int64_t)current + amount, 0, INT_MAX));
            bar->repeat_ms = endpoint(self, axis, hit) ? 0 : rs.repeat_delay_ms;
        } else if (hit != RMGUI_SCROLL_PART_THUMB && rs.track_action == RMGUI_SCROLL_TRACK_PAGE) {
            amount = axis == RMGUI_SCROLL_AXES_X ? self->viewport_w : self->viewport_h;
            if (hit == RMGUI_SCROLL_PART_TRACK_BEFORE) amount = -amount;
            result = change_offset(self, axis, clamp_int((int64_t)current + amount, 0, INT_MAX));
        } else {
            bar->dragging = 1;
            bar->pressed = RMGUI_SCROLL_PART_THUMB;
            bar->drag_anchor = hit == RMGUI_SCROLL_PART_THUMB
                ? pointer - (axis == RMGUI_SCROLL_AXES_X ? bar->thumb.x : bar->thumb.y)
                : (axis == RMGUI_SCROLL_AXES_X ? bar->thumb.w : bar->thumb.h) / 2;
            result = change_offset(self, axis, drag_offset(self, axis, pointer));
        }
        result.repaint = 1;
        return result;
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        result.consumed = (uint8_t)(in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE &&
            (captured(&self->horizontal) || captured(&self->vertical)));
        result.repaint = (uint8_t)(captured(&self->horizontal) || captured(&self->vertical) ||
            self->horizontal.hover || self->vertical.hover);
        cancel_bar(&self->horizontal);
        cancel_bar(&self->vertical);
        self->horizontal.hover = self->vertical.hover = RMGUI_SCROLL_PART_NONE;
        return result;
    default:
        return result;
    }
}

int rmgui_scroll_step(rmgui_scroll_t *self, uint16_t dt_ms)
{
    rmgui_scroll_bar_t *bar;
    rmgui_scroll_axes_t axis;
    rmgui_style_resolved_t rs;
    uint16_t previous;
    uint32_t elapsed, count;
    int current, amount, changed;
    if (self == NULL || !dt_ms) return 0;
    if (self->states & RMGUI_STYLE_STATE_DISABLED) {
        changed = captured(&self->horizontal) || captured(&self->vertical);
        cancel_bar(&self->horizontal);
        cancel_bar(&self->vertical);
        return changed;
    }
    if (metrics(self, &rs) != 0) return 0;
    axis = captured(&self->horizontal) ? RMGUI_SCROLL_AXES_X : RMGUI_SCROLL_AXES_Y;
    bar = axis_bar(self, axis);
    if (!arrow_part(bar->pressed) || bar->hover != bar->pressed || !bar->repeat_ms) return 0;
    previous = bar->repeat_ms;
    if (endpoint(self, axis, bar->pressed)) {
        bar->repeat_ms = 0;
        return 1;
    }
    if (dt_ms < previous) {
        bar->repeat_ms = (uint16_t)(previous - dt_ms);
        return 1;
    }
    elapsed = (uint32_t)dt_ms - previous;
    count = 1u + elapsed / rs.repeat_interval_ms;
    bar->repeat_ms = (uint16_t)(rs.repeat_interval_ms - elapsed % rs.repeat_interval_ms);
    current = axis == RMGUI_SCROLL_AXES_X ? self->offset_x : self->offset_y;
    amount = bar->pressed == RMGUI_SCROLL_PART_DECREMENT ? -rs.step_size : rs.step_size;
    changed = rmgui_scroll_set_offset(self, axis,
        clamp_int((int64_t)current + (int64_t)count * amount, 0, INT_MAX));
    if (endpoint(self, axis, bar->pressed)) bar->repeat_ms = 0;
    return changed || previous != bar->repeat_ms;
}

static rmgui_style_states_t part_states(const rmgui_scroll_t *self,
    const rmgui_scroll_bar_t *bar, rmgui_scroll_axes_t axis, unsigned part,
    const rmgui_style_resolved_t *rs)
{
    unsigned states = (unsigned)rs->states | self->states;
    states &= RMGUI_STYLE_STATE_DISABLED;
    if (!rmgui_scroll_max_offset(self, axis) ||
        (arrow_part(part) && endpoint(self, axis, part))) states |= RMGUI_STYLE_STATE_DISABLED;
    if (!(states & RMGUI_STYLE_STATE_DISABLED)) {
        if (bar->hover == part || (part == RMGUI_SCROLL_PART_TRACK_BEFORE &&
            bar->hover == RMGUI_SCROLL_PART_TRACK_AFTER)) states |= RMGUI_STYLE_STATE_HOVER;
        if (bar->pressed == part ||
            (part == RMGUI_SCROLL_PART_TRACK_BEFORE && bar->pressed == RMGUI_SCROLL_PART_TRACK_AFTER) ||
            (part == RMGUI_SCROLL_PART_THUMB && bar->dragging))
            states |= RMGUI_STYLE_STATE_PRESSED;
    }
    return (rmgui_style_states_t)states;
}

static int skin(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                 rmgui_skin_part_t part, rmgui_style_states_t states,
                 rmgui_rect_t rect, rmgui_rect_t clip)
{
    if (rect.w > 0 && rect.h > 0 &&
        (part == RMGUI_SKIN_PART_THUMB_HORIZONTAL ||
         part == RMGUI_SKIN_PART_TRACK_HORIZONTAL)) {
        if (rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_SCROLLBAR, part, states,
            rect, clip, rs->skin_origin_x, rs->skin_origin_y)) return 1;
        part = part == RMGUI_SKIN_PART_THUMB_HORIZONTAL ?
            RMGUI_SKIN_PART_THUMB : RMGUI_SKIN_PART_TRACK;
    }
    return rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_SCROLLBAR, part, states, rect, clip,
                               rs->skin_origin_x, rs->skin_origin_y);
}

static void rounded_ink(rmgui_target_t *fb, rmgui_rect_t ink, rmgui_rect_t clip,
                        int radius, rmgui_color_t color)
{
    int row, inset = radius, d;
    radius = clamp_int(radius, 0, (ink.w < ink.h ? ink.w : ink.h) / 2);
    inset = radius;
    if (!radius) {
        rmgui__paint_rule_to(fb, ink.x, ink.y, ink.w, ink.h, clip, color);
        return;
    }
    for (row = 0; row < radius; ++row) {
        d = radius - row;
        while (inset > 0 && (int64_t)(radius - inset + 1) * (radius - inset + 1) +
               (int64_t)d * d <= (int64_t)radius * radius) --inset;
        rmgui__paint_rule_to(fb, ink.x + inset, ink.y + row, ink.w - 2 * inset, 1, clip, color);
        rmgui__paint_rule_to(fb, ink.x + inset, ink.y + ink.h - 1 - row,
                             ink.w - 2 * inset, 1, clip, color);
    }
    rmgui__paint_rule_to(fb, ink.x, ink.y + radius, ink.w, ink.h - 2 * radius, clip, color);
}

static void paint_arrow(rmgui_target_t *fb, const rmgui_scroll_t *self,
    const rmgui_scroll_bar_t *bar, rmgui_scroll_axes_t axis, unsigned part,
    rmgui_rect_t clip, const rmgui_style_resolved_t *rs)
{
    rmgui_rect_t r = part == RMGUI_SCROLL_PART_DECREMENT ? bar->decrement : bar->increment;
    rmgui_style_states_t states = part_states(self, bar, axis, part, rs);
    rmgui_color_t face = states & RMGUI_STYLE_STATE_DISABLED ? rs->arrow_disabled :
        states & RMGUI_STYLE_STATE_PRESSED ? rs->arrow_pressed :
        states & RMGUI_STYLE_STATE_HOVER ? rs->arrow_hover : rs->arrow;
    rmgui_color_t glyph = states & RMGUI_STYLE_STATE_DISABLED ? rs->glyph_disabled : rs->glyph;
    int horizontal = axis == RMGUI_SCROLL_AXES_X, i, span, face_painted;
    if (r.w <= 0 || r.h <= 0) return;
    face_painted = skin(fb, rs, part == RMGUI_SCROLL_PART_DECREMENT ? RMGUI_SKIN_PART_DECREMENT :
        RMGUI_SKIN_PART_INCREMENT, states, r, clip);
    if (!face_painted) {
        rmgui__paint_rule_to(fb, r.x, r.y, r.w, r.h, clip, face);
        rmgui__paint_outline_to(fb, r, clip, rs->border);
    }
    if (skin(fb, rs, horizontal ?
        (part == RMGUI_SCROLL_PART_DECREMENT ? RMGUI_SKIN_PART_ARROW_LEFT : RMGUI_SKIN_PART_ARROW_RIGHT) :
        (part == RMGUI_SCROLL_PART_DECREMENT ? RMGUI_SKIN_PART_ARROW_UP : RMGUI_SKIN_PART_ARROW_DOWN),
        states, r, clip) || face_painted)
        return;
    span = clamp_int((r.w < r.h ? r.w : r.h) / 2 - 2, 0, 3);
    for (i = 0; i < span; ++i) {
        int along = part == RMGUI_SCROLL_PART_DECREMENT ? i : -i;
        if (horizontal)
            rmgui__paint_rule_to(fb, r.x + r.w / 2 + along - (part == RMGUI_SCROLL_PART_DECREMENT ? 1 : 0),
                r.y + r.h / 2 - i, 1, 2 * i + 1, clip, glyph);
        else
            rmgui__paint_rule_to(fb, r.x + r.w / 2 - i,
                r.y + r.h / 2 + along - (part == RMGUI_SCROLL_PART_DECREMENT ? 1 : 0),
                2 * i + 1, 1, clip, glyph);
    }
}

static void paint_bar(rmgui_target_t *fb, const rmgui_scroll_t *self,
    const rmgui_scroll_bar_t *bar, rmgui_scroll_axes_t axis,
    rmgui_rect_t clip, const rmgui_style_resolved_t *rs, int legacy)
{
    int horizontal = axis == RMGUI_SCROLL_AXES_X;
    rmgui_rect_t ink = bar->thumb;
    rmgui_style_states_t states;
    rmgui_color_t thumb;
    int i, count, spacing, total;
    if (bar->track.w <= 0 || bar->track.h <= 0) return;
    states = part_states(self, bar, axis, RMGUI_SCROLL_PART_TRACK_BEFORE, rs);
    if (!skin(fb, rs, horizontal ? RMGUI_SKIN_PART_TRACK_HORIZONTAL :
              RMGUI_SKIN_PART_TRACK, states, bar->track, clip)) {
        rmgui__paint_rule_to(fb, bar->track.x, bar->track.y, bar->track.w, bar->track.h, clip, rs->background);
        rmgui__paint_outline_to(fb, bar->track, clip, rs->border);
    }
    states = part_states(self, bar, axis, RMGUI_SCROLL_PART_THUMB, rs);
    thumb = !legacy && (states & RMGUI_STYLE_STATE_DISABLED) ? rs->thumb_disabled :
        states & RMGUI_STYLE_STATE_PRESSED ? rs->thumb_pressed :
        states & RMGUI_STYLE_STATE_HOVER ? rs->thumb_hover : rs->thumb;
    if (!skin(fb, rs, horizontal ? RMGUI_SKIN_PART_THUMB_HORIZONTAL :
              RMGUI_SKIN_PART_THUMB, states, bar->thumb, clip)) {
        ink.x += horizontal ? 1 : 2;
        ink.y += horizontal ? 2 : 1;
        ink.w -= horizontal ? 2 : 4;
        ink.h -= horizontal ? 4 : 2;
        if (ink.w > 0 && ink.h > 0) {
            rounded_ink(fb, ink, clip, rs->thumb_radius, thumb);
            count = clamp_int(rs->grip_count, 0, 8);
            spacing = rs->grip_gap + 1;
            total = count ? (count - 1) * spacing + 1 : 0;
            for (i = 0; i < count; ++i) {
                rmgui_rect_t grip = horizontal
                    ? (rmgui_rect_t){ink.x + (ink.w - total) / 2 + i * spacing,
                        ink.y + (ink.h - rs->grip_length) / 2, 1, rs->grip_length}
                    : (rmgui_rect_t){ink.x + (ink.w - rs->grip_length) / 2,
                        ink.y + (ink.h - total) / 2 + i * spacing, rs->grip_length, 1};
                rmgui__paint_rule_to(fb, grip.x, grip.y, grip.w, grip.h,
                                     rmgui_rect_intersect(clip, ink), rs->grip);
            }
        }
    }
    paint_arrow(fb, self, bar, axis, RMGUI_SCROLL_PART_DECREMENT, clip, rs);
    paint_arrow(fb, self, bar, axis, RMGUI_SCROLL_PART_INCREMENT, clip, rs);
}

void rmgui_scroll_paint_styled_to(rmgui_target_t *fb, const rmgui_scroll_t *self,
                                 rmgui_rect_t clip, const rmgui_style_resolved_t *rs)
{
    if (fb == NULL || self == NULL || rs == NULL) return;
    paint_bar(fb, self, &self->horizontal, RMGUI_SCROLL_AXES_X, clip, rs, 0);
    paint_bar(fb, self, &self->vertical, RMGUI_SCROLL_AXES_Y, clip, rs, 0);
}

int rmgui_scroll_draw(const rmgui_ui_t *ui, const rmgui_scroll_t *scroll)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || scroll == NULL ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_SCROLLBAR, RMGUI_STYLE_STATE_NORMAL, &style) != 0)
        return -1;
    rmgui_scroll_paint_styled_to(ui->target, scroll, ui->clip, &style);
    return 0;
}

void rmgui_scroll_paint_to(rmgui_target_t *fb, const rmgui_scroll_t *self, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs;
    if (fb == NULL || self == NULL ||
        metrics_at(self, self->scale_percent > 0 ? self->scale_percent : 100, &rs) != 0) return;
    rs.background = (rmgui_color_t){25, 31, 40, 255};
    rs.border = (rmgui_color_t){76, 86, 105, 255};
    rs.thumb = rs.thumb_hover = rs.thumb_pressed = (rmgui_color_t){116, 132, 151, 255};
    paint_bar(fb, self, &self->horizontal, RMGUI_SCROLL_AXES_X, clip, &rs, 1);
    paint_bar(fb, self, &self->vertical, RMGUI_SCROLL_AXES_Y, clip, &rs, 1);
}

void rmgui_scroll_paint_styled(rmgui_fb_t *fb, const rmgui_scroll_t *self,
                              rmgui_rect_t clip, const rmgui_style_resolved_t *rs)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_scroll_paint_styled_to(&target, self, clip, rs);
}

void rmgui_scroll_paint(rmgui_fb_t *fb, const rmgui_scroll_t *self, rmgui_rect_t clip)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_scroll_paint_to(&target, self, clip);
}
