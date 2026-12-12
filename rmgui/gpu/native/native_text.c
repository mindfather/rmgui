#include "native_frame.h"
#include <string.h>

static int64_t maximum(int64_t a, int64_t b) { return a>b ? a : b; }
static int64_t minimum(int64_t a, int64_t b) { return a<b ? a : b; }

/* The command clip intersected with the target: left, top, right, bottom. */
static void command_clip(const rmgui__native_context_t *c, int64_t clip[4])
{
    const rmgui_draw_command_t *cmd=c->command;
    clip[0]=maximum(cmd->clip.x,0); clip[1]=maximum(cmd->clip.y,0);
    clip[2]=minimum((int64_t)cmd->clip.x+cmd->clip.w,c->width);
    clip[3]=minimum((int64_t)cmd->clip.y+cmd->clip.h,c->height);
    if (c->region) {
        clip[0]=maximum(clip[0],c->region->x);
        clip[1]=maximum(clip[1],c->region->y);
        clip[2]=minimum(clip[2],c->region->x+c->region->w);
        clip[3]=minimum(clip[3],c->region->y+c->region->h);
    }
}

/* Whether glyph `r` placed at (x, y) covers a pixel of `clip`. */
static int visible(const rmgui_draw_resource_t *r, int64_t x, int64_t y, const int64_t clip[4])
{
    return r->width && r->height &&
        minimum(x+r->width,clip[2])>maximum(x,clip[0]) &&
        minimum(y+r->height,clip[3])>maximum(y,clip[1]);
}

/* Whether the gutter box of a w x h glyph at (x, y) is in instance range. */
static int representable(int64_t x, int64_t y, int64_t w, int64_t h)
{
    const int64_t limit=16777216;
    return x-1>=-limit && y-1>=-limit && x+w+1<=limit && y+h+1<=limit &&
        w+2<=limit && h+2<=limit;
}

/* One glyph instance. Include the transparent gutter in geometry so
 * fractional placement keeps the complete linear-filter footprint. Integer
 * coverage centers coincide with the captured CPU bitmap's centers. */
static rmgui_native_result_t place(const rmgui__native_context_t *c, uint32_t resource,
    int64_t x, int64_t y, const int64_t clip[4], uint32_t tint, rmgui__native_quad_t *v)
{
    const rmgui_draw_resource_t *r=&c->stream->resources[resource];
    if (!representable(x,y,r->width,r->height)) return RMGUI_NATIVE_REFUSED;
    int64_t box[4]={x-1,y-1,(int64_t)r->width+2,(int64_t)r->height+2};
    if (!v) return RMGUI_NATIVE_OK;
    rmgui_rect_t atlas={0};
    if (!c->resource_map || !rmgui__gpu_store_glyph_rect(c->store,
            c->resource_map[resource],&atlas) || atlas.w!=r->width ||
        atlas.h!=r->height || atlas.x<1 || atlas.y<1) return RMGUI_NATIVE_INVALID;
    for (unsigned i=0;i<4;++i) { v->rect[i]=(float)box[i]; v->clip[i]=(float)clip[i]; }
    v->data[0]=(float)(atlas.x-1); v->data[1]=(float)(atlas.y-1);
    v->tint=tint;
    v->flags=RMGUI_NATIVE_QUAD_GLYPH | RMGUI_NATIVE_BLEND_OVER<<RMGUI_NATIVE_BLEND_SHIFT |
        RMGUI_NATIVE_LINEAR<<RMGUI_NATIVE_SAMPLER_SHIFT;
    return RMGUI_NATIVE_OK;
}

static uint32_t pack(rmgui_color_t color)
{
    return (uint32_t)color.r | (uint32_t)color.g<<8 | (uint32_t)color.b<<16 |
        (uint32_t)color.a<<24;
}

/* Reserve `count` instances and append them to the current run. The
 * dedicated atlas sampler is linear independently of this run's image
 * sampler, so glyphs and straight-OVER solids have the identical run key. */
static rmgui_native_result_t reserve(rmgui__native_context_t *c, size_t count,
    size_t *first, rmgui__native_quad_t **v)
{
    *first=c->writer->instance_count;
    rmgui__native_instance_t *data=NULL;
    rmgui_native_result_t result=rmgui__native_write_instances(c->writer,count,&data);
    *v=(void *)data;
    if (result!=RMGUI_NATIVE_OK) c->native->status.capacity=RMGUI_NATIVE_CAPACITY_INSTANCES;
    return result;
}

static rmgui_native_result_t append(rmgui__native_context_t *c, size_t first, size_t count)
{
    rmgui__native_run_key_t key={.program=RMGUI_NATIVE_PROGRAM_CHEAP,
        .blend=RMGUI_NATIVE_BLEND_OVER,.target=c->target,
        .source=RMGUI_GPU_SLOT_WHITE,.mask=RMGUI_GPU_SLOT_WHITE,
        .sampler=RMGUI_NATIVE_NEAREST,.mask_sampler=RMGUI_NATIVE_NEAREST,
        .alpha=RMGUI_NATIVE_STRAIGHT_RGBA};
    return rmgui__native_batch_append(c,&key,first,count,2);
}

static rmgui_native_result_t text(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    if (cmd->flags) return RMGUI_NATIVE_REFUSED;
    if (cmd->resource>=c->stream->resource_count) return RMGUI_NATIVE_INVALID;
    const rmgui_draw_resource_t *r=&c->stream->resources[cmd->resource];
    if (r->kind!=RMGUI_RESOURCE_GLYPH || r->width<0 || r->height<0)
        return RMGUI_NATIVE_INVALID;
    int64_t clip[4];
    command_clip(c,clip);
    if (!visible(r,cmd->rect.x,cmd->rect.y,clip)) {
        if (!c->writer->counting) ++c->native->pending_stats.culled_commands;
        return RMGUI_NATIVE_OK;
    }
    rmgui_native_result_t result=place(c,cmd->resource,cmd->rect.x,cmd->rect.y,clip,0,NULL);
    if (result!=RMGUI_NATIVE_OK) return result;
    size_t first;
    rmgui__native_quad_t *v=NULL;
    result=reserve(c,1,&first,&v);
    if (result!=RMGUI_NATIVE_OK || !v) return result;
    rmgui_target_basic_args_t args;
    memcpy(&args,cmd->data,sizeof args);
    result=place(c,cmd->resource,cmd->rect.x,cmd->rect.y,clip,pack(args.color),v);
    return result!=RMGUI_NATIVE_OK ? result : append(c,first,1);
}

/* GLYPH_RUN: every visible placement in one reservation and one run append.
 * Validation placed every placement, inked, inside the command rect: a
 * representable rect makes every gutter box representable, a rect inside
 * the clip makes every placement visible, and rows inside the clip leave
 * only each placement's columns to test. */
static rmgui_native_result_t text_run(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    if (cmd->flags) return RMGUI_NATIVE_REFUSED;
    rmgui_target_array_args_t args;
    memcpy(&args,cmd->data,sizeof args);
    const rmgui_target_glyph_t *run=(const void *)(c->stream->payload+args.offset);
    const rmgui_draw_resource_t *resources=c->stream->resources;
    int64_t clip[4];
    command_clip(c,clip);
    int64_t left=cmd->rect.x,top=cmd->rect.y;
    int64_t right=left+cmd->rect.w,bottom=top+cmd->rect.h;
    int whole=representable(left,top,cmd->rect.w,cmd->rect.h);
    int rows=whole && top>=clip[1] && bottom<=clip[3];
    int all=rows && left>=clip[0] && right<=clip[2];
    size_t count=0;
    if (all) count=(size_t)args.count;
    else if (rows) {
        if (minimum(right,clip[2])>maximum(left,clip[0]))
            for (int i=0;i<args.count;++i)
                count+=run[i].x<clip[2] && run[i].x+resources[run[i].resource].width>clip[0];
    } else if (!whole || (minimum(right,clip[2])>maximum(left,clip[0]) &&
                          minimum(bottom,clip[3])>maximum(top,clip[1])))
        for (int i=0;i<args.count;++i) {
            if (!visible(&resources[run[i].resource],run[i].x,run[i].y,clip)) continue;
            if (!whole) {
                rmgui_native_result_t result=place(c,run[i].resource,run[i].x,run[i].y,clip,0,NULL);
                if (result!=RMGUI_NATIVE_OK) return result;
            }
            ++count;
        }
    if (!c->writer->counting)
        c->native->pending_stats.culled_commands+=(size_t)args.count-count;
    if (!count) return RMGUI_NATIVE_OK;
    size_t first;
    rmgui__native_quad_t *v=NULL;
    rmgui_native_result_t result=reserve(c,count,&first,&v);
    if (result!=RMGUI_NATIVE_OK || !v) return result;
    uint32_t tint=pack(args.color);
    for (int i=0;i<args.count;++i) {
        const rmgui_draw_resource_t *r=&resources[run[i].resource];
        if (!all && (rows ? !(run[i].x<clip[2] && run[i].x+r->width>clip[0])
                          : !visible(r,run[i].x,run[i].y,clip))) continue;
        result=place(c,run[i].resource,run[i].x,run[i].y,clip,tint,v++);
        if (result!=RMGUI_NATIVE_OK) return result;
    }
    return append(c,first,count);
}

rmgui_native_result_t rmgui__native_text_preflight(rmgui__native_context_t *c)
{
    return c->command->op==RMGUI_CMD_GLYPH_RUN ? text_run(c) : text(c);
}

rmgui_native_result_t rmgui__native_text_encode(rmgui__native_context_t *c)
{
    return c->command->op==RMGUI_CMD_GLYPH_RUN ? text_run(c) : text(c);
}
