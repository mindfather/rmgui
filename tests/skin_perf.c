#define _POSIX_C_SOURCE 200809L
#include "../showcase/rmgui_showcase.h"
#include "../rmgui/core/image_fill_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SAMPLES 21
static size_t expansions, allocations, live_bytes, peak_bytes;
static struct { void *pointer; size_t size; } blocks[8192];
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);
static void track(void *pointer, size_t size)
{
    if (pointer == NULL) return;
    for (size_t i = 0; i < sizeof blocks / sizeof blocks[0]; ++i)
        if (blocks[i].pointer == NULL) {
            blocks[i].pointer = pointer; blocks[i].size = size;
            live_bytes += size;
            if (peak_bytes < live_bytes) peak_bytes = live_bytes;
            return;
        }
    fputs("allocation tracking capacity exceeded\n", stderr);
    exit(1);
}
static int block_index(void *pointer)
{
    if (pointer != NULL)
        for (size_t i = 0; i < sizeof blocks / sizeof blocks[0]; ++i)
            if (blocks[i].pointer == pointer) return (int)i;
    return -1;
}
static void untrack(int index)
{
    if (index >= 0) {
        live_bytes -= blocks[index].size;
        blocks[index].pointer = NULL;
    }
}
void *__wrap_malloc(size_t n)
{
    void *p = __real_malloc(n);
    ++allocations; track(p, n); return p;
}
void *__wrap_calloc(size_t n, size_t s)
{
    void *p = __real_calloc(n, s);
    ++allocations; track(p, n * s); return p;
}
void *__wrap_realloc(void *p, size_t n)
{
    int index = block_index(p);
    void *result = __real_realloc(p, n);
    ++allocations;
    if (result != NULL || n == 0) untrack(index);
    track(result, n);
    return result;
}
void __wrap_free(void *p)
{
    untrack(block_index(p)); __real_free(p);
}
static size_t cache_allocation;
rmgui_skin_cache_t *__real_rmgui_skin_cache_create(size_t);
rmgui_skin_cache_t *__wrap_rmgui_skin_cache_create(size_t capacity)
{
    size_t before = live_bytes;
    rmgui_skin_cache_t *cache = __real_rmgui_skin_cache_create(capacity);
    if (cache != NULL) {
        int index = block_index(cache);
        if (capacity != 16u * 1024u * 1024u || index < 0 ||
            blocks[index].size < capacity ||
            blocks[index].size > capacity + 64u * 1024u ||
            live_bytes - before != blocks[index].size) {
            fputs("FAIL cache exceeds 16 MiB plus 64 KiB fixed metadata\n", stderr);
            exit(1);
        }
        cache_allocation = blocks[index].size;
    }
    return cache;
}
static size_t cache_clears;
void __real_rmgui_skin_cache_clear(rmgui_skin_cache_t *);
void __wrap_rmgui_skin_cache_clear(rmgui_skin_cache_t *cache)
{
    if (cache != NULL) ++cache_clears;
    __real_rmgui_skin_cache_clear(cache);
}
int __real_rmgui__fill_sprite(rmgui_fb_t *, const rmgui_fb_t *, rmgui_rect_t,
    const rmgui_nine_patch_t *, int, rmgui_color_t, const rmgui_color_t *,
    const rmgui_color_t *, int, int);
int __wrap_rmgui__fill_sprite(rmgui_fb_t *fb, const rmgui_fb_t *sheet, rmgui_rect_t src,
    const rmgui_nine_patch_t *patch, int scale, rmgui_color_t tint,
    const rmgui_color_t *low, const rmgui_color_t *middle, int ox, int oy)
{
    ++expansions;
    return __real_rmgui__fill_sprite(fb, sheet, src, patch, scale, tint, low, middle, ox, oy);
}
static double now_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) exit(1);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1000000.0;
}
static void require(int result)
{
    if (result != 0) {
        fprintf(stderr, "%s\n", rmgui_showcase_diagnostic());
        exit(1);
    }
}
static int compare(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}
static void measure(const char *skin, int page, const char *mode)
{
    double samples[SAMPLES];
    rmgui_specimen_t specimen;
    int live = rmgui_showcase_live_specimen();
    int x = 600, y = 400;
    size_t misses = 0, allocs = 0;
    if (live >= 0 && rmgui_showcase_specimen(live, &specimen) == 0) {
        x = specimen.rect.x + specimen.rect.w / 2;
        y = specimen.rect.y + specimen.rect.h / 2;
    }
    for (int i = -3; i < SAMPLES; ++i) {
        double start;
        if (strcmp(mode, "hover") == 0)
            rmgui_showcase_pointer_move((i & 1) ? x : 1, (i & 1) ? y : 1);
        start = now_ms();
        if (i == 0) { misses = expansions; allocs = allocations; }
        require(strcmp(mode, "repaint") == 0 || strcmp(mode, "settings") == 0 ?
            rmgui_showcase_repaint() : rmgui_showcase_frame());
        if (i >= 0) samples[i] = now_ms() - start;
    }
    qsort(samples, SAMPLES, sizeof samples[0], compare);
    printf("frame,%s,%d,%s,%.6f,%.6f,%zu,%zu\n", skin, page, mode,
        samples[SAMPLES / 2], samples[SAMPLES * 95 / 100],
        expansions - misses, allocations - allocs);
}
static void settings_open(void)
{
    for (int i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        int x, y;
        const char *center = strstr(line, " center=");
        if (strstr(line, "hotspot=settings ") != NULL && center != NULL &&
            sscanf(center, " center=%d,%d", &x, &y) == 2) {
            rmgui_showcase_pointer_button(x, y, 1);
            require(rmgui_showcase_frame());
            rmgui_showcase_pointer_button(x, y, 0);
            require(rmgui_showcase_frame());
            return;
        }
    }
    fprintf(stderr, "cannot find Settings hotspot\n");
    exit(1);
}
static void scale_cache_contract(void)
{
    const rmgui_fb_t *fb;
    uint8_t *copy;
    size_t bytes, clears;
    require(rmgui_showcase_select_page(14));
    require(rmgui_showcase_select_skin("lion"));
    fb = rmgui_showcase_framebuffer();
    bytes = (size_t)fb->width * (size_t)fb->height * 4;
    copy = malloc(bytes);
    if (copy == NULL) exit(1);
    memcpy(copy, fb->pixels, bytes);
    clears = cache_clears;
    require(rmgui_showcase_resize(1180, 760, 150));
    if (cache_clears == clears) {
        fputs("FAIL scaled page teardown retained source borrows\n", stderr);
        exit(1);
    }
    clears = cache_clears;
    require(rmgui_showcase_resize(1180, 760, 100));
    if (cache_clears == clears || memcmp(copy, rmgui_showcase_pixels(), bytes) != 0) {
        fputs("FAIL scale round trip retained stale page sprites\n", stderr);
        exit(1);
    }
    free(copy);
    puts("growth: SKINS 100/150/100 scale source lifetime and pixels PASS");
}
static int growth(void)
{
    static const char *const schemes[] = {
        "default", "gruvbox-dark", "solarized-light", "catppuccin-latte"};
    size_t warm_live = 0, warm_peak = 0;
    require(rmgui_showcase_init(1180, 760, 100));
    scale_cache_contract();
    for (int pass = 0; pass < 2; ++pass) {
        peak_bytes = live_bytes;
        for (int i = 0; i < 600; ++i) {
            require(rmgui_showcase_select_page(i / 24 % 24));
            require(rmgui_showcase_select_scheme(schemes[i / 6 % 4]));
            require(rmgui_showcase_select_skin(rmgui_showcase_skin_name(i % 6)));
            (void)rmgui_showcase_advance(1000);
            require(rmgui_showcase_frame());
        }
        printf("growth,pass=%d,live=%zu,peak=%zu,simulated_seconds=600\n",
            pass, live_bytes, peak_bytes);
        if (pass == 0) { warm_live = live_bytes; warm_peak = peak_bytes; }
        else if (live_bytes != warm_live || peak_bytes > warm_peak) {
            fputs("FAIL memory grew after complete warm-up cycle\n", stderr);
            return 1;
        }
    }
    rmgui_showcase_shutdown();
    if (live_bytes != 0) {
        fprintf(stderr, "FAIL %zu tracked bytes remain after shutdown\n", live_bytes);
        return 1;
    }
    puts("growth: bounded 16 MiB arena plus metadata; 1200 switches, all palettes/pages/skins PASS");
    printf("growth: cache allocation=%zu bytes (16 MiB arena plus fixed metadata)\n",
        cache_allocation);
    return 0;
}
int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--growth") == 0) return growth();
    if (argc != 1) return 2;
    puts("kind,skin,page,mode,median_ms,p95_ms,expansions,allocations");
    for (int skin = 0; skin < rmgui_showcase_skin_count(); ++skin) {
        const char *name = rmgui_showcase_skin_name(skin);
        double start;
        require(rmgui_showcase_init(1180, 760, 100));
        start = now_ms();
        require(rmgui_showcase_select_skin(name));
        printf("switch,%s,-1,first,%.6f,0\n", name, now_ms() - start);
        for (int page = 0; page < RMGUI_SHOWCASE_PAGE_COUNT; ++page) {
            require(rmgui_showcase_select_page(page));
            measure(name, page, "repaint");
            measure(name, page, "idle");
            measure(name, page, "hover");
        }
        require(rmgui_showcase_select_page(0));
        settings_open();
        measure(name, 0, "settings");
        rmgui_showcase_shutdown();
    }
    return 0;
}
