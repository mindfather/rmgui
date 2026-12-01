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
#include "font.h"

/* Measurement and prefix callbacks use the same effective userdata. The
 * optional painting cache is independent of that userdata. */
typedef struct {
    rmgui_text_measure_fn measure;
    rmgui_text_prefix_fn prefix;
    const void *userdata;
    rmgui_font_metrics_t *metrics;
} rmgui_layout_text_binding_t;

#define RMGUI_LAYOUT_OVERLAY_GAP 4

typedef enum { RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP, RMGUI_LAYOUT_OVERLAY_MODE_POPUP,
               RMGUI_LAYOUT_OVERLAY_MODE_MODAL,
               RMGUI_LAYOUT_OVERLAY_MODE_MODELESS } rmgui_layout_overlay_mode_t;
typedef enum { RMGUI_LAYOUT_PLACE_BELOW, RMGUI_LAYOUT_PLACE_ABOVE, RMGUI_LAYOUT_PLACE_AFTER,
               RMGUI_LAYOUT_PLACE_BEFORE, RMGUI_LAYOUT_PLACE_AT_POINTER,
               RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER } rmgui_layout_place_t;
typedef struct {
    uint64_t id, anchor_id;
    rmgui_layout_overlay_mode_t mode;
    rmgui_layout_place_t placement;
    int pointer_x, pointer_y;
} rmgui_layout_overlay_t;

typedef enum { RMGUI_LAYOUT_NODE_KIND_FIXED, RMGUI_LAYOUT_NODE_KIND_VBOX, RMGUI_LAYOUT_NODE_KIND_HBOX, RMGUI_LAYOUT_NODE_KIND_GRID,
               RMGUI_LAYOUT_NODE_KIND_SCROLL, RMGUI_LAYOUT_NODE_KIND_LAYER, RMGUI_LAYOUT_NODE_KIND_TEXT, RMGUI_LAYOUT_NODE_KIND_IMAGE,
               RMGUI_LAYOUT_NODE_KIND_BUTTON, RMGUI_LAYOUT_NODE_KIND_SELECTABLE, RMGUI_LAYOUT_NODE_KIND_SPACER, RMGUI_LAYOUT_NODE_KIND_GRAPHIC,
               RMGUI_LAYOUT_NODE_KIND_COUNT } rmgui_layout_node_kind_t;
#define RMGUI_LAYOUT_BOUND_W 1u
#define RMGUI_LAYOUT_BOUND_H 2u
typedef enum { RMGUI_LAYOUT_ALIGN_START, RMGUI_LAYOUT_ALIGN_CENTER, RMGUI_LAYOUT_ALIGN_END,
               RMGUI_LAYOUT_ALIGN_STRETCH } rmgui_layout_align_t;
typedef enum { RMGUI_LAYOUT_MAIN_ALIGN_START, RMGUI_LAYOUT_MAIN_ALIGN_CENTER, RMGUI_LAYOUT_MAIN_ALIGN_END,
               RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN } rmgui_layout_main_align_t;
typedef enum { RMGUI_LAYOUT_OVERFLOW_CLIP, RMGUI_LAYOUT_OVERFLOW_SCROLL_X, RMGUI_LAYOUT_OVERFLOW_SCROLL_Y,
               RMGUI_LAYOUT_OVERFLOW_SCROLL_BOTH, RMGUI_LAYOUT_OVERFLOW_WRAP,
               RMGUI_LAYOUT_OVERFLOW_ELLIPSIS, RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS } rmgui_layout_overflow_t;
typedef enum { RMGUI_LAYOUT_IMAGE_FIT_CONTAIN, RMGUI_LAYOUT_IMAGE_FIT_STRETCH,
               RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE, RMGUI_LAYOUT_IMAGE_FIT_COVER } rmgui_layout_image_fit_t;

typedef enum { RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED, RMGUI_LAYOUT_GRID_COLUMN_KIND_INTRINSIC,
               RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE } rmgui_layout_grid_column_kind_t;
typedef struct { rmgui_layout_grid_column_kind_t kind; int value; } rmgui_layout_grid_column_t;
typedef struct {
    const rmgui_layout_grid_column_t *columns; size_t column_count;
    int column_gap, row_gap;
} rmgui_layout_grid_t;

typedef struct {
    uint8_t enabled, raise;
    rmgui_layer_transform_t transform;
    rmgui_layer_shadow_t shadow;
} rmgui_layout_visual_t;

typedef struct {
    uint64_t id;
    rmgui_layout_node_kind_t kind;
    int preferred_w, preferred_h;
    int min_w, min_h;
    const char *text;
    const void *text_measure_userdata;
    rmgui_text_line_t *text_lines[2];
    size_t text_line_capacity;
    const rmgui_mask_t *shape;
    int font_px;
    int max_w, max_h; unsigned max_bound;
    int pad_l, pad_t, pad_r, pad_b, gap;
    int mar_l, mar_t, mar_r, mar_b;
    uint32_t flex;
    rmgui_layout_align_t align, align_h, align_v; rmgui_layout_main_align_t main_align;
    rmgui_layout_overflow_t overflow;
    unsigned focusable, hidden;
    uint32_t grid, scroll, overlay;
    uint64_t fitted_anchor;
    int fitted_y, fitted_right;
    int image_w, image_h, image_max_scale; rmgui_layout_image_fit_t image_fit;
    int corner_radius;
    rmgui_layout_align_t text_align;
    rmgui_layout_visual_t visual;
    const rmgui_a11y_record_t *a11y;
} rmgui_layout_node_t;

typedef struct { int parent, first_child, next_sibling; } rmgui_layout_links_t;

typedef struct {
    uint64_t id;
    const rmgui_mask_t *shape;
    rmgui_rect_t rect;
    rmgui_rect_t clip;
    rmgui_rect_t visual_bounds;
    rmgui_rect_t image_rect, image_clip;
    int text_x, text_y;
    int content_w, content_h;
    int viewport_w, viewport_h;
    int image_scale;
    int flow_w;
    const rmgui_text_line_t *text_lines;
    size_t text_line_count;
    int text_w, text_h;
    struct rmgui_font_metrics *text_metrics;
    size_t text_bytes;
    uint8_t text_ellipsis, text_truncated;
    uint8_t visible;
    uint8_t clipped;
    uint8_t corner_radius;
    uint8_t overflow;
    rmgui_layout_visual_t visual;
    int32_t parent;
    const rmgui_a11y_record_t *a11y;
} rmgui_layout_snapshot_node_t;

typedef struct {
    uint64_t id, parent_id, invoker_id;
    uint32_t node;
    uint32_t depth;
    rmgui_layout_overlay_mode_t mode;
} rmgui_layout_overlay_layer_t;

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
    rmgui_a11y_record_t *a11y_records[2];
} rmgui_layout_storage_t;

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
    /* Reuse the two private sync-flag words without moving public data. */
    union {
        unsigned _text_cache_slot[2];
        rmgui_font_metrics_t *text_metrics;
    };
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
    /* The snapshot selector's former word also holds the private flags. */
    unsigned front : 1;
    unsigned full_sync : 1;
    unsigned order_dirty : 1;
    unsigned text_metrics_from_userdata : 1;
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

int rmgui_layout_init(rmgui_layout_t *k, const rmgui_layout_storage_t *storage);
int rmgui_layout_set_scale(rmgui_layout_t *k, int scale_percent);
void rmgui_layout_set_text_binding(rmgui_layout_t *k,
                                   const rmgui_layout_text_binding_t *binding);
void rmgui_layout_set_font(rmgui_layout_t *k, const rmgui_font_t *font);
void rmgui_layout_set_font_metrics(rmgui_layout_t *k, rmgui_font_metrics_t *metrics);
/* Component setters: measure installs a measure-only binding; prefix only
 * replaces the active prefix provider. Use the font setters for both. */
void rmgui_layout_set_text_measure(rmgui_layout_t *k, rmgui_text_measure_fn callback,
                                   const void *ud);
void rmgui_layout_set_text_prefix(rmgui_layout_t *k, rmgui_text_prefix_fn prefix);
void rmgui_layout_reset(rmgui_layout_t *k);

int rmgui_layout_add_root(rmgui_layout_t *k, const rmgui_layout_node_t *node, size_t *index);
int rmgui_layout_add_child(rmgui_layout_t *k, size_t parent,
                           const rmgui_layout_node_t *node, size_t *index);
int rmgui_layout_update(rmgui_layout_t *k, size_t index, const rmgui_layout_node_t *node);
int rmgui_layout_set_text(rmgui_layout_t *k, size_t index, const char *text);
int rmgui_layout_set_hidden(rmgui_layout_t *k, size_t index, int hidden);
int rmgui_layout_set_preferred_size(rmgui_layout_t *k, size_t index, int w, int h);
int rmgui_layout_set_min_size(rmgui_layout_t *k, size_t index, int w, int h);
int rmgui_layout_set_max_size(rmgui_layout_t *k, size_t index, int w, int h, unsigned bound);
int rmgui_layout_set_padding(rmgui_layout_t *k, size_t index, int l, int t, int r, int b);
int rmgui_layout_set_margin(rmgui_layout_t *k, size_t index, int l, int t, int r, int b);
int rmgui_layout_set_flex(rmgui_layout_t *k, size_t index, uint32_t flex);
int rmgui_layout_set_visual(rmgui_layout_t *k, size_t index, const rmgui_layout_visual_t *visual);
int rmgui_layout_set_a11y(rmgui_layout_t *k, size_t index,
                           const rmgui_a11y_record_t *record);
int rmgui_layout_node_get(const rmgui_layout_t *k, size_t index, rmgui_layout_node_t *out);
rmgui_layout_links_t rmgui_layout_links(const rmgui_layout_t *k, size_t index);
int rmgui_layout_find(const rmgui_layout_t *k, uint64_t id, size_t *index);
int rmgui_layout_grid_declare(rmgui_layout_t *k, const rmgui_layout_grid_t *grid, uint32_t *handle);
int rmgui_layout_scroll_declare(rmgui_layout_t *k, uint64_t state_key,
                                const rmgui_scroll_t *declaration, uint32_t *handle);
rmgui_scroll_t *rmgui_layout_scroll_state(rmgui_layout_t *k, uint32_t handle);
int rmgui_layout_overlay_declare(rmgui_layout_t *k, const rmgui_layout_overlay_t *overlay,
                                 uint32_t *handle);

int rmgui_layout_arrange(rmgui_layout_t *k, size_t root, rmgui_rect_t box);
const rmgui_layout_snapshot_t *rmgui_layout_snapshot(const rmgui_layout_t *k);
const rmgui_layout_snapshot_node_t *rmgui_layout_snapshot_node(const rmgui_layout_t *k,
                                                               size_t index);
int rmgui_layout_contains(const rmgui_layout_snapshot_node_t *node, int x, int y);
int rmgui_layout_hit_test(const rmgui_layout_t *k, int x, int y, size_t *index);

#endif /* RMGUI_LAYOUT_H */
