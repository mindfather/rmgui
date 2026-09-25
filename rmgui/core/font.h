/* font.h — the runtime-rasterized interface font service.
 *
 * Bytes-in: the library performs no file I/O and searches no paths. Hosts
 * obtain their face themselves and hand the bytes to rmgui_font_init before
 * any measuring or painting. The service is one process-wide instance; it is
 * not thread-safe, and every function must be called from one thread at a
 * time.
 *
 * Sizes (`pixel_size`, `font_px`) are final integer device-pixel heights;
 * they are never multiplied by the framebuffer scale. A size below 1 is
 * refused — measures answer 0 (or -1 where they return a status), painters
 * draw nothing — and the refusal counts one diagnostic. Sizes below 12 px
 * rasterize at 2x and box-downfilter once; 12 px and above rasterize
 * directly.
 *
 * Text is strict UTF-8; each ill-formed maximal subpart counts as one
 * U+FFFD. The repertoire is printable ASCII, U+0080..U+017F, U+2022 and
 * U+FFFD. A codepoint outside the repertoire, or absent from the face, is
 * drawn and measured as the face's U+FFFD when the face has one, otherwise
 * as a box the width of the face's '?'. Measurements, fits and painting use
 * the same advances, including the face's kerning. */
#ifndef RMGUI_FONT_H
#define RMGUI_FONT_H

#include "fb.h"
#include <stddef.h>
#include <stdint.h>

/* Installs the face from caller-supplied TTF bytes. The bytes MUST be a
 * trusted, complete font the caller has already validated: the rasterizer is
 * stb_truetype, which is not hardened against malformed or hostile font data
 * and reads offsets taken from the font's own tables. `length` does NOT bound
 * those reads — it only caps the accepted size and identifies the buffer — so
 * a truncated or crafted face can make later measuring or painting read
 * outside `bytes`. `bytes` must be non-NULL with a nonzero `length` of at
 * most 16 MiB and must remain valid and immutable for the service's lifetime
 * (the library only borrows it). Returns 1 on success, 0 on rejection: NULL
 * or zero-length bytes, an oversize length, bytes whose header stb_truetype
 * cannot parse (a best-effort check, not validation), or — while a face is
 * live — a different buffer or length (hot face replacement is not
 * supported). A rejected call changes no state, so a later valid
 * initialization always works; initializing with the already-installed
 * buffer and length is idempotent and returns 1. */
int rmgui_font_init(const unsigned char *bytes, size_t length);
/* 1 once rmgui_font_init has installed a face, else 0. Never loads,
 * allocates or counts a diagnostic. */
int rmgui_font_is_ready(void);
/* Monotonic count of calls refused for an invalid size and of glyphs that
 * could not be drawn (heap exhaustion, or a glyph bitmap beyond the 16 MiB
 * oversize budget). A drawn string whose count did not move lost no glyph.
 * Initialization rejections are not counted. */
uint64_t rmgui_font_diagnostic_count(void);

/* Width in device pixels of the NUL-terminated `text`; 0 for NULL or empty
 * text, an invalid size or no installed face. */
int rmgui_font_measure(const char *text, int pixel_size);
/* Width of the first `len` bytes of `text` (which need not be
 * NUL-terminated), saturating at INT_MAX; 0 as rmgui_font_measure. */
int rmgui_font_measure_n(const char *text, size_t len, int pixel_size);
/* Line advance of one text line: pixel_size + 2, saturating at INT_MAX; 0
 * for an invalid size. */
int rmgui_font_line_height(int pixel_size);

/* Byte length of the longest prefix of `text[0, len)` whose width is at most
 * `max_width`. Never divides a UTF-8 sequence or an ill-formed maximal
 * subpart. 0 for NULL or empty text, a negative `max_width`, an invalid size
 * or no installed face. */
size_t rmgui_font_fit(const char *text, size_t len, int pixel_size, int max_width);

/* rmgui_text_measure_fn over this font; `userdata` is ignored. With
 * `max_w` <= 0 it measures `text` as one line: *out_w = width, *out_h = line
 * height. With `max_w` > 0 it wraps `text` exactly as the painters do, with
 * rmgui_text_flow_line_prefix over rmgui_font_measure_prefix: *out_w is the
 * widest line clamped to `max_w`, *out_h the sum of the line heights (one
 * line for empty text). Returns 0, or -1 with the outputs unchanged for NULL
 * `text`/outputs, an invalid size, no installed face, or (with `max_w` > 0)
 * text of RMGUI_TEXT_MEASURE_CAP bytes or more. */
int rmgui_font_measure_layout(void *userdata, const char *text, int font_px,
                          int max_w, int *out_w, int *out_h);
/* rmgui_text_prefix_fn over this font; `userdata` is ignored. Writes the
 * width of `text[start, end)` and the line height. `storage` is a zeroed
 * rmgui_text_prefix_cursor_t (text.h); successive calls with one cursor must
 * pass the same `text`, `length`, `start` and `font_px` and a
 * non-decreasing `end`, and cost only the bytes `end` advanced. Returns 0,
 * or -1 for NULL arguments, `start > end`, `end > length`, a cursor reused
 * against different arguments or a retreating `end`, an invalid size or no
 * installed face. `text` must stay unchanged while the cursor is in use. */
int rmgui_font_measure_prefix(void *userdata, const char *text, size_t length,
                          size_t start, size_t end, int font_px, void *storage,
                          int *out_w, int *out_h);

/* Paints the NUL-terminated `text` with its line box's top-left at logical
 * (x, y) — mapped through RMGUI_FB_SCALE(fb) — in color (r, g, b) at
 * coverage-scaled opacity `a`, blended over the framebuffer and clipped to
 * it. Nothing is drawn for a NULL framebuffer or text, `a` == 0, an invalid
 * size or no installed face. */
void rmgui_font_draw(rmgui_fb_t *fb, int x, int y, const char *text,
                 int pixel_size, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
/* rmgui_font_draw at the size round(pixel_size * scale) (at least 1),
 * clipped also to the half-open logical rectangle (clip_x, clip_y, clip_w,
 * clip_h). At scale 1.0 the size is `pixel_size` exactly. Nothing is drawn
 * for an empty clip or a non-positive or overflowing scale (the latter two
 * count a diagnostic). */
void rmgui_font_draw_scaled_clipped(
    rmgui_fb_t *fb, int x, int y, const char *text, int pixel_size,
    double scale, int clip_x, int clip_y, int clip_w, int clip_h,
    uint8_t r, uint8_t g, uint8_t b, uint8_t a);

#endif /* RMGUI_FONT_H */
