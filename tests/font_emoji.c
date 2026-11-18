/* Deterministic monochrome TrueType glyphs exercise repertoire, cursor,
 * pixel placement, atlas retention and allocation failure contracts. */
#include "rmgui/rmgui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int allocations, refuse;
static void *test_malloc(size_t n)
{
    ++allocations;
    return refuse ? NULL : malloc(n);
}
static void *test_calloc(size_t n, size_t size)
{
    ++allocations;
    return refuse ? NULL : calloc(n, size);
}
#define malloc test_malloc
#define calloc test_calloc
#include "../rmgui/core/text/font_draw.c"
#undef malloc
#undef calloc

static size_t replacement_group;
static size_t glyf_offset, hmtx_offset;
#define COUNT 1120u
#define EXTRA 1100u
#define WIDTH 640
#define HEIGHT 48
#define PIXELS (WIDTH * HEIGHT * 4)
static unsigned char ttf[80000];
static unsigned cps[COUNT];
static rmgui_font_t font;
static unsigned char pixels[PIXELS], expected[PIXELS];
static rmgui_fb_t fb = {WIDTH, HEIGHT, pixels};
static const rmgui_rect_t clip = {0, 0, WIDTH, HEIGHT};
static const rmgui_color_t white = {255, 255, 255, 255};
static int failures;
#define CHECK(x) do { if (!(x)) { \
    printf("FAIL font_emoji:%d: %s\n", __LINE__, #x); ++failures; \
} } while (0)

static void be16(size_t at, unsigned value)
{
    ttf[at] = (unsigned char)(value >> 8);
    ttf[at + 1] = (unsigned char)value;
}
static void be32(size_t at, unsigned value)
{
    be16(at, value >> 16);
    be16(at + 2, value);
}
static unsigned advance(unsigned glyph) { return 500u + glyph % 9u * 40u; }

/* A format-12 cmap gives each codepoint a distinct square outline and
 * hmtx advance. ZWJ and selectors deliberately have visible glyphs. */
static size_t make_face(void)
{
    static const unsigned special[] = {
        '?', 'A', 'V', 0x200d, 0x2190, 0x21ff, 0x2300, 0x23ff,
        0x2600, 0x27bf, 0x2b00, 0x2bff, 0xfe0e, 0xfe0f, 0xfffd,
        0x1f600, 0x1faff
    };
    unsigned count = 0;
    for (unsigned i = 0; i < sizeof special / sizeof special[0]; ++i)
        cps[count++] = special[i];
    for (unsigned i = 0; i < EXTRA; ++i)
        cps[count++] = 0x1f000u + i;
    for (unsigned i = 1; i < count; ++i) {
        unsigned cp = cps[i], j = i;
        while (j > 0 && cps[j - 1] > cp) {
            cps[j] = cps[j - 1];
            --j;
        }
        cps[j] = cp;
    }
    memset(ttf, 0, sizeof ttf);
    be32(0, 0x00010000);
    be16(4, 7);
    be16(6, 64);
    be16(8, 2);
    be16(10, 48);
    static const char tags[7][5] = {"head", "hhea", "maxp", "hmtx", "cmap", "loca", "glyf"};
    unsigned lengths[7] = {54, 36, 32, (count + 1) * 4,
                           28 + count * 12, (count + 2) * 4, (count + 1) * 24};
    size_t offsets[7], end = 12 + 7 * 16;
    for (unsigned i = 0; i < 7; ++i) {
        end = (end + 3) & ~(size_t)3;
        offsets[i] = end;
        memcpy(ttf + 12 + i * 16, tags[i], 4);
        be32(12 + i * 16 + 8, (unsigned)end);
        be32(12 + i * 16 + 12, lengths[i]);
        end += lengths[i];
    }
    CHECK(end <= sizeof ttf);
    glyf_offset = offsets[6];
    hmtx_offset = offsets[3];
    be32(offsets[0], 0x00010000);
    be32(offsets[0] + 12, 0x5f0f3cf5);
    be16(offsets[0] + 18, 1000);
    be16(offsets[0] + 40, 320);
    be16(offsets[0] + 42, 500);
    be16(offsets[0] + 46, 8);
    be16(offsets[0] + 48, 2);
    be16(offsets[0] + 50, 1);
    be32(offsets[1], 0x00010000);
    be16(offsets[1] + 4, 800);
    be16(offsets[1] + 6, (unsigned)-200);
    be16(offsets[1] + 10, 820);
    be16(offsets[1] + 14, 180);
    be16(offsets[1] + 16, 320);
    be16(offsets[1] + 18, 1);
    be16(offsets[1] + 34, count + 1);
    be32(offsets[2], 0x00010000);
    be16(offsets[2] + 4, count + 1);
    be16(offsets[2] + 6, 4);
    be16(offsets[2] + 8, 1);
    be16(offsets[2] + 14, 1);
    for (unsigned g = 0; g <= count; ++g) {
        be16(offsets[3] + g * 4, advance(g));
        be32(offsets[5] + g * 4, g * 24);
        size_t p = offsets[6] + g * 24;
        unsigned w = 200 + g % 7 * 20;
        be16(p, 1);
        be16(p + 6, w);
        be16(p + 8, 500);
        be16(p + 10, 3);
        ttf[p + 14] = 0x31;
        ttf[p + 15] = 0x21;
        ttf[p + 16] = 0x11;
        ttf[p + 17] = 0x21;
        be16(p + 18, w);
        be16(p + 20, (unsigned)-(int)w);
        be16(p + 22, 500);
    }
    be32(offsets[5] + (count + 1) * 4, (count + 1) * 24);
    size_t c = offsets[4];
    be16(c + 2, 1);
    be16(c + 4, 3);
    be16(c + 6, 10);
    be32(c + 8, 12);
    be16(c + 12, 12);
    be32(c + 16, 16 + count * 12);
    be32(c + 24, count);
    for (unsigned i = 0; i < count; ++i) {
        be32(c + 28 + i * 12, cps[i]);
        if (cps[i] == 0xfffd) replacement_group = c + 28 + i * 12;
        be32(c + 32 + i * 12, cps[i]);
        be32(c + 36 + i * 12, i + 1);
    }
    return end;
}

static size_t utf8(unsigned cp, char out[5])
{
    size_t n;
    if (cp < 0x80) { out[0] = (char)cp; n = 1; }
    else if (cp < 0x800) {
        out[0] = (char)(0xc0 | cp >> 6);
        out[1] = (char)(0x80 | (cp & 63)); n = 2;
    } else if (cp < 0x10000) {
        out[0] = (char)(0xe0 | cp >> 12);
        out[1] = (char)(0x80 | ((cp >> 6) & 63));
        out[2] = (char)(0x80 | (cp & 63)); n = 3;
    } else {
        out[0] = (char)(0xf0 | cp >> 18);
        out[1] = (char)(0x80 | ((cp >> 12) & 63));
        out[2] = (char)(0x80 | ((cp >> 6) & 63));
        out[3] = (char)(0x80 | (cp & 63)); n = 4;
    }
    out[n] = 0;
    return n;
}
static unsigned glyph_for(unsigned cp)
{
    for (unsigned i = 0; i < COUNT && cps[i] != 0; ++i)
        if (cps[i] == cp) return i + 1;
    return 0;
}
static void draw(const char *s, size_t n, int x, int px)
{
    rmgui_font_draw(&font, &fb, clip, x, 0, s, n, px, white);
}
static int ink(void)
{
    for (size_t i = 0; i < sizeof pixels; ++i)
        if (pixels[i]) return 1;
    return 0;
}
static void check_codepoints(void)
{
    static const unsigned present[] = {
        0x2190, 0x21ff, 0x2300, 0x23ff, 0x2600, 0x27bf,
        0x2b00, 0x2bff, 0x1f000, 0x1f300, 0x1f600, 0x1f3fb,
        0x1f3ff, 0x1f1e6, 0x1f1ff, 0x1faff
    };
    for (unsigned i = 0; i < sizeof present / sizeof present[0]; ++i) {
        char s[5]; size_t n = utf8(present[i], s);
        unsigned g = glyph_for(present[i]);
        int w = (int)(advance(g) * 0.016f + 0.5f);
        CHECK(g != 0);
        CHECK(rmgui_font_measure(&font, s, n, 16) == w);
        CHECK(rmgui_font_fit(&font, s, n, 16, w) == n);
        CHECK(rmgui_font_fit(&font, s, n, 16, w - 1) == 0);
        memset(pixels, 0, sizeof pixels); draw(s, n, 0, 16);
        CHECK(ink());
    }
    const unsigned absent[] = {0x2191, 0x2301, 0x2601, 0x2b01, 0x1f601,
                               0x218f, 0x2200, 0x22ff, 0x2400, 0x25ff,
                               0x27c0, 0x2aff, 0x2c00, 0x1efff, 0x1fb00};
    for (unsigned i = 0; i < sizeof absent / sizeof absent[0]; ++i) {
        char s[5]; size_t n = utf8(absent[i], s);
        memset(pixels, 0, sizeof pixels); draw("\xef\xbf\xbd", 3, 0, 16);
        memcpy(expected, pixels, sizeof pixels);
        memset(pixels, 0, sizeof pixels); draw(s, n, 0, 16);
        CHECK(memcmp(expected, pixels, sizeof pixels) == 0);
        CHECK(rmgui_font_measure(&font, s, n, 16) ==
              rmgui_font_measure(&font, "\xef\xbf\xbd", 3, 16));
    }
}
static void check_zero_and_mixed(void)
{
    static const unsigned run[] = {'A', 0x2190, 0x200d, 0xfe0e, 0xfe0f,
                                   0x1f600, 0x1f3fb, 0x1f1e6, 'V'};
    char text[64] = {0}; size_t boundaries[10] = {0}, length = 0;
    int pen = 0, count = allocations;
    rmgui_text_prefix_cursor_t cursor = {0};
    for (unsigned i = 0; i < sizeof run / sizeof run[0]; ++i) {
        char s[5]; size_t n = utf8(run[i], s);
        memcpy(text + length, s, n); length += n; boundaries[i + 1] = length;
    }
    for (int px = 1; px <= 32; ++px) {
        CHECK(rmgui_font_measure(&font, "\xe2\x80\x8d\xef\xb8\x8e\xef\xb8\x8f", 9, px) == 0);
        CHECK(rmgui_font_fit(&font, "\xe2\x80\x8d\xef\xb8\x8e\xef\xb8\x8f", 9, px, 0) == 9);
    }
    CHECK(allocations == count);
    memset(pixels, 0, sizeof pixels);
    draw("\xe2\x80\x8d\xef\xb8\x8e\xef\xb8\x8f", 9, 0, 16);
    CHECK(!ink() && allocations == count);
    draw(text, length, 0, 16); memcpy(expected, pixels, sizeof pixels);
    memset(pixels, 0, sizeof pixels);
    for (unsigned i = 0; i < sizeof run / sizeof run[0]; ++i) {
        char s[5]; size_t n = utf8(run[i], s);
        int w, h;
        draw(s, n, pen, 16);
        if (run[i] != 0x200d && run[i] != 0xfe0e && run[i] != 0xfe0f)
            pen += (int)(advance(glyph_for(run[i])) * 0.016f + 0.5f);
        CHECK(rmgui_font_measure_prefix(&font, text, length, 0, boundaries[i + 1],
                                        16, &cursor, &w, &h) == 0);
        CHECK(w == pen && h == 18);
        CHECK(rmgui_font_measure(&font, text, boundaries[i + 1], 16) == pen);
    }
    CHECK(memcmp(expected, pixels, sizeof pixels) == 0);
    CHECK(rmgui_font_measure(&font, text, length, 16) == pen);
    for (int max = 0; max <= pen; ++max) {
        size_t fit = rmgui_font_fit(&font, text, length, 16, max);
        CHECK(rmgui_font_measure(&font, text, fit, 16) <= max);
        unsigned i = 0;
        while (i < sizeof run / sizeof run[0] && boundaries[i] < fit) ++i;
        CHECK(boundaries[i] == fit);
        if (fit < length)
            CHECK(rmgui_font_measure(&font, text, boundaries[i + 1], 16) > max);
    }
    for (int max = 1; max <= pen; ++max) {
        int w, h, widest = 0, height = 0;
        size_t offset = 0;
        do {
            rmgui_text_line_t line;
            CHECK(rmgui_text_flow_line_prefix(text, length, offset, 16, max,
                  rmgui_font_measure_layout, rmgui_font_measure_prefix, &font, NULL, 0, &line) == 0);
            CHECK(line.next > offset);
            CHECK(line.width == rmgui_font_measure(&font, text + offset, line.end - offset, 16));
            if (line.width > widest) widest = line.width;
            height += line.height; offset = line.next;
        } while (offset < length);
        CHECK(rmgui_font_measure_layout(&font, text, 16, max, &w, &h) == 0);
        CHECK(w == (widest < max ? widest : max) && h == height);
    }
}
static void check_cache(size_t length)
{
    rmgui_font_fini(&font);
    CHECK(rmgui_font_init(&font, ttf, length) == 0);
    static rmgui_font_t untouched;
    memcpy(&untouched, &font, sizeof font);
    int before = allocations;
    CHECK(rmgui_font_measure(&font, "\xf0\x9f\x98\x80", 4, 16) > 0);
    CHECK(memcmp(&untouched, &font, sizeof font) == 0 && allocations == before);
    draw("\xe2\x80\x8d\xef\xb8\x8f", 6, 0, 16);
    CHECK(allocations == before && rmgui_font_dropped_glyphs(&font) == 0);
    refuse = 1;
    draw("A", 1, 0, 16);
    CHECK(rmgui_font_dropped_glyphs(&font) == 1);
    refuse = 0;
    for (unsigned i = 0; i < EXTRA; ++i) {
        char s[5]; size_t n = utf8(0x1f000u + i, s);
        draw(s, n, 0, 16);
    }
    glyph_cache_t *cache = &((font_state_t *)(void *)font.bytes)->cache;
    CHECK(cache->glyph_count == EXTRA);
    CHECK(cache->page_count > 0 && cache->page_count <= 4);
    int count = allocations;
    for (unsigned i = 0; i < EXTRA; ++i) {
        char s[5]; size_t n = utf8(0x1f000u + i, s);
        CHECK(index_find(cache, (uint16_t)glyph_for(0x1f000u + i), 16) >= 0);
        draw(s, n, 0, 16);
    }
    CHECK(allocations == count);
    CHECK(rmgui_font_dropped_glyphs(&font) == 1);
    for (unsigned i = 0; i < EXTRA; ++i) {
        char s[5]; size_t n = utf8(0x1f000u + i, s);
        draw(s, n, 0, 17);
    }
    CHECK(cache->glyph_count <= GLYPHS_MAX);
    for (unsigned i = 0; i < EXTRA; ++i) {
        char s[5]; size_t n = utf8(0x1f000u + i, s);
        draw(s, n, 0, 16);
    }
    CHECK(rmgui_font_dropped_glyphs(&font) == 1);
    draw("A", 1, 0, INT_MAX);
    CHECK(rmgui_font_dropped_glyphs(&font) == 2);
    printf("font_emoji: retained %u distinct 16px glyphs; %d atlas pages; state=%zu font=%zu storage=%u\n",
           EXTRA, cache->page_count, sizeof(font_state_t), sizeof font, (unsigned)RMGUI_FONT_BYTES);
}

static void check_tofu(size_t length)
{
    rmgui_font_fini(&font);
    be32(replacement_group, 0xffff);
    be32(replacement_group + 4, 0xffff);
    CHECK(rmgui_font_init(&font, ttf, length) == 0);
    const char absent[] = "\xf0\x9f\x98\x81";
    CHECK(rmgui_font_measure(&font, absent, 4, 16) ==
          (int)(advance(glyph_for('?')) * 0.016f + 0.5f));
    memset(pixels, 0, sizeof pixels); draw(absent, 4, 0, 16);
    CHECK(ink());
    glyph_cache_t *cache = &((font_state_t *)(void *)font.bytes)->cache;
    CHECK(index_find(cache, 0, 16) >= 0);
    memcpy(expected, pixels, sizeof pixels);
    memset(pixels, 0, sizeof pixels); draw("\xef\xbf\xbd", 3, 0, 16);
    CHECK(memcmp(expected, pixels, sizeof pixels) == 0);
}

static void check_repository_face(const char *path)
{
    FILE *f = fopen(path, "rb");
    CHECK(f != NULL);
    if (f == NULL) return;
    CHECK(fseek(f, 0, SEEK_END) == 0);
    long size = ftell(f);
    CHECK(size > 0);
    rewind(f);
    unsigned char *bytes = malloc(size > 0 ? (size_t)size : 1);
    CHECK(bytes != NULL);
    if (bytes == NULL) { fclose(f); return; }
    CHECK(size > 0 && fread(bytes, 1, (size_t)size, f) == (size_t)size);
    fclose(f);
    rmgui_font_fini(&font);
    CHECK(rmgui_font_init(&font, bytes, (size_t)size) == 0);
    const rmgui_font_face_t *face = rmgui__font_face(&font);
    static const unsigned present[] = {0x2190, 0x2308, 0x266d, 0x1f67c};
    for (unsigned i = 0; i < sizeof present / sizeof present[0]; ++i) {
        char text[5]; size_t n = utf8(present[i], text);
        unsigned token = rmgui__font_face_token(face, present[i]);
        CHECK(token >= RMGUI_FONT_GLYPH_TOKEN && token != RMGUI_FONT_ZERO_TOKEN);
        rmgui_font_shaper_t shaper; rmgui_font_step_t step = {0};
        rmgui__font_shaper_init(&shaper, face, text, 0, n,
                                rmgui__font_face_scale(face, 16.0f));
        CHECK(rmgui__font_shaper_step(&shaper, &step) && step.slot == token);
        CHECK(rmgui_font_measure(&font, text, n, 16) == step.advance);
    }
    memset(pixels, 0, sizeof pixels); draw("\xef\xbf\xbd", 3, 0, 16);
    memcpy(expected, pixels, sizeof pixels);
    memset(pixels, 0, sizeof pixels); draw("\xf0\x9f\x98\x80", 4, 0, 16);
    CHECK(memcmp(expected, pixels, sizeof pixels) == 0);
    CHECK(rmgui_font_measure(&font, "\xf0\x9f\x98\x80", 4, 16) ==
          rmgui_font_measure(&font, "\xef\xbf\xbd", 3, 16));
    rmgui_font_fini(&font);
    free(bytes);
}

static void check_large_outline(void)
{
    rmgui_font_fini(&font);
    size_t length = make_face();
    unsigned glyph = glyph_for(0x1f600);
    size_t outline = glyf_offset + glyph * 24;
    be16(outline + 6, 30000);
    be16(outline + 18, 30000);
    be16(outline + 20, (unsigned)-30000);
    be16(hmtx_offset + glyph * 4, 30000);
    CHECK(rmgui_font_init(&font, ttf, length) == 0);
    static const int sizes[] = {50000000, 100000000, INT_MAX};
    const char emoji[] = "\xf0\x9f\x98\x80";
    for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
        int px = sizes[i];
        int width = px == 50000000 ? 1500000000 : INT_MAX;
        CHECK(rmgui_font_measure(&font, emoji, 4, px) == width);
        CHECK(rmgui_font_fit(&font, emoji, 4, px, width) == 4);
        CHECK(rmgui_font_measure(&font, "A", 1, px) ==
              rmgui__font_round_float((float)advance(glyph_for('A')) *
                  rmgui__font_face_scale(rmgui__font_face(&font), (float)px)));
        rmgui_text_prefix_cursor_t cursor = {0};
        int w, h;
        CHECK(rmgui_font_measure_prefix(&font, emoji, 4, 0, 4, px,
                                        &cursor, &w, &h) == 0 && w == width);
        memset(pixels, 0x37, sizeof pixels);
        memcpy(expected, pixels, sizeof pixels);
        uint64_t dropped = rmgui_font_dropped_glyphs(&font);
        draw(emoji, 4, 0, px);
        CHECK(rmgui_font_dropped_glyphs(&font) == dropped + 1);
        CHECK(memcmp(expected, pixels, sizeof pixels) == 0);
        if (px >= 100000000) {
            const rmgui_font_face_t *face = rmgui__font_face(&font);
            float scale = rmgui__font_face_scale(face, (float)px);
            int x0, y0, x1, y1;
            CHECK(!rmgui__font_face_glyph_box(face, (int)glyph, scale,
                                             &x0, &y0, &x1, &y1));
            CHECK(!rmgui__font_face_repertoire_box(face, scale,
                                                  &x0, &y0, &x1, &y1));
            CHECK(!rmgui__font_face_render(face, pixels, 1, 1, 4, scale,
                                          (int)glyph));
            CHECK(memcmp(expected, pixels, sizeof pixels) == 0);
        }
    }
    puts("font_emoji: large-outline draws dropped safely; huge advances saturate PASS");
}
int main(int argc, char **argv)
{
    int digest = argc > 1 && strcmp(argv[1], "--digest") == 0;
    size_t length = make_face();
    CHECK(rmgui_font_init(&font, ttf, length) == 0);
    check_codepoints(); check_zero_and_mixed();
    if (!digest) {
        check_cache(length);
        check_tofu(length);
        CHECK(argc == 2);
        if (argc == 2) check_repository_face(argv[1]);
        check_large_outline();
    }
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < sizeof pixels; ++i) hash = (hash ^ pixels[i]) * 16777619u;
    rmgui_font_fini(&font);
    if (failures) return 1;
    if (digest) printf("font_emoji %08x\n", (unsigned)hash);
    else puts("font_emoji: repertoire, zero-width, pen, fit, prefix, wrap, cache and drops PASS");
    return 0;
}
