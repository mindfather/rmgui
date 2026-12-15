/* Exercise the actual decoder with translation-unit-local allocator
 * substitutions. No library fault hooks or vendor changes are required. */
#define main rmgui_png_contract_main
#include "image_png.c"
#undef main

static struct {
    void *pointer;
    size_t size;
} allocations[128];
static size_t allocation_calls, fail_at, live_allocations, live_bytes, peak_bytes;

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
        live_bytes += size;
        if (peak_bytes < live_bytes)
            peak_bytes = live_bytes;
    }
    return pointer;
}

static void fault_free(void *pointer)
{
    if (pointer == NULL)
        return;
    size_t slot = allocation_slot(pointer);
    live_bytes -= allocations[slot].size;
    allocations[slot].pointer = NULL;
    allocations[slot].size = 0;
    --live_allocations;
    free(pointer);
}

#define malloc fault_malloc
#define free fault_free
#define rmgui_image_decode_png rmgui_fault_decode_png
#define rmgui_image_codec_png rmgui_fault_codec_png
int rmgui_fault_decode_png(rmgui_fb_t *out, const uint8_t *bytes, size_t length,
    const rmgui_image_limits_t *limits);
#include "../rmgui/core/image/png.c"
#undef rmgui_image_decode_png
#undef rmgui_image_codec_png
#undef malloc
#undef free

static void release_live_allocations(void)
{
    for (size_t i = 0; i < COUNT(allocations); ++i)
        if (allocations[i].pointer != NULL)
            fault_free(allocations[i].pointer);
}

static void check_allocations(const accepted_t *fixture)
{
    allocation_calls = 0;
    fail_at = 0;
    peak_bytes = 0;
    rmgui_fb_t fb = sentinel();
    int rc = rmgui_fault_decode_png(&fb, fixture->png, fixture->length, NULL);
    size_t calls = allocation_calls;
    size_t logical = (size_t)fixture->width * fixture->height * BPP;
    /* Even seven passes of one-pixel RGBA16 rows, including filter bytes
     * and power-of-two rounding, need less than 128 bytes per pixel. */
    size_t history = logical < 1024 ? logical * 32 : 32768;
    size_t bound = logical + history + (size_t)fixture->width * 16;
    expect(peak_bytes <= bound, fixture->name,
           "decoder allocated more than the output and bounded scratch");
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
            expect(allocations[slot].size == logical,
                   fixture->name, "unexpected retained allocation size");
            fault_free(fb.pixels);
        } else {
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
           (unsigned long)logical);
}

/* A tiny image in a large zlib stream of empty stored blocks. Joining IDAT
 * or guessing an inflated size from the input would exceed the memory bound. */
static size_t long_png(uint8_t *png)
{
    enum { BLOCKS = 10000, FIRST = 25000 };
    static uint8_t compressed[5 * BLOCKS + 16];
    const uint8_t raw[] = {0, 10, 20, 30, 40};
    size_t size = fixture_stored(compressed, raw, sizeof raw);
    memmove(compressed + 2 + 5 * BLOCKS, compressed + 2, size - 2);
    for (size_t i = 0; i < BLOCKS; ++i)
        memcpy(compressed + 2 + i * 5, (const uint8_t[]){0, 0, 0, 255, 255}, 5);
    size += 5 * BLOCKS;
    memcpy(png, png_rgba_1x1, FIXTURE_IDAT);
    size_t at = FIXTURE_IDAT + fixture_chunk(png + FIXTURE_IDAT, "IDAT", compressed, FIRST);
    at += fixture_chunk(png + at, "IDAT", compressed + FIRST, size - FIRST);
    at += fixture_chunk(png + at, "IEND", NULL, 0);
    return at;
}

static void check_preflight(void)
{
    const rmgui_image_limits_t limits = {1, 4};
    rmgui_fb_t fb = sentinel();
    allocation_calls = 0;
    fail_at = 0;
    int rc = rmgui_fault_decode_png(&fb, png_rgba16_2x2, sizeof png_rgba16_2x2, &limits);
    expect(rc == -1 && is_sentinel(&fb) && allocation_calls == 0,
           "dimension limits", "decoder allocated before checking dimensions");
    release_live_allocations();
    fb = sentinel();

    uint8_t png[sizeof png_rgba_1x1];
    memcpy(png, png_rgba_1x1, sizeof png);
    png[sizeof png - 1] ^= 1;
    allocation_calls = 0;
    rc = rmgui_fault_decode_png(&fb, png, sizeof png, NULL);
    expect(rc == -1 && is_sentinel(&fb) && live_allocations == 0,
           "IEND CRC", "invalid input changed output or leaked");
    release_live_allocations();

    uint8_t stream[FIXTURE_ZLIB_SIZE];
    memcpy(stream, png_rgba_1x1 + FIXTURE_ZLIB, sizeof stream);
    stream[sizeof stream - 1] ^= 1;
    png[sizeof png - 1] ^= 1; /* Restore IEND CRC so the decoder reaches zlib. */
    fixture_chunk(png + FIXTURE_IDAT, "IDAT", stream, sizeof stream);
    fb = sentinel();
    rc = rmgui_fault_decode_png(&fb, png, sizeof png, NULL);
    expect(rc == -1 && is_sentinel(&fb) && live_allocations == 0,
           "Adler-32 with valid CRCs", "invalid input changed output or leaked");
    release_live_allocations();
}

int main(void)
{
    for (size_t i = 0; i < COUNT(accepted); ++i)
        check_allocations(&accepted[i]);
    static uint8_t png[50085];
    accepted_t streamed = {"large split IDAT and small output", png,
                           long_png(png), 1, 1, rgba_rgba_1x1};
    check_allocations(&streamed);
    check_preflight();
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
