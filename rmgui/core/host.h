/* host.h — optional, host-owned services; no library global state. */
#ifndef RMGUI_HOST_H
#define RMGUI_HOST_H

#include <stddef.h>
#include "input.h"

/* All callbacks are optional and synchronous; context and the record are
 * borrowed while used. Clipboard get writes at most capacity UTF-8 bytes
 * (no terminator required) and their count to length; returns 0 on success,
 * -1 without changing outputs on refusal, including insufficient capacity.
 * Clipboard set copies bytes before returning 0, or returns -1 on refusal.
 * The host must not reenter the field from a callback. Rectangle coordinates
 * are logical framebuffer pixels. Cursor requests follow input.h arbitration. */
typedef struct {
    void *context;
    int (*clipboard_get)(void *context, char *bytes, size_t capacity, size_t *length);
    int (*clipboard_set)(void *context, const char *bytes, size_t length);
    void (*text_input_rect)(void *context, rmgui_rect_t rect);
    void (*request_cursor)(void *context, rmgui_cursor_t cursor);
} rmgui_host_t;

#endif /* RMGUI_HOST_H */
