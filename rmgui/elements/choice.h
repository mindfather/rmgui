/* choice.h — the choice element: a group of checkbox or radio options, each
 * an indicator plus its label. Style class RADIO. */
#ifndef RMGUI_CHOICE_H
#define RMGUI_CHOICE_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"

/* How options select: CHECK toggles each option independently, RADIO keeps
 * exactly one option selected. */
typedef enum { RMGUI_CHOICE_KIND_CHECK, RMGUI_CHOICE_KIND_RADIO } rmgui_choice_kind_t;

/* Most options one group holds. */
#define RMGUI_CHOICE_MAX_OPTIONS 8u

/* The `hover`/`pressed` value meaning "no option". */
#define RMGUI_CHOICE_NONE 0xFFu

/*
 * Retained group state, built by rmgui_choice_init.
 * `kind`     rmgui_choice_kind_t.
 * `count`    options, 1..RMGUI_CHOICE_MAX_OPTIONS.
 * `selected` bit i set: option i selected; RADIO keeps exactly one bit.
 * `hover`    option under the pointer, or RMGUI_CHOICE_NONE (input-owned).
 * `pressed`  option a held press began on, or RMGUI_CHOICE_NONE (input-owned).
 * `focus`    option keyboard input acts on, < count (input-owned).
 * `states`   group FOCUSED (input-owned) and DISABLED (host-owned).
 */
typedef struct {
    uint8_t kind;
    uint8_t count;
    uint8_t selected;
    uint8_t hover;
    uint8_t pressed;
    uint8_t focus;
    uint8_t states;
} rmgui_choice_t;

/*
 * Initializes `self` as a `kind` group of `count` options with the options
 * in `selected_mask` selected, no hover/press, focus on the lowest selected
 * option (0 when none) and an empty state set. Returns 0, or -1 with `self`
 * unchanged when `self` is NULL, `kind` is not a rmgui_choice_kind_t, `count`
 * is 0 or above RMGUI_CHOICE_MAX_OPTIONS, the mask has a bit at or above
 * `count`, or a RADIO mask does not have exactly one bit.
 */
int rmgui_choice_init(rmgui_choice_t *self, rmgui_choice_kind_t kind,
                      size_t count, unsigned selected_mask);

/*
 * Minimum outer size of ONE option showing `label` (NULL = empty) in `font`:
 * the indicator, its margins and the label's single-line width, by the
 * taller of the text line and the indicator (`rs->min_h`). `rs` is resolved
 * for RADIO; NULL yields {0, 0}.
 */
rmgui_size_t rmgui_choice_measure(const rmgui_font_t *font,
                                  const rmgui_style_resolved_t *rs,
                                  const char *label);

/*
 * Paints one option in `rect`: a `kind` indicator (checkbox: `rs->face` box,
 * `rs->border` stroke; radio: `rs->border` rim, `rs->face` disc) of
 * `rs->indicator_size` (at most rect.h - 4) at rect.x + 2, centred
 * vertically, marked in `rs->fill` when `rs->states` holds SELECTED, then
 * `label` in `font` and `rs->text` six pixels right of the indicator, its
 * line box centred vertically. Writes only pixels inside the intersection
 * of `rect` and `clip`. NULL `fb` or `rs` paints nothing; NULL `label` or
 * `font` paints no label.
 */
void rmgui_choice_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                        rmgui_rect_t clip, rmgui_choice_kind_t kind,
                        const char *label);

/*
 * The state set to paint option `option` with: SELECTED from `selected`,
 * HOVER when hovered, PRESSED when pressed and hovered (never while
 * DISABLED), FOCUSED when the group is FOCUSED and `option` is the focus
 * option, DISABLED from the group. 0 for a NULL `self` or `option >= count`.
 */
rmgui_style_states_t rmgui_choice_states(const rmgui_choice_t *self,
                                         size_t option);

/*
 * Applies one event to the group whose options are arranged at
 * `options[0..count)`. Pointer: the first option rect containing the pointer
 * is hovered; PRESS on an option holds it (`captured`); RELEASE on the held
 * option completes a click. KEY while FOCUSED: SPACE acts on the focus
 * option; LEFT/UP and RIGHT/DOWN move the focus option (wrapping) and, for
 * RADIO, select it. Acting on option i reports CHANGE value i: CHECK toggles
 * i; RADIO selects i and reports only when i was not already selected. A
 * completed click also moves the focus option to i. LEAVE clears hover and
 * the held press; FOCUS_IN/FOCUS_OUT set/clear group FOCUSED. While DISABLED
 * no result is reported, nothing is held or selected and the focus option
 * does not move; hover and FOCUSED are still tracked. NULL `self`, `options`
 * or `in` returns an all-zero result.
 */
rmgui_input_result_t rmgui_choice_input(rmgui_choice_t *self,
                                        const rmgui_rect_t *options,
                                        const rmgui_input_t *in);

#endif /* RMGUI_CHOICE_H */
