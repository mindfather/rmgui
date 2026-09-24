/* uk_textentry.h — the text-entry passenger vocabulary (#615, #639, #643;
 * split out in #876): the ONE owner's public surface for every editable
 * text buffer in the client. `text` is host storage bound once;
 * `capacity` excludes the terminator; `view_row` is the ONE retained
 * piece of view state — intent, not geometry, clamped by every pass and
 * dropped by any edit or caret motion. Wrap, growth and the visible line
 * window are one deterministic pass, so two painters cannot disagree
 * about a text origin or a scroll offset.
 *
 * State/authority owner: none — pure vocabulary; buffer and view state are
 * the caller's structs, every mutation goes through rmgui/uk_textentry.c.
 *
 * Dependencies: uk_rect_t and the measure seams from uk_kernel.h (mutual
 * include; uk_kernel.h defines both before including this header).
 *
 * Boundary: library-side (rmgui) passenger header; included by uk_kernel.h
 * so consumers need no new include after the #876 move. Hosts read `text`
 * and the layout result; they never write the bytes themselves.
 *
 * Provenance: declarations moved byte-verbatim from client/src/uk_kernel.h
 * (#876); guard, doc and include lines are the split's additions.
 */
#ifndef AUTOMUGEN_UK_TEXTENTRY_H
#define AUTOMUGEN_UK_TEXTENTRY_H

#include "uk_kernel.h"


/* ---- Shared text-entry authority (#615, #639, #643) --------------------
 * ONE owner for every editable text buffer in the client: the surface's
 * program text inputs, the bug-report description and the replay-report
 * note. The caret is always derived from THIS buffer, never from a
 * published tree, a painter snapshot or a per-frame append; an insert or a
 * delete is only ever applied here. Hosts read `text` and the layout
 * result; they never write the bytes themselves.
 *
 * Wrap, growth and the visible line window are one deterministic pass:
 * `first` follows the caret and is derived, never retained, so two
 * painters cannot disagree about a text origin or a scroll offset. */
#define UK_TEXTENTRY_FLOW_LINES 64u
#define UK_TEXTENTRY_MENU_ITEMS 4
#define UK_TEXTENTRY_MENU_WIDTH 104
#define UK_TEXTENTRY_MENU_ROW_HEIGHT 20

typedef enum {
    UK_TEXTENTRY_MENU_COPY = 0,
    UK_TEXTENTRY_MENU_CUT,
    UK_TEXTENTRY_MENU_PASTE,
    UK_TEXTENTRY_MENU_SELECT_ALL
} uk_textentry_menu_action_t;

/* `text` is host storage bound once; `capacity` excludes the terminator.
 * `view_row` is the ONE retained piece of view state: the row a scroll
 * gesture asked to see first. It is intent, not geometry -- every pass
 * clamps it against the wrap it just computed -- and any edit or caret
 * motion drops it, so the caret is back in view the moment you type. */
typedef struct {
    char *text;
    size_t capacity, length, caret, anchor;
    unsigned dragging;
    size_t view_row;
    unsigned view_explicit;
} uk_textentry_t;

typedef struct {
    int font_px, line_height, content_w;
    unsigned min_lines, max_lines;
    uk_measure_text_fn measure;
    uk_measure_text_prefix_fn prefix;
    void *userdata;
} uk_textentry_metrics_t;

typedef struct { size_t start, end; } uk_textentry_line_t;
typedef struct {
    uk_textentry_line_t lines[UK_TEXTENTRY_FLOW_LINES];
    size_t count, first, visible, caret_line;
    /* Caret offsets are relative to the published text origin of the first
     * visible row, so every consumer adds the same one origin. */
    int caret_x, caret_y, content_h;
    /* 0 when a retained scroll left the caret row outside the window: the
     * caret offsets are then off the box and no host may paint one. */
    int caret_in_view;
} uk_textentry_layout_t;

/* Bind host storage and adopt its current contents. Caret lands at the end. */
void uk_textentry_bind(uk_textentry_t *entry, char *storage, size_t capacity);
/* Replace the buffer from an external authority (a program value, a restored
 * draft, a cleared field). Returns 1 when the bytes changed. */
int uk_textentry_adopt(uk_textentry_t *entry, const char *text, size_t length);
/* Edits. 1 changed the buffer, 0 was a no-op, -1 refused (no storage, no
 * bytes for a nonzero length). Insert and backspace delete the selection
 * first; a bounded field fills with as many whole codepoints as fit. */
int uk_textentry_insert(uk_textentry_t *entry, const char *bytes, size_t length);
int uk_textentry_backspace(uk_textentry_t *entry);
int uk_textentry_delete_selection(uk_textentry_t *entry);
/* Caret motion. `delta` is -1/+1 by codepoint, `edge` is -1 home, +1 end.
 * Motion always collapses the selection: one caret, one authority. */
void uk_textentry_move(uk_textentry_t *entry, int delta, int edge);
void uk_textentry_caret_set(uk_textentry_t *entry, size_t byte);
void uk_textentry_select_all(uk_textentry_t *entry);
void uk_textentry_select_none(uk_textentry_t *entry);
/* 1 when a non-empty span is selected; `start`/`end` are UTF-8 boundaries. */
int uk_textentry_selection(const uk_textentry_t *entry,
    size_t *start, size_t *end);
/* Clamp `byte` into the buffer and back onto a UTF-8 boundary. */
size_t uk_textentry_align(const uk_textentry_t *entry, size_t byte);
/* The one wrap/growth/scroll pass. Returns 0 on success. */
int uk_textentry_layout_compute(const uk_textentry_t *entry,
    const uk_textentry_metrics_t *metrics, uk_textentry_layout_t *out);
/* Scroll the visible window by whole rows, clamped by the same pass that
 * wraps. Returns 1 when the window moved, 0 when the field is already at
 * that end (the host then chains the gesture to its scroll container) and
 * -1 when the layout could not be computed. */
int uk_textentry_scroll_rows(uk_textentry_t *entry,
    const uk_textentry_metrics_t *metrics, int rows);
/* Drop the retained window: the next pass derives it from the caret. */
void uk_textentry_scroll_to_caret(uk_textentry_t *entry);
/* Same pass over borrowed immutable bytes, for a field nobody is editing. */
int uk_textentry_layout_text(const char *text, size_t length, size_t caret,
    const uk_textentry_metrics_t *metrics, uk_textentry_layout_t *out);
/* Byte under a point expressed relative to the text origin. */
size_t uk_textentry_byte_at(const uk_textentry_t *entry,
    const uk_textentry_metrics_t *metrics,
    const uk_textentry_layout_t *layout, int dx, int dy);
/* Menu geometry shared by every host: placement clamped into `bounds`. */
uk_rect_t uk_textentry_menu_rect(int x, int y, int bounds_w, int bounds_h);
/* Row under a point, or -1 outside the menu. */
int uk_textentry_menu_row(uk_rect_t rect, int x, int y);

#endif /* AUTOMUGEN_UK_TEXTENTRY_H */
