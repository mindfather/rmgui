/* window_frame.c — window chrome arrangement, measure, painter, control
 * input and move/resize drag, and the desktop chrome catalog. */
#include "window_frame.h"

#include <limits.h>
#include <string.h>

#include "draw.h"
#include "font.h"
#include "paint_internal.h"

#define CARD_RADIUS 12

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

/* Width the two controls and their right margin take from a STANDARD frame. */
static int64_t controls_w(const rmgui_window_frame_metrics_t *m)
{
    return (int64_t)m->title_button_margin_right +
           2 * (int64_t)m->title_button_width + m->title_button_gap;
}

static int window_metrics_valid(const rmgui_window_frame_metrics_t *m)
{
    return m->border_width > 0 && m->inner_border_inset > 0 &&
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
           m->font_height > 0;
}

static int desktop_metrics_valid(const rmgui_window_frame_metrics_t *m)
{
    return m->taskbar_top >= 0 && m->taskbar_height > 0 &&
           m->taskbar_buttons_left >= 0 && m->taskbar_button_gap >= 0 &&
           m->taskbar_button_padding_x >= 0 && m->tray_cell_width >= 0 &&
           m->clock_min_width >= 0 && m->clock_margin_right >= 0 &&
           m->clock_label_width >= 0 && m->cursor_width > 0 &&
           m->cursor_height > 0 && m->start_orb.w >= 0 &&
           m->start_orb.h >= 0 &&
           m->tray_count <= RMGUI_WINDOW_FRAME_MAX_TRAY_CELLS;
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

/* Title label: the declared width centred on the frame, narrowed and shifted
 * to stay inside the title bar left of the minimize control. */
static int place_title_label(const rmgui_window_frame_metrics_t *m,
                             const rmgui_rect_t *f, int title_label_w,
                             rmgui_rect_t *out)
{
    int64_t left = (int64_t)f->x + m->border_width;
    int64_t right = (int64_t)f->x + f->w - m->border_width;
    int64_t controls_left = (int64_t)f->x + f->w - controls_w(m);

    if (controls_left < right)
        right = controls_left;
    return fit_title_label(f, left, right, (int64_t)f->y + m->title_label_top,
                           m->font_height, title_label_w, out);
}

static int is_empty(rmgui_rect_t r)
{
    return r.w <= 0 || r.h <= 0;
}

/* The title label's right limit on an arranged STANDARD window: the leftmost
 * present control's left edge, else the title bar's right edge. */
static int64_t title_limit(const rmgui_window_frame_window_t *w)
{
    int64_t right = (int64_t)w->title.x + w->title.w;

    if (!is_empty(w->close_button) && w->close_button.x < right)
        right = w->close_button.x;
    if (!is_empty(w->minimize_button) && w->minimize_button.x < right)
        right = w->minimize_button.x;
    return right;
}

static int arrange_standard(const rmgui_window_frame_metrics_t *m,
                            const rmgui_window_frame_window_decl_t *wd,
                            rmgui_window_frame_window_t *w)
{
    const rmgui_rect_t *f = &wd->frame;
    int64_t inset = m->inner_border_inset;
    int64_t close_x = (int64_t)f->x + f->w -
                      m->title_button_margin_right - m->title_button_width;
    int64_t minimize_x = close_x - m->title_button_width - m->title_button_gap;
    int64_t control_y = (int64_t)f->y + m->title_button_top;
    int64_t face = m->title_button_bevel_width;

    if ((int64_t)f->w < 2 * (int64_t)m->border_width ||
        (int64_t)f->h < (int64_t)m->content_top + m->border_width ||
        2 * inset > f->w || 2 * inset > f->h || controls_w(m) > f->w ||
        (int64_t)m->title_button_top + m->title_button_height > f->h ||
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
        place_title_label(m, f, wd->title_label_w, &w->title_label) != 0 ||
        put_rect(&w->content, (int64_t)f->x + m->border_width,
                 (int64_t)f->y + m->content_top,
                 (int64_t)f->w - 2 * (int64_t)m->border_width,
                 (int64_t)f->h - m->content_top - m->border_width) != 0 ||
        put_rect(&w->close_button, close_x, control_y, m->title_button_width,
                 m->title_button_height) != 0 ||
        put_rect(&w->close_face, close_x + face, control_y + face,
                 m->title_button_width - 2 * face,
                 m->title_button_height - 2 * face) != 0 ||
        put_rect(&w->minimize_button, minimize_x, control_y,
                 m->title_button_width,
                 m->title_button_height) != 0 ||
        put_rect(&w->minimize_face, minimize_x + face, control_y + face,
                 m->title_button_width - 2 * face,
                 m->title_button_height - 2 * face) != 0)
        return -1;
    w->drag_handle = w->title;
    w->min_frame_w =
        (int)((int64_t)wd->min_content_w + 2 * (int64_t)m->border_width);
    w->min_frame_h =
        (int)((int64_t)wd->min_content_h + m->content_top + m->border_width);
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
        wd->min_content_w < 0 || wd->min_content_h < 0)
        return -1;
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
    return arrange_grips(m, wd->frame, w);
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
    return minimum_total + (int64_t)tabs * m->taskbar_button_gap + group_w;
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
    plan->excess = tab_x + desired_total +
                   (int64_t)d->taskbar_count * m->taskbar_button_gap + group_w -
                   plan->right_edge;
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
            int64_t shrink = (excess + cells_left - 1) / cells_left;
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
                 m->cursor_height) != 0 ||
        plan_taskbar(d, &plan) != 0 ||
        place_taskbar(d, &plan, taskbar.y, out) != 0 ||
        place_tray(d, &plan, taskbar.y, out) != 0)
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
        d->window_count > RMGUI_WINDOW_FRAME_MAX_WINDOWS ||
        d->taskbar_count > d->window_count || d->desktop.w <= 0 ||
        d->desktop.h <= 0 || !window_metrics_valid(&d->metrics) ||
        !desktop_metrics_valid(&d->metrics))
        return -1;
    /* The first pass proves every rect fits, so the storing pass over the
     * same declaration cannot fail and *out is never left partial. */
    if (catalog_pass(d, NULL) != 0)
        return -1;
    memset(out, 0, sizeof *out);
    return catalog_pass(d, out);
}

/* ------------------------------------------------------------ element */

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
                               rmgui_window_frame_window_t *out)
{
    rmgui_window_frame_metrics_t m;
    rmgui_window_frame_window_decl_t wd;
    rmgui_window_frame_window_t window;

    if (rs == NULL || out == NULL)
        return -1;
    style_metrics(rs, &m);
    memset(&wd, 0, sizeof wd);
    wd.frame = frame;
    wd.title_label_w = title_label_w;
    wd.kind = RMGUI_WINDOW_FRAME_KIND_STANDARD;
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
                                        rmgui_size_t content_min)
{
    rmgui_size_t size = {0, 0};
    rmgui_window_frame_metrics_t m;
    int64_t label = title_label_w > 0 ? title_label_w : 0;
    int64_t content_w = content_min.w > 0 ? content_min.w : 0;
    int64_t content_h = content_min.h > 0 ? content_min.h : 0;
    int64_t side;
    int64_t w;
    int64_t h;

    if (rs == NULL)
        return size;
    style_metrics(rs, &m);
    side = controls_w(&m) > m.border_width ? controls_w(&m) : m.border_width;
    w = max3(content_w + 2 * (int64_t)m.border_width, label + 2 * side,
             2 * (int64_t)m.inner_border_inset);
    h = max3(content_h + m.content_top + m.border_width,
             (int64_t)m.title_button_top + m.title_button_height,
             2 * (int64_t)m.inner_border_inset);
    size.w = w > INT_MAX ? INT_MAX : (int)w;
    size.h = h > INT_MAX ? INT_MAX : (int)h;
    return size;
}

/* ------------------------------------------------------------ painter */

static rmgui_color_t opaque(rmgui_color_t color)
{
    color.a = 255;
    return color;
}

/* One-pixel outline of `r` with rmgui_draw_rect's edge ownership; `tl`
 * paints the top and left edges, `br` the bottom and right. */
static void stroke_rect(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                        rmgui_color_t tl, rmgui_color_t br)
{
    if (r.w <= 0 || r.h <= 0)
        return;
    rmgui__paint_rule(fb, r.x, r.y, r.w, 1, clip, tl);
    if (r.h > 1)
        rmgui__paint_rule(fb, r.x, r.y + r.h - 1, r.w, 1, clip, br);
    if (r.h > 2) {
        rmgui__paint_rule(fb, r.x, r.y + 1, 1, r.h - 2, clip, tl);
        if (r.w > 1)
            rmgui__paint_rule(fb, r.x + r.w - 1, r.y + 1, 1, r.h - 2, clip, br);
    }
}

/* Integer Bresenham from (x0, y0) to (x1, y1), endpoints inclusive, writing
 * only pixels inside `clip`. The loop runs max(|dx|, |dy|) + 1 times. */
static void clipped_line(rmgui_fb_t *fb, int x0, int y0, int x1, int y1,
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
            rmgui_draw_pixel(fb, x0, y0, color);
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

static void fill_opaque(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                        rmgui_color_t color)
{
    rmgui_rect_t area = rmgui_rect_intersect(r, clip);
    if (area.w > 0 && area.h > 0)
        rmgui_fb_fill_rect(fb, area, opaque(color));
}

/* The title gradient with its stops anchored to the title's own top row,
 * however much of it `clip` removes. */
static void paint_title_bar(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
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
    rmgui_draw_vgrad(fb, band, stops, 3);
}

/*
 * Draws `text` from (x, y) in `font` cut to `width` pixels: whole when it
 * fits, otherwise the longest prefix that leaves room for "..." followed by
 * "..." (the dots are dropped when they alone are wider than `width`). The
 * cut clips the whole text, so a glyph past the prefix that overhangs into
 * it still paints there. Nothing is written outside `ink`.
 */
static void draw_fitted(rmgui_fb_t *fb, rmgui_font_t *font, int x, int y,
                        const char *text, int font_px, int width,
                        rmgui_rect_t ink, rmgui_color_t color)
{
    size_t length = strlen(text);
    size_t take;
    int dots_w;
    int prefix_w;
    rmgui_rect_t cut = ink;

    if (ink.w <= 0 || ink.h <= 0)
        return;
    if (width < 0)
        width = 0;
    if (rmgui_font_fit(font, text, length, font_px, width) == length) {
        rmgui_font_draw(font, fb, ink, x, y, text, length, font_px, color);
        return;
    }
    dots_w = rmgui_font_measure(font, ELLIPSIS, sizeof ELLIPSIS - 1u, font_px);
    take = rmgui_font_fit(font, text, length, font_px,
                          width > dots_w ? width - dots_w : 0);
    prefix_w = rmgui_font_measure(font, text, take, font_px);
    if ((int64_t)x + prefix_w < (int64_t)cut.x + cut.w)
        cut.w = (int)((int64_t)x + prefix_w - cut.x);
    if (cut.w > 0)
        rmgui_font_draw(font, fb, cut, x, y, text, length, font_px, color);
    if (dots_w <= width)
        rmgui_font_draw(font, fb, ink, x + prefix_w, y, ELLIPSIS,
                        sizeof ELLIPSIS - 1u, font_px, color);
}

/* A control: opaque face, raised bevel around the whole button. */
static void paint_control(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                          rmgui_rect_t button, rmgui_rect_t face,
                          rmgui_rect_t clip)
{
    fill_opaque(fb, face, clip, rs->title_button);
    stroke_rect(fb, button, clip, opaque(rs->bevel_light),
                opaque(rs->bevel_dark));
}

void rmgui_window_frame_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_window_frame_window_t *window,
                              rmgui_rect_t clip, const char *title)
{
    const rmgui_rect_t *close;
    const rmgui_rect_t *min_face;
    rmgui_color_t ink;
    rmgui_rect_t bound;
    rmgui_rect_t title_ink;
    int64_t title_right;

    if (fb == NULL || rs == NULL || window == NULL || window->card_radius != 0)
        return;
    close = &window->close_button;
    min_face = &window->minimize_face;
    ink = opaque(rs->text);
    bound = rmgui_rect_intersect(window->frame, clip);
    if (bound.w <= 0 || bound.h <= 0)
        return;
    stroke_rect(fb, window->frame, bound, opaque(rs->border),
                opaque(rs->border));
    stroke_rect(fb, window->frame_inner, bound, opaque(rs->inner_border),
                opaque(rs->inner_border));
    paint_title_bar(fb, rs, window->title, bound);

    title_ink = window->title;
    title_right = title_limit(window);
    if (title_right < (int64_t)title_ink.x + title_ink.w)
        title_ink.w = (int)(title_right - title_ink.x);
    draw_fitted(fb, font, window->title_label.x, window->title_label.y,
                title != NULL ? title : "", rs->font_px, window->title_label.w,
                rmgui_rect_intersect(title_ink, bound), rs->text);

    if (!is_empty(*close)) {
        paint_control(fb, rs, *close, window->close_face, bound);
        clipped_line(fb, close->x + close->w / 4, close->y + close->h / 4,
                     close->x + (3 * close->w) / 4,
                     close->y + (3 * close->h) / 4, bound, ink);
        clipped_line(fb, close->x + (3 * close->w) / 4, close->y + close->h / 4,
                     close->x + close->w / 4, close->y + (3 * close->h) / 4,
                     bound, ink);
    }
    if (!is_empty(window->minimize_button)) {
        paint_control(fb, rs, window->minimize_button, *min_face, bound);
        clipped_line(fb, min_face->x + min_face->w / 4,
                     min_face->y + (3 * min_face->h) / 4,
                     min_face->x + (3 * min_face->w) / 4,
                     min_face->y + (3 * min_face->h) / 4, bound, ink);
    }
}

int rmgui_window_frame_remove_control(rmgui_window_frame_window_t *window,
                                      rmgui_window_frame_control_t control,
                                      int title_label_w)
{
    static const rmgui_rect_t NO_RECT = {0, 0, 0, 0};
    rmgui_window_frame_window_t w;

    if (window == NULL || window->card_radius != 0 || title_label_w < 0 ||
        (control != RMGUI_WINDOW_FRAME_CONTROL_CLOSE &&
         control != RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE))
        return -1;
    w = *window;
    if (control == RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE) {
        w.minimize_button = w.minimize_face = NO_RECT;
    } else {
        /* Both controls share one size, so the minimize control moves into
         * the close control's rects whole. */
        if (!is_empty(w.close_button) && !is_empty(w.minimize_button)) {
            w.minimize_button = w.close_button;
            w.minimize_face = w.close_face;
        }
        w.close_button = w.close_face = NO_RECT;
    }
    if (fit_title_label(&w.frame, w.title.x, title_limit(&w), w.title_label.y,
                        w.title_label.h, title_label_w, &w.title_label) != 0)
        return -1;
    *window = w;
    return 0;
}

/* ------------------------------------------------------------ input */

static rmgui_input_result_t result(rmgui_input_result_kind_t kind, int value,
                                   int consumed)
{
    rmgui_input_result_t r;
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
    return RMGUI_WINDOW_FRAME_CONTROL_NONE;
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
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && inside) {
        if (enabled) {
            self->capture = 1;
            self->pressed = self->hover;
        } else {
            r.kind = RMGUI_INPUT_RESULT_REFUSED;
        }
    } else if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE && self->capture) {
        self->capture = 0;
        self->pressed = RMGUI_WINDOW_FRAME_CONTROL_NONE;
        if (pressed != RMGUI_WINDOW_FRAME_CONTROL_NONE && self->hover == pressed)
            r.kind = RMGUI_INPUT_RESULT_ACTION;
        r.value = r.kind == RMGUI_INPUT_RESULT_ACTION ? pressed : 0;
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
    uint8_t before_states;
    int enabled;

    if (self == NULL || window == NULL || in == NULL)
        return r;
    before_states = self->states;
    enabled = (self->states & RMGUI_STYLE_STATE_DISABLED) == 0;
    if (!enabled) {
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
    }
    r.captured = self->capture;
    r.repaint = self->states != before_states;
    return r;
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
    if (window == NULL ||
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

/* `from` moved by `delta`, stopped at `low` and `high`; an edge whose start
 * is already past a limit stays where it is rather than jumping to it. */
static int64_t travel(int64_t from, int64_t delta, int64_t low, int64_t high)
{
    int64_t to = from + delta;
    if (low > from)
        low = from;
    if (high < from)
        high = from;
    return to < low ? low : to > high ? high : to;
}

/* `pos` on one axis for a `size` long frame kept inside [lo, hi); the low
 * edge wins when the frame is longer than the span. */
static int64_t keep_inside(int64_t pos, int64_t size, int64_t lo, int64_t hi)
{
    if (pos > hi - size)
        pos = hi - size;
    return pos < lo ? lo : pos;
}

/* The frame of a held drag with the pointer at (x, y); window->frame when
 * the result would not fit int. */
static rmgui_rect_t dragged_frame(const rmgui_window_frame_drag_t *d,
                                  const rmgui_window_frame_window_t *window,
                                  rmgui_size_t min_size, rmgui_rect_t bounds,
                                  int x, int y)
{
    const rmgui_rect_t *s = &d->start;
    int64_t dx = (int64_t)x - d->grab_x, dy = (int64_t)y - d->grab_y;
    int64_t min_w = min_size.w > 0 ? min_size.w : 0;
    int64_t min_h = min_size.h > 0 ? min_size.h : 0;
    int64_t bounds_r = (int64_t)bounds.x + bounds.w;
    int64_t bounds_b = (int64_t)bounds.y + bounds.h;
    int64_t l = s->x, t = s->y;
    int64_t r = (int64_t)s->x + s->w, b = (int64_t)s->y + s->h;
    unsigned edges = part_edges(d->part);
    rmgui_rect_t out = window->frame;

    if (d->part == RMGUI_WINDOW_FRAME_PART_MOVE) {
        l = keep_inside(l + dx, s->w, bounds.x, bounds_r);
        t = keep_inside(t + dy, s->h, bounds.y, bounds_b);
        r = l + s->w;
        b = t + s->h;
    }
    if (edges & EDGE_L)
        l = travel(l, dx, bounds.x, r - min_w);
    if (edges & EDGE_R)
        r = travel(r, dx, l + min_w, bounds_r);
    if (edges & EDGE_T)
        t = travel(t, dy, bounds.y, b - min_h);
    if (edges & EDGE_B)
        b = travel(b, dy, t + min_h, bounds_b);
    if (put_rect(&out, l, t, r - l, b - t) != 0)
        return window->frame;
    return out;
}

static int rect_equal(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

rmgui_input_result_t rmgui_window_frame_drag(
    rmgui_window_frame_drag_t *self, const rmgui_window_frame_window_t *window,
    rmgui_size_t min_size, rmgui_rect_t bounds, const rmgui_input_t *in,
    rmgui_rect_t *out_frame)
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
        *out_frame = dragged_frame(self, window, min_size, bounds,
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
    }
    r.captured = self->part != RMGUI_WINDOW_FRAME_PART_NONE;
    return r;
}
