/* Memory-only 8-bit Huffman JPEG (ITU-T T.81). Sequential scans produce
 * component samples immediately; only progressive scans retain coefficients.
 * All intermediate storage belongs to one decode until a complete EOI. */
#include "image_jpeg.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#if defined(__SSE2__)
#include <emmintrin.h>
#endif

/* AVX2 paths are chosen at run time; every other build keeps SSE2. */
#if defined(__x86_64__) && defined(__SSE2__) && (defined(__GNUC__) || defined(__clang__))
#define JPEG_AVX2 1
#include <immintrin.h>
#define JPEG_TARGET_AVX2 __attribute__((target("avx2")))
#endif

/* Lookahead entries for the next JPEG_FAST_BITS bits of a scan:
 *   bits 0-5   bits a one-lookup decode consumes, else 0: a DC difference,
 *              an AC coefficient (code and amplitude), ZRL or end of block
 *   bit 6      AC end of block
 *   bits 8-15  symbol (run << 4 | size for AC)
 *   bits 16-19 code length, zero when the code is longer
 *   bits 20-31 the signed value of a one-lookup decode
 * The consumed length sits in the low bits so a shift can use it as is. */
#define JPEG_FAST_BITS 11
#define JPEG_END 64

typedef struct {
    uint32_t *fast; /* 1 << JPEG_FAST_BITS lookahead entries */
    unsigned limit[17], first[17], index[17];
    const uint8_t *values;
} jpeg_huffman_t;

typedef struct {
    unsigned id, h, v, table;
    unsigned width, height, stride, rows;
    int predictor;
    uint8_t precision[64]; /* last Al + 1 per spectral position, zero if unseen */
    uint16_t quant[64];
    int16_t *blocks;
    uint8_t *samples;
} jpeg_component_t;

typedef struct {
    const uint8_t *p, *end;
    uint64_t cache;
    unsigned bits;
} jpeg_reader_t;

typedef struct {
    jpeg_reader_t in;
    jpeg_huffman_t dc[4], ac[4];
    uint32_t *fast; /* lookahead storage for all eight tables, from the first DHT */
    uint16_t quant[4][64];
    jpeg_component_t plane[4];
    unsigned count, hmax, vmax, interval;
    int width, height, progressive, orientation, jfif, adobe;
} jpeg_t;

static const uint8_t zigzag[64] = {
     0, 1, 8,16, 9, 2, 3,10, 17,24,32,25,18,11, 4, 5,
    12,19,26,33,40,48,41,34, 27,20,13, 6, 7,14,21,28,
    35,42,49,56,57,50,43,36, 29,22,15,23,30,37,44,51,
    58,59,52,45,38,31,39,46, 53,60,61,54,47,55,62,63
};

static unsigned be16(const uint8_t *p)
{
    return (unsigned)p[0] * 256 + p[1];
}

static unsigned exif_u16(const uint8_t *p, int little)
{
    return little ? (unsigned)p[0] | (unsigned)p[1] << 8
                  : (unsigned)p[0] << 8 | p[1];
}

static uint32_t exif_u32(const uint8_t *p, int little)
{
    return little ? (uint32_t)p[0] | (uint32_t)p[1] << 8 |
                       (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24
                  : (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
                       (uint32_t)p[2] << 8 | p[3];
}

static int exif_orientation(const uint8_t *p, size_t n)
{
    if (n < 14 || memcmp(p, "Exif\0\0", 6) != 0)
        return 1;
    p += 6;
    n -= 6;
    int little = p[0] == 'I' && p[1] == 'I';
    if ((!little && !(p[0] == 'M' && p[1] == 'M')) ||
        exif_u16(p + 2, little) != 42)
        return 1;
    uint32_t offset = exif_u32(p + 4, little);
    if (offset > n - 2)
        return 1;
    size_t entries = exif_u16(p + offset, little);
    size_t pos = (size_t)offset + 2;
    if (entries > (n - pos) / 12)
        return 1;
    for (size_t i = 0; i < entries; ++i, pos += 12) {
        const uint8_t *entry = p + pos;
        if (exif_u16(entry, little) == 0x112 &&
            exif_u16(entry + 2, little) == 3 &&
            exif_u32(entry + 4, little) == 1) {
            unsigned value = exif_u16(entry + 8, little);
            return value >= 1 && value <= 8 ? (int)value : 1;
        }
    }
    return 1;
}

static int jpeg_sniff(const uint8_t *bytes, size_t length)
{
    return bytes != NULL && length >= 3 && bytes[0] == 0xff &&
           bytes[1] == 0xd8 && bytes[2] == 0xff;
}

static int dimensions_accepted(int width, int height,
                               const rmgui_image_limits_t *limits)
{
    if (width <= 0 || height <= 0 || width > limits->max_dimension ||
        height > limits->max_dimension)
        return 0;
    uint64_t pixels = (uint64_t)(unsigned)width * (unsigned)height;
    return pixels <= limits->max_pixels && pixels <= INT_MAX / 4 &&
           pixels <= SIZE_MAX / 4;
}

static int frame(jpeg_t *j, const uint8_t *p, size_t n, const rmgui_image_limits_t *limits)
{
    if (j->count || n < 6 || p[0] != 8 || (p[5] != 1 && p[5] != 3 && p[5] != 4) ||
        n != 6u + 3u * p[5])
        return 0;
    j->height = (int)be16(p + 1);
    j->width = (int)be16(p + 3);
    if (!dimensions_accepted(j->width, j->height, limits))
        return 0;
    j->count = p[5];
    p += 6;
    for (unsigned i = 0; i < j->count; ++i, p += 3) {
        jpeg_component_t *c = &j->plane[i];
        c->id = p[0];
        c->h = p[1] >> 4;
        c->v = p[1] & 15;
        c->table = p[2];
        if (!c->h || c->h > 4 || !c->v || c->v > 4 || c->table >= 4)
            return 0;
        for (unsigned k = 0; k < i; ++k)
            if (j->plane[k].id == c->id)
                return 0;
        if (c->h > j->hmax) j->hmax = c->h;
        if (c->v > j->vmax) j->vmax = c->v;
    }
    for (unsigned i = 0; i < j->count; ++i) {
        jpeg_component_t *c = &j->plane[i];
        if (j->hmax % c->h || j->vmax % c->v)
            return 0;
        c->width = (j->width * c->h + j->hmax - 1) / j->hmax;
        c->height = (j->height * c->v + j->vmax - 1) / j->vmax;
        /* Interleaved scans include whole MCUs, even at partial edges. */
        c->stride = ((j->width - 1) / (8 * j->hmax) + 1) * 8 * c->h;
        c->rows = ((j->height - 1) / (8 * j->vmax) + 1) * 8 * c->v;
    }
    return 1;
}

static int quant_tables(jpeg_t *j, const uint8_t *p, size_t n)
{
    while (n) {
        unsigned table = *p & 15, size = (*p >> 4) + 1;
        if (table >= 4 || size > 2 || n < 1 + 64 * size)
            return 0;
        ++p;
        for (unsigned k = 0; k < 64; ++k, p += size) {
            unsigned value = size == 1 ? *p : be16(p);
            if (!value)
                return 0;
            j->quant[table][zigzag[k]] = (uint16_t)value;
        }
        n -= 1 + 64 * size;
    }
    return 1;
}

static inline int extend(int value, unsigned bits)
{
    return value < (1 << (bits - 1)) ? value + 1 - (1 << bits) : value;
}

static void fill(uint32_t *entry, unsigned count, uint32_t value)
{
    unsigned i = 0;
#if defined(__SSE2__)
    __m128i v = _mm_set1_epi32((int)value);
    for (; i + 4 <= count; i += 4)
        _mm_storeu_si128((__m128i *)(entry + i), v);
#endif
    for (; i < count; ++i)
        entry[i] = value;
}

static int huffman_tables(jpeg_t *j, const uint8_t *p, size_t n)
{
    while (n) {
        unsigned type = *p >> 4, id = *p & 15;
        if (n < 17 || type > 1 || id >= 4)
            return 0;
        jpeg_huffman_t *t = type ? &j->ac[id] : &j->dc[id];
        if (!j->fast) {
            j->fast = malloc(sizeof *j->fast << (JPEG_FAST_BITS + 3));
            if (!j->fast)
                return 0;
        }
        t->fast = j->fast + ((type * 4 + id) << JPEG_FAST_BITS);
        t->values = p + 17;
        unsigned code = 0, count = 0, covered = 0;
        for (unsigned len = 1; len <= 16; ++len) {
            unsigned entries = p[len];
            /* No code may consist solely of ones (the entropy padding). */
            if (code + entries >= (1u << len) || count + entries > 256 ||
                count + entries > n - 17)
                return 0;
            t->first[len] = code;
            t->limit[len] = code + entries;
            t->index[len] = count;
            if (len <= JPEG_FAST_BITS) {
                unsigned spare = JPEG_FAST_BITS - len;
                for (unsigned i = 0; i < entries; ++i) {
                    unsigned sym = t->values[count + i];
                    unsigned size = type ? sym & 15 : sym;
                    /* Other AC run codes, and values past the lookahead,
                     * take the generic path. */
                    unsigned fused = 0, flags = 0;
                    if (type && !size) {
                        if (sym == 0xf0 || !sym)
                            fused = len;
                        if (!sym)
                            flags = JPEG_END;
                    } else if (size <= spare) {
                        fused = len + size;
                    }
                    uint32_t e = fused | flags | sym << 8 | len << 16;
                    uint32_t *entry = t->fast + ((code + i) << spare);
                    if (!fused || !size) {
                        fill(entry, 1u << spare, e);
                        continue;
                    }
                    /* Each amplitude owns a run of the remaining lookahead. */
                    unsigned run = 1u << (spare - size);
                    for (unsigned a = 0; a < 1u << size; ++a)
                        fill(entry + a * run, run, e | (uint32_t)extend((int)a, size) << 20);
                }
                if (len == JPEG_FAST_BITS)
                    covered = code + entries;
            }
            count += entries;
            code = (code + entries) * 2;
        }
        if (!count)
            return 0;
        /* Prefixes of longer codes and of the all-ones padding. */
        fill(t->fast + covered, (1u << JPEG_FAST_BITS) - covered, 0);
        n -= 17 + count;
        p += 17 + count;
    }
    return 1;
}

/* The scan loops keep their reader in registers: every helper that takes
 * its address is inlined, and the byte-wise path copies it by value. */
#if defined(__GNUC__) || defined(__clang__)
#define JPEG_INLINE static inline __attribute__((always_inline))
#else
#define JPEG_INLINE static inline
#endif

/* The next unread bit is the MSB of cache. Bits after the first 'bits' are
 * zero or the stream's following bits, so a refill may OR them again.
 * Never consume a marker or invent entropy at EOF. FF 00 encodes a
 * literal FF inside a scan. */
static jpeg_reader_t refill_bytes(jpeg_reader_t r)
{
    while (r.bits < 56 && r.p < r.end) {
        unsigned byte = *r.p;
        if (byte == 255) {
            if (r.end - r.p < 2 || r.p[1] != 0)
                break;
            ++r.p;
        }
        ++r.p;
        r.cache |= (uint64_t)byte << (56 - r.bits);
        r.bits += 8;
    }
    return r;
}

static inline uint64_t be64(const uint8_t *p)
{
    return (uint64_t)p[0] << 56 | (uint64_t)p[1] << 48 | (uint64_t)p[2] << 40 |
           (uint64_t)p[3] << 32 | (uint64_t)p[4] << 24 | (uint64_t)p[5] << 16 |
           (uint64_t)p[6] << 8 | p[7];
}

/* Eight bytes without FF can only be entropy data: take whole bytes until
 * the cache holds at least 56 bits. The byte-wise path also stops at 56,
 * so bits stays below 64 and the shift is defined. */
JPEG_INLINE int refill_word(jpeg_reader_t *r)
{
    if (r->end - r->p < 8)
        return 0;
    uint64_t word = be64(r->p);
    if ((~word - UINT64_C(0x0101010101010101)) & word & UINT64_C(0x8080808080808080))
        return 0;
    r->cache |= word >> r->bits;
    r->p += (63 - r->bits) >> 3;
    r->bits |= 56;
    return 1;
}

/* Fill to at least 56 bits unless a marker or the end of data is nearer. */
JPEG_INLINE void refill(jpeg_reader_t *r)
{
    if (!refill_word(r))
        *r = refill_bytes(*r);
}

/* Top up before every symbol: away from markers this has no
 * data-dependent branch, unlike refilling below a threshold. */
JPEG_INLINE void top_up(jpeg_reader_t *r)
{
    if (!refill_word(r) && r->bits < 26)
        *r = refill_bytes(*r);
}

JPEG_INLINE void skip(jpeg_reader_t *r, unsigned bits)
{
    r->cache <<= bits;
    r->bits -= bits;
}

JPEG_INLINE int take(jpeg_reader_t *r, unsigned bits)
{
    if (!bits)
        return 0;
    if (r->bits < bits) {
        refill(r);
        if (r->bits < bits)
            return -1;
    }
    int value = (int)(r->cache >> (64 - bits));
    skip(r, bits);
    return value;
}

JPEG_INLINE uint32_t lookahead(const jpeg_reader_t *r, const jpeg_huffman_t *t)
{
    return t->fast[r->cache >> (64 - JPEG_FAST_BITS)];
}

JPEG_INLINE int symbol(jpeg_reader_t *r, const jpeg_huffman_t *t)
{
    if (r->bits < 16)
        refill(r);
    uint32_t entry = lookahead(r, t);
    unsigned len = entry >> 16 & 15;
    if (len) {
        if (len > r->bits)
            return -1;
        skip(r, len);
        return (int)(entry >> 8 & 255);
    }
    for (len = JPEG_FAST_BITS + 1; len <= 16 && len <= r->bits; ++len) {
        unsigned code = (unsigned)(r->cache >> (64 - len));
        if (code < t->limit[len]) {
            skip(r, len);
            return t->values[t->index[len] + code - t->first[len]];
        }
    }
    return -1;
}

typedef struct {
    jpeg_component_t *plane;
    const jpeg_huffman_t *dc, *ac;
} jpeg_channel_t;

typedef struct {
    jpeg_channel_t channel[4];
    unsigned count, first, last, high, low, eob;
} jpeg_scan_t;

static int scan_header(jpeg_t *j, jpeg_scan_t *s, const uint8_t *p, size_t n)
{
    if (n < 4 || !p[0] || p[0] > j->count || n != 4u + 2u * p[0])
        return 0;
    s->count = p[0];
    s->first = p[n - 3];
    s->last = p[n - 2];
    s->high = p[n - 1] >> 4;
    s->low = p[n - 1] & 15;
    if (j->progressive) {
        if (s->first > s->last || s->last > 63 ||
            (s->first == 0 ? s->last != 0 : s->count != 1) ||
            s->low > 13 || (s->high && s->high != s->low + 1))
            return 0;
    } else if (s->first || s->last != 63 || s->high || s->low) {
        return 0;
    }
    unsigned blocks = 0;
    for (unsigned i = 0; i < s->count; ++i) {
        unsigned id = p[1 + 2 * i], tables = p[2 + 2 * i];
        unsigned index = 0;
        while (index < j->count && j->plane[index].id != id)
            ++index;
        if (index == j->count || (tables >> 4) >= 4 || (tables & 15) >= 4)
            return 0;
        jpeg_component_t *c = &j->plane[index];
        jpeg_channel_t *ch = &s->channel[i];
        ch->plane = c;
        ch->dc = &j->dc[tables >> 4];
        ch->ac = &j->ac[tables & 15];
        if ((!s->first && !s->high && !ch->dc->values) ||
            (s->last && !ch->ac->values) || (s->first && !c->precision[0]))
            return 0;
        blocks += c->h * c->v;
        if (s->count > 1 && blocks > 10)
            return 0;
        /* Latch quantization on the first scan of each component. */
        if (!c->precision[0]) {
            if (!j->quant[c->table][0] || s->high)
                return 0;
            memcpy(c->quant, j->quant[c->table], sizeof c->quant);
            size_t area = (size_t)c->stride * c->rows;
            if (j->progressive) {
                c->blocks = calloc(area, sizeof *c->blocks);
                if (!c->blocks)
                    return 0;
            } else {
                c->samples = malloc(area);
                if (!c->samples)
                    return 0;
            }
        }
        /* Reject duplicate components, overlapping first scans and skipped
         * refinement planes. No coefficient may be refined twice at one bit. */
        for (unsigned k = s->first; k <= s->last; ++k) {
            if (c->precision[k] != (s->high ? s->high + 1 : 0))
                return 0;
            c->precision[k] = (uint8_t)(s->low + 1);
        }
        c->predictor = 0;
    }
    return 1;
}

static int dc_value(jpeg_reader_t *r, const jpeg_channel_t *ch, int16_t *block,
                    const jpeg_scan_t *s)
{
    int step = 1 << s->low;
    if (s->high) {
        int bit = take(r, 1);
        if (bit < 0)
            return 0;
        /* DC refinement appends a bit to a signed two's-complement value. */
        block[0] = (int16_t)(block[0] + bit * step);
        return 1;
    }
    int bits = symbol(r, ch->dc);
    if (bits < 0 || bits > 11)
        return 0;
    if (bits) {
        int v = take(r, (unsigned)bits);
        if (v < 0)
            return 0;
        ch->plane->predictor += extend(v, (unsigned)bits);
    }
    int dc = ch->plane->predictor * step;
    if (dc < INT16_MIN || dc > INT16_MAX)
        return 0;
    block[0] = (int16_t)dc;
    return 1;
}

/* EOB runs include the current block. A sequential scan only permits EOB
 * and ZRL for zero-size symbols; progressive runs can span several blocks. */
static int eob_run(jpeg_reader_t *r, jpeg_scan_t *s, unsigned bits)
{
    int extra = take(r, bits);
    if (extra < 0)
        return 0;
    s->eob = (1u << bits) + (unsigned)extra;
    return 1;
}

/* Progressive first AC scans. Fused lookahead entries already hold the
 * run and the unshifted coefficient. */
static int ac_values(jpeg_reader_t *r, const jpeg_huffman_t *table, int16_t *block,
                     jpeg_scan_t *s)
{
    if (s->eob) {
        --s->eob;
        return 1;
    }
    unsigned k = s->first ? s->first : 1;
    while (k <= s->last) {
        if (r->bits < 26)
            refill(r);
        uint32_t entry = lookahead(r, table);
        unsigned total = entry & 63;
        int v;
        if (total && total <= r->bits) {
            skip(r, total);
            if (entry & JPEG_END)
                return 1;
            k += entry >> 12 & 15;
            if (k > s->last)
                return 0;
            v = (int32_t)entry >> 20;
        } else {
            int rs = symbol(r, table);
            if (rs < 0)
                return 0;
            unsigned run = (unsigned)rs >> 4, bits = rs & 15;
            if (!bits) {
                if (run == 15) {
                    k += 16;
                    if (k > s->last + 1)
                        return 0;
                    continue;
                }
                if (!run)
                    return 1;
                if (!s->first || !eob_run(r, s, run))
                    return 0;
                --s->eob;
                return 1;
            }
            k += run;
            if (bits > 10 || k > s->last)
                return 0;
            v = take(r, bits);
            if (v < 0)
                return 0;
            v = extend(v, bits);
        }
        v *= 1 << s->low;
        if (v < -INT16_MAX || v > INT16_MAX)
            return 0;
        block[zigzag[k++]] = (int16_t)v;
    }
    return 1;
}

static int correction(jpeg_reader_t *r, int16_t *value, int step)
{
    int bit = take(r, 1);
    if (bit < 0)
        return 0;
    if (bit)
        *value = (int16_t)(*value + (*value < 0 ? -step : step));
    return 1;
}

static int refine_ac(jpeg_reader_t *r, const jpeg_huffman_t *table, int16_t *block,
                     jpeg_scan_t *s)
{
    unsigned k = s->first;
    int step = 1 << s->low;
    while (!s->eob && k <= s->last) {
        int rs = symbol(r, table);
        if (rs < 0 || (rs & 15) > 1)
            return 0;
        unsigned run = (unsigned)rs >> 4;
        int add = 0;
        if (rs & 1) {
            int sign = take(r, 1);
            if (sign < 0)
                return 0;
            add = sign ? step : -step;
        } else if (run != 15) {
            if (!eob_run(r, s, run))
                return 0;
            break;
        }
        /* Count only zeros; nonzero coefficients consume correction bits.
         * For ZRL the sixteenth zero stays zero. */
        for (;;) {
            if (k > s->last)
                return 0;
            int16_t *v = &block[zigzag[k++]];
            if (*v) {
                if (!correction(r, v, step))
                    return 0;
            } else if (run) {
                --run;
            } else {
                *v = (int16_t)add;
                break;
            }
        }
    }
    if (s->eob) {
        for (; k <= s->last; ++k) {
            int16_t *v = &block[zigzag[k]];
            if (*v && !correction(r, v, step))
                return 0;
        }
        --s->eob;
    }
    return 1;
}

static inline uint8_t clip(int64_t v)
{
    return v < 0 ? 0 : v > 255 ? 255 : (uint8_t)v;
}

/* Separable Loeffler inverse DCT. Cosine factors use 13 fractional bits;
 * retain two more bits after the column pass and remove the 8x scale in
 * the row pass. Wide products also cover 16-bit quantization tables. */
static inline void idct_pass(const int64_t x[8], int64_t y[8], unsigned shift)
{
    int64_t sum = (x[0] + x[4]) * 8192 + (1 << (shift - 1));
    int64_t diff = (x[0] - x[4]) * 8192 + (1 << (shift - 1));
    int64_t rot = (x[2] + x[6]) * 4433;
    int64_t a = rot + x[2] * 6270, b = rot - x[6] * 15137;
    int64_t even[4] = {sum + a, diff + b, diff - b, sum - a};

    int64_t u = x[1] + x[5], v = x[3] + x[7];
    int64_t shared = (u + v) * 9633;
    int64_t outer = (x[1] + x[7]) * 7373;
    int64_t inner = (x[3] + x[5]) * 20995;
    int64_t left = shared - u * 3196, right = shared - v * 16069;
    int64_t odd[4] = {
        left + x[1] * 12299 - outer, right + x[3] * 25172 - inner,
        left + x[5] * 16819 - inner, right + x[7] * 2446 - outer
    };
    for (unsigned k = 0; k < 4; ++k) {
        y[k] = (even[k] + odd[k]) >> shift;
        y[7 - k] = (even[k] - odd[k]) >> shift;
    }
}

#if defined(__SSE2__)
static inline __m128i dot_pair(__m128i pair, int a, int b)
{
    return _mm_madd_epi16(pair, _mm_set_epi16(b, a, b, a, b, a, b, a));
}

/* Four parallel transforms. Expand the rotations in idct_pass into pairs
 * of weights for PMADDWD. The largest absolute row sum is below 62,000,
 * so even full-range signed 16-bit inputs fit the rounded 32-bit sum. */
JPEG_INLINE void idct_four(__m128i x04, __m128i x26, __m128i x13, __m128i x57,
                             __m128i y[8], int shift)
{
    __m128i bias = _mm_set1_epi32(1 << (shift - 1));
    __m128i sum = _mm_add_epi32(bias, dot_pair(x04, 8192, 8192));
    __m128i diff = _mm_add_epi32(bias, dot_pair(x04, 8192, -8192));
    __m128i a = dot_pair(x26, 10703, 4433), b = dot_pair(x26, 4433, -10704);
    __m128i even[4] = {
        _mm_add_epi32(sum, a), _mm_add_epi32(diff, b),
        _mm_sub_epi32(diff, b), _mm_sub_epi32(sum, a)
    };
    __m128i odd[4] = {
        _mm_add_epi32(dot_pair(x13, 11363, 9633), dot_pair(x57, 6437, 2260)),
        _mm_add_epi32(dot_pair(x13, 9633, -2259), dot_pair(x57, -11362, -6436)),
        _mm_add_epi32(dot_pair(x13, 6437, -11362), dot_pair(x57, 2261, 9633)),
        _mm_add_epi32(dot_pair(x13, 2260, -6436), dot_pair(x57, 9633, -11363))
    };
#pragma GCC unroll 4
    for (unsigned k = 0; k < 4; ++k) {
        y[k] = _mm_srai_epi32(_mm_add_epi32(even[k], odd[k]), shift);
        y[7 - k] = _mm_srai_epi32(_mm_sub_epi32(even[k], odd[k]), shift);
    }
}

JPEG_INLINE void idct_transpose(__m128i x[8], int shift)
{
    __m128i lo[8], hi[8], a[8], b[8];
    idct_four(_mm_unpacklo_epi16(x[0], x[4]), _mm_unpacklo_epi16(x[2], x[6]),
              _mm_unpacklo_epi16(x[1], x[3]), _mm_unpacklo_epi16(x[5], x[7]), lo, shift);
    idct_four(_mm_unpackhi_epi16(x[0], x[4]), _mm_unpackhi_epi16(x[2], x[6]),
              _mm_unpackhi_epi16(x[1], x[3]), _mm_unpackhi_epi16(x[5], x[7]), hi, shift);
#pragma GCC unroll 4
    for (unsigned i = 0; i < 8; i += 2) {
        __m128i u = _mm_packs_epi32(lo[i], hi[i]);
        __m128i v = _mm_packs_epi32(lo[i + 1], hi[i + 1]);
        a[i] = _mm_unpacklo_epi16(u, v);
        a[i + 1] = _mm_unpackhi_epi16(u, v);
    }
#pragma GCC unroll 2
    for (unsigned i = 0; i < 8; i += 4) {
        b[i] = _mm_unpacklo_epi32(a[i], a[i + 2]);
        b[i + 1] = _mm_unpackhi_epi32(a[i], a[i + 2]);
        b[i + 2] = _mm_unpacklo_epi32(a[i + 1], a[i + 3]);
        b[i + 3] = _mm_unpackhi_epi32(a[i + 1], a[i + 3]);
    }
#pragma GCC unroll 4
    for (unsigned i = 0; i < 4; ++i) {
        x[2 * i] = _mm_unpacklo_epi64(b[i], b[i + 4]);
        x[2 * i + 1] = _mm_unpackhi_epi64(b[i], b[i + 4]);
    }
}

static inline int idct_sse2(const int16_t *block, const uint16_t *quant,
                            uint8_t *out, unsigned stride)
{
    __m128i x[8], zero = _mm_setzero_si128(), overflow = zero;
#pragma GCC unroll 8
    for (unsigned i = 0; i < 8; ++i) {
        __m128i v = _mm_loadu_si128((const __m128i *)(block + 8 * i));
        __m128i q = _mm_loadu_si128((const __m128i *)(quant + 8 * i));
        x[i] = _mm_mullo_epi16(v, q);
        __m128i high = _mm_mulhi_epi16(v, q);
        overflow = _mm_or_si128(overflow, _mm_srai_epi16(q, 15));
        overflow = _mm_or_si128(overflow, _mm_xor_si128(high, _mm_srai_epi16(x[i], 15)));
    }
    idct_transpose(x, 11);
    /* Recompute wide if a quantizer or product did not fit, or if the
     * column pass could have saturated. The row pass needs no narrowing. */
#pragma GCC unroll 8
    for (unsigned i = 0; i < 8; ++i) {
        __m128i magnitude = _mm_xor_si128(x[i], _mm_srai_epi16(x[i], 15));
        overflow = _mm_or_si128(overflow, _mm_cmpeq_epi16(magnitude, _mm_set1_epi16(32767)));
    }
    if (_mm_movemask_epi8(_mm_cmpeq_epi16(overflow, zero)) != 65535)
        return 0;
    idct_transpose(x, 18);
#pragma GCC unroll 8
    for (unsigned i = 0; i < 8; ++i) {
        __m128i row = _mm_add_epi16(x[i], _mm_set1_epi16(128));
        _mm_storel_epi64((__m128i *)(out + i * stride), _mm_packus_epi16(row, row));
    }
    return 1;
}
#endif

static void idct(const int16_t *block, const uint16_t *quant, uint8_t *out, unsigned stride)
{
#if defined(__SSE2__)
    if (idct_sse2(block, quant, out, stride))
        return;
#endif
    int64_t temp[8][8], x[8], y[8];
    for (unsigned col = 0; col < 8; ++col) {
        const int16_t *p = block + col;
        x[0] = (int64_t)*p * quant[col];
        if (!(p[8] | p[16] | p[24] | p[32] | p[40] | p[48] | p[56])) {
            for (unsigned i = 0; i < 8; ++i)
                temp[i][col] = x[0] * 4;
        } else {
            for (unsigned i = 1; i < 8; ++i)
                x[i] = (int64_t)p[i * 8] * quant[col + i * 8];
            idct_pass(x, y, 11);
            for (unsigned i = 0; i < 8; ++i)
                temp[i][col] = y[i];
        }
    }
    for (unsigned row = 0; row < 8; ++row) {
        idct_pass(temp[row], y, 18);
        for (unsigned i = 0; i < 8; ++i)
            out[row * stride + i] = clip(y[i] + 128);
    }
}

/* Explicit stores: GCC turns a 128-byte memset into rep stos, whose
 * startup cost per block is larger than the stores themselves. */
static inline void clear_block(int16_t *block)
{
#if defined(__SSE2__)
#pragma GCC unroll 8
    for (unsigned i = 0; i < 8; ++i)
        _mm_storeu_si128((__m128i *)(block + 8 * i), _mm_setzero_si128());
#else
    memset(block, 0, 64 * sizeof *block);
#endif
}

/* A block with only a DC term is flat: both passes of idct() reduce to
 * rounding dc * quant / 8. */
static void idct_dc(int dc, unsigned quant, uint8_t *out, unsigned stride)
{
    uint8_t value = clip((((int64_t)dc * quant + 4) >> 3) + 128);
    for (unsigned row = 0; row < 8; ++row)
        memset(out + row * stride, value, 8);
}

typedef struct {
    const int16_t *block;
    const uint16_t *quant;
    uint8_t *out;
    unsigned stride;
} jpeg_idct_t;

#if defined(JPEG_AVX2)
static inline int jpeg_avx2(void)
{
    return __builtin_cpu_supports("avx2");
}

JPEG_TARGET_AVX2 static inline __m256i dot_pair2(__m256i pair, int a, int b)
{
    return _mm256_madd_epi16(pair, _mm256_set1_epi32((int)((uint32_t)(uint16_t)a | (uint32_t)(uint16_t)b << 16)));
}

/* idct_four with one block per 128-bit lane. */
JPEG_TARGET_AVX2 JPEG_INLINE void idct_four2(__m256i x04, __m256i x26, __m256i x13, __m256i x57,
                                               __m256i y[8], int shift)
{
    __m256i bias = _mm256_set1_epi32(1 << (shift - 1));
    __m256i sum = _mm256_add_epi32(bias, dot_pair2(x04, 8192, 8192));
    __m256i diff = _mm256_add_epi32(bias, dot_pair2(x04, 8192, -8192));
    __m256i a = dot_pair2(x26, 10703, 4433), b = dot_pair2(x26, 4433, -10704);
    __m256i even[4] = {
        _mm256_add_epi32(sum, a), _mm256_add_epi32(diff, b),
        _mm256_sub_epi32(diff, b), _mm256_sub_epi32(sum, a)
    };
    __m256i odd[4] = {
        _mm256_add_epi32(dot_pair2(x13, 11363, 9633), dot_pair2(x57, 6437, 2260)),
        _mm256_add_epi32(dot_pair2(x13, 9633, -2259), dot_pair2(x57, -11362, -6436)),
        _mm256_add_epi32(dot_pair2(x13, 6437, -11362), dot_pair2(x57, 2261, 9633)),
        _mm256_add_epi32(dot_pair2(x13, 2260, -6436), dot_pair2(x57, 9633, -11363))
    };
#pragma GCC unroll 4
    for (unsigned k = 0; k < 4; ++k) {
        y[k] = _mm256_srai_epi32(_mm256_add_epi32(even[k], odd[k]), shift);
        y[7 - k] = _mm256_srai_epi32(_mm256_sub_epi32(even[k], odd[k]), shift);
    }
}

JPEG_TARGET_AVX2 JPEG_INLINE void idct_transpose2(__m256i x[8], int shift)
{
    __m256i lo[8], hi[8], a[8], b[8];
    idct_four2(_mm256_unpacklo_epi16(x[0], x[4]), _mm256_unpacklo_epi16(x[2], x[6]),
               _mm256_unpacklo_epi16(x[1], x[3]), _mm256_unpacklo_epi16(x[5], x[7]), lo, shift);
    idct_four2(_mm256_unpackhi_epi16(x[0], x[4]), _mm256_unpackhi_epi16(x[2], x[6]),
               _mm256_unpackhi_epi16(x[1], x[3]), _mm256_unpackhi_epi16(x[5], x[7]), hi, shift);
#pragma GCC unroll 4
    for (unsigned i = 0; i < 8; i += 2) {
        __m256i u = _mm256_packs_epi32(lo[i], hi[i]);
        __m256i v = _mm256_packs_epi32(lo[i + 1], hi[i + 1]);
        a[i] = _mm256_unpacklo_epi16(u, v);
        a[i + 1] = _mm256_unpackhi_epi16(u, v);
    }
#pragma GCC unroll 2
    for (unsigned i = 0; i < 8; i += 4) {
        b[i] = _mm256_unpacklo_epi32(a[i], a[i + 2]);
        b[i + 1] = _mm256_unpackhi_epi32(a[i], a[i + 2]);
        b[i + 2] = _mm256_unpacklo_epi32(a[i + 1], a[i + 3]);
        b[i + 3] = _mm256_unpackhi_epi32(a[i + 1], a[i + 3]);
    }
#pragma GCC unroll 4
    for (unsigned i = 0; i < 4; ++i) {
        x[2 * i] = _mm256_unpacklo_epi64(b[i], b[i + 4]);
        x[2 * i + 1] = _mm256_unpackhi_epi64(b[i], b[i + 4]);
    }
}

JPEG_TARGET_AVX2 static inline __m256i lanes(const void *low, const void *high)
{
    return _mm256_inserti128_si256(_mm256_castsi128_si256(_mm_loadu_si128((const __m128i *)low)),
                                   _mm_loadu_si128((const __m128i *)high), 1);
}

/* idct_sse2 for two blocks. Either lane's overflow sends both back. */
JPEG_TARGET_AVX2 static int idct_pair_avx2(const jpeg_idct_t *p, const jpeg_idct_t *q)
{
    __m256i x[8], overflow = _mm256_setzero_si256();
#pragma GCC unroll 8
    for (unsigned i = 0; i < 8; ++i) {
        __m256i v = lanes(p->block + 8 * i, q->block + 8 * i);
        __m256i m = lanes(p->quant + 8 * i, q->quant + 8 * i);
        x[i] = _mm256_mullo_epi16(v, m);
        __m256i high = _mm256_mulhi_epi16(v, m);
        overflow = _mm256_or_si256(overflow, _mm256_srai_epi16(m, 15));
        overflow = _mm256_or_si256(overflow, _mm256_xor_si256(high, _mm256_srai_epi16(x[i], 15)));
    }
    idct_transpose2(x, 11);
#pragma GCC unroll 8
    for (unsigned i = 0; i < 8; ++i) {
        __m256i magnitude = _mm256_xor_si256(x[i], _mm256_srai_epi16(x[i], 15));
        overflow = _mm256_or_si256(overflow, _mm256_cmpeq_epi16(magnitude, _mm256_set1_epi16(32767)));
    }
    if (!_mm256_testz_si256(overflow, overflow))
        return 0;
    idct_transpose2(x, 18);
#pragma GCC unroll 8
    for (unsigned i = 0; i < 8; ++i) {
        __m256i row = _mm256_add_epi16(x[i], _mm256_set1_epi16(128));
        row = _mm256_packus_epi16(row, row);
        _mm_storel_epi64((__m128i *)(p->out + i * p->stride), _mm256_castsi256_si128(row));
        _mm_storel_epi64((__m128i *)(q->out + i * q->stride), _mm256_extracti128_si256(row, 1));
    }
    return 1;
}
#endif

/* Transform blocks in pairs; a pending block waits for its partner. The
 * pending block's storage must stay unchanged until it is paired or
 * flushed. */
static void queue_idct(jpeg_idct_t *pending, jpeg_idct_t next)
{
    if (!pending->block) {
        *pending = next;
        return;
    }
#if defined(JPEG_AVX2)
    if (jpeg_avx2() && idct_pair_avx2(pending, &next)) {
        pending->block = NULL;
        return;
    }
#endif
    idct(pending->block, pending->quant, pending->out, pending->stride);
    idct(next.block, next.quant, next.out, next.stride);
    pending->block = NULL;
}

static void flush_idct(jpeg_idct_t *pending)
{
    if (pending->block)
        idct(pending->block, pending->quant, pending->out, pending->stride);
    pending->block = NULL;
}

/* One sequential-scan block: the DC difference, then AC run/size codes.
 * Short codes and their amplitudes take one lookup. Returns 1 when an AC
 * coefficient or ZRL is present, 0 for a DC-only block and -1 for invalid
 * data. */
JPEG_INLINE int baseline_block(jpeg_reader_t *in, const jpeg_channel_t *ch, int16_t *block)
{
    top_up(in);
    uint32_t entry = lookahead(in, ch->dc);
    unsigned total = entry & 63;
    int diff;
    if (total && total <= in->bits) {
        skip(in, total);
        diff = (int32_t)entry >> 20;
    } else {
        int size = symbol(in, ch->dc);
        if (size < 0 || size > 11)
            return -1;
        diff = take(in, (unsigned)size);
        if (diff < 0)
            return -1;
        if (size)
            diff = extend(diff, (unsigned)size);
    }
    int dc = ch->plane->predictor + diff;
    if (dc < INT16_MIN || dc > INT16_MAX)
        return -1;
    ch->plane->predictor = dc;
    block[0] = (int16_t)dc;

    const jpeg_huffman_t *ac = ch->ac;
    int any = 0;
    for (unsigned k = 1; k < 64;) {
        top_up(in);
        entry = lookahead(in, ac);
        total = entry & 63;
        if (total && total <= in->bits) {
            skip(in, total);
            if (entry & JPEG_END)
                break;
            k += entry >> 12 & 15;
            if (k > 63)
                return -1;
            block[zigzag[k++]] = (int16_t)((int32_t)entry >> 20);
            any = 1;
            continue;
        }
        int rs = symbol(in, ac);
        if (rs < 0)
            return -1;
        unsigned run = (unsigned)rs >> 4, size = rs & 15;
        if (!size) {
            if (run != 15) {
                if (run)
                    return -1;
                break;
            }
            k += 16;
            if (k > 64)
                return -1;
            any = 1;
            continue;
        }
        k += run;
        if (size > 10 || k > 63)
            return -1;
        int v = take(in, size);
        if (v < 0)
            return -1;
        block[zigzag[k++]] = (int16_t)extend(v, size);
        any = 1;
    }
    return any;
}

static int marker(jpeg_reader_t *r)
{
    if (r->p == r->end || *r->p != 255 || r->bits >= 8)
        return -1;
    r->cache = 0;
    r->bits = 0;
    while (r->p < r->end && *r->p == 255)
        ++r->p;
    return r->p < r->end ? *r->p++ : -1;
}

/* Sequential scans keep the reader in registers across blocks. Only the
 * rare restart marker goes through j->in. */
static int baseline_scan(jpeg_t *j, jpeg_scan_t *s, unsigned cols, unsigned rows)
{
    jpeg_reader_t in = j->in;
    unsigned since_restart = 0, restart = 0;
    int16_t blocks[2][64];
    jpeg_idct_t pending = {0};
    for (unsigned y = 0; y < rows; ++y) {
        for (unsigned x = 0; x < cols; ++x) {
            if (j->interval && since_restart == j->interval) {
                j->in = in;
                if (marker(&j->in) != (int)(0xd0 + restart))
                    return 0;
                in = j->in;
                restart = (restart + 1) & 7;
                since_restart = 0;
                for (unsigned i = 0; i < s->count; ++i)
                    s->channel[i].plane->predictor = 0;
            }
            ++since_restart;
            for (unsigned i = 0; i < s->count; ++i) {
                const jpeg_channel_t *ch = &s->channel[i];
                jpeg_component_t *c = ch->plane;
                unsigned h = s->count == 1 ? 1 : c->h;
                unsigned v = s->count == 1 ? 1 : c->v;
                for (unsigned dy = 0; dy < v; ++dy) {
                    uint8_t *out = c->samples + (size_t)(y * v + dy) * 8 * c->stride + x * h * 8;
                    for (unsigned dx = 0; dx < h; ++dx, out += 8) {
                        int16_t *block = blocks[pending.block != NULL];
                        clear_block(block);
                        int any = baseline_block(&in, ch, block);
                        if (any < 0)
                            return 0;
                        if (any)
                            queue_idct(&pending, (jpeg_idct_t){block, c->quant, out, c->stride});
                        else
                            idct_dc(block[0], c->quant[0], out, c->stride);
                    }
                }
            }
        }
    }
    flush_idct(&pending);
    j->in = in;
    return 1;
}

static int decode_scan(jpeg_t *j, const uint8_t *p, size_t n)
{
    jpeg_scan_t s = {0};
    if (!scan_header(j, &s, p, n))
        return 0;
    jpeg_component_t *first = s.channel[0].plane;
    unsigned cols = s.count == 1 ? (first->width + 7) / 8 : first->stride / (8 * first->h);
    unsigned rows = s.count == 1 ? (first->height + 7) / 8 : first->rows / (8 * first->v);
    if (!j->progressive)
        return baseline_scan(j, &s, cols, rows);
    unsigned since_restart = 0, restart = 0;
    for (unsigned y = 0; y < rows; ++y) {
        for (unsigned x = 0; x < cols; ++x) {
            if (j->interval && since_restart == j->interval) {
                if (s.eob || marker(&j->in) != (int)(0xd0 + restart))
                    return 0;
                restart = (restart + 1) & 7;
                since_restart = 0;
                for (unsigned i = 0; i < s.count; ++i)
                    s.channel[i].plane->predictor = 0;
            }
            ++since_restart;
            for (unsigned i = 0; i < s.count; ++i) {
                const jpeg_channel_t *ch = &s.channel[i];
                jpeg_component_t *c = ch->plane;
                unsigned h = s.count == 1 ? 1 : c->h;
                unsigned v = s.count == 1 ? 1 : c->v;
                for (unsigned dy = 0; dy < v; ++dy) {
                    for (unsigned dx = 0; dx < h; ++dx) {
                        unsigned bx = x * h + dx, by = y * v + dy;
                        size_t offset = (size_t)by * 8 * c->stride;
                        int16_t *block = c->blocks + offset + bx * 64;
                        if (!s.first && !dc_value(&j->in, ch, block, &s))
                            return 0;
                        if (s.last) {
                            int ok = s.high ? refine_ac(&j->in, ch->ac, block, &s)
                                            : ac_values(&j->in, ch->ac, block, &s);
                            if (!ok)
                                return 0;
                        }
                    }
                }
            }
        }
    }
    return s.eob == 0;
}

static int read_jpeg(jpeg_t *j, const rmgui_image_limits_t *limits)
{
    jpeg_reader_t *r = &j->in;
    for (;;) {
        int code = marker(r);
        if (code == 0xd9) {
            for (unsigned i = 0; i < j->count; ++i)
                if (!j->plane[i].precision[0])
                    return 0;
            return j->count != 0;
        }
        if (code < 0 || r->end - r->p < 2)
            return 0;
        size_t length = be16(r->p);
        if (length < 2 || length > (size_t)(r->end - r->p))
            return 0;
        const uint8_t *p = r->p + 2;
        size_t n = length - 2;
        r->p += length;
        switch (code) {
        case 0xc0: case 0xc1: case 0xc2:
            if (!frame(j, p, n, limits))
                return 0;
            j->progressive = code == 0xc2;
            break;
        case 0xc4:
            if (!huffman_tables(j, p, n))
                return 0;
            break;
        case 0xdb:
            if (!quant_tables(j, p, n))
                return 0;
            break;
        case 0xdd:
            if (n != 2)
                return 0;
            j->interval = be16(p);
            break;
        case 0xdc:
            if (n != 2 || !j->height || be16(p) != (unsigned)j->height)
                return 0;
            break;
        case 0xda:
            if (!decode_scan(j, p, n))
                return 0;
            break;
        case 0xe0:
            if (n >= 5 && !memcmp(p, "JFIF\0", 5))
                j->jfif = 1;
            break;
        case 0xe1:
            if (n >= 6 && !memcmp(p, "Exif\0\0", 6))
                j->orientation = exif_orientation(p, n);
            break;
        case 0xee:
            if (n >= 12 && !memcmp(p, "Adobe", 5))
                j->adobe = p[11];
            break;
        default:
            if (code != 0xfe && (code < 0xe0 || code > 0xef))
                return 0;
        }
    }
}

static int finish_planes(jpeg_t *j)
{
    for (unsigned i = 0; i < j->count; ++i) {
        jpeg_component_t *c = &j->plane[i];
        c->samples = malloc((size_t)c->stride * c->rows);
        if (!c->samples)
            return 0;
        jpeg_idct_t pending = {0};
        for (unsigned y = 0; y < c->height; y += 8) {
            size_t offset = (size_t)y * c->stride;
            for (unsigned x = 0; x < c->width; x += 8)
                queue_idct(&pending, (jpeg_idct_t){c->blocks + offset + 8 * x, c->quant,
                                                   c->samples + offset + x, c->stride});
        }
        flush_idct(&pending);
        free(c->blocks);
        c->blocks = NULL;
    }
    return 1;
}

#if defined(JPEG_AVX2)
/* The h == 2 loop of sample_row, sixteen chroma samples at a time. */
JPEG_TARGET_AVX2 static unsigned upsample_avx2(uint8_t *row, const uint8_t *a, const uint8_t *b,
                                               unsigned x, unsigned width, unsigned bias)
{
    const __m256i three = _mm256_set1_epi16(3);
    const __m256i even = _mm256_set1_epi16((short)(15 - bias)), odd = _mm256_set1_epi16((short)bias);
    for (; x + 16 <= width; x += 16) {
        __m256i left = _mm256_cvtepu8_epi16(_mm_loadu_si128((const __m128i *)(a + x - 1)));
        __m256i right = _mm256_cvtepu8_epi16(_mm_loadu_si128((const __m128i *)(a + x)));
        __m256i u = _mm256_cvtepu8_epi16(_mm_loadu_si128((const __m128i *)(b + x - 1)));
        __m256i t = _mm256_cvtepu8_epi16(_mm_loadu_si128((const __m128i *)(b + x)));
        left = _mm256_add_epi16(_mm256_mullo_epi16(left, three), u);
        right = _mm256_add_epi16(_mm256_mullo_epi16(right, three), t);
        __m256i p = _mm256_add_epi16(_mm256_mullo_epi16(left, three), right);
        __m256i q = _mm256_add_epi16(_mm256_mullo_epi16(right, three), left);
        p = _mm256_srli_epi16(_mm256_add_epi16(p, even), 4);
        q = _mm256_srli_epi16(_mm256_add_epi16(q, odd), 4);
        _mm256_storeu_si256((__m256i *)(row + 2 * x - 1), _mm256_or_si256(p, _mm256_slli_epi16(q, 8)));
    }
    return x;
}
#endif

/* A twofold expansion uses a centered 3:1 filter. Combine both directions
 * before rounding; replicate the last actual sample, not the MCU padding. */
static const uint8_t *sample_row(const jpeg_t *j, const jpeg_component_t *c,
                                 unsigned y, uint8_t *row)
{
    unsigned h = j->hmax / c->h, v = j->vmax / c->v;
    unsigned sy = y / v;
    const uint8_t *a = c->samples + (size_t)sy * c->stride;
    if (h == 1 && v == 1)
        return a;
    unsigned width = (unsigned)j->width;
    /* Tiny chroma planes have no interior taps; use box expansion. */
    if (h > 2 || v > 2 || (h == 2 && c->width <= 2)) {
        for (unsigned x = 0; x < width; ++x)
            row[x] = a[x / h];
        return row;
    }
    const uint8_t *b = a;
    if (v == 2) {
        if ((y & 1) && sy + 1 < c->height) b += c->stride;
        if (!(y & 1) && sy) b -= c->stride;
    }
    if (h == 1) {
        for (unsigned x = 0; x < width; ++x)
            row[x] = (uint8_t)((3 * a[x] + b[x] + 1 + (y & 1)) >> 2);
    } else {
        unsigned bias = v == 2 ? 8 : 4;
        unsigned x = 1;
        row[0] = (uint8_t)((4 * (3 * a[0] + b[0]) + bias) >> 4);
#if defined(JPEG_AVX2)
        if (jpeg_avx2())
            x = upsample_avx2(row, a, b, x, c->width, bias);
#endif
#if defined(__SSE2__)
        const __m128i zero = _mm_setzero_si128(), three = _mm_set1_epi16(3);
        for (; x + 8 <= c->width; x += 8) {
            __m128i left = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(a + x - 1)), zero);
            __m128i right = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(a + x)), zero);
            __m128i u = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(b + x - 1)), zero);
            __m128i t = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(b + x)), zero);
            left = _mm_add_epi16(_mm_mullo_epi16(left, three), u);
            right = _mm_add_epi16(_mm_mullo_epi16(right, three), t);
            __m128i p = _mm_add_epi16(_mm_mullo_epi16(left, three), right);
            __m128i q = _mm_add_epi16(_mm_mullo_epi16(right, three), left);
            p = _mm_srli_epi16(_mm_add_epi16(p, _mm_set1_epi16(15 - bias)), 4);
            q = _mm_srli_epi16(_mm_add_epi16(q, _mm_set1_epi16(bias)), 4);
            __m128i pair = _mm_or_si128(p, _mm_slli_epi16(q, 8));
            _mm_storeu_si128((__m128i *)(row + 2 * x - 1), pair);
        }
#endif
        unsigned prev = 3 * a[x - 1] + b[x - 1];
        for (; x < c->width; ++x) {
            unsigned cur = 3 * a[x] + b[x];
            row[2 * x - 1] = (uint8_t)((3 * prev + cur + 15 - bias) >> 4);
            row[2 * x] = (uint8_t)((3 * cur + prev + bias) >> 4);
            prev = cur;
        }
        if (!(width & 1))
            row[width - 1] = (uint8_t)((4 * prev + 15 - bias) >> 4);
    }
    return row;
}

#if defined(__SSE2__)
/* Split off integer multiples of Cb/Cr to keep the remaining Q16
 * coefficients signed 16-bit. Round once, exactly as in the scalar tail. */
static inline __m128i chroma(__m128i lo, __m128i hi, int cb, int cr)
{
    __m128i weights = _mm_set_epi16(cr, cb, cr, cb, cr, cb, cr, cb);
    __m128i half = _mm_set1_epi32(32768);
    lo = _mm_add_epi32(_mm_madd_epi16(lo, weights), half);
    hi = _mm_add_epi32(_mm_madd_epi16(hi, weights), half);
    return _mm_packs_epi32(_mm_srai_epi32(lo, 16), _mm_srai_epi32(hi, 16));
}
#endif

#if defined(JPEG_AVX2)
JPEG_TARGET_AVX2 static inline __m256i chroma2(__m256i lo, __m256i hi, int cb, int cr)
{
    __m256i weights = _mm256_set1_epi32((int)((uint32_t)(uint16_t)cb | (uint32_t)(uint16_t)cr << 16));
    __m256i half = _mm256_set1_epi32(32768);
    lo = _mm256_add_epi32(_mm256_madd_epi16(lo, weights), half);
    hi = _mm256_add_epi32(_mm256_madd_epi16(hi, weights), half);
    return _mm256_packs_epi32(_mm256_srai_epi32(lo, 16), _mm256_srai_epi32(hi, 16));
}

/* ycbcr_row's SSE2 loop, sixteen pixels at a time. Unpacks and packs stay
 * within 128-bit lanes, so the two stores reorder the halves. */
JPEG_TARGET_AVX2 static unsigned ycbcr_avx2(uint8_t *dst, const uint8_t *y, const uint8_t *cb,
                                            const uint8_t *cr, unsigned width)
{
    const __m256i center = _mm256_set1_epi16(128), alpha = _mm256_set1_epi8(-1);
    unsigned x = 0;
    for (; x + 16 <= width; x += 16, dst += 64) {
        __m256i l = _mm256_cvtepu8_epi16(_mm_loadu_si128((const __m128i *)(y + x)));
        __m256i u = _mm256_cvtepu8_epi16(_mm_loadu_si128((const __m128i *)(cb + x)));
        __m256i v = _mm256_cvtepu8_epi16(_mm_loadu_si128((const __m128i *)(cr + x)));
        u = _mm256_sub_epi16(u, center);
        v = _mm256_sub_epi16(v, center);
        __m256i lo = _mm256_unpacklo_epi16(u, v), hi = _mm256_unpackhi_epi16(u, v);
        __m256i r = _mm256_add_epi16(_mm256_add_epi16(l, v), chroma2(lo, hi, 0, 26345));
        __m256i g = _mm256_add_epi16(_mm256_sub_epi16(l, v), chroma2(lo, hi, -22554, 18734));
        __m256i b = _mm256_add_epi16(_mm256_add_epi16(l, _mm256_add_epi16(u, u)),
                                     chroma2(lo, hi, -14942, 0));
        __m256i rg = _mm256_unpacklo_epi8(_mm256_packus_epi16(r, r), _mm256_packus_epi16(g, g));
        __m256i ba = _mm256_unpacklo_epi8(_mm256_packus_epi16(b, b), alpha);
        __m256i first = _mm256_unpacklo_epi16(rg, ba), second = _mm256_unpackhi_epi16(rg, ba);
        _mm256_storeu_si256((__m256i *)dst, _mm256_permute2x128_si256(first, second, 0x20));
        _mm256_storeu_si256((__m256i *)(dst + 32), _mm256_permute2x128_si256(first, second, 0x31));
    }
    return x;
}
#endif

static void ycbcr_row(uint8_t *dst, const uint8_t *y, const uint8_t *cb,
                      const uint8_t *cr, unsigned width)
{
    unsigned x = 0;
#if defined(JPEG_AVX2)
    if (jpeg_avx2()) {
        x = ycbcr_avx2(dst, y, cb, cr, width);
        dst += 4 * x;
    }
#endif
#if defined(__SSE2__)
    const __m128i zero = _mm_setzero_si128(), center = _mm_set1_epi16(128);
    for (; x + 8 <= width; x += 8, dst += 32) {
        __m128i l = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(y + x)), zero);
        __m128i u = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(cb + x)), zero);
        __m128i v = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(cr + x)), zero);
        u = _mm_sub_epi16(u, center);
        v = _mm_sub_epi16(v, center);
        __m128i lo = _mm_unpacklo_epi16(u, v), hi = _mm_unpackhi_epi16(u, v);
        __m128i r = _mm_add_epi16(_mm_add_epi16(l, v), chroma(lo, hi, 0, 26345));
        __m128i g = _mm_add_epi16(_mm_sub_epi16(l, v), chroma(lo, hi, -22554, 18734));
        __m128i b = _mm_add_epi16(_mm_add_epi16(l, _mm_add_epi16(u, u)),
                                   chroma(lo, hi, -14942, 0));
        __m128i rg = _mm_unpacklo_epi8(_mm_packus_epi16(r, r), _mm_packus_epi16(g, g));
        __m128i ba = _mm_unpacklo_epi8(_mm_packus_epi16(b, b), _mm_set1_epi8(-1));
        _mm_storeu_si128((__m128i *)dst, _mm_unpacklo_epi16(rg, ba));
        _mm_storeu_si128((__m128i *)(dst + 16), _mm_unpackhi_epi16(rg, ba));
    }
#endif
    for (; x < width; ++x, dst += 4) {
        int u = cb[x] - 128, v = cr[x] - 128;
        dst[0] = clip(y[x] + ((91881 * v + 32768) >> 16));
        dst[1] = clip(y[x] + ((-22554 * u - 46802 * v + 32768) >> 16));
        dst[2] = clip(y[x] + ((116130 * u + 32768) >> 16));
        dst[3] = 255;
    }
}

static uint8_t *render(const jpeg_t *j)
{
    unsigned w = (unsigned)j->width, h = (unsigned)j->height;
    uint8_t *pixels = malloc((size_t)w * h * 4);
    if (!pixels)
        return NULL;
    unsigned subsampled = 0;
    for (unsigned i = 0; i < j->count; ++i)
        if (j->plane[i].h != j->hmax || j->plane[i].v != j->vmax)
            ++subsampled;
    uint8_t *work = subsampled ? malloc(w * subsampled) : NULL;
    if (subsampled && !work) {
        free(pixels);
        return NULL;
    }
    int rgb = (j->adobe == 0 && !j->jfif) ||
              (j->plane[0].id == 'R' && j->plane[1].id == 'G' && j->plane[2].id == 'B');
    for (unsigned y = 0; y < h; ++y) {
        const uint8_t *row[4];
        uint8_t *next = work;
        for (unsigned i = 0; i < j->count; ++i) {
            row[i] = sample_row(j, &j->plane[i], y, next);
            if (j->plane[i].h != j->hmax || j->plane[i].v != j->vmax)
                next += w;
        }
        uint8_t *dst = pixels + (size_t)y * w * 4;
        if (j->count == 1) {
            for (unsigned x = 0; x < w; ++x, dst += 4) {
                dst[0] = dst[1] = dst[2] = row[0][x];
                dst[3] = 255;
            }
        } else if (j->count == 3 && !rgb) {
            ycbcr_row(dst, row[0], row[1], row[2], w);
        } else {
            int ycck = j->count == 4 && j->adobe == 2;
            if (ycck)
                ycbcr_row(dst, row[0], row[1], row[2], w);
            for (unsigned x = 0; x < w; ++x, dst += 4) {
                for (unsigned k = 0; k < 3; ++k) {
                    unsigned value = ycck ? 255 - dst[k] : row[k][x];
                    if (j->count == 4) {
                        unsigned black = row[3][x];
                        if (j->adobe < 0) {
                            value = 255 - value;
                            black = 255 - black;
                        }
                        value = (value * black + 127) / 255;
                    }
                    dst[k] = (uint8_t)value;
                }
                dst[3] = 255;
            }
        }
    }
    free(work);
    return pixels;
}

static int orient_pixels(uint8_t **pixels, int *width, int *height, int orientation)
{
    size_t w = (size_t)*width, h = (size_t)*height;
    if (orientation <= 1)
        return 0;
    if (orientation <= 4) {
        size_t count = w * h;
        for (size_t i = 0; i < count; ++i) {
            size_t x = i % w, y = i / w;
            size_t dx = orientation == 4 ? x : w - 1 - x;
            size_t dy = orientation == 2 ? y : h - 1 - y;
            size_t j = dy * w + dx;
            if (i < j) {
                uint8_t temp[4];
                memcpy(temp, *pixels + i * 4, 4);
                memcpy(*pixels + i * 4, *pixels + j * 4, 4);
                memcpy(*pixels + j * 4, temp, 4);
            }
        }
        return 0;
    }
    /* Transposing a rectangular image needs a separate destination. */
    uint8_t *rotated = malloc(w * h * 4);
    if (rotated == NULL)
        return -1;
    for (size_t y = 0; y < h; ++y) {
        for (size_t x = 0; x < w; ++x) {
            size_t dx = orientation == 5 || orientation == 8 ? y : h - 1 - y;
            size_t dy = orientation == 5 || orientation == 6 ? x : w - 1 - x;
            memcpy(rotated + (dy * h + dx) * 4,
                   *pixels + (y * w + x) * 4, 4);
        }
    }
    free(*pixels);
    *pixels = rotated;
    *width = (int)h;
    *height = (int)w;
    return 0;
}

int rmgui_image_decode_jpeg(rmgui_fb_t *out, const uint8_t *bytes, size_t length,
                          const rmgui_image_limits_t *limits)
{
    const rmgui_image_limits_t defaults = RMGUI_IMAGE_LIMITS_DEFAULT;
    if (limits == NULL)
        limits = &defaults;
    if (out == NULL || length > INT_MAX || !jpeg_sniff(bytes, length) ||
        limits->max_dimension <= 0 || limits->max_pixels == 0)
        return -1;
    jpeg_t j = {.in = {.p = bytes + 2, .end = bytes + length}, .orientation = 1, .adobe = -1};
    uint8_t *pixels = NULL;
    if (read_jpeg(&j, limits) && (!j.progressive || finish_planes(&j)))
        pixels = render(&j);
    for (unsigned i = 0; i < j.count; ++i) {
        free(j.plane[i].samples);
        free(j.plane[i].blocks);
    }
    free(j.fast);
    if (!pixels || orient_pixels(&pixels, &j.width, &j.height, j.orientation) != 0) {
        free(pixels);
        return -1;
    }
    *out = (rmgui_fb_t){j.width, j.height, pixels};
    return 0;
}

const rmgui_image_codec_t rmgui_image_codec_jpeg = {
    "jpeg", jpeg_sniff, rmgui_image_decode_jpeg
};
