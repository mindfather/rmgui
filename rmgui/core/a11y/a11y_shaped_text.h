#ifndef RMGUI_A11Y_SHAPED_TEXT_H
#define RMGUI_A11Y_SHAPED_TEXT_H

#include "a11y.h"
#include "text_shape.h"

int rmgui_a11y_text_selection(const rmgui_text_shaped_t *text,
    size_t start, size_t end, rmgui_rect_t *rects, size_t capacity, size_t *count);

int rmgui_a11y_text_offset(const rmgui_text_shaped_t *text, int x, int y,
    size_t *offset, rmgui_text_affinity_t *affinity);

#endif /* RMGUI_A11Y_SHAPED_TEXT_H */
