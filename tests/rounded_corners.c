/* Independent strict-grid fill, side-border and unbounded-glow checks. */
#include <rmgui/rounded.h>

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define W 23
#define H 21
static uint8_t *pixels, expected[W * H * 4];
static rmgui_fb_t fb;
static const rmgui_rect_t all = {0, 0, W, H};
static const rmgui_color_t ink = {71, 179, 233, 197};

static void reset(void)
{
    for (unsigned i = 0; i < sizeof expected; ++i)
        pixels[i] = (uint8_t)(i * 37 + i / 11);
    memcpy(expected, pixels, sizeof expected);
}

static int in_rect(rmgui_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
        x < (int64_t)r.x + r.w && y < (int64_t)r.y + r.h;
}

static void composite(int x, int y, unsigned alpha, rmgui_draw_mode_t mode)
{
    uint8_t *p = expected + ((size_t)y * W + (size_t)x) * 4;
    unsigned source[4] = {ink.r, ink.g, ink.b, 255};
    for (int k = 0; k < 4; ++k) {
        unsigned value = mode == RMGUI_DRAW_MODE_ADD ?
            p[k] + (source[k] * alpha + 127) / 255 :
            (source[k] * alpha + p[k] * (255 - alpha) + 127) / 255;
        p[k] = (uint8_t)(value > 255 ? 255 : value);
    }
}

/* Use the four independent corner squares rather than quadrant selection.
 * These oracle scenes are small enough that their Q8 squares fit uint64_t. */
static int contains(rmgui_rect_t r, rmgui_corner_radii_t radii,
                      int64_t x, int64_t y)
{
    int64_t l = (int64_t)r.x * 256, t = (int64_t)r.y * 256;
    int64_t right = ((int64_t)r.x + r.w) * 256;
    int64_t bottom = ((int64_t)r.y + r.h) * 256;
    int values[4] = {radii.top_left, radii.top_right,
                     radii.bottom_right, radii.bottom_left};
    int limit = (r.w < r.h ? r.w : r.h) / 2;
    if (x <= l || x >= right || y <= t || y >= bottom)
        return 0;
    for (int k = 0; k < 4; ++k) {
        int radius = values[k] < 0 ? 0 : values[k] > limit ? limit : values[k];
        int64_t rad = (int64_t)radius * 256;
        int right_side = k == 1 || k == 2, bottom_side = k >= 2;
        int64_t cx = right_side ? right - rad : l + rad;
        int64_t cy = bottom_side ? bottom - rad : t + rad;
        if ((right_side ? x > cx : x < cx) &&
            (bottom_side ? y > cy : y < cy)) {
            int64_t dx = x - cx, dy = y - cy;
            if (dx * dx + dy * dy >= rad * rad)
                return 0;
        }
    }
    return 1;
}

static void fills(void)
{
    const rmgui_rect_t boxes[] = {{2, 3, 17, 15}, {-4, -2, 19, 18},
        {4, 4, 1, 1}, {0, 0, W, H}, {20, 18, 8, 9}};
    const rmgui_rect_t clips[] = {{0, 0, W, H}, {5, 2, 12, 15},
        {-7, -8, 14, 19}, {INT_MAX, INT_MIN, INT_MAX, INT_MAX}};
    const rmgui_corner_radii_t radii[] = {{0, 0, 0, 0}, {7, 0, 2, 5},
        {0, 7, 5, 2}, {INT_MIN, INT_MAX, -1, 3}, {INT_MAX, INT_MAX, INT_MAX, INT_MAX}};
    for (unsigned b = 0; b < sizeof boxes / sizeof boxes[0]; ++b)
        for (unsigned c = 0; c < sizeof clips / sizeof clips[0]; ++c)
            for (unsigned r = 0; r < sizeof radii / sizeof radii[0]; ++r)
                for (int m = 0; m < 2; ++m) {
                    rmgui_draw_mode_t mode = m ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
                    reset();
                    assert(rmgui_draw_fill_rounded_corners(&fb, clips[c], boxes[b],
                        radii[r], ink, mode) == 0);
                    for (int y = 0; y < H; ++y)
                        for (int x = 0; x < W; ++x) {
                            if (!in_rect(clips[c], x, y))
                                continue;
                            unsigned coverage = 0;
                            for (int sy = 0; sy < 16; ++sy)
                                for (int sx = 0; sx < 16; ++sx)
                                    coverage += (unsigned)contains(boxes[b], radii[r],
                                        (int64_t)x * 256 + sx * 16 + 8,
                                        (int64_t)y * 256 + sy * 16 + 8);
                            composite(x, y, (ink.a * coverage + 128) / 256, mode);
                        }
                    assert(memcmp(expected, pixels, sizeof expected) == 0);
                }
}

static void insets_and_borders(void)
{
    const rmgui_rect_t box = {2, 3, 17, 15};
    const rmgui_insets_t sides[] = {{0, 0, 0, 0}, {1, 2, 3, 4},
        {0, 17, 0, 0}, {15, 0, 0, 0}, {7, 8, 8, 9},
        {0, 0, 0, 4}, {0, 3, 0, 0}, {2, 0, 0, 0}, {0, 0, 5, 0}};
    const rmgui_rect_t clips[] = {{0, 0, W, H}, {5, 7, 9, 6}, {-9, -8, 12, 20}};
    for (unsigned i = 0; i < sizeof sides / sizeof sides[0]; ++i) {
        rmgui_rect_t inner = {0};
        assert(rmgui_rect_inset(box, sides[i], &inner) == 0);
        assert(inner.x == box.x + sides[i].left);
        assert(inner.y == box.y + sides[i].top);
        assert(inner.w == box.w - sides[i].left - sides[i].right);
        assert(inner.h == box.h - sides[i].top - sides[i].bottom);
        for (unsigned c = 0; c < sizeof clips / sizeof clips[0]; ++c)
            for (int m = 0; m < 2; ++m) {
                rmgui_draw_mode_t mode = m ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
                reset();
                assert(rmgui_draw_border_rect(&fb, clips[c], box, sides[i], ink, mode) == 0);
                for (int y = 0; y < H; ++y)
                    for (int x = 0; x < W; ++x)
                        if (in_rect(box, x, y) && in_rect(clips[c], x, y) &&
                            !in_rect(inner, x, y))
                            composite(x, y, ink.a, mode);
                assert(memcmp(expected, pixels, sizeof expected) == 0);
            }
    }
    rmgui_rect_t rect = {INT_MIN, INT_MIN, INT_MAX, INT_MAX};
    assert(rmgui_rect_inset(rect, (rmgui_insets_t){INT_MAX, 0, 0, INT_MAX}, &rect) == 0);
    assert(rect.x == -1 && rect.y == -1 && rect.w == 0 && rect.h == 0);
    assert(rmgui_rect_inset((rmgui_rect_t){INT_MAX, INT_MIN, 0, 0},
        (rmgui_insets_t){0}, &rect) == 0);
    assert(rect.x == INT_MAX && rect.y == INT_MIN && rect.w == 0 && rect.h == 0);
}

static uint64_t root_round(uint64_t value)
{
    uint64_t low = 0, high = 1;
    while (high * high <= value)
        high *= 2;
    while (low + 1 < high) {
        uint64_t mid = low + (high - low) / 2;
        if (mid * mid <= value) low = mid;
        else high = mid;
    }
    return value - low * low > low ? low + 1 : low;
}

static void large_glows(void)
{
    const rmgui_rect_t box = {7, 6, 5, 7};
    const rmgui_corner_radii_t square = {0};
    const int blurs[] = {65, 256, 1024};
    for (unsigned i = 0; i < sizeof blurs / sizeof blurs[0]; ++i)
        for (int m = 0; m < 2; ++m) {
            rmgui_draw_mode_t mode = m ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
            reset();
            assert(rmgui_draw_glow_rounded(&fb, all, box, square, blurs[i], ink, mode) == 0);
            uint64_t b = (uint64_t)blurs[i] * 256, denominator = b * b * b;
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    int64_t px = (int64_t)x * 256 + 128;
                    int64_t py = (int64_t)y * 256 + 128;
                    int64_t dx = px < box.x * 256 ? box.x * 256 - px :
                        px > (box.x + box.w) * 256 ? px - (box.x + box.w) * 256 : 0;
                    int64_t dy = py < box.y * 256 ? box.y * 256 - py :
                        py > (box.y + box.h) * 256 ? py - (box.y + box.h) * 256 : 0;
                    if (dx == 0 && dy == 0)
                        continue;
                    uint64_t d = root_round((uint64_t)(dx * dx + dy * dy));
                    if (d < b) {
                        uint64_t numerator = ink.a * (b - d) * (b - d) * (b + 2 * d);
                        composite(x, y, (unsigned)((numerator + denominator / 2) / denominator), mode);
                    }
                }
            assert(memcmp(expected, pixels, sizeof expected) == 0);
        }
    /* Exact half-distance exercises the top of the positive-int domain;
     * smoothstep at one half is exactly one half, with alpha halves up. */
    const int huge[] = {65537, 16777217, INT_MAX};
    for (unsigned i = 0; i < sizeof huge / sizeof huge[0]; ++i) {
        reset();
        rmgui_rect_t distant = {huge[i] / 2 + 1, -2, 10, 10};
        assert(rmgui_draw_glow_rounded(&fb, (rmgui_rect_t){0, 0, 1, 1}, distant,
            square, huge[i], ink, RMGUI_DRAW_MODE_OVER) == 0);
        composite(0, 0, (ink.a + 1) / 2, RMGUI_DRAW_MODE_OVER);
        assert(memcmp(expected, pixels, sizeof expected) == 0);
    }
    reset();
    assert(rmgui_draw_glow_rounded(&fb, (rmgui_rect_t){0, 0, 1, 1},
        (rmgui_rect_t){1, -2, 10, 10}, square, INT_MAX, ink, RMGUI_DRAW_MODE_ADD) == 0);
    composite(0, 0, ink.a, RMGUI_DRAW_MODE_ADD);
    assert(memcmp(expected, pixels, sizeof expected) == 0);
}

static void refusals_and_extremes(void)
{
    const rmgui_corner_radii_t radii = {2, 3, 4, 5};
    const rmgui_insets_t bad[] = {{-1, 0, 0, 0}, {0, -1, 0, 0},
        {0, 0, -1, 0}, {0, 0, 0, -1}, {0, W, 0, 1}, {H, 0, 1, 0},
        {INT_MAX, INT_MAX, INT_MAX, INT_MAX}};
    const rmgui_rect_t marker = {19, 23, 29, 31};
    reset();
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        rmgui_rect_t out = marker;
        assert(rmgui_rect_inset(all, bad[i], &out) == -1);
        assert(memcmp(&out, &marker, sizeof out) == 0);
        assert(rmgui_draw_border_rect(&fb, all, all, bad[i], ink, RMGUI_DRAW_MODE_OVER) == -1);
    }
    rmgui_rect_t out = marker;
    assert(rmgui_rect_inset(all, (rmgui_insets_t){0}, NULL) == -1);
    assert(rmgui_rect_inset((rmgui_rect_t){0, 0, -1, 1}, (rmgui_insets_t){0}, &out) == -1);
    assert(rmgui_rect_inset((rmgui_rect_t){INT_MAX, 0, 1, 1},
        (rmgui_insets_t){0, 0, 0, 1}, &out) == -1);
    assert(rmgui_rect_inset((rmgui_rect_t){0, INT_MAX, 1, 1},
        (rmgui_insets_t){1, 0, 0, 0}, &out) == -1);
    assert(memcmp(&out, &marker, sizeof out) == 0);
    assert(rmgui_draw_fill_rounded_corners(NULL, all, all, radii, ink, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_draw_border_rect(NULL, all, all, (rmgui_insets_t){0}, ink, RMGUI_DRAW_MODE_OVER) == -1);
    assert(rmgui_draw_fill_rounded_corners(&fb, all, all, radii, ink, (rmgui_draw_mode_t)99) == -1);
    assert(rmgui_draw_border_rect(&fb, all, all, (rmgui_insets_t){0}, ink, (rmgui_draw_mode_t)99) == -1);
    assert(rmgui_draw_border_rect(&fb, all, (rmgui_rect_t){INT_MAX, 0, 1, 1},
        (rmgui_insets_t){0, 0, 0, 1}, ink, RMGUI_DRAW_MODE_OVER) == -1);
    rmgui_fb_t empty = {0};
    rmgui_color_t clear = ink;
    clear.a = 0;
    assert(rmgui_draw_fill_rounded_corners(&empty, all, all, radii, ink, RMGUI_DRAW_MODE_OVER) == 0);
    assert(rmgui_draw_border_rect(&empty, all, all, (rmgui_insets_t){1, 0, 0, 0}, ink, RMGUI_DRAW_MODE_ADD) == 0);
    assert(rmgui_draw_fill_rounded_corners(&fb, all, all, radii, clear, RMGUI_DRAW_MODE_OVER) == 0);
    assert(rmgui_draw_border_rect(&fb, all, all, (rmgui_insets_t){1, 0, 0, 0}, clear, RMGUI_DRAW_MODE_ADD) == 0);
    const rmgui_rect_t invisible[] = {{0, 0, 0, 1}, {0, 0, 1, -1},
        {INT_MIN, INT_MIN, INT_MAX, INT_MAX}, {INT_MAX, INT_MAX, INT_MAX, INT_MAX}};
    for (unsigned i = 0; i < sizeof invisible / sizeof invisible[0]; ++i) {
        assert(rmgui_draw_fill_rounded_corners(&fb, all, invisible[i], radii, ink, RMGUI_DRAW_MODE_OVER) == 0);
        assert(rmgui_draw_fill_rounded_corners(&fb, invisible[i], all, radii, ink, RMGUI_DRAW_MODE_ADD) == 0);
    }
    assert(memcmp(expected, pixels, sizeof expected) == 0);
    /* Far edges exceed int, yet the visible rectangle is completely filled. */
    assert(rmgui_draw_fill_rounded_corners(&fb, all,
        (rmgui_rect_t){-1, -1, INT_MAX, INT_MAX}, (rmgui_corner_radii_t){0},
        ink, RMGUI_DRAW_MODE_OVER) == 0);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            composite(x, y, ink.a, RMGUI_DRAW_MODE_OVER);
    assert(memcmp(expected, pixels, sizeof expected) == 0);
    reset();
    assert(rmgui_draw_border_rect(&fb, all, (rmgui_rect_t){-1, -1, INT_MAX, INT_MAX},
        (rmgui_insets_t){2, 0, 0, 0}, ink, RMGUI_DRAW_MODE_ADD) == 0);
    for (int x = 0; x < W; ++x)
        composite(x, 0, ink.a, RMGUI_DRAW_MODE_ADD);
    assert(memcmp(expected, pixels, sizeof expected) == 0);
}

int main(int argc, char **argv)
{
    if (argc > 2 || (argc == 2 && strcmp(argv[1], "--digest") != 0))
        return 2;
    assert(rmgui_fb_alloc(&fb, W, H) == 0);
    pixels = fb.pixels;
    fills();
    insets_and_borders();
    large_glows();
    refusals_and_extremes();
    if (argc == 2) {
        uint32_t hash = UINT32_C(2166136261);
        for (unsigned i = 0; i < sizeof expected; ++i)
            hash = (hash ^ pixels[i]) * UINT32_C(16777619);
        printf("digest=%08x\n", (unsigned)hash);
    } else {
        puts("rounded_corners: strict fill samples, checked insets, side borders and positive-int glows");
    }
    rmgui_fb_free(&fb);
    return 0;
}
