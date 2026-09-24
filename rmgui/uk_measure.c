/* uk_measure.c — intrinsic measurement and the host text-measure seam
 * (#876).
 *
 * Responsibility: deterministic intrinsic measurement under integer
 * parent constraints (uk_measure/uk_measure_node) for every node kind —
 * boxes with margins and integer flex, grid column/row resolution, scroll
 * viewports, layers, text/image/button/selectable leaves with the
 * C-measured ellipsis — plus the #763 stack-sample hook owned here with
 * its setter/reader kept together.
 *
 * State/authority owner: THE owner of the #763 diagnostic hook —
 * uk_kernel_stack_sample_hook is defined here and sampled at
 * uk_measure_text_leaf (the deepest named compose level). Null unless the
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

#include "uk_kernel_internal.h"

#include <limits.h>
#include <string.h>

/* #763 diagnostic hook (see uk_measure_text_leaf). Null unless the host
 * installs one; the rmgui boundary module never does. */
void (*uk_kernel_stack_sample_hook)(void);

void uk_kernel_set_stack_sample_hook(void (*fn)(void))
{
    uk_kernel_stack_sample_hook = fn;
}

int uk_work_check(uk_kernel_t *k) {
    return k->work_check ? k->work_check(k->work_userdata) : 0;
}

static int flow_measure(void *userdata, const char *text, int font_px,
    int max_w, int *w, int *h)
{
    uk_kernel_t *k = userdata;
    if (uk_work_check(k)) return -1;
    return k->measure_text(k->measure_text_ud, text, font_px, max_w, w, h);
}

static int flow_measure_prefix(
    void *userdata, const char *text, size_t length, size_t start, size_t end,
    int font_px, void *cursor, int *w, int *h)
{
    uk_kernel_t *k = userdata;
    if (uk_work_check(k)) return -1;
    return k->measure_text_prefix(
        k->measure_text_ud, text, length, start, end, font_px, cursor, w, h);
}

int uk_measure_text_leaf(uk_kernel_t *k, const uk_node_t *n, int max_w,
                             int *out_w, int *out_h) {
    /* #763: deepest named level of the compose chain (#290: match pump ->
     * render_replay_flush_pending -> desktop_compose_canvas ->
     * wm_compose_desktop -> ui_panel_frame -> uk_arrange ->
     * uk_measure_text_leaf). The host may install a stack-sample hook here to
     * record the full C-stack depth the chain reaches, so any stack sizing
     * decision has a measured peak. Hook, not a direct call: the rmgui
     * conformance module links this file WITHOUT the diag module (its
     * object list is boundary-gated), so the kernel carries no diag
     * dependency and the hook simply stays null there. */
    if (uk_kernel_stack_sample_hook != NULL)
        uk_kernel_stack_sample_hook();
    const char *text = n->text ? n->text : "";
    int natural_w = 0, natural_h = 0;
    uk_axis_overflow_t horizontal =
        uk_overflow_axis_policy(n->overflow, 1);
    if (n->text_run_count) {
        size_t length = strlen(text), offset = 0;
        *out_w = *out_h = 0;
        do {
            uk_text_line_t line;
            if (uk_text_flow_line_prefix(
                    text, length, offset, n->font_px,
                    horizontal == UK_AXIS_OVERFLOW_WRAP ? max_w : 0,
                    flow_measure,
                    k->measure_text_prefix ? flow_measure_prefix : NULL,
                    k, &line))
                return -1;
            if (line.width > *out_w) *out_w = line.width;
            if (*out_h > INT_MAX - line.height) return -1;
            *out_h += line.height;
            offset = line.next;
        } while (offset < length);
        if (horizontal == UK_AXIS_OVERFLOW_WRAP &&
            max_w > 0 && *out_w > max_w)
            *out_w = max_w;
        if (horizontal != UK_AXIS_OVERFLOW_ELLIPSIS) return 0;
    }
    if (strlen(text) >= UK_TEXT_MEASURE_CAP ||
        uk_call_text_measure(k, n, text, 0, &natural_w, &natural_h) != 0)
        return -1;
    if (horizontal == UK_AXIS_OVERFLOW_WRAP && max_w > 0)
        return uk_call_text_measure(k, n, text, max_w, out_w, out_h);
    if (horizontal == UK_AXIS_OVERFLOW_ELLIPSIS && max_w >= 0 &&
        natural_w > max_w)
        return uk_measure_ellipsis(k, n, max_w, natural_h, out_w, out_h, NULL, NULL);
    *out_w = natural_w;
    *out_h = natural_h;
    return 0;
}


static void image_contain_size(const uk_node_t *n, int box_w, int box_h,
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
int uk_image_scale_for(const uk_node_t *n, int box_w, int box_h) {
    int by_w, by_h, scale, cap;
    if (n->image_w <= 0 || n->image_h <= 0) return 0;
    if ((n->max_bound & UK_BOUND_W) && n->max_w < box_w) box_w = n->max_w;
    if ((n->max_bound & UK_BOUND_H) && n->max_h < box_h) box_h = n->max_h;
    by_w = box_w / n->image_w;
    by_h = box_h / n->image_h;
    scale = by_w < by_h ? by_w : by_h;
    cap = n->image_max_scale > 0 ? n->image_max_scale : INT_MAX;
    if (scale > cap) scale = cap;
    return scale < 1 ? 1 : scale;
}

/* Collect a container's child indices in declaration order. */
int uk_child_list(const uk_kernel_t *k, const uk_node_t *n, int *out,
                      int *count) {
    int child;
    *count = 0;
    for (child = n->first_child; child >= 0;
         child = k->nodes[child].next_sibling) {
        if ((size_t)child >= k->node_count) return -1;
        if (*count == UK_MAX_BOX_CHILDREN) return -1;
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
static int content_box_max(const uk_node_t *n)
{
    return n->kind == UK_NODE_BUTTON;
}

/* The outer ceiling one axis' maximum puts on a node, in the box the
 * measure and the arrange both speak: for the button family the declared
 * maximum is a content-box number, so the insets are added back here. */
int uk_max_outer_w(const uk_node_t *n)
{
    if (!content_box_max(n)) return n->max_w;
    return uk_nonneg(n->max_w) + n->pad_l + n->pad_r +
           (uk_overflow_scroll_y(n->overflow) ? UK_SCROLLBAR_WIDTH : 0);
}

int uk_max_outer_h(const uk_node_t *n)
{
    if (!content_box_max(n)) return n->max_h;
    return uk_nonneg(n->max_h) + n->pad_t + n->pad_b +
           (uk_overflow_scroll_x(n->overflow) ? UK_SCROLLBAR_WIDTH : 0);
}

int uk_measure_node(uk_kernel_t *k, size_t idx, int avail_w, int avail_h,
                        int depth, int *out_w, int *out_h);

/* Resolve grid column widths against one inner width. */
int uk_grid_columns(uk_kernel_t *k, const uk_node_t *n, int inner_w,
                        int depth, int *widths, size_t *out_count) {
    const uk_grid_t *grid;
    int children[UK_MAX_BOX_CHILDREN];
    int child_count = 0, i;
    size_t count, col;
    long flex_total = 0;
    int used = 0, leftover;
    if (n->grid == 0 || n->grid > k->grid_count) return -1;
    if (uk_child_list(k, n, children, &child_count) != 0) return -1;
    grid = &k->grids[n->grid - 1];
    count = grid->column_count;
    for (col = 0; col < count; ++col) {
        widths[col] = grid->columns[col].kind == UK_GRID_FIXED
                          ? grid->columns[col].value : 0;
        if (grid->columns[col].kind == UK_GRID_FLEXIBLE)
            flex_total += grid->columns[col].value > 0
                              ? grid->columns[col].value : 1;
    }
    for (i = 0; i < child_count; ++i) {
        const uk_node_t *c = &k->nodes[children[i]];
        int cw = 0, ch = 0;
        col = (size_t)i % count;
        if (c->hidden || grid->columns[col].kind != UK_GRID_INTRINSIC) continue;
        if (uk_measure_node(k, (size_t)children[i], inner_w, 0, depth + 1, &cw,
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
            if (grid->columns[col].kind != UK_GRID_FLEXIBLE) continue;
            weight = grid->columns[col].value > 0 ? grid->columns[col].value : 1;
            share = (int)((long)leftover * weight / flex_total);
            widths[col] += share;
            assigned += share;
        }
        remainder = leftover - assigned;
        for (col = 0; col < count && remainder > 0; ++col) {
            if (grid->columns[col].kind != UK_GRID_FLEXIBLE) continue;
            widths[col]++;
            remainder--;
        }
    }
    for (col = 0; col < count; ++col) widths[col] = uk_nonneg(widths[col]);
    *out_count = count;
    return 0;
}

/* Row heights are the tallest cell each row holds; both measure and arrange
 * walk the identical order, so the two passes cannot disagree. */
int uk_grid_rows(uk_kernel_t *k, const int *widths,
                     size_t columns, int inner_h, int depth,
                     const int *children, int child_count, int *heights,
                     int *out_rows) {
    int i, rows = 0;
    for (i = 0; i < child_count; ++i) {
        const uk_node_t *c = &k->nodes[children[i]];
        size_t col = (size_t)i % columns;
        int row = i / (int)columns;
        int cw = 0, ch = 0;
        if (row >= UK_MAX_BOX_CHILDREN) return -1;
        if (row + 1 > rows) { heights[row] = 0; rows = row + 1; }
        if (c->hidden) continue;
        if (uk_measure_node(k, (size_t)children[i],
                         uk_nonneg(widths[col] - c->mar_l - c->mar_r), inner_h,
                         depth + 1, &cw, &ch) != 0) return -1;
        ch += c->mar_t + c->mar_b;
        if (ch > heights[row]) heights[row] = ch;
    }
    *out_rows = rows;
    return 0;
}

int uk_measure_node(uk_kernel_t *k, size_t idx, int avail_w, int avail_h,
                        int depth, int *out_w, int *out_h) {
    uk_node_t *n;
    uk_node_dependency_t *dependency;
    int children[UK_MAX_BOX_CHILDREN];
    int child_count = 0, i;
    int inner_w, inner_h, intrinsic_w = 0, intrinsic_h = 0, placed = 0;
    int wrap_row_w = 0, wrap_row_h = 0, wrap_rows = 0;
    int reserve_w, reserve_h;
    if (!k || idx >= k->node_count || depth > UK_MAX_DEPTH)
        return -1;
    avail_w = uk_nonneg(avail_w);
    avail_h = uk_nonneg(avail_h);
    dependency = &k->node_dependencies[idx];
    if (k->tracked_mutations &&
        !(dependency->dirty & UK_NODE_DIRTY_MEASURE) &&
        dependency->measured_revision == dependency->measure_revision &&
        dependency->measure_avail_w == avail_w &&
        dependency->measure_avail_h == avail_h) {
        *out_w = dependency->measured_w;
        *out_h = dependency->measured_h;
        return 0;
    }
    if (uk_work_check(k))
        return -1;
    k->node_work.measure_visits++;
    n = &k->nodes[idx];
    inner_w = (n->preferred_w > 0 ? n->preferred_w : avail_w);
    inner_h = (n->preferred_h > 0 ? n->preferred_h : avail_h);
    reserve_w = uk_overflow_scroll_y(n->overflow) ? UK_SCROLLBAR_WIDTH : 0;
    reserve_h = uk_overflow_scroll_x(n->overflow) ? UK_SCROLLBAR_WIDTH : 0;
    if (content_box_max(n)) {
        /* The button family: the maximum bounds the CONTENT box, so the
         * padding is added outside it. Clamping the content AFTER the pads
         * come off is what makes padding grow the button instead of eating
         * the width its label is measured at — a longer label than the
         * maximum still wraps, a larger pad never does. */
        inner_w = uk_nonneg(inner_w - n->pad_l - n->pad_r - reserve_w);
        inner_h = uk_nonneg(inner_h - n->pad_t - n->pad_b - reserve_h);
        if ((n->max_bound & UK_BOUND_W) && inner_w > n->max_w)
            inner_w = uk_nonneg(n->max_w);
        if ((n->max_bound & UK_BOUND_H) && inner_h > n->max_h)
            inner_h = uk_nonneg(n->max_h);
    } else {
        /* Every other kind keeps the maximum its callers rely on: an OUTER
         * fitting constraint (a modal pane must fit the pane it is handed,
         * a gallery leaf its column, a replay row its declared height). */
        if ((n->max_bound & UK_BOUND_W) && inner_w > n->max_w)
            inner_w = n->max_w;
        if ((n->max_bound & UK_BOUND_H) && inner_h > n->max_h)
            inner_h = n->max_h;
        inner_w = uk_nonneg(inner_w - n->pad_l - n->pad_r - reserve_w);
        inner_h = uk_nonneg(inner_h - n->pad_t - n->pad_b - reserve_h);
    }
    switch (n->kind) {
    case UK_NODE_VBOX:
    case UK_NODE_HBOX:
    case UK_NODE_LAYER:
        if (uk_child_list(k, n, children, &child_count) != 0) return -1;
        for (i = 0; i < child_count; ++i) {
            const uk_node_t *c = &k->nodes[children[i]];
            int cw = 0, ch = 0;
            if (c->hidden) continue;
            if (uk_measure_node(k, (size_t)children[i],
                             uk_nonneg(inner_w - c->mar_l - c->mar_r),
                             uk_nonneg(inner_h - c->mar_t - c->mar_b), depth + 1,
                             &cw, &ch) != 0) return -1;
            cw += c->mar_l + c->mar_r;
            ch += c->mar_t + c->mar_b;
            if (n->kind == UK_NODE_HBOX &&
                uk_overflow_axis_policy(n->overflow, 1) ==
                    UK_AXIS_OVERFLOW_WRAP) {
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
            } else if (n->kind == UK_NODE_HBOX) {
                intrinsic_w += cw + (placed > 0 ? n->gap : 0);
                if (ch > intrinsic_h) intrinsic_h = ch;
            } else if (n->kind == UK_NODE_VBOX) {
                intrinsic_h += ch + (placed > 0 ? n->gap : 0);
                if (cw > intrinsic_w) intrinsic_w = cw;
            } else {
                if (cw > intrinsic_w) intrinsic_w = cw;
                if (ch > intrinsic_h) intrinsic_h = ch;
            }
            placed++;
        }
        if (n->kind == UK_NODE_HBOX &&
            uk_overflow_axis_policy(n->overflow, 1) ==
                UK_AXIS_OVERFLOW_WRAP && placed > 0) {
            if (wrap_row_w > intrinsic_w)
                intrinsic_w = wrap_row_w;
            intrinsic_h += wrap_row_h + (wrap_rows > 0 ? n->gap : 0);
        }
        break;
    case UK_NODE_GRID: {
        int widths[UK_GRID_MAX_COLUMNS];
        int heights[UK_MAX_BOX_CHILDREN];
        size_t columns = 0, col;
        int rows = 0;
        if (uk_child_list(k, n, children, &child_count) != 0 ||
            uk_grid_columns(k, n, inner_w, depth, widths, &columns) != 0 ||
            uk_grid_rows(k, widths, columns, inner_h, depth, children,
                      child_count, heights, &rows) != 0) return -1;
        for (col = 0; col < columns; ++col) intrinsic_w += widths[col];
        intrinsic_w += k->grids[n->grid - 1].column_gap * (int)(columns - 1);
        for (i = 0; i < rows; ++i)
            intrinsic_h += heights[i] +
                           (i > 0 ? k->grids[n->grid - 1].row_gap : 0);
        break;
    }
    case UK_NODE_SCROLL:
        /* A viewport claims the space it was offered; the content extent is
         * measured during arrangement. */
        intrinsic_w = inner_w;
        intrinsic_h = inner_h;
        break;
    case UK_NODE_GRAPHIC:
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
    case UK_NODE_IMAGE:
        if (n->image_w > 0 && n->image_h > 0) {
            if (n->image_fit == UK_IMAGE_INTEGER_SCALE) {
                int scale = uk_image_scale_for(n, inner_w, inner_h);
                intrinsic_w = n->image_w * scale;
                intrinsic_h = n->image_h * scale;
            } else if (n->image_fit == UK_IMAGE_CONTAIN) {
                image_contain_size(n, inner_w, inner_h,
                                   &intrinsic_w, &intrinsic_h);
            } else {
                intrinsic_w = inner_w;
                intrinsic_h = inner_h;
            }
        }
        break;
    case UK_NODE_TEXT:
    case UK_NODE_BUTTON:
    case UK_NODE_SELECTABLE:
        if (k->measure_text != NULL &&
            (n->preferred_w <= 0 || n->preferred_h <= 0) &&
            uk_measure_text_leaf(k, n, inner_w,
                              &intrinsic_w, &intrinsic_h) != 0)
            return -1;
        break;
    case UK_NODE_FIXED:
    case UK_NODE_SPACER:
    case UK_NODE_KIND_COUNT:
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
    if (!(n->kind == UK_NODE_IMAGE &&
          n->image_fit == UK_IMAGE_INTEGER_SCALE)) {
        if ((n->max_bound & UK_BOUND_W) && *out_w > uk_max_outer_w(n))
            *out_w = uk_nonneg(uk_max_outer_w(n));
        if ((n->max_bound & UK_BOUND_H) && *out_h > uk_max_outer_h(n))
            *out_h = uk_nonneg(uk_max_outer_h(n));
    }
    dependency->measure_avail_w = avail_w;
    dependency->measure_avail_h = avail_h;
    dependency->measured_w = *out_w;
    dependency->measured_h = *out_h;
    dependency->measured_revision = dependency->measure_revision;
    dependency->dirty &= ~UK_NODE_DIRTY_MEASURE;
    uk_node_dirty_compact(k);
    return 0;
}

int uk_measure(uk_kernel_t *k, size_t index, int avail_w, int avail_h,
               int *out_w, int *out_h) {
    int w = 0, h = 0;
    if (!k || !out_w || !out_h) return -1;
    if (uk_measure_node(k, index, avail_w, avail_h, 0, &w, &h) != 0) return -1;
    *out_w = w;
    *out_h = h;
    return 0;
}
