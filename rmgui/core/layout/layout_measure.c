/* layout_measure.c — intrinsic measurement of every node kind under an
 * integer constraint, with a per-node cache keyed on the constraint axes the
 * node's result actually reads. */
#include "layout_internal.h"

#define READS_W 1u
#define READS_H 2u

static int is_button(const rmgui_layout_entry_t *e)
{
    return e->kind == RMGUI_LAYOUT_NODE_KIND_BUTTON;
}

int rmgui__layout_max_outer_w(const rmgui_layout_entry_t *e, int scale_percent)
{
    if (!is_button(e))
        return e->max_w;
    return rmgui__layout_int((int64_t)e->max_w + e->pad_l + e->pad_r +
                             rmgui__layout_reserve_w(e->overflow, scale_percent));
}

int rmgui__layout_max_outer_h(const rmgui_layout_entry_t *e, int scale_percent)
{
    if (!is_button(e))
        return e->max_h;
    return rmgui__layout_int((int64_t)e->max_h + e->pad_t + e->pad_b +
                             rmgui__layout_reserve_h(e->overflow, scale_percent));
}

/* A maximum below one source pixel grid still yields scale 1: the excess is
 * the clip's to hide. */
int rmgui__layout_image_scale(const rmgui_layout_entry_t *e, int box_w, int box_h)
{
    int by_w, by_h, scale;
    if (e->image_w <= 0 || e->image_h <= 0)
        return 0;
    if ((e->max_bound & RMGUI_LAYOUT_BOUND_W) && e->max_w < box_w) box_w = e->max_w;
    if ((e->max_bound & RMGUI_LAYOUT_BOUND_H) && e->max_h < box_h) box_h = e->max_h;
    if (box_w == RMGUI__LAYOUT_UNBOUNDED && box_h == RMGUI__LAYOUT_UNBOUNDED)
        return 1;
    by_w = box_w == RMGUI__LAYOUT_UNBOUNDED ? INT_MAX : box_w / e->image_w;
    by_h = box_h == RMGUI__LAYOUT_UNBOUNDED ? INT_MAX : box_h / e->image_h;
    scale = by_w < by_h ? by_w : by_h;
    if (e->image_max_scale > 0 && scale > e->image_max_scale)
        scale = e->image_max_scale;
    return scale < 1 ? 1 : scale;
}

/* The artwork's aspect fitted inside the box. An unbounded axis does not
 * limit the fit; with both unbounded the fit is the source size. */
static void image_contain_size(const rmgui_layout_entry_t *e, int box_w, int box_h,
                               int *out_w, int *out_h)
{
    if (e->image_w <= 0 || e->image_h <= 0 || box_w <= 0 || box_h <= 0) {
        *out_w = *out_h = 0;
        return;
    }
    if (box_w == RMGUI__LAYOUT_UNBOUNDED && box_h == RMGUI__LAYOUT_UNBOUNDED) {
        box_w = e->image_w;
        box_h = e->image_h;
    }
    if (box_w != RMGUI__LAYOUT_UNBOUNDED &&
        (box_h == RMGUI__LAYOUT_UNBOUNDED ||
         (int64_t)box_w * e->image_h / e->image_w <= box_h)) {
        *out_w = box_w;
        *out_h = rmgui__layout_int((int64_t)box_w * e->image_h / e->image_w);
    } else {
        *out_w = rmgui__layout_int((int64_t)box_h * e->image_w / e->image_h);
        *out_h = box_h;
    }
}

int rmgui__layout_grid_columns(rmgui_layout_t *k, size_t idx, int inner_w,
                               int *widths, size_t *out_count)
{
    const rmgui_layout_entry_t *n = &k->nodes[idx];
    const rmgui_layout_grid_t *grid = &k->grids[n->grid - 1u];
    size_t count = grid->column_count, col;
    int64_t flex_total = 0, used = 0, leftover;
    int child, i = 0;
    for (col = 0; col < count; ++col) {
        const rmgui_layout_grid_column_t *c = &grid->columns[col];
        widths[col] = c->kind == RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED ? c->value : 0;
        if (c->kind == RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE)
            flex_total += c->value > 0 ? c->value : 1;
    }
    for (child = n->first_child; child >= 0; child = k->nodes[child].next_sibling, ++i) {
        const rmgui_layout_entry_t *c = &k->nodes[child];
        int cw = 0, ch = 0;
        col = (size_t)i % count;
        if (rmgui__layout_is_hidden(c) ||
            grid->columns[col].kind != RMGUI_LAYOUT_GRID_COLUMN_KIND_INTRINSIC)
            continue;
        if (rmgui__layout_measure_node(k, (size_t)child, inner_w, 0, &cw, &ch) != 0)
            return -1;
        cw = rmgui__layout_int((int64_t)cw + c->mar_l + c->mar_r);
        if (cw > widths[col])
            widths[col] = cw;
    }
    for (col = 0; col < count; ++col)
        used += widths[col];
    leftover = (int64_t)inner_w - used - (int64_t)grid->column_gap * (int64_t)(count - 1u);
    if (inner_w != RMGUI__LAYOUT_UNBOUNDED && leftover > 0 && flex_total > 0) {
        int64_t assigned = 0, remainder;
        for (col = 0; col < count; ++col) {
            int64_t share;
            if (grid->columns[col].kind != RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE)
                continue;
            share = leftover * (grid->columns[col].value > 0 ? grid->columns[col].value : 1) /
                    flex_total;
            widths[col] = rmgui__layout_int(widths[col] + share);
            assigned += share;
        }
        remainder = leftover - assigned;
        for (col = 0; col < count && remainder > 0; ++col) {
            if (grid->columns[col].kind != RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE)
                continue;
            widths[col]++;
            remainder--;
        }
    }
    for (col = 0; col < count; ++col)
        widths[col] = rmgui__layout_nonneg(widths[col]);
    *out_count = count;
    return 0;
}

/* Measure and arrange walk cells in the same order, so both passes agree. */
int rmgui__layout_grid_rows(rmgui_layout_t *k, size_t idx, const int *widths,
                            size_t columns, int inner_h, int *heights, int *out_rows)
{
    int child, i = 0, rows = 0;
    for (child = k->nodes[idx].first_child; child >= 0;
         child = k->nodes[child].next_sibling, ++i) {
        const rmgui_layout_entry_t *c = &k->nodes[child];
        size_t col = (size_t)i % columns;
        int row = i / (int)columns;
        int cw = 0, ch = 0;
        if (row + 1 > rows) {
            heights[row] = 0;
            rows = row + 1;
        }
        if (rmgui__layout_is_hidden(c))
            continue;
        if (rmgui__layout_measure_node(k, (size_t)child,
                rmgui__layout_nonneg(widths[col] - c->mar_l - c->mar_r), inner_h,
                &cw, &ch) != 0)
            return -1;
        ch = rmgui__layout_int((int64_t)ch + c->mar_t + c->mar_b);
        if (ch > heights[row])
            heights[row] = ch;
    }
    *out_rows = rows;
    return 0;
}

/* Which constraint axes node `e`'s measurement depends on. */
static unsigned measure_reads(const rmgui_layout_t *k, const rmgui_layout_entry_t *e)
{
    unsigned reads;
    switch (e->kind) {
    case RMGUI_LAYOUT_NODE_KIND_TEXT:
    case RMGUI_LAYOUT_NODE_KIND_BUTTON:
    case RMGUI_LAYOUT_NODE_KIND_SELECTABLE: {
        rmgui_layout_axis_overflow_t x = rmgui__layout_axis_policy(e->overflow, RMGUI_LAYOUT_AXIS_X);
        reads = k->measure_text && (x == RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP ||
                                    x == RMGUI_LAYOUT_AXIS_OVERFLOW_ELLIPSIS)
                    ? READS_W : 0u;
        break;
    }
    case RMGUI_LAYOUT_NODE_KIND_FIXED:
    case RMGUI_LAYOUT_NODE_KIND_SPACER:
        reads = 0u;
        break;
    default:
        reads = READS_W | READS_H;
        break;
    }
    if (e->preferred_w > 0) reads &= ~READS_W;
    if (e->preferred_h > 0) reads &= ~READS_H;
    return reads;
}

static int measure_grid_impl(rmgui_layout_t *k, size_t idx, int inner_w, int inner_h,
                             int *out_w, int *out_h, int *widths, int *heights)
{
    const rmgui_layout_grid_t *grid = &k->grids[k->nodes[idx].grid - 1u];
    size_t columns = 0, col;
    int rows = 0, i;
    int64_t w = 0, h = 0;
    if (rmgui__layout_grid_columns(k, idx, inner_w, widths, &columns) != 0 ||
        rmgui__layout_grid_rows(k, idx, widths, columns, inner_h, heights, &rows) != 0)
        return -1;
    for (col = 0; col < columns; ++col)
        w += widths[col];
    w += (int64_t)grid->column_gap * (int64_t)(columns - 1u);
    for (i = 0; i < rows; ++i)
        h += heights[i] + (i > 0 ? grid->row_gap : 0);
    *out_w = rmgui__layout_int(w);
    *out_h = rmgui__layout_int(h);
    return 0;
}

static int measure_grid(rmgui_layout_t *k, size_t idx, int inner_w, int inner_h,
                         int *out_w, int *out_h)
{
    size_t base = k->work_used;
    size_t columns = k->grids[k->nodes[idx].grid - 1u].column_count;
    size_t rows = k->nodes[idx].child_count;
    int *scratch = rmgui__layout_work(k, columns + rows);
    int result;
    if (!scratch)
        return -1;
    result = measure_grid_impl(k, idx, inner_w, inner_h, out_w, out_h,
                               scratch, scratch + columns);
    k->work_used = base;
    return result;
}

/* Boxes and layers: children measured at the inner size less their margins. */
static int measure_box(rmgui_layout_t *k, size_t idx, int inner_w, int inner_h,
                       int *out_w, int *out_h)
{
    const rmgui_layout_entry_t *n = &k->nodes[idx];
    int wrap = n->kind == RMGUI_LAYOUT_NODE_KIND_HBOX &&
               rmgui__layout_axis_policy(n->overflow, RMGUI_LAYOUT_AXIS_X) ==
                   RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP;
    int64_t w = 0, h = 0, row_w = 0, row_h = 0;
    int child, placed = 0, rows = 0;
    for (child = n->first_child; child >= 0; child = k->nodes[child].next_sibling) {
        const rmgui_layout_entry_t *c = &k->nodes[child];
        int cw = 0, ch = 0;
        int64_t ow, oh;
        if (rmgui__layout_is_hidden(c))
            continue;
        if (rmgui__layout_measure_node(k, (size_t)child,
                rmgui__layout_avail_less(inner_w, (int64_t)c->mar_l + c->mar_r),
                rmgui__layout_avail_less(inner_h, (int64_t)c->mar_t + c->mar_b), &cw, &ch) != 0)
            return -1;
        ow = (int64_t)cw + c->mar_l + c->mar_r;
        oh = (int64_t)ch + c->mar_t + c->mar_b;
        if (wrap && inner_w != RMGUI__LAYOUT_UNBOUNDED) {
            if (ow > inner_w)
                ow = inner_w;
            if (row_w > 0 && row_w + n->gap + ow > inner_w) {
                if (row_w > w) w = row_w;
                h += row_h + (rows > 0 ? n->gap : 0);
                rows++;
                row_w = row_h = 0;
            }
            row_w += ow + (row_w > 0 ? n->gap : 0);
            if (oh > row_h) row_h = oh;
        } else if (n->kind == RMGUI_LAYOUT_NODE_KIND_HBOX) {
            w += ow + (placed > 0 ? n->gap : 0);
            if (oh > h) h = oh;
        } else if (n->kind == RMGUI_LAYOUT_NODE_KIND_VBOX) {
            h += oh + (placed > 0 ? n->gap : 0);
            if (ow > w) w = ow;
        } else {
            if (ow > w) w = ow;
            if (oh > h) h = oh;
        }
        placed++;
    }
    if (wrap && inner_w != RMGUI__LAYOUT_UNBOUNDED && placed > 0) {
        if (row_w > w) w = row_w;
        h += row_h + (rows > 0 ? n->gap : 0);
    }
    *out_w = rmgui__layout_int(w);
    *out_h = rmgui__layout_int(h);
    return 0;
}

/* A viewport claims the space it is offered; its content extent is resolved
 * during arrangement. On an unbounded axis it takes its content's natural
 * extent, 0 without shown content. */
static int measure_viewport(rmgui_layout_t *k, size_t idx, int inner_w, int inner_h,
                            int *out_w, int *out_h)
{
    int child = k->nodes[idx].first_child, cw = 0, ch = 0;
    int free_w = inner_w == RMGUI__LAYOUT_UNBOUNDED, free_h = inner_h == RMGUI__LAYOUT_UNBOUNDED;
    if ((free_w || free_h) && child >= 0 && !rmgui__layout_is_hidden(&k->nodes[child]) &&
        rmgui__layout_measure_node(k, (size_t)child, inner_w, inner_h, &cw, &ch) != 0)
        return -1;
    *out_w = free_w ? cw : inner_w;
    *out_h = free_h ? ch : inner_h;
    return 0;
}

static int measure_content(rmgui_layout_t *k, size_t idx, int inner_w, int inner_h,
                           int *out_w, int *out_h)
{
    const rmgui_layout_entry_t *n = &k->nodes[idx];
    *out_w = *out_h = 0;
    switch (n->kind) {
    case RMGUI_LAYOUT_NODE_KIND_VBOX:
    case RMGUI_LAYOUT_NODE_KIND_HBOX:
    case RMGUI_LAYOUT_NODE_KIND_LAYER:
        return measure_box(k, idx, inner_w, inner_h, out_w, out_h);
    case RMGUI_LAYOUT_NODE_KIND_GRID:
        return measure_grid(k, idx, inner_w, inner_h, out_w, out_h);
    case RMGUI_LAYOUT_NODE_KIND_SCROLL:
        return measure_viewport(k, idx, inner_w, inner_h, out_w, out_h);
    case RMGUI_LAYOUT_NODE_KIND_GRAPHIC:
        image_contain_size(n, inner_w, inner_h, out_w, out_h);
        if (*out_w || *out_h) {
            if (!*out_w) *out_w = 1;
            if (!*out_h) *out_h = 1;
        }
        return 0;
    case RMGUI_LAYOUT_NODE_KIND_IMAGE:
        if (n->image_w <= 0 || n->image_h <= 0)
            return 0;
        if (n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE) {
            int scale = rmgui__layout_image_scale(n, inner_w, inner_h);
            *out_w = rmgui__layout_int((int64_t)n->image_w * scale);
            *out_h = rmgui__layout_int((int64_t)n->image_h * scale);
        } else if (n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_CONTAIN ||
                   inner_w == RMGUI__LAYOUT_UNBOUNDED || inner_h == RMGUI__LAYOUT_UNBOUNDED) {
            image_contain_size(n, inner_w, inner_h, out_w, out_h);
        } else {
            *out_w = inner_w;
            *out_h = inner_h;
        }
        return 0;
    case RMGUI_LAYOUT_NODE_KIND_TEXT:
    case RMGUI_LAYOUT_NODE_KIND_BUTTON:
    case RMGUI_LAYOUT_NODE_KIND_SELECTABLE:
        if (!k->measure_text || (n->preferred_w > 0 && n->preferred_h > 0))
            return 0;
        return rmgui__layout_measure_text_leaf(k, n, inner_w, out_w, out_h);
    default:
        return 0;
    }
}

/* The content box a node offers its content under (avail_w, avail_h). For
 * BUTTON the maximum bounds the content box after the insets come off, so
 * padding grows the button instead of narrowing its label. */
static void inner_box(const rmgui_layout_entry_t *n, int avail_w, int avail_h,
                      int scale_percent, int *inner_w, int *inner_h)
{
    int w = n->preferred_w > 0 ? n->preferred_w : avail_w;
    int h = n->preferred_h > 0 ? n->preferred_h : avail_h;
    int64_t insets_w = (int64_t)n->pad_l + n->pad_r +
                       rmgui__layout_reserve_w(n->overflow, scale_percent);
    int64_t insets_h = (int64_t)n->pad_t + n->pad_b +
                       rmgui__layout_reserve_h(n->overflow, scale_percent);
    if (is_button(n)) {
        w = rmgui__layout_avail_less(w, insets_w);
        h = rmgui__layout_avail_less(h, insets_h);
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_W) && w > n->max_w) w = n->max_w;
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_H) && h > n->max_h) h = n->max_h;
    } else {
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_W) && w > n->max_w) w = n->max_w;
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_H) && h > n->max_h) h = n->max_h;
        w = rmgui__layout_avail_less(w, insets_w);
        h = rmgui__layout_avail_less(h, insets_h);
    }
    *inner_w = w;
    *inner_h = h;
}

static int measure_node(rmgui_layout_t *k, size_t idx, int avail_w, int avail_h,
                         int *out_w, int *out_h)
{
    rmgui_layout_entry_t *n = &k->nodes[idx];
    unsigned reads = measure_reads(k, n);
    int32_t key_w, key_h;
    int inner_w, inner_h, content_w = 0, content_h = 0;
    int64_t w, h;
    avail_w = rmgui__layout_nonneg(avail_w);
    avail_h = rmgui__layout_nonneg(avail_h);
    key_w = (reads & READS_W) ? avail_w : -1;
    key_h = (reads & READS_H) ? avail_h : -1;
    if (n->measure_avail_w == key_w && n->measure_avail_h == key_h) {
        *out_w = n->measured_w;
        *out_h = n->measured_h;
        return 0;
    }
    inner_box(n, avail_w, avail_h, k->scale_percent, &inner_w, &inner_h);
    if ((n->preferred_w <= 0 || n->preferred_h <= 0) &&
        measure_content(k, idx, inner_w, inner_h, &content_w, &content_h) != 0)
        return -1;
    w = n->preferred_w > 0 ? n->preferred_w
        : (int64_t)content_w + n->pad_l + n->pad_r +
          rmgui__layout_reserve_w(n->overflow, k->scale_percent);
    h = n->preferred_h > 0 ? n->preferred_h
        : (int64_t)content_h + n->pad_t + n->pad_b +
          rmgui__layout_reserve_h(n->overflow, k->scale_percent);
    if (w < n->min_w) w = n->min_w;
    if (h < n->min_h) h = n->min_h;
    if (!(n->kind == RMGUI_LAYOUT_NODE_KIND_IMAGE &&
          n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE)) {
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_W) &&
            w > rmgui__layout_max_outer_w(n, k->scale_percent))
            w = rmgui__layout_nonneg(rmgui__layout_max_outer_w(n, k->scale_percent));
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_H) &&
            h > rmgui__layout_max_outer_h(n, k->scale_percent))
            h = rmgui__layout_nonneg(rmgui__layout_max_outer_h(n, k->scale_percent));
    }
    *out_w = rmgui__layout_int(w);
    *out_h = rmgui__layout_int(h);
    n->measure_avail_w = key_w;
    n->measure_avail_h = key_h;
    n->measured_w = *out_w;
    n->measured_h = *out_h;
    return 0;
}

int rmgui__layout_measure_node(rmgui_layout_t *k, size_t idx, int avail_w, int avail_h,
                               int *out_w, int *out_h)
{
    size_t base = k->work_used;
    int result;
    if (!rmgui__layout_work(k, 1))
        return -1;
    result = measure_node(k, idx, avail_w, avail_h, out_w, out_h);
    k->work_used = base;
    return result;
}
