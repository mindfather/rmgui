/* Tiger shell controls: Ctrl+Tab reveals/focuses the Dock; Left/Right traverse,
 * Up opens an entry menu, Enter activates, Escape leaves. Ctrl-click is the
 * Dock context gesture. Trash opens a local-view menu, never host deletion. */
#include "rmgui_showcase_desktop_shell.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

enum {
    TIGER_MENUS = 8, TIGER_FILES = 15, TIGER_SOURCES = 8, DOCK_ITEMS = 13,
    HIT_MENU = 10, HIT_MENU_ITEM = 100, HIT_DOCK = 200,
    HIT_DISK = 300, HIT_WINDOW = 1000,
    CONTROL_BACK = 0, CONTROL_FORWARD, CONTROL_ICONS, CONTROL_LIST,
    CONTROL_COLUMNS, CONTROL_ACTION, CONTROL_SEARCH, CONTROL_COLLAPSE,
    CONTROL_SOURCE = 10, CONTROL_FILE = 20, CONTROL_SCROLL = 40,
    CONTROL_TAB = 50, CONTROL_POPUP = 52, CONTROL_INSTRUMENT = 70,
    CONTROL_CHECK = 60, CONTROL_RADIO = 63, CONTROL_SLIDER = 65,
    CONTROL_CATEGORY = 80
};

static const char *const menu_names[TIGER_MENUS] = {
    "", "Finder", "File", "Edit", "View", "Go", "Window", "Help"
};
static const char *const source_names[TIGER_SOURCES] = {
    "Network", "Macintosh HD", "Desktop", "Applications", "Documents",
    "Music", "Pictures", "Trash"
};
static const desktop_icon_id_t source_icons[TIGER_SOURCES] = {
    DESKTOP_ICON_NETWORK, DESKTOP_ICON_DISK, DESKTOP_ICON_COMPUTER,
    DESKTOP_ICON_FINDER, DESKTOP_ICON_DOCUMENTS, DESKTOP_ICON_MUSIC,
    DESKTOP_ICON_PICTURES, DESKTOP_ICON_TRASH
};
static const desktop_shell_view_t source_views[TIGER_SOURCES] = {
    DESKTOP_VIEW_NETWORK, DESKTOP_VIEW_COMPUTER, DESKTOP_VIEW_HOME,
    DESKTOP_VIEW_HOME, DESKTOP_VIEW_DOCUMENTS, DESKTOP_VIEW_MUSIC,
    DESKTOP_VIEW_PICTURES, DESKTOP_VIEW_TRASH
};
static const char *const file_names[TIGER_FILES] = {
    "Finder", "Documents", "Pictures", "Music", "Computer", "Network",
    "Mail", "Browser", "Volume", "Notifications", "Diagnostics", "Settings",
    "Track Info", "Local Projects", "Trash"
};
static const desktop_icon_id_t file_icons[TIGER_FILES] = {
    DESKTOP_ICON_FINDER, DESKTOP_ICON_DOCUMENTS, DESKTOP_ICON_PICTURES,
    DESKTOP_ICON_MUSIC, DESKTOP_ICON_COMPUTER, DESKTOP_ICON_NETWORK,
    DESKTOP_ICON_MAIL, DESKTOP_ICON_BROWSER, DESKTOP_ICON_VOLUME,
    DESKTOP_ICON_NOTIFICATIONS, DESKTOP_ICON_DIAGNOSTICS,
    DESKTOP_ICON_SETTINGS, DESKTOP_ICON_MUSIC, DESKTOP_ICON_DOCUMENTS,
    DESKTOP_ICON_TRASH
};
static const char *const instruments[] = {
    "Electric Piano", "Grand Piano On Stage", "Grand Piano Punchy",
    "Grand Piano", "Smokey Clav", "Smooth Clav", "Swirling Electric Piano"
};
static const char *const categories[] = {
    "Bass", "Drum Kits", "Guitars", "Horns", "Mallets", "Organs",
    "Pianos and Keyboards"
};
static const int dock_windows[DOCK_ITEMS] = {0, 4, -1, -1, -1, -1, -1, 4, 1, 2, 3, -1, -1};
static const desktop_icon_id_t dock_icons[DOCK_ITEMS] = {
    DESKTOP_ICON_FINDER, DESKTOP_ICON_MUSIC, DESKTOP_ICON_MAIL,
    DESKTOP_ICON_BROWSER, DESKTOP_ICON_DOCUMENTS, DESKTOP_ICON_PICTURES,
    DESKTOP_ICON_COMPUTER, DESKTOP_ICON_VOLUME, DESKTOP_ICON_NOTIFICATIONS,
    DESKTOP_ICON_DIAGNOSTICS, DESKTOP_ICON_SETTINGS, DESKTOP_ICON_NETWORK, DESKTOP_ICON_TRASH
};
static rmgui_font_t app_font;
static unsigned app_font_generation;
static int app_font_ready;

static const char *const other_presets[6][7] = {
    {"Acoustic Bass", "Fingerstyle Bass", "Fretless Bass", "Picked Bass", "Deep Bass", "Synth Bass", "Upright Bass"},
    {"Studio Kit", "Live Kit", "Jazz Kit", "Brush Kit", "Electronic Kit", "Dance Kit", "Vintage Kit"},
    {"Acoustic Guitar", "Clean Guitar", "Bright Guitar", "Muted Guitar", "Crunch Guitar", "Lead Guitar", "Ambient Guitar"},
    {"French Horn", "Trumpet", "Trombone", "Saxophone", "Brass Ensemble", "Warm Brass", "Bright Brass"},
    {"Marimba", "Vibraphone", "Glockenspiel", "Xylophone", "Tubular Bells", "Celesta", "Music Box"},
    {"Classic Organ", "Jazz Organ", "Rock Organ", "Church Organ", "Warm Organ", "Rotary Organ", "Drawbar Organ"}
};
static const char *const master_presets[7] = {
    "Default Master", "Bright Mix", "Warm Mix", "Acoustic Mix", "Live Mix", "Dance Mix", "Soft Mix"
};

static struct {
    int initialized, menu, menu_row, popup, dock_menu, tab, instrument, category;
    int source, list, selected, focus, capture, pressed, keyboard_focus;
    unsigned checks;
    int radio, popup_choice;
    unsigned reports;
    char search[80];
    size_t search_length;
    desktop_shell_view_t history[16];
    int history_count, history_pos;
    rmgui_slider_t slider;
    rmgui_scroll_t files, track, sources;
    uint32_t dock_progress, dock_from, dock_to;
    uint64_t dock_started, outside_since, last_step;
    int outside, dock_moving;
} tiger;

static struct {
    rmgui_fb_t strip;
    rmgui_rect_t icons[DOCK_ITEMS];
    uint64_t generation, attempted_generation;
    int scale, attempted_scale;
} reflections;

static const char *preset_name(int row)
{
    return tiger.tab ? master_presets[row] :
        tiger.category == 6 ? instruments[row] : other_presets[tiger.category][row];
}

static int px(const desktop_shell_frame_t *f, int value)
{
    return rescale_px(value, 100, f->scale_percent);
}

static void prepare_reflections(const desktop_shell_frame_t *f)
{
    rmgui_fb_t candidate = {0};
    rmgui_rect_t sources[DOCK_ITEMS], icons[DOCK_ITEMS];
    int i, width = 0, height = px(f, 8);
    if (reflections.attempted_generation == f->art->generation &&
        reflections.attempted_scale == f->scale_percent) return;
    reflections.attempted_generation = f->art->generation;
    reflections.attempted_scale = f->scale_percent;
    if (!f->art->atlas || !f->art->atlas->pixels || height <= 0) return;
    for (i = 0; i < DOCK_ITEMS; ++i) {
        rmgui_rect_t src = desktop_art_icon(f->art, dock_icons[i],
            i == DOCK_ITEMS - 1 ? DESKTOP_ICON_SIZE_32 : DESKTOP_ICON_SIZE_48);
        if (src.x < 0 || src.y < 0 || src.w <= 0 ||
            src.w > px(f, i == DOCK_ITEMS - 1 ? 32 : 48) ||
            src.h < height || src.x > f->art->atlas->width - src.w ||
            src.y > f->art->atlas->height - src.h) return;
        sources[i] = src;
        icons[i] = (rmgui_rect_t){width, 0, src.w, height};
        width += src.w;
    }
    if (rmgui_fb_alloc(&candidate, width, height) != 0) {
        note_diagnostic("Tiger Dock reflection cache unavailable");
        return;
    }
    for (i = 0; i < DOCK_ITEMS; ++i) {
        int row, x;
        rmgui_rect_t src = sources[i];
        for (row = 0; row < height; ++row) {
            const uint8_t *source = f->art->atlas->pixels +
                ((size_t)(src.y + src.h - 1 - row) * (size_t)f->art->atlas->width + (size_t)src.x) * 4;
            uint8_t *destination = candidate.pixels +
                ((size_t)row * (size_t)width + (size_t)icons[i].x) * 4;
            for (x = 0; x < src.w; ++x) {
                destination[0] = source[0]; destination[1] = source[1]; destination[2] = source[2];
                destination[3] = (uint8_t)((unsigned)source[3] * 48u *
                    (unsigned)(height - row) / (255u * (unsigned)height));
                destination += 4; source += 4;
            }
        }
    }
    rmgui_fb_free(&reflections.strip);
    reflections.strip = candidate;
    memcpy(reflections.icons, icons, sizeof icons);
    reflections.generation = f->art->generation;
    reflections.scale = f->scale_percent;
}

static int contains(rmgui_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
           (int64_t)x < (int64_t)r.x + r.w && (int64_t)y < (int64_t)r.y + r.h;
}

static rmgui_rect_t union_rect(rmgui_rect_t a, rmgui_rect_t b)
{
    int right, bottom;
    if (a.w <= 0 || a.h <= 0) return b;
    if (b.w <= 0 || b.h <= 0) return a;
    right = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    bottom = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    if (b.x < a.x) a.x = b.x;
    if (b.y < a.y) a.y = b.y;
    a.w = right - a.x; a.h = bottom - a.y;
    return a;
}

static unsigned lightness(rmgui_color_t c)
{
    return (54u * c.r * c.r + 183u * c.g * c.g + 19u * c.b * c.b) / 256u;
}

static unsigned contrast(rmgui_color_t ink, rmgui_color_t face)
{
    unsigned a = lightness(ink), b = lightness(face);
    return ((a > b ? a : b) + 3251u) * 1024u / ((a > b ? b : a) + 3251u);
}

static rmgui_color_t selected_ink(const desktop_shell_frame_t *f)
{
    const sk_material_palette_t *p = &f->skin->palette;
    rmgui_color_t light = lightness(p->background) > lightness(p->foreground) ?
        p->background : p->foreground;
    if (contrast(light, p->focus) >= 3u * 1024u) return light;
    return contrast(p->foreground, p->focus) >= contrast(p->background, p->focus) ?
        p->foreground : p->background;
}

static rmgui_rect_t inset_rect(rmgui_rect_t r, int pad)
{
    r.x += pad; r.y += pad; r.w -= 2 * pad; r.h -= 2 * pad;
    if (r.w < 0) r.w = 0;
    if (r.h < 0) r.h = 0;
    return r;
}

static rmgui_color_t blend(rmgui_color_t a, rmgui_color_t b, unsigned weight)
{
    a.r = (uint8_t)(((256u - weight) * a.r + weight * b.r) / 256u);
    a.g = (uint8_t)(((256u - weight) * a.g + weight * b.g) / 256u);
    a.b = (uint8_t)(((256u - weight) * a.b + weight * b.b) / 256u);
    a.a = UINT8_MAX;
    return a;
}

static rmgui_color_t chrome(const desktop_shell_frame_t *f, desktop_chrome_role_t role)
{
    return f->art->chrome[role];
}

static void fill(rmgui_target_t *target, int prepare, rmgui_rect_t r,
                 rmgui_rect_t clip, rmgui_color_t color)
{
    r = rmgui_rect_intersect(r, clip);
    if (r.w > 0 && r.h > 0)
        showcase_rmgui_draw_fill_rect(target, prepare, r, color);
}

static void rounded(rmgui_target_t *target, int prepare, rmgui_rect_t r, int radius,
                      rmgui_rect_t clip, rmgui_color_t color)
{
    if (desktop_shell_round_fill(target, prepare, r, radius, clip, color) < 0)
        note_diagnostic("Tiger rounded surface refused");
}

static void text(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                 rmgui_rect_t r, rmgui_rect_t clip, const char *s,
                 rmgui_color_t ink)
{
    int size = px(f, 13);
    int h = rmgui_font_line_height(size);
    showcase_rmgui_paint_text(target, prepare, &g.font, r, clip, r.x,
        r.y + (r.h - h) / 2, s, strlen(s), size, ink);
}

static void centred(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                     rmgui_rect_t r, rmgui_rect_t clip, const char *s,
                     rmgui_color_t ink)
{
    int width = rmgui_font_measure(&g.font, s, strlen(s), px(f, 13));
    if (width < r.w) { r.x += (r.w - width) / 2; r.w = width; }
    text(target, prepare, f, r, clip, s, ink);
}

static void image(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                  rmgui_rect_t src, rmgui_rect_t dst, rmgui_rect_t clip)
{
    const rmgui_color_t identity = {UINT8_MAX, UINT8_MAX, UINT8_MAX, UINT8_MAX};
    if (!desktop_art_pin_atlas(target, prepare, f->art)) return;
    showcase_rmgui_fb_composite(target, prepare, f->art->atlas, src, dst, clip, identity);
}

static void icon(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                 desktop_icon_id_t id, desktop_icon_size_t size,
                 int x, int y, rmgui_rect_t clip)
{
    rmgui_rect_t dst = {x, y, px(f, (int)size), px(f, (int)size)};
    image(target, prepare, f, desktop_art_icon(f->art, id, size), dst, clip);
}

static int hit_id(int window, int control)
{
    return HIT_WINDOW + window * 100 + control;
}

static int add_hit(desktop_shell_layout_t *l, int id, int window, int item,
                    desktop_shell_hit_kind_t kind, rmgui_rect_t r, int disabled)
{
    desktop_shell_hit_t *h;
    if (r.w <= 0 || r.h <= 0) return 0;
    if (l->hit_count == DESKTOP_SHELL_MAX_HITS) return -1;
    h = &l->hits[l->hit_count++];
    *h = (desktop_shell_hit_t){id, window, item, kind, r, (uint8_t)disabled};
    return 0;
}

static const desktop_shell_hit_t *find_hit(const desktop_shell_layout_t *l, int id)
{
    size_t i;
    for (i = 0; i < l->hit_count; ++i)
        if (l->hits[i].id == id) return &l->hits[i];
    return NULL;
}

static void paint_focus(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                         const desktop_shell_layout_t *l, int window, rmgui_rect_t clip)
{
    const desktop_shell_hit_t *h = find_hit(l, tiger.focus);
    rmgui_rect_t r;
    if (!tiger.keyboard_focus || !h || h->window_id != window ||
        (h->kind != DESKTOP_HIT_CONTENT_ITEM && h->kind != DESKTOP_HIT_SOURCE_ROW)) return;
    r = inset_rect(h->rect, px(f, 1));
    if (r.w <= 0 || r.h <= 0) return;
    fill(target, prepare, (rmgui_rect_t){r.x, r.y, r.w, 1}, clip, f->skin->palette.focus);
    fill(target, prepare, (rmgui_rect_t){r.x, r.y + r.h - 1, r.w, 1}, clip, f->skin->palette.focus);
    fill(target, prepare, (rmgui_rect_t){r.x, r.y + 1, 1, r.h - 2}, clip, f->skin->palette.focus);
    fill(target, prepare, (rmgui_rect_t){r.x + r.w - 1, r.y + 1, 1, r.h - 2}, clip, f->skin->palette.focus);
}

static int front_window(const desktop_shell_frame_t *f, int x, int y)
{
    size_t k = f->window_count;
    while (k > 0) {
        int id = f->z_order[--k];
        if (f->windows[id].state == DESKTOP_WINDOW_OPEN &&
            contains(f->windows[id].chrome.frame, x, y)) return id;
    }
    return -1;
}

static const desktop_shell_hit_t *hit_at(const desktop_shell_frame_t *f,
                                         const desktop_shell_layout_t *l, int x, int y)
{
    size_t i = l->hit_count;
    int front = front_window(f, x, y);
    while (i > 0) {
        const desktop_shell_hit_t *h = &l->hits[--i];
        if (!contains(h->rect, x, y)) continue;
        if (h->window_id >= 0 && h->window_id != front) continue;
        if (h->kind == DESKTOP_HIT_DESKTOP_ICON && front >= 0) continue;
        return h;
    }
    return NULL;
}

static rmgui_style_states_t hit_states(const desktop_shell_frame_t *f,
                                       const desktop_shell_hit_t *h, int selected)
{
    rmgui_style_states_t states = selected ? GS : 0;
    if (h == NULL) return states;
    if (h->disabled) return states | GD;
    if (tiger.focus == h->id) states |= GF;
    if (f->pointer_inside && contains(h->rect, f->pointer_x, f->pointer_y))
        states |= tiger.pressed == h->id ? GP : GH;
    return states;
}
rmgui_style_states_t desktop_tiger_hit_state(const desktop_shell_frame_t *f,
                                            const desktop_shell_hit_t *h)
{
    rmgui_style_states_t states = hit_states(f, h, 0);
    if (tiger.keyboard_focus && tiger.focus == h->id) states |= 1u << 16;
    if (f->focus_item == h->id) states |= 1u << 24;
    if (h->kind == DESKTOP_HIT_DOCK && h->item >= 0 && h->item < DOCK_ITEMS &&
        dock_windows[h->item] >= 0)
        states |= (unsigned)f->windows[dock_windows[h->item]].state << 20;
    if (h->kind == DESKTOP_HIT_SOURCE_ROW &&
        (!f->pointer_inside || front_window(f, f->pointer_x, f->pointer_y) != h->window_id))
        states &= (rmgui_style_states_t)~RMGUI_STYLE_STATE_HOVER;
    if (h->window_id >= 0 && h->item >= CONTROL_SCROLL && h->item <= CONTROL_SCROLL + 2) {
        const rmgui_scroll_t *scroll = h->window_id == 4 ? &tiger.track :
            h->item == CONTROL_SCROLL + 2 ? &tiger.sources : &tiger.files;
        const rmgui_scroll_bar_t *bar = h->item == CONTROL_SCROLL + 1 ?
            &scroll->horizontal : &scroll->vertical;
        states |= (unsigned)bar->hover << 8 | (unsigned)bar->pressed << 12;
    }
    return states;
}

uint64_t desktop_tiger_client_key(int id)
{
    uint64_t key = 14695981039346656037ull;
#define CLIENT_KEY(value) key = (key ^ (uint64_t)(value)) * 1099511628211ull
    if (id == 0) {
        CLIENT_KEY(tiger.source); CLIENT_KEY(tiger.list); CLIENT_KEY(tiger.selected);
        CLIENT_KEY(tiger.files.offset_x); CLIENT_KEY(tiger.files.offset_y);
        CLIENT_KEY(tiger.sources.offset_y);
        for (size_t i = 0; i < sizeof tiger.search; ++i) { CLIENT_KEY((unsigned char)tiger.search[i]); }
    } else if (id == 4) {
        CLIENT_KEY(tiger.tab); CLIENT_KEY(tiger.popup); CLIENT_KEY(tiger.instrument);
        CLIENT_KEY(tiger.category); CLIENT_KEY(tiger.checks); CLIENT_KEY(tiger.radio);
        CLIENT_KEY(tiger.popup_choice); CLIENT_KEY(tiger.slider.value);
        CLIENT_KEY(tiger.track.offset_y);
    } else if (id == 2) {
        CLIENT_KEY(tiger.reports);
    }
#undef CLIENT_KEY
    return key;
}


static rmgui_rect_t dock_rect(const desktop_shell_frame_t *f, uint32_t progress)
{
    int width = px(f, DOCK_ITEMS * 56), height = px(f, 71);
    rmgui_rect_t r;
    if (width > f->desktop.w - px(f, 8)) width = f->desktop.w - px(f, 8);
    r = (rmgui_rect_t){f->desktop.x + (f->desktop.w - width) / 2,
        f->desktop.y + f->desktop.h - px(f, 2) -
        (int)((int64_t)(height - px(f, 2)) * progress / 65536), width, height};
    return r;
}

static const char *active_app(const desktop_shell_frame_t *f)
{
    size_t i = f->window_count;
    while (i > 0) {
        int id = f->z_order[--i];
        if (f->windows[id].active)
            return id == 4 ? "GarageBand" : f->windows[id].title;
    }
    return "Finder";
}

static int menu_count(int menu)
{
    static const int counts[TIGER_MENUS] = {7, 3, 4, 3, 3, 7, 7, 2};
    return menu >= 0 && menu < TIGER_MENUS ? counts[menu] : 0;
}

static int overlay_open(void)
{
    return tiger.menu >= 0 || tiger.popup || tiger.dock_menu >= 0;
}

static int overlay_rows(void)
{
    if (tiger.menu >= 0) return menu_count(tiger.menu);
    if (tiger.dock_menu >= 0) {
        int id = dock_windows[tiger.dock_menu];
        return id >= 0 && id != 3 ? 3 : 1;
    }
    return tiger.popup ? 3 : 0;
}

static const char *menu_label(int menu, int row)
{
    static const char *const labels[TIGER_MENUS][7] = {
        {"About This Desktop", "Finder", "Track Info", "Notifications", "Diagnostics", "System Preferences...", "Hide Dock"},
        {"About This Application", "Preferences...", "Hide Application"},
        {"New Finder Window", "Open Selected Item", "Close Window", "Preferences..."},
        {"Select First Item", "Clear Search", "Find..."},
        {"as Icons", "as List", "Show / Hide Toolbar"},
        {"Computer", "Home", "Documents", "Music", "Pictures", "Network", "Trash"},
        {"Minimize", "Finder", "Track Info", "Notifications", "Diagnostics", "Settings", "Show Finder"},
        {"RMGui Desktop Simulation", "Open Diagnostics"}
    };
    return menu >= 0 && menu < TIGER_MENUS && row >= 0 && row < menu_count(menu) ?
        labels[menu][row] : "";
}

static void start(void)
{
    if (tiger.initialized) return;
    desktop_tiger_reset();
}

void desktop_tiger_reset(void)
{
    rmgui_fb_free(&reflections.strip);
    memset(&reflections, 0, sizeof reflections);
    rmgui_font_fini(&app_font);
    app_font_ready = 0;
    memset(&tiger, 0, sizeof tiger);
    tiger.initialized = 1;
    tiger.menu = tiger.dock_menu = tiger.menu_row = tiger.focus = tiger.capture = tiger.pressed = -1;
    tiger.selected = -1;
    tiger.source = 3;
    tiger.instrument = 3;
    tiger.category = 6;
    tiger.checks = 6;
    tiger.slider = (rmgui_slider_t){0, 100, 38, 0, 0};
    tiger.files.axes = RMGUI_SCROLL_AXES_BOTH;
    tiger.files.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
    tiger.track.axes = tiger.sources.axes = RMGUI_SCROLL_AXES_Y;
    tiger.track.scrollbar = tiger.sources.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    tiger.history[0] = DESKTOP_VIEW_HOME;
    tiger.history_count = 1;
}

static int matches(const char *name)
{
    size_t i, j, n = strlen(name);
    if (tiger.search_length == 0) return 1;
    for (i = 0; i + tiger.search_length <= n; ++i) {
        for (j = 0; j < tiger.search_length; ++j) {
            unsigned a = (unsigned char)name[i + j], b = (unsigned char)tiger.search[j];
            if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
            if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
            if (a != b) break;
        }
        if (j == tiger.search_length) return 1;
    }
    return 0;
}

static int file_visible(int item)
{
    int visible;
    switch (tiger.source) {
    case 0: visible = item == 5 || item == 6 || item == 7; break;
    case 1: visible = item == 0 || item == 4 || item == 14; break;
    case 2: visible = item == 0 || item == 11 || item == 13; break;
    case 4: visible = item == 1 || item == 13; break;
    case 5: visible = item == 3 || item == 12; break;
    case 6: visible = item == 2; break;
    case 7: visible = item == 14; break;
    default: visible = 1; break;
    }
    return visible && matches(file_names[item]);
}

static int visible_files(void)
{
    int i, count = 0;
    for (i = 0; i < TIGER_FILES; ++i) count += file_visible(i);
    return count;
}

static rmgui_rect_t file_area(const desktop_shell_frame_t *f,
                               const desktop_shell_layout_t *l)
{
    rmgui_rect_t r = l->client[0];
    int side = px(f, 132);
    if (side > r.w / 2) side = r.w / 2;
    r.x += side + px(f, 8); r.w -= side + px(f, 8);
    return r;
}

static int arrange_finder(const desktop_shell_frame_t *f, desktop_shell_layout_t *l)
{
    const desktop_shell_window_t *w = &f->windows[0];
    rmgui_rect_t r = w->chrome.content, bar, files, viewport;
    int i, x, y, side, count = 0, cols, cell_w, cell_h;
    l->status[0] = (rmgui_rect_t){r.x, r.y + r.h - px(f, 23), r.w, px(f, 23)};
    r.h -= px(f, 23);
    if (w->toolbar_visible) {
        l->toolbar[0] = (rmgui_rect_t){r.x, r.y, r.w, px(f, 29)};
        r.y += px(f, 29); r.h -= px(f, 29);
    }
    if (r.w < px(f, 180) || r.h < px(f, 50)) return -1;
    l->client[0] = r;
    l->collapse[0] = (rmgui_rect_t){w->chrome.frame.x + w->chrome.frame.w - px(f, 28),
        w->chrome.title.y + (w->chrome.title.h - px(f, 10)) / 2, px(f, 20), px(f, 10)};
    if (add_hit(l, hit_id(0, CONTROL_COLLAPSE), 0, CONTROL_COLLAPSE,
        DESKTOP_HIT_COLLAPSE, l->collapse[0], 0) != 0) return -1;
    bar = l->toolbar[0];
    if (bar.h > 0) {
        static const int widths[] = {27, 26, 27, 27, 27, 46};
        x = w->chrome.frame.x + px(f, 9);
        y = bar.y;
        for (i = 0; i < 6; ++i) {
            rmgui_rect_t control = {x, y, px(f, widths[i]), px(f, 23)};
            if (i == 5 && x + control.w + px(f, 128) > bar.x + bar.w) continue;
            if (add_hit(l, hit_id(0, i), 0, i, DESKTOP_HIT_TOOLBAR, control,
                (i == CONTROL_BACK && tiger.history_pos == 0) ||
                (i == CONTROL_FORWARD && tiger.history_pos + 1 == tiger.history_count)) != 0) return -1;
            x += control.w;
            if (i == 1 || i == 4 || i == 5) x += px(f, 7);
        }
        r = (rmgui_rect_t){x, y, bar.x + bar.w - x - px(f, 4), px(f, 22)};
        if (r.w > px(f, 240)) { r.x += r.w - px(f, 240); r.w = px(f, 240); }
        if (r.w >= px(f, 40) && add_hit(l, hit_id(0, CONTROL_SEARCH), 0,
            CONTROL_SEARCH, DESKTOP_HIT_SEARCH, r, 0) != 0) return -1;
    }
    r = l->client[0];
    side = px(f, 132); if (side > r.w / 2) side = r.w / 2;
    tiger.sources.scale_percent = f->scale_percent;
    tiger.sources.style = &g.style;
    viewport = (rmgui_rect_t){r.x, r.y, side, r.h};
    rmgui_scroll_layout(&tiger.sources, side, px(f, 8 * 32 + 8), viewport);
    viewport.w = tiger.sources.viewport_w;
    for (i = 0; i < TIGER_SOURCES; ++i) {
        rmgui_rect_t row = {r.x, r.y + px(f, i * 32 + (i > 1 ? 8 : 0)) - tiger.sources.offset_y,
            tiger.sources.viewport_w, px(f, 32)};
        row = rmgui_rect_intersect(row, viewport);
        if (add_hit(l, hit_id(0, CONTROL_SOURCE + i), 0, CONTROL_SOURCE + i,
            DESKTOP_HIT_SOURCE_ROW, row, 0) != 0) return -1;
    }
    if (tiger.sources.vertical.track.w > 0 &&
        add_hit(l, hit_id(0, CONTROL_SCROLL + 2), 0, CONTROL_SCROLL + 2, DESKTOP_HIT_CONTENT_ITEM,
            (rmgui_rect_t){viewport.x + viewport.w, viewport.y, side - viewport.w, viewport.h}, 0) != 0) return -1;
    files = file_area(f, l);
    tiger.files.scale_percent = f->scale_percent;
    tiger.files.style = &g.style;
    cols = tiger.list ? 1 : 3;
    cell_w = (files.w - px(f, 15)) / cols;
    if (cell_w < px(f, tiger.list ? 180 : 126)) cell_w = px(f, tiger.list ? 180 : 126);
    cell_h = px(f, tiger.list ? 28 : 94);
    rmgui_scroll_layout(&tiger.files, cols * cell_w,
        ((visible_files() + cols - 1) / cols) * cell_h + px(f, 8), files);
    viewport = (rmgui_rect_t){files.x, files.y, tiger.files.viewport_w, tiger.files.viewport_h};
    for (i = 0; i < TIGER_FILES; ++i) {
        rmgui_rect_t item;
        if (!file_visible(i)) continue;
        item = (rmgui_rect_t){files.x + count % cols * cell_w - tiger.files.offset_x,
            files.y + count / cols * cell_h - tiger.files.offset_y, cell_w, cell_h};
        item = rmgui_rect_intersect(item, viewport);
        if (add_hit(l, hit_id(0, CONTROL_FILE + i), 0, CONTROL_FILE + i,
            DESKTOP_HIT_CONTENT_ITEM, item, 0) != 0) return -1;
        ++count;
    }
    if (add_hit(l, hit_id(0, CONTROL_SCROLL), 0, CONTROL_SCROLL, DESKTOP_HIT_CONTENT_ITEM,
        (rmgui_rect_t){files.x + tiger.files.viewport_w, files.y,
            files.w - tiger.files.viewport_w, files.h}, 0) != 0 ||
        add_hit(l, hit_id(0, CONTROL_SCROLL + 1), 0, CONTROL_SCROLL + 1,
            DESKTOP_HIT_CONTENT_ITEM, (rmgui_rect_t){files.x, files.y + tiger.files.viewport_h,
                tiger.files.viewport_w, files.h - tiger.files.viewport_h}, 0) != 0) return -1;
    return 0;
}

static int arrange_track(const desktop_shell_frame_t *f, desktop_shell_layout_t *l)
{
    rmgui_rect_t c = l->client[4], r;
    size_t first = l->hit_count, index;
    int x, y, i, list_h, natural_h = c.h > px(f, 285) ? c.h : px(f, 285);
    tiger.track.scale_percent = f->scale_percent;
    tiger.track.style = &g.style;
    rmgui_scroll_layout(&tiger.track, c.w, natural_h, c);
    c.w = tiger.track.viewport_w;
    c.y -= tiger.track.offset_y; c.h = natural_h;
    x = c.x + (c.w - px(f, 221)) / 2; y = c.y + px(f, 8);
    list_h = c.h - px(f, 208);
    if (list_h > px(f, 126)) list_h = px(f, 126);
    if (list_h < px(f, 77)) list_h = px(f, 77);
    if (c.w < px(f, 225) || c.h < px(f, 50)) return -1;
    for (i = 0; i < 2; ++i) {
        r = (rmgui_rect_t){x + px(f, i ? 130 : 0), y, px(f, i ? 91 : 130), px(f, 18)};
        if (add_hit(l, hit_id(4, CONTROL_TAB + i), 4, CONTROL_TAB + i,
            DESKTOP_HIT_TOOLBAR, r, 0) != 0) return -1;
    }
    r = (rmgui_rect_t){x, y + px(f, 26), px(f, 221), px(f, 18)};
    if (add_hit(l, hit_id(4, CONTROL_POPUP), 4, CONTROL_POPUP,
        DESKTOP_HIT_TOOLBAR, r, 0) != 0) return -1;
    y += px(f, 52) + list_h + px(f, 8);
    for (i = 0; i < 3; ++i) {
        r = (rmgui_rect_t){c.x + px(f, 16), y + px(f, 22 * i), px(f, 100), px(f, 18)};
        if (add_hit(l, hit_id(4, CONTROL_CHECK + i), 4, CONTROL_CHECK + i,
            DESKTOP_HIT_CONTENT_ITEM, r, 0) != 0) return -1;
    }
    for (i = 0; i < 2; ++i) {
        r = (rmgui_rect_t){c.x + c.w / 2, y + px(f, i * 22), c.w / 2 - px(f, 12), px(f, 18)};
        if (add_hit(l, hit_id(4, CONTROL_RADIO + i), 4, CONTROL_RADIO + i,
            DESKTOP_HIT_CONTENT_ITEM, r, 0) != 0) return -1;
    }
    r = (rmgui_rect_t){c.x + px(f, 88), y + px(f, 70), c.w - px(f, 104), px(f, 16)};
    if (add_hit(l, hit_id(4, CONTROL_SLIDER), 4, CONTROL_SLIDER,
        DESKTOP_HIT_CONTENT_ITEM, r, 0) != 0) return -1;
    for (i = 0; i < 7; ++i) {
        int height = list_h / 7;
        r = (rmgui_rect_t){c.x + c.w / 2, c.y + px(f, 60) + i * height,
            c.w / 2 - px(f, 10), height};
        if (add_hit(l, hit_id(4, CONTROL_INSTRUMENT + i), 4, CONTROL_INSTRUMENT + i,
            DESKTOP_HIT_SOURCE_ROW, r, 0) != 0) return -1;
        r = (rmgui_rect_t){c.x + px(f, 12), c.y + px(f, 60) + i * height,
            c.w / 2 - px(f, 14), height};
        if (add_hit(l, hit_id(4, CONTROL_CATEGORY + i), 4, CONTROL_CATEGORY + i,
            DESKTOP_HIT_SOURCE_ROW, r, 0) != 0) return -1;
    }
    r = l->client[4]; r.w = tiger.track.viewport_w; r.h = tiger.track.viewport_h;
    for (index = first; index < l->hit_count; ++index)
        l->hits[index].rect = rmgui_rect_intersect(l->hits[index].rect, r);
    if (tiger.track.vertical.track.w > 0 &&
        add_hit(l, hit_id(4, CONTROL_SCROLL), 4, CONTROL_SCROLL, DESKTOP_HIT_CONTENT_ITEM,
            (rmgui_rect_t){r.x + r.w, r.y, l->client[4].w - r.w, r.h}, 0) != 0) return -1;
    return 0;
}

int desktop_tiger_arrange(const desktop_shell_frame_t *f, desktop_shell_layout_t *out)
{
    static desktop_shell_layout_t l;
    int i, x, width;
    size_t k;
    if (!f || !out || !f->art || !f->skin || f->scale_percent < 1 ||
        f->scale_percent > 400 || f->window_count > DESKTOP_SHELL_MAX_WINDOWS ||
        f->desktop.w < px(f, 480) || f->desktop.h < px(f, 230) ||
        (int64_t)f->desktop.x + f->desktop.w > INT_MAX ||
        (int64_t)f->desktop.y + f->desktop.h > INT_MAX) return -1;
    start();
    if (!app_font_ready || app_font_generation != g.font_generation) {
        size_t length = 0;
        const unsigned char *bytes = class_font_bytes(g.interface_class, FONT_VARIANT_BOLD, &length);
        if (!bytes) return -1;
        rmgui_font_fini(&app_font);
        app_font_ready = 0;
        if (rmgui_font_init(&app_font, bytes, length) != 0) return -1;
        app_font_generation = g.font_generation;
        app_font_ready = 1;
    }
    prepare_reflections(f);
    memset(&l, 0, sizeof l);
    l.menu_bar = (rmgui_rect_t){f->desktop.x, f->desktop.y, f->desktop.w, px(f, 22)};
    l.work_area = (rmgui_rect_t){f->desktop.x, f->desktop.y + px(f, 22),
        f->desktop.w, f->desktop.h - px(f, 22) - px(f, 71)};
    l.dock = dock_rect(f, tiger.dock_progress);
    for (k = 0; k < f->window_count; ++k) {
        int id = f->z_order[k];
        if (id < 0 || id >= (int)f->window_count) return -1;
        if (f->windows[id].state != DESKTOP_WINDOW_OPEN) continue;
        l.client[id] = f->windows[id].chrome.content;
        if (id == 0 && arrange_finder(f, &l) != 0) return -1;
        if (id == 4 && arrange_track(f, &l) != 0) return -1;
        if (id == 1 || id == 2 || id == 3) {
            rmgui_rect_t r = l.client[id];
            r.x += px(f, 16); r.y += px(f, 88); r.w -= px(f, 32); r.h = px(f, 22);
            if (add_hit(&l, hit_id(id, 0), id, 0, DESKTOP_HIT_CONTENT_ITEM, r,
                id == 1 && taskbar_notification_count() == 0) != 0) return -1;
        }
    }
    if (add_hit(&l, HIT_DISK, -1, 0, DESKTOP_HIT_DESKTOP_ICON,
        (rmgui_rect_t){f->desktop.x + f->desktop.w - px(f, 86),
            l.menu_bar.y + l.menu_bar.h + px(f, 32), px(f, 88), px(f, 70)}, 0) != 0) return -1;
    x = l.menu_bar.x + px(f, 8);
    for (i = 0; i < TIGER_MENUS; ++i) {
        const char *name = i == 1 ? active_app(f) : menu_names[i];
        width = i == 0 ? px(f, 38) : rmgui_font_measure(i == 1 ? &app_font : &g.font,
            name, strlen(name), px(f, 13)) + px(f, 16);
        if (add_hit(&l, HIT_MENU + i, -1, i, DESKTOP_HIT_MENU,
            (rmgui_rect_t){x, l.menu_bar.y, width, l.menu_bar.h}, 0) != 0) return -1;
        x += width;
    }
    if (tiger.dock_progress > 0) {
        int step = (l.dock.w - px(f, 56)) / (DOCK_ITEMS - 1);
        for (i = 0; i < DOCK_ITEMS; ++i) {
            rmgui_rect_t r = {l.dock.x + px(f, 8) + i * step + (i == DOCK_ITEMS - 1 ? px(f, 8) : 0),
                l.dock.y + px(f, 6), px(f, i == DOCK_ITEMS - 1 ? 32 : 48), px(f, 58)};
            r = rmgui_rect_intersect(r, f->desktop);
            if (add_hit(&l, HIT_DOCK + i, -1, i, DESKTOP_HIT_DOCK, r, 0) != 0) return -1;
        }
    }
    if (tiger.menu >= 0) {
        const desktop_shell_hit_t *h = find_hit(&l, HIT_MENU + tiger.menu);
        l.menu = (rmgui_rect_t){h->rect.x, l.menu_bar.y + l.menu_bar.h,
            px(f, 232), px(f, menu_count(tiger.menu) * 23 + 8)};
        if (l.menu.x + l.menu.w > f->desktop.x + f->desktop.w)
            l.menu.x = f->desktop.x + f->desktop.w - l.menu.w;
        for (i = 0; i < menu_count(tiger.menu); ++i)
            if (add_hit(&l, HIT_MENU_ITEM + i, -1, i, DESKTOP_HIT_MENU_ITEM,
                (rmgui_rect_t){l.menu.x + px(f, 1), l.menu.y + px(f, 4 + i * 23),
                    l.menu.w - px(f, 2), px(f, 23)}, 0) != 0) return -1;
    } else if (tiger.popup && f->windows[4].state == DESKTOP_WINDOW_OPEN) {
        const desktop_shell_hit_t *h = find_hit(&l, hit_id(4, CONTROL_POPUP));
        l.menu = (rmgui_rect_t){h->rect.x, h->rect.y + h->rect.h, h->rect.w, px(f, 77)};
        for (i = 0; i < 3; ++i)
            if (add_hit(&l, HIT_MENU_ITEM + i, -1, i, DESKTOP_HIT_MENU_ITEM,
                (rmgui_rect_t){l.menu.x + px(f, 1), l.menu.y + px(f, 4 + i * 23),
                    l.menu.w - px(f, 2), px(f, 23)}, 0) != 0) return -1;
    } else if (tiger.dock_menu >= 0) {
        int item = tiger.dock_menu, id = dock_windows[item], rows = overlay_rows();
        int step = (l.dock.w - px(f, 56)) / (DOCK_ITEMS - 1);
        l.menu = (rmgui_rect_t){l.dock.x + px(f, 8) + item * step,
            l.dock.y - px(f, rows * 23 + 12), px(f, 180), px(f, rows * 23 + 8)};
        if (l.menu.x + l.menu.w > f->desktop.x + f->desktop.w)
            l.menu.x = f->desktop.x + f->desktop.w - l.menu.w;
        if (l.menu.y < l.work_area.y) l.menu.y = l.work_area.y;
        for (i = 0; i < rows; ++i) {
            int disabled = id >= 0 && ((i == 1 && f->windows[id].state != DESKTOP_WINDOW_OPEN) ||
                (i == 2 && f->windows[id].state == DESKTOP_WINDOW_CLOSED));
            if (add_hit(&l, HIT_MENU_ITEM + i, -1, i, DESKTOP_HIT_MENU_ITEM,
                (rmgui_rect_t){l.menu.x + px(f, 1), l.menu.y + px(f, 4 + i * 23),
                    l.menu.w - px(f, 2), px(f, 23)}, disabled) != 0) return -1;
        }
    }
    *out = l;
    return 0;
}

static void selection(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                       rmgui_rect_t r, rmgui_rect_t clip, int inactive)
{
    rmgui_style_resolved_t rs;
    if (inactive) {
        fill(target, prepare, r, clip, blend(f->skin->palette.background, f->skin->palette.border, 144));
        return;
    }
    if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, GS, &rs) == 0)
        showcase_rmgui_list_row_paint(target, prepare, &g.font, &rs, r, clip, "");
    else fill(target, prepare, r, clip, f->skin->palette.focus);
}

static void paint_menu(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                        const desktop_shell_layout_t *l, rmgui_rect_t clip)
{
    int i;
    rmgui_rect_t shadow = l->menu;
    if (shadow.w <= 0) return;
    shadow.x += px(f, 2); shadow.y += px(f, 3);
    rounded(target, prepare, shadow, px(f, 3), clip, chrome(f, DESKTOP_CHROME_SHADOW));
    rounded(target, prepare, l->menu, px(f, 3), clip, f->skin->palette.border);
    rounded(target, prepare, inset_rect(l->menu, px(f, 1)), px(f, 2), clip, f->skin->palette.background);
    for (i = 0; i < overlay_rows(); ++i) {
        const desktop_shell_hit_t *h = find_hit(l, HIT_MENU_ITEM + i);
        rmgui_rect_t label;
        const char *s;
        int selected;
        if (!h) continue;
        selected = tiger.menu_row == i && !h->disabled;
        if (selected) selection(target, prepare, f, h->rect, clip, 0);
        label = h->rect; label.x += px(f, 14); label.w -= px(f, 20);
        s = tiger.menu >= 0 ? menu_label(tiger.menu, i) : tiger.dock_menu >= 0 ?
            (i == 1 ? "Minimize" : i == 2 ? "Close" :
                tiger.dock_menu == DOCK_ITEMS - 1 ? "Open Trash" : "Open") :
            i == 0 ? "Show All" : i == 1 ? "Software Instruments" : "Master Effects";
        text(target, prepare, f, label, clip, s, h->disabled ? f->skin->palette.muted :
            selected ? selected_ink(f) : f->skin->palette.foreground);
    }
}

void desktop_tiger_paint(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                         const desktop_shell_layout_t *l, desktop_shell_layer_t layer,
                         rmgui_rect_t clip)
{
    int i;
    const desktop_shell_hit_t *h;
    if (!target || !f || !l || !f->art || !f->skin) return;
    clip = rmgui_rect_intersect(clip, f->desktop);
    if (layer == DESKTOP_SHELL_BACKGROUND) {
        h = find_hit(l, HIT_DISK);
        if (h) {
            rmgui_rect_t label = h->rect;
            icon(target, prepare, f, DESKTOP_ICON_DISK, DESKTOP_ICON_SIZE_48,
                label.x + (label.w - px(f, 48)) / 2, label.y, clip);
            label.y += px(f, 50); label.h = px(f, 18);
            label.x += px(f, 1); label.y += px(f, 1);
            centred(target, prepare, f, label, clip, "Macintosh HD", chrome(f, DESKTOP_CHROME_SHADOW));
            label.x -= px(f, 1); label.y -= px(f, 1);
            centred(target, prepare, f, label, clip, "Macintosh HD", chrome(f, DESKTOP_CHROME_LIGHT_INK));
        }
        return;
    }
    {
        rmgui_rect_t r = l->menu_bar;
        rmgui_draw_vgrad_stop_t stops[] = {
            {0, chrome(f, DESKTOP_CHROME_HIGHLIGHT)},
            {r.h * 9 / 22, chrome(f, DESKTOP_CHROME_TOP)},
            {r.h * 12 / 22, chrome(f, DESKTOP_CHROME_MIDDLE)},
            {r.h - 2, chrome(f, DESKTOP_CHROME_HIGHLIGHT)},
            {r.h - 1, chrome(f, DESKTOP_CHROME_EDGE)}
        };
        if (!prepare && rmgui_rect_intersect(r, clip).h > 0) {
            rmgui_rect_t visible = rmgui_rect_intersect(r, clip);
            int shift = visible.y - r.y;
            for (i = 0; i < 5; ++i) stops[i].row -= shift;
            showcase_rmgui_draw_vgrad(target, prepare, visible, stops, 5);
        }
        r.y += r.h; r.h = px(f, 2);
        fill(target, prepare, r, clip, blend(chrome(f, DESKTOP_CHROME_SHADOW),
            chrome(f, DESKTOP_CHROME_EDGE), 192));
    }
    for (i = 0; i < TIGER_MENUS; ++i) {
        rmgui_rect_t r;
        h = find_hit(l, HIT_MENU + i);
        if (!h) continue;
        r = h->rect;
        if (tiger.menu == i) selection(target, prepare, f, r, clip, 0);
        if (i == 0) {
            r = (rmgui_rect_t){f->desktop.x + px(f, 16), r.y + px(f, 3), px(f, 16), px(f, 16)};
            image(target, prepare, f, f->art->globe_menu, r, clip);
        } else {
            r.x += px(f, 8); r.w -= px(f, 16);
            rmgui_color_t ink = tiger.menu == i ? selected_ink(f) : chrome(f, DESKTOP_CHROME_INK);
            if (i == 1)
                showcase_rmgui_paint_text(target, prepare, &app_font, r, clip, r.x,
                    r.y + (r.h - rmgui_font_line_height(px(f, 13))) / 2,
                    active_app(f), strlen(active_app(f)), px(f, 13), ink);
            else text(target, prepare, f, r, clip, menu_names[i], ink);
        }
        if (tiger.keyboard_focus && tiger.focus == h->id && tiger.menu < 0)
            fill(target, prepare, (rmgui_rect_t){h->rect.x + px(f, 4), h->rect.y + h->rect.h - px(f, 3),
                h->rect.w - px(f, 8), px(f, 2)}, clip, f->skin->palette.focus);
    }
    {
        rmgui_rect_t clock = {l->menu_bar.x + l->menu_bar.w - px(f, 158),
            l->menu_bar.y, px(f, 120), l->menu_bar.h};
        const desktop_shell_hit_t *last = find_hit(l, HIT_MENU + 7);
        if (last && clock.x >= last->rect.x + last->rect.w)
            centred(target, prepare, f, clock, clip, "Mon 5:29 PM", chrome(f, DESKTOP_CHROME_INK));
        image(target, prepare, f, desktop_art_mask(f->art, DESKTOP_MASK_MAGNIFIER, DESKTOP_ICON_SIZE_16),
            (rmgui_rect_t){l->menu_bar.x + l->menu_bar.w - px(f, 28),
                l->menu_bar.y + px(f, 3), px(f, 14), px(f, 14)}, clip);
    }
    if (tiger.dock_progress > 0) {
        rmgui_rect_t plate = l->dock;
        rmgui_color_t face = chrome(f, DESKTOP_CHROME_MIDDLE);
        const rmgui_color_t identity = {UINT8_MAX, UINT8_MAX, UINT8_MAX, UINT8_MAX};
        face.a = 168;
        rounded(target, prepare, plate, px(f, 2), clip, face);
        fill(target, prepare, (rmgui_rect_t){l->dock.x, l->dock.y, l->dock.w, px(f, 1)}, clip,
            chrome(f, DESKTOP_CHROME_HIGHLIGHT));
        fill(target, prepare, (rmgui_rect_t){l->dock.x, l->dock.y, px(f, 1), l->dock.h}, clip,
            chrome(f, DESKTOP_CHROME_HIGHLIGHT));
        fill(target, prepare, (rmgui_rect_t){l->dock.x + l->dock.w - px(f, 1), l->dock.y,
            px(f, 1), l->dock.h}, clip, chrome(f, DESKTOP_CHROME_HIGHLIGHT));
        for (i = 0; i < DOCK_ITEMS; ++i) {
            int last = i == DOCK_ITEMS - 1;
            rmgui_rect_t src = desktop_art_icon(f->art, dock_icons[i],
                last ? DESKTOP_ICON_SIZE_32 : DESKTOP_ICON_SIZE_48);
            int step = (l->dock.w - px(f, 56)) / (DOCK_ITEMS - 1);
            rmgui_rect_t dst = {l->dock.x + px(f, 8) + i * step + (last ? px(f, 8) : 0),
                l->dock.y + px(f, last ? 18 : 6), px(f, last ? 32 : 48), px(f, last ? 32 : 48)};
            if (reflections.generation == f->art->generation && reflections.scale == f->scale_percent) {
                rmgui_rect_t reflected = {dst.x, dst.y + dst.h, dst.w, px(f, 8)};
                showcase_rmgui_fb_composite(target, prepare, &reflections.strip,
                    reflections.icons[i], reflected, clip, identity);
            }
            image(target, prepare, f, src, dst, clip);
            if (dock_windows[i] >= 0 && f->windows[dock_windows[i]].state != DESKTOP_WINDOW_CLOSED) {
                int center = dst.x + dst.w / 2, bottom = l->dock.y + px(f, 67);
                int row2, height = px(f, 3);
                for (row2 = 0; row2 < height; ++row2) {
                    int width = (row2 + 1) * px(f, 6) / height;
                    fill(target, prepare, (rmgui_rect_t){center - width / 2, bottom + row2,
                        width, 1}, clip, chrome(f, DESKTOP_CHROME_INK));
                }
            }
            h = find_hit(l, HIT_DOCK + i);
            if (h && (tiger.focus == h->id ||
                (f->pointer_inside && contains(h->rect, f->pointer_x, f->pointer_y)))) {
                rmgui_rect_t border = rmgui_rect_intersect(dst, clip);
                rmgui_color_t rim = tiger.keyboard_focus && tiger.focus == h->id ? f->skin->palette.focus :
                    chrome(f, tiger.pressed == h->id ? DESKTOP_CHROME_EDGE : DESKTOP_CHROME_HIGHLIGHT);
                if (border.w > 0 && border.h > 0)
                    showcase_rmgui_draw_rect(target, prepare, border, rim);
            }
            if (i == DOCK_ITEMS - 1)
                fill(target, prepare, (rmgui_rect_t){dst.x - px(f, 8), l->dock.y,
                    px(f, 1), l->dock.h}, clip, chrome(f, DESKTOP_CHROME_EDGE));
        }
    } else {
        fill(target, prepare, (rmgui_rect_t){l->dock.x, l->dock.y, l->dock.w, px(f, 2)}, clip,
            blend(chrome(f, DESKTOP_CHROME_MIDDLE), chrome(f, DESKTOP_CHROME_EDGE), 64));
    }
    paint_menu(target, prepare, f, l, clip);
}

static void band(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                  const desktop_shell_window_t *w, rmgui_rect_t bounds,
                  rmgui_skin_part_t part, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t dst = bounds;
    if (bounds.w <= 0 || bounds.h <= 0) return;
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, w->active ? 0 : GI, &rs) != 0) return;
    rs.skin_origin_x = w->chrome.frame.x;
    rs.skin_origin_y = w->chrome.frame.y;
    if (showcase_rmgui_skin_paint(target, prepare, &rs, RMGUI_SKIN_TARGET_WINDOW,
        part, rs.states, dst, rmgui_rect_intersect(bounds, clip),
        rs.skin_origin_x, rs.skin_origin_y) != 1)
        fill(target, prepare, bounds, clip, f->skin->palette.panel);
}

static void paint_toolbar(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                           const desktop_shell_layout_t *l, rmgui_rect_t clip)
{
    static const char *const labels[] = {"", "", "", "", "", ""};
    int i;
    for (i = 0; i <= CONTROL_SEARCH; ++i) {
        const desktop_shell_hit_t *h = find_hit(l, hit_id(0, i));
        rmgui_style_resolved_t rs;
        int selected = i == CONTROL_LIST ? tiger.list : (i == CONTROL_ICONS && !tiger.list);
        if (!h || resolve(RMGUI_STYLE_CLASS_BUTTON, hit_states(f, h, selected), &rs) != 0) continue;
        rs.font_px = px(f, 13);
        if (i != CONTROL_SEARCH)
            fill(target, prepare, (rmgui_rect_t){h->rect.x + px(f, 4),
                h->rect.y + h->rect.h, h->rect.w - px(f, 8), px(f, 1)}, clip,
                blend(f->skin->palette.panel, f->skin->palette.background, 128));
        if (i == CONTROL_SEARCH) {
            rmgui_rect_t inside = inset_rect(h->rect, px(f, 1));
            rounded(target, prepare, h->rect, px(f, 11), clip,
                tiger.focus == h->id ? f->skin->palette.focus : f->skin->palette.border);
            rounded(target, prepare, inside, px(f, 10), clip, f->skin->palette.background);
            image(target, prepare, f, desktop_art_mask(f->art, DESKTOP_MASK_MAGNIFIER, DESKTOP_ICON_SIZE_16),
                (rmgui_rect_t){h->rect.x + px(f, 6), h->rect.y + px(f, 4), px(f, 13), px(f, 13)}, clip);
            inside.x += px(f, 23); inside.w -= px(f, 28);
            text(target, prepare, f, inside, clip, tiger.search_length ? tiger.search : "Search",
                tiger.search_length ? f->skin->palette.foreground : f->skin->palette.muted);
            if (tiger.focus == h->id) {
                int x = inside.x + rmgui_font_measure(&g.font, tiger.search, tiger.search_length, px(f, 13));
                fill(target, prepare, (rmgui_rect_t){x, inside.y + px(f, 3), px(f, 1), inside.h - px(f, 6)},
                    clip, f->skin->palette.foreground);
            }
        } else if (i >= CONTROL_ICONS && i <= CONTROL_COLUMNS) {
            int row, col;
            if (resolve(RMGUI_STYLE_CLASS_TAB, hit_states(f, h, selected), &rs) != 0) continue;
            showcase_rmgui_tab_paint_segment(target, prepare, &g.font, &rs, h->rect, clip, "",
                i == CONTROL_ICONS ? RMGUI_TAB_SEGMENT_FIRST : i == CONTROL_COLUMNS ?
                RMGUI_TAB_SEGMENT_LAST : RMGUI_TAB_SEGMENT_MIDDLE);
            if (i == CONTROL_ICONS) {
                for (row = 0; row < 2; ++row) for (col = 0; col < 2; ++col)
                    fill(target, prepare, (rmgui_rect_t){h->rect.x + px(f, 8 + col * 6),
                        h->rect.y + px(f, 6 + row * 6), px(f, 4), px(f, 4)}, clip, chrome(f, DESKTOP_CHROME_INK));
            } else {
                for (row = 0; row < 3; ++row)
                    fill(target, prepare, (rmgui_rect_t){h->rect.x + px(f, 7), h->rect.y + px(f, 6 + row * 4),
                        px(f, 12), px(f, 1)}, clip, chrome(f, DESKTOP_CHROME_INK));
            }
        } else {
            if (i < 2) {
                if (resolve(RMGUI_STYLE_CLASS_TAB, hit_states(f, h, 0), &rs) != 0) continue;
                showcase_rmgui_tab_paint_segment(target, prepare, &g.font, &rs, h->rect, clip, "",
                    i == 0 ? RMGUI_TAB_SEGMENT_FIRST : RMGUI_TAB_SEGMENT_LAST);
                {
                    const rmgui_color_t tint = {UINT8_MAX, UINT8_MAX, UINT8_MAX, h->disabled ? 96 : UINT8_MAX};
                    if (!desktop_art_pin_atlas(target, prepare, f->art)) return;
                    showcase_rmgui_fb_composite(target, prepare, f->art->atlas,
                        desktop_art_mask(f->art, i == 0 ? DESKTOP_MASK_BACK : DESKTOP_MASK_FORWARD,
                            DESKTOP_ICON_SIZE_16),
                        (rmgui_rect_t){h->rect.x + px(f, 5), h->rect.y + px(f, 3), px(f, 16), px(f, 16)},
                        clip, tint);
                }
            } else {
                showcase_rmgui_button_paint(target, prepare, &g.font, &rs, h->rect, clip, labels[i]);
                icon(target, prepare, f, DESKTOP_ICON_SETTINGS, DESKTOP_ICON_SIZE_16,
                    h->rect.x + px(f, 8), h->rect.y + px(f, 3), clip);
            }
        }
    }
}

void desktop_tiger_paint_window_frame(rmgui_target_t *target, int prepare,
    const desktop_shell_frame_t *f, const desktop_shell_layout_t *l, int id, rmgui_rect_t clip)
{
    const desktop_shell_hit_t *h;
    rmgui_style_resolved_t rs;
    const desktop_shell_window_t *w = &f->windows[id];
    if (id != 0) return;
    h = find_hit(l, hit_id(0, CONTROL_COLLAPSE));
    if (h && resolve(RMGUI_STYLE_CLASS_BUTTON, hit_states(f, h, 0), &rs) == 0) {
        rmgui_rect_t inside = inset_rect(h->rect, px(f, 1));
        rmgui_color_t face = blend(f->skin->palette.background, f->skin->palette.panel,
            rs.states & GP ? 176 : rs.states & GH ? 16 : 64);
        rounded(target, prepare, h->rect, h->rect.h / 2, clip, f->skin->palette.border);
        rounded(target, prepare, inside, inside.h / 2, clip, face);
    }
    {
        rmgui_rect_t proxy = w->chrome.title_label;
        icon(target, prepare, f, DESKTOP_ICON_FINDER, DESKTOP_ICON_SIZE_16,
            proxy.x - px(f, 20), proxy.y + (proxy.h - px(f, 16)) / 2, clip);
    }
}

static void paint_finder(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                          const desktop_shell_layout_t *l, rmgui_rect_t clip)
{
    const desktop_shell_window_t *w = &f->windows[0];
    const desktop_shell_hit_t *h;
    rmgui_rect_t c = l->client[0], files = file_area(f, l), viewport;
    int i, count = 0, cols = tiger.list ? 1 : 3;
    int hovered_window = f->pointer_inside ? front_window(f, f->pointer_x, f->pointer_y) : -1;
    int cw = tiger.files.content_w / cols, ch = px(f, tiger.list ? 28 : 94);
    rmgui_style_resolved_t rs;
    char status[80];
    band(target, prepare, f, w, l->toolbar[0], RMGUI_SKIN_PART_TOOLBAR, clip);
    band(target, prepare, f, w, l->status[0], RMGUI_SKIN_PART_STATUS, clip);
    fill(target, prepare, c, clip, f->skin->palette.background);
    paint_toolbar(target, prepare, f, l, clip);
    for (i = 0; i < TIGER_SOURCES; ++i) {
        rmgui_rect_t label;
        h = find_hit(l, hit_id(0, CONTROL_SOURCE + i));
        if (!h) continue;
        if (tiger.source == i) selection(target, prepare, f, h->rect, clip, 0);
        else if (hovered_window == 0 && contains(h->rect, f->pointer_x, f->pointer_y))
            fill(target, prepare, h->rect, clip, blend(f->skin->palette.background, f->skin->palette.accent, 16));
        label = h->rect;
        icon(target, prepare, f, source_icons[i], DESKTOP_ICON_SIZE_24,
            label.x + px(f, 8), label.y + px(f, 4), rmgui_rect_intersect(clip, h->rect));
        label.x += px(f, 40); label.w -= px(f, 44);
        text(target, prepare, f, label, clip, source_names[i], tiger.source == i ?
            selected_ink(f) : f->skin->palette.foreground);
    }
    fill(target, prepare, (rmgui_rect_t){files.x - px(f, 8), c.y, px(f, 1), c.h}, clip, f->skin->palette.border);
    fill(target, prepare, (rmgui_rect_t){c.x + px(f, 4), c.y + px(f, 67), files.x - c.x - px(f, 16), px(f, 1)},
        clip, f->skin->palette.border);
    if (resolve(RMGUI_STYLE_CLASS_SCROLLBAR, 0, &rs) == 0)
        showcase_rmgui_scroll_paint_styled(target, prepare, &tiger.sources, clip, &rs);
    viewport = (rmgui_rect_t){files.x, files.y, tiger.files.viewport_w, tiger.files.viewport_h};
    clip = rmgui_rect_intersect(clip, w->chrome.content);
    for (i = 0; i < TIGER_FILES; ++i) {
        rmgui_rect_t item, label, local_clip;
        if (!file_visible(i)) continue;
        item = (rmgui_rect_t){files.x + count % cols * cw - tiger.files.offset_x,
            files.y + count / cols * ch - tiger.files.offset_y, cw, ch};
        ++count;
        local_clip = rmgui_rect_intersect(viewport, clip);
        if (rmgui_rect_intersect(item, local_clip).w <= 0 || rmgui_rect_intersect(item, local_clip).h <= 0) continue;
        if (tiger.selected == i) selection(target, prepare, f, item, local_clip, !w->active);
        label = item;
        if (tiger.list) {
            icon(target, prepare, f, file_icons[i], DESKTOP_ICON_SIZE_24,
                item.x + px(f, 5), item.y + px(f, 2), local_clip);
            label.x += px(f, 36); label.w -= px(f, 40);
            text(target, prepare, f, label, local_clip, file_names[i], tiger.selected == i ?
                (w->active ? selected_ink(f) : f->skin->palette.foreground) : f->skin->palette.foreground);
        } else {
            icon(target, prepare, f, file_icons[i], DESKTOP_ICON_SIZE_48,
                item.x + (item.w - px(f, 48)) / 2, item.y + px(f, 10), local_clip);
            label.y += px(f, 62); label.h = px(f, 22);
            centred(target, prepare, f, label, local_clip, file_names[i], tiger.selected == i ?
                (w->active ? selected_ink(f) : f->skin->palette.foreground) : f->skin->palette.foreground);
        }
    }
    if (resolve(RMGUI_STYLE_CLASS_SCROLLBAR, 0, &rs) == 0)
        showcase_rmgui_scroll_paint_styled(target, prepare, &tiger.files, clip, &rs);
    (void)snprintf(status, sizeof status, "%d items, 4.61 GB available", visible_files());
    {
        /* The status band and the frame edge under it read as one bar. */
        rmgui_rect_t bar = l->status[0];
        bar.h = w->chrome.frame.y + w->chrome.frame.h - bar.y;
        centred(target, prepare, f, bar, clip, status, chrome(f, DESKTOP_CHROME_INK));
    }
    paint_focus(target, prepare, f, l, 0, clip);
}

static int group_stroke(rmgui_target_t *target, int prepare, rmgui_rect_t r,
                        rmgui_rect_t clip, int radius, int width, rmgui_color_t color)
{
    rmgui_corner_radii_t radii = {radius, radius, radius, radius};
    rmgui_rect_t corners[4] = {
        {r.x, r.y, radius, radius}, {r.x + r.w - radius, r.y, radius, radius},
        {r.x, r.y + r.h - radius, radius, radius},
        {r.x + r.w - radius, r.y + r.h - radius, radius, radius}
    };
    if (radius <= width || 2 * radius >= r.w || 2 * radius >= r.h)
        return showcase_rmgui_draw_stroke_rounded(target, prepare, clip, r, radii,
            width * 65536, color, RMGUI_DRAW_MODE_OVER);
    fill(target, prepare, (rmgui_rect_t){r.x + radius, r.y, r.w - 2 * radius, width}, clip, color);
    fill(target, prepare, (rmgui_rect_t){r.x + radius, r.y + r.h - width,
        r.w - 2 * radius, width}, clip, color);
    fill(target, prepare, (rmgui_rect_t){r.x, r.y + radius, width, r.h - 2 * radius}, clip, color);
    fill(target, prepare, (rmgui_rect_t){r.x + r.w - width, r.y + radius,
        width, r.h - 2 * radius}, clip, color);
    for (int i = 0; i < 4; ++i)
        if (showcase_rmgui_draw_stroke_rounded(target, prepare,
            rmgui_rect_intersect(clip, corners[i]), r, radii, width * 65536,
            color, RMGUI_DRAW_MODE_OVER) < 0) return -1;
    return 0;
}

static void group(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                   rmgui_rect_t r, rmgui_rect_t clip)
{
    rmgui_rect_t lip = r;
    int status;
    if (rmgui_rect_intersect(r, clip).w <= 0 || rmgui_rect_intersect(r, clip).h <= 0) return;
    lip.y += px(f, 1);
    status = group_stroke(target, prepare, lip, clip, px(f, 6), px(f, 1),
        chrome(f, DESKTOP_CHROME_HIGHLIGHT));
    if (status == 0)
        status = group_stroke(target, prepare, r, clip, px(f, 6), px(f, 1),
            f->skin->palette.border);
    if (status < 0) note_diagnostic("Tiger group geometry refused");
}

static void paint_track(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                         const desktop_shell_layout_t *l, rmgui_rect_t clip)
{
    rmgui_rect_t c = l->client[4], list, detail;
    const desktop_shell_hit_t *h;
    rmgui_style_resolved_t rs;
    int i, list_h, row_h;
    static const char *const checks[] = {"Compressor", "Echo", "Reverb"};
    c.w = tiger.track.viewport_w; c.y -= tiger.track.offset_y;
    c.h = tiger.track.content_h;
    list_h = c.h - px(f, 208);
    if (list_h > px(f, 126)) list_h = px(f, 126);
    if (list_h < px(f, 77)) list_h = px(f, 77);
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, f->windows[4].active ? 0 : GI, &rs) != 0 ||
        showcase_rmgui_skin_paint(target, prepare, &rs, RMGUI_SKIN_TARGET_WINDOW,
            RMGUI_SKIN_PART_BODY, rs.states, c, clip, c.x, c.y) != 1)
        fill(target, prepare, c, clip, f->skin->palette.background);
    for (i = 0; i < 2; ++i) {
        h = find_hit(l, hit_id(4, CONTROL_TAB + i));
        if (h && resolve(RMGUI_STYLE_CLASS_TAB, hit_states(f, h, tiger.tab == i), &rs) == 0) {
            rs.font_px = px(f, 11); rs.padding_x = px(f, 2); rs.padding_y = 0;
            showcase_rmgui_tab_paint_segment(target, prepare, &g.font, &rs, h->rect, clip,
                i == 0 ? "Software Instrument" : "Master Track",
                i == 0 ? RMGUI_TAB_SEGMENT_FIRST : RMGUI_TAB_SEGMENT_LAST);
        }
    }
    h = find_hit(l, hit_id(4, CONTROL_POPUP));
    if (h && resolve(RMGUI_STYLE_CLASS_DROPDOWN, hit_states(f, h, tiger.popup), &rs) == 0) {
        rs.font_px = px(f, 12); rs.padding_y = 0;
        showcase_rmgui_dropdown_paint(target, prepare, &g.font, &rs, h->rect, clip,
            tiger.tab ? "Master Effects" : tiger.popup_choice == 1 ? "Software Instruments" : "Show All");
    }
    list = (rmgui_rect_t){c.x + px(f, 10), c.y + px(f, 60), c.w - px(f, 20), list_h};
    group(target, prepare, f, list, clip);
    row_h = list_h / 7;
    for (i = 0; i < 7; ++i) {
        rmgui_rect_t row = {list.x + px(f, 2), list.y + i * row_h, list.w / 2 - px(f, 2), row_h};
        if (tiger.category == i) fill(target, prepare, row, clip, blend(f->skin->palette.background,
            f->skin->palette.border, 56));
        row.x += px(f, 3); row.w -= px(f, 7);
        text(target, prepare, f, row, clip, categories[i], f->skin->palette.foreground);
        h = find_hit(l, hit_id(4, CONTROL_INSTRUMENT + i));
        if (h) {
            row = h->rect;
            if (tiger.instrument == i) selection(target, prepare, f, row, clip, !f->windows[4].active);
            row.x += px(f, 4); row.w -= px(f, 8);
            text(target, prepare, f, row, clip, preset_name(i),
                tiger.instrument == i && f->windows[4].active ? selected_ink(f) : f->skin->palette.foreground);
        }
    }
    fill(target, prepare, (rmgui_rect_t){c.x + c.w / 2 - px(f, 1), list.y,
        px(f, 1), list.h}, clip, f->skin->palette.border);
    detail = (rmgui_rect_t){c.x + px(f, 8), list.y + list.h + px(f, 3),
        c.w - px(f, 16), c.y + c.h - list.y - list.h - px(f, 8)};
    group(target, prepare, f, detail, clip);
    for (i = 0; i < 3; ++i) {
        h = find_hit(l, hit_id(4, CONTROL_CHECK + i));
        if (h && resolve(RMGUI_STYLE_CLASS_CHOICE, hit_states(f, h, (tiger.checks >> i) & 1u), &rs) == 0) {
            rs.font_px = px(f, 12);
            showcase_rmgui_choice_paint(target, prepare, &g.font, &rs, f->scale_percent,
                h->rect, clip, RMGUI_CHOICE_KIND_CHECK, checks[i]);
        }
    }
    for (i = 0; i < 2; ++i) {
        h = find_hit(l, hit_id(4, CONTROL_RADIO + i));
        if (h && resolve(RMGUI_STYLE_CLASS_CHOICE, hit_states(f, h, tiger.radio == i), &rs) == 0) {
            rs.font_px = px(f, 12);
            showcase_rmgui_choice_paint(target, prepare, &g.font, &rs, f->scale_percent,
                h->rect, clip, RMGUI_CHOICE_KIND_RADIO, i ? "Mono" : "Stereo");
        }
    }
    h = find_hit(l, hit_id(4, CONTROL_SLIDER));
    if (h && resolve(RMGUI_STYLE_CLASS_SLIDER, hit_states(f, h, 0), &rs) == 0) {
        rmgui_rect_t label = {c.x + px(f, 36), h->rect.y, px(f, 46), h->rect.h};
        rmgui_desktop_style_resolved_t desktop;
        rmgui_style_resolved_t window;
        if (resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &window) == 0 &&
            rmgui_style_resolve_desktop(&g.style, f->scale_percent, &desktop) == 0)
            taskbar_icon_paint(target, prepare, 1,
                (rmgui_rect_t){c.x + px(f, 16), h->rect.y, px(f, 16), px(f, 16)}, clip,
                0, f->windows[4].active, 0, &window, &desktop);
        text(target, prepare, f, label, clip, "Volume", f->skin->palette.foreground);
        showcase_rmgui_slider_paint(target, prepare, &rs, h->rect, clip, &tiger.slider, NULL, 0);
        if (resolve(RMGUI_STYLE_CLASS_PROGRESS, 0, &rs) == 0) {
            rmgui_progress_t progress = {100, (uint32_t)tiger.slider.value, NULL, 0, 0,
                RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_HORIZONTAL, 1};
            rmgui_rect_t meter = h->rect;
            meter.y += px(f, 25); meter.h = px(f, 12);
            text(target, prepare, f, (rmgui_rect_t){label.x, meter.y - px(f, 2), label.w, px(f, 16)},
                clip, "Output", f->skin->palette.foreground);
            showcase_rmgui_progress_paint(target, prepare, &g.font, &rs, meter, clip, &progress, NULL);
        }
    }
    if (resolve(RMGUI_STYLE_CLASS_SCROLLBAR, 0, &rs) == 0)
        showcase_rmgui_scroll_paint_styled(target, prepare, &tiger.track, clip, &rs);
    paint_focus(target, prepare, f, l, 4, clip);
}

void desktop_tiger_paint_window(rmgui_target_t *target, int prepare, const desktop_shell_frame_t *f,
                                const desktop_shell_layout_t *l, int id, rmgui_rect_t clip)
{
    rmgui_rect_t c;
    rmgui_style_resolved_t rs;
    const desktop_shell_hit_t *h;
    char status[80];
    if (!target || !f || !l || !f->art || !f->skin || id < 0 ||
        id >= (int)f->window_count || f->windows[id].state != DESKTOP_WINDOW_OPEN) return;
    c = l->client[id];
    if (id == 0) { paint_finder(target, prepare, f, l, clip); return; }
    clip = rmgui_rect_intersect(clip, c);
    if (id == 4) { paint_track(target, prepare, f, l, clip); return; }
    fill(target, prepare, c, clip, f->skin->palette.background);
    {
        rmgui_desktop_style_resolved_t desktop;
        if (resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &rs) == 0 &&
            rmgui_style_resolve_desktop(&g.style, f->scale_percent, &desktop) == 0)
            taskbar_icon_paint(target, prepare, id + 1,
                (rmgui_rect_t){c.x + px(f, 16), c.y + px(f, 16), px(f, 48), px(f, 48)},
                clip, 0, f->windows[id].active, 0, &rs, &desktop);
    }
    text(target, prepare, f, (rmgui_rect_t){c.x + px(f, 76), c.y + px(f, 16),
        c.w - px(f, 88), px(f, 22)}, clip, f->windows[id].title, f->skin->palette.foreground);
    if (id == 1)
        (void)snprintf(status, sizeof status, "%d local notifications", taskbar_notification_count());
    else if (id == 2)
        (void)snprintf(status, sizeof status, "Local report %u: ready", tiger.reports);
    else (void)snprintf(status, sizeof status, "Desktop preferences");
    text(target, prepare, f, (rmgui_rect_t){c.x + px(f, 76), c.y + px(f, 40),
        c.w - px(f, 88), px(f, 36)}, clip, status, f->skin->palette.muted);
    h = find_hit(l, hit_id(id, 0));
    if (h && resolve(RMGUI_STYLE_CLASS_BUTTON, hit_states(f, h, 0), &rs) == 0)
        showcase_rmgui_button_paint(target, prepare, &g.font, &rs, h->rect, clip,
            id == 1 ? "Dismiss Notification" : id == 2 ? "Inspect Again" : "Open System Preferences...");
}

static void command(desktop_shell_command_t *out, desktop_shell_command_kind_t kind,
                     int id, desktop_shell_view_t view)
{
    *out = (desktop_shell_command_t){kind, id, view};
}

static void local_view(desktop_shell_command_t *out, desktop_shell_view_t view, int remember)
{
    int i;
    if (remember && tiger.history[tiger.history_pos] != view) {
        if (tiger.history_pos == 15) {
            memmove(tiger.history, tiger.history + 1, 15 * sizeof tiger.history[0]);
            tiger.history_pos = 14;
        }
        tiger.history[++tiger.history_pos] = view;
        tiger.history_count = tiger.history_pos + 1;
    }
    for (i = 0; i < TIGER_SOURCES; ++i)
        if (source_views[i] == view) { tiger.source = i; break; }
    tiger.files.offset_x = tiger.files.offset_y = 0;
    tiger.selected = -1;
    command(out, DESKTOP_COMMAND_CHANGE_LOCAL_VIEW, 0, view);
}

static void open_file(desktop_shell_command_t *out, int item)
{
    if (item == 9) command(out, DESKTOP_COMMAND_RESTORE, 1, DESKTOP_VIEW_HOME);
    else if (item == 10) command(out, DESKTOP_COMMAND_RESTORE, 2, DESKTOP_VIEW_HOME);
    else if (item == 11) command(out, DESKTOP_COMMAND_OPEN_SETTINGS, -1, DESKTOP_VIEW_HOME);
    else if (item == 12 || item == 8) command(out, DESKTOP_COMMAND_RESTORE, 4, DESKTOP_VIEW_TRACK_INFO);
    else if (item == 1 || item == 13) local_view(out, DESKTOP_VIEW_DOCUMENTS, 1);
    else if (item == 2) local_view(out, DESKTOP_VIEW_PICTURES, 1);
    else if (item == 3) local_view(out, DESKTOP_VIEW_MUSIC, 1);
    else if (item == 4) local_view(out, DESKTOP_VIEW_COMPUTER, 1);
    else if (item == 5 || item == 7 || item == 6) local_view(out, DESKTOP_VIEW_NETWORK, 1);
    else if (item == 14) local_view(out, DESKTOP_VIEW_TRASH, 1);
    else command(out, DESKTOP_COMMAND_RESTORE, 0, DESKTOP_VIEW_HOME);
}

static int active_id(const desktop_shell_frame_t *f)
{
    size_t k = f->window_count;
    while (k > 0) {
        int id = f->z_order[--k];
        if (f->windows[id].state == DESKTOP_WINDOW_OPEN) return id;
    }
    return 0;
}

static void menu_action(const desktop_shell_frame_t *f, int menu, int row,
                         desktop_shell_command_t *out)
{
    int id = active_id(f);
    if (menu == 0) {
        static const int ids[] = {2, 0, 4, 1, 2};
        if (row < 5) command(out, DESKTOP_COMMAND_RESTORE, ids[row], DESKTOP_VIEW_HOME);
        else if (row == 5) command(out, DESKTOP_COMMAND_OPEN_SETTINGS, -1, DESKTOP_VIEW_HOME);
        else { tiger.focus = -1; tiger.outside = 1; tiger.outside_since = f->time_ms >= 300 ? f->time_ms - 300 : 0; }
    } else if (menu == 1) {
        if (row == 0) command(out, DESKTOP_COMMAND_RESTORE, 2, DESKTOP_VIEW_HOME);
        else command(out, row == 1 ? DESKTOP_COMMAND_OPEN_SETTINGS : DESKTOP_COMMAND_MINIMIZE,
            row == 1 ? -1 : id, DESKTOP_VIEW_HOME);
    } else if (menu == 2) {
        if (row == 0) command(out, DESKTOP_COMMAND_RESTORE, 0, DESKTOP_VIEW_HOME);
        else if (row == 1) open_file(out, tiger.selected < 0 ? 0 : tiger.selected);
        else command(out, row == 2 ? DESKTOP_COMMAND_CLOSE : DESKTOP_COMMAND_OPEN_SETTINGS,
            row == 2 ? id : -1, DESKTOP_VIEW_HOME);
    } else if (menu == 3) {
        if (row == 0) tiger.selected = 0;
        else if (row == 1) { tiger.search[0] = 0; tiger.search_length = 0; }
        else tiger.focus = hit_id(0, CONTROL_SEARCH);
    } else if (menu == 4) {
        if (row < 2) { tiger.list = row; command(out, DESKTOP_COMMAND_CHANGE_LOCAL_VIEW, 0,
            row ? DESKTOP_VIEW_LIST : DESKTOP_VIEW_ICONS); }
        else command(out, DESKTOP_COMMAND_TOGGLE_TOOLBAR, 0, DESKTOP_VIEW_HOME);
    } else if (menu == 5) {
        static const desktop_shell_view_t views[] = {DESKTOP_VIEW_COMPUTER, DESKTOP_VIEW_HOME,
            DESKTOP_VIEW_DOCUMENTS, DESKTOP_VIEW_MUSIC, DESKTOP_VIEW_PICTURES,
            DESKTOP_VIEW_NETWORK, DESKTOP_VIEW_TRASH};
        local_view(out, views[row], 1);
    } else if (menu == 6) {
        static const int ids[] = {0, 0, 4, 1, 2, 3, 0};
        if (row == 0) command(out, DESKTOP_COMMAND_MINIMIZE, id, DESKTOP_VIEW_HOME);
        else if (row == 5) command(out, DESKTOP_COMMAND_OPEN_SETTINGS, -1, DESKTOP_VIEW_HOME);
        else command(out, DESKTOP_COMMAND_RESTORE, ids[row], DESKTOP_VIEW_HOME);
    } else command(out, DESKTOP_COMMAND_RESTORE, 2, DESKTOP_VIEW_HOME);
}

static void activate(const desktop_shell_frame_t *f, const desktop_shell_hit_t *h,
                      unsigned mods, desktop_shell_command_t *out)
{
    int item = h->item;
    if (h->disabled) return;
    if (h->kind == DESKTOP_HIT_MENU) {
        tiger.menu = tiger.menu == item ? -1 : item;
        tiger.popup = 0; tiger.dock_menu = -1; tiger.menu_row = 0;
    } else if (h->kind == DESKTOP_HIT_MENU_ITEM) {
        int menu = tiger.menu, dock = tiger.dock_menu;
        tiger.menu = tiger.dock_menu = -1; tiger.popup = 0; tiger.menu_row = -1;
        if (menu >= 0) menu_action(f, menu, item, out);
        else if (dock >= 0) {
            int id = dock_windows[dock];
            if (id == 3) command(out, DESKTOP_COMMAND_OPEN_SETTINGS, -1, DESKTOP_VIEW_HOME);
            else if (id >= 0)
                command(out, item == 1 ? DESKTOP_COMMAND_MINIMIZE : item == 2 ?
                    DESKTOP_COMMAND_CLOSE : DESKTOP_COMMAND_RESTORE, id, DESKTOP_VIEW_HOME);
            else local_view(out, dock == DOCK_ITEMS - 1 ? DESKTOP_VIEW_TRASH :
                dock == 4 ? DESKTOP_VIEW_DOCUMENTS : dock == 5 ? DESKTOP_VIEW_PICTURES :
                dock == 6 ? DESKTOP_VIEW_COMPUTER : DESKTOP_VIEW_NETWORK, 1);
        } else { tiger.popup_choice = item; tiger.tab = item == 2; }
    } else if (h->kind == DESKTOP_HIT_DOCK) {
        int id = dock_windows[item];
        if ((mods & RMGUI_INPUT_MOD_CTRL) || item == DOCK_ITEMS - 1) {
            tiger.dock_menu = item; tiger.menu = -1; tiger.popup = 0; tiger.menu_row = 0;
            return;
        }
        if (id == 3) command(out, DESKTOP_COMMAND_OPEN_SETTINGS, -1, DESKTOP_VIEW_HOME);
        else if (id >= 0) command(out,
            (mods & RMGUI_INPUT_MOD_SHIFT) && f->windows[id].state == DESKTOP_WINDOW_OPEN ?
            DESKTOP_COMMAND_MINIMIZE : DESKTOP_COMMAND_RESTORE, id, DESKTOP_VIEW_HOME);
        else local_view(out, item == DOCK_ITEMS - 1 ? DESKTOP_VIEW_TRASH :
            item == 4 ? DESKTOP_VIEW_DOCUMENTS : item == 5 ? DESKTOP_VIEW_PICTURES :
            item == 6 ? DESKTOP_VIEW_COMPUTER : DESKTOP_VIEW_NETWORK, 1);
    } else if (h->kind == DESKTOP_HIT_DESKTOP_ICON) local_view(out, DESKTOP_VIEW_COMPUTER, 1);
    else if (h->window_id == 0) {
        if (item == CONTROL_COLLAPSE) command(out, DESKTOP_COMMAND_TOGGLE_TOOLBAR, 0, DESKTOP_VIEW_HOME);
        else if (item == CONTROL_BACK || item == CONTROL_FORWARD) {
            tiger.history_pos += item == CONTROL_BACK ? -1 : 1;
            local_view(out, tiger.history[tiger.history_pos], 0);
        } else if (item >= CONTROL_ICONS && item <= CONTROL_COLUMNS) {
            tiger.list = item != CONTROL_ICONS;
            command(out, DESKTOP_COMMAND_CHANGE_LOCAL_VIEW, 0,
                tiger.list ? DESKTOP_VIEW_LIST : DESKTOP_VIEW_ICONS);
        } else if (item == CONTROL_ACTION) {
            tiger.menu = 2; tiger.menu_row = 0;
        } else if (item >= CONTROL_SOURCE && item < CONTROL_SOURCE + TIGER_SOURCES) {
            local_view(out, source_views[item - CONTROL_SOURCE], 1);
            tiger.source = item - CONTROL_SOURCE;
        } else if (item >= CONTROL_FILE && item < CONTROL_FILE + TIGER_FILES) {
            if (tiger.selected == item - CONTROL_FILE) open_file(out, tiger.selected);
            else tiger.selected = item - CONTROL_FILE;
        }
    } else if (h->window_id == 4) {
        if (item >= CONTROL_TAB && item < CONTROL_TAB + 2) tiger.tab = item - CONTROL_TAB;
        else if (item == CONTROL_POPUP) {
            tiger.popup ^= 1; tiger.menu = tiger.dock_menu = -1; tiger.menu_row = 0;
        }
        else if (item >= CONTROL_CHECK && item < CONTROL_CHECK + 3) tiger.checks ^= 1u << (item - CONTROL_CHECK);
        else if (item >= CONTROL_RADIO && item < CONTROL_RADIO + 2) tiger.radio = item - CONTROL_RADIO;
        else if (item >= CONTROL_INSTRUMENT && item < CONTROL_INSTRUMENT + 7) tiger.instrument = item - CONTROL_INSTRUMENT;
        else if (item >= CONTROL_CATEGORY && item < CONTROL_CATEGORY + 7) {
            tiger.category = item - CONTROL_CATEGORY; tiger.instrument = 0;
        }
    } else if (h->window_id == 1) taskbar_notifications_change(-1);
    else if (h->window_id == 2 && tiger.reports < UINT_MAX) ++tiger.reports;
    else if (h->window_id == 3) command(out, DESKTOP_COMMAND_OPEN_SETTINGS, -1, DESKTOP_VIEW_HOME);
}

static void dock_target(uint32_t to, uint64_t when)
{
    if (tiger.dock_to == to && (tiger.dock_moving || tiger.dock_progress == to)) return;
    tiger.dock_from = tiger.dock_progress;
    tiger.dock_to = to;
    tiger.dock_started = when;
    tiger.dock_moving = tiger.dock_progress != to;
}

static int dock_holds_focus(void)
{
    return tiger.dock_menu >= 0 ||
           (tiger.keyboard_focus && tiger.focus >= HIT_DOCK && tiger.focus < HIT_DOCK + DOCK_ITEMS) ||
           (tiger.capture >= HIT_DOCK && tiger.capture < HIT_DOCK + DOCK_ITEMS);
}

static void dock_pointer(const desktop_shell_frame_t *f, int x, int y, int inside)
{
    rmgui_rect_t shown = dock_rect(f, tiger.dock_progress), edge = dock_rect(f, 0);
    int over;
    edge.y = f->desktop.y + f->desktop.h - px(f, 4); edge.h = px(f, 4);
    over = inside && (contains(edge, x, y) || (tiger.dock_progress && contains(shown, x, y)));
    if (over || dock_holds_focus()) {
        tiger.outside = 0;
        dock_target(65536, f->time_ms);
    } else if (!tiger.outside) {
        tiger.outside = 1; tiger.outside_since = f->time_ms;
    }
}

static int focus_next(const desktop_shell_frame_t *f, const desktop_shell_layout_t *l, int reverse)
{
    size_t i, at = l->hit_count;
    for (i = 0; i < l->hit_count; ++i) if (l->hits[i].id == tiger.focus) at = i;
    for (i = 0; i < l->hit_count; ++i) {
        const desktop_shell_hit_t *h;
        if (reverse) at = at == 0 || at >= l->hit_count ? l->hit_count - 1 : at - 1;
        else at = at + 1 >= l->hit_count ? 0 : at + 1;
        h = &l->hits[at];
        if (h->disabled || h->kind == DESKTOP_HIT_MENU_ITEM ||
            (h->window_id >= 0 && h->window_id != active_id(f))) continue;
        tiger.focus = h->id; tiger.keyboard_focus = 1;
        return 1;
    }
    return 0;
}

int desktop_tiger_input(const desktop_shell_frame_t *f, const desktop_shell_layout_t *l,
                         const rmgui_input_t *in, desktop_shell_command_t *out)
{
    const desktop_shell_hit_t *h;
    int pointer, x = 0, y = 0;
    if (!f || !l || !in || !out) return -1;
    start();
    command(out, DESKTOP_COMMAND_NONE, -1, DESKTOP_VIEW_HOME);
    pointer = in->kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
        in->kind == RMGUI_INPUT_KIND_POINTER_PRESS || in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE;
    if (pointer) { x = in->u.pointer.x; y = in->u.pointer.y; dock_pointer(f, x, y, 1); }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE || in->kind == RMGUI_INPUT_KIND_FOCUS_OUT) {
        tiger.pressed = tiger.capture = -1;
        tiger.slider.capture = 0;
        (void)rmgui_scroll_input(&tiger.files, in);
        (void)rmgui_scroll_input(&tiger.sources, in);
        (void)rmgui_scroll_input(&tiger.track, in);
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT) {
            tiger.menu = tiger.dock_menu = -1; tiger.popup = 0; tiger.focus = -1;
        }
        else if (!tiger.keyboard_focus && tiger.focus >= HIT_DOCK && tiger.focus < HIT_DOCK + DOCK_ITEMS)
            tiger.focus = -1;
        dock_pointer(f, 0, 0, 0);
        return 1;
    }
    h = find_hit(l, hit_id(4, CONTROL_SLIDER));
    if (h && (tiger.capture == h->id || (pointer && hit_at(f, l, x, y) == h) ||
        (in->kind == RMGUI_INPUT_KIND_KEY && tiger.focus == h->id))) {
        rmgui_style_resolved_t rs;
        if (resolve(RMGUI_STYLE_CLASS_SLIDER, 0, &rs) == 0) {
            rmgui_input_result_t result = rmgui_slider_input(&tiger.slider, &rs, h->rect, in);
            if (result.consumed) {
                tiger.focus = h->id; tiger.capture = tiger.slider.capture ? h->id : -1;
                if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS)
                    command(out, DESKTOP_COMMAND_RAISE, 4, DESKTOP_VIEW_TRACK_INFO);
                return 1;
            }
        }
    }
    {
        rmgui_scroll_t *const panes[] = {&tiger.files, &tiger.sources, &tiger.track};
        const int windows[] = {0, 0, 4}, controls[] = {CONTROL_SCROLL, CONTROL_SCROLL + 2, CONTROL_SCROLL};
        size_t i;
        h = pointer ? hit_at(f, l, x, y) : NULL;
        for (i = 0; i < 3; ++i) {
            rmgui_scroll_t *scroll = panes[i];
            int wheel = in->kind == RMGUI_INPUT_KIND_WHEEL &&
                front_window(f, in->u.wheel.x, in->u.wheel.y) == windows[i] &&
                contains(l->client[windows[i]], in->u.wheel.x, in->u.wheel.y);
            int held = scroll->vertical.dragging || scroll->horizontal.dragging ||
                scroll->vertical.pressed || scroll->horizontal.pressed;
            int over = h && h->window_id == windows[i] &&
                (h->item == controls[i] || (i == 0 && h->item == CONTROL_SCROLL + 1));
            if (wheel && windows[i] == 0)
                wheel = (in->u.wheel.x < file_area(f, l).x) == (i == 1);
            if (held || over || wheel) {
                rmgui_input_result_t result = rmgui_scroll_input(scroll, in);
                if (result.consumed) {
                    tiger.focus = hit_id(windows[i], controls[i]);
                    tiger.capture = result.captured ? tiger.focus : -1;
                    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS)
                        command(out, DESKTOP_COMMAND_RAISE, windows[i], DESKTOP_VIEW_HOME);
                    return 1;
                }
            }
        }
    }
    if (in->kind == RMGUI_INPUT_KIND_TEXT && tiger.focus == hit_id(0, CONTROL_SEARCH)) {
        size_t length = in->u.text.length;
        if (!in->u.text.utf8) return -1;
        if (length > sizeof tiger.search - tiger.search_length - 1)
            length = sizeof tiger.search - tiger.search_length - 1;
        memcpy(tiger.search + tiger.search_length, in->u.text.utf8, length);
        tiger.search_length += length; tiger.search[tiger.search_length] = 0;
        tiger.files.offset_x = tiger.files.offset_y = 0; tiger.selected = -1;
        return 1;
    }
    if (in->kind == RMGUI_INPUT_KIND_KEY) {
        rmgui_input_key_t key = in->u.key.key;
        if (key == RMGUI_INPUT_KEY_ESCAPE) {
            if (!overlay_open() && tiger.focus < 0) return 0;
            tiger.menu = tiger.dock_menu = -1; tiger.popup = 0; tiger.menu_row = -1; tiger.focus = -1;
            return 1;
        }
        if (overlay_open()) {
            int count = overlay_rows();
            if ((key == RMGUI_INPUT_KEY_LEFT || key == RMGUI_INPUT_KEY_RIGHT) && tiger.menu >= 0) {
                tiger.menu = (tiger.menu + (key == RMGUI_INPUT_KEY_LEFT ? TIGER_MENUS - 1 : 1)) % TIGER_MENUS;
                tiger.menu_row = 0;
            } else if (key == RMGUI_INPUT_KEY_DOWN || key == RMGUI_INPUT_KEY_UP)
                tiger.menu_row = (tiger.menu_row + (key == RMGUI_INPUT_KEY_UP ? count - 1 : 1)) % count;
            else if (key == RMGUI_INPUT_KEY_HOME) tiger.menu_row = 0;
            else if (key == RMGUI_INPUT_KEY_END) tiger.menu_row = count - 1;
            else if (key == RMGUI_INPUT_KEY_ENTER || key == RMGUI_INPUT_KEY_SPACE) {
                const desktop_shell_hit_t *item = find_hit(l, HIT_MENU_ITEM + tiger.menu_row);
                if (item) activate(f, item, in->u.key.mods, out);
            }
            return 1;
        }
        if (key == RMGUI_INPUT_KEY_TAB && (in->u.key.mods & RMGUI_INPUT_MOD_CTRL)) {
            tiger.focus = HIT_DOCK; tiger.keyboard_focus = 1;
            dock_target(65536, f->time_ms);
            return 1;
        }
        if (tiger.focus >= HIT_DOCK && tiger.focus < HIT_DOCK + DOCK_ITEMS) {
            if (key == RMGUI_INPUT_KEY_LEFT || key == RMGUI_INPUT_KEY_RIGHT) {
                int item = tiger.focus - HIT_DOCK;
                tiger.focus = HIT_DOCK + (item + (key == RMGUI_INPUT_KEY_LEFT ? DOCK_ITEMS - 1 : 1)) % DOCK_ITEMS;
                tiger.keyboard_focus = 1;
                return 1;
            }
            if (key == RMGUI_INPUT_KEY_UP || key == RMGUI_INPUT_KEY_DOWN) {
                tiger.dock_menu = tiger.focus - HIT_DOCK;
                tiger.menu = -1; tiger.popup = 0; tiger.menu_row = 0;
                return 1;
            }
        }
        if (key == RMGUI_INPUT_KEY_TAB) return focus_next(f, l, (in->u.key.mods & RMGUI_INPUT_MOD_SHIFT) != 0);
        if (tiger.focus == hit_id(0, CONTROL_SEARCH) && key == RMGUI_INPUT_KEY_BACKSPACE) {
            if (tiger.search_length) {
                do { --tiger.search_length; } while (tiger.search_length &&
                    ((unsigned char)tiger.search[tiger.search_length] & 0xc0u) == 0x80u);
                tiger.search[tiger.search_length] = 0;
            }
            return 1;
        }
        h = find_hit(l, tiger.focus);
        if (h && (key == RMGUI_INPUT_KEY_ENTER || key == RMGUI_INPUT_KEY_SPACE ||
            (key == RMGUI_INPUT_KEY_DOWN && h->kind == DESKTOP_HIT_MENU))) {
            activate(f, h, in->u.key.mods, out);
            return 1;
        }
        return 0;
    }
    if (!pointer) return 0;
    h = hit_at(f, l, x, y);
    if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE) {
        if (h && h->kind == DESKTOP_HIT_MENU_ITEM) tiger.menu_row = h->item;
        else if (h && h->kind == DESKTOP_HIT_MENU && tiger.menu >= 0 && tiger.menu != h->item) {
            tiger.menu = h->item; tiger.menu_row = 0;
        }
        return h != NULL || tiger.capture >= 0 || overlay_open() || tiger.dock_moving;
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        if (overlay_open()) {
            if (!h || (h->kind != DESKTOP_HIT_MENU && h->kind != DESKTOP_HIT_MENU_ITEM)) {
                tiger.menu = tiger.dock_menu = -1; tiger.popup = 0; tiger.capture = tiger.pressed = -1;
                return 1;
            }
        }
        if (!h) { tiger.focus = -1; return 0; }
        tiger.focus = h->id;
        tiger.keyboard_focus = 0;
        if (h->disabled) return 1;
        tiger.capture = tiger.pressed = h->id;
        if (h->window_id >= 0)
            command(out, DESKTOP_COMMAND_RAISE, h->window_id, DESKTOP_VIEW_HOME);
        return 1;
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
        int pressed = tiger.pressed;
        tiger.capture = tiger.pressed = -1;
        if (h && h->id == pressed) activate(f, h, g.pointer_mods, out);
        return pressed >= 0;
    }
    return 0;
}

desktop_shell_animation_t desktop_tiger_advance(const desktop_shell_frame_t *f)
{
    desktop_shell_animation_t result = {0};
    rmgui_rect_t before, after;
    uint32_t old;
    uint64_t elapsed;
    if (!f || f->scale_percent <= 0) return result;
    start();
    before = dock_rect(f, tiger.dock_progress);
    old = tiger.dock_progress;
    dock_pointer(f, f->pointer_x, f->pointer_y, f->pointer_inside);
    if (tiger.outside && !dock_holds_focus() && f->time_ms >= tiger.outside_since &&
        f->time_ms - tiger.outside_since >= 300)
        dock_target(0, tiger.outside_since + 300);
    if (tiger.dock_moving) {
        uint32_t duration = tiger.dock_to ? 180 : 150;
        elapsed = f->time_ms >= tiger.dock_started ? f->time_ms - tiger.dock_started : 0;
        if (!f->motion_enabled || elapsed >= duration) {
            tiger.dock_progress = tiger.dock_to; tiger.dock_moving = 0;
        } else {
            uint64_t t = elapsed * 65536 / duration;
            uint64_t eased = tiger.dock_to ?
                65536 - ((65536 - t) * (65536 - t) / 65536) * (65536 - t) / 65536 :
                t * t / 65536 * t / 65536;
            tiger.dock_progress = (uint32_t)((int64_t)tiger.dock_from +
                ((int64_t)tiger.dock_to - tiger.dock_from) * (int64_t)eased / 65536);
        }
    }
    if (f->time_ms > tiger.last_step) {
        rmgui_scroll_t *const panes[] = {&tiger.files, &tiger.sources, &tiger.track};
        uint64_t dt = f->time_ms - tiger.last_step;
        size_t i;
        for (i = 0; i < 3; ++i)
            if (rmgui_scroll_step(panes[i], dt > UINT16_MAX ? UINT16_MAX : (uint16_t)dt))
                result.damage = union_rect(result.damage, f->windows[i == 2 ? 4 : 0].chrome.content);
    }
    tiger.last_step = f->time_ms;
    if (old != tiger.dock_progress) {
        after = dock_rect(f, tiger.dock_progress);
        before = rmgui_rect_intersect(before, f->desktop);
        after = rmgui_rect_intersect(after, f->desktop);
        result.damage = union_rect(result.damage, union_rect(before, after));
    }
    result.active = tiger.dock_moving ||
        (tiger.outside && tiger.dock_progress && !dock_holds_focus()) ||
        tiger.files.vertical.repeat_ms || tiger.files.horizontal.repeat_ms ||
        tiger.sources.vertical.repeat_ms || tiger.track.vertical.repeat_ms;
    return result;
}

void desktop_tiger_receipt(const desktop_shell_frame_t *f, const desktop_shell_layout_t *l,
                           desktop_shell_receipt_t *out)
{
    if (!f || !l || !out) return;
    memset(out, 0, sizeof *out);
    out->menu_bar = l->menu_bar; out->dock = l->dock; out->menu = l->menu;
    out->menu_content = l->menu;
    out->menu_open = overlay_open();
    out->focused_hit = overlay_open() ? HIT_MENU_ITEM + tiger.menu_row : tiger.focus;
    out->captured_hit = tiger.capture;
    out->dock_progress_q16 = tiger.dock_progress;
    out->menu_progress_q16 = out->menu_open ? 65536 : 0;
    out->art_generation = f->art ? f->art->generation : 0;
    out->skin_generation = f->skin ? f->skin->generation : 0;
    out->animating = tiger.dock_moving ||
        (tiger.outside && tiger.dock_progress && !dock_holds_focus());
}
