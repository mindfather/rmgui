/* uk_measure.c — intrinsic measurement and the host text-measure seam
 * (#876).
 *
 * Responsibility: deterministic intrinsic measurement under integer
 * parent constraints (rmgui_layout_measure/rmgui__layout_measure_node) for every node kind —
 * boxes with margins and integer flex, grid column/row resolution, scroll
 * viewports, layers, text/image/button/selectable leaves with the
 * C-measured ellipsis — plus the #763 stack-sample hook owned here with
 * its setter/reader kept together.
 *
 * State/authority owner: THE owner of the #763 diagnostic hook —
 * rmgui__layout_stack_sample_hook is defined here and sampled at
 * rmgui__layout_measure_text_leaf (the deepest named compose level). Null unless the
 * host installs one; the rmgui boundary module relies on that default.
 *
 * Dependencies: libc only, the measure seams in uk_kernel.h, the shared
 * textflow helpers and the node bookkeeping through uk_kernel_internal.h.
 *
 * Boundary: library-side (rmgui), pure metrics — no geometry is written
 * back to the tree; arrangement is uk_arrange.c.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876), the #763 hook block included.
 */

#include "layout_internal.h"

#include <limits.h>
#include <string.h>

/* #763 diagnostic hook (see rmgui__layout_measure_text_leaf). Null unless the host
 * installs one; the rmgui boundary module never does. */
void (*rmgui__layout_stack_sample_hook)(void);

void rmgui_layout_set_stack_sample_hook(void (*fn)(void))
{
    rmgui__layout_stack_sample_hook = fn;
}

int rmgui__layout_work_check(rmgui_layout_t *k) {
    return k->work_check ? k->work_check(k->work_userdata) : 0;
}

static int flow_measure(void *userdata, const char *text, int font_px,
    int max_w, int *w, int *h)
{
    rmgui_layout_t *k = userdata;
    if (rmgui__layout_work_check(k)) return -1;
    return k->measure_text(k->measure_text_ud, text, font_px, max_w, w, h);
}

static int flow_measure_prefix(
    void *userdata, const char *text, size_t length, size_t start, size_t end,
    int font_px, void *cursor, int *w, int *h)
{
    rmgui_layout_t *k = userdata;
    if (rmgui__layout_work_check(k)) return -1;
    return k->measure_text_prefix(
        k->measure_text_ud, text, length, start, end, font_px, cursor, w, h);
}

int rmgui__layout_measure_text_leaf(rmgui_layout_t *k, const rmgui_layout_node_t *n, int max_w,
                             int *out_w, int *out_h) {
    /* #763: deepest named level of the compose chain (#290: match pump ->
     * render_replay_flush_pending -> desktop_compose_canvas ->
     * wm_compose_desktop -> ui_panel_frame -> rmgui_layout_arrange ->
     * rmgui__layout_measure_text_leaf). The host may install a stack-sample hook here to
     * record the full C-stack depth the chain reaches, so any stack sizing
     * decision has a measured peak. Hook, not a direct call: the rmgui
     * conformance module links this file WITHOUT the diag module (its
     * object list is boundary-gated), so the kernel carries no diag
     * dependency and the hook simply stays null there. */
    if (rmgui__layout_stack_sample_hook != NULL)
        rmgui__layout_stack_sample_hook();
    const char *text = n->text ? n->text : "";
    int natural_w = 0, natural_h = 0;
    rmgui_layout_axis_overflow_t horizontal =
        rmgui_layout_overflow_axis_policy(n->overflow, 1);
    if (n->text_run_count) {
        size_t length = strlen(text), offset = 0;
        *out_w = *out_h = 0;
        do {
            rmgui_text_line_t line;
            if (rmgui_text_flow_line_prefix(
                    text, length, offset, n->font_px,
                    horizontal == RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP ? max_w : 0,
                    flow_measure,
                    k->measure_text_prefix ? flow_measure_prefix : NULL,
                    k, &line))
                return -1;
            if (line.width > *out_w) *out_w = line.width;
            if (*out_h > INT_MAX - line.height) return -1;
            *out_h += line.height;
            offset = line.next;
        } while (offset < length);
        if (horizontal == RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP &&
            max_w > 0 && *out_w > max_w)
            *out_w = max_w;
        if (horizontal != RMGUI_LAYOUT_AXIS_OVERFLOW_ELLIPSIS) return 0;
    }
    if (strlen(text) >= RMGUI_TEXT_MEASURE_CAP ||
        rmgui__layout_measure_text(k, n, text, 0, &natural_w, &natural_h) != 0)
        return -1;
    if (horizontal == RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP && max_w > 0)
        return rmgui__layout_measure_text(k, n, text, max_w, out_w, out_h);
    if (horizontal == RMGUI_LAYOUT_AXIS_OVERFLOW_ELLIPSIS && max_w >= 0 &&
        natural_w > max_w)
        return rmgui__layout_measure_ellipsis(k, n, max_w, natural_h, out_w, out_h, NULL, NULL);
    *out_w = natural_w;
    *out_h = natural_h;
    return 0;
}


static void image_contain_size(const rmgui_layout_node_t *n, int box_w, int box_h,
                               int *out_w, int *out_h) {
    long long by_width_h;
    long long by_height_w;
    if (!n || n->image_w <= 0 || n->image_h <= 0 ||
        box_w <= 0 || box_h <= 0) {
        *out_w = 0;
        *out_h = 0;
        return;
    }
    by_width_h = (long long)box_w * n->image_h / n->image_w;
    if (by_width_h <= box_h) {
        *out_w = box_w;
        *out_h = (int)by_width_h;
    } else {
        by_height_w = (long long)box_h * n->image_w / n->image_h;
        *out_w = (int)by_height_w;
        *out_h = box_h;
    }
}
/* The integer scale a source image may take inside `box`. `max_bound` caps
 * the scale here rather than cropping the arranged box: scale 1 is the floor,
 * so a bound narrower than one source pixel grid overflows by design and the
 * host's clip rectangle -- not a truncated measurement -- hides the excess. */
int rmgui__layout_image_scale(const rmgui_layout_node_t *n, int box_w, int box_h) {
    int by_w, by_h, scale, cap;
    if (n->image_w <= 0 || n->image_h <= 0) return 0;
    if ((n->max_bound & RMGUI_LAYOUT_BOUND_W) && n->max_w < box_w) box_w = n->max_w;
    if ((n->max_bound & RMGUI_LAYOUT_BOUND_H) && n->max_h < box_h) box_h = n->max_h;
    by_w = box_w / n->image_w;
    by_h = box_h / n->image_h;
    scale = by_w < by_h ? by_w : by_h;
    cap = n->image_max_scale > 0 ? n->image_max_scale : INT_MAX;
    if (scale > cap) scale = cap;
    return scale < 1 ? 1 : scale;
}

/* Collect a container's child indices in declaration order. */
int rmgui__layout_children(const rmgui_layout_t *k, const rmgui_layout_node_t *n, int *out,
                      int *count) {
    int child;
    *count = 0;
    for (child = n->first_child; child >= 0;
         child = k->nodes[child].next_sibling) {
        if ((size_t)child >= k->node_count) return -1;
        if (*count == RMGUI_LAYOUT_MAX_BOX_CHILDREN) return -1;
        out[(*count)++] = child;
    }
    return 0;
}

/*
 * Which kinds read their maximum as a bound on the CONTENT box.
 *
 * Operator ruling (2026-09-16): "padding should grow a button, it should not
 * force text to wrap itself." A maximum that bounds the outer box makes a
 * pad eat the width the label is measured at, so raising the padding wraps
 * the label instead of growing the element. For the button family the
 * maximum therefore bounds the content, and the padding plus any scrollbar
 * reserve are added outside it: wrapping stays reachable only by content
 * longer than the maximum.
 *
 * Deliberately NOT every kind. Elsewhere a maximum is a FITTING constraint
 * the callers depend on — the bug-report pane (program/uk_bugreport.c)
 * must fit the pane it is handed, a replay row its declared height — and
 * growing those past their ceiling would push them out of the box they
 * were given.
 *
 * An authored program's maximum, by contrast, IS an outer number its
 * layout depends on — winrates pins a padded character BUTTON to 25 to sit
 * flush with the labels beside it — so uk_runtime.c takes the insets off
 * the authored maximum before the node reaches here, and this rule adds
 * exactly them back.
 */
static int content_box_max(const rmgui_layout_node_t *n)
{
    return n->kind == RMGUI_LAYOUT_NODE_KIND_BUTTON;
}

/* The outer ceiling one axis' maximum puts on a node, in the box the
 * measure and the arrange both speak: for the button family the declared
 * maximum is a content-box number, so the insets are added back here. */
int rmgui__layout_max_outer_w(const rmgui_layout_node_t *n)
{
    if (!content_box_max(n)) return n->max_w;
    return rmgui__layout_nonneg(n->max_w) + n->pad_l + n->pad_r +
           (rmgui__layout_scrolls_y(n->overflow) ? RMGUI_SCROLL_BAR_WIDTH : 0);
}

int rmgui__layout_max_outer_h(const rmgui_layout_node_t *n)
{
    if (!content_box_max(n)) return n->max_h;
    return rmgui__layout_nonneg(n->max_h) + n->pad_t + n->pad_b +
           (rmgui__layout_scrolls_x(n->overflow) ? RMGUI_SCROLL_BAR_WIDTH : 0);
}

int rmgui__layout_measure_node(rmgui_layout_t *k, size_t idx, int avail_w, int avail_h,
                        int depth, int *out_w, int *out_h);

/* Resolve grid column widths against one inner width. */
int rmgui__layout_grid_columns(rmgui_layout_t *k, const rmgui_layout_node_t *n, int inner_w,
                        int depth, int *widths, size_t *out_count) {
    const rmgui_layout_grid_t *grid;
    int children[RMGUI_LAYOUT_MAX_BOX_CHILDREN];
    int child_count = 0, i;
    size_t count, col;
    long flex_total = 0;
    int used = 0, leftover;
    if (n->grid == 0 || n->grid > k->grid_count) return -1;
    if (rmgui__layout_children(k, n, children, &child_count) != 0) return -1;
    grid = &k->grids[n->grid - 1];
    count = grid->column_count;
    for (col = 0; col < count; ++col) {
        widths[col] = grid->columns[col].kind == RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED
                          ? grid->columns[col].value : 0;
        if (grid->columns[col].kind == RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE)
            flex_total += grid->columns[col].value > 0
                              ? grid->columns[col].value : 1;
    }
    for (i = 0; i < child_count; ++i) {
        const rmgui_layout_node_t *c = &k->nodes[children[i]];
        int cw = 0, ch = 0;
        col = (size_t)i % count;
        if (c->hidden || grid->columns[col].kind != RMGUI_LAYOUT_GRID_COLUMN_KIND_INTRINSIC) continue;
        if (rmgui__layout_measure_node(k, (size_t)children[i], inner_w, 0, depth + 1, &cw,
                         &ch) != 0) return -1;
        cw += c->mar_l + c->mar_r;
        if (cw > widths[col]) widths[col] = cw;
    }
    for (col = 0; col < count; ++col) used += widths[col];
    leftover = inner_w - used - grid->column_gap * (int)(count - 1);
    if (leftover > 0 && flex_total > 0) {
        int assigned = 0, remainder;
        for (col = 0; col < count; ++col) {
            int weight, share;
            if (grid->columns[col].kind != RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE) continue;
            weight = grid->columns[col].value > 0 ? grid->columns[col].value : 1;
            share = (int)((long)leftover * weight / flex_total);
            widths[col] += share;
            assigned += share;
        }
        remainder = leftover - assigned;
        for (col = 0; col < count && remainder > 0; ++col) {
            if (grid->columns[col].kind != RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE) continue;
            widths[col]++;
            remainder--;
        }
    }
    for (col = 0; col < count; ++col) widths[col] = rmgui__layout_nonneg(widths[col]);
    *out_count = count;
    return 0;
}

/* Row heights are the tallest cell each row holds; both measure and arrange
 * walk the identical order, so the two passes cannot disagree. */
int rmgui__layout_grid_rows(rmgui_layout_t *k, const int *widths,
                     size_t columns, int inner_h, int depth,
                     const int *children, int child_count, int *heights,
                     int *out_rows) {
    int i, rows = 0;
    for (i = 0; i < child_count; ++i) {
        const rmgui_layout_node_t *c = &k->nodes[children[i]];
        size_t col = (size_t)i % columns;
        int row = i / (int)columns;
        int cw = 0, ch = 0;
        if (row >= RMGUI_LAYOUT_MAX_BOX_CHILDREN) return -1;
        if (row + 1 > rows) { heights[row] = 0; rows = row + 1; }
        if (c->hidden) continue;
        if (rmgui__layout_measure_node(k, (size_t)children[i],
                         rmgui__layout_nonneg(widths[col] - c->mar_l - c->mar_r), inner_h,
                         depth + 1, &cw, &ch) != 0) return -1;
        ch += c->mar_t + c->mar_b;
        if (ch > heights[row]) heights[row] = ch;
    }
    *out_rows = rows;
    return 0;
}

int rmgui__layout_measure_node(rmgui_layout_t *k, size_t idx, int avail_w, int avail_h,
                        int depth, int *out_w, int *out_h) {
    rmgui_layout_node_t *n;
    rmgui_layout_dependency_t *dependency;
    int children[RMGUI_LAYOUT_MAX_BOX_CHILDREN];
    int child_count = 0, i;
    int inner_w, inner_h, intrinsic_w = 0, intrinsic_h = 0, placed = 0;
    int wrap_row_w = 0, wrap_row_h = 0, wrap_rows = 0;
    int reserve_w, reserve_h;
    if (!k || idx >= k->node_count || depth > RMGUI_LAYOUT_MAX_DEPTH)
        return -1;
    avail_w = rmgui__layout_nonneg(avail_w);
    avail_h = rmgui__layout_nonneg(avail_h);
    dependency = &k->node_dependencies[idx];
    if (k->tracked_mutations &&
        !(dependency->dirty & RMGUI_LAYOUT_DIRTY_MEASURE) &&
        dependency->measured_revision == dependency->measure_revision &&
        dependency->measure_avail_w == avail_w &&
        dependency->measure_avail_h == avail_h) {
        *out_w = dependency->measured_w;
        *out_h = dependency->measured_h;
        return 0;
    }
    if (rmgui__layout_work_check(k))
        return -1;
    k->node_work.measure_visits++;
    n = &k->nodes[idx];
    inner_w = (n->preferred_w > 0 ? n->preferred_w : avail_w);
    inner_h = (n->preferred_h > 0 ? n->preferred_h : avail_h);
    reserve_w = rmgui__layout_scrolls_y(n->overflow) ? RMGUI_SCROLL_BAR_WIDTH : 0;
    reserve_h = rmgui__layout_scrolls_x(n->overflow) ? RMGUI_SCROLL_BAR_WIDTH : 0;
    if (content_box_max(n)) {
        /* The button family: the maximum bounds the CONTENT box, so the
         * padding is added outside it. Clamping the content AFTER the pads
         * come off is what makes padding grow the button instead of eating
         * the width its label is measured at — a longer label than the
         * maximum still wraps, a larger pad never does. */
        inner_w = rmgui__layout_nonneg(inner_w - n->pad_l - n->pad_r - reserve_w);
        inner_h = rmgui__layout_nonneg(inner_h - n->pad_t - n->pad_b - reserve_h);
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_W) && inner_w > n->max_w)
            inner_w = rmgui__layout_nonneg(n->max_w);
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_H) && inner_h > n->max_h)
            inner_h = rmgui__layout_nonneg(n->max_h);
    } else {
        /* Every other kind keeps the maximum its callers rely on: an OUTER
         * fitting constraint (a modal pane must fit the pane it is handed,
         * a gallery leaf its column, a replay row its declared height). */
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_W) && inner_w > n->max_w)
            inner_w = n->max_w;
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_H) && inner_h > n->max_h)
            inner_h = n->max_h;
        inner_w = rmgui__layout_nonneg(inner_w - n->pad_l - n->pad_r - reserve_w);
        inner_h = rmgui__layout_nonneg(inner_h - n->pad_t - n->pad_b - reserve_h);
    }
    switch (n->kind) {
    case RMGUI_LAYOUT_NODE_KIND_VBOX:
    case RMGUI_LAYOUT_NODE_KIND_HBOX:
    case RMGUI_LAYOUT_NODE_KIND_LAYER:
        if (rmgui__layout_children(k, n, children, &child_count) != 0) return -1;
        for (i = 0; i < child_count; ++i) {
            const rmgui_layout_node_t *c = &k->nodes[children[i]];
            int cw = 0, ch = 0;
            if (c->hidden) continue;
            if (rmgui__layout_measure_node(k, (size_t)children[i],
                             rmgui__layout_nonneg(inner_w - c->mar_l - c->mar_r),
                             rmgui__layout_nonneg(inner_h - c->mar_t - c->mar_b), depth + 1,
                             &cw, &ch) != 0) return -1;
            cw += c->mar_l + c->mar_r;
            ch += c->mar_t + c->mar_b;
            if (n->kind == RMGUI_LAYOUT_NODE_KIND_HBOX &&
                rmgui_layout_overflow_axis_policy(n->overflow, 1) ==
                    RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP) {
                if (cw > inner_w)
                    cw = inner_w;
                if (wrap_row_w > 0 &&
                    wrap_row_w + n->gap + cw > inner_w) {
                    if (wrap_row_w > intrinsic_w)
                        intrinsic_w = wrap_row_w;
                    intrinsic_h += wrap_row_h +
                                   (wrap_rows > 0 ? n->gap : 0);
                    wrap_rows++;
                    wrap_row_w = 0;
                    wrap_row_h = 0;
                }
                wrap_row_w += cw + (wrap_row_w > 0 ? n->gap : 0);
                if (ch > wrap_row_h)
                    wrap_row_h = ch;
            } else if (n->kind == RMGUI_LAYOUT_NODE_KIND_HBOX) {
                intrinsic_w += cw + (placed > 0 ? n->gap : 0);
                if (ch > intrinsic_h) intrinsic_h = ch;
            } else if (n->kind == RMGUI_LAYOUT_NODE_KIND_VBOX) {
                intrinsic_h += ch + (placed > 0 ? n->gap : 0);
                if (cw > intrinsic_w) intrinsic_w = cw;
            } else {
                if (cw > intrinsic_w) intrinsic_w = cw;
                if (ch > intrinsic_h) intrinsic_h = ch;
            }
            placed++;
        }
        if (n->kind == RMGUI_LAYOUT_NODE_KIND_HBOX &&
            rmgui_layout_overflow_axis_policy(n->overflow, 1) ==
                RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP && placed > 0) {
            if (wrap_row_w > intrinsic_w)
                intrinsic_w = wrap_row_w;
            intrinsic_h += wrap_row_h + (wrap_rows > 0 ? n->gap : 0);
        }
        break;
    case RMGUI_LAYOUT_NODE_KIND_GRID: {
        int widths[RMGUI_LAYOUT_GRID_MAX_COLUMNS];
        int heights[RMGUI_LAYOUT_MAX_BOX_CHILDREN];
        size_t columns = 0, col;
        int rows = 0;
        if (rmgui__layout_children(k, n, children, &child_count) != 0 ||
            rmgui__layout_grid_columns(k, n, inner_w, depth, widths, &columns) != 0 ||
            rmgui__layout_grid_rows(k, widths, columns, inner_h, depth, children,
                      child_count, heights, &rows) != 0) return -1;
        for (col = 0; col < columns; ++col) intrinsic_w += widths[col];
        intrinsic_w += k->grids[n->grid - 1].column_gap * (int)(columns - 1);
        for (i = 0; i < rows; ++i)
            intrinsic_h += heights[i] +
                           (i > 0 ? k->grids[n->grid - 1].row_gap : 0);
        break;
    }
    case RMGUI_LAYOUT_NODE_KIND_SCROLL:
        /* A viewport claims the space it was offered; the content extent is
         * measured during arrangement. */
        intrinsic_w = inner_w;
        intrinsic_h = inner_h;
        break;
    case RMGUI_LAYOUT_NODE_KIND_GRAPHIC:
        if (n->image_w > 0 && n->image_h > 0 && inner_w && inner_h) {
            intrinsic_w = inner_w;
            intrinsic_h = (int)((int64_t)inner_w * n->image_h / n->image_w);
            if (intrinsic_h > inner_h) {
                intrinsic_h = inner_h;
                intrinsic_w = (int)((int64_t)inner_h * n->image_w / n->image_h);
            }
            if (!intrinsic_w) intrinsic_w = 1;
            if (!intrinsic_h) intrinsic_h = 1;
        }
        break;
    case RMGUI_LAYOUT_NODE_KIND_IMAGE:
        if (n->image_w > 0 && n->image_h > 0) {
            if (n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE) {
                int scale = rmgui__layout_image_scale(n, inner_w, inner_h);
                intrinsic_w = n->image_w * scale;
                intrinsic_h = n->image_h * scale;
            } else if (n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_CONTAIN) {
                image_contain_size(n, inner_w, inner_h,
                                   &intrinsic_w, &intrinsic_h);
            } else {
                intrinsic_w = inner_w;
                intrinsic_h = inner_h;
            }
        }
        break;
    case RMGUI_LAYOUT_NODE_KIND_TEXT:
    case RMGUI_LAYOUT_NODE_KIND_BUTTON:
    case RMGUI_LAYOUT_NODE_KIND_SELECTABLE:
        if (k->measure_text != NULL &&
            (n->preferred_w <= 0 || n->preferred_h <= 0) &&
            rmgui__layout_measure_text_leaf(k, n, inner_w,
                              &intrinsic_w, &intrinsic_h) != 0)
            return -1;
        break;
    case RMGUI_LAYOUT_NODE_KIND_FIXED:
    case RMGUI_LAYOUT_NODE_KIND_SPACER:
    case RMGUI_LAYOUT_NODE_KIND_COUNT:
    default:
        break;
    }
    *out_w = n->preferred_w > 0
                 ? n->preferred_w
                 : intrinsic_w + n->pad_l + n->pad_r + reserve_w;
    *out_h = n->preferred_h > 0
                 ? n->preferred_h
                 : intrinsic_h + n->pad_t + n->pad_b + reserve_h;
    if (*out_w < n->min_w) *out_w = n->min_w;
    if (*out_h < n->min_h) *out_h = n->min_h;
    if (!(n->kind == RMGUI_LAYOUT_NODE_KIND_IMAGE &&
          n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE)) {
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_W) && *out_w > rmgui__layout_max_outer_w(n))
            *out_w = rmgui__layout_nonneg(rmgui__layout_max_outer_w(n));
        if ((n->max_bound & RMGUI_LAYOUT_BOUND_H) && *out_h > rmgui__layout_max_outer_h(n))
            *out_h = rmgui__layout_nonneg(rmgui__layout_max_outer_h(n));
    }
    dependency->measure_avail_w = avail_w;
    dependency->measure_avail_h = avail_h;
    dependency->measured_w = *out_w;
    dependency->measured_h = *out_h;
    dependency->measured_revision = dependency->measure_revision;
    dependency->dirty &= ~RMGUI_LAYOUT_DIRTY_MEASURE;
    rmgui__layout_dirty_compact(k);
    return 0;
}

int rmgui_layout_measure(rmgui_layout_t *k, size_t index, int avail_w, int avail_h,
               int *out_w, int *out_h) {
    int w = 0, h = 0;
    if (!k || !out_w || !out_h) return -1;
    if (rmgui__layout_measure_node(k, index, avail_w, avail_h, 0, &w, &h) != 0) return -1;
    *out_w = w;
    *out_h = h;
    return 0;
}
