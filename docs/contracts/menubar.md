# menubar.h contracts

Top-level menu navigation over caller-owned generic popup models.

## `rmgui_menubar_item_t`

* One borrowed popup and top-level label. mnemonic is an ASCII letter or
digit (0 disables it), width &gt; 0, disabled is boolean.

## `rmgui_menubar_t`

* Caller-owned state and geometry, capacity &gt;= count, count &lt;= INT_MAX.
open/focus are item indices or SIZE_MAX; popup is valid while open !=
SIZE_MAX. Labels, arrays and geometry storage outlive the bar.

## `rmgui_menubar_init`

* Bind and validate all model entries. Return 0, or -1 unchanged for NULL,
empty/oversized storage, invalid labels/widths/booleans or popup models.

## `rmgui_menubar_layout`

* Arrange labels left-to-right. Refuse -1 unchanged when widths exceed rect
or edges are unrepresentable; otherwise return 0.

## `rmgui_menubar_open`

* Open one enabled menu and focus its first enabled command; 0 success,
-1 leaves state unchanged. Disabled commands remain in the borrowed model.

## `rmgui_menubar_input`

* Handle Alt+mnemonic, horizontal traversal, Down/Enter/Space opening,
popup arrow navigation, hover switching while open and Escape cancellation.
ACTION reports the caller's command, closes popup. Popup input uses the
caller's arranged popup rect/style. NULL is a no-op.

## `rmgui_menubar_paint_to`

* Paint top-level labels using count extension-resolved item styles. Popup
paints separately through context_menu. NULL required pointers paint
nothing; RECORD requires prepared labels.

## `rmgui_menubar_paint`

* CPU equivalent with identical geometry and clipping.
