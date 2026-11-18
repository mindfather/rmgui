# table.h contracts

Caller-owned, virtual indexed table.

## `rmgui_table_columns_t`

Widths, constraints, names and optional order are borrowed arrays of count
entries. Widths are mutable; 1 &lt;= minimum &lt;= width &lt;= maximum. order, when
supplied, is a permutation mapping visual slots to model columns.

## `rmgui_table_init`

Checks all column constraints/permutation once. No fixed column/row bound;
total widths must fit INT64_MAX. Returns -1 unchanged on invalid storage.

## `rmgui_table_resize`

Clamp a width to its column min/max. Invalid column refuses unchanged.

## `rmgui_table_input`

Header clicks emit SORT (caller sorts data and marks moved/changed rows).
Header edge drags resize in place. When allow_reorder is set, release over
another header emits REORDER with source column and destination visual slot;
caller updates order. Wheel x scrolls horizontally; frozen_first pins visual
slot zero. Body delegates selection/navigation to the shared model view.

## `rmgui_table_paint_to`

Visible-row/cell painter; model get column is the logical column index.
Header style and body style come from independently resolved extension
classes. Cell hook replaces default text/icon content. No allocation.
