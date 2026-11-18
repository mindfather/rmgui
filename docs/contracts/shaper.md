# shaper.h contracts

shaper.h — bytes-in shaping adapters. No host shaper is linked implicitly.

## `rmgui_shaper_direction_t`

Direction of one homogeneous shaping run.

## `rmgui_shaper_run_t`

Borrowed UTF-8 run. script is an ISO 15924 tag packed big endian (0 unknown);
language is a borrowed NUL-terminated BCP 47 tag (NULL unknown). font_px &gt; 0.
Input byte offsets are relative to this run, not the enclosing paragraph.

## `rmgui_shaped_glyph_t`

One glyph. glyph is the face glyph index (0 missing); codepoint identifies
an optional font image (0 for a host-generated glyph without an image).
[cluster,end) is a nonempty UTF-8 byte cluster. Multiple glyphs may share a
cluster. All geometry is integer device pixels; advances are nonnegative.
Glyphs are in logical cluster order even for RTL; the layout reverses cluster
groups, never the glyphs inside a group. Host adapters must convert their
native units and output convention accordingly, including L4 mirroring for
RTL. Offsets are from the pen; codepoint is a Unicode scalar or 0.

## `rmgui_shaper_fn`

Deterministic adapter: NULL output is a sizing query; writes *count only on
success, or returns -1 with count/output unchanged. A non-NULL output needs
capacity &gt;= the sizing result. Repeated calls with the same immutable run
must agree. No allocation inside an adapter. HarfBuzz hosts can shape into
their own preallocated buffer, map byte clusters, and round positions here.

## `rmgui_shaper_t`

Borrowed callback and context; NULL callback selects the simple adapter.

## `rmgui_shaper_simple`

Cmap adapter preserving legacy Latin kerning and per-glyph rounding, with
full cmap coverage, maximal-subpart UTF-8 replacement, zero-width selectors
and UAX #9 L4 mirroring for RTL. Does not perform joining or substitution.

## `rmgui_shaper_shape`

Calls the supplied adapter (NULL selects simple), validating cluster order,
boundaries, face glyph range and nonnegative advances before output commit.
scratch holds capacity glyphs and may change on refusal. output and scratch
must not alias. NULL output queries size and needs no scratch.
