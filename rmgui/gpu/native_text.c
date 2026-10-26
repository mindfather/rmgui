#include "native_frame.h"
#include <string.h>

static int64_t maximum(int64_t a, int64_t b) { return a>b ? a : b; }
static int64_t minimum(int64_t a, int64_t b) { return a<b ? a : b; }

static rmgui_replay_result_t text(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    if (cmd->flags) return RMGUI_REPLAY_REFUSED;
    if (cmd->resource>=c->stream->resource_count) return RMGUI_REPLAY_INVALID;
    const rmgui_draw_resource_t *r=&c->stream->resources[cmd->resource];
    if (r->kind!=RMGUI_RESOURCE_GLYPH || r->width<0 || r->height<0)
        return RMGUI_REPLAY_INVALID;
    int64_t clip[4]={maximum(cmd->clip.x,0),maximum(cmd->clip.y,0),
        minimum((int64_t)cmd->clip.x+cmd->clip.w,c->width),
        minimum((int64_t)cmd->clip.y+cmd->clip.h,c->height)};
    if (!r->width || !r->height ||
        minimum((int64_t)cmd->rect.x+r->width,clip[2])<=maximum(cmd->rect.x,clip[0]) ||
        minimum((int64_t)cmd->rect.y+r->height,clip[3])<=maximum(cmd->rect.y,clip[1])) {
        if (!c->writer->counting) ++c->native->pending_stats.culled_commands;
        return RMGUI_REPLAY_OK;
    }
    /* Include the transparent gutter in geometry so fractional placement keeps
     * the complete linear-filter footprint. Integer coverage centers coincide
     * with the captured CPU bitmap's centers. */
    int64_t box[4]={(int64_t)cmd->rect.x-1,(int64_t)cmd->rect.y-1,
        (int64_t)r->width+2,(int64_t)r->height+2};
    if (box[0]<-16777216 || box[1]<-16777216 ||
        box[0]+box[2]>16777216 || box[1]+box[3]>16777216 ||
        box[2]>16777216 || box[3]>16777216) return RMGUI_REPLAY_REFUSED;
    rmgui_rect_t atlas={0};
    if (!c->writer->counting &&
        (!c->resource_map || !rmgui__gpu_store_glyph_rect(c->store,
            c->resource_map[cmd->resource],&atlas) || atlas.w!=r->width ||
            atlas.h!=r->height || atlas.x<1 || atlas.y<1)) return RMGUI_REPLAY_INVALID;
    size_t first=c->writer->instance_count;
    rmgui__native_instance_t *v=NULL;
    rmgui_replay_result_t result=rmgui__native_write_instances(c->writer,1,&v);
    if (result!=RMGUI_REPLAY_OK) {
        c->native->status.capacity=RMGUI_REPLAY_CAPACITY_INSTANCES;
        return result;
    }
    if (!v) return RMGUI_REPLAY_OK;
    rmgui_target_basic_args_t args;
    memcpy(&args,cmd->data,sizeof args);
    *v=(rmgui__native_instance_t){0};
    for (unsigned i=0;i<4;++i) { v->rect[i]=(float)box[i]; v->clip[i]=(float)clip[i]; }
    v->uv[0]=(float)(atlas.x-1); v->uv[1]=(float)(atlas.y-1);
    v->uv[2]=(float)box[2]; v->uv[3]=(float)box[3];
    v->tint=(uint32_t)args.color.r | (uint32_t)args.color.g<<8 |
        (uint32_t)args.color.b<<16 | (uint32_t)args.color.a<<24;
    v->flags=RMGUI_NATIVE_QUAD_GLYPH | RMGUI_NATIVE_BLEND_OVER<<RMGUI_NATIVE_BLEND_SHIFT |
        RMGUI_NATIVE_LINEAR<<RMGUI_NATIVE_SAMPLER_SHIFT;
    v->resource=RMGUI_GPU_SLOT_GLYPH;
    /* The dedicated atlas sampler is linear independently of this run's image
     * sampler, so glyphs and straight-OVER solids have the identical run key. */
    rmgui__native_run_key_t key={.program=RMGUI_NATIVE_PROGRAM_CHEAP,
        .blend=RMGUI_NATIVE_BLEND_OVER,.target=c->target,
        .source=RMGUI_GPU_SLOT_WHITE,.mask=RMGUI_GPU_SLOT_WHITE,
        .sampler=RMGUI_NATIVE_NEAREST,.mask_sampler=RMGUI_NATIVE_NEAREST,
        .alpha=RMGUI_NATIVE_STRAIGHT_RGBA};
    return rmgui__native_batch_append(c,&key,first,1,2);
}

rmgui_replay_result_t rmgui__native_text_preflight(rmgui__native_context_t *c)
{
    return text(c);
}

rmgui_replay_result_t rmgui__native_text_encode(rmgui__native_context_t *c)
{
    return text(c);
}
