/* Native CPU time for memory -> RGBA8 -> free. The comparator is test-only. */
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <rmgui/rmgui.h>
#include "../showcase/rmgui_showcase_assets.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { SAMPLES = 7 };

static double batch(showcase_asset_t image, int native, size_t iterations)
{
    clock_t start = clock();
    for (size_t i = 0; i < iterations; ++i) {
        if (native) {
            rmgui_fb_t fb;
            if (rmgui_image_decode_png(&fb, image.bytes, image.length, NULL)) return -1;
            rmgui_fb_free(&fb);
        } else {
            int w, h, channels;
            void *p = stbi_load_from_memory(image.bytes, (int)image.length, &w, &h, &channels, 4);
            if (!p) return -1;
            stbi_image_free(p);
        }
    }
    clock_t end = clock();
    if (start == (clock_t)-1 || end == (clock_t)-1) return -1;
    return (end - start) * 1e6 / CLOCKS_PER_SEC;
}

static int measure(const char *name, showcase_asset_t image)
{
    rmgui_fb_t fb;
    int w, h, channels;
    if (image.length > INT_MAX || rmgui_image_decode_png(&fb, image.bytes, image.length, NULL))
        return -1;
    unsigned char *p = stbi_load_from_memory(image.bytes, (int)image.length, &w, &h, &channels, 4);
    int equal = p && fb.width == w && fb.height == h &&
                memcmp(fb.pixels, p, (size_t)w * h * 4) == 0;
    stbi_image_free(p);
    rmgui_fb_free(&fb);
    if (!equal) return -1;

    /* Calibrate both decoders to millisecond batches, alternate order
     * and take the median time per image for each decoder. */
    size_t count[2] = {1, 1};
    for (int native = 0; native < 2; ++native) {
        while (count[native] < 65536) {
            double us = batch(image, native, count[native]);
            if (us < 0) return -1;
            if (us >= 2000) break;
            count[native] *= 2;
        }
    }
    double times[2][SAMPLES];
    for (int i = 0; i < SAMPLES; ++i) {
        for (int j = 0; j < 2; ++j) {
            int native = (i + j) % 2;
            double us = batch(image, native, count[native]);
            if (us <= 0) return -1;
            double *row = times[native];
            int k = i;
            for (; k && row[k - 1] > us; --k) row[k] = row[k - 1];
            row[k] = us;
        }
    }
    double stb = times[0][SAMPLES / 2] / count[0];
    double native = times[1][SAMPLES / 2] / count[1];
    printf("%-28s %4dx%-4d %10.2f %10.2f %7.2fx\n", name, w, h, stb, native, stb / native);
    return 0;
}

static int measure_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return -1;
    long n = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    unsigned char *data = n > 0 && n <= INT_MAX ? malloc((size_t)n) : NULL;
    int ok = data && fseek(file, 0, SEEK_SET) == 0 && fread(data, 1, (size_t)n, file) == (size_t)n;
    fclose(file);
    int rc = ok ? measure(path, (showcase_asset_t){data, (size_t)n}) : -1;
    free(data);
    return rc;
}

int main(int argc, char **argv)
{
    puts("PNG                           dimensions     stb us   RMGui us  speedup");
    const showcase_asset_t assets[] = {ASSET_PHOTO, ASSET_ICON, ASSET_SHEET};
    const char *const names[] = {"showcase photo", "showcase icon", "showcase sprite sheet"};
    const char *name;
    for (size_t i = 0; i < sizeof assets / sizeof *assets; ++i) {
        name = names[i];
        if (measure(name, assets[i])) goto fail;
    }
    for (int i = 1; i < argc; ++i) {
        name = argv[i];
        if (measure_file(name)) goto fail;
    }
    return 0;
fail:
    fprintf(stderr, "%s: input, pixel comparison or timing failed\n", name);
    return 1;
}
