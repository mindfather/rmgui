#ifndef RMGUI_MENUBAR_H
#define RMGUI_MENUBAR_H
#include "context_menu.h"
#include "ui_context.h"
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

/** Stage top-level labels using one borrowed resolved style per item before recording.
 * The host stages the popup separately. Returns 0 on success or when no glyphs
 * are needed, -1 on error. */
int rmgui_menubar_prepare(const rmgui_ui_t *ui, const rmgui_menubar_t *menubar,
    const rmgui_style_resolved_t *styles);

/** Draw initialized, arranged top-level items using one borrowed resolved style per item.
 * A NULL font omits labels. Returns -1 for invalid arguments, otherwise 0;
 * paint errors latch on the target. */
int rmgui_menubar_draw(const rmgui_ui_t *ui, const rmgui_menubar_t *menubar,
    const rmgui_style_resolved_t *styles);
#endif
