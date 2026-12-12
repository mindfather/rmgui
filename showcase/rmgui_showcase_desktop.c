/*
 * Desktop window state, capture and z-order shared by WINDOW and Desktop
 * Environment. Tiger/Vista shells consume copied snapshots and return local
 * commands; other skins retain the catalog taskbar and mesh specimens.
 * The catalog's adjusted chrome is shared by paint, input and receipts.
 */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_desktop_shell.h"
#include "rmgui_showcase_chrome.h"
#include "target_clip.h"
#include "target_source_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The WINDOW page forwards its desktop and readout cells here. */
#define DESKTOP_CELL 1000
#define READOUT_CELL 1001
#define DESKTOP_W 520
#define DESKTOP_H 240
#define READOUT_LINES 5
#define CURSOR_W 12
#define CURSOR_H 19
#define CAPTION_PAD 6
#define MAX_WINDOWS 5
#define DESK_WINDOWS (desktop_is_taskbar() && !period_shell() ? 4 : MAX_WINDOWS)
/* The cursor's place when the pointer is off the desktop, in percent. */
#define CURSOR_X_PCT 62
#define CURSOR_Y_PCT 76

#define KIND_PREFIX (sizeof "RMGUI_WINDOW_FRAME_" - 1u)
#define PART_PREFIX (sizeof "RMGUI_WINDOW_FRAME_PART_" - 1u)

enum { HAS_CLOSE = RMGUI_WINDOW_FRAME_CLOSE, HAS_MINIMIZE = RMGUI_WINDOW_FRAME_MINIMIZE };
static const char *const DEMOS[] = {"LEGACY", "EXPERIENCE", "LION"};
static rmgui_rect_t demo_cells[3];
/* The WINDOW page's readout cell that restores every window. */
static rmgui_rect_t reopen_cell;
static char maximize_hotspots[MAX_WINDOWS][64];
static char resize_hotspots[MAX_WINDOWS][64];

/* A window's place on the desktop; OPEN is 0, the page's first look. */
typedef enum { WIN_OPEN, WIN_MINIMIZED, WIN_CLOSED } win_state_t;
static const char *const STATE_NAMES[] = {"open", "minimized", "closed"};

static const char CLOCK[] = "12:00";

/* The declared windows, and where each first sits, in percent of the area
 * above the taskbar. Id order is taskbar order and the first back-to-front
 * order. The hotspot kinds are desk-<part>-<name>. */
typedef struct {
    const char *name;
    const char *title;
    const char *task; /* the taskbar cell's label */
    const char *hot_title, *hot_close, *hot_minimize, *hot_task;
    rmgui_window_frame_kind_t kind;
    unsigned controls;
    int x, y, w, h;
} desktop_window_t;
static const desktop_window_t WINDOW_WINDOWS[MAX_WINDOWS] = {
    {"notes", "Notes", "Notes", "desk-title-notes", "desk-close-notes",
     "desk-minimize-notes", "desk-task-notes", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_CLOSE | HAS_MINIMIZE, 1, 3, 38, 52},
    {"mail", "Mail", "Mail", "desk-title-mail", "desk-close-mail",
     "desk-minimize-mail", "desk-task-mail", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_MINIMIZE, 14, 40, 40, 56},
    {"clock", "Clock", "Clock", "desk-title-clock", "desk-close-clock",
     "desk-minimize-clock", "desk-task-clock", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_CLOSE, 56, 3, 24, 40},
    {"welcome", "Welcome to the RMGui desktop", "Welcome", "desk-title-welcome",
     "desk-close-welcome", "desk-minimize-welcome", "desk-task-welcome",
     RMGUI_WINDOW_FRAME_KIND_STANDARD, 0, 50, 56, 10, 42},
    {"card", "Card", "Card", "desk-title-card", "desk-close-card",
     "desk-minimize-card", "desk-task-card", RMGUI_WINDOW_FRAME_KIND_CARD,
     HAS_CLOSE, 82, 6, 16, 42}};

static const desktop_window_t TASK_WINDOWS[4] = {
    {"volume", "Volume", "Volume", "desk-title-volume", "desk-close-volume",
     "desk-minimize-volume", "desk-task-volume", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_CLOSE | HAS_MINIMIZE, 2, 5, 38, 48},
    {"bell", "Notifications", "Notifications", "desk-title-bell", "desk-close-bell",
     "desk-minimize-bell", "desk-task-bell", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_CLOSE | HAS_MINIMIZE, 18, 45, 40, 50},
    {"bug", "Bug report", "Bug report", "desk-title-bug", "desk-close-bug",
     "desk-minimize-bug", "desk-task-bug", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_MINIMIZE, 56, 4, 34, 43},
    {"gear", "Settings", "Settings", "desk-title-gear", "desk-close-gear",
     "desk-minimize-gear", "desk-task-gear", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_CLOSE | HAS_MINIMIZE, 61, 53, 36, 44}};
static const desktop_window_t PERIOD_WINDOWS[MAX_WINDOWS] = {
    {"volume", "Finder", "Finder", "desk-title-volume", "desk-close-volume",
     "desk-minimize-volume", "desk-task-volume", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_CLOSE | HAS_MINIMIZE, 2, 4, 76, 76},
    {"bell", "Notifications", "Notifications", "desk-title-bell", "desk-close-bell",
     "desk-minimize-bell", "desk-task-bell", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_CLOSE | HAS_MINIMIZE, 18, 20, 44, 45},
    {"bug", "Diagnostics", "Diagnostics", "desk-title-bug", "desk-close-bug",
     "desk-minimize-bug", "desk-task-bug", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_CLOSE | HAS_MINIMIZE, 28, 25, 44, 45},
    {"gear", "Settings", "Settings", "desk-title-gear", "desk-close-gear",
     "desk-minimize-gear", "desk-task-gear", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_CLOSE | HAS_MINIMIZE, 40, 28, 44, 45},
    {"controls", "Track Info", "Track Info", "desk-title-controls", "desk-close-controls",
     "desk-minimize-controls", "desk-task-controls", RMGUI_WINDOW_FRAME_KIND_STANDARD,
     HAS_CLOSE | HAS_MINIMIZE, 62, 38, 36, 58}
};

static int shell_fallback;
static int clients_uncached;
static unsigned char *damage_saved;
static size_t damage_capacity;
static int is_window_page(void);

static int period_shell(void)
{
    return desktop_is_taskbar() && !shell_fallback &&
        showcase_chrome_active() != SHOWCASE_CHROME_LEGACY;
}

int desktop_period_active(void)
{
    return period_shell();
}

int desktop_clip_safe(size_t index)
{
    return is_window_page() && g.roles[index].cell == DESKTOP_CELL;
}

#define WINDOWS (desktop_is_taskbar() ? (period_shell() ? PERIOD_WINDOWS : TASK_WINDOWS) : WINDOW_WINDOWS)

int desktop_is_taskbar(void)
{
    return PAGES[g.page].hooks == &TASKBAR_PAGE;
}

/* The start globe's pressed-cell marker; taskbar cells use window ids. */
#define PRESSED_START DESK_WINDOWS
#define PRESSED_NONE (-1)

/* What the pointer did to the desktop. */
typedef struct {
    rmgui_layer_t layer;
    uint64_t generation;
    int valid, skin, scale, active, opaque, width, height;
    unsigned font_generation;
    taskbar_client_icon_t icon;
    uint64_t content_key;
    uint64_t renders, recreates;
} desktop_client_t;

typedef struct {
    int ready;
    int demo;
    uint8_t maximized[MAX_WINDOWS];
    rmgui_rect_t restore_frame[MAX_WINDOWS]; /* logical px, relative to desktop */
    int focus_window, focus_control;
    win_state_t state[MAX_WINDOWS];
    /* frame[i] is a dragged frame relative to the desktop's top-left, taken
     * at UI scale placed_scale; unplaced windows sit at their defaults. */
    int placed[MAX_WINDOWS];
    rmgui_rect_t frame[MAX_WINDOWS];
    int placed_scale;
    int z[MAX_WINDOWS]; /* every window id, back to front */
    rmgui_window_frame_drag_t drag;
    int drag_window;             /* the dragged window, -1 idle */
    rmgui_window_frame_t chrome; /* control state of chrome_window */
    int chrome_window;           /* the window the pointer is on, -1 none */
    int pressed_cell;            /* a window id, PRESSED_START or _NONE */
    int focus_icon; /* -1 while keyboard focus belongs to window controls */
    int pressed_notice;
    desktop_shell_view_t view[MAX_WINDOWS];
    uint8_t toolbar_visible[MAX_WINDOWS];
    int shell_focus, shell_capture;
    int pointer_x, pointer_y, pointer_inside;
    desktop_client_t clients[MAX_WINDOWS];
} desktop_state_t;
static desktop_state_t desks[4];
#define desk desks[desktop_is_taskbar() ? (period_shell() ? (showcase_chrome_active() == SHOWCASE_CHROME_TIGER ? 2 : 3) : 1) : 0]

/* Static: the catalog alone is tens of KiB, far past the stack guard. The
 * arrangement of the last arrange() call; slot k of the catalog is window
 * slot_window[k], and window_slot[i] is -1 while window i is closed. */
static rmgui_window_frame_window_decl_t declared_windows[MAX_WINDOWS];
static rmgui_window_frame_decl_t decl;
static rmgui_window_frame_window_t arranged_windows[MAX_WINDOWS];
static rmgui_rect_t taskbar_cells[MAX_WINDOWS], taskbar_labels[MAX_WINDOWS];
static rmgui_rect_t taskbar_separators[MAX_WINDOWS], catalog_tray_cells[4];
static rmgui_window_frame_catalog_t catalog = {
    .windows = arranged_windows, .window_capacity = MAX_WINDOWS,
    .taskbar_cells = taskbar_cells, .taskbar_labels = taskbar_labels,
    .taskbar_separators = taskbar_separators, .taskbar_capacity = MAX_WINDOWS,
    .tray_cells = catalog_tray_cells, .tray_capacity = 4
};
static int slot_window[MAX_WINDOWS];
static int window_slot[MAX_WINDOWS];
static int title_width[MAX_WINDOWS];
static rmgui_size_t floor_size[MAX_WINDOWS]; /* the smallest frame each takes */
static rmgui_rect_t desk_rect, area;
static int arranged;
static rmgui_rect_t tray_icons[4];
/* The first STANDARD window's measured floor, for the readout. */
static rmgui_size_t measured;
static desktop_shell_frame_t shell_frame;
static desktop_shell_layout_t shell_layout;
static char shell_hotspots[DESKTOP_SHELL_MAX_HITS][48];

static int active_window(void);
static int shell_arrange(void);
static int effective_demo(void);
typedef struct { int first, second; uint32_t weight; } wallpaper_tap_t;
static wallpaper_tap_t wallpaper_x[SHEET_MAX_W];

static wallpaper_tap_t wallpaper_tap(int index, int source, int destination)
{
    int64_t denominator = 2 * (int64_t)destination;
    int64_t position = (2 * (int64_t)index + 1) * source - destination;
    int64_t last = denominator * (source - 1);
    wallpaper_tap_t tap;
    if (position < 0) position = 0;
    if (position > last) position = last;
    tap.first = (int)(position / denominator);
    tap.second = tap.first + (tap.first + 1 < source);
    tap.weight = (uint32_t)(((position % denominator) * 65536 + destination) / denominator);
    return tap;
}

static void wallpaper_scale_clip(rmgui_fb_t *destination, const rmgui_fb_t *source,
                                  rmgui_rect_t bounds, rmgui_rect_t clip, int opaque)
{
    clip = rmgui_rect_intersect(clip, bounds);
    clip = rmgui_rect_intersect(clip,
        (rmgui_rect_t){0, 0, destination->width, destination->height});
    if (clip.w <= 0 || clip.h <= 0) return;
    if (!opaque || source->width > 2 * bounds.w ||
        source->height > 2 * bounds.h || bounds.w > SHEET_MAX_W) {
        rmgui_fb_blit_filtered(destination, source,
            (rmgui_rect_t){0, 0, source->width, source->height}, bounds, clip);
        return;
    }
    for (int x = clip.x; x < clip.x + clip.w; ++x)
        wallpaper_x[x - clip.x] = wallpaper_tap(x - bounds.x, source->width, bounds.w);
    for (int y = clip.y; y < clip.y + clip.h; ++y) {
        wallpaper_tap_t ty = wallpaper_tap(y - bounds.y, source->height, bounds.h);
        const uint8_t *top = source->pixels + (size_t)ty.first * (size_t)source->width * 4u;
        const uint8_t *bottom = source->pixels + (size_t)ty.second * (size_t)source->width * 4u;
        uint8_t *out = destination->pixels +
            ((size_t)y * (size_t)destination->width + (size_t)clip.x) * 4u;
        for (int x = 0; x < clip.w; ++x, out += 4) {
            wallpaper_tap_t tx = wallpaper_x[x];
            uint32_t a0, a1, b0, b1;
            memcpy(&a0, top + (size_t)tx.first * 4, sizeof a0);
            memcpy(&a1, top + (size_t)tx.second * 4, sizeof a1);
            memcpy(&b0, bottom + (size_t)tx.first * 4, sizeof b0);
            memcpy(&b1, bottom + (size_t)tx.second * 4, sizeof b1);
            if (a0 == a1 && a0 == b0 && a0 == b1) {
                memcpy(out, &a0, sizeof a0);
                continue;
            }
            if ((a0 == a1 && b0 == b1) || (a0 == b0 && a1 == b1)) {
                const uint8_t *a = top + (size_t)tx.first * 4;
                const uint8_t *b = a0 == a1 ? bottom + (size_t)tx.first * 4 :
                    top + (size_t)tx.second * 4;
                uint32_t weight = a0 == a1 ? ty.weight : tx.weight;
                for (int channel = 0; channel < 3; ++channel)
                    out[channel] = (uint8_t)(((uint32_t)a[channel] * (65536 - weight) +
                        (uint32_t)b[channel] * weight + 32768) >> 16);
                out[3] = 255;
                continue;
            }
            for (int channel = 0; channel < 3; ++channel) {
                uint32_t a = (uint32_t)top[tx.first * 4 + channel] * (65536 - tx.weight) +
                    (uint32_t)top[tx.second * 4 + channel] * tx.weight;
                uint32_t b = (uint32_t)bottom[tx.first * 4 + channel] * (65536 - tx.weight) +
                    (uint32_t)bottom[tx.second * 4 + channel] * tx.weight;
                out[channel] = (uint8_t)(((int64_t)a * 65536 +
                    ((int64_t)b - a) * ty.weight + ((int64_t)1 << 31)) >> 32);
            }
            out[3] = 255;
        }
    }
}

/* The wallpaper scaled to the desktop, kept while the wallpaper's stamp, the
 * desktop size and the opacity choice stand; CPU paints copy from it. */
static struct {
    rmgui_fb_t fb;
    rmgui_source_stamp_t stamp;
    int opaque;
} wall_scaled;

static const rmgui_fb_t *wallpaper_scaled(const rmgui_fb_t *wall, rmgui_rect_t desktop, int opaque)
{
    const rmgui_source_stamp_t *stamp = shell_frame.art->wallpaper_stamp;
    if (wall_scaled.fb.pixels && wall_scaled.fb.width == desktop.w &&
        wall_scaled.fb.height == desktop.h && wall_scaled.opaque == opaque &&
        wall_scaled.stamp.identity == stamp->identity &&
        wall_scaled.stamp.generation == stamp->generation)
        return &wall_scaled.fb;
    rmgui_fb_free(&wall_scaled.fb);
    if (rmgui_fb_alloc(&wall_scaled.fb, desktop.w, desktop.h) != 0) return NULL;
    rmgui_rect_t all = {0, 0, desktop.w, desktop.h};
    wallpaper_scale_clip(&wall_scaled.fb, wall, all, all, opaque);
    wall_scaled.stamp = *stamp;
    wall_scaled.opaque = opaque;
    return &wall_scaled.fb;
}

/* wallpaper_scale_clip of wall over desktop within clip, from the cache. */
static void wallpaper_copy(rmgui_fb_t *fb, const rmgui_fb_t *wall, rmgui_rect_t desktop,
                           rmgui_rect_t clip, int opaque)
{
    const rmgui_fb_t *scaled = wallpaper_scaled(wall, desktop, opaque);
    if (scaled == NULL) wallpaper_scale_clip(fb, wall, desktop, clip, opaque);
    else rmgui_fb_blit_filtered(fb, scaled, (rmgui_rect_t){0, 0, desktop.w, desktop.h},
        desktop, clip);
}

void desktop_wallpaper_scale(rmgui_fb_t *destination, const rmgui_fb_t *source,
                             rmgui_rect_t bounds, rmgui_rect_t clip)
{
    int opaque = 1;
    for (size_t pixel = 0; pixel < (size_t)source->width * (size_t)source->height; ++pixel)
        if (source->pixels[pixel * 4u + 3u] != 255) { opaque = 0; break; }
    wallpaper_scale_clip(destination, source, bounds, clip, opaque);
}

int desktop_prepare(void)
{
    size_t index;
    const rmgui_layout_snapshot_node_t *node;
    sk_material_palette_t palette;
    rmgui_rect_t bounds;
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    if (!desktop_is_taskbar() || showcase_chrome_active() == SHOWCASE_CHROME_LEGACY)
        return 0;
    if (rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, DESKTOP_CELL), &index) != 0 ||
        (node = rmgui_layout_snapshot_node(&g.kernel, index)) == NULL)
        return -1;
    bounds = rmgui_rect_intersect(node->rect, node->clip);
    if (sk_material_palette(&g.style, &palette) != 0 ||
        desktop_art_prepare(g.skin, &palette, g.scale_percent, bounds.w, bounds.h,
                            error, sizeof error) != 0) {
        note_diagnostic(error[0] ? error : "desktop art preparation failed");
        return -1;
    }
    return 0;
}

void desktop_reset(void)
{
    size_t state, window;
    for (state = 0; state < sizeof desks / sizeof desks[0]; ++state)
        for (window = 0; window < MAX_WINDOWS; ++window) {
            rmgui_layer_free(&desks[state].clients[window].layer);
        }
    desktop_tiger_reset();
    desktop_vista_reset();
    desktop_art_shutdown();
    showcase_chrome_shutdown();
    memset(desks, 0, sizeof desks);
    arranged = 0;
    shell_fallback = 0;
    clients_uncached = 0;
    free(damage_saved);
    damage_saved = NULL;
    damage_capacity = 0;
    rmgui_fb_free(&wall_scaled.fb);
}

static void shell_snapshot(void)
{
    int i;
    static const desktop_icon_id_t icons[MAX_WINDOWS] = {
        DESKTOP_ICON_FINDER, DESKTOP_ICON_NOTIFICATIONS, DESKTOP_ICON_DIAGNOSTICS,
        DESKTOP_ICON_SETTINGS, DESKTOP_ICON_MUSIC
    };
    memset(&shell_frame, 0, sizeof shell_frame);
    shell_frame.desktop = desk_rect;
    shell_frame.work_area = area;
    shell_frame.window_count = DESK_WINDOWS;
    shell_frame.pointer_x = g.pointer_x;
    shell_frame.pointer_y = g.pointer_y;
    shell_frame.pointer_inside = g.pointer_inside;
    shell_frame.focus_window = desk.focus_window;
    shell_frame.focus_item = desk.shell_focus;
    shell_frame.capture_item = desk.shell_capture;
    shell_frame.time_ms = g.clock_ms;
    shell_frame.scale_percent = g.scale_percent;
    shell_frame.motion_enabled = 1;
    shell_frame.skin = skins_art_context(g.skin);
    shell_frame.art = desktop_art_current();
    for (i = 0; i < DESK_WINDOWS; ++i) {
        desktop_shell_window_t *w = &shell_frame.windows[i];
        int slot = window_slot[i];
        w->id = i;
        (void)snprintf(w->title, sizeof w->title, "%s",
            i == 0 && showcase_chrome_active() == SHOWCASE_CHROME_VISTA ? "Welcome Center" :
            i == 4 && showcase_chrome_active() == SHOWCASE_CHROME_VISTA ? "Controls" : WINDOWS[i].title);
        w->state = (desktop_shell_window_state_t)desk.state[i];
        w->icon = icons[i];
        w->view = desk.view[i];
        w->active = (uint8_t)(i == active_window() && !settings_is_open());
        w->toolbar_visible = desk.toolbar_visible[i];
        if (slot >= 0) w->chrome = catalog.windows[slot];
        shell_frame.z_order[i] = desk.z[i];
    }
}

static int shell_arrange(void)
{
    int result;
    shell_snapshot();
    result = showcase_chrome_active() == SHOWCASE_CHROME_TIGER ?
        desktop_tiger_arrange(&shell_frame, &shell_layout) :
        desktop_vista_arrange(&shell_frame, &shell_layout);
    if (result == 0) {
        area = shell_layout.work_area;
        shell_frame.work_area = area;
    }
    return result;
}

static void desk_start(void)
{
    int i;
    if (desk.ready)
        return;
    memset(&desk, 0, sizeof desk);
    for (i = 0; i < DESK_WINDOWS; ++i)
        desk.z[i] = i;
    desk.drag_window = desk.chrome_window = -1;
    desk.pressed_cell = PRESSED_NONE;
    desk.focus_window = 0;
    desk.focus_control = RMGUI_WINDOW_FRAME_CONTROL_CLOSE;
    desk.focus_icon = -1;
    desk.shell_focus = desk.shell_capture = -1;
    for (i = 0; i < DESK_WINDOWS; ++i) {
        desk.toolbar_visible[i] = 1;
        desk.view[i] = i == 4 ? (showcase_chrome_active() == SHOWCASE_CHROME_TIGER ?
            DESKTOP_VIEW_TRACK_INFO : DESKTOP_VIEW_CONTROLS) : DESKTOP_VIEW_HOME;
        if (period_shell() && i > 0 && i < 4)
            desk.state[i] = WIN_MINIMIZED;
        if (period_shell() && showcase_chrome_active() == SHOWCASE_CHROME_VISTA &&
            (i == 1 || i == 4)) desk.state[i] = WIN_CLOSED;
    }
    desk.ready = 1;
}

int desktop_build(int readout_parent, int desktop_parent)
{
    rmgui_layout_node_t readout =
        node_new(node_id(TAG_EXHIBIT, READOUT_CELL), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, DESKTOP_CELL), RMGUI_LAYOUT_NODE_KIND_FIXED);

    if (desktop_is_taskbar() && taskbar_mesh_prepare() != 0)
        return -1;
    node.focusable = 1;
    readout.focusable = 1;
    readout.preferred_h = (READOUT_LINES - desktop_is_taskbar()) *
                          rmgui_font_line_height(body_px());
    readout.min_w = 0;
    node.preferred_w = dpx(DESKTOP_W);
    node.preferred_h = dpx(DESKTOP_H);
    node.min_w = 0;
    node.min_h = dpx(DESKTOP_H);
    node.flex = 1;
    return exhibit_node(&readout, readout_parent, READOUT_CELL, NULL) != 0 ||
                   exhibit_node(&node, desktop_parent, DESKTOP_CELL, NULL) != 0
               ? -1
               : 0;
}

static int percent(int extent, int pct)
{
    return (int)((long long)extent * pct / 100);
}

static int larger(int a, int b)
{
    return a > b ? a : b;
}

/* `pos` for a `size` long span kept inside [lo, lo + room); lo wins when
 * the span is longer than the room. */
static int keep_inside(int pos, int size, int lo, int room)
{
    if (pos > lo + room - size)
        pos = lo + room - size;
    return pos < lo ? lo : pos;
}

/* The caption naming a window's declared kind. */
static const char *caption_of(rmgui_window_frame_kind_t kind)
{
    return name_tail(name_of(WINDOW_FRAME_KIND_NAMES,
                             NAMES_COUNT(WINDOW_FRAME_KIND_NAMES), (int)kind),
                     KIND_PREFIX);
}

/* The caption naming the controls a window keeps. */
static const char *controls_of(int id)
{
    switch (WINDOWS[id].controls) {
    case HAS_CLOSE | HAS_MINIMIZE:
        return "close and minimize";
    case HAS_CLOSE:
        return "close only";
    case HAS_MINIMIZE:
        return "minimize only";
    default:
        return "no controls";
    }
}

static int text_w(const char *text, int font_px)
{
    return rmgui_font_measure(&g.font, text, strlen(text), font_px);
}

static const char *title_of(int id)
{
    if (period_shell() && showcase_chrome_active() == SHOWCASE_CHROME_VISTA) {
        if (id == 0) return "Welcome Center";
        if (id == 4) return "Controls";
    }
    return WINDOWS[id].title;
}

static int is_window_page(void)
{
    return desktop_is_taskbar() || (page_is_class(g.page) &&
           page_class(g.page) == RMGUI_STYLE_CLASS_WINDOW);
}

static unsigned flags_of(int id)
{
    unsigned flags = (WINDOWS[id].controls & (SHOW(RMGUI_WINDOW_FRAME_CLOSE) |
                      SHOW(RMGUI_WINDOW_FRAME_MINIMIZE))) | SHOW(RMGUI_WINDOW_FRAME_RESIZABLE);
    if (effective_demo() && WINDOWS[id].kind == RMGUI_WINDOW_FRAME_KIND_STANDARD &&
        WINDOWS[id].controls)
        flags |= SHOW(RMGUI_WINDOW_FRAME_MAXIMIZABLE);
    if (!period_shell() && desk.demo && id == 2)
        flags &= ~RMGUI_WINDOW_FRAME_RESIZABLE;
    return flags & SHOW(RMGUI_WINDOW_FRAME_FLAGS_ALL);
}

static int effective_demo(void)
{
    int demo = !desktop_is_taskbar() ? desk.demo : 0;
    if (desktop_is_taskbar() && shell_fallback)
        return 0;
    if (!demo) {
        showcase_chrome_kind_t kind = showcase_chrome_active();
        demo = kind == SHOWCASE_CHROME_VISTA ? 1 : kind == SHOWCASE_CHROME_TIGER ? 2 : 0;
    }
    return demo;
}

static void apply_demo(rmgui_style_resolved_t *rs, int demo)
{
    rs->controls_side = demo == 2;
    rs->controls_order = demo == 1 ? 1 : 0;
    rs->glyph_hover_only = demo == 2;
    if (demo == 2) {
        rs->shadow = g.style.colors.border_strong;
        rs->shadow_offset_y = dpx(4);
        rs->shadow_blur = dpx(6);
        rs->shadow_radius = dpx(5);
    }
}

void showcase_window_style(rmgui_style_resolved_t *rs)
{
    int demo = showcase_chrome_active() == SHOWCASE_CHROME_TIGER ? 2 :
               showcase_chrome_active() == SHOWCASE_CHROME_VISTA ? 1 : 0;
    if (g.skin != 0 && (rs->states & RMGUI_STYLE_STATE_INACTIVE))
        rs->states &= (rmgui_style_states_t)~RMGUI_STYLE_STATE_FOCUSED;
    if (g.skin != 0)
        rs->states &= (rmgui_style_states_t)~(RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED);
    if (demo)
        apply_demo(rs, demo);
    if (demo == 2 && (rs->states & RMGUI_STYLE_STATE_INACTIVE))
        rs->text = g.style.colors.text_muted;
}

static showcase_chrome_spec_t desktop_chrome_spec(void)
{
    int demo = effective_demo();
    showcase_chrome_spec_t spec = {
        demo == 2 ? SHOWCASE_CHROME_TIGER : demo == 1 ? SHOWCASE_CHROME_VISTA : SHOWCASE_CHROME_LEGACY,
        g.scale_percent, 0, 0, 0
    };
    return spec;
}

static void desktop_window_style(rmgui_style_resolved_t *rs)
{
    showcase_window_style(rs);
    if (!desktop_is_taskbar() && desk.demo)
        apply_demo(rs, desk.demo);
}

/* ------------------------------------------------------------ arranging */

/* Window `id`'s frame before the catalog: its dragged frame or its default,
 * no smaller than `floor`, kept inside the area. */
static rmgui_rect_t frame_of(int id, rmgui_size_t floor)
{
    rmgui_rect_t f;
    if (desk.maximized[id])
        return area;

    if (desk.placed[id]) {
        f = desk.frame[id];
        f.x += desk_rect.x;
        f.y += desk_rect.y;
    } else {
        int vista = period_shell() && id == 0 && showcase_chrome_active() == SHOWCASE_CHROME_VISTA;
        int tiger = period_shell() && id == 0 && showcase_chrome_active() == SHOWCASE_CHROME_TIGER;
        f.x = area.x + percent(area.w, vista ? 18 : tiger ? 1 : WINDOWS[id].x);
        f.y = area.y + percent(area.h, vista ? 18 : tiger ? 2 : WINDOWS[id].y);
        f.w = percent(area.w, vista ? 63 : tiger ? 82 : WINDOWS[id].w);
        f.h = percent(area.h, vista ? 64 : tiger ? 79 : WINDOWS[id].h);
    }
    f.w = larger(f.w, floor.w);
    f.h = larger(f.h, floor.h);
    if (f.w > area.w && area.w >= floor.w)
        f.w = area.w;
    if (f.h > area.h && area.h >= floor.h)
        f.h = area.h;
    f.x = keep_inside(f.x, f.w, area.x, area.w);
    f.y = keep_inside(f.y, f.h, area.y, area.h);
    return f;
}

/* Declares every window not closed, in id order, under distinct WINDOW and
 * DESKTOP resolved records. */
static int declare(const rmgui_style_resolved_t *window,
                   const rmgui_desktop_style_resolved_t *desktop)
{
    int line_h = rmgui_font_line_height(body_px());
    int taskbar_h = !desktop_is_taskbar() ? 0 :
        dpx(period_shell() ? (showcase_chrome_active() == SHOWCASE_CHROME_TIGER ? 22 : 24) :
                             taskbar_icon_size());
    size_t n = 0;
    int id;
    showcase_chrome_spec_t spec = desktop_chrome_spec();

    if (desk_rect.w <= 0 || desk_rect.h <= taskbar_h)
        return -1;
    area = (rmgui_rect_t){desk_rect.x, desk_rect.y, desk_rect.w,
                          desk_rect.h - taskbar_h};
    if (period_shell() && showcase_chrome_active() == SHOWCASE_CHROME_TIGER) {
        area.y += taskbar_h;
        area.h = desk_rect.h - taskbar_h - dpx(71);
    }
    memset(&decl, 0, sizeof decl);
    memset(declared_windows, 0, sizeof declared_windows);
    decl.windows = declared_windows;
    decl.desktop = desk_rect;
    SHOW(rmgui_window_frame_metrics)(window, desktop, taskbar_h,
                                     text_w(CLOCK, window->font_px),
                                     dpx(CURSOR_W), dpx(CURSOR_H), &decl.metrics);
    if (desktop_is_taskbar()) {
        int diameter = 3 * taskbar_h / 2;
        decl.metrics.start_orb = (rmgui_rect_t){desktop->start_orb_left,
            taskbar_h - diameter, diameter, diameter};
        decl.metrics.taskbar_buttons_left =
            desktop->start_orb_left + diameter + dpx(4);
        decl.metrics.tray_cell_width = 4 * taskbar_h;
        decl.metrics.tray_count = 1;
    } else {
        decl.metrics.start_orb = (rmgui_rect_t){0, 0, 0, 0};
    }
    decl.metrics.taskbar_top = area.h;
    for (id = 0; id < DESK_WINDOWS; ++id) {
        rmgui_window_frame_window_decl_t *wd = &decl.windows[n];
        int title_w = text_w(title_of(id), window->font_px);
        int task_w = text_w(WINDOWS[id].task, window->font_px);
        rmgui_size_t content = {
            larger(text_w(caption_of(WINDOWS[id].kind), body_px()),
                   text_w(controls_of(id), body_px())) +
                2 * dpx(CAPTION_PAD),
            (desktop_is_taskbar() && id == 1 ? 3 : 2) * line_h +
                2 * dpx(CAPTION_PAD)};
        if (period_shell()) {
            int tiger = spec.kind == SHOWCASE_CHROME_TIGER;
            if (id == 0)
                content = (rmgui_size_t){dpx(300),
                    tiger ? dpx(29) + dpx(23) + dpx(50) : dpx(180)};
            else if (id == 4)
                content = (rmgui_size_t){dpx(tiger ? 225 : 220), dpx(tiger ? 50 : 156)};
        }
        rmgui_size_t floor = content;
        showcase_chrome_spec_t window_spec = spec;
        if (period_shell() && id == 0 && spec.kind == SHOWCASE_CHROME_TIGER) {
            window_spec.proxy_size = dpx(16);
            window_spec.proxy_gap = dpx(4);
            window_spec.trailing_width = dpx(28);
        }

        window_slot[id] = -1;
        title_width[id] = title_w;
        if (desk.state[id] == WIN_CLOSED || (period_shell() &&
            spec.kind == SHOWCASE_CHROME_VISTA && (id == 1 || id == 4)))
            continue;
        if (WINDOWS[id].kind == RMGUI_WINDOW_FRAME_KIND_STANDARD &&
            WINDOWS[id].controls != 0) {
            floor = showcase_chrome_measure(window, &window_spec, title_w, content,
                effective_demo() ? flags_of(id) : HAS_CLOSE | HAS_MINIMIZE | RMGUI_WINDOW_FRAME_RESIZABLE);
            if (id == 0)
                measured = floor;
        } else if (WINDOWS[id].kind == RMGUI_WINDOW_FRAME_KIND_STANDARD) {
            /* No controls: the title alone sets the width, so it shows
             * whole only in the width the controls would have taken. */
            floor = showcase_chrome_measure(window, &spec, 0, content,
                effective_demo() ? flags_of(id) : HAS_CLOSE | HAS_MINIMIZE | RMGUI_WINDOW_FRAME_RESIZABLE);
            floor.w = larger(floor.w, title_w + 2 * decl.metrics.border_width +
                                          2 * dpx(CAPTION_PAD));
        }
        floor_size[id] = floor;
        wd->kind = WINDOWS[id].kind;
        wd->flags = (uint8_t)flags_of(id);
        wd->maximized = desk.maximized[id];
        wd->frame = frame_of(id, floor);
        wd->title_label_w = title_w;
        wd->taskbar_min_w = 2 * desktop->taskbar_button_padding_x;
        wd->taskbar_desired_w = task_w + 4 * desktop->taskbar_button_padding_x;
        wd->min_content_w = content.w;
        wd->min_content_h = content.h;
        slot_window[n] = id;
        window_slot[id] = (int)n;
        ++n;
    }
    decl.window_count = n;
    decl.taskbar_count = desktop_is_taskbar() ? n : 0;
    if (g.pointer_inside && rect_contains(desk_rect, g.pointer_x, g.pointer_y)) {
        decl.cursor_x = g.pointer_x;
        decl.cursor_y = g.pointer_y;
    } else {
        decl.cursor_x = area.x + percent(area.w, CURSOR_X_PCT);
        decl.cursor_y = area.y + percent(area.h, CURSOR_Y_PCT);
    }
    return 0;
}


/* Arranges the desktop from its state and the published desktop cell: 1
 * when the catalog now holds it, 0 off the WINDOW page, when the cell is not
 * published, or when the declaration was refused. */
static int arrange(void)
{
    rmgui_style_resolved_t rs;
    rmgui_desktop_style_resolved_t shell;
    const rmgui_layout_snapshot_node_t *node;
    size_t index = 0;

    shell_fallback = 0;
    desk_start();
    arranged = 0;
    if (!is_window_page() ||
        rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, DESKTOP_CELL), &index) != 0 ||
        (node = rmgui_layout_snapshot_node(&g.kernel, index)) == NULL ||
        resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0 ||
        SHOW(rmgui_style_resolve_desktop)(&g.style, g.scale_percent, &shell) != 0)
        return 0;
    desktop_window_style(&rs);
    if (desk.placed_scale != g.scale_percent) {
        memset(desk.placed, 0, sizeof desk.placed);
        desk.placed_scale = g.scale_percent;
    }
    desk_rect = desktop_is_taskbar() ?
        rmgui_rect_intersect(node->rect, node->clip) : node->rect;
    arranged = declare(&rs, &shell) == 0 &&
               SHOW(rmgui_window_frame_catalog)(&decl, &catalog) == 0;
    if (arranged && effective_demo()) {
        size_t i;
        showcase_chrome_spec_t spec = desktop_chrome_spec();
        for (i = 0; i < catalog.window_count; ++i) {
            int id = slot_window[i];
            showcase_chrome_spec_t window_spec = spec;
            rmgui_rect_t proxy;
            if (period_shell() && id == 0 && spec.kind == SHOWCASE_CHROME_TIGER) {
                window_spec.proxy_size = dpx(16);
                window_spec.proxy_gap = dpx(4);
                window_spec.trailing_width = dpx(28);
            }
            if (WINDOWS[id].kind == RMGUI_WINDOW_FRAME_KIND_STANDARD &&
                showcase_chrome_arrange(&rs, &window_spec, decl.windows[i].frame,
                    title_width[id], flags_of(id), desk.maximized[id], &catalog.windows[i], &proxy) != 0) {
                arranged = 0;
                break;
            }
        }
    }
    if (period_shell() && (!arranged || shell_arrange() != 0)) {
        shell_fallback = 1;
        desk_start();
        arranged = declare(&rs, &shell) == 0 &&
                   SHOW(rmgui_window_frame_catalog)(&decl, &catalog) == 0;
    }
    memset(tray_icons, 0, sizeof tray_icons);
    if (arranged && desktop_is_taskbar() && catalog.tray.w > 0) {
        int i;
        for (i = 0; i < 4; ++i)
            tray_icons[i] = (rmgui_rect_t){catalog.tray.x + i * catalog.taskbar.h,
                catalog.tray.y, catalog.taskbar.h, catalog.taskbar.h};
    }
    memset(demo_cells, 0, sizeof demo_cells);
    reopen_cell = (rmgui_rect_t){0, 0, 0, 0};
    if (!desktop_is_taskbar() &&
        rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, READOUT_CELL), &index) == 0 &&
        (node = rmgui_layout_snapshot_node(&g.kernel, index)) != NULL) {
        int line_h = rmgui_font_line_height(body_px());
        int j;
        for (j = 0; j < 3; ++j)
            demo_cells[j] = (rmgui_rect_t){node->rect.x + j * node->rect.w / 4,
                node->rect.y + line_h, node->rect.w / 4, line_h};
        reopen_cell = (rmgui_rect_t){node->rect.x + 3 * node->rect.w / 4,
            node->rect.y + line_h, node->rect.w / 4, line_h};
    }
    desk.pointer_x = g.pointer_x;
    desk.pointer_y = g.pointer_y;
    desk.pointer_inside = g.pointer_inside;
    return arranged;
}

/* ------------------------------------------------------------ the state */

static const rmgui_window_frame_window_t *window_of(int id)
{
    return window_slot[id] >= 0 ? &catalog.windows[window_slot[id]] : NULL;
}

static rmgui_rect_t notification_target(const rmgui_window_frame_window_t *w)
{
    rmgui_rect_t r = inset(w->content, dpx(CAPTION_PAD));
    r.y += 2 * rmgui_font_line_height(body_px());
    r.h = rmgui_font_line_height(body_px());
    return rmgui_rect_intersect(r, w->content);
}

/* The frontmost open window, -1 when none is. */
static int active_window(void)
{
    int k;
    for (k = DESK_WINDOWS - 1; k >= 0; --k)
        if (desk.state[desk.z[k]] == WIN_OPEN)
            return desk.z[k];
    return -1;
}

static void raise_window(int id)
{
    int k, at = 0;
    for (k = 0; k < DESK_WINDOWS; ++k)
        if (desk.z[k] == id)
            at = k;
    for (k = at; k + 1 < DESK_WINDOWS; ++k)
        desk.z[k] = desk.z[k + 1];
    desk.z[DESK_WINDOWS - 1] = id;
}

/* Whether an open window in front of window `id` holds (x, y). */
static int covered_at(int id, int x, int y)
{
    int k = 0;
    while (k < DESK_WINDOWS && desk.z[k] != id)
        ++k;
    for (++k; k < DESK_WINDOWS; ++k) {
        const rmgui_window_frame_window_t *w = window_of(desk.z[k]);
        if (desk.state[desk.z[k]] == WIN_OPEN && w != NULL &&
            rect_contains(w->frame, x, y))
            return 1;
    }
    return 0;
}

/* Whether an open window in front of window `id` covers part of `r`. */
static int covered(int id, rmgui_rect_t r)
{
    int k = 0;
    while (k < DESK_WINDOWS && desk.z[k] != id)
        ++k;
    for (++k; k < DESK_WINDOWS; ++k) {
        const rmgui_window_frame_window_t *w = window_of(desk.z[k]);
        rmgui_rect_t both;
        if (desk.state[desk.z[k]] != WIN_OPEN || w == NULL)
            continue;
        both = rmgui_rect_intersect(r, w->frame);
        if (both.w > 0 && both.h > 0)
            return 1;
    }
    return 0;
}

/* The frontmost open window holding (x, y), -1 when none does. */
static int window_at(int x, int y)
{
    int k;
    for (k = DESK_WINDOWS - 1; k >= 0; --k) {
        const rmgui_window_frame_window_t *w = window_of(desk.z[k]);
        if (desk.state[desk.z[k]] == WIN_OPEN && w != NULL &&
            rect_contains(w->frame, x, y))
            return desk.z[k];
    }
    return -1;
}

static int start_at(int x, int y)
{
    rmgui_rect_t globe = catalog.start_orb;
    int64_t dx, dy, width = globe.w, height = globe.h;
    if (period_shell())
        return 0;
    if (!rect_contains(globe, x, y))
        return 0;
    dx = 2 * (int64_t)(x - globe.x) + 1 - width;
    dy = 2 * (int64_t)(y - globe.y) + 1 - height;
    return dx * dx * height * height + dy * dy * width * width <=
           width * width * height * height;
}

/* The taskbar cell's window or the start globe under (x, y). */
static int cell_at(int x, int y)
{
    size_t k;
    if (period_shell())
        return PRESSED_NONE;
    if (start_at(x, y))
        return PRESSED_START;
    if (desktop_is_taskbar())
        for (k = 0; k < 4; ++k)
            if (rect_contains(tray_icons[k], x, y))
                return (int)k;
    for (k = 0; k < catalog.taskbar_count; ++k)
        if (rect_contains(catalog.taskbar_cells[k], x, y))
            return slot_window[k];
    return PRESSED_NONE;
}

/* The mesh icon the pointer hovers in the Experience shell's taskbar, as the
 * last arranged frame paints it: 0 the start globe, otherwise a tray or task
 * icon; -1 none. rect, when given, receives the hovered hit's rectangle. */
static int shell_taskbar_hover(rmgui_rect_t *rect)
{
    size_t i;
    if (showcase_chrome_active() != SHOWCASE_CHROME_VISTA)
        return -1;
    for (i = 0; i < shell_layout.hit_count; ++i) {
        const desktop_shell_hit_t *hit = &shell_layout.hits[i];
        int icon = hit->kind == DESKTOP_HIT_START ? 0 :
            hit->kind == DESKTOP_HIT_TRAY ? hit->item + 1 :
            hit->kind == DESKTOP_HIT_TASK && hit->window_id != 0 ? hit->window_id + 1 : -1;
        if (icon < 0 || !(desktop_vista_hit_state(&shell_frame, hit) & RMGUI_STYLE_STATE_HOVER))
            continue;
        if (rect != NULL) *rect = hit->rect;
        return icon;
    }
    return -1;
}

int desktop_taskbar_hover(void)
{
    int cell;
    if (!arranged)
        return -1;
    if (period_shell())
        return shell_taskbar_hover(NULL);
    if (!desktop_is_taskbar())
        return -1;
    cell = g.pointer_inside ? cell_at(g.pointer_x, g.pointer_y) : PRESSED_NONE;
    if (cell != PRESSED_NONE)
        return cell == PRESSED_START ? 0 : cell + 1;
    return g.focus_exhibit == node_id(TAG_EXHIBIT, DESKTOP_CELL) ?
               desk.focus_icon : -1;
}

/* A taskbar cell: restores a minimized window, raises an open one behind
 * another, and minimizes the active one when it keeps a minimize control. */
static void taskbar_action(int id)
{
    if (period_shell() && showcase_chrome_active() == SHOWCASE_CHROME_VISTA &&
        (id == 1 || id == 4)) {
        desktop_vista_open_popup(id);
        return;
    }
    if (desk.state[id] == WIN_CLOSED) {
        desk.state[id] = WIN_OPEN;
        desk.placed[id] = desk.maximized[id] = 0;
        raise_window(id);
        return;
    }
    if (desk.state[id] == WIN_MINIMIZED) {
        desk.state[id] = WIN_OPEN;
        raise_window(id);
    } else if (id != active_window()) {
        raise_window(id);
    } else if (WINDOWS[id].controls & HAS_MINIMIZE) {
        desk.state[id] = WIN_MINIMIZED;
    }
}

/* The start globe reopens every closed window at its default place, in front. */
static void reopen_closed(void)
{
    int id;
    for (id = 0; id < DESK_WINDOWS; ++id) {
        if (period_shell() && showcase_chrome_active() == SHOWCASE_CHROME_VISTA &&
            (id == 1 || id == 4)) continue;
        if (desk.state[id] != WIN_CLOSED)
            continue;
        desk.state[id] = WIN_OPEN;
        desk.placed[id] = 0;
        desk.maximized[id] = 0;
        raise_window(id);
    }
}

/* The WINDOW page has no taskbar: its REOPEN cell brings back every
 * minimized window where it was and every closed one at its default place. */
static void restore_all(void)
{
    int id;
    for (id = 0; id < DESK_WINDOWS; ++id) {
        if (desk.state[id] != WIN_MINIMIZED)
            continue;
        desk.state[id] = WIN_OPEN;
        raise_window(id);
    }
    reopen_closed();
}

/* Ends every pointer interaction: the drag, the control press, the cell. */
static void let_go(void)
{
    rmgui_input_t leave;
    rmgui_rect_t out;

    memset(&leave, 0, sizeof leave);
    leave.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
    if (desk.chrome_window >= 0 && window_of(desk.chrome_window) != NULL) {
        (void)rmgui_window_frame_drag(&desk.drag, window_of(desk.chrome_window),
                                      (rmgui_size_t){0, 0}, area, NULL, &leave, &out);
        (void)rmgui_window_frame_input(&desk.chrome,
                                       window_of(desk.chrome_window), &leave);
    }
    memset(&desk.drag, 0, sizeof desk.drag);
    memset(&desk.chrome, 0, sizeof desk.chrome);
    desk.drag_window = desk.chrome_window = -1;
    desk.pressed_cell = PRESSED_NONE;
    desk.pressed_notice = 0;
}

/* A control ACTION of window `id`. */
static void control_action(int id, int control)
{
    if (control == RMGUI_WINDOW_FRAME_CONTROL_CLOSE) {
        desk.state[id] = WIN_CLOSED;
    } else if (control == RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE) {
        desk.state[id] = WIN_MINIMIZED;
    } else if (control == SHOW(RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE)) {
        const rmgui_window_frame_window_t *w = window_of(id);
        if (!desk.maximized[id] && w) {
            desk.restore_frame[id] = (rmgui_rect_t){
                (w->frame.x - desk_rect.x) * 100 / g.scale_percent,
                (w->frame.y - desk_rect.y) * 100 / g.scale_percent,
                w->frame.w * 100 / g.scale_percent,
                w->frame.h * 100 / g.scale_percent};
            desk.maximized[id] = 1;
        }
    } else if (control == SHOW(RMGUI_WINDOW_FRAME_CONTROL_RESTORE)) {
        rmgui_rect_t r = desk.restore_frame[id];
        desk.maximized[id] = 0;
        desk.frame[id] = (rmgui_rect_t){dpx(r.x), dpx(r.y), dpx(r.w), dpx(r.h)};
        desk.placed[id] = 1;
    }
}

/* One pointer event on a window: the drag and the control state both see
 * it, as rmgui_window_frame_drag asks. */
static void window_event(int id, const rmgui_input_t *in)
{
    const rmgui_window_frame_window_t *w = window_of(id);
    rmgui_size_t min;
    rmgui_rect_t out;
    rmgui_input_result_t d, r;

    min = floor_size[id];
    d = SHOW(rmgui_window_frame_drag)(&desk.drag, w, min, area, NULL, in, &out);
    if (d.kind == RMGUI_INPUT_RESULT_CHANGE) {
        desk.frame[id] = (rmgui_rect_t){out.x - desk_rect.x, out.y - desk_rect.y,
                                         out.w, out.h};
        desk.placed[id] = 1;
    }
    desk.drag_window = desk.drag.part != RMGUI_WINDOW_FRAME_PART_NONE ? id : -1;
    r = SHOW(rmgui_window_frame_input)(&desk.chrome, w, in);
    note_result("desktop", d.kind == RMGUI_INPUT_RESULT_CHANGE ? d : r);
    if (r.kind == RMGUI_INPUT_RESULT_ACTION) {
        control_action(id, r.value);
        let_go();
    }
}


/* A pointer event on the desktop: 1 when consumed. */
static int desktop_route(const rmgui_input_t *in)
{
    int x, y, target;

    if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE) {
        let_go();
        return 1;
    }
    if (in->kind != RMGUI_INPUT_KIND_POINTER_MOVE &&
        in->kind != RMGUI_INPUT_KIND_POINTER_PRESS &&
        in->kind != RMGUI_INPUT_KIND_POINTER_RELEASE)
        return 0;
    x = in->u.pointer.x;
    y = in->u.pointer.y;
    /* A press held on a window keeps every event until its release. */
    target = desk.chrome.capture ? desk.chrome_window :
        (start_at(x, y) || desk.pressed_cell == PRESSED_START) ?
            -1 : window_at(x, y);
    if (target != desk.chrome_window) {
        let_go();
        desk.chrome_window = target;
    }
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        if (desktop_is_taskbar())
            desk.focus_icon = -1;
        desk.pressed_cell = target < 0 ? cell_at(x, y) : PRESSED_NONE;
        if (target >= 0)
            raise_window(target);
        if (target >= 0) {
            const rmgui_window_frame_window_t *w = window_of(target);
            desk.pressed_notice = desktop_is_taskbar() && target == 1 &&
                                  rect_contains(notification_target(w), x, y);
            desk.focus_window = target;
            desk.focus_control = rect_contains(w->close_button, x, y) ?
                RMGUI_WINDOW_FRAME_CONTROL_CLOSE : rect_contains(w->minimize_button, x, y) ?
                RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE : RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE;
        }
    }
    if (target >= 0) {
        if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE && desk.pressed_notice) {
            if (desktop_is_taskbar() && target == 1 &&
                rect_contains(notification_target(window_of(target)), x, y))
                taskbar_notifications_change(-1);
            desk.pressed_notice = 0;
        }
        window_event(target, in);
    } else if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
        int cell = cell_at(x, y);
        if (cell == PRESSED_START && cell == desk.pressed_cell)
            reopen_closed();
        else if (cell != PRESSED_NONE && cell == desk.pressed_cell)
            taskbar_action(cell);
        desk.pressed_cell = PRESSED_NONE;
    }
    return rect_contains(desk_rect, x, y) || target >= 0;
}

static void shell_command(const desktop_shell_command_t *command)
{
    int id = command->window_id;
    if (command->kind == DESKTOP_COMMAND_NONE)
        return;
    if (command->kind == DESKTOP_COMMAND_OPEN_SETTINGS) {
        if (!settings_is_open())
            settings_toggle();
        return;
    }
    if (id < 0 || id >= DESK_WINDOWS)
        return;
    if (period_shell() && showcase_chrome_active() == SHOWCASE_CHROME_VISTA &&
        (id == 1 || id == 4)) {
        if (command->kind == DESKTOP_COMMAND_RESTORE ||
            command->kind == DESKTOP_COMMAND_RAISE ||
            command->kind == DESKTOP_COMMAND_CHANGE_LOCAL_VIEW)
            desktop_vista_open_popup(id);
        return;
    }
    desk.clients[id].valid = 0;
    switch (command->kind) {
    case DESKTOP_COMMAND_RAISE:
    case DESKTOP_COMMAND_RESTORE:
        desk.state[id] = WIN_OPEN;
        desk.focus_window = id;
        raise_window(id);
        break;
    case DESKTOP_COMMAND_MINIMIZE:
        desk.state[id] = WIN_MINIMIZED;
        break;
    case DESKTOP_COMMAND_CLOSE:
        desk.state[id] = WIN_CLOSED;
        break;
    case DESKTOP_COMMAND_CHANGE_LOCAL_VIEW:
        desk.view[id] = command->view;
        desk.state[id] = WIN_OPEN;
        desk.focus_window = id;
        raise_window(id);
        break;
    case DESKTOP_COMMAND_TOGGLE_TOOLBAR:
        desk.toolbar_visible[id] ^= 1;
        break;
    default:
        break;
    }
}

static int shell_input(const rmgui_input_t *in)
{
    desktop_shell_command_t command = {DESKTOP_COMMAND_NONE, -1, DESKTOP_VIEW_HOME};
    desktop_shell_receipt_t state;
    int result;
    shell_snapshot();
    result = showcase_chrome_active() == SHOWCASE_CHROME_TIGER ?
        desktop_tiger_input(&shell_frame, &shell_layout, in, &command) :
        desktop_vista_input(&shell_frame, &shell_layout, in, &command);
    if (result < 0) {
        note_diagnostic("desktop shell input rejected");
        return 0;
    }
    if (!result)
        return 0;
    shell_command(&command);
    if (showcase_chrome_active() == SHOWCASE_CHROME_TIGER)
        desktop_tiger_receipt(&shell_frame, &shell_layout, &state);
    else
        desktop_vista_receipt(&shell_frame, &shell_layout, &state);
    desk.shell_focus = state.focused_hit;
    desk.shell_capture = state.captured_hit;
    return 1;
}


static int desktop_event_impl(size_t index, const rmgui_input_t *in)
{
    int consumed, i;

    if (!arrange())
        return 0;
    if (g.roles[index].cell == READOUT_CELL) {
        if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
            if (desktop_is_taskbar())
                return 0;
            if (rect_contains(reopen_cell, in->u.pointer.x, in->u.pointer.y)) {
                let_go();
                restore_all();
                damage_full();
                return 1;
            }
            for (i = 0; i < 3; ++i) {
                if (!rect_contains(demo_cells[i], in->u.pointer.x, in->u.pointer.y))
                    continue;
                let_go();
                desk.demo = i;
                g.frame_chrome_valid = 0;
                memset(desk.maximized, 0, sizeof desk.maximized);
                memset(desk.placed, 0, sizeof desk.placed);
                damage_full();
                return 1;
            }
        }
        return 0;
    }
    if (g.roles[index].cell != DESKTOP_CELL)
        return 0;
    if (period_shell() && !desk.chrome.capture && shell_input(in)) {
        (void)arrange();
        return 1;
    }
    if (desktop_is_taskbar() && !period_shell()) {
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN)
            desk.focus_icon = 0;
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT)
            desk.focus_icon = -1;
        if (in->kind == RMGUI_INPUT_KIND_KEY) {
            if (in->u.key.key == RMGUI_INPUT_KEY_UP ||
                in->u.key.key == RMGUI_INPUT_KEY_DOWN) {
                desk.focus_icon = in->u.key.key == RMGUI_INPUT_KEY_UP ? 0 : -1;
                damage_full();
                return 1;
            }
            if ((!desk.demo || desk.focus_icon >= 0) &&
                (in->u.key.key == RMGUI_INPUT_KEY_LEFT ||
                 in->u.key.key == RMGUI_INPUT_KEY_RIGHT)) {
                int direction = in->u.key.key == RMGUI_INPUT_KEY_RIGHT ? 1 : -1;
                desk.focus_icon = (desk.focus_icon + direction + 5) % 5;
                damage_full();
                return 1;
            }
            if ((in->u.key.key == RMGUI_INPUT_KEY_ENTER ||
                 in->u.key.key == RMGUI_INPUT_KEY_SPACE) && desk.focus_icon >= 0) {
                int id = desk.focus_icon - 1;
                if (id < 0)
                    reopen_closed();
                else
                    taskbar_action(id);
                damage_full();
                return 1;
            }
        }
    }
    if (in->kind == RMGUI_INPUT_KIND_KEY && effective_demo()) {
        int id = desk.focus_window;
        const rmgui_window_frame_window_t *w = window_of(id);
        if (in->u.key.key == RMGUI_INPUT_KEY_LEFT ||
            in->u.key.key == RMGUI_INPUT_KEY_RIGHT) {
            int direction = in->u.key.key == RMGUI_INPUT_KEY_RIGHT ? 1 : -1;
            for (i = 0; i < 3; ++i) {
                desk.focus_control = 1 + (desk.focus_control - 1 + direction + 3) % 3;
                if (SHOW(rmgui_window_frame_activate)(&desk.chrome, w,
                    (rmgui_window_frame_control_t)desk.focus_control).consumed)
                    break;
            }
            damage_full();
            return 1;
        }
        if (in->u.key.key == RMGUI_INPUT_KEY_ENTER ||
            in->u.key.key == RMGUI_INPUT_KEY_SPACE) {
            rmgui_input_result_t r = SHOW(rmgui_window_frame_activate)(&desk.chrome, w,
                (rmgui_window_frame_control_t)desk.focus_control);
            if (r.kind == RMGUI_INPUT_RESULT_ACTION)
                control_action(id, r.value);
            note_result("desktop-keyboard", r);
            damage_full();
            return r.consumed;
        }
    }
    consumed = desktop_route(in);
    return consumed;
}

typedef struct {
    rmgui_rect_t frame[MAX_WINDOWS], content[MAX_WINDOWS], controls[MAX_WINDOWS][3];
    rmgui_rect_t cursor, menu, cells[MAX_WINDOWS + 1];
    rmgui_rect_t task_cells[MAX_WINDOWS];
    int notifications;
    uint64_t content_key[MAX_WINDOWS];
    int active, z[MAX_WINDOWS], states[MAX_WINDOWS], hover_cell, pressed_cell;
    int readout_window, readout_maximized;
    rmgui_rect_t readout_restore;
    int chrome_window;
    rmgui_window_frame_t chrome;
    desktop_shell_hit_t hits[DESKTOP_SHELL_MAX_HITS];
    rmgui_style_states_t hit_states[DESKTOP_SHELL_MAX_HITS];
    size_t hit_count;
} desktop_damage_state_t;

static desktop_damage_state_t event_before, event_after;

static uint64_t client_content_key(int id)
{
    uint64_t key = period_shell() ?
        (showcase_chrome_active() == SHOWCASE_CHROME_TIGER ?
            desktop_tiger_client_key(id) : desktop_vista_client_key(id)) : 0;
    key = key * 1099511628211ull ^ (uint64_t)desk.view[id];
    key = key * 1099511628211ull ^ (uint64_t)desk.toolbar_visible[id];
    if (id == 1) key = key * 1099511628211ull ^ (uint64_t)taskbar_notification_count();
    return key;
}

static int same_rect(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static rmgui_rect_t desktop_join(rmgui_rect_t a, rmgui_rect_t b);

static rmgui_rect_t glass_damage(rmgui_rect_t rect, int reverse)
{
    if (!is_window_page() || showcase_chrome_active() != SHOWCASE_CHROME_VISTA)
        return rect;
    int support = 2 * ((g.scale_percent * 3 + 39) / 40);
    for (int n = 0; n < DESK_WINDOWS; ++n) {
        int id = desk.z[reverse ? DESK_WINDOWS - 1 - n : n];
        if (desk.state[id] != WIN_OPEN || window_slot[id] < 0) continue;
        rmgui_rect_t f = window_of(id)->frame;
        rmgui_rect_t hit = rmgui_rect_intersect(rect, f);
        if (hit.w <= 0 || hit.h <= 0) continue;
        hit = rmgui_rect_intersect((rmgui_rect_t){hit.x - support, hit.y - support,
            hit.w + 2 * support, hit.h + 2 * support}, f);
        rect = desktop_join(rect, hit);
    }
    return rmgui_rect_intersect(rect, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
}

rmgui_rect_t desktop_damage_clip(rmgui_rect_t rect)
{
    rect = glass_damage(rect, 0);
    if (period_shell() && showcase_chrome_active() == SHOWCASE_CHROME_VISTA)
        for (size_t i = 0; i < shell_layout.hit_count; ++i) {
            const desktop_shell_hit_t *hit = &shell_layout.hits[i];
            if (hit->kind != DESKTOP_HIT_START) continue;
            int halo = dpx(2);
            rmgui_rect_t glow = {hit->rect.x - halo, hit->rect.y - halo,
                hit->rect.w + 2 * halo, hit->rect.h + 2 * halo};
            rmgui_rect_t overlap = rmgui_rect_intersect(rect, glow);
            if (overlap.w > 0 && overlap.h > 0) rect = desktop_join(rect, glow);
        }
    return rect;
}

rmgui_rect_t desktop_damage_begin(rmgui_rect_t rect)
{
    rmgui_rect_t work = glass_damage(rect, 1);
    if (same_rect(work, rect)) return rect;
    size_t bytes = (size_t)work.w * (size_t)work.h * 4;
    if (bytes > damage_capacity) {
        size_t capacity = (bytes + 1024 * 1024 - 1) / (1024 * 1024) * (1024 * 1024);
        unsigned char *grown = realloc(damage_saved, capacity);
        if (grown == NULL) {
            note_diagnostic("desktop damage scratch allocation failed");
            return (rmgui_rect_t){0, 0, 0, 0};
        }
        damage_saved = grown; damage_capacity = capacity;
    }
    for (int y = 0; y < work.h; ++y)
        memcpy(damage_saved + (size_t)y * (size_t)work.w * 4,
            g.fb.pixels + ((size_t)(work.y + y) * (size_t)g.fb.width + (size_t)work.x) * 4,
            (size_t)work.w * 4);
    return work;
}

rmgui_rect_t desktop_damage_work(rmgui_rect_t rect)
{
    return glass_damage(rect, 1);
}

void desktop_damage_end(rmgui_rect_t rect, rmgui_rect_t work)
{
    if (same_rect(work, rect)) return;
    for (int y = 0; y < work.h; ++y) {
        int inside = work.y + y >= rect.y && work.y + y < rect.y + rect.h;
        int left = inside ? rect.x - work.x : work.w;
        int right = inside ? rect.x + rect.w - work.x : work.w;
        unsigned char *dst = g.fb.pixels +
            ((size_t)(work.y + y) * (size_t)g.fb.width + (size_t)work.x) * 4;
        const unsigned char *src = damage_saved + (size_t)y * (size_t)work.w * 4;
        memcpy(dst, src, (size_t)left * 4);
        memcpy(dst + (size_t)right * 4, src + (size_t)right * 4,
            (size_t)(work.w - right) * 4);
    }
}

static rmgui_rect_t desktop_join(rmgui_rect_t a, rmgui_rect_t b)
{
    int right, bottom;
    if (a.w <= 0 || a.h <= 0) return b;
    if (b.w <= 0 || b.h <= 0) return a;
    right = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    bottom = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    a.x = a.x < b.x ? a.x : b.x;
    a.y = a.y < b.y ? a.y : b.y;
    a.w = right - a.x; a.h = bottom - a.y;
    return a;
}

static rmgui_rect_t desktop_window_bounds(int id)
{
    const rmgui_window_frame_window_t *w = window_of(id);
    rmgui_style_resolved_t rs;
    rmgui_rect_t bounds;
    if (w == NULL || desk.state[id] != WIN_OPEN) return (rmgui_rect_t){0, 0, 0, 0};
    bounds = w->frame;
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, id == active_window() ?
        RMGUI_STYLE_STATE_FOCUSED : SHOW(RMGUI_STYLE_STATE_INACTIVE), &rs) == 0) {
        desktop_window_style(&rs);
        bounds = desktop_join(bounds, rmgui_window_frame_shadow_bounds(&rs, w));
    }
    return rmgui_rect_intersect(bounds, desk_rect);
}

static void desktop_damage_snapshot(desktop_damage_state_t *out)
{
    memset(out, 0, sizeof *out);
    out->active = active_window();
    out->cursor = rmgui_rect_intersect(catalog.cursor, catalog.desktop_fill);
    out->chrome_window = desk.chrome_window;
    out->chrome = desk.chrome;
    out->pressed_cell = desk.pressed_cell;
    out->hover_cell = desk.pointer_inside ? cell_at(desk.pointer_x, desk.pointer_y) : PRESSED_NONE;
    if (out->hover_cell == PRESSED_NONE && g.focus_exhibit == node_id(TAG_EXHIBIT, DESKTOP_CELL))
        out->hover_cell = desk.focus_icon == 0 ? PRESSED_START : desk.focus_icon - 1;
    out->cells[PRESSED_START] = catalog.start_orb;
    out->readout_window = desk.demo ? desk.focus_window : -1;
    if (out->readout_window >= 0 && out->readout_window < DESK_WINDOWS) {
        out->readout_maximized = desk.maximized[out->readout_window];
        out->readout_restore = desk.restore_frame[out->readout_window];
    }
    out->notifications = taskbar_notification_count();
    for (int id = 0; id < DESK_WINDOWS; ++id) {
        const rmgui_window_frame_window_t *w = window_of(id);
        out->z[id] = desk.z[id];
        out->states[id] = desk.state[id];
        out->content_key[id] = client_content_key(id);
        out->cells[id] = tray_icons[id < 4 ? id : 0];
        if (window_slot[id] >= 0)
            out->task_cells[id] = catalog.taskbar_cells[window_slot[id]];
        if (!w || desk.state[id] != WIN_OPEN) continue;
        out->frame[id] = desktop_window_bounds(id);
        out->content[id] = w->content;
        out->controls[id][0] = w->close_button;
        out->controls[id][1] = w->minimize_button;
        out->controls[id][2] = w->maximize_button;
    }
    if (!period_shell()) return;
    out->menu = shell_layout.menu;
    if (out->menu.w > 0 && out->menu.h > 0) {
        if (showcase_chrome_active() == SHOWCASE_CHROME_TIGER) {
            out->menu.w += dpx(2);
            out->menu.h += dpx(3);
        } else {
            out->menu.y -= dpx(14);
            out->menu.h += dpx(14);
        }
    }
    out->hit_count = shell_layout.hit_count;
    memcpy(out->hits, shell_layout.hits, out->hit_count * sizeof out->hits[0]);
    for (size_t i = 0; i < out->hit_count; ++i)
        out->hit_states[i] = showcase_chrome_active() == SHOWCASE_CHROME_TIGER ?
            desktop_tiger_hit_state(&shell_frame, &out->hits[i]) :
            desktop_vista_hit_state(&shell_frame, &out->hits[i]);
}

static unsigned caption_visual_state(const desktop_damage_state_t *state, int id, int control)
{
    const rmgui_window_frame_t *chrome = &state->chrome;
    unsigned visual;
    int hover = chrome->hover == RMGUI_WINDOW_FRAME_CONTROL_RESTORE ?
        RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE : chrome->hover;
    int pressed = chrome->pressed == RMGUI_WINDOW_FRAME_CONTROL_RESTORE ?
        RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE : chrome->pressed;
    if (state->chrome_window != id) return 0;
    visual = (hover == control) |
        ((hover == control && pressed == control && chrome->capture) << 1) |
        ((chrome->states & RMGUI_STYLE_STATE_DISABLED) << 2);
    if (effective_demo() == 2)
        visual |= (unsigned)chrome->group_hover << 8;
    if (effective_demo() != 0)
        visual |= (unsigned)chrome->capture << 9;
    return visual;
}

static void desktop_damage_changes(void)
{
    desktop_damage_state_t *a = &event_before, *b = &event_after;
    int order_changed = memcmp(a->z, b->z, sizeof a->z) != 0;
    if ((!desktop_is_taskbar() && order_changed) ||
        memcmp(a->states, b->states, sizeof a->states) != 0 ||
        a->readout_window != b->readout_window || a->readout_maximized != b->readout_maximized ||
        !same_rect(a->readout_restore, b->readout_restore)) {
        size_t index;
        if (rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, READOUT_CELL), &index) == 0) {
            const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&g.kernel, index);
            if (node != NULL) damage_rect(rmgui_rect_intersect(node->rect, node->clip));
        }
    }
    if (!same_rect(a->cursor, b->cursor)) {
        damage_rect(a->cursor);
        damage_rect(b->cursor);
    }
    if (!same_rect(a->menu, b->menu)) {
        damage_rect(a->menu);
        damage_rect(b->menu);
    }
    for (int id = 0; id < DESK_WINDOWS; ++id) {
        if (!same_rect(a->frame[id], b->frame[id]) || a->states[id] != b->states[id] ||
            ((a->active == id) != (b->active == id)) || order_changed) {
            damage_rect(a->frame[id]);
            damage_rect(b->frame[id]);
        }
        if (!period_shell() && (a->states[id] != b->states[id] ||
            ((a->active == id) != (b->active == id)) ||
            !same_rect(a->task_cells[id], b->task_cells[id]))) {
            damage_rect(a->task_cells[id]);
            damage_rect(b->task_cells[id]);
            damage_rect(a->cells[id]);
            damage_rect(b->cells[id]);
        }
        if (a->content_key[id] != b->content_key[id]) {
            desk.clients[id].valid = 0;
            damage_rect(a->content[id]);
            damage_rect(b->content[id]);
            if (period_shell() && showcase_chrome_active() == SHOWCASE_CHROME_VISTA &&
                (id == 1 || id == 4)) {
                damage_rect(a->menu);
                damage_rect(b->menu);
            }
        }
        for (int control = 0; control < 3; ++control) {
            unsigned old_state = caption_visual_state(a, id, control + 1);
            unsigned new_state = caption_visual_state(b, id, control + 1);
            if (old_state != new_state) {
                damage_rect(a->controls[id][control]);
                damage_rect(b->controls[id][control]);
            }
        }
    }
    if (a->notifications != b->notifications) {
        if (period_shell()) {
            damage_rect(shell_layout.taskbar);
            damage_rect(shell_layout.dock);
        } else damage_rect(tray_icons[1]);
    }
    if (!period_shell()) {
        if (a->hover_cell != b->hover_cell || a->pressed_cell != b->pressed_cell) {
            if (a->hover_cell >= 0) damage_rect(a->cells[a->hover_cell]);
            if (b->hover_cell >= 0) damage_rect(b->cells[b->hover_cell]);
        }
        return;
    }
    for (size_t i = 0; i < a->hit_count; ++i) {
        size_t j;
        for (j = 0; j < b->hit_count; ++j)
            if (a->hits[i].id == b->hits[j].id) break;
        if (j < b->hit_count && a->hit_states[i] == b->hit_states[j] &&
            same_rect(a->hits[i].rect, b->hits[j].rect)) continue;
        damage_rect(a->hits[i].rect);
        if (a->hits[i].window_id >= 0 &&
            (j == b->hit_count || a->hit_states[i] != b->hit_states[j]))
            desk.clients[a->hits[i].window_id].valid = 0;
        if (j < b->hit_count) {
            damage_rect(b->hits[j].rect);
            if (b->hits[j].window_id >= 0 && a->hit_states[i] != b->hit_states[j])
                desk.clients[b->hits[j].window_id].valid = 0;
        }
    }
    for (size_t i = 0; i < b->hit_count; ++i) {
        size_t j;
        for (j = 0; j < a->hit_count; ++j)
            if (b->hits[i].id == a->hits[j].id) break;
        if (j == a->hit_count) {
            damage_rect(b->hits[i].rect);
            if (b->hits[i].window_id >= 0)
                desk.clients[b->hits[i].window_id].valid = 0;
        }
    }
}

int desktop_event(size_t index, const rmgui_input_t *in)
{
    int consumed;
    if (!desktop_clip_safe(index))
        return desktop_event_impl(index, in);
    if (!arranged && !arrange()) return 0;
    if ((in->kind == RMGUI_INPUT_KIND_FOCUS_IN || in->kind == RMGUI_INPUT_KIND_FOCUS_OUT) &&
        effective_demo() != 0 && desk.focus_window >= 0 && desk.focus_window < DESK_WINDOWS)
        damage_rect(desktop_window_bounds(desk.focus_window));
    desktop_damage_snapshot(&event_before);
    consumed = desktop_event_impl(index, in);
    if (arrange()) {
        desktop_damage_snapshot(&event_after);
        desktop_damage_changes();
    }
    return consumed;
}

unsigned desktop_advance(uint16_t dt_ms)
{
    unsigned moving = 0;

    if (period_shell() && !arranged)
        return 0;
    if (period_shell()) {
        desktop_shell_animation_t animation;
        shell_snapshot();
        animation = showcase_chrome_active() == SHOWCASE_CHROME_TIGER ?
            desktop_tiger_advance(&shell_frame) : desktop_vista_advance(&shell_frame);
        if (animation.damage.w > 0 && animation.damage.h > 0)
            damage_rect(animation.damage);
        moving |= animation.active;
    }
    if (period_shell() && dt_ms != 0) {
        rmgui_rect_t rect;
        int hover = shell_taskbar_hover(&rect);
        if (hover == 0 || hover >= 2) damage_rect(rect);
    }
    if (!period_shell() && dt_ms != 0) {
        int hover = desktop_taskbar_hover();
        if (hover == 0) damage_rect(catalog.start_orb);
        else if (hover >= 2 && hover <= 4) damage_rect(tray_icons[hover - 1]);
    }
    return moving | (desktop_taskbar_hover() == 0);
}

/* ------------------------------------------------------------- hotspots */

/* The longest run of `handle`'s middle row no window in front of `id`
 * covers; empty when all of it is covered. */
static rmgui_rect_t visible_run(int id, rmgui_rect_t handle)
{
    rmgui_rect_t best = {handle.x, handle.y, 0, handle.h};
    int y = handle.y + handle.h / 2;
    int run = 0;
    int x;

    for (x = handle.x; x < handle.x + handle.w; ++x) {
        run = covered_at(id, x, y) ? 0 : run + 1;
        if (run > best.w) {
            best.x = x - run + 1;
            best.w = run;
        }
    }
    return best;
}

/* A control's hotspot, published only while its centre is uncovered. */
static int push_control(int id, const char *kind, const char *label,
                        rmgui_rect_t button)
{
    if (button.w <= 0 || button.h <= 0 ||
        covered_at(id, button.x + button.w / 2, button.y + button.h / 2))
        return 0;
    return push_hotspot(kind, label, g.page, button);
}

int desktop_hotspots(void)
{
    int id;

    if (!arrange())
        return 0;
    for (id = 0; !desktop_is_taskbar() && id < 3; ++id)
        if (push_hotspot(id == 0 ? "desk-legacy" : id == 1 ? "desk-experience" : "desk-lion",
                         DEMOS[id], g.page, demo_cells[id]) != 0)
            return -1;
    if (!desktop_is_taskbar() &&
        push_hotspot("desk-reopen", "reopen closed and minimized windows", g.page,
                     reopen_cell) != 0)
        return -1;
    if (period_shell()) {
        size_t i;
        for (i = 0; i < shell_layout.hit_count; ++i) {
            const desktop_shell_hit_t *hit = &shell_layout.hits[i];
            if (hit->disabled || (hit->window_id >= 0 &&
                covered_at(hit->window_id, hit->rect.x + hit->rect.w / 2,
                            hit->rect.y + hit->rect.h / 2)))
                continue;
            (void)snprintf(shell_hotspots[i], sizeof shell_hotspots[i],
                            "shell-hit-%d", hit->id);
            if (push_hotspot(shell_hotspots[i], shell_hotspots[i], g.page, hit->rect) != 0)
                return -1;
        }
    }
    for (id = 0; id < DESK_WINDOWS; ++id) {
        const rmgui_window_frame_window_t *w = window_of(id);
        rmgui_rect_t run;
        if (w == NULL)
            continue;
        if (desk.state[id] == WIN_OPEN) {
            run = visible_run(id, w->drag_handle);
            if ((run.w > 0 &&
                 push_hotspot(WINDOWS[id].hot_title, title_of(id), g.page,
                              run) != 0) ||
                push_control(id, WINDOWS[id].hot_close, "close",
                             w->close_button) != 0 ||
                push_control(id, WINDOWS[id].hot_minimize, "minimize",
                             w->minimize_button) != 0)
                return -1;
            if (desktop_is_taskbar() && !period_shell() && id == 1 &&
                push_control(id, "desk-notifications", "dismiss notification",
                             notification_target(w)) != 0)
                return -1;
            if ((w->flags & RMGUI_WINDOW_FRAME_RESIZABLE) && !w->maximized) {
                rmgui_rect_t edge = {w->frame.x + w->frame.w - 1,
                    w->frame.y + w->frame.h - 1, 1, 1};
                (void)snprintf(resize_hotspots[id], sizeof resize_hotspots[id],
                    "desk-resize-%s", WINDOWS[id].name);
                if (push_control(id, resize_hotspots[id], "resize", edge) != 0) return -1;
            }
        }
        if (desk.state[id] == WIN_OPEN && w->maximize_button.w > 0) {
            char *hot = maximize_hotspots[id];
            (void)snprintf(hot, sizeof maximize_hotspots[id], "desk-%s-%s",
                           w->maximized ? "restore" : "maximize", WINDOWS[id].name);
            if (push_control(id, hot, w->maximized ? "restore" : "maximize",
                             w->maximize_button) != 0)
                return -1;
        }
        if (!period_shell() && catalog.taskbar_cells[window_slot[id]].w > 0 &&
            push_hotspot(WINDOWS[id].hot_task, WINDOWS[id].task, g.page,
                         catalog.taskbar_cells[window_slot[id]]) != 0)
            return -1;
    }
    if (desktop_is_taskbar() && !period_shell()) {
        static const char *const icons[4] = {
            "taskbar-volume", "taskbar-bell", "taskbar-bug", "taskbar-gear"};
        for (id = 0; id < 4; ++id) {
            if (push_hotspot(icons[id], TASK_WINDOWS[id].task, g.page,
                             tray_icons[id]) != 0)
                return -1;
        }
    }
    if (period_shell() || !desktop_is_taskbar())
        return 0;
    if (push_hotspot("taskbar-start", "globe: reopen closed windows", g.page,
                     catalog.start_orb) != 0)
        return -1;
    return push_hotspot("desk-start", "globe: reopen closed windows", g.page,
                        catalog.start_orb);
}

/* ------------------------------------------------------------- receipts */

int rmgui_showcase_desktop_count(void)
{
    if (!g.ready || !is_window_page() || !arranged)
        return 0;
    return 1 + DESK_WINDOWS + (period_shell() ? 1 + DESK_WINDOWS + (int)shell_layout.hit_count : 0);
}

/* The receipt line being written; static, as it is larger than the stack
 * guard allows beside a caller's frame. */
static shown_line_t receipt;

static void put_rect(const char *key, rmgui_rect_t r)
{
    shown_line_printf(&receipt, " %s=%d,%d,%d,%d", key, r.x, r.y, r.w, r.h);
}

/* The desktop line: the area, taskbar and start globe, the paint order of
 * the open windows, the active one and the held drag. */
static void desktop_summary(void)
{
    int active = active_window();
    int k, first = 1;

    shown_line_printf(&receipt, "desktop=%d,%d,%d,%d", desk_rect.x,
                      desk_rect.y, desk_rect.w, desk_rect.h);
    put_rect("area", area);
    if (shell_fallback)
        shown_line_printf(&receipt, " shell=legacy-fallback");
    put_rect("taskbar", period_shell() ? shell_layout.taskbar : catalog.taskbar);
    put_rect("start", period_shell() ? (rmgui_rect_t){0,0,0,0} : catalog.start_orb);
    if (desktop_is_taskbar() && !period_shell()) {
        put_rect("tray", catalog.tray);
        put_rect("clock", catalog.clock_cell);
    }
    shown_line_printf(&receipt, " z=");
    for (k = 0; k < DESK_WINDOWS; ++k) {
        if (desk.state[desk.z[k]] != WIN_OPEN)
            continue;
        shown_line_printf(&receipt, "%s%s", first ? "" : ",",
                          WINDOWS[desk.z[k]].name);
        first = 0;
    }
    shown_line_printf(&receipt, "%s active=%s drag=", first ? "-" : "",
                      active >= 0 ? WINDOWS[active].name : "-");
    if (desk.drag_window < 0)
        shown_line_printf(&receipt, "-");
    else
        shown_line_printf(&receipt, "%s:%s", WINDOWS[desk.drag_window].name,
                          name_tail(name_of(WINDOW_FRAME_PART_NAMES,
                                            NAMES_COUNT(WINDOW_FRAME_PART_NAMES),
                                            (int)desk.drag.part),
                                    PART_PREFIX));
    shown_line_printf(&receipt, " demo=%s focus=%s:%d", DEMOS[desk.demo],
                      WINDOWS[desk.focus_window].name, desk.focus_control);
}

/* One window's state and arranged rects; closed windows and removed controls
 * have empty rects. */
static void window_line(int id)
{
    static const rmgui_window_frame_window_t none;
    const rmgui_window_frame_window_t *w = window_of(id);
    rmgui_rect_t task = {0, 0, 0, 0};
    rmgui_style_resolved_t rs;

    if (w == NULL)
        w = &none;
    else if (!period_shell())
        task = catalog.taskbar_cells[window_slot[id]];
    if (period_shell()) {
        size_t i;
        for (i = 0; i < shell_layout.hit_count; ++i) {
            const desktop_shell_hit_t *hit = &shell_layout.hits[i];
            if (hit->window_id == id &&
                (hit->kind == DESKTOP_HIT_DOCK || hit->kind == DESKTOP_HIT_TASK)) {
                task = hit->rect;
                break;
            }
        }
    }
    shown_line_printf(&receipt, "window=%s state=%s", WINDOWS[id].name,
                      STATE_NAMES[desk.state[id]]);
    put_rect("frame", w->frame);
    put_rect("title", w->drag_handle);
    put_rect("label", w->title_label);
    put_rect("close", w->close_button);
    put_rect("minimize", w->minimize_button);
    put_rect("task", task);
    if (desktop_is_taskbar() && !period_shell())
        put_rect("tray", tray_icons[id]);
    put_rect("maximize", w->maximize_button);
    put_rect("restore", desk.restore_frame[id]);
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) == 0) {
        desktop_window_style(&rs);
        put_rect("shadow_bounds", w == &none ? (rmgui_rect_t){0,0,0,0} :
            SHOW(rmgui_window_frame_shadow_bounds)(&rs, w));
    }
    shown_line_printf(&receipt, " maximized=%u inactive=%d flags=%u client_renders=%llu client_recreates=%llu",
        desk.maximized[id], id != active_window(), (unsigned)w->flags,
        (unsigned long long)desk.clients[id].renders,
        (unsigned long long)desk.clients[id].recreates);
}

static void shell_receipt_line(int index)
{
    if (index == 0) {
        desktop_shell_receipt_t state;
        if (showcase_chrome_active() == SHOWCASE_CHROME_TIGER)
            desktop_tiger_receipt(&shell_frame, &shell_layout, &state);
        else
            desktop_vista_receipt(&shell_frame, &shell_layout, &state);
        shown_line_printf(&receipt, "shell=%s menu_open=%d focused_hit=%d captured_hit=%d",
            showcase_chrome_active() == SHOWCASE_CHROME_TIGER ? "tiger" : "vista",
            state.menu_open, state.focused_hit, state.captured_hit);
        put_rect("menu_bar", state.menu_bar);
        put_rect("dock", state.dock);
        put_rect("taskbar", state.taskbar);
        put_rect("menu", state.menu);
        put_rect("menu_content", state.menu_content);
        put_rect("menu_navigation", state.menu_navigation);
        shown_line_printf(&receipt, " dock_progress_q16=%lu menu_progress_q16=%lu art_generation=%llu skin_generation=%llu animating=%u",
            (unsigned long)state.dock_progress_q16, (unsigned long)state.menu_progress_q16,
            (unsigned long long)state.art_generation, (unsigned long long)state.skin_generation,
            state.animating);
    } else if (index <= DESK_WINDOWS) {
        int id = index - 1;
        shown_line_printf(&receipt, "shell_window=%d view=%d toolbar_visible=%u", id,
                          (int)desk.view[id], (unsigned)desk.toolbar_visible[id]);
        put_rect("toolbar", shell_layout.toolbar[id]);
        put_rect("status", shell_layout.status[id]);
        put_rect("client", shell_layout.client[id]);
        put_rect("collapse", shell_layout.collapse[id]);
    } else {
        const desktop_shell_hit_t *hit = &shell_layout.hits[index - 1 - DESK_WINDOWS];
        shown_line_printf(&receipt, "shell_hit=%d window_id=%d item=%d kind=%d disabled=%u",
            hit->id, hit->window_id, hit->item, (int)hit->kind, (unsigned)hit->disabled);
        put_rect("rect", hit->rect);
    }
}

const char *rmgui_showcase_desktop_line(int index)
{
    memset(&receipt, 0, sizeof receipt);
    if (index < 0 || index >= rmgui_showcase_desktop_count())
        return receipt.text;
    if (index == 0)
        desktop_summary();
    else if (index <= DESK_WINDOWS)
        window_line(index - 1);
    else
        shell_receipt_line(index - 1 - DESK_WINDOWS);
    return receipt.text;
}

/* ------------------------------------------------------------- painting */

static rmgui_color_t opaque(rmgui_color_t color)
{
    color.a = 255;
    return color;
}

static rmgui_color_t palette(const uint8_t rgba[4])
{
    rmgui_color_t color = {rgba[0], rgba[1], rgba[2], rgba[3]};
    return color;
}

static void fill(rmgui_target_t *target, int prepare, rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t color)
{
    rmgui_rect_t part = rmgui_rect_intersect(r, clip);
    if (part.w > 0 && part.h > 0)
        showcase_rmgui_draw_fill_rect(target, prepare, part, color);
}

/* A one-pixel bevel: `tl` on the top and left edges, `br` on the others. */
static void bevel(rmgui_target_t *target, int prepare, rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t tl,
                  rmgui_color_t br)
{
    rmgui_rect_t top = {r.x, r.y, r.w, 1};
    rmgui_rect_t left = {r.x, r.y, 1, r.h};
    rmgui_rect_t bottom = {r.x, r.y + r.h - 1, r.w, 1};
    rmgui_rect_t right = {r.x + r.w - 1, r.y, 1, r.h};
    if (r.w <= 0 || r.h <= 0)
        return;
    fill(target, prepare, top, clip, tl);
    fill(target, prepare, left, clip, tl);
    fill(target, prepare, bottom, clip, br);
    fill(target, prepare, right, clip, br);
}

/* A damage clip cuts the paint, not the geometry of the card's corners. */
static void rounded(rmgui_target_t *target, int prepare, rmgui_rect_t r, int radius, rmgui_rect_t clip,
                    rmgui_color_t color)
{
    if (prepare) return;
    if (rect_inside(r, clip)) {
        showcase_rmgui_draw_fill_rounded(target, 0, r, radius, color);
    } else if (target->kind == RMGUI_TARGET_CPU) {
        rmgui__target_rounded_clip(target->destination.cpu, clip, r, radius, color, target->antialias);
    } else {
        rmgui_draw_stream_t *stream = target->destination.record;
        size_t first = stream->command_count;
        showcase_rmgui_draw_fill_rounded(target, 0, r, radius, color);
        if (stream->command_count > first)
            stream->commands[first].clip = rmgui_rect_intersect(stream->commands[first].clip,
                show_scope_clip(target, clip));
    }
}

static void label(rmgui_target_t *target, int prepare, rmgui_rect_t r, rmgui_rect_t clip, const char *text,
                  int font_px, rmgui_color_t color)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, r, clip, r.x, r.y, text, strlen(text),
                     font_px, color);
}

/* The taskbar's gradient, its stops anchored to the band's own top row; the
 * active window's cell is the selected one. */
static void paint_taskbar(rmgui_target_t *target, int prepare, const rmgui_style_resolved_t *window,
                          const rmgui_desktop_style_resolved_t *desktop,
                          rmgui_rect_t clip)
{
    rmgui_rect_t bar = catalog.taskbar;
    rmgui_rect_t band = rmgui_rect_intersect(bar, clip);
    int skip = band.y - bar.y;
    int active = active_window();
    rmgui_draw_vgrad_stop_t stops[4];
    size_t i;

    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_WINDOW,
                             RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_TITLE,
                             RMGUI_STYLE_STATE_NORMAL, bar, clip) != 1 &&
        band.w > 0 && band.h > 0) {
        stops[0] = (rmgui_draw_vgrad_stop_t){0 - skip, desktop->taskbar_highlight};
        stops[1] = (rmgui_draw_vgrad_stop_t){1 - skip, desktop->taskbar_top};
        stops[2] = (rmgui_draw_vgrad_stop_t){bar.h / 2 - skip,
                                              desktop->taskbar_middle};
        stops[3] = (rmgui_draw_vgrad_stop_t){bar.h - 1 - skip,
                                              desktop->taskbar_bottom};
        showcase_rmgui_draw_vgrad(target, prepare, band, stops, 4);
    }
    for (i = 0; i < catalog.taskbar_count; ++i) {
        rmgui_rect_t cell = catalog.taskbar_cells[i];
        const char *text = WINDOWS[slot_window[i]].task;
        rmgui_rect_t shadow;
        if (cell.w <= 0)
            continue;
        if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_BUTTON, RMGUI_SKIN_TARGET_BUTTON,
                                 RMGUI_SKIN_PART_FACE,
                                 slot_window[i] == active ? RMGUI_STYLE_STATE_SELECTED : RMGUI_STYLE_STATE_NORMAL,
                                 cell, clip) != 1) {
            fill(target, prepare, cell, clip, opaque(slot_window[i] == active
                                        ? desktop->taskbar_button_selected
                                        : desktop->taskbar_button));
            bevel(target, prepare, cell, clip, opaque(window->bevel_light),
                  opaque(window->bevel_dark));
        }
        shadow = rmgui_rect_intersect(catalog.taskbar_labels[i], cell);
        ++shadow.x;
        ++shadow.y;
        label(target, prepare, shadow, rmgui_rect_intersect(clip, cell), text, window->font_px,
              desktop->taskbar_text_shadow);
        label(target, prepare, rmgui_rect_intersect(catalog.taskbar_labels[i], cell), clip, text,
              window->font_px,
              desk.state[slot_window[i]] == WIN_MINIMIZED ? window->text_disabled
                                                          : window->text);
    }
    for (i = 0; i < 4; ++i)
        taskbar_icon_paint(target, prepare, (int)i + 1, tray_icons[i], clip,
            desk.state[i] == WIN_MINIMIZED, (int)i == active,
            desktop_taskbar_hover() == (int)i + 1, window, desktop);
    if (catalog.clock_cell.w > 0) {
        if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_TEXT_FIELD,
                                 RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                                 catalog.clock_cell, clip) != 1)
            bevel(target, prepare, catalog.clock_cell, clip, opaque(window->bevel_dark),
                  opaque(window->bevel_light));
        label(target, prepare, catalog.clock_label, clip, CLOCK, window->font_px, window->text);
    }
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             catalog.clock_separator, clip) != 1)
        fill(target, prepare, catalog.clock_separator, clip, opaque(window->bevel_dark));
}

static int resolve_window_style(int id, rmgui_style_resolved_t *rs)
{
    int demo = effective_demo();
    if (resolve(RMGUI_STYLE_CLASS_WINDOW,
        id == active_window() && (g.skin == 0 || !settings_is_open()) ? RMGUI_STYLE_STATE_FOCUSED :
        ((g.skin != 0 || desk.demo) ? SHOW(RMGUI_STYLE_STATE_INACTIVE) : RMGUI_STYLE_STATE_NORMAL),
        rs) != 0) return -1;
    desktop_window_style(rs);
    if (demo) rs->states &= (rmgui_style_states_t)~RMGUI_STYLE_STATE_FOCUSED;
    if (demo && desk.focus_window == id &&
        g.focus_exhibit == node_id(TAG_EXHIBIT, DESKTOP_CELL))
        rs->states |= RMGUI_STYLE_STATE_FOCUSED;
    return 0;
}

/* Each recursive clip excludes one of these three opaque rectangles. */
static rmgui_rect_t opaque_window_rect(const rmgui_style_resolved_t *rs,
                                      const rmgui_window_frame_window_t *window,
                                      rmgui_rect_t clip)
{
    if (window->card_radius != 0) return (rmgui_rect_t){0, 0, 0, 0};
    if (showcase_chrome_active() == SHOWCASE_CHROME_VISTA)
        return rmgui_rect_intersect(window->content, clip);
    rmgui_rect_t center = {0, 0, 0, 0}, title = {0, 0, 0, 0};
    if (rmgui_skin_is_opaque(rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_FACE, rs->states))
        center = rmgui_rect_intersect(window->frame, clip);
    if (rmgui_skin_is_opaque(rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_TITLE, rs->states))
        title = rmgui_rect_intersect(window->title, clip);
    rmgui_rect_t content = {0, 0, 0, 0};
    if (rmgui_skin_is_opaque(rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_BODY, rs->states))
        content = rmgui_rect_intersect(window->content, clip);
    if ((int64_t)title.w * title.h > (int64_t)center.w * center.h) center = title;
    return (int64_t)center.w * center.h > (int64_t)content.w * content.h ? center : content;
}

static void paint_window_shadow(rmgui_target_t *target, int prepare,
                                  const rmgui_style_resolved_t *rs,
                                  const rmgui_window_frame_window_t *window,
                                  rmgui_rect_t clip)
{
    if (prepare || target->kind != RMGUI_TARGET_CPU) {
        showcase_rmgui_window_frame_paint_shadow(target, prepare, rs, window, clip);
        return;
    }
    rmgui_rect_t covered = opaque_window_rect(rs, window, clip);
    if (covered.w <= 0 || covered.h <= 0) {
        showcase_rmgui_window_frame_paint_shadow(target, prepare, rs, window, clip);
        return;
    }
    rmgui_rect_t strips[4];
    strips[0] = (rmgui_rect_t){clip.x, clip.y, clip.w, covered.y - clip.y};
    strips[1] = (rmgui_rect_t){clip.x, covered.y + covered.h, clip.w,
        clip.y + clip.h - covered.y - covered.h};
    strips[2] = (rmgui_rect_t){clip.x, covered.y, covered.x - clip.x, covered.h};
    strips[3] = (rmgui_rect_t){covered.x + covered.w, covered.y,
        clip.x + clip.w - covered.x - covered.w, covered.h};
    for (int part = 0; part < 4; ++part)
        if (strips[part].w > 0 && strips[part].h > 0)
            paint_window_shadow(target, prepare, rs, window, strips[part]);
}

/*
 * Window `id`, with active/inactive chrome and caption keyboard focus kept
 * distinct, and the captions naming its declared kind and controls. Record
 * the kind only when its caption is whole: inside the window's content, the
 * desktop and the node's clip, and under no window in front of it.
 */
static void paint_window_uncached(rmgui_target_t *target, int prepare, int id, rmgui_rect_t clip,
                                  int frame_only)
{
    const rmgui_window_frame_window_t *w = window_of(id);
    rmgui_window_frame_kind_t kind = WINDOWS[id].kind;
    const int period = period_shell();
    const int tiger = period && showcase_chrome_active() == SHOWCASE_CHROME_TIGER;
    rmgui_style_resolved_t rs;
    if (resolve_window_style(id, &rs) != 0) return;
    ((void)SHOW(rmgui_window_frame_paint_shadow), paint_window_shadow)(target, prepare, &rs, w, clip);
    (void)SHOW(rmgui_window_frame_shadow_bounds)(&rs, w);
    if (kind == RMGUI_WINDOW_FRAME_KIND_CARD) {
        if (showcase_rmgui_skin_paint(target, prepare, &rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_CARD,
                            rs.states, w->frame, clip, rs.skin_origin_x, rs.skin_origin_y) != 1)
            rounded(target, prepare, w->frame, w->card_radius, clip, opaque(rs.title_button));
        if (showcase_rmgui_skin_paint(target, prepare, &rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_CLOSE,
                             rs.states, w->close_face, clip,
                             rs.skin_origin_x, rs.skin_origin_y) != 1)
            fill(target, prepare, w->close_face, clip, opaque(rs.bevel_dark));
    } else {
        if (g.skin == 0 &&
            showcase_rmgui_skin_paint(target, prepare, &rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_BODY,
                            rs.states, w->frame, clip, rs.skin_origin_x, rs.skin_origin_y) != 1)
            fill(target, prepare, w->frame, clip, backdrop(&g.style));
        ((void)SHOW(rmgui_window_frame_paint), showcase_rmgui_window_frame_paint)(target, prepare, &g.font, &rs, w, clip,
            period ? shell_frame.windows[id].title : WINDOWS[id].title,
                                      desk.chrome_window == id ? &desk.chrome : NULL);
        if (!frame_only && g.skin != 0 &&
            showcase_rmgui_skin_paint(target, prepare, &rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_BODY,
                            rs.states, w->content, clip, rs.skin_origin_x, rs.skin_origin_y) != 1)
            fill(target, prepare, w->content, clip, backdrop(&g.style));
    }
    if (tiger)
        desktop_tiger_paint_window_frame(target, prepare, &shell_frame, &shell_layout, id, clip);
    if (frame_only) return;
    if (period) {
        if (tiger)
            desktop_tiger_paint_window(target, prepare, &shell_frame, &shell_layout, id, clip);
        else
            desktop_vista_paint_window(target, prepare, &shell_frame, &shell_layout, id, clip);
        return;
    }
    const char *caption = caption_of(kind), *controls = controls_of(id);
    int font_px = body_px(), line_h = rmgui_font_line_height(font_px);
    int y = kind == RMGUI_WINDOW_FRAME_KIND_CARD ?
        w->content.y + (w->content.h - 2 * line_h) / 2 : w->content.y + dpx(CAPTION_PAD);
    rmgui_rect_t text = {w->content.x + dpx(CAPTION_PAD), y,
        text_w(caption, font_px), line_h};
    rmgui_rect_t second = {text.x, text.y + line_h, text_w(controls, font_px), line_h};
    label(target, prepare, rmgui_rect_intersect(text, w->content), clip, caption, font_px,
          g.style.colors.text);
    label(target, prepare, rmgui_rect_intersect(second, w->content), clip, controls, font_px,
          g.style.colors.text_muted);
    if (desktop_is_taskbar() && id == 1) {
        char notifications[48];
        (void)snprintf(notifications, sizeof notifications, "%d notifications - click to dismiss",
                       taskbar_notification_count());
        text.y += 2 * line_h;
        text.w = text_w(notifications, font_px);
        label(target, prepare, rmgui_rect_intersect(text, w->content), clip, notifications,
              font_px, rs.text);
    }
    if (rect_inside(text, w->content) && rect_inside(text, catalog.desktop_fill) &&
        rect_inside(text, clip) && !covered(id, text))
        (void)named(WINDOW_FRAME_KIND_NAMES, NAMES_COUNT(WINDOW_FRAME_KIND_NAMES),
                    (int)kind);
}

void desktop_clients_uncached(int enabled)
{
    clients_uncached = enabled != 0;
}

void desktop_clients_invalidate(void)
{
    for (size_t state = 0; state < sizeof desks / sizeof desks[0]; ++state)
        for (int id = 0; id < MAX_WINDOWS; ++id)
            desks[state].clients[id].valid = 0;
}

static void client_rows(rmgui_fb_t *surface, rmgui_rect_t rect, int save)
{
    for (int y = 0; y < rect.h; ++y) {
        uint8_t *sheet = g.fb.pixels +
            ((size_t)(rect.y + y) * (size_t)g.fb.width + (size_t)rect.x) * 4u;
        uint8_t *row = surface->pixels + (size_t)y * (size_t)surface->width * 4u;
        if (save) {
            memcpy(row, sheet, (size_t)rect.w * 4u);
            if (save == 2) memset(sheet, 0, (size_t)rect.w * 4u);
        } else memcpy(sheet, row, (size_t)rect.w * 4u);
    }
}

void desktop_paint_window(rmgui_target_t *target, int prepare, int id, rmgui_rect_t clip)
{
    const rmgui_window_frame_window_t *w = window_of(id);
    rmgui_rect_t affected = rmgui_rect_intersect(desktop_window_bounds(id), clip);
    if (affected.w <= 0 || affected.h <= 0) return;
    if (prepare || target->kind != RMGUI_TARGET_CPU || clients_uncached ||
        WINDOWS[id].kind == RMGUI_WINDOW_FRAME_KIND_CARD) {
        paint_window_uncached(target, prepare, id, clip, 0);
        return;
    }
    desktop_client_t *client = &desk.clients[id];
    rmgui_rect_t content = w->content;
    rmgui_rect_t visible = rmgui_rect_intersect(content, clip);
    rmgui_rect_t strips[4];
    int active = id == active_window() && !settings_is_open();
    if (!rect_inside(content, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height}) ||
        content.w <= 0 || content.h <= 0) {
        paint_window_uncached(target, prepare, id, clip, 0);
        return;
    }
    if (client->width != content.w || client->height != content.h) {
        client->width = content.w;
        client->height = content.h;
        client->valid = 0;
    }
    if (client->layer.surface.width < content.w || client->layer.surface.height < content.h) {
        rmgui_layer_t replacement = {0};
        int quantum = dpx(128);
        int width = (content.w + quantum - 1) / quantum * quantum;
        int height = (content.h + quantum - 1) / quantum * quantum;
        if (width < client->layer.surface.width) width = client->layer.surface.width;
        if (height < client->layer.surface.height) height = client->layer.surface.height;
        if (rmgui_layer_alloc(&replacement, width, height, 0) != 0) {
            note_diagnostic("desktop client surface allocation failed");
            paint_window_uncached(target, prepare, id, clip, 0);
            return;
        }
        rmgui_layer_free(&client->layer);
        client->layer = replacement;
        ++client->recreates;
    }
    if (!client->valid || client->generation != g.style_generation ||
        client->skin != g.skin || client->scale != g.scale_percent ||
        client->font_generation != g.font_generation ||
        client->content_key != client_content_key(id) || client->active != active) {
        rmgui_target_t staging = rmgui_target_cpu(&g.fb);
        rmgui_style_resolved_t rs;
        client_rows(&client->layer.mask, content, 2);
        taskbar_client_icon_capture(&client->icon, content);
        paint_window_uncached(&staging, 0, id, content, 0);
        taskbar_client_icon_capture(NULL, (rmgui_rect_t){0, 0, 0, 0});
        client_rows(&client->layer.surface, content, 1);
        client_rows(&client->layer.mask, content, 0);
        client->generation = g.style_generation;
        client->skin = g.skin;
        client->scale = g.scale_percent;
        client->active = active;
        client->opaque = 1;
        if (g.skin == 0 || resolve_window_style(id, &rs) != 0 ||
            !rmgui_skin_is_opaque(&rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_BODY, rs.states)) {
            for (int y = 0; y < content.h && client->opaque; ++y)
                for (int x = 0; x < content.w; ++x)
                    if (client->layer.surface.pixels[
                        ((size_t)y * (size_t)client->layer.surface.width + (size_t)x) * 4u + 3u] != 255) {
                        client->opaque = 0;
                        break;
                    }
        }
        client->font_generation = g.font_generation;
        client->content_key = client_content_key(id);
        client->valid = 1;
        ++client->renders;
    }
    strips[0] = (rmgui_rect_t){clip.x, clip.y, clip.w, content.y - clip.y};
    strips[1] = (rmgui_rect_t){clip.x, content.y + content.h, clip.w,
        clip.y + clip.h - content.y - content.h};
    strips[2] = (rmgui_rect_t){clip.x, visible.y, content.x - clip.x, visible.h};
    strips[3] = (rmgui_rect_t){content.x + content.w, visible.y,
        clip.x + clip.w - content.x - content.w, visible.h};
    if (showcase_chrome_active() == SHOWCASE_CHROME_VISTA)
        paint_window_uncached(target, 0, id, clip, 1);
    else for (int i = 0; i < 4; ++i) {
        rmgui_rect_t outside = rmgui_rect_intersect(strips[i], clip);
        if (outside.w > 0 && outside.h > 0)
            paint_window_uncached(target, 0, id, outside, 1);
    }
    if (visible.w <= 0 || visible.h <= 0) return;
    if (client->opaque) {
        rmgui_fb_t *destination = target->destination.cpu;
        visible = rmgui_rect_intersect(visible,
            (rmgui_rect_t){0, 0, destination->width, destination->height});
        for (int y = visible.y; y < visible.y + visible.h; ++y)
            memcpy(destination->pixels +
                ((size_t)y * (size_t)destination->width + (size_t)visible.x) * 4u,
                client->layer.surface.pixels +
                ((size_t)(y - content.y) * (size_t)client->layer.surface.width +
                 (size_t)(visible.x - content.x)) * 4u,
                (size_t)visible.w * 4u);
    } else
        showcase_rmgui_fb_blit_filtered(target, 0, &client->layer.surface,
            (rmgui_rect_t){0, 0, content.w, content.h}, content, visible);
    taskbar_client_icon_paint(target, &client->icon, content, visible);
}

/* The arrow sprite shades its lower half with palette index 2. */
static void paint_cursor(rmgui_target_t *target, int prepare, const rmgui_desktop_style_resolved_t *desktop,
                         rmgui_rect_t clip)
{
    rmgui_rect_t c = catalog.cursor;
    int row;
    if (rmgui_rect_intersect(c, clip).w <= 0 || rmgui_rect_intersect(c, clip).h <= 0)
        return;
    rmgui_color_t border = palette(desktop->cursor_palette[1]);
    int opaque_border = border.a == 255;
    for (row = 0; row < c.h; ++row) {
        int run = 1 + row * (c.w - 1) / (c.h - 1 > 0 ? c.h - 1 : 1);
        int shade = row > c.h / 2 ? 2 : 3;
        rmgui_rect_t span = {c.x, c.y + row, run, 1};
        /* An opaque edge replaces the fill. Emit disjoint spans instead of
         * drawing over the ends, including the one-pixel tip. */
        int all_border = opaque_border && (run <= 2 || row == c.h - 1);
        if (opaque_border && !all_border) { ++span.x; span.w -= 2; }
        rmgui_color_t interior = all_border ? border : palette(desktop->cursor_palette[row == c.h - 1 ? 1 : shade]);
        rmgui_rect_t line = rmgui_rect_intersect(span, clip);
        if (line.w > 0 && line.h > 0)
            showcase_rmgui_draw_hline(target, prepare, line.x, line.y, line.w, interior);
        if (all_border) continue;
        if (rect_contains(clip, c.x, c.y + row))
            showcase_rmgui_draw_pixel(target, prepare, c.x, c.y + row, border);
        if (rect_contains(clip, c.x + run - 1, c.y + row))
            showcase_rmgui_draw_pixel(target, prepare, c.x + run - 1, c.y + row, border);
    }
}

/* Window titles of one state, front to back, comma separated. */
static void list_windows(char *out, size_t cap, win_state_t state)
{
    size_t used = 0;
    int k;

    out[0] = '\0';
    for (k = DESK_WINDOWS - 1; k >= 0; --k) {
        int n;
        if (desk.state[desk.z[k]] != state)
            continue;
        n = snprintf(out + used, cap - used, "%s%s", used ? ", " : "",
                     period_shell() ? title_of(desk.z[k]) : WINDOWS[desk.z[k]].task);
        if (n < 0 || (size_t)n >= cap - used)
            return;
        used += (size_t)n;
    }
    if (used == 0)
        (void)snprintf(out, cap, "none");
}

static void paint_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char line[RMGUI_SHOWCASE_LABEL_CAP];
    char open[RMGUI_SHOWCASE_LABEL_CAP / 2];
    char hidden[RMGUI_SHOWCASE_LABEL_CAP / 4];
    char closed[RMGUI_SHOWCASE_LABEL_CAP / 4];
    int line_h = rmgui_font_line_height(body_px());
    size_t tray_shown = 0;
    size_t cells_shown = 0;
    size_t i;
    int n;

    for (i = 0; arranged && i < catalog.tray_count; ++i)
        tray_shown += catalog.tray_cells[i].w > 0;
    for (i = 0; arranged && i < catalog.taskbar_count; ++i)
        cells_shown += catalog.taskbar_cells[i].w > 0;
    for (n = 0; n < READOUT_LINES; ++n) {
        int row = n;
        if (desktop_is_taskbar()) {
            if (n == 3)
                continue;
            if (n > 3)
                --row;
        }
        if (n == 1) {
            int j;
            if (!desktop_is_taskbar()) {
                for (j = 0; j < 3; ++j)
                    label(target, prepare, demo_cells[j], node->clip, DEMOS[j], body_px(),
                          j == desk.demo ? g.style.colors.accent : g.style.colors.text_muted);
                label(target, prepare, reopen_cell, node->clip, "REOPEN", body_px(),
                      g.style.colors.text);
            } else {
                rmgui_rect_t row_rect = node->rect;
                const char *name = rmgui_showcase_skin_name(g.skin);
                row_rect.y += line_h;
                row_rect.h = line_h;
                label(target, prepare, row_rect, node->clip, name ? name : "none",
                      body_px(), g.style.colors.text_muted);
            }
            continue;
        }
        switch (n) {
        case 0:
            if (arranged && desktop_is_taskbar())
                (void)snprintf(line, sizeof line,
                    "catalog: %zu windows, %zu taskbar cells, %zu/%zu tray",
                    catalog.window_count, cells_shown, tray_shown, catalog.tray_count);
            else if (arranged)
                (void)snprintf(line, sizeof line, "catalog: %zu windows, no taskbar band",
                               catalog.window_count);
            else
                (void)snprintf(line, sizeof line, "catalog: the declaration was refused");
            break;
        case 2:
            (void)snprintf(line, sizeof line,
                desktop_is_taskbar() ?
                    "metrics: title %d, border %d; Volume measure %dx%d" :
                    "metrics: title %d, border %d; Notes measure %dx%d",
                decl.metrics.title_height, decl.metrics.border_width, measured.w, measured.h);
            if (desk.demo) {
                const rmgui_rect_t r = desk.restore_frame[desk.focus_window];
                (void)snprintf(line, sizeof line,
                    "%s %s; restore %d,%d %dx%d; arrows focus, Enter/Space act",
                    WINDOWS[desk.focus_window].title,
                    desk.maximized[desk.focus_window] ? "maximized" : "normal",
                    r.x, r.y, r.w, r.h);
            }
            break;
        case 3:
            list_windows(open, sizeof open, WIN_OPEN);
            (void)snprintf(line, sizeof line, "front to back: %s", open);
            break;
        default:
            list_windows(hidden, sizeof hidden, WIN_MINIMIZED);
            list_windows(closed, sizeof closed, WIN_CLOSED);
            (void)snprintf(line, sizeof line,
                desktop_is_taskbar() ? "minimized: %s; closed: %s (the globe reopens)"
                                     : "minimized: %s; closed: %s (REOPEN restores both)",
                hidden, closed);
            break;
        }
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                         node->rect.y + row * line_h, line, strlen(line),
                         body_px(), n == 0 ? g.style.colors.text : g.style.colors.text_muted);
    }
}

int desktop_shell_round_fill(rmgui_target_t *target, int prepare, rmgui_rect_t r,
                             int radius, rmgui_rect_t clip, rmgui_color_t color)
{
    int smaller = r.w < r.h ? r.w : r.h;
    rmgui_corner_radii_t radii = {radius, radius, radius, radius};
    rmgui_rect_t corners[4];
    if (r.w <= 0 || r.h <= 0) return 0;
    if (radius < 0) radius = 0;
    if (radius > smaller / 2) radius = smaller / 2;
    fill(target, prepare, (rmgui_rect_t){r.x + radius, r.y,
        r.w - 2 * radius, r.h}, clip, color);
    fill(target, prepare, (rmgui_rect_t){r.x, r.y + radius,
        radius, r.h - 2 * radius}, clip, color);
    fill(target, prepare, (rmgui_rect_t){r.x + r.w - radius, r.y + radius,
        radius, r.h - 2 * radius}, clip, color);
    corners[0] = (rmgui_rect_t){r.x, r.y, radius, radius};
    corners[1] = (rmgui_rect_t){r.x + r.w - radius, r.y, radius, radius};
    corners[2] = (rmgui_rect_t){r.x, r.y + r.h - radius, radius, radius};
    corners[3] = (rmgui_rect_t){r.x + r.w - radius, r.y + r.h - radius, radius, radius};
    for (int i = 0; radius > 0 && i < 4; ++i)
        if (showcase_rmgui_draw_stroke_rounded(target, prepare,
            rmgui_rect_intersect(clip, corners[i]), r, radii,
            smaller * 32768, color, RMGUI_DRAW_MODE_OVER) < 0) return -1;
    return 0;
}

static void wallpaper_uncovered(rmgui_fb_t *fb, const rmgui_fb_t *wall,
                                 rmgui_rect_t desktop, rmgui_rect_t clip, int next)
{
    for (int id = next; id < DESK_WINDOWS; ++id) {
        const rmgui_window_frame_window_t *window;
        rmgui_style_resolved_t rs;
        rmgui_rect_t covered, strips[4];
        if (desk.state[id] != WIN_OPEN || window_slot[id] < 0 ||
            WINDOWS[id].kind == RMGUI_WINDOW_FRAME_KIND_CARD) continue;
        window = window_of(id);
        if (resolve_window_style(id, &rs) != 0) continue;
        covered = opaque_window_rect(&rs, window, clip);
        if (showcase_chrome_active() == SHOWCASE_CHROME_VISTA)
            covered = rmgui_rect_intersect(inset(window->content,
                (g.scale_percent * 3 + 39) / 40), clip);
        if (covered.w <= 0 || covered.h <= 0) continue;
        strips[0] = (rmgui_rect_t){clip.x, clip.y, clip.w, covered.y - clip.y};
        strips[1] = (rmgui_rect_t){clip.x, covered.y + covered.h, clip.w,
            clip.y + clip.h - covered.y - covered.h};
        strips[2] = (rmgui_rect_t){clip.x, covered.y, covered.x - clip.x, covered.h};
        strips[3] = (rmgui_rect_t){covered.x + covered.w, covered.y,
            clip.x + clip.w - covered.x - covered.w, covered.h};
        for (int part = 0; part < 4; ++part)
            if (strips[part].w > 0 && strips[part].h > 0)
                wallpaper_uncovered(fb, wall, desktop, strips[part], id);
        return;
    }
    wallpaper_copy(fb, wall, desktop, clip, 1);
}

static void paint_wallpaper(rmgui_target_t *target, int prepare, rmgui_rect_t clip)
{
    const rmgui_fb_t *wall = shell_frame.art->wallpaper, *scaled;
    const sk_material_palette_t *p = &shell_frame.skin->palette;
    rmgui_rect_t desktop = shell_frame.desktop;
    int tiger = showcase_chrome_active() == SHOWCASE_CHROME_TIGER;
    int opaque = p->accent.a == 255 && p->focus.a == 255 && p->background.a == 255 &&
        p->foreground.a == 255 && p->surface.a == 255 &&
        p->decorative_string.a == 255 && p->decorative_number.a == 255;
    if (prepare || wall == NULL) return;
    clip = rmgui_rect_intersect(clip, desktop);
    if (clip.w <= 0 || clip.h <= 0) return;
    if (target->kind == RMGUI_TARGET_RECORD &&
        rmgui__target_source_owned(target, wall,
            shell_frame.art->wallpaper_stamp) == UINT32_MAX)
        return;
    if (target->kind == RMGUI_TARGET_CPU && opaque) {
        wallpaper_uncovered(target->destination.cpu, wall, desktop, clip, 0);
    } else if (tiger && target->kind == RMGUI_TARGET_CPU &&
               (scaled = wallpaper_scaled(wall, desktop, 0)) != NULL)
        showcase_rmgui_fb_blit_filtered(target, 0, scaled,
            (rmgui_rect_t){0, 0, scaled->width, scaled->height}, desktop, clip);
    else if (tiger)
        showcase_rmgui_fb_blit_filtered(target, 0, wall,
            (rmgui_rect_t){0, 0, wall->width, wall->height}, desktop, clip);
    else
        showcase_rmgui_fb_blit_masked(target, 0, wall,
            (rmgui_rect_t){0, 0, wall->width, wall->height}, desktop, clip,
            desktop, 0, (rmgui_color_t){255, 255, 255, 255});
}

void desktop_paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_desktop_style_resolved_t shell;
    rmgui_rect_t clip;
    int k;

    if (!node->visible)
        return;
    if (g.roles[index].cell == READOUT_CELL) {
        paint_readout(target, prepare, node);
        return;
    }
    if (g.roles[index].cell != DESKTOP_CELL || !arranged ||
        resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0 ||
        rmgui_style_resolve_desktop(&g.style, g.scale_percent, &shell) != 0)
        return;
    clip = rmgui_rect_intersect(node->clip, catalog.desktop_fill);
    if (clip.w <= 0 || clip.h <= 0) return;
    if (period_shell()) {
        paint_wallpaper(target, prepare, clip);
        if (showcase_chrome_active() == SHOWCASE_CHROME_TIGER)
            desktop_tiger_paint(target, prepare, &shell_frame, &shell_layout, DESKTOP_SHELL_BACKGROUND, clip);
        else
            desktop_vista_paint(target, prepare, &shell_frame, &shell_layout, DESKTOP_SHELL_BACKGROUND, clip);
    } else if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_BACKDROP,
                                  RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                                  catalog.desktop_fill, clip) != 1)
        fill(target, prepare, catalog.desktop_fill, clip, opaque(shell.background));
    if (desktop_is_taskbar() && !period_shell())
        paint_taskbar(target, prepare, &rs, &shell, clip);
    for (k = 0; k < DESK_WINDOWS; ++k) {
        int id = desk.z[k];
        if (desk.state[id] != WIN_OPEN || window_slot[id] < 0)
            continue;
        desktop_paint_window(target, prepare, id, clip);
    }
    if (period_shell()) {
        if (showcase_chrome_active() == SHOWCASE_CHROME_TIGER)
            desktop_tiger_paint(target, prepare, &shell_frame, &shell_layout, DESKTOP_SHELL_FOREGROUND, clip);
        else
            desktop_vista_paint(target, prepare, &shell_frame, &shell_layout, DESKTOP_SHELL_FOREGROUND, clip);
    } else if (desktop_is_taskbar()) {
        taskbar_icon_paint(target, prepare, 0, catalog.start_orb, clip, 0,
                          desk.pressed_cell == PRESSED_START && desktop_taskbar_hover() == 0,
                          desktop_taskbar_hover() == 0, &rs, &shell);
    }
    paint_cursor(target, prepare, &shell, clip);
}
