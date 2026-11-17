/* Tiny generated TrueType faces; no system fonts or embedded fixtures. */
#include <rmgui/fallback.h>

#include <stdio.h>
#include <string.h>

static int failures;
static uint32_t hash = 2166136261u;
#define CHECK(x) do { if (!(x)) { \
    printf("FAIL fallback:%d: %s\n", __LINE__, #x); ++failures; \
} } while (0)

static rmgui_font_t faces[4];
static unsigned char bytes[4][1024];
static const rmgui_font_t *ordered[3] = {&faces[0], &faces[1], &faces[2]};

static void be16(unsigned char *ttf, size_t at, unsigned value)
{
    ttf[at] = (unsigned char)(value >> 8);
    ttf[at + 1] = (unsigned char)value;
}

static void be32(unsigned char *ttf, size_t at, unsigned value)
{
    be16(ttf, at, value >> 16);
    be16(ttf, at + 2, value);
}

/* Format 12 cmap, simple square outlines and long loca, following the
 * independent font_emoji.c builder. cps is sorted and count is at most four. */
static size_t make_face(unsigned char *ttf, const uint32_t *cps, unsigned count)
{
    static const char tags[7][5] = {
        "head", "hhea", "maxp", "hmtx", "cmap", "loca", "glyf"
    };
    unsigned lengths[7] = {54, 36, 32, (count + 1) * 4,
        28 + count * 12, (count + 2) * 4, (count + 1) * 24};
    size_t offsets[7], end = 12 + 7 * 16;
    memset(ttf, 0, 1024);
    be32(ttf, 0, 0x00010000);
    be16(ttf, 4, 7);
    be16(ttf, 6, 64);
    be16(ttf, 8, 2);
    be16(ttf, 10, 48);
    for (unsigned i = 0; i < 7; ++i) {
        end = (end + 3) & ~(size_t)3;
        offsets[i] = end;
        memcpy(ttf + 12 + i * 16, tags[i], 4);
        be32(ttf, 12 + i * 16 + 8, (unsigned)end);
        be32(ttf, 12 + i * 16 + 12, lengths[i]);
        end += lengths[i];
    }
    CHECK(end <= 1024);
    be32(ttf, offsets[0], 0x00010000);
    be32(ttf, offsets[0] + 12, 0x5f0f3cf5);
    be16(ttf, offsets[0] + 18, 1000);
    be16(ttf, offsets[0] + 40, 320);
    be16(ttf, offsets[0] + 42, 500);
    be16(ttf, offsets[0] + 46, 8);
    be16(ttf, offsets[0] + 48, 2);
    be16(ttf, offsets[0] + 50, 1);
    be32(ttf, offsets[1], 0x00010000);
    be16(ttf, offsets[1] + 4, 800);
    be16(ttf, offsets[1] + 6, (unsigned)-200);
    be16(ttf, offsets[1] + 10, 600);
    be16(ttf, offsets[1] + 14, 280);
    be16(ttf, offsets[1] + 16, 320);
    be16(ttf, offsets[1] + 18, 1);
    be16(ttf, offsets[1] + 34, count + 1);
    be32(ttf, offsets[2], 0x00010000);
    be16(ttf, offsets[2] + 4, count + 1);
    be16(ttf, offsets[2] + 6, 4);
    be16(ttf, offsets[2] + 8, 1);
    be16(ttf, offsets[2] + 14, 1);
    for (unsigned g = 0; g <= count; ++g) {
        be16(ttf, offsets[3] + g * 4, 600);
        be32(ttf, offsets[5] + g * 4, g * 24);
        size_t p = offsets[6] + g * 24;
        be16(ttf, p, 1);
        be16(ttf, p + 6, 320);
        be16(ttf, p + 8, 500);
        be16(ttf, p + 10, 3);
        ttf[p + 14] = 0x31;
        ttf[p + 15] = 0x21;
        ttf[p + 16] = 0x11;
        ttf[p + 17] = 0x21;
        be16(ttf, p + 18, 320);
        be16(ttf, p + 20, (unsigned)-320);
        be16(ttf, p + 22, 500);
    }
    be32(ttf, offsets[5] + (count + 1) * 4, (count + 1) * 24);
    size_t c = offsets[4];
    be16(ttf, c + 2, 1);
    be16(ttf, c + 4, 3);
    be16(ttf, c + 6, 10);
    be32(ttf, c + 8, 12);
    be16(ttf, c + 12, 12);
    be32(ttf, c + 16, 16 + count * 12);
    be32(ttf, c + 24, count);
    for (unsigned i = 0; i < count; ++i) {
        be32(ttf, c + 28 + i * 12, cps[i]);
        be32(ttf, c + 32 + i * 12, cps[i]);
        be32(ttf, c + 36 + i * 12, i + 1);
    }
    return end;
}

static void record(const rmgui_font_t *const *fonts, size_t count,
                   const rmgui_fallback_run_t *runs, size_t run_count)
{
    for (size_t i = 0; i < count; ++i) {
        unsigned id = 0;
        while (id < 4 && fonts[i] != &faces[id]) ++id;
        CHECK(id < 4);
        hash = (hash ^ id) * 16777619u;
    }
    for (size_t i = 0; i < run_count; ++i) {
        hash = (hash ^ (uint32_t)runs[i].start) * 16777619u;
        hash = (hash ^ (uint32_t)runs[i].count) * 16777619u;
    }
}

static void refusal(const rmgui_fallback_request_t *request,
    const uint32_t *cps, size_t count, const size_t *starts, size_t clusters,
    int px, size_t font_capacity, size_t run_capacity)
{
    const rmgui_font_t *fonts[16], *saved_fonts[16];
    rmgui_fallback_run_t runs[16];
    unsigned char saved_runs[sizeof runs];
    size_t run_count = 817;
    for (size_t i = 0; i < 16; ++i) fonts[i] = &faces[3];
    memset(runs, 0xa5, sizeof runs);
    memcpy(saved_fonts, fonts, sizeof fonts);
    memcpy(saved_runs, runs, sizeof runs);
    CHECK(rmgui_fallback_resolve(request, cps, count, starts, clusters, px,
        fonts, font_capacity, runs, run_capacity, &run_count) == -1);
    CHECK(run_count == 817);
    CHECK(memcmp(fonts, saved_fonts, sizeof fonts) == 0);
    CHECK(memcmp(runs, saved_runs, sizeof runs) == 0);
}

static void check_order_clusters(void)
{
    rmgui_fallback_request_t request = {.fonts = ordered, .font_count = 3};
    const uint32_t cps[] = {'A', 0x301, 'B', 0x301, 'A', 'B', 'C', 'A'};
    const size_t starts[] = {0, 2, 4, 5, 6, 7, 8};
    const rmgui_font_t *fonts[8];
    rmgui_fallback_run_t runs[6];
    size_t count = 99;
    CHECK(rmgui_fallback_resolve(&request, cps, 8, starts, 6, 24,
        fonts, 8, runs, 6, &count) == 0);
    CHECK(count == 5);
    CHECK(fonts[0] == &faces[1] && fonts[1] == &faces[1]);
    CHECK(fonts[2] == &faces[2] && fonts[3] == &faces[2]);
    CHECK(fonts[4] == &faces[0] && fonts[5] == &faces[0]);
    CHECK(fonts[6] == &faces[2] && fonts[7] == &faces[0]);
    CHECK(runs[0].start == 0 && runs[0].count == 2 && runs[0].font == fonts[0]);
    CHECK(runs[1].start == 2 && runs[1].count == 2 && runs[1].font == fonts[2]);
    CHECK(runs[2].start == 4 && runs[2].count == 2 && runs[2].font == fonts[4]);
    CHECK(runs[3].start == 6 && runs[3].count == 1 && runs[3].font == fonts[6]);
    CHECK(runs[4].start == 7 && runs[4].count == 1 && runs[4].font == fonts[7]);
    record(fonts, 8, runs, count);
    refusal(&request, cps, 8, starts, 6, 24, 7, 6);
    refusal(&request, cps, 8, starts, 6, 24, 8, 4);
    refusal(&request, cps, 8, starts, 6, 24, 8, 0);
    request.font_count = 2;
    /* B and combining acute have individual coverage, but no shared font. */
    refusal(&request, cps, 8, starts, 6, 24, 8, 6);
    const uint32_t partial[] = {'B', 0x301};
    const size_t one[] = {0, 2};
    refusal(&request, partial, 2, one, 1, 24, 2, 1);
}

static void check_sticky(void)
{
    rmgui_fallback_request_t request = {.fonts = ordered, .font_count = 3};
    const uint32_t cps[] = {'C', 'A', 'B'};
    const size_t starts[] = {0, 1, 2, 3};
    const rmgui_font_t *fonts[3];
    rmgui_fallback_run_t runs[3];
    size_t count = 99;
    CHECK(rmgui_fallback_resolve(&request, cps, 3, starts, 3, 24,
        fonts, 3, runs, 3, &count) == 0);
    CHECK(count == 2 && fonts[0] == &faces[2] && fonts[1] == &faces[0]);
    record(fonts, 3, runs, count);
    request.sticky = 1;
    CHECK(rmgui_fallback_resolve(&request, cps, 3, starts, 3, 24,
        fonts, 3, runs, 1, &count) == 0);
    CHECK(count == 1 && runs[0].count == 3 && fonts[2] == &faces[2]);
    record(fonts, 3, runs, count);
    const uint32_t seeded[] = {'A', 'B', 'A'};
    request.preferred_font = &faces[1];
    request.font_count = 1; /* Preferred font may be outside the ordered list. */
    CHECK(rmgui_fallback_resolve(&request, seeded, 3, starts, 3, 24,
        fonts, 3, runs, 3, &count) == 0);
    CHECK(count == 2 && fonts[0] == &faces[1]);
    CHECK(fonts[1] == &faces[0] && fonts[2] == &faces[0]);
    record(fonts, 3, runs, count);
    request.sticky = 0;
    CHECK(rmgui_fallback_resolve(&request, seeded, 3, starts, 3, 24,
        fonts, 3, runs, 1, &count) == 0);
    CHECK(count == 1 && fonts[0] == &faces[0]);
    record(fonts, 3, runs, count);
}

static const rmgui_font_t *host_resolver(void *user, const uint32_t *cps,
                                        size_t count, int font_px)
{
    if (!count || font_px != 24 || (cps[0] != 'D' && cps[0] != 0x1f600))
        return NULL;
    return user;
}

static const rmgui_fb_t *image(void *user, uint32_t cp, int font_px)
{
    return cp == 0x1f642 && font_px == 24 ? user : NULL;
}

static void check_images_resolver(void)
{
    static unsigned char pixel[4] = {255, 128, 0, 255};
    static rmgui_fb_t fb = {1, 1, pixel};
    rmgui_font_set_images(&faces[0], image, &fb);
    rmgui_fallback_request_t request = {.fonts = ordered, .font_count = 3,
        .resolver = host_resolver, .user = &faces[3]};
    const uint32_t cps[] = {'A', 0x1f642, 'D', 0x1f600};
    const size_t starts[] = {0, 1, 2, 4};
    const rmgui_font_t *fonts[4];
    rmgui_fallback_run_t runs[3];
    size_t count = 99;
    CHECK(rmgui_fallback_resolve(&request, cps, 4, starts, 3, 24,
        fonts, 4, runs, 3, &count) == 0);
    CHECK(count == 2 && runs[0].count == 2 && runs[1].count == 2);
    CHECK(fonts[1] == &faces[0] && fonts[2] == &faces[3] && fonts[3] == &faces[3]);
    record(fonts, 4, runs, count);
    refusal(&request, cps, 4, starts, 3, 23, 4, 3);
    request.resolver = NULL;
    refusal(&request, cps, 4, starts, 3, 24, 4, 3);
    request.resolver = host_resolver;
    request.user = &faces[0]; /* Resolver does not bypass coverage checks. */
    refusal(&request, cps, 4, starts, 3, 24, 4, 3);
    request.user = &faces[3];
    request.fonts = NULL;
    request.font_count = 0;
    const uint32_t resolved[] = {'D', 0x1f600};
    const size_t one[] = {0, 2};
    CHECK(rmgui_fallback_resolve(&request, resolved, 2, one, 1, 24,
        fonts, 4, runs, 1, &count) == 0);
    CHECK(count == 1 && runs[0].font == &faces[3]);
    record(fonts, 2, runs, count);
    const uint32_t incomplete[] = {'D', 'A'};
    refusal(&request, incomplete, 2, one, 1, 24, 4, 3);
    rmgui_font_set_images(&faces[0], NULL, NULL);
}

static void check_arguments(void)
{
    rmgui_fallback_request_t request = {.fonts = ordered, .font_count = 3};
    const uint32_t cp[] = {'A', 0xd800, 0x110000};
    const size_t one[] = {0, 1};
    const size_t bad_start[] = {1, 1}, bad_end[] = {0, 2}, empty[] = {0, 0, 1};
    refusal(NULL, cp, 1, one, 1, 24, 1, 1);
    refusal(&request, NULL, 1, one, 1, 24, 1, 1);
    refusal(&request, cp, 1, NULL, 1, 24, 1, 1);
    refusal(&request, cp, 1, one, 0, 24, 1, 1);
    refusal(&request, cp, 1, one, 1, 0, 1, 1);
    refusal(&request, cp, 1, bad_start, 1, 24, 1, 1);
    refusal(&request, cp, 1, bad_end, 1, 24, 1, 1);
    refusal(&request, cp, 1, empty, 2, 24, 1, 1);
    refusal(&request, cp + 1, 1, one, 1, 24, 1, 1);
    refusal(&request, cp + 2, 1, one, 1, 24, 1, 1);
    refusal(&request, NULL, 0, one, 1, 24, 1, 1);
    size_t count = 99;
    CHECK(rmgui_fallback_resolve(&request, NULL, 0, NULL, 0, 24,
        NULL, 0, NULL, 0, &count) == 0 && count == 0);
    const rmgui_font_t *fonts[1] = {&faces[3]};
    rmgui_fallback_run_t runs[1] = {{17, 19, &faces[3]}};
    CHECK(rmgui_fallback_resolve(&request, cp, 1, one, 1, 24,
        fonts, 1, runs, 1, NULL) == -1);
    CHECK(fonts[0] == &faces[3] && runs[0].start == 17 && runs[0].count == 19);
    count = 99;
    CHECK(rmgui_fallback_resolve(&request, cp, 1, one, 1, 24,
        NULL, 1, runs, 1, &count) == -1);
    CHECK(count == 99 && runs[0].start == 17);
    CHECK(rmgui_fallback_resolve(&request, cp, 1, one, 1, 24,
        fonts, 1, NULL, 1, &count) == -1);
    CHECK(count == 99 && fonts[0] == &faces[3]);
    const rmgui_font_t *null_font[] = {NULL};
    request.fonts = null_font;
    request.font_count = 1;
    refusal(&request, cp, 1, one, 1, 24, 1, 1);
    request.fonts = NULL;
    refusal(&request, cp, 1, one, 1, 24, 1, 1);
}

static void check_caller_capacity(void)
{
    enum { COUNT = 513 };
    uint32_t cps[COUNT];
    size_t starts[COUNT + 1];
    const rmgui_font_t *fonts[COUNT];
    rmgui_fallback_run_t runs[COUNT];
    rmgui_fallback_request_t request = {.fonts = ordered, .font_count = 3};
    for (size_t i = 0; i < COUNT; ++i) {
        cps[i] = i % 2 ? 'C' : 'A';
        starts[i] = i;
    }
    starts[COUNT] = COUNT;
    size_t count = 0;
    CHECK(rmgui_fallback_resolve(&request, cps, COUNT, starts, COUNT, 24,
        fonts, COUNT, runs, COUNT, &count) == 0);
    CHECK(count == COUNT);
    for (size_t i = 0; i < COUNT; ++i) {
        CHECK(fonts[i] == &faces[i % 2 ? 2 : 0]);
        CHECK(runs[i].start == i && runs[i].count == 1 && runs[i].font == fonts[i]);
    }
    record(fonts, COUNT, runs, count);
}

int main(int argc, char **argv)
{
    static const uint32_t repertoire[4][4] = {
        {'A', 'B', 0, 0}, {'A', 0x301, 0, 0},
        {'A', 'B', 'C', 0x301}, {'D', 0x1f600, 0, 0}
    };
    static const unsigned counts[] = {2, 2, 4, 2};
    for (unsigned i = 0; i < 4; ++i) {
        size_t length = make_face(bytes[i], repertoire[i], counts[i]);
        CHECK(rmgui_font_init(&faces[i], bytes[i], length) == 0);
    }
    check_order_clusters();
    check_sticky();
    check_images_resolver();
    check_arguments();
    check_caller_capacity();
    for (unsigned i = 0; i < 4; ++i) rmgui_font_fini(&faces[i]);
    if (failures) return 1;
    if (argc > 1 && strcmp(argv[1], "--digest") == 0)
        printf("fallback %08x\n", (unsigned)hash);
    else puts("fallback: clusters, ordering, sticky, images, resolver, atomic capacity PASS");
    return 0;
}
