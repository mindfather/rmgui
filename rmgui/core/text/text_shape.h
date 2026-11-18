#ifndef RMGUI_TEXT_SHAPE_H
#define RMGUI_TEXT_SHAPE_H
#include "shaper.h"
#include "bidi.h"
#include "fallback.h"
#include "draw_target.h"

typedef enum { RMGUI_TEXT_CARET_AUTO, RMGUI_TEXT_CARET_LOGICAL,
    RMGUI_TEXT_CARET_VISUAL } rmgui_text_caret_policy_t;
typedef enum { RMGUI_TEXT_AFFINITY_AFTER, RMGUI_TEXT_AFFINITY_BEFORE }
    rmgui_text_affinity_t;
typedef struct {
    rmgui_shaped_glyph_t glyph;
    const rmgui_font_t *font;
    int x, y;
    size_t line;
    uint8_t level;
} rmgui_text_glyph_t;
typedef struct { size_t start, end, next, first, count; int width, y; }
    rmgui_text_shaped_line_t;
typedef struct {
    uint32_t *codepoints;
    size_t *offsets, *clusters, *visual;
    uint8_t *levels;
    rmgui_bidi_work_t *bidi;
    const rmgui_font_t **fonts;
    rmgui_fallback_run_t *runs;
    size_t capacity;
    rmgui_shaped_glyph_t *shaped, *scratch;
    rmgui_text_glyph_t *glyphs;
    size_t glyph_capacity;
    rmgui_text_shaped_line_t *lines;
    size_t line_capacity;
} rmgui_text_shape_storage_t;
typedef struct rmgui_text_options {
    rmgui_bidi_paragraph_t paragraph;
    const rmgui_fallback_request_t *fallback;
    const rmgui_shaper_t *shaper;
    uint32_t script;
    const char *language;
    rmgui_text_caret_policy_t caret_policy;
    rmgui_text_shape_storage_t *storage;
} rmgui_text_options_t;
typedef struct {
    const char *text;
    size_t length;
    const rmgui_text_glyph_t *glyphs;
    size_t glyph_count;
    const rmgui_text_shaped_line_t *lines;
    size_t line_count;
    int width, height, font_px;
} rmgui_text_shaped_t;
int rmgui_text_shape(const rmgui_font_t *font, const char *text, size_t length,
    int font_px, int max_w, const rmgui_text_options_t *options,
    rmgui_text_shaped_t *out);
int rmgui_text_caret(const rmgui_text_shaped_t *text, size_t offset,
    rmgui_text_affinity_t affinity, int *x, int *y);
int rmgui_text_hit(const rmgui_text_shaped_t *text, int x, int y,
    size_t *offset, rmgui_text_affinity_t *affinity);
int rmgui_text_move(const rmgui_text_shaped_t *text, size_t offset,
    rmgui_text_affinity_t affinity, int direction, rmgui_text_caret_policy_t policy,
    size_t *out_offset, rmgui_text_affinity_t *out_affinity);
int rmgui_text_selection(const rmgui_text_shaped_t *text, size_t start, size_t end,
    rmgui_rect_t *rects, size_t capacity, size_t *count);
int rmgui_text_shape_prepare_to(const rmgui_text_shaped_t *text, rmgui_target_t *target);
void rmgui_text_shape_draw_to(const rmgui_text_shaped_t *text,
    rmgui_target_t *target, rmgui_rect_t clip, int x, int y, rmgui_color_t color);
#endif
