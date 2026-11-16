#define _POSIX_C_SOURCE 200809L
#include "../showcase/rmgui_showcase.h"
#include "../showcase/rmgui_showcase_desktop_shell.h"
#include "../rmgui/core/image_fill_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SAMPLES 21
static int frame_width = 1180, frame_height = 760, frame_scale = 100;
static int assert_steady;
static int selected_page = -1;
static int profile_only;
static const char *selected_skin;
static size_t expansions, allocations, live_bytes, peak_bytes;
static double now_ms(void);
static double arrange_ms, measure_ms, paint_ms, build_ms, clear_ms;
static double copy_ms;
static double blur_ms, composite_ms;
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
        if (capacity < 16u * 1024u * 1024u || capacity > 96u * 1024u * 1024u || index < 0 ||
            blocks[index].size < capacity ||
            blocks[index].size > capacity + 64u * 1024u ||
            live_bytes - before != blocks[index].size) {
            fputs("FAIL cache exceeds 16..96 MiB plus 64 KiB fixed metadata\n", stderr);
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
    double start = profile_only ? now_ms() : 0;
    __real_rmgui_skin_cache_clear(cache);
    if (profile_only) clear_ms += now_ms() - start;
}
int __real_rmgui__fill_sprite(rmgui_fb_t *, const rmgui_fb_t *, rmgui_rect_t,
    unsigned, int, rmgui_color_t, const rmgui_color_t *,
    const rmgui_color_t *, int, int);
int __wrap_rmgui__fill_sprite(rmgui_fb_t *fb, const rmgui_fb_t *sheet, rmgui_rect_t src,
    unsigned tile_axes, int scale, rmgui_color_t tint,
    const rmgui_color_t *low, const rmgui_color_t *middle, int ox, int oy)
{
    ++expansions;
    return __real_rmgui__fill_sprite(fb, sheet, src, tile_axes, scale, tint, low, middle, ox, oy);
}
static size_t layer_creations;
int __real_rmgui_layer_alloc(rmgui_layer_t *, int, int, int);
int __wrap_rmgui_layer_alloc(rmgui_layer_t *layer, int w, int h, int max_blur_px)
{
    ++layer_creations;
    return __real_rmgui_layer_alloc(layer, w, h, max_blur_px);
}
static double now_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) exit(1);
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1000000.0;
}
int __real_rmgui_layout_arrange(rmgui_layout_t *, size_t, rmgui_rect_t);
int __wrap_rmgui_layout_arrange(rmgui_layout_t *kernel, size_t root, rmgui_rect_t box)
{
    double start = profile_only ? now_ms() : 0;
    int result = __real_rmgui_layout_arrange(kernel, root, box);
    if (profile_only) arrange_ms += now_ms() - start;
    return result;
}
int __real_rmgui_font_measure_layout(const void *, const char *, int, int, int *, int *);
int __wrap_rmgui_font_measure_layout(const void *font, const char *text, int px,
    int width, int *w, int *h)
{
    double start = profile_only ? now_ms() : 0;
    int result = __real_rmgui_font_measure_layout(font, text, px, width, w, h);
    if (profile_only) measure_ms += now_ms() - start;
    return result;
}
void __real_paint_frame(const rmgui_style_snapshot_t *);
void __wrap_paint_frame(const rmgui_style_snapshot_t *style)
{
    double start = profile_only ? now_ms() : 0;
    __real_paint_frame(style);
    if (profile_only) paint_ms += now_ms() - start;
}
int __real_build_page(void);
int __wrap_build_page(void)
{
    double start = profile_only ? now_ms() : 0;
    int result = __real_build_page();
    if (profile_only) build_ms += now_ms() - start;
    return result;
}
void __real_rmgui_fb_blit_filtered(rmgui_fb_t *, const rmgui_fb_t *,
    rmgui_rect_t, rmgui_rect_t, rmgui_rect_t);
void __wrap_rmgui_fb_blit_filtered(rmgui_fb_t *dst, const rmgui_fb_t *src,
    rmgui_rect_t source, rmgui_rect_t rect, rmgui_rect_t clip)
{
    double start = profile_only ? now_ms() : 0;
    __real_rmgui_fb_blit_filtered(dst, src, source, rect, clip);
    if (profile_only && source.w == rect.w && source.h == rect.h)
        copy_ms += now_ms() - start;
}
void __real_paint_whole(const rmgui_style_snapshot_t *);
void __wrap_paint_whole(const rmgui_style_snapshot_t *style)
{
    double start = profile_only ? now_ms() : 0;
    __real_paint_whole(style);
    if (profile_only) paint_ms += now_ms() - start;
}
int __real_rmgui__blur_cpu(rmgui_fb_t *, const rmgui_fb_t *,
    const rmgui_blur_desc_t *, void *, size_t);
int __wrap_rmgui__blur_cpu(rmgui_fb_t *dst, const rmgui_fb_t *src,
    const rmgui_blur_desc_t *desc, void *scratch, size_t capacity)
{
    double start = profile_only ? now_ms() : 0;
    int result = __real_rmgui__blur_cpu(dst, src, desc, scratch, capacity);
    if (profile_only) blur_ms += now_ms() - start;
    return result;
}
void __real_rmgui__fb_composite(rmgui_fb_t *, const rmgui_fb_t *,
    rmgui_rect_t, rmgui_rect_t, rmgui_rect_t, rmgui_rect_t, int,
    const rmgui_mask_t *, rmgui_rect_t, int, rmgui_color_t);
void __wrap_rmgui__fb_composite(rmgui_fb_t *dst, const rmgui_fb_t *src,
    rmgui_rect_t source, rmgui_rect_t rect, rmgui_rect_t clip,
    rmgui_rect_t mask, int radius, const rmgui_mask_t *shape,
    rmgui_rect_t shape_rect, int nearest, rmgui_color_t tint)
{
    double start = profile_only ? now_ms() : 0;
    __real_rmgui__fb_composite(dst, src, source, rect, clip, mask, radius,
        shape, shape_rect, nearest, tint);
    if (profile_only) composite_ms += now_ms() - start;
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
    double phases[6][SAMPLES];
    rmgui_specimen_t specimen;
    int live = rmgui_showcase_live_specimen();
    uint64_t damage_pixels = 0, full_frames = 0;
    (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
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
        arrange_ms = measure_ms = paint_ms = build_ms = clear_ms = 0;
        copy_ms = 0;
        if (i == 0) { misses = expansions; allocs = allocations; }
        if (strcmp(mode, "scroll") == 0)
            rmgui_showcase_wheel(x, y, 0, (i & 1) ? 1 : -1);
        if (strcmp(mode, "animation") == 0)
            (void)rmgui_showcase_advance(16);
        if (strcmp(mode, "resize") == 0) {
            int step = (i + 3) % 24 + 1;
            require(rmgui_showcase_resize(frame_width - step * frame_scale / 100,
                frame_height - step * frame_scale / 100, frame_scale));
        } else require(strcmp(mode, "repaint") == 0 || strcmp(mode, "settings") == 0 ?
            rmgui_showcase_repaint() : rmgui_showcase_frame());
        if (i >= 0) {
            samples[i] = now_ms() - start;
            phases[0][i] = build_ms;
            phases[1][i] = arrange_ms;
            phases[2][i] = measure_ms;
            phases[3][i] = paint_ms;
            phases[4][i] = clear_ms;
            phases[5][i] = copy_ms;
        }
        {
            int w = 0, h = 0;
            (void)rmgui_showcase_damage(NULL, NULL, &w, &h);
            if (i >= 0) {
                damage_pixels += (uint64_t)w * (uint64_t)h;
                full_frames += w == frame_width && h == frame_height;
            }
        }
    }
    qsort(samples, SAMPLES, sizeof samples[0], compare);
    printf("%d,%d,%d,frame,%s,%d,%s,%.6f,%.6f,%zu,%zu,%llu,%llu\n",
        frame_width, frame_height, frame_scale, skin, page, mode,
        samples[SAMPLES / 2], samples[SAMPLES * 95 / 100],
        expansions - misses, allocations - allocs,
        (unsigned long long)(damage_pixels / SAMPLES),
        (unsigned long long)full_frames);
    if (profile_only) {
        for (size_t phase = 0; phase < 6; ++phase)
            qsort(phases[phase], SAMPLES, sizeof phases[phase][0], compare);
        fprintf(stderr, "phase,%d,%s,%d,%s,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%zu,%zu\n",
            frame_scale, skin, page, mode, phases[0][SAMPLES / 2],
            phases[1][SAMPLES / 2], phases[2][SAMPLES / 2],
            phases[3][SAMPLES / 2], phases[4][SAMPLES / 2],
            phases[5][SAMPLES / 2], live_bytes, peak_bytes);
    }
    if (strcmp(mode, "resize") == 0)
        require(rmgui_showcase_resize(frame_width, frame_height, frame_scale));
    if (assert_steady && strcmp(mode, "repaint") == 0 &&
        (expansions != misses || allocations != allocs)) {
        fputs("FAIL steady large-sheet repaint regenerated or allocated sprites\n", stderr);
        exit(1);
    }
    if (assert_steady && strcmp(mode, "idle") == 0 && damage_pixels != 0) {
        fputs("FAIL unchanged idle frame damaged the retained sheet\n", stderr);
        exit(1);
    }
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
    int skin_count = rmgui_showcase_skin_count();
    int switches = 24 * 4 * skin_count;
    require(rmgui_showcase_init(1180, 760, 100));
    scale_cache_contract();
    for (int pass = -1; pass < 2; ++pass) {
        peak_bytes = live_bytes;
        for (int i = 0; i < switches; ++i) {
            require(rmgui_showcase_select_page(i / (4 * skin_count)));
            require(rmgui_showcase_select_skin(rmgui_showcase_skin_name(i % skin_count)));
            require(rmgui_showcase_select_scheme(schemes[i / skin_count % 4]));
            (void)rmgui_showcase_advance(1000);
            require(rmgui_showcase_frame());
        }
        printf("growth,phase=%s,pass=%d,live=%zu,peak=%zu,simulated_seconds=%d\n",
            pass < 0 ? "warmup" : "measured", pass, live_bytes, peak_bytes, switches);
        if (pass == 0) { warm_live = live_bytes; warm_peak = peak_bytes; }
        else if (pass > 0 && (live_bytes != warm_live || peak_bytes > warm_peak)) {
            fputs("FAIL memory grew between complete warmed cycles\n", stderr);
            return 1;
        }
    }
    rmgui_showcase_shutdown();
    if (live_bytes != 0) {
        fprintf(stderr, "FAIL %zu tracked bytes remain after shutdown\n", live_bytes);
        return 1;
    }
    printf("growth: bounded 16..96 MiB arena plus metadata; %d switches, one warm-up and two measured cycles, all palettes/pages/%d skins PASS\n",
        3 * switches, skin_count);
    printf("growth: cache allocation=%zu bytes (source-sized arena plus fixed metadata)\n",
        cache_allocation);
    return 0;
}

enum { TASKBAR_WARMUP = 5, TASKBAR_DT_MS = 16 };
static void taskbar_expect(int condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "FAIL taskbar: %s\n", message);
        exit(1);
    }
}
static const char *taskbar_hotspot(const char *kind)
{
    size_t length = strlen(kind);
    for (int i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        if (strncmp(line, "hotspot=", 8) == 0 &&
            strncmp(line + 8, kind, length) == 0 && line[8 + length] == ' ')
            return line;
    }
    fprintf(stderr, "FAIL taskbar: missing hotspot %s\n", kind);
    exit(1);
}
static void taskbar_center(const char *kind, int *x, int *y)
{
    const char *center = strstr(taskbar_hotspot(kind), " center=");
    taskbar_expect(center != NULL && sscanf(center, " center=%d,%d", x, y) == 2,
                   "invalid hotspot center");
}
static rmgui_rect_t taskbar_window(void)
{
    rmgui_rect_t rect = {0, 0, 0, 0};
    for (int i = 1; i < rmgui_showcase_desktop_count(); ++i) {
        const char *line = rmgui_showcase_desktop_line(i);
        if (strncmp(line, "window=volume ", 14) != 0 &&
            strncmp(line, "window=notes ", 13) != 0) continue;
        const char *frame = strstr(line, " frame=");
        taskbar_expect(frame != NULL &&
            sscanf(frame, " frame=%d,%d,%d,%d", &rect.x, &rect.y, &rect.w, &rect.h) == 4,
            "missing dragged window geometry");
        return rect;
    }
    taskbar_expect(0, "missing dragged window");
    return rect;
}
static unsigned long long client_renders(void)
{
    const char *count = strstr(rmgui_showcase_desktop_line(1), " client_renders=");
    unsigned long long renders = 0;
    taskbar_expect(count != NULL && sscanf(count, " client_renders=%llu", &renders) == 1,
        "missing retained client render count");
    return renders;
}
static unsigned long long taskbar_elapsed(void)
{
    const char *line = taskbar_hotspot("taskbar-state");
    const char *elapsed = strstr(line, " elapsed=");
    unsigned long long ms = 0;
    taskbar_expect(strstr(line, " active=globe ") != NULL &&
        elapsed != NULL && sscanf(elapsed, " elapsed=%llu", &ms) == 1,
        "start globe clip is not active");
    return ms;
}
static void taskbar_measure(const char *skin, int page, const char *mode)
{
    double samples[SAMPLES];
    rmgui_rect_t previous = {0, 0, 0, 0}, bounds = {0, 0, 0, 0};
    uint64_t damage_pixels = 0;
    int full_frames = 0, no_damage = 0, x = 0, y = 0, other_x = 0, other_y = 0;
    int drag = strcmp(mode, "drag") == 0, globe = strcmp(mode, "hover-start") == 0;
    int elsewhere = strcmp(mode, "hover-elsewhere") == 0;
    int tiger = strcmp(skin, "lion") == 0, vista = strcmp(skin, "experience") == 0;
    int period = tiger || vista;
    size_t misses = 0, allocs = 0, clears = 0;
    unsigned long long elapsed = 0;
    int step = 8 * frame_scale / 100;

    cache_allocation = 0;
    require(rmgui_showcase_init(frame_width, frame_height, frame_scale));
    require(rmgui_showcase_select_skin(skin));
    require(rmgui_showcase_select_page(page));
    rmgui_showcase_pointer_leave();
    {
        int settled = 0;
        for (int frame = 0; frame < 128 && !settled; ++frame) {
            unsigned wake = rmgui_showcase_advance(TASKBAR_DT_MS);
            require(rmgui_showcase_frame());
            settled = wake == 0 &&
                rmgui_showcase_damage(NULL, NULL, NULL, NULL) == 0;
        }
        taskbar_expect(settled, "previous desktop motion did not settle");
    }
    if (globe) taskbar_center(tiger ? "shell-hit-10" :
        vista ? "shell-hit-1" : "taskbar-start", &x, &y);
    if (elsewhere) {
        taskbar_center(tiger ? "shell-hit-14" :
            vista ? "shell-hit-30" : "taskbar-volume", &x, &y);
        taskbar_center("desk-title-volume", &other_x, &other_y);
    }
    if (drag) taskbar_center("desk-title-volume", &x, &y);
    if (globe || elsewhere || drag) rmgui_showcase_pointer_move(x, y);
    (void)rmgui_showcase_advance(TASKBAR_DT_MS);
    require(rmgui_showcase_frame());
    if (drag) {
        rmgui_showcase_pointer_button(x, y, 1);
        (void)rmgui_showcase_advance(TASKBAR_DT_MS);
        require(rmgui_showcase_frame());
        previous = taskbar_window();
    }
    if (globe && !period) elapsed = taskbar_elapsed();
    (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
    for (int i = -TASKBAR_WARMUP; i < SAMPLES; ++i) {
        rmgui_rect_t dirty = {0, 0, 0, 0};
        unsigned wake;
        int phase = (i + TASKBAR_WARMUP) & 1;
        int offset = phase ? 0 : step;
        double start;
        if (i == 0) {
            misses = expansions; allocs = allocations; clears = cache_clears;
            peak_bytes = live_bytes;
        }
        start = now_ms();
        if (elsewhere)
            rmgui_showcase_pointer_move(phase ? x : other_x, phase ? y : other_y);
        if (drag) rmgui_showcase_pointer_move(x + offset, y + offset / 2);
        wake = rmgui_showcase_advance(TASKBAR_DT_MS);
        require(rmgui_showcase_frame());
        if (i >= 0) samples[i] = now_ms() - start;
        if (globe && !period) {
            unsigned long long next = taskbar_elapsed();
            taskbar_expect(wake == 1 && next == elapsed + TASKBAR_DT_MS,
                           "start clip did not advance by one frame");
            elapsed = next;
        }
        if ((!globe && !drag) || period)
            taskbar_expect(strstr(taskbar_hotspot("taskbar-state"),
                !period && elsewhere && phase ? " active=volume " : " active=none ") != NULL,
                "hover target violated shell mesh animation policy");
        if (drag) {
            rmgui_rect_t next = taskbar_window();
            taskbar_expect(strstr(rmgui_showcase_desktop_line(0), " drag=volume:") != NULL &&
                (next.x != previous.x || next.y != previous.y),
                "held title drag did not move the actual window");
            previous = next;
        }
        if (rmgui_showcase_damage(&dirty.x, &dirty.y, &dirty.w, &dirty.h) && i >= 0) {
            int right = dirty.x + dirty.w, bottom = dirty.y + dirty.h;
            damage_pixels += (uint64_t)dirty.w * (uint64_t)dirty.h;
            full_frames += dirty.w == frame_width && dirty.h == frame_height;
            if (bounds.w == 0) bounds = dirty;
            else {
                if (right < bounds.x + bounds.w) right = bounds.x + bounds.w;
                if (bottom < bounds.y + bounds.h) bottom = bounds.y + bounds.h;
                if (dirty.x < bounds.x) bounds.x = dirty.x;
                if (dirty.y < bounds.y) bounds.y = dirty.y;
                bounds.w = right - bounds.x; bounds.h = bottom - bounds.y;
            }
        } else if (i >= 0) ++no_damage;
    }
    qsort(samples, SAMPLES, sizeof samples[0], compare);
    printf("%d,%d,%d,frame,%s,%d,%s,%.6f,%.6f,%d,%d,%d,"
           "%zu,%zu,%zu,%zu,%zu,%zu,%llu,%d,%d,%d,%d,%d,%d\n",
        frame_width, frame_height, frame_scale, skin, page, mode,
        samples[SAMPLES / 2], samples[SAMPLES * 95 / 100],
        SAMPLES, TASKBAR_WARMUP, TASKBAR_DT_MS,
        expansions - misses, allocations - allocs, cache_clears - clears,
        cache_allocation, live_bytes, peak_bytes,
        (unsigned long long)(damage_pixels / SAMPLES), full_frames, no_damage,
        bounds.x, bounds.y, bounds.w, bounds.h);
    taskbar_expect(expansions == misses && allocations == allocs && cache_clears == clears,
        "warmed taskbar interaction expanded sprites, allocated or rebound art");
    if (strcmp(mode, "idle") == 0)
        taskbar_expect(damage_pixels == 0, "settled shell damaged pixels");
    if (drag) {
        rmgui_showcase_pointer_button(x, y, 0);
        (void)rmgui_showcase_advance(TASKBAR_DT_MS);
        require(rmgui_showcase_frame());
    }
    rmgui_showcase_shutdown();
}
static int interactions(void)
{
    static const int sizes[][3] = {{1920, 1080, 100}, {3840, 2160, 200}};
    static const char *const skins[] = {"none", "lion", "experience"};
    static const char *const modes[] = {"move", "window-resize", "sheet-resize"};
    puts("width,height,scale,skin,page,mode,median_ms,p95_ms,damage_pixels,no_damage,expansions,allocations,layers,client_renders");
    for (size_t size = 0; size < sizeof sizes / sizeof sizes[0]; ++size)
        for (size_t skin = 0; skin < sizeof skins / sizeof skins[0]; ++skin)
            for (int page = 0; page < rmgui_showcase_page_count(); ++page) {
                const char *label = rmgui_showcase_page_label(page);
                if (strcmp(label, "Desktop Environment") != 0 && strcmp(label, "WINDOW") != 0) continue;
                for (size_t mode = 0; mode < sizeof modes / sizeof modes[0]; ++mode) {
                    double samples[SAMPLES];
                    double phases[5][SAMPLES];
                    uint64_t pixels = 0;
                    unsigned long long renders = 0;
                    size_t allocs = 0, misses = 0, layers = 0;
                    int x, y, no_damage = 0;
                    int w = sizes[size][0], h = sizes[size][1], scale = sizes[size][2];
                    size_t capacity = (size_t)(w + SAMPLES * scale / 50) *
                        (size_t)(h + SAMPLES * scale / 100) * 4;
                    unsigned char *oracle = getenv("SKIN_PERF_ASSERT_PIXELS") != NULL ?
                        malloc(capacity) : NULL;
                    taskbar_expect(getenv("SKIN_PERF_ASSERT_PIXELS") == NULL || oracle != NULL,
                        "interaction pixel oracle allocation failed");
                    require(rmgui_showcase_init(w, h, scale));
                    require(rmgui_showcase_select_skin(skins[skin]));
                    require(rmgui_showcase_select_page(page));
                    rmgui_showcase_pointer_leave();
                    (void)rmgui_showcase_advance(2000);
                    require(rmgui_showcase_frame());
                    taskbar_center(strcmp(label, "WINDOW") == 0 ?
                        "desk-title-notes" : "desk-title-volume", &x, &y);
                    rmgui_showcase_pointer_button(x, y, 1);
                    rmgui_showcase_pointer_button(x, y, 0);
                    require(rmgui_showcase_frame());
                    if (mode == 1) {
                        rmgui_rect_t window = taskbar_window();
                        x = window.x + window.w - 1;
                        y = window.y + window.h - 1;
                    }
                    if (mode != 2) {
                        rmgui_showcase_pointer_move(x, y);
                        rmgui_showcase_pointer_button(x, y, 1);
                        require(rmgui_showcase_frame());
                    }
                    for (int i = -SAMPLES; i < SAMPLES; ++i) {
                        int step = (i + SAMPLES) % SAMPLES * scale / 50;
                        int dw = 0, dh = 0;
                        double start;
                        rmgui_rect_t before = taskbar_window();
                        (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
                        if (i == 0) {
                            allocs = allocations; misses = expansions; layers = layer_creations;
                            renders = client_renders();
                        }
                        blur_ms = composite_ms = copy_ms = arrange_ms = measure_ms = 0;
                        start = now_ms();
                        if (mode == 2)
                            require(rmgui_showcase_resize(w + step, h + step / 2, scale));
                        else {
                            rmgui_showcase_pointer_move(x + step, y + step / 2);
                            (void)rmgui_showcase_advance(16);
                            require(rmgui_showcase_frame());
                        }
                        if (i >= 0) {
                            samples[i] = now_ms() - start;
                            phases[0][i] = blur_ms;
                            phases[1][i] = composite_ms;
                            phases[2][i] = copy_ms;
                            phases[3][i] = arrange_ms;
                            phases[4][i] = measure_ms;
                        }
                        if (mode != 2) {
                            rmgui_rect_t after = taskbar_window();
                            taskbar_expect(i == -SAMPLES || (mode == 0 ?
                                (after.x != before.x || after.y != before.y) :
                                (after.w != before.w || after.h != before.h)),
                                "interaction did not change actual window geometry");
                        }
                        if (i >= 0) {
                            if (!rmgui_showcase_damage(NULL, NULL, &dw, &dh)) ++no_damage;
                            pixels += (uint64_t)dw * (uint64_t)dh;
                        }
                        if (oracle != NULL) {
                            const rmgui_fb_t *fb = rmgui_showcase_framebuffer();
                            size_t bytes = (size_t)fb->width * (size_t)fb->height * 4;
                            taskbar_expect(bytes <= capacity, "interaction oracle capacity");
                            memcpy(oracle, fb->pixels, bytes);
                            require(rmgui_showcase_repaint());
                            taskbar_expect(memcmp(oracle, fb->pixels, bytes) == 0,
                                "interaction pixels differ from full repaint");
                        }
                    }
                    qsort(samples, SAMPLES, sizeof samples[0], compare);
                    printf("%d,%d,%d,%s,%d,%s,%.6f,%.6f,%llu,%d,%zu,%zu,%zu,%llu\n",
                        w, h, scale, skins[skin], page, modes[mode],
                        samples[SAMPLES / 2], samples[SAMPLES * 95 / 100],
                        (unsigned long long)(pixels / SAMPLES), no_damage,
                        expansions - misses, allocations - allocs, layer_creations - layers,
                        client_renders() - renders);
                    if (profile_only) {
                        for (size_t phase = 0; phase < 5; ++phase)
                            qsort(phases[phase], SAMPLES, sizeof phases[phase][0], compare);
                        fprintf(stderr, "interaction-phase,%d,%s,%d,%s,%.6f,%.6f,%.6f,%.6f,%.6f\n",
                            scale, skins[skin], page, modes[mode], phases[0][SAMPLES / 2],
                            phases[1][SAMPLES / 2], phases[2][SAMPLES / 2],
                            phases[3][SAMPLES / 2], phases[4][SAMPLES / 2]);
                    }
                    taskbar_expect(mode != 0 || client_renders() == renders,
                        "drag re-rendered the retained client");
                    if (getenv("SKIN_PERF_ASSERT_STEADY") != NULL)
                        taskbar_expect(allocations == allocs && layer_creations == layers,
                            "steady interaction allocated or recreated layers");
                    if (getenv("SKIN_PERF_ASSERT_BUDGET") != NULL)
                        taskbar_expect(samples[SAMPLES * 95 / 100] <= (scale == 100 ? 8.0 : 25.0),
                            "interaction exceeded native p95 frame budget");
                    free(oracle);
                    rmgui_showcase_shutdown();
                }
            }
    return 0;
}
static int taskbar(void)
{
    static const int sizes[][3] = {{1920, 1080, 100}, {3840, 2160, 200}};
    static const char *const skins[] = {"none", "lion", "experience"};
    static const char *const modes[] = {"idle", "hover-start", "hover-elsewhere", "drag"};
    int page = -1;
    for (int i = 0; i < rmgui_showcase_page_count(); ++i)
        if (strcmp(rmgui_showcase_page_label(i), "Desktop Environment") == 0) page = i;
    taskbar_expect(page >= 0, "page missing");
    puts("width,height,scale,kind,skin,page,mode,median_ms,p95_ms,samples,warmup,dt_ms,"
         "expansions,allocations,cache_clears,cache_bytes,live_bytes,peak_bytes,"
         "damage_pixels,full_frames,no_damage_frames,"
         "damage_union_x,damage_union_y,damage_union_w,damage_union_h");
    for (size_t size = 0; size < sizeof sizes / sizeof sizes[0]; ++size) {
        frame_width = sizes[size][0]; frame_height = sizes[size][1];
        frame_scale = sizes[size][2];
        for (size_t skin = 0; skin < sizeof skins / sizeof skins[0]; ++skin)
            for (size_t mode = 0; mode < sizeof modes / sizeof modes[0]; ++mode)
                taskbar_measure(skins[skin], page, modes[mode]);
    }
    return 0;
}
static uint8_t *damage_copy;
static const char *damage_skin;
static int damage_scale, damage_step;
static int differential_damaged;

static void differential_frame(const char *operation)
{
    const rmgui_fb_t *fb;
    size_t bytes;
    require(rmgui_showcase_frame());
    fb = rmgui_showcase_framebuffer();
    differential_damaged = rmgui_showcase_damage(NULL, NULL, NULL, NULL);
    bytes = (size_t)fb->width * (size_t)fb->height * 4u;
    memcpy(damage_copy, fb->pixels, bytes);
    require(rmgui_showcase_repaint());
    if (memcmp(damage_copy, fb->pixels, bytes) != 0) {
        size_t at = 0;
        while (at < bytes && damage_copy[at] == fb->pixels[at]) ++at;
        fprintf(stderr, "FAIL differential skin=%s scale=%d step=%d operation=%s pixel=%zu,%zu channel=%zu partial=%u full=%u\n",
            damage_skin, damage_scale, damage_step, operation,
            at / 4u % (size_t)fb->width, at / 4u / (size_t)fb->width,
            at % 4u, damage_copy[at], fb->pixels[at]);
        for (int i = 0; i < rmgui_showcase_desktop_count(); ++i)
            fprintf(stderr, "%s\n", rmgui_showcase_desktop_line(i));
        exit(1);
    }
    ++damage_step;
    (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
}

static void differential_click(const char *name)
{
    int x, y;
    taskbar_center(name, &x, &y);
    rmgui_showcase_pointer_move(x, y);
    differential_frame("control hover");
    rmgui_showcase_pointer_button(x, y, 1);
    differential_frame("control press");
    rmgui_showcase_pointer_button(x, y, 0);
    differential_frame("content change");
}

static int differential(void)
{
    static const char *const skins[] = {"none", "lion", "experience"};
    for (int scale = 100; scale <= 200; scale += 100)
        for (size_t skin = 0; skin < sizeof skins / sizeof skins[0]; ++skin) {
            int x, y;
            rmgui_rect_t window;
            damage_skin = skins[skin];
            damage_scale = scale;
            damage_step = 0;
            require(rmgui_showcase_init(1180 * scale / 100, 760 * scale / 100, scale));
            require(rmgui_showcase_select_skin(skins[skin]));
            if (skin != 0)
                require(rmgui_showcase_select_scheme(skin == 1 ? "aqua" : "aero"));
            require(rmgui_showcase_select_page(23));
            damage_copy = malloc((size_t)2400 * 1560u * 4u);
            if (damage_copy == NULL) exit(1);
            differential_frame("initial");
            rmgui_showcase_pointer_leave();
            (void)rmgui_showcase_advance(2000);
            differential_frame("settle");
            for (int page = 6; page <= 23; page += 17) {
                require(rmgui_showcase_select_page(page));
                differential_frame("resize page");
                for (int resize = 0; resize < 18; ++resize) {
                    int step = resize < 9 ? resize : 17 - resize;
                    int width = (1180 - 7 * step) * scale / 100;
                    int height = (760 - 3 * (step % 5)) * scale / 100;
                    require(rmgui_showcase_resize(width, height, scale));
                    differential_frame(resize < 9 ? "sheet shrink sequence" : "sheet grow sequence");
                }
            }
            for (int i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
                const char *line = rmgui_showcase_hotspot_line(i);
                const char *center = strstr(line, " center=");
                char operation[80];
                if (strncmp(line, "hotspot=shell-hit-", 18) != 0 &&
                    strncmp(line, "hotspot=taskbar-", 16) != 0) continue;
                if (center == NULL || sscanf(center, " center=%d,%d", &x, &y) != 2) continue;
                (void)sscanf(line, "%79s", operation);
                rmgui_showcase_pointer_move(x, y);
                differential_frame(operation);
                rmgui_showcase_pointer_move(x, y);
                differential_frame("unchanged hover");
                if (strncmp(operation, "hotspot=shell-hit-", 18) == 0 ||
                    strcmp(operation, "hotspot=taskbar-volume") == 0)
                    taskbar_expect(!differential_damaged, "unchanged hover damaged pixels");
            }
            taskbar_center("desk-title-volume", &x, &y);
            rmgui_showcase_pointer_move(x, y);
            differential_frame("title hover");
            rmgui_showcase_pointer_button(x, y, 1);
            differential_frame("title press");
            for (int move = 1; move <= 3; ++move) {
                rmgui_showcase_pointer_move(x + move * scale / 10, y + move * scale / 20);
                (void)rmgui_showcase_advance(16);
                differential_frame("window drag");
            }
            rmgui_showcase_pointer_button(x + 3 * scale / 10, y + 3 * scale / 20, 0);
            differential_frame("drag release");
            window = taskbar_window();
            x = window.x + window.w - 1; y = window.y + window.h - 1;
            rmgui_showcase_pointer_button(x, y, 1);
            differential_frame("resize press");
            for (int resize = 0; resize < 6; ++resize) {
                int offset = (resize < 3 ? resize + 1 : 5 - resize) * scale / 10;
                unsigned long long before = client_renders();
                rmgui_showcase_pointer_move(x + offset, y + offset);
                differential_frame(resize < 3 ? "window grow" : "window shrink");
                taskbar_expect(client_renders() <= before + 1,
                    "resize rendered a client more than once in one frame");
            }
            rmgui_showcase_pointer_button(x, y, 0);
            differential_frame("resize release");
            if (skin == 0) differential_click("desk-notifications");
            else differential_click(skin == 1 ? "shell-hit-1010" : "shell-hit-210");
            if (skin != 0) {
                differential_click("desk-maximize-volume");
                differential_click("desk-restore-volume");
            }
            if (skin != 0) {
                differential_click(skin == 1 ? "shell-hit-12" : "shell-hit-1");
                (void)rmgui_showcase_advance(160);
                differential_frame("menu opening");
                if (skin == 2) {
                    rmgui_showcase_text("note");
                    differential_frame("Start search text");
                }
                rmgui_showcase_key(RMGUI_SHOWCASE_KEY_ESCAPE, 0);
                (void)rmgui_showcase_advance(160);
                differential_frame("menu closing");
            }
            differential_click("desk-minimize-volume");
            rmgui_showcase_key(RMGUI_SHOWCASE_KEY_TAB, 0);
            differential_frame("keyboard focus exit");
            require(rmgui_showcase_select_scheme("gruvbox-dark"));
            differential_frame("scheme change");
            require(rmgui_showcase_select_interface_font("serif"));
            differential_frame("font change");
            require(rmgui_showcase_resize(1200 * scale / 100, 780 * scale / 100, scale));
            damage_copy = realloc(damage_copy, (size_t)1200 * 780u * 4u * (size_t)scale * (size_t)scale / 10000u);
            if (damage_copy == NULL) exit(1);
            differential_frame("sheet resize");
            {
                int other_scale = 300 - scale;
                require(rmgui_showcase_resize(1200 * other_scale / 100, 780 * other_scale / 100, other_scale));
                damage_copy = realloc(damage_copy, (size_t)2400 * 1560u * 4u);
                if (damage_copy == NULL) exit(1);
                differential_frame("scale change");
                require(rmgui_showcase_resize(1200 * scale / 100, 780 * scale / 100, scale));
                differential_frame("scale round trip");
            }
            require(rmgui_showcase_select_skin(skins[(skin + 1) % 3]));
            differential_frame("skin change");
            printf("differential: skin=%s scale=%d comparisons=%d PASS\n", skins[skin], scale, damage_step);
            free(damage_copy);
            damage_copy = NULL;
            rmgui_showcase_shutdown();
        }
    return 0;
}

static int wallpaper_differential(void)
{
    static const int sizes[][2] = {{1, 1}, {7, 3}, {61, 37}, {97, 53}, {127, 73}};
    int comparisons = 0;
    for (size_t source_size = 0; source_size < sizeof sizes / sizeof sizes[0]; ++source_size)
        for (size_t destination_size = 0; destination_size < sizeof sizes / sizeof sizes[0]; ++destination_size)
            for (int alpha = 0; alpha < 2; ++alpha) {
                rmgui_fb_t source = {0}, actual = {0}, reference = {0};
                rmgui_rect_t bounds = {0, 0, sizes[destination_size][0], sizes[destination_size][1]};
                require(rmgui_fb_alloc(&source, sizes[source_size][0], sizes[source_size][1]));
                require(rmgui_fb_alloc(&actual, bounds.w, bounds.h));
                require(rmgui_fb_alloc(&reference, bounds.w, bounds.h));
                for (size_t pixel = 0; pixel < (size_t)source.width * (size_t)source.height; ++pixel) {
                    source.pixels[pixel * 4u] = (uint8_t)(pixel * 17u);
                    source.pixels[pixel * 4u + 1u] = (uint8_t)(pixel * 31u);
                    source.pixels[pixel * 4u + 2u] = (uint8_t)(pixel * 47u);
                    source.pixels[pixel * 4u + 3u] = alpha ? (uint8_t)pixel : 255;
                }
                desktop_wallpaper_scale(&actual, &source, bounds, bounds);
                rmgui_fb_blit_filtered(&reference, &source,
                    (rmgui_rect_t){0, 0, source.width, source.height}, bounds, bounds);
                taskbar_expect(memcmp(actual.pixels, reference.pixels,
                    (size_t)bounds.w * (size_t)bounds.h * 4u) == 0,
                    "wallpaper sampling differs from framebuffer oracle");
                for (int resize = 0; resize < 12; ++resize) {
                    int step = resize < 6 ? resize : 11 - resize;
                    rmgui_rect_t resized = {0, 0, bounds.w - step % bounds.w,
                        bounds.h - step % bounds.h};
                    resized.x = (bounds.w - resized.w) / 2;
                    resized.y = (bounds.h - resized.h) / 2;
                    int half = resized.w / 2;
                    rmgui_rect_t left = {resized.x, resized.y, half, resized.h};
                    rmgui_rect_t right = {resized.x + half, resized.y, resized.w - half, resized.h};
                    size_t bytes = (size_t)bounds.w * (size_t)bounds.h * 4u;
                    memset(actual.pixels, 57, bytes);
                    memset(reference.pixels, 57, bytes);
                    desktop_wallpaper_scale(&actual, &source, resized, left);
                    desktop_wallpaper_scale(&actual, &source, resized, right);
                    rmgui_fb_blit_filtered(&reference, &source,
                        (rmgui_rect_t){0, 0, source.width, source.height}, resized, resized);
                    taskbar_expect(memcmp(actual.pixels, reference.pixels, bytes) == 0,
                        "clipped wallpaper resize differs from full filtered repaint");
                    ++comparisons;
                }
                rmgui_fb_free(&source); rmgui_fb_free(&actual); rmgui_fb_free(&reference);
                ++comparisons;
            }
    printf("wallpaper: %d opaque/translucent scale comparisons match filtered oracle PASS\n", comparisons);
    return 0;
}

static int copy_differential(void)
{
    static const rmgui_color_t tints[] = {
        {255, 255, 255, 255}, {37, 191, 83, 143}, {255, 255, 255, 0}
    };
    static const rmgui_rect_t placements[] = {
        {2, 3, 9, 7}, {-3, -2, 9, 7}, {13, 11, 9, 7}
    };
    rmgui_fb_t source = {0}, actual = {0}, reference = {0}, pixel = {0};
    rmgui_mask_t shape = {0};
    rmgui_rect_t from = {3, 2, 9, 7}, bounds = {0, 0, 19, 17};
    size_t bytes = (size_t)bounds.w * (size_t)bounds.h * 4u;
    int comparisons = 0;
    require(rmgui_fb_alloc(&source, bounds.w, bounds.h));
    require(rmgui_fb_alloc(&actual, bounds.w, bounds.h));
    require(rmgui_fb_alloc(&reference, bounds.w, bounds.h));
    require(rmgui_fb_alloc(&pixel, 1, 1));
    require(rmgui_mask_alloc(&shape, 5, 3));
    for (size_t i = 0; i < bytes; ++i)
        source.pixels[i] = (uint8_t)(i * 37u + i / 13u);
    for (int i = 0; i < shape.width * shape.height; ++i)
        shape.coverage[i] = (uint8_t)(i * 53);
    for (size_t placement = 0; placement < sizeof placements / sizeof placements[0]; ++placement)
        for (int clipped = 0; clipped < 2; ++clipped)
            for (int mode = 0; mode < 6; ++mode)
                for (size_t tint = 0; tint < sizeof tints / sizeof tints[0]; ++tint) {
                    rmgui_rect_t rect = placements[placement];
                    rmgui_rect_t clip = clipped ? (rmgui_rect_t){1, 2, 14, 11} : bounds;
                    rmgui_rect_t mask = {rect.x + 1, rect.y - 1, rect.w, rect.h};
                    rmgui_rect_t visible = rmgui_rect_intersect(
                        rmgui_rect_intersect(rect, clip), bounds);
                    int radius = mode > 1 ? (mode - 2) * 3 : 0;
                    for (size_t i = 0; i < bytes; ++i)
                        actual.pixels[i] = reference.pixels[i] = (uint8_t)(i * 19u + 71u);
                    if (mode == 0)
                        rmgui_fb_blit_filtered(&actual, &source, from, rect, clip);
                    else if (mode == 1)
                        rmgui_fb_blit_shaped(&actual, &source, from, rect, clip, &shape, tints[tint]);
                    else
                        rmgui_fb_blit_masked(&actual, &source, from, rect, clip, mask, radius, tints[tint]);
                    for (int y = visible.y; y < visible.y + visible.h; ++y)
                        for (int x = visible.x; x < visible.x + visible.w; ++x) {
                            size_t offset = ((size_t)(from.y + y - rect.y) * (size_t)source.width +
                                (size_t)(from.x + x - rect.x)) * 4u;
                            rmgui_rect_t point = {x, y, 1, 1};
                            memcpy(pixel.pixels, source.pixels + offset, 4);
                            if (mode == 0)
                                memcpy(reference.pixels + ((size_t)y * (size_t)reference.width +
                                    (size_t)x) * 4u, pixel.pixels, 4);
                            else if (mode == 1)
                                rmgui_fb_blit_shaped(&reference, &pixel, (rmgui_rect_t){0, 0, 1, 1},
                                    rect, point, &shape, tints[tint]);
                            else
                                rmgui_fb_blit_masked(&reference, &pixel, (rmgui_rect_t){0, 0, 1, 1},
                                    rect, point, mask, radius, tints[tint]);
                        }
                    taskbar_expect(memcmp(actual.pixels, reference.pixels, bytes) == 0,
                        "unscaled copy differs from constant-source filtered oracle");
                    ++comparisons;
                }
    rmgui_mask_free(&shape);
    rmgui_fb_free(&pixel); rmgui_fb_free(&reference);
    rmgui_fb_free(&actual); rmgui_fb_free(&source);
    printf("copies: %d clipped, tinted, shaped and rounded comparisons PASS\n", comparisons);
    return 0;
}

int main(int argc, char **argv)
{
    int events_only = getenv("SKIN_PERF_EVENTS_ONLY") != NULL;
    if (argc == 2 && strcmp(argv[1], "--copies") == 0) return copy_differential();
    if (argc == 2 && strcmp(argv[1], "--growth") == 0) return growth();
    if (argc == 2 && strcmp(argv[1], "--taskbar") == 0) return taskbar();
    if (argc == 2 && strcmp(argv[1], "--damage") == 0) return differential();
    if (argc == 2 && strcmp(argv[1], "--interactions") == 0) return interactions();
    if (argc == 2 && strcmp(argv[1], "--wallpaper") == 0) return wallpaper_differential();
    if (argc == 2 && strcmp(argv[1], "--large") == 0) {
        frame_width = 3840; frame_height = 2160; assert_steady = 1;
        selected_skin = "lion";
    } else if (argc == 2 && strcmp(argv[1], "--profile-interactions") == 0) {
        profile_only = 1;
        return interactions();
    } else if (argc >= 5 && argc <= 7 && strcmp(argv[1], "--profile") == 0) {
        frame_width = atoi(argv[2]); frame_height = atoi(argv[3]);
        frame_scale = atoi(argv[4]); profile_only = 1;
        if (argc >= 6) selected_page = atoi(argv[5]);
        if (argc == 7) selected_skin = argv[6];
    } else if (argc >= 5 && argc <= 7 && strcmp(argv[1], "--size") == 0) {
        frame_width = atoi(argv[2]); frame_height = atoi(argv[3]);
        frame_scale = atoi(argv[4]);
        if (argc >= 6) selected_page = atoi(argv[5]);
        if (argc == 7) selected_skin = argv[6];
    } else if (argc != 1) return 2;
    puts("width,height,scale,kind,skin,page,mode,median_ms,p95_ms,expansions,allocations,damage_pixels,full_frames");
    for (int skin = 0; skin < rmgui_showcase_skin_count(); ++skin) {
        const char *name = rmgui_showcase_skin_name(skin);
        double start;
        if (selected_skin != NULL && strcmp(name, selected_skin) != 0) continue;
        if (!profile_only && selected_skin == NULL && skin != 0 && strcmp(name, "lion") != 0 && strcmp(name, "experience") != 0)
            continue;
        require(rmgui_showcase_init(frame_width, frame_height, frame_scale));
        start = now_ms();
        require(rmgui_showcase_select_skin(name));
        printf("%d,%d,%d,switch,%s,-1,first,%.6f,0,0,0,0,0\n",
            frame_width, frame_height, frame_scale, name, now_ms() - start);
        for (int page = 0; page < RMGUI_SHOWCASE_PAGE_COUNT; ++page) {
            if (selected_page >= 0 && page != selected_page) continue;
            start = now_ms();
            require(rmgui_showcase_select_page(page));
            printf("%d,%d,%d,switch,%s,%d,page,%.6f,0,0,0,0,0\n",
                frame_width, frame_height, frame_scale, name, page, now_ms() - start);
            if (!events_only) {
                measure(name, page, "repaint");
                measure(name, page, "idle");
                measure(name, page, "hover");
                if (profile_only) {
                    measure(name, page, "resize");
                    continue;
                }
                measure(name, page, "scroll");
                measure(name, page, "animation");
                continue;
            }
            start = now_ms();
            require(rmgui_showcase_select_scheme("gruvbox-dark"));
            printf("%d,%d,%d,switch,%s,%d,scheme,%.6f,0,0,0,0,0\n",
                frame_width, frame_height, frame_scale, name, page, now_ms() - start);
            require(rmgui_showcase_select_scheme("default"));
            start = now_ms();
            require(rmgui_showcase_resize(frame_width + 8, frame_height, frame_scale));
            printf("%d,%d,%d,switch,%s,%d,resize,%.6f,0,0,0,0,0\n",
                frame_width, frame_height, frame_scale, name, page, now_ms() - start);
            require(rmgui_showcase_resize(frame_width, frame_height, frame_scale));
            start = now_ms();
            settings_open();
            printf("%d,%d,%d,switch,%s,%d,settings-open,%.6f,0,0,0,0,0\n",
                frame_width, frame_height, frame_scale, name, page, now_ms() - start);
            rmgui_showcase_key(RMGUI_SHOWCASE_KEY_ESCAPE, 0);
            require(rmgui_showcase_frame());
        }
        if (profile_only)
            fprintf(stderr, "memory,%d,%s,%zu,%zu\n", frame_scale, name, live_bytes, peak_bytes);
        require(rmgui_showcase_select_page(0));
        settings_open();
        if (!events_only) measure(name, 0, "settings");
        rmgui_showcase_shutdown();
    }
    return 0;
}
