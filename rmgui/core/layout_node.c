/* uk_node.c — the retained node arena's primitives and bookkeeping
 * (#876).
 *
 * Responsibility: node identity and liveness — revision stamping, the
 * dirty-set record/compact/promote machinery, subtree marking, declaration
 * validation/equality and assignment, the public add/update/invalidate/
 * acknowledge/dependency/work queries, arena reset, and node lookup.
 *
 * State/authority owner: none at file scope. The arena, dependency stamps
 * and dirty sets live inside rmgui_layout_t; structural mutation of the graph
 * itself is uk_node_mutation.c's job, built on these primitives.
 *
 * Dependencies: libc only, uk_kernel.h vocabulary, the family seam. The
 * dirty/revision helpers here are the family's shared bookkeeping (see
 * uk_kernel_internal.h).
 *
 * Boundary: library-side (rmgui), no host callbacks except the kernel's
 * own optional work_check seam.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876).
 */

#include "layout_internal.h"

#include <string.h>

uint64_t rmgui__layout_revision_next(rmgui_layout_t *k)
{
    size_t i;
    if (k->node_revision != UINT64_MAX)
        return ++k->node_revision;
    k->node_revision = 1;
    k->node_dirty.count = 0;
    k->node_dirty.full = 1;
    for (i = 0; i < k->node_count; ++i) {
        rmgui_layout_dependency_t *dependency = &k->node_dependencies[i];
        dependency->declaration_revision = 1;
        dependency->measure_revision = 1;
        dependency->arrange_revision = 1;
        dependency->paint_revision = 1;
        dependency->measured_revision = 0;
        dependency->arranged_revision = 0;
        dependency->dirty = RMGUI_LAYOUT_DIRTY_ALL;
    }
    return 1;
}

static void node_dirty_promote_full(rmgui_layout_t *k)
{
    size_t i;
    k->node_dirty.count = 0;
    k->node_dirty.full = 1;
    for (i = 0; i < k->node_count; ++i) {
        rmgui_layout_dependency_t *dependency = &k->node_dependencies[i];
        dependency->dirty |= RMGUI_LAYOUT_DIRTY_ALL;
        dependency->declaration_revision = k->node_revision;
        dependency->measure_revision = k->node_revision;
        dependency->arrange_revision = k->node_revision;
        dependency->paint_revision = k->node_revision;
    }
}

static void node_dirty_record(rmgui_layout_t *k, size_t index)
{
    size_t i;
    if (k->node_dirty.full)
        return;
    for (i = 0; i < k->node_dirty.count; ++i)
        if (k->node_dirty.nodes[i] == index)
            return;
    if (k->node_dirty.count == RMGUI_LAYOUT_DIRTY_CAP) {
        node_dirty_promote_full(k);
        return;
    }
    k->node_dirty.nodes[k->node_dirty.count++] = index;
}

void rmgui__layout_dirty_compact(rmgui_layout_t *k)
{
    size_t i, count = 0;
    for (i = 0; i < k->node_count; ++i) {
        if (!k->node_dependencies[i].dirty)
            continue;
        if (count == RMGUI_LAYOUT_DIRTY_CAP) {
            k->node_dirty.count = 0;
            k->node_dirty.full = 1;
            return;
        }
        k->node_dirty.nodes[count++] = i;
    }
    k->node_dirty.count = count;
    k->node_dirty.full = 0;
}

void rmgui__layout_mark(rmgui_layout_t *k, size_t index, unsigned dirty,
                      uint64_t revision)
{
    rmgui_layout_dependency_t *dependency;
    if (index >= k->node_count || !dirty)
        return;
    dependency = &k->node_dependencies[index];
    dependency->dirty |= dirty;
    if (dirty & RMGUI_LAYOUT_DIRTY_DECLARATION)
        dependency->declaration_revision = revision;
    if (dirty & RMGUI_LAYOUT_DIRTY_MEASURE)
        dependency->measure_revision = revision;
    if (dirty & RMGUI_LAYOUT_DIRTY_ARRANGE)
        dependency->arrange_revision = revision;
    if (dirty & RMGUI_LAYOUT_DIRTY_PAINT)
        dependency->paint_revision = revision;
    node_dirty_record(k, index);
}

int rmgui__layout_fixed_island(const rmgui_layout_t *k, size_t index)
{
    const rmgui_layout_node_t *node = &k->nodes[index];
    const rmgui_layout_node_t *parent;
    if (node->preferred_w <= 0 || node->preferred_h <= 0 ||
        node->flex || node->fitted_anchor || node->overlay ||
        node->parent < 0 || (size_t)node->parent >= k->node_count)
        return 0;
    parent = &k->nodes[node->parent];
    return parent->kind != RMGUI_LAYOUT_NODE_KIND_GRID &&
           parent->kind != RMGUI_LAYOUT_NODE_KIND_SCROLL &&
           rmgui_layout_overflow_axis_policy(parent->overflow, 1) !=
               RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP;
}

static void node_mark_ancestors(rmgui_layout_t *k, size_t index,
                                unsigned dirty, uint64_t revision,
                                int allow_fixed_stop)
{
    unsigned guard = 0;
    int parent;
    if (allow_fixed_stop && rmgui__layout_fixed_island(k, index))
        return;
    parent = k->nodes[index].parent;
    while (parent >= 0 && (size_t)parent < k->node_count &&
           guard++ < RMGUI_LAYOUT_MAX_NODES) {
        rmgui__layout_mark(k, (size_t)parent, dirty, revision);
        parent = k->nodes[parent].parent;
    }
}

void rmgui__layout_mark_descendants(rmgui_layout_t *k, size_t index,
                                  unsigned dirty, uint64_t revision)
{
    size_t i;
    for (i = 0; i < k->node_count; ++i) {
        unsigned guard = 0;
        int parent = k->nodes[i].parent;
        while (parent >= 0 && (size_t)parent < k->node_count &&
               guard++ < RMGUI_LAYOUT_MAX_NODES) {
            if ((size_t)parent == index) {
                rmgui__layout_mark(k, i, dirty, revision);
                break;
            }
            parent = k->nodes[parent].parent;
        }
    }
}

static int node_declaration_valid(const rmgui_layout_t *k, size_t index,
                                  const rmgui_layout_node_t *node)
{
    size_t i;
    if (!node || !node->id || node->kind >= RMGUI_LAYOUT_NODE_KIND_COUNT ||
        node->align > RMGUI_LAYOUT_ALIGN_STRETCH ||
        node->align_h > RMGUI_LAYOUT_ALIGN_STRETCH ||
        node->align_v > RMGUI_LAYOUT_ALIGN_STRETCH ||
        node->main_align > RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN ||
        node->overflow > RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS ||
        node->image_fit > RMGUI_LAYOUT_IMAGE_FIT_COVER ||
        node->text_run_count > RMGUI_TEXT_RUNS_MAX ||
        (node->grid && node->grid > k->grid_count) ||
        (node->scroll && node->scroll > k->scroll_count) ||
        (node->overlay && node->overlay > k->overlay_count) ||
        (node->text && strlen(node->text) >= RMGUI_TEXT_MEASURE_CAP))
        return 0;
    for (i = 0; i < k->node_count; ++i)
        if (i != index && k->nodes[i].id == node->id)
            return 0;
    return 1;
}

static int node_intrinsic_equal(const rmgui_layout_node_t *a, const rmgui_layout_node_t *b)
{
    return a->kind == b->kind &&
           a->preferred_w == b->preferred_w &&
           a->preferred_h == b->preferred_h &&
           a->min_w == b->min_w && a->min_h == b->min_h &&
           a->text == b->text && a->font_px == b->font_px &&
           a->text_run_count == b->text_run_count &&
           a->max_w == b->max_w && a->max_h == b->max_h &&
           a->max_bound == b->max_bound &&
           a->pad_l == b->pad_l && a->pad_t == b->pad_t &&
           a->pad_r == b->pad_r && a->pad_b == b->pad_b &&
           a->gap == b->gap &&
           a->mar_l == b->mar_l && a->mar_t == b->mar_t &&
           a->mar_r == b->mar_r && a->mar_b == b->mar_b &&
           a->flex == b->flex && a->align == b->align &&
           a->align_h == b->align_h && a->align_v == b->align_v &&
           a->main_align == b->main_align &&
           a->overflow == b->overflow && a->hidden == b->hidden &&
           a->grid == b->grid && a->scroll == b->scroll &&
           a->overlay == b->overlay &&
           a->fitted_anchor == b->fitted_anchor &&
           a->fitted_y == b->fitted_y &&
           a->fitted_right == b->fitted_right &&
           a->image_w == b->image_w && a->image_h == b->image_h &&
           a->image_max_scale == b->image_max_scale &&
           a->image_fit == b->image_fit;
}

static int node_declaration_equal(const rmgui_layout_node_t *a, const rmgui_layout_node_t *b)
{
    return node_intrinsic_equal(a, b) &&
           a->id == b->id && a->focusable == b->focusable &&
           a->corner_radius == b->corner_radius &&
           a->text_align == b->text_align;
}

static void node_assign_declaration(rmgui_layout_node_t *destination,
                                    const rmgui_layout_node_t *source)
{
    int parent = destination->parent;
    int first_child = destination->first_child;
    int next_sibling = destination->next_sibling;
    int x = destination->x, y = destination->y;
    int w = destination->w, h = destination->h;
    int clip_x = destination->clip_x, clip_y = destination->clip_y;
    int clip_w = destination->clip_w, clip_h = destination->clip_h;
    unsigned clipped = destination->clipped;
    unsigned text_truncated = destination->text_truncated;
    unsigned text_bytes = destination->text_bytes;
    unsigned text_ellipsis = destination->text_ellipsis;
    int image_scale = destination->image_scale;
    uint16_t owner = destination->owner;
    unsigned desktop = destination->desktop;
    *destination = *source;
    destination->parent = parent;
    destination->first_child = first_child;
    destination->next_sibling = next_sibling;
    destination->x = x; destination->y = y;
    destination->w = w; destination->h = h;
    destination->clip_x = clip_x; destination->clip_y = clip_y;
    destination->clip_w = clip_w; destination->clip_h = clip_h;
    destination->clipped = clipped;
    destination->text_truncated = text_truncated;
    destination->text_bytes = text_bytes;
    destination->text_ellipsis = text_ellipsis;
    destination->image_scale = image_scale;
    destination->owner = owner;
    destination->desktop = desktop;
}

int rmgui_layout_node_update(rmgui_layout_t *k, size_t slot, size_t index,
                   const rmgui_layout_node_t *node, uint64_t content_revision)
{
    rmgui_layout_node_t *current;
    rmgui_layout_dependency_t *dependency;
    uint64_t revision;
    int intrinsic_changed;
    if (!k || slot >= RMGUI_PACKAGE_MAX || !rmgui_package_is_enabled(k, slot) ||
        index >= k->node_count ||
        k->nodes[index].owner != (uint16_t)(slot + 1) ||
        !node_declaration_valid(k, index, node))
        return -1;
    current = &k->nodes[index];
    dependency = &k->node_dependencies[index];
    if (node->id != current->id ||
        node->parent != current->parent ||
        node->first_child != current->first_child ||
        node->next_sibling != current->next_sibling)
        return -1;
    if (node_declaration_equal(current, node) &&
        dependency->content_revision == content_revision) {
        k->tracked_mutations = 1;
        return 0;
    }
    intrinsic_changed = !node_intrinsic_equal(current, node) ||
                        dependency->content_revision != content_revision;
    revision = rmgui__layout_revision_next(k);
    node_assign_declaration(current, node);
    dependency->content_revision = content_revision;
    rmgui__layout_mark(k, index, RMGUI_LAYOUT_DIRTY_DECLARATION | RMGUI_LAYOUT_DIRTY_PAINT,
              revision);
    if (intrinsic_changed) {
        rmgui__layout_mark(k, index, RMGUI_LAYOUT_DIRTY_MEASURE | RMGUI_LAYOUT_DIRTY_ARRANGE,
                  revision);
        node_mark_ancestors(k, index,
            RMGUI_LAYOUT_DIRTY_MEASURE | RMGUI_LAYOUT_DIRTY_ARRANGE |
                RMGUI_LAYOUT_DIRTY_PAINT,
            revision, 1);
        rmgui__layout_mark_descendants(k, index,
                              RMGUI_LAYOUT_DIRTY_ARRANGE | RMGUI_LAYOUT_DIRTY_PAINT,
                              revision);
    }
    k->tracked_mutations = 1;
    k->node_work.changed_nodes++;
    return 0;
}

int rmgui_layout_node_invalidate(rmgui_layout_t *k, size_t slot, size_t index,
                       unsigned dirty, uint64_t resource_revision)
{
    uint64_t revision;
    if (!k || slot >= RMGUI_PACKAGE_MAX || !rmgui_package_is_enabled(k, slot) ||
        index >= k->node_count ||
        k->nodes[index].owner != (uint16_t)(slot + 1) ||
        !dirty || (dirty & ~RMGUI_LAYOUT_DIRTY_ALL))
        return -1;
    if (dirty & RMGUI_LAYOUT_DIRTY_MEASURE)
        dirty |= RMGUI_LAYOUT_DIRTY_ARRANGE | RMGUI_LAYOUT_DIRTY_PAINT;
    if (dirty & RMGUI_LAYOUT_DIRTY_ARRANGE)
        dirty |= RMGUI_LAYOUT_DIRTY_PAINT;
    if (k->node_dependencies[index].resource_revision == resource_revision &&
        !(dirty & ~k->node_dependencies[index].dirty))
        return 0;
    revision = rmgui__layout_revision_next(k);
    k->node_dependencies[index].resource_revision = resource_revision;
    rmgui__layout_mark(k, index, dirty, revision);
    if (dirty & RMGUI_LAYOUT_DIRTY_MEASURE)
        node_mark_ancestors(k, index, dirty, revision, 1);
    if (dirty & RMGUI_LAYOUT_DIRTY_ARRANGE)
        rmgui__layout_mark_descendants(k, index,
                              RMGUI_LAYOUT_DIRTY_ARRANGE | RMGUI_LAYOUT_DIRTY_PAINT,
                              revision);
    k->tracked_mutations = 1;
    k->node_work.changed_nodes++;
    return 0;
}

int rmgui_layout_node_acknowledge(rmgui_layout_t *k, size_t index, unsigned dirty,
                        uint64_t revision)
{
    rmgui_layout_dependency_t *dependency;
    uint64_t current;
    if (!k || index >= k->node_count ||
        (dirty != RMGUI_LAYOUT_DIRTY_DECLARATION &&
         dirty != RMGUI_LAYOUT_DIRTY_MEASURE &&
         dirty != RMGUI_LAYOUT_DIRTY_ARRANGE &&
         dirty != RMGUI_LAYOUT_DIRTY_PAINT))
        return -1;
    dependency = &k->node_dependencies[index];
    current = dirty == RMGUI_LAYOUT_DIRTY_DECLARATION
        ? dependency->declaration_revision
        : dirty == RMGUI_LAYOUT_DIRTY_MEASURE
            ? dependency->measure_revision
            : dirty == RMGUI_LAYOUT_DIRTY_ARRANGE
                ? dependency->arrange_revision
                : dependency->paint_revision;
    if (current != revision)
        return 0;
    dependency->dirty &= ~dirty;
    rmgui__layout_dirty_compact(k);
    return 1;
}

const rmgui_layout_dependency_t *
rmgui_layout_node_dependency(const rmgui_layout_t *k, size_t index)
{
    return k && index < k->node_count ? &k->node_dependencies[index] : NULL;
}

const rmgui_layout_dirty_set_t *rmgui_layout_dirty_set(const rmgui_layout_t *k)
{
    return k ? &k->node_dirty : NULL;
}

rmgui_layout_work_t rmgui_layout_work(const rmgui_layout_t *k)
{
    rmgui_layout_work_t empty = {0, 0, 0, 0, 0};
    return k ? k->node_work : empty;
}

void rmgui_layout_work_reset(rmgui_layout_t *k)
{
    if (k)
        memset(&k->node_work, 0, sizeof k->node_work);
}

int rmgui_layout_node_add(rmgui_layout_t *k, size_t slot, const rmgui_layout_node_t *node,
                size_t *index)
{
    rmgui_package_quota_t delta = {0, 0, 1, 0, 0};
    uint64_t revision;
    size_t added;
    if (!k || !node || k->node_count == RMGUI_LAYOUT_MAX_NODES ||
        slot >= RMGUI_PACKAGE_MAX ||
        !node_declaration_valid(k, k->node_count, node) ||
        rmgui_package_charge(k, slot, delta) != 0)
        return -1;
    added = k->node_count++;
    k->nodes[added] = *node;
    k->nodes[added].owner = (uint16_t)(slot + 1);
    memset(&k->node_dependencies[added], 0,
           sizeof k->node_dependencies[added]);
    revision = rmgui__layout_revision_next(k);
    rmgui__layout_mark(k, added, RMGUI_LAYOUT_DIRTY_ALL, revision);
    if (index)
        *index = added;
    return 0;
}

int rmgui_layout_nodes_reset(rmgui_layout_t *k, size_t slot) {
    size_t i;
    rmgui_package_t *p;
    if (!k || slot >= RMGUI_PACKAGE_MAX) return -1;
    p = &k->packages[slot];
    if (p->state == RMGUI_PACKAGE_STATE_EMPTY) return -1;
    for (i = 0; i < k->node_count; ++i)
        if (k->nodes[i].owner != (uint16_t)(slot + 1)) return -1;
    p->used.nodes = p->used.nodes >= (uint64_t)k->node_count
                        ? p->used.nodes - (uint64_t)k->node_count : 0;
    k->node_count = 0;
    k->grid_count = 0;
    k->overlay_count = 0;
    k->focus_node = 0;
    memset(k->node_dependencies, 0, sizeof k->node_dependencies);
    memset(&k->node_dirty, 0, sizeof k->node_dirty);
    k->tracked_mutations = 0;
    k->old_footprint_valid = 0;
    k->old_footprint_full = 0;
    return 0;
}

const rmgui_layout_node_t *rmgui_layout_node_get(const rmgui_layout_t *k, size_t index) {
    if (!k || index >= k->node_count) return NULL;
    return &k->nodes[index];
}

const rmgui_layout_node_t *rmgui_layout_node_find(const rmgui_layout_t *k, uint64_t id) {
    size_t i;
    if (!k || id == 0) return NULL;
    for (i = 0; i < k->node_count; ++i)
        if (k->nodes[i].id == id) return &k->nodes[i];
    return NULL;
}
