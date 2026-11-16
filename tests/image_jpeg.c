/* Memory-only JPEG contract tests, using independent ImageMagick fixtures.
 * The build embeds the files with the showcase's bin2c mechanism so native,
 * wasm and sanitizer runs read exactly the same bytes without file I/O. */
#include "rmgui/image_jpeg.h"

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
            /* 65535 squared fits uint64_t but not stb's signed byte size. */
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
