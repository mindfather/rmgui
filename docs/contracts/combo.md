# combo.h contracts

Editable, caller-owned combobox. Matching is bytewise and locale-free.

## `RMGUI_COMBO_NONE`

No committed or active entry. Counts are limited to INT_MAX by input results.

## `rmgui_combo_match_t`

Built-in matching modes; custom matcher overrides either mode.

## `RMGUI_COMBO_FREE_TEXT`

Permit unmatched commits, or paint the first matching prefix as ghost text.

## `rmgui_combo_match_fn`

Return nonzero to include label. Borrowed arguments last only for the call.

## `rmgui_combo_t`

Zero-initialize before bind. The embedded field owns editing, host services,
focus, selection and IME. Entries and strings remain immutable while bound.
matches has capacity &gt;= count; committed has field.capacity+1 bytes and must
not alias field storage. Mutate flags/mode/matcher then call filter. Other
members are read-only. No allocation; all indices are size_t.

## `rmgui_combo_bind`

Bind an already bound single-line field. Requires non-NULL buffers, entries
when count&gt;0, valid NUL-terminated labels fitting field.capacity, positive
visible_rows, and count&lt;=INT_MAX. -1 leaves self and buffers unchanged.

## `rmgui_combo_filter`

Rebuild matches for current text; active becomes the first match. 0 or -1
for unbound/invalid configuration, unchanged on refusal.

## `rmgui_combo_open`

Open/close without changing the committed value. 0 or -1 for NULL/unbound.

## `rmgui_combo_commit`

Commit entry, or NONE to resolve the first exact label, otherwise free text.
Restricted unmatched text refuses.
Copies the value into the field and saved commit, closes the popup; -1
leaves everything unchanged on invalid index/text or insufficient capacity.

## `rmgui_combo_revert`

Restore the last committed bytes, close, and refilter. 0 or -1 unbound.

## `rmgui_combo_suggestion`

Borrowed inline completion suffix, or NULL without a prefix suggestion.

## `rmgui_combo_input`

row is the text field, popup is a virtual list of visible_rows equal-height
rows. UP/DOWN open/navigate, ENTER commits active/free text, ESC reverts.
Focus loss reverts restricted drafts; editing uses field_input unchanged.
Results CHANGE mean draft edits; SUBMIT means commit (value=-1 free text).
NULL/malformed geometry yields a zero result.

## `rmgui_combo_paint_to`

Paint caller-resolved extension styles: field_style, row_style and active
style. Popup rows paint as menu items (rmgui_list_row_paint_menu_to).
Prepare text for RECORD. No allocation; target failures latch.

## `rmgui_combo_style_register`

Register extension class "combo": background,text,border COLOR properties.
0 or -1 invalid/capacity/duplicate, registry and class_id unchanged.

## `rmgui_combo_paint`

CPU equivalent of paint_to.

## `rmgui_a11y_from_combo`

Build COMBOBOX semantics with expanded and caller-supplied active node id
(zero when no active item). 0 or -1 for NULL/unbound, out unchanged.
