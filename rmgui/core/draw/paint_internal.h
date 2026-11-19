/* paint_internal.h — library-private seams shared by element units. */
#ifndef RMGUI_PAINT_INTERNAL_H
#define RMGUI_PAINT_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "paint.h"

/*
 * Fills the rectangle (x, y, w, h) with `color`, writing only pixels inside
 * `clip` and the framebuffer. Non-positive extents paint nothing. `fb` must
 * be a valid framebuffer.
 */
void rmgui__paint_rule(rmgui_fb_t *fb, int x, int y, int w, int h,
                       rmgui_rect_t clip, rmgui_color_t color);

/*
 * Strokes the one-pixel outline of `r` with `color`, pixel-identical to
 * rmgui_draw_rect (corners blended once), writing only pixels inside `clip`
 * and the framebuffer. `fb` must be a valid framebuffer.
 */
void rmgui__paint_outline(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                          rmgui_color_t color);

/* Explicit destination rule; geometry/clipping match rmgui__paint_rule. */
void rmgui__paint_rule_to(rmgui_target_t *, int, int, int, int,
                          rmgui_rect_t, rmgui_color_t);
/* Explicit destination outline; corners are blended once. */
void rmgui__paint_outline_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
                             rmgui_color_t);

/* Center horizontal glyph coverage in the cell, independent of its clip. */
void rmgui__font_draw_centered_to(rmgui_font_t *, rmgui_target_t *, rmgui_rect_t clip,
    int cell_x, int cell_w, int y, const char *, size_t, int font_px, rmgui_color_t);

/* 1 when (x, y) lies inside the half-open rect `r`, else 0. */
static inline int rmgui__paint_contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x - r.x < r.w &&
           (int64_t)y - r.y < r.h;
}

/* Index of the first of `count` rects containing (x, y), or `count` when
 * none does. `rects` may be NULL only when `count` is 0. */
static inline size_t rmgui__paint_hit(const rmgui_rect_t *rects, size_t count,
                                      int x, int y)
{
    size_t i;

    for (i = 0; i < count; ++i)
        if (rmgui__paint_contains(rects[i], x, y))
            break;
    return i;
}

#endif /* RMGUI_PAINT_INTERNAL_H */
