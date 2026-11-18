#include "text_shape.h"
#include <limits.h>

int rmgui__font_prepare_glyph(rmgui_font_t *, rmgui_target_t *, uint32_t, int);
int rmgui__font_glyph_ready(rmgui_font_t *, const rmgui_target_t *, uint32_t, int);
void rmgui__font_draw_glyph(rmgui_font_t *, rmgui_target_t *, rmgui_rect_t,
    int, int, uint32_t, uint32_t, int, int, rmgui_color_t);

int rmgui_text_shape_prepare_to(const rmgui_text_shaped_t *text, rmgui_target_t *target)
{
    if (!text || !target || (text->glyph_count && !text->glyphs) || text->font_px < 1) return -1;
    for (size_t i = 0; i < text->glyph_count; ++i) {
        const rmgui_text_glyph_t *g = &text->glyphs[i];
        if (g->glyph.advance_x == 0 && g->glyph.glyph == 0) continue;
        if (rmgui__font_prepare_glyph((rmgui_font_t *)(void *)g->font, target,
            g->glyph.glyph, text->font_px) != 0) return -1;
    }
    if (target->kind == RMGUI_TARGET_CPU) {
        for (size_t i = 0; i < text->glyph_count; ++i) {
            const rmgui_text_glyph_t *g = &text->glyphs[i];
            if (g->glyph.advance_x == 0 && g->glyph.glyph == 0) continue;
            if (!rmgui__font_glyph_ready((rmgui_font_t *)(void *)g->font, target,
                g->glyph.glyph, text->font_px)) return -1;
        }
    }
    return 0;
}
void rmgui_text_shape_draw_to(const rmgui_text_shaped_t *text,
    rmgui_target_t *target, rmgui_rect_t clip, int x, int y, rmgui_color_t color)
{
    if (!text || !target || (text->glyph_count && !text->glyphs) || text->font_px < 1) {
        if (target) rmgui_target_refuse(target, "invalid shaped text");
        return;
    }
    for (size_t i = 0; i < text->glyph_count; ++i) {
        const rmgui_text_glyph_t *g = &text->glyphs[i];
        int64_t gx = (int64_t)x + g->x + g->glyph.offset_x;
        int64_t gy = (int64_t)y + g->y + g->glyph.offset_y;
        if (gx < INT_MIN || gx > INT_MAX || gy < INT_MIN || gy > INT_MAX) {
            rmgui_target_refuse(target, "shaped text coordinate overflow"); return;
        }
        if (g->glyph.advance_x == 0 && g->glyph.glyph == 0) continue;
        if (!rmgui__font_glyph_ready((rmgui_font_t *)(void *)g->font, target,
            g->glyph.glyph, text->font_px)) {
            rmgui_target_refuse(target, "shaped glyph coverage not prepared"); return;
        }
    }
    for (size_t i = 0; i < text->glyph_count; ++i) {
        const rmgui_text_glyph_t *g = &text->glyphs[i];
        int64_t gx = (int64_t)x + g->x + g->glyph.offset_x;
        int64_t gy = (int64_t)y + g->y + g->glyph.offset_y;
        if (g->glyph.advance_x == 0 && g->glyph.glyph == 0) continue;
        rmgui__font_draw_glyph((rmgui_font_t *)(void *)g->font, target, clip,
            (int)gx, (int)gy, g->glyph.glyph, g->glyph.codepoint, text->font_px,
            g->glyph.advance_x, color);
    }
}
