/* Caller-owned, read-only styled text. No widget operation allocates.
 * All offsets are UTF-8 bytes. Borrowed text/fonts/arrays stay immutable from
 * layout through hit/input/paint. Re-layout after changing any of them.
 * Status functions return 0 or -1; refusal leaves outputs/storage unchanged.
 * NULL required pointers refuse (void painters simply do nothing). Capacities
 * count elements, text capacities count bytes including the terminating NUL.
 * Integer geometry saturates at INT_MAX; alignment division truncates toward
 * zero. Fonts are selected, not synthesized; absent variants use regular.
 * Font CPU glyph caches retain their normal font.h preparation contract. */
#ifndef RMGUI_RICHTEXT_H
#define RMGUI_RICHTEXT_H
#include "font.h"
#include "text.h"
#include "input.h"
#include "draw_target.h"
#include "host.h"
#include "style_ext.h"
#include "a11y_types.h"
#define RMGUI_RICHTEXT_BOLD 1u
#define RMGUI_RICHTEXT_ITALIC 2u
#define RMGUI_RICHTEXT_MONO 4u
#define RMGUI_RICHTEXT_UNDERLINE 8u
#define RMGUI_RICHTEXT_STRIKE 16u
#define RMGUI_RICHTEXT_COLOR 32u
#define RMGUI_RICHTEXT_BACKGROUND 64u
/* Inline spans contain exactly one UTF-8 codepoint (typically U+FFFC).
 * The hook paints the supplied box through the supplied target and clip;
 * it is called only for visible lines and must not allocate. NULL hook leaves
 * its reserved box empty. Copy preserves the replacement codepoint. */
typedef void (*rmgui_richtext_inline_fn)(void *, rmgui_target_t *,
    rmgui_rect_t box, rmgui_rect_t clip, unsigned glyph);
typedef struct {
    size_t start, length;
    unsigned flags;
    int font_px; /* zero inherits */
    rmgui_color_t color, background;
    int link_id; /* nonnegative; zero is not a link */
    const char *link_target; size_t link_length; /* optional borrowed metadata */
    int inline_width, inline_height; /* both positive enables inline hook */
    unsigned glyph;
} rmgui_richtext_span_t;
typedef enum { RMGUI_RICHTEXT_LEFT, RMGUI_RICHTEXT_CENTER,
               RMGUI_RICHTEXT_RIGHT } rmgui_richtext_align_t;
typedef struct {
    size_t start, end; /* contiguous partition, includes terminating newline */
    rmgui_richtext_align_t align;
    int indent; unsigned bullet; /* bullet reserves one font-size column */
} rmgui_richtext_paragraph_t;
typedef struct {
    const char *text; size_t length;
    const rmgui_richtext_span_t *spans; size_t span_count;
    const rmgui_richtext_paragraph_t *paragraphs; size_t paragraph_count;
} rmgui_richtext_document_t;
typedef struct {
    rmgui_font_t *regular, *bold, *italic, *bold_italic, *mono;
} rmgui_richtext_fonts_t;
typedef struct {
    int font_px, line_gap;
    rmgui_color_t text, background, selection, link;
} rmgui_richtext_style_t;
/* Optional resolved extension names: font-size, line-gap, text, background,
 * selection, link. Missing properties retain defaults; wrong kind refuses. */
int rmgui_richtext_style(const rmgui_style_ext_resolved_t *,
    const rmgui_richtext_style_t *defaults, rmgui_richtext_style_t *out);
typedef struct {
    size_t start, end, next, span, paragraph;
    int x, y, width, height;
} rmgui_richtext_line_t;
typedef struct {
    rmgui_richtext_line_t *lines; size_t count, capacity;
    int width, height;
    const rmgui_richtext_document_t *document;
    rmgui_richtext_fonts_t fonts;
    rmgui_richtext_style_t style;
} rmgui_richtext_layout_t;
/* A document's spans exactly partition text; paragraphs do too, end at a
 * newline or document end. Empty documents may use NULL arrays/count zero.
 * width > 0. Two-pass transactional layout uses the existing text breaker.
 * Caller cache holds ALL lines; insufficient capacity refuses unchanged. */
int rmgui_richtext_layout(const rmgui_richtext_document_t *,
    const rmgui_richtext_fonts_t *, const rmgui_richtext_style_t *, int width,
    rmgui_richtext_layout_t *cache);
typedef struct {
    const rmgui_richtext_layout_t *layout;
    const rmgui_host_t *host; /* optional synchronous clipboard/cursor services */
    size_t anchor, caret, hover_span, pressed_span;
    int scroll_y;
    unsigned char focused, disabled, capture;
} rmgui_richtext_t;
/* Bind resets selection/capture/scroll; no cache/text copies. */
int rmgui_richtext_init(rmgui_richtext_t *, const rmgui_richtext_layout_t *);
typedef struct { size_t offset, span, line; int link_id; } rmgui_richtext_hit_t;
/* Coordinates relative to the content origin, including scroll already.
 * Outside positions clamp to the nearest row and UTF-8 caret boundary.
 * Exact midpoint ties choose the following boundary. */
int rmgui_richtext_hit(const rmgui_richtext_layout_t *, int x, int y,
    rmgui_richtext_hit_t *out);
int rmgui_richtext_select(rmgui_richtext_t *, size_t anchor, size_t caret);
/* Copies selected UTF-8 plus NUL, writes byte length. No clipboard API calls.
 * Host handles ACTION value RMGUI_RICHTEXT_COPY by invoking this function. */
#define RMGUI_RICHTEXT_COPY 1
int rmgui_richtext_copy(const rmgui_richtext_t *, char *, size_t capacity,
    size_t *length);
/* Pointer drag selection, link click activation (value=link_id), hover cursor;
 * focus-gated arrows/home/end/up/down/page keys, Shift extension, Ctrl/Meta A/C.
 * Optional host.clipboard_set receives selected bytes directly on COPY;
 * callback refusal reports REFUSED without changing selection. Cursor requests
 * also call host.request_cursor when supplied. Do not reenter from callbacks.
 * Wheel and keyboard caret movement clamp/adjust scroll_y. The host may also
 * set scroll_y directly (painters clamp it). Disabled press returns REFUSED. */
rmgui_input_result_t rmgui_richtext_input(rmgui_richtext_t *, rmgui_rect_t,
    const rmgui_input_t *);
/* Binary-searches first visible cached line, then visits only visible lines
 * and their spans. Paint is O(log lines + visible bytes/spans), not total text.
 * RECORD requires caller-prepared glyphs for every used font/size, including
 * bullet U+2022. Inline hooks follow the same target resource contract. */
void rmgui_richtext_paint_to(rmgui_target_t *, const rmgui_richtext_t *,
    rmgui_rect_t rect, rmgui_rect_t clip, rmgui_richtext_inline_fn, void *);
void rmgui_richtext_paint(rmgui_fb_t *, const rmgui_richtext_t *,
    rmgui_rect_t rect, rmgui_rect_t clip, rmgui_richtext_inline_fn, void *);
/* span=SIZE_MAX builds TEXT; a link span builds LINK. Name is borrowed. */
int rmgui_a11y_from_richtext(const rmgui_richtext_t *, size_t span,
    const char *name, rmgui_a11y_record_t *out);
/* Accessibility PRESS on a link span; other host actions use input/select. */
int rmgui_richtext_a11y_action(rmgui_richtext_t *, size_t span,
    rmgui_input_result_t *out);
/* Tiny deterministic Markdown (not CommonMark): **bold**, *italic*, `mono`,
 * [text](target), #..###### headings, '- '/'* ' bullets. Backslash escapes
 * one UTF-8 codepoint; unmatched delimiters are literal. Delimiter contents
 * must be nonempty and may not begin/end with space/tab. Inline forms do not
 * nest or cross newlines. Link IDs are one-based encounter order,
 * targets borrow source bytes. Headings use base_px + (7-level)*2.
 * All input/output buffers must be disjoint. Preflight before writing makes
 * capacity/invalid UTF-8/size failures transactional. No hidden size limits. */
typedef struct {
    char *text; size_t text_capacity;
    rmgui_richtext_span_t *spans; size_t span_capacity;
    rmgui_richtext_paragraph_t *paragraphs; size_t paragraph_capacity;
    rmgui_richtext_document_t document;
} rmgui_richtext_markdown_t;
int rmgui_richtext_markdown(const char *source, size_t length, int base_px,
    rmgui_richtext_markdown_t *out);
#endif
