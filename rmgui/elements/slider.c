/* slider.c — the slider element. */
#include "slider_internal.h"

#include <limits.h>

#include "paint.h"
#include "paint_internal.h"
#include "skin.h"

/* The horizontal span the thumb's centre column travels. */
typedef struct {
    int64_t x, w;
} slider_track_t;

static slider_track_t slider_track(int thumb_width, rmgui_rect_t rect)
{
    slider_track_t track;

    track.x = (int64_t)rect.x + thumb_width / 2;
    track.w = (int64_t)rect.w - thumb_width;
    if (track.w < 0)
        track.w = 0;
    return track;
}

/* Exact floor(a * b / c) for a, c < 2^64 and b < 2^32 with a <= c, which is
 * the only shape the track mapping needs (the quotient is then < 2^32). */
__extension__ typedef unsigned __int128 slider_u128;
static uint64_t slider_scale(uint64_t a, uint64_t b, uint64_t c)
{
    return (uint64_t)(((slider_u128)a * b) / c);
}

/* maximum - minimum as an exact unsigned span (valid when minimum <= maximum). */
static uint64_t slider_span(int64_t minimum, int64_t maximum)
{
    return (uint64_t)maximum - (uint64_t)minimum;
}

/* The track column of `value`, clamped into [minimum, maximum]. */
static int64_t slider_column(slider_track_t track, int64_t minimum,
                             int64_t maximum, int64_t value)
{
    if (maximum <= minimum)
        return track.x;
    if (value < minimum)
        value = minimum;
    if (value > maximum)
        value = maximum;
    return track.x + (int64_t)slider_scale(slider_span(minimum, value),
                                          (uint64_t)track.w,
                                          slider_span(minimum, maximum));
}

static int clamp_int(int64_t value)
{
    return value > INT_MAX ? INT_MAX : value < INT_MIN ? INT_MIN : (int)value;
}

int rmgui_slider_init(rmgui_slider_t *self, int64_t minimum, int64_t maximum,
                      int64_t value)
{
    if (self == NULL || minimum >= maximum || value < minimum ||
        value > maximum)
        return -1;
    self->minimum = minimum;
    self->maximum = maximum;
    self->value = value;
    self->states = 0;
    self->capture = 0;
    return 0;
}

rmgui_size_t rmgui_slider_measure(const rmgui_style_resolved_t *rs)
{
    rmgui_size_t size = {0, 0};

    if (rs == NULL)
        return size;
    size.w = clamp_int(2 * (int64_t)rs->thumb_width);
    size.h = clamp_int((int64_t)(rs->thumb_width > rs->track_height
                                  ? rs->thumb_width : rs->track_height) + 4);
    return size;
}

rmgui_rect_t rmgui_slider_thumb_rect(const rmgui_slider_t *self,
                                     const rmgui_style_resolved_t *rs,
                                     rmgui_rect_t rect)
{
    rmgui_rect_t thumb = {0, 0, 0, 0};
    int64_t column;

    if (rs == NULL || self == NULL)
        return thumb;
    column = slider_column(slider_track(rs->thumb_width, rect), self->minimum,
                           self->maximum, self->value);
    thumb.x = clamp_int(column - rs->thumb_width / 2);
    thumb.y = clamp_int((int64_t)rect.y + 2);
    thumb.w = rs->thumb_width;
    thumb.h = rect.h > 4 ? rect.h - 4 : 0;
    return thumb;
}

void rmgui_slider_paint_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                        rmgui_rect_t rect, rmgui_rect_t clip,
                        const rmgui_slider_t *self, const int64_t *detents,
                        size_t detent_count)
{
    rmgui_rect_t visible;
    rmgui_rect_t thumb;
    slider_track_t track;
    int64_t column;
    int track_y;
    int track_x;
    size_t i;

    if (fb == NULL || rs == NULL || self == NULL ||
        (detents == NULL && detent_count != 0))
        return;
    visible = rmgui_rect_intersect(rect, clip);
    track = slider_track(rs->thumb_width, rect);
    track_x = clamp_int(track.x);
    track_y = clamp_int((int64_t)rect.y + ((int64_t)rect.h - rs->track_height) / 2);
    column = slider_column(track, self->minimum, self->maximum, self->value);
    if (!rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_SLIDER,
                          RMGUI_SKIN_PART_TRACK, rs->states,
                          (rmgui_rect_t){track_x, track_y, clamp_int(track.w), rs->track_height},
                          visible, rs->skin_origin_x, rs->skin_origin_y))
        rmgui__paint_rule_to(fb, track_x, track_y, clamp_int(track.w), rs->track_height,
                          visible, rs->background);
    if (!rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_SLIDER,
                          RMGUI_SKIN_PART_FILL, rs->states,
                          (rmgui_rect_t){track_x, track_y, clamp_int(column - track.x), rs->track_height},
                          visible, rs->skin_origin_x, rs->skin_origin_y))
        rmgui__paint_rule_to(fb, track_x, track_y, clamp_int(column - track.x),
                          rs->track_height, visible, rs->track_filled);
    for (i = 0; i < detent_count && self->minimum < self->maximum; ++i) {
        if (detents[i] < self->minimum || detents[i] > self->maximum)
            continue;
        rmgui__paint_rule_to(fb,
                          clamp_int(slider_column(track, self->minimum,
                                                  self->maximum, detents[i])),
                          track_y - 2, 1, rs->track_height + 4, visible, rs->tick);
    }
    thumb = rmgui_slider_thumb_rect(self, rs, rect);
    if (!rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_SLIDER,
                          RMGUI_SKIN_PART_THUMB, rs->states, thumb, visible,
                          rs->skin_origin_x, rs->skin_origin_y)) {
        rmgui__paint_rule_to(fb, thumb.x, thumb.y, thumb.w, thumb.h, visible, rs->thumb);
        rmgui__paint_outline_to(fb, thumb, visible, rs->border);
    }
}

void rmgui_slider_paint(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                        rmgui_rect_t rect, rmgui_rect_t clip,
                        const rmgui_slider_t *self, const int64_t *detents,
                        size_t detent_count)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_slider_paint_to(&target, rs, rect, clip, self, detents, detent_count);
}

/* The value pointer column `x` maps to, or the current value when the track
 * has no width. */
static int64_t slider_value_at(const rmgui_slider_t *self,
                               int thumb_width, rmgui_rect_t rect, int x)
{
    slider_track_t track = slider_track(thumb_width, rect);
    uint64_t range = slider_span(self->minimum, self->maximum);
    int64_t offset = (int64_t)x - track.x;
    uint64_t scaled;

    if (track.w <= 0)
        return self->value;
    if (offset < 0)
        offset = 0;
    if (offset > track.w)
        offset = track.w;
    /* (offset * range + w / 2) / w, rounded to nearest; never exceeds range. */
    scaled = (uint64_t)((((slider_u128)range * (uint64_t)offset) +
                         (uint64_t)track.w / 2) / (uint64_t)track.w);
    return (int64_t)((uint64_t)self->minimum + scaled);
}

/* The value `key` moves to, or the current value for a key the slider does
 * not use (*used = 0). */
/* value moved by `delta` steps (down when `down`), saturating at the range. */
static int64_t slider_move(const rmgui_slider_t *self, int down, uint64_t delta)
{
    if (down) {
        uint64_t room = slider_span(self->minimum, self->value);
        return delta >= room ? self->minimum
                             : (int64_t)((uint64_t)self->value - delta);
    } else {
        uint64_t room = slider_span(self->value, self->maximum);
        return delta >= room ? self->maximum
                             : (int64_t)((uint64_t)self->value + delta);
    }
}

static int64_t slider_value_for_key(const rmgui_slider_t *self,
                                    rmgui_input_key_t key, int *used)
{
    uint64_t range = slider_span(self->minimum, self->maximum);
    uint64_t page = range / 10 > 1 ? range / 10 : 1;
    int64_t value = self->value;

    *used = 1;
    switch (key) {
    case RMGUI_INPUT_KEY_LEFT:
    case RMGUI_INPUT_KEY_DOWN: value = slider_move(self, 1, 1); break;
    case RMGUI_INPUT_KEY_RIGHT:
    case RMGUI_INPUT_KEY_UP: value = slider_move(self, 0, 1); break;
    case RMGUI_INPUT_KEY_PAGE_DOWN: value = slider_move(self, 1, page); break;
    case RMGUI_INPUT_KEY_PAGE_UP: value = slider_move(self, 0, page); break;
    case RMGUI_INPUT_KEY_HOME: value = self->minimum; break;
    case RMGUI_INPUT_KEY_END: value = self->maximum; break;
    default: *used = 0; break;
    }
    return value;
}

static void set_state(rmgui_slider_t *self, unsigned state, int on)
{
    if (on)
        self->states = (uint8_t)(self->states | state);
    else
        self->states = (uint8_t)(self->states & ~state);
}

static void slider_pointer(rmgui_slider_t *self,
                           int thumb_width, rmgui_rect_t rect,
                           const rmgui_input_t *in, int enabled,
                           rmgui_input_result_t *res)
{
    int x = in->u.pointer.x;
    int inside = rmgui__paint_contains(rect, x, in->u.pointer.y);

    set_state(self, RMGUI_STYLE_STATE_HOVER, inside);
    res->consumed = (uint8_t)(inside || self->capture);
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && inside && !enabled)
        res->kind = RMGUI_INPUT_RESULT_REFUSED;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && inside && enabled)
        self->capture = 1;
    if (!self->capture)
        return;
    self->value = slider_value_at(self, thumb_width, rect, x);
    if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE)
        self->capture = 0;
}

rmgui_input_result_t rmgui__slider_input(rmgui_slider_t *self, int thumb_width,
                                       rmgui_rect_t rect, const rmgui_input_t *in)
{
    rmgui_input_result_t res = {0};
    uint8_t before_states;
    int64_t before_value;
    int enabled;
    int used;

    if (self == NULL || in == NULL ||
        self->minimum >= self->maximum || self->value < self->minimum ||
        self->value > self->maximum)
        return res;
    before_states = self->states;
    before_value = self->value;
    enabled = (self->states & RMGUI_STYLE_STATE_DISABLED) == 0;
    if (!enabled)
        self->capture = 0;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        slider_pointer(self, thumb_width, rect, in, enabled, &res);
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        set_state(self, RMGUI_STYLE_STATE_HOVER, 0);
        self->capture = 0;
        break;
    case RMGUI_INPUT_KIND_KEY:
        if (!enabled)
            break;
        self->value = slider_value_for_key(self, in->u.key.key, &used);
        res.consumed = (uint8_t)used;
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        set_state(self, RMGUI_STYLE_STATE_FOCUSED,
                  in->kind == RMGUI_INPUT_KIND_FOCUS_IN);
        res.consumed = 1;
        break;
    default:
        break;
    }
    set_state(self, RMGUI_STYLE_STATE_PRESSED,
              self->capture && (self->states & RMGUI_STYLE_STATE_HOVER) != 0);
    if (self->value != before_value) {
        res.kind = RMGUI_INPUT_RESULT_CHANGE;
        res.value = self->value;
    }
    res.captured = self->capture;
    res.repaint = self->states != before_states || self->value != before_value;
    return res;
}

rmgui_input_result_t rmgui_slider_input(rmgui_slider_t *self,
                                        const rmgui_style_resolved_t *rs,
                                        rmgui_rect_t rect,
                                        const rmgui_input_t *in)
{
    if (!rs) return (rmgui_input_result_t){0};
    return rmgui__slider_input(self, rs->thumb_width, rect, in);
}
