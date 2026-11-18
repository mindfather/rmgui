# style_json.h contracts

Allocation-free schema-3 JSON style and Base16 palette codecs.

## `rmgui_style_decode_json`

Strict RFC 8259 input, with schema:3 required. Omitted declarations use the
builtin. max_bytes=0 selects RMGUI_STYLE_DEFAULT_MAX_BYTES. Errors include
one-based line/byte-column and are NUL-terminated when error_cap permits.
Failure returns -1 without changing out; success returns 0. Input is borrowed
and must remain immutable and disjoint from outputs throughout the call.

## `rmgui_style_encode_json`

Canonical complete schema, including authored token references. snprintf
length excluding NUL; a nonzero capacity always receives a terminated prefix.
Invalid arguments/snapshot return 0 and an empty output.

## `rmgui_style_palette_decode_json`

Palette input requires all sixteen base00..base0f RGBA arrays in "palette";
optional "roles" and "syntax" objects contain literal RGBA overlays.
The schema member is required. No KDL implementation is linked by this API.

## `rmgui_style_decode_with_palette_json`

"scheme":"user" selects effective palette roles. Color tokens may name
"$base00".."$base0f" or their matching "$role.background", etc. refs_out
is optional and preserves those identities; palette is borrowed. Failure
changes neither output. Other schema references retain the usual
"$spacing.md" / "$colors.accent" spelling.

## `rmgui_style_decode_with_ext_json`

Extension declarations are pre-registered in ext. The optional "classes"
object maps class names to {"values":{base properties},"states":{...}}.
State keys are single names (hover, pressed, disabled, focused, selected,
default, inactive); each state object maps property names to values.
Enums use descriptor names; lengths/integers use integral numbers. Both out
and ext are transactional. scratch is initialized, disjoint caller storage
with sufficient capacities; it may be modified on failure. All descriptor
strings are borrowed from ext, never from input.
