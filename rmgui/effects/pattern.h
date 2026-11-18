#ifndef RMGUI_PATTERN_H
#define RMGUI_PATTERN_H

#include "fb.h"
#include "geom.h"

typedef struct {
    rmgui_color_t grout;
    rmgui_color_t star;
    rmgui_color_t cross;
    rmgui_color_t field;
} rmgui_pattern_zellige_colors_t;

int rmgui_pattern_zellige(rmgui_fb_t *tile, int cell_px, int grout_px,
                          const rmgui_pattern_zellige_colors_t *colors);

int rmgui_pattern_hatch(rmgui_fb_t *tile, int spacing_px, int width_px,
                        rmgui_color_t line, rmgui_color_t field);

#endif /* RMGUI_PATTERN_H */
