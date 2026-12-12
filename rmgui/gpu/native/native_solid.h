#ifndef RMGUI_NATIVE_SOLID_H
#define RMGUI_NATIVE_SOLID_H

#ifndef RMGUI_DRAW_TARGET_H
#include "draw_target.h"
#endif
#include <string.h>

/* Both the presenter inventory and the encoder must reserve a real texture
 * when a substream can also supply image pixels, not just an affine layer. */
static inline int rmgui__native_samples_child(unsigned op)
{
    return op==RMGUI_CMD_IMAGE_BLUR || op==RMGUI_CMD_COMPOSITE;
}

static inline int rmgui__native_solid_layer(const rmgui_draw_stream_t *child)
{
    if (!child || child->command_count!=1 || child->resource_count) return 0;
    const rmgui_draw_command_t *cmd=child->commands;
    if ((cmd->op!=RMGUI_CMD_RECT && cmd->op!=RMGUI_CMD_REPLACE) || cmd->flags ||
        cmd->rect.x || cmd->rect.y || cmd->rect.w!=child->width || cmd->rect.h!=child->height ||
        cmd->clip.x || cmd->clip.y || cmd->clip.w!=child->width || cmd->clip.h!=child->height)
        return 0;
    rmgui_target_basic_args_t args;
    memcpy(&args,cmd->data,sizeof args);
    return args.color.a==255;
}

#endif
