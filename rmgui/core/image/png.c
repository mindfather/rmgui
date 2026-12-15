#include "image.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#if defined(__x86_64__) && defined(__SSE2__) && (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
#define PNG_X86 1
#endif

#define PNG_TYPE(a, b, c, d) \
    ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (d))

enum { PNG_GREY = 0, PNG_RGB = 2, PNG_INDEXED = 3, PNG_GREYA = 4, PNG_RGBA = 6 };

typedef struct {
    uint32_t width, height;
    unsigned depth, colour, channels, interlace;
    uint8_t palette[256][RMGUI_FB_BYTES_PER_PIXEL];
    unsigned palette_size;
    uint16_t key[3];
    int has_key;
    size_t idat, idat_end;
} png_header_t;

static uint32_t png_be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
           (uint32_t)p[2] << 8 | p[3];
}

static uint16_t png_be16(const uint8_t *p)
{
    return (uint16_t)((unsigned)p[0] << 8 | p[1]);
}

static uint32_t png_crc_bytes(uint32_t crc, const uint8_t *p, size_t length)
{
    /* One byte per step with the reflected PNG polynomial 0xedb88320. */
    static const uint32_t table[256] = {
        0x00000000, 0x77073096, 0xee0e612c, 0x990951ba, 0x076dc419, 0x706af48f, 0xe963a535, 0x9e6495a3,
        0x0edb8832, 0x79dcb8a4, 0xe0d5e91e, 0x97d2d988, 0x09b64c2b, 0x7eb17cbd, 0xe7b82d07, 0x90bf1d91,
        0x1db71064, 0x6ab020f2, 0xf3b97148, 0x84be41de, 0x1adad47d, 0x6ddde4eb, 0xf4d4b551, 0x83d385c7,
        0x136c9856, 0x646ba8c0, 0xfd62f97a, 0x8a65c9ec, 0x14015c4f, 0x63066cd9, 0xfa0f3d63, 0x8d080df5,
        0x3b6e20c8, 0x4c69105e, 0xd56041e4, 0xa2677172, 0x3c03e4d1, 0x4b04d447, 0xd20d85fd, 0xa50ab56b,
        0x35b5a8fa, 0x42b2986c, 0xdbbbc9d6, 0xacbcf940, 0x32d86ce3, 0x45df5c75, 0xdcd60dcf, 0xabd13d59,
        0x26d930ac, 0x51de003a, 0xc8d75180, 0xbfd06116, 0x21b4f4b5, 0x56b3c423, 0xcfba9599, 0xb8bda50f,
        0x2802b89e, 0x5f058808, 0xc60cd9b2, 0xb10be924, 0x2f6f7c87, 0x58684c11, 0xc1611dab, 0xb6662d3d,
        0x76dc4190, 0x01db7106, 0x98d220bc, 0xefd5102a, 0x71b18589, 0x06b6b51f, 0x9fbfe4a5, 0xe8b8d433,
        0x7807c9a2, 0x0f00f934, 0x9609a88e, 0xe10e9818, 0x7f6a0dbb, 0x086d3d2d, 0x91646c97, 0xe6635c01,
        0x6b6b51f4, 0x1c6c6162, 0x856530d8, 0xf262004e, 0x6c0695ed, 0x1b01a57b, 0x8208f4c1, 0xf50fc457,
        0x65b0d9c6, 0x12b7e950, 0x8bbeb8ea, 0xfcb9887c, 0x62dd1ddf, 0x15da2d49, 0x8cd37cf3, 0xfbd44c65,
        0x4db26158, 0x3ab551ce, 0xa3bc0074, 0xd4bb30e2, 0x4adfa541, 0x3dd895d7, 0xa4d1c46d, 0xd3d6f4fb,
        0x4369e96a, 0x346ed9fc, 0xad678846, 0xda60b8d0, 0x44042d73, 0x33031de5, 0xaa0a4c5f, 0xdd0d7cc9,
        0x5005713c, 0x270241aa, 0xbe0b1010, 0xc90c2086, 0x5768b525, 0x206f85b3, 0xb966d409, 0xce61e49f,
        0x5edef90e, 0x29d9c998, 0xb0d09822, 0xc7d7a8b4, 0x59b33d17, 0x2eb40d81, 0xb7bd5c3b, 0xc0ba6cad,
        0xedb88320, 0x9abfb3b6, 0x03b6e20c, 0x74b1d29a, 0xead54739, 0x9dd277af, 0x04db2615, 0x73dc1683,
        0xe3630b12, 0x94643b84, 0x0d6d6a3e, 0x7a6a5aa8, 0xe40ecf0b, 0x9309ff9d, 0x0a00ae27, 0x7d079eb1,
        0xf00f9344, 0x8708a3d2, 0x1e01f268, 0x6906c2fe, 0xf762575d, 0x806567cb, 0x196c3671, 0x6e6b06e7,
        0xfed41b76, 0x89d32be0, 0x10da7a5a, 0x67dd4acc, 0xf9b9df6f, 0x8ebeeff9, 0x17b7be43, 0x60b08ed5,
        0xd6d6a3e8, 0xa1d1937e, 0x38d8c2c4, 0x4fdff252, 0xd1bb67f1, 0xa6bc5767, 0x3fb506dd, 0x48b2364b,
        0xd80d2bda, 0xaf0a1b4c, 0x36034af6, 0x41047a60, 0xdf60efc3, 0xa867df55, 0x316e8eef, 0x4669be79,
        0xcb61b38c, 0xbc66831a, 0x256fd2a0, 0x5268e236, 0xcc0c7795, 0xbb0b4703, 0x220216b9, 0x5505262f,
        0xc5ba3bbe, 0xb2bd0b28, 0x2bb45a92, 0x5cb36a04, 0xc2d7ffa7, 0xb5d0cf31, 0x2cd99e8b, 0x5bdeae1d,
        0x9b64c2b0, 0xec63f226, 0x756aa39c, 0x026d930a, 0x9c0906a9, 0xeb0e363f, 0x72076785, 0x05005713,
        0x95bf4a82, 0xe2b87a14, 0x7bb12bae, 0x0cb61b38, 0x92d28e9b, 0xe5d5be0d, 0x7cdcefb7, 0x0bdbdf21,
        0x86d3d2d4, 0xf1d4e242, 0x68ddb3f8, 0x1fda836e, 0x81be16cd, 0xf6b9265b, 0x6fb077e1, 0x18b74777,
        0x88085ae6, 0xff0f6a70, 0x66063bca, 0x11010b5c, 0x8f659eff, 0xf862ae69, 0x616bffd3, 0x166ccf45,
        0xa00ae278, 0xd70dd2ee, 0x4e048354, 0x3903b3c2, 0xa7672661, 0xd06016f7, 0x4969474d, 0x3e6e77db,
        0xaed16a4a, 0xd9d65adc, 0x40df0b66, 0x37d83bf0, 0xa9bcae53, 0xdebb9ec5, 0x47b2cf7f, 0x30b5ffe9,
        0xbdbdf21c, 0xcabac28a, 0x53b39330, 0x24b4a3a6, 0xbad03605, 0xcdd70693, 0x54de5729, 0x23d967bf,
        0xb3667a2e, 0xc4614ab8, 0x5d681b02, 0x2a6f2b94, 0xb40bbe37, 0xc30c8ea1, 0x5a05df1b, 0x2d02ef8d,
    };
    while (length-- != 0)
        crc = table[(crc ^ *p++) & 255u] ^ (crc >> 8);
    return crc;
}

#ifdef PNG_X86
/* A carryless multiply advances a block's CRC by s bits over GF(2).
 * The little-endian multipliers are the bit reversals of x^(s+31) and
 * x^(s-33) mod 0x104c11db7. SSE4.2 CRC uses a different polynomial. */
__attribute__((target("pclmul")))
static inline __m128i png_crc_step(__m128i block, __m128i factors, __m128i next)
{
    __m128i lo = _mm_clmulepi64_si128(block, factors, 0x00);
    __m128i hi = _mm_clmulepi64_si128(block, factors, 0x11);
    return _mm_xor_si128(_mm_xor_si128(lo, hi), next);
}

/* VPCLMULQDQ also has a 256-bit form that does not require AVX-512.
 * Fold eight 16-byte lanes in parallel, then merge down to four. */
__attribute__((target("avx2,vpclmulqdq")))
static inline __m256i png_crc_pair(__m256i block, __m256i factors, __m256i next)
{
    __m256i lo = _mm256_clmulepi64_epi128(block, factors, 0x00);
    __m256i hi = _mm256_clmulepi64_epi128(block, factors, 0x11);
    return _mm256_xor_si256(_mm256_xor_si256(lo, hi), next);
}

__attribute__((target("avx2,vpclmulqdq")))
static void png_crc_256(const uint8_t *p, size_t length, __m128i lanes[4])
{
    const __m256i stride = _mm256_broadcastsi128_si256(_mm_set_epi64x(0x910eeec1, 0x33fff533));
    const __m256i step = _mm256_broadcastsi128_si256(_mm_set_epi64x(0x1d9513d7, 0x8f352d95));
    __m256i a = _mm256_xor_si256(_mm256_loadu_si256((const __m256i *)p),
                                 _mm256_zextsi128_si256(_mm_cvtsi32_si128(-1)));
    __m256i b = _mm256_loadu_si256((const __m256i *)(p + 32));
    __m256i c = _mm256_loadu_si256((const __m256i *)(p + 64));
    __m256i d = _mm256_loadu_si256((const __m256i *)(p + 96));
    for (size_t i = 128; i < length; i += 128) {
        a = png_crc_pair(a, stride, _mm256_loadu_si256((const __m256i *)(p + i)));
        b = png_crc_pair(b, stride, _mm256_loadu_si256((const __m256i *)(p + i + 32)));
        c = png_crc_pair(c, stride, _mm256_loadu_si256((const __m256i *)(p + i + 64)));
        d = png_crc_pair(d, stride, _mm256_loadu_si256((const __m256i *)(p + i + 96)));
    }
    _mm256_storeu_si256((__m256i *)lanes, png_crc_pair(a, step, c));
    _mm256_storeu_si256((__m256i *)(lanes + 2), png_crc_pair(b, step, d));
}

#ifndef RMGUI_PNG_NO_AVX512
/* Four groups of four independent lanes keep the carryless multiplies
 * independent on wide machines. Return the last four lanes for the same
 * 128-bit reduction and tail as the PCLMUL path. */
__attribute__((target("avx512f,vpclmulqdq")))
static inline __m512i png_crc_wide_step(__m512i block, __m512i factors, __m512i next)
{
    __m512i lo = _mm512_clmulepi64_epi128(block, factors, 0x00);
    __m512i hi = _mm512_clmulepi64_epi128(block, factors, 0x11);
    return _mm512_ternarylogic_epi32(lo, hi, next, 0x96); /* XOR all three. */
}

__attribute__((target("avx512f,vpclmulqdq")))
static void png_crc_wide(const uint8_t *p, size_t length, __m128i lanes[4])
{
    const __m512i stride = _mm512_broadcast_i32x4(_mm_set_epi64x(0xe95c1271, 0xce3371cb));
    const __m512i step = _mm512_broadcast_i32x4(_mm_set_epi64x(0x1d9513d7, 0x8f352d95));
    __m512i a = _mm512_xor_si512(_mm512_loadu_si512(p), _mm512_zextsi128_si512(_mm_cvtsi32_si128(-1)));
    __m512i b = _mm512_loadu_si512(p + 64);
    __m512i c = _mm512_loadu_si512(p + 128);
    __m512i d = _mm512_loadu_si512(p + 192);
    for (size_t i = 256; i < length; i += 256) {
        a = png_crc_wide_step(a, stride, _mm512_loadu_si512(p + i));
        b = png_crc_wide_step(b, stride, _mm512_loadu_si512(p + i + 64));
        c = png_crc_wide_step(c, stride, _mm512_loadu_si512(p + i + 128));
        d = png_crc_wide_step(d, stride, _mm512_loadu_si512(p + i + 192));
    }
    a = png_crc_wide_step(a, step, b);
    a = png_crc_wide_step(a, step, c);
    _mm512_storeu_si512(lanes, png_crc_wide_step(a, step, d));
}
#endif

/* Start with four independent 16-byte lanes, then merge in byte order.
 * Called for chunks of at least 64 bytes on machines with PCLMUL. */
__attribute__((target("pclmul")))
static uint32_t png_crc_fold(const uint8_t *p, size_t length)
{
    const __m128i stride = _mm_set_epi64x(0x1d9513d7, 0x8f352d95); /* s = 512 */
    const __m128i step = _mm_set_epi64x(0xccaa009e, 0xae689191);   /* s = 128 */
    __m128i a, b, c, d;
    if (length >= 1024 && __builtin_cpu_supports("avx2") && __builtin_cpu_supports("vpclmulqdq")) {
        __m128i lanes[4];
        size_t bulk = length & ~(size_t)255;
#ifndef RMGUI_PNG_NO_AVX512
        if (__builtin_cpu_supports("avx512f"))
            png_crc_wide(p, bulk, lanes);
        else
#endif
            png_crc_256(p, bulk, lanes);
        a = lanes[0]; b = lanes[1]; c = lanes[2]; d = lanes[3];
        p += bulk;
        length -= bulk;
    } else {
        a = _mm_xor_si128(_mm_loadu_si128((const __m128i *)p), _mm_cvtsi32_si128(-1));
        b = _mm_loadu_si128((const __m128i *)(p + 16));
        c = _mm_loadu_si128((const __m128i *)(p + 32));
        d = _mm_loadu_si128((const __m128i *)(p + 48));
        p += 64;
        length -= 64;
    }
    while (length >= 64) {
        a = png_crc_step(a, stride, _mm_loadu_si128((const __m128i *)p));
        b = png_crc_step(b, stride, _mm_loadu_si128((const __m128i *)(p + 16)));
        c = png_crc_step(c, stride, _mm_loadu_si128((const __m128i *)(p + 32)));
        d = png_crc_step(d, stride, _mm_loadu_si128((const __m128i *)(p + 48)));
        p += 64;
        length -= 64;
    }
    /* Fold pairs concurrently, then advance the first pair by 256 bits. */
    __m128i ab = png_crc_step(a, step, b), cd = png_crc_step(c, step, d);
    __m128i block = png_crc_step(ab, _mm_set_epi64x(0x81256527, 0xf1da05aa), cd);
    while (length >= 16) {
        block = png_crc_step(block, step, _mm_loadu_si128((const __m128i *)p));
        p += 16;
        length -= 16;
    }
    /* Fold away the low 64 bits. In reflected order, division by G
     * cancels the next 64 low bits with q = block * G^-1 mod x^64.
     * The upper 32 bits of block XOR q*G are the CRC remainder. */
    block = _mm_xor_si128(_mm_srli_si128(block, 8), _mm_clmulepi64_si128(block, step, 0x10));
    const __m128i divisor = _mm_set_epi64x(0x1db710641, (int64_t)UINT64_C(0xb4e5b025f7011641));
    __m128i q = _mm_clmulepi64_si128(block, divisor, 0x00);
    block = _mm_xor_si128(block, _mm_clmulepi64_si128(q, divisor, 0x10));
    uint32_t crc = (uint32_t)_mm_cvtsi128_si32(_mm_srli_si128(block, 8));
    return ~png_crc_bytes(crc, p, length);
}
#endif

static uint32_t png_crc32(const uint8_t *p, size_t length)
{
#ifdef PNG_X86
    if (length >= 64 && __builtin_cpu_supports("pclmul"))
        return png_crc_fold(p, length);
#endif
    return ~png_crc_bytes(UINT32_MAX, p, length);
}

static int png_sniff(const uint8_t *bytes, size_t length)
{
    return bytes != NULL && length >= 8 &&
           memcmp(bytes, "\x89PNG\r\n\x1a\n", 8) == 0;
}

const rmgui_image_codec_t rmgui_image_codec_png = {
    "png", png_sniff, rmgui_image_decode_png
};

static int png_read_header(png_header_t *png, const uint8_t *p,
    const rmgui_image_limits_t *limits)
{
    static const uint8_t channels[] = {1, 0, 3, 1, 2, 0, 4};
    png->width = png_be32(p);
    png->height = png_be32(p + 4);
    png->depth = p[8];
    png->colour = p[9];
    png->interlace = p[12];
    uint64_t pixels = (uint64_t)png->width * png->height;
    if (pixels == 0 || png->width > UINT32_C(0x7fffffff) ||
        png->height > UINT32_C(0x7fffffff) ||
        png->width > (uint64_t)limits->max_dimension ||
        png->height > (uint64_t)limits->max_dimension || pixels > limits->max_pixels ||
        pixels > SIZE_MAX / RMGUI_FB_BYTES_PER_PIXEL ||
        png->colour >= sizeof channels || p[10] != 0 || p[11] != 0 || p[12] > 1)
        return 0;
    png->channels = channels[png->colour];
    if (png->channels == 0)
        return 0;
    switch (png->depth) {
    case 1: case 2: case 4:
        return png->colour == PNG_GREY || png->colour == PNG_INDEXED;
    case 8:
        return 1;
    case 16:
        return png->colour != PNG_INDEXED;
    default:
        return 0;
    }
}

/* Check all framing and CRCs without allocating or joining IDAT payloads.
 * The inflater can then walk the verified interval of consecutive chunks. */
static int png_chunks(png_header_t *png, const uint8_t *bytes, size_t length,
    const rmgui_image_limits_t *limits)
{
    int seen_trns = 0;
    for (size_t offset = 8; length - offset >= 12;) {
        const uint8_t *chunk = bytes + offset;
        uint32_t size = png_be32(chunk);
        if (size > length - offset - 12)
            return 0;
        const uint8_t *p = chunk + 8;
        uint32_t type = png_be32(chunk + 4);
        if ((offset == 8 && (type != PNG_TYPE('I', 'H', 'D', 'R') || size != 13)) ||
            png_crc32(chunk + 4, (size_t)size + 4) != png_be32(p + size))
            return 0;
        size_t next = offset + (size_t)size + 12;
        switch (type) {
        case PNG_TYPE('I', 'H', 'D', 'R'):
            if (offset != 8 || !png_read_header(png, p, limits))
                return 0;
            break;
        case PNG_TYPE('P', 'L', 'T', 'E'):
            if (png->idat != 0 || png->palette_size != 0 || seen_trns ||
                size == 0 || size > 256 * 3 || size % 3 != 0 ||
                png->colour == PNG_GREY || png->colour == PNG_GREYA)
                return 0;
            png->palette_size = (unsigned)size / 3;
            if (png->colour == PNG_INDEXED) {
                if (png->palette_size > (1u << png->depth))
                    return 0;
                for (unsigned i = 0; i < png->palette_size; ++i) {
                    memcpy(png->palette[i], p + i * 3, 3);
                    png->palette[i][3] = 255;
                }
            }
            break;
        case PNG_TYPE('t', 'R', 'N', 'S'):
            if (png->idat != 0 || seen_trns)
                return 0;
            seen_trns = 1;
            if (png->colour == PNG_INDEXED) {
                if (png->palette_size == 0 || size > png->palette_size)
                    return 0;
                for (unsigned i = 0; i < size; ++i)
                    png->palette[i][3] = p[i];
            } else {
                if ((png->colour != PNG_GREY && png->colour != PNG_RGB) ||
                    size != 2u * png->channels)
                    return 0;
                for (unsigned i = 0; i < png->channels; ++i) {
                    png->key[i] = png_be16(p + i * 2);
                    if (png->depth < 16 && png->key[i] >= (1u << png->depth))
                        return 0;
                }
                png->has_key = 1;
            }
            break;
        case PNG_TYPE('I', 'D', 'A', 'T'):
            if (png->idat == 0) {
                if (png->colour == PNG_INDEXED && png->palette_size == 0)
                    return 0;
                png->idat = offset;
            } else if (offset != png->idat_end) {
                return 0;
            }
            png->idat_end = next;
            break;
        case PNG_TYPE('I', 'E', 'N', 'D'):
            return size == 0 && png->idat != 0;
        default:
            if (chunk[4] < 'a' || chunk[4] > 'z')
                return 0; /* Unknown critical chunk. */
            for (unsigned i = 5; i < 8; ++i)
                if ((chunk[i] < 'A' || chunk[i] > 'Z') &&
                    (chunk[i] < 'a' || chunk[i] > 'z'))
                    return 0;
            break; /* Including acTL, fcTL and fdAT: use the default image. */
        }
        offset = next;
    }
    return 0;
}

/* Scanline reconstruction and scatter into the final RGBA8 framebuffer. */
static const struct { uint8_t x, y, dx, dy; } png_passes[] = {
    {0, 0, 1, 1}, /* Non-interlaced. */
    {0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4},
    {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}
};

enum { PNG_PASS_END = sizeof png_passes / sizeof png_passes[0] };

typedef struct {
    const png_header_t *png;
    uint8_t *pixels, *current, *previous;
    size_t row_bytes, used;
    uint32_t columns, rows, row;
    unsigned pass, filter, direct;
} png_scan_t;

static uint64_t png_row_bytes(uint32_t columns, const png_header_t *png)
{
    return ((uint64_t)columns * png->channels * png->depth + 7) / 8;
}

static void png_scan_pass(png_scan_t *scan)
{
    const png_header_t *png = scan->png;
    scan->row = 0;
    scan->row_bytes = 0;
    for (; scan->pass < PNG_PASS_END; ++scan->pass) {
        unsigned pass = scan->pass;
        uint32_t x = png_passes[pass].x, y = png_passes[pass].y;
        if (x >= png->width || y >= png->height)
            continue;
        scan->columns = 1 + (png->width - 1 - x) / png_passes[pass].dx;
        scan->rows = 1 + (png->height - 1 - y) / png_passes[pass].dy;
        scan->row_bytes = (size_t)png_row_bytes(scan->columns, png);
        break;
    }
}

static int png_paeth(int left, int above, int corner)
{
    /* Paeth chooses the nearer endpoint outside the middle third of
     * [lo, hi], including ties, and the corner inside that third. */
    int lo = left < above ? left : above;
    int hi = left > above ? left : above;
    int t = 3 * corner - (left + above);
    return corner ^ ((corner ^ hi) & -(t <= lo)) ^ ((corner ^ lo) & -(t >= hi));
}

static void png_unfilter(uint8_t *cur, const uint8_t *prev, size_t count,
    unsigned bpp, unsigned filter)
{
    if (prev == NULL) {
        if (filter == 2)
            filter = 0;
        else if (filter == 4)
            filter = 1;
    }
    switch (filter) {
    case 1: {
        size_t i = bpp;
#ifdef PNG_X86
        if (bpp == 4 || bpp == 8) {
            /* Prefix sums within a vector, then carry the last pixel. */
            __m128i carry = _mm_setzero_si128();
            for (i = 0; count - i >= 16; i += 16) {
                __m128i v = _mm_loadu_si128((const __m128i *)(cur + i));
                if (bpp == 4)
                    v = _mm_add_epi8(v, _mm_slli_si128(v, 4));
                v = _mm_add_epi8(v, _mm_slli_si128(v, 8));
                v = _mm_add_epi8(v, carry);
                carry = bpp == 4 ? _mm_shuffle_epi32(v, 255) : _mm_unpackhi_epi64(v, v);
                _mm_storeu_si128((__m128i *)(cur + i), v);
            }
            if (!i) i = bpp;
        }
#endif
        for (; i < count; ++i)
            cur[i] = (uint8_t)(cur[i] + cur[i - bpp]);
        break;
    }
    case 2: {
        size_t i = 0;
#ifdef PNG_X86
        for (; count - i >= 16; i += 16) {
            __m128i v = _mm_loadu_si128((const __m128i *)(cur + i));
            __m128i above = _mm_loadu_si128((const __m128i *)(prev + i));
            _mm_storeu_si128((__m128i *)(cur + i), _mm_add_epi8(v, above));
        }
#endif
        for (; i < count; ++i)
            cur[i] = (uint8_t)(cur[i] + prev[i]);
        break;
    }
    case 3:
        for (size_t i = 0; i < count; ++i) {
            unsigned left = i < bpp ? 0 : cur[i - bpp];
            unsigned above = prev == NULL ? 0 : prev[i];
            cur[i] = (uint8_t)(cur[i] + (left + above) / 2);
        }
        break;
    case 4:
        for (size_t i = 0; i < bpp; ++i)
            cur[i] = (uint8_t)(cur[i] + prev[i]);
        for (size_t i = bpp; i < count; ++i)
            cur[i] = (uint8_t)(cur[i] + png_paeth(cur[i - bpp], prev[i], prev[i - bpp]));
        break;
    }
}

/* Expand four indices at a time. Reading any byte index from the 256-slot
 * palette is safe; check against PLTE before publishing the framebuffer. */
static int png_palette_row(const png_header_t *png, uint8_t *restrict row, const uint8_t *src,
    size_t columns)
{
    unsigned largest = 0;
#ifdef PNG_X86
    if (png->depth == 8 && columns >= 16) {
        __m128i peaks = _mm_setzero_si128();
        do {
            peaks = _mm_max_epu8(peaks, _mm_loadu_si128((const __m128i *)src));
            for (unsigned i = 0; i < 16; ++i)
                memcpy(row + 4 * i, png->palette[src[i]], 4);
            src += 16;
            row += 64;
            columns -= 16;
        } while (columns >= 16);
        __m128i limit = _mm_set1_epi8((char)(png->palette_size - 1));
        __m128i valid = _mm_cmpeq_epi8(_mm_min_epu8(peaks, limit), peaks);
        if (_mm_movemask_epi8(valid) != 65535)
            return 0;
    }
#endif
    while (columns >= 4) {
        unsigned a, b, c, d;
        if (png->depth == 8) {
            a = src[0]; b = src[1]; c = src[2]; d = src[3];
            src += 4;
        } else {
            a = src[0] >> 4; b = src[0] & 15;
            c = src[1] >> 4; d = src[1] & 15;
            src += 2;
        }
        memcpy(row, png->palette[a], 4);
        memcpy(row + 4, png->palette[b], 4);
        memcpy(row + 8, png->palette[c], 4);
        memcpy(row + 12, png->palette[d], 4);
        unsigned ab = a > b ? a : b, cd = c > d ? c : d;
        unsigned m = ab > cd ? ab : cd;
        if (m > largest) largest = m;
        columns -= 4;
        row += 16;
    }
    for (size_t i = 0; i < columns; ++i) {
        unsigned index = png->depth == 8 ? src[i] : (src[i / 2] >> (4 - 4 * (i % 2))) & 15;
        if (index > largest) largest = index;
        memcpy(row + 4 * i, png->palette[index], 4);
    }
    return largest < png->palette_size;
}

static int png_scan_row(png_scan_t *scan)
{
    const png_header_t *png = scan->png;
    unsigned depth = png->depth;
    unsigned pixel_bytes = (depth * png->channels + 7) / 8;
    png_unfilter(scan->current, scan->row != 0 ? scan->previous : NULL,
                 scan->row_bytes, pixel_bytes, scan->filter);
    if (scan->direct)
        return 1;
    unsigned pass = scan->pass, dx = png_passes[pass].dx;
    uint32_t y = png_passes[pass].y + scan->row * png_passes[pass].dy;
    uint8_t *row = scan->pixels + ((size_t)y * png->width + png_passes[pass].x) *
                   RMGUI_FB_BYTES_PER_PIXEL;
    if (dx == 1 && png->colour == PNG_RGBA) {
        if (depth == 8)
            memcpy(row, scan->current, scan->row_bytes);
        else {
            size_t count = scan->row_bytes / 2, i = 0;
#ifdef PNG_X86
            const __m128i mask = _mm_set1_epi16(255);
            for (; count - i >= 16; i += 16) {
                const uint8_t *s = scan->current + 2 * i;
                __m128i lo = _mm_and_si128(mask, _mm_loadu_si128((const __m128i *)s));
                __m128i hi = _mm_and_si128(mask, _mm_loadu_si128((const __m128i *)(s + 16)));
                _mm_storeu_si128((__m128i *)(row + i), _mm_packus_epi16(lo, hi));
            }
#endif
            for (; i < count; ++i)
                row[i] = scan->current[2 * i];
        }
        return 1;
    }
    if (dx == 1 && png->colour == PNG_RGB && depth == 8 && !png->has_key) {
        const uint8_t *src = scan->current;
        for (size_t i = 0; i < scan->columns; ++i) {
            memcpy(row + 4 * i, src + 3 * i, 3);
            row[4 * i + 3] = 255;
        }
        return 1;
    }
    if (dx == 1 && png->colour == PNG_INDEXED && depth >= 4)
        return png_palette_row(png, row, scan->current, scan->columns);
    unsigned mask = depth < 8 ? (1u << depth) - 1 : 0;
    unsigned scale = mask != 0 ? 255 / mask : 1;
    unsigned shift = depth == 16 ? 8 : 0;
    unsigned sample_bytes = depth == 16 ? 2 : 1;
    for (uint32_t x = 0; x < scan->columns; ++x) {
        const uint8_t *src;
        uint16_t first;
        if (mask != 0) {
            size_t bit = (size_t)x * depth;
            src = scan->current + bit / 8;
            first = (uint16_t)((*src >> (8 - depth - bit % 8)) & mask);
        } else {
            src = scan->current + (size_t)x * pixel_bytes;
            first = depth == 16 ? png_be16(src) : *src;
        }
        uint8_t *dst = row + (size_t)x * dx * RMGUI_FB_BYTES_PER_PIXEL;
        if (png->colour == PNG_INDEXED) {
            if (first >= png->palette_size)
                return 0;
            memcpy(dst, png->palette[first], RMGUI_FB_BYTES_PER_PIXEL);
        } else if (png->colour == PNG_GREY || png->colour == PNG_GREYA) {
            dst[0] = dst[1] = dst[2] = (uint8_t)((first >> shift) * scale);
            dst[3] = png->colour == PNG_GREYA ? src[sample_bytes] :
                     png->has_key && first == png->key[0] ? 0 : 255;
        } else {
            uint16_t green = depth == 16 ? png_be16(src + 2) : src[1];
            uint16_t blue = depth == 16 ? png_be16(src + 4) : src[2];
            dst[0] = (uint8_t)(first >> shift);
            dst[1] = (uint8_t)(green >> shift);
            dst[2] = (uint8_t)(blue >> shift);
            dst[3] = png->colour == PNG_RGBA ? src[3 * sample_bytes] :
                     png->has_key && first == png->key[0] &&
                     green == png->key[1] && blue == png->key[2] ? 0 : 255;
        }
    }
    return 1;
}

/* zlib and DEFLATE: bytes arrive directly from validated IDAT chunks. */
typedef struct {
    const uint8_t *bytes;
    size_t next, end;
    const uint8_t *cursor;
    size_t left;
    uint64_t bits;
    unsigned bit_count;
} png_input_t;

static int png_input_chunk(png_input_t *input)
{
    while (input->left == 0) {
        if (input->next == input->end)
            return 0;
        const uint8_t *chunk = input->bytes + input->next;
        input->left = png_be32(chunk);
        input->cursor = chunk + 8;
        input->next += input->left + 12;
    }
    return 1;
}

static int png_input_byte(png_input_t *input)
{
    if (input->left == 0 && !png_input_chunk(input))
        return -1;
    --input->left;
    return *input->cursor++;
}

/* Refill only inside the current IDAT, using the byte reader at a seam.
 * Callers request at most 16 bits, so a full word always fits. */
static int deflate_fill(png_input_t *input, unsigned count)
{
    if (input->left >= 4) {
        const uint8_t *p = input->cursor;
        uint32_t word = (uint32_t)p[0] | (uint32_t)p[1] << 8 |
                        (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
        input->bits |= (uint64_t)word << input->bit_count;
        input->bit_count += 32;
        input->cursor += 4;
        input->left -= 4;
        return 1;
    }
    while (input->bit_count < count) {
        int byte = png_input_byte(input);
        if (byte < 0)
            return 0;
        input->bits |= (uint64_t)byte << input->bit_count;
        input->bit_count += 8;
    }
    return 1;
}

static int deflate_bits(png_input_t *input, unsigned count)
{
    if (input->bit_count < count && !deflate_fill(input, count))
        return -1;
    int value = (int)(input->bits & ((UINT32_C(1) << count) - 1));
    input->bits >>= count;
    input->bit_count -= count;
    return value;
}

enum { DEFLATE_MAX_BITS = 15, DEFLATE_LITERALS = 288, DEFLATE_DISTANCES = 32 };

typedef struct {
    uint16_t counts[DEFLATE_MAX_BITS + 1];
    uint16_t symbols[DEFLATE_LITERALS];
    uint16_t prefix[1024]; /* Low four bits: code length; high bits: symbol. */
    unsigned mask;
    unsigned max_bits;
} deflate_tree_t;

typedef enum { HUFFMAN_CODE_LENGTH, HUFFMAN_LITERAL, HUFFMAN_DISTANCE } huffman_kind_t;

static int deflate_tree(deflate_tree_t *tree, const uint8_t *lengths,
    unsigned count, huffman_kind_t kind)
{
    memset(tree->counts, 0, sizeof tree->counts);
    tree->max_bits = 0;
    for (unsigned i = 0; i < count; ++i) {
        if (lengths[i] != 0)
            ++tree->counts[lengths[i]];
        if (lengths[i] > tree->max_bits)
            tree->max_bits = lengths[i];
    }
    unsigned width = kind == HUFFMAN_LITERAL ? 10 : 8;
    if (width > tree->max_bits) width = tree->max_bits;
    tree->mask = (1u << width) - 1;
    if (tree->max_bits == 0) {
        tree->prefix[0] = 0;
        return kind == HUFFMAN_DISTANCE; /* No distances in a literal-only block. */
    }
    unsigned offsets[DEFLATE_MAX_BITS + 1], total = 0, slots = 1;
    for (unsigned i = 1; i <= tree->max_bits; ++i) {
        offsets[i] = total;
        total += tree->counts[i];
        slots *= 2;
        if (tree->counts[i] > slots)
            return 0; /* Oversubscribed. */
        slots -= tree->counts[i];
    }
    if (slots != 0 && !(kind != HUFFMAN_CODE_LENGTH && tree->max_bits == 1 && total == 1))
        return 0;
    if (slots || tree->max_bits > width)
        memset(tree->prefix, 0, (tree->mask + 1) * sizeof tree->prefix[0]);
    for (unsigned i = 0; i < count; ++i)
        if (lengths[i] != 0)
            tree->symbols[offsets[lengths[i]]++] = (uint16_t)i;
    /* Replicate short codes across all possible trailing bits. The next
     * code's first bit is the low bit of the input buffer. */
    unsigned code = 0, symbol = 0;
    for (unsigned bits = 1; bits <= width; ++bits) {
        for (unsigned i = 0; i < tree->counts[bits]; ++i) {
            uint16_t entry = (uint16_t)((tree->symbols[symbol++] << 4) | bits);
            for (unsigned j = code; j <= tree->mask; j += 1u << bits)
                tree->prefix[j] = entry;
            /* Increment the canonical code in reverse bit order. */
            unsigned bit = 1u << (bits - 1);
            while (code & bit) {
                code ^= bit;
                bit >>= 1;
            }
            code |= bit;
        }
    }
    return 1;
}

static int deflate_long_symbol(png_input_t *input, const deflate_tree_t *tree)
{
    /* Canonical codes of each length occupy a contiguous range. Read code
     * bits MSB first, even though non-code fields in DEFLATE are LSB first. */
    unsigned code = 0, first = 0, offset = 0;
    for (unsigned i = 1; i <= tree->max_bits; ++i) {
        code = code * 2 + (unsigned)((input->bits >> (i - 1)) & 1);
        unsigned count = tree->counts[i];
        if (code - first < count) {
            input->bits >>= i;
            input->bit_count -= i;
            return tree->symbols[offset + code - first];
        }
        first = (first + count) * 2;
        offset += count;
    }
    return -1;
}

static inline int deflate_symbol(png_input_t *input, const deflate_tree_t *tree)
{
    /* Even the final end code is followed by four checksum bytes. */
    if (input->bit_count < DEFLATE_MAX_BITS && !deflate_fill(input, DEFLATE_MAX_BITS))
        return -1;
    unsigned entry = tree->prefix[input->bits & tree->mask];
    if (!entry)
        return deflate_long_symbol(input, tree);
    input->bits >>= entry & 15u;
    input->bit_count -= entry & 15u;
    return (int)(entry >> 4);
}

static void deflate_fixed(deflate_tree_t *lit, deflate_tree_t *dist)
{
    uint8_t lengths[DEFLATE_LITERALS];
    memset(lengths, 8, 144);
    memset(lengths + 144, 9, 112);
    memset(lengths + 256, 7, 24);
    memset(lengths + 280, 8, 8);
    deflate_tree(lit, lengths, DEFLATE_LITERALS, HUFFMAN_LITERAL);
    memset(lengths, 5, DEFLATE_DISTANCES);
    deflate_tree(dist, lengths, DEFLATE_DISTANCES, HUFFMAN_DISTANCE);
}

static int deflate_dynamic(png_input_t *input, deflate_tree_t *lit, deflate_tree_t *dist)
{
    static const uint8_t order[] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5,
                                   11, 4, 12, 3, 13, 2, 14, 1, 15};
    int literal_count = deflate_bits(input, 5);
    int distance_count = deflate_bits(input, 5);
    int length_count = deflate_bits(input, 4);
    if (literal_count < 0 || literal_count > 29 || distance_count < 0 || length_count < 0)
        return 0;
    literal_count += 257;
    distance_count += 1;
    length_count += 4;
    uint8_t code_lengths[sizeof order] = {0};
    for (int i = 0; i < length_count; ++i) {
        int length = deflate_bits(input, 3);
        if (length < 0)
            return 0;
        code_lengths[order[i]] = (uint8_t)length;
    }
    /* Reuse the literal table until all code lengths have been read. */
    if (!deflate_tree(lit, code_lengths, sizeof code_lengths, HUFFMAN_CODE_LENGTH))
        return 0;
    uint8_t lengths[DEFLATE_LITERALS + DEFLATE_DISTANCES];
    unsigned count = (unsigned)(literal_count + distance_count);
    for (unsigned i = 0; i < count;) {
        int symbol = deflate_symbol(input, lit);
        if (symbol < 0)
            return 0;
        if (symbol < 16) {
            lengths[i++] = (uint8_t)symbol;
        } else {
            if (symbol == 16 && i == 0)
                return 0;
            unsigned extra = symbol == 16 ? 2 : symbol == 17 ? 3 : 7;
            int run = deflate_bits(input, extra);
            if (run < 0)
                return 0;
            run += symbol == 18 ? 11 : 3;
            if ((unsigned)run > count - i)
                return 0;
            memset(lengths + i, symbol == 16 ? lengths[i - 1] : 0, (size_t)run);
            i += (unsigned)run;
        }
    }
    return lengths[256] != 0 &&
           deflate_tree(lit, lengths, (unsigned)literal_count, HUFFMAN_LITERAL) &&
           deflate_tree(dist, lengths + literal_count, (unsigned)distance_count, HUFFMAN_DISTANCE);
}

typedef struct {
    png_scan_t *scan;
    uint8_t *window;
    size_t mask, start, head, end;
    int wrapped;
    uint32_t a, b;
} deflate_output_t;

/* Use the history ring itself as a staging buffer. Never allow even one
 * byte past the last scanline; after that, end == head. */
static void deflate_span(deflate_output_t *out)
{
    const png_scan_t *scan = out->scan;
    size_t room = out->mask + 1 - out->head;
    size_t need = scan->row_bytes ? scan->row_bytes + 1 - scan->used : 0;
    out->start = out->head;
    out->end = out->head + (room < need ? room : need);
}

#ifdef PNG_X86
#ifndef RMGUI_PNG_NO_AVX512
/* VNNI computes the descending byte weights directly into 32-bit lanes.
 * Each preceding group contributes its sum another 64 times. */
__attribute__((target("avx512f,avx512bw,avx512vnni")))
static void png_adler_wide(uint8_t *dst, const uint8_t *p, size_t length, uint32_t *a, uint32_t *b)
{
    static const uint8_t weights[64] = {
        64,63,62,61,60,59,58,57,56,55,54,53,52,51,50,49,
        48,47,46,45,44,43,42,41,40,39,38,37,36,35,34,33,
        32,31,30,29,28,27,26,25,24,23,22,21,20,19,18,17,
        16,15,14,13,12,11,10,9,8,7,6,5,4,3,2,1
    };
    __m512i sum = _mm512_setzero_si512(), prefix = sum, weighted = sum;
    for (size_t i = 0; i < length; i += 64) {
        __m512i v = _mm512_loadu_si512(p + i);
        _mm512_storeu_si512(dst + i, v);
        prefix = _mm512_add_epi32(prefix, sum);
        sum = _mm512_add_epi32(sum, _mm512_sad_epu8(v, _mm512_setzero_si512()));
        __m512i product = _mm512_dpbusd_epi32(_mm512_setzero_si512(), v, _mm512_loadu_si512(weights));
        weighted = _mm512_add_epi32(weighted, product);
    }
    weighted = _mm512_add_epi32(weighted, _mm512_slli_epi32(prefix, 6));
    *b += (uint32_t)length * *a + (uint32_t)_mm512_reduce_add_epi32(weighted);
    *a += (uint32_t)_mm512_reduce_add_epi32(sum);
}
#endif

/* The largest adjacent weighted pair is (32 + 31) * 255, so the
 * saturating byte multiply-add is exact for every group. */
__attribute__((target("avx2")))
static void png_adler_256(uint8_t *dst, const uint8_t *p, size_t length, uint32_t *a, uint32_t *b)
{
    const __m256i zero = _mm256_setzero_si256();
    const __m256i factors = _mm256_setr_epi8(32,31,30,29,28,27,26,25,24,23,22,21,20,19,18,17,
                                             16,15,14,13,12,11,10,9,8,7,6,5,4,3,2,1);
    __m256i weights = zero, sum = zero, prefix = zero;
#pragma GCC unroll 4
    for (size_t i = 0; i < length; i += 32) {
        __m256i v = _mm256_loadu_si256((const __m256i *)(p + i));
        _mm256_storeu_si256((__m256i *)(dst + i), v);
        prefix = _mm256_add_epi32(prefix, sum);
        sum = _mm256_add_epi32(sum, _mm256_sad_epu8(v, zero));
        __m256i pairs = _mm256_maddubs_epi16(v, factors);
        weights = _mm256_add_epi32(weights, _mm256_madd_epi16(pairs, _mm256_set1_epi16(1)));
    }
    weights = _mm256_add_epi32(weights, _mm256_slli_epi32(prefix, 5));
    __m128i s = _mm_add_epi32(_mm256_castsi256_si128(sum), _mm256_extracti128_si256(sum, 1));
    __m128i w = _mm_add_epi32(_mm256_castsi256_si128(weights), _mm256_extracti128_si256(weights, 1));
    w = _mm_add_epi32(w, _mm_srli_si128(w, 8));
    w = _mm_add_epi32(w, _mm_srli_si128(w, 4));
    *b += (uint32_t)length * *a + (uint32_t)_mm_cvtsi128_si32(w);
    *a += (uint32_t)_mm_cvtsi128_si32(_mm_add_epi32(s, _mm_srli_si128(s, 8)));
}

/* A group of 16 bytes adds its sum to A and 16*old_A plus a descending
 * weighted sum to B. Accumulate up to 128 groups before the signed 16-bit
 * lanes overflow. No sample or coefficient needs saturation. */
static void png_adler_groups(const uint8_t *p, size_t groups, uint32_t *a, uint32_t *b)
{
    const __m128i zero = _mm_setzero_si128();
    __m128i lo = zero, hi = zero, sum = zero, prefix = zero;
    for (size_t i = 0; i < groups; ++i) {
        __m128i v = _mm_loadu_si128((const __m128i *)(p + 16 * i));
        prefix = _mm_add_epi32(prefix, sum);
        sum = _mm_add_epi32(sum, _mm_sad_epu8(v, zero));
        lo = _mm_add_epi16(lo, _mm_unpacklo_epi8(v, zero));
        hi = _mm_add_epi16(hi, _mm_unpackhi_epi8(v, zero));
    }
    lo = _mm_madd_epi16(lo, _mm_setr_epi16(16, 15, 14, 13, 12, 11, 10, 9));
    hi = _mm_madd_epi16(hi, _mm_setr_epi16(8, 7, 6, 5, 4, 3, 2, 1));
    __m128i weighted = _mm_add_epi32(_mm_add_epi32(lo, hi), _mm_slli_epi32(prefix, 4));
    weighted = _mm_add_epi32(weighted, _mm_srli_si128(weighted, 8));
    weighted = _mm_add_epi32(weighted, _mm_srli_si128(weighted, 4));
    *b += 16 * (uint32_t)groups * *a + (uint32_t)_mm_cvtsi128_si32(weighted);
    *a += (uint32_t)_mm_cvtsi128_si32(_mm_add_epi32(sum, _mm_srli_si128(sum, 8)));
}
#endif

/* Checksum filtered bytes as we copy them, before unfiltering changes
 * the row in place. Include any filter byte already added to a and b. */
static void png_adler_copy(deflate_output_t *out, uint8_t *dst, const uint8_t *p, size_t count)
{
    uint32_t a = out->a, b = out->b;
    size_t left = count;
    do {
        /* The wide reduction adds signed lanes: 255 * 4096 * 4097 / 2
         * fits INT32_MAX. Adding the filter and incoming state separately
         * keeps the full Adler-32 sums within UINT32_MAX. */
        size_t n = left > 4096 ? 4096 : left;
        left -= n;
#ifdef PNG_X86
        if (n >= 256 && __builtin_cpu_supports("avx2")) {
            size_t bulk = n & ~(size_t)63;
#ifndef RMGUI_PNG_NO_AVX512
            if (__builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx512vnni"))
                png_adler_wide(dst, p, bulk, &a, &b);
            else
#endif
                png_adler_256(dst, p, bulk, &a, &b);
            dst += bulk;
            p += bulk;
            n -= bulk;
        }
#endif
        if (n) {
            memcpy(dst, p, n);
            dst += n;
        }
#ifdef PNG_X86
        while (n >= 32) {
            size_t groups = n > 2048 ? 128 : n / 16;
            png_adler_groups(p, groups, &a, &b);
            p += groups * 16;
            n -= groups * 16;
        }
#else
        /* Same weighted sum in groups of four without vector intrinsics. */
        uint32_t prefix = 0, w = 0, x = 0, y = 0, z = 0;
        while (n >= 4) {
            prefix += a;
            w += p[0]; x += p[1]; y += p[2]; z += p[3];
            a += (p[0] + p[1]) + (p[2] + p[3]);
            p += 4;
            n -= 4;
        }
        b += 4 * prefix + 4 * w + 3 * x + 2 * y + z;
#endif
        while (n--) {
            a += *p++;
            b += a;
        }
        a %= 65521;
        b %= 65521;
    } while (left);
    out->a = a;
    out->b = b;
}

/* Each span fits within one filtered row. Checksum the original bytes as
 * we stage them, before unfiltering modifies the destination in place. */
static int deflate_emit(deflate_output_t *out, const uint8_t *p, size_t count)
{
    png_scan_t *scan = out->scan;
    if (!scan->used) {
        if (*p > 4)
            return 0;
        scan->filter = *p++;
        scan->used = 1;
        --count;
        out->a += scan->filter;
        out->b += out->a;
    }
    png_adler_copy(out, scan->current + (scan->used - 1), p, count);
    scan->used += count;
    if (scan->used <= scan->row_bytes)
        return 1;
    if (!png_scan_row(scan))
        return 0;
    scan->used = 0;
    if (++scan->row == scan->rows) {
        scan->pass = scan->pass != 0 ? scan->pass + 1 : PNG_PASS_END;
        png_scan_pass(scan);
    } else if (scan->direct) {
        scan->previous = scan->current;
        scan->current += scan->row_bytes;
    } else {
        uint8_t *tmp = scan->previous;
        scan->previous = scan->current;
        scan->current = tmp;
    }
    return 1;
}

static int deflate_flush(deflate_output_t *out)
{
    if (!deflate_emit(out, out->window + out->start, out->head - out->start))
        return 0;
    if (out->head > out->mask) {
        out->wrapped = 1;
        out->head = 0;
    }
    deflate_span(out);
    return 1;
}

/* All-stored streams have byte-aligned blocks and need no history. Probe
 * just the headers on a copy of the cursor before allocating scratch, then
 * deliver the payload straight from IDAT. Mixed blocks and split headers
 * go through the bit reader so that later matches see the stored bytes. */
static int deflate_stored_stream(png_input_t *input, deflate_output_t *out)
{
    int last;
    do {
        if (!png_input_chunk(input) || input->left < 5)
            return 0;
        const uint8_t *p = input->cursor;
        if (p[0] & 6)
            return 0;
        last = p[0] & 1;
        unsigned length = p[1] | (unsigned)p[2] << 8;
        if ((p[3] | (unsigned)p[4] << 8) != (length ^ 65535u))
            return 0;
        input->cursor += 5;
        input->left -= 5;
        while (length) {
            if (!png_input_chunk(input))
                return 0;
            size_t n = length < input->left ? length : input->left;
            if (out) {
                const png_scan_t *scan = out->scan;
                if (!scan->row_bytes)
                    return 0;
                size_t room = scan->row_bytes + 1 - scan->used;
                if (n > room) n = room;
                if (!deflate_emit(out, input->cursor, n))
                    return 0;
            }
            input->cursor += n;
            input->left -= n;
            length -= (unsigned)n;
        }
    } while (!last);
    return 1;
}

static int deflate_stored(png_input_t *input, deflate_output_t *output)
{
    /* Only the partial byte is padding. Whole prefetched bytes are data. */
    deflate_bits(input, input->bit_count & 7u);
    int size = deflate_bits(input, 16), complement = deflate_bits(input, 16);
    if (size < 0 || complement != 65535 - size)
        return 0;
    unsigned length = (unsigned)size;
    while (length && input->bit_count) {
        if (output->head == output->end)
            return 0;
        output->window[output->head++] = (uint8_t)deflate_bits(input, 8);
        --length;
        if (output->head == output->end && !deflate_flush(output))
            return 0;
    }
    while (length) {
        if (!png_input_chunk(input))
            return 0;
        size_t n = output->end - output->head;
        if (!n)
            return 0;
        if (n > length) n = length;
        if (n > input->left) n = input->left;
        memcpy(output->window + output->head, input->cursor, n);
        output->head += n;
        if (output->head == output->end && !deflate_flush(output))
            return 0;
        input->cursor += n;
        input->left -= n;
        length -= (unsigned)n;
    }
    return 1;
}

static int deflate_compressed(png_input_t *input, deflate_output_t *output,
    const deflate_tree_t *lit, const deflate_tree_t *dist)
{
    for (;;) {
        int symbol = deflate_symbol(input, lit);
        if (symbol < 0 || symbol > 285)
            return 0;
        if (symbol < 256) {
            if (output->head == output->end)
                return 0;
            output->window[output->head++] = (uint8_t)symbol;
            if (output->head == output->end && !deflate_flush(output))
                return 0;
        } else if (symbol == 256) {
            return 1;
        } else {
            static const uint16_t bases[] = {
                3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
            };
            unsigned code = (unsigned)symbol - 257;
            unsigned length = bases[code];
            if (code >= 8 && code < 28) {
                int extra = deflate_bits(input, (code >> 2) - 1);
                if (extra < 0)
                    return 0;
                length += (unsigned)extra;
            }
            symbol = deflate_symbol(input, dist);
            if (symbol < 0 || symbol > 29)
                return 0;
            unsigned distance = (unsigned)symbol + 1;
            if (symbol >= 4) {
                unsigned bits = ((unsigned)symbol >> 1) - 1;
                int extra = deflate_bits(input, bits);
                if (extra < 0)
                    return 0;
                distance = ((2u + ((unsigned)symbol & 1)) << bits) + 1 + (unsigned)extra;
            }
            if (distance > output->mask + 1 || (!output->wrapped && distance > output->head))
                return 0;
            while (length) {
                size_t from = (output->head - distance) & output->mask;
                size_t n = output->end - output->head;
                if (!n)
                    return 0;
                if (n > length) n = length;
                if (n > output->mask + 1 - from) n = output->mask + 1 - from;
                uint8_t *dst = output->window + output->head;
                const uint8_t *src = output->window + from;
                if (distance == 1) {
                    memset(dst, *src, n);
                } else if (distance >= n) {
                    memmove(dst, src, n);
                } else {
                    /* Forward copies may read bytes produced by this match.
                     * After one period, double the completed prefix each time. */
                    size_t done = 0, step = distance;
                    while (done < n) {
                        if (step > n - done) step = n - done;
                        memcpy(dst + done, src, step);
                        done += step;
                        step += step;
                    }
                }
                output->head += n;
                length -= (unsigned)n;
                if (output->head == output->end && !deflate_flush(output))
                    return 0;
            }
        }
    }
}

static int deflate_blocks(png_input_t *input, deflate_output_t *output)
{
    deflate_tree_t lit, dist;
    int fixed_ready = 0;
    deflate_span(output);
    int block;
    do {
        block = deflate_bits(input, 3);
        switch (block < 0 ? -1 : block >> 1) {
        case 0:
            if (!deflate_stored(input, output))
                return 0;
            break;
        case 1:
            if (!fixed_ready) {
                deflate_fixed(&lit, &dist);
                fixed_ready = 1;
            }
            if (!deflate_compressed(input, output, &lit, &dist))
                return 0;
            break;
        case 2:
            fixed_ready = 0;
            if (!deflate_dynamic(input, &lit, &dist) ||
                !deflate_compressed(input, output, &lit, &dist))
                return 0;
            break;
        default:
            return 0;
        }
    } while ((block & 1) == 0);
    return 1;
}

static int png_inflate(png_input_t *input, deflate_output_t *output)
{
    int ok = output->window ? deflate_blocks(input, output) : deflate_stored_stream(input, output);
    if (!ok)
        return 0;
    if (output->scan->row_bytes != 0)
        return 0; /* Premature end of image. */
    uint32_t checksum = 0;
    deflate_bits(input, input->bit_count & 7u);
    for (unsigned i = 0; i < 4; ++i) {
        int byte = deflate_bits(input, 8);
        if (byte < 0)
            return 0;
        checksum = checksum << 8 | (uint32_t)byte;
    }
    /* The PNG format permits unused trailing bytes in the final IDAT. */
    input->left = 0;
    return checksum == (output->b << 16 | output->a) && png_input_byte(input) < 0;
}

int rmgui_image_decode_png(rmgui_fb_t *out, const uint8_t *bytes, size_t length,
    const rmgui_image_limits_t *limits)
{
    const rmgui_image_limits_t defaults = RMGUI_IMAGE_LIMITS_DEFAULT;
    if (limits == NULL)
        limits = &defaults;
    png_header_t png = {0};
    if (out == NULL || length > INT_MAX || limits->max_dimension <= 0 ||
        limits->max_pixels == 0 || !png_sniff(bytes, length) ||
        !png_chunks(&png, bytes, length, limits))
        return -1;

    png_input_t input = {.bytes = bytes, .next = png.idat, .end = png.idat_end};
    int cmf = png_input_byte(&input), flg = png_input_byte(&input);
    if (cmf < 0 || flg < 0 || (cmf & 15) != 8 || (cmf >> 4) > 7 ||
        (flg & 32) != 0 || (cmf * 256 + flg) % 31 != 0)
        return -1;
    png_input_t probe = input;
    size_t window = deflate_stored_stream(&probe, NULL) ? 0 : (size_t)1 << (8 + (cmf >> 4));
    /* Non-interlaced RGBA8 can be unfiltered in place in the output. */
    unsigned direct = !png.interlace && png.colour == PNG_RGBA && png.depth == 8;
    unsigned rows = direct ? 0 : png.height > (png.interlace ? 2u : 1u) ? 2u : 1u;
    uint64_t row_bytes = png_row_bytes(png.width, &png);
    /* A match cannot refer back farther than the entire filtered image.
     * For tiny icons, cap history at a power of two covering all passes. */
    if (row_bytes < window) {
        uint64_t bound = (row_bytes + 1) * png.height * (png.interlace ? 7u : 1u);
        while (window / 2 >= bound)
            window /= 2;
    }
    if (rows != 0 && row_bytes > (SIZE_MAX - window) / rows)
        return -1;
    size_t size = (size_t)png.width * png.height * RMGUI_FB_BYTES_PER_PIXEL;
    uint8_t *pixels = malloc(size);
    if (pixels == NULL)
        return -1;
    size_t scratch_size = window + (size_t)row_bytes * rows;
    uint8_t *scratch = scratch_size ? malloc(scratch_size) : NULL;
    if (scratch_size && !scratch) {
        free(pixels);
        return -1;
    }
    png_scan_t scan = {.png = &png, .pixels = pixels, .direct = direct,
                       .current = direct ? pixels : scratch + window, .pass = png.interlace};
    if (rows == 2)
        scan.previous = scan.current + (size_t)row_bytes;
    png_scan_pass(&scan);
    deflate_output_t output = {.scan = &scan, .window = window ? scratch : NULL,
                               .mask = window ? window - 1 : 0, .a = 1};
    int ok = png_inflate(&input, &output);
    free(scratch);
    if (!ok) {
        free(pixels);
        return -1;
    }
    *out = (rmgui_fb_t){(int)png.width, (int)png.height, pixels};
    return 0;
}
