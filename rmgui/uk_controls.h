/* uk_controls.h — the control-model passenger vocabulary (#876): retained
 * dropdown selection/viewport state, bounded content tabs, and the overlay
 * child vocabulary anchored into UK_NODE_LAYER parents. Hosts provide
 * labels and paint their theme; navigation, clamping, wheel scrolling and
 * scrollbar dragging stay authoritative in rmgui/uk_controls.c.
 *
 * State/authority owner: none — pure vocabulary; the structs are
 * caller-owned state.
 *
 * Dependencies: <stddef.h> (size_t); nothing from uk_kernel.h.
 *
 * Boundary: library-side (rmgui) passenger header; included by uk_kernel.h
 * (uk_kernel_t embeds uk_overlay_t by value) so consumers need no new
 * include after the #876 move.
 *
 * Provenance: declarations moved byte-verbatim from client/src/uk_kernel.h
 * (#876); guard, doc and include lines are the split's additions.
 */
#ifndef AUTOMUGEN_UK_CONTROLS_H
#define AUTOMUGEN_UK_CONTROLS_H

#include <stddef.h>
#include <stdint.h>

/*
 * Retained dropdown selection and viewport state shared by trusted kernel
 * surfaces. Hosts provide labels and paint their theme; navigation, clamping,
 * wheel scrolling, and scrollbar dragging stay authoritative here.
 */
typedef struct {
    size_t selected;
    size_t highlighted;
    size_t first_visible;
    int drag_anchor_y;
    uint8_t open;
    uint8_t dragging;
} uk_dropdown_t;

void uk_dropdown_init(uk_dropdown_t *dropdown, size_t selected);
void uk_dropdown_sync(uk_dropdown_t *dropdown, size_t option_count,
                      size_t selected);
void uk_dropdown_open(uk_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows);
void uk_dropdown_close(uk_dropdown_t *dropdown);
void uk_dropdown_move(uk_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows, int delta);
void uk_dropdown_scroll(uk_dropdown_t *dropdown, size_t option_count,
                        size_t visible_rows, int delta);
void uk_dropdown_drag_begin(uk_dropdown_t *dropdown, int pointer_y,
                            int thumb_y);
void uk_dropdown_drag(uk_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows, int pointer_y,
                      int track_y, int track_h, int thumb_h);
void uk_dropdown_drag_end(uk_dropdown_t *dropdown);
int uk_dropdown_commit(uk_dropdown_t *dropdown, size_t option_count,
                       size_t *selected);

/* Bounded content tabs: IDs, not labels, associate a tab with exactly one
 * panel. Hosts arrange only the active panel and the visible tab interval.
 * Arrow/Home/End navigation selects enabled tabs; entering a panel restores
 * its remembered focus (or its declared first focus). */
#define UK_CONTENT_TABS_MAX 16
typedef struct {
    uint64_t tab_id, panel_id, first_focus;
    int disabled;
} uk_content_tab_t;
typedef struct {
    uk_content_tab_t items[UK_CONTENT_TABS_MAX];
    uint64_t saved_focus[UK_CONTENT_TABS_MAX];
    size_t count, selected, first_visible, visible_count;
} uk_content_tabs_t;
int uk_content_tabs_init(uk_content_tabs_t *tabs,
    const uk_content_tab_t *items, size_t count, size_t selected);
void uk_content_tabs_viewport(uk_content_tabs_t *tabs, size_t capacity);
int uk_content_tabs_select(uk_content_tabs_t *tabs, size_t selected,
    uint64_t leaving_focus, int enter_panel, uint64_t *focus);
int uk_content_tabs_navigate(uk_content_tabs_t *tabs, int direction, int edge,
    uint64_t leaving_focus, uint64_t *focus);
uint64_t uk_content_tabs_panel(const uk_content_tabs_t *tabs);
uint64_t uk_content_tabs_enter(const uk_content_tabs_t *tabs);

typedef enum { UK_OVERLAY_TOOLTIP, UK_OVERLAY_POPUP,
               UK_OVERLAY_MODAL } uk_overlay_mode_t;
typedef enum { UK_PLACE_BELOW, UK_PLACE_ABOVE, UK_PLACE_AFTER,
               UK_PLACE_BEFORE } uk_overlay_placement_t;
/* Overlay child of a UK_NODE_LAYER. anchor_id 0 keeps the child inside the
 * layer box under its own alignment; a non-zero anchor places the child
 * against that node's arranged rect and clamps it into the layer. Authored
 * overlays carry the provider/surface generation key used by the published
 * hierarchy; trusted built-in trees may leave that key zero. */
typedef struct {
    uint64_t id, anchor_id;
    uint64_t owner_generation, surface_id;
    uk_overlay_mode_t mode; uk_overlay_placement_t placement;
    /* Trusted content-local pointer placement; never an authored coordinate. */
    int pointer, pointer_x, pointer_y;
    int desktop;
} uk_overlay_t;

#endif /* AUTOMUGEN_UK_CONTROLS_H */
