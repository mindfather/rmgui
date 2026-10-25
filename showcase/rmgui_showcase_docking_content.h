#ifndef RMGUI_SHOWCASE_DOCKING_CONTENT_H
#define RMGUI_SHOWCASE_DOCKING_CONTENT_H

#include <rmgui/rmgui.h>

/* Reset the four fixture panels' scroll/input state for a new docking layout. */
void docking_content_reset(void);

/* Paint panel IDs 1..4 into viewport intersected with clip. Reads dock and
 * selected_id for live inspection; never mutates docking membership/geometry. */
void docking_content_paint(rmgui_target_t *target, int prepare, uint64_t panel_id, rmgui_rect_t viewport,
                            rmgui_rect_t clip, const rmgui_dock_t *dock,
                            uint64_t selected_id);

/* Route content-local input for panel IDs 1..4. The viewport is the exact
 * aspect-fitted client area; dock/selected_id are the same live inspection
 * context passed to paint. Returns the consumed/change/repaint result. */
rmgui_input_result_t docking_content_input(uint64_t panel_id,
                                            rmgui_rect_t viewport,
                                            const rmgui_dock_t *dock,
                                            uint64_t selected_id,
                                            const rmgui_input_t *input);

/* Last measured fixture receipt for panel IDs 1..4, or "" before layout or
 * for another ID. The borrowed line is replaced by that panel's next
 * paint/input and reports effective viewport/content extents, vertical scroll,
 * actual flowed line/visible ranges, section blocks, and fixture item count. */
const char *docking_content_line(uint64_t panel_id);

#endif
