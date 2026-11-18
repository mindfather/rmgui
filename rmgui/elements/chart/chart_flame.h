#ifndef RMGUI_CHART_FLAME_H
#define RMGUI_CHART_FLAME_H

#include <stddef.h>
#include <stdint.h>

#include "fb.h"
#include "font.h"
#include "geom.h"
#include "style.h"
#include "draw_target.h"

typedef struct {
    int32_t parent;
    const char *text;
    uint32_t text_len;
    int32_t value;
} rmgui_chart_frame_t;

void rmgui_chart_flame_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                             rmgui_rect_t clip,
                             const rmgui_style_resolved_t *rs,
                             rmgui_font_t *font, int font_px,
                             const rmgui_chart_frame_t *frames, size_t count,
                             int32_t total);

int rmgui_chart_flame_hit(const rmgui_rect_t *rect,
                          const rmgui_chart_frame_t *frames, size_t count,
                          int32_t total, int x, int y, size_t *idx);

void rmgui_chart_flame_paint_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t,
    const rmgui_style_resolved_t *, rmgui_font_t *, int,
    const rmgui_chart_frame_t *, size_t, int32_t);

#endif /* RMGUI_CHART_FLAME_H */
