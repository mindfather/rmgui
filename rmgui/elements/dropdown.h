/* dropdown.h — the dropdown element: a closed row showing the selected
 * option and a popup of option rows the host declares while it is open. */
#ifndef RMGUI_DROPDOWN_H
#define RMGUI_DROPDOWN_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "style.h"
#include "draw_target.h"

/* Largest option count a dropdown holds. */
#define RMGUI_DROPDOWN_MAX_OPTIONS 0xFFFEu
/* The `hover` / `pressed` value meaning "no option". */
#define RMGUI_DROPDOWN_NONE 0xFFFFu

/*
 * Retained dropdown state, caller-owned, written by rmgui_dropdown_init and
 * rmgui_dropdown_input only; the host reads `open` (declare the popup while
 * 1), `selected` and `first_visible`, and sets or clears
 * RMGUI_STYLE_STATE_DISABLED in `states`.
 *
 * Invariants after a successful init: 1 <= count <= RMGUI_DROPDOWN_MAX_OPTIONS;
 * 1 <= visible_rows <= count; selected, highlighted < count;
 * first_visible <= count - visible_rows; hover and pressed are an option index
 * or RMGUI_DROPDOWN_NONE.
 */
typedef struct {
    uint16_t count;         /* options */
    uint16_t visible_rows;  /* popup rows shown at once */
    uint16_t selected;      /* the committed option */
    uint16_t highlighted;   /* keyboard cursor over the popup */
    uint16_t first_visible; /* option shown in the popup's first row */
    uint16_t hover;         /* popup option under the pointer */
    uint16_t pressed;       /* popup option the held press began on */
    uint8_t open;           /* 1 while the popup is shown */
    uint8_t capture;        /* element-private pointer capture */
    uint8_t states;         /* closed row: HOVER/PRESSED/FOCUSED (input), DISABLED (host) */
} rmgui_dropdown_t;

/*
 * Resets `self` to a closed dropdown over `count` options with `selected`
 * committed and at most `visible_rows` popup rows. Returns 0, or -1 (self
 * unchanged) when self is NULL, count is 0 or above
 * RMGUI_DROPDOWN_MAX_OPTIONS, visible_rows is 0 or above count, or
 * selected >= count.
 */
int rmgui_dropdown_init(rmgui_dropdown_t *self, size_t count,
                        size_t visible_rows, size_t selected);

/*
 * Minimum outer size of the closed row for `count` option labels in `font`:
 * the widest label plus `rs->chevron_width` plus the DROPDOWN face inset on both
 * sides; height max(rs->min_height, rs->line_height + both vertical insets). A
 * NULL label measures as empty. rs NULL, or labels NULL with count > 0,
 * returns {0, 0}.
 */
rmgui_size_t rmgui_dropdown_measure(const rmgui_font_t *font,
                                    const rmgui_style_resolved_t *rs,
                                    const char *const *labels, size_t count);

/*
 * Paints the closed row into `rect`: background, one-pixel border, `label` in
 * `font` cut with "..." to the content box less `rs->chevron_width`, and the
 * chevron in `rs->chevron`. No pixel outside the intersection of rect and clip
 * is written. fb or rs NULL paints nothing; a NULL label paints as empty and
 * a NULL font paints no label.
 */
void rmgui_dropdown_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const char *label);

/*
 * State set of popup row `option` for painting with rmgui_list_row_paint:
 * HOVER under the pointer, PRESSED while pressed and hovered, SELECTED for
 * the committed option, FOCUSED for the highlighted option while open,
 * DISABLED while the dropdown is. An option >= count returns NORMAL.
 */
rmgui_style_states_t rmgui_dropdown_option_states(const rmgui_dropdown_t *self,
                                                  size_t option);

/*
 * Applies one event. `row` is the closed row's arranged rect; `options`
 * holds the arranged rects of the `visible_rows` popup rows showing options
 * first_visible.. and is read only while open (NULL is treated as no rows).
 * While open the host delivers every pointer and key event to this element
 * first.
 *
 * Closed: click on the row (press and release inside), SPACE or ENTER opens
 * the popup (OPEN) with the selected option highlighted and revealed.
 * Open: click on an option or ENTER picks it (CHANGE, value = option, popup
 * closed); click on the row, ESC, or a press outside the row and every
 * option closes it (CANCEL; the outside press is not consumed so the host
 * routes it on); UP/DOWN/PAGE_UP/PAGE_DOWN/HOME/END move the highlight,
 * clamped, and reveal it; WHEEL over the row or popup scrolls first_visible
 * by `notches_y`, clamped (`notches_x` is ignored).
 * While DISABLED an inside PRESS on the row or an open popup option reports
 * REFUSED (value 0, consumed 1, captured 0); otherwise it tracks HOVER and
 * FOCUSED without opening/picking. An already-open popup closes with CANCEL
 * first. self or in NULL returns NONE.
 */
rmgui_input_result_t rmgui_dropdown_input(rmgui_dropdown_t *self,
                                          rmgui_rect_t row,
                                          const rmgui_rect_t *options,
                                          const rmgui_input_t *in);

/* Explicit dropdown destination, preserving fitted labels and chevron.
 * RECORD needs prepared label/dot glyphs and immutable sheets; failures latch. */
void rmgui_dropdown_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, rmgui_rect_t, rmgui_rect_t, const char *);

#endif /* RMGUI_DROPDOWN_H */
