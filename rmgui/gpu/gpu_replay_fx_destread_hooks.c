#include "gpu_replay_internal.h"
#include "gpu_replay_fx_destread.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    unsigned char *pixels;
    size_t offset, bytes;
} capture_plan_t;
typedef struct {
    rmgui__destread_t gpu;
    rmgui_replay_result_t result;
    capture_plan_t *captures;
    unsigned char *readback;
    size_t capture_count, readback_used;
} destination_state_t;
static destination_state_t *state(rmgui_replay_t *g)
{
    return rmgui__replay_family_state(g,RMGUI_CMD_INVERT);
}
static rmgui_replay_result_t create(rmgui_replay_t *g,void *memory)
{
    destination_state_t *s=memory;
    if (g->desc.image_resources>(size_t)INT_MAX ||
        g->desc.image_resources>SIZE_MAX/sizeof *s->captures)
        return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    if (g->desc.readback) {
        s->captures=malloc(g->desc.image_resources*sizeof *s->captures);
        s->readback=malloc(g->desc.upload_bytes);
        if (!s->captures || !s->readback) return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    }
    return rmgui__destread_create(&s->gpu,g->root_width,g->root_height,NULL,0,0,0);
}
static void release(rmgui_replay_t *g,void *memory)
{
    (void)g;
    destination_state_t *s=memory;
    rmgui__destread_release(&s->gpu);
    free(s->captures);free(s->readback);
}
static void cancel(rmgui_replay_t *g,void *memory)
{
    (void)g;
    destination_state_t *s=memory;
    rmgui__destread_end(&s->gpu);
    s->result=RMGUI_REPLAY_OK;
    s->capture_count=0;s->readback_used=0;
}
static rmgui_replay_result_t grow_storage(rmgui_replay_t *g,int w,int h,size_t bytes)
{
    destination_state_t *s=state(g);
    unsigned char *readback=NULL;
    if (g->desc.readback && bytes>g->desc.upload_bytes) {
        readback=malloc(bytes);
        if (!readback) return RMGUI_REPLAY_BACKEND;
    }
    rmgui_replay_result_t result=rmgui__destread_grow(&s->gpu,w,h);
    if (result!=RMGUI_REPLAY_OK) {
        free(readback);
        return result;
    }
    if (readback) {
        free(s->readback);
        s->readback=readback;
    }
    return RMGUI_REPLAY_OK;
}
static int gpu_only(const rmgui_replay_t *g,const rmgui_fb_t *fb);
static rmgui_replay_result_t preflight(rmgui_replay_t *g,
    const rmgui_draw_stream_t *stream,const rmgui_draw_command_t *c,const unsigned *map)
{
    if (g->draw_count==g->desc.instances)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_INSTANCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    if (c->op==RMGUI_CMD_CAPTURE) {
        unsigned id=map[c->resource];
        if (id>=g->store->texture_count || c->rect.w>g->store->textures[id].allocated_width ||
            c->rect.h>g->store->textures[id].allocated_height)
            return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    }
    if (c->op==RMGUI_CMD_CAPTURE && !gpu_only(g,stream->resources[c->resource].borrowed)) {
        destination_state_t *s=state(g);
        const rmgui_draw_resource_t *r=&stream->resources[c->resource];
        if (s->capture_count==g->desc.image_resources)
            return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
        if (r->bytes>g->desc.upload_bytes-s->readback_used)
            return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_STAGING,RMGUI_REPLAY_STORAGE_EXHAUSTED);
        const rmgui_fb_t *output=r->borrowed;
        s->captures[s->capture_count++]=(capture_plan_t){output->pixels,s->readback_used,r->bytes};
        s->readback_used+=r->bytes;
    }
    return RMGUI_REPLAY_OK;
}
static int clamp_offset(int value,int source_extent,int capture_extent)
{
    if (value>source_extent) return source_extent;
    if (value < -capture_extent) return -capture_extent;
    return value;
}
static rmgui_replay_result_t encode(rmgui_replay_t *g,
    const rmgui_draw_stream_t *stream,const rmgui_draw_command_t *c,const unsigned *map)
{
    replay_draw_t *d=&g->draws[g->draw_count++];
    memset(d,0,sizeof *d);
    d->kind=c->op;
    if (c->op==RMGUI_CMD_INVERT) {
        d->clip=rmgui_rect_intersect(rmgui_rect_intersect(c->rect,c->clip),
            rmgui_rect_intersect(g->damage,(rmgui_rect_t){0,0,g->width,g->height}));
    } else {
        d->texture=map[c->resource];
        d->linear=gpu_only(g,stream->resources[c->resource].borrowed) ?
            -1 : (int)state(g)->capture_count-1;
        d->vertex.rect[0]=(float)clamp_offset(c->rect.x,g->width,c->rect.w);
        d->vertex.rect[1]=(float)clamp_offset(c->rect.y,g->height,c->rect.h);
        d->vertex.rect[2]=(float)c->rect.w;d->vertex.rect[3]=(float)c->rect.h;
    }
    return RMGUI_REPLAY_OK;
}
static rmgui__destread_surface_t surface(const rmgui__gpu_texture_t *texture)
{
    return (rmgui__destread_surface_t){texture->image,texture->view,texture->attachment,
        texture->allocated_width,texture->allocated_height};
}
static int gpu_only(const rmgui_replay_t *g,const rmgui_fb_t *fb)
{
    for (size_t i=0;i<g->frame.gpu_only_capture_count;++i)
        if (g->frame.gpu_only_captures[i]==fb) return 1;
    return 0;
}
static void consume(rmgui_replay_t *g,size_t first,size_t count,int w,int h)
{
    destination_state_t *s=state(g);
    for (size_t i=first;i<first+count;++i) {
        replay_draw_t *d=&g->draws[i];
        if (d->kind==RMGUI_CMD_INVERT) {
            rmgui__destread_invert(&s->gpu,w,h,d->clip,d->clip,d->clip);
            if (d->clip.w>0 && d->clip.h>0) {++g->pending_draws;g->pending_state_changes+=3;}
            continue;
        }
        if (s->result!=RMGUI_REPLAY_OK) continue;
        rmgui__destread_surface_t from=s->gpu.root[s->gpu.current];
        for (size_t j=0;j<g->layer_count;++j) {
            const replay_layer_t *layer=&g->layers[j];
            if (i>=layer->first && i-layer->first<layer->count) {
                from=surface(&g->store->textures[layer->texture]);break;
            }
        }
        rmgui__destread_surface_t to=surface(&g->store->textures[d->texture]);
        rmgui_rect_t source={(int)d->vertex.rect[0],(int)d->vertex.rect[1],
            (int)d->vertex.rect[2],(int)d->vertex.rect[3]};
        sg_end_pass();s->gpu.active=0;
        if (source.w>0 && source.h>0) {
            rmgui__destread_copy_into(&s->gpu,&from,w,h,&to,source);
            if (d->linear>=0) {
                capture_plan_t *capture=&s->captures[d->linear];
                s->result=g->desc.readback(g->desc.readback_userdata,to.image,
                    (rmgui_rect_t){0,0,source.w,source.h},
                    s->readback+capture->offset,(size_t)source.w*4);
                if (s->result!=RMGUI_REPLAY_OK && !g->ready) {
                    g->status.opcode=d->opcode;
                    g->status.command_index=d->command_index;
                }
            }
            ++g->pending_draws;g->pending_state_changes+=3;
        }
        sg_begin_pass(&(sg_pass){.attachments.colors[0]=from.attachment,
            .action.colors[0]={.load_action=SG_LOADACTION_LOAD,.store_action=SG_STOREACTION_STORE}});
        sg_apply_viewport(0,0,w,h,true);
        s->gpu.active=i>=g->root_first;
        ++s->gpu.passes;
    }
}
rmgui_replay_result_t rmgui__replay_destread_prepare_root(rmgui_replay_t *g)
{
    destination_state_t *s=state(g);
    if (s->result!=RMGUI_REPLAY_OK) return s->result;
    rmgui_replay_result_t result=rmgui__destread_begin_extent(&s->gpu,
        g->frame.initial_view,g->frame.transparent_initial,g->width,g->height,g->frame.initial_v_up);
    if (result!=RMGUI_REPLAY_OK) return result;
    if (g->frame.initial.id) {++g->pending_draws;g->pending_state_changes+=3;}
    rmgui__replay_backend_draw(g,g->root_first,g->draw_count-g->root_first,g->width,g->height);
    rmgui__destread_end(&s->gpu);
    g->bound_once=1;g->bound_frame=sg_query_stats().prev_frame.frame_index;
    return s->result;
}
void rmgui__replay_destread_consume_root(rmgui_replay_t *g)
{
    destination_state_t *s=state(g);
    rmgui__destread_consume(&s->gpu,g->damage);
    for (size_t i=0;i<s->capture_count;++i) {
        const capture_plan_t *capture=&s->captures[i];
        if (capture->bytes) memcpy(capture->pixels,s->readback+capture->offset,capture->bytes);
    }
    s->capture_count=0;s->readback_used=0;
    rmgui_rect_t clip=rmgui_rect_intersect(g->damage,(rmgui_rect_t){0,0,g->width,g->height});
    if (clip.w>0 && clip.h>0) {++g->pending_draws;g->pending_state_changes+=3;}
}
/* INVERT never forces root preparation; it retains host prior pixels. */
const replay_op_hooks_t rmgui__replay_invert_hooks={
    .preflight=preflight,.encode=encode,.consume=consume,
    .state_bytes=sizeof(destination_state_t),.create=create,.cancel=cancel,.release=release,
    .grow_storage=grow_storage};
/* CAPTURE requires full-root preparation and explicit CPU-readback policy. */
const replay_op_hooks_t rmgui__replay_capture_hooks={
    .preflight=preflight,.encode=encode,.consume=consume,
    .flags=REPLAY_OP_DESTINATION_SNAPSHOT,
    .prepare_root=rmgui__replay_destread_prepare_root,
    .consume_root=rmgui__replay_destread_consume_root};
rmgui__destread_t *rmgui__replay_destread_state(rmgui_replay_t *g)
{
    return &state(g)->gpu;
}
sg_view rmgui__replay_destread_snapshot(rmgui_replay_t *g,size_t index,int w,int h)
{
    destination_state_t *s=state(g);
    if (index>=g->root_first) {
        sg_view snapshot=rmgui__destread_exact_begin(&s->gpu);
        ++g->pending_draws;g->pending_state_changes+=3;
        sg_apply_viewport(0,0,w,h,true);
        return snapshot;
    }
    for (size_t i=0;i<g->layer_count;++i) {
        const replay_layer_t *layer=&g->layers[i];
        if (index<layer->first || index-layer->first>=layer->count) continue;
        rmgui__destread_surface_t from=surface(&g->store->textures[layer->texture]);
        rmgui__destread_surface_t *scratch=&s->gpu.root[s->gpu.current^1u];
        sg_end_pass();
        rmgui__destread_copy_into(&s->gpu,&from,w,h,scratch,(rmgui_rect_t){0,0,w,h});
        ++g->pending_draws;g->pending_state_changes+=3;
        sg_begin_pass(&(sg_pass){.attachments.colors[0]=from.attachment,
            .action.colors[0]={.load_action=SG_LOADACTION_LOAD,.store_action=SG_STOREACTION_STORE}});
        sg_apply_viewport(0,0,w,h,true);++s->gpu.passes;
        return scratch->view;
    }
    return (sg_view){0};
}
