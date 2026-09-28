/*
 * The filtered and masked blits of fb.h (rmgui_fb_blit_filtered,
 * rmgui_fb_blit_masked), through the installed headers and the link
 * contract only. The filter is checked against a double-precision model of
 * the ideal filters (bilinear about pixel centres, exact area average), not
 * against the header's integer recipe, so the tolerance is the recipe's
 * whole error: box on both axes is correctly rounded (|error| <= 1/2 LSB);
 * with a bilinear axis, alpha is within 1/2 + 255/32768 LSB and a colour
 * channel within 1/2 + 2/A LSB, A the ideal alpha (the Q16 weights err by
 * at most 2^-17 each). The mask is checked against rmgui_draw_aa_disc,
 * which rasterizes the same coverage kernel. Each check names the
 * invariant it holds and, in its comment, the wrong implementation that
 * breaks it.
 *
 * usage: test-fb_blit            run every check; exit 1 on any failure
 *        test-fb_blit --digest   print digest=<fnv-1a 32, 8 hex digits> of a
 *                                fixed scene of both blits; the line must
 *                                be equal on every target
 */
#include "rmgui/rmgui.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ONE 65536
#define MAX_TAPS 160

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

static const rmgui_rect_t EVERYWHERE = {-(1 << 30), -(1 << 30), 2000000000, 2000000000};
static const rmgui_color_t WHITE = {255, 255, 255, 255};

/* ---------------------------------------------------------- utilities */

static uint32_t rng = 0x2545F491u;

static uint32_t next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

static int in_range(int lo, int hi)
{
    return lo + (int)(next() % (uint32_t)(hi - lo + 1));
}

static void alloc_fb(rmgui_fb_t *fb, int w, int h)
{
    if (rmgui_fb_alloc(fb, w, h) != 0) {
        printf("FAIL rmgui_fb_alloc %dx%d\n", w, h);
        exit(1);
    }
}

static size_t fb_bytes(const rmgui_fb_t *fb)
{
    return (size_t)fb->width * (size_t)fb->height * 4;
}

static uint8_t *at(const rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
}

static rmgui_color_t pixel(const rmgui_fb_t *fb, int x, int y)
{
    const uint8_t *px = at(fb, x, y);
    rmgui_color_t c = {px[0], px[1], px[2], px[3]};
    return c;
}

static int same_color(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

/* Noise in every channel: alpha 0 (with a non-zero colour), 255 and
 * everything between. */
static void noise(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            uint8_t *px = at(fb, x, y);
            uint32_t v = next();
            px[0] = (uint8_t)v;
            px[1] = (uint8_t)(v >> 8);
            px[2] = (uint8_t)(v >> 16);
            px[3] = (v >> 24) % 4 == 0 ? 0 : (v >> 24) % 4 == 1 ? 255 : (uint8_t)(v >> 24);
        }
}

/* A smooth opaque ground every blend can be read against. */
static void ground(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            uint8_t *px = at(fb, x, y);
            px[0] = (uint8_t)(x * 5);
            px[1] = (uint8_t)(y * 7);
            px[2] = (uint8_t)((x + y) * 3);
            px[3] = (uint8_t)(128 + (x * y) % 128);
        }
}

static void copy_fb(rmgui_fb_t *to, const rmgui_fb_t *from)
{
    memcpy(to->pixels, from->pixels, fb_bytes(from));
}

static int equal_fb(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    return memcmp(a->pixels, b->pixels, fb_bytes(a)) == 0;
}

static rmgui_rect_t rect(int x, int y, int w, int h)
{
    rmgui_rect_t r = {x, y, w, h};
    return r;
}

static int inside(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x < (int64_t)r.x + r.w &&
           (int64_t)y < (int64_t)r.y + r.h;
}

static void masked(rmgui_fb_t *dst, const rmgui_fb_t *src, rmgui_rect_t src_rect,
                   rmgui_rect_t to, rmgui_rect_t clip, rmgui_rect_t mask, int radius,
                   rmgui_color_t tint)
{
    rmgui_fb_blit_masked(dst, src, src_rect, to, clip, mask, radius, tint);
}

/* ------------------------------------------------------------- oracle */

/* The ideal filter of fb.h on one axis: taps k[] of weights w[] summing to
 * 1, `box` when the axis area-averages. */
typedef struct {
    int k[MAX_TAPS];
    double w[MAX_TAPS];
    int n, box;
} ref_axis_t;

static void ref_axis(ref_axis_t *a, int s, int d, int i)
{
    a->n = 0;
    a->box = s > 2 * d;
    if (a->box) {
        double lo = (double)i * s / d, hi = (double)(i + 1) * s / d;
        for (int k = (int)floor(lo); k < s && k < hi; ++k) {
            double o = fmin(k + 1.0, hi) - fmax((double)k, lo);
            if (o > 0 && a->n < MAX_TAPS) {
                a->k[a->n] = k;
                a->w[a->n++] = o * d / s;
            }
        }
        return;
    }
    double u = (i + 0.5) * s / d - 0.5;
    u = u < 0 ? 0 : u > s - 1 ? s - 1 : u;
    int k = (int)floor(u);
    double f = u - k;
    a->k[0] = k;
    a->w[0] = 1 - f;
    a->n = 1;
    if (f > 0) {
        a->k[1] = k + 1;
        a->w[1] = f;
        a->n = 2;
    }
}

/* The ideal pixel of `sr` of src resampled to dx x dy at (i, j): alpha in
 * rgba[3] and the alpha-weighted colour in rgba[0..2]; *box when both
 * axes area-average. */
static void ref_pixel(const rmgui_fb_t *src, rmgui_rect_t sr, int dx, int dy, int i, int j,
                      double rgba[4], int *box)
{
    static ref_axis_t x, y;
    ref_axis(&x, sr.w, dx, i);
    ref_axis(&y, sr.h, dy, j);
    double sum[4] = {0, 0, 0, 0};
    for (int n = 0; n < y.n; ++n)
        for (int m = 0; m < x.n; ++m) {
            const uint8_t *px = at(src, sr.x + x.k[m], sr.y + y.k[n]);
            double wa = x.w[m] * y.w[n] * px[3];
            for (int c = 0; c < 3; ++c)
                sum[c] += wa * px[c];
            sum[3] += wa;
        }
    for (int c = 0; c < 3; ++c)
        rgba[c] = sum[3] > 0 ? sum[c] / sum[3] : 0;
    rgba[3] = sum[3];
    *box = x.box && y.box;
}

/* `got` pixel (i, j) of a dx x dy resample of `sr` is within the stated
 * tolerance of the ideal filter. */
static int near_ideal(const rmgui_fb_t *src, rmgui_rect_t sr, int dx, int dy, int i, int j,
                      rmgui_color_t got, char *detail, size_t cap)
{
    double ref[4];
    int box;
    ref_pixel(src, sr, dx, dy, i, j, ref, &box);
    double tol_a = box ? 0.5 + 1e-9 : 0.5 + 255.0 / 32768 + 1e-9;
    double tol_c = box ? 0.5 + 1e-9 : 0.5 + 2.0 / ref[3] + 1e-9;
    const uint8_t v[4] = {got.r, got.g, got.b, got.a};
    int ok = fabs(v[3] - ref[3]) <= tol_a;
    for (int c = 0; c < 3 && ref[3] > 0; ++c)
        ok = ok && fabs(v[c] - ref[c]) <= tol_c;
    if (!ok)
        snprintf(detail, cap,
                 "%dx%d -> %dx%d pixel (%d,%d): got %d,%d,%d,%d want %.3f,%.3f,%.3f,%.3f",
                 sr.w, sr.h, dx, dy, i, j, v[0], v[1], v[2], v[3], ref[0], ref[1], ref[2],
                 ref[3]);
    return ok;
}

/* ------------------------------------------------------------- checks */

/* fb-filter-reference: every pixel of a resample, at magnification, 1:1,
 * reduction up to 2x (bilinear), beyond 2x (box) and mixed per axis, from
 * a noise source with alpha, is within tolerance of the ideal filter.
 * Catches a sample centre off by half a pixel, the box/bilinear switch at
 * the wrong factor, a box weight off by one, weights not alpha-weighted. */
static void check_reference(void)
{
    static const int SIZES[] = {1, 2, 3, 4, 5, 7, 8, 13, 16, 31, 40, 64, 97, 100};
    const int count = (int)(sizeof SIZES / sizeof SIZES[0]);
    rmgui_fb_t src = {0}, dst = {0};
    char detail[200] = "";
    int bad = 0;
    alloc_fb(&src, 128, 112);
    alloc_fb(&dst, 100, 100);
    rng = 0x1234567u;
    noise(&src);
    for (int n = 0; n < 240 && !bad; ++n) {
        int sw = SIZES[n % count], sh = SIZES[(n / count + n) % count];
        int dw = SIZES[(n * 7 + 3) % count], dh = SIZES[(n * 5 + 1) % count];
        if (n % 4 == 0)
            dh = dw * sh / sw > 0 ? (dw * sh / sw > 100 ? 100 : dw * sh / sw) : 1;
        int sx = in_range(0, 128 - sw);
        rmgui_rect_t sr = rect(sx, in_range(0, 112 - sh), sw, sh);
        rmgui_fb_blit_filtered(&dst, &src, sr, rect(0, 0, dw, dh), EVERYWHERE);
        for (int j = 0; j < dh && !bad; ++j)
            for (int i = 0; i < dw && !bad; ++i)
                bad = !near_ideal(&src, sr, dw, dh, i, j, pixel(&dst, i, j), detail,
                                  sizeof detail);
    }
    expect(!bad, "fb-filter-reference", detail);
    rmgui_fb_free(&src);
    rmgui_fb_free(&dst);
}

/* fb-identity: equal extents copy src_rect byte for byte, transparent
 * pixels' colours included, from any offset of src; the masked blit at
 * 1:1 of an opaque source writes the source bytes. Catches a filter that
 * rebuilds every pixel from its weighted sums (a transparent pixel's
 * colour lost), a sample centre off by half a pixel. */
static void check_identity(void)
{
    rmgui_fb_t src = {0}, dst = {0};
    alloc_fb(&src, 40, 30);
    alloc_fb(&dst, 40, 30);
    rng = 0xBADC0DEu;
    noise(&src);
    rmgui_fb_blit_filtered(&dst, &src, rect(0, 0, 40, 30), rect(0, 0, 40, 30), EVERYWHERE);
    expect(equal_fb(&dst, &src), "fb-identity", "whole fb");
    rmgui_fb_clear(&dst, (rmgui_color_t){0, 0, 0, 0});
    rmgui_fb_blit_filtered(&dst, &src, rect(7, 5, 21, 17), rect(3, 2, 21, 17), EVERYWHERE);
    int ok = 1;
    for (int y = 0; y < 17; ++y)
        ok = ok && memcmp(at(&dst, 3, 2 + y), at(&src, 7, 5 + y), 21 * 4) == 0;
    expect(ok, "fb-identity", "offset src_rect");
    for (int y = 0; y < 30; ++y)
        for (int x = 0; x < 40; ++x)
            at(&src, x, y)[3] = 255;
    ground(&dst);
    masked(&dst, &src, rect(0, 0, 40, 30), rect(0, 0, 40, 30), EVERYWHERE,
           rect(0, 0, 40, 30), 0, WHITE);
    expect(equal_fb(&dst, &src), "fb-identity", "masked 1:1 of an opaque source");
    rmgui_fb_free(&src);
    rmgui_fb_free(&dst);
}

/* fb-degenerate: a 1 px src_rect fills the rect with that pixel verbatim
 * (and a 1 px wide one repeats its column), whatever surrounds it in src;
 * an empty src_rect, rect, clip or mask, a src_rect not inside src, an
 * empty src, a NULL fb, dst == src and tint alpha 0 paint nothing. Catches
 * a bilinear sample clamped past the last source pixel (reading the
 * neighbour of a 1 px src_rect), a refusal missing. */
static void check_degenerate(void)
{
    rmgui_fb_t src = {0}, dst = {0}, before = {0}, empty = {0};
    alloc_fb(&src, 16, 12);
    alloc_fb(&dst, 20, 14);
    alloc_fb(&before, 20, 14);
    rng = 0x51u;
    noise(&src);
    ground(&dst);
    rmgui_fb_blit_filtered(&dst, &src, rect(5, 7, 1, 1), rect(2, 3, 9, 6), EVERYWHERE);
    int ok = 1;
    for (int y = 3; y < 9; ++y)
        for (int x = 2; x < 11; ++x)
            ok = ok && memcmp(at(&dst, x, y), at(&src, 5, 7), 4) == 0;
    expect(ok, "fb-degenerate", "1x1 src_rect magnified");
    rmgui_fb_blit_filtered(&dst, &src, rect(9, 2, 1, 5), rect(0, 0, 13, 5), EVERYWHERE);
    ok = 1;
    for (int y = 0; y < 5; ++y)
        for (int x = 0; x < 13; ++x)
            ok = ok && memcmp(at(&dst, x, y), at(&src, 9, 2 + y), 4) == 0;
    expect(ok, "fb-degenerate", "1 px wide src_rect widened");
    rmgui_fb_blit_filtered(&dst, &src, rect(0, 0, 16, 12), rect(4, 4, 1, 1), EVERYWHERE);
    char detail[200] = "1x1 rect from 16x12";
    expect(near_ideal(&src, rect(0, 0, 16, 12), 1, 1, 0, 0, pixel(&dst, 4, 4), detail,
                      sizeof detail),
           "fb-degenerate", detail);

    ground(&dst);
    copy_fb(&before, &dst);
    const rmgui_rect_t full = rect(0, 0, 16, 12), to = rect(1, 1, 18, 12);
    const rmgui_rect_t refused_src[] = {rect(0, 0, 0, 12), rect(0, 0, 16, 0),
                                        rect(-1, 0, 16, 12), rect(1, 0, 16, 12),
                                        rect(0, -1, 16, 12), rect(0, 1, 16, 12),
                                        rect(0, 0, -3, 12)};
    for (size_t i = 0; i < sizeof refused_src / sizeof refused_src[0]; ++i) {
        rmgui_fb_blit_filtered(&dst, &src, refused_src[i], to, EVERYWHERE);
        masked(&dst, &src, refused_src[i], to, EVERYWHERE, to, 4, WHITE);
    }
    const rmgui_rect_t refused_rect[] = {rect(1, 1, 0, 12), rect(1, 1, 18, 0),
                                         rect(1, 1, -5, 12), rect(20, 0, 5, 5),
                                         rect(0, 14, 5, 5), rect(-5, 0, 5, 5)};
    for (size_t i = 0; i < sizeof refused_rect / sizeof refused_rect[0]; ++i) {
        rmgui_fb_blit_filtered(&dst, &src, full, refused_rect[i], EVERYWHERE);
        rmgui_fb_blit_filtered(&dst, &src, full, to, refused_rect[i]);
        masked(&dst, &src, full, refused_rect[i], EVERYWHERE, to, 4, WHITE);
        masked(&dst, &src, full, to, refused_rect[i], to, 4, WHITE);
        masked(&dst, &src, full, to, EVERYWHERE, refused_rect[i], 4, WHITE);
    }
    rmgui_fb_blit_filtered(&dst, &empty, full, to, EVERYWHERE);
    rmgui_fb_blit_filtered(&dst, NULL, full, to, EVERYWHERE);
    rmgui_fb_blit_filtered(NULL, &src, full, to, EVERYWHERE);
    rmgui_fb_blit_filtered(&dst, &dst, full, to, EVERYWHERE);
    rmgui_fb_blit_filtered(&empty, &src, full, to, EVERYWHERE);
    masked(&dst, &empty, full, to, EVERYWHERE, to, 4, WHITE);
    masked(&dst, &dst, full, to, EVERYWHERE, to, 4, WHITE);
    masked(NULL, &src, full, to, EVERYWHERE, to, 4, WHITE);
    masked(&empty, &src, full, to, EVERYWHERE, to, 4, WHITE);
    masked(&dst, &src, full, to, EVERYWHERE, to, 4, (rmgui_color_t){255, 255, 255, 0});
    expect(equal_fb(&dst, &before), "fb-degenerate", "a refused call changed a byte");
    rmgui_fb_free(&src);
    rmgui_fb_free(&dst);
    rmgui_fb_free(&before);
}

/* The window of `big` at (ox, oy) equals `small`. */
static int window_equal(const rmgui_fb_t *big, int ox, int oy, const rmgui_fb_t *small)
{
    for (int y = 0; y < small->height; ++y)
        if (memcmp(at(big, ox, oy + y), at(small, 0, y), (size_t)small->width * 4) != 0)
            return 0;
    return 1;
}

typedef enum { BLIT_FILTERED, BLIT_MASKED } blit_t;

static void blit(blit_t kind, rmgui_fb_t *dst, const rmgui_fb_t *src, rmgui_rect_t to,
                 rmgui_rect_t clip)
{
    rmgui_rect_t sr = rect(3, 2, src->width - 5, src->height - 4);
    if (kind == BLIT_FILTERED)
        rmgui_fb_blit_filtered(dst, src, sr, to, clip);
    else
        masked(dst, src, sr, to, clip, rect(to.x + 1, to.y - 2, to.w - 1, to.h + 3), 9,
               (rmgui_color_t){250, 200, 255, 230});
}

/* fb-clip: across every fb edge and corner, both blits paint what they
 * paint into the matching window of a larger fb; with a clip rect across
 * each of its edges, of one pixel, and past the fb, the pixels inside it
 * are the unclipped blit's and every pixel outside it is untouched. Both
 * at magnification and at box reduction. Catches the clip's far edge
 * ignored, the sampling shifted by the clip, a column past the right
 * edge written, the mask's hull taken after its clamp. */
static void check_clip(void)
{
    const int W = 30, H = 24, PAD = 40;
    rmgui_fb_t src = {0}, base = {0}, big = {0}, whole = {0}, clipped = {0};
    alloc_fb(&src, 45, 37);
    alloc_fb(&base, W, H);
    alloc_fb(&big, W + 2 * PAD, H + 2 * PAD);
    alloc_fb(&whole, W, H);
    alloc_fb(&clipped, W, H);
    rng = 0xC11Fu;
    noise(&src);
    ground(&base);
    const rmgui_rect_t rects[] = {
        rect(-9, 4, 25, 15),   rect(14, 3, 25, 15),  rect(3, -8, 20, 17),
        rect(4, 12, 20, 17),   rect(-7, -6, 21, 16), rect(18, 14, 21, 16),
        rect(-4, -5, 40, 33),  rect(2, 3, 8, 6),     rect(-12, 2, 55, 20)};
    const rmgui_rect_t clips[] = {rect(5, -3, 40, 40), rect(-3, 4, 20, 40),
                                  rect(-3, -3, 40, 11), rect(-3, 9, 40, 40),
                                  rect(12, 10, 1, 1),  rect(6, 5, 13, 9),
                                  rect(-50, -50, 200, 200)};
    for (int kind = 0; kind < 2; ++kind)
        for (size_t r = 0; r < sizeof rects / sizeof rects[0]; ++r) {
            char detail[96];
            rmgui_rect_t to = rects[r];
            copy_fb(&whole, &base);
            ground(&big);
            for (int y = 0; y < H; ++y)
                memcpy(at(&big, PAD, PAD + y), at(&base, 0, y), (size_t)W * 4);
            blit((blit_t)kind, &whole, &src, to, EVERYWHERE);
            blit((blit_t)kind, &big, &src, rect(to.x + PAD, to.y + PAD, to.w, to.h),
                 EVERYWHERE);
            snprintf(detail, sizeof detail, "%s rect %zu across the fb edge",
                     kind ? "masked" : "filtered", r);
            expect(window_equal(&big, PAD, PAD, &whole), "fb-clip", detail);
            for (size_t c = 0; c < sizeof clips / sizeof clips[0]; ++c) {
                copy_fb(&clipped, &base);
                blit((blit_t)kind, &clipped, &src, to, clips[c]);
                int ok = 1;
                for (int y = 0; y < H; ++y)
                    for (int x = 0; x < W; ++x) {
                        const rmgui_fb_t *want = inside(clips[c], x, y) ? &whole : &base;
                        ok = ok && memcmp(at(&clipped, x, y), at(want, x, y), 4) == 0;
                    }
                snprintf(detail, sizeof detail, "%s rect %zu clip %zu",
                         kind ? "masked" : "filtered", r, c);
                expect(ok, "fb-clip", detail);
            }
        }
    rmgui_fb_free(&src);
    rmgui_fb_free(&base);
    rmgui_fb_free(&big);
    rmgui_fb_free(&whole);
    rmgui_fb_free(&clipped);
}

/* A white, opaque 1x1 source: the masked blit then paints the mask's
 * coverage exactly as a white rmgui_draw_aa_* shape paints its own. */
static rmgui_fb_t white_px;

/* fb-mask-disc: a square mask with a radius of at least half its side
 * paints the bytes rmgui_draw_aa_disc paints for the inscribed circle, for
 * odd and even sides (half-pixel centres), off every fb edge and clipped;
 * a rounded rect's corner square paints the bytes of the disc about that
 * corner and its middle is fully covered; radius 0 covers the whole
 * rect. Catches the radius rounded to whole pixels, a disc sampled at the
 * wrong offset, a corner disc at the wrong centre, a mask not hulled. */
static void check_mask_disc(void)
{
    rmgui_fb_t a = {0}, b = {0};
    alloc_fb(&a, 48, 40);
    alloc_fb(&b, 48, 40);
    const rmgui_color_t black = {0, 0, 0, 255};
    int ok = 1;
    char detail[96] = "";
    for (int side = 1; side <= 44 && ok; ++side) {
        int x = (side * 7) % 23 - 6, y = (side * 5) % 19 - 4;
        rmgui_rect_t clip = side % 3 == 0 ? rect(5, 3, 30, 22) : EVERYWHERE;
        rmgui_fb_clear(&a, black);
        rmgui_fb_clear(&b, black);
        masked(&a, &white_px, rect(0, 0, 1, 1), EVERYWHERE, clip, rect(x, y, side, side),
               side % 2 ? 1000 : side / 2, WHITE);
        rmgui_draw_point_t centre = {x * ONE + side * (ONE / 2), y * ONE + side * (ONE / 2)};
        rmgui_draw_aa_disc(&b, clip, centre, side * (ONE / 2), WHITE, RMGUI_DRAW_MODE_OVER);
        ok = equal_fb(&a, &b);
        snprintf(detail, sizeof detail, "circle of side %d at (%d,%d)", side, x, y);
    }
    expect(ok, "fb-mask-disc", detail);

    /* A 34x22 rect of radius 7 at (5, 9): each corner square is the disc
     * about its corner, the band between fully covered. */
    const int X = 5, Y = 9, W = 34, H = 22, R = 7;
    rmgui_fb_clear(&a, black);
    masked(&a, &white_px, rect(0, 0, 1, 1), rect(X, Y, W, H), EVERYWHERE, rect(X, Y, W, H),
           R, WHITE);
    for (int corner = 0; corner < 4; ++corner) {
        int cx = corner & 1 ? X + W - R : X + R, cy = corner & 2 ? Y + H - R : Y + R;
        rmgui_rect_t square = rect(corner & 1 ? cx : X, corner & 2 ? cy : Y, R, R);
        rmgui_fb_clear(&b, black);
        rmgui_draw_aa_disc(&b, square, (rmgui_draw_point_t){cx * ONE, cy * ONE}, R * ONE,
                           WHITE, RMGUI_DRAW_MODE_OVER);
        ok = 1;
        for (int y = square.y; y < square.y + R; ++y)
            ok = ok && memcmp(at(&a, square.x, y), at(&b, square.x, y), (size_t)R * 4) == 0;
        snprintf(detail, sizeof detail, "rounded rect corner %d", corner);
        expect(ok, "fb-mask-disc", detail);
    }
    ok = 1;
    for (int y = Y; y < Y + H; ++y)
        for (int x = X; x < X + W; ++x)
            if ((x >= X + R && x < X + W - R) || (y >= Y + R && y < Y + H - R))
                ok = ok && same_color(pixel(&a, x, y), WHITE);
            else if (!inside(rect(X, Y, W, H), x, y))
                ok = ok && same_color(pixel(&a, x, y), black);
    expect(ok, "fb-mask-disc", "rounded rect band");
    rmgui_fb_clear(&a, black);
    masked(&a, &white_px, rect(0, 0, 1, 1), EVERYWHERE, EVERYWHERE, rect(3, 4, 20, 11), 0,
           WHITE);
    ok = 1;
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 48; ++x)
            ok = ok && same_color(pixel(&a, x, y),
                                  inside(rect(3, 4, 20, 11), x, y) ? WHITE : black);
    expect(ok, "fb-mask-disc", "radius 0");
    rmgui_fb_free(&a);
    rmgui_fb_free(&b);
}

/* draw.h's straight-over rule: c.rgb at coverage c.a over `under`. */
static rmgui_color_t over(rmgui_color_t under, rmgui_color_t c)
{
    return rmgui_draw_blend(under, c);
}

/* round(a * b / 255), halves up (no halves arise). */
static uint8_t mul255(unsigned a, unsigned b)
{
    return (uint8_t)((a * b + 127) / 255);
}

/* fb-source-alpha: at 1:1 with radius 0 the masked blit is draw.h's
 * straight-over blend of every source pixel at its own alpha; resampled,
 * it blends the pixel rmgui_fb_blit_filtered makes; a transparent
 * neighbour lowers alpha but never tints the colour. Catches source alpha
 * ignored (an opaque copy), colours averaged without alpha weights. */
static void check_source_alpha(void)
{
    rmgui_fb_t src = {0}, dst = {0}, copy = {0}, want = {0};
    alloc_fb(&src, 32, 24);
    alloc_fb(&dst, 32, 24);
    alloc_fb(&copy, 32, 24);
    alloc_fb(&want, 32, 24);
    rng = 0xA1FAu;
    noise(&src);
    ground(&dst);
    ground(&want);
    masked(&dst, &src, rect(0, 0, 32, 24), rect(0, 0, 32, 24), EVERYWHERE,
           rect(0, 0, 32, 24), 0, WHITE);
    int ok = 1;
    for (int y = 0; y < 24; ++y)
        for (int x = 0; x < 32; ++x)
            ok = ok && same_color(pixel(&dst, x, y), over(pixel(&want, x, y), pixel(&src, x, y)));
    expect(ok, "fb-source-alpha", "1:1 is the straight-over blend");

    const rmgui_rect_t sr = rect(2, 1, 29, 22), to = rect(1, 2, 17, 21);
    ground(&dst);
    rmgui_fb_clear(&copy, (rmgui_color_t){0, 0, 0, 0});
    rmgui_fb_blit_filtered(&copy, &src, sr, to, EVERYWHERE);
    masked(&dst, &src, sr, to, EVERYWHERE, to, 0, WHITE);
    ok = 1;
    for (int y = to.y; y < to.y + to.h; ++y)
        for (int x = to.x; x < to.x + to.w; ++x)
            ok = ok && same_color(pixel(&dst, x, y), over(pixel(&want, x, y), pixel(&copy, x, y)));
    expect(ok, "fb-source-alpha", "resampled: the blend of the filtered pixel");

    rmgui_fb_t pair = {0};
    alloc_fb(&pair, 2, 2);
    const uint8_t red[4] = {255, 0, 0, 255}, clear_green[4] = {0, 255, 0, 0};
    for (int y = 0; y < 2; ++y) {
        memcpy(at(&pair, 0, y), red, 4);
        memcpy(at(&pair, 1, y), clear_green, 4);
    }
    rmgui_fb_blit_filtered(&copy, &pair, rect(0, 0, 2, 2), rect(0, 0, 8, 2), EVERYWHERE);
    rmgui_fb_blit_filtered(&copy, &pair, rect(0, 0, 2, 2), rect(0, 5, 1, 1), EVERYWHERE);
    ok = 1;
    for (int x = 0; x < 8; ++x) {
        rmgui_color_t c = pixel(&copy, x, 0);
        ok = ok && (c.a == 0 || (c.r == 255 && c.g == 0 && c.b == 0));
        ok = ok && (x == 0 || c.a <= pixel(&copy, x - 1, 0).a);
    }
    ok = ok && pixel(&copy, 0, 0).a == 255 && pixel(&copy, 7, 0).a == 0;
    ok = ok && same_color(pixel(&copy, 0, 5), (rmgui_color_t){255, 0, 0, 128});
    expect(ok, "fb-source-alpha", "a transparent neighbour does not tint");
    rmgui_fb_free(&pair);
    rmgui_fb_free(&src);
    rmgui_fb_free(&dst);
    rmgui_fb_free(&copy);
    rmgui_fb_free(&want);
}

/* fb-opacity: tint.a scales the source alpha (round(a*tint.a/255)) and
 * tint.rgb its colour before the blend; a transparent source pixel stays
 * transparent under any tint; tint.a == 0 paints nothing; opacity and
 * partial coverage compose. Catches the opacity ignored or applied to the
 * colour, the tint applied to the destination. */
static void check_opacity(void)
{
    rmgui_fb_t src = {0}, dst = {0}, want = {0};
    alloc_fb(&src, 20, 16);
    alloc_fb(&dst, 20, 16);
    alloc_fb(&want, 20, 16);
    rng = 0x0FAC17u;
    noise(&src);
    static const rmgui_color_t TINTS[] = {{255, 255, 255, 128}, {128, 255, 0, 255},
                                          {40, 200, 90, 77},    {255, 255, 255, 1}};
    for (size_t t = 0; t < sizeof TINTS / sizeof TINTS[0]; ++t) {
        rmgui_color_t tint = TINTS[t];
        ground(&dst);
        ground(&want);
        masked(&dst, &src, rect(0, 0, 20, 16), rect(0, 0, 20, 16), EVERYWHERE,
               rect(0, 0, 20, 16), 0, tint);
        int ok = 1;
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 20; ++x) {
                rmgui_color_t s = pixel(&src, x, y);
                rmgui_color_t t2 = {mul255(s.r, tint.r), mul255(s.g, tint.g),
                                    mul255(s.b, tint.b), mul255(s.a, tint.a)};
                rmgui_color_t w = t2.a == 0 ? pixel(&want, x, y) : over(pixel(&want, x, y), t2);
                ok = ok && same_color(pixel(&dst, x, y), w);
            }
        char detail[64];
        snprintf(detail, sizeof detail, "tint %d,%d,%d,%d", tint.r, tint.g, tint.b, tint.a);
        expect(ok, "fb-opacity", detail);
    }
    /* Half opacity over a circle's edge: alpha (128 * c + 128) / 256. */
    rmgui_fb_t a = {0}, b = {0};
    alloc_fb(&a, 24, 24);
    alloc_fb(&b, 24, 24);
    rmgui_fb_clear(&a, (rmgui_color_t){0, 0, 0, 255});
    rmgui_fb_clear(&b, (rmgui_color_t){0, 0, 0, 255});
    masked(&a, &white_px, rect(0, 0, 1, 1), EVERYWHERE, EVERYWHERE, rect(2, 3, 19, 19), 99,
           (rmgui_color_t){255, 255, 255, 128});
    rmgui_draw_aa_disc(&b, EVERYWHERE, (rmgui_draw_point_t){2 * ONE + 19 * ONE / 2,
                                                            3 * ONE + 19 * ONE / 2},
                       19 * ONE / 2, (rmgui_color_t){255, 255, 255, 128}, RMGUI_DRAW_MODE_OVER);
    expect(equal_fb(&a, &b), "fb-opacity", "half opacity over an anti-aliased edge");
    rmgui_fb_free(&a);
    rmgui_fb_free(&b);
    rmgui_fb_free(&src);
    rmgui_fb_free(&dst);
    rmgui_fb_free(&want);
}

/* fb-large: rects, clips and masks at the ends of int paint only their
 * visible part, and a mask whose corners lie far outside the fb covers it
 * wholly; the sanitizer build sees no overflow. Catches a Q8 position
 * formed in 32 bits, a far corner disc rasterized about the origin. */
static void check_large(void)
{
    rmgui_fb_t dst = {0}, want = {0};
    alloc_fb(&dst, 16, 12);
    alloc_fb(&want, 16, 12);
    const rmgui_rect_t far = rect(-(1 << 30), -(1 << 30), 2147483647, 2147483647);
    rmgui_fb_clear(&dst, (rmgui_color_t){0, 0, 0, 255});
    masked(&dst, &white_px, rect(0, 0, 1, 1), far, far, far, 1 << 30, WHITE);
    rmgui_fb_clear(&want, WHITE);
    expect(equal_fb(&dst, &want), "fb-large", "a far rounded mask");
    rmgui_fb_clear(&dst, (rmgui_color_t){0, 0, 0, 255});
    rmgui_fb_blit_filtered(&dst, &white_px, rect(0, 0, 1, 1), far, far);
    expect(equal_fb(&dst, &want), "fb-large", "a far rect");
    rmgui_fb_t src = {0};
    alloc_fb(&src, 64, 64);
    rng = 0x1A26Eu;
    noise(&src);
    rmgui_fb_blit_filtered(&dst, &src, rect(0, 0, 64, 64),
                           rect(2147483647 - 40, 3, 2147483647, 5), EVERYWHERE);
    masked(&dst, &src, rect(0, 0, 64, 64), rect(-2147483647 - 1, -2147483647 - 1, 2147483647, 2147483647),
           EVERYWHERE, rect(-2147483647 - 1, -5, 2147483647, 30), 2147483647, WHITE);
    rmgui_fb_free(&src);
    rmgui_fb_free(&dst);
    rmgui_fb_free(&want);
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

/* A noise source resampled at every regime and composited through
 * circles and rounded rects with tints and clips over a 160x120 ground. */
static int print_digest(void)
{
    rmgui_fb_t src = {0}, fb = {0};
    alloc_fb(&src, 97, 83);
    alloc_fb(&fb, 160, 120);
    rng = 0x9E3779B9u;
    noise(&src);
    ground(&fb);
    /* Every random value is drawn by its own statement, so every target
     * draws them in one order. */
    for (int i = 0; i < 48; ++i) {
        int sw = in_range(1, 97), sh = in_range(1, 83);
        int sx = in_range(0, 97 - sw), sy = in_range(0, 83 - sh);
        int tx = in_range(-20, 150), ty = in_range(-20, 110);
        int tw = in_range(1, 200), th = in_range(1, 160);
        rmgui_rect_t sr = rect(sx, sy, sw, sh), to = rect(tx, ty, tw, th);
        rmgui_rect_t clip = i % 3 ? EVERYWHERE : rect(13, 9, 121, 87);
        if (i % 2 == 0) {
            rmgui_fb_blit_filtered(&fb, &src, sr, to, clip);
            continue;
        }
        uint8_t r = (uint8_t)next(), g = (uint8_t)next(), b = (uint8_t)next();
        uint8_t a = (uint8_t)(next() | 1);
        int mx = in_range(-5, 5), my = in_range(-5, 5), radius = in_range(0, 90);
        masked(&fb, &src, sr, to, clip, rect(tx + mx, ty + my, tw, th), radius,
               (rmgui_color_t){r, g, b, a});
    }
    hash_fb(&fb);
    rmgui_fb_free(&src);
    rmgui_fb_free(&fb);
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

int main(int argc, char **argv)
{
    fnv = 2166136261u;
    alloc_fb(&white_px, 1, 1);
    rmgui_fb_clear(&white_px, WHITE);
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) {
        rmgui_fb_free(&white_px);
        return print_digest();
    }
    if (argc != 1) {
        fprintf(stderr, "usage: test-fb_blit [--digest]\n");
        return 2;
    }
    check_reference();
    check_identity();
    check_degenerate();
    check_clip();
    check_mask_disc();
    check_source_alpha();
    check_opacity();
    check_large();
    rmgui_fb_free(&white_px);
    if (failures != 0) {
        printf("fb_blit: %d FAILED\n", failures);
        return 1;
    }
    printf("fb_blit: PASS\n");
    return 0;
}
