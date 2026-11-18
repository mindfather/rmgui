#ifndef RMGUI_TEXT_H
#define RMGUI_TEXT_H

#include <stddef.h>
#include <stdint.h>

typedef int (*rmgui_text_measure_fn)(const void *ud, const char *text,
                                     int font_px, int max_w, int *out_w,
                                     int *out_h);
#define RMGUI_TEXT_PREFIX_CURSOR_BYTES 64u
typedef union {
    max_align_t alignment;
    unsigned char bytes[RMGUI_TEXT_PREFIX_CURSOR_BYTES];
} rmgui_text_prefix_cursor_t;
typedef int (*rmgui_text_prefix_fn)(
    const void *ud, const char *text, size_t length, size_t start, size_t end,
    int font_px, void *cursor, int *out_w, int *out_h);
typedef struct { size_t end, next; int width, height; } rmgui_text_line_t;
int rmgui_text_flow_line(const char *text, size_t length, size_t offset,
    int font_px, int max_w, rmgui_text_measure_fn measure,
    const void *userdata, char *scratch, size_t scratch_capacity,
    rmgui_text_line_t *line);
int rmgui_text_flow_line_prefix(
    const char *text, size_t length, size_t offset, int font_px, int max_w,
    rmgui_text_measure_fn measure, rmgui_text_prefix_fn prefix,
    const void *userdata, char *scratch, size_t scratch_capacity,
    rmgui_text_line_t *line);

#endif /* RMGUI_TEXT_H */
