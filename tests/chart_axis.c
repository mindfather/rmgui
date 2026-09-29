/*
 * The chart axis (chart_axis.h): 1/2/5 tick selection for values and
 * times, time labels, and the grid painter, through the installed headers
 * and the link contract only. Tick oracles enumerate the 1/2/5 steps in
 * order and count multiples by brute force on small ranges; the painter's
 * oracle rebuilds the expected grid pixel by pixel from the mapping rules
 * over a transparent ground and reads the painted colours back, the label
 * band read as "grid or text ink". Each check names the invariant it holds
 * and, in its comment, the wrong implementation that breaks it.
 *
 * usage: test-chart_axis FONT            run every check; exit 1 on failure
 *        test-chart_axis --digest FONT   print digest=<fnv-1a 32, 8 hex
 *                                        digits> of fixed axis scenes; the
 *                                        line must be equal on every target
 */
#include "rmgui/rmgui.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FB_W 200
#define FB_H 140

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

static rmgui_font_t g_font;
static unsigned char *g_font_bytes;
static rmgui_style_resolved_t g_rs;

static const rmgui_color_t GRID = {0, 0, 180, 255};
static const rmgui_color_t STRONG = {0, 160, 0, 255};
static const rmgui_color_t INK = {220, 0, 0, 255};
static const rmgui_color_t NONE = {0, 0, 0, 0};
static const rmgui_rect_t EVERYWHERE = {-(1 << 30), -(1 << 30), 2000000000, 2000000000};

/* The library never reads files: the test reads the font named on the
 * command line and hands the bytes to rmgui_font_init. */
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

static void alloc_fb(rmgui_fb_t *fb, int w, int h)
{
    if (rmgui_fb_alloc(fb, w, h) != 0) {
        printf("FAIL rmgui_fb_alloc %dx%d\n", w, h);
        exit(1);
    }
}

static rmgui_color_t pixel(const rmgui_fb_t *fb, int x, int y)
{
    const uint8_t *px = fb->pixels + ((size_t)y * fb->width + x) * 4;
    rmgui_color_t c = {px[0], px[1], px[2], px[3]};
    return c;
}

static int same_color(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static int64_t floor_div(int64_t a, int64_t d)
{
    int64_t q = a / d;
    return (a % d != 0 && a < 0) ? q - 1 : q;
}

/* --------------------------------------------------------- tick oracle */

/* The i-th step of the 1/2/5 sequence: 1, 2, 5, 10, 20, 50, ... */
static int64_t step_at(int i)
{
    static const int64_t mantissa[3] = {1, 2, 5};
    int64_t s = mantissa[i % 3];
    for (int k = 0; k < i / 3; ++k)
        s *= 10;
    return s;
}

/* Multiples of s in [lo, hi]: counted one by one on small ranges, else by
 * floor division. */
static int64_t multiples(int64_t lo, int64_t hi, int64_t s)
{
    int64_t count = 0;
    if (hi - lo <= 4000) {
        for (int64_t v = lo; v <= hi; ++v)
            count += v % s == 0;
        return count;
    }
    count = floor_div(hi, s) - (floor_div(lo - 1, s));
    return count;
}

/* The oracle's step: the first 1/2/5 step with at most max multiples. */
static int64_t oracle_step(int64_t lo, int64_t hi, int max)
{
    for (int i = 0; i < 40; ++i)
        if (multiples(lo, hi, step_at(i)) <= max)
            return step_at(i);
    return 0;
}

/* `got[0, n)` are the oracle's ticks for [lo, hi] as int64 (unwrapped). */
static int ticks_match(int64_t lo, int64_t hi, int max, const int64_t *got, size_t n,
                       size_t cap, char *detail, size_t detail_cap)
{
    int64_t s = oracle_step(lo, hi, max), want = multiples(lo, hi, s);
    int64_t first = floor_div(lo - 1, s) * s + s;
    if ((int64_t)n != (want < (int64_t)cap ? want : (int64_t)cap)) {
        snprintf(detail, detail_cap, "[%lld, %lld] max %d: %zu ticks, want %lld",
                 (long long)lo, (long long)hi, max, n, (long long)want);
        return 0;
    }
    for (size_t i = 0; i < n; ++i)
        if (got[i] != first + (int64_t)i * s) {
            snprintf(detail, detail_cap, "[%lld, %lld] max %d: tick %zu %lld, want %lld step %lld",
                     (long long)lo, (long long)hi, max, i, (long long)got[i],
                     (long long)(first + (int64_t)i * s), (long long)s);
            return 0;
        }
    return 1;
}

/* ------------------------------------------------------ tick checks */

/* ticks-oracle: over ranges in every decade up to 10^9, negative, across
 * zero and at the int32 ends, with max_ticks 1..12, the ticks are exactly
 * the multiples of the least 1/2/5 step with at most max_ticks of them.
 * Catches a 2.5 step (or any rounding of it), a step one decade too large,
 * the first tick rounded toward zero on negative ranges, the far end
 * excluded. */
static void check_ticks_oracle(void)
{
    char detail[160];
    rng = 0xC0FFEEu;
    for (int round = 0; round < 3000; ++round) {
        int32_t buf[16];
        int64_t got[16];
        int decade = round % 10;
        int64_t width = 1 + (int64_t)(next() % 9 + 1) * step_at(decade * 3) / 3;
        int64_t lo = (int64_t)next() - 2147483648;
        int shift = (int)(next() % 31);
        int max = 1 + (int)(next() % 12);
        if (round % 3 != 0)
            lo = floor_div(lo, (int64_t)1 << shift);
        if (round % 7 == 0)
            lo = -width / 2;
        if (lo + width > INT32_MAX)
            lo = INT32_MAX - width;
        if (round == 1) {
            lo = INT32_MIN;
            width = (int64_t)UINT32_MAX;
        }
        size_t n = rmgui_chart_ticks((int32_t)lo, (int32_t)(lo + width), max, buf, 16);
        for (size_t i = 0; i < n; ++i)
            got[i] = buf[i];
        if (!ticks_match(lo, lo + width, max, got, n, 16, detail, sizeof detail)) {
            expect(0, "ticks-oracle", detail);
            return;
        }
        expect(n <= (size_t)max, "ticks-max", detail);
    }
}

/* ticks-vectors: known answers across decades and signs. Catches the
 * whole family of wrong steps with readable failures. */
static void check_ticks_vectors(void)
{
    static const struct {
        int32_t v0, v1;
        int max;
        size_t n;
        int32_t t[8];
    } cases[] = {
        {0, 100, 5, 3, {0, 50, 100}},
        {0, 100, 6, 6, {0, 20, 40, 60, 80, 100}},
        {-7, 13, 5, 4, {-5, 0, 5, 10}},
        {-7, 13, 3, 2, {0, 10}},
        {1, 9, 1, 1, {5}},
        {6, 8, 1, 0, {0}},
        {-1000000, -999000, 4, 3, {-1000000, -999500, -999000}},
        {-240, -10, 5, 4, {-200, -150, -100, -50}},
        {-240, -10, 3, 2, {-200, -100}},
        {INT32_MIN, INT32_MAX, 5, 5, {-2000000000, -1000000000, 0, 1000000000, 2000000000}},
        {17, 23, 12, 7, {17, 18, 19, 20, 21, 22, 23}},
    };
    char detail[96];
    for (size_t k = 0; k < sizeof cases / sizeof cases[0]; ++k) {
        int32_t out[8];
        size_t n = rmgui_chart_ticks(cases[k].v0, cases[k].v1, cases[k].max, out, 8);
        int ok = n == cases[k].n;
        for (size_t i = 0; ok && i < n; ++i)
            ok = out[i] == cases[k].t[i];
        snprintf(detail, sizeof detail, "[%ld, %ld] max %d", (long)cases[k].v0,
                 (long)cases[k].v1, cases[k].max);
        expect(ok, "ticks-vectors", detail);
    }
    {
        int32_t out[2] = {7, 7}, spare[3] = {9, 9, 9};
        expect(rmgui_chart_ticks(0, 100, 6, out, 2) == 2 && out[0] == 0 && out[1] == 20,
               "ticks-cap", "cap 2 writes the first two");
        expect(rmgui_chart_ticks(0, 100, 6, NULL, 2) == 0 &&
                   rmgui_chart_ticks(0, 100, 6, spare, 0) == 0 &&
                   rmgui_chart_ticks(0, 100, 0, spare, 3) == 0 &&
                   rmgui_chart_ticks(5, 5, 6, spare, 3) == 0 &&
                   rmgui_chart_ticks(6, 5, 6, spare, 3) == 0 && spare[0] == 9,
               "ticks-refusal", "NULL, cap 0, max 0, empty or inverted range");
    }
}

/* time-ticks: the same rule over [t0, t0 + (t1 - t0)] counted without
 * wrapping, written mod 2^32, for windows anywhere including across the
 * wrap; a window of 0 or more than INT32_MAX ms is refused. Catches the
 * window measured with signed 64-bit subtraction (a wrapped window
 * refused or empty), ticks aligned to the wrapped values. */
static void check_time_ticks(void)
{
    char detail[160];
    uint32_t out[16];
    rng = 0xFACADEu;
    for (int round = 0; round < 2000; ++round) {
        int64_t got[16];
        uint32_t t0 = round % 4 == 0 ? UINT32_MAX - next() % 100000u : next();
        uint32_t span = 1u + next() % (round % 2 ? 100000u : 0x7FFFFFFFu);
        int max = 1 + (int)(next() % 12);
        size_t n = rmgui_chart_time_ticks(t0, t0 + span, max, out, 16);
        for (size_t i = 0; i < n; ++i)
            got[i] = (int64_t)t0 + (uint32_t)(out[i] - t0);
        if (!ticks_match(t0, (int64_t)t0 + span, max, got, n, 16, detail, sizeof detail)) {
            expect(0, "time-ticks-oracle", detail);
            return;
        }
    }
    expect(rmgui_chart_time_ticks(UINT32_MAX - 4999u, 5000u, 3, out, 16) == 2 &&
               out[0] == 4294965000u && out[1] == 2704u,
           "time-ticks-wrap", "step 5000 across the wrap: 4294965000, 2704");
    expect(rmgui_chart_time_ticks(0, 60000u, 7, out, 16) == 7 && out[0] == 0 &&
               out[6] == 60000u,
           "time-ticks-minute", "a minute at max 7 steps by 10 s");
    out[0] = 5;
    expect(rmgui_chart_time_ticks(10, 10, 5, out, 16) == 0 &&
               rmgui_chart_time_ticks(0, 0x80000000u, 5, out, 16) == 0 &&
               rmgui_chart_time_ticks(0, 100, 5, NULL, 16) == 0 &&
               rmgui_chart_time_ticks(0, 100, 0, out, 16) == 0 && out[0] == 5,
           "time-ticks-refusal", "empty, over-long, NULL or max 0");
}

/* time-label: m:ss below an hour, h:mm:ss from an hour, floored seconds,
 * snprintf-shaped truncation. Catches rounding instead of flooring, the
 * hour switch one second late, minutes not reduced mod 60 past an hour. */
static void check_time_label(void)
{
    static const struct {
        uint32_t t;
        const char *text;
    } cases[] = {
        {0, "0:00"}, {999, "0:00"}, {1000, "0:01"}, {59999, "0:59"},
        {60000, "1:00"}, {3599999, "59:59"}, {3600000, "1:00:00"},
        {3661000, "1:01:01"}, {36000000, "10:00:00"}, {UINT32_MAX, "1193:02:47"},
    };
    char out[16];
    for (size_t k = 0; k < sizeof cases / sizeof cases[0]; ++k) {
        size_t n = rmgui_chart_time_label(cases[k].t, out, sizeof out);
        expect(n == strlen(cases[k].text) && strcmp(out, cases[k].text) == 0, "time-label",
               cases[k].text);
    }
    memset(out, 'x', sizeof out);
    expect(rmgui_chart_time_label(3600000, out, 3) == 7 && strcmp(out, "1:") == 0,
           "time-label-truncate", "cap 3 keeps \"1:\" and returns 7");
    expect(rmgui_chart_time_label(1, out, 0) == 0 && out[0] == '1' &&
               rmgui_chart_time_label(1, NULL, 8) == 0,
           "time-label-refusal", "cap 0 or NULL");
}

/* ------------------------------------------------------ paint oracle */

typedef struct {
    rmgui_rect_t rect;
    rmgui_chart_view_t view;
    int font_px;
} scene_t;

static int clampi(int64_t v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : (int)v;
}

/* The contract's grid for `sc` over a transparent ground, labels aside:
 * rows then columns, positions floored and moved off the far edge. */
static void oracle_grid(const scene_t *sc, rmgui_color_t *want, int32_t *vt, size_t *vn,
                        uint32_t *tt, size_t *tn)
{
    const rmgui_rect_t r = sc->rect;
    const rmgui_chart_view_t *v = &sc->view;
    int line_height = rmgui_font_line_height(sc->font_px);
    int64_t span = (uint32_t)(v->t1 - v->t0);
    for (int i = 0; i < FB_W * FB_H; ++i)
        want[i] = NONE;
    *vn = rmgui_chart_ticks(v->v0, v->v1, clampi(r.h / (2 * line_height), 1, 16), vt, 16);
    *tn = rmgui_chart_time_ticks(v->t0, v->t1, clampi(r.w / (6 * sc->font_px), 1, 16), tt, 16);
    for (size_t i = 0; i < *vn; ++i) {
        int64_t y = r.y + ((int64_t)v->v1 - vt[i]) * r.h / ((int64_t)v->v1 - v->v0);
        if (y >= r.y + r.h)
            y = r.y + r.h - 1;
        for (int x = r.x; x < r.x + r.w; ++x)
            if (x >= 0 && x < FB_W && y >= 0 && y < FB_H)
                want[y * FB_W + x] = vt[i] == 0 ? STRONG : GRID;
    }
    for (size_t i = 0; i < *tn; ++i) {
        int64_t x = r.x + (int64_t)(uint32_t)(tt[i] - v->t0) * r.w / span;
        if (x >= r.x + r.w)
            x = r.x + r.w - 1;
        for (int y = r.y; y < r.y + r.h; ++y)
            if (x >= 0 && x < FB_W && y >= 0 && y < FB_H)
                want[y * FB_W + x] = GRID;
    }
}

static void paint(rmgui_fb_t *fb, const scene_t *sc, rmgui_rect_t clip)
{
    rmgui_chart_axis_paint(fb, sc->rect, clip, &sc->view, &g_rs, &g_font, sc->font_px);
}

static rmgui_color_t g_want[FB_W * FB_H];

/* Compares one painted scene with the oracle; 1 when it matches. Outside
 * the label band every pixel is the oracle's; inside it every pixel is the
 * oracle's or carries text ink (red); every label with room to show has
 * ink in the band right of its tick column. */
static int matches_oracle(const rmgui_fb_t *fb, const scene_t *sc, char *detail,
                          size_t detail_cap)
{
    int32_t vt[16];
    uint32_t tt[16];
    size_t vn, tn;
    const rmgui_rect_t r = sc->rect;
    int band = r.y + r.h - rmgui_font_line_height(sc->font_px);
    oracle_grid(sc, g_want, vt, &vn, tt, &tn);
    for (int y = 0; y < FB_H; ++y)
        for (int x = 0; x < FB_W; ++x) {
            rmgui_color_t got = pixel(fb, x, y), want = g_want[y * FB_W + x];
            int in_band = y >= band && y < r.y + r.h && x >= r.x && x < r.x + r.w;
            if (same_color(got, want) || (in_band && got.r != 0))
                continue;
            snprintf(detail, detail_cap, "pixel (%d, %d) = %u,%u,%u,%u want %u,%u,%u,%u%s", x,
                     y, got.r, got.g, got.b, got.a, want.r, want.g, want.b, want.a,
                     in_band ? " or ink" : "");
            return 0;
        }
    for (size_t i = 0; i < tn; ++i) {
        char label[16];
        size_t length = rmgui_chart_time_label(tt[i], label, sizeof label);
        int x0 = r.x + (int)((int64_t)(uint32_t)(tt[i] - sc->view.t0) * r.w /
                             (uint32_t)(sc->view.t1 - sc->view.t0));
        int x1 = x0 + 2 + rmgui_font_measure(&g_font, label, length, sc->font_px);
        int inked = 0;
        if (x0 >= r.x + r.w - 1 || x1 > r.x + r.w || band < r.y || x0 + 2 < 0 ||
            x1 > FB_W || band < 0 || r.y + r.h > FB_H)
            continue;
        for (int y = band; y < r.y + r.h && !inked; ++y)
            for (int x = x0 + 2; x < x1 && !inked; ++x)
                inked = pixel(fb, x, y).r != 0;
        if (!inked) {
            snprintf(detail, detail_cap, "label %s at x %d has no ink", label, x0 + 2);
            return 0;
        }
    }
    return 1;
}

static scene_t random_scene(void)
{
    static const int sizes[3] = {9, 12, 16};
    scene_t sc;
    uint32_t vrange = next() % 2 ? 1000u : 2000000000u;
    uint32_t vspan = 1u + next() % vrange, trange;
    sc.font_px = sizes[next() % 3];
    sc.rect.w = 20 + (int)(next() % 170);
    sc.rect.h = 20 + (int)(next() % 120);
    sc.rect.x = (int)(next() % (FB_W - 10)) - 10;
    sc.rect.y = (int)(next() % (FB_H - 10)) - 10;
    sc.view.v0 = (int32_t)((int64_t)(next() % 2000000001u) - 1000000000);
    if (next() % 3 == 0)
        sc.view.v0 = -(int32_t)(vspan / 2);
    sc.view.v1 = (int32_t)((int64_t)sc.view.v0 + vspan > INT32_MAX ? INT32_MAX
                                                                    : sc.view.v0 + (int64_t)vspan);
    sc.view.t0 = next() % 4 == 0 ? UINT32_MAX - next() % 200000u : next() % 10000000u;
    trange = next() % 2 ? 300000u : 20000000u;
    sc.view.t1 = sc.view.t0 + 1u + next() % trange;
    return sc;
}

/* axis-oracle: random rects (across the fb edges), views (negative, across
 * zero, across the time wrap) and font sizes paint exactly the contract's
 * grid rows (grid_strong at 0) and columns, and text ink only in the label
 * band, where every label that fits shows ink. Catches y not inverted,
 * rounding instead of flooring, the far edge row or column lost, the zero
 * line in the plain grid colour, labels on the top edge. */
static void check_paint_oracle(void)
{
    rmgui_fb_t fb = {0};
    char detail[160];
    alloc_fb(&fb, FB_W, FB_H);
    rng = 0x51DE5u;
    for (int round = 0; round < 300; ++round) {
        scene_t sc = random_scene();
        rmgui_fb_clear(&fb, NONE);
        paint(&fb, &sc, EVERYWHERE);
        if (!matches_oracle(&fb, &sc, detail, sizeof detail)) {
            char what[64];
            snprintf(what, sizeof what, "axis-oracle round %d", round);
            expect(0, what, detail);
            break;
        }
    }
    rmgui_fb_free(&fb);
}

/* axis-far-edge: a value tick at v0 paints the rect's last row and a time
 * tick at t1 its last column (the mapping lands one past the rect). Catches
 * the far-edge clamp dropped, so the tick paints outside the rect and is
 * clipped away. */
static void check_far_edge(void)
{
    rmgui_fb_t fb = {0};
    scene_t sc = {{10, 10, 150, 100}, {0, 100, 0, 100000}, 12};
    alloc_fb(&fb, FB_W, FB_H);
    rmgui_fb_clear(&fb, NONE);
    paint(&fb, &sc, EVERYWHERE);
    expect(same_color(pixel(&fb, 11, 109), STRONG), "axis-far-edge-row",
           "value 0 = v0 on the last row, in grid_strong");
    expect(same_color(pixel(&fb, 159, 50), GRID), "axis-far-edge-column",
           "t1 on the last column");
    expect(same_color(pixel(&fb, 50, 110), NONE) && same_color(pixel(&fb, 160, 50), NONE),
           "axis-far-edge-outside", "nothing past the rect");
    rmgui_fb_free(&fb);
}

/* axis-clip: with a clip, pixels inside clip and rect equal the unclipped
 * paint and every other pixel keeps the ground, for clips inside, across
 * and outside the rect. Catches a label or grid line painted past the
 * clip, the clip applied to rows but not labels. */
static void check_clip(void)
{
    rmgui_fb_t whole = {0}, cut = {0};
    alloc_fb(&whole, FB_W, FB_H);
    alloc_fb(&cut, FB_W, FB_H);
    rng = 0xC11Du;
    for (int round = 0; round < 100; ++round) {
        scene_t sc = random_scene();
        rmgui_rect_t clip = {(int)(next() % FB_W) - 20, (int)(next() % FB_H) - 20,
                             (int)(next() % 150), (int)(next() % 110)};
        rmgui_rect_t inside = rmgui_rect_intersect(sc.rect, clip);
        int ok = 1;
        rmgui_fb_clear(&whole, NONE);
        rmgui_fb_clear(&cut, NONE);
        paint(&whole, &sc, EVERYWHERE);
        paint(&cut, &sc, clip);
        for (int y = 0; y < FB_H && ok; ++y)
            for (int x = 0; x < FB_W && ok; ++x) {
                int in = x >= inside.x && x < inside.x + inside.w && y >= inside.y &&
                         y < inside.y + inside.h;
                ok = same_color(pixel(&cut, x, y), in ? pixel(&whole, x, y) : NONE);
            }
        if (!ok) {
            expect(0, "axis-clip", "a clipped paint differs from the unclipped one");
            break;
        }
    }
    rmgui_fb_free(&whole);
    rmgui_fb_free(&cut);
}

/* axis-refusal: NULL fb, view, style or font, font_px 0, v0 >= v1, t1 not
 * after t0 (equal, or more than INT32_MAX ms on), an empty rect or clip
 * paint nothing and do not crash. */
static void check_refusal(void)
{
    rmgui_fb_t fb = {0};
    rmgui_rect_t r = {10, 10, 150, 100};
    rmgui_chart_view_t good = {0, 100, 0, 60000};
    rmgui_chart_view_t bad[4] = {
        {5, 5, 0, 60000}, {6, 5, 0, 60000}, {0, 100, 7, 7}, {0, 100, 0, 0x80000000u}};
    int untouched = 1;
    alloc_fb(&fb, FB_W, FB_H);
    rmgui_fb_clear(&fb, NONE);
    rmgui_chart_axis_paint(NULL, r, EVERYWHERE, &good, &g_rs, &g_font, 12);
    rmgui_chart_axis_paint(&fb, r, EVERYWHERE, NULL, &g_rs, &g_font, 12);
    rmgui_chart_axis_paint(&fb, r, EVERYWHERE, &good, NULL, &g_font, 12);
    rmgui_chart_axis_paint(&fb, r, EVERYWHERE, &good, &g_rs, NULL, 12);
    rmgui_chart_axis_paint(&fb, r, EVERYWHERE, &good, &g_rs, &g_font, 0);
    for (int k = 0; k < 4; ++k)
        rmgui_chart_axis_paint(&fb, r, EVERYWHERE, &bad[k], &g_rs, &g_font, 12);
    rmgui_chart_axis_paint(&fb, (rmgui_rect_t){10, 10, 0, 100}, EVERYWHERE, &good, &g_rs,
                           &g_font, 12);
    rmgui_chart_axis_paint(&fb, (rmgui_rect_t){10, 10, 150, -3}, EVERYWHERE, &good, &g_rs,
                           &g_font, 12);
    rmgui_chart_axis_paint(&fb, r, (rmgui_rect_t){0, 0, 5, 5}, &good, &g_rs, &g_font, 12);
    for (int y = 0; y < FB_H; ++y)
        for (int x = 0; x < FB_W; ++x)
            untouched &= same_color(pixel(&fb, x, y), NONE);
    expect(untouched, "axis-refusal", "a refused paint wrote pixels");
    rmgui_chart_axis_paint(&fb, (rmgui_rect_t){INT32_MAX - 40, INT32_MAX - 40, 1000, 1000},
                           EVERYWHERE, &good, &g_rs, &g_font, 12);
    rmgui_chart_axis_paint(&fb, (rmgui_rect_t){-5, -5, INT32_MAX, INT32_MAX}, EVERYWHERE,
                           &(rmgui_chart_view_t){INT32_MIN, INT32_MAX, 0, 0x7FFFFFFFu},
                           &g_rs, &g_font, 12);
    rmgui_fb_free(&fb);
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

/* Random scenes painted over one another, one in three clipped, with every
 * tick list and label hashed too. */
static void print_digest(void)
{
    rmgui_fb_t fb = {0};
    alloc_fb(&fb, FB_W, FB_H);
    rmgui_fb_clear(&fb, NONE);
    rng = 0x9E3779B9u;
    for (int round = 0; round < 48; ++round) {
        scene_t sc = random_scene();
        int32_t vt[16];
        uint32_t tt[16];
        char label[16];
        size_t n = rmgui_chart_ticks(sc.view.v0, sc.view.v1, 1 + round % 12, vt, 16);
        for (size_t i = 0; i < n; ++i) {
            fnv ^= (uint32_t)vt[i];
            fnv *= 16777619u;
        }
        n = rmgui_chart_time_ticks(sc.view.t0, sc.view.t1, 1 + round % 12, tt, 16);
        for (size_t i = 0; i < n; ++i) {
            size_t len = rmgui_chart_time_label(tt[i], label, sizeof label);
            for (size_t k = 0; k < len; ++k) {
                fnv ^= (uint8_t)label[k];
                fnv *= 16777619u;
            }
        }
        paint(&fb, &sc, round % 3 ? EVERYWHERE : (rmgui_rect_t){30, 20, 120, 90});
    }
    hash_fb(&fb);
    rmgui_fb_free(&fb);
    printf("digest=%08lx\n", (unsigned long)fnv);
}

static int setup(const char *font_path)
{
    size_t length = 0;
    g_font_bytes = load_file(font_path, &length);
    if (g_font_bytes == NULL || rmgui_font_init(&g_font, g_font_bytes, length) != 0) {
        printf("FAIL font %s: not readable, or refused by rmgui_font_init\n", font_path);
        return -1;
    }
    memset(&g_rs, 0, sizeof g_rs);
    g_rs.grid = GRID;
    g_rs.grid_strong = STRONG;
    g_rs.text = INK;
    return 0;
}

static void teardown(void)
{
    rmgui_font_fini(&g_font);
    free(g_font_bytes);
}

int main(int argc, char **argv)
{
    int digest = argc == 3 && strcmp(argv[1], "--digest") == 0;
    fnv = 2166136261u;
    if (!digest && argc != 2) {
        fprintf(stderr, "usage: test-chart_axis [--digest] FONT\n");
        return 2;
    }
    if (setup(argv[argc - 1]) != 0) {
        teardown();
        return 1;
    }
    if (digest) {
        print_digest();
        teardown();
        return 0;
    }
    check_ticks_oracle();
    check_ticks_vectors();
    check_time_ticks();
    check_time_label();
    check_paint_oracle();
    check_far_edge();
    check_clip();
    check_refusal();
    teardown();
    if (failures != 0) {
        printf("chart_axis: %d FAILED\n", failures);
        return 1;
    }
    printf("chart_axis: PASS\n");
    return 0;
}
