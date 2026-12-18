/* window_frame.c — window chrome arrangement, measure, painter, control
 * input and move/resize drag, and the desktop chrome catalog. */
#include "window_frame.h"

#include <limits.h>
#include <string.h>

#include "draw.h"
#include "draw_math.h"
#include "font.h"
#include "paint_internal.h"
#include "skin.h"
#include "skin_internal.h"
#include "rounded.h"
#include "target_font.h"
#include "target_layer.h"
#include "target_source_internal.h"
#include "ui_internal.h"

#define CARD_RADIUS 12
/* The largest opening radius, device px: 64 px at 400%. */
#define OPENING_RADIUS_MAX 256

#define POINTER_STATES (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED)

static const char ELLIPSIS[] = "...";

/* ------------------------------------------------------------ geometry */

/* Stores (x, y, w, h) in *r; -1 when the rect does not fit int. */
static int put_rect(rmgui_rect_t *r, int64_t x, int64_t y, int64_t w,
                    int64_t h)
{
    if (x < INT_MIN || x > INT_MAX || y < INT_MIN || y > INT_MAX || w < 0 ||
        w > INT_MAX || h < 0 || h > INT_MAX || x + w > INT_MAX ||
        y + h > INT_MAX)
        return -1;
    r->x = (int)x;
    r->y = (int)y;
    r->w = (int)w;
    r->h = (int)h;
    return 0;
}

static int contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x < (int64_t)r.x + r.w &&
           (int64_t)y < (int64_t)r.y + r.h;
}

static const unsigned CONTROL_ORDER[6][3] = {
    {1, 2, 8}, {1, 8, 2}, {2, 8, 1},
    {2, 1, 8}, {8, 2, 1}, {8, 1, 2}
};

static int control_size(const rmgui_window_frame_metrics_t *m, unsigned bit)
{
    return bit == RMGUI_WINDOW_FRAME_CLOSE ? m->close_size :
           bit == RMGUI_WINDOW_FRAME_MINIMIZE ? m->minimize_size : m->maximize_size;
}

static int control_gap(const rmgui_window_frame_metrics_t *m, unsigned bit)
{
    int gap = bit == RMGUI_WINDOW_FRAME_CLOSE ? m->close_gap :
              bit == RMGUI_WINDOW_FRAME_MINIMIZE ? m->minimize_gap : m->maximize_gap;
    return gap < 0 ? m->title_button_gap : gap;
}

static int64_t controls_w(const rmgui_window_frame_metrics_t *m, unsigned flags)
{
    int64_t width = 0;
    int gap = 0, i;
    for (i = 0; i < 3; ++i) {
        unsigned bit = CONTROL_ORDER[m->controls_order][i];
        int size = control_size(m, bit);
        if (!(flags & bit))
            continue;
        width += gap + (int64_t)(size ? size : m->title_button_width);
        gap = control_gap(m, bit);
    }
    return width ? width + m->title_button_margin_right : 0;
}

static int window_metrics_valid(const rmgui_window_frame_metrics_t *m)
{
    return m->border_width > 0 && m->inner_border_inset > 0 &&
           m->opening_radius >= 0 && m->opening_radius <= OPENING_RADIUS_MAX &&
           m->title_height > 0 &&
           (int64_t)m->content_top >=
               (int64_t)m->border_width + m->title_height &&
           m->title_button_width > 0 && m->title_button_height > 0 &&
           m->title_button_margin_right >= 0 && m->title_button_top >= 0 &&
           m->title_button_bevel_width >= 0 &&
           2 * (int64_t)m->title_button_bevel_width <= m->title_button_width &&
           2 * (int64_t)m->title_button_bevel_width <= m->title_button_height &&
           m->card_close_margin_right_pct >= 0 &&
           m->card_close_margin_right_pct <= 100 &&
           m->card_close_size_pct >= 1 && m->card_close_size_pct <= 100 &&
           m->title_button_gap >= 0 && m->resize_corner_size > 0 &&
           m->resize_edge_width > 0 && m->title_label_top >= 0 &&
           m->font_height > 0 && m->controls_side >= 0 && m->controls_side <= 1 &&
           m->controls_order >= 0 && m->controls_order < 6 &&
           m->title_alignment >= 0 && m->title_alignment <= 1 &&
           m->close_gap >= -1 && m->minimize_gap >= -1 && m->maximize_gap >= -1 &&
           m->close_size >= 0 && m->minimize_size >= 0 && m->maximize_size >= 0 &&
           (!m->close_size || m->close_size >= 2 * (int64_t)m->title_button_bevel_width) &&
           (!m->minimize_size || m->minimize_size >= 2 * (int64_t)m->title_button_bevel_width) &&
           (!m->maximize_size || m->maximize_size >= 2 * (int64_t)m->title_button_bevel_width);
}

static int desktop_metrics_valid(const rmgui_window_frame_metrics_t *m)
{
    return m->taskbar_top >= 0 && m->taskbar_height >= 0 &&
           m->taskbar_buttons_left >= 0 && m->taskbar_button_gap >= 0 &&
           m->taskbar_button_padding_x >= 0 && m->tray_cell_width >= 0 &&
           m->clock_min_width >= 0 && m->clock_margin_right >= 0 &&
           m->clock_label_width >= 0 && m->cursor_width > 0 &&
           m->cursor_height > 0 && m->start_orb.w >= 0 &&
           m->start_orb.h >= 0 && m->tray_count <= INT_MAX;
}

/* A `title_label_w` wide label centred on frame `f`, narrowed and shifted to
 * stay inside [left, right), at row y with height h. */
static int fit_title_label(const rmgui_rect_t *f, int64_t left, int64_t right,
                           int64_t y, int64_t h, int title_label_w,
                           rmgui_rect_t *out)
{
    int64_t w = title_label_w;
    int64_t x;

    if (w > right - left)
        w = right - left > 0 ? right - left : 0;
    x = (int64_t)f->x + ((int64_t)f->w - w) / 2;
    if (x + w > right)
        x = right - w;
    if (x < left)
        x = left;
    return put_rect(out, x, y, w, h);
}

static int place_title_label(const rmgui_window_frame_metrics_t *m,
                             const rmgui_window_frame_window_decl_t *wd,
                             rmgui_rect_t *out)
{
    const rmgui_rect_t *f = &wd->frame;
    int64_t left = (int64_t)f->x + m->border_width;
    int64_t right = (int64_t)f->x + f->w - m->border_width;
    int64_t width = controls_w(m, wd->flags);
    if (width > m->border_width) {
        if (m->controls_side)
            left = (int64_t)f->x + width;
        else
            right = (int64_t)f->x + f->w - width;
    }
    if (fit_title_label(f, left, right, (int64_t)f->y + m->title_label_top,
                       m->font_height, wd->title_label_w, out) != 0)
        return -1;
    if (m->title_alignment)
        out->x = (int)left;
    return 0;
}

static int is_empty(rmgui_rect_t r)
{
    return r.w <= 0 || r.h <= 0;
}

static rmgui_rect_t title_interval(const rmgui_window_frame_window_t *w)
{
    rmgui_rect_t r = w->title;
    if (!is_empty(w->control_group)) {
        if (w->controls_side) {
            int right = w->control_group.x + w->control_group.w;
            r.w -= right - r.x;
            r.x = right;
        } else {
            r.w = w->control_group.x - r.x;
        }
    }
    return r;
}

static int arrange_controls(const rmgui_window_frame_metrics_t *m,
                            const rmgui_window_frame_window_decl_t *wd,
                            rmgui_window_frame_window_t *w)
{
    int64_t x = m->controls_side ? (int64_t)wd->frame.x + m->title_button_margin_right :
                (int64_t)wd->frame.x + wd->frame.w - m->title_button_margin_right;
    int64_t y = (int64_t)wd->frame.y + m->title_button_top;
    int64_t first = x, height = 0;
    int gap = 0, i;
    for (i = 0; i < 3; ++i) {
        unsigned bit = CONTROL_ORDER[m->controls_order][i];
        int size = control_size(m, bit);
        int bw = size ? size : m->title_button_width;
        int bh = size ? size : m->title_button_height;
        int bevel = m->title_button_bevel_width;
        rmgui_rect_t *button, *face;
        if (!(wd->flags & bit))
            continue;
        if ((int64_t)m->title_button_top + bh > wd->frame.h)
            return -1;
        button = bit == RMGUI_WINDOW_FRAME_CLOSE ? &w->close_button :
                 bit == RMGUI_WINDOW_FRAME_MINIMIZE ? &w->minimize_button : &w->maximize_button;
        face = bit == RMGUI_WINDOW_FRAME_CLOSE ? &w->close_face :
               bit == RMGUI_WINDOW_FRAME_MINIMIZE ? &w->minimize_face : &w->maximize_face;
        x += m->controls_side ? gap : -(int64_t)(gap + bw);
        if (put_rect(button, x, y, bw, bh) != 0 ||
            put_rect(face, x + bevel, y + bevel, bw - 2 * bevel, bh - 2 * bevel) != 0)
            return -1;
        if (bh > height)
            height = bh;
        if (m->controls_side)
            x += bw;
        gap = control_gap(m, bit);
    }
    if (height)
        return put_rect(&w->control_group, m->controls_side ? first : x, y,
                        m->controls_side ? x - first : first - x, height);
    return 0;
}

static int arrange_standard(const rmgui_window_frame_metrics_t *m,
                            const rmgui_window_frame_window_decl_t *wd,
                            rmgui_window_frame_window_t *w)
{
    const rmgui_rect_t *f = &wd->frame;
    int64_t inset = m->inner_border_inset;
    int64_t control_width = controls_w(m, wd->flags);

    if ((int64_t)f->w < 2 * (int64_t)m->border_width ||
        (int64_t)f->h < (int64_t)m->content_top + m->border_width ||
        2 * inset > f->w || 2 * inset > f->h || control_width > f->w ||
        (int64_t)wd->min_content_w + 2 * (int64_t)m->border_width > INT_MAX ||
        (int64_t)wd->min_content_h + m->content_top + m->border_width > INT_MAX)
        return -1;
    if (put_rect(&w->frame, f->x, f->y, f->w, f->h) != 0 ||
        put_rect(&w->frame_inner, f->x + inset, f->y + inset,
                 f->w - 2 * inset, f->h - 2 * inset) != 0 ||
        put_rect(&w->title, (int64_t)f->x + m->border_width,
                 (int64_t)f->y + m->border_width,
                 (int64_t)f->w - 2 * (int64_t)m->border_width,
                 m->title_height) != 0 ||
        place_title_label(m, wd, &w->title_label) != 0 ||
        put_rect(&w->content, (int64_t)f->x + m->border_width,
                 (int64_t)f->y + m->content_top,
                 (int64_t)f->w - 2 * (int64_t)m->border_width,
                 (int64_t)f->h - m->content_top - m->border_width) != 0 ||
        arrange_controls(m, wd, w) != 0)
        return -1;
    w->drag_handle = w->title;
    w->min_frame_w =
        (int)((int64_t)wd->min_content_w + 2 * (int64_t)m->border_width);
    w->min_frame_h =
        (int)((int64_t)wd->min_content_h + m->content_top + m->border_width);
    w->opening_radius = m->opening_radius;
    if (w->opening_radius > w->content.w / 2)
        w->opening_radius = w->content.w / 2;
    if (w->opening_radius > w->content.h / 2)
        w->opening_radius = w->content.h / 2;
    return 0;
}

/* A card fills its frame; the close button fits the 3%..11% height band. */
static int arrange_card(const rmgui_window_frame_metrics_t *m,
                        const rmgui_window_frame_window_decl_t *wd,
                        rmgui_window_frame_window_t *w)
{
    const rmgui_rect_t *f = &wd->frame;
    int64_t band_top, band_bottom, hit_size, inset, hit_x, hit_y;
    int64_t drag_width, drag_height;

    if (f->w <= 0 || f->h <= 0)
        return -1;
    band_top = (int64_t)f->y + (3 * (int64_t)f->h + 50) / 100;
    band_bottom = (int64_t)f->y + (11 * (int64_t)f->h + 50) / 100;
    if (band_bottom <= band_top)
        return -1;
    hit_size = ((int64_t)m->card_close_size_pct * f->h + 50) / 100;
    if (hit_size < 1)
        hit_size = 1;
    if (hit_size > band_bottom - band_top)
        hit_size = band_bottom - band_top;
    inset = ((int64_t)m->card_close_margin_right_pct * f->w + 50) / 100;
    if (inset + hit_size > f->w)
        return -1;
    hit_x = (int64_t)f->x + f->w - inset - hit_size;
    hit_y = band_top + (band_bottom - band_top - hit_size) / 2;
    drag_width = hit_x - f->x - 1;
    drag_height = band_bottom - f->y - 1;
    if (drag_width < 0)
        drag_width = 0;
    if (drag_height < 0)
        drag_height = 0;
    if (put_rect(&w->frame, f->x, f->y, f->w, f->h) != 0 ||
        put_rect(&w->close_button, hit_x, hit_y, hit_size, hit_size) != 0 ||
        put_rect(&w->drag_handle, (int64_t)f->x + 1, (int64_t)f->y + 1,
                 drag_width, drag_height) != 0)
        return -1;
    w->frame_inner = w->content = w->frame;
    w->close_face = w->close_button;
    w->card_radius = CARD_RADIUS;
    w->min_frame_w = wd->min_content_w;
    w->min_frame_h = wd->min_content_h;
    if (!(wd->flags & RMGUI_WINDOW_FRAME_CLOSE))
        memset(&w->close_button, 0, sizeof w->close_button),
        memset(&w->close_face, 0, sizeof w->close_face);
    w->control_group = w->close_button;
    return 0;
}

static int arrange_grips(const rmgui_window_frame_metrics_t *m,
                         rmgui_rect_t f, rmgui_window_frame_window_t *w)
{
    int64_t grip_w = f.w < m->resize_corner_size ? f.w : m->resize_corner_size;
    int64_t grip_h = f.h < m->resize_corner_size ? f.h : m->resize_corner_size;
    int64_t edge_w = f.w < m->resize_edge_width ? f.w : m->resize_edge_width;
    int64_t edge_h = f.h < m->resize_edge_width ? f.h : m->resize_edge_width;
    int64_t right = (int64_t)f.x + f.w;
    int64_t bottom = (int64_t)f.y + f.h;

    if (put_rect(&w->resize_lt, f.x, f.y, grip_w, grip_h) != 0 ||
        put_rect(&w->resize_rt, right - grip_w, f.y, grip_w, grip_h) != 0 ||
        put_rect(&w->resize_lb, f.x, bottom - grip_h, grip_w, grip_h) != 0 ||
        put_rect(&w->resize_rb, right - grip_w, bottom - grip_h, grip_w,
                 grip_h) != 0 ||
        put_rect(&w->resize_l, f.x, f.y, edge_w, f.h) != 0 ||
        put_rect(&w->resize_t, f.x, f.y, f.w, edge_h) != 0 ||
        put_rect(&w->resize_r, right - edge_w, f.y, edge_w, f.h) != 0 ||
        put_rect(&w->resize_b, f.x, bottom - edge_h, f.w, edge_h) != 0)
        return -1;
    return 0;
}

/* Arranges one declared window into *w (zeroed first); on -1 *w is
 * partially written. Precondition: window_metrics_valid(m). */
static int arrange_window(const rmgui_window_frame_metrics_t *m,
                          const rmgui_window_frame_window_decl_t *wd,
                          rmgui_window_frame_window_t *w)
{
    int arranged;

    memset(w, 0, sizeof *w);
    if (wd->frame.w < 0 || wd->frame.h < 0 || wd->title_label_w < 0 ||
        wd->min_content_w < 0 || wd->min_content_h < 0 ||
        (wd->flags & ~RMGUI_WINDOW_FRAME_FLAGS_ALL) || wd->maximized > 1 ||
        (wd->maximized && (wd->flags & (RMGUI_WINDOW_FRAME_RESIZABLE | RMGUI_WINDOW_FRAME_MAXIMIZABLE)) !=
                             (RMGUI_WINDOW_FRAME_RESIZABLE | RMGUI_WINDOW_FRAME_MAXIMIZABLE)) ||
        (wd->kind == RMGUI_WINDOW_FRAME_KIND_CARD && (wd->flags & RMGUI_WINDOW_FRAME_MAXIMIZABLE)))
        return -1;
    w->flags = wd->flags;
    w->maximized = wd->maximized;
    w->controls_side = (uint8_t)m->controls_side;
    w->controls_order = (uint8_t)m->controls_order;
    w->title_alignment = (uint8_t)m->title_alignment;
    switch (wd->kind) {
    case RMGUI_WINDOW_FRAME_KIND_STANDARD:
        arranged = arrange_standard(m, wd, w);
        break;
    case RMGUI_WINDOW_FRAME_KIND_CARD:
        arranged = arrange_card(m, wd, w);
        break;
    default:
        return -1;
    }
    if (arranged != 0)
        return -1;
    return (wd->flags & RMGUI_WINDOW_FRAME_RESIZABLE) && !wd->maximized ?
               arrange_grips(m, wd->frame, w) : 0;
}

/* ------------------------------------------------------------ catalog */

/* How the taskbar degrades to fit between the first cell and the clock. */
typedef struct {
    int64_t right_edge;  /* right end of the tray + clock group */
    int64_t clock_w;     /* clock cell width, 0 once the clock is dropped */
    int64_t excess;      /* width the visible cells give up below desired */
    size_t visible_tabs; /* leading taskbar cells kept */
    size_t visible_tray; /* leading tray cells kept */
    int degraded;        /* cells at their minimum width */
} taskbar_plan_t;

static int64_t plan_demand(const rmgui_window_frame_metrics_t *m,
                           int64_t minimum_total, size_t tabs, int64_t group_w)
{
    int64_t gaps = (int64_t)tabs * m->taskbar_button_gap;
    if (minimum_total > INT64_MAX - gaps ||
        minimum_total + gaps > INT64_MAX - group_w)
        return INT64_MAX;
    return minimum_total + gaps + group_w;
}

static int plan_taskbar(const rmgui_window_frame_decl_t *d,
                        taskbar_plan_t *plan)
{
    const rmgui_window_frame_metrics_t *m = &d->metrics;
    int64_t tab_x = (int64_t)d->desktop.x + m->taskbar_buttons_left;
    int64_t desired_total = 0;
    int64_t minimum_total = 0;
    int64_t group_w;
    int64_t available;
    size_t i;

    plan->right_edge =
        (int64_t)d->desktop.x + d->desktop.w - m->clock_margin_right;
    if (plan->right_edge < d->desktop.x)
        plan->right_edge = d->desktop.x;
    plan->clock_w = m->clock_min_width;
    if ((int64_t)m->clock_label_width +
            2 * (int64_t)m->taskbar_button_padding_x >
        plan->clock_w)
        plan->clock_w = (int64_t)m->clock_label_width +
                        2 * (int64_t)m->taskbar_button_padding_x;
    for (i = 0; i < d->taskbar_count; ++i) {
        const rmgui_window_frame_window_decl_t *wd = &d->windows[i];
        if (wd->taskbar_min_w < 0 || wd->taskbar_desired_w < wd->taskbar_min_w)
            return -1;
        desired_total += wd->taskbar_desired_w;
        minimum_total += wd->taskbar_min_w;
    }
    plan->visible_tabs = d->taskbar_count;
    plan->visible_tray = m->tray_count;
    plan->degraded = 0;
    group_w = (int64_t)plan->visible_tray * m->tray_cell_width + plan->clock_w;
    available = plan->right_edge - tab_x;
    if (plan_demand(m, minimum_total, plan->visible_tabs, group_w) > available) {
        plan->degraded = 1;
        while (plan->visible_tray > 0 &&
               plan_demand(m, minimum_total, plan->visible_tabs, group_w) >
                   available) {
            --plan->visible_tray;
            group_w -= m->tray_cell_width;
        }
        if (plan_demand(m, minimum_total, plan->visible_tabs, group_w) >
                available &&
            plan->clock_w > 0) {
            group_w -= plan->clock_w;
            plan->clock_w = 0;
        }
        while (plan->visible_tabs > 0 &&
               plan_demand(m, minimum_total, plan->visible_tabs, group_w) >
                   available) {
            --plan->visible_tabs;
            minimum_total -= d->windows[plan->visible_tabs].taskbar_min_w;
        }
    }
    plan->excess = plan_demand(m, desired_total, d->taskbar_count, group_w);
    if (plan->excess == INT64_MAX ||
        (tab_x > plan->right_edge &&
         plan->excess > INT64_MAX - (tab_x - plan->right_edge)))
        return -1;
    plan->excess += tab_x - plan->right_edge;
    if (plan->degraded || plan->excess < 0)
        plan->excess = 0;
    return 0;
}

/* Taskbar cells, labels and separators; stored only when out is non-NULL. */
static int place_taskbar(const rmgui_window_frame_decl_t *d,
                         const taskbar_plan_t *plan, int taskbar_y,
                         rmgui_window_frame_catalog_t *out)
{
    const rmgui_window_frame_metrics_t *m = &d->metrics;
    int64_t tab_x = (int64_t)d->desktop.x + m->taskbar_buttons_left;
    int64_t excess = plan->excess;
    int64_t label_y =
        (int64_t)taskbar_y + ((int64_t)m->taskbar_height - m->font_height) / 2;
    size_t i;

    for (i = 0; i < d->taskbar_count; ++i) {
        const rmgui_window_frame_window_decl_t *wd = &d->windows[i];
        rmgui_rect_t cell, label, separator;
        int64_t cell_w = 0;
        int64_t label_w;

        if (i < plan->visible_tabs && plan->degraded) {
            cell_w = wd->taskbar_min_w;
        } else if (i < plan->visible_tabs) {
            int64_t capacity = (int64_t)wd->taskbar_desired_w - wd->taskbar_min_w;
            int64_t cells_left = (int64_t)(plan->visible_tabs - i);
            int64_t shrink = excess / cells_left + (excess % cells_left != 0);
            if (shrink > capacity)
                shrink = capacity;
            cell_w = wd->taskbar_desired_w - shrink;
            excess -= shrink;
        }
        label_w = cell_w - 2 * (int64_t)m->taskbar_button_padding_x;
        if (label_w < 0)
            label_w = 0;
        if (put_rect(&cell, tab_x, taskbar_y, cell_w, m->taskbar_height) != 0 ||
            put_rect(&label,
                     tab_x + (cell_w > 0 ? m->taskbar_button_padding_x : 0),
                     label_y, label_w, m->font_height) != 0 ||
            put_rect(&separator, tab_x + cell_w, taskbar_y,
                     cell_w > 0 ? m->taskbar_button_gap : 0,
                     m->taskbar_height) != 0)
            return -1;
        if (out != NULL) {
            out->taskbar_cells[i] = cell;
            out->taskbar_labels[i] = label;
            out->taskbar_separators[i] = separator;
        }
        if (cell_w > 0)
            tab_x += cell_w + m->taskbar_button_gap;
    }
    return 0;
}

/* Tray cells, clock and the separator before them; stored only when out is
 * non-NULL. */
static int place_tray(const rmgui_window_frame_decl_t *d,
                      const taskbar_plan_t *plan, int taskbar_y,
                      rmgui_window_frame_catalog_t *out)
{
    const rmgui_window_frame_metrics_t *m = &d->metrics;
    int64_t tray_w = (int64_t)plan->visible_tray * m->tray_cell_width;
    int64_t group_w = tray_w + plan->clock_w;
    int64_t group_x = plan->right_edge - group_w;
    int64_t cell_x = group_x;
    int64_t clock_shown = plan->clock_w > 0;
    rmgui_rect_t tray, cell, clock_cell, clock_label, clock_separator;
    size_t i;

    if (put_rect(&tray, group_x, taskbar_y, tray_w, m->taskbar_height) != 0)
        return -1;
    for (i = 0; i < m->tray_count; ++i) {
        int64_t cell_w = i < plan->visible_tray ? m->tray_cell_width : 0;
        if (put_rect(&cell, cell_x, taskbar_y, cell_w, m->taskbar_height) != 0)
            return -1;
        if (out != NULL)
            out->tray_cells[i] = cell;
        cell_x += cell_w;
    }
    if (put_rect(&clock_cell, cell_x, taskbar_y, plan->clock_w,
                 m->taskbar_height) != 0 ||
        put_rect(&clock_label,
                 cell_x + (clock_shown ? (plan->clock_w - m->clock_label_width) / 2
                                       : 0),
                 (int64_t)taskbar_y +
                     ((int64_t)m->taskbar_height - m->font_height) / 2,
                 clock_shown ? m->clock_label_width : 0,
                 clock_shown ? m->font_height : 0) != 0 ||
        put_rect(&clock_separator,
                 group_w > 0 ? group_x - m->taskbar_button_gap : group_x,
                 taskbar_y, group_w > 0 ? m->taskbar_button_gap : 0,
                 m->taskbar_height) != 0)
        return -1;
    if (out != NULL) {
        out->tray = tray;
        out->tray_count = m->tray_count;
        out->clock_cell = clock_cell;
        out->clock_label = clock_label;
        out->clock_separator = clock_separator;
    }
    return 0;
}

/* One arrangement pass over a validated declaration; with out NULL it only
 * reports whether every rect fits. */
static int catalog_pass(const rmgui_window_frame_decl_t *d,
                        rmgui_window_frame_catalog_t *out)
{
    const rmgui_window_frame_metrics_t *m = &d->metrics;
    rmgui_rect_t fill, taskbar, orb, cursor;
    rmgui_window_frame_window_t window;
    taskbar_plan_t plan;
    size_t i;

    if (put_rect(&fill, d->desktop.x, d->desktop.y, d->desktop.w,
                 d->desktop.h) != 0 ||
        put_rect(&taskbar, d->desktop.x, (int64_t)d->desktop.y + m->taskbar_top,
                 d->desktop.w, m->taskbar_height) != 0 ||
        put_rect(&orb, (int64_t)d->desktop.x + m->start_orb.x,
                 (int64_t)d->desktop.y + m->taskbar_top + m->start_orb.y,
                 m->start_orb.w, m->start_orb.h) != 0 ||
        put_rect(&cursor, d->cursor_x, d->cursor_y, m->cursor_width,
                 m->cursor_height) != 0)
        return -1;
    if (m->taskbar_height > 0 &&
        (plan_taskbar(d, &plan) != 0 ||
         place_taskbar(d, &plan, taskbar.y, out) != 0 ||
         place_tray(d, &plan, taskbar.y, out) != 0))
        return -1;
    for (i = 0; i < d->window_count; ++i) {
        if (arrange_window(m, &d->windows[i], &window) != 0)
            return -1;
        if (out != NULL)
            out->windows[i] = window;
    }
    if (out != NULL) {
        out->desktop_fill = fill;
        out->taskbar = taskbar;
        out->start_orb = orb;
        out->cursor = cursor;
        out->taskbar_count = d->taskbar_count;
        out->window_count = d->window_count;
    }
    return 0;
}

int rmgui_window_frame_catalog(const rmgui_window_frame_decl_t *d,
                               rmgui_window_frame_catalog_t *out)
{
    if (d == NULL || out == NULL ||
        d->window_count > INT_MAX || d->window_count > out->window_capacity ||
        d->window_count > SIZE_MAX / sizeof *d->windows ||
        d->window_count > SIZE_MAX / sizeof *out->windows ||
        d->taskbar_count > SIZE_MAX / sizeof *out->taskbar_cells ||
        d->metrics.tray_count > SIZE_MAX / sizeof *out->tray_cells ||
        d->taskbar_count > out->taskbar_capacity ||
        d->metrics.tray_count > out->tray_capacity ||
        (d->window_count && (!d->windows || !out->windows)) ||
        (d->taskbar_count && (!out->taskbar_cells || !out->taskbar_labels ||
                              !out->taskbar_separators)) ||
        (d->metrics.tray_count && !out->tray_cells) ||
        d->taskbar_count > d->window_count || d->desktop.w <= 0 ||
        d->desktop.h <= 0 || !window_metrics_valid(&d->metrics) ||
        !desktop_metrics_valid(&d->metrics))
        return -1;
    /* The first pass proves every rect fits, so the storing pass over the
     * same declaration cannot fail and *out is never left partial. */
    if (catalog_pass(d, NULL) != 0)
        return -1;
    {
        rmgui_window_frame_catalog_t storage = *out;
        memset(out, 0, sizeof *out);
        out->windows = storage.windows;
        out->window_capacity = storage.window_capacity;
        out->taskbar_cells = storage.taskbar_cells;
        out->taskbar_labels = storage.taskbar_labels;
        out->taskbar_separators = storage.taskbar_separators;
        out->taskbar_capacity = storage.taskbar_capacity;
        out->tray_cells = storage.tray_cells;
        out->tray_capacity = storage.tray_capacity;
        if (d->taskbar_count) {
            memset(out->taskbar_cells, 0, d->taskbar_count * sizeof *out->taskbar_cells);
            memset(out->taskbar_labels, 0, d->taskbar_count * sizeof *out->taskbar_labels);
            memset(out->taskbar_separators, 0, d->taskbar_count * sizeof *out->taskbar_separators);
        }
        if (d->metrics.tray_count)
            memset(out->tray_cells, 0, d->metrics.tray_count * sizeof *out->tray_cells);
    }
    return catalog_pass(d, out);
}

/* ------------------------------------------------------------ element */

/* Height of the style's tallest control; a size of 0 inherits the button size. */
static int control_band(const rmgui_style_resolved_t *rs)
{
    int sizes[3] = {rs->close_size, rs->minimize_size, rs->maximize_size};
    int band = 0, i;
    for (i = 0; i < 3; ++i) {
        int size = sizes[i] ? sizes[i] : rs->title_button_size;
        if (size > band)
            band = size;
    }
    return band;
}

/* Window-only metrics shared by standalone and catalog arrangement. */
static void style_metrics(const rmgui_style_resolved_t *rs,
                          rmgui_window_frame_metrics_t *m)
{
    memset(m, 0, sizeof *m);
    m->border_width = rs->border_width;
    m->inner_border_inset = rs->inner_border_inset;
    m->title_height = rs->min_height;
    m->content_top = rs->border_width + rs->min_height;
    m->title_button_width = m->title_button_height = rs->title_button_size;
    m->title_button_margin_right =
        rs->border_width + rs->title_button_margin_right;
    m->title_button_bevel_width = rs->title_button_bevel_width;
    m->card_close_margin_right_pct = rs->card_close_margin_right_pct;
    m->card_close_size_pct = rs->card_close_size_pct;
    m->title_button_gap = rs->title_button_gap;
    m->resize_corner_size = rs->resize_corner_size;
    m->resize_edge_width = rs->resize_edge_width;
    m->font_height = rs->line_height;
    m->title_label_top =
        rs->border_width + (rs->min_height - rs->line_height) / 2;
    m->title_button_top = m->title_label_top;
    if (rs->title_button_alignment) {
        int inset = (rs->min_height - control_band(rs)) / 2;
        if (inset < 0)
            inset = 0;
        m->title_button_top = rs->border_width + inset;
        m->title_button_margin_right += inset;
    }
    m->controls_side = rs->controls_side;
    m->controls_order = rs->controls_order;
    m->close_size = rs->close_size;
    m->minimize_size = rs->minimize_size;
    m->maximize_size = rs->maximize_size;
    m->close_gap = rs->close_gap;
    m->minimize_gap = rs->minimize_gap;
    m->maximize_gap = rs->maximize_gap;
    m->title_alignment = rs->title_alignment;
    m->opening_radius = rs->opening_radius < 0 ? 0 :
        rs->opening_radius > OPENING_RADIUS_MAX ? OPENING_RADIUS_MAX : rs->opening_radius;
}

void rmgui_window_frame_metrics(const rmgui_style_resolved_t *window,
                                const rmgui_desktop_style_resolved_t *desktop,
                                int taskbar_height, int clock_label_width,
                                int cursor_width, int cursor_height,
                                rmgui_window_frame_metrics_t *out)
{
    if (window == NULL || desktop == NULL || out == NULL)
        return;
    style_metrics(window, out);
    out->taskbar_height = taskbar_height;
    out->taskbar_buttons_left = desktop->taskbar_buttons_left;
    out->taskbar_button_gap = desktop->taskbar_button_gap;
    out->taskbar_button_padding_x = desktop->taskbar_button_padding_x;
    out->tray_cell_width = taskbar_height;
    out->clock_min_width = desktop->clock_min_width;
    out->clock_margin_right = desktop->clock_margin_right;
    out->clock_label_width = clock_label_width;
    out->start_orb = (rmgui_rect_t){
        desktop->start_orb_left, desktop->start_orb_top,
        desktop->start_orb_width, desktop->start_orb_height};
    out->cursor_width = cursor_width;
    out->cursor_height = cursor_height;
}

int rmgui_window_frame_arrange(const rmgui_style_resolved_t *rs,
                               rmgui_rect_t frame, int title_label_w,
                               unsigned flags, int maximized,
                               rmgui_window_frame_window_t *out)
{
    rmgui_window_frame_metrics_t m;
    rmgui_window_frame_window_decl_t wd;
    rmgui_window_frame_window_t window;

    if (rs == NULL || out == NULL || flags > RMGUI_WINDOW_FRAME_FLAGS_ALL ||
        maximized < 0 || maximized > 1)
        return -1;
    style_metrics(rs, &m);
    memset(&wd, 0, sizeof wd);
    wd.frame = frame;
    wd.title_label_w = title_label_w;
    wd.kind = RMGUI_WINDOW_FRAME_KIND_STANDARD;
    wd.flags = (uint8_t)flags;
    wd.maximized = (uint8_t)maximized;
    if (!window_metrics_valid(&m) || arrange_window(&m, &wd, &window) != 0)
        return -1;
    *out = window;
    return 0;
}

static int64_t max3(int64_t a, int64_t b, int64_t c)
{
    int64_t m = a > b ? a : b;
    return m > c ? m : c;
}

rmgui_size_t rmgui_window_frame_measure(const rmgui_style_resolved_t *rs,
                                        int title_label_w,
                                        rmgui_size_t content_min, unsigned flags)
{
    rmgui_size_t size = {0, 0};
    rmgui_window_frame_metrics_t m;
    int64_t label = title_label_w > 0 ? title_label_w : 0;
    int64_t content_w = content_min.w > 0 ? content_min.w : 0;
    int64_t content_h = content_min.h > 0 ? content_min.h : 0;
    int64_t side;
    int64_t w;
    int64_t h;

    if (rs == NULL || (flags & ~RMGUI_WINDOW_FRAME_FLAGS_ALL))
        return size;
    style_metrics(rs, &m);
    if (!window_metrics_valid(&m))
        return size;
    side = controls_w(&m, flags) > m.border_width ? controls_w(&m, flags) : m.border_width;
    w = max3(content_w + 2 * (int64_t)m.border_width, label + 2 * side,
             2 * (int64_t)m.inner_border_inset);
    h = max3(content_h + m.content_top + m.border_width,
             (int64_t)m.title_button_top + m.title_button_height,
             2 * (int64_t)m.inner_border_inset);
    {
        unsigned bit;
        for (bit = 1; bit <= RMGUI_WINDOW_FRAME_MAXIMIZABLE; bit <<= 1) {
            int ch = control_size(&m, bit);
            if ((flags & bit) && bit != RMGUI_WINDOW_FRAME_RESIZABLE &&
                h < (int64_t)m.title_button_top + (ch ? ch : m.title_button_height))
                h = (int64_t)m.title_button_top + (ch ? ch : m.title_button_height);
        }
    }
    size.w = w > INT_MAX ? INT_MAX : (int)w;
    size.h = h > INT_MAX ? INT_MAX : (int)h;
    return size;
}

/* ------------------------------------------------------------ painter */

static int clamp_int(int64_t n)
{
    return n < INT_MIN ? INT_MIN : n > INT_MAX ? INT_MAX : (int)n;
}

static rmgui_color_t opaque(rmgui_color_t color)
{
    color.a = 255;
    return color;
}

/* One-pixel outline of `r` with rmgui_draw_rect's edge ownership; `tl`
 * paints the top and left edges, `br` the bottom and right. */
static void stroke_rect(rmgui_target_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                        rmgui_color_t tl, rmgui_color_t br)
{
    if (r.w <= 0 || r.h <= 0)
        return;
    rmgui__paint_rule_to(fb, r.x, r.y, r.w, 1, clip, tl);
    if (r.h > 1)
        rmgui__paint_rule_to(fb, r.x, r.y + r.h - 1, r.w, 1, clip, br);
    if (r.h > 2) {
        rmgui__paint_rule_to(fb, r.x, r.y + 1, 1, r.h - 2, clip, tl);
        if (r.w > 1)
            rmgui__paint_rule_to(fb, r.x + r.w - 1, r.y + 1, 1, r.h - 2, clip, br);
    }
}

/* Integer Bresenham from (x0, y0) to (x1, y1), endpoints inclusive, writing
 * only pixels inside `clip`. The loop runs max(|dx|, |dy|) + 1 times. */
static void clipped_line(rmgui_target_t *fb, int x0, int y0, int x1, int y1,
                         rmgui_rect_t clip, rmgui_color_t color)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx - dy;

    for (;;) {
        int e2 = 2 * err;
        if (contains(clip, x0, y0))
            rmgui_draw_pixel_to(fb, x0, y0, color);
        if (x0 == x1 && y0 == y1)
            return;
        if (e2 > -dy) {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static void fill_opaque(rmgui_target_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                        rmgui_color_t color)
{
    rmgui_rect_t area = rmgui_rect_intersect(r, clip);
    if (area.w > 0 && area.h > 0)
        rmgui_fb_fill_rect_to(fb, area, opaque(color));
}

/* The title gradient with its stops anchored to the title's own top row,
 * however much of it `clip` removes. */
static void paint_title_bar(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                            rmgui_rect_t title, rmgui_rect_t clip)
{
    rmgui_rect_t band = rmgui_rect_intersect(title, clip);
    rmgui_draw_vgrad_stop_t stops[3];
    int skip;

    if (band.w <= 0 || band.h <= 0)
        return;
    skip = band.y - title.y;
    stops[0] = (rmgui_draw_vgrad_stop_t){0 - skip, rs->title_highlight};
    stops[1] = (rmgui_draw_vgrad_stop_t){1 - skip, rs->title_top};
    stops[2] = (rmgui_draw_vgrad_stop_t){title.h - 1 - skip, rs->title_bottom};
    rmgui_draw_vgrad_to(fb, band, stops, 3);
}

/* A cut title still uses the whole text run so glyphs can overhang the cut.
 * Preparation stages the same run and the literal suffix, without commands. */
static int fitted_text_to(rmgui_target_t *fb, rmgui_font_t *font, int x, int y,
                          const char *text, int font_px, int width,
                          rmgui_rect_t ink, rmgui_color_t color, int prepare)
{
    size_t length = strlen(text);
    int prefix_w = 0, dots = 0;
    rmgui_rect_t cut = ink;

    if (ink.w <= 0 || ink.h <= 0)
        return 0;
    if (width < 0)
        width = 0;
    if (rmgui_font_fit(font, text, length, font_px, width) != length) {
        int dots_w = rmgui_font_measure(font, ELLIPSIS, sizeof ELLIPSIS - 1u, font_px);
        size_t take = rmgui_font_fit(font, text, length, font_px,
                                    width > dots_w ? width - dots_w : 0);
        prefix_w = rmgui_font_measure(font, text, take, font_px);
        if ((int64_t)x + prefix_w < (int64_t)cut.x + cut.w)
            cut.w = (int)((int64_t)x + prefix_w - cut.x);
        dots = dots_w <= width;
    }
    if (prepare) {
        if (cut.w > 0 && rmgui_font_prepare_to(font, fb, text, length, font_px) != 0)
            return -1;
        return dots ? rmgui_font_prepare_to(font, fb, ELLIPSIS, sizeof ELLIPSIS - 1u, font_px) : 0;
    }
    if (cut.w > 0)
        rmgui_font_draw_to(font, fb, cut, x, y, text, length, font_px, color);
    if (dots)
        rmgui_font_draw_to(font, fb, ink, x + prefix_w, y, ELLIPSIS,
                        sizeof ELLIPSIS - 1u, font_px, color);
    return 0;
}

/* A control: opaque face, raised bevel around the whole button. */
static void paint_control(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                          rmgui_rect_t button, rmgui_rect_t face,
                          rmgui_rect_t clip)
{
    fill_opaque(fb, face, clip, rs->title_button);
    stroke_rect(fb, button, clip, opaque(rs->bevel_light),
                opaque(rs->bevel_dark));
}

static int skin(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                rmgui_skin_part_t part, unsigned states, rmgui_rect_t rect,
                rmgui_rect_t clip)
{
    return rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_WINDOW, part,
                           (rmgui_style_states_t)states, rect, clip,
                           rs->skin_origin_x, rs->skin_origin_y);
}

static void paint_caption_control(rmgui_target_t *fb,
    const rmgui_style_resolved_t *rs, const rmgui_window_frame_window_t *w,
    const rmgui_window_frame_t *self, int control, rmgui_rect_t button,
    rmgui_rect_t face, rmgui_skin_part_t part, rmgui_skin_part_t glyph,
    rmgui_rect_t clip)
{
    rmgui_style_resolved_t paint = *rs;
    unsigned states = rs->states & ~(RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED);
    rmgui_color_t ink = opaque(rs->text);
    if (is_empty(button))
        return;
    if (self) {
        states |= self->states & RMGUI_STYLE_STATE_DISABLED;
        if (self->hover == control)
            states |= RMGUI_STYLE_STATE_HOVER;
        if (self->pressed == control && self->hover == control && self->capture)
            states |= RMGUI_STYLE_STATE_PRESSED;
    }
    if ((control == RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE ||
         control == RMGUI_WINDOW_FRAME_CONTROL_RESTORE) &&
        !(w->flags & RMGUI_WINDOW_FRAME_RESIZABLE))
        states |= RMGUI_STYLE_STATE_DISABLED;
    if (states & (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED))
        states &= ~(RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED);
    paint.title_button = states & RMGUI_STYLE_STATE_DISABLED ? rs->title_button_disabled :
        states & RMGUI_STYLE_STATE_PRESSED ? rs->title_button_pressed :
        states & RMGUI_STYLE_STATE_HOVER ? rs->title_button_hover :
        states & RMGUI_STYLE_STATE_INACTIVE ? rs->title_button_inactive : rs->title_button;
    if (skin(fb, rs, part, states, button, clip) != 1)
        paint_control(fb, &paint, button, face, clip);
    if (rs->glyph_hover_only && !(rs->states & RMGUI_STYLE_STATE_FOCUSED) &&
        !(self && self->group_hover))
        return;
    if (rs->glyph_hover_only && self && self->group_hover) {
        states |= RMGUI_STYLE_STATE_HOVER;
        states &= ~(RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED);
    }
    if (skin(fb, rs, glyph, states, button, clip) == 1)
        return;
    if (control == RMGUI_WINDOW_FRAME_CONTROL_CLOSE) {
        clipped_line(fb, button.x + button.w / 4, button.y + button.h / 4,
                     button.x + 3 * button.w / 4, button.y + 3 * button.h / 4, clip, ink);
        clipped_line(fb, button.x + 3 * button.w / 4, button.y + button.h / 4,
                     button.x + button.w / 4, button.y + 3 * button.h / 4, clip, ink);
    } else if (control == RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE) {
        clipped_line(fb, face.x + face.w / 4, face.y + 3 * face.h / 4,
                     face.x + 3 * face.w / 4, face.y + 3 * face.h / 4, clip, ink);
    } else {
        rmgui_rect_t outline = {button.x + button.w / 4, button.y + button.h / 4,
                               button.w / 2 + 1, button.h / 2 + 1};
        if (control == RMGUI_WINDOW_FRAME_CONTROL_RESTORE) {
            outline.w -= 2;
            outline.h -= 2;
            outline.x += 2;
            stroke_rect(fb, outline, clip, ink, ink);
            outline.x -= 2;
            outline.y += 2;
        }
        stroke_rect(fb, outline, clip, ink, ink);
    }
}

/* The frame band: FACE art or the procedural outlines, then the title bar. */
static void paint_band(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                       rmgui_rect_t frame, rmgui_rect_t frame_inner,
                       rmgui_rect_t title, rmgui_rect_t bound)
{
    int width = rs->frame_stroke_width > 0 ? rs->frame_stroke_width : 1, i;
    if (is_empty(bound))
        return;
    if (skin(fb, rs, RMGUI_SKIN_PART_FACE, rs->states, frame, bound) != 1) {
        for (i = 0; i < width && 2 * (int64_t)i < frame.w &&
                    2 * (int64_t)i < frame.h; ++i) {
            rmgui_rect_t r = frame;
            r.x += i; r.y += i; r.w -= 2 * i; r.h -= 2 * i;
            stroke_rect(fb, r, bound, opaque(rs->border), opaque(rs->border));
            r = frame_inner;
            if (2 * (int64_t)i < r.w && 2 * (int64_t)i < r.h) {
                r.x += i; r.y += i; r.w -= 2 * i; r.h -= 2 * i;
                stroke_rect(fb, r, bound, opaque(rs->inner_border), opaque(rs->inner_border));
            }
        }
    }
    if (skin(fb, rs, RMGUI_SKIN_PART_TITLE, rs->states, title, bound) != 1)
        paint_title_bar(fb, rs, title, bound);
}

/* ------------------------------------------------------------ opening */

/* Band pixels a corner joint reaches beyond a content edge, and the joint
 * pixels one composited tile holds. */
#define JOINT_BAND_MAX 64
#define JOINT_TILE_PIXELS 4096

/*
 * The frame around one content corner of a rounded opening. sx and sy are
 * -1 for a left or top corner, +1 for a right or bottom one; edge_x and
 * edge_y are the content edges the corner joins; rect spans `radius` px of
 * content each way plus the bands the joint re-lays.
 *
 * A bottom joint re-lays the band beside the content's vertical edge (`side`
 * px deep) and the band below it (`cap` px) out to the frame's edges, where
 * it closes on an arc of radius `outer` (the face's corner_radius) when one
 * is set. A top joint re-lays only the `cap` rows of title bar above the
 * content corner: the side band runs on straight past the title bar, so its
 * edge meets the opening's arc where the arc meets the side, and side is 0.
 * side_band and cap_band hold the bands as the straight frame paints them,
 * premultiplied, listed outward from the content.
 */
typedef struct {
    rmgui_rect_t rect;
    int sx, sy, radius, side, cap, outer;
    int64_t edge_x, edge_y;
    uint8_t side_band[JOINT_BAND_MAX * 4], cap_band[JOINT_BAND_MAX * 4];
} joint_t;

static int band_depth(int64_t depth)
{
    return depth < 0 ? 0 : depth > JOINT_BAND_MAX ? JOINT_BAND_MAX : (int)depth;
}

/* Corner `corner` (0 top left, then clockwise) of an arranged window, without
 * its bands; 0 when the opening is square. */
static int joint_geometry(const rmgui_style_resolved_t *rs,
                          const rmgui_window_frame_window_t *w, int corner,
                          joint_t *j)
{
    const rmgui_rect_t f = w->frame, c = w->content;
    const int64_t left = (int64_t)c.x - f.x, top = (int64_t)c.y - f.y;
    const int64_t right = (int64_t)f.x + f.w - c.x - c.w;
    const int64_t bottom = (int64_t)f.y + f.h - c.y - c.h;
    int64_t beside;
    if (w->opening_radius <= 0 || is_empty(c))
        return 0;
    j->radius = w->opening_radius;
    j->sx = corner == 1 || corner == 2 ? 1 : -1;
    j->sy = corner >= 2 ? 1 : -1;
    beside = j->sx < 0 ? left : right;
    j->side = j->sy > 0 ? band_depth(beside) : 0;
    j->cap = band_depth(j->sy > 0 ? bottom : top < j->radius ? top : j->radius);
    j->edge_x = j->sx < 0 ? c.x : (int64_t)c.x + c.w;
    j->edge_y = j->sy < 0 ? c.y : (int64_t)c.y + c.h;
    j->rect.x = (int)(j->sx < 0 ? j->edge_x - j->side : j->edge_x - j->radius);
    j->rect.y = (int)(j->sy < 0 ? j->edge_y - j->cap : j->edge_y - j->radius);
    j->rect.w = j->side + j->radius;
    j->rect.h = j->cap + j->radius;
    j->outer = 0;
    if (j->sy > 0 && j->side == beside && j->cap == bottom && rs->corner_radius > 0) {
        int limit = (j->side < j->cap ? j->side : j->cap) + j->radius;
        j->outer = rs->corner_radius < limit ? rs->corner_radius : limit;
    }
    return 1;
}

static rmgui_rect_t moved(rmgui_rect_t r, int64_t x, int64_t y)
{
    r.x = clamp_int((int64_t)r.x - x);
    r.y = clamp_int((int64_t)r.y - y);
    return r;
}

/* The band as the frame paints it onto transparent pixels over the
 * width x height device rect at (x, y): premultiplied, as every band paint
 * blends over its destination. */
static void sample_band(const rmgui_style_resolved_t *rs,
                        const rmgui_window_frame_window_t *w, int64_t x,
                        int64_t y, int width, int height, uint8_t *pixels)
{
    rmgui_style_resolved_t shifted = *rs;
    rmgui_fb_t fb = {width, height, pixels};
    rmgui_target_t target = rmgui_target_cpu(&fb);
    memset(pixels, 0, (size_t)width * (size_t)height * 4u);
    shifted.skin_origin_x = clamp_int((int64_t)rs->skin_origin_x - x);
    shifted.skin_origin_y = clamp_int((int64_t)rs->skin_origin_y - y);
    paint_band(&target, &shifted, moved(w->frame, x, y), moved(w->frame_inner, x, y),
               moved(w->title, x, y), (rmgui_rect_t){0, 0, width, height});
}

/* Joint j's bands: the side along the first row past the opening's arc,
 * the cap along the first column past it. */
static void sample_joint(const rmgui_style_resolved_t *rs,
                         const rmgui_window_frame_window_t *w, joint_t *j)
{
    const rmgui_rect_t c = w->content;
    const int64_t row = j->sy < 0 ? (int64_t)c.y + j->radius :
                        (int64_t)c.y + c.h - 1 - j->radius;
    const int64_t column = j->sx < 0 ? (int64_t)c.x + j->radius :
                           (int64_t)c.x + c.w - 1 - j->radius;
    uint8_t strip[JOINT_BAND_MAX * 4];
    int k;
    if (j->side != 0) {
        sample_band(rs, w, j->sx < 0 ? j->edge_x - j->side : j->edge_x, row,
                    j->side, 1, strip);
        for (k = 0; k < j->side; ++k)
            memcpy(j->side_band + 4 * k, strip + 4 * (j->sx < 0 ? j->side - 1 - k : k), 4);
    }
    if (j->cap != 0) {
        sample_band(rs, w, column, j->sy < 0 ? j->edge_y - j->cap : j->edge_y,
                    1, j->cap, strip);
        for (k = 0; k < j->cap; ++k)
            memcpy(j->cap_band + 4 * k, strip + 4 * (j->sy < 0 ? j->cap - 1 - k : k), 4);
    }
}

/* The band colour `depth` (Q8) px out from the content, pixel centres at
 * k + 1/2 interpolated: premultiplied channels in 1/256 units. */
static void band_at(const uint8_t *band, int count, int64_t depth, uint32_t out[4])
{
    int64_t t = depth - COVER_Q8_ONE / 2, i = t > 0 ? t / COVER_Q8_ONE : 0;
    uint32_t f = t > 0 ? (uint32_t)(t % COVER_Q8_ONE) : 0;
    if (count == 0) {
        out[0] = out[1] = out[2] = out[3] = 0;
        return;
    }
    if (i >= count - 1) {
        i = count - 1;
        f = 0;
    }
    for (int c = 0; c < 4; ++c)
        out[c] = band[4 * i + c] * (COVER_Q8_ONE - f) +
                 (f ? band[4 * (i + 1) + c] * f : 0u);
}

/* Samples of pixel column x on one sample row whose Q8 x is in [lo, hi]. */
static int samples_between(int64_t x, int64_t lo, int64_t hi)
{
    const int64_t first_x = x * COVER_Q8_ONE + COVER_STEP / 2;
    int64_t first = ceil_div(lo - first_x, COVER_STEP);
    int64_t last = floor_div(hi - first_x, COVER_STEP);
    if (first < 0)
        first = 0;
    if (last > COVER_SUB - 1)
        last = COVER_SUB - 1;
    return last < first ? 0 : (int)(last - first + 1);
}

/*
 * Row y of joint j over columns [x0, x0 + width) as straight RGBA. A pixel's
 * colour is the bands at its depth: the distance from the opening's arc,
 * stretched so the bands' outer edge lands on the joint's outer edge, which
 * is exact where the joint meets the straight band. A bottom joint mixes
 * side and cap by how near the pixel lies to the joint's side boundaries
 * (the straight side and the frame's side edge) against its cap boundaries,
 * so each edge keeps its own band. Coverage is draw.h's sample count: c of
 * the content's rounded rect, rmgui_fb_composite_to's rounded mask, and that
 * of the outer arc. The frame pass (`opening` 0) paints every pixel c leaves
 * partly uncovered whole, under any content composited through that mask;
 * the pass over content takes 256 - c.
 */
static void joint_row(const joint_t *j, int y, int x0, int width, int opening,
                      uint8_t *out)
{
    const int64_t one = COVER_Q8_ONE, far = (int64_t)1 << 50;
    const int64_t radius = (int64_t)j->radius * one, outer_r = (int64_t)j->outer * one;
    const int64_t arc_x = (j->edge_x - (int64_t)j->sx * j->radius) * one;
    const int64_t arc_y = (j->edge_y - (int64_t)j->sy * j->radius) * one;
    const int64_t corner_x = (j->edge_x + (int64_t)j->sx * (j->side - j->outer)) * one;
    const int64_t corner_y = (j->edge_y + (int64_t)j->sy * (j->cap - j->outer)) * one;
    const int64_t ly = (int64_t)j->sy * ((int64_t)y * one + one / 2 - j->edge_y * one);
    int64_t inner_h[COVER_SUB], outer_h[COVER_SUB];
    for (int s = 0; s < COVER_SUB; ++s) {
        int64_t sy = cover_sample_y(y, s), dy = sy - arc_y;
        inner_h[s] = dy > -radius && dy < radius ?
            isqrt_bounded(radius * radius - dy * dy - 1, (int)radius) : -1;
        dy = sy - corner_y;
        outer_h[s] = j->outer == 0 || j->sy * dy <= 0 ? far :
            dy > -outer_r && dy < outer_r ?
            isqrt_bounded(outer_r * outer_r - dy * dy - 1, (int)outer_r) : -1;
    }
    for (int i = 0; i < width; ++i, out += 4) {
        const int64_t x = (int64_t)x0 + i;
        const int64_t lx = (int64_t)j->sx * (x * one + one / 2 - j->edge_x * one);
        const int64_t ax = lx + radius, ay = ly + radius;
        int64_t inner, outer, across, span, side_depth, cap_depth, weight = one;
        uint32_t side[4], cap[4], mix[4];
        int covered = 0, inside = 0, cover;
        for (int s = 0; s < COVER_SUB; ++s) {
            if (inner_h[s] >= 0)
                covered += samples_between(x, arc_x - inner_h[s], arc_x + inner_h[s]);
            inside += j->sx < 0 ? samples_between(x, corner_x - outer_h[s], far) :
                                  samples_between(x, -far, corner_x + outer_h[s]);
        }
        cover = opening ? COVER_FULL - covered : covered == COVER_FULL ? 0 : COVER_FULL;
        memset(out, 0, 4);
        if (cover == 0 || inside == 0)
            continue;
        inner = isqrt_bounded(ax * ax + ay * ay, (int)(ax + ay)) - radius;
        across = (int64_t)j->cap * one - ly;
        outer = j->side != 0 && (int64_t)j->side * one - lx < across ?
                (int64_t)j->side * one - lx : across;
        if (j->outer != 0) {
            const int64_t ux = lx - (int64_t)(j->side - j->outer) * one;
            const int64_t uy = ly - (int64_t)(j->cap - j->outer) * one;
            if (ux > 0 && uy > 0)
                outer = outer_r - isqrt_bounded(ux * ux + uy * uy, (int)(ux + uy));
        }
        if (inner < 0)
            inner = 0;
        if (outer < 0)
            outer = 0;
        span = inner + outer;
        side_depth = span ? (int64_t)j->side * one * inner / span : 0;
        cap_depth = span ? (int64_t)j->cap * one * inner / span : 0;
        if (j->side != 0) {
            int64_t near_side = (int64_t)j->side * one - lx, near_cap = ax;
            if (ay < near_side)
                near_side = ay;
            if (across < near_cap)
                near_cap = across;
            if (near_side < 0)
                near_side = 0;
            if (near_cap < 0)
                near_cap = 0;
            weight = near_side + near_cap ? near_side * one / (near_side + near_cap) : one / 2;
        }
        band_at(j->side_band, j->side, side_depth, side);
        band_at(j->cap_band, j->cap, cap_depth, cap);
        for (int c = 0; c < 4; ++c)
            mix[c] = (side[c] * (uint32_t)(one - weight) + cap[c] * (uint32_t)weight) >> 8;
        if (mix[3] == 0)
            continue;
        out[3] = (uint8_t)(((uint64_t)mix[3] * (uint64_t)(cover * inside) +
                            ((uint64_t)1 << 23)) >> 24);
        if (out[3] == 0)
            continue;
        for (int c = 0; c < 3; ++c) {
            uint32_t v = (mix[c] * 255u + mix[3] / 2) / mix[3];
            out[c] = (uint8_t)(v > 255 ? 255 : v);
        }
    }
}

/* Composites joint j inside clip, a tile of whole rows at a time. */
static void paint_joint(rmgui_target_t *fb, const joint_t *j, rmgui_rect_t clip,
                        int opening)
{
    static const rmgui_color_t plain = {255, 255, 255, 255};
    uint8_t pixels[JOINT_TILE_PIXELS * 4];
    const rmgui_rect_t area = rmgui_rect_intersect(j->rect, clip);
    const int64_t end = (int64_t)area.y + area.h;
    int rows;
    if (is_empty(area))
        return;
    rows = JOINT_TILE_PIXELS / area.w;
    for (int64_t y = area.y; y < end; y += rows) {
        const int height = end - y < rows ? (int)(end - y) : rows;
        const rmgui_fb_t tile = {area.w, height, pixels};
        const rmgui_rect_t at = {area.x, (int)y, area.w, height};
        int painted = 0;
        for (int row = 0; row < height; ++row)
            joint_row(j, (int)y + row, area.x, area.w, opening,
                      pixels + (size_t)row * (size_t)area.w * 4u);
        for (size_t p = 0; p < (size_t)area.w * (size_t)height && !painted; ++p)
            painted = pixels[4 * p + 3] != 0;
        if (painted)
            rmgui__fb_composite_snapshot_to(fb, &tile, (rmgui_rect_t){0, 0, area.w, height},
                at, at, at, 0, NULL, at, 1, plain);
    }
}

/* The band inside bound less the joints: horizontal slabs between joint
 * edges, each painted around the joints that span it. */
static void paint_band_around(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                              const rmgui_window_frame_window_t *w,
                              const joint_t *joints, int count, rmgui_rect_t bound)
{
    const int64_t top = bound.y, bottom = (int64_t)bound.y + bound.h;
    const int64_t right = (int64_t)bound.x + bound.w;
    int64_t edges[2 + 2 * 4];
    int n = 0;
    edges[n++] = top;
    edges[n++] = bottom;
    for (int i = 0; i < count; ++i) {
        const int64_t a = joints[i].rect.y, b = (int64_t)joints[i].rect.y + joints[i].rect.h;
        edges[n++] = a < top ? top : a > bottom ? bottom : a;
        edges[n++] = b < top ? top : b > bottom ? bottom : b;
    }
    for (int i = 1; i < n; ++i)
        for (int k = i; k > 0 && edges[k - 1] > edges[k]; --k) {
            const int64_t t = edges[k];
            edges[k] = edges[k - 1];
            edges[k - 1] = t;
        }
    for (int i = 0; i + 1 < n; ++i) {
        const int64_t y0 = edges[i], y1 = edges[i + 1];
        int64_t x = bound.x, cuts[4][2];
        int m = 0;
        if (y1 <= y0)
            continue;
        for (int k = 0; k < count; ++k) {
            const rmgui_rect_t r = joints[k].rect;
            if (r.y <= y0 && (int64_t)r.y + r.h >= y1) {
                int at = m++;
                for (; at > 0 && cuts[at - 1][0] > r.x; --at) {
                    cuts[at][0] = cuts[at - 1][0];
                    cuts[at][1] = cuts[at - 1][1];
                }
                cuts[at][0] = r.x;
                cuts[at][1] = (int64_t)r.x + r.w;
            }
        }
        for (int k = 0; k <= m; ++k) {
            const int64_t stop = k < m ? cuts[k][0] : right;
            if (stop > x)
                paint_band(fb, rs, w->frame, w->frame_inner, w->title,
                           (rmgui_rect_t){(int)x, (int)y0, (int)(stop - x), (int)(y1 - y0)});
            if (k < m && cuts[k][1] > x)
                x = cuts[k][1];
        }
    }
}

void rmgui_window_frame_paint_to(rmgui_target_t *fb, rmgui_font_t *font,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_window_frame_window_t *window,
                              rmgui_rect_t clip, const char *title,
                              const rmgui_window_frame_t *self)
{
    joint_t joints[4];
    rmgui_rect_t bound, ink;
    int count = 0, i;
    if (fb == NULL || rs == NULL || window == NULL || window->card_radius != 0)
        return;
    bound = rmgui_rect_intersect(window->frame, clip);
    if (is_empty(bound))
        return;
    for (i = 0; i < 4; ++i)
        if (joint_geometry(rs, window, i, &joints[count]) &&
            !is_empty(rmgui_rect_intersect(joints[count].rect, bound)))
            ++count;
    paint_band_around(fb, rs, window, joints, count, bound);
    for (i = 0; i < count; ++i) {
        sample_joint(rs, window, &joints[i]);
        paint_joint(fb, &joints[i], bound, 0);
    }
    ink = rmgui_rect_intersect(title_interval(window), bound);
    if (font && title)
        (void)fitted_text_to(fb, font, window->title_label.x, window->title_label.y,
            title, rs->font_px, window->title_label.w, ink, rmgui__skin_title_ink(rs), 0);
    paint_caption_control(fb, rs, window, self, RMGUI_WINDOW_FRAME_CONTROL_CLOSE,
        window->close_button, window->close_face, RMGUI_SKIN_PART_CLOSE,
        RMGUI_SKIN_PART_CLOSE_GLYPH, bound);
    paint_caption_control(fb, rs, window, self, RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE,
        window->minimize_button, window->minimize_face, RMGUI_SKIN_PART_MINIMIZE,
        RMGUI_SKIN_PART_MINIMIZE_GLYPH, bound);
    paint_caption_control(fb, rs, window, self, window->maximized ?
        RMGUI_WINDOW_FRAME_CONTROL_RESTORE : RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE,
        window->maximize_button, window->maximize_face,
        window->maximized ? RMGUI_SKIN_PART_RESTORE : RMGUI_SKIN_PART_MAXIMIZE,
        window->maximized ? RMGUI_SKIN_PART_RESTORE_GLYPH : RMGUI_SKIN_PART_MAXIMIZE_GLYPH, bound);
}

void rmgui_window_frame_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_window_frame_window_t *window,
                              rmgui_rect_t clip, const char *title,
                              const rmgui_window_frame_t *self)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_window_frame_paint_to(&target, font, rs, window, clip, title, self);
}

int rmgui_window_frame_prepare(const rmgui_ui_t *ui, const rmgui_window_frame_view_t *frame,
                                const rmgui_window_frame_window_t *window)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || frame == NULL || window == NULL ||
        window->card_radius != 0)
        return -1;
    if (ui->target->kind == RMGUI_TARGET_CPU || ui->font == NULL ||
        frame->title == NULL || frame->title[0] == '\0')
        return 0;
    if (rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_WINDOW, frame->state.states, &style) != 0)
        return -1;
    rmgui_rect_t ink = rmgui_rect_intersect(title_interval(window), window->frame);
    return fitted_text_to(ui->target, ui->font, window->title_label.x, window->title_label.y,
        frame->title, style.font_px, window->title_label.w, ink, style.text, 1);
}

int rmgui_window_frame_draw(const rmgui_ui_t *ui, const rmgui_window_frame_view_t *frame,
                             const rmgui_window_frame_window_t *window)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || frame == NULL || window == NULL ||
        window->card_radius != 0 ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_WINDOW, frame->state.states, &style) != 0)
        return -1;
    rmgui_window_frame_paint_to(ui->target, ui->font, &style, window, ui->clip,
                              frame->title, &frame->state);
    return 0;
}

void rmgui_window_frame_paint_opening_to(rmgui_target_t *fb,
    const rmgui_style_resolved_t *rs, const rmgui_window_frame_window_t *window,
    rmgui_rect_t clip)
{
    joint_t joint;
    rmgui_rect_t bound;
    if (fb == NULL || rs == NULL || window == NULL || window->card_radius != 0)
        return;
    bound = rmgui_rect_intersect(rmgui_rect_intersect(window->content, window->frame), clip);
    if (is_empty(bound))
        return;
    for (int i = 0; i < 4; ++i)
        if (joint_geometry(rs, window, i, &joint) &&
            !is_empty(rmgui_rect_intersect(joint.rect, bound))) {
            sample_joint(rs, window, &joint);
            paint_joint(fb, &joint, bound, 1);
        }
}

void rmgui_window_frame_paint_opening(rmgui_fb_t *fb,
    const rmgui_style_resolved_t *rs, const rmgui_window_frame_window_t *window,
    rmgui_rect_t clip)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_window_frame_paint_opening_to(&target, rs, window, clip);
}

int rmgui_window_frame_draw_opening(const rmgui_ui_t *ui,
    const rmgui_window_frame_view_t *frame, const rmgui_window_frame_window_t *window)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || frame == NULL || window == NULL ||
        window->card_radius != 0 ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_WINDOW, frame->state.states, &style) != 0)
        return -1;
    rmgui_window_frame_paint_opening_to(ui->target, &style, window, ui->clip);
    return 0;
}

static rmgui_rect_t shadow_silhouette(const rmgui_style_resolved_t *rs,
                                     const rmgui_window_frame_window_t *window)
{
    int64_t left = (int64_t)window->frame.x + rs->shadow_inset + rs->shadow_offset_x;
    int64_t top = (int64_t)window->frame.y + rs->shadow_inset + rs->shadow_offset_y;
    int64_t right = (int64_t)window->frame.x + window->frame.w - rs->shadow_inset + rs->shadow_offset_x;
    int64_t bottom = (int64_t)window->frame.y + window->frame.h - rs->shadow_inset + rs->shadow_offset_y;
    rmgui_rect_t r;
    r.x = clamp_int(left); r.y = clamp_int(top);
    r.w = clamp_int((int64_t)clamp_int(right) - r.x);
    r.h = clamp_int((int64_t)clamp_int(bottom) - r.y);
    return r;
}

rmgui_rect_t rmgui_window_frame_shadow_bounds(const rmgui_style_resolved_t *rs,
    const rmgui_window_frame_window_t *window)
{
    rmgui_rect_t r = {0, 0, 0, 0};
    int64_t right, bottom;
    int blur;
    if (!rs || !window || !rs->shadow.a)
        return r;
    r = shadow_silhouette(rs, window);
    if (is_empty(r))
        return (rmgui_rect_t){0, 0, 0, 0};
    blur = rs->shadow_blur < 0 ? 0 : rs->shadow_blur > 64 ? 64 : rs->shadow_blur;
    right = (int64_t)r.x + r.w + blur;
    bottom = (int64_t)r.y + r.h + blur;
    r.x = clamp_int((int64_t)r.x - blur);
    r.y = clamp_int((int64_t)r.y - blur);
    r.w = clamp_int((int64_t)clamp_int(right) - r.x);
    r.h = clamp_int((int64_t)clamp_int(bottom) - r.y);
    return r;
}

void rmgui_window_frame_paint_shadow_to(rmgui_target_t *fb,
    const rmgui_style_resolved_t *rs, const rmgui_window_frame_window_t *window,
    rmgui_rect_t clip)
{
    rmgui_rect_t r;
    if (!fb || !rs || !window || !rs->shadow.a)
        return;
    if (skin(fb, rs, RMGUI_SKIN_PART_SHADOW, rs->states,
             rmgui_window_frame_shadow_bounds(rs, window), clip))
        return;
    r = shadow_silhouette(rs, window);
    if (is_empty(r))
        return;
    rmgui_draw_frame_shadow_to(fb, r, clip, rs->shadow_radius, rs->shadow_blur, rs->shadow);
}

void rmgui_window_frame_paint_shadow(rmgui_fb_t *fb,
    const rmgui_style_resolved_t *rs, const rmgui_window_frame_window_t *window,
    rmgui_rect_t clip)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_window_frame_paint_shadow_to(&target, rs, window, clip);
}

/* ------------------------------------------------------------ input */

static rmgui_input_result_t result(rmgui_input_result_kind_t kind, int value,
                                   int consumed)
{
    rmgui_input_result_t r = {0};
    r.kind = kind;
    r.value = value;
    r.consumed = (unsigned char)consumed;
    r.captured = 0;
    r.repaint = 0;
    return r;
}

static uint8_t control_at(const rmgui_window_frame_window_t *window, int x,
                          int y)
{
    if (contains(window->close_button, x, y))
        return RMGUI_WINDOW_FRAME_CONTROL_CLOSE;
    if (contains(window->minimize_button, x, y))
        return RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE;
    if (contains(window->maximize_button, x, y))
        return window->maximized ? RMGUI_WINDOW_FRAME_CONTROL_RESTORE :
                                   RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE;
    return RMGUI_WINDOW_FRAME_CONTROL_NONE;
}

rmgui_input_result_t rmgui_window_frame_activate(const rmgui_window_frame_t *self,
    const rmgui_window_frame_window_t *window, rmgui_window_frame_control_t control)
{
    rmgui_rect_t button;
    int disabled;
    if (!self || !window)
        return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    switch (control) {
    case RMGUI_WINDOW_FRAME_CONTROL_CLOSE: button = window->close_button; break;
    case RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE: button = window->minimize_button; break;
    case RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE:
    case RMGUI_WINDOW_FRAME_CONTROL_RESTORE:
        if (control == RMGUI_WINDOW_FRAME_CONTROL_RESTORE && !window->maximized)
            return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
        button = window->maximize_button;
        control = window->maximized ? RMGUI_WINDOW_FRAME_CONTROL_RESTORE : RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE;
        break;
    default: return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    }
    if (is_empty(button))
        return result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    disabled = (self->states & RMGUI_STYLE_STATE_DISABLED) != 0;
    if ((control == RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE ||
         control == RMGUI_WINDOW_FRAME_CONTROL_RESTORE) &&
        !(window->flags & RMGUI_WINDOW_FRAME_RESIZABLE))
        disabled = 1;
    return result(disabled ? RMGUI_INPUT_RESULT_REFUSED : RMGUI_INPUT_RESULT_ACTION,
                  disabled ? 0 : (int)control, 1);
}

static rmgui_input_result_t pointer(rmgui_window_frame_t *self,
                                    const rmgui_window_frame_window_t *window,
                                    const rmgui_input_t *in, int enabled)
{
    int x = in->u.pointer.x;
    int y = in->u.pointer.y;
    int inside = contains(window->frame, x, y);
    uint8_t pressed = self->pressed;
    rmgui_input_result_t r = result(RMGUI_INPUT_RESULT_NONE, 0,
                                    inside || self->capture);

    self->hover = inside ? control_at(window, x, y)
                         : (uint8_t)RMGUI_WINDOW_FRAME_CONTROL_NONE;
    self->group_hover = (uint8_t)contains(window->control_group, x, y);
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && inside) {
        rmgui_input_result_t activation = rmgui_window_frame_activate(
            self, window, (rmgui_window_frame_control_t)self->hover);
        if (enabled && activation.kind != RMGUI_INPUT_RESULT_REFUSED) {
            self->capture = 1;
            self->pressed = self->hover;
        } else {
            r.kind = RMGUI_INPUT_RESULT_REFUSED;
        }
    } else if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE && self->capture) {
        self->capture = 0;
        self->pressed = RMGUI_WINDOW_FRAME_CONTROL_NONE;
        if (pressed != RMGUI_WINDOW_FRAME_CONTROL_NONE && self->hover == pressed)
            r = rmgui_window_frame_activate(self, window,
                (rmgui_window_frame_control_t)pressed);
        r.consumed = 1;
    }
    self->states &= (uint8_t)~POINTER_STATES;
    if (inside) {
        self->states |= RMGUI_STYLE_STATE_HOVER;
        if (self->capture)
            self->states |= RMGUI_STYLE_STATE_PRESSED;
    }
    return r;
}

rmgui_input_result_t rmgui_window_frame_input(
    rmgui_window_frame_t *self, const rmgui_window_frame_window_t *window,
    const rmgui_input_t *in)
{
    rmgui_input_result_t r = result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    rmgui_window_frame_t before;
    int enabled;

    if (self == NULL || window == NULL || in == NULL)
        return r;
    before = *self;
    enabled = (self->states & RMGUI_STYLE_STATE_DISABLED) == 0;
    if (!enabled) {
        self->capture = 0;
        self->pressed = RMGUI_WINDOW_FRAME_CONTROL_NONE;
    }
    if (self->pressed != RMGUI_WINDOW_FRAME_CONTROL_NONE &&
        (rmgui_window_frame_activate(self, window,
            (rmgui_window_frame_control_t)self->pressed).kind != RMGUI_INPUT_RESULT_ACTION ||
         (self->pressed == RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE && window->maximized) ||
         (self->pressed == RMGUI_WINDOW_FRAME_CONTROL_RESTORE && !window->maximized))) {
        self->capture = 0;
        self->pressed = RMGUI_WINDOW_FRAME_CONTROL_NONE;
    }
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        r = pointer(self, window, in, enabled);
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        self->hover = self->pressed = RMGUI_WINDOW_FRAME_CONTROL_NONE;
        self->capture = 0;
        self->group_hover = 0;
        self->states &= (uint8_t)~POINTER_STATES;
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
        self->states |= RMGUI_STYLE_STATE_FOCUSED;
        r.consumed = 1;
        break;
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        self->states &= (uint8_t)~RMGUI_STYLE_STATE_FOCUSED;
        r.consumed = 1;
        break;
    case RMGUI_INPUT_KIND_WHEEL:
    case RMGUI_INPUT_KIND_KEY:
    case RMGUI_INPUT_KIND_TEXT:
        break;
    default:
        break;
    }
    r.captured = self->capture;
    r.repaint = memcmp(self, &before, sizeof before) != 0;
    return r;
}

rmgui_input_result_t rmgui_window_frame_event(rmgui_window_frame_view_t *frame,
    const rmgui_window_frame_window_t *window, const rmgui_input_t *event)
{
    return rmgui_window_frame_input(frame != NULL ? &frame->state : NULL, window, event);
}

/* ------------------------------------------------------------ drag */

enum { EDGE_L = 1, EDGE_T = 2, EDGE_R = 4, EDGE_B = 8 };

/* The frame edges a RESIZE_* part moves; 0 for every other part. */
static unsigned part_edges(rmgui_window_frame_part_t part)
{
    switch (part) {
    case RMGUI_WINDOW_FRAME_PART_RESIZE_L: return EDGE_L;
    case RMGUI_WINDOW_FRAME_PART_RESIZE_T: return EDGE_T;
    case RMGUI_WINDOW_FRAME_PART_RESIZE_R: return EDGE_R;
    case RMGUI_WINDOW_FRAME_PART_RESIZE_B: return EDGE_B;
    case RMGUI_WINDOW_FRAME_PART_RESIZE_LT: return EDGE_L | EDGE_T;
    case RMGUI_WINDOW_FRAME_PART_RESIZE_RT: return EDGE_R | EDGE_T;
    case RMGUI_WINDOW_FRAME_PART_RESIZE_LB: return EDGE_L | EDGE_B;
    case RMGUI_WINDOW_FRAME_PART_RESIZE_RB: return EDGE_R | EDGE_B;
    case RMGUI_WINDOW_FRAME_PART_NONE:
    case RMGUI_WINDOW_FRAME_PART_MOVE:
        break;
    }
    return 0;
}

rmgui_window_frame_part_t rmgui_window_frame_part_at(
    const rmgui_window_frame_window_t *window, int x, int y)
{
    if (window == NULL || window->maximized ||
        control_at(window, x, y) != RMGUI_WINDOW_FRAME_CONTROL_NONE)
        return RMGUI_WINDOW_FRAME_PART_NONE;
    if (contains(window->resize_lt, x, y))
        return RMGUI_WINDOW_FRAME_PART_RESIZE_LT;
    if (contains(window->resize_rt, x, y))
        return RMGUI_WINDOW_FRAME_PART_RESIZE_RT;
    if (contains(window->resize_lb, x, y))
        return RMGUI_WINDOW_FRAME_PART_RESIZE_LB;
    if (contains(window->resize_rb, x, y))
        return RMGUI_WINDOW_FRAME_PART_RESIZE_RB;
    if (contains(window->resize_l, x, y))
        return RMGUI_WINDOW_FRAME_PART_RESIZE_L;
    if (contains(window->resize_t, x, y))
        return RMGUI_WINDOW_FRAME_PART_RESIZE_T;
    if (contains(window->resize_r, x, y))
        return RMGUI_WINDOW_FRAME_PART_RESIZE_R;
    if (contains(window->resize_b, x, y))
        return RMGUI_WINDOW_FRAME_PART_RESIZE_B;
    if (contains(window->drag_handle, x, y))
        return RMGUI_WINDOW_FRAME_PART_MOVE;
    return RMGUI_WINDOW_FRAME_PART_NONE;
}

static int64_t clamp(int64_t value, int64_t lo, int64_t hi)
{
    return value < lo ? lo : value > hi ? hi : value;
}

typedef struct {
    int64_t anchor, lo, hi;
} resize_axis_t;

static resize_axis_t resize_axis(int pos, int size, int from_low, int bound,
                                 int span, int min, int max)
{
    int64_t anchor = from_low ? (int64_t)pos + size : pos;
    int64_t available = from_low ? anchor - bound : (int64_t)bound + span - anchor;
    resize_axis_t axis = {anchor, clamp(min, 0, size),
                         available > size ? available : size};

    if (max > 0 && max < axis.hi)
        axis.hi = max > axis.lo ? max : axis.lo;
    return axis;
}

static int64_t snap_size(int64_t size, const resize_axis_t *axis,
                          const int *steps, size_t count)
{
    int64_t best = size, distance = INT64_MAX;

    for (size_t i = 0; steps != NULL && i < count; ++i) {
        int64_t step = steps[i], d;
        if (step < axis->lo || step > axis->hi)
            continue;
        d = step > size ? step - size : size - step;
        if (d < distance || (d == distance && step < best)) {
            best = step;
            distance = d;
        }
    }
    return best;
}

static int gcd(int a, int b)
{
    while (b != 0) {
        int remainder = a % b;
        a = b;
        b = remainder;
    }
    return a;
}

static void fit_aspect(const resize_axis_t *x, const resize_axis_t *y,
                       int64_t *w, int64_t *h, int num, int den, int use_width)
{
    int divisor = gcd(num, den);
    int64_t wu = num / divisor, hu = den / divisor;
    int64_t min_w = (x->lo + wu - 1) / wu, max_w = x->hi / wu;
    int64_t min_h = (y->lo + hu - 1) / hu, max_h = y->hi / hu;
    int64_t lo = min_w > min_h ? min_w : min_h;
    int64_t hi = max_w < max_h ? max_w : max_h;
    int64_t size = use_width ? *w : *h;
    int64_t unit = use_width ? wu : hu;
    int64_t scale;

    if (lo == 0)
        lo = 1;
    if (lo > hi)
        return;
    scale = clamp(size / unit + (size % unit > unit / 2), lo, hi);
    *w = scale * wu;
    *h = scale * hu;
}

/* `pos` on one axis for a `size` long frame kept inside [lo, hi); the low
 * edge wins when the frame is longer than the span. */
static int64_t keep_inside(int64_t pos, int64_t size, int64_t lo, int64_t hi)
{
    if (pos > hi - size)
        pos = hi - size;
    return pos < lo ? lo : pos;
}

int rmgui_window_frame_constrain(
    rmgui_window_frame_part_t part, rmgui_rect_t start,
    const rmgui_window_frame_proposal_t *proposed,
    rmgui_size_t min_size, rmgui_rect_t bounds,
    const rmgui_window_frame_constraints_t *constraints, rmgui_rect_t *out_frame)
{
    unsigned edges = part_edges(part);
    int horizontal = edges & (EDGE_L | EDGE_R), vertical = edges & (EDGE_T | EDGE_B);
    int64_t w = start.w, h = start.h;
    resize_axis_t x = {start.x, 0, 0}, y = {start.y, 0, 0};
    int aspect, use_width = horizontal != 0;

    if (proposed == NULL || out_frame == NULL || start.w < 0 || start.h < 0 ||
        bounds.w <= 0 || bounds.h <= 0)
        return -1;
    if (part == RMGUI_WINDOW_FRAME_PART_MOVE)
        return put_rect(out_frame,
            keep_inside(proposed->x, w, bounds.x, (int64_t)bounds.x + bounds.w),
            keep_inside(proposed->y, h, bounds.y, (int64_t)bounds.y + bounds.h), w, h);
    if (edges == 0)
        return -1;

    aspect = constraints && constraints->aspect_num > 0 && constraints->aspect_den > 0;
    if (horizontal || aspect)
        x = resize_axis(start.x, start.w, edges & EDGE_L, bounds.x, bounds.w,
                        min_size.w, constraints ? constraints->max_size.w : 0);
    if (vertical || aspect)
        y = resize_axis(start.y, start.h, edges & EDGE_T, bounds.y, bounds.h,
                        min_size.h, constraints ? constraints->max_size.h : 0);
    if (horizontal)
        w = clamp(proposed->w, x.lo, x.hi);
    if (vertical)
        h = clamp(proposed->h, y.lo, y.hi);
    if (aspect && horizontal && vertical) {
        int64_t dw = w - start.w, dh = h - start.h;
        use_width = (dw < 0 ? -dw : dw) >= (dh < 0 ? -dh : dh);
    }
    if (constraints && horizontal)
        w = snap_size(w, &x, constraints->width_steps, constraints->width_step_count);
    if (constraints && vertical)
        h = snap_size(h, &y, constraints->height_steps, constraints->height_step_count);
    if (aspect)
        fit_aspect(&x, &y, &w, &h, constraints->aspect_num, constraints->aspect_den,
                   use_width);
    return put_rect(out_frame, x.anchor - ((edges & EDGE_L) ? w : 0),
                    y.anchor - ((edges & EDGE_T) ? h : 0), w, h);
}

static rmgui_rect_t dragged_frame(const rmgui_window_frame_drag_t *d,
                                  const rmgui_window_frame_window_t *window,
                                  rmgui_size_t min_size, rmgui_rect_t bounds,
                                  const rmgui_window_frame_constraints_t *constraints,
                                  int x, int y)
{
    rmgui_window_frame_proposal_t proposed = {d->start.x, d->start.y, d->start.w, d->start.h};
    int64_t dx = (int64_t)x - d->grab_x, dy = (int64_t)y - d->grab_y;
    unsigned edges = part_edges(d->part);
    rmgui_rect_t out;

    if (d->part == RMGUI_WINDOW_FRAME_PART_MOVE) {
        proposed.x += dx;
        proposed.y += dy;
    }
    if (edges & (EDGE_L | EDGE_R))
        proposed.w += (edges & EDGE_L) ? -dx : dx;
    if (edges & (EDGE_T | EDGE_B))
        proposed.h += (edges & EDGE_T) ? -dy : dy;
    if (rmgui_window_frame_constrain(d->part, d->start, &proposed, min_size, bounds,
                                    constraints, &out) != 0)
        return window->frame;
    return out;
}

static int rect_equal(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

rmgui_input_result_t rmgui_window_frame_drag(
    rmgui_window_frame_drag_t *self, const rmgui_window_frame_window_t *window,
    rmgui_size_t min_size, rmgui_rect_t bounds,
    const rmgui_window_frame_constraints_t *constraints,
    const rmgui_input_t *in, rmgui_rect_t *out_frame)
{
    rmgui_input_result_t r = result(RMGUI_INPUT_RESULT_NONE, 0, 0);
    int held;

    if (self == NULL || window == NULL || in == NULL || out_frame == NULL ||
        bounds.w <= 0 || bounds.h <= 0)
        return r;
    held = self->part != RMGUI_WINDOW_FRAME_PART_NONE;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        if (!held) {
            rmgui_window_frame_part_t part = rmgui_window_frame_part_at(
                window, in->u.pointer.x, in->u.pointer.y);
            if (part == RMGUI_WINDOW_FRAME_PART_NONE)
                return r;
            self->part = part;
            self->grab_x = in->u.pointer.x;
            self->grab_y = in->u.pointer.y;
            self->start = window->frame;
        }
        r.consumed = 1;
        break;
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        if (!held)
            return r;
        *out_frame = dragged_frame(self, window, min_size, bounds, constraints,
                                   in->u.pointer.x, in->u.pointer.y);
        if (!rect_equal(*out_frame, window->frame)) {
            r.kind = RMGUI_INPUT_RESULT_CHANGE;
            r.value = (int)self->part;
        }
        if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE)
            self->part = RMGUI_WINDOW_FRAME_PART_NONE;
        r.consumed = 1;
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (!held)
            return r;
        self->part = RMGUI_WINDOW_FRAME_PART_NONE;
        r.consumed = 1;
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
    case RMGUI_INPUT_KIND_FOCUS_OUT:
    case RMGUI_INPUT_KIND_WHEEL:
    case RMGUI_INPUT_KIND_KEY:
    case RMGUI_INPUT_KIND_TEXT:
        return r;
    default:
        return r;
    }
    r.captured = self->part != RMGUI_WINDOW_FRAME_PART_NONE;
    return r;
}
