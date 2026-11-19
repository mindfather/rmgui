#include "rmgui_showcase_desktop_shell.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

enum {
    HIT_START = 1, HIT_TRASH = 2, HIT_TASK = 20,
    HIT_TRAY = 30, HIT_PROGRAM = 100, HIT_LINK = 120,
    HIT_ALL = 140, HIT_START_SEARCH, HIT_POWER, HIT_POWER_ARROW, HIT_LOCK, HIT_UNLOCK,
    HIT_BACK = 200, HIT_FORWARD, HIT_ADDRESS, HIT_SEARCH,
    HIT_FEATURE = 210, HIT_WELCOME_LINK = 220,
    HIT_CHECK = 300, HIT_RADIO_FIRST, HIT_RADIO_SECOND, HIT_SLIDER,
    HIT_APPLY, HIT_DISMISS, HIT_SETTINGS
};

typedef struct {
    const char *label;
    desktop_icon_id_t icon;
    int window_id;
    desktop_shell_view_t view;
} vista_item_t;

static const vista_item_t programs[] = {
    {"Welcome Center", DESKTOP_ICON_COMPUTER, 0, DESKTOP_VIEW_HOME},
    {"Volume", DESKTOP_ICON_VOLUME, 4, DESKTOP_VIEW_CONTROLS},
    {"Notifications", DESKTOP_ICON_NOTIFICATIONS, 1, DESKTOP_VIEW_HOME},
    {"Diagnostics", DESKTOP_ICON_DIAGNOSTICS, 2, DESKTOP_VIEW_HOME},
    {"Settings", DESKTOP_ICON_SETTINGS, 3, DESKTOP_VIEW_HOME},
    {"Controls", DESKTOP_ICON_MUSIC, 4, DESKTOP_VIEW_CONTROLS},
    {"Documents", DESKTOP_ICON_DOCUMENTS, 0, DESKTOP_VIEW_DOCUMENTS},
    {"Pictures", DESKTOP_ICON_PICTURES, 0, DESKTOP_VIEW_PICTURES},
    {"Music", DESKTOP_ICON_MUSIC, 0, DESKTOP_VIEW_MUSIC},
    {"Computer", DESKTOP_ICON_COMPUTER, 0, DESKTOP_VIEW_COMPUTER},
    {"Network", DESKTOP_ICON_NETWORK, 0, DESKTOP_VIEW_NETWORK}
};
static const vista_item_t navigation[] = {
    {"Documents", DESKTOP_ICON_DOCUMENTS, 0, DESKTOP_VIEW_DOCUMENTS},
    {"Pictures", DESKTOP_ICON_PICTURES, 0, DESKTOP_VIEW_PICTURES},
    {"Music", DESKTOP_ICON_MUSIC, 0, DESKTOP_VIEW_MUSIC},
    {"Games", DESKTOP_ICON_MUSIC, 4, DESKTOP_VIEW_CONTROLS},
    {"Computer", DESKTOP_ICON_COMPUTER, 0, DESKTOP_VIEW_COMPUTER},
    {"Network", DESKTOP_ICON_NETWORK, 0, DESKTOP_VIEW_NETWORK},
    {"Control Panel", DESKTOP_ICON_SETTINGS, 3, DESKTOP_VIEW_HOME},
    {"Settings", DESKTOP_ICON_SETTINGS, 3, DESKTOP_VIEW_HOME}
};
static const vista_item_t welcome_links[] = {
    {"Transfer files and settings", DESKTOP_ICON_DOCUMENTS, 0, DESKTOP_VIEW_DOCUMENTS},
    {"Add a new user", DESKTOP_ICON_USER, 3, DESKTOP_VIEW_HOME},
    {"What's new in this showcase", DESKTOP_ICON_COMPUTER, 2, DESKTOP_VIEW_HOME},
    {"Personalize your desktop", DESKTOP_ICON_SETTINGS, 3, DESKTOP_VIEW_HOME},
    {"Explore local pictures", DESKTOP_ICON_PICTURES, 0, DESKTOP_VIEW_PICTURES},
    {"Adjust sound and controls", DESKTOP_ICON_VOLUME, 4, DESKTOP_VIEW_CONTROLS},
    {"View local notifications", DESKTOP_ICON_NOTIFICATIONS, 1, DESKTOP_VIEW_HOME},
    {"Browse your computer", DESKTOP_ICON_COMPUTER, 0, DESKTOP_VIEW_COMPUTER}
};

static struct {
    int menu_open, all_programs, focused, captured, details, checked, radio;
    int applied, locked, power_open, start_scroll, popup;
    char start_search[64], search[64];
    desktop_shell_view_t history[16];
    int history_count, history_pos;
    rmgui_slider_t slider;
    uint64_t transition_start;
    unsigned transitioning;
    rmgui_rect_t transition_bounds;
    rmgui_layer_t menu_layer;
} vista = {.focused = -1, .captured = -1, .checked = 1,
           .history_count = 1, .slider = {0, 100, 65, 0, 0}};

static int paint_origin_x, paint_origin_y;

static rmgui_color_t blend(rmgui_color_t a, rmgui_color_t b, unsigned weight)
{
    return (rmgui_color_t){
        (uint8_t)(((256 - weight) * a.r + weight * b.r) / 256),
        (uint8_t)(((256 - weight) * a.g + weight * b.g) / 256),
        (uint8_t)(((256 - weight) * a.b + weight * b.b) / 256), a.a};
}

static rmgui_color_t dark_glass(const desktop_shell_frame_t *f,
                                 desktop_chrome_role_t role, unsigned weight)
{
    const sk_material_palette_t *p = &f->skin->palette;
    rmgui_color_t dark = p->foreground;
    if ((unsigned)dark.r + dark.g + dark.b >
        (unsigned)p->background.r + p->background.g + p->background.b) dark = p->background;
    return blend(f->art->chrome[role], dark, weight);
}

static int luminance(rmgui_color_t c)
{
    return (54 * c.r + 183 * c.g + 19 * c.b) / 256;
}

static rmgui_color_t ink_on(const desktop_shell_frame_t *f, rmgui_color_t face)
{
    int a = luminance(face) - luminance(f->skin->palette.foreground);
    int b = luminance(face) - luminance(f->skin->palette.background);
    return a * a > b * b ? f->skin->palette.foreground : f->skin->palette.background;
}

static uint32_t menu_progress(const desktop_shell_frame_t *f)
{
    uint64_t elapsed;
    uint32_t progress;
    if (!vista.transitioning || !f->motion_enabled) return vista.menu_open ? 65536u : 0u;
    elapsed = f->time_ms >= vista.transition_start ? f->time_ms - vista.transition_start : 0;
    progress = elapsed >= 120 ? 65536u : (uint32_t)(elapsed * 65536u / 120u);
    return vista.menu_open ? progress : 65536u - progress;
}

static int px(const desktop_shell_frame_t *f, int n)
{
    return rescale_px(n, 100, f->scale_percent);
}

static int feature_height(const desktop_shell_frame_t *f, rmgui_rect_t client)
{
    int height = client.h - px(f, 80);
    if (height > px(f, 124)) height = px(f, 124);
    if (height < px(f, 72)) height = px(f, 72);
    return height;
}

static rmgui_rect_t box(int x, int y, int w, int h)
{
    return (rmgui_rect_t){x, y, w, h};
}


static int contains(rmgui_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
           (int64_t)x - r.x < r.w && (int64_t)y - r.y < r.h;
}

static const desktop_shell_hit_t *hit_id(const desktop_shell_layout_t *l, int id)
{
    size_t i;
    for (i = 0; i < l->hit_count; ++i)
        if (l->hits[i].id == id) return &l->hits[i];
    return NULL;
}

static rmgui_rect_t hit_rect(const desktop_shell_layout_t *l, int id)
{
    const desktop_shell_hit_t *h = hit_id(l, id);
    return h != NULL ? h->rect : box(0, 0, 0, 0);
}

static int add_hit(desktop_shell_layout_t *l, int id, int window,
                   desktop_shell_hit_kind_t kind, int item, rmgui_rect_t r, int disabled)
{
    if (r.w <= 0 || r.h <= 0) return 0;
    if (l->hit_count == DESKTOP_SHELL_MAX_HITS) return -1;
    l->hits[l->hit_count++] = (desktop_shell_hit_t){id, window, item, kind, r, (uint8_t)disabled};
    return 0;
}

static int matches(const char *text, const char *query)
{
    size_t i, j, length = strlen(query);
    if (!length) return 1;
    for (i = 0; text[i]; ++i) {
        for (j = 0; j < length && text[i + j] &&
             tolower((unsigned char)text[i + j]) == tolower((unsigned char)query[j]); ++j) {}
        if (j == length) return 1;
    }
    return 0;
}

static const char *view_name(desktop_shell_view_t view)
{
    switch (view) {
    case DESKTOP_VIEW_DOCUMENTS: return "Documents";
    case DESKTOP_VIEW_PICTURES: return "Pictures";
    case DESKTOP_VIEW_MUSIC: return "Music";
    case DESKTOP_VIEW_COMPUTER: return "Computer";
    case DESKTOP_VIEW_NETWORK: return "Network";
    case DESKTOP_VIEW_TRASH: return "Recycle Bin";
    default: return "Welcome Center";
    }
}

static const vista_item_t *content_items(const desktop_shell_frame_t *f, size_t *count)
{
    if (f->windows[0].view == DESKTOP_VIEW_HOME) {
        *count = sizeof welcome_links / sizeof welcome_links[0];
        return welcome_links;
    }
    *count = sizeof navigation / sizeof navigation[0];
    return navigation;
}

static void menu_panes(const desktop_shell_frame_t *f, const desktop_shell_layout_t *l,
                        rmgui_rect_t *left, rmgui_rect_t *right)
{
    rmgui_rect_t inner = inset(l->menu, px(f, 6));
    int width = px(f, 200);
    if (width > inner.w * 2 / 3) width = inner.w * 2 / 3;
    *left = box(inner.x, inner.y, width, inner.h);
    *right = box(inner.x + width + px(f, 2), inner.y,
                 inner.w - width - px(f, 2), inner.h);
}

static int menu_header_height(const desktop_shell_frame_t *f, rmgui_rect_t right)
{
    return px(f, right.h < px(f, 246) ? 24 : 60);
}

void desktop_vista_reset(void)
{
    rmgui_layer_free(&vista.menu_layer);
    memset(&vista, 0, sizeof vista);
    vista.focused = vista.captured = -1;
    vista.checked = 1;
    vista.history_count = 1;
    vista.history[0] = DESKTOP_VIEW_HOME;
    vista.slider = (rmgui_slider_t){0, 100, 65, 0, 0};
}

void desktop_vista_open_popup(int window_id)
{
    if (window_id != 1 && window_id != 4) return;
    vista.popup = window_id;
    vista.menu_open = vista.power_open = 0;
    vista.transitioning = 0;
    vista.captured = -1;
    vista.slider = (rmgui_slider_t){0, 100, vista.slider.value, 0, 0};
    vista.focused = window_id == 1 ? HIT_DISMISS : HIT_SLIDER;
}

static rmgui_rect_t start_bounds(const desktop_shell_frame_t *f, const desktop_shell_layout_t *l)
{
    int height = px(f, 402), width = px(f, 326);
    if (height > l->work_area.h - px(f, 8)) height = l->work_area.h - px(f, 8);
    if (width > f->desktop.w) width = f->desktop.w;
    return box(f->desktop.x, l->taskbar.y - height, width, height);
}

static int arrange_start(const desktop_shell_frame_t *f, desktop_shell_layout_t *l)
{
    rmgui_rect_t left, right;
    int row = 0, y, i, header;
    if (!vista.menu_open && !vista.transitioning) return 0;
    l->menu = start_bounds(f, l);
    menu_panes(f, l, &left, &right);
    header = menu_header_height(f, right);
    y = left.y + px(f, 4);
    if (vista.locked)
        return add_hit(l, HIT_UNLOCK, -1, DESKTOP_HIT_MENU_ITEM, 0,
                       box(left.x + px(f, 8), y + px(f, 64), left.w - px(f, 16), px(f, 24)), 0);
    for (i = 0; i < (vista.all_programs || vista.start_search[0] ? 11 : 9); ++i) {
        rmgui_rect_t r;
        if (!matches(programs[i].label, vista.start_search)) continue;
        if (row++ < vista.start_scroll) continue;
        r = box(left.x, y + (row - 1 - vista.start_scroll) * px(f, 28), left.w, px(f, 28));
        if (r.y + r.h > left.y + left.h - px(f, 54)) break;
        if (add_hit(l, HIT_PROGRAM + i, -1, DESKTOP_HIT_MENU_ITEM, i, r, 0)) return -1;
    }
    if (add_hit(l, HIT_ALL, -1, DESKTOP_HIT_MENU_ITEM, 0,
                box(left.x, left.y + left.h - px(f, 50), left.w, px(f, 24)), 0) ||
        add_hit(l, HIT_START_SEARCH, -1, DESKTOP_HIT_SEARCH, 0,
                box(left.x + px(f, 3), left.y + left.h - px(f, 24), left.w - px(f, 6), px(f, 22)), 0)) return -1;
    for (i = 0; i < 8; ++i) {
        int stride = (right.h - header - px(f, 26)) / 8;
        if (stride > px(f, 32)) stride = px(f, 32);
        if (add_hit(l, HIT_LINK + i, -1, DESKTOP_HIT_MENU_ITEM, i,
            box(right.x + px(f, 4), right.y + header + i * stride,
                right.w - px(f, 8), stride), 0)) return -1;
    }
    if (add_hit(l, HIT_POWER, -1, DESKTOP_HIT_MENU_ITEM, 0,
                 box(right.x + px(f, 6), right.y + right.h - px(f, 24), right.w - px(f, 30), px(f, 22)), 0) ||
        add_hit(l, HIT_POWER_ARROW, -1, DESKTOP_HIT_MENU_ITEM, 0,
                 box(right.x + right.w - px(f, 24), right.y + right.h - px(f, 24), px(f, 20), px(f, 22)), 0)) return -1;
    if (vista.power_open && add_hit(l, HIT_LOCK, -1, DESKTOP_HIT_MENU_ITEM, 0,
        box(right.x, right.y + right.h - px(f, 54), right.w, px(f, 26)), 0)) return -1;
    return 0;
}

static int arrange_welcome(const desktop_shell_frame_t *f, desktop_shell_layout_t *l)
{
    rmgui_rect_t c = l->client[0], bar;
    const vista_item_t *items;
    size_t count, i;
    int x, row = 0, address_w, search_w = px(f, 120);
    l->status[0] = box(c.x, c.y + c.h - px(f, 20), c.w, px(f, 20));
    c.h -= l->status[0].h;
    l->toolbar[0] = box(c.x, c.y, c.w, px(f, 24));
    bar = l->toolbar[0];
    c.y += bar.h; c.h -= bar.h;
    if (c.h <= 0 || c.w < px(f, 180)) return -1;
    l->client[0] = c;
    x = bar.x + px(f, 4);
    if (add_hit(l, HIT_BACK, 0, DESKTOP_HIT_TOOLBAR, 0,
                  box(x, bar.y + px(f, 2), px(f, 20), px(f, 20)), vista.history_pos == 0) ||
        add_hit(l, HIT_FORWARD, 0, DESKTOP_HIT_TOOLBAR, 1,
                  box(x + px(f, 24), bar.y + px(f, 2), px(f, 20), px(f, 20)),
                  vista.history_pos + 1 >= vista.history_count)) return -1;
    x += px(f, 56);
    if (search_w > (bar.w - px(f, 76)) / 3) search_w = (bar.w - px(f, 76)) / 3;
    address_w = bar.x + bar.w - px(f, 8) - x - search_w - px(f, 4);
    if (add_hit(l, HIT_ADDRESS, 0, DESKTOP_HIT_TOOLBAR, 2,
                 box(x, bar.y + px(f, 1), address_w, px(f, 21)), 0) ||
        add_hit(l, HIT_SEARCH, 0, DESKTOP_HIT_SEARCH, 1,
                 box(x + address_w + px(f, 4), bar.y + px(f, 1), search_w, px(f, 21)), 0)) return -1;
    if (add_hit(l, HIT_FEATURE, 0, DESKTOP_HIT_CONTENT_ITEM, 0,
                 box(c.x + c.w - px(f, 136), c.y + px(f, 9), px(f, 128), px(f, 20)), 0)) return -1;
    if (f->windows[0].view == DESKTOP_VIEW_TRASH) return 0;
    items = content_items(f, &count);
    for (i = 0; i < count; ++i) {
        int column, line;
        rmgui_rect_t r;
        if (!matches(items[i].label, vista.search)) continue;
        column = row % 2; line = row / 2;
        r = box(c.x + px(f, 14) + column * (c.w - px(f, 28)) / 2,
                c.y + feature_height(f, c) + px(f, 10) + line * px(f, 54),
                (c.w - px(f, 28)) / 2, px(f, 44));
        ++row;
        if (r.y + r.h > c.y + c.h) continue;
        if (add_hit(l, HIT_WELCOME_LINK + (int)i, 0, DESKTOP_HIT_CONTENT_ITEM, (int)i, r, 0)) return -1;
    }
    return 0;
}

static int arrange_controls(const desktop_shell_frame_t *f, desktop_shell_layout_t *l, int id)
{
    rmgui_rect_t c = l->client[id];
    if (id == 3)
        return add_hit(l, HIT_SETTINGS, id, DESKTOP_HIT_CONTENT_ITEM, 0,
            box(c.x + px(f, 14), c.y + px(f, 96), c.w - px(f, 28), px(f, 24)), 0);
    return 0;
}

static int arrange_popup(const desktop_shell_frame_t *f, desktop_shell_layout_t *l)
{
    rmgui_rect_t anchor, c;
    int width = px(f, vista.popup == 1 ? 260 : 244);
    int height = px(f, vista.popup == 1 ? 134 : 224);
    int x, y, w;
    if (!vista.popup) return 0;
    anchor = hit_rect(l, HIT_TRAY + (vista.popup == 1 ? 1 : 0));
    if (width > f->desktop.w - px(f, 8)) width = f->desktop.w - px(f, 8);
    if (height > l->work_area.h - px(f, 8)) height = l->work_area.h - px(f, 8);
    l->menu = box(anchor.x + anchor.w / 2 - width / 2,
                  l->taskbar.y - px(f, 6) - height, width, height);
    if (l->menu.x + width > f->desktop.x + f->desktop.w - px(f, 4))
        l->menu.x = f->desktop.x + f->desktop.w - px(f, 4) - width;
    if (l->menu.x < f->desktop.x + px(f, 4)) l->menu.x = f->desktop.x + px(f, 4);
    c = inset(l->menu, px(f, 8));
    l->client[vista.popup] = c;
    x = c.x + px(f, 6); y = c.y + px(f, 38); w = c.w - px(f, 12);
    if (vista.popup == 1)
        return add_hit(l, HIT_DISMISS, -1, DESKTOP_HIT_CONTENT_ITEM, 0,
            box(x, c.y + c.h - px(f, 30), w, px(f, 24)), taskbar_notification_count() == 0);
    if (add_hit(l, HIT_CHECK, -1, DESKTOP_HIT_CONTENT_ITEM, 0, box(x, y, w, px(f, 24)), 0) ||
        add_hit(l, HIT_RADIO_FIRST, -1, DESKTOP_HIT_CONTENT_ITEM, 1,
            box(x, y + px(f, 28), w / 2, px(f, 24)), 0) ||
        add_hit(l, HIT_RADIO_SECOND, -1, DESKTOP_HIT_CONTENT_ITEM, 2,
            box(x + w / 2, y + px(f, 28), w - w / 2, px(f, 24)), 0) ||
        add_hit(l, HIT_SLIDER, -1, DESKTOP_HIT_CONTENT_ITEM, 3,
            box(x, y + px(f, 64), w, px(f, 22)), 0) ||
        add_hit(l, HIT_APPLY, -1, DESKTOP_HIT_CONTENT_ITEM, 4,
            box(x + w - px(f, 82), c.y + c.h - px(f, 30), px(f, 82), px(f, 24)), 0)) return -1;
    return 0;
}


int desktop_vista_arrange(const desktop_shell_frame_t *f, desktop_shell_layout_t *out)
{
    static desktop_shell_layout_t l;
    int i, count = 0, x, entry_width, available, diameter;
    if (f == NULL || out == NULL || f->art == NULL || f->skin == NULL ||
        f->scale_percent <= 0 || f->window_count > DESKTOP_SHELL_MAX_WINDOWS ||
        f->desktop.w < px(f, 360) || f->desktop.h < px(f, 220)) return -1;
    if (vista.menu_layer.surface.width != px(f, 326) ||
        vista.menu_layer.surface.height != px(f, 426)) {
        rmgui_layer_t replacement = {0};
        if (rmgui_layer_alloc(&replacement, px(f, 326), px(f, 426), 0) != 0) return -1;
        rmgui_layer_free(&vista.menu_layer);
        vista.menu_layer = replacement;
    }
    memset(&l, 0, sizeof l);
    l.taskbar = box(f->desktop.x, f->desktop.y + f->desktop.h - px(f, 24), f->desktop.w, px(f, 24));
    l.work_area = box(f->desktop.x, f->desktop.y, f->desktop.w, f->desktop.h - l.taskbar.h);
    diameter = (10 * l.taskbar.h + 4) / 9;
    if (add_hit(&l, HIT_START, -1, DESKTOP_HIT_START, 0,
                 box(f->desktop.x + px(f, 4), l.taskbar.y + l.taskbar.h - diameter, diameter, diameter), 0) ||
        add_hit(&l, HIT_TRASH, -1, DESKTOP_HIT_DESKTOP_ICON, 0,
                 box(f->desktop.x + px(f, 8), f->desktop.y + px(f, 8), px(f, 76), px(f, 58)), 0)) return -1;
    for (i = 0; i < 4; ++i) {
        int id = i == 2 ? 2 : 3;
        if (i >= 2 && id < (int)f->window_count && f->windows[id].state != DESKTOP_WINDOW_CLOSED) continue;
        if (add_hit(&l, HIT_TRAY + i, -1, DESKTOP_HIT_TRAY, i,
             box(l.taskbar.x + l.taskbar.w - px(f, 132 - i * 20), l.taskbar.y + px(f, 4), px(f, 16), px(f, 16)), 0)) return -1;
    }
    for (i = 0; i < (int)f->window_count; ++i)
        if (i != 1 && i != 4 && f->windows[i].state != DESKTOP_WINDOW_CLOSED) ++count;
    x = l.hits[0].rect.x + diameter + px(f, 8);
    available = l.taskbar.x + l.taskbar.w - px(f, 144) - x;
    entry_width = count ? available / count : px(f, 140);
    if (entry_width > px(f, 140)) entry_width = px(f, 140);
    if (count && entry_width < px(f, 84)) return -1;
    for (i = 0; i < (int)f->window_count; ++i) {
        const desktop_shell_window_t *w = &f->windows[i];
        if (i == 1 || i == 4) continue;
        if (w->state != DESKTOP_WINDOW_CLOSED) {
            if (add_hit(&l, HIT_TASK + i, i, DESKTOP_HIT_TASK, i,
                         box(x, l.taskbar.y, entry_width, l.taskbar.h), 0)) return -1;
            x += entry_width;
        }
        if (w->state != DESKTOP_WINDOW_OPEN) continue;
        l.client[i] = w->chrome.content;
        if (i == 0 ? arrange_welcome(f, &l) : arrange_controls(f, &l, i)) return -1;
    }
    if (vista.popup ? arrange_popup(f, &l) : arrange_start(f, &l)) return -1;
    *out = l;
    return 0;
}

static void fill(rmgui_target_t *t, int prepare, rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t color)
{
    r = rmgui_rect_intersect(r, clip);
    r.x -= paint_origin_x; r.y -= paint_origin_y;
    if (r.w > 0 && r.h > 0) showcase_rmgui_draw_fill_rect(t, prepare, r, color);
}

static void rounded(rmgui_target_t *t, int p, rmgui_rect_t r, int radius,
                    rmgui_rect_t clip, rmgui_color_t color)
{
    r.x -= paint_origin_x; r.y -= paint_origin_y;
    clip.x -= paint_origin_x; clip.y -= paint_origin_y;
    if (desktop_shell_round_fill(t, p, r, radius, clip, color) < 0)
        note_diagnostic("Vista rounded surface refused");
}

static void text(rmgui_target_t *t, int prepare, const desktop_shell_frame_t *f,
                 rmgui_rect_t r, rmgui_rect_t clip, const char *s, rmgui_color_t ink)
{
    r.x -= paint_origin_x; r.y -= paint_origin_y;
    clip.x -= paint_origin_x; clip.y -= paint_origin_y;
    showcase_rmgui_paint_text(t, prepare, &g.font, r, clip, r.x, r.y,
                             s, strlen(s), px(f, 12), ink);
}

static void outline(rmgui_target_t *t, int p, rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t ink)
{
    fill(t, p, box(r.x, r.y, r.w, 1), clip, ink);
    fill(t, p, box(r.x, r.y + r.h - 1, r.w, 1), clip, ink);
    fill(t, p, box(r.x, r.y, 1, r.h), clip, ink);
    fill(t, p, box(r.x + r.w - 1, r.y, 1, r.h), clip, ink);
}

static void gradient(rmgui_target_t *t, int p, rmgui_rect_t r, rmgui_rect_t clip,
                       rmgui_color_t top, rmgui_color_t middle, rmgui_color_t bottom)
{
    rmgui_rect_t visible = rmgui_rect_intersect(r, clip);
    int skip = visible.y - r.y;
    rmgui_draw_vgrad_stop_t stops[4] = {
        {-skip, top}, {r.h / 2 - 1 - skip, middle},
        {r.h / 2 - skip, bottom}, {r.h - 1 - skip, bottom}
    };
    visible.x -= paint_origin_x; visible.y -= paint_origin_y;
    if (visible.w > 0 && visible.h > 0) showcase_rmgui_draw_vgrad(t, p, visible, stops, 4);
}

static void rounded_glass(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                           rmgui_rect_t r, rmgui_rect_t clip)
{
    static const int cuts[7] = {4, 2, 1, 1, 0, 0, 0};
    rmgui_color_t top = dark_glass(f, DESKTOP_CHROME_NAV_TOP, 176);
    rmgui_color_t middle = dark_glass(f, DESKTOP_CHROME_NAV_MIDDLE, 208);
    rmgui_color_t bottom = dark_glass(f, DESKTOP_CHROME_NAV_BOTTOM, 224);
    rmgui_corner_radii_t radii;
    rmgui_rect_t local, local_clip;
    int y, radius = px(f, 7);
    gradient(t, p, r, rmgui_rect_intersect(clip,
        box(r.x, r.y + radius, r.w, r.h - 2 * radius)), top, middle, bottom);
    for (y = 0; y < radius; ++y) {
        int cut = px(f, cuts[y * 7 / radius]);
        rmgui_rect_t row = box(r.x + cut, r.y + y, r.w - 2 * cut, 1);
        gradient(t, p, r, rmgui_rect_intersect(clip, row), top, middle, bottom);
        row.y = r.y + r.h - y - 1;
        gradient(t, p, r, rmgui_rect_intersect(clip, row), top, middle, bottom);
    }
    local = r; local.x -= paint_origin_x; local.y -= paint_origin_y;
    local_clip = clip; local_clip.x -= paint_origin_x; local_clip.y -= paint_origin_y;
    radii = (rmgui_corner_radii_t){radius, radius, radius, radius};
    if (showcase_rmgui_draw_stroke_rounded(t, p, local_clip, local, radii, 65536,
        f->art->chrome[DESKTOP_CHROME_EDGE], RMGUI_DRAW_MODE_OVER) != 0)
        note_diagnostic("Vista Start menu rim refused");
}

static void image(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                  rmgui_rect_t src, rmgui_rect_t r, rmgui_rect_t clip)
{
    if (!desktop_art_pin_atlas(t, p, f->art)) return;
    r.x -= paint_origin_x; r.y -= paint_origin_y;
    clip.x -= paint_origin_x; clip.y -= paint_origin_y;
    showcase_rmgui_fb_blit_masked(t, p, f->art->atlas, src, r, clip, r, 0,
                                  (rmgui_color_t){255, 255, 255, 255});
}

static void icon(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                 desktop_icon_id_t id, desktop_icon_size_t size, int x, int y, rmgui_rect_t clip)
{
    image(t, p, f, desktop_art_icon(f->art, id, size), box(x, y, px(f, size), px(f, size)), clip);
}

static void mask(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                 desktop_mask_id_t id, rmgui_rect_t r, rmgui_rect_t clip)
{
    image(t, p, f, desktop_art_mask(f->art, id, DESKTOP_ICON_SIZE_16), r, clip);
}

static rmgui_style_states_t hit_states(const desktop_shell_frame_t *f, const desktop_shell_hit_t *h)
{
    rmgui_style_states_t states = 0;
    if (h == NULL) return states;
    if (h->disabled) return RMGUI_STYLE_STATE_DISABLED;
    if (f->pointer_inside && contains(h->rect, f->pointer_x, f->pointer_y)) states |= RMGUI_STYLE_STATE_HOVER;
    if (vista.focused == h->id) states |= RMGUI_STYLE_STATE_FOCUSED;
    if (vista.captured == h->id) states |= RMGUI_STYLE_STATE_PRESSED;
    return states;
}
rmgui_style_states_t desktop_vista_hit_state(const desktop_shell_frame_t *f,
                                            const desktop_shell_hit_t *h)
{
    rmgui_style_states_t states = hit_states(f, h);
    if (h->kind == DESKTOP_HIT_TASK && h->window_id >= 0)
        states |= (unsigned)f->windows[h->window_id].active << 20 |
            (unsigned)f->windows[h->window_id].state << 21;
    if (h->id == HIT_START_SEARCH) {
        uint32_t hash = 2166136261u;
        for (size_t i = 0; vista.start_search[i] != '\0'; ++i)
            hash = (hash ^ (unsigned char)vista.start_search[i]) * 16777619u;
        states ^= hash & 0xffffff00u;
    }
    if (h->id == HIT_ALL)
        states |= (unsigned)vista.all_programs << 20;
    if (h->id == HIT_CHECK) states |= (unsigned)vista.checked << 20;
    if (h->id == HIT_RADIO_FIRST || h->id == HIT_RADIO_SECOND)
        states |= (unsigned)vista.radio << 20;
    if (h->id == HIT_SLIDER) states |= (unsigned)vista.slider.value << 20;
    if (h->id == HIT_APPLY) states |= (unsigned)vista.applied << 20;
    if (h->kind == DESKTOP_HIT_TRAY) states |= (unsigned)vista.popup << 20;
    return states;
}

uint64_t desktop_vista_client_key(int id)
{
    uint64_t key = 14695981039346656037ull;
#define CLIENT_KEY(value) key = (key ^ (uint64_t)(value)) * 1099511628211ull
    if (id == 0) {
        CLIENT_KEY(vista.details);
        for (size_t i = 0; i < sizeof vista.search; ++i) { CLIENT_KEY((unsigned char)vista.search[i]); }
    } else if (id == 1) {
        CLIENT_KEY(taskbar_notification_count());
    } else if (id == 4) {
        CLIENT_KEY(vista.checked); CLIENT_KEY(vista.radio);
        CLIENT_KEY(vista.applied); CLIENT_KEY(vista.slider.value);
    }
#undef CLIENT_KEY
    return key;
}


static void focus(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                  const desktop_shell_hit_t *h, rmgui_rect_t clip, rmgui_color_t ink)
{
    int x, y, step = px(f, 2);
    rmgui_rect_t r;
    if (h == NULL || h->id != vista.focused) return;
    r = inset(h->rect, px(f, 2));
    for (x = r.x; x < r.x + r.w; x += step) {
        fill(t, p, box(x, r.y, 1, 1), clip, ink);
        fill(t, p, box(x, r.y + r.h - 1, 1, 1), clip, ink);
    }
    for (y = r.y; y < r.y + r.h; y += step) {
        fill(t, p, box(r.x, y, 1, 1), clip, ink);
        fill(t, p, box(r.x + r.w - 1, y, 1, 1), clip, ink);
    }
}

static void row_face(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                       const desktop_shell_hit_t *h, rmgui_rect_t clip, int dark)
{
    rmgui_style_states_t states = hit_states(f, h);
    if (states & (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED | RMGUI_STYLE_STATE_FOCUSED)) {
        fill(t, p, inset(h->rect, 1), clip, dark ? dark_glass(f, DESKTOP_CHROME_NAV_TOP, 144) : f->skin->palette.surface);
        outline(t, p, inset(h->rect, 1), clip, f->skin->palette.accent);
    }
    focus(t, p, f, h, clip, dark ? f->art->chrome[DESKTOP_CHROME_LIGHT_INK] : f->skin->palette.foreground);
}

static void field(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                   const desktop_shell_hit_t *h, rmgui_rect_t clip, const char *value, const char *hint, int search)
{
    rmgui_rect_t r;
    if (h == NULL) return;
    fill(t, p, h->rect, clip, f->skin->palette.background);
    outline(t, p, h->rect, clip, vista.focused == h->id ? f->skin->palette.focus : f->skin->palette.border);
    r = inset(h->rect, px(f, 3));
    if (search) {
        mask(t, p, f, DESKTOP_MASK_MAGNIFIER,
             box(r.x + r.w - px(f, 16), r.y, px(f, 16), px(f, 16)), clip);
        r.w -= px(f, 18);
    }
    text(t, p, f, r, rmgui_rect_intersect(h->rect, clip), value[0] ? value : hint,
         value[0] ? f->skin->palette.foreground : f->skin->palette.muted);
    if (vista.focused == h->id && (h->id == HIT_SEARCH || h->id == HIT_START_SEARCH)) {
        int width = rmgui_font_measure(&g.font, value, strlen(value), px(f, 12));
        if (width < r.w) fill(t, p, box(r.x + width, r.y, 1, px(f, 14)), clip, f->skin->palette.foreground);
    }
}

static void paint_popup(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                         const desktop_shell_layout_t *l, rmgui_rect_t clip);

void desktop_vista_paint_taskbar_glass(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                                 const desktop_shell_layout_t *l, rmgui_rect_t clip)
{
    rmgui_rect_t orb = hit_rect(l, HIT_START), bar = l->taskbar;
    rmgui_color_t top = dark_glass(f, DESKTOP_CHROME_NAV_TOP, 112);
    rmgui_color_t edge = blend(top, f->art->chrome[DESKTOP_CHROME_HIGHLIGHT], 48);
    rmgui_draw_vgrad_stop_t stops[] = {
        {0, top}, {bar.h / 2 - 1, dark_glass(f, DESKTOP_CHROME_NAV_MIDDLE, 192)},
        {bar.h / 2, dark_glass(f, DESKTOP_CHROME_NAV_BOTTOM, 224)}
    };
    int32_t radius = orb.w * 32768 + f->scale_percent * 98304 / 100;
    int extent = (radius + 65535) / 65536;
    int left = orb.x + orb.w / 2 - extent;
    int right = orb.x + (orb.w + 1) / 2 + extent;
    rmgui_draw_point_t centre = {
        (orb.x - paint_origin_x) * 65536 + orb.w * 32768,
        (orb.y - paint_origin_y) * 65536 + orb.h * 32768
    };
    rmgui_rect_t arc_clip = rmgui_rect_intersect(clip, bar);
    int y;
    for (y = bar.y; y < bar.y + bar.h; ++y) {
        rmgui_color_t color = rmgui_draw_vgrad_color(stops, 3, y - bar.y);
        rmgui_rect_t row = rmgui_rect_intersect(clip, box(left, y, right - left, 1));
        color.a = (uint8_t)(176 + 48 * (y - bar.y) / (bar.h - 1));
        if (y == bar.y) { color = edge; color.a = 208; }
        fill(t, p, box(bar.x, y, left - bar.x, 1), clip, color);
        fill(t, p, box(right, y, bar.x + bar.w - right, 1), clip, color);
        row.x -= paint_origin_x; row.y -= paint_origin_y;
        showcase_rmgui_draw_aa_ring(t, p, row, centre, radius * 2, radius,
                                    color, RMGUI_DRAW_MODE_OVER);
    }
    arc_clip.x -= paint_origin_x; arc_clip.y -= paint_origin_y;
    edge.a = 144;
    showcase_rmgui_draw_aa_ring(t, p, arc_clip, centre,
        radius + f->scale_percent * 65536 / 100, radius, edge, RMGUI_DRAW_MODE_OVER);
    edge = dark_glass(f, DESKTOP_CHROME_NAV_BOTTOM, 256);
    edge.a = 100;
    showcase_rmgui_draw_aa_ring(t, p, arc_clip, centre, radius,
        orb.w * 32768, edge, RMGUI_DRAW_MODE_OVER);
}

static void paint_orb_socket(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                              const desktop_shell_hit_t *h, rmgui_rect_t clip)
{
    rmgui_rect_t r = h->rect;
    rmgui_color_t core = blend(dark_glass(f, DESKTOP_CHROME_NAV_BOTTOM, 256),
        f->skin->palette.accent, 32);
    rmgui_color_t glow = f->skin->palette.accent;
    rmgui_color_t rim = blend(core, glow, 160);
    rmgui_color_t light = f->art->chrome[DESKTOP_CHROME_HIGHLIGHT];
    rmgui_draw_point_t centre = {
        (r.x - paint_origin_x) * 65536 + r.w * 32768,
        (r.y - paint_origin_y) * 65536 + r.h * 32768
    };
    int32_t radius = r.w * 32768;
    int32_t pixel = f->scale_percent * 65536 / 100;
    int hover = (hit_states(f, h) & RMGUI_STYLE_STATE_HOVER) != 0;
    rmgui_rect_t upper = rmgui_rect_intersect(clip, box(r.x, r.y, r.w, r.h / 2));
    clip.x -= paint_origin_x; clip.y -= paint_origin_y;
    upper.x -= paint_origin_x; upper.y -= paint_origin_y;
    core.a = 255; glow.a = hover ? 64 : 28;
    rim.a = 220; light.a = hover ? 208 : 168;
    showcase_rmgui_draw_aa_ring(t, p, clip, centre, radius + pixel, radius,
        glow, RMGUI_DRAW_MODE_OVER);
    showcase_rmgui_draw_aa_disc(t, p, clip, centre, radius,
        core, RMGUI_DRAW_MODE_OVER);
    showcase_rmgui_draw_aa_ring(t, p, clip, centre, radius - pixel / 2,
        radius - pixel * 2, rim, RMGUI_DRAW_MODE_OVER);
    showcase_rmgui_draw_aa_ring(t, p, upper, centre, radius - pixel / 2,
        radius - pixel * 2, light,
        RMGUI_DRAW_MODE_OVER);
}

static void paint_taskbar(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                           const desktop_shell_layout_t *l, rmgui_rect_t clip)
{
    const desktop_art_t *a = f->art;
    size_t i;
    rmgui_style_resolved_t rs;
    rmgui_desktop_style_resolved_t ds;
    int meshes = resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &rs) == 0 &&
        rmgui_style_resolve_desktop(&g.style, f->scale_percent, &ds) == 0;
    desktop_vista_paint_taskbar_glass(t, p, f, l, clip);
    for (i = 0; i < l->hit_count; ++i) {
        const desktop_shell_hit_t *h = &l->hits[i];
        rmgui_rect_t r = h->rect;
        if (h->kind == DESKTOP_HIT_TASK) {
            const desktop_shell_window_t *w = &f->windows[h->window_id];
            int active = w->active && w->state == DESKTOP_WINDOW_OPEN && !(hit_states(f, h) & RMGUI_STYLE_STATE_PRESSED);
            gradient(t, p, inset(r, 1), clip,
                dark_glass(f, DESKTOP_CHROME_NAV_TOP, active ? 96 : 144),
                dark_glass(f, DESKTOP_CHROME_NAV_MIDDLE, active ? 144 : 192),
                dark_glass(f, DESKTOP_CHROME_NAV_BOTTOM, active ? 192 : 224));
            if (active || (hit_states(f, h) & (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED))) {
                rmgui_color_t rim = a->chrome[DESKTOP_CHROME_HIGHLIGHT];
                rim.a = 96;
                outline(t, p, inset(r, 1), clip, rim);
            }
            int offset = h->window_id == 0 ? 6 : 27;
            if (h->window_id != 0 && meshes)
                taskbar_icon_paint(t, p, h->window_id + 1,
                    box(r.x + px(f, 6), r.y + px(f, 4), px(f, 16), px(f, 16)), clip,
                    w->state == DESKTOP_WINDOW_MINIMIZED, active,
                    (hit_states(f, h) & RMGUI_STYLE_STATE_HOVER) != 0, &rs, &ds);
            text(t, p, f, box(r.x + px(f, offset), r.y + px(f, 4), r.w - px(f, offset + 3), px(f, 16)),
                 rmgui_rect_intersect(r, clip), w->title,
                 a->chrome[DESKTOP_CHROME_LIGHT_INK]);
            focus(t, p, f, h, clip, a->chrome[DESKTOP_CHROME_LIGHT_INK]);
        } else if (h->kind == DESKTOP_HIT_TRAY) {
            if (meshes)
                taskbar_icon_paint(t, p, h->item + 1, r, clip, 0,
                    vista.popup == (h->item == 0 ? 4 : h->item == 1 ? 1 : -1),
                    (hit_states(f, h) & RMGUI_STYLE_STATE_HOVER) != 0, &rs, &ds);
            focus(t, p, f, h, clip, a->chrome[DESKTOP_CHROME_LIGHT_INK]);
        }
    }
    text(t, p, f, box(l->taskbar.x + l->taskbar.w - px(f, 48), l->taskbar.y + px(f, 4), px(f, 46), px(f, 16)),
         clip, "12:00", a->chrome[DESKTOP_CHROME_LIGHT_INK]);
    if (meshes) {
        const desktop_shell_hit_t *h = hit_id(l, HIT_START);
        paint_orb_socket(t, p, f, h, clip);
        taskbar_icon_paint(t, p, 0, h->rect, clip, 0, vista.menu_open,
                          (hit_states(f, h) & RMGUI_STYLE_STATE_HOVER) != 0, &rs, &ds);
        focus(t, p, f, h, clip, a->chrome[DESKTOP_CHROME_LIGHT_INK]);
    }
}

static void paint_start(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                         const desktop_shell_layout_t *l, rmgui_rect_t clip)
{
    rmgui_rect_t left, right;
    const desktop_art_t *a = f->art;
    size_t i;
    int compact, tile;
    if (!vista.menu_open && !vista.transitioning) return;
    menu_panes(f, l, &left, &right);
    compact = menu_header_height(f, right) < px(f, 60);
    tile = px(f, compact ? 24 : 40);
    rounded_glass(t, p, f, l->menu, clip);
    fill(t, p, left, clip, f->skin->palette.background);
    gradient(t, p, right, clip, dark_glass(f, DESKTOP_CHROME_NAV_TOP, 176),
             dark_glass(f, DESKTOP_CHROME_NAV_MIDDLE, 208), dark_glass(f, DESKTOP_CHROME_NAV_BOTTOM, 224));
    image(t, p, f, desktop_art_icon(a, DESKTOP_ICON_USER,
            compact ? DESKTOP_ICON_SIZE_24 : DESKTOP_ICON_SIZE_48),
        box(right.x + (right.w - tile) / 2, right.y - px(f, compact ? 8 : 14), tile, tile), clip);
    if (!compact)
        text(t, p, f, box(right.x + px(f, 10), right.y + px(f, 37), right.w - px(f, 12), px(f, 18)),
             clip, "Local User", a->chrome[DESKTOP_CHROME_LIGHT_INK]);
    if (vista.locked) {
        const desktop_shell_hit_t *h = hit_id(l, HIT_UNLOCK);
        text(t, p, f, inset(left, px(f, 12)), clip, "Showcase locked", f->skin->palette.foreground);
        row_face(t, p, f, h, clip, 0);
        text(t, p, f, inset(h->rect, px(f, 4)), clip, "Unlock simulation", f->skin->palette.foreground);
        return;
    }
    for (i = 0; i < l->hit_count; ++i) {
        const desktop_shell_hit_t *h = &l->hits[i];
        rmgui_rect_t r = h->rect;
        if (h->id >= HIT_PROGRAM && h->id < HIT_PROGRAM + 11) {
            row_face(t, p, f, h, clip, 0);
            icon(t, p, f, programs[h->item].icon, DESKTOP_ICON_SIZE_24, r.x + px(f, 3), r.y + px(f, 2), clip);
            text(t, p, f, box(r.x + px(f, 34), r.y + px(f, 6), r.w - px(f, 38), px(f, 16)),
                 clip, programs[h->item].label, f->skin->palette.foreground);
        } else if (h->id >= HIT_LINK && h->id < HIT_LINK + 8) {
            row_face(t, p, f, h, clip, 1);
            text(t, p, f, box(r.x + px(f, 6), r.y + (r.h - px(f, 16)) / 2,
                 r.w - px(f, 12), px(f, 16)), clip, navigation[h->item].label,
                 a->chrome[DESKTOP_CHROME_LIGHT_INK]);
        }
    }
    {
        const desktop_shell_hit_t *all = hit_id(l, HIT_ALL);
        rmgui_rect_t r = all->rect;
        row_face(t, p, f, all, clip, 0);
        fill(t, p, box(r.x + px(f, 6), r.y, r.w - px(f, 12), 1), clip, f->skin->palette.border);
        mask(t, p, f, DESKTOP_MASK_DISCLOSURE, box(r.x + px(f, 4), r.y + px(f, 4), px(f, 16), px(f, 16)), clip);
        text(t, p, f, box(r.x + px(f, 26), r.y + px(f, 4), r.w - px(f, 30), px(f, 16)),
             clip, vista.all_programs ? "Back" : "All Programs", f->skin->palette.foreground);
    }
    field(t, p, f, hit_id(l, HIT_START_SEARCH), clip, vista.start_search, "Start Search", 1);
    {
        const desktop_shell_hit_t *power = hit_id(l, HIT_POWER), *arrow = hit_id(l, HIT_POWER_ARROW);
        gradient(t, p, power->rect, clip, a->chrome[DESKTOP_CHROME_TOP], a->chrome[DESKTOP_CHROME_MIDDLE], a->chrome[DESKTOP_CHROME_BOTTOM]);
        outline(t, p, power->rect, clip, a->chrome[DESKTOP_CHROME_EDGE]);
        mask(t, p, f, DESKTOP_MASK_POWER, box(power->rect.x + px(f, 4), power->rect.y + px(f, 3), px(f, 16), px(f, 16)), clip);
        text(t, p, f, box(power->rect.x + px(f, 24), power->rect.y + px(f, 3), power->rect.w - px(f, 26), px(f, 16)), clip, "Lock", a->chrome[DESKTOP_CHROME_INK]);
        row_face(t, p, f, arrow, clip, 1);
        mask(t, p, f, DESKTOP_MASK_DISCLOSURE, inset(arrow->rect, px(f, 2)), clip);
        focus(t, p, f, power, clip, a->chrome[DESKTOP_CHROME_INK]);
        if (vista.power_open) {
            const desktop_shell_hit_t *lock = hit_id(l, HIT_LOCK);
            rmgui_rect_t r = lock->rect;
            fill(t, p, r, clip, f->skin->palette.background);
            outline(t, p, r, clip, f->skin->palette.border);
            row_face(t, p, f, lock, clip, 0);
            text(t, p, f, inset(r, px(f, 4)), clip, "Lock simulation", f->skin->palette.foreground);
        }
    }
    if (vista.start_search[0] && hit_id(l, HIT_PROGRAM) == NULL) {
        int found = 0;
        for (i = 0; i < l->hit_count; ++i)
            if (l->hits[i].id >= HIT_PROGRAM && l->hits[i].id < HIT_PROGRAM + 11) found = 1;
        if (!found) text(t, p, f, inset(left, px(f, 12)), clip, "No local programs found", f->skin->palette.muted);
    }
}

static void paint_start_transition(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                                    const desktop_shell_layout_t *l, rmgui_rect_t clip)
{
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    rmgui_rect_t bounds = l->menu;
    uint32_t progress = menu_progress(f);
    if (!bounds.w || !progress) return;
    if (p || progress == 65536u) { paint_start(t, p, f, l, clip); return; }
    bounds.y -= px(f, 14);
    bounds.h += px(f, 14);
    transform.opacity = (uint8_t)(progress * 255u / 65536u);
    if (t->kind == RMGUI_TARGET_RECORD) {
        if (show_scope_begin(t, bounds, clip, &transform, NULL) != 0) {
            note_diagnostic("Vista Start menu fade scope refused");
            return;
        }
        paint_start(t, 0, f, l, clip);
        show_scope_end(t);
    } else {
        rmgui_layer_target_t destination;
        rmgui_target_t local;
        if (rmgui_layer_begin(&vista.menu_layer, t->destination.cpu, bounds, clip,
                              &transform, NULL, &destination) != 0) {
            note_diagnostic("Vista Start menu fade surface refused");
            return;
        }
        local = rmgui_target_cpu(destination.fb);
        paint_origin_x = bounds.x; paint_origin_y = bounds.y;
        paint_start(&local, 0, f, l, box(bounds.x, bounds.y, bounds.w, bounds.h));
        paint_origin_x = paint_origin_y = 0;
        rmgui_layer_end(&vista.menu_layer);
    }
}

void desktop_vista_paint(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                         const desktop_shell_layout_t *l, desktop_shell_layer_t layer, rmgui_rect_t clip)
{
    if (t == NULL || f == NULL || l == NULL || f->art == NULL || f->skin == NULL) return;
    clip = rmgui_rect_intersect(clip, f->desktop);
    if (layer == DESKTOP_SHELL_BACKGROUND) {
        rmgui_rect_t r = hit_rect(l, HIT_TRASH), label;
        icon(t, p, f, DESKTOP_ICON_TRASH, DESKTOP_ICON_SIZE_32, r.x + px(f, 22), r.y, clip);
        label = box(r.x, r.y + px(f, 36), r.w, px(f, 18));
        text(t, p, f, box(label.x + 1, label.y + 1, label.w, label.h), clip, "Recycle Bin", f->art->chrome[DESKTOP_CHROME_SHADOW]);
        text(t, p, f, label, clip, "Recycle Bin", f->art->chrome[DESKTOP_CHROME_LIGHT_INK]);
        focus(t, p, f, hit_id(l, HIT_TRASH), clip, f->art->chrome[DESKTOP_CHROME_LIGHT_INK]);
    } else {
        paint_taskbar(t, p, f, l, clip);
        paint_start_transition(t, p, f, l, clip);
        paint_popup(t, p, f, l, clip);
    }
}

static void band(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                 rmgui_rect_t bounds, rmgui_skin_part_t part, rmgui_rect_t clip)
{
    const desktop_shell_window_t *w = &f->windows[0];
    rmgui_style_resolved_t rs;
    if (bounds.w <= 0 || bounds.h <= 0) return;
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, w->active ? 0 : RMGUI_STYLE_STATE_INACTIVE, &rs) != 0) return;
    rs.skin_origin_x = w->chrome.frame.x;
    rs.skin_origin_y = w->chrome.frame.y;
    if (showcase_rmgui_skin_paint(t, p, &rs, RMGUI_SKIN_TARGET_WINDOW,
        part, rs.states, w->chrome.frame, rmgui_rect_intersect(bounds, clip),
        rs.skin_origin_x, rs.skin_origin_y) != 1)
        fill(t, p, bounds, clip, f->skin->palette.panel);
}

static void paint_welcome(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                           const desktop_shell_layout_t *l, rmgui_rect_t clip)
{
    rmgui_rect_t c = l->client[0], bar = l->toolbar[0], header;
    const desktop_art_t *a = f->art;
    const desktop_shell_hit_t *h;
    const vista_item_t *items;
    size_t count, i;
    rmgui_style_resolved_t rs;
    char status[80];
    rmgui_color_t header_ink = ink_on(f, blend(f->skin->palette.accent, f->skin->palette.foreground, 24));
    header = box(c.x, c.y, c.w, feature_height(f, c));
    band(t, p, f, bar, RMGUI_SKIN_PART_TOOLBAR, clip);
    band(t, p, f, l->status[0], RMGUI_SKIN_PART_STATUS, clip);
    (void)snprintf(status, sizeof status, "%s - local simulation", view_name(f->windows[0].view));
    text(t, p, f, box(l->status[0].x + px(f, 8), l->status[0].y + px(f, 2),
         l->status[0].w - px(f, 16), px(f, 16)), clip, status, a->chrome[DESKTOP_CHROME_INK]);
    for (i = 0; i < 2; ++i) {
        h = hit_id(l, i ? HIT_FORWARD : HIT_BACK);
        if (h == NULL) continue;
        {
            rmgui_rect_t r = h->rect, inner = inset(r, px(f, 1));
            rmgui_color_t rim = h->disabled ? f->skin->palette.border : f->skin->palette.accent;
            rounded(t, p, r, px(f, 10), clip, rim);
            rounded(t, p, inner, px(f, 9), clip, f->skin->palette.surface);
            mask(t, p, f, i ? DESKTOP_MASK_FORWARD : DESKTOP_MASK_BACK,
                 inset(r, px(f, 2)), clip);
        }
        focus(t, p, f, h, clip, f->skin->palette.foreground);
    }
    mask(t, p, f, DESKTOP_MASK_DISCLOSURE, box(bar.x + px(f, 48), bar.y + px(f, 6), px(f, 8), px(f, 12)), clip);
    field(t, p, f, hit_id(l, HIT_ADDRESS), clip, view_name(f->windows[0].view), "", 0);
    field(t, p, f, hit_id(l, HIT_SEARCH), clip, vista.search, "Search", 1);
    gradient(t, p, header, clip, blend(f->skin->palette.accent, f->skin->palette.background, 24),
             blend(f->skin->palette.accent, f->skin->palette.foreground, 24),
             blend(f->skin->palette.accent, f->skin->palette.foreground, 24));
    {
        rmgui_color_t sheen = a->chrome[DESKTOP_CHROME_HIGHLIGHT];
        rmgui_draw_point_t streak[4] = {
            {(header.x + header.w * 3 / 5) * 65536, header.y * 65536},
            {(header.x + header.w * 4 / 5) * 65536, header.y * 65536},
            {(header.x + header.w / 2) * 65536, (header.y + header.h) * 65536},
            {(header.x + header.w * 3 / 10) * 65536, (header.y + header.h) * 65536}
        };
        sheen.a = (uint8_t)(sheen.a / 8);
        showcase_rmgui_draw_aa_polygon(t, p, rmgui_rect_intersect(header, clip),
                                       streak, 4, sheen, RMGUI_DRAW_MODE_OVER);
    }
    fill(t, p, box(header.x, header.y, header.w, 1), clip, a->chrome[DESKTOP_CHROME_HIGHLIGHT]);
    icon(t, p, f, DESKTOP_ICON_USER, DESKTOP_ICON_SIZE_16, c.x + px(f, 6), c.y + px(f, 5), clip);
    text(t, p, f, box(c.x + px(f, 28), c.y + px(f, 5), px(f, 140), px(f, 16)), clip, "Local User", header_ink);
    icon(t, p, f, DESKTOP_ICON_COMPUTER, DESKTOP_ICON_SIZE_48, c.x + px(f, 20), c.y + px(f, header.h < px(f, 110) ? 28 : 42), clip);
    text(t, p, f, box(c.x + px(f, 86), c.y + px(f, header.h < px(f, 110) ? 30 : 38), c.w - px(f, 100), px(f, 18)), clip,
         view_name(f->windows[0].view), header_ink);
    text(t, p, f, box(c.x + px(f, 86), c.y + px(f, header.h < px(f, 110) ? 52 : 59), c.w - px(f, 100), px(f, 18)), clip,
         vista.details ? "RMGui desktop / local in-memory demonstration" : "Your computer, ready to explore", header_ink);
    if (header.h >= px(f, 110))
        text(t, p, f, box(c.x + px(f, 86), c.y + px(f, 80), c.w - px(f, 100), px(f, 18)), clip,
             vista.details ? "No host files, programs or network services are accessed" : "Documents, pictures, music and personalization", header_ink);
    h = hit_id(l, HIT_FEATURE);
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, hit_states(f, h), &rs) == 0)
        showcase_rmgui_button_paint(t, p, &g.font, &rs, h->rect, clip,
            vista.details ? "Hide details" : "Show more details");
    fill(t, p, box(c.x, c.y + header.h, c.w, 1), clip, f->skin->palette.border);
    if (f->windows[0].view == DESKTOP_VIEW_TRASH) {
        text(t, p, f, box(c.x + px(f, 20), c.y + header.h + px(f, 26), c.w - px(f, 40), px(f, 24)), clip,
             "The local Recycle Bin is empty.", f->skin->palette.foreground);
        return;
    }
    items = content_items(f, &count);
    for (i = 0; i < count; ++i) {
        rmgui_rect_t r;
        h = hit_id(l, HIT_WELCOME_LINK + (int)i);
        if (h == NULL) continue;
        r = h->rect;
        row_face(t, p, f, h, clip, 0);
        icon(t, p, f, items[i].icon, DESKTOP_ICON_SIZE_32, r.x + px(f, 2), r.y + px(f, 4), clip);
        text(t, p, f, box(r.x + px(f, 40), r.y + px(f, 10), r.w - px(f, 44), px(f, 30)),
             rmgui_rect_intersect(r, clip), items[i].label, f->skin->palette.foreground);
    }
    text(t, p, f, box(c.x + px(f, 10), c.y + c.h - px(f, 20), c.w - px(f, 20), px(f, 18)), clip,
         "Local demonstration - links stay inside the showcase", f->skin->palette.muted);
}

static void paint_control(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                           const desktop_shell_layout_t *l, int id, rmgui_rect_t clip)
{
    const desktop_shell_hit_t *h = hit_id(l, id);
    rmgui_style_resolved_t rs;
    rmgui_style_class_t kind = id == HIT_SLIDER ? RMGUI_STYLE_CLASS_SLIDER :
        id == HIT_CHECK || id == HIT_RADIO_FIRST || id == HIT_RADIO_SECOND ? RMGUI_STYLE_CLASS_CHOICE : RMGUI_STYLE_CLASS_BUTTON;
    rmgui_style_states_t states = hit_states(f, h);
    if (h == NULL) return;
    if ((id == HIT_CHECK && vista.checked) || (id == HIT_RADIO_FIRST && !vista.radio) ||
        (id == HIT_RADIO_SECOND && vista.radio)) states |= RMGUI_STYLE_STATE_SELECTED;
    if (resolve(kind, states, &rs) != 0) return;
    if (id == HIT_SLIDER) {
        showcase_rmgui_slider_paint(t, p, &rs, h->rect, clip, &vista.slider, NULL, 0);
    } else if (kind == RMGUI_STYLE_CLASS_CHOICE) {
        showcase_rmgui_choice_paint(t, p, &g.font, &rs, f->scale_percent, h->rect, clip,
            id == HIT_CHECK ? RMGUI_CHOICE_KIND_CHECK : RMGUI_CHOICE_KIND_RADIO,
            id == HIT_CHECK ? "Enable sound" : id == HIT_RADIO_FIRST ? "Speakers" : "Headphones");
    } else {
        const char *label = id == HIT_APPLY ? (vista.applied ? "Applied" : "Apply") :
            id == HIT_SETTINGS ? "Open showcase Settings" : taskbar_notification_count() == 0 ? "All caught up" : "Dismiss notification";
        showcase_rmgui_button_paint(t, p, &g.font, &rs, h->rect, clip, label);
    }
}

static void paint_popup(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                         const desktop_shell_layout_t *l, rmgui_rect_t clip)
{
    rmgui_rect_t c;
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t glass = {0};
    char title[40];
    int i;
    if (!vista.popup) return;
    c = l->client[vista.popup];
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_FOCUSED, &rs) != 0) return;
    glass.frame = l->menu;
    glass.content = c;
    showcase_rmgui_window_frame_paint(t, p, NULL, &rs, &glass, clip, NULL, NULL);
    {
        rmgui_rect_t anchor = hit_rect(l, HIT_TRAY + (vista.popup == 1 ? 1 : 0));
        int top = l->menu.y + l->menu.h, height = anchor.y - top;
        for (int y = top; y < anchor.y; ++y) {
            int half = height > 0 ? (anchor.y - y) * px(f, 7) / height : 0;
            int center = anchor.x + anchor.w / 2;
            fill(t, p, box(center - half, y, 2 * half + 1, 1), clip,
                f->art->chrome[DESKTOP_CHROME_EDGE]);
            if (half > 1) {
                rmgui_color_t tint = rs.title_top;
                tint.a = 176;
                fill(t, p, box(center - half + 1, y, 2 * half - 1, 1), clip, tint);
            }
        }
    }
    fill(t, p, c, clip, f->skin->palette.background);
    if (vista.popup == 4)
        (void)snprintf(title, sizeof title, "Volume: %d%%", (int)vista.slider.value);
    else
        (void)snprintf(title, sizeof title, "Notifications");
    text(t, p, f, box(c.x + px(f, 6), c.y + px(f, 8), c.w - px(f, 12), px(f, 20)),
        clip, title, f->skin->palette.foreground);
    if (vista.popup == 1) {
        text(t, p, f, box(c.x + px(f, 6), c.y + px(f, 38), c.w - px(f, 12), px(f, 32)),
            clip, taskbar_notification_count() ? "Welcome to your local desktop" : "No new notifications",
            f->skin->palette.foreground);
        paint_control(t, p, f, l, HIT_DISMISS, clip);
    } else {
        for (i = HIT_CHECK; i <= HIT_APPLY; ++i) paint_control(t, p, f, l, i, clip);
    }
}

void desktop_vista_paint_window(rmgui_target_t *t, int p, const desktop_shell_frame_t *f,
                                const desktop_shell_layout_t *l, int id, rmgui_rect_t clip)
{
    rmgui_rect_t c;
    if (t == NULL || f == NULL || l == NULL || f->skin == NULL || f->art == NULL ||
        id < 0 || id >= (int)f->window_count || id == 1 || id == 4 ||
        f->windows[id].state != DESKTOP_WINDOW_OPEN) return;
    clip = rmgui_rect_intersect(clip, f->windows[id].chrome.content);
    c = l->client[id];
    fill(t, p, c, clip, f->skin->palette.background);
    if (id == 0) { paint_welcome(t, p, f, l, clip); return; }
    text(t, p, f, box(c.x + px(f, 14), c.y + px(f, 14), c.w - px(f, 28), px(f, 24)),
         clip, f->windows[id].title, f->skin->palette.foreground);
    if (id == 2) {
        icon(t, p, f, DESKTOP_ICON_COMPUTER, DESKTOP_ICON_SIZE_32, c.x + px(f, 16), c.y + px(f, 68), clip);
        text(t, p, f, box(c.x + px(f, 60), c.y + px(f, 72), c.w - px(f, 72), px(f, 24)), clip,
             "Local system is ready", f->skin->palette.foreground);
        text(t, p, f, box(c.x + px(f, 14), c.y + px(f, 124), c.w - px(f, 28), px(f, 42)), clip,
             "This demonstration does not inspect your computer.", f->skin->palette.muted);
    } else {
        text(t, p, f, box(c.x + px(f, 14), c.y + px(f, 56), c.w - px(f, 28), px(f, 34)), clip,
             "Personalize the skin, colour scheme and scale.", f->skin->palette.foreground);
        paint_control(t, p, f, l, HIT_SETTINGS, clip);
    }
}

static void set_menu(const desktop_shell_frame_t *f, const desktop_shell_layout_t *l, int open)
{
    if (open) vista.popup = 0;
    vista.menu_open = open;
    vista.captured = -1;
    vista.focused = open ? (vista.locked ? HIT_UNLOCK : HIT_START_SEARCH) : HIT_START;
    vista.power_open = 0;
    if (open) { vista.start_search[0] = 0; vista.all_programs = vista.start_scroll = 0; }
    vista.transition_start = f->time_ms;
    vista.transition_bounds = open || !l->menu.w ? start_bounds(f, l) : l->menu;
    vista.transition_bounds.y -= px(f, 14);
    vista.transition_bounds.h += px(f, 14);
    vista.transitioning = f->motion_enabled ? 1u : 0u;
}

static void change_view(desktop_shell_command_t *out, desktop_shell_view_t view, int remember)
{
    if (remember && vista.history[vista.history_pos] != view) {
        if (vista.history_pos == 15) {
            memmove(vista.history, vista.history + 1, 15 * sizeof vista.history[0]);
            --vista.history_pos;
        }
        vista.history[++vista.history_pos] = view;
        vista.history_count = vista.history_pos + 1;
    }
    vista.search[0] = 0;
    *out = (desktop_shell_command_t){DESKTOP_COMMAND_CHANGE_LOCAL_VIEW, 0, view};
}

static void open_item(const vista_item_t *item, desktop_shell_command_t *out)
{
    if (item->window_id == 3)
        *out = (desktop_shell_command_t){DESKTOP_COMMAND_OPEN_SETTINGS, -1, DESKTOP_VIEW_HOME};
    else if (item->window_id == 0)
        change_view(out, item->view, 1);
    else
        *out = (desktop_shell_command_t){DESKTOP_COMMAND_RESTORE, item->window_id, item->view};
}

static void activate(const desktop_shell_frame_t *f, const desktop_shell_layout_t *l,
                      const desktop_shell_hit_t *h, desktop_shell_command_t *out)
{
    const vista_item_t *items;
    size_t count;
    int id = h->id;
    if (h->disabled) return;
    if (id == HIT_START) { set_menu(f, l, !vista.menu_open); return; }
    if (id == HIT_UNLOCK) { vista.locked = 0; set_menu(f, l, 0); return; }
    if (id == HIT_POWER || id == HIT_LOCK) { vista.locked = 1; vista.focused = HIT_UNLOCK; vista.power_open = 0; return; }
    if (id == HIT_POWER_ARROW) { vista.power_open ^= 1; vista.focused = vista.power_open ? HIT_LOCK : HIT_POWER_ARROW; return; }
    if (id >= HIT_PROGRAM && id < HIT_PROGRAM + 11) {
        open_item(&programs[h->item], out); set_menu(f, l, 0); return;
    }
    if (id >= HIT_LINK && id < HIT_LINK + 8) {
        open_item(&navigation[h->item], out); set_menu(f, l, 0); return;
    }
    if (id == HIT_ALL) { vista.all_programs ^= 1; vista.start_search[0] = 0; vista.start_scroll = 0; return; }
    if (id == HIT_TRASH) { change_view(out, DESKTOP_VIEW_TRASH, 1); return; }
    if (h->kind == DESKTOP_HIT_TASK) {
        const desktop_shell_window_t *w = &f->windows[h->window_id];
        *out = (desktop_shell_command_t){w->state == DESKTOP_WINDOW_OPEN && w->active ?
            DESKTOP_COMMAND_MINIMIZE : DESKTOP_COMMAND_RESTORE, h->window_id, w->view};
        return;
    }
    if (h->kind == DESKTOP_HIT_TRAY) {
        static const int windows[] = {4, 1, 2, 3};
        if (h->item < 2) {
            int popup = windows[h->item];
            if (vista.popup == popup) {
                vista.popup = 0; vista.captured = -1; vista.focused = h->id;
            } else desktop_vista_open_popup(popup);
        } else {
            vista.popup = 0;
            *out = (desktop_shell_command_t){DESKTOP_COMMAND_RESTORE, windows[h->item], DESKTOP_VIEW_HOME};
        }
        return;
    }
    if (id == HIT_BACK || id == HIT_FORWARD) {
        vista.history_pos += id == HIT_BACK ? -1 : 1;
        change_view(out, vista.history[vista.history_pos], 0); return;
    }
    if (id == HIT_ADDRESS) { change_view(out, DESKTOP_VIEW_HOME, 1); return; }
    if (id == HIT_FEATURE) { vista.details ^= 1; return; }
    if (id >= HIT_WELCOME_LINK && id < HIT_WELCOME_LINK + 8) {
        items = content_items(f, &count);
        if ((size_t)h->item < count) open_item(&items[h->item], out);
        return;
    }
    if (id == HIT_CHECK) { vista.checked ^= 1; vista.applied = 0; }
    else if (id == HIT_RADIO_FIRST || id == HIT_RADIO_SECOND) { vista.radio = id == HIT_RADIO_SECOND; vista.applied = 0; }
    else if (id == HIT_APPLY) vista.applied = 1;
    else if (id == HIT_DISMISS) taskbar_notifications_change(-1);
    else if (id == HIT_SETTINGS) *out = (desktop_shell_command_t){DESKTOP_COMMAND_OPEN_SETTINGS, -1, DESKTOP_VIEW_HOME};
}

static const desktop_shell_hit_t *pointer_hit(const desktop_shell_frame_t *f,
                                             const desktop_shell_layout_t *l, int x, int y)
{
    size_t i;
    int z, top = -1;
    for (z = (int)f->window_count - 1; z >= 0; --z) {
        int id = f->z_order[z];
        if (id >= 0 && id < (int)f->window_count && id != 1 && id != 4 &&
            f->windows[id].state == DESKTOP_WINDOW_OPEN &&
            contains(f->windows[id].chrome.frame, x, y)) { top = id; break; }
    }
    for (i = l->hit_count; i > 0; --i) {
        const desktop_shell_hit_t *h = &l->hits[i - 1];
        if (!vista.menu_open && h->id >= HIT_PROGRAM && h->id < HIT_BACK) continue;
        if (!contains(h->rect, x, y)) continue;
        if (h->id == HIT_START || h->id == HIT_BACK || h->id == HIT_FORWARD) {
            int64_t dx = 2 * (int64_t)(x - h->rect.x) - h->rect.w;
            int64_t dy = 2 * (int64_t)(y - h->rect.y) - h->rect.h;
            if (dx * dx + dy * dy > (int64_t)h->rect.w * h->rect.w) continue;
        }
        if (vista.popup && contains(l->menu, x, y)) {
            if (h->window_id != -1 || h->id < HIT_CHECK || h->id > HIT_DISMISS) continue;
        } else if (vista.menu_open && contains(l->menu, x, y)) {
            if (h->id < HIT_PROGRAM || h->id >= HIT_BACK) continue;
        } else if (h->window_id >= 0 && h->kind != DESKTOP_HIT_TASK && h->window_id != top) continue;
        if (h->id == HIT_TRASH && top >= 0) continue;
        return h;
    }
    return NULL;
}

static int keyboard_hit(const desktop_shell_frame_t *f, const desktop_shell_hit_t *h)
{
    if (h->disabled) return 0;
    if (vista.popup) return h->window_id == -1 && h->id >= HIT_CHECK && h->id <= HIT_DISMISS;
    if (vista.menu_open) return h->id >= HIT_PROGRAM && h->id < HIT_BACK;
    if (h->id >= HIT_PROGRAM && h->id < HIT_BACK) return 0;
    if (h->window_id >= 0 && h->kind != DESKTOP_HIT_TASK) return f->windows[h->window_id].active;
    return 1;
}

static void move_focus(const desktop_shell_frame_t *f, const desktop_shell_layout_t *l,
                        int direction, int pane)
{
    int candidates[DESKTOP_SHELL_MAX_HITS], count = 0, current = -1, i;
    if (pane == 1) {
        rmgui_rect_t left, right;
        int chosen, visible;
        for (i = 0; i < (vista.all_programs || vista.start_search[0] ? 11 : 9); ++i) {
            if (!matches(programs[i].label, vista.start_search)) continue;
            if (vista.focused == HIT_PROGRAM + i) current = count;
            candidates[count++] = HIT_PROGRAM + i;
        }
        if (!count) return;
        if (current < 0) current = direction > 0 ? -1 : 0;
        chosen = (current + direction + count) % count;
        menu_panes(f, l, &left, &right);
        visible = (left.h - px(f, 58)) / px(f, 28);
        if (visible < 1) visible = 1;
        if (chosen < vista.start_scroll) vista.start_scroll = chosen;
        if (chosen >= vista.start_scroll + visible) vista.start_scroll = chosen - visible + 1;
        vista.focused = candidates[chosen];
        return;
    }
    for (i = 0; i < (int)l->hit_count; ++i) {
        const desktop_shell_hit_t *h = &l->hits[i];
        if (!keyboard_hit(f, h)) continue;
        if (pane == 1 && !(h->id >= HIT_PROGRAM && h->id < HIT_PROGRAM + 11)) continue;
        if (pane == 2 && !(h->id >= HIT_LINK && h->id < HIT_LINK + 8)) continue;
        if (h->id == vista.focused) current = count;
        candidates[count++] = h->id;
    }
    if (!count) return;
    if (current < 0) current = direction > 0 ? -1 : 0;
    vista.focused = candidates[(current + direction + count) % count];
}

static void edit_search(char *s, size_t cap, const rmgui_input_t *in)
{
    size_t length = strlen(s), n;
    if (in->kind == RMGUI_INPUT_KIND_KEY && in->u.key.key == RMGUI_INPUT_KEY_BACKSPACE) {
        if (length) {
            do { --length; } while (length && ((unsigned char)s[length] & 0xc0) == 0x80);
            s[length] = 0;
        }
    } else if (in->kind == RMGUI_INPUT_KIND_TEXT && in->u.text.utf8 != NULL) {
        n = in->u.text.length;
        if (n >= cap - length) return;
        memcpy(s + length, in->u.text.utf8, n);
        s[length + n] = 0;
    }
    if (s == vista.start_search) vista.start_scroll = 0;
}

int desktop_vista_input(const desktop_shell_frame_t *f, const desktop_shell_layout_t *l,
                        const rmgui_input_t *in, desktop_shell_command_t *out)
{
    const desktop_shell_hit_t *h;
    rmgui_style_resolved_t rs;
    if (f == NULL || l == NULL || in == NULL || out == NULL) return -1;
    *out = (desktop_shell_command_t){DESKTOP_COMMAND_NONE, -1, DESKTOP_VIEW_HOME};
    if (vista.popup && in->kind == RMGUI_INPUT_KIND_KEY && in->u.key.key == RMGUI_INPUT_KEY_ESCAPE) {
        vista.focused = HIT_TRAY + (vista.popup == 1 ? 1 : 0);
        vista.popup = 0; vista.captured = -1;
        vista.slider = (rmgui_slider_t){0, 100, vista.slider.value, 0, 0};
        return 1;
    }
    if (vista.popup && in->kind == RMGUI_INPUT_KIND_WHEEL &&
        contains(l->menu, in->u.wheel.x, in->u.wheel.y)) return 1;
    if (in->kind == RMGUI_INPUT_KIND_WHEEL && vista.menu_open && !vista.locked &&
        contains(l->menu, in->u.wheel.x, in->u.wheel.y)) {
        int i, count = 0, maximum;
        rmgui_rect_t left, right;
        menu_panes(f, l, &left, &right);
        for (i = 0; i < (vista.all_programs || vista.start_search[0] ? 11 : 9); ++i)
            if (matches(programs[i].label, vista.start_search)) ++count;
        maximum = count - (left.h - px(f, 58)) / px(f, 28);
        if (maximum < 0) maximum = 0;
        vista.start_scroll += in->u.wheel.notches_y;
        if (vista.start_scroll < 0) vista.start_scroll = 0;
        if (vista.start_scroll > maximum) vista.start_scroll = maximum;
        return 1;
    }
    h = hit_id(l, HIT_SLIDER);
    if (h != NULL && (vista.captured == HIT_SLIDER ||
        (vista.focused == HIT_SLIDER && in->kind == RMGUI_INPUT_KIND_KEY) ||
        (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && !vista.menu_open &&
         pointer_hit(f, l, in->u.pointer.x, in->u.pointer.y) == h))) {
        if (resolve(RMGUI_STYLE_CLASS_SLIDER, hit_states(f, h), &rs) == 0) {
            rmgui_input_result_t result = rmgui_slider_input(&vista.slider, &rs, h->rect, in);
            if (result.consumed || vista.captured == HIT_SLIDER) {
                vista.focused = HIT_SLIDER;
                vista.captured = result.captured ? HIT_SLIDER : -1;
                if (result.kind == RMGUI_INPUT_RESULT_CHANGE) vista.applied = 0;
                return 1;
            }
        }
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE || in->kind == RMGUI_INPUT_KIND_FOCUS_OUT) {
        vista.captured = -1;
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT) vista.popup = 0;
        return 0;
    }
    if (in->kind == RMGUI_INPUT_KIND_TEXT) {
        if (vista.popup) return 1;
        if (vista.menu_open && !vista.locked) {
            vista.focused = HIT_START_SEARCH;
            edit_search(vista.start_search, sizeof vista.start_search, in); return 1;
        }
        if (vista.focused == HIT_SEARCH) { edit_search(vista.search, sizeof vista.search, in); return 1; }
        return 0;
    }
    if (in->kind == RMGUI_INPUT_KIND_KEY) {
        rmgui_input_key_t key = in->u.key.key;
        if (key == RMGUI_INPUT_KEY_ESCAPE) {
            if (vista.power_open) { vista.power_open = 0; vista.focused = HIT_POWER_ARROW; return 1; }
            if (vista.menu_open && !vista.locked) { set_menu(f, l, 0); return 1; }
            if (vista.focused == HIT_SEARCH && vista.search[0]) { vista.search[0] = 0; return 1; }
            return 0;
        }
        if (key == RMGUI_INPUT_KEY_BACKSPACE && (vista.focused == HIT_SEARCH || vista.menu_open)) {
            edit_search(vista.menu_open ? vista.start_search : vista.search, sizeof vista.search, in); return 1;
        }
        if (key == RMGUI_INPUT_KEY_TAB) {
            move_focus(f, l, in->u.key.mods & RMGUI_INPUT_MOD_SHIFT ? -1 : 1, 0); return 1;
        }
        if (vista.menu_open && (key == RMGUI_INPUT_KEY_DOWN || key == RMGUI_INPUT_KEY_UP)) {
            int pane = vista.focused >= HIT_LINK && vista.focused < HIT_LINK + 8 ? 2 : 1;
            move_focus(f, l, key == RMGUI_INPUT_KEY_DOWN ? 1 : -1, pane); return 1;
        }
        if (vista.menu_open && (key == RMGUI_INPUT_KEY_RIGHT || key == RMGUI_INPUT_KEY_LEFT)) {
            move_focus(f, l, 1, key == RMGUI_INPUT_KEY_RIGHT ? 2 : 1); return 1;
        }
        if (key == RMGUI_INPUT_KEY_ENTER || key == RMGUI_INPUT_KEY_SPACE) {
            h = hit_id(l, vista.focused);
            if (vista.menu_open && vista.focused == HIT_START_SEARCH) {
                size_t i;
                for (i = 0; i < l->hit_count; ++i)
                    if (l->hits[i].id >= HIT_PROGRAM && l->hits[i].id < HIT_PROGRAM + 11) { h = &l->hits[i]; break; }
            }
            if (h != NULL && !h->disabled) { activate(f, l, h, out); return 1; }
        }
        return vista.menu_open || vista.popup;
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE || in->kind == RMGUI_INPUT_KIND_POINTER_PRESS ||
        in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
        int x = in->u.pointer.x, y = in->u.pointer.y;
        h = pointer_hit(f, l, x, y);
        if (vista.locked && (h == NULL || (h->id != HIT_UNLOCK && h->id != HIT_START))) return 1;
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
            if (vista.popup && !contains(l->menu, x, y) &&
                (h == NULL || (h->id != HIT_START && h->kind != DESKTOP_HIT_TRAY))) {
                vista.popup = 0; vista.captured = -1; vista.focused = -1; return 1;
            }
            if (vista.menu_open && !contains(l->menu, x, y) && (h == NULL || h->id != HIT_START)) {
                set_menu(f, l, 0);
                if (h == NULL || h->kind != DESKTOP_HIT_TRAY) return 1;
            }
            if (h == NULL) return vista.menu_open || vista.popup || contains(l->menu, x, y);
            if (h->disabled) return 1;
            vista.focused = vista.captured = h->id; return 1;
        }
        if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE && vista.captured >= 0) {
            int captured = vista.captured;
            vista.captured = -1;
            if (h != NULL && h->id == captured && !h->disabled) activate(f, l, h, out);
            return 1;
        }
        return h != NULL || vista.menu_open || vista.popup;
    }
    return 0;
}

desktop_shell_animation_t desktop_vista_advance(const desktop_shell_frame_t *f)
{
    desktop_shell_animation_t result = {{0,0,0,0}, 0};
    if (f == NULL || !vista.transitioning) return result;
    result.damage = vista.transition_bounds;
    if (!f->motion_enabled || f->time_ms - vista.transition_start >= 120) vista.transitioning = 0;
    result.active = vista.transitioning;
    return result;
}

void desktop_vista_receipt(const desktop_shell_frame_t *f, const desktop_shell_layout_t *l,
                           desktop_shell_receipt_t *out)
{
    if (f == NULL || l == NULL || out == NULL) return;
    memset(out, 0, sizeof *out);
    out->taskbar = l->taskbar;
    out->menu = l->menu;
    if (vista.menu_open) menu_panes(f, l, &out->menu_content, &out->menu_navigation);
    if (vista.popup) out->menu_content = l->client[vista.popup];
    out->menu_open = vista.menu_open || vista.popup;
    out->focused_hit = vista.focused;
    out->captured_hit = vista.captured;
    out->menu_progress_q16 = vista.popup ? 65536u : menu_progress(f);
    out->art_generation = f->art != NULL ? f->art->generation : 0;
    out->skin_generation = f->skin != NULL ? f->skin->generation : 0;
    out->animating = vista.transitioning;
}
