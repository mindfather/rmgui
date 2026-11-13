/*
 * section.c — the section element's contract: insets and measure from the
 * resolved record, the arranged title and content boxes, and painting that
 * keeps the face in the rect, the title in its line box and the content box
 * free of ink.
 *
 * usage: test-section FONT            run every check; exit 1 on failure
 *        test-section --digest FONT   print digest=<fnv-1a 32> of a fixed
 *                                     scene; the line must be equal on
 *                                     every target
 */
#include "rmgui/rmgui.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PX 14

static int failures;

static const rmgui_color_t SENTINEL = {1, 2, 3, 255};
static const rmgui_color_t FACE = {10, 20, 30, 255};
static const rmgui_color_t BORDER = {200, 0, 0, 255};
static const rmgui_color_t INK = {255, 255, 0, 255};

static void expect(int condition, const char *what)
{
    if (condition)
        return;
    printf("FAIL %s\n", what);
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

static int rect_is(rmgui_rect_t r, int x, int y, int w, int h)
{
    return r.x == x && r.y == y && r.w == w && r.h == h;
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

static unsigned char *g_font_bytes;
static rmgui_font_t g_font;

static int load_font(const char *path)
{
    FILE *fp = fopen(path, "rb");
    long end = 0;
    int ok = fp != NULL && fseek(fp, 0, SEEK_END) == 0 && (end = ftell(fp)) > 0 &&
             fseek(fp, 0, SEEK_SET) == 0;
    if (ok) {
        g_font_bytes = (unsigned char *)malloc((size_t)end);
        ok = g_font_bytes != NULL && fread(g_font_bytes, 1, (size_t)end, fp) == (size_t)end;
    }
    if (fp != NULL && fclose(fp) != 0)
        ok = 0;
    if (!ok || rmgui_font_init(&g_font, g_font_bytes, (size_t)end) != 0) {
        printf("FAIL font %s: not readable, or refused by rmgui_font_init\n", path);
        free(g_font_bytes);
        g_font_bytes = NULL;
        return -1;
    }
    return 0;
}

static void unload_font(void)
{
    rmgui_font_fini(&g_font);
    free(g_font_bytes);
}

/* A record with every length the element reads distinct, so a swapped axis
 * or a dropped term changes a checked number. */
static rmgui_style_resolved_t record(void)
{
    rmgui_style_resolved_t rs;
    memset(&rs, 0, sizeof rs);
    rs.border_width = 2;
    rs.padding_x = 7;
    rs.padding_y = 3;
    rs.font_px = PX;
    rs.line_height = rmgui_font_line_height(PX);
    rs.background = FACE;
    rs.border = BORDER;
    rs.text = INK;
    return rs;
}

static void test_insets(void)
{
    rmgui_style_resolved_t rs = record();
    rmgui_section_insets_t in = rmgui_section_insets(&rs, "Audio");
    int line = rs.line_height;
    expect(in.left == 9 && in.right == 9, "side insets are border plus padding_x");
    expect(in.bottom == 5, "bottom inset is border plus padding_y");
    expect(in.top == 5 + line + 3, "a titled top inset adds one line and one padding_y");
    in = rmgui_section_insets(&rs, NULL);
    expect(in.top == 5 && in.left == 9 && in.right == 9 && in.bottom == 5,
           "an untitled section insets the border and padding alone");
    in = rmgui_section_insets(&rs, "");
    expect(in.top == 5, "an empty title is no title");
    rs.border_width = -4;
    rs.padding_x = -1;
    rs.padding_y = -9;
    rs.line_height = -2;
    in = rmgui_section_insets(&rs, "Audio");
    expect(in.left == 0 && in.top == 0 && in.right == 0 && in.bottom == 0,
           "negative record lengths count as zero");
    in = rmgui_section_insets(NULL, "Audio");
    expect(in.left == 0 && in.top == 0 && in.right == 0 && in.bottom == 0,
           "a NULL record yields zero insets");
}

static void test_measure(void)
{
    rmgui_style_resolved_t rs = record();
    int line = rs.line_height;
    int title_w = rmgui_font_measure(&g_font, "Audio", 5, PX);
    rmgui_size_t size = rmgui_section_measure(&g_font, &rs, "Audio", (rmgui_size_t){300, 40});
    expect(size.w == 318 && size.h == 40 + 10 + line + 3,
           "measure is the content plus the insets");
    size = rmgui_section_measure(&g_font, &rs, "Audio", (rmgui_size_t){1, 0});
    expect(title_w > 1 && size.w == title_w + 18,
           "a narrow content box measures at least the title's width");
    size = rmgui_section_measure(NULL, &rs, "Audio", (rmgui_size_t){1, 0});
    expect(size.w == 19, "a NULL font measures the title as zero wide");
    size = rmgui_section_measure(&g_font, &rs, NULL, (rmgui_size_t){-5, -5});
    expect(size.w == 18 && size.h == 10, "negative content extents count as zero");
    size = rmgui_section_measure(&g_font, &rs, "Audio", (rmgui_size_t){INT_MAX, INT_MAX});
    expect(size.w == INT_MAX && size.h == INT_MAX, "measure saturates at INT_MAX");
    size = rmgui_section_measure(&g_font, NULL, "Audio", (rmgui_size_t){300, 40});
    expect(size.w == 0 && size.h == 0, "a NULL record measures nothing");
}

static void test_arrange(void)
{
    rmgui_style_resolved_t rs = record();
    rmgui_section_parts_t parts, before;
    int line = rs.line_height;
    int title_w = rmgui_font_measure(&g_font, "Audio", 5, PX);
    rmgui_rect_t rect = {20, 30, 300, 120};

    expect(rmgui_section_arrange(&g_font, &rs, rect, "Audio",
                                 RMGUI_SECTION_TITLE_START, &parts) == 0,
           "a titled section arranges");
    expect(rect_is(parts.content, 29, 35 + line + 3, 282, 120 - 10 - line - 3),
           "the content box is the rect less the insets");
    expect(rect_is(parts.title, 29, 35, title_w, line),
           "a START title sits at the content box's left edge under the top padding");
    expect(rmgui_section_arrange(&g_font, &rs, rect, "Audio",
                                 RMGUI_SECTION_TITLE_CENTER, &parts) == 0 &&
               rect_is(parts.title, 29 + (282 - title_w) / 2, 35, title_w, line),
           "a CENTER title is centred in the content box's width");
    expect(rmgui_section_arrange(&g_font, &rs, rect, NULL,
                                 RMGUI_SECTION_TITLE_CENTER, &parts) == 0 &&
               rect_is(parts.content, 29, 35, 282, 110) && parts.title.w == 0 &&
               parts.title.h == 0,
           "an untitled section has an empty title box and a taller content box");

    rect.w = 18 + title_w / 2;
    expect(rmgui_section_arrange(&g_font, &rs, rect, "Audio",
                                 RMGUI_SECTION_TITLE_CENTER, &parts) == 0 &&
               parts.title.w == title_w / 2 && parts.title.x == 29,
           "a title wider than the content box is cut to it");
    rect = (rmgui_rect_t){20, 30, 4, 3};
    expect(rmgui_section_arrange(&g_font, &rs, rect, "Audio",
                                 RMGUI_SECTION_TITLE_START, &parts) == 0 &&
               parts.content.w == 0 && parts.content.h == 0 &&
               parts.content.x <= 24 && parts.content.y <= 33 &&
               parts.title.h == 0 && parts.title.y + parts.title.h <= 33,
           "a rect smaller than the insets has empty parts inside it");

    memset(&parts, 0xA5, sizeof parts);
    before = parts;
    rect = (rmgui_rect_t){20, 30, 300, 120};
    expect(rmgui_section_arrange(&g_font, NULL, rect, "Audio",
                                 RMGUI_SECTION_TITLE_START, &parts) == -1 &&
               rmgui_section_arrange(&g_font, &rs, rect, "Audio",
                                     (rmgui_section_title_t)2, &parts) == -1 &&
               rmgui_section_arrange(&g_font, &rs, rect, "Audio",
                                     RMGUI_SECTION_TITLE_START, NULL) == -1 &&
               memcmp(&parts, &before, sizeof parts) == 0,
           "refused arrangements leave the parts unchanged");
}

static void test_paint(void)
{
    rmgui_style_resolved_t rs = record();
    rmgui_fb_t fb = make_fb(360, 180);
    rmgui_fb_t plain = make_fb(360, 180);
    rmgui_rect_t all = {0, 0, 360, 180};
    rmgui_rect_t rect = {20, 30, 300, 120};
    rmgui_rect_t clip = {0, 0, 170, 60};
    rmgui_section_parts_t parts;
    int x, y, ink = 0, stray = 0, outside = 0, face_ok = 1;

    (void)rmgui_section_arrange(&g_font, &rs, rect, "Audio",
                                RMGUI_SECTION_TITLE_CENTER, &parts);
    rmgui_section_paint(&fb, &g_font, &rs, rect, all, "Audio", RMGUI_SECTION_TITLE_CENTER);
    rmgui_paint_box_clipped(&plain, rect, all, &rs);
    for (y = 0; y < fb.height; ++y)
        for (x = 0; x < fb.width; ++x) {
            rmgui_color_t got = pixel(&fb, x, y);
            if (same(got, pixel(&plain, x, y)))
                continue;
            if (in_rect(parts.title, x, y))
                ++ink;
            else
                ++stray;
        }
    expect(ink > 0 && stray == 0,
           "the title is the only difference from the plain face, inside its line box");
    for (y = 0; y < fb.height; ++y)
        for (x = 0; x < fb.width; ++x) {
            int border = in_rect(rect, x, y) &&
                         (x < rect.x + 2 || y < rect.y + 2 || x >= rect.x + rect.w - 2 ||
                          y >= rect.y + rect.h - 2);
            rmgui_color_t want = !in_rect(rect, x, y) ? SENTINEL : border ? BORDER : FACE;
            if (!same(pixel(&plain, x, y), want))
                face_ok = 0;
            if (in_rect(parts.content, x, y) && !same(pixel(&fb, x, y), FACE))
                face_ok = 0;
        }
    expect(face_ok, "the face is border strokes over the background and the content box holds no ink");

    rmgui_fb_clear(&fb, SENTINEL);
    rmgui_section_paint(&fb, &g_font, &rs, rect, clip, "Audio", RMGUI_SECTION_TITLE_START);
    for (y = 0; y < fb.height; ++y)
        for (x = 0; x < fb.width; ++x)
            if (!in_rect(clip, x, y) && !same(pixel(&fb, x, y), SENTINEL))
                ++outside;
    expect(outside == 0 && same(pixel(&fb, 21, 31), BORDER),
           "painting stays inside the clip");

    rmgui_fb_clear(&fb, SENTINEL);
    rmgui_section_paint(&fb, NULL, &rs, rect, all, "Audio", RMGUI_SECTION_TITLE_START);
    expect(memcmp(fb.pixels, plain.pixels, (size_t)360 * 180 * 4) == 0,
           "a NULL font paints the face alone");
    rmgui_fb_clear(&fb, SENTINEL);
    rmgui_section_paint(&fb, &g_font, &rs, rect, all, "", RMGUI_SECTION_TITLE_START);
    expect(memcmp(fb.pixels, plain.pixels, (size_t)360 * 180 * 4) == 0,
           "an empty title paints the face alone");

    rmgui_fb_clear(&fb, SENTINEL);
    rmgui_fb_clear(&plain, SENTINEL);
    rmgui_section_paint(&fb, &g_font, &rs, rect, all, "Audio", RMGUI_SECTION_TITLE_CENTER);
    rmgui_section_paint(&plain, NULL, &rs, rect, all, "Audio", RMGUI_SECTION_TITLE_CENTER);
    expect(memcmp(fb.pixels, plain.pixels, (size_t)360 * 180 * 4) != 0,
           "the title changes the face");
    rmgui_section_paint_title(&plain, &g_font, &rs, rect, all, "Audio",
                              RMGUI_SECTION_TITLE_CENTER);
    expect(memcmp(fb.pixels, plain.pixels, (size_t)360 * 180 * 4) == 0,
           "the face then the title alone is the whole section");

    rmgui_fb_clear(&fb, SENTINEL);
    rmgui_fb_clear(&plain, SENTINEL);
    rmgui_section_paint(&fb, &g_font, NULL, rect, all, "Audio", RMGUI_SECTION_TITLE_START);
    rmgui_section_paint(&fb, &g_font, &rs, rect, all, "Audio", (rmgui_section_title_t)2);
    rmgui_section_paint(NULL, &g_font, &rs, rect, all, "Audio", RMGUI_SECTION_TITLE_START);
    expect(memcmp(fb.pixels, plain.pixels, (size_t)360 * 180 * 4) == 0,
           "refused paints write nothing");
    rmgui_fb_free(&fb);
    rmgui_fb_free(&plain);
}

/* The explicit CPU destination paints the framebuffer painter's bytes. */
static void test_target(void)
{
    rmgui_style_resolved_t rs = record();
    rmgui_fb_t direct = make_fb(360, 180);
    rmgui_fb_t through = make_fb(360, 180);
    rmgui_target_t target = rmgui_target_cpu(&through);
    rmgui_rect_t all = {0, 0, 360, 180};
    rmgui_rect_t rect = {20, 30, 300, 120};
    rmgui_section_paint(&direct, &g_font, &rs, rect, all, "Audio", RMGUI_SECTION_TITLE_CENTER);
    rmgui_section_paint_to(&target, &g_font, &rs, rect, all, "Audio",
                           RMGUI_SECTION_TITLE_CENTER);
    expect(memcmp(direct.pixels, through.pixels, (size_t)360 * 180 * 4) == 0,
           "the explicit CPU destination matches the framebuffer painter");
    rmgui_fb_free(&direct);
    rmgui_fb_free(&through);
}

static uint32_t fnv_bytes(uint32_t hash, const uint8_t *bytes, size_t length)
{
    size_t i;
    for (i = 0; i < length; ++i)
        hash = (hash ^ bytes[i]) * UINT32_C(16777619);
    return hash;
}

/* Titled START and CENTER sections and an untitled one at 100% and 200%
 * over the builtin TEXT_FIELD colours. */
static void digest(void)
{
    rmgui_fb_t fb = make_fb(520, 400);
    rmgui_rect_t all = {0, 0, fb.width, fb.height};
    int scale, y = 8;
    for (scale = 100; scale <= 200; scale += 100) {
        rmgui_style_resolved_t rs;
        int w = 160 * scale / 100, h = 70 * scale / 100;
        if (rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_TEXT_FIELD, 0,
                                PX, scale, &rs) != 0) {
            puts("FAIL the builtin TEXT_FIELD style did not resolve");
            exit(1);
        }
        rmgui_section_paint(&fb, &g_font, &rs, (rmgui_rect_t){8, y, w, h}, all,
                            "Audio", RMGUI_SECTION_TITLE_START);
        rmgui_section_paint(&fb, &g_font, &rs, (rmgui_rect_t){16 + w, y, w, h}, all,
                            "MIDI", RMGUI_SECTION_TITLE_CENTER);
        rmgui_section_paint(&fb, &g_font, &rs, (rmgui_rect_t){8, y + h + 6, w, h / 2}, all,
                            NULL, RMGUI_SECTION_TITLE_START);
        y += h + h / 2 + 18;
    }
    printf("digest=%08x\n", (unsigned)fnv_bytes(UINT32_C(2166136261), fb.pixels,
                                                (size_t)fb.width * (size_t)fb.height * 4));
    rmgui_fb_free(&fb);
}

int main(int argc, char **argv)
{
    int digest_only = argc == 3 && strcmp(argv[1], "--digest") == 0;
    if (!digest_only && argc != 2) {
        fprintf(stderr, "usage: test-section [--digest] FONT\n");
        return 2;
    }
    if (load_font(argv[argc - 1]) != 0)
        return 1;
    if (digest_only) {
        digest();
        unload_font();
        return 0;
    }
    test_insets();
    test_measure();
    test_arrange();
    test_paint();
    test_target();
    unload_font();
    if (failures != 0) {
        printf("section: %d check(s) FAILED\n", failures);
        return 1;
    }
    puts("section: ok");
    return 0;
}
