/* Host chrome: compare the actual arranged regions, not a substitute scene. */
#include "../showcase/rmgui_showcase_internal.h"
#include <stdio.h>
#include <string.h>

#define SKINS 6
#define SCHEMES 4
#define REGIONS 512
static const char *const skins[SKINS] = {
    "none", "bevel-classic", "flat-hairline", "pixel-retro", "experience", "lion"
};
static const char *const schemes[SCHEMES] = {
    "default", "catppuccin-latte", "gruvbox-dark", "nord"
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
    case ROLE_PANEL: case ROLE_SETTINGS: case ROLE_CHOICE: case ROLE_CHOICE_OPTION:
    case ROLE_VAR_STEP: case ROLE_VAR_CYCLE: case ROLE_RESET: case ROLE_IMPORT:
    case ROLE_EXPORT: case ROLE_VAR_TRACK: case ROLE_SCROLLBAR:
        *art = 1;
        return 1;
    case ROLE_EXHIBIT:
        if (PAGES[g.page].kind == PAGE_KIND_CLASS && role->cell == 0) {
            *art = 1;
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

static void record(int skin, int scheme)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t index, count = 0;
    /* The margin is exclusively the BACKDROP target, never an exhibit. */
    regions[skin][scheme][count++] = (region_t){0, hash_rect((rmgui_rect_t){0, 0, 8, 760}), 1};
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

int main(void)
{
    static const int pages[] = {0, 1, 5, 6, 9, 11, 14, 15, 23};
    size_t page;
    int settings, skin, scheme, other;
    for (page = 0; page < sizeof pages / sizeof pages[0]; ++page)
        for (settings = 0; settings < 2; ++settings) {
            memset(counts, 0, sizeof counts);
            for (skin = 0; skin < SKINS; ++skin)
                for (scheme = 0; scheme < SCHEMES; ++scheme) {
                    rmgui_style_resolved_t selected, disabled;
                    if (rmgui_showcase_init(1180, 760, 100) != 0 ||
                        rmgui_showcase_select_page(pages[page]) != 0 ||
                        rmgui_showcase_select_scheme(schemes[scheme]) != 0 ||
                        rmgui_showcase_select_skin(skins[skin]) != 0 ||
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
    puts("skin-chrome: host regions respond across 6 skins x 4 schemes, 9 pages, Settings closed/open");
    return 0;
}
