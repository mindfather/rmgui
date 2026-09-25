/*
 * rmgui_conformance/declared.c — the ONE independent declaration oracle of
 * the RMGui conformance harness (contract in internal.h).
 *
 * Responsibility: rmgui_conf_test_declared() restates the merge rule of
 * docs/rmgui-tester-round2-design.md 1.3 over the declaration, per class and
 * state SET, straight from the installed snapshot; rmgui_conf_test_state_name()
 * spells a state set through the library's own vocabulary
 * (rmgui_style_states_name). This unit is deliberately the only place the
 * expectations' declared side comes from.
 *
 * Declaration-derived, never pinned (the WYSIWYM rule):
 *   - every expected COLOR is read out of the installed rmgui_style_snapshot_t
 *     template field that the merge rule (rmgui/ui_style_resolve.c, restated
 *     independently in rmgui_conf_test_declared() here) says that state set
 *     consumes;
 *   - every expected COORDINATE is computed from the resolved record
 *     (pad_x/pad_y/border_w/track_h/thumb_w/indicator_size/font_px) or from
 *     the kernel's own arrangement (rmgui_window_frame_catalog, for WINDOW_FRAME).
 * Install a different declaration (--style <kdl>, or a mutated snapshot) and
 * every expectation re-derives. Two independent statements of the merge rule
 * is the point: a resolver that dropped FOCUSED because SELECTED was also set,
 * or a painter that ignored border_w, disagrees with the declaration and is
 * red here even though resolver and painter agree with each other.
 *
 * State owner: none — a pure function of its arguments, no counters, no
 * tables. It must never be re-sourced from the production resolver
 * (ui_style_resolve.c) or from another test family's oracle: the second,
 * independent statement of the rule is the property the gate exists to
 * protect.
 *
 * Dependencies: rmgui/ui_style_schema.h (snapshot layout, state flags),
 * internal.h. Test-only: the product never includes or links this unit.
 */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <string.h>

#include "rmgui/style_schema.h"

/* Family fixture contract: geometry, oracle, counters and assertions. */
#include "internal.h"

rmgui_conf_test_state_name_t rmgui_conf_test_state_name(rmgui_style_states_t states)
{
    rmgui_conf_test_state_name_t out;

    if (rmgui_style_states_name(states, out.text, sizeof out.text) >=
        sizeof out.text)
        (void)snprintf(out.text, sizeof out.text, "set:%u", states);
    return out;
}

/* ------------------------------------------------------- the declaration */

void rmgui_conf_test_declared(const rmgui_style_snapshot_t *s, rmgui_style_class_t class_id,
                     rmgui_style_states_t st, rmgui_conf_test_declared_t *d)
{
    const int hover = (st & RMGUI_STYLE_STATE_HOVER) != 0;
    const int pressed = (st & RMGUI_STYLE_STATE_PRESSED) != 0;
    const int focused = (st & RMGUI_STYLE_STATE_FOCUSED) != 0;
    const int disabled = (st & RMGUI_STYLE_STATE_DISABLED) != 0;
    const int selected = (st & RMGUI_STYLE_STATE_SELECTED) != 0;

    memset(d, 0, sizeof *d);
    /* The palette is what a class that declares no role of its own keeps. */
    d->text = s->colors.text;
    d->border = s->colors.border;
    d->focus = s->colors.focus;
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        /*
         * FOCUSED names the declaration's `focus` stroke and nothing else --
         * no focus face, and it is not folded into the selected treatment
         * (operator ruling, 2026-09-16). The builtin assigns `focus` the
         * same colour as `border`, which is how the DEFAULT focus is
         * unnotable while a declaration that assigns a different one still
         * shows it; check_focus_unnotable() below asserts both halves.
         */
        d->face = disabled                ? s->button.normal
                  : pressed               ? s->button.pressed
                  : (selected || hover)   ? s->button.hover
                                          : s->button.normal;
        if (disabled)
            d->fill = s->button.disabled; /* the tint, composited last */
        d->border = focused ? s->button.focus : s->button.border;
        d->focus = s->button.focus;
        d->text = s->button.text;
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        d->face = disabled                             ? s->dropdown.disabled
                  : (pressed || selected || hover)     ? s->dropdown.hover
                                                       : s->dropdown.normal;
        d->border = focused ? s->dropdown.focus : s->dropdown.border;
        /* The chevron colour is the host's argument, not a class field; the
         * sheet passes the resolved focus colour to prove the painter uses
         * what it is handed. */
        d->focus = s->dropdown.focus;
        d->text = s->dropdown.text;
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        d->face = s->slider.track;
        d->fill = s->slider.fill;
        d->thumb = pressed ? s->slider.thumb_pressed : s->slider.thumb;
        d->border = focused ? s->slider.focus : s->slider.border;
        d->focus = s->slider.focus;
        d->notch = s->slider.notch;
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        d->face = pressed ? s->radio.pressed
                  : hover ? s->radio.hover
                          : s->radio.normal;
        d->fill = s->radio.selected; /* the indicator, painted iff SELECTED */
        d->border = focused ? s->radio.focus : s->radio.border;
        d->focus = s->radio.focus;
        if (disabled)
            d->text = s->colors.text_dim;
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        d->face = pressed    ? s->list_row.hover
                  : selected ? s->list_row.selected
                  : hover    ? s->list_row.hover
                             : s->list_row.normal;
        d->text = disabled   ? s->list_row.disabled
                  : selected ? s->list_row.selected_text
                             : s->list_row.text;
        /* Selection is not focus: the selected row keeps its own border. */
        d->border = focused ? s->list_row.focus : s->list_row.border;
        d->focus = s->list_row.focus;
        break;
    case RMGUI_STYLE_CLASS_FIELD:
        d->face = s->field.surface;
        d->border = focused ? s->field.focus : s->field.border;
        if (disabled)
            d->text = s->colors.text_dim;
        break;
    case RMGUI_STYLE_CLASS_TAB:
        d->face = disabled   ? s->tab.disabled
                  : pressed  ? s->tab.pressed
                  : selected ? s->tab.selected
                  : hover    ? s->tab.hover
                             : s->tab.normal;
        d->text = s->tab.text;
        d->border = focused ? s->tab.focus : s->tab.border;
        d->focus = s->tab.focus;
        break;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
        d->title_edge = focused ? s->window_frame.title_edge
                                : s->window_frame.title_edge_inactive;
        d->title_top = focused ? s->window_frame.title_top
                               : s->window_frame.title_top_inactive;
        d->title_bot = focused ? s->window_frame.title_bot
                               : s->window_frame.title_bot_inactive;
        d->frame_inner = s->window_frame.frame_inner;
        d->frame_outer = s->window_frame.frame_outer;
        d->bevel_light = s->window_frame.bevel_light;
        d->bevel_dark = s->window_frame.bevel_dark;
        d->button_face = s->window_frame.control_face;
        d->tab_face = selected ? s->window_frame.tab_face_selected
                               : s->window_frame.tab_face;
        d->taskbar_hi = s->window_frame.taskbar_hi;
        d->taskbar_top = s->window_frame.taskbar_top;
        d->taskbar_mid = s->window_frame.taskbar_mid;
        d->taskbar_bot = s->window_frame.taskbar_bot;
        d->text = disabled ? s->window_frame.text_disabled
                           : s->window_frame.text;
        d->text_dim = s->window_frame.text_disabled;
        d->text_edge = s->window_frame.text_edge;
        d->desktop = s->window_frame.desktop;
        /* The three roles the frame shares with every other class. */
        d->border = d->title_edge;
        d->face = d->title_top;
        d->fill = d->title_bot;
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        d->surface = s->context_menu.surface;
        d->separator = s->context_menu.separator;
        d->face = disabled                ? s->context_menu.normal
                  : pressed               ? s->context_menu.pressed
                  : selected              ? s->context_menu.selected
                  : hover                 ? s->context_menu.hover
                                          : s->context_menu.normal;
        d->text = disabled   ? s->context_menu.disabled
                  : selected ? s->context_menu.selected_text
                             : s->context_menu.text;
        d->border = s->context_menu.border;
        d->focus = s->context_menu.focus;
        break;
    default:
        break;
    }
}
