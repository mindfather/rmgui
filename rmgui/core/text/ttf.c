/* ttf.c — the native TrueType/OpenType face reader and glyph rasterizer
 * (ttf_internal.h).
 *
 * Every read is preceded by a check against the extent of the table it
 * belongs to, and those extents were checked against the file at
 * rmgui__ttf_init. Outlines stream from the font data straight into the
 * flattener, which emits the rasterizer's edges: the only scratch a glyph
 * needs is one heap block of edges, active edges and two scanlines.
 *
 * Coverage is stb_truetype 1.26's: the same curve flattening (0.35 pixel
 * flatness), edge orientation, edge sort, active edge order and signed-area
 * arithmetic, so every pixel of a well-formed glyph matches it bit for bit.
 * The differences are in what stb_truetype does not define: bounds, depth
 * and work limits, and composite glyph transforms, which follow the
 * TrueType specification (stb_truetype scales scaled components twice). */
#include "ttf_internal.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(__SSE2__)
#include <emmintrin.h>
#endif

/* ------------------------------------------------------------- reading */

static uint32_t rd16(const unsigned char *p)
{
    return (uint32_t)p[0] << 8 | p[1];
}

static uint32_t rd32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* The low 16 bits of `v` as a signed value. */
static int32_t sext16(uint32_t v)
{
    v &= 0xffffu;
    return (int32_t)v - (int32_t)((v & 0x8000u) << 1);
}

/* 1 when [offset, offset + size) lies within [0, end). */
static int fits(uint32_t end, uint32_t offset, uint32_t size)
{
    return offset <= end && size <= end - offset;
}

/* A table's extent in the file; empty when absent. */
typedef struct {
    uint32_t offset, end;
} span_t;

static span_t find_table(const unsigned char *data, uint32_t length,
                         uint32_t font, const char *tag)
{
    span_t none = {0, 0};
    uint32_t count = rd16(data + font + 4);
    for (uint32_t i = 0; i < count; ++i) {
        const unsigned char *record = data + font + 12 + 16 * i;
        if (memcmp(record, tag, 4) != 0)
            continue;
        uint32_t offset = rd32(record + 8), size = rd32(record + 12);
        if (!fits(length, offset, size))
            return none;
        return (span_t){offset, offset + size};
    }
    return none;
}

static uint32_t span_size(span_t span)
{
    return span.end - span.offset;
}

/* -------------------------------------------------------------- cmap */

static int cmap_valid(const unsigned char *data, uint32_t sub, uint32_t end,
                      uint32_t format)
{
    switch (format) {
    case 0:
        return fits(end, sub, 262);
    case 4: {
        if (!fits(end, sub, 14))
            return 0;
        uint32_t seg2 = rd16(data + sub + 6);
        return seg2 >= 2 && seg2 % 2 == 0 && fits(end, sub, 16 + 4 * seg2);
    }
    case 6:
        return fits(end, sub, 10) &&
               fits(end, sub, 10 + 2 * rd16(data + sub + 8));
    case 12:
    case 13:
        return fits(end, sub, 16) &&
               rd32(data + sub + 12) <= (end - sub - 16) / 12;
    default:
        return 0;
    }
}

/* Chooses the Unicode subtable: among the records stb_truetype accepts
 * (Microsoft BMP or full repertoire, any Unicode platform encoding), a valid
 * subtable of a supported format, full repertoire (12, 13) first, a later
 * record breaking ties as stb_truetype's last match does. */
static int cmap_init(rmgui_ttf_t *face, span_t cmap)
{
    const unsigned char *data = face->data;
    if (span_size(cmap) < 4)
        return 0;
    uint32_t records = rd16(data + cmap.offset + 2), best = 0;
    if (records > (span_size(cmap) - 4) / 8)
        records = (span_size(cmap) - 4) / 8;
    for (uint32_t i = 0; i < records; ++i) {
        const unsigned char *record = data + cmap.offset + 4 + 8 * i;
        uint32_t platform = rd16(record), encoding = rd16(record + 2);
        uint32_t offset = rd32(record + 4);
        if (!(platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10))))
            continue;
        if (!fits(span_size(cmap), offset, 2))
            continue;
        uint32_t sub = cmap.offset + offset, format = rd16(data + sub);
        uint32_t score = format == 12 || format == 13 ? 2 : 1;
        if (score >= best && cmap_valid(data, sub, cmap.end, format)) {
            best = score;
            face->cmap = sub;
            face->cmap_format = (uint16_t)format;
        }
    }
    face->cmap_end = cmap.end;
    return best != 0;
}

/* The cmap lookups below, given `next`, also set *next to the least
 * codepoint past `cp` that may map: their search takes the same path for
 * every codepoint up to the smallest bound of a branch it took toward lower
 * entries, so those codepoints map as `cp` does. This holds for any table
 * bytes. Plain lookups pass NULL; inlining drops the bookkeeping. */
static inline __attribute__((always_inline)) uint32_t
cmap4(const rmgui_ttf_t *face, uint32_t cp, uint32_t *next)
{
    const unsigned char *data = face->data;
    uint32_t sub = face->cmap, segments = rd16(data + sub + 6) / 2;
    uint32_t ends = sub + 14, starts = ends + 2 * segments + 2;
    uint32_t deltas = starts + 2 * segments, ranges = deltas + 2 * segments;
    if (next)
        *next = cp + 1;
    if (cp > 0xffffu) {
        if (next)
            *next = 0x110000u;
        return 0;
    }
    uint32_t lo = 0, hi = segments, bound = 0xffffu;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2, end = rd16(data + ends + 2 * mid);
        if (end < cp)
            lo = mid + 1;
        else {
            hi = mid;
            if (next)
                bound = end < bound ? end : bound;
        }
    }
    if (lo == segments) {
        if (next)
            *next = bound + 1;
        return 0;
    }
    uint32_t start = rd16(data + starts + 2 * lo);
    uint32_t delta = rd16(data + deltas + 2 * lo);
    uint32_t range = rd16(data + ranges + 2 * lo);
    if (cp < start) {
        if (next)
            *next = start <= bound ? start : bound + 1;
        return 0;
    }
    if (range == 0)
        return (cp + delta) & 0xffffu;
    uint32_t at = ranges + 2 * lo + range + 2 * (cp - start);
    if (!fits(face->cmap_end, at, 2))
        return 0;
    uint32_t glyph = rd16(data + at);
    return glyph != 0 ? (glyph + delta) & 0xffffu : 0;
}

static inline __attribute__((always_inline)) uint32_t
cmap12(const rmgui_ttf_t *face, uint32_t cp, uint32_t *next)
{
    const unsigned char *data = face->data;
    uint32_t sub = face->cmap, lo = 0, hi = rd32(data + sub + 12);
    uint32_t bound = 0x10ffffu;
    if (next)
        *next = cp + 1;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        const unsigned char *group = data + sub + 16 + 12 * mid;
        uint32_t first = rd32(group), last = rd32(group + 4);
        if (cp < first) {
            hi = mid;
            if (next)
                bound = first - 1 < bound ? first - 1 : bound;
        } else if (cp > last)
            lo = mid + 1;
        else
            return rd32(group + 8) + (face->cmap_format == 12 ? cp - first : 0);
    }
    if (next)
        *next = bound + 1;
    return 0;
}

uint32_t rmgui__ttf_glyph(const rmgui_ttf_t *face, uint32_t cp)
{
    const unsigned char *data = face->data;
    uint32_t sub = face->cmap, glyph = 0;
    switch (face->cmap_format) {
    case 0:
        glyph = cp < 256 ? data[sub + 6 + cp] : 0;
        break;
    case 4:
        glyph = cmap4(face, cp, NULL);
        break;
    case 6: {
        uint32_t first = rd16(data + sub + 6), count = rd16(data + sub + 8);
        if (cp >= first && cp - first < count)
            glyph = rd16(data + sub + 10 + 2 * (cp - first));
        break;
    }
    default:
        glyph = cmap12(face, cp, NULL);
        break;
    }
    return glyph < face->glyphs ? glyph : 0;
}

uint32_t rmgui__ttf_next(const rmgui_ttf_t *face, uint32_t *cp, uint32_t last)
{
    const unsigned char *data = face->data;
    uint32_t sub = face->cmap, c = *cp;
    while (c <= last) {
        uint32_t glyph, next = c + 1;
        switch (face->cmap_format) {
        case 0:
            glyph = c < 256 ? data[sub + 6 + c] : 0;
            if (c >= 256)
                next = last + 1;
            break;
        case 4:
            glyph = cmap4(face, c, &next);
            break;
        case 6: {
            uint32_t first = rd16(data + sub + 6), count = rd16(data + sub + 8);
            glyph = 0;
            if (c < first)
                next = first;
            else if (c - first >= count)
                next = last + 1;
            else
                glyph = rd16(data + sub + 10 + 2 * (c - first));
            break;
        }
        default:
            glyph = cmap12(face, c, &next);
            break;
        }
        if (glyph != 0 && glyph < face->glyphs) {
            *cp = c;
            return glyph;
        }
        c = next;
    }
    *cp = last + 1;
    return 0;
}

int rmgui__ttf_advance(const rmgui_ttf_t *face, uint32_t glyph)
{
    uint32_t i = glyph < face->metrics ? glyph : face->metrics - 1;
    return sext16(rd16(face->data + face->hmtx + 4 * i));
}

int rmgui__ttf_lsb(const rmgui_ttf_t *face, uint32_t glyph)
{
    uint32_t at = glyph < face->metrics
                      ? face->hmtx + 4 * glyph + 2
                      : face->hmtx + 4 * face->metrics + 2 * (glyph - face->metrics);
    if (glyph > 0xffffu || !fits(face->hmtx_end, at, 2))
        return 0;
    return sext16(rd16(face->data + at));
}

/* ----------------------------------------------------------- kerning */

/* Coverage index of `glyph` in the coverage table at `at`, or -1. */
static int32_t coverage(const rmgui_ttf_t *face, uint32_t at, uint32_t end,
                        uint32_t glyph)
{
    const unsigned char *data = face->data;
    if (!fits(end, at, 4))
        return -1;
    uint32_t format = rd16(data + at), count = rd16(data + at + 2);
    uint32_t size = format == 1 ? 2 : format == 2 ? 6 : 0;
    if (size == 0 || !fits(end, at + 4, count * size))
        return -1;
    uint32_t lo = 0, hi = count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        const unsigned char *item = data + at + 4 + size * mid;
        uint32_t first = rd16(item), last = format == 1 ? first : rd16(item + 2);
        if (glyph < first)
            hi = mid;
        else if (glyph > last)
            lo = mid + 1;
        else
            return format == 1 ? (int32_t)mid
                               : (int32_t)(rd16(item + 4) + glyph - first);
    }
    return -1;
}

/* Class of `glyph` in the class definition at `at`: 0 when unlisted, -1
 * for an unknown format. */
static int32_t glyph_class(const rmgui_ttf_t *face, uint32_t at, uint32_t end,
                           uint32_t glyph)
{
    const unsigned char *data = face->data;
    if (!fits(end, at, 4))
        return -1;
    uint32_t format = rd16(data + at);
    if (format == 1) {
        if (!fits(end, at, 6))
            return -1;
        uint32_t first = rd16(data + at + 2), count = rd16(data + at + 4);
        if (glyph < first || glyph - first >= count)
            return 0;
        uint32_t item = at + 6 + 2 * (glyph - first);
        return fits(end, item, 2) ? (int32_t)rd16(data + item) : -1;
    }
    if (format != 2)
        return -1;
    uint32_t count = rd16(data + at + 2), lo = 0, hi = count;
    if (!fits(end, at + 4, 6 * count))
        return -1;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        const unsigned char *range = data + at + 4 + 6 * mid;
        if (glyph < rd16(range))
            hi = mid;
        else if (glyph > rd16(range + 2))
            lo = mid + 1;
        else
            return (int32_t)rd16(range + 4);
    }
    return 0;
}

/* Bytes of a GPOS value record of `format`, and the offset of its
 * XAdvance (-1: none). */
static uint32_t value_size(uint32_t format)
{
    uint32_t bits = format & 0xffu, n = 0;
    for (; bits != 0; bits &= bits - 1)
        ++n;
    return 2 * n;
}

static int32_t advance_offset(uint32_t format)
{
    return format & 4u ? (int32_t)value_size(format & 3u) : -1;
}

enum { PAIR_UNCOVERED, PAIR_NONE, PAIR_FOUND, PAIR_STOP };

/* A pair adjustment subtable opened for the pairs starting with one
 * glyph: its pair set (format 1) or that glyph's class (format 2). */
typedef struct {
    uint32_t table, format, size, set, count, count2;
    int32_t advance, class1;
} pair_t;

/* Opens subtable `table` for `first`: PAIR_UNCOVERED when it does not
 * cover `first`, PAIR_STOP when it covers it but cannot be read
 * (stb_truetype gives up on the pair there, and so does this reader),
 * else PAIR_FOUND. */
static int pair_open(const rmgui_ttf_t *face, uint32_t table, uint32_t first,
                     pair_t *p)
{
    const unsigned char *data = face->data;
    uint32_t end = face->gpos_end;
    if (!fits(end, table, 10))
        return PAIR_UNCOVERED;
    int32_t index = coverage(face, table + rd16(data + table + 2), end, first);
    if (index < 0)
        return PAIR_UNCOVERED;
    uint32_t format1 = rd16(data + table + 4), format2 = rd16(data + table + 6);
    p->table = table;
    p->format = rd16(data + table);
    p->size = value_size(format1) + value_size(format2);
    p->advance = advance_offset(format1);
    if (p->format == 1) {
        uint32_t sets = rd16(data + table + 8);
        if ((uint32_t)index >= sets || !fits(end, table + 10, 2 * sets))
            return PAIR_STOP;
        p->set = table + rd16(data + table + 10 + 2 * (uint32_t)index);
        if (!fits(end, p->set, 2))
            return PAIR_STOP;
        p->count = rd16(data + p->set);
        return fits(end, p->set + 2, p->count * (2 + p->size)) ? PAIR_FOUND : PAIR_STOP;
    }
    if (p->format != 2 || !fits(end, table, 16))
        return PAIR_STOP;
    p->class1 = glyph_class(face, table + rd16(data + table + 8), end, first);
    p->count2 = rd16(data + table + 14);
    if (p->class1 < 0 || (uint32_t)p->class1 >= rd16(data + table + 12))
        return PAIR_STOP;
    return PAIR_FOUND;
}

/* The class of `second` in an opened format 2 subtable, -1 when unknown. */
static int32_t pair_class(const rmgui_ttf_t *face, uint32_t table, uint32_t second)
{
    return glyph_class(face, table + rd16(face->data + table + 10),
                       face->gpos_end, second);
}

/* The pair (first, second) in subtable `p` opened for `first`, `class2`
 * being second's class in a format 2 subtable: PAIR_FOUND with *value,
 * PAIR_NONE when a format 1 subtable lists no such pair, or PAIR_STOP. */
static int pair_find(const rmgui_ttf_t *face, const pair_t *p, uint32_t second,
                     int32_t class2, int *value)
{
    const unsigned char *data = face->data;
    if (p->format == 1) {
        uint32_t record = 2 + p->size, lo = 0, hi = p->count;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2;
            const unsigned char *pair = data + p->set + 2 + record * mid;
            uint32_t glyph = rd16(pair);
            if (second < glyph)
                hi = mid;
            else if (second > glyph)
                lo = mid + 1;
            else {
                *value = p->advance < 0 ? 0 : sext16(rd16(pair + 2 + p->advance));
                return PAIR_FOUND;
            }
        }
        return PAIR_NONE;
    }
    if (class2 < 0 || (uint32_t)class2 >= p->count2)
        return PAIR_STOP;
    if (p->advance < 0) {
        *value = 0;
        return PAIR_FOUND;
    }
    uint64_t at = (uint64_t)p->table + 16 + (uint32_t)p->advance +
        (uint64_t)p->size * ((uint64_t)(uint32_t)p->class1 * p->count2 + (uint32_t)class2);
    uint32_t end = face->gpos_end;
    if (at > end || end - at < 2)
        return PAIR_STOP;
    *value = sext16(rd16(data + at));
    return PAIR_FOUND;
}

/* The pair adjustment subtables, in lookup order: lookups of type 2, and
 * extension lookups (type 9) of type 2. */
typedef struct {
    uint32_t lookup, lookups;   /* lookup index, count */
    uint32_t at, type;          /* the current lookup */
    uint32_t sub, subs;         /* subtable index, count */
} pair_walk_t;

static int next_pair_table(const rmgui_ttf_t *face, pair_walk_t *walk,
                           uint32_t *table)
{
    const unsigned char *data = face->data;
    uint32_t end = face->gpos_end, list = face->gpos_lookups;
    for (;;) {
        while (walk->sub < walk->subs) {
            uint32_t at = walk->at + rd16(data + walk->at + 6 + 2 * walk->sub++);
            if (walk->type == 9) {
                if (!fits(end, at, 8) || rd16(data + at) != 1 ||
                    rd16(data + at + 2) != 2)
                    continue;
                uint32_t offset = rd32(data + at + 4);
                if (offset > end - at)
                    continue;
                at += offset;
            }
            *table = at;
            return 1;
        }
        if (walk->lookup >= walk->lookups)
            return 0;
        uint32_t at = list + rd16(data + list + 2 + 2 * walk->lookup++);
        walk->sub = walk->subs = 0;
        if (!fits(end, at, 6))
            continue;
        walk->type = rd16(data + at);
        if (walk->type != 2 && walk->type != 9)
            continue;
        walk->at = at;
        walk->subs = rd16(data + at + 4);
        if (!fits(end, at + 6, 2 * walk->subs))
            walk->subs = 0;
    }
}

/* The pair subtables in order: the ones cached at installation, then,
 * past RMGUI_TTF_PAIR_TABLES of them, the rest of the lookup list. */
typedef struct {
    unsigned index, walking;
    pair_walk_t walk;
} pair_iter_t;

static int pair_next(const rmgui_ttf_t *face, pair_iter_t *it, uint32_t *table)
{
    if (it->index < face->pair_count) {
        *table = face->pair_tables[it->index++];
        return 1;
    }
    if (!face->pair_more)
        return 0;
    if (!it->walking) {
        it->walking = 1;
        it->walk = (pair_walk_t){0, rd16(face->data + face->gpos_lookups), 0, 0, 0, 0};
        for (unsigned skip = face->pair_count; skip != 0; --skip)
            if (!next_pair_table(face, &it->walk, table))
                return 0;
    }
    return next_pair_table(face, &it->walk, table);
}

static int kern_table(const rmgui_ttf_t *face, uint32_t first, uint32_t second)
{
    const unsigned char *data = face->data;
    uint32_t key = first << 16 | second, lo = 0, hi = face->kern_count;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        uint32_t pair = rd32(data + face->kern_pairs + 6 * mid);
        if (key < pair)
            hi = mid;
        else if (key > pair)
            lo = mid + 1;
        else
            return sext16(rd16(data + face->kern_pairs + 6 * mid + 4));
    }
    return 0;
}

int rmgui__ttf_kern(const rmgui_ttf_t *face, uint32_t first, uint32_t second)
{
    if (face->gpos == 0)
        return face->kern_count ? kern_table(face, first, second) : 0;
    pair_iter_t it = {0, 0, {0, 0, 0, 0, 0, 0}};
    uint32_t table;
    while (pair_next(face, &it, &table)) {
        pair_t p;
        int value = 0, opened = pair_open(face, table, first, &p);
        if (opened == PAIR_UNCOVERED)
            continue;
        if (opened == PAIR_STOP)
            return 0;
        int32_t class2 = p.format == 2 ? pair_class(face, table, second) : 0;
        switch (pair_find(face, &p, second, class2, &value)) {
        case PAIR_FOUND:
            return value;
        case PAIR_STOP:
            return 0;
        default:
            break;
        }
    }
    return 0;
}

void rmgui__ttf_rows_init(rmgui_ttf_rows_t *rows, const rmgui_ttf_t *face,
                          const uint16_t *glyphs, unsigned n)
{
    rows->face = face;
    rows->glyphs = glyphs;
    rows->n = n < RMGUI_TTF_ROW_MAX ? n : RMGUI_TTF_ROW_MAX;
    for (unsigned t = 0; t < face->pair_count; ++t) {
        uint32_t table = face->pair_tables[t];
        int format2 = fits(face->gpos_end, table, 16) && rd16(face->data + table) == 2;
        for (unsigned i = 0; i < rows->n; ++i) {
            int32_t c = format2 ? pair_class(face, table, glyphs[i]) : 0;
            rows->classes[t][i] = c < 0 ? 0xffffu : (uint16_t)c;
        }
    }
}

void rmgui__ttf_row(const rmgui_ttf_rows_t *rows, uint32_t first, int *out)
{
    const rmgui_ttf_t *face = rows->face;
    unsigned n = rows->n, left = n;
    unsigned char decided[RMGUI_TTF_ROW_MAX];
    for (unsigned i = 0; i < n; ++i) {
        out[i] = 0;
        decided[i] = 0;
    }
    if (face->gpos == 0) {
        if (face->kern_count)
            for (unsigned i = 0; i < n; ++i)
                out[i] = kern_table(face, first, rows->glyphs[i]);
        return;
    }
    pair_iter_t it = {0, 0, {0, 0, 0, 0, 0, 0}};
    uint32_t table;
    while (left != 0 && pair_next(face, &it, &table)) {
        unsigned t = it.index - 1;
        pair_t p;
        int opened = pair_open(face, table, first, &p);
        if (opened == PAIR_UNCOVERED)
            continue;
        if (opened == PAIR_STOP)
            return;
        for (unsigned i = 0; i < n; ++i) {
            if (decided[i])
                continue;
            int32_t class2 = 0;
            if (p.format == 2) {
                class2 = it.walking ? pair_class(face, table, rows->glyphs[i])
                                    : rows->classes[t][i];
                if (!it.walking && class2 == 0xffff)
                    class2 = -1;
            }
            int found = pair_find(face, &p, rows->glyphs[i], class2, &out[i]);
            if (found != PAIR_NONE) {
                if (found == PAIR_STOP)
                    out[i] = 0;
                decided[i] = 1;
                --left;
            }
        }
    }
}

int rmgui__ttf_may_kern(const rmgui_ttf_t *face, uint32_t first)
{
    if (face->gpos == 0) {
        if (face->kern_count == 0)
            return 0;
        uint32_t lo = 0, hi = face->kern_count;
        while (lo < hi) {
            uint32_t mid = lo + (hi - lo) / 2;
            if (rd16(face->data + face->kern_pairs + 6 * mid) < first)
                lo = mid + 1;
            else
                hi = mid;
        }
        return lo < face->kern_count &&
               rd16(face->data + face->kern_pairs + 6 * lo) == first;
    }
    pair_iter_t it = {0, 0, {0, 0, 0, 0, 0, 0}};
    uint32_t table;
    while (pair_next(face, &it, &table))
        if (fits(face->gpos_end, table, 4) &&
            coverage(face, table + rd16(face->data + table + 2),
                     face->gpos_end, first) >= 0)
            return 1;
    return 0;
}

/* GPOS kerning when the table has a pair adjustment subtable, else the
 * first kern subtable when it is horizontal format 0 (as stb_truetype).
 * The first pair subtables are cached in lookup order. */
static void kern_init(rmgui_ttf_t *face, span_t gpos, span_t kern)
{
    const unsigned char *data = face->data;
    if (span_size(gpos) >= 10 && rd16(data + gpos.offset) == 1 &&
        rd16(data + gpos.offset + 2) <= 1) {
        uint32_t list = gpos.offset + rd16(data + gpos.offset + 8);
        if (fits(gpos.end, list, 2) &&
            fits(gpos.end, list + 2, 2 * rd16(data + list))) {
            face->gpos = gpos.offset;
            face->gpos_end = gpos.end;
            face->gpos_lookups = list;
            pair_walk_t walk = {0, rd16(data + list), 0, 0, 0, 0};
            uint32_t table;
            while (next_pair_table(face, &walk, &table)) {
                if (face->pair_count == RMGUI_TTF_PAIR_TABLES) {
                    face->pair_more = 1;
                    break;
                }
                face->pair_tables[face->pair_count++] = table;
            }
            if (face->pair_count != 0)
                return;
            face->gpos = face->gpos_end = face->gpos_lookups = 0;
        }
    }
    if (span_size(kern) >= 18 && rd16(data + kern.offset + 2) >= 1 &&
        rd16(data + kern.offset + 8) == 1) {
        uint32_t count = rd16(data + kern.offset + 10);
        uint32_t room = (span_size(kern) - 18) / 6;
        face->kern_pairs = kern.offset + 18;
        face->kern_count = count < room ? count : room;
    }
}

/* --------------------------------------------------------------- CFF */

/* A cursor over data[cursor, end); reads past `end` yield 0. */
typedef struct {
    const unsigned char *data;
    uint32_t start, cursor, end;
} buf_t;

static uint32_t buf_u8(buf_t *b)
{
    return b->cursor < b->end ? b->data[b->cursor++] : 0;
}

static uint32_t buf_peek(const buf_t *b)
{
    return b->cursor < b->end ? b->data[b->cursor] : 0;
}

static uint32_t buf_un(buf_t *b, uint32_t n)
{
    uint32_t v = 0;
    for (uint32_t i = 0; i < n; ++i)
        v = v << 8 | buf_u8(b);
    return v;
}

static void buf_seek(buf_t *b, uint32_t offset)
{
    b->cursor = offset <= b->end - b->start ? b->start + offset : b->end;
}

static void buf_skip(buf_t *b, uint32_t n)
{
    b->cursor = n <= b->end - b->cursor ? b->cursor + n : b->end;
}

static buf_t buf_range(const buf_t *b, uint32_t offset, uint32_t size)
{
    buf_t r = {b->data, b->start, b->start, b->start};
    if (fits(b->end - b->start, offset, size)) {
        r.start = r.cursor = b->start + offset;
        r.end = r.start + size;
    }
    return r;
}

/* Reads a CFF INDEX at b's cursor and moves past it; count 0 when it is
 * not well formed. */
static rmgui_ttf_index_t index_read(buf_t *b)
{
    rmgui_ttf_index_t index = {0, 0, 0, 0, 0};
    uint32_t count = buf_un(b, 2);
    if (count == 0)
        return index;
    uint32_t size = buf_u8(b);
    if (size < 1 || size > 4 || !fits(b->end, b->cursor, (count + 1) * size)) {
        b->cursor = b->end;
        return index;
    }
    uint32_t offsets = b->cursor;
    buf_skip(b, count * size);
    uint32_t last = buf_un(b, size);
    uint32_t base = b->cursor - 1;
    if (last < 1 || !fits(b->end, base, last)) {
        b->cursor = b->end;
        return index;
    }
    b->cursor = base + last;
    index.offsets = offsets;
    index.base = base;
    index.end = base + last;
    index.count = count;
    index.size = (uint8_t)size;
    return index;
}

/* Object `i` of `index`; empty when absent or malformed. */
static buf_t index_get(const unsigned char *data, const rmgui_ttf_index_t *index,
                       uint32_t i)
{
    buf_t r = {data, 0, 0, 0};
    if (i >= index->count)
        return r;
    buf_t offsets = {data, index->offsets + i * index->size,
                     index->offsets + i * index->size, index->base + 1};
    uint32_t start = buf_un(&offsets, index->size);
    uint32_t end = buf_un(&offsets, index->size);
    if (start < 1 || start > end || end > index->end - index->base)
        return r;
    r.start = r.cursor = index->base + start;
    r.end = index->base + end;
    return r;
}

static uint32_t cff_int(buf_t *b)
{
    uint32_t b0 = buf_u8(b);
    if (b0 >= 32 && b0 <= 246)
        return b0 - 139;
    if (b0 >= 247 && b0 <= 250)
        return (b0 - 247) * 256 + buf_u8(b) + 108;
    if (b0 >= 251 && b0 <= 254)
        return (uint32_t)-(int32_t)((b0 - 251) * 256 + buf_u8(b) + 108);
    if (b0 == 28)
        return buf_un(b, 2);
    if (b0 == 29)
        return buf_un(b, 4);
    return 0;
}

static void cff_skip_operand(buf_t *b)
{
    if (buf_peek(b) == 30) {
        buf_skip(b, 1);
        while (b->cursor < b->end) {
            uint32_t v = buf_u8(b);
            if ((v & 0xf) == 0xf || (v >> 4) == 0xf)
                break;
        }
    } else
        cff_int(b);
}

/* The first `count` integer operands of DICT operator `key` into out[]. */
static void dict_ints(buf_t dict, uint32_t key, uint32_t count, uint32_t *out)
{
    dict.cursor = dict.start;
    while (dict.cursor < dict.end) {
        uint32_t start = dict.cursor;
        while (buf_peek(&dict) >= 28)
            cff_skip_operand(&dict);
        uint32_t end = dict.cursor;
        uint32_t op = buf_u8(&dict);
        if (op == 12)
            op = buf_u8(&dict) | 0x100;
        if (op == key) {
            buf_t operands = {dict.data, start, start, end};
            for (uint32_t i = 0; i < count && operands.cursor < operands.end; ++i)
                out[i] = cff_int(&operands);
            return;
        }
    }
}

/* The local subroutines of the font DICT `dict`. */
static rmgui_ttf_index_t cff_subrs(const buf_t *cff, buf_t dict)
{
    rmgui_ttf_index_t none = {0, 0, 0, 0, 0};
    uint32_t private_dict[2] = {0, 0}, subrs = 0;
    dict_ints(dict, 18, 2, private_dict);
    if (private_dict[0] == 0 || private_dict[1] == 0)
        return none;
    buf_t pdict = buf_range(cff, private_dict[1], private_dict[0]);
    dict_ints(pdict, 19, 1, &subrs);
    if (subrs == 0 || pdict.end == pdict.start)
        return none;
    buf_t b = *cff;
    if (subrs > b.end - pdict.start)
        return none;
    b.cursor = pdict.start + subrs;
    return index_read(&b);
}

static int cff_init(rmgui_ttf_t *face, span_t table)
{
    if (span_size(table) < 4)
        return 0;
    buf_t cff = {face->data, table.offset, table.offset, table.end};
    buf_t b = cff;
    buf_skip(&b, 2);
    buf_seek(&b, buf_u8(&b));
    index_read(&b);                                 /* names */
    rmgui_ttf_index_t tops = index_read(&b);
    buf_t top = index_get(face->data, &tops, 0);
    index_read(&b);                                 /* strings */
    face->gsubrs = index_read(&b);
    uint32_t charstrings = 0, type = 2, fdarray = 0, fdselect = 0;
    dict_ints(top, 17, 1, &charstrings);
    dict_ints(top, 0x100 | 6, 1, &type);
    dict_ints(top, 0x100 | 36, 1, &fdarray);
    dict_ints(top, 0x100 | 37, 1, &fdselect);
    face->subrs = cff_subrs(&cff, top);
    if (type != 2 || charstrings == 0 || charstrings >= span_size(table))
        return 0;
    if (fdarray != 0) {
        if (fdselect == 0 || fdarray >= span_size(table) ||
            fdselect >= span_size(table))
            return 0;
        b.cursor = table.offset + fdarray;
        face->fonts = index_read(&b);
        face->fdselect = table.offset + fdselect;
    }
    b.cursor = table.offset + charstrings;
    face->charstrings = index_read(&b);
    if (face->charstrings.count == 0)
        return 0;
    face->cff = 1;
    face->cff_start = table.offset;
    face->cff_end = table.end;
    return 1;
}

/* ------------------------------------------------------------ outlines */

typedef struct {
    float x0, y0, x1, y1;
    int invert;
} edge_t;

typedef struct {
    float fx, fdx, fdy, direction, sy, ey;
} active_t;

/* Outline work per glyph: flattening steps and outline operations. */
#define OUTLINE_WORK RMGUI_TTF_OUTLINE_WORK
#define COMPOSITE_DEPTH 8
#define CHARSTRING_WORK (1u << 20)

/* How a sink holds its edges: SINK_GROW starts in the caller's stack block
 * and grows onto the heap; SINK_FIXED keeps to the caller's block, and once
 * that is full (or absent) only counts the rest and marks `overflow`. A
 * glyph whose outline turns out empty (a charstring failing before endchar)
 * then still draws blank; any other overflowed glyph is refused, and the
 * count says how much block it needed. */
enum { SINK_GROW, SINK_FIXED };

/* The flattener: stb_truetype's FlattenCurves and the edge construction of
 * its rasterize, fused. Points are in font units, y up; an edge from the
 * previous point to the new one is emitted unless both share y. The edge
 * closing a contour comes first among the contour's edges, as in
 * stb_truetype's edge list. Edges fill `block` as `mode` says. */
typedef struct {
    edge_t *edges;              /* NULL once a fixed block overflowed */
    uint32_t count, capacity;
    unsigned char *block;
    size_t size;
    int mode, heap, overflow;
    float scale, flat2;
    float vx, vy;               /* the last vertex: where curves start */
    float px, py;               /* the last point */
    float sx, sy;               /* the last point in pixels, y down */
    float fx, fy, fsx, fsy;     /* the contour's first point */
    uint32_t contour;           /* the contour's first edge */
    uint32_t work;
    int open, contours, failed;
} sink_t;

static void sink_fail(sink_t *s)
{
    s->failed = 1;
    s->work = 0;
}

static int sink_spend(sink_t *s)
{
    if (s->work == 0) {
        s->failed = 1;
        return 0;
    }
    --s->work;
    return 1;
}

/* Makes `block` at least `size` bytes, keeping the edges; 0 on failure.
 * Only a growing sink allocates. */
static int sink_reserve(sink_t *s, size_t size)
{
    if (size <= s->size)
        return 1;
    if (s->mode != SINK_GROW) {
        sink_fail(s);
        return 0;
    }
    unsigned char *block = malloc(size);
    if (block == NULL) {
        sink_fail(s);
        return 0;
    }
    memcpy(block, s->block, s->count * sizeof *s->edges);
    if (s->heap)
        free(s->block);
    s->block = block;
    s->size = size;
    s->heap = 1;
    s->edges = (edge_t *)(void *)block;
    s->capacity = (uint32_t)(size / sizeof *s->edges);
    return 1;
}

/* Grows the edges up to RMGUI_TTF_EDGES_MAX; 0 past it. A fixed block
 * cannot grow: the sink counts on without storing. */
static int sink_grow(sink_t *s)
{
    if (s->count >= RMGUI_TTF_EDGES_MAX) {
        sink_fail(s);
        return 0;
    }
    if (s->mode == SINK_FIXED) {
        s->overflow = 1;
        s->edges = NULL;
        s->capacity = RMGUI_TTF_EDGES_MAX;
        return 1;
    }
    size_t size = s->size * 2, most = RMGUI_TTF_EDGES_MAX * sizeof *s->edges;
    if (!sink_reserve(s, size < most ? size : most))
        return 0;
    if (s->capacity > RMGUI_TTF_EDGES_MAX)
        s->capacity = RMGUI_TTF_EDGES_MAX;
    return 1;
}

/* Room for one more edge. */
static inline int sink_room(sink_t *s)
{
    return s->count < s->capacity || sink_grow(s);
}

/* The edge from point (x0 y0) to (x1 y1), font-unit y given for the
 * orientation test. */
static edge_t sink_edge(float sx0, float sy0, float y0, float sx1, float sy1,
                        float y1)
{
    edge_t e;
    if (y0 > y1) {
        e.x0 = sx0, e.y0 = sy0, e.x1 = sx1, e.y1 = sy1, e.invert = 1;
    } else {
        e.x0 = sx1, e.y0 = sy1, e.x1 = sx0, e.y1 = sy0, e.invert = 0;
    }
    return e;
}

static void sink_point(sink_t *s, float x, float y)
{
    float sx = x * s->scale + 0.0f, sy = y * -s->scale + 0.0f;
    if (y != s->py && sink_room(s)) {
        if (s->edges != NULL)
            s->edges[s->count] = sink_edge(s->sx, s->sy, s->py, sx, sy, y);
        ++s->count;
    }
    s->px = x, s->py = y, s->sx = sx, s->sy = sy;
}

static void sink_close(sink_t *s)
{
    if (!s->open)
        return;
    s->open = 0;
    if (s->fy == s->py || !sink_room(s))
        return;
    if (s->edges != NULL) {
        memmove(s->edges + s->contour + 1, s->edges + s->contour,
                (s->count - s->contour) * sizeof *s->edges);
        s->edges[s->contour] =
            sink_edge(s->sx, s->sy, s->py, s->fsx, s->fsy, s->fy);
    }
    ++s->count;
}

static void sink_move(sink_t *s, float x, float y)
{
    if (!sink_spend(s))
        return;
    sink_close(s);
    s->open = 1;
    ++s->contours;
    s->contour = s->count;
    s->vx = s->px = s->fx = x;
    s->vy = s->py = s->fy = y;
    s->sx = s->fsx = x * s->scale + 0.0f;
    s->sy = s->fsy = y * -s->scale + 0.0f;
}

/* Drawing before any move starts a contour at the pen, as a charstring
 * interpreter implies one. */
static int sink_begin(sink_t *s)
{
    if (!s->open && !s->failed)
        sink_move(s, s->vx, s->vy);
    return !s->failed && sink_spend(s);
}

static void sink_line(sink_t *s, float x, float y)
{
    if (!sink_begin(s))
        return;
    sink_point(s, x, y);
    s->vx = x, s->vy = y;
}

static void tess_quad(sink_t *s, float x0, float y0, float x1, float y1,
                      float x2, float y2, int n)
{
    float mx = (x0 + 2 * x1 + x2) / 4;
    float my = (y0 + 2 * y1 + y2) / 4;
    float dx = (x0 + x2) / 2 - mx;
    float dy = (y0 + y2) / 2 - my;
    if (n > 16 || !sink_spend(s))
        return;
    if (dx * dx + dy * dy > s->flat2) {
        tess_quad(s, x0, y0, (x0 + x1) / 2.0f, (y0 + y1) / 2.0f, mx, my, n + 1);
        tess_quad(s, mx, my, (x1 + x2) / 2.0f, (y1 + y2) / 2.0f, x2, y2, n + 1);
    } else
        sink_point(s, x2, y2);
}

static void tess_cubic(sink_t *s, float x0, float y0, float x1, float y1,
                       float x2, float y2, float x3, float y3, int n)
{
    float dx0 = x1 - x0, dy0 = y1 - y0;
    float dx1 = x2 - x1, dy1 = y2 - y1;
    float dx2 = x3 - x2, dy2 = y3 - y2;
    float dx = x3 - x0, dy = y3 - y0;
    float longlen = (float)(sqrt(dx0 * dx0 + dy0 * dy0) +
                            sqrt(dx1 * dx1 + dy1 * dy1) +
                            sqrt(dx2 * dx2 + dy2 * dy2));
    float shortlen = (float)sqrt(dx * dx + dy * dy);
    float flatness = longlen * longlen - shortlen * shortlen;
    if (n > 16 || !sink_spend(s))
        return;
    if (flatness > s->flat2) {
        float x01 = (x0 + x1) / 2, y01 = (y0 + y1) / 2;
        float x12 = (x1 + x2) / 2, y12 = (y1 + y2) / 2;
        float x23 = (x2 + x3) / 2, y23 = (y2 + y3) / 2;
        float xa = (x01 + x12) / 2, ya = (y01 + y12) / 2;
        float xb = (x12 + x23) / 2, yb = (y12 + y23) / 2;
        float mx = (xa + xb) / 2, my = (ya + yb) / 2;
        tess_cubic(s, x0, y0, x01, y01, xa, ya, mx, my, n + 1);
        tess_cubic(s, mx, my, xb, yb, x23, y23, x3, y3, n + 1);
    } else
        sink_point(s, x3, y3);
}

static void sink_quad(sink_t *s, float cx, float cy, float x, float y)
{
    if (!sink_begin(s))
        return;
    tess_quad(s, s->vx, s->vy, cx, cy, x, y, 0);
    s->vx = x, s->vy = y;
}

static void sink_cubic(sink_t *s, float cx0, float cy0, float cx1, float cy1,
                       float x, float y)
{
    if (!sink_begin(s))
        return;
    tess_cubic(s, s->vx, s->vy, cx0, cy0, cx1, cy1, x, y, 0);
    s->vx = x, s->vy = y;
}

/* --- TrueType glyf outlines --- */

/* A composite component's placement: x' = a x + c y + e, y' = b x + d y + f. */
typedef struct {
    float a, b, c, d, e, f;
} xform_t;

/* The walk of a glyph and its components. While every placement on the
 * stack is a translation (the common composite), their sum (ox, oy) is
 * added in integers, exactly as the chain of float translations would;
 * otherwise `general` is set and the stack applies innermost first. */
typedef struct {
    const rmgui_ttf_t *face;
    sink_t *sink;
    xform_t xf[COMPOSITE_DEPTH];
    int depth, general;
    int32_t ox, oy;
} glyf_walk_t;

enum { V_MOVE, V_LINE, V_CURVE };

/* Emits one stb_truetype vertex given in the component's own units. */
static void glyf_vertex(glyf_walk_t *w, int type, int32_t ix, int32_t iy,
                        int32_t icx, int32_t icy)
{
    float x, y, cx, cy;
    if (!w->general) {
        x = (float)(ix + w->ox), y = (float)(iy + w->oy);
        cx = (float)(icx + w->ox), cy = (float)(icy + w->oy);
    } else {
        x = (float)ix, y = (float)iy, cx = (float)icx, cy = (float)icy;
        for (int k = w->depth - 1; k >= 0; --k) {
            const xform_t *t = &w->xf[k];
            float nx = t->a * x + t->c * y + t->e, ny = t->b * x + t->d * y + t->f;
            float ncx = t->a * cx + t->c * cy + t->e, ncy = t->b * cx + t->d * cy + t->f;
            x = nx, y = ny, cx = ncx, cy = ncy;
        }
    }
    if (type == V_MOVE)
        sink_move(w->sink, x, y);
    else if (type == V_LINE)
        sink_line(w->sink, x, y);
    else
        sink_quad(w->sink, cx, cy, x, y);
}

/* floor(v / 2), as stb_truetype's arithmetic shift. */
static int32_t half(int32_t v)
{
    return v >= 0 ? v / 2 : -((1 - v) / 2);
}

/* The bytes of `glyph` in glyf: 1 with [*start, *end), or 0 when it has
 * none. */
static int glyf_range(const rmgui_ttf_t *face, uint32_t glyph, uint32_t *start,
                      uint32_t *end)
{
    if (face->cff || glyph >= face->loca_glyphs)
        return 0;
    const unsigned char *loca = face->data + face->loca;
    uint32_t a, b;
    if (face->loca_long) {
        a = rd32(loca + 4 * glyph);
        b = rd32(loca + 4 * glyph + 4);
    } else {
        a = rd16(loca + 2 * glyph) * 2;
        b = rd16(loca + 2 * glyph + 2) * 2;
    }
    if (a >= b || !fits(face->glyf_end - face->glyf, a, b - a))
        return 0;
    *start = face->glyf + a;
    *end = face->glyf + b;
    return 1;
}

static void glyf_close(glyf_walk_t *w, int was_off, int start_off, int32_t sx,
                       int32_t sy, int32_t scx, int32_t scy, int32_t cx,
                       int32_t cy)
{
    if (start_off) {
        if (was_off)
            glyf_vertex(w, V_CURVE, half(cx + scx), half(cy + scy), cx, cy);
        glyf_vertex(w, V_CURVE, sx, sy, scx, scy);
    } else if (was_off)
        glyf_vertex(w, V_CURVE, sx, sy, cx, cy);
    else
        glyf_vertex(w, V_LINE, sx, sy, 0, 0);
}

/* A simple glyph's points, one at a time, from its three streams: the flags
 * (a flag with bit 3 covers one more point per count in the byte after it)
 * and the x and y deltas, whose sizes the flags give. Coordinates are the
 * running sums cut to 16 bits, as stb_truetype stores them. Decoding needs
 * no storage, so a glyph of any size draws without allocating. */
typedef struct {
    const unsigned char *flags, *xs, *ys;
    uint32_t flag, left;        /* the current flag, the points it still covers */
    int32_t vx, vy;             /* the running sums */
} gpoints_t;

static void gpoints_next(gpoints_t *p, uint32_t *flag, int32_t *x, int32_t *y)
{
    if (p->left == 0) {
        p->flag = *p->flags++;
        p->left = 1;
        if (p->flag & 8)
            p->left += *p->flags++;
    }
    --p->left;
    uint32_t f = p->flag;
    if (f & 2) {
        int32_t d = *p->xs++;
        p->vx += f & 16 ? d : -d;
    } else if (!(f & 16)) {
        p->vx += sext16(rd16(p->xs));
        p->xs += 2;
    }
    if (f & 4) {
        int32_t d = *p->ys++;
        p->vy += f & 32 ? d : -d;
    } else if (!(f & 32)) {
        p->vy += sext16(rd16(p->ys));
        p->ys += 2;
    }
    *flag = f;
    *x = sext16((uint32_t)p->vx);
    *y = sext16((uint32_t)p->vy);
}

/* A simple glyph's contours as stb_truetype's vertices: contours start on
 * their first on-curve point (or the midpoint of two leading off-curve
 * points), and consecutive off-curve points imply on-curve midpoints. */
static void glyf_simple(glyf_walk_t *w, uint32_t start, uint32_t end,
                        uint32_t contours)
{
    const unsigned char *data = w->face->data;
    uint32_t ends = start + 10;
    if (!fits(end, ends, 2 * contours + 2))
        return;
    uint32_t n = 0;
    for (uint32_t c = 0; c < contours; ++c) {
        uint32_t last = rd16(data + ends + 2 * c);
        if (last + 1 <= n)
            return;     /* contour ends must increase */
        n = last + 1;
    }
    uint32_t at = ends + 2 * contours + 2;
    if (!fits(end, at, rd16(data + at - 2)))
        return;
    at += rd16(data + at - 2);      /* instructions */
    /* Flags, sizing the coordinate streams before reading any of them. */
    uint32_t flags_at = at, xsize = 0, ysize = 0;
    for (uint32_t i = 0; i < n;) {
        if (at >= end)
            return;
        uint32_t f = data[at++], run = 1;
        if (f & 8) {
            if (at >= end)
                return;
            run += data[at++];
        }
        if (run > n - i)
            run = n - i;
        xsize += run * (f & 2 ? 1u : f & 16 ? 0u : 2u);
        ysize += run * (f & 4 ? 1u : f & 32 ? 0u : 2u);
        i += run;
    }
    if (!fits(end, at, xsize) || !fits(end, at + xsize, ysize))
        return;
    gpoints_t pts = {data + flags_at, data + at, data + at + xsize, 0, 0, 0, 0};
    int32_t sx = 0, sy = 0, cx = 0, cy = 0, scx = 0, scy = 0;
    int was_off = 0, start_off = 0;
    uint32_t next_move = 0, contour = 0;
    for (uint32_t i = 0; i < n; ++i) {
        uint32_t f;
        int32_t x, y;
        gpoints_next(&pts, &f, &x, &y);
        if (i == next_move) {
            if (i != 0)
                glyf_close(w, was_off, start_off, sx, sy, scx, scy, cx, cy);
            uint32_t last = rd16(data + ends + 2 * contour);
            start_off = !(f & 1);
            if (start_off) {
                scx = x, scy = y;
                if (i == last) {
                    sx = x, sy = y;
                } else {
                    /* The contour's second point decides where it starts. */
                    gpoints_t ahead = pts;
                    uint32_t nf;
                    int32_t nx, ny;
                    gpoints_next(&ahead, &nf, &nx, &ny);
                    if (!(nf & 1)) {
                        sx = half(x + nx);
                        sy = half(y + ny);
                    } else {
                        sx = nx, sy = ny;
                        pts = ahead;
                        ++i;
                    }
                }
            } else {
                sx = x, sy = y;
            }
            glyf_vertex(w, V_MOVE, sx, sy, 0, 0);
            was_off = 0;
            next_move = last + 1;
            ++contour;
        } else if (!(f & 1)) {
            if (was_off)
                glyf_vertex(w, V_CURVE, half(cx + x), half(cy + y), cx, cy);
            cx = x, cy = y;
            was_off = 1;
        } else {
            if (was_off)
                glyf_vertex(w, V_CURVE, x, y, cx, cy);
            else
                glyf_vertex(w, V_LINE, x, y, 0, 0);
            was_off = 0;
        }
        if (w->sink->failed)
            return;
    }
    glyf_close(w, was_off, start_off, sx, sy, scx, scy, cx, cy);
}

static void glyf_outline(glyf_walk_t *w, uint32_t glyph);

/* A composite glyph: each component's outline placed by its transform.
 * Offsets are unscaled unless SCALED_COMPONENT_OFFSET alone asks otherwise;
 * point-matched placement is not supported (the component stays at its
 * own origin). */
static void glyf_composite(glyf_walk_t *w, uint32_t at, uint32_t end)
{
    const unsigned char *data = w->face->data;
    uint32_t flags;
    do {
        if (!fits(end, at, 4) || !sink_spend(w->sink))
            return;
        flags = rd16(data + at);
        uint32_t glyph = rd16(data + at + 2);
        at += 4;
        xform_t t = {1, 0, 0, 1, 0, 0};
        int32_t ox = 0, oy = 0;
        uint32_t args = flags & 1 ? 4 : 2;
        if (!fits(end, at, args))
            return;
        if (flags & 2) {
            if (flags & 1) {
                ox = sext16(rd16(data + at));
                oy = sext16(rd16(data + at + 2));
            } else {
                ox = (int8_t)data[at];
                oy = (int8_t)data[at + 1];
            }
        }
        t.e = (float)ox, t.f = (float)oy;
        at += args;
        uint32_t scales = flags & 8 ? 1 : flags & 0x40 ? 2 : flags & 0x80 ? 4 : 0;
        if (!fits(end, at, 2 * scales))
            return;
        if (scales == 1) {
            t.a = t.d = (float)sext16(rd16(data + at)) / 16384.0f;
        } else if (scales == 2) {
            t.a = (float)sext16(rd16(data + at)) / 16384.0f;
            t.d = (float)sext16(rd16(data + at + 2)) / 16384.0f;
        } else if (scales == 4) {
            t.a = (float)sext16(rd16(data + at)) / 16384.0f;
            t.b = (float)sext16(rd16(data + at + 2)) / 16384.0f;
            t.c = (float)sext16(rd16(data + at + 4)) / 16384.0f;
            t.d = (float)sext16(rd16(data + at + 6)) / 16384.0f;
        }
        at += 2 * scales;
        if ((flags & 0x800) && !(flags & 0x1000) && scales != 0) {
            float e = t.a * t.e + t.c * t.f, f = t.b * t.e + t.d * t.f;
            t.e = e, t.f = f;
        }
        if (w->depth >= COMPOSITE_DEPTH)
            return;
        int general = w->general;
        int32_t saved_x = w->ox, saved_y = w->oy;
        if (t.a == 1 && t.b == 0 && t.c == 0 && t.d == 1)
            w->ox += ox, w->oy += oy;
        else
            w->general = 1;
        w->xf[w->depth++] = t;
        glyf_outline(w, glyph);
        --w->depth;
        w->general = general;
        w->ox = saved_x, w->oy = saved_y;
        if (w->sink->failed)
            return;
    } while (flags & 0x20);
}

static void glyf_outline(glyf_walk_t *w, uint32_t glyph)
{
    uint32_t start, end;
    if (!glyf_range(w->face, glyph, &start, &end) || end - start < 10)
        return;
    int32_t contours = sext16(rd16(w->face->data + start));
    if (contours > 0)
        glyf_simple(w, start, end, (uint32_t)contours);
    else if (contours < 0)
        glyf_composite(w, start + 10, end);
}

/* --- CFF Type 2 charstrings --- */

typedef struct {
    sink_t *sink;               /* NULL: track the box only */
    int started;
    int32_t min_x, max_x, min_y, max_y;
    float first_x, first_y, x, y;
} cs_t;

/* The pen as stb_truetype stores a vertex: truncated to an integer. */
static int32_t cs_int(float v)
{
    if (v > 16777216.0f)
        v = 16777216.0f;
    if (v < -16777216.0f)
        v = -16777216.0f;
    return (int32_t)v;
}

static void cs_track(cs_t *c, int32_t x, int32_t y)
{
    if (x > c->max_x || !c->started) c->max_x = x;
    if (y > c->max_y || !c->started) c->max_y = y;
    if (x < c->min_x || !c->started) c->min_x = x;
    if (y < c->min_y || !c->started) c->min_y = y;
    c->started = 1;
}

static void cs_vertex(cs_t *c, int type, float fx, float fy, float fcx0,
                      float fcy0, float fcx1, float fcy1)
{
    int32_t x = cs_int(fx), y = cs_int(fy);
    if (c->sink == NULL) {
        cs_track(c, x, y);
        if (type == 3) {
            cs_track(c, cs_int(fcx0), cs_int(fcy0));
            cs_track(c, cs_int(fcx1), cs_int(fcy1));
        }
        return;
    }
    if (type == V_MOVE)
        sink_move(c->sink, (float)x, (float)y);
    else if (type == V_LINE)
        sink_line(c->sink, (float)x, (float)y);
    else
        sink_cubic(c->sink, (float)cs_int(fcx0), (float)cs_int(fcy0),
                   (float)cs_int(fcx1), (float)cs_int(fcy1), (float)x, (float)y);
}

static void cs_close(cs_t *c)
{
    if (c->first_x != c->x || c->first_y != c->y)
        cs_vertex(c, V_LINE, c->first_x, c->first_y, 0, 0, 0, 0);
}

static void cs_move(cs_t *c, float dx, float dy)
{
    cs_close(c);
    c->first_x = c->x = c->x + dx;
    c->first_y = c->y = c->y + dy;
    cs_vertex(c, V_MOVE, c->x, c->y, 0, 0, 0, 0);
}

static void cs_line(cs_t *c, float dx, float dy)
{
    c->x += dx;
    c->y += dy;
    cs_vertex(c, V_LINE, c->x, c->y, 0, 0, 0, 0);
}

static void cs_curve(cs_t *c, float dx1, float dy1, float dx2, float dy2,
                     float dx3, float dy3)
{
    float cx1 = c->x + dx1, cy1 = c->y + dy1;
    float cx2 = cx1 + dx2, cy2 = cy1 + dy2;
    c->x = cx2 + dx3;
    c->y = cy2 + dy3;
    cs_vertex(c, 3, c->x, c->y, cx1, cy1, cx2, cy2);
}

static buf_t cs_subr(const unsigned char *data, const rmgui_ttf_index_t *index,
                     int32_t n)
{
    int32_t count = (int32_t)index->count;
    n += count >= 33900 ? 32768 : count >= 1240 ? 1131 : 107;
    buf_t none = {data, 0, 0, 0};
    if (n < 0 || n >= count)
        return none;
    return index_get(data, index, (uint32_t)n);
}

/* The local subroutines of CID-keyed `glyph`'s font DICT. */
static rmgui_ttf_index_t cs_cid_subrs(const rmgui_ttf_t *face, uint32_t glyph)
{
    rmgui_ttf_index_t none = {0, 0, 0, 0, 0};
    buf_t select = {face->data, face->fdselect, face->fdselect, face->cff_end};
    uint32_t format = buf_u8(&select), fd = UINT32_MAX;
    if (format == 0) {
        buf_skip(&select, glyph);
        if (select.cursor < select.end)
            fd = buf_u8(&select);
    } else if (format == 3) {
        uint32_t ranges = buf_un(&select, 2), first = buf_un(&select, 2);
        for (uint32_t i = 0; i < ranges && select.cursor < select.end; ++i) {
            uint32_t v = buf_u8(&select), next = buf_un(&select, 2);
            if (glyph >= first && glyph < next) {
                fd = v;
                break;
            }
            first = next;
        }
    }
    if (fd == UINT32_MAX)
        return none;
    buf_t cff = {face->data, face->cff_start, face->cff_start, face->cff_end};
    return cff_subrs(&cff, index_get(face->data, &face->fonts, fd));
}

/* Runs `glyph`'s charstring: 1 when it reaches endchar. */
static int cs_run(const rmgui_ttf_t *face, uint32_t glyph, cs_t *c)
{
    const unsigned char *data = face->data;
    int in_header = 1, has_subrs = 0;
    uint32_t maskbits = 0, depth = 0, sp = 0, work = CHARSTRING_WORK;
    float s[48];
    buf_t stack[10];
    rmgui_ttf_index_t subrs = face->subrs;
    buf_t b = index_get(data, &face->charstrings, glyph);
    while (b.cursor < b.end) {
        if (work-- == 0 || (c->sink != NULL && c->sink->failed))
            return 0;
        uint32_t i = 0, clear = 1, b0 = buf_u8(&b);
        switch (b0) {
        case 0x13: /* hintmask */
        case 0x14: /* cntrmask */
            if (in_header)
                maskbits += sp / 2;
            in_header = 0;
            buf_skip(&b, (maskbits + 7) / 8);
            break;
        case 0x01: /* hstem */
        case 0x03: /* vstem */
        case 0x12: /* hstemhm */
        case 0x17: /* vstemhm */
            maskbits += sp / 2;
            break;
        case 0x15: /* rmoveto */
            in_header = 0;
            if (sp < 2)
                return 0;
            cs_move(c, s[sp - 2], s[sp - 1]);
            break;
        case 0x04: /* vmoveto */
            in_header = 0;
            if (sp < 1)
                return 0;
            cs_move(c, 0, s[sp - 1]);
            break;
        case 0x16: /* hmoveto */
            in_header = 0;
            if (sp < 1)
                return 0;
            cs_move(c, s[sp - 1], 0);
            break;
        case 0x05: /* rlineto */
            if (sp < 2)
                return 0;
            for (; i + 1 < sp; i += 2)
                cs_line(c, s[i], s[i + 1]);
            break;
        case 0x07: /* vlineto */
        case 0x06: /* hlineto */
            if (sp < 1)
                return 0;
            for (int vertical = b0 == 0x07; i < sp; ++i, vertical = !vertical)
                cs_line(c, vertical ? 0 : s[i], vertical ? s[i] : 0);
            break;
        case 0x1F: /* hvcurveto */
        case 0x1E: /* vhcurveto */
            if (sp < 4)
                return 0;
            for (int horizontal = b0 == 0x1F; i + 3 < sp; i += 4, horizontal = !horizontal) {
                float last = sp - i == 5 ? s[i + 4] : 0.0f;
                if (horizontal)
                    cs_curve(c, s[i], 0, s[i + 1], s[i + 2], last, s[i + 3]);
                else
                    cs_curve(c, 0, s[i], s[i + 1], s[i + 2], s[i + 3], last);
            }
            break;
        case 0x08: /* rrcurveto */
            if (sp < 6)
                return 0;
            for (; i + 5 < sp; i += 6)
                cs_curve(c, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]);
            break;
        case 0x18: /* rcurveline */
            if (sp < 8)
                return 0;
            for (; i + 5 < sp - 2; i += 6)
                cs_curve(c, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]);
            if (i + 1 >= sp)
                return 0;
            cs_line(c, s[i], s[i + 1]);
            break;
        case 0x19: /* rlinecurve */
            if (sp < 8)
                return 0;
            for (; i + 1 < sp - 6; i += 2)
                cs_line(c, s[i], s[i + 1]);
            if (i + 5 >= sp)
                return 0;
            cs_curve(c, s[i], s[i + 1], s[i + 2], s[i + 3], s[i + 4], s[i + 5]);
            break;
        case 0x1A: /* vvcurveto */
        case 0x1B: { /* hhcurveto */
            if (sp < 4)
                return 0;
            float f = 0.0f;
            if (sp & 1)
                f = s[i++];
            for (; i + 3 < sp; i += 4) {
                if (b0 == 0x1B)
                    cs_curve(c, s[i], f, s[i + 1], s[i + 2], s[i + 3], 0.0f);
                else
                    cs_curve(c, f, s[i], s[i + 1], s[i + 2], 0.0f, s[i + 3]);
                f = 0.0f;
            }
            break;
        }
        case 0x0A: /* callsubr */
        case 0x1D: { /* callgsubr */
            if (b0 == 0x0A && !has_subrs) {
                if (face->fdselect != 0)
                    subrs = cs_cid_subrs(face, glyph);
                has_subrs = 1;
            }
            if (sp < 1 || depth >= 10)
                return 0;
            int32_t v = (int32_t)s[--sp];
            stack[depth++] = b;
            b = cs_subr(data, b0 == 0x0A ? &subrs : &face->gsubrs, v);
            if (b.end == b.start)
                return 0;
            clear = 0;
            break;
        }
        case 0x0B: /* return */
            if (depth == 0)
                return 0;
            b = stack[--depth];
            clear = 0;
            break;
        case 0x0E: /* endchar */
            cs_close(c);
            return 1;
        case 0x0C: { /* escape */
            uint32_t b1 = buf_u8(&b);
            switch (b1) {
            case 0x22: /* hflex */
                if (sp < 7)
                    return 0;
                cs_curve(c, s[0], 0, s[1], s[2], s[3], 0);
                cs_curve(c, s[4], 0, s[5], -s[2], s[6], 0);
                break;
            case 0x23: /* flex */
                if (sp < 13)
                    return 0;
                cs_curve(c, s[0], s[1], s[2], s[3], s[4], s[5]);
                cs_curve(c, s[6], s[7], s[8], s[9], s[10], s[11]);
                break;
            case 0x24: /* hflex1 */
                if (sp < 9)
                    return 0;
                cs_curve(c, s[0], s[1], s[2], s[3], s[4], 0);
                cs_curve(c, s[5], 0, s[6], s[7], s[8], -(s[1] + s[3] + s[7]));
                break;
            case 0x25: { /* flex1 */
                if (sp < 11)
                    return 0;
                float dx = s[0] + s[2] + s[4] + s[6] + s[8];
                float dy = s[1] + s[3] + s[5] + s[7] + s[9];
                float dx6 = s[10], dy6 = s[10];
                if (fabs(dx) > fabs(dy))
                    dy6 = -dy;
                else
                    dx6 = -dx;
                cs_curve(c, s[0], s[1], s[2], s[3], s[4], s[5]);
                cs_curve(c, s[6], s[7], s[8], s[9], dx6, dy6);
                break;
            }
            default:
                return 0;
            }
            break;
        }
        default: {
            if (b0 != 255 && b0 != 28 && b0 < 32)
                return 0;
            float f;
            if (b0 == 255)
                f = (float)(int32_t)buf_un(&b, 4) / 0x10000;
            else {
                --b.cursor;
                f = (float)sext16(cff_int(&b));
            }
            if (sp >= 48)
                return 0;
            s[sp++] = f;
            clear = 0;
            break;
        }
        }
        if (clear)
            sp = 0;
    }
    return 0;
}

int rmgui__ttf_box(const rmgui_ttf_t *face, uint32_t glyph, int box[4])
{
    if (face->cff) {
        cs_t c = {NULL, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        int ok = cs_run(face, glyph, &c);
        box[0] = ok ? c.min_x : 0;
        box[1] = ok ? c.min_y : 0;
        box[2] = ok ? c.max_x : 0;
        box[3] = ok ? c.max_y : 0;
        return 1;
    }
    uint32_t start, end;
    if (!glyf_range(face, glyph, &start, &end) || end - start < 10)
        return 0;
    const unsigned char *g = face->data + start;
    box[0] = sext16(rd16(g + 2));
    box[1] = sext16(rd16(g + 4));
    box[2] = sext16(rd16(g + 6));
    box[3] = sext16(rd16(g + 8));
    return 1;
}

/* ---------------------------------------------------------- rasterizer */

#define EDGE_LESS(a, b) ((a)->y0 < (b)->y0)

/* stb_truetype's edge sort, kept move for move: the active edge order, and
 * so the order coverage sums in, follows the order of edges with equal y0. */
static void sort_insertion(edge_t *p, int n)
{
    for (int i = 1; i < n; ++i) {
        edge_t t = p[i];
        int j = i;
        while (j > 0 && EDGE_LESS(&t, &p[j - 1])) {
            p[j] = p[j - 1];
            --j;
        }
        if (i != j)
            p[j] = t;
    }
}

/* Each partition of n edges spends n from `*work`; 0 once it runs out, the
 * order then unspecified. Ordinary outlines spend a small part of the
 * RMGUI_TTF_SORT_WORK budget; it stops orders built to make the pivot
 * choice quadratic. */
static int sort_quick(edge_t *p, int n, uint64_t *work)
{
    while (n > 12) {
        if (*work < (uint64_t)n)
            return 0;
        *work -= (uint64_t)n;
        edge_t t;
        int m = n >> 1;
        int c01 = EDGE_LESS(&p[0], &p[m]);
        int c12 = EDGE_LESS(&p[m], &p[n - 1]);
        if (c01 != c12) {
            int c = EDGE_LESS(&p[0], &p[n - 1]);
            int z = c == c12 ? 0 : n - 1;
            t = p[z];
            p[z] = p[m];
            p[m] = t;
        }
        t = p[0];
        p[0] = p[m];
        p[m] = t;
        int i = 1, j = n - 1;
        for (;;) {
            for (;; ++i)
                if (!EDGE_LESS(&p[i], &p[0]))
                    break;
            for (;; --j)
                if (!EDGE_LESS(&p[0], &p[j]))
                    break;
            if (i >= j)
                break;
            t = p[i];
            p[i] = p[j];
            p[j] = t;
            ++i;
            --j;
        }
        if (j < n - i) {
            if (!sort_quick(p, j, work))
                return 0;
            p = p + i;
            n = n - i;
        } else {
            if (!sort_quick(p + i, n - i, work))
                return 0;
            n = j;
        }
    }
    return 1;
}

static void activate(active_t *z, const edge_t *e, int off_x, float start)
{
    float dxdy = (e->x1 - e->x0) / (e->y1 - e->y0);
    z->fdx = dxdy;
    z->fdy = dxdy != 0.0f ? (1.0f / dxdy) : 0.0f;
    z->fx = e->x0 + dxdy * (start - e->y0);
    z->fx -= off_x;
    z->direction = e->invert ? 1.0f : -1.0f;
    z->sy = e->y0;
    z->ey = e->y1;
}

static void clipped(float *scanline, int x, const active_t *e, float x0,
                    float y0, float x1, float y1)
{
    if (y0 == y1 || y0 > e->ey || y1 < e->sy)
        return;
    if (y0 < e->sy) {
        x0 += (x1 - x0) * (e->sy - y0) / (y1 - y0);
        y0 = e->sy;
    }
    if (y1 > e->ey) {
        x1 += (x1 - x0) * (e->ey - y1) / (y1 - y0);
        y1 = e->ey;
    }
    if (x0 <= x && x1 <= x)
        scanline[x] += e->direction * (y1 - y0);
    else if (x0 >= x + 1 && x1 >= x + 1)
        ;
    else
        scanline[x] += e->direction * (y1 - y0) * (1 - ((x0 - x) + (x1 - x)) / 2);
}

static float trapezoid(float height, float top_width, float bottom_width)
{
    return (top_width + bottom_width) / 2.0f * height;
}

/* stb_truetype's per-pixel walk of an edge leaving [0, len) within the
 * row, for pixel x. */
static void clipped_pixel(float *scanline, int x, const active_t *e, float x0,
                          float dx, float xb, float y_top, float y_bottom)
{
    float y0 = y_top;
    float x1 = (float)(x);
    float x2 = (float)(x + 1);
    float x3 = xb;
    float y3 = y_bottom;
    float y1 = (x - x0) / dx + y_top;
    float y2 = (x + 1 - x0) / dx + y_top;
    if (x0 < x1 && x3 > x2) {
        clipped(scanline, x, e, x0, y0, x1, y1);
        clipped(scanline, x, e, x1, y1, x2, y2);
        clipped(scanline, x, e, x2, y2, x3, y3);
    } else if (x3 < x1 && x0 > x2) {
        clipped(scanline, x, e, x0, y0, x2, y2);
        clipped(scanline, x, e, x2, y2, x1, y1);
        clipped(scanline, x, e, x1, y1, x3, y3);
    } else if (x0 < x1 && x3 > x1) {
        clipped(scanline, x, e, x0, y0, x1, y1);
        clipped(scanline, x, e, x1, y1, x3, y3);
    } else if (x3 < x1 && x0 > x1) {
        clipped(scanline, x, e, x0, y0, x1, y1);
        clipped(scanline, x, e, x1, y1, x3, y3);
    } else if (x0 < x2 && x3 > x2) {
        clipped(scanline, x, e, x0, y0, x2, y2);
        clipped(scanline, x, e, x2, y2, x3, y3);
    } else if (x3 < x2 && x0 > x2) {
        clipped(scanline, x, e, x0, y0, x2, y2);
        clipped(scanline, x, e, x2, y2, x3, y3);
    } else {
        clipped(scanline, x, e, x0, y0, x3, y3);
    }
}

/* Adds edge `e`'s coverage of the row [y_top, y_top + 1) to scanline[]
 * (area within each pixel) and fill[] (height carried to the pixels on the
 * right): stb_truetype's fill_active_edges_new for one edge. Returns the
 * pixels it visited. */
static uint32_t fill_edge(float *scanline, float *fill, int len,
                          const active_t *e, float y_top)
{
    float y_bottom = y_top + 1;
    if (e->fdx == 0) {
        /* stb_truetype's two clipped-edge calls for a vertical edge, the
         * second always carrying the full height right. */
        float x0 = e->fx;
        if (x0 < len && !(y_top == y_bottom || y_top > e->ey || y_bottom < e->sy)) {
            float y0 = y_top < e->sy ? e->sy : y_top;
            float y1 = y_bottom > e->ey ? e->ey : y_bottom;
            float height = e->direction * (y1 - y0);
            if (x0 >= 0) {
                int x = (int)x0;
                scanline[x] += x0 <= x ? height
                                       : height * (1 - ((x0 - x) + (x0 - x)) / 2);
                fill[x] += height;
            } else
                fill[-1] += height;
        }
        return 1;
    }
    float x0 = e->fx;
    float dx = e->fdx;
    float xb = x0 + dx;
    float x_top, x_bottom, sy0, sy1;
    float dy = e->fdy;
    if (e->sy > y_top) {
        x_top = x0 + dx * (e->sy - y_top);
        sy0 = e->sy;
    } else {
        x_top = x0;
        sy0 = y_top;
    }
    if (e->ey < y_bottom) {
        x_bottom = x0 + dx * (e->ey - y_top);
        sy1 = e->ey;
    } else {
        x_bottom = xb;
        sy1 = y_bottom;
    }
    if (x_top >= 0 && x_bottom >= 0 && x_top < len && x_bottom < len) {
        if ((int)x_top == (int)x_bottom) {
            int x = (int)x_top;
            float height = (sy1 - sy0) * e->direction;
            scanline[x] += trapezoid(height, x + 1.0f - x_top, x + 1.0f - x_bottom);
            fill[x] += height;
            return 1;
        }
        if (x_top > x_bottom) {
            float t;
            sy0 = y_bottom - (sy0 - y_top);
            sy1 = y_bottom - (sy1 - y_top);
            t = sy0, sy0 = sy1, sy1 = t;
            t = x_bottom, x_bottom = x_top, x_top = t;
            dx = -dx;
            dy = -dy;
            t = x0, x0 = xb, xb = t;
        }
        int x1 = (int)x_top;
        int x2 = (int)x_bottom;
        float y_crossing = y_top + dy * (x1 + 1 - x0);
        float y_final = y_top + dy * (x2 - x0);
        if (y_crossing > y_bottom)
            y_crossing = y_bottom;
        float sign = e->direction;
        float area = sign * (y_crossing - sy0);
        scanline[x1] += area * (x1 + 1 - x_top) / 2;
        if (y_final > y_bottom) {
            y_final = y_bottom;
            dy = (y_final - y_crossing) / (x2 - (x1 + 1));
        }
        float step = sign * dy * 1;
        for (int x = x1 + 1; x < x2; ++x) {
            scanline[x] += area + step / 2;
            area += step;
        }
        scanline[x2] += area + sign * trapezoid(sy1 - y_final, x2 + 1.0f - (float)x2,
                                                x2 + 1.0f - x_bottom);
        fill[x2] += sign * (sy1 - sy0);
        return (uint32_t)(x2 - x1) + 1;
    }
    /* The edge leaves [0, len) within the row: stb_truetype walks every
     * pixel. Pixels wholly right of the edge's extent (by a margin covering
     * rounding) get nothing there, pixels wholly left of it its full
     * clipped height, so only the pixels near it need the walk. */
    float lo = x0 < xb ? x0 : xb, hi = x0 < xb ? xb : x0;
    float margin = 1.0f + (fabsf(x0) + fabsf(xb)) * (1.0f / 65536.0f);
    float left = lo - margin, right = hi + margin;
    int first = left <= 0 ? 0 : left >= len ? len : (int)left;
    int last = right <= first ? first : right >= len ? len : (int)ceilf(right);
    for (int x = first; x < last; ++x)
        clipped_pixel(scanline, x, e, x0, dx, xb, y_top, y_bottom);
    if (last < len && !(y_top > e->ey) && !(y_bottom < e->sy)) {
        float top = y_top < e->sy ? e->sy : y_top;
        float bottom = y_bottom > e->ey ? e->ey : y_bottom;
        float add = e->direction * (bottom - top);
        if (add != 0)
            for (int x = last; x < len; ++x)
                scanline[x] += add;
    }
    return (uint32_t)(len - first) + 1;
}

/* Writes one row of coverage from the pixel areas (scanline) and the
 * heights carried right (fill, prefix-summed left to right), then zeroes
 * both: byte = min(|area + carried| * 255 + 0.5, 255), truncated. Where
 * fill holds zeros the running sum is unchanged, so four pixels share it
 * and only blocks holding a nonzero fill sum lane by lane, in order: the
 * bytes equal the sequential sum's. */
static void resolve_row(float *scanline, float *fill, unsigned char *row, int w)
{
    float sum = 0;
    int i = 0;
#if defined(__SSE2__)
    const __m128 magnitude = _mm_castsi128_ps(_mm_set1_epi32(0x7fffffff));
    const __m128 full = _mm_set1_ps(255.0f), half_step = _mm_set1_ps(0.5f);
    const __m128 zero = _mm_setzero_ps();
    for (; i + 4 <= w; i += 4) {
        __m128 carried = _mm_loadu_ps(fill + i);
        __m128 area = _mm_loadu_ps(scanline + i);
        __m128 k;
        if (_mm_movemask_ps(_mm_cmpneq_ps(carried, zero)) == 0) {
            k = _mm_add_ps(area, _mm_set1_ps(sum));
        } else {
            float sums[4];
            for (int lane = 0; lane < 4; ++lane) {
                sum += fill[i + lane];
                sums[lane] = sum;
            }
            k = _mm_add_ps(area, _mm_loadu_ps(sums));
        }
        k = _mm_add_ps(_mm_mul_ps(_mm_and_ps(k, magnitude), full), half_step);
        __m128i bytes = _mm_cvttps_epi32(_mm_min_ps(k, full));
        bytes = _mm_packs_epi32(bytes, bytes);
        bytes = _mm_packus_epi16(bytes, bytes);
        int32_t packed = _mm_cvtsi128_si32(bytes);
        memcpy(row + i, &packed, 4);
        _mm_storeu_ps(scanline + i, zero);
        _mm_storeu_ps(fill + i, zero);
    }
#endif
    for (; i < w; ++i) {
        sum += fill[i];
        float k = scanline[i] + sum;
        k = (float)fabs(k) * 255 + 0.5f;
        row[i] = (unsigned char)(k < 255.0f ? (int)k : 255);
        scanline[i] = 0;
        fill[i] = 0;
    }
    fill[w] = 0;
}

/* stb_truetype's rasterize_sorted_edges over an active edge array kept
 * newest first, as its list is: each row fills the edges in order, then
 * advances the ones the next row keeps (those ending below its top) and
 * packs them. Work beyond a budget in proportion to the bitmap fails the
 * glyph. */
static int rasterize(edge_t *edges, uint32_t n, active_t *active, float *rows,
                     unsigned char *out, int w, int h, int stride, int off_x,
                     int off_y)
{
    float *scanline = rows, *scanline2 = rows + w;
    uint64_t budget = RMGUI_TTF_RASTER_WORK(w, h);
    uint32_t next = 0, count = 0;
    memset(rows, 0, ((size_t)w * 2 + 1) * sizeof *rows);
    for (int j = 0; j < h; ++j) {
        int y = off_y + j;
        float y_top = y + 0.0f, y_bottom = y + 1.0f;
        float next_top = j + 1 < h ? (y + 1) + 0.0f : y_bottom;
        uint32_t fresh = 0, end = next;
        for (; end < n && edges[end].y0 <= y_bottom; ++end)
            fresh += edges[end].y0 != edges[end].y1;
        if (fresh != 0) {
            memmove(active + fresh, active, count * sizeof *active);
            for (uint32_t slot = fresh; next < end; ++next) {
                const edge_t *e = &edges[next];
                if (e->y0 == e->y1)
                    continue;
                active_t *z = &active[--slot];
                activate(z, e, off_x, y_top);
                if (j == 0 && off_y != 0 && z->ey < y_top)
                    z->ey = y_top;
            }
            count += fresh;
        }
        next = end;
        uint64_t spent = (uint64_t)w + count;
        uint32_t kept = 0;
        for (uint32_t a = 0; a < count; ++a) {
            spent += fill_edge(scanline, scanline2 + 1, w, &active[a], y_top);
            if (!(active[a].ey <= next_top)) {
                active[a].fx += active[a].fdx;
                if (kept != a)
                    active[kept] = active[a];
                ++kept;
            }
        }
        count = kept;
        if (spent > budget)
            return 0;
        budget -= spent;
        resolve_row(scanline, scanline2, out + (size_t)j * (size_t)stride, w);
    }
    return 1;
}

/* Scratch on the stack: the edges, active edges and rows of most glyphs at
 * interface sizes fit, so they rasterize without allocating. */
#define RENDER_STACK_BYTES 4096

/* What a raster's scratch is aligned to: its edges, active edges and rows. */
#define SCRATCH_ALIGN RMGUI_TTF_SCRATCH_ALIGN
_Static_assert(SCRATCH_ALIGN % _Alignof(edge_t) == 0 &&
                   SCRATCH_ALIGN % _Alignof(active_t) == 0 &&
                   SCRATCH_ALIGN % _Alignof(float) == 0,
               "scratch alignment holds edges, active edges and rows");
_Static_assert(sizeof(edge_t) == 20 && sizeof(active_t) == 24 && sizeof(float) == 4,
               "font.md documents rmgui_font_glyph_scratch_bytes as 44 bytes an "
               "edge and 8 a column");

/* 1 when `scale` and a raster `width` wide are in range. */
static int render_args(float scale, int width)
{
    return scale > 0.0f && scale <= 3.0e38f &&
           (size_t)width <= SIZE_MAX / (4 * sizeof(float)) - RMGUI_TTF_EDGES_MAX * 2;
}

/* A sink of `mode` over block[0, size) at `scale`, with the outline work
 * budget. */
static void sink_start(sink_t *s, int mode, unsigned char *block, size_t size,
                       float scale)
{
    float flatness = 0.35f / scale;
    memset(s, 0, sizeof *s);
    s->mode = mode;
    s->block = block;
    s->size = size;
    size_t capacity = size / sizeof(edge_t);
    s->edges = (edge_t *)(void *)block;
    s->capacity = (uint32_t)(capacity < RMGUI_TTF_EDGES_MAX ? capacity
                                                            : RMGUI_TTF_EDGES_MAX);
    s->scale = scale;
    s->flat2 = flatness * flatness;
    s->work = OUTLINE_WORK;
}

/* The outline of `glyph` into `s`, closed. */
static void sink_outline(sink_t *s, const rmgui_ttf_t *face, uint32_t glyph)
{
    if (face->cff) {
        /* A charstring that fails before endchar has no outline, as in
         * stb_truetype; one that outgrew the bounds fails the glyph. */
        cs_t c = {s, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        if (!cs_run(face, glyph, &c) && !s->failed)
            s->contours = 0;
    } else {
        glyf_walk_t walk;
        walk.face = face;
        walk.sink = s;
        walk.depth = walk.general = 0;
        walk.ox = walk.oy = 0;
        glyf_outline(&walk, glyph);
    }
    sink_close(s);
}

/* Scratch for rasterizing `count` edges `width` pixels wide. */
static size_t raster_bytes(uint32_t count, int width)
{
    return (size_t)count * (sizeof(edge_t) + sizeof(active_t)) +
           ((size_t)width * 2 + 1) * sizeof(float);
}

/* Sorts the edges and rasterizes them into `out`, the active edges and rows
 * past the edges in the block; 0 when the block or a budget runs out. */
static int sink_raster(sink_t *s, unsigned char *out, int width, int height,
                       int stride, int x0, int y0)
{
    size_t edges = (size_t)s->count * sizeof(edge_t);
    size_t actives = (size_t)s->count * sizeof(active_t);
    if (!sink_reserve(s, raster_bytes(s->count, width)))
        return 0;
    if (s->count > 1) {
        uint64_t work = RMGUI_TTF_SORT_WORK(s->count);
        if (!sort_quick(s->edges, (int)s->count, &work))
            return 0;
        sort_insertion(s->edges, (int)s->count);
    }
    return rasterize(s->edges, s->count, (active_t *)(void *)(s->block + edges),
                     (float *)(void *)(s->block + edges + actives), out, width,
                     height, stride, x0, y0);
}

int rmgui__ttf_render(const rmgui_ttf_t *face, uint32_t glyph, float scale,
                      int x0, int y0, unsigned char *out, int width,
                      int height, int stride)
{
    if (width <= 0 || height <= 0)
        return 1;
    if (!render_args(scale, width))
        return 0;
    union {
        float align;
        unsigned char bytes[RENDER_STACK_BYTES];
    } stack;
    sink_t sink;
    sink_start(&sink, SINK_GROW, stack.bytes, sizeof stack.bytes, scale);
    sink_outline(&sink, face, glyph);
    if (!sink.failed && sink.contours != 0 &&
        !sink_raster(&sink, out, width, height, stride, x0, y0))
        sink.failed = 1;
    if (sink.heap)
        free(sink.block);
    return !sink.failed;
}

size_t rmgui__ttf_scratch(const rmgui_ttf_t *face, uint32_t glyph, float scale,
                          int width)
{
    if (width <= 0)
        return 0;
    if (!render_args(scale, width))
        return SIZE_MAX;
    /* A fixed sink without a block counts every edge. */
    sink_t sink;
    sink_start(&sink, SINK_FIXED, NULL, 0, scale);
    sink_outline(&sink, face, glyph);
    if (sink.failed)
        return SIZE_MAX;
    if (sink.contours == 0)
        return 0;
    return raster_bytes(sink.count, width) + SCRATCH_ALIGN - 1;
}

int rmgui__ttf_render_into(const rmgui_ttf_t *face, uint32_t glyph,
                           float scale, int x0, int y0, unsigned char *out,
                           int width, int height, int stride, void *scratch,
                           size_t size)
{
    if (width <= 0 || height <= 0)
        return 1;
    if (!render_args(scale, width))
        return 0;
    unsigned char *block = NULL;
    size_t skip = scratch == NULL
                      ? 0
                      : (SCRATCH_ALIGN - (uintptr_t)scratch % SCRATCH_ALIGN) %
                            SCRATCH_ALIGN;
    if (scratch != NULL && size > skip) {
        block = (unsigned char *)scratch + skip;
        size -= skip;
    } else {
        size = 0;
    }
    sink_t sink;
    sink_start(&sink, SINK_FIXED, block, size, scale);
    sink_outline(&sink, face, glyph);
    if (!sink.failed && sink.contours != 0 &&
        (sink.overflow ||
         !sink_raster(&sink, out, width, height, stride, x0, y0)))
        sink.failed = 1;
    return !sink.failed;
}

/* --------------------------------------------------------------- face */

static int is_font(const unsigned char *p)
{
    return memcmp(p, "1\0\0\0", 4) == 0 || memcmp(p, "typ1", 4) == 0 ||
           memcmp(p, "OTTO", 4) == 0 || memcmp(p, "\0\1\0\0", 4) == 0 ||
           memcmp(p, "true", 4) == 0;
}

int rmgui__ttf_init(rmgui_ttf_t *out, const unsigned char *data, size_t length)
{
    rmgui_ttf_t face;
    memset(&face, 0, sizeof face);
    if (data == NULL || length < 12 || length > 0x7fffffffu)
        return -1;
    uint32_t size = (uint32_t)length, font = 0;
    if (memcmp(data, "ttcf", 4) == 0) {
        uint32_t version = rd32(data + 4);
        if ((version != 0x00010000u && version != 0x00020000u) || size < 16 ||
            rd32(data + 8) == 0)
            return -1;
        font = rd32(data + 12);
        if (!fits(size, font, 12))
            return -1;
    }
    if (!is_font(data + font) ||
        !fits(size, font + 12, 16 * rd16(data + font + 4)))
        return -1;
    span_t head = find_table(data, size, font, "head");
    span_t hhea = find_table(data, size, font, "hhea");
    span_t hmtx = find_table(data, size, font, "hmtx");
    span_t maxp = find_table(data, size, font, "maxp");
    span_t cmap = find_table(data, size, font, "cmap");
    span_t glyf = find_table(data, size, font, "glyf");
    if (span_size(head) < 54 || span_size(hhea) < 36)
        return -1;
    face.data = data;
    face.length = size;
    face.ascent = sext16(rd16(data + hhea.offset + 4));
    face.descent = sext16(rd16(data + hhea.offset + 6));
    face.line_gap = sext16(rd16(data + hhea.offset + 8));
    face.metrics = rd16(data + hhea.offset + 34);
    face.hmtx = hmtx.offset;
    face.hmtx_end = hmtx.end;
    if (face.ascent <= face.descent || face.metrics == 0 ||
        span_size(hmtx) / 4 < face.metrics)
        return -1;
    face.glyphs = span_size(maxp) >= 6 ? rd16(data + maxp.offset + 4) : 0xffffu;
    if (span_size(glyf) != 0) {
        span_t loca = find_table(data, size, font, "loca");
        uint32_t format = rd16(data + head.offset + 50);
        if (format > 1 || span_size(loca) == 0)
            return -1;
        uint32_t entries = span_size(loca) / (format ? 4 : 2);
        face.loca = loca.offset;
        face.loca_long = (uint8_t)format;
        face.loca_glyphs = entries == 0 ? 0 : entries - 1;
        if (face.loca_glyphs > face.glyphs)
            face.loca_glyphs = face.glyphs;
        face.glyf = glyf.offset;
        face.glyf_end = glyf.end;
    } else if (!cff_init(&face, find_table(data, size, font, "CFF ")))
        return -1;
    if (!cmap_init(&face, cmap))
        return -1;
    kern_init(&face, find_table(data, size, font, "GPOS"),
              find_table(data, size, font, "kern"));
    *out = face;
    return 0;
}
