/* font_internal.h — private seams of the font units.
 *
 * A rmgui_font_t's storage starts with the installed face
 * (rmgui_font_face_t): font.c writes it at initialization and nothing
 * writes it afterwards. The glyph cache font_draw.c owns follows it in the
 * same storage. font.c is the only unit that calls stb_truetype; the
 * shaping cursor below is what every measure and painter folds over;
 * font_measure.c holds the width entry points, font_draw.c the glyph cache
 * and the painter. Nothing here is installed. */
#ifndef RMGUI_FONT_INTERNAL_H
#define RMGUI_FONT_INTERNAL_H

#include "font.h"

#include <limits.h>
#include <stddef.h>
#include <stdint.h>
/* Declarations only (for the stbtt_fontinfo layout): font.c defines
 * STBTT_STATIC before this include, so the implementation it compiles has
 * internal linkage and the archive exports no stbtt_ symbol. */
#include <stb_truetype.h>

/* Fixed slots cover the UI repertoire; larger tokens name face glyphs. */
#define RMGUI_FONT_SLOT_LATIN 95u        /* U+0080 -> first Latin slot */
#define RMGUI_FONT_SLOT_DASH 351u        /* U+2010..U+2015 */
#define RMGUI_FONT_SLOT_QUOTE 357u       /* U+2018..U+201F */
#define RMGUI_FONT_SLOT_BULLET 365u      /* U+2022 */
#define RMGUI_FONT_SLOT_ELLIPSIS 366u    /* U+2026 */
#define RMGUI_FONT_SLOT_REPLACEMENT 367u /* U+FFFD */
#define RMGUI_FONT_SLOT_OTHER 368u       /* any codepoint outside the repertoire */
#define RMGUI_FONT_SLOTS 369u
#define RMGUI_FONT_REPLACEMENT 0xfffdu
#define RMGUI_FONT_GLYPH_TOKEN 0x110000u
#define RMGUI_FONT_ZERO_TOKEN (RMGUI_FONT_GLYPH_TOKEN + 65536u)

#define RMGUI_FONT_FACE_MAX_BYTES (16u * 1024u * 1024u)
#define RMGUI_FONT_ASCII_KERNS 2048u
#define RMGUI_FONT_KERN_QUERY 0xffffu
#define RMGUI_FONT_ADVANCE_SIZES 8u

/* What the shaping of one slot needs, resolved once at installation. */
typedef struct {
    uint16_t glyph;   /* face glyph index drawn for the slot; 0 = tofu box */
    int16_t advance;  /* advance width, font units */
    uint8_t kerns;    /* 0 only if every pair starting with this slot kerns by 0 */
} rmgui_font_slot_t;

/* The installed face. Invariant: rmgui__font_has_face(face) iff a face is
 * installed, and then every other field is initialized; a zero-filled face
 * holds none. */
typedef struct {
    union {
        stbtt_fontinfo font;
        struct {
            const rmgui_font_provider_t *ops;
            void *user;
        } ext;
    } backend;
    int ascent, descent;       /* hhea, font units */
    int16_t tofu_advance;      /* advance of '?', font units */
    uint8_t is_provider;       /* 0 = stbtt TTF face, 1 = external provider */
    /* Union of the drawn glyphs' boxes, font units; empty when
     * box_x1 < box_x0 (no drawn glyph has an outline). */
    int box_x0, box_y0, box_x1, box_y1;
    rmgui_font_slot_t slots[RMGUI_FONT_SLOTS];
    /* Bit (next & 31) of ascii_pairs[slot][next >> 5] is set iff the ASCII
     * pair (slot, next) kerns by a nonzero amount: ASCII pairs whose bit is
     * clear need no kerning query. */
    uint32_t ascii_pairs[RMGUI_FONT_SLOT_LATIN][(RMGUI_FONT_SLOT_LATIN + 31u) / 32u];
    /* The nonzero ASCII kerning amounts, font units, in pair order: pair
     * (slot, next) is ascii_kern[ascii_kern_base[slot][next >> 5] + the
     * number of set bits of ascii_pairs[slot][next >> 5] below next]. A row
     * that did not fit has bases RMGUI_FONT_KERN_QUERY and queries the face. */
    uint16_t ascii_kern_base[RMGUI_FONT_SLOT_LATIN][(RMGUI_FONT_SLOT_LATIN + 31u) / 32u];
    int16_t ascii_kern[RMGUI_FONT_ASCII_KERNS];
} rmgui_font_face_t;

/* The unkerned device-pixel advances of the ASCII slots at one size, each
 * rounded as the shaper rounds it, a lower bound of every ASCII glyph's left
 * coverage edge relative to its pen (INT_MIN: none), and each ASCII glyph's
 * resource index in the last recording drawn at this size, a hint
 * (UINT32_MAX: none). font_px 0 marks an unused table. */
typedef struct {
    int font_px;
    int ink_left;
    uint16_t px[RMGUI_FONT_SLOT_LATIN];
    uint32_t ids[RMGUI_FONT_SLOT_LATIN];
} rmgui_font_advances_t;

/* The face at the start of `font`'s storage. */
static inline const rmgui_font_face_t *rmgui__font_face(const rmgui_font_t *font)
{
    return (const rmgui_font_face_t *)(const void *)font->bytes;
}

/* 1 when `face` holds an installed face. */
static inline int rmgui__font_has_face(const rmgui_font_face_t *face)
{
    return face->is_provider ? (face->backend.ext.ops != NULL)
                             : (face->backend.font.data != NULL);
}

static inline const unsigned char *rmgui__font_face_id(const rmgui_font_face_t *face)
{
    if (!face->is_provider)
        return face->backend.font.data;
    return face->backend.ext.user != NULL
               ? (const unsigned char *)face->backend.ext.user
               : (const unsigned char *)face->backend.ext.ops;
}

static inline uint32_t rmgui__font_glyph_limit(const rmgui_font_face_t *face)
{
    return face->is_provider ? 0x10000u
                             : (uint32_t)face->backend.font.numGlyphs;
}

/* --- face access (font.c): stb_truetype semantics, glyph indices. --- */
float rmgui__font_face_scale(const rmgui_font_face_t *face, float pixel_height);
int rmgui__font_face_kern(const rmgui_font_face_t *face, int glyph,
                          int next_glyph);
unsigned rmgui__font_face_token(const rmgui_font_face_t *face,
                                unsigned codepoint);
int rmgui__font_face_advance(const rmgui_font_face_t *face, unsigned token);
/* Box/render functions return 0 without rasterizing when scaled outline
 * coordinates cannot be represented as int; otherwise they return 1. */
int rmgui__font_face_glyph_box(const rmgui_font_face_t *face, int glyph,
                               float scale, int *x0, int *y0, int *x1,
                               int *y1);
/* The pixel box every repertoire glyph box lies within at `scale`, by the
 * same rounding as rmgui__font_face_glyph_box. */
int rmgui__font_face_repertoire_box(const rmgui_font_face_t *face,
                                    float scale, int *x0, int *y0, int *x1,
                                    int *y1);
int rmgui__font_face_render(const rmgui_font_face_t *face,
                             unsigned char *out, int width, int height,
                             int stride, float scale, int glyph);

/* --- text (font_text.c) --- */
/* Unkerned advance of the tofu box at `font_px`, device pixels. */
int rmgui__font_tofu_advance(const rmgui_font_face_t *face, int font_px);

/* Face token of non-ASCII `codepoint` through the optional bounded cache. Out
 * of line: inlined into the shaper's fill it costs the ASCII fast path its
 * register allocation. */
unsigned rmgui__font_metrics_token(rmgui_font_metrics_t *metrics,
                                   const rmgui_font_face_t *face,
                                   unsigned codepoint);

/* Bind the optional cache identically for measurement and drawing. */
static inline void rmgui__font_metrics_bind(rmgui_font_metrics_t *metrics,
    const rmgui_font_t *font, const rmgui_font_face_t *face, int font_px)
{
    const unsigned char *fid = rmgui__font_face_id(face);
    if (metrics && (metrics->cached_font != font ||
                    metrics->face_data != fid ||
                    metrics->font_px != font_px)) {
        for (unsigned i = 0; i < RMGUI_FONT_METRICS_PAIRS; ++i)
            metrics->pairs[i].valid = 0;
        for (unsigned i = 0; i < RMGUI_FONT_METRICS_TOKENS; ++i)
            metrics->tokens[i].codepoint = 0;
        metrics->cached_font = font;
        metrics->face_data = fid;
        metrics->font_px = font_px;
    }
}

/* --- the shaping cursor, inline so every fold compiles to one loop --- */

static inline int rmgui__font_round_float(float value)
{
    double widened = (double)value;
    if (widened >= (double)INT_MAX)
        return INT_MAX;
    if (widened <= (double)INT_MIN)
        return INT_MIN;
    return widened >= 0.0 ? (int)(widened + 0.5) : (int)(widened - 0.5);
}

static inline unsigned rmgui__font_slot(uint32_t codepoint)
{
    if (codepoint - 0x20u <= 0x7eu - 0x20u)
        return codepoint - 0x20u;
    if (codepoint - 0x80u <= 0x17fu - 0x80u)
        return RMGUI_FONT_SLOT_LATIN + (codepoint - 0x80u);
    if (codepoint - 0x2010u <= 0x2015u - 0x2010u)
        return RMGUI_FONT_SLOT_DASH + (codepoint - 0x2010u);
    if (codepoint - 0x2018u <= 0x201fu - 0x2018u)
        return RMGUI_FONT_SLOT_QUOTE + (codepoint - 0x2018u);
    if (codepoint == 0x2022u)
        return RMGUI_FONT_SLOT_BULLET;
    if (codepoint == 0x2026u)
        return RMGUI_FONT_SLOT_ELLIPSIS;
    if (codepoint == RMGUI_FONT_REPLACEMENT)
        return RMGUI_FONT_SLOT_REPLACEMENT;
    if (codepoint == 0x200du || codepoint == 0xfe0eu || codepoint == 0xfe0fu)
        return RMGUI_FONT_ZERO_TOKEN;
    if (codepoint - 0x2190u <= 0x21ffu - 0x2190u ||
        codepoint - 0x2300u <= 0x23ffu - 0x2300u ||
        codepoint - 0x2600u <= 0x27bfu - 0x2600u ||
        codepoint - 0x2b00u <= 0x2bffu - 0x2b00u ||
        codepoint - 0x1f000u <= 0x1faffu - 0x1f000u)
        return codepoint;
    return RMGUI_FONT_SLOT_OTHER;
}

/* The slot and byte span of the codepoint at text[0, len), len >= 1. An
 * ill-formed maximal subpart is U+FFFD spanning that subpart. */
static inline unsigned rmgui__font_decode(const unsigned char *text,
                                          size_t len, uint8_t *span)
{
    unsigned lead = text[0];
    uint32_t codepoint;
    size_t need;
    unsigned first_min = 0x80u, first_max = 0xbfu;

    *span = 1;
    if (lead <= 0x7fu)
        return rmgui__font_slot(lead);
    if (lead >= 0xc2u && lead <= 0xdfu) {
        codepoint = lead & 0x1fu;
        need = 2;
    } else if (lead >= 0xe0u && lead <= 0xefu) {
        codepoint = lead & 0x0fu;
        need = 3;
        first_min = lead == 0xe0u ? 0xa0u : first_min;
        first_max = lead == 0xedu ? 0x9fu : first_max;
    } else if (lead >= 0xf0u && lead <= 0xf4u) {
        codepoint = lead & 0x07u;
        need = 4;
        first_min = lead == 0xf0u ? 0x90u : first_min;
        first_max = lead == 0xf4u ? 0x8fu : first_max;
    } else {
        return RMGUI_FONT_SLOT_REPLACEMENT;
    }
    for (size_t i = 1; i < need; ++i) {
        unsigned lo = i == 1 ? first_min : 0x80u;
        unsigned hi = i == 1 ? first_max : 0xbfu;
        if (i >= len || text[i] < lo || text[i] > hi)
            return RMGUI_FONT_SLOT_REPLACEMENT;
        codepoint = (codepoint << 6) | (text[i] & 0x3fu);
        *span = (uint8_t)(i + 1);
    }
    return rmgui__font_slot(codepoint);
}

/* Shaping cursor over text[offset, limit): yields each codepoint's slot,
 * byte span and advance (kerned with its successor inside `limit`),
 * decoding every byte once. The pending codepoint at `offset` is decoded
 * iff `span` != 0. `limit` may grow between steps. (units, px) memoizes
 * the last unit-to-pixel rounding; units == INT_MIN means none.
 * `advances`, when not NULL, holds the unkerned ASCII advances at `scale`. */
typedef struct {
    const rmgui_font_face_t *face;
    rmgui_font_metrics_t *metrics;
    const uint16_t *advances;
    const unsigned char *bytes;
    size_t limit;
    size_t offset;
    float scale;
    int units, px;
    unsigned slot;
    uint8_t span;
} rmgui_font_shaper_t;

typedef struct {
    size_t offset;   /* first byte of the codepoint */
    size_t next;     /* one past its last byte */
    unsigned slot;
    int advance;     /* device pixels, >= 0 */
} rmgui_font_step_t;

/* Starts at `offset` with nothing decoded. `scale` is
 * rmgui__font_face_scale(face, (float)font_px) for a valid size of the
 * installed `face`. */
static inline void rmgui__font_shaper_init(rmgui_font_shaper_t *shaper,
    const rmgui_font_face_t *face, const char *text, size_t offset,
    size_t limit, float scale)
{
    shaper->face = face;
    shaper->metrics = NULL;
    shaper->advances = NULL;
    shaper->bytes = (const unsigned char *)text;
    shaper->limit = limit;
    shaper->offset = offset;
    shaper->scale = scale;
    shaper->units = INT_MIN;
    shaper->px = 0;
    shaper->slot = 0;
    shaper->span = 0;
}

static inline int rmgui__font_shaper_fill(rmgui_font_shaper_t *shaper)
{
    if (shaper->span == 0 && shaper->offset < shaper->limit) {
        unsigned token = rmgui__font_decode(
            shaper->bytes + shaper->offset, shaper->limit - shaper->offset,
            &shaper->span);
        if (token >= RMGUI_FONT_SLOTS && token != RMGUI_FONT_ZERO_TOKEN)
            token = rmgui__font_metrics_token(shaper->metrics, shaper->face,
                                              token);
        shaper->slot = token;
    }
    return shaper->span != 0;
}

/* Set bits of `word`. */
static inline unsigned rmgui__font_bits(uint32_t word)
{
    word -= (word >> 1) & 0x55555555u;
    word = (word & 0x33333333u) + ((word >> 2) & 0x33333333u);
    word = (word + (word >> 4)) & 0x0f0f0f0fu;
    return (word * 0x01010101u) >> 24;
}

/* Kerning of slot `slot` followed by slot `next` (-1: none), font units. An
 * ASCII pair whose bit is clear kerns by 0 whatever the slots hold. */
static inline int rmgui__font_pair_kern(const rmgui_font_face_t *face,
                                        unsigned slot, int next)
{
    const rmgui_font_slot_t *slots = face->slots;
    if (next < 0)
        return 0;
    if (slot < RMGUI_FONT_SLOT_LATIN && (unsigned)next < RMGUI_FONT_SLOT_LATIN) {
        unsigned word = (unsigned)next >> 5, bit = (unsigned)next & 31u;
        uint32_t row = face->ascii_pairs[slot][word];
        if (!((row >> bit) & 1u) || !slots[slot].kerns || slots[next].glyph == 0)
            return 0;
        unsigned base = face->ascii_kern_base[slot][word];
        if (base != RMGUI_FONT_KERN_QUERY)
            return face->ascii_kern[base + rmgui__font_bits(row & ((1u << bit) - 1u))];
    } else if (!slots[slot].kerns || slots[next].glyph == 0) {
        return 0;
    }
    return rmgui__font_face_kern(face, slots[slot].glyph, slots[next].glyph);
}

/* Advance of a token followed by `next` (-1: none), in device pixels. */
static inline int rmgui__font_shaper_advance_uncached(rmgui_font_shaper_t *shaper,
                                                      unsigned slot, int next)
{
    const rmgui_font_face_t *face = shaper->face;
    if (slot == RMGUI_FONT_ZERO_TOKEN)
        return 0;
    if (slot >= RMGUI_FONT_GLYPH_TOKEN) {
        int px = rmgui__font_round_float(
            (float)rmgui__font_face_advance(face, slot) * shaper->scale);
        return px > 0 ? px : 1;
    }
    if (next >= (int)RMGUI_FONT_SLOTS)
        next = -1;
    int kern = rmgui__font_pair_kern(face, slot, next);
    if (kern == 0 && slot < RMGUI_FONT_SLOT_LATIN && shaper->advances)
        return shaper->advances[slot];
    int units = face->slots[slot].advance + kern;
    if (units != shaper->units) {
        int px = rmgui__font_round_float((float)units * shaper->scale);
        shaper->units = units;
        shaper->px = px > 0 ? px : 1;
    }
    return shaper->px;
}

static inline int rmgui__font_shaper_advance(rmgui_font_shaper_t *shaper,
                                             unsigned slot, int next)
{
    rmgui_font_metrics_t *metrics = shaper->metrics;
    if (!metrics)
        return rmgui__font_shaper_advance_uncached(shaper, slot, next);
    uint32_t hash = slot * 2654435761u ^ (unsigned)(next + 1) * 2246822519u;
    hash ^= hash >> 16;
    unsigned home = hash & (RMGUI_FONT_METRICS_PAIRS - 1u), index = home;
    for (unsigned probe = 0; probe < RMGUI_FONT_METRICS_PROBES; ++probe) {
        index = (home + probe) & (RMGUI_FONT_METRICS_PAIRS - 1u);
        if (!metrics->pairs[index].valid)
            break;
        if (metrics->pairs[index].token == slot &&
            metrics->pairs[index].next == next)
            return metrics->pairs[index].advance;
        if (probe + 1u == RMGUI_FONT_METRICS_PROBES)
            index = home; /* Full probe window: evict its home slot. */
    }
    int advance = rmgui__font_shaper_advance_uncached(shaper, slot, next);
    metrics->pairs[index].token = slot;
    metrics->pairs[index].next = next;
    metrics->pairs[index].advance = advance;
    metrics->pairs[index].valid = 1;
    return advance;
}

/* Consumes the pending codepoint into *step; 0 once offset reaches limit. */
static inline int rmgui__font_shaper_step(rmgui_font_shaper_t *shaper,
                                          rmgui_font_step_t *step)
{
    if (!rmgui__font_shaper_fill(shaper))
        return 0;
    step->offset = shaper->offset;
    step->next = shaper->offset + shaper->span;
    step->slot = shaper->slot;
    shaper->offset = step->next;
    shaper->span = 0;
    int next = rmgui__font_shaper_fill(shaper) ? (int)shaper->slot : -1;
    step->advance = rmgui__font_shaper_advance(shaper, step->slot, next);
    return 1;
}

#endif /* RMGUI_FONT_INTERNAL_H */
