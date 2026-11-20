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

static int chart_input(const rmgui_input_t *in)
{
    int before = widgets.chart_index;
    int index = before;
    int capture = 0;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
        in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        size_t hit;
        int y = in->u.pointer.y;
        if (y >= specimen_chart_box.y && y < specimen_chart_box.y + specimen_chart_box.h &&
            rmgui_chart_plot_hit(&specimen_chart_box, &specimen_chart_view,
                                 &widgets.series, in->u.pointer.x, &hit) == 0) {
            index = (int)hit;
            capture = in->kind == RMGUI_INPUT_KIND_POINTER_PRESS;
        }
    } else if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN && index < 0) {
        index = 0;
    } else if (in->kind == RMGUI_INPUT_KIND_KEY) {
        int last = (int)rmgui_chart_series_count(&widgets.series) - 1;
        switch (in->u.key.key) {
            case RMGUI_INPUT_KEY_LEFT:
            case RMGUI_INPUT_KEY_DOWN: index = index > 0 ? index - 1 : 0; break;
            case RMGUI_INPUT_KEY_RIGHT:
            case RMGUI_INPUT_KEY_UP: index = index < last ? index + 1 : last; break;
            case RMGUI_INPUT_KEY_HOME: index = 0; break;
            case RMGUI_INPUT_KEY_END: index = last; break;
            default: break;
        }
    }
    widgets.chart_index = index;
    return (index != before) | (capture << 2);
}

int specimen_web_chart_index(void)
{
    return widgets.chart_index;
}

int specimen_web_chart_value(void)
{
    uint32_t time;
    int32_t value;
    return rmgui_chart_series_at(&widgets.series, (size_t)widgets.chart_index, &time, &value)
        == 0 ? value : -1;
}

/* 0–3 pointer, 4–5 focus, 6+ keyboard. Return repaint, activation and pointer
 * capture flags. JS does not reproduce RMGui's hit testing or value math. */
int specimen_web_input(enum specimen_id id, unsigned action, int x, int y, int shift)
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
        in = (rmgui_input_t){.kind = kinds[action], .u.pointer = {
            .x = x, .y = y, .clicks = 1, .mods = shift ? RMGUI_INPUT_MOD_SHIFT : 0}};
    } else {
        action -= sizeof(kinds) / sizeof(*kinds);
        if (action >= sizeof(keys) / sizeof(*keys)) return -1;
        in = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_KEY, .u.key = {
            .key = keys[action], .mods = shift ? RMGUI_INPUT_MOD_SHIFT : 0}};
    }

    rmgui_input_result_t result;
    if (id == SPECIMEN_BUTTON) {
        result = rmgui_button_input(&widgets.button, specimen_button_box, &in);
    } else if (id == SPECIMEN_SLIDER) {
        rmgui_style_resolved_t style;
        if (rmgui_style_resolve(&theme, RMGUI_STYLE_CLASS_SLIDER, widgets.slider.states,
                                17, 100, &style) != 0) return -1;
        result = rmgui_slider_input(&widgets.slider, &style, specimen_slider_box, &in);
    } else if (id == SPECIMEN_CHART) {
        return chart_input(&in);
    } else if (id == SPECIMEN_RICH_TEXT) {
        result = rmgui_richtext_input(&widgets.rich, specimen_rich_box, &in);
    } else {
        return -1;
    }
    return result.repaint | ((result.kind == RMGUI_INPUT_RESULT_ACTIVATE) << 1) |
           (result.captured << 2) | ((result.cursor == RMGUI_CURSOR_POINTER) << 3);
}

int specimen_web_slider_value(void)
{
    return (int)widgets.slider.value;
}
