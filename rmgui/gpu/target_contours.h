#ifndef RMGUI_TARGET_CONTOURS_H
#define RMGUI_TARGET_CONTOURS_H

#include "draw_target.h"

/* Path stroke and fill share flattened geometry but retain distinct opcodes. */
int rmgui__draw_aa_contours_to_op(rmgui_target_t *, rmgui_rect_t,
    const rmgui_draw_vertex_t *, size_t, rmgui_draw_fill_rule_t,
    rmgui_color_t, rmgui_draw_mode_t, rmgui_draw_crossing_t *, size_t,
    rmgui_target_op_t);
int rmgui__target_contours_valid(const rmgui_draw_stream_t *,
    const rmgui_draw_command_t *);
size_t rmgui__target_contours_scratch(const rmgui_draw_command_t *);
int rmgui__target_contours_replay(const rmgui_draw_stream_t *,
    const rmgui_draw_command_t *, rmgui_fb_t *, void *, size_t);

#endif
