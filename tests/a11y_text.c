/* Manual visual-order fixtures exercise accessibility without font assets. */
#include <rmgui/a11y_shaped_text.h>

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { \
    printf("FAIL a11y_text:%d: %s\n", __LINE__, #x); ++failures; \
} } while (0)

static int failures;
static uint32_t hash = UINT32_C(2166136261);

static void number(uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) {
        hash = (hash ^ (value & 255u)) * UINT32_C(16777619);
        value >>= 8;
    }
}

static void rectangle(rmgui_rect_t actual, int x, int y, int w, int h)
{
    CHECK(actual.x == x && actual.y == y && actual.w == w && actual.h == h);
    number((uint32_t)actual.x); number((uint32_t)actual.y);
    number((uint32_t)actual.w); number((uint32_t)actual.h);
}

static void hit(const rmgui_text_shaped_t *text, int x, int y,
    size_t expected, rmgui_text_affinity_t expected_affinity)
{
    size_t offset = SIZE_MAX, core_offset = SIZE_MAX;
    rmgui_text_affinity_t affinity = RMGUI_TEXT_AFFINITY_AFTER;
    rmgui_text_affinity_t core_affinity = RMGUI_TEXT_AFFINITY_AFTER;
    CHECK(rmgui_a11y_text_offset(text, x, y, &offset, &affinity) == 0);
    CHECK(offset == expected && affinity == expected_affinity);
    CHECK(rmgui_text_hit(text, x, y, &core_offset, &core_affinity) == 0);
    CHECK(offset == core_offset && affinity == core_affinity);
    number((uint32_t)offset); number((uint32_t)affinity);
}

static void refused(const rmgui_text_shaped_t *text, size_t start, size_t end,
    size_t capacity)
{
    rmgui_rect_t rects[4], before[4];
    size_t count = 123;
    memset(rects, 0x5a, sizeof rects); memcpy(before, rects, sizeof rects);
    CHECK(rmgui_a11y_text_selection(text, start, end, rects, capacity, &count) == -1);
    CHECK(count == 123 && memcmp(rects, before, sizeof rects) == 0);
}

static void bidi(void)
{
    /* Logical A, alef, bet, Z; visual A, bet, alef, Z. */
    static const char bytes[] = "A\xd7\x90\xd7\x91Z";
    static const rmgui_text_glyph_t glyphs[] = {
        {.glyph = {.cluster = 0, .end = 1, .advance_x = 10}, .x = 0},
        {.glyph = {.cluster = 3, .end = 5, .advance_x = 10}, .x = 10, .level = 1},
        {.glyph = {.cluster = 1, .end = 3, .advance_x = 10}, .x = 20, .level = 1},
        {.glyph = {.cluster = 5, .end = 6, .advance_x = 10}, .x = 30}
    };
    static const rmgui_text_shaped_line_t line = {
        .start = 0, .end = 6, .next = 6, .count = 4, .width = 40
    };
    const rmgui_text_shaped_t text = {
        .text = bytes, .length = sizeof bytes - 1, .glyphs = glyphs, .glyph_count = 4,
        .lines = &line, .line_count = 1, .width = 40, .height = 12, .font_px = 10
    };
    rmgui_rect_t rects[4], core[4];
    size_t count = 99, core_count = 99;
    CHECK(rmgui_a11y_text_selection(&text, 0, 3, NULL, 0, &count) == 0 && count == 2);
    CHECK(rmgui_a11y_text_selection(&text, 0, 3, rects, 4, &count) == 0 && count == 2);
    rectangle(rects[0], 0, 0, 10, 12); rectangle(rects[1], 20, 0, 10, 12);
    CHECK(rmgui_text_selection(&text, 0, 3, core, 4, &core_count) == 0);
    CHECK(count == core_count);
    for (size_t i = 0; i < count; ++i) {
        CHECK(rects[i].x == core[i].x && rects[i].y == core[i].y &&
            rects[i].w == core[i].w && rects[i].h == core[i].h);
    }
    CHECK(rmgui_a11y_text_selection(&text, 1, 5, rects, 4, &count) == 0 && count == 1);
    rectangle(rects[0], 10, 0, 20, 12);
    CHECK(rmgui_a11y_text_selection(&text, 0, 6, rects, 4, &count) == 0 && count == 1);
    rectangle(rects[0], 0, 0, 40, 12);
    count = 99;
    CHECK(rmgui_a11y_text_selection(&text, 3, 3, rects, 0, &count) == 0 && count == 0);
    hit(&text, 11, 0, 5, RMGUI_TEXT_AFFINITY_BEFORE);
    hit(&text, 21, 0, 3, RMGUI_TEXT_AFFINITY_BEFORE);
    hit(&text, 29, 0, 1, RMGUI_TEXT_AFFINITY_AFTER);
    hit(&text, INT_MIN, INT_MIN, 0, RMGUI_TEXT_AFFINITY_AFTER);
    hit(&text, INT_MAX, INT_MAX, 6, RMGUI_TEXT_AFFINITY_BEFORE);
    refused(&text, 0, 3, 1); refused(&text, 2, 3, 4);
    refused(&text, 0, 2, 4); refused(&text, 2, 2, 4);
    refused(&text, 4, 5, 4); refused(&text, 5, 4, 4);
    refused(&text, 0, 7, 4); refused(NULL, 0, 0, 4);
    refused(&text, SIZE_MAX, SIZE_MAX, 4);
    CHECK(rmgui_a11y_text_selection(&text, 0, 1, rects, 4, NULL) == -1);
    size_t offset = 77;
    rmgui_text_affinity_t affinity = RMGUI_TEXT_AFFINITY_BEFORE;
    CHECK(rmgui_a11y_text_offset(NULL, 0, 0, &offset, &affinity) == -1);
    CHECK(offset == 77 && affinity == RMGUI_TEXT_AFFINITY_BEFORE);
    CHECK(rmgui_a11y_text_offset(&text, 0, 0, &offset, NULL) == -1 && offset == 77);
    CHECK(rmgui_a11y_text_offset(&text, 0, 0, NULL, &affinity) == -1);
    CHECK(affinity == RMGUI_TEXT_AFFINITY_BEFORE);
}

static void ligature_and_lines(void)
{
    static const rmgui_text_glyph_t glyphs[] = {
        {.glyph = {.cluster = 0, .end = 2, .advance_x = 16}},
        {.glyph = {.cluster = 3, .end = 4, .advance_x = 10}, .y = 12, .line = 1}
    };
    static const rmgui_text_shaped_line_t lines[] = {
        {.start = 0, .end = 2, .next = 3, .count = 1, .width = 16},
        {.start = 3, .end = 4, .next = 4, .first = 1, .count = 1, .width = 10, .y = 12}
    };
    const rmgui_text_shaped_t text = {
        .text = "fi\nZ", .length = 4, .glyphs = glyphs, .glyph_count = 2,
        .lines = lines, .line_count = 2, .width = 16, .height = 24, .font_px = 10
    };
    rmgui_rect_t rects[2];
    size_t count = 99;
    CHECK(rmgui_a11y_text_selection(&text, 1, 2, rects, 2, &count) == 0 && count == 1);
    rectangle(rects[0], 0, 0, 16, 12);
    CHECK(rmgui_a11y_text_selection(&text, 1, 4, rects, 2, &count) == 0 && count == 2);
    rectangle(rects[0], 0, 0, 16, 12); rectangle(rects[1], 0, 12, 10, 12);
    refused(&text, 1, 4, 1);
    CHECK(rmgui_a11y_text_selection(&text, 2, 3, rects, 2, &count) == 0 && count == 0);
    hit(&text, 3, 0, 0, RMGUI_TEXT_AFFINITY_AFTER);
    hit(&text, 13, 0, 2, RMGUI_TEXT_AFFINITY_BEFORE);
    hit(&text, 1, 13, 3, RMGUI_TEXT_AFFINITY_AFTER);
}

static void subparts(void)
{
    /* Valid supplementary scalar; truncated 3-byte scalar; stray continuation;
     * overlong and surrogate encodings; truncated 4-byte scalar. */
    static const char bytes[] = {
        (char)0xf0, (char)0x9f, (char)0x98, (char)0x80,
        (char)0xe2, (char)0x82, 'X', (char)0x80,
        (char)0xe0, (char)0x80, (char)0x80,
        (char)0xed, (char)0xa0, (char)0x80,
        (char)0xf0, (char)0x90, (char)0x80
    };
    static const size_t bounds[] = {0, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 17};
    rmgui_text_glyph_t glyphs[11] = {0};
    rmgui_text_shaped_line_t line = {.end = sizeof bytes, .next = sizeof bytes,
        .count = 11, .width = 110};
    rmgui_text_shaped_t text = {.text = bytes, .length = sizeof bytes,
        .glyphs = glyphs, .glyph_count = 11, .lines = &line, .line_count = 1,
        .width = 110, .height = 12, .font_px = 10};
    for (size_t i = 0; i < 11; ++i) {
        glyphs[i].glyph.cluster = bounds[i]; glyphs[i].glyph.end = bounds[i + 1];
        glyphs[i].glyph.advance_x = 10; glyphs[i].x = (int)i * 10;
    }
    for (size_t i = 0; i < 11; ++i)
        hit(&text, (int)i * 10 + 1, 0, bounds[i], RMGUI_TEXT_AFFINITY_AFTER);
    for (size_t start = 0; start <= sizeof bytes; ++start) {
        int start_ok = 0;
        for (size_t i = 0; i < sizeof bounds / sizeof bounds[0]; ++i)
            if (bounds[i] == start) start_ok = 1;
        for (size_t end = start; end <= sizeof bytes; ++end) {
            int end_ok = 0;
            for (size_t i = 0; i < sizeof bounds / sizeof bounds[0]; ++i)
                if (bounds[i] == end) end_ok = 1;
            size_t count = 99;
            int rc = rmgui_a11y_text_selection(&text, start, end, NULL, 0, &count);
            CHECK(rc == (start_ok && end_ok ? 0 : -1));
            if (rc == -1) CHECK(count == 99);
            else CHECK(count == (start == end ? 0u : 1u));
            number((uint32_t)(rc + 1)); number((uint32_t)count);
        }
    }
    refused(&text, 5, 6, 4); refused(&text, 14, 16, 4);
}

static void empty(void)
{
    static const rmgui_text_shaped_line_t line = {0};
    const rmgui_text_shaped_t text = {.text = "", .lines = &line,
        .line_count = 1, .font_px = 10, .height = 12};
    rmgui_rect_t rect = {1, 2, 3, 4};
    size_t count = 99;
    CHECK(rmgui_a11y_text_selection(&text, 0, 0, &rect, 0, &count) == 0 && count == 0);
    rectangle(rect, 1, 2, 3, 4);
    hit(&text, 100, -100, 0, RMGUI_TEXT_AFFINITY_AFTER);
    refused(&text, 0, 1, 4);
    rmgui_text_shaped_t bad = text;
    bad.text = NULL; refused(&bad, 0, 0, 4);
    bad = text; bad.lines = NULL; refused(&bad, 0, 0, 4);
}

int main(int argc, char **argv)
{
    int digest = argc == 2 && strcmp(argv[1], "--digest") == 0;
    CHECK(argc == 1 || digest);
    bidi(); ligature_and_lines(); subparts(); empty();
    if (failures) return 1;
    if (digest) printf("a11y_text %08x\n", (unsigned)hash);
    else puts("a11y_text: logical UTF-8 ranges, bidi hits, ligatures and maximal subparts PASS");
    return 0;
}
