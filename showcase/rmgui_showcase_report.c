#include "rmgui_showcase_internal.h"

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

#define REPORT_SAMPLES 48
#define REPORT_WARMUP 3
#define REPORT_MIN_SAMPLE_MS 1.0
#define REPORT_MAX_BATCH 128
#define HOST_INFO_CAP 4096

int showcase_report_running;
static double (*report_clock)(void);
static void (*report_present)(void);
static double phase_prepare, phase_consume, phase_gpu;
static char host_info[HOST_INFO_CAP];
static int host_info_ok = 1;
static char report_text[RMGUI_SHOWCASE_CLIPBOARD_CAP];
static size_t report_bytes;

void rmgui_showcase_set_clock(double (*now_ms)(void))
{
#ifdef __EMSCRIPTEN__
    report_clock = now_ms != NULL ? now_ms : emscripten_get_now;
#else
    report_clock = now_ms;
#endif
}

void rmgui_showcase_set_host_info(const char *lines)
{
    size_t bytes = lines != NULL ? strlen(lines) : 0;
    host_info_ok = bytes < sizeof host_info;
    host_info[0] = '\0';
    if (host_info_ok && bytes != 0)
        memcpy(host_info, lines, bytes + 1);
}

void rmgui_showcase_set_present_hook(void (*present)(void))
{
    report_present = present;
}

void rmgui_showcase_set_present_timings(double prepare_ms, double consume_ms, double gpu_ms)
{
    phase_prepare = prepare_ms;
    phase_consume = consume_ms;
    phase_gpu = gpu_ms;
}

static int append(const char *format, ...)
{
    int n;
    va_list args;
    va_start(args, format);
    n = vsnprintf(report_text + report_bytes, sizeof report_text - report_bytes,
                  format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof report_text - report_bytes)
        return -1;
    report_bytes += (size_t)n;
    return 0;
}

static int compare_ms(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

static int sample_count(void)
{
    return report_present != NULL ? 8 : REPORT_SAMPLES;
}

static double median(double *samples, int count)
{
    qsort(samples, (size_t)count, sizeof *samples, compare_ms);
    return (samples[count / 2 - 1] + samples[count / 2]) / 2;
}

/* Only value-owned live input and scroll state is checkpointed. Font, image,
 * framebuffer and renderer resources remain owned by the running showcase. */
static struct {
    int page, group, inspector_scroll_top;
    uint64_t focus_id;
    rmgui_tab_t tabs, bank_tabs, group_tabs, panel_tabs, live_tab;
    rmgui_tab_item_t tab_items[5][SHOWCASE_TAB_CAPACITY];
    uint64_t tab_focus[5][SHOWCASE_TAB_CAPACITY];
    uint8_t tab_disabled[5][SHOWCASE_TAB_CAPACITY];
    uint8_t choice_selected[3];
    unsigned char live[offsetof(struct showcase_state, node_count) -
                       offsetof(struct showcase_state, button)];
    unsigned char input[offsetof(struct showcase_state, scheme) -
                        offsetof(struct showcase_state, pointer_x)];
    rmgui_scroll_t scrolls[SHOWCASE_SCROLL_CAPACITY];
    rmgui_layout_scroll_bind_t scroll_binds[SHOWCASE_SCROLL_CAPACITY];
    size_t scroll_count;
} saved;

static void save_element_storage(int restore)
{
    rmgui_tab_t *strips[5] = {
        &saved.tabs, &saved.bank_tabs, &saved.group_tabs, &saved.panel_tabs,
        &saved.live_tab
    };
    for (size_t i = 0; i < 5; ++i) {
        rmgui_tab_t *strip = strips[i];
        if (!strip->count) continue;
        if (restore) {
            memcpy((rmgui_tab_item_t *)strip->items, saved.tab_items[i],
                   strip->count * sizeof *strip->items);
            memcpy(strip->saved_focus, saved.tab_focus[i],
                   strip->count * sizeof *strip->saved_focus);
            memcpy(strip->disabled, saved.tab_disabled[i], strip->count);
        } else {
            memcpy(saved.tab_items[i], strip->items,
                   strip->count * sizeof *strip->items);
            memcpy(saved.tab_focus[i], strip->saved_focus,
                   strip->count * sizeof *strip->saved_focus);
            memcpy(saved.tab_disabled[i], strip->disabled, strip->count);
        }
    }
    if (restore) {
        g.check.selected[0] = saved.choice_selected[0];
        g.density.selected[0] = saved.choice_selected[1];
        g.density.selected[1] = saved.choice_selected[2];
    } else {
        saved.choice_selected[0] = g.check.selected[0];
        saved.choice_selected[1] = g.density.selected[0];
        saved.choice_selected[2] = g.density.selected[1];
    }
}

static void checkpoint(void)
{
    int focus = focused_node();
    saved.page = g.page;
    saved.group = g.group;
    saved.inspector_scroll_top = g.inspector_scroll_top;
    saved.focus_id = focus >= 0 ? node_declared((size_t)focus).id : 0;
    saved.tabs = g.tabs;
    saved.bank_tabs = g.bank_tabs;
    saved.group_tabs = g.group_tabs;
    saved.panel_tabs = g.panel_tabs;
    saved.live_tab = g.live_tab;
    save_element_storage(0);
    memcpy(saved.live, &g.button, sizeof saved.live);
    memcpy(saved.input, &g.pointer_x, sizeof saved.input);
    memcpy(saved.scrolls, g.kernel.scrolls, sizeof saved.scrolls);
    memcpy(saved.scroll_binds, g.kernel.scroll_binds, sizeof saved.scroll_binds);
    saved.scroll_count = g.kernel.scroll_count;
    settings_report_checkpoint(0);
}

static int restore(void)
{
    size_t focus;
    int result;
    g.tabs = saved.tabs;
    g.bank_tabs = saved.bank_tabs;
    g.group_tabs = saved.group_tabs;
    g.panel_tabs = saved.panel_tabs;
    g.page = saved.page;
    g.group = saved.group;
    g.inspector_scroll_top = saved.inspector_scroll_top;
    memcpy(&g.button, saved.live, sizeof saved.live);
    save_element_storage(1);
    memcpy(&g.pointer_x, saved.input, sizeof saved.input);
    memcpy(g.kernel.scrolls, saved.scrolls, sizeof saved.scrolls);
    memcpy(g.kernel.scroll_binds, saved.scroll_binds, sizeof saved.scroll_binds);
    g.kernel.scroll_count = saved.scroll_count;
    settings_report_checkpoint(1);
    g.structure_dirty = 1;
    result = rmgui_showcase_frame();
    if (saved.focus_id != 0 &&
        rmgui_layout_find(&g.kernel, saved.focus_id, &focus) == 0 &&
        rmgui_focus_set(&g.kernel, focus) != 0)
        result = -1;
    memcpy(&g.button, saved.live, sizeof saved.live);
    save_element_storage(1);
    memcpy(&g.pointer_x, saved.input, sizeof saved.input);
    g.inspector_scroll_top = saved.inspector_scroll_top;
    return result;
}

static int repaint(void)
{
    phase_prepare = phase_consume = phase_gpu = -1;
    if (rmgui_showcase_repaint() != 0)
        return -1;
    if (report_present != NULL) {
        report_present();
        if (!isfinite(phase_prepare) || !isfinite(phase_consume) ||
            phase_prepare < 0 || phase_consume < 0)
            return -1;
    }
    return 0;
}

static int sample(double *elapsed, int *repaints)
{
    double start = report_clock(), end = start;
    double prepare = 0, consume = 0, gpu = 0;
    int frames, gpu_available = 1;
    if (!isfinite(start))
        return -1;
    for (frames = 0; frames < REPORT_MAX_BATCH; ++frames) {
        if (repaint() != 0)
            return -1;
        prepare += phase_prepare;
        consume += phase_consume;
        if (phase_gpu < 0 || !isfinite(phase_gpu))
            gpu_available = 0;
        else
            gpu += phase_gpu;
        end = report_clock();
        if (!isfinite(end) || end < start)
            return -1;
        if (end - start >= REPORT_MIN_SAMPLE_MS) {
            ++frames;
            break;
        }
    }
    if (end <= start) {
        note_diagnostic("report monotonic clock did not advance");
        return -1;
    }
    *elapsed = (end - start) / frames;
    *repaints += frames;
    phase_prepare = prepare / frames;
    phase_consume = consume / frames;
    phase_gpu = gpu_available ? gpu / frames : -1;
    return 0;
}

static int page_report(int page)
{
    double elapsed[REPORT_SAMPLES], prepare[REPORT_SAMPLES];
    double consume[REPORT_SAMPLES], gpu[REPORT_SAMPLES];
    double mid;
    int i, repaints = 0, count = sample_count();
    if (rmgui_showcase_select_page(page) != 0)
        return -1;
    for (i = 0; i < REPORT_WARMUP; ++i)
        if (repaint() != 0)
            return -1;
    for (i = 0; i < count; ++i) {
        if (sample(&elapsed[i], &repaints) != 0)
            return -1;
        prepare[i] = phase_prepare;
        consume[i] = phase_consume;
        gpu[i] = phase_gpu;
    }
    mid = median(elapsed, count);
    if (append("page=%d repaint_ms_median=%.6f p95=%.6f max=%.6f n=%d repaints=%d",
               page, mid, elapsed[(count * 95 + 99) / 100 - 1],
               elapsed[count - 1], count, repaints) != 0)
        return -1;
    if (report_present != NULL) {
        double prep = median(prepare, count), cons = median(consume, count), gpu_mid = median(gpu, count);
        if (append(" prepare_ms_median=%.6f consume_ms_median=%.6f", prep, cons) != 0)
            return -1;
        if (gpu[0] >= 0 && isfinite(gpu_mid)) {
            if (append(" gpu_ms_median=%.6f", gpu_mid) != 0)
                return -1;
        } else if (append(" gpu_ms=unavailable") != 0)
            return -1;
    }
    return append(" label=%s\n", page_label_of(page));
}

const char *rmgui_showcase_report(int copy)
{
    int page, failed = 0;
    if (!g.ready || report_clock == NULL || showcase_report_running || !host_info_ok) {
        note_diagnostic(!host_info_ok ? "report host facts exceed buffer" :
                        "report requires initialization and a monotonic clock");
        return NULL;
    }
    report_bytes = 0;
    report_text[0] = '\0';
    g.diagnostic[0] = '\0';
    if (append("report=RMGui diagnostics and performance\nshowcase_version=%s\n"
               "rmgui_version=%s\nabi=%d\nrenderer=%s\nsheet_size=%dx%d\n"
               "window_size=%dx%d\nscale_percent=%d\nskin=%s\nscheme=%s\n"
               "page_count=%d\nmeasurement=%s\nsettings_during_sweep=closed\n"
               "warmup=%d\nsamples=%d\nsample_min_ms=1\nsample_max_repaints=128\n"
               "statistic=per-repaint batch average\n%s%s",
               RMGUI_VERSION_STRING, rmgui_version(), rmgui_abi_version(),
               g.renderer ? "gpu" : "cpu", g.fb.width, g.fb.height,
               (int)((int64_t)g.fb.width * 100 / g.scale_percent),
               (int)((int64_t)g.fb.height * 100 / g.scale_percent), g.scale_percent,
               rmgui_showcase_skin_name(g.skin), rmgui_style_scheme_name(g.scheme),
               RMGUI_SHOWCASE_PAGE_COUNT, report_present != NULL ? "record+gpu-finish" : "record-only",
               REPORT_WARMUP, sample_count(), host_info,
               host_info[0] != '\0' && host_info[strlen(host_info) - 1] != '\n' ? "\n" : "") != 0)
        failed = 1;
    checkpoint();
    showcase_report_running = 1;
    g.structure_dirty = 1;
    if (rmgui_showcase_frame() != 0)
        failed = 1;
    for (page = 0; !failed && page < RMGUI_SHOWCASE_PAGE_COUNT; ++page)
        if (page_report(page) != 0)
            failed = 1;
    if (restore() != 0)
        failed = 1;
    showcase_report_running = 0;
    if (failed) {
        if (g.diagnostic[0] == '\0')
            note_diagnostic("report failed: presenter, repaint or report capacity");
        report_text[0] = '\0';
        return NULL;
    }
    if (copy) {
        if (showcase_copy(report_text, report_bytes) != 0) {
            note_diagnostic("report exceeds clipboard capacity");
            return NULL;
        }
        (void)snprintf(g.export_status, sizeof g.export_status,
                       "report copied %zu bytes", report_bytes);
        damage_full();
    }
    return report_text;
}
