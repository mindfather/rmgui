#ifndef RMGUI_TARGET_CLIP_H
#define RMGUI_TARGET_CLIP_H

#include "draw_target.h"

/* Replay preflighted basic/copy commands inside command.clip intersected with
 * dst. Returns 1 for handled commands, including no-ops, or 0 for other ops.
 * Retains requested geometry and sampling. No allocation; not installed. */
int rmgui__target_clip_replay(const rmgui_draw_stream_t *,
                               const rmgui_draw_command_t *, rmgui_fb_t *);

/* ROUNDED on a CPU destination within clip: legacy integer rows unless
 * antialias is RMGUI_ANTIALIAS_ON, then rmgui_draw_fill_rounded_corners
 * coverage with four equal radii, clamped like the legacy fill. */
void rmgui__target_rounded_clip(rmgui_fb_t *, rmgui_rect_t clip,
    rmgui_rect_t rect, int radius, rmgui_color_t, unsigned antialias);

#endif
