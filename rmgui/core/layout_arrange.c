/* uk_arrange.c — arrangement traversal and its rollback scratch (#876).
 *
 * Responsibility: rmgui_layout_arrange walks the measured tree top-down, placing
 * children by alignment and main-axis policy, shrinking flex children
 * into the available box, resolving grids and scroll viewports, clipping
 * against half-open overflow rectangles, and stamping the legacy node
 * geometry — then asks uk_snapshot.c to publish the immutable generation
 * and rolls the arena back if publication is rejected.
 *
 * State/authority owner: THE single BSS owner of the arrange rollback
 * scratch — g_arrange_saved_nodes, g_arrange_saved_scrolls,
 * g_arrange_saved_dependencies, g_arrange_saved_dirty,
 * g_arrange_saved_work, g_arrange_saved_revision are defined here and
 * nowhere else; no other unit reads them.
 *
 * Dependencies: libc only, rmgui__layout_measure_node and the family bookkeeping
 * through uk_kernel_internal.h, snapshot publication as a call.
 *
 * Boundary: library-side (rmgui); traversal is here, PUBLICATION is
 * uk_snapshot.c's — the split's named seam. No rendering, no allocation.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876), BSS group included.
 */

#include "layout_internal.h"

#include <string.h>

rmgui_rect_t rmgui__layout_rect(int x, int y, int w, int h) {
    rmgui_rect_t r;
    r.x = x; r.y = y; r.w = rmgui__layout_nonneg(w); r.h = rmgui__layout_nonneg(h);
    return r;
}

rmgui_rect_t rmgui__layout_rect_intersect(rmgui_rect_t a, rmgui_rect_t b) {
    int x0 = a.x > b.x ? a.x : b.x;
    int y0 = a.y > b.y ? a.y : b.y;
    int x1 = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    return rmgui__layout_rect(x0, y0, x1 - x0, y1 - y0);
}
static rmgui_rect_t rect_clip_overflow(rmgui_rect_t clip, rmgui_rect_t box,
                                    rmgui_layout_overflow_t overflow)
{
    int x0 = clip.x, y0 = clip.y;
    int x1 = clip.x + clip.w, y1 = clip.y + clip.h;
    if (rmgui_layout_overflow_axis_policy(overflow, 1) !=
        RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS) {
        if (x0 < box.x) x0 = box.x;
        if (x1 > box.x + box.w) x1 = box.x + box.w;
    }
    if (rmgui_layout_overflow_axis_policy(overflow, 0) !=
        RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS) {
        if (y0 < box.y) y0 = box.y;
        if (y1 > box.y + box.h) y1 = box.y + box.h;
    }
    return rmgui__layout_rect(x0, y0, x1 - x0, y1 - y0);
}


static int arrange_node(rmgui_layout_t *k, size_t idx, int x, int y, int w, int h,
                        rmgui_rect_t clip, int depth);

/* Offset of `size` inside `extent` for one alignment. */
int rmgui__layout_align_offset(rmgui_layout_align_t align, int extent, int size) {
    switch (align) {
    case RMGUI_LAYOUT_ALIGN_CENTER: return rmgui__layout_nonneg(extent - size) / 2;
    case RMGUI_LAYOUT_ALIGN_END: return rmgui__layout_nonneg(extent - size);
    case RMGUI_LAYOUT_ALIGN_START:
    case RMGUI_LAYOUT_ALIGN_STRETCH:
    default: return 0;
    }
}

/*
 * Reduce flexible box children to their declared minimum on the main axis.
 * Fixed children (flex == 0) retain their measured size. Saturated children
 * leave the remaining deficit for the other flexible siblings, mirroring the
 * weighted positive-space distribution in arrange_box().
 */
static int shrink_flex_children(const rmgui_layout_t *k, const int *order,
                                int count, int horizontal, int *sizes,
                                int deficit)
{
    while (deficit > 0) {
        long flex_total = 0;
        int assigned = 0;
        int i;

        for (i = 0; i < count; ++i) {
            const rmgui_layout_node_t *child = &k->nodes[order[i]];
            int minimum = (horizontal ? child->min_w : child->min_h) +
                          (horizontal ? child->mar_l + child->mar_r
                                      : child->mar_t + child->mar_b);
            if (child->flex > 0 && sizes[i] > minimum)
                flex_total += child->flex;
        }
        if (flex_total == 0)
            break;
        for (i = 0; i < count; ++i) {
            const rmgui_layout_node_t *child = &k->nodes[order[i]];
            int minimum = (horizontal ? child->min_w : child->min_h) +
                          (horizontal ? child->mar_l + child->mar_r
                                      : child->mar_t + child->mar_b);
            int capacity = sizes[i] - minimum;
            int share;

            if (child->flex == 0 || capacity <= 0)
                continue;
            share = (int)((long)deficit * (long)child->flex / flex_total);
            if (share > capacity)
                share = capacity;
            sizes[i] -= share;
            assigned += share;
        }
        if (assigned == 0) {
            for (i = 0; i < count && assigned < deficit; ++i) {
                const rmgui_layout_node_t *child = &k->nodes[order[i]];
                int minimum =
                    (horizontal ? child->min_w : child->min_h) +
                    (horizontal ? child->mar_l + child->mar_r
                                : child->mar_t + child->mar_b);
                if (child->flex > 0 && sizes[i] > minimum) {
                    --sizes[i];
                    ++assigned;
                }
            }
        }
        deficit -= assigned;
    }
    return deficit;
}



static int arrange_box(rmgui_layout_t *k, size_t idx, rmgui_rect_t clip, int depth) {
    rmgui_layout_node_t *n = &k->nodes[idx];
    int horizontal = n->kind == RMGUI_LAYOUT_NODE_KIND_HBOX;
    int inner_x = n->x + n->pad_l, inner_y = n->y + n->pad_t;
    int inner_w = rmgui__layout_nonneg(n->w - n->pad_l - n->pad_r -
                         (rmgui__layout_scrolls_y(n->overflow)
                              ? RMGUI_SCROLL_BAR_WIDTH : 0));
    int inner_h = rmgui__layout_nonneg(n->h - n->pad_t - n->pad_b -
                         (rmgui__layout_scrolls_x(n->overflow)
                              ? RMGUI_SCROLL_BAR_WIDTH : 0));
    int main_extent = horizontal ? inner_w : inner_h;
    int cross_extent = horizontal ? inner_h : inner_w;
    int all[RMGUI_LAYOUT_MAX_BOX_CHILDREN], order[RMGUI_LAYOUT_MAX_BOX_CHILDREN];
    int sizes[RMGUI_LAYOUT_MAX_BOX_CHILDREN], crosses[RMGUI_LAYOUT_MAX_BOX_CHILDREN];
    int all_count = 0, count = 0, i, total = 0, leftover, cursor;
    int extra_gap = 0;
    long flex_total = 0;
    if (rmgui__layout_children(k, n, all, &all_count) != 0) return -1;
    for (i = 0; i < all_count; ++i) {
        const rmgui_layout_node_t *c = &k->nodes[all[i]];
        int cw = 0, ch = 0;
        if (c->hidden) continue;
        if (rmgui__layout_measure_node(k, (size_t)all[i],
                         rmgui__layout_nonneg(inner_w - c->mar_l - c->mar_r),
                         rmgui__layout_nonneg(inner_h - c->mar_t - c->mar_b), depth + 1,
                         &cw, &ch) != 0) return -1;
        order[count] = all[i];
        sizes[count] = horizontal ? cw + c->mar_l + c->mar_r
                                  : ch + c->mar_t + c->mar_b;
        crosses[count] = horizontal ? ch : cw;
        flex_total += c->flex;
        total += sizes[count];
        count++;
    }
    if (horizontal &&
        rmgui_layout_overflow_axis_policy(n->overflow, 1) ==
            RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP) {
        int row_start = 0;
        int row_y = inner_y;
        while (row_start < count) {
            int row_end = row_start;
            int row_w = 0;
            int row_h = 0;
            int row_x;
            while (row_end < count) {
                const rmgui_layout_node_t *c = &k->nodes[order[row_end]];
                int item_w = sizes[row_end] > inner_w
                                 ? inner_w : sizes[row_end];
                int item_h = crosses[row_end] + c->mar_t + c->mar_b;
                if (row_end > row_start &&
                    row_w + n->gap + item_w > inner_w)
                    break;
                row_w += item_w + (row_end > row_start ? n->gap : 0);
                if (item_h > row_h)
                    row_h = item_h;
                sizes[row_end] = item_w;
                ++row_end;
            }
            row_x = inner_x;
            if (n->main_align == RMGUI_LAYOUT_MAIN_ALIGN_CENTER)
                row_x += rmgui__layout_nonneg(inner_w - row_w) / 2;
            else if (n->main_align == RMGUI_LAYOUT_MAIN_ALIGN_END)
                row_x += rmgui__layout_nonneg(inner_w - row_w);
            for (i = row_start; i < row_end; ++i) {
                const rmgui_layout_node_t *c = &k->nodes[order[i]];
                int cw = rmgui__layout_nonneg(sizes[i] - c->mar_l - c->mar_r);
                int ch = n->align == RMGUI_LAYOUT_ALIGN_STRETCH
                             ? rmgui__layout_nonneg(row_h - c->mar_t - c->mar_b)
                             : crosses[i];
                int cy = row_y + c->mar_t +
                         rmgui__layout_align_offset(n->align,
                                      rmgui__layout_nonneg(row_h - c->mar_t - c->mar_b),
                                      ch);
                if (arrange_node(k, (size_t)order[i],
                                 row_x + c->mar_l, cy, cw, ch,
                                 clip, depth + 1) != 0)
                    return -1;
                row_x += sizes[i] + n->gap;
            }
            row_y += row_h + n->gap;
            row_start = row_end;
        }
        return 0;
    }
    if (count == 0) return 0;
    total += n->gap * (count - 1);
    leftover = main_extent - total;
    if (leftover < 0 &&
        rmgui_layout_overflow_axis_policy(n->overflow, horizontal) ==
            RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS)
        return -1;
    if (leftover < 0 && flex_total > 0) {
        int deficit = shrink_flex_children(k, order, count, horizontal, sizes,
                                           -leftover);
        leftover = -deficit;
    } else if (leftover > 0 && flex_total > 0) {
        int assigned = 0, remainder;
        for (i = 0; i < count; ++i) {
            const rmgui_layout_node_t *c = &k->nodes[order[i]];
            int share;
            if (c->flex == 0) continue;
            share = (int)((long)leftover * (long)c->flex / flex_total);
            sizes[i] += share;
            assigned += share;
        }
        remainder = leftover - assigned;
        for (i = 0; i < count && remainder > 0; ++i) {
            if (k->nodes[order[i]].flex == 0) continue;
            sizes[i]++;
            remainder--;
        }
        leftover = 0;
    }
    if (leftover < 0) leftover = 0;
    cursor = horizontal ? inner_x : inner_y;
    switch (n->main_align) {
    case RMGUI_LAYOUT_MAIN_ALIGN_CENTER: cursor += (leftover + 1) / 2; break;
    case RMGUI_LAYOUT_MAIN_ALIGN_END: cursor += leftover; break;
    case RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN:
        if (count > 1) extra_gap = leftover / (count - 1);
        break;
    case RMGUI_LAYOUT_MAIN_ALIGN_START:
    default: break;
    }
    for (i = 0; i < count; ++i) {
        const rmgui_layout_node_t *c = &k->nodes[order[i]];
        int main_lead = horizontal ? c->mar_l : c->mar_t;
        int main_trail = horizontal ? c->mar_r : c->mar_b;
        int cross_lead = horizontal ? c->mar_t : c->mar_l;
        int cross_trail = horizontal ? c->mar_b : c->mar_r;
        int main_size = rmgui__layout_nonneg(sizes[i] - main_lead - main_trail);
        int cross_avail = rmgui__layout_nonneg(cross_extent - cross_lead - cross_trail);
        int cross_size = n->align == RMGUI_LAYOUT_ALIGN_STRETCH ? cross_avail : crosses[i];
        int cross_pos, cx, cy, cw, ch;
        if (horizontal) {
            if ((c->max_bound & RMGUI_LAYOUT_BOUND_H) && cross_size > rmgui__layout_max_outer_h(c))
                cross_size = rmgui__layout_nonneg(rmgui__layout_max_outer_h(c));
        } else if ((c->max_bound & RMGUI_LAYOUT_BOUND_W) &&
                   cross_size > rmgui__layout_max_outer_w(c)) {
            cross_size = rmgui__layout_nonneg(rmgui__layout_max_outer_w(c));
        }
        cross_pos = (horizontal ? inner_y : inner_x) + cross_lead +
                    rmgui__layout_align_offset(n->align, cross_avail, cross_size);
        cx = horizontal ? cursor + main_lead : cross_pos;
        cy = horizontal ? cross_pos : cursor + main_lead;
        cw = horizontal ? main_size : cross_size;
        ch = horizontal ? cross_size : main_size;
        if (arrange_node(k, (size_t)order[i], cx, cy, cw, ch, clip,
                         depth + 1) != 0) return -1;
        cursor += sizes[i] + n->gap + extra_gap;
    }
    return 0;
}

static int arrange_grid(rmgui_layout_t *k, size_t idx, rmgui_rect_t clip, int depth) {
    rmgui_layout_node_t *n = &k->nodes[idx];
    const rmgui_layout_grid_t *grid;
    int widths[RMGUI_LAYOUT_GRID_MAX_COLUMNS];
    int heights[RMGUI_LAYOUT_MAX_BOX_CHILDREN];
    int children[RMGUI_LAYOUT_MAX_BOX_CHILDREN];
    int inner_x = n->x + n->pad_l, inner_y = n->y + n->pad_t;
    int inner_w = rmgui__layout_nonneg(n->w - n->pad_l - n->pad_r -
                         (rmgui__layout_scrolls_y(n->overflow)
                              ? RMGUI_SCROLL_BAR_WIDTH : 0));
    int inner_h = rmgui__layout_nonneg(n->h - n->pad_t - n->pad_b -
                         (rmgui__layout_scrolls_x(n->overflow)
                              ? RMGUI_SCROLL_BAR_WIDTH : 0));
    size_t columns = 0, col;
    int child_count = 0, rows = 0, i, row_y = inner_y, row = 0;
    if (rmgui__layout_children(k, n, children, &child_count) != 0 ||
        rmgui__layout_grid_columns(k, n, inner_w, depth, widths, &columns) != 0 ||
        rmgui__layout_grid_rows(k, widths, columns, inner_h, depth, children, child_count,
                  heights, &rows) != 0) return -1;
    grid = &k->grids[n->grid - 1];
    for (i = 0; i < child_count; ++i) {
        const rmgui_layout_node_t *c = &k->nodes[children[i]];
        int cw = 0, ch = 0, cell_w, cell_h, cell_x = inner_x;
        size_t before;
        col = (size_t)i % columns;
        if (i / (int)columns != row) {
            row = i / (int)columns;
            row_y += heights[row - 1] + grid->row_gap;
        }
        for (before = 0; before < col; ++before)
            cell_x += widths[before] + grid->column_gap;
        if (c->hidden) continue;
        cell_w = rmgui__layout_nonneg(widths[col] - c->mar_l - c->mar_r);
        cell_h = rmgui__layout_nonneg(heights[row] - c->mar_t - c->mar_b);
        if (rmgui__layout_measure_node(k, (size_t)children[i], cell_w, inner_h, depth + 1,
                         &cw, &ch) != 0) return -1;
        if (n->align == RMGUI_LAYOUT_ALIGN_STRETCH) ch = cell_h;
        if (arrange_node(k, (size_t)children[i], cell_x + c->mar_l,
                         row_y + c->mar_t + rmgui__layout_align_offset(n->align, cell_h, ch),
                         cell_w, ch, clip, depth + 1) != 0) return -1;
    }
    return 0;
}

static int arrange_scroll(rmgui_layout_t *k, size_t idx, rmgui_rect_t clip,
                          int depth) {
    rmgui_layout_node_t *n = &k->nodes[idx];
    rmgui_scroll_t *s = rmgui_layout_scroll_state(k, n->scroll);
    int child = n->first_child;
    int content_w = 0, content_h = 0, viewport_w = n->w, viewport_h = n->h;
    int scroll_x, scroll_y, bar_v = 0, bar_h = 0, max_x;
    if (child < 0) return 0;
    if ((size_t)child >= k->node_count) return -1;
    if (s == NULL)
        return arrange_node(k, (size_t)child, n->x, n->y, n->w, n->h,
                            rmgui__layout_rect_intersect(clip, rmgui__layout_rect(n->x, n->y, n->w,
                                                           n->h)),
                            depth + 1);
    if (rmgui__layout_measure_node(k, (size_t)child, n->w, n->h, depth + 1, &content_w,
                     &content_h) != 0) return -1;
    scroll_x = s->axes == RMGUI_SCROLL_AXES_X || s->axes == RMGUI_SCROLL_AXES_BOTH;
    scroll_y = s->axes == RMGUI_SCROLL_AXES_Y || s->axes == RMGUI_SCROLL_AXES_BOTH;
    if (s->scrollbar != RMGUI_SCROLL_VISIBILITY_HIDDEN) {
        bar_v = scroll_y &&
                (s->scrollbar == RMGUI_SCROLL_VISIBILITY_ALWAYS || content_h > n->h);
        bar_h = scroll_x &&
                (s->scrollbar == RMGUI_SCROLL_VISIBILITY_ALWAYS || content_w > n->w);
        if (bar_v) viewport_w = rmgui__layout_nonneg(n->w - RMGUI_SCROLL_BAR_WIDTH);
        if (bar_h) viewport_h = rmgui__layout_nonneg(n->h - RMGUI_SCROLL_BAR_WIDTH);
    }
    max_x = scroll_x ? rmgui__layout_nonneg(content_w - viewport_w) : 0;
    s->offset_x = rmgui__layout_clamp(s->offset_x, 0, max_x);
    s->content_w = content_w;
    s->viewport_w = viewport_w;
    if (bar_v)
        rmgui_scroll_layout(s, content_h, viewport_h,
                               n->x + viewport_w, n->y, viewport_h);
    else {
        s->content_h = content_h;
        s->viewport_h = viewport_h;
        s->offset_y = 0;
        s->bar_x = s->bar_y = s->bar_w = s->bar_h = 0;
        s->thumb_x = s->thumb_y = s->thumb_w = s->thumb_h = 0;
        s->drag_y = 0;
    }
    return arrange_node(k, (size_t)child, n->x - s->offset_x,
                        n->y - s->offset_y,
                        scroll_x && content_w > viewport_w ? content_w
                                                           : viewport_w,
                        scroll_y && content_h > viewport_h ? content_h
                                                           : viewport_h,
                        rmgui__layout_rect_intersect(clip, rmgui__layout_rect(n->x, n->y, viewport_w,
                                                       viewport_h)),
                        depth + 1);
}

/* The graphic and its fitted siblings share this exact reference rectangle.
 * Unlike indexed image containment, authored artwork uses floor dimensions. */
rmgui_rect_t rmgui__layout_artwork_rect(const rmgui_layout_node_t *n)
{
    int w = rmgui__layout_nonneg(n->w - n->pad_l - n->pad_r);
    int h = rmgui__layout_nonneg(n->h - n->pad_t - n->pad_b);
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
    return rmgui__layout_rect(n->x + n->pad_l + (w - fw) / 2,
                     n->y + n->pad_t + (h - fh) / 2, fw, fh);
}

static int arrange_layer(rmgui_layout_t *k, size_t idx, rmgui_rect_t clip,
                         int depth) {
    rmgui_layout_node_t *n = &k->nodes[idx];
    int children[RMGUI_LAYOUT_MAX_BOX_CHILDREN];
    int inner_x = n->x + n->pad_l, inner_y = n->y + n->pad_t;
    int inner_w = rmgui__layout_nonneg(n->w - n->pad_l - n->pad_r -
                         (rmgui__layout_scrolls_y(n->overflow)
                              ? RMGUI_SCROLL_BAR_WIDTH : 0));
    int inner_h = rmgui__layout_nonneg(n->h - n->pad_t - n->pad_b -
                         (rmgui__layout_scrolls_x(n->overflow)
                              ? RMGUI_SCROLL_BAR_WIDTH : 0));
    int child_count = 0, i;
    if (rmgui__layout_children(k, n, children, &child_count) != 0) return -1;
    for (i = 0; i < child_count; ++i) {
        rmgui_layout_node_t *c = &k->nodes[children[i]];
        int cw = 0, ch = 0, cx, cy, avail_w, avail_h;
        if (c->hidden) continue;
        const rmgui_layout_overlay_t *overlay = c->overlay && c->overlay <= k->overlay_count ?
            &k->overlays[c->overlay - 1] : NULL;
        rmgui_rect_t area = overlay && overlay->desktop ? k->desktop_bounds :
            rmgui__layout_rect(inner_x, inner_y, inner_w, inner_h);
        if (overlay && overlay->desktop && (area.w <= 0 || area.h <= 0)) return -1;
        avail_w = rmgui__layout_nonneg(area.w - c->mar_l - c->mar_r);
        avail_h = rmgui__layout_nonneg(area.h - c->mar_t - c->mar_b);
        if (rmgui__layout_measure_node(k, (size_t)children[i], avail_w, avail_h, depth + 1,
                         &cw, &ch) != 0) return -1;
        if (c->align_h == RMGUI_LAYOUT_ALIGN_STRETCH) cw = avail_w;
        if (c->align_v == RMGUI_LAYOUT_ALIGN_STRETCH) ch = avail_h;
        if ((c->max_bound & RMGUI_LAYOUT_BOUND_W) && cw > rmgui__layout_max_outer_w(c))
            cw = rmgui__layout_nonneg(rmgui__layout_max_outer_w(c));
        if ((c->max_bound & RMGUI_LAYOUT_BOUND_H) && ch > rmgui__layout_max_outer_h(c))
            ch = rmgui__layout_nonneg(rmgui__layout_max_outer_h(c));
        cx = inner_x + c->mar_l + rmgui__layout_align_offset(c->align_h, avail_w, cw);
        cy = inner_y + c->mar_t + rmgui__layout_align_offset(c->align_v, avail_h, ch);
        if (c->overlay != 0 && c->overlay <= k->overlay_count) {
            const rmgui_layout_overlay_t *o = &k->overlays[c->overlay - 1];
            const rmgui_layout_node_t *anchor = o->anchor_id != 0
                                          ? rmgui_layout_node_find(k, o->anchor_id)
                                          : NULL;
            if (anchor != NULL) {
                switch (o->placement) {
                case RMGUI_LAYOUT_PLACE_ABOVE:
                    cx = anchor->x; cy = anchor->y - ch; break;
                case RMGUI_LAYOUT_PLACE_AFTER:
                    cx = anchor->x + anchor->w; cy = anchor->y; break;
                case RMGUI_LAYOUT_PLACE_BEFORE:
                    cx = anchor->x - cw; cy = anchor->y; break;
                case RMGUI_LAYOUT_PLACE_BELOW:
                default:
                    cx = anchor->x; cy = anchor->y + anchor->h; break;
                }
                /* Placement is a preference: an overlay that would leave the
                 * layer flips to the anchor's opposite edge, then clamps. */
                if (o->placement == RMGUI_LAYOUT_PLACE_BELOW &&
                    cy + ch > area.y + area.h) cy = anchor->y - ch;
                else if (o->placement == RMGUI_LAYOUT_PLACE_ABOVE && cy < area.y)
                    cy = anchor->y + anchor->h;
                else if (o->placement == RMGUI_LAYOUT_PLACE_AFTER &&
                         cx + cw > area.x + area.w) cx = anchor->x - cw;
                else if (o->placement == RMGUI_LAYOUT_PLACE_BEFORE && cx < area.x)
                    cx = anchor->x + anchor->w;
                if (o->pointer) {
                    cx = o->pointer_x;
                    cy = o->pointer_y;
                }
                cx = rmgui__layout_clamp(cx, area.x, area.x + rmgui__layout_nonneg(area.w - cw));
                cy = rmgui__layout_clamp(cy, area.y, area.y + rmgui__layout_nonneg(area.h - ch));
            }
        }
        if (c->fitted_anchor) {
            const rmgui_layout_node_t *anchor = rmgui_layout_node_find(k, c->fitted_anchor);
            if (!anchor || anchor->kind != RMGUI_LAYOUT_NODE_KIND_GRAPHIC ||
                anchor->parent != (int)idx || anchor >= c ||
                c->fitted_y < 0 || c->fitted_y > 1000 ||
                c->fitted_right < 0 || c->fitted_right > 256) return -1;
            rmgui_rect_t fitted = rmgui__layout_artwork_rect(anchor);
            cx = fitted.x + fitted.w - c->fitted_right - cw;
            cy = fitted.y + (int)((int64_t)fitted.h * c->fitted_y / 1000);
        }
        if (arrange_node(k, (size_t)children[i], cx, cy, cw, ch,
                         overlay && overlay->desktop ? area : clip,
                         depth + 1) != 0) return -1;
    }
    return 0;
}

static int arrange_node(rmgui_layout_t *k, size_t idx, int x, int y, int w, int h,
                        rmgui_rect_t clip, int depth) {
    rmgui_layout_node_t *n;
    rmgui_layout_dependency_t *dependency;
    rmgui_rect_t inherited;
    int reserve_w, reserve_h, result = 0;
    unsigned desktop;
    if (idx >= k->node_count || w < 0 || h < 0 || depth > RMGUI_LAYOUT_MAX_DEPTH)
        return -1;
    n = &k->nodes[idx];
    dependency = &k->node_dependencies[idx];
    desktop = (n->parent >= 0 && k->nodes[n->parent].desktop) ||
        (n->overlay && n->overlay <= k->overlay_count &&
         k->overlays[n->overlay - 1].desktop);
    if (w < n->min_w) w = n->min_w;
    if (h < n->min_h) h = n->min_h;
    /* The same ceiling the measure used, or the two passes disagree and the
     * content is squashed back into a box it was not measured for. */
    if ((n->max_bound & RMGUI_LAYOUT_BOUND_W) && w > rmgui__layout_max_outer_w(n))
        w = rmgui__layout_nonneg(rmgui__layout_max_outer_w(n));
    if ((n->max_bound & RMGUI_LAYOUT_BOUND_H) && h > rmgui__layout_max_outer_h(n))
        h = rmgui__layout_nonneg(rmgui__layout_max_outer_h(n));
    if (k->tracked_mutations &&
        !(dependency->dirty & RMGUI_LAYOUT_DIRTY_ARRANGE) &&
        dependency->arranged_revision == dependency->arrange_revision &&
        dependency->arranged_rect.x == x &&
        dependency->arranged_rect.y == y &&
        dependency->arranged_rect.w == w &&
        dependency->arranged_rect.h == h &&
        dependency->arranged_clip.x == clip.x &&
        dependency->arranged_clip.y == clip.y &&
        dependency->arranged_clip.w == clip.w &&
        dependency->arranged_clip.h == clip.h &&
        n->desktop == desktop)
        return 0;
    if (rmgui__layout_work_check(k))
        return -1;
    k->node_work.arrange_visits++;
    n->desktop = desktop;
    if (rmgui_layout_overflow_axis_policy(n->overflow, 1) ==
            RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS ||
        rmgui_layout_overflow_axis_policy(n->overflow, 0) ==
            RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS) {
        int measured_w = 0, measured_h = 0;
        if (rmgui__layout_measure_node(k, idx, w, h, depth, &measured_w, &measured_h) != 0 ||
            (rmgui_layout_overflow_axis_policy(n->overflow, 1) ==
                 RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS && measured_w > w) ||
            (rmgui_layout_overflow_axis_policy(n->overflow, 0) ==
                 RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS && measured_h > h))
            return -1;
    }
    n->x = x; n->y = y; n->w = w; n->h = h;
    n->clip_x = clip.x; n->clip_y = clip.y;
    n->clip_w = clip.w; n->clip_h = clip.h;
    n->clipped = !(x >= clip.x && y >= clip.y &&
                   (long long)x + w <= (long long)clip.x + clip.w &&
                   (long long)y + h <= (long long)clip.y + clip.h);
    n->text_truncated = 0;
    n->text_bytes = n->text ? (unsigned)strlen(n->text) : 0;
    n->text_ellipsis = 0;
    if (n->kind == RMGUI_LAYOUT_NODE_KIND_IMAGE)
        n->image_scale = n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE
                             ? rmgui__layout_image_scale(n, w, h) : 0;
    if (rmgui_layout_overflow_axis_policy(n->overflow, 1) ==
            RMGUI_LAYOUT_AXIS_OVERFLOW_ELLIPSIS && rmgui__layout_is_text_leaf(n->kind) &&
        k->measure_text != NULL && n->text != NULL) {
        int natural_w = 0, natural_h = 0;
        int text_w = rmgui__layout_nonneg(w - n->pad_l - n->pad_r);
        if (rmgui__layout_measure_text(k, n, n->text, 0,
                              &natural_w, &natural_h) != 0)
            return -1;
        n->text_truncated = natural_w > text_w;
        if (n->text_truncated &&
            rmgui__layout_measure_ellipsis(k, n, text_w, natural_h, &natural_w, &natural_h,
                             &n->text_bytes, &n->text_ellipsis) != 0)
            return -1;
    }
    reserve_w = rmgui__layout_scrolls_y(n->overflow) ? RMGUI_SCROLL_BAR_WIDTH : 0;
    reserve_h = rmgui__layout_scrolls_x(n->overflow) ? RMGUI_SCROLL_BAR_WIDTH : 0;
    inherited = rect_clip_overflow(
        clip, rmgui__layout_rect(x, y, rmgui__layout_nonneg(w - reserve_w),
                        rmgui__layout_nonneg(h - reserve_h)), n->overflow);
    switch (n->kind) {
    case RMGUI_LAYOUT_NODE_KIND_VBOX:
    case RMGUI_LAYOUT_NODE_KIND_HBOX:
        result = arrange_box(k, idx, inherited, depth);
        break;
    case RMGUI_LAYOUT_NODE_KIND_GRID:
        result = arrange_grid(k, idx, inherited, depth);
        break;
    case RMGUI_LAYOUT_NODE_KIND_SCROLL:
        result = arrange_scroll(k, idx, clip, depth);
        break;
    case RMGUI_LAYOUT_NODE_KIND_LAYER:
        result = arrange_layer(k, idx, inherited, depth);
        break;
    case RMGUI_LAYOUT_NODE_KIND_FIXED:
        /* Manually arranged container: the package positions its children. */
        break;
    default:
        break;
    }
    if (result != 0)
        return result;
    dependency->arranged_rect = rmgui__layout_rect(x, y, w, h);
    dependency->arranged_clip = clip;
    dependency->arranged_revision = dependency->arrange_revision;
    dependency->dirty &= ~RMGUI_LAYOUT_DIRTY_ARRANGE;
    rmgui__layout_dirty_compact(k);
    return 0;
}

static rmgui_layout_node_t g_arrange_saved_nodes[RMGUI_LAYOUT_MAX_NODES];
static rmgui_scroll_t g_arrange_saved_scrolls[RMGUI_LAYOUT_MAX_SCROLLS];
static rmgui_layout_dependency_t g_arrange_saved_dependencies[RMGUI_LAYOUT_MAX_NODES];
static rmgui_layout_dirty_set_t g_arrange_saved_dirty;
static rmgui_layout_work_t g_arrange_saved_work;
static uint64_t g_arrange_saved_revision;

int rmgui_layout_arrange(rmgui_layout_t *k, size_t root, int x, int y, int w, int h) {
    uint64_t legacy_revision = 0;
    size_t i;
    if (!k || root >= k->node_count || w < 0 || h < 0)
        return -1;
    g_arrange_saved_dirty = k->node_dirty;
    g_arrange_saved_work = k->node_work;
    g_arrange_saved_revision = k->node_revision;
    memcpy(g_arrange_saved_dependencies, k->node_dependencies,
           k->node_count * sizeof g_arrange_saved_dependencies[0]);
    for (i = 0; i < k->node_count; ++i) {
        if (rmgui__layout_work_check(k))
            goto reject;
        g_arrange_saved_nodes[i] = k->nodes[i];
        k->node_work.metadata_copies++;
    }
    for (i = 0; i < k->scroll_count; ++i)
        g_arrange_saved_scrolls[i] = k->scrolls[i];
    /*
     * Existing direct declaration writers remain correct, not accidentally
     * cached. Calling one trusted mutator opts the arena into tracked mode.
     */
    if (!k->tracked_mutations) {
        legacy_revision = rmgui__layout_revision_next(k);
        for (i = 0; i < k->node_count; ++i)
            rmgui__layout_mark(k, i, RMGUI_LAYOUT_DIRTY_ALL, legacy_revision);
    }
    if (k->tracked_mutations) {
        for (i = 0; i < k->node_count; ++i) {
            rmgui_layout_dependency_t *dependency = &k->node_dependencies[i];
            if (!(dependency->dirty & RMGUI_LAYOUT_DIRTY_ARRANGE) ||
                !dependency->arranged_revision ||
                !rmgui__layout_fixed_island(k, i))
                continue;
            if (arrange_node(k, i,
                    dependency->arranged_rect.x,
                    dependency->arranged_rect.y,
                    dependency->arranged_rect.w,
                    dependency->arranged_rect.h,
                    dependency->arranged_clip, 0) != 0)
                goto reject;
        }
    }
    if (arrange_node(k, root, x, y, w, h,
                     rmgui__layout_rect(x, y, w, h), 0) != 0 ||
        rmgui__layout_publish_snapshot(k, root, rmgui__layout_rect(x, y, w, h)) != 0)
        goto reject;
    return 0;

reject:
    memcpy(k->nodes, g_arrange_saved_nodes,
           k->node_count * sizeof g_arrange_saved_nodes[0]);
    memcpy(k->scrolls, g_arrange_saved_scrolls,
           k->scroll_count * sizeof g_arrange_saved_scrolls[0]);
    memcpy(k->node_dependencies, g_arrange_saved_dependencies,
           k->node_count * sizeof g_arrange_saved_dependencies[0]);
    k->node_dirty = g_arrange_saved_dirty;
    k->node_work = g_arrange_saved_work;
    k->node_revision = g_arrange_saved_revision;
    return -1;
}
