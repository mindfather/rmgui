/* text.h — text measurement seams and the bounded paragraph line breaker
 * the layout kernel, the painters and the field share. */
#ifndef RMGUI_TEXT_H
#define RMGUI_TEXT_H

#include <stddef.h>
#include <stdint.h>

/* Text supplied to the allocation-free ellipsis measurer is bounded. */
#define RMGUI_TEXT_MEASURE_CAP 4096
#define RMGUI_TEXT_RUNS_MAX 3

typedef int (*rmgui_text_measure_fn)(void *ud, const char *text, int font_px,
                                  int max_w, int *out_w, int *out_h);
#define RMGUI_TEXT_PREFIX_CURSOR_BYTES 64u
typedef union {
    max_align_t alignment;
    unsigned char bytes[RMGUI_TEXT_PREFIX_CURSOR_BYTES];
} rmgui_text_prefix_cursor_t;
typedef int (*rmgui_text_prefix_fn)(
    void *ud, const char *text, size_t length, size_t start, size_t end,
    int font_px, void *cursor, int *out_w, int *out_h);
/* Half-open UTF-8 byte ranges. Foreground selection never affects metrics. */
typedef struct { unsigned start, end; uint32_t foreground; } rmgui_text_run_t;
typedef struct { size_t end, next; int width, height; } rmgui_text_line_t;
/* Shared bounded paragraph line breaking; offset and returned endpoints are
 * UTF-8 boundaries. Runs deliberately are not inputs to the break algorithm. */
int rmgui_text_flow_line(const char *text, size_t length, size_t offset,
    int font_px, int max_w, rmgui_text_measure_fn measure, void *userdata,
    rmgui_text_line_t *line);
/* Trusted fast path for exact prefix providers. Generic callbacks use
 * rmgui_text_flow_line and retain the fallback's measurement semantics. */
int rmgui_text_flow_line_prefix(
    const char *text, size_t length, size_t offset, int font_px, int max_w,
    rmgui_text_measure_fn measure, rmgui_text_prefix_fn prefix,
    void *userdata, rmgui_text_line_t *line);

#endif /* RMGUI_TEXT_H */
