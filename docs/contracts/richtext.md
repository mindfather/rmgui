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

## `rmgui_richtext_markdown_options_t`

Opt-in grammar for `rmgui_richtext_markdown_mapped_ex`. A zero value, or a NULL
pointer, is exactly the default grammar of `rmgui_richtext_markdown_mapped`;
nothing here changes that default. `flags` holds only the
`RMGUI_RICHTEXT_MARKDOWN_*` bits below; any other bit refuses. The flags are
independent and may be combined.

## `rmgui_richtext_markdown_options_t.max_heading`

The deepest heading level, 1 to 6; zero means 6. A line whose `#` run is longer
than this, or whose `#` run is not followed by one ASCII space, is ordinary
text and keeps its `#` bytes. A value outside 0 to 6 refuses.

## `RMGUI_RICHTEXT_MARKDOWN_STRICT_LINKS`

Strict link candidates. The label and the destination must each be nonempty.
The destination ends at the first `)` that balances the opening `(`: a `(`
inside it opens a level, a backslash-escaped parenthesis does not count, and
the escaped byte stays in the target. Any byte of ASCII 32 or below in the
destination, escaped or not, rejects the candidate, and a carriage return ends
the candidate before it can close. A rejected candidate is literal text: the
`[` is kept as an ordinary byte and scanning continues after it, so nothing of
the label syntax is hidden. The link target is the borrowed source bytes
between the opening and balancing parentheses.

## `RMGUI_RICHTEXT_MARKDOWN_LABEL_STYLES`

Emphasis, bold, mono and backslash escapes are recognized inside a valid link
label, with the same delimiter rules as elsewhere, confined to the label. Each
styled piece carries the link id and target of its link and keeps its style
flags together with RMGUI_RICHTEXT_UNDERLINE. A `[` inside a label is
literal: links never nest. Delimiters and escapes are hidden runs in the map.
Without this flag the label is emitted verbatim as one underlined span.

## `RMGUI_RICHTEXT_MARKDOWN_LITERAL_BULLETS`

A line that starts with `- ` or `* ` emits the four bytes U+2022 followed by
one ASCII space into the display text, with no paragraph bullet decoration
(`bullet` stays zero and no indent column is reserved), so layout, search,
selection and copy all see the same bytes. The two source marker bytes are a
hidden run; the four generated display bytes belong to no run and sit between
that hidden run's `display_start` and the `display_start` of the next run, so
every later visible run maps by its own `display_start`.

## `RMGUI_RICHTEXT_MARKDOWN_HEADING_TEXT`

A heading needs at least one byte after its marker and ASCII space: `#` alone
or `# ` alone on a line stays literal. Without the flag such a line hides its
marker.

## `RMGUI_RICHTEXT_MARKDOWN_MARKER_TEXT`

A heading marker or a bullet marker (`- ` or `* `) needs at least one byte after
its ASCII space that is not a carriage return or line feed. `- `, `* ` before
a line feed, `# ` and `# ` before a carriage return stay literal, while `-  `
(one more space) is a bullet whose text is one space. It applies to layout and
literal bullets and to headings, with or without HEADING_TEXT. A heading's size
applies up to the first carriage return on its line; the rest of the line,
carriage return included, is parsed as ordinary text at the base size.

## `RMGUI_RICHTEXT_MARKDOWN_CHAT_INLINE`

The inline grammar of the Automugen Chat message module, replacing the default
inline rules; STRICT_LINKS and LABEL_STYLES then have no further effect. Block
rules (headings, bullets) are unchanged and come from the other flags. Inline
scans work within one line. A carriage return ends every scan (code, label,
destination) and drops all open emphasis frames, which become literal; a link
label is its own scope for emphasis.

- Escapes. A backslash escapes exactly these nine ASCII bytes and nothing else:
  `*`, `` ` ``, `[`, `]`, `\`, `#`, `-`, `(` and `)`. Before any other byte,
  including a space, an underscore or a non-ASCII byte, it is an ordinary byte.
- Code. A backtick run of exactly one byte that has another single-byte
  backtick run later on the line delimits code: the content is opaque (no
  escapes, emphasis or links) and carries RMGUI_RICHTEXT_MONO. A single
  backtick with no partner is literal together with everything after it up to
  the carriage return, line feed or end of text, with no inner markup. A run of
  two or more backticks is literal, and runs are never split.
- Emphasis. A run of one to three stars is bold (two), italic (one) or both
  (three); a run of four or more is literal. Only when the byte before the run
  is neither absent nor of ASCII 32 or below, a run first closes frames: the
  topmost open frame above the floor whose style bits the run covers closes, every
  frame above it is dropped (literal), and this repeats for the bits the run
  still covers. Any leftover opens a frame when the next byte exists, is above
  ASCII 32 and the leftover shares no style bit with any open frame, including
  frames outside the current link label; otherwise the leftover stars are
  literal. The first `[` that has no closing `]` on the line raises the floor
  to the frames then open, so later runs cannot close those until a carriage
  return; later unmatched `[` on the line change nothing.
  A frame that nothing closes is literal: its stars stay in the display text
  and its content is unstyled, while pieces closed inside it keep their
  styles. Frames nest, so `***é***`, `**a *b***` and `**`x`**` carry the
  union of their styles, and `*a**a*` is `a**a` in italic. Punctuation has no
  special effect.
- Links. A `[` outside a label looks for the first unescaped `]` on the line
  that is not inside a code fence. With none, the `[` is an ordinary byte. If
  the next byte is not `(`, the bytes from `[` through that `]` are emitted
  verbatim, with no styling and nothing hidden, and parsing resumes after them.
  Otherwise the destination is scanned to the `)` that balances the `(`; only
  the nine escapable bytes can be escaped, a byte of ASCII 32 or below makes the
  candidate invalid but the scan goes on, and a carriage return, line feed or
  the end of the text ends the scan before that byte. A nonempty label with a
  valid nonempty destination is a link; the target is the borrowed source bytes
  between the parentheses. Every other candidate is emitted verbatim from `[` to
  where the scan stopped, just past the `)` or before the byte that ended it.
  Inside a label an unescaped `[` is ordinary text, and the label's emphasis,
  code and escapes are scoped to the label. Link pieces keep their style flags
  and RMGUI_RICHTEXT_UNDERLINE, carry the link id and target, and take the
  styles of the frames around the link.

Delimiters, escapes and link syntax are hidden runs in the map.

## `RMGUI_RICHTEXT_MARKDOWN_FLAGS`

All defined `RMGUI_RICHTEXT_MARKDOWN_*` flag bits.

## `rmgui_richtext_markdown_mapped_ex`

Like `rmgui_richtext_markdown_mapped`, parsed with `options` (NULL is the
default grammar). All inputs, outputs and the refusal contract are those of
`rmgui_richtext_markdown_mapped`, and invalid options refuse before any output
is written. Escapes, UTF-8 validation, the nonempty and no-leading-or-trailing
space delimiter rules, one-based link ids and the source map invariants (runs
cover the source in order, with no gaps or overlap; visible runs are verbatim;
hidden runs have zero display length) are unchanged. Hidden delimiters and
destinations never reach the display text, so selection and copy cannot expose
them.
