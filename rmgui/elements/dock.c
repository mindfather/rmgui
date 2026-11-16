/* Fixed-slot docking model; only successful changes advance generation. */
#include "dock.h"

#include <limits.h>
#include <string.h>

static int valid_rect(rmgui_rect_t r, int positive)
{
    return (positive ? r.w > 0 && r.h > 0 : r.w >= 0 && r.h >= 0) &&
           (int64_t)r.x + r.w <= INT_MAX && (int64_t)r.x + r.w >= INT_MIN &&
           (int64_t)r.y + r.h <= INT_MAX && (int64_t)r.y + r.h >= INT_MIN;
}

static int locate(const rmgui_dock_t *d, uint64_t id, size_t *slot, size_t *index)
{
    size_t n, i;
    if (!d || !id) return -1;
    for (n = 0; n < d->node_capacity; ++n) {
        const rmgui_dock_node_t *g = &d->nodes[n];
        if (!g->used || g->kind != RMGUI_DOCK_GROUP) continue;
        for (i = 0; i < g->count; ++i)
            if (g->ids[i] == id) {
                if (slot) *slot = (size_t)n;
                if (index) *index = (size_t)i;
                return 0;
            }
    }
    return -1;
}
static size_t aspect_slot(const rmgui_dock_t *d, uint64_t id)
{
    size_t i;
    for (i = 0; i < d->window_capacity; ++i)
        if (d->aspects[i].id == id) return i;
    return RMGUI_DOCK_NONE;
}

static void reset_node(rmgui_dock_node_t *node)
{
    uint64_t *ids = node->ids;
    memset(node, 0, sizeof *node);
    node->ids = ids;
}

static void discard_group(rmgui_dock_t *d, size_t slot)
{
    size_t parent = d->nodes[slot].parent, sibling, grand;
    if (parent == RMGUI_DOCK_NONE) {
        if (d->root == slot) d->root = RMGUI_DOCK_NONE;
    } else {
        sibling = d->nodes[parent].first == slot ?
            d->nodes[parent].second : d->nodes[parent].first;
        grand = d->nodes[parent].parent;
        d->nodes[sibling].parent = grand;
        if (grand == RMGUI_DOCK_NONE) d->root = sibling;
        else if (d->nodes[grand].first == parent) d->nodes[grand].first = sibling;
        else d->nodes[grand].second = sibling;
        reset_node(&d->nodes[parent]);
    }
    reset_node(&d->nodes[slot]);
}

static int free_slots(const rmgui_dock_t *d)
{
    size_t i;
    int total = 0;
    for (i = 0; i < d->node_capacity; ++i) total += !d->nodes[i].used;
    return total;
}

static size_t alloc_node(rmgui_dock_t *d)
{
    size_t i;
    for (i = 0; i < d->node_capacity; ++i)
        if (!d->nodes[i].used) {
            reset_node(&d->nodes[i]);
            d->nodes[i].used = 1;
            d->nodes[i].parent = d->nodes[i].first = d->nodes[i].second = RMGUI_DOCK_NONE;
            return (size_t)i;
        }
    return RMGUI_DOCK_NONE;
}

static void detach(rmgui_dock_t *d, size_t slot, size_t index)
{
    rmgui_dock_node_t *g = &d->nodes[slot];
    size_t i;
    for (i = index; i + 1 < g->count; ++i) g->ids[i] = g->ids[i + 1];
    g->ids[--g->count] = 0;
    if (g->count) {
        if (g->active > index) --g->active;
        if (g->active >= g->count) g->active = g->count - 1;
        return;
    }
    discard_group(d, slot);
}

static void insert(rmgui_dock_node_t *g, uint64_t id, size_t index)
{
    size_t i;
    for (i = g->count; i > index; --i) g->ids[i] = g->ids[i - 1];
    g->ids[index] = id;
    if (g->count && g->active >= index) ++g->active;
    ++g->count;
    g->active = index;
}

int rmgui_dock_init(rmgui_dock_t *d, rmgui_dock_node_t *nodes,
                    size_t node_capacity, uint64_t *ids, size_t id_capacity,
                    rmgui_dock_aspect_t *aspects, size_t window_capacity)
{
    if (!d || !nodes || !ids || !aspects || !node_capacity || !window_capacity ||
        node_capacity > INT_MAX || window_capacity > INT_MAX ||
        node_capacity > SIZE_MAX / sizeof *nodes ||
        window_capacity > SIZE_MAX / sizeof *aspects ||
        node_capacity > SIZE_MAX / window_capacity ||
        node_capacity * window_capacity > SIZE_MAX / sizeof *ids ||
        id_capacity < node_capacity * window_capacity)
        return -1;
    memset(d, 0, sizeof *d);
    memset(nodes, 0, node_capacity * sizeof *nodes);
    memset(aspects, 0, window_capacity * sizeof *aspects);
    d->nodes = nodes;
    d->aspects = aspects;
    d->node_capacity = node_capacity;
    d->window_capacity = window_capacity;
    for (size_t i = 0; i < node_capacity; ++i)
        nodes[i].ids = ids + i * window_capacity;
    d->root = RMGUI_DOCK_NONE;
    return 0;
}

static int place(rmgui_dock_t *d, uint64_t id, size_t source, size_t source_index,
                 uint64_t target, rmgui_dock_placement_t placement, size_t index,
                 rmgui_rect_t frame)
{
    size_t dest = RMGUI_DOCK_NONE, ignored, group, split, old_parent;
    int nodes_needed, freed = 0;
    rmgui_dock_node_t *g;
    if (!d || !id || (unsigned)placement > RMGUI_DOCK_FLOAT ||
        (source == RMGUI_DOCK_NONE && (d->window_count == d->window_capacity ||
                                      locate(d, id, NULL, NULL) == 0))) return -1;
    if (source != RMGUI_DOCK_NONE) {
        if (source >= d->node_capacity || !d->nodes[source].used ||
            source_index >= d->nodes[source].count || d->nodes[source].ids[source_index] != id)
            return -1;
        if (d->nodes[source].count == 1) freed = d->nodes[source].parent == RMGUI_DOCK_NONE ? 1 : 2;
    }
    if (placement == RMGUI_DOCK_FLOAT) {
        if (!valid_rect(frame, 1)) return -1;
        nodes_needed = 1;
    } else if (d->root == RMGUI_DOCK_NONE &&
               placement == RMGUI_DOCK_TAB && target == 0) {
        if (index != 0 && index != RMGUI_DOCK_NONE) return -1;
        nodes_needed = 1;
    } else {
        if (locate(d, target, &dest, &ignored) != 0) return -1;
        g = &d->nodes[dest];
        if (placement == RMGUI_DOCK_TAB) {
            size_t after = g->count - (source == dest);
            if (index == RMGUI_DOCK_NONE) index = (size_t)after;
            if (index > after || (after >= d->window_capacity && source != dest)) return -1;
            nodes_needed = 0;
            if (source == dest) freed = 0;
            if (source == dest && g->count == 1) {
                if (index != 0) return -1;
                return 0;
            }
        } else {
            if (g->floating || (source == dest && g->count == 1)) return -1;
            nodes_needed = 2;
        }
    }
    if (free_slots(d) + freed < nodes_needed) return -1;
    if (source != RMGUI_DOCK_NONE) detach(d, source, source_index);
    else {
        size_t i;
        for (i = 0; i < d->window_capacity; ++i)
            if (!d->aspects[i].id) { d->aspects[i].id = id; break; }
        ++d->window_count;
    }
    if (placement == RMGUI_DOCK_TAB && dest != RMGUI_DOCK_NONE) {
        insert(&d->nodes[dest], id, index);
    } else if (placement == RMGUI_DOCK_FLOAT || dest == RMGUI_DOCK_NONE) {
        group = alloc_node(d);
        g = &d->nodes[group];
        g->kind = RMGUI_DOCK_GROUP;
        g->count = 1;
        g->ids[0] = id;
        if (placement == RMGUI_DOCK_FLOAT) {
            g->floating = 1;
            g->frame = frame;
            g->z = ++d->z_top;
        } else d->root = group;
    } else {
        /* The old group's slot survives detaching a different singleton;
         * its parent may have collapsed, so read its current parent now. */
        old_parent = d->nodes[dest].parent;
        group = alloc_node(d);
        split = alloc_node(d);
        g = &d->nodes[group];
        g->kind = RMGUI_DOCK_GROUP;
        g->count = 1;
        g->ids[0] = id;
        g->parent = split;
        d->nodes[split].kind = placement == RMGUI_DOCK_LEFT || placement == RMGUI_DOCK_RIGHT
                                     ? RMGUI_DOCK_SPLIT_H : RMGUI_DOCK_SPLIT_V;
        d->nodes[split].parent = old_parent;
        d->nodes[split].ratio = 500;
        if (placement == RMGUI_DOCK_LEFT || placement == RMGUI_DOCK_TOP) {
            d->nodes[split].first = group;
            d->nodes[split].second = dest;
        } else {
            d->nodes[split].first = dest;
            d->nodes[split].second = group;
        }
        d->nodes[dest].parent = split;
        if (old_parent == RMGUI_DOCK_NONE) d->root = split;
        else if (d->nodes[old_parent].first == dest) d->nodes[old_parent].first = split;
        else d->nodes[old_parent].second = split;
    }
    ++d->generation;
    return 0;
}

int rmgui_dock_add(rmgui_dock_t *d, uint64_t id, uint64_t target,
                   rmgui_dock_placement_t placement, size_t index, rmgui_rect_t frame)
{
    return place(d, id, RMGUI_DOCK_NONE, 0, target, placement, index, frame);
}

int rmgui_dock_move(rmgui_dock_t *d, uint64_t id, uint64_t target,
                    rmgui_dock_placement_t placement, size_t index, rmgui_rect_t frame)
{
    size_t slot, at;
    if (locate(d, id, &slot, &at) != 0) return -1;
    return place(d, id, slot, at, target, placement, index, frame);
}
/* Validate before detaching: the target node survives its sibling's collapse. */
static int group_destination(const rmgui_dock_t *d, size_t source,
                             uint64_t target, rmgui_dock_placement_t placement,
                             size_t *index, rmgui_rect_t frame, size_t *dest)
{
    size_t ignored;
    const rmgui_dock_node_t *g = &d->nodes[source];
    *dest = RMGUI_DOCK_NONE;
    if ((unsigned)placement > RMGUI_DOCK_FLOAT) return -1;
    if (placement == RMGUI_DOCK_FLOAT)
        return valid_rect(frame, 1) ? 0 : -1;
    if (d->root == RMGUI_DOCK_NONE && placement == RMGUI_DOCK_TAB && target == 0)
        return (*index == 0 || *index == RMGUI_DOCK_NONE) ? 0 : -1;
    if (locate(d, target, dest, &ignored) != 0) return -1;
    if (*dest == source) {
        if (placement != RMGUI_DOCK_TAB) return -1;
        if (*index == RMGUI_DOCK_NONE) *index = g->count;
        return *index <= g->count ? 0 : -1;
    }
    if (placement == RMGUI_DOCK_TAB) {
        size_t count = d->nodes[*dest].count;
        if (*index == RMGUI_DOCK_NONE) *index = (size_t)count;
        return *index <= count && count + g->count <= d->window_capacity ? 0 : -1;
    }
    return !d->nodes[*dest].floating &&
           free_slots(d) + (g->parent != RMGUI_DOCK_NONE) >= 1 ? 0 : -1;
}

int rmgui_dock_move_group(rmgui_dock_t *d, uint64_t source_id, uint64_t target,
                          rmgui_dock_placement_t placement, size_t index,
                          rmgui_rect_t frame)
{
    size_t source, dest, old_parent, split;
    rmgui_dock_node_t *g, *to;
    size_t i;
    if (locate(d, source_id, &source, NULL) != 0 ||
        group_destination(d, source, target, placement, &index, frame, &dest) != 0)
        return -1;
    if (source == dest) return 0;
    g = &d->nodes[source];
    if (placement == RMGUI_DOCK_TAB && dest != RMGUI_DOCK_NONE) {
        size_t count = g->count, active = g->active;
        const uint64_t *ids = g->ids;
        to = &d->nodes[dest];
        for (i = to->count; i > index; --i) to->ids[i + count - 1] = to->ids[i - 1];
        memcpy(&to->ids[index], ids, count * sizeof ids[0]);
        to->count += count;
        to->active = index + active;
        discard_group(d, source);
    } else {
        old_parent = g->parent;
        if (old_parent != RMGUI_DOCK_NONE) {
            size_t sibling = d->nodes[old_parent].first == source ?
                d->nodes[old_parent].second : d->nodes[old_parent].first;
            size_t grand = d->nodes[old_parent].parent;
            d->nodes[sibling].parent = grand;
            if (grand == RMGUI_DOCK_NONE) d->root = sibling;
            else if (d->nodes[grand].first == old_parent)
                d->nodes[grand].first = sibling;
            else d->nodes[grand].second = sibling;
            reset_node(&d->nodes[old_parent]);
        } else if (d->root == source) d->root = RMGUI_DOCK_NONE;
        g->parent = RMGUI_DOCK_NONE;
        g->floating = placement == RMGUI_DOCK_FLOAT;
        if (placement == RMGUI_DOCK_FLOAT) {
            g->frame = frame;
            g->z = ++d->z_top;
        } else if (dest == RMGUI_DOCK_NONE) {
            g->frame = (rmgui_rect_t){0, 0, 0, 0};
            g->z = 0;
            d->root = source;
        } else {
            g->frame = (rmgui_rect_t){0, 0, 0, 0};
            g->z = 0;
            old_parent = d->nodes[dest].parent;
            split = alloc_node(d);
            d->nodes[split].kind =
                placement == RMGUI_DOCK_LEFT || placement == RMGUI_DOCK_RIGHT ?
                RMGUI_DOCK_SPLIT_H : RMGUI_DOCK_SPLIT_V;
            d->nodes[split].parent = old_parent;
            d->nodes[split].ratio = 500;
            if (placement == RMGUI_DOCK_LEFT || placement == RMGUI_DOCK_TOP) {
                d->nodes[split].first = source;
                d->nodes[split].second = dest;
            } else {
                d->nodes[split].first = dest;
                d->nodes[split].second = source;
            }
            g->parent = d->nodes[dest].parent = split;
            if (old_parent == RMGUI_DOCK_NONE) d->root = split;
            else if (d->nodes[old_parent].first == dest)
                d->nodes[old_parent].first = split;
            else d->nodes[old_parent].second = split;
        }
    }
    ++d->generation;
    return 0;
}

int rmgui_dock_remove(rmgui_dock_t *d, uint64_t id)
{
    size_t slot, at;
    if (locate(d, id, &slot, &at) != 0) return -1;
    detach(d, slot, at);
    --d->window_count;
    {
        size_t aspect = aspect_slot(d, id);
        if (aspect != RMGUI_DOCK_NONE) memset(&d->aspects[aspect], 0, sizeof d->aspects[aspect]);
    }
    ++d->generation;
    return 0;
}

int rmgui_dock_activate(rmgui_dock_t *d, uint64_t id)
{
    size_t slot, at;
    if (locate(d, id, &slot, &at) != 0) return -1;
    if (d->nodes[slot].active != at) {
        d->nodes[slot].active = at;
        ++d->generation;
    }
    return 0;
}

int rmgui_dock_raise(rmgui_dock_t *d, uint64_t id)
{
    size_t slot;
    if (locate(d, id, &slot, NULL) != 0 || !d->nodes[slot].floating) return -1;
    d->nodes[slot].z = ++d->z_top;
    ++d->generation;
    return 0;
}

int rmgui_dock_float_frame(rmgui_dock_t *d, uint64_t id, rmgui_rect_t frame)
{
    size_t slot;
    if (!valid_rect(frame, 1) || locate(d, id, &slot, NULL) != 0 ||
        !d->nodes[slot].floating) return -1;
    if (memcmp(&d->nodes[slot].frame, &frame, sizeof frame) != 0) {
        d->nodes[slot].frame = frame;
        ++d->generation;
    }
    return 0;
}
int rmgui_dock_aspect(rmgui_dock_t *d, uint64_t id,
                       uint32_t width, uint32_t height)
{
    size_t slot;
    if ((width == 0) != (height == 0) || locate(d, id, NULL, NULL) != 0)
        return -1;
    slot = aspect_slot(d, id);
    if (slot == RMGUI_DOCK_NONE) return -1;
    if (d->aspects[slot].width != width || d->aspects[slot].height != height) {
        d->aspects[slot].width = width;
        d->aspects[slot].height = height;
        ++d->generation;
    }
    return 0;
}

static uint32_t aspect_gcd(uint32_t a, uint32_t b)
{
    while (b) {
        uint32_t remainder = a % b;
        a = b;
        b = remainder;
    }
    return a;
}

int rmgui_dock_content_fit(const rmgui_dock_t *d, uint64_t id,
                            rmgui_rect_t client, rmgui_rect_t *out)
{
    size_t slot;
    rmgui_rect_t fit;
    uint32_t width, height, divisor, units;
    if (!out || !valid_rect(client, 0) || locate(d, id, NULL, NULL) != 0)
        return -1;
    slot = aspect_slot(d, id);
    if (slot == RMGUI_DOCK_NONE) return -1;
    width = d->aspects[slot].width;
    height = d->aspects[slot].height;
    fit = client;
    if (width) {
        divisor = aspect_gcd(width, height);
        width /= divisor;
        height /= divisor;
        units = (uint32_t)((uint32_t)client.w / width);
        if (units > (uint32_t)client.h / height)
            units = (uint32_t)client.h / height;
        fit.w = (int)(units * width);
        fit.h = (int)(units * height);
        fit.x += (client.w - fit.w) / 2;
        fit.y += (client.h - fit.h) / 2;
    }
    *out = fit;
    return 0;
}

static int bounded_size(int64_t value)
{
    return value > INT_MAX ? INT_MAX : (int)value;
}

static void measure_tree(rmgui_dock_t *d, size_t root)
{
    size_t slot = root, previous = RMGUI_DOCK_NONE;
    while (slot != RMGUI_DOCK_NONE) {
        rmgui_dock_node_t *n = &d->nodes[slot];
        size_t next;
        if (n->kind == RMGUI_DOCK_GROUP) {
            n->minimum.w = d->minimum.w;
            n->minimum.h = bounded_size((int64_t)d->minimum.h +
                (n->count == 1 ? d->title_height : d->tab_height));
            next = n->parent;
        } else if (previous == n->parent) {
            next = n->first;
        } else if (previous == n->first) {
            next = n->second;
        } else {
            rmgui_size_t a = d->nodes[n->first].minimum;
            rmgui_size_t b = d->nodes[n->second].minimum;
            n->minimum.w = n->kind == RMGUI_DOCK_SPLIT_H ?
                bounded_size((int64_t)a.w + b.w + d->splitter_width) :
                (a.w > b.w ? a.w : b.w);
            n->minimum.h = n->kind == RMGUI_DOCK_SPLIT_V ?
                bounded_size((int64_t)a.h + b.h + d->splitter_width) :
                (a.h > b.h ? a.h : b.h);
            next = n->parent;
        }
        previous = slot;
        slot = next;
    }
}

static int min_axis(const rmgui_dock_t *d, size_t slot, int horizontal)
{
    return horizontal ? d->nodes[slot].minimum.w : d->nodes[slot].minimum.h;
}

static int partition(const rmgui_dock_t *d, const rmgui_dock_node_t *n, int available)
{
    int horizontal = n->kind == RMGUI_DOCK_SPLIT_H;
    int a = min_axis(d, n->first, horizontal);
    int b = min_axis(d, n->second, horizontal);
    int64_t wanted = (int64_t)available * n->ratio / 1000;
    if ((int64_t)a + b > available)
        wanted = (int64_t)a + b ? (int64_t)available * a / ((int64_t)a + b) : wanted;
    else {
        if (wanted < a) wanted = a;
        if (wanted > available - b) wanted = available - b;
    }
    return (int)wanted;
}

static void layout(rmgui_dock_t *d, size_t root, rmgui_rect_t rect)
{
    size_t slot = root;
    measure_tree(d, root);
    d->nodes[root].allocation = rect;
    while (slot != RMGUI_DOCK_NONE) {
        rmgui_dock_node_t *n = &d->nodes[slot];
        rmgui_rect_t r = n->allocation;
        n->rect = rmgui_rect_intersect(r, d->viewport);
        if (n->kind == RMGUI_DOCK_GROUP) {
            int header = n->count == 1 ? d->title_height : d->tab_height;
            int h = n->rect.h < header ? n->rect.h : header;
            n->strip = (rmgui_rect_t){n->rect.x, n->rect.y, n->rect.w, h};
            n->content = (rmgui_rect_t){n->rect.x, n->rect.y + h,
                                      n->rect.w, n->rect.h - h};
        } else {
            int horizontal = n->kind == RMGUI_DOCK_SPLIT_H;
            int extent = horizontal ? r.w : r.h;
            int separator = extent < d->splitter_width ? extent : d->splitter_width;
            int available = extent - separator;
            int first = partition(d, n, available);
            rmgui_rect_t a = r, b = r;
            if (horizontal) {
                a.w = first;
                b.x = r.x + first + separator;
                b.w = available - first;
                n->splitter = rmgui_rect_intersect(
                    (rmgui_rect_t){r.x + first, r.y, separator, r.h}, d->viewport);
            } else {
                a.h = first;
                b.y = r.y + first + separator;
                b.h = available - first;
                n->splitter = rmgui_rect_intersect(
                    (rmgui_rect_t){r.x, r.y + first, r.w, separator}, d->viewport);
            }
            d->nodes[n->first].allocation = a;
            d->nodes[n->second].allocation = b;
            slot = n->first;
            continue;
        }
        while (d->nodes[slot].parent != RMGUI_DOCK_NONE &&
               d->nodes[d->nodes[slot].parent].second == slot)
            slot = d->nodes[slot].parent;
        if (d->nodes[slot].parent == RMGUI_DOCK_NONE) break;
        slot = d->nodes[d->nodes[slot].parent].second;
    }
}

int rmgui_dock_arrange(rmgui_dock_t *d, rmgui_rect_t viewport,
                       int title_height, int tab_height, int splitter_width,
                       rmgui_size_t minimum)
{
    size_t i;
    if (!d) return -1;
    if (viewport.w < 0) viewport.w = 0;
    if (viewport.h < 0) viewport.h = 0;
    if (!valid_rect(viewport, 0)) return -1;
    if (d->viewport.x != viewport.x || d->viewport.y != viewport.y ||
        d->viewport.w != viewport.w || d->viewport.h != viewport.h ||
        d->title_height != (title_height < 0 ? 0 : title_height) ||
        d->tab_height != (tab_height < 0 ? 0 : tab_height) ||
        d->splitter_width != (splitter_width < 0 ? 0 : splitter_width) ||
        d->minimum.w != (minimum.w < 0 ? 0 : minimum.w) ||
        d->minimum.h != (minimum.h < 0 ? 0 : minimum.h))
        d->drag.preview_valid = 0;
    d->viewport = viewport;
    d->title_height = title_height < 0 ? 0 : title_height;
    d->tab_height = tab_height < 0 ? 0 : tab_height;
    d->splitter_width = splitter_width < 0 ? 0 : splitter_width;
    d->minimum = (rmgui_size_t){minimum.w < 0 ? 0 : minimum.w,
                                minimum.h < 0 ? 0 : minimum.h};
    for (i = 0; i < d->node_capacity; ++i)
        if (d->nodes[i].used) {
            d->nodes[i].rect = d->nodes[i].strip = d->nodes[i].content =
                d->nodes[i].splitter = (rmgui_rect_t){0, 0, 0, 0};
        }
    if (d->root != RMGUI_DOCK_NONE) layout(d, d->root, viewport);
    for (i = 0; i < d->node_capacity; ++i)
        if (d->nodes[i].used && d->nodes[i].floating)
            layout(d, (size_t)i, d->nodes[i].frame);
    return 0;
}

int rmgui_dock_node(const rmgui_dock_t *d, size_t slot, rmgui_dock_node_t *out)
{
    if (!d || !out || slot >= d->node_capacity || !d->nodes[slot].used) return -1;
    *out = d->nodes[slot];
    return 0;
}

int rmgui_dock_window(const rmgui_dock_t *d, uint64_t id, rmgui_dock_window_t *out)
{
    size_t slot, at;
    const rmgui_dock_node_t *g;
    int start = 0, end = 0;
    size_t aspect;
    if (!out || locate(d, id, &slot, &at) != 0) return -1;
    g = &d->nodes[slot];
    if (g->count > 1) {
        start = (int)((int64_t)g->strip.w * at / g->count);
        end = (int)((int64_t)g->strip.w * (at + 1) / g->count);
    }
    aspect = aspect_slot(d, id);
    *out = (rmgui_dock_window_t){
        slot, at, g->active == at, g->floating, g->z, g->frame,
        g->count > 1 ?
            (rmgui_rect_t){g->strip.x + start, g->strip.y, end - start, g->strip.h} :
            (rmgui_rect_t){0, 0, 0, 0},
        g->content, d->aspects[aspect].width, d->aspects[aspect].height};
    return 0;
}

static int contains(rmgui_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
           (int64_t)x < (int64_t)r.x + r.w && (int64_t)y < (int64_t)r.y + r.h;
}

static int drag_begin(rmgui_dock_t *d, uint64_t id, uint8_t group)
{
    if (locate(d, id, NULL, NULL) != 0) return -1;
    d->drag.id = id;
    d->drag.generation = d->generation;
    d->drag.held = 1;
    d->drag.preview_valid = 0;
    d->drag.group = group;
    return 0;
}

int rmgui_dock_drag_begin(rmgui_dock_t *d, uint64_t id)
{
    return drag_begin(d, id, 0);
}

int rmgui_dock_drag_begin_group(rmgui_dock_t *d, uint64_t id)
{
    return drag_begin(d, id, 1);
}

int rmgui_dock_drag_hover(rmgui_dock_t *d, int x, int y, rmgui_dock_preview_t *out)
{
    size_t i, chosen = RMGUI_DOCK_NONE;
    uint32_t top = 0;
    rmgui_dock_preview_t p;
    rmgui_dock_node_t *g;
    if (!d || !out || !d->drag.held || d->drag.generation != d->generation) return -1;
    memset(&p, 0, sizeof p);
    p.index = RMGUI_DOCK_NONE;
    p.placement = RMGUI_DOCK_FLOAT;
    for (i = 0; i < d->node_capacity; ++i) {
        g = &d->nodes[i];
        if (g->used && g->floating && contains(g->rect, x, y) &&
            (chosen == RMGUI_DOCK_NONE || g->z >= top)) { chosen = i; top = g->z; }
    }
    if (chosen == RMGUI_DOCK_NONE)
        for (i = 0; i < d->node_capacity; ++i)
            if (d->nodes[i].used && d->nodes[i].kind == RMGUI_DOCK_GROUP &&
                !d->nodes[i].floating && contains(d->nodes[i].rect, x, y)) {
                chosen = i;
                break;
            }
    if (chosen != RMGUI_DOCK_NONE) {
        int edge_x, edge_y, dx, dy;
        g = &d->nodes[chosen];
        p.target = g->ids[g->active];
        p.placement = RMGUI_DOCK_TAB;
        p.rect = g->strip;
        edge_x = g->rect.w / 4;
        edge_y = g->rect.h / 4;
        dx = x - g->rect.x;
        dy = y - g->rect.y;
        if (!contains(g->strip, x, y) && !g->floating && dx < edge_x)
            p.placement = RMGUI_DOCK_LEFT;
        else if (!contains(g->strip, x, y) && !g->floating && dx >= g->rect.w - edge_x)
            p.placement = RMGUI_DOCK_RIGHT;
        else if (!contains(g->strip, x, y) && !g->floating && dy < edge_y)
            p.placement = RMGUI_DOCK_TOP;
        else if (!contains(g->strip, x, y) && !g->floating && dy >= g->rect.h - edge_y)
            p.placement = RMGUI_DOCK_BOTTOM;
        if (p.placement != RMGUI_DOCK_TAB) {
            size_t src;
            if (locate(d, d->drag.id, &src, NULL) != 0 ||
                (src == chosen && (d->drag.group || g->count == 1))) {
                d->drag.preview_valid = 0;
                return -1;
            }
        }
        if (p.placement != RMGUI_DOCK_TAB) {
            p.rect = g->rect;
            if (p.placement == RMGUI_DOCK_LEFT || p.placement == RMGUI_DOCK_RIGHT) {
                p.rect.w /= 2;
                if (p.placement == RMGUI_DOCK_RIGHT) p.rect.x += g->rect.w - p.rect.w;
            } else {
                p.rect.h /= 2;
                if (p.placement == RMGUI_DOCK_BOTTOM) p.rect.y += g->rect.h - p.rect.h;
            }
        } else if (contains(g->strip, x, y)) {
            size_t j;
            size_t src, at;
            p.index = g->count;
            for (j = 0; j < g->count; ++j) {
                int midpoint = g->strip.x + (int)((int64_t)g->strip.w * (2*j+1) /
                                                      (2*g->count));
                if (x < midpoint) { p.index = (size_t)j; break; }
            }
            if (!d->drag.group &&
                locate(d, d->drag.id, &src, &at) == 0 && src == chosen && p.index > at)
                --p.index;
        }
    } else if (d->root == RMGUI_DOCK_NONE && contains(d->viewport, x, y)) {
        p.target = 0;
        p.placement = RMGUI_DOCK_TAB;
        p.index = 0;
        p.rect = d->viewport;
    } else {
        size_t src;
        int w, h;
        int64_t size_w, size_h, px, py, max_x, max_y;
        if (locate(d, d->drag.id, &src, NULL) != 0 ||
            d->viewport.w <= 0 || d->viewport.h <= 0) {
            d->drag.preview_valid = 0;
            return -1;
        }
        g = &d->nodes[src];
        size_w = g->floating ? g->frame.w :
            ((int64_t)g->rect.w + d->minimum.w) / 2;
        size_h = g->floating ? g->frame.h :
            ((int64_t)g->rect.h + d->minimum.h +
             (g->count == 1 ? d->title_height : d->tab_height)) / 2;
        if (size_w < 1) size_w = 1;
        if (size_h < 1) size_h = 1;
        w = (int)(size_w > d->viewport.w ? d->viewport.w : size_w);
        h = (int)(size_h > d->viewport.h ? d->viewport.h : size_h);
        px = (int64_t)x - w/2;
        py = (int64_t)y - h/2;
        max_x = (int64_t)d->viewport.x + d->viewport.w - w;
        max_y = (int64_t)d->viewport.y + d->viewport.h - h;
        if (px < d->viewport.x) px = d->viewport.x;
        if (py < d->viewport.y) py = d->viewport.y;
        if (px > max_x) px = max_x;
        if (py > max_y) py = max_y;
        p.rect = (rmgui_rect_t){(int)px, (int)py, w, h};
    }
    if (d->drag.group) {
        size_t src, dest;
        size_t index = p.index;
        if (locate(d, d->drag.id, &src, NULL) != 0 ||
            group_destination(d, src, p.target, p.placement,
                              &index, p.rect, &dest) != 0) {
            d->drag.preview_valid = 0;
            return -1;
        }
    }
    d->drag.preview = p;
    d->drag.preview_valid = 1;
    *out = p;
    return 0;
}

int rmgui_dock_drag_commit(rmgui_dock_t *d)
{
    rmgui_dock_preview_t p;
    uint64_t id;
    int ok;
    if (!d || !d->drag.held) return -1;
    id = d->drag.id;
    p = d->drag.preview;
    ok = d->drag.preview_valid && d->drag.generation == d->generation;
    d->drag.held = d->drag.preview_valid = 0;
    if (!ok) return -1;
    return d->drag.group ?
        rmgui_dock_move_group(d, id, p.target, p.placement, p.index, p.rect) :
        rmgui_dock_move(d, id, p.target, p.placement, p.index, p.rect);
}

void rmgui_dock_drag_cancel(rmgui_dock_t *d)
{
    if (d) d->drag.held = d->drag.preview_valid = 0;
}

int rmgui_dock_resize_split(rmgui_dock_t *d, size_t slot, int coordinate)
{
    rmgui_dock_node_t *n;
    int horizontal, length, separator, available, desired, a, b;
    if (!d || slot >= d->node_capacity || !d->nodes[slot].used ||
        d->nodes[slot].kind == RMGUI_DOCK_GROUP) return -1;
    n = &d->nodes[slot];
    horizontal = n->kind == RMGUI_DOCK_SPLIT_H;
    length = horizontal ? n->rect.w : n->rect.h;
    separator = length < d->splitter_width ? length : d->splitter_width;
    available = length - separator;
    if (!available) return 0;
    if ((int64_t)coordinate - (horizontal ? n->rect.x : n->rect.y) <= 0)
        desired = 0;
    else if ((int64_t)coordinate - (horizontal ? n->rect.x : n->rect.y) >= available)
        desired = available;
    else desired = coordinate - (horizontal ? n->rect.x : n->rect.y);
    a = min_axis(d, n->first, horizontal);
    b = min_axis(d, n->second, horizontal);
    if ((int64_t)a + b <= available) {
        if (desired < a) desired = a;
        if (desired > available - b) desired = available - b;
    } else {
        desired = (int64_t)a + b ? (int)((int64_t)available * a / ((int64_t)a + b)) : desired;
    }
    if (n->ratio != (uint16_t)((int64_t)desired * 1000 / available)) {
        n->ratio = (uint16_t)((int64_t)desired * 1000 / available);
        ++d->generation;
    }
    return 0;
}

int rmgui_dock_split_ratio(rmgui_dock_t *d, size_t slot, uint16_t ratio)
{
    rmgui_dock_node_t *n;
    if (!d || slot >= d->node_capacity || ratio > 1000 ||
        !d->nodes[slot].used || d->nodes[slot].kind == RMGUI_DOCK_GROUP)
        return -1;
    n = &d->nodes[slot];
    if (n->ratio != ratio) {
        n->ratio = ratio;
        ++d->generation;
    }
    return 0;
}
