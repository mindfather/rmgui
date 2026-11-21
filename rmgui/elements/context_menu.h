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
#include "ui_context.h"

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

typedef struct {
    const rmgui_context_menu_item_t *items;
    size_t count, hover, pressed, focus;
    uint8_t states;
} rmgui_context_menu_t;

int rmgui_context_menu_init(rmgui_context_menu_t *self,
                            const rmgui_context_menu_item_t *items, size_t count);

const char *rmgui_context_menu_action_label(rmgui_context_menu_action_t action);

rmgui_size_t rmgui_context_menu_measure(const rmgui_context_menu_t *self,
                                       const rmgui_style_resolved_t *rs);

rmgui_rect_t rmgui_context_menu_action_rect(const rmgui_context_menu_t *self,
                                            const rmgui_style_resolved_t *rs,
                                            rmgui_rect_t menu, size_t index);

rmgui_style_states_t rmgui_context_menu_states(const rmgui_context_menu_t *self,
                                               size_t index);

void rmgui_context_menu_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_context_menu_t *self, const rmgui_style_resolved_t *rs,
    const rmgui_style_resolved_t *actions, rmgui_rect_t rect, rmgui_rect_t clip);

rmgui_input_result_t rmgui_context_menu_input(rmgui_context_menu_t *self,
                                              const rmgui_style_resolved_t *rs,
                                              rmgui_rect_t rect,
                                              const rmgui_input_t *in);

void rmgui_context_menu_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_context_menu_t *, const rmgui_style_resolved_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t);

/** Route an event with the current menu metrics. No target or font is needed.
 * Returns REFUSED without changing the initialized menu if resolution fails. */
rmgui_input_result_t rmgui_context_menu_event(const rmgui_ui_t *ui,
    rmgui_context_menu_t *menu, rmgui_rect_t box, const rmgui_input_t *event);

/** Stage the initialized menu's labels before recording; a CPU target or
 * NULL font needs no staging. Returns 0 on success or -1 on error. */
int rmgui_context_menu_prepare(const rmgui_ui_t *ui, const rmgui_context_menu_t *menu);

/** Draw the initialized menu and resolve each row from its current state.
 * A NULL font omits labels. Returns -1 for invalid arguments or style,
 * otherwise 0; check the target for paint errors. */
int rmgui_context_menu_draw(const rmgui_ui_t *ui, const rmgui_context_menu_t *menu,
                            rmgui_rect_t box);

#endif /* RMGUI_CONTEXT_MENU_H */
