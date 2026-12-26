# RMGui skin authoring sources

Use the `native` SDK and `showcase-src` archives from **the same release**.
Verify both against the published SHA256SUMS. After extraction run
`sha256sum -c SHA256SUMS` in each archive root and compare `rmgui.source`
commits. Keep the five files at the top of `skins/` and any one provider
subdirectory. Nothing else in the showcase is required.

Each `<id>/pack.kdl` describes the versioned pack, its input sizes, SHA-256,
origins and chrome policy. File paths are relative to `skins/`, not to the
manifest. Verify the descriptor itself against the archive's SHA256SUMS.
Treat the C sources as trusted build inputs, **not** user-supplied skin data.
No executable code is needed to inspect the KDL.

`forgejo-commit` is the upstream revision in `rmgui.source`. For published
releases use the `v<version>` tag on mirrors whose commit IDs differ.


## Bake one provider

From `skins/`, with `sdk` set to the absolute path of the extracted native SDK:

```sh
id=lion                 # or experience or remix
cc -std=c11 -O2 -DRMGUI_SKIN_AUTHORING -I. -I"$sdk/include/rmgui" -I"$sdk/include" \
   bake.c "$id/artwork.c" -L"$sdk" -lrmgui -lm -o bake
mkdir output
./bake "$id/light.kdl" 100 output "$id/recipes.kdl" >output/sheets.kdl
mkdir custom
./bake "$id/dark.kdl" 137 custom >custom/sheets.kdl
```

Use a fresh directory and publish only on success. Stdout is the sheet
manifest: `schema 3` and one `sheet` row per `<name>.rgba` file, top-down
straight RGBA8, width × 4 bytes per row, no header. Pair those sheets with the
emitted `recipes.kdl`, a schema-4 style with skin declarations. Output files
are derived assets, not source artwork.

* `light.kdl` uses RMGui Aqua for Lion and Aero for Experience and Remix.
  `dark.kdl` uses RMGui Default. These are full scalar snapshots, not two
  hardwired modes. Edit individual `colors` roles (including alpha), references
  or scalar metrics. The styles supply the scalar fallback; the pack's fixed
  chrome metrics describe host arrangement, not style mutations. Frame hits,
  blur, desktop layout, fonts and application assets stay with the host.
* Edit `recipes.kdl` to change a part's state, slice, mapping or tint. Its
  `skins` block lists the sheets and their tiers, then one object per target
  and part: `draw` (mode and patch flags), `size` and `insets` in the first
  sheet's pixels (scaled by tier, or listed per sheet), `tint` with per-state
  `tints`, and one row per state holding an `x y` source position per sheet.
  Schema-3 `skin` rows remain accepted. The
  optional final argument selects those mappings, **not** its scalar snapshot.
  Keep within the original declaration count in the CLI. Missing artwork is
  distinct from transparent artwork. Omit this argument to generate a fresh
  mapping when changing scale, construction rules or inventory. The packaged
  mapping matches 100/150/200; `137` replaces the middle slot with 137, not
  the name `-150`. The native range is 50–400 inclusive. Use the actual tier,
  not its name suffix, when scaling insets.
* `artwork.c` contains original geometry, configuration and pixel construction;
  `skin_art.h` defines the common inventory, palette and materials;
  `skin_source.h` builds and binds the sheets. Edit these and recompile to
  modify the artwork. `./bake --sources <fresh-directory>` regenerates both
  example styles and the nominal declarations. It does not update provenance
  or sign local changes.
* Rebuild for a new resolved role tuple or native scale. Geometry-only style
  changes can reuse the sheets. A literal white multiplier leaves already
  coloured materials intact. Role, ramp and bevel apply to masks at paint
  time. Use the supplied tint rules exactly once; do not recolour the atlas.
  A `dropdown-patch` is a nine-patch whose right inset reserves the chevron
  well. Renaming a sheet does not change its layout.

## In-memory use

Load a baked pack in one bounded call: `rmgui_skin_pack_load` takes the
`recipes.kdl` and manifest bytes plus one named RGBA8 byte string per sheet,
verifies the documents, sizes, tiers and source bounds, and returns an owner
whose style and binding paint like the generator. Authenticate the files
first; the loader checks structure, not provenance. The library exports the
same pack from a built-in without the C artwork through
`rmgui_style_encode_with_assets_kdl`, `rmgui_skin_builtin_sheets` and
`rmgui_skin_pack_encode_sheets_kdl`.

Decode style bytes with `rmgui_style_decode_kdl`; inspect editable fields and
bounds with `rmgui_style_schema_field` and `rmgui_style_value_get`. Decode
recipe bytes with `rmgui_style_decode_with_assets_kdl` into separate caller
storage for declarations and names. Keep the request bounded (the default
byte limit is 262144). Use `rmgui_skin_bind` with verified sheet dimensions
and byte counts. This path needs neither a filesystem nor the C generator.
Use `rmgui_style_resolve_with_skins` and `rmgui_skin_paint` or the corresponding
widget painters for normal state precedence, clipping and scalar fallback.

To generate directly in memory, compile the same artwork and include
`skin_source.h` with `RMGUI_SKIN_AUTHORING`. `sk_source_create(&style, scale,
error, capacity)` returns an independent `sk_source_t *` or NULL. Inspect
`source->set`, `source->sheets` and `source->binding`. Optional
`sk_source_bind(source, &recipes, error, capacity)` binds edited mappings
without regenerating pixels. It borrows declarations and names on success,
leaves the original `set` intact and rejects bad bounds or mismatched tiers
without replacing the binding. Prepare a new candidate before activating it;
retire styles, recorded commands, native borrows and sprite caches before
rebinding or calling `sk_source_destroy`. No global registration is needed.

## Rights

Copyright and redistribution conditions for **all** shared inputs, each
provider's declarations, example palettes and procedural artwork are in
`LICENSE` (BSD-3-Clause). Retain that notice, conditions and disclaimer with
source redistributions; reproduce them in the documentation or other materials
with binary redistributions. The artwork is constructed by RMGui contributors,
not extracted from operating systems or client packages. No third-party image,
font or application asset is an input. If redistributing a linked tool or the
SDK, also retain the applicable notices from its `licenses/` directory.
