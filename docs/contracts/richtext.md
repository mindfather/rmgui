# richtext.h contracts

Caller-owned, read-only styled text. No widget operation allocates.
All offsets are UTF-8 bytes. Borrowed text/fonts/arrays stay immutable from
layout through hit/input/paint. Re-layout after changing any of them.
Status functions return 0 or -1; refusal leaves outputs/storage unchanged.
NULL required pointers refuse (void painters simply do nothing). Capacities
count elements, text capacities count bytes including the terminating NUL.
Integer geometry saturates at INT_MAX; alignment division truncates toward
zero. Fonts are selected, not synthesized; absent variants use regular.
Font CPU glyph caches retain their normal font.h preparation contract.

## `rmgui_richtext_inline_fn`

Inline spans contain exactly one UTF-8 codepoint (typically U+FFFC).
The hook paints the supplied box through the supplied target and clip;
it is called only for visible lines and must not allocate. NULL hook leaves
its reserved box empty. Copy preserves the replacement codepoint.

## `rmgui_richtext_span_t.font_px`

zero inherits

## `rmgui_richtext_span_t.link_id`

nonnegative; zero is not a link

## `rmgui_richtext_span_t.link_target`, `rmgui_richtext_span_t.link_length`

optional borrowed metadata

## `rmgui_richtext_span_t.inline_width`, `rmgui_richtext_span_t.inline_height`

both positive enables inline hook

## `rmgui_richtext_paragraph_t.start`, `rmgui_richtext_paragraph_t.end`

contiguous partition, includes terminating newline

## `rmgui_richtext_paragraph_t.indent`, `rmgui_richtext_paragraph_t.bullet`

bullet reserves one font-size column

## `rmgui_richtext_style`

Optional resolved extension names: font-size, line-gap, text, background,
selection, link. Missing properties retain defaults; wrong kind refuses.

## `rmgui_richtext_layout`

A document's spans exactly partition text; paragraphs do too, end at a
newline or document end. Empty documents may use NULL arrays/count zero.
width &gt; 0. Two-pass transactional layout uses the existing text breaker.
Caller cache holds ALL lines; insufficient capacity refuses unchanged.

## `rmgui_richtext_t.host`

optional synchronous clipboard/cursor services

## `rmgui_richtext_init`

Bind resets selection/capture/scroll; no cache/text copies.

## `rmgui_richtext_hit`

Coordinates relative to the content origin, including scroll already.
Outside positions clamp to the nearest row and UTF-8 caret boundary.
Exact midpoint ties choose the following boundary.

## `RMGUI_RICHTEXT_COPY`

Copies selected UTF-8 plus NUL, writes byte length. No clipboard API calls.
Host handles ACTION value RMGUI_RICHTEXT_COPY by invoking this function.

## `rmgui_richtext_input`

Pointer drag selection, link click activation (value=link_id), hover cursor;
focus-gated arrows/home/end/up/down/page keys, Shift extension, Ctrl/Meta A/C.
Optional host.clipboard_set receives selected bytes directly on COPY;
callback refusal reports REFUSED without changing selection. Cursor requests
also call host.request_cursor when supplied. Do not reenter from callbacks.
Wheel and keyboard caret movement clamp/adjust scroll_y. The host may also
set scroll_y directly (painters clamp it). Disabled press returns REFUSED.

## `rmgui_richtext_paint_to`

Binary-searches first visible cached line, then visits only visible lines
and their spans. Paint is O(log lines + visible bytes/spans), not total text.
RECORD requires caller-prepared glyphs for every used font/size, including
bullet U+2022. Inline hooks follow the same target resource contract.

## `rmgui_a11y_from_richtext`

span=SIZE_MAX builds TEXT; a link span builds LINK. Name is borrowed.

## `rmgui_richtext_a11y_action`

Accessibility PRESS on a link span; other host actions use input/select.

## `rmgui_richtext_markdown_t`

Tiny deterministic Markdown (not CommonMark): **bold**, *italic*, `mono`,
[text](target), #..###### headings, '- '/'* ' bullets. Backslash escapes
one UTF-8 codepoint; unmatched delimiters are literal. Delimiter contents
must be nonempty and may not begin/end with space/tab. Inline forms do not
nest or cross newlines. Link IDs are one-based encounter order,
targets borrow source bytes. Headings use base_px + (7-level)*2.
All input/output buffers must be disjoint. Preflight before writing makes
capacity/invalid UTF-8/size failures transactional. No hidden size limits.

## `rmgui_richtext_markdown_mapped`

Pass a caller-owned `rmgui_richtext_markdown_map_t` with `runs` and `capacity`
to collect source-to-display ranges while parsing. Pass `NULL` for the same
behavior as `rmgui_richtext_markdown`. Success sets `count`; failure leaves the
document, map, and all buffers unchanged. A capacity of `length` runs always
suffices: each run contains at least one source byte. Empty input needs no runs.

Runs cover the source in order, with no gaps or overlap. Adjacent ranges of the
same kind are coalesced even if their styles differ. Visible ranges copy bytes
verbatim: for a source byte `p` inside a visible run, its display byte is
`display_start + (p - source_start)`. Hidden ranges have `display_length == 0`;
their `display_start` is the insertion boundary, not a displayed byte.
Escapes hide the backslash, links hide the brackets, parentheses and destination,
and formatting, heading and list markers are hidden when recognized. Literal
unmatched syntax keeps its original bytes. The generated list bullet is a
layout decoration, not a display byte.

To highlight a source range, intersect it with the visible runs and project
only those intersections. In `[a](https://host/b)b`, the `b` inside the
destination is hidden and the final `b` maps to byte 1 of `ab`.
