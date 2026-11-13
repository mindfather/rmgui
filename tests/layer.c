/*
 * The layer.h contract, through the installed headers and the link contract
 * only. Each check names the invariant it holds and, in its comment, the
 * wrong implementation that breaks it. The element painted through every
 * layer is rmgui_button_paint with a translucent face, over an opaque
 * vertical gradient.
 *
 * usage: test-layer FONT            run every check; exit 1 on any failure
 *        test-layer --digest FONT   print digest=<fnv-1a 32, 8 hex digits> of
 *                                   a fixed layered scene; the line must be
 *                                   equal on every target
 */
#include "rmgui/rmgui.h"
#include "rmgui/layer.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ONE RMGUI_MOTION_ONE
#define HALF (RMGUI_MOTION_ONE / 2)
#define W 320
#define H 240
#define CARD_W 150
#define CARD_H 90
/* The largest mask region of the card: every blur up to the maximum. */
#define MASK_BYTES ((CARD_W + 6 * RMGUI_LAYER_BLUR_MAX) * (CARD_H + 6 * RMGUI_LAYER_BLUR_MAX))

static int failures;
static rmgui_font_t g_font;
static unsigned char *g_font_bytes;
static rmgui_style_resolved_t g_rs;
static rmgui_fb_t g_dst, g_expect, g_saved;

static const rmgui_rect_t CARD = {60, 50, CARD_W, CARD_H};
static const rmgui_rect_t FULL = {0, 0, W, H};
static const rmgui_layer_shadow_t SHADOW = {10, 14, 8, 6, {0, 0, 0, 110}, RMGUI_DRAW_MODE_OVER};
static const rmgui_layer_shadow_t GLOW = {0, 0, 8, 8, {255, 200, 120, 140}, RMGUI_DRAW_MODE_ADD};

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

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

static rmgui_layer_transform_t identity(void)
{
    const rmgui_layer_transform_t t = RMGUI_LAYER_IDENTITY;
    return t;
}

/* A lifted card: sub-pixel offset, scale 1.053, a small
 * clockwise sway about an off-centre pivot. */
static rmgui_layer_transform_t lift(void)
{
    rmgui_layer_transform_t t = RMGUI_LAYER_IDENTITY;
    t.offset_x_q16 = 3 * ONE + 21000;
    t.offset_y_q16 = -6 * ONE;
    t.scale_x_q16 = t.scale_y_q16 = 69000;
    t.rotation_turns_q16 = 1234;
    t.pivot_x_q16 = 20 * ONE;
    t.pivot_y_q16 = -10 * ONE;
    return t;
}

static void background(rmgui_fb_t *fb)
{
    const rmgui_draw_vgrad_stop_t stops[3] = {
        {0, {30, 60, 120, 255}}, {H / 2, {200, 120, 40, 255}}, {H - 1, {20, 160, 90, 255}}};
    rmgui_draw_vgrad(fb, (rmgui_rect_t){0, 0, fb->width, fb->height}, stops, 3);
}

static void paint_card(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip)
{
    rmgui_button_paint(fb, &g_font, &g_rs, rect, clip, "Lift me");
}

/* begin, the card's painter, end; returns begin's result. */
static int layered(rmgui_layer_t *layer, rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                   const rmgui_layer_transform_t *t, const rmgui_layer_shadow_t *s)
{
    rmgui_layer_target_t out;
    int rc = rmgui_layer_begin(layer, fb, rect, clip, t, s, &out);
    if (rc == 0) {
        paint_card(out.fb, out.rect, out.clip);
        rmgui_layer_end(layer);
    }
    return rc;
}

static size_t fb_bytes(const rmgui_fb_t *fb)
{
    return (size_t)fb->width * (size_t)fb->height * 4u;
}

static int fb_equal(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    return a->width == b->width && a->height == b->height &&
           memcmp(a->pixels, b->pixels, fb_bytes(a)) == 0;
}

static void save(const rmgui_fb_t *fb)
{
    memcpy(g_saved.pixels, fb->pixels, fb_bytes(fb));
}

static int zero_bytes(const void *p, size_t n)
{
    const unsigned char *b = (const unsigned char *)p;
    for (size_t i = 0; i < n; ++i)
        if (b[i] != 0)
            return 0;
    return 1;
}

/* ------------------------------------------------------------ direct path */

/* Identity through begin/painter/end equals plain painting, byte for byte,
 * on an all-zero (never allocated) layer and on an allocated one, clipped
 * and unclipped. Catches identity routed through the premultiplied surface
 * (it differs by up to 2 per channel) or a direct path that needs memory. */
static void check_identity(void)
{
    rmgui_layer_t zero, big;
    rmgui_layer_transform_t t = identity();
    const rmgui_rect_t clips[2] = {FULL, {80, 40, 90, 70}};
    memset(&zero, 0, sizeof zero);
    memset(&big, 0, sizeof big);
    if (rmgui_layer_alloc(&big, 200, 120, 100) != 0) {
        expect(0, "identity: alloc", "200x120 refused");
        return;
    }
    for (int c = 0; c < 2; ++c) {
        background(&g_expect);
        paint_card(&g_expect, CARD, clips[c]);
        background(&g_dst);
        expect(layered(&zero, &g_dst, CARD, clips[c], &t, NULL) == 0 &&
                   fb_equal(&g_dst, &g_expect),
               "identity on an all-zero layer equals plain paint", c ? "clipped" : "full");
        background(&g_dst);
        expect(layered(&big, &g_dst, CARD, clips[c], &t, NULL) == 0 &&
                   fb_equal(&g_dst, &g_expect),
               "identity on an allocated layer equals plain paint", c ? "clipped" : "full");
    }
    rmgui_layer_free(&big);
}

/* A whole-pixel offset equals plain painting at the moved rect, and so do
 * rotations by whole turns in either direction. Catches an offset applied
 * with the wrong sign or scale, or a rotation that does not wrap. */
static void check_whole_pixel_offset(void)
{
    rmgui_layer_t zero;
    const int32_t turns[3] = {0, ONE, -3 * ONE};
    memset(&zero, 0, sizeof zero);
    background(&g_expect);
    paint_card(&g_expect, (rmgui_rect_t){CARD.x + 7, CARD.y - 5, CARD.w, CARD.h}, FULL);
    for (int i = 0; i < 3; ++i) {
        rmgui_layer_transform_t t = identity();
        t.offset_x_q16 = 7 * ONE;
        t.offset_y_q16 = -5 * ONE;
        t.rotation_turns_q16 = turns[i];
        background(&g_dst);
        expect(layered(&zero, &g_dst, CARD, FULL, &t, NULL) == 0 && fb_equal(&g_dst, &g_expect),
               "a whole-pixel offset equals plain paint shifted", i ? "whole turns" : "rotation 0");
    }
}

/* On the surface path too, rotation by +1 and -1 turn is byte-equal to 0,
 * while a quarter turn differs. Catches a sine argument that overflows or
 * does not wrap, or a rotation that is ignored. */
static void check_full_turn(void)
{
    rmgui_layer_t layer;
    rmgui_layer_transform_t t = identity();
    const int32_t turns[3] = {ONE, -ONE, 16384};
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0) {
        expect(0, "full turn: alloc", "refused");
        return;
    }
    t.scale_x_q16 = t.scale_y_q16 = 68812;
    t.opacity = 200;
    background(&g_expect);
    expect(layered(&layer, &g_expect, CARD, FULL, &t, &SHADOW) == 0, "full turn: begin", "rotation 0");
    for (int i = 0; i < 3; ++i) {
        t.rotation_turns_q16 = turns[i];
        background(&g_dst);
        expect(layered(&layer, &g_dst, CARD, FULL, &t, &SHADOW) == 0, "full turn: begin", "turned");
        expect(fb_equal(&g_dst, &g_expect) == (i < 2),
               i < 2 ? "a whole turn on the surface path equals rotation 0"
                     : "a quarter turn differs from rotation 0",
               i == 0 ? "+1 turn" : i == 1 ? "-1 turn" : "+1/4 turn");
    }
    rmgui_layer_free(&layer);
}

/* Offset 0.5 px at scale 1 and rotation 0 is not the direct path: it
 * differs from offset 0 and from offset 1. Catches an offset truncated to
 * whole pixels (which would equal one of them). */
static void check_subpixel(void)
{
    rmgui_layer_t layer;
    rmgui_layer_transform_t t = identity();
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0) {
        expect(0, "subpixel: alloc", "refused");
        return;
    }
    background(&g_expect);
    paint_card(&g_expect, CARD, FULL);
    save(&g_expect);
    background(&g_expect);
    paint_card(&g_expect, (rmgui_rect_t){CARD.x + 1, CARD.y, CARD.w, CARD.h}, FULL);
    t.offset_x_q16 = HALF;
    background(&g_dst);
    expect(layered(&layer, &g_dst, CARD, FULL, &t, NULL) == 0 && !fb_equal(&g_dst, &g_saved) &&
               !fb_equal(&g_dst, &g_expect),
           "offset 0.5 px differs from offsets 0 and 1", "bilinear");
    rmgui_layer_free(&layer);
}

/* ------------------------------------------------------------ shadow mask */

/* The mask region of `layer` for rect size (w, h) and blur b. */
static size_t mask_copy(const rmgui_layer_t *layer, int w, int h, int b, uint8_t *out)
{
    size_t n = 0;
    for (int y = 0; y < h + 6 * b; ++y)
        for (int x = 0; x < w + 6 * b; ++x)
            out[n++] = layer->mask.pixels[((size_t)y * (size_t)layer->mask.width + (size_t)x) * 4u + 3];
    return n;
}

/* A mask cache hit composites identical bytes and does not rebuild: a byte
 * poked into the cached mask survives a begin with the same key, and a key
 * change rebuilds exactly what a fresh layer builds. Catches a mask rebuilt
 * every begin (the poke is erased) or never rebuilt on a key change. */
static void check_mask_cache(void)
{
    static uint8_t first[MASK_BYTES], again[MASK_BYTES], fresh[MASK_BYTES];
    rmgui_layer_t layer, other;
    rmgui_layer_transform_t t = lift();
    rmgui_layer_shadow_t round = SHADOW;
    size_t n, poke;
    memset(&layer, 0, sizeof layer);
    memset(&other, 0, sizeof other);
    if (rmgui_layer_alloc(&layer, 200, 120, 100) != 0 || rmgui_layer_alloc(&other, 200, 120, 100) != 0) {
        expect(0, "mask cache: alloc", "refused");
        rmgui_layer_free(&layer);
        return;
    }
    background(&g_expect);
    expect(layered(&layer, &g_expect, CARD, FULL, &t, &SHADOW) == 0, "mask cache: begin", "first");
    n = mask_copy(&layer, CARD.w, CARD.h, SHADOW.blur_px, first);
    background(&g_dst);
    expect(layered(&layer, &g_dst, CARD, FULL, &t, &SHADOW) == 0 && fb_equal(&g_dst, &g_expect),
           "a mask cache hit composites identical bytes", "same key twice");
    poke = ((size_t)(3 * SHADOW.blur_px + 20) * (size_t)layer.mask.width + 30) * 4u + 3;
    layer.mask.pixels[poke] ^= 0x5A;
    background(&g_dst);
    expect(layered(&layer, &g_dst, CARD, FULL, &t, &SHADOW) == 0, "mask cache: begin", "poked");
    expect(layer.mask.pixels[poke] == (uint8_t)(first[(size_t)(3 * SHADOW.blur_px + 20) * (size_t)(CARD.w + 6 * SHADOW.blur_px) + 30] ^ 0x5A),
           "a mask cache hit does not rebuild the mask", "the poked byte survived");
    round.corner_radius = 30;
    expect(layered(&layer, &g_dst, CARD, FULL, &t, &round) == 0 &&
               layered(&other, &g_dst, CARD, FULL, &t, &round) == 0,
           "mask cache: begin", "radius 30");
    mask_copy(&layer, CARD.w, CARD.h, round.blur_px, again);
    mask_copy(&other, CARD.w, CARD.h, round.blur_px, fresh);
    expect(memcmp(again, fresh, n) == 0 && memcmp(again, first, n) != 0,
           "a key change rebuilds the mask a fresh layer builds", "radius 8 -> 30");
    expect(layered(&layer, &g_dst, CARD, FULL, &t, &SHADOW) == 0, "mask cache: begin", "back");
    mask_copy(&layer, CARD.w, CARD.h, SHADOW.blur_px, again);
    expect(memcmp(again, first, n) == 0, "returning to a key rebuilds it unpoked", "radius 30 -> 8");
    rmgui_layer_free(&layer);
    rmgui_layer_free(&other);
}

/* The mask alpha of `layer` at region pixel (x, y). */
static int mask_at(const rmgui_layer_t *layer, int x, int y)
{
    return layer->mask.pixels[((size_t)y * (size_t)layer->mask.width + (size_t)x) * 4u + 3];
}

/* floor(sqrt(v)), v >= 0. */
static int64_t isqrt64(int64_t v)
{
    int64_t lo = 0, hi = 3037000499;
    while (lo < hi) {
        int64_t mid = lo + (hi - lo + 1) / 2;
        if (mid * mid <= v)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

/* The mask at half-integer distance j + 1/2 px from the card's left edge
 * along its middle row (j < 0: inside). */
static int edge_profile(const rmgui_layer_t *layer, int b, int j)
{
    return mask_at(layer, 3 * b - 1 - j, 3 * b + CARD.h / 2);
}

/*
 * Checks the cached mask of a shadow of blur b >= 4 and corner radius r on
 * the card. Along the middle row, the profile is symmetric about the edge
 * (pixels at +-d sum to 255 within 1), nonincreasing outward, and at most
 * 1 at the margin's outer ring (d = 3b - 1/2). Along the top-left corner's
 * diagonal, every pixel outside the corner at distance d < 3b - 1/2 from
 * its arc reads the row profile linearly interpolated at d, within 1 LSB
 * (from b = 4 the profile's curvature keeps that interpolation within half
 * an LSB). Returns the number of corner pixels compared; 0 on a failed
 * begin.
 */
static int check_falloff_shape(rmgui_layer_t *layer, int b, int r, const char *name)
{
    rmgui_layer_shadow_t s = SHADOW;
    rmgui_layer_transform_t t = identity();
    int m = 3 * b, symmetric = 1, monotone = 1, corner = 1, samples = 0;
    s.blur_px = b;
    s.corner_radius = r;
    background(&g_dst);
    if (layered(layer, &g_dst, CARD, FULL, &t, &s) != 0) {
        expect(0, "mask falloff: begin", name);
        return 0;
    }
    for (int k = 0; k < m; ++k) {
        int sum = edge_profile(layer, b, k) + edge_profile(layer, b, -k - 1);
        symmetric &= sum >= 254 && sum <= 256;
        if (k + 1 < m)
            monotone &= edge_profile(layer, b, k + 1) <= edge_profile(layer, b, k);
    }
    for (int i = 0; i < m + r; ++i) {
        int64_t a = 2 * (int64_t)(m + r) - (2 * i + 1);
        int64_t d_q10 = isqrt64(a * a * ((int64_t)1 << 19)) - (int64_t)r * 1024;
        if (d_q10 <= 0 || d_q10 >= (int64_t)m * 1024 - 512)
            continue;
        int64_t e = d_q10 - 512, j = e >= 0 ? e / 1024 : -1, frac = e - j * 1024;
        int64_t lo = edge_profile(layer, b, (int)j), hi = edge_profile(layer, b, (int)j + 1);
        int64_t want_q10 = lo * 1024 + (hi - lo) * frac;
        int64_t got_q10 = (int64_t)mask_at(layer, i, i) * 1024;
        corner &= got_q10 - want_q10 <= 1024 && want_q10 - got_q10 <= 1024;
        ++samples;
    }
    expect(symmetric, "the falloff is symmetric about the edge", name);
    expect(monotone, "the falloff never brightens outward", name);
    expect(edge_profile(layer, b, m - 1) <= 1, "the falloff has run out at the margin", name);
    expect(corner, "a corner's halo equals an edge's at the same distance", name);
    return samples;
}

/*
 * The shadow mask is the rounded fill at blur 0 and, at blur 4, 8 and 16,
 * for a square corner and a radius-30 corner, a function of the distance
 * from the rounded rect alone (see check_falloff_shape), compared at 3 or
 * more corner distances each. Catches the separable box blur (a corner
 * reads about half an edge's value at one distance), a distance off by half
 * a pixel (the symmetric pair misses 255), a falloff longer than the 3b
 * margin (a lit outer ring), and a blur-0 mask that is not the fill.
 */
static void check_mask_falloff(void)
{
    static uint8_t got[MASK_BYTES], want[MASK_BYTES];
    static const int blurs[3] = {4, 8, 16}, radii[2] = {0, 30};
    static const char *names[3][2] = {{"b=4 square", "b=4 r=30"}, {"b=8 square", "b=8 r=30"},
                                      {"b=16 square", "b=16 r=30"}};
    rmgui_layer_t layer;
    rmgui_fb_t shape = {0, 0, NULL};
    rmgui_layer_transform_t t = lift();
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0 ||
        rmgui_fb_alloc(&shape, CARD.w, CARD.h) != 0) {
        expect(0, "mask falloff: alloc", "refused");
        rmgui_layer_free(&layer);
        return;
    }
    rmgui_draw_fill_rounded(&shape, (rmgui_rect_t){0, 0, CARD.w, CARD.h}, SHADOW.corner_radius,
                            (rmgui_color_t){255, 255, 255, 255});
    for (size_t p = 0; p < (size_t)CARD.w * (size_t)CARD.h; ++p)
        want[p] = shape.pixels[p * 4u + 3];
    rmgui_fb_free(&shape);
    rmgui_layer_shadow_t sharp = SHADOW;
    sharp.blur_px = 0;
    background(&g_dst);
    expect(layered(&layer, &g_dst, CARD, FULL, &t, &sharp) == 0, "mask falloff: begin", "b=0");
    size_t n = mask_copy(&layer, CARD.w, CARD.h, 0, got);
    expect(memcmp(got, want, n) == 0, "the blur-0 mask is the rounded fill", "b=0");
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 2; ++k)
            expect(check_falloff_shape(&layer, blurs[i], radii[k], names[i][k]) >= 3,
                   "the corner is compared at 3 or more distances", names[i][k]);
    rmgui_layer_free(&layer);
}

/*
 * A glow's mask is the shadow's falloff outside the face and 0 on every
 * pixel rmgui_draw_fill_rounded covers; so at identity, under the card's
 * translucent face, no pixel of that fill differs from an unglowed paint,
 * and pixels beside the face are lit. Catches a glow cast from the full
 * falloff (it tints the face and its text through the translucency), and a
 * hole wider than the fill (the rect's corners outside a rounded face stay
 * dark).
 */
static void check_glow_hollow(void)
{
    static uint8_t shadow_mask[MASK_BYTES], glow_mask[MASK_BYTES];
    rmgui_layer_t layer;
    rmgui_fb_t shape = {0, 0, NULL};
    rmgui_layer_transform_t id = identity();
    rmgui_layer_shadow_t over = GLOW;
    int b = GLOW.blur_px, m = 3 * b, mw = CARD.w + 6 * b, hollow = 1, face_same = 1, lit = 0;
    over.mode = RMGUI_DRAW_MODE_OVER;
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0 ||
        rmgui_fb_alloc(&shape, mw, CARD.h + 6 * b) != 0) {
        expect(0, "glow hollow: alloc", "refused");
        rmgui_layer_free(&layer);
        return;
    }
    rmgui_draw_fill_rounded(&shape, (rmgui_rect_t){m, m, CARD.w, CARD.h}, GLOW.corner_radius,
                            (rmgui_color_t){255, 255, 255, 255});
    background(&g_expect);
    expect(layered(&layer, &g_expect, CARD, FULL, &id, &over) == 0, "glow hollow: begin", "over");
    size_t n = mask_copy(&layer, CARD.w, CARD.h, b, shadow_mask);
    background(&g_expect);
    expect(layered(&layer, &g_expect, CARD, FULL, &id, NULL) == 0, "glow hollow: begin", "plain");
    background(&g_dst);
    expect(layered(&layer, &g_dst, CARD, FULL, &id, &GLOW) == 0, "glow hollow: begin", "glow");
    mask_copy(&layer, CARD.w, CARD.h, b, glow_mask);
    for (size_t p = 0; p < n; ++p)
        hollow &= glow_mask[p] == (shape.pixels[p * 4u + 3] != 0 ? 0 : shadow_mask[p]);
    for (int y = 0; y < CARD.h + 6 * b; ++y)
        for (int x = 0; x < mw; ++x) {
            size_t at = ((size_t)(CARD.y - m + y) * W + (size_t)(CARD.x - m + x)) * 4u;
            int differs = memcmp(g_dst.pixels + at, g_expect.pixels + at, 4) != 0;
            if (shape.pixels[((size_t)y * (size_t)mw + (size_t)x) * 4u + 3] != 0)
                face_same &= !differs;
            else
                lit |= differs;
        }
    expect(hollow, "a glow's mask is the falloff with the fill cut out", "");
    expect(face_same && lit, "a glow leaves the face's pixels as an unglowed paint", "translucent face");
    rmgui_fb_free(&shape);
    rmgui_layer_free(&layer);
}

/* ------------------------------------------------------------ refusals */

/* A failed allocation leaves the layer all-zero, and begin/end through it
 * leave the destination untouched: on the surface path, and for a shadow
 * at identity. Catches a half-assigned layer after a failed alloc, or a
 * begin that paints before discovering it has no surface. */
static void check_failed_alloc(void)
{
    rmgui_layer_t layer;
    rmgui_layer_transform_t t = lift();
    rmgui_layer_transform_t id = identity();
    rmgui_layer_target_t out;
    memset(&layer, 0, sizeof layer);
    expect(rmgui_layer_alloc(NULL, 10, 10, 100) == -1, "alloc refuses NULL", "NULL");
    expect(rmgui_layer_alloc(&layer, 0, 10, 100) == -1 &&
               rmgui_layer_alloc(&layer, 10, RMGUI_LAYER_MAX_PX + 1, 100) == -1 &&
               zero_bytes(&layer, sizeof layer),
           "a refused alloc leaves the layer all-zero", "sizes 0 and MAX+1");
    background(&g_dst);
    save(&g_dst);
    expect(rmgui_layer_begin(&layer, &g_dst, CARD, FULL, &t, NULL, &out) == -1,
           "begin on a failed alloc refuses the surface path", "lift");
    rmgui_layer_end(&layer);
    expect(rmgui_layer_begin(&layer, &g_dst, CARD, FULL, &id, &SHADOW, &out) == -1,
           "begin on a failed alloc refuses a shadow", "identity");
    rmgui_layer_end(&layer);
    expect(fb_equal(&g_dst, &g_saved) && zero_bytes(&layer, sizeof layer),
           "begin/end after a failed alloc leave dst and layer untouched", "both refusals");
    if (rmgui_layer_alloc(&layer, 40, 30, 100) != 0) {
        expect(0, "failed alloc: alloc", "40x30");
        return;
    }
    rmgui_layer_t before;
    memcpy(&before, &layer, sizeof layer);
    expect(rmgui_layer_alloc(&layer, 50, 50, 100) == -1 && memcmp(&before, &layer, sizeof layer) == 0,
           "a second alloc refuses and changes nothing", "already allocated");
    rmgui_layer_free(&layer);
    expect(zero_bytes(&layer, sizeof layer), "free zero-fills the layer", "after alloc");
    rmgui_layer_free(&layer);
    rmgui_layer_free(NULL);
    rmgui_layer_end(NULL);
}

/* At 200% a 1500px surface and 24px blur fit; at 100% neither does.
 * Invalid percent and oversize refusals leave both allocated and zero
 * layers untouched. The 400% bound is checked without allocating 141 MiB. */
static void check_scale_limits(void)
{
    rmgui_layer_t layer = {0}, direct = {0}, before;
    rmgui_layer_target_t out;
    rmgui_layer_transform_t t = lift(), id = identity();
    rmgui_layer_shadow_t blur = SHADOW;
    rmgui_rect_t large = {0, 0, 1500, 500};
    blur.blur_px = 24;
    expect(rmgui_layer_alloc(&layer, 1500, 500, 100) == -1 &&
               rmgui_layer_alloc(&layer, 10, 10, 0) == -1 &&
               rmgui_layer_alloc(&layer, 10, 10, 401) == -1 &&
               zero_bytes(&layer, sizeof layer),
           "100% rejects 1500x500; invalid percents leave zero layer intact", "100, 0, 401");
    expect(rmgui_layer_bounds(large, &t, NULL, 100).w > 0 &&
               rmgui_layer_bounds((rmgui_rect_t){0, 0, RMGUI_LAYER_SOURCE_MAX_PX + 1, 1}, &t, NULL,
                                  100).w == 0 &&
               rmgui_layer_bounds(large, &t, &blur, 200).w > 0 &&
               rmgui_layer_bounds(CARD, &id, &blur, 100).w == 0 &&
               rmgui_layer_bounds(CARD, &id, &blur, 200).w > 0 &&
               rmgui_layer_bounds(CARD, &id, NULL, 0).w == 0 &&
               rmgui_layer_bounds(CARD, &id, NULL, 401).w == 0,
           "bounds follow the source extent, blur and percent limits", "100 vs 200, 0, 401");
    expect(rmgui_layer_begin(&direct, &g_dst, large, FULL, &id, NULL, &out) == 0 &&
               out.fb == &g_dst && out.rect.w == large.w,
           "unallocated direct painting permits oversized rects", "1500x500");
    rmgui_layer_end(&direct);
    if (rmgui_layer_alloc(&layer, 1500, 500, 200) != 0) {
        expect(0, "200% alloc accepts 1500x500", "allocation");
        return;
    }
    expect(layer.scale_percent == 200 && layer.surface.width == 1500 &&
               layer.mask.width == 1500 + 6 * 32 && layer.mask.height == 500 + 6 * 32,
           "200% surface and mask have bounded scaled geometry", "1500x500; blur limit 32");
    memcpy(&before, &layer, sizeof layer);
    expect(rmgui_layer_alloc(&layer, 10, 10, 0) == -1 &&
               rmgui_layer_alloc(&layer, 10, 10, 401) == -1 &&
               memcmp(&before, &layer, sizeof layer) == 0,
           "invalid reallocation leaves existing layer unchanged", "0, 401");
    background(&g_dst);
    save(&g_dst);
    expect(layered(&layer, &g_dst, CARD, FULL, &id, &blur) == 0,
           "200% layer accepts 24px shadow blur", "mask built and composited");
    size_t shadow_pixel = ((size_t)(CARD.y + CARD.h / 2 + SHADOW.offset_y) * W +
                           (size_t)(CARD.x + CARD.w + 3)) * 4u;
    expect(memcmp(g_dst.pixels + shadow_pixel, g_saved.pixels + shadow_pixel, 4) != 0,
           "24px shadow visibly extends outside the element", "200%");
    rmgui_layer_free(&layer);

    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0) {
        expect(0, "100% blur check allocation", "CARD");
        return;
    }
    background(&g_dst);
    save(&g_dst);
    memcpy(&before, &layer, sizeof layer);
    expect(rmgui_layer_begin(&layer, &g_dst, CARD, FULL, &id, &blur, &out) == -1 &&
               memcmp(&before, &layer, sizeof layer) == 0 && fb_equal(&g_dst, &g_saved),
           "100% layer rejects 24px blur without mutation", "100%");
    rmgui_layer_free(&layer);

    rmgui_rect_t maximum = {0, 0, 4096, 4096};
    blur.blur_px = 64;
    expect(rmgui_layer_bounds(maximum, &t, &blur, 400).w > 0 &&
               rmgui_layer_bounds((rmgui_rect_t){0, 0, RMGUI_LAYER_SOURCE_MAX_PX, 1}, &t, &blur,
                                  400).w > 0 &&
               rmgui_layer_bounds((rmgui_rect_t){0, 0, 1, RMGUI_LAYER_SOURCE_MAX_PX + 1}, &t, NULL,
                                  400).w == 0 &&
               rmgui_layer_bounds(CARD, &id, &blur, 200).w == 0 &&
               rmgui_layer_alloc(&layer, 4097, 1, 400) == -1 &&
               zero_bytes(&layer, sizeof layer),
           "400% bounds stop at the source extent and blur 64; alloc at 4096px",
           "no maximum-size allocation");
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 400) != 0) {
        expect(0, "400% blur check allocation", "CARD");
        return;
    }
    expect(layered(&layer, &g_dst, CARD, FULL, &id, &blur) == 0,
           "400% accepts the 64px blur boundary", "mask");
    blur.blur_px = 65;
    memcpy(&before, &layer, sizeof layer);
    expect(rmgui_layer_begin(&layer, &g_dst, CARD, FULL, &id, &blur, &out) == -1 &&
               memcmp(&before, &layer, sizeof layer) == 0,
           "400% rejects blur beyond 64 without mutation", "65");
    rmgui_layer_free(&layer);

    rmgui_rect_t ten = {0, 0, 10, 10};
    blur.blur_px = 1;
    expect(rmgui_layer_bounds(ten, &t, NULL, 1).w > 0 &&
               rmgui_layer_bounds(ten, &id, &blur, 1).w == 0 &&
               rmgui_layer_alloc(&layer, 11, 10, 1) == -1 &&
               zero_bytes(&layer, sizeof layer),
           "1% rounds the alloc extent to 10px and blur limit to zero", "1%");
}

/* Every refusal returns -1 and changes neither dst nor the layer, and end
 * is then a no-op. Catches validation after mutation (a half-open layer, a
 * cleared surface, a shadow composited before the refusal). */
static void check_refusals(void)
{
    rmgui_layer_t layer, before;
    rmgui_layer_target_t out;
    rmgui_layer_transform_t bad[6];
    rmgui_layer_shadow_t shadows[4];
    const rmgui_layer_transform_t t = lift();
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0) {
        expect(0, "refusals: alloc", "refused");
        return;
    }
    for (int i = 0; i < 6; ++i)
        bad[i] = t;
    bad[0].scale_x_q16 = 0;
    bad[1].scale_y_q16 = -ONE;
    bad[2].scale_x_q16 = ONE / 256 - 1;
    bad[3].scale_y_q16 = 64 * ONE + 1;
    bad[4].filter = (rmgui_layer_filter_t)2;
    bad[5] = identity();
    bad[5].filter = (rmgui_layer_filter_t)2;
    for (int i = 0; i < 4; ++i)
        shadows[i] = SHADOW;
    shadows[0].blur_px = -1;
    shadows[1].blur_px = RMGUI_LAYER_BLUR_MAX + 1;
    shadows[2].mode = (rmgui_draw_mode_t)2;
    shadows[3].mode = (rmgui_draw_mode_t)-1;
    background(&g_dst);
    save(&g_dst);
    memcpy(&before, &layer, sizeof layer);
    int refused = 1;
    refused &= rmgui_layer_begin(NULL, &g_dst, CARD, FULL, &t, NULL, &out) == -1;
    refused &= rmgui_layer_begin(&layer, NULL, CARD, FULL, &t, NULL, &out) == -1;
    refused &= rmgui_layer_begin(&layer, &g_dst, CARD, FULL, NULL, NULL, &out) == -1;
    refused &= rmgui_layer_begin(&layer, &g_dst, CARD, FULL, &t, NULL, NULL) == -1;
    refused &= rmgui_layer_begin(&layer, &g_dst, (rmgui_rect_t){0, 0, 0, 5}, FULL, &t, NULL, &out) == -1;
    refused &= rmgui_layer_begin(&layer, &g_dst, (rmgui_rect_t){0, 0, 5, -1}, FULL, &t, NULL, &out) == -1;
    for (int i = 0; i < 6; ++i)
        refused &= rmgui_layer_begin(&layer, &g_dst, CARD, FULL, &bad[i], NULL, &out) == -1;
    for (int i = 0; i < 4; ++i)
        refused &= rmgui_layer_begin(&layer, &g_dst, CARD, FULL, &t, &shadows[i], &out) == -1;
    refused &= rmgui_layer_begin(&layer, &g_dst, (rmgui_rect_t){0, 0, CARD.w + 1, CARD.h}, FULL, &t, NULL, &out) == -1;
    refused &= rmgui_layer_begin(&layer, &layer.surface, CARD, FULL, &t, NULL, &out) == -1;
    refused &= rmgui_layer_begin(&layer, &layer.mask, CARD, FULL, &t, NULL, &out) == -1;
    rmgui_layer_end(&layer);
    expect(refused, "every invalid begin returns -1", "NULLs, empty rects, scales, filter, mode, blur, size, aliasing");
    expect(fb_equal(&g_dst, &g_saved) && memcmp(&before, &layer, sizeof layer) == 0,
           "refused begins change neither dst nor the layer, and end is a no-op", "all refusals");

    /* A second begin while one is open is refused; end closes the first. */
    background(&g_expect);
    expect(layered(&layer, &g_expect, CARD, FULL, &t, &SHADOW) == 0, "refusals: begin", "reference");
    background(&g_dst);
    expect(rmgui_layer_begin(&layer, &g_dst, CARD, FULL, &t, &SHADOW, &out) == 0, "refusals: begin", "open");
    rmgui_layer_target_t first, second;
    memcpy(&first, &out, sizeof out);
    memcpy(&second, &out, sizeof out);
    memcpy(&before, &layer, sizeof layer);
    expect(rmgui_layer_begin(&layer, &g_dst, CARD, FULL, &t, NULL, &second) == -1 &&
               memcmp(&before, &layer, sizeof layer) == 0 && memcmp(&first, &second, sizeof first) == 0,
           "a second begin while one is open is refused and changes nothing", "open begin");
    paint_card(first.fb, first.rect, first.clip);
    rmgui_layer_end(&layer);
    expect(fb_equal(&g_dst, &g_expect), "end after a refused second begin finishes the first", "dst");
    save(&g_dst);
    rmgui_layer_end(&layer);
    expect(fb_equal(&g_dst, &g_saved), "end with no open begin is a no-op", "second end");
    rmgui_layer_free(&layer);
}

/* ------------------------------------------------------------ composite */

static uint8_t sentinel(size_t i)
{
    return (uint8_t)(i * 2654435761u >> 13);
}

static void sentinel_fill(rmgui_fb_t *fb)
{
    for (size_t i = 0; i < fb_bytes(fb); ++i)
        fb->pixels[i] = sentinel(i);
}

/* The count of bytes of a sentinel-filled fb changed outside b ∩ clip;
 * *inside gets the count changed inside. */
static size_t writes_outside(const rmgui_fb_t *fb, rmgui_rect_t b, rmgui_rect_t clip, size_t *inside)
{
    size_t bad = 0;
    int64_t bx1 = (int64_t)b.x + b.w, by1 = (int64_t)b.y + b.h;
    int64_t cx1 = (int64_t)clip.x + clip.w, cy1 = (int64_t)clip.y + clip.h;
    *inside = 0;
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            size_t p = ((size_t)y * (size_t)fb->width + (size_t)x) * 4u;
            int in = x >= b.x && x < bx1 && y >= b.y && y < by1 && x >= clip.x && x < cx1 &&
                     y >= clip.y && y < cy1;
            for (int c = 0; c < 4; ++c)
                if (fb->pixels[p + (size_t)c] != sentinel(p + (size_t)c))
                    *(in ? inside : &bad) += 1;
        }
    return bad;
}

/* Composites (t, s) over a sentinel-filled dst of size w x h and returns
 * the count of changed bytes outside bounds ∩ clip; *inside gets the count
 * changed inside. */
static size_t outside_writes(rmgui_layer_t *layer, rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_rect_t clip,
                             const rmgui_layer_transform_t *t, const rmgui_layer_shadow_t *s,
                             size_t *inside)
{
    sentinel_fill(fb);
    *inside = 0;
    if (layered(layer, fb, rect, clip, t, s) != 0)
        return (size_t)-1;
    return writes_outside(fb, rmgui_layer_bounds(rect, t, s, 100), clip, inside);
}

/* Nothing is written outside rmgui_layer_bounds ∩ clip, for the surface
 * path, the direct path with a shadow, a glow and a partial clip, and
 * something is written inside. Catches a work box or span that is too wide,
 * or bounds that omit the shadow. */
static void check_bounds(void)
{
    rmgui_layer_t layer;
    rmgui_layer_transform_t ts[4] = {lift(), identity(), lift(), identity()};
    const rmgui_layer_shadow_t *ss[4] = {&SHADOW, &SHADOW, &GLOW, &GLOW};
    const rmgui_rect_t clips[4] = {FULL, FULL, {90, 60, 120, 70}, {40, 30, 100, 200}};
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0) {
        expect(0, "bounds: alloc", "refused");
        return;
    }
    ts[1].offset_x_q16 = 9 * ONE;
    ts[2].filter = RMGUI_LAYER_FILTER_NEAREST;
    ts[2].rotation_turns_q16 = -9000;
    ts[2].scale_x_q16 = 40000;
    ts[3].opacity = 90;
    for (int i = 0; i < 4; ++i) {
        size_t inside, bad = outside_writes(&layer, &g_dst, CARD, clips[i], &ts[i], ss[i], &inside);
        expect(bad == 0 && inside > 0, "writes stay inside bounds and clip",
               i == 0 ? "lift+shadow" : i == 1 ? "direct+shadow" : i == 2 ? "nearest glow clipped" : "fade glow");
    }
    rmgui_rect_t none = rmgui_layer_bounds(CARD, NULL, NULL, 100);
    rmgui_layer_transform_t bad = lift();
    bad.scale_x_q16 = 0;
    rmgui_rect_t refused = rmgui_layer_bounds(CARD, &bad, NULL, 100);
    rmgui_rect_t empty = rmgui_layer_bounds((rmgui_rect_t){5, 6, 0, 3}, &ts[0], NULL, 100);
    expect(none.x == CARD.x && none.y == CARD.y && none.w == 0 && none.h == 0 && refused.w == 0 &&
               refused.h == 0 && empty.x == 5 && empty.y == 6 && empty.w == 0 && empty.h == 0,
           "bounds of NULL, refused or empty arguments are empty at rect's origin", "three cases");
    rmgui_layer_free(&layer);
}

/* Opacity 0 changes nothing, shadow or not. Catches opacity applied to the
 * element but not to its shadow. */
static void check_opacity_zero(void)
{
    rmgui_layer_t layer;
    rmgui_layer_transform_t t = lift();
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0) {
        expect(0, "opacity 0: alloc", "refused");
        return;
    }
    t.opacity = 0;
    background(&g_dst);
    save(&g_dst);
    expect(layered(&layer, &g_dst, CARD, FULL, &t, &SHADOW) == 0 &&
               layered(&layer, &g_dst, CARD, FULL, &t, &GLOW) == 0 && fb_equal(&g_dst, &g_saved),
           "opacity 0 changes nothing", "shadow and glow");
    rmgui_layer_free(&layer);
}

/* Over an opaque background every pixel stays opaque after compositing
 * painter-built surfaces, shadows and glows. Catches a straight-alpha
 * surface composited as premultiplied, or an over rule that drops alpha. */
static void check_premultiplied(void)
{
    rmgui_layer_t layer;
    rmgui_layer_transform_t ts[3] = {lift(), lift(), lift()};
    int opaque = 1;
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0) {
        expect(0, "premultiplied: alloc", "refused");
        return;
    }
    ts[1].opacity = 150;
    ts[2].rotation_turns_q16 = 30000;
    ts[2].filter = RMGUI_LAYER_FILTER_NEAREST;
    background(&g_dst);
    for (int i = 0; i < 3; ++i)
        opaque &= layered(&layer, &g_dst, CARD, FULL, &ts[i], i == 1 ? &GLOW : &SHADOW) == 0;
    for (size_t p = 3; p < fb_bytes(&g_dst); p += 4)
        opaque &= g_dst.pixels[p] == 255;
    expect(opaque, "every pixel over an opaque background stays opaque", "3 composites");
    rmgui_layer_free(&layer);
}

/* ------------------------------------------------------------ reference */

static int64_t fdiv(int64_t a, int64_t d)
{
    int64_t q = a / d;
    return (a % d != 0 && a < 0) ? q - 1 : q;
}

static unsigned d255(unsigned n)
{
    unsigned v = n + 128;
    return (v + (v >> 8)) >> 8;
}

typedef struct {
    int64_t du_dx, du_dy, dv_dx, dv_dy, cs_x, cs_y, cd_x, cd_y;
    int w, h;
} ref_map_t;

/* The sampling map: destination pixel centre q samples cs + D (q - cd),
 * with c, s the sine of the rotation plus a quarter turn and of the
 * rotation, inv = 2^32 / scale, and D = floor-Q16 of [c inv_x, s inv_x;
 * -s inv_y, c inv_y]; for the shadow, over the rect grown by 3 * blur. */
static ref_map_t ref_map(rmgui_rect_t r, const rmgui_layer_transform_t *t, const rmgui_layer_shadow_t *s)
{
    ref_map_t m;
    int64_t c = rmgui_motion_sine((int32_t)(((uint32_t)t->rotation_turns_q16 + 16384u) & 0xFFFFu));
    int64_t sn = rmgui_motion_sine((int32_t)((uint32_t)t->rotation_turns_q16 & 0xFFFFu));
    int64_t ix = ((int64_t)1 << 32) / t->scale_x_q16, iy = ((int64_t)1 << 32) / t->scale_y_q16;
    int margin = s ? 3 * s->blur_px : 0;
    m.du_dx = fdiv(c * ix, ONE);
    m.du_dy = fdiv(sn * ix, ONE);
    m.dv_dx = -fdiv(sn * iy, ONE);
    m.dv_dy = fdiv(c * iy, ONE);
    m.cs_x = (int64_t)r.w * HALF + t->pivot_x_q16 + (int64_t)margin * ONE;
    m.cs_y = (int64_t)r.h * HALF + t->pivot_y_q16 + (int64_t)margin * ONE;
    m.cd_x = (int64_t)r.x * ONE + (int64_t)r.w * HALF + t->pivot_x_q16 + t->offset_x_q16 +
             (s ? (int64_t)s->offset_x * ONE : 0);
    m.cd_y = (int64_t)r.y * ONE + (int64_t)r.h * HALF + t->pivot_y_q16 + t->offset_y_q16 +
             (s ? (int64_t)s->offset_y * ONE : 0);
    m.w = r.w + 2 * margin;
    m.h = r.h + 2 * margin;
    return m;
}

static void ref_tap(const rmgui_fb_t *src, const ref_map_t *m, int64_t i, int64_t j, unsigned px[4])
{
    for (int c = 0; c < 4; ++c)
        px[c] = (i < 0 || j < 0 || i >= m->w || j >= m->h)
                    ? 0u
                    : src->pixels[((size_t)j * (size_t)src->width + (size_t)i) * 4u + (size_t)c];
}

/* Per pixel, per channel, with no stepping, narrowing or fast path: the
 * sample, the tint or opacity, then OVER or ADD. */
static void ref_composite(rmgui_fb_t *dst, rmgui_rect_t area, const rmgui_fb_t *src, const ref_map_t *m,
                          const rmgui_layer_transform_t *t, const rmgui_layer_shadow_t *s)
{
    for (int y = area.y; y < area.y + area.h; ++y)
        for (int x = area.x; x < area.x + area.w; ++x) {
            int64_t dx = (int64_t)x * ONE + HALF - m->cd_x, dy = (int64_t)y * ONE + HALF - m->cd_y;
            int64_t u = m->cs_x + fdiv(m->du_dx * dx, ONE) + fdiv(m->du_dy * dy, ONE);
            int64_t v = m->cs_y + fdiv(m->dv_dx * dx, ONE) + fdiv(m->dv_dy * dy, ONE);
            unsigned sp[4], p00[4], p10[4], p01[4], p11[4];
            if (t->filter == RMGUI_LAYER_FILTER_NEAREST) {
                ref_tap(src, m, fdiv(u, ONE), fdiv(v, ONE), sp);
            } else {
                int64_t i0 = fdiv(u - HALF, ONE), j0 = fdiv(v - HALF, ONE);
                unsigned fx = (unsigned)((u - HALF - i0 * ONE) >> 8), fy = (unsigned)((v - HALF - j0 * ONE) >> 8);
                ref_tap(src, m, i0, j0, p00);
                ref_tap(src, m, i0 + 1, j0, p10);
                ref_tap(src, m, i0, j0 + 1, p01);
                ref_tap(src, m, i0 + 1, j0 + 1, p11);
                for (int c = 0; c < 4; ++c) {
                    unsigned top = (p00[c] * (256 - fx) + p10[c] * fx + 128) >> 8;
                    unsigned bottom = (p01[c] * (256 - fx) + p11[c] * fx + 128) >> 8;
                    sp[c] = (top * (256 - fy) + bottom * fy + 128) >> 8;
                }
            }
            if (s != NULL) {
                unsigned cov = d255(sp[3] * s->color.a);
                const unsigned tint[4] = {s->color.r, s->color.g, s->color.b, 255};
                if (t->opacity != 255)
                    cov = d255(cov * t->opacity);
                for (int c = 0; c < 4; ++c)
                    sp[c] = d255(tint[c] * cov);
            } else if (t->opacity != 255) {
                for (int c = 0; c < 4; ++c)
                    sp[c] = d255(sp[c] * t->opacity);
            }
            uint8_t *d = dst->pixels + ((size_t)y * (size_t)dst->width + (size_t)x) * 4u;
            for (int c = 0; c < 4; ++c) {
                unsigned o = (s != NULL && s->mode == RMGUI_DRAW_MODE_ADD) ? d[c] + sp[c]
                                                                           : sp[c] + d255(d[c] * (255 - sp[3]));
                d[c] = (uint8_t)(o > 255 ? 255 : o);
            }
        }
}

/* The library's composite equals the per-pixel reference on
 * the whole fb, for bilinear and nearest, rotations of both signs and a half
 * turn, anisotropic scales, opacity, whole- and sub-pixel translations,
 * shadows and glows, and a partial clip. Catches a span narrowed off by one
 * pixel, drift in the per-pixel stepping, a fast path that is not a copy, a
 * work box that cuts ink, and a SWAR kernel that differs from its channel
 * formula. */
static void check_reference(void)
{
    enum { CASES = 7 };
    rmgui_layer_t layer;
    rmgui_fb_t surface = {0, 0, NULL};
    rmgui_layer_transform_t ts[CASES];
    const rmgui_layer_shadow_t *ss[CASES] = {&SHADOW, NULL, &GLOW, &SHADOW, NULL, NULL, &GLOW};
    rmgui_rect_t clips[CASES];
    const char *names[CASES] = {"lift+shadow", "nearest fade", "anisotropic glow", "half turn clipped",
                                "whole-pixel fade", "half scale", "nearest whole-pixel glow"};
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0 || rmgui_fb_alloc(&surface, CARD.w, CARD.h) != 0) {
        expect(0, "reference: alloc", "refused");
        rmgui_layer_free(&layer);
        return;
    }
    paint_card(&surface, (rmgui_rect_t){0, 0, CARD.w, CARD.h}, (rmgui_rect_t){0, 0, CARD.w, CARD.h});
    for (int i = 0; i < CASES; ++i) {
        ts[i] = lift();
        clips[i] = FULL;
    }
    ts[1].filter = RMGUI_LAYER_FILTER_NEAREST;
    ts[1].rotation_turns_q16 = -3000;
    ts[1].opacity = 180;
    ts[2].scale_x_q16 = 50000;
    ts[2].scale_y_q16 = 90000;
    ts[2].rotation_turns_q16 = -7000;
    ts[2].opacity = 200;
    ts[3].rotation_turns_q16 = 32768;
    ts[3].pivot_x_q16 = -CARD.w / 2 * ONE;
    clips[3] = (rmgui_rect_t){70, 40, 110, 90};
    ts[4] = identity();
    ts[4].offset_x_q16 = -4 * ONE;
    ts[4].offset_y_q16 = 11 * ONE;
    ts[4].opacity = 128;
    ts[5] = identity();
    ts[5].scale_x_q16 = ts[5].scale_y_q16 = HALF;
    ts[5].offset_x_q16 = ONE / 4;
    ts[6] = ts[4];
    ts[6].filter = RMGUI_LAYER_FILTER_NEAREST;
    for (int i = 0; i < CASES; ++i) {
        rmgui_rect_t area = rmgui_rect_intersect(rmgui_rect_intersect(rmgui_layer_bounds(CARD, &ts[i], ss[i], 100), clips[i]), FULL);
        background(&g_dst);
        background(&g_expect);
        if (layered(&layer, &g_dst, CARD, clips[i], &ts[i], ss[i]) != 0) {
            expect(0, "reference: begin", names[i]);
            continue;
        }
        if (ss[i] != NULL) {
            ref_map_t sm = ref_map(CARD, &ts[i], ss[i]);
            ref_composite(&g_expect, area, &layer.mask, &sm, &ts[i], ss[i]);
        }
        ref_map_t em = ref_map(CARD, &ts[i], NULL);
        ref_composite(&g_expect, area, &surface, &em, &ts[i], NULL);
        expect(fb_equal(&g_dst, &g_expect), "the composite equals the per-pixel reference", names[i]);
    }
    rmgui_fb_free(&surface);
    rmgui_layer_free(&layer);
}

/* ------------------------------------------------------------ differential */

static uint32_t rng_state = 0x9E3779B9u;

/* xorshift32: the same sequence on every target. */
static uint32_t rnd(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

/* Uniform in [lo, hi]; hi - lo < 2^31. */
static int rnd_in(int lo, int hi)
{
    return (int)((int64_t)lo + (int64_t)(rnd() % ((uint32_t)((int64_t)hi - lo) + 1u)));
}

/* floor(sqrt(value)) searched over [0, limit]. */
static int64_t ref_isqrt_bounded(int64_t value, int limit)
{
    int64_t low = 0, high = limit, result = 0;
    while (low <= high) {
        int64_t mid = low + (high - low) / 2;
        if (mid * mid <= value) {
            result = mid;
            low = mid + 1;
        } else {
            high = mid - 1;
        }
    }
    return result;
}

/* The coverage at distance d_q8 (1/256 px, positive outside) for blur b >
 * 0: 1 - the cumulative quadratic B-spline of support [-3b, 3b] at x = d /
 * 2b in Q16, rounded to 0..255. */
static uint8_t ref_falloff(int64_t d_q8, int b)
{
    const int64_t one = ONE, half = ONE / 2, three_halves = 3 * ONE / 2;
    int64_t x = fdiv(d_q8 * (ONE / 512), b);
    int64_t ax = x < 0 ? -x : x, cover;
    if (ax >= three_halves) {
        cover = 0;
    } else if (ax >= half) {
        int64_t t = three_halves - ax;
        cover = t * t * t / (6 * one * one);
    } else {
        cover = half - 3 * ax / 4 + ax * ax * ax / (3 * one * one);
    }
    if (x < 0)
        cover = one - cover;
    return (uint8_t)((cover * 255 + half) >> 16);
}

/* The signed distance in 1/256 px from the centre of pixel (x, y) to the
 * rounded rect [0, w) x [0, h) of radius r, lengths doubled. */
static int64_t ref_distance_q8(int x, int y, int w, int h, int r)
{
    int64_t ax = 2 * (int64_t)x + 1 - w, ay = 2 * (int64_t)y + 1 - h;
    int64_t qx = (ax < 0 ? -ax : ax) - (w - 2 * (int64_t)r);
    int64_t qy = (ay < 0 ? -ay : ay) - (h - 2 * (int64_t)r);
    int64_t outer;
    if (qx > 0 && qy > 0)
        outer = ref_isqrt_bounded((qx * qx + qy * qy) * 16384, (int)((qx + qy) * 128));
    else
        outer = (qx > qy ? qx : qy) * 128;
    return outer - (int64_t)r * 256;
}

/*
 * The per-pixel reference of a shadow mask of the w x h rect: the rounded
 * fill at margin 3 * blur on zero, then for blur > 0 or a hollow glow each
 * pixel set to 0 where a hollow mask's fill covers, else to the falloff of
 * its own distance (blur > 0) or its fill (blur 0), in all four bytes.
 */
static void ref_mask(rmgui_fb_t *out, int w, int h, int radius, int blur, int hollow)
{
    int margin = 3 * blur, mw = w + 2 * margin, mh = h + 2 * margin;
    int r = radius < 0 ? 0 : radius;
    r = r > (w < h ? w : h) / 2 ? (w < h ? w : h) / 2 : r;
    memset(out->pixels, 0, fb_bytes(out));
    rmgui_draw_fill_rounded(out, (rmgui_rect_t){margin, margin, w, h}, radius,
                            (rmgui_color_t){255, 255, 255, 255});
    if (blur == 0 && !hollow)
        return;
    for (int y = 0; y < mh; ++y)
        for (int x = 0; x < mw; ++x) {
            uint8_t *px = out->pixels + ((size_t)y * (size_t)out->width + (size_t)x) * 4u;
            uint8_t v = px[3];
            if (hollow && v != 0)
                v = 0;
            else if (blur > 0)
                v = ref_falloff(ref_distance_q8(x - margin, y - margin, w, h, r), blur);
            memset(px, v, 4);
        }
}

/*
 * The cached mask equals the per-pixel reference byte for byte over its
 * whole region, for shadows and glows at 400% (blur 0..64): fixed boundary
 * shapes (1 px rects, radius at, past and below the min/2 clamp, odd and
 * even sides, the largest blur) and random sizes, radii and blurs. Catches
 * a mirrored quadrant off by one, an incremental root searched over too
 * narrow a window, a saturation threshold that cuts into the falloff, and
 * a hollow cut skipped on a mirrored pixel.
 */
static void check_mask_differential(void)
{
    enum { MAX_W = 160, MAX_H = 120, RANDOM = 120, BLUR = 4 * RMGUI_LAYER_BLUR_MAX };
    static const int fixed[][4] = {
        {1, 1, 0, 1},       {1, 1, 5, BLUR},     {2, 3, 1, 1},       {MAX_W, MAX_H, 60, BLUR},
        {MAX_W, MAX_H, 61, 9}, {MAX_W, MAX_H, -5, 7}, {159, 119, 59, 16}, {7, MAX_H, 3, BLUR},
        {MAX_W, 1, 0, 33},  {100, 100, 50, 1},   {100, 100, 49, 2},  {50, 40, 10, 0},
        {33, 17, 8, 64},    {MAX_W, MAX_H, 0, 1}};
    enum { FIXED = sizeof fixed / sizeof fixed[0] };
    rmgui_layer_t layer;
    rmgui_fb_t want = {0, 0, NULL}, sink = {0, 0, NULL};
    int bad = 0, cases = 0;
    char detail[96] = "";
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, MAX_W, MAX_H, 400) != 0 ||
        rmgui_fb_alloc(&want, MAX_W + 6 * BLUR, MAX_H + 6 * BLUR) != 0 ||
        rmgui_fb_alloc(&sink, 16, 16) != 0) {
        expect(0, "mask differential: alloc", "refused");
        rmgui_fb_free(&want);
        rmgui_layer_free(&layer);
        return;
    }
    for (int i = 0; i < 2 * (FIXED + RANDOM); ++i) {
        int k = i / 2, w, h, radius, blur;
        if (k < FIXED) {
            w = fixed[k][0];
            h = fixed[k][1];
            radius = fixed[k][2];
            blur = fixed[k][3];
        } else {
            w = rnd_in(1, MAX_W);
            h = rnd_in(1, MAX_H);
            radius = rnd_in(-2, (w < h ? w : h) / 2 + 2);
            blur = rnd() % 8 == 0 ? 0 : rnd() % 4 == 0 ? rnd_in(1, BLUR) : rnd_in(1, 20);
        }
        rmgui_layer_shadow_t s = {0, 0, radius, blur, {0, 0, 0, 255},
                                  (i & 1) ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER};
        rmgui_layer_transform_t t = identity();
        rmgui_layer_target_t out;
        if (rmgui_layer_begin(&layer, &sink, (rmgui_rect_t){0, 0, w, h}, (rmgui_rect_t){0, 0, 16, 16},
                              &t, &s, &out) != 0) {
            expect(0, "mask differential: begin", "refused");
            break;
        }
        rmgui_layer_end(&layer);
        ref_mask(&want, w, h, radius, blur, (i & 1) != 0);
        int same = 1;
        for (int y = 0; y < h + 6 * blur; ++y)
            same &= memcmp(layer.mask.pixels + (size_t)y * (size_t)layer.mask.width * 4u,
                           want.pixels + (size_t)y * (size_t)want.width * 4u,
                           (size_t)(w + 6 * blur) * 4u) == 0;
        if (!same && bad++ == 0)
            snprintf(detail, sizeof detail, "first: %dx%d r=%d b=%d %s", w, h, radius, blur,
                     (i & 1) ? "glow" : "shadow");
        ++cases;
    }
    expect(bad == 0 && cases == 2 * (FIXED + RANDOM), "the mask equals the per-pixel reference",
           detail);
    rmgui_fb_free(&sink);
    rmgui_fb_free(&want);
    rmgui_layer_free(&layer);
}

/* A premultiplied colour: transparent, opaque or translucent. */
static void random_premul(uint8_t px[4])
{
    int pick = (int)(rnd() % 4u);
    unsigned a = pick == 0 ? 0u : pick == 1 ? rnd() % 256u : 255u;
    for (int c = 0; c < 3; ++c)
        px[c] = (uint8_t)(rnd() % (a + 1u));
    px[3] = (uint8_t)a;
}

/* Runs of random premultiplied colours; a row repeats the one above half
 * the time, so flat 2x2 blocks, opaque spans and edges all occur. */
static void paint_random(rmgui_fb_t *fb, rmgui_rect_t r)
{
    for (int y = r.y; y < r.y + r.h; ++y) {
        uint8_t *line = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)r.x) * 4u;
        if (y > r.y && rnd() % 2u == 0) {
            memcpy(line, line - (size_t)fb->width * 4u, (size_t)r.w * 4u);
            continue;
        }
        uint8_t colour[4] = {0, 0, 0, 0};
        int run = 0;
        for (int x = 0; x < r.w; ++x, --run) {
            if (run <= 0) {
                random_premul(colour);
                run = rnd_in(1, 24);
            }
            memcpy(line + (size_t)x * 4u, colour, 4);
        }
    }
}

static int32_t random_scale(void)
{
    switch (rnd() % 4u) {
    case 0:
        return ONE;
    case 1:
        return ONE + rnd_in(-8000, 8000);
    case 2:
        return rnd_in(ONE / 4, 4 * ONE);
    default:
        return rnd_in(ONE / 256, ONE / 16 << (rnd() % 11u));
    }
}

static rmgui_layer_transform_t random_transform(void)
{
    rmgui_layer_transform_t t = identity();
    int turn = (int)(rnd() % 4u);
    t.scale_x_q16 = random_scale();
    t.scale_y_q16 = rnd() % 2u == 0 ? t.scale_x_q16 : random_scale();
    t.rotation_turns_q16 = turn == 0 ? 0 : turn == 1 ? rnd_in(-4, 4) * 16384 : rnd_in(-70000, 70000);
    t.offset_x_q16 = rnd() % 2u == 0 ? rnd_in(-60, 60) * ONE : rnd_in(-60 * ONE, 60 * ONE);
    t.offset_y_q16 = rnd() % 2u == 0 ? rnd_in(-60, 60) * ONE : rnd_in(-60 * ONE, 60 * ONE);
    t.pivot_x_q16 = rnd() % 2u == 0 ? 0 : rnd_in(-80 * ONE, 80 * ONE);
    t.pivot_y_q16 = rnd() % 2u == 0 ? 0 : rnd_in(-80 * ONE, 80 * ONE);
    t.opacity = (uint8_t)(rnd() % 2u == 0 ? 255 : rnd() % 8u == 0 ? 0 : rnd() % 256u);
    t.filter = rnd() % 2u == 0 ? RMGUI_LAYER_FILTER_BILINEAR : RMGUI_LAYER_FILTER_NEAREST;
    return t;
}

/*
 * The composite equals the per-pixel reference on the whole fb for random
 * transforms (scales 1/256..64 per axis, any rotation, whole and sub-pixel
 * offsets and pivots, any opacity, both filters), random rects, random
 * clips cutting through them, no shadow or a random shadow or glow, over
 * an opaque gradient or random bytes, with a surface of random
 * premultiplied runs. Catches an interior span that admits a tap outside
 * the region, 32-bit stepping that drifts from the 64-bit, a flat-tap
 * shortcut that is not exact, and a shadow skipped under an element pixel
 * that is not opaque.
 */
static void check_composite_differential(void)
{
    enum { CASES = 600, MAX_W = 120, MAX_H = 90 };
    rmgui_layer_t layer;
    int bad = 0, cases = 0;
    char detail[96] = "";
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, MAX_W, MAX_H, 100) != 0) {
        expect(0, "composite differential: alloc", "refused");
        return;
    }
    for (int i = 0; i < CASES; ++i) {
        rmgui_rect_t rect = {rnd_in(-40, W - 20), rnd_in(-40, H - 20), rnd_in(1, MAX_W), rnd_in(1, MAX_H)};
        rmgui_rect_t clip = FULL;
        rmgui_layer_transform_t t = random_transform();
        rmgui_layer_shadow_t shadow = {rnd_in(-20, 20), rnd_in(-20, 20), 0, rnd_in(0, 16),
                                       {(uint8_t)rnd(), (uint8_t)rnd(), (uint8_t)rnd(), (uint8_t)rnd_in(1, 255)},
                                       rnd() % 2u == 0 ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD};
        const rmgui_layer_shadow_t *s = rnd() % 4u == 0 ? NULL : &shadow;
        rmgui_layer_target_t out;
        shadow.corner_radius = rnd_in(-2, (rect.w < rect.h ? rect.w : rect.h) / 2 + 2);
        if (i >= 400) {
            /* Force the invariant-fraction translated loops, including
             * quantized-zero x fractions and every y fraction boundary,
             * over the same random premultiplied runs and shadow/glow. */
            static const int fractions[] = {0, 1, 255, 256, 32767, 32768, 65280, 65535};
            t = identity();
            t.offset_x_q16 = rnd_in(-20, 20) * ONE - rnd_in(0, 255);
            t.offset_y_q16 = rnd_in(-20, 20) * ONE + fractions[i % 8];
            t.opacity = (uint8_t)rnd_in(1, 254);
        }
        if (rnd() % 4u != 0)
            clip = (rmgui_rect_t){rnd_in(-20, W), rnd_in(-20, H), rnd_in(0, W + 40), rnd_in(0, H + 40)};
        if (rnd() % 2u == 0) {
            background(&g_dst);
        } else {
            for (size_t b = 0; b < fb_bytes(&g_dst); ++b)
                g_dst.pixels[b] = (uint8_t)rnd();
        }
        memcpy(g_expect.pixels, g_dst.pixels, fb_bytes(&g_dst));
        if (rmgui_layer_begin(&layer, &g_dst, rect, clip, &t, s, &out) != 0) {
            expect(0, "composite differential: begin", "refused");
            break;
        }
        int direct = out.fb == &g_dst;
        if (!direct)
            paint_random(out.fb, out.rect);
        rmgui_layer_end(&layer);
        rmgui_rect_t area = rmgui_rect_intersect(
            rmgui_rect_intersect(rmgui_layer_bounds(rect, &t, s, 100), clip), FULL);
        if (s != NULL) {
            ref_map_t sm = ref_map(rect, &t, s);
            ref_composite(&g_expect, area, &layer.mask, &sm, &t, s);
        }
        if (!direct) {
            ref_map_t em = ref_map(rect, &t, NULL);
            ref_composite(&g_expect, area, &layer.surface, &em, &t, NULL);
        }
        if (!fb_equal(&g_dst, &g_expect) && bad++ == 0)
            snprintf(detail, sizeof detail, "first: case %d, %s, %s", i,
                     t.filter == RMGUI_LAYER_FILTER_NEAREST ? "nearest" : "bilinear",
                     s == NULL ? "no shadow" : s->mode == RMGUI_DRAW_MODE_ADD ? "glow" : "shadow");
        ++cases;
    }
    expect(bad == 0 && cases == CASES, "the composite equals the per-pixel reference on random input",
           detail);
    rmgui_layer_free(&layer);
}

/* The premultiplied pixel of the flat-run surface at (x, y) of a w x h
 * element. */
static void flat_surface_px(int x, int y, int w, int h, uint8_t px[4])
{
    static const uint8_t a[4] = {90, 140, 200, 255}, b[4] = {20, 30, 40, 255};
    static const uint8_t hole[4] = {0, 0, 0, 0}, veil[4] = {50, 50, 50, 128};
    static const uint8_t near_a[4] = {91, 140, 200, 255};
    const uint8_t *c = x >= 2 * w / 3 + y % 3 ? b : a;
    if (x >= w / 4 && x < w / 4 + 9 && y >= h / 3 && y < h / 3 + 7)
        c = hole;
    else if (x >= w / 2 && x < w / 2 + 5 && y >= h / 2 && y < h / 2 + 11)
        c = veil;
    else if (y % 5 == 0 && x == w / 3 + (y * 7) % 23)
        c = near_a;
    memcpy(px, c, 4);
}

/*
 * The composite equals the per-pixel reference where a leaned or lifted
 * element is mostly one opaque colour over its shadow: an opaque surface
 * with a second opaque colour whose edge shifts row by row, a transparent
 * hole, a translucent patch, and lone pixels one channel away from the
 * surrounding colour; scales around 1 (the lift's), rotations from none
 * through the lean's few thousandths of a turn, both signs, an off-centre
 * pivot far above the element, opacity 255 and 254, shadows and glows, and
 * clips through the spans. Catches a shadow skipped or a run filled under
 * a pixel that is not exactly opaque (opacity 254, the hole, the veil), a
 * run that reads past a colour change on either of its two rows or past a
 * change of those rows, a run compared on alpha alone, and a run that
 * outruns its span or clip.
 */
static void check_flat_run_differential(void)
{
    enum { EW = 180, EH = 120, SCALES = 6, TURNS = 7, OPACITIES = 2, CLIPS = 4 };
    enum { CASES = SCALES * TURNS * OPACITIES * CLIPS };
    static const int32_t scales[SCALES] = {ONE, ONE + 1, ONE + 1311, ONE - 1311, 3 * ONE / 2,
                                           2 * ONE / 3};
    static const int32_t turns[TURNS] = {0, 1, -1, 61, -61, 700, -700};
    static const uint8_t opacities[OPACITIES] = {255, 254};
    const rmgui_rect_t rect = {70, 60, EW, EH};
    const rmgui_rect_t clips[CLIPS] = {FULL, {rect.x + 17, 0, 50, H}, {0, rect.y + 20, W, 1},
                                       {rect.x + EW / 2, 0, 1, H}};
    rmgui_layer_t layer;
    int bad = 0, cases = 0;
    char detail[96] = "";
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, EW, EH, 100) != 0) {
        expect(0, "flat run differential: alloc", "refused");
        return;
    }
    for (int i = 0; i < CASES; ++i) {
        int ci = i % CLIPS, oi = i / CLIPS % OPACITIES, ti = i / (CLIPS * OPACITIES) % TURNS;
        int si = i / (CLIPS * OPACITIES * TURNS);
        rmgui_layer_transform_t t = identity();
        rmgui_layer_shadow_t shadow = {3, 5, 6, 4, {10, 20, 30, 110}, RMGUI_DRAW_MODE_OVER};
        rmgui_layer_target_t out;
        t.scale_x_q16 = t.scale_y_q16 = scales[si];
        t.rotation_turns_q16 = turns[ti];
        t.opacity = opacities[oi];
        t.offset_x_q16 = ONE / 3;
        t.offset_y_q16 = -ONE / 5;
        t.pivot_y_q16 = -40 * ONE;
        if ((ci + ti) % 2 != 0) {
            shadow.mode = RMGUI_DRAW_MODE_ADD;
            shadow.color = (rmgui_color_t){255, 200, 120, 140};
        }
        background(&g_dst);
        memcpy(g_expect.pixels, g_dst.pixels, fb_bytes(&g_dst));
        if (rmgui_layer_begin(&layer, &g_dst, rect, clips[ci], &t, &shadow, &out) != 0) {
            expect(0, "flat run differential: begin", "refused");
            break;
        }
        for (int y = 0; y < EH; ++y)
            for (int x = 0; x < EW; ++x)
                flat_surface_px(x, y, EW, EH,
                                out.fb->pixels + ((size_t)y * (size_t)out.fb->width + (size_t)x) * 4u);
        rmgui_layer_end(&layer);
        rmgui_rect_t area = rmgui_rect_intersect(
            rmgui_rect_intersect(rmgui_layer_bounds(rect, &t, &shadow, 100), clips[ci]), FULL);
        ref_map_t sm = ref_map(rect, &t, &shadow), em = ref_map(rect, &t, NULL);
        ref_composite(&g_expect, area, &layer.mask, &sm, &t, &shadow);
        ref_composite(&g_expect, area, &layer.surface, &em, &t, NULL);
        if (!fb_equal(&g_dst, &g_expect) && bad++ == 0)
            snprintf(detail, sizeof detail, "first: scale %ld turns %ld opacity %u clip %d",
                     (long)t.scale_x_q16, (long)t.rotation_turns_q16, (unsigned)t.opacity, (int)ci);
        ++cases;
    }
    expect(bad == 0 && cases == CASES, "the composite equals the per-pixel reference over flat runs",
           detail);
    rmgui_layer_free(&layer);
}

/* ------------------------------------------------------------ tiled */

/* Copies the region {0, 0, w, h} of src to (0, 0) of fb. */
static void copy_region(rmgui_fb_t *fb, const rmgui_fb_t *src, int w, int h)
{
    for (int y = 0; y < h; ++y)
        memcpy(fb->pixels + (size_t)y * (size_t)fb->width * 4u,
               src->pixels + (size_t)y * (size_t)src->width * 4u, (size_t)w * 4u);
}

/* 1 when the layer's mask cannot hold the mask of s for a w x h element,
 * so that it is tiled. */
static int mask_tiles(const rmgui_layer_t *layer, int w, int h, const rmgui_layer_shadow_t *s)
{
    return s != NULL && s->color.a != 0 &&
           (w + 6 * s->blur_px > layer->mask.width || h + 6 * s->blur_px > layer->mask.height);
}

/*
 * One case from the dst bytes in `base`: rmgui_layer_composite of the
 * region of src through `whole`, whose mask holds the shadow's, and through
 * `tiled`; then begin/end through `whole` with that region copied into the
 * surface, or, for a direct transform, begin/end painting the card through
 * `whole` and through `tiled`. 1 when none is refused and every pair that
 * is compared leaves the same bytes.
 */
static int tiled_case(rmgui_layer_t *whole, rmgui_layer_t *tiled, const rmgui_fb_t *base,
                      const rmgui_fb_t *src, rmgui_fb_t *a, rmgui_fb_t *b, rmgui_rect_t rect,
                      rmgui_rect_t clip, const rmgui_layer_transform_t *t,
                      const rmgui_layer_shadow_t *s)
{
    rmgui_layer_target_t out;
    memcpy(a->pixels, base->pixels, fb_bytes(base));
    memcpy(b->pixels, base->pixels, fb_bytes(base));
    if (rmgui_layer_composite(whole, a, src, rect, clip, t, s) != 0 ||
        rmgui_layer_composite(tiled, b, src, rect, clip, t, s) != 0 || !fb_equal(a, b))
        return 0;
    memcpy(b->pixels, base->pixels, fb_bytes(base));
    if (rmgui_layer_begin(whole, b, rect, clip, t, s, &out) != 0)
        return 0;
    if (out.fb != b) {
        copy_region(out.fb, src, rect.w, rect.h);
        rmgui_layer_end(whole);
        return fb_equal(a, b);
    }
    paint_card(out.fb, out.rect, out.clip);
    rmgui_layer_end(whole);
    memcpy(a->pixels, base->pixels, fb_bytes(base));
    if (rmgui_layer_begin(tiled, a, rect, clip, t, s, &out) != 0)
        return 0;
    paint_card(out.fb, out.rect, out.clip);
    rmgui_layer_end(tiled);
    return fb_equal(a, b);
}

static const char *filter_name(const rmgui_layer_transform_t *t)
{
    return t->filter == RMGUI_LAYER_FILTER_NEAREST ? "nearest" : "bilinear";
}

static const char *shadow_name(const rmgui_layer_shadow_t *s)
{
    return s == NULL ? "no shadow" : s->mode == RMGUI_DRAW_MODE_ADD ? "glow" : "shadow";
}

/*
 * Tiling the shadow's mask changes no byte: rmgui_layer_composite through
 * a layer whose mask holds the whole shadow mask and through one whose
 * mask is 25 x 25 (25%) or 97 x 97 (100%), and begin/end through the first
 * (for a direct transform, begin/end through both), agree for random
 * transforms (both filters, any rotation, scales 1/256..64, whole and
 * sub-pixel offsets and pivots, any opacity), random rects and clips,
 * shadows and glows at every blur up to the percent's maximum, over random
 * premultiplied surfaces and random or gradient dst bytes. Catches a seam
 * that drops or repeats a pixel (a missing or extra apron column or row),
 * a tile read past its own mask pixels, tile mask pixels shaped from the
 * wrong origin or left over from the previous tile, a tile pass with its
 * own box or clip, and a direct shadow that is not tiled.
 */
static void check_tiled_differential(void)
{
    enum { CASES = 400, MAX_W = 120, MAX_H = 90 };
    static const int percents[2] = {25, 100}, blur_max[2] = {4, 16};
    rmgui_layer_t whole[2], tiled[2];
    rmgui_fb_t src = {0, 0, NULL}, base = {0, 0, NULL}, a = {0, 0, NULL}, b = {0, 0, NULL};
    int bad = 0, cases = 0, tiles = 0, ok = 1;
    char detail[128] = "";
    memset(whole, 0, sizeof whole);
    memset(tiled, 0, sizeof tiled);
    for (int k = 0; k < 2; ++k)
        ok &= rmgui_layer_alloc(&whole[k], MAX_W, MAX_H, percents[k]) == 0 &&
              rmgui_layer_alloc(&tiled[k], 1, 1, percents[k]) == 0;
    ok &= rmgui_fb_alloc(&src, MAX_W, MAX_H) == 0 && rmgui_fb_alloc(&base, W, H) == 0 &&
          rmgui_fb_alloc(&a, W, H) == 0 && rmgui_fb_alloc(&b, W, H) == 0;
    for (int i = 0; ok && i < CASES; ++i) {
        int k = i % 2;
        rmgui_rect_t rect = {rnd_in(-40, W - 20), rnd_in(-40, H - 20), rnd_in(1, MAX_W), rnd_in(1, MAX_H)};
        rmgui_rect_t clip = FULL;
        rmgui_layer_transform_t t = random_transform();
        rmgui_layer_shadow_t shadow = {rnd_in(-20, 20), rnd_in(-20, 20), 0, rnd_in(0, blur_max[k]),
                                       {(uint8_t)rnd(), (uint8_t)rnd(), (uint8_t)rnd(), (uint8_t)rnd_in(1, 255)},
                                       rnd() % 2u == 0 ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD};
        const rmgui_layer_shadow_t *s = rnd() % 4u == 0 ? NULL : &shadow;
        shadow.corner_radius = rnd_in(-2, (rect.w < rect.h ? rect.w : rect.h) / 2 + 2);
        if (rnd() % 4u != 0)
            clip = (rmgui_rect_t){rnd_in(-20, W), rnd_in(-20, H), rnd_in(0, W + 40), rnd_in(0, H + 40)};
        if (rnd() % 2u == 0) {
            background(&base);
        } else {
            for (size_t j = 0; j < fb_bytes(&base); ++j)
                base.pixels[j] = (uint8_t)rnd();
        }
        paint_random(&src, (rmgui_rect_t){0, 0, rect.w, rect.h});
        tiles += mask_tiles(&tiled[k], rect.w, rect.h, s);
        if (!tiled_case(&whole[k], &tiled[k], &base, &src, &a, &b, rect, clip, &t, s) && bad++ == 0)
            snprintf(detail, sizeof detail, "first: case %d at %d%%, %s, %s", i, percents[k],
                     filter_name(&t), shadow_name(s));
        ++cases;
    }
    expect(ok && bad == 0 && cases == CASES && tiles >= CASES / 4,
           "a tiled shadow mask composites byte-identically to the whole one", detail);
    for (int k = 0; k < 2; ++k) {
        rmgui_layer_free(&whole[k]);
        rmgui_layer_free(&tiled[k]);
    }
    rmgui_fb_free(&src);
    rmgui_fb_free(&base);
    rmgui_fb_free(&a);
    rmgui_fb_free(&b);
}

/*
 * The lifted card and a scaled-down, turned one slide by thirds of a pixel
 * across 12 px, so every tile seam of a 97 x 97 mask crosses destination
 * pixels at every sub-pixel phase: both filters, a shadow, a glow and a
 * blur-0 shadow (the rounded fill), whole and clipped, the card translucent
 * (opacity 200) on half. Catches a seam off by one at some phase only.
 */
static void check_tiled_seams(void)
{
    enum { STEPS = 37 };
    const rmgui_rect_t clip = {CARD.x + 31, 0, 77, H};
    rmgui_layer_shadow_t shadows[3] = {SHADOW, GLOW, SHADOW};
    rmgui_layer_t whole, tiled;
    rmgui_fb_t src = {0, 0, NULL}, base = {0, 0, NULL}, a = {0, 0, NULL}, b = {0, 0, NULL};
    int bad = 0, cases = 0, ok;
    char detail[128] = "";
    memset(&whole, 0, sizeof whole);
    memset(&tiled, 0, sizeof tiled);
    shadows[2].blur_px = 0;
    ok = rmgui_layer_alloc(&whole, CARD.w, CARD.h, 100) == 0 &&
         rmgui_layer_alloc(&tiled, 1, 1, 100) == 0 && rmgui_fb_alloc(&src, CARD.w, CARD.h) == 0 &&
         rmgui_fb_alloc(&base, W, H) == 0 && rmgui_fb_alloc(&a, W, H) == 0 &&
         rmgui_fb_alloc(&b, W, H) == 0;
    if (ok) {
        paint_card(&src, (rmgui_rect_t){0, 0, CARD.w, CARD.h}, (rmgui_rect_t){0, 0, CARD.w, CARD.h});
        background(&base);
    }
    for (int i = 0; ok && i < 2 * 2 * 3 * STEPS; ++i) {
        int step = i % STEPS, si = i / STEPS % 3, turned = i / (3 * STEPS) % 2, nearest = i / (6 * STEPS);
        rmgui_layer_transform_t t = lift();
        if (turned) {
            t.scale_x_q16 = 2 * ONE / 3;
            t.scale_y_q16 = 3 * ONE / 4;
            t.rotation_turns_q16 = -9000;
            t.opacity = 200;
        }
        t.filter = nearest ? RMGUI_LAYER_FILTER_NEAREST : RMGUI_LAYER_FILTER_BILINEAR;
        t.offset_x_q16 = step * ONE / 3;
        t.offset_y_q16 = -step * ONE / 3;
        if (!mask_tiles(&tiled, CARD.w, CARD.h, &shadows[si]) ||
            !tiled_case(&whole, &tiled, &base, &src, &a, &b, CARD, FULL, &t, &shadows[si]) ||
            !tiled_case(&whole, &tiled, &base, &src, &a, &b, CARD, clip, &t, &shadows[si])) {
            if (bad++ == 0)
                snprintf(detail, sizeof detail, "first: step %d, %s, %s, %s", step, filter_name(&t),
                         shadow_name(&shadows[si]), turned ? "turned" : "lifted");
        }
        ++cases;
    }
    expect(ok && bad == 0 && cases == 2 * 2 * 3 * STEPS,
           "tile seams match the whole mask at every sub-pixel phase", detail);
    rmgui_layer_free(&whole);
    rmgui_layer_free(&tiled);
    rmgui_fb_free(&src);
    rmgui_fb_free(&base);
    rmgui_fb_free(&a);
    rmgui_fb_free(&b);
}

/*
 * An element wider than RMGUI_LAYER_MAX_PX at 100% (1100 x 60, painted
 * once into a caller fb): rmgui_layer_composite through a card-sized 100%
 * layer, whose surface cannot hold it (begin refuses the surface path),
 * equals begin/end through a 200% layer that holds it whole, scaled down
 * into view with a shadow, bilinear and turned, then nearest and faded;
 * a direct begin with a shadow through the card-sized layer equals one
 * through the 200% layer. Catches an element composite that is capped or
 * tiled with seams, and a direct shadow refused or cut for its size.
 */
static void check_tiled_oversized(void)
{
    const rmgui_rect_t rect = {-390, 90, 1100, 60};
    rmgui_layer_shadow_t shadow = SHADOW;
    rmgui_layer_t whole, capped;
    rmgui_layer_target_t out;
    rmgui_fb_t src = {0, 0, NULL}, base = {0, 0, NULL}, a = {0, 0, NULL}, b = {0, 0, NULL};
    rmgui_layer_transform_t ts[3] = {lift(), lift(), identity()};
    int ok, same = 1, refused;
    memset(&whole, 0, sizeof whole);
    memset(&capped, 0, sizeof capped);
    shadow.blur_px = 12;
    ok = rmgui_layer_alloc(&whole, rect.w, rect.h, 200) == 0 &&
         rmgui_layer_alloc(&capped, CARD.w, CARD.h, 100) == 0 &&
         rmgui_fb_alloc(&src, rect.w, rect.h) == 0 && rmgui_fb_alloc(&base, W, H) == 0 &&
         rmgui_fb_alloc(&a, W, H) == 0 && rmgui_fb_alloc(&b, W, H) == 0;
    if (!ok) {
        expect(0, "oversized: alloc", "refused");
    } else {
        paint_card(&src, (rmgui_rect_t){0, 0, rect.w, rect.h}, (rmgui_rect_t){0, 0, rect.w, rect.h});
        background(&base);
        ts[0].scale_x_q16 = ts[0].scale_y_q16 = ONE / 4;
        ts[1].scale_x_q16 = 17000;
        ts[1].scale_y_q16 = 2 * ONE / 3;
        ts[1].rotation_turns_q16 = -1500;
        ts[1].opacity = 180;
        ts[1].filter = RMGUI_LAYER_FILTER_NEAREST;
        ts[2].offset_x_q16 = 400 * ONE;
        ts[2].offset_y_q16 = 3 * ONE;
        refused = rmgui_layer_begin(&capped, &a, rect, FULL, &ts[0], &shadow, &out) == -1;
        for (int i = 0; i < 3; ++i)
            same &= tiled_case(&whole, &capped, &base, &src, &a, &b, rect, FULL, &ts[i], &shadow);
        expect(refused && same, "an element beyond RMGUI_LAYER_MAX_PX composites as through an unbounded surface",
               "1100 x 60 at 100%: turned, nearest faded, direct");
    }
    rmgui_layer_free(&whole);
    rmgui_layer_free(&capped);
    rmgui_fb_free(&src);
    rmgui_fb_free(&base);
    rmgui_fb_free(&a);
    rmgui_fb_free(&b);
}

/*
 * Every rmgui_layer_composite refusal returns -1 and changes neither dst
 * nor the layer; a shadow-less composite needs no allocation, and a mask
 * of 1 x 1 casts only a shadow it holds whole. Catches validation after a
 * write, aliasing through a copied fb, and tiles a mask too small to hold
 * a BILINEAR tap pair.
 */
static void check_composite_refusals(void)
{
    rmgui_layer_t layer, zero, one, before;
    rmgui_layer_target_t out;
    rmgui_fb_t src = {0, 0, NULL}, wide = {0, 0, NULL};
    rmgui_layer_transform_t t = lift(), id = identity(), bad[3] = {lift(), lift(), lift()};
    rmgui_layer_shadow_t shadow = SHADOW, blurred = SHADOW, flat = SHADOW;
    const rmgui_rect_t tiny = {100, 100, 2, 2};
    int refused = 1, ok;
    memset(&layer, 0, sizeof layer);
    memset(&zero, 0, sizeof zero);
    memset(&one, 0, sizeof one);
    ok = rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) == 0 && rmgui_layer_alloc(&one, 1, 1, 1) == 0 &&
         rmgui_fb_alloc(&src, CARD.w, CARD.h) == 0 &&
         rmgui_fb_alloc(&wide, RMGUI_LAYER_SOURCE_MAX_PX + 1, 1) == 0;
    if (!ok) {
        expect(0, "composite refusals: alloc", "refused");
    } else {
        rmgui_fb_t surface_copy = layer.surface, mask_copy = layer.mask;
        const rmgui_rect_t element = {CARD.x, CARD.y, CARD.w, CARD.h};
        paint_card(&src, (rmgui_rect_t){0, 0, CARD.w, CARD.h}, (rmgui_rect_t){0, 0, CARD.w, CARD.h});
        bad[0].scale_x_q16 = 0;
        bad[1].scale_y_q16 = 64 * ONE + 1;
        bad[2].filter = (rmgui_layer_filter_t)2;
        blurred.blur_px = RMGUI_LAYER_BLUR_MAX + 1;
        flat.blur_px = 0;
        background(&g_dst);
        save(&g_dst);
        memcpy(&before, &layer, sizeof layer);
        refused &= rmgui_layer_composite(NULL, &g_dst, &src, element, FULL, &t, &shadow) == -1;
        refused &= rmgui_layer_composite(&layer, NULL, &src, element, FULL, &t, &shadow) == -1;
        refused &= rmgui_layer_composite(&layer, &g_dst, NULL, element, FULL, &t, &shadow) == -1;
        refused &= rmgui_layer_composite(&layer, &g_dst, &src, element, FULL, NULL, &shadow) == -1;
        refused &= rmgui_layer_composite(&layer, &g_dst, &src, (rmgui_rect_t){0, 0, 0, 5}, FULL, &t, NULL) == -1;
        refused &= rmgui_layer_composite(&layer, &g_dst, &src, (rmgui_rect_t){0, 0, CARD.w + 1, CARD.h}, FULL, &t, NULL) == -1;
        refused &= rmgui_layer_composite(&layer, &g_dst, &wide, (rmgui_rect_t){0, 0, RMGUI_LAYER_SOURCE_MAX_PX + 1, 1}, FULL, &t, NULL) == -1;
        for (int i = 0; i < 3; ++i)
            refused &= rmgui_layer_composite(&layer, &g_dst, &src, element, FULL, &bad[i], NULL) == -1;
        refused &= rmgui_layer_composite(&layer, &g_dst, &src, element, FULL, &t, &blurred) == -1;
        refused &= rmgui_layer_composite(&layer, &g_dst, &g_dst, element, FULL, &t, NULL) == -1;
        refused &= rmgui_layer_composite(&layer, &surface_copy, &src, element, FULL, &t, NULL) == -1;
        refused &= rmgui_layer_composite(&layer, &mask_copy, &src, element, FULL, &t, NULL) == -1;
        refused &= rmgui_layer_composite(&layer, &g_dst, &mask_copy, element, FULL, &t, NULL) == -1;
        refused &= rmgui_layer_composite(&zero, &g_dst, &src, element, FULL, &t, &flat) == -1;
        expect(refused && fb_equal(&g_dst, &g_saved) && memcmp(&before, &layer, sizeof layer) == 0 &&
                   zero_bytes(&zero, sizeof zero),
               "every invalid composite returns -1 and changes neither dst nor the layer",
               "NULLs, empty and oversized rects, scale, filter, blur, aliasing, no mask");
        expect(rmgui_layer_begin(&layer, &g_expect, element, FULL, &t, NULL, &out) == 0 &&
                   rmgui_layer_composite(&layer, &g_dst, &src, element, FULL, &t, NULL) == -1,
               "composite refuses while a begin is open", "open begin");
        rmgui_layer_end(&layer);
        expect(fb_equal(&g_dst, &g_saved) &&
                   rmgui_layer_composite(&zero, &g_dst, &src, element, FULL, &t, NULL) == 0 &&
                   !fb_equal(&g_dst, &g_saved),
               "an all-zero layer composites an element without a shadow", "zero layer");
        memcpy(&before, &one, sizeof one);
        save(&g_dst);
        refused = rmgui_layer_composite(&one, &g_dst, &src, tiny, FULL, &t, &flat) == -1 &&
                  rmgui_layer_begin(&one, &g_dst, tiny, FULL, &id, &flat, &out) == -1;
        expect(refused && fb_equal(&g_dst, &g_saved) && memcmp(&before, &one, sizeof one) == 0,
               "a 1 x 1 mask refuses a shadow it would have to tile", "1%, 2 x 2 rect, blur 0");
        expect(rmgui_layer_composite(&one, &g_dst, &src, (rmgui_rect_t){100, 100, 1, 1}, FULL, &t, &flat) == 0,
               "a 1 x 1 mask casts a shadow it holds whole", "1%, 1 x 1 rect, blur 0");
    }
    rmgui_layer_free(&layer);
    rmgui_layer_free(&one);
    rmgui_fb_free(&src);
    rmgui_fb_free(&wide);
}

/* ------------------------------------------------------------ domain */

/* The extremes of the transform domain on a small dst: smallest and largest
 * scales at 45 degrees, pivots and offsets at the int32 limits, a rect near
 * INT_MAX and INT_MIN, shadow offsets at the int limits, the largest blur
 * and rect. None overflows (UBSan in the native-san run), nothing lands
 * outside bounds ∩ clip, and a direct rect moved past INT_MAX gets an empty
 * clip. Catches an int64 product that exceeds 63 bits, or a box that is
 * formed in int before clipping. */
static void check_domain(void)
{
    enum { CASES = 6 };
    rmgui_layer_t layer;
    rmgui_fb_t small = {0, 0, NULL};
    rmgui_layer_transform_t ts[CASES];
    rmgui_rect_t rects[CASES];
    rmgui_layer_shadow_t far = SHADOW;
    int ok = 1;
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, RMGUI_LAYER_MAX_PX, RMGUI_LAYER_MAX_PX, 100) != 0 ||
        rmgui_fb_alloc(&small, 64, 48) != 0) {
        expect(0, "domain: alloc", "refused");
        rmgui_layer_free(&layer);
        return;
    }
    far.blur_px = RMGUI_LAYER_BLUR_MAX;
    for (int i = 0; i < CASES; ++i) {
        ts[i] = identity();
        ts[i].rotation_turns_q16 = 8192;
        rects[i] = (rmgui_rect_t){-500, -500, RMGUI_LAYER_MAX_PX, RMGUI_LAYER_MAX_PX};
    }
    ts[0].scale_x_q16 = ONE / 256;
    ts[0].scale_y_q16 = 64 * ONE;
    ts[1].scale_x_q16 = 64 * ONE;
    ts[1].scale_y_q16 = ONE / 256;
    ts[1].pivot_x_q16 = INT32_MIN;
    ts[1].pivot_y_q16 = INT32_MAX;
    ts[2].scale_x_q16 = ts[2].scale_y_q16 = 64 * ONE;
    ts[2].pivot_x_q16 = INT32_MAX;
    ts[2].offset_y_q16 = INT32_MIN;
    ts[3].offset_x_q16 = INT32_MAX;
    ts[3].scale_x_q16 = ONE / 256;
    rects[3] = (rmgui_rect_t){INT_MAX - 10, INT_MIN + 5, 7, 9};
    ts[4] = identity();
    ts[4].offset_x_q16 = 100 * ONE;
    rects[4] = (rmgui_rect_t){INT_MAX - 10, 0, 7, 9};
    ts[5].rotation_turns_q16 = INT32_MAX;
    ts[5].scale_x_q16 = ts[5].scale_y_q16 = ONE / 256;
    for (int i = 0; i < CASES; ++i) {
        size_t inside;
        ok &= outside_writes(&layer, &small, rects[i], (rmgui_rect_t){0, 0, 64, 48}, &ts[i], &far, &inside) == 0;
        far.offset_x = i & 1 ? INT_MIN : INT_MAX;
        far.offset_y = i & 1 ? INT_MAX : INT_MIN;
        ok &= outside_writes(&layer, &small, rects[i], (rmgui_rect_t){0, 0, 64, 48}, &ts[i], &far, &inside) == 0;
        far.offset_x = far.offset_y = 0;
        ok &= outside_writes(&layer, &small, rects[i], (rmgui_rect_t){0, 0, 64, 48}, &ts[i], NULL, &inside) == 0;
    }
    rmgui_layer_target_t out;
    expect(rmgui_layer_begin(&layer, &small, rects[4], (rmgui_rect_t){0, 0, 64, 48}, &ts[4], NULL, &out) == 0 &&
               out.fb == &small && out.clip.w == 0 && out.clip.h == 0,
           "a direct rect moved past INT_MAX gets an empty clip", "rect.x = INT_MAX - 10, +100 px");
    rmgui_layer_end(&layer);
    rmgui_rect_t huge = rmgui_layer_bounds((rmgui_rect_t){INT_MAX - 3, INT_MIN, 50, 50}, &ts[4], NULL, 100);
    expect(huge.x == INT_MAX && huge.w == 0 && huge.y == INT_MIN && huge.h == 51,
           "bounds saturate at the int range", "x past INT_MAX, y at INT_MIN");
    expect(ok, "domain extremes stay inside bounds and clip", "6 transforms x 3 shadows");
    rmgui_fb_free(&small);
    rmgui_layer_free(&layer);
}

/*
 * The largest sources rmgui_layer_composite takes, RMGUI_LAYER_SOURCE_MAX_PX
 * x 2 and 2 x RMGUI_LAYER_SOURCE_MAX_PX, at the transform extremes of
 * check_domain (with pivots at the int32 limits), with the largest 400%
 * blur tiled through a 2 x 2 layer and without a shadow, on a small dst:
 * none overflows (UBSan in the native-san run), nothing lands outside
 * bounds ∩ clip, and something lands inside. Catches bounds still capped
 * at the surface extent, and an intermediate that overflows at the source
 * extent.
 */
static void check_source_domain(void)
{
    enum { CASES = 5, BIG = RMGUI_LAYER_SOURCE_MAX_PX };
    rmgui_layer_t layer;
    rmgui_fb_t wide = {0, 0, NULL}, tall = {0, 0, NULL}, small = {0, 0, NULL};
    rmgui_layer_transform_t ts[CASES];
    rmgui_layer_shadow_t far = SHADOW;
    const rmgui_rect_t clip = {0, 0, 64, 48};
    int ok = 1;
    size_t inside_total = 0;
    memset(&layer, 0, sizeof layer);
    if (rmgui_layer_alloc(&layer, 2, 2, 400) != 0 || rmgui_fb_alloc(&wide, BIG, 2) != 0 ||
        rmgui_fb_alloc(&tall, 2, BIG) != 0 || rmgui_fb_alloc(&small, 64, 48) != 0) {
        expect(0, "source domain: alloc", "refused");
    } else {
        paint_random(&wide, (rmgui_rect_t){0, 0, BIG, 2});
        paint_random(&tall, (rmgui_rect_t){0, 0, 2, BIG});
        far.blur_px = 4 * RMGUI_LAYER_BLUR_MAX;
        for (int i = 0; i < CASES; ++i) {
            ts[i] = identity();
            ts[i].rotation_turns_q16 = 8192;
        }
        ts[0].scale_x_q16 = ONE / 256;
        ts[0].scale_y_q16 = 64 * ONE;
        ts[1].scale_x_q16 = 64 * ONE;
        ts[1].scale_y_q16 = ONE / 256;
        ts[1].pivot_x_q16 = INT32_MIN;
        ts[1].pivot_y_q16 = INT32_MAX;
        ts[2].scale_x_q16 = ts[2].scale_y_q16 = 64 * ONE;
        ts[2].pivot_x_q16 = INT32_MAX;
        ts[2].pivot_y_q16 = INT32_MIN;
        ts[3].scale_x_q16 = ts[3].scale_y_q16 = ONE / 256;
        ts[4].rotation_turns_q16 = 1000;
        for (int i = 0; i < 2 * CASES; ++i) {
            const rmgui_fb_t *src = i < CASES ? &wide : &tall;
            rmgui_rect_t rect = i < CASES ? (rmgui_rect_t){32 - BIG / 2, 20, BIG, 2}
                                          : (rmgui_rect_t){30, 24 - BIG / 2, 2, BIG};
            for (int shadowed = 0; shadowed < 2; ++shadowed) {
                const rmgui_layer_shadow_t *s = shadowed ? &far : NULL;
                size_t inside = 0;
                sentinel_fill(&small);
                ok &= rmgui_layer_composite(&layer, &small, src, rect, clip, &ts[i % CASES], s) == 0 &&
                      writes_outside(&small, rmgui_layer_bounds(rect, &ts[i % CASES], s, 400), clip,
                                     &inside) == 0;
                inside_total += inside;
            }
        }
        expect(ok && inside_total > 0, "source-extent extremes stay inside bounds and clip",
               "5 transforms x 2 sources x 2 shadows");
    }
    rmgui_fb_free(&wide);
    rmgui_fb_free(&tall);
    rmgui_fb_free(&small);
    rmgui_layer_free(&layer);
}

/* ------------------------------------------------------------ digest */

static uint32_t fnv;

static void hash_fb(const rmgui_fb_t *fb)
{
    for (size_t i = 0; i < fb_bytes(fb); ++i) {
        fnv ^= fb->pixels[i];
        fnv *= 16777619u;
    }
}

/* A fixed scene: the lifted card with its shadow, a faded nearest card, a
 * glow at identity (direct path), a sub-pixel slide, a half turn, and a
 * 1100 px element composited from a caller fb with its glow tiled through
 * a 1 x 1 layer. */
static int print_digest(void)
{
    rmgui_layer_t layer, tiled;
    rmgui_layer_transform_t t;
    rmgui_fb_t src = {0, 0, NULL};
    const rmgui_rect_t wide = {-390, 150, 1100, 60};
    int rc = 0;
    memset(&layer, 0, sizeof layer);
    memset(&tiled, 0, sizeof tiled);
    if (rmgui_layer_alloc(&layer, CARD.w, CARD.h, 100) != 0 ||
        rmgui_layer_alloc(&tiled, 1, 1, 100) != 0 || rmgui_fb_alloc(&src, wide.w, wide.h) != 0) {
        printf("FAIL the digest scene's allocations were refused\n");
        rmgui_layer_free(&layer);
        rmgui_layer_free(&tiled);
        return 1;
    }
    fnv = 2166136261u;
    background(&g_dst);
    t = lift();
    rc |= layered(&layer, &g_dst, CARD, FULL, &t, &SHADOW);
    t.filter = RMGUI_LAYER_FILTER_NEAREST;
    t.opacity = 180;
    t.rotation_turns_q16 = -3000;
    rc |= layered(&layer, &g_dst, (rmgui_rect_t){150, 120, 140, 80}, FULL, &t, &SHADOW);
    t = identity();
    rc |= layered(&layer, &g_dst, (rmgui_rect_t){20, 170, 120, 50}, FULL, &t, &GLOW);
    t.offset_x_q16 = 5 * ONE + 12345;
    t.opacity = 220;
    rc |= layered(&layer, &g_dst, (rmgui_rect_t){180, 10, 120, 50}, FULL, &t, NULL);
    t = lift();
    t.rotation_turns_q16 = 32768 + 900;
    rc |= layered(&layer, &g_dst, (rmgui_rect_t){10, 10, 100, 60}, (rmgui_rect_t){0, 0, 200, 100}, &t, &GLOW);
    paint_card(&src, (rmgui_rect_t){0, 0, wide.w, wide.h}, (rmgui_rect_t){0, 0, wide.w, wide.h});
    t = lift();
    t.scale_x_q16 = t.scale_y_q16 = ONE / 4;
    rc |= rmgui_layer_composite(&tiled, &g_dst, &src, wide, FULL, &t, &GLOW);
    hash_fb(&g_dst);
    hash_fb(&layer.mask);
    hash_fb(&tiled.mask);
    rmgui_layer_free(&layer);
    rmgui_layer_free(&tiled);
    rmgui_fb_free(&src);
    if (rc != 0) {
        printf("FAIL a digest scene begin or composite was refused\n");
        return 1;
    }
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

static int setup(const char *font_path)
{
    size_t length = 0;
    g_font_bytes = load_file(font_path, &length);
    if (g_font_bytes == NULL || rmgui_font_init(&g_font, g_font_bytes, length) != 0) {
        printf("FAIL font %s: not readable, or refused by rmgui_font_init\n", font_path);
        return -1;
    }
    if (rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL,
                            14, 100, &g_rs) != 0) {
        printf("FAIL the BUTTON style did not resolve\n");
        return -1;
    }
    g_rs.background.a = 160;
    if (rmgui_fb_alloc(&g_dst, W, H) != 0 || rmgui_fb_alloc(&g_expect, W, H) != 0 ||
        rmgui_fb_alloc(&g_saved, W, H) != 0) {
        printf("FAIL the test framebuffers could not be allocated\n");
        return -1;
    }
    return 0;
}

static void teardown(void)
{
    rmgui_fb_free(&g_dst);
    rmgui_fb_free(&g_expect);
    rmgui_fb_free(&g_saved);
    free(g_font_bytes);
}

int main(int argc, char **argv)
{
    int digest = argc == 3 && strcmp(argv[1], "--digest") == 0;
    int rc;
    if (!digest && argc != 2) {
        fprintf(stderr, "usage: test-layer [--digest] FONT\n");
        return 2;
    }
    if (setup(argv[argc - 1]) != 0) {
        teardown();
        return 1;
    }
    if (digest) {
        rc = print_digest();
        teardown();
        return rc;
    }
    check_identity();
    check_whole_pixel_offset();
    check_full_turn();
    check_subpixel();
    check_mask_cache();
    check_mask_falloff();
    check_glow_hollow();
    check_failed_alloc();
    check_scale_limits();
    check_refusals();
    check_bounds();
    check_opacity_zero();
    check_premultiplied();
    check_reference();
    check_mask_differential();
    check_composite_differential();
    check_flat_run_differential();
    check_domain();
    check_tiled_differential();
    check_tiled_seams();
    check_tiled_oversized();
    check_composite_refusals();
    check_source_domain();
    teardown();
    if (failures != 0)
        return 1;
    printf("layer: direct path, surface composite, distance-falloff shadow mask, hollow "
           "glow, tiled mask and oversized composite, bounds and refusal contract PASS\n");
    return 0;
}
