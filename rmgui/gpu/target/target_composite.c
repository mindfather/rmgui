#include "target_composite.h"
#include "fb_internal.h"
#include "target_substream_internal.h"
#include "target_source_internal.h"

#include <string.h>

static void composite(rmgui_target_t *target,const rmgui_fb_t *src,int snapshot,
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
    uint32_t source=rmgui_target_source(target,src,snapshot);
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

void rmgui_fb_composite_to(rmgui_target_t *target,const rmgui_fb_t *src,
    rmgui_rect_t src_rect,rmgui_rect_t rect,rmgui_rect_t clip,rmgui_rect_t mask,
    int radius,const rmgui_mask_t *shape,rmgui_rect_t shape_rect,
    int nearest,rmgui_color_t tint)
{
    composite(target,src,0,src_rect,rect,clip,mask,radius,shape,shape_rect,nearest,tint);
}

void rmgui__fb_composite_snapshot_to(rmgui_target_t *target,const rmgui_fb_t *src,
    rmgui_rect_t src_rect,rmgui_rect_t rect,rmgui_rect_t clip,rmgui_rect_t mask,
    int radius,const rmgui_mask_t *shape,rmgui_rect_t shape_rect,
    int nearest,rmgui_color_t tint)
{
    composite(target,src,1,src_rect,rect,clip,mask,radius,shape,shape_rect,nearest,tint);
}

int rmgui_fb_composite_stream_to(rmgui_target_t *parent, rmgui_target_t *child,
    rmgui_rect_t src_rect, rmgui_rect_t rect, rmgui_rect_t clip,
    rmgui_rect_t mask, int radius, const rmgui_mask_t *shape,
    rmgui_rect_t shape_rect, int nearest, rmgui_color_t tint)
{
    if (parent == NULL || child == NULL || parent->kind != child->kind) {
        rmgui_target_refuse(parent, "composite target kind");
        return -1;
    }
    if (parent->kind == RMGUI_TARGET_CPU) {
        if (parent->destination.cpu == NULL || child->destination.cpu == NULL)
            return -1;
        rmgui_fb_composite_to(parent, child->destination.cpu, src_rect, rect,
            clip, mask, radius, shape, shape_rect, nearest, tint);
        return 0;
    }
    uint32_t shape_id = UINT32_MAX;
    if (shape != NULL) {
        shape_id = rmgui_target_mask(parent, shape);
        if (shape_id == UINT32_MAX)
            return -1;
    }
    rmgui_draw_resource_t resource;
    uint32_t source = rmgui__target_substream(parent, child, &resource);
    if (source == UINT32_MAX)
        return -1;
    rmgui_target_composite_args_t args = {mask, shape_rect, radius, nearest, shape_id};
    size_t offset = rmgui_target_payload(parent, &args, sizeof args,
        _Alignof(rmgui_target_composite_args_t));
    if (offset == SIZE_MAX)
        return -1;
    rmgui_draw_command_t *command = rmgui_target_command(parent, RMGUI_CMD_COMPOSITE);
    if (command == NULL)
        return -1;
    rmgui_target_blit_args_t data = {src_rect, tint, (uint32_t)offset};
    rmgui_draw_stream_t *stream = parent->destination.record;
    stream->resources[stream->resource_count++] = resource;
    command->resource = source;
    command->rect = rect;
    command->clip = clip;
    memcpy(command->data, &data, sizeof data);
    return 0;
}
