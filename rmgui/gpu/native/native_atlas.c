#include "native_resources.h"

#include <stdlib.h>
#include <string.h>

/* The glyph atlas is a vertical stack of shelves. A shelf holds padded glyph
 * rectangles left to right, each with its top on the shelf top; a shelf
 * disappears with its last glyph, returning its rows to the free vertical
 * gaps. Placement prefers the tightest shelf within a quarter of the glyph
 * height, then a new shelf (height rounded up to 4 rows) in the first
 * vertical gap, then growing a shelf into free rows below it, then any taller
 * shelf. Lookup is an open-addressed table keyed like the glyph metadata;
 * eviction takes the least recently used unpinned glyph.
 *
 * The index mirrors the working glyph metadata. Pinning, placement and
 * eviction mark it changed; commit accepts it, while restore after a changed
 * transaction rebuilds it from the restored resident metadata on next use.
 * Costs: lookup O(1) expected, eviction O(shelf members), placement
 * O(shelves + shelf members), both bounded by the atlas extent rather than
 * the glyph count; rebuild O(glyphs log glyphs). */

#define NONE UINT32_MAX

typedef struct { int x, y, width, height; } atlas_rect_t;
/* gap is the widest free horizontal run of the shelf. */
typedef struct { int y, height, gap; uint32_t first; } atlas_shelf_t;
/* rect is the padded placement; height 0 when the slot is in no shelf. */
typedef struct {
    atlas_rect_t rect;
    uint32_t older, newer, previous, next;
} atlas_slot_t;
typedef struct { uint64_t age; uint32_t slot; } atlas_order_t;

struct rmgui__gpu_atlas {
    atlas_slot_t *slots;
    uint32_t *table, *free_slots;
    atlas_order_t *order;
    atlas_shelf_t *shelves;
    size_t glyphs, table_mask, free_count, shelf_count, shelf_capacity;
    uint32_t oldest, newest;
    size_t touched;
    int width, height, valid;
};

struct rmgui__gpu_atlas *rmgui__gpu_atlas_create(const rmgui_native_storage_desc_t *d)
{
    struct rmgui__gpu_atlas *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    size_t table = 2;
    while (table < 2 * d->glyphs) table *= 2;
    a->glyphs = d->glyphs;
    a->table_mask = table - 1;
    a->width = d->atlas_width;
    a->height = d->atlas_height;
    a->shelf_capacity = (size_t)d->atlas_height / 3 + 1;
    a->slots = calloc(d->glyphs, sizeof *a->slots);
    a->table = malloc(table * sizeof *a->table);
    a->free_slots = malloc(d->glyphs * sizeof *a->free_slots);
    a->order = malloc(d->glyphs * sizeof *a->order);
    a->shelves = malloc(a->shelf_capacity * sizeof *a->shelves);
    if (!a->slots || !a->table || !a->free_slots || !a->order || !a->shelves) {
        free(a->slots); free(a->table); free(a->free_slots); free(a->order);
        free(a->shelves); free(a);
        return NULL;
    }
    return a;
}

void rmgui__gpu_atlas_destroy(rmgui__gpu_store_t *g)
{
    struct rmgui__gpu_atlas *a = g->atlas_index;
    if (!a) return;
    free(a->slots); free(a->table); free(a->free_slots); free(a->order);
    free(a->shelves); free(a);
    g->atlas_index = NULL;
}

/* ---- lookup: linear probing, backward-shift delete ---- */

static size_t key_home(const struct rmgui__gpu_atlas *a, uint64_t identity, int glyph,
    int size, int width, int height, uint64_t hash)
{
    uint64_t k = hash ^ identity * UINT64_C(0x9E3779B97F4A7C15) ^
        ((uint64_t)(uint32_t)glyph << 32 | (uint32_t)size) * UINT64_C(0xC2B2AE3D27D4EB4F) ^
        ((uint64_t)(uint32_t)width << 32 | (uint32_t)height) * UINT64_C(0x165667B19E3779F9);
    k ^= k >> 29;
    k *= UINT64_C(0xBF58476D1CE4E5B9);
    k ^= k >> 32;
    return (size_t)k & a->table_mask;
}

static size_t entry_home(const struct rmgui__gpu_atlas *a, const rmgui__gpu_glyph_t *e)
{
    return key_home(a, e->identity, e->glyph, e->size, e->width, e->height, e->hash);
}

static int matches(const rmgui__gpu_glyph_t *e, const rmgui_draw_resource_t *r, uint64_t hash)
{
    return e->occupied && e->identity == r->identity && e->glyph == r->glyph &&
        e->size == r->pixel_size && e->width == r->width && e->height == r->height &&
        e->hash == hash;
}

/* The table holds at most glyphs < table_mask+1 entries, so every probe
 * sequence meets an empty entry. */
static uint32_t lookup(const rmgui__gpu_store_t *g, const struct rmgui__gpu_atlas *a,
    const rmgui_draw_resource_t *r, uint64_t hash)
{
    size_t at = key_home(a, r->identity, r->glyph, r->pixel_size, r->width, r->height, hash);
    for (size_t probe = 0; probe <= a->table_mask; ++probe, at = (at + 1) & a->table_mask) {
        uint32_t slot = a->table[at];
        if (slot == NONE) break;
        if (matches(&g->glyphs[slot], r, hash)) return slot;
    }
    return NONE;
}

static void table_insert(const rmgui__gpu_store_t *g, struct rmgui__gpu_atlas *a, uint32_t slot)
{
    size_t at = entry_home(a, &g->glyphs[slot]);
    for (size_t probe = 0; probe <= a->table_mask && a->table[at] != NONE; ++probe)
        at = (at + 1) & a->table_mask;
    a->table[at] = slot;
}

static void table_remove(const rmgui__gpu_store_t *g, struct rmgui__gpu_atlas *a, uint32_t slot)
{
    size_t hole = entry_home(a, &g->glyphs[slot]), probe = 0;
    for (; probe <= a->table_mask && a->table[hole] != slot; ++probe)
        hole = (hole + 1) & a->table_mask;
    if (a->table[hole] != slot) return;
    size_t scan = (hole + 1) & a->table_mask;
    for (probe = 0; probe < a->table_mask && a->table[scan] != NONE; ++probe) {
        size_t home = entry_home(a, &g->glyphs[a->table[scan]]);
        if (((scan - home) & a->table_mask) >= ((scan - hole) & a->table_mask)) {
            a->table[hole] = a->table[scan];
            hole = scan;
        }
        scan = (scan + 1) & a->table_mask;
    }
    a->table[hole] = NONE;
}

/* ---- recency: oldest .. newest; pinned glyphs are always the newest ---- */

static void recency_unlink(struct rmgui__gpu_atlas *a, uint32_t slot)
{
    atlas_slot_t *s = &a->slots[slot];
    if (s->older != NONE) a->slots[s->older].newer = s->newer; else a->oldest = s->newer;
    if (s->newer != NONE) a->slots[s->newer].older = s->older; else a->newest = s->older;
    s->older = s->newer = NONE;
}

static void recency_append(struct rmgui__gpu_atlas *a, uint32_t slot)
{
    atlas_slot_t *s = &a->slots[slot];
    s->older = a->newest;
    s->newer = NONE;
    if (a->newest != NONE) a->slots[a->newest].newer = slot; else a->oldest = slot;
    a->newest = slot;
}

/* ---- shelves ---- */

static size_t shelf_at(const struct rmgui__gpu_atlas *a, int y)
{
    size_t lo = 0, hi = a->shelf_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (a->shelves[mid].y < y) lo = mid + 1; else hi = mid;
    }
    return lo;
}

static void shelf_refresh(struct rmgui__gpu_atlas *a, atlas_shelf_t *shelf)
{
    int right = 0, gap = 0;
    for (uint32_t i = shelf->first; i != NONE; i = a->slots[i].next) {
        const atlas_rect_t *r = &a->slots[i].rect;
        if (r->x - right > gap) gap = r->x - right;
        right = r->x + r->width;
    }
    shelf->gap = a->width - right > gap ? a->width - right : gap;
}

static int shelf_open(struct rmgui__gpu_atlas *a, size_t index, int y, int height)
{
    if (a->shelf_count == a->shelf_capacity) return 0;
    memmove(&a->shelves[index + 1], &a->shelves[index],
        (a->shelf_count - index) * sizeof *a->shelves);
    a->shelves[index] = (atlas_shelf_t){y, height, a->width, NONE};
    ++a->shelf_count;
    return 1;
}

/* Link slot (rect.x set) into shelf order by x. */
static void shelf_link(struct rmgui__gpu_atlas *a, atlas_shelf_t *shelf, uint32_t slot)
{
    atlas_slot_t *s = &a->slots[slot];
    uint32_t before = NONE, after = shelf->first;
    while (after != NONE && a->slots[after].rect.x < s->rect.x) {
        before = after;
        after = a->slots[after].next;
    }
    s->previous = before;
    s->next = after;
    if (before != NONE) a->slots[before].next = slot; else shelf->first = slot;
    if (after != NONE) a->slots[after].previous = slot;
}

static void shelf_release(struct rmgui__gpu_atlas *a, uint32_t slot)
{
    atlas_slot_t *s = &a->slots[slot];
    if (!s->rect.height) return;
    size_t index = shelf_at(a, s->rect.y);
    s->rect.height = 0;
    if (index == a->shelf_count || a->shelves[index].y != s->rect.y) return;
    atlas_shelf_t *shelf = &a->shelves[index];
    if (s->previous != NONE) a->slots[s->previous].next = s->next; else shelf->first = s->next;
    if (s->next != NONE) a->slots[s->next].previous = s->previous;
    if (shelf->first != NONE) {
        shelf_refresh(a, shelf);
        return;
    }
    memmove(shelf, shelf + 1, (a->shelf_count - index - 1) * sizeof *a->shelves);
    --a->shelf_count;
}

/* Place slot at the first free run of shelf index wide enough for width. */
static void shelf_place(struct rmgui__gpu_atlas *a, size_t index, uint32_t slot,
    int width, int height)
{
    atlas_shelf_t *shelf = &a->shelves[index];
    int right = 0;
    for (uint32_t i = shelf->first; i != NONE; i = a->slots[i].next) {
        if (a->slots[i].rect.x - right >= width) break;
        right = a->slots[i].rect.x + a->slots[i].rect.width;
    }
    a->slots[slot].rect = (atlas_rect_t){right, shelf->y, width, height};
    shelf_link(a, shelf, slot);
    shelf_refresh(a, shelf);
}

static int allocate(struct rmgui__gpu_atlas *a, uint32_t slot, int width, int height)
{
    size_t best = NONE;
    int best_waste = 0;
    for (size_t i = 0; i < a->shelf_count; ++i) {
        const atlas_shelf_t *s = &a->shelves[i];
        if (s->height >= height && s->gap >= width &&
            (best == NONE || s->height - height < best_waste)) {
            best = i;
            best_waste = s->height - height;
        }
    }
    if (best != NONE && best_waste <= height / 4 + 3) {
        shelf_place(a, best, slot, width, height);
        return 1;
    }
    int rounded = height <= a->height - 3 ? (height + 3) & ~3 : height, top = 0;
    for (size_t i = 0; i <= a->shelf_count; ++i) {

        int room = (i < a->shelf_count ? a->shelves[i].y : a->height) - top;
        if (room >= height && shelf_open(a, i, top, rounded < room ? rounded : room)) {
            shelf_place(a, i, slot, width, height);
            return 1;
        }
        if (i < a->shelf_count) top = a->shelves[i].y + a->shelves[i].height;
    }
    for (size_t i = 0; i < a->shelf_count; ++i) {
        atlas_shelf_t *s = &a->shelves[i];
        int bottom = i + 1 < a->shelf_count ? a->shelves[i + 1].y : a->height;
        if (s->height < height && s->gap >= width && bottom - s->y >= height) {
            s->height = height;
            shelf_place(a, i, slot, width, height);
            return 1;
        }
    }
    if (best == NONE) return 0;
    shelf_place(a, best, slot, width, height);
    return 1;
}

/* ---- index lifecycle ---- */

static int older_first(const atlas_order_t *a, const atlas_order_t *b)
{
    return a->age<b->age || (a->age==b->age && a->slot<b->slot);
}

static void order_sift(atlas_order_t *order, size_t root, size_t count)
{
    while (root<count/2) {
        size_t child=2*root+1;
        if (child+1<count && older_first(&order[child],&order[child+1])) ++child;
        if (!older_first(&order[root],&order[child])) break;
        atlas_order_t swap=order[root];
        order[root]=order[child];
        order[child]=swap;
        root=child;
    }
}

/* In-place heapsort keeps atlas rebuilds independent of libc sort allocation. */
static void order_sort(atlas_order_t *order, size_t count)
{
    for (size_t root=count/2;root>0;--root) order_sift(order,root-1,count);
    for (size_t end=count;end>1;--end) {
        atlas_order_t swap=order[0];
        order[0]=order[end-1];
        order[end-1]=swap;
        order_sift(order,0,end-1);
    }
}

/* Adopt an existing placement; shelves are keyed by their top row. */
static void shelf_adopt(struct rmgui__gpu_atlas *a, uint32_t slot, atlas_rect_t rect)
{
    size_t index = shelf_at(a, rect.y);
    if ((index == a->shelf_count || a->shelves[index].y != rect.y) &&
        !shelf_open(a, index, rect.y, rect.height)) {
        a->slots[slot].rect.height = 0;
        return;
    }
    atlas_shelf_t *shelf = &a->shelves[index];
    if (shelf->height < rect.height) shelf->height = rect.height;
    a->slots[slot].rect = rect;
    shelf_link(a, shelf, slot);
}

static void rebuild(const rmgui__gpu_store_t *g, struct rmgui__gpu_atlas *a)
{
    memset(a->table, 0xff, (a->table_mask + 1) * sizeof *a->table);
    a->free_count = a->shelf_count = 0;
    a->oldest = a->newest = NONE;
    size_t count = 0;
    for (size_t i = a->glyphs; i-- > 0;) {
        a->slots[i] = (atlas_slot_t){{0, 0, 0, 0}, NONE, NONE, NONE, NONE};
        if (g->glyphs[i].occupied)
            a->order[count++] = (atlas_order_t){g->glyphs[i].age, (uint32_t)i};
        else
            a->free_slots[a->free_count++] = (uint32_t)i;
    }
    order_sort(a->order,count);
    for (size_t i = 0; i < count; ++i) {
        uint32_t slot = a->order[i].slot;
        const rmgui__gpu_glyph_t *e = &g->glyphs[slot];
        recency_append(a, slot);
        table_insert(g, a, slot);
        shelf_adopt(a, slot, (atlas_rect_t){e->x - 1, e->y - 1, e->width + 2, e->height + 2});
    }
    for (size_t i = 0; i < a->shelf_count; ++i) shelf_refresh(a, &a->shelves[i]);
    a->valid = 1;
}

static struct rmgui__gpu_atlas *index_of(const rmgui__gpu_store_t *g)
{
    struct rmgui__gpu_atlas *a = g->atlas_index;
    if (!a->valid) rebuild(g, a);
    return a;
}

/* Rebuild scratch is idle while the index is valid. Use its slot column
 * as the transaction journal. A pin lasts until commit/restore, even if an
 * evicted slot is put on the free list and reassigned in this transaction. */
static void journal(rmgui__gpu_glyph_t *e, struct rmgui__gpu_atlas *a, uint32_t slot)
{
    if (e->pinned) return;
    a->order[a->touched++].slot = slot;
    e->pinned = 1;
}

void rmgui__gpu_atlas_restore(rmgui__gpu_store_t *g)
{
    struct rmgui__gpu_atlas *a = g->atlas_index;
    if (!a || !a->touched) return;
    while (a->touched) {
        uint32_t slot = a->order[--a->touched].slot;
        g->glyphs[slot] = g->resident_glyphs[slot];
    }
    a->valid = 0;
}

void rmgui__gpu_atlas_commit(rmgui__gpu_store_t *g)
{
    struct rmgui__gpu_atlas *a = g->atlas_index;
    while (a->touched) {
        uint32_t slot = a->order[--a->touched].slot;
        rmgui__gpu_glyph_t *e = &g->glyphs[slot];
        e->pinned = 0;
        if (e->occupied == 1) {
            /* A hit advances only the recency generation. */
            g->resident_glyphs[slot].age = e->age;
        } else {
            if (e->occupied == 2) e->occupied = 1;
            g->resident_glyphs[slot] = *e;
        }
    }
}

static void touch(rmgui__gpu_store_t *g, struct rmgui__gpu_atlas *a, uint32_t slot)
{
    rmgui__gpu_glyph_t *e = &g->glyphs[slot];
    if (e->pinned) return;
    journal(e, a, slot);
    recency_unlink(a, slot);
    recency_append(a, slot);
    e->age = g->atlas_age + 1;
}

static void evict(rmgui__gpu_store_t *g, struct rmgui__gpu_atlas *a, uint32_t slot)
{
    table_remove(g, a, slot);
    recency_unlink(a, slot);
    shelf_release(a, slot);
    journal(&g->glyphs[slot], a, slot);
    g->glyphs[slot].occupied = 0;
    a->free_slots[a->free_count++] = slot;
}

static uint64_t coverage_hash(rmgui__gpu_store_t *g,
    const rmgui_draw_stream_t *s, const rmgui_draw_resource_t *r)
{
    return rmgui__gpu_hash(g,s->payload + r->offset,r->bytes);
}

void rmgui__gpu_store_pin(rmgui__gpu_store_t *g, const rmgui_draw_stream_t *s,
    rmgui__gpu_slot_id *map)
{
    for (size_t i = 0; i < s->resource_count; ++i) {
        const rmgui_draw_resource_t *r = &s->resources[i];
        if (r->kind != RMGUI_RESOURCE_GLYPH || !r->bytes) continue;
        struct rmgui__gpu_atlas *a = index_of(g);
        uint32_t slot = lookup(g, a, r, coverage_hash(g, s, r));
        if (slot == NONE) continue;
        touch(g, a, slot);
        map[i] = 0x80000000u | slot;
    }
}

/* Plans validated, tightly packed glyph coverage in working metadata and staging.
 * Returns atlas/size/storage failure without touching resident state or the GPU. */
rmgui_native_result_t rmgui__gpu_store_glyph(rmgui__gpu_store_t *g,
    const rmgui_draw_stream_t *s, const rmgui_draw_resource_t *r, unsigned *out)
{
    if (!g || !s || !r || !out || r->kind!=RMGUI_RESOURCE_GLYPH)
        return RMGUI_NATIVE_ARGS;
    if (!r->bytes) {
        *out=RMGUI_GPU_SLOT_INVALID;
        return RMGUI_NATIVE_OK;
    }
    if ((int64_t)r->width + 2 > g->desc.atlas_width ||
        (int64_t)r->height + 2 > g->desc.atlas_height)
        return rmgui__gpu_store_capacity(g,RMGUI_NATIVE_CAPACITY_ATLAS,RMGUI_NATIVE_GLYPH_TOO_LARGE);
    struct rmgui__gpu_atlas *a = index_of(g);
    uint64_t hash = coverage_hash(g, s, r);
    uint32_t slot = lookup(g, a, r, hash);
    if (slot != NONE) {
        touch(g, a, slot);
        ++g->glyph_hits;
        *out = 0x80000000u | slot;
        return RMGUI_NATIVE_OK;
    }
    if (!a->free_count) {
        if (a->oldest == NONE || g->glyphs[a->oldest].pinned)
            return rmgui__gpu_store_capacity(g,RMGUI_NATIVE_CAPACITY_ATLAS,RMGUI_NATIVE_STORAGE_EXHAUSTED);
        evict(g, a, a->oldest);
    }
    slot = a->free_slots[--a->free_count];
    int width = r->width + 2, height = r->height + 2;
    while (!allocate(a, slot, width, height)) {
        if (a->oldest == NONE || g->glyphs[a->oldest].pinned) {
            a->free_slots[a->free_count++] = slot;
            return rmgui__gpu_store_capacity(g,RMGUI_NATIVE_CAPACITY_ATLAS,RMGUI_NATIVE_ATLAS_FULL);
        }
        evict(g, a, a->oldest);
    }
    const atlas_rect_t place = a->slots[slot].rect;
    rmgui_native_result_t status = rmgui__gpu_store_stage(g, 1, place.x, place.y, width, height, 1, NULL);
    if (status != RMGUI_NATIVE_OK) {
        shelf_release(a, slot);
        a->free_slots[a->free_count++] = slot;
        return status;
    }
    const rmgui__gpu_upload_t *upload = &g->uploads[g->upload_count - 1];
    for (int row = 0; row < r->height; ++row)
        memcpy(g->upload + upload->offset + (size_t)(row + 1) * upload->pitch + 1,
            s->payload + r->offset + (size_t)row * (size_t)r->width, (size_t)r->width);
    journal(&g->glyphs[slot], a, slot);
    g->glyphs[slot] = (rmgui__gpu_glyph_t){
        .identity = r->identity, .hash = hash, .age = g->atlas_age + 1,
        .glyph = r->glyph, .size = r->pixel_size,
        .width = r->width, .height = r->height,
        .occupied = 2, .pinned = 1, .x = place.x + 1, .y = place.y + 1
    };
    table_insert(g, a, slot);
    recency_append(a, slot);
    g->glyph_upload_bytes += r->bytes;
    ++g->glyph_misses;
    *out = 0x80000000u | slot;
    return RMGUI_NATIVE_OK;
}