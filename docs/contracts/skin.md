# skin.h contracts

## `rmgui_skin_target_t`

Independent skin targets; values do not index style classes.

## `rmgui_skin_part_t`

Replaceable visual parts; text/selection marks remain element-owned.

## `RMGUI_SKIN_PART_TOOLBAR`

* WINDOW-only host-owned chrome bands; BODY remains client content.

## `RMGUI_SKIN_PART_TAB_SEGMENT_FIRST`

* TAB-only outer segments. TAB/FILL is the square middle segment,
TAB/TRACK the whole strip, and TAB/FACE a rounded single tab.

## `RMGUI_SKIN_PART_THUMB_HORIZONTAL`

* SCROLLBAR-only axis-specific art; absent entries use THUMB/TRACK.

## `RMGUI_SKIN_PART_MENU_ITEM`

* LIST_ROW art for popup rows: context-menu items, dropdown options and combo
suggestions. Absent entries use LIST_ROW/FACE. Lion declares it so that, as
in Aqua, a hovered, pressed or keyboard-focused menu item takes the selection
highlight while in-window list rows show no hover face.

## `rmgui_skin_mode_t`

Nine-patch uses physical source insets; tile repeats the full source.
`RMGUI_SKIN_DROPDOWN_PATCH` (KDL `mode dropdown-patch`) is a nine-patch for
`dropdown face` only. Its positive right inset is a trailing chevron well:
the closed row reserves it for the arrow and selects ink against its pixels.
Ordinary nine-patches never opt in, regardless of sheet name.

## `rmgui_skin_tint_kind_t`

None uses opaque white; literal and role multiply straight RGBA channels.
ROLE_RAMP maps source luminance floor((54R+183G+19B)/256) from the role
in tint.r (black endpoint) to tint_role (white endpoint), interpolating
straight RGBA with halves-up /255 rounding, then multiplying source alpha.
tint.g/b must be zero and tint.a must be 255. KDL: tint ramp LOW HIGH.
ROLE_BEVEL uses tint.r/tint.g as an unordered pair of edge roles, ordered
dark/light by (54R²+183G²+19B²)/256 in the active scheme; tint_role is the
face role. Luminance 0/128/255 selects shade/face/highlight, with linear
halves-up RGBA interpolation between stops; source alpha still multiplies.
tint.b must be zero and tint.a must be 255. KDL: tint bevel EDGE FACE EDGE.

## `rmgui_skin_t`

Immutable declaration. Source/insets are physical tier pixels (tier is a
percentage in 50..400). States contain one interaction bit plus optional
INACTIVE. Tile rejects insets and patch flags; STRIPES requires tile.
Painting at a scale other than the tier resamples the art, so a feature
inside it (a frame ring, a rule) lands within one device pixel of where a
layout that rounds the same logical length puts it, not exactly on it.
Art that must meet layout edges needs a tier at the painted scale.

## `rmgui_skin_t.sheet`

Borrowed NUL-terminated lowercase ASCII kebab-case.

## `rmgui_skin_set_t`

Borrowed declarations sorted uniquely by target,part,states,tier_percent.
Sheet names have no library length limit; keep their storage alive too.

## `rmgui_skin_image_t`

Named borrowed tight RGBA sheet; neither header nor pixels are modified.

## `RMGUI_SKIN_MAX_SHEETS`

Most rows a sheet manifest or skin pack accepts.

## `rmgui_skin_sheet_t`

One sheet of a skin pack: its declaration name ([a-z][a-z0-9-]*), tier
percent in 50..400, size in 1..4096 pixels per axis, and tightly packed
top-down straight RGBA8 rows of width × 4 bytes. pixels is borrowed and
may be NULL where only the geometry is needed. A manifest row's byte count
is width × height × 4.

## `rmgui_skin_bound_t`

Parallel bound entry borrowing declaration and read-only sheet.

## `rmgui_skin_binding`

Borrowed immutable bound table; keep entries, declarations and sheets alive
until every resolved style using this binding is retired.

## `rmgui_skin_cache_t`

* Owned bounded sprite/label-ink cache. Sources remain borrowed and immutable
until clear/destroy; clear before changing or releasing any source pixels.
Creation allocates byte_capacity plus at most 64 KiB fixed metadata for 416
sprites and 96 label inks, and returns NULL on allocation failure.
Painting, clear and scope allocate nothing.
Each cache and its borrowed sources belong to one calling thread.

## `rmgui_skin_cache_create`

* Create an empty cache under the ownership and allocation contract above.

## `rmgui_skin_cache_destroy`

* Release an inactive cache; NULL is permitted.

## `rmgui_skin_cache_clear`

* Forget all cached sprites and label inks; NULL is permitted.

## `rmgui_skin_cache_scope`

* Set the current thread's optional skin-paint cache, returning the previous
scope. Restore that pointer after painting. NULL selects uncached painting;
oversize sprites retain uncached semantics. Scopes may nest.

## `rmgui_skin_bind`

Validate sorted declarations, unique image names and source bounds, then
bind without allocation. Only caller capacity limits the entry count.
Returns 0/-1; out is unchanged on error, scratch unspecified. NULL storage
is permitted only for empty tables. Scratch must not alias a published
binding. Names, declarations and sheets are borrowed read-only and must
remain alive; sheets must not alias painting destination storage.

## `rmgui_style_resolve_with_skins`

Ordinary resolution plus borrowed skin binding/colour roles. NULL skins is
semantically plain resolution. Returns 0/-1 with out unchanged on error.

## `rmgui_skin_is_opaque`

* Return 1 only when the selected source and tint cover every destination
pixel opaquely, or 0 for missing/invalid input or conservative refusal.
Sources are inspected read-only; this call allocates nothing.

## `rmgui_skin_paint`

Paint the normalized target/part/state with the first tier at or above the
paint scale, or the largest if none. State priority is DISABLED, PRESSED,
HOVER, SELECTED, FOCUSED, DEFAULT; INACTIVE
is independent. Never inherit another state/part. SELECTED overrides
HOVER/PRESSED only when its matching entry is a nine-patch with non-zero
insets. Missing, tile and zero-inset selected art retain interaction art.
For enabled SELECTED controls, compose at most one matching nine-patch
perimeter: PRESSED, otherwise FOCUSED, otherwise HOVER.
The selected interior is untouched by perimeter composition.
Each disjoint outer destination band's width is its scaled source inset
capped at two logical pixels (rounded to device pixels, minimum cap one);
opposing bands shrink proportionally when the destination is smaller.
Physical corner-preserving caps are not perimeter widths. Tiles,
zero-width bands and absent entries contribute nothing.
Return 1 for present base skin (even transparent), 0 for no match, NULL
inputs or empty dst/clip. Origin is absolute device px; no allocation or
procedural fallback is performed. WINDOW/TOOLBAR and WINDOW/STATUS use
shared chrome dst/origin and individual band clips to keep material phase
continuous; painting a band changes neither geometry nor client BODY.

## `rmgui_skin_paint_to`

Explicit destination skin painter. Sheets remain immutable through RECORD
submit/discard. Return matches rmgui_skin_paint; stream errors latch.

## `rmgui_skin_recipe`

Lower the selected sheet part to one caller-owned image recipe layer.
This exposes builtin skins through the same recipe evaluator as host
classes. Source sheet storage remains borrowed. Return 0, or -1 without
changing out for missing/invalid input. origin is in device pixels.

## `rmgui_style_decode_with_assets_kdl`

Unified schema-2/3/4 decode. Palette requires refs_out. Skin declarations and
NUL-terminated sheet names are copied into caller scratch and name storage;
keep both alive until the returned set and its bindings are retired. A
schema-4 sheets row stores its name once for all of its declarations.
Empty skins permits NULL storage and zero capacities. Returns 0/-1 on
invalid input or exhausted caller capacity; snapshot/refs/set unchanged on
failure, both scratch areas unspecified. Neither may alias an active set.
No sheets are loaded. max_bytes=0 selects RMGUI_STYLE_DEFAULT_MAX_BYTES.

## `rmgui_style_encode_with_assets_kdl`

Canonical export preserving role identities and sorted declarations: schema
4 with skin declarations, schema 3 without. Skins become a sheets block and
one object per target and part shape; only declarations that layout cannot
hold stay schema-3 skin rows. The document never needs more name storage
than the declarations' own names. NULL refs/skins mean none. Skin exports
omit scheme-default scalar values and optional skin defaults. Return
required bytes excluding NUL, or 0 for
invalid input or a complete document exceeding decoder byte/node limits.
A supplied buffer receives a NUL-terminated prefix, empty on refusal.
