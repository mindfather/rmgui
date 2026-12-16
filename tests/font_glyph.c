/*
 * font_glyph — the per-glyph font calls (rmgui_font_glyph_index,
 * rmgui_font_vmetrics, rmgui_font_scale_for_pixel_height and
 * rmgui_font_glyph_*) against the face reader they wrap: for every glyph of
 * each face named, and of a TrueType and a CFF fixture, the same glyphs,
 * metrics, kerning and boxes, and coverage byte for byte with the reader's
 * own raster, drawn in exactly the scratch the size query reports and
 * without a single allocation. A bitmap larger than the glyph box is zero
 * past it and leaves the stride padding alone; a smaller one is the box's
 * clip. Scratch one byte short is refused, as are provider and empty fonts,
 * glyphs out of range, bad scales and bad bitmaps. (ttf_fuzz drives
 * outlines past the edge bound through the same scratch path.)
 *
 * usage: font_glyph [--digest] <font>...
 */
#include "rmgui.h"
#include "ttf_internal.h"
#include "ttf_fixtures.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *face_name = "";
static uint32_t current_glyph;

#define CHECK(x)                                                              \
    do {                                                                      \
        if (!(x)) {                                                           \
            fprintf(stderr, "font-glyph: FAIL %s:%d: %s (%s, glyph %u)\n",   \
                    __FILE__, __LINE__, #x, face_name,                        \
                    (unsigned)current_glyph);                                 \
            exit(1);                                                          \
        }                                                                     \
    } while (0)

static int allocation_guard;

void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);

void *__wrap_malloc(size_t n)
{
    CHECK(!allocation_guard);
    return __real_malloc(n);
}

void *__wrap_calloc(size_t n, size_t size)
{
    CHECK(!allocation_guard);
    return __real_calloc(n, size);
}

void *__wrap_realloc(void *p, size_t n)
{
    CHECK(!allocation_guard);
    return __real_realloc(p, n);
}

#define SIDE 192
#define BITMAP (SIDE * SIDE)
static unsigned char expected[BITMAP], actual[BITMAP], framed[BITMAP];
static union {
    float align;
    unsigned char bytes[4 << 20];
} scratch;
static rmgui_font_t font;
static uint32_t digest = 2166136261u;
static long glyphs, rasters, refusals, clips;

static const float pixel_heights[] = {9.0f, 16.0f, 33.0f};

static uint32_t hash_bytes(uint32_t hash, const void *p, size_t n)
{
    const unsigned char *b = p;
    for (size_t i = 0; i < n; ++i)
        hash = (hash ^ b[i]) * 16777619u;
    return hash;
}

static uint32_t hash_int(uint32_t hash, int value)
{
    uint32_t v = (uint32_t)value;
    return hash_bytes(hash, &v, sizeof v);
}

static unsigned char *load(const char *path, size_t *length)
{
    FILE *fp = fopen(path, "rb");
    long end;
    unsigned char *data = NULL;
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) == 0 && (end = ftell(fp)) > 0 &&
        fseek(fp, 0, SEEK_SET) == 0 && (data = malloc((size_t)end)) != NULL &&
        fread(data, 1, (size_t)end, fp) == (size_t)end)
        *length = (size_t)end;
    else {
        free(data);
        data = NULL;
    }
    fclose(fp);
    return data;
}

/* The pixel box rmgui_font_glyph_box must report: the face box scaled,
 * floored and ceiled, or zero without one. */
static void expected_box(const rmgui_ttf_t *ref, uint32_t g, float scale,
                         int box[4])
{
    int b[4];
    if (!rmgui__ttf_box(ref, g, b)) {
        box[0] = box[1] = box[2] = box[3] = 0;
        return;
    }
    box[0] = (int)floor(b[0] * scale + 0.0f);
    box[1] = (int)floor(-b[3] * scale + 0.0f);
    box[2] = (int)ceil(b[2] * scale + 0.0f);
    box[3] = (int)ceil(-b[1] * scale + 0.0f);
}

/* Glyph `g` at `scale` through the public calls against the reader. */
static void check_raster(const rmgui_ttf_t *ref, uint32_t g, float scale)
{
    int want[4], x0, y0, x1, y1;
    expected_box(ref, g, scale, want);
    CHECK(rmgui_font_glyph_box(&font, g, scale, &x0, &y0, &x1, &y1) == 0);
    CHECK(x0 == want[0] && y0 == want[1] && x1 == want[2] && y1 == want[3]);
    size_t need = rmgui_font_glyph_scratch_bytes(&font, g, scale);
    int w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0) {
        /* No coverage: nothing to measure, and the bitmap is cleared. */
        CHECK(need == 0);
        memset(actual, 0xAA, 6);
        CHECK(rmgui_font_glyph_render(&font, g, scale, actual, 3, 2, 3, NULL, 0) == 0);
        for (int i = 0; i < 6; ++i)
            CHECK(actual[i] == 0);
        return;
    }
    if ((long)(w + 3) * (h + 2) > BITMAP)
        return;
    CHECK(need != SIZE_MAX && need <= sizeof scratch.bytes - 3);
    size_t bytes = (size_t)w * (size_t)h;
    allocation_guard = 0;
    memset(expected, 0, bytes);
    CHECK(rmgui__ttf_render(ref, g, scale, x0, y0, expected, w, h, w));
    allocation_guard = 1;
    unsigned skew = g % 4u;
    memset(actual, 0xAA, bytes);
    CHECK(rmgui_font_glyph_render(&font, g, scale, actual, w, h, w,
                                  scratch.bytes + skew, need) == 0);
    CHECK(memcmp(expected, actual, bytes) == 0);
    digest = hash_bytes(digest, actual, bytes);
    ++rasters;
    /* The measured scratch less its alignment slack is the least that
     * draws; a byte less is refused. */
    size_t least = need - (RMGUI_TTF_SCRATCH_ALIGN - 1u);
    if (g % 3u == 0) {
        CHECK(rmgui_font_glyph_render(&font, g, scale, actual, w, h, w,
                                      scratch.bytes, least) == 0);
        CHECK(memcmp(expected, actual, bytes) == 0);
        CHECK(rmgui_font_glyph_render(&font, g, scale, actual, w, h, w,
                                      scratch.bytes, least - 1u) == -1);
        ++refusals;
    }
    if (g % 7u == 0) {
        /* Larger than the box, with stride padding: the box, then zeros,
         * and the padding untouched. */
        int fw = w + 3, fh = h + 2, stride = w + 5;
        CHECK((long)stride * fh <= BITMAP);
        memset(framed, 0xAA, (size_t)stride * (size_t)fh);
        CHECK(rmgui_font_glyph_render(&font, g, scale, framed, fw, fh, stride,
                                      scratch.bytes, need) == 0);
        for (int y = 0; y < fh; ++y)
            for (int x = 0; x < stride; ++x) {
                unsigned char v = framed[(size_t)y * (size_t)stride + (size_t)x];
                if (x >= fw)
                    CHECK(v == 0xAA);
                else if (x < w && y < h)
                    CHECK(v == expected[(size_t)y * (size_t)w + (size_t)x]);
                else
                    CHECK(v == 0);
            }
        /* Smaller: the box's top-left clip. */
        if (w > 1 && h > 1) {
            CHECK(rmgui_font_glyph_render(&font, g, scale, framed, w - 1, h - 1,
                                          w, scratch.bytes, need) == 0);
            for (int y = 0; y < h - 1; ++y)
                CHECK(memcmp(framed + (size_t)y * (size_t)w,
                             expected + (size_t)y * (size_t)w,
                             (size_t)w - 1u) == 0);
        }
        ++clips;
    }
}

static void check_face(const unsigned char *data, size_t length)
{
    rmgui_ttf_t ref;
    CHECK(rmgui_font_init(&font, data, length) == 0);
    CHECK(rmgui__ttf_init(&ref, data, length) == 0);
    allocation_guard = 1;
    current_glyph = 0;
    for (uint32_t cp = 0; cp < 0x110000u; cp += cp < 0x3000u ? 1u : 61u)
        CHECK(rmgui_font_glyph_index(&font, cp) == rmgui__ttf_glyph(&ref, cp));
    int ascent = 0, descent = 0, line_gap = 0;
    CHECK(rmgui_font_vmetrics(&font, &ascent, &descent, &line_gap) == 0);
    CHECK(ascent == ref.ascent && descent == ref.descent && line_gap == ref.line_gap);
    CHECK(rmgui_font_vmetrics(&font, NULL, NULL, NULL) == 0);
    digest = hash_int(hash_int(hash_int(digest, ascent), descent), line_gap);
    for (uint32_t g = 0; g < ref.glyphs; ++g) {
        int advance = 0, lsb = 0;
        current_glyph = g;
        CHECK(rmgui_font_glyph_hmetrics(&font, g, &advance, &lsb) == 0);
        CHECK(advance == rmgui__ttf_advance(&ref, g) && lsb == rmgui__ttf_lsb(&ref, g));
        CHECK(rmgui_font_glyph_hmetrics(&font, g, NULL, NULL) == 0);
        digest = hash_int(hash_int(digest, advance), lsb);
        for (size_t s = 0; s < sizeof pixel_heights / sizeof pixel_heights[0]; ++s) {
            float scale = rmgui_font_scale_for_pixel_height(&font, pixel_heights[s]);
            CHECK(scale == pixel_heights[s] / (float)(ref.ascent - ref.descent));
            check_raster(&ref, g, scale);
        }
        ++glyphs;
    }
    /* Kerning over the glyphs of Latin text. */
    for (uint32_t a = 'A'; a <= 'z'; ++a)
        for (uint32_t b = 'A'; b <= 'z'; ++b) {
            uint32_t ga = rmgui__ttf_glyph(&ref, a), gb = rmgui__ttf_glyph(&ref, b);
            int kern = rmgui_font_glyph_kern(&font, ga, gb);
            CHECK(kern == rmgui__ttf_kern(&ref, ga, gb));
            digest = hash_int(digest, kern);
        }
    allocation_guard = 0;
    rmgui_font_fini(&font);
}

/* Every call refuses a font without a TrueType face. */
static void check_no_face(const rmgui_font_t *f)
{
    int v = 7;
    unsigned char out[4] = {1, 2, 3, 4};
    CHECK(rmgui_font_glyph_index(f, 'A') == 0);
    CHECK(rmgui_font_vmetrics(f, &v, &v, &v) == -1 && v == 7);
    CHECK(rmgui_font_scale_for_pixel_height(f, 16.0f) == 0.0f);
    CHECK(rmgui_font_glyph_hmetrics(f, 1, &v, &v) == -1 && v == 7);
    CHECK(rmgui_font_glyph_kern(f, 1, 2) == 0);
    CHECK(rmgui_font_glyph_box(f, 1, 0.01f, &v, &v, &v, &v) == -1 && v == 7);
    CHECK(rmgui_font_glyph_scratch_bytes(f, 1, 0.01f) == SIZE_MAX);
    CHECK(rmgui_font_glyph_render(f, 1, 0.01f, out, 2, 2, 2, scratch.bytes,
                                  sizeof scratch.bytes) == -1);
    CHECK(out[0] == 1 && out[3] == 4);
}

static int stub_advance(void *user, uint32_t cp)
{
    (void)user, (void)cp;
    return 500;
}

static int stub_box(void *user, uint32_t cp, int px, int *x0, int *y0, int *x1,
                    int *y1)
{
    (void)user, (void)cp, (void)px;
    *x0 = *y0 = 0;
    *x1 = *y1 = 1;
    return 1;
}

static int stub_render(void *user, uint32_t cp, int px, unsigned char *out,
                       int w, int h, int stride)
{
    (void)user, (void)cp, (void)px, (void)stride;
    memset(out, 255, (size_t)w * (size_t)h);
    return 1;
}

/* Refusals: no face, out-of-range glyphs, bad scales and bitmaps, all
 * without allocating. */
static void check_refusals(const unsigned char *data, size_t length)
{
    static const rmgui_font_provider_t stub = {800, -200, stub_advance, NULL,
                                               stub_box, stub_render};
    static rmgui_font_t provider, empty;
    current_glyph = 0;
    face_name = "refusals";
    CHECK(rmgui_font_init_provider(&provider, &stub, NULL) == 0);
    allocation_guard = 1;
    check_no_face(NULL);
    check_no_face(&empty);
    check_no_face(&provider);
    allocation_guard = 0;
    rmgui_font_fini(&provider);

    rmgui_ttf_t ref;
    CHECK(rmgui_font_init(&font, data, length) == 0);
    CHECK(rmgui__ttf_init(&ref, data, length) == 0);
    allocation_guard = 1;
    uint32_t o = rmgui_font_glyph_index(&font, 'O');
    float scale = rmgui_font_scale_for_pixel_height(&font, 16.0f);
    int v = 7;
    CHECK(o != 0);
    current_glyph = o;
    /* Glyphs past the face. */
    CHECK(rmgui_font_glyph_hmetrics(&font, ref.glyphs, &v, &v) == -1 && v == 7);
    CHECK(rmgui_font_glyph_box(&font, ref.glyphs, scale, &v, &v, &v, &v) == -1);
    CHECK(rmgui_font_glyph_scratch_bytes(&font, ref.glyphs, scale) == SIZE_MAX);
    CHECK(rmgui_font_glyph_render(&font, ref.glyphs, scale, actual, 8, 8, 8,
                                  scratch.bytes, sizeof scratch.bytes) == -1);
    /* Scales that are not a positive finite size. */
    const float bad[] = {0.0f, -scale, NAN, INFINITY};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        CHECK(rmgui_font_glyph_box(&font, o, bad[i], &v, &v, &v, &v) == -1);
        CHECK(rmgui_font_glyph_scratch_bytes(&font, o, bad[i]) == SIZE_MAX);
        CHECK(rmgui_font_glyph_render(&font, o, bad[i], actual, 8, 8, 8,
                                      scratch.bytes, sizeof scratch.bytes) == -1);
    }
    /* Bitmaps that are not one. */
    CHECK(rmgui_font_glyph_render(&font, o, scale, NULL, 8, 8, 8, scratch.bytes,
                                  sizeof scratch.bytes) == -1);
    CHECK(rmgui_font_glyph_render(&font, o, scale, actual, 8, 8, 7, scratch.bytes,
                                  sizeof scratch.bytes) == -1);
    CHECK(rmgui_font_glyph_render(&font, o, scale, actual, -1, 8, 8, scratch.bytes,
                                  sizeof scratch.bytes) == -1);
    CHECK(rmgui_font_glyph_render(&font, o, scale, NULL, 0, 0, 0, NULL, 0) == 0);
    /* No scratch for an outline. */
    CHECK(rmgui_font_glyph_render(&font, o, scale, actual, 8, 8, 8, NULL, 0) == -1);
    allocation_guard = 0;
    rmgui_font_fini(&font);
}

int main(int argc, char **argv)
{
    int faces = 0;
    const unsigned char *first = NULL;
    size_t first_length = 0;
    unsigned char *loaded[16];
    for (int i = 1; i < argc; ++i) {
        size_t length = 0;
        unsigned char *data;
        if (strcmp(argv[i], "--digest") == 0)
            continue;
        CHECK(faces < 16);
        face_name = argv[i];
        data = load(argv[i], &length);
        CHECK(data != NULL);
        check_face(data, length);
        if (first == NULL)
            first = data, first_length = length;
        loaded[faces++] = data;
    }
    size_t length;
    unsigned char *data = fx_truetype(FX_CMAP4, FX_KERN_GPOS, 1, &length);
    face_name = "TrueType fixture";
    check_face(data, length);
    free(data);
    data = fx_opentype(1, &length);
    face_name = "CFF fixture (CID-keyed)";
    check_face(data, length);
    free(data);
    CHECK(first != NULL);
    check_refusals(first, first_length);
    for (int i = 0; i < faces; ++i)
        free(loaded[i]);
    printf("font-glyph: %d faces and 2 fixtures, %ld glyphs: indices, metrics, kerning, "
           "boxes and %ld rasters equal the reader's, in measured scratch without "
           "allocating; %ld short scratches refused, %ld larger and smaller bitmaps "
           "clipped; provider, empty and out-of-range refusals PASS digest=%08x\n",
           faces, glyphs, rasters, refusals, clips, (unsigned)digest);
    return 0;
}
