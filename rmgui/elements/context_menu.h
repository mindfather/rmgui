/* context_menu.h — the context menu element: the fixed edit-action
 * vocabulary, its geometry, painter and input. */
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

/* The menu's actions, in painted order. */
typedef enum {
    RMGUI_CONTEXT_MENU_ACTION_CUT,
    RMGUI_CONTEXT_MENU_ACTION_COPY,
    RMGUI_CONTEXT_MENU_ACTION_PASTE,
    RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL,
    RMGUI_CONTEXT_MENU_ACTION_COUNT
} rmgui_context_menu_action_t;

/* The `hover` / `pressed` / `focus` value meaning "no action". */
#define RMGUI_CONTEXT_MENU_NONE 0xFFu

/*
 * Retained menu state, caller-owned, written by rmgui_context_menu_init and
 * rmgui_context_menu_input; the host owns `disabled` (bit a: action a
 * disabled) and RMGUI_STYLE_STATE_DISABLED in `states`. hover, pressed and
 * focus are an action or RMGUI_CONTEXT_MENU_NONE.
 */
typedef struct {
    uint8_t hover;    /* action under the pointer */
    uint8_t pressed;  /* action the held press began on */
    uint8_t focus;    /* action ENTER picks */
    uint8_t disabled; /* host: bit a disables action a */
    uint8_t states;   /* menu FOCUSED (input), DISABLED (host) */
} rmgui_context_menu_t;

/*
 * Resets `self` to a menu with no hovered, pressed or focused action and
 * `disabled_mask` disabling actions. Returns 0, or -1 (self unchanged) when
 * self is NULL or disabled_mask has a bit >= RMGUI_CONTEXT_MENU_ACTION_COUNT.
 */
int rmgui_context_menu_init(rmgui_context_menu_t *self, unsigned disabled_mask);

/* Static English label of `action`; "" for a value outside the enum. */
const char *rmgui_context_menu_action_label(rmgui_context_menu_action_t action);

/*
 * Outer size of the menu: rs->min_width-wide action rows plus border and
 * padding on both sides; RMGUI_CONTEXT_MENU_ACTION_COUNT rows of
 * rs->item_height, the separator gap and border and padding on both ends.
 * rs NULL returns {0, 0}.
 */
rmgui_size_t rmgui_context_menu_measure(const rmgui_style_resolved_t *rs);

/*
 * Row rect of `action` inside a menu arranged at `menu`: inset by
 * border_width horizontally, stacked from border_width + padding_y at
 * rs->item_height per row, with the separator gap before SELECT_ALL.
 * rs NULL or an action outside the enum returns a zero-size rect at menu's origin.
 */
rmgui_rect_t rmgui_context_menu_action_rect(const rmgui_style_resolved_t *rs,
                                            rmgui_rect_t menu,
                                            rmgui_context_menu_action_t action);

/*
 * State set of `action`: HOVER under the pointer, PRESSED while pressed and
 * hovered, FOCUSED for the focused action, DISABLED for a disabled action or
 * while the menu is. An action outside the enum returns NORMAL.
 */
rmgui_style_states_t rmgui_context_menu_states(const rmgui_context_menu_t *self,
                                               rmgui_context_menu_action_t action);

/*
 * Paints the menu at `rect`: rs's background and border_width border,
 * a one-pixel separator before SELECT_ALL when rs->separator_gap > 0,
 * and each action
 * row with its own record `actions[a]` (item_background, item_border_focused
 * ring under FOCUSED, label in `font`). The host resolves `actions[a]` for
 * rmgui_context_menu_states(a). No pixel outside the intersection of rect
 * and clip is written. fb, rs or actions NULL paints nothing; a NULL font
 * paints no labels.
 */
void rmgui_context_menu_paint(
    rmgui_fb_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
    const rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT],
    rmgui_rect_t rect, rmgui_rect_t clip);

/*
 * Applies one event to the menu arranged at `rect` with container record
 * `rs`. A click (press and release on the same enabled action) or ENTER on
 * the focused enabled action returns ACTION, value = the action; a press on
 * a disabled action returns REFUSED (value 0, consumed 1, captured 0).
 * UP/DOWN move focus to the previous/next enabled action, wrapping; ESC or
 * a press outside `rect` returns CANCEL (outside press is not consumed).
 * ACTION and CANCEL reset hover, pressed and focus: the host closes the
 * menu. While open the host delivers every pointer and key event first.
 * Other keys are not consumed. A DISABLED menu refuses every inside press,
 * tracks HOVER/FOCUSED, and still cancels on an outside press; other events
 * report NONE. self, rs or in NULL returns NONE.
 */
rmgui_input_result_t rmgui_context_menu_input(rmgui_context_menu_t *self,
                                              const rmgui_style_resolved_t *rs,
                                              rmgui_rect_t rect,
                                              const rmgui_input_t *in);

/* Explicit menu destination with CPU geometry and action-state behavior.
 * RECORD needs prepared action glyphs and immutable sheets; failures latch. */
void rmgui_context_menu_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *,
    const rmgui_style_resolved_t [RMGUI_CONTEXT_MENU_ACTION_COUNT],
    rmgui_rect_t, rmgui_rect_t);

#endif /* RMGUI_CONTEXT_MENU_H */
