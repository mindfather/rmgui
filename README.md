# RMGui

A C11 retained-mode UI library: a trusted layout kernel, a style schema
with independent KDL and JSON front ends, widget painters, bytes-in fonts and images, and a
software framebuffer. It has no windowing, filesystem or asset-loading
dependencies — the host supplies trusted bytes, pixels and input, and
the library arranges and paints. Headers and archive must agree on the ABI
generation, i.e. `rmgui_abi_version() == RMGUI_ABI_VERSION` (the archive's
`rmgui_version()` string likewise equals `RMGUI_VERSION_STRING`); while
MAJOR is 0, MINOR is the ABI generation. Link `librmgui.a libckdl.a -lm`
plus the per-target flags in `rmgui.target`.

## Module map

    rmgui/core       geom, fb, draw (+gradient, rounded, image_fill), mask, image,
                     font, text, style(+schema,extensions), style_kdl, style_json, palettes,
                     skin.h (skins, bound sheets), layout kernel, scroll (+parts),
                     focus, input, paint
    rmgui/effects    motion, element motion (+keyed store), layers,
                     particles, backdrops, patterns, emboss — built on core
    rmgui/elements   widget painters (button, image button, choice, slider, progress,
                     dropdown, list row, field, tab, context menu, section,
                     window frame (+caption controls, shadow), charts)
                     and the dock tree — built on core
    rmgui/gpu        explicit CPU/record targets and target-aware painting;
                     gpu_sokol.h: host-owned sokol_gfx pass (outside umbrella)
    rmgui/mesh       bounded GLB scenes, Hover animation, badge UV instances,
                     allocation-free orthographic CPU cel painter
    rmgui/rmgui.h    the umbrella: the whole public surface except gpu_sokol.h

## Modules

The library is a set of modules, listed with their sources, headers and
declared dependencies in `rmgui.mk`: `base` (geometry, input events, the
framebuffer, blended primitives, masks, gradients), `motion`, `text` (the
bytes-in font, measuring, line breaking), `render` (the paint-target IR and
what it replays), `path` (caller-owned Q16 curves and stroked geometry;
depends on `base render`), `style`, `style_kdl`, `style_json`, `recipe`
(caller-owned paint data; depends on `base render style`), `skin`, `ui` (face and scroll painters), `layout`,
one module per element (`button`, `field`, `dock`, `charts`, ...), `a11y`
(semantic snapshots, element adapters and host actions), the GPU modules
(`gpu_sokol`, `gpu_mesh`, `gpu_cloud_orb`, `gpu_native`) and `mesh`.
Optional `tracks` provides style-independent property animation; `tracks_style`
adds schema/extension projections and depends only on `tracks style`.
Directories group files for reading; modules are what depend on each other
(`render` replays glyphs, so the font cache lives in `text` and its drawing
in `render`; the directories do not show that). `make check-modules` fails
when an object calls into a module its entry does not declare, when the
declared graph has a cycle or an unknown name, or when ckdl is reached from
a module that does not list it.

Using less costs nothing to configure:

- A program links only what it calls. `librmgui.a` holds one object per
  source and the library is built with `-ffunction-sections
  -fdata-sections`, so a linker takes only the members a program refers to,
  and with `-Wl,--gc-sections` (`-Wl,-dead_strip` on macOS) only the
  functions. A program that draws a rounded rect links no layout, style, KDL
  or mesh code (`make check-modules` links one against the full archive and
  asserts it). The `windows-x86_64` profile omits `-fdata-sections`: GCC for
  mingw-w64 would otherwise store every zero-initialised static as zeros in
  the PE image.
- A source consumer may build a subset: `make native
  RMGUI_SELECT="base text render"` compiles and installs exactly those
  modules, and the selection must be closed under the declared
  dependencies. `rmgui.h` takes each include when the header is installed,
  so it works for any selection.
- No module changes the layout of a type another module declares, and no
  macro selects a struct member: every selection is the same ABI, so a
  program built against the full package links against any archive holding
  the modules it uses. Capacity belongs to the caller, as storage the
  caller sizes (see the layout kernel), not to a build option.

New modules add `modules.d/<name>.mk` (appending to `RMGUI_MODULES` and
defining `RMGUI_MOD_<name>_SRCS`, `_HEADERS`, `_PRIVATE`, `_DEPS` and, for
tests, `modules.d/tests/<name>.mk`).

### Composed widgets

`combo.h`, `datepicker.h`, `colorpicker.h`, `toast.h` and `richtext.h` are
independent element modules. Their painters accept caller-resolved extension
classes; they add no built-in style classes. The Widgets showcase composes
them with a 5,000-entry quest selector and an editable Markdown help pane.

- A combo borrows an existing single-line field, immutable entry strings,
  match indices and a separate committed-text buffer. Matching is bytewise,
  locale-free prefix/substring matching unless the caller supplies a matcher.
- Calendar years are Gregorian 1–9999. Serial days are relative to 1970-01-01;
  localization, week start and today belong to the caller. A completed range
  refuses if any date inside it is disabled.
- Colour conversion uses encoded RGBA, without gamma correction. HSV units
  are tenths of a degree and tenths of a percent; RGB–HSV–RGB differs by at
  most one byte per channel. The host handles eyedropper requests.
- Toasts borrow FIFO slots and message strings. Only visible, unhovered
  notifications age; queued items wait. Stack extents fit signed Q16 pixels
  (32767 pixels). Reduced motion snaps the caller-owned reflow springs.
- Rich text borrows UTF-8, styled spans, paragraphs, fonts and a complete
  caller-owned line cache. Selection/copy offsets are UTF-8 bytes. Its small
  Markdown helper is intentionally not CommonMark; source and output buffers
  must remain disjoint.

Capacity failures refuse instead of allocating or truncating output. Counts
returned in input events fit `int`; field byte ceilings remain those of
`field.h`. See each header for the operation's transactional boundaries.


### Dashboard controls

`splitter`, `tooltip`, `toggle`, `spinbox`, `toolbar` and `menubar` are separate
modules. The Controls dashboard composes nested panes, a field-backed integer
and fixed-point editor, an overflowing toolbar and a forty-tab strip.

- Splitters borrow pane constraints, sizes and scratch. Resizing preserves
  collapsed panes and distributes flexible space proportionally; integer
  remainders go to earlier eligible panes. Hosts supply independent state for
  nested splitters and translate resize-cursor requests through host services.
- Tooltip groups arbitrate one visible tooltip and advance only with supplied
  millisecond deltas. Keep group/state addresses stable while associated.
  Placement flips/shifts inside host bounds; rich hooks share the paint target.
- Toggles animate through integer motion springs; reduced motion is immediate.
  Spin boxes retain committed integer units of `10^-decimals` while the real
  field holds an editable draft. Re-layout after input/value changes. Enter
  commits valid text; Escape and invalid commits restore the committed value.
- Toolbar items, geometry and overflow models are caller storage. Adjacent
  equal nonzero groups move together. Menubars borrow top-level and popup
  arrays; Alt mnemonics and arrow traversal share generic context-menu input.
  Context menus require explicit item models: labels, command values,
  disabled bytes and separator placement belong to the caller.
- `rmgui_tab_strip_t` extends the base tab model with caller-owned label,
  close-geometry and menu arrays. Close/reorder events request host model
  changes; they never mutate identities. Rebind after applying those changes.
  Result indices fit `int`; geometry extents fit `int`. Storage exhaustion
  refuses instead of allocating. Painter styles are caller-resolved extension
  classes, without adding built-in classes.

### Indexed models

`model.h` borrows indexed access, stable-ID lookup and optional prefix-height
callbacks; fixed heights need no prefix array. Call the field-level row mark
functions after editing data, then synchronize retained selection by identity.
`list_row.h` retains the independently usable row element and its painters;
its virtual list view paints visible model rows through those same painters,
with selection/focus in caller-owned view state. `tree.h` and `table.h` share
that visible window and row implementation. Selection
uses caller-owned hash slots (two slots per selected identity, or one slot
for a single identity); exhaustion refuses the entire selection change.
Tree callbacks own the visible preorder projection and atomically load or
refuse children. Supply sibling positions/counts for tree accessibility.
Bulk expansion returns 0 when complete, +1 with an explicit committed callback
count if work stops at its budget or a later callback refuses, and -1 only
before any mutation (outputs unchanged). A +1 result is not completion.
Table column arrays own widths, constraints and optional visual order; sort
and reorder results ask the caller to update its data, not a reconciler.
Models use `size_t` row indices, uint64 identities except `UINT64_MAX`, and
signed 64-bit cumulative pixel heights. Accessibility metadata fits uint32.
Resolve user-registered tree/table/header extension classes, then convert their
eight named properties with `rmgui_model_style`; no builtin class is added.
The Models showcase exposes lazy loading, live insertion/removal, selection,
keyboard/type-ahead input, header resizing/sorting and accessibility actions.


### Style configuration

`style` owns plain snapshots, typed schema access, extension classes, schemes
and palette data; it contains no text codec or ckdl dependency. `style_kdl`
owns the KDL codecs and is the only style module requiring ckdl. `style_json`
is an allocation-free strict RFC 8259 front end over the same schema.
Include their respective headers when using individual modules.

Schema rows are addressable as section/leaf pairs or `section.leaf` paths.
The neutral tagged-value API preserves spacing/colour token identities and
rejects incompatible types, unknown names and out-of-range integers with
diagnostics rather than clamping. A walk emits scheme metadata and every row
once; the extension walk additionally emits registered properties and authored
overlays. Decode operations take a per-call byte budget; zero chooses
`RMGUI_STYLE_DEFAULT_MAX_BYTES`, not a library-imposed maximum. Outputs remain
unchanged on refusal; diagnostics use the caller's buffer and capacity.

Style JSON is an object with `"schema":3`, optional `"scheme":"nord"`,
`"spacing":{...}`, `"font-size-delta":{...}`, `"colors":{...}`,
`"templates":{"button":{...},...}` and `"desktop":{...}`. Leaves use the
schema's dashed names: integers, `[red,green,blue,alpha]` byte arrays,
text-style/spring names, or token strings such as `"$spacing.md"` and
`"$colors.accent"`. Omitted fields inherit the builtin snapshot; unknown or
duplicate keys, malformed UTF-8/Unicode, trailing input and invalid values
are errors with line/column diagnostics. KDL retains its canonical schema-3
spelling and accepts schema-2 input.

Runtime classes borrow caller descriptor names and enum tables, and store
copied properties/overlays in caller-sized arrays. Builtin class IDs remain
`0..RMGUI_STYLE_CLASS_COUNT-1`; extension IDs start at
`RMGUI_STYLE_CLASS_COUNT`, in registration order. Resolution writes a
caller-sized typed property table. Lengths scale with UI scale; integers and
enums do not. Precedence is base, HOVER, PRESSED, FOCUSED, DISABLED, SELECTED,
DEFAULT, INACTIVE, with later authored overlays winning independently.
Register descriptors before decoding values. KDL authors
`class "badge" { count 7; state hover { count 8; } }`; JSON authors
`"classes":{"badge":{"values":{"count":7},"states":{"hover":{"count":8}}}}`.
Extension decoding takes a disjoint caller-owned scratch registry to preserve
transactional failure, including allocation failure inside the KDL reader.

#### Paint recipes and registered faces

`<rmgui/recipe.h>` describes paint as borrowed C tables, independent of a
text codec. `rmgui_recipe_paint_to` evaluates ordered layers into CPU or
RECORD targets without allocation. Layers provide independently rounded
fills, rounded strokes, exterior shadow/glow, linear/radial/conic gradients,
filtered images, nearest nine-patch/tile fills (multiply, luminance ramp or
three-stop bevel tint), general Q16 contours, and text ink selection.
Layer state masks select required and excluded flags. Insets and radii run
clockwise from top and top-left respectively. Literal metrics scale from
logical pixels; property references read already-resolved COLOR or LENGTH/INT
properties by class-local ID. Gradient endpoints are Q16 fractions of the
inset bounds; radial radii are fractions of its extent. Contours use absolute
device Q16 vertices and caller-sized crossing storage. There is no recipe,
part or layer count limit beyond caller storage and primitive contracts.
Contours accept caller-preflattened path fills or stroke outlines; recipes
borrow the resulting vertices rather than retaining a path builder or
allocating flattening storage.
Equal-radius OVER fills with a nonempty inset rectangle and a shorter side
of at most 65535 device pixels use native-supported rounded-stroke commands
with identical CPU sample coverage. Other fills retain the per-corner fill
command; native replay may refuse that opcode.

Register a class with `rmgui_style_ext_register`, bind its borrowed
`rmgui_recipe_set_t` with `rmgui_style_ext_bind_recipes`, then use
`rmgui_style_resolve_recipes` to combine a builtin geometry template with its
own properties and faces. Part mappings use the skin target/part vocabulary;
the most specific state subset wins, with declaration order breaking ties.
A zero-state entry is the fallback. A matching recipe takes precedence over
bound skin art in library painters, including boxes, buttons, fields and list
rows; no unbound-style workaround is needed. Missing parts retain normal
skin/fallback behavior. An INK layer selects the label ink. For contour faces,
assign caller-owned intersections to `resolved.recipe_scratch`; other faces
need no scratch. Property storage, binding tables and source images remain
borrowed and must outlive resolved styles. Record commands snapshot scalar,
gradient and contour values, but image headers/pixels stay immutable through
submit/discard. CPU sources must not overlap the destination. The evaluator
checks every active layer against an empty destination before painting:
invalid inputs leave pixels and optional ink unchanged. Bounded RECORD
exhaustion poisons the stream, preventing prefix replay.
Only active image layers impose the CPU source nonaliasing constraint.
An INK layer changes the returned ink or a library element's label colour;
it does not emit text itself.

Recipes are runtime data, not callbacks or a closed skin enum. Existing
KDL/JSON extension property codecs can edit their parameters; recipe graph
storage and asset ownership remain host responsibilities. Registry copies
preserve borrowed recipe bindings. The optional `recipe` module does not
depend on codecs, builtin skins, or the path builder.

`rmgui_skin_recipe` exposes a selected skin part as a caller-owned image
recipe layer, including its source, tier ratio, tint, nine-patch geometry
and tile phase. All six builtin skins use this same image-recipe model;
their sprite cache is an equivalent optimized evaluation. The source sheets
remain generated artwork rather than being rerasterized with different
coverage rules: flat-hairline uses its own coverage/alpha thresholds;
bevel-classic and pixel-retro use pixel-owned glyphs and edges; remix uses
scheme-derived material grain; Lion uses capsule/material silhouettes;
Experience uses its native-tier artwork and semantic caption/progress
colours. Replacing those source pixels with the general AA shape primitives
would change the established images. Their part/state mapping, tint and
stretch/tile structure are recipe data; their source-art generators are
retained for byte identity. The Recipes showcase edits a registered quest
card, compares CPU and RECORD pixels, and reproduces each builtin skin from
its exposed recipe with a differing-pixel readout.

Gruvbox, Nord, Dracula and the other builtin schemes are example palette data,
not a closed authoring model. A caller-owned palette defines sixteen Base16
slots, eleven optional role overrides and syntax colours; C can apply it
directly, and KDL/JSON can encode and decode it without recompilation. JSON
palettes use `{"schema":3,"palette":{"base00":[0,0,0,255],...},
"roles":{...},"syntax":{...}}`; all sixteen slots are required. With a caller
palette, `"$base00"` and `"$role.accent"` preserve palette bindings.
The Style config showcase edits the same sheet through both front ends and
paints a runtime-defined badge. Its decode-budget control switches between the
caller pane capacity and 64 bytes; a refused Apply retains the live style.

`<rmgui/style_palette.h>` needs no codec. Built-in selection and
`rmgui_style_palette_builtin` read the same role and syntax examples; the
default example takes its roles from `rmgui_style_builtin()`. Copies are
independent, and all roles and non-plain syntax overlays are masked in.
Use role references to apply edited role data rather than Base16 slots:

```c
int authored_palette(rmgui_style_snapshot_t *sheet)
{
    rmgui_style_palette_t palette;
    rmgui_style_palette_refs_t refs = {0};
    if (rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_NORD, &palette) != 0)
        return -1;
    palette.roles.accent = (rmgui_color_t){64, 160, 224, 255};
    palette.roles.background = (rmgui_color_t){24, 28, 36, 255};
    for (size_t role = 0; role < RMGUI_STYLE_ROLE_COUNT; ++role)
        refs.roles[role].kind = RMGUI_STYLE_PALETTE_ROLE;
    return rmgui_style_palette_apply(sheet, &palette, &refs);
}
```

Pass an initialized valid declaration, for example a copy of
`*rmgui_style_builtin()`. Applying preserves class rows and token references,
sets scheme metadata to DEFAULT and leaves the snapshot unchanged on refusal.
Use `rmgui_style_palette_syntax` for the edited copy's syntax, including plain
text. The Authored examples showcase cycles schemes and edits a copied accent
and background without changing the surrounding sheet or built-in data.


Chart headers (`elements/chart_series.h`, `chart_axis.h`, `chart_bars.h`,
`chart_flame.h`, `chart_heat.h`, `chart_candles.h`, `chart_plot.h`,
`chart_spark.h`: series, axis, bars, flame, heat, candles, plot, spark)
include a caller-owned series ring with per-column downsampling and plot
painters that write only within the intersection of `clip` and `rect` and
allocate nothing.

CPU anti-aliased lines step their rectangle's exact integer edge bounds
between sample rows rather than solving every edge again per pixel row.
The fixed stack state allocates nothing and preserves the 16x16 strict
sample coverage, clipping, round-cap hull and blending rules byte-for-byte;
RECORD commands and native analytic lines are unchanged.

Three cross-module edges to know. `core/image.h` includes `core/layout.h`
to paint published IMAGE artwork. `core/layout.h` includes
`effects/layer.h` and embeds its `rmgui_layer_transform_t` /
`rmgui_layer_shadow_t` by value in every layout node's visual record —
those two types are shared value types, part of the layout ABI wherever
they are declared. Size layer and layout storage from matching headers,
using `sizeof` or the storage macros rather than hard-coded byte counts.
`effects/element_motion.h` includes `core/style.h`:
it turns a class's resolved record (`rmgui_style_resolved_t`) into a layer
transform and shadow, and a dragged element's sway into a layer rotation.
`rmgui.h` includes core, then elements, then effects.

Element motion recipes are exposed read-only as
`rmgui_element_motion_recipes[RMGUI_ELEMENT_MOTION_RECIPE_COUNT]`, ordered
hover, press, lift, attention, refusal, sway. The maps, waves, envelope ease
and sway constants are the data evaluated by the built-ins; scale and colour
endpoints still come from the current resolved style. Spring maps divide
the raw Q16 position by 16 before mixing, preserving overshoot and the
spring's rest threshold. `rmgui_motion_wave` rounds the amplitude/wave mix
before the decay mix, in the amplitude's units (whole device pixels for
element shakes); replacing it with one Q16 product changes the result.
Retiming preserves envelope fraction, not wave phase. Motion state remains
caller-owned and allocation-free; recipe data has static lifetime.

A shadow follows the rounded rect of the face it is cast from. Share one
`rmgui_corner_radii_t` value between the face and `shadow.radii`; its fields
are `top_left`, `top_right`, `bottom_right`, `bottom_left`, in device pixels:

```c
rmgui_corner_radii_t radii = {12, 4, 16, 0};
shadow.radii = radii;
rmgui_draw_fill_rounded_corners(fb, clip, rect, radii, color, RMGUI_DRAW_MODE_OVER);
```

For motion-generated lift shadows and hover glows, pass that same value to
`rmgui_element_motion_visual(m, rs, radii, t, shadow)`, after the resolved
style and before the transform output. The radii already match the fill's
device pixels; motion does not scale them again. A casting layer requires
all four radii to be nonnegative; a non-casting shadow ignores them. Each
radius is clamped independently to `floor(min(w, h) / 2)`, so adjacent radii
sum to no more than their shared edge. Use the same values and face extent
for fill and shadow so their clamped geometry agrees. Positional shadow
initializers retain field order but nest the radii:
`{offset_x, offset_y, {tl, tr, br, bl}, blur_px, color, mode}`.

`rmgui_corner_radii_uniform(radius)` produces four equal radii. Built-in
button, dropdown, list-row, text-field, tab, window and context-menu faces
use the resolved `rs.corner_radius`, including the silhouette of bound skin
art from `rmgui_style_resolve_with_skins`; progress uses its authored radius.
Their motion callers can share `rmgui_corner_radii_uniform(rs.corner_radius)`.
Choice indicators are separate faces: a radio indicator uses half its width,
and a checkbox indicator is square. A layout node's snapshot likewise shares
its clamped uniform radius between painting, hit testing and shadowing.

Raster coverage has one deliberate distinction: `rmgui_draw_fill_rounded`
uses binary scanlines, while `rmgui_draw_fill_rounded_corners` antialiases its
edges. Uniform layer shadows preserve the legacy binary silhouette and
raster digests; asymmetric shadows use the exact antialiased silhouette of
`rmgui_draw_fill_rounded_corners`.

`tracks` provides caller-owned Q16 property animation: tweens, springs, borrowed
keyframes, decaying noise, staged sine/noise envelopes, trigger tables,
sequence/parallel groups and centre/edge stagger. Channels cover layer
transforms, tint, glow/shadow and corner radius; IDs from `RMGUI_TRACK_USER`
animate any host property. Mixing follows play order with override, saturating
add or Q16 multiply. `rmgui_tracks_layer` maps the built-in channels into
ordinary layer values without painting or allocating. `RMGUI_TRACK_WAVE`
uses `spec.wave` period/cell and `spec.ease` decay, with independently rounded
amplitude and envelope mixes, shared with the element attention/refusal recipes.
Track slots and polled completion/emitter requests use caller-sized arrays.
Drain `event_count` after consuming requests; a full queue refuses the whole
advance without mutation. Held slots must be cleared before reuse. Hosts
advance milliseconds, set pause/time scale, seek, or retarget to a
velocity-preserving spring. Durations/delays are uint32 milliseconds; values
are signed Q16 (roughly ±32768), with no library-imposed pool bound.
Game-feel presets are ordinary `rmgui_track_feel_recipe_t` authoring data:
`rmgui_tracks_feel_recipe` borrows a static template, and `rmgui_tracks_feel`
fills its dynamic channel/endpoints/duration using the same data. Copy and edit
either form; playback has no knowledge of preset names. Flash/pop divide the
duration by two and yoyo; punch computes a saturated velocity kick and returns
to its starting value. `rmgui_tracks_finish` provides reduced motion: call after
play and when preference changes, instead of advancing. It atomically queues
completion events, snaps springs to target, zeros shakes/waves, and evaluates
other endpoints, preserving finite yoyo direction; infinite loops finish their
first cycle. It ignores pause and respects hold; event-capacity refusal changes
nothing. Drain the event queue before finishing another group.

`tracks_style` leaves animation independent of codecs and class vocabulary.
`rmgui_track_property_t` maps four arbitrary channel IDs to a scalar or normalized
RGBA. `rmgui_tracks_style_field` projects into any schema row, resolves and
unlinks references, floors scalar Q16, checks row bounds, and rounds/clamps
colour channels to bytes; cross-field validation remains separate.
`rmgui_tracks_ext_property` projects into one resolved extension property,
validating INT/LENGTH/ENUM bounds against its descriptor. Supply the resolution's
scale (1..400); LENGTH channels use device pixels. Neither function allocates,
paints or changes registry descriptors. Numeric bases must fit -32768..32767;
invalid pointers, rows, properties, scales or values return -1 unchanged.
Use a fresh paint snapshot/resolved copy to avoid editing authored application
state, and reproject after stepping, seeking or finishing tracks. The Motion
tracks page lists all ten feel templates and six element
recipes, compares named and data evaluations with scrub/play controls, edits
custom keyframes live, and applies them to both a schema and extension radius.

CPU linear gradients use exact quotient/remainder stepping for ordinary
axes, with the wide-integer path retained for extreme coordinates. Vertical
gradients evaluate colour once per row; equal-alpha segments use exact
32-bit reciprocal interpolation. Fractionally translated layers reuse
invariant filter fractions and omit identity horizontal interpolation.
These paths allocate no storage and preserve the existing integer rounding
and premultiplied painter order byte for byte.

`paths/path.h` builds Move/Line/Quad/Cubic/endpoint-Arc/Close commands into
caller-provided command and point arrays. Fill handles nonconvex and
self-intersecting contours with nonzero or even-odd winding; stroke supports
butt, round and square caps, miter/round/bevel joins, and signed-offset dash
arrays. Callers provide flattened-vertex, stroke-geometry and scanline-crossing
scratch. Crossing storage needs one `rmgui_draw_crossing_t` per vertex,
including its Y schedule and persistent crossing-order workspace; size it
with `sizeof`, not a fixed byte stride. Exhaustion refuses before pixels
change. Curves use deterministic
integer subdivision and the same Q8 rounding and 16×16 sample grid as
`draw_aa`; the header specifies the flattening tolerance and Q16 range.
Target variants snapshot flattened geometry; submit scratch holds the
largest command's crossing array plus alignment padding. Native GPU
submission explicitly refuses these new operations rather than silently
substituting a different rasterizer.

Gradients accept any positive `int` stop count, including conic gradients
with clockwise Q16-turn rotation. Filtered tile and nine-patch painters
interpolate premultiplied RGBA before tinting, wrapping tiled axes and
clamping stretched axes. `rounded.h` provides AA independent-corner fills,
checked per-side rectangle insets and single-composite side borders.
The Paths showcase page exposes curve dragging, dash/cap/join and winding
controls alongside these fills. All these CPU painters are integer-only,
allocation-free and replay byte-identically through their target variants.

`core/mask.h` owns 8-bit coverage masks and provides rounded-rectangle,
ellipse, convex-polygon and framebuffer-alpha generators. A layout node's
optional `shape` intersects its rounded-rect and clip hit region; rejected
pixels fall through to earlier siblings or the enclosing input scope.
Masks are stretched by nearest-pixel mapping and hit at coverage 128 or
above. The kernel borrows the mask without copying: keep it allocated and
unmodified until every snapshot generation using it is no longer queried.

`rmgui_input_shape` filters pointer and wheel events before any element input call; use a rect enclosing all input regions for grouped elements. Sprite-sheet image buttons (`elements/image_button.h`) reuse button state and input, select REST/HOVER/PRESSED/DISABLED frames, composite filtered straight-alpha images, and derive a node's hit mask from the REST frame. They paint no label.

Input is host-routed: primary pointer presses/releases keep their original
meaning; `u.pointer.mods` carries SHIFT/CTRL/ALT/META and `clicks` is the
press count (zero means one). Non-primary buttons use AUX events; contacts
use TOUCH events with stable IDs. `KEY_CHAR` carries a Unicode scalar for
shortcuts only, never committed text. `TEXT` commits UTF-8; `COMPOSITION`
borrows preedit UTF-8 and byte-boundary cursor/selection offsets for one call.
Hosts route keys, text and composition to the focused element.

The `host` module's optional `rmgui_host_t` services are borrowed per field,
never global: clipboard get/set copy UTF-8 byte spans into caller storage,
text-input rectangles position IME candidates, and cursor requests let the
host arbitrate the OS cursor. `rmgui_input_result_t.cursor == NONE` makes no
request; an explicit ARROW restores the default. Fields request TEXT over
their text region. Missing services refuse the operation, not the event loop.

Fields borrow optional history records and `capacity * stride` byte storage
from `rmgui_field_history_t`; no editing allocation occurs. Adjacent typing
and same-direction deletions coalesce until navigation or another command.
Full rings overwrite their oldest edit; edits larger than one slot clear
history but still edit the text. Undo then editing discards redo. Attach
history before binding; adopt/bind clear its contents. Clipboard paste uses
the field's caller-owned clipboard scratch and refuses invalid UTF-8 or a
paste that does not fit in full. `rmgui_field_command` exposes copy, cut,
paste, select-all, undo and redo directly; CTRL/META + CHAR A/C/X/V/Z/Y
provides the shortcuts (SHIFT+Z redoes).

CTRL/ALT + LEFT/RIGHT or BACKSPACE/DELETE moves/deletes words; SHIFT extends
selection. ALT + HOME/END moves to a newline-delimited paragraph edge;
plain HOME/END retains text-edge motion. Word runs group ASCII letters,
digits/underscore, Latin-1 and
Latin Extended letters (excluding multiplication/division), whitespace and
punctuation separately. Other scripts, including CJK, are single-codepoint
words; this is a deterministic tier, not Unicode word-break segmentation.
Double-click selects that run, triple-click the newline-delimited paragraph;
shift-click and captured dragging extend selection. Caller-owned preedit
storage preserves composition between calls: the run is underlined inline
on the caret row, horizontally clipped without changing committed wrapping
until TEXT commits. ESC or focus loss cancels it. The field reports the IME
caret rectangle through the optional host callback. Glyph LAND/WIPE records
committed edits, including clipboard and undo/redo edits.

The `gesture` module consumes TOUCH events in caller-owned contact storage.
`rmgui_gesture_init` copies configurable pixel slops and millisecond
thresholds; `rmgui_gesture_input` receives nondecreasing host timestamps,
or NULL events for long-press timer ticks. Its plain result combines tap,
double-tap, long-press, pan and pinch flags with signed Q16 positions,
translation, scale and clockwise rotation in turns. Cancellation drains
remaining contacts without synthetic end gestures; excess contacts refuse
without changing state. Integer square root and CORDIC preserve native/wasm
results without floating point. The INPUT showcase page provides a clipboard
shim, composition simulator, modifier/click monitor and mouse-driven gesture
pad without depending on a platform clipboard or touch device. In Pinch mode,
horizontal dragging changes separation; Alt + vertical dragging rotates the
visible contact pair while panning it.


`core/image.h` decodes PNG bytes into allocated straight-alpha RGBA8.
`rmgui_image_codecs_t` borrows a caller-sized array of decoder descriptor
pointers; initialize it with `rmgui_image_codecs_init`, explicitly register
codecs with `rmgui_image_codecs_add`, and dispatch by magic using
`rmgui_image_decode`. The first matching codec owns the decode attempt;
failure does not fall through to another codec. There is no global registry.
PNG's descriptor belongs to `image`; `image_jpeg` and `image_webp` are separate
optional modules, linked only when their descriptors or direct decoders are
used. Decode success transfers ownership to the caller (`rmgui_fb_free`);
refusal leaves the output unchanged. Pass `rmgui_image_limits_t` on each
decode to set dimension and pixel-count safety bounds, or NULL for the
`RMGUI_IMAGE_LIMITS_DEFAULT` policy (16,384 pixels per side, 16,777,216 pixels).
These defaults may be raised; positive `int` dimensions, representable byte
counts and format-specific integer limits still apply. The limits do not
bound intermediate allocations or CPU work of crafted compressed streams.
The Image formats showcase registers PNG, JPEG and WebP in one local registry.
JPEG supports baseline/progressive scans and applies EXIF orientations 1–8;
alpha is 255. Malformed EXIF and color profiles are ignored. Its encoded length
and decoded RGBA byte count must fit stb's signed `int` representation.
WebP supports still VP8L and VP8 with optional ALPH. VP8L and alpha are exact;
lossy RGB uses centered bilinear chroma and integer BT.601, within 3 per channel
of libwebp's default fancy-upsampled output. Different YUV-to-RGB upsamplers
(including ffmpeg's default conversion) need not meet that RGB bound.
Animation is refused; ICC/EXIF/XMP do not modify pixels.
`rmgui_image_paint` composites that framebuffer using an IMAGE snapshot's
artwork placement and clips, with nearest-neighbour INTEGER_SCALE and
filtered other fits, tint, and the intersection of rounded corners with an
optional coverage shape. The showcase's IMAGES page displays embedded
procedural PNGs, all four fits, soft alpha and cut-outs, and transactional
decode refusals. BUTTON's IMAGE view demonstrates the interactive four-frame
image button whose transparent corners are not clickable.

`mesh/mesh.h` retains the ABI 5 fixed-record GLB API for small scenes.
`mesh_large.h` adds exact-sized owned geometry, 32-bit indices, at most 65,536
triangles, 131,072 exported vertices and 8 MiB of GLB input. Release loaded
large models with `rmgui_mesh_large_release`; their small caller-owned poses
borrow the live model and store only per-primitive UV offsets. Both APIs
support embedded Hover animation, visibility and notification badges.
`mesh_paint.h` and `mesh_large_paint.h` rasterize cel bands and device-pixel
outlines with caller-owned supersampling scratch; the large path also supports
repeating UVs and sRGB-correct base-level bilinear PNG sampling. GPU large-mesh
entry points share the ordinary textured-mesh renderer. Desktop Environment's Earth
jigsaw globe is the start button: Hover rotates it, and clicking reopens
closed windows. Its rest image is cached. The five embedded showcase GLBs
are not installed or packaged with the library.

`gpu/draw_target.h` provides explicit CPU and bounded record destinations.
The caller supplies command, payload and resource storage before painting;
each command is 64 bytes. Prepare every text/size combination with
`rmgui_font_prepare_to` before the first recorded command; preparation may
allocate in the CPU font cache, but recording and replay do not allocate.
Keep pinned image/mask headers and pixels immutable and alive through
submit/discard. Captured glyph coverage and value payloads belong to the
stream; sealed child streams and their storage remain alive and immutable
through parent submit/discard.

Retained image and mask owners can declare an explicit nonzero identity and
generation before the first `_to` painter uses each source in a stream:
`rmgui_target_source_stamped(&target, &image, &stamp)` or
`rmgui_target_mask_stamped(&target, &mask, &stamp)`, where `stamp` is a
caller-owned `rmgui_source_stamp_t`. Every existing image, composite, blit and
mask painter reuses that pin. Keep the stamp alive through submit/discard and
increment its generation before recording changed bytes; never reuse a pair
for different contents. Native storage retains stamps in its bounded image/mask
slots, so eviction explicitly causes a later rehash/upload, not stale output.
No new storage allocation or implicit registry is introduced.

`RMGUI_VERIFY_PINNED_SOURCES` defaults to 1 without `NDEBUG`, retaining full
per-frame mutation checks, and to 0 with `NDEBUG`. With verification disabled,
native stamped sources hash pixels only on a residency miss or generation
change, and compare stamps and headers otherwise. Mutation without a generation
bump is a caller contract violation and is deliberately undetected. This
header-only behavior of `rmgui__target_pinned_hash` is part of the release
contract. Compatibility pins retain their existing behavior. The current
package workflow does **not** define `NDEBUG`, so packages retain verification;
this change does not silently change that policy. A clean package build can
opt out using `make NATIVE_CC='cc -DRMGUI_VERIFY_PINNED_SOURCES=0' native`
(use the corresponding compiler variable for other targets), or by adding
`-DRMGUI_VERIFY_PINNED_SOURCES=0` to `RMGUI_CFLAGS` in `rmgui.mk`. Rebuild the
library, not just the consumer. `make check-source-generation` exercises both
default and `NDEBUG` native configurations on software GL.

`rmgui_target_finish` seals the stream and reports its first failure.
`rmgui_target_submit` validates the whole stream before writing pixels,
replays once into a CPU framebuffer and consumes the stream. Supply separate
caller-owned replay scratch for simultaneously active layer surfaces; it
must not overlap the destination, stream storage or pinned sources.
No failed prefix is drawn. Discard resets storage and releases resource
references for an explicit retry. Existing framebuffer APIs retain their
ABI and pixel semantics; `_to` painters add explicit destinations.
Recording does not implement raw hosted GL rendering or manage a host's
graphics context, passes or presentation.

The layout kernel borrows all storage from its caller. For example,
`RMGUI_LAYOUT_STORAGE(arena, 3, 0, 0, 0, 128, 256, 8)` declares three nodes,
no grid/scroll/overlay records, 128 integer work slots, 256 text-scratch bytes
and eight damage rectangles; initialize with
`rmgui_layout_init(&kernel, &arena.storage)` and check its return value.
The descriptor also accepts separately allocated arrays (including both
snapshot buffers), so heap-backed large trees need no library rebuild.
There is no fixed node, child, depth, column or flex-weight cap; record and
traversal-scratch exhaustion return `-1`, preserve output arguments, and never
replace a published snapshot. Grid columns are borrowed immutable arrays
that must remain alive until reset. Borrowed text and retained line buffers
must also outlive every snapshot that uses them.

Field setters (`rmgui_layout_set_text`, `_set_hidden`, `_set_preferred_size`,
`_set_min_size`, `_set_max_size`, `_set_padding`, `_set_margin`, `_set_flex`,
`_set_visual`) invalidate only the affected declaration and ancestor
measurements; invalid calls refuse without mutation. Setting text invalidates
even when its borrowed pointer is unchanged. After arrangement,
`kernel.damage[0..damage_count)` describes repaint regions; unchanged passes
publish zero damage, and exhausted damage storage collapses to one union
with `damage_collapsed` set. Repaint the scene clipped to each region, not
just the changed node. The showcase owns its 512-node capacity and its
Layout storage / damage page demonstrates smaller storage, exhaustion,
setters and an unchanged pass interactively.

Text flow has no library text-length ceiling. `rmgui_text_flow_line` and
`rmgui_text_flow_line_prefix` take `char *scratch, size_t scratch_capacity`
before the output line. Fallback measurement needs enough disjoint caller
scratch for the remaining paragraph through its next newline plus NUL;
insufficient scratch returns `-1` with the output unchanged. An exact prefix
provider needs no scratch (`NULL, 0`), including for layout ellipsis.
Retained paragraph line-array exhaustion likewise refuses rather than
truncating. Text fields retain their separate editable-buffer capacity.

Optional `bidi`, `fallback` and `shaping` modules provide the explicit
`text_shape.h` pipeline; legacy font/text calls are unchanged. Unicode 17.0.0
UAX #9 resolves embeddings, isolates, brackets and per-line visual ordering.
Fonts are borrowed in priority order, with complete-cluster coverage, optional
sticky preference and a host resolver. `rmgui_shaper_t` accepts a borrowed
UTF-8 run, script, direction and language and returns face glyph ids, logical
byte clusters and integer positions into caller storage. The built-in adapter
preserves Latin cmap/kerning rounding; Arabic joining and complex scripts need
a host shaper such as HarfBuzz, which is not bundled.

`rmgui_text_options_t` borrows all workspace arrays. Capacity exhaustion returns
`-1` without publishing a result; workspace contents may change even on refusal.
Prepare shaped layouts for their CPU/record target before painting; shaping and
painting allocate nothing, while glyph preparation uses the existing raster
cache. Carets carry boundary affinity; logical arrows skip whole clusters and
visual arrows follow reordered edges. Selection returns caller-owned lists of
visual rectangles, while offsets remain logical UTF-8 bytes. The optional
`a11y_text` module exposes the same mapping through `a11y_shaped_text.h`.
Fields opt in through `rmgui_field_t.text_options` and borrow selection-rectangle
storage; hint and IME composition use a separate auxiliary workspace.
The 65,534-byte field ceiling remains. Check every layout result: a refused
shaping call leaves the result struct unchanged but invalidates borrowed
workspace content, including previously returned shaped results.
The SHAPING showcase generates its RTL box font in caller storage and
demonstrates fallback, mirroring and a host `fi` ligature adapter.

Paragraph layouts using `rmgui_font_metrics_measure_layout` publish their
caller-owned `rmgui_font_metrics_t` cache in the snapshot. Paragraph painting
shares its 1024 exact pair advances and 256 codepoint-to-glyph tokens with
measurement instead of repeating font-table walks; retained line breaks still
avoid paint-time wrapping. `rmgui_font_draw_with_metrics` and its `_to` form
opt standalone runs into the same cache. Pair lookups probe at most 16 slots
before eviction; tokens are direct mapped. Eviction recomputes exact values,
never changes output or allocates. The context is single-owner through
measurement and painting, must outlive snapshots using it, and must be
reinitialized after reinstalling a font. Font/size changes invalidate cached
values automatically. Layout and metrics structs grow; rebuild consumers
with matching headers.

`gpu/native_gpu.h` rasterizes sealed draw streams with the native float GPU
renderer and fixed create-time capacities, including image/layer pool extents.
Pass frame dimensions and optional damage through the prepare descriptor.
The host owns its sokol_gfx implementation, setup/shutdown, passes and commits;
call native APIs on that host's graphics thread and release before shutdown.
Create, prepare and cancel outside
passes; consume once inside a host RGBA8, no-depth, single-sample pass.
Keep the stream and its borrowed sources alive and immutable until consume
or cancel, commit before preparing again after uploads or offscreen draws,
and reapply the host's pipeline, bindings, uniforms, viewport and scissor
after consume. A failed prepare submits no consuming draw prefix and leaves
committed counters unchanged. Destination-snapshot streams require a borrowed
same-extent RGBA8 image/view or an explicit transparent initial state; they
prepare an offscreen root and replace damaged host pixels at consume. CPU-visible
captures require the host's synchronizing readback callback; an explicit
framebuffer-identity table opts individual captures into GPU-only output.
Native layer shadows and glows support only uniform corner radii.
Asymmetric radii are explicitly refused through the native renderer's
existing fallback contract; CPU rendering fully supports them.

`gpu/gpu_sokol.h` composites into a host-owned sokol_gfx render pass; it is a
compositor, not a GPU rasterizer. Painters still rasterize on the CPU into an
`rmgui_fb_t`; the backend uploads dirty rectangles of that framebuffer into a
retained GPU image and draws it, and any host-supplied texture view (for
example a premultiplied RGBA8 atlas rendered earlier in the frame), inside the
host's pass. The host owns its one sokol_gfx implementation, backend macro,
`sg_setup`/`sg_shutdown`, devices, contexts, swapchains, passes and `sg_commit`;
the library only references `sg_*` symbols (it never defines
them, never calls `sg_setup`, `sg_begin_pass`, `sg_end_pass` or `sg_commit`,
and reads nothing back), so a link that pulls the backend needs the host's
one sokol_gfx implementation, built from the pin recorded in `rmgui.target`.
Uploads run outside a pass, drawing runs between `rmgui_gpu_begin` and
`rmgui_gpu_end` inside one, and the host reapplies its own pipeline,
bindings, uniforms, viewport and scissor afterwards. Shaders are generated
from one source (`gpu/gpu_sokol.glsl`) by `tools/sokol-shaders.sh` into a
glsl430+300es variant (default) and a glsl410+300es variant (macos-arm64
default). Both also carry HLSL5/D3D11 and Metal macOS source payloads;
the host's sokol backend compiles them at runtime. Admission requires a
generated descriptor for the runtime backend and the required format capabilities.
GPU output matches the CPU composite within 1 LSB, not bit-exactly, so the
pixel-exact gates cover only the CPU path. Verified on software GL 4.5 core,
GLES 3.2 and WebGL2 (llvmpipe, SwiftShader). The native path's `gpu_bench` has
also run on hardware GLES 3.2: Intel UHD P630 (Mesa iris, TestLab) passes all
scenes, and AMD Radeon RX 7800 XT (Mesa radeonsi 26.1.8) passes all but an
intermittent single opaque-black pixel in the retained-damage cases, where
tiny opaque fills overlap inside one draw. That pixel differs between two
renders of the same frame in one process, and did not occur with
`AMD_DEBUG=nodcc` (0 of 60 runs against 9 of 60), which points at the
driver's colour compression rather than retained-damage logic. GL 4.1 has not
been run.

Native D3D11/Metal rendering and runtime shader compilation have not been
executed. Projection Y follows sokol's +Y-up clip space independently of
framebuffer/texture origin; borrowed textures retain the explicit `v_up`
storage-row contract. Native gates link a Windows PE image without executing
it and compile Metal objects only; Metal linking needs Darwin compiler-rt,
which the gate's toolchain does not provide.

`gpu/gpu_mesh.h` draws loaded fixed or large mesh models in the same host-owned
pass contract, outside the umbrella header. Create once per immutable model
outside a pass, then begin/draw/end inside a pass; model and instance storage remain
caller-owned. The host must provide a depth attachment and reapply its render
state afterwards. Cel lighting uses the CPU style's linear bands. An sRGB
attachment provides linear-light blending; RGBA8 encodes shader output before
fixed-function blending, so translucent overlaps differ from the CPU oracle.
GPU antialiasing follows the host attachment sample count, not the CPU style's
supersample field. Inverted-hull outlines expand the silhouette in device
pixels; they do not reproduce CPU screen-space internal depth/material edges.
The optional ABI 5 radial emerald style remains available independently of
the globe. `tools/sokol-shaders.sh` regenerates and `--check` verifies
all compositor, mesh and cloud headers with the same pinned compiler/language set.

`gpu/gpu_cloud_orb.h` remains an exported ABI 5 texture-free volume renderer;
the showcase start button does not use it. Its continuous motion has 2 s
acceleration and 0.5 s deceleration. Its 128-byte
params hold eight aligned vec4 values, with linear palette RGB and model-local
orthonormal camera axes. The host creates/destroys outside passes and draws
inside begin/end, after opaque content and before a transparent shell. Output
is straight linear RGBA; use an sRGB attachment or a linear intermediate and
perform output transfer once after compositing. No CPU cloud oracle exists.
`make check-gpu-cloud-orb`, `-gles3`, and `-webgl2` exercise the shader;
the matching `check-gpu-mesh` targets compare cel rendering with the CPU oracle.

## Accessibility data

`<rmgui/a11y.h>` provides plain, deterministic accessibility data for a host
bridge to AT-SPI, UIA, NSAccessibility or another platform. It makes no OS
calls and allocates no memory. Metadata carries roles, borrowed UTF-8 names,
descriptions/value text, integer numeric ranges, states, orientation, set
position, live-region politeness and borrowed node-ID relations.

Opt a layout into semantic publication by supplying two disjoint
`a11y_records` banks in `rmgui_layout_storage_t`, each with `node_capacity`
records. Existing storage without these banks remains valid; attachment
refuses until both are supplied. `rmgui_layout_set_a11y` attaches a borrowed
source record or detaches with NULL. Arrange copies it transactionally into
the snapshot; source records may be rewritten immediately before calling
the setter, but strings and relation arrays must outlive snapshots using
them. Metadata-only changes do not invalidate measurements or pixel damage.
Arrange after layout focus changes before reading semantic focus.

`rmgui_a11y_walk` visits annotated visible nodes in paint/reading order,
flattening unannotated containers; parent IDs and ordered visits define
children and siblings. Hidden/unarranged nodes and semantic HIDDEN subtrees
are excluded. Rectangles are clipped device coordinates; the host adds its
screen-origin transform. Focus and hit queries use that same snapshot.
Element builders derive supported states/values from public element state.
`rmgui_a11y_perform` dispatches host actions through caller bindings and
public element operations, or reports unsupported. Refresh element records
and layout after mutation. Text-range/line helpers expose UTF-8 byte offsets,
not UTF-16 indices, from a current field layout, including offscreen rows.
The host owns platform registration, announcements and event delivery.

## The fastest way in

* `rmgui/rmgui.h` — one header declaring the whole surface; the comments
  in each module header state its contracts.
* `build/native/rmgui-showcase --page N --receipt` — the showcase's CLI
  host is a queryable behavior oracle, one page per run: the receipt
  lists every page as a `PAGE` index line and reports page N in detail
  (its specimen's geometry, state set and painted samples, the live
  element's state, text flow and hotspots). `--exhibits` names every
  public identifier the run demonstrated. `make showcase-native` builds
  it; its faces are linked in, so it runs from any directory.
* `make showcase-web` — the same showcase as a static page
  (`build/showcase-web/`). `index.html` presents the CPU-painted sheet with
  Canvas 2D; `gpu.html` runs the same core and browser host with WebGL2.
  The GPU host records the UI into bounded draw streams and rasterizes them
  through `gpu/native_gpu.h`, including text through a persistent R8 glyph atlas.
  Desktop Environment's five meshes, including the textured Earth globe, render into GPU textures composited
  at their recorded insertion positions. Both pages expose all pages and Settings.
  Startup failure or context loss visibly selects the Canvas 2D fallback;
  recording/rendering failures remain visible without silently changing renderer.
  Diagnostic alerts remain visible and announced but do not intercept pointer
  input, so Settings and renderer recovery controls stay reachable.
  Native storage is fixed between viewport/source-extent changes. Resizing or
  selecting a larger source atlas recreates that storage; first-use glyph/font,
  skin and model caches retain their existing bounded allocation contracts.
  Normal native preparation and consumption allocate nothing. Test-only
  inspection builds command-class coverage receipts; production skips that work.
  The browser gate captures insertion underlays from the independent CPU host,
  not from CPU painting inside the GPU host. Mesh colour/interior/silhouette,
  badge/window occlusion and bounded globe insertion checks remain enforced.

The showcase's BUTTON / SHAPES view has rounded, elliptical, hexagonal and concave
star BUTTON nodes. Its hit maps query the layout kernel; `shape hits` /
`rect hits` switches their borrowed masks on and off without changing the
painted silhouettes. Counters record completed clicks, while transparent
corner presses and captured releases outside a shape do not activate.
`Disable shapes` demonstrates disabled faces and input refusal.

BACKDROPS / TEXTURES pairs live zellige cell, grout and palette choices
with shaped zellige and hatch swatches. Glass's premultiplied translucency
shows the gradient beneath it. EFFECTS / RELIEF lights embossed/debossed
hexagons and concave stars; BUTTON / RELIEF presents labelled Apply plates.
Both relief views expose compass, relief and depth controls; Turn cycles all
eight light directions. Tiles and panel stages are cached until their
parameters or scale change; these topics are idle at rest.
The CLI's `PATTERNS` receipt exposes the tile period, render counts and
panel/plate pixel samples. Smaller sheets wrap the swatches and scroll.

## Docking

`<rmgui/dock.h>` provides a retained tree in caller-supplied node, tab-ID
and aspect-lock arrays. The host chooses the window and node capacities.
The library owns each ID's unique docked-tab or floating-group membership,
active tab, split ratio, floating frame, stacking order and optional
content aspect lock. The host owns content, labels, eligibility,
persistence, and any native OS windows. Arrangement gives every group one
header, its strip: `title_height` tall for a single window (paint it as
that window's title bar), `tab_height` tall for several (paint only the
tab strip; a single window's `tab` is a zero rectangle). The rest is
`content`, allocated before chrome. Frame move/resize gestures can use
`rmgui_window_frame_drag` and pass its result to `rmgui_dock_float_frame`.
`rmgui_dock_aspect` locks an ID's content to a width:height ratio (0:0
unlocks); `rmgui_dock_content_fit` fits that lock inside the client the
host is left with after its own chrome and clipping, as the largest whole
multiple of the reduced ratio, centred — never stretched, and 0x0 when not
even one ratio step fits; an unlocked ID gets the client unchanged.

On the showcase's DOCKING page a single panel shows only its WINDOW title
and several panels share one TAB strip. Click a tab to select it; dragging
a tab never docks, and Ctrl only arms a tab that is already active. Hold
Ctrl and drag the active tab to move that panel alone, or a title or the
empty part of a tab strip to move the whole group with its order and
active tab: onto a title or strip to merge, onto a content edge to split,
or outside the groups to float. Keep Ctrl held until release; releasing
it early cancels the dock gesture. A floating group's header moves its
frame without Ctrl; its resize corner resizes even with Ctrl. Editor's
content keeps 3:4 and Inspector's 1:1 through every move and resize.
Escape cancels a held gesture, Delete removes the current panel, and
right-click restores closed panels.

```c
#include <rmgui/dock.h>

int example(void)
{
    rmgui_dock_t dock;
    rmgui_dock_node_t nodes[3];
    uint64_t ids[3 * 2];
    rmgui_dock_aspect_t aspects[2];
    rmgui_dock_window_t panel;
    rmgui_dock_node_t group;
    rmgui_dock_preview_t preview;
    rmgui_rect_t client;
    if (rmgui_dock_init(&dock, nodes, 3, ids, 6, aspects, 2) != 0)
        return -1;
    if (rmgui_dock_add(&dock, 101, 0, RMGUI_DOCK_TAB, 0,
                       (rmgui_rect_t){0}) != 0 ||
        rmgui_dock_add(&dock, 102, 101, RMGUI_DOCK_RIGHT, 0,
                       (rmgui_rect_t){0}) != 0 ||
        rmgui_dock_aspect(&dock, 101, 4, 3) != 0 ||
        rmgui_dock_arrange(&dock, (rmgui_rect_t){0, 0, 800, 500},
                           24, 28, 6, (rmgui_size_t){80, 60}) != 0 ||
        rmgui_dock_window(&dock, 101, &panel) != 0 ||
        rmgui_dock_node(&dock, panel.group, &group) != 0 ||
        rmgui_dock_drag_begin_group(&dock, 102) != 0)
        return -1;
    /* 101 is alone, so its strip is its title: merge 102's group there. */
    if (rmgui_dock_drag_hover(&dock, group.strip.x + group.strip.w/2,
                              group.strip.y + group.strip.h/2, &preview) != 0) {
        rmgui_dock_drag_cancel(&dock);
        return -1;
    }
    rmgui_dock_drag_cancel(&dock); /* or check rmgui_dock_drag_commit */
    /* 101's content at 4:3 inside a 2 px inset of its allocation. */
    client = (rmgui_rect_t){panel.content.x + 2, panel.content.y,
                            panel.content.w - 4, panel.content.h - 2};
    return rmgui_dock_content_fit(&dock, 101, client, &client);
}
```

Pass nonzero stable IDs. Splits accept a target ID in a docked group;
TAB merges into the target's group, FLOAT detaches to a positive frame.
`rmgui_dock_move_group` and `rmgui_dock_drag_begin_group` move the entire
group holding an ID with its member order and active tab; a group dropped
on its own strip is unchanged and cannot split against itself.
Drag hover only describes a destination; commit refuses a target made
stale by intervening model mutation. An empty dock root offers TAB on
its unoccupied viewport so floating windows can redock. Outside drops
produce visible viewport-clamped frames with source-derived sizes. Cancel
does not change membership, order, ratio or frame. Invalid IDs, capacity,
placement or geometry return `-1` without changing the model. Removing a
final tab collapses its group and parent split; the root may be empty.

### Capacity

Storage belongs to the host; painters and element kernels do not allocate it.
Docking borrows nodes, per-node tab IDs and per-window aspect records. Tabs
borrow identities, saved-focus entries and disabled bytes; choice groups
borrow selection bytes. Window catalogs borrow declarations and output arrays
for windows, taskbar cells/labels/separators and tray cells. Their capacities
are explicit, and exhaustion refuses without changing published state.
List rows and dropdowns retain only indexed state, not collection data; their
counts, like tab and choice counts, fit the input result's int index.
Flame charts walk the supplied frame array without a fixed depth bound;
parents use int32_t. Axis ticks stream without a scratch array.

Backdrop palettes borrow stop arrays; particle emitters borrow color arrays
and use caller-owned particle slots. Patterns render into caller surfaces.
Layer surfaces use caller-chosen dimensions and an explicit device-pixel blur
allowance; sampling coordinates must fit unsigned 32-bit Q16. Skin declarations
borrow sheet names; asset decoding writes names and entries into caller arenas.
Mesh models and poses use caller-owned, max_align_t-aligned contiguous arenas
sized by the measure and instance-size queries; loading and initialization
receive explicit byte capacities. Mesh input budgets are caller supplied; zero
budgets select the corresponding integer representation ceilings. CPU mesh
scratch is sized for the model and target dimensions.

## Running the showcase

The top bar groups pages by purpose, independently of their implementation:

* **ELEMENTS:** BUTTON, DROPDOWN, SLIDER, CHOICE, TEXT_FIELD, TAB, WINDOW,
  CONTEXT_MENU, CHARTS, DOCKING, IMAGES, SCROLL, OVERLAY, PROGRESS, SKINS.
* **LIBRARY:** KERNEL, DRAW, TEXT, LAYOUT, MOTION, EFFECTS, BACKDROPS, ABOUT,
  Desktop Environment, INPUT, Image formats, Layout storage / damage,
  Style config, Accessibility, Motion tracks, Widgets, SHAPING, Models, Controls.

Related demonstrations share page-local view controls:

| Page | Views, in selector order |
|---|---|
| BUTTON | STYLE, SHAPES, IMAGE, RELIEF |
| DRAW | BASICS, GRADIENTS, STROKES, SKIN FILLS, PATHS |
| TEXT | METRICS, DOCUMENT |
| EFFECTS | PARTICLES, RELIEF, TARGET |
| BACKDROPS | SCENES, TEXTURES |

Only the selected topic is mounted. Switching views releases its transient
input and resources; resizing preserves the view, while entering another
top-level page starts that page's default view. BUTTON retains its live
Submit control in every view. Narrow sheets scroll topic content and reveal
top-level pages through the strip arrows.

CLI `--receipt` lists global page indices. `--click page-view:N` selects the
zero-based local view through the same input path as the browser and window:
`build/native/rmgui-showcase --page 0 --click page-view:1 --receipt`.

ABOUT opens with a clickable guide to the laboratories, including
INPUT, Image formats, Layout storage / damage, Style config, Accessibility
and Motion tracks. DRAW > PATHS contains the curve handles, stroke and
winding controls, conic gradients, independent rounded corners, borders
and filtered image fills. MOTION and Motion tracks expose rounded
shadow, glow and drag demonstrations.

Image formats displays caller-decoded SVG RGBA pixels by default. Its
`SVG vector on / off` control (`svg-target`) enables direct geometry painting
for CPU and RECORD targets; the native GPU refuses those path commands.
SVG document, strict/permissive parsing, size and diagnostic controls remain
available with direct vector painting off.

For a screenshot, `--sheet` writes **raw RGBA8**, not PPM; the suffix does
not select a format. Match ImageMagick's dimensions to the device-pixel
`--size` (double both dimensions for the same logical viewport at 200%):

```sh
build/native/rmgui-showcase --size 1280x800 --page 24 --sheet input.rgba
magick -size 1280x800 -depth 8 rgba:input.rgba input.png
build/native/rmgui-showcase --size 2560x1600 --scale 200 --page 24 --sheet input-200.rgba
magick -size 2560x1600 -depth 8 rgba:input-200.rgba input-200.png
```

Script `--click`, `--drag`, `--press` and `--advance` before `--sheet` to
capture the resulting interaction state. Use `--receipt` to discover
control hotspot names and `--help` for the complete CLI contract.

Modified character shortcuts use `rmgui_showcase_character(codepoint, mods)`,
not text insertion. CLI `--key alt+f` opens Controls' File menu without first
focusing it; Alt+E and Alt+V select the other menus. Native window hosts and
both browser presenters forward the same character-key events (Option is
Alt on macOS). Named `--key` navigation and UTF-8 `--text` retain their
separate contracts. Browser exports derive from the showcase header.

Desktop Environment is a desktop with draggable Volume, Notifications, Bug report and
Settings windows. Its globe, volume, bell, bug and gear use the CPU mesh
painter on the CPU host and the GPU mesh renderer on the GPU host;
hover or keyboard focus animates the globe, bell, bug and gear. Choose a 48/56/64 px
taskbar height. The globe is 1.5 times that height, protrudes
above the band, and remains above overlapping windows; its circular hit area
includes the protrusion. Other icons begin to its right. Taskbar icons raise,
minimize or restore their windows; the globe reopens closed windows.
Click the count inside Notifications to dismiss one; the −/+ controls adjust
its 0–99 count.

Settings > INTERFACE pairs Colour scheme with Skin (`none`, `bevel-classic`,
`flat-hairline`, `pixel-retro`, `experience`, `lion`); the scripted host also
accepts `--skin NAME`. Skins supply structurally distinct neutral,
scheme-tinted artwork; Experience's close/progress identities and Lion's
traffic-light captions retain their semantic colours, except that the
captions of an INACTIVE window are Lion's plain light gray (the DISABLED
face; hover and press still shade it).
Changing a scheme retains the skin; changing a skin retains edited colours
and layout metrics. RESET restores the loaded style with skin `none`.
Every Settings tab lists its rows in titled sections painted by
`rmgui_section_paint`: a schema tab groups Metrics, Colours and Motion, each
a two-column grid whose label column fits its widest name, and section
titles follow `window.title-alignment`. Each section face carries a faint
one-ink `rmgui_pattern_zellige` over its whole background, its title painted
over it by `rmgui_section_paint_title`. A backdrop over a box belongs to the
box's background, not its content box: `rmgui_paint_box_ground` gives that
background as a nine-slice shape (up to the border on every side, inside
rounded corners, clear of the border art) and `rmgui_backdrop_tile_nine` lays
a tile through it. SCROLLBAR's `grip-length`,
`grip-gap` and `grip` rows are disabled while `grip-count` is 0.
On WINDOW and Desktop Environment, the LEGACY arrangement follows an Experience or Lion
skin's caption arrangement; an explicit non-LEGACY demo selector overrides
that pairing without changing the exported layout declaration.
Export includes skin declarations; importing built-in sheet names regenerates
and binds their artwork. Other sheet names remain declared but unbound until
their owner registers them.

Skin KDL also accepts `tint ramp LOW_ROLE HIGH_ROLE`. Black artwork samples
select the low scheme role and white samples select the high role; intermediate
source luminance interpolates straight RGBA, then multiplies source alpha.
In C, `RMGUI_SKIN_TINT_ROLE_RAMP` stores the low role in `tint.r` and the high
role in `tint_role`, with `tint.g = tint.b = 0` and `tint.a = 255`. This adds
no fields to `rmgui_skin_t`; existing tint kinds retain their multiply behavior.

`tint bevel EDGE_A FACE EDGE_B` adds a face stop at source luminance 128.
The two edge roles are ordered by active-scheme luminance, so white artwork
always selects the lighter edge even when a light scheme reverses TEXT and
BACKGROUND. In C, use `RMGUI_SKIN_TINT_ROLE_BEVEL`, `tint.r = EDGE_A`,
`tint.g = EDGE_B`, `tint_role = FACE`, `tint.b = 0`, `tint.a = 255`.

Three kinds of host drive the same showcase core (`showcase/`):

* `rmgui-showcase` (`.exe` on Windows) is the scripted test host: it
  opens no window, applies its arguments as an interaction script and
  prints receipts or writes raw RGBA sheets (`--help` lists the script).
  `check-showcase` and every pixel gate compare against it.
* `rmgui-showcase-window` (`.exe` on Windows) opens the showcase in a
  desktop window: `make showcase-x11` builds it for X11
  (`build/native/`, links libX11; Wayland sessions run it through
  XWayland) and `make showcase-win32` for Windows
  (`build/windows-x86_64/`, static, system DLLs only). Run it with no
  arguments, or `--page N` to open page N and `--import PATH` to start
  with a style declaration. The UI scale follows the desktop (Xft.dpi on
  X11, the monitor's DPI on Windows). Settings > INTERFACE import and
  export open the system file picker (kdialog, else zenity, on X11);
  without either tool on X11, export writes the file into the working
  directory and import takes a pasted declaration (Ctrl+V).
* the browser page from `make showcase-web`.

`make check-window` runs the X11 window under Xvfb (display `:57`)
against the scripted host: pixels of every page, input, clipboard, idle
CPU, animation timing, resize and the file dialogs through stub tools.
It needs `/usr/bin/Xvfb` and runs locally only, not in CI.

## Gates (each script's header comment states its full contract)

| Gate | Proves |
| --- | --- |
| `make check-native` | consumer contract, headers self-contained, symbol namespace, kernel, faces, conformance pixels, effects digests |
| `make check-modules` | the module registry against the code: declared dependencies cover every cross-module reference, are acyclic, subsets build and run, a base-only program links no other module (also run by `check-native`) |
| `make check-native-san` | the consumer and effects under ASan+UBSan, fatal |
| `make check-wasm` / `check-wasm-eh` | the same archive through emcc on both longjmp lowerings |
| `make check-lib` | all six archives, then the installed header set and the symbol namespace of native, wasm and wasm-eh |
| `make check-showcase` | receipts, live states, scripted interactions, exhibit completeness: every public symbol demonstrated or red; its PASS line reports the page, interaction and surface counts |
| `make windows-x86_64` | MinGW archive; headers + consumer links (PE images linked, not executed) |
| `make macos-arm64` | osxcross archive (aarch64-apple-darwin27, MacOSX27.0 SDK); headers + consumer links (ad-hoc signed Mach-O arm64 images linked, not executed) |
| `make check-gpu-sokol` / `check-gpu-sokol-gles3` / `check-gpu-sokol-webgl2` | the GPU compositor as a headless sokol host: exact fixtures, error codes, pass/state handoff, retained UI pages within 1 LSB of the CPU composite (WebGL2 needs chromium and emcc) |
| `make check-gpu-sokol-native` | both shader variants with real sokol implementations: strict C11 compositor objects, D3D11 linked PE images (not executed), Metal compile-only (needs MinGW and osxcross) |
| `make check-gpu-showcase` / `check-gpu-web` | both browser renderers' API and host-feature wiring, all-page differential pixels and receipts, Desktop Environment occlusion, idle pacing and WebGL2 fallback (SwiftShader WebGL2; needs chromium and emcc) |
| `make check-gpu-bench` | EGL surfaceless CPU raster/upload and native GPU timings, counters, fingerprints and CPU parity checks for 102 scenes; the final seven `guibench/` scenes cover 400/4000 fractional opacity layers, 24/96 shadowed gradient cards, 24 overlapping shadowed text layers, four 4096-sample line series and 200 prepared image cells at 1280x800, 1x. Animation children use the square-cornered, corner-AA-free form because native rounded coverage and CPU binary rounded corners differ; positions, opacity and fractional offsets are unchanged. Layer/shadow scenes enable bounded native surface retention. Software GL requires `RMGUI_BENCH_ALLOW_SOFTWARE=1` and is not hardware performance evidence. |
| `make check-window` | the X11 showcase window under Xvfb against the scripted host (local only) |

A public symbol added without a showcase demonstration fails
`check-showcase` by construction, except the `rmgui_gpu_*` and `rmgui_native_*`
symbols: optional GPU modules have their own GPU/native gates. A header drifting from the
staged set fails `check-native`.

## Releases

Tagged builds at
<https://git.youssefamahmoud.com/mindfather/rmgui/releases> provide eleven
archives plus `SHA256SUMS`: six static library archives (native,
native-san, wasm, wasm-eh, windows-x86_64, macos-arm64), showcase-src, and four
showcase binary archives (showcase-web, the static page; showcase-linux-x86_64, holding the
desktop window `rmgui-showcase-window` and scripted CLI host
`rmgui-showcase`; showcase-windows-x86_64, holding only the window
`rmgui-showcase-window.exe`; showcase-macos-arm64, holding the CLI host
`rmgui-showcase`, the Cocoa window `rmgui-showcase-window` and the
double-clickable `rmgui-showcase-window.app` bundle). Each binary needs no
other file; the Linux window needs libX11. The browser showcase is also
attached to every packages run.

The `rmgui-<version>-showcase-src-<commit12>.tar.gz` archive contains the showcase
sources and headers, browser hosts, embedded fonts and models, and licenses, but
no library implementation or tests. Extract it beside a matching `rmgui-native`
package and run `sh build.sh ../<extracted-native-package>` from the source
directory. Its native CLI is `build/rmgui-showcase`; `--help` describes page
selection and receipts. The build uses only the installed public headers and
static libraries. `CC`, `CFLAGS` and `LDFLAGS` can select a compatible library
profile; the entry point builds only the native CLI, not the window or web hosts.

Each library archive holds `README.md`, `include/rmgui/*.h`, `librmgui.a`, `libckdl.a`, `licenses/` and `rmgui.target`.
`rmgui.target` records `name`, `version`, `abi`, `compile_flags`, `libraries` and `consumer_link_flags`, plus `sokol_gfx_commit`, `sokol_gfx_sha256` and `sokol_shader` (the sokol_gfx.h the objects were compiled against and the generated shader variant); a consumer links its own sokol_gfx implementation and should check the pin equals its own. `sokol_shader_languages` lists the staged variant's actual comma-separated shader languages (for example `glsl430,glsl300es,hlsl5,metal_macos`), independently of the archive's OS.
Include `<rmgui/rmgui.h>` and verify the pairing at start-up with `rmgui_abi_version() == RMGUI_ABI_VERSION`.

## Building

`make native wasm wasm-eh native-san windows-x86_64 macos-arm64
showcase-native showcase-web showcase-windows showcase-x11 showcase-win32
showcase-macos-arm64 showcase-macos-arm64-window`
— one GNU make, one checkout, pinned toolchains in CI (`showcase-x11` also
needs libX11's headers and pkg-config; `macos-arm64` and both macOS showcase
targets need osxcross's `aarch64-apple-darwin27-*` wrappers on PATH).
`make compile-commands` writes `compile_commands.json` for clangd, with
the staged `build/native/include` the tests and showcase include;
`make docs` renders this README and the public headers' contract comments
to `build/docs/html/` with Doxygen (`tools/doc_comments.awk` presents the
plain comments to it as doc comments).
