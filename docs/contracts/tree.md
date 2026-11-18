# tree.h contracts

Tree projection over a caller-owned indexed model.

## `rmgui_tree_t`

The model contains the currently visible preorder projection. Expansion
callbacks own child loading and projection updates; collapsed descendants
are not in the projection. Each row's depth is its ancestor count.

## `rmgui_tree_init`

Initializes caller state; indent &gt; 0; model.expand is required.
Initialization returns 0 or -1, leaving out/storage unchanged on refusal.

## `rmgui_tree_expand`

Expand/collapse a current row by stable ID. Leaves selection/focus IDs
untouched, including IDs temporarily hidden under a collapsed parent.

## `rmgui_tree_expand_all`

Visit at most budget rows; budget &gt; 0. Returns 0 when complete, +1 for
partial progress (budget exhausted, or a later accessor/expansion refused).
out receives the successful callback count for 0/+1; earlier callbacks
remain committed. Returns -1 only before mutation, leaving out unchanged,
for invalid arguments or an initial refusal. Collapse walks backwards.

## `rmgui_tree_input`

Right expands, Left collapses or focuses the nearest visible parent;
disclosure clicks and double clicks toggle expansion. Other events use
model selection, navigation, type-ahead and host drag semantics.

## `rmgui_tree_paint_to`

Pure visible-row painter. Style is resolved by caller extension classes;
disclosure marks use clipped rect primitives, with CPU/RECORD parity.
