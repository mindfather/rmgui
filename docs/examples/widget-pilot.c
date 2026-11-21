#include "widget-pilot.h"

#include <stdio.h>
#include <stdlib.h>

enum { WIDTH = 360, HEIGHT = 120 };
static const rmgui_rect_t reset_box = {18, 16, 116, 36};
static const rmgui_rect_t center_box = {18, 68, 116, 36};
static const rmgui_rect_t gain_box = {158, 21, 184, 26};
static const rmgui_rect_t pan_box = {158, 73, 184, 26};

typedef struct {
    rmgui_button_view_t reset, center;
    rmgui_slider_view_t gain, pan;
} mixer_t;

static int mixer_init(mixer_t *m)
{
    static const int64_t gain_marks[] = {25, 50, 75};
    static const int64_t pan_marks[] = {0};
    m->reset = (rmgui_button_view_t){.label = "Reset gain"};
    m->center = (rmgui_button_view_t){.label = "Center pan"};
    if (rmgui_slider_view_init(&m->gain, 0, 100, 65) != 0 ||
        rmgui_slider_view_init(&m->pan, -100, 100, 30) != 0)
        return -1;
    m->gain.detents = gain_marks;
    m->gain.detent_count = sizeof gain_marks / sizeof *gain_marks;
    m->pan.detents = pan_marks;
    m->pan.detent_count = sizeof pan_marks / sizeof *pan_marks;
    return 0;
}

enum mixer_control { RESET, CENTER, GAIN, PAN };

static rmgui_input_result_t mixer_event(mixer_t *m, const rmgui_ui_t *ui,
    enum mixer_control control, const rmgui_input_t *event)
{
    switch (control) {
    case RESET: {
        rmgui_input_result_t result = rmgui_button_event(&m->reset, reset_box, event);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE)
            result.repaint |= rmgui_slider_view_set_value(&m->gain, 50);
        return result;
    }
    case CENTER: {
        rmgui_input_result_t result = rmgui_button_event(&m->center, center_box, event);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE)
            result.repaint |= rmgui_slider_view_set_value(&m->pan, 0);
        return result;
    }
    case GAIN: return rmgui_slider_event(ui, &m->gain, gain_box, event);
    case PAN:  return rmgui_slider_event(ui, &m->pan, pan_box, event);
    }
    return (rmgui_input_result_t){0};
}

/* This driver routes events as a host would after hit-testing or focus. */
static void mixer_demo(mixer_t *m, const rmgui_ui_t *ui)
{
    rmgui_input_t event = {.kind = RMGUI_INPUT_KIND_FOCUS_IN};
    mixer_event(m, ui, GAIN, &event);
    event = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_KEY,
                            .u.key = {.key = RMGUI_INPUT_KEY_RIGHT}};
    mixer_event(m, ui, GAIN, &event);
    event.kind = RMGUI_INPUT_KIND_FOCUS_OUT;
    mixer_event(m, ui, GAIN, &event);

    event = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_POINTER_PRESS,
                            .u.pointer = {.x = 43, .y = 35}};
    mixer_event(m, ui, RESET, &event);
    event.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    mixer_event(m, ui, RESET, &event);
    event.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
    mixer_event(m, ui, RESET, &event);

    event = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_POINTER_PRESS,
                            .u.pointer = {.x = 310, .y = 85}};
    mixer_event(m, ui, PAN, &event);  /* capture held */
}

static int mixer_draw(const mixer_t *m, const rmgui_ui_t *ui)
{
    rmgui_fb_clear_to(ui->target, (rmgui_color_t){29, 36, 49, 255});
    if (rmgui_button_draw(ui, &m->reset, reset_box) != 0 ||
        rmgui_button_draw(ui, &m->center, center_box) != 0 ||
        rmgui_slider_draw(ui, &m->gain, gain_box) != 0)
        return -1;
    return rmgui_slider_draw(ui, &m->pan, pan_box);
}

/* Emits a 360x120 RGBA8 frame. See docs/site/BUILD.md for the command. */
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
        static uint8_t pixels[WIDTH * HEIGHT * 4];
        rmgui_fb_t fb = {WIDTH, HEIGHT, pixels};
        rmgui_target_t target = rmgui_target_cpu(&fb);
        rmgui_ui_t ui = {0};
        mixer_t mixer;
        if (mixer_init(&mixer) != 0) {
            fail = 1;
        } else {
            mixer_demo(&mixer, &ui);
            ui.target = &target;
            ui.font = &font;
            ui.clip = (rmgui_rect_t){0, 0, WIDTH, HEIGHT};
            fail = mixer_draw(&mixer, &ui) != 0 ||
                   fwrite(pixels, 1, sizeof pixels, stdout) != sizeof pixels;
        }
        rmgui_font_fini(&font);
    }
    free(bytes);
    return fail;
}
