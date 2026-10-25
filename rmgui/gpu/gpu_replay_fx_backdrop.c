#include "gpu_replay_fx_backdrop.h"
#include "gpu_replay_fx_destread.h"
#include "particle.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#ifndef RMGUI_GPU_BACKDROP_SHADER_HEADER
#define RMGUI_GPU_BACKDROP_SHADER_HEADER "gpu_replay_fx_backdrop_glsl430_300es.h"
#endif
#ifndef RMGUI_GPU_BACKDROP_SHADER_DESC
#define RMGUI_GPU_BACKDROP_SHADER_DESC rmgui__backdrop430_backdrop_shader_desc
#endif
#include RMGUI_GPU_BACKDROP_SHADER_HEADER

typedef struct {
    int rect[4], control[4], argument0[4], argument1[4], source_size[4];
    int light[4];
} effect_t;
typedef struct { effect_t effect; uint32_t palette[256]; } effect_uniforms_t;
typedef struct {
    effect_t effect;
    rmgui_rect_t bounds;
    unsigned source, mask, blend;
    const rmgui_backdrop_palette_t *palette;
    const rmgui_draw_command_t *group;
    int opaque;
} item_t;
typedef struct {
    sg_shader shader;
    sg_pipeline pipeline[4];
    sg_buffer corners;
    item_t *items;
    effect_uniforms_t uniforms;
} family_t;
_Static_assert(sizeof(effect_t)==96,"backdrop effect uniform layout");

static void color(int out[4], rmgui_color_t c)
{ out[0]=c.r; out[1]=c.g; out[2]=c.b; out[3]=c.a; }
static int bounded(int64_t v) { return v>=-16383 && v<=16383; }
static int rect_valid(rmgui_rect_t r)
{ return bounded(r.x) && bounded(r.y) && bounded(r.w) && bounded(r.h); }
static void arguments(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c,
    void *p, size_t size)
{
    rmgui_target_array_args_t a;
    memcpy(&a,c->data,sizeof a); memcpy(p,s->payload+a.offset,size);
}
static int64_t floor_q16(int64_t n)
{ return n/65536-(n%65536<0); }
static int64_t rounded_div(int64_t n, int64_t d)
{ return n<0?-((-n+d/2)/d):(n+d/2)/d; }
static int particle_item(item_t *out, const rmgui_particle_t *p,
    rmgui_motion_ease_t fade, uint16_t streak_ms)
{
    int64_t x=floor_q16(p->x_q16), y=floor_q16(p->y_q16);
    int64_t keep=65536-(int64_t)rmgui_motion_ease(fade,p->age_ms,p->life_ms);
    if(keep<0) keep=0;
    if(keep>65536) keep=65536;
    rmgui_color_t c=p->color;
    c.a=(uint8_t)((c.a*keep+32768)/65536);
    color(out->effect.light,c);
    int64_t w=p->w, h=p->h;
    if(p->shape==RMGUI_PARTICLE_SHAPE_RECT) {
        int64_t turn=((int64_t)p->spin_turns_q16+16384)%65536;
        if(turn<0) turn+=65536;
        int64_t cosine=rmgui_motion_sine((int32_t)turn);
        if(cosine<0) cosine=-cosine;
        w=(w*cosine+32768)/65536;
        if(w<1) w=1;
    }
    if(p->shape==RMGUI_PARTICLE_SHAPE_STREAK) {
        int64_t x1=floor_q16((int64_t)p->x_q16-rounded_div((int64_t)p->vx_q16*streak_ms,1000));
        int64_t y1=floor_q16((int64_t)p->y_q16-rounded_div((int64_t)p->vy_q16*streak_ms,1000));
        if(!bounded(x)||!bounded(y)||!bounded(x1)||!bounded(y1)) return 0;
        out->effect.control[3]=1;
        out->effect.argument0[0]=(int)x; out->effect.argument0[1]=(int)y;
        out->effect.argument0[2]=(int)x1; out->effect.argument0[3]=(int)y1;
        int left=(int)(x<x1?x:x1), top=(int)(y<y1?y:y1);
        out->bounds=(rmgui_rect_t){left,top,(int)(x>x1?x:x1)-left+1,(int)(y>y1?y:y1)-top+1};
    } else {
        if(!bounded(x-w/2)||!bounded(y-h/2)) return 0;
        out->bounds=(rmgui_rect_t){(int)(x-w/2),(int)(y-h/2),(int)w,(int)h};
    }
    return 1;
}
static rmgui_replay_result_t preflight(rmgui_replay_t *g,
    const rmgui_draw_stream_t *s,const rmgui_draw_command_t *c,const unsigned *map)
{
    (void)map;
    if(!rect_valid(c->rect)||!rect_valid(c->clip)) return RMGUI_REPLAY_REFUSED;
    size_t count=c->op==RMGUI_CMD_EMBOSS?2:1;
    if(c->op==RMGUI_CMD_BACKDROP_RADIAL || c->op==RMGUI_CMD_BACKDROP_NOISE) {
        rmgui_target_backdrop_args_t p; arguments(s,c,&p,sizeof p);
        if(c->op==RMGUI_CMD_BACKDROP_RADIAL &&
            (!bounded(p.x)||!bounded(p.y)||p.radius>4095)) return RMGUI_REPLAY_REFUSED;
        if(c->op==RMGUI_CMD_BACKDROP_NOISE &&
            ((int64_t)p.offset_x < -1073741824 || p.offset_x>1073741824 ||
             (int64_t)p.offset_y < -1073741824 || p.offset_y>1073741824)) return RMGUI_REPLAY_REFUSED;
    }
    if(c->op==RMGUI_CMD_BACKDROP_TILE) {
        rmgui_target_backdrop_tile_args_t p; arguments(s,c,&p,sizeof p);
        if(!bounded(p.offset_x)||!bounded(p.offset_y)) return RMGUI_REPLAY_REFUSED;
    }
    if(c->op==RMGUI_CMD_EMBOSS) {
        rmgui_target_emboss_args_t p; arguments(s,c,&p,sizeof p);
        if(p.depth_px>16383) return RMGUI_REPLAY_REFUSED;
    }
    if(c->op==RMGUI_CMD_PARTICLES) {
        rmgui_target_particles_args_t p; arguments(s,c,&p,sizeof p); count=0;
        const rmgui_particle_t *pool=(const rmgui_particle_t *)(s->payload+p.pool_offset);
        for(size_t i=0;i<p.count;++i) if(pool[i].life_ms) {
            item_t item={0};
            if(!particle_item(&item,&pool[i],p.fade,p.streak_ms)) return RMGUI_REPLAY_REFUSED;
            ++count;
        }
    }
    if(count>g->desc.instances-g->draw_count)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_INSTANCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    return RMGUI_REPLAY_OK;
}
static void append(rmgui_replay_t *g, family_t *f, const item_t *item,
    const rmgui_draw_command_t *c)
{
    size_t index=g->draw_count++;
    f->items[index]=*item;
    f->items[index].group=c;
    replay_draw_t *d=&g->draws[index]; memset(d,0,sizeof *d);
    d->clip=rmgui_rect_intersect(c->clip,g->damage);
    d->hooks=&rmgui__replay_backdrop_hooks;
    d->vertex.rect[0]=(float)item->bounds.x; d->vertex.rect[1]=(float)item->bounds.y;
    d->vertex.rect[2]=(float)item->bounds.w; d->vertex.rect[3]=(float)item->bounds.h;
    for(int i=0;i<4;++i) {
        d->vertex.color[i]=(float)item->effect.light[i];
        d->vertex.uv[i]=(float)item->effect.argument0[i];
    }
    d->vertex.p0[0]=(float)item->effect.control[3];
}
static rmgui_replay_result_t encode(rmgui_replay_t *g,
    const rmgui_draw_stream_t *s,const rmgui_draw_command_t *c,const unsigned *map)
{
    rmgui_replay_result_t result=preflight(g,s,c,map);
    if(result!=RMGUI_REPLAY_OK) return result;
    family_t *f=rmgui__replay_family_state(g,c->op);
    item_t item={0};
    memcpy(item.effect.rect,&c->rect,sizeof c->rect);
    item.bounds=c->rect; item.effect.control[0]=c->op;
    item.effect.control[1]=c->flags;
    item.blend=c->flags?REPLAY_ADD:REPLAY_OVER;
    item.source=item.mask=UINT_MAX;
    if(c->op==RMGUI_CMD_BACKDROP_RADIAL || c->op==RMGUI_CMD_BACKDROP_NOISE) {
        rmgui_target_backdrop_args_t p; arguments(s,c,&p,sizeof p);
        item.palette=(const rmgui_backdrop_palette_t *)(s->payload+p.palette_offset);
        item.opaque=1;
        for(int i=0;i<256;++i) if(item.palette->colors[i].a!=255) { item.opaque=0;break; }
        if(c->op==RMGUI_CMD_BACKDROP_RADIAL) {
            item.effect.argument0[0]=p.x; item.effect.argument0[1]=p.y; item.effect.argument0[2]=p.radius;
        } else {
            memcpy(&item.effect.argument0[0],&p.seed,sizeof p.seed);
            item.effect.argument0[1]=p.cell_log2;
            item.effect.argument0[2]=p.offset_x; item.effect.argument0[3]=p.offset_y;
        }
    } else if(c->op==RMGUI_CMD_BACKDROP_TILE) {
        rmgui_target_backdrop_tile_args_t p; arguments(s,c,&p,sizeof p);
        item.source=map[c->resource];
        item.effect.argument0[0]=p.offset_x; item.effect.argument0[1]=p.offset_y;
        item.effect.control[2]=1; item.blend=c->flags?REPLAY_ADD:REPLAY_PREMULTIPLIED;
        if(p.shape_resource!=UINT32_MAX) { item.mask=map[p.shape_resource]; item.effect.control[3]=1; }
    } else if(c->op==RMGUI_CMD_MASK_FILL) {
        rmgui_target_basic_args_t p; memcpy(&p,c->data,sizeof p);
        color(item.effect.light,p.color); item.mask=map[c->resource];
    } else if(c->op==RMGUI_CMD_EMBOSS) {
        static const int step[8][2]={{0,-1},{1,-1},{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1}};
        rmgui_target_emboss_args_t p; arguments(s,c,&p,sizeof p);
        item.mask=map[c->resource];
        item.effect.argument0[0]=step[p.direction][0]*p.depth_px;
        item.effect.argument0[1]=step[p.direction][1]*p.depth_px;
        color(item.effect.light,p.relief==RMGUI_EMBOSS_RAISED?p.light:p.dark);
        append(g,f,&item,c);
        item.effect.argument0[0]=-item.effect.argument0[0];
        item.effect.argument0[1]=-item.effect.argument0[1];
        color(item.effect.light,p.relief==RMGUI_EMBOSS_RAISED?p.dark:p.light);
    } else if(c->op==RMGUI_CMD_PARTICLES) {
        rmgui_target_particles_args_t p; arguments(s,c,&p,sizeof p);
        const rmgui_particle_t *pool=(const rmgui_particle_t *)(s->payload+p.pool_offset);
        for(size_t i=0;i<p.count;++i) if(pool[i].life_ms) {
            item.effect.control[3]=0;
            if(!particle_item(&item,&pool[i],p.fade,p.streak_ms)) return RMGUI_REPLAY_REFUSED;
            append(g,f,&item,c);
        }
        return RMGUI_REPLAY_OK;
    }
    append(g,f,&item,c); return RMGUI_REPLAY_OK;
}
static void release(rmgui_replay_t *g,void *state)
{
    (void)g; family_t *f=state;
    for(int i=0;i<4;++i) if(f->pipeline[i].id) sg_destroy_pipeline(f->pipeline[i]);
    if(f->corners.id) sg_destroy_buffer(f->corners);
    if(f->shader.id) sg_destroy_shader(f->shader);
    free(f->items);
}
static rmgui_replay_result_t create(rmgui_replay_t *g,void *state)
{
    family_t *f=state;
    if(g->desc.instances>SIZE_MAX/sizeof *f->items) return RMGUI_REPLAY_ARGS;
    f->items=calloc(g->desc.instances,sizeof *f->items);
    if(!f->items) return RMGUI_REPLAY_BACKEND;
    f->shader=sg_make_shader(RMGUI_GPU_BACKDROP_SHADER_DESC(sg_query_backend()));
    const float vertices[]={0,0,1,0,0,1,0,1,1,0,1,1};
    f->corners=sg_make_buffer(&(sg_buffer_desc){.data={vertices,sizeof vertices}});
    for(int i=0;i<4;++i) {
        sg_pipeline_desc p={.shader=f->shader,.layout.attrs[0].format=SG_VERTEXFORMAT_FLOAT2,
            .depth.pixel_format=SG_PIXELFORMAT_NONE,.sample_count=1,
            .colors[0].pixel_format=SG_PIXELFORMAT_RGBA8};
        p.layout.buffers[1].stride=sizeof(replay_vertex_t);
        p.layout.buffers[1].step_func=SG_VERTEXSTEP_PER_INSTANCE;
        for(int a=1;a<=4;++a) {
            p.layout.attrs[a].buffer_index=1;
            p.layout.attrs[a].format=SG_VERTEXFORMAT_FLOAT4;
            p.layout.attrs[a].offset=(a-1)*16;
        }
        if(i!=REPLAY_REPLACE) {
            p.colors[0].blend.enabled=true;
            p.colors[0].blend.src_factor_rgb=i==REPLAY_OVER?SG_BLENDFACTOR_SRC_ALPHA:SG_BLENDFACTOR_ONE;
            p.colors[0].blend.dst_factor_rgb=i==REPLAY_ADD?SG_BLENDFACTOR_ONE:SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            p.colors[0].blend.src_factor_alpha=SG_BLENDFACTOR_ONE;
            p.colors[0].blend.dst_factor_alpha=p.colors[0].blend.dst_factor_rgb;
        }
        f->pipeline[i]=sg_make_pipeline(&p);
        if(sg_query_pipeline_state(f->pipeline[i])!=SG_RESOURCESTATE_VALID) return RMGUI_REPLAY_BACKEND;
    }
    return sg_query_buffer_state(f->corners)==SG_RESOURCESTATE_VALID?RMGUI_REPLAY_OK:RMGUI_REPLAY_BACKEND;
}
static void draw(rmgui_replay_t *g,size_t index,size_t instances,int width,int height,sg_view destination)
{
    family_t *f=rmgui__replay_family_state(g,RMGUI_CMD_BACKDROP_RADIAL);
    item_t *item=&f->items[index];
    rmgui_rect_t clip=g->draws[index].clip;
    if(instances==1) clip=rmgui_rect_intersect(clip,item->bounds);
    clip=rmgui_rect_intersect(clip,(rmgui_rect_t){0,0,width,height});
    if(clip.w<=0||clip.h<=0) return;
    effect_uniforms_t *uniforms=&f->uniforms;
    uniforms->effect=item->effect;
    if(item->palette) for(int i=0;i<256;++i) {
        rmgui_color_t c=item->palette->colors[i];
        uniforms->palette[i]=(uint32_t)c.r|((uint32_t)c.g<<8)|((uint32_t)c.b<<16)|((uint32_t)c.a<<24);
    }
    rmgui__gpu_texture_t *src=item->source==UINT_MAX?&g->store->white:&g->store->textures[item->source];
    rmgui__gpu_texture_t *mask=item->mask==UINT_MAX?&g->store->white:&g->store->textures[item->mask];
    uniforms->effect.source_size[0]=src->width; uniforms->effect.source_size[1]=src->height;
    uniforms->effect.source_size[2]=mask->width; uniforms->effect.source_size[3]=mask->height;
    uniforms->effect.argument1[0]=destination.id!=0;
    uniforms->effect.argument1[1]=destination.id ?
        sg_query_image_desc(sg_query_view_desc(destination).texture.image).height : 0;
    uniforms->effect.argument1[2]=src->v_up?src->allocated_height:0;
    uniforms->effect.argument1[3]=mask->v_up?mask->allocated_height:0;
    struct { float bounds[4],viewport[4]; } geometry={
        {(float)clip.x,(float)clip.y,(float)clip.w,(float)clip.h},
        {(float)width,(float)height,g->y_sign,item->effect.control[0]==34?1.0f:0.0f}};
    sg_apply_viewport(0,0,width,height,true);
    sg_apply_scissor_rect(clip.x,clip.y,clip.w,clip.h,true);
    sg_apply_pipeline(f->pipeline[destination.id?REPLAY_REPLACE:item->blend]);
    sg_bindings bindings={.vertex_buffers={f->corners,g->instances},
        .vertex_buffer_offsets[1]=(int)(index*sizeof(replay_vertex_t)),
        .views={src->view,mask->view,destination.id?destination:g->store->white.view},.samplers[0]=g->samplers[0]};
    sg_apply_bindings(&bindings);
    sg_apply_uniforms(0,&(sg_range){&geometry,sizeof geometry});
    sg_apply_uniforms(1,&(sg_range){uniforms,sizeof *uniforms});
    sg_draw(0,6,(int)instances);
    ++g->pending_draws; g->pending_state_changes+=6;
}
static int snapshot_needed(const rmgui_replay_t *g,const item_t *item)
{
    return g->frame.exact_blend && item->blend!=REPLAY_ADD && !item->opaque &&
        !(item->effect.control[0]==RMGUI_CMD_PARTICLES && item->effect.light[3]==255);
}
static void consume(rmgui_replay_t *g,size_t first,size_t count,int width,int height)
{
    family_t *f=rmgui__replay_family_state(g,RMGUI_CMD_BACKDROP_RADIAL);
    for(size_t i=0;i<count;) {
        if(snapshot_needed(g,&f->items[first+i])) {
            sg_view snapshot=rmgui__replay_destread_snapshot(g,first+i,width,height);
            rmgui__replay_backdrop_exact(g,first+i,width,height,snapshot);
            ++i;continue;
        }
        size_t run=1;
        if(f->items[first+i].effect.control[0]==34)
            while(run<count-i && f->items[first+i+run].group==f->items[first+i].group &&
                !snapshot_needed(g,&f->items[first+i+run])) ++run;
        draw(g,first+i,run,width,height,(sg_view){0});
        i+=run;
    }
}
void rmgui__replay_backdrop_exact(rmgui_replay_t *g,size_t index,
    int width,int height,sg_view destination)
{ draw(g,index,1,width,height,destination); }
const replay_op_hooks_t rmgui__replay_backdrop_hooks={
    .preflight=preflight,.encode=encode,.consume=consume,
    .state_bytes=sizeof(family_t),.create=create,.release=release,
    .flags=REPLAY_OP_EXACT_BLEND,.prepare_root=rmgui__replay_destread_prepare_root,
    .consume_root=rmgui__replay_destread_consume_root
};
