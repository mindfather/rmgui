/*
 * The chart series ring and its column downsampler (chart_series.h),
 * through the installed headers and the link contract only. The oracle
 * keeps every pushed sample in a plain array and reduces windows by brute
 * force, column membership tested as c * span <= d * n < (c + 1) * span
 * (the window's far end in the last column). Each check names the
 * invariant it holds and, in its comment, the wrong implementation that
 * breaks it.
 *
 * usage: test-chart_series            run every check; exit 1 on any failure
 *        test-chart_series --digest   print digest=<fnv-1a 32, 8 hex digits>
 *                                     of the columns of a fixed scene; the
 *                                     line must be equal on every target
 */
#include "rmgui/rmgui.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define MAX_HISTORY 512
#define MAX_COLUMNS 64

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

static uint32_t rng = 0x2545F491u;

static uint32_t next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

/* ------------------------------------------------------------- oracle */

/* Every sample the series accepted, oldest first. */
typedef struct {
    uint32_t t[MAX_HISTORY];
    int32_t value[MAX_HISTORY];
    size_t count;
} history_t;

/* Pushes into the series and, when it accepts, into the history. */
static int push_both(rmgui_chart_series_t *s, history_t *h, uint32_t t, int32_t value)
{
    int rc = rmgui_chart_series_push(s, t, value);
    if (rc == 0 && h->count < MAX_HISTORY) {
        h->t[h->count] = t;
        h->value[h->count] = value;
        ++h->count;
    }
    return rc;
}

/* The samples a series of `capacity` keeps: the newest `capacity`. */
static size_t kept_from(const history_t *h, size_t capacity)
{
    return h->count > capacity ? h->count - capacity : 0;
}

static int in_window(uint32_t t, uint32_t t0, uint32_t t1)
{
    uint64_t d = (uint64_t)t + 0x100000000ull - t0;
    uint64_t span = (uint64_t)t1 + 0x100000000ull - t0;
    return d % 0x100000000ull <= span % 0x100000000ull;
}

/* The oracle's column membership: c * span <= d * n < (c + 1) * span, the
 * window's far end (d == span) belonging to column n - 1. */
static int in_column(uint64_t d, uint64_t span, uint64_t c, uint64_t n)
{
    if (d == span)
        return c == n - 1;
    return c * span <= d * n && d * n < (c + 1) * span;
}

static void oracle_columns(const history_t *h, size_t capacity, uint32_t t0, uint32_t t1,
                           rmgui_chart_column_t *out, size_t n)
{
    uint64_t span = (uint32_t)(t1 - t0);
    for (size_t c = 0; c < n; ++c) {
        int seen = 0;
        rmgui_chart_column_t col = {0, 0, 0, 0};
        for (size_t i = kept_from(h, capacity); i < h->count; ++i) {
            uint64_t d = (uint32_t)(h->t[i] - t0);
            if (!in_window(h->t[i], t0, t1) || !in_column(d, span, c, n))
                continue;
            if (!seen) {
                col.min = col.max = col.first = h->value[i];
                seen = 1;
            }
            if (h->value[i] < col.min)
                col.min = h->value[i];
            if (h->value[i] > col.max)
                col.max = h->value[i];
            col.last = h->value[i];
        }
        out[c] = col;
    }
}

static int same_column(rmgui_chart_column_t a, rmgui_chart_column_t b)
{
    return a.min == b.min && a.max == b.max && a.first == b.first && a.last == b.last;
}

/* The series holds exactly the newest `capacity` samples of the history. */
static int holds_history(const rmgui_chart_series_t *s, const history_t *h, size_t capacity)
{
    size_t from = kept_from(h, capacity);
    if (rmgui_chart_series_count(s) != h->count - from)
        return 0;
    for (size_t i = from; i < h->count; ++i) {
        uint32_t t = 0;
        int32_t v = 0;
        if (rmgui_chart_series_at(s, i - from, &t, &v) != 0 || t != h->t[i] ||
            v != h->value[i])
            return 0;
    }
    return 1;
}

/* A random value: extremes, small signed values or anything. */
static int32_t random_value(void)
{
    uint32_t r = next();
    switch (r % 5) {
    case 0: return INT32_MIN + (int32_t)(next() % 3);
    case 1: return INT32_MAX - (int32_t)(next() % 3);
    case 2: return (int32_t)(next() % 201) - 100;
    default: return (int32_t)next();
    }
}

/* Fills a series of `capacity` and the history with `pushes` samples from
 * `base`, time steps of 1..max_step ms. */
static void random_series(rmgui_chart_series_t *s, rmgui_chart_sample_t *slots,
                          size_t capacity, history_t *h, uint32_t base, int pushes,
                          uint32_t max_step)
{
    uint32_t t = base;
    rmgui_chart_series_init(s, slots, capacity);
    h->count = 0;
    for (int i = 0; i < pushes; ++i) {
        if (push_both(s, h, t, random_value()) != 0)
            expect(0, "series-random-push", "an increasing time was refused");
        t += 1u + next() % max_step;
    }
}

/* ------------------------------------------------------------- checks */

/* series-ring-order: after every push, index 0 is the oldest of the newest
 * `capacity` samples and the rest follow in push order, before and after
 * the ring wraps, for capacities 1..7. Catches the oldest read from the
 * write slot, the head not advanced on overwrite, the newest overwritten
 * instead of the oldest. */
static void check_ring_order(void)
{
    for (size_t capacity = 1; capacity <= 7; ++capacity) {
        rmgui_chart_sample_t slots[8];
        rmgui_chart_series_t s;
        history_t h = {{0}, {0}, 0};
        char detail[64];
        rmgui_chart_series_init(&s, slots, capacity);
        for (int i = 0; i < 20; ++i) {
            push_both(&s, &h, 100u * (uint32_t)i + 7u, i * 3 - 30);
            snprintf(detail, sizeof detail, "capacity %zu after push %d", capacity, i);
            expect(holds_history(&s, &h, capacity), "series-ring-order", detail);
        }
    }
}

/* series-push-order: a time equal to or before the newest is refused with
 * the series unchanged; the first push after init takes any time. Catches
 * an unordered push accepted, a refused push that still moved the ring. */
static void check_push_order(void)
{
    rmgui_chart_sample_t slots[4];
    rmgui_chart_series_t s, before;
    history_t h = {{0}, {0}, 0};
    rmgui_chart_series_init(&s, slots, 4);
    expect(push_both(&s, &h, 5000u, 1) == 0, "series-push-first", "first push refused");
    expect(push_both(&s, &h, 6000u, 2) == 0, "series-push-later", "later time refused");
    before = s;
    expect(push_both(&s, &h, 6000u, 3) == -1, "series-push-equal", "equal time accepted");
    expect(push_both(&s, &h, 5999u, 4) == -1, "series-push-older", "older time accepted");
    expect(push_both(&s, &h, 6000u + 0x80000000u, 4) == -1, "series-push-half",
           "a time 2^31 ahead (behind in wrapping order) accepted");
    expect(memcmp(&before, &s, sizeof s) == 0 && holds_history(&s, &h, 4),
           "series-push-unchanged", "a refused push changed the series");
    expect(push_both(&s, &h, 6000u + 0x7FFFFFFFu, 5) == 0, "series-push-far",
           "a time INT32_MAX ahead refused");
    rmgui_chart_series_init(&s, slots, 4);
    expect(push_both(&s, &h, 1u, 9) == 0 && rmgui_chart_series_count(&s) == 1,
           "series-push-reinit", "init did not empty the series");
}

/* series-wrap: times running through UINT32_MAX into 0 push in order, and
 * a window straddling the wrap selects exactly the samples in it for fit
 * and columns. Catches times compared or subtracted as signed 64-bit
 * integers (the samples after the wrap fall outside every window). */
static void check_wrap(void)
{
    rmgui_chart_sample_t slots[8];
    rmgui_chart_series_t s;
    history_t h = {{0}, {0}, 0};
    rmgui_chart_column_t got[4], want[4];
    int32_t v0 = 77, v1 = 77;
    uint32_t t0 = UINT32_MAX - 1u, t1 = 1u;
    rmgui_chart_series_init(&s, slots, 8);
    for (uint32_t k = 0; k < 7; ++k)
        expect(push_both(&s, &h, UINT32_MAX - 3u + k, (int32_t)(10 * k) - 25) == 0,
               "series-wrap-push", "a time past the wrap was refused");
    expect(holds_history(&s, &h, 8), "series-wrap-order", "samples out of order");
    rmgui_chart_series_fit(&s, t0, t1, &v0, &v1);
    /* t = UINT32_MAX - 1 .. 1 carry values -5, 5, 15, 25. */
    expect(v0 == -5 && v1 == 25, "series-wrap-fit", "fit across the wrap");
    expect(rmgui_chart_series_columns(&s, t0, t1, got, 4) == 4, "series-wrap-columns",
           "columns refused a window across the wrap");
    oracle_columns(&h, 8, t0, t1, want, 4);
    for (int c = 0; c < 4; ++c)
        expect(same_column(got[c], want[c]), "series-wrap-columns", "column mismatch");
    expect(got[0].first == -5 && got[1].first == 5 && got[2].first == 15 &&
               got[3].min == 25 && got[3].max == 25,
           "series-wrap-columns-values", "a sample past the wrap is missing");
}

/* series-columns-oracle: random series (extreme values, gaps, near the
 * wrap) reduced over random windows (before, after, straddling and inside
 * the data, spans shorter and longer than n) equal the brute-force columns:
 * min, max, first and last per column, empty columns {0, 0, 0, 0}, and
 * nothing written past n. Catches a column boundary off by one, the far end
 * dropped or put in a column n, first/last swapped, stale empty columns. */
static void check_columns_oracle(void)
{
    static rmgui_chart_sample_t slots[MAX_HISTORY];
    static history_t h;
    rmgui_chart_series_t s;
    char detail[128];
    rng = 0x1234567u;
    for (int round = 0; round < 400; ++round) {
        size_t capacity = 1 + next() % 96;
        int pushes = (int)(next() % 160);
        uint32_t max_step = 1u + next() % 40u;
        uint32_t base = round % 4 == 0 ? UINT32_MAX - next() % 2000u : next() % 100000u;
        rmgui_chart_column_t got[MAX_COLUMNS + 1], want[MAX_COLUMNS];
        size_t n = 1 + next() % MAX_COLUMNS;
        uint32_t t0 = base + (uint32_t)(next() % 6000u) - 1000u;
        uint32_t t1 = t0 + 1u + next() % (round % 3 == 0 ? 30u : 4000u);
        random_series(&s, slots, capacity, &h, base, pushes, max_step);
        got[n] = (rmgui_chart_column_t){11, 22, 33, 44};
        snprintf(detail, sizeof detail, "round %d n %zu span %lu", round, n,
                 (unsigned long)(uint32_t)(t1 - t0));
        expect(rmgui_chart_series_columns(&s, t0, t1, got, n) == n, "series-columns-count",
               detail);
        oracle_columns(&h, capacity, t0, t1, want, n);
        for (size_t c = 0; c < n; ++c)
            if (!same_column(got[c], want[c])) {
                expect(0, "series-columns-oracle", detail);
                break;
            }
        expect(same_column(got[n], (rmgui_chart_column_t){11, 22, 33, 44}),
               "series-columns-bound", detail);
    }
}

/* series-columns-edges: samples exactly on column boundaries and on both
 * window ends land where the floor rule puts them: with span 10 and n 4,
 * d = 0, 2 in column 0, d = 3 in column 1, d = 5 (on the 1|2 boundary), 7
 * in column 2, d = 8, 10 in column 3; d = 11 and t0 - 1 are outside.
 * Catches rounding instead of flooring, a half-open window dropping t1,
 * t0 - 1 wrapping in. */
static void check_column_edges(void)
{
    rmgui_chart_sample_t slots[16];
    rmgui_chart_series_t s;
    static const uint32_t d[] = {0, 2, 3, 5, 7, 8, 10, 11};
    rmgui_chart_column_t got[4];
    rmgui_chart_series_init(&s, slots, 16);
    rmgui_chart_series_push(&s, 999u, -1000);
    for (int i = 0; i < 8; ++i)
        rmgui_chart_series_push(&s, 1000u + d[i], (int32_t)d[i]);
    rmgui_chart_series_columns(&s, 1000u, 1010u, got, 4);
    expect(same_column(got[0], (rmgui_chart_column_t){0, 2, 0, 2}), "series-edges-0", "d 0..2");
    expect(same_column(got[1], (rmgui_chart_column_t){3, 3, 3, 3}), "series-edges-1", "d 3");
    expect(same_column(got[2], (rmgui_chart_column_t){5, 7, 5, 7}), "series-edges-2", "d 5..7");
    expect(same_column(got[3], (rmgui_chart_column_t){8, 10, 8, 10}), "series-edges-3",
           "d 8..10, t1 included");
    rmgui_chart_series_columns(&s, 1000u, 1010u, got, 1);
    expect(same_column(got[0], (rmgui_chart_column_t){0, 10, 0, 10}), "series-edges-n1",
           "one column holds the whole window");
}

/* series-fit: fit equals the brute-force min and max over the window, and
 * leaves its outputs for a window holding no sample. Catches the window
 * ends excluded, the outputs zeroed when empty. */
static void check_fit(void)
{
    static rmgui_chart_sample_t slots[MAX_HISTORY];
    static history_t h;
    rmgui_chart_series_t s;
    rng = 0xBADC0DEu;
    for (int round = 0; round < 200; ++round) {
        size_t capacity = 1 + next() % 64;
        uint32_t base = round % 2 ? UINT32_MAX - next() % 500u : next() % 5000u;
        uint32_t t0 = base + (uint32_t)(next() % 3000u) - 500u;
        uint32_t t1 = t0 + 1u + next() % 800u;
        int32_t v0 = 1234567, v1 = -1234567, lo = INT32_MAX, hi = INT32_MIN;
        int seen = 0;
        int pushes = (int)(next() % 100);
        uint32_t max_step = 1u + next() % 30u;
        random_series(&s, slots, capacity, &h, base, pushes, max_step);
        for (size_t i = kept_from(&h, capacity); i < h.count; ++i)
            if (in_window(h.t[i], t0, t1)) {
                lo = h.value[i] < lo ? h.value[i] : lo;
                hi = h.value[i] > hi ? h.value[i] : hi;
                seen = 1;
            }
        rmgui_chart_series_fit(&s, t0, t1, &v0, &v1);
        if (seen)
            expect(v0 == lo && v1 == hi, "series-fit", "min/max over the window");
        else
            expect(v0 == 1234567 && v1 == -1234567, "series-fit-empty",
                   "an empty window changed the outputs");
    }
}

/* series-refusal: NULL series, NULL outputs, a zero-initialised or
 * slot-less series, out-of-range indices, n 0 and invalid windows (t0 ==
 * t1, t1 more than INT32_MAX after t0) refuse without writing and without
 * crashing. */
static void check_refusal(void)
{
    rmgui_chart_sample_t slots[4];
    rmgui_chart_series_t s, zero;
    rmgui_chart_column_t cols[2] = {{1, 2, 3, 4}, {1, 2, 3, 4}};
    uint32_t t = 42;
    int32_t v = 42, v0 = 42, v1 = 42;
    memset(&zero, 0, sizeof zero);
    expect(rmgui_chart_series_push(NULL, 1, 1) == -1, "series-refuse-push-null", "NULL");
    expect(rmgui_chart_series_push(&zero, 1, 1) == -1, "series-refuse-push-zero", "zeroed");
    rmgui_chart_series_init(&s, NULL, 4);
    expect(rmgui_chart_series_push(&s, 1, 1) == -1, "series-refuse-push-noslots", "NULL slots");
    rmgui_chart_series_init(&s, slots, 0);
    expect(rmgui_chart_series_push(&s, 1, 1) == -1, "series-refuse-push-cap0", "capacity 0");
    rmgui_chart_series_init(NULL, slots, 4);
    expect(rmgui_chart_series_count(NULL) == 0, "series-refuse-count", "NULL");
    rmgui_chart_series_init(&s, slots, 4);
    rmgui_chart_series_push(&s, 10, 5);
    expect(rmgui_chart_series_at(&s, 1, &t, &v) == -1 && t == 42 && v == 42,
           "series-refuse-at-range", "index past the count");
    expect(rmgui_chart_series_at(NULL, 0, &t, &v) == -1, "series-refuse-at-null", "NULL");
    expect(rmgui_chart_series_at(&s, 0, NULL, NULL) == 0, "series-at-null-outputs",
           "NULL outputs refused");
    rmgui_chart_series_fit(&s, 10, 10, &v0, &v1);
    rmgui_chart_series_fit(&s, 11, 9, &v0, &v1);
    rmgui_chart_series_fit(&s, 0, 0x80000000u, &v0, &v1);
    rmgui_chart_series_fit(NULL, 0, 20, &v0, &v1);
    rmgui_chart_series_fit(&s, 0, 20, NULL, &v1);
    expect(v0 == 42 && v1 == 42, "series-refuse-fit", "invalid fit wrote");
    expect(rmgui_chart_series_columns(&s, 10, 10, cols, 2) == 0 &&
               rmgui_chart_series_columns(&s, 0, 0x80000000u, cols, 2) == 0 &&
               rmgui_chart_series_columns(&s, 0, 20, cols, 0) == 0 &&
               rmgui_chart_series_columns(&s, 0, 20, NULL, 2) == 0 &&
               rmgui_chart_series_columns(NULL, 0, 20, cols, 2) == 0,
           "series-refuse-columns", "invalid columns call not refused");
    expect(same_column(cols[0], (rmgui_chart_column_t){1, 2, 3, 4}) &&
               same_column(cols[1], (rmgui_chart_column_t){1, 2, 3, 4}),
           "series-refuse-columns-unchanged", "a refused call wrote");
    expect(rmgui_chart_series_columns(&s, 0, 0x7FFFFFFFu, cols, 2) == 2 &&
               cols[0].min == 5,
           "series-columns-max-span", "a window of INT32_MAX ms refused");
}

/* ------------------------------------------------------------- digest */

static uint32_t fnv;

static void hash_bytes(const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    for (size_t i = 0; i < n; ++i) {
        fnv ^= b[i];
        fnv *= 16777619u;
    }
}

static void hash_i32(int32_t v)
{
    uint32_t u = (uint32_t)v;
    uint8_t b[4] = {(uint8_t)u, (uint8_t)(u >> 8), (uint8_t)(u >> 16), (uint8_t)(u >> 24)};
    hash_bytes(b, 4);
}

/* Columns of random series over random windows, the wrap among them. */
static int print_digest(void)
{
    static rmgui_chart_sample_t slots[MAX_HISTORY];
    static history_t h;
    rmgui_chart_series_t s;
    rng = 0x9E3779B9u;
    for (int round = 0; round < 64; ++round) {
        rmgui_chart_column_t cols[MAX_COLUMNS];
        size_t n = 1 + next() % MAX_COLUMNS;
        uint32_t base = round % 2 ? UINT32_MAX - next() % 3000u : next();
        uint32_t t0 = base + next() % 2000u, t1 = t0 + 1u + next() % 5000u;
        int32_t v0 = 0, v1 = 0;
        size_t capacity = 1 + next() % 200;
        int pushes = (int)(next() % 300);
        uint32_t max_step = 1u + next() % 50u;
        random_series(&s, slots, capacity, &h, base, pushes, max_step);
        size_t written = rmgui_chart_series_columns(&s, t0, t1, cols, n);
        for (size_t c = 0; c < written; ++c) {
            hash_i32(cols[c].min);
            hash_i32(cols[c].max);
            hash_i32(cols[c].first);
            hash_i32(cols[c].last);
        }
        rmgui_chart_series_fit(&s, t0, t1, &v0, &v1);
        hash_i32(v0);
        hash_i32(v1);
        hash_i32((int32_t)rmgui_chart_series_count(&s));
    }
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    fnv = 2166136261u;
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        return print_digest();
    if (argc != 1) {
        fprintf(stderr, "usage: test-chart_series [--digest]\n");
        return 2;
    }
    check_ring_order();
    check_push_order();
    check_wrap();
    check_columns_oracle();
    check_column_edges();
    check_fit();
    check_refusal();
    if (failures != 0) {
        printf("chart_series: %d FAILED\n", failures);
        return 1;
    }
    printf("chart_series: PASS\n");
    return 0;
}
