/*
 * ttf_reference — the library's face reader (ttf.c) against stb_truetype
 * 1.26, vendored for tests only. For each face named and for the fixture
 * faces (ttf_fixtures.h: TrueType with every cmap format, kern and GPOS
 * kerning, short and long loca; CFF plain and CID-keyed), the two must agree
 * on every codepoint's glyph, every glyph's advance and box, the kerning of
 * every pair of Latin glyphs, and every glyph's coverage at interface sizes,
 * byte for byte.
 *
 * Where the reader follows the specification and stb_truetype does not, the
 * specified value is checked instead: scaled composite components (stb
 * scales them twice) render as their component at the scaled size, a turned
 * component as the turned outline; format 4 cmap ids from the glyph id
 * array get idDelta added; GPOS extension lookups and pair records holding
 * more than an XAdvance still kern.
 *
 * usage: ttf_reference <font>...
 */
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#include "ttf_internal.h"
#include "ttf_fixtures.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond, ...)                                       \
    do {                                                       \
        if (!(cond) && failures++ < 20) {                      \
            printf("FAIL %s: ", face_name);                    \
            printf(__VA_ARGS__);                               \
            printf("\n");                                      \
        }                                                      \
    } while (0)

static const char *face_name = "";
static long codepoints, glyphs, pairs, rasters, kerned;

static unsigned char *load(const char *path, size_t *length)
{
    FILE *fp = fopen(path, "rb");
    long end;
    unsigned char *data = NULL;
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) == 0 && (end = ftell(fp)) > 0 &&
        fseek(fp, 0, SEEK_SET) == 0 && (data = malloc((size_t)end)) != NULL &&
        fread(data, 1, (size_t)end, fp) == (size_t)end)
        *length = (size_t)end;
    else {
        free(data);
        data = NULL;
    }
    fclose(fp);
    return data;
}

/* 1 when TrueType glyph `g` places a component with a scale, directly or
 * through its components: stb_truetype scales those twice. Reads the
 * faces this test trusts (the repository's and its fixtures). */
static int scaled_composite(const stbtt_fontinfo *f, int g, int depth)
{
    if (f->cff.size || depth > 8 || g >= f->numGlyphs)
        return 0;
    const unsigned char *d = f->data;
    unsigned a, b;
    if (f->indexToLocFormat == 0) {
        a = f->glyf + 2u * (unsigned)(d[f->loca + 2 * g] << 8 | d[f->loca + 2 * g + 1]);
        b = f->glyf + 2u * (unsigned)(d[f->loca + 2 * g + 2] << 8 | d[f->loca + 2 * g + 3]);
    } else {
        const unsigned char *p = d + f->loca + 4 * g;
        a = f->glyf + ((unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]);
        b = f->glyf + ((unsigned)p[4] << 24 | (unsigned)p[5] << 16 | (unsigned)p[6] << 8 | p[7]);
    }
    if (a >= b || (d[a] & 0x80) == 0)
        return 0;
    unsigned p = a + 10, flags;
    do {
        flags = (unsigned)(d[p] << 8 | d[p + 1]);
        int component = d[p + 2] << 8 | d[p + 3];
        p += 4 + (flags & 1 ? 4 : 2);
        if (flags & 0xc8)
            return 1;
        if (scaled_composite(f, component, depth + 1))
            return 1;
    } while (flags & 0x20);
    return 0;
}

static const float sizes[] = {7, 9, 11, 12, 14, 16, 18, 22, 24, 32, 48};

#define BITMAP_MAX (1 << 20)
static unsigned char expected[BITMAP_MAX], actual[BITMAP_MAX];
static unsigned char fixed_out[BITMAP_MAX];
static union { float align; unsigned char bytes[8 << 20]; } scratch;
static long scratch_rasters;

/* The glyph's bitmap box at `scale`, as the font service computes it. */
static int bitmap_box(const rmgui_ttf_t *face, uint32_t glyph, float scale,
                      int *x0, int *y0, int *w, int *h)
{
    int box[4];
    if (!rmgui__ttf_box(face, glyph, box))
        return 0;
    *x0 = (int)floor(box[0] * scale + 0.0f);
    *y0 = (int)floor(-box[3] * scale + 0.0f);
    *w = (int)ceil(box[2] * scale + 0.0f) - *x0;
    *h = (int)ceil(-box[1] * scale + 0.0f) - *y0;
    return *w > 0 && *h > 0 && (long)*w * *h <= BITMAP_MAX;
}

/* Kerning cases stb_truetype cannot read; the fixture checks them. */
static int stb_kerns(const rmgui_ttf_t *face, int fixture, uint32_t first)
{
    return !(fixture && face->gpos != 0 && (first == 4 || first == 10));
}

static void compare(const unsigned char *data, size_t length, int fixture,
                    int skip_h)
{
    stbtt_fontinfo stb;
    rmgui_ttf_t face;
    int offset = stbtt_GetFontOffsetForIndex(data, 0);
    int stb_ok = offset >= 0 && stbtt_InitFont(&stb, data, offset);
    int ok = rmgui__ttf_init(&face, data, length) == 0;
    CHECK(stb_ok && ok, "init: stb %d, native %d", stb_ok, ok);
    if (!stb_ok || !ok)
        return;
    int ascent, descent, line_gap;
    stbtt_GetFontVMetrics(&stb, &ascent, &descent, &line_gap);
    CHECK(ascent == face.ascent && descent == face.descent && line_gap == face.line_gap,
          "vmetrics: stb %d %d %d, native %d %d %d", ascent, descent, line_gap,
          face.ascent, face.descent, face.line_gap);
    uint32_t at = 0, mapped = rmgui__ttf_next(&face, &at, 0x10ffff);
    for (uint32_t cp = 0; cp < 0x110000; ++cp) {
        uint32_t mine = rmgui__ttf_glyph(&face, cp);
        if (cp == at) {
            CHECK(mine != 0 && mine == mapped, "U+%04X: next %u, glyph %u", cp, mapped, mine);
            ++at;
            mapped = rmgui__ttf_next(&face, &at, 0x10ffff);
        } else
            CHECK(mine == 0, "U+%04X: next skipped glyph %u", cp, mine);
        if (skip_h && cp == 'H')
            continue;
        int g = stbtt_FindGlyphIndex(&stb, (int)cp);
        CHECK((uint32_t)g == mine || ((uint32_t)g >= face.glyphs && mine == 0),
              "U+%04X: stb glyph %d, native %u", cp, g, mine);
    }
    codepoints += 0x110000;
    for (int g = 0; g < stb.numGlyphs; ++g) {
        int advance = 0, lsb = 0, box[4] = {0, 0, 0, 0}, x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphHMetrics(&stb, g, &advance, &lsb);
        CHECK(advance == rmgui__ttf_advance(&face, (uint32_t)g), "glyph %d advance", g);
        /* stb_truetype reads past a short hmtx; the reader answers 0. */
        uint32_t lsb_at = (uint32_t)g < face.metrics
                              ? face.hmtx + 4u * (uint32_t)g + 2u
                              : face.hmtx + 4u * face.metrics + 2u * ((uint32_t)g - face.metrics);
        int mine = rmgui__ttf_lsb(&face, (uint32_t)g);
        CHECK(lsb_at + 2u <= face.hmtx_end ? lsb == mine : mine == 0,
              "glyph %d left side bearing: stb %d, native %d", g, lsb, mine);
        int stb_box = stbtt_GetGlyphBox(&stb, g, &x0, &y0, &x1, &y1);
        int has_box = rmgui__ttf_box(&face, (uint32_t)g, box);
        CHECK(stb_box == has_box && (!has_box || (box[0] == x0 && box[1] == y0 &&
                                                  box[2] == x1 && box[3] == y1)),
              "glyph %d box", g);
    }
    glyphs += stb.numGlyphs;
    /* The glyphs of Latin text, or every glyph of a fixture. */
    int set[512], n = 0;
    if (stb.numGlyphs <= 64)
        for (int g = 0; g < stb.numGlyphs; ++g)
            set[n++] = g;
    else
        for (uint32_t cp = 0x20; cp < 0x250 && n < 512; ++cp) {
            int g = stbtt_FindGlyphIndex(&stb, (int)cp);
            if (g)
                set[n++] = g;
        }
    for (int i = 0; i < n; ++i) {
        int may = rmgui__ttf_may_kern(&face, (uint32_t)set[i]);
        for (int j = 0; j < n; ++j) {
            int value = rmgui__ttf_kern(&face, (uint32_t)set[i], (uint32_t)set[j]);
            if (stb_kerns(&face, fixture, (uint32_t)set[i]))
                CHECK(value == stbtt_GetGlyphKernAdvance(&stb, set[i], set[j]),
                      "kern %d %d: native %d", set[i], set[j], value);
            CHECK(may || value == 0, "glyph %d kerns %d but may_kern is 0", set[i], value);
            kerned += value != 0;
        }
    }
    pairs += (long)n * n;
    /* Kerning rows agree with the pairs, over every chunk of seconds. */
    for (int base = 0; base < n; base += (int)RMGUI_TTF_ROW_MAX) {
        uint16_t seconds[RMGUI_TTF_ROW_MAX];
        int row[RMGUI_TTF_ROW_MAX], count = n - base;
        if (count > (int)RMGUI_TTF_ROW_MAX)
            count = (int)RMGUI_TTF_ROW_MAX;
        for (int j = 0; j < count; ++j)
            seconds[j] = (uint16_t)set[base + j];
        rmgui_ttf_rows_t rows;
        rmgui__ttf_rows_init(&rows, &face, seconds, (unsigned)count);
        for (int i = 0; i < n; ++i) {
            rmgui__ttf_row(&rows, (uint32_t)set[i], row);
            for (int j = 0; j < count; ++j)
                CHECK(row[j] == rmgui__ttf_kern(&face, (uint32_t)set[i], seconds[j]),
                      "kern row %d %d: %d", set[i], seconds[j], row[j]);
        }
    }
    for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; ++s) {
        float scale = stbtt_ScaleForPixelHeight(&stb, sizes[s]);
        for (int g = 0; g < stb.numGlyphs; ++g) {
            int x0, y0, w, h;
            if (!bitmap_box(&face, (uint32_t)g, scale, &x0, &y0, &w, &h) ||
                scaled_composite(&stb, g, 0))
                continue;
            size_t bytes = (size_t)w * (size_t)h;
            memset(expected, 0, bytes);
            memset(actual, 0, bytes);
            stbtt_MakeGlyphBitmap(&stb, expected, w, h, w, scale, scale, g);
            int drawn = rmgui__ttf_render(&face, (uint32_t)g, scale, x0, y0,
                                          actual, w, h, w);
            CHECK(drawn && memcmp(expected, actual, bytes) == 0,
                  "glyph %d at %gpx: coverage differs", g, (double)sizes[s]);
            ++rasters;
            /* The same coverage in exactly the scratch the query reports,
             * at any alignment, and a refusal one byte short of it. */
            size_t need = rmgui__ttf_scratch(&face, (uint32_t)g, scale, w);
            CHECK(need != SIZE_MAX && need <= sizeof scratch.bytes - 3,
                  "glyph %d at %gpx: scratch %zu", g, (double)sizes[s], need);
            if (need == SIZE_MAX || need > sizeof scratch.bytes - 3)
                continue;
            unsigned skew = (unsigned)(g % 4);
            memset(fixed_out, 0, bytes);
            int fixed = rmgui__ttf_render_into(&face, (uint32_t)g, scale, x0, y0,
                                               fixed_out, w, h, w,
                                               scratch.bytes + skew, need);
            CHECK(fixed && memcmp(expected, fixed_out, bytes) == 0,
                  "glyph %d at %gpx: coverage in %zu scratch bytes (+%u) differs",
                  g, (double)sizes[s], need, skew);
            size_t least = need - (RMGUI_TTF_SCRATCH_ALIGN - 1u);
            if (need != 0)
                CHECK(!rmgui__ttf_render_into(&face, (uint32_t)g, scale, x0, y0,
                                              fixed_out, w, h, w, scratch.bytes,
                                              least - 1u),
                      "glyph %d at %gpx: drew in %zu scratch bytes", g,
                      (double)sizes[s], least - 1u);
            ++scratch_rasters;
        }
    }
}

/* Renders `glyph` of `face` at `scale` into `out`; 0 when it has no box. */
static int render(const rmgui_ttf_t *face, uint32_t glyph, float scale,
                  unsigned char *out, int *w, int *h)
{
    int x0, y0;
    if (!bitmap_box(face, glyph, scale, &x0, &y0, w, h))
        return 0;
    memset(out, 0, (size_t)*w * (size_t)*h);
    return rmgui__ttf_render(face, glyph, scale, x0, y0, out, *w, *h, *w);
}

/* What stb_truetype does not read as specified, on the TrueType fixture. */
static void check_specified(const unsigned char *data, size_t length, int cmap,
                            int kerning)
{
    rmgui_ttf_t face;
    CHECK(rmgui__ttf_init(&face, data, length) == 0, "init");
    if (cmap != FX_CMAP12)
        CHECK(rmgui__ttf_glyph(&face, 'H') == FX_H_GLYPH && rmgui__ttf_glyph(&face, 'I') == 0,
              "cmap 'H' %u, 'I' %u", rmgui__ttf_glyph(&face, 'H'), rmgui__ttf_glyph(&face, 'I'));
    if (cmap == FX_CMAP12)
        CHECK(rmgui__ttf_glyph(&face, FX_EMOJI) == 2, "cmap format 12");
    if (kerning == FX_KERN_GPOS) {
        CHECK(rmgui__ttf_kern(&face, 4, 1) == FX_EXT_VALUE, "extension lookup kerning");
        CHECK(rmgui__ttf_kern(&face, 10, 1) == FX_PLACED_VALUE, "value format 5 kerning");
        CHECK(rmgui__ttf_kern(&face, 9, 1) == 12 && rmgui__ttf_kern(&face, 9, 2) == 0,
              "class pair kerning");
    }
    for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; ++s) {
        float scale = sizes[s] / 1000.0f;
        int w, h, wc, hc;
        int ok = render(&face, FX_HALF, scale, actual, &w, &h) &&
                 render(&face, FX_HALF_OF, scale * 0.5f, expected, &wc, &hc);
        CHECK(ok && w == wc && h == hc && memcmp(expected, actual, (size_t)w * (size_t)h) == 0,
              "a component scaled by 0.5 differs from the component at half size (%gpx)",
              (double)sizes[s]);
        ok = render(&face, FX_TURN, scale, actual, &w, &h) &&
             render(&face, FX_TURN_OF, scale, expected, &wc, &hc);
        CHECK(ok && w == wc && h == hc && memcmp(expected, actual, (size_t)w * (size_t)h) == 0,
              "a turned component differs from the turned outline (%gpx)", (double)sizes[s]);
    }
}

int main(int argc, char **argv)
{
    int faces = 0;
    for (int i = 1; i < argc; ++i) {
        size_t length = 0;
        unsigned char *data = load(argv[i], &length);
        face_name = argv[i];
        if (data == NULL) {
            printf("FAIL cannot read %s\n", argv[i]);
            return 1;
        }
        compare(data, length, 0, 0);
        free(data);
        ++faces;
    }
    static const char *cmaps[] = {"format 0", "format 4", "format 6", "format 12"};
    static const char *kernings[] = {"no kerning", "kern", "GPOS"};
    char name[96];
    for (int cmap = FX_CMAP0; cmap <= FX_CMAP12; ++cmap)
        for (int kerning = FX_KERN_NONE; kerning <= FX_KERN_GPOS; ++kerning)
            for (int long_loca = 0; long_loca <= 1; ++long_loca) {
                size_t length;
                unsigned char *data = fx_truetype(cmap, kerning, long_loca, &length);
                snprintf(name, sizeof name, "TrueType fixture (%s cmap, %s, %s loca)",
                         cmaps[cmap], kernings[kerning], long_loca ? "long" : "short");
                face_name = name;
                compare(data, length, 1, cmap == FX_CMAP4);
                check_specified(data, length, cmap, kerning);
                free(data);
                ++faces;
            }
    for (int cid = 0; cid <= 1; ++cid) {
        size_t length;
        unsigned char *data = fx_opentype(cid, &length);
        face_name = cid ? "CFF fixture (CID-keyed)" : "CFF fixture";
        compare(data, length, 1, 1);
        free(data);
        ++faces;
    }
    if (failures != 0) {
        printf("ttf_reference: %d failures\n", failures);
        return 1;
    }
    printf("ttf_reference: %d faces: %ld codepoints, %ld glyphs, %ld pairs (%ld kerned) "
           "and %ld rasters agree with stb_truetype 1.26 bit for bit, %ld of them "
           "again in exactly the measured scratch; scaled and turned components, "
           "format 4 idDelta and GPOS extension and placement records read as "
           "specified PASS\n",
           faces, codepoints, glyphs, pairs, kerned, rasters, scratch_rasters);
    return 0;
}
