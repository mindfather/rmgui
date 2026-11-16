/* Host chrome: compare the actual arranged regions, not a substitute scene. */
#include "../showcase/rmgui_showcase_internal.h"
#include "../showcase/rmgui_showcase_chrome.h"
#include "../showcase/rmgui_showcase_desktop_art.h"
#include "../showcase/rmgui_showcase_skin_internal.h"
#include "../rmgui/core/skin_internal.h"
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>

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
        return rmgui_showcase_frame() == 0 && settings_is_open() == shown ? 0 : -1;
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
                &background, 4) != 0) {
                const uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
                fprintf(stderr, "skin-chrome: margin pixel=%d,%d actual=%u,%u,%u,%u expected=%u,%u,%u,%u size=%d,%d scale=%d\n",
                    x, y, p[0], p[1], p[2], p[3], background.r, background.g, background.b, background.a,
                    fb->width, fb->height, g.scale_percent);
                return 0;
            }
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

static uint32_t wallpaper_hash(void)
{
    const desktop_art_t *art = desktop_art_current();
    uint32_t hash = 2166136261u;
    if (art == NULL || art->wallpaper == NULL || art->wallpaper->pixels == NULL) {
        ++failures;
        return 0;
    }
    for (size_t i = 0; i < (size_t)art->wallpaper->width * (size_t)art->wallpaper->height * 4; ++i)
        hash = (hash ^ art->wallpaper->pixels[i]) * 16777619u;
    return hash;
}

static void custom_wallpaper_palette(void)
{
    static char text[8192];
    static const char *const period[] = {"experience", "lion"};
    for (size_t skin = 0; skin < sizeof period / sizeof period[0]; ++skin) {
        rmgui_style_palette_t palette;
        rmgui_style_snapshot_t original, edited;
        uint32_t previous;
        if (rmgui_showcase_init(1180, 760, 100) != 0 ||
            rmgui_showcase_select_page(23) != 0 ||
            rmgui_showcase_select_skin(period[skin]) != 0 ||
            rmgui_showcase_select_scheme("gruvbox-dark") != 0 ||
            rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_GRUVBOX_DARK, &palette) != 0 ||
            rmgui_showcase_frame() != 0) {
            ++failures;
            rmgui_showcase_shutdown();
            return;
        }
        original = g.style;
        previous = wallpaper_hash();
        for (int replacement = 0; replacement < 3; ++replacement) {
            const sk_art_context_t *context;
            size_t length;
            uint32_t current;
            if (replacement == 0) {
                palette.base[9] = (rmgui_color_t){251, 23, 191, 255};
                palette.base[11] = (rmgui_color_t){19, 239, 241, 255};
            } else if (replacement == 1) {
                palette.base[9] = (rmgui_color_t){31, 61, 249, 255};
            } else {
                palette.base[11] = (rmgui_color_t){241, 41, 17, 255};
            }
            length = rmgui_style_palette_encode_kdl(&palette, text, sizeof text);
            if (length == 0 || length >= sizeof text ||
                rmgui_showcase_install_palette_text(text, length) != 0) {
                fprintf(stderr, "skin-chrome: custom Base16 palette installation failed skin=%s\n", period[skin]);
                ++failures;
                break;
            }
            context = skins_art_context(g.skin);
            if (context == NULL ||
                memcmp(&context->palette.decorative_string, &palette.base[11], sizeof(rmgui_color_t)) != 0 ||
                memcmp(&context->palette.decorative_number, &palette.base[9], sizeof(rmgui_color_t)) != 0 ||
                memcmp(&g.style, &original, sizeof original) != 0) {
                fprintf(stderr, "skin-chrome: staged custom Base16 slots lost or changed literal roles skin=%s replacement=%d\n",
                    period[skin], replacement);
                ++failures;
            }
            current = wallpaper_hash();
            if (skin == 0 && current == previous) {
                fprintf(stderr, "skin-chrome: new Vista wallpaper retained old Base16 palette replacement=%d\n", replacement);
                ++failures;
            }
            previous = current;
            edited = g.style;
            edited.colors.accent.r ^= 127;
            edited.colors.accent.b ^= 63;
            if (install_candidate(&edited) != 0) {
                ++failures;
                break;
            }
            context = skins_art_context(g.skin);
            if (context == NULL ||
                memcmp(&context->palette.accent, &edited.colors.accent, sizeof(rmgui_color_t)) != 0 ||
                memcmp(&context->palette.decorative_string, &palette.base[11], sizeof(rmgui_color_t)) != 0 ||
                memcmp(&context->palette.decorative_number, &palette.base[9], sizeof(rmgui_color_t)) != 0 ||
                memcmp(&g.style.colors, &edited.colors, sizeof edited.colors) != 0) {
                fprintf(stderr, "skin-chrome: role edit overlaid custom palette roles or dropped decorative slots skin=%s\n", period[skin]);
                ++failures;
            }
            if (install_candidate(&original) != 0) {
                ++failures;
                break;
            }
            if (wallpaper_hash() != previous) {
                fprintf(stderr, "skin-chrome: restored role tuple did not restore custom wallpaper skin=%s\n", period[skin]);
                ++failures;
            }
        }
        {
            rmgui_style_snapshot_t saved = g.style;
            uint32_t saved_wallpaper = wallpaper_hash();
            const char invalid[] = "not a palette";
            if (rmgui_showcase_install_palette_text(invalid, sizeof invalid - 1) == 0 ||
                memcmp(&saved, &g.style, sizeof saved) != 0 || wallpaper_hash() != saved_wallpaper) {
                fprintf(stderr, "skin-chrome: rejected palette changed published style/wallpaper skin=%s\n", period[skin]);
                ++failures;
            }
        }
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
            abs(2 * (window.title_label.y - window.frame.y) + window.title_label.h -
                (window.content.y - window.frame.y)) > 1) {
            fprintf(stderr, "skin-chrome: Tiger title is not centred in the visible title strip\n");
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

static int separator_gray(const rmgui_fb_t *fb, int x, int y)
{
    const uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
    return (54 * p[0] + 183 * p[1] + 19 * p[2]) / 256;
}

static void tiger_separator(const rmgui_fb_t *fb, rmgui_rect_t left,
                             rmgui_rect_t right, int selected, int unit)
{
    int seam = left.x + left.w, bad = seam != right.x;
    for (int y = left.y; y < left.y + left.h; ++y) {
        int a = separator_gray(fb, seam - 3 * unit, y);
        int b = separator_gray(fb, seam + 2 * unit, y);
        int l = separator_gray(fb, seam - 1, y);
        int r = separator_gray(fb, seam, y);
        int separator = l < r ? l : r, count = 0;
        for (int x = seam - unit; x < seam + unit; ++x) {
            const uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
            if (memcmp(p, &g.style.colors.background, 4) == 0) bad = 1;
            if (y < left.y + unit || y >= left.y + left.h - unit) continue;
            int value = separator_gray(fb, x, y), fill = x < seam ? a : b;
            if (selected ? value <= 150 : fill - value >= 10) ++count;
            else if (abs(value - fill) > 40) bad = 1;
        }
        if (y < left.y + unit || y >= left.y + left.h - unit) continue;
        if (separator >= a || separator >= b || count != unit ||
            (selected ? separator > 150 :
                a - separator < 10 || a - separator > 40 ||
                b - separator < 10 || b - separator > 40))
            bad = 1;
    }
    int y = left.y + left.h / 2;
    printf("TIGER_SEPARATOR scale=%d selected=%d fills=%d,%d seam=%d,%d verdict=%s\n",
        unit * 100, selected, separator_gray(fb, seam - 3 * unit, y),
        separator_gray(fb, seam + 2 * unit, y), separator_gray(fb, seam - 1, y),
        separator_gray(fb, seam, y), bad ? "FAIL" : "PASS");
    if (bad) {
        fprintf(stderr, "skin-chrome: Tiger seam must have one darker separator, "
            "selected <=150 or unselected 10..40 below both fills, without a second border\n");
        ++failures;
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
        for (i = 0; i < PANEL_TABS - 1; ++i)
            tiger_separator(fb, tabs[i], tabs[i + 1],
                (size_t)i == g.panel_tabs.selected || (size_t)(i + 1) == g.panel_tabs.selected, unit);
        for (i = 0; i < PANEL_TABS; ++i) {
            int x, background = 0;
            for (y = tabs[i].y + 2 * unit; y < tabs[i].y + tabs[i].h - 2 * unit; ++y)
                for (x = tabs[i].x + 4 * unit; x < tabs[i].x + tabs[i].w - 4 * unit; ++x) {
                    const uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
                    background += memcmp(p, &g.style.colors.background, 4) == 0;
                }
            const uint8_t *face = fb->pixels +
                ((size_t)(tabs[i].y + tabs[i].h / 2) * (size_t)fb->width +
                    (size_t)(tabs[i].x + 4 * unit)) * 4;
            rmgui_style_resolved_t selected;
            if (resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_SELECTED, &selected) != 0) {
                ++failures;
                continue;
            }
            rmgui_color_t ink = rmgui__skin_label_ink(&selected, RMGUI_SKIN_TARGET_TAB,
                i == 0 ? RMGUI_SKIN_PART_TAB_SEGMENT_FIRST :
                i == PANEL_TABS - 1 ? RMGUI_SKIN_PART_TAB_SEGMENT_LAST : RMGUI_SKIN_PART_FILL,
                RMGUI_STYLE_STATE_SELECTED);
            int luminance = (54 * face[0] + 183 * face[1] + 19 * face[2]) / 256;
            if (background || ((size_t)i == g.panel_tabs.selected &&
                (face[2] <= face[0] || face[2] <= face[1] || luminance < 175 || luminance > 215 ||
                    (54 * ink.r + 183 * ink.g + 19 * ink.b) / 256 > 80))) {
                fprintf(stderr, "skin-chrome: Aqua segment %d background=%d "
                    "fill=%u,%u,%u luminance=%d label-luminance=%d\n",
                    i, background, face[0], face[1], face[2], luminance,
                    (54 * ink.r + 183 * ink.g + 19 * ink.b) / 256);
                ++failures;
            }
        }
        rmgui_showcase_shutdown();
        rmgui_rect_t toolbar[5] = {{0}};
        if (rmgui_showcase_init(1180 * unit, 900 * unit, scale) != 0 ||
            rmgui_showcase_select_page(23) != 0 ||
            rmgui_showcase_select_skin("lion") != 0 ||
            rmgui_showcase_frame() != 0) {
            ++failures;
            return;
        }
        for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
            const char *line = rmgui_showcase_desktop_line(i), *rect = strstr(line, "rect=");
            int id;
            if (rect && sscanf(line, "shell_hit=%d ", &id) == 1 &&
                id >= 1000 && id <= 1004)
                (void)sscanf(rect + 5, "%d,%d,%d,%d", &toolbar[id - 1000].x,
                    &toolbar[id - 1000].y, &toolbar[id - 1000].w, &toolbar[id - 1000].h);
        }
        fb = rmgui_showcase_framebuffer();
        for (i = 0; i < 4; ++i) {
            if (i == 1) continue;
            if (toolbar[i].w <= 0 || toolbar[i + 1].w <= 0) {
                ++failures;
                continue;
            }
            tiger_separator(fb, toolbar[i], toolbar[i + 1], i == 2, unit);
        }
        rmgui_showcase_shutdown();
    }
}

static void aqua_reference_surfaces(void)
{
    int scale;
    settings_report_checkpoint(0);
    for (scale = 100; scale <= 300; scale += 100) {
        int unit = scale / 100, x, y, part;
        rmgui_fb_t surface = {0};
        rmgui_style_resolved_t rs;
        rmgui_window_frame_window_t window;
        showcase_chrome_spec_t spec = {SHOWCASE_CHROME_TIGER, scale, 0, 0, 0};
        rmgui_rect_t bounds = {0, 0, 600 * unit, 100 * unit};
        rmgui_target_t target;
        settings_report_checkpoint(1);
        if (rmgui_showcase_init(1180 * unit, 760 * unit, scale) != 0 ||
            rmgui_showcase_select_skin("lion") != 0 ||
            rmgui_showcase_select_scheme("aqua") != 0 ||
            rmgui_fb_alloc(&surface, bounds.w, bounds.h) != 0 ||
            resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &rs) != 0 ||
            showcase_chrome_arrange(&rs, &spec, bounds, 0, 0, 0, &window, NULL) != 0) {
            ++failures;
            settings_report_checkpoint(1);
            return;
        }
        target = rmgui_target_cpu(&surface);
        rmgui_fb_clear(&surface, (rmgui_color_t){0});
        showcase_rmgui_window_frame_paint(&target, 0, NULL, &rs, &window, bounds, NULL, NULL);
        for (y = 3 * unit; y < window.content.y - unit; ++y) {
            for (x = 12 * unit; x < bounds.w - 12 * unit; x += unit) {
                const uint8_t *p = surface.pixels +
                    ((size_t)y * (size_t)surface.width + (size_t)x) * 4;
                const uint8_t *previous = p - (size_t)surface.width * 4;
                if (abs((int)p[0] - previous[0]) > 8 ||
                    abs((int)p[1] - previous[1]) > 8 ||
                    abs((int)p[2] - previous[2]) > 8) {
                    fprintf(stderr, "skin-chrome: Aqua title has a second edge scale=%d pixel=%d,%d\n", scale, x, y);
                    ++failures;
                    break;
                }
            }
            if (x < bounds.w - 12 * unit) break;
        }
        for (part = RMGUI_SKIN_PART_CLOSE; part <= RMGUI_SKIN_PART_MAXIMIZE; ++part) {
            const rmgui_skin_binding_t *binding = &g.assets.binding;
            size_t i;
            int rim = 0, levels[256] = {0}, distinct = 0;
            for (i = 0; i < binding->count; ++i) {
                const rmgui_skin_bound_t *b = &binding->entries[i];
                const rmgui_skin_t *e = b->declaration;
                if (e->target != RMGUI_SKIN_TARGET_WINDOW || e->part != part ||
                    e->states != RMGUI_STYLE_STATE_INACTIVE || e->tier_percent != 100)
                    continue;
                for (y = 0; y < e->source.h; ++y) for (x = 0; x < e->source.w; ++x) {
                    const uint8_t *p = b->sheet->pixels +
                        ((size_t)(e->source.y + y) * (size_t)b->sheet->width + (size_t)(e->source.x + x)) * 4;
                    if (p[3] > 0 && p[3] < 255) { ++rim; levels[p[3]] = 1; }
                }
                for (x = 1; x < 255; ++x) distinct += levels[x];
                break;
            }
            if (rim < 24 || distinct < 6) {
                fprintf(stderr, "skin-chrome: Aqua 14px marble coverage rim=%d levels=%d\n", rim, distinct);
                ++failures;
            }
        }
        if (rmgui_showcase_select_page(23) != 0 || rmgui_showcase_frame() != 0 ||
            settings_view(1) != 0) {
            ++failures;
        } else {
            rmgui_rect_t tabs[SHOWCASE_TAB_CAPACITY];
            part_rects(ROLE_GROUP_TAB, SPEC_STATIC, tabs, SHOWCASE_TAB_CAPACITY);
            for (part = 0; (size_t)(part + 1) < g.group_tabs.count; ++part)
                if (tabs[part].x + tabs[part].w != tabs[part + 1].x) {
                    fprintf(stderr, "skin-chrome: Settings Aqua tabs have a layout gap scale=%d\n", scale);
                    ++failures;
                }
            for (part = 0; part < rmgui_showcase_hotspot_count(); ++part) {
                const char *line = rmgui_showcase_hotspot_line(part);
                const char *center = strstr(line, "center=");
                int cx, cy;
                if (strncmp(line, "hotspot=interface-tab ", 22) != 0 || !center ||
                    sscanf(center + 7, "%d,%d", &cx, &cy) != 2) continue;
                rmgui_showcase_pointer_move(cx, cy);
                if (rmgui_showcase_frame() != 0) ++failures;
                rmgui_showcase_pointer_button(cx, cy, 1);
                rmgui_showcase_pointer_button(cx, cy, 0);
                break;
            }
            if (rmgui_showcase_frame() != 0) ++failures;
            else {
                const rmgui_fb_t *fb = rmgui_showcase_framebuffer();
                rmgui_rect_t selected = tabs[g.group_tabs.count - 1];
                const uint8_t *p = fb->pixels +
                    ((size_t)(selected.y + selected.h - 3 * unit) * (size_t)fb->width +
                        (size_t)(selected.x + unit)) * 4;
                if (p[2] <= p[0] + 48 || p[2] <= p[1] + 20) {
                    fprintf(stderr, "skin-chrome: selected Settings segment has an uncoloured inner edge scale=%d rgb=%u,%u,%u\n",
                        scale, p[0], p[1], p[2]);
                    ++failures;
                }
            }
        }
        rmgui_fb_free(&surface);
        rmgui_showcase_shutdown();
    }
    settings_report_checkpoint(1);
}

/* The host's frame border and the skin's frame ring are one logical length
 * rounded on both sides; between the ring and the title or content no pixel
 * may stay unpainted at any scale, fractional ones included. */
static void frame_ring_meets_content(void)
{
    static const struct { const char *skin; showcase_chrome_kind_t kind; } cases[] = {
        {"experience", SHOWCASE_CHROME_VISTA}, {"lion", SHOWCASE_CHROME_TIGER}
    };
    static const int scales[] = {100, 110, 125, 130, 150, 175, 180, 200, 250};
    static const rmgui_color_t marker = {1, 2, 3, 255};
    size_t c, s;
    for (c = 0; c < sizeof cases / sizeof cases[0]; ++c)
        for (s = 0; s < sizeof scales / sizeof scales[0]; ++s) {
            int scale = scales[s], x, y, holes = 0;
            rmgui_fb_t surface = {0};
            rmgui_style_resolved_t rs;
            rmgui_window_frame_window_t w;
            showcase_chrome_spec_t spec = {cases[c].kind, scale, 0, 0, 0};
            rmgui_rect_t bounds = {0, 0, 400 * scale / 100, 200 * scale / 100};
            rmgui_target_t target;
            if (rmgui_showcase_init(1180 * scale / 100, 760 * scale / 100, scale) != 0 ||
                rmgui_showcase_select_skin(cases[c].skin) != 0 ||
                rmgui_fb_alloc(&surface, bounds.w, bounds.h) != 0 ||
                resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &rs) != 0 ||
                showcase_chrome_arrange(&rs, &spec, bounds, 0, 0, 0, &w, NULL) != 0) {
                fprintf(stderr, "skin-chrome: frame ring setup failed %s scale=%d: %s\n",
                    cases[c].skin, scale, rmgui_showcase_diagnostic());
                ++failures;
                rmgui_fb_free(&surface);
                rmgui_showcase_shutdown();
                continue;
            }
            target = rmgui_target_cpu(&surface);
            rmgui_fb_clear(&surface, marker);
            showcase_rmgui_window_frame_paint(&target, 0, NULL, &rs, &w, bounds, NULL, NULL);
            x = bounds.w / 3;
            for (y = 0; y < w.content.y; ++y)
                holes += memcmp(surface.pixels + ((size_t)y * (size_t)surface.width +
                    (size_t)x) * 4, &marker, 4) == 0;
            y = w.content.y + w.content.h / 2;
            for (x = 0; x < bounds.w; ++x)
                if (x < w.content.x || x >= w.content.x + w.content.w)
                    holes += memcmp(surface.pixels + ((size_t)y * (size_t)surface.width +
                        (size_t)x) * 4, &marker, 4) == 0;
            if (holes) {
                fprintf(stderr, "skin-chrome: %s frame leaves %d unpainted pixel(s) beside its "
                    "title or content at scale=%d\n", cases[c].skin, holes, scale);
                ++failures;
            }
            rmgui_fb_free(&surface);
            rmgui_showcase_shutdown();
        }
}

int main(int argc, char **argv)
{
    static const int pages[] = {0, 1, 5, 6, 9, 11, 14, 15, 23};
    size_t page;
    int settings, skin, scheme, other;
    if (argc == 2 && strcmp(argv[1], "--aqua-reference") == 0) {
        tiger_segment_dividers();
        aqua_reference_surfaces();
        return failures ? 1 : 0;
    }
    if (argc == 2 && strcmp(argv[1], "--frame-ring") == 0) {
        frame_ring_meets_content();
        return failures ? 1 : 0;
    }
    painted_label_ink();
    tiger_chrome();
    tiger_segment_dividers();
    aqua_reference_surfaces();
    frame_ring_meets_content();
    wallpaper_cache();
    custom_wallpaper_palette();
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
                    if (failures) return 1;
                }
        }
    if (failures) return 1;
    puts("skin-chrome: host regions respond across 7 skins x 5 schemes, 9 pages, Settings closed/open; painted label ink rejects unreadable signatures");
    return 0;
}
