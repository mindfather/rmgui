#ifndef RMGUI_SHOWCASE_GPU_POOLS_H
#define RMGUI_SHOWCASE_GPU_POOLS_H
/* Showcase replay storage policy. A recorded frame needs, per slot class, one
 * slot of each distinct source's exact extent (pinned sources deduplicated by
 * identity, externally bound sources excluded), one surface slot per layer
 * substream or capture output, and roots covering the viewport and every
 * surface. Replay binds each source to a free least-area fitting slot, so a
 * pool holding at least that many equal-extent slots per class always fits the
 * frame. Pools grow to the per-extent union across frames up to
 * SHOWCASE_POOL_BUDGET_BYTES of textures; a viewport change sizes them anew.
 * Upload staging covers the largest single frame's tight source uploads plus a
 * full glyph atlas refill (twice the R8 area plus per-glyph row alignment).
 * Definitions are static inline; requirement scans use static scratch. */
#include <rmgui/gpu_replay.h>
#include <stddef.h>
#include <string.h>

enum {
    SHOWCASE_POOL_IMAGE, SHOWCASE_POOL_MASK, SHOWCASE_POOL_SURFACE, SHOWCASE_POOL_CLASSES,
    SHOWCASE_POOL_TIERS = 64, SHOWCASE_POOL_SOURCES = 512,
    SHOWCASE_REPLAY_INSTANCES = 131072, SHOWCASE_REPLAY_RESOURCES = 8192,
    SHOWCASE_REPLAY_BINDINGS = 64, SHOWCASE_REPLAY_GLYPHS = 8192, SHOWCASE_REPLAY_ATLAS = 2048,
    SHOWCASE_GLYPH_UPLOAD_BYTES = 2 * SHOWCASE_REPLAY_ATLAS * SHOWCASE_REPLAY_ATLAS +
        SHOWCASE_REPLAY_GLYPHS * 256,
    SHOWCASE_POOL_BUDGET_BYTES = 256 * 1024 * 1024
};
/* Exact-extent tiers per class, the destination-root extent, and the source
 * upload staging of the largest single frame. */
typedef struct {
    rmgui_replay_pool_t tiers[SHOWCASE_POOL_CLASSES][SHOWCASE_POOL_TIERS];
    size_t count[SHOWCASE_POOL_CLASSES];
    int root_width, root_height;
    size_t staging;
} showcase_pools_t;
/* Bytes of one tight staged upload, as replay aligns rows and offsets. */
static inline size_t showcase_pool_upload(int width, int height, int channels)
{
    return (((size_t)width * (size_t)channels + 255) & ~(size_t)255) * (size_t)height + 256;
}
/* Pinned identities already counted by one requirement scan. */
typedef struct {
    const void *seen[SHOWCASE_POOL_SOURCES];
    size_t seen_count;
} showcase_pool_scan_t;

static inline rmgui_replay_pool_t *showcase_pool_tier(showcase_pools_t *p, int c, int width, int height)
{
    for (size_t i = 0; i < p->count[c]; ++i)
        if (p->tiers[c][i].width == width && p->tiers[c][i].height == height) return &p->tiers[c][i];
    if (p->count[c] == SHOWCASE_POOL_TIERS) return NULL;
    rmgui_replay_pool_t *t = &p->tiers[c][p->count[c]++];
    *t = (rmgui_replay_pool_t){width, height, 0};
    return t;
}
/* 1 if identity was not yet seen (and records it), 0 if seen, -1 when full. */
static inline int showcase_pool_first(showcase_pool_scan_t *scan, const void *identity)
{
    for (size_t i = 0; i < scan->seen_count; ++i) if (scan->seen[i] == identity) return 0;
    if (scan->seen_count == SHOWCASE_POOL_SOURCES) return -1;
    scan->seen[scan->seen_count++] = identity;
    return 1;
}
static inline int showcase_pools_walk(showcase_pools_t *p, showcase_pool_scan_t *scan,
    const rmgui_draw_stream_t *s, const rmgui_replay_external_t *external,
    size_t external_count, unsigned depth)
{
    if (!s || depth == 32) return 0;
    for (size_t i = 0; i < s->resource_count; ++i) {
        const rmgui_draw_resource_t *r = &s->resources[i];
        int c = SHOWCASE_POOL_SURFACE;
        if (r->kind == RMGUI_RESOURCE_GLYPH ||
            (r->kind != RMGUI_RESOURCE_SUBSTREAM && !r->bytes)) continue;
        if (r->kind == RMGUI_RESOURCE_PINNED_RGBA || r->kind == RMGUI_RESOURCE_PINNED_MASK) {
            size_t e = 0;
            while (e < external_count && external[e].source != r->borrowed) ++e;
            if (e < external_count) continue;
            int first = showcase_pool_first(scan, r->borrowed);
            if (first < 0) return 0;
            if (!first) continue;
            c = r->kind == RMGUI_RESOURCE_PINNED_MASK ? SHOWCASE_POOL_MASK : SHOWCASE_POOL_IMAGE;
        } else if (r->kind == RMGUI_RESOURCE_SNAPSHOT_RGBA) c = SHOWCASE_POOL_IMAGE;
        rmgui_replay_pool_t *t = showcase_pool_tier(p, c, r->width, r->height);
        if (!t) return 0;
        ++t->count;
        if (c != SHOWCASE_POOL_SURFACE) {
            p->staging += showcase_pool_upload(r->width, r->height, c == SHOWCASE_POOL_MASK ? 1 : 4);
            continue;
        }
        if (r->width > p->root_width) p->root_width = r->width;
        if (r->height > p->root_height) p->root_height = r->height;
        if (r->kind == RMGUI_RESOURCE_SUBSTREAM &&
            !showcase_pools_walk(p, scan, r->borrowed, external, external_count, depth + 1)) return 0;
    }
    return 1;
}
/* Requirement of one sealed stream at a width x height viewport; 0 when the
 * stream exceeds the fixed tier/identity capacity. */
static inline int showcase_pools_require(showcase_pools_t *p, const rmgui_draw_stream_t *s,
    const rmgui_replay_external_t *external, size_t external_count, int width, int height)
{
    static showcase_pool_scan_t scan;
    memset(p, 0, sizeof *p);
    scan.seen_count = 0;
    p->root_width = width; p->root_height = height;
    return showcase_pools_walk(p, &scan, s, external, external_count, 0);
}
/* 1 when have holds every need tier with at least its count, both roots and
 * the frame's staging. */
static inline int showcase_pools_cover(const showcase_pools_t *have, const showcase_pools_t *need)
{
    if (have->root_width < need->root_width || have->root_height < need->root_height ||
        have->staging < need->staging) return 0;
    for (int c = 0; c < SHOWCASE_POOL_CLASSES; ++c)
        for (size_t i = 0; i < need->count[c]; ++i) {
            const rmgui_replay_pool_t *n = &need->tiers[c][i];
            size_t k = 0;
            while (k < have->count[c] && (have->tiers[c][k].width != n->width ||
                have->tiers[c][k].height != n->height)) ++k;
            if (k == have->count[c] || have->tiers[c][k].count < n->count) return 0;
        }
    return 1;
}
/* Grow into the per-extent maximum of both; 0 (into partly grown) when full. */
static inline int showcase_pools_union(showcase_pools_t *into, const showcase_pools_t *add)
{
    if (add->root_width > into->root_width) into->root_width = add->root_width;
    if (add->root_height > into->root_height) into->root_height = add->root_height;
    if (add->staging > into->staging) into->staging = add->staging;
    for (int c = 0; c < SHOWCASE_POOL_CLASSES; ++c)
        for (size_t i = 0; i < add->count[c]; ++i) {
            const rmgui_replay_pool_t *a = &add->tiers[c][i];
            rmgui_replay_pool_t *t = showcase_pool_tier(into, c, a->width, a->height);
            if (!t) return 0;
            if (t->count < a->count) t->count = a->count;
        }
    return 1;
}
/* Texture bytes of all slots and both roots. */
static inline size_t showcase_pools_bytes(const showcase_pools_t *p)
{
    size_t bytes = (size_t)8 * (size_t)p->root_width * (size_t)p->root_height;
    for (int c = 0; c < SHOWCASE_POOL_CLASSES; ++c)
        for (size_t i = 0; i < p->count[c]; ++i) {
            const rmgui_replay_pool_t *t = &p->tiers[c][i];
            bytes += t->count * (size_t)t->width * (size_t)t->height * (c == SHOWCASE_POOL_MASK ? 1u : 4u);
        }
    return bytes;
}
/* Staging for the largest frame's source uploads plus a full glyph refill. */
static inline size_t showcase_pools_upload_bytes(const showcase_pools_t *p)
{
    return SHOWCASE_GLYPH_UPLOAD_BYTES + p->staging;
}
/* Point d's pools and roots at p, which must outlive create. An empty class
 * passes one zero-count tier so replay creates no default slots. */
static inline void showcase_pools_describe(const showcase_pools_t *p, rmgui_replay_desc_t *d)
{
    static const rmgui_replay_pool_t none = {1, 1, 0};
    const rmgui_replay_pool_t *tiers[SHOWCASE_POOL_CLASSES];
    size_t counts[SHOWCASE_POOL_CLASSES];
    for (int c = 0; c < SHOWCASE_POOL_CLASSES; ++c) {
        tiers[c] = p->count[c] ? p->tiers[c] : &none;
        counts[c] = p->count[c] ? p->count[c] : 1;
    }
    d->image_pools = tiers[SHOWCASE_POOL_IMAGE]; d->image_pool_count = counts[SHOWCASE_POOL_IMAGE];
    d->mask_pools = tiers[SHOWCASE_POOL_MASK]; d->mask_pool_count = counts[SHOWCASE_POOL_MASK];
    d->surface_pools = tiers[SHOWCASE_POOL_SURFACE];
    d->surface_pool_count = counts[SHOWCASE_POOL_SURFACE];
    d->root_width = p->root_width; d->root_height = p->root_height;
}
/* The presenter's replay descriptor; p must outlive create. */
static inline rmgui_replay_desc_t showcase_pools_desc(const showcase_pools_t *p)
{
    rmgui_replay_desc_t d = {.instances = SHOWCASE_REPLAY_INSTANCES,
        .resources = SHOWCASE_REPLAY_RESOURCES, .image_resources = SHOWCASE_REPLAY_BINDINGS,
        .upload_bytes = showcase_pools_upload_bytes(p), .atlas_width = SHOWCASE_REPLAY_ATLAS,
        .atlas_height = SHOWCASE_REPLAY_ATLAS, .glyphs = SHOWCASE_REPLAY_GLYPHS};
    showcase_pools_describe(p, &d);
    return d;
}
/* Desired minima for an existing replay; p must outlive grow. Empty classes
 * need no tiers because grow never installs create-time defaults. */
static inline rmgui_replay_grow_desc_t showcase_pools_grow_desc(const showcase_pools_t *p)
{
    return (rmgui_replay_grow_desc_t){
        .image_pools = p->tiers[SHOWCASE_POOL_IMAGE],
        .image_pool_count = p->count[SHOWCASE_POOL_IMAGE],
        .mask_pools = p->tiers[SHOWCASE_POOL_MASK],
        .mask_pool_count = p->count[SHOWCASE_POOL_MASK],
        .surface_pools = p->tiers[SHOWCASE_POOL_SURFACE],
        .surface_pool_count = p->count[SHOWCASE_POOL_SURFACE],
        .upload_bytes = showcase_pools_upload_bytes(p),
        .root_width = p->root_width, .root_height = p->root_height};
}
/* Set *next to the pools for a frame needing need and return 1 when replay
 * storage must change: need alone after a viewport change or when the union
 * with have exceeds the steady texture budget, else that union. A same-size
 * superset grows in place; replacement may discard pools to honor the budget.
 * Transactional growth temporarily holds both old and replacement storage. */
static inline int showcase_pools_next(showcase_pools_t *next, const showcase_pools_t *have,
    const showcase_pools_t *need, int resized)
{
    if (!resized && showcase_pools_cover(have, need)) return 0;
    *next = *need;
    if (resized || !showcase_pools_union(next, have) ||
        showcase_pools_bytes(next) > SHOWCASE_POOL_BUDGET_BYTES) *next = *need;
    return 1;
}
#endif
