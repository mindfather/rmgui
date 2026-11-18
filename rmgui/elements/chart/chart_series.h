#ifndef RMGUI_CHART_SERIES_H
#define RMGUI_CHART_SERIES_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t t;
    int32_t value;
} rmgui_chart_sample_t;

typedef struct {
    int32_t min, max, first, last;
} rmgui_chart_column_t;

typedef struct {
    rmgui_chart_sample_t *slots;
    size_t capacity, head, count;
    uint32_t last_ms;
} rmgui_chart_series_t;

void rmgui_chart_series_init(rmgui_chart_series_t *s, rmgui_chart_sample_t *slots,
                             size_t capacity);

int rmgui_chart_series_push(rmgui_chart_series_t *s, uint32_t t_ms, int32_t value);

size_t rmgui_chart_series_count(const rmgui_chart_series_t *s);

int rmgui_chart_series_at(const rmgui_chart_series_t *s, size_t idx, uint32_t *t_ms,
                          int32_t *value);

void rmgui_chart_series_fit(const rmgui_chart_series_t *s, uint32_t t0, uint32_t t1,
                            int32_t *v0, int32_t *v1);

size_t rmgui_chart_series_columns(const rmgui_chart_series_t *s, uint32_t t0, uint32_t t1,
                                  rmgui_chart_column_t *out, size_t n);

#endif /* RMGUI_CHART_SERIES_H */
