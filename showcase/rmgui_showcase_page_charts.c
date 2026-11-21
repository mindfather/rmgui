/*
 * rmgui_showcase_page_charts.c — the CHARTS exhibit page: the chart
 * painters of chart_*.h fed by the page's own advance() tick. Part of the
 * showcase host; see rmgui_showcase_internal.h.
 *
 * The body is a dashboard, every cell one painter: a plot of two live
 * series (a sine and a sawtooth heap that grows steadily and drops
 * sharply, pushed one sample per tick into caller-owned rings) over the
 * axis grid, with a legend row, the host's value labels and a crosshair
 * with a t/v readout under the pointer; under the plot its own strip
 * paints the SAME heap reduced eightfold through
 * rmgui_chart_series_columns + rmgui_chart_plot_columns, captioned, so
 * the reduction reads as intent instead of in-plot clutter; a sparkline
 * of a third series down the right edge; stacked bars of static values
 * with a horizontal fill row per series' newest sample; a fixed
 * three-depth flame tree whose frame under the pointer takes the class's
 * SELECTED face; a ring of candles in the up/down colours; a heat strip
 * over a slowly phase-shifting field with its two ramp stops beside it;
 * and a readout cell. The chart class's SPEC specimen — a mini plot and
 * one grouped bar, painted by the same painters — sits beside the
 * readout.
 *
 * Page-side paint choices, documented per the page contract:
 * - Z-order inside the plot cell: the sine's area fill first, then the
 *   series lines, the value labels, and the crosshair last. The ghost
 *   strip is its own cell under the plot, so no band ever paints under
 *   another series' line in the main plot.
 * - The flame's depth ramp blends rs->series[d % 6] one 1/8 step toward
 *   the chart background per depth. The page paints one clipped pass per
 *   depth with rs->series[0] blended FLAME_DEPTH_STEP additional steps per
 *   depth, keeping the layout, labels and hit test the painter's own.
 * - The flame's labels carry each frame's share of the total ("render
 *   30%"), computed at entry as value*100/total into a static text
 *   table passed to the painter.
 * - The candles model OHLC over time: one candle FORMS per CANDLE_SPAN
 *   ticks — its open fixed where the walk started the slice, its close
 *   the latest random-walk price, its high/low the slice's running
 *   extremes (the wick grows while the candle is active) — then freezes
 *   and the next one opens at the last close. The ring holds CANDLES
 *   frozen candles plus the active one. The price walk is
 *   rmgui_motion_rng seeded from rmgui_showcase_seed, so every run is
 *   byte-exact per seed. The active candle takes whatever colour the
 *   painter's frozen close>=open rule gives its current close — its
 *   direction tints it while it forms.
 * - Warm boot: entry pre-pushes WARM_TICKS samples of sine, heap and
 *   spark and CANDLE_SPAN*CANDLES price ticks, so the plot, ghost strip,
 *   sparkline and a full candle ring are populated at boot; Run still
 *   controls whether they CONTINUE moving, and the page rests (wake 0)
 *   until it is on.
 *
 * Everything is a function of the input sequence, the showcase clock, the
 * seed and the UI scale: every length is a dpx() of a logical one, the
 * series are pure functions of the tick count, the candle walk of the
 * seed and the tick, and the heat field of the tick and the seed. The
 * page holds no allocation: the rings and the candle ring live in the
 * page state, dropped when the page is left.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* The exhibit cells; the body root hears the pointer moves the cells over
 * it miss. */
enum {
    CELL_PLOT,
    CELL_GHOST,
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
#define GHOST_H 56
#define READOUT_PAD 6
#define READOUT_LINES 6

/* The tick: one push per series and one candle step per TICK_MS. */
#define TICK_MS 32u
/* Ring capacity of every live series. */
#define RING 512u
/* The sine's full turn in ticks and its amplitude. */
#define SINE_TURN 16u
#define SINE_TURN_Q16 (RMGUI_MOTION_ONE / (int32_t)SINE_TURN)
#define SINE_A 900
/* The heap: a memory-pressure sawtooth — base value, slope per tick over
 * its period, then the sharp drop back to the base; noise band for
 * texture. */
#define HEAP_BASE 120
#define HEAP_SLOPE 9
#define HEAP_PERIOD 48u
#define HEAP_NOISE 40
/* The spark's random walk: step band and the clamp it lives in. */
#define SPARK_BAND 15
#define SPARK_LO 200
#define SPARK_HI 1800
/* The candles: one candle forms per CANDLE_SPAN ticks; the walk's step
 * band, the clamp the price lives in, and the fixed count of frozen
 * candles beside the active one. The value window is fixed to the walk's
 * clamp, so a frozen candle maps to the same pixels for the page's whole
 * life no matter where the walk goes. */
#define CANDLE_SPAN 16u
#define CANDLE_MS (CANDLE_SPAN * TICK_MS)
#define CANDLE_STEP 24
#define CANDLE_LO 640
#define CANDLE_HI 1360
#define CANDLE_HOME 1000
#define CANDLES 24u
#define CANDLE_VISIBLE (CANDLES + 1u)
/* Samples pre-pushed at entry, so the plot, the ghost strip and the
 * sparkline are populated at boot. */
#define WARM_TICKS 96u
/* The heat strip: rows, columns and the fixed ramp bounds. */
#define HEAT_ROWS 2u
#define HEAT_COLS 48u
#define HEAT_V0 0
#define HEAT_V1 1023
/* The ghost strip: the heap reduced one column per GHOST_REDUCTION
 * samples, at most GHOST_MAX of them. */
#define GHOST_REDUCTION 8u
#define GHOST_MAX (RING / GHOST_REDUCTION)
/* Additional 1/8-toward-surface steps per depth. */
#define FLAME_DEPTH_STEP 3

/* The flame fixture: one root, four children, three grandchildren — ten
 * frames, three depths, values summing to their parents. Kept small
 * enough that every cell fits its label, so the shares read. The labels
 * gain each frame's share of the total at entry ("render 30%"),
 * computed into FLAME_TEXT and pointed at from FRAMES, so the fixture
 * the page publishes and the labels the painter paints never drift. */
static const struct {
    int32_t parent;
    const char *name;
    int32_t value;
} FLAME_FIXTURE[] = {
    {-1, "run", 100},
    {0, "parse", 40}, {0, "render", 30}, {0, "gc", 20}, {0, "io", 10},
    {1, "lex", 20}, {2, "raster", 30}, {3, "mark", 20}};
#define FRAMES_N (sizeof FLAME_FIXTURE / sizeof FLAME_FIXTURE[0])
#define FRAME_TOTAL 100
static char FLAME_TEXT[FRAMES_N][24];
static rmgui_chart_frame_t FRAMES[FRAMES_N];

/* The bars: six stacked groups of two series, and the cap. */
static const int32_t BAR_VALUES[12] = {5, 3, 8, 2, 4, 6, 9, 1, 6, 4, 3, 7};
#define BAR_GROUPS 6u
#define BAR_SERIES 2u
#define BAR_MAX 12

static const char RUN_LABEL[] = "Run";

/* Page state: entered with the page, dropped when it is left. The three
 * series bind their slots here; the candle ring is warm from entry (the
 * walk pre-forms CANDLES candles and starts the active one fresh), so
 * every cell paints before the first tick. */
static struct {
    int entered;
    int built[CELL_COUNT];
    size_t nodes[CELL_COUNT];
    rmgui_chart_series_t s[3]; /* 0 sine, 1 heap, 2 spark */
    rmgui_chart_sample_t slots[3][RING];
    uint32_t t;       /* the newest sample's time, ms */
    uint32_t pending; /* ms accrued toward the next tick */
    unsigned tick;    /* ticks since entry */
    rmgui_chart_candle_t ring[CANDLE_VISIBLE]; /* frozen 0..CANDLES-1, [CANDLES] active */
    uint32_t c_count; /* candles frozen since entry */
    uint32_t c_span;  /* ticks the active candle has formed */
    int32_t c_price;  /* the walk's latest price */
    rmgui_motion_rng_t rng;
    uint32_t rng_from; /* the g.seed the walk derives from */
    int hit;         /* the plot sample under the pointer, or -1 */
    int hit_x, hit_y;
    uint32_t hit_t;
    int32_t hit_v;
    int flame; /* the flame frame under the pointer, or -1 */
    /* The live series and the candle walk run only while the Run toggle
     * is on, so the page rests (wake 0) like every other page at boot. */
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

/* Builds the painted fixture from the static table: every label carries
 * its frame's share of the total, integer, "render 30%". */
static void fixture_build(void)
{
    size_t i;
    for (i = 0; i < FRAMES_N; ++i) {
        int wrote = snprintf(FLAME_TEXT[i], sizeof FLAME_TEXT[i], "%s %d%%",
                             FLAME_FIXTURE[i].name,
                             (int)((int64_t)FLAME_FIXTURE[i].value * 100 /
                                   FRAME_TOTAL));
        FRAMES[i].parent = FLAME_FIXTURE[i].parent;
        FRAMES[i].value = FLAME_FIXTURE[i].value;
        FRAMES[i].text = FLAME_TEXT[i];
        FRAMES[i].text_len =
            wrote < 0 ? 0
                      : (size_t)wrote >= sizeof FLAME_TEXT[i] ? sizeof FLAME_TEXT[i] - 1
                                                              : (size_t)wrote;
    }
}

/* One step of the candle walk: the price moves a random band, stays in
 * its clamp, and the ACTIVE candle's close follows it while its high/low
 * take the slice's running extremes — the wick only ever grows while the
 * candle forms. After CANDLE_SPAN steps the candle freezes into the ring
 * (the oldest falls off) and the next one opens at the last close. */
static void tick_candle(void)
{
    int32_t step = (int32_t)(rmgui_motion_rng_next(&ct.rng) %
                             (2u * CANDLE_STEP + 1u)) - CANDLE_STEP;
    ct.c_price += step;
    if (ct.c_price < CANDLE_LO)
        ct.c_price = CANDLE_LO;
    if (ct.c_price > CANDLE_HI)
        ct.c_price = CANDLE_HI;
    if (ct.c_price > ct.ring[CANDLES].high)
        ct.ring[CANDLES].high = ct.c_price;
    if (ct.c_price < ct.ring[CANDLES].low)
        ct.ring[CANDLES].low = ct.c_price;
    ct.ring[CANDLES].close = ct.c_price;
    if (++ct.c_span >= CANDLE_SPAN) {
        memmove(ct.ring, ct.ring + 1, CANDLES * sizeof ct.ring[0]);
        ct.c_count++;
        ct.c_span = 0;
        ct.ring[CANDLES] = (rmgui_chart_candle_t){ct.c_price, ct.c_price,
                                                  ct.c_price, ct.c_price};
    }
}

/* The window the candles paint: the walk's whole clamp padded one step,
 * the ring's time span. The painter maps slots by index, so the times
 * only carry the validity check, and the fixed value bounds mean a
 * frozen candle maps to the same pixels for the page's whole life. */
static void candle_view(rmgui_chart_view_t *view)
{
    view->v0 = CANDLE_LO - CANDLE_STEP;
    view->v1 = CANDLE_HI + CANDLE_STEP + 1;
    view->t0 = (ct.c_count - CANDLES) * CANDLE_MS;
    view->t1 = view->t0 + CANDLE_VISIBLE * CANDLE_MS;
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

static void tick_series(void);

static void enter_charts(void)
{
    unsigned warm;
    memset(&ct, 0, sizeof ct);
    SHOW(rmgui_chart_series_init)(&ct.s[0], ct.slots[0], RING);
    rmgui_chart_series_init(&ct.s[1], ct.slots[1], RING);
    rmgui_chart_series_init(&ct.s[2], ct.slots[2], RING);
    fixture_build();
    /* Warm boot: the walk pre-forms a full ring of candles (the last
     * freeze leaves the active one fresh) and the series pre-push their
     * samples, so the plot, the ghost strip, the sparkline and the
     * candles are populated before any Run click. */
    SHOW(rmgui_motion_rng_seed)(&ct.rng, g.seed);
    ct.rng_from = g.seed;
    ct.c_price = CANDLE_HOME;
    ct.ring[CANDLES] = (rmgui_chart_candle_t){CANDLE_HOME, CANDLE_HOME,
                                              CANDLE_HOME, CANDLE_HOME};
    while (ct.c_count < CANDLES)
        tick_candle();
    for (warm = 0; warm < WARM_TICKS; ++warm)
        tick_series();
    ct.hit = -1;
    ct.flame = -1;
    ct.entered = 1;
}

static void leave_charts(void)
{
    memset(&ct, 0, sizeof ct);
}

/* One sample of every series: pure functions of the tick count and the
 * seed. The sine turns one turn per SINE_TURN ticks; the heap climbs
 * HEAP_SLOPE per tick over its period and drops back to the base; the
 * spark random-walks in its clamp. */
static void tick_series(void)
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
                                  HEAP_BASE +
                                      HEAP_SLOPE * (int)(ct.tick % HEAP_PERIOD) +
                                      (int)((int64_t)noise * HEAP_NOISE / RMGUI_MOTION_ONE));
    if (n > 0)
        (void)rmgui_chart_series_at(&ct.s[2], n - 1, NULL, &last);
    last += (int32_t)((int64_t)walk * SPARK_BAND / RMGUI_MOTION_ONE);
    if (last < SPARK_LO)
        last = SPARK_LO;
    if (last > SPARK_HI)
        last = SPARK_HI;
    (void)rmgui_chart_series_push(&ct.s[2], ct.t, last);
}

/* One tick: the next sample of every series and one step of the candle
 * walk (the active candle forms while Run holds). */
static void push_tick(void)
{
    tick_series();
    tick_candle();
}

/* The value fit every plot window shares: the span padded an eighth on
 * both ends, never empty, so the view stays valid while the fit moves. */
static void fit_view(rmgui_chart_view_t *view, int32_t v0, int32_t v1)
{
    int32_t span = v1 - v0;
    if (span < 64) {
        span = 64;
        v1 = v0 + span;
    }
    view->v0 = v0 - span / 8;
    view->v1 = v1 + span / 8;
}

/* The window the plot paints: every held sample of the two live series,
 * their combined value fit. 0 when it is usable. */
static int chart_view(rmgui_chart_view_t *view)
{
    uint32_t t0;
    int32_t a0 = 0, a1 = 0, b0 = 0, b1 = 0;

    if (SHOW(rmgui_chart_series_count)(&ct.s[0]) < 2 ||
        SHOW(rmgui_chart_series_count)(&ct.s[1]) < 2)
        return -1;
    (void)SHOW(rmgui_chart_series_at)(&ct.s[0], 0, &t0, NULL);
    SHOW(rmgui_chart_series_fit)(&ct.s[0], t0, ct.t, &a0, &a1);
    SHOW(rmgui_chart_series_fit)(&ct.s[1], t0, ct.t, &b0, &b1);
    view->t0 = t0;
    view->t1 = ct.t;
    fit_view(view, a0 < b0 ? a0 : b0, a1 > b1 ? a1 : b1);
    return 0;
}

/* The window the ghost strip paints: the SAME time span as the plot, the
 * heap's own fit. 0 when it is usable. */
static int ghost_view(rmgui_chart_view_t *view)
{
    uint32_t t0;
    int32_t h0 = 0, h1 = 0;

    if (SHOW(rmgui_chart_series_count)(&ct.s[1]) < 2)
        return -1;
    (void)rmgui_chart_series_at(&ct.s[1], 0, &t0, NULL);
    SHOW(rmgui_chart_series_fit)(&ct.s[1], t0, ct.t, &h0, &h1);
    view->t0 = t0;
    view->t1 = ct.t;
    fit_view(view, h0, h1);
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

static rmgui_ui_t chart_ui(rmgui_target_t *target, rmgui_rect_t clip)
{
    return (rmgui_ui_t){
        .target = target, .font = &g.font, .clip = show_scope_clip(target, clip),
        .theme = &g.style, .font_px = SHEET_FONT_PX, .scale_percent = g.scale_percent,
        .skins = g.assets.bound ? &g.assets.binding : NULL
    };
}

static void chart_draw_result(rmgui_target_t *target, int result)
{
    if (result != 0)
        rmgui_target_refuse(target, "chart draw arguments or style");
}

static void paint_plot(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t legend, plot;
    rmgui_chart_view_t view;
    static const char *const names[] = {"sine", "heap"};
    static const uint32_t lens[] = {4, 4};
    static const rmgui_chart_legend_view_t labels = {names, lens, 2};
    int32_t vticks[4];
    size_t n, i;

    if (resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &rs);
    plot_rects(node->rect, &legend, &plot);
    if (plot.h <= 0)
        return;
    const rmgui_ui_t ui = chart_ui(target, node->clip);
    if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
        SHOW(rmgui_chart_legend_prepare)(&ui, &labels) != 0)
        return;
    if (!prepare) {
        /* The typed draw uses the same legacy painter. */
        (void)SHOW(rmgui_chart_legend_paint);
        exhibit("rmgui_chart_legend_paint_to");
        chart_draw_result(target, SHOW(rmgui_chart_legend_draw)(&ui, &labels,
                          show_local_rect(target, legend)));
    }
    if (chart_view(&view) != 0)
        return;
    if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
        SHOW(rmgui_chart_axis_prepare)(&ui) != 0)
        return;
    const rmgui_chart_plot_samples_view_t sine = {&view, &ct.s[0], 0,
        (unsigned)SHOW(RMGUI_CHART_PLOT_AREA) | (unsigned)SHOW(RMGUI_CHART_PLOT_LINE)};
    if (!prepare) {
        const rmgui_rect_t local = show_local_rect(target, plot);
        const rmgui_chart_plot_samples_view_t heap = {&view, &ct.s[1], 1, RMGUI_CHART_PLOT_LINE};
        (void)SHOW(rmgui_chart_axis_paint);
        exhibit("rmgui_chart_axis_paint_to");
        chart_draw_result(target, SHOW(rmgui_chart_axis_draw)(&ui, &view, local));
        /* The heap's reduced columns live in the separate ghost strip. */
        chart_draw_result(target, SHOW(rmgui_chart_plot_samples_draw)(&ui, &sine, local));
        chart_draw_result(target, rmgui_chart_plot_samples_draw(&ui, &heap, local));
    }
    /* The host's value labels, from the same ticks the grid consumes. */
    n = SHOW(rmgui_chart_ticks)(view.v0, view.v1, 3, vticks, 4);
    for (i = 0; i < n; ++i) {
        char label[16];
        int w;
        (void)snprintf(label, sizeof label, "%d", vticks[i]);
        w = rmgui_font_measure(&g.font, label, strlen(label), rs.font_px);
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
                         plot.x + plot.w - w - dpx(2),
                         map_y(&view, plot, vticks[i]) - rs.line_height / 2, label,
                         strlen(label), rs.font_px, rs.text);
    }
    if (!prepare && ct.hit >= 0) {
        (void)SHOW(rmgui_chart_crosshair_paint);
        exhibit("rmgui_chart_crosshair_paint_to");
        chart_draw_result(target, SHOW(rmgui_chart_crosshair_draw)(&ui, &sine, (size_t)ct.hit,
                          show_local_rect(target, plot)));
    }
}

/* The ghost strip, the cell directly under the plot: the SAME heap the
 * plot draws, reduced one column per GHOST_REDUCTION samples through
 * rmgui_chart_series_columns and painted as a min/max band through
 * rmgui_chart_plot_columns, so the reduction reads as intent. */
static void paint_ghost(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_chart_view_t view;
    rmgui_chart_column_t ghost[GHOST_MAX];
    rmgui_rect_t strip = node->rect;
    static const char CAPTION[] = "heap @ 1/8 columns";
    size_t count, n, columns;

    if (resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &rs);
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, strip.x + dpx(2),
                     strip.y + dpx(2), CAPTION, sizeof CAPTION - 1, body_px(),
                     g.style.colors.text_muted);
    strip.y += rmgui_font_line_height(body_px()) + dpx(2);
    strip.h -= rmgui_font_line_height(body_px()) + dpx(2);
    if (prepare || strip.h <= 0 || ghost_view(&view) != 0)
        return;
    count = SHOW(rmgui_chart_series_count)(&ct.s[1]);
    n = count / GHOST_REDUCTION;
    if (n > GHOST_MAX)
        n = GHOST_MAX;
    columns = n > 0 ? SHOW(rmgui_chart_series_columns)(&ct.s[1], view.t0, view.t1,
                                                       ghost, n)
                    : 0;
    if (columns > 0) {
        const rmgui_ui_t ui = chart_ui(target, node->clip);
        const rmgui_chart_plot_columns_view_t band = {&view, ghost, columns, 1,
            (unsigned)SHOW(RMGUI_CHART_PLOT_BAND)};
        (void)SHOW(rmgui_chart_plot_columns);
        exhibit("rmgui_chart_plot_columns_to");
        chart_draw_result(target, SHOW(rmgui_chart_plot_columns_draw)(&ui, &band,
                          show_local_rect(target, strip)));
    }
}

static void paint_spark(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    if (prepare || resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &rs);
    const rmgui_ui_t ui = chart_ui(target, node->clip);
    const rmgui_chart_spark_view_t spark = {&ct.s[2], 0, 1};
    (void)SHOW(rmgui_chart_spark_paint);
    exhibit("rmgui_chart_spark_paint_to");
    chart_draw_result(target, SHOW(rmgui_chart_spark_draw)(&ui, &spark,
                      show_local_rect(target, node->rect)));
}

static void paint_bars(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_chart_view_t view;
    int strip = dpx(14);
    rmgui_rect_t chart = node->rect;

    if (prepare || resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &rs);
    const rmgui_ui_t ui = chart_ui(target, node->clip);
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
                const rmgui_chart_bar_h_view_t row = {v - view.v0, view.v1 - view.v0, 0};
                chart_draw_result(target, SHOW(rmgui_chart_bar_h_draw)(&ui, &row,
                                  show_local_rect(target, row0)));
            }
            k = SHOW(rmgui_chart_series_count)(&ct.s[1]);
            if (k > 0) {
                (void)rmgui_chart_series_at(&ct.s[1], k - 1, NULL, &v);
                ((void)SHOW(rmgui_chart_bar_h), showcase_rmgui_chart_bar_h)(
                    target, prepare, row1, node->clip, &rs, v - view.v0,
                    view.v1 - view.v0, rs.series[1]);
            }
        }
    }
    chart.h = chart.h > strip ? chart.h - strip : 0;
    const rmgui_chart_bars_view_t bars = {BAR_VALUES, BAR_GROUPS, BAR_SERIES, BAR_MAX, 1};
    chart_draw_result(target, SHOW(rmgui_chart_bars_draw)(&ui, &bars,
                      show_local_rect(target, chart)));
}

static void paint_flame(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    static const rmgui_chart_flame_view_t flame = {FRAMES, FRAMES_N, FRAME_TOTAL};

    if (resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &rs);
    rmgui_ui_t ui = chart_ui(target, node->clip);
    if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
        SHOW(rmgui_chart_flame_prepare)(&ui, &flame) != 0)
        return;
    if (!prepare) {
        int rows = fixture_rows();
        /* The root uses the theme's first series colour. The descendants
         * use custom shades of it, painted through the same flame layout. */
        for (int depth = 0; depth <= rows; ++depth) {
            rmgui_rect_t band = node->rect;
            band.y = node->rect.y + (int)((int64_t)depth * node->rect.h / (rows + 1));
            band.h = node->rect.y +
                     (int)((int64_t)(depth + 1) * node->rect.h / (rows + 1)) - band.y;
            rmgui_rect_t clip = rmgui_rect_intersect(band, node->clip);
            if (depth == 0) {
                ui.clip = show_scope_clip(target, clip);
                chart_draw_result(target, SHOW(rmgui_chart_flame_draw)(&ui, &flame,
                                  show_local_rect(target, node->rect)));
                continue;
            }
            rmgui_color_t original = rs.series[depth % 6];
            rmgui_color_t c = rs.series[0];
            for (int step = 0; step < depth * FLAME_DEPTH_STEP; ++step) {
                c.r = (uint8_t)((c.r * 224 + rs.background.r * 32) / 256);
                c.g = (uint8_t)((c.g * 224 + rs.background.g * 32) / 256);
                c.b = (uint8_t)((c.b * 224 + rs.background.b * 32) / 256);
            }
            c.a = 255;
            rs.series[depth % 6] = c;
            ((void)SHOW(rmgui_chart_flame_paint), showcase_rmgui_chart_flame_paint)(
                target, prepare, node->rect, clip, &rs, &g.font, rs.font_px,
                FRAMES, FRAMES_N, FRAME_TOTAL);
            rs.series[depth % 6] = original;
        }
    }
    /* The frame under the pointer takes the class's SELECTED face, its
     * label repainted so it stays readable. */
    if (ct.flame < 0 || ct.flame >= (int)FRAMES_N ||
        resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_SELECTED, &rs) != 0)
        return;
    {
        rmgui_rect_t cell;
        if (fixture_cell((size_t)ct.flame, node->rect, &cell) == 0 && cell.w > 0 &&
            cell.h > 0) {
            showcase_rmgui_paint_box_clipped(target, prepare, cell, node->clip, &rs);
            showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, cell.x + 2,
                             cell.y + (cell.h - rs.line_height) / 2,
                             FRAMES[ct.flame].text, FRAMES[ct.flame].text_len,
                             rs.font_px, rs.text);
        }
    }
}

static void paint_candles(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_chart_view_t view;
    if (prepare || resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &rs);
    candle_view(&view);
    const rmgui_ui_t ui = chart_ui(target, node->clip);
    const rmgui_chart_candles_view_t candles = {&view, ct.ring, CANDLE_VISIBLE};
    (void)SHOW(rmgui_chart_candles_paint);
    exhibit("rmgui_chart_candles_paint_to");
    chart_draw_result(target, SHOW(rmgui_chart_candles_draw)(&ui, &candles,
                      show_local_rect(target, node->rect)));
}

static void paint_heat(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    static int32_t cells[HEAT_ROWS * HEAT_COLS];
    rmgui_rect_t strip = node->rect;
    int swatch = dpx(8);
    size_t row, col;

    if (prepare || resolve(RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &rs);
    /* The ramp's two stops beside the strip: the coldest and the hottest
     * colour, from the same ramp the painter blends through. */
    if (strip.w > 3 * swatch + 2 * dpx(2)) {
        rmgui_rect_t stop = {strip.x + strip.w - 2 * swatch - dpx(2),
                             strip.y + dpx(2), swatch, strip.h - 2 * dpx(2)};
        showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(stop, node->clip),
                             SHOW(rmgui_chart_heat_color)(&rs, HEAT_V0, HEAT_V0,
                                                          HEAT_V1));
        stop.x += swatch + dpx(2);
        showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(stop, node->clip),
                             rmgui_chart_heat_color(&rs, HEAT_V1, HEAT_V0, HEAT_V1));
        strip.w -= 2 * swatch + 3 * dpx(2);
    }
    for (row = 0; row < HEAT_ROWS; ++row)
        for (col = 0; col < HEAT_COLS; ++col)
            cells[row * HEAT_COLS + col] = heat_value(row, col);
    const rmgui_ui_t ui = chart_ui(target, node->clip);
    const rmgui_chart_heat_view_t heat = {cells, HEAT_ROWS, HEAT_COLS, HEAT_V0, HEAT_V1};
    (void)SHOW(rmgui_chart_heat_paint);
    exhibit("rmgui_chart_heat_paint_to");
    chart_draw_result(target, SHOW(rmgui_chart_heat_draw)(&ui, &heat,
                      show_local_rect(target, strip)));
    showcase_skin_panel_edges(target, prepare, &rs, node);
}

static void readout_line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int row,
                         const char *text, rmgui_color_t color)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
                     node->rect.x + dpx(READOUT_PAD),
                     node->rect.y + dpx(READOUT_PAD) +
                         row * rmgui_font_line_height(body_px()),
                     text, strlen(text), body_px(), color);
}

static void paint_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_chart_view_t view;
    char line[128];
    rmgui_color_t text = g.style.colors.text;
    rmgui_color_t muted = g.style.colors.text_muted;
    int have_view = chart_view(&view) == 0;

    (void)snprintf(line, sizeof line, "samples=%u moving=%u hit=%d",
                   (unsigned)SHOW(rmgui_chart_series_count)(&ct.s[0]),
                   ct.running ? 1u : 0u, ct.hit);
    readout_line(target, prepare, node, 0, line, text);
    (void)snprintf(line, sizeof line, "frame=%d candle=%lu wick=%d", ct.flame,
                   (unsigned long)(ct.c_count - CANDLES) * CANDLE_MS,
                   ct.ring[CANDLES].high - ct.ring[CANDLES].low);
    readout_line(target, prepare, node, 1, line, text);
    (void)snprintf(line, sizeof line, "heat=%d..%d", HEAT_V0, HEAT_V1);
    readout_line(target, prepare, node, 2, line, text);
    if (ct.hit >= 0)
        (void)snprintf(line, sizeof line, "t=%u v=%d", (unsigned)ct.hit_t, ct.hit_v);
    else
        (void)snprintf(line, sizeof line, "t=- v=-");
    readout_line(target, prepare, node, 3, line, ct.hit >= 0 ? text : muted);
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
        readout_line(target, prepare, node, 4, line, text);
        (void)snprintf(line, sizeof line, "ticks v=");
        used = strlen(line);
        for (i = 0; i < n; ++i) {
            int wrote = snprintf(line + used, sizeof line - used, "%s%d",
                                 i > 0 ? "," : "", vticks[i]);
            if (wrote < 0 || (size_t)wrote >= sizeof line - used)
                break;
            used += (size_t)wrote;
        }
        readout_line(target, prepare, node, 5, line, text);
    } else {
        readout_line(target, prepare, node, 4, "ticks v=-", muted);
        readout_line(target, prepare, node, 5, "ticks t=-", muted);
    }
}

static void paint_run(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    unsigned states = ct.run_button.states;
    if (ct.running)
        states |= RMGUI_STYLE_STATE_SELECTED;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)states, &rs) == 0)
        ((void)SHOW(rmgui_button_paint), showcase_rmgui_button_paint)(target, prepare, &g.font, &rs, node->rect, node->clip,
                                 RUN_LABEL);
}

static void paint_charts(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                         int cell)
{
    (void)index;
    if (!ct.entered || cell < 0 || cell >= CELL_COUNT)
        return;
    switch (cell) {
    case CELL_PLOT:
        paint_plot(target, prepare, node);
        break;
    case CELL_GHOST:
        paint_ghost(target, prepare, node);
        break;
    case CELL_SPARK:
        paint_spark(target, prepare, node);
        break;
    case CELL_BARS:
        paint_bars(target, prepare, node);
        break;
    case CELL_FLAME:
        paint_flame(target, prepare, node);
        break;
    case CELL_CANDLES:
        paint_candles(target, prepare, node);
        break;
    case CELL_HEAT:
        paint_heat(target, prepare, node);
        break;
    case CELL_RUN:
        paint_run(target, prepare, node);
        break;
    case CELL_READOUT:
        paint_readout(target, prepare, node);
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
    /* The walk follows rmgui_showcase_seed before its next use. */
    if (ct.rng_from != g.seed) {
        SHOW(rmgui_motion_rng_seed)(&ct.rng, g.seed);
        ct.rng_from = g.seed;
    }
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
    if (push_cell("plot", CELL_PLOT) != 0 || push_cell("ghost", CELL_GHOST) != 0 ||
        push_cell("spark", CELL_SPARK) != 0 ||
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
    /* The candle bodies the colour rule paints: of the CANDLE_VISIBLE
     * slots (the frozen ring plus the forming one), the newest close
     * above its open and the newest one below, at their body centres. */
    candle_view(&view);
    if (cell.w > 0 && cell.h > 0) {
        int64_t span = (int64_t)view.v1 - view.v0;
        int64_t slot_w = cell.w / (int64_t)CANDLE_VISIBLE;
        int64_t body_w = slot_w > 1 ? slot_w - 1 : 1;
        for (i = 0; i < CANDLE_VISIBLE; ++i) {
            size_t slot = CANDLE_VISIBLE - 1u - i;
            const rmgui_chart_candle_t *c = &ct.ring[slot];
            int64_t top_v, bot_v, top, bot;
            int64_t x = cell.x + (int64_t)slot * cell.w / (int64_t)CANDLE_VISIBLE +
                        body_w / 2;
            if (c->close == c->open)
                continue;
            top_v = c->open > c->close ? c->open : c->close;
            bot_v = c->open < c->close ? c->open : c->close;
            if (top_v > view.v1)
                top_v = view.v1;
            if (bot_v > view.v1)
                bot_v = view.v1;
            if (top_v < view.v0)
                top_v = view.v0;
            if (bot_v < view.v0)
                bot_v = view.v0;
            top = cell.y + (view.v1 - top_v) * cell.h / span;
            bot = cell.y + (view.v1 - bot_v) * cell.h / span;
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
                   "active=%d wake=%u",
                   (unsigned long)g.clock_ms, ct.tick,
                   (unsigned)rmgui_chart_series_count(&ct.s[0]),
                   (unsigned)rmgui_chart_series_count(&ct.s[2]),
                   ct.running ? 1u : 0u, ct.hit, ct.hit_x, ct.hit_y,
                   ct.hit >= 0 ? (unsigned)ct.hit_t : 0u,
                   ct.hit >= 0 ? ct.hit_v : 0, ct.flame,
                   (unsigned long)(ct.c_count - CANDLES) * CANDLE_MS, HEAT_V0, HEAT_V1,
                   rs.up.r, rs.up.g, rs.up.b, rs.down.r, rs.down.g, rs.down.b,
                   up_at_x, up_at_y, down_at_x, down_at_y,
                   ct.ring[CANDLES].high - ct.ring[CANDLES].low,
                   ct.running ? next_wake() : 0u);
    return g.line;
}

/* --------------------------------------------------------------- build */

/* The page's six containers, in the tree's order, and their node indices. */
typedef struct {
    size_t top, ghost, mid, heat, foot;
} chart_rows_t;

/* The body and its five rows under `parent`. */
static int add_chart_rows(int parent, chart_rows_t *rows)
{
    rmgui_layout_node_t body =
        node_new(node_id(TAG_EXHIBIT, CELL_BODY), RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_layout_node_t top =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 1), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t ghost_row =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 5), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t mid =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 2), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t heat_row =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 3), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t foot =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 4), RMGUI_LAYOUT_NODE_KIND_HBOX);

    body.flex = 1;
    body.min_w = 0;
    body.gap = dpx(MARGIN);
    body.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    body.pad_l = body.pad_t = body.pad_r = body.pad_b = dpx(MARGIN);
    top.flex = 1;
    top.gap = dpx(MARGIN);
    top.min_w = 0;
    top.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    ghost_row.gap = dpx(MARGIN);
    ghost_row.min_w = 0;
    ghost_row.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    ghost_row.preferred_h = dpx(GHOST_H);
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
    if (add_cell(&body, parent, CELL_BODY) != 0 ||
        node_append(&top, (int)ct.nodes[CELL_BODY], &rows->top) != 0 ||
        node_append(&ghost_row, (int)ct.nodes[CELL_BODY], &rows->ghost) != 0 ||
        node_append(&mid, (int)ct.nodes[CELL_BODY], &rows->mid) != 0 ||
        node_append(&heat_row, (int)ct.nodes[CELL_BODY], &rows->heat) != 0 ||
        node_append(&foot, (int)ct.nodes[CELL_BODY], &rows->foot) != 0)
        return -1;
    return 0;
}

/* One fixed cell, flexed unless flex is zero. Each cell is built in its own
 * call so only one layout node is live at a time: nine of them in one frame
 * exceeded the 4096-byte sanitizer frame limit under GCC 13. */
__attribute__((noinline)) static int add_flex_cell(size_t parent, unsigned cell, int flex,
                                                   int preferred_w)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    if (flex != 0) {
        node.flex = flex;
        node.min_w = 0;
    }
    if (preferred_w != 0)
        node.preferred_w = preferred_w;
    return add_cell(&node, (int)parent, cell);
}

__attribute__((noinline)) static int add_run_cell(size_t parent)
{
    rmgui_layout_node_t run =
        node_new(node_id(TAG_EXHIBIT, CELL_RUN), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t button_rs;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &button_rs) != 0)
        return -1;
    run.preferred_w = SHOW(rmgui_button_measure)(&g.font, &button_rs, RUN_LABEL, 0).w;
    run.preferred_h = dpx(HEAT_H - 10);
    run.focusable = 1;
    return add_cell(&run, (int)parent, CELL_RUN);
}

__attribute__((noinline)) static int add_readout_cell(size_t parent)
{
    rmgui_layout_node_t readout =
        node_new(node_id(TAG_EXHIBIT, CELL_READOUT), RMGUI_LAYOUT_NODE_KIND_FIXED);

    readout.flex = 1;
    readout.min_w = 0;
    readout.preferred_h = READOUT_LINES * rmgui_font_line_height(body_px()) +
                          2 * dpx(READOUT_PAD);
    return add_cell(&readout, (int)parent, CELL_READOUT);
}

/* The chart cells and the readout in the rows `rows`. */
static int add_chart_cells(const chart_rows_t *rows)
{
    if (add_flex_cell(rows->top, CELL_PLOT, 3, 0) != 0 ||
        add_flex_cell(rows->top, CELL_SPARK, 0, dpx(SPARK_W)) != 0 ||
        add_flex_cell(rows->ghost, CELL_GHOST, 1, 0) != 0 ||
        add_flex_cell(rows->mid, CELL_BARS, 1, 0) != 0 ||
        add_flex_cell(rows->mid, CELL_FLAME, 1, 0) != 0 ||
        add_flex_cell(rows->mid, CELL_CANDLES, 1, 0) != 0 ||
        add_flex_cell(rows->heat, CELL_HEAT, 1, 0) != 0 ||
        add_run_cell(rows->heat) != 0 ||
        add_chart_specimen((int)rows->foot, dpx(150), dpx(64)) != 0 ||
        add_readout_cell(rows->foot) != 0)
        return -1;
    return 0;
}

static int build_charts(int parent)
{
    chart_rows_t rows;

    if (!ct.entered)
        enter_charts();
    memset(ct.built, 0, sizeof ct.built);
    return add_chart_rows(parent, &rows) != 0 || add_chart_cells(&rows) != 0 ? -1 : 0;
}

const page_hooks_t CHARTS_PAGE = {build_charts, paint_charts, event_charts,
                                  hotspots_charts, leave_charts, advance_charts,
                                  NULL, NULL};
