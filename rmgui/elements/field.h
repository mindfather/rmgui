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
#include "draw_target.h"
#include "host.h"
#include "text_shape.h"

/* One undo record. Private offsets describe removed bytes followed by inserted
 * bytes in its caller-owned storage slot. */
typedef struct {
    uint32_t at, removed, inserted, caret, anchor, after_caret, after_anchor;
} rmgui_field_edit_t;

/* Caller-owned history ring, zero-initialized before attachment to one field.
 * records has capacity entries; bytes has capacity * stride bytes (the host
 * checks that product). Each edit needs removed+inserted <= stride. Full rings
 * overwrite the oldest record; oversized edits succeed but clear history.
 * Adjacent typing and same-direction deletions coalesce until navigation,
 * selection, composition, a command or focus change. Undo followed by a new
 * edit discards redo. Host changes via adopt/bind clear the history. */
typedef struct {
    rmgui_field_edit_t *records;
    char *bytes;
    size_t capacity, stride, first, count, applied;
    unsigned coalesce;
} rmgui_field_history_t;

/* Direct editing commands; shortcut CHAR keys use ASCII A/C/V/X/Y/Z with CTRL
 * or META (SHIFT+Z redoes). Letter case is ignored. */
typedef enum {
    RMGUI_FIELD_COMMAND_COPY, RMGUI_FIELD_COMMAND_CUT,
    RMGUI_FIELD_COMMAND_PASTE, RMGUI_FIELD_COMMAND_SELECT_ALL,
    RMGUI_FIELD_COMMAND_UNDO, RMGUI_FIELD_COMMAND_REDO
} rmgui_field_command_t;

/* Type-imposed byte ceiling (terminator excluded). A field of N newline bytes
 * owns N+1 rows; uint16_t row counts and the reserved caret-row sentinel
 * therefore permit at most UINT16_MAX-1 bytes, regardless of caller storage. */
#define RMGUI_FIELD_CAPACITY_MAX (UINT16_MAX - 1u)

/* Most rows a field shows at once; a taller content box leaves the rows below
 * this count empty and scrolls instead. */
#define RMGUI_FIELD_VISIBLE_MAX 32

/* Rows a layout retains: the visible window, the row above it and a short
 * lookahead that lets an edit's reflow stop as soon as the wrap converges. */
#define RMGUI_FIELD_ROWS_CAP (RMGUI_FIELD_VISIBLE_MAX + 4)

/* Caret visibility for one paint: the host owns the blink decision. */
typedef enum { RMGUI_FIELD_CARET_HIDDEN, RMGUI_FIELD_CARET_SHOWN } rmgui_field_caret_t;

/* Which strip of the field an action button sits in: LEAD left of the text,
 * TRAIL right of it. */
typedef enum { RMGUI_FIELD_SLOT_LEAD = 0, RMGUI_FIELD_SLOT_TRAIL = 1 } rmgui_field_slot_t;

/* Most actions one field carries. */
#define RMGUI_FIELD_ACTION_MAX 8

/*
 * One action button inside the field's rect. `label` is host-owned,
 * NUL-terminated UTF-8, drawn on one row in the field's font; `slot` is a
 * rmgui_field_slot_t. needs_content 1: the action exists (laid out, painted,
 * hit) only while the text is not empty; 0: always.
 */
typedef struct {
    const char *label;
    uint8_t slot;
    uint8_t needs_content;
} rmgui_field_action_t;

/*
 * A field's action table: action[0, count), count <= RMGUI_FIELD_ACTION_MAX,
 * host-owned and read whenever the field is laid out or measured. Within a
 * strip actions sit in table order, left to right. A table with count above
 * the maximum, a NULL `action` with count > 0, a NULL label or a slot that is
 * not LEAD/TRAIL makes rmgui_field_layout fail and rmgui_field_measure
 * report {0,0}.
 */
typedef struct {
    const rmgui_field_action_t *action;
    uint8_t count;
} rmgui_field_actions_t;

/*
 * Retained state of one field. Zero-initialise before the first
 * rmgui_field_bind. `text` is host storage (NUL-terminated at `length`);
 * capacity/length/caret/anchor are bytes excluding the terminator.
 * Host configuration, written by the host at any time and kept by bind:
 *   hint: NUL-terminated UTF-8 painted in the placeholder colour while the
 *       text is empty (NULL: none); host-owned.
 *   multiline: 0 a one-line entry (ENTER submits); 1 a text area (ENTER
 *       inserts a line break, UP/DOWN move between rows, nothing submits
 *       from a key).
 *   actions: the action buttons inside the field (NULL: none); host-owned.
 *   Action chrome consults BUTTON/FACE; the embedded scrollbar follows the
 *   metrics' style and the field's skin binding. Action labels, caret and
 *   selection remain owned by the field.
 * host, history and scratch pointers/capacities are host configuration kept by
 * bind. Every other member is read-only except the DISABLED bit of
 * `states`; hosts never write the bytes of `text`.
 *   view_row, view_explicit: when view_explicit is 1 the window is pinned with
 *       view_row as its first row (a wheel or scrollbar gesture); any edit or
 *       caret key clears it and the window follows the caret again.
 *   capture: 0 none, 1 text drag, 2 scrollbar drag, 3 action press
 *       (`action` is its index).
 *   states: rmgui_style_states_t subset; HOVER/PRESSED/FOCUSED written by
 *       rmgui_field_input, DISABLED by the host.
 *   revision: bumped by every byte change so retained layouts detect edits.
 *   nav_x, nav_set: the column UP/DOWN keep (nav_set 1), from the caret
 *       offset where the first vertical move started; any other caret move or
 *       edit clears it.
 */
typedef struct {
    char *text;
    const char *hint;
    const rmgui_field_actions_t *actions;
    uint32_t capacity, length, caret, anchor, view_row;
    int nav_x;
    uint8_t view_explicit, capture, states, revision;
    uint8_t multiline, action, nav_set;
    const rmgui_host_t *host;
    rmgui_field_history_t *history;
    /* Host-owned non-aliasing scratch: preedit persists between calls; clipboard
     * scratch is used only by paste. Capacities exclude no terminator: these
     * buffers hold byte spans. NULL/zero storage refuses that feature. */
    char *preedit, *clipboard;
    size_t preedit_capacity, clipboard_capacity;
    size_t preedit_length, preedit_cursor, preedit_start, preedit_end;
    /* Explicit opt-in; NULL preserves the legacy measure/input/paint path.
     * Options and their workspace belong to this instance and stay immutable
     * until the next layout; after changing options, clear layout.valid.
     * bind preserves these pointers/capacities and resets affinity.
     * auxiliary_text_options owns an independent workspace for a nonempty hint
     * or IME preedit; it is required only while either is displayed.
     * selection_rects retains the visual union (including disjoint bidi pieces);
     * insufficient capacity refuses layout rather than truncating selection.
     * Neither workspace nor selection storage may alias another live field. */
    const rmgui_text_options_t *text_options;
    rmgui_text_affinity_t affinity;
    rmgui_rect_t *selection_rects;
    size_t selection_rect_capacity;
    const rmgui_text_options_t *auxiliary_text_options;
} rmgui_field_t;

/*
 * How a field's text is measured and sized. `font` is required: the font the
 * field wraps and places its caret with, borrowed by every layout produced
 * with these metrics (it must outlive them, and rmgui_field_input measures
 * with it); rmgui_field_paint draws with the same font. font_px and
 * line_height are > 0; min_rows >= 1 is the minimum visible row count;
 * scale_percent is 1..400 and sizes the scrollbar gutter in device pixels.
 * style is the snapshot the embedded scrollbar resolves from, the pointer a
 * host gives rmgui_scroll_t.style (NULL: the built-in): it sets the bar's
 * geometry (arrows, minimum thumb, track action, repeat timing) and metrics,
 * and colours come from the field's resolved style and skin binding. It is
 * borrowed like font and must outlive the layouts produced with these
 * metrics; a layout re-lays itself when the pointer changes.
 * max_rows >= 0 is read by rmgui_field_measure only: 0 sizes the field at
 * min_rows; > 0 lets the measured height follow the rows the text wraps to,
 * between min_rows and min(max_rows, RMGUI_FIELD_VISIBLE_MAX) (never below
 * min_rows).
 */
typedef struct {
    const rmgui_font_t *font;
    int font_px, line_height, min_rows, scale_percent, max_rows;
    const rmgui_style_snapshot_t *style;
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
 *   content: the text column the rows flow in: the content box the layout
 *   was computed for, less the action strips;
 *   action[i]: the rect of the field's action i, {0,0,0,0} while that action
 *   does not exist (needs_content with an empty text) and for i >= count.
 * Every other member is private bookkeeping.
 */
typedef struct {
    rmgui_field_metrics_t metrics;
    const char *text;
    rmgui_rect_t box, content;
    rmgui_rect_t action[RMGUI_FIELD_ACTION_MAX];
    rmgui_scroll_t bar;
    rmgui_field_row_t row[RMGUI_FIELD_ROWS_CAP];
    uint32_t length, caret, anchor, view_row;
    int wrap_w, caret_x, caret_y, sel_x0, sel_x1;
    uint16_t rows, first, visible, base, count, tail;
    uint16_t caret_row;
    uint8_t revision, valid, view_explicit, caret_in_view, has_bar;
    /* Shaped results borrow the per-instance workspaces above. Selection
     * rectangles are in shaped coordinates (font_px + 2 line spacing);
     * paint maps them to metrics.line_height and the scrolled text origin. */
    rmgui_text_shaped_t shaped, shaped_aux;
    const rmgui_text_options_t *text_options, *auxiliary_text_options;
    rmgui_text_affinity_t affinity;
    rmgui_rect_t *selection_rects;
    size_t selection_rect_capacity, selection_rect_count;
    uint16_t shaped_full_rows;
} rmgui_field_layout_t;

/*
 * Bind host storage of `capacity` bytes plus one terminator byte and adopt
 * its current NUL-terminated contents (scanned up to `capacity`); the caret
 * lands at the end, no selection, view follows the caret, states cleared;
 * hint, multiline, actions, host, history and scratch configuration are kept;
 * history and preedit contents are cleared.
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
 * Insert the longest well-formed, NUL-free UTF-8 prefix of text[0, bytes)
 * that fits the capacity at the caret, replacing the selection: the host's
 * edit (an action inserting a glyph, a paste), the same edit a TEXT event
 * makes. The caret lands after the inserted bytes and the view follows it;
 * the layout re-wraps at its next rmgui_field_layout. Returns the bytes
 * inserted: 0, field unchanged, when self is unbound, text is NULL or no
 * byte of it fits.
 */
size_t rmgui_field_insert(rmgui_field_t *self, const char *text, size_t bytes);

/* Apply a direct command; 0 on success, -1 on missing service/storage, empty
 * undo/redo, invalid command, or clipboard refusal. Refusal leaves the field
 * unchanged. Paste is all-or-nothing and validates UTF-8. Copy/cut require a
 * nonempty selection. Re-layout before painting after a successful command.
 * Attached history and host records are borrowed; never allocated internally. */
int rmgui_field_command(rmgui_field_t *self, rmgui_field_command_t command);

/*
 * Bring `layout` up to date with `self`, `metrics` and the field's content box
 * (its rect inset by rmgui_paint_face_inset for RMGUI_STYLE_CLASS_TEXT_FIELD). When
 * nothing changed it returns without measuring; a caret or view change
 * re-measures one caret span; content-width, metrics or external text changes
 * re-wrap the text.
 * Actions: each existing action is a button one line_height high at the top
 * of the content box, its label's width plus half a line height wide; LEAD
 * buttons line up from the box's left edge, TRAIL buttons end at its right
 * edge, and a quarter line height separates neighbouring buttons and each
 * strip from the text column between them. An edit that adds or removes a
 * needs_content action re-lays the strips and re-wraps.
 * Rows wrap at the text column's width, or at that width minus the
 * scale_percent-rounded scrollbar gutter when the text overflows the visible
 * rows at full width; the text is never truncated. Returns 0, or -1 (layout
 * unchanged) for NULL arguments, an unbound self, invalid metrics, an invalid
 * action table, or a measurement the metrics' font refuses (a font holding
 * no face).
 * With text_options, bidi -> fallback -> shaper supplies every row, width and
 * caret. Caller workspace must fit the whole text, every glyph and every row;
 * selection storage must fit its complete visual union. Refusal leaves the
 * output layout struct unchanged. Shaping may invalidate borrowed workspace
 * on entry, including on refusal: check the return value and do not use a
 * previously borrowed shaped result after a refused shaping attempt.
 */
int rmgui_field_layout(const rmgui_field_t *self, const rmgui_field_metrics_t *metrics,
                       rmgui_rect_t content, rmgui_field_layout_t *layout);

/*
 * Outer size: the TEXT_FIELD face inset on every side around one caret
 * column plus every action of `self` (as laid out with a non-empty text)
 * horizontally, and rows of line_height vertically: min(min_rows,
 * RMGUI_FIELD_VISIBLE_MAX) rows, or with max_rows > 0 and `layout` current
 * for `self` (rmgui_field_layout or rmgui_field_input since the last byte
 * change) the rows the text wraps to at the layout's text column without a
 * scrollbar gutter, clamped to [min_rows, min(max_rows,
 * RMGUI_FIELD_VISIBLE_MAX)]. `self` and `layout` may be NULL (no actions,
 * min_rows). {0,0} for a NULL rs or metrics, an invalid line_height, min_rows
 * or max_rows, an invalid action table, or a measurement the font refuses.
 */
rmgui_size_t rmgui_field_measure(const rmgui_style_resolved_t *rs,
                                 const rmgui_field_metrics_t *metrics,
                                 const rmgui_field_t *self, const rmgui_field_layout_t *layout);

/*
 * Paint the face and border of `rect`, then the visible rows in `font`,
 * selection (inverted pixels), caret (when `caret` is SHOWN and the caret
 * row is in view), scrollbar and action buttons from `layout`. An empty text
 * with a hint paints the hint on the first row in rs->text_placeholder. An
 * action is outlined in the border colour with its label centred in the
 * text colour, filled with the border colour while it is pressed with the
 * pointer over it. Background, border, text/caret and placeholder colours
 * come from `rs` (resolved for TEXT_FIELD and its state); text size comes
 * from the layout's metrics. Nothing outside rect ∩ clip ∩ framebuffer is
 * touched.
 * When `layout` is not current for `self`, or `font` is not the font of the
 * layout's metrics, only the face is painted.
 * With text_options, explicitly call
 * rmgui_text_shape_prepare_to(&layout->shaped, target) after layout/input and
 * before painting; also prepare layout->shaped_aux when its length is nonzero
 * (hint or preedit). Preparation may allocate the CPU raster cache; painting
 * never does. Cache eviction requires preparation again. Shaped mode never
 * substitutes legacy text drawing. Hint/preedit use auxiliary_text_options.
 */
void rmgui_field_paint(rmgui_fb_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                       rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_field_t *self,
                       const rmgui_field_layout_t *layout, rmgui_field_caret_t caret);

/* Explicit destination field paint. Selection records ordered RGB inversion
 * with alpha unchanged. Text must be prepared and skins immutable through
 * submit/discard. No allocation; failures latch on the stream. */
void rmgui_field_paint_to(rmgui_target_t *, rmgui_font_t *,
                          const rmgui_style_resolved_t *, rmgui_rect_t,
                          rmgui_rect_t, const rmgui_field_t *,
                          const rmgui_field_layout_t *, rmgui_field_caret_t);

/*
 * Apply one event to the field whose arranged rect is `rect`, keeping `layout`
 * current (an edit re-wraps only the rows it affects).
 *   TEXT: inserts the longest well-formed UTF-8 prefix without NUL that fits,
 *     replacing the selection -> CHANGE (value 0) when bytes changed.
 *   KEY SPACE inserts " "; BACKSPACE/DELETE remove the selection or one
 *     codepoint -> CHANGE when bytes changed; LEFT/RIGHT move one codepoint and
 *     HOME/END to the text edges, SHIFT extends the selection; ESCAPE drops
 *     the selection -> CANCEL. ENTER: SUBMIT in a one-line field; in a
 *     multiline field it inserts "\n" -> CHANGE. UP/DOWN in a multiline field
 *     move the caret to the codepoint boundary nearest the kept column on the
 *     row above/below (the text start from the first row, its end from the
 *     last), SHIFT extending; a one-line field leaves them unconsumed. Other
 *     keys: consumed = 0.
 *   CTRL/ALT LEFT/RIGHT moves by words, SHIFT extending; CTRL/ALT
 *     BACKSPACE/DELETE removes that span. ALT HOME/END moves to the current
 *     newline-delimited paragraph edge; unmodified HOME/END retains text-edge
 *     motion. ASCII/Latin letters, digits and underscore form word runs;
 *     whitespace and punctuation form separate runs; CJK/other scripts are
 *     single-codepoint words. CHAR CTRL/META shortcuts invoke commands above.
 *   COMPOSITION: copy valid UTF-8 and byte-boundary cursor/selection into
 *     caller preedit storage; refuse invalid/oversized input unchanged.
 *     Paint it inline underlined on the caret row, clipped horizontally;
 *     committed wrap stays unchanged until TEXT. ESC/focus loss cancels it.
 *     Shaped fields require independent auxiliary_text_options workspace and
 *     preparation of shaped_aux; preedit cursor/selection remain logical bytes.
 *     Shaped LEFT/RIGHT follow text_options->caret_policy (AUTO visual in RTL),
 *     retain boundary affinity, and skip ligature interiors. UP/DOWN preserve
 *     the visual column; editing/accessibility offsets remain logical bytes.
 *     A primary double-click selects a word, triple-click a paragraph;
 *     shift-click keeps the selection anchor.
 *   host: request TEXT cursor over the enabled text region and report the
 *     current caret rectangle to the optional text_input_rect callback.
 *   POINTER_PRESS inside: on an action, presses it and captures (RELEASE
 *     inside the same action -> ACTION, value its index in the table;
 *     elsewhere it is dropped); otherwise places the caret (or drags the
 *     scrollbar) and captures; MOVE while captured extends the selection;
 *     RELEASE ends it.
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
 * Advance a held scrollbar arrow by dt_ms (rmgui_scroll_step's countdown and
 * catch-up), moving the window one row per repeat and keeping `layout`
 * current. A press on an arrow moves one row at once through
 * rmgui_field_input; a host that wants hold-to-repeat calls this each frame
 * while the field's capture is 2. Returns 1 when the window moved, otherwise
 * 0 (also for NULL arguments, a stale layout, dt_ms 0 or no held arrow).
 */
int rmgui_field_step(rmgui_field_t *self, rmgui_field_layout_t *layout, uint16_t dt_ms);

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

/* Edits animated at once; a further edit retires the oldest. A deletion's
 * ghost also retires the previous deletion's ghost, so at most one ghost
 * animates at a time; insertions are retired by age and capacity only. */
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
 * animating, glyph[0, count), of which at most one is a ghost; every other
 * member is private bookkeeping.
 */
typedef struct {
    rmgui_field_glyph_t glyph[RMGUI_FIELD_GLYPHS_CAP];
    const char *text;
    uint32_t length;
    uint8_t count, revision, caret_after_ghost;
} rmgui_field_glyphs_t;

/*
 * rmgui_field_input, and when the event changed the field's bytes, record
 * that edit in `glyphs` at age 0: the inserted bytes, and the deleted bytes
 * when there are at most RMGUI_FIELD_GLYPHS_GHOST_CAP of them and none is
 * '\n' (a deletion joining rows vanishes at once). A recorded ghost retires
 * the record's earlier ghost. Recorded spans follow later recorded edits;
 * an edit inside or across a span retires it. NULL glyphs, self, layout or
 * in yields an all-zero result and changes nothing.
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
 * right by the width those glyphs still occupy. The caret at their byte
 * paints at their right edge when it stood after them before the deletion
 * (BACKSPACE, or a selection deleted or replaced with the caret at its
 * end), else left of them. Nothing outside rect ∩ clip ∩ framebuffer is
 * touched.
 * With text_options the same static shaped text, selection and caret are
 * painted regardless of glyph records/mode: motion is reduced deliberately,
 * never mixing legacy glyph records with shaped clusters.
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
 * A label's text as painted: the well-formed UTF-8 text[0, length),
 * coloured by runs[0, run_count) in order from byte 0, and by `color` past
 * the last run (every byte when run_count is 0). Run ends fall on codepoint
 * boundaries. `text` may be NULL when length is 0,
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
 * gave them and retire the record's earlier ghost, recorded spans follow
 * the edit or retire when it reaches into them, and a full record retires
 * its oldest edit. A record whose `length` is not before->length is
 * discarded first; texts with equal bytes record nothing. `before` and
 * `after` may share storage while before's bytes are unchanged (an
 * in-place append). 0; -1, record unchanged, when glyphs is NULL or either
 * text breaks rmgui_label_text_t's pointer contract.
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
 * font_px < 1 or a label breaking rmgui_label_text_t's pointer contract
 * paints nothing.
 */
void rmgui_label_glyphs_paint(rmgui_fb_t *fb, rmgui_font_t *font, rmgui_rect_t rect,
                              rmgui_rect_t clip, int font_px, int wrap_w,
                              const rmgui_label_text_t *label, const rmgui_label_glyphs_t *glyphs,
                              rmgui_field_glyphs_mode_t mode);

/* Explicit destination animated field paint, including ordered RGB inversion.
 * Prepare every drawn size, hint, action and ghost glyph before RECORD. */
void rmgui_field_glyphs_paint_to(rmgui_target_t *, rmgui_font_t *,
                                 const rmgui_style_resolved_t *, rmgui_rect_t,
                                 rmgui_rect_t, const rmgui_field_t *,
                                 const rmgui_field_layout_t *, rmgui_field_caret_t,
                                 const rmgui_field_glyphs_t *, rmgui_field_glyphs_mode_t);
/* Explicit destination label animation. Prepare current/ghost glyphs at every
 * emitted size before RECORD; no allocation and stream failures latch. */
void rmgui_label_glyphs_paint_to(rmgui_target_t *, rmgui_font_t *, rmgui_rect_t,
                                 rmgui_rect_t, int, int, const rmgui_label_text_t *,
                                 const rmgui_label_glyphs_t *, rmgui_field_glyphs_mode_t);

#endif /* RMGUI_FIELD_H */
