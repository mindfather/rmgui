/* Independent per-pixel model: region membership, rational nearest-point
 * search for stretching, interval membership for repeat sampling, scalar
 * tint and over. Whole-frame equality includes the unpainted guard bands. */
#include "rmgui/rmgui.h"

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const rmgui_color_t WHITE = {255, 255, 255, 255};
static const rmgui_rect_t ALL = {INT_MIN / 2, INT_MIN / 2, INT_MAX, INT_MAX};

static uint8_t *pixel(const rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
}

static void ground(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            uint8_t *p = pixel(fb, x, y);
            for (int c = 0; c < 4; ++c)
                p[c] = (uint8_t)(x * 37 + y * 71 + c * 53);
        }
}

static int contains(rmgui_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
        (int64_t)x - r.x < r.w && (int64_t)y - r.y < r.h;
}

static int rounded(int64_t numerator, int64_t denominator)
{
    int64_t q = numerator / denominator, rem = numerator % denominator;
    return (int)(q + (rem * 2 >= denominator));
}

static int nearest(int64_t i, int64_t d, int s)
{
    if (d == 1) return 0;
    int best = 0;
    int64_t distance = INT64_MAX;
    for (int k = 0; k < s; ++k) {
        int64_t delta = (int64_t)k * (d - 1) - i * (s - 1);
        if (delta < 0) delta = -delta;
        if (delta <= distance) { best = k; distance = delta; }
    }
    return best;
}

static int repeated(int64_t offset, int s, int scale)
{
    int64_t period = rounded((int64_t)s * scale, 100);
    if (period < 1) period = 1;
    int64_t phase = offset - (offset / period) * period;
    if (phase < 0) phase += period;
    int sample = 0;
    while (sample + 1 < s && (int64_t)(sample + 1) * period <= phase * s)
        ++sample;
    return sample;
}

static void composite(uint8_t *d, const uint8_t *s, rmgui_color_t tint)
{
    unsigned t[4] = {tint.r, tint.g, tint.b, tint.a};
    unsigned top[4];
    for (int c = 0; c < 4; ++c)
        top[c] = (unsigned)rounded(s[c] * t[c], 255);
    for (int c = 0; c < 3; ++c)
        d[c] = (uint8_t)rounded(top[c] * top[3] + d[c] * (255 - top[3]), 255);
    d[3] = (uint8_t)(top[3] + rounded(d[3] * (255 - top[3]), 255));
}

/* Derive region membership from cumulative destination boundaries. */
static int patch_axis(int coordinate, int start, int extent, int source,
                      int near, int far, int scale, int *region,
                      int64_t *offset, int64_t *length, int *count)
{
    int64_t a = rounded((int64_t)near * scale, 100);
    int64_t b = rounded((int64_t)far * scale, 100);
    if (a + b > extent) {
        a = (int64_t)((uint64_t)extent * (uint64_t)a / (uint64_t)(a + b));
        b = extent - a;
    }
    int64_t bounds[4] = {0, a, extent - b, extent};
    int sizes[3] = {near, source - near - far, far};
    int64_t pos = (int64_t)coordinate - start;
    int base = 0;
    for (int k = 0; k < 3; ++k) {
        if (pos >= bounds[k] && pos < bounds[k + 1]) {
            *region = k; *offset = pos - bounds[k];
            *length = bounds[k + 1] - bounds[k]; *count = sizes[k];
            return base;
        }
        base += sizes[k];
    }
    assert(0);
    return 0;
}

static void oracle(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t dst,
                   const rmgui_fb_t *sheet, rmgui_rect_t src,
                   const rmgui_nine_patch_t *patch, int ox, int oy,
                   int scale, rmgui_color_t tint)
{
    for (int y = 0; y < fb->height; ++y) {
        for (int x = 0; x < fb->width; ++x) {
            int sx, sy;
            if (!contains(dst, x, y) || !contains(clip, x, y)) continue;
            if (patch == NULL) {
                sx = repeated((int64_t)x - ox, src.w, scale);
                sy = repeated((int64_t)y - oy, src.h, scale);
            } else {
                int cx, cy, sw, sh;
                int64_t ix, iy, dw, dh;
                sx = patch_axis(x, dst.x, dst.w, src.w, patch->insets.left,
                    patch->insets.right, scale, &cx, &ix, &dw, &sw);
                sy = patch_axis(y, dst.y, dst.h, src.h, patch->insets.top,
                    patch->insets.bottom, scale, &cy, &iy, &dh, &sh);
                if (sw == 0 || sh == 0 || (cx == 1 && cy == 1 && patch->skip_center))
                    continue;
                int tile = cx == 1 && cy == 1 ? patch->tile_center : patch->tile_edges;
                sx += cx == 1 && tile ? repeated(ix, sw, scale) : nearest(ix, dw, sw);
                sy += cy == 1 && tile ? repeated(iy, sh, scale) : nearest(iy, dh, sh);
            }
            composite(pixel(fb, x, y), pixel(sheet, src.x + sx, src.y + sy), tint);
        }
    }
}

static void compare(rmgui_fb_t *actual, rmgui_fb_t *expected,
                    const rmgui_fb_t *sheet, rmgui_rect_t src,
                    rmgui_rect_t dst, rmgui_rect_t clip,
                    const rmgui_nine_patch_t *patch, int ox, int oy,
                    int scale, rmgui_color_t tint)
{
    ground(actual); ground(expected);
    size_t bytes = (size_t)actual->width * (size_t)actual->height * 4;
    int result = patch == NULL ? rmgui_draw_tile(actual, clip, dst, sheet, src, ox, oy, scale, tint) :
        rmgui_draw_nine_patch(actual, clip, dst, sheet, src, patch, scale, tint);
    assert(result == 0);
    oracle(expected, clip, dst, sheet, src, patch, ox, oy, scale, tint);
    assert(memcmp(actual->pixels, expected->pixels, bytes) == 0);
}

static void check_pixels(rmgui_fb_t *fb, rmgui_fb_t *ref, const rmgui_fb_t *sheet)
{
    static const int scales[] = {1, 100, 125, 150, 200, 400};
    static const rmgui_rect_t rects[] = {
        {7,8,43,29}, {-5,-3,32,26}, {8,9,1,1}, {8,9,3,2},
        {INT_MAX-3, INT_MIN, 20, INT_MAX},
        {INT_MIN, INT_MIN, INT_MAX, INT_MAX},
        {-10,-10,INT_MAX,INT_MAX}, {8,9,0,9}, {8,9,9,-1}
    };
    static const rmgui_nine_patch_t patches[] = {
        {{2,2,3,2},0,0,0}, {{2,2,3,2},1,0,0}, {{2,2,3,2},1,1,0},
        {{2,2,3,2},0,1,1}, {{2,0,3,0},1,0,0}, {{0,2,0,2},0,1,0},
        {{0,0,0,0},1,1,0}, {{4,3,4,4},1,1,0}
    };
    static const rmgui_color_t tints[] = {{255,255,255,255}, {127,209,51,143}, {0,255,255,0}};
    rmgui_rect_t src = {2,1,8,7};
    for (size_t s = 0; s < sizeof scales / sizeof *scales; ++s) {
        for (size_t r = 0; r < sizeof rects / sizeof *rects; ++r) {
            for (size_t p = 0; p < sizeof patches / sizeof *patches; ++p) {
                for (size_t t = 0; t < sizeof tints / sizeof *tints; ++t)
                    compare(fb, ref, sheet, src, rects[r], (rmgui_rect_t){3,4,53,37},
                            &patches[p], 0, 0, scales[s], tints[t]);
            }
            for (size_t t = 0; t < sizeof tints / sizeof *tints; ++t) {
                compare(fb, ref, sheet, src, rects[r], ALL, NULL,
                        -17, 23, scales[s], tints[t]);
                compare(fb, ref, sheet, src, rects[r], (rmgui_rect_t){3,4,53,37}, NULL,
                        INT_MAX, INT_MIN, scales[s], tints[t]);
            }
        }
        /* An actual 3x1 strip, and a one-pixel-wide pinstripe at 125/150%. */
        rmgui_nine_patch_t strip = {{1,0,1,0},1,0,0};
        compare(fb, ref, sheet, (rmgui_rect_t){2,1,3,1}, rects[0], ALL, &strip,0,0,scales[s],WHITE);
        compare(fb, ref, sheet, (rmgui_rect_t){2,1,1,4}, rects[0], ALL, NULL,0,-3,scales[s],WHITE);
        rmgui_nine_patch_t square = {{1,1,1,1},0,0,0};
        compare(fb, ref, sheet, (rmgui_rect_t){2,1,3,3}, rects[0], ALL, &square,0,0,scales[s],WHITE);
        square.insets = (rmgui_nine_insets_t){0,1,0,1};
        compare(fb, ref, sheet, (rmgui_rect_t){2,1,1,3}, rects[0], ALL, &square,0,0,scales[s],WHITE);
        compare(fb, ref, sheet, src, rects[0], (rmgui_rect_t){INT_MAX,INT_MAX,INT_MAX,INT_MAX},
                &patches[0],0,0,scales[s],WHITE);
        compare(fb, ref, sheet, src, rects[0], (rmgui_rect_t){INT_MIN,INT_MIN,INT_MAX,INT_MAX},
                NULL,0,0,scales[s],WHITE);
    }
}

static void check_origins(rmgui_fb_t *a, rmgui_fb_t *b, const rmgui_fb_t *sheet)
{
    rmgui_rect_t src = {1,1,7,5}, first = {4,4,29,27}, moved = {8,8,35,30};
    ground(a); ground(b);
    assert(rmgui_draw_tile(a, ALL, first, sheet, src, -7, -11, 150, WHITE) == 0);
    assert(rmgui_draw_tile(b, ALL, moved, sheet, src, -7, -11, 150, WHITE) == 0);
    for (int y = 8; y < 31; ++y)
        for (int x = 8; x < 33; ++x)
            assert(memcmp(pixel(a,x,y), pixel(b,x,y), 4) == 0);
    ground(b);
    assert(rmgui_draw_tile(b, ALL, first, sheet, src, -6, -11, 150, WHITE) == 0);
    int changed = 0;
    for (int y = 4; y < 31; ++y)
        for (int x = 5; x < 33; ++x) {
            if (memcmp(pixel(a,x,y), pixel(b,x,y), 4) != 0) changed = 1;
        }
    assert(changed);
    ground(a);
    oracle(a, ALL, first, sheet, src, NULL, -6, -11, 150, WHITE);
    assert(memcmp(a->pixels,b->pixels,(size_t)a->width * (size_t)a->height * 4) == 0);
}

static void check_refusals(rmgui_fb_t *fb, const rmgui_fb_t *sheet)
{
    uint8_t before[64 * 48 * 4];
    rmgui_rect_t dst = {2,3,30,20}, src = {1,1,8,7};
    rmgui_nine_patch_t patch = {{2,2,2,2},0,0,0};
    rmgui_fb_t empty = {0};
    ground(fb); memcpy(before,fb->pixels,sizeof before);
    assert(rmgui_draw_tile(NULL,ALL,dst,sheet,src,0,0,100,WHITE) == -1);
    assert(rmgui_draw_tile(fb,ALL,dst,NULL,src,0,0,100,WHITE) == -1);
    assert(rmgui_draw_tile(fb,ALL,dst,&empty,src,0,0,100,WHITE) == -1);
    assert(rmgui_draw_nine_patch(fb,ALL,dst,sheet,src,NULL,100,WHITE) == -1);
    assert(rmgui_draw_nine_patch(NULL,ALL,dst,sheet,src,&patch,100,WHITE) == -1);
    assert(rmgui_draw_nine_patch(fb,ALL,dst,NULL,src,&patch,100,WHITE) == -1);
    assert(rmgui_draw_tile(fb,ALL,dst,fb,src,0,0,100,WHITE) == -1);
    rmgui_fb_t alias = *fb;
    assert(rmgui_draw_nine_patch(fb,ALL,dst,&alias,src,&patch,100,WHITE) == -1);
    static const int invalid_scales[] = {INT_MIN,-1,0,401,INT_MAX};
    for (size_t i = 0; i < sizeof invalid_scales / sizeof *invalid_scales; ++i) {
        assert(rmgui_draw_tile(fb,ALL,dst,sheet,src,0,0,invalid_scales[i],WHITE) == -1);
        assert(rmgui_draw_nine_patch(fb,ALL,dst,sheet,src,&patch,invalid_scales[i],WHITE) == -1);
    }
    static const rmgui_rect_t invalid_src[] = {
        {-1,0,2,2}, {0,-1,2,2}, {0,0,0,1}, {0,0,1,-1},
        {INT_MAX,0,INT_MAX,1}, {0,INT_MAX,1,INT_MAX}, {1,1,100,100}
    };
    for (size_t i = 0; i < sizeof invalid_src / sizeof *invalid_src; ++i) {
        assert(rmgui_draw_tile(fb,ALL,dst,sheet,invalid_src[i],0,0,100,WHITE) == -1);
        assert(rmgui_draw_nine_patch(fb,ALL,dst,sheet,invalid_src[i],&patch,100,WHITE) == -1);
    }
    static const rmgui_nine_insets_t bad[] = {
        {-1,0,0,0}, {0,-1,0,0}, {0,0,-1,0}, {0,0,0,-1},
        {INT_MAX,0,INT_MAX,0}, {0,INT_MAX,0,INT_MAX}, {5,0,4,0}, {0,4,0,4}
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        patch.insets = bad[i];
        assert(rmgui_draw_nine_patch(fb,ALL,dst,sheet,src,&patch,100,WHITE) == -1);
    }
    patch.insets = (rmgui_nine_insets_t){1,1,1,1};
    assert(rmgui_draw_nine_patch(&empty,ALL,dst,sheet,src,&patch,100,WHITE) == 0);
    assert(rmgui_draw_tile(&empty,ALL,dst,sheet,src,0,0,100,WHITE) == 0);
    assert(rmgui_draw_tile(fb,(rmgui_rect_t){0,0,0,9},dst,sheet,src,0,0,100,WHITE) == 0);
    assert(rmgui_draw_nine_patch(fb,(rmgui_rect_t){0,0,9,0},dst,sheet,src,&patch,100,WHITE) == 0);
    assert(memcmp(before,fb->pixels,sizeof before) == 0);
}

static void digest_scene(rmgui_fb_t *fb, const rmgui_fb_t *sheet)
{
    ground(fb);
    rmgui_nine_patch_t patch = {{2,2,2,2},1,1,0};
    assert(rmgui_draw_tile(fb,ALL,(rmgui_rect_t){0,0,64,48},sheet,
        (rmgui_rect_t){1,2,7,5},-9,3,125,WHITE) == 0);
    assert(rmgui_draw_nine_patch(fb,(rmgui_rect_t){3,2,57,41},
        (rmgui_rect_t){6,7,47,31},sheet,(rmgui_rect_t){2,1,8,7},&patch,150,
        (rmgui_color_t){113,235,176,193}) == 0);
    patch.skip_center = 1;
    assert(rmgui_draw_nine_patch(fb,ALL,(rmgui_rect_t){39,30,3,4},sheet,
        (rmgui_rect_t){2,1,8,7},&patch,400,WHITE) == 0);
    uint32_t digest = UINT32_C(2166136261);
    for (size_t i = 0; i < (size_t)fb->width * (size_t)fb->height * 4; ++i)
        digest = (digest ^ fb->pixels[i]) * UINT32_C(16777619);
    printf("digest=%08x\n", (unsigned)digest);
}

int main(int argc, char **argv)
{
    rmgui_fb_t fb = {0}, ref = {0}, sheet = {0};
    assert(rmgui_fb_alloc(&fb,64,48) == 0);
    assert(rmgui_fb_alloc(&ref,64,48) == 0);
    assert(rmgui_fb_alloc(&sheet,12,10) == 0);
    ground(&sheet);
    /* Alternating opaque, transparent and fractional alpha makes copying,
     * tint-after-over and double-compositing differ from the oracle. */
    for (int y = 0; y < sheet.height; ++y)
        for (int x = 0; x < sheet.width; ++x)
            pixel(&sheet,x,y)[3] = (uint8_t)((x+y)%3 == 0 ? 255 : (x+y)%3 == 1 ? 0 : 117);
    uint8_t sheet_before[12 * 10 * 4];
    memcpy(sheet_before,sheet.pixels,sizeof sheet_before);
    if (argc == 2 && strcmp(argv[1],"--digest") == 0)
        digest_scene(&fb,&sheet);
    else {
        check_pixels(&fb,&ref,&sheet);
        check_origins(&fb,&ref,&sheet);
        check_refusals(&fb,&sheet);
    }
    assert(memcmp(sheet_before,sheet.pixels,sizeof sheet_before) == 0);
    rmgui_fb_free(&sheet); rmgui_fb_free(&ref); rmgui_fb_free(&fb);
    return 0;
}
