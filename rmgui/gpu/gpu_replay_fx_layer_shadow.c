#include "gpu_replay_internal.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef RMGUI_GPU_LAYER_SHADOW_SHADER_HEADER
#define RMGUI_GPU_LAYER_SHADOW_SHADER_HEADER "gpu_replay_fx_layer_shadow_glsl430_300es.h"
#endif
#ifndef RMGUI_GPU_LAYER_SHADOW_SHADER_DESC
#define RMGUI_GPU_LAYER_SHADOW_SHADER_DESC rmgui_layer_shadow430_layer_shadow_shader_desc
#endif
#include RMGUI_GPU_LAYER_SHADOW_SHADER_HEADER

typedef struct {
    int64_t cosine, sine, sx, sy, du, dv, eu, ev, csx, csy, cdx, cdy;
    int w, h;
} shadow_map_t;
typedef struct {
    shadow_map_t map;
    rmgui_target_layer_shadow_args_t args;
    rmgui_rect_t box;
    unsigned texture;
    int element;
} shadow_plan_t;
typedef struct {
    sg_shader shader;
    sg_pipeline over, add;
    shadow_plan_t *plans;
} shadow_state_t;
typedef struct { float viewport[4], strip[4]; } shadow_vertex_uniform_t;
typedef struct {
    uint32_t origins[4];
    int32_t steps[4], shape[4], options[4], tint[4], source[4];
} shadow_fragment_uniform_t;
_Static_assert(sizeof(shadow_vertex_uniform_t)==32,"shadow vertex layout");
_Static_assert(sizeof(shadow_fragment_uniform_t)==96,"shadow fragment layout");

static int64_t floor_divide(int64_t a, int64_t b)
{
    return a/b-(a%b<0);
}

static int64_t map_product(int64_t a, int64_t b)
{
    return a*floor_divide(b,65536)+floor_divide(a*(b-floor_divide(b,65536)*65536),65536);
}

static shadow_map_t make_map(rmgui_rect_t r, const rmgui_layer_transform_t *t)
{
    shadow_map_t m={0};
    uint32_t turn=(uint32_t)t->rotation_turns_q16&65535u;
    m.cosine=rmgui_motion_sine((int32_t)((turn+16384u)&65535u));
    m.sine=rmgui_motion_sine((int32_t)turn);
    m.sx=t->scale_x_q16; m.sy=t->scale_y_q16;
    int64_t ix=INT64_C(4294967296)/m.sx, iy=INT64_C(4294967296)/m.sy;
    m.du=floor_divide(m.cosine*ix,65536); m.eu=floor_divide(m.sine*ix,65536);
    m.dv=-floor_divide(m.sine*iy,65536); m.ev=floor_divide(m.cosine*iy,65536);
    m.csx=(int64_t)r.w*32768+t->pivot_x_q16;
    m.csy=(int64_t)r.h*32768+t->pivot_y_q16;
    m.cdx=(int64_t)r.x*65536+m.csx+t->offset_x_q16;
    m.cdy=(int64_t)r.y*65536+m.csy+t->offset_y_q16;
    m.w=r.w; m.h=r.h;
    return m;
}

static rmgui_rect_t map_box(const shadow_map_t *m, rmgui_rect_t clip)
{
    int64_t lo_x=INT64_MAX, lo_y=INT64_MAX, hi_x=INT64_MIN, hi_y=INT64_MIN;
    for (int i=0;i<4;++i) {
        int64_t x=(int64_t)((i&1) ? m->w+1 : -1)*65536-m->csx;
        int64_t y=(int64_t)((i&2) ? m->h+1 : -1)*65536-m->csy;
        int64_t sx=map_product(m->sx,x), sy=map_product(m->sy,y);
        int64_t px=m->cdx+map_product(m->cosine,sx)-map_product(m->sine,sy);
        int64_t py=m->cdy+map_product(m->sine,sx)+map_product(m->cosine,sy);
        if (px<lo_x) lo_x=px;
        if (px>hi_x) hi_x=px;
        if (py<lo_y) lo_y=py;
        if (py>hi_y) hi_y=py;
    }
    lo_x=-floor_divide(32768-lo_x,65536); lo_y=-floor_divide(32768-lo_y,65536);
    hi_x=floor_divide(hi_x-32768,65536)+1; hi_y=floor_divide(hi_y-32768,65536)+1;
    if (lo_x<clip.x) lo_x=clip.x;
    if (lo_y<clip.y) lo_y=clip.y;
    if (hi_x>(int64_t)clip.x+clip.w) hi_x=(int64_t)clip.x+clip.w;
    if (hi_y>(int64_t)clip.y+clip.h) hi_y=(int64_t)clip.y+clip.h;
    if (hi_x<=lo_x || hi_y<=lo_y) return (rmgui_rect_t){0};
    return (rmgui_rect_t){(int)lo_x,(int)lo_y,(int)(hi_x-lo_x),(int)(hi_y-lo_y)};
}

static rmgui_replay_result_t plan(rmgui_replay_t *g, const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, const unsigned *map, shadow_plan_t out[2], size_t *count)
{
    *count=0;
    if (c->op!=RMGUI_CMD_LAYER_SHADOW || c->flags>1 || !map ||
        c->resource>=s->resource_count) return RMGUI_REPLAY_INVALID;
    rmgui_target_array_args_t a;
    memcpy(&a,c->data,sizeof a);
    if (!s->payload || a.offset>s->payload_bytes ||
        sizeof(out[0].args)>s->payload_bytes-a.offset) return RMGUI_REPLAY_INVALID;
    rmgui_target_layer_shadow_args_t args;
    memcpy(&args,s->payload+a.offset,sizeof args);
    const rmgui_layer_transform_t *t=&args.transform;
    const rmgui_layer_shadow_t *h=&args.shadow;
    if (t->scale_x_q16<256 || t->scale_y_q16<256 ||
        t->scale_x_q16>4194304 || t->scale_y_q16>4194304 ||
        t->filter<RMGUI_LAYER_FILTER_NEAREST || t->filter>RMGUI_LAYER_FILTER_BILINEAR ||
        h->blur_px<0 || h->blur_px>64 ||
        (h->mode!=RMGUI_DRAW_MODE_OVER && h->mode!=RMGUI_DRAW_MODE_ADD) ||
        c->rect.w<=0 || c->rect.h<=0 || c->rect.w>16384 || c->rect.h>16384)
        return RMGUI_REPLAY_INVALID;
    if (g->width>16384 || g->height>16384) {
        g->refused_operation="LAYER_SHADOW target extent exceeds 16384";
        return RMGUI_REPLAY_REFUSED;
    }
    const rmgui_draw_resource_t *resource=&s->resources[c->resource];
    unsigned texture=map[c->resource];
    if (resource->kind!=RMGUI_RESOURCE_SUBSTREAM || !resource->borrowed ||
        resource->width<c->rect.w || resource->height<c->rect.h ||
        (c->flags==0 && (texture>=g->store->texture_count || g->store->textures[texture].channels!=4)))
        return RMGUI_REPLAY_INVALID;
    shadow_state_t *state=rmgui__replay_family_state(g,c->op);
    if (!state || sg_query_shader_state(state->shader)!=SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(state->over)!=SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(state->add)!=SG_RESOURCESTATE_VALID ||
        (c->flags==0 && sg_query_view_state(g->store->textures[texture].view)!=SG_RESOURCESTATE_VALID))
        return RMGUI_REPLAY_BACKEND;
    if (t->opacity==0) return RMGUI_REPLAY_OK;
    rmgui_rect_t clip=rmgui_rect_intersect(c->clip,g->damage);
    clip=rmgui_rect_intersect(clip,(rmgui_rect_t){0,0,g->width,g->height});
    if (clip.w<=0 || clip.h<=0) return RMGUI_REPLAY_OK;
    shadow_map_t element=make_map(c->rect,t);
    for (int pass=0;pass<2;++pass) {
        if ((pass==0 && h->color.a==0) || (pass==1 && c->flags==1)) continue;
        shadow_plan_t p={.map=element,.args=args,.texture=texture,.element=pass};
        if (pass==0) {
            int margin=3*h->blur_px;
            p.map.w+=2*margin; p.map.h+=2*margin;
            p.map.csx+=(int64_t)margin*65536; p.map.csy+=(int64_t)margin*65536;
            p.map.cdx+=(int64_t)h->offset_x*65536;
            p.map.cdy+=(int64_t)h->offset_y*65536;
        }
        p.box=map_box(&p.map,clip);
        if (p.box.w>0 && p.box.h>0) out[(*count)++]=p;
    }
    if (*count>g->desc.instances-g->draw_count)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_INSTANCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t preflight(rmgui_replay_t *g, const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, const unsigned *map)
{
    shadow_plan_t plans[2]; size_t count;
    return plan(g,s,c,map,plans,&count);
}

static rmgui_replay_result_t encode(rmgui_replay_t *g, const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, const unsigned *map)
{
    shadow_plan_t plans[2]; size_t count;
    rmgui_replay_result_t result=plan(g,s,c,map,plans,&count);
    if (result!=RMGUI_REPLAY_OK) return result;
    shadow_state_t *state=rmgui__replay_family_state(g,c->op);
    for (size_t i=0;i<count;++i) {
        size_t slot=g->draw_count++;
        state->plans[slot]=plans[i];
        g->draws[slot]=(replay_draw_t){.clip=plans[i].box,.texture=plans[i].texture};
    }
    return RMGUI_REPLAY_OK;
}

static void split64(uint32_t *out, int64_t n)
{
    out[0]=(uint32_t)n; out[1]=(uint32_t)((uint64_t)n>>32);
}

static void consume(rmgui_replay_t *g, size_t first, size_t count, int width, int height)
{
    shadow_state_t *state=rmgui__replay_family_state(g,RMGUI_CMD_LAYER_SHADOW);
    sg_apply_viewport(0,0,width,height,true);
    for (size_t i=first;i<first+count;++i) {
        const shadow_plan_t *p=&state->plans[i];
        const shadow_map_t *m=&p->map;
        const rmgui_layer_shadow_t *h=&p->args.shadow;
        const rmgui_layer_transform_t *t=&p->args.transform;
        const rmgui__gpu_texture_t *texture=&g->store->textures[p->element ? p->texture : 0];
        int r=h->corner_radius;
        if (r<0) r=0;
        int least=p->map.w-(!p->element ? 6*h->blur_px : 0);
        int source_h=p->map.h-(!p->element ? 6*h->blur_px : 0);
        if (source_h<least) least=source_h;
        if (r>least/2) r=least/2;
        shadow_fragment_uniform_t f={
            .steps={(int32_t)m->du,(int32_t)m->dv,p->box.x,0},
            .shape={p->map.w-(!p->element ? 6*h->blur_px : 0),source_h,r,h->blur_px},
            .options={t->filter==RMGUI_LAYER_FILTER_BILINEAR,t->opacity,
                h->mode==RMGUI_DRAW_MODE_ADD,p->element},
            .tint={h->color.r,h->color.g,h->color.b,h->color.a},
            .source={texture->width,texture->height,texture->v_up ? texture->allocated_height : 0,0}};
        sg_apply_pipeline(!p->element && h->mode==RMGUI_DRAW_MODE_ADD ? state->add : state->over);
        sg_apply_bindings(&(sg_bindings){.vertex_buffers[0]=g->corners,
            .views[0]=texture->view,.samplers[0]=g->samplers[0]});
        sg_apply_scissor_rect(p->box.x,p->box.y,p->box.w,p->box.h,true);
        for (int y=p->box.y;y<p->box.y+p->box.h;++y) {
            int64_t dx=(int64_t)p->box.x*65536+32768-m->cdx;
            int64_t dy=(int64_t)y*65536+32768-m->cdy;
            split64(f.origins,m->csx+map_product(m->du,dx)+map_product(m->eu,dy));
            split64(f.origins+2,m->csy+map_product(m->dv,dx)+map_product(m->ev,dy));
            shadow_vertex_uniform_t v={{(float)width,(float)height,g->y_sign,0},
                {(float)p->box.x,(float)y,(float)p->box.w,1}};
            sg_apply_uniforms(0,&(sg_range){&v,sizeof v});
            sg_apply_uniforms(1,&(sg_range){&f,sizeof f});
            sg_draw(0,6,1);
            ++g->pending_draws;
        }
        g->pending_state_changes+=3;
    }
}

static void release(rmgui_replay_t *g, void *data)
{
    (void)g;
    shadow_state_t *s=data;
    if (s->over.id) sg_destroy_pipeline(s->over);
    if (s->add.id) sg_destroy_pipeline(s->add);
    if (s->shader.id) sg_destroy_shader(s->shader);
    free(s->plans);
    memset(s,0,sizeof *s);
}

static rmgui_replay_result_t create(rmgui_replay_t *g, void *data)
{
    shadow_state_t *s=data;
    if (g->desc.instances>SIZE_MAX/sizeof *s->plans) return RMGUI_REPLAY_ARGS;
    s->plans=calloc(g->desc.instances,sizeof *s->plans);
    if (!s->plans) return RMGUI_REPLAY_BACKEND;
    const sg_shader_desc *shader=RMGUI_GPU_LAYER_SHADOW_SHADER_DESC(sg_query_backend());
    if (!shader) return RMGUI_REPLAY_BACKEND;
    s->shader=sg_make_shader(shader);
    if (sg_query_shader_state(s->shader)!=SG_RESOURCESTATE_VALID) return RMGUI_REPLAY_BACKEND;
    for (int add=0;add<2;++add) {
        sg_pipeline pipeline=sg_make_pipeline(&(sg_pipeline_desc){
            .shader=s->shader,.layout.attrs[0].format=SG_VERTEXFORMAT_FLOAT2,
            .depth.pixel_format=SG_PIXELFORMAT_NONE,.sample_count=1,
            .colors[0]={.pixel_format=SG_PIXELFORMAT_RGBA8,.blend={.enabled=true,
                .src_factor_rgb=SG_BLENDFACTOR_ONE,.src_factor_alpha=SG_BLENDFACTOR_ONE,
                .dst_factor_rgb=add ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .dst_factor_alpha=add ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}},
            .label="rmgui-layer-shadow"});
        if (add) s->add=pipeline; else s->over=pipeline;
        if (sg_query_pipeline_state(pipeline)!=SG_RESOURCESTATE_VALID) return RMGUI_REPLAY_BACKEND;
    }
    return RMGUI_REPLAY_OK;
}

/* LAYER_SHADOW: analytic GPU mask, then the recursively rendered child, in order. */
const replay_op_hooks_t rmgui__replay_layer_shadow_hooks={
    .preflight=preflight,.encode=encode,.consume=consume,
    .state_bytes=sizeof(shadow_state_t),.create=create,.release=release
};
