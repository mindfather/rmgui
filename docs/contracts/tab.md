# tab.h contracts

tab.h — the tab element: a bounded strip of tabs, each owning one panel,
with its selection model, the tab face and the shelf the strip sits on.

## `RMGUI_TAB_NONE`

The `hover` / `pressed` value meaning "no tab".

## `rmgui_tab_item_t`

One tab: nonzero ids, unique within the strip, of the tab's own focus
target and of its panel, plus the focus target entered on first visit to
the panel (0: none).

## `rmgui_tab_focus_t`

Where rmgui_tab_select sends focus: the selected tab, or into its panel.

## `rmgui_tab_segment_t`

* Position in the visible joined bar, independent of interaction state.

## `rmgui_tab_t`

Retained strip state, caller-owned, written by rmgui_tab_init,
rmgui_tab_viewport, rmgui_tab_select and rmgui_tab_input; the host reads
`selected`, `first_visible`, `visible_count`, sets or clears
RMGUI_STYLE_STATE_DISABLED in `states`, and may set or clear bytes of
`disabled` (disabling the selected tab leaves it selected).

Invariants after a successful init: 1 &lt;= count &lt;= INT_MAX (input result index ceiling);
selected &lt; count; 1 &lt;= visible_count &lt;= count;
first_visible + visible_count &lt;= count; hover/pressed are a tab index or
RMGUI_TAB_NONE. Init/selection/viewport reveal the selected tab; explicit
overflow-strip scrolling may temporarily move it outside the viewport.

## `rmgui_tab_t.items`

borrowed identity array

## `rmgui_tab_t.saved_focus`

focus to restore per panel, 0 none

## `rmgui_tab_t.disabled`

byte i: tab i disabled

## `rmgui_tab_t.hover`

tab under the pointer

## `rmgui_tab_t.pressed`

tab the held press began on

## `rmgui_tab_t.states`

strip FOCUSED (input), DISABLED (host)

## `rmgui_tab_init`

Borrows count identities and caller-owned saved_focus/disabled arrays with
capacity entries. Items and arrays must remain alive until the strip is
retired; arrays must not alias one another or self. Disabled bytes are
0 or 1 and retained; saved_focus is cleared on success. Every tab starts
visible. Returns 0, or -1 leaving self and storage unchanged for NULL,
count outside 1..INT_MAX or above capacity, invalid disabled bytes,
selected outside count or disabled, or zero/repeated tab/panel IDs.

## `rmgui_tab_viewport`

Shows at most `capacity` tabs (0 counts as 1), moving first_visible the
least distance that keeps the selected tab visible. Precondition: self
initialized; NULL or an empty zeroed strip is a no-op.

## `rmgui_tab_select`

Selects enabled tab `index`. A nonzero `leaving_focus` that is not a tab
id is remembered as the previously selected panel's focus. When
`out_focus` is non-NULL it receives the focus target to move to: the tab's
id for RMGUI_TAB_FOCUS_KEEP, rmgui_tab_enter's result for
RMGUI_TAB_FOCUS_ENTER_PANEL. Returns 0, or -1 (nothing changed) when self
is NULL, index &gt;= count or the tab is disabled.

## `rmgui_tab_panel`

Panel id of the selected tab; NULL or an empty strip returns zero.

## `rmgui_tab_enter`

Focus target to enter the selected panel with: its remembered focus, else
its first_focus (0: none). NULL or an empty strip returns zero.

## `rmgui_tab_measure`

Minimum outer size of one tab: the label in `font` plus the TAB face
inset on both sides; height max(rs-&gt;min_height, rs-&gt;line_height + both
vertical insets). rs NULL returns {0, 0}; a NULL label measures as empty.

## `rmgui_tab_paint`

Paints one tab into `rect`: background, border_width edges in rs-&gt;border on three
sides (four unless rs-&gt;states has SELECTED), and `label` in `font`, padding_x
from the left and centred vertically. A selected tab is open at the bottom in
a bound skin too: the built-in Remix selected tab has square bottom corners,
side borders that run to the seam, and a cleared bottom edge between them, so
the strip's shelf gap and the content below show through instead of an accent
rule. No pixel outside the intersection of rect and clip is written. fb or rs
NULL paints nothing; a NULL label paints as empty and a NULL font paints no
label.

## `rmgui_tab_paint_shelf`

Paints TAB/TRACK once across `strip` for a segmented skin, before its
segments; no conventional bottom gap is painted. Otherwise paints a
border_width-thick rule (1 when border_width &lt;= 0) in rs-&gt;border along
`strip`'s bottom, interrupted under `selected` (zero width if not shown).
No pixel outside clip is written. fb or rs NULL paints nothing.

## `rmgui_tab_paint_to`

Explicit tab destination; RECORD requires label glyphs prepared beforehand.
Geometry, clipping and skin semantics match rmgui_tab_paint.

## `rmgui_tab_paint_segment_to`

* Paint one visible segment using TAB/FACE, TAB_SEGMENT_FIRST, FILL or
TAB_SEGMENT_LAST for SINGLE/FIRST/MIDDLE/LAST. Segmented skins retain
SELECTED art through hover/press/focus, with DISABLED taking precedence
and INACTIVE preserved. When segment art is present, it owns inter-segment
dividers; the element paints none. Each segment paints its label once in
resolved role ink. Paint the shelf first. Without segment declarations,
behavior is unchanged and matches rmgui_tab_paint_to.
Invalid position or NULL destination/style paints nothing. RECORD label
preparation and clipping match rmgui_tab_paint_to.

## `rmgui_tab_paint_shelf_to`

Explicit shelf destination with the same border and edge ownership.

## `rmgui_tab_states`

State set of tab `tab`: HOVER under the pointer, PRESSED while pressed and
hovered, SELECTED for the selected tab, FOCUSED for the selected tab while
the strip has focus, DISABLED for a disabled tab or while the strip is. A
tab &gt;= count returns NORMAL.

## `rmgui_tab_input`

Applies one event. `tabs` holds the arranged rects of the `visible_count`
tabs from first_visible. A click (press and release on the same enabled
tab) selects it; LEFT/RIGHT select the previous/next enabled tab, wrapping;
HOME/END select the first/last enabled tab. Selecting another tab returns
CHANGE, value = its index; the host then asks rmgui_tab_enter where focus
goes. Other keys are not consumed. A primary press inside a disabled tab
or disabled strip returns REFUSED (value 0, consumed 1, captured 0);
a tab disabled while pressed cannot activate on release. Disabled keyboard
input returns NONE; hover and focus still track. self or in NULL returns
NONE.

## `rmgui_tab_event_kind_t`

* Overflow-strip event. CLOSE requests removal; REORDER requests moving
from to insertion (an index in the pre-move array, count means append).
The host owns identity/model arrays and applies structural changes.

## `rmgui_tab_event_t`

* Event payload; indices address the caller's unchanged tab array.

## `rmgui_tab_strip_t`

* Caller-owned pixel strip extension. labels, closable, rects, closes and
menu_items each contain capacity &gt;= tabs-&gt;count entries and do not alias.
Labels are borrowed; closable bytes are boolean. menu_items are generated.
first_visible/visible_count remain the base selection model's viewport.
During drag, insertion/marker describe the pending reorder without moving
identities. Middle-click uses host auxiliary button index 2.

## `rmgui_tab_strip_init`

* Bind initialized nonempty tabs and disjoint caller arrays. Return 0 or -1
unchanged for NULL, insufficient capacity, invalid labels/closable bytes,
tab_width &lt;= 0 or button_width &lt;= 0. No array is written by binding.

## `rmgui_tab_strip_layout`

* Arrange fixed-width tabs with previous/next/list buttons when overflowing,
scrolling active into view. Close hit targets occupy the trailing button
width (clamped to half a tab). Return 0 or -1 unchanged for invalid bounds,
insufficient storage or no room for one tab plus three buttons.

## `rmgui_tab_strip_scroll`

* Scroll the viewport by signed tab count without selecting a tab; clamp at
the ends. Return 0, or -1 unchanged for NULL/unarranged state.

## `rmgui_tab_strip_input`

* Extended input: close targets, auxiliary button 2 closes, drag reorder
after 4 pixels with insertion marker, scroll buttons/wheel and overflow
popup. Event is replaced on every valid call (NONE if no structural event).
Base tab selection/keyboard semantics are retained. Popup rect/style are
caller arranged; NULL required pointers refuse without mutation.

## `rmgui_tab_strip_paint_to`

* Paint visible tabs, close/scroll/list controls and pending insertion marker
through extension-resolved styles (one per tab and one for controls).
RECORD labels/control glyphs must be prepared. NULL paints nothing.

## `rmgui_tab_strip_paint`

* CPU equivalent with identical geometry and clipping.
