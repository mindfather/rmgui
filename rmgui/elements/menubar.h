/* Top-level menu navigation over caller-owned generic popup models. */
#ifndef RMGUI_MENUBAR_H
#define RMGUI_MENUBAR_H
#include "context_menu.h"
/** One borrowed popup and top-level label. mnemonic is an ASCII letter or
 * digit (0 disables it), width > 0, disabled is boolean. */
typedef struct {
    const char *label;
    const rmgui_context_menu_item_t *items;
    size_t count;
    int width;
    uint32_t mnemonic;
    uint8_t disabled;
} rmgui_menubar_item_t;
/** Caller-owned state and geometry, capacity >= count, count <= INT_MAX.
 * open/focus are item indices or SIZE_MAX; popup is valid while open !=
 * SIZE_MAX. Labels, arrays and geometry storage outlive the bar. */
typedef struct {
    const rmgui_menubar_item_t *items;
    rmgui_rect_t *rects;
    size_t count, capacity, focus, open;
    rmgui_context_menu_t popup;
    uint8_t states;
} rmgui_menubar_t;
/** Bind and validate all model entries. Return 0, or -1 unchanged for NULL,
 * empty/oversized storage, invalid labels/widths/booleans or popup models. */
int rmgui_menubar_init(rmgui_menubar_t *, const rmgui_menubar_item_t *,
    size_t count, rmgui_rect_t *, size_t capacity);
/** Arrange labels left-to-right. Refuse -1 unchanged when widths exceed rect
 * or edges are unrepresentable; otherwise return 0. */
int rmgui_menubar_layout(rmgui_menubar_t *, rmgui_rect_t);
/** Open one enabled menu and focus its first enabled command; 0 success,
 * -1 leaves state unchanged. Disabled commands remain in the borrowed model. */
int rmgui_menubar_open(rmgui_menubar_t *, size_t menu);
/** Handle Alt+mnemonic, horizontal traversal, Down/Enter/Space opening,
 * popup arrow navigation, hover switching while open and Escape cancellation.
 * ACTION reports the caller's command, closes popup. Popup input uses the
 * caller's arranged popup rect/style. NULL is a no-op. */
rmgui_input_result_t rmgui_menubar_input(rmgui_menubar_t *,
    const rmgui_style_resolved_t *popup_style, rmgui_rect_t popup_rect,
    const rmgui_input_t *);
/** Paint top-level labels using count extension-resolved item styles. Popup
 * paints separately through context_menu. NULL required pointers paint
 * nothing; RECORD requires prepared labels. */
void rmgui_menubar_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_menubar_t *, const rmgui_style_resolved_t *, rmgui_rect_t clip);
/** CPU equivalent with identical geometry and clipping. */
void rmgui_menubar_paint(rmgui_fb_t *, rmgui_font_t *, const rmgui_menubar_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t clip);
#endif
