/* dropdown.h — the dropdown element: retained selection/viewport state and the row painter. */
#ifndef RMGUI_DROPDOWN_H
#define RMGUI_DROPDOWN_H

#include <stddef.h>
#include <stdint.h>
#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"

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
} rmgui_dropdown_t;

void rmgui_dropdown_init(rmgui_dropdown_t *dropdown, size_t selected);
void rmgui_dropdown_sync(rmgui_dropdown_t *dropdown, size_t option_count,
                      size_t selected);
void rmgui_dropdown_open(rmgui_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows);
void rmgui_dropdown_close(rmgui_dropdown_t *dropdown);
void rmgui_dropdown_move(rmgui_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows, int delta);
void rmgui_dropdown_scroll(rmgui_dropdown_t *dropdown, size_t option_count,
                        size_t visible_rows, int delta);
void rmgui_dropdown_drag_begin(rmgui_dropdown_t *dropdown, int pointer_y,
                            int thumb_y);
void rmgui_dropdown_drag(rmgui_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows, int pointer_y,
                      int track_y, int track_h, int thumb_h);
void rmgui_dropdown_drag_end(rmgui_dropdown_t *dropdown);
int rmgui_dropdown_commit(rmgui_dropdown_t *dropdown, size_t option_count,
                       size_t *selected);

/*
 * Dropdown closed row (chevron != 0) or option row. chevron_w is the already
 * scaled chevron reservation: scaling is the host's metric, the arrow itself
 * is this painter's.
 */
void rmgui_dropdown_paint(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                            const rmgui_style_resolved_t *style,
                            const char *label, int chevron, int chevron_w,
                            rmgui_color_t chevron_color);

#endif /* RMGUI_DROPDOWN_H */
