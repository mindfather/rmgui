/*
 * ttf_fuzz — the library's face reader on hostile faces. First named
 * constructs: truncations at every table boundary, out-of-file table
 * entries, impossible metrics, self-referencing composites, contours whose
 * points run past their glyph, cmap and GPOS offsets out of their tables,
 * CFF INDEX corruption, unbounded subroutine recursion, charstrings and
 * curves whose outlines exceed the per-glyph edge bound. Then seeded
 * mutations of the faces named and the fixture faces (ttf_fixtures.h).
 *
 * Every face is installed and, when accepted, queried for glyphs,
 * advances, boxes and kerning, rasterized, and drawn and measured through
 * the font service. Run under ASan/UBSan (make fuzz-font), a read outside
 * the face bytes, an overflow or an unbounded walk fails the run; a refused
 * face must leave the face it was given untouched.
 *
 * usage: ttf_fuzz [--seed N] [--cases N] <font>...
 */
#include "rmgui/rmgui.h"
#include "ttf_internal.h"
#include "ttf_fixtures.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static long installed, refused, drawn, bounded;

#define CHECK(cond, ...)                         \
    do {                                         \
        if (!(cond) && failures++ < 20) {        \
            printf("FAIL ");                     \
            printf(__VA_ARGS__);                 \
            printf("\n");                        \
        }                                        \
    } while (0)

static uint64_t rng;

static uint32_t next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 7;
    rng ^= rng << 17;
    return (uint32_t)(rng >> 16);
}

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

static unsigned char bitmap[256 * 256], fixed_bitmap[256 * 256];
static union {
    float align;
    unsigned char bytes[(size_t)RMGUI_TTF_EDGES_MAX * 48u + 4096u];
} scratch;

/* Draws `glyph` at `scale` into a window of at most 256 x 256 pixels: the
 * glyph's own box when it fits, else a window at its top-left corner, so
 * outlines leaving the bitmap are walked too. Again in exactly the scratch
 * rmgui__ttf_scratch measures: the same outcome, and the same coverage. */
static void raster(const rmgui_ttf_t *face, uint32_t glyph, float scale)
{
    int box[4] = {0, 0, 0, 0};
    rmgui__ttf_box(face, glyph, box);
    double fx0 = floor(box[0] * (double)scale), fy0 = floor(-box[3] * (double)scale);
    double fx1 = ceil(box[2] * (double)scale), fy1 = ceil(-box[1] * (double)scale);
    int x0 = fx0 < -1e6 ? -1000000 : fx0 > 1e6 ? 1000000 : (int)fx0;
    int y0 = fy0 < -1e6 ? -1000000 : fy0 > 1e6 ? 1000000 : (int)fy0;
    double fw = fx1 - fx0, fh = fy1 - fy0;
    int w = fw < 1 ? 1 : fw > 256 ? 256 : (int)fw;
    int h = fh < 1 ? 1 : fh > 256 ? 256 : (int)fh;
    memset(bitmap, 0, (size_t)w * (size_t)h);
    int grown = rmgui__ttf_render(face, glyph, scale, x0, y0, bitmap, w, h, w);
    if (grown)
        ++drawn;
    else
        ++bounded;
    size_t need = rmgui__ttf_scratch(face, glyph, scale, w);
    CHECK(need == SIZE_MAX || need <= sizeof scratch.bytes,
          "glyph %u: scratch %zu past the edge bound", glyph, need);
    if (need == SIZE_MAX || need > sizeof scratch.bytes) {
        CHECK(!grown, "glyph %u: drawn, but measured past the bounds", glyph);
        return;
    }
    memset(fixed_bitmap, 0, (size_t)w * (size_t)h);
    int fixed = rmgui__ttf_render_into(face, glyph, scale, x0, y0, fixed_bitmap,
                                       w, h, w, scratch.bytes, need);
    CHECK(fixed == grown && (!fixed || memcmp(bitmap, fixed_bitmap,
                                              (size_t)w * (size_t)h) == 0),
          "glyph %u at %g, %dx%d: in %zu measured scratch bytes drawn %d, growing %d",
          glyph, (double)scale, w, h, need, fixed, grown);
}

static const char sample[] =
    "Hostile faces, 0123456789 \xc3\x84\xc3\xb6\xc3\x9f \xe2\x80\x94 "
    "\xe2\x80\x9cquoted\xe2\x80\x9d \xe2\x80\xa6 \xe2\x86\x92 \xef\xbf\xbd\xf0\x9f\x98\x80";

/* Installs `data[0, length)` and exercises every query. */
static void exercise(const unsigned char *data, size_t length, int service)
{
    rmgui_ttf_t face, before;
    memset(&face, 0xa5, sizeof face);
    memcpy(&before, &face, sizeof face);
    if (rmgui__ttf_init(&face, data, length) != 0) {
        CHECK(memcmp(&face, &before, sizeof face) == 0, "a refused face was written");
        ++refused;
        return;
    }
    ++installed;
    uint32_t glyphs[48];
    unsigned n = 0;
    for (uint32_t cp = 0; cp < 0x300; ++cp) {
        uint32_t g = rmgui__ttf_glyph(&face, cp);
        CHECK(g < face.glyphs || g == 0, "U+%04X maps past the glyph count", cp);
        if (g != 0 && n < 24 && (cp & 7) == 0)
            glyphs[n++] = g;
    }
    for (int i = 0; i < 64; ++i)
        rmgui__ttf_glyph(&face, next() % 0x110000);
    /* rmgui__ttf_next skips exactly the unmapped codepoints, at the start
     * of the code space and in a random window. */
    for (int w = 0; w < 2; ++w) {
        uint32_t lo = w == 0 ? 0 : next() % 0x110000;
        uint32_t hi = 0x10ffff - lo < 0x1800 ? 0x10ffff : lo + 0x1800;
        uint32_t at = lo, mapped = rmgui__ttf_next(&face, &at, hi);
        for (uint32_t cp = lo; cp <= hi; ++cp) {
            uint32_t g = rmgui__ttf_glyph(&face, cp);
            if (cp != at) {
                CHECK(g == 0, "U+%04X: next skipped glyph %u", cp, g);
                continue;
            }
            CHECK(g != 0 && g == mapped, "U+%04X: next %u, glyph %u", cp, mapped, g);
            ++at;
            mapped = rmgui__ttf_next(&face, &at, hi);
        }
        CHECK(at == hi + 1 && mapped == 0, "next ran past U+%04X", hi);
    }
    while (n < 48)
        glyphs[n++] = next() % (face.glyphs + 8);
    for (unsigned i = 0; i < n; ++i) {
        int box[4];
        rmgui__ttf_advance(&face, glyphs[i]);
        rmgui__ttf_box(&face, glyphs[i], box);
        rmgui__ttf_may_kern(&face, glyphs[i]);
        for (unsigned j = 0; j < 8; ++j)
            rmgui__ttf_kern(&face, glyphs[i], glyphs[(i + j * 7) % n]);
        static const float scales[] = {0.004f, 0.011f, 0.02f, 0.05f, 0.6f};
        raster(&face, glyphs[i], scales[next() % 5]);
    }
    uint16_t seconds[48];
    int row[48];
    for (unsigned i = 0; i < n; ++i)
        seconds[i] = (uint16_t)glyphs[i];
    rmgui_ttf_rows_t rows;
    rmgui__ttf_rows_init(&rows, &face, seconds, n);
    for (unsigned i = 0; i < n; i += 3) {
        rmgui__ttf_row(&rows, glyphs[i], row);
        for (unsigned j = 0; j < n; ++j)
            CHECK(row[j] == rmgui__ttf_kern(&face, glyphs[i], seconds[j]),
                  "kern row %u %u", glyphs[i], seconds[j]);
    }
    if (!service)
        return;
    static rmgui_font_t font;
    static unsigned char pixels[256 * 48 * RMGUI_FB_BYTES_PER_PIXEL];
    rmgui_fb_t fb = {.width = 256, .height = 48, .pixels = pixels};
    rmgui_rect_t clip = {0, 0, 256, 48};
    rmgui_color_t ink = {255, 255, 255, 255};
    if (rmgui_font_init(&font, data, length) != 0)
        return;
    for (int px = 9; px <= 21; px += 12) {
        rmgui_font_draw(&font, &fb, clip, 2, 2, sample, sizeof sample - 1, px, ink);
        rmgui_font_measure(&font, sample, sizeof sample - 1, px);
        rmgui_font_fit(&font, sample, sizeof sample - 1, px, 100);
    }
    rmgui_font_covers(&font, 0x41, 12);
    rmgui_font_covers(&font, FX_EMOJI, 12);
    rmgui_font_fini(&font);
}

/* `data` with `length` bytes copied to an allocation of exactly that size,
 * so the sanitizer sees every read past its end. */
static void exercise_copy(const unsigned char *data, size_t length, int service)
{
    unsigned char *copy = malloc(length ? length : 1);
    if (copy == NULL)
        abort();
    memcpy(copy, data, length);
    exercise(copy, length, service);
    free(copy);
}

/* ------------------------------------------------------------ helpers */

static uint32_t get16(const unsigned char *p)
{
    return (uint32_t)p[0] << 8 | p[1];
}

static uint32_t get32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void put16(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 8), p[1] = (unsigned char)v;
}

static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24), p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8), p[3] = (unsigned char)v;
}

/* The directory record of `tag`, or -1. */
static long record(const unsigned char *data, size_t length, const char *tag)
{
    if (length < 12)
        return -1;
    uint32_t count = get16(data + 4);
    for (uint32_t i = 0; i < count && 12 + 16 * (size_t)(i + 1) <= length; ++i)
        if (memcmp(data + 12 + 16 * i, tag, 4) == 0)
            return 12 + 16 * (long)i;
    return -1;
}

static uint32_t table_at(const unsigned char *data, size_t length, const char *tag)
{
    long r = record(data, length, tag);
    return r < 0 ? 0 : get32(data + r + 8);
}

/* The glyf offset of TrueType fixture glyph `g` (long loca). */
static uint32_t glyph_at(const unsigned char *data, size_t length, uint32_t g)
{
    return table_at(data, length, "glyf") + get32(data + table_at(data, length, "loca") + 4 * g);
}

/* ------------------------------------------------------- named cases */

static void named_truncations(const unsigned char *data, size_t length)
{
    for (size_t cut = 0; cut < length; cut += 1 + length / 61)
        exercise_copy(data, cut, 0);
    uint32_t count = length >= 12 ? get16(data + 4) : 0;
    for (uint32_t i = 0; i < count && 12 + 16 * (size_t)(i + 1) <= length; ++i) {
        uint32_t at = get32(data + 12 + 16 * i + 8), size = get32(data + 12 + 16 * i + 12);
        for (uint32_t delta = 0; delta < 3; ++delta) {
            if (at + delta < length)
                exercise_copy(data, at + delta, 0);
            if (at + size > delta && at + size - delta < length)
                exercise_copy(data, at + size - delta, 0);
        }
    }
}

static void named_directory(const unsigned char *data, size_t length)
{
    unsigned char *copy = malloc(length);
    if (copy == NULL)
        abort();
    static const uint32_t values[] = {0, 1, 0x7fffffffu, 0xffffffffu, 0xfffffff0u};
    uint32_t count = get16(data + 4);
    for (uint32_t i = 0; i < count; ++i)
        for (int field = 8; field <= 12; field += 4)
            for (size_t v = 0; v < sizeof values / sizeof values[0]; ++v) {
                memcpy(copy, data, length);
                put32(copy + 12 + 16 * i + field, values[v]);
                exercise(copy, length, 0);
            }
    memcpy(copy, data, length);
    put16(copy + 4, 0xffff);
    exercise(copy, length, 0);
    free(copy);
}

/* Header fields the reader must refuse: no metrics, metrics past hmtx, a
 * zero or inverted line height, an unknown loca format, a CFF table
 * without charstrings. */
static void named_metrics(unsigned char *data, size_t length, int cff)
{
    uint32_t hhea = table_at(data, length, "hhea"), head = table_at(data, length, "head");
    unsigned char saved[64];
    memcpy(saved, data + hhea, 36);
    put16(data + hhea + 34, 0);
    rmgui_ttf_t face;
    CHECK(rmgui__ttf_init(&face, data, length) != 0, "no horizontal metrics accepted");
    put16(data + hhea + 34, 0xffff);
    CHECK(rmgui__ttf_init(&face, data, length) != 0, "metrics past hmtx accepted");
    memcpy(data + hhea, saved, 36);
    put16(data + hhea + 6, get16(data + hhea + 4));
    CHECK(rmgui__ttf_init(&face, data, length) != 0, "zero line height accepted");
    memcpy(data + hhea, saved, 36);
    if (!cff) {
        uint32_t format = get16(data + head + 50);
        put16(data + head + 50, 2);
        CHECK(rmgui__ttf_init(&face, data, length) != 0, "unknown loca format accepted");
        put16(data + head + 50, format);
    } else {
        long r = record(data, length, "CFF ");
        uint32_t size = get32(data + r + 12);
        put32(data + r + 12, 3);
        CHECK(rmgui__ttf_init(&face, data, length) != 0, "truncated CFF accepted");
        put32(data + r + 12, size);
    }
    CHECK(rmgui__ttf_init(&face, data, length) == 0, "restored face refused");
}

/* Glyph-level hostility on the TrueType fixture (long loca). */
static void named_glyphs(void)
{
    size_t length;
    unsigned char *data = fx_truetype(FX_CMAP4, FX_KERN_GPOS, 1, &length);
    rmgui_ttf_t face;
    CHECK(rmgui__ttf_init(&face, data, length) == 0, "fixture refused");
    unsigned char *copy = malloc(length);
    if (copy == NULL)
        abort();
    /* Composite 5 naming itself, and 5 and 6 naming each other. Naming
     * itself, 5 repeats glyphs 3 and 2 at each level down to the depth
     * bound: at this scale (flattened to float precision, some 5800 edges a
     * curve) the outline passes the edge bound. */
    uint32_t g5 = glyph_at(data, length, 5), g6 = glyph_at(data, length, 6);
    memcpy(copy, data, length);
    put16(copy + g5 + 12, 5);
    exercise(copy, length, 1);
    CHECK(rmgui__ttf_init(&face, copy, length) == 0 &&
          !rmgui__ttf_render(&face, 5, 1e7f, 0, 0, bitmap, 16, 16, 16) &&
          rmgui__ttf_scratch(&face, 5, 1e7f, 16) == SIZE_MAX &&
          !rmgui__ttf_render_into(&face, 5, 1e7f, 0, 0, bitmap, 16, 16, 16,
                                  scratch.bytes, sizeof scratch.bytes),
          "an outline past the edge bound rendered or measured");
    memcpy(copy, data, length);
    put16(copy + g5 + 12, 6);
    put16(copy + g6 + 12, 5);
    exercise(copy, length, 1);
    /* Simple glyph 4: a last contour end far past its points, contour
     * ends that fall, an instruction length past the glyph, every flag
     * repeating past the end. */
    uint32_t g4 = glyph_at(data, length, 4);
    static const uint32_t ends[][2] = {{7, 0xfffe}, {7, 3}, {0xffff, 14}};
    for (size_t i = 0; i < sizeof ends / sizeof ends[0]; ++i) {
        memcpy(copy, data, length);
        put16(copy + g4 + 10, ends[i][0]);
        put16(copy + g4 + 12, ends[i][1]);
        exercise(copy, length, 0);
    }
    memcpy(copy, data, length);
    put16(copy + g4 + 14, 0xffff);
    exercise(copy, length, 0);
    memcpy(copy, data, length);
    copy[g4 + 16] = 0xff;
    copy[g4 + 17] = 0xff;
    exercise(copy, length, 0);
    /* numberOfContours of 0x7fff on a short glyph. */
    memcpy(copy, data, length);
    put16(copy + g4, 0x7fff);
    exercise(copy, length, 0);
    /* cmap format 4: the 'H' segment's idRangeOffset out of the table. */
    uint32_t sub = table_at(data, length, "cmap") + 12;
    uint32_t segments = get16(data + sub + 6) / 2;
    memcpy(copy, data, length);
    put16(copy + sub + 16 + 6 * segments + 4, 0xfffe);
    CHECK(rmgui__ttf_init(&face, copy, length) == 0 && rmgui__ttf_glyph(&face, 'H') == 0,
          "an idRangeOffset out of cmap mapped a glyph");
    /* GPOS: lookup and subtable offsets, coverage and class counts. */
    uint32_t gpos = table_at(data, length, "GPOS");
    long r = record(data, length, "GPOS");
    uint32_t gpos_size = get32(data + r + 12);
    for (uint32_t at = gpos; at + 2 <= gpos + gpos_size; at += 2)
        for (uint32_t v = 0; v < 3; ++v) {
            static const uint32_t values[] = {0xffff, 0x8000, 0x0001};
            memcpy(copy, data, length);
            put16(copy + at, values[v]);
            if (rmgui__ttf_init(&face, copy, length) == 0)
                for (uint32_t a = 0; a < FX_TT_GLYPHS + 2; ++a)
                    for (uint32_t b = 0; b < FX_TT_GLYPHS + 2; ++b)
                        rmgui__ttf_kern(&face, a, b);
        }
    CHECK(!rmgui__ttf_render(&face, 2, 0.0f, 0, 0, bitmap, 16, 16, 16) &&
          !rmgui__ttf_render(&face, 2, -1.0f, 0, 0, bitmap, 16, 16, 16),
          "a non-positive scale rendered");
    free(copy);
    free(data);
}

/* CFF hostility: INDEX corruption and charstrings that never end. */
static void named_charstrings(void)
{
    size_t length;
    unsigned char *data = fx_opentype(0, &length);
    rmgui_ttf_t face;
    CHECK(rmgui__ttf_init(&face, data, length) == 0, "CFF fixture refused");
    uint32_t cff = table_at(data, length, "CFF ");
    long r = record(data, length, "CFF ");
    uint32_t size = get32(data + r + 12);
    unsigned char *copy = malloc(length);
    if (copy == NULL)
        abort();
    for (uint32_t at = cff; at < cff + size; ++at)
        for (uint32_t v = 0; v < 4; ++v) {
            static const unsigned char values[] = {0x00, 0xff, 0x05, 0x0a};
            memcpy(copy, data, length);
            copy[at] = values[v];
            exercise(copy, length, 0);
        }
    free(copy);
    free(data);
    /* Local subroutine 0 calling itself; a charstring pushing past the
     * stack; subroutines that call the next four times, ten deep, each
     * leaf a line: the outline passes the edge bound. */
    fx_bytes_t charstrings[3] = {{0}, {0}, {0}}, gsubrs[1] = {{0}}, subrs[11];
    CS(&charstrings[0], 0x15, 10, 10);
    CS(&charstrings[0], 0x0A, 0 - 107);
    fx_u8(&charstrings[0], 0x0E);
    for (int i = 0; i < 60; ++i)
        cs_num(&charstrings[1], i);
    fx_u8(&charstrings[1], 0x0E);
    CS(&charstrings[2], 0x15, 10, 10);
    CS(&charstrings[2], 0x0A, 1 - 107);
    fx_u8(&charstrings[2], 0x0E);
    fx_u8(&gsubrs[0], 0x0B);
    subrs[0] = (fx_bytes_t){0};
    CS(&subrs[0], 0x0A, 0 - 107);
    fx_u8(&subrs[0], 0x0B);
    for (int depth = 1; depth <= 10; ++depth) {
        subrs[depth] = (fx_bytes_t){0};
        for (int k = 0; k < 4; ++k) {
            if (depth == 10)
                CS(&subrs[depth], 0x05, k & 1 ? 3 : -3, 1);
            else
                CS(&subrs[depth], 0x0A, depth + 1 - 107);
        }
        fx_u8(&subrs[depth], 0x0B);
    }
    /* The fixture's layout with these charstrings. */
    fx_bytes_t b = {0};
    const char name[] = "Fx";
    size_t at = 4 + (3 + 2 + sizeof name - 1) + (3 + 2 + 17) + 2;
    at += fx_index_size(gsubrs, 1);
    size_t charstrings_at = at;
    at += fx_index_size(charstrings, 3);
    size_t private_at = at;
    fx_u8(&b, 1), fx_u8(&b, 0), fx_u8(&b, 4), fx_u8(&b, 4);
    fx_bytes_t names[1] = {{0}};
    fx_put(&names[0], name, sizeof name - 1);
    fx_index(&b, names, 1);
    fx_bytes_t top[1] = {{0}};
    fx_dict_int(&top[0], (uint32_t)charstrings_at), fx_u8(&top[0], 17);
    fx_dict_int(&top[0], 6), fx_dict_int(&top[0], (uint32_t)private_at), fx_u8(&top[0], 18);
    fx_index(&b, top, 1);
    fx_u16(&b, 0);
    fx_index(&b, gsubrs, 1);
    fx_index(&b, charstrings, 3);
    fx_dict_int(&b, 6), fx_u8(&b, 19);
    fx_index(&b, subrs, 11);
    fx_table_t tables[] = {
        {"CFF ", b}, {"cmap", fx_cmap(FX_CMAP4, 1, 0x43)}, {"head", fx_head(0)},
        {"hhea", fx_hhea(3)}, {"hmtx", fx_hmtx(3, 3)}, {"maxp", fx_maxp(0x00005000, 3)},
    };
    data = fx_sfnt(0x4f54544f, tables, 6, &length);
    CHECK(rmgui__ttf_init(&face, data, length) == 0, "hostile CFF face refused");
    int box[4];
    for (uint32_t g = 0; g < 3; ++g) {
        CHECK(rmgui__ttf_box(&face, g, box) == 1, "CFF glyph %u has no box", g);
        CHECK((!rmgui__ttf_render(&face, g, 0.05f, 0, 0, bitmap, 64, 64, 64) &&
               rmgui__ttf_scratch(&face, g, 0.05f, 64) == SIZE_MAX) || g < 2,
              "CFF glyph %u past the edge bound rendered or measured", g);
    }
    exercise_copy(data, length, 1);
    free(data);
}

int main(int argc, char **argv)
{
    uint32_t seed = 0, cases = 256;
    int arg = 1;
    for (; arg + 1 < argc && strncmp(argv[arg], "--", 2) == 0; arg += 2) {
        if (strcmp(argv[arg], "--seed") == 0)
            seed = (uint32_t)strtoul(argv[arg + 1], NULL, 10);
        else if (strcmp(argv[arg], "--cases") == 0)
            cases = (uint32_t)strtoul(argv[arg + 1], NULL, 10);
        else
            break;
    }
    rng = 0x9e3779b97f4a7c15ull ^ ((uint64_t)seed << 32 | seed);
    unsigned char *faces[16];
    size_t lengths[16];
    int count = 0;
    for (; arg < argc && count < 12; ++arg) {
        faces[count] = load(argv[arg], &lengths[count]);
        if (faces[count] == NULL) {
            printf("FAIL cannot read %s\n", argv[arg]);
            return 1;
        }
        ++count;
    }
    faces[count] = fx_truetype(FX_CMAP4, FX_KERN_GPOS, 0, &lengths[count]), ++count;
    faces[count] = fx_truetype(FX_CMAP12, FX_KERN_TABLE, 1, &lengths[count]), ++count;
    faces[count] = fx_opentype(0, &lengths[count]), ++count;
    faces[count] = fx_opentype(1, &lengths[count]), ++count;
    long named_installed = 0;
    for (int f = 0; f < count; ++f) {
        exercise_copy(faces[f], lengths[f], 1);
        named_truncations(faces[f], lengths[f]);
        named_directory(faces[f], lengths[f]);
    }
    named_metrics(faces[count - 4], lengths[count - 4], 0);
    named_metrics(faces[count - 2], lengths[count - 2], 1);
    named_glyphs();
    named_charstrings();
    named_installed = installed;
    long named = installed + refused;
    for (uint32_t c = 0; c < cases; ++c) {
        int f = (int)(next() % (uint32_t)count);
        size_t length = lengths[f];
        unsigned char *copy = malloc(length);
        if (copy == NULL)
            abort();
        memcpy(copy, faces[f], length);
        for (uint32_t m = 1 + next() % 8; m-- > 0;) {
            uint32_t kind = next() % 6, at = next() % (uint32_t)length;
            uint32_t tables = get16(copy + 4) < 64 ? get16(copy + 4) : 64;
            if (kind >= 2 && kind <= 3 && tables != 0) {
                /* a header field of a random table */
                uint32_t i = next() % tables;
                if (12 + 16 * (size_t)(i + 1) <= length) {
                    uint32_t table = get32(copy + 12 + 16 * i + 8);
                    at = table + (next() % 64) * 2;
                }
            }
            static const uint32_t extremes[] = {0, 1, 0x7f, 0x80, 0xff, 0x7fff, 0x8000,
                                                0xffff, 0x7fffffffu, 0xffffffffu};
            uint32_t v = next() % 3 ? extremes[next() % 10] : next();
            switch (kind) {
            case 0:
                if (at < length)
                    copy[at] = (unsigned char)next();
                break;
            case 1:
                if (at < length)
                    copy[at] ^= (unsigned char)(1u << (next() % 8));
                break;
            case 2:
                if ((size_t)at + 2 <= length)
                    put16(copy + at, v);
                break;
            case 3:
                if ((size_t)at + 4 <= length)
                    put32(copy + at, v);
                break;
            case 4:
                length = 12 + next() % (uint32_t)(length - 11);
                break;
            default: {
                uint32_t from = next() % (uint32_t)length, n = 1 + next() % 32;
                if ((size_t)at + n <= length && (size_t)from + n <= length)
                    memmove(copy + at, copy + from, n);
                break;
            }
            }
        }
        exercise_copy(copy, length, c % 4 == 0);
        free(copy);
    }
    for (int f = 0; f < count; ++f)
        free(faces[f]);
    if (failures != 0) {
        printf("ttf_fuzz: %d failures\n", failures);
        return 1;
    }
    printf("ttf_fuzz: seed %u: %ld named hostile faces (%ld installed), %u mutated "
           "faces; %ld installed, %ld refused untouched, %ld glyphs drawn, %ld past "
           "the per-glyph bounds PASS\n",
           seed, named, named_installed, cases, installed, refused, drawn, bounded);
    return 0;
}
