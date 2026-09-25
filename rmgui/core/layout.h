/* layout.h — the retained-mode layout kernel: the kernel object, the node
 * and overlay vocabulary, dependency/dirty bookkeeping, measure/arrange,
 * the published layout snapshot, hit testing and scroll side tables.
 * Packages declare constraints only; every final rectangle, clip, integer
 * remainder, image scale and hit target is produced here. */
#ifndef RMGUI_LAYOUT_H
#define RMGUI_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

#include "geom.h"
#include "package.h"
#include "scroll.h"
#include "text.h"

#define RMGUI_LAYOUT_MAX_NODES 512
#define RMGUI_LAYOUT_MAX_GRIDS RMGUI_LAYOUT_MAX_NODES
#define RMGUI_LAYOUT_MAX_SCROLLS RMGUI_LAYOUT_MAX_NODES
#define RMGUI_LAYOUT_MAX_OVERLAYS 16
#define RMGUI_LAYOUT_GRID_MAX_COLUMNS 8

typedef enum { RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP, RMGUI_LAYOUT_OVERLAY_MODE_POPUP,
               RMGUI_LAYOUT_OVERLAY_MODE_MODAL } rmgui_layout_overlay_mode_t;
typedef enum { RMGUI_LAYOUT_PLACE_BELOW, RMGUI_LAYOUT_PLACE_ABOVE, RMGUI_LAYOUT_PLACE_AFTER,
               RMGUI_LAYOUT_PLACE_BEFORE } rmgui_layout_place_t;
/* Overlay child of a RMGUI_LAYOUT_NODE_KIND_LAYER. anchor_id 0 keeps the child inside the
 * layer box under its own alignment; a non-zero anchor places the child
 * against that node's arranged rect and clamps it into the layer. Authored
 * overlays carry the provider/surface generation key used by the published
 * hierarchy; trusted built-in trees may leave that key zero. */
typedef struct {
    uint64_t id, anchor_id;
    uint64_t owner_generation, surface_id;
    rmgui_layout_overlay_mode_t mode; rmgui_layout_place_t placement;
    /* Trusted content-local pointer placement; never an authored coordinate. */
    int pointer, pointer_x, pointer_y;
    int desktop;
} rmgui_layout_overlay_t;


/* Node vocabulary. FIXED is the manually arranged leaf/container the
 * milestone-2 Settings package uses; every other kind is arranged by this
 * kernel's measure/arrange pass. */
typedef enum { RMGUI_LAYOUT_NODE_KIND_FIXED, RMGUI_LAYOUT_NODE_KIND_VBOX, RMGUI_LAYOUT_NODE_KIND_HBOX, RMGUI_LAYOUT_NODE_KIND_GRID,
               RMGUI_LAYOUT_NODE_KIND_SCROLL, RMGUI_LAYOUT_NODE_KIND_LAYER, RMGUI_LAYOUT_NODE_KIND_TEXT, RMGUI_LAYOUT_NODE_KIND_IMAGE,
               RMGUI_LAYOUT_NODE_KIND_BUTTON, RMGUI_LAYOUT_NODE_KIND_SELECTABLE, RMGUI_LAYOUT_NODE_KIND_SPACER, RMGUI_LAYOUT_NODE_KIND_GRAPHIC,
               RMGUI_LAYOUT_NODE_KIND_COUNT } rmgui_layout_node_kind_t;
/* Per-axis maximum-constraint selectors for rmgui_layout_node_t.max_bound. */
#define RMGUI_LAYOUT_BOUND_W 1u
#define RMGUI_LAYOUT_BOUND_H 2u
/* `align` is how a box or grid places its own children on the cross axis.
 * `align_h`/`align_v` are how a RMGUI_LAYOUT_NODE_KIND_LAYER child places itself inside the
 * layer box, so a container can fill its layer and still start-align the
 * children it owns. */
typedef enum { RMGUI_LAYOUT_ALIGN_START, RMGUI_LAYOUT_ALIGN_CENTER, RMGUI_LAYOUT_ALIGN_END,
               RMGUI_LAYOUT_ALIGN_STRETCH } rmgui_layout_align_t;
/* Main-axis placement of the pixels no child claimed. */
typedef enum { RMGUI_LAYOUT_MAIN_ALIGN_START, RMGUI_LAYOUT_MAIN_ALIGN_CENTER, RMGUI_LAYOUT_MAIN_ALIGN_END,
               RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN } rmgui_layout_main_align_t;
/* Every combined spelling lowers to exactly one policy on each axis:
 * CLIP=(clip,clip), SCROLL_X=(scroll,clip), SCROLL_Y=(clip,scroll),
 * SCROLL_BOTH=(scroll,scroll), WRAP=(wrap,clip),
 * ELLIPSIS=(ellipsis,clip), ASSERT_FITS=(assert-fits,assert-fits). */
typedef enum { RMGUI_LAYOUT_OVERFLOW_CLIP, RMGUI_LAYOUT_OVERFLOW_SCROLL_X, RMGUI_LAYOUT_OVERFLOW_SCROLL_Y,
               RMGUI_LAYOUT_OVERFLOW_SCROLL_BOTH, RMGUI_LAYOUT_OVERFLOW_WRAP,
               RMGUI_LAYOUT_OVERFLOW_ELLIPSIS, RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS } rmgui_layout_overflow_t;
typedef enum {
    RMGUI_LAYOUT_AXIS_OVERFLOW_CLIP, RMGUI_LAYOUT_AXIS_OVERFLOW_SCROLL, RMGUI_LAYOUT_AXIS_OVERFLOW_WRAP,
    RMGUI_LAYOUT_AXIS_OVERFLOW_ELLIPSIS, RMGUI_LAYOUT_AXIS_OVERFLOW_ASSERT_FITS
} rmgui_layout_axis_overflow_t;
rmgui_layout_axis_overflow_t rmgui_layout_overflow_axis_policy(rmgui_layout_overflow_t overflow,
                                           int horizontal);
typedef enum { RMGUI_LAYOUT_IMAGE_FIT_CONTAIN, RMGUI_LAYOUT_IMAGE_FIT_STRETCH,
               RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE, RMGUI_LAYOUT_IMAGE_FIT_COVER } rmgui_layout_image_fit_t;

typedef enum { RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED, RMGUI_LAYOUT_GRID_COLUMN_KIND_INTRINSIC,
               RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE } rmgui_layout_grid_column_kind_t;
typedef struct { rmgui_layout_grid_column_kind_t kind; int value; } rmgui_layout_grid_column_t;
/* Form/grid row declaration: children fill the columns row-major. */
typedef struct {
    rmgui_layout_grid_column_t columns[RMGUI_LAYOUT_GRID_MAX_COLUMNS]; size_t column_count;
    int column_gap, row_gap;
} rmgui_layout_grid_t;

typedef struct {
    uint64_t id; rmgui_layout_node_kind_t kind; int parent, first_child, next_sibling;
    /* 0 on an axis requests the intrinsic measurement for that axis. */
    int preferred_w, preferred_h;
    int min_w, min_h;
    /* Text is borrowed through the next measure/arrange. `font_px` is passed
     * unchanged to the host callback. Pre-stamped preferred dimensions still
     * win independently on each axis. */
    const char *text;
    int font_px;
    unsigned text_run_count;
    /* Upper bounds honoured by measurement and stretch, enabled per axis by
     * RMGUI_LAYOUT_BOUND_W/RMGUI_LAYOUT_BOUND_H in `max_bound` so a legitimate bound of zero is
     * distinguishable from "unbounded". */
    int max_w, max_h; unsigned max_bound;
    int pad_l, pad_t, pad_r, pad_b, gap;
    int mar_l, mar_t, mar_r, mar_b;
    unsigned flex;
    rmgui_layout_align_t align, align_h, align_v; rmgui_layout_main_align_t main_align;
    rmgui_layout_overflow_t overflow;
    unsigned focusable, hidden;
    /* 1-based side-table handles; 0 means the node declares none. */
    uint16_t grid, scroll, overlay;
    /* Earlier graphic sibling's fitted page; placement is resolved by C. */
    uint64_t fitted_anchor;
    int fitted_y, fitted_right;
    int image_w, image_h, image_max_scale; rmgui_layout_image_fit_t image_fit;
    int corner_radius;
    rmgui_layout_align_t text_align;
    /* Arrange output retained for source compatibility. New paint/input/export
     * code reads the immutable snapshot published by rmgui_layout_arrange(). */
    int x, y, w, h;
    int clip_x, clip_y, clip_w, clip_h;
    unsigned clipped;
    unsigned text_truncated;
    unsigned text_bytes, text_ellipsis;
    int image_scale;
    uint16_t owner;
    unsigned desktop;
} rmgui_layout_node_t;

typedef struct {
    uint64_t id;
    rmgui_rect_t rect;
    rmgui_rect_t clip;
    int text_x, text_y, image_scale;
    rmgui_rect_t image_rect, image_clip;
    int corner_radius;
    rmgui_rect_t scroll_thumb;
    int content_w, content_h;
    int viewport_w, viewport_h;
    unsigned visible;
    unsigned clipped;
    unsigned text_truncated;
    /* C-measured UTF-8 prefix and optional U+2026; painters never re-fit. */
    unsigned text_bytes, text_ellipsis;
    int text_flow_width;
    rmgui_layout_overflow_t overflow;
    unsigned desktop;
} rmgui_layout_snapshot_node_t;

typedef struct {
    uint64_t id, parent_id, invoker_id;
    uint64_t owner_generation, surface_id;
    size_t node;
    rmgui_layout_overlay_mode_t mode;
    unsigned depth;
} rmgui_layout_overlay_layer_t;

typedef struct {
    uint64_t generation;
    size_t root;
    size_t node_count;
    rmgui_rect_t bounds;
    rmgui_rect_t desktop;
    /* One bounded authority: base paint first, then overlay paths in z-order.
     * Input/focus use the last non-tooltip layer from this same hierarchy. */
    size_t paint_count;
    size_t paint_order[RMGUI_LAYOUT_MAX_NODES];
    size_t overlay_count;
    rmgui_layout_overlay_layer_t overlay_layers[RMGUI_LAYOUT_MAX_OVERLAYS];
    rmgui_layout_snapshot_node_t nodes[RMGUI_LAYOUT_MAX_NODES];
} rmgui_layout_snapshot_t;

#define RMGUI_LAYOUT_DIRTY_CAP 64u
typedef enum {
    RMGUI_LAYOUT_DIRTY_DECLARATION = 1u << 0,
    RMGUI_LAYOUT_DIRTY_MEASURE = 1u << 1,
    RMGUI_LAYOUT_DIRTY_ARRANGE = 1u << 2,
    RMGUI_LAYOUT_DIRTY_PAINT = 1u << 3,
    RMGUI_LAYOUT_DIRTY_ALL = (1u << 4) - 1u
} rmgui_layout_dirty_t;

/*
 * Exact dependency stamps and allocation-free caches. A cache is reusable
 * only when its completed revision and every recorded context value match.
 */
typedef struct {
    uint64_t declaration_revision;
    uint64_t content_revision;
    uint64_t measure_revision;
    uint64_t arrange_revision;
    uint64_t paint_revision;
    uint64_t resource_revision;
    uint64_t measured_revision;
    uint64_t arranged_revision;
    int measure_avail_w, measure_avail_h;
    int measured_w, measured_h;
    rmgui_rect_t arranged_rect;
    rmgui_rect_t arranged_clip;
    unsigned dirty;
} rmgui_layout_dependency_t;

typedef struct {
    size_t nodes[RMGUI_LAYOUT_DIRTY_CAP];
    size_t count;
    unsigned full;
} rmgui_layout_dirty_set_t;

typedef struct {
    uint64_t changed_nodes;
    uint64_t measure_visits;
    uint64_t arrange_visits;
    uint64_t metadata_copies;
    uint64_t structural_remaps;
} rmgui_layout_work_t;

typedef struct rmgui_layout {
    rmgui_package_t packages[RMGUI_PACKAGE_MAX];
    rmgui_package_window_kind_t kinds[RMGUI_PACKAGE_MAX_KINDS]; size_t kind_count;
    rmgui_package_window_t windows[RMGUI_PACKAGE_MAX_WINDOWS]; size_t window_count;
    rmgui_layout_node_t nodes[RMGUI_LAYOUT_MAX_NODES]; size_t node_count;
    rmgui_layout_dependency_t node_dependencies[RMGUI_LAYOUT_MAX_NODES];
    rmgui_layout_dirty_set_t node_dirty;
    rmgui_layout_work_t node_work;
    uint64_t node_revision;
    unsigned tracked_mutations;
    rmgui_rect_t old_footprint;
    unsigned old_footprint_valid;
    unsigned old_footprint_full;
    rmgui_layout_grid_t grids[RMGUI_LAYOUT_MAX_GRIDS]; size_t grid_count;
    rmgui_scroll_t scrolls[RMGUI_LAYOUT_MAX_SCROLLS]; size_t scroll_count;
    rmgui_layout_overlay_t overlays[RMGUI_LAYOUT_MAX_OVERLAYS]; size_t overlay_count;
    uint64_t next_generation, next_window_id;
    unsigned recovery_shell_operable;
    /* 1-based focused node index; 0 means nothing is focused. */
    size_t focus_node;
    rmgui_text_measure_fn measure_text;
    void *measure_text_ud;
    rmgui_text_prefix_fn measure_text_prefix;
    /* Optional contained-host checkpoint. Arrangement remains serialized;
     * callback returns nonzero to reject without publishing a snapshot. */
    int (*work_check)(void *userdata);
    void *work_userdata;
    rmgui_layout_snapshot_t layout_snapshot;
    rmgui_rect_t desktop_bounds;
} rmgui_layout_t;

void rmgui_layout_init(rmgui_layout_t *k);
/* #763 diagnostic: installs a host callback sampled at rmgui__layout_measure_text_leaf
 * (the deepest named compose level) to record the C-stack high-water mark.
 * NULL (the default) disables sampling; the rmgui boundary module relies on
 * that default. */
void rmgui_layout_set_stack_sample_hook(void (*fn)(void));
/* Installs the host's allocation-free text metrics seam. Passing NULL restores
 * legacy preferred-size-only leaf measurement. */
void rmgui_layout_set_text_measure(rmgui_layout_t *k, rmgui_text_measure_fn callback,
                                void *ud);
/* Optional trusted exact-prefix provider for the same measurement context. */
void rmgui_layout_set_text_prefix_measure(
    rmgui_layout_t *k, rmgui_text_prefix_fn callback);
/*
 * Trusted retained mutation. Structural links and derived geometry in `node`
 * must match the live record and are never assigned. `content_revision`
 * identifies the exact borrowed text bytes; zero is the conservative legacy
 * value. Equal declarations and equal content revisions are a no-op.
 */
int rmgui_layout_node_update(rmgui_layout_t *k, size_t package_slot, size_t index,
                   const rmgui_layout_node_t *node, uint64_t content_revision);
/* Resource/style producers invalidate an exact referencing node revision. */
int rmgui_layout_node_invalidate(rmgui_layout_t *k, size_t package_slot, size_t index,
                       unsigned dirty, uint64_t resource_revision);
/* Clear one completed class only if the captured dependency revision matches. */
int rmgui_layout_node_acknowledge(rmgui_layout_t *k, size_t index, unsigned dirty,
                        uint64_t revision);
const rmgui_layout_dependency_t *
rmgui_layout_node_dependency(const rmgui_layout_t *k, size_t index);
const rmgui_layout_dirty_set_t *rmgui_layout_dirty_set(const rmgui_layout_t *k);
rmgui_layout_work_t rmgui_layout_work(const rmgui_layout_t *k);
void rmgui_layout_work_reset(rmgui_layout_t *k);
int rmgui_layout_node_add(rmgui_layout_t *k, size_t package_slot, const rmgui_layout_node_t *node,
                size_t *index);
/* Drop `slot`'s arena (nodes, grid and overlay declarations, focus) and refund
 * its retained-node charge so the next frame can rebuild the whole tree.
 * Retained scroll offsets survive, keyed by their declared state key. Fails
 * while another package owns nodes in the same arena. */
int rmgui_layout_nodes_reset(rmgui_layout_t *k, size_t slot);
int rmgui_layout_grid_declare(rmgui_layout_t *k, const rmgui_layout_grid_t *grid, uint16_t *handle);
/* Returns the retained viewport for `state_key`, reusing (and preserving the
 * offsets of) an earlier declaration with the same key. */
int rmgui_layout_scroll_declare(rmgui_layout_t *k, uint64_t state_key,
                      const rmgui_scroll_t *declaration, uint16_t *handle);
rmgui_scroll_t *rmgui_layout_scroll_state(rmgui_layout_t *k, uint16_t handle);
/* Wheel/keyboard scrolling; offsets are clamped against the last arrangement. */
int rmgui_layout_scroll_by(rmgui_layout_t *k, uint16_t handle, int dx, int dy);
/* Scrollbar hit-testing: a press inside an arranged track centers the thumb on
 * the pointer and returns 1; a press elsewhere returns 0. */
int rmgui_layout_scroll_pointer(rmgui_layout_t *k, size_t node_index, int x, int y);
int rmgui_layout_overlay_declare(rmgui_layout_t *k, const rmgui_layout_overlay_t *overlay,
                       uint16_t *handle);
/* Deterministic intrinsic measurement under an integer parent constraint. */
int rmgui_layout_measure(rmgui_layout_t *k, size_t index, int avail_w, int avail_h,
               int *out_w, int *out_h);
int rmgui_layout_arrange(rmgui_layout_t *k, size_t root, int x, int y, int w, int h);
/* Successful arrangements atomically publish one immutable generation.
 * Failed arrangements leave both the prior snapshot and legacy node geometry
 * untouched. Returned pointers remain valid until the next successful
 * rmgui_layout_arrange() on this kernel. */
const rmgui_layout_snapshot_t *rmgui_layout_snapshot(const rmgui_layout_t *k);
const rmgui_layout_snapshot_node_t *rmgui_layout_snapshot_node(const rmgui_layout_t *k,
                                                size_t index);
const rmgui_layout_snapshot_node_t *rmgui_layout_snapshot_find(const rmgui_layout_t *k,
                                                uint64_t id);
int rmgui_layout_contains(const rmgui_layout_snapshot_node_t *node, int x, int y);
const rmgui_layout_node_t *rmgui_layout_hit_test(const rmgui_layout_t *k, size_t root, int x, int y);
/* Frontmost input/focus layer. Tooltips are deliberately transparent. */
const rmgui_layout_overlay_layer_t *rmgui_layout_overlay_front(
    const rmgui_layout_snapshot_t *snapshot);
const rmgui_layout_node_t *rmgui_layout_node_get(const rmgui_layout_t *k, size_t index);
const rmgui_layout_node_t *rmgui_layout_node_find(const rmgui_layout_t *k, uint64_t id);

#endif /* RMGUI_LAYOUT_H */
