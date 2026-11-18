# style_ext.h contracts

Allocation-free, caller-owned style classes. Descriptor strings and enum
tables are borrowed and must outlive the registry and resolved output.

## `rmgui_style_ext_value_t`

REFERENCE carries a schema spacing/colour token; integer/color are unused.
ENUM carries an index into the descriptor's enum_names table.

## `rmgui_style_ext_init`

Initialize with zero counts and caller arrays/capacities. No fixed class or
property limit exists. Status-returning functions return 0 on success, -1
on invalid/capacity failure without modifying outputs/storage (apart from
a visitor's own side effects). Lookup functions return NULL on failure.

## `rmgui_style_ext_register`

Names are nonempty ASCII identifiers (letters, digits, '_' and '-'), unique
within their scope; builtin class names are reserved. IDs are COUNT + index.
A class has at least one property. Registration copies descriptors/defaults
but borrows their strings. All input/output storage must be disjoint.

## `rmgui_style_ext_copy`

Copies active records into initialized, disjoint caller storage; sufficient
destination capacities are required. Pointer strings remain borrowed.
Used both to stage a codec transaction and to commit it after full parsing.

## `rmgui_style_ext_class`

Borrowed descriptor lookups; IDs are class-local for properties.

## `rmgui_style_ext_set`

state is NORMAL (base) or exactly one flag. Length/colour properties accept
matching spacing/colour references. REFERENCE descriptors accept either.
Values are range-checked, never clamped; references are checked at resolve.
min/max constrain INT and LENGTH; ENUM requires enum_count in 1..INT_MAX,
the type-imposed ceiling of its resolved integer index. Other descriptor
fields do not constrain COLOR or REFERENCE values.

## `rmgui_style_ext_unset`

Remove an authored overlay, restoring inheritance; base cannot be removed.

## `rmgui_style_ext_check_author`

Frontend hooks resolve names and validate or apply one assignment.

## `rmgui_style_ext_walk`

Emits every registered property base then each authored overlay in order:
HOVER, PRESSED, FOCUSED, DISABLED, SELECTED, DEFAULT, INACTIVE. No synthetic
inherited overlays are emitted. Visitor refusal returns -1.

## `rmgui_style_ext_resolved_property_t`

Property IDs are class-local descriptor indices. Output holds no references:
spacing references become LENGTH, colour references become COLOR.

## `rmgui_style_resolve_class`

Resolve into caller storage. Later present overlays override earlier ones:
base,HOVER,PRESSED,FOCUSED,DISABLED,SELECTED,DEFAULT,INACTIVE. Unlike builtins,
DISABLED does not suppress other overlays. font_px &gt; 0; scale is 1..400.
LENGTH scales like builtin signed lengths (nearest, halves away from zero,
saturating at INT_MAX/-INT_MAX); INT and ENUM remain unscaled.
