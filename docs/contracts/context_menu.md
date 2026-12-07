# context_menu.h contracts

context_menu.h — caller-owned context menu model, geometry, paint and input.

## `rmgui_context_menu_action_t`

Optional edit-command vocabulary; menus always supply their own items.

## `rmgui_context_menu_t`

Borrows the model and labels: they must remain live while the menu is used.
The caller may change item flags between events (through its mutable array).
hover, pressed and focus are model indices, or RMGUI_CONTEXT_MENU_NONE.
Input owns FOCUSED in states; the host owns DISABLED.

## `rmgui_context_menu_init`

Stores a borrowed model and clears interaction state. count &lt;= INT_MAX;
items may be NULL only for an empty menu. Every label must be non-NULL and
both item flags must be 0 or 1. Returns -1 without changing self on refusal.

## `rmgui_context_menu_action_label`

Static English label for the optional edit vocabulary; invalid returns "".

## `rmgui_context_menu_measure`

min_width plus horizontal border/padding; count rows of item_height plus
vertical border/padding and separator_gap for each separator_before flag.
NULL arguments or unrepresentable geometry return {0, 0}.

## `rmgui_context_menu_action_rect`

Rows inset horizontally by border_width, vertically by border_width +
padding_y, with separator_gap before each flagged row. Invalid arguments or
unrepresentable geometry return a zero-size rectangle at menu's origin.

## `rmgui_context_menu_states`

Per-index HOVER, PRESSED (only while hovered), FOCUSED and DISABLED states.
Invalid index or NULL self returns NORMAL.

## `rmgui_context_menu_paint`

actions contains self-&gt;count resolved item styles. Paints the container,
model separators and labels, clipped to rect intersect clip. NULL self, fb,
rs or (for a nonempty menu) actions paints nothing; NULL font omits labels.
Items paint the skin's LIST_ROW/MENU_ITEM face and label ink where the skin
declares it, else LIST_ROW/FACE with the item's own text colour.

## `rmgui_context_menu_input`

Click or ENTER/SPACE activates an enabled item with ACTION value = command.
UP/DOWN wrap through enabled items; HOME/END choose first/last enabled item.
ESCAPE or an outside press cancels; ACTION/CANCEL clear interaction indices.
Disabled items refuse inside presses; disabled menus track hover/focus and
still cancel outside. An outside press is not consumed. Other keys are not
consumed. NULL self, rs or in returns NONE. The host delivers events first
while the menu is open and closes it after ACTION/CANCEL.

## `rmgui_context_menu_paint_to`

Explicit destination; RECORD needs prepared model-label glyphs and immutable
sheets. Geometry and item-state behavior match the framebuffer painter.
