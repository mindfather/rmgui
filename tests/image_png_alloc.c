/* Exercise the actual decoder with translation-unit-local allocator
 * substitutions. No library fault hooks or vendor changes are required. */
#define main rmgui_png_contract_main
#include "image_png.c"
#undef main

static struct {
    void *pointer;
    size_t size;
} allocations[128];
static size_t allocation_calls, fail_at, live_allocations;

static size_t allocation_slot(void *pointer)
{
    for (size_t i = 0; i < COUNT(allocations); ++i)
        if (allocations[i].pointer == pointer)
            return i;
    fprintf(stderr, "untracked allocation\n");
    exit(2);
}

static void *fault_malloc(size_t size)
{
    if (++allocation_calls == fail_at)
        return NULL;
    void *pointer = malloc(size);
    if (pointer != NULL) {
        size_t slot = allocation_slot(NULL);
        allocations[slot].pointer = pointer;
        allocations[slot].size = size;
        ++live_allocations;
    }
    return pointer;
}

static void *fault_realloc(void *pointer, size_t size)
{
    if (pointer == NULL)
        return fault_malloc(size);
    size_t slot = allocation_slot(pointer);
    if (++allocation_calls == fail_at)
        return NULL;
    void *resized = realloc(pointer, size);
    if (resized != NULL) {
        allocations[slot].pointer = resized;
        allocations[slot].size = size;
    }
    return resized;
}

static void fault_free(void *pointer)
{
    if (pointer == NULL)
        return;
    size_t slot = allocation_slot(pointer);
    allocations[slot].pointer = NULL;
    allocations[slot].size = 0;
    --live_allocations;
    free(pointer);
}

#define malloc fault_malloc
#define realloc fault_realloc
#define free fault_free
#define rmgui_image_decode_png rmgui_fault_decode_png
#define rmgui_image_codec_png rmgui_fault_codec_png
#define rmgui_image_codecs_init rmgui_fault_codecs_init
#define rmgui_image_codecs_add rmgui_fault_codecs_add
#define rmgui_image_decode rmgui_fault_decode
#define rmgui_image_paint rmgui_fault_image_paint
#define rmgui_image_paint_to rmgui_fault_image_paint_to
#define rmgui_image_prepare rmgui_fault_image_prepare
int rmgui_fault_decode_png(rmgui_fb_t *out, const uint8_t *bytes, size_t length,
    const rmgui_image_limits_t *limits);
#ifndef PNG_DECODER_SOURCE
#define PNG_DECODER_SOURCE "../rmgui/core/image.c"
#endif
#include PNG_DECODER_SOURCE
#undef rmgui_image_decode_png
#undef rmgui_image_codec_png
#undef rmgui_image_codecs_init
#undef rmgui_image_codecs_add
#undef rmgui_image_decode
#undef rmgui_image_paint
#undef rmgui_image_paint_to
#undef rmgui_image_prepare
#undef malloc
#undef realloc
#undef free

static void release_live_allocations(void)
{
    for (size_t i = 0; i < COUNT(allocations); ++i)
        if (allocations[i].pointer != NULL)
            fault_free(allocations[i].pointer);
}

static void check_allocations(const accepted_t *fixture, int depth)
{
    allocation_calls = 0;
    fail_at = 0;
    rmgui_fb_t fb = sentinel();
    int rc = rmgui_fault_decode_png(&fb, fixture->png, fixture->length, NULL);
    size_t calls = allocation_calls;
    expect(rc == 0, fixture->name, "allocation baseline refused");
    if (rc == 0) {
        expect(fb.width == fixture->width && fb.height == fixture->height &&
                   memcmp(fb.pixels, fixture->rgba,
                          (size_t)fixture->width * fixture->height * BPP) == 0,
               fixture->name, "allocation baseline has wrong pixels");
        expect(live_allocations == 1, fixture->name,
               "final allocation was not transferred exclusively");
        if (live_allocations == 1) {
            size_t slot = allocation_slot(fb.pixels);
            size_t logical = (size_t)fixture->width * fixture->height * BPP;
            expect(allocations[slot].size == logical * (depth == 16 ? 2u : 1u),
                   fixture->name, "unexpected retained allocation size");
            fault_free(fb.pixels);
        } else {
            rmgui_fb_free(&fb);
            release_live_allocations();
        }
    }
    for (size_t n = 1; n <= calls; ++n) {
        allocation_calls = 0;
        fail_at = n;
        fb = sentinel();
        rc = rmgui_fault_decode_png(&fb, fixture->png, fixture->length, NULL);
        expect(rc == -1 && is_sentinel(&fb), fixture->name,
               "failed allocation accepted or changed populated output");
        if (live_allocations != 0)
            printf("LEAK %s failed allocation %lu: %lu outstanding\n",
                   fixture->name, (unsigned long)n,
                   (unsigned long)live_allocations);
        expect(live_allocations == 0, fixture->name,
               "failed allocation leaked decoder memory");
        release_live_allocations();
    }
    printf("allocation_prefix %s: %lu failed calls checked; retained=%lu bytes\n",
           fixture->name, (unsigned long)calls,
           (unsigned long)((size_t)fixture->width * fixture->height * BPP *
                           (depth == 16 ? 2u : 1u)));
}

/* A one-pixel image with harmless extra inflated bytes forces both IDAT
 * growth and zlib-output growth. Stored deflate has no encoder dependency.
 * CRC and Adler values are zero, as permitted by the decoder contract. */
static size_t growing_png(uint8_t *png)
{
    enum { RAW = 5000, ZLIB = RAW + 11, FIRST = 4096 };
    uint8_t compressed[ZLIB];
    memcpy(png, png_rgba_1x1, 33);
    memset(compressed, 0, sizeof compressed);
    memcpy(compressed, (const uint8_t[]){0x78, 0x01, 0x01,
           RAW & 255, RAW >> 8, (~RAW) & 255, ((~RAW) >> 8) & 255}, 7);
    memcpy(compressed + 8, rgba_rgba_1x1, BPP);
    size_t offset = 33;
    for (size_t start = 0; start < ZLIB; start += FIRST) {
        size_t count = ZLIB - start;
        if (count > FIRST)
            count = FIRST;
        png[offset] = (uint8_t)(count >> 24);
        png[offset + 1] = (uint8_t)(count >> 16);
        png[offset + 2] = (uint8_t)(count >> 8);
        png[offset + 3] = (uint8_t)count;
        memcpy(png + offset + 4, "IDAT", 4);
        memcpy(png + offset + 8, compressed + start, count);
        memset(png + offset + 8 + count, 0, 4);
        offset += count + 12;
    }
    memcpy(png + offset, png_rgba_1x1 + sizeof png_rgba_1x1 - 12, 12);
    return offset + 12;
}

int main(void)
{
    for (size_t i = 0; i < COUNT(accepted); ++i)
        check_allocations(&accepted[i], accepted[i].png[24]);
    uint8_t png[5080];
    accepted_t growth = {"IDAT and inflate reallocations", png,
                        growing_png(png), 1, 1, rgba_rgba_1x1};
    check_allocations(&growth, 8);
    for (size_t i = 0; i < COUNT(refused); ++i) {
        allocation_calls = 0;
        fail_at = 0;
        rmgui_fb_t fb = sentinel();
        int rc = rmgui_fault_decode_png(&fb, refused[i].png, refused[i].length, NULL);
        size_t calls = allocation_calls;
        expect(rc == -1 && is_sentinel(&fb) && live_allocations == 0,
               refused[i].name, "invalid input changed output or leaked");
        release_live_allocations();
        for (size_t n = 1; n <= calls; ++n) {
            allocation_calls = 0;
            fail_at = n;
            fb = sentinel();
            rc = rmgui_fault_decode_png(&fb, refused[i].png, refused[i].length, NULL);
            expect(rc == -1 && is_sentinel(&fb) && live_allocations == 0,
                   refused[i].name, "invalid input allocation failure leaked");
            release_live_allocations();
        }
    }
    if (failures != 0)
        return 1;
    puts("image_png_alloc: every reachable fixture allocation failure preserves output and releases all memory PASS");
    return 0;
}
