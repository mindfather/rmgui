# focus.h contracts

focus.h — keyboard focus over a layout kernel's published tree. A node is
focusable when it is declared focusable, published visible and unclipped,
and every ancestor up to the current scope is shown. The scope is the
frontmost POPUP or MODAL overlay when one is published, else the given
root; nodes inside other overlays are outside it, except that a scope that
is the published root also holds each MODELESS layer whose overlays up to
that root are all MODELESS (rmgui_layout_overlay_mode_t). Order is tree
preorder: the root's tree, then those MODELESS layers in z-order.

## `rmgui_focus_traverse`

Moves focus to the next or previous focusable node of the scope under
`root`, wrapping at the ends (from no focus: the first / the last). 0: focus
moved to *out_index (if non-NULL). -1: bad arguments, no published
snapshot, or nothing focusable; focus unchanged.

## `rmgui_focus_node`

0 with *index set to the focused node; -1 when nothing is focused.

## `rmgui_focus_set`

Focuses node `index` when it is focusable in the current scope of the
published snapshot's root. -1: not focusable or bad arguments; focus
unchanged.

## `rmgui_focus_clear`

Clears the focus: afterwards rmgui_focus_node reports none and the next
rmgui_focus_traverse starts from an end. 0, also when nothing was focused;
-1 when k is NULL.
