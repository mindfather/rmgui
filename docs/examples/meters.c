#include <rmgui/rounded.h>
#include <stdio.h>

int main(void)
{
    enum { W = 360, H = 156 };
    static uint8_t pixels[W * H * 4];
    rmgui_fb_t fb = {W, H, pixels};
    rmgui_rect_t clip = {0, 0, W, H};
    rmgui_corner_radii_t round = rmgui_corner_radii_uniform(8);
    const int levels[] = {250, 172, 96};
    const rmgui_color_t inks[] = {
        {115, 212, 184, 255}, {130, 176, 241, 255}, {243, 191, 112, 255}
    };

    rmgui_fb_clear(&fb, (rmgui_color_t){19, 26, 36, 255});
    for (int i = 0; i < 3; ++i) {
        rmgui_rect_t bar = {28, 29 + i * 39, 304, 20};
        rmgui_draw_fill_rounded_corners(&fb, clip, bar, round,
            (rmgui_color_t){44, 56, 73, 255}, RMGUI_DRAW_MODE_OVER);
        bar.w = levels[i];
        rmgui_draw_fill_rounded_corners(&fb, clip, bar, round, inks[i],
            RMGUI_DRAW_MODE_OVER);
    }
    return fwrite(pixels, 1, sizeof pixels, stdout) != sizeof pixels;
}
