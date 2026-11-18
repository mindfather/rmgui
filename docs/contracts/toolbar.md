# toolbar.h contracts

Caller-owned toolbar layout, roving focus and trailing overflow menu.

## `rmgui_toolbar_kind_t`

* Item kind; CUSTOM delegates painting to its borrowed callback.

## `rmgui_toolbar_custom_fn`

* Paint a custom item without allocation; coordinates and clip are absolute.

## `rmgui_toolbar_item_t`

* Borrowed label and callback; extent is positive main-axis pixels. Adjacent
nonzero equal group IDs stay together during overflow. disabled/checked are
boolean, written by the caller; input flips checked only for TOGGLE.

## `rmgui_toolbar_t`

* Caller-owned arrays each hold capacity entries and must be disjoint.
Geometry/model buffers are overwritten by layout; no allocation occurs.
count &lt;= INT_MAX is the input result and overflow command ceiling.

## `rmgui_toolbar_init`

* Bind nonempty arrays; vertical is boolean. Return 0, or -1 unchanged for
NULL, invalid items, count &gt; capacity/INT_MAX or invalid orientation.

## `rmgui_toolbar_layout`

* Arrange leading groups in rect and reserve chevron_extent pixels when
trailing items overflow. Rect must have positive extents and representable
edges; chevron_extent &gt; 0. Return 0 or -1 with state/storage unchanged.
Trailing separators are moved into overflow rather than stranded onscreen.

## `rmgui_toolbar_node`

* Build one layout-kernel declaration for a visible item. Caller supplies
unique nonzero id. Return 0, or -1 with out unchanged.

## `rmgui_toolbar_input`

* Pointer/keyboard input; arrows rove enabled visible items, Home/End jump,
Enter/Space activate. ACTION value is original item index. Chevron or
Down (row) / Right (column) opens overflow; route popup input with
popup_rect until open becomes zero. NULL input/self reports NONE.

## `rmgui_toolbar_paint_to`

* Paint arranged items and chevron using extension-resolved styles indexed
by original item; caller paints open overflow through context_menu. NULL
required pointers paint nothing. RECORD needs prepared label glyphs.

## `rmgui_toolbar_paint`

* CPU equivalent of paint_to, with identical geometry and clipping.
