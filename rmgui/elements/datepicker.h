/* Caller-owned Gregorian calendar, no allocation, libc calendar or clock.
 * Years are 1..9999, serial days are relative to 1970-01-01. All integer
 * divisions in geometry round down; remainder pixels go to later cells.
 * Status functions return 0 or -1, with output/state unchanged on refusal.
 * NULL required arguments are refused; NULL font paints geometry only.
 * Strings and callback/user storage are borrowed until reinitialization.
 * Public state may change states/time_part; use operations for other fields. */
#ifndef RMGUI_DATEPICKER_H
#define RMGUI_DATEPICKER_H
#include "a11y_types.h"
#include "input.h"
#include "font.h"
#include "style_ext.h"
#include "draw_target.h"

/* One civil date; month/day are one-based and year is 1..9999. */
typedef struct { int year, month, day; } rmgui_date_t;
/* ISO week-year, week 1..53, weekday 1 Monday .. 7 Sunday. */
typedef struct { int year, week, weekday; } rmgui_iso_week_t;
/* Nonzero disables a date. Must be deterministic and not mutate the picker. */
typedef int (*rmgui_datepicker_disabled_fn)(void *, rmgui_date_t);
typedef enum { RMGUI_DATEPICKER_SINGLE, RMGUI_DATEPICKER_RANGE } rmgui_datepicker_mode_t;
typedef enum { RMGUI_DATEPICKER_MONTH, RMGUI_DATEPICKER_YEAR,
               RMGUI_DATEPICKER_DECADE } rmgui_datepicker_zoom_t;
typedef struct {
    const char *const *months, *const *weekdays;
    size_t month_count, weekday_count; /* >=12 and >=7; every string non-NULL */
    int week_start; /* 0 Sunday .. 6 Saturday; weekdays indexed Sunday first */
    rmgui_date_t minimum, maximum, initial, today;
    rmgui_datepicker_disabled_fn disabled;
    void *user;
    rmgui_datepicker_mode_t mode;
    unsigned char show_today, iso_weeks, time_row;
    int seconds; /* 0..86399, independent of date; spinner wraps each part */
} rmgui_datepicker_config_t;
typedef struct {
    rmgui_datepicker_config_t config;
    int minimum, maximum, focus, first, last, anchor;
    int year, month, seconds;
    rmgui_datepicker_zoom_t zoom;
    rmgui_style_states_t states;
    int hover, pressed; /* -1 means none */
    unsigned char selected, pending, time_part; /* 0 grid, 1 hour, 2 min, 3 sec */
} rmgui_datepicker_t;
typedef struct {
    rmgui_date_t date;
    int serial;
    unsigned char valid, in_month, disabled, selected, today, focused;
} rmgui_datepicker_cell_t;
/* 42 cells in month view; 12 in year/decade view. Navigation item IDs are
 * 42 previous, 43 zoom out, 44 next, 45..50 hour-/+, minute-/+, second-/+.
 * Layout refuses nonpositive extents or unrepresentable right/bottom edges.
 * Empty cells from tiny rectangles have zero extents and cannot be hit. */
typedef struct {
    rmgui_rect_t bounds, previous, title, next, weekdays[7], weeks[6];
    rmgui_rect_t cells[42], time[6];
} rmgui_datepicker_layout_t;
#define RMGUI_DATEPICKER_GRID SIZE_MAX
#define RMGUI_DATEPICKER_STYLE_PROPERTIES 9u

/* Return 1 for a Gregorian civil date in the supported domain, else 0. */
int rmgui_date_valid(rmgui_date_t);
/* Convert a valid civil date to days since 1970-01-01. */
int rmgui_date_days_from_civil(rmgui_date_t, int *);
/* Inverse serial conversion; out-of-domain serials refuse unchanged. */
int rmgui_date_civil_from_days(int, rmgui_date_t *);
/* Compute ISO 8601 week-year, week and weekday for a valid civil date. */
int rmgui_date_iso_week(rmgui_date_t, rmgui_iso_week_t *);
/* Bind localization/configuration. Initial date must be enabled and within
 * ordered min/max. Initialization focuses it without selecting a value. */
int rmgui_datepicker_init(rmgui_datepicker_t *, const rmgui_datepicker_config_t *);
/* Grid needs capacity >=42, even at zoom; refuses atomically. Out-of-domain
 * adjacent days are invalid cells. No caller output is retained. */
int rmgui_datepicker_cells(const rmgui_datepicker_t *, rmgui_datepicker_cell_t *, size_t);
/* Calculate month/zoom cells and controls for positive, representable bounds. */
int rmgui_datepicker_layout(const rmgui_datepicker_t *, rmgui_rect_t, rmgui_datepicker_layout_t *);
/* Select commits a single day, or alternates range anchor/completed range.
 * Every day in a completed range must be enabled, including interior days.
 * Selection refuses disabled/out-of-bound dates without partial mutation. */
int rmgui_datepicker_select(rmgui_datepicker_t *, rmgui_date_t);
/* Navigate by months/years/decades according to zoom; never wraps years.
 * Focus retains its day where possible (Feb clamps). Selection is unchanged. */
int rmgui_datepicker_navigate(rmgui_datepicker_t *, int steps);
/* Change view without selection changes; disabled state or invalid zoom refuses. */
int rmgui_datepicker_zoom(rmgui_datepicker_t *, rmgui_datepicker_zoom_t);
/* Step part 1 hour, 2 minute or 3 second without carrying into other parts.
 * Each part wraps independently; time_row must be enabled. */
int rmgui_datepicker_time(rmgui_datepicker_t *, int part, int steps);
/* Arrows move days/weeks (months/years at zoom); Home/End week boundaries,
 * Ctrl Home/End month boundaries; PageUp/Down months (Shift/Ctrl years).
 * Ctrl Up zooms out, Ctrl Down zooms in. Enter/Space selects; Escape drops
 * a pending range or zooms in. Tab cycles optional time parts (Shift reverse).
 * Time arrows adjust active part. Disabled press reports REFUSED, no capture.
 * Pointer activation requires press/release on the same item. */
rmgui_input_result_t rmgui_datepicker_input(rmgui_datepicker_t *,
    const rmgui_datepicker_layout_t *, const rmgui_input_t *);
/* Registers extension class "datepicker". Nine COLOR properties, in order:
 * background,text,selection,selection-text,disabled,today,focus,border,muted.
 * Resolve normally with rmgui_style_resolve_class into caller property storage;
 * painter requires all nine matching COLOR properties. font_px is 1..512.
 * CPU and _to geometry/pixels agree. RECORD uses prepared immutable glyphs
 * and bounded target storage; normal target failures latch. */
int rmgui_datepicker_style_register(rmgui_style_ext_t *, size_t *class_id);
void rmgui_datepicker_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_ext_resolved_t *, int font_px, const rmgui_datepicker_t *,
    const rmgui_datepicker_layout_t *, rmgui_rect_t clip);
void rmgui_datepicker_paint(rmgui_fb_t *, rmgui_font_t *,
    const rmgui_style_ext_resolved_t *, int font_px, const rmgui_datepicker_t *,
    const rmgui_datepicker_layout_t *, rmgui_rect_t clip);
/* GRID builds grid semantics; cell IDs build selected/disabled/focused CELL
 * records (including zoom cells). Other item IDs build BUTTON/SPINBUTTON.
 * Names are caller-borrowed. operation: 0=set value, 1=increment,
 * -1=decrement, 2=press, 3=focus. Grid values are serial days; time values
 * are component values. Grid increment/decrement navigates. Returns 0
 * handled, 1 unsupported, -1 invalid; nonzero leaves out unchanged.
 * Disabled actions return REFUSED. */
int rmgui_a11y_from_datepicker(const rmgui_datepicker_t *, size_t item,
    const char *name, rmgui_a11y_record_t *);
int rmgui_datepicker_a11y_action(rmgui_datepicker_t *, size_t item,
    int operation, int64_t value, rmgui_input_result_t *);
#endif
