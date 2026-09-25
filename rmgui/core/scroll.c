/* scroll.c — the scroll model: vertical scrollbar geometry, wheel and
 * thumb/track input, and the scrollbar painter. */
#include "scroll.h"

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

int rmgui_scroll_max_offset(const rmgui_scroll_t *self)
{
    return self == NULL ? 0 : nonneg(self->content_h - self->viewport_h);
}

static void clear_bar(rmgui_scroll_t *self)
{
    self->bar_w = self->bar_h = 0;
    self->thumb_x = self->thumb_y = 0;
    self->thumb_w = self->thumb_h = 0;
    self->drag_y = 0;
}

void rmgui_scroll_layout(rmgui_scroll_t *self, int content_h, int viewport_h,
                         int track_x, int track_y, int track_h)
{
    int max_offset, thumb, travel;

    if (self == NULL) return;
    self->content_h = nonneg(content_h);
    self->viewport_h = nonneg(viewport_h);
    self->bar_x = track_x;
    self->bar_y = track_y;
    self->bar_w = RMGUI_SCROLL_BAR_WIDTH;
    self->bar_h = nonneg(track_h);
    max_offset = rmgui_scroll_max_offset(self);
    self->offset_y = clamp_int(self->offset_y, 0, max_offset);
    if (self->bar_h == 0 || self->viewport_h == 0 || self->content_h == 0) {
        clear_bar(self);
        return;
    }
    self->thumb_x = track_x;
    self->thumb_w = RMGUI_SCROLL_BAR_WIDTH;
    if (max_offset == 0) {
        if (self->scrollbar != RMGUI_SCROLL_VISIBILITY_ALWAYS) {
            clear_bar(self);
            return;
        }
        self->thumb_y = track_y;
        self->thumb_h = self->bar_h;
        self->drag_y = 0;
        return;
    }
    thumb = (int)((int64_t)self->bar_h * self->viewport_h / self->content_h);
    if (thumb < RMGUI_SCROLL_MIN_THUMB) thumb = RMGUI_SCROLL_MIN_THUMB;
    if (thumb > self->bar_h) thumb = self->bar_h;
    travel = self->bar_h - thumb;
    self->thumb_y = track_y + (int)((int64_t)travel * self->offset_y / max_offset);
    self->thumb_h = thumb;
}

int rmgui_scroll_set_offset(rmgui_scroll_t *self, int offset)
{
    int previous;

    if (self == NULL) return 0;
    previous = self->offset_y;
    self->offset_y = clamp_int(offset, 0, rmgui_scroll_max_offset(self));
    if (self->bar_w > 0 && self->bar_h > 0)
        rmgui_scroll_layout(self, self->content_h, self->viewport_h,
                            self->bar_x, self->bar_y, self->bar_h);
    return self->offset_y != previous;
}

static scroll_hit_t hit_test(const rmgui_scroll_t *self, int x, int y)
{
    if (self->bar_w <= 0 || self->bar_h <= 0 ||
        x < self->bar_x || x >= self->bar_x + self->bar_w ||
        y < self->bar_y || y >= self->bar_y + self->bar_h)
        return HIT_NONE;
    if (x >= self->thumb_x && x < self->thumb_x + self->thumb_w &&
        y >= self->thumb_y && y < self->thumb_y + self->thumb_h)
        return HIT_THUMB;
    return HIT_TRACK;
}

/* Offset for a pointer at `y` while the thumb is held `drag_anchor_y` below
 * its top: the thumb top follows the pointer, mapped linearly onto 0..max. */
static int drag_offset(const rmgui_scroll_t *self, int y)
{
    int travel = nonneg(self->bar_h - self->thumb_h);
    int target;

    if (travel == 0) return 0;
    target = clamp_int((int64_t)y - self->bar_y - self->drag_anchor_y, 0, travel);
    return (int)((int64_t)target * rmgui_scroll_max_offset(self) / travel);
}

static rmgui_input_result_t wheel(rmgui_scroll_t *self, int notches)
{
    rmgui_input_result_t result = {RMGUI_INPUT_RESULT_NONE, 0, 0, 0, 0};
    int64_t step = (int64_t)notches * RMGUI_SCROLL_WHEEL_STEP;

    if (self->axes == RMGUI_SCROLL_AXES_X) {
        int previous = self->offset_x;
        self->offset_x = clamp_int((int64_t)self->offset_x + step, 0,
                                   nonneg(self->content_w - self->viewport_w));
        if (self->offset_x == previous) return result;
        result.value = self->offset_x;
    } else {
        int64_t target = (int64_t)self->offset_y + step;
        if (!rmgui_scroll_set_offset(self, clamp_int(target, 0, rmgui_scroll_max_offset(self))))
            return result;
        result.value = self->offset_y;
    }
    result.kind = RMGUI_INPUT_RESULT_CHANGE;
    result.consumed = result.repaint = 1;
    return result;
}

static rmgui_input_result_t drag(rmgui_scroll_t *self, int y, rmgui_input_result_t result)
{
    result.consumed = 1;
    result.captured = (unsigned char)self->drag_y;
    if (rmgui_scroll_set_offset(self, drag_offset(self, y))) {
        result.kind = RMGUI_INPUT_RESULT_CHANGE;
        result.value = self->offset_y;
        result.repaint = 1;
    }
    return result;
}

rmgui_input_result_t rmgui_scroll_input(rmgui_scroll_t *self, const rmgui_input_t *in)
{
    rmgui_input_result_t result = {RMGUI_INPUT_RESULT_NONE, 0, 0, 0, 0};
    scroll_hit_t hit;

    if (self == NULL || in == NULL) return result;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_WHEEL:
        return wheel(self, in->u.wheel.notches);
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        hit = hit_test(self, in->u.pointer.x, in->u.pointer.y);
        if (hit == HIT_NONE) return result;
        self->drag_y = 1;
        self->drag_anchor_y = hit == HIT_THUMB ? in->u.pointer.y - self->thumb_y
                                               : self->thumb_h / 2;
        return drag(self, in->u.pointer.y, result);
    case RMGUI_INPUT_KIND_POINTER_MOVE:
        if (!self->drag_y) return result;
        return drag(self, in->u.pointer.y, result);
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (!self->drag_y) return result;
        self->drag_y = 0;
        result.consumed = in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE;
        return result;
    default:
        return result;
    }
}

void rmgui_scroll_paint(rmgui_fb_t *fb, const rmgui_scroll_t *self, rmgui_rect_t clip)
{
    static const rmgui_color_t track = {25, 31, 40, 255};
    static const rmgui_color_t edge = {76, 86, 105, 255};
    static const rmgui_color_t thumb = {116, 132, 151, 255};
    int x, y, w, h;

    if (fb == NULL || self == NULL || self->bar_w <= 0 || self->bar_h <= 0)
        return;
    x = self->bar_x;
    y = self->bar_y;
    w = self->bar_w;
    h = self->bar_h;
    rmgui__paint_rule(fb, x, y, w, h, clip, track);
    rmgui__paint_rule(fb, x, y, w, 1, clip, edge);
    if (h > 1) rmgui__paint_rule(fb, x, y + h - 1, w, 1, clip, edge);
    if (h > 2) {
        rmgui__paint_rule(fb, x, y + 1, 1, h - 2, clip, edge);
        if (w > 1) rmgui__paint_rule(fb, x + w - 1, y + 1, 1, h - 2, clip, edge);
    }
    if (self->thumb_w > 4 && self->thumb_h > 2)
        rmgui__paint_rule(fb, self->thumb_x + 2, self->thumb_y + 1,
                          self->thumb_w - 4, self->thumb_h - 2, clip, thumb);
}
