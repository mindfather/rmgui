/* field.h — the editable text field element: a caller-owned byte buffer, its
 * caret/selection/view state, a retained wrap layout, the painter and the one
 * input function; and the animated label, which shares the field's glyph
 * motion. All geometry is in logical framebuffer pixels; all byte
 * offsets are UTF-8 boundaries into the bound buffer. */
#ifndef RMGUI_FIELD_H
#define RMGUI_FIELD_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "input.h"
#include "scroll.h"
#include "style.h"
#include "text.h"

/* Largest usable capacity in bytes (terminator excluded): every text the field
 * can hold is accepted by the bounded text flow. */
#define RMGUI_FIELD_CAPACITY_MAX (RMGUI_TEXT_MEASURE_CAP - 1)

/* Most rows a field shows at once; a taller content box leaves the rows below
 * this count empty and scrolls instead. */
#define RMGUI_FIELD_VISIBLE_MAX 32

/* Rows a layout retains: the visible window, the row above it and a short
 * lookahead that lets an edit's reflow stop as soon as the wrap converges. */
#define RMGUI_FIELD_ROWS_CAP (RMGUI_FIELD_VISIBLE_MAX + 4)

/* Caret visibility for one paint: the host owns the blink decision. */
typedef enum { RMGUI_FIELD_CARET_HIDDEN, RMGUI_FIELD_CARET_SHOWN } rmgui_field_caret_t;

/*
 * Retained state of one field. Zero-initialise before the first
 * rmgui_field_bind. `text` is host storage (NUL-terminated at `length`);
 * capacity/length/caret/anchor are bytes excluding the terminator. Hosts read
 * every field; they write only the DISABLED bit of `states` and never the
 * bytes of `text`.
 *   view_row, view_explicit: when view_explicit is 1 the window is pinned with
 *       view_row as its first row (a wheel or scrollbar gesture); any edit or
 *       caret key clears it and the window follows the caret again.
 *   capture: 0 none, 1 text drag, 2 scrollbar drag.
 *   states: rmgui_style_states_t subset; HOVER/PRESSED/FOCUSED written by
 *       rmgui_field_input, DISABLED by the host.
 *   revision: bumped by every byte change so retained layouts detect edits.
 */
typedef struct {
    char *text;
    uint32_t capacity, length, caret, anchor, view_row;
    uint8_t view_explicit, capture, states, revision;
} rmgui_field_t;

/*
 * How a field's text is measured and sized. `font` is required: the font the
 * field wraps and places its caret with, borrowed by every layout produced
 * with these metrics (it must outlive them, and rmgui_field_input measures
 * with it); rmgui_field_paint draws with the same font. font_px and
 * line_height are > 0; min_rows >= 1 is the minimum visible row count;
 * scale_percent is 1..400 and sizes the scrollbar gutter in device pixels.
 */
typedef struct {
    const rmgui_font_t *font;
    int font_px, line_height, min_rows, scale_percent;
} rmgui_field_metrics_t;

/* One wrapped row: bytes [start, end) are drawn; `width` is their pixel width. */
typedef struct { uint16_t start, end; int width; } rmgui_field_row_t;

/*
 * The retained wrap/scroll layout of one field, produced by rmgui_field_layout
 * and kept current by rmgui_field_input. Zero-initialise before first use; keep
 * one per field and give the same record to layout, input and paint.
 * Public outputs (read-only for hosts):
 *   rows: rows the whole text wraps to (>= 1); visible: rows the box shows;
 *   first: first visible row; wrap_w: wrap width after the scrollbar gutter;
 *   has_bar: 1 when rows > visible and the gutter carries `bar`;
 *   caret_in_view: 1 when the caret row is painted; caret_x/caret_y: caret
 *   offset from content.x/content.y (meaningful only when caret_in_view);
 *   content: the content box the layout was computed for.
 * Every other member is private bookkeeping.
 */
typedef struct {
    rmgui_field_metrics_t metrics;
    const char *text;
    rmgui_rect_t content;
    rmgui_scroll_t bar;
    rmgui_field_row_t row[RMGUI_FIELD_ROWS_CAP];
    uint32_t length, caret, anchor, view_row;
    int wrap_w, caret_x, caret_y, sel_x0, sel_x1;
    uint16_t rows, first, visible, base, count, tail;
    uint16_t caret_row;
    uint8_t revision, valid, view_explicit, caret_in_view, has_bar;
} rmgui_field_layout_t;

/*
 * Bind host storage of `capacity` bytes plus one terminator byte and adopt
 * its current NUL-terminated contents (scanned up to `capacity`); the caret
 * lands at the end, no selection, view follows the caret, states cleared.
 * Returns 0, or -1 (self unchanged) when self or storage is NULL, capacity is
 * 0 or above RMGUI_FIELD_CAPACITY_MAX, or the contents are not well-formed
 * UTF-8.
 */
int rmgui_field_bind(rmgui_field_t *self, char *storage, size_t capacity);

/*
 * Replace the whole text with `length` bytes of `text` (a program value, a
 * restored draft). Caret and anchor are clamped to the new text; changed
 * bytes also unpin the view. Returns 0, or -1 (self unchanged) when self is
 * unbound, text is NULL with length > 0, length exceeds the capacity, or the
 * bytes contain NUL or are not well-formed UTF-8.
 */
int rmgui_field_adopt(rmgui_field_t *self, const char *text, size_t length);

/* 0 with the ordered UTF-8 bounds of the selection in *start and *end (either
 * may be NULL) when a non-empty span is selected; -1 otherwise (unbound, NULL
 * self, or an empty selection), outputs untouched. */
int rmgui_field_selection(const rmgui_field_t *self, size_t *start, size_t *end);

/* Select the whole text (anchor 0, caret at the end). No-op when unbound. */
void rmgui_field_select_all(rmgui_field_t *self);

/*
 * Bring `layout` up to date with `self`, `metrics` and the field's content box
 * (its rect inset by rmgui_paint_face_inset for RMGUI_STYLE_CLASS_TEXT_FIELD). When
 * nothing changed it returns without measuring; a caret or view change
 * re-measures one caret span; content-width, metrics or external text changes
 * re-wrap the text. Rows wrap at content.w, or at content.w minus the
 * scale_percent-rounded scrollbar gutter when the text overflows the visible
 * rows at full width; the text is never truncated. Returns 0, or -1 (layout
 * unchanged) for NULL arguments, an unbound self, invalid metrics, or a
 * measurement the metrics' font refuses (a font holding no face).
 */
int rmgui_field_layout(const rmgui_field_t *self, const rmgui_field_metrics_t *metrics,
                       rmgui_rect_t content, rmgui_field_layout_t *layout);

/* Minimum outer size: min(metrics->min_rows, RMGUI_FIELD_VISIBLE_MAX) rows plus
 * the TEXT_FIELD face inset vertically, one caret column plus the inset
 * horizontally. {0,0} for NULL arguments or an invalid line_height/min_rows. */
rmgui_size_t rmgui_field_measure(const rmgui_style_resolved_t *rs,
                                 const rmgui_field_metrics_t *metrics);

/*
 * Paint the face and border of `rect`, then the visible rows in `font`,
 * selection (inverted pixels), caret (when `caret` is SHOWN and the caret
 * row is in view) and scrollbar from `layout`. Background, border and
 * text/caret colours come from `rs` (resolved for TEXT_FIELD and its state);
 * text size comes from the layout's metrics. Nothing outside rect ∩ clip ∩
 * framebuffer is touched.
 * When `layout` is not current for `self`, or `font` is not the font of the
 * layout's metrics, only the face is painted.
 */
void rmgui_field_paint(rmgui_fb_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                       rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_field_t *self,
                       const rmgui_field_layout_t *layout, rmgui_field_caret_t caret);

/*
 * Apply one event to the field whose arranged rect is `rect`, keeping `layout`
 * current (an edit re-wraps only the rows it affects).
 *   TEXT: inserts the longest well-formed UTF-8 prefix without NUL that fits,
 *     replacing the selection -> CHANGE (value 0) when bytes changed.
 *   KEY SPACE inserts " "; BACKSPACE/DELETE remove the selection or one
 *     codepoint -> CHANGE when bytes changed; LEFT/RIGHT move one codepoint and
 *     HOME/END to the text edges, SHIFT extends the selection; ENTER -> SUBMIT;
 *     ESCAPE drops the selection -> CANCEL. Other keys: consumed = 0.
 *   POINTER_PRESS inside: places the caret (or drags the scrollbar) and
 *     captures; MOVE while captured extends the selection; RELEASE ends it.
 *   WHEEL inside: scrolls one row per `notches_y`, consumed only when it
 *     moved; `notches_x` is ignored.
 *   FOCUS_IN/FOCUS_OUT: set/clear FOCUSED.
 * While DISABLED only HOVER, FOCUSED and wheel scrolling respond; an inside
 * PRESS reports REFUSED (value 0, consumed 1, captured 0), others report
 * NONE. NULL self/layout/in yields an all-zero result.
 */
rmgui_input_result_t rmgui_field_input(rmgui_field_t *self, rmgui_field_layout_t *layout,
                                       rmgui_rect_t rect, const rmgui_input_t *in);

/*
 * Glyph motion: a caller-owned record of a field's most recent edits that
 * rmgui_field_glyphs_paint animates. Only edits made through
 * rmgui_field_glyphs_input are recorded; the record describes the field
 * exactly as that call left it, and any other change to the field's bytes
 * (rmgui_field_adopt, rmgui_field_bind, rmgui_field_input) makes it stale:
 * a stale record paints nothing extra and the next recording call discards
 * it.
 */

/* How rmgui_field_glyphs_paint shows an insertion. A deletion is wiped out
 * in either mode: the deleted glyphs stay drawn where they were, shrinking
 * from the right while the text after them closes the gap. */
typedef enum {
    RMGUI_FIELD_GLYPHS_WIPE, /* inserted glyphs fade in behind a soft edge moving left to right */
    RMGUI_FIELD_GLYPHS_LAND  /* inserted glyphs start larger and settle to size */
} rmgui_field_glyphs_mode_t;

/* Milliseconds an insertion takes to reveal under RMGUI_FIELD_GLYPHS_WIPE. */
#define RMGUI_FIELD_GLYPHS_WIPE_MS 200

/* Milliseconds an insertion takes to settle under RMGUI_FIELD_GLYPHS_LAND. */
#define RMGUI_FIELD_GLYPHS_LAND_MS 180

/* Milliseconds a deletion's gap takes to close, in either mode. */
#define RMGUI_FIELD_GLYPHS_ERASE_MS 140

/* Milliseconds from an edit until its glyphs rest at their static paint in
 * either mode: the longest of the three durations above. */
#define RMGUI_FIELD_GLYPHS_DURATION_MS 200

/* Edits animated at once; a further edit retires the oldest. */
#define RMGUI_FIELD_GLYPHS_CAP 8

/* Longest deletion, in bytes, whose glyphs are kept for the wipe-out; a
 * longer deletion, or one removing a '\n', vanishes at once. */
#define RMGUI_FIELD_GLYPHS_GHOST_CAP 32

/* One recorded edit: inserted bytes [at, at + length) of the current text,
 * age_ms < RMGUI_FIELD_GLYPHS_DURATION_MS, or (ghost_length > 0, length 0)
 * deleted bytes ghost[0, ghost_length) drawn at byte `at`,
 * age_ms < RMGUI_FIELD_GLYPHS_ERASE_MS. */
typedef struct {
    uint32_t at, length;
    uint16_t age_ms;
    uint8_t ghost_length;
    char ghost[RMGUI_FIELD_GLYPHS_GHOST_CAP];
} rmgui_field_glyph_t;

/*
 * The glyph motion of one field. Zero-initialise before first use (a zeroed
 * record animates nothing). Hosts read `count` and the edits still
 * animating, glyph[0, count), whose ghosts are listed in text order; every
 * other member is private bookkeeping.
 */
typedef struct {
    rmgui_field_glyph_t glyph[RMGUI_FIELD_GLYPHS_CAP];
    const char *text;
    uint32_t length;
    uint8_t count, revision;
} rmgui_field_glyphs_t;

/*
 * rmgui_field_input, and when the event changed the field's bytes, record
 * that edit in `glyphs` at age 0: the inserted bytes, and the deleted bytes
 * when there are at most RMGUI_FIELD_GLYPHS_GHOST_CAP of them and none is
 * '\n' (a deletion joining rows vanishes at once). Recorded spans follow
 * later recorded edits; an edit inside or across a span retires it. NULL
 * glyphs, self, layout or in yields an all-zero result and changes nothing.
 */
rmgui_input_result_t rmgui_field_glyphs_input(rmgui_field_glyphs_t *glyphs, rmgui_field_t *self,
                                              rmgui_field_layout_t *layout, rmgui_rect_t rect,
                                              const rmgui_input_t *in);

/* Age every recorded edit by `dt_ms` and retire insertions reaching
 * RMGUI_FIELD_GLYPHS_DURATION_MS and deletions reaching
 * RMGUI_FIELD_GLYPHS_ERASE_MS. Steps compose: step(a) then step(b) leaves
 * the record step(a + b) does. 1 when the record changed, 0 when nothing
 * was animating or glyphs is NULL. */
int rmgui_field_glyphs_step(rmgui_field_glyphs_t *glyphs, uint32_t dt_ms);

/* 1 while an edit is recorded (count > 0: a step still changes the record),
 * else 0 (also for NULL). */
int rmgui_field_glyphs_is_moving(const rmgui_field_glyphs_t *glyphs);

/*
 * rmgui_field_paint with the recorded edits animated in `mode` by their age.
 * Rows holding no animating glyph paint exactly as rmgui_field_paint; with
 * nothing animating, or a stale or NULL `glyphs`, or a mode outside
 * rmgui_field_glyphs_mode_t, every byte equals rmgui_field_paint's. On a
 * row holding deleted glyphs, the text, selection and caret after them move
 * right by the width those glyphs still occupy; the caret at their byte stays
 * left of them. Nothing outside rect ∩ clip ∩ framebuffer is touched.
 */
void rmgui_field_glyphs_paint(rmgui_fb_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                              rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_field_t *self,
                              const rmgui_field_layout_t *layout, rmgui_field_caret_t caret,
                              const rmgui_field_glyphs_t *glyphs, rmgui_field_glyphs_mode_t mode);

/*
 * Animated label: the glyph motion above for text a host paints without a
 * field. The host reports each change of the label's text to
 * rmgui_label_glyphs_note, steps the record with its clock, and paints the
 * label through rmgui_label_glyphs_paint, which animates the recorded edits
 * as rmgui_field_glyphs_paint does (same modes, durations and bounds) while
 * every glyph, moving or deleted, keeps the colour of its styled run.
 */

/* One styled run of a label: the next `length` bytes of its text drawn in
 * `color`. */
typedef struct {
    uint32_t length;
    rmgui_color_t color;
} rmgui_label_run_t;

/*
 * A label's text as painted: the well-formed UTF-8 text[0, length), length <
 * RMGUI_TEXT_MEASURE_CAP, coloured by runs[0, run_count) in order from byte
 * 0, and by `color` past the last run (every byte when run_count is 0). Run
 * ends fall on codepoint boundaries. `text` may be NULL when length is 0,
 * `runs` when run_count is 0.
 */
typedef struct {
    const char *text;
    uint32_t length;
    const rmgui_label_run_t *runs;
    uint32_t run_count;
    rmgui_color_t color;
} rmgui_label_text_t;

/*
 * The glyph motion of one label. Zero-initialise before first use (a zeroed
 * record animates nothing). Hosts read `count`, the edits still animating,
 * glyph[0, count), listed as rmgui_field_glyphs_t lists them, the colours
 * ghost_color[i][0, glyph[i].ghost_length) the bytes of ghost i had, and
 * `length`, the byte length of the text the record describes; every other
 * byte is private bookkeeping.
 */
typedef struct {
    rmgui_field_glyph_t glyph[RMGUI_FIELD_GLYPHS_CAP];
    rmgui_color_t ghost_color[RMGUI_FIELD_GLYPHS_CAP][RMGUI_FIELD_GLYPHS_GHOST_CAP];
    uint32_t length;
    uint8_t count;
} rmgui_label_glyphs_t;

/*
 * Record the change of a label's text from `before` to `after` at age 0, as
 * the one replacement between their longest common prefix and, after it,
 * their longest common suffix, both ending on codepoint boundaries. The
 * edit is recorded as rmgui_field_glyphs_input records a field's: inserted
 * bytes animate, deleted bytes keep their glyphs (at most
 * RMGUI_FIELD_GLYPHS_GHOST_CAP bytes, none '\n') in the colours `before`
 * gave them, recorded spans follow the edit or retire when it reaches into
 * them, and a full record retires its oldest edit. A record whose `length`
 * is not before->length is discarded first; texts with equal bytes record
 * nothing. `before` and `after` may share storage while before's bytes are
 * unchanged (an in-place append). 0; -1, record unchanged, when glyphs is
 * NULL or either text breaks rmgui_label_text_t's contract on its pointers
 * or length.
 */
int rmgui_label_glyphs_note(rmgui_label_glyphs_t *glyphs, const rmgui_label_text_t *before,
                            const rmgui_label_text_t *after);

/* rmgui_field_glyphs_step for a label's record: ages every edit by `dt_ms`,
 * with the same retirement and the same composition (step(a) then step(b)
 * leaves the record step(a + b) does). 1 when the record changed, 0 when
 * nothing was animating, dt_ms is 0 or glyphs is NULL. */
int rmgui_label_glyphs_step(rmgui_label_glyphs_t *glyphs, uint32_t dt_ms);

/* 1 while an edit is recorded (count > 0), else 0 (also for NULL). */
int rmgui_label_glyphs_is_moving(const rmgui_label_glyphs_t *glyphs);

/*
 * Paint `label` at `font_px` with its first line box's top-left at
 * (rect.x, rect.y), writing only pixels inside rect ∩ clip. Rows are broken
 * as rmgui_paint_paragraph breaks them at flow width `wrap_w` (0: rows end
 * only at newlines), one rmgui_font_line_height(font_px) apart; rows below
 * rect ∩ clip are not broken. Each row draws every longest span of one
 * colour at rect.x plus the width of the row's bytes before it. That is the
 * static paint, which every row holding no recorded edit shows, and every
 * row shows with a NULL or zeroed `glyphs`, a record whose `length` is not
 * label->length, or a mode outside rmgui_field_glyphs_mode_t: for a label of
 * one colour it equals, byte for byte, rmgui_paint_paragraph of a TEXT node
 * with this rect and clip, text_x rect.x, text_y rect.y and flow_w wrap_w.
 * A row holding recorded edits animates them in `mode` by their age as
 * rmgui_field_glyphs_paint does, each glyph in the colour of its run and
 * each deleted glyph in the colour it was recorded with. NULL fb or font,
 * font_px < 1 or a label breaking rmgui_label_text_t's contract on its
 * pointers or length paints nothing.
 */
void rmgui_label_glyphs_paint(rmgui_fb_t *fb, rmgui_font_t *font, rmgui_rect_t rect,
                              rmgui_rect_t clip, int font_px, int wrap_w,
                              const rmgui_label_text_t *label, const rmgui_label_glyphs_t *glyphs,
                              rmgui_field_glyphs_mode_t mode);

#endif /* RMGUI_FIELD_H */
