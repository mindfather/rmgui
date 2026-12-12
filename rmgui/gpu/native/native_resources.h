#ifndef RMGUI_NATIVE_RESOURCES_H
#define RMGUI_NATIVE_RESOURCES_H
#include "native_gpu.h"
#include <string.h>

/* Renderer-neutral, object-owned residency. No global mutable state, renderer
 * callbacks or ownership of source bytes. One instance per renderer object.
 * All allocations/sg handle creation occur in create, outside passes.
 * begin/bind/glyph only plan bounded staging; upload publishes image residency.
 * cancel rolls back working glyph placements and already-written glyph pixels;
 * commit accepts them. An uploaded image remains resident even after cancel.
 * Slot IDs are frame-local bindings, invalidated by begin/cancel; never retain
 * them in scenes. Views are borrowed until that frame ends. */
typedef struct rmgui__gpu_store rmgui__gpu_store_t;
typedef uint32_t rmgui__gpu_slot_id;
enum { RMGUI_GPU_SLOT_WHITE = 0, RMGUI_GPU_SLOT_GLYPH = 1 };
#define RMGUI_GPU_SLOT_INVALID UINT32_MAX
/* Validated sampled binding. extent is logical source size; allocated_extent
 * is the backing texture size. attachment is zero for non-renderable sources.
 * Native encoders select sampler/blend explicitly from representation. */
typedef struct {
    sg_image image;
    sg_view view, attachment;
    int width, height, allocated_width, allocated_height, v_up;
    rmgui_native_alpha_t representation;
} rmgui__gpu_store_view_t;
/* Pure shared validation/size computation for create-time resource pools. */
typedef struct {
    size_t images, slots[3], texels[3], image_staging_bytes;
    int root_width, root_height;
} rmgui__gpu_store_layout_t;
rmgui_native_result_t rmgui__gpu_store_layout(
    const rmgui_native_storage_desc_t *desc, size_t max_image_size_2d,
    rmgui__gpu_store_layout_t *out);
/* Create consumes tier lists only during this call; failure leaves *out unchanged. */
rmgui_native_result_t rmgui__gpu_store_create(rmgui__gpu_store_t **out,
    const rmgui_native_storage_desc_t *desc);
void rmgui__gpu_store_release(rmgui__gpu_store_t *store);
void rmgui__gpu_store_begin(rmgui__gpu_store_t *store);
void rmgui__gpu_store_cancel(rmgui__gpu_store_t *store);
void rmgui__gpu_store_commit(rmgui__gpu_store_t *store);
/* Bind one validated source or surface, deduplicating equal immutable sources.
 * GLYPH uses glyph() instead; SUBSTREAM reserves a surface for the scheduler.
 * pool_index optionally receives the surface's create-time index. Surface
 * assignment walks caller tiers, not slots; releases return to that tier's
 * free stack. External binding never transfers ownership or writes bytes. */
rmgui_native_result_t rmgui__gpu_store_bind(rmgui__gpu_store_t *store,
    const rmgui_draw_stream_t *stream, const rmgui_draw_resource_t *resource,
    rmgui__gpu_slot_id *slot, size_t *pool_index);
rmgui_native_result_t rmgui__gpu_store_external(rmgui__gpu_store_t *store,
    const rmgui_native_external_t *external, rmgui__gpu_slot_id *slot);
void rmgui__gpu_store_unclaim(rmgui__gpu_store_t *store, rmgui__gpu_slot_id slot);
/* Exact integer cache keys: child guard fingerprints or shadow geometry. */
typedef struct { uint64_t word[8]; } rmgui__gpu_surface_key_t;
int rmgui__gpu_store_cached(rmgui__gpu_store_t *, const rmgui__gpu_surface_key_t *,
    rmgui__gpu_slot_id *);
void rmgui__gpu_store_retain(rmgui__gpu_store_t *, rmgui__gpu_slot_id,
    const rmgui__gpu_surface_key_t *);
void rmgui__gpu_store_publish(rmgui__gpu_store_t *);
/* Pin each validated scope before any placement. Record hits in its frame
 * map; a miss may still be satisfied by an earlier same-frame placement.
 * Glyph tokens are not bindings; glyph_rect returns their atlas texels.
 * Sample all placements through slot GLYPH. No allocation or GPU work occurs. */
void rmgui__gpu_store_pin(rmgui__gpu_store_t *store,
    const rmgui_draw_stream_t *stream, rmgui__gpu_slot_id *map);
rmgui_native_result_t rmgui__gpu_store_glyph(rmgui__gpu_store_t *store,
    const rmgui_draw_stream_t *stream, const rmgui_draw_resource_t *resource,
    unsigned *placement);
int rmgui__gpu_store_glyph_rect(const rmgui__gpu_store_t *store,
    unsigned placement, rmgui_rect_t *rect);
int rmgui__gpu_store_view(const rmgui__gpu_store_t *store,
    rmgui__gpu_slot_id slot, rmgui__gpu_store_view_t *view);
/* Upload staging once outside passes, after whole-frame preflight, before commit. */
rmgui_native_result_t rmgui__gpu_store_upload(rmgui__gpu_store_t *store);
/* Snapshot of the current transaction, retained after commit until begin/cancel.
 * Glyph bytes count unpadded coverage; image/upload bytes include row padding.
 * bindings excludes WHITE/GLYPH. gpu_bytes counts owned texture and staging
 * payload bytes, not driver overhead or external bindings. capacity identifies
 * the most recent bounded planning failure. */
typedef struct {
    size_t bindings, upload_bytes, glyph_upload_bytes, image_upload_bytes;
    size_t resident_hits, resident_misses, glyph_hits, glyph_misses;
    size_t hashed_bytes, compared_bytes;
    size_t image_slots, mask_slots, surface_slots, used_slots, gpu_bytes;
    size_t atlas_bytes, image_bytes, mask_bytes, surface_bytes, staging_bytes;
    rmgui_native_capacity_t capacity;
} rmgui__gpu_store_stats_t;
rmgui__gpu_store_stats_t rmgui__gpu_store_stats(const rmgui__gpu_store_t *store);

/* Private storage records shared with the exact scheduler/backend. */
/* Prepared texture; R8 coverage and RGBA8 pictures use a single texture view. */
typedef struct {
    sg_image image;
    sg_view view, attachment;
    int width, height, channels, v_up;
    int allocated_width, allocated_height, allocated_channels;
} rmgui__gpu_texture_t;
/* Source content identity: extent, channels (0: none) and recorded hash. */
typedef struct {
    uint64_t hash;
    int width, height, channels, owned_source;
    uint64_t source_identity, generation;
} rmgui__gpu_content_t;
/* Create-time pool slot. texture's allocated_* extent is fixed. Source slots
 * mirror committed GPU content in shadow; pending borrows the source staged
 * this prepare until its upload commits. claim is this prepare's binding
 * (0: free) and used the serial of the last claiming prepare. */
typedef struct {
    rmgui__gpu_texture_t texture;
    uint64_t used;
    unsigned claim;
    /* Image residency and surface scheduling never share a slot. Keep
     * the allocation dimensions, recency and claim together in front. */
    union {
        struct {
            rmgui__gpu_content_t content, pending_content;
            unsigned char *shadow;
            const unsigned char *pending;
            uint64_t content_version;
        };
        struct {
            size_t tier, free_next, free_prev;
            rmgui__gpu_surface_key_t retained_key;
            size_t cache_next, lru_prev, lru_next;
            int retained;
            uint32_t child_scope;
        };
    };
} rmgui__gpu_pool_slot_t;
typedef struct {
    int width, height;
    size_t first, count, free;
} rmgui__gpu_surface_tier_t;
/* Persistent variable atlas rectangles include one transparent texel per edge. */
typedef struct {
    uint64_t identity, hash, age;
    int glyph, size, width, height, occupied, pinned, x, y;
} rmgui__gpu_glyph_t;
/* Staged bounded texture upload, copied only after complete preflight. */
typedef struct {
    size_t offset, pitch;
    unsigned texture;
    int x, y, width, height;
} rmgui__gpu_upload_t;

struct rmgui__gpu_store {
    rmgui_native_storage_desc_t desc;
    rmgui__gpu_texture_t *textures, atlas, white;
    rmgui__gpu_glyph_t *glyphs, *resident_glyphs;
    struct rmgui__gpu_atlas *atlas_index;
    unsigned char *upload, *rollback, *atlas_pixels, *shadow;
    rmgui__gpu_upload_t *uploads;
    rmgui__gpu_pool_slot_t *slots;
    rmgui__gpu_surface_tier_t *surface_tiers;
    size_t surface_tier_count;
    size_t *texture_slots;
    size_t *surface_cache, surface_cache_count, retained_count, lru_first, lru_last;
    sg_buffer staging, rollback_staging;
    size_t texture_count, upload_used, upload_count, glyph_upload_bytes;
    size_t mask_first, surface_first, slot_count;
    size_t used_slots, claimed_slots, pool_bytes[3];
    size_t image_upload_bytes, resident_hits, resident_misses;
    size_t glyph_hits, glyph_misses;
    size_t hashed_bytes, compared_bytes;
    uint64_t serial, atlas_age;
    int atlas_written, begun;
    rmgui_native_capacity_t capacity;
    rmgui_native_alpha_t *representations;
};
/* Annotate a bounded storage failure without changing the result code. */
static inline rmgui_native_result_t rmgui__gpu_store_capacity(rmgui__gpu_store_t *g,
    rmgui_native_capacity_t capacity, rmgui_native_result_t result)
{
    g->capacity=capacity;
    return result;
}
/* Stage tightly packed source rows, or zero-filled rows when bytes is NULL. */
rmgui_native_result_t rmgui__gpu_store_stage(rmgui__gpu_store_t *, unsigned,
    int, int, int, int, int, const unsigned char *);
/* Atlas index allocation and transaction machinery; never called by encoders. */
struct rmgui__gpu_atlas *rmgui__gpu_atlas_create(const rmgui_native_storage_desc_t *);
void rmgui__gpu_atlas_destroy(rmgui__gpu_store_t *);
void rmgui__gpu_atlas_restore(rmgui__gpu_store_t *);
void rmgui__gpu_atlas_commit(rmgui__gpu_store_t *);
/* Recorder's process-local content identity. */
uint64_t rmgui__target_content_hash(const void *, size_t);
/* Saturating requested byte lengths, owned by this store's transaction.
 * Scalar key tests and copies are not byte hash/comparison operations. */
static inline void rmgui__gpu_count_bytes(size_t *counter, size_t bytes)
{
    *counter=bytes>SIZE_MAX-*counter ? SIZE_MAX : *counter+bytes;
}
static inline uint64_t rmgui__gpu_hash(rmgui__gpu_store_t *g,
    const void *bytes, size_t count)
{
    rmgui__gpu_count_bytes(&g->hashed_bytes,count);
    return rmgui__target_content_hash(bytes,count);
}
static inline int rmgui__gpu_compare(rmgui__gpu_store_t *g,
    const void *a, const void *b, size_t count)
{
    rmgui__gpu_count_bytes(&g->compared_bytes,count);
    return memcmp(a,b,count);
}
#endif
