/*
 * Still WebP contract and differential coverage; no decoder dependency.
 *
 * Reference provenance (ffmpeg 7.1.5/libwebp 1.5.0, ImageMagick 7.1.1-43):
 *   convert -size 17x13 gradient:'#203040-#90a0b0' -depth 8 /tmp/rgb.png
 *   convert /tmp/rgb.png -alpha set -channel A -fx '(i+j)/28' /tmp/alpha.png
 *   ffmpeg -i /tmp/rgb.png -frames:v 1 -c:v libwebp -quality 85 rgb.webp
 *   ffmpeg -i /tmp/alpha.png -frames:v 1 -c:v libwebp -quality 85 alpha.webp
 *   convert -size 31x17 plasma:fractal -seed 8317 -alpha set -channel A \
 *       -fx '(i*29+j*17)%256/255' -depth 8 /tmp/lossless.png
 *   ffmpeg -i /tmp/lossless.png -frames:v 1 -c:v libwebp -lossless 1 lossless.webp
 *   convert -size 17x9 gradient:black-white -colors 4 \
 *       -define webp:lossless=true palette.webp
 *   convert -size 1x1 xc:'#123456' -define webp:lossless=true tiny.webp
 * Golden bytes: convert input.webp -depth 8 output.rgba
 * Independent reference: ffmpeg -i input.webp -frames:v 1 -f rawvideo \
 *       -pix_fmt rgba output.rgba
 */
#include "rmgui/image_webp.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fixtures/image_webp_data.h"
#include "../build/gen/image_webp_color.h"

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "image_webp: FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

typedef struct {
    const uint8_t *webp, *rgba;
    size_t length;
    int width, height, tolerance;
} fixture_t;

static const fixture_t fixtures[] = {
    {fixture_rgb_webp, fixture_rgb_rgba, sizeof(fixture_rgb_webp), 17, 13, 3},
    {fixture_alpha_webp, fixture_alpha_rgba, sizeof(fixture_alpha_webp), 17, 13, 3},
    {fixture_lossless_webp, fixture_lossless_rgba, sizeof(fixture_lossless_webp), 31, 17, 0},
    {fixture_palette_webp, fixture_palette_rgba, sizeof(fixture_palette_webp), 17, 9, 0},
    {fixture_tiny_webp, fixture_tiny_rgba, sizeof(fixture_tiny_webp), 1, 1, 0}
};

static uint32_t digest = UINT32_C(2166136261);
static int peak_rgb;

static void hash(const uint8_t *p, size_t length)
{
    for (size_t i = 0; i < length; ++i) digest = (digest ^ p[i]) * UINT32_C(16777619);
}

static void put32(uint8_t *p, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8 * i));
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void unchanged(const uint8_t *bytes, size_t length,
                      const rmgui_image_limits_t *limits)
{
    uint8_t sentinel[4] = {4, 3, 2, 1};
    rmgui_fb_t out = {97, 53, sentinel};
    CHECK(rmgui_image_decode_webp(&out, bytes, length, limits) == -1);
    CHECK(out.width == 97 && out.height == 53 && out.pixels == sentinel);
    CHECK(sentinel[0] == 4 && sentinel[1] == 3 && sentinel[2] == 2 && sentinel[3] == 1);
}

static void equal_pixels(const rmgui_fb_t *fb, const uint8_t *rgba, int tolerance)
{
    size_t count = (size_t)fb->width * (size_t)fb->height * 4;
    for (size_t i = 0; i < count; ++i) {
        int difference = abs((int)fb->pixels[i] - (int)rgba[i]);
        if ((i & 3u) != 3 && difference > peak_rgb) peak_rgb = difference;
        CHECK(difference <= ((i & 3u) == 3 ? 0 : tolerance));
    }
}

static void references(void)
{
    CHECK(!strcmp(rmgui_image_codec_webp.name, "webp"));
    CHECK(rmgui_image_codec_webp.decode == rmgui_image_decode_webp);
    CHECK(!rmgui_image_codec_webp.sniff(NULL, SIZE_MAX));
    for (size_t f = 0; f < sizeof(fixtures) / sizeof(fixtures[0]); ++f) {
        const fixture_t *fixture = &fixtures[f];
        rmgui_image_limits_t exact = {fixture->width > fixture->height ? fixture->width : fixture->height,
                                      (uint64_t)(unsigned)fixture->width * (unsigned)fixture->height};
        rmgui_fb_t out = {0};
        CHECK(rmgui_image_codec_webp.sniff(fixture->webp, fixture->length));
        CHECK(rmgui_image_codec_webp.decode(&out, fixture->webp, fixture->length, &exact) == 0);
        CHECK(out.width == fixture->width && out.height == fixture->height && out.pixels);
        equal_pixels(&out, fixture->rgba, fixture->tolerance);
        hash(out.pixels, (size_t)out.width * (size_t)out.height * 4);
        rmgui_fb_free(&out);
        CHECK(!out.width && !out.height && !out.pixels);
        CHECK(rmgui_image_decode_webp(&out, fixture->webp, fixture->length, NULL) == 0);
        equal_pixels(&out, fixture->rgba, fixture->tolerance);
        rmgui_fb_free(&out);
        if (exact.max_pixels > 1) {
            --exact.max_pixels;
            unchanged(fixture->webp, fixture->length, &exact);
            ++exact.max_pixels;
        }
        --exact.max_dimension;
        unchanged(fixture->webp, fixture->length, &exact);
        /* Every physical truncation, including odd padding and chunk headers,
         * must fail without mutating a borrowed sentinel output. */
        for (size_t n = 0; n < fixture->length; ++n) unchanged(fixture->webp, n, NULL);
        for (size_t n = 0; n < 12; ++n) CHECK(!rmgui_image_codec_webp.sniff(fixture->webp, n));
    }
}

static void color_reference(void)
{
    rmgui_fb_t out = {0};
    CHECK(embedded_file_lengths[1] == 17 * 19 * 4);
    CHECK(rmgui_image_decode_webp(&out, embedded_file_bytes[0],
        embedded_file_lengths[0], NULL) == 0);
    CHECK(out.width == 17 && out.height == 19);
    equal_pixels(&out, embedded_file_bytes[1], 3);
    hash(out.pixels, (size_t)out.width * (size_t)out.height * 4);
    rmgui_fb_free(&out);
    for (size_t n = 0; n < embedded_file_lengths[0]; ++n)
        unchanged(embedded_file_bytes[0], n, NULL);
}

/* Small independent literal-only VP8L writer. Every literal alphabet uses
 * fixed eight-bit canonical codes, deliberately unlike libwebp's optimized
 * entropy trees. Transform data uses single-leaf trees consuming no bits. */
typedef struct { uint8_t bytes[8192]; size_t bits; } writer_t;

static void bits(writer_t *w, unsigned value, unsigned count)
{
    CHECK(w->bits + count <= sizeof(w->bytes) * 8);
    for (unsigned i = 0; i < count; ++i, ++w->bits)
        w->bytes[w->bits / 8] |= (uint8_t)(((value >> i) & 1u) << (w->bits & 7u));
}

static void simple(writer_t *w, unsigned symbol)
{
    bits(w, 1, 1); /* simple tree */
    bits(w, 0, 1); /* one leaf */
    bits(w, 1, 1); /* eight-bit symbol */
    bits(w, symbol, 8);
}

/* Canonical one/two-leaf normal tree, including symbols >255. */
static void sparse_tree(writer_t *w, unsigned alphabet, unsigned first, unsigned second)
{
    bits(w, 0, 1); bits(w, 0, 4); /* four code-length code lengths */
    bits(w, 0, 3); bits(w, 0, 3); bits(w, 1, 3); bits(w, 1, 3);
    bits(w, 0, 1);
    for (unsigned i = 0; i < alphabet; ++i) bits(w, i == first || i == second ? 1u : 0u, 1);
}

static void literal_tree(writer_t *w, int green)
{
    static const unsigned order[12] = {17,18,0,1,2,3,4,5,16,6,7,8};
    bits(w, 0, 1); /* normal tree */
    bits(w, 8, 4); /* 12 code-length code lengths */
    for (int i = 0; i < 12; ++i) bits(w, order[i] == 0 || order[i] == 8 ? 1u : 0u, 3);
    bits(w, 0, 1); /* no token-count restriction */
    for (int i = 0; i < 256; ++i) bits(w, 1, 1); /* length 8 */
    if (green) for (int i = 0; i < 24; ++i) bits(w, 0, 1); /* unused LZ symbols */
}

static void literal(writer_t *w, unsigned value)
{
    for (int i = 7; i >= 0; --i) bits(w, (value >> i) & 1u, 1);
}

static void entropy(writer_t *w, const uint8_t *rgba, int count, int main_image)
{
    bits(w, 0, 1); /* no color cache */
    if (main_image) bits(w, 0, 1); /* one prefix group */
    for (int i = 0; i < 4; ++i) literal_tree(w, i == 0);
    simple(w, 0); /* unused distance */
    for (int i = 0; i < count; ++i) {
        literal(w, rgba[4 * i + 1]);
        literal(w, rgba[4 * i]);
        literal(w, rgba[4 * i + 2]);
        literal(w, rgba[4 * i + 3]);
    }
}

static void constant_entropy(writer_t *w, unsigned green)
{
    bits(w, 0, 1);
    simple(w, green); simple(w, 0); simple(w, 0); simple(w, 255); simple(w, 0);
}

static uint8_t *lossless_file(const writer_t *w, int width, int height, size_t *length)
{
    size_t payload = 5 + (w->bits + 7) / 8;
    uint8_t *file;
    *length = 20 + payload + (payload & 1u);
    file = calloc(*length, 1);
    CHECK(file);
    memcpy(file, "RIFF", 4); put32(file + 4, (uint32_t)(*length - 8));
    memcpy(file + 8, "WEBPVP8L", 8); put32(file + 16, (uint32_t)payload);
    file[20] = 0x2f;
    put32(file + 21, (uint32_t)(width - 1) | ((uint32_t)(height - 1) << 14) | (1u << 28));
    memcpy(file + 25, w->bytes, (w->bits + 7) / 8);
    return file;
}

static void written_pixels(const writer_t *w, int width, int height, const uint8_t *expected)
{
    size_t length;
    uint8_t *file = lossless_file(w, width, height, &length);
    rmgui_fb_t out = {0};
    CHECK(rmgui_image_decode_webp(&out, file, length, NULL) == 0);
    CHECK(out.width == width && out.height == height);
    equal_pixels(&out, expected, 0);
    hash(out.pixels, (size_t)width * (size_t)height * 4);
    rmgui_fb_free(&out);
    free(file);
}

static void entropy_features(void)
{
    {
        writer_t w = {{0}, 0};
        uint8_t expected[16] = {44,42,43,45,44,42,43,45,44,42,43,45,44,42,43,45};
        bits(&w, 0, 1); bits(&w, 0, 1); bits(&w, 0, 1);
        sparse_tree(&w, 280, 42, 258); /* literal then length 3 */
        simple(&w, 44); simple(&w, 43); simple(&w, 45); simple(&w, 1);
        bits(&w, 0, 1); bits(&w, 1, 1);
        written_pixels(&w, 4, 1, expected); /* overlapping distance-one copy */
    }
    {
        writer_t w = {{0}, 0};
        uint32_t color = UINT32_C(0xad2c112b);
        unsigned slot = (UINT32_C(0x1e35a7bd) * color) >> 31;
        uint8_t expected[12] = {44,17,43,173,44,17,43,173,44,17,43,173};
        bits(&w, 0, 1); /* no transform */
        bits(&w, 1, 1); bits(&w, 1, 4); /* two-entry color cache */
        bits(&w, 0, 1);
        sparse_tree(&w, 282, 17, 280 + slot);
        simple(&w, 44); simple(&w, 43); simple(&w, 173); simple(&w, 0);
        bits(&w, 0, 1); bits(&w, 1, 1); bits(&w, 1, 1);
        written_pixels(&w, 3, 1, expected);
    }
    {
        writer_t w = {{0}, 0};
        uint8_t map[8] = {0,0,0,255,0,1,0,255}, expected[32];
        bits(&w, 0, 1); bits(&w, 0, 1); /* no transform/cache */
        bits(&w, 1, 1); bits(&w, 0, 3); /* meta groups, block size 4 */
        entropy(&w, map, 2, 0);
        for (unsigned group = 0; group < 2; ++group) {
            simple(&w, 20 + group); simple(&w, 30 + group);
            simple(&w, 40 + group); simple(&w, 50 + group); simple(&w, 0);
        }
        for (int i = 0; i < 8; ++i) {
            unsigned group = i < 4 ? 0u : 1u;
            expected[i * 4] = (uint8_t)(30 + group);
            expected[i * 4 + 1] = (uint8_t)(20 + group);
            expected[i * 4 + 2] = (uint8_t)(40 + group);
            expected[i * 4 + 3] = (uint8_t)(50 + group);
        }
        written_pixels(&w, 8, 1, expected);
    }
    for (unsigned colors = 2; colors <= 32; colors *= 2) {
        writer_t w = {{0}, 0};
        uint8_t palette[32 * 4], deltas[32 * 4], expected[17 * 3 * 4];
        uint8_t packed[17 * 3 * 4] = {0};
        unsigned width_bits = colors <= 2 ? 3u : colors <= 4 ? 2u : colors <= 16 ? 1u : 0u;
        unsigned channel_bits = 8u >> width_bits;
        unsigned coded_width = (17u + (1u << width_bits) - 1) >> width_bits;
        bits(&w, 1, 1); bits(&w, 3, 2); bits(&w, colors - 1, 8);
        for (unsigned i = 0; i < colors; ++i)
            for (unsigned c = 0; c < 4; ++c) {
                palette[4 * i + c] = (uint8_t)(i * (37 + c * 2));
                deltas[4 * i + c] = (uint8_t)(palette[4 * i + c] - (i ? palette[4 * (i - 1) + c] : 0));
            }
        entropy(&w, deltas, (int)colors, 0);
        bits(&w, 0, 1);
        for (unsigned y = 0; y < 3; ++y)
            for (unsigned x = 0; x < 17; ++x) {
                unsigned index = (x + y * 7) % colors;
                unsigned at = y * coded_width + (x >> width_bits);
                unsigned shift = (x & ((1u << width_bits) - 1)) * channel_bits;
                packed[4 * at + 1] |= (uint8_t)(index << shift);
                memcpy(expected + 4 * (y * 17 + x), palette + 4 * index, 4);
            }
        entropy(&w, packed, (int)(coded_width * 3), 1);
        written_pixels(&w, 17, 3, expected);
    }
}

static int clamp(int value)
{
    return value < 0 ? 0 : value > 255 ? 255 : value;
}

static void prediction(unsigned mode, const uint8_t *left, const uint8_t *top,
                        const uint8_t *corner, const uint8_t *right, uint8_t out[4])
{
    int distance_left = 0, distance_top = 0;
    for (int c = 0; c < 4; ++c) {
        distance_left += abs((int)top[c] - (int)corner[c]);
        distance_top += abs((int)left[c] - (int)corner[c]);
    }
    for (int c = 0; c < 4; ++c) {
        int l = left[c], t = top[c], tl = corner[c], tr = right[c], value = 0;
        switch (mode) {
        case 0: value = c == 3 ? 255 : 0; break;
        case 1: value = l; break;
        case 2: value = t; break;
        case 3: value = tr; break;
        case 4: value = tl; break;
        case 5: value = ((l + tr) / 2 + t) / 2; break;
        case 6: value = (l + tl) / 2; break;
        case 7: value = (l + t) / 2; break;
        case 8: value = (tl + t) / 2; break;
        case 9: value = (t + tr) / 2; break;
        case 10: value = ((l + tl) / 2 + (t + tr) / 2) / 2; break;
        case 11: value = distance_left < distance_top ? l : t; break;
        case 12: value = clamp(l + t - tl); break;
        case 13: value = clamp((l + t) / 2 + ((l + t) / 2 - tl) / 2); break;
        default: CHECK(0);
        }
        out[c] = (uint8_t)value;
    }
}

static void transforms(void)
{
    enum { WIDTH = 7, HEIGHT = 5, PIXELS = WIDTH * HEIGHT };
    uint8_t original[PIXELS * 4], residual[PIXELS * 4];
    for (int i = 0; i < PIXELS; ++i) {
        original[4 * i] = (uint8_t)(i * 37);
        original[4 * i + 1] = (uint8_t)(i * 13 + 255);
        original[4 * i + 2] = (uint8_t)(i * 71 + 101);
        original[4 * i + 3] = (uint8_t)(i * 19); /* hidden RGB at alpha 0 is exact */
    }
    for (unsigned mode = 0; mode < 14; ++mode) {
        writer_t w = {{0}, 0};
        bits(&w, 1, 1); bits(&w, 0, 2); bits(&w, 7, 3); /* predictor, 512-pixel block */
        constant_entropy(&w, mode);
        bits(&w, 0, 1);
        for (int y = 0; y < HEIGHT; ++y)
            for (int x = 0; x < WIDTH; ++x) {
                int i = y * WIDTH + x;
                uint8_t predicted[4] = {0, 0, 0, 255};
                if (!y && x) memcpy(predicted, original + (i - 1) * 4, 4);
                else if (y && !x) memcpy(predicted, original + (i - WIDTH) * 4, 4);
                else if (y && x)
                    prediction(mode, original + (i - 1) * 4, original + (i - WIDTH) * 4,
                               original + (i - WIDTH - 1) * 4, original + (i - WIDTH + 1) * 4, predicted);
                for (int c = 0; c < 4; ++c) residual[4 * i + c] = (uint8_t)(original[4 * i + c] - predicted[c]);
            }
        entropy(&w, residual, PIXELS, 1);
        written_pixels(&w, WIDTH, HEIGHT, original);
    }
    {
        writer_t w = {{0}, 0};
        bits(&w, 1, 1); bits(&w, 2, 2); bits(&w, 0, 1); /* subtract green */
        for (int i = 0; i < PIXELS; ++i) {
            memcpy(residual + i * 4, original + i * 4, 4);
            residual[i * 4] = (uint8_t)(original[i * 4] - original[i * 4 + 1]);
            residual[i * 4 + 2] = (uint8_t)(original[i * 4 + 2] - original[i * 4 + 1]);
        }
        entropy(&w, residual, PIXELS, 1);
        written_pixels(&w, WIDTH, HEIGHT, original);
    }
    {
        writer_t w = {{0}, 0};
        uint8_t coefficients[4] = {224, 63, 129, 255};
        bits(&w, 1, 1); bits(&w, 1, 2); bits(&w, 7, 3); /* color transform */
        entropy(&w, coefficients, 1, 0);
        bits(&w, 0, 1);
        for (int i = 0; i < PIXELS; ++i) {
            int r = original[4 * i], g = original[4 * i + 1], b = original[4 * i + 2];
            int sg = g < 128 ? g : g - 256, sr = r < 128 ? r : r - 256;
            int dr = -127 * sg, db = 63 * sg + 0; /* each product floors independently */
            int rb = -32 * sr;
            dr = dr >= 0 ? dr / 32 : -((-dr + 31) / 32);
            db = db >= 0 ? db / 32 : -((-db + 31) / 32);
            rb = rb >= 0 ? rb / 32 : -((-rb + 31) / 32);
            residual[i * 4] = (uint8_t)(r - dr);
            residual[i * 4 + 1] = (uint8_t)g;
            residual[i * 4 + 2] = (uint8_t)(b - db - rb);
            residual[i * 4 + 3] = original[i * 4 + 3];
        }
        entropy(&w, residual, PIXELS, 1);
        written_pixels(&w, WIDTH, HEIGHT, original);
    }
}

static void raw_alpha(void)
{
    size_t image_size = get32(fixture_rgb_webp + 16);
    const size_t count = 17 * 13;
    size_t alpha_size = count + 1, padded_alpha = alpha_size + (alpha_size & 1u);
    size_t length = 12 + 18 + 8 + padded_alpha + 8 + image_size + (image_size & 1u);
    uint8_t *file = calloc(length, 1);
    uint8_t values[17 * 13];
    CHECK(file);
    for (size_t i = 0; i < count; ++i) values[i] = (uint8_t)(i * 37);
    memcpy(file, "RIFF", 4); put32(file + 4, (uint32_t)(length - 8));
    memcpy(file + 8, "WEBPVP8X", 8); put32(file + 16, 10);
    file[20] = 16; file[24] = 16; file[27] = 12;
    memcpy(file + 30, "ALPH", 4); put32(file + 34, (uint32_t)alpha_size);
    memcpy(file + 38 + padded_alpha, fixture_rgb_webp + 12, 8 + image_size + (image_size & 1u));
    for (unsigned filter = 0; filter < 4; ++filter) {
        rmgui_fb_t out = {0};
        file[38] = (uint8_t)(filter << 2);
        for (int y = 0; y < 13; ++y)
            for (int x = 0; x < 17; ++x) {
                size_t i = (size_t)y * 17 + (size_t)x;
                int predicted = 0;
                if (filter && (x || y)) {
                    if (!x) predicted = values[i - 17];
                    else if (!y || filter == 1) predicted = values[i - 1];
                    else if (filter == 2) predicted = values[i - 17];
                    else predicted = clamp(values[i - 1] + values[i - 17] - values[i - 18]);
                }
                file[39 + i] = (uint8_t)(values[i] - predicted);
            }
        CHECK(rmgui_image_decode_webp(&out, file, length, NULL) == 0);
        CHECK(out.width == 17 && out.height == 13);
        for (size_t i = 0; i < count; ++i) CHECK(out.pixels[4 * i + 3] == values[i]);
        hash(out.pixels, count * 4);
        rmgui_fb_free(&out);
    }
    file[38] = 2; /* reserved compression method */
    unchanged(file, length, NULL);
    free(file);
}

static void mutations(const uint8_t *bytes, size_t length)
{
    const rmgui_image_limits_t limits = {128, UINT64_C(16384)};
    uint8_t *copy = malloc(length);
    CHECK(copy != NULL);
    for (size_t i = 0; i < length; ++i) {
        rmgui_fb_t out = {0};
        memcpy(copy, bytes, length);
        copy[i] ^= 0x80;
        int result = rmgui_image_decode_webp(&out, copy, length, &limits);
        if (result == 0) {
            CHECK(out.width > 0 && out.width <= limits.max_dimension);
            CHECK(out.height > 0 && out.height <= limits.max_dimension);
            CHECK((uint64_t)(unsigned)out.width * (unsigned)out.height <= limits.max_pixels);
            CHECK(out.pixels != NULL);
            rmgui_fb_free(&out);
        } else CHECK(result == -1 && !out.width && !out.height && !out.pixels);
    }
    free(copy);
}

static void malformed(void)
{
    uint8_t copy[sizeof(fixture_lossless_webp) + 32];
    rmgui_image_limits_t limits = RMGUI_IMAGE_LIMITS_DEFAULT;
    size_t length = sizeof(fixture_lossless_webp);
    memcpy(copy, fixture_lossless_webp, length);
    unchanged(NULL, 0, NULL);
    unchanged(copy, (size_t)INT_MAX + 1u, NULL);
    unchanged(copy, SIZE_MAX, NULL);
    CHECK(rmgui_image_decode_webp(NULL, copy, length, NULL) == -1);
    limits.max_dimension = 0; unchanged(copy, length, &limits);
    limits.max_dimension = -1; unchanged(copy, length, &limits);
    limits.max_dimension = INT_MAX; limits.max_pixels = 0; unchanged(copy, length, &limits);
    limits.max_pixels = UINT64_MAX;
    copy[0] = 'X'; unchanged(copy, length, NULL); copy[0] = 'R';
    copy[8] = 'X'; unchanged(copy, length, NULL); copy[8] = 'W';
    put32(copy + 16, UINT32_MAX); unchanged(copy, length, NULL);
    memcpy(copy, fixture_lossless_webp, length);
    copy[20] = 0; unchanged(copy, length, NULL);
    copy[20] = 0x2f;
    copy[24] |= 0x20; unchanged(copy, length, NULL); /* nonzero VP8L version */
    memcpy(copy, fixture_lossless_webp, length);
    put32(copy + 21, 16383u | (16383u << 14));
    unchanged(copy, length, NULL); /* default pixel limit */
    /* The format's maximum VP8L dimensions still fit INT_MAX bytes;
     * an explicit pixel ceiling must nevertheless be honored. */
    limits.max_pixels = 100;
    unchanged(copy, length, &limits);
    memcpy(copy, fixture_lossless_webp, length);
    copy[length] = 0; copy[length + 1] = 0;
    unchanged(copy, length + 2, NULL); /* trailing bytes */
    put32(copy + 4, (uint32_t)(length - 6));
    unchanged(copy, length + 2, NULL); /* incomplete chunk header */
    memcpy(copy, fixture_tiny_webp, sizeof(fixture_tiny_webp));
    copy[sizeof(fixture_tiny_webp) - 1] = 1;
    unchanged(copy, sizeof(fixture_tiny_webp), NULL); /* nonzero odd-chunk pad */
    memcpy(copy, fixture_tiny_webp, 25);
    copy[25] = 0;
    put32(copy + 4, 18); put32(copy + 16, 5);
    unchanged(copy, 26, NULL); /* valid framing, absent entropy stream */
    memcpy(copy, fixture_alpha_webp, sizeof(fixture_alpha_webp));
    copy[24] = 17;
    unchanged(copy, sizeof(fixture_alpha_webp), NULL); /* canvas/image mismatch */
    memcpy(copy, fixture_tiny_webp, sizeof(fixture_tiny_webp));
    memcpy(copy + sizeof(fixture_tiny_webp), fixture_tiny_webp + 12, sizeof(fixture_tiny_webp) - 12);
    put32(copy + 4, (uint32_t)(2 * sizeof(fixture_tiny_webp) - 20));
    unchanged(copy, 2 * sizeof(fixture_tiny_webp) - 12, NULL); /* two image chunks */
    {
        writer_t w = {{0}, 0};
        size_t n;
        uint8_t *file;
        bits(&w, 1, 1); bits(&w, 2, 2);
        bits(&w, 1, 1); bits(&w, 2, 2); /* duplicate transform */
        file = lossless_file(&w, 1, 1, &n); unchanged(file, n, NULL); free(file);
        memset(&w, 0, sizeof(w));
        bits(&w, 0, 1); bits(&w, 0, 1); bits(&w, 0, 1); /* no tx/cache/meta */
        bits(&w, 0, 1); bits(&w, 0, 4); /* normal tree, 4 lengths */
        bits(&w, 0, 12); /* empty code-length tree */
        file = lossless_file(&w, 1, 1, &n); unchanged(file, n, NULL); free(file);
        memset(&w, 0, sizeof(w));
        bits(&w, 0, 1); bits(&w, 0, 1); bits(&w, 0, 1);
        sparse_tree(&w, 280, 256, 256); /* length 1 before any pixel exists */
        simple(&w, 0); simple(&w, 0); simple(&w, 255); simple(&w, 0);
        file = lossless_file(&w, 1, 1, &n); unchanged(file, n, NULL); free(file);
    }
    {
        uint8_t animation[30] = {'R','I','F','F',22,0,0,0,'W','E','B','P',
                                 'V','P','8','X',10,0,0,0,2,0,0,0,0,0,0,0,0,0};
        unchanged(animation, sizeof(animation), NULL);
        memcpy(animation + 12, "ANIM", 4); unchanged(animation, sizeof(animation), NULL);
        memcpy(animation + 12, "ANMF", 4); unchanged(animation, sizeof(animation), NULL);
    }
    /* Every fixture includes bounded mutation probes of framing and entropy. */
    for (size_t i = 0; i < sizeof fixtures / sizeof fixtures[0]; ++i)
        mutations(fixtures[i].webp, fixtures[i].length);
    mutations(embedded_file_bytes[0], embedded_file_lengths[0]);
}

int main(int argc, char **argv)
{
    int print_digest = argc > 1 && !strcmp(argv[1], "--digest");
    references();
    color_reference();
    entropy_features();
    transforms();
    raw_alpha();
    malformed();
    if (print_digest) printf("digest=%08x\n", (unsigned)digest);
    else printf("image_webp: differential VP8/ALPH (peak RGB error %d), exact VP8L, limits and malformed streams OK\n",
                peak_rgb);
    return 0;
}
