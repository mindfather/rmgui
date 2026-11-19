#include "hud.h"

#include <emscripten.h>

static RMGUI_LAYOUT_STORAGE(storage, HUD_NODES, 0, 0, 0, 80, 0, 4);
static hud_t hud;
static rmgui_font_t font;
static rmgui_fb_t fb;

EMSCRIPTEN_KEEPALIVE
int hud_web_init(const unsigned char *ttf, size_t len, int reduced)
{
    if (rmgui_font_init(&font, ttf, len) ||
        hud_init(&hud, &storage.storage, 1, 7) ||
        rmgui_fb_alloc(&fb, HUD_WIDTH, HUD_HEIGHT)) return -1;
    hud.reduced = reduced != 0;
    hud.window_focus = 0;
    return 0;
}

EMSCRIPTEN_KEEPALIVE
int hud_web_pointer(unsigned kind, int x, int y)
{
    static const rmgui_input_kind_t kinds[] = {
        RMGUI_INPUT_KIND_POINTER_MOVE, RMGUI_INPUT_KIND_POINTER_PRESS,
        RMGUI_INPUT_KIND_POINTER_RELEASE, RMGUI_INPUT_KIND_POINTER_LEAVE,
    };
    if (kind >= sizeof(kinds) / sizeof(*kinds)) return -1;
    return hud_input(&hud, (rmgui_input_t){.kind = kinds[kind],
                     .u.pointer = {.x = x, .y = y, .clicks = 1}});
}

EMSCRIPTEN_KEEPALIVE
int hud_web_key(int command)
{
    rmgui_input_t event = {.kind = RMGUI_INPUT_KIND_KEY};
    switch (command) {
    case 'L': event.u.key.key = RMGUI_INPUT_KEY_LEFT; break;
    case 'R': event.u.key.key = RMGUI_INPUT_KEY_RIGHT; break;
    case 'E': event.u.key.key = RMGUI_INPUT_KEY_ENTER; break;
    case 't':
    case 'm':
        event.u.key.key = RMGUI_INPUT_KEY_CHAR;
        event.u.key.codepoint = (uint32_t)command;
        break;
    default: return -1;
    }
    return hud_input(&hud, event);
}

EMSCRIPTEN_KEEPALIVE
int hud_web_options(int theme, int reduced)
{
    return hud_options(&hud, theme != 0, reduced != 0);
}

EMSCRIPTEN_KEEPALIVE
int hud_web_advance(unsigned ms)
{
    return hud_advance(&hud, ms);
}

EMSCRIPTEN_KEEPALIVE
int hud_web_focus(int active)
{
    const rmgui_input_kind_t kind = active ? RMGUI_INPUT_KIND_FOCUS_IN
                                          : RMGUI_INPUT_KIND_FOCUS_OUT;
    return hud_input(&hud, (rmgui_input_t){.kind = kind});
}

EMSCRIPTEN_KEEPALIVE
int hud_web_state(void)
{
    return hud.reduced | hud.theme << 1 | hud_running(&hud) << 2;
}

EMSCRIPTEN_KEEPALIVE
unsigned char *hud_web_pixels(void)
{
    return fb.pixels;
}

EMSCRIPTEN_KEEPALIVE
const int *hud_web_paint(int full)
{
    static int rect[4];
    rmgui_rect_t box = hud.dirty;
    if (box.w && box.h) {
        if (full) box = hud.view;
        if (hud_paint(&hud, &fb, &font, box)) return NULL;
        hud.dirty = (rmgui_rect_t){0};
    }
    rect[0] = box.x;
    rect[1] = box.y;
    rect[2] = box.w;
    rect[3] = box.h;
    return rect;
}
