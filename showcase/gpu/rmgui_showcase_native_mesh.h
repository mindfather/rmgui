#ifndef RMGUI_SHOWCASE_NATIVE_MESH_H
#define RMGUI_SHOWCASE_NATIVE_MESH_H
#include "../rmgui_showcase.h"
#include <rmgui/native_gpu.h>

/* Fixed maximum simultaneously retained insertion identities and device extent. */
enum { RMGUI_SHOWCASE_NATIVE_MESH_CAPACITY = 8, RMGUI_SHOWCASE_NATIVE_MESH_SIDE = 384 };
/* Host instrumentation runs on the sg thread. now_ms is monotonic; draw_count
 * returns the host's cumulative actual sg_draw/sg_draw_ex trace count. Optional
 * gpu_begin/gpu_end bracket only mesh plus conversion work, never nested elapsed
 * queries; gpu_end returns milliseconds or -1 for unavailable/disjoint samples. */
typedef struct {
    double (*now_ms)(void *user);
    size_t (*draw_count)(void *user);
    void (*gpu_begin)(void *user);
    double (*gpu_end)(void *user);
    void *user;
} rmgui_showcase_native_mesh_desc_t;
/* Per-frame host work, separate from native UI counters. gpu_ms=-1 means no
 * usable GPU timing, not zero. Uploads count immutable model creations. */
typedef struct {
    size_t preparations, draws, conversion_draws, geometry_uploads, retained_hits;
    size_t cpu_rasterizations;
    size_t item_draws[RMGUI_SHOWCASE_NATIVE_MESH_CAPACITY];
    double prepare_ms, draw_submit_ms, gpu_ms;
    rmgui_rect_t damage;
} rmgui_showcase_native_mesh_stats_t;
/* Bounded retained host resources; release before borrowed model destruction. */
typedef struct rmgui_showcase_native_mesh rmgui_showcase_native_mesh_t;
/* Allocate bounded scratch attachments outside passes. Requires initialized sg,
 * now_ms and draw_count. Failure preserves *out; no ownership transfers. */
int rmgui_showcase_native_mesh_create(rmgui_showcase_native_mesh_t **out,
    const rmgui_showcase_native_mesh_desc_t *desc);
/* Destroy outside passes before sg_shutdown; NULL is safe. */
void rmgui_showcase_native_mesh_release(rmgui_showcase_native_mesh_t *mesh);
/* Prepare a coherent insertion list outside passes and before native_prepare.
 * Source identity (underlay pointer) must be unique; count <= CAPACITY, each
 * rect <= SIDE, nonnegative sheet coordinates with overflow-safe right/bottom.
 * Pose/camera/style/size/model generation invalidate a tile;
 * motion/clip alone retain it. Badges are represented by pose or later UI ops.
 * Source/model lifetimes follow the showcase insertion contract. Bounds/identity
 * validation refuses before work; renderer failure invalidates tiles for retry.
 * No CPU mesh painter, readback, sg_commit or steady-frame attachment allocation.
 * Removed/moving/changed insertions contribute old and new clipped bounds. */
int rmgui_showcase_native_mesh_prepare(rmgui_showcase_native_mesh_t *mesh,
    const rmgui_showcase_mesh_item_t *items, size_t count);
/* Borrow table in insertion order through next prepare/release. Bindings are
 * encoded-sRGB RGBA8, premultiplied in encoded space, v_up=1. No sRGB texture
 * decode is applied by native. Returned count is zero after failed prepare. */
const rmgui_native_external_t *rmgui_showcase_native_mesh_external(
    const rmgui_showcase_native_mesh_t *mesh, size_t *count);
/* Last prepare's host instrumentation and old/new insertion damage. */
rmgui_showcase_native_mesh_stats_t rmgui_showcase_native_mesh_stats(
    const rmgui_showcase_native_mesh_t *mesh);
#endif
