/*
 * rmgui_showcase_page_charts.c — the CHARTS exhibit page: the chart
 * painters of chart_*.h fed by the page's own advance() tick. Part of the
 * showcase host; see rmgui_showcase_internal.h.
 *
 * The body is a dashboard, every cell one painter: a plot of two live
 * series (a sine and a noisy ramp, pushed one sample per tick into
 * caller-owned rings) over the axis grid, with an 8x-downsampled ghost of
 * the ramp under its line, a legend row, the host's value labels and a
 * crosshair with a t/v readout under the pointer; a sparkline of a third
 * series down the right edge; stacked bars of static values with a
 * horizontal fill row per series' newest sample; a fixed three-depth flame
 * tree whose frame under the pointer takes the class's SELECTED face; a
 * ring of candles drifting one per tick in the up/down colours; a heat
 * strip over a slowly phase-shifting field with its two ramp stops beside
 * it; and a readout cell. The chart class's SPEC specimen — a mini plot
 * and one grouped bar, painted by the same painters — sits beside the
 * readout.
 *
 * Everything is a function of the input sequence, the showcase clock, the
 * seed and the UI scale: every length is a dpx() of a logical one, the
 * series and the candles are pure functions of the tick count, and the
 * heat field of the tick and the seed. The page holds no allocation: the
 * rings and the candle ring live in the page state, dropped when the page
 * is left.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* The exhibit cells; the body root hears the pointer moves the cells over
 * it miss. */
enum {
    CELL_PLOT,
    CELL_SPARK,
    CELL_BARS,
    CELL_FLAME,
    CELL_CANDLES,
    CELL_HEAT,
    CELL_RUN,
    CELL_READOUT,
    CELL_BODY, /* last in the body: paints nothing, catches stray moves */
    CELL_COUNT,
    CONTAINER_BASE = 64
};

/* Geometry, logical px. */
#define SPARK_W 72
#define MID_H 150
#define HEAT_H 44
#define READOUT_PAD 6
#define READOUT_LINES 6

/* The tick: one push per series and one candle per TICK_MS. */
#define TICK_MS 32u
/* Ring capacity of every live series. */
#define RING 512u
/* The sine's full turn in ticks and its amplitude. */
#define SINE_TURN 16u
#define SINE_TURN_Q16 (RMGUI_MOTION_ONE / (int32_t)SINE_TURN)
#define SINE_A 900
/* The ramp: base value, slope per tick, noise band. */
#define RAMP_BASE 120
#define RAMP_SLOPE 7
#define RAMP_NOISE 45
/* The spark's random walk: step band and the clamp it lives in. */
#define SPARK_BAND 15
#define SPARK_LO 200
#define SPARK_HI 1800
/* The candle ring: period of the open/close walk, its amplitude, the wick
 * beyond the body, and the fixed count. */
#define CANDLES 24u
#define CANDLE_PERIOD 16u
#define CANDLE_PERIOD_Q16 (RMGUI_MOTION_ONE / (int32_t)CANDLE_PERIOD)
#define CANDLE_AMP 24
#define CANDLE_WICK 6
/* The heat strip: rows, columns and the fixed ramp bounds. */
#define HEAT_ROWS 2u
#define HEAT_COLS 48u
#define HEAT_V0 0
#define HEAT_V1 1023
/* The ghost columns of series 1: one column per GHOST_REDUCTION samples,
 * at most GHOST_MAX of them. */
#define GHOST_MAX 128u
#define GHOST_REDUCTION 8u

/* The flame fixture: one root, four children, eleven grandchildren —
 * sixteen frames, three depths, values summing to their parents. */
static const rmgui_chart_frame_t FRAMES[] = {
    {-1, "run", 3, 100},
    {0, "parse", 5, 40}, {0, "render", 6, 30}, {0, "gc", 2, 20}, {0, "io", 2, 10},
    {1, "lex", 3, 8}, {1, "tree", 4, 8}, {1, "fold", 4, 8}, {1, "type", 4, 8},
    {1, "emit", 4, 8},
    {2, "raster", 6, 10}, {2, "blend", 5, 10}, {2, "flush", 5, 10},
    {3, "mark", 4, 10}, {3, "sweep", 5, 10},
    {4, "read", 4, 10}};
#define FRAMES_N (sizeof FRAMES / sizeof FRAMES[0])
#define FRAME_TOTAL 100

/* The bars: six stacked groups of two series, and the cap. */
static const int32_t BAR_VALUES[12] = {5, 3, 8, 2, 4, 6, 9, 1, 6, 4, 3, 7};
#define BAR_GROUPS 6u
#define BAR_SERIES 2u
#define BAR_MAX 12

static const char RUN_LABEL[] = "Run";

/* Page state: entered with the page, dropped when it is left. The three
 * series bind their slots here; the candle ring is kept warm from entry,
 * so the candles cell paints before the first tick. */
static struct {
    int entered;
    int built[CELL_COUNT];
    size_t nodes[CELL_COUNT];
    rmgui_chart_series_t s[3]; /* 0 sine, 1 ramp, 2 spark */
    rmgui_chart_sample_t slots[3][RING];
    uint32_t t;       /* the newest sample's time, ms */
    uint32_t pending; /* ms accrued toward the next tick */
    unsigned tick;    /* ticks since entry */
    rmgui_chart_candle_t ring[CANDLES];
    uint32_t c_next; /* the next candle's absolute tick */
    int32_t c_close; /* the walk's running close */
    int hit;         /* the plot sample under the pointer, or -1 */
    int hit_x, hit_y;
    uint32_t hit_t;
    int32_t hit_v;
    int flame; /* the flame frame under the pointer, or -1 */
    /* The live series and the candle ring run only while the Run toggle is
     * on, so the page rests (wake 0) like every other page at boot. */
    rmgui_button_t run_button;
    int running;
} ct;

static int charts_live(void)
{
    return g.ready && ct.entered && PAGES[g.page].hooks == &CHARTS_PAGE;
}

static const rmgui_layout_snapshot_node_t *cell_node(int cell)
{
    if (!ct.built[cell])
        return NULL;
    return rmgui_layout_snapshot_node(&g.kernel, ct.nodes[cell]);
}

static rmgui_rect_t cell_rect(int cell)
{
    const rmgui_layout_snapshot_node_t *node = cell_node(cell);
    rmgui_rect_t none = {0, 0, 0, 0};
    return node != NULL ? node->rect : none;
}

/* An exhibit cell: exhibit_node with the page's node slot filled. 0, or -1
 * when the tree refused the node. */
static int add_cell(rmgui_layout_node_t *node, int parent, int cell)
{
    return exhibit_node(node, parent, cell, &ct.nodes[cell]) != 0
               ? -1
               : (ct.built[cell] = 1, 0);
}

/* ------------------------------------------------------------- fixtures */

/* The k-th step of the candle walk: one sine turn every CANDLE_PERIOD
 * ticks, so every CANDLES-wide window holds opens and closes of both
 * signs. */
static int32_t candle_step_of(uint32_t k)
{
    int32_t s = SHOW(rmgui_motion_sine)((int32_t)(k % CANDLE_PERIOD) * CANDLE_PERIOD_Q16);
    return (int32_t)((int64_t)s * CANDLE_AMP / RMGUI_MOTION_ONE);
}

static void candle_add(void)
{
    int32_t open = ct.c_close;
    int32_t close = open + candle_step_of(ct.c_next);
    int32_t hi = open > close ? open : close;
    int32_t lo = open < close ? open : close;
    rmgui_chart_candle_t c = {open, hi + CANDLE_WICK, lo - CANDLE_WICK, close};
    ct.ring[ct.c_next % CANDLES] = c;
    ct.c_next++;
}

/* The window the candles paint: the ring's value extremes padded by the
 * wick, the ring's time span. The painter maps slots by index, so the
 * times only carry the validity check. */
static void candle_view(rmgui_chart_view_t *view)
{
    int32_t lo = ct.ring[0].low, hi = ct.ring[0].high;
    size_t i;
    for (i = 1; i < CANDLES; ++i) {
        if (ct.ring[i].low < lo)
            lo = ct.ring[i].low;
        if (ct.ring[i].high > hi)
            hi = ct.ring[i].high;
    }
    view->v0 = lo - CANDLE_WICK;
    view->v1 = hi + CANDLE_WICK + 1;
    view->t0 = (ct.c_next - CANDLES) * TICK_MS;
    view->t1 = view->t0 + CANDLES * TICK_MS;
}

/* The deepest valid fixture depth, for the row split. */
static int fixture_rows(void)
{
    int rows = 0;
    size_t i;
    for (i = 0; i < FRAMES_N; ++i) {
        int d = 0;
        int32_t p = FRAMES[i].parent;
        while (p >= 0) {
            p = FRAMES[p].parent;
            d++;
        }
        if (d > rows)
            rows = d;
    }
    return rows;
}

/* The cell of fixture frame `i` over `rect` by the painted layout's rule:
 * the ancestor chain root first, each link narrowing the span by the
 * frame's sibling offset and clamped value against its parent's span; row
 * d of the rect split into (deepest depth + 1) rows. 0, or -1 when the
 * frame is dropped by the layout. */
static int fixture_cell(size_t i, rmgui_rect_t rect, rmgui_rect_t *out)
{
    size_t path[4];
    int depth = 0;
    int rows = fixture_rows();
    int64_t x0 = rect.x, x1 = rect.x + rect.w, pval = FRAME_TOTAL;
    int k;
    path[depth++] = i;
    while (FRAMES[path[depth - 1]].parent >= 0) {
        if (depth >= 4)
            return -1;
        path[depth] = (size_t)FRAMES[path[depth - 1]].parent;
        depth++;
    }
    for (k = depth - 1; k >= 0; --k) {
        size_t f = path[k];
        int32_t parent = FRAMES[f].parent;
        int64_t off = 0, hi, nx0, nx1;
        size_t j;
        if (FRAMES[f].value <= 0 || pval <= 0)
            return -1;
        for (j = 0; j < f; ++j)
            if (FRAMES[j].parent == parent)
                off += FRAMES[j].value > 0 ? FRAMES[j].value : 0;
        if (off > pval)
            off = pval;
        hi = off + FRAMES[f].value > pval ? pval : off + FRAMES[f].value;
        nx0 = x0 + off * (x1 - x0) / pval;
        nx1 = x0 + hi * (x1 - x0) / pval;
        x0 = nx0;
        x1 = nx1;
        pval = FRAMES[f].value;
    }
    out->x = (int)x0;
    out->w = (int)(x1 - x0);
    out->y = (int)(rect.y + (int64_t)(depth - 1) * rect.h / (rows + 1));
    out->h = (int)(rect.h / (rows + 1));
    return 0;
}

/* ---------------------------------------------------------- the series */

static void enter_charts(void)
{
    memset(&ct, 0, sizeof ct);
    SHOW(rmgui_chart_series_init)(&ct.s[0], ct.slots[0], RING);
    rmgui_chart_series_init(&ct.s[1], ct.slots[1], RING);
    rmgui_chart_series_init(&ct.s[2], ct.slots[2], RING);
    ct.c_close = 1000;
    while (ct.c_next < CANDLES)
        candle_add();
    ct.hit = -1;
    ct.flame = -1;
    ct.entered = 1;
}

static void leave_charts(void)
{
    memset(&ct, 0, sizeof ct);
}

/* One tick: the next sample of every series and the next candle. The
 * series are pure functions of the tick count and the seed. */
static void push_tick(void)
{
    int32_t sine = SHOW(rmgui_motion_sine)((int32_t)(ct.tick % SINE_TURN) * SINE_TURN_Q16);
    int32_t noise = SHOW(rmgui_motion_noise)(g.seed ^ 0x6a09e667u,
                                             (int32_t)(ct.tick * 8192));
    int32_t walk = SHOW(rmgui_motion_noise)(g.seed ^ 0x1b873593u,
                                            (int32_t)((ct.tick + 4096) * 8192));
    int32_t last = 1000;
    size_t n = SHOW(rmgui_chart_series_count)(&ct.s[2]);

    ct.tick++;
    ct.t += TICK_MS;
    (void)SHOW(rmgui_chart_series_push)(&ct.s[0], ct.t,
                                        (int32_t)((int64_t)sine * SINE_A / RMGUI_MOTION_ONE));
    (void)rmgui_chart_series_push(&ct.s[1], ct.t,
                                  RAMP_BASE + RAMP_SLOPE * (int)ct.tick +
                                      (int)((int64_t)noise * RAMP_NOISE / RMGUI_MOTION_ONE));
    if (n > 0)
        (void)rmgui_chart_series_at(&ct.s[2], n - 1, NULL, &last);
    last += (int32_t)((int64_t)walk * SPARK_BAND / RMGUI_MOTION_ONE);
    if (last < SPARK_LO)
        last = SPARK_LO;
    if (last > SPARK_HI)
        last = SPARK_HI;
    (void)rmgui_chart_series_push(&ct.s[2], ct.t, last);
    candle_add();
}

/* The window the plot paints: every held sample of the two live series,
 * their combined value fit padded by an eighth of its span (never empty,
 * so the view stays valid while the fit moves). 0 when it is usable. */
static int chart_view(rmgui_chart_view_t *view)
{
    uint32_t t0;
    int32_t a0 = 0, a1 = 0, b0 = 0, b1 = 0;
    int32_t span;

    if (SHOW(rmgui_chart_series_count)(&ct.s[0]) < 2 ||
        SHOW(rmgui_chart_series_count)(&ct.s[1]) < 2)
        return -1;
    (void)SHOW(rmgui_chart_series_at)(&ct.s[0], 0, &t0, NULL);
    SHOW(rmgui_chart_series_fit)(&ct.s[0], t0, ct.t, &a0, &a1);
    SHOW(rmgui_chart_series_fit)(&ct.s[1], t0, ct.t, &b0, &b1);
    view->t0 = t0;
    view->t1 = ct.t;
    view->v0 = a0 < b0 ? a0 : b0;
    view->v1 = a1 > b1 ? a1 : b1;
    span = view->v1 - view->v0;
    if (span < 64) {
        span = 64;
        view->v1 = view->v0 + span;
    }
    view->v0 -= span / 8;
    view->v1 += span / 8;
    return 0;
}

/* The suite mapping, x and y axes, mirrored from chart_plot.c for the
 * pixels the page itself publishes (the crosshair's sample and the candle
 * bodies). Callers keep the painted rect and a valid view. */
static int map_x(const rmgui_chart_view_t *view, rmgui_rect_t rect, uint32_t t)
{
    int64_t x = rect.x + (int64_t)(int32_t)(t - view->t0) * rect.w /
                           (int64_t)(uint32_t)(view->t1 - view->t0);
    if (x < rect.x)
        x = rect.x;
    if (x > rect.x + rect.w - 1)
        x = rect.x + rect.w - 1;
    return (int)x;
}

static int map_y(const rmgui_chart_view_t *view, rmgui_rect_t rect, int32_t v)
{
    int64_t clamped = v;
    int64_t y;
    if (clamped < view->v0)
        clamped = view->v0;
    if (clamped > view->v1)
        clamped = view->v1;
    y = rect.y + ((int64_t)view->v1 - clamped) * rect.h /
                     ((int64_t)view->v1 - view->v0);
    if (y < rect.y)
        y = rect.y;
    if (y > rect.y + rect.h - 1)
        y = rect.y + rect.h - 1;
    return (int)y;
}

/* The plot cell's two bands: the legend row on top and the plot area
 * under it. The plot area is empty until the cell is taller. */
static void plot_rects(rmgui_rect_t r, rmgui_rect_t *legend, rmgui_rect_t *plot)
{
    int top = rmgui_font_line_height(body_px()) + dpx(2);
    legend->x = r.x;
    legend->y = r.y;
    legend->w = r.w;
    legend->h = top;
    plot->x = r.x;
    plot->y = r.y + top;
    plot->w = r.w;
    plot->h = r.h - top;
}

/* The heat field: one value per cell, a sine phase-shifting one step per
 * tick across the columns. */
static int32_t heat_value(size_t row, size_t col)
{
    int32_t s = SHOW(rmgui_motion_sine)(
        (int32_t)(ct.tick * 512u + row * 4096u + col * 685u));
    return HEAT_V1 / 2 + (int32_t)((int64_t)s * (HEAT_V1 / 2 - 1) / RMGUI_MOTION_ONE);
}

/* -------------------------------------------------------------- paint */

static void paint_plot(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t legend, plot;
    rmgui_chart_view_t view;
    static const char *const names[] = {"sine", "ramp"};
    static const uint32_t lens[] = {4, 4};
    rmgui_chart_column_t ghost[GHOST_MAX];
    int32_t vticks[4];
    size_t n, columns, count, i;

    if (resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    rmgui_paint_box_clipped(&g.fb, node->rect, node->clip, &rs);
    plot_rects(node->rect, &legend, &plot);
    if (plot.h <= 0)
        return;
    SHOW(rmgui_chart_legend_paint)(&g.fb, legend, node->clip, &rs, &g.font,
                                   rs.font_px, names, lens, 2);
    if (chart_view(&view) != 0)
        return;
    SHOW(rmgui_chart_axis_paint)(&g.fb, plot, node->clip, &view, &rs, &g.font,
                                 rs.font_px);
    /* The ghost: series 1 reduced eightfold, its column envelope painted
     * under the exact line painted after it. */
    count = SHOW(rmgui_chart_series_count)(&ct.s[1]);
    n = count / GHOST_REDUCTION;
    if (n > GHOST_MAX)
        n = GHOST_MAX;
    columns = n > 0 ? SHOW(rmgui_chart_series_columns)(&ct.s[1], view.t0, view.t1,
                                                       ghost, n)
                    : 0;
    if (columns > 0)
        SHOW(rmgui_chart_plot_columns)(&g.fb, plot, node->clip, &view, &rs, ghost,
                                       columns, 1, (unsigned)SHOW(RMGUI_CHART_PLOT_BAND));
    (void)SHOW(RMGUI_CHART_FLAME_MAX_DEPTH);
    SHOW(rmgui_chart_plot_samples)(&g.fb, plot, node->clip, &view, &rs, &ct.s[0], 0,
                                   (unsigned)SHOW(RMGUI_CHART_PLOT_AREA) |
                                       (unsigned)SHOW(RMGUI_CHART_PLOT_LINE));
    SHOW(rmgui_chart_plot_samples)(&g.fb, plot, node->clip, &view, &rs, &ct.s[1], 1,
                                   (unsigned)SHOW(RMGUI_CHART_PLOT_LINE));
    /* The host's value labels, from the same ticks the grid consumes. */
    n = SHOW(rmgui_chart_ticks)(view.v0, view.v1, 3, vticks, 4);
    for (i = 0; i < n; ++i) {
        char label[16];
        int w;
        (void)snprintf(label, sizeof label, "%d", vticks[i]);
        w = rmgui_font_measure(&g.font, label, strlen(label), rs.font_px);
        rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip,
                         plot.x + plot.w - w - dpx(2),
                         map_y(&view, plot, vticks[i]) - rs.line_height / 2, label,
                         strlen(label), rs.font_px, rs.text);
    }
    if (ct.hit >= 0)
        SHOW(rmgui_chart_crosshair_paint)(&g.fb, plot, node->clip, &view, &rs,
                                          &ct.s[0], (size_t)ct.hit, &g.font,
                                          rs.font_px);
}

static void paint_spark(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    if (resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    rmgui_paint_box_clipped(&g.fb, node->rect, node->clip, &rs);
    SHOW(rmgui_chart_spark_paint)(&g.fb, node->rect, node->clip, &rs, &ct.s[2], 2, 1);
}

static void paint_bars(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_chart_view_t view;
    int strip = dpx(14);
    rmgui_rect_t chart = node->rect;

    if (resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    rmgui_paint_box_clipped(&g.fb, node->rect, node->clip, &rs);
    /* One horizontal fill per live series: where its newest sample sits
     * in today's fit. A series with no sample yet paints nothing. */
    if (chart.h > strip && chart_view(&view) == 0) {
        rmgui_rect_t rows, row0, row1;
        rows.x = chart.x + rs.padding_x;
        rows.y = chart.y + chart.h - strip + 2;
        rows.w = chart.w - 2 * rs.padding_x;
        rows.h = strip - 4;
        if (rows.w > 0 && rows.h > 0) {
            int32_t v = 0;
            size_t k = SHOW(rmgui_chart_series_count)(&ct.s[0]);
            row0 = rows;
            row0.h = rows.h / 2;
            row1 = rows;
            row1.y += row0.h + 1;
            row1.h = rows.h - row0.h - 1;
            if (k > 0) {
                (void)rmgui_chart_series_at(&ct.s[0], k - 1, NULL, &v);
                SHOW(rmgui_chart_bar_h)(&g.fb, row0, node->clip, &rs, v - view.v0,
                                        view.v1 - view.v0, rs.series[0]);
            }
            k = SHOW(rmgui_chart_series_count)(&ct.s[1]);
            if (k > 0) {
                (void)rmgui_chart_series_at(&ct.s[1], k - 1, NULL, &v);
                rmgui_chart_bar_h(&g.fb, row1, node->clip, &rs, v - view.v0,
                                  view.v1 - view.v0, rs.series[1]);
            }
        }
    }
    chart.h = chart.h > strip ? chart.h - strip : 0;
    SHOW(rmgui_chart_bars_paint)(&g.fb, chart, node->clip, &rs, BAR_VALUES,
                                 BAR_GROUPS, BAR_SERIES, BAR_MAX, 1);
}

static void paint_flame(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_style_resolved_t sel;

    if (resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    rmgui_paint_box_clipped(&g.fb, node->rect, node->clip, &rs);
    SHOW(rmgui_chart_flame_paint)(&g.fb, node->rect, node->clip, &rs, &g.font,
                                  rs.font_px, FRAMES, FRAMES_N, FRAME_TOTAL);
    /* The frame under the pointer takes the class's SELECTED face, its
     * label repainted so it stays readable. */
    if (ct.flame < 0 || ct.flame >= (int)FRAMES_N ||
        resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_SELECTED, &sel) != 0)
        return;
    {
        rmgui_rect_t cell;
        if (fixture_cell((size_t)ct.flame, node->rect, &cell) == 0 && cell.w > 0 &&
            cell.h > 0) {
            rmgui_paint_box_clipped(&g.fb, cell, node->clip, &sel);
            rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, cell.x + 2,
                             cell.y + (cell.h - sel.line_height) / 2,
                             FRAMES[ct.flame].text, FRAMES[ct.flame].text_len,
                             sel.font_px, sel.text);
        }
    }
}

static void paint_candles(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_chart_view_t view;
    if (resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    rmgui_paint_box_clipped(&g.fb, node->rect, node->clip, &rs);
    candle_view(&view);
    SHOW(rmgui_chart_candles_paint)(&g.fb, node->rect, node->clip, &view, &rs,
                                    ct.ring, CANDLES);
}

static void paint_heat(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    int32_t cells[HEAT_ROWS * HEAT_COLS];
    rmgui_rect_t strip = node->rect;
    int swatch = dpx(8);
    size_t row, col;

    if (resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    rmgui_paint_box_clipped(&g.fb, node->rect, node->clip, &rs);
    /* The ramp's two stops beside the strip: the coldest and the hottest
     * colour, from the same ramp the painter blends through. */
    if (strip.w > 3 * swatch + 2 * dpx(2)) {
        rmgui_rect_t stop = {strip.x + strip.w - 2 * swatch - dpx(2),
                             strip.y + dpx(2), swatch, strip.h - 2 * dpx(2)};
        rmgui_draw_fill_rect(&g.fb, rmgui_rect_intersect(stop, node->clip),
                             SHOW(rmgui_chart_heat_color)(&rs, HEAT_V0, HEAT_V0,
                                                          HEAT_V1));
        stop.x += swatch + dpx(2);
        rmgui_draw_fill_rect(&g.fb, rmgui_rect_intersect(stop, node->clip),
                             rmgui_chart_heat_color(&rs, HEAT_V1, HEAT_V0, HEAT_V1));
        strip.w -= 2 * swatch + 3 * dpx(2);
    }
    for (row = 0; row < HEAT_ROWS; ++row)
        for (col = 0; col < HEAT_COLS; ++col)
            cells[row * HEAT_COLS + col] = heat_value(row, col);
    SHOW(rmgui_chart_heat_paint)(&g.fb, strip, node->clip, &rs, cells, HEAT_ROWS,
                                 HEAT_COLS, HEAT_V0, HEAT_V1);
}

static void readout_line(const rmgui_layout_snapshot_node_t *node, int row,
                         const char *text, rmgui_color_t color)
{
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip,
                     node->rect.x + dpx(READOUT_PAD),
                     node->rect.y + dpx(READOUT_PAD) +
                         row * rmgui_font_line_height(body_px()),
                     text, strlen(text), body_px(), color);
}

static void paint_readout(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_chart_view_t view;
    char line[128];
    rmgui_color_t text = g.style.colors.text;
    rmgui_color_t muted = g.style.colors.text_muted;
    int have_view = chart_view(&view) == 0;

    (void)snprintf(line, sizeof line, "samples=%u moving=%u hit=%d",
                   (unsigned)SHOW(rmgui_chart_series_count)(&ct.s[0]),
                   ct.running ? 1u : 0u, ct.hit);
    readout_line(node, 0, line, text);
    (void)snprintf(line, sizeof line, "frame=%d candle=%lu", ct.flame,
                   (unsigned long)(ct.c_next - CANDLES) * TICK_MS);
    readout_line(node, 1, line, text);
    (void)snprintf(line, sizeof line, "heat=%d..%d", HEAT_V0, HEAT_V1);
    readout_line(node, 2, line, text);
    if (ct.hit >= 0)
        (void)snprintf(line, sizeof line, "t=%u v=%d", (unsigned)ct.hit_t, ct.hit_v);
    else
        (void)snprintf(line, sizeof line, "t=- v=-");
    readout_line(node, 3, line, ct.hit >= 0 ? text : muted);
    if (have_view) {
        int32_t vticks[4];
        uint32_t tticks[4];
        char label0[12], label1[12];
        size_t n = SHOW(rmgui_chart_ticks)(view.v0, view.v1, 3, vticks, 4);
        size_t m = SHOW(rmgui_chart_time_ticks)(view.t0, view.t1, 3, tticks, 4);
        size_t i, used;
        SHOW(rmgui_chart_time_label)(view.t0, label0, sizeof label0);
        rmgui_chart_time_label(view.t1, label1, sizeof label1);
        (void)snprintf(line, sizeof line, "ticks t=");
        used = strlen(line);
        for (i = 0; i < m; ++i) {
            int wrote = snprintf(line + used, sizeof line - used, "%s%u",
                                 i > 0 ? "," : "", (unsigned)tticks[i]);
            if (wrote < 0 || (size_t)wrote >= sizeof line - used)
                break;
            used += (size_t)wrote;
        }
        (void)snprintf(line + used, sizeof line - used, " %s..%s", label0, label1);
        readout_line(node, 4, line, text);
        (void)snprintf(line, sizeof line, "ticks v=");
        used = strlen(line);
        for (i = 0; i < n; ++i) {
            int wrote = snprintf(line + used, sizeof line - used, "%s%d",
                                 i > 0 ? "," : "", vticks[i]);
            if (wrote < 0 || (size_t)wrote >= sizeof line - used)
                break;
            used += (size_t)wrote;
        }
        readout_line(node, 5, line, text);
    } else {
        readout_line(node, 4, "ticks v=-", muted);
        readout_line(node, 5, "ticks t=-", muted);
    }
}

static void paint_run(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    unsigned states = ct.run_button.states;
    if (ct.running)
        states |= RMGUI_STYLE_STATE_SELECTED;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)states, &rs) == 0)
        SHOW(rmgui_button_paint)(&g.fb, &g.font, &rs, node->rect, node->clip,
                                 RUN_LABEL);
}

static void paint_charts(size_t index, const rmgui_layout_snapshot_node_t *node,
                         int cell)
{
    (void)index;
    if (!ct.entered || cell < 0 || cell >= CELL_COUNT)
        return;
    switch (cell) {
    case CELL_PLOT:
        paint_plot(node);
        break;
    case CELL_SPARK:
        paint_spark(node);
        break;
    case CELL_BARS:
        paint_bars(node);
        break;
    case CELL_FLAME:
        paint_flame(node);
        break;
    case CELL_CANDLES:
        paint_candles(node);
        break;
    case CELL_HEAT:
        paint_heat(node);
        break;
    case CELL_RUN:
        paint_run(node);
        break;
    case CELL_READOUT:
        paint_readout(node);
        break;
    default:
        break;
    }
}

/* -------------------------------------------------------------- time */

/* Milliseconds until the next tick: the page's wake, 0 while stopped. */
static unsigned next_wake(void)
{
    return ct.pending >= TICK_MS ? 1u : (unsigned)(TICK_MS - ct.pending);
}

static unsigned advance_charts(uint16_t dt_ms)
{
    unsigned guard;
    if (!ct.entered || !ct.running)
        return 0;
    if (dt_ms == 0)
        return next_wake();
    ct.pending += dt_ms;
    for (guard = 0; guard <= UINT16_MAX / TICK_MS + 1u && ct.pending >= TICK_MS;
         ++guard) {
        ct.pending -= TICK_MS;
        push_tick();
    }
    return next_wake();
}

/* ------------------------------------------------------------- input */

/* The plot sample under the pointer: the hit, its mapped pixel and its
 * sample — everything the crosshair and the readout report. */
static void plot_note(int x)
{
    rmgui_rect_t legend, plot;
    rmgui_chart_view_t view;
    size_t idx;

    plot_rects(cell_rect(CELL_PLOT), &legend, &plot);
    if (plot.w <= 0 || chart_view(&view) != 0 ||
        SHOW(rmgui_chart_plot_hit)(&plot, &view, &ct.s[0], x, &idx) != 0) {
        ct.hit = -1;
        return;
    }
    ct.hit = (int)idx;
    (void)rmgui_chart_series_at(&ct.s[0], idx, &ct.hit_t, &ct.hit_v);
    ct.hit_x = map_x(&view, plot, ct.hit_t);
    ct.hit_y = map_y(&view, plot, ct.hit_v);
}

static void flame_note(int x, int y)
{
    size_t idx;
    rmgui_rect_t flame = cell_rect(CELL_FLAME);
    if (SHOW(rmgui_chart_flame_hit)(&flame, FRAMES, FRAMES_N,
                                    FRAME_TOTAL, x, y, &idx) != 0) {
        ct.flame = -1;
        return;
    }
    ct.flame = (int)idx;
}

static int event_charts(size_t index, int cell, const rmgui_input_t *in)
{
    (void)index;
    if (!ct.entered || cell < 0 || cell >= CELL_COUNT)
        return 0;
    if (cell == CELL_RUN) {
        rmgui_input_result_t res =
            SHOW(rmgui_button_input)(&ct.run_button, node_rect(index), in);
        note_result("run", res);
        if (res.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            ct.running = !ct.running;
            ct.pending = 0;
        }
        return res.consumed;
    }
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        if (cell == CELL_PLOT) {
            plot_note(in->u.pointer.x);
            return 1;
        }
        if (cell == CELL_FLAME) {
            flame_note(in->u.pointer.x, in->u.pointer.y);
            return 1;
        }
        if (cell == CELL_BODY) {
            ct.hit = -1;
            ct.flame = -1;
        }
        return 0;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (cell == CELL_PLOT)
            ct.hit = -1;
        else if (cell == CELL_FLAME)
            ct.flame = -1;
        return 1;
    default:
        return 0;
    }
}

/* ------------------------------------------------------------ hotspots */

static int push_cell(const char *kind, int cell)
{
    rmgui_rect_t r = cell_rect(cell);
    return r.w > 0 ? push_hotspot(kind, kind, g.page, r) : 0;
}

/* The hotspot of one fixture frame's cell, inset two logical px. */
static int push_frame(const char *kind, size_t frame)
{
    rmgui_rect_t cell, r;
    if (fixture_cell(frame, cell_rect(CELL_FLAME), &cell) != 0 ||
        cell.w <= 2 * dpx(2) || cell.h <= 2 * dpx(2))
        return 0;
    r.x = cell.x + dpx(2);
    r.y = cell.y + dpx(2);
    r.w = cell.w - 2 * dpx(2);
    r.h = cell.h - 2 * dpx(2);
    return push_hotspot(kind, kind, g.page, r);
}

static int hotspots_charts(void)
{
    if (!ct.entered)
        return 0;
    if (push_cell("plot", CELL_PLOT) != 0 || push_cell("spark", CELL_SPARK) != 0 ||
        push_cell("bars", CELL_BARS) != 0 || push_cell("flame", CELL_FLAME) != 0 ||
        push_cell("candles", CELL_CANDLES) != 0 || push_cell("heat", CELL_HEAT) != 0 ||
        push_cell("run", CELL_RUN) != 0 ||
        push_cell("readout", CELL_READOUT) != 0 ||
        push_frame("flame-root", 0) != 0 || push_frame("flame-child", 1) != 0)
        return -1;
    return 0;
}

/* -------------------------------------------------------------- receipt */

const char *rmgui_showcase_charts_line(void)
{
    rmgui_style_resolved_t rs;
    rmgui_chart_view_t view;
    int up_at_x = 0, up_at_y = 0, down_at_x = 0, down_at_y = 0;
    rmgui_rect_t cell = cell_rect(CELL_CANDLES);
    size_t i;

    if (!charts_live()) {
        g.line[0] = '\0';
        return g.line;
    }
    /* The candle bodies the colour rule paints: the newest close above its
     * open and the newest one below, at their body centres. */
    candle_view(&view);
    if (cell.w > 0 && cell.h > 0) {
        int64_t span = (int64_t)view.v1 - view.v0;
        for (i = 0; i < CANDLES; ++i) {
            size_t k = ct.c_next - 1 - i;
            const rmgui_chart_candle_t *c = &ct.ring[k % CANDLES];
            int64_t slot_w = cell.w / (int64_t)CANDLES;
            int64_t body_w = slot_w > 1 ? slot_w - 1 : 1;
            int64_t x = cell.x + (int64_t)(k % CANDLES) * cell.w / (int64_t)CANDLES +
                        body_w / 2;
            int32_t top_v = c->open > c->close ? c->open : c->close;
            int32_t bot_v = c->open < c->close ? c->open : c->close;
            int64_t top = cell.y + (int64_t)(view.v1 - top_v) * cell.h / span;
            int64_t bot = cell.y + (int64_t)(view.v1 - bot_v) * cell.h / span;
            if (bot > cell.y + cell.h - 1)
                bot = cell.y + cell.h - 1;
            if (c->close > c->open && up_at_x == 0 && up_at_y == 0) {
                up_at_x = (int)x;
                up_at_y = (int)((top + bot) / 2);
            } else if (c->close < c->open && down_at_x == 0 && down_at_y == 0) {
                down_at_x = (int)x;
                down_at_y = (int)((top + bot) / 2);
            }
        }
    }
    if (resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        rs.up = rs.down = g.style.colors.background;
    (void)snprintf(g.line, sizeof g.line,
                   "clock=%lu tick=%u samples=%u spark=%u moving=%u hit=%d "
                   "hit_at=%d,%d tv=%u,%d frame=%d candle=%lu heat=%d..%d "
                   "up_rgb=%d/%d/%d down_rgb=%d/%d/%d up_at=%d,%d down_at=%d,%d "
                   "wake=%u",
                   (unsigned long)g.clock_ms, ct.tick,
                   (unsigned)rmgui_chart_series_count(&ct.s[0]),
                   (unsigned)rmgui_chart_series_count(&ct.s[2]),
                   ct.running ? 1u : 0u, ct.hit, ct.hit_x, ct.hit_y,
                   ct.hit >= 0 ? (unsigned)ct.hit_t : 0u,
                   ct.hit >= 0 ? ct.hit_v : 0, ct.flame,
                   (unsigned long)(ct.c_next - CANDLES) * TICK_MS, HEAT_V0, HEAT_V1,
                   rs.up.r, rs.up.g, rs.up.b, rs.down.r, rs.down.g, rs.down.b,
                   up_at_x, up_at_y, down_at_x, down_at_y, next_wake());
    return g.line;
}

/* --------------------------------------------------------------- build */

static int build_charts(int parent)
{
    rmgui_layout_node_t body =
        node_new(node_id(TAG_EXHIBIT, CELL_BODY), RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_layout_node_t top =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 1), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t mid =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 2), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t heat_row =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 3), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t foot =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 4), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t plot =
        node_new(node_id(TAG_EXHIBIT, CELL_PLOT), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t spark =
        node_new(node_id(TAG_EXHIBIT, CELL_SPARK), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t bars =
        node_new(node_id(TAG_EXHIBIT, CELL_BARS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t flame =
        node_new(node_id(TAG_EXHIBIT, CELL_FLAME), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t candles =
        node_new(node_id(TAG_EXHIBIT, CELL_CANDLES), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t heat =
        node_new(node_id(TAG_EXHIBIT, CELL_HEAT), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t run =
        node_new(node_id(TAG_EXHIBIT, CELL_RUN), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_layout_node_t readout =
        node_new(node_id(TAG_EXHIBIT, CELL_READOUT), RMGUI_LAYOUT_NODE_KIND_FIXED);
    size_t top_index, mid_index, heat_index, foot_index;
    rmgui_style_resolved_t button_rs;

    if (!ct.entered)
        enter_charts();
    memset(ct.built, 0, sizeof ct.built);
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &button_rs) != 0)
        return -1;
    body.flex = 1;
    body.min_w = 0;
    body.gap = dpx(MARGIN);
    body.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    body.pad_l = body.pad_t = body.pad_r = body.pad_b = dpx(MARGIN);
    top.flex = 1;
    top.gap = dpx(MARGIN);
    top.min_w = 0;
    top.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    mid.gap = dpx(MARGIN);
    mid.min_w = 0;
    mid.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    mid.preferred_h = dpx(MID_H);
    heat_row.gap = dpx(MARGIN);
    heat_row.min_w = 0;
    heat_row.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    heat_row.preferred_h = dpx(HEAT_H);
    foot.gap = dpx(MARGIN);
    foot.min_w = 0;
    foot.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    plot.flex = 3;
    plot.min_w = 0;
    spark.preferred_w = dpx(SPARK_W);
    bars.flex = 1;
    bars.min_w = 0;
    flame.flex = 1;
    flame.min_w = 0;
    candles.flex = 1;
    candles.min_w = 0;
    heat.flex = 1;
    heat.min_w = 0;
    run.preferred_w = SHOW(rmgui_button_measure)(&g.font, &button_rs, RUN_LABEL, 0).w;
    run.preferred_h = dpx(HEAT_H - 10);
    run.focusable = 1;
    readout.flex = 1;
    readout.min_w = 0;
    readout.preferred_h = READOUT_LINES * rmgui_font_line_height(body_px()) +
                          2 * dpx(READOUT_PAD);
    if (add_cell(&body, parent, CELL_BODY) != 0 ||
        node_append(&top, (int)ct.nodes[CELL_BODY], &top_index) != 0 ||
        node_append(&mid, (int)ct.nodes[CELL_BODY], &mid_index) != 0 ||
        node_append(&heat_row, (int)ct.nodes[CELL_BODY], &heat_index) != 0 ||
        node_append(&foot, (int)ct.nodes[CELL_BODY], &foot_index) != 0 ||
        add_cell(&plot, (int)top_index, CELL_PLOT) != 0 ||
        add_cell(&spark, (int)top_index, CELL_SPARK) != 0 ||
        add_cell(&bars, (int)mid_index, CELL_BARS) != 0 ||
        add_cell(&flame, (int)mid_index, CELL_FLAME) != 0 ||
        add_cell(&candles, (int)mid_index, CELL_CANDLES) != 0 ||
        add_cell(&heat, heat_index, CELL_HEAT) != 0 ||
        add_cell(&run, heat_index, CELL_RUN) != 0 ||
        add_chart_specimen((int)foot_index, dpx(150), dpx(64)) != 0 ||
        add_cell(&readout, (int)foot_index, CELL_READOUT) != 0)
        return -1;
    return 0;
}

const page_hooks_t CHARTS_PAGE = {build_charts, paint_charts, event_charts,
                                  hotspots_charts, leave_charts, advance_charts,
                                  NULL, NULL};
