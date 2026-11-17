/* context_menu.h — caller-owned context menu model, geometry, paint and input. */
#ifndef RMGUI_CONTEXT_MENU_H
#define RMGUI_CONTEXT_MENU_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "draw_target.h"

/* Optional edit-command vocabulary; menus always supply their own items. */
typedef enum {
    RMGUI_CONTEXT_MENU_ACTION_CUT,
    RMGUI_CONTEXT_MENU_ACTION_COPY,
    RMGUI_CONTEXT_MENU_ACTION_PASTE,
    RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL,
    RMGUI_CONTEXT_MENU_ACTION_COUNT
} rmgui_context_menu_action_t;

#define RMGUI_CONTEXT_MENU_NONE SIZE_MAX

typedef struct {
    const char *label;
    int command;
    uint8_t disabled, separator_before;
} rmgui_context_menu_item_t;

/* Borrows the model and labels: they must remain live while the menu is used.
 * The caller may change item flags between events (through its mutable array).
 * hover, pressed and focus are model indices, or RMGUI_CONTEXT_MENU_NONE.
 * Input owns FOCUSED in states; the host owns DISABLED. */
typedef struct {
    const rmgui_context_menu_item_t *items;
    size_t count, hover, pressed, focus;
    uint8_t states;
} rmgui_context_menu_t;

/* Stores a borrowed model and clears interaction state. count <= INT_MAX;
 * items may be NULL only for an empty menu. Every label must be non-NULL and
 * both item flags must be 0 or 1. Returns -1 without changing self on refusal. */
int rmgui_context_menu_init(rmgui_context_menu_t *self,
                            const rmgui_context_menu_item_t *items, size_t count);

/* Static English label for the optional edit vocabulary; invalid returns "". */
const char *rmgui_context_menu_action_label(rmgui_context_menu_action_t action);

/* min_width plus horizontal border/padding; count rows of item_height plus
 * vertical border/padding and separator_gap for each separator_before flag.
 * NULL arguments or unrepresentable geometry return {0, 0}. */
rmgui_size_t rmgui_context_menu_measure(const rmgui_context_menu_t *self,
                                       const rmgui_style_resolved_t *rs);

/* Rows inset horizontally by border_width, vertically by border_width +
 * padding_y, with separator_gap before each flagged row. Invalid arguments or
 * unrepresentable geometry return a zero-size rectangle at menu's origin. */
rmgui_rect_t rmgui_context_menu_action_rect(const rmgui_context_menu_t *self,
                                            const rmgui_style_resolved_t *rs,
                                            rmgui_rect_t menu, size_t index);

/* Per-index HOVER, PRESSED (only while hovered), FOCUSED and DISABLED states.
 * Invalid index or NULL self returns NORMAL. */
rmgui_style_states_t rmgui_context_menu_states(const rmgui_context_menu_t *self,
                                               size_t index);

/* actions contains self->count resolved item styles. Paints the container,
 * model separators and labels, clipped to rect intersect clip. NULL self, fb,
 * rs or (for a nonempty menu) actions paints nothing; NULL font omits labels. */
void rmgui_context_menu_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_context_menu_t *self, const rmgui_style_resolved_t *rs,
    const rmgui_style_resolved_t *actions, rmgui_rect_t rect, rmgui_rect_t clip);

/* Click or ENTER/SPACE activates an enabled item with ACTION value = command.
 * UP/DOWN wrap through enabled items; HOME/END choose first/last enabled item.
 * ESCAPE or an outside press cancels; ACTION/CANCEL clear interaction indices.
 * Disabled items refuse inside presses; disabled menus track hover/focus and
 * still cancel outside. An outside press is not consumed. Other keys are not
 * consumed. NULL self, rs or in returns NONE. The host delivers events first
 * while the menu is open and closes it after ACTION/CANCEL. */
rmgui_input_result_t rmgui_context_menu_input(rmgui_context_menu_t *self,
                                              const rmgui_style_resolved_t *rs,
                                              rmgui_rect_t rect,
                                              const rmgui_input_t *in);

/* Explicit destination; RECORD needs prepared model-label glyphs and immutable
 * sheets. Geometry and item-state behavior match the framebuffer painter. */
void rmgui_context_menu_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_context_menu_t *, const rmgui_style_resolved_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t);

#endif /* RMGUI_CONTEXT_MENU_H */
