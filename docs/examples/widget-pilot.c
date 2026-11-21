#include "widget-pilot.h"

#include <stdio.h>
#include <stdlib.h>

/* Reset and Gain share a style binding. The host still routes input and
 * decides what activating Reset means. Geometry is supplied by the layout. */
static int draw_controls(rmgui_target_t *target, rmgui_font_t *font)
{
    static const int64_t detents[] = {25, 50, 75};
    pilot_button_t reset = {.label = "Reset gain"};
    pilot_slider_t gain = {.detents = detents, .detent_count = 3};
    if (rmgui_slider_init(&gain.state, 0, 100, 65) != 0) return -1;
    pilot_styles_t styles;
    pilot_styles_bind(&styles, rmgui_style_builtin(), 17, 100);
    const rmgui_rect_t button_box = {18, 20, 116, 36};
    const rmgui_rect_t slider_box = {158, 25, 184, 26};
    const pilot_paint_t paint = {&styles, target, font, {0, 0, 360, 76}};

    /* The host routes Right to Gain, then Enter to Reset. */
    rmgui_input_t event = {.kind = RMGUI_INPUT_KIND_KEY,
                           .u.key = {.key = RMGUI_INPUT_KEY_RIGHT}};
    rmgui_input_result_t result = pilot_slider_input(&gain, &styles, slider_box, &event);
    if (result.kind != RMGUI_INPUT_RESULT_CHANGE) return -1;
    event.u.key.key = RMGUI_INPUT_KEY_ENTER;
    result = pilot_button_input(&reset, button_box, &event);
    if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) gain.state.value = 50;

    rmgui_fb_clear_to(target, (rmgui_color_t){29, 36, 49, 255});
    if (pilot_button_paint(&reset, &paint, button_box) != 0) return -1;
    return pilot_slider_paint(&gain, &paint, slider_box);
}

/* Emits a 360x76 RGBA8 frame. See docs/site/BUILD.md for the command. */
int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "Usage: %s FONT.ttf > controls.rgba\n", argv[0]);
        return 1;
    }
    FILE *file = fopen(argv[1], "rb");
    if (!file) return 1;
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    unsigned char *bytes = size > 0 ? malloc((size_t)size) : NULL;
    int fail = !bytes || fseek(file, 0, SEEK_SET) != 0 ||
               fread(bytes, 1, (size_t)size, file) != (size_t)size;
    fail |= fclose(file) != 0;
    rmgui_font_t font;
    if (!fail) fail = rmgui_font_init(&font, bytes, (size_t)size) != 0;
    if (!fail) {
        static uint8_t pixels[360 * 76 * 4];
        rmgui_fb_t fb = {360, 76, pixels};
        rmgui_target_t target = rmgui_target_cpu(&fb);
        fail = draw_controls(&target, &font) != 0 ||
               fwrite(pixels, 1, sizeof pixels, stdout) != sizeof pixels;
        rmgui_font_fini(&font);
    }
    free(bytes);
    return fail;
}
