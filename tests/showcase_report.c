#define _POSIX_C_SOURCE 200809L
#include "rmgui_showcase.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double now_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0)
        return 0;
    return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1000000;
}

static double broken_clock(void)
{
    return 0;
}

static void require(int condition, const char *what)
{
    if (!condition) {
        fprintf(stderr, "showcase-report: FAIL %s: %s\n", what, rmgui_showcase_diagnostic());
        exit(1);
    }
}

static void click(const char *kind)
{
    int i;
    require(rmgui_showcase_frame() == 0, "frame before click");
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        char key[80];
        int x, y, w, h;
        const char *line = rmgui_showcase_hotspot_line(i);
        const char *rect = strstr(line, " rect=");
        if (sscanf(line, "hotspot=%79s", key) == 1 && strcmp(key, kind) == 0 &&
            rect != NULL && sscanf(rect, " rect=%d,%d,%d,%d", &x, &y, &w, &h) == 4) {
            x += w / 2;
            y += h / 2;
            rmgui_showcase_pointer_move(x, y);
            rmgui_showcase_pointer_button(x, y, 1);
            rmgui_showcase_pointer_button(x, y, 0);
            require(rmgui_showcase_frame() == 0, "frame after click");
            return;
        }
    }
    require(0, "missing hotspot");
}

static void validate_report(const char *report)
{
    const char *line = report;
    int pages = 0;
    static const char *const keys[] = {"report=", "showcase_version=", "rmgui_version=", "abi=",
        "renderer=", "sheet_size=", "window_size=", "scale_percent=", "skin=", "scheme=",
        "page_count=", "measurement=", "build_target="};
    size_t i;
    require(report != NULL, "report generation");
    require(strlen(report) < RMGUI_SHOWCASE_CLIPBOARD_CAP, "clipboard cap");
    for (i = 0; i < sizeof keys / sizeof keys[0]; ++i) {
        const char *key = strstr(report, keys[i]);
        require(key != NULL && (key == report || key[-1] == '\n'), keys[i]);
    }
    while (line != NULL && *line != '\0') {
        if (strncmp(line, "page=", 5) == 0) {
            int page, n;
            double mid, p95, max;
            const char *label = strstr(line, " label="), *end = strchr(line, '\n');
            require(sscanf(line, "page=%d repaint_ms_median=%lf p95=%lf max=%lf n=%d",
                           &page, &mid, &p95, &max, &n) == 5, "page timing fields");
            require(page == pages && mid > 0 && p95 >= mid && max >= p95 && n > 0,
                    "timing order");
            require(label != NULL && end != NULL && label < end &&
                    (size_t)(end - label - 7) == strlen(rmgui_showcase_page_label(page)) &&
                    strncmp(label + 7, rmgui_showcase_page_label(page), (size_t)(end - label - 7)) == 0,
                    "label last and exact");
            ++pages;
        }
        line = strchr(line, '\n');
        if (line != NULL)
            ++line;
    }
    require(pages == RMGUI_SHOWCASE_PAGE_COUNT, "exact page count");
}

int main(int argc, char **argv)
{
    char settings[RMGUI_SHOWCASE_LINE_CAP];
    int open;
    require(rmgui_showcase_init(1180, 760, 100) == 0, "init");
    rmgui_showcase_set_clock(argc == 2 && strcmp(argv[1], "--broken-clock") == 0 ? broken_clock : now_ms);
    rmgui_showcase_set_host_info("build_target=test\nhost=report-gate\n");
    for (open = 0; open < 2; ++open) {
        const char *report;
        unsigned serial;
        require(rmgui_showcase_select_page(6) == 0, "select initial page");
        if (open) {
            click("settings");
            require(rmgui_showcase_select_group(0) == 0, "select initial group");
        }
        require(rmgui_showcase_frame() == 0, "initial frame");
        (void)snprintf(settings, sizeof settings, "%s", rmgui_showcase_settings_line());
        serial = rmgui_showcase_clipboard_serial();
        report = rmgui_showcase_report(1);
        validate_report(report);
        require(rmgui_showcase_page() == 6 && rmgui_showcase_group() == (open ? 0 : 1),
                "page/group restore");
        require(strcmp(settings, rmgui_showcase_settings_line()) == 0,
                "Settings receipt restore");
        require(rmgui_showcase_clipboard_serial() == serial + 1, "one clipboard publication");
        require(strcmp(report, rmgui_showcase_clipboard()) == 0, "clipboard equals report");
    }
    rmgui_showcase_set_clock(broken_clock);
    {
        unsigned serial = rmgui_showcase_clipboard_serial();
        require(rmgui_showcase_report(1) == NULL, "broken clock must fail");
        require(rmgui_showcase_clipboard_serial() == serial, "failed report must not copy");
        require(rmgui_showcase_page() == 6 && rmgui_showcase_group() == 0,
                "failed report restores navigation");
    }
    rmgui_showcase_shutdown();
    puts("showcase-report: PASS headers, timings, labels, bounds, state restoration and clipboard");
    return 0;
}
