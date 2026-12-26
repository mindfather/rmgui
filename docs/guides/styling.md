# Style, skins and paint recipes

| Module | Includes |
| --- | --- |
| `style` | Plain snapshots, schema access, extension classes, schemes and palette data. No codec. |
| `style_kdl` | Native KDL v2 reader and canonical writer. No heap allocation. |
| `style_json` | Allocation-free strict RFC 8259 front end over the same schema. |

| Attribute | Rule |
| --- | --- |
| Address | Use section/leaf pairs or `section.leaf`. Walks visit each row once; the extension walk also visits registered properties and overlays. |
| Value | Typed reads and writes preserve token references. Unknown, incompatible or out-of-range values refuse; they are not clamped. |
| Decode | Caller sets a byte budget (`0` uses `RMGUI_STYLE_DEFAULT_MAX_BYTES`) and diagnostic storage. Refusal leaves outputs unchanged. |

Style JSON is an object with `"schema":3`, optional `"scheme":"nord"`,
`"spacing":{...}`, `"font-size-delta":{...}`, `"colors":{...}`,
`"templates":{"button":{...},...}` and `"desktop":{...}`. Leaves use the
schema's dashed names: integers, `[red,green,blue,alpha]` byte arrays,
text-style/spring names, or token strings such as `"$spacing.md"` and
`"$colors.accent"`. Omitted fields inherit the builtin snapshot; unknown or
duplicate keys, malformed UTF-8/Unicode, trailing input and invalid values
are errors with line/column diagnostics. KDL writes schema 3, or schema 4
when the document carries skin declarations, and accepts schema-2 input.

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
Extension decoding takes a disjoint caller-owned scratch registry so
invalid input or exhausted capacity leaves the original registry unchanged.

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
its exposed recipe and from an exported skin pack, each with a
differing-pixel readout.

### Editing a built-in skin

The `showcase-src` release archive carries independent authoring sources
under `skins/`. Extract its five shared files and just `remix/`,
`experience/` or `lion/`. `pack.kdl` identifies the inputs, version, hashes
and chrome metrics. `recipes.kdl` is ordinary style-with-assets KDL;
`light.kdl` and `dark.kdl` are editable styles. The original artwork is
procedural. Follow `skins/README.md` to compile that provider's `artwork.c`
and the shared baker against the matching native package. Neither a source
checkout nor the showcase is needed. Regenerate sheets after role or scale
changes; do not multiply already-coloured pixels by the accent again.
See `skins/LICENSE` for redistribution terms.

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
Use role references to apply edited role data rather than Base16 slots.

![Accent and background swatches from an edited Nord palette](images/palette.png)

```c
static int authored_palette(rmgui_style_snapshot_t *sheet)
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

### Skin declarations in KDL

A schema-4 `skins` block lists each sheet once, then one object per target
holding one object per part. A part states its drawing once and gives one row
per state, with one `x y` source position per sheet:

```kdl
skins {
    sheets {
        lion tier=100
        lion-150 tier=150
        lion-200 tier=200
    }

    button {
        face {
            draw nine-patch
            size 48 24
            insets 4
            tint ramp border background
            tints {
                focused  ramp focus background
            }

            //        100%   150%   200%
            normal    0 0    0 0    0 0
            hover     49 0   73 0   97 0
            focused   147 0  219 0  291 0
        }
    }
}
```

| Part line | Meaning |
| --- | --- |
| `draw` | `nine-patch`, `tile` or `dropdown-patch`, then any of `tile-edges`, `tile-center`, `skip-center`. Required. |
| `size` | `W H` in the first sheet's pixels, scaled to each other sheet by tier with halves rounded up, or one `W H` per sheet. Required. |
| `insets` | 1 or 4 values (left, top, right, bottom) scaled the same way, or 4 per sheet. Omitted means none; `tile` takes none. |
| `tint` | Every state's tint: `none`, a role, `ramp LOW HIGH`, `bevel EDGE FACE EDGE` or `R G B A`. Omitted means `none`. |
| `tints` | One `STATE TINT` line per state whose tint differs. |
| `sheets` | The part's sheets, by name, before its rows. Omitted means every sheet in block order. |
| state row | `normal`, `hover`, `pressed`, `focused`, `disabled`, `selected`, `default`, `inactive` or `STATE+inactive`, then one `x y` per sheet. |

A part may appear more than once when some of its states use other sheets,
sizes, insets or drawing. The writer keeps any declaration this layout cannot
hold as a schema-3 `skin` row in the same block. Schema-3 documents, made of
`skin` rows only, still decode.

### Shipping a skin as data

`<rmgui/skin_pack.h>` moves a skin between programs as data: the recipes
document, a sheet manifest and one raw RGBA8 byte string per sheet. Export a
built-in owner created at the target scale with
`rmgui_style_encode_with_assets_kdl` (its snapshot and declarations),
`rmgui_skin_builtin_sheets` and `rmgui_skin_pack_encode_sheets_kdl`; the
baker prints the same manifest. Authenticate the files, then
`rmgui_skin_pack_load` verifies the documents, sheet sizes, tiers and source
bounds in one allocation and returns a style and binding that paint exactly
like the built-in, on native and wasm alike. No artwork code runs.

### Rounded window openings

A window style's `opening-radius` (0 to 64 px) rounds the four corners of
the content opening. A skin carries it like any other window row.
`rmgui_window_frame_arrange` clamps it to half the content's smaller side in
`opening_radius`, and `rmgui_window_frame_paint` bends the frame's own inner
edge around it. The side and bottom bands sweep around each bottom corner out
to the frame's corner, and the title bar fills the top corners. Strokes and
bevels follow the curve without new artwork.

Round the content itself in one of two ways:

- Paint it square, then call `rmgui_window_frame_paint_opening` (or
  `rmgui_window_frame_draw_opening`), which lays the frame's corners over it.
- Composite it through `rmgui_fb_composite_to` with the content rect as the
  rounded mask and `opening_radius` as its radius. Translucent frames need
  this, because content painted under them shows through their corners.

For corners concentric with the art, choose the face's corner radius minus
the border width. Effects drawn behind a window, such as blur or glass, round
their inner edge at `opening_radius` too.

### Caption control alignment

A window style's `title-button-alignment` places the caption controls. At 0,
the default, the controls' top is level with the title text's line. At 1, the
band of the style's tallest control is centred in the title bar, and the
controls sit as far in from the bar's control-side edge as from its top, plus
`title-button-margin-right`. Set that margin to 0 for equal gaps. Every window
of the style shares the band, whichever controls it shows, and the title stops
short of the moved controls. A band taller than the bar sits at its top edge.
