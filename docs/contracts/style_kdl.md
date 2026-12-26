# style_kdl.h contracts

Optional KDL frontend for caller-owned style and palette data.

The native reader accepts UTF-8 KDL v2. Decode does not allocate heap storage.
The byte budget applies to the entire input, including comments. Nodes may
nest to five levels, including in slashdash comments. Ignored items must
still have valid KDL syntax, but do not participate in the RMGui schema.
Within the schema, numeric fields accept only in-range integral values
(including decimal and exponent forms that represent exact integers).
Parse diagnostics report the one-based line and Unicode character column.

## `rmgui_style_decode_kdl`

Decode schema-2/3/4 KDL, preserving authored references. max_bytes is the
caller's input-byte budget; zero selects RMGUI_STYLE_DEFAULT_MAX_BYTES.
Success returns 0. Failure returns -1, leaves out untouched, and writes an
optional bounded diagnostic. text and out must be non-NULL.

## `rmgui_style_encode_kdl`

Encode canonical schema-3 KDL. Return required bytes excluding NUL, writing
a truncated NUL-terminated prefix when out and out_cap permit. Invalid
snapshots return 0 and empty the supplied buffer.

## `rmgui_style_roundtrip_check`

Decode with the same byte-budget convention and compare semantic values,
reference identities and scheme against expected; 0 on equality, otherwise
-1 with an optional bounded diagnostic.

## `rmgui_style_palette_decode_kdl`

Decode a schema-3 Base16 palette. All sixteen slots are required. The byte
budget and transactional failure conventions match style decoding.

## `rmgui_style_palette_encode_kdl`

Encode canonical schema-3 palette KDL with snprintf-shaped output. Invalid
palettes return 0 and empty the supplied buffer.

## `rmgui_style_decode_with_ext_kdl`

Decode builtin fields and registered extension classes. Extension syntax is
class "name" { property value; state hover { property value; } }.
scratch must be initialized with disjoint caller storage large enough for
ext's registered records; its contents may change on failure. out and ext
remain unchanged on every failure. Input must not alias mutable storage.
Extension identifiers and enum names are matched against borrowed registered
descriptors without a frontend-imposed name-length limit.
max_bytes follows the same convention as rmgui_style_decode_kdl.

## `rmgui_style_encode_with_ext_kdl`

Encode builtin fields followed by extension bases and authored state
overlays. The same snprintf-shaped output/refusal convention applies.
