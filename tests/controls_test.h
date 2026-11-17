#ifndef RMGUI_CONTROLS_TEST_H
#define RMGUI_CONTROLS_TEST_H
#include "rmgui/rmgui.h"
#include "rmgui/toolbar.h"
#include "rmgui/menubar.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static uint32_t digest = 2166136261u;
static void scalar(uint64_t n)
{
    for (unsigned i = 0; i < 8; ++i) {
        digest = (digest ^ (uint8_t)n) * 16777619u; n >>= 8;
    }
}
static rmgui_input_t key(rmgui_input_key_t k)
{
    rmgui_input_t in = {0}; in.kind = RMGUI_INPUT_KIND_KEY; in.u.key.key = k;
    return in;
}
static rmgui_input_t pointer(rmgui_input_kind_t kind, int x, int y)
{
    rmgui_input_t in = {0}; in.kind = kind;
    in.u.pointer.x = x; in.u.pointer.y = y; return in;
}
static rmgui_style_resolved_t popup_style(void)
{
    rmgui_style_resolved_t s = {0};
    s.item_height = 20; s.border_width = 1; s.padding_y = 1;
    s.min_width = 80; s.background = (rmgui_color_t){30, 40, 50, 255};
    s.border = (rmgui_color_t){90, 100, 110, 255};
    s.font_px = 14; s.line_height = 18; s.padding_x = 4;
    s.text = (rmgui_color_t){230, 240, 250, 255};
    return s;
}
#endif
