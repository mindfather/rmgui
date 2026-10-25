#ifndef RMGUI_TARGET_CLIP_H
#define RMGUI_TARGET_CLIP_H

#include "draw_target.h"

/* Replay preflighted basic/copy commands inside command.clip intersected with
 * dst. Returns 1 for handled commands, including no-ops, or 0 for other ops.
 * Retains requested geometry and sampling. No allocation; not installed. */
int rmgui__target_clip_replay(const rmgui_draw_stream_t *,
                               const rmgui_draw_command_t *, rmgui_fb_t *);

#endif
