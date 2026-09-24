/* Trusted UI kernel — public umbrella of the retained-mode layout family
 * under src/rmgui/ (#876). Public structs mirror ui-contract's canonical
 * decoded manifest/layout vocabulary; JSON/MessagePack decoding remains
 * schema-owned by crates/ui-contract and callers pass only validated,
 * copied values here.
 *
 * LOW profile (per package generation): 100,000 instructions/frame, 2 MiB
 * VM heap, 512 retained nodes, 64 KiB namespaced storage, 8 windows.
 * These are deliberately conservative threat-model defaults and may only
 * be raised by an explicit admission policy.
 *
 * Family layout (#876): this header keeps the kernel object, the quota/
 * package/manifest vocabulary, node/grid declarations, dependency/dirty
 * bookkeeping, the layout snapshot types, the measure/arrange/snapshot/
 * hit/focus API and the text measuring seams. The passenger surfaces are
 * direct headers included here so a consumer needs no new include after
 * the move: uk_scroll.h and uk_controls.h because uk_kernel_t embeds
 * uk_scroll_t scrolls[] and uk_overlay_t overlays[] by value, uk_chrome.h
 * and uk_textentry.h for the desktop-chrome and text-entry APIs the
 * product hosts reach through this umbrella. The thirteen implementation
 * units share uk_kernel_internal.h; nothing outside the family includes
 * it.
 *
 * #181 milestone 3 added the container/widget catalog the operator
 * windows need: v/h boxes with margins and integer flex, form/grid rows,
 * scroll viewports with retained offsets and scrollbar hit-testing, an
 * overlay/modal layer, and the text/image/button/selectable leaves plus
 * focus traversal. Packages declare constraints only: every final
 * rectangle, clip, integer remainder, image scale, and hit target is
 * produced here, not by the package.
 */
#ifndef AUTOMUGEN_UK_KERNEL_H
#define AUTOMUGEN_UK_KERNEL_H

#include <stddef.h>
#include <stdint.h>

#define UK_MAX_PACKAGES 16
#define UK_MAX_KINDS 64
#define UK_MAX_WINDOWS 64
#define UK_MAX_NODES 512
#define UK_MAX_GRIDS UK_MAX_NODES
#define UK_MAX_SCROLLS UK_MAX_NODES
#define UK_MAX_OVERLAYS 16
#define UK_GRID_MAX_COLUMNS 8
#define UK_ID_CAP 96
/* Text supplied to the allocation-free ellipsis measurer is bounded. */
#define UK_TEXT_MEASURE_CAP 4096
#define UK_TEXT_RUNS_MAX 3

typedef struct { int x, y, w, h; } uk_rect_t;
typedef int (*uk_measure_text_fn)(void *ud, const char *text, int font_px,
                                  int max_w, int *out_w, int *out_h);
#define UK_TEXT_PREFIX_CURSOR_BYTES 64u
typedef union {
    max_align_t alignment;
    unsigned char bytes[UK_TEXT_PREFIX_CURSOR_BYTES];
} uk_text_prefix_cursor_t;
typedef int (*uk_measure_text_prefix_fn)(
    void *ud, const char *text, size_t length, size_t start, size_t end,
    int font_px, void *cursor, int *out_w, int *out_h);

/* Passenger surfaces of the #876 split: uk_scroll.h and uk_controls.h are
 * required here (uk_kernel_t embeds uk_scroll_t and uk_overlay_t by
 * value); uk_chrome.h and uk_textentry.h ride along so the product hosts
 * keep one-stop inclusion. Each is a direct public header on its own. */
#include "uk_scroll.h"
#include "uk_controls.h"
#include "uk_chrome.h"
#include "uk_textentry.h"
/* Half-open UTF-8 byte ranges. Foreground selection never affects metrics. */
typedef struct { unsigned start, end; uint32_t foreground; } uk_text_run_t;
typedef struct { size_t end, next; int width, height; } uk_text_line_t;
/* Shared bounded paragraph line breaking; offset and returned endpoints are
 * UTF-8 boundaries. Runs deliberately are not inputs to the break algorithm. */
int uk_text_flow_line(const char *text, size_t length, size_t offset,
    int font_px, int max_w, uk_measure_text_fn measure, void *userdata,
    uk_text_line_t *line);
/* Trusted fast path for exact prefix providers. Generic callbacks use
 * uk_text_flow_line and retain the fallback's measurement semantics. */
int uk_text_flow_line_prefix(
    const char *text, size_t length, size_t offset, int font_px, int max_w,
    uk_measure_text_fn measure, uk_measure_text_prefix_fn prefix,
    void *userdata, uk_text_line_t *line);

typedef struct {
    uint64_t instructions, memory_bytes, nodes, storage_bytes, windows;
} uk_quota_t;

typedef enum { UK_PACKAGE_EMPTY, UK_PACKAGE_STAGED, UK_PACKAGE_ACTIVE,
               UK_PACKAGE_DEMOTED, UK_PACKAGE_DISABLED, UK_PACKAGE_KILLED }
    uk_package_state_t;

/* Snap-list capacity of uk_manifest_window_t and uk_window_kind_t, embedded
 * by value in uk_kernel_t: part of the ABI (RMGUI_ABI_VERSION 1), not a
 * tunable. A consumer may define it only to the same value (a product
 * header that shares the constant does); any other value is refused here
 * rather than compiled into structs whose layout differs from the archive's. */
#if defined(UK_WINDOW_SIZE_STEP_CAP) && UK_WINDOW_SIZE_STEP_CAP != 8
#error "UK_WINDOW_SIZE_STEP_CAP is fixed at 8 by the RMGui ABI"
#endif
#ifndef UK_WINDOW_SIZE_STEP_CAP
#define UK_WINDOW_SIZE_STEP_CAP 8u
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
 * are rejected transactionally by uk_package_load(). */
typedef struct {
    const char *kind_id;
    int default_w, default_h, min_w, min_h, max_w, max_h;
    size_t width_snap_count, height_snap_count;
    int width_snaps[UK_WINDOW_SIZE_STEP_CAP];
    int height_snaps[UK_WINDOW_SIZE_STEP_CAP];
} uk_manifest_window_t;

typedef struct {
    const char *package_id; const char *version; uint32_t api_major;
    const char *const *window_kinds; size_t window_kind_count;
    const uk_manifest_window_t *window_constraints;
    size_t window_constraint_count;
} uk_manifest_t;

typedef struct {
    char id[UK_ID_CAP]; uint64_t generation; uk_package_state_t state;
    uk_quota_t limit, used;
    /* Optional runtime owner. The kernel clears this binding before invoking
     * stop, so revocation is idempotent and cannot re-enter a live owner. */
    void *runtime_owner;
    void (*runtime_stop)(void *owner);
} uk_package_t;

typedef struct {
    char id[UK_ID_CAP]; uint16_t package_slot; uint64_t generation;
    int default_w, default_h, min_w, min_h, max_w, max_h;
    size_t width_snap_count, height_snap_count;
    int width_snaps[UK_WINDOW_SIZE_STEP_CAP];
    int height_snaps[UK_WINDOW_SIZE_STEP_CAP];
} uk_window_kind_t;

typedef struct {
    uint64_t id; uint16_t kind_slot; uint64_t provider_generation;
    int x, y, w, h; unsigned open; unsigned recovery;
} uk_window_t;

/* Node vocabulary. FIXED is the manually arranged leaf/container the
 * milestone-2 Settings package uses; every other kind is arranged by this
 * kernel's measure/arrange pass. */
typedef enum { UK_NODE_FIXED, UK_NODE_VBOX, UK_NODE_HBOX, UK_NODE_GRID,
               UK_NODE_SCROLL, UK_NODE_LAYER, UK_NODE_TEXT, UK_NODE_IMAGE,
               UK_NODE_BUTTON, UK_NODE_SELECTABLE, UK_NODE_SPACER, UK_NODE_GRAPHIC,
               UK_NODE_KIND_COUNT } uk_node_kind_t;
/* Per-axis maximum-constraint selectors for uk_node_t.max_bound. */
#define UK_BOUND_W 1u
#define UK_BOUND_H 2u
/* `align` is how a box or grid places its own children on the cross axis.
 * `align_h`/`align_v` are how a UK_NODE_LAYER child places itself inside the
 * layer box, so a container can fill its layer and still start-align the
 * children it owns. */
typedef enum { UK_ALIGN_START, UK_ALIGN_CENTER, UK_ALIGN_END,
               UK_ALIGN_STRETCH } uk_alignment_t;
/* Main-axis placement of the pixels no child claimed. */
typedef enum { UK_MAIN_START, UK_MAIN_CENTER, UK_MAIN_END,
               UK_MAIN_SPACE_BETWEEN } uk_main_alignment_t;
/* Every combined spelling lowers to exactly one policy on each axis:
 * CLIP=(clip,clip), SCROLL_X=(scroll,clip), SCROLL_Y=(clip,scroll),
 * SCROLL_BOTH=(scroll,scroll), WRAP=(wrap,clip),
 * ELLIPSIS=(ellipsis,clip), ASSERT_FITS=(assert-fits,assert-fits). */
typedef enum { UK_OVERFLOW_CLIP, UK_OVERFLOW_SCROLL_X, UK_OVERFLOW_SCROLL_Y,
               UK_OVERFLOW_SCROLL_BOTH, UK_OVERFLOW_WRAP,
               UK_OVERFLOW_ELLIPSIS, UK_OVERFLOW_ASSERT_FITS } uk_overflow_t;
typedef enum {
    UK_AXIS_OVERFLOW_CLIP, UK_AXIS_OVERFLOW_SCROLL, UK_AXIS_OVERFLOW_WRAP,
    UK_AXIS_OVERFLOW_ELLIPSIS, UK_AXIS_OVERFLOW_ASSERT_FITS
} uk_axis_overflow_t;
uk_axis_overflow_t uk_overflow_axis_policy(uk_overflow_t overflow,
                                           int horizontal);
typedef enum { UK_IMAGE_CONTAIN, UK_IMAGE_STRETCH,
               UK_IMAGE_INTEGER_SCALE, UK_IMAGE_COVER } uk_image_fit_t;

typedef enum { UK_GRID_FIXED, UK_GRID_INTRINSIC,
               UK_GRID_FLEXIBLE } uk_grid_column_kind_t;
typedef struct { uk_grid_column_kind_t kind; int value; } uk_grid_column_t;
/* Form/grid row declaration: children fill the columns row-major. */
typedef struct {
    uk_grid_column_t columns[UK_GRID_MAX_COLUMNS]; size_t column_count;
    int column_gap, row_gap;
} uk_grid_t;

typedef struct {
    uint64_t id; uk_node_kind_t kind; int parent, first_child, next_sibling;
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
     * UK_BOUND_W/UK_BOUND_H in `max_bound` so a legitimate bound of zero is
     * distinguishable from "unbounded". */
    int max_w, max_h; unsigned max_bound;
    int pad_l, pad_t, pad_r, pad_b, gap;
    int mar_l, mar_t, mar_r, mar_b;
    unsigned flex;
    uk_alignment_t align, align_h, align_v; uk_main_alignment_t main_align;
    uk_overflow_t overflow;
    unsigned focusable, hidden;
    /* 1-based side-table handles; 0 means the node declares none. */
    uint16_t grid, scroll, overlay;
    /* Earlier graphic sibling's fitted page; placement is resolved by C. */
    uint64_t fitted_anchor;
    int fitted_y, fitted_right;
    int image_w, image_h, image_max_scale; uk_image_fit_t image_fit;
    int corner_radius;
    uk_alignment_t text_align;
    /* Arrange output retained for source compatibility. New paint/input/export
     * code reads the immutable snapshot published by uk_arrange(). */
    int x, y, w, h;
    int clip_x, clip_y, clip_w, clip_h;
    unsigned clipped;
    unsigned text_truncated;
    unsigned text_bytes, text_ellipsis;
    int image_scale;
    uint16_t owner;
    unsigned desktop;
} uk_node_t;

typedef struct {
    uint64_t id;
    uk_rect_t rect;
    uk_rect_t clip;
    int text_x, text_y, image_scale;
    uk_rect_t image_rect, image_clip;
    int corner_radius;
    uk_rect_t scroll_thumb;
    int content_w, content_h;
    int viewport_w, viewport_h;
    unsigned visible;
    unsigned clipped;
    unsigned text_truncated;
    /* C-measured UTF-8 prefix and optional U+2026; painters never re-fit. */
    unsigned text_bytes, text_ellipsis;
    int text_flow_width;
    uk_overflow_t overflow;
    unsigned desktop;
} uk_layout_node_t;

typedef struct {
    uint64_t id, parent_id, invoker_id;
    uint64_t owner_generation, surface_id;
    size_t node;
    uk_overlay_mode_t mode;
    unsigned depth;
} uk_overlay_layer_t;

typedef struct {
    uint64_t generation;
    size_t root;
    size_t node_count;
    uk_rect_t bounds;
    uk_rect_t desktop;
    /* One bounded authority: base paint first, then overlay paths in z-order.
     * Input/focus use the last non-tooltip layer from this same hierarchy. */
    size_t paint_count;
    size_t paint_order[UK_MAX_NODES];
    size_t overlay_count;
    uk_overlay_layer_t overlay_layers[UK_MAX_OVERLAYS];
    uk_layout_node_t nodes[UK_MAX_NODES];
} uk_layout_snapshot_t;

#define UK_NODE_DIRTY_CAP 64u
typedef enum {
    UK_NODE_DIRTY_DECLARATION = 1u << 0,
    UK_NODE_DIRTY_MEASURE = 1u << 1,
    UK_NODE_DIRTY_ARRANGE = 1u << 2,
    UK_NODE_DIRTY_PAINT = 1u << 3,
    UK_NODE_DIRTY_ALL = (1u << 4) - 1u
} uk_node_dirty_t;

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
    uk_rect_t arranged_rect;
    uk_rect_t arranged_clip;
    unsigned dirty;
} uk_node_dependency_t;

typedef struct {
    size_t nodes[UK_NODE_DIRTY_CAP];
    size_t count;
    unsigned full;
} uk_node_dirty_set_t;

typedef struct {
    uint64_t changed_nodes;
    uint64_t measure_visits;
    uint64_t arrange_visits;
    uint64_t metadata_copies;
    uint64_t structural_remaps;
} uk_node_work_t;

typedef struct {
    uk_package_t packages[UK_MAX_PACKAGES];
    uk_window_kind_t kinds[UK_MAX_KINDS]; size_t kind_count;
    uk_window_t windows[UK_MAX_WINDOWS]; size_t window_count;
    uk_node_t nodes[UK_MAX_NODES]; size_t node_count;
    uk_node_dependency_t node_dependencies[UK_MAX_NODES];
    uk_node_dirty_set_t node_dirty;
    uk_node_work_t node_work;
    uint64_t node_revision;
    unsigned tracked_mutations;
    uk_rect_t old_footprint;
    unsigned old_footprint_valid;
    unsigned old_footprint_full;
    uk_grid_t grids[UK_MAX_GRIDS]; size_t grid_count;
    uk_scroll_t scrolls[UK_MAX_SCROLLS]; size_t scroll_count;
    uk_overlay_t overlays[UK_MAX_OVERLAYS]; size_t overlay_count;
    uint64_t next_generation, next_window_id;
    unsigned recovery_shell_operable;
    /* 1-based focused node index; 0 means nothing is focused. */
    size_t focus_node;
    uk_measure_text_fn measure_text;
    void *measure_text_ud;
    uk_measure_text_prefix_fn measure_text_prefix;
    /* Optional contained-host checkpoint. Arrangement remains serialized;
     * callback returns nonzero to reject without publishing a snapshot. */
    int (*work_check)(void *userdata);
    void *work_userdata;
    uk_layout_snapshot_t layout_snapshot;
    uk_rect_t desktop_bounds;
} uk_kernel_t;

void uk_kernel_init(uk_kernel_t *k);
/* #763 diagnostic: installs a host callback sampled at uk_measure_text_leaf
 * (the deepest named compose level) to record the C-stack high-water mark.
 * NULL (the default) disables sampling; the rmgui boundary module relies on
 * that default. */
void uk_kernel_set_stack_sample_hook(void (*fn)(void));
/* Installs the host's allocation-free text metrics seam. Passing NULL restores
 * legacy preferred-size-only leaf measurement. */
void uk_kernel_set_text_measure(uk_kernel_t *k, uk_measure_text_fn callback,
                                void *ud);
/* Optional trusted exact-prefix provider for the same measurement context. */
void uk_kernel_set_text_prefix_measure(
    uk_kernel_t *k, uk_measure_text_prefix_fn callback);
uk_quota_t uk_low_quota(void);
int uk_package_load(uk_kernel_t *k, const uk_manifest_t *manifest, size_t *slot);
int uk_package_reload(uk_kernel_t *k, size_t old_slot,
                      const uk_manifest_t *manifest, size_t *new_slot);
int uk_package_unload(uk_kernel_t *k, size_t slot);
/* Package preference boundary. Disable immediately stops admission and
 * closes every window of the provider generation with recovery set. Enable
 * validates and stages the complete replacement manifest before atomically
 * publishing a new generation in the same slot; failure leaves the disabled
 * generation untouched. The host can therefore create a replacement package
 * instance first, call uk_package_enable(), then destroy/swap provider
 * storage only after success. */
int uk_package_disable(uk_kernel_t *k, size_t slot);
/* Fail-stop the package, including retained input and runtime authority. */
int uk_package_fault(uk_kernel_t *k, size_t slot);
int uk_package_enable(uk_kernel_t *k, size_t slot,
                      const uk_manifest_t *replacement);
int uk_package_is_enabled(const uk_kernel_t *k, size_t slot);
int uk_window_kind_is_enabled(const uk_kernel_t *k, const char *kind_id);
int uk_charge(uk_kernel_t *k, size_t slot, uk_quota_t delta);
/* Starts one provider frame.  Instructions are a per-frame budget; all
 * remaining quota dimensions are generation-lifetime retained resources. */
int uk_frame_begin(uk_kernel_t *k, size_t slot);
/*
 * Trusted retained mutation. Structural links and derived geometry in `node`
 * must match the live record and are never assigned. `content_revision`
 * identifies the exact borrowed text bytes; zero is the conservative legacy
 * value. Equal declarations and equal content revisions are a no-op.
 */
int uk_node_update(uk_kernel_t *k, size_t package_slot, size_t index,
                   const uk_node_t *node, uint64_t content_revision);
/*
 * Replace `remove_count` children at `offset` with existing node indices.
 * Inserted nodes are detached from their former parents atomically. The
 * complete proposed graph is validated before the live graph changes.
 */
int uk_node_children_splice(uk_kernel_t *k, size_t package_slot,
                            size_t parent, size_t offset,
                            size_t remove_count, const size_t *insert,
                            size_t insert_count);
/* Remove `index` and its complete subtree, compacting and remapping the arena. */
int uk_node_remove(uk_kernel_t *k, size_t package_slot, size_t index);
/* Resource/style producers invalidate an exact referencing node revision. */
int uk_node_invalidate(uk_kernel_t *k, size_t package_slot, size_t index,
                       unsigned dirty, uint64_t resource_revision);
/* Clear one completed class only if the captured dependency revision matches. */
int uk_node_acknowledge(uk_kernel_t *k, size_t index, unsigned dirty,
                        uint64_t revision);
const uk_node_dependency_t *
uk_node_dependency(const uk_kernel_t *k, size_t index);
const uk_node_dirty_set_t *uk_node_dirty_set(const uk_kernel_t *k);
uk_node_work_t uk_node_work(const uk_kernel_t *k);
void uk_node_work_reset(uk_kernel_t *k);
int uk_window_create(uk_kernel_t *k, const char *kind_id, uk_window_t **out);
/* Closes one retained window and refunds its provider's window quota.
 * The pointer is valid only for this kernel and becomes dead on success;
 * a later create may reuse its storage. */
int uk_window_close(uk_kernel_t *k, uk_window_t *window);
int uk_node_add(uk_kernel_t *k, size_t package_slot, const uk_node_t *node,
                size_t *index);
/* Drop `slot`'s arena (nodes, grid and overlay declarations, focus) and refund
 * its retained-node charge so the next frame can rebuild the whole tree.
 * Retained scroll offsets survive, keyed by their declared state key. Fails
 * while another package owns nodes in the same arena. */
int uk_nodes_reset(uk_kernel_t *k, size_t slot);
int uk_grid_declare(uk_kernel_t *k, const uk_grid_t *grid, uint16_t *handle);
/* Returns the retained viewport for `state_key`, reusing (and preserving the
 * offsets of) an earlier declaration with the same key. */
int uk_scroll_declare(uk_kernel_t *k, uint64_t state_key,
                      const uk_scroll_t *declaration, uint16_t *handle);
uk_scroll_t *uk_scroll_state(uk_kernel_t *k, uint16_t handle);
/* Wheel/keyboard scrolling; offsets are clamped against the last arrangement. */
int uk_scroll_by(uk_kernel_t *k, uint16_t handle, int dx, int dy);
/* Scrollbar hit-testing: a press inside an arranged track centers the thumb on
 * the pointer and returns 1; a press elsewhere returns 0. */
int uk_scroll_pointer(uk_kernel_t *k, size_t node_index, int x, int y);
int uk_overlay_declare(uk_kernel_t *k, const uk_overlay_t *overlay,
                       uint16_t *handle);
/* Deterministic intrinsic measurement under an integer parent constraint. */
int uk_measure(uk_kernel_t *k, size_t index, int avail_w, int avail_h,
               int *out_w, int *out_h);
int uk_arrange(uk_kernel_t *k, size_t root, int x, int y, int w, int h);
/* Successful arrangements atomically publish one immutable generation.
 * Failed arrangements leave both the prior snapshot and legacy node geometry
 * untouched. Returned pointers remain valid until the next successful
 * uk_arrange() on this kernel. */
const uk_layout_snapshot_t *uk_layout_snapshot(const uk_kernel_t *k);
const uk_layout_node_t *uk_layout_snapshot_node(const uk_kernel_t *k,
                                                size_t index);
const uk_layout_node_t *uk_layout_snapshot_find(const uk_kernel_t *k,
                                                uint64_t id);
/* Pixel-center rounded contour shared by paint and semantic hit testing. */
int uk_rounded_contains(uk_rect_t rect, int radius, int x, int y);
int uk_layout_contains(const uk_layout_node_t *node, int x, int y);
/* Shared focus-router view over either a trusted retained tree or an authored
 * presented tree. The router owns eligibility, overlay scope and declaration
 * order; adapters only describe links and widget state. */
typedef struct {
    uint64_t id;
    int parent, first_child, next_sibling;
    unsigned focusable, hidden, scope_boundary;
} uk_focus_router_node_t;
typedef int (*uk_focus_router_describe_fn)(
    const void *tree, size_t index, uk_focus_router_node_t *node);
typedef struct {
    const uk_layout_snapshot_t *snapshot;
    const void *tree;
    size_t root, node_count;
    uk_focus_router_describe_fn describe;
} uk_focus_router_t;
int uk_focus_router_eligible(const uk_focus_router_t *router, size_t index);
int uk_focus_router_move(const uk_focus_router_t *router, uint64_t current,
                         int direction, size_t *out_index);
/* One keyboard-activation policy shared by trusted and authored widgets.
 * Text inputs deliberately never activate here: Enter submits through their
 * edit contract, while Space remains text. */
typedef enum {
    UK_FOCUS_ACTIVATE_NONE,
    UK_FOCUS_ACTIVATE_BUTTON,
    UK_FOCUS_ACTIVATE_CHECKBOX,
    UK_FOCUS_ACTIVATE_DROPDOWN,
    UK_FOCUS_ACTIVATE_LIST
} uk_focus_activation_kind_t;
int uk_focus_key_activates(uk_focus_activation_kind_t kind,
                           int enter, int space);


const uk_node_t *uk_hit_test(const uk_kernel_t *k, size_t root, int x, int y);
/* Frontmost input/focus layer. Tooltips are deliberately transparent. */
const uk_overlay_layer_t *uk_overlay_front(
    const uk_layout_snapshot_t *snapshot);
/* Retained-tree adapter for the shared focus router. Traversal preserves
 * declaration order inside the hierarchy's current frontmost input scope. */
int uk_focus_traverse(uk_kernel_t *k, size_t root, int direction,
                      size_t *out_index);
size_t uk_focus_node(const uk_kernel_t *k);
int uk_focus_set(uk_kernel_t *k, size_t index);
const uk_node_t *uk_node_get(const uk_kernel_t *k, size_t index);
const uk_node_t *uk_node_find(const uk_kernel_t *k, uint64_t id);

#endif
