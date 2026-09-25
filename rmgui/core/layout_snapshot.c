/* uk_snapshot.c — immutable snapshot publication (#876).
 *
 * Responsibility: turn one successful arrangement into the immutable
 * rmgui_layout_snapshot_t generation — node index, paint order (base paint
 * first, then overlay paths in z-order), overlay authority layers, and
 * the per-node published geometry/text/image/scroll fields painters read
 * — plus the public snapshot accessors (rmgui_layout_snapshot, _node, _find).
 *
 * State/authority owner: none at file scope. The snapshot lives inside
 * rmgui_layout_t; a failed arrangement leaves the prior generation and the
 * legacy node geometry untouched.
 *
 * Dependencies: libc only, the arrange helpers (rect/align/artwork) and
 * rmgui__layout_measure_text_leaf through uk_kernel_internal.h.
 *
 * Boundary: library-side (rmgui); painters and input never re-fit text or
 * recompute rectangles, they read this publication.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876).
 */

#include "layout_internal.h"

#include <string.h>

static int node_index_by_id(const rmgui_layout_t *k, uint64_t id)
{
    if (!id) return -1;
    for (size_t i=0;i<k->node_count;++i)
        if (k->nodes[i].id==id) return (int)i;
    return -1;
}

static int overlay_ancestor(const rmgui_layout_t *k, int node)
{
    unsigned guard=0;
    while (node>=0 && (size_t)node<k->node_count && guard++<RMGUI_LAYOUT_MAX_NODES) {
        if (k->nodes[node].overlay) return node;
        node=k->nodes[node].parent;
    }
    return -1;
}

static int paint_order_collect(const rmgui_layout_t *k, rmgui_layout_snapshot_t *snapshot,
    int node, int admit_root, int depth)
{
    if (node<0 || (size_t)node>=k->node_count || depth>RMGUI_LAYOUT_MAX_DEPTH) return -1;
    const rmgui_layout_node_t *n=&k->nodes[node];
    if (!snapshot->nodes[node].visible) return 0;
    if (!admit_root && n->overlay) return 0;
    if (snapshot->paint_count==RMGUI_LAYOUT_MAX_NODES) return -1;
    snapshot->paint_order[snapshot->paint_count++]=(size_t)node;
    unsigned guard=0;
    for (int child=n->first_child;child>=0;child=k->nodes[child].next_sibling) {
        if ((size_t)child>=k->node_count || ++guard>RMGUI_LAYOUT_MAX_NODES ||
            paint_order_collect(k,snapshot,child,0,depth+1)) return -1;
    }
    return 0;
}

static int publish_overlay_authority(const rmgui_layout_t *k,
    rmgui_layout_snapshot_t *snapshot)
{
    for (size_t i=0;i<k->node_count;++i) {
        const rmgui_layout_node_t *n=&k->nodes[i];
        if (!snapshot->nodes[i].visible || !n->overlay) continue;
        if (n->overlay>k->overlay_count ||
            snapshot->overlay_count==RMGUI_LAYOUT_MAX_OVERLAYS) return -1;
        const rmgui_layout_overlay_t *decl=&k->overlays[n->overlay-1];
        int invoker=-1,parent=-1;
        if (decl->anchor_id) {
            invoker=node_index_by_id(k,decl->anchor_id);
            if (invoker<0 || (size_t)invoker>=i ||
                !snapshot->nodes[invoker].visible) return -1;
            parent=overlay_ancestor(k,invoker);
        }
        rmgui_layout_overlay_layer_t *layer=
            &snapshot->overlay_layers[snapshot->overlay_count++];
        layer->id=decl->id ? decl->id : n->id;
        layer->parent_id=parent>=0 ? k->nodes[parent].id : 0;
        layer->invoker_id=decl->anchor_id;
        layer->owner_generation=decl->owner_generation;
        layer->surface_id=decl->surface_id;
        layer->node=i;
        layer->mode=decl->mode;
        layer->depth=0;
        if (parent>=0) {
            size_t p=0;
            for (;p+1<snapshot->overlay_count;++p)
                if (snapshot->overlay_layers[p].node==(size_t)parent) break;
            if (p+1==snapshot->overlay_count) return -1;
            const rmgui_layout_overlay_layer_t *owner=&snapshot->overlay_layers[p];
            if (decl->owner_generation!=owner->owner_generation ||
                decl->surface_id!=owner->surface_id) return -1;
            layer->depth=owner->depth+1;
        }
    }
    if (paint_order_collect(k,snapshot,(int)snapshot->root,1,0)) return -1;
    for (size_t i=0;i<snapshot->overlay_count;++i)
        if (paint_order_collect(k,snapshot,
            (int)snapshot->overlay_layers[i].node,1,0)) return -1;
    return 0;
}

int rmgui__layout_publish_snapshot(rmgui_layout_t *k, size_t root,
                                    rmgui_rect_t bounds) {
    /* Same serialized lifetime as arrangement rollback scratch below. Keeping
     * this bounded candidate off-stack also covers wasm's 64-KiB call chain. */
    static rmgui_layout_snapshot_t staged;
    size_t i;
    memset(&staged, 0, sizeof staged);
    staged.generation = k->layout_snapshot.generation + 1;
    if (staged.generation == 0) staged.generation = 1;
    staged.root = root;
    staged.node_count = k->node_count;
    staged.bounds = bounds;
    for (i = 0; i < k->node_count; ++i) {
        if (rmgui__layout_work_check(k)) return -1;
        const rmgui_layout_node_t *n = &k->nodes[i];
        rmgui_layout_snapshot_node_t *out = &staged.nodes[i];
        rmgui_rect_t visible;
        int child;
        out->id = n->id;
        out->rect = rmgui__layout_rect(n->x, n->y, n->w, n->h);
        out->clip = rmgui__layout_rect(n->clip_x, n->clip_y, n->clip_w, n->clip_h);
        out->text_x = n->x + n->pad_l;
        out->text_y = n->y + n->pad_t;
        out->corner_radius = rmgui__layout_clamp(n->corner_radius, 0, 64);
        if (out->corner_radius > n->w / 2) out->corner_radius = n->w / 2;
        if (out->corner_radius > n->h / 2) out->corner_radius = n->h / 2;
        if (n->text && n->text_align != RMGUI_LAYOUT_ALIGN_START && k->measure_text) {
            int tw = 0, th = 0;
            if (rmgui__layout_measure_text_leaf(k, n,
                rmgui__layout_nonneg(n->w - n->pad_l - n->pad_r), &tw, &th)) return -1;
            out->text_x += rmgui__layout_align_offset(n->text_align,
                rmgui__layout_nonneg(n->w - n->pad_l - n->pad_r), tw);
        }
        if (n->kind == RMGUI_LAYOUT_NODE_KIND_IMAGE && n->image_w > 0 && n->image_h > 0) {
            int iw = rmgui__layout_nonneg(n->w - n->pad_l - n->pad_r);
            int ih = rmgui__layout_nonneg(n->h - n->pad_t - n->pad_b);
            out->image_clip = rmgui__layout_rect_intersect(out->clip,
                rmgui__layout_rect(n->x + n->pad_l, n->y + n->pad_t, iw, ih));
            int dw = iw, dh = ih;
            if (n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE) {
                dw = n->image_w * n->image_scale;
                dh = n->image_h * n->image_scale;
            } else if (n->image_fit != RMGUI_LAYOUT_IMAGE_FIT_STRETCH && iw && ih) {
                int width_limited = (int64_t)iw * n->image_h <= (int64_t)ih * n->image_w;
                if (n->image_fit == RMGUI_LAYOUT_IMAGE_FIT_COVER) width_limited = !width_limited;
                if (width_limited)
                    dh = (int)(((int64_t)iw * n->image_h + n->image_w - 1) / n->image_w);
                else
                    dw = (int)(((int64_t)ih * n->image_w + n->image_h - 1) / n->image_h);
            }
            out->image_rect = rmgui__layout_rect(n->x + n->pad_l + (iw - dw) / 2,
                n->y + n->pad_t + (ih - dh) / 2, dw, dh);
        }
        if (n->kind == RMGUI_LAYOUT_NODE_KIND_GRAPHIC) {
            out->image_rect = rmgui__layout_artwork_rect(n);
            out->image_clip = rmgui__layout_rect_intersect(out->clip, out->image_rect);
        }
        out->image_scale = n->image_scale;
        out->viewport_w = n->w;
        out->viewport_h = n->h;
        if (rmgui__layout_scrolls_y(n->overflow))
            out->viewport_w = rmgui__layout_nonneg(out->viewport_w - RMGUI_SCROLL_BAR_WIDTH);
        if (rmgui__layout_scrolls_x(n->overflow))
            out->viewport_h = rmgui__layout_nonneg(out->viewport_h - RMGUI_SCROLL_BAR_WIDTH);
        out->content_w = out->viewport_w;
        out->content_h = out->viewport_h;
        if (n->kind == RMGUI_LAYOUT_NODE_KIND_SCROLL && n->scroll != 0 &&
            n->scroll <= k->scroll_count) {
            const rmgui_scroll_t *scroll = &k->scrolls[n->scroll - 1];
            out->content_w = scroll->content_w;
            out->content_h = scroll->content_h;
            out->viewport_w = scroll->viewport_w;
            out->viewport_h = scroll->viewport_h;
            out->scroll_thumb = rmgui__layout_rect(scroll->thumb_x, scroll->thumb_y,
                                          scroll->thumb_w, scroll->thumb_h);
        } else {
            for (child = n->first_child; child >= 0 &&
                 (size_t)child < k->node_count;
                 child = k->nodes[child].next_sibling) {
                const rmgui_layout_node_t *c = &k->nodes[child];
                int right, bottom;
                if (c->hidden) continue;
                right = rmgui__layout_nonneg(c->x + c->w - n->x);
                bottom = rmgui__layout_nonneg(c->y + c->h - n->y);
                if (right > out->content_w) out->content_w = right;
                if (bottom > out->content_h) out->content_h = bottom;
            }
        }
        visible = rmgui__layout_rect_intersect(out->rect, out->clip);
        out->visible = !n->hidden && visible.w > 0 && visible.h > 0;
        out->clipped = n->clipped;
        out->text_truncated = n->text_truncated;
        out->text_bytes = n->text_bytes;
        out->text_ellipsis = n->text_ellipsis;
        out->text_flow_width = n->text_run_count &&
            rmgui_layout_overflow_axis_policy(n->overflow, 1) ==
                RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP
            ? rmgui__layout_nonneg(n->w - n->pad_l - n->pad_r) : 0;
        out->overflow = n->overflow;
        out->desktop = n->desktop;
        if (out->visible && n->overlay && n->overlay <= k->overlay_count &&
            k->overlays[n->overlay - 1].desktop) {
            if (!staged.desktop.w || !staged.desktop.h) staged.desktop = visible;
            else {
                int right = staged.desktop.x + staged.desktop.w;
                int bottom = staged.desktop.y + staged.desktop.h;
                if (right < visible.x + visible.w) right = visible.x + visible.w;
                if (bottom < visible.y + visible.h) bottom = visible.y + visible.h;
                if (staged.desktop.x > visible.x) staged.desktop.x = visible.x;
                if (staged.desktop.y > visible.y) staged.desktop.y = visible.y;
                staged.desktop.w = right - staged.desktop.x;
                staged.desktop.h = bottom - staged.desktop.y;
            }
        }
    }
    if (publish_overlay_authority(k,&staged)) return -1;
    k->layout_snapshot = staged;
    return 0;
}

/* #290: the arrange rollback copy is FILE-SCOPE, never a local. As locals
 * these two arrays reserve 133 KB of stack frame, more than the entire
 * 64 KB stack an emscripten link gives the browser client -- every
 * arranged frame wrote its rollback snapshot straight through the bottom
 * of the stack into static data, which the native 8 MB stack hid from
 * every native gate. arrange_node never re-enters rmgui_layout_arrange (the text
 * measure seam only measures), and layout is single-threaded on both
 * surfaces, so one shared scratch is sufficient; it is live only between
 * the memcpy below and this function's return. */
const rmgui_layout_snapshot_t *rmgui_layout_snapshot(const rmgui_layout_t *k) {
    if (!k || k->layout_snapshot.generation == 0) return NULL;
    return &k->layout_snapshot;
}

const rmgui_layout_snapshot_node_t *rmgui_layout_snapshot_node(const rmgui_layout_t *k,
                                                size_t index) {
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(k);
    if (!snapshot || index >= snapshot->node_count) return NULL;
    return &snapshot->nodes[index];
}

const rmgui_layout_snapshot_node_t *rmgui_layout_snapshot_find(const rmgui_layout_t *k,
                                                uint64_t id) {
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(k);
    size_t i;
    if (!snapshot || id == 0) return NULL;
    for (i = 0; i < snapshot->node_count; ++i)
        if (snapshot->nodes[i].id == id) return &snapshot->nodes[i];
    return NULL;
}
