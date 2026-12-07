# dropdown.h contracts

dropdown.h — the dropdown element: a closed row showing the selected
option and a popup of option rows the host declares while it is open.

## `RMGUI_DROPDOWN_NONE`

The `hover` / `pressed` value meaning "no option".

## `rmgui_dropdown_t`

Retained dropdown state, caller-owned, written by rmgui_dropdown_init and
rmgui_dropdown_input only; the host reads `open` (declare the popup while
1), `selected` and `first_visible`, and sets or clears
RMGUI_STYLE_STATE_DISABLED in `states`.

Invariants after a successful init: 1 &lt;= count &lt;= INT_MAX (the input result index type ceiling);
1 &lt;= visible_rows &lt;= count; selected, highlighted &lt; count;
first_visible &lt;= count - visible_rows; hover and pressed are an option index
or RMGUI_DROPDOWN_NONE.

## `rmgui_dropdown_t.count`

options

## `rmgui_dropdown_t.visible_rows`

popup rows shown at once

## `rmgui_dropdown_t.selected`

the committed option

## `rmgui_dropdown_t.highlighted`

keyboard cursor over the popup

## `rmgui_dropdown_t.first_visible`

option shown in the popup's first row

## `rmgui_dropdown_t.hover`

popup option under the pointer

## `rmgui_dropdown_t.pressed`

popup option the held press began on

## `rmgui_dropdown_t.open`

1 while the popup is shown

## `rmgui_dropdown_t.capture`

element-private pointer capture

## `rmgui_dropdown_t.states`

closed row: HOVER/PRESSED/FOCUSED (input), DISABLED (host)

## `rmgui_dropdown_init`

Resets `self` to a closed dropdown over `count` options with `selected`
committed and at most `visible_rows` popup rows. Returns 0, or -1 (self
unchanged) when self is NULL, count is 0 or above
INT_MAX (the input result index type ceiling), visible_rows is 0 or above count, or
selected &gt;= count.

## `rmgui_dropdown_measure`

Minimum outer size of the closed row for `count` option labels in `font`:
the widest label plus `rs->chevron_width` plus the DROPDOWN face inset on both
sides. A built-in Lion face reserves at least the width of its trailing well
on the right. Height is `max(rs->min_height, rs->line_height + both vertical
insets)`. A NULL label measures as empty. rs NULL, or labels NULL with
count &gt; 0, returns {0, 0}.

## `rmgui_dropdown_paint`

Paints the closed row into `rect`: its face, `label` in `font` cut with
"..." to the content area outside the trailing `rs->chevron_width` slot,
and an antialiased downward chevron centered in that slot. The chevron
scales with the available slot, uses `rs->chevron`, and is clipped to the
slot and caller clip. The built-in Lion face centers the chevron in its
authored trailing well, at the same size unless the well is narrower, and
draws it in the ink that reads best on that well's art: the scheme's text or
background role chosen by contrast against the well, as a label is chosen
against the face, with `rs->chevron` kept when it already reads at least as
well, or when the ink is invisible. Faces without a well use `rs->chevron`.
Label
ink cannot enter either the reserved slot or the well. No pixel outside the
intersection of `rect` and `clip` is written. NULL `fb` or `rs` paints nothing;
a NULL label paints as empty and a NULL font paints no label.

## `rmgui_dropdown_option_states`

State set of popup row `option` for painting with rmgui_list_row_paint_menu_to:
HOVER under the pointer, PRESSED while pressed and hovered, SELECTED for
the committed option, FOCUSED for the highlighted option while open,
DISABLED while the dropdown is. An option &gt;= count returns NORMAL.

## `rmgui_dropdown_input`

Applies one event. `row` is the closed row's arranged rect; `options`
holds the arranged rects of the `visible_rows` popup rows showing options
first_visible.. and is read only while open (NULL is treated as no rows).
While open the host delivers every pointer and key event to this element
first.

Closed: click on the row (press and release inside), SPACE or ENTER opens
the popup (OPEN) with the selected option highlighted and revealed.
Open: click on an option or ENTER picks it (CHANGE, value = option, popup
closed); click on the row, ESC, or a press outside the row and every
option closes it (CANCEL; the outside press is not consumed so the host
routes it on); UP/DOWN/PAGE_UP/PAGE_DOWN/HOME/END move the highlight,
clamped, and reveal it; WHEEL over the row or popup scrolls first_visible
by `notches_y`, clamped (`notches_x` is ignored).
While DISABLED an inside PRESS on the row or an open popup option reports
REFUSED (value 0, consumed 1, captured 0); otherwise it tracks HOVER and
FOCUSED without opening/picking. An already-open popup closes with CANCEL
first. self or in NULL returns NONE.

## `rmgui_dropdown_paint_to`

Explicit dropdown destination, preserving fitted labels and chevron.
RECORD needs prepared label/dot glyphs and immutable sheets; failures latch.
