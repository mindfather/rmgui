/* Caller-owned toolbar layout, roving focus and trailing overflow menu. */
#ifndef RMGUI_TOOLBAR_H
#define RMGUI_TOOLBAR_H

#include "context_menu.h"
#include "layout.h"

/** Item kind; CUSTOM delegates painting to its borrowed callback. */
typedef enum { RMGUI_TOOLBAR_BUTTON, RMGUI_TOOLBAR_TOGGLE,
    RMGUI_TOOLBAR_SEPARATOR, RMGUI_TOOLBAR_CUSTOM } rmgui_toolbar_kind_t;
/** Paint a custom item without allocation; coordinates and clip are absolute. */
typedef void (*rmgui_toolbar_custom_fn)(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, void *);
/** Borrowed label and callback; extent is positive main-axis pixels. Adjacent
 * nonzero equal group IDs stay together during overflow. disabled/checked are
 * boolean, written by the caller; input flips checked only for TOGGLE. */
typedef struct {
    const char *label;
    int extent;
    unsigned group;
    rmgui_toolbar_kind_t kind;
    uint8_t disabled, checked;
    rmgui_toolbar_custom_fn paint;
    void *user;
} rmgui_toolbar_item_t;
/** Caller-owned arrays each hold capacity entries and must be disjoint.
 * Geometry/model buffers are overwritten by layout; no allocation occurs.
 * count <= INT_MAX is the input result and overflow command ceiling. */
typedef struct {
    rmgui_toolbar_item_t *items;
    rmgui_rect_t *rects;
    rmgui_context_menu_item_t *overflow_items;
    size_t count, capacity, visible, focus, pressed;
    rmgui_context_menu_t overflow;
    rmgui_rect_t rect, chevron;
    uint8_t vertical, open, states;
} rmgui_toolbar_t;
/** Bind nonempty arrays; vertical is boolean. Return 0, or -1 unchanged for
 * NULL, invalid items, count > capacity/INT_MAX or invalid orientation. */
int rmgui_toolbar_init(rmgui_toolbar_t *, rmgui_toolbar_item_t *, size_t count,
    rmgui_rect_t *, rmgui_context_menu_item_t *, size_t capacity, int vertical);
/** Arrange leading groups in rect and reserve chevron_extent pixels when
 * trailing items overflow. Rect must have positive extents and representable
 * edges; chevron_extent > 0. Return 0 or -1 with state/storage unchanged.
 * Trailing separators are moved into overflow rather than stranded onscreen. */
int rmgui_toolbar_layout(rmgui_toolbar_t *, rmgui_rect_t, int chevron_extent);
/** Build one layout-kernel declaration for a visible item. Caller supplies
 * unique nonzero id. Return 0, or -1 with out unchanged. */
int rmgui_toolbar_node(const rmgui_toolbar_t *, size_t item, uint64_t id,
    rmgui_layout_node_t *out);
/** Pointer/keyboard input; arrows rove enabled visible items, Home/End jump,
 * Enter/Space activate. ACTION value is original item index. Chevron or
 * Down (row) / Right (column) opens overflow; route popup input with
 * popup_rect until open becomes zero. NULL input/self reports NONE. */
rmgui_input_result_t rmgui_toolbar_input(rmgui_toolbar_t *, rmgui_rect_t popup_rect,
    const rmgui_style_resolved_t *popup_style, const rmgui_input_t *);
/** Paint arranged items and chevron using extension-resolved styles indexed
 * by original item; caller paints open overflow through context_menu. NULL
 * required pointers paint nothing. RECORD needs prepared label glyphs. */
void rmgui_toolbar_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_toolbar_t *, const rmgui_style_resolved_t *items,
    const rmgui_style_resolved_t *chevron, rmgui_rect_t clip);
/** CPU equivalent of paint_to, with identical geometry and clipping. */
void rmgui_toolbar_paint(rmgui_fb_t *, rmgui_font_t *, const rmgui_toolbar_t *,
    const rmgui_style_resolved_t *, const rmgui_style_resolved_t *, rmgui_rect_t);
#endif
