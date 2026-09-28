/*
 * The anti-aliased shapes of draw.h (rmgui_draw_aa_*), through the installed
 * headers and the link contract only. The oracle rasterizes each shape's
 * contract directly: every pixel's 16 x 16 samples tested against the
 * shape's inside predicate at 1/256 px, a ROUND line's sample rows hulled,
 * so the painted bytes must equal it exactly. Each check names the
 * invariant it holds and, in its comment, the wrong implementation that
 * breaks it.
 *
 * usage: test-draw_aa            run every check; exit 1 on any failure
 *        test-draw_aa --digest   print digest=<fnv-1a 32, 8 hex digits> of a
 *                                fixed scene of every shape in both modes;
 *                                the line must be equal on every target
 */
#include "rmgui/rmgui.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ONE 65536
#define SUB 16
#define FB_W 48
#define FB_H 40
#define MAX_POINTS 8

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

static const rmgui_rect_t EVERYWHERE = {-(1 << 30), -(1 << 30), 2000000000, 2000000000};
static const rmgui_color_t RED = {220, 40, 30, 255};
static const rmgui_color_t GLASS = {40, 180, 240, 150};

/* ---------------------------------------------------------- utilities */

static uint32_t rng = 0x2545F491u;

static uint32_t next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

/* A uniform Q16 value in [lo_px, hi_px). */
static int32_t q16_in(int lo_px, int hi_px)
{
    uint32_t span = (uint32_t)(hi_px - lo_px) * ONE;
    return lo_px * ONE + (int32_t)(next() % span);
}

static int64_t floor_div(int64_t a, int64_t d)
{
    int64_t q = a / d;
    return (a % d != 0 && a < 0) ? q - 1 : q;
}

static int64_t q8(int32_t v)
{
    return floor_div((int64_t)v + 128, 256);
}

static rmgui_draw_point_t pt(int32_t x, int32_t y)
{
    rmgui_draw_point_t p = {x, y};
    return p;
}

static void alloc_fb(rmgui_fb_t *fb, int w, int h)
{
    if (rmgui_fb_alloc(fb, w, h) != 0) {
        printf("FAIL rmgui_fb_alloc %dx%d\n", w, h);
        exit(1);
    }
}

/* Every channel varies, alpha included (0 and 255 among them). */
static void pattern(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            uint8_t *px = fb->pixels + ((size_t)y * fb->width + x) * 4;
            px[0] = (uint8_t)(x * 37 + y * 11);
            px[1] = (uint8_t)(x * 5 + y * 29);
            px[2] = (uint8_t)((x * 13) ^ (y * 7));
            px[3] = (uint8_t)(((x + y) % 5 == 0) ? 255 : (x * 3 + y * 17) * 7);
        }
}

static void fill(rmgui_fb_t *fb, rmgui_color_t c)
{
    rmgui_fb_clear(fb, c);
}

static size_t fb_bytes(const rmgui_fb_t *fb)
{
    return (size_t)fb->width * (size_t)fb->height * 4;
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

static unsigned add_channel(unsigned d, unsigned a, unsigned s)
{
    unsigned v = d + (2 * a * s + 255) / 510;
    return v > 255 ? 255 : v;
}

/* draw.h: coverage c paints alpha (a * c + 128) / 256 in `mode`. */
static rmgui_color_t painted(rmgui_color_t under, rmgui_color_t color, int c,
                             rmgui_draw_mode_t mode)
{
    unsigned a = (color.a * (unsigned)c + 128) / 256;
    if (a == 0)
        return under;
    if (mode == RMGUI_DRAW_MODE_OVER) {
        rmgui_color_t top = color;
        top.a = (uint8_t)a;
        return rmgui_draw_blend(under, top);
    }
    rmgui_color_t out = {(uint8_t)add_channel(under.r, a, color.r),
                         (uint8_t)add_channel(under.g, a, color.g),
                         (uint8_t)add_channel(under.b, a, color.b),
                         (uint8_t)(under.a + a > 255 ? 255 : under.a + a)};
    return out;
}

/* ------------------------------------------------------------- shapes */

typedef enum { KIND_DISC, KIND_RING, KIND_POLYGON, KIND_LINE } kind_t;

/* One call's arguments: a disc (a, r0), a ring (a, r0 outer, r1 inner), a
 * polygon (points, count) or a line (a to b, r0 wide, cap). */
typedef struct {
    kind_t kind;
    rmgui_draw_point_t a, b;
    int32_t r0, r1;
    rmgui_draw_cap_t cap;
    rmgui_draw_point_t points[MAX_POINTS];
    int count;
} shape_t;

static void draw(rmgui_fb_t *fb, rmgui_rect_t clip, const shape_t *s,
                 rmgui_color_t color, rmgui_draw_mode_t mode)
{
    switch (s->kind) {
    case KIND_DISC:
        rmgui_draw_aa_disc(fb, clip, s->a, s->r0, color, mode);
        break;
    case KIND_RING:
        rmgui_draw_aa_ring(fb, clip, s->a, s->r0, s->r1, color, mode);
        break;
    case KIND_POLYGON:
        rmgui_draw_aa_polygon(fb, clip, s->points, s->count, color, mode);
        break;
    case KIND_LINE:
        rmgui_draw_aa_line(fb, clip, s->a, s->b, s->r0, s->cap, color, mode);
        break;
    }
}

static void describe(const shape_t *s, char *out, size_t cap)
{
    int n = snprintf(out, cap, "kind %d a=(%ld,%ld) b=(%ld,%ld) r0=%ld r1=%ld cap %d count %d",
                     (int)s->kind, (long)s->a.x_q16, (long)s->a.y_q16, (long)s->b.x_q16,
                     (long)s->b.y_q16, (long)s->r0, (long)s->r1, (int)s->cap, s->count);
    for (int i = 0; i < s->count && n > 0 && (size_t)n < cap; ++i)
        n += snprintf(out + n, cap - (size_t)n, " (%ld,%ld)", (long)s->points[i].x_q16,
                      (long)s->points[i].y_q16);
}

/* ------------------------------------------------------------- oracle */

/* A polygon at 1/256 px and the orientation of its first non-zero turn. */
typedef struct {
    int64_t v[MAX_POINTS][2];
    int n, orient;
} qpoly_t;

static void qpoly_orient(qpoly_t *p)
{
    p->orient = 0;
    for (int i = 0; i < p->n && p->n >= 3; ++i) {
        const int64_t *a = p->v[i], *b = p->v[(i + 1) % p->n], *c = p->v[(i + 2) % p->n];
        int64_t turn = (b[0] - a[0]) * (c[1] - b[1]) - (b[1] - a[1]) * (c[0] - b[0]);
        if (turn != 0) {
            p->orient = turn > 0 ? 1 : -1;
            return;
        }
    }
}

static int in_poly(const qpoly_t *p, int64_t sx, int64_t sy)
{
    for (int i = 0; i < p->n; ++i) {
        const int64_t *a = p->v[i], *b = p->v[(i + 1) % p->n];
        if (a[0] == b[0] && a[1] == b[1])
            continue;
        int64_t cross = (b[0] - a[0]) * (sy - a[1]) - (b[1] - a[1]) * (sx - a[0]);
        if (p->orient * cross <= 0)
            return 0;
    }
    return p->orient != 0;
}

static int in_disc(int64_t cx, int64_t cy, int64_t r, int64_t sx, int64_t sy)
{
    int64_t dx = sx - cx, dy = sy - cy;
    return r > 0 && dx * dx + dy * dy < r * r;
}

/* A shape's contract geometry at 1/256 px. */
typedef enum { GEOM_EMPTY, GEOM_RING, GEOM_POLY, GEOM_HULL } geom_kind_t;

typedef struct {
    geom_kind_t kind;
    int64_t cx, cy, outer, inner; /* GEOM_RING */
    qpoly_t poly;                 /* GEOM_POLY, GEOM_HULL */
    int64_t ends[2][2], radius;   /* GEOM_HULL */
    int64_t left, top, right, bottom;
} geom_t;

static int64_t round_away(double v)
{
    return (int64_t)llround(v);
}

/* A line's corners from +- n, n rounded per component, halves away. */
static void line_corners(const shape_t *s, int64_t h, int64_t c[4][2])
{
    int64_t fx = q8(s->a.x_q16), fy = q8(s->a.y_q16);
    int64_t tx = q8(s->b.x_q16), ty = q8(s->b.y_q16);
    double dx = (double)(tx - fx), dy = (double)(ty - fy);
    double len = sqrt(dx * dx + dy * dy);
    int64_t nx = round_away(-dy * (double)h / len), ny = round_away(dx * (double)h / len);
    int64_t v[4][2] = {{fx + nx, fy + ny}, {tx + nx, ty + ny}, {tx - nx, ty - ny}, {fx - nx, fy - ny}};
    memcpy(c, v, sizeof v);
}

static void bound(geom_t *g, int64_t x, int64_t y)
{
    g->left = x < g->left ? x : g->left;
    g->right = x > g->right ? x : g->right;
    g->top = y < g->top ? y : g->top;
    g->bottom = y > g->bottom ? y : g->bottom;
}

static void geom_ring(geom_t *g, int64_t cx, int64_t cy, int64_t outer, int64_t inner)
{
    g->kind = GEOM_RING;
    g->cx = cx;
    g->cy = cy;
    g->outer = outer;
    g->inner = inner > 0 ? inner : 0;
    bound(g, cx - outer, cy - outer);
    bound(g, cx + outer, cy + outer);
}

static void geom_from(const shape_t *s, geom_t *g)
{
    memset(g, 0, sizeof *g);
    g->left = g->top = INT64_MAX;
    g->right = g->bottom = INT64_MIN;
    g->kind = GEOM_EMPTY;
    switch (s->kind) {
    case KIND_DISC:
    case KIND_RING: {
        int64_t outer = q8(s->r0), inner = s->kind == KIND_RING ? q8(s->r1) : 0;
        if (outer > 0 && inner < outer)
            geom_ring(g, q8(s->a.x_q16), q8(s->a.y_q16), outer, inner);
        return;
    }
    case KIND_POLYGON:
        if (s->count < 3)
            return;
        g->poly.n = s->count;
        for (int i = 0; i < s->count; ++i) {
            g->poly.v[i][0] = q8(s->points[i].x_q16);
            g->poly.v[i][1] = q8(s->points[i].y_q16);
            bound(g, g->poly.v[i][0], g->poly.v[i][1]);
        }
        qpoly_orient(&g->poly);
        g->kind = g->poly.orient != 0 ? GEOM_POLY : GEOM_EMPTY;
        return;
    case KIND_LINE: {
        int64_t h = s->r0 > 0 ? ((int64_t)s->r0 + 256) / 512 : 0;
        int64_t fx = q8(s->a.x_q16), fy = q8(s->a.y_q16);
        int64_t tx = q8(s->b.x_q16), ty = q8(s->b.y_q16);
        if (h == 0)
            return;
        if (fx == tx && fy == ty) {
            if (s->cap == RMGUI_DRAW_CAP_ROUND)
                geom_ring(g, fx, fy, h, 0);
            return;
        }
        g->poly.n = 4;
        line_corners(s, h, g->poly.v);
        for (int i = 0; i < 4; ++i)
            bound(g, g->poly.v[i][0], g->poly.v[i][1]);
        qpoly_orient(&g->poly);
        g->kind = GEOM_POLY;
        if (s->cap == RMGUI_DRAW_CAP_ROUND) {
            int64_t ends[2][2] = {{fx, fy}, {tx, ty}};
            memcpy(g->ends, ends, sizeof ends);
            g->radius = h;
            g->kind = GEOM_HULL;
            for (int i = 0; i < 2; ++i) {
                bound(g, ends[i][0] - h, ends[i][1] - h);
                bound(g, ends[i][0] + h, ends[i][1] + h);
            }
        }
        return;
    }
    }
}

static int inside(const geom_t *g, int64_t sx, int64_t sy)
{
    switch (g->kind) {
    case GEOM_RING:
        return in_disc(g->cx, g->cy, g->outer, sx, sy) &&
               !in_disc(g->cx, g->cy, g->inner, sx, sy);
    case GEOM_POLY:
        return in_poly(&g->poly, sx, sy);
    case GEOM_HULL:
        return in_poly(&g->poly, sx, sy) ||
               in_disc(g->ends[0][0], g->ends[0][1], g->radius, sx, sy) ||
               in_disc(g->ends[1][0], g->ends[1][1], g->radius, sx, sy);
    case GEOM_EMPTY:
    default:
        return 0;
    }
}

/* cov[y * w + x]: the count of samples of pixel (x, y) the contract puts
 * inside `s`. A hull's sample row is scanned whole before the fb crops it. */
static void oracle_map(const shape_t *s, int w, int h, int *cov)
{
    geom_t g;
    geom_from(s, &g);
    memset(cov, 0, sizeof *cov * (size_t)w * (size_t)h);
    if (g.kind == GEOM_EMPTY)
        return;
    int64_t k_first = floor_div(g.left, SUB) - 1, k_last = floor_div(g.right, SUB) + 1;
    for (int y = 0; y < h; ++y)
        for (int j = 0; j < SUB; ++j) {
            int64_t sy = (int64_t)y * 256 + j * 16 + 8;
            if (sy <= g.top || sy >= g.bottom)
                continue;
            int64_t lo = k_first > 0 ? k_first : 0;
            int64_t hi = k_last < (int64_t)w * SUB ? k_last : (int64_t)w * SUB;
            if (g.kind == GEOM_HULL) {
                int64_t first = INT64_MAX, last = INT64_MIN;
                for (int64_t k = k_first; k <= k_last; ++k)
                    if (inside(&g, k * 16 + 8, sy)) {
                        first = k < first ? k : first;
                        last = k;
                    }
                lo = first > lo ? first : lo;
                hi = last + 1 < hi ? last + 1 : hi;
                for (int64_t k = lo; k < hi; ++k)
                    ++cov[y * w + (int)(k / SUB)];
                continue;
            }
            for (int64_t k = lo; k < hi; ++k)
                if (inside(&g, k * 16 + 8, sy))
                    ++cov[y * w + (int)(k / SUB)];
        }
}

static int cov_map[256 * 256];

/* `got` equals `before` painted with the oracle's coverage of `s`. */
static int matches_oracle(const char *what, const shape_t *s, const rmgui_fb_t *got,
                          const rmgui_fb_t *before, rmgui_color_t color,
                          rmgui_draw_mode_t mode)
{
    oracle_map(s, got->width, got->height, cov_map);
    for (int y = 0; y < got->height; ++y)
        for (int x = 0; x < got->width; ++x) {
            int c = cov_map[y * got->width + x];
            rmgui_color_t want = painted(pixel(before, x, y), color, c, mode);
            rmgui_color_t have = pixel(got, x, y);
            if (!same_color(want, have)) {
                char detail[512], shape[400];
                describe(s, shape, sizeof shape);
                snprintf(detail, sizeof detail,
                         "%s; pixel %d,%d coverage %d: got %u,%u,%u,%u want %u,%u,%u,%u", shape,
                         x, y, c, have.r, have.g, have.b, have.a, want.r, want.g, want.b,
                         want.a);
                expect(0, what, detail);
                return 0;
            }
        }
    return 1;
}

/* Draws `s` over the pattern and compares with the oracle. */
static int check_shape(const char *what, const shape_t *s, rmgui_color_t color,
                       rmgui_draw_mode_t mode)
{
    static rmgui_fb_t fb, before;
    if (fb.pixels == NULL) {
        alloc_fb(&fb, FB_W, FB_H);
        alloc_fb(&before, FB_W, FB_H);
        pattern(&before);
    }
    memcpy(fb.pixels, before.pixels, fb_bytes(&fb));
    draw(&fb, EVERYWHERE, s, color, mode);
    return matches_oracle(what, s, &fb, &before, color, mode);
}

/* ---------------------------------------------------- random shapes */

static rmgui_color_t random_color(void)
{
    uint32_t v = next();
    rmgui_color_t c = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16),
                       (uint8_t)((v >> 24) | 1)};
    if ((v & 3) == 0)
        c.a = 255;
    return c;
}

/* A point up to `margin` px outside the FB_W x FB_H fb, x drawn before y:
 * the order of the draws is fixed so every target sees the same shapes. */
static rmgui_draw_point_t random_point(int margin)
{
    int32_t x = q16_in(-margin, FB_W + margin);
    int32_t y = q16_in(-margin, FB_H + margin);
    return pt(x, y);
}

static shape_t random_ring(int ring)
{
    shape_t s;
    memset(&s, 0, sizeof s);
    s.kind = ring ? KIND_RING : KIND_DISC;
    s.a = random_point(6);
    s.r0 = (next() & 7) == 0 ? (int32_t)(next() % (2 * ONE)) : q16_in(0, 22);
    s.r1 = (int32_t)((int64_t)s.r0 * (int64_t)(next() % 120) / 100) - ONE / 2;
    return s;
}

/* A random polygon of 3..8 points: every third a triangle, every third a
 * convex polygon (points on an ellipse in angular order, either winding),
 * the rest arbitrary (the contract's half-plane intersection). */
static shape_t random_polygon(void)
{
    /* cos, sin of i/16 turn, times 4096 */
    static const int DIRS[16][2] = {
        {4096, 0}, {3784, 1567}, {2896, 2896}, {1567, 3784}, {0, 4096}, {-1567, 3784},
        {-2896, 2896}, {-3784, 1567}, {-4096, 0}, {-3784, -1567}, {-2896, -2896},
        {-1567, -3784}, {0, -4096}, {1567, -3784}, {2896, -2896}, {3784, -1567}};
    shape_t s;
    memset(&s, 0, sizeof s);
    s.kind = KIND_POLYGON;
    uint32_t kind = next() % 3;
    if (kind == 0) {
        s.count = 3;
        for (int i = 0; i < 3; ++i)
            s.points[i] = random_point(8);
        return s;
    }
    if (kind == 1) {
        int32_t cx = q16_in(-4, FB_W + 4), cy = q16_in(-4, FB_H + 4);
        int64_t rx = q16_in(1, 24), ry = q16_in(1, 24);
        int reverse = (int)(next() & 1);
        for (int i = 0; i < 16 && s.count < MAX_POINTS; ++i) {
            if (next() % 3 != 0)
                continue;
            int d = reverse ? 15 - i : i;
            s.points[s.count++] =
                pt((int32_t)(cx + rx * DIRS[d][0] / 4096), (int32_t)(cy + ry * DIRS[d][1] / 4096));
        }
        return s;
    }
    s.count = 3 + (int)(next() % (MAX_POINTS - 2));
    for (int i = 0; i < s.count; ++i)
        s.points[i] = random_point(8);
    return s;
}

static shape_t random_line(void)
{
    shape_t s;
    memset(&s, 0, sizeof s);
    s.kind = KIND_LINE;
    s.a = random_point(6);
    s.b = (next() & 7) == 0 ? pt(s.a.x_q16 + q16_in(-1, 1) / 64, s.a.y_q16) : random_point(6);
    uint32_t w = next() % 4;
    s.r0 = w == 0 ? (int32_t)(next() % ONE) : q16_in(0, w == 1 ? 3 : 14);
    s.cap = (next() & 1) ? RMGUI_DRAW_CAP_ROUND : RMGUI_DRAW_CAP_BUTT;
    if ((next() & 15) == 0) /* axis-aligned */
        s.b.y_q16 = s.a.y_q16;
    return s;
}

static shape_t random_shape(int i)
{
    switch (i % 4) {
    case 0:
        return random_ring(0);
    case 1:
        return random_ring(1);
    case 2:
        return random_polygon();
    default:
        return random_line();
    }
}

/* ------------------------------------------------------------- checks */

/* `p` moved onto the nearest sample centre below it, so outlines through
 * it pass exactly through samples. */
static rmgui_draw_point_t on_sample(rmgui_draw_point_t p)
{
    return pt((p.x_q16 & ~4095) + 2048, (p.y_q16 & ~4095) + 2048);
}

/* aa-oracle: every painted byte equals the contract rasterized sample by
 * sample: discs, rings, polygons (convex or not), BUTT and ROUND lines at
 * random sub-pixel geometry, OVER and ADD over a varied ground. Catches
 * samples at i/16 rather than (2i+1)/32, <= for <, a full-coverage run one
 * pixel too long, a shape's last pixel row dropped, a coverage-to-alpha
 * product truncated instead of rounded, a round cap on one end only, >= on
 * some polygon edges, ADD painted as OVER. */
static void check_oracle(void)
{
    int passed = 0, tried = 0;
    for (int i = 0; i < 480; ++i) {
        shape_t s = random_shape(i);
        rmgui_draw_mode_t mode = (i / 4) % 2 ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
        if ((i / 4) % 3 == 2) { /* vertices, ends and centres on samples */
            s.a = on_sample(s.a);
            s.b = on_sample(s.b);
            for (int k = 0; k < s.count; ++k)
                s.points[k] = on_sample(s.points[k]);
        }
        ++tried;
        passed += check_shape("aa-oracle", &s, random_color(), mode);
        if (failures > 4)
            break;
    }
    printf("aa-oracle: %d of %d random shapes exact\n", passed, tried);
}

/* aa-line-as-polygon: a BUTT line is the polygon of its four corners
 * from +- n, to +- n. Catches a normal of the wrong length, a half width
 * rounded up. */
static void check_line_polygon(void)
{
    rmgui_fb_t a = {0}, b = {0};
    alloc_fb(&a, FB_W, FB_H);
    alloc_fb(&b, FB_W, FB_H);
    for (int i = 0; i < 64; ++i) {
        shape_t s = random_line();
        s.cap = RMGUI_DRAW_CAP_BUTT;
        s.r0 = q16_in(1, 12);
        if (q8(s.a.x_q16) == q8(s.b.x_q16) && q8(s.a.y_q16) == q8(s.b.y_q16))
            continue;
        int64_t c[4][2];
        line_corners(&s, ((int64_t)s.r0 + 256) / 512, c);
        rmgui_draw_point_t quad[4];
        for (int k = 0; k < 4; ++k)
            quad[k] = pt((int32_t)(c[k][0] * 256), (int32_t)(c[k][1] * 256));
        pattern(&a);
        pattern(&b);
        rmgui_draw_aa_line(&a, EVERYWHERE, s.a, s.b, s.r0, RMGUI_DRAW_CAP_BUTT, GLASS,
                           RMGUI_DRAW_MODE_OVER);
        rmgui_draw_aa_polygon(&b, EVERYWHERE, quad, 4, GLASS, RMGUI_DRAW_MODE_OVER);
        if (memcmp(a.pixels, b.pixels, fb_bytes(&a)) != 0) {
            char shape[400];
            describe(&s, shape, sizeof shape);
            expect(0, "aa-line-as-polygon", shape);
            break;
        }
    }
    rmgui_fb_free(&a);
    rmgui_fb_free(&b);
}

/* aa-line-geometry: independent of the contract's own rounding, the
 * coverage a line paints (read back from ADD alpha, within 1 of it) is
 * within one sample row or column (16 samples) per pixel of the exact real
 * shape (the rectangle, or every point nearer than h to the segment), and
 * off by at most 16 samples per px of outline overall. Catches a normal of
 * twice the half width, a round cap on one end only. */
static void check_line_geometry(void)
{
    rmgui_fb_t fb = {0};
    const rmgui_color_t white = {255, 255, 255, 255};
    int worst = 0;
    alloc_fb(&fb, FB_W, FB_H);
    for (int i = 0, start = failures; i < 96 && failures < start + 3; ++i) {
        shape_t s = random_line();
        s.r0 = q16_in(1, 12);
        s.cap = i % 2 ? RMGUI_DRAW_CAP_ROUND : RMGUI_DRAW_CAP_BUTT;
        double fx = s.a.x_q16 / 65536.0, fy = s.a.y_q16 / 65536.0;
        double dx = s.b.x_q16 / 65536.0 - fx, dy = s.b.y_q16 / 65536.0 - fy;
        double len2 = dx * dx + dy * dy, h = s.r0 / 131072.0;
        if (len2 < 1.0)
            continue;
        fill(&fb, (rmgui_color_t){0, 0, 0, 0});
        draw(&fb, EVERYWHERE, &s, white, RMGUI_DRAW_MODE_ADD);
        for (int p = 0; p < FB_W * FB_H; ++p) /* alpha (255c + 128) / 256 */
            cov_map[p] = (fb.pixels[4 * p + 3] * 256 + 127) / 255;
        long total = 0, off = 0;
        for (int y = 0; y < FB_H; ++y)
            for (int x = 0; x < FB_W; ++x) {
                int real = 0;
                for (int j = 0; j < SUB; ++j)
                    for (int k = 0; k < SUB; ++k) {
                        double px = x + (2 * k + 1) / 32.0 - fx, py = y + (2 * j + 1) / 32.0 - fy;
                        double t = (px * dx + py * dy) / len2;
                        double across = fabs(px * dy - py * dx) / sqrt(len2);
                        if (s.cap == RMGUI_DRAW_CAP_BUTT) {
                            real += t > 0 && t < 1 && across < h;
                        } else {
                            double tc = t < 0 ? 0 : t > 1 ? 1 : t;
                            double ex = px - tc * dx, ey = py - tc * dy;
                            real += ex * ex + ey * ey < h * h;
                        }
                    }
                int d = abs(real - cov_map[y * FB_W + x]);
                worst = d > worst ? d : worst;
                total += real;
                off += d;
            }
        char detail[480], shape[400];
        describe(&s, shape, sizeof shape);
        snprintf(detail, sizeof detail, "%s; worst pixel %d samples, %ld of %ld off", shape,
                 worst, off, total);
        /* one sample row or column may flip along the outline: at most
         * 16 samples per px of perimeter */
        long bound = (long)(SUB * (2 * sqrt(len2) + 8 * h + 4));
        expect(worst <= SUB + 1 && off <= bound, "aa-line-geometry", detail);
    }
    printf("aa-line-geometry: worst pixel %d samples from the real shape\n", worst);
    rmgui_fb_free(&fb);
}

/* The fb mirrored left-right (axis 0), top-bottom (1) or transposed (2). */
static int mirrored_equal(const rmgui_fb_t *a, const rmgui_fb_t *b, int axis)
{
    for (int y = 0; y < a->height; ++y)
        for (int x = 0; x < a->width; ++x) {
            int mx = axis == 0 ? a->width - 1 - x : axis == 1 ? x : y;
            int my = axis == 0 ? y : axis == 1 ? a->height - 1 - y : x;
            if (!same_color(pixel(a, x, y), pixel(b, mx, my)))
                return 0;
        }
    return 1;
}

static rmgui_draw_point_t mirror(rmgui_draw_point_t p, int axis, int size)
{
    if (axis == 0)
        return pt(size * ONE - p.x_q16, p.y_q16);
    if (axis == 1)
        return pt(p.x_q16, size * ONE - p.y_q16);
    return pt(p.y_q16, p.x_q16);
}

/* Q16 values on the 1/256 px grid, so rounding commutes with mirroring. */
static rmgui_draw_point_t grid(rmgui_draw_point_t p)
{
    return pt(p.x_q16 & ~255, p.y_q16 & ~255);
}

/* 1 when every non-zero turn of polygon `s` at 1/256 px has one sign (a
 * convex polygon): its half-planes then do not depend on the first vertex
 * or the winding. */
static int turns_agree(const shape_t *s)
{
    int sign = 0;
    for (int i = 0; i < s->count; ++i) {
        const rmgui_draw_point_t *p[3] = {&s->points[i], &s->points[(i + 1) % s->count],
                                          &s->points[(i + 2) % s->count]};
        int64_t ax = q8(p[0]->x_q16), ay = q8(p[0]->y_q16), bx = q8(p[1]->x_q16),
                by = q8(p[1]->y_q16), cx = q8(p[2]->x_q16), cy = q8(p[2]->y_q16);
        int64_t turn = (bx - ax) * (cy - by) - (by - ay) * (cx - bx);
        int t = turn > 0 ? 1 : turn < 0 ? -1 : 0;
        if (t != 0 && sign != 0 && t != sign)
            return 0;
        sign = t != 0 ? t : sign;
    }
    return 1;
}

/* aa-symmetry: mirroring a shape left-right, top-bottom or across the
 * diagonal mirrors its pixels; a line from b to a paints the bytes of the
 * line from a to b; a convex polygon's points reversed or rotated paint
 * the same bytes. Catches samples at i/16 (off the pixel centre), a round
 * cap on one end only, a normal twice the half width. */
static void check_symmetry(void)
{
    enum { S = 40 };
    rmgui_fb_t a = {0}, b = {0};
    const rmgui_color_t ground = {10, 20, 30, 255};
    alloc_fb(&a, S, S);
    alloc_fb(&b, S, S);
    int mirrors = 0;
    for (int i = 0, start = failures; i < 120 && failures < start + 3; ++i) {
        shape_t s = random_shape(i), m = s;
        s.a = grid(s.a);
        s.b = grid(s.b);
        for (int k = 0; k < s.count; ++k)
            s.points[k] = grid(s.points[k]);
        for (int axis = 0; axis < 3; ++axis) {
            m = s;
            m.a = mirror(s.a, axis, S);
            m.b = mirror(s.b, axis, S);
            for (int k = 0; k < s.count; ++k)
                m.points[k] = mirror(s.points[k], axis, S);
            fill(&a, ground);
            fill(&b, ground);
            draw(&a, EVERYWHERE, &s, GLASS, RMGUI_DRAW_MODE_OVER);
            draw(&b, EVERYWHERE, &m, GLASS, RMGUI_DRAW_MODE_OVER);
            if (!mirrored_equal(&a, &b, axis)) {
                char shape[400], detail[480];
                describe(&s, shape, sizeof shape);
                snprintf(detail, sizeof detail, "axis %d: %s", axis, shape);
                expect(0, "aa-symmetry mirror", detail);
            }
            ++mirrors;
        }
        m = s;
        if (s.kind == KIND_LINE) {
            m.a = s.b;
            m.b = s.a;
        } else if (s.kind == KIND_POLYGON && turns_agree(&s)) {
            for (int k = 0; k < s.count; ++k)
                m.points[k] = s.points[(i & 1) ? s.count - 1 - k : (k + 1) % s.count];
        } else {
            continue;
        }
        fill(&a, ground);
        fill(&b, ground);
        draw(&a, EVERYWHERE, &s, GLASS, RMGUI_DRAW_MODE_OVER);
        draw(&b, EVERYWHERE, &m, GLASS, RMGUI_DRAW_MODE_OVER);
        expect(memcmp(a.pixels, b.pixels, fb_bytes(&a)) == 0, "aa-symmetry order",
               s.kind == KIND_LINE ? "line reversed" : "polygon reordered");
    }
    printf("aa-symmetry: %d mirrored shapes\n", mirrors);
    rmgui_fb_free(&a);
    rmgui_fb_free(&b);
}

/* The window of `big` at (ox, oy) equals `small`. */
static int window_equal(const rmgui_fb_t *big, int ox, int oy, const rmgui_fb_t *small)
{
    for (int y = 0; y < small->height; ++y)
        if (memcmp(big->pixels + ((size_t)(y + oy) * big->width + ox) * 4,
                   small->pixels + (size_t)y * small->width * 4, (size_t)small->width * 4) != 0)
            return 0;
    return 1;
}

/* aa-clip-fb: a shape across any fb edge or corner paints, in OVER and in
 * ADD, what the same shape paints into the matching window of a larger fb.
 * Catches a column past the right edge written (wrapped into the next row),
 * a full-coverage run one pixel too long. */
static void check_clip_fb(void)
{
    enum { W = 24, H = 20, M = 30 };
    rmgui_fb_t small = {0}, big = {0};
    alloc_fb(&small, W, H);
    alloc_fb(&big, W + 2 * M, H + 2 * M);
    /* Centres on each of the four edges and the four corners. */
    static const int AT[8][2] = {{0, H / 2}, {W, H / 2}, {W / 2, 0}, {W / 2, H},
                                 {0, 0},     {W, 0},     {0, H},     {W, H}};
    int cases = 0;
    for (int e = 0; e < 16; ++e)
        for (int kind = 0; kind < 4; ++kind) {
            rmgui_draw_mode_t mode = e < 8 ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD;
            shape_t s;
            memset(&s, 0, sizeof s);
            int32_t cx = AT[e % 8][0] * ONE + 3 * ONE / 7, cy = AT[e % 8][1] * ONE - 5 * ONE / 9;
            s.a = pt(cx, cy);
            s.kind = kind == 0 ? KIND_DISC : kind == 1 ? KIND_RING : kind == 2 ? KIND_LINE : KIND_POLYGON;
            s.r0 = kind == 2 ? 5 * ONE + 1234 : 9 * ONE + 4321;
            s.r1 = 5 * ONE;
            s.b = pt(cx + 17 * ONE / 3 * (e % 2 ? -1 : 1), cy + 11 * ONE / 3);
            s.cap = RMGUI_DRAW_CAP_ROUND;
            s.count = 3;
            s.points[0] = pt(cx - 11 * ONE, cy - 7 * ONE);
            s.points[1] = pt(cx + 13 * ONE, cy - 2 * ONE);
            s.points[2] = pt(cx - ONE, cy + 12 * ONE);
            shape_t t = s;
            t.a = pt(s.a.x_q16 + M * ONE, s.a.y_q16 + M * ONE);
            t.b = pt(s.b.x_q16 + M * ONE, s.b.y_q16 + M * ONE);
            for (int k = 0; k < 3; ++k)
                t.points[k] = pt(s.points[k].x_q16 + M * ONE, s.points[k].y_q16 + M * ONE);
            pattern(&small);
            pattern(&big);
            /* the big fb's window starts with the small fb's ground */
            for (int y = 0; y < H; ++y)
                memcpy(big.pixels + ((size_t)(y + M) * big.width + M) * 4,
                       small.pixels + (size_t)y * W * 4, W * 4);
            draw(&small, EVERYWHERE, &s, GLASS, mode);
            draw(&big, EVERYWHERE, &t, GLASS, mode);
            char detail[64];
            snprintf(detail, sizeof detail, "edge %d kind %d", e, kind);
            expect(window_equal(&big, M, M, &small), "aa-clip-fb", detail);
            ++cases;
        }
    printf("aa-clip-fb: %d shapes across every fb edge and corner\n", cases);
    rmgui_fb_free(&small);
    rmgui_fb_free(&big);
}

/* aa-clip-rect: with a clip rect, the pixels inside it are the unclipped
 * shape's and every pixel outside it is untouched, for clips inside the fb,
 * across its edges, of one pixel, and empty. Catches the clip's left edge
 * ignored, a full-coverage run one pixel too long. */
static void check_clip_rect(void)
{
    static const rmgui_rect_t CLIPS[] = {{7, 5, 19, 13},  {-10, -10, 20, 18}, {30, 20, 100, 100},
                                         {12, 12, 1, 1},  {10, 0, 3, FB_H},  {0, 17, FB_W, 2},
                                         {5, 5, 0, 10},   {5, 5, 10, -3}};
    rmgui_fb_t whole = {0}, clipped = {0}, ground = {0};
    alloc_fb(&whole, FB_W, FB_H);
    alloc_fb(&clipped, FB_W, FB_H);
    alloc_fb(&ground, FB_W, FB_H);
    pattern(&ground);
    int cases = 0;
    for (int i = 0, start = failures; i < 64 && failures < start + 3; ++i) {
        shape_t s = random_shape(i);
        rmgui_rect_t clip = CLIPS[i % 8];
        memcpy(whole.pixels, ground.pixels, fb_bytes(&ground));
        memcpy(clipped.pixels, ground.pixels, fb_bytes(&ground));
        draw(&whole, EVERYWHERE, &s, GLASS, RMGUI_DRAW_MODE_ADD);
        draw(&clipped, clip, &s, GLASS, RMGUI_DRAW_MODE_ADD);
        for (int y = 0; y < FB_H; ++y)
            for (int x = 0; x < FB_W; ++x) {
                int in = x >= clip.x && x < clip.x + clip.w && y >= clip.y && y < clip.y + clip.h;
                rmgui_color_t want = pixel(in ? &whole : &ground, x, y);
                if (!same_color(pixel(&clipped, x, y), want)) {
                    char detail[480], shape[400];
                    describe(&s, shape, sizeof shape);
                    snprintf(detail, sizeof detail, "clip %d,%d %dx%d pixel %d,%d: %s", clip.x,
                             clip.y, clip.w, clip.h, x, y, shape);
                    expect(0, "aa-clip-rect", detail);
                    y = FB_H;
                    break;
                }
            }
        ++cases;
    }
    printf("aa-clip-rect: %d clipped shapes\n", cases);
    rmgui_fb_free(&whole);
    rmgui_fb_free(&clipped);
    rmgui_fb_free(&ground);
}

/* Draws `s` in ADD over the pattern (any coverage changes a byte there);
 * 1 when no byte changed. */
static int paints_nothing(const shape_t *s)
{
    static rmgui_fb_t fb, before;
    if (fb.pixels == NULL) {
        alloc_fb(&fb, FB_W, FB_H);
        alloc_fb(&before, FB_W, FB_H);
        pattern(&before);
    }
    memcpy(fb.pixels, before.pixels, fb_bytes(&fb));
    draw(&fb, EVERYWHERE, s, RED, RMGUI_DRAW_MODE_ADD);
    return memcmp(fb.pixels, before.pixels, fb_bytes(&fb)) == 0;
}

/* aa-degenerate: radius 0 and below 1/512 px, a ring whose inner radius
 * reaches the outer, width 0 and below 1/256 px, a zero-length BUTT line,
 * fewer than three points and collinear points paint nothing; the smallest
 * disc and line that do paint, a sub-pixel width, a zero-length ROUND line
 * and a ring with inner <= 0 match the oracle, the last two byte for byte
 * the disc they equal. Catches a half width rounded up (a hairline for
 * width 255/65536), a zero-length BUTT line painted as a dot. */
static void check_degenerate(void)
{
    const rmgui_draw_point_t c = pt(20 * ONE + ONE / 2, 15 * ONE + 3 * ONE / 4);
    shape_t s;
    memset(&s, 0, sizeof s);
    s.a = s.b = c;

    s.kind = KIND_DISC;
    expect(paints_nothing(&s), "aa-degenerate", "disc of radius 0");
    s.r0 = -5 * ONE;
    expect(paints_nothing(&s), "aa-degenerate", "disc of negative radius");
    s.r0 = 127;
    expect(paints_nothing(&s), "aa-degenerate", "disc of radius 127/65536 px");
    /* radius 1/256 px about a sample point covers that one sample */
    s.a = pt(21 * ONE + 8 * 256, 15 * ONE + 8 * 256);
    s.r0 = 128;
    expect(!paints_nothing(&s) && check_shape("aa-degenerate smallest disc", &s, RED,
                                              RMGUI_DRAW_MODE_ADD),
           "aa-degenerate", "disc of radius 1/256 px on a sample paints its one sample");
    s.a = c;

    s.kind = KIND_RING;
    s.r0 = 6 * ONE;
    s.r1 = 6 * ONE;
    expect(paints_nothing(&s), "aa-degenerate", "ring with inner == outer");
    s.r1 = 9 * ONE;
    expect(paints_nothing(&s), "aa-degenerate", "ring with inner > outer");
    {
        rmgui_fb_t a = {0}, b = {0};
        alloc_fb(&a, FB_W, FB_H);
        alloc_fb(&b, FB_W, FB_H);
        pattern(&a);
        pattern(&b);
        rmgui_draw_aa_ring(&a, EVERYWHERE, c, 6 * ONE, -ONE, GLASS, RMGUI_DRAW_MODE_OVER);
        rmgui_draw_aa_disc(&b, EVERYWHERE, c, 6 * ONE, GLASS, RMGUI_DRAW_MODE_OVER);
        expect(memcmp(a.pixels, b.pixels, fb_bytes(&a)) == 0, "aa-degenerate",
               "ring with inner < 0 is the disc");
        pattern(&a);
        pattern(&b);
        rmgui_draw_aa_line(&a, EVERYWHERE, c, c, 7 * ONE + 3, RMGUI_DRAW_CAP_ROUND, GLASS,
                           RMGUI_DRAW_MODE_OVER);
        rmgui_draw_aa_disc(&b, EVERYWHERE, c, (7 * ONE + 3) / 2, GLASS, RMGUI_DRAW_MODE_OVER);
        expect(memcmp(a.pixels, b.pixels, fb_bytes(&a)) == 0, "aa-degenerate",
               "zero-length ROUND line is the disc of half its width");
        rmgui_fb_free(&a);
        rmgui_fb_free(&b);
    }

    s.kind = KIND_LINE;
    s.b = pt(c.x_q16 + 9 * ONE, c.y_q16 + 4 * ONE);
    s.cap = RMGUI_DRAW_CAP_ROUND;
    s.r0 = 0;
    expect(paints_nothing(&s), "aa-degenerate", "line of width 0");
    s.r0 = 255;
    expect(paints_nothing(&s), "aa-degenerate", "line of width 255/65536 px");
    s.r0 = ONE / 4;
    expect(!paints_nothing(&s) && check_shape("aa-degenerate quarter px line", &s, RED,
                                              RMGUI_DRAW_MODE_OVER),
           "aa-degenerate", "line of width 1/4 px");
    s.r0 = ONE;
    check_shape("aa-degenerate 1 px line", &s, RED, RMGUI_DRAW_MODE_OVER);
    s.b = c;
    s.cap = RMGUI_DRAW_CAP_BUTT;
    s.r0 = 4 * ONE;
    expect(paints_nothing(&s), "aa-degenerate", "zero-length BUTT line");
    s.b = pt(c.x_q16 + 100, c.y_q16); /* shorter than 1/512 px: zero at 1/256 */
    expect(paints_nothing(&s), "aa-degenerate", "BUTT line shorter than 1/512 px");

    s.kind = KIND_POLYGON;
    s.count = 2;
    s.points[0] = pt(ONE, ONE);
    s.points[1] = pt(31 * ONE, 21 * ONE);
    expect(paints_nothing(&s), "aa-degenerate", "polygon of two points");
    s.count = 4;
    s.points[2] = pt(16 * ONE, 11 * ONE);
    s.points[3] = pt(46 * ONE, 31 * ONE);
    expect(paints_nothing(&s), "aa-degenerate", "collinear polygon");
}

/* aa-large: positions and lengths at the ends of int32 paint their visible
 * part exactly (the oracle computes in 64 bits), and the sanitizer build
 * sees no overflow. Catches a radius squared in 32 bits. */
static void check_large(void)
{
    shape_t s;
    memset(&s, 0, sizeof s);
    /* a disc whose centre is 32738 px off the left edge and whose rim
     * crosses the fb */
    s.kind = KIND_DISC;
    s.a = pt(INT32_MIN + 30 * ONE + ONE / 3, 20 * ONE);
    s.r0 = INT32_MAX - 7 * ONE;
    check_shape("aa-large disc", &s, GLASS, RMGUI_DRAW_MODE_OVER);
    /* a ring centred 32768 px right of the fb whose band crosses the fb's
     * left 20 px */
    s.kind = KIND_RING;
    s.a = pt(INT32_MAX, 20 * ONE);
    s.r0 = INT32_MAX;
    s.r1 = INT32_MAX - 20 * ONE - 777;
    check_shape("aa-large ring", &s, GLASS, RMGUI_DRAW_MODE_ADD);
    s.kind = KIND_POLYGON;
    s.count = 3;
    s.points[0] = pt(INT32_MIN, INT32_MIN);
    s.points[1] = pt(INT32_MAX, 17 * ONE + 12345);
    s.points[2] = pt(INT32_MIN, INT32_MAX);
    check_shape("aa-large polygon", &s, GLASS, RMGUI_DRAW_MODE_OVER);
    s.kind = KIND_LINE;
    s.a = pt(INT32_MIN, 20 * ONE + 999);
    s.b = pt(INT32_MAX, 20 * ONE + 999);
    s.r0 = 7 * ONE + 5;
    s.cap = RMGUI_DRAW_CAP_BUTT;
    check_shape("aa-large horizontal line", &s, GLASS, RMGUI_DRAW_MODE_OVER);
    /* the widest line, end to end across the plane: the fb is inside */
    s.a = pt(INT32_MIN, INT32_MIN);
    s.b = pt(INT32_MAX, INT32_MAX);
    s.r0 = INT32_MAX;
    s.cap = RMGUI_DRAW_CAP_ROUND;
    {
        rmgui_fb_t fb = {0};
        alloc_fb(&fb, FB_W, FB_H);
        fill(&fb, (rmgui_color_t){0, 0, 0, 0});
        draw(&fb, EVERYWHERE, &s, RED, RMGUI_DRAW_MODE_OVER);
        int covered = 1;
        for (int y = 0; y < FB_H; ++y)
            for (int x = 0; x < FB_W; ++x)
                covered = covered && same_color(pixel(&fb, x, y), RED);
        expect(covered, "aa-large", "a line 32768 px wide through the fb covers all of it");
        /* a clip far outside the fb */
        fill(&fb, (rmgui_color_t){0, 0, 0, 0});
        rmgui_draw_aa_disc(&fb, (rmgui_rect_t){INT32_MAX - 5, INT32_MAX - 5, 5, 5},
                           pt(10 * ONE, 10 * ONE), 8 * ONE, RED, RMGUI_DRAW_MODE_OVER);
        expect(fb.pixels[0] == 0 && fb.pixels[fb_bytes(&fb) - 1] == 0, "aa-large",
               "a clip past INT32_MAX paints nothing");
        rmgui_fb_free(&fb);
    }
}

/* aa-modes: OVER at full coverage writes the colour (alpha 255 over any
 * ground), ADD accumulates and saturates, and the two differ where
 * coverage is partial. Catches ADD painted as OVER, the full-coverage run
 * skipped in ADD, coverage folded into the colour instead of alpha. */
static void check_modes(void)
{
    rmgui_fb_t fb = {0};
    const rmgui_draw_point_t c = pt(24 * ONE + 3, 20 * ONE - 7);
    const rmgui_color_t half = {200, 100, 50, 128};
    const rmgui_color_t ground = {10, 20, 30, 40};
    alloc_fb(&fb, FB_W, FB_H);
    fill(&fb, ground);
    rmgui_draw_aa_disc(&fb, EVERYWHERE, c, 10 * ONE, RED, RMGUI_DRAW_MODE_OVER);
    expect(same_color(pixel(&fb, 24, 20), RED), "aa-modes", "OVER a=255 at full coverage");
    fill(&fb, ground);
    rmgui_draw_aa_disc(&fb, EVERYWHERE, c, 10 * ONE, half, RMGUI_DRAW_MODE_ADD);
    rmgui_color_t once = pixel(&fb, 24, 20);
    rmgui_color_t want = {(uint8_t)(10 + 100), (uint8_t)(20 + 50), (uint8_t)(30 + 25),
                          (uint8_t)(40 + 128)};
    expect(same_color(once, want), "aa-modes", "ADD at full coverage adds round(a*c/255)");
    rmgui_draw_aa_disc(&fb, EVERYWHERE, c, 10 * ONE, half, RMGUI_DRAW_MODE_ADD);
    rmgui_color_t twice = pixel(&fb, 24, 20);
    rmgui_color_t sat = {210, 120, 80, 255};
    expect(same_color(twice, sat), "aa-modes", "ADD twice accumulates and saturates alpha");
    /* partial coverage, both modes against the oracle */
    shape_t s;
    memset(&s, 0, sizeof s);
    s.kind = KIND_RING;
    s.a = c;
    s.r0 = 10 * ONE + 999;
    s.r1 = 4 * ONE + 77;
    check_shape("aa-modes OVER", &s, half, RMGUI_DRAW_MODE_OVER);
    check_shape("aa-modes ADD", &s, half, RMGUI_DRAW_MODE_ADD);
    rmgui_fb_free(&fb);
}

/* aa-refusal: a NULL fb, an empty fb, NULL points, colour alpha 0, and a
 * mode or cap outside its enum paint nothing and do not crash. */
static void check_refusal(void)
{
    rmgui_fb_t empty = {0};
    const rmgui_draw_point_t c = pt(10 * ONE, 10 * ONE);
    const rmgui_draw_point_t tri[3] = {{0, 0}, {20 * ONE, 0}, {0, 20 * ONE}};
    rmgui_draw_aa_disc(NULL, EVERYWHERE, c, ONE, RED, RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_ring(&empty, EVERYWHERE, c, 5 * ONE, ONE, RED, RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_line(NULL, EVERYWHERE, c, tri[1], ONE, RMGUI_DRAW_CAP_ROUND, RED,
                       RMGUI_DRAW_MODE_ADD);
    rmgui_draw_aa_polygon(&empty, EVERYWHERE, tri, 3, RED, RMGUI_DRAW_MODE_OVER);

    static rmgui_fb_t fb, before;
    alloc_fb(&fb, FB_W, FB_H);
    alloc_fb(&before, FB_W, FB_H);
    pattern(&fb);
    pattern(&before);
    rmgui_draw_aa_polygon(&fb, EVERYWHERE, NULL, 3, RED, RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_disc(&fb, EVERYWHERE, c, 5 * ONE, (rmgui_color_t){255, 0, 0, 0},
                       RMGUI_DRAW_MODE_ADD);
    rmgui_draw_aa_disc(&fb, EVERYWHERE, c, 5 * ONE, RED, (rmgui_draw_mode_t)2);
    rmgui_draw_aa_line(&fb, EVERYWHERE, c, tri[1], ONE, (rmgui_draw_cap_t)2, RED,
                       RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_polygon(&fb, (rmgui_rect_t){0, 0, 0, 0}, tri, 3, RED, RMGUI_DRAW_MODE_OVER);
    expect(memcmp(fb.pixels, before.pixels, fb_bytes(&fb)) == 0, "aa-refusal",
           "NULL points, alpha 0, bad mode, bad cap, empty clip paint nothing");
    rmgui_fb_free(&fb);
    rmgui_fb_free(&before);
}

/* ------------------------------------------------------------- digest */

static uint32_t fnv;

static void hash_fb(const rmgui_fb_t *fb)
{
    for (size_t i = 0; i < fb_bytes(fb); ++i) {
        fnv ^= fb->pixels[i];
        fnv *= 16777619u;
    }
}

/* A 96x72 pattern under every shape at sub-pixel geometry, in both modes,
 * one pass clipped. */
static int print_digest(void)
{
    rmgui_fb_t fb = {0};
    alloc_fb(&fb, 96, 72);
    pattern(&fb);
    rng = 0x9E3779B9u;
    for (int i = 0; i < 64; ++i) {
        shape_t s = random_shape(i);
        s.a = pt(s.a.x_q16 * 2, s.a.y_q16 * 2);
        s.b = pt(s.b.x_q16 * 2, s.b.y_q16 * 2);
        for (int k = 0; k < s.count; ++k)
            s.points[k] = pt(s.points[k].x_q16 * 2, s.points[k].y_q16 * 2);
        rmgui_rect_t clip = i % 3 ? EVERYWHERE : (rmgui_rect_t){13, 9, 61, 47};
        draw(&fb, clip, &s, random_color(), i % 2 ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER);
    }
    hash_fb(&fb);
    rmgui_fb_free(&fb);
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    fnv = 2166136261u;
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        return print_digest();
    if (argc != 1) {
        fprintf(stderr, "usage: test-draw_aa [--digest]\n");
        return 2;
    }
    check_oracle();
    check_line_polygon();
    check_line_geometry();
    check_symmetry();
    check_clip_fb();
    check_clip_rect();
    check_degenerate();
    check_large();
    check_modes();
    check_refusal();
    if (failures != 0) {
        printf("draw_aa: %d FAILED\n", failures);
        return 1;
    }
    printf("draw_aa: PASS\n");
    return 0;
}
