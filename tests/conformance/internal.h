#ifndef RMGUI_CONFORMANCE_INTERNAL_H
#define RMGUI_CONFORMANCE_INTERNAL_H

/*
 * tests/conformance/internal.h -- test-only fixture contract for the RMGui
 * conformance harness family (main.c, fixture.c, declared.c, sheet.c,
 * checks_basic.c, checks_frame.c, vocabulary.c, completeness.c).
 *
 * Private to the conformance test family: only this family's
 * translation units may include it. The library under rmgui/ must never
 * include or link against it, and the family compiles against the installed
 * public headers only; it declares no program-facing test API. It owns, for
 * the whole family: the specimen-sheet geometry and scale detent, the one
 * independent declared() merge-rule oracle (a second statement of the
 * resolver's rule, deliberately not a copy of the production resolver or
 * of the other test families' oracles), the sample/check counters, the
 * specimen table and detent definitions, and the sheet pixel/rect/color
 * assertion primitives. The declaration under test is owned by main and
 * passed to every check; the family holds no style state of its own.
 */
#include "rmgui/rmgui.h"
#include "rmgui/style_schema.h"
#include <stddef.h>

/* Specimen cell geometry. Cells are deliberately wider and taller than any
 * declared control so a painter that overflows its rect shows up in the
 * gutter, and so the face sample points sit clear of the text run. */
#define CELL_W 180
#define CELL_H 140
#define GUTTER 10

/* Sheet background: a color no declaration can collide with (validate()
 * refuses alpha 0), used to prove a painter left a region alone. */
#define BG_R 1
#define BG_G 2
#define BG_B 3
#define BG_A 0

#define SPECIMEN_TEXT "MW"

/* Sheet rows are STATE SETS, not states: every subset of the flags, 0
 * (NORMAL) through RMGUI_STYLE_STATE_ALL. Complete by construction -- a sixth
 * flag widens the sheet without a line of code here -- and the only place
 * the set is spelled as a name is rmgui_style_states_name, so the harness
 * cannot drift from the library's own vocabulary. */
#define STATE_SET_COUNT (1u << RMGUI_STYLE_STATE_FLAG_COUNT)

/* Sheet raster font height and the scale detent the sheet renders at.
 * Scale is fixed at 100% so the resolved metrics are the declared metrics:
 * the scale path is native.scale-invariance's subject, not this gate's. */
#define SHEET_FONT_PX 16
#define SHEET_SCALE 100

/* ---- family state: defined once in fixture.c ---- */

/* The check/sample counters: every expectation increments the check count;
 * sample records feed the browser scenario's receipt (design 3.3). */
extern int rmgui_conf_test_checks;
extern int rmgui_conf_test_samples;
extern int rmgui_conf_test_emit_samples;
/* The one font every specimen is measured and painted in, installed by
 * main.c before any check runs. Defined in main.c. */
extern rmgui_font_t rmgui_conf_font;

/* ---- fixture types ---- */

typedef struct {
    rmgui_style_class_t class_id;
    const char *name;
    int library;       /* painted by a library element */
    const char *owner; /* who paints it when library == 0 */
} rmgui_conf_test_class_entry_t;

/* "HOVER+PRESSED+FOCUSED+DISABLED+SELECTED+DEFAULT+INACTIVE" is the longest
 * name the namer can produce; the struct return keeps one name alive per use
 * site without a shared buffer two arguments of the same printf could fight
 * over. */
typedef struct {
    char text[9u * RMGUI_STYLE_STATE_FLAG_COUNT + 1u];
} rmgui_conf_test_state_name_t;

/* Independent expected colour roles; desktop fields never inhabit a WINDOW
 * record. title_button_painted is the colour the close control's face must
 * show in a statically painted frame (no per-control interaction):
 * title_button_disabled under DISABLED, else title_button_inactive under
 * INACTIVE, else title_button. */
typedef struct {
    rmgui_color_t background, border, text, text_disabled, text_placeholder, overlay_disabled;
    rmgui_color_t track_filled, thumb, tick, mark, chevron;
    rmgui_color_t item_background, item_border_focused, separator;
    rmgui_color_t title_highlight, title_top, title_bottom, inner_border;
    rmgui_color_t bevel_light, bevel_dark, title_button;
    rmgui_color_t title_button_hover, title_button_pressed;
    rmgui_color_t title_button_disabled, title_button_inactive, title_button_painted;
    rmgui_color_t shadow;
    rmgui_color_t grid, grid_strong, crosshair, series[6], up, down;
    rmgui_color_t fill;
    rmgui_color_t thumb_hover, thumb_pressed, thumb_disabled;
    rmgui_color_t arrow, arrow_hover, arrow_pressed, arrow_disabled;
    rmgui_color_t glyph, glyph_disabled, grip;
} rmgui_conf_test_declared_t;

/* ---- the declaration oracle and the vocabulary/sheet fixture surface ---- */

/* Resolve every painted role of one class under one state set, straight
 * from the installed snapshot, per the merge rule above. */
void rmgui_conf_test_declared(const rmgui_style_snapshot_t *s,
                              rmgui_style_class_t class_id,
                              rmgui_style_states_t st,
                              rmgui_conf_test_declared_t *d);
rmgui_conf_test_state_name_t rmgui_conf_test_state_name(
    rmgui_style_states_t states);
size_t rmgui_conf_test_library_classes(void);
int rmgui_conf_test_column_of(rmgui_style_class_t class_id);
const rmgui_conf_test_class_entry_t *rmgui_conf_test_entry_of(
    rmgui_style_class_t class_id);
rmgui_rect_t rmgui_conf_test_cell_rect(rmgui_style_class_t class_id,
                                    rmgui_style_states_t state);
int rmgui_conf_test_sheet_width(void);
int rmgui_conf_test_sheet_height(void);
/* Render the whole specimen sheet (all library classes x all state sets)
 * or one cell of it at the origin; 0 on success. */
int rmgui_conf_test_render_sheet(rmgui_fb_t *fb,
                                 const rmgui_style_snapshot_t *s);
int rmgui_conf_test_render_cell(rmgui_fb_t *fb, rmgui_style_class_t class_id,
                                rmgui_style_states_t st,
                                const rmgui_style_snapshot_t *s);
/* The window frame specimen's arranged chrome for one resolved record. */
int rmgui_conf_test_frame_chrome(rmgui_rect_t r, const rmgui_style_resolved_t *rs,
                                 rmgui_window_frame_window_t *out);
/* The PROGRESS specimen: two horizontal determinate bars in a cell. The upper
 * (lower == 0) is PROGRESS_HALF of PROGRESS_MAXIMUM full and carries no text;
 * the lower is empty and carries SPECIMEN_TEXT. Returns the bar's outer rect
 * for the resolved PROGRESS record `rs`. The bar is deliberately an odd
 * number of device pixels wide, so a floored fill extent differs from a
 * rounded one. */
#define PROGRESS_MAXIMUM 100u
#define PROGRESS_HALF 50u
rmgui_rect_t rmgui_conf_test_progress_bar(rmgui_rect_t cell,
                                          const rmgui_style_resolved_t *rs, int lower);
/* The SCROLLBAR specimen: one vertical pane in a cell, ALWAYS-visible with
 * SCROLL_CONTENT_H of content in a SCROLL_PANE_H viewport at offset 0 and the
 * builtin geometry (no arrows, no grips). DISABLED in `st` disables the pane;
 * PRESSED holds and HOVER hovers the thumb, in that priority. Lays the pane
 * out into `out`. */
#define SCROLL_PANE_W 60
#define SCROLL_PANE_H 100
#define SCROLL_CONTENT_H 300
void rmgui_conf_test_scroll_pane(rmgui_rect_t cell, rmgui_style_states_t st,
                                 rmgui_scroll_t *out);
/* Rect halves and the composite color helpers the checks read through. */
rmgui_rect_t rmgui_conf_test_top_half(rmgui_rect_t r);
rmgui_rect_t rmgui_conf_test_bottom_half(rmgui_rect_t r);
rmgui_rect_t rmgui_conf_test_left_half(rmgui_rect_t r);
rmgui_rect_t rmgui_conf_test_right_half(rmgui_rect_t r);
rmgui_color_t rmgui_conf_test_background(void);
rmgui_color_t rmgui_conf_test_tinted(rmgui_color_t under,
                                        const rmgui_conf_test_declared_t *d,
                                        rmgui_style_states_t st);
/* The colour of the most covered pixel of SPECIMEN_TEXT painted in `text`
 * over `under` at font_px: the label ink a painted label must contain. */
rmgui_color_t rmgui_conf_test_label_ink(rmgui_color_t under,
                                        rmgui_color_t text, int font_px);

/* ---- sheet pixel/rect/color assertion primitives ---- */

const uint8_t *rmgui_conf_test_px(const rmgui_fb_t *fb, int x, int y);
int rmgui_conf_test_same_rgb(const uint8_t *p, rmgui_color_t c);
int rmgui_conf_test_same_color_rgb(rmgui_color_t a, rmgui_color_t b);
/* Every expectation below increments checks, reports through stderr on
 * failure and returns 1 failed / 0 passed; sample feeds the receipt. */
void rmgui_conf_test_sample(const char *class_name, const char *state_name,
                            const char *property, int x, int y,
                            const uint8_t *p);
int rmgui_conf_test_expect_px(const rmgui_fb_t *fb, int x, int y,
                              rmgui_color_t want, const char *check,
                              const char *class_name, const char *state_name,
                              const char *property);
int rmgui_conf_test_expect_present(const rmgui_fb_t *fb, rmgui_rect_t r,
                                   rmgui_color_t want, const char *check,
                                   const char *class_name,
                                   const char *state_name,
                                   const char *property);
int rmgui_conf_test_expect_absent(const rmgui_fb_t *fb, rmgui_rect_t r,
                                  rmgui_color_t unwanted,
                                  const char *check, const char *class_name,
                                  const char *state_name,
                                  const char *property);
int rmgui_conf_test_expect_not_solid(const rmgui_fb_t *fb, rmgui_rect_t r,
                                     rmgui_color_t solid,
                                     const char *check,
                                     const char *class_name,
                                     const char *state_name,
                                     const char *property);
int rmgui_conf_test_expect_eq_int(int actual, int want, const char *check,
                                  const char *class_name,
                                  const char *state_name,
                                  const char *property);
int rmgui_conf_test_expect_color_eq(rmgui_color_t resolved,
                                    rmgui_color_t declared,
                                    const char *class_name,
                                    const char *state_name,
                                    const char *role);

/* ---- specimen definitions and shared snapshot plumbing ---- */

/* The specimen table: one row per rmgui_style_class_t, in class order; the
 * length assertion in check_completeness (completeness.c) ties it to the
 * enum. Defined in sheet.c; the declared bound is what lets consumers keep
 * deriving the row count with sizeof. */
extern const rmgui_conf_test_class_entry_t rmgui_conf_test_classes[RMGUI_STYLE_CLASS_COUNT];
size_t rmgui_conf_test_class_count(void);
/* The detent slider specimen: value domain [0, DETENT_SLIDER_MAX], value
 * DETENT_SLIDER_VALUE and these detents; the painter and the T1 check must
 * agree on them. Defined in sheet.c. */
#define DETENT_SLIDER_MAX 4
#define DETENT_SLIDER_VALUE 2
extern const int64_t rmgui_conf_test_detents[2];
/* 0 when `candidate` is a valid declaration, or -1 with the failure named
 * through stderr. Defined in fixture.c. */
int rmgui_conf_test_validate(const rmgui_style_snapshot_t *candidate,
                             const char *what);
/* Row count of the per-field mutation table in vocabulary.c. */
size_t rmgui_conf_test_field_row_count(void);

/* ---- per-check entry points, one per family unit ----
 * Each returns the number of failed checks and increments the family check
 * counter for every expectation it states. */

/* T1 sheet walk: every library class x every state set, record-vs-declaration
 * role equality and the per-class dispatch (checks_basic.c). */
int rmgui_conf_test_check_cells(const rmgui_fb_t *fb,
                                const rmgui_style_snapshot_t *s);
/* T1 pressed-label shift rule (checks_basic.c). */
int rmgui_conf_test_check_press_shift(const rmgui_fb_t *fb,
                                      const rmgui_style_snapshot_t *s);
/* T1 composite-widget pixel checks (checks_frame.c). */
int rmgui_conf_test_check_slider(const rmgui_fb_t *fb, rmgui_rect_t cell,
                                 const rmgui_style_resolved_t *rs,
                                 const rmgui_conf_test_declared_t *d,
                                 const char *state_name);
int rmgui_conf_test_check_choice(const rmgui_fb_t *fb, rmgui_rect_t cell,
                                const rmgui_style_resolved_t *rs,
                                const rmgui_conf_test_declared_t *d,
                                rmgui_style_states_t st, const char *state_name);
int rmgui_conf_test_check_window_frame(const rmgui_fb_t *fb, rmgui_rect_t r,
                                       const rmgui_style_resolved_t *rs,
                                       const rmgui_conf_test_declared_t *d,
                                       const char *state_name);
int rmgui_conf_test_check_context_menu(const rmgui_fb_t *fb, rmgui_rect_t r,
                                       const rmgui_style_resolved_t *rs,
                                       const rmgui_conf_test_declared_t *d,
                                       const char *state_name);
/* T2 completeness by mutation: every class answers its own declaration
 * (completeness.c). */
int rmgui_conf_test_check_completeness(const rmgui_style_snapshot_t *s,
                                       rmgui_fb_t *sheet, rmgui_fb_t *scratch);
/* T3 template colours must paint their consuming class state. */
int rmgui_conf_test_check_fields(const rmgui_style_snapshot_t *s);
/* Desktop rows resolve to host data without painting a WINDOW frame cell. */
int rmgui_conf_test_check_desktop(const rmgui_style_snapshot_t *s);
/* T10 FOCUSED is an attribute, and by default not a look (vocabulary.c). */
int rmgui_conf_test_check_focus_unnotable(const rmgui_style_snapshot_t *s);
/* T5 determinism: two fresh renders are byte-identical; --sheet writes the
 * raster the gate script hashes across processes and targets (sheet.c). */
int rmgui_conf_test_check_determinism(const rmgui_style_snapshot_t *s,
                                      rmgui_fb_t *a, rmgui_fb_t *b,
                                      const char *sheet_path);
/* T9 encoder round trip (completeness.c). */
int rmgui_conf_test_check_roundtrip(const rmgui_style_snapshot_t *installed);

#endif
