/* rmgui_image_paint places a decoded image the way the layout kernel did.
 * The oracles here are independent of the implementation: nearest-neighbour
 * is recomputed per pixel from the documented index rule, the filtered fits
 * go through rmgui_fb_blit_filtered into a scratch and a hand-written
 * straight-over blend. A STRETCH sampler used for INTEGER_SCALE, an ignored
 * image_clip, node->clip or caller clip, a rounded corner or shape that does
 * not cut, or a tint that is not applied each changes the bytes. */
#include "rmgui/rmgui.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define FB_W 24
#define FB_H 20

static const rmgui_color_t WHITE = {255, 255, 255, 255};
static const rmgui_color_t BACKGROUND = {19, 67, 113, 91};

static uint8_t *pixel(rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
}

/* Every pixel different, alpha covering 0, partial and 255. */
static void make_image(rmgui_fb_t *image, int w, int h, int opaque)
{
    assert(rmgui_fb_alloc(image, w, h) == 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint8_t *p = pixel(image, x, y);
            p[0] = (uint8_t)(23 + x * 61 + y * 29);
            p[1] = (uint8_t)(211 - x * 37 + y * 53);
            p[2] = (uint8_t)(97 + x * 17 - y * 71);
            p[3] = opaque ? 255
                          : (uint8_t)((x + 2 * y) % 4 == 0 ? 0
                                      : (x + 2 * y) % 4 == 1 ? 77 : 255);
        }
}

static void blend_bytes(uint8_t *under, const uint8_t *top)
{
    unsigned a = top[3];
    for (int c = 0; c < 3; ++c)
        under[c] = (uint8_t)((a * top[c] + (255u - a) * under[c] + 127u) / 255u);
    under[3] = (uint8_t)(a + ((255u - a) * under[3] + 127u) / 255u);
}

static uint8_t mod255(unsigned v, unsigned m)
{
    return (uint8_t)((v * m + 127u) / 255u);
}

static void tinted(uint8_t out[4], const uint8_t *src, rmgui_color_t tint)
{
    out[0] = mod255(src[0], tint.r);
    out[1] = mod255(src[1], tint.g);
    out[2] = mod255(src[2], tint.b);
    out[3] = mod255(src[3], tint.a);
}

static int inside(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static void reset(rmgui_fb_t *fb)
{
    rmgui_fb_clear(fb, BACKGROUND);
}

static const rmgui_rect_t EVERYWHERE = {-100, -100, 400, 400};

static rmgui_layout_snapshot_node_t make_node(rmgui_rect_t art, int scale)
{
    rmgui_layout_snapshot_node_t node;
    memset(&node, 0, sizeof node);
    node.visible = 1;
    node.rect = art;
    node.clip = EVERYWHERE;
    node.image_rect = art;
    node.image_clip = EVERYWHERE;
    node.image_scale = scale;
    return node;
}

/* Nearest-neighbour reference: pixel i of the rect shows column
 * floor(i * width / rect.w), composited with the tint; `keep` limits where
 * it may land and `coverage` (0..255, NULL: full) scales the alpha. */
static void expect_nearest(rmgui_fb_t *expected, const rmgui_fb_t *image,
                           rmgui_rect_t art, rmgui_rect_t keep,
                           rmgui_color_t tint, const rmgui_mask_t *shape)
{
    for (int y = 0; y < expected->height; ++y)
        for (int x = 0; x < expected->width; ++x) {
            uint8_t top[4];
            int sx, sy;
            if (!inside(art, x, y) || !inside(keep, x, y))
                continue;
            sx = (x - art.x) * image->width / art.w;
            sy = (y - art.y) * image->height / art.h;
            tinted(top, pixel((rmgui_fb_t *)image, sx, sy), tint);
            if (shape != NULL)
                top[3] = mod255(top[3], rmgui_mask_sample(shape, art, x, y));
            if (top[3] != 0)
                blend_bytes(pixel(expected, x, y), top);
        }
}

/* Filtered reference: rmgui_fb_blit_filtered's sampling into a transparent
 * scratch, composited by hand. */
static void expect_filtered(rmgui_fb_t *expected, rmgui_fb_t *scratch,
                            const rmgui_fb_t *image, rmgui_rect_t art,
                            rmgui_rect_t keep, rmgui_color_t tint)
{
    rmgui_fb_clear(scratch, (rmgui_color_t){0, 0, 0, 0});
    rmgui_fb_blit_filtered(scratch, image,
                           (rmgui_rect_t){0, 0, image->width, image->height},
                           art, EVERYWHERE);
    for (int y = 0; y < expected->height; ++y)
        for (int x = 0; x < expected->width; ++x) {
            uint8_t top[4];
            if (!inside(keep, x, y))
                continue;
            tinted(top, pixel(scratch, x, y), tint);
            if (top[3] != 0)
                blend_bytes(pixel(expected, x, y), top);
        }
}

static void same(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    assert(memcmp(a->pixels, b->pixels, (size_t)a->width * (size_t)a->height * 4) == 0);
}

/* Count the 16x16 subpixel centres inside an integer rounded rectangle.
 * Independent geometry, with sample positions expressed in 1/32 px. */
static unsigned rounded_coverage(rmgui_rect_t rect, int radius, int x, int y)
{
    unsigned count = 0;
    int half = (rect.w < rect.h ? rect.w : rect.h) / 2;
    if (radius > half) radius = half;
    for (int sy = 0; sy < 16; ++sy)
        for (int sx = 0; sx < 16; ++sx) {
            int px = (x - rect.x) * 32 + sx * 2 + 1;
            int py = (y - rect.y) * 32 + sy * 2 + 1;
            int w = rect.w * 32, h = rect.h * 32, r = radius * 32;
            int cx = px < r ? r : px > w - r ? w - r : px;
            int cy = py < r ? r : py > h - r ? h - r : py;
            int dx = px - cx, dy = py - cy;
            if (px > 0 && px < w && py > 0 && py < h &&
                (radius == 0 || dx * dx + dy * dy < r * r))
                ++count;
        }
    return count;
}

/* Padded CONTAIN/COVER/INTEGER nodes have artwork != node rect. Masking the
 * artwork, ignoring the rounding when shape exists, or moving coverage with
 * the caller clip all disagree with this independent pixel oracle. */
static void test_padded_cutouts(void)
{
    static rmgui_layout_t kernel;
    rmgui_fb_t image, actual, expected, scratch;
    rmgui_mask_t mask;
    const rmgui_color_t tint = {201, 137, 89, 177};
    const rmgui_rect_t caller = {3, 3, 18, 14};
    make_image(&image, 4, 3, 0);
    assert(rmgui_fb_alloc(&actual, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&expected, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&scratch, FB_W, FB_H) == 0);
    assert(rmgui_mask_alloc(&mask, 2, 1) == 0);
    mask.coverage[0] = 255; mask.coverage[1] = 100;
    for (int fit = RMGUI_LAYOUT_IMAGE_FIT_CONTAIN; fit <= RMGUI_LAYOUT_IMAGE_FIT_COVER; ++fit) {
        rmgui_layout_node_t decl = {0};
        const rmgui_layout_snapshot_node_t *node;
        size_t root;
        RMGUI_LAYOUT_STORAGE(storage, 1, 0, 0, 0, 64, 0, 4);
        assert(rmgui_layout_init(&kernel, &storage.storage) == 0);
        decl.id = 1; decl.kind = RMGUI_LAYOUT_NODE_KIND_IMAGE;
        decl.pad_l = decl.pad_r = 2; decl.pad_t = decl.pad_b = 1;
        decl.image_w = image.width; decl.image_h = image.height;
        decl.image_fit = (rmgui_layout_image_fit_t)fit;
        decl.image_max_scale = 4; decl.corner_radius = 6; decl.shape = &mask;
        assert(rmgui_layout_add_root(&kernel, &decl, &root) == 0);
        assert(rmgui_layout_arrange(&kernel, root, (rmgui_rect_t){2, 2, 20, 16}) == 0);
        node = rmgui_layout_snapshot_node(&kernel, root);
        assert(node != NULL && node->image_rect.x != node->rect.x);
        reset(&actual); reset(&expected);
        rmgui_fb_clear(&scratch, (rmgui_color_t){0, 0, 0, 0});
        rmgui_fb_blit_filtered(&scratch, &image, (rmgui_rect_t){0, 0, 4, 3},
                               node->image_rect, EVERYWHERE);
        rmgui_image_paint(&actual, &image, node, caller, tint);
        for (int y = 0; y < FB_H; ++y)
            for (int x = 0; x < FB_W; ++x) {
                uint8_t top[4];
                unsigned coverage, shape_coverage;
                if (!inside(node->image_rect, x, y) || !inside(node->image_clip, x, y) ||
                    !inside(node->clip, x, y) || !inside(caller, x, y))
                    continue;
                if (node->image_scale) {
                    int sx = (x - node->image_rect.x) * image.width / node->image_rect.w;
                    int sy = (y - node->image_rect.y) * image.height / node->image_rect.h;
                    tinted(top, pixel(&image, sx, sy), tint);
                } else {
                    tinted(top, pixel(&scratch, x, y), tint);
                }
                coverage = rounded_coverage(node->rect, node->corner_radius, x, y);
                shape_coverage = x < node->rect.x + node->rect.w / 2 ? 255 : 100;
                top[3] = mod255((top[3] * coverage + 128u) / 256u, shape_coverage);
                blend_bytes(pixel(&expected, x, y), top);
            }
        same(&actual, &expected);
        rmgui_layout_reset(&kernel);
    }
    rmgui_mask_free(&mask);
    rmgui_fb_free(&image); rmgui_fb_free(&actual);
    rmgui_fb_free(&expected); rmgui_fb_free(&scratch);
}

static void test_nearest(void)
{
    rmgui_fb_t image, actual, expected;
    /* 7 x 5 over a 3 x 2 image: not a multiple, so floor(i * w / rect.w)
     * differs from rounding, and from any filtered sampler. */
    const rmgui_rect_t rects[] = {{2, 1, 7, 5}, {3, 2, 12, 8}, {-3, -2, 9, 6}};
    make_image(&image, 3, 2, 0);
    assert(rmgui_fb_alloc(&actual, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&expected, FB_W, FB_H) == 0);
    for (size_t i = 0; i < sizeof rects / sizeof rects[0]; ++i) {
        rmgui_layout_snapshot_node_t node = make_node(rects[i], 4);
        reset(&actual);
        reset(&expected);
        rmgui_image_paint(&actual, &image, &node, EVERYWHERE, WHITE);
        expect_nearest(&expected, &image, rects[i], EVERYWHERE, WHITE, NULL);
        same(&actual, &expected);
    }
    rmgui_fb_free(&image);
    rmgui_fb_free(&actual);
    rmgui_fb_free(&expected);
}

static void test_filtered(void)
{
    rmgui_fb_t image, actual, expected, scratch;
    const rmgui_rect_t rects[] = {{2, 1, 4, 3}, {1, 1, 9, 7}, {2, 2, 2, 2}, {-2, 3, 11, 4}};
    make_image(&image, 4, 3, 0);
    assert(rmgui_fb_alloc(&actual, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&expected, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&scratch, FB_W, FB_H) == 0);
    for (size_t i = 0; i < sizeof rects / sizeof rects[0]; ++i) {
        rmgui_layout_snapshot_node_t node = make_node(rects[i], 0);
        reset(&actual);
        reset(&expected);
        rmgui_image_paint(&actual, &image, &node, EVERYWHERE, WHITE);
        expect_filtered(&expected, &scratch, &image, rects[i], EVERYWHERE, WHITE);
        same(&actual, &expected);
    }
    /* Equal extents copy the image: the sampling is not a stretch of
     * neighbours. */
    {
        rmgui_layout_snapshot_node_t node = make_node(rects[0], 0);
        reset(&actual);
        rmgui_image_paint(&actual, &image, &node, EVERYWHERE, WHITE);
        for (int y = 0; y < 3; ++y)
            for (int x = 0; x < 4; ++x) {
                uint8_t want[4] = {BACKGROUND.r, BACKGROUND.g, BACKGROUND.b, BACKGROUND.a};
                if (pixel(&image, x, y)[3] != 0)
                    blend_bytes(want, pixel(&image, x, y));
                assert(memcmp(pixel(&actual, 2 + x, 1 + y), want, 4) == 0);
            }
    }
    rmgui_fb_free(&image);
    rmgui_fb_free(&actual);
    rmgui_fb_free(&expected);
    rmgui_fb_free(&scratch);
}

/* node->clip, node->image_clip and the caller's clip each cut the artwork
 * without shifting it. */
static void test_clips(void)
{
    rmgui_fb_t image, actual, expected, scratch;
    const rmgui_rect_t art = {3, 2, 12, 9};
    const rmgui_rect_t cut = {6, 4, 5, 3};
    make_image(&image, 4, 3, 0);
    assert(rmgui_fb_alloc(&actual, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&expected, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&scratch, FB_W, FB_H) == 0);
    for (int scale = 0; scale <= 1; ++scale)
        for (int which = 0; which < 3; ++which) {
            rmgui_layout_snapshot_node_t node = make_node(art, scale);
            rmgui_rect_t caller = EVERYWHERE;
            reset(&actual);
            reset(&expected);
            if (which == 0)
                node.clip = cut;
            else if (which == 1)
                node.image_clip = cut;
            else
                caller = cut;
            rmgui_image_paint(&actual, &image, &node, caller, WHITE);
            if (scale)
                expect_nearest(&expected, &image, art, cut, WHITE, NULL);
            else
                expect_filtered(&expected, &scratch, &image, art, cut, WHITE);
            same(&actual, &expected);
        }
    rmgui_fb_free(&image);
    rmgui_fb_free(&actual);
    rmgui_fb_free(&expected);
    rmgui_fb_free(&scratch);
}

static void test_tint(void)
{
    rmgui_fb_t image, actual, expected, scratch;
    const rmgui_color_t tint = {255, 131, 57, 173};
    const rmgui_rect_t art = {2, 2, 9, 6};
    make_image(&image, 3, 2, 0);
    assert(rmgui_fb_alloc(&actual, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&expected, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&scratch, FB_W, FB_H) == 0);
    for (int scale = 0; scale <= 1; ++scale) {
        rmgui_layout_snapshot_node_t node = make_node(art, scale);
        reset(&actual);
        reset(&expected);
        rmgui_image_paint(&actual, &image, &node, EVERYWHERE, tint);
        if (scale)
            expect_nearest(&expected, &image, art, EVERYWHERE, tint, NULL);
        else
            expect_filtered(&expected, &scratch, &image, art, EVERYWHERE, tint);
        same(&actual, &expected);
    }
    rmgui_fb_free(&image);
    rmgui_fb_free(&actual);
    rmgui_fb_free(&expected);
    rmgui_fb_free(&scratch);
}

static void test_corner_radius(void)
{
    rmgui_fb_t image, actual, expected;
    const rmgui_rect_t art = {2, 2, 16, 16};
    make_image(&image, 4, 4, 1);
    assert(rmgui_fb_alloc(&actual, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&expected, FB_W, FB_H) == 0);
    for (int scale = 0; scale <= 4; scale += 4) {
        rmgui_layout_snapshot_node_t node = make_node(art, scale);
        node.corner_radius = 8;
        reset(&actual);
        rmgui_image_paint(&actual, &image, &node, EVERYWHERE, WHITE);
        /* A radius of half the side is the inscribed disc: the corner pixel
         * is untouched, the middle is the image. */
        assert(memcmp(pixel(&actual, 2, 2), &BACKGROUND, 4) == 0);
        assert(memcmp(pixel(&actual, 17, 17), &BACKGROUND, 4) == 0);
        /* Nearest shows image pixel (2, 2) at the middle of the artwork;
         * the filtered sampling there blends neighbours. */
        if (scale)
            assert(memcmp(pixel(&actual, 10, 10), pixel(&image, 2, 2), 3) == 0);
        assert(pixel(&actual, 10, 10)[3] == 255);
        /* Same bytes as the documented compositor. */
        reset(&expected);
        if (scale) {
            for (int sy = 0; sy < 4; ++sy)
                for (int sx = 0; sx < 4; ++sx)
                    rmgui_fb_blit_masked(&expected, &image, (rmgui_rect_t){sx, sy, 1, 1},
                                         (rmgui_rect_t){2 + sx * 4, 2 + sy * 4, 4, 4},
                                         EVERYWHERE, art, 8, WHITE);
        } else {
            rmgui_fb_blit_masked(&expected, &image, (rmgui_rect_t){0, 0, 4, 4}, art,
                                 EVERYWHERE, art, 8, WHITE);
        }
        same(&actual, &expected);
    }
    /* Clipping narrows visible pixels but never shifts rounded coverage. */
    {
        rmgui_layout_snapshot_node_t node = make_node(art, 0);
        node.corner_radius = 8;
        node.image_clip = (rmgui_rect_t){2, 2, 16, 8};
        reset(&actual);
        reset(&expected);
        rmgui_image_paint(&actual, &image, &node, EVERYWHERE, WHITE);
        rmgui_fb_blit_masked(&expected, &image, (rmgui_rect_t){0, 0, 4, 4}, art,
                             node.image_clip, art, 8, WHITE);
        same(&actual, &expected);
    }
    rmgui_fb_free(&image);
    rmgui_fb_free(&actual);
    rmgui_fb_free(&expected);
}

static void test_shape(void)
{
    rmgui_fb_t image, actual, expected, scratch;
    rmgui_mask_t halves, flat, circle;
    const rmgui_rect_t art = {2, 2, 16, 12};
    make_image(&image, 4, 3, 0);
    assert(rmgui_fb_alloc(&actual, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&expected, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&scratch, FB_W, FB_H) == 0);
    /* Left half covered, right half not, stretched over the artwork. */
    assert(rmgui_mask_alloc(&halves, 2, 1) == 0);
    halves.coverage[0] = 255;
    halves.coverage[1] = 0;
    assert(rmgui_mask_alloc(&flat, 1, 1) == 0);
    flat.coverage[0] = 100;
    assert(rmgui_mask_alloc(&circle, 16, 16) == 0);
    assert(rmgui_mask_ellipse(&circle) == 0);
    for (int scale = 0; scale <= 1; ++scale) {
        rmgui_layout_snapshot_node_t node = make_node(art, scale);
        /* Left half only. */
        node.shape = &halves;
        reset(&actual);
        reset(&expected);
        rmgui_image_paint(&actual, &image, &node, EVERYWHERE, WHITE);
        if (scale) {
            expect_nearest(&expected, &image, art, EVERYWHERE, WHITE, &halves);
        } else {
            expect_filtered(&expected, &scratch, &image, art,
                            (rmgui_rect_t){2, 2, 8, 12}, WHITE);
        }
        same(&actual, &expected);
        assert(memcmp(pixel(&actual, 12, 5), &BACKGROUND, 4) == 0);
        /* Partial coverage scales the alpha. */
        node.shape = &flat;
        reset(&actual);
        reset(&expected);
        rmgui_image_paint(&actual, &image, &node, EVERYWHERE, WHITE);
        if (scale) {
            expect_nearest(&expected, &image, art, EVERYWHERE, WHITE, &flat);
        } else {
            rmgui_fb_clear(&scratch, (rmgui_color_t){0, 0, 0, 0});
            rmgui_fb_blit_filtered(&scratch, &image, (rmgui_rect_t){0, 0, 4, 3}, art, EVERYWHERE);
            for (int y = art.y; y < art.y + art.h; ++y)
                for (int x = art.x; x < art.x + art.w; ++x) {
                    uint8_t top[4];
                    memcpy(top, pixel(&scratch, x, y), 4);
                    top[3] = mod255(top[3], 100);
                    if (top[3] != 0)
                        blend_bytes(pixel(&expected, x, y), top);
                }
        }
        same(&actual, &expected);
        /* The shape cuts the image even with no rounded corners. */
        node.shape = &circle;
        node.corner_radius = 0;
        reset(&actual);
        rmgui_image_paint(&actual, &image, &node, EVERYWHERE, WHITE);
        assert(memcmp(pixel(&actual, 2, 2), &BACKGROUND, 4) == 0);
    }
    {
        rmgui_layout_snapshot_node_t node = make_node(art, 0);
        rmgui_fb_t opaque;
        make_image(&opaque, 4, 3, 1);
        node.shape = &halves;
        node.corner_radius = 6;
        reset(&actual);
        rmgui_image_paint(&actual, &opaque, &node, EVERYWHERE, WHITE);
        /* The radius still cuts the covered half: shape and rounded rect
         * intersect, rather than the shape replacing the radius. */
        assert(memcmp(pixel(&actual, 2, 2), &BACKGROUND, 4) == 0);
        assert(pixel(&actual, 7, 7)[3] == 255);
        rmgui_fb_free(&opaque);
    }
    rmgui_fb_free(&image);
    rmgui_fb_free(&actual);
    rmgui_fb_free(&expected);
    rmgui_fb_free(&scratch);
    rmgui_mask_free(&halves);
    rmgui_mask_free(&flat);
    rmgui_mask_free(&circle);
}

static void test_refusals(void)
{
    rmgui_fb_t image, fb, empty = {0, 0, NULL};
    rmgui_layout_snapshot_node_t node = make_node((rmgui_rect_t){1, 1, 8, 8}, 0);
    rmgui_layout_snapshot_node_t scaled = make_node((rmgui_rect_t){1, 1, 8, 8}, 2);
    uint8_t saved[FB_W * FB_H * 4], saved_image[4 * 4 * 4];
    make_image(&image, 4, 4, 1);
    assert(rmgui_fb_alloc(&fb, FB_W, FB_H) == 0);
    reset(&fb);
    memcpy(saved_image, image.pixels, sizeof saved_image);
    memcpy(saved, fb.pixels, sizeof saved);
    for (int s = 0; s <= 1; ++s) {
        rmgui_layout_snapshot_node_t n = s ? scaled : node;
        rmgui_layout_snapshot_node_t hidden = n, no_art = n, cut_off = n, away = n;
        rmgui_fb_t alias = {image.width, image.height, image.pixels};
        rmgui_image_paint(NULL, &image, &n, EVERYWHERE, WHITE);
        rmgui_image_paint(&empty, &image, &n, EVERYWHERE, WHITE);
        rmgui_image_paint(&fb, NULL, &n, EVERYWHERE, WHITE);
        rmgui_image_paint(&fb, &empty, &n, EVERYWHERE, WHITE);
        rmgui_image_paint(&fb, &image, NULL, EVERYWHERE, WHITE);
        rmgui_image_paint(&fb, &fb, &n, EVERYWHERE, WHITE);
        rmgui_image_paint(&image, &alias, &n, EVERYWHERE, WHITE);
        rmgui_image_paint(&fb, &image, &n, EVERYWHERE, (rmgui_color_t){255, 255, 255, 0});
        rmgui_image_paint(&fb, &image, &n, (rmgui_rect_t){0, 0, 0, 5}, WHITE);
        hidden.visible = 0;
        rmgui_image_paint(&fb, &image, &hidden, EVERYWHERE, WHITE);
        no_art.image_rect.w = 0;
        rmgui_image_paint(&fb, &image, &no_art, EVERYWHERE, WHITE);
        cut_off.image_clip = (rmgui_rect_t){0, 0, 0, 0};
        rmgui_image_paint(&fb, &image, &cut_off, EVERYWHERE, WHITE);
        away.image_rect = (rmgui_rect_t){100, 100, 8, 8};
        away.image_clip = EVERYWHERE;
        rmgui_image_paint(&fb, &image, &away, EVERYWHERE, WHITE);
        assert(memcmp(fb.pixels, saved, sizeof saved) == 0);
        assert(memcmp(image.pixels, saved_image, sizeof saved_image) == 0);
    }
    rmgui_fb_free(&image);
    rmgui_fb_free(&fb);
}

/* The fits as the kernel publishes them, painted from the snapshot: what is
 * painted is the fit's image_rect within the box. */
static void test_kernel_fits(void)
{
    static const rmgui_layout_image_fit_t fits[4] = {
        RMGUI_LAYOUT_IMAGE_FIT_CONTAIN, RMGUI_LAYOUT_IMAGE_FIT_STRETCH,
        RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE, RMGUI_LAYOUT_IMAGE_FIT_COVER};
    /* The painted extent in a 40 x 20 box at (5, 5) of a 10 x 10 image. */
    static const rmgui_rect_t painted[4] = {
        {15, 5, 20, 20}, {5, 5, 40, 20}, {15, 5, 20, 20}, {5, 5, 40, 20}};
    rmgui_fb_t image, fb;
    make_image(&image, 10, 10, 1);
    assert(rmgui_fb_alloc(&fb, 60, 40) == 0);
    for (int i = 0; i < 4; ++i) {
        static rmgui_layout_t kernel;
        rmgui_layout_node_t decl;
        const rmgui_layout_snapshot_node_t *node;
        size_t root = 0;
        RMGUI_LAYOUT_STORAGE(storage, 1, 0, 0, 0, 64, 0, 4);
        assert(rmgui_layout_init(&kernel, &storage.storage) == 0);
        memset(&decl, 0, sizeof decl);
        decl.id = 1;
        decl.kind = RMGUI_LAYOUT_NODE_KIND_IMAGE;
        decl.image_w = decl.image_h = 10;
        decl.image_max_scale = 4;
        decl.image_fit = fits[i];
        assert(rmgui_layout_add_root(&kernel, &decl, &root) == 0);
        assert(rmgui_layout_arrange(&kernel, root, (rmgui_rect_t){5, 5, 40, 20}) == 0);
        node = rmgui_layout_snapshot_node(&kernel, root);
        assert(node != NULL);
        assert((node->image_scale != 0) == (fits[i] == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE));
        rmgui_fb_clear(&fb, (rmgui_color_t){0, 0, 0, 0});
        rmgui_image_paint(&fb, &image, node, (rmgui_rect_t){0, 0, 60, 40}, WHITE);
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 60; ++x)
                assert((pixel(&fb, x, y)[3] == 255) == inside(painted[i], x, y));
        if (fits[i] == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE) {
            /* Scale 2: each image pixel is a 2 x 2 block, no neighbour mix. */
            for (int y = 0; y < 20; ++y)
                for (int x = 0; x < 20; ++x)
                    assert(memcmp(pixel(&fb, 15 + x, 5 + y), pixel(&image, x / 2, y / 2), 4) == 0);
        }
        rmgui_layout_reset(&kernel);
    }
    rmgui_fb_free(&image);
    rmgui_fb_free(&fb);
}

static void test_kernel_hidden_roots(void)
{
    static const rmgui_layout_node_kind_t kinds[] = {
        RMGUI_LAYOUT_NODE_KIND_IMAGE, RMGUI_LAYOUT_NODE_KIND_GRAPHIC};
    const rmgui_rect_t box = {2, 1, 4, 3};
    rmgui_fb_t image, fb;
    uint8_t saved[FB_W * FB_H * 4];
    make_image(&image, box.w, box.h, 1);
    assert(rmgui_fb_alloc(&fb, FB_W, FB_H) == 0);
    for (size_t i = 0; i < sizeof kinds / sizeof kinds[0]; ++i) {
        static rmgui_layout_t kernel;
        rmgui_layout_node_t decl = {0};
        const rmgui_layout_snapshot_node_t *node;
        size_t root;
        RMGUI_LAYOUT_STORAGE(storage, 1, 0, 0, 0, 64, 0, 4);
        assert(rmgui_layout_init(&kernel, &storage.storage) == 0);
        decl.id = 1;
        decl.kind = kinds[i];
        decl.image_w = image.width;
        decl.image_h = image.height;
        decl.image_fit = RMGUI_LAYOUT_IMAGE_FIT_STRETCH;
        decl.hidden = 1;
        assert(rmgui_layout_add_root(&kernel, &decl, &root) == 0);
        assert(rmgui_layout_arrange(&kernel, root, box) == 0);
        node = rmgui_layout_snapshot_node(&kernel, root);
        assert(node != NULL && node->visible == 0);
        assert(node->rect.w > 0 && node->rect.h > 0);
        assert(node->clip.w > 0 && node->clip.h > 0);
        assert(node->image_rect.w > 0 && node->image_rect.h > 0);
        assert(node->image_clip.w > 0 && node->image_clip.h > 0);
        reset(&fb);
        memcpy(saved, fb.pixels, sizeof saved);
        rmgui_image_paint(&fb, &image, node, EVERYWHERE, WHITE);
        assert(memcmp(fb.pixels, saved, sizeof saved) == 0);

        decl.hidden = 0;
        assert(rmgui_layout_update(&kernel, root, &decl) == 0);
        assert(rmgui_layout_arrange(&kernel, root, box) == 0);
        node = rmgui_layout_snapshot_node(&kernel, root);
        assert(node != NULL && node->visible == 1);
        rmgui_image_paint(&fb, &image, node, EVERYWHERE, WHITE);
        for (int y = 0; y < FB_H; ++y)
            for (int x = 0; x < FB_W; ++x) {
                const void *expected = inside(box, x, y)
                    ? (const void *)pixel(&image, x - box.x, y - box.y)
                    : (const void *)&BACKGROUND;
                assert(memcmp(pixel(&fb, x, y), expected, 4) == 0);
            }
        rmgui_layout_reset(&kernel);
    }
    rmgui_fb_free(&image);
    rmgui_fb_free(&fb);
}

static void digest(void)
{
    rmgui_fb_t image, fb;
    rmgui_mask_t circle;
    unsigned hash = 2166136261u;
    make_image(&image, 5, 4, 0);
    assert(rmgui_fb_alloc(&fb, FB_W, FB_H) == 0);
    assert(rmgui_mask_alloc(&circle, 12, 12) == 0);
    assert(rmgui_mask_ellipse(&circle) == 0);
    for (int scale = 0; scale <= 2; scale += 2)
        for (int variant = 0; variant < 3; ++variant) {
            rmgui_layout_snapshot_node_t node = make_node((rmgui_rect_t){-1, 2, 14, 11}, scale);
            node.image_clip = (rmgui_rect_t){0, 3, 11, 9};
            node.corner_radius = variant == 1 ? 5 : 0;
            node.shape = variant == 2 ? &circle : NULL;
            reset(&fb);
            rmgui_image_paint(&fb, &image, &node, (rmgui_rect_t){0, 0, 20, 14},
                              (rmgui_color_t){255, 200, 120, 220});
            for (size_t i = 0; i < (size_t)FB_W * FB_H * 4; ++i)
                hash = (hash ^ fb.pixels[i]) * 16777619u;
        }
    rmgui_fb_free(&image);
    rmgui_fb_free(&fb);
    rmgui_mask_free(&circle);
    printf("digest=%08x\n", hash);
}

static void test_prepared(void)
{
    rmgui_fb_t source, other, actual, expected;
    make_image(&source, 83, 71, 0);
    make_image(&other, 83, 71, 1);
    assert(rmgui_fb_alloc(&actual, FB_W, FB_H) == 0);
    assert(rmgui_fb_alloc(&expected, FB_W, FB_H) == 0);
    uint8_t storage[130 * 97 * 4 + 2], coverage[FB_W * FB_H];
    for (size_t i = 0; i < sizeof coverage; ++i)
        coverage[i] = (uint8_t)(i * 37);
    rmgui_mask_t shape = {FB_W, FB_H, coverage};
    const int sizes[][2] = {{13, 11}, {130, 90}, {1, 1}, {29, 97}};
    for (int identity = 0; identity < 2; ++identity) {
        const rmgui_fb_t *image = identity ? &other : &source;
        for (int nearest = 0; nearest < 2; ++nearest)
            for (size_t size = 0; size < sizeof sizes / sizeof sizes[0]; ++size)
                for (int crop = 0; crop < 2; ++crop) {
                    rmgui_rect_t sr = crop ? (rmgui_rect_t){3, 7, 67, 53} :
                        (rmgui_rect_t){0, 0, image->width, image->height};
                    int w = sizes[size][0], h = sizes[size][1];
                    size_t bytes = (size_t)w * (size_t)h * 4;
                    memset(storage, 0xa7, sizeof storage);
                    rmgui_fb_t prepared = {0}, oracle;
                    assert(rmgui_image_prepare(&prepared, image, sr, w, h,
                        nearest, storage + 1, bytes) == 0);
                    assert(storage[0] == 0xa7 && storage[bytes + 1] == 0xa7);
                    assert(rmgui_fb_alloc(&oracle, w, h) == 0);
                    if (!nearest)
                        rmgui_fb_blit_filtered(&oracle, image, sr,
                            (rmgui_rect_t){0, 0, w, h}, EVERYWHERE);
                    else
                        for (int y = 0; y < h; ++y)
                            for (int x = 0; x < w; ++x)
                                memcpy(pixel(&oracle, x, y),
                                    pixel((rmgui_fb_t *)image, sr.x + x * sr.w / w,
                                        sr.y + y * sr.h / h), 4);
                    same(&prepared, &oracle);
                    for (int masked = 0; masked < 4; ++masked) {
                        rmgui_layout_snapshot_node_t node =
                            make_node((rmgui_rect_t){-2, 3, w, h}, nearest);
                        node.rect = (rmgui_rect_t){1, 1, 19, 17};
                        node.corner_radius = masked & 1 ? 6 : 0;
                        node.shape = masked & 2 ? &shape : NULL;
                        rmgui_color_t tint = {177, 91, 237, 163};
                        rmgui_rect_t clip = {2, 2, 19, 16};
                        reset(&actual);
                        reset(&expected);
                        rmgui_image_paint(&actual, &prepared, &node, clip, tint);
                        rmgui_target_t target = rmgui_target_cpu(&expected);
                        rmgui_rect_t visible = rmgui_rect_intersect(clip,
                            rmgui_rect_intersect(node.clip, node.image_clip));
                        rmgui_fb_composite_to(&target, image, sr, node.image_rect,
                            visible, node.rect, node.corner_radius, node.shape,
                            node.rect, nearest, tint);
                        same(&actual, &expected);
                    }
                    rmgui_fb_free(&oracle);
                }
    }
    rmgui_rect_t sr = {0, 0, 83, 71};
    rmgui_fb_t prepared = {0};
    assert(rmgui_image_prepare(&prepared, &source, sr, 13, 11, 0,
        storage + 1, sizeof storage - 2) == 0);
    uint8_t saved[13 * 11 * 4];
    memcpy(saved, prepared.pixels, sizeof saved);
    rmgui_fb_clear(&source, (rmgui_color_t){17, 29, 41, 255});
    rmgui_layout_snapshot_node_t node = make_node((rmgui_rect_t){2, 3, 13, 11}, 0);
    reset(&expected);
    rmgui_image_paint(&expected, &prepared, &node, EVERYWHERE, WHITE);
    rmgui_fb_free(&source);
    for (int frame = 0; frame < 3; ++frame) {
        reset(&actual);
        rmgui_image_paint(&actual, &prepared, &node, EVERYWHERE, WHITE);
        same(&actual, &expected);
        assert(memcmp(saved, prepared.pixels, sizeof saved) == 0);
    }
    assert(rmgui_image_prepare(&prepared, &other, sr, 13, 11, 1,
        storage + 1, sizeof storage - 2) == 0);
    assert(memcmp(saved, prepared.pixels, sizeof saved) != 0);
    rmgui_fb_t before = prepared;
    memcpy(saved, prepared.pixels, sizeof saved);
    for (int invalid = 0; invalid < 10; ++invalid) {
        rmgui_rect_t crop = invalid == 3 ? (rmgui_rect_t){-1, 0, 2, 2} :
            invalid == 4 ? (rmgui_rect_t){0, 0, 84, 71} : sr;
        assert(rmgui_image_prepare(invalid == 8 ? NULL : &prepared,
            invalid == 9 ? NULL : &other, crop,
            invalid == 1 ? 0 : invalid == 2 ? INT_MAX : 13,
            11, 0, invalid == 5 ? NULL : invalid == 6 ? other.pixels + 1 :
            invalid == 7 ? other.pixels : storage + 1,
            invalid == 0 ? sizeof saved - 1 : sizeof storage - 2) == -1);
        assert(memcmp(&before, &prepared, sizeof before) == 0);
        assert(memcmp(saved, prepared.pixels, sizeof saved) == 0);
    }
    assert(rmgui_image_prepare(&other, &other, sr, 13, 11, 0,
        storage + 1, sizeof storage - 2) == -1);
    rmgui_fb_free(&other);
    rmgui_fb_free(&actual);
    rmgui_fb_free(&expected);
}

static void test_prepare_without_default_caps(void)
{
    static uint8_t storage[16385 * 4];
    uint8_t pixel_bytes[4] = {17, 39, 61, 83};
    rmgui_fb_t source = {1, 1, pixel_bytes}, prepared = {0};
    assert(rmgui_image_prepare(&prepared, &source, (rmgui_rect_t){0, 0, 1, 1},
        16385, 1, 1, storage, sizeof storage) == 0);
    assert(prepared.width == 16385 && prepared.height == 1 &&
        prepared.pixels == storage);
    for (size_t i = 0; i < sizeof storage; i += 4)
        assert(memcmp(storage + i, pixel_bytes, 4) == 0);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) {
        digest();
        return 0;
    }
    test_nearest();
    test_filtered();
    test_clips();
    test_prepare_without_default_caps();
    test_tint();
    test_corner_radius();
    test_shape();
    test_padded_cutouts();
    test_refusals();
    test_kernel_fits();
    test_kernel_hidden_roots();
    test_prepared();
    puts("image_paint: all tests passed");
    return 0;
}
