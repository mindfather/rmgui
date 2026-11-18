# model.h contracts

Caller-owned indexed data and virtual windows. No operation allocates.

## `RMGUI_MODEL_NO_ID`

Reserved identity/index values; all other identities are caller-defined.

## `RMGUI_MODEL_TEXT`

Fields invalidated by rows_changed; unknown bits are refused.

## `rmgui_model_row_t`

One borrowed UTF-8 cell and row metadata; height comes from the prefix map.
Text need not be NUL terminated. IDs must be unique and not NO_ID. Tree
accessibility requires one-based pos_in_set and sibling set_size; these
fields are optional (zero) for flat lists and tables.

## `rmgui_model_get_fn`

Callbacks return 0 or refuse (-1), leaving output unchanged. get and find
must describe the same current projection, and repeat calls for unchanged
data must return the same status/value. find returns NO_ROW for absent
IDs. prefix(i) is strictly increasing for i=0..count, starts at zero and
fits INT64_MAX. A NULL prefix selects fixed_height &gt; 0. Callback user data
and text are borrowed; the caller serializes all access and mutation.

## `rmgui_model_match_fn`

Matcher searches the caller's index, returning NO_ROW when absent.

## `rmgui_model_expand_fn`

Expand must atomically update the caller's projection or refuse unchanged.
The caller invokes the appropriate mark functions inside the callback.

## `rmgui_model_init`

Checked initialization; count &lt; SIZE_MAX; callbacks get/find required.
Refusal leaves self unchanged. count=0 is valid.

## `rmgui_model_rows_inserted`

Marks follow the caller's data edit, using pre-edit indices for insertion,
removal and move. Move destination is an index after removal. No scanning
or diffing. Generation overflow, invalid ranges and zero count refuse.
On refusal model state is unchanged; data rollback belongs to the caller.

## `rmgui_model_selection_t`

Selection modes: MULTI toggles ordinary clicks; EXTENDED toggles Ctrl and
selects anchor ranges with Shift. NONE still allows focus/activation.

## `rmgui_model_view_t`

IDs live in disjoint caller-owned hash slots; do not mutate slots directly.
NO_ID marks empty slots. Capacity N holds floor(N/2) selected identities
(capacity 1 holds one). Half occupancy keeps expected membership O(1), so
painting is independent of total row/selection counts. Callers can iterate
all capacity slots, skipping NO_ID; use is_selected for membership queries.
Scroll coordinates are nonnegative logical pixels, bounded by INT64_MAX.
Public counters describe the most recent visible query (not wall time).

## `rmgui_model_event_t`

Results retain full-width row identity; input.value is not a row index.

## `rmgui_model_view_init`

Returns 0 or -1 unchanged; NULL selection storage is valid only at zero
capacity. Initialization empties all slots. Single selection requires at
least one slot. Caller storage must not overlap the view/model records.

## `rmgui_model_visible`

O(log count + visible rows) for prefix maps, O(visible rows) fixed height.
visible returns a half-open range; hit refuses outside rect/empty content.
Rect width/height must be positive and coordinates must fit int.

## `rmgui_model_sync`

Retains focus/selection by ID after caller edits; absent IDs are removed.
Callback refusal leaves the view and its selection storage unchanged.

## `rmgui_model_select`

Selection is transactional on capacity/accessor failure. Ctrl/Shift use
RMGUI_INPUT_MOD bits. Scrolling reveals the row without selecting it.

## `rmgui_model_is_selected`

Expected O(1) identity membership; NULL/invalid views and NO_ID yield 0.

## `rmgui_model_input`

Pointer, wheel, keyboard, focus and matcher-backed TEXT events. Drag starts
after four pixels; insertion geometry is a two-pixel horizontal marker.
EXTENDED Ctrl+SPACE toggles focus selection; Shift+SPACE selects the anchor
range. MULTI SPACE toggles; otherwise SPACE and ENTER activate.
A refusal returns -1 with view/storage/result unchanged.
