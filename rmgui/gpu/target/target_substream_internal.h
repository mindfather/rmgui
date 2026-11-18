#ifndef RMGUI_TARGET_SUBSTREAM_INTERNAL_H
#define RMGUI_TARGET_SUBSTREAM_INTERNAL_H

#include "draw_target.h"

/* Prepare a sealed child acquisition; publish the resource only after the
 * command succeeds. UINT32_MAX latches the parent failure. */
uint32_t rmgui__target_substream(rmgui_target_t *parent, rmgui_target_t *child,
    rmgui_draw_resource_t *resource);

#endif
