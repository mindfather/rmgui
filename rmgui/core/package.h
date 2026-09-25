/* package.h — package manifests, quotas, window kinds and windows admitted
 * into a layout kernel, and the operations over them. */
#ifndef RMGUI_PACKAGE_H
#define RMGUI_PACKAGE_H

#include <stddef.h>
#include <stdint.h>

typedef struct rmgui_layout rmgui_layout_t;

#define RMGUI_PACKAGE_MAX 16
#define RMGUI_PACKAGE_MAX_KINDS 64
#define RMGUI_PACKAGE_MAX_WINDOWS 64
#define RMGUI_PACKAGE_ID_CAP 96

typedef struct {
    uint64_t instructions, memory_bytes, nodes, storage_bytes, windows;
} rmgui_package_quota_t;

typedef enum { RMGUI_PACKAGE_STATE_EMPTY, RMGUI_PACKAGE_STATE_STAGED, RMGUI_PACKAGE_STATE_ACTIVE,
               RMGUI_PACKAGE_STATE_DEMOTED, RMGUI_PACKAGE_STATE_DISABLED, RMGUI_PACKAGE_STATE_KILLED }
    rmgui_package_state_t;

/* Snap-list capacity of rmgui_package_manifest_window_t and rmgui_package_window_kind_t, embedded
 * by value in rmgui_layout_t: part of the ABI (RMGUI_ABI_VERSION 2), not a
 * tunable. A consumer may define it only to the same value (a product
 * header that shares the constant does); any other value is refused here
 * rather than compiled into structs whose layout differs from the archive's. */
#if defined(RMGUI_PACKAGE_SIZE_STEP_CAP) && RMGUI_PACKAGE_SIZE_STEP_CAP != 8
#error "RMGUI_PACKAGE_SIZE_STEP_CAP is fixed at 8 by the RMGui ABI"
#endif
#ifndef RMGUI_PACKAGE_SIZE_STEP_CAP
#define RMGUI_PACKAGE_SIZE_STEP_CAP 8u
#endif

/* Package Luau is the source of truth for this manifest transport.  A
 * single-window package returns this top-level metadata:
 *
 *   window = {
 *     kind_id = string,
 *     default_w = integer, default_h = integer,
 *     min_w = integer, min_h = integer,
 *     max_w = integer, max_h = integer,
 *   }
 *
 * A multi-window package returns `windows = { window, ... }`; every array
 * entry uses the same kind and six geometry fields. Optional fixed-capacity
 * width/height snap lists constrain interactive resizing only. The host
 * evaluates the package's own Luau before installation and copies those
 * values here. WM policy may shrink the resulting bounds to fit a smaller
 * work area. All-zero geometry means unspecified; partial or inverted ranges
 * are rejected transactionally by rmgui_package_load(). */
typedef struct {
    const char *kind_id;
    int default_w, default_h, min_w, min_h, max_w, max_h;
    size_t width_snap_count, height_snap_count;
    int width_snaps[RMGUI_PACKAGE_SIZE_STEP_CAP];
    int height_snaps[RMGUI_PACKAGE_SIZE_STEP_CAP];
} rmgui_package_manifest_window_t;

typedef struct {
    const char *package_id; const char *version; uint32_t api_major;
    const char *const *window_kinds; size_t window_kind_count;
    const rmgui_package_manifest_window_t *window_constraints;
    size_t window_constraint_count;
} rmgui_package_manifest_t;

typedef struct {
    char id[RMGUI_PACKAGE_ID_CAP]; uint64_t generation; rmgui_package_state_t state;
    rmgui_package_quota_t limit, used;
    /* Optional runtime owner. The kernel clears this binding before invoking
     * stop, so revocation is idempotent and cannot re-enter a live owner. */
    void *runtime_owner;
    void (*runtime_stop)(void *owner);
} rmgui_package_t;

typedef struct {
    char id[RMGUI_PACKAGE_ID_CAP]; uint16_t package_slot; uint64_t generation;
    int default_w, default_h, min_w, min_h, max_w, max_h;
    size_t width_snap_count, height_snap_count;
    int width_snaps[RMGUI_PACKAGE_SIZE_STEP_CAP];
    int height_snaps[RMGUI_PACKAGE_SIZE_STEP_CAP];
} rmgui_package_window_kind_t;

typedef struct {
    uint64_t id; uint16_t kind_slot; uint64_t provider_generation;
    int x, y, w, h; unsigned open; unsigned recovery;
} rmgui_package_window_t;

rmgui_package_quota_t rmgui_package_low_quota(void);
int rmgui_package_load(rmgui_layout_t *k, const rmgui_package_manifest_t *manifest, size_t *slot);
int rmgui_package_reload(rmgui_layout_t *k, size_t old_slot,
                      const rmgui_package_manifest_t *manifest, size_t *new_slot);
int rmgui_package_unload(rmgui_layout_t *k, size_t slot);
/* Package preference boundary. Disable immediately stops admission and
 * closes every window of the provider generation with recovery set. Enable
 * validates and stages the complete replacement manifest before atomically
 * publishing a new generation in the same slot; failure leaves the disabled
 * generation untouched. The host can therefore create a replacement package
 * instance first, call rmgui_package_enable(), then destroy/swap provider
 * storage only after success. */
int rmgui_package_disable(rmgui_layout_t *k, size_t slot);
/* Fail-stop the package, including retained input and runtime authority. */
int rmgui_package_fault(rmgui_layout_t *k, size_t slot);
int rmgui_package_enable(rmgui_layout_t *k, size_t slot,
                      const rmgui_package_manifest_t *replacement);
int rmgui_package_is_enabled(const rmgui_layout_t *k, size_t slot);
int rmgui_package_window_kind_is_enabled(const rmgui_layout_t *k, const char *kind_id);
int rmgui_package_charge(rmgui_layout_t *k, size_t slot, rmgui_package_quota_t delta);
/* Starts one provider frame.  Instructions are a per-frame budget; all
 * remaining quota dimensions are generation-lifetime retained resources. */
int rmgui_package_frame_begin(rmgui_layout_t *k, size_t slot);
int rmgui_package_window_create(rmgui_layout_t *k, const char *kind_id, rmgui_package_window_t **out);
/* Closes one retained window and refunds its provider's window quota.
 * The pointer is valid only for this kernel and becomes dead on success;
 * a later create may reuse its storage. */
int rmgui_package_window_close(rmgui_layout_t *k, rmgui_package_window_t *window);

#endif /* RMGUI_PACKAGE_H */
