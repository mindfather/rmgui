#ifndef RMGUI_INPUT_H
#define RMGUI_INPUT_H

#include <stddef.h>
#include <stdint.h>
#include <limits.h>

#include "mask.h"

typedef enum {
    RMGUI_INPUT_KIND_POINTER_MOVE,
    RMGUI_INPUT_KIND_POINTER_PRESS,
    RMGUI_INPUT_KIND_POINTER_RELEASE,
    RMGUI_INPUT_KIND_POINTER_LEAVE,
    RMGUI_INPUT_KIND_WHEEL,
    RMGUI_INPUT_KIND_KEY,
    RMGUI_INPUT_KIND_TEXT,
    RMGUI_INPUT_KIND_FOCUS_IN,
    RMGUI_INPUT_KIND_FOCUS_OUT,
    RMGUI_INPUT_KIND_AUX_PRESS,
    RMGUI_INPUT_KIND_AUX_RELEASE,
    RMGUI_INPUT_KIND_TOUCH_DOWN,
    RMGUI_INPUT_KIND_TOUCH_MOVE,
    RMGUI_INPUT_KIND_TOUCH_UP,
    RMGUI_INPUT_KIND_TOUCH_CANCEL,
    RMGUI_INPUT_KIND_COMPOSITION
} rmgui_input_kind_t;

typedef enum {
    RMGUI_INPUT_KEY_TAB,
    RMGUI_INPUT_KEY_LEFT,
    RMGUI_INPUT_KEY_RIGHT,
    RMGUI_INPUT_KEY_UP,
    RMGUI_INPUT_KEY_DOWN,
    RMGUI_INPUT_KEY_HOME,
    RMGUI_INPUT_KEY_END,
    RMGUI_INPUT_KEY_PAGE_UP,
    RMGUI_INPUT_KEY_PAGE_DOWN,
    RMGUI_INPUT_KEY_SPACE,
    RMGUI_INPUT_KEY_ENTER,
    RMGUI_INPUT_KEY_BACKSPACE,
    RMGUI_INPUT_KEY_DELETE,
    RMGUI_INPUT_KEY_ESCAPE,
    RMGUI_INPUT_KEY_CHAR
} rmgui_input_key_t;

#define RMGUI_INPUT_MOD_SHIFT 1u
#define RMGUI_INPUT_MOD_CTRL  2u

#define RMGUI_INPUT_MOD_ALT   4u
#define RMGUI_INPUT_MOD_META  8u

typedef enum {
    RMGUI_CURSOR_NONE, RMGUI_CURSOR_ARROW, RMGUI_CURSOR_TEXT,
    RMGUI_CURSOR_POINTER, RMGUI_CURSOR_RESIZE_EW, RMGUI_CURSOR_RESIZE_NS,
    RMGUI_CURSOR_RESIZE_NWSE, RMGUI_CURSOR_RESIZE_NESW
} rmgui_cursor_t;
typedef struct {
    rmgui_input_kind_t kind;
    union {
        struct { int x, y; unsigned mods, clicks; } pointer;
        struct { int x, y, notches_x, notches_y; } wheel;
        struct { rmgui_input_key_t key; unsigned mods; uint32_t codepoint; } key;
        struct { const char *utf8; size_t length; } text;
        struct { unsigned button; int x, y; unsigned mods; } aux;
        struct { uint32_t id; int x, y; } touch;
        struct {
            const char *utf8;
            size_t length, cursor, selection_start, selection_end;
        } composition;
    } u;
} rmgui_input_t;

static inline void rmgui_input_shape(const rmgui_mask_t *shape,
                                     rmgui_rect_t rect,
                                     const rmgui_input_t *in,
                                     rmgui_input_t *out)
{
    int x, y, outside;
    int wheel;

    if (in == NULL || out == NULL)
        return;
    *out = *in;
    if (shape == NULL)
        return;
    wheel = in->kind == RMGUI_INPUT_KIND_WHEEL;
    if (!wheel && in->kind != RMGUI_INPUT_KIND_POINTER_MOVE &&
        in->kind != RMGUI_INPUT_KIND_POINTER_PRESS &&
        in->kind != RMGUI_INPUT_KIND_POINTER_RELEASE)
        return;
    x = wheel ? in->u.wheel.x : in->u.pointer.x;
    y = wheel ? in->u.wheel.y : in->u.pointer.y;
    if (rect.w <= 0 || rect.h <= 0 || x < rect.x || y < rect.y ||
        (int64_t)x - rect.x >= rect.w || (int64_t)y - rect.y >= rect.h ||
        rmgui_mask_hit(shape, rect, x, y))
        return;
    outside = rect.x > INT_MIN ? rect.x - 1 : rect.x + rect.w;
    if (wheel)
        out->u.wheel.x = outside;
    else
        out->u.pointer.x = outside;
}

typedef enum {
    RMGUI_INPUT_RESULT_NONE,
    RMGUI_INPUT_RESULT_ACTIVATE,
    RMGUI_INPUT_RESULT_CHANGE,
    RMGUI_INPUT_RESULT_SUBMIT,
    RMGUI_INPUT_RESULT_ACTION,
    RMGUI_INPUT_RESULT_OPEN,
    RMGUI_INPUT_RESULT_CANCEL,
    RMGUI_INPUT_RESULT_REFUSED
} rmgui_input_result_kind_t;

typedef struct {
    rmgui_input_result_kind_t kind;
    int64_t value;
    unsigned char consumed;
    unsigned char captured;
    unsigned char repaint;
    rmgui_cursor_t cursor;
} rmgui_input_result_t;

#endif /* RMGUI_INPUT_H */
