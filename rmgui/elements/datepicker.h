#ifndef RMGUI_DATEPICKER_H
#define RMGUI_DATEPICKER_H
#include "a11y_types.h"
#include "input.h"
#include "font.h"
#include "style_ext.h"
#include "draw_target.h"
#include "ui_context.h"

typedef struct { int year, month, day; } rmgui_date_t;
typedef struct { int year, week, weekday; } rmgui_iso_week_t;
typedef int (*rmgui_datepicker_disabled_fn)(void *, rmgui_date_t);
typedef enum { RMGUI_DATEPICKER_SINGLE, RMGUI_DATEPICKER_RANGE } rmgui_datepicker_mode_t;
typedef enum { RMGUI_DATEPICKER_MONTH, RMGUI_DATEPICKER_YEAR,
               RMGUI_DATEPICKER_DECADE } rmgui_datepicker_zoom_t;
typedef enum { RMGUI_DATEPICKER_ALIGN_START, RMGUI_DATEPICKER_ALIGN_CENTER } rmgui_datepicker_align_t;
typedef struct {
    const char *const *months, *const *weekdays;
    size_t month_count, weekday_count;
    int week_start;
    rmgui_date_t minimum, maximum, initial, today;
    rmgui_datepicker_disabled_fn disabled;
    void *user;
    rmgui_datepicker_mode_t mode;
    unsigned char show_today, iso_weeks, time_row;
    int seconds;
    rmgui_datepicker_align_t align;
} rmgui_datepicker_config_t;
typedef struct {
    rmgui_datepicker_config_t config;
    int minimum, maximum, focus, first, last, anchor;
    int year, month, seconds;
    rmgui_datepicker_zoom_t zoom;
    rmgui_style_states_t states;
    int hover, pressed;
    unsigned char selected, pending, time_part;
} rmgui_datepicker_t;
typedef struct {
    rmgui_date_t date;
    int serial;
    unsigned char valid, in_month, disabled, selected, today, focused;
} rmgui_datepicker_cell_t;
typedef struct {
    rmgui_rect_t bounds, previous, title, next, weekdays[7], weeks[6];
    rmgui_rect_t cells[42], time[6];
} rmgui_datepicker_layout_t;
#define RMGUI_DATEPICKER_GRID SIZE_MAX
#define RMGUI_DATEPICKER_STYLE_PROPERTIES 9u

/** Stage the initialized calendar's current labels before recording. CPU
 * targets need no staging. Returns 0 on success or -1 on error. */
int rmgui_datepicker_prepare(const rmgui_ui_t *, const rmgui_datepicker_t *);
/** Draw an arranged calendar with a borrowed, device-resolved datepicker
 * extension style. The UI supplies the logical label size and scale. Returns
 * -1 for invalid arguments or style; paint failures latch on the target. */
int rmgui_datepicker_draw(const rmgui_ui_t *, const rmgui_datepicker_t *,
    const rmgui_style_ext_resolved_t *, const rmgui_datepicker_layout_t *);

int rmgui_date_valid(rmgui_date_t);
int rmgui_date_days_from_civil(rmgui_date_t, int *);
int rmgui_date_civil_from_days(int, rmgui_date_t *);
int rmgui_date_iso_week(rmgui_date_t, rmgui_iso_week_t *);
int rmgui_datepicker_init(rmgui_datepicker_t *, const rmgui_datepicker_config_t *);
int rmgui_datepicker_cells(const rmgui_datepicker_t *, rmgui_datepicker_cell_t *, size_t);
int rmgui_datepicker_layout(const rmgui_datepicker_t *, rmgui_rect_t, rmgui_datepicker_layout_t *);
int rmgui_datepicker_select(rmgui_datepicker_t *, rmgui_date_t);
int rmgui_datepicker_navigate(rmgui_datepicker_t *, int steps);
int rmgui_datepicker_zoom(rmgui_datepicker_t *, rmgui_datepicker_zoom_t);
int rmgui_datepicker_time(rmgui_datepicker_t *, int part, int steps);
rmgui_input_result_t rmgui_datepicker_input(rmgui_datepicker_t *,
    const rmgui_datepicker_layout_t *, const rmgui_input_t *);
int rmgui_datepicker_style_register(rmgui_style_ext_t *, size_t *class_id);
void rmgui_datepicker_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_ext_resolved_t *, int font_px, const rmgui_datepicker_t *,
    const rmgui_datepicker_layout_t *, rmgui_rect_t clip);
void rmgui_datepicker_paint(rmgui_fb_t *, rmgui_font_t *,
    const rmgui_style_ext_resolved_t *, int font_px, const rmgui_datepicker_t *,
    const rmgui_datepicker_layout_t *, rmgui_rect_t clip);
int rmgui_a11y_from_datepicker(const rmgui_datepicker_t *, size_t item,
    const char *name, rmgui_a11y_record_t *);
int rmgui_datepicker_a11y_action(rmgui_datepicker_t *, size_t item,
    int operation, int64_t value, rmgui_input_result_t *);
#endif
