#ifndef RMGUI_HOST_H
#define RMGUI_HOST_H

#include <stddef.h>
#include "input.h"

typedef struct {
    void *context;
    int (*clipboard_get)(void *context, char *bytes, size_t capacity, size_t *length);
    int (*clipboard_set)(void *context, const char *bytes, size_t length);
    void (*text_input_rect)(void *context, rmgui_rect_t rect);
    void (*request_cursor)(void *context, rmgui_cursor_t cursor);
} rmgui_host_t;

#endif /* RMGUI_HOST_H */
