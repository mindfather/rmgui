#ifndef AUTOMUGEN_RMGUI_CONFORMANCE_INTERNAL_H
#define AUTOMUGEN_RMGUI_CONFORMANCE_INTERNAL_H

/*
 * rmgui_conformance/internal.h -- test-only fixture contract for the RMGui
 * conformance harness family (main.c, fixture.c, declared.c, sheet.c,
 * checks_basic.c, checks_frame.c, vocabulary.c, completeness.c).
 *
 * Private to the rmgui_conformance test family: only this family's
 * translation units may include it. The library under rmgui/ must never
 * include or link against it, and the family compiles against the installed
 * public headers only; it declares no program-facing test API. It owns, for
 * the whole family: the specimen-sheet geometry and scale detent, the one
 * independent declared() merge-rule oracle (a second statement of
 * ui_style.c's rule, deliberately not a copy of the production resolver or
 * of the other test families' oracles), the sample/check counters, the
 * specimen table and detent definitions, and the sheet pixel/rect/color
 * assertion primitives. Issue #832 (F03c) created it; #855/T03 split the
 * single harness C file along these boundaries and moved the cross-unit
 * declarations in here.
 */
#include "rmgui/ui_widget.h"
#include "rmgui/ui_style_schema.h"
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
 * (NORMAL) through UI_STYLE_STATE_ALL. Complete by construction -- a sixth
 * flag widens the sheet without a line of code here -- and the only place
 * the set is spelled as a name is ui_style_states_name, so the harness
 * cannot drift from the library's own vocabulary. */
#define STATE_SET_COUNT (1u << UI_STYLE_STATE_FLAG_COUNT)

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
/* One reusable 1x1 surface the compositing oracle composites through. */
extern Framebuffer rmgui_conf_test_probe;

/* ---- fixture types ---- */

typedef struct {
    ui_style_class_t class_id;
    const char *name;
    int library;       /* painted by the src/rmgui/ui_widget* family */
    const char *owner; /* who paints it when library == 0 */
} rmgui_conf_test_class_entry_t;

/* "HOVER+PRESSED+FOCUSED+DISABLED+SELECTED" is the longest name the namer
 * can produce; the struct return keeps one name alive per use site without
 * a shared buffer two arguments of the same printf could fight over. */
typedef struct {
    char text[9u * UI_STYLE_STATE_FLAG_COUNT + 1u];
} rmgui_conf_test_state_name_t;

/*
 * The merge rule of docs/rmgui-tester-round2-design.md 1.3 -- stated once
 * in the resolver (ui_style.c:500-699) and restated here over the
 * declaration, independently, because two independent statements of the
 * same rule is what makes a resolver bug visible.
 *
 * Every painted role reads the SET on its own:
 *   face    DISABLED > PRESSED > SELECTED > HOVER > normal, with the
 *           per-class fall-throughs (BUTTON declares no DISABLED face: it
 *           is the normal face plus a tint; RADIO declares neither DISABLED
 *           nor SELECTED; LIST_ROW's PRESSED falls through to hover);
 *   border  FOCUSED -> the class focus colour, else the class border --
 *           independent of face, so SELECTED|FOCUSED is a selected face AND
 *           a focus ring;
 *   text    DISABLED > SELECTED > text, where the class that declares no
 *           disabled text uses colors.text_dim;
 *   fill    BUTTON's DISABLED tint, RADIO's indicator, SLIDER's filled
 *           track;
 *   thumb   SLIDER PRESSED.
 */
typedef struct {
    ui_style_color_t face;
    ui_style_color_t border;
    ui_style_color_t text;
    ui_style_color_t focus; /* dropdown chevron, range-slider thumb border */
    ui_style_color_t fill;  /* radio indicator, slider fill, button tint */
    ui_style_color_t thumb;     /* slider thumb */
    ui_style_color_t notch;     /* slider detent */
    ui_style_color_t surface;   /* context-menu container */
    ui_style_color_t separator; /* context-menu group separator */
    /* WINDOW_FRAME publishes its own roles; every other class leaves them
     * zeroed, which is itself asserted (a class may not leak frame colors). */
    ui_style_color_t frame_outer, frame_inner;
    ui_style_color_t title_edge, title_top, title_bot;
    ui_style_color_t bevel_light, bevel_dark, button_face, tab_face;
    ui_style_color_t taskbar_hi, taskbar_top, taskbar_mid, taskbar_bot;
    ui_style_color_t text_dim, text_edge, desktop;
} rmgui_conf_test_declared_t;

/* ---- the declaration oracle and the vocabulary/sheet fixture surface ---- */

/* Resolve every painted role of one class under one state set, straight
 * from the installed snapshot, per the merge rule above. */
void rmgui_conf_test_declared(const ui_style_snapshot_t *s,
                              ui_style_class_t class_id,
                              ui_style_states_t st,
                              rmgui_conf_test_declared_t *d);
rmgui_conf_test_state_name_t rmgui_conf_test_state_name(
    ui_style_states_t states);
size_t rmgui_conf_test_library_classes(void);
int rmgui_conf_test_column_of(ui_style_class_t class_id);
const rmgui_conf_test_class_entry_t *rmgui_conf_test_entry_of(
    ui_style_class_t class_id);
uk_rect_t rmgui_conf_test_cell_rect(ui_style_class_t class_id,
                                    ui_style_states_t state);
int rmgui_conf_test_sheet_width(void);
int rmgui_conf_test_sheet_height(void);
/* Render the whole specimen sheet (all library classes x all state sets)
 * or one cell of it at the origin; 0 on success. */
int rmgui_conf_test_render_sheet(Framebuffer *fb,
                                 const ui_style_snapshot_t *s);
int rmgui_conf_test_render_cell(Framebuffer *fb, ui_style_class_t class_id,
                                ui_style_states_t st,
                                const ui_style_snapshot_t *s);
/* The kernel-arranged window frame chrome for one resolved record. */
int rmgui_conf_test_frame_chrome(uk_rect_t r, const ui_style_resolved_t *rs,
                                 uk_chrome_catalog_t *out);
/* Rect halves and the composite color helpers the checks read through. */
uk_rect_t rmgui_conf_test_top_half(uk_rect_t r);
uk_rect_t rmgui_conf_test_bottom_half(uk_rect_t r);
uk_rect_t rmgui_conf_test_left_half(uk_rect_t r);
uk_rect_t rmgui_conf_test_right_half(uk_rect_t r);
ui_style_color_t rmgui_conf_test_over(ui_style_color_t under,
                                      ui_style_color_t top);
ui_style_color_t rmgui_conf_test_background(void);
ui_style_color_t rmgui_conf_test_tinted(ui_style_color_t under,
                                        const rmgui_conf_test_declared_t *d,
                                        ui_style_states_t st);

/* ---- sheet pixel/rect/color assertion primitives ---- */

const uint8_t *rmgui_conf_test_px(const Framebuffer *fb, int x, int y);
int rmgui_conf_test_same_rgb(const uint8_t *p, ui_style_color_t c);
int rmgui_conf_test_same_color_rgb(ui_style_color_t a, ui_style_color_t b);
/* Every expectation below increments checks, reports through stderr on
 * failure and returns 1 failed / 0 passed; sample feeds the receipt. */
void rmgui_conf_test_sample(const char *class_name, const char *state_name,
                            const char *property, int x, int y,
                            const uint8_t *p);
int rmgui_conf_test_expect_px(const Framebuffer *fb, int x, int y,
                              ui_style_color_t want, const char *check,
                              const char *class_name, const char *state_name,
                              const char *property);
int rmgui_conf_test_expect_present(const Framebuffer *fb, uk_rect_t r,
                                   ui_style_color_t want, const char *check,
                                   const char *class_name,
                                   const char *state_name,
                                   const char *property);
int rmgui_conf_test_expect_absent(const Framebuffer *fb, uk_rect_t r,
                                  ui_style_color_t unwanted,
                                  const char *check, const char *class_name,
                                  const char *state_name,
                                  const char *property);
int rmgui_conf_test_expect_not_solid(const Framebuffer *fb, uk_rect_t r,
                                     ui_style_color_t solid,
                                     const char *check,
                                     const char *class_name,
                                     const char *state_name,
                                     const char *property);
int rmgui_conf_test_expect_eq_int(int actual, int want, const char *check,
                                  const char *class_name,
                                  const char *state_name,
                                  const char *property);
int rmgui_conf_test_expect_color_eq(ui_style_color_t resolved,
                                    ui_style_color_t declared,
                                    const char *class_name,
                                    const char *state_name,
                                    const char *role);

/* ---- specimen definitions and shared snapshot plumbing ---- */

/* The specimen table: one row per ui_style_class_t, in class order; the
 * length assertion in check_completeness (completeness.c) ties it to the
 * enum. Defined in sheet.c; the declared bound is what lets consumers keep
 * deriving the row count with sizeof. */
extern const rmgui_conf_test_class_entry_t rmgui_conf_test_classes[UI_STYLE_CLASS_COUNT];
size_t rmgui_conf_test_class_count(void);
/* Detents of the range slider specimen, in its own value domain; the
 * painter and the T1 check must agree on them. Defined in sheet.c. */
extern const double rmgui_conf_test_detents[2];
/* Snapshot plumbing shared by the mutation checks: clone the installed
 * declaration (NULL on out-of-memory) or install a candidate (0, or -1 with
 * the failure named through stderr). Defined in fixture.c. */
ui_style_snapshot_t *rmgui_conf_test_clone_current(void);
int rmgui_conf_test_install(ui_style_snapshot_t *candidate, const char *what);
/* Row count of the per-field mutation table in vocabulary.c. */
size_t rmgui_conf_test_field_row_count(void);

/* ---- per-check entry points, one per family unit ----
 * Each returns the number of failed checks and increments the family check
 * counter for every expectation it states. */

/* T1 sheet walk: every library class x every state set, record-vs-declaration
 * role equality and the per-class dispatch (checks_basic.c). */
int rmgui_conf_test_check_cells(const Framebuffer *fb,
                                const ui_style_snapshot_t *s);
/* T1 pressed-label shift rule (checks_basic.c). */
int rmgui_conf_test_check_press_shift(const Framebuffer *fb,
                                      const ui_style_snapshot_t *s);
/* T1 composite-widget pixel checks (checks_frame.c). */
int rmgui_conf_test_check_slider(const Framebuffer *fb, uk_rect_t cell,
                                 const ui_style_resolved_t *rs,
                                 const rmgui_conf_test_declared_t *d,
                                 const char *state_name);
int rmgui_conf_test_check_radio(const Framebuffer *fb, uk_rect_t cell,
                                const ui_style_resolved_t *rs,
                                const rmgui_conf_test_declared_t *d,
                                ui_style_states_t st, const char *state_name);
int rmgui_conf_test_check_window_frame(const Framebuffer *fb, uk_rect_t r,
                                       const ui_style_resolved_t *rs,
                                       const rmgui_conf_test_declared_t *d,
                                       const char *state_name);
int rmgui_conf_test_check_context_menu(const Framebuffer *fb, uk_rect_t r,
                                       const ui_style_resolved_t *rs,
                                       const rmgui_conf_test_declared_t *d,
                                       const char *state_name);
/* T2 completeness by mutation: every class answers its own declaration
 * (completeness.c). */
int rmgui_conf_test_check_completeness(Framebuffer *sheet,
                                       Framebuffer *scratch);
/* T3 per-field mutation: every declared color field moves pixels in the
 * state set that consumes it, and host-owned fields move nothing
 * (vocabulary.c). */
int rmgui_conf_test_check_fields(void);
/* T10 FOCUSED is an attribute, and by default not a look (vocabulary.c). */
int rmgui_conf_test_check_focus_unnotable(const ui_style_snapshot_t *s,
                                          int is_builtin);
/* T5 determinism: two fresh renders are byte-identical; --sheet writes the
 * raster the gate script hashes across processes and targets (sheet.c). */
int rmgui_conf_test_check_determinism(Framebuffer *a, Framebuffer *b,
                                      const char *sheet_path);
/* T9 encoder round trip (completeness.c). */
int rmgui_conf_test_check_roundtrip(const ui_style_snapshot_t *installed);

#endif
