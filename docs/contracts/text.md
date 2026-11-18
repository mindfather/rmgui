# text.h contracts

text.h — text measurement seams and the paragraph line breaker
shared by the layout kernel, the painters and the field. Offsets and
lengths are UTF-8 byte counts.

## `rmgui_text_measure_fn`

Measures NUL-terminated `text` at `font_px`: max_w 0 measures one
unwrapped line, max_w &gt; 0 the text wrapped at that width. `ud` is the
provider's context (for the built-in font, the rmgui_font_t). Its provider
defines whether measurement only reads it or fills caller-owned caches.
Returns 0 with *out_w &gt;= 0 and *out_h &gt;= 0 (the
line breaker additionally requires *out_h &gt;= 1); any other return is a
failure the caller propagates.

## `rmgui_text_prefix_cursor_t`

Opaque provider state for one forward scan; zero it before the first call.

## `rmgui_text_prefix_fn`

Measures text[start, end) of the `length`-byte text as one line. Calls
sharing one zeroed `cursor` (RMGUI_TEXT_PREFIX_CURSOR_BYTES bytes) must use
the same text and start with non-decreasing `end`. Same return contract
as rmgui_text_measure_fn.

## `rmgui_text_line_t`

One broken line: text[offset, end) is painted; the next line starts at
`next` (after trailing blanks and a consumed newline).

## `rmgui_text_flow_line`

Breaks the line of `text` (`length` bytes) starting at `offset` at the
last blank that fits `max_w` (0: no limit), inside a token when its first
word alone overflows (at least one codepoint). A newline always ends the
line. `scratch` must not overlap `text` and must hold the bytes from
`offset` to the next newline (or `length`), plus a terminating NUL.
Returns 0, or -1 on bad arguments, insufficient scratch or a measure
failure, leaving `line` unchanged. No allocation or text length cap.

## `rmgui_text_flow_line_prefix`

rmgui_text_flow_line through an exact-prefix provider, linear in the line
length. With `prefix` non-NULL, `measure` and scratch are unused (NULL, 0
is sufficient); otherwise falls back to rmgui_text_flow_line and its
scratch requirements. Failure leaves `line` unchanged.
