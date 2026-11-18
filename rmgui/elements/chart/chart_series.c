/* chart_series.c — the chart series ring and its column downsampler. */
#include "chart_series.h"

/* 1 when time b is after time a in wrapping order: b - a spans 1 ..
 * INT32_MAX ms. Also the validity of the window [a, b]. */
static int is_after(uint32_t a, uint32_t b)
{
    uint32_t span = b - a;
    return span != 0u && span <= (uint32_t)INT32_MAX;
}

/* The slot index of sample `idx` (0 = oldest); idx < s->count. */
static size_t slot_of(const rmgui_chart_series_t *s, size_t idx)
{
    size_t room = s->capacity - s->head;
    return idx < room ? s->head + idx : idx - room;
}

void rmgui_chart_series_init(rmgui_chart_series_t *s, rmgui_chart_sample_t *slots,
                             size_t capacity)
{
    if (s == NULL)
        return;
    s->slots = capacity != 0u ? slots : NULL;
    s->capacity = slots != NULL ? capacity : 0u;
    s->head = 0u;
    s->count = 0u;
    s->last_ms = 0u;
}

int rmgui_chart_series_push(rmgui_chart_series_t *s, uint32_t t_ms, int32_t value)
{
    size_t slot;
    if (s == NULL || s->slots == NULL || s->capacity == 0u)
        return -1;
    if (s->count != 0u && !is_after(s->last_ms, t_ms))
        return -1;
    if (s->count < s->capacity) {
        slot = slot_of(s, s->count);
        ++s->count;
    } else {
        slot = s->head;
        s->head = s->head + 1u == s->capacity ? 0u : s->head + 1u;
    }
    s->slots[slot].t = t_ms;
    s->slots[slot].value = value;
    s->last_ms = t_ms;
    return 0;
}

size_t rmgui_chart_series_count(const rmgui_chart_series_t *s)
{
    return s != NULL ? s->count : 0u;
}

int rmgui_chart_series_at(const rmgui_chart_series_t *s, size_t idx, uint32_t *t_ms,
                          int32_t *value)
{
    const rmgui_chart_sample_t *sample;
    if (s == NULL || idx >= s->count)
        return -1;
    sample = &s->slots[slot_of(s, idx)];
    if (t_ms != NULL)
        *t_ms = sample->t;
    if (value != NULL)
        *value = sample->value;
    return 0;
}

void rmgui_chart_series_fit(const rmgui_chart_series_t *s, uint32_t t0, uint32_t t1,
                            int32_t *v0, int32_t *v1)
{
    int32_t lo = INT32_MAX, hi = INT32_MIN;
    int seen = 0;
    if (s == NULL || v0 == NULL || v1 == NULL || !is_after(t0, t1))
        return;
    for (size_t i = 0; i < s->count; ++i) {
        const rmgui_chart_sample_t *sample = &s->slots[slot_of(s, i)];
        if ((uint32_t)(sample->t - t0) > t1 - t0)
            continue;
        lo = sample->value < lo ? sample->value : lo;
        hi = sample->value > hi ? sample->value : hi;
        seen = 1;
    }
    if (!seen)
        return;
    *v0 = lo;
    *v1 = hi;
}

size_t rmgui_chart_series_columns(const rmgui_chart_series_t *s, uint32_t t0, uint32_t t1,
                                  rmgui_chart_column_t *out, size_t n)
{
    uint32_t span = t1 - t0;
    if (s == NULL || out == NULL || n == 0u || !is_after(t0, t1))
        return 0u;
    /* min > max marks a column no sample has reached yet. */
    for (size_t c = 0; c < n; ++c)
        out[c] = (rmgui_chart_column_t){INT32_MAX, INT32_MIN, 0, 0};
    for (size_t i = 0; i < s->count; ++i) {
        const rmgui_chart_sample_t *sample = &s->slots[slot_of(s, i)];
        uint32_t d = sample->t - t0;
        size_t c;
        rmgui_chart_column_t *col;
        if (d > span)
            continue;
        /* floor(d * n / span) without overflow: n = q * span + r. */
        c = n / span * d + (size_t)((uint64_t)(n % span) * d / span);
        col = &out[c < n ? c : n - 1u];
        if (col->min > col->max)
            col->first = sample->value;
        col->min = sample->value < col->min ? sample->value : col->min;
        col->max = sample->value > col->max ? sample->value : col->max;
        col->last = sample->value;
    }
    for (size_t c = 0; c < n; ++c)
        if (out[c].min > out[c].max)
            out[c] = (rmgui_chart_column_t){0, 0, 0, 0};
    return n;
}
