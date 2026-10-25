#include "target_composite.h"
#include "fb_internal.h"

#include <string.h>

void rmgui__fb_composite_to(rmgui_target_t *target,const rmgui_fb_t *src,
    rmgui_rect_t src_rect,rmgui_rect_t rect,rmgui_rect_t clip,rmgui_rect_t mask,
    int radius,const rmgui_mask_t *shape,rmgui_rect_t shape_rect,
    int nearest,rmgui_color_t tint)
{
    if (target == NULL || src == NULL)
        return;
    if (target->kind == RMGUI_TARGET_CPU) {
        rmgui__fb_composite(target->destination.cpu,src,src_rect,rect,clip,
                            mask,radius,shape,shape_rect,nearest,tint);
        return;
    }
    uint32_t source=rmgui_target_source(target,src,0);
    if (source==UINT32_MAX)
        return;
    uint32_t shape_id=UINT32_MAX;
    if (shape!=NULL) {
        shape_id=rmgui_target_mask(target,shape);
        if (shape_id==UINT32_MAX)
            return;
    }
    rmgui_target_composite_args_t args={mask,shape_rect,radius,nearest,shape_id};
    size_t offset=rmgui_target_payload(target,&args,sizeof args,
                                       _Alignof(rmgui_target_composite_args_t));
    if (offset==SIZE_MAX)
        return;
    rmgui_draw_command_t *command=rmgui_target_command(target,RMGUI_CMD_COMPOSITE);
    if (command!=NULL) {
        rmgui_target_blit_args_t data={src_rect,tint,(uint32_t)offset};
        command->resource=source;
        command->rect=rect;
        command->clip=clip;
        memcpy(command->data,&data,sizeof data);
    }
}
