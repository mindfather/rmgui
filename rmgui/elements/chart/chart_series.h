/**
 * @file
 * @brief Caller-owned time-series rings and per-column downsampling.
 */

#ifndef RMGUI_CHART_SERIES_H
#define RMGUI_CHART_SERIES_H

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Storage for one sample: its time and value as pushed.
 *
 * Members are private. Allocate an array for rmgui_chart_series_init() and
 * read samples through rmgui_chart_series_at().
 */
typedef struct {
    uint32_t t;
    int32_t value;
} rmgui_chart_sample_t;

/**
 * @brief Minimum, maximum, first and last values in a downsampled column.
 *
 * First and last follow sample insertion order.
 */
typedef struct {
    int32_t min, max, first, last;
} rmgui_chart_column_t;

/**
 * @brief Strictly time-ordered samples in a caller-owned ring.
 *
 * Members are private; use the series functions to read or change them.
 * `head` indexes the oldest sample. `count <= capacity` samples follow,
 * wrapping around the ring. `last_ms` records the newest time and has no
 * meaning while the count is zero. Zero initialization binds no slots,
 * holds no samples and refuses every push.
 *
 * Values are raw `int32_t` in caller-specified units and are never scaled.
 * Times are `uint32_t` milliseconds relative to the caller's origin and
 * may wrap. Time `b` is after `a` when `(int32_t)(b - a) > 0`.
 * A window `[t0, t1]` is valid when `(int32_t)(t1 - t0) > 0` and thus
 * spans 1 through `INT32_MAX` milliseconds. A sample at `t` is inside that
 * window when `(uint32_t)(t - t0) <= (uint32_t)(t1 - t0)`.
 */
typedef struct {
    rmgui_chart_sample_t *slots;
    size_t capacity, head, count;
    uint32_t last_ms;
} rmgui_chart_series_t;

/**
 * @brief Bind an empty series to `capacity` caller-owned slots.
 *
 * The slots must outlive every subsequent call on `s`. A null `slots` or
 * zero `capacity` binds nothing, just as if `s` were zero-initialized.
 * A null `s` is a no-op.
 */
void rmgui_chart_series_init(rmgui_chart_series_t *s, rmgui_chart_sample_t *slots,
                             size_t capacity);

/**
 * @brief Append a sample, overwriting the oldest if the ring is full.
 *
 * Returns 0 on success. Returns -1 without changing the series if `s` is
 * null, has no slots, or is nonempty and `(int32_t)(t_ms - last_ms) <= 0`.
 * Equal times and times outside the forward half-range are refused.
 */
int rmgui_chart_series_push(rmgui_chart_series_t *s, uint32_t t_ms, int32_t value);

/** @brief Return the sample count, at most capacity, or zero if `s` is null. */
size_t rmgui_chart_series_count(const rmgui_chart_series_t *s);

/**
 * @brief Read sample `idx`, with index zero denoting the oldest sample.
 *
 * Either output may be null. Returns 0 on success or -1 without changing
 * either output if `s` is null or `idx` is not less than the sample count.
 */
int rmgui_chart_series_at(const rmgui_chart_series_t *s, size_t idx, uint32_t *t_ms,
                          int32_t *value);

/**
 * @brief Write the window's least sample value to `v0` and greatest to `v1`.
 *
 * Leaves both outputs unchanged if any pointer is null, the time window
 * is invalid, or the window contains no samples.
 */
void rmgui_chart_series_fit(const rmgui_chart_series_t *s, uint32_t t0, uint32_t t1,
                            int32_t *v0, int32_t *v1);

/**
 * @brief Reduce an inclusive time window to `n` equally spaced columns.
 *
 * For `d = (uint32_t)(t - t0)`, the column is `floor(d * n / (t1 - t0))`,
 * computed exactly without overflow. A sample at `t1` goes in column
 * `n - 1`. Each column gets its minimum, maximum, first and last sample
 * values, or `{0, 0, 0, 0}` if empty.
 *
 * `out` holds `n` columns. Returns `n` on success, or zero without changing
 * `out` if `s` or `out` is null, `n` is zero, or the window is invalid.
 */
size_t rmgui_chart_series_columns(const rmgui_chart_series_t *s, uint32_t t0, uint32_t t1,
                                  rmgui_chart_column_t *out, size_t n);

#endif /* RMGUI_CHART_SERIES_H */
