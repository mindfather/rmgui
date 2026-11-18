# a11y_types.h contracts

Plain accessibility metadata; no operating-system bridge or allocation.

## `rmgui_a11y_role_t`

Semantic role; GENERIC is an unnamed structural container by default.

## `rmgui_a11y_state_t`

Independent semantic states; contradictory expanded/collapsed or
checked/mixed pairs are refused by layout attachment.

## `rmgui_a11y_orientation_t`

NONE means that no orientation applies.

## `rmgui_a11y_live_t`

Hosts decide when/how to announce a changed live region.

## `rmgui_a11y_ids_t`

Borrowed relation targets; count zero permits NULL, every target is nonzero.
Targets may be outside the current snapshot. Order is significant.

## `rmgui_a11y_record_t`

Names, description and value_text are borrowed NUL-terminated UTF-8;
NULL means absent. Numeric values use caller-defined integer units:
when has_numeric is 1, minimum &lt;= value &lt;= maximum and step &gt;= 0.
level/pos_in_set/set_size are one-based, or zero when unspecified;
pos_in_set cannot exceed a nonzero set_size. Relations and strings must
outlive every snapshot borrowing them, even after record replacement.
