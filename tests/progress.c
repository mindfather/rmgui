/*
 * progress.c — the progress element against per-pixel definitions: exact
 * floor fill extents, segment thresholds, indeterminate sweep, barbershop
 * tile origin, reduced motion, step partition invariance, skin parts and
 * transactional refusals. Each check names, in its comment, the wrong
 * implementation it catches.
 *
 * usage: test-progress FONT            run every check; exit 1 on failure
 *        test-progress --digest FONT   print digest=<fnv-1a 32> of a fixed
 *                                      scene; the line must be equal on
 *                                      every target
 */
#include "rmgui/rmgui.h"

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PX 14


static int failures;

static const rmgui_color_t SENTINEL = {1, 2, 3, 255};
static const rmgui_color_t TRACK = {10, 20, 30, 255};
static const rmgui_color_t BORDER = {200, 0, 0, 255};
static const rmgui_color_t FILL = {0, 255, 0, 255};
static const rmgui_color_t YELLOW = {255, 255, 0, 255};
static const rmgui_color_t BLUE = {0, 0, 255, 255};
static const rmgui_color_t BLACK = {0, 0, 0, 255};
static const rmgui_color_t WHITE = {255, 255, 255, 255};

static void expect(int condition, const char *what)
{
    if (condition)
        return;
    printf("FAIL %s\n", what);
    ++failures;
}

static void expect_num(int condition, const char *what, long long got,
                       long long want)
{
    if (condition)
        return;
    printf("FAIL %s (got %lld, want %lld)\n", what, got, want);
    ++failures;
}

static int same(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static rmgui_color_t pixel(const rmgui_fb_t *fb, int x, int y)
{
    const uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
    return (rmgui_color_t){p[0], p[1], p[2], p[3]};
}

static int in_rect(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static rmgui_fb_t make_fb(int w, int h)
{
    rmgui_fb_t fb = {0};
    if (rmgui_fb_alloc(&fb, w, h) != 0) {
        puts("FAIL framebuffer allocation");
        exit(1);
    }
    rmgui_fb_clear(&fb, SENTINEL);
    return fb;
}

static size_t fb_bytes(const rmgui_fb_t *fb)
{
    return (size_t)fb->width * (size_t)fb->height * 4;
}

static rmgui_style_resolved_t style_plain(int scale, rmgui_style_states_t states)
{
    rmgui_style_resolved_t rs;
    if (rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_PROGRESS,
                            states, PX, scale, &rs) != 0) {
        puts("FAIL the builtin PROGRESS style did not resolve");
        exit(1);
    }
    return rs;
}

/* The builtin style with test colours, so every pixel class is told apart. */
static rmgui_style_resolved_t style(int scale, int fill_mode)
{
    rmgui_style_resolved_t rs = style_plain(scale, RMGUI_STYLE_STATE_NORMAL);
    rs.background = TRACK;
    rs.border = BORDER;
    rs.fill = FILL;
    rs.fill_mode = fill_mode;
    return rs;
}

static rmgui_progress_t bar(uint32_t maximum, uint32_t value,
                            rmgui_progress_mode_t mode,
                            rmgui_progress_orientation_t orientation)
{
    rmgui_progress_t p;
    expect(rmgui_progress_init(&p, maximum, value, mode, orientation, "bar") == 0,
           "init accepts a valid bar");
    return p;
}

static void paint(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                  rmgui_rect_t rect, const rmgui_progress_t *p)
{
    rmgui_rect_t all = {0, 0, fb->width, fb->height};
    rmgui_progress_paint(fb, NULL, rs, rect, all, p, NULL);
}

/* ---------------------------------------------------------------- oracle */

/* What each pixel of one painted bar must be. Positions L along the fill
 * axis count from its leading edge (left; bottom when vertical). A smooth
 * fill covers [start, start + lit). Segmented candidates are partitioned from
 * `start` inside [start, start + window) and light only when their whole
 * extent inside the window ends at most `lit`. */
typedef struct {
    const rmgui_style_resolved_t *rs;
    rmgui_rect_t rect;
    int horizontal, segmented, stripes;
    int64_t start, window, lit;
    int shift;
    rmgui_color_t fill;
} model_t;

static model_t model(const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                     int horizontal)
{
    model_t m;
    memset(&m, 0, sizeof m);
    m.rs = rs;
    m.rect = rect;
    m.horizontal = horizontal;
    m.fill = FILL;
    return m;
}

static rmgui_rect_t inner_of(const model_t *m)
{
    int ix = m->rs->border_width + m->rs->padding_x;
    int iy = m->rs->border_width + m->rs->padding_y;
    return (rmgui_rect_t){m->rect.x + ix, m->rect.y + iy, m->rect.w - 2 * ix,
                          m->rect.h - 2 * iy};
}

static int floor_mod(int value, int period)
{
    int r = value % period;
    return r < 0 ? r + period : r;
}

static uint8_t over(unsigned source, unsigned alpha, unsigned under)
{
    return (uint8_t)((alpha * source + (255u - alpha) * under + 127u) / 255u);
}

static rmgui_color_t stripe_over(rmgui_color_t under)
{
    return (rmgui_color_t){over(255, 96, under.r), over(255, 96, under.g),
                           over(255, 96, under.b), 255};
}

static rmgui_color_t expect_pixel(const model_t *m, int x, int y)
{
    rmgui_rect_t r = m->rect, in = inner_of(m);
    int bw = m->rs->border_width;
    int64_t extent = m->horizontal ? in.w : in.h;
    int64_t cross = m->horizontal ? in.h : in.w;
    int64_t pos = m->horizontal ? x - in.x : in.y + in.h - 1 - y;
    int64_t across = m->horizontal ? y - in.y : x - in.x;

    if (!in_rect(r, x, y))
        return SENTINEL;
    if (x < r.x + bw || x >= r.x + r.w - bw || y < r.y + bw || y >= r.y + r.h - bw)
        return BORDER;
    if (!in_rect(in, x, y) || pos < m->start || pos >= extent)
        return TRACK;
    if (m->segmented) {
        int64_t length = m->rs->chunk_length;
        int64_t pitch = length + m->rs->chunk_gap;
        int64_t rel = pos - m->start, end, cs, c0;
        if (rel >= m->window || rel % pitch >= length)
            return TRACK;
        end = rel / pitch * pitch + length;
        if (end > m->window)
            end = m->window;
        cs = m->rs->chunk_cross_size < cross ? m->rs->chunk_cross_size : cross;
        c0 = (cross - cs) / 2;
        return end <= m->lit && across >= c0 && across < c0 + cs ? m->fill : TRACK;
    }
    if (pos >= m->start + m->lit)
        return TRACK;
    if (m->stripes) {
        int period = 8 * m->rs->scale_percent / 100;
        int ox = m->rs->skin_origin_x + (m->horizontal ? m->shift : 0);
        int oy = m->rs->skin_origin_y - (m->horizontal ? 0 : m->shift);
        int sx = floor_mod(x - ox, period) * 8 / period;
        int sy = floor_mod(y - oy, period) * 8 / period;
        if (((sx + sy) & 7) < 4)
            return stripe_over(m->fill);
    }
    return m->fill;
}

static int matches(const rmgui_fb_t *fb, const model_t *m, const char *what)
{
    int x, y;
    for (y = 0; y < fb->height; ++y)
        for (x = 0; x < fb->width; ++x) {
            rmgui_color_t got = pixel(fb, x, y), want = expect_pixel(m, x, y);
            if (!same(got, want)) {
                printf("FAIL %s: pixel (%d,%d) is %d,%d,%d,%d, want %d,%d,%d,%d\n",
                       what, x, y, got.r, got.g, got.b, got.a, want.r, want.g,
                       want.b, want.a);
                ++failures;
                return 0;
            }
        }
    return 1;
}

static int64_t floor_extent(int64_t length, uint32_t value, uint32_t maximum)
{
    return (int64_t)((uint64_t)length * value / maximum);
}

/* Pixels of colour `c` on the centre line across the fill axis of rect `in`. */
static int count_on_axis(const rmgui_fb_t *fb, rmgui_rect_t in, int horizontal,
                         rmgui_color_t c)
{
    int n = 0, i;
    int len = horizontal ? in.w : in.h;
    for (i = 0; i < len; ++i) {
        int x = horizontal ? in.x + i : in.x + in.w / 2;
        int y = horizontal ? in.y + in.h / 2 : in.y + i;
        n += same(pixel(fb, x, y), c);
    }
    return n;
}

/* Maximal runs of colour `c` along the same centre line. */
static int runs_on_axis(const rmgui_fb_t *fb, rmgui_rect_t in, int horizontal,
                        rmgui_color_t c)
{
    int runs = 0, previous = 0, i;
    int len = horizontal ? in.w : in.h;
    for (i = 0; i < len; ++i) {
        int x = horizontal ? in.x + i : in.x + in.w / 2;
        int y = horizontal ? in.y + in.h / 2 : in.y + i;
        int now = same(pixel(fb, x, y), c);
        runs += now && !previous;
        previous = now;
    }
    return runs;
}

/* ---------------------------------------------------------- determinate */

/* Odd interior lengths tell floor from nearest: 101 * 1/2 is 50.5, 101 * 1/3
 * 33.67. Exact bounds, border ring and padding at 100% and 200%, both
 * orientations. Catches round-to-nearest or ceiling extents, a fill drawn
 * over the padding or border, and a vertical bar filling top-down. */
static void test_determinate(void)
{
    static const struct { uint32_t value, maximum; int width; } cases[] = {
        {0, 100, 0}, {50, 100, 50}, {100, 100, 101}, {1, 3, 33},
        {2, 3, 67}, {1, 2, 50}, {99, 100, 99}, {0, 1, 0}, {1, 1, 101}};
    int scale, orient, i;
    for (scale = 100; scale <= 200; scale += 100)
        for (orient = 0; orient < 2; ++orient)
            for (i = 0; i < (int)(sizeof cases / sizeof cases[0]); ++i) {
                rmgui_style_resolved_t rs = style(scale, RMGUI_PROGRESS_FILL_SMOOTH);
                int inset = rs.border_width + rs.padding_x;
                rmgui_rect_t rect = orient == 0
                    ? (rmgui_rect_t){5, 3, 2 * inset + 101, 2 * inset + 14}
                    : (rmgui_rect_t){7, 4, 2 * inset + 14, 2 * inset + 101};
                rmgui_progress_t p = bar(cases[i].maximum, cases[i].value,
                                         RMGUI_PROGRESS_DETERMINATE,
                                         (rmgui_progress_orientation_t)orient);
                rmgui_fb_t fb = make_fb(240, 240);
                model_t m = model(&rs, rect, orient == 0);
                char what[96];
                paint(&fb, &rs, rect, &p);
                m.lit = floor_extent(orient == 0 ? rect.w - 2 * inset : rect.h - 2 * inset,
                                     cases[i].value, cases[i].maximum);
                (void)snprintf(what, sizeof what, "determinate %d%% orient %d %u/%u",
                               scale, orient, (unsigned)cases[i].value,
                               (unsigned)cases[i].maximum);
                (void)matches(&fb, &m, what);
                expect_num(count_on_axis(&fb, inner_of(&m), orient == 0, FILL) ==
                               cases[i].width, what,
                           count_on_axis(&fb, inner_of(&m), orient == 0, FILL),
                           cases[i].width);
                rmgui_fb_free(&fb);
            }
}

/* Measure: resolved sizes, swapped for vertical, minimum thickness raised to
 * 2*(border+padding)+1 and the preferred thickness never below it, even at a
 * UI scale where the resolved border and padding round to little. Catches an
 * unraised minimum, an unswapped vertical result, text-dependent sizes and an
 * output written on refusal. */
static void test_measure(void)
{
    rmgui_style_resolved_t rs = style_plain(100, 0);
    rmgui_size_t mn, pf;
    rmgui_size_t sentinel_min = {-7, -8}, sentinel_pref = {-9, -10};

    expect(rmgui_progress_measure(&rs, RMGUI_PROGRESS_HORIZONTAL, &mn, &pf) == 0 &&
               mn.w == 24 && mn.h == 7 && pf.w == 160 && pf.h == 16,
           "measure horizontal 100%: min 24x7 (4 raised to 2*(1+2)+1), preferred 160x16");
    expect(rmgui_progress_measure(&rs, RMGUI_PROGRESS_VERTICAL, &mn, &pf) == 0 &&
               mn.w == 7 && mn.h == 24 && pf.w == 16 && pf.h == 160,
           "measure vertical 100% swaps both sizes");
    rs = style_plain(200, 0);
    expect(rmgui_progress_measure(&rs, RMGUI_PROGRESS_HORIZONTAL, &mn, &pf) == 0 &&
               mn.w == 48 && mn.h == 13 && pf.w == 320 && pf.h == 32,
           "measure horizontal 200%: min 48x13 (8 raised to 2*(2+4)+1), preferred 320x32");
    rs = style_plain(25, 0);
    expect(rmgui_progress_measure(&rs, RMGUI_PROGRESS_HORIZONTAL, &mn, &pf) == 0 &&
               mn.w == 6 && mn.h == 3 && pf.w == 40 && pf.h == 4,
           "measure horizontal 25%: min thickness 1 raised to 3, preferred 4");
    rs.preferred_thickness = 1;
    rs.min_thickness = 0;
    rs.border_width = 3;
    rs.padding_x = rs.padding_y = 2;
    expect(rmgui_progress_measure(&rs, RMGUI_PROGRESS_VERTICAL, &mn, &pf) == 0 &&
               mn.w == 11 && pf.w == 11,
           "preferred thickness is raised to the raised minimum");
    rs.padding_y = 20;
    expect(rmgui_progress_measure(&rs, RMGUI_PROGRESS_VERTICAL, &mn, &pf) == 0 &&
               mn.w == 11 && pf.w == 11,
           "a vertical bar's thickness follows its x padding only");
    mn = sentinel_min;
    pf = sentinel_pref;
    expect(rmgui_progress_measure(NULL, RMGUI_PROGRESS_HORIZONTAL, &mn, &pf) == -1 &&
               rmgui_progress_measure(&rs, RMGUI_PROGRESS_HORIZONTAL, NULL, &pf) == -1 &&
               rmgui_progress_measure(&rs, RMGUI_PROGRESS_HORIZONTAL, &mn, NULL) == -1 &&
               rmgui_progress_measure(&rs, (rmgui_progress_orientation_t)2, &mn, &pf) == -1,
           "measure refuses NULL inputs and an invalid orientation");
    rs.border_width = -1;
    expect(rmgui_progress_measure(&rs, RMGUI_PROGRESS_HORIZONTAL, &mn, &pf) == -1,
           "measure refuses a negative border");
    expect(mn.w == -7 && mn.h == -8 && pf.w == -9 && pf.h == -10,
           "a refused measure leaves both outputs unchanged");
}

/* ------------------------------------------------------------ segmented */

/* Blocks 8x12 (scaled) with gap 2 over a 53-long interior: blocks end at 8,
 * 18, 28, 38, 48 and a clipped 3-long last block ends at 53. A block lights
 * only when its whole visible extent is within the filled extent, whether the
 * boundary falls inside a block, in a gap or at 100%. Catches partially lit
 * blocks, round-up thresholds (a block lit when the extent is one short) and
 * a final clipped block that never lights. */
static void test_segments(void)
{
    static const int values[2][12] = {
        {0, 7, 8, 9, 17, 18, 27, 28, 47, 48, 52, 53},
        {0, 15, 16, 19, 35, 36, 55, 56, 95, 96, 104, 106}};
    static const int blocks[] = {0, 0, 1, 1, 1, 2, 2, 3, 4, 5, 5, 6};
    int scale, orient, i;
    for (scale = 100; scale <= 200; scale += 100)
        for (orient = 0; orient < 2; ++orient)
            for (i = 0; i < (int)(sizeof values / sizeof values[0]); ++i) {
                rmgui_style_resolved_t rs = style(scale, RMGUI_PROGRESS_FILL_SEGMENTED);
                int inset = rs.border_width + rs.padding_x;
                int length = 53 * scale / 100;
                int v = values[scale == 200][i];
                rmgui_rect_t rect = orient == 0
                    ? (rmgui_rect_t){4, 5, 2 * inset + length, 2 * inset + 18 * scale / 100}
                    : (rmgui_rect_t){6, 4, 2 * inset + 18 * scale / 100, 2 * inset + length};
                rmgui_progress_t p = bar((uint32_t)length, (uint32_t)v,
                                         RMGUI_PROGRESS_DETERMINATE,
                                         (rmgui_progress_orientation_t)orient);
                rmgui_fb_t fb = make_fb(240, 240);
                model_t m = model(&rs, rect, orient == 0);
                char what[96];
                m.segmented = 1;
                m.window = length;
                m.lit = v;
                paint(&fb, &rs, rect, &p);
                (void)snprintf(what, sizeof what, "segments %d%% orient %d value %d/%d",
                               scale, orient, v, length);
                (void)matches(&fb, &m, what);
                expect_num(runs_on_axis(&fb, inner_of(&m), orient == 0, FILL) == blocks[i],
                           what, runs_on_axis(&fb, inner_of(&m), orient == 0, FILL),
                           blocks[i]);
                rmgui_fb_free(&fb);
            }
}

/* The extent is floor(inner*value/maximum): 53*52/100 is 27.56, so the third
 * block (ending at 28) stays dark; rounding to nearest would light it. At
 * 200%, 106*524/1000 is 55.54 against a block ending at 56. */
static void test_segment_floor(void)
{
    int scale;
    for (scale = 100; scale <= 200; scale += 100) {
        rmgui_style_resolved_t rs = style(scale, RMGUI_PROGRESS_FILL_SEGMENTED);
        int inset = rs.border_width + rs.padding_x;
        int length = 53 * scale / 100;
        rmgui_rect_t rect = {3, 3, 2 * inset + length, 2 * inset + 18 * scale / 100};
        rmgui_progress_t p = scale == 100
            ? bar(100, 52, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL)
            : bar(1000, 524, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
        rmgui_fb_t fb = make_fb(240, 240);
        model_t m = model(&rs, rect, 1);
        paint(&fb, &rs, rect, &p);
        expect_num(runs_on_axis(&fb, inner_of(&m), 1, FILL) == 2,
                   "segment floor: two blocks, not a rounded-up third",
                   runs_on_axis(&fb, inner_of(&m), 1, FILL), 2);
        rmgui_fb_free(&fb);
    }
}

/* Cross extent is min(chunk_cross_size, interior cross), centred: a 10-high
 * interior is covered whole by a 12-high block, an 18-high one leaves 3 track
 * rows each side. Catches an uncentred or unclamped cross extent. */
static void test_segment_cross(void)
{
    int thin;
    for (thin = 0; thin < 2; ++thin) {
        rmgui_style_resolved_t rs = style(100, RMGUI_PROGRESS_FILL_SEGMENTED);
        rmgui_rect_t rect = {2, 2, 59, thin ? 16 : 24};
        rmgui_progress_t p = bar(53, 53, RMGUI_PROGRESS_DETERMINATE,
                                 RMGUI_PROGRESS_HORIZONTAL);
        rmgui_fb_t fb = make_fb(80, 40);
        model_t m = model(&rs, rect, 1);
        m.segmented = 1;
        m.window = 53;
        m.lit = 53;
        paint(&fb, &rs, rect, &p);
        (void)matches(&fb, &m, thin ? "thin segmented bar" : "tall segmented bar");
        expect(runs_on_axis(&fb, inner_of(&m), 1, FILL) == 6,
               "segment cross: six blocks on a thin or tall interior");
        rmgui_fb_free(&fb);
    }
}

/* ---------------------------------------------------------- indeterminate */

static void expect_chunk(const rmgui_fb_t *fb, const model_t *m, int disp,
                         const char *what)
{
    rmgui_rect_t in = inner_of(m);
    int64_t extent = m->horizontal ? in.w : in.h;
    int64_t chunk = extent * m->rs->indeterminate_size_pct / 100;
    model_t want = *m;
    want.start = disp;
    want.lit = chunk;
    if (!matches(fb, &want, what))
        return;
    expect_num(count_on_axis(fb, in, m->horizontal, FILL) == chunk, what,
               count_on_axis(fb, in, m->horizontal, FILL), chunk);
}

/* The chunk is floor(101*25/100)=25 long over 76 of travel; a triangular
 * sweep: displacement floor(76*k/1200) with k rising 0..1200 then falling.
 * Phases driven by step. Catches a wrapping (sawtooth) sweep, a blank frame at
 * the period, round-to-nearest travel and a chunk drawn from the wrong edge
 * when vertical. */
static void test_indeterminate(void)
{
    static const int steps[] = {100, 200, 100, 200, 100, 200, 200, 100};
    static const int phases[] = {100, 300, 400, 600, 700, 900, 1100, 1200};
    static const int disps[] = {12, 38, 50, 76, 63, 38, 12, 0};
    int scale, orient, i;
    for (scale = 100; scale <= 200; scale += 100)
        for (orient = 0; orient < 2; ++orient) {
            rmgui_style_resolved_t rs = style(scale, RMGUI_PROGRESS_FILL_SMOOTH);
            int inset = rs.border_width + rs.padding_x;
            int length = 101 * scale / 100;
            rmgui_rect_t rect = orient == 0
                ? (rmgui_rect_t){5, 3, 2 * inset + length, 2 * inset + 14}
                : (rmgui_rect_t){7, 4, 2 * inset + 14, 2 * inset + length};
            rmgui_progress_t p = bar(10, 3, RMGUI_PROGRESS_INDETERMINATE,
                                     (rmgui_progress_orientation_t)orient);
            model_t m = model(&rs, rect, orient == 0);
            rmgui_fb_t fb = make_fb(240, 240);
            int64_t travel = length - length * 25 / 100;
            expect(travel > 0, "indeterminate travel is positive");
            paint(&fb, &rs, rect, &p);
            expect_chunk(&fb, &m, 0, "indeterminate phase 0");
            for (i = 0; i < 8; ++i) {
                char what[64];
                int disp = (int)(travel * (phases[i] <= 600 ? 2 * phases[i]
                                                             : 2 * (1200 - phases[i])) / 1200);
                expect(rmgui_progress_step(&p, &rs, (uint16_t)steps[i]) == 1,
                       "an indeterminate step reports the phase change");
                if (scale == 100)
                    expect_num(disp == disps[i], "indeterminate displacement table",
                               disp, disps[i]);
                rmgui_fb_clear(&fb, SENTINEL);
                paint(&fb, &rs, rect, &p);
                (void)snprintf(what, sizeof what, "indeterminate %d%% orient %d phase %d",
                               scale, orient, phases[i] % 1200);
                expect_chunk(&fb, &m, disp, what);
            }
            expect_num(p.phase_ms == 0, "one full period returns the phase to 0",
                       p.phase_ms, 0);
            rmgui_fb_free(&fb);
        }
}

/* Segmented and striped rendering sit inside the chunk: the chunk of an
 * indeterminate segmented bar is partitioned from its own leading edge. */
static void test_indeterminate_segments(void)
{
    rmgui_style_resolved_t rs = style(100, RMGUI_PROGRESS_FILL_SEGMENTED);
    rmgui_rect_t rect = {4, 4, 6 + 101, 24};
    rmgui_progress_t p = bar(10, 0, RMGUI_PROGRESS_INDETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
    model_t m = model(&rs, rect, 1);
    rmgui_fb_t fb = make_fb(140, 40);
    (void)rmgui_progress_step(&p, &rs, 300);
    m.segmented = 1;
    m.start = 38;
    m.window = 25;
    m.lit = 25;
    paint(&fb, &rs, rect, &p);
    (void)matches(&fb, &m, "indeterminate segmented chunk");
    expect_num(runs_on_axis(&fb, inner_of(&m), 1, FILL) == 3,
               "a 25-long chunk holds blocks at 0, 10 and a clipped 5",
               runs_on_axis(&fb, inner_of(&m), 1, FILL), 3);
    rmgui_fb_free(&fb);
}

/* A retained phase past the style's period paints as its remainder, and a
 * zero period neither divides nor sweeps. Catches a paint that reads the raw
 * phase (a chunk off the end, a stripe offset beyond one tile). */
static void test_stale_phase(void)
{
    rmgui_style_resolved_t rs = style(100, RMGUI_PROGRESS_FILL_BARBERSHOP);
    rmgui_rect_t rect = {5, 3, 107, 20};
    rmgui_progress_t a = bar(10, 10, RMGUI_PROGRESS_INDETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
    rmgui_progress_t b = a;
    rmgui_fb_t fa = make_fb(140, 40), fb = make_fb(140, 40);
    model_t m = model(&rs, rect, 1);

    a.phase_ms = 100;
    a.stripe_phase_ms = 50;
    b.phase_ms = 1300;
    b.stripe_phase_ms = 650;
    paint(&fa, &rs, rect, &a);
    paint(&fb, &rs, rect, &b);
    expect(memcmp(fa.pixels, fb.pixels, fb_bytes(&fa)) == 0,
           "phases 1300/650 paint as 100/50 under periods 1200/600");
    rs.indeterminate_period_ms = 0;
    rs.stripe_period_ms = 0;
    rmgui_fb_clear(&fb, SENTINEL);
    paint(&fb, &rs, rect, &b);
    m.stripes = 1;
    m.start = 38;
    m.lit = 25;
    (void)matches(&fb, &m, "zero periods paint a centred chunk with still stripes");
    rmgui_fb_free(&fa);
    rmgui_fb_free(&fb);
}

/* A radius rounds the track: the corner pixel is outside it, edge midpoints
 * carry the border, the interior the track, and an oversized radius clamps to
 * half the shorter side; a 1-pixel bar still paints. Catches an unclamped
 * radius, a rounded track that loses its border, and a rounded 1-pixel bar
 * that vanishes. */
static void test_rounded(void)
{
    static const int radii[] = {6, 1000};
    int i;
    for (i = 0; i < 2; ++i) {
        rmgui_style_resolved_t rs = style(100, RMGUI_PROGRESS_FILL_SMOOTH);
        rmgui_rect_t rect = {4, 4, 107, 20};
        rmgui_progress_t p = bar(10, 10, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
        rmgui_fb_t fb = make_fb(130, 40);
        rs.radius = radii[i];
        paint(&fb, &rs, rect, &p);
        expect(same(pixel(&fb, rect.x, rect.y), SENTINEL) &&
                   same(pixel(&fb, rect.x + rect.w - 1, rect.y + rect.h - 1), SENTINEL),
               "a rounded track leaves its corner pixels untouched");
        expect(same(pixel(&fb, rect.x + 53, rect.y), BORDER) &&
                   same(pixel(&fb, rect.x + 53, rect.y + rect.h - 1), BORDER) &&
                   (i == 1 || same(pixel(&fb, rect.x, rect.y + 10), BORDER)) &&
                   same(pixel(&fb, rect.x + 53, rect.y + 10), FILL),
               "a rounded track keeps its border on the edges and its fill inside");
        rmgui_fb_free(&fb);
    }
    {
        rmgui_style_resolved_t rs = style(100, RMGUI_PROGRESS_FILL_SMOOTH);
        rmgui_progress_t p = bar(10, 10, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
        rmgui_fb_t fb = make_fb(20, 5);
        rs.radius = 4;
        rs.border_width = 0;
        rs.padding_x = rs.padding_y = 0;
        paint(&fb, &rs, (rmgui_rect_t){2, 2, 10, 1}, &p);
        expect(same(pixel(&fb, 6, 2), FILL), "a one-pixel bar with a radius paints its fill");
        rmgui_fb_free(&fb);
    }
}

/* ----------------------------------------------------------------- step */

static void test_step(void)
{
    rmgui_style_resolved_t rs = style(100, RMGUI_PROGRESS_FILL_SMOOTH);
    rmgui_progress_t a = bar(10, 1, RMGUI_PROGRESS_INDETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
    rmgui_progress_t b = a;
    rmgui_progress_t before;
    int i;

    /* Partition invariance: 1000 ms at once equals ten steps of 100 ms.
     * Catches per-call (not per-ms) advance and lost remainders. */
    expect(rmgui_progress_step(&a, &rs, 1000) == 1, "step 1000 reports a change");
    for (i = 0; i < 10; ++i)
        (void)rmgui_progress_step(&b, &rs, 100);
    expect(a.phase_ms == 1000 && b.phase_ms == 1000 && a.stripe_phase_ms == 0 &&
               b.stripe_phase_ms == 0,
           "1000 ms equals ten 100 ms steps, and the stripe phase stays still");

    before = a;
    expect(rmgui_progress_step(&a, &rs, 0) == 0 && memcmp(&a, &before, sizeof a) == 0,
           "dt 0 changes nothing");

    /* The largest dt is reduced modulo the period: 65535 % 1200 = 735. */
    a.phase_ms = 0;
    expect(rmgui_progress_step(&a, &rs, UINT16_MAX) == 1 &&
               a.phase_ms == (uint16_t)(UINT16_MAX % 1200),
           "a uint16 maximum dt is reduced modulo the period");
    {
        rmgui_progress_t c = bar(10, 1, RMGUI_PROGRESS_INDETERMINATE,
                                 RMGUI_PROGRESS_HORIZONTAL);
        uint32_t total = 0, k;
        for (k = 0; k < 37; ++k) {
            uint16_t dt = (uint16_t)(k * 997u % 65536u);
            (void)rmgui_progress_step(&c, &rs, dt);
            total += dt;
        }
        expect_num(c.phase_ms == total % 1200, "37 odd steps equal their sum modulo the period",
                   c.phase_ms, total % 1200);
    }

    /* A period change normalizes the retained phase first: phase 1100 under
     * period 1000 is 100, and 50 ms later 150. Catches an unnormalized phase
     * past the new period. */
    a.phase_ms = 0;
    (void)rmgui_progress_step(&a, &rs, 1100);
    expect(a.phase_ms == 1100, "phase 1100 under period 1200");
    rs.indeterminate_period_ms = 1000;
    expect(rmgui_progress_step(&a, &rs, 50) == 1 && a.phase_ms == 150,
           "a shorter period normalizes phase 1100 to 100 before advancing");
    expect(rmgui_progress_step(&a, &rs, 1000) == 0 && a.phase_ms == 150,
           "a whole number of periods leaves the phase, reporting no change");

    /* Only the relevant phase advances: determinate bars do not, indeterminate
     * smooth bars do not move stripes, barbershop moves stripes only. */
    {
        rmgui_style_resolved_t shop = style(100, RMGUI_PROGRESS_FILL_BARBERSHOP);
        rmgui_progress_t det = bar(10, 4, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
        rmgui_progress_t ind = bar(10, 4, RMGUI_PROGRESS_INDETERMINATE, RMGUI_PROGRESS_VERTICAL);
        before = det;
        expect(rmgui_progress_step(&det, &rs, 700) == 0 && memcmp(&det, &before, sizeof det) == 0,
               "a smooth determinate bar never advances");
        expect(rmgui_progress_step(&det, &shop, 700) == 1 && det.phase_ms == 0 &&
                   det.stripe_phase_ms == 100,
               "a determinate barbershop advances stripes only (700 % 600)");
        expect(rmgui_progress_step(&ind, &shop, 700) == 1 && ind.phase_ms == 700 &&
                   ind.stripe_phase_ms == 100,
               "an indeterminate barbershop advances both phases");
        rs.indeterminate_period_ms = 1200;
        ind.phase_ms = ind.stripe_phase_ms = 0;
        expect(rmgui_progress_step(&ind, &rs, 700) == 1 && ind.phase_ms == 700 &&
                   ind.stripe_phase_ms == 0,
               "an indeterminate smooth bar does not move stripes");
    }

    /* Refusals leave the record unchanged and return 0. */
    {
        rmgui_progress_t bad = a;
        rmgui_style_resolved_t zero = rs;
        zero.indeterminate_period_ms = 0;
        before = a;
        expect(rmgui_progress_step(NULL, &rs, 5) == 0 &&
                   rmgui_progress_step(&a, NULL, 5) == 0 &&
                   rmgui_progress_step(&a, &zero, 5) == 0 &&
                   memcmp(&a, &before, sizeof a) == 0,
               "NULL arguments and a zero period change nothing");
        bad.mode = 2;
        before = bad;
        expect(rmgui_progress_step(&bad, &rs, 5) == 0 && memcmp(&bad, &before, sizeof bad) == 0,
               "an invalid mode changes nothing");
        bad = a;
        bad.maximum = 0;
        before = bad;
        expect(rmgui_progress_step(&bad, &rs, 5) == 0 && memcmp(&bad, &before, sizeof bad) == 0,
               "a zero maximum changes nothing");
        rs.fill_mode = 7;
        before = a;
        expect(rmgui_progress_step(&a, &rs, 5) == 0 && memcmp(&a, &before, sizeof a) == 0,
               "an invalid fill mode changes nothing");
    }
}

/* ------------------------------------------------------------ barbershop */

/* The stripe tile origin is displaced floor(phase * tile_period / period)
 * along the main axis (+x; -y for a vertical bar), on top of the record's
 * device origin. Catches a fixed origin, a displacement in the wrong
 * direction, an origin in element-local coordinates (the base origin here is
 * non-zero) and a pattern that does not return after one period. */
static void test_barbershop(void)
{
    static const int steps[] = {150, 150, 150, 150, 600};
    int scale, orient, i;
    for (scale = 100; scale <= 200; scale += 100)
        for (orient = 0; orient < 2; ++orient) {
            rmgui_style_resolved_t rs = style(scale, RMGUI_PROGRESS_FILL_BARBERSHOP);
            int inset = rs.border_width + rs.padding_x;
            rmgui_rect_t rect = orient == 0
                ? (rmgui_rect_t){5, 3, 2 * inset + 101, 2 * inset + 14}
                : (rmgui_rect_t){7, 4, 2 * inset + 14, 2 * inset + 101};
            rmgui_progress_t p = bar(10, 7, RMGUI_PROGRESS_DETERMINATE,
                                     (rmgui_progress_orientation_t)orient);
            rmgui_fb_t fb = make_fb(240, 240), first = make_fb(240, 240);
            model_t m = model(&rs, rect, orient == 0);
            int period = 8 * scale / 100;
            rs.skin_origin_x = 3;
            rs.skin_origin_y = 2;
            m.stripes = 1;
            m.lit = floor_extent(orient == 0 ? rect.w - 2 * inset : rect.h - 2 * inset, 7, 10);
            paint(&first, &rs, rect, &p);
            (void)matches(&first, &m, "barbershop phase 0");
            for (i = 0; i < 5; ++i) {
                char what[64];
                (void)rmgui_progress_step(&p, &rs, (uint16_t)steps[i]);
                m.shift = (int)((int64_t)(p.stripe_phase_ms % 600) * period / 600);
                rmgui_fb_clear(&fb, SENTINEL);
                paint(&fb, &rs, rect, &p);
                (void)snprintf(what, sizeof what, "barbershop %d%% orient %d stripe phase %d",
                               scale, orient, p.stripe_phase_ms);
                (void)matches(&fb, &m, what);
                if (i == 1)
                    expect_num(m.shift == period / 2, "half a period displaces half a tile",
                               m.shift, period / 2);
            }
            expect(p.stripe_phase_ms == 0 &&
                       memcmp(fb.pixels, first.pixels, fb_bytes(&fb)) == 0,
                   "a full stripe period restores the exact bytes");
            rmgui_fb_free(&fb);
            rmgui_fb_free(&first);
        }
}

/* ------------------------------------------------------- reduced motion */

/* Reduced motion centres the indeterminate chunk whatever the stored phase,
 * draws stripes at offset zero, and step neither changes nor reports. The
 * retained phase resumes when motion returns. Catches a reduced bar that still
 * sweeps, one that renders the stored phase, and a step that clears phases. */
static void test_reduced_motion(void)
{
    rmgui_style_resolved_t rs = style(100, RMGUI_PROGRESS_FILL_BARBERSHOP);
    rmgui_rect_t rect = {5, 3, 107, 20};
    rmgui_progress_t p = bar(10, 4, RMGUI_PROGRESS_INDETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
    rmgui_fb_t fb = make_fb(140, 40), still = make_fb(140, 40);
    model_t m = model(&rs, rect, 1);
    rmgui_progress_t before;

    (void)rmgui_progress_step(&p, &rs, 450);
    p.reduced_motion = 1;
    before = p;
    expect(rmgui_progress_step(&p, &rs, 300) == 0 && memcmp(&p, &before, sizeof p) == 0,
           "reduced motion: step returns 0 and keeps both phases");
    m.stripes = 1;
    m.start = 38;
    m.lit = 25;
    paint(&fb, &rs, rect, &p);
    (void)matches(&fb, &m, "reduced motion: centred chunk, stripe offset 0");
    p.phase_ms = 0;
    p.stripe_phase_ms = 0;
    paint(&still, &rs, rect, &p);
    expect(memcmp(fb.pixels, still.pixels, fb_bytes(&fb)) == 0,
           "reduced motion paints the same bytes at any stored phase");
    p = before;
    p.reduced_motion = 0;
    expect(rmgui_progress_step(&p, &rs, 300) == 1 && p.phase_ms == 750 &&
               p.stripe_phase_ms == 750 % 600,
           "motion resumes from the retained phases");
    rmgui_fb_free(&fb);
    rmgui_fb_free(&still);
}

/* DISABLED: step changes nothing; the resolved disabled fill colour paints. */
static void test_disabled(void)
{
    rmgui_style_resolved_t on = style_plain(100, RMGUI_STYLE_STATE_NORMAL);
    rmgui_style_resolved_t off = style_plain(100, RMGUI_STYLE_STATE_DISABLED);
    rmgui_progress_t p = bar(10, 10, RMGUI_PROGRESS_INDETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
    rmgui_progress_t before = p;
    rmgui_fb_t fb = make_fb(140, 40);
    rmgui_rect_t rect = {5, 3, 107, 20};
    rmgui_rect_t in;
    expect(rmgui_progress_step(&p, &off, 300) == 0 && memcmp(&p, &before, sizeof p) == 0,
           "a DISABLED step changes nothing");
    expect(rmgui_progress_step(&p, &on, 300) == 1, "the enabled style steps");
    paint(&fb, &off, rect, &p);
    in = (rmgui_rect_t){rect.x + off.border_width + off.padding_x,
                        rect.y + off.border_width + off.padding_y, 101, 14};
    expect(!same(on.fill, off.fill) && same(pixel(&fb, in.x + 38 + 5, in.y + 5), off.fill),
           "a DISABLED bar paints the disabled fill colour");
    rmgui_fb_free(&fb);
}

/* ---------------------------------------------------------- accessibility */

static void test_accessibility(void)
{
    rmgui_progress_t p;
    rmgui_progress_accessibility_t a;
    rmgui_progress_accessibility_t keep;
    memset(&p, 0xA5, sizeof p);
    expect(rmgui_progress_init(&p, 200, 37, RMGUI_PROGRESS_DETERMINATE,
                               RMGUI_PROGRESS_HORIZONTAL, "Upload") == 0 &&
               p.phase_ms == 0 && p.stripe_phase_ms == 0 && p.reduced_motion == 0 &&
               p.maximum == 200 && p.value == 37 && p.mode == RMGUI_PROGRESS_DETERMINATE &&
               p.orientation == RMGUI_PROGRESS_HORIZONTAL,
           "init zeroes phases and reduced_motion and stores its arguments");
    expect(rmgui_progress_accessibility(&p, &a) == 0 && a.minimum == 0 && a.maximum == 200 &&
               a.value == 37 && strcmp(a.label, "Upload") == 0 && a.indeterminate == 0,
           "determinate accessibility: 0..200 now 37, named Upload");
    p.mode = RMGUI_PROGRESS_INDETERMINATE;
    expect(rmgui_progress_accessibility(&p, &a) == 0 && a.indeterminate == 1 && a.value == 37 &&
               a.maximum == 200,
           "indeterminate accessibility flags it, keeping the value instead of announcing a percentage");
    expect(rmgui_progress_init(&p, 5, 5, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_VERTICAL,
                               NULL) == 0 &&
               rmgui_progress_accessibility(&p, &a) == 0 && a.label != NULL &&
               a.label[0] == '\0' && a.value == 5 && a.maximum == 5,
           "a NULL label is the empty name");
    memset(&keep, 0x5A, sizeof keep);
    a = keep;
    expect(rmgui_progress_accessibility(NULL, &a) == -1 &&
               rmgui_progress_accessibility(&p, NULL) == -1 &&
               memcmp(&a, &keep, sizeof a) == 0,
           "accessibility refuses NULL self and NULL output");
    p.maximum = 0;
    expect(rmgui_progress_accessibility(&p, &a) == -1 && memcmp(&a, &keep, sizeof a) == 0,
           "accessibility refuses an invalid record and leaves the output unchanged");
}

/* ------------------------------------------------------------- refusals */

static void test_refusals(void)
{
    rmgui_progress_t p;
    rmgui_progress_t pristine;
    rmgui_style_resolved_t rs = style(100, RMGUI_PROGRESS_FILL_SMOOTH);
    rmgui_rect_t rect = {5, 3, 107, 20};
    rmgui_fb_t fb = make_fb(140, 40), ref = make_fb(140, 40);
    rmgui_fb_t empty = {0};
    rmgui_rect_t all = {0, 0, 140, 40};

    memset(&p, 0xA5, sizeof p);
    pristine = p;
    expect(rmgui_progress_init(&p, 0, 0, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL,
                               "x") == -1 &&
               rmgui_progress_init(&p, 5, 6, RMGUI_PROGRESS_DETERMINATE,
                                   RMGUI_PROGRESS_HORIZONTAL, "x") == -1 &&
               rmgui_progress_init(&p, 5, 1, (rmgui_progress_mode_t)2,
                                   RMGUI_PROGRESS_HORIZONTAL, "x") == -1 &&
               rmgui_progress_init(&p, 5, 1, RMGUI_PROGRESS_DETERMINATE,
                                   (rmgui_progress_orientation_t)2, "x") == -1 &&
               rmgui_progress_init(NULL, 5, 1, RMGUI_PROGRESS_DETERMINATE,
                                   RMGUI_PROGRESS_HORIZONTAL, "x") == -1 &&
               memcmp(&p, &pristine, sizeof p) == 0,
           "init refuses a zero maximum, value > maximum, bad enums and NULL, leaving self unchanged");

    p = bar(10, 4, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
    pristine = p;
    expect(rmgui_progress_set_value(&p, 11) == -1 && memcmp(&p, &pristine, sizeof p) == 0 &&
               rmgui_progress_set_value(NULL, 1) == -1,
           "set_value refuses value > maximum and NULL, leaving the bar unchanged");
    expect(rmgui_progress_set_value(&p, 10) == 0 && p.value == 10 &&
               rmgui_progress_set_value(&p, 0) == 0 && p.value == 0,
           "set_value accepts 0 and the maximum");
    p.mode = 9;
    pristine = p;
    expect(rmgui_progress_set_value(&p, 1) == -1 && memcmp(&p, &pristine, sizeof p) == 0,
           "set_value refuses an invalid record");

    /* Invalid paint arguments draw nothing. */
    p = bar(10, 7, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
    memcpy(ref.pixels, fb.pixels, fb_bytes(&fb));
    rmgui_progress_paint(NULL, NULL, &rs, rect, all, &p, NULL);
    rmgui_progress_paint(&fb, NULL, NULL, rect, all, &p, NULL);
    rmgui_progress_paint(&fb, NULL, &rs, rect, all, NULL, NULL);
    rmgui_progress_paint(&empty, NULL, &rs, rect, all, &p, NULL);
    {
        rmgui_progress_t bad = p;
        rmgui_style_resolved_t badrs = rs;
        bad.mode = 2;
        rmgui_progress_paint(&fb, NULL, &rs, rect, all, &bad, NULL);
        bad = p;
        bad.orientation = 2;
        rmgui_progress_paint(&fb, NULL, &rs, rect, all, &bad, NULL);
        bad = p;
        bad.value = 11;
        rmgui_progress_paint(&fb, NULL, &rs, rect, all, &bad, NULL);
        bad = p;
        bad.maximum = 0;
        rmgui_progress_paint(&fb, NULL, &rs, rect, all, &bad, NULL);
        bad = p;
        bad.reduced_motion = 2;
        rmgui_progress_paint(&fb, NULL, &rs, rect, all, &bad, NULL);
        badrs.fill_mode = 3;
        rmgui_progress_paint(&fb, NULL, &badrs, rect, all, &p, NULL);
        badrs = rs;
        badrs.border_width = -1;
        rmgui_progress_paint(&fb, NULL, &badrs, rect, all, &p, NULL);
        badrs = rs;
        badrs.scale_percent = 0;
        rmgui_progress_paint(&fb, NULL, &badrs, rect, all, &p, NULL);
    }
    rmgui_progress_paint(&fb, NULL, &rs, (rmgui_rect_t){5, 3, 0, 20}, all, &p, NULL);
    rmgui_progress_paint(&fb, NULL, &rs, rect, (rmgui_rect_t){0, 0, 0, 40}, &p, NULL);
    rmgui_progress_paint(&fb, NULL, &rs, rect, (rmgui_rect_t){500, 500, 10, 10}, &p, NULL);
    expect(memcmp(fb.pixels, ref.pixels, fb_bytes(&fb)) == 0,
           "invalid or empty paints leave the framebuffer unchanged");

    /* Clipping: pixels outside the clip stay untouched; inside they equal the
     * unclipped paint. Catches a fill or border drawn at the clip's edge or
     * outside it. */
    {
        rmgui_rect_t clip = {20, 6, 41, 12};
        rmgui_fb_t full = make_fb(140, 40);
        int x, y, bad = 0;
        rmgui_progress_paint(&fb, NULL, &rs, rect, clip, &p, NULL);
        paint(&full, &rs, rect, &p);
        for (y = 0; y < fb.height; ++y)
            for (x = 0; x < fb.width; ++x)
                bad += !same(pixel(&fb, x, y),
                             in_rect(clip, x, y) ? pixel(&full, x, y) : SENTINEL);
        expect_num(bad == 0, "a clipped paint equals the unclipped one inside and is untouched outside",
                   bad, 0);
        rmgui_fb_free(&full);
    }
    rmgui_fb_free(&fb);
    rmgui_fb_free(&ref);
}

/* ------------------------------------------------------------------ text */

static unsigned char *load_file(const char *path, size_t *length)
{
    FILE *fp = fopen(path, "rb");
    unsigned char *data = NULL;
    long end;
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) == 0 && (end = ftell(fp)) > 0 && fseek(fp, 0, SEEK_SET) == 0) {
        data = (unsigned char *)malloc((size_t)end);
        if (data != NULL && fread(data, 1, (size_t)end, fp) != (size_t)end) {
            free(data);
            data = NULL;
        }
        *length = (size_t)end;
    }
    if (fclose(fp) != 0) {
        free(data);
        return NULL;
    }
    return data;
}

static unsigned char *g_font_bytes;
static rmgui_font_t g_font;

static int load_font(const char *path)
{
    size_t length = 0;
    g_font_bytes = load_file(path, &length);
    if (g_font_bytes == NULL || rmgui_font_init(&g_font, g_font_bytes, length) != 0) {
        printf("FAIL font %s: not readable, or refused by rmgui_font_init\n", path);
        return -1;
    }
    return 0;
}

static void unload_font(void)
{
    rmgui_font_fini(&g_font);
    free(g_font_bytes);
}

/* Text is centred in the outer rect and clipped; NULL font and empty or NULL
 * text paint none, and the bar's size ignores the text. Catches text drawn
 * outside rect or clip and text that changes the fill. */
static void test_text(void)
{
    rmgui_style_resolved_t rs = style(100, RMGUI_PROGRESS_FILL_SMOOTH);
    rmgui_rect_t rect = {5, 3, 107, 20};
    rmgui_rect_t all = {0, 0, 140, 40};
    rmgui_rect_t clip = {30, 3, 40, 20};
    rmgui_progress_t p = bar(10, 5, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
    rmgui_fb_t plain = make_fb(140, 40), with = make_fb(140, 40), none = make_fb(140, 40);
    rmgui_fb_t clipped = make_fb(140, 40);
    rmgui_size_t mn0, pf0, mn1, pf1;
    int x, y, inside = 0, outside = 0, leaked = 0;

    rs.text = (rmgui_color_t){255, 255, 0, 255};
    rmgui_progress_paint(&plain, &g_font, &rs, rect, all, &p, NULL);
    rmgui_progress_paint(&none, &g_font, &rs, rect, all, &p, "");
    expect(memcmp(plain.pixels, none.pixels, fb_bytes(&plain)) == 0,
           "empty text paints no text");
    rmgui_progress_paint(&none, NULL, &rs, rect, all, &p, "50%");
    expect(memcmp(plain.pixels, none.pixels, fb_bytes(&plain)) == 0,
           "a NULL font paints no text");
    rmgui_progress_paint(&with, &g_font, &rs, rect, all, &p, "50%");
    for (y = 0; y < with.height; ++y)
        for (x = 0; x < with.width; ++x)
            if (!same(pixel(&with, x, y), pixel(&plain, x, y))) {
                if (in_rect(rect, x, y))
                    ++inside;
                else
                    ++outside;
            }
    expect(inside > 0 && outside == 0, "text paints inside the rect and nowhere else");
    rmgui_progress_paint(&clipped, &g_font, &rs, rect, clip, &p, "50%");
    for (y = 0; y < clipped.height; ++y)
        for (x = 0; x < clipped.width; ++x)
            if (!in_rect(clip, x, y) && !same(pixel(&clipped, x, y), SENTINEL))
                ++leaked;
    expect_num(leaked == 0, "clipped text stays inside the clip", leaked, 0);
    rs.font_px = 14;
    expect(rmgui_progress_measure(&rs, RMGUI_PROGRESS_HORIZONTAL, &mn0, &pf0) == 0, "measure");
    rs.font_px = 40;
    expect(rmgui_progress_measure(&rs, RMGUI_PROGRESS_HORIZONTAL, &mn1, &pf1) == 0 &&
               mn0.w == mn1.w && mn0.h == mn1.h && pf0.w == pf1.w && pf0.h == pf1.h,
           "the font size does not affect measured sizes");
    rmgui_fb_free(&plain);
    rmgui_fb_free(&with);
    rmgui_fb_free(&none);
    rmgui_fb_free(&clipped);
}

/* ----------------------------------------------------------------- skins */

static uint8_t blue_px[3 * 3 * 4], yellow_px[4], stripes_px[2 * 4];
static rmgui_fb_t blue_sheet = {3, 3, blue_px};
static rmgui_fb_t yellow_sheet = {1, 1, yellow_px};
static rmgui_fb_t stripes_sheet = {2, 1, stripes_px};
static rmgui_skin_bound_t scratch[3];

static void put(uint8_t *p, rmgui_color_t c)
{
    p[0] = c.r;
    p[1] = c.g;
    p[2] = c.b;
    p[3] = c.a;
}

static rmgui_skin_t declaration(const char *sheet, rmgui_skin_part_t part,
                                rmgui_rect_t source, rmgui_skin_mode_t mode)
{
    rmgui_skin_t s;
    memset(&s, 0, sizeof s);
    (void)snprintf(s.sheet, sizeof s.sheet, "%s", sheet);
    s.source = source;
    s.tier_percent = 100;
    s.target = RMGUI_SKIN_TARGET_PROGRESS;
    s.part = (uint8_t)part;
    s.mode = (uint8_t)mode;
    if (mode == RMGUI_SKIN_NINE_PATCH) {
        s.left = s.right = s.top = s.bottom = (uint16_t)(source.w == 3 ? 1 : 0);
    }
    return s;
}

/* Bind `entries` (sorted by part) and resolve the PROGRESS class with them. */
static rmgui_style_resolved_t skinned(const rmgui_skin_t *entries, size_t count,
                                      int scale, int fill_mode,
                                      rmgui_skin_binding_t *binding)
{
    static const rmgui_skin_image_t images[3] = {
        {"blue", &blue_sheet}, {"yellow", &yellow_sheet}, {"stripes", &stripes_sheet}};
    rmgui_skin_set_t set = {entries, count};
    char error[96];
    rmgui_style_resolved_t rs;
    if (rmgui_skin_bind(&set, images, 3, scratch, 3, binding, error, sizeof error) != 0) {
        printf("FAIL skin bind: %s\n", error);
        exit(1);
    }
    if (rmgui_style_resolve_with_skins(rmgui_style_builtin(), binding,
                                       RMGUI_STYLE_CLASS_PROGRESS, 0, PX, scale, &rs) != 0) {
        puts("FAIL skin resolve");
        exit(1);
    }
    rs.background = TRACK;
    rs.border = BORDER;
    rs.fill = FILL;
    rs.fill_mode = fill_mode;
    return rs;
}

/* TRACK, FILL and STRIPES skins are consulted independently, each replacing
 * only its own part, and a missing part keeps its complete procedural
 * painting. Catches a skinned track that still draws the outline, a FILL skin
 * that replaces the track, a missing STRIPES that skips the builtin diagonal
 * tile and a skinned stripe period that is not the tile's own. */
static void test_skins(void)
{
    rmgui_skin_binding_t binding;
    rmgui_rect_t rect = {5, 3, 107, 20};
    rmgui_progress_t p = bar(10, 5, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
    int x, y, bad;
    put(blue_px, BLUE);
    {
        int i;
        for (i = 1; i < 9; ++i)
            memcpy(blue_px + 4 * i, blue_px, 4);
    }
    put(yellow_px, YELLOW);
    put(stripes_px, BLACK);
    put(stripes_px + 4, WHITE);

    /* FILL skin only: the track and border stay procedural. */
    {
        rmgui_skin_t e[1];
        rmgui_style_resolved_t rs;
        rmgui_fb_t fb = make_fb(140, 40);
        model_t m;
        e[0] = declaration("yellow", RMGUI_SKIN_PART_FILL, (rmgui_rect_t){0, 0, 1, 1},
                           RMGUI_SKIN_NINE_PATCH);
        rs = skinned(e, 1, 100, RMGUI_PROGRESS_FILL_SMOOTH, &binding);
        m = model(&rs, rect, 1);
        m.fill = YELLOW;
        m.lit = floor_extent(101, 5, 10);
        paint(&fb, &rs, rect, &p);
        (void)matches(&fb, &m, "FILL skin over a procedural track");
        rmgui_fb_free(&fb);
    }
    /* TRACK skin only: it replaces face and outline; the fill stays procedural. */
    {
        rmgui_skin_t e[1];
        rmgui_style_resolved_t rs;
        rmgui_fb_t fb = make_fb(140, 40);
        rmgui_rect_t in;
        e[0] = declaration("blue", RMGUI_SKIN_PART_TRACK, (rmgui_rect_t){0, 0, 3, 3},
                           RMGUI_SKIN_NINE_PATCH);
        rs = skinned(e, 1, 100, RMGUI_PROGRESS_FILL_SMOOTH, &binding);
        in = (rmgui_rect_t){rect.x + 3, rect.y + 3, 101, 14};
        paint(&fb, &rs, rect, &p);
        bad = 0;
        for (y = 0; y < fb.height; ++y)
            for (x = 0; x < fb.width; ++x) {
                rmgui_color_t want = !in_rect(rect, x, y) ? SENTINEL
                    : in_rect(in, x, y) && x - in.x < 50 ? FILL : BLUE;
                bad += !same(pixel(&fb, x, y), want);
            }
        expect_num(bad == 0, "TRACK skin replaces face and outline, FILL stays procedural",
                   bad, 0);
        rmgui_fb_free(&fb);
    }
    /* No skin entries for the bar: complete procedural painting. */
    {
        rmgui_skin_t e[1];
        rmgui_style_resolved_t rs;
        rmgui_fb_t fb = make_fb(140, 40);
        model_t m;
        e[0] = declaration("blue", RMGUI_SKIN_PART_THUMB, (rmgui_rect_t){0, 0, 3, 3},
                           RMGUI_SKIN_NINE_PATCH);
        e[0].target = RMGUI_SKIN_TARGET_SCROLLBAR;
        rs = skinned(e, 1, 100, RMGUI_PROGRESS_FILL_SMOOTH, &binding);
        m = model(&rs, rect, 1);
        m.lit = floor_extent(101, 5, 10);
        paint(&fb, &rs, rect, &p);
        (void)matches(&fb, &m, "unrelated skin: procedural paint");
        rmgui_fb_free(&fb);
    }
    /* STRIPES skin only: its own 2x1 tile at 100%, so the period is 2 and 300 ms
     * of a 600 ms stripe period displaces by one pixel. */
    {
        rmgui_skin_t e[1];
        rmgui_style_resolved_t rs;
        int phase;
        e[0] = declaration("stripes", RMGUI_SKIN_PART_STRIPES, (rmgui_rect_t){0, 0, 2, 1},
                           RMGUI_SKIN_TILE);
        rs = skinned(e, 1, 100, RMGUI_PROGRESS_FILL_BARBERSHOP, &binding);
        p = bar(10, 10, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
        for (phase = 0; phase < 2; ++phase) {
            rmgui_fb_t fb = make_fb(140, 40);
            int shift = phase;
            paint(&fb, &rs, rect, &p);
            bad = 0;
            for (x = rect.x + 3; x < rect.x + 3 + 101; ++x)
                bad += !same(pixel(&fb, x, rect.y + 10),
                             floor_mod(x - shift, 2) == 0 ? BLACK : WHITE);
            expect_num(bad == 0, phase == 0 ? "skin stripes at phase 0" : "skin stripes at 300 ms",
                       bad, 0);
            (void)rmgui_progress_step(&p, &rs, 300);
            rmgui_fb_free(&fb);
        }
    }
    /* FILL skin with no STRIPES entry and BARBERSHOP: the builtin diagonal tile
     * is laid over the skinned fill. */
    {
        rmgui_skin_t e[1];
        rmgui_style_resolved_t rs;
        rmgui_fb_t fb = make_fb(140, 40);
        model_t m;
        e[0] = declaration("yellow", RMGUI_SKIN_PART_FILL, (rmgui_rect_t){0, 0, 1, 1},
                           RMGUI_SKIN_NINE_PATCH);
        rs = skinned(e, 1, 100, RMGUI_PROGRESS_FILL_BARBERSHOP, &binding);
        p = bar(10, 10, RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL);
        m = model(&rs, rect, 1);
        m.fill = YELLOW;
        m.stripes = 1;
        m.lit = 101;
        paint(&fb, &rs, rect, &p);
        (void)matches(&fb, &m, "builtin stripes over a skinned fill");
        rmgui_fb_free(&fb);
    }
}

/* ---------------------------------------------------------------- digest */

static uint32_t fnv_bytes(uint32_t hash, const uint8_t *bytes, size_t length)
{
    size_t i;
    for (i = 0; i < length; ++i)
        hash = (hash ^ bytes[i]) * UINT32_C(16777619);
    return hash;
}

/* Every fill mode, both orientations and activities at 100% and 200%, with
 * non-trivial phases and one labelled bar, over the builtin colours. */
static void digest(void)
{
    rmgui_fb_t fb = make_fb(520, 400);
    rmgui_rect_t all = {0, 0, fb.width, fb.height};
    int scale, mode, y = 4;
    for (scale = 100; scale <= 200; scale += 100) {
        for (mode = 0; mode < 3; ++mode) {
            rmgui_style_resolved_t rs = style_plain(scale, RMGUI_STYLE_STATE_NORMAL);
            rmgui_progress_t det = bar(100, 37 + 20 * (uint32_t)mode, RMGUI_PROGRESS_DETERMINATE,
                                       RMGUI_PROGRESS_HORIZONTAL);
            rmgui_progress_t ind = bar(100, 0, RMGUI_PROGRESS_INDETERMINATE,
                                       RMGUI_PROGRESS_HORIZONTAL);
            rmgui_progress_t vert = bar(100, 63, RMGUI_PROGRESS_DETERMINATE,
                                        RMGUI_PROGRESS_VERTICAL);
            rmgui_progress_t vind = bar(100, 0, RMGUI_PROGRESS_INDETERMINATE,
                                        RMGUI_PROGRESS_VERTICAL);
            int h = rs.preferred_thickness, w = rs.preferred_length;
            int x = 4;
            rs.fill_mode = mode;
            (void)rmgui_progress_step(&det, &rs, 250);
            (void)rmgui_progress_step(&ind, &rs, 430);
            (void)rmgui_progress_step(&vert, &rs, 250);
            (void)rmgui_progress_step(&vind, &rs, 790);
            rmgui_progress_paint(&fb, &g_font, &rs, (rmgui_rect_t){x, y, w, h}, all, &det,
                                 mode == 1 ? "37%" : NULL);
            rmgui_progress_paint(&fb, NULL, &rs, (rmgui_rect_t){x, y + h + 3, w, h}, all, &ind,
                                 NULL);
            rmgui_progress_paint(&fb, NULL, &rs, (rmgui_rect_t){x + w + 8, y, h, w / 2}, all,
                                 &vert, NULL);
            rmgui_progress_paint(&fb, NULL, &rs,
                                 (rmgui_rect_t){x + w + 8 + h + 6, y, h, w / 2}, all, &vind,
                                 NULL);
            y += 2 * h + 14;
        }
        y += 6;
    }
    printf("digest=%08x\n", (unsigned)fnv_bytes(UINT32_C(2166136261), fb.pixels, fb_bytes(&fb)));
    rmgui_fb_free(&fb);
}

static void test_framebuffer_clip(void)
{
    rmgui_style_resolved_t rs = style(100, RMGUI_PROGRESS_FILL_SEGMENTED);
    rmgui_fb_t fb = make_fb(16, 16);
    int orientation, x, y;
    rs.border_width = rs.padding_x = rs.padding_y = rs.radius = 0;
    rs.chunk_length = 1;
    rs.chunk_gap = 0;
    rs.chunk_cross_size = 16;
    for (orientation = RMGUI_PROGRESS_HORIZONTAL;
         orientation <= RMGUI_PROGRESS_VERTICAL; ++orientation) {
        rmgui_progress_t p = bar(1, 1, RMGUI_PROGRESS_DETERMINATE,
                                 (rmgui_progress_orientation_t)orientation);
        rmgui_rect_t huge = orientation == RMGUI_PROGRESS_HORIZONTAL
            ? (rmgui_rect_t){0, 0, INT_MAX, 16}
            : (rmgui_rect_t){0, 0, 16, INT_MAX};
        rmgui_fb_clear(&fb, SENTINEL);
        rmgui_progress_paint(&fb, NULL, &rs, huge, huge, &p, NULL);
        for (y = 0; y < fb.height; ++y)
            for (x = 0; x < fb.width; ++x)
                expect(same(pixel(&fb, x, y), FILL),
                       "huge segmented extent paints only framebuffer-visible pixels");
    }
    rmgui_fb_free(&fb);
}

int main(int argc, char **argv)
{
    int digest_only = argc == 3 && strcmp(argv[1], "--digest") == 0;
    int rc = 0;
    if (!digest_only && argc != 2) {
        fprintf(stderr, "usage: test-progress [--digest] FONT\n");
        return 2;
    }
    if (load_font(argv[argc - 1]) != 0) {
        unload_font();
        return 1;
    }
    if (digest_only) {
        digest();
        unload_font();
        return 0;
    }
    test_determinate();
    test_measure();
    test_segments();
    test_framebuffer_clip();
    test_segment_floor();
    test_segment_cross();
    test_indeterminate();
    test_indeterminate_segments();
    test_stale_phase();
    test_rounded();
    test_step();
    test_barbershop();
    test_reduced_motion();
    test_disabled();
    test_accessibility();
    test_refusals();
    test_text();
    test_skins();
    unload_font();
    if (failures != 0) {
        printf("progress: %d check(s) FAILED\n", failures);
        rc = 1;
    } else {
        puts("progress: ok");
    }
    return rc;
}
