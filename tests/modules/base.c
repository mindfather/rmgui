/* A program that uses only the base module: it must compile against a
 * package holding only base, and link without any other module's code. */
#include <rmgui/draw.h>
#include <rmgui/fb.h>

int main(void)
{
    rmgui_fb_t fb = {0};
    rmgui_color_t red = {255, 0, 0, 255};
    int ok;

    if (rmgui_fb_alloc(&fb, 8, 8) != 0)
        return 1;
    rmgui_draw_fill_rounded(&fb, (rmgui_rect_t){0, 0, 8, 8}, 2, red);
    ok = fb.pixels[(4 * 8 + 4) * 4] == 255 && fb.pixels[(0 * 8 + 0) * 4 + 3] == 0;
    rmgui_fb_free(&fb);
    return ok ? 0 : 1;
}
