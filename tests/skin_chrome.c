/* Host chrome: compare the actual arranged regions, not a substitute scene. */
#include "../showcase/rmgui_showcase_internal.h"
#include "../showcase/rmgui_showcase_chrome.h"
#include "../showcase/rmgui_showcase_desktop_art.h"
#include "../showcase/rmgui_showcase_skin_internal.h"
#include <stdio.h>
#include <math.h>
#include <string.h>

#define SKINS 7
#define SCHEMES 5
#define REGIONS 512
static const char *const skins[SKINS] = {
    "none", "bevel-classic", "flat-hairline", "pixel-retro", "experience", "lion", "remix"
};
static const char *const schemes[SCHEMES] = {
    "default", "catppuccin-latte", "gruvbox-dark", "nord", "solarized-light"
};
typedef struct { uint64_t id; uint32_t hash; int art; } region_t;
static region_t regions[SKINS][SCHEMES][REGIONS];
static size_t counts[SKINS][SCHEMES];
static int failures;

static int settings_view(int shown)
{
    int i;
    if (settings_is_open() == shown) return 0;
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        const char *center = strstr(line, "center=");
        int x, y;
        if (strncmp(line, "hotspot=settings ", 17) != 0 || center == NULL ||
            sscanf(center + 7, "%d,%d", &x, &y) != 2) continue;
        rmgui_showcase_pointer_move(x, y);
        if (rmgui_showcase_frame() != 0) return -1;
        rmgui_showcase_pointer_button(x, y, 1);
        rmgui_showcase_pointer_button(x, y, 0);
        return rmgui_showcase_frame();
    }
    return -1;
}

static uint32_t hash_rect(rmgui_rect_t rect)
{
    const rmgui_fb_t *fb = rmgui_showcase_framebuffer();
    uint32_t hash = 2166136261u;
    int x, y, channel;
    rect = rmgui_rect_intersect(rect, (rmgui_rect_t){0, 0, fb->width, fb->height});
    for (y = rect.y; y < rect.y + rect.h; ++y)
        for (x = rect.x; x < rect.x + rect.w; ++x)
            for (channel = 0; channel < 4; ++channel)
                hash = (hash ^ fb->pixels[((size_t)y * (size_t)fb->width + (size_t)x) * 4u + (size_t)channel]) * 16777619u;
    return hash;
}

static int chrome_role(size_t index, int *art)
{
    const node_role_t *role = &g.roles[index];
    *art = 0;
    switch (role->role) {
    case ROLE_BANK_TAB: case ROLE_PAGE_TAB: case ROLE_GROUP_TAB:
    case ROLE_SETTINGS_BUTTON: case ROLE_STRIP_STEP: case ROLE_TOGGLE:
    case ROLE_SETTINGS: case ROLE_CHOICE: case ROLE_CHOICE_OPTION:
    case ROLE_VAR_STEP: case ROLE_VAR_CYCLE: case ROLE_RESET: case ROLE_IMPORT:
    case ROLE_EXPORT: case ROLE_VAR_TRACK: case ROLE_SCROLLBAR:
        *art = 1;
        return 1;
    case ROLE_PANEL:
        return 1;
    case ROLE_EXHIBIT:
        if (PAGES[g.page].kind == PAGE_KIND_CLASS && role->cell == 0) {
            /* Cell zero is the scheme-backed diagnostic TEXT_FIELD, not the live specimen. */
            return 1;
        }
        return 0;
    case ROLE_TEXT: case ROLE_STATE_LABEL: case ROLE_EMIT: case ROLE_STATUS:
    case ROLE_VAR_VALUE:
        return 1;
    default:
        return 0;
    }
}

static int background_matches(rmgui_rect_t rect)
{
    const rmgui_fb_t *fb = rmgui_showcase_framebuffer();
    rmgui_color_t background = g.style.colors.background;
    int x, y;
    rect = rmgui_rect_intersect(rect, (rmgui_rect_t){0, 0, fb->width, fb->height});
    for (y = rect.y; y < rect.y + rect.h; ++y)
        for (x = rect.x; x < rect.x + rect.w; ++x)
            if (memcmp(fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4,
                &background, 4) != 0) return 0;
    return rect.w > 0 && rect.h > 0;
}

static void record(int skin, int scheme)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t index, count = 0;
    rmgui_rect_t margin = {0, 0, 8, 760};
    int material_backdrop = skin > 0 && skin < 4;
    if (!material_backdrop && !background_matches(margin)) {
        fprintf(stderr, "skin-chrome: scheme BACKGROUND mismatch skin=%s scheme=%s margin\n",
            skins[skin], schemes[scheme]);
        ++failures;
    }
    regions[skin][scheme][count++] = (region_t){0, hash_rect(margin), material_backdrop};
    for (index = 0; index < snapshot->node_count && count < REGIONS; ++index) {
        const rmgui_layout_snapshot_node_t *node = &snapshot->nodes[index];
        rmgui_rect_t rect = rmgui_rect_intersect(node->rect, node->clip);
        int art;
        if (!node->visible || rect.w <= 0 || rect.h <= 0 || !chrome_role(index, &art))
            continue;
        regions[skin][scheme][count++] = (region_t){node_declared(index).id, hash_rect(rect), art};
    }
    if (index != snapshot->node_count) {
        fprintf(stderr, "skin-chrome: region capacity exceeded\n");
        ++failures;
    }
    counts[skin][scheme] = count;
}

static void compare(int skin, int scheme, int other_skin, int other_scheme, int page, int settings)
{
    size_t a, b;
    for (a = 0; a < counts[skin][scheme]; ++a) {
        const region_t *current = &regions[skin][scheme][a];
        if (scheme == other_scheme && !current->art) continue;
        for (b = 0; b < counts[other_skin][other_scheme]; ++b) {
            const region_t *other = &regions[other_skin][other_scheme][b];
            if (current->id != other->id) continue;
            if (current->hash == other->hash) {
                fprintf(stderr, "skin-chrome: unchanged page=%d settings=%d node=%llu %s/%s vs %s/%s\n",
                    page, settings, (unsigned long long)current->id, skins[skin], schemes[scheme],
                    skins[other_skin], schemes[other_scheme]);
                ++failures;
            }
            break;
        }
        if (b == counts[other_skin][other_scheme]) {
            fprintf(stderr, "skin-chrome: missing node=%llu page=%d settings=%d %s/%s vs %s/%s\n",
                (unsigned long long)current->id, page, settings, skins[skin], schemes[scheme],
                skins[other_skin], schemes[other_scheme]);
            ++failures;
        }
    }
}

static double luminance(const unsigned char *p)
{
    double a[3] = {p[0] / 255.0, p[1] / 255.0, p[2] / 255.0};
    int i;
    for (i = 0; i < 3; ++i)
        a[i] = a[i] <= 0.04045 ? a[i] / 12.92 : pow((a[i] + 0.055) / 1.055, 2.4);
    return a[0] * 0.2126 + a[1] * 0.7152 + a[2] * 0.0722;
}

static int readable_label(const rmgui_fb_t *face, const rmgui_fb_t *painted,
                           const rmgui_fb_t *mask, double bound, double *minimum, size_t *worst)
{
    size_t i, samples = 0, pixels = (size_t)face->width * (size_t)face->height;
    double lowest = 100.0;
    size_t at = 0;
    for (i = 0; i < pixels; ++i) {
        double a, b, ratio;
        if (mask->pixels[i * 4] < 250) continue;
        ++samples;
        a = luminance(face->pixels + i * 4);
        b = luminance(painted->pixels + i * 4);
        ratio = a > b ? (a + 0.05) / (b + 0.05) : (b + 0.05) / (a + 0.05);
        if (ratio < lowest) { lowest = ratio; at = i; }
    }
    if (minimum) *minimum = lowest;
    if (worst) *worst = at;
    return samples != 0 && lowest >= bound;
}

static void painted_label_ink(void)
{
    static const unsigned states[] = {0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_DISABLED,
        RMGUI_STYLE_STATE_INACTIVE, RMGUI_STYLE_STATE_INACTIVE | RMGUI_STYLE_STATE_HOVER};
    static const char *const ink_schemes[] = {"aqua", "aero", "catppuccin-latte", "gruvbox-dark"};
    rmgui_fb_t face = {0}, painted = {0}, mask = {0}, wrong = {0};
    rmgui_rect_t rect = {0, 0, 160, 48};
    int skin, scheme, negative_trials = 0, negative_rejections = 0;
    size_t state;
    if (rmgui_fb_alloc(&face, rect.w, rect.h) != 0 ||
        rmgui_fb_alloc(&painted, rect.w, rect.h) != 0 ||
        rmgui_fb_alloc(&mask, rect.w, rect.h) != 0 ||
        rmgui_fb_alloc(&wrong, rect.w, rect.h) != 0) {
        ++failures;
        goto done;
    }
    for (skin = 4; skin <= 5; ++skin)
        for (scheme = 0; scheme < 4; ++scheme) {
            if (rmgui_showcase_init(1180, 760, 100) != 0 ||
                rmgui_showcase_select_skin(skins[skin]) != 0 ||
                rmgui_showcase_select_scheme(ink_schemes[scheme]) != 0) {
                ++failures;
                goto done;
            }
            for (state = 0; state < sizeof states / sizeof states[0]; ++state) {
                rmgui_style_resolved_t rs, probe;
                size_t bytes = (size_t)rect.w * (size_t)rect.h * 4;
                const unsigned char *lane;
                double minimum;
                size_t worst;
                double bound = states[state] == 0 ? 3.0 : 2.0;
                if (rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
                    RMGUI_STYLE_CLASS_BUTTON, states[state], 24, 100, &rs) != 0) {
                    ++failures;
                    continue;
                }
                rmgui_fb_clear(&face, g.style.colors.background);
                rmgui_fb_clear(&painted, g.style.colors.background);
                rmgui_button_paint(&face, &g.font, &rs, rect, rect, "");
                rmgui_button_paint(&painted, &g.font, &rs, rect, rect, "MMMM");
                probe = rs;
                probe.skin = NULL;
                probe.background = probe.border = (rmgui_color_t){0, 0, 0, 255};
                probe.overlay_disabled = (rmgui_color_t){0, 0, 0, 0};
                probe.text = (rmgui_color_t){255, 255, 255, 255};
                rmgui_fb_clear(&mask, probe.background);
                rmgui_button_paint(&mask, &g.font, &probe, rect, rect, "MMMM");
                if (!readable_label(&face, &painted, &mask, bound, &minimum, &worst)) {
                    const unsigned char *surface = face.pixels + worst * 4;
                    const unsigned char *label = painted.pixels + worst * 4;
                    fprintf(stderr, "skin-chrome: unreadable real button label skin=%s scheme=%s state=%u "
                        "bound=%.1f minimum=%.3f pixel=%zu,%zu face=%u,%u,%u ink=%u,%u,%u coverage=%u\n",
                        skins[skin], ink_schemes[scheme], states[state], bound, minimum,
                        worst % (size_t)rect.w, worst / (size_t)rect.w,
                        surface[0], surface[1], surface[2], label[0], label[1], label[2],
                        mask.pixels[worst * 4]);
                    ++failures;
                }
                memcpy(wrong.pixels, face.pixels, bytes);
                lane = face.pixels + ((size_t)(rect.h / 2) * (size_t)rect.w + (size_t)(rect.w / 2)) * 4;
                probe.background = probe.border = (rmgui_color_t){0, 0, 0, 0};
                probe.text = (rmgui_color_t){lane[0], lane[1], lane[2], 255};
                rmgui_button_paint(&wrong, &g.font, &probe, rect, rect, "MMMM");
                ++negative_trials;
                if (readable_label(&face, &wrong, &mask, bound, NULL, NULL)) {
                    fprintf(stderr, "skin-chrome: negative face-coloured label-ink signature accepted skin=%s scheme=%s state=%u\n",
                        skins[skin], ink_schemes[scheme], states[state]);
                    ++failures;
                }
                else ++negative_rejections;
            }
            rmgui_showcase_shutdown();
        }
done:
    rmgui_showcase_shutdown();
    printf("NEGATIVE signature=face-coloured-label-ink verdict=%s rejected=%d/%d expected=64 bounds=3:1-normal,2:1-other\n",
        negative_trials == 64 && negative_rejections == negative_trials ? "FAIL" : "NOT-REJECTED",
        negative_rejections, negative_trials);
    rmgui_fb_free(&face);
    rmgui_fb_free(&painted);
    rmgui_fb_free(&mask);
    rmgui_fb_free(&wrong);
}

static void wallpaper_cache(void)
{
    static const char *const period[] = {"lion", "experience"};
    size_t skin;
    for (skin = 0; skin < sizeof period / sizeof period[0]; ++skin) {
        const desktop_art_t *art;
        const sk_art_context_t *context;
        const uint8_t *pixels;
        uint64_t generation;
        char error[RMGUI_STYLE_ERROR_CAP];
        if (rmgui_showcase_init(1180, 760, 100) != 0 ||
            rmgui_showcase_select_page(23) != 0 ||
            rmgui_showcase_select_skin(period[skin]) != 0 ||
            rmgui_showcase_frame() != 0) {
            ++failures;
            return;
        }
        art = desktop_art_current();
        context = skins_art_context(g.skin);
        if (!art || !context) {
            ++failures;
            rmgui_showcase_shutdown();
            continue;
        }
        pixels = art->wallpaper->pixels;
        generation = art->generation;
        if (art->wallpaper->width != 2048 || art->wallpaper->height != 1024 ||
            desktop_art_prepare(g.skin, &context->palette, 100, 1920, 1080, error, sizeof error) != 0 ||
            desktop_art_prepare(g.skin, &context->palette, 100, 3840, 2160, error, sizeof error) != 0 ||
            desktop_art_prepare(g.skin, &context->palette, 100, 1180, 760, error, sizeof error) != 0 ||
            desktop_art_current()->wallpaper->pixels != pixels ||
            desktop_art_current()->generation != generation) {
            fprintf(stderr, "skin-chrome: wallpaper resize regenerated fixed source for %s\n", period[skin]);
            ++failures;
        }
        printf("WALLPAPER skin=%s source=2048x1024 resize-generations=0\n", period[skin]);
        rmgui_showcase_shutdown();
    }
}

static void tiger_chrome(void)
{
    int scale;
    for (scale = 100; scale <= 200; scale += 100) {
        const rmgui_fb_t *fb;
        rmgui_style_resolved_t rs;
        rmgui_window_frame_window_t window;
        showcase_chrome_spec_t spec = {SHOWCASE_CHROME_TIGER, scale, 0, 0, 0};
        rmgui_rect_t source = {0}, pill = {0};
        int i, x, y, white = 0, unit = scale / 100;
        if (rmgui_showcase_init(1180 * unit, 900 * unit, scale) != 0 ||
            rmgui_showcase_select_page(23) != 0 ||
            rmgui_showcase_select_skin("lion") != 0 ||
            rmgui_showcase_select_scheme("aqua") != 0 ||
            rmgui_showcase_frame() != 0) {
            ++failures;
            return;
        }
        if (resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &rs) != 0 ||
            showcase_chrome_arrange(&rs, &spec,
                (rmgui_rect_t){40 * unit, 40 * unit, 600 * unit, 400 * unit},
                80 * unit, RMGUI_WINDOW_FRAME_FLAGS_ALL, 0, &window, NULL) != 0 ||
            window.title_label.x + window.title_label.w / 2 != 340 * unit ||
            window.title_label.y != window.title.y) {
            fprintf(stderr, "skin-chrome: Tiger title is not frame-centred at the traffic-light baseline\n");
            ++failures;
        }
        for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
            const char *line = rmgui_showcase_hotspot_line(i);
            const char *r = strstr(line, "rect=");
            if (strncmp(line, "hotspot=shell-hit-1013 ", 22) == 0 && r)
                (void)sscanf(r + 5, "%d,%d,%d,%d", &source.x, &source.y, &source.w, &source.h);
            if (strncmp(line, "hotspot=shell-hit-1007 ", 22) == 0 && r)
                (void)sscanf(r + 5, "%d,%d,%d,%d", &pill.x, &pill.y, &pill.w, &pill.h);
        }
        fb = rmgui_showcase_framebuffer();
        if (pill.w > 0 && pill.h > 0) {
            const uint8_t *face = fb->pixels +
                ((size_t)(pill.y + pill.h / 2) * (size_t)fb->width +
                    (size_t)(pill.x + pill.w / 2)) * 4;
            const uint8_t *panel = fb->pixels +
                ((size_t)(pill.y + pill.h / 2) * (size_t)fb->width +
                    (size_t)(pill.x - 4 * unit)) * 4;
            if (face[0] + face[1] + face[2] <= panel[0] + panel[1] + panel[2] + 30) {
                fprintf(stderr, "skin-chrome: Tiger toolbar-hide pill is not lighter than its panel\n");
                ++failures;
            }
        } else {
            fprintf(stderr, "skin-chrome: Tiger toolbar-hide pill missing\n");
            ++failures;
        }
        if (source.w > 0 && source.h > 0) {
            const uint8_t *top = fb->pixels +
                ((size_t)(source.y + unit) * (size_t)fb->width + (size_t)(source.x + unit)) * 4;
            const uint8_t *bottom = fb->pixels +
                ((size_t)(source.y + source.h - 2 * unit) * (size_t)fb->width + (size_t)(source.x + unit)) * 4;
            for (y = source.y; y < source.y + source.h; ++y)
                for (x = source.x + 40 * unit; x < source.x + source.w - 4 * unit; ++x) {
                    const uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
                    white += p[0] > top[0] + 80 && p[1] > top[1] + 32 && p[2] > 192;
                }
            if (top[2] <= top[0] + 40 || top[1] <= bottom[1] || white < 10 * unit * unit) {
                fprintf(stderr, "skin-chrome: Tiger source selection must remain blue-gradient/white-ink behind Track Info\n");
                ++failures;
            }
        } else {
            fprintf(stderr, "skin-chrome: selected Finder source row missing\n");
            ++failures;
        }
        printf("TIGER scale=%d title=frame-centred source-selection=blue-gradient white-pixels=%d\n", scale, white);
        rmgui_showcase_shutdown();
    }
}

static void tiger_segment_dividers(void)
{
    int scale;
    for (scale = 100; scale <= 200; scale += 100) {
        rmgui_rect_t tabs[PANEL_TABS];
        const rmgui_fb_t *fb;
        rmgui_style_resolved_t rs;
        int i, y, unit = scale / 100;
        if (rmgui_showcase_init(1180 * unit, 900 * unit, scale) != 0 ||
            rmgui_showcase_select_page(5) != 0 ||
            rmgui_showcase_select_skin("lion") != 0 ||
            rmgui_showcase_frame() != 0 ||
            resolve(RMGUI_STYLE_CLASS_TAB, 0, &rs) != 0) {
            ++failures;
            return;
        }
        part_rects(ROLE_SPECIMEN, SPEC_PANEL_TAB, tabs, PANEL_TABS);
        fb = rmgui_showcase_framebuffer();
        for (i = 0; i < PANEL_TABS - 1; ++i) {
            int seam = tabs[i].x + tabs[i].w;
            if (seam != tabs[i + 1].x) {
                fprintf(stderr, "skin-chrome: Tiger segmented tabs have an inter-segment gap\n");
                ++failures;
            }
            for (y = tabs[i].y; y < tabs[i].y + tabs[i].h; ++y) {
                const uint8_t *divider = fb->pixels +
                    ((size_t)y * (size_t)fb->width + (size_t)(seam - 1)) * 4;
                const uint8_t *joined = divider + 4;
                if (memcmp(divider, &rs.border, 4) != 0 ||
                    memcmp(joined, &g.style.colors.background, 4) == 0) {
                    fprintf(stderr, "skin-chrome: Tiger divider column contains gap/background pixels\n");
                    ++failures;
                    break;
                }
            }
            y = tabs[i].y + tabs[i].h / 2;
            if (memcmp(fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)seam) * 4,
                &rs.border, 4) == 0) {
                fprintf(stderr, "skin-chrome: Tiger next segment duplicates the divider border\n");
                ++failures;
            }
        }
        rmgui_showcase_shutdown();
    }
}

int main(void)
{
    static const int pages[] = {0, 1, 5, 6, 9, 11, 14, 15, 23};
    size_t page;
    int settings, skin, scheme, other;
    painted_label_ink();
    tiger_chrome();
    tiger_segment_dividers();
    wallpaper_cache();
    for (page = 0; page < sizeof pages / sizeof pages[0]; ++page)
        for (settings = 0; settings < 2; ++settings) {
            memset(counts, 0, sizeof counts);
            for (skin = 0; skin < SKINS; ++skin)
                for (scheme = 0; scheme < SCHEMES; ++scheme) {
                    rmgui_style_resolved_t selected, disabled;
                    if (rmgui_showcase_init(1180, 760, 100) != 0 ||
                        rmgui_showcase_select_page(pages[page]) != 0 ||
                        rmgui_showcase_select_skin(skins[skin]) != 0 ||
                        rmgui_showcase_select_scheme(schemes[scheme]) != 0 ||
                        rmgui_showcase_frame() != 0 ||
                        settings_view(settings) != 0) {
                        fprintf(stderr, "skin-chrome: setup failed page=%d settings=%d %s/%s: %s\n",
                            pages[page], settings, skins[skin], schemes[scheme], rmgui_showcase_diagnostic());
                        return 1;
                    }
                    rmgui_showcase_pointer_leave();
                    (void)rmgui_showcase_advance(2000);
                    if (rmgui_showcase_frame() != 0) return 1;
                    if (skin != 0 &&
                        (resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_SELECTED, &selected) != 0 ||
                         resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_DISABLED, &disabled) != 0 ||
                         memcmp(&selected.text, &g.style.colors.accent, sizeof selected.text) != 0 ||
                         memcmp(&disabled.text, &g.style.colors.text_muted, sizeof disabled.text) != 0)) {
                        fprintf(stderr, "skin-chrome: selected/disabled inks do not use scheme roles\n");
                        ++failures;
                    }
                    record(skin, scheme);
                    for (other = 0; other < scheme; ++other)
                        compare(skin, scheme, skin, other, pages[page], settings);
                    for (other = 0; other < skin; ++other)
                        compare(skin, scheme, other, scheme, pages[page], settings);
                    rmgui_showcase_shutdown();
                }
        }
    if (failures) return 1;
    puts("skin-chrome: host regions respond across 7 skins x 5 schemes, 9 pages, Settings closed/open; painted label ink rejects unreadable signatures");
    return 0;
}
