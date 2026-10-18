/* Scrollbar geometry, part capture, clock partitions and procedural pixels. */
#include "rmgui/rmgui.h"

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static rmgui_scroll_t scroll_new(const rmgui_style_snapshot_t *style, int scale,
                                  rmgui_scroll_axes_t axes)
{
    rmgui_scroll_t s = {0};
    s.style = style;
    s.scale_percent = scale;
    s.axes = axes;
    s.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
    return s;
}

static int equal_rect(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static rmgui_input_result_t pointer(rmgui_scroll_t *s, rmgui_input_kind_t kind, int x, int y)
{
    rmgui_input_t in = {0};
    in.kind = kind;
    in.u.pointer.x = x;
    in.u.pointer.y = y;
    return rmgui_scroll_input(s, &in);
}

static rmgui_input_result_t at(rmgui_scroll_t *s, rmgui_input_kind_t kind, rmgui_rect_t r)
{
    return pointer(s, kind, r.x + r.w / 2, r.y + r.h / 2);
}

static void legacy_geometry(void)
{
    for (int scale = 100; scale <= 200; scale += 100) {
        int k = scale / 100, view = 200 * k - 14 * k;
        rmgui_scroll_t s = scroll_new(NULL, scale, RMGUI_SCROLL_AXES_BOTH);
        s.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
        rmgui_scroll_layout(&s, 200 * k, 300 * k, (rmgui_rect_t){3, 5, 200 * k, 200 * k});
        assert(s.viewport_w == view && s.viewport_h == view);
        assert(equal_rect(s.horizontal.track, (rmgui_rect_t){3, 5 + view, view, 14 * k}));
        assert(equal_rect(s.vertical.track, (rmgui_rect_t){3 + view, 5, 14 * k, view}));
        assert(s.horizontal.thumb.w == view * view / (200 * k));
        assert(s.vertical.thumb.h == view * view / (300 * k));
        assert(rmgui_scroll_set_offset(&s, RMGUI_SCROLL_AXES_Y, 73 * k));
        assert(s.vertical.thumb.y == 5 + (view - s.vertical.thumb.h) * (73 * k) / (300 * k - view));
        assert(!s.horizontal.decrement.w && !s.vertical.increment.h);
        s.scrollbar = RMGUI_SCROLL_VISIBILITY_HIDDEN;
        rmgui_scroll_layout(&s, 200 * k, 300 * k, (rmgui_rect_t){3, 5, 200 * k, 200 * k});
        assert(s.viewport_w == 200 * k && s.viewport_h == 200 * k);
        assert(!s.horizontal.track.w && !s.vertical.track.h);
        s.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
        rmgui_scroll_layout(&s, 10, 10, (rmgui_rect_t){0, 0, 200 * k, 200 * k});
        assert(equal_rect(s.vertical.track, s.vertical.thumb));
        assert(equal_rect(s.horizontal.track, s.horizontal.thumb));
        rmgui_scroll_layout(&s, 0, 0, (rmgui_rect_t){0, 0, 200 * k, 200 * k});
        assert(!s.vertical.track.h && !s.horizontal.track.w);
        rmgui_scroll_layout(&s, 10, 10, (rmgui_rect_t){0, 0, 0, 0});
        assert(!s.viewport_w && !s.viewport_h);
    }
}

static void arrow_geometry(void)
{
    for (int scale = 100; scale <= 200; scale += 100)
        for (int layout = RMGUI_SCROLL_ARROWS_BOTH; layout <= RMGUI_SCROLL_ARROWS_END; ++layout)
            for (int axis = RMGUI_SCROLL_AXES_X; axis <= RMGUI_SCROLL_AXES_Y; ++axis) {
                rmgui_style_snapshot_t style = *rmgui_style_builtin();
                style.scrollbar.arrow_layout = (int16_t)layout;
                rmgui_scroll_t s = scroll_new(&style, scale, (rmgui_scroll_axes_t)axis);
                int a = 14 * scale / 100;
                for (int n = 1; n <= 61; ++n) {
                    rmgui_rect_t full = axis == RMGUI_SCROLL_AXES_X
                        ? (rmgui_rect_t){3, 5, n, 100} : (rmgui_rect_t){3, 5, 100, n};
                    rmgui_scroll_layout(&s, 2000, 2000, full);
                    rmgui_scroll_bar_t *bar = axis == RMGUI_SCROLL_AXES_X ? &s.horizontal : &s.vertical;
                    int size = a < (n - 1) / 2 ? a : (n - 1) / 2;
                    int origin = axis == RMGUI_SCROLL_AXES_X ? 3 : 5;
                    int track = axis == RMGUI_SCROLL_AXES_X ? bar->track.x : bar->track.y;
                    int lane = axis == RMGUI_SCROLL_AXES_X ? bar->track.w : bar->track.h;
                    int dec = axis == RMGUI_SCROLL_AXES_X ? bar->decrement.x : bar->decrement.y;
                    int inc = axis == RMGUI_SCROLL_AXES_X ? bar->increment.x : bar->increment.y;
                    assert(lane == n - 2 * size && lane >= 1);
                    assert(track == origin + (layout == RMGUI_SCROLL_ARROWS_START ? 2 * size :
                        layout == RMGUI_SCROLL_ARROWS_END ? 0 : size));
                    assert((axis == RMGUI_SCROLL_AXES_X ? s.viewport_w : s.viewport_h) == n);
                    if (size) {
                        assert(dec == origin + (layout == RMGUI_SCROLL_ARROWS_END ? n - 2 * size : 0));
                        assert(inc == origin + (layout == RMGUI_SCROLL_ARROWS_START ? size : n - size));
                        assert(dec + size <= inc);
                    } else assert(!bar->decrement.w && !bar->increment.h);
                }
            }
}

static void metric_refresh(void)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    style.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_START;
    style.scrollbar.min_thumb_length = 40;
    rmgui_scroll_t s = scroll_new(&style, 100, RMGUI_SCROLL_AXES_Y);
    rmgui_scroll_layout(&s, 100, 10000, (rmgui_rect_t){0, 0, 200, 500});
    assert(s.vertical.thumb.h == 40 && s.vertical.decrement.h == 14);
    assert(rmgui_scroll_set_offset(&s, RMGUI_SCROLL_AXES_Y, 13));
    style.scrollbar.min_thumb_length = 52;
    rmgui_scroll_layout(&s, 100, 10000, (rmgui_rect_t){0, 0, 200, 500});
    assert(s.vertical.thumb.h == 52 && s.offset_y == 13);
    s.scale_percent = 200;
    rmgui_scroll_layout(&s, 100, 10000, (rmgui_rect_t){0, 0, 200, 500});
    assert(s.vertical.thumb.h == 104 && s.vertical.decrement.h == 28 && s.offset_y == 13);
}

static void stationary_drag(void)
{
    for (int arrows = 0; arrows <= 3; ++arrows)
        for (int axis = RMGUI_SCROLL_AXES_X; axis <= RMGUI_SCROLL_AXES_Y; ++axis) {
            rmgui_style_snapshot_t style = *rmgui_style_builtin();
            style.scrollbar.arrow_layout = (int16_t)arrows;
            rmgui_scroll_t s = scroll_new(&style, 100, (rmgui_scroll_axes_t)axis);
            rmgui_scroll_layout(&s, 1000, 1000, (rmgui_rect_t){0, 0, 160, 160});
            assert(rmgui_scroll_set_offset(&s, (rmgui_scroll_axes_t)axis, 13));
            rmgui_scroll_bar_t *bar = axis == RMGUI_SCROLL_AXES_X ? &s.horizontal : &s.vertical;
            int x = bar->thumb.x + 2, y = bar->thumb.y + 2;
            int travel = axis == RMGUI_SCROLL_AXES_X ? bar->track.w - bar->thumb.w : bar->track.h - bar->thumb.h;
            int start = axis == RMGUI_SCROLL_AXES_X ? bar->thumb.x - bar->track.x : bar->thumb.y - bar->track.y;
            int max = rmgui_scroll_max_offset(&s, (rmgui_scroll_axes_t)axis);
            assert(start * max / travel != 13);
            rmgui_input_result_t r = pointer(&s, RMGUI_INPUT_KIND_POINTER_PRESS, x, y);
            assert(r.captured && bar->dragging);
            for (int i = 0; i < 4; ++i) {
                r = pointer(&s, RMGUI_INPUT_KIND_POINTER_MOVE, x, y);
                assert(r.kind == RMGUI_INPUT_RESULT_NONE);
                assert((axis == RMGUI_SCROLL_AXES_X ? s.offset_x : s.offset_y) == 13);
            }
            assert(!rmgui_scroll_step(&s, 65535));
            r = pointer(&s, RMGUI_INPUT_KIND_POINTER_MOVE,
                x + (axis == RMGUI_SCROLL_AXES_X), y + (axis == RMGUI_SCROLL_AXES_Y));
            assert(r.kind == RMGUI_INPUT_RESULT_CHANGE && r.value == (start + 1) * max / travel);
            (void)pointer(&s, RMGUI_INPUT_KIND_POINTER_RELEASE, x, y);
            assert(!bar->dragging && !bar->pressed);
        }
}

static rmgui_scroll_t held(const rmgui_style_snapshot_t *style)
{
    rmgui_scroll_t s = scroll_new(style, 100, RMGUI_SCROLL_AXES_BOTH);
    rmgui_scroll_layout(&s, 100000, 100000, (rmgui_rect_t){0, 0, 200, 200});
    assert(at(&s, RMGUI_INPUT_KIND_POINTER_PRESS, s.horizontal.increment).captured);
    assert(s.offset_x == style->scrollbar.step_size);
    return s;
}

static void repeat_and_capture(void)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    style.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_BOTH;
    rmgui_scroll_t a = held(&style), b = a;
    assert(!rmgui_scroll_step(NULL, 100));
    assert(!rmgui_scroll_step(&a, 0));
    assert(rmgui_scroll_step(&a, 399) && a.offset_x == 30 && a.horizontal.repeat_ms == 1);
    assert(rmgui_scroll_step(&a, 1) && a.offset_x == 60 && a.horizontal.repeat_ms == 60);
    assert(rmgui_scroll_step(&a, 59) && a.offset_x == 60 && a.horizontal.repeat_ms == 1);
    assert(rmgui_scroll_step(&a, 1) && a.offset_x == 90 && a.horizontal.repeat_ms == 60);
    a = b;
    assert(rmgui_scroll_step(&a, 1000));
    for (int i = 0; i < 10; ++i) assert(rmgui_scroll_step(&b, 100));
    assert(a.offset_x == b.offset_x && a.horizontal.repeat_ms == b.horizontal.repeat_ms);
    a = held(&style);
    assert(rmgui_scroll_step(&a, 65535));
    assert(a.offset_x == 30 * (2 + (65535 - 400) / 60));
    a = held(&style);
    (void)at(&a, RMGUI_INPUT_KIND_POINTER_PRESS, a.vertical.increment);
    assert(a.horizontal.pressed == RMGUI_SCROLL_PART_INCREMENT && !a.vertical.pressed);
    rmgui_scroll_layout(&a, 100000, 100000, (rmgui_rect_t){0, 0, 200, 200});
    assert(a.horizontal.pressed == RMGUI_SCROLL_PART_INCREMENT);
    (void)pointer(&a, RMGUI_INPUT_KIND_POINTER_MOVE, -1, -1);
    assert(a.horizontal.repeat_ms == 400 && !rmgui_scroll_step(&a, 1000));
    (void)at(&a, RMGUI_INPUT_KIND_POINTER_MOVE, a.horizontal.increment);
    assert(rmgui_scroll_step(&a, 399) && a.offset_x == 30);
    assert(rmgui_scroll_step(&a, 1) && a.offset_x == 60);
    (void)pointer(&a, RMGUI_INPUT_KIND_POINTER_LEAVE, 0, 0);
    assert(!a.horizontal.pressed && !a.horizontal.repeat_ms);
    a = held(&style);
    a.states = RMGUI_STYLE_STATE_DISABLED;
    assert(rmgui_scroll_step(&a, 1) && !a.horizontal.pressed);
    assert(at(&a, RMGUI_INPUT_KIND_POINTER_PRESS, a.horizontal.increment).kind == RMGUI_INPUT_RESULT_REFUSED);
    a = held(&style);
    rmgui_scroll_layout(&a, 100000, 100000, (rmgui_rect_t){1, 0, 200, 200});
    assert(!a.horizontal.pressed && !a.horizontal.repeat_ms);
    a = held(&style);
    a.scrollbar = RMGUI_SCROLL_VISIBILITY_HIDDEN;
    rmgui_scroll_layout(&a, 100000, 100000, (rmgui_rect_t){0, 0, 200, 200});
    assert(!a.horizontal.pressed);
    a = held(&style);
    assert(rmgui_scroll_set_offset(&a, RMGUI_SCROLL_AXES_X,
        rmgui_scroll_max_offset(&a, RMGUI_SCROLL_AXES_X) - 10));
    b = a;
    (void)rmgui_scroll_step(&a, 1000);
    for (int i = 0; i < 10; ++i) (void)rmgui_scroll_step(&b, 100);
    assert(a.offset_x == b.offset_x && !a.horizontal.repeat_ms && !b.horizontal.repeat_ms);
    assert(a.horizontal.pressed == RMGUI_SCROLL_PART_INCREMENT);
    assert(!rmgui_scroll_step(&a, 1000));
    (void)pointer(&a, RMGUI_INPUT_KIND_POINTER_RELEASE, 0, 0);
    assert(!a.horizontal.pressed);
}

static void actions(void)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    style.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_BOTH;
    style.scrollbar.step_size = 7;
    style.scrollbar.track_action = RMGUI_SCROLL_TRACK_PAGE;
    rmgui_scroll_t s = scroll_new(&style, 100, RMGUI_SCROLL_AXES_BOTH);
    rmgui_scroll_layout(&s, 1000, 1000, (rmgui_rect_t){0, 0, 200, 200});
    assert(at(&s, RMGUI_INPUT_KIND_POINTER_PRESS, s.horizontal.decrement).kind == RMGUI_INPUT_RESULT_REFUSED);
    assert(!s.horizontal.pressed);
    int x = s.horizontal.increment.x + s.horizontal.increment.w;
    assert(!pointer(&s, RMGUI_INPUT_KIND_POINTER_PRESS, x, s.horizontal.increment.y).consumed);
    assert(at(&s, RMGUI_INPUT_KIND_POINTER_PRESS, s.horizontal.increment).value == 7);
    (void)pointer(&s, RMGUI_INPUT_KIND_POINTER_RELEASE, 0, 0);
    int view = s.viewport_w;
    rmgui_input_result_t r = pointer(&s, RMGUI_INPUT_KIND_POINTER_PRESS,
        s.horizontal.track.x + s.horizontal.track.w - 1, s.horizontal.track.y + 2);
    assert(r.value == view + 7 && r.captured && !s.horizontal.dragging);
    assert(s.horizontal.pressed == RMGUI_SCROLL_PART_TRACK_AFTER && !rmgui_scroll_step(&s, 1000));
    (void)pointer(&s, RMGUI_INPUT_KIND_POINTER_RELEASE, 0, 0);
    r = pointer(&s, RMGUI_INPUT_KIND_POINTER_PRESS, s.horizontal.track.x, s.horizontal.track.y + 2);
    assert(r.value == 7 && s.horizontal.pressed == RMGUI_SCROLL_PART_TRACK_BEFORE);
    (void)pointer(&s, RMGUI_INPUT_KIND_POINTER_RELEASE, 0, 0);
    rmgui_input_t wheel = {0};
    wheel.kind = RMGUI_INPUT_KIND_WHEEL;
    wheel.u.wheel.notches_x = wheel.u.wheel.notches_y = 1;
    r = rmgui_scroll_input(&s, &wheel);
    assert(r.value == 30 && s.offset_x == 37 && s.offset_y == 30);
    style.scrollbar.track_action = RMGUI_SCROLL_TRACK_JUMP;
    r = pointer(&s, RMGUI_INPUT_KIND_POINTER_PRESS,
        s.horizontal.track.x + s.horizontal.track.w - 1, s.horizontal.track.y + 2);
    assert(r.captured && s.horizontal.dragging && s.offset_x > 37);
}

static int inside(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static void legacy_pixels(void)
{
    rmgui_fb_t fb = {0};
    assert(rmgui_fb_alloc(&fb, 440, 440) == 0);
    for (int scale = 100; scale <= 200; scale += 100) {
        int k = scale / 100;
        rmgui_scroll_t s = scroll_new(NULL, scale, RMGUI_SCROLL_AXES_BOTH);
        rmgui_scroll_layout(&s, 1000, 1000, (rmgui_rect_t){3, 5, 200 * k, 200 * k});
        (void)rmgui_scroll_set_offset(&s, RMGUI_SCROLL_AXES_X, 13);
        (void)rmgui_scroll_set_offset(&s, RMGUI_SCROLL_AXES_Y, 71);
        rmgui_rect_t clip = {4, 6, 430, 425};
        rmgui_fb_clear(&fb, (rmgui_color_t){1, 2, 3, 255});
        rmgui_scroll_paint(&fb, &s, clip);
        for (int y = 0; y < fb.height; ++y)
            for (int x = 0; x < fb.width; ++x) {
                uint8_t expected[4] = {1, 2, 3, 255};
                for (int axis = 0; axis < 2; ++axis) {
                    rmgui_scroll_bar_t *bar = axis ? &s.vertical : &s.horizontal;
                    rmgui_rect_t t = bar->track, ink = bar->thumb;
                    if (!inside(clip, x, y) || !inside(t, x, y)) continue;
                    expected[0] = 25; expected[1] = 31; expected[2] = 40;
                    if (x == t.x || y == t.y || x == t.x + t.w - 1 || y == t.y + t.h - 1) {
                        expected[0] = 76; expected[1] = 86; expected[2] = 105;
                    }
                    ink.x += axis ? 2 : 1; ink.y += axis ? 1 : 2;
                    ink.w -= axis ? 4 : 2; ink.h -= axis ? 2 : 4;
                    if (inside(ink, x, y)) {
                        expected[0] = 116; expected[1] = 132; expected[2] = 151;
                    }
                }
                assert(!memcmp(fb.pixels + ((size_t)y * fb.width + x) * 4, expected, 4));
            }
    }
    rmgui_fb_free(&fb);
}

static void styled_pixels(void)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    style.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_START;
    style.scrollbar.thumb_radius = 4;
    style.scrollbar.grip_count = 3;
    style.scrollbar.min_thumb_length = 50;
    rmgui_scroll_t s = scroll_new(&style, 100, RMGUI_SCROLL_AXES_X);
    rmgui_scroll_layout(&s, 1000, 10, (rmgui_rect_t){0, 0, 200, 40});
    assert(s.horizontal.thumb.w == 50 && s.viewport_w == 200);
    rmgui_style_resolved_t rs;
    assert(!rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_SCROLLBAR,
        RMGUI_STYLE_STATE_NORMAL, 14, 100, &rs));
    rmgui_fb_t fb = {0};
    assert(!rmgui_fb_alloc(&fb, 200, 40));
    rmgui_fb_clear(&fb, (rmgui_color_t){1, 2, 3, 255});
    rmgui_scroll_paint_styled(&fb, &s, (rmgui_rect_t){0, 0, 200, 40}, &rs);
    int total = 2 * (rs.grip_gap + 1) + 1;
    int x = s.horizontal.thumb.x + 1 + (s.horizontal.thumb.w - 2 - total) / 2 + rs.grip_gap + 1;
    int y = s.horizontal.thumb.y + s.horizontal.thumb.h / 2;
    uint8_t *p = fb.pixels + ((size_t)y * fb.width + x) * 4;
    assert(p[0] == rs.grip.r && p[1] == rs.grip.g && p[2] == rs.grip.b);
    p = fb.pixels + ((size_t)(s.horizontal.thumb.y + 2) * fb.width + s.horizontal.thumb.x + 1) * 4;
    assert(p[0] == rs.background.r && p[1] == rs.background.g);
    rmgui_fb_free(&fb);
}

static void skin_and_field_face(void)
{
    uint8_t pixels[] = {17, 199, 211, 255};
    const rmgui_fb_t sheet = {1, 1, pixels};
    rmgui_skin_t declaration = {
        .source = {0, 0, 1, 1}, .tier_percent = 100,
        .target = RMGUI_SKIN_TARGET_SCROLLBAR, .part = RMGUI_SKIN_PART_THUMB,
        .mode = RMGUI_SKIN_TILE
    };
    const rmgui_skin_bound_t bound = {&declaration, &sheet};
    const rmgui_skin_binding_t binding = {&bound, 1};
    rmgui_scroll_t s = scroll_new(NULL, 100, RMGUI_SCROLL_AXES_X);
    rmgui_rect_t all = {0, 0, 120, 40};
    rmgui_scroll_layout(&s, 1000, 10, all);
    rmgui_style_resolved_t rs;
    rmgui_fb_t fb = {0};
    assert(!rmgui_fb_alloc(&fb, all.w, all.h));
    assert(!rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_SCROLLBAR,
        RMGUI_STYLE_STATE_NORMAL, 14, 100, &rs));
    rs.skin = &binding;
    rmgui_fb_clear(&fb, (rmgui_color_t){1, 2, 3, 255});
    rmgui_scroll_paint_styled(&fb, &s, all, &rs);
    int x = s.horizontal.thumb.x + 2, y = s.horizontal.thumb.y + 3;
    uint8_t *p = fb.pixels + ((size_t)y * fb.width + x) * 4;
    assert(!memcmp(p, pixels, 4));
    (void)pointer(&s, RMGUI_INPUT_KIND_POINTER_MOVE, x, y);
    rmgui_scroll_paint_styled(&fb, &s, all, &rs);
    assert(p[0] == rs.thumb_hover.r && p[1] == rs.thumb_hover.g && p[2] == rs.thumb_hover.b);
    declaration.target = RMGUI_SKIN_TARGET_TEXT_FIELD;
    declaration.part = RMGUI_SKIN_PART_FACE;
    assert(!rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_TEXT_FIELD,
        RMGUI_STYLE_STATE_NORMAL, 14, 100, &rs));
    rs.skin = &binding;
    rmgui_field_paint(&fb, NULL, &rs, all, all, NULL, NULL, RMGUI_FIELD_CARET_SHOWN);
    assert(!memcmp(fb.pixels, pixels, 4));
    rs.states = RMGUI_STYLE_STATE_DISABLED;
    rmgui_field_paint(&fb, NULL, &rs, all, all, NULL, NULL, RMGUI_FIELD_CARET_SHOWN);
    assert(fb.pixels[0] == rs.border.r && fb.pixels[1] == rs.border.g);
    rmgui_fb_free(&fb);
}

static int digest(void)
{
    rmgui_fb_t fb = {0};
    rmgui_rect_t all = {0, 0, 240, 180};
    uint32_t hash = 2166136261u;
    assert(!rmgui_fb_alloc(&fb, all.w, all.h));
    rmgui_fb_clear(&fb, (rmgui_color_t){3, 7, 11, 255});
    for (int layout = 0; layout <= 3; ++layout) {
        rmgui_style_snapshot_t style = *rmgui_style_builtin();
        style.scrollbar.arrow_layout = (int16_t)layout;
        style.scrollbar.thumb_radius = (int16_t)(layout * 2);
        style.scrollbar.grip_count = (int16_t)layout;
        rmgui_scroll_t s = scroll_new(&style, 100, RMGUI_SCROLL_AXES_X);
        rmgui_scroll_layout(&s, 900, 10, (rmgui_rect_t){5, layout * 42, 225, 36});
        (void)rmgui_scroll_set_offset(&s, RMGUI_SCROLL_AXES_X, layout * 71);
        rmgui_style_resolved_t rs;
        assert(!rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_SCROLLBAR,
            RMGUI_STYLE_STATE_NORMAL, 14, 100, &rs));
        rmgui_scroll_paint_styled(&fb, &s, all, &rs);
    }
    for (size_t i = 0; i < (size_t)all.w * all.h * 4; ++i) {
        hash ^= fb.pixels[i]; hash *= 16777619u;
    }
    rmgui_fb_free(&fb);
    printf("digest=%08lx\n", (unsigned long)hash);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--digest")) return digest();
    if (argc != 1) return 2;
    legacy_geometry();
    arrow_geometry();
    metric_refresh();
    stationary_drag();
    repeat_and_capture();
    actions();
    legacy_pixels();
    styled_pixels();
    skin_and_field_face();
    puts("scroll_parts: geometry, capture, stationary drag, repeat and pixels PASS");
    return 0;
}
