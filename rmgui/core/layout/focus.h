#ifndef RMGUI_FOCUS_H
#define RMGUI_FOCUS_H

#include <stddef.h>

#include "layout.h"

typedef enum { RMGUI_FOCUS_DIRECTION_NEXT, RMGUI_FOCUS_DIRECTION_PREVIOUS } rmgui_focus_direction_t;

int rmgui_focus_traverse(rmgui_layout_t *k, size_t root, rmgui_focus_direction_t direction,
                         size_t *out_index);
int rmgui_focus_node(const rmgui_layout_t *k, size_t *index);
int rmgui_focus_set(rmgui_layout_t *k, size_t index);
int rmgui_focus_clear(rmgui_layout_t *k);

#endif /* RMGUI_FOCUS_H */
