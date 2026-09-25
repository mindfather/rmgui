/* draw.c — blended pixel and run primitives (draw.h). */
#include "draw.h"

#include "draw_math.h"

rmgui_color_t rmgui_draw_blend(rmgui_color_t under, rmgui_color_t top)
{
    uint8_t px[RMGUI_FB_BYTES_PER_PIXEL] = {under.r, under.g, under.b, under.a};
    blend_over(px, top.r, top.g, top.b, top.a);
    return (rmgui_color_t){px[0], px[1], px[2], px[3]};
}

void rmgui_draw_pixel(rmgui_fb_t *fb, int x, int y,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (a == 0)
        return;
    blend_rect(fb, x, y, (int64_t)x + 1, (int64_t)y + 1, r, g, b, a);
}

void rmgui_draw_hline(rmgui_fb_t *fb, int x, int y, int len,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (len <= 0 || a == 0)
        return;
    blend_rect(fb, x, y, (int64_t)x + len, (int64_t)y + 1, r, g, b, a);
}

void rmgui_draw_vline(rmgui_fb_t *fb, int x, int y, int len,
                uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (len <= 0 || a == 0)
        return;
    blend_rect(fb, x, y, (int64_t)x + 1, (int64_t)y + len, r, g, b, a);
}
