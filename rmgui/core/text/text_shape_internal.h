#ifndef RMGUI_TEXT_SHAPE_INTERNAL_H
#define RMGUI_TEXT_SHAPE_INTERNAL_H
#include "text_shape.h"

typedef struct {
    const rmgui_font_t *font;
    size_t end;
    int px, inline_width;
} rmgui__text_run_style_t;
typedef rmgui__text_run_style_t (*rmgui__text_style_at_fn)(const void *, size_t);

int rmgui__text_shape_styled(const rmgui_font_t *, const char *, size_t, int,
    int max_w, const rmgui_text_options_t *, rmgui__text_style_at_fn,
    const void *, rmgui_text_shaped_t *);
int rmgui__font_prepare_glyph(rmgui_font_t *, rmgui_target_t *, uint32_t, int);
int rmgui__font_glyph_ready(rmgui_font_t *, const rmgui_target_t *, uint32_t, int);
void rmgui__font_draw_glyph(rmgui_font_t *, rmgui_target_t *, rmgui_rect_t,
    int, int, uint32_t, uint32_t, int, int, rmgui_color_t);

#endif
