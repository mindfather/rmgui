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
#include "draw_target.h"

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
 * Minimum outer size of ONE option showing `label` (NULL = empty) in `font`.
 * The indicator's scaled inset, label gap, right margin and vertical floor
 * are added to the already resolved device-pixel indicator/font metrics.
 * `scale_percent` is 1..400; NULL `rs` or invalid scale yields {0, 0}.
 */
rmgui_size_t rmgui_choice_measure(const rmgui_font_t *font,
                                  const rmgui_style_resolved_t *rs,
                                  int scale_percent, const char *label);

/*
 * Paints one option in `rect`: a checkbox or radio indicator with its
 * resolved `background`, `border`, and selected `mark`, followed by `label`
 * in resolved `text` (including disabled text). Inset, gap, vertical floor
 * and indicator strokes round at `scale_percent` (1..400); the resolved
 * metrics are not scaled again. Writes only inside rect ∩ clip.
 * CHOICE/INDICATOR replaces checkbox chrome; radios first consult
 * CHOICE/RADIO_INDICATOR, then the shared CHOICE/INDICATOR when absent.
 * Missing skins retain the complete procedural indicator; selected marks
 * and labels remain element-owned.
 * NULL fb/rs or invalid scale paints nothing; NULL label/font omits text.
 */
void rmgui_choice_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                        const rmgui_style_resolved_t *rs, int scale_percent,
                        rmgui_rect_t rect, rmgui_rect_t clip,
                        rmgui_choice_kind_t kind, const char *label);

/*
 * The indicator box rmgui_choice_paint draws for one option arranged at
 * `rect`: at the scaled 2-pixel inset from rect's left edge, centred
 * vertically, rs->indicator_size square, shrunk to fit rect.h less the
 * scaled 4-pixel vertical floor (never below 0). The label's line box
 * starts the scaled 6-pixel gap right of it. NULL `rs` or a scale_percent
 * outside 1..400 yields a zero rect.
 */
rmgui_rect_t rmgui_choice_indicator_rect(const rmgui_style_resolved_t *rs,
                                         int scale_percent, rmgui_rect_t rect);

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
 * option completes a click. KEY: SPACE acts on the focus
 * option; LEFT/UP and RIGHT/DOWN move the focus option (wrapping) and, for
 * RADIO, select it. Acting on option i reports CHANGE value i: CHECK toggles
 * i; RADIO selects i and reports only when i was not already selected. A
 * completed click also moves the focus option to i. LEAVE clears hover and
 * the held press; FOCUS_IN/FOCUS_OUT set/clear group FOCUSED. While DISABLED,
 * an inside PRESS reports REFUSED (value 0, consumed 1, captured 0); other
 * events report NONE, selection and focus do not move, and hover/FOCUSED
 * remain tracked. NULL `self`, `options` or `in` returns an all-zero result.
 */
rmgui_input_result_t rmgui_choice_input(rmgui_choice_t *self,
                                        const rmgui_rect_t *options,
                                        const rmgui_input_t *in);

/* Explicit choice destination with identical indicator and skin behavior.
 * RECORD needs prepared label glyphs and immutable sheets; failures latch. */
void rmgui_choice_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, int, rmgui_rect_t, rmgui_rect_t,
    rmgui_choice_kind_t, const char *);

#endif /* RMGUI_CHOICE_H */
