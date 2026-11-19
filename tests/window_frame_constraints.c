#include "rmgui/window_frame.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>

static const rmgui_rect_t START = {100, 100, 120, 80};
static const rmgui_rect_t BOUNDS = {0, 0, 500, 400};
static const rmgui_size_t MIN = {40, 30};

static void expect_rect(rmgui_rect_t got, rmgui_rect_t expected)
{
    assert(got.x == expected.x && got.y == expected.y);
    assert(got.w == expected.w && got.h == expected.h);
}

static void expect_resize(rmgui_window_frame_part_t part, int w, int h,
                          const rmgui_window_frame_constraints_t *constraints,
                          rmgui_rect_t expected)
{
    const rmgui_window_frame_proposal_t proposed = {INT64_MIN, INT64_MAX, w, h};
    rmgui_rect_t out;

    assert(rmgui_window_frame_constrain(part, START, &proposed, MIN, BOUNDS,
                                        constraints, &out) == 0);
    expect_rect(out, expected);
}

static void aspect_anchors(void)
{
    const rmgui_window_frame_constraints_t aspect = {.aspect_num = 6, .aspect_den = 4};
    const struct {
        rmgui_window_frame_part_t part;
        int x, y;
    } cases[] = {
        {RMGUI_WINDOW_FRAME_PART_RESIZE_L, 70, 100},
        {RMGUI_WINDOW_FRAME_PART_RESIZE_T, 100, 80},
        {RMGUI_WINDOW_FRAME_PART_RESIZE_R, 100, 100},
        {RMGUI_WINDOW_FRAME_PART_RESIZE_B, 100, 100},
        {RMGUI_WINDOW_FRAME_PART_RESIZE_LT, 70, 80},
        {RMGUI_WINDOW_FRAME_PART_RESIZE_RT, 100, 80},
        {RMGUI_WINDOW_FRAME_PART_RESIZE_LB, 70, 100},
        {RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 100, 100},
    };

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i)
        expect_resize(cases[i].part, 150, 100, &aspect,
                      (rmgui_rect_t){cases[i].x, cases[i].y, 150, 100});
    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 121, 115, &aspect,
                  (rmgui_rect_t){100, 100, 171, 114});
    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 150, 110, &aspect,
                  (rmgui_rect_t){100, 100, 150, 100});
}

static void maximum_and_steps(void)
{
    const int widths[] = {162, 130, -2, 110, 130, 25};
    const int heights[] = {75, 395, 95};
    rmgui_window_frame_constraints_t c = {.max_size = {140, 100}};

    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_LT, 500, 500, &c,
                  (rmgui_rect_t){80, 80, 140, 100});
    c.width_steps = widths;
    c.width_step_count = sizeof widths / sizeof widths[0];
    c.height_steps = heights;
    c.height_step_count = sizeof heights / sizeof heights[0];
    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 120, 93, &c,
                  (rmgui_rect_t){100, 100, 110, 95});
    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 600, 600, &c,
                  (rmgui_rect_t){100, 100, 130, 95});
    c.max_size = (rmgui_size_t){600, 600};
    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 600, 600, &c,
                  (rmgui_rect_t){100, 100, 162, 95});
    c.max_size = (rmgui_size_t){20, 10};
    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 90, 90, &c,
                  (rmgui_rect_t){100, 100, 40, 30});
}

static void aspect_conflicts(void)
{
    const int widths[] = {153};
    const int heights[] = {88};
    rmgui_window_frame_constraints_t c = {
        .aspect_num = 2, .aspect_den = 1,
        .width_steps = widths, .width_step_count = 1,
        .height_steps = heights, .height_step_count = 1,
    };

    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 151, 91, &c,
                  (rmgui_rect_t){100, 100, 152, 76});
    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 122, 100, &c,
                  (rmgui_rect_t){100, 100, 176, 88});
    c.max_size.h = 70;
    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_R, 151, 0, &c,
                  (rmgui_rect_t){100, 100, 140, 70});
    c.aspect_num = 20;
    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 151, 91, &c,
                  (rmgui_rect_t){100, 100, 153, 70});
    c.aspect_den = 0;
    c.max_size.h = 0;
    expect_resize(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, 151, 91, &c,
                  (rmgui_rect_t){100, 100, 153, 88});
}

static void limits_and_refusals(void)
{
    const rmgui_window_frame_constraints_t large_ratio = {
        .aspect_num = INT_MAX, .aspect_den = INT_MAX - 1,
    };
    const rmgui_window_frame_proposal_t proposed = {INT64_MAX, INT64_MIN,
                                                  INT64_MAX, INT64_MAX};
    const rmgui_rect_t origin = {0, 0, 120, 80};
    const rmgui_rect_t huge = {0, 0, INT_MAX, INT_MAX};
    const rmgui_rect_t sentinel = {1, 2, 3, 4};
    rmgui_rect_t out = sentinel;

    assert(rmgui_window_frame_constrain(RMGUI_WINDOW_FRAME_PART_NONE, START, &proposed,
                                        MIN, BOUNDS, NULL, &out) == -1);
    expect_rect(out, sentinel);
    assert(rmgui_window_frame_constrain(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, START, &proposed,
                                        MIN, (rmgui_rect_t){0, 0, 0, 1}, NULL, &out) == -1);
    expect_rect(out, sentinel);
    assert(rmgui_window_frame_constrain(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, START, NULL,
                                        MIN, BOUNDS, NULL, &out) == -1);
    expect_rect(out, sentinel);
    assert(rmgui_window_frame_constrain(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, START, &proposed,
                                        MIN, (rmgui_rect_t){100, 100, INT_MAX, INT_MAX},
                                        NULL, &out) == -1);
    expect_rect(out, sentinel);
    assert(rmgui_window_frame_constrain(RMGUI_WINDOW_FRAME_PART_RESIZE_RB, origin, &proposed,
                                        MIN, huge, &large_ratio, &out) == 0);
    expect_rect(out, (rmgui_rect_t){0, 0, INT_MAX, INT_MAX - 1});
    assert(rmgui_window_frame_constrain(RMGUI_WINDOW_FRAME_PART_MOVE, START, &proposed,
                                        MIN, BOUNDS, &large_ratio, &out) == 0);
    expect_rect(out, (rmgui_rect_t){380, 0, 120, 80});
}

static rmgui_input_result_t drag_event(
    rmgui_window_frame_drag_t *drag, const rmgui_window_frame_window_t *window,
    const rmgui_window_frame_constraints_t *c, rmgui_input_kind_t kind, int x, int y,
    rmgui_rect_t *out)
{
    rmgui_input_t in = {.kind = kind, .u.pointer = {.x = x, .y = y}};
    return rmgui_window_frame_drag(drag, window, MIN,
                                   (rmgui_rect_t){INT_MIN, 0, INT_MAX, 300}, c, &in, out);
}

static void drag_integration(void)
{
    const int widths[] = {180, 240};
    const rmgui_window_frame_constraints_t c = {
        .aspect_num = 2, .aspect_den = 1,
        .width_steps = widths, .width_step_count = 2,
    };
    const rmgui_window_frame_constraints_t empty = {0};
    rmgui_window_frame_window_t window = {
        .frame = {INT_MIN, 50, 120, 80},
        .resize_r = {INT_MIN + 119, 60, 1, 50},
    };
    rmgui_window_frame_drag_t drag = {0};
    rmgui_rect_t out = window.frame, null_out;
    rmgui_input_result_t r;

    r = drag_event(&drag, &window, &c, RMGUI_INPUT_KIND_POINTER_PRESS, INT_MIN + 119, 70, &out);
    assert(r.captured && r.consumed && r.kind == RMGUI_INPUT_RESULT_NONE);
    expect_rect(out, window.frame);
    r = drag_event(&drag, &window, NULL, RMGUI_INPUT_KIND_POINTER_MOVE, INT_MAX, 70, &null_out);
    assert(r.captured && r.consumed && r.kind == RMGUI_INPUT_RESULT_CHANGE);
    expect_rect(null_out, (rmgui_rect_t){INT_MIN, 50, INT_MAX, 80});
    r = drag_event(&drag, &window, &empty, RMGUI_INPUT_KIND_POINTER_MOVE, INT_MAX, 70, &out);
    assert(r.kind == RMGUI_INPUT_RESULT_CHANGE);
    expect_rect(out, null_out);
    r = drag_event(&drag, &window, &c, RMGUI_INPUT_KIND_POINTER_MOVE, INT_MAX, 70, &out);
    assert(r.captured && r.kind == RMGUI_INPUT_RESULT_CHANGE && r.value == RMGUI_WINDOW_FRAME_PART_RESIZE_R);
    expect_rect(out, (rmgui_rect_t){INT_MIN, 50, 240, 120});
    window.frame = out;
    r = drag_event(&drag, &window, &c, RMGUI_INPUT_KIND_POINTER_RELEASE, INT_MIN + 149, 70, &out);
    assert(!r.captured && r.consumed && r.kind == RMGUI_INPUT_RESULT_CHANGE);
    expect_rect(out, (rmgui_rect_t){INT_MIN, 50, 180, 90});
}

int main(void)
{
    aspect_anchors();
    maximum_and_steps();
    aspect_conflicts();
    limits_and_refusals();
    drag_integration();
    puts("window frame drag constraints: anchoring, snapping, aspect and limits PASS");
    return 0;
}
