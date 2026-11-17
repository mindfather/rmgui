/* Allocation-free shaping seams and the opt-in layout pipeline. Synthetic
 * TrueType outlines keep the native/wasm digest independent of installed fonts. */
#include <rmgui/text_shape.h>
#include <rmgui/draw_target.h>

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAP 64u
#define GLYPHS 128u
#define LINES 16u
#define FACE_BYTES 8192u
#define PX 20
#define CHECK(x) do { if (!(x)) { \
    printf("FAIL shaping:%d: %s\n", __LINE__, #x); ++failures; \
} } while (0)

static int failures;
static uint32_t hash = UINT32_C(2166136261);
static rmgui_font_t latin, rtl;
static unsigned char latin_bytes[FACE_BYTES], rtl_bytes[FACE_BYTES];
static const uint32_t latin_cps[] = {
    ' ', '?', 'A', 'B', 'V', 'X', 'f', 'i', 'x', 0xfffd
};
static const uint32_t rtl_cps[] = {
    0x5d0, 0x5d1, 0x5d2, 0x5d3, 0x5d4, 0x5d5,
    0x627, 0x628, 0x62a, 0x2190, 0x2191
};
static const rmgui_font_t *const ordered[] = {&latin, &rtl};
static const rmgui_fallback_request_t fallback = {
    .fonts = ordered, .font_count = 2
};

typedef struct {
    uint32_t codepoints[CAP];
    size_t offsets[CAP + 1], clusters[CAP + 1], visual[CAP];
    uint8_t levels[CAP];
    rmgui_bidi_work_t bidi[CAP];
    const rmgui_font_t *fonts[CAP];
    rmgui_fallback_run_t runs[CAP];
    rmgui_shaped_glyph_t shaped[GLYPHS], scratch[GLYPHS];
    rmgui_text_glyph_t glyphs[GLYPHS];
    rmgui_text_shaped_line_t lines[LINES];
    rmgui_text_shape_storage_t storage;
    rmgui_text_options_t options;
} workspace_t;
static workspace_t workspace;

static void number(uint32_t value)
{
    /* Hash integer values, never pointers, padding or native-size bytes. */
    for (unsigned i = 0; i < 4; ++i) {
        hash = (hash ^ (value & 255u)) * UINT32_C(16777619);
        value >>= 8;
    }
}

static void record(const rmgui_text_shaped_t *text)
{
    number((uint32_t)text->length);
    number((uint32_t)text->glyph_count);
    number((uint32_t)text->line_count);
    number((uint32_t)text->width); number((uint32_t)text->height);
    for (size_t i = 0; i < text->glyph_count; ++i) {
        const rmgui_text_glyph_t *g = &text->glyphs[i];
        number(g->glyph.glyph); number(g->glyph.codepoint);
        number((uint32_t)g->glyph.cluster); number((uint32_t)g->glyph.end);
        number((uint32_t)g->glyph.advance_x); number((uint32_t)g->glyph.advance_y);
        number((uint32_t)g->glyph.offset_x); number((uint32_t)g->glyph.offset_y);
        number((uint32_t)g->x); number((uint32_t)g->y);
        number((uint32_t)g->line); number(g->level);
        number(g->font == &latin ? 0u : g->font == &rtl ? 1u : 2u);
    }
    for (size_t i = 0; i < text->line_count; ++i) {
        const rmgui_text_shaped_line_t *line = &text->lines[i];
        number((uint32_t)line->start); number((uint32_t)line->end);
        number((uint32_t)line->next); number((uint32_t)line->first);
        number((uint32_t)line->count); number((uint32_t)line->width);
        number((uint32_t)line->y);
    }
}

static void be16(unsigned char *bytes, size_t at, unsigned value)
{
    bytes[at] = (unsigned char)(value >> 8);
    bytes[at + 1] = (unsigned char)value;
}

static void be32(unsigned char *bytes, size_t at, unsigned value)
{
    be16(bytes, at, value >> 16); be16(bytes, at + 2, value);
}

/* Same format-12 cmap/long-loca square construction as font_emoji.c. Different
 * glyph outlines make the chosen glyph observable in the rendering check. */
static size_t make_face(unsigned char *bytes, size_t capacity,
                        const uint32_t *cps, unsigned count)
{
    static const char tags[7][5] = {
        "head", "hhea", "maxp", "hmtx", "cmap", "loca", "glyf"
    };
    const unsigned lengths[7] = {54, 36, 32, (count + 1) * 4,
        28 + count * 12, (count + 2) * 4, (count + 1) * 24};
    size_t offsets[7], end = 12 + 7 * 16;
    memset(bytes, 0, capacity);
    be32(bytes, 0, 0x00010000); be16(bytes, 4, 7);
    be16(bytes, 6, 64); be16(bytes, 8, 2); be16(bytes, 10, 48);
    for (unsigned i = 0; i < 7; ++i) {
        end = (end + 3) & ~(size_t)3;
        offsets[i] = end;
        memcpy(bytes + 12 + i * 16, tags[i], 4);
        be32(bytes, 12 + i * 16 + 8, (unsigned)end);
        be32(bytes, 12 + i * 16 + 12, lengths[i]);
        end += lengths[i];
    }
    CHECK(end <= capacity);
    be32(bytes, offsets[0], 0x00010000);
    be32(bytes, offsets[0] + 12, 0x5f0f3cf5);
    be16(bytes, offsets[0] + 18, 1000);
    be16(bytes, offsets[0] + 40, 320); be16(bytes, offsets[0] + 42, 500);
    be16(bytes, offsets[0] + 46, 8); be16(bytes, offsets[0] + 48, 2);
    be16(bytes, offsets[0] + 50, 1);
    be32(bytes, offsets[1], 0x00010000);
    be16(bytes, offsets[1] + 4, 800); be16(bytes, offsets[1] + 6, (unsigned)-200);
    be16(bytes, offsets[1] + 10, 600); be16(bytes, offsets[1] + 14, 280);
    be16(bytes, offsets[1] + 16, 320); be16(bytes, offsets[1] + 18, 1);
    be16(bytes, offsets[1] + 34, count + 1);
    be32(bytes, offsets[2], 0x00010000);
    be16(bytes, offsets[2] + 4, count + 1);
    be16(bytes, offsets[2] + 6, 4); be16(bytes, offsets[2] + 8, 1);
    be16(bytes, offsets[2] + 14, 1);
    for (unsigned g = 0; g <= count; ++g) {
        unsigned width = 200 + g % 7 * 20;
        size_t p = offsets[6] + g * 24;
        be16(bytes, offsets[3] + g * 4, 600);
        be32(bytes, offsets[5] + g * 4, g * 24);
        be16(bytes, p, 1); be16(bytes, p + 6, width);
        be16(bytes, p + 8, 500); be16(bytes, p + 10, 3);
        bytes[p + 14] = 0x31; bytes[p + 15] = 0x21;
        bytes[p + 16] = 0x11; bytes[p + 17] = 0x21;
        be16(bytes, p + 18, width); be16(bytes, p + 20, (unsigned)-(int)width);
        be16(bytes, p + 22, 500);
    }
    be32(bytes, offsets[5] + (count + 1) * 4, (count + 1) * 24);
    size_t c = offsets[4];
    be16(bytes, c + 2, 1); be16(bytes, c + 4, 3); be16(bytes, c + 6, 10);
    be32(bytes, c + 8, 12); be16(bytes, c + 12, 12);
    be32(bytes, c + 16, 16 + count * 12); be32(bytes, c + 24, count);
    for (unsigned i = 0; i < count; ++i) {
        be32(bytes, c + 28 + i * 12, cps[i]);
        be32(bytes, c + 32 + i * 12, cps[i]);
        /* Legacy-supported arrows alias the first two Hebrew glyphs, so the
         * independent renderer oracle never relies on legacy Hebrew coverage. */
        unsigned glyph = cps[i] == 0x2190 ? 1u : cps[i] == 0x2191 ? 2u : i + 1;
        be32(bytes, c + 36 + i * 12, glyph);
    }
    return end;
}

static void reset(void)
{
    workspace_t *w = &workspace;
    w->storage = (rmgui_text_shape_storage_t){
        .codepoints = w->codepoints, .offsets = w->offsets,
        .clusters = w->clusters, .visual = w->visual, .levels = w->levels,
        .bidi = w->bidi, .fonts = w->fonts, .runs = w->runs, .capacity = CAP,
        .shaped = w->shaped, .scratch = w->scratch, .glyphs = w->glyphs,
        .glyph_capacity = GLYPHS, .lines = w->lines, .line_capacity = LINES
    };
    w->options = (rmgui_text_options_t){.paragraph = RMGUI_BIDI_AUTO,
        .fallback = &fallback, .storage = &w->storage};
}

static int shape(const char *text, int width, rmgui_text_shaped_t *result)
{
    return rmgui_text_shape(&latin, text, strlen(text), PX, width,
                            &workspace.options, result);
}

/* Deliberately malformed hosts must be refused before public output commit. */
typedef enum {
    HOST_OK, HOST_REVERSE, HOST_MIDBYTE, HOST_EMPTY_CLUSTER, HOST_PAST_END,
    HOST_GLYPH_RANGE, HOST_NEGATIVE_X, HOST_NEGATIVE_Y, HOST_FAILURE,
    HOST_CHANGED_COUNT, HOST_GROUP_END, HOST_OVERLAP, HOST_LIGATURE, HOST_GROUP,
    HOST_OVERFLOW
} host_mode_t;
typedef struct {
    host_mode_t mode;
    size_t calls;
    uint32_t script;
    const char *language;
} host_t;

static int host_shape(void *user, const rmgui_shaper_run_t *run,
    rmgui_shaped_glyph_t *output, size_t capacity, size_t *count)
{
    host_t *host = user;
    rmgui_shaped_glyph_t glyphs[GLYPHS];
    size_t n = 0;
    ++host->calls;
    CHECK(run->script == host->script);
    CHECK(run->language == host->language);
    if (rmgui_shaper_simple(NULL, run, glyphs, GLYPHS, &n) != 0) return -1;
    if (host->mode == HOST_LIGATURE) {
        size_t to = 0;
        for (size_t i = 0; i < n; ++i) {
            if (i + 1 < n && glyphs[i].codepoint == 'f' &&
                glyphs[i + 1].codepoint == 'i') {
                /* Existing synthetic X glyph, not an invented glyph index. */
                glyphs[i].glyph = 6;
                glyphs[i].codepoint = 0;
                glyphs[i].end = glyphs[i + 1].end;
                glyphs[i].advance_x = 17;
                glyphs[i].offset_x = 2; glyphs[i].offset_y = 1;
                glyphs[to++] = glyphs[i++];
            } else glyphs[to++] = glyphs[i];
        }
        n = to;
    } else if (host->mode == HOST_GROUP && n >= 2) {
        memmove(glyphs + 2, glyphs + 1, (n - 1) * sizeof glyphs[0]);
        glyphs[1] = glyphs[0];
        glyphs[0].advance_x = 7; glyphs[1].advance_x = 5;
        glyphs[1].glyph = 2;
        ++n;
    }
    if (output == NULL) { *count = n; return 0; }
    if (capacity < n) return -1;
    if (host->mode == HOST_REVERSE && n >= 2) {
        rmgui_shaped_glyph_t swap = glyphs[0];
        glyphs[0] = glyphs[1]; glyphs[1] = swap;
    }
    if (host->mode == HOST_MIDBYTE) glyphs[0].end = 1;
    if (host->mode == HOST_EMPTY_CLUSTER) glyphs[0].end = glyphs[0].cluster;
    if (host->mode == HOST_PAST_END) glyphs[n - 1].end = run->length + 1;
    if (host->mode == HOST_GLYPH_RANGE) glyphs[0].glyph = UINT32_MAX;
    if (host->mode == HOST_NEGATIVE_X) glyphs[0].advance_x = -1;
    if (host->mode == HOST_NEGATIVE_Y) glyphs[0].advance_y = -1;
    if (host->mode == HOST_GROUP_END && n >= 2) glyphs[1].cluster = glyphs[0].cluster;
    if (host->mode == HOST_OVERFLOW)
        for (size_t i = 0; i < n; ++i) glyphs[i].advance_x = INT_MAX;
    if (host->mode == HOST_OVERLAP && n >= 2) glyphs[0].end = glyphs[1].end;
    memcpy(output, glyphs, n * sizeof glyphs[0]);
    *count = host->mode == HOST_CHANGED_COUNT ? n - 1 : n;
    return host->mode == HOST_FAILURE ? -1 : 0;
}

static void seam(void)
{
    static const char text[] = "\xd7\x90\xd7\x91";
    rmgui_shaper_run_t run = {.text = text, .length = sizeof text - 1,
        .font = &rtl, .font_px = PX, .direction = RMGUI_SHAPER_RTL};
    rmgui_shaped_glyph_t output[8], scratch[8];
    unsigned char before[sizeof output];
    size_t count = 999;
    CHECK(rmgui_shaper_shape(NULL, &run, NULL, 0, NULL, 0, &count) == 0);
    CHECK(count == 2);
    CHECK(rmgui_shaper_shape(NULL, &run, output, 2, scratch, 2, &count) == 0);
    CHECK(count == 2 && output[0].cluster == 0 && output[1].cluster == 2);
    CHECK(output[0].end == 2 && output[1].end == 4);
    CHECK(output[0].advance_x == 12 && output[1].advance_x == 12);
    for (int which = 0; which < 3; ++which) {
        memset(output, 0xa5, sizeof output); memcpy(before, output, sizeof output);
        count = 999;
        CHECK(rmgui_shaper_shape(NULL, &run, output, which == 0 ? 1 : 2,
            which == 2 ? output : scratch, which == 1 ? 1 : 2, &count) == -1);
        CHECK(count == 999 && memcmp(output, before, sizeof output) == 0);
    }
    for (int mode = HOST_REVERSE; mode <= HOST_OVERLAP; ++mode) {
        host_t host = {.mode = (host_mode_t)mode};
        rmgui_shaper_t adapter = {host_shape, &host};
        memset(output, 0xa5, sizeof output); memcpy(before, output, sizeof output);
        count = 999;
        CHECK(rmgui_shaper_shape(&adapter, &run, output, 8, scratch, 8, &count) == -1);
        CHECK(count == 999 && memcmp(output, before, sizeof output) == 0);
    }
    host_t host = {.mode = HOST_OK};
    rmgui_shaper_t adapter = {host_shape, &host};
    CHECK(rmgui_shaper_shape(&adapter, &run, output, 8, scratch, 8, &count) == 0);
    CHECK(count == 2 && output[0].cluster < output[1].cluster);
    host.mode = HOST_GROUP;
    CHECK(rmgui_shaper_shape(&adapter, &run, output, 8, scratch, 8, &count) == 0);
    CHECK(count == 3 && output[0].cluster == output[1].cluster);
    CHECK(output[0].glyph == 1 && output[1].glyph == 2);
    number((uint32_t)count);

    memset(output, 0xa5, sizeof output); memcpy(before, output, sizeof output);
    count = 999;
    CHECK(rmgui_shaper_simple(NULL, &run, output, 1, &count) == -1);
    CHECK(count == 999 && memcmp(output, before, sizeof output) == 0);
}

static void legacy_widths(const rmgui_font_t *font, int digest)
{
    static const char *const strings[] = {
        "", "A", "AV", "AVA", "AV AV", "fi", "fifi", "A V A", "xAVx",
        "A\xe2\x80\x8d\xef\xb8\x8fV", "A\xf0\x9fV", "A\x80\x80V"
    };
    static const int sizes[] = {1, 7, 16, 20, 31, 64};
    for (size_t p = 0; p < sizeof sizes / sizeof sizes[0]; ++p) {
        for (size_t i = 0; i < sizeof strings / sizeof strings[0]; ++i) {
            const char *s = strings[i];
            size_t n = strlen(s), count = 999;
            rmgui_shaped_glyph_t glyphs[GLYPHS];
            rmgui_shaper_run_t run = {.text = s, .length = n, .font = font,
                .font_px = sizes[p], .direction = RMGUI_SHAPER_LTR};
            CHECK(rmgui_shaper_simple(NULL, &run, glyphs, GLYPHS, &count) == 0);
            int width = 0;
            for (size_t j = 0; j < count; ++j) {
                CHECK(glyphs[j].advance_x >= 0);
                CHECK(glyphs[j].cluster < glyphs[j].end && glyphs[j].end <= n);
                if (j) CHECK(glyphs[j - 1].end <= glyphs[j].cluster);
                width += glyphs[j].advance_x;
            }
            CHECK(width == rmgui_font_measure(font, s, n, sizes[p]));
            reset(); workspace.options.fallback = NULL;
            rmgui_text_shaped_t result;
            CHECK(rmgui_text_shape(font, s, n, sizes[p], 0,
                                  &workspace.options, &result) == 0);
            CHECK(result.width == width);
            if (digest) { number((uint32_t)width); record(&result); }
        }
    }
}

static void capacities(void)
{
    for (int which = 0; which < 6; ++which) {
        reset();
        if (which == 0) workspace.storage.capacity = 1;
        if (which == 1) workspace.storage.glyph_capacity = 1;
        if (which == 2) workspace.storage.line_capacity = 0;
        if (which == 3) workspace.storage.offsets = NULL;
        if (which == 4) workspace.storage.scratch = NULL;
        if (which == 5) workspace.options.storage = NULL;
        rmgui_text_shaped_t result;
        unsigned char before[sizeof result];
        memset(&result, 0xa5, sizeof result); memcpy(before, &result, sizeof result);
        CHECK(shape("AV", 0, &result) == -1);
        CHECK(memcmp(&result, before, sizeof result) == 0);
    }
    reset();
    workspace.storage.capacity = 2;
    workspace.storage.glyph_capacity = 2;
    workspace.storage.line_capacity = 1;
    rmgui_text_shaped_t result;
    CHECK(shape("AV", 0, &result) == 0);
    CHECK(result.glyph_count == 2 && result.line_count == 1 && result.width == 24);
    record(&result);
    reset(); workspace.storage.line_capacity = 1;
    unsigned char before[sizeof result];
    memset(&result, 0xa5, sizeof result); memcpy(before, &result, sizeof result);
    CHECK(shape("A\nB", 0, &result) == -1);
    CHECK(memcmp(&result, before, sizeof result) == 0);

    reset();
    host_t host = {.mode = HOST_NEGATIVE_X};
    rmgui_shaper_t adapter = {host_shape, &host};
    workspace.options.shaper = &adapter;
    CHECK(shape("AV", 0, &result) == -1);
    CHECK(memcmp(&result, before, sizeof result) == 0);
    host.mode = HOST_OVERFLOW;
    CHECK(shape("AV", 0, &result) == -1);
    CHECK(memcmp(&result, before, sizeof result) == 0);
    reset();
    CHECK(shape("\xe2\x98\x83", 0, &result) == -1); /* Neither face covers it. */
    CHECK(memcmp(&result, before, sizeof result) == 0);
}

static void fallback_runs(void)
{
    static const char text[] = "A\xd7\x90\xd7\x91V\xd8\xa7\xd8\xa8" "B";
    static const size_t expected[] = {0, 3, 1, 5, 8, 6, 10};
    reset();
    workspace.options.paragraph = RMGUI_BIDI_LTR;
    rmgui_text_shaped_t result;
    CHECK(shape(text, 0, &result) == 0);
    CHECK(result.glyph_count == 7 && result.width == 84 && result.line_count == 1);
    for (size_t i = 0; i < result.glyph_count; ++i) {
        const rmgui_text_glyph_t *g = &result.glyphs[i];
        CHECK(g->glyph.cluster == expected[i]);
        int is_rtl = g->glyph.cluster == 1 || g->glyph.cluster == 3 ||
                     g->glyph.cluster == 6 || g->glyph.cluster == 8;
        CHECK(g->font == (is_rtl ? &rtl : &latin));
        CHECK(g->glyph.glyph != 0 && g->level == (is_rtl ? 1 : 0));
        CHECK(g->x == (int)i * 12 && g->y == 0 && g->line == 0);
    }
    record(&result);
}

static void wrapped_bidi(void)
{
    static const char text[] = "\xd7\x90\xd7\x91 \xd7\x92\xd7\x93 \xd7\x94\xd7\x95";
    static const size_t expected[3][2] = {{2, 0}, {7, 5}, {12, 10}};
    reset();
    rmgui_text_shaped_t result;
    CHECK(shape(text, 24, &result) == 0);
    CHECK(result.line_count == 3 && result.glyph_count == 6);
    CHECK(result.width == 24 && result.height == 3 * (PX + 2));
    for (size_t i = 0; i < result.line_count; ++i) {
        const rmgui_text_shaped_line_t *line = &result.lines[i];
        CHECK(line->start == i * 5 && line->end == i * 5 + 4);
        CHECK(line->next == (i == 2 ? sizeof text - 1 : i * 5 + 5));
        CHECK(line->count == 2 && line->width == 24 && line->y == (int)i * (PX + 2));
        for (size_t j = 0; j < line->count; ++j) {
            const rmgui_text_glyph_t *g = &result.glyphs[line->first + j];
            CHECK(g->glyph.cluster == expected[i][j] && g->line == i);
            CHECK(g->level == 1 && g->x == (int)j * 12 && g->y == line->y);
        }
    }
    record(&result);
    size_t offset = 999; rmgui_text_affinity_t affinity = RMGUI_TEXT_AFFINITY_BEFORE;
    CHECK(rmgui_text_hit(&result, -100, PX + 2, &offset, &affinity) == 0);
    CHECK(offset == 9); /* Visual left of the second line is logical its end. */
    CHECK(rmgui_text_hit(&result, 1000, PX + 2, &offset, &affinity) == 0);
    CHECK(offset == 5);
    rmgui_rect_t rects[4]; size_t count = 999;
    CHECK(rmgui_text_selection(&result, 0, sizeof text - 1, rects, 4, &count) == 0);
    CHECK(count == 3);
    for (size_t i = 0; i < count; ++i)
        CHECK(rects[i].x == 0 && rects[i].w == 24 &&
              rects[i].y == (int)i * (PX + 2) && rects[i].h == PX + 2);
}

static void carets_and_selection(void)
{
    static const char mixed[] = "A \xd7\x90\xd7\x91 B";
    static const size_t order[] = {0, 1, 4, 2, 6, 7};
    reset();
    rmgui_text_shaped_t result;
    CHECK(shape(mixed, 0, &result) == 0);
    CHECK(result.glyph_count == 6 && result.width == 72);
    for (size_t i = 0; i < result.glyph_count; ++i)
        CHECK(result.glyphs[i].glyph.cluster == order[i]);
    int x = -999, y = -999;
    CHECK(rmgui_text_caret(&result, 2, RMGUI_TEXT_AFFINITY_BEFORE, &x, &y) == 0);
    CHECK(x == 24 && y == 0);
    CHECK(rmgui_text_caret(&result, 2, RMGUI_TEXT_AFFINITY_AFTER, &x, &y) == 0);
    CHECK(x == 48 && y == 0);
    size_t offset = 999;
    rmgui_text_affinity_t affinity = RMGUI_TEXT_AFFINITY_BEFORE;
    CHECK(rmgui_text_hit(&result, 47, 0, &offset, &affinity) == 0);
    CHECK(offset == 2 && affinity == RMGUI_TEXT_AFFINITY_AFTER);
    CHECK(rmgui_text_hit(&result, 7, 0, &offset, &affinity) == 0);
    CHECK(offset == 1);
    CHECK(rmgui_text_hit(&result, 6, 0, &offset, &affinity) == 0);
    CHECK(offset == 0); /* Tie chooses the earlier visual edge. */

    rmgui_rect_t rects[4]; size_t count = 999;
    CHECK(rmgui_text_selection(&result, 0, 4, NULL, 0, &count) == 0);
    CHECK(count == 2);
    memset(rects, 0xa5, sizeof rects);
    unsigned char before[sizeof rects]; memcpy(before, rects, sizeof rects);
    count = 999;
    CHECK(rmgui_text_selection(&result, 0, 4, rects, 1, &count) == -1);
    CHECK(count == 999 && memcmp(rects, before, sizeof rects) == 0);
    CHECK(rmgui_text_selection(&result, 0, 4, rects, 4, &count) == 0);
    CHECK(count == 2);
    CHECK(rects[0].x == 0 && rects[0].w == 24);
    CHECK(rects[1].x == 36 && rects[1].w == 12);
    for (size_t i = 0; i < count; ++i) {
        CHECK(rects[i].y == 0 && rects[i].h == PX + 2);
        number((uint32_t)rects[i].x); number((uint32_t)rects[i].w);
    }
    CHECK(rmgui_text_selection(&result, 2, 2, NULL, 0, &count) == 0 && count == 0);
    x = -999; y = -999;
    CHECK(rmgui_text_caret(&result, sizeof mixed, RMGUI_TEXT_AFFINITY_AFTER, &x, &y) == -1);
    CHECK(x == -999 && y == -999);
    offset = 999; affinity = RMGUI_TEXT_AFFINITY_BEFORE;
    CHECK(rmgui_text_move(&result, 0, RMGUI_TEXT_AFFINITY_AFTER, 0,
        RMGUI_TEXT_CARET_LOGICAL, &offset, &affinity) == -1);
    CHECK(offset == 999 && affinity == RMGUI_TEXT_AFFINITY_BEFORE);
    record(&result);

    reset();
    CHECK(shape("\xd7\x90\xd7\x91\xd7\x92", 0, &result) == 0);
    size_t logical, visual, automatic;
    rmgui_text_affinity_t la, va, aa;
    CHECK(rmgui_text_move(&result, 2, RMGUI_TEXT_AFFINITY_AFTER, 1,
        RMGUI_TEXT_CARET_LOGICAL, &logical, &la) == 0);
    CHECK(rmgui_text_move(&result, 2, RMGUI_TEXT_AFFINITY_AFTER, 1,
        RMGUI_TEXT_CARET_VISUAL, &visual, &va) == 0);
    CHECK(rmgui_text_move(&result, 2, RMGUI_TEXT_AFFINITY_AFTER, 1,
        RMGUI_TEXT_CARET_AUTO, &automatic, &aa) == 0);
    CHECK(logical == 4 && visual == 0);
    CHECK(automatic == visual && aa == va);
    CHECK(rmgui_text_caret(&result, logical, la, &x, &y) == 0 && x == 12);
    CHECK(rmgui_text_caret(&result, visual, va, &x, &y) == 0 && x == 36);
    CHECK(rmgui_text_move(&result, 0, RMGUI_TEXT_AFFINITY_AFTER, -1,
        RMGUI_TEXT_CARET_LOGICAL, &offset, &affinity) == 0 && offset == 0);
    CHECK(rmgui_text_move(&result, 6, RMGUI_TEXT_AFFINITY_BEFORE, 1,
        RMGUI_TEXT_CARET_LOGICAL, &offset, &affinity) == 0 && offset == 6);
    number((uint32_t)logical); number((uint32_t)visual);
}

static void ligatures(void)
{
    reset();
    host_t host = {.mode = HOST_LIGATURE, .script = UINT32_C(0x4c61746e), .language = "en"};
    rmgui_shaper_t adapter = {host_shape, &host};
    workspace.options.shaper = &adapter;
    workspace.options.script = host.script; workspace.options.language = host.language;
    rmgui_text_shaped_t result;
    CHECK(shape("fi A fi", 0, &result) == 0);
    CHECK(host.calls != 0 && result.glyph_count == 5 && result.width == 70);
    CHECK(result.glyphs[0].glyph.glyph == 6 && result.glyphs[0].glyph.codepoint == 0);
    CHECK(result.glyphs[0].glyph.cluster == 0 && result.glyphs[0].glyph.end == 2);
    CHECK(result.glyphs[4].glyph.cluster == 5 && result.glyphs[4].glyph.end == 7);
    CHECK(result.glyphs[0].glyph.offset_x == 2 && result.glyphs[0].glyph.offset_y == 1);
    int x, y;
    CHECK(rmgui_text_caret(&result, 1, RMGUI_TEXT_AFFINITY_AFTER, &x, &y) == 0);
    CHECK(x == 0 && y == 0);
    CHECK(rmgui_text_caret(&result, 1, RMGUI_TEXT_AFFINITY_BEFORE, &x, &y) == 0);
    CHECK(x == 17 && y == 0);
    size_t offset; rmgui_text_affinity_t affinity;
    CHECK(rmgui_text_move(&result, 0, RMGUI_TEXT_AFFINITY_AFTER, 1,
        RMGUI_TEXT_CARET_LOGICAL, &offset, &affinity) == 0 && offset == 2);
    CHECK(rmgui_text_move(&result, 2, RMGUI_TEXT_AFFINITY_BEFORE, -1,
        RMGUI_TEXT_CARET_LOGICAL, &offset, &affinity) == 0 && offset == 0);
    CHECK(rmgui_text_hit(&result, 4, 0, &offset, &affinity) == 0 && offset == 0);
    CHECK(rmgui_text_hit(&result, 13, 0, &offset, &affinity) == 0 && offset == 2);
    rmgui_rect_t rects[2]; size_t count;
    CHECK(rmgui_text_selection(&result, 1, 2, rects, 2, &count) == 0 && count == 1);
    CHECK(rects[0].x == 0 && rects[0].w == 17 && rects[0].h == PX + 2);
    CHECK(rmgui_text_selection(&result, 5, 6, rects, 2, &count) == 0 && count == 1);
    CHECK(rects[0].x == 53 && rects[0].w == 17);
    record(&result);

    CHECK(shape("fi fi", 17, &result) == 0);
    CHECK(result.line_count == 2 && result.glyph_count == 2 && result.width == 17);
    CHECK(result.lines[0].start == 0 && result.lines[0].end == 2 && result.lines[0].next == 3);
    CHECK(result.lines[1].start == 3 && result.lines[1].end == 5 && result.lines[1].next == 5);
    CHECK(result.glyphs[0].glyph.cluster == 0 && result.glyphs[1].glyph.cluster == 3);
    record(&result);

    reset(); host.mode = HOST_GROUP; host.script = 0; host.language = NULL;
    workspace.options.shaper = &adapter;
    CHECK(shape("\xd7\x90\xd7\x91", 0, &result) == 0);
    CHECK(result.glyph_count == 3 && result.width == 24);
    CHECK(result.glyphs[0].glyph.cluster == 2);
    CHECK(result.glyphs[1].glyph.cluster == 0 && result.glyphs[2].glyph.cluster == 0);
    CHECK(result.glyphs[1].glyph.glyph == 1 && result.glyphs[2].glyph.glyph == 2);
    CHECK(result.glyphs[1].x == 12 && result.glyphs[2].x == 19);
    record(&result);
}

static void paragraphs_and_empty(void)
{
    reset();
    rmgui_text_shaped_t result;
    CHECK(shape("", 0, &result) == 0);
    CHECK(result.glyph_count == 0 && result.width == 0);
    int x = -1, y = -1;
    CHECK(rmgui_text_caret(&result, 0, RMGUI_TEXT_AFFINITY_AFTER, &x, &y) == 0);
    CHECK(x == 0 && y == 0);
    size_t offset = 999, count = 999;
    rmgui_text_affinity_t affinity = RMGUI_TEXT_AFFINITY_BEFORE;
    CHECK(rmgui_text_hit(&result, 100, 100, &offset, &affinity) == 0 && offset == 0);
    CHECK(rmgui_text_move(&result, 0, RMGUI_TEXT_AFFINITY_AFTER, 1,
        RMGUI_TEXT_CARET_VISUAL, &offset, &affinity) == 0 && offset == 0);
    CHECK(rmgui_text_selection(&result, 0, 0, NULL, 0, &count) == 0 && count == 0);
    record(&result);

    CHECK(shape("A\n\xd7\x90\xd7\x91\nB", 0, &result) == 0);
    CHECK(result.line_count == 3 && result.glyph_count == 4);
    CHECK(result.width == 24 && result.height == 3 * (PX + 2));
    CHECK(result.lines[0].start == 0 && result.lines[0].end == 1 && result.lines[0].next == 2);
    CHECK(result.lines[1].start == 2 && result.lines[1].end == 6 && result.lines[1].next == 7);
    CHECK(result.lines[2].start == 7 && result.lines[2].end == 8 && result.lines[2].next == 8);
    CHECK(result.glyphs[0].glyph.cluster == 0 && result.glyphs[0].level == 0);
    CHECK(result.glyphs[1].glyph.cluster == 4 && result.glyphs[1].level == 1);
    CHECK(result.glyphs[2].glyph.cluster == 2 && result.glyphs[2].level == 1);
    CHECK(result.glyphs[3].glyph.cluster == 7 && result.glyphs[3].level == 0);
    CHECK(rmgui_text_move(&result, 1, RMGUI_TEXT_AFFINITY_BEFORE, 1,
        RMGUI_TEXT_CARET_LOGICAL, &offset, &affinity) == 0 && offset == 2);
    CHECK(rmgui_text_move(&result, 2, RMGUI_TEXT_AFFINITY_AFTER, -1,
        RMGUI_TEXT_CARET_LOGICAL, &offset, &affinity) == 0 && offset == 1);
    record(&result);
    CHECK(shape("A\xe2\x80\xa9\xd7\x90\r\nB", 0, &result) == 0);
    CHECK(result.line_count == 3 && result.glyph_count == 3);
    CHECK(result.lines[0].end == 1 && result.lines[0].next == 4);
    CHECK(result.lines[1].start == 4 && result.lines[1].end == 6 && result.lines[1].next == 8);
    CHECK(result.lines[2].start == 8 && result.lines[2].end == 9);
    record(&result);

    CHECK(shape("A\n", 0, &result) == 0 && result.line_count == 2);
    CHECK(rmgui_text_move(&result, 1, RMGUI_TEXT_AFFINITY_BEFORE, 1,
        RMGUI_TEXT_CARET_VISUAL, &offset, &affinity) == 0);
    CHECK(offset == 2 && affinity == RMGUI_TEXT_AFFINITY_AFTER);
    CHECK(rmgui_text_caret(&result, offset, affinity, &x, &y) == 0);
    CHECK(x == 0 && y == PX + 2);
    CHECK(rmgui_text_move(&result, offset, affinity, -1,
        RMGUI_TEXT_CARET_VISUAL, &offset, &affinity) == 0);
    CHECK(offset == 1 && affinity == RMGUI_TEXT_AFFINITY_BEFORE);
    record(&result);

    CHECK(shape("A\n\nB", 0, &result) == 0 && result.line_count == 3);
    CHECK(rmgui_text_move(&result, 1, RMGUI_TEXT_AFFINITY_BEFORE, 1,
        RMGUI_TEXT_CARET_VISUAL, &offset, &affinity) == 0);
    CHECK(offset == 2 && affinity == RMGUI_TEXT_AFFINITY_AFTER);
    CHECK(rmgui_text_caret(&result, offset, affinity, &x, &y) == 0);
    CHECK(x == 0 && y == PX + 2);
    CHECK(rmgui_text_move(&result, offset, affinity, 1,
        RMGUI_TEXT_CARET_VISUAL, &offset, &affinity) == 0);
    CHECK(offset == 3 && affinity == RMGUI_TEXT_AFFINITY_AFTER);
    CHECK(rmgui_text_caret(&result, offset, affinity, &x, &y) == 0);
    CHECK(x == 0 && y == 2 * (PX + 2));
    CHECK(rmgui_text_move(&result, offset, affinity, -1,
        RMGUI_TEXT_CARET_VISUAL, &offset, &affinity) == 0);
    CHECK(offset == 2 && affinity == RMGUI_TEXT_AFFINITY_AFTER);
    CHECK(rmgui_text_hit(&result, 100, PX + 2, &offset, &affinity) == 0);
    CHECK(offset == 2 && affinity == RMGUI_TEXT_AFFINITY_AFTER);
    record(&result);
}

static void rendering(void)
{
    enum { W = 96, H = 48, BYTES = W * H * 4 };
    static unsigned char direct[BYTES], replay[BYTES], expected[BYTES], initial[BYTES];
    static unsigned char payload[16384];
    static rmgui_draw_command_t commands[32];
    static rmgui_draw_resource_t resources[16];
    const rmgui_rect_t clip = {7, 6, 84, 28};
    const rmgui_color_t color = {213, 97, 161, 179};
    const int origin_x = 4, origin_y = 5;
    rmgui_fb_t a = {W, H, direct}, b = {W, H, replay}, e = {W, H, expected};
    for (size_t i = 0; i < BYTES; ++i)
        initial[i] = (unsigned char)(i * 31u + i / 7u);
    memcpy(direct, initial, BYTES); memcpy(replay, initial, BYTES);
    memcpy(expected, initial, BYTES);
    reset();
    host_t host = {.mode = HOST_LIGATURE};
    rmgui_shaper_t adapter = {host_shape, &host};
    workspace.options.shaper = &adapter;
    rmgui_text_shaped_t result;
    CHECK(shape("fi A \xd7\x90\xd7\x91", 0, &result) == 0);
    CHECK(result.glyph_count == 6 && result.width == 77);
    rmgui_target_t cpu = rmgui_target_cpu(&a);
    CHECK(rmgui_text_shape_prepare_to(&result, &cpu) == 0);
    rmgui_text_shape_draw_to(&result, &cpu, clip, origin_x, origin_y, color);

    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 32,
        .resources = resources, .resource_capacity = 16,
        .payload = payload, .payload_capacity = sizeof payload};
    rmgui_target_t target = rmgui_target_record(&stream, W, H);
    CHECK(rmgui_text_shape_prepare_to(&result, &target) == 0);
    rmgui_text_shape_draw_to(&result, &target, clip, origin_x, origin_y, color);
    CHECK(stream.command_count != 0 && stream.resource_count != 0);
    CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    CHECK(rmgui_target_submit(&stream, &b, NULL, 0) == RMGUI_TARGET_OK);
    CHECK(memcmp(direct, replay, BYTES) == 0);
    CHECK(memcmp(direct, initial, BYTES) != 0);

    /* Independent legacy draws of the selected real glyphs catch equal-but-
     * wrong CPU/record implementations (codepoint instead of glyph ID,
     * missing host offsets, wrong fallback face, or logical paint order). */
    rmgui_font_draw(&latin, &e, clip, origin_x + 2, origin_y + 1,
                    "X", 1, PX, color);
    rmgui_font_draw(&latin, &e, clip, origin_x + 17, origin_y, " ", 1, PX, color);
    rmgui_font_draw(&latin, &e, clip, origin_x + 29, origin_y, "A", 1, PX, color);
    rmgui_font_draw(&latin, &e, clip, origin_x + 41, origin_y, " ", 1, PX, color);
    rmgui_font_draw(&rtl, &e, clip, origin_x + 53, origin_y, "\xe2\x86\x91", 3, PX, color);
    rmgui_font_draw(&rtl, &e, clip, origin_x + 65, origin_y, "\xe2\x86\x90", 3, PX, color);
    CHECK(memcmp(direct, expected, BYTES) == 0);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x)
        if (x < clip.x || x >= clip.x + clip.w || y < clip.y || y >= clip.y + clip.h)
            CHECK(memcmp(direct + (y * W + x) * 4, initial + (y * W + x) * 4, 4) == 0);
    for (size_t i = 0; i < BYTES; ++i)
        hash = (hash ^ direct[i]) * UINT32_C(16777619);
    rmgui_text_glyph_t invalid_glyphs[2] = {result.glyphs[0], result.glyphs[1]};
    rmgui_text_shaped_t invalid = result;
    invalid.glyphs = invalid_glyphs; invalid.glyph_count = 2;
    invalid_glyphs[1].glyph.glyph = UINT32_MAX;
    memcpy(expected, initial, BYTES);
    rmgui_target_t invalid_cpu = rmgui_target_cpu(&e);
    rmgui_text_shape_draw_to(&invalid, &invalid_cpu, clip, origin_x, origin_y, color);
    CHECK(memcmp(expected, initial, BYTES) == 0);
    invalid_glyphs[1] = result.glyphs[1];
    invalid_glyphs[1].x = INT_MAX;
    rmgui_text_shape_draw_to(&invalid, &invalid_cpu, clip, origin_x, origin_y, color);
    CHECK(memcmp(expected, initial, BYTES) == 0);
}

static size_t encode(uint32_t cp, char *out)
{
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) {
        out[0] = (char)(0xc0 | cp >> 6);
        out[1] = (char)(0x80 | (cp & 63)); return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xe0 | cp >> 12);
        out[1] = (char)(0x80 | ((cp >> 6) & 63));
        out[2] = (char)(0x80 | (cp & 63)); return 3;
    }
    out[0] = (char)(0xf0 | cp >> 18);
    out[1] = (char)(0x80 | ((cp >> 12) & 63));
    out[2] = (char)(0x80 | ((cp >> 6) & 63));
    out[3] = (char)(0x80 | (cp & 63)); return 4;
}

static void selectors(void)
{
    for (unsigned i = 0; i < 256; ++i) {
        uint32_t cp = i < 16 ? 0xfe00u + i : 0xe0100u + i - 16;
        char text[7] = {'A'};
        size_t n = encode(cp, text + 1);
        text[n + 1] = 'V'; text[n + 2] = 0;
        rmgui_shaper_run_t run = {.text = text, .length = n + 2,
            .font = &latin, .font_px = PX, .direction = RMGUI_SHAPER_LTR};
        rmgui_shaped_glyph_t glyphs[3];
        size_t count = 999;
        CHECK(rmgui_shaper_simple(NULL, &run, glyphs, 3, &count) == 0);
        CHECK(count == 3 && glyphs[1].codepoint == cp);
        CHECK(glyphs[1].glyph == 0 && glyphs[1].advance_x == 0);
        CHECK(glyphs[1].cluster == 1 && glyphs[1].end == n + 1);
        CHECK(glyphs[0].advance_x + glyphs[2].advance_x == 24);
        CHECK(rmgui_font_covers(&latin, cp, PX));
        for (int with_fallback = 0; with_fallback < 2; ++with_fallback) {
            reset();
            if (!with_fallback) workspace.options.fallback = NULL;
            rmgui_text_shaped_t result;
            CHECK(shape(text, 0, &result) == 0);
            CHECK(result.width == 24 && result.glyph_count == 3);
            CHECK(result.glyphs[1].glyph.codepoint == cp);
            CHECK(result.glyphs[1].glyph.glyph == 0 &&
                  result.glyphs[1].glyph.advance_x == 0);
            CHECK(result.glyphs[1].font == &latin);
            number(cp); number((uint32_t)result.width);
        }
    }
}

static const rmgui_fb_t *mirror_image(void *user, uint32_t cp, int font_px)
{
    static unsigned char pixels[16] = {
        241, 33, 81, 255, 241, 33, 81, 255,
        241, 33, 81, 255, 241, 33, 81, 255
    };
    static const rmgui_fb_t image = {2, 2, pixels};
    return cp == *(const uint32_t *)user && font_px == PX ? &image : NULL;
}

static void mirrored_fallback(void)
{
    const uint32_t less_equal = 0x2264, greater_equal = 0x2265;
    rmgui_font_set_images(&latin, mirror_image, (void *)&less_equal);
    rmgui_font_set_images(&rtl, mirror_image, (void *)&greater_equal);
    CHECK(rmgui_font_covers(&latin, less_equal, PX));
    CHECK(!rmgui_font_covers(&latin, greater_equal, PX));
    CHECK(!rmgui_font_covers(&rtl, less_equal, PX));
    CHECK(rmgui_font_covers(&rtl, greater_equal, PX));
    for (int direction = 0; direction < 2; ++direction) {
        reset();
        workspace.options.paragraph = direction ? RMGUI_BIDI_RTL : RMGUI_BIDI_LTR;
        rmgui_text_shaped_t result;
        CHECK(shape("\xe2\x89\xa4", 0, &result) == 0);
        CHECK(result.glyph_count == 1);
        CHECK(result.glyphs[0].font == (direction ? &rtl : &latin));
        CHECK(result.glyphs[0].glyph.codepoint == (direction ? greater_equal : less_equal));
        CHECK(result.glyphs[0].level == direction);
        static unsigned char pixels[16 * 24 * 4];
        memset(pixels, 0, sizeof pixels);
        rmgui_fb_t fb = {16, 24, pixels};
        rmgui_target_t target = rmgui_target_cpu(&fb);
        CHECK(rmgui_text_shape_prepare_to(&result, &target) == 0);
        rmgui_text_shape_draw_to(&result, &target, (rmgui_rect_t){0, 0, 16, 24},
            0, 0, (rmgui_color_t){255, 255, 255, 255});
        size_t center = (10 * 16 + 6) * 4;
        CHECK(pixels[center] == 241 && pixels[center + 1] == 33 &&
            pixels[center + 2] == 81 && pixels[center + 3] == 255);
        record(&result);
    }
    reset(); workspace.options.paragraph = RMGUI_BIDI_RTL;
    rmgui_text_shaped_t result;
    CHECK(shape("\xe2\x89\xa5", 0, &result) == 0);
    CHECK(result.glyph_count == 1 && result.glyphs[0].font == &latin);
    CHECK(result.glyphs[0].glyph.codepoint == less_equal);
    record(&result);
    rmgui_font_set_images(&latin, NULL, NULL);
    rmgui_font_set_images(&rtl, NULL, NULL);
}

static void preparation_retention(void)
{
    enum { COUNT = 1600, W = 12, H = 24 };
    static rmgui_font_t font;
    static unsigned char bytes[100000], text[COUNT * 3];
    static uint32_t cps[COUNT];
    static rmgui_text_glyph_t glyphs[COUNT];
    static rmgui_draw_resource_t resources[COUNT];
    static rmgui_draw_command_t commands[COUNT];
    static unsigned char payload[COUNT * 256], pixels[W * H * 4];
    for (unsigned i = 0; i < COUNT; ++i) cps[i] = 0x4000u + i;
    size_t size = make_face(bytes, sizeof bytes, cps, COUNT);
    CHECK(rmgui_font_init(&font, bytes, size) == 0);
    for (unsigned i = 0; i < COUNT; ++i) {
        CHECK(encode(cps[i], (char *)text + i * 3) == 3);
        glyphs[i] = (rmgui_text_glyph_t){
            .glyph = {.glyph = i + 1, .codepoint = cps[i],
                .cluster = i * 3, .end = i * 3 + 3, .advance_x = 12},
            .font = &font, .x = (int)i * 12
        };
    }
    const rmgui_text_shaped_line_t line = {
        .end = sizeof text, .next = sizeof text, .count = COUNT, .width = COUNT * 12
    };
    const rmgui_text_shaped_t result = {
        .text = (const char *)text, .length = sizeof text,
        .glyphs = glyphs, .glyph_count = COUNT, .lines = &line, .line_count = 1,
        .width = COUNT * 12, .height = PX + 2, .font_px = PX
    };
    rmgui_fb_t fb = {W, H, pixels};
    rmgui_target_t cpu = rmgui_target_cpu(&fb);
    /* One font cannot keep all these distinct glyphs resident simultaneously.
     * Returning success after evicting its own earlier requests is incorrect. */
    CHECK(rmgui_text_shape_prepare_to(&result, &cpu) == -1);
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = COUNT,
        .resources = resources, .resource_capacity = COUNT,
        .payload = payload, .payload_capacity = sizeof payload};
    rmgui_target_t target = rmgui_target_record(&stream, W, H);
    CHECK(rmgui_text_shape_prepare_to(&result, &target) == 0);
    CHECK(stream.resource_count == COUNT);
    for (size_t i = 0; i < stream.resource_count; ++i) {
        CHECK(resources[i].kind == RMGUI_RESOURCE_GLYPH);
        CHECK(resources[i].glyph == (int)i + 1 && resources[i].bytes != 0);
    }
    /* Evict again after snapshotting: RECORD must retain the first glyph. */
    CHECK(rmgui_text_shape_prepare_to(&result, &cpu) == -1);
    rmgui_text_shape_draw_to(&result, &target, (rmgui_rect_t){0, 0, W, H},
                             0, 0, (rmgui_color_t){255, 255, 255, 255});
    CHECK(stream.command_count != 0);
    CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    CHECK(rmgui_target_submit(&stream, &fb, NULL, 0) == RMGUI_TARGET_OK);
    int ink = 0;
    for (size_t i = 0; i < sizeof pixels; ++i) ink |= pixels[i];
    CHECK(ink != 0);
    number((uint32_t)stream.resource_count);
    for (size_t i = 0; i < sizeof pixels; ++i)
        hash = (hash ^ pixels[i]) * UINT32_C(16777619);
    rmgui_font_fini(&font);
}

static void repository_font(const char *path)
{
    FILE *file = fopen(path, "rb");
    CHECK(file != NULL);
    if (!file) return;
    CHECK(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0);
    rewind(file);
    if (length <= 0) { fclose(file); return; }
    unsigned char *bytes = malloc((size_t)length);
    CHECK(bytes != NULL);
    if (!bytes) { fclose(file); return; }
    size_t got = fread(bytes, 1, (size_t)length, file);
    fclose(file);
    CHECK(got == (size_t)length);
    if (got != (size_t)length) { free(bytes); return; }
    rmgui_font_t font = {0};
    CHECK(rmgui_font_init(&font, bytes, (size_t)length) == 0);
    /* A width-only implementation which drops kerning cannot pass this. */
    CHECK(rmgui_font_measure(&font, "AV", 2, 64) <
          rmgui_font_measure(&font, "A", 1, 64) + rmgui_font_measure(&font, "V", 1, 64));
    legacy_widths(&font, 0);
    rmgui_font_fini(&font);
    free(bytes);
}

int main(int argc, char **argv)
{
    int digest = argc > 1 && strcmp(argv[1], "--digest") == 0;
    size_t size = make_face(latin_bytes, sizeof latin_bytes, latin_cps,
                            sizeof latin_cps / sizeof latin_cps[0]);
    CHECK(rmgui_font_init(&latin, latin_bytes, size) == 0);
    size = make_face(rtl_bytes, sizeof rtl_bytes, rtl_cps, sizeof rtl_cps / sizeof rtl_cps[0]);
    CHECK(rmgui_font_init(&rtl, rtl_bytes, size) == 0);
    CHECK(rmgui_font_covers(&latin, 'A', PX));
    CHECK(!rmgui_font_covers(&latin, 0x5d0, PX));
    CHECK(rmgui_font_covers(&rtl, 0x5d0, PX));
    CHECK(!rmgui_font_covers(&rtl, 'A', PX));
    seam(); legacy_widths(&latin, 1); capacities(); fallback_runs();
    wrapped_bidi(); carets_and_selection(); ligatures();
    paragraphs_and_empty();
    rendering();
    selectors(); mirrored_fallback(); preparation_retention();
    if (!digest) {
        CHECK(argc == 2);
        if (argc == 2) repository_font(argv[1]);
    }
    rmgui_font_fini(&latin); rmgui_font_fini(&rtl);
    if (failures) return 1;
    if (digest) printf("shaping %08x\n", (unsigned)hash);
    else puts("shaping: seam, legacy advances, fallback, bidi wrap, caret, selection, ligatures and rendering PASS");
    return 0;
}
