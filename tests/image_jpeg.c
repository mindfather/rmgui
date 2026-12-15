/* Memory-only JPEG contract tests. The build embeds the ImageMagick fixtures
 * so native, wasm and sanitizer runs read the same bytes without file I/O. */
#include "rmgui/image_jpeg.h"
#include "image_fuzz.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../build/gen/image_jpeg_fixtures.h"

static int failures;
static uint32_t digest = UINT32_C(2166136261);

static void expect(int condition, const char *what)
{
    if (!condition) {
        fprintf(stderr, "FAIL image_jpeg: %s\n", what);
        ++failures;
    }
}

static void refused(const uint8_t *bytes, size_t length,
                    const rmgui_image_limits_t *limits)
{
    uint8_t sentinel = 93;
    rmgui_fb_t out = {7, 9, &sentinel};
    expect(rmgui_image_decode_jpeg(&out, bytes, length, limits) == -1,
           "invalid input is refused");
    expect(out.width == 7 && out.height == 9 && out.pixels == &sentinel &&
               sentinel == 93, "refusal leaves destination untouched");
}

static void hash_pixels(const rmgui_fb_t *fb)
{
    for (size_t i = 0; i < (size_t)fb->width * (size_t)fb->height * 4; ++i)
        digest = (digest ^ fb->pixels[i]) * UINT32_C(16777619);
}

static void check_orientation(const rmgui_fb_t *base, int orientation, int little)
{
    /* APP1: Exif, TIFF header, one SHORT orientation entry, next IFD=0. */
    uint8_t app1[] = {
        0xff, 0xe1, 0, 34, 'E', 'x', 'i', 'f', 0, 0,
        'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0,
        0x12, 1, 3, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0
    };
    if (!little) {
        const uint8_t big[] = {
            'M', 'M', 0, 42, 0, 0, 0, 8, 0, 1,
            1, 0x12, 0, 3, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0
        };
        memcpy(app1 + 10, big, sizeof big);
    }
    app1[little ? 28 : 29] = (uint8_t)orientation;
    size_t length = embedded_file_lengths[0] + sizeof app1;
    uint8_t *bytes = malloc(length);
    expect(bytes != NULL, "allocate EXIF fixture");
    if (bytes == NULL)
        return;
    memcpy(bytes, embedded_file_bytes[0], 2);
    memcpy(bytes + 2, app1, sizeof app1);
    memcpy(bytes + 2 + sizeof app1, embedded_file_bytes[0] + 2,
           embedded_file_lengths[0] - 2);
    rmgui_fb_t out = {0};
    int result = rmgui_image_decode_jpeg(&out, bytes, length, NULL);
    expect(result == 0, "EXIF-oriented JPEG decodes");
    if (result == 0) {
        int transpose = orientation >= 5;
        expect(out.width == (transpose ? base->height : base->width) &&
               out.height == (transpose ? base->width : base->height),
               "orientation publishes rotated dimensions");
        int equal = 1;
        for (int y = 0; y < base->height; ++y) {
            for (int x = 0; x < base->width; ++x) {
                int dx = x, dy = y;
                switch (orientation) {
                case 2: dx = base->width - 1 - x; break;
                case 3: dx = base->width - 1 - x; dy = base->height - 1 - y; break;
                case 4: dy = base->height - 1 - y; break;
                case 5: dx = y; dy = x; break;
                case 6: dx = base->height - 1 - y; dy = x; break;
                case 7: dx = base->height - 1 - y; dy = base->width - 1 - x; break;
                case 8: dx = y; dy = base->width - 1 - x; break;
                default: break;
                }
                if (dx < out.width && dy < out.height &&
                    memcmp(out.pixels + ((size_t)dy * (size_t)out.width + (size_t)dx) * 4,
                           base->pixels + ((size_t)y * (size_t)base->width + (size_t)x) * 4, 4) != 0)
                    equal = 0;
            }
        }
        expect(equal, "EXIF maps every pixel, including mirrors");
        hash_pixels(&out);
        rmgui_fb_free(&out);
    }
    free(bytes);
}

/* Minimal JPEG tables for DC-only blocks: quantizer 8 makes each DC
 * coefficient an exact sample offset from 128. Both Huffman codes are 0:
 * the DC symbol encodes a five-bit amplitude and the AC symbol is EOB. */
static const uint8_t block_tables[] = {
    0xff, 0xd8,
    0xff, 0xdb, 0, 67, 0,
    8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
    8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
    8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
    8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 8,
    0xff, 0xc4, 0, 38,
    0x00, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5,
    0x10, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

static void check_blocks(const uint8_t *bytes, size_t length, int width, int height,
                         const uint8_t (*rgb)[3], const char *what)
{
    rmgui_fb_t out = {0};
    int result = rmgui_image_decode_jpeg(&out, bytes, length, NULL);
    int equal = result == 0 && out.width == width && out.height == height &&
                out.pixels != NULL;
    for (int y = 0; equal && y < height; ++y) {
        for (int x = 0; equal && x < width; ++x) {
            const uint8_t *p = out.pixels + 4 * (y * width + x);
            const uint8_t *q = rgb[(y / 8) * ((width + 7) / 8) + x / 8];
            equal = abs(p[0] - q[0]) <= 1 && abs(p[1] - q[1]) <= 1 &&
                    abs(p[2] - q[2]) <= 1 && p[3] == 255;
        }
    }
    expect(equal, what);
    if (equal)
        hash_pixels(&out);
    rmgui_fb_free(&out);
}

static void check_known_blocks(void)
{
    const uint8_t color[] = {
        0xff, 0xc0, 0, 17, 8, 0, 2, 0, 3, 3, 1, 0x11, 0, 2, 0x11, 0, 3, 0x11, 0,
        0xff, 0xda, 0, 12, 3, 1, 0, 2, 0, 3, 0, 0, 63, 0,
        0x2c, 0x39, 0x87, 0xff, 0xd9 /* Y=108, Cb=104, Cr=152. */
    };
    const uint8_t color_rgb[][3] = {{142, 99, 65}};
    uint8_t color_jpeg[sizeof block_tables + sizeof color];
    memcpy(color_jpeg, block_tables, sizeof block_tables);
    memcpy(color_jpeg + sizeof block_tables, color, sizeof color);
    check_blocks(color_jpeg, sizeof color_jpeg, 3, 2, color_rgb,
                 "4:4:4 DC-only block decodes to known non-neutral RGB");

    const uint8_t gray_header[] = {
        0xff, 0xc0, 0, 11, 8, 0, 9, 0, 17, 1, 1, 0x11, 0,
        0xff, 0xdd, 0, 4, 0, 1, /* One MCU per restart interval. */
        0xff, 0xda, 0, 8, 1, 1, 0, 0, 63, 0
    };
    const uint8_t gray_scan[] = {
        57, 0xff, 0xd0, 29, 0xff, 0xd1, 1, 0xff, 0xd2,
        65, 0xff, 0xd3, 93, 0xff, 0xd4, 121, 0xff, 0xd9
    };
    const uint8_t gray_rgb[][3] = {
        {111, 111, 111}, {104, 104, 104}, {97, 97, 97},
        {144, 144, 144}, {151, 151, 151}, {158, 158, 158}
    };
    uint8_t gray_jpeg[sizeof block_tables + sizeof gray_header + sizeof gray_scan];
    uint8_t *scan = gray_jpeg + sizeof block_tables + sizeof gray_header;
    memcpy(gray_jpeg, block_tables, sizeof block_tables);
    memcpy(gray_jpeg + sizeof block_tables, gray_header, sizeof gray_header);
    memcpy(scan, gray_scan, sizeof gray_scan);
    check_blocks(gray_jpeg, sizeof gray_jpeg, 17, 9, gray_rgb,
                 "grayscale restarts reset DC predictors across partial edge blocks");

    scan[0] |= 0x80; /* No Huffman code starts with 1. */
    refused(gray_jpeg, sizeof gray_jpeg, NULL);
    scan[0] = gray_scan[0];
    scan[2] = 0xd1; /* RST1 where RST0 is required. */
    refused(gray_jpeg, sizeof gray_jpeg, NULL);
}

static void check_oversized_header(void)
{
    size_t length = embedded_file_lengths[0];
    uint8_t *bytes = malloc(length);
    expect(bytes != NULL, "allocate oversized-header fixture");
    if (bytes == NULL)
        return;
    memcpy(bytes, embedded_file_bytes[0], length);
    for (size_t pos = 2; pos + 8 < length; ++pos) {
        if (bytes[pos] == 0xff && bytes[pos + 1] == 0xc0) {
            memset(bytes + pos + 5, 0xff, 4);
            rmgui_image_limits_t limits = {INT_MAX, UINT64_MAX};
            refused(bytes, length, &limits);
            free(bytes);
            return;
        }
    }
    expect(0, "baseline fixture includes SOF0");
    free(bytes);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--generated") == 0)
        return check_generated(&rmgui_image_codec_jpeg);
    int digest_only = argc == 2 && strcmp(argv[1], "--digest") == 0;
    rmgui_fb_t base = {0};
    expect(strcmp(rmgui_image_codec_jpeg.name, "jpeg") == 0 &&
           rmgui_image_codec_jpeg.decode == rmgui_image_decode_jpeg,
           "descriptor names and exposes direct API");
    expect(!rmgui_image_codec_jpeg.sniff(NULL, 0), "NULL sniff is safe");
    for (size_t i = 0; i < embedded_file_count; ++i) {
        const uint8_t *bytes = embedded_file_bytes[i];
        size_t length = embedded_file_lengths[i];
        rmgui_fb_t out = {0};
        expect(rmgui_image_codec_jpeg.sniff(bytes, length), "JPEG signature recognised");
        int result = rmgui_image_codec_jpeg.decode(&out, bytes, length, NULL);
        expect(result == 0, "baseline/progressive fixture decodes");
        if (result == 0) {
            expect(out.width == 32 && out.height == 24, "fixture dimensions");
            int opaque = 1;
            for (size_t p = 3; p < (size_t)out.width * (size_t)out.height * 4; p += 4)
                if (out.pixels[p] != 255)
                    opaque = 0;
            expect(opaque, "every JPEG pixel has alpha 255");
            expect(abs((int)out.pixels[0] - 213) <= 5 &&
                   abs((int)out.pixels[1] - 75) <= 5 &&
                   abs((int)out.pixels[2] - 67) <= 5,
                   "decoded corner matches independently specified artwork");
            hash_pixels(&out);
            if (i == 0)
                base = out;
            else
                rmgui_fb_free(&out);
        }
        for (size_t cut = 0; cut < length; ++cut)
            refused(bytes, cut, NULL);
        rmgui_image_limits_t limits = {31, UINT64_C(768)};
        refused(bytes, length, &limits);
        limits = (rmgui_image_limits_t){32, UINT64_C(767)};
        refused(bytes, length, &limits);
        limits = (rmgui_image_limits_t){0, UINT64_C(768)};
        refused(bytes, length, &limits);
        limits = (rmgui_image_limits_t){32, 0};
        refused(bytes, length, &limits);
        limits = (rmgui_image_limits_t){32, UINT64_C(768)};
        out = (rmgui_fb_t){0};
        expect(rmgui_image_decode_jpeg(&out, bytes, length, &limits) == 0,
               "exact dimension/pixel limits accepted");
        rmgui_fb_free(&out);
    }
    const uint8_t invalid[] = {0xff, 0xd8, 0xff, 0xda, 0, 2, 0xff, 0xd9};
    refused(invalid, sizeof invalid, NULL);
    refused(NULL, 0, NULL);
    refused(embedded_file_bytes[0], SIZE_MAX, NULL);
    check_oversized_header();
    check_known_blocks();
    expect(rmgui_image_decode_jpeg(NULL, embedded_file_bytes[0],
               embedded_file_lengths[0], NULL) == -1, "NULL output refused");
    if (base.pixels != NULL) {
        for (int orientation = 1; orientation <= 8; ++orientation) {
            check_orientation(&base, orientation, 1);
            check_orientation(&base, orientation, 0);
        }
        rmgui_fb_free(&base);
    }
    if (digest_only)
        printf("digest=%08x\n", (unsigned)digest);
    else if (!failures)
        puts("image_jpeg: ok");
    return failures ? 1 : 0;
}
