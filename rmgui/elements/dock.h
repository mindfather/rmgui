#ifndef RMGUI_DOCK_H
#define RMGUI_DOCK_H

#include <stddef.h>
#include <stdint.h>
#include "geom.h"

#define RMGUI_DOCK_NONE UINT32_MAX

typedef enum {
    RMGUI_DOCK_LEFT, RMGUI_DOCK_RIGHT, RMGUI_DOCK_TOP, RMGUI_DOCK_BOTTOM,
    RMGUI_DOCK_TAB, RMGUI_DOCK_FLOAT
} rmgui_dock_placement_t;

typedef enum {
    RMGUI_DOCK_GROUP, RMGUI_DOCK_SPLIT_H, RMGUI_DOCK_SPLIT_V
} rmgui_dock_kind_t;

typedef struct {
    rmgui_dock_kind_t kind;
    uint8_t used, floating;
    size_t parent, first, second, count, active;
    uint16_t ratio;
    uint64_t *ids;
    uint32_t z;
    rmgui_rect_t frame;
    rmgui_rect_t rect, strip, content, splitter;
    rmgui_rect_t allocation;
    rmgui_size_t minimum;
} rmgui_dock_node_t;

typedef struct {
    size_t group, index;
    uint8_t active, floating;
    uint32_t z;
    rmgui_rect_t frame, tab, content;
    uint32_t aspect_width, aspect_height;
} rmgui_dock_window_t;

typedef struct {
    uint64_t target;
    rmgui_dock_placement_t placement;
    size_t index;
    rmgui_rect_t rect;
} rmgui_dock_preview_t;

typedef struct {
    uint64_t id;
    uint32_t width, height;
} rmgui_dock_aspect_t;

typedef struct {
    rmgui_dock_node_t *nodes;
    size_t node_capacity, window_capacity;
    size_t root, window_count;
    uint32_t generation, z_top;
    rmgui_rect_t viewport;
    int title_height, tab_height, splitter_width;
    rmgui_size_t minimum;
    rmgui_dock_aspect_t *aspects;
    struct {
        uint64_t id;
        uint32_t generation;
        uint8_t held, preview_valid, group;
        rmgui_dock_preview_t preview;
    } drag;
} rmgui_dock_t;

int rmgui_dock_init(rmgui_dock_t *self, rmgui_dock_node_t *nodes,
                    size_t node_capacity, uint64_t *ids, size_t id_capacity,
                    rmgui_dock_aspect_t *aspects, size_t window_capacity);
int rmgui_dock_add(rmgui_dock_t *self, uint64_t id, uint64_t target,
                   rmgui_dock_placement_t placement, size_t index,
                   rmgui_rect_t frame);
int rmgui_dock_move(rmgui_dock_t *self, uint64_t id, uint64_t target,
                    rmgui_dock_placement_t placement, size_t index,
                    rmgui_rect_t frame);
int rmgui_dock_move_group(rmgui_dock_t *self, uint64_t source_id,
                          uint64_t target, rmgui_dock_placement_t placement,
                          size_t index, rmgui_rect_t frame);
int rmgui_dock_remove(rmgui_dock_t *self, uint64_t id);
int rmgui_dock_activate(rmgui_dock_t *self, uint64_t id);
int rmgui_dock_raise(rmgui_dock_t *self, uint64_t id);
int rmgui_dock_float_frame(rmgui_dock_t *self, uint64_t id, rmgui_rect_t frame);
int rmgui_dock_aspect(rmgui_dock_t *self, uint64_t id,
                       uint32_t width, uint32_t height);
int rmgui_dock_content_fit(const rmgui_dock_t *self, uint64_t id,
                            rmgui_rect_t client, rmgui_rect_t *out);
int rmgui_dock_arrange(rmgui_dock_t *self, rmgui_rect_t viewport,
                       int title_height, int tab_height, int splitter_width,
                       rmgui_size_t minimum);
int rmgui_dock_node(const rmgui_dock_t *self, size_t slot, rmgui_dock_node_t *out);
int rmgui_dock_window(const rmgui_dock_t *self, uint64_t id, rmgui_dock_window_t *out);
int rmgui_dock_drag_begin(rmgui_dock_t *self, uint64_t id);
int rmgui_dock_drag_begin_group(rmgui_dock_t *self, uint64_t id);
int rmgui_dock_drag_hover(rmgui_dock_t *self, int x, int y,
                          rmgui_dock_preview_t *out);
int rmgui_dock_drag_commit(rmgui_dock_t *self);
void rmgui_dock_drag_cancel(rmgui_dock_t *self);
int rmgui_dock_resize_split(rmgui_dock_t *self, size_t slot, int coordinate);
int rmgui_dock_split_ratio(rmgui_dock_t *self, size_t slot, uint16_t ratio);

#endif /* RMGUI_DOCK_H */
