/* window_frame.c — the window frame painter, its style->chrome metrics
 * mapping, and the allocation-free desktop chrome catalog. */
#include "window_frame.h"

#include <limits.h>
#include <string.h>

#include "draw.h"
#include "font.h"
#include "paint.h"

rmgui_draw_vgrad_stop_t rmgui_window_frame_vgrad_stop(int row, rmgui_color_t color)
{
    rmgui_draw_vgrad_stop_t stop;
    stop.row = row;
    stop.r = color.r;
    stop.g = color.g;
    stop.b = color.b;
    return stop;
}

static const uint8_t *frame_rgb3(const rmgui_color_t *color)
{
    return (const uint8_t *)color;
}

void rmgui_window_frame_paint(rmgui_fb_t *fb,
                            const rmgui_window_frame_window_t *chrome,
                            const rmgui_style_resolved_t *t, const char *title,
                            int font_px)
{
    const rmgui_rect_t *frame;
    const rmgui_rect_t *inner;
    const rmgui_rect_t *titlebar;
    const rmgui_rect_t *label;
    const rmgui_rect_t *button;
    const rmgui_rect_t *face;
    const rmgui_rect_t *min_button;
    const rmgui_rect_t *min_face;
    rmgui_draw_vgrad_stop_t bar[3];

    if (fb == NULL || chrome == NULL || t == NULL)
        return;
    frame = &chrome->frame;
    inner = &chrome->frame_inner;
    titlebar = &chrome->title;
    label = &chrome->title_label;
    button = &chrome->close_button;
    face = &chrome->close_face;
    min_button = &chrome->minimize_button;
    min_face = &chrome->minimize_face;

    rmgui_draw_rect(fb, frame->x, frame->y, frame->w, frame->h,
              t->frame_outer.r, t->frame_outer.g, t->frame_outer.b, 255);
    rmgui_draw_rect(fb, inner->x, inner->y, inner->w, inner->h,
              t->frame_inner.r, t->frame_inner.g, t->frame_inner.b, 255);

    bar[0] = rmgui_window_frame_vgrad_stop(0, t->title_edge);
    bar[1] = rmgui_window_frame_vgrad_stop(1, t->title_top);
    bar[2] = rmgui_window_frame_vgrad_stop(titlebar->h - 1, t->title_bot);
    rmgui_draw_vgrad(fb, titlebar->x, titlebar->y, titlebar->w, titlebar->h, bar, 3);

    rmgui_font_draw(fb, label->x, label->y, title != NULL ? title : "", font_px,
                t->text.r, t->text.g, t->text.b, t->text.a);

    rmgui_fb_fill_rect(fb, face->x, face->y, face->w, face->h,
              t->button_face.r, t->button_face.g, t->button_face.b, 255);
    rmgui_draw_bevel_raised(fb, button->x, button->y, button->w, button->h,
                      frame_rgb3(&t->bevel_light),
                      frame_rgb3(&t->bevel_dark));
    rmgui_draw_line(fb, button->x + button->w / 4,
              button->y + button->h / 4,
              button->x + (3 * button->w) / 4,
              button->y + (3 * button->h) / 4,
              t->text.r, t->text.g, t->text.b, 255);
    rmgui_draw_line(fb, button->x + (3 * button->w) / 4,
              button->y + button->h / 4,
              button->x + button->w / 4,
              button->y + (3 * button->h) / 4,
              t->text.r, t->text.g, t->text.b, 255);
    rmgui_fb_fill_rect(fb, min_face->x, min_face->y, min_face->w, min_face->h,
              t->button_face.r, t->button_face.g, t->button_face.b, 255);
    rmgui_draw_bevel_raised(fb, min_button->x, min_button->y,
                      min_button->w, min_button->h,
                      frame_rgb3(&t->bevel_light),
                      frame_rgb3(&t->bevel_dark));
    rmgui_draw_line(fb, min_face->x + min_face->w / 4,
              min_face->y + (3 * min_face->h) / 4,
              min_face->x + (3 * min_face->w) / 4,
              min_face->y + (3 * min_face->h) / 4,
              t->text.r, t->text.g, t->text.b, 255);
}

void rmgui_window_frame_metrics(const rmgui_style_resolved_t *t, int taskbar_h,
                              int clock_label_w, int cursor_w, int cursor_h,
                              rmgui_window_frame_metrics_t *out)
{
    int border;
    int title_h;

    if (t == NULL || out == NULL)
        return;
    memset(out, 0, sizeof *out);
    border = t->border_w;
    title_h = t->min_h;
    out->border = border;
    out->frame_inner_inset = t->frame_inner_inset;
    out->title_h = title_h;
    out->content_top = border + title_h;
    out->close_w = t->control_size;
    out->close_h = t->control_size;
    out->close_right = border + t->control_right;
    out->close_face_inset = t->control_face_inset;
    out->card_margin = t->card_margin;
    out->card_close_hit = t->card_close_hit;
    out->card_close_face = t->card_close_face;
    out->minimize_gap = t->control_gap;
    out->resize_grip = t->resize_grip;
    out->resize_edge = t->resize_edge;
    out->font_h = t->line_height;
    /* The label's row is what the close control aligns to. */
    out->title_label_top = border + (title_h - t->line_height) / 2;
    out->close_top = out->title_label_top;
    out->taskbar_y = 0;
    out->taskbar_h = taskbar_h;
    out->taskbar_first_x = t->tab_start_x;
    out->taskbar_gap = t->tab_gap;
    out->taskbar_label_pad_x = t->tab_pad_x;
    /* Tray slots are square and therefore always fit the taskbar's height. */
    out->tray_cell_w = taskbar_h;
    out->clock_w = t->clock_w;
    out->clock_right_pad = t->clock_right_pad;
    out->clock_label_w = clock_label_w;
    out->start_orb = (rmgui_rect_t){t->orb_x, t->orb_y, t->orb_w, t->orb_h};
    out->cursor_w = cursor_w;
    out->cursor_h = cursor_h;
}


#define CARD_ASPECT_W 793
#define CARD_ASPECT_H 500

static int chrome_rect(rmgui_rect_t *r, long long x, long long y,
                       long long w, long long h) {
    if (!r || x < INT_MIN || x > INT_MAX || y < INT_MIN || y > INT_MAX ||
        w < 0 || w > INT_MAX || h < 0 || h > INT_MAX ||
        x + w < INT_MIN || x + w > INT_MAX ||
        y + h < INT_MIN || y + h > INT_MAX)
        return -1;
    r->x = (int)x; r->y = (int)y; r->w = (int)w; r->h = (int)h;
    return 0;
}

int rmgui_window_frame_catalog(const rmgui_window_frame_decl_t *d, rmgui_window_frame_catalog_t *out) {
    rmgui_window_frame_catalog_t staged;
    const rmgui_window_frame_metrics_t *m;
    long long right_edge, tab_x, desired_total, minimum_total;
    long long group_w, available, excess;
    long long effective_clock_w;
    size_t visible_tabs, visible_tray, i;
    int degraded = 0;

    if (!d || !out || d->window_count > RMGUI_WINDOW_FRAME_MAX_WINDOWS ||
        d->taskbar_count > d->window_count ||
        d->metrics.tray_count > RMGUI_WINDOW_FRAME_MAX_TRAY_CELLS ||
        d->desktop.w <= 0 || d->desktop.h <= 0)
        return -1;
    m = &d->metrics;
    if ((long long)m->border <= 0 || m->frame_inner_inset <= 0 ||
        m->title_h <= 0 ||
        (long long)m->content_top <
            (long long)m->border + m->title_h ||
        m->close_w <= 0 || m->close_h <= 0 || m->close_right < 0 ||
        m->close_top < 0 || m->close_face_inset < 0 ||
        m->card_margin < 0 || m->card_close_hit < 0 ||
        m->card_close_face < 0 ||
        m->card_close_face > m->card_close_hit ||
        m->minimize_gap < 0 ||
        2LL * m->close_face_inset > m->close_w ||
        2LL * m->close_face_inset > m->close_h ||
        m->resize_grip <= 0 || m->resize_edge <= 0 ||
        m->title_label_top < 0 || m->font_h <= 0 ||
        m->taskbar_y < 0 || m->taskbar_h <= 0 ||
        m->taskbar_first_x < 0 || m->taskbar_gap < 0 ||
        m->taskbar_label_pad_x < 0 || m->tray_cell_w < 0 ||
        m->clock_w < 0 ||
        m->clock_right_pad < 0 || m->clock_label_w < 0 ||
        m->cursor_w <= 0 || m->cursor_h <= 0 ||
        m->start_orb.w < 0 || m->start_orb.h < 0)
        return -1;

    memset(&staged, 0, sizeof staged);
    if (chrome_rect(&staged.desktop_fill, d->desktop.x, d->desktop.y,
                    d->desktop.w, d->desktop.h) != 0 ||
        chrome_rect(&staged.taskbar, d->desktop.x,
                    (long long)d->desktop.y + m->taskbar_y,
                    d->desktop.w, m->taskbar_h) != 0 ||
        chrome_rect(&staged.start_orb,
                    (long long)d->desktop.x + m->start_orb.x,
                    (long long)d->desktop.y + m->taskbar_y + m->start_orb.y,
                    m->start_orb.w, m->start_orb.h) != 0 ||
        chrome_rect(&staged.cursor, d->cursor_x, d->cursor_y,
                    m->cursor_w, m->cursor_h) != 0)
        return -1;

    right_edge = (long long)d->desktop.x + d->desktop.w -
                 m->clock_right_pad;
    if (right_edge < d->desktop.x)
        right_edge = d->desktop.x;
    effective_clock_w = m->clock_w;
    if ((long long)m->clock_label_w +
            2LL * m->taskbar_label_pad_x > effective_clock_w)
        effective_clock_w =
            (long long)m->clock_label_w +
            2LL * m->taskbar_label_pad_x;

    tab_x = (long long)d->desktop.x + m->taskbar_first_x;
    desired_total = 0;
    minimum_total = 0;
    for (i = 0; i < d->taskbar_count; ++i) {
        const rmgui_window_frame_window_decl_t *wd = &d->windows[i];
        if (wd->taskbar_min_w < 0 ||
            wd->taskbar_desired_w < wd->taskbar_min_w)
            return -1;
        desired_total += wd->taskbar_desired_w;
        minimum_total += wd->taskbar_min_w;
    }

    visible_tabs = d->taskbar_count;
    visible_tray = m->tray_count;
    group_w = (long long)visible_tray * m->tray_cell_w +
              effective_clock_w;
    available = right_edge - tab_x;
    /*
     * Degradation order is semantic and deterministic: tabs first surrender
     * only their discretionary width, then low-priority tray cells disappear
     * from the end, then the clock, and only then do trailing tabs elide.
     * A zero-width cell remains in the catalog so declaration order and WM
     * window mapping stay stable.
     */
    if (minimum_total +
            (long long)visible_tabs * m->taskbar_gap + group_w > available) {
        degraded = 1;
        while (visible_tray > 0 &&
               minimum_total +
                       (long long)visible_tabs * m->taskbar_gap + group_w >
                   available) {
            --visible_tray;
            group_w -= m->tray_cell_w;
        }
        if (minimum_total +
                    (long long)visible_tabs * m->taskbar_gap + group_w >
                available &&
            effective_clock_w > 0) {
            group_w -= effective_clock_w;
            effective_clock_w = 0;
        }
        while (visible_tabs > 0 &&
               minimum_total +
                       (long long)visible_tabs * m->taskbar_gap + group_w >
                   available) {
            --visible_tabs;
            minimum_total -= d->windows[visible_tabs].taskbar_min_w;
        }
    }

    excess = tab_x + desired_total +
             (long long)d->taskbar_count * m->taskbar_gap + group_w -
             right_edge;
    if (degraded) {
        excess = 0;
    } else if (excess < 0) {
        excess = 0;
    }
    for (i = 0; i < d->taskbar_count; ++i) {
        int cell_w = 0;
        if (i < visible_tabs) {
            if (degraded) {
                cell_w = d->windows[i].taskbar_min_w;
            } else {
                long long capacity =
                    (long long)d->windows[i].taskbar_desired_w -
                    d->windows[i].taskbar_min_w;
                long long cells_left = (long long)(visible_tabs - i);
                long long shrink =
                    (excess + cells_left - 1) / cells_left;
                if (shrink > capacity)
                    shrink = capacity;
                cell_w = d->windows[i].taskbar_desired_w - (int)shrink;
                excess -= shrink;
            }
        }
        {
            long long label_w =
                (long long)cell_w - 2LL * m->taskbar_label_pad_x;
            if (label_w < 0) label_w = 0;
            if (chrome_rect(&staged.taskbar_cells[i], tab_x,
                            staged.taskbar.y, cell_w, m->taskbar_h) != 0 ||
                chrome_rect(&staged.taskbar_labels[i],
                            tab_x + (cell_w > 0
                                         ? m->taskbar_label_pad_x
                                         : 0),
                            (long long)staged.taskbar.y +
                                ((long long)m->taskbar_h - m->font_h) / 2,
                            label_w, m->font_h) != 0 ||
                chrome_rect(&staged.taskbar_separators[i],
                            tab_x + cell_w, staged.taskbar.y,
                            cell_w > 0 ? m->taskbar_gap : 0,
                            m->taskbar_h) != 0)
                return -1;
        }
        if (cell_w > 0)
            tab_x += cell_w + m->taskbar_gap;
    }
    staged.taskbar_count = d->taskbar_count;

    group_w = (long long)visible_tray * m->tray_cell_w +
              effective_clock_w;
    {
        long long group_x = right_edge - group_w;
        long long cell_x = group_x;
        if (chrome_rect(&staged.tray, group_x, staged.taskbar.y,
                        (long long)visible_tray * m->tray_cell_w,
                        m->taskbar_h) != 0)
            return -1;
        for (i = 0; i < m->tray_count; ++i) {
            int cell_w = i < visible_tray ? m->tray_cell_w : 0;
            if (chrome_rect(&staged.tray_cells[i], cell_x,
                            staged.taskbar.y, cell_w, m->taskbar_h) != 0)
                return -1;
            cell_x += cell_w;
        }
        staged.tray_count = m->tray_count;
        if (chrome_rect(&staged.clock_cell, cell_x, staged.taskbar.y,
                        effective_clock_w, m->taskbar_h) != 0 ||
            chrome_rect(
                &staged.clock_label,
                cell_x + (effective_clock_w > 0
                              ? (effective_clock_w - m->clock_label_w) / 2
                              : 0),
                (long long)staged.taskbar.y +
                    ((long long)m->taskbar_h - m->font_h) / 2,
                effective_clock_w > 0 ? m->clock_label_w : 0,
                effective_clock_w > 0 ? m->font_h : 0) != 0 ||
            chrome_rect(&staged.clock_separator,
                        group_w > 0 ? group_x - m->taskbar_gap : group_x,
                        staged.taskbar.y,
                        group_w > 0 ? m->taskbar_gap : 0,
                        m->taskbar_h) != 0)
            return -1;
    }
    for (i = 0; i < d->window_count; ++i) {
        const rmgui_window_frame_window_decl_t *wd = &d->windows[i];
        rmgui_window_frame_window_t *cw = &staged.windows[i];
        const rmgui_rect_t *f = &wd->frame;
        int grip_w, grip_h, edge_w, edge_h;
        if (wd->chrome_kind < 0 || wd->chrome_kind > 1 ||
            f->w < 0 || f->h < 0 ||
            wd->title_label_w < 0 || wd->min_content_w < 0 ||
            wd->min_content_h < 0)
            return -1;
        if (wd->chrome_kind == 1) {
            /* Authored cards fill the entire retained window: no extra
             * inset/page fitting belongs in the independent chrome layer. */
            rmgui_rect_t page = *f;
            long long band_top;
            long long band_bottom;
            long long hit_x;
            long long hit_y;
            long long hit_size;
            long long inset;

            if (m->card_close_hit <= 0 ||
                page.w < m->card_close_hit ||
                page.h < m->card_close_hit ||
                wd->min_content_w > INT_MAX ||
                wd->min_content_h > INT_MAX)
                return -1;
            band_top = (long long)page.y +
                (15LL * page.h + CARD_ASPECT_H / 2) / CARD_ASPECT_H;
            band_bottom = (long long)page.y +
                (55LL * page.h + CARD_ASPECT_H / 2) / CARD_ASPECT_H;
            hit_size = ((long long)m->card_close_hit * page.h +
                        CARD_ASPECT_H / 2) / CARD_ASPECT_H;
            if (hit_size < 1) hit_size = 1;
            if (hit_size > band_bottom - band_top)
                hit_size = band_bottom - band_top;
            inset = ((long long)m->card_margin * page.w + CARD_ASPECT_W / 2) /
                    CARD_ASPECT_W;
            hit_x = (long long)page.x + page.w - inset - hit_size;
            hit_y = (band_top + band_bottom - hit_size) / 2;
            if (chrome_rect(&cw->frame, f->x, f->y, f->w, f->h) != 0 ||
                chrome_rect(&cw->frame_inner, f->x, f->y,
                            f->w, f->h) != 0 ||
                chrome_rect(&cw->content, f->x, f->y,
                            f->w, f->h) != 0 ||
                chrome_rect(&cw->close_button, hit_x, hit_y,
                            hit_size, hit_size) != 0 ||
                chrome_rect(&cw->drag_handle, page.x + 1, page.y + 1,
                            hit_x - page.x - 1,
                            band_bottom - page.y - 1) != 0)
                return -1;
            /* Paint and pointer dispatch consume one resolved control box. */
            cw->close_face = cw->close_button;
            cw->card_radius = 12;
            cw->min_frame_w = wd->min_content_w;
            cw->min_frame_h = wd->min_content_h;
        } else {
            if ((long long)f->w < 2LL * m->border ||
                (long long)f->h < (long long)m->content_top + m->border ||
                2LL * m->frame_inner_inset > f->w ||
                2LL * m->frame_inner_inset > f->h ||
                (long long)m->close_right + 2LL * m->close_w +
                    m->minimize_gap > f->w ||
                (long long)m->close_top + m->close_h > f->h ||
                (long long)wd->min_content_w + 2LL * m->border > INT_MAX ||
                (long long)wd->min_content_h + m->content_top +
                    m->border > INT_MAX ||
                chrome_rect(&cw->frame, f->x, f->y, f->w, f->h) != 0 ||
                chrome_rect(&cw->frame_inner,
                            (long long)f->x + m->frame_inner_inset,
                            (long long)f->y + m->frame_inner_inset,
                            (long long)f->w - 2LL * m->frame_inner_inset,
                            (long long)f->h - 2LL * m->frame_inner_inset) != 0 ||
                chrome_rect(&cw->title, (long long)f->x + m->border,
                            (long long)f->y + m->border,
                            (long long)f->w - 2LL * m->border,
                            m->title_h) != 0 ||
                chrome_rect(&cw->title_label,
                            (long long)f->x +
                                ((long long)f->w - wd->title_label_w) / 2,
                            (long long)f->y + m->title_label_top,
                            wd->title_label_w, m->font_h) != 0 ||
                chrome_rect(&cw->content, (long long)f->x + m->border,
                            (long long)f->y + m->content_top,
                            (long long)f->w - 2LL * m->border,
                            (long long)f->h - m->content_top - m->border) != 0 ||
                chrome_rect(&cw->close_button,
                            (long long)f->x + f->w -
                                m->close_right - m->close_w,
                            (long long)f->y + m->close_top,
                            m->close_w, m->close_h) != 0 ||
                chrome_rect(&cw->close_face,
                            (long long)f->x + f->w - m->close_right -
                                m->close_w + m->close_face_inset,
                            (long long)f->y + m->close_top +
                                m->close_face_inset,
                            (long long)m->close_w -
                                2LL * m->close_face_inset,
                            (long long)m->close_h -
                                2LL * m->close_face_inset) != 0 ||
                chrome_rect(&cw->minimize_button,
                            (long long)f->x + f->w - m->close_right -
                                2LL * m->close_w - m->minimize_gap,
                            (long long)f->y + m->close_top,
                            m->close_w, m->close_h) != 0 ||
                chrome_rect(&cw->minimize_face,
                            (long long)f->x + f->w - m->close_right -
                                2LL * m->close_w - m->minimize_gap +
                                m->close_face_inset,
                            (long long)f->y + m->close_top +
                                m->close_face_inset,
                            (long long)m->close_w -
                                2LL * m->close_face_inset,
                            (long long)m->close_h -
                                2LL * m->close_face_inset) != 0)
                return -1;
            cw->drag_handle = cw->title;
        }
        grip_w = f->w < m->resize_grip ? f->w : m->resize_grip;
        grip_h = f->h < m->resize_grip ? f->h : m->resize_grip;
        edge_w = f->w < m->resize_edge ? f->w : m->resize_edge;
        edge_h = f->h < m->resize_edge ? f->h : m->resize_edge;
        if (chrome_rect(&cw->resize_lt, f->x, f->y,
                        grip_w, grip_h) != 0 ||
            chrome_rect(&cw->resize_rt,
                        (long long)f->x + f->w - grip_w, f->y,
                        grip_w, grip_h) != 0 ||
            chrome_rect(&cw->resize_lb, f->x,
                        (long long)f->y + f->h - grip_h,
                        grip_w, grip_h) != 0 ||
            chrome_rect(&cw->resize_rb,
                        (long long)f->x + f->w - grip_w,
                        (long long)f->y + f->h - grip_h,
                        grip_w, grip_h) != 0 ||
            chrome_rect(&cw->resize_l, f->x, f->y,
                        edge_w, f->h) != 0 ||
            chrome_rect(&cw->resize_t, f->x, f->y,
                        f->w, edge_h) != 0 ||
            chrome_rect(&cw->resize_r,
                        (long long)f->x + f->w - edge_w, f->y,
                        edge_w, f->h) != 0 ||
            chrome_rect(&cw->resize_b, f->x,
                        (long long)f->y + f->h - edge_h,
                        f->w, edge_h) != 0)
            return -1;
        if (wd->chrome_kind == 0) {
            cw->min_frame_w =
                (int)((long long)wd->min_content_w + 2LL * m->border);
            cw->min_frame_h =
                (int)((long long)wd->min_content_h +
                      m->content_top + m->border);
        }
    }
    staged.window_count = d->window_count;
    *out = staged;
    return 0;
}
