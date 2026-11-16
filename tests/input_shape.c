/* Raw rect-only input captures and clicks a transparent corner; filtering
 * must distinguish it while preserving normal capture and key semantics. */
#include "rmgui/rmgui.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static rmgui_input_result_t button_event(rmgui_button_t *button,
                                        const rmgui_mask_t *mask,
                                        rmgui_rect_t rect,
                                        rmgui_input_kind_t kind, int x, int y)
{
    rmgui_input_t in = {0}, out;
    in.kind = kind;
    in.u.pointer.x = x;
    in.u.pointer.y = y;
    rmgui_input_shape(mask, rect, &in, &out);
    return rmgui_button_input(button, rect, &out);
}

static void test_button_and_choice(void)
{
    rmgui_mask_t mask = {0, 0, NULL};
    rmgui_rect_t rect = {10, 20, 10, 10};
    rmgui_button_t button = {0, 0}, raw = {0, 0};
    rmgui_choice_t choice;
    rmgui_input_t in = {0}, out;
    rmgui_input_result_t result;

    assert(rmgui_mask_alloc(&mask, 5, 5) == 0);
    assert(rmgui_mask_ellipse(&mask) == 0);
    assert(!rmgui_mask_hit(&mask, rect, 10, 20));
    assert(rmgui_mask_hit(&mask, rect, 15, 25));
    assert(button_event(&raw, NULL, rect, RMGUI_INPUT_KIND_POINTER_PRESS, 10, 20).captured);
    assert(button_event(&raw, NULL, rect, RMGUI_INPUT_KIND_POINTER_RELEASE, 10, 20).kind == RMGUI_INPUT_RESULT_ACTIVATE);
    result = button_event(&button, &mask, rect, RMGUI_INPUT_KIND_POINTER_PRESS, 10, 20);
    assert(!result.captured && !result.consumed && !button.capture);
    assert(button_event(&button, &mask, rect, RMGUI_INPUT_KIND_POINTER_RELEASE, 10, 20).kind == RMGUI_INPUT_RESULT_NONE);
    (void)button_event(&button, &mask, rect, RMGUI_INPUT_KIND_POINTER_MOVE, 15, 25);
    assert(button.states & RMGUI_STYLE_STATE_HOVER);
    (void)button_event(&button, &mask, rect, RMGUI_INPUT_KIND_POINTER_MOVE, 10, 20);
    assert(!(button.states & RMGUI_STYLE_STATE_HOVER));
    assert(button_event(&button, &mask, rect, RMGUI_INPUT_KIND_POINTER_PRESS, 15, 25).captured);
    result = button_event(&button, &mask, rect, RMGUI_INPUT_KIND_POINTER_MOVE, 10, 20);
    assert(result.captured && result.consumed);
    assert(!(button.states & (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED)));
    result = button_event(&button, &mask, rect, RMGUI_INPUT_KIND_POINTER_RELEASE, 10, 20);
    assert(result.kind == RMGUI_INPUT_RESULT_NONE && !result.captured);
    assert(button_event(&button, &mask, rect, RMGUI_INPUT_KIND_POINTER_PRESS, 15, 25).captured);
    assert(button_event(&button, &mask, rect, RMGUI_INPUT_KIND_POINTER_RELEASE, 15, 25).kind == RMGUI_INPUT_RESULT_ACTIVATE);

    /* Choice stores the held option index rather than a Boolean capture;
     * treating a filtered release as LEAVE would incorrectly drop capture
     * during the move, and rect-only release would toggle the option. */
    assert(rmgui_choice_init(&choice, RMGUI_CHOICE_KIND_CHECK, 1, (uint8_t[1]){0}, 1) == 0);
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    in.u.pointer.x = 10;
    in.u.pointer.y = 20;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(!rmgui_choice_input(&choice, &rect, &out).captured);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(rmgui_choice_input(&choice, &rect, &out).kind == RMGUI_INPUT_RESULT_NONE);
    assert(choice.selected[0] == 0 && choice.hover == RMGUI_CHOICE_NONE);
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    in.u.pointer.x = 15;
    in.u.pointer.y = 25;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(rmgui_choice_input(&choice, &rect, &out).captured);
    assert(choice.hover == 0 && choice.pressed == 0);
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
    in.u.pointer.x = 10;
    in.u.pointer.y = 20;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(rmgui_choice_input(&choice, &rect, &out).captured);
    assert(choice.hover == RMGUI_CHOICE_NONE && choice.pressed == 0);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    rmgui_input_shape(&mask, rect, &in, &out);
    result = rmgui_choice_input(&choice, &rect, &out);
    assert(!result.captured && result.kind == RMGUI_INPUT_RESULT_NONE && choice.selected[0] == 0);
    /* The unfiltered consumer really does toggle this corner. */
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    assert(rmgui_choice_input(&choice, &rect, &in).captured);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_choice_input(&choice, &rect, &in).kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(choice.selected[0] == 1);
    rmgui_mask_free(&mask);
}

static void test_unchanged_and_boundaries(void)
{
    rmgui_mask_t mask = {0, 0, NULL};
    rmgui_rect_t rect = {INT_MIN, INT_MAX, INT_MAX, 1};
    rmgui_input_t in = {0}, out;
    rmgui_button_t button = {0, 0};
    const rmgui_input_kind_t unchanged[] = {
        RMGUI_INPUT_KIND_POINTER_LEAVE, RMGUI_INPUT_KIND_KEY,
        RMGUI_INPUT_KIND_TEXT, RMGUI_INPUT_KIND_FOCUS_IN,
        RMGUI_INPUT_KIND_FOCUS_OUT
    };
    assert(rmgui_mask_alloc(&mask, 1, 1) == 0);
    /* A universal INT_MIN sentinel is inside this rect; rect.x - 1
     * overflows. The exclusive right edge remains representable. */
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    in.u.pointer.x = INT_MIN;
    in.u.pointer.y = INT_MAX;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(out.u.pointer.x == -1 && out.u.pointer.y == INT_MAX);
    assert(!rmgui_button_input(&button, rect, &out).captured);
    rect = (rmgui_rect_t){INT_MAX, INT_MIN, 1, INT_MAX};
    in.u.pointer.x = INT_MAX;
    in.u.pointer.y = INT_MIN;
    rmgui_input_shape(&mask, rect, &in, &in);
    assert(in.u.pointer.x == INT_MAX - 1 && in.u.pointer.y == INT_MIN);
    assert(!rmgui_button_input(&button, rect, &in).captured);
    rect = (rmgui_rect_t){2, 3, 4, 5};
    in.kind = RMGUI_INPUT_KIND_WHEEL;
    in.u.wheel.x = 2;
    in.u.wheel.y = 3;
    in.u.wheel.notches_x = -7;
    in.u.wheel.notches_y = 9;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(out.kind == in.kind && out.u.wheel.x == 1 && out.u.wheel.y == 3);
    assert(out.u.wheel.notches_x == -7 && out.u.wheel.notches_y == 9);
    /* Filtering already-outside input would corrupt a captured drag. */
    in.u.wheel.x = -10;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(out.u.wheel.x == -10);
    in.u.wheel.x = 2;
    rmgui_input_shape(NULL, rect, &in, &out);
    assert(out.u.wheel.x == 2);
    mask.coverage[0] = 128;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(out.u.wheel.x == 2);
    mask.coverage[0] = 127;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(out.u.wheel.x == 1);
    for (size_t i = 0; i < sizeof unchanged / sizeof unchanged[0]; ++i) {
        in.kind = unchanged[i];
        in.u.text.utf8 = "x";
        in.u.text.length = 1;
        rmgui_input_shape(&mask, rect, &in, &out);
        assert(memcmp(&in, &out, sizeof in) == 0);
    }
    /* KEY and focus remain actionable, LEAVE still ends capture. */
    in.kind = RMGUI_INPUT_KIND_FOCUS_IN;
    rmgui_input_shape(&mask, rect, &in, &out);
    (void)rmgui_button_input(&button, rect, &out);
    assert(button.states & RMGUI_STYLE_STATE_FOCUSED);
    in.kind = RMGUI_INPUT_KIND_KEY;
    in.u.key.key = RMGUI_INPUT_KEY_ENTER;
    in.u.key.mods = RMGUI_INPUT_MOD_SHIFT;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(rmgui_button_input(&button, rect, &out).kind == RMGUI_INPUT_RESULT_ACTIVATE);
    button.capture = 1;
    in.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
    rmgui_input_shape(&mask, rect, &in, &out);
    assert(!rmgui_button_input(&button, rect, &out).captured);
    in.kind = RMGUI_INPUT_KIND_FOCUS_OUT;
    rmgui_input_shape(&mask, rect, &in, &out);
    (void)rmgui_button_input(&button, rect, &out);
    assert(!(button.states & RMGUI_STYLE_STATE_FOCUSED));
    rmgui_input_shape(&mask, rect, NULL, &out);
    rmgui_input_shape(&mask, rect, &in, NULL);
    rmgui_mask_free(&mask);
}

static void digest(void)
{
    rmgui_mask_t mask = {0, 0, NULL};
    rmgui_rect_t rect = {-3, 5, 14, 10};
    rmgui_button_t button = {0, 0};
    unsigned hash = 2166136261u;
    assert(rmgui_mask_alloc(&mask, 7, 5) == 0);
    assert(rmgui_mask_ellipse(&mask) == 0);
    for (int y = 5; y < 15; ++y)
        for (int x = -3; x < 11; ++x) {
            rmgui_input_result_t result = button_event(&button, &mask, rect,
                RMGUI_INPUT_KIND_POINTER_PRESS, x, y);
            hash = (hash ^ button.states) * 16777619u;
            hash = (hash ^ result.captured) * 16777619u;
            result = button_event(&button, &mask, rect,
                RMGUI_INPUT_KIND_POINTER_RELEASE, x, y);
            hash = (hash ^ (unsigned)result.kind) * 16777619u;
        }
    rmgui_mask_free(&mask);
    printf("digest=%08x\n", hash);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) {
        digest();
        return 0;
    }
    test_button_and_choice();
    test_unchanged_and_boundaries();
    puts("input_shape: all tests passed");
    return 0;
}
