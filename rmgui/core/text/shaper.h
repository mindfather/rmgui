#ifndef RMGUI_SHAPER_H
#define RMGUI_SHAPER_H
#include "font.h"
#include <stddef.h>
#include <stdint.h>

typedef enum { RMGUI_SHAPER_LTR, RMGUI_SHAPER_RTL } rmgui_shaper_direction_t;
typedef struct {
    const char *text;
    size_t length;
    const rmgui_font_t *font;
    int font_px;
    uint32_t script;
    rmgui_shaper_direction_t direction;
    const char *language;
} rmgui_shaper_run_t;
typedef struct {
    uint32_t glyph, codepoint;
    size_t cluster, end;
    int advance_x, advance_y, offset_x, offset_y;
} rmgui_shaped_glyph_t;
typedef int (*rmgui_shaper_fn)(void *user, const rmgui_shaper_run_t *run,
    rmgui_shaped_glyph_t *output, size_t capacity, size_t *count);
typedef struct { rmgui_shaper_fn shape; void *user; } rmgui_shaper_t;
int rmgui_shaper_simple(void *user, const rmgui_shaper_run_t *run,
    rmgui_shaped_glyph_t *output, size_t capacity, size_t *count);
int rmgui_shaper_shape(const rmgui_shaper_t *shaper,
    const rmgui_shaper_run_t *run, rmgui_shaped_glyph_t *output, size_t capacity,
    rmgui_shaped_glyph_t *scratch, size_t scratch_capacity, size_t *count);
#endif
