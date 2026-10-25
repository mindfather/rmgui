#ifndef RMGUI_GPU_REPLAY_FX_BACKDROP_H
#define RMGUI_GPU_REPLAY_FX_BACKDROP_H
#include "gpu_replay_internal.h"
/* Integer source kernels for ops 30-35. Coordinates/extents and streak endpoints
 * are bounded to +/-16383, radial radius to 4095, noise offsets to +/-2^30.
 * Every expanded particle and each of two emboss shades consumes one instance.
 * FAST OVER permits fixed-function blend rounding; ADD and opaque writes are
 * integer exact. Storage is allocated at create, bounded by desc.instances. */
extern const replay_op_hooks_t rmgui__replay_backdrop_hooks;
/* Draw exactly one encoded source against an RGBA8 destination snapshot with
 * integer blending disabled in fixed function. The caller owns the active
 * target, copying unchanged pixels, and snapshot/ping-pong ordering. Snapshot
 * coordinates have a bottom-left origin and dimensions width by height. */
void rmgui__replay_backdrop_exact(rmgui_replay_t *g, size_t index,
    int width, int height, sg_view destination);
#endif
