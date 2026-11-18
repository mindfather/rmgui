# style_schema.h contracts

Declarative schema-3 fields: read-only row metadata and typed accessors.

## `rmgui_style_section_t`

Three top-level token groups, twelve class templates, one shell section.

## `rmgui_style_field_kind_t`

Storage kind; text and spring are named int16 enum values.

## `RMGUI_STYLE_FIELD_LITERAL`

Only literal integer accepted, not a spacing reference.

## `RMGUI_STYLE_FIELD_PALETTE`

Colour belongs to a desktop indexed sprite palette.

## `rmgui_style_field_t`

Read-only row; offset addresses a declared snapshot member.

## `rmgui_style_schema_field_count`

Number of schema rows (379), including eleven motion rows per class.

## `rmgui_style_schema_field`

Row at index, NULL if out of range.

## `rmgui_style_schema_section_fields`

Contiguous rows in a section, NULL with zero count if invalid.

## `rmgui_style_schema_section_name`

Dashed KDL section spelling, or empty string if invalid.

## `rmgui_style_schema_class_section`

Template section for class, COUNT if invalid; desktop is not a class.

## `rmgui_style_field_name`

Dashed KDL leaf name. field must be a row of this schema.

## `rmgui_style_field_reference`

Referenced token row, NULL when literal/invalid. row must belong to schema.

## `rmgui_style_field_set_reference`

Link a template metric/colour to matching token, or unlink with token=NULL;
0 on success; -1 and no mutation if incompatible/invalid.

## `rmgui_style_field_int`

Effective integer of an INT/TEXT_STYLE/SPRING row; zero if invalid kind or
NULL argument; references read current spacing tokens.

## `rmgui_style_field_set_int`

Clamp/store literal integer; unlink even when equal to linked value;
returns 1 on semantic change, 0 for unchanged/invalid arguments.

## `rmgui_style_field_color`

Effective colour of a COLOR row; transparent black for invalid arguments;
references read current colour tokens.

## `rmgui_style_field_set_color`

Store literal colour, unlink even when equal to linked value; return 1 on
semantic change, 0 for unchanged/invalid arguments.

## `rmgui_style_value_kind_t`

Front-end-neutral tagged value. Names are borrowed NUL-terminated strings;
REFERENCE stores a schema token row, not its effective literal value.

## `rmgui_style_schema_find`

Find a row by section/leaf or exactly one dotted separator. Dashed names
and underscore aliases are accepted; NULL/unknown names return NULL.

## `rmgui_style_value_get`

Read an authored value (preserving references), or scheme when row=NULL.
Invalid arguments return -1 with bounded optional error and out unchanged.
Returned names and references have static lifetime. Success clears error.

## `rmgui_style_value_set`

Store a typed value, or apply a named scheme when row=NULL. Wrong kinds,
unknown names, incompatible references and out-of-range integers refuse
with -1, bounded optional diagnostic and snapshot unchanged; never clamps.
Success returns 0 and clears error. Cross-field validation is separate.

## `rmgui_style_visit_fn`

A visitor receives scheme first ("", "scheme", NULL), then every schema
row once in schema order. Values are borrowed during the callback; returning
nonzero stops the walk. The snapshot must not be mutated during a walk.

## `rmgui_style_walk`

Validated snapshot/visitor required; 0 succeeds, -1 reports invalid input or
visitor refusal. The library allocates no memory and never mutates input.
