/* Native-endian records from the seeded image generators: width, height,
 * two encoded lengths (all uint32_t), then expected RGBA, valid and damaged
 * images. Exact-size allocations let ASan check the end of each input. */
#ifndef TESTS_IMAGE_FUZZ_H
#define TESTS_IMAGE_FUZZ_H

#include "rmgui/image.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *read_generated(size_t size)
{
    uint8_t *bytes = malloc(size);
    if (bytes == NULL || fread(bytes, 1, size, stdin) != size) {
        free(bytes);
        return NULL;
    }
    return bytes;
}

static const char *check_pair(const rmgui_image_codec_t *codec, const uint32_t header[4],
                              const uint8_t *rgba, const uint8_t *valid, const uint8_t *damaged)
{
    if (!rgba || !valid || !damaged)
        return "could not read complete record";
    rmgui_fb_t fb = {0};
    if (codec->decode(&fb, valid, header[2], NULL) != 0)
        return "complete image refused";
    int equal = fb.width == (int)header[0] && fb.height == (int)header[1] && fb.pixels &&
                memcmp(fb.pixels, rgba, (size_t)header[0] * header[1] * RMGUI_FB_BYTES_PER_PIXEL) == 0;
    rmgui_fb_free(&fb);
    if (!equal)
        return "wrong image dimensions or pixels";

    uint8_t guard[] = {1, 2, 3, 4};
    fb = (rmgui_fb_t){7, 9, guard};
    int rc = codec->decode(&fb, damaged, header[3], NULL);
    if (rc == 0)
        rmgui_fb_free(&fb);
    if (rc != -1 || fb.width != 7 || fb.height != 9 || fb.pixels != guard ||
        memcmp(guard, (const uint8_t[]){1, 2, 3, 4}, sizeof guard))
        return "accepted or touched *out";
    return NULL;
}

static int check_generated(const rmgui_image_codec_t *codec)
{
    for (;;) {
        uint32_t header[4];
        size_t n = fread(header, 1, sizeof header, stdin);
        if (n == 0 && feof(stdin) && !ferror(stdin))
            return 0;
        if (n != sizeof header || !header[0] || !header[1] ||
            (uint64_t)header[0] * header[1] > 65536 ||
            !header[2] || header[2] > 1048576 || !header[3] || header[3] > 1048576) {
            fprintf(stderr, "invalid generated %s record header\n", codec->name);
            return 1;
        }
        uint8_t *rgba = read_generated((size_t)header[0] * header[1] * RMGUI_FB_BYTES_PER_PIXEL);
        uint8_t *valid = read_generated(header[2]);
        uint8_t *damaged = read_generated(header[3]);
        const char *error = check_pair(codec, header, rgba, valid, damaged);
        free(damaged);
        free(valid);
        free(rgba);
        if (error) {
            printf("FAIL generated %s (%s)\n", codec->name, error);
            return 1;
        }
        if (puts("OK") == EOF || fflush(stdout) != 0)
            return 1;
    }
}

#endif
