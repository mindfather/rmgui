/*
 * input.h — the one input event and result every element input function
 * shares.
 *
 * Key routing: the host delivers KEY and TEXT events only to the element it
 * considers focused (an open popup counts as focused while it is open);
 * every element acts on every KEY and TEXT event it is given. FOCUS_IN and
 * FOCUS_OUT only tell an element that the host's focus moved (its FOCUSED
 * bit), they never gate keys. Pointer events go to the element under the
 * pointer, and to the element holding the capture while it holds it.
 */
#ifndef RMGUI_INPUT_H
#define RMGUI_INPUT_H

#include <stddef.h>
#include <limits.h>

#include "mask.h"

/* What an input event reports. */
typedef enum {
    RMGUI_INPUT_KIND_POINTER_MOVE,
    RMGUI_INPUT_KIND_POINTER_PRESS,
    RMGUI_INPUT_KIND_POINTER_RELEASE,
    RMGUI_INPUT_KIND_POINTER_LEAVE,  /* pointer left the surface: clears hover/press, ends capture */
    RMGUI_INPUT_KIND_WHEEL,
    RMGUI_INPUT_KIND_KEY,
    RMGUI_INPUT_KIND_TEXT,
    RMGUI_INPUT_KIND_FOCUS_IN,       /* host focus moved onto the element */
    RMGUI_INPUT_KIND_FOCUS_OUT,      /* host focus left the element */
    RMGUI_INPUT_KIND_AUX_PRESS,
    RMGUI_INPUT_KIND_AUX_RELEASE,
    RMGUI_INPUT_KIND_TOUCH_DOWN,
    RMGUI_INPUT_KIND_TOUCH_MOVE,
    RMGUI_INPUT_KIND_TOUCH_UP,
    RMGUI_INPUT_KIND_TOUCH_CANCEL,
    RMGUI_INPUT_KIND_COMPOSITION
} rmgui_input_kind_t;

/* A key the elements act on; hosts map their platform keys onto these. */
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
    RMGUI_INPUT_KEY_CHAR /* Unicode scalar in u.key.codepoint; never inserts text */
} rmgui_input_key_t;

/* KEY modifier bits (rmgui_input_t.u.key.mods). */
#define RMGUI_INPUT_MOD_SHIFT 1u
#define RMGUI_INPUT_MOD_CTRL  2u

#define RMGUI_INPUT_MOD_ALT   4u
#define RMGUI_INPUT_MOD_META  8u

/* Host cursor request. NONE leaves the host's current arbitration unchanged;
 * ARROW explicitly restores the default. Results are requests, not OS calls. */
typedef enum {
    RMGUI_CURSOR_NONE, RMGUI_CURSOR_ARROW, RMGUI_CURSOR_TEXT,
    RMGUI_CURSOR_POINTER, RMGUI_CURSOR_RESIZE_EW, RMGUI_CURSOR_RESIZE_NS,
    RMGUI_CURSOR_RESIZE_NWSE, RMGUI_CURSOR_RESIZE_NESW
} rmgui_cursor_t;
/* One event in logical framebuffer pixels. POINTER_PRESS/RELEASE are primary
 * only; clicks is 1, 2, 3... on press (0 is treated as 1). AUX button indices
 * are host-defined non-primary indices. Touch IDs remain stable until UP or
 * CANCEL. Composition offsets are UTF-8 byte boundaries, cursor <= length
 * and selection is [selection_start, selection_end); text is borrowed only
 * for the call. TEXT commits; an empty composition cancels preedit. */
typedef struct {
    rmgui_input_kind_t kind;
    union {
        struct { int x, y; unsigned mods, clicks; } pointer;
        struct { int x, y, notches_x, notches_y; } wheel; /* WHEEL: positive detents move toward content end per axis */
        struct { rmgui_input_key_t key; unsigned mods; uint32_t codepoint; } key;
        struct { const char *utf8; size_t length; } text;     /* TEXT: borrowed for the call, length in bytes */
        struct { unsigned button; int x, y; unsigned mods; } aux;
        struct { uint32_t id; int x, y; } touch;
        struct {
            const char *utf8;
            size_t length, cursor, selection_start, selection_end;
        } composition;
    } u;
} rmgui_input_t;

/*
 * Copy *in to *out, filtering MOVE, PRESS, RELEASE and WHEEL positions
 * through `shape` stretched over `rect`. A position inside rect but below
 * the mask hit threshold is moved outside by changing x to rect.x - 1,
 * or rect.x + rect.w when rect.x == INT_MIN. Both are representable:
 * the latter is used only for a positive width. y and every other field
 * remain unchanged; LEAVE, KEY, TEXT and FOCUS events are copied unchanged.
 * NULL shape copies unchanged. NULL in/out is a no-op; in == out is allowed.
 * For grouped element input, rect must enclose all of its input regions.
 * Filtering does not cancel capture: the element handles the outside event
 * according to its normal drag/release contract.
 */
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

/* What an element reports for one event. */
typedef enum {
    RMGUI_INPUT_RESULT_NONE,      /* nothing to report */
    RMGUI_INPUT_RESULT_ACTIVATE,  /* the element was activated (value: element-defined, 0 if none) */
    RMGUI_INPUT_RESULT_CHANGE,    /* the element's value changed (value: new value / index) */
    RMGUI_INPUT_RESULT_SUBMIT,    /* the element's value was submitted (field ENTER) */
    RMGUI_INPUT_RESULT_ACTION,    /* a command was picked (value: element's action/control enum) */
    RMGUI_INPUT_RESULT_OPEN,      /* a popup opened: the host re-declares its overlay nodes */
    RMGUI_INPUT_RESULT_CANCEL,   /* a popup closed without a pick, or ESC dropped a transient edit */
    RMGUI_INPUT_RESULT_REFUSED   /* disabled primary press inside: value=0, consumed=1, captured=0 */
} rmgui_input_result_kind_t;

/* An element input function's report: what happened, and how the host
 * routes the next events. */
typedef struct {
    rmgui_input_result_kind_t kind;
    int value;
    unsigned char consumed;  /* 1: the element used the event; the host must not route it further */
    unsigned char captured;  /* 1: the element holds the pointer; route pointer events to it until 0 */
    unsigned char repaint;   /* 1: the element's painted state changed */
    rmgui_cursor_t cursor; /* NONE unless the element requests an interactive cursor */
} rmgui_input_result_t;

#endif /* RMGUI_INPUT_H */
