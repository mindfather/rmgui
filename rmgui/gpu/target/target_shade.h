#ifndef RMGUI_TARGET_SHADE_H
#define RMGUI_TARGET_SHADE_H

#include "draw_target.h"

/* Snapshot one shaded image fill; returns 0 or -1 and latches record failure. */
int rmgui__target_shade_record(rmgui_target_t *, rmgui_target_op_t,
    rmgui_rect_t clip, rmgui_rect_t dst, const rmgui_fb_t *sheet,
    rmgui_rect_t src, const rmgui_target_shade_args_t *);
/* Return 1 for a valid shaded command, 0 otherwise; no pixel writes. */
int rmgui__target_shade_valid(const rmgui_draw_stream_t *,
    const rmgui_draw_command_t *);
/* Replay through image_fill's CPU kernel; return 0 or -1 for invalid input. */
int rmgui__target_shade_replay(const rmgui_draw_stream_t *,
    const rmgui_draw_command_t *, rmgui_fb_t *dst);

#endif
