/* layout_arrange.c — top-down arrangement into the back snapshot: boxes with
 * flex grow/shrink and wrap, grids, scroll viewports and layers with
 * anchored overlays, re-running only nodes that are dirty or whose box or
 * clip changed; then publication. */
#include "layout_internal.h"
#include "font.h"

#include <string.h>

static int arrange_node(rmgui_layout_t *k, size_t idx, rmgui_rect_t box, rmgui_rect_t clip);

static int align_offset(unsigned align, int extent, int size)
{
    switch (align) {
    case RMGUI_LAYOUT_ALIGN_CENTER: return rmgui__layout_nonneg(extent - size) / 2;
    case RMGUI_LAYOUT_ALIGN_END: return rmgui__layout_nonneg(extent - size);
    default: return 0;
    }
}

/* The node's content box: its box less padding and scrollbar reserve. */
static rmgui_rect_t inner_rect(const rmgui_layout_entry_t *n, rmgui_rect_t box,
                               int scale_percent)
{
    return rmgui__layout_rect(box.x + n->pad_l, box.y + n->pad_t,
        rmgui__layout_int((int64_t)box.w - n->pad_l - n->pad_r -
                          rmgui__layout_reserve_w(n->overflow, scale_percent)),
        rmgui__layout_int((int64_t)box.h - n->pad_t - n->pad_b -
                          rmgui__layout_reserve_h(n->overflow, scale_percent)));
}

static rmgui_rect_t clip_overflow(rmgui_rect_t clip, rmgui_rect_t box, unsigned overflow)
{
    int64_t x0 = clip.x, y0 = clip.y;
    int64_t x1 = (int64_t)clip.x + clip.w, y1 = (int64_t)clip.y + clip.h;
    if (rmgui__layout_axis_policy(overflow, RMGUI_LAYOUT_AXIS_X) !=
        RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS) {
        if (x0 < box.x) x0 = box.x;
        if (x1 > (int64_t)box.x + box.w) x1 = (int64_t)box.x + box.w;
    }
    if (rmgui__layout_axis_policy(overflow, RMGUI_LAYOUT_AXIS_Y) !=
        RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS) {
        if (y0 < box.y) y0 = box.y;
        if (y1 > (int64_t)box.y + box.h) y1 = (int64_t)box.y + box.h;
    }
    return rmgui__layout_rect((int)x0, (int)y0, rmgui__layout_int(x1 - x0),
                              rmgui__layout_int(y1 - y0));
}

static int next_shown(const rmgui_layout_t *k, int child)
{
    while (child >= 0 && rmgui__layout_is_hidden(&k->nodes[child]))
        child = k->nodes[child].next_sibling;
    return child;
}

static int main_margins(const rmgui_layout_entry_t *c, int horizontal)
{
    return horizontal ? c->mar_l + c->mar_r : c->mar_t + c->mar_b;
}

/* Removes `deficit` pixels from flexible children, never below their minimum
 * on the main axis; returns what could not be removed. Every round removes at
 * least one pixel or stops. */
static int64_t shrink_flex(const rmgui_layout_t *k, int first, int horizontal, int *sizes,
                           int64_t deficit)
{
    while (deficit > 0) {
        int64_t flex_total = 0;
        int64_t assigned = 0;
        int i, c;
        for (c = next_shown(k, first), i = 0; c >= 0; c = next_shown(k, k->nodes[c].next_sibling), ++i) {
            const rmgui_layout_entry_t *e = &k->nodes[c];
            int64_t minimum = (int64_t)(horizontal ? e->min_w : e->min_h) +
                              main_margins(e, horizontal);
            if (e->flex > 0 && sizes[i] > minimum)
                flex_total += e->flex;
        }
        if (flex_total == 0)
            break;
        for (c = next_shown(k, first), i = 0; c >= 0; c = next_shown(k, k->nodes[c].next_sibling), ++i) {
            const rmgui_layout_entry_t *e = &k->nodes[c];
            int64_t capacity = (int64_t)sizes[i] - (horizontal ? e->min_w : e->min_h) -
                               main_margins(e, horizontal);
            int64_t share;
            if (e->flex == 0 || capacity <= 0)
                continue;
            share = deficit * e->flex / flex_total;
            if (share > capacity)
                share = capacity;
            sizes[i] = rmgui__layout_int((int64_t)sizes[i] - share);
            assigned += share;
        }
        for (c = assigned == 0 ? next_shown(k, first) : -1, i = 0; c >= 0 && assigned < deficit;
             c = next_shown(k, k->nodes[c].next_sibling), ++i) {
            const rmgui_layout_entry_t *e = &k->nodes[c];
            if (e->flex > 0 && sizes[i] > (int64_t)(horizontal ? e->min_w : e->min_h) +
                                           main_margins(e, horizontal)) {
                --sizes[i];
                ++assigned;
            }
        }
        deficit -= assigned;
    }
    return deficit;
}

static void grow_flex(const rmgui_layout_t *k, int first, int *sizes, int leftover,
                      int64_t flex_total)
{
    int64_t assigned = 0, remainder;
    int i, c;
    for (c = next_shown(k, first), i = 0; c >= 0; c = next_shown(k, k->nodes[c].next_sibling), ++i) {
        int64_t share;
        if (k->nodes[c].flex == 0)
            continue;
        share = (int64_t)leftover * k->nodes[c].flex / flex_total;
        sizes[i] = rmgui__layout_int(sizes[i] + share);
        assigned += share;
    }
    remainder = leftover - assigned;
    for (c = next_shown(k, first), i = 0; c >= 0 && remainder > 0;
         c = next_shown(k, k->nodes[c].next_sibling), ++i) {
        if (k->nodes[c].flex == 0)
            continue;
        sizes[i]++;
        remainder--;
    }
}

static int arrange_wrap_rows(rmgui_layout_t *k, const rmgui_layout_entry_t *n,
                             rmgui_rect_t in, rmgui_rect_t clip, int *sizes, const int *crosses)
{
    int row_start = next_shown(k, n->first_child), start_i = 0;
    int row_y = in.y;
    while (row_start >= 0) {
        int c, i, row_end = row_start, end_i = start_i;
        int64_t row_w = 0;
        int row_h = 0, row_x = in.x, leftover, extra_gap = 0, gap_remainder = 0;
        for (; row_end >= 0; row_end = next_shown(k, k->nodes[row_end].next_sibling), ++end_i) {
            const rmgui_layout_entry_t *e = &k->nodes[row_end];
            int item_w = sizes[end_i] > in.w ? in.w : sizes[end_i];
            int item_h = rmgui__layout_int((int64_t)crosses[end_i] + e->mar_t + e->mar_b);
            if (end_i > start_i && row_w + n->gap + item_w > in.w)
                break;
            row_w += item_w + (end_i > start_i ? n->gap : 0);
            if (item_h > row_h)
                row_h = item_h;
            sizes[end_i] = item_w;
        }
        leftover = rmgui__layout_nonneg(rmgui__layout_int(in.w - row_w));
        if (n->main_align == RMGUI_LAYOUT_MAIN_ALIGN_CENTER)
            row_x += leftover / 2;
        else if (n->main_align == RMGUI_LAYOUT_MAIN_ALIGN_END)
            row_x += leftover;
        else if (n->main_align == RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN && end_i - start_i > 1) {
            extra_gap = leftover / (end_i - start_i - 1);
            gap_remainder = leftover % (end_i - start_i - 1);
        }
        for (c = row_start, i = start_i; i < end_i; c = next_shown(k, k->nodes[c].next_sibling), ++i) {
            const rmgui_layout_entry_t *e = &k->nodes[c];
            int cell_h = rmgui__layout_nonneg(row_h - e->mar_t - e->mar_b);
            int ch = n->align == RMGUI_LAYOUT_ALIGN_STRETCH ? cell_h : crosses[i];
            rmgui_rect_t r = rmgui__layout_rect(row_x + e->mar_l,
                row_y + e->mar_t + align_offset(n->align, cell_h, ch),
                sizes[i] - e->mar_l - e->mar_r, ch);
            if (arrange_node(k, (size_t)c, r, clip) != 0)
                return -1;
            if (i + 1 < end_i) {
                row_x += sizes[i] + n->gap + extra_gap;
                if (gap_remainder > 0) {
                    ++row_x;
                    --gap_remainder;
                }
            }
        }
        row_y += row_h + n->gap;
        row_start = row_end;
        start_i = end_i;
    }
    return 0;
}

static int arrange_box_impl(rmgui_layout_t *k, size_t idx, rmgui_rect_t box,
                             rmgui_rect_t clip, int *sizes, int *crosses)
{
    const rmgui_layout_entry_t *n = &k->nodes[idx];
    int horizontal = n->kind == RMGUI_LAYOUT_NODE_KIND_HBOX;
    rmgui_rect_t in = inner_rect(n, box, k->scale_percent);
    int main_extent = horizontal ? in.w : in.h;
    int cross_extent = horizontal ? in.h : in.w;
    int count = 0, i, c, cursor, extra_gap = 0, leftover;
    int64_t total = 0, flex_total = 0;
    for (c = n->first_child; c >= 0; c = k->nodes[c].next_sibling) {
        const rmgui_layout_entry_t *e = &k->nodes[c];
        int cw = 0, ch = 0;
        if (rmgui__layout_is_hidden(e)) {
            rmgui__layout_hide_subtree(k, (size_t)c);
            continue;
        }
        if (rmgui__layout_measure_node(k, (size_t)c, rmgui__layout_nonneg(in.w - e->mar_l - e->mar_r),
                rmgui__layout_nonneg(in.h - e->mar_t - e->mar_b), &cw, &ch) != 0)
            return -1;
        sizes[count] = rmgui__layout_int((int64_t)(horizontal ? cw : ch) + main_margins(e, horizontal));
        crosses[count] = horizontal ? ch : cw;
        flex_total += e->flex;
        total += sizes[count];
        count++;
    }
    if (horizontal && rmgui__layout_axis_policy(n->overflow, RMGUI_LAYOUT_AXIS_X) ==
                          RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP)
        return arrange_wrap_rows(k, n, in, clip, sizes, crosses);
    if (count == 0)
        return 0;
    total += (int64_t)n->gap * (count - 1);
    leftover = rmgui__layout_int(main_extent - total);
    if (leftover < 0 &&
        rmgui__layout_axis_policy(n->overflow, horizontal ? RMGUI_LAYOUT_AXIS_X : RMGUI_LAYOUT_AXIS_Y) ==
            RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS)
        return -1;
    if (leftover < 0 && flex_total > 0) {
        leftover = rmgui__layout_int(-shrink_flex(k, n->first_child, horizontal, sizes,
                                                 -(int64_t)leftover));
    } else if (leftover > 0 && flex_total > 0) {
        grow_flex(k, n->first_child, sizes, leftover, flex_total);
        leftover = 0;
    }
    if (leftover < 0)
        leftover = 0;
    cursor = horizontal ? in.x : in.y;
    if (n->main_align == RMGUI_LAYOUT_MAIN_ALIGN_CENTER)
        cursor += (leftover + 1) / 2;
    else if (n->main_align == RMGUI_LAYOUT_MAIN_ALIGN_END)
        cursor += leftover;
    else if (n->main_align == RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN && count > 1)
        extra_gap = leftover / (count - 1);
    for (c = next_shown(k, n->first_child), i = 0; c >= 0; c = next_shown(k, k->nodes[c].next_sibling), ++i) {
        const rmgui_layout_entry_t *e = &k->nodes[c];
        int main_lead = horizontal ? e->mar_l : e->mar_t;
        int main_trail = horizontal ? e->mar_r : e->mar_b;
        int cross_lead = horizontal ? e->mar_t : e->mar_l;
        int cross_trail = horizontal ? e->mar_b : e->mar_r;
        int main_size = rmgui__layout_nonneg(sizes[i] - main_lead - main_trail);
        int cross_avail = rmgui__layout_nonneg(cross_extent - cross_lead - cross_trail);
        int cross_size = n->align == RMGUI_LAYOUT_ALIGN_STRETCH ? cross_avail : crosses[i];
        int cross_pos;
        rmgui_rect_t r;
        if (horizontal && (e->max_bound & RMGUI_LAYOUT_BOUND_H) &&
            cross_size > rmgui__layout_max_outer_h(e, k->scale_percent))
            cross_size = rmgui__layout_nonneg(rmgui__layout_max_outer_h(e, k->scale_percent));
        if (!horizontal && (e->max_bound & RMGUI_LAYOUT_BOUND_W) &&
            cross_size > rmgui__layout_max_outer_w(e, k->scale_percent))
            cross_size = rmgui__layout_nonneg(rmgui__layout_max_outer_w(e, k->scale_percent));
        cross_pos = (horizontal ? in.y : in.x) + cross_lead +
                    align_offset(n->align, cross_avail, cross_size);
        r = horizontal ? rmgui__layout_rect(cursor + main_lead, cross_pos, main_size, cross_size)
                       : rmgui__layout_rect(cross_pos, cursor + main_lead, cross_size, main_size);
        if (arrange_node(k, (size_t)c, r, clip) != 0)
            return -1;
        cursor += sizes[i] + n->gap + extra_gap;
    }
    return 0;
}

static int arrange_box(rmgui_layout_t *k, size_t idx, rmgui_rect_t box, rmgui_rect_t clip)
{
    size_t base = k->work_used, count = k->nodes[idx].child_count;
    int *scratch = rmgui__layout_work(k, 2u * count);
    int result;
    if (!scratch)
        return -1;
    result = arrange_box_impl(k, idx, box, clip, scratch, scratch + count);
    k->work_used = base;
    return result;
}

static int arrange_grid_impl(rmgui_layout_t *k, size_t idx, rmgui_rect_t box,
                              rmgui_rect_t clip, int *widths, int *heights)
{
    const rmgui_layout_entry_t *n = &k->nodes[idx];
    const rmgui_layout_grid_t *grid = &k->grids[n->grid - 1u];
    rmgui_rect_t in = inner_rect(n, box, k->scale_percent);
    size_t columns = 0, col;
    int rows = 0, i = 0, row = 0, row_y = in.y, c;
    if (rmgui__layout_grid_columns(k, idx, in.w, widths, &columns) != 0 ||
        rmgui__layout_grid_rows(k, idx, widths, columns, in.h, heights, &rows) != 0)
        return -1;
    for (c = n->first_child; c >= 0; c = k->nodes[c].next_sibling, ++i) {
        const rmgui_layout_entry_t *e = &k->nodes[c];
        int cw = 0, ch = 0, cell_w, cell_h, cell_x = in.x;
        col = (size_t)i % columns;
        if (i / (int)columns != row) {
            row = i / (int)columns;
            row_y += heights[row - 1] + grid->row_gap;
        }
        if (rmgui__layout_is_hidden(e)) {
            rmgui__layout_hide_subtree(k, (size_t)c);
            continue;
        }
        for (size_t before = 0; before < col; ++before)
            cell_x += widths[before] + grid->column_gap;
        cell_w = rmgui__layout_nonneg(widths[col] - e->mar_l - e->mar_r);
        cell_h = rmgui__layout_nonneg(heights[row] - e->mar_t - e->mar_b);
        if (rmgui__layout_measure_node(k, (size_t)c, cell_w, in.h, &cw, &ch) != 0)
            return -1;
        if (n->align == RMGUI_LAYOUT_ALIGN_STRETCH)
            ch = cell_h;
        if (arrange_node(k, (size_t)c,
                rmgui__layout_rect(cell_x + e->mar_l,
                                   row_y + e->mar_t + align_offset(n->align, cell_h, ch),
                                   cell_w, ch), clip) != 0)
            return -1;
    }
    return 0;
}

static int arrange_grid(rmgui_layout_t *k, size_t idx, rmgui_rect_t box, rmgui_rect_t clip)
{
    size_t base = k->work_used;
    size_t columns = k->grids[k->nodes[idx].grid - 1u].column_count;
    size_t rows = k->nodes[idx].child_count;
    int *scratch = rmgui__layout_work(k, columns + rows);
    int result;
    if (!scratch)
        return -1;
    result = arrange_grid_impl(k, idx, box, clip, scratch, scratch + columns);
    k->work_used = base;
    return result;
}

/* The SCROLL content's natural extent on each scrolling axis and its extent
 * within the viewport (view_w, view_h) on each other axis. */
static int measure_scroll_content(rmgui_layout_t *k, int child, int scroll_x, int scroll_y,
                                  int view_w, int view_h, int *content_w, int *content_h)
{
    return rmgui__layout_measure_node(k, (size_t)child,
                                      scroll_x ? RMGUI__LAYOUT_UNBOUNDED : view_w,
                                      scroll_y ? RMGUI__LAYOUT_UNBOUNDED : view_h,
                                      content_w, content_h);
}

/* Resolve natural content against the final two bar reservations. Each
 * measurement is cached; a mutually dependent bar pair gets at most five
 * passes before arrangement refuses it. */
static int scroll_viewport(rmgui_layout_t *k, int child, const rmgui_scroll_t *s,
                           rmgui_rect_t box, int *bar_v, int *bar_h,
                           int *content_w, int *content_h)
{
    int scroll_x = s->axes == RMGUI_SCROLL_AXES_X || s->axes == RMGUI_SCROLL_AXES_BOTH;
    int scroll_y = s->axes == RMGUI_SCROLL_AXES_Y || s->axes == RMGUI_SCROLL_AXES_BOTH;
    int shown = s->scrollbar != RMGUI_SCROLL_VISIBILITY_HIDDEN;
    int always = s->scrollbar == RMGUI_SCROLL_VISIBILITY_ALWAYS;
    int thickness = rmgui__layout_bar_width(k->scale_percent);
    int pass;
    *bar_v = child >= 0 && shown && scroll_y && always;
    *bar_h = child >= 0 && shown && scroll_x && always;
    *content_w = *content_h = 0;
    if (child < 0)
        return 0;
    for (pass = 0; pass < 5; ++pass) {
        int view_w = rmgui__layout_nonneg(box.w - (*bar_v ? thickness : 0));
        int view_h = rmgui__layout_nonneg(box.h - (*bar_h ? thickness : 0));
        int want_v, want_h;
        if (measure_scroll_content(k, child, scroll_x, scroll_y, view_w, view_h,
                                   content_w, content_h) != 0)
            return -1;
        if (!scroll_y && *content_h > view_h)
            *content_h = view_h;
        want_v = shown && scroll_y && *content_h > 0 &&
                 (always || *content_h > view_h);
        want_h = shown && scroll_x && *content_w > 0 &&
                 (always || *content_w > view_w);
        if (want_v == *bar_v && want_h == *bar_h)
            return 0;
        *bar_v = want_v;
        *bar_h = want_h;
    }
    return -1;
}

/* A SCROLL node's single child scrolls inside the node's box. A bound node
 * whose child is absent or hidden still lays its scroll state out, as an
 * empty viewport, so no bar or offset outlives the content it measured. */
static int arrange_scroll(rmgui_layout_t *k, size_t idx, rmgui_rect_t box, rmgui_rect_t clip)
{
    const rmgui_layout_entry_t *n = &k->nodes[idx];
    rmgui_layout_snapshot_node_t *out = &rmgui__layout_back(k)->nodes[idx];
    rmgui_scroll_t *s, next;
    rmgui_layout_scroll_bind_t *bind;
    int child = n->first_child, bar_v, bar_h, content_w, content_h;
    int scroll_x, scroll_y, view_w, view_h, thickness;
    if (child >= 0 && rmgui__layout_is_hidden(&k->nodes[child])) {
        rmgui__layout_hide_subtree(k, (size_t)child);
        child = -1;
    }
    if (!n->scroll)
        return child < 0 ? 0 : arrange_node(k, (size_t)child, box,
                                            rmgui__layout_rect_intersect(clip, box));
    s = &k->scrolls[n->scroll - 1u];
    bind = &k->scroll_binds[n->scroll - 1u];
    next = *s;
    next.scale_percent = k->scale_percent;
    if (scroll_viewport(k, child, &next, box, &bar_v, &bar_h, &content_w, &content_h) != 0)
        return -1;
    scroll_x = next.axes == RMGUI_SCROLL_AXES_X || next.axes == RMGUI_SCROLL_AXES_BOTH;
    scroll_y = next.axes == RMGUI_SCROLL_AXES_Y || next.axes == RMGUI_SCROLL_AXES_BOTH;
    thickness = rmgui__layout_bar_width(next.scale_percent);
    view_w = rmgui__layout_nonneg(box.w - (bar_v ? thickness : 0));
    view_h = rmgui__layout_nonneg(box.h - (bar_h ? thickness : 0));
    rmgui_scroll_layout(&next, content_w, content_h, box);
    if (next.viewport_w != view_w || next.viewport_h != view_h ||
        (next.vertical.track.h > 0) != bar_v ||
        (next.horizontal.track.w > 0) != bar_h)
        return -1;
    *s = next;
    bind->axes = (uint8_t)s->axes;
    bind->scrollbar = (uint8_t)s->scrollbar;
    bind->offset_x = s->offset_x;
    bind->offset_y = s->offset_y;
    out->content_w = content_w;
    out->content_h = content_h;
    out->viewport_w = s->viewport_w;
    out->viewport_h = s->viewport_h;
    if (child < 0)
        return 0;
    return arrange_node(k, (size_t)child,
        rmgui__layout_rect(box.x - s->offset_x, box.y - s->offset_y,
                           scroll_x && content_w > view_w ? content_w : view_w,
                           scroll_y && content_h > view_h ? content_h : view_h),
        rmgui__layout_rect_intersect(clip,
                                    rmgui__layout_rect(box.x, box.y, view_w, view_h)));
}

/* The start of an overlay `size` long on one axis with a corner at `point`:
 * extending forward from it when that fits before `end`, else backward when
 * that fits after `start`, else forward (the caller's clamp settles it). */
static int corner_at(int point, int size, int start, int end)
{
    if ((int64_t)point + size > end && (int64_t)point - size >= start)
        return point - size;
    return point;
}

/* Place an anchored overlay one scaled gap from its anchor, flip when it
 * would leave the layer, then clamp inside. Pointer placements have no gap. */
static void place_overlay(const rmgui_layout_overlay_t *o, rmgui_rect_t anchor,
                          rmgui_rect_t area, int cw, int ch, int scale_percent,
                          int *cx, int *cy)
{
    const int gap = (RMGUI_LAYOUT_OVERLAY_GAP * scale_percent + 50) / 100;
    switch (o->placement) {
    case RMGUI_LAYOUT_PLACE_ABOVE:
        *cx = anchor.x; *cy = anchor.y - gap - ch;
        if (*cy < area.y) *cy = anchor.y + anchor.h + gap;
        break;
    case RMGUI_LAYOUT_PLACE_AFTER:
        *cx = anchor.x + anchor.w + gap; *cy = anchor.y;
        if (*cx + cw > area.x + area.w) *cx = anchor.x - gap - cw;
        break;
    case RMGUI_LAYOUT_PLACE_BEFORE:
        *cx = anchor.x - gap - cw; *cy = anchor.y;
        if (*cx < area.x) *cx = anchor.x + anchor.w + gap;
        break;
    case RMGUI_LAYOUT_PLACE_AT_POINTER:
        *cx = o->pointer_x; *cy = o->pointer_y;
        break;
    case RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER:
        *cx = corner_at(o->pointer_x, cw, area.x, area.x + area.w);
        *cy = corner_at(o->pointer_y, ch, area.y, area.y + area.h);
        break;
    default:
        *cx = anchor.x; *cy = anchor.y + anchor.h + gap;
        if (*cy + ch > area.y + area.h) *cy = anchor.y - gap - ch;
        break;
    }
    *cx = rmgui__layout_clamp(*cx, area.x, area.x + rmgui__layout_nonneg(area.w - cw));
    *cy = rmgui__layout_clamp(*cy, area.y, area.y + rmgui__layout_nonneg(area.h - ch));
}

static int arrange_layer(rmgui_layout_t *k, size_t idx, rmgui_rect_t box, rmgui_rect_t clip)
{
    const rmgui_layout_entry_t *n = &k->nodes[idx];
    const rmgui_layout_snapshot_t *s = rmgui__layout_back(k);
    rmgui_rect_t area = inner_rect(n, box, k->scale_percent);
    int c;
    for (c = n->first_child; c >= 0; c = k->nodes[c].next_sibling) {
        const rmgui_layout_entry_t *e = &k->nodes[c];
        int cw = 0, ch = 0, cx, cy;
        int avail_w = rmgui__layout_nonneg(area.w - e->mar_l - e->mar_r);
        int avail_h = rmgui__layout_nonneg(area.h - e->mar_t - e->mar_b);
        if (rmgui__layout_is_hidden(e)) {
            rmgui__layout_hide_subtree(k, (size_t)c);
            continue;
        }
        if (rmgui__layout_measure_node(k, (size_t)c, avail_w, avail_h, &cw, &ch) != 0)
            return -1;
        if (e->align_h == RMGUI_LAYOUT_ALIGN_STRETCH) cw = avail_w;
        if (e->align_v == RMGUI_LAYOUT_ALIGN_STRETCH) ch = avail_h;
        if ((e->max_bound & RMGUI_LAYOUT_BOUND_W) &&
            cw > rmgui__layout_max_outer_w(e, k->scale_percent))
            cw = rmgui__layout_nonneg(rmgui__layout_max_outer_w(e, k->scale_percent));
        if ((e->max_bound & RMGUI_LAYOUT_BOUND_H) &&
            ch > rmgui__layout_max_outer_h(e, k->scale_percent))
            ch = rmgui__layout_nonneg(rmgui__layout_max_outer_h(e, k->scale_percent));
        cx = area.x + e->mar_l + align_offset(e->align_h, avail_w, cw);
        cy = area.y + e->mar_t + align_offset(e->align_v, avail_h, ch);
        if (e->overlay) {
            const rmgui_layout_overlay_t *o = &k->overlays[e->overlay - 1u];
            int anchor = k->overlay_binds[e->overlay - 1u].anchor;
            if (anchor >= 0 || o->placement == RMGUI_LAYOUT_PLACE_AT_POINTER ||
                o->placement == RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER)
                place_overlay(o, anchor >= 0 ? s->nodes[anchor].rect : area, area,
                              cw, ch, k->scale_percent, &cx, &cy);
        }
        if (e->fitted >= 0) {
            rmgui_rect_t art = s->nodes[e->fitted].image_rect;
            cx = art.x + art.w - e->fitted_right - cw;
            cy = art.y + (int)((int64_t)art.h * e->fitted_y / 1000);
        }
        if (arrange_node(k, (size_t)c, rmgui__layout_rect(cx, cy, cw, ch), clip) != 0)
            return -1;
    }
    return 0;
}

/* Graphic artwork: the image aspect fitted (floor) and centred in the
 * content box, at least one pixel on each axis. */
static rmgui_rect_t artwork_rect(const rmgui_layout_entry_t *n, rmgui_rect_t box)
{
    int w = rmgui__layout_nonneg(box.w - n->pad_l - n->pad_r);
    int h = rmgui__layout_nonneg(box.h - n->pad_t - n->pad_b);
    int fw = 0, fh = 0;
    if (w && h && n->image_w > 0 && n->image_h > 0) {
        fw = w;
        fh = (int)((int64_t)w * n->image_h / n->image_w);
        if (fh > h) {
            fh = h;
            fw = (int)((int64_t)h * n->image_w / n->image_h);
        }
        if (!fw) fw = 1;
        if (!fh) fh = 1;
    }
    return rmgui__layout_rect(box.x + n->pad_l + (w - fw) / 2,
                              box.y + n->pad_t + (h - fh) / 2, fw, fh);
}

static void publish_image(const rmgui_layout_entry_t *n, rmgui_rect_t box,
                          rmgui_layout_snapshot_node_t *out)
{
    int iw = rmgui__layout_nonneg(box.w - n->pad_l - n->pad_r);
    int ih = rmgui__layout_nonneg(box.h - n->pad_t - n->pad_b);
    int dw = iw, dh = ih;
    if (n->kind == RMGUI_LAYOUT_NODE_KIND_GRAPHIC) {
        out->image_rect = artwork_rect(n, box);
        out->image_clip = rmgui__layout_rect_intersect(out->clip, out->image_rect);
        return;
    }
    if (n->kind != RMGUI_LAYOUT_NODE_KIND_IMAGE)
        return;
    if (n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE)
        out->image_scale = rmgui__layout_image_scale(n, box.w, box.h);
    if (n->image_w <= 0 || n->image_h <= 0)
        return;
    out->image_clip = rmgui__layout_rect_intersect(out->clip,
        rmgui__layout_rect(box.x + n->pad_l, box.y + n->pad_t, iw, ih));
    if (n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE) {
        dw = rmgui__layout_int((int64_t)n->image_w * out->image_scale);
        dh = rmgui__layout_int((int64_t)n->image_h * out->image_scale);
    } else if (n->image_fit != RMGUI_LAYOUT_IMAGE_FIT_STRETCH && iw && ih) {
        int width_limited = (int64_t)iw * n->image_h <= (int64_t)ih * n->image_w;
        if (n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_COVER)
            width_limited = !width_limited;
        if (width_limited)
            dh = (int)(((int64_t)iw * n->image_h + n->image_w - 1) / n->image_w);
        else
            dw = (int)(((int64_t)ih * n->image_w + n->image_h - 1) / n->image_h);
    }
    out->image_rect = rmgui__layout_rect(box.x + n->pad_l + (iw - dw) / 2,
                                         box.y + n->pad_t + (ih - dh) / 2, dw, dh);
}

/* Text origin, ellipsis fit and flow width of a node carrying text. */
static int publish_text(rmgui_layout_t *k, const rmgui_layout_entry_t *n, rmgui_rect_t box,
                        rmgui_layout_snapshot_node_t *out)
{
    rmgui_layout_axis_overflow_t x = rmgui__layout_axis_policy(n->overflow, RMGUI_LAYOUT_AXIS_X);
    int text_w = rmgui__layout_nonneg(box.w - n->pad_l - n->pad_r);
    int width = 0, h = 0;
    out->text_x = box.x + n->pad_l;
    out->text_y = box.y + n->pad_t;
    out->text_bytes = n->text ? strlen(n->text) : 0;
    if (rmgui__layout_is_text_leaf(n->kind) && x == RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP)
        out->flow_w = text_w;
    if (!n->text || !k->measure_text)
        return 0;
    if (k->measure_text == rmgui_font_metrics_measure_layout)
        out->text_metrics = (rmgui_font_metrics_t *)(n->text_measure_userdata ?
            n->text_measure_userdata : k->measure_text_ud);
    if (n->text_lines[0] && rmgui__layout_is_text_leaf(n->kind) &&
        x == RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP && text_w > 0) {
        if (rmgui__layout_measure_text_leaf(k, n, text_w, &width, &h) != 0)
            return -1;
        out->text_lines = n->text_lines[n->text_flow_bank];
        out->text_line_count = n->text_line_count;
        out->text_w = width;
        out->text_h = h;
    }
    if (x == RMGUI_LAYOUT_AXIS_OVERFLOW_ELLIPSIS && rmgui__layout_is_text_leaf(n->kind)) {
        if (rmgui__layout_measure_text(k, n, n->text, 0, &width, &h) != 0)
            return -1;
        if (width > text_w) {
            size_t bytes = 0;
            if (rmgui__layout_measure_ellipsis(k, n, text_w, h, &width, &h, &bytes,
                                               &out->text_ellipsis) != 0)
                return -1;
            out->text_truncated = 1;
            out->text_bytes = bytes;
        }
    } else if (!out->text_lines && n->text_align != RMGUI_LAYOUT_ALIGN_START &&
               rmgui__layout_measure_text_leaf(k, n, text_w, &width, &h) != 0) {
        return -1;
    }
    if (n->text_align != RMGUI_LAYOUT_ALIGN_START)
        out->text_x += align_offset(n->text_align, text_w, width);
    return 0;
}

/* Content extent of a non-scroll node: its viewport, grown to cover every
 * shown child's arranged rect. */
static void publish_extent(rmgui_layout_t *k, size_t idx, rmgui_rect_t box,
                           rmgui_layout_snapshot_node_t *out)
{
    const rmgui_layout_entry_t *n = &k->nodes[idx];
    const rmgui_layout_snapshot_t *s = rmgui__layout_back(k);
    int c;
    out->viewport_w = rmgui__layout_nonneg(
        box.w - rmgui__layout_reserve_w(n->overflow, k->scale_percent));
    out->viewport_h = rmgui__layout_nonneg(
        box.h - rmgui__layout_reserve_h(n->overflow, k->scale_percent));
    out->content_w = out->viewport_w;
    out->content_h = out->viewport_h;
    for (c = next_shown(k, n->first_child); c >= 0; c = next_shown(k, k->nodes[c].next_sibling)) {
        rmgui_rect_t r = s->nodes[c].rect;
        int right = rmgui__layout_nonneg(rmgui__layout_int((int64_t)r.x + r.w - box.x));
        int bottom = rmgui__layout_nonneg(rmgui__layout_int((int64_t)r.y + r.h - box.y));
        if (right > out->content_w) out->content_w = right;
        if (bottom > out->content_h) out->content_h = bottom;
    }
}

static int arrange_children(rmgui_layout_t *k, size_t idx, rmgui_rect_t box,
                            rmgui_rect_t clip)
{
    const rmgui_layout_entry_t *n = &k->nodes[idx];
    rmgui_rect_t inherited = clip_overflow(clip,
        rmgui__layout_rect(box.x, box.y,
                           box.w - rmgui__layout_reserve_w(n->overflow, k->scale_percent),
                           box.h - rmgui__layout_reserve_h(n->overflow, k->scale_percent)),
        n->overflow);
    if (rmgui__layout_is_hidden(n)) {
        int child;
        for (child = n->first_child; child >= 0; child = k->nodes[child].next_sibling)
            rmgui__layout_hide_subtree(k, (size_t)child);
        return 0;
    }
    switch (n->kind) {
    case RMGUI_LAYOUT_NODE_KIND_VBOX:
    case RMGUI_LAYOUT_NODE_KIND_HBOX:
        return arrange_box(k, idx, box, inherited);
    case RMGUI_LAYOUT_NODE_KIND_GRID:
        return arrange_grid(k, idx, box, inherited);
    case RMGUI_LAYOUT_NODE_KIND_SCROLL:
        return arrange_scroll(k, idx, box, clip);
    case RMGUI_LAYOUT_NODE_KIND_LAYER:
        return arrange_layer(k, idx, box, inherited);
    default:
        return 0;
    }
}

static int fits(rmgui_layout_t *k, size_t idx, rmgui_rect_t box)
{
    unsigned overflow = k->nodes[idx].overflow;
    int w = 0, h = 0;
    if (overflow != RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS)
        return 1;
    return rmgui__layout_measure_node(k, idx, box.w, box.h, &w, &h) == 0 &&
           w <= box.w && h <= box.h;
}

static void clear_dirty_children(rmgui_layout_t *k, rmgui_layout_entry_t *n)
{
    int child = n->dirty_first;
    while (child >= 0) {
        int next = k->nodes[child].dirty_next;
        k->nodes[child].dirty_next = -1;
        k->nodes[child].flags &= (uint8_t)~RMGUI__LAYOUT_FLAG_DIRTY_LINK;
        child = next;
    }
    n->dirty_first = -1;
}

static int arrange_dirty_children(rmgui_layout_t *k, rmgui_layout_entry_t *n)
{
    int child;
    for (child = n->dirty_first; child >= 0; child = k->nodes[child].dirty_next) {
        const rmgui_layout_snapshot_node_t *old = &rmgui__layout_back(k)->nodes[child];
        if (arrange_node(k, (size_t)child, old->rect, old->clip) != 0)
            return -1;
    }
    clear_dirty_children(k, n);
    return 0;
}

static void publish_a11y(rmgui_layout_t *k, size_t index, rmgui_layout_snapshot_node_t *out)
{
    const rmgui_layout_entry_t *entry = &k->nodes[index];
    const rmgui_layout_snapshot_t *front = &k->snapshots[k->front];
    rmgui_a11y_record_t *record;
    unsigned bank;
    out->parent = index == rmgui__layout_back(k)->root ? -1 : entry->parent;
    out->a11y = NULL;
    if (!entry->a11y || !out->visible)
        return;
    bank = front->generation && index < front->node_count &&
        front->nodes[index].a11y == &k->a11y_records[0][index] ? 1u : 0u;
    record = &k->a11y_records[bank][index];
    *record = *entry->a11y;
    record->states &= ~(uint32_t)RMGUI_A11Y_STATE_FOCUSED;
    if (k->focus_node == index + 1u)
        record->states |= RMGUI_A11Y_STATE_FOCUSED;
    if (entry->flags & RMGUI__LAYOUT_FLAG_FOCUSABLE)
        record->states |= RMGUI_A11Y_STATE_FOCUSABLE;
    out->a11y = record;
}

static int arrange_node_impl(rmgui_layout_t *k, size_t idx, rmgui_rect_t box, rmgui_rect_t clip)
{
    rmgui_layout_entry_t *n = &k->nodes[idx];
    rmgui_layout_snapshot_node_t *out = &rmgui__layout_back(k)->nodes[idx];
    rmgui_rect_t seen;
    int stable;
    if (box.w < n->min_w) box.w = n->min_w;
    if (box.h < n->min_h) box.h = n->min_h;
    if ((n->max_bound & RMGUI_LAYOUT_BOUND_W) &&
        box.w > rmgui__layout_max_outer_w(n, k->scale_percent))
        box.w = rmgui__layout_nonneg(rmgui__layout_max_outer_w(n, k->scale_percent));
    if ((n->max_bound & RMGUI_LAYOUT_BOUND_H) &&
        box.h > rmgui__layout_max_outer_h(n, k->scale_percent))
        box.h = rmgui__layout_nonneg(rmgui__layout_max_outer_h(n, k->scale_percent));
    if (!n->dirty && !(n->flags & RMGUI__LAYOUT_FLAG_ANCHORS) &&
        rmgui__layout_rect_equal(out->rect, box) && rmgui__layout_rect_equal(out->clip, clip))
        return 0;
    stable = !k->full_sync && !(n->dirty & RMGUI__LAYOUT_DIRTY_LAYOUT) &&
             !(n->flags & RMGUI__LAYOUT_FLAG_ANCHORS) &&
             n->kind != RMGUI_LAYOUT_NODE_KIND_SCROLL &&
             rmgui__layout_rect_equal(out->rect, box) &&
             rmgui__layout_rect_equal(out->clip, clip);
    if (stable && !(n->dirty & RMGUI__LAYOUT_DIRTY_ARRANGE)) {
        if (arrange_dirty_children(k, n) != 0)
            return -1;
        n->dirty = 0;
        return 0;
    }
    if (!fits(k, idx, box))
        return -1;
    rmgui__layout_touch(k, idx);
    if (!stable)
        memset(out, 0, sizeof *out);
    out->id = n->id;
    out->rect = box;
    out->clip = clip;
    out->clipped = !(box.x >= clip.x && box.y >= clip.y &&
                     (int64_t)box.x + box.w <= (int64_t)clip.x + clip.w &&
                     (int64_t)box.y + box.h <= (int64_t)clip.y + clip.h);
    out->overflow = n->overflow;
    out->corner_radius = n->corner_radius;
    out->shape = n->shape;
    if (out->corner_radius > box.w / 2) out->corner_radius = (uint8_t)(box.w / 2);
    if (out->corner_radius > box.h / 2) out->corner_radius = (uint8_t)(box.h / 2);
    seen = rmgui__layout_rect_intersect(box, clip);
    out->visible = !rmgui__layout_is_hidden(n) && seen.w > 0 && seen.h > 0;
    if (!k->snapshots[k->front].generation || idx >= k->snapshots[k->front].node_count ||
        out->visible != k->snapshots[k->front].nodes[idx].visible)
        k->order_dirty = 1;
    out->visual = n->visual;
    out->visual.shadow.radii = rmgui_corner_radii_uniform(out->corner_radius);
    out->visual_bounds = !out->visible
        ? (rmgui_rect_t){0, 0, 0, 0}
        : n->visual.enabled
            ? rmgui_layer_bounds(box, &out->visual.transform,
                                 out->visual.shadow.color.a ? &out->visual.shadow : NULL,
                                 n->visual.shadow.blur_px)
            : box;
    publish_a11y(k, idx, out);
    if (!stable)
        publish_image(n, box, out);
    if ((!stable && publish_text(k, n, box, out) != 0) ||
        (stable ? arrange_dirty_children(k, n) : arrange_children(k, idx, box, clip)) != 0)
        return -1;
    clear_dirty_children(k, n);
    if (!stable && (n->kind != RMGUI_LAYOUT_NODE_KIND_SCROLL || !n->scroll)) {
        publish_extent(k, idx, box, out);
    }
    n->dirty = 0;
    return 0;
}

static int arrange_node(rmgui_layout_t *k, size_t idx, rmgui_rect_t box, rmgui_rect_t clip)
{
    size_t base = k->work_used;
    int result;
    if (!rmgui__layout_work(k, 1))
        return -1;
    result = arrange_node_impl(k, idx, box, clip);
    k->work_used = base;
    return result;
}

/* Marks every bound scroll viewport whose host-driven state differs from
 * what it was last arranged with. */
static void scroll_changes(rmgui_layout_t *k)
{
    size_t i;
    for (i = 0; i < k->scroll_count; ++i) {
        const rmgui_layout_scroll_bind_t *b = &k->scroll_binds[i];
        const rmgui_scroll_t *s = &k->scrolls[i];
        if (b->node >= 0 && ((unsigned)s->axes != b->axes ||
                             (unsigned)s->scrollbar != b->scrollbar ||
                             s->offset_x != b->offset_x || s->offset_y != b->offset_y))
            rmgui__layout_mark(k, (size_t)b->node, 0);
    }
}

static int scroll_state_valid(const rmgui_layout_t *k)
{
    size_t i;
    for (i = 0; i < k->scroll_count; ++i)
        if ((unsigned)k->scrolls[i].axes > RMGUI_SCROLL_AXES_BOTH ||
            (unsigned)k->scrolls[i].scrollbar > RMGUI_SCROLL_VISIBILITY_HIDDEN)
            return 0;
    return 1;
}

int rmgui_layout_arrange(rmgui_layout_t *k, size_t root, rmgui_rect_t box)
{
    const rmgui_layout_snapshot_t *front;
    size_t i;
    if (!k || root >= k->node_count || box.w < 0 || box.h < 0 || !scroll_state_valid(k))
        return -1;
    scroll_changes(k);
    front = &k->snapshots[k->front];
    if (front->generation && front->root == root && front->node_count == k->node_count &&
        rmgui__layout_rect_equal(front->bounds, box) && !k->nodes[root].dirty) {
        k->damage_count = 0;
        k->damage_collapsed = 0;
        return 0;
    }
    if (front->root != root) {
        k->full_sync = k->order_dirty = 1;
        for (i = 0; i < k->node_count; ++i)
            k->nodes[i].dirty |= RMGUI__LAYOUT_DIRTY_ARRANGE | RMGUI__LAYOUT_DIRTY_DESCENDANT;
    }
    rmgui__layout_snapshot_sync(k);
    rmgui__layout_back(k)->root = root;
    if (arrange_node(k, root, box, box) == 0 &&
        rmgui__layout_publish(k, root, box) == 0)
        return 0;
    k->full_sync = k->order_dirty = 1;
    for (i = 0; i < k->node_count; ++i) {
        k->nodes[i].dirty = RMGUI__LAYOUT_DIRTY_ARRANGE | RMGUI__LAYOUT_DIRTY_DESCENDANT;
        k->nodes[i].text_flow_valid = 0;
    }
    return -1;
}
