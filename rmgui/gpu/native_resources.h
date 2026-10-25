#ifndef RMGUI_NATIVE_RESOURCES_H
#define RMGUI_NATIVE_RESOURCES_H
#include "native_gpu.h"

/* Renderer-neutral, object-owned residency. No global mutable state, renderer
 * callbacks or ownership of source bytes. One instance per renderer object.
 * All allocations/sg handle creation occur in create/grow, outside passes.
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
/* Create borrows only descriptor tier lists; failure leaves *out unchanged. */
rmgui_replay_result_t rmgui__gpu_store_create(rmgui__gpu_store_t **out,
    const rmgui_replay_desc_t *desc);
void rmgui__gpu_store_release(rmgui__gpu_store_t *store);
void rmgui__gpu_store_begin(rmgui__gpu_store_t *store);
void rmgui__gpu_store_cancel(rmgui__gpu_store_t *store);
void rmgui__gpu_store_commit(rmgui__gpu_store_t *store);
/* Bind one validated source or surface, deduplicating equal immutable sources.
 * GLYPH uses glyph() instead; SUBSTREAM reserves a surface for the scheduler.
 * External binding never transfers ownership or writes host texture bytes. */
rmgui_replay_result_t rmgui__gpu_store_bind(rmgui__gpu_store_t *store,
    const rmgui_draw_stream_t *stream, const rmgui_draw_resource_t *resource,
    rmgui__gpu_slot_id *slot);
rmgui_replay_result_t rmgui__gpu_store_external(rmgui__gpu_store_t *store,
    const rmgui_native_external_t *external, rmgui__gpu_slot_id *slot);
/* Pin the whole validated tree before glyph placement, preserving all glyphs
 * needed this frame. glyph returns x/y in atlas texels through the placement;
 * slot is always GLYPH. No allocation or GPU work occurs here. */
void rmgui__gpu_store_pin(rmgui__gpu_store_t *store,
    const rmgui_draw_stream_t *stream);
rmgui_replay_result_t rmgui__gpu_store_glyph(rmgui__gpu_store_t *store,
    const rmgui_draw_stream_t *stream, const rmgui_draw_resource_t *resource,
    unsigned *placement);
int rmgui__gpu_store_glyph_rect(const rmgui__gpu_store_t *store,
    unsigned placement, rmgui_rect_t *rect);
int rmgui__gpu_store_view(const rmgui__gpu_store_t *store,
    rmgui__gpu_slot_id slot, rmgui__gpu_store_view_t *view);
/* Complete staging upload outside passes, after whole-frame preflight. */
rmgui_replay_result_t rmgui__gpu_store_upload(rmgui__gpu_store_t *store);
#endif
