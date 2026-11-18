/* layout.h — the retained layout kernel: a caller-owned tree of declared
 * nodes, incremental measure/arrange over it, and the published immutable
 * snapshot that painters, hit testing and focus read.
 *
 * Threading: a kernel object is single-threaded and non-reentrant. No
 * function may be called on a kernel from another thread, or from inside the
 * kernel's own text-measure callback, while any call on that kernel is in
 * progress. Distinct kernel objects share no state and may be used
 * concurrently.
 *
 * Storage: the small kernel borrows caller-owned arrays and never allocates.
 * Callers mutate declarations through the functions below. After successful
 * arrangement, damage[0..damage_count) are device-pixel repaint regions;
 * damage_collapsed reports union collapse on capacity overflow. Repaint
 * each region by replaying the complete scene clipped to that region,
 * including its background. Other kernel members are private. */
#ifndef RMGUI_LAYOUT_H
#define RMGUI_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

#include "geom.h"
#include "mask.h"
#include "layer.h"
#include "scroll.h"
#include "text.h"
#include "a11y_types.h"

struct rmgui_font_metrics;

/* Base pixel gap between an anchored overlay and its anchor edge, scaled
 * by the kernel's geometry percent (see rmgui_layout_place_t). */
#define RMGUI_LAYOUT_OVERLAY_GAP 4

/* A TOOLTIP layer paints but takes neither input nor focus. The frontmost
 * POPUP or MODAL layer is the scope of hit testing and focus traversal.
 * A MODELESS layer paints above the root tree and shares input and focus
 * with it: while no POPUP or MODAL layer is published, hit testing tries the
 * MODELESS layers frontmost first and then the root, focus traversal from the
 * published root visits the root's tree and then each MODELESS layer's tree
 * in z-order, and rmgui_focus_set accepts a node inside one. A MODELESS
 * layer takes part only when every overlay between it and the published
 * root is MODELESS too. */
typedef enum { RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP, RMGUI_LAYOUT_OVERLAY_MODE_POPUP,
               RMGUI_LAYOUT_OVERLAY_MODE_MODAL,
               RMGUI_LAYOUT_OVERLAY_MODE_MODELESS } rmgui_layout_overlay_mode_t;
/* Where an anchored overlay goes relative to its anchor's arranged rect.
 * BELOW, ABOVE, AFTER and BEFORE put the overlay RMGUI_LAYOUT_OVERLAY_GAP
 * pixels off the named anchor edge on the placement axis (BELOW and ABOVE
 * align left edges, AFTER and BEFORE top edges); an overlay that would then
 * leave the layer flips to the opposite edge, the same gap off it. The final
 * clamp into the layer reduces the gap only when the layer lacks the room.
 * AT_POINTER places the overlay's top-left at (pointer_x, pointer_y), and an
 * overlay without an anchor keeps its own alignment; neither has a gap.
 * CORNER_AT_POINTER puts a corner of the overlay at (pointer_x, pointer_y),
 * chosen per axis: the overlay extends right of and below the pointer when
 * it fits between the pointer and the layer's right (bottom) edge, else left
 * of (above) it when it fits between the layer's left (top) edge and the
 * pointer; only an axis with room on neither side is clamped into the
 * layer. It ignores the anchor and has no gap. */
typedef enum { RMGUI_LAYOUT_PLACE_BELOW, RMGUI_LAYOUT_PLACE_ABOVE, RMGUI_LAYOUT_PLACE_AFTER,
               RMGUI_LAYOUT_PLACE_BEFORE, RMGUI_LAYOUT_PLACE_AT_POINTER,
               RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER } rmgui_layout_place_t;
/* An overlay declaration, attached to one child of a LAYER node through
 * rmgui_layout_node_t.overlay. anchor_id 0 keeps the child inside the layer
 * box under its own alignment; a non-zero anchor_id names an already-added
 * node against whose arranged rect the child is placed (flipping to the
 * opposite edge when it would leave the layer) and then clamped into the
 * layer. `id` is the published layer id; 0 publishes the node's id.
 * pointer_x/pointer_y are layer-space pixels, read only by AT_POINTER and
 * CORNER_AT_POINTER. */
typedef struct {
    uint64_t id, anchor_id;
    rmgui_layout_overlay_mode_t mode;
    rmgui_layout_place_t placement;
    int pointer_x, pointer_y;
} rmgui_layout_overlay_t;

/* Node vocabulary. VBOX, HBOX, GRID, LAYER and SCROLL (exactly one child)
 * are containers; every other kind is a leaf that refuses children. FIXED
 * and SPACER take their declared size; TEXT, BUTTON and SELECTABLE measure
 * their text through the kernel's text-measure callback. */
typedef enum { RMGUI_LAYOUT_NODE_KIND_FIXED, RMGUI_LAYOUT_NODE_KIND_VBOX, RMGUI_LAYOUT_NODE_KIND_HBOX, RMGUI_LAYOUT_NODE_KIND_GRID,
               RMGUI_LAYOUT_NODE_KIND_SCROLL, RMGUI_LAYOUT_NODE_KIND_LAYER, RMGUI_LAYOUT_NODE_KIND_TEXT, RMGUI_LAYOUT_NODE_KIND_IMAGE,
               RMGUI_LAYOUT_NODE_KIND_BUTTON, RMGUI_LAYOUT_NODE_KIND_SELECTABLE, RMGUI_LAYOUT_NODE_KIND_SPACER, RMGUI_LAYOUT_NODE_KIND_GRAPHIC,
               RMGUI_LAYOUT_NODE_KIND_COUNT } rmgui_layout_node_kind_t;
/* Per-axis maximum-constraint selectors for rmgui_layout_node_t.max_bound. */
#define RMGUI_LAYOUT_BOUND_W 1u
#define RMGUI_LAYOUT_BOUND_H 2u
/* `align` is how a box or grid places its own children on the cross axis.
 * `align_h`/`align_v` are how a LAYER child places itself inside the layer
 * box. */
typedef enum { RMGUI_LAYOUT_ALIGN_START, RMGUI_LAYOUT_ALIGN_CENTER, RMGUI_LAYOUT_ALIGN_END,
               RMGUI_LAYOUT_ALIGN_STRETCH } rmgui_layout_align_t;
/* Main-axis placement of the pixels no child claimed. HBOX WRAP applies
 * this independently to each row, after margins and the declared gap:
 * START leaves the remainder at the end; CENTER puts floor(remainder / 2)
 * before the row; END puts it all before the row. SPACE_BETWEEN adds it to
 * the gaps, with indivisible pixels going to earlier gaps, so a row with
 * at least two children reaches both content edges. A single-child row
 * stays at the start for SPACE_BETWEEN. Wrapping preserves measured child
 * outer widths (including margins, clamped to the content width), without
 * flex grow/shrink; cross alignment remains relative to each row's height. */
typedef enum { RMGUI_LAYOUT_MAIN_ALIGN_START, RMGUI_LAYOUT_MAIN_ALIGN_CENTER, RMGUI_LAYOUT_MAIN_ALIGN_END,
               RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN } rmgui_layout_main_align_t;
/* Every combined spelling lowers to exactly one policy on each axis (x, y):
 * CLIP=(clip,clip), SCROLL_X=(scroll,clip), SCROLL_Y=(clip,scroll),
 * SCROLL_BOTH=(scroll,scroll), WRAP=(wrap,clip), ELLIPSIS=(ellipsis,clip),
 * ASSERT_FITS=(assert-fits,assert-fits). A scrolling axis reserves
 * RMGUI_SCROLL_BAR_WIDTH on the other axis; ASSERT_FITS refuses the
 * arrangement when the node's measurement exceeds its arranged box. A
 * SCROLL node's child is measured at its natural extent on each axis its
 * scroll state scrolls (no wrapping, flexible space at its basis) and within
 * the viewport on any other axis, and is arranged at the larger of that
 * extent and the viewport. */
typedef enum { RMGUI_LAYOUT_OVERFLOW_CLIP, RMGUI_LAYOUT_OVERFLOW_SCROLL_X, RMGUI_LAYOUT_OVERFLOW_SCROLL_Y,
               RMGUI_LAYOUT_OVERFLOW_SCROLL_BOTH, RMGUI_LAYOUT_OVERFLOW_WRAP,
               RMGUI_LAYOUT_OVERFLOW_ELLIPSIS, RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS } rmgui_layout_overflow_t;
/* How an IMAGE's artwork fills its content box: CONTAIN fits the whole
 * image, COVER fills the box (the clip hides the excess), STRETCH ignores the
 * aspect, INTEGER_SCALE uses the largest whole-number scale that fits. */
typedef enum { RMGUI_LAYOUT_IMAGE_FIT_CONTAIN, RMGUI_LAYOUT_IMAGE_FIT_STRETCH,
               RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE, RMGUI_LAYOUT_IMAGE_FIT_COVER } rmgui_layout_image_fit_t;

/* Width policy of one grid column (see rmgui_layout_grid_column_t). */
typedef enum { RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED, RMGUI_LAYOUT_GRID_COLUMN_KIND_INTRINSIC,
               RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE } rmgui_layout_grid_column_kind_t;
/* FIXED: nonnegative pixels. INTRINSIC: widest cell. FLEXIBLE: a
 * nonnegative weight (0 counts as 1). Column storage is borrowed and must
 * remain immutable until reset. */
typedef struct { rmgui_layout_grid_column_kind_t kind; int value; } rmgui_layout_grid_column_t;
/* Grid declaration: children fill the borrowed columns row-major. */
typedef struct {
    const rmgui_layout_grid_column_t *columns; size_t column_count;
    int column_gap, row_gap;
} rmgui_layout_grid_t;

/* Optional visual effect for an arranged node. Zero-initialized means
 * identity, no shadow and ordinary sibling order. `raise` reorders its
 * whole subtree even when `enabled` is 0. When enabled, transform and
 * shadow must satisfy layer constraints at the kernel's scale. The shadow
 * follows the node's own corner_radius: every snapshot shadow radius is
 * that clamped radius whatever was declared, so a node is rounded, hit
 * and shadowed by one number. Visual geometry never changes layout or hit
 * testing. */
typedef struct {
    uint8_t enabled, raise;
    rmgui_layer_transform_t transform;
    rmgui_layer_shadow_t shadow;
} rmgui_layout_visual_t;

/* One node's declaration, copied by rmgui_layout_add_* / rmgui_layout_update.
 * Pixel fields are framebuffer pixels supplied by the caller unchanged;
 * geometry scale affects kernel-owned gutters and anchored overlay gaps.
 * Padding, gap and margins lie in [INT16_MIN, INT16_MAX]; font_px and
 * image_max_scale in [0, INT16_MAX]; sizes and image dimensions are
 * non-negative. */
typedef struct {
    /* Nonzero and unique among the kernel's nodes. */
    uint64_t id;
    rmgui_layout_node_kind_t kind;
    /* 0 on an axis requests the intrinsic measurement for that axis. */
    int preferred_w, preferred_h;
    int min_w, min_h;
    /* Borrowed NUL-terminated text, read until replaced or reset.
     * `font_px` is passed unchanged to the text callback. */
    const char *text;
    /* Optional userdata for every text measurement, including wrapped text,
     * ellipsis and scratch prefixes. NULL selects the kernel's userdata.
     * Borrowed: keep its storage alive until replaced or the node is reset,
     * and until snapshots measured with it are no longer consumed. Except
     * for provider-owned caches it must stay immutable. Changing the pointer
     * invalidates this node and ancestor measurements. */
    const void *text_measure_userdata;
    /* Optional retained paragraph breaks. Both arrays have
     * text_line_capacity elements, are disjoint from each other and every
     * other node's arrays, and remain borrowed until all snapshots using
     * them expire. Leave both NULL and capacity 0 for legacy measurement.
     * With storage, wrapping uses the shared text line breaker and the
     * installed prefix provider. Exhaustion fails arrangement, never
     * truncates text. Two arrays preserve the published generation on a
     * failed arrangement. The host must not modify them while borrowed. */
    rmgui_text_line_t *text_lines[2];
    size_t text_line_capacity;
    /* Optional additional hit shape, stretched over the arranged rect.
     * NULL preserves rounded-rect hits. Borrowed, never copied: the mask
     * must remain allocated and unmodified and outlive every snapshot
     * generation queried, including generations preceding an update. */
    const rmgui_mask_t *shape;
    int font_px;
    /* Upper bounds, enabled per axis by RMGUI_LAYOUT_BOUND_W/_H in
     * `max_bound`. For BUTTON they bound the content box (padding and any
     * scrollbar reserve are added outside); for every other kind the outer
     * box. INTEGER_SCALE images read them as a scale cap only. */
    int max_w, max_h; unsigned max_bound;
    int pad_l, pad_t, pad_r, pad_b, gap;
    int mar_l, mar_t, mar_r, mar_b;
    /* Box main-axis grow/shrink weight; ignored by HBOX WRAP.
     * Arithmetic uses 64-bit intermediates. */
    uint32_t flex;
    rmgui_layout_align_t align, align_h, align_v; rmgui_layout_main_align_t main_align;
    rmgui_layout_overflow_t overflow;
    unsigned focusable, hidden;
    /* 1-based handles from rmgui_layout_grid_declare / _scroll_declare /
     * _overlay_declare; 0 declares none. GRID requires `grid`; only SCROLL
     * may carry `scroll`; `overlay` requires a LAYER parent. A scroll or
     * overlay handle binds to at most one node per reset. */
    uint32_t grid, scroll, overlay;
    /* Nonzero: id of an earlier GRAPHIC sibling under a LAYER parent; the
     * node is placed against that graphic's fitted artwork rect, its top at
     * fitted_y/1000 of the artwork height (0..1000) and its right edge
     * fitted_right pixels (0..256) inside the artwork's right edge. */
    uint64_t fitted_anchor;
    int fitted_y, fitted_right;
    int image_w, image_h, image_max_scale; rmgui_layout_image_fit_t image_fit;
    /* Clamped to [0, 64] and to half the arranged extent. */
    int corner_radius;
    rmgui_layout_align_t text_align;
    rmgui_layout_visual_t visual;
    /* Optional borrowed semantic declaration, copied into caller-owned
     * snapshot record storage on arrange. See rmgui_layout_set_a11y. */
    const rmgui_a11y_record_t *a11y;
} rmgui_layout_node_t;

/* Tree links of one node; -1 where there is none. */
typedef struct { int parent, first_child, next_sibling; } rmgui_layout_links_t;

/* One published node. Every field describes the latest successful
 * arrangement. A node that was not arranged (a hidden child, under a hidden
 * ancestor, or outside the arranged root) publishes only its id, with
 * visible 0 and every other field zero. An explicitly arranged hidden root
 * retains its geometry but has visible 0; its descendants are not arranged. */
typedef struct {
    uint64_t id;
    /* Borrowed additional hit shape, stretched over rect; NULL means none. */
    const rmgui_mask_t *shape;
    rmgui_rect_t rect;
    rmgui_rect_t clip;
    /* Bounds that painting through visual may cover; no extra clipping to
     * the node's arranged rect. Zero for nodes not arranged or hidden. */
    rmgui_rect_t visual_bounds;
    /* IMAGE/GRAPHIC only: where the artwork lands and its clip. */
    rmgui_rect_t image_rect, image_clip;
    /* Text origin: the content box's left edge (offset by text_align) and top. */
    int text_x, text_y;
    int content_w, content_h;
    int viewport_w, viewport_h;
    int image_scale;
    /* Wrap-mode text leaves: the width the kernel wrapped the text at; 0
     * otherwise. */
    int flow_w;
    /* Retained lines, or NULL without storage or a positive wrapping width;
     * valid for this snapshot's lifetime. When non-NULL, text_w/text_h are
     * the wrapped content extent, excluding padding and independent of
     * clipping/preferred node size. */
    const rmgui_text_line_t *text_lines;
    size_t text_line_count;
    int text_w, text_h;
    /* Optional single-owner shaping cache borrowed from the built-in font
     * metrics measure provider. Paragraph painting mutates this cache; it
     * must remain alive through painting every snapshot that borrows it. */
    struct rmgui_font_metrics *text_metrics;
    /* Ellipsis text leaves: the fitted UTF-8 prefix length and whether
     * U+2026 follows it. Painters never re-fit. */
    size_t text_bytes;
    uint8_t text_ellipsis, text_truncated;
    /* 1 when the node is not hidden and rect meets clip. */
    uint8_t visible;
    /* 1 when rect extends outside clip. */
    uint8_t clipped;
    uint8_t corner_radius;
    uint8_t overflow; /* rmgui_layout_overflow_t */
    rmgui_layout_visual_t visual;
    /* Published tree parent index, or -1 for the arranged root. */
    int32_t parent;
    /* NULL for unannotated/hidden nodes; immutable for snapshot lifetime. */
    const rmgui_a11y_record_t *a11y;
} rmgui_layout_snapshot_node_t;

/* One published overlay: `node` is its index, `parent_id` the id of the
 * overlay that contains its anchor (0 for none), `depth` its nesting depth. */
typedef struct {
    uint64_t id, parent_id, invoker_id;
    uint32_t node;
    uint32_t depth;
    rmgui_layout_overlay_mode_t mode;
} rmgui_layout_overlay_layer_t;

/* One arrangement generation. paint_order lists visible node indices: the
 * root's tree first, then each overlay's tree in z-order. A node precedes
 * its descendants; raised sibling subtrees follow ordinary siblings within
 * the same scope. This does not change input priority. */
typedef struct {
    uint64_t generation;
    size_t root;
    size_t node_count;
    rmgui_rect_t bounds;
    size_t paint_count;
    uint32_t *paint_order;
    size_t overlay_count;
    rmgui_layout_overlay_layer_t *overlay_layers;
    rmgui_layout_snapshot_node_t *nodes;
} rmgui_layout_snapshot_t;

/* ---- private representation (members of rmgui_layout_t) ----------------- */

typedef struct {
    uint64_t id;
    const char *text;
    const void *text_measure_userdata;
    const rmgui_mask_t *shape;
    const rmgui_a11y_record_t *a11y;
    rmgui_text_line_t *text_lines[2];
    size_t text_line_capacity, text_line_count;
    int text_flow_w, text_w, text_h;
    uint8_t text_flow_valid, text_flow_bank;
    int32_t preferred_w, preferred_h, min_w, min_h, max_w, max_h;
    int32_t image_w, image_h;
    int32_t measure_avail_w, measure_avail_h, measured_w, measured_h;
    int16_t pad_l, pad_t, pad_r, pad_b, gap, mar_l, mar_t, mar_r, mar_b;
    int16_t font_px, image_max_scale, fitted_y, fitted_right;
    int32_t parent, first_child, last_child, next_sibling, fitted;
    int32_t dirty_first, dirty_next;
    uint32_t flex, grid, scroll, overlay;
    rmgui_layout_visual_t visual;
    uint8_t kind, align, align_h, align_v, main_align, overflow, image_fit;
    uint8_t text_align, max_bound, corner_radius;
    uint32_t depth, child_count;
    uint8_t flags, dirty;
} rmgui_layout_entry_t;

typedef struct {
    int32_t node;
    uint8_t live;
    uint8_t axes, scrollbar;
    int offset_x, offset_y;
} rmgui_layout_scroll_bind_t;

typedef struct { int32_t node, anchor; } rmgui_layout_overlay_bind_t;

/* Caller-owned, disjoint arrays, borrowed for the kernel's lifetime.
 * Each snapshot needs node_capacity nodes and paint indices, and
 * overlay_capacity overlay layers. id_index needs 2 * node_capacity slots;
 * changed needs node_capacity slots for incremental snapshot publication.
 * Capacities cannot exceed INT32_MAX; zero capacities permit NULL arrays.
 * Work uses one slot per active measurement/arrangement frame, two slots
 * per child in each active box, column_count + child_count per active grid,
 * and three slots per active paint-order frame. Exhaustion refuses a pass
 * without replacing the published snapshot; declaration depth must fit work.
 * Text scratch must fit the longest fallback prefix plus its terminator.
 * Damage capacity must be at least one; overflow publishes its union in
 * damage[0] and sets damage_collapsed. No kernel operation allocates. */
typedef struct {
    rmgui_layout_entry_t *nodes; size_t node_capacity;
    uint32_t *id_index;
    uint32_t *changed;
    rmgui_layout_grid_t *grids; size_t grid_capacity;
    rmgui_scroll_t *scrolls;
    rmgui_layout_scroll_bind_t *scroll_binds; size_t scroll_capacity;
    rmgui_layout_overlay_t *overlays;
    rmgui_layout_overlay_bind_t *overlay_binds; size_t overlay_capacity;
    rmgui_layout_snapshot_t snapshots[2];
    int *work; size_t work_capacity;
    char *text_scratch; size_t text_scratch_capacity;
    rmgui_rect_t *damage; size_t damage_capacity;
    /* Optional independent banks, each node_capacity records. NULL/NULL
     * disables semantic attachment without changing other layout behavior.
     * Arrays must be disjoint and outlive the kernel and its snapshots. */
    rmgui_a11y_record_t *a11y_records[2];
} rmgui_layout_storage_t;

/* Declares static or automatic caller storage; counts are constant
 * expressions. Use &name.storage with rmgui_layout_init. Zero-sized record
 * classes reserve one unused C array element but expose zero capacity. */
#define RMGUI_LAYOUT_STORAGE(name, N, G, S, O, W, T, D) \
    struct { \
        rmgui_layout_entry_t nodes[(N) ? (N) : 1]; \
        uint32_t ids[2 * ((N) ? (N) : 1)]; \
        uint32_t changed[(N) ? (N) : 1]; \
        rmgui_layout_grid_t grids[(G) ? (G) : 1]; \
        rmgui_scroll_t scrolls[(S) ? (S) : 1]; \
        rmgui_layout_scroll_bind_t scroll_binds[(S) ? (S) : 1]; \
        rmgui_layout_overlay_t overlays[(O) ? (O) : 1]; \
        rmgui_layout_overlay_bind_t overlay_binds[(O) ? (O) : 1]; \
        rmgui_layout_snapshot_node_t snapshots[2][(N) ? (N) : 1]; \
        uint32_t paint[2][(N) ? (N) : 1]; \
        rmgui_layout_overlay_layer_t layers[2][(O) ? (O) : 1]; \
        int work[(W) ? (W) : 1]; char text[(T) ? (T) : 1]; \
        rmgui_rect_t damage[(D) ? (D) : 1]; \
        rmgui_layout_storage_t storage; \
    } name = { .storage = { \
        .nodes = name.nodes, .node_capacity = (N), .id_index = name.ids, \
        .changed = name.changed, \
        .grids = name.grids, .grid_capacity = (G), \
        .scrolls = name.scrolls, .scroll_binds = name.scroll_binds, .scroll_capacity = (S), \
        .overlays = name.overlays, .overlay_binds = name.overlay_binds, .overlay_capacity = (O), \
        .snapshots = { \
            { .nodes = name.snapshots[0], .paint_order = name.paint[0], .overlay_layers = name.layers[0] }, \
            { .nodes = name.snapshots[1], .paint_order = name.paint[1], .overlay_layers = name.layers[1] } }, \
        .work = name.work, .work_capacity = (W), \
        .text_scratch = name.text, .text_scratch_capacity = (T), \
        .damage = name.damage, .damage_capacity = (D) } }

typedef struct rmgui_layout {
    rmgui_layout_entry_t *nodes;
    size_t node_count, node_capacity;
    uint32_t *id_index;
    uint32_t *changed;
    size_t changed_count;
    unsigned full_sync, order_dirty;
    rmgui_layout_grid_t *grids;
    size_t grid_count, grid_capacity;
    rmgui_scroll_t *scrolls;
    rmgui_layout_scroll_bind_t *scroll_binds;
    size_t scroll_count, scroll_capacity;
    rmgui_layout_overlay_t *overlays;
    rmgui_layout_overlay_bind_t *overlay_binds;
    size_t overlay_count, overlay_capacity;
    size_t focus_node;
    int scale_percent;
    rmgui_text_measure_fn measure_text;
    rmgui_text_prefix_fn measure_prefix;
    const void *measure_text_ud;
    unsigned front;
    rmgui_layout_snapshot_t snapshots[2];
    char *text_scratch;
    size_t text_scratch_capacity;
    int *work;
    size_t work_capacity, work_used;
    rmgui_rect_t *damage;
    size_t damage_capacity, damage_count;
    unsigned damage_collapsed;
    rmgui_a11y_record_t *a11y_records[2];
} rmgui_layout_t;

/* ---- lifecycle ----------------------------------------------------------- */

/* Borrows storage and empties k; geometry scale starts at 100 percent.
 * Returns -1 for NULL, missing arrays or invalid capacities; k unchanged. */
int rmgui_layout_init(rmgui_layout_t *k, const rmgui_layout_storage_t *storage);
/* Sets geometry scale (1..400 percent); -1 for invalid input, unchanged.
 * Invalidates cached measurements/arrangement when scale changes; the
 * published snapshot remains valid until the next arrangement. */
int rmgui_layout_set_scale(rmgui_layout_t *k, int scale_percent);
/* Installs the text-measure callback TEXT, BUTTON and SELECTABLE nodes are
 * measured with (NULL: text contributes no intrinsic size) and invalidates
 * every cached measurement. The callback returns 0 with a non-negative
 * size, max_w 0 meaning unconstrained and max_w > 0 the width to wrap at;
 * any other return fails the arrangement. `ud` is the default userdata for
 * nodes whose text_measure_userdata is NULL, borrowed until the callback is
 * replaced. For the built-in font, use rmgui_font_measure_layout with the
 * rmgui_font_t the host paints with.
 * NULL `k` is ignored. */
void rmgui_layout_set_text_measure(rmgui_layout_t *k, rmgui_text_measure_fn callback,
                                   const void *ud);
/* Installs the exact-prefix provider used for retained paragraph breaks.
 * It must match the installed measure callback and userdata. NULL uses the
 * allocation-free fallback. Setting the measure callback selects the
 * built-in font prefix provider automatically for either font callback,
 * otherwise clears it. Invalidates all text measurements; NULL k ignored. */
void rmgui_layout_set_text_prefix(rmgui_layout_t *k, rmgui_text_prefix_fn prefix);
/* Drops every node, grid and overlay declaration and the focus. Scale and
 * scroll states survive; scroll states remain keyed by their state key, and
 * a key not redeclared after reset may be evicted when the table is full.
 * The published snapshot stays readable until the next arrangement.
 * NULL is ignored. */
void rmgui_layout_reset(rmgui_layout_t *k);

/* ---- declaration ----------------------------------------------------------- */

/* Adds `node` as a new root (depth 0). On 0, *index (if non-NULL) is its
 * index, which is also its snapshot index. -1: invalid declaration (including
 * an enabled visual with invalid layer transform/shadow at kernel scale), id
 * in use, handle already bound, or caller storage exhausted; the
 * kernel and the current published snapshot are unchanged. */
int rmgui_layout_add_root(rmgui_layout_t *k, const rmgui_layout_node_t *node, size_t *index);
/* Adds `node` as the last child of container `parent`. Refused (-1, kernel
 * unchanged) as rmgui_layout_add_root, and when `parent` is out of range, a
 * leaf kind, a SCROLL that already has its child, or insufficient caller
 * traversal storage for the new depth. */
int rmgui_layout_add_child(rmgui_layout_t *k, size_t parent,
                           const rmgui_layout_node_t *node, size_t *index);
/* Replaces node `index`'s declaration; its id, kind, grid, scroll, overlay
 * and fitted_anchor must be unchanged. An enabled visual is validated at
 * the kernel's current scale. A non-NULL text always counts as changed, so
 * calling this is how a host reports rewritten text behind the same
 * pointer. -1: out of range or invalid; node and snapshot are unchanged. */
int rmgui_layout_update(rmgui_layout_t *k, size_t index, const rmgui_layout_node_t *node);
/* Field mutations preserve identity, links and all other declaration
 * fields. Invalid index, NULL kernel, invalid sizes/insets/visual return -1
 * without mutation. Success marks this node dirty, and invalidates only
 * its ancestor measurements when an intrinsic field changes. Text is
 * borrowed (NULL means empty) and always invalidates, including replacement
 * behind the same pointer. Hidden accepts only 0 or 1; sizes are nonnegative;
 * inset ranges and max-bound bits match the node declaration. Visual must
 * be non-NULL and obey the declaration's transform/shadow constraints. */
int rmgui_layout_set_text(rmgui_layout_t *k, size_t index, const char *text);
int rmgui_layout_set_hidden(rmgui_layout_t *k, size_t index, int hidden);
int rmgui_layout_set_preferred_size(rmgui_layout_t *k, size_t index, int w, int h);
int rmgui_layout_set_min_size(rmgui_layout_t *k, size_t index, int w, int h);
int rmgui_layout_set_max_size(rmgui_layout_t *k, size_t index, int w, int h, unsigned bound);
int rmgui_layout_set_padding(rmgui_layout_t *k, size_t index, int l, int t, int r, int b);
int rmgui_layout_set_margin(rmgui_layout_t *k, size_t index, int l, int t, int r, int b);
int rmgui_layout_set_flex(rmgui_layout_t *k, size_t index, uint32_t flex);
int rmgui_layout_set_visual(rmgui_layout_t *k, size_t index, const rmgui_layout_visual_t *visual);
/* Attach borrowed semantic metadata, or detach with NULL. Source records
 * may be rewritten behind the same pointer only immediately before calling
 * this setter. Both caller a11y banks are required for non-NULL metadata.
 * Returns -1 for invalid index/record/storage, without mutation. Success
 * invalidates only semantic publication, not measurement or pixel damage.
 * FOCUSED is published from layout focus; node focusability is also exposed.
 * Call arrange after focus changes before consuming the semantic snapshot. */
int rmgui_layout_set_a11y(rmgui_layout_t *k, size_t index,
                           const rmgui_a11y_record_t *record);
/* Copies node `index`'s current declaration into *out (corner_radius as
 * clamped). -1: out of range or NULL; *out unchanged. */
int rmgui_layout_node_get(const rmgui_layout_t *k, size_t index, rmgui_layout_node_t *out);
/* Tree links of node `index`; all -1 when `index` is out of range. */
rmgui_layout_links_t rmgui_layout_links(const rmgui_layout_t *k, size_t index);
/* 0 with *index set to the node whose id is `id`; -1 when there is none.
 * Expected constant time (hashed id index). */
int rmgui_layout_find(const rmgui_layout_t *k, uint64_t id, size_t *index);
/* Declares a grid; *handle is its 1-based handle, valid until reset. -1:
 * table full, no columns, a negative gap or column value. */
int rmgui_layout_grid_declare(rmgui_layout_t *k, const rmgui_layout_grid_t *grid, uint32_t *handle);
/* Declares keyed scroll axes, visibility, borrowed style and host DISABLED
 * state. The kernel supplies scale; existing keys retain offsets/capture.
 * Style must outlive state use and validate; other state bits are invalid.
 * Styled re-declaration invalidates bound arrangement even at the same style
 * address. *handle is 1-based until reset. Returns -1 unchanged on invalid
 * fields or a table full of keys declared since the last reset. */
int rmgui_layout_scroll_declare(rmgui_layout_t *k, uint64_t state_key,
                                const rmgui_scroll_t *declaration, uint32_t *handle);
/* The live scroll state of `handle`, or NULL. The host may drive it
 * (offsets, drag state) between arrangements; the next rmgui_layout_arrange
 * notices offset, axes or scrollbar changes, clamps the offsets and
 * re-arranges the viewport. Other fields are rewritten by arrangement. */
rmgui_scroll_t *rmgui_layout_scroll_state(rmgui_layout_t *k, uint32_t handle);
/* Declares an overlay; *handle is 1-based and valid until reset. -1: table
 * full or an invalid mode/placement. The anchor is resolved when the node
 * carrying the handle is added. */
int rmgui_layout_overlay_declare(rmgui_layout_t *k, const rmgui_layout_overlay_t *overlay,
                                 uint32_t *handle);

/* ---- arrangement and queries ----------------------------------------------- */

/* Measures and arranges the tree under `root` into `box`, re-running only
 * nodes whose declaration, scroll state, box or clip changed, and publishes
 * a new snapshot generation. When nothing changed since the last
 * publication for the same root and box it returns 0 without publishing.
 * Damage is empty on an unchanged pass; otherwise it covers previous and
 * new visual bounds for every changed node. Regions may overlap. Structural
 * changes or changed visibility/paint ordering may damage the whole scene.
 * -1: bad arguments, caller work/text/line storage exhausted, text-callback
 * failure, ASSERT_FITS violation, or an invisible overlay anchor. Snapshot
 * and damage outputs are unchanged on refusal; scroll metrics may reflect
 * the refused pass, and the next call arranges every node again. */
int rmgui_layout_arrange(rmgui_layout_t *k, size_t root, rmgui_rect_t box);
/* The latest published generation, or NULL before the first. The pointer
 * and every node pointer below stay valid until the next
 * rmgui_layout_arrange on `k`. */
const rmgui_layout_snapshot_t *rmgui_layout_snapshot(const rmgui_layout_t *k);
/* Published node `index`, or NULL when out of the published range. */
const rmgui_layout_snapshot_node_t *rmgui_layout_snapshot_node(const rmgui_layout_t *k,
                                                               size_t index);
/* 1 when (x, y) is inside a visible node's arranged rounded rect and clip,
 * and its optional stretched shape hits (coverage >= RMGUI_MASK_HIT_MIN);
 * 0 otherwise, including NULL node. Independent of visual transform and
 * raised paint ordering. */
int rmgui_layout_contains(const rmgui_layout_snapshot_node_t *node, int x, int y);
/* The frontmost arranged node under (x, y) in the published generation:
 * inside the frontmost non-tooltip overlay when one is open, else under the
 * snapshot root; later declared siblings win, independent of visual bounds
 * and raised paint ordering. 0 with *index set; -1 when nothing is hit. */
int rmgui_layout_hit_test(const rmgui_layout_t *k, int x, int y, size_t *index);

#endif /* RMGUI_LAYOUT_H */
