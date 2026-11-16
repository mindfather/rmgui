/* layout_node.c — the node store: declaration validation, add-and-link,
 * update, reads, the id index and invalidation marking. */
#include "layout_internal.h"

#include <string.h>

static size_t id_slot(const rmgui_layout_t *k, uint64_t id)
{
    return (size_t)((id ^ (id >> 32)) * UINT64_C(0x9E3779B97F4A7C15)) %
           (2u * k->node_capacity);
}

int rmgui__layout_find(const rmgui_layout_t *k, uint64_t id)
{
    size_t slot, probes, slots = 2u * k->node_capacity;
    if (!slots)
        return -1;
    slot = id_slot(k, id);
    for (probes = 0; probes < slots; ++probes) {
        uint32_t entry = k->id_index[slot];
        if (entry == 0)
            return -1;
        if (k->nodes[entry - 1u].id == id)
            return (int)(entry - 1u);
        slot = (slot + 1u) % slots;
    }
    return -1;
}

/* The id index has two slots per available node. */
static void id_insert(rmgui_layout_t *k, uint64_t id, size_t index)
{
    size_t slot = id_slot(k, id), slots = 2u * k->node_capacity;
    while (k->id_index[slot] != 0)
        slot = (slot + 1u) % slots;
    k->id_index[slot] = (uint32_t)(index + 1u);
}

void rmgui__layout_mark(rmgui_layout_t *k, size_t index, int measure_changed)
{
    int child = (int)index, parent = k->nodes[index].parent;
    k->nodes[index].dirty |= RMGUI__LAYOUT_DIRTY_ARRANGE;
    k->nodes[index].flags |= RMGUI__LAYOUT_FLAG_DAMAGE;
    if (measure_changed) {
        k->nodes[index].dirty |= RMGUI__LAYOUT_DIRTY_LAYOUT;
        k->nodes[index].measure_avail_w = RMGUI__LAYOUT_NO_KEY;
        k->nodes[index].text_flow_valid = 0;
    }
    while (parent >= 0) {
        rmgui_layout_entry_t *p = &k->nodes[parent];
        if (!(k->nodes[child].flags & RMGUI__LAYOUT_FLAG_DIRTY_LINK)) {
            k->nodes[child].dirty_next = p->dirty_first;
            p->dirty_first = child;
            k->nodes[child].flags |= RMGUI__LAYOUT_FLAG_DIRTY_LINK;
        }
        p->dirty |= RMGUI__LAYOUT_DIRTY_DESCENDANT;
        if (measure_changed) {
            p->measure_avail_w = RMGUI__LAYOUT_NO_KEY;
            p->dirty |= RMGUI__LAYOUT_DIRTY_LAYOUT;
        }
        child = parent;
        parent = p->parent;
    }
}

static int in_range(int v, int lo, int hi) { return v >= lo && v <= hi; }


static int enums_valid(const rmgui_layout_node_t *d)
{
    return (unsigned)d->kind < RMGUI_LAYOUT_NODE_KIND_COUNT &&
           (unsigned)d->align <= RMGUI_LAYOUT_ALIGN_STRETCH &&
           (unsigned)d->align_h <= RMGUI_LAYOUT_ALIGN_STRETCH &&
           (unsigned)d->align_v <= RMGUI_LAYOUT_ALIGN_STRETCH &&
           (unsigned)d->text_align <= RMGUI_LAYOUT_ALIGN_STRETCH &&
           (unsigned)d->main_align <= RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN &&
           (unsigned)d->overflow <= RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS &&
           (unsigned)d->image_fit <= RMGUI_LAYOUT_IMAGE_FIT_COVER &&
           d->max_bound <= (RMGUI_LAYOUT_BOUND_W | RMGUI_LAYOUT_BOUND_H);
}

static int ranges_valid(const rmgui_layout_node_t *d)
{
    return d->preferred_w >= 0 && d->preferred_h >= 0 && d->min_w >= 0 &&
           d->min_h >= 0 && d->max_w >= 0 && d->max_h >= 0 &&
           d->image_w >= 0 && d->image_h >= 0 &&
           in_range(d->font_px, 0, INT16_MAX) &&
           in_range(d->image_max_scale, 0, INT16_MAX) &&
           in_range(d->pad_l, INT16_MIN, INT16_MAX) &&
           in_range(d->pad_t, INT16_MIN, INT16_MAX) &&
           in_range(d->pad_r, INT16_MIN, INT16_MAX) &&
           in_range(d->pad_b, INT16_MIN, INT16_MAX) &&
           in_range(d->gap, INT16_MIN, INT16_MAX) &&
           in_range(d->mar_l, INT16_MIN, INT16_MAX) &&
           in_range(d->mar_t, INT16_MIN, INT16_MAX) &&
           in_range(d->mar_r, INT16_MIN, INT16_MAX) &&
           in_range(d->mar_b, INT16_MIN, INT16_MAX) &&
           (!d->fitted_anchor ||
            (in_range(d->fitted_y, 0, 1000) && in_range(d->fitted_right, 0, 256)));
}

/* Layer begin/bounds validation belongs at the declaration boundary, where
 * refusal can leave the tree and its published generation unchanged. */
static int visual_valid(const rmgui_layout_t *k, const rmgui_layout_visual_t *v)
{
    const rmgui_layer_transform_t *t = &v->transform;
    const rmgui_layer_shadow_t *s = &v->shadow;
    (void)k;
    if (v->enabled > 1 || v->raise > 1)
        return 0;
    if (!v->enabled)
        return 1;
    return t->scale_x_q16 >= RMGUI_MOTION_ONE / 256 &&
           t->scale_x_q16 <= 64 * RMGUI_MOTION_ONE &&
           t->scale_y_q16 >= RMGUI_MOTION_ONE / 256 &&
           t->scale_y_q16 <= 64 * RMGUI_MOTION_ONE &&
           (t->filter == RMGUI_LAYER_FILTER_NEAREST ||
            t->filter == RMGUI_LAYER_FILTER_BILINEAR) &&
           s->blur_px >= 0 &&
           (s->mode == RMGUI_DRAW_MODE_OVER || s->mode == RMGUI_DRAW_MODE_ADD);
}

static int visual_equal(const rmgui_layout_visual_t *a, const rmgui_layout_visual_t *b)
{
    const rmgui_layer_transform_t *x = &a->transform, *y = &b->transform;
    const rmgui_layer_shadow_t *u = &a->shadow, *v = &b->shadow;
    return a->enabled == b->enabled && a->raise == b->raise &&
           x->offset_x_q16 == y->offset_x_q16 && x->offset_y_q16 == y->offset_y_q16 &&
           x->scale_x_q16 == y->scale_x_q16 && x->scale_y_q16 == y->scale_y_q16 &&
           x->rotation_turns_q16 == y->rotation_turns_q16 &&
           x->pivot_x_q16 == y->pivot_x_q16 && x->pivot_y_q16 == y->pivot_y_q16 &&
           x->opacity == y->opacity && x->filter == y->filter &&
           u->offset_x == v->offset_x && u->offset_y == v->offset_y &&
           u->radii.top_left == v->radii.top_left && u->radii.top_right == v->radii.top_right &&
           u->radii.bottom_right == v->radii.bottom_right &&
           u->radii.bottom_left == v->radii.bottom_left && u->blur_px == v->blur_px &&
           u->color.r == v->color.r && u->color.g == v->color.g &&
           u->color.b == v->color.b && u->color.a == v->color.a && u->mode == v->mode;
}

static int a11y_ids_valid(rmgui_a11y_ids_t relation)
{
    if (relation.count && !relation.ids)
        return 0;
    for (size_t i = 0; i < relation.count; ++i)
        if (!relation.ids[i])
            return 0;
    return 1;
}

static int a11y_valid(const rmgui_layout_t *k, const rmgui_a11y_record_t *a)
{
    if (!a)
        return 1;
    return k->a11y_records[0] && k->a11y_records[1] &&
        (unsigned)a->role < RMGUI_A11Y_ROLE_COUNT &&
        (unsigned)a->orientation <= RMGUI_A11Y_ORIENTATION_VERTICAL &&
        (unsigned)a->live <= RMGUI_A11Y_LIVE_ASSERTIVE &&
        !(a->states & ~UINT32_C(65535)) &&
        (a->states & (RMGUI_A11Y_STATE_EXPANDED | RMGUI_A11Y_STATE_COLLAPSED)) !=
            (RMGUI_A11Y_STATE_EXPANDED | RMGUI_A11Y_STATE_COLLAPSED) &&
        (a->states & (RMGUI_A11Y_STATE_CHECKED | RMGUI_A11Y_STATE_MIXED)) !=
            (RMGUI_A11Y_STATE_CHECKED | RMGUI_A11Y_STATE_MIXED) &&
        a->has_numeric <= 1 &&
        (!a->has_numeric || (a->minimum <= a->value && a->value <= a->maximum && a->step >= 0)) &&
        (!a->set_size || a->pos_in_set <= a->set_size) &&
        a11y_ids_valid(a->labelled_by) && a11y_ids_valid(a->controls) &&
        a11y_ids_valid(a->owns) && a11y_ids_valid(a->flows_to);
}

/* Converts a declaration into the stored form; links, anchors and caches are
 * the caller's. -1 on any invalid field. */
static int entry_from(const rmgui_layout_t *k, const rmgui_layout_node_t *d,
                      rmgui_layout_entry_t *e)
{
    if (!d || !d->id || !enums_valid(d) || !ranges_valid(d) || !visual_valid(k, &d->visual) ||
        !a11y_valid(k, d->a11y) ||
        ((d->text_lines[0] != NULL || d->text_lines[1] != NULL ||
          d->text_line_capacity != 0) &&
         (!d->text_lines[0] || !d->text_lines[1] ||
          d->text_lines[0] == d->text_lines[1] || d->text_line_capacity == 0)) ||
        (d->kind == RMGUI_LAYOUT_NODE_KIND_GRID) != (d->grid != 0) ||
        d->grid > k->grid_count ||
        (d->scroll && (d->kind != RMGUI_LAYOUT_NODE_KIND_SCROLL ||
                       d->scroll > k->scroll_count)) ||
        d->overlay > k->overlay_count)
        return -1;
    memset(e, 0, sizeof *e);
    e->id = d->id;
    e->text = d->text;
    e->text_measure_userdata = d->text_measure_userdata;
    e->a11y = d->a11y;
    e->text_lines[0] = d->text_lines[0];
    e->text_lines[1] = d->text_lines[1];
    e->text_line_capacity = d->text_line_capacity;
    e->shape = d->shape;
    e->preferred_w = d->preferred_w; e->preferred_h = d->preferred_h;
    e->min_w = d->min_w; e->min_h = d->min_h;
    e->max_w = d->max_w; e->max_h = d->max_h;
    e->image_w = d->image_w; e->image_h = d->image_h;
    e->pad_l = (int16_t)d->pad_l; e->pad_t = (int16_t)d->pad_t;
    e->pad_r = (int16_t)d->pad_r; e->pad_b = (int16_t)d->pad_b;
    e->gap = (int16_t)d->gap;
    e->mar_l = (int16_t)d->mar_l; e->mar_t = (int16_t)d->mar_t;
    e->mar_r = (int16_t)d->mar_r; e->mar_b = (int16_t)d->mar_b;
    e->font_px = (int16_t)d->font_px;
    e->image_max_scale = (int16_t)d->image_max_scale;
    e->fitted_y = (int16_t)(d->fitted_anchor ? d->fitted_y : 0);
    e->fitted_right = (int16_t)(d->fitted_anchor ? d->fitted_right : 0);
    e->fitted = -1;
    e->flex = d->flex;
    e->grid = d->grid; e->scroll = d->scroll; e->overlay = d->overlay;
    e->kind = (uint8_t)d->kind;
    e->align = (uint8_t)d->align; e->align_h = (uint8_t)d->align_h;
    e->align_v = (uint8_t)d->align_v; e->text_align = (uint8_t)d->text_align;
    e->main_align = (uint8_t)d->main_align;
    e->overflow = (uint8_t)d->overflow;
    e->image_fit = (uint8_t)d->image_fit;
    e->max_bound = (uint8_t)d->max_bound;
    e->corner_radius = (uint8_t)rmgui__layout_clamp(d->corner_radius, 0, 64);
    e->visual = d->visual;
    if (!e->visual.enabled) {
        memset(&e->visual.transform, 0, sizeof e->visual.transform);
        memset(&e->visual.shadow, 0, sizeof e->visual.shadow);
    }
    e->flags = (uint8_t)((d->focusable ? RMGUI__LAYOUT_FLAG_FOCUSABLE : 0u) |
                         (d->hidden ? RMGUI__LAYOUT_FLAG_HIDDEN : 0u));
    return 0;
}

static int is_container(unsigned kind)
{
    return kind == RMGUI_LAYOUT_NODE_KIND_VBOX || kind == RMGUI_LAYOUT_NODE_KIND_HBOX ||
           kind == RMGUI_LAYOUT_NODE_KIND_GRID || kind == RMGUI_LAYOUT_NODE_KIND_LAYER ||
           kind == RMGUI_LAYOUT_NODE_KIND_SCROLL;
}

/* Resolves the fitted anchor: an earlier GRAPHIC child of `parent`, itself
 * a LAYER. */
static int resolve_fitted(const rmgui_layout_t *k, int parent, uint64_t anchor_id)
{
    int anchor;
    if (!anchor_id)
        return -1;
    anchor = rmgui__layout_find(k, anchor_id);
    if (parent < 0 || k->nodes[parent].kind != RMGUI_LAYOUT_NODE_KIND_LAYER ||
        anchor < 0 || k->nodes[anchor].parent != parent ||
        k->nodes[anchor].kind != RMGUI_LAYOUT_NODE_KIND_GRAPHIC)
        return -2;
    return anchor;
}

static int add_node(rmgui_layout_t *k, int parent, const rmgui_layout_node_t *d,
                    size_t *index)
{
    rmgui_layout_entry_t e;
    size_t added;
    int fitted = -1, anchor = -1;
    if (!k || k->node_count == k->node_capacity || !k->work_capacity ||
        entry_from(k, d, &e) != 0 ||
        rmgui__layout_find(k, d->id) >= 0)
        return -1;
    if (parent >= 0) {
        const rmgui_layout_entry_t *p = &k->nodes[parent];
        if (!is_container(p->kind) || p->depth + 1u >= k->work_capacity ||
            (p->kind == RMGUI_LAYOUT_NODE_KIND_SCROLL && p->child_count == 1))
            return -1;
    }
    if (d->scroll && (k->scroll_binds[d->scroll - 1u].node >= 0 ||
                      !k->scroll_binds[d->scroll - 1u].live))
        return -1;
    if (d->overlay) {
        const rmgui_layout_overlay_t *o = &k->overlays[d->overlay - 1u];
        if (parent < 0 || k->nodes[parent].kind != RMGUI_LAYOUT_NODE_KIND_LAYER ||
            k->overlay_binds[d->overlay - 1u].node >= 0)
            return -1;
        if (o->anchor_id && (anchor = rmgui__layout_find(k, o->anchor_id)) < 0)
            return -1;
    }
    fitted = resolve_fitted(k, parent, d->fitted_anchor);
    if (fitted == -2)
        return -1;
    added = k->node_count++;
    k->full_sync = k->order_dirty = 1;
    e.fitted = fitted;
    e.parent = parent;
    e.first_child = e.last_child = e.next_sibling = -1;
    e.dirty_first = e.dirty_next = -1;
    e.depth = parent >= 0 ? k->nodes[parent].depth + 1u : 0;
    e.measure_avail_w = RMGUI__LAYOUT_NO_KEY;
    k->nodes[added] = e;
    if (parent >= 0) {
        rmgui_layout_entry_t *p = &k->nodes[parent];
        if (p->last_child >= 0)
            k->nodes[p->last_child].next_sibling = (int32_t)added;
        else
            p->first_child = (int32_t)added;
        p->last_child = (int32_t)added;
        p->child_count++;
        if (anchor >= 0 || fitted >= 0)
            p->flags |= RMGUI__LAYOUT_FLAG_ANCHORS;
    }
    id_insert(k, d->id, added);
    if (d->scroll)
        k->scroll_binds[d->scroll - 1u].node = (int32_t)added;
    if (d->overlay) {
        k->overlay_binds[d->overlay - 1u].node = (int32_t)added;
        k->overlay_binds[d->overlay - 1u].anchor = anchor;
    }
    rmgui__layout_mark(k, added, 1);
    if (index)
        *index = added;
    return 0;
}

int rmgui_layout_add_root(rmgui_layout_t *k, const rmgui_layout_node_t *node, size_t *index)
{
    return add_node(k, -1, node, index);
}

int rmgui_layout_add_child(rmgui_layout_t *k, size_t parent,
                           const rmgui_layout_node_t *node, size_t *index)
{
    if (!k || parent >= k->node_count)
        return -1;
    return add_node(k, (int)parent, node, index);
}

/* Fields whose change can alter the node's own or its parent's measurement. */
static int intrinsic_equal(const rmgui_layout_entry_t *a, const rmgui_layout_entry_t *b)
{
    return a->preferred_w == b->preferred_w && a->preferred_h == b->preferred_h &&
           a->min_w == b->min_w && a->min_h == b->min_h &&
           a->max_w == b->max_w && a->max_h == b->max_h && a->max_bound == b->max_bound &&
           a->text == b->text && a->font_px == b->font_px &&
           a->text_measure_userdata == b->text_measure_userdata &&
           a->text_lines[0] == b->text_lines[0] &&
           a->text_lines[1] == b->text_lines[1] &&
           a->text_line_capacity == b->text_line_capacity &&
           a->pad_l == b->pad_l && a->pad_t == b->pad_t &&
           a->pad_r == b->pad_r && a->pad_b == b->pad_b && a->gap == b->gap &&
           a->mar_l == b->mar_l && a->mar_t == b->mar_t &&
           a->mar_r == b->mar_r && a->mar_b == b->mar_b &&
           a->flex == b->flex && a->align == b->align &&
           a->align_h == b->align_h && a->align_v == b->align_v &&
           a->main_align == b->main_align && a->overflow == b->overflow &&
           a->fitted_y == b->fitted_y && a->fitted_right == b->fitted_right &&
           a->image_w == b->image_w && a->image_h == b->image_h &&
           a->image_max_scale == b->image_max_scale && a->image_fit == b->image_fit &&
           (a->flags & RMGUI__LAYOUT_FLAG_HIDDEN) == (b->flags & RMGUI__LAYOUT_FLAG_HIDDEN);
}

int rmgui_layout_update(rmgui_layout_t *k, size_t index, const rmgui_layout_node_t *node)
{
    rmgui_layout_entry_t e;
    rmgui_layout_entry_t *cur;
    uint64_t fitted_id;
    if (!k || index >= k->node_count || entry_from(k, node, &e) != 0)
        return -1;
    cur = &k->nodes[index];
    fitted_id = cur->fitted >= 0 ? k->nodes[cur->fitted].id : 0;
    if (e.id != cur->id || e.kind != cur->kind || e.grid != cur->grid ||
        e.scroll != cur->scroll || e.overlay != cur->overlay ||
        node->fitted_anchor != fitted_id)
        return -1;
    if (intrinsic_equal(cur, &e) && !e.text && !e.a11y && !cur->a11y &&
        e.flags == (cur->flags & (RMGUI__LAYOUT_FLAG_FOCUSABLE | RMGUI__LAYOUT_FLAG_HIDDEN)) &&
        e.corner_radius == cur->corner_radius && e.shape == cur->shape &&
        e.text_align == cur->text_align &&
        visual_equal(&e.visual, &cur->visual))
        return 0;
    {
        int measure_changed = !intrinsic_equal(cur, &e) || e.text != NULL;
        if (e.visual.raise != cur->visual.raise ||
            ((e.flags ^ cur->flags) & RMGUI__LAYOUT_FLAG_HIDDEN))
            k->order_dirty = 1;
        e.fitted = cur->fitted;
        e.parent = cur->parent; e.first_child = cur->first_child;
        e.last_child = cur->last_child; e.next_sibling = cur->next_sibling;
        e.depth = cur->depth; e.child_count = cur->child_count;
        e.dirty_first = cur->dirty_first; e.dirty_next = cur->dirty_next;
        e.flags = (uint8_t)(e.flags | (cur->flags & (RMGUI__LAYOUT_FLAG_ANCHORS |
            RMGUI__LAYOUT_FLAG_QUEUED | RMGUI__LAYOUT_FLAG_DAMAGE |
            RMGUI__LAYOUT_FLAG_DIRTY_LINK)));
        e.dirty = cur->dirty;
        e.measure_avail_w = cur->measure_avail_w; e.measure_avail_h = cur->measure_avail_h;
        e.measured_w = cur->measured_w; e.measured_h = cur->measured_h;
        *cur = e;
        rmgui__layout_mark(k, index, measure_changed);
    }
    return 0;
}

int rmgui_layout_set_text(rmgui_layout_t *k, size_t index, const char *text)
{
    if (!k || index >= k->node_count)
        return -1;
    k->nodes[index].text = text;
    rmgui__layout_mark(k, index, 1);
    return 0;
}

int rmgui_layout_set_hidden(rmgui_layout_t *k, size_t index, int hidden)
{
    rmgui_layout_entry_t *e;
    if (!k || index >= k->node_count || (hidden != 0 && hidden != 1))
        return -1;
    e = &k->nodes[index];
    if (rmgui__layout_is_hidden(e) == hidden)
        return 0;
    e->flags = (uint8_t)((e->flags & ~RMGUI__LAYOUT_FLAG_HIDDEN) |
                         (hidden ? RMGUI__LAYOUT_FLAG_HIDDEN : 0u));
    k->order_dirty = 1;
    rmgui__layout_mark(k, index, 1);
    return 0;
}

int rmgui_layout_set_preferred_size(rmgui_layout_t *k, size_t index, int w, int h)
{
    rmgui_layout_entry_t *e;
    if (!k || index >= k->node_count || w < 0 || h < 0)
        return -1;
    e = &k->nodes[index];
    if (e->preferred_w != w || e->preferred_h != h) {
        e->preferred_w = w; e->preferred_h = h;
        rmgui__layout_mark(k, index, 1);
    }
    return 0;
}

int rmgui_layout_set_min_size(rmgui_layout_t *k, size_t index, int w, int h)
{
    rmgui_layout_entry_t *e;
    if (!k || index >= k->node_count || w < 0 || h < 0)
        return -1;
    e = &k->nodes[index];
    if (e->min_w != w || e->min_h != h) {
        e->min_w = w; e->min_h = h;
        rmgui__layout_mark(k, index, 1);
    }
    return 0;
}

int rmgui_layout_set_max_size(rmgui_layout_t *k, size_t index, int w, int h, unsigned bound)
{
    rmgui_layout_entry_t *e;
    if (!k || index >= k->node_count || w < 0 || h < 0 ||
        bound > (RMGUI_LAYOUT_BOUND_W | RMGUI_LAYOUT_BOUND_H))
        return -1;
    e = &k->nodes[index];
    if (e->max_w != w || e->max_h != h || e->max_bound != bound) {
        e->max_w = w; e->max_h = h; e->max_bound = (uint8_t)bound;
        rmgui__layout_mark(k, index, 1);
    }
    return 0;
}

static int set_insets(rmgui_layout_t *k, size_t index, int16_t *left, int16_t *top,
                       int16_t *right, int16_t *bottom, int l, int t, int r, int b)
{
    if (!in_range(l, INT16_MIN, INT16_MAX) || !in_range(t, INT16_MIN, INT16_MAX) ||
        !in_range(r, INT16_MIN, INT16_MAX) || !in_range(b, INT16_MIN, INT16_MAX))
        return -1;
    if (*left != l || *top != t || *right != r || *bottom != b) {
        *left = (int16_t)l; *top = (int16_t)t;
        *right = (int16_t)r; *bottom = (int16_t)b;
        rmgui__layout_mark(k, index, 1);
    }
    return 0;
}

int rmgui_layout_set_padding(rmgui_layout_t *k, size_t index, int l, int t, int r, int b)
{
    rmgui_layout_entry_t *e;
    if (!k || index >= k->node_count)
        return -1;
    e = &k->nodes[index];
    return set_insets(k, index, &e->pad_l, &e->pad_t, &e->pad_r, &e->pad_b, l, t, r, b);
}

int rmgui_layout_set_margin(rmgui_layout_t *k, size_t index, int l, int t, int r, int b)
{
    rmgui_layout_entry_t *e;
    if (!k || index >= k->node_count)
        return -1;
    e = &k->nodes[index];
    return set_insets(k, index, &e->mar_l, &e->mar_t, &e->mar_r, &e->mar_b, l, t, r, b);
}

int rmgui_layout_set_flex(rmgui_layout_t *k, size_t index, uint32_t flex)
{
    if (!k || index >= k->node_count)
        return -1;
    if (k->nodes[index].flex != flex) {
        k->nodes[index].flex = flex;
        rmgui__layout_mark(k, index, 1);
    }
    return 0;
}

int rmgui_layout_set_visual(rmgui_layout_t *k, size_t index, const rmgui_layout_visual_t *visual)
{
    rmgui_layout_visual_t next;
    if (!k || index >= k->node_count || !visual || !visual_valid(k, visual))
        return -1;
    next = *visual;
    if (!next.enabled) {
        memset(&next.transform, 0, sizeof next.transform);
        memset(&next.shadow, 0, sizeof next.shadow);
    }
    if (visual_equal(&k->nodes[index].visual, &next))
        return 0;
    if (k->nodes[index].visual.raise != next.raise)
        k->order_dirty = 1;
    k->nodes[index].visual = next;
    rmgui__layout_mark(k, index, 0);
    return 0;
}

static void mark_a11y(rmgui_layout_t *k, size_t index)
{
    unsigned damage = k->nodes[index].flags & RMGUI__LAYOUT_FLAG_DAMAGE;
    rmgui__layout_mark(k, index, 0);
    if (!damage)
        k->nodes[index].flags &= (uint8_t)~RMGUI__LAYOUT_FLAG_DAMAGE;
}

int rmgui_layout_set_a11y(rmgui_layout_t *k, size_t index,
                           const rmgui_a11y_record_t *record)
{
    if (!k || index >= k->node_count || !a11y_valid(k, record))
        return -1;
    if (!record && !k->nodes[index].a11y)
        return 0;
    k->nodes[index].a11y = record;
    mark_a11y(k, index);
    return 0;
}

void rmgui__layout_a11y_focus(rmgui_layout_t *k, size_t index)
{
    if (index < k->node_count && k->nodes[index].a11y)
        mark_a11y(k, index);
}

int rmgui_layout_node_get(const rmgui_layout_t *k, size_t index, rmgui_layout_node_t *out)
{
    const rmgui_layout_entry_t *e;
    if (!k || !out || index >= k->node_count)
        return -1;
    e = &k->nodes[index];
    memset(out, 0, sizeof *out);
    out->id = e->id;
    out->kind = (rmgui_layout_node_kind_t)e->kind;
    out->preferred_w = e->preferred_w; out->preferred_h = e->preferred_h;
    out->min_w = e->min_w; out->min_h = e->min_h;
    out->text = e->text; out->font_px = e->font_px;
    out->text_measure_userdata = e->text_measure_userdata;
    out->a11y = e->a11y;
    out->text_lines[0] = e->text_lines[0];
    out->text_lines[1] = e->text_lines[1];
    out->text_line_capacity = e->text_line_capacity;
    out->max_w = e->max_w; out->max_h = e->max_h; out->max_bound = e->max_bound;
    out->pad_l = e->pad_l; out->pad_t = e->pad_t; out->pad_r = e->pad_r;
    out->pad_b = e->pad_b; out->gap = e->gap;
    out->mar_l = e->mar_l; out->mar_t = e->mar_t; out->mar_r = e->mar_r;
    out->mar_b = e->mar_b;
    out->flex = e->flex;
    out->align = (rmgui_layout_align_t)e->align;
    out->align_h = (rmgui_layout_align_t)e->align_h;
    out->align_v = (rmgui_layout_align_t)e->align_v;
    out->main_align = (rmgui_layout_main_align_t)e->main_align;
    out->overflow = (rmgui_layout_overflow_t)e->overflow;
    out->focusable = (e->flags & RMGUI__LAYOUT_FLAG_FOCUSABLE) != 0;
    out->hidden = (e->flags & RMGUI__LAYOUT_FLAG_HIDDEN) != 0;
    out->grid = e->grid; out->scroll = e->scroll; out->overlay = e->overlay;
    out->fitted_anchor = e->fitted >= 0 ? k->nodes[e->fitted].id : 0;
    out->fitted_y = e->fitted_y; out->fitted_right = e->fitted_right;
    out->image_w = e->image_w; out->image_h = e->image_h;
    out->image_max_scale = e->image_max_scale;
    out->image_fit = (rmgui_layout_image_fit_t)e->image_fit;
    out->corner_radius = e->corner_radius;
    out->shape = e->shape;
    out->text_align = (rmgui_layout_align_t)e->text_align;
    out->visual = e->visual;
    return 0;
}

rmgui_layout_links_t rmgui_layout_links(const rmgui_layout_t *k, size_t index)
{
    rmgui_layout_links_t links = {-1, -1, -1};
    if (k && index < k->node_count) {
        links.parent = k->nodes[index].parent;
        links.first_child = k->nodes[index].first_child;
        links.next_sibling = k->nodes[index].next_sibling;
    }
    return links;
}

int rmgui_layout_find(const rmgui_layout_t *k, uint64_t id, size_t *index)
{
    int found;
    if (!k || !index || !id || (found = rmgui__layout_find(k, id)) < 0)
        return -1;
    *index = (size_t)found;
    return 0;
}
