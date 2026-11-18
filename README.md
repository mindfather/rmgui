# RMGui

RMGui is a retained-mode UI library for C11: layout, widgets, styling and
text, with a software framebuffer and optional GPU renderers. Your
application owns the window, events, assets and presentation.

[Download v0.11.2](https://git.youssefamahmoud.com/mindfather/rmgui/releases/tag/v0.11.2)
· [Documentation](docs/index.md)
· [Showcase](docs/guides/showcase.md)
· [Project site](docs/site/BUILD.md)

## Draw a frame

This complete example draws three meters into memory supplied by the host.

```c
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
```

![Output from the example: three rounded meter bars at different fill levels](docs/site/assets/meters.png)

Save it as `meters.c` beside the unpacked Linux `native` archive. From the
archive directory:

```sh
cc -std=c11 -Iinclude ../meters.c librmgui.a libckdl.a -lm -o meters
./meters > meters.rgba
magick -size 360x156 -depth 8 rgba:meters.rgba meters.png
```

Use the libraries and flags in `rmgui.target` for other profiles. Match
headers to the archive: `rmgui_abi_version() == RMGUI_ABI_VERSION`.

## Try the widgets

The release includes desktop showcase builds for Linux, Windows and macOS
and a static WebAssembly showcase. Try window docking, styled controls,
and live KDL/JSON editing. See the [quick start](docs/guides/getting-started.md)
for running the demos and linking the library.

![Native RMGui showcase: a split workspace with docked tabs and a floating panel](docs/site/assets/docking.png)

[MIT license](LICENSE)
