# recipe.h contracts

Caller-owned declarative painting over the bounded target command stream.

## `rmgui_recipe_number_t`

Literal or class-local resolved property. A property must have the requested
COLOR or LENGTH/INT kind; metric literals are logical pixels at 100%.

## `rmgui_recipe_op_t`

Operations preserve the corresponding target primitive's sampling rules.
SHADED images use 1 (multiply), 2 (luminance ramp), or 3 (bevel) colors.

## `rmgui_recipe_step_t`

A borrowed immutable layer. Insets and radii are logical pixels, except
property lengths which are already resolved. from/to use Q16 fractions of
the inset rectangle; radial to is its fractional radii, conic angle is Q16
turns. Contour vertices are absolute device Q16 coordinates. Image source
and patch insets are physical sheet pixels; image_scale is a percentage.
Zero image_scale inherits the resolved UI scale. All source storage must
remain immutable through RECORD submit/discard.

## `rmgui_recipe_t`

No count limit beyond caller storage and the selected primitive's limits.

## `rmgui_recipe_part_t`

A class's part/state mapping. target and part use the skin enums. Entries
may be in any order, but duplicate target/part/state tuples are invalid.
Selection uses the most specific subset of active states; equal specificity
chooses the earliest entry. State zero supplies a fallback.

## `rmgui_recipe_scratch_t`

Caller-owned intersections for contour steps. Other operations need none.

## `rmgui_recipe_paint_to`

Validate all active steps before painting. Return 0/-1; invalid input leaves
destination and ink unchanged. RECORD exhaustion latches on its stream and
prevents prefix replay. CPU image sources must not alias the destination.
ink may be NULL; otherwise INK selects it, with resolved text as default.
No allocation, retained scratch, or mutation of recipes/properties occurs.

## `rmgui_style_ext_bind_recipes`

Bind borrowed recipe data to a registered class; validates tuple uniqueness
and state bits. NULL removes a binding. Failure leaves the registry intact.

## `rmgui_style_resolve_recipes`

Resolve a builtin geometry template and the registered class properties,
attaching its recipes to out. Resolved property storage and registry must
outlive out. Both outputs remain unchanged on refusal. For contour steps,
assign caller-owned intersections to out-&gt;recipe_scratch before painting.
