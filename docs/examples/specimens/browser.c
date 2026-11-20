#include "paint.h"

static rmgui_font_t fonts[SPECIMEN_FACE_COUNT];
static rmgui_style_snapshot_t theme;
static specimen_widgets_t widgets;
static uint8_t pixels[SPECIMEN_WIDTH * SPECIMEN_LARGE * 4];

/* Install a face once. Its bytes must outlive the module. Returns 0 or -1. */
int specimen_web_font(unsigned face, const unsigned char *bytes, size_t len)
{
    if (face >= SPECIMEN_FACE_COUNT)
        return -1;
    return rmgui_font_init(&fonts[face], bytes, len);
}

/* Paint using the installed faces. Returns RGBA8 pixels valid until the next
 * paint, or NULL on failure or if the canvas dimensions do not match. */
const uint8_t *specimen_web_paint(enum specimen_id id, int width, int height)
{
    static int theme_ready;
    if (!theme_ready) {
        if (specimen_theme_init(&theme) != 0 || specimen_widgets_init(&widgets) != 0)
            return NULL;
        theme_ready = 1;
    }
    rmgui_fb_t fb = {.pixels = pixels};
    if (specimen_paint(id, &fb, &theme, fonts, &widgets) != 0 ||
        width != fb.width || height != fb.height)
        return NULL;
    return pixels;
}

/* 0–3 pointer, 4–5 focus, 6+ keyboard. Return repaint, activation and pointer
 * capture flags. JS does not reproduce RMGui's hit testing or value math. */
int specimen_web_input(enum specimen_id id, unsigned action, int x, int y)
{
    static const rmgui_input_kind_t kinds[] = {
        RMGUI_INPUT_KIND_POINTER_MOVE, RMGUI_INPUT_KIND_POINTER_PRESS,
        RMGUI_INPUT_KIND_POINTER_RELEASE, RMGUI_INPUT_KIND_POINTER_LEAVE,
        RMGUI_INPUT_KIND_FOCUS_IN, RMGUI_INPUT_KIND_FOCUS_OUT,
    };
    static const rmgui_input_key_t keys[] = {
        RMGUI_INPUT_KEY_ENTER, RMGUI_INPUT_KEY_SPACE, RMGUI_INPUT_KEY_LEFT,
        RMGUI_INPUT_KEY_RIGHT, RMGUI_INPUT_KEY_UP, RMGUI_INPUT_KEY_DOWN,
        RMGUI_INPUT_KEY_HOME, RMGUI_INPUT_KEY_END, RMGUI_INPUT_KEY_PAGE_UP,
        RMGUI_INPUT_KEY_PAGE_DOWN,
    };
    rmgui_input_t in;
    if (action < sizeof(kinds) / sizeof(*kinds)) {
        in = (rmgui_input_t){.kind = kinds[action], .u.pointer = {.x = x, .y = y, .clicks = 1}};
    } else {
        action -= sizeof(kinds) / sizeof(*kinds);
        if (action >= sizeof(keys) / sizeof(*keys)) return -1;
        in = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_KEY, .u.key.key = keys[action]};
    }

    rmgui_input_result_t result;
    if (id == SPECIMEN_BUTTON) {
        result = rmgui_button_input(&widgets.button, specimen_button_box, &in);
    } else if (id == SPECIMEN_SLIDER) {
        rmgui_style_resolved_t style;
        if (rmgui_style_resolve(&theme, RMGUI_STYLE_CLASS_SLIDER, widgets.slider.states,
                                17, 100, &style) != 0) return -1;
        result = rmgui_slider_input(&widgets.slider, &style, specimen_slider_box, &in);
    } else {
        return -1;
    }
    return result.repaint | ((result.kind == RMGUI_INPUT_RESULT_ACTIVATE) << 1) |
           (result.captured << 2);
}

int specimen_web_slider_value(void)
{
    return (int)widgets.slider.value;
}
