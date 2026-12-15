# skin_pack.h contracts

A skin pack is data only: a schema-3 style document with skin declarations
(the recipes), a sheet manifest, and one byte string per manifest row holding
that sheet as tightly packed top-down straight RGBA8. The manifest is
`schema 3` followed by one row per sheet:

```kdl
schema 3
sheet "lion" tier=100 width=1024 height=812 bytes=3325952
```

Export a built-in with rmgui_style_encode_with_assets_kdl (its snapshot and
rmgui_skin_builtin_declarations), rmgui_skin_builtin_sheets and
rmgui_skin_pack_encode_sheets_kdl; the loaded pack then paints exactly like
the owner at every scale. Hash or otherwise authenticate the bytes before
loading: the loader verifies structure and bounds, not provenance.

## `rmgui_skin_pack_t`

Immutable owner of a loaded pack's style snapshot, declarations, bound table
and sheet rows, in one allocation sized to the documents. Sheet pixels stay
borrowed. Independent loads are reentrant; sharing read-only borrows requires
externally synchronized destruction.

## `rmgui_skin_pack_bytes_t`

One sheet's pixels for the manifest row of the same name; size is its length
in bytes.

## `rmgui_skin_pack_encode_sheets_kdl`

Canonical manifest for rows with unique valid names, tiers and sizes (see
rmgui_skin_sheet_t), at most RMGUI_SKIN_MAX_SHEETS of them; pixels are
ignored. Return required bytes excluding NUL, or 0 for invalid rows or a
document over RMGUI_STYLE_DEFAULT_MAX_BYTES. A supplied buffer receives a
NUL-terminated prefix, empty on refusal.

## `rmgui_skin_pack_load`

Verify a whole pack and return its owner, or NULL. Each document must fit
max_bytes (0 selects RMGUI_STYLE_DEFAULT_MAX_BYTES); the recipes decode as
rmgui_style_decode_with_assets_kdl without a palette. The manifest requires
`schema 3`, unique names, tiers in 50..400, sizes in 1..4096 and an exact
byte count per row, at most RMGUI_SKIN_MAX_SHEETS rows and no other nodes,
properties or children. byte_count must equal the row count, each row
takes exactly one byte string of its name and exact size, every declaration
names a manifest sheet of its own tier, and every source lies within its
sheet. Refusal frees everything and leaves the inputs untouched, optionally
writing a NUL-terminated diagnostic, prefixed `recipes: ` or `sheets: ` for
the documents, to error when error_cap is nonzero. Texts are read only
during the call; byte strings are borrowed read-only and must stay alive and
unchanged until destruction. Work is linear in the document sizes, plus
declarations × rows name comparisons. Allocates once; no I/O.

## `rmgui_skin_pack_style`

Borrow the decoded snapshot until destruction; NULL pack gives NULL. Resolve
with it to paint as the pack was generated.

## `rmgui_skin_pack_declarations`

Borrow the sorted declarations until destruction; NULL pack gives NULL.

## `rmgui_skin_pack_binding`

Borrow the bound table for rmgui_style_resolve_with_skins until
destruction; NULL pack gives NULL.

## `rmgui_skin_pack_sheets`

Write min(count, capacity) manifest rows, with their borrowed pixels, to out
(NULL writes none) and return the count, 0 for NULL. Rows re-encode to the
canonical manifest. No allocation or copying.

## `rmgui_skin_pack_destroy`

Release a pack; NULL is harmless. Before destruction retire all resolved
styles, RECORD streams by submit/discard, and native source borrows by
consume/cancel, then clear sprite caches borrowing its sheets. The caller's
byte strings may be released afterwards.
