/*
 * rmgui_showcase_desktop.c — the window-frame desktop preview shown on the
 * WINDOW_FRAME class page: one declared desktop (two STANDARD windows and a
 * CARD, a taskbar cell each, every tray cell, the clock, the start orb and
 * the cursor) arranged by rmgui_window_frame_catalog from the metrics the
 * installed WINDOW_FRAME record implies, and painted from the catalog's rects
 * alone. Declaration and catalog are re-derived at every paint, so a style
 * edit restyles the preview without a rebuild. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* The WINDOW page forwards its ROLE_EXHIBIT desktop cell here. */
#define DESKTOP_CELL 1000
#define DESKTOP_W 520
#define DESKTOP_H 286
#define READOUT_LINES 3
#define READOUT_GAP 4
#define TASKBAR_H 30
#define CURSOR_W 12
#define CURSOR_H 19
#define CAPTION_PAD 6
#define TRAY_INSET 8
#define PREVIEW_WINDOWS 3

#define KIND_PREFIX (sizeof "RMGUI_WINDOW_FRAME_" - 1u)

static const char CLOCK[] = "12:00";

/* Where each window sits, in percent of the area above the taskbar; later
 * windows are in front. */
static const struct {
    const char *title;
    rmgui_window_frame_kind_t kind;
    int x, y, w, h;
} PREVIEW[PREVIEW_WINDOWS] = {
    {"Notes", RMGUI_WINDOW_FRAME_KIND_STANDARD, 3, 5, 48, 56},
    {"Mail", RMGUI_WINDOW_FRAME_KIND_STANDARD, 26, 36, 43, 58},
    {"Card", RMGUI_WINDOW_FRAME_KIND_CARD, 72, 8, 25, 44}};

/* Static: the catalog alone is tens of KiB, far past the stack guard. */
static rmgui_window_frame_decl_t decl;
static rmgui_window_frame_catalog_t catalog;
/* The first STANDARD window's measured floor, for the readout. */
static rmgui_size_t measured;

int desktop_build(int parent)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, DESKTOP_CELL), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_w = dpx(DESKTOP_W);
    node.preferred_h = dpx(DESKTOP_H);
    node.min_w = 0;
    node.min_h = dpx(DESKTOP_H);
    return exhibit_node(&node, parent, DESKTOP_CELL, NULL);
}

static int percent(int extent, int pct)
{
    return (int)((long long)extent * pct / 100);
}

static int larger(int a, int b)
{
    return a > b ? a : b;
}

/* The caption naming a window's declared kind, and its width. */
static const char *caption_of(rmgui_window_frame_kind_t kind)
{
    return name_tail(name_of(WINDOW_FRAME_KIND_NAMES,
                             NAMES_COUNT(WINDOW_FRAME_KIND_NAMES), (int)kind),
                     KIND_PREFIX);
}

static int text_w(const char *text, int font_px)
{
    return rmgui_font_measure(&g.font, text, strlen(text), font_px);
}

/* Arrange the desktop under distinct WINDOW and DESKTOP resolved records. */
static int declare(const rmgui_style_resolved_t *window,
                   const rmgui_desktop_style_resolved_t *desktop,
                   rmgui_rect_t desk)
{
    int line_h = rmgui_font_line_height(window->font_px);
    int area_h = desk.h - dpx(TASKBAR_H);
    size_t i;

    if (area_h <= 0 || desk.w <= 0)
        return -1;
    memset(&decl, 0, sizeof decl);
    decl.desktop = desk;
    SHOW(rmgui_window_frame_metrics)(window, desktop, dpx(TASKBAR_H),
                                     text_w(CLOCK, window->font_px),
                                     dpx(CURSOR_W), dpx(CURSOR_H), &decl.metrics);
    decl.metrics.taskbar_top = area_h;
    decl.metrics.tray_count = SHOW(RMGUI_WINDOW_FRAME_MAX_TRAY_CELLS);
    for (i = 0; i < PREVIEW_WINDOWS; ++i) {
        rmgui_window_frame_window_decl_t *wd = &decl.windows[i];
        int title_w = text_w(PREVIEW[i].title, window->font_px);
        rmgui_size_t content = {
            text_w(caption_of(PREVIEW[i].kind), body_px()) + 2 * dpx(CAPTION_PAD),
            line_h + 2 * dpx(CAPTION_PAD)};
        rmgui_size_t floor = content;

        if (PREVIEW[i].kind == RMGUI_WINDOW_FRAME_KIND_STANDARD) {
            floor = SHOW(rmgui_window_frame_measure)(window, title_w, content);
            if (i == 0)
                measured = floor;
        }
        wd->kind = PREVIEW[i].kind;
        wd->frame.x = desk.x + percent(desk.w, PREVIEW[i].x);
        wd->frame.y = desk.y + percent(area_h, PREVIEW[i].y);
        wd->frame.w = larger(percent(desk.w, PREVIEW[i].w), floor.w);
        wd->frame.h = larger(percent(area_h, PREVIEW[i].h), floor.h);
        wd->title_label_w = title_w;
        wd->taskbar_min_w = 2 * desktop->taskbar_button_padding_x;
        wd->taskbar_desired_w = title_w + 4 * desktop->taskbar_button_padding_x;
        wd->min_content_w = content.w;
        wd->min_content_h = content.h;
    }
    decl.window_count = PREVIEW_WINDOWS;
    decl.taskbar_count = PREVIEW_WINDOWS;
    decl.cursor_x = desk.x + percent(desk.w, 62);
    decl.cursor_y = desk.y + percent(area_h, 76);
    return 0;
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

static void fill(rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t color)
{
    rmgui_rect_t area = rmgui_rect_intersect(r, clip);
    if (area.w > 0 && area.h > 0)
        rmgui_draw_fill_rect(&g.fb, area, color);
}

/* A one-pixel bevel: `tl` on the top and left edges, `br` on the others. */
static void bevel(rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t tl,
                  rmgui_color_t br)
{
    rmgui_rect_t top = {r.x, r.y, r.w, 1};
    rmgui_rect_t left = {r.x, r.y, 1, r.h};
    rmgui_rect_t bottom = {r.x, r.y + r.h - 1, r.w, 1};
    rmgui_rect_t right = {r.x + r.w - 1, r.y, 1, r.h};
    if (r.w <= 0 || r.h <= 0)
        return;
    fill(top, clip, tl);
    fill(left, clip, tl);
    fill(bottom, clip, br);
    fill(right, clip, br);
}

/* A shape the primitives cannot clip is drawn only when wholly inside. */
static void rounded(rmgui_rect_t r, int radius, rmgui_rect_t clip,
                    rmgui_color_t color)
{
    if (rect_inside(r, clip))
        rmgui_draw_fill_rounded(&g.fb, r, radius, color);
    else
        fill(r, clip, color);
}

static void label(rmgui_rect_t r, rmgui_rect_t clip, const char *text,
                  int font_px, rmgui_color_t color)
{
    rmgui_paint_text(&g.fb, &g.font, r, clip, r.x, r.y, text, strlen(text),
                     font_px, color);
}

/* The taskbar's gradient, its stops anchored to the band's own top row. */
static void paint_taskbar(const rmgui_style_resolved_t *window,
                          const rmgui_desktop_style_resolved_t *desktop,
                          rmgui_rect_t clip)
{
    rmgui_rect_t bar = catalog.taskbar;
    rmgui_rect_t band = rmgui_rect_intersect(bar, clip);
    int skip = band.y - bar.y;
    rmgui_draw_vgrad_stop_t stops[4];
    size_t i;

    if (band.w > 0 && band.h > 0) {
        stops[0] = (rmgui_draw_vgrad_stop_t){0 - skip, desktop->taskbar_highlight};
        stops[1] = (rmgui_draw_vgrad_stop_t){1 - skip, desktop->taskbar_top};
        stops[2] = (rmgui_draw_vgrad_stop_t){bar.h / 2 - skip,
                                              desktop->taskbar_middle};
        stops[3] = (rmgui_draw_vgrad_stop_t){bar.h - 1 - skip,
                                              desktop->taskbar_bottom};
        rmgui_draw_vgrad(&g.fb, band, stops, 4);
    }
    for (i = 0; i < catalog.taskbar_count; ++i) {
        rmgui_rect_t cell = catalog.taskbar_cells[i];
        if (cell.w <= 0)
            continue;
        fill(cell, clip, opaque(i == 0 ? desktop->taskbar_button_selected
                                      : desktop->taskbar_button));
        bevel(cell, clip, opaque(window->bevel_light),
              opaque(window->bevel_dark));
        {
            rmgui_rect_t shadow = rmgui_rect_intersect(
                catalog.taskbar_labels[i], cell);
            ++shadow.x;
            ++shadow.y;
            label(shadow, rmgui_rect_intersect(clip, cell),
                  PREVIEW[i].title, window->font_px,
                  desktop->taskbar_text_shadow);
        }
        label(rmgui_rect_intersect(catalog.taskbar_labels[i], cell), clip,
              PREVIEW[i].title, window->font_px, window->text);
    }
    for (i = 0; i < catalog.tray_count; ++i) {
        rmgui_rect_t cell = inset(catalog.tray_cells[i], dpx(TRAY_INSET));
        if (catalog.tray_cells[i].w <= 2 * dpx(TRAY_INSET))
            continue;
        fill(cell, clip, palette(desktop->start_orb_palette[1 + i % 5u]));
        bevel(cell, clip, opaque(window->bevel_dark),
              opaque(window->bevel_light));
    }
    if (catalog.clock_cell.w > 0) {
        bevel(catalog.clock_cell, clip, opaque(window->bevel_dark),
              opaque(window->bevel_light));
        label(catalog.clock_label, clip, CLOCK, window->font_px, window->text);
    }
    fill(catalog.clock_separator, clip, opaque(window->bevel_dark));
    for (i = 1; i < sizeof desktop->start_orb_palette /
                        sizeof desktop->start_orb_palette[0]; ++i)
        rounded(inset(catalog.start_orb, dpx((int)i - 1)),
                catalog.start_orb.h / 2, clip,
                palette(desktop->start_orb_palette[i]));
}

/* Whether any window in front of window `i` covers part of `r`. */
static int covered(size_t i, rmgui_rect_t r)
{
    size_t j;
    for (j = i + 1; j < catalog.window_count; ++j) {
        rmgui_rect_t both = rmgui_rect_intersect(r, catalog.windows[j].frame);
        if (both.w > 0 && both.h > 0)
            return 1;
    }
    return 0;
}

/*
 * Window `i` and the caption naming its declared kind. The caption records
 * the kind only when it is painted whole: inside the window's content, the
 * desktop and the node's clip, and under no window in front of it.
 */
static void paint_window(const rmgui_style_resolved_t *rs, size_t i,
                         rmgui_rect_t clip)
{
    const rmgui_window_frame_window_t *w = &catalog.windows[i];
    rmgui_window_frame_kind_t kind = decl.windows[i].kind;
    const char *caption = caption_of(kind);
    int line_h = rmgui_font_line_height(body_px());
    rmgui_rect_t text = {w->content.x + dpx(CAPTION_PAD), w->content.y + dpx(CAPTION_PAD),
                         text_w(caption, body_px()), line_h};

    if (kind == RMGUI_WINDOW_FRAME_KIND_CARD) {
        text.y = w->content.y + (w->content.h - line_h) / 2;
        rounded(w->frame, w->card_radius, clip, opaque(rs->title_button));
        fill(w->close_face, clip, opaque(rs->bevel_dark));
    } else {
        fill(w->frame, clip, backdrop(&g.style));
        rmgui_window_frame_paint(&g.fb, &g.font, rs, w, clip, PREVIEW[i].title);
    }
    label(rmgui_rect_intersect(text, w->content), clip, caption, body_px(),
          g.style.colors.text);
    if (rect_inside(text, w->content) && rect_inside(text, catalog.desktop_fill) &&
        rect_inside(text, clip) && !covered(i, text))
        (void)named(WINDOW_FRAME_KIND_NAMES, NAMES_COUNT(WINDOW_FRAME_KIND_NAMES),
                    (int)kind);
}

/* The arrow sprite shades its lower half with palette index 2. */
static void paint_cursor(const rmgui_desktop_style_resolved_t *desktop,
                         rmgui_rect_t clip)
{
    rmgui_rect_t c = catalog.cursor;
    int row;
    if (!rect_inside(c, clip))
        return;
    for (row = 0; row < c.h; ++row) {
        int run = 1 + row * (c.w - 1) / (c.h - 1 > 0 ? c.h - 1 : 1);
        int shade = row > c.h / 2 ? 2 : 3;
        rmgui_draw_hline(&g.fb, c.x, c.y + row, run,
                         palette(desktop->cursor_palette[row == c.h - 1 ? 1
                                                                         : shade]));
        rmgui_draw_pixel(&g.fb, c.x, c.y + row,
                         palette(desktop->cursor_palette[1]));
        rmgui_draw_pixel(&g.fb, c.x + run - 1, c.y + row,
                         palette(desktop->cursor_palette[1]));
    }
}

static void paint_readout(const rmgui_layout_snapshot_node_t *node, int arranged)
{
    char lines[READOUT_LINES][RMGUI_SHOWCASE_LABEL_CAP];
    int line_h = rmgui_font_line_height(body_px());
    size_t tray_shown = 0;
    size_t cells_shown = 0;
    size_t i;
    int n;

    for (i = 0; arranged && i < catalog.tray_count; ++i)
        tray_shown += catalog.tray_cells[i].w > 0;
    for (i = 0; arranged && i < catalog.taskbar_count; ++i)
        cells_shown += catalog.taskbar_cells[i].w > 0;
    if (arranged)
        (void)snprintf(lines[0], sizeof lines[0],
                       "catalog: %zu windows, %zu taskbar cells, %zu/%zu tray",
                       catalog.window_count, cells_shown, tray_shown,
                       catalog.tray_count);
    else
        (void)snprintf(lines[0], sizeof lines[0],
                       "catalog: the declaration was refused");
    (void)snprintf(lines[1], sizeof lines[1],
                   "of MAX_WINDOWS %d, MAX_TRAY_CELLS %d",
                   RMGUI_WINDOW_FRAME_MAX_WINDOWS,
                   RMGUI_WINDOW_FRAME_MAX_TRAY_CELLS);
    (void)snprintf(lines[2], sizeof lines[2],
                   "metrics: title %d, border %d; Notes measure %dx%d",
                   decl.metrics.title_height, decl.metrics.border_width,
                   measured.w, measured.h);
    for (n = 0; n < READOUT_LINES; ++n)
        rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                         node->rect.y + n * line_h, lines[n], strlen(lines[n]),
                         body_px(), n == 0 ? g.style.colors.text
                                               : g.style.colors.text_muted);
}

void desktop_paint(size_t index, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_desktop_style_resolved_t shell;
    int top = READOUT_LINES * rmgui_font_line_height(body_px()) + dpx(READOUT_GAP);
    rmgui_rect_t desk = node->rect;
    rmgui_rect_t clip = node->clip;
    int arranged;
    size_t i;

    if (g.roles[index].cell != DESKTOP_CELL || !node->visible ||
        resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0 ||
        SHOW(rmgui_style_resolve_desktop)(&g.style, g.scale_percent, &shell) != 0)
        return;
    desk.y += top;
    desk.h -= top;
    arranged = declare(&rs, &shell, desk) == 0 &&
               SHOW(rmgui_window_frame_catalog)(&decl, &catalog) == 0;
    paint_readout(node, arranged);
    if (!arranged)
        return;
    clip = rmgui_rect_intersect(clip, catalog.desktop_fill);
    fill(catalog.desktop_fill, clip, opaque(shell.background));
    for (i = 0; i < catalog.window_count; ++i)
        paint_window(&rs, i, clip);
    paint_taskbar(&rs, &shell, clip);
    paint_cursor(&shell, clip);
}
