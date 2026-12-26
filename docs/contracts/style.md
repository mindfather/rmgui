# style.h contracts

Caller-owned style declarations and resolved paint data.

## `RMGUI_STYLE_SCHEMA_VERSION`

Newest KDL schema. Writers use it for documents with skin declarations and
schema 3 otherwise; decoders accept schema 2 through this version.

## `RMGUI_STYLE_DEFAULT_MAX_BYTES`

Zero per-call codec limit selects this default; callers may choose larger.

## `rmgui_style_class_t`

Twelve paintable template classes, in schema section order.

## `rmgui_style_state_t`

Paint states are a bit set; NORMAL is empty, DISABLED overrides interaction.
DEFAULT marks the host's default action; INACTIVE is orthogonal window state.

## `rmgui_style_states_name`

Formats a state set into out, snprintf-style; invalid bits are ignored.

## `rmgui_style_text_t`

Font-size-delta token chosen by a text-bearing class.

## `rmgui_style_spring_t`

Preset spring response for a class's authorable motion.

## `rmgui_style_scheme_t`

Named preset palette; DEFAULT is the builtin token palette.

## `RMGUI_STYLE_SCHEME_AQUA`

* Light Tiger role palette; skin materials remain scheme-derived.

## `RMGUI_STYLE_SCHEME_AERO`

* Light Vista role palette with blue-teal accent/surface relationships.

## `rmgui_style_spacing_t`

All declaration metrics are logical px at 100% unless named _pct or _ms.

## `rmgui_style_motion_t`

Every class carries the same flat eleven motion fields; zero amplitudes disable shake.

## `rmgui_window_style_t`

Window chrome metrics: title_height=0 inherits line height plus extra height;
control size=0 and gap=-1 inherit title-button size/gap. A zero frame stroke
means one device pixel at every DPI. Transparent shadow disables its paint.
title_button_alignment 0 tops the caption controls level with the title
text's line; 1 centres the band of the tallest control in the title bar and
insets the controls from the bar's control-side edge by the same distance
plus title_button_margin_right. A band taller than the bar sits at its top.

## `rmgui_chart_style_t`

Palette indices are 0..5; all chart colours are authored independently.

## `rmgui_progress_style_t`

Orientation-neutral progress metrics; periods are ms and fill_mode is 0..2.

## `rmgui_scrollbar_style_t`

Scrollbar metrics and independent part colours; durations are unscaled ms.

## `rmgui_style_snapshot_t`

Plain caller-owned value. Each token_ref is zero (literal), or one plus
the index of a spacing/colour token schema row; unused tail must be zero.

## `rmgui_style_snapshot_t.scheme`

rmgui_style_scheme_t

## `rmgui_style_motion_resolved_t`

Resolved motion, in device px except durations (ms) and fixed-point scales.

## `rmgui_skin_binding_t`

Borrowed skin binding; defined by skin.h and never owned by a style record.

## `rmgui_style_resolved_t`

One class at a state, font size and UI scale; unused roles are zero.
Lengths are device px; enum values, percentages and ms remain unscaled.
Window inheritance sentinels are resolved. skin, skin_colors and their
backing storage are borrowed and must outlive use. Plain resolve leaves
them NULL; origins begin at framebuffer (0,0) and may be host-overridden.

corner_radius is the corner radius, device px, of the rounded silhouette
the library's painter gives the class's face, so a shadow, glow or cut-out
that follows the face reads it from the record that paints it. With a
skin bound (rmgui_style_resolve_with_skins), BUTTON, DROPDOWN, LIST_ROW,
TEXT_FIELD, TAB, WINDOW and CONTEXT_MENU take it from the outside corner
of the skin's FACE art; PROGRESS takes its authored `radius`; every other
class, and any face drawn square, is 0. A host that paints its own face
sets the field to that face's radius.

opening_radius is WINDOW's opening-radius in device px: the radius
window_frame.h rounds the content opening's corners by. Other classes are 0.

## `rmgui_style_resolved_t.recipes`

Borrowed registered-class recipes and resolved property storage.

## `rmgui_style_resolved_t.recipe_scratch`

Optional caller intersections for registered contour recipes.

## `rmgui_desktop_style_resolved_t`

Shell-owned roles; no painted-state parameter.

## `rmgui_style_builtin`

Immutable builtin declaration; copy by value before editing.

## `rmgui_style_scheme_name`

Static lowercase kebab-case scheme name, NULL for invalid scheme.

## `rmgui_style_scheme_apply`

Changes only the eleven named colour tokens and scheme metadata; invalid
arguments return -1 leaving snapshot unchanged.

## `rmgui_style_syntax_t`

Syntax-highlight role, painted over the scheme's background token.

## `rmgui_style_scheme_syntax`

Writes an opaque scheme syntax colour to out; invalid arguments return -1
without changing out.

## `rmgui_style_validate`

Validates all 381 fields, references, metadata, and cross-field invariants;
null/invalid returns -1 with bounded error; success writes empty error.

## `rmgui_style_resolve`

Resolve a validated snapshot at positive font_px and scale_percent 1..400;
invalid inputs return -1 without changing out. DISABLED paints from the
declaration: a text-bearing class's `text` is its text_disabled, or the
border_strong token for one that declares none (button, dropdown, tab),
which is also its `text_disabled`; a dropdown's chevron and a choice's
mark take that ink too, an unfocused choice ring the border token, a
slider's filled track and thumb its thumb_border colour, a
list row's face, a context-menu item's face and a window's title band the
background token, and a window's title-button bevel highlight its
text_disabled.

## `rmgui_style_resolve_desktop`

Resolve host-owned shell metrics at UI scale 1..400 into out; invalid inputs
return -1 without changing out.
