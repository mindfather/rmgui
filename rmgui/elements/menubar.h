#ifndef RMGUI_MENUBAR_H
#define RMGUI_MENUBAR_H
#include "context_menu.h"
typedef struct {
    const char *label;
    const rmgui_context_menu_item_t *items;
    size_t count;
    int width;
    uint32_t mnemonic;
    uint8_t disabled;
} rmgui_menubar_item_t;
typedef struct {
    const rmgui_menubar_item_t *items;
    rmgui_rect_t *rects;
    size_t count, capacity, focus, open;
    rmgui_context_menu_t popup;
    uint8_t states;
} rmgui_menubar_t;
int rmgui_menubar_init(rmgui_menubar_t *, const rmgui_menubar_item_t *,
    size_t count, rmgui_rect_t *, size_t capacity);
int rmgui_menubar_layout(rmgui_menubar_t *, rmgui_rect_t);
int rmgui_menubar_open(rmgui_menubar_t *, size_t menu);
rmgui_input_result_t rmgui_menubar_input(rmgui_menubar_t *,
    const rmgui_style_resolved_t *popup_style, rmgui_rect_t popup_rect,
    const rmgui_input_t *);
void rmgui_menubar_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_menubar_t *, const rmgui_style_resolved_t *, rmgui_rect_t clip);
void rmgui_menubar_paint(rmgui_fb_t *, rmgui_font_t *, const rmgui_menubar_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t clip);
#endif
