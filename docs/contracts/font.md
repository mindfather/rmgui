# font.h contracts

font.h — the runtime-rasterized interface font.

Bytes-in: the library performs no file I/O and searches no paths. Hosts
obtain their face themselves and install the bytes into a caller-owned
rmgui_font_t with rmgui_font_init before any measuring or painting.

Ownership. A font is plain caller storage of RMGUI_FONT_BYTES: the face
table, the glyph-cache index and the ASCII advances of the last 8 sizes
drawn or prepared live inside it. Drawing fills those advances; measuring
reads them and computes the same widths without them. The glyph cache holds at most
1536 resident (glyph, pixel size) pairs across all sizes, not 1536 glyphs
over the font's lifetime. Atlas space can force earlier eviction, depending
on glyph and cell dimensions. Recency-based eviction reuses glyph records
and atlas cells, frees empty bands for reuse and frees evicted standalone
bitmaps. The lazily allocated glyph-record array and atlas pages (128 KiB
each, at most 4) remain allocated until rmgui_font_fini; standalone bitmaps
for glyphs too large for an atlas cell share a 16 MiB resident budget.
rmgui_font_fini releases all remaining cache allocations. CPU drawing
allocates only on cache misses; rasterizer scratch is freed before return.
Measuring never allocates, and CPU drawing already-cached glyphs never
allocates. Explicit RECORD targets have separate preparation and storage
contracts (target_font.h). A zero-filled rmgui_font_t (static storage, or
one released by rmgui_font_fini) holds no face: measures answer 0 (-1 where
they return a status) and draws paint nothing.

Threads. A `const rmgui_font_t *` parameter only reads the font; any number
of threads may measure one font at once while no thread draws with it,
initializes it or finalizes it. rmgui_font_draw fills the glyph cache and
the advances (its `rmgui_font_t *` parameter): a font being drawn with
belongs to one thread at a time, so give each drawing thread its own font.

Carrier. Every library function that measures or draws text receives its
font explicitly: painters take `rmgui_font_t *` as the parameter after the
framebuffer, measure functions take `const rmgui_font_t *` first. State
that measures between calls borrows a pointer that must outlive it: the
layout kernel through rmgui_layout_set_font or a node's
text_measure_userdata override, and the field through
rmgui_field_metrics_t.font.

Sizes (`font_px`) are integer pixel heights; coordinates and widths are
framebuffer pixels. A size below 1 measures 0 and draws nothing. Sizes
below 12 px rasterize at 2x and box-downfilter once; 12 px and above
rasterize directly.

Text is `length` bytes of strict UTF-8 (no terminator is read); each
ill-formed maximal subpart counts as one U+FFFD. The repertoire is
printable ASCII, U+0080..U+017F, U+2010..U+2015, U+2018..U+201F,
U+2022, U+2026, U+2190..U+21FF, U+2300..U+23FF, U+2600..U+27BF,
U+2B00..U+2BFF, U+1F000..U+1FAFF and U+FFFD. U+200D, U+FE0E and
U+FE0F advance zero pixels and draw nothing, regardless of the face.
Codepoints are independent: no clustering or ligatures, and the face has
no colour glyphs; colour comes from images the host registers with
rmgui_font_set_images.
A codepoint outside the repertoire, or absent from the face, is drawn and
measured as the face's U+FFFD when the face has one, otherwise as a box
the width of the face's '?'. Measurements, fits and painting use the same
advances; kerning is applied between fixed UI repertoire glyphs, including
missing-glyph replacements, but not pairs involving a present glyph from
the added ranges or a zero-width codepoint. The width of a run is the
distance its drawing advances the pen.

## `RMGUI_FONT_BYTES`

Bytes of caller storage one font occupies, including reserved capacity
for private state; unchanged across patch releases within this ABI.

## `rmgui_font_t`

One font: an installed face and its glyph cache. Opaque; callers only
allocate it (any storage duration), pass its address and zero it.

## `RMGUI_FONT_METRICS_PAIRS`

Caller-owned shaping caches: pairs use at most PROBES consecutive slots
and evict their home slot when that window is full; tokens are direct
mapped. Eviction changes work, never output. No cache lookup is unbounded.

## `rmgui_font_metrics_t`

Mutable measurement/drawing context, owned by one thread at a time. The
borrowed font remains read-only during measurement. Initialize before use
and again after reinstalling its face (including reinstalling different
bytes at the same address). Switching font pointers or pixel sizes
automatically empties both caches. A font change must also invalidate any
layout that borrows this context: reinstall it with
rmgui_layout_set_font_metrics or rmgui_layout_set_text_binding.
Members other than `font` are private. No allocation is performed.

## `rmgui_font_metrics_init`

Initializes or clears `metrics` for the borrowed `font`; NULL is ignored.

## `rmgui_font_metrics_measure_layout`

rmgui_text_measure_fn with the output and failure contract of
rmgui_font_measure_layout. `metrics` points to a mutable
rmgui_font_metrics_t, not a font; fills its bounded pair cache.

## `rmgui_font_metrics_measure_prefix`

rmgui_text_prefix_fn with the output and failure contract of
rmgui_font_measure_prefix, filling the mutable metrics context's cache.

## `rmgui_font_provider_t`

Callback table for a host-supplied font rasterizer (for example, browser
Canvas 2D or a native OS text stack) used with `rmgui_font_init_provider`.
`ascent` (positive) and `descent` (negative) define the face's vertical font
units with `ascent > descent`. `advance`, `glyph_box`, and `render` are
required; `kern` is optional (`NULL` disables kerning). `glyph_box` and
`render` receive the Unicode codepoint (`U+0020..U+FFFF`) and target
`pixel_height`, writing an 8-bit coverage bitmap into `out` with row stride
`stride`.

## `rmgui_font_init`

Installs the face in `ttf[0, length)` into `font`, with an empty glyph
cache: a TrueType (glyf) or CFF OpenType font, or the first font of a
collection. The library's own face reader checks every read against
`ttf[0, length)`, so the bytes need not be trusted: no face, however
truncated or crafted, makes installing, measuring or painting read outside
`ttf`, recurse without bound or loop. Structures the reader cannot use read
as absent (a glyph without outline, a pair without kerning, a component
placed by point matching at its own origin), and each glyph's raster work
and scratch are bounded (at most 131072 outline edges, work in proportion
to its bitmap): a glyph beyond them is dropped and counted by
rmgui_font_dropped_glyphs. `ttf` is borrowed: it must stay valid and
unchanged until rmgui_font_fini. `font` must not hold a live face (fresh
storage, or released by rmgui_font_fini): initializing over a live face
leaks its glyph cache. Returns 0, or -1 with `font` unchanged for a NULL
`font` or `ttf`, a `length` of 0 or above 16 MiB, or bytes that are not a
font the reader draws: no font header or table directory inside the bytes;
head, hhea, hmtx or cmap missing or truncated; hhea ascent not above
descent or no horizontal metrics; neither glyf with a loca of a known
format nor a CFF table with Type 2 charstrings; or no Unicode cmap
subtable of format 0, 4, 6, 12 or 13.

## `rmgui_font_init_provider`

Installs an external font provider into `font`, with an empty glyph cache.
`provider` and `user` are borrowed and must remain valid until
`rmgui_font_fini`. `font` must not hold a live face (initializing over one
leaks its glyph cache). Codepoints in `U+0020..U+FFFF` map directly to
provider glyph queries; supplementary codepoints require host image
callbacks or fallback faces. Pass a distinct `user` pointer per face when
sharing a static `provider` table so `rmgui_font_metrics_t` distinguishes
faces. Returns 0, or -1 with `font` unchanged if `font`, `provider`, or any
required callback is NULL, or if `provider->ascent <= provider->descent`.

## `rmgui_font_fini`

Frees everything drawing allocated for `font` and zero-fills it, so it
holds no face and may be initialized again. Cannot fail; NULL is
ignored.

## `rmgui_font_dropped_glyphs`

Monotonic count of failed glyph-cache requests since initialization,
during CPU drawing or explicit-target preparation. Counts cache storage
allocation failures, unrepresentable raster bounds, oversize bitmaps
beyond the 16 MiB budget and reported raster preparation failures. Each
counted failure occurs before that glyph is blended. An unchanged count
means no such failure was reported, not that every glyph was visible.
This is not a complete rasterizer or explicit-target error status. 0 for
NULL.

## `rmgui_font_image_fn`

The colour image a host has for one codepoint at one pixel size: straight-
alpha RGBA8 pixels (width * height * 4 bytes, rows packed), or NULL when
the codepoint is drawn as the face's glyph. The face never sees the image:
measuring, fitting and every advance are the glyph's. The callback is not
called for ASCII, an ill-formed subpart or the zero-width U+200D, U+FE0E
and U+FE0F, and must not draw or measure with the font that calls it.

## `rmgui_font_set_images`

Draws every non-ASCII codepoint for which `image` returns an image as that
image instead of its glyph, in every painter that draws text with `font`:
rmgui_font_draw, the CPU and record `_to` forms and the label, button,
field and layout painters built on them. The image is scaled to fit,
aspect kept and centred, inside the codepoint's advance by the face's
ascent-to-descent height, with bilinear/area sampling, and the text
colour's alpha is its opacity; its colour is not used. A codepoint outside
the repertoire has the advance of the face's replacement glyph, and a face
without the glyph needs no raster for it. The image must stay unchanged
until the draw call returns, and for a record target until the stream is
submitted or discarded (a RECORD target pins it as any composite source;
rmgui_target_source_stamped may declare it first). Call after
rmgui_font_init; NULL `image` restores glyph drawing; rmgui_font_fini
clears it. `font` and `user` are borrowed, and like the glyph cache the
registration belongs to one thread at a time. A NULL `font` is ignored.

## `rmgui_font_covers`

1 for an installed cmap glyph or a non-ASCII registered colour image at
font_px; 0 for missing coverage, invalid scalar, NULL/uninstalled font or
font_px &lt; 1. Joiners, selectors, paragraph controls and bidi formatting
controls count as covered without a glyph. Does not substitute replacement
glyphs or fill raster caches. Image callbacks must remain deterministic and
read-only throughout a fallback request.

## `rmgui_font_glyph_index`

Glyph of `codepoint` in the face rmgui_font_init installed: the glyph its
cmap maps the codepoint to, or 0 when it maps none (stb_truetype's
FindGlyphIndex). The per-glyph calls below read faces from rmgui_font_init
only: they answer as for an absent face for a NULL font, a font holding no
face and a provider font (rmgui_font_init_provider). None of them
allocates, and all only read the font.

## `rmgui_font_vmetrics`

Sets `*ascent`, `*descent` and `*line_gap` to the face's hhea ascender
(positive), descender (negative) and line gap, in font units; NULL pointers
are skipped. Returns 0, or -1 with the outputs unwritten for a font without
a face from rmgui_font_init.

## `rmgui_font_scale_for_pixel_height`

Pixels per font unit at which ascent - descent spans `pixel_height`
pixels: `pixel_height / (ascent - descent)` in float, as stb_truetype's
ScaleForPixelHeight. 0 for a font without a face from rmgui_font_init.

## `rmgui_font_glyph_hmetrics`

Sets `*advance` and `*left_bearing` to `glyph`'s hmtx advance width and
left side bearing in font units: glyphs past the long metrics share its
last advance and read their bearing from the short list, and a bearing the
table does not hold reads 0. NULL pointers are skipped. Returns 0, or -1
with the outputs unwritten when `glyph` is not below the face's glyph count
or the font has no face from rmgui_font_init.

## `rmgui_font_glyph_kern`

Horizontal kerning of `left` followed by `right` in font units: the face's
GPOS pair adjustment when it has any, else its kern table, as
rmgui_font_draw applies them. 0 for an unkerned pair, glyphs past the face
and a font without a face from rmgui_font_init.

## `rmgui_font_glyph_box`

The pixels `glyph` covers at `scale`, y down, as stb_truetype's
GetGlyphBitmapBox: x0 = floor(xMin * scale), y0 = floor(-yMax * scale),
x1 = ceil(xMax * scale), y1 = ceil(-yMin * scale) over the glyph's box in
font units (a CFF glyph's is its charstring's points); all 0 for a glyph
without outline. NULL pointers are skipped. Returns 0, or -1 with the
outputs unwritten when `glyph` is not below the face's glyph count, `scale`
is not a positive number up to 3e38, a corner falls outside int, or the
font has no face from rmgui_font_init.

## `rmgui_font_glyph_scratch_bytes`

The scratch rmgui_font_glyph_render needs to draw `glyph` at `scale`, for
any bitmap: 0 for a glyph without outline, else 44 * E + 8 * W + 7 bytes
for an outline of E edges (at most 131072) and a box W pixels wide,
including 3 bytes for aligning any scratch address. SIZE_MAX when
rmgui_font_glyph_box refuses or the outline passes the edge or outline-step
bound. Walks the outline once without storing it.

## `rmgui_font_glyph_render`

Writes `glyph`'s 8-bit coverage at `scale` into the `width` x `height`
bitmap `out` (rows `stride` bytes apart) whose top-left pixel is the
(x0, y0) of rmgui_font_glyph_box. Inside the box the coverage is
stb_truetype's MakeGlyphBitmap byte for byte, except that components placed
with a scale or turn draw as specified; outside it the bitmap is 0. Every
pixel of the bitmap is written; bytes between `width` and `stride` are left
alone.

`scratch[0, scratch_bytes)`, at any alignment, is all the memory the call
uses: it never allocates and keeps no pointer, and concurrent renders of
one font need separate scratch. A glyph without outline needs none (NULL,
0). The work per call is bounded by the glyph and the bitmap: at most
4194304 outline operations (moves, lines and curves), at most 131072
edges E after flattening, an edge sort of at most 1152 * E + 4096 visits
and a scan of at most 2^26 + 16 * w * h span steps for the w x h part of
the box drawn. A glyph past a bound is refused, never drawn in part.

Returns 0, or -1 when the outline passes a bound, when `scratch_bytes` is
less than rmgui_font_glyph_scratch_bytes reports less its 3 alignment
bytes, or for invalid arguments: `glyph` not below the face's glyph count,
a `scale` rmgui_font_glyph_box refuses, a negative `width` or `height`,
`stride` &lt; `width` with more than one row, NULL `out` for a non-empty
bitmap, or a font without a face from rmgui_font_init. Invalid arguments
leave the bitmap untouched; after a refused draw its pixels are
unspecified.

## `rmgui_font_measure`

Width in pixels of `text[0, length)` at `font_px`, saturating at INT_MAX;
the distance rmgui_font_draw advances the pen over the same bytes. 0 for
a NULL font or text, an empty text, `font_px` &lt; 1 or a font holding no
face.

## `rmgui_font_line_height`

Line advance of one text line: font_px + 2, saturating at INT_MAX; 0 for
`font_px` &lt; 1. The same for every face, so it takes no font.

## `rmgui_font_fit`

Byte length of the longest prefix of `text[0, length)` whose width is at
most `max_w`. Never divides a UTF-8 sequence or an ill-formed maximal
subpart. 0 for a NULL font or text, an empty text, a negative `max_w`,
`font_px` &lt; 1 or a font holding no face.

## `rmgui_font_measure_layout`

rmgui_text_measure_fn over the rmgui_font_t `font` points to (the
node's text_measure_userdata, or the kernel's userdata when NULL).
With `max_w` &lt;= 0 it measures the
NUL-terminated `text` as one line: *out_w = width, *out_h = line height.
With `max_w` &gt; 0 it wraps `text` exactly as the painters do, with
rmgui_text_flow_line_prefix over rmgui_font_measure_prefix: *out_w is the
widest line clamped to `max_w`, *out_h the sum of the line heights (one
line for empty text). Returns 0, or -1 with the outputs unchanged for a
NULL `font`, `text` or output, `font_px` &lt; 1, a font holding no face, or
a wrapped paragraph whose height exceeds INT_MAX. No text length cap.

## `rmgui_font_measure_prefix`

rmgui_text_prefix_fn over the rmgui_font_t `font` points to. Writes the
width of `text[start, end)` and the line height. `cursor` is a zeroed
rmgui_text_prefix_cursor_t (text.h); successive calls with one cursor must
pass the same `font`, `text`, `length`, `start` and `font_px` and a
non-decreasing `end`, and cost only the bytes `end` advanced. Returns 0,
or -1 for NULL arguments, `start > end`, `end > length`, a cursor reused
against different arguments or a retreating `end`, `font_px` &lt; 1 or a
font holding no face. `text` must stay unchanged while the cursor is in
use.

## `rmgui_font_draw`

Paints `text[0, length)` at `font_px` with its line box's top-left at
(x, y) in `color`, coverage scaling `color.a`, blended over the
framebuffer. Writes only pixels inside `clip` and the framebuffer. A glyph
whose cache storage or raster preparation reports failure is skipped as
a whole before blending and counted by rmgui_font_dropped_glyphs; its
normal pen advance remains and later glyphs are still attempted. This is
not whole-text atomicity. Nothing is drawn for a NULL font, framebuffer
or text, `color.a` == 0, an empty `clip`, `font_px` &lt; 1 or a font holding
no face.

## `rmgui_font_draw_with_metrics`

Same output and failure contract as rmgui_font_draw, sharing the optional
mutable `metrics` cache with measurement. NULL metrics uses the uncached
path. The explicit drawing font binds the cache for this call without
changing metrics-&gt;font (the font borrowed by measurement).
