/* chart_series.h — a time series in a caller-owned ring and its per-column
 * downsampling. Values are raw int32 in the caller's unit and are never
 * scaled. Times are uint32 ms relative to an origin the caller owns and may
 * wrap past UINT32_MAX: time b is after time a when 0 < (int32_t)(b - a); a
 * time t lies in the window [t0, t1] when (uint32_t)(t - t0) <=
 * (uint32_t)(t1 - t0), and a window is valid only when 0 < (int32_t)(t1 -
 * t0), so every window spans 1 .. INT32_MAX ms. */
#ifndef RMGUI_CHART_SERIES_H
#define RMGUI_CHART_SERIES_H

#include <stddef.h>
#include <stdint.h>

/*
 * One stored sample: its time `t` as pushed and its `value`. Members are
 * private: the host allocates an array of them for rmgui_chart_series_init
 * and reads samples through rmgui_chart_series_at.
 */
typedef struct {
    uint32_t t;
    int32_t value;
} rmgui_chart_sample_t;

/* One downsampled column: the least and greatest value and the values of
 * the first and last pushed sample that fell in the column. */
typedef struct {
    int32_t min, max, first, last;
} rmgui_chart_column_t;

/*
 * A series over caller-owned slots. Members are private: the host reads
 * and writes it only through the functions below. `head` indexes the
 * oldest sample, `count` <= `capacity` samples follow it (wrapping), and
 * `last_ms` is the newest sample's time (meaningless while count is 0).
 * Sample times strictly increase from oldest to newest. A
 * zero-initialised series binds no slots: it holds no sample and every push
 * refuses.
 */
typedef struct {
    rmgui_chart_sample_t *slots;
    size_t capacity, head, count;
    uint32_t last_ms;
} rmgui_chart_series_t;

/*
 * Binds *s to slots[0, capacity) and empties it. NULL `slots` or capacity 0
 * binds nothing (the zero-initialised series). NULL `s`: no-op. The slots
 * must outlive every later call on *s.
 */
void rmgui_chart_series_init(rmgui_chart_series_t *s, rmgui_chart_sample_t *slots,
                             size_t capacity);

/*
 * Appends the sample (t_ms, value) as the newest; when the series is full
 * it overwrites the oldest. Returns 0, or -1 with *s unchanged when `s` is
 * NULL or binds no slots, or the series holds a sample and t_ms is not
 * after the newest one's time (0 >= (int32_t)(t_ms - newest): equal and
 * older times are refused).
 */
int rmgui_chart_series_push(rmgui_chart_series_t *s, uint32_t t_ms, int32_t value);

/* The number of samples held, at most the capacity; 0 for NULL `s`. */
size_t rmgui_chart_series_count(const rmgui_chart_series_t *s);

/*
 * Reads sample `idx`, 0 being the oldest held: its time into *t_ms and its
 * value into *value (either output may be NULL). Returns 0, or -1 with the
 * outputs unchanged when `s` is NULL or idx >= the count.
 */
int rmgui_chart_series_at(const rmgui_chart_series_t *s, size_t idx, uint32_t *t_ms,
                          int32_t *value);

/*
 * Writes the least value of the samples in the window [t0, t1] into *v0 and
 * the greatest into *v1. Leaves both unchanged when no sample lies in the
 * window, the window is invalid, or any pointer is NULL.
 */
void rmgui_chart_series_fit(const rmgui_chart_series_t *s, uint32_t t0, uint32_t t1,
                            int32_t *v0, int32_t *v1);

/*
 * Reduces the window [t0, t1] into n equal columns: a sample at offset
 * d = (uint32_t)(t - t0) falls in column floor(d * n / (t1 - t0)) (exact,
 * no overflow), the one sample time d == t1 - t0 in column n - 1. Every
 * column receives the min, max, first and last of its samples (first =
 * oldest); a column no sample falls in is written {0, 0, 0, 0}. `out` holds
 * n columns. Returns the number of columns written: n, or 0 with
 * `out` unchanged for NULL `s` or `out`, n 0, or an invalid window.
 */
size_t rmgui_chart_series_columns(const rmgui_chart_series_t *s, uint32_t t0, uint32_t t1,
                                  rmgui_chart_column_t *out, size_t n);

#endif /* RMGUI_CHART_SERIES_H */
