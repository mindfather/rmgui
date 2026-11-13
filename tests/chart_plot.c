/*
 * The chart plot painters of chart_plot.h and chart_spark.h, through the
 * installed headers and the link contract only. Every geometry check paints
 * onto a transparent framebuffer in OVER mode and reads the alpha channel
 * back, where a single opaque-colour paint leaves exactly the aa coverage,
 * so the painted bytes pin the suite mapping rule. Each check names the
 * invariant it holds and, in its comment, the wrong implementation that
 * breaks it.
 *
 * usage: test-chart_plot [--digest] FONT
 *        with --digest one line digest=<fnv-1a 32, 8 hex digits> hashing a
 *        fixed scene of every painter; the line must be equal on every
 *        target (native, wasm, wasm-eh).
 */
#include "rmgui/rmgui.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* Transparent, so an opaque paint reads back as pure coverage. */
static const rmgui_color_t CLEAR = {0, 0, 0, 0};
static const rmgui_color_t S0 = {230, 57, 70, 255};
static const rmgui_color_t S1 = {42, 157, 143, 255};
static const rmgui_color_t S2 = {69, 123, 157, 255};
static const rmgui_color_t CROSS = {255, 255, 255, 255};
static const rmgui_color_t INK = {20, 24, 28, 255};

/* The plot rect of most scenes: columns 10..49, rows 8..37. */
static const rmgui_rect_t RECT = {10, 8, 40, 30};
/* Window v0=0 v1=100 t0=0 t1=90: x = 10 + t*40/90, y = 8 + (100-v)*3/10. */
static const rmgui_chart_view_t VIEW = {0, 100, 0, 90};
/* Window t1=80; the column scenes use n = 3. */
static const rmgui_chart_view_t VIEW80 = {0, 100, 0, 80};

static rmgui_font_t font;
static unsigned char *font_bytes;

/* ---------------------------------------------------------- utilities */

static void alloc_fb(rmgui_fb_t *fb, int w, int h)
{
    if (rmgui_fb_alloc(fb, w, h) != 0) {
        printf("FAIL rmgui_fb_alloc %dx%d\n", w, h);
        exit(1);
    }
}

static rmgui_color_t pixel(const rmgui_fb_t *fb, int x, int y)
{
    const uint8_t *px = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
    rmgui_color_t c = {px[0], px[1], px[2], px[3]};
    return c;
}

static int alpha_at(const rmgui_fb_t *fb, int x, int y)
{
    return pixel(fb, x, y).a;
}

static int same_color(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static void clear_fb(rmgui_fb_t *fb)
{
    rmgui_fb_clear(fb, CLEAR);
}

/* Every channel varies, alpha included — the refusals' ground and the
 * digest scene's ground. */
static void pattern(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            uint8_t *px = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
            px[0] = (uint8_t)(x * 37 + y * 11);
            px[1] = (uint8_t)(x * 5 + y * 29);
            px[2] = (uint8_t)((x * 13) ^ (y * 7));
            px[3] = (uint8_t)(((x + y) % 5 == 0) ? 255 : (x * 3 + y * 17) * 7);
        }
}

/* The resolved chart roles the painters read, every alpha opaque; built
 * once. The style leg's flat fields (series, crosshair) are hand-set: the
 * painters read roles, not a class. */
static const rmgui_style_resolved_t *chart_rs(void)
{
    static rmgui_style_resolved_t rs;
    static int done;
    if (!done) {
        memset(&rs, 0, sizeof rs);
        rs.text = INK;
        rs.crosshair = CROSS;
        rs.series[0] = S0;
        rs.series[1] = S1;
        rs.series[2] = S2;
        done = 1;
    }
    return &rs;
}

/* A series holding `n` pushed samples (strictly increasing t). */
static rmgui_chart_series_t make_series(rmgui_chart_sample_t *slots, size_t cap,
                                        const rmgui_chart_sample_t *in, size_t n)
{
    rmgui_chart_series_t s;
    rmgui_chart_series_init(&s, slots, cap);
    for (size_t i = 0; i < n; ++i)
        if (rmgui_chart_series_push(&s, in[i].t, in[i].value) != 0) {
            printf("FAIL fixture push %zu refused\n", i);
            exit(1);
        }
    return s;
}

/* Runs of exactly `c` along row `y`: contiguous same-colour spans. */
static int color_runs(const rmgui_fb_t *fb, int y, rmgui_color_t c)
{
    int runs = 0;
    int inside = 0;
    for (int x = 0; x < fb->width; ++x) {
        int match = same_color(pixel(fb, x, y), c);
        if (match && !inside)
            ++runs;
        inside = match;
    }
    return runs;
}

/* Pixels where the two framebuffers' row `y` differ in alpha: the text a
 * legend pass adds over a pass whose rs->text carries alpha 0 (glyph rgb
 * is coverage-scaled over the transparent ground, so matching the ink
 * colour exactly cannot see partial-coverage pixels). */
static int row_diffs(const rmgui_fb_t *a, const rmgui_fb_t *b, int y)
{
    int n = 0;
    for (int x = 0; x < a->width; ++x)
        if (alpha_at(a, x, y) != alpha_at(b, x, y))
            ++n;
    return n;
}

/* ------------------------------------------------------------- checks */

/* line-vertical: the 1 px stroke runs through the mapped cell's centre, so
 * the cell column is fully covered end to end except the two terminal
 * cells at half coverage (the butt planes cut at their centres), and the
 * neighbour columns stay untouched. The fixture is asymmetric about the
 * window's midpoint on purpose: a y axis mapped non-inverted (v1 at the
 * bottom) moves the painted rows to 15..35 and fails. */
static void check_line_vertical(void)
{
    rmgui_fb_t fb = {0};
    rmgui_chart_sample_t slots[4];
    const rmgui_chart_sample_t in[] = {{0, 25}, {1, 90}};
    rmgui_chart_series_t s = make_series(slots, 4, in, 2);
    alloc_fb(&fb, 56, 40);
    clear_fb(&fb);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    /* t=0 -> x 10, v=25 -> y 30; t=1 -> x 10, v=90 -> y 11 */
    for (int y = 12; y <= 29; ++y)
        expect(alpha_at(&fb, 10, y) == 255, "line-vertical", "middle column full");
    expect(alpha_at(&fb, 10, 11) == 128 && alpha_at(&fb, 10, 30) == 128,
           "line-vertical", "terminal cells at half coverage");
    for (int y = 0; y < 40; ++y) {
        expect(alpha_at(&fb, 9, y) == 0 && alpha_at(&fb, 11, y) == 0, "line-vertical",
               "neighbour columns untouched");
        if (y < 11 || y > 30)
            expect(alpha_at(&fb, 10, y) == 0, "line-vertical",
                   "nothing beyond the butt planes");
    }
    rmgui_fb_free(&fb);
}

/* line-horizontal: the stroke runs through row 23's cell exactly, the end
 * cells half covered, rows above and below untouched. */
static void check_line_horizontal(void)
{
    rmgui_fb_t fb = {0};
    rmgui_chart_sample_t slots[4];
    const rmgui_chart_sample_t in[] = {{0, 50}, {88, 50}};
    rmgui_chart_series_t s = make_series(slots, 4, in, 2);
    alloc_fb(&fb, 56, 40);
    clear_fb(&fb);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    /* v=50 -> y 23; t=0 -> x 10; t=88 -> x 49: the stroke runs cell centre
     * to cell centre, so both end cells are half covered */
    for (int x = 11; x <= 48; ++x)
        expect(alpha_at(&fb, x, 23) == 255, "line-horizontal", "middle row full");
    expect(alpha_at(&fb, 10, 23) == 128 && alpha_at(&fb, 49, 23) == 128,
           "line-horizontal", "end cells at half coverage");
    expect(alpha_at(&fb, 50, 23) == 0, "line-horizontal", "butt end past x=49");
    expect(alpha_at(&fb, 9, 23) == 0, "line-horizontal", "nothing left of x=10");
    for (int x = 0; x < 56; ++x)
        expect(alpha_at(&fb, x, 22) == 0 && alpha_at(&fb, x, 24) == 0,
               "line-horizontal", "the stroke stays inside its row");
    rmgui_fb_free(&fb);
}

/* clamp: values above v1 paint on the top row, below v0 stop at the bottom
 * row; timestamps past t1 clamp to the last column and a wrapped t reads
 * as before t0. An implementation that drops out-of-view samples paints
 * nothing here. */
static void check_clamp(void)
{
    rmgui_fb_t fb = {0};
    rmgui_chart_sample_t slots[4];
    alloc_fb(&fb, 56, 40);
    /* v=200 clamps to y=8 (top row), v=-50 to y=37 (bottom row) */
    const rmgui_chart_sample_t vert[] = {{0, 200}, {1, -50}};
    rmgui_chart_series_t s = make_series(slots, 4, vert, 2);
    clear_fb(&fb);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    expect(alpha_at(&fb, 10, 8) == 128, "clamp",
           "above-view value on the top row (terminal cell)");
    for (int y = 9; y <= 36; ++y)
        expect(alpha_at(&fb, 10, y) == 255, "clamp", "segment down the rect");
    expect(alpha_at(&fb, 10, 37) == 128, "clamp",
           "bottom row reached, terminal cell half");
    expect(alpha_at(&fb, 10, 7) == 0, "clamp", "nothing above the rect");
    /* t=200 past t1=90 clamps to x=49; the wrapped t=0xFFFFFFFF reads as
     * t=-1 relative to t0=0 and clamps to x=10 */
    const rmgui_chart_sample_t horiz[] = {{0xFFFFFFFFu, 50}, {1, 50}, {200, 50}};
    s = make_series(slots, 4, horiz, 3);
    clear_fb(&fb);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    for (int x = 11; x <= 48; ++x)
        expect(alpha_at(&fb, x, 23) == 255, "clamp", "row across the clamped span");
    expect(alpha_at(&fb, 10, 23) == 128 && alpha_at(&fb, 49, 23) == 128, "clamp",
           "end cells at half coverage");
    expect(alpha_at(&fb, 50, 23) == 0, "clamp", "nothing right of the rect");
    expect(alpha_at(&fb, 49, 22) == 0, "clamp", "the stroke stays in its row");
    rmgui_fb_free(&fb);
}

/* line-dense: 4000 samples over 40 pixel columns, a hundred per column.
 * Every column's value extent [min, max] is painted end to end (interior
 * rows opaque, both extreme rows at least half covered), and a RECORD
 * target receives at most one connector and one vertical segment per
 * column rather than one segment per sample. A painter that walks every
 * sample records 3999 segments; one that drops the interior extremes
 * leaves rows of a column unpainted and fails the envelope. */
static void check_line_dense(void)
{
    enum { N = 4000, COLS = 40 };
    static rmgui_chart_sample_t slots[N];
    static int32_t vals[N];
    static rmgui_draw_command_t commands[4 * N];
    static unsigned char payload[1 << 16];
    static rmgui_draw_resource_t resources[4];
    const rmgui_chart_view_t view = {0, 100, 0, N - 1};
    rmgui_chart_series_t s;
    rmgui_chart_series_init(&s, slots, N);
    for (int i = 0; i < N; ++i) {
        vals[i] = (i * 37 + (i / 7) * 53) % 101;
        if (rmgui_chart_series_push(&s, (uint32_t)i, vals[i]) != 0) {
            printf("FAIL fixture push %d refused\n", i);
            exit(1);
        }
    }
    int lo[COLS], hi[COLS];
    for (int c = 0; c < COLS; ++c) {
        lo[c] = 1 << 20;
        hi[c] = -1;
    }
    for (int i = 0; i < N; ++i) {
        int c = (int)((int64_t)i * COLS / (N - 1));
        if (c > COLS - 1)
            c = COLS - 1; /* the suite mapping clamps the last column */
        int y = 8 + (100 - vals[i]) * 30 / 100;
        if (y > 37)
            y = 37; /* v == v0 sits on the rect's last row */
        if (y < lo[c])
            lo[c] = y;
        if (y > hi[c])
            hi[c] = y;
    }
    rmgui_fb_t fb = {0};
    alloc_fb(&fb, 56, 40);
    clear_fb(&fb);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &view, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    for (int c = 0; c < COLS; ++c) {
        for (int y = lo[c] + 1; y < hi[c]; ++y)
            expect(alpha_at(&fb, 10 + c, y) == 255, "line-dense",
                   "interior of a column's extent opaque");
        expect(alpha_at(&fb, 10 + c, lo[c]) >= 128 && alpha_at(&fb, 10 + c, hi[c]) >= 128,
               "line-dense", "both extreme rows of a column painted");
    }
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 4 * N,
        .resources = resources, .resource_capacity = 4,
        .payload = payload, .payload_capacity = sizeof payload};
    rmgui_target_t target = rmgui_target_record(&stream, 56, 40);
    rmgui_chart_plot_samples_to(&target, RECT, RECT, &view, chart_rs(), &s, 0,
                                RMGUI_CHART_PLOT_LINE);
    size_t segments = 0;
    for (size_t i = 0; i < stream.command_count; ++i)
        segments += commands[i].op == RMGUI_CMD_AA_LINE;
    expect(segments > 0 && segments <= 2 * COLS, "line-dense",
           "segments bounded by the plot's pixel columns");
    rmgui_fb_free(&fb);
}

/* area: the fill under the line runs to the rect's bottom row on every
 * column between the first and last sample's x, interpolated, and nothing
 * paints above the line. A fill drawn to v0's row instead of the rect
 * bottom leaves the bottom rows empty and fails. */
static void check_area(void)
{
    rmgui_fb_t fb = {0};
    rmgui_chart_sample_t slots[4];
    const rmgui_chart_sample_t flat[] = {{0, 50}, {90, 50}};
    rmgui_chart_series_t s = make_series(slots, 4, flat, 2);
    alloc_fb(&fb, 56, 40);
    clear_fb(&fb);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_AREA);
    for (int x = 10; x <= 49; ++x)
        for (int y = 23; y <= 37; ++y)
            expect(alpha_at(&fb, x, y) == 255, "area", "opaque fill under the line");
    for (int x = 0; x < 56; ++x)
        expect(alpha_at(&fb, x, 22) == 0, "area",
               "the line rides inside row 23, nothing on 22");
    expect(alpha_at(&fb, 30, 21) == 0, "area", "nothing above the line");
    expect(alpha_at(&fb, 9, 30) == 0 && alpha_at(&fb, 50, 30) == 0, "area",
           "the fill stays inside the rect");
    /* interpolated fill: v falls linearly, so each column's fill top
     * descends left to right (v(x) = 75 - 50*(x-10)/40) */
    const rmgui_chart_sample_t slope[] = {{0, 75}, {90, 25}};
    s = make_series(slots, 4, slope, 2);
    clear_fb(&fb);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_AREA);
    /* column 44: v 33 -> fill from y 28; column 45: v 32 -> y 28;
     * column 46: v 30 -> y 29 — the fill top steps down */
    expect(alpha_at(&fb, 44, 28) == 255 && alpha_at(&fb, 44, 37) == 255, "area",
           "fill from its interpolated top to the bottom row");
    expect(alpha_at(&fb, 44, 26) == 0, "area", "clearly above the descending line");
    expect(alpha_at(&fb, 45, 28) == 255, "area", "fill continues at column 45");
    expect(alpha_at(&fb, 46, 29) == 255, "area", "fill top stepped down at 46");
    expect(alpha_at(&fb, 46, 28) > 0 && alpha_at(&fb, 46, 28) < 255 &&
               alpha_at(&fb, 46, 27) == 0,
           "area", "the line's partial coverage rides above the stepped fill");
    rmgui_fb_free(&fb);
}

/* band over columns: extents equal the column min/max rows, inclusive, a
 * flat column paints its single row, and the {0,0,0,0} sentinel paints
 * nothing. A band that paints min..max unordered paints an empty rect and
 * fails; one that drops the sentinel check paints y(0) gaps and fails. */
static void check_band_columns(void)
{
    rmgui_fb_t fb = {0};
    alloc_fb(&fb, 56, 40);
    const rmgui_chart_column_t cols[3] = {
        {25, 75, 25, 75},
        {0, 0, 0, 0}, /* no data in this column */
        {50, 50, 50, 50},
    };
    clear_fb(&fb);
    rmgui_chart_plot_columns(&fb, RECT, RECT, &VIEW80, chart_rs(), cols, 3, 0,
                             RMGUI_CHART_PLOT_BAND);
    /* n=3 over x 10..49: column i spans [10 + i*40/3, 10 + (i+1)*40/3) */
    for (int x = 10; x < 23; ++x) {
        for (int y = 15; y <= 30; ++y)
            expect(alpha_at(&fb, x, y) == 255, "band-columns",
                   "extent from y(max) to y(min)");
        expect(alpha_at(&fb, x, 14) == 0 && alpha_at(&fb, x, 31) == 0, "band-columns",
               "nothing outside the min/max extent");
    }
    for (int x = 23; x < 36; ++x)
        for (int y = 8; y <= 37; ++y)
            expect(alpha_at(&fb, x, y) == 0, "band-columns",
                   "the zero sentinel column paints nothing");
    for (int x = 36; x <= 49; ++x) {
        expect(alpha_at(&fb, x, 23) == 255, "band-columns", "flat column row");
        expect(alpha_at(&fb, x, 22) == 0 && alpha_at(&fb, x, 24) == 0, "band-columns",
               "flat column is one row");
    }
    rmgui_fb_free(&fb);
}

/* band over samples: every column holding a sample spans its min..max rows;
 * a column between two samples paints nothing. */
static void check_band_samples(void)
{
    rmgui_fb_t fb = {0};
    rmgui_chart_sample_t slots[8];
    alloc_fb(&fb, 56, 40);
    /* t 0 and 1 share column 10 with v 25/75 -> rows 30/15; t 45 is
     * column 30 alone at v 50 -> row 23 */
    const rmgui_chart_sample_t in[] = {{0, 25}, {1, 75}, {45, 50}};
    rmgui_chart_series_t s = make_series(slots, 8, in, 3);
    clear_fb(&fb);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_BAND);
    for (int y = 15; y <= 30; ++y)
        expect(alpha_at(&fb, 10, y) == 255, "band-samples", "column extent");
    expect(alpha_at(&fb, 30, 23) == 255, "band-samples", "single-sample column");
    expect(alpha_at(&fb, 20, 23) == 0, "band-samples", "empty column between");
    expect(alpha_at(&fb, 11, 23) == 0, "band-samples", "extent stays one column");
    rmgui_fb_free(&fb);
}

/* hit: nearest sample's index, ties toward the older sample; every refusal
 * returns -1. A tie broken toward the newer sample (<=) fails. */
static void check_hit(void)
{
    rmgui_chart_sample_t slots[8];
    /* x(t) = 10 + t*40/90: 10, 14, 30, 45, 49 */
    const rmgui_chart_sample_t in[] = {
        {0, 10}, {10, 20}, {45, 30}, {80, 40}, {89, 50},
    };
    rmgui_chart_series_t s = make_series(slots, 8, in, 5);
    size_t idx = 99;
    expect(rmgui_chart_plot_hit(&RECT, &VIEW, &s, 10, &idx) == 0 && idx == 0, "hit",
           "left edge hits the first sample");
    expect(rmgui_chart_plot_hit(&RECT, &VIEW, &s, 49, &idx) == 0 && idx == 4, "hit",
           "right edge hits the last sample");
    expect(rmgui_chart_plot_hit(&RECT, &VIEW, &s, 22, &idx) == 0 && idx == 1, "hit",
           "a tie goes to the older sample");
    expect(rmgui_chart_plot_hit(&RECT, &VIEW, &s, 21, &idx) == 0 && idx == 1, "hit",
           "just left of the tie still the older side");
    expect(rmgui_chart_plot_hit(&RECT, &VIEW, &s, 23, &idx) == 0 && idx == 2, "hit",
           "past the tie the newer sample wins");
    expect(rmgui_chart_plot_hit(&RECT, &VIEW, &s, 9, &idx) == -1, "hit",
           "x left of the rect refused");
    expect(rmgui_chart_plot_hit(&RECT, &VIEW, &s, 50, &idx) == -1, "hit",
           "x right of the rect refused");
    expect(rmgui_chart_plot_hit(&RECT, &VIEW, &s, 22, NULL) == -1, "hit",
           "NULL idx refused");
    expect(rmgui_chart_plot_hit(NULL, &VIEW, &s, 22, &idx) == -1, "hit",
           "NULL rect refused");
    expect(rmgui_chart_plot_hit(&RECT, NULL, &s, 22, &idx) == -1, "hit",
           "NULL view refused");
    expect(rmgui_chart_plot_hit(&RECT, &VIEW, NULL, 22, &idx) == -1, "hit",
           "NULL series refused");
    const rmgui_rect_t empty = {0, 0, 0, 0};
    expect(rmgui_chart_plot_hit(&empty, &VIEW, &s, 0, &idx) == -1, "hit",
           "empty rect refused");
    const rmgui_chart_view_t inverted = {100, 0, 0, 90};
    expect(rmgui_chart_plot_hit(&RECT, &inverted, &s, 22, &idx) == -1, "hit",
           "inverted view refused");
    const rmgui_chart_view_t flat = {0, 100, 45, 45};
    expect(rmgui_chart_plot_hit(&RECT, &flat, &s, 22, &idx) == -1, "hit",
           "empty window refused");
    rmgui_chart_series_t none;
    rmgui_chart_series_init(&none, slots, 8);
    expect(rmgui_chart_plot_hit(&RECT, &VIEW, &none, 22, &idx) == -1, "hit",
           "empty series refused");
}

/* refusals: every refused painter leaves the framebuffer byte-identical. */
static void check_refusals(void)
{
    rmgui_fb_t fb = {0}, before = {0};
    rmgui_chart_sample_t slots[8];
    const rmgui_chart_sample_t in[] = {{0, 25}, {45, 75}, {90, 50}};
    rmgui_chart_series_t s = make_series(slots, 8, in, 3);
    alloc_fb(&fb, 56, 40);
    alloc_fb(&before, 56, 40);
    pattern(&fb);
    memcpy(before.pixels, fb.pixels, (size_t)fb.width * (size_t)fb.height * 4);

    const rmgui_chart_view_t flat_t = {0, 100, 45, 45};
    const rmgui_chart_view_t flat_v = {50, 50, 0, 90};
    const rmgui_chart_view_t inv_t = {0, 100, 90, 0};
    const rmgui_chart_view_t inv_v = {100, 0, 0, 90};
    const rmgui_rect_t empty = {5, 5, 0, 10};

    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), NULL, 0,
                             RMGUI_CHART_PLOT_LINE);
    rmgui_chart_plot_samples(&fb, RECT, RECT, NULL, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, NULL, &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    rmgui_chart_plot_samples(&fb, empty, RECT, &VIEW, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &flat_t, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &flat_v, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &inv_t, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &inv_v, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, -1,
                             RMGUI_CHART_PLOT_LINE);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 6,
                             RMGUI_CHART_PLOT_LINE);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 0, 8u);
    rmgui_chart_plot_samples(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE | 8u);
    rmgui_chart_plot_columns(&fb, RECT, RECT, &VIEW, chart_rs(), NULL, 3, 0,
                             RMGUI_CHART_PLOT_BAND);
    const rmgui_chart_column_t cols[1] = {{25, 75, 25, 75}};
    rmgui_chart_plot_columns(&fb, RECT, RECT, &VIEW, chart_rs(), cols, 0, 0,
                             RMGUI_CHART_PLOT_BAND);
    rmgui_chart_plot_columns(&fb, RECT, RECT, &inv_v, chart_rs(), cols, 1, 0,
                             RMGUI_CHART_PLOT_BAND);
    rmgui_chart_crosshair_paint(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 3, &font,
                                13);
    rmgui_chart_crosshair_paint(&fb, RECT, RECT, &VIEW, NULL, &s, 0, &font, 13);
    rmgui_chart_crosshair_paint(&fb, RECT, RECT, &flat_t, chart_rs(), &s, 0, &font,
                                13);
    rmgui_chart_spark_paint(&fb, RECT, RECT, chart_rs(), NULL, 0, 0);
    rmgui_chart_spark_paint(&fb, empty, RECT, chart_rs(), &s, 0, 0);
    rmgui_chart_spark_paint(&fb, RECT, RECT, chart_rs(), &s, 7, 0);
    rmgui_chart_series_t one = make_series(slots, 8, in, 1);
    rmgui_chart_spark_paint(&fb, RECT, RECT, chart_rs(), &one, 0, 0);
    rmgui_chart_spark_paint(&fb, RECT, RECT, chart_rs(), &one, 0, 1);

    expect(memcmp(fb.pixels, before.pixels,
                  (size_t)fb.width * (size_t)fb.height * 4) == 0,
           "refusals", "every refused call paints nothing");
    rmgui_fb_free(&fb);
    rmgui_fb_free(&before);
}

/* crosshair: the hairline spans the rect at the sample's column and the
 * dot straddles the sample pixel; a clip cuts the hairline. An index out
 * of range paints nothing (covered in check_refusals). */
static void check_crosshair(void)
{
    rmgui_fb_t fb = {0};
    rmgui_chart_sample_t slots[8];
    const rmgui_chart_sample_t in[] = {{0, 50}, {45, 75}, {90, 25}};
    rmgui_chart_series_t s = make_series(slots, 8, in, 3);
    alloc_fb(&fb, 56, 40);
    clear_fb(&fb);
    rmgui_chart_crosshair_paint(&fb, RECT, RECT, &VIEW, chart_rs(), &s, 1, &font, 13);
    /* idx 1: x 30, y 15 */
    for (int y = 8; y <= 37; ++y)
        expect(same_color(pixel(&fb, 30, y), CROSS), "crosshair",
               "hairline down the sample column");
    expect(alpha_at(&fb, 31, 15) > 0, "crosshair", "the dot straddles the column");
    expect(alpha_at(&fb, 29, 15) > 0, "crosshair", "the dot's disc is symmetric");
    expect(alpha_at(&fb, 20, 15) == 0, "crosshair", "no hairline off the column");
    const rmgui_rect_t clip = {20, 10, 11, 20};
    clear_fb(&fb);
    rmgui_chart_crosshair_paint(&fb, RECT, clip, &VIEW, chart_rs(), &s, 1, &font, 13);
    expect(alpha_at(&fb, 30, 9) == 0 && alpha_at(&fb, 30, 30) == 0, "crosshair",
           "the clip cuts the hairline");
    for (int y = 10; y <= 29; ++y)
        expect(alpha_at(&fb, 30, y) == 255, "crosshair", "hairline inside the clip");
    rmgui_fb_free(&fb);
}

/* legend: one swatch per entry in its series colour, text between entries,
 * left to right; a row too narrow ends cleanly with whole entries only. */
static void check_legend(void)
{
    rmgui_fb_t fb = {0};
    alloc_fb(&fb, 224, 24);
    const char *names[] = {"one", "two", "three"};
    const uint32_t lens[] = {3, 3, 5};
    const rmgui_rect_t wide = {0, 4, 224, 16};
    clear_fb(&fb);
    rmgui_chart_legend_paint(&fb, wide, wide, chart_rs(), &font, 13, names, lens, 3);
    int mid = wide.y + 6;
    expect(color_runs(&fb, mid, S0) == 1, "legend", "first swatch present");
    expect(color_runs(&fb, mid, S1) == 1, "legend", "second swatch present");
    expect(color_runs(&fb, mid, S2) == 1, "legend", "third swatch present");
    expect(color_runs(&fb, mid, CROSS) == 0, "legend", "no stray colours");

    /* the names: pixels a pass with opaque rs->text adds over a pass whose
     * rs->text carries alpha 0 */
    rmgui_fb_t no_text = {0};
    alloc_fb(&no_text, 224, 24);
    rmgui_style_resolved_t muted = *chart_rs();
    muted.text = (rmgui_color_t){20, 24, 28, 0};
    clear_fb(&no_text);
    rmgui_chart_legend_paint(&no_text, wide, wide, &muted, &font, 13, names, lens,
                             3);
    expect(row_diffs(&fb, &no_text, mid) >= 1, "legend",
           "names painted in rs->text");
    expect(row_diffs(&fb, &no_text, wide.y - 1) == 0, "legend",
           "no text above the row box");

    /* narrower than two entries: whole entries only, nothing outside */
    const rmgui_rect_t narrow = {0, 4, 30, 16};
    clear_fb(&fb);
    rmgui_chart_legend_paint(&fb, narrow, narrow, chart_rs(), &font, 13, names, lens,
                             3);
    expect(color_runs(&fb, mid, S0) == 1, "legend", "first entry fits");
    expect(color_runs(&fb, mid, S1) + color_runs(&fb, mid, S2) <= 1, "legend",
           "only entries that fit entirely");
    for (int x = 0; x < 224; ++x)
        for (int y = 0; y < 24; ++y)
            if (x < narrow.x || x >= narrow.x + narrow.w || y < narrow.y ||
                y >= narrow.y + narrow.h)
                expect(alpha_at(&fb, x, y) == 0, "legend",
                       "nothing outside the legend rect");

    /* swatch-only space: no room for even one glyph paints no text */
    const rmgui_rect_t tiny = {0, 4, 16, 16};
    clear_fb(&fb);
    rmgui_chart_legend_paint(&fb, tiny, tiny, chart_rs(), &font, 13, names, lens, 3);
    expect(color_runs(&fb, mid, S0) == 1, "legend", "the swatch still fits");
    clear_fb(&no_text);
    rmgui_chart_legend_paint(&no_text, tiny, tiny, &muted, &font, 13, names, lens,
                             3);
    expect(row_diffs(&fb, &no_text, mid) == 0, "legend",
           "a name with no room paints no partial glyph");
    rmgui_fb_free(&no_text);
    clear_fb(&fb);
    rmgui_chart_legend_paint(&fb, wide, wide, chart_rs(), NULL, 13, names, lens, 3);
    rmgui_chart_legend_paint(&fb, wide, wide, chart_rs(), &font, 0, names, lens, 3);
    rmgui_chart_legend_paint(&fb, wide, wide, chart_rs(), &font, 13, names, NULL, 3);
    rmgui_chart_legend_paint(&fb, wide, wide, chart_rs(), &font, 13, names, lens, 0);
    expect(color_runs(&fb, mid, S0) == 0, "legend", "refused legends paint nothing");
    rmgui_fb_free(&fb);
}

/* spark: the whole series across the rect, the view fitted to the data —
 * byte-equal to the plot painter over the independently computed fit; the
 * filled variant carries the fill. A sparkline that fitted padding into
 * the rect, or only part of the series, differs and fails. */
static void check_spark(void)
{
    rmgui_fb_t line = {0}, plot = {0}, filled = {0}, area = {0};
    rmgui_chart_sample_t slots[8];
    const rmgui_chart_sample_t in[] = {
        {0, 20}, {10, 80}, {20, 50}, {30, 90}, {40, 10},
    };
    rmgui_chart_series_t s = make_series(slots, 8, in, 5);
    const rmgui_rect_t r = {0, 0, 64, 32};
    alloc_fb(&line, 64, 32);
    alloc_fb(&plot, 64, 32);
    alloc_fb(&filled, 64, 32);
    alloc_fb(&area, 64, 32);
    clear_fb(&line);
    clear_fb(&plot);
    rmgui_chart_spark_paint(&line, r, r, chart_rs(), &s, 0, 0);
    /* the fit the contract demands: t over [0, 40], v over [10, 90] */
    const rmgui_chart_view_t fit = {10, 90, 0, 40};
    rmgui_chart_plot_samples(&plot, r, r, &fit, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_LINE);
    expect(memcmp(line.pixels, plot.pixels, (size_t)64 * (size_t)32 * 4) == 0,
           "spark", "unfilled spark is the whole-series LINE plot");
    clear_fb(&filled);
    clear_fb(&area);
    rmgui_chart_spark_paint(&filled, r, r, chart_rs(), &s, 0, 1);
    rmgui_chart_plot_samples(&area, r, r, &fit, chart_rs(), &s, 0,
                             RMGUI_CHART_PLOT_AREA);
    expect(memcmp(filled.pixels, area.pixels, (size_t)64 * (size_t)32 * 4) == 0,
           "spark", "filled spark is the whole-series AREA plot");
    int bottom = 0, top_touched = 0;
    for (int x = 0; x < 64; ++x) {
        if (alpha_at(&filled, x, 31) == 255)
            bottom = 1;
        if (alpha_at(&filled, x, 0) == 255)
            top_touched = 1;
    }
    expect(bottom, "spark", "the fill reaches the rect's bottom row");
    expect(top_touched, "spark", "v1 rides the top row at the series max");
    rmgui_fb_free(&line);
    rmgui_fb_free(&plot);
    rmgui_fb_free(&filled);
    rmgui_fb_free(&area);
}

/* ------------------------------------------------------------- digest */

static uint32_t fnv;

static void hash_fb(const rmgui_fb_t *fb)
{
    for (size_t i = 0; i < (size_t)fb->width * (size_t)fb->height * 4; ++i) {
        fnv ^= fb->pixels[i];
        fnv *= 16777619u;
    }
}

/* One fixed scene exercising every painter and flag over the patterned
 * ground, once clipped and once whole. */
static int print_digest(void)
{
    rmgui_fb_t fb = {0};
    rmgui_chart_sample_t sa[8], sb[8];
    alloc_fb(&fb, 112, 80);
    pattern(&fb);
    const rmgui_chart_sample_t a[] = {
        {0, 30}, {12, 70}, {25, 55}, {40, 85}, {55, 20}, {70, 60},
    };
    const rmgui_chart_sample_t b[] = {
        {0, 80}, {18, 25}, {36, 65}, {54, 40}, {72, 75},
    };
    rmgui_chart_series_t series_a = make_series(sa, 8, a, 6);
    rmgui_chart_series_t series_b = make_series(sb, 8, b, 5);
    const rmgui_chart_view_t view = {0, 100, 0, 80};
    const rmgui_rect_t top = {4, 4, 104, 30};
    const rmgui_rect_t bottom = {4, 42, 104, 30};

    rmgui_chart_plot_samples(&fb, top, top, &view, chart_rs(), &series_a, 0,
                             RMGUI_CHART_PLOT_LINE | RMGUI_CHART_PLOT_AREA);
    const rmgui_rect_t cut = {20, 0, 60, 80};
    rmgui_chart_plot_samples(&fb, bottom, cut, &view, chart_rs(), &series_b, 1,
                             RMGUI_CHART_PLOT_LINE | RMGUI_CHART_PLOT_BAND);
    const rmgui_chart_column_t cols[4] = {
        {20, 45, 30, 40}, {45, 70, 50, 60}, {0, 0, 0, 0}, {10, 90, 10, 90},
    };
    rmgui_chart_plot_columns(&fb, bottom, bottom, &view, chart_rs(), cols, 4, 2,
                             RMGUI_CHART_PLOT_BAND | RMGUI_CHART_PLOT_LINE);
    rmgui_chart_crosshair_paint(&fb, top, top, &view, chart_rs(), &series_a, 3,
                                &font, 13);
    const char *names[] = {"alpha", "beta", "gamma"};
    const uint32_t lens[] = {5, 4, 5};
    const rmgui_rect_t legend = {4, 66, 104, 12};
    rmgui_chart_legend_paint(&fb, legend, legend, chart_rs(), &font, 11, names, lens,
                             3);
    const rmgui_rect_t spark_a = {40, 4, 60, 12};
    const rmgui_rect_t spark_b = {40, 60, 60, 12};
    const rmgui_rect_t all = {0, 0, 112, 80};
    rmgui_chart_spark_paint(&fb, spark_a, all, chart_rs(), &series_b, 2, 1);
    rmgui_chart_spark_paint(&fb, spark_b, all, chart_rs(), &series_a, 2, 0);
    hash_fb(&fb);
    rmgui_fb_free(&fb);
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

/* --------------------------------------------------------------- main */

static int setup(const char *font_path)
{
    size_t length = 0;
    FILE *f = fopen(font_path, "rb");
    if (f == NULL)
        return -1;
    if (fseek(f, 0, SEEK_END) == 0) {
        long size = ftell(f);
        if (size > 0 && fseek(f, 0, SEEK_SET) == 0) {
            font_bytes = malloc((size_t)size);
            if (font_bytes != NULL &&
                fread(font_bytes, 1, (size_t)size, f) == (size_t)size)
                length = (size_t)size;
        }
    }
    fclose(f);
    if (length == 0 || rmgui_font_init(&font, font_bytes, length) != 0)
        return -1;
    return 0;
}

static void teardown(void)
{
    rmgui_font_fini(&font);
    free(font_bytes);
    font_bytes = NULL;
}

int main(int argc, char **argv)
{
    int digest = argc == 3 && strcmp(argv[1], "--digest") == 0;
    if (!digest && argc != 2) {
        fprintf(stderr, "usage: test-chart_plot [--digest] FONT\n");
        return 2;
    }
    if (setup(argv[argc - 1]) != 0) {
        printf("FAIL font %s: not readable, or refused by rmgui_font_init\n",
               argv[argc - 1]);
        teardown();
        return 1;
    }
    fnv = 2166136261u;
    if (digest) {
        int rc = print_digest();
        teardown();
        return rc;
    }
    check_line_vertical();
    check_line_horizontal();
    check_clamp();
    check_line_dense();
    check_area();
    check_band_columns();
    check_band_samples();
    check_hit();
    check_refusals();
    check_crosshair();
    check_legend();
    check_spark();
    teardown();
    if (failures != 0) {
        printf("chart_plot: %d FAILED\n", failures);
        return 1;
    }
    printf("chart_plot: mapping, clamp, area, band, hit, crosshair, legend and "
           "spark contract PASS\n");
    return 0;
}
