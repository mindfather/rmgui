#ifndef RMGUI_TARGET_NATIVE_EFFECTS_INTERNAL_H
#define RMGUI_TARGET_NATIVE_EFFECTS_INTERNAL_H

#include "target_native_effects.h"

/* Returns nonzero for contained ROI, supported sigma and valid extents/mask
 * header. Does not write or validate storage aliasing. */
int rmgui__blur_valid(int width, int height, const rmgui_blur_desc_t *desc);
/* Allocation-free CPU oracle. Returns 0 on success, -1 before writes on invalid
 * descriptors, storage overlap or insufficient caller scratch. */
int rmgui__blur_cpu(rmgui_fb_t *destination, const rmgui_fb_t *source,
    const rmgui_blur_desc_t *desc, void *scratch, size_t capacity);
/* Returns nonzero for valid blur command payload/resources. */
int rmgui__target_blur_valid(const rmgui_draw_stream_t *, const rmgui_draw_command_t *);
/* Work-byte requirement for a validated blur command; excludes child
 * surface/nested storage. Returns SIZE_MAX on overflow. */
size_t rmgui__target_blur_scratch(const rmgui_draw_stream_t *, const rmgui_draw_command_t *);
/* Replays a validated blur command with preflighted disjoint scratch.
 * Returns 0 on success, -1 on capacity or child replay failure. */
int rmgui__target_blur_replay(const rmgui_draw_stream_t *, const rmgui_draw_command_t *,
    rmgui_fb_t *, void *, size_t);

#endif
