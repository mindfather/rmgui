#ifndef RMGUI_TOOLBAR_H
#define RMGUI_TOOLBAR_H

#include "context_menu.h"
#include "layout.h"

typedef enum { RMGUI_TOOLBAR_BUTTON, RMGUI_TOOLBAR_TOGGLE,
    RMGUI_TOOLBAR_SEPARATOR, RMGUI_TOOLBAR_CUSTOM } rmgui_toolbar_kind_t;
typedef void (*rmgui_toolbar_custom_fn)(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, void *);
typedef struct {
    const char *label;
    int extent;
    unsigned group;
    rmgui_toolbar_kind_t kind;
    uint8_t disabled, checked;
    rmgui_toolbar_custom_fn paint;
    void *user;
} rmgui_toolbar_item_t;
typedef struct {
    rmgui_toolbar_item_t *items;
    rmgui_rect_t *rects;
    rmgui_context_menu_item_t *overflow_items;
    size_t count, capacity, visible, focus, pressed;
    rmgui_context_menu_t overflow;
    rmgui_rect_t rect, chevron;
    uint8_t vertical, open, states;
} rmgui_toolbar_t;
int rmgui_toolbar_init(rmgui_toolbar_t *, rmgui_toolbar_item_t *, size_t count,
    rmgui_rect_t *, rmgui_context_menu_item_t *, size_t capacity, int vertical);
int rmgui_toolbar_layout(rmgui_toolbar_t *, rmgui_rect_t, int chevron_extent);
int rmgui_toolbar_node(const rmgui_toolbar_t *, size_t item, uint64_t id,
    rmgui_layout_node_t *out);
rmgui_input_result_t rmgui_toolbar_input(rmgui_toolbar_t *, rmgui_rect_t popup_rect,
    const rmgui_style_resolved_t *popup_style, const rmgui_input_t *);
void rmgui_toolbar_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_toolbar_t *, const rmgui_style_resolved_t *items,
    const rmgui_style_resolved_t *chevron, rmgui_rect_t clip);
void rmgui_toolbar_paint(rmgui_fb_t *, rmgui_font_t *, const rmgui_toolbar_t *,
    const rmgui_style_resolved_t *, const rmgui_style_resolved_t *, rmgui_rect_t);
#endif
