# list_row.h contracts

A list row is an independently styled/selectable element. A list view is a
virtual column of these rows over an indexed model; its selection, focus
and scroll window live in separate caller-owned rmgui_model_view_t state.

## `RMGUI_LIST_ROW_NONE`

The row-index value meaning "no row"; never a valid index.

## `rmgui_list_row_t`

Retained selection state over a column of rows, built by
rmgui_list_row_init.
`count`    rows, 1..INT_MAX (the input result index type ceiling).
`selected` selected row, or RMGUI_LIST_ROW_NONE.
`hover`    row under the pointer, or RMGUI_LIST_ROW_NONE (input-owned).
`pressed`  row a held press began on, or RMGUI_LIST_ROW_NONE (input-owned).
`focus`    row keyboard input acts on, &lt; count (input-owned).
`states`   column FOCUSED (input-owned) and DISABLED (host-owned).

## `rmgui_list_row_init`

Initializes `self` over `count` rows with `selected` selected (or
RMGUI_LIST_ROW_NONE), no hover/press, focus on the selected row (0 when
none) and an empty state set. Returns 0, or -1 with `self` unchanged when
`self` is NULL, `count` is 0 or above INT_MAX, or
`selected` is neither below `count` nor RMGUI_LIST_ROW_NONE.

## `rmgui_list_row_measure`

Minimum outer size of one row showing `label` (NULL = empty) in `font`:
the label's single-line width plus padding_x and the one-pixel stroke on both
sides, by `rs->min_height`. `rs` is resolved for LIST_ROW; NULL yields {0, 0}.

## `rmgui_list_row_paint`

Paints one row in `rect`: `rs->background` fill, one-pixel `rs->border` stroke,
then `label` in `font` and `rs->text` with its line box's top-left at
(rect.x + padding_x, rect.y + padding_y). Writes only pixels inside the
intersection of `rect` and `clip`. NULL `fb` or `rs` paints nothing; NULL
`label` or `font` paints no label.

## `rmgui_list_row_paint_to`

Explicit row destination with identical skin, text and clipping semantics.
RECORD requires prepared label glyphs and latches bounded-storage failures.

## `rmgui_list_row_paint_menu_to`

Paints a popup row (menu item, dropdown option, combo suggestion) like
rmgui_list_row_paint_to, but from the skin's LIST_ROW/MENU_ITEM face, and the
label in that face's ink. A skin without that part paints LIST_ROW/FACE.

## `rmgui_list_row_states`

The state set to paint row `row` with: SELECTED when selected, HOVER when
hovered, PRESSED when pressed and hovered (never while DISABLED), FOCUSED
when the column is FOCUSED and `row` is the focus row, DISABLED from the
column. 0 for a NULL `self` or `row >= count`.

## `rmgui_list_row_input`

Applies one event to the column whose rows are arranged at
`rows[0..count)`. Pointer: the first row rect containing the pointer is
hovered; PRESS on a row holds it (`captured`); RELEASE on the held row
selects it and moves the focus row to it. KEY: UP/DOWN move
by one row, PAGE_UP/PAGE_DOWN by max(1, count / 10), HOME/END to the
first/last row, clamped; the focus row moves and becomes the selection;
ENTER/SPACE report ACTIVATE with the focus row. A selection change
reports CHANGE with the new row. LEAVE clears hover and the held press;
FOCUS_IN/FOCUS_OUT set/clear column FOCUSED. While DISABLED, an inside
PRESS reports REFUSED (value 0, consumed 1, captured 0); other events
report NONE, selection/focus do not move and hover/FOCUSED still track.
NULL `self`, `rows` or `in`, or a zero `count`, returns an all-zero result.

Virtual lists borrow the indexed model; existing single-row painters above
retain their byte-for-byte face/label contract.

## `rmgui_model_style_t`

Resolved view colours. Extension classes use properties background, text,
border, selected, alternate, focus, padding and font-size. A caller may
register any class names; no new builtin style class is reserved.

## `rmgui_model_style`

Converts the eight named extension properties; all must exist with COLOR,
LENGTH kinds respectively. Failure leaves output unchanged.

## `rmgui_model_icon_paint_fn`

Hooks paint only inside clip. icon=0 conventionally means no icon; a NULL
icon hook reserves no icon space. A row hook replaces default text/icon
content, not selection/alternating backgrounds or the focus ring.

## `rmgui_list_view_paint_to`

Paints only visible rows; no allocation or implicit glyph preparation.
NULL/invalid inputs refuse (-1); callbacks must not mutate the model.
Accessor/record errors may leave a painted prefix; discard failed RECORD
streams. CPU and RECORD emit the same clipped primitives.

## `rmgui_list_view_cell_to`

Paint a single model cell with the same list background/content semantics.
Used by table/tree and custom painters; depth is not applied here.
