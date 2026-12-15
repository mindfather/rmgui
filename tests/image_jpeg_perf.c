/* Optional native benchmark: memory -> fresh RGBA8 -> free. */
#include <rmgui/image_jpeg.h>

#include <limits.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <jpeglib.h>
#ifndef JCS_ALPHA_EXTENSIONS
#error "bench-jpeg requires libjpeg-turbo headers with JCS_EXT_RGBA"
#endif

#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#if defined(__aarch64__) || defined(__ARM_NEON)
#define STBI_NEON
#endif
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include "../build/gen/image_jpeg_fixtures.h"

#if defined(STBI_SSE2)
#define STB_NAME "stb_image (SSE2)"
#elif defined(STBI_NEON)
#define STB_NAME "stb_image (NEON)"
#else
#define STB_NAME "stb_image (scalar)"
#endif

struct jpeg_input {
    const uint8_t *bytes;
    size_t length;
};

static int decode_rmgui(rmgui_fb_t *out, struct jpeg_input in)
{
    return rmgui_image_decode_jpeg(out, in.bytes, in.length, NULL);
}

static int decode_stb(rmgui_fb_t *out, struct jpeg_input in)
{
    out->pixels = stbi_load_from_memory(in.bytes, (int)in.length,
                                         &out->width, &out->height, NULL, 4);
    return out->pixels ? 0 : -1;
}

static void release_stb(rmgui_fb_t *fb)
{
    stbi_image_free(fb->pixels);
}

struct turbo_error {
    struct jpeg_error_mgr base;
    jmp_buf jump;
};

static void turbo_error_exit(j_common_ptr cinfo)
{
    struct turbo_error *error = (struct turbo_error *)cinfo->err;
    cinfo->err->output_message(cinfo);
    longjmp(error->jump, 1);
}

/* Mutable decoder state lives in the caller so it survives longjmp. */
static int read_turbo(rmgui_fb_t *out, struct jpeg_input in,
                      struct jpeg_decompress_struct *cinfo, struct turbo_error *error)
{
    cinfo->err = jpeg_std_error(&error->base);
    error->base.error_exit = turbo_error_exit;
    if (setjmp(error->jump)) return -1;

    jpeg_create_decompress(cinfo);
    jpeg_mem_src(cinfo, in.bytes, (unsigned long)in.length);
    if (jpeg_read_header(cinfo, TRUE) != JPEG_HEADER_OK) return -1;
    cinfo->out_color_space = JCS_EXT_RGBA;
    cinfo->dct_method = JDCT_ISLOW;
    if (!jpeg_start_decompress(cinfo)) return -1;
    if ((uint64_t)cinfo->output_width * cinfo->output_height > SIZE_MAX / 4) return -1;

    size_t stride = (size_t)cinfo->output_width * 4;
    out->width = (int)cinfo->output_width;
    out->height = (int)cinfo->output_height;
    out->pixels = malloc(stride * cinfo->output_height);
    if (!out->pixels) return -1;
    while (cinfo->output_scanline < cinfo->output_height) {
        JSAMPROW row = out->pixels + (size_t)cinfo->output_scanline * stride;
        if (jpeg_read_scanlines(cinfo, &row, 1) != 1) return -1;
    }
    return jpeg_finish_decompress(cinfo) ? 0 : -1;
}

static void release_turbo(rmgui_fb_t *fb)
{
    free(fb->pixels);
}

static int decode_turbo(rmgui_fb_t *out, struct jpeg_input in)
{
    struct jpeg_decompress_struct cinfo = {0};
    struct turbo_error error;
    int result = read_turbo(out, in, &cinfo, &error);
    jpeg_destroy_decompress(&cinfo);
    if (result != 0) {
        release_turbo(out);
        *out = (rmgui_fb_t){0};
    }
    return result;
}

enum { RMGUI, STB, TURBO, DECODERS, SAMPLES = 9 };

static const struct decoder {
    const char *name;
    int (*decode)(rmgui_fb_t *, struct jpeg_input);
    void (*release)(rmgui_fb_t *);
} decoders[DECODERS] = {
    [RMGUI] = {"RMGui", decode_rmgui, rmgui_fb_free},
    [STB] = {STB_NAME, decode_stb, release_stb},
    [TURBO] = {"libjpeg-turbo", decode_turbo, release_turbo},
};

static void print_difference(int other, const rmgui_fb_t *images, size_t pixels)
{
    uint64_t sum = 0;
    int max = 0;
    const uint8_t *a = images[RMGUI].pixels, *b = images[other].pixels;
    for (size_t p = 0; p < pixels * 4; p += 4) {
        for (size_t c = 0; c < 3; ++c) {
            int delta = abs((int)a[p + c] - b[p + c]);
            sum += (unsigned)delta;
            if (delta > max) max = delta;
        }
    }
    printf("  RMGui vs %-16s RGB absolute error: mean %.4f, max %d\n",
           decoders[other].name, (double)sum / (pixels * 3), max);
}

static int check_pixels(const char *name, struct jpeg_input in, int width, int height)
{
    rmgui_fb_t images[DECODERS] = {0};
    int result = -1;
    size_t pixels = 0;
    /* Decode RMGui first so its normal limits apply before comparator allocations. */
    for (int d = 0; d < DECODERS; ++d) {
        rmgui_fb_t *fb = &images[d];
        if (decoders[d].decode(fb, in) != 0) {
            fprintf(stderr, "%s: %s could not decode input\n", name, decoders[d].name);
            goto done;
        }
        if (!fb->pixels || fb->width <= 0 || fb->height <= 0) {
            fprintf(stderr, "%s: %s returned an empty image\n", name, decoders[d].name);
            goto done;
        }
        if (width == 0) {
            width = fb->width;
            height = fb->height;
        }
        if (fb->width != width || fb->height != height) {
            fprintf(stderr, "%s: %s dimensions %dx%d, expected %dx%d\n",
                    name, decoders[d].name, fb->width, fb->height, width, height);
            goto done;
        }
        pixels = (size_t)width * height;
        for (size_t p = 3; p < pixels * 4; p += 4) {
            if (fb->pixels[p] != 255) {
                fprintf(stderr, "%s: %s returned non-opaque alpha\n", name, decoders[d].name);
                goto done;
            }
        }
    }
    printf("%s (%dx%d)\n", name, width, height);
    print_difference(STB, images, pixels);
    print_difference(TURBO, images, pixels);
    result = 0;
done:
    for (int d = 0; d < DECODERS; ++d)
        decoders[d].release(&images[d]);
    return result;
}

static double batch(const struct decoder *decoder, struct jpeg_input in, size_t count)
{
    clock_t start = clock();
    for (size_t i = 0; i < count; ++i) {
        rmgui_fb_t fb = {0};
        if (decoder->decode(&fb, in) != 0) return -1;
        decoder->release(&fb);
    }
    clock_t end = clock();
    if (start == (clock_t)-1 || end == (clock_t)-1) return -1;
    return (end - start) * 1e6 / CLOCKS_PER_SEC;
}

static int measure(const char *name, struct jpeg_input in, int width, int height)
{
    if (check_pixels(name, in, width, height) != 0) return -1;

    /* Calibrate to similar batch durations, then rotate the execution order
     * so each decoder runs first, second and third equally often. */
    size_t count[DECODERS];
    double samples[DECODERS][SAMPLES];
    int d;
    for (d = 0; d < DECODERS; ++d) {
        for (count[d] = 1; count[d] < 65536; count[d] *= 2) {
            double us = batch(&decoders[d], in, count[d]);
            if (us < 0) goto timing_failed;
            if (us >= 10000) break;
        }
    }
    for (int i = 0; i < SAMPLES; ++i) {
        for (int j = 0; j < DECODERS; ++j) {
            d = (i + j) % DECODERS;
            double us = batch(&decoders[d], in, count[d]);
            if (us <= 0) goto timing_failed;
            double *row = samples[d];
            int k = i;
            for (; k && row[k - 1] > us; --k) row[k] = row[k - 1];
            row[k] = us;
        }
    }
    for (d = 0; d < DECODERS; ++d)
        printf("  %-25s %10.2f us/image\n", decoders[d].name,
               samples[d][SAMPLES / 2] / count[d]);
    return 0;

timing_failed:
    fprintf(stderr, "%s: %s timing failed\n", name, decoders[d].name);
    return -1;
}

static int measure_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) {
        perror(path);
        return -1;
    }
    long n = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    uint8_t *bytes = n > 0 && n <= INT_MAX ? malloc((size_t)n) : NULL;
    int ok = bytes && fseek(file, 0, SEEK_SET) == 0 && fread(bytes, 1, (size_t)n, file) == (size_t)n;
    fclose(file);
    if (!ok) fprintf(stderr, "%s: could not load JPEG into memory\n", path);
    int result = ok ? measure(path, (struct jpeg_input){bytes, (size_t)n}, 0, 0) : -1;
    free(bytes);
    return result;
}

int main(int argc, char **argv)
{
    puts("Median CPU time per fresh RGBA8 decode + free (input already in memory).");
    for (size_t i = 0; i < embedded_file_count; ++i) {
        struct jpeg_input in = {embedded_file_bytes[i], embedded_file_lengths[i]};
        if (measure(embedded_file_paths[i], in, 32, 24) != 0) return 1;
    }
    /* Optional photographs should not require EXIF reorientation: the two
     * comparators do not apply it. */
    for (int i = 1; i < argc; ++i)
        if (measure_file(argv[i]) != 0) return 1;
    return 0;
}
