/* Sprite-sheet behaviors separate wrong frame priority, frame offsets,
 * alpha copies, missing overlays, and deriving hits from non-REST frames. */
#include "rmgui/rmgui.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned expected_frame(unsigned states, unsigned count)
{
    /* Explicit truth table: swapped HOVER/PRESSED/DISABLED priorities fail
     * mixed states, and missing frames must not cascade to a lower state. */
    static const unsigned table[16] = {
        0, 1, 2, 2, 1, 1, 2, 2, 3, 3, 3, 3, 3, 3, 3, 3
    };
    unsigned frame = table[states & 15u];
    return frame < count ? frame : 0;
}

static void test_frames(void)
{
    for (unsigned count = 1; count <= 4; ++count)
        for (unsigned states = 0; states <= RMGUI_STYLE_STATE_ALL; ++states)
            assert(rmgui_image_button_frame(states, count) == expected_frame(states, count));
    assert(rmgui_image_button_frame(RMGUI_STYLE_STATE_ALL, 0) == 0);
    assert(rmgui_image_button_frame(RMGUI_STYLE_STATE_ALL, 5) == 0);
}

static void fill_sheet(rmgui_fb_t *sheet)
{
    for (int y = 0; y < sheet->height; ++y)
        for (int x = 0; x < sheet->width; ++x) {
            uint8_t *p = sheet->pixels + ((size_t)y * (size_t)sheet->width + (size_t)x) * 4;
            p[0] = (uint8_t)(17 + x * 51 + y * 11);
            p[1] = (uint8_t)(223 - y * 13);
            p[2] = (uint8_t)(7 + x * 37 + y * 19);
            p[3] = (uint8_t)((x + y) % 4 == 0 ? 0 : (x + y) % 4 == 1 ? 73 : 255);
        }
}

static void blend_bytes(uint8_t *under, const uint8_t *top)
{
    unsigned a = top[3];
    for (int c = 0; c < 3; ++c)
        under[c] = (uint8_t)((a * top[c] + (255u - a) * under[c] + 127u) / 255u);
    under[3] = (uint8_t)(a + ((255u - a) * under[3] + 127u) / 255u);
}

static void expected_paint(rmgui_fb_t *expected, rmgui_fb_t *filtered,
                            const rmgui_fb_t *sheet, unsigned count,
                            unsigned states, rmgui_rect_t rect,
                            rmgui_rect_t clip, const rmgui_style_resolved_t *rs)
{
    unsigned frame = expected_frame(states, count);
    int height = sheet->height / (int)count;
    const uint8_t overlay[] = {rs->overlay_disabled.r, rs->overlay_disabled.g,
        rs->overlay_disabled.b, rs->overlay_disabled.a};
    rmgui_fb_clear(filtered, (rmgui_color_t){0, 0, 0, 0});
    /* The oracle uses a source subrect, not the implementation's frame
     * pointer: a wrong frame stride yields different samples. */
    rmgui_fb_blit_filtered(filtered, sheet,
        (rmgui_rect_t){0, (int)frame * height, sheet->width, height}, rect, clip);
    for (int y = 0; y < expected->height; ++y)
        for (int x = 0; x < expected->width; ++x) {
            size_t offset = ((size_t)y * (size_t)expected->width + (size_t)x) * 4;
            if (x < rect.x || x >= rect.x + rect.w || y < rect.y || y >= rect.y + rect.h ||
                x < clip.x || x >= clip.x + clip.w || y < clip.y || y >= clip.y + clip.h)
                continue;
            blend_bytes(expected->pixels + offset, filtered->pixels + offset);
            if ((states & RMGUI_STYLE_STATE_DISABLED) && count < 4)
                blend_bytes(expected->pixels + offset, overlay);
        }
}

static void test_paint(void)
{
    rmgui_fb_t sheet = {0, 0, NULL}, actual = {0, 0, NULL};
    rmgui_fb_t expected = {0, 0, NULL}, filtered = {0, 0, NULL};
    rmgui_style_resolved_t rs = {0};
    const rmgui_rect_t rects[] = {{1, 1, 5, 4}, {-2, -1, 7, 6}, {1, 1, 1, 1}};
    rmgui_rect_t clip = {0, 1, 5, 4};
    assert(rmgui_fb_alloc(&actual, 7, 6) == 0);
    assert(rmgui_fb_alloc(&expected, 7, 6) == 0);
    assert(rmgui_fb_alloc(&filtered, 7, 6) == 0);
    rs.overlay_disabled = (rmgui_color_t){31, 47, 89, 117};
    /* A verbatim filtered copy destroys the nonopaque background; applying
     * the disabled overlay even with frame 3 changes the expected bytes. */
    for (unsigned count = 1; count <= 4; ++count) {
        assert(rmgui_fb_alloc(&sheet, 2, (int)count * 3) == 0);
        fill_sheet(&sheet);
        assert(rmgui_image_button_measure(&sheet, count).w == 2);
        assert(rmgui_image_button_measure(&sheet, count).h == 3);
        for (unsigned states = 0; states <= RMGUI_STYLE_STATE_ALL; ++states)
            for (size_t r = 0; r < sizeof rects / sizeof rects[0]; ++r) {
                rmgui_fb_clear(&actual, (rmgui_color_t){19, 67, 113, 91});
                rmgui_fb_clear(&expected, (rmgui_color_t){19, 67, 113, 91});
                rmgui_image_button_paint(&actual, &sheet, count, &rs, rects[r], clip, states);
                expected_paint(&expected, &filtered, &sheet, count, states, rects[r], clip, &rs);
                assert(memcmp(actual.pixels, expected.pixels, 7 * 6 * 4) == 0);
            }
        rmgui_fb_free(&sheet);
    }
    /* NULL style omits only the overlay, not the disabled fallback image. */
    assert(rmgui_fb_alloc(&sheet, 2, 3) == 0);
    fill_sheet(&sheet);
    rmgui_fb_clear(&actual, (rmgui_color_t){19, 67, 113, 91});
    rmgui_fb_clear(&expected, (rmgui_color_t){19, 67, 113, 91});
    rmgui_image_button_paint(&actual, &sheet, 1, NULL, rects[0], clip, RMGUI_STYLE_STATE_DISABLED);
    expected_paint(&expected, &filtered, &sheet, 1, 0, rects[0], clip, &rs);
    assert(memcmp(actual.pixels, expected.pixels, 7 * 6 * 4) == 0);
    rmgui_fb_free(&sheet);
    rmgui_fb_free(&actual);
    rmgui_fb_free(&expected);
    rmgui_fb_free(&filtered);
}

static void test_shape_and_refusals(void)
{
    rmgui_fb_t sheet = {0, 0, NULL}, fb = {0, 0, NULL}, empty = {0, 0, NULL};
    rmgui_mask_t mask = {0, 0, NULL}, unallocated = {0, 0, NULL};
    rmgui_rect_t rect = {0, 0, 8, 8};
    uint8_t saved[64], saved_fb[256];
    uint8_t *storage;
    const unsigned counts[] = {0, 3, 4, 5};
    assert(rmgui_fb_alloc(&sheet, 5, 10) == 0);
    assert(rmgui_fb_alloc(&fb, 8, 8) == 0);
    assert(rmgui_mask_alloc(&mask, 8, 8) == 0);
    storage = mask.coverage;
    /* REST is a disc with nonzero RGB in its transparent corners; HOVER
     * is fully opaque. Sampling RGB, all sheet rows, or HOVER gives false hits. */
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 5; ++x) {
            uint8_t *p = sheet.pixels + (y * 5 + x) * 4;
            p[0] = p[1] = p[2] = 255;
            p[3] = (uint8_t)(y >= 5 || (x - 2) * (x - 2) + (y - 2) * (y - 2) <= 4 ? 255 : 0);
        }
    assert(rmgui_image_button_shape(&mask, &sheet, 2) == 0);
    assert(mask.coverage == storage);
    assert(rmgui_mask_hit(&mask, rect, 4, 4));
    assert(!rmgui_mask_hit(&mask, rect, 0, 0));
    memcpy(saved, mask.coverage, sizeof saved);
    rmgui_fb_clear(&fb, (rmgui_color_t){17, 29, 43, 71});
    memcpy(saved_fb, fb.pixels, sizeof saved_fb);
    /* Invalid sheets must not paint or destroy a previously generated mask. */
    for (size_t i = 0; i < sizeof counts / sizeof counts[0]; ++i) {
        assert(rmgui_image_button_shape(&mask, &sheet, counts[i]) == -1);
        assert(memcmp(mask.coverage, saved, sizeof saved) == 0);
        assert(rmgui_image_button_measure(&sheet, counts[i]).w == 0);
        assert(rmgui_image_button_measure(&sheet, counts[i]).h == 0);
        rmgui_image_button_paint(&fb, &sheet, counts[i], NULL, rect, rect, 0);
        assert(memcmp(fb.pixels, saved_fb, sizeof saved_fb) == 0);
    }
    assert(rmgui_image_button_shape(&mask, NULL, 1) == -1);
    assert(rmgui_image_button_shape(NULL, &sheet, 2) == -1);
    assert(rmgui_image_button_shape(&unallocated, &sheet, 2) == -1);
    assert(rmgui_image_button_shape(&mask, &empty, 1) == -1);
    assert(memcmp(mask.coverage, saved, sizeof saved) == 0);
    assert(rmgui_image_button_measure(NULL, 1).w == 0);
    assert(rmgui_image_button_measure(&empty, 1).h == 0);
    rmgui_image_button_paint(&fb, NULL, 1, NULL, rect, rect, 0);
    rmgui_image_button_paint(&fb, &empty, 1, NULL, rect, rect, 0);
    rmgui_image_button_paint(NULL, &sheet, 2, NULL, rect, rect, 0);
    rmgui_image_button_paint(&empty, &sheet, 2, NULL, rect, rect, 0);
    assert(memcmp(fb.pixels, saved_fb, sizeof saved_fb) == 0);
    /* Fewer than one pixel row per frame must also refuse. */
    rmgui_fb_free(&sheet);
    assert(rmgui_fb_alloc(&sheet, 5, 1) == 0);
    assert(rmgui_image_button_shape(&mask, &sheet, 2) == -1);
    assert(rmgui_image_button_measure(&sheet, 2).h == 0);
    rmgui_image_button_paint(&fb, &sheet, 2, NULL, rect, rect, 0);
    assert(memcmp(fb.pixels, saved_fb, sizeof saved_fb) == 0);
    assert(memcmp(mask.coverage, saved, sizeof saved) == 0);
    rmgui_image_button_paint(&fb, &fb, 1, NULL, rect, rect, 0);
    assert(memcmp(fb.pixels, saved_fb, sizeof saved_fb) == 0);
    rmgui_fb_free(&sheet);
    rmgui_fb_free(&fb);
    rmgui_mask_free(&mask);
}

static void digest(void)
{
    rmgui_fb_t sheet = {0, 0, NULL}, fb = {0, 0, NULL};
    rmgui_style_resolved_t rs = {0};
    unsigned hash = 2166136261u;
    assert(rmgui_fb_alloc(&sheet, 2, 12) == 0);
    assert(rmgui_fb_alloc(&fb, 11, 7) == 0);
    fill_sheet(&sheet);
    rs.overlay_disabled = (rmgui_color_t){11, 37, 101, 83};
    for (unsigned count = 1; count <= 4; ++count)
        for (unsigned states = 0; states <= RMGUI_STYLE_STATE_ALL; ++states) {
            rmgui_fb_clear(&fb, (rmgui_color_t){17, 71, 99, 121});
            rmgui_image_button_paint(&fb, &sheet, count, &rs,
                (rmgui_rect_t){-2, 1, 14, 5}, (rmgui_rect_t){1, 0, 8, 7}, states);
            for (int i = 0; i < 11 * 7 * 4; ++i)
                hash = (hash ^ fb.pixels[i]) * 16777619u;
        }
    rmgui_fb_free(&sheet);
    rmgui_fb_free(&fb);
    printf("digest=%08x\n", hash);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) {
        digest();
        return 0;
    }
    test_frames();
    test_paint();
    test_shape_and_refusals();
    puts("image_button: all tests passed");
    return 0;
}
