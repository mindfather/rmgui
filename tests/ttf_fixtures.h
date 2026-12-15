/* ttf_fixtures.h — fixture faces for the face reader's tests, built in
 * memory: a TrueType face whose glyphs exercise every contour and
 * composite form the reader handles, with each cmap format and either kern
 * or GPOS kerning, and a CFF face (plain or CID-keyed) whose charstrings use
 * every Type 2 operator. Glyph ids, codepoints and expected values are
 * named below for the tests that check them. */
#ifndef RMGUI_TTF_FIXTURES_H
#define RMGUI_TTF_FIXTURES_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    unsigned char *bytes;
    size_t length, capacity;
} fx_bytes_t;

static void fx_put(fx_bytes_t *b, const void *data, size_t n)
{
    if (b->length + n > b->capacity) {
        size_t capacity = b->capacity ? b->capacity : 256;
        while (capacity < b->length + n)
            capacity *= 2;
        unsigned char *bytes = realloc(b->bytes, capacity);
        if (bytes == NULL)
            abort();
        b->bytes = bytes;
        b->capacity = capacity;
    }
    memcpy(b->bytes + b->length, data, n);
    b->length += n;
}

static void fx_u8(fx_bytes_t *b, unsigned v)
{
    unsigned char c = (unsigned char)v;
    fx_put(b, &c, 1);
}

static void fx_u16(fx_bytes_t *b, unsigned v)
{
    unsigned char c[2] = {(unsigned char)(v >> 8), (unsigned char)v};
    fx_put(b, c, 2);
}

static void fx_u32(fx_bytes_t *b, uint32_t v)
{
    unsigned char c[4] = {(unsigned char)(v >> 24), (unsigned char)(v >> 16),
                          (unsigned char)(v >> 8), (unsigned char)v};
    fx_put(b, c, 4);
}

static void fx_set16(fx_bytes_t *b, size_t at, unsigned v)
{
    b->bytes[at] = (unsigned char)(v >> 8);
    b->bytes[at + 1] = (unsigned char)v;
}

static void fx_set32(fx_bytes_t *b, size_t at, uint32_t v)
{
    b->bytes[at] = (unsigned char)(v >> 24);
    b->bytes[at + 1] = (unsigned char)(v >> 16);
    b->bytes[at + 2] = (unsigned char)(v >> 8);
    b->bytes[at + 3] = (unsigned char)v;
}

typedef struct {
    const char *tag;
    fx_bytes_t body;
} fx_table_t;

/* An sfnt of `count` tables, each 4-byte aligned, in the given order. */
static unsigned char *fx_sfnt(uint32_t version, fx_table_t *tables, int count,
                              size_t *length)
{
    fx_bytes_t out = {0};
    fx_u32(&out, version);
    fx_u16(&out, (unsigned)count);
    fx_u16(&out, 16), fx_u16(&out, 0), fx_u16(&out, 0);
    size_t offset = 12 + 16 * (size_t)count;
    for (int i = 0; i < count; ++i) {
        fx_put(&out, tables[i].tag, 4);
        fx_u32(&out, 0);
        fx_u32(&out, (uint32_t)offset);
        fx_u32(&out, (uint32_t)tables[i].body.length);
        offset += (tables[i].body.length + 3) & ~(size_t)3;
    }
    for (int i = 0; i < count; ++i) {
        fx_put(&out, tables[i].body.bytes, tables[i].body.length);
        while (out.length % 4)
            fx_u8(&out, 0);
        free(tables[i].body.bytes);
    }
    *length = out.length;
    return out.bytes;
}

static fx_bytes_t fx_head(int long_loca)
{
    fx_bytes_t b = {0};
    fx_u32(&b, 0x00010000), fx_u32(&b, 0x00010000), fx_u32(&b, 0);
    fx_u32(&b, 0x5f0f3cf5), fx_u16(&b, 0), fx_u16(&b, 1000);
    for (int i = 0; i < 4; ++i)
        fx_u32(&b, 0);
    fx_u16(&b, (unsigned)-200), fx_u16(&b, (unsigned)-300);
    fx_u16(&b, 1200), fx_u16(&b, 1000);
    fx_u16(&b, 0), fx_u16(&b, 8), fx_u16(&b, 2);
    fx_u16(&b, (unsigned)long_loca), fx_u16(&b, 0);
    return b;
}

static fx_bytes_t fx_hhea(unsigned metrics)
{
    fx_bytes_t b = {0};
    fx_u32(&b, 0x00010000);
    fx_u16(&b, 800), fx_u16(&b, (unsigned)-200), fx_u16(&b, 90);
    fx_u16(&b, 1200);
    for (int i = 0; i < 11; ++i)
        fx_u16(&b, 0);
    fx_u16(&b, metrics);
    return b;
}

static fx_bytes_t fx_maxp(uint32_t version, unsigned glyphs)
{
    fx_bytes_t b = {0};
    fx_u32(&b, version), fx_u16(&b, glyphs);
    if (version == 0x00010000)
        for (int i = 0; i < 13; ++i)
            fx_u16(&b, 4);
    return b;
}

/* hmtx with `metrics` long entries for `glyphs` glyphs: advance 500 + 37 g
 * for the long ones; the rest share the last long advance. */
static fx_bytes_t fx_hmtx(unsigned glyphs, unsigned metrics)
{
    fx_bytes_t b = {0};
    for (unsigned g = 0; g < glyphs; ++g) {
        if (g < metrics)
            fx_u16(&b, 500 + 37 * g);
        fx_u16(&b, 10 + g);
    }
    return b;
}

/* cmap subtables of every supported format for one mapping: ' ' to glyph
 * 9, 'A'..'G' and 'J'..last to first + (cp - 'A'), 'H' to FX_H_GLYPH ('I'
 * unmapped). Format 4 maps 'H' through its glyph id array with a nonzero
 * idDelta, which the specification adds and stb_truetype does not; format
 * 12 also maps FX_EMOJI to glyph 2. */
enum { FX_CMAP0, FX_CMAP4, FX_CMAP6, FX_CMAP12 };
#define FX_H_GLYPH 8u
#define FX_EMOJI 0x1F600u

static unsigned fx_map(unsigned cp, unsigned first, unsigned last)
{
    if (cp == 0x20)
        return 9;
    if (cp == 0x48)
        return FX_H_GLYPH;
    if (cp >= 0x41 && cp <= last && cp != 0x49)
        return first + cp - 0x41;
    return 0;
}

static void fx_cmap4(fx_bytes_t *b, unsigned first, unsigned last)
{
    size_t start = b->length;
    unsigned ends[5] = {0x20, 0x47, 0x49, last, 0xffff};
    unsigned starts[5] = {0x20, 0x41, 0x48, 0x4a, 0xffff};
    unsigned deltas[5] = {(9u - 0x20u) & 0xffffu, (first - 0x41u) & 0xffffu, 2,
                          (first - 0x41u) & 0xffffu, 1};
    unsigned ranges[5] = {0, 0, 0, 0, 0};
    unsigned segments = 0, index[5];
    for (unsigned i = 0; i < 5; ++i)
        if (i != 3 || last >= 0x4a)
            index[segments++] = i;
    unsigned power = 1, selector = 0;
    while (power * 2 <= segments)
        power *= 2, ++selector;
    fx_u16(b, 4), fx_u16(b, 0), fx_u16(b, 0);
    fx_u16(b, segments * 2), fx_u16(b, power * 2), fx_u16(b, selector);
    fx_u16(b, segments * 2 - power * 2);
    for (unsigned i = 0; i < segments; ++i)
        fx_u16(b, ends[index[i]]);
    fx_u16(b, 0);
    for (unsigned i = 0; i < segments; ++i)
        fx_u16(b, starts[index[i]]);
    for (unsigned i = 0; i < segments; ++i)
        fx_u16(b, deltas[index[i]]);
    /* The 'H' segment is the third: its idRangeOffset reaches the glyph id
     * array after the remaining offsets. */
    ranges[2] = 2 * (segments - 2);
    for (unsigned i = 0; i < segments; ++i)
        fx_u16(b, ranges[index[i]]);
    fx_u16(b, FX_H_GLYPH - 2), fx_u16(b, 0);   /* 'H', 'I' */
    fx_set16(b, start + 2, (unsigned)(b->length - start));
}

static fx_bytes_t fx_cmap(int kind, unsigned first, unsigned last)
{
    fx_bytes_t b = {0};
    fx_u16(&b, 0);
    if (kind == FX_CMAP12) {
        fx_u16(&b, 2);
        fx_u16(&b, 3), fx_u16(&b, 1), fx_u32(&b, 20);
        fx_u16(&b, 3), fx_u16(&b, 10), fx_u32(&b, 0);
        fx_cmap4(&b, first, last);
        fx_set32(&b, 16, (uint32_t)b.length);
        unsigned groups[5][3] = {{0x20, 0x20, 9}, {0x41, 0x47, first},
                                 {0x48, 0x48, FX_H_GLYPH}, {0x4a, last, first + 9},
                                 {FX_EMOJI, FX_EMOJI, 2}};
        unsigned n = 0;
        for (unsigned i = 0; i < 5; ++i)
            n += i != 3 || last >= 0x4a;
        fx_u16(&b, 12), fx_u16(&b, 0), fx_u32(&b, 16 + 12 * n), fx_u32(&b, 0);
        fx_u32(&b, n);
        for (unsigned i = 0; i < 5; ++i)
            if (i != 3 || last >= 0x4a)
                fx_u32(&b, groups[i][0]), fx_u32(&b, groups[i][1]), fx_u32(&b, groups[i][2]);
        return b;
    }
    fx_u16(&b, 1);
    fx_u16(&b, kind == FX_CMAP4 ? 3 : 0), fx_u16(&b, kind == FX_CMAP4 ? 1 : 3);
    fx_u32(&b, 12);
    if (kind == FX_CMAP4) {
        fx_cmap4(&b, first, last);
    } else if (kind == FX_CMAP0) {
        fx_u16(&b, 0), fx_u16(&b, 262), fx_u16(&b, 0);
        for (unsigned cp = 0; cp < 256; ++cp)
            fx_u8(&b, fx_map(cp, first, last));
    } else {
        fx_u16(&b, 6), fx_u16(&b, 10 + 2 * (last - 0x20 + 1)), fx_u16(&b, 0);
        fx_u16(&b, 0x20), fx_u16(&b, last - 0x20 + 1);
        for (unsigned cp = 0x20; cp <= last; ++cp)
            fx_u16(&b, fx_map(cp, first, last));
    }
    return b;
}

/* ------------------------------------------------------------ TrueType */

typedef struct {
    int x, y, on;
} fx_point_t;

/* A simple glyph: contours given by their end indices; flags use repeats
 * for runs and the same-value forms for zero deltas. */
static void fx_simple(fx_bytes_t *b, const fx_point_t *p, int n,
                      const int *ends, int contours)
{
    int x0 = p[0].x, y0 = p[0].y, x1 = x0, y1 = y0;
    for (int i = 1; i < n; ++i) {
        x0 = p[i].x < x0 ? p[i].x : x0, x1 = p[i].x > x1 ? p[i].x : x1;
        y0 = p[i].y < y0 ? p[i].y : y0, y1 = p[i].y > y1 ? p[i].y : y1;
    }
    fx_u16(b, (unsigned)contours);
    fx_u16(b, (unsigned)x0), fx_u16(b, (unsigned)y0);
    fx_u16(b, (unsigned)x1), fx_u16(b, (unsigned)y1);
    for (int c = 0; c < contours; ++c)
        fx_u16(b, (unsigned)ends[c]);
    fx_u16(b, 0);
    unsigned char flags[256];
    for (int i = 0, px = 0, py = 0; i < n; ++i) {
        int dx = p[i].x - px, dy = p[i].y - py;
        unsigned f = p[i].on ? 1 : 0;
        if (dx == 0)
            f |= 16;
        else if (dx > -256 && dx < 256)
            f |= 2 | (dx > 0 ? 16 : 0);
        if (dy == 0)
            f |= 32;
        else if (dy > -256 && dy < 256)
            f |= 4 | (dy > 0 ? 32 : 0);
        flags[i] = (unsigned char)f;
        px = p[i].x, py = p[i].y;
    }
    for (int i = 0; i < n;) {
        int run = 1;
        while (i + run < n && flags[i + run] == flags[i] && run < 256)
            ++run;
        if (run > 2) {
            fx_u8(b, flags[i] | 8u), fx_u8(b, (unsigned)run - 1);
        } else {
            for (int k = 0; k < run; ++k)
                fx_u8(b, flags[i]);
        }
        i += run;
    }
    for (int axis = 0; axis < 2; ++axis)
        for (int i = 0, prev = 0; i < n; ++i) {
            int v = axis ? p[i].y : p[i].x, d = v - prev;
            unsigned f = flags[i] >> axis;
            if (f & 2)
                fx_u8(b, (unsigned)(d < 0 ? -d : d));
            else if (!(f & 16))
                fx_u16(b, (unsigned)d & 0xffffu);
            prev = v;
        }
}

/* One component of a composite glyph. */
typedef struct {
    unsigned glyph;
    int dx, dy;
    int scales;         /* 0, 1 (uniform), 2 (x and y) or 4 (2x2) */
    int m[4];           /* F2Dot14 values */
    int words;          /* offsets as 16-bit words, else bytes */
} fx_component_t;

static void fx_composite(fx_bytes_t *b, const fx_component_t *c, int n,
                         int x0, int y0, int x1, int y1)
{
    fx_u16(b, 0xffff);
    fx_u16(b, (unsigned)x0), fx_u16(b, (unsigned)y0);
    fx_u16(b, (unsigned)x1), fx_u16(b, (unsigned)y1);
    for (int i = 0; i < n; ++i) {
        unsigned flags = 2 | (c[i].words ? 1u : 0u) | (i + 1 < n ? 0x20u : 0u);
        flags |= c[i].scales == 1 ? 8u : c[i].scales == 2 ? 0x40u : c[i].scales == 4 ? 0x80u : 0u;
        fx_u16(b, flags), fx_u16(b, c[i].glyph);
        if (c[i].words)
            fx_u16(b, (unsigned)c[i].dx & 0xffffu), fx_u16(b, (unsigned)c[i].dy & 0xffffu);
        else
            fx_u8(b, (unsigned)c[i].dx & 0xffu), fx_u8(b, (unsigned)c[i].dy & 0xffu);
        for (int k = 0; k < c[i].scales; ++k)
            fx_u16(b, (unsigned)c[i].m[k] & 0xffffu);
    }
}

/* The TrueType fixture glyphs ('A' = glyph 1 onward):
 *   1 'A' a square of on-curve points;
 *   2 'B' an all off-curve contour (a rounded diamond);
 *   3 'C' a contour starting off-curve before an on-curve point;
 *   4 'D' an outer contour and a hole, mixed points, flag runs;
 *   5 'E' a composite: 1 and 3 moved by word offsets, 2 by byte offsets;
 *   6 'F' 4 scaled by exactly 0.5 (FX_HALF_OF);
 *   7 'G' 1 turned a quarter by a 2x2 matrix (FX_TURN_OF);
 *   8     1 turned by hand: 7's expected outline, reached by 'H';
 *   9 ' ' no outline;
 *  10 'J' a composite of an empty component, then 2. */
#define FX_TT_GLYPHS 11u
#define FX_HALF 6u
#define FX_HALF_OF 4u
#define FX_TURN 7u
#define FX_TURN_OF 8u

enum { FX_KERN_NONE, FX_KERN_TABLE, FX_KERN_GPOS };

/* Pair values of the kern table and of GPOS format 1 (stb-readable). */
static const struct { unsigned first, second; int value; } fx_pairs[] = {
    {1, 2, -50}, {1, 3, 30}, {2, 1, 10}, {6, 7, -5}, {9, 1, 12},
};

/* GPOS extras stb_truetype ignores: an extension lookup kerning 'D' (4)
 * before 'A' (1) by FX_EXT_VALUE, and a format 1 subtable with value
 * format 5 (placement and advance) kerning 'J' (10) before 'A' by
 * FX_PLACED_VALUE. */
#define FX_EXT_VALUE -21
#define FX_PLACED_VALUE 17

static void fx_coverage(fx_bytes_t *b, const unsigned *glyphs, unsigned n)
{
    fx_u16(b, 1), fx_u16(b, n);
    for (unsigned i = 0; i < n; ++i)
        fx_u16(b, glyphs[i]);
}

/* GPOS: lookup 0 (type 2): a format 1 subtable for fx_pairs' first glyphs
 * {1, 2}, a format 2 subtable (classes: {6} x {7}, {9} x {1}), seven
 * subtables covering nothing, so the rest lie past the reader's cached
 * subtables, and a format 1 subtable of value format 5 for glyph 10;
 * lookup 1: an extension (type 9) of a format 1 subtable for glyph 4. */
static fx_bytes_t fx_gpos(void)
{
    fx_bytes_t b = {0};
    fx_u32(&b, 0x00010000), fx_u16(&b, 0), fx_u16(&b, 0), fx_u16(&b, 10);
    /* LookupList at 10: 2 lookups */
    size_t list = b.length;
    fx_u16(&b, 2), fx_u16(&b, 0), fx_u16(&b, 0);
    /* lookup 0 */
    size_t lookup0 = b.length;
    fx_set16(&b, list + 2, (unsigned)(lookup0 - list));
    fx_u16(&b, 2), fx_u16(&b, 0), fx_u16(&b, 10);
    size_t subs0 = b.length;
    for (int i = 0; i < 10; ++i)
        fx_u16(&b, 0);
    /* format 1: first glyphs 1, 2 */
    size_t pp1 = b.length;
    fx_set16(&b, subs0, (unsigned)(pp1 - lookup0));
    fx_u16(&b, 1), fx_u16(&b, 0), fx_u16(&b, 4), fx_u16(&b, 0), fx_u16(&b, 2);
    fx_u16(&b, 0), fx_u16(&b, 0);
    size_t set1 = b.length;
    fx_set16(&b, pp1 + 10, (unsigned)(set1 - pp1));
    fx_u16(&b, 2), fx_u16(&b, 2), fx_u16(&b, (unsigned)-50 & 0xffffu), fx_u16(&b, 3), fx_u16(&b, 30);
    size_t set2 = b.length;
    fx_set16(&b, pp1 + 12, (unsigned)(set2 - pp1));
    fx_u16(&b, 1), fx_u16(&b, 1), fx_u16(&b, 10);
    size_t cov1 = b.length;
    fx_set16(&b, pp1 + 2, (unsigned)(cov1 - pp1));
    fx_coverage(&b, (const unsigned[]){1, 2}, 2);
    /* format 2: class 1 = {6, 9}; classes of the second glyph: 7 -> 1, 1 -> 2 */
    size_t pp2 = b.length;
    fx_set16(&b, subs0 + 2, (unsigned)(pp2 - lookup0));
    fx_u16(&b, 2), fx_u16(&b, 0), fx_u16(&b, 4), fx_u16(&b, 0);
    fx_u16(&b, 0), fx_u16(&b, 0), fx_u16(&b, 3), fx_u16(&b, 3);
    /* class1 0 (unused), 1 = glyph 6, 2 = glyph 9; rows of 3 class2 values */
    int values[3][3] = {{0, 0, 0}, {0, -5, 0}, {0, 0, 12}};
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c)
            fx_u16(&b, (unsigned)values[r][c] & 0xffffu);
    size_t cov2 = b.length;
    fx_set16(&b, pp2 + 2, (unsigned)(cov2 - pp2));
    fx_coverage(&b, (const unsigned[]){6, 9}, 2);
    size_t cd1 = b.length;
    fx_set16(&b, pp2 + 8, (unsigned)(cd1 - pp2));
    fx_u16(&b, 2), fx_u16(&b, 2);
    fx_u16(&b, 6), fx_u16(&b, 6), fx_u16(&b, 1);
    fx_u16(&b, 9), fx_u16(&b, 9), fx_u16(&b, 2);
    size_t cd2 = b.length;
    fx_set16(&b, pp2 + 10, (unsigned)(cd2 - pp2));
    fx_u16(&b, 1), fx_u16(&b, 1), fx_u16(&b, 7);   /* glyphs 1..7 */
    fx_u16(&b, 2), fx_u16(&b, 0), fx_u16(&b, 0), fx_u16(&b, 0), fx_u16(&b, 0), fx_u16(&b, 0), fx_u16(&b, 1);
    /* format 1, value format 5, glyph 10 */
    size_t pp3 = b.length;
    fx_set16(&b, subs0 + 18, (unsigned)(pp3 - lookup0));
    fx_u16(&b, 1), fx_u16(&b, 0), fx_u16(&b, 5), fx_u16(&b, 0), fx_u16(&b, 1), fx_u16(&b, 0);
    size_t set3 = b.length;
    fx_set16(&b, pp3 + 10, (unsigned)(set3 - pp3));
    fx_u16(&b, 1), fx_u16(&b, 1), fx_u16(&b, 99), fx_u16(&b, FX_PLACED_VALUE);
    size_t cov3 = b.length;
    fx_set16(&b, pp3 + 2, (unsigned)(cov3 - pp3));
    fx_coverage(&b, (const unsigned[]){10}, 1);
    for (unsigned i = 0; i < 7; ++i) {
        size_t pad = b.length;
        fx_set16(&b, subs0 + 4 + 2 * i, (unsigned)(pad - lookup0));
        fx_u16(&b, 1), fx_u16(&b, 10), fx_u16(&b, 4), fx_u16(&b, 0), fx_u16(&b, 0);
        fx_u16(&b, 1), fx_u16(&b, 0);
    }
    /* lookup 1: extension of a format 1 subtable for glyph 4 */
    size_t lookup1 = b.length;
    fx_set16(&b, list + 4, (unsigned)(lookup1 - list));
    fx_u16(&b, 9), fx_u16(&b, 0), fx_u16(&b, 1), fx_u16(&b, 8);
    fx_u16(&b, 1), fx_u16(&b, 2), fx_u32(&b, 8);
    size_t pp4 = b.length;
    fx_u16(&b, 1), fx_u16(&b, 0), fx_u16(&b, 4), fx_u16(&b, 0), fx_u16(&b, 1), fx_u16(&b, 0);
    size_t set4 = b.length;
    fx_set16(&b, pp4 + 10, (unsigned)(set4 - pp4));
    fx_u16(&b, 1), fx_u16(&b, 1), fx_u16(&b, (unsigned)FX_EXT_VALUE & 0xffffu);
    size_t cov4 = b.length;
    fx_set16(&b, pp4 + 2, (unsigned)(cov4 - pp4));
    fx_coverage(&b, (const unsigned[]){4}, 1);
    return b;
}

static fx_bytes_t fx_kern(void)
{
    fx_bytes_t b = {0};
    unsigned n = sizeof fx_pairs / sizeof fx_pairs[0];
    fx_u16(&b, 0), fx_u16(&b, 1);
    fx_u16(&b, 0), fx_u16(&b, 14 + 6 * n), fx_u16(&b, 1);
    fx_u16(&b, n), fx_u16(&b, 6), fx_u16(&b, 1), fx_u16(&b, 0);
    /* sorted by (first, second) */
    unsigned order[] = {0, 1, 2, 3, 4};
    for (unsigned i = 0; i < n; ++i) {
        unsigned k = order[i];
        fx_u16(&b, fx_pairs[k].first), fx_u16(&b, fx_pairs[k].second);
        fx_u16(&b, (unsigned)fx_pairs[k].value & 0xffffu);
    }
    return b;
}

/* The TrueType fixture face. */
static unsigned char *fx_truetype(int cmap, int kerning, int long_loca,
                                  size_t *length)
{
    fx_bytes_t glyf = {0}, loca = {0};
    size_t offsets[FX_TT_GLYPHS + 1];
    for (unsigned g = 0; g < FX_TT_GLYPHS; ++g) {
        offsets[g] = glyf.length;
        switch (g) {
        case 0: {
            fx_point_t p[] = {{50, 0, 1}, {450, 0, 1}, {450, 700, 1}, {50, 700, 1},
                              {100, 50, 1}, {100, 650, 1}, {400, 650, 1}, {400, 50, 1}};
            fx_simple(&glyf, p, 8, (const int[]){3, 7}, 2);
            break;
        }
        case 1: {
            fx_point_t p[] = {{100, 0, 1}, {500, 0, 1}, {500, 400, 1}, {100, 400, 1}};
            fx_simple(&glyf, p, 4, (const int[]){3}, 1);
            break;
        }
        case 2: {
            fx_point_t p[] = {{300, 0, 0}, {600, 300, 0}, {300, 600, 0}, {0, 300, 0}};
            fx_simple(&glyf, p, 4, (const int[]){3}, 1);
            break;
        }
        case 3: {
            fx_point_t p[] = {{50, 650, 0}, {50, 100, 1}, {120, 20, 0}, {250, 0, 1},
                              {520, 0, 1}, {520, 120, 1}, {260, 120, 0}, {260, 520, 0},
                              {520, 560, 1}, {520, 700, 1}};
            fx_simple(&glyf, p, 10, (const int[]){9}, 1);
            break;
        }
        case 4: {
            fx_point_t p[] = {{0, 0, 1}, {400, 0, 0}, {800, 0, 1}, {800, 300, 1},
                              {800, 600, 1}, {800, 900, 1}, {400, 1000, 0}, {0, 900, 1},
                              {200, 200, 1}, {200, 700, 1}, {400, 750, 0}, {600, 700, 0},
                              {600, 200, 1}, {602, 202, 1}, {604, 204, 1}};
            fx_simple(&glyf, p, 15, (const int[]){7, 14}, 2);
            break;
        }
        case 5: {
            fx_component_t c[] = {{1, 0, 0, 0, {0}, 1}, {3, 700, -20, 0, {0}, 1},
                                  {2, 40, 100, 0, {0}, 0}};
            fx_composite(&glyf, c, 3, 0, -20, 1220, 700);
            break;
        }
        case 6: {
            fx_component_t c[] = {{FX_HALF_OF, 0, 0, 1, {8192}, 0}};
            fx_composite(&glyf, c, 1, 0, 0, 400, 500);
            break;
        }
        case 7: {
            fx_component_t c[] = {{1, 600, 100, 4, {0, 16384, -16384, 0}, 1}};
            fx_composite(&glyf, c, 1, 200, 200, 600, 600);
            break;
        }
        case 8: {
            fx_point_t p[] = {{600, 200, 1}, {600, 600, 1}, {200, 600, 1}, {200, 200, 1}};
            fx_simple(&glyf, p, 4, (const int[]){3}, 1);
            break;
        }
        case 9:
            break;
        case 10: {
            fx_component_t c[] = {{9, 0, 0, 0, {0}, 0}, {2, 10, 10, 0, {0}, 0}};
            fx_composite(&glyf, c, 2, 10, 10, 610, 610);
            break;
        }
        }
        while (glyf.length % 4)
            fx_u8(&glyf, 0);
    }
    offsets[FX_TT_GLYPHS] = glyf.length;
    for (unsigned g = 0; g <= FX_TT_GLYPHS; ++g) {
        if (long_loca)
            fx_u32(&loca, (uint32_t)offsets[g]);
        else
            fx_u16(&loca, (unsigned)(offsets[g] / 2));
    }
    fx_table_t tables[9] = {
        {"cmap", fx_cmap(cmap, 1, 0x4a)}, {"glyf", glyf}, {"head", fx_head(long_loca)},
        {"hhea", fx_hhea(FX_TT_GLYPHS - 2)}, {"hmtx", fx_hmtx(FX_TT_GLYPHS, FX_TT_GLYPHS - 2)},
        {"loca", loca}, {"maxp", fx_maxp(0x00010000, FX_TT_GLYPHS)},
    };
    int count = 7;
    if (kerning == FX_KERN_TABLE)
        tables[count++] = (fx_table_t){"kern", fx_kern()};
    else if (kerning == FX_KERN_GPOS)
        tables[count++] = (fx_table_t){"GPOS", fx_gpos()};
    return fx_sfnt(0x00010000, tables, count, length);
}

/* ----------------------------------------------------------------- CFF */

/* Type 2 charstring operands. */
static void cs_num(fx_bytes_t *b, int v)
{
    if (v >= -107 && v <= 107)
        fx_u8(b, (unsigned)(v + 139));
    else if (v >= 108 && v <= 1131)
        fx_u8(b, 247 + (unsigned)(v - 108) / 256), fx_u8(b, (unsigned)(v - 108) & 255);
    else if (v <= -108 && v >= -1131)
        fx_u8(b, 251 + (unsigned)(-v - 108) / 256), fx_u8(b, (unsigned)(-v - 108) & 255);
    else
        fx_u8(b, 28), fx_u16(b, (unsigned)v & 0xffffu);
}

/* A 16.16 operand: v / 65536. */
static void cs_fixed(fx_bytes_t *b, int32_t v)
{
    fx_u8(b, 255), fx_u32(b, (uint32_t)v);
}

static void cs_op(fx_bytes_t *b, const int *args, int n, unsigned op)
{
    for (int i = 0; i < n; ++i)
        cs_num(b, args[i]);
    if (op >= 0x100)
        fx_u8(b, 12), fx_u8(b, op & 0xff);
    else
        fx_u8(b, op);
}

#define CS(b, op, ...) cs_op(b, (const int[]){__VA_ARGS__}, \
    (int)(sizeof((const int[]){__VA_ARGS__}) / sizeof(int)), op)

/* The CFF fixture glyphs ('a' = glyph 1 onward, 0 = .notdef):
 *   1 lines: rmoveto, hlineto and vlineto alternating, rlineto;
 *   2 curves: rrcurveto, hhcurveto and vvcurveto with a leading delta,
 *     hvcurveto with a final delta, vhcurveto;
 *   3 stems, hintmask and cntrmask, a local and a global subroutine;
 *   4 flex, hflex, hflex1, flex1;
 *   5 rcurveline, rlinecurve, then local subr 0 (a different shape in the
 *     CID-keyed face, whose glyphs 4 and up select FD 1);
 *   6 two contours, 16.16 and two-byte operands, hmoveto, vmoveto;
 *   7 subroutines nested three deep (local, global, local);
 *   8 endchar alone (no outline). */
#define FX_CFF_GLYPHS 9u

static fx_bytes_t fx_charstring(unsigned g)
{
    fx_bytes_t b = {0};
    switch (g) {
    case 0:
        CS(&b, 0x15, 50, 0); CS(&b, 0x05, 400, 0, 0, 700, -400, 0);
        break;
    case 1:
        CS(&b, 0x15, 100, 100); CS(&b, 0x06, 300, 200, -150, 60, -150);
        CS(&b, 0x07, -100, 80, -160); CS(&b, 0x05, 30, 30, -10, 40);
        break;
    case 2:
        CS(&b, 0x15, 100, 350); CS(&b, 0x08, 0, 100, 100, 100, 200, 0);
        CS(&b, 0x1B, 10, 50, 20, 30, 60, 40, -10, 20, 30);
        CS(&b, 0x1A, 5, -40, 20, -10, -60);
        CS(&b, 0x1F, 30, 20, 40, 50, 60, 10, -20, 30, 15);
        CS(&b, 0x1E, -50, -40, -30, -60);
        break;
    case 3:
        CS(&b, 0x01, 10, 20, 100, 30); CS(&b, 0x03, 30, 40);
        CS(&b, 0x12, 200, 10); CS(&b, 0x17, 300, 10);
        fx_u8(&b, 0x13), fx_u8(&b, 0xa0);
        CS(&b, 0x15, 100, 100);
        CS(&b, 0x0A, 0 - 107);
        fx_u8(&b, 0x14), fx_u8(&b, 0x50);
        CS(&b, 0x1D, 0 - 107);
        break;
    case 4:
        CS(&b, 0x15, 50, 300);
        CS(&b, 0x123, 30, 20, 40, 30, 50, 10, 50, -10, 40, -30, 30, -20, 50);
        CS(&b, 0x122, 30, 40, 50, 30, 60, 40, 30);
        CS(&b, 0x124, 20, 10, 30, 20, 40, 50, 30, -15, 20);
        CS(&b, 0x125, 10, 20, 30, 10, 20, 5, 30, -5, 20, -20, 40);
        CS(&b, 0x05, -300, 0);
        break;
    case 5:
        CS(&b, 0x15, 100, 50);
        CS(&b, 0x18, 50, 0, 50, 50, 0, 50, 100, 20, 30, 40, 0, 60, -30, 40);
        CS(&b, 0x19, -20, 30, -40, 10, -60, 0, -30, -60, 0, -50);
        CS(&b, 0x0A, 0 - 107);
        break;
    case 6:
        cs_fixed(&b, 120 << 16 | 0x8000), cs_num(&b, 1500), fx_u8(&b, 0x15);
        CS(&b, 0x05, 2000, 0, 0, -1300, -2000, 0);
        CS(&b, 0x16, 300); CS(&b, 0x05, 100, 100, -100, 100);
        CS(&b, 0x04, 400); CS(&b, 0x06, 200, -100, -200);
        break;
    case 7:
        CS(&b, 0x15, 200, 200);
        CS(&b, 0x0A, 1 - 107);
        break;
    case 8:
        break;
    }
    fx_u8(&b, 0x0E);
    return b;
}

/* Subroutines: local 0 a triangle, global 0 a curve; local 1 calls global
 * 1, which calls local 2. Every one returns. */
static fx_bytes_t fx_subr(int global, unsigned n)
{
    fx_bytes_t b = {0};
    if (!global && n == 0)
        CS(&b, 0x05, 200, 0, -100, 150);
    else if (global && n == 0)
        CS(&b, 0x08, 50, 50, 100, 0, 50, -50);
    else if (!global && n == 1)
        CS(&b, 0x05, 100, 0), CS(&b, 0x1D, 1 - 107);
    else if (global && n == 1)
        CS(&b, 0x05, 0, 100), CS(&b, 0x0A, 2 - 107);
    else
        CS(&b, 0x05, -100, 0);
    fx_u8(&b, 0x0B);
    return b;
}

static void fx_index(fx_bytes_t *out, fx_bytes_t *items, unsigned n)
{
    fx_u16(out, n);
    if (n == 0)
        return;
    size_t total = 1;
    for (unsigned i = 0; i < n; ++i)
        total += items[i].length;
    unsigned size = total < 256 ? 1 : total < 65536 ? 2 : 3;
    fx_u8(out, size);
    size_t offset = 1;
    for (unsigned i = 0; i <= n; ++i) {
        for (unsigned k = size; k-- > 0;)
            fx_u8(out, (unsigned)(offset >> (8 * k)) & 0xffu);
        if (i < n)
            offset += items[i].length;
    }
    for (unsigned i = 0; i < n; ++i) {
        fx_put(out, items[i].bytes, items[i].length);
        free(items[i].bytes);
    }
}

static size_t fx_index_size(const fx_bytes_t *items, unsigned n)
{
    if (n == 0)
        return 2;
    size_t total = 1;
    for (unsigned i = 0; i < n; ++i)
        total += items[i].length;
    unsigned size = total < 256 ? 1 : total < 65536 ? 2 : 3;
    return 3 + (n + 1) * size + total - 1;
}

/* A DICT integer of fixed size (op 29). */
static void fx_dict_int(fx_bytes_t *b, uint32_t v)
{
    fx_u8(b, 29), fx_u32(b, v);
}

/* The CFF table: plain (local subrs in the top Private DICT) or CID-keyed
 * (two font DICTs, FDSelect format 3 giving glyphs 0-3 FD 0 and the rest
 * FD 1, each FD with its own local subrs; FD 1's local subr 0 is a
 * different triangle). */
static fx_bytes_t fx_cff(int cid)
{
    fx_bytes_t charstrings[FX_CFF_GLYPHS], gsubrs[2], subrs[2][3];
    for (unsigned g = 0; g < FX_CFF_GLYPHS; ++g)
        charstrings[g] = fx_charstring(g);
    for (unsigned i = 0; i < 2; ++i)
        gsubrs[i] = fx_subr(1, i);
    for (int fd = 0; fd < 2; ++fd)
        for (unsigned i = 0; i < 3; ++i)
            subrs[fd][i] = fx_subr(0, i);
    if (cid) {
        fx_bytes_t *s = &subrs[1][0];
        free(s->bytes);
        *s = (fx_bytes_t){0};
        CS(s, 0x05, 0, 200, -150, -100);
        fx_u8(s, 0x0B);
    }
    const char name[] = "FxCFF";
    size_t top_dict = cid ? 6 + 3 * 7 : 6 + 11;
    size_t at = 4 + (3 + 2 + sizeof name - 1) + (3 + 2 + top_dict) + 2;
    at += fx_index_size(gsubrs, 2);
    size_t charstrings_at = at;
    at += fx_index_size(charstrings, FX_CFF_GLYPHS);
    size_t private_size = 6;
    size_t privates[2], subrs_at[2], fdarray_at = 0, fdselect_at = 0;
    int fds = cid ? 2 : 1;
    for (int fd = 0; fd < fds; ++fd) {
        privates[fd] = at;
        subrs_at[fd] = at + private_size;
        at = subrs_at[fd] + fx_index_size(subrs[fd], 3);
    }
    if (cid) {
        fdarray_at = at;
        at += 3 + 3 + 2 * 11;
        fdselect_at = at;
    }
    fx_bytes_t b = {0};
    fx_u8(&b, 1), fx_u8(&b, 0), fx_u8(&b, 4), fx_u8(&b, 4);
    fx_bytes_t names[1] = {{0}};
    fx_put(&names[0], name, sizeof name - 1);
    fx_index(&b, names, 1);
    fx_bytes_t top[1] = {{0}};
    fx_dict_int(&top[0], (uint32_t)charstrings_at), fx_u8(&top[0], 17);
    if (cid) {
        fx_dict_int(&top[0], (uint32_t)fdarray_at), fx_u8(&top[0], 12), fx_u8(&top[0], 36);
        fx_dict_int(&top[0], (uint32_t)fdselect_at), fx_u8(&top[0], 12), fx_u8(&top[0], 37);
        fx_dict_int(&top[0], 2), fx_u8(&top[0], 12), fx_u8(&top[0], 6);
    } else {
        fx_dict_int(&top[0], (uint32_t)private_size);
        fx_dict_int(&top[0], (uint32_t)privates[0]), fx_u8(&top[0], 18);
    }
    fx_index(&b, top, 1);
    fx_u16(&b, 0);
    fx_index(&b, gsubrs, 2);
    fx_index(&b, charstrings, FX_CFF_GLYPHS);
    for (int fd = 0; fd < fds; ++fd) {
        fx_dict_int(&b, (uint32_t)private_size), fx_u8(&b, 19);
        fx_index(&b, subrs[fd], 3);
    }
    if (!cid)
        for (unsigned i = 0; i < 3; ++i)
            free(subrs[1][i].bytes);
    if (cid) {
        fx_bytes_t dicts[2] = {{0}, {0}};
        for (int fd = 0; fd < 2; ++fd) {
            fx_dict_int(&dicts[fd], (uint32_t)private_size);
            fx_dict_int(&dicts[fd], (uint32_t)privates[fd]), fx_u8(&dicts[fd], 18);
        }
        fx_index(&b, dicts, 2);
        fx_u8(&b, 3), fx_u16(&b, 2);
        fx_u16(&b, 0), fx_u8(&b, 0), fx_u16(&b, 4), fx_u8(&b, 1), fx_u16(&b, FX_CFF_GLYPHS);
    }
    return b;
}

/* The CFF fixture face: 'a'.. map to glyphs 1.. */
static unsigned char *fx_opentype(int cid, size_t *length)
{
    fx_table_t tables[] = {
        {"CFF ", fx_cff(cid)}, {"cmap", fx_cmap(FX_CMAP4, 1, 0x48)},
        {"head", fx_head(0)}, {"hhea", fx_hhea(FX_CFF_GLYPHS)},
        {"hmtx", fx_hmtx(FX_CFF_GLYPHS, FX_CFF_GLYPHS)},
        {"maxp", fx_maxp(0x00005000, FX_CFF_GLYPHS)},
    };
    return fx_sfnt(0x4f54544f, tables, 6, length);
}

#endif /* RMGUI_TTF_FIXTURES_H */
