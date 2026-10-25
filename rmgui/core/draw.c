/* draw.c — blended pixel and run primitives (draw.h). */
#include "draw.h"
#include "draw_internal.h"

#include "draw_math.h"

rmgui_color_t rmgui_draw_blend(rmgui_color_t under, rmgui_color_t top)
{
    uint8_t px[RMGUI_FB_BYTES_PER_PIXEL] = {under.r, under.g, under.b, under.a};
    blend_over(px, top.r, top.g, top.b, top.a);
    return (rmgui_color_t){px[0], px[1], px[2], px[3]};
}

void rmgui_draw_pixel(rmgui_fb_t *fb, int x, int y, rmgui_color_t color)
{
    if (fb == NULL || color.a == 0)
        return;
    blend_rect(fb, x, y, (int64_t)x + 1, (int64_t)y + 1, color.r, color.g,
               color.b, color.a);
}

void rmgui_draw_hline(rmgui_fb_t *fb, int x, int y, int len,
                      rmgui_color_t color)
{
    if (fb == NULL || len <= 0 || color.a == 0)
        return;
    blend_rect(fb, x, y, (int64_t)x + len, (int64_t)y + 1, color.r, color.g,
               color.b, color.a);
}

void rmgui_draw_vline(rmgui_fb_t *fb, int x, int y, int len,
                      rmgui_color_t color)
{
    if (fb == NULL || len <= 0 || color.a == 0)
        return;
    blend_rect(fb, x, y, (int64_t)x + 1, (int64_t)y + len, color.r, color.g,
               color.b, color.a);
}

void rmgui__draw_fill_clip(rmgui_fb_t *fb, rmgui_rect_t clip,
                            int64_t x0, int64_t y0, int64_t x1, int64_t y1,
                            rmgui_color_t color)
{
    int left, right, top, bottom;
    if (fb == NULL || color.a == 0 ||
        !rmgui__clip_span(x0, x1, clip.x, clip.w, fb->width, &left, &right) ||
        !rmgui__clip_span(y0, y1, clip.y, clip.h, fb->height, &top, &bottom))
        return;
    blend_rect(fb, left, top, right, bottom, color.r, color.g, color.b, color.a);
}
