#ifndef RMGUI_INPUT_H
#define RMGUI_INPUT_H

#include <stddef.h>

/* One input event, in logical framebuffer pixels. Primary pointer button only. */
typedef enum {
    RMGUI_INPUT_KIND_POINTER_MOVE,
    RMGUI_INPUT_KIND_POINTER_PRESS,
    RMGUI_INPUT_KIND_POINTER_RELEASE,
    RMGUI_INPUT_KIND_POINTER_LEAVE,  /* pointer left the surface: clears hover/press, ends capture */
    RMGUI_INPUT_KIND_WHEEL,
    RMGUI_INPUT_KIND_KEY,
    RMGUI_INPUT_KIND_TEXT,
    RMGUI_INPUT_KIND_FOCUS_IN,       /* host focus moved onto the element */
    RMGUI_INPUT_KIND_FOCUS_OUT       /* host focus left the element */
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
    RMGUI_INPUT_KEY_ESCAPE
} rmgui_input_key_t;

#define RMGUI_INPUT_MOD_SHIFT 1u
#define RMGUI_INPUT_MOD_CTRL  2u

typedef struct {
    rmgui_input_kind_t kind;
    union {
        struct { int x, y; } pointer;          /* POINTER_MOVE, POINTER_PRESS, POINTER_RELEASE */
        struct { int x, y, notches; } wheel;   /* WHEEL: notches > 0 moves content toward its end */
        struct { rmgui_input_key_t key; unsigned mods; } key; /* KEY: mods is a RMGUI_INPUT_MOD_* set */
        struct { const char *utf8; size_t length; } text;     /* TEXT: borrowed for the call, length in bytes */
    } u;
} rmgui_input_t;                               /* 24 B on LP64, 16 B on wasm32 (probe) */

/* What an element reports for one event. */
typedef enum {
    RMGUI_INPUT_RESULT_NONE,      /* nothing to report */
    RMGUI_INPUT_RESULT_ACTIVATE,  /* the element was activated (value: element-defined, 0 if none) */
    RMGUI_INPUT_RESULT_CHANGE,    /* the element's value changed (value: new value / index) */
    RMGUI_INPUT_RESULT_SUBMIT,    /* the element's value was submitted (field ENTER) */
    RMGUI_INPUT_RESULT_ACTION,    /* a command was picked (value: element's action/control enum) */
    RMGUI_INPUT_RESULT_OPEN,      /* a popup opened: the host re-declares its overlay nodes */
    RMGUI_INPUT_RESULT_CANCEL     /* a popup closed without a pick, or ESC dropped a transient edit */
} rmgui_input_result_kind_t;

typedef struct {
    rmgui_input_result_kind_t kind;
    int value;
    unsigned char consumed;  /* 1: the element used the event; the host must not route it further */
    unsigned char captured;  /* 1: the element holds the pointer; route pointer events to it until 0 */
    unsigned char repaint;   /* 1: the element's painted state changed */
} rmgui_input_result_t;      /* 12 B (probe) */

#endif /* RMGUI_INPUT_H */
