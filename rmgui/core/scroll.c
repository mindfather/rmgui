/* scroll.c — symmetric scrollbar layout, input and painting. */
#include "scroll.h"

#include <limits.h>
#include <stddef.h>

#include "paint_internal.h"

typedef enum { HIT_NONE, HIT_TRACK, HIT_THUMB } scroll_hit_t;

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

static void clear_bar(rmgui_scroll_bar_t *bar)
{
    *bar = (rmgui_scroll_bar_t){0};
}

static void place_thumb(rmgui_scroll_t *self, rmgui_scroll_axes_t axis)
{
    rmgui_scroll_bar_t *bar = axis == RMGUI_SCROLL_AXES_X ? &self->horizontal : &self->vertical;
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
    if (length < scaled(RMGUI_SCROLL_MIN_THUMB, self->scale_percent))
        length = scaled(RMGUI_SCROLL_MIN_THUMB, self->scale_percent);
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

void rmgui_scroll_layout(rmgui_scroll_t *self, int content_w, int content_h,
                         rmgui_rect_t outer)
{
    int width, height, thickness, x_bar, y_bar;

    if (self == NULL) return;
    self->content_w = nonneg(content_w);
    self->content_h = nonneg(content_h);
    width = nonneg(outer.w);
    height = nonneg(outer.h);
    if (self->scale_percent < 1 || self->scale_percent > 400 || !width || !height) {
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
        self->horizontal.track = (rmgui_rect_t){outer.x,
            clamp_int((int64_t)outer.y + self->viewport_h, INT_MIN, INT_MAX),
            self->viewport_w, nonneg(height - self->viewport_h)};
        place_thumb(self, RMGUI_SCROLL_AXES_X);
    } else clear_bar(&self->horizontal);
    if (y_bar && self->viewport_h > 0 && self->content_h > 0) {
        self->vertical.track = (rmgui_rect_t){
            clamp_int((int64_t)outer.x + self->viewport_w, INT_MIN, INT_MAX),
            outer.y, nonneg(width - self->viewport_w), self->viewport_h};
        place_thumb(self, RMGUI_SCROLL_AXES_Y);
    } else clear_bar(&self->vertical);
}

int rmgui_scroll_set_offset(rmgui_scroll_t *self, rmgui_scroll_axes_t axis, int offset)
{
    int *stored, previous;
    if (self == NULL || (axis != RMGUI_SCROLL_AXES_X && axis != RMGUI_SCROLL_AXES_Y))
        return 0;
    stored = axis == RMGUI_SCROLL_AXES_X ? &self->offset_x : &self->offset_y;
    previous = *stored;
    *stored = axis_enabled(self, axis)
                  ? clamp_int(offset, 0, rmgui_scroll_max_offset(self, axis)) : 0;
    if (*stored != previous) place_thumb(self, axis);
    return *stored != previous;
}

static scroll_hit_t hit_test(const rmgui_scroll_bar_t *bar, int x, int y)
{
    const rmgui_rect_t *track = &bar->track, *thumb = &bar->thumb;
    if (track->w <= 0 || track->h <= 0 || x < track->x || y < track->y ||
        (int64_t)x >= (int64_t)track->x + track->w ||
        (int64_t)y >= (int64_t)track->y + track->h)
        return HIT_NONE;
    if (x >= thumb->x && y >= thumb->y &&
        (int64_t)x < (int64_t)thumb->x + thumb->w &&
        (int64_t)y < (int64_t)thumb->y + thumb->h)
        return HIT_THUMB;
    return HIT_TRACK;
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

static rmgui_input_result_t drag(rmgui_scroll_t *self, rmgui_scroll_axes_t axis,
                                 int pointer)
{
    rmgui_input_result_t result = {0};
    result.consumed = result.captured = 1;
    if (rmgui_scroll_set_offset(self, axis, drag_offset(self, axis, pointer))) {
        result.kind = RMGUI_INPUT_RESULT_CHANGE;
        result.value = axis == RMGUI_SCROLL_AXES_X ? self->offset_x : self->offset_y;
        result.repaint = 1;
    }
    return result;
}

rmgui_input_result_t rmgui_scroll_input(rmgui_scroll_t *self, const rmgui_input_t *in)
{
    rmgui_input_result_t result = {0};
    rmgui_scroll_bar_t *bar;
    rmgui_scroll_axes_t axis;
    scroll_hit_t hit;
    int x_moved = 0, y_moved = 0;

    if (self == NULL || in == NULL) return result;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_WHEEL:
        if (self->scale_percent < 1 || self->scale_percent > 400) return result;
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
        if (self->horizontal.dragging || self->vertical.dragging) return result;
        hit = hit_test(&self->horizontal, in->u.pointer.x, in->u.pointer.y);
        axis = RMGUI_SCROLL_AXES_X;
        if (hit == HIT_NONE) {
            hit = hit_test(&self->vertical, in->u.pointer.x, in->u.pointer.y);
            axis = RMGUI_SCROLL_AXES_Y;
        }
        if (hit == HIT_NONE) return result;
        bar = axis == RMGUI_SCROLL_AXES_X ? &self->horizontal : &self->vertical;
        bar->dragging = 1;
        bar->drag_anchor = hit == HIT_THUMB
                               ? (axis == RMGUI_SCROLL_AXES_X
                                      ? in->u.pointer.x - bar->thumb.x
                                      : in->u.pointer.y - bar->thumb.y)
                               : (axis == RMGUI_SCROLL_AXES_X ? bar->thumb.w : bar->thumb.h) / 2;
        return drag(self, axis, axis == RMGUI_SCROLL_AXES_X
                                  ? in->u.pointer.x : in->u.pointer.y);
    case RMGUI_INPUT_KIND_POINTER_MOVE:
        if (self->horizontal.dragging) return drag(self, RMGUI_SCROLL_AXES_X, in->u.pointer.x);
        if (self->vertical.dragging) return drag(self, RMGUI_SCROLL_AXES_Y, in->u.pointer.y);
        return result;
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (!self->horizontal.dragging && !self->vertical.dragging) return result;
        self->horizontal.dragging = self->vertical.dragging = 0;
        result.consumed = in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE;
        return result;
    default:
        return result;
    }
}

static void paint_bar(rmgui_fb_t *fb, const rmgui_scroll_bar_t *bar,
                      rmgui_rect_t clip, int horizontal, rmgui_color_t track,
                      rmgui_color_t edge, rmgui_color_t thumb)
{
    int x = bar->track.x, y = bar->track.y, w = bar->track.w, h = bar->track.h;
    if (w <= 0 || h <= 0) return;
    rmgui__paint_rule(fb, x, y, w, h, clip, track);
    rmgui__paint_rule(fb, x, y, w, 1, clip, edge);
    if (h > 1) rmgui__paint_rule(fb, x, y + h - 1, w, 1, clip, edge);
    if (h > 2) {
        rmgui__paint_rule(fb, x, y + 1, 1, h - 2, clip, edge);
        if (w > 1) rmgui__paint_rule(fb, x + w - 1, y + 1, 1, h - 2, clip, edge);
    }
    if (horizontal) {
        if (bar->thumb.w > 2 && bar->thumb.h > 4)
            rmgui__paint_rule(fb, bar->thumb.x + 1, bar->thumb.y + 2,
                              bar->thumb.w - 2, bar->thumb.h - 4, clip, thumb);
    } else if (bar->thumb.w > 4 && bar->thumb.h > 2)
        rmgui__paint_rule(fb, bar->thumb.x + 2, bar->thumb.y + 1,
                          bar->thumb.w - 4, bar->thumb.h - 2, clip, thumb);
}

void rmgui_scroll_paint_colors(rmgui_fb_t *fb, const rmgui_scroll_t *self,
                               rmgui_rect_t clip, rmgui_color_t track,
                               rmgui_color_t outline, rmgui_color_t thumb)
{
    if (fb == NULL || self == NULL) return;
    paint_bar(fb, &self->horizontal, clip, 1, track, outline, thumb);
    paint_bar(fb, &self->vertical, clip, 0, track, outline, thumb);
}

void rmgui_scroll_paint(rmgui_fb_t *fb, const rmgui_scroll_t *self, rmgui_rect_t clip)
{
    static const rmgui_color_t track = {25, 31, 40, 255};
    static const rmgui_color_t edge = {76, 86, 105, 255};
    static const rmgui_color_t thumb = {116, 132, 151, 255};
    rmgui_scroll_paint_colors(fb, self, clip, track, edge, thumb);
}
