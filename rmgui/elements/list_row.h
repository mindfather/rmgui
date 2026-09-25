/* list_row.h — the list row element: row face plus its label. */
#ifndef RMGUI_LIST_ROW_H
#define RMGUI_LIST_ROW_H

#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"

/* List row face plus its label. */
void rmgui_list_row_paint(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                        const rmgui_style_resolved_t *style, const char *text,
                        int font_size);

#endif /* RMGUI_LIST_ROW_H */
