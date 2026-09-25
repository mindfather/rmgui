/* context_menu.h — the context menu element: action vocabulary, geometry and painter. */
#ifndef RMGUI_CONTEXT_MENU_H
#define RMGUI_CONTEXT_MENU_H

#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"

/*
 * The context menu vocabulary is part of the element: every host gets the
 * same actions and order instead of constructing a program-local popup.
 * The host resolves one CONTEXT_MENU record per action with that action's
 * combinable state set, plus one NORMAL record for the container.
 */
typedef enum {
    RMGUI_CONTEXT_MENU_ACTION_CUT,
    RMGUI_CONTEXT_MENU_ACTION_COPY,
    RMGUI_CONTEXT_MENU_ACTION_PASTE,
    RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL,
    RMGUI_CONTEXT_MENU_ACTION_COUNT
} rmgui_context_menu_action_t;

const char *rmgui_context_menu_action_label(rmgui_context_menu_action_t action);
void rmgui_context_menu_measure(const rmgui_style_resolved_t *style,
                                    int *width, int *height);
rmgui_rect_t rmgui_context_menu_action_rect(
    rmgui_rect_t menu, const rmgui_style_resolved_t *style,
    rmgui_context_menu_action_t action);
void rmgui_context_menu_paint(
    rmgui_fb_t *fb, rmgui_rect_t menu, rmgui_rect_t clip,
    const rmgui_style_resolved_t *menu_style,
    const rmgui_style_resolved_t
        action_styles[RMGUI_CONTEXT_MENU_ACTION_COUNT]);

#endif /* RMGUI_CONTEXT_MENU_H */
