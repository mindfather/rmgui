#include "native_effects.h"
#include "native_frame.h"
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "native_programs_glsl410_300es.h"
#include "native_programs_glsl330.h"

enum { EFFECT_TILE, EFFECT_EMBOSS, EFFECT_PARTICLE, EFFECT_STREAK, EFFECT_MASK, EFFECT_TILE_PAIR };
typedef struct {
    sg_shader shader;
    sg_pipeline pipelines[4];
    sg_buffer corners;
    sg_sampler nearest, linear;
} effects_program_t;
typedef struct { int64_t left, top, right, bottom; } effects_box_t;

static int64_t effects_max(int64_t a, int64_t b) { return a>b ? a : b; }
static int64_t effects_min(int64_t a, int64_t b) { return a<b ? a : b; }
static int64_t effects_floor_q16(int64_t n) { return n/65536-(n%65536<0); }
static int64_t effects_round_div(int64_t n, int64_t d)
{ return n<0 ? -((-n+d/2)/d) : (n+d/2)/d; }
static int64_t effects_mod(int64_t n, int64_t d)
{ int64_t r=n%d; return r<0 ? r+d : r; }

static int effects_clip(const rmgui__native_context_t *c, effects_box_t *b)
{
    const rmgui_rect_t clip=c->command->clip;
    b->left=effects_max(effects_max(b->left,clip.x),0);
    b->top=effects_max(effects_max(b->top,clip.y),0);
    b->right=effects_min(effects_min(b->right,(int64_t)clip.x+clip.w),c->width);
    b->bottom=effects_min(effects_min(b->bottom,(int64_t)clip.y+clip.h),c->height);
    return clip.w>0 && clip.h>0 && b->right>b->left && b->bottom>b->top;
}

static void effects_arguments(const rmgui__native_context_t *c, void *out, size_t size)
{
    rmgui_target_array_args_t array;
    memcpy(&array,c->command->data,sizeof array);
    memcpy(out,c->stream->payload+array.offset,size);
}

static uint32_t effects_color(rmgui_color_t color)
{
    return (uint32_t)color.r | (uint32_t)color.g<<8 |
        (uint32_t)color.b<<16 | (uint32_t)color.a<<24;
}

static int effects_fuse_tile(rmgui__native_context_t *c,
    const rmgui__native_instance_t *instance, rmgui__gpu_slot_id source,
    rmgui__gpu_slot_id mask, rmgui__native_blend_t blend)
{
    rmgui__native_writer_t *w=c->writer;
    if (w->counting || instance->flags%256!=EFFECT_TILE || mask!=RMGUI_GPU_SLOT_WHITE ||
        instance->p1[0] || w->run_count<=w->run_boundary || !w->instance_count) return 0;
    rmgui__native_run_t *last=&w->runs[w->run_count-1];
    rmgui__native_instance_t *previous=&w->instances[w->instance_count-1];
    if (last->count!=1 || last->first+1!=w->instance_count || last->key.target!=c->target ||
        rmgui__gpu_compare(c->store,previous->rect,instance->rect,sizeof instance->rect)) return 0;
    unsigned kind=previous->flags%256;
    if (last->key.program==RMGUI_NATIVE_PROGRAM_FIELD && last->key.blend==RMGUI_NATIVE_BLEND_OVER &&
        blend==RMGUI_NATIVE_BLEND_PREMULTIPLIED && previous->tint && (kind==5 || kind==6)) {
        if (kind==5) {
            last->key.source=source;
            previous->uv[1]=instance->p0[0]; previous->uv[2]=instance->p0[1];
        } else {
            last->key.mask=source;
            previous->p1[0]=instance->p0[0]; previous->p1[1]=instance->p0[1];
        }
        previous->flags=(previous->flags&~255u)|(kind+1);
        last->class_mask|=1u<<5;
        return 1;
    }
    if (last->key.program!=RMGUI_NATIVE_PROGRAM_EFFECTS || blend!=RMGUI_NATIVE_BLEND_ADD ||
        last->key.blend!=blend || last->key.mask!=RMGUI_GPU_SLOT_WHITE ||
        kind!=EFFECT_TILE || previous->p1[0]) return 0;
    previous->flags=(previous->flags&~255u)|EFFECT_TILE_PAIR;
    previous->p1[0]=instance->p0[0]; previous->p1[1]=instance->p0[1];
    last->key.mask=source;
    return 1;
}

static rmgui_native_result_t effects_append(rmgui__native_context_t *c,
    rmgui__native_instance_t *instance, effects_box_t bounds,
    rmgui__gpu_slot_id source, rmgui__gpu_slot_id mask,
    rmgui__native_blend_t blend, rmgui__native_sampler_t mask_sampler)
{
    if (!effects_clip(c,&bounds)) return RMGUI_NATIVE_OK;
    if (bounds.right>16777216 || bounds.bottom>16777216) return RMGUI_NATIVE_REFUSED;
    instance->rect[0]=(float)bounds.left; instance->rect[1]=(float)bounds.top;
    instance->rect[2]=(float)(bounds.right-bounds.left);
    instance->rect[3]=(float)(bounds.bottom-bounds.top);
    instance->flags|=(uint32_t)blend<<RMGUI_NATIVE_BLEND_SHIFT;
    if (effects_fuse_tile(c,instance,source,mask,blend)) return RMGUI_NATIVE_OK;
    size_t first=c->writer->instance_count;
    rmgui__native_instance_t *out=NULL;
    rmgui_native_result_t result=rmgui__native_write_instances(c->writer,1,&out);
    if (result!=RMGUI_NATIVE_OK) return result;
    if (out) *out=*instance;
    rmgui__native_run_key_t key={.program=RMGUI_NATIVE_PROGRAM_EFFECTS,
        .blend=blend,.target=c->target,.source=source,.mask=mask,
        .sampler=RMGUI_NATIVE_NEAREST,.mask_sampler=mask_sampler,
        .alpha=instance->flags%256==EFFECT_TILE ? RMGUI_NATIVE_PREMULTIPLIED_RGBA : RMGUI_NATIVE_STRAIGHT_RGBA};
    return rmgui__native_batch_append(c,&key,first,1,1u<<5);
}

static void effects_mask_mapping(rmgui__native_instance_t *v,
    const rmgui_draw_command_t *cmd, effects_box_t bounds,
    const rmgui__gpu_store_view_t *mask)
{
    double sx=(double)mask->width/cmd->rect.w,sy=(double)mask->height/cmd->rect.h;
    v->uv[0]=(float)((bounds.left-(int64_t)cmd->rect.x)*sx);
    v->uv[1]=(float)((bounds.top-(int64_t)cmd->rect.y)*sy);
    v->uv[2]=(float)sx; v->uv[3]=(float)sy;
}

static int effects_view(const rmgui__native_context_t *c, uint32_t resource,
    rmgui__gpu_store_view_t *view)
{
    if (c->writer->counting) {
        const rmgui_draw_resource_t *r=&c->stream->resources[resource];
        *view=(rmgui__gpu_store_view_t){.width=r->width,.height=r->height,
            .representation=r->kind==RMGUI_RESOURCE_PINNED_MASK ?
                RMGUI_NATIVE_R8 : RMGUI_NATIVE_PREMULTIPLIED_RGBA};
        return 1;
    }
    return rmgui__gpu_store_view(c->store,c->resource_map[resource],view);
}

static rmgui_native_result_t effects_field(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    effects_box_t bounds={cmd->rect.x,cmd->rect.y,
        (int64_t)cmd->rect.x+cmd->rect.w,(int64_t)cmd->rect.y+cmd->rect.h};
    if (cmd->rect.w<=0 || cmd->rect.h<=0 || !effects_clip(c,&bounds)) return RMGUI_NATIVE_OK;
    rmgui__native_instance_t v={0};
    rmgui__gpu_slot_id source=RMGUI_GPU_SLOT_WHITE,mask=RMGUI_GPU_SLOT_WHITE;
    rmgui__gpu_store_view_t mask_view={0};
    uint32_t mask_resource=UINT32_MAX;
    if (cmd->op==RMGUI_CMD_BACKDROP_TILE) {
        rmgui_target_backdrop_tile_args_t args;
        rmgui__gpu_store_view_t image;
        effects_arguments(c,&args,sizeof args);
        source=c->resource_map[cmd->resource];
        if (!effects_view(c,cmd->resource,&image) || image.width<=0 || image.height<=0 ||
            image.representation==RMGUI_NATIVE_R8) return RMGUI_NATIVE_REFUSED;
        v.flags=EFFECT_TILE;
        v.p0[0]=(float)effects_mod(bounds.left-cmd->rect.x+args.offset_x,image.width);
        v.p0[1]=(float)effects_mod(bounds.top-cmd->rect.y+args.offset_y,image.height);
        if (args.shape_resource!=UINT32_MAX) {
            mask_resource=args.shape_resource;
            mask=c->resource_map[mask_resource];
            v.p1[0]=1;
        }
    } else {
        mask_resource=cmd->resource;
        mask=c->resource_map[mask_resource];
        v.flags=cmd->op==RMGUI_CMD_EMBOSS ? EFFECT_EMBOSS : EFFECT_MASK;
    }
    if (mask_resource!=UINT32_MAX) {
        if (!effects_view(c,mask_resource,&mask_view) ||
            mask_view.representation!=RMGUI_NATIVE_R8 || mask_view.width<=0 || mask_view.height<=0)
            return RMGUI_NATIVE_REFUSED;
        effects_mask_mapping(&v,cmd,bounds,&mask_view);
    }
    if (cmd->op==RMGUI_CMD_EMBOSS) {
        static const int step[8][2]={{0,-1},{1,-1},{1,0},{1,1},{0,1},{-1,1},{-1,0},{-1,-1}};
        rmgui_target_emboss_args_t args;
        effects_arguments(c,&args,sizeof args);
        if (args.depth_px<=0 || (unsigned)args.direction>RMGUI_EMBOSS_LIGHT_NW ||
            (unsigned)args.relief>RMGUI_EMBOSS_RECESSED) return RMGUI_NATIVE_REFUSED;
        /* Half-pixel device centers and mask centers stay exact below 2^23;
         * each nearest-map product must fit the shader's signed 32-bit int. */
        enum { exact_center_limit=8388607 };
        if (bounds.right>exact_center_limit || bounds.bottom>exact_center_limit ||
            cmd->rect.w>exact_center_limit || cmd->rect.h>exact_center_limit ||
            mask_view.width>exact_center_limit || mask_view.height>exact_center_limit ||
            (int64_t)(cmd->rect.w-1)*mask_view.width>INT32_MAX ||
            (int64_t)(cmd->rect.h-1)*mask_view.height>INT32_MAX)
            return RMGUI_NATIVE_REFUSED;
        v.uv[0]=(float)(bounds.left-(int64_t)cmd->rect.x);
        v.uv[1]=(float)(bounds.top-(int64_t)cmd->rect.y);
        v.uv[2]=(float)cmd->rect.w; v.uv[3]=(float)cmd->rect.h;
        v.p0[0]=(float)(step[args.direction][0]*effects_min(args.depth_px,cmd->rect.w));
        v.p0[1]=(float)(step[args.direction][1]*effects_min(args.depth_px,cmd->rect.h));
        rmgui_color_t colors[2]={args.relief==RMGUI_EMBOSS_RAISED ? args.light : args.dark,
            args.relief==RMGUI_EMBOSS_RAISED ? args.dark : args.light};
        for (unsigned i=0;i<2;++i) {
            if (colors[i].a) {
                v.tint=effects_color(colors[i]);
                rmgui_native_result_t result=effects_append(c,&v,bounds,source,mask,
                    RMGUI_NATIVE_BLEND_OVER,RMGUI_NATIVE_NEAREST);
                if (result!=RMGUI_NATIVE_OK) return result;
            }
            v.p0[0]=-v.p0[0]; v.p0[1]=-v.p0[1];
        }
        return RMGUI_NATIVE_OK;
    }
    rmgui__native_blend_t blend=cmd->flags ? RMGUI_NATIVE_BLEND_ADD : RMGUI_NATIVE_BLEND_PREMULTIPLIED;
    if (cmd->op==RMGUI_CMD_MASK_FILL) {
        rmgui_target_basic_args_t args;
        memcpy(&args,cmd->data,sizeof args);
        if (!args.color.a) return RMGUI_NATIVE_OK;
        v.tint=effects_color(args.color); blend=RMGUI_NATIVE_BLEND_OVER;
    }
    return effects_append(c,&v,bounds,source,mask,blend,RMGUI_NATIVE_NEAREST);
}

static rmgui_native_result_t effects_particles(rmgui__native_context_t *c)
{
    rmgui_target_particles_args_t args;
    effects_arguments(c,&args,sizeof args);
    for (size_t i=0;i<args.count;++i) {
        rmgui_particle_t p;
        memcpy(&p,c->stream->payload+args.pool_offset+i*sizeof p,sizeof p);
        if (!p.life_ms) continue;
        int64_t keep=65536-(int64_t)rmgui_motion_ease(args.fade,p.age_ms,p.life_ms);
        keep=effects_max(0,effects_min(keep,65536));
        p.color.a=(uint8_t)((p.color.a*keep+32768)/65536);
        if (!p.color.a) continue;
        int64_t x=effects_floor_q16(p.x_q16),y=effects_floor_q16(p.y_q16);
        effects_box_t bounds;
        rmgui__native_instance_t v={.tint=effects_color(p.color),.flags=EFFECT_PARTICLE};
        if (p.shape==RMGUI_PARTICLE_SHAPE_STREAK) {
            int64_t x1=effects_floor_q16((int64_t)p.x_q16-
                effects_round_div((int64_t)p.vx_q16*args.streak_ms,1000));
            int64_t y1=effects_floor_q16((int64_t)p.y_q16-
                effects_round_div((int64_t)p.vy_q16*args.streak_ms,1000));
            bounds=(effects_box_t){effects_min(x,x1),effects_min(y,y1),
                effects_max(x,x1)+1,effects_max(y,y1)+1};
            if (!effects_clip(c,&bounds)) continue;
            v.flags=EFFECT_STREAK;
            v.p0[0]=(float)(x-bounds.left)+0.5f; v.p0[1]=(float)(y-bounds.top)+0.5f;
            v.p0[2]=(float)(x1-bounds.left)+0.5f; v.p0[3]=(float)(y1-bounds.top)+0.5f;
        } else {
            int64_t w=p.w,h=p.h;
            if (p.shape==RMGUI_PARTICLE_SHAPE_RECT) {
                int32_t turn=(int32_t)effects_mod((int64_t)p.spin_turns_q16+16384,65536);
                int64_t cosine=rmgui_motion_sine(turn);
                if (cosine<0) cosine=-cosine;
                w=effects_max(1,(w*cosine+32768)/65536);
            } else if (p.shape!=RMGUI_PARTICLE_SHAPE_DOT) return RMGUI_NATIVE_REFUSED;
            if (!w || !h) continue;
            bounds=(effects_box_t){x-w/2,y-h/2,x-w/2+w,y-h/2+h};
        }
        rmgui_native_result_t result=effects_append(c,&v,bounds,RMGUI_GPU_SLOT_WHITE,
            RMGUI_GPU_SLOT_WHITE,c->command->flags ? RMGUI_NATIVE_BLEND_ADD : RMGUI_NATIVE_BLEND_OVER,
            RMGUI_NATIVE_NEAREST);
        if (result!=RMGUI_NATIVE_OK) return result;
    }
    return RMGUI_NATIVE_OK;
}

static rmgui_native_result_t effects_encode(rmgui__native_context_t *c)
{
    switch (c->command->op) {
    case RMGUI_CMD_BACKDROP_TILE:
    case RMGUI_CMD_PARTICLES:
        if (c->command->flags>1) return RMGUI_NATIVE_REFUSED;
        break;
    case RMGUI_CMD_EMBOSS:
    case RMGUI_CMD_MASK_FILL:
        if (c->command->flags) return RMGUI_NATIVE_REFUSED;
        break;
    default: return RMGUI_NATIVE_REFUSED;
    }
    return c->command->op==RMGUI_CMD_PARTICLES ? effects_particles(c) : effects_field(c);
}

/* Count exactly the visible field/particle instances, without GPU work. */
rmgui_native_result_t rmgui__native_effects_preflight(rmgui__native_context_t *c)
{ return effects_encode(c); }
/* Encode validated fields in painter order into the fixed common writer. */
rmgui_native_result_t rmgui__native_effects_encode(rmgui__native_context_t *c)
{ return effects_encode(c); }

/* Create all field program resources outside passes; release cleans partial failure. */
rmgui_native_result_t rmgui__native_effects_program_create(rmgui_native_t *g)
{
    void **state=rmgui__native_effect_state(g,0);
    effects_program_t *p=calloc(1,sizeof *p);
    if (!p) return RMGUI_NATIVE_BACKEND;
    *state=p;
    const sg_shader_desc *reflection=rmgui_native410_effects_shader_desc(sg_query_backend());
    if (!reflection) return RMGUI_NATIVE_BACKEND;
    sg_shader_desc shader=*reflection;
    if (sg_query_backend()==SG_BACKEND_GLCORE) {
        shader.vertex_func.source=(const char *)rmgui_native410_native_effects_vs_source_glsl330;
        shader.fragment_func.source=(const char *)rmgui_native410_native_effects_fs_source_glsl330;
    }
    p->shader=sg_make_shader(&shader);
    static const float corners[]={0,0,1,0,0,1,0,1,1,0,1,1};
    p->corners=sg_make_buffer(&(sg_buffer_desc){.data={corners,sizeof corners}});
    p->nearest=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_NEAREST,
        .mag_filter=SG_FILTER_NEAREST,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    p->linear=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_LINEAR,
        .mag_filter=SG_FILTER_LINEAR,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    for (unsigned blend=RMGUI_NATIVE_BLEND_OVER;blend<=RMGUI_NATIVE_BLEND_PREMULTIPLIED;++blend) {
        sg_pipeline_desc desc={.shader=p->shader,.sample_count=1,
            .depth.pixel_format=SG_PIXELFORMAT_NONE,
            .layout={.buffers={[0]={.stride=2*sizeof(float)},
                [1]={.stride=sizeof(rmgui__native_instance_t),.step_func=SG_VERTEXSTEP_PER_INSTANCE}},
                .attrs={[0]={.buffer_index=0,.format=SG_VERTEXFORMAT_FLOAT2},
                    [1]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,rect),.format=SG_VERTEXFORMAT_FLOAT4},
                    [2]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,uv),.format=SG_VERTEXFORMAT_FLOAT4},
                    [3]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,tint),.format=SG_VERTEXFORMAT_UBYTE4N},
                    [4]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,flags),.format=SG_VERTEXFORMAT_UINT},
                    [5]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,p0),.format=SG_VERTEXFORMAT_FLOAT4},
                    [6]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,p1),.format=SG_VERTEXFORMAT_FLOAT4}}},
            .colors[0]={.pixel_format=SG_PIXELFORMAT_RGBA8,.blend={.enabled=true,
                .src_factor_rgb=blend==RMGUI_NATIVE_BLEND_OVER ? SG_BLENDFACTOR_SRC_ALPHA : SG_BLENDFACTOR_ONE,
                .dst_factor_rgb=blend==RMGUI_NATIVE_BLEND_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .src_factor_alpha=SG_BLENDFACTOR_ONE,
                .dst_factor_alpha=blend==RMGUI_NATIVE_BLEND_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}},
            .label="rmgui-native-effects"};
        p->pipelines[blend]=sg_make_pipeline(&desc);
        if (sg_query_pipeline_state(p->pipelines[blend])!=SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
    }
    return sg_query_shader_state(p->shader)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(p->corners)==SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(p->nearest)==SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(p->linear)==SG_RESOURCESTATE_VALID ? RMGUI_NATIVE_OK : RMGUI_NATIVE_BACKEND;
}

/* Destroy only this module's create-time resources; NULL substate is harmless. */
void rmgui__native_effects_program_release(rmgui_native_t *g)
{
    void **state=rmgui__native_effect_state(g,0);
    effects_program_t *p=*state;
    if (!p) return;
    for (unsigned i=0;i<4;++i) if (p->pipelines[i].id) sg_destroy_pipeline(p->pipelines[i]);
    if (p->corners.id) sg_destroy_buffer(p->corners);
    if (p->nearest.id) sg_destroy_sampler(p->nearest);
    if (p->linear.id) sg_destroy_sampler(p->linear);
    if (p->shader.id) sg_destroy_shader(p->shader);
    free(p); *state=NULL;
}

/* No parameter upload: all effects metadata fits the common instance attributes. */
rmgui_native_result_t rmgui__native_effects_program_upload(rmgui_native_t *g)
{
    g->pending_stats.gpu_bytes[7]+=12*sizeof(float);
    return RMGUI_NATIVE_OK;
}

/* Submit a scheduled effects run; source and mask never sample the attachment. */
void rmgui__native_effects_program_draw(rmgui_native_t *g,
    const rmgui__native_pass_t *pass,const rmgui__native_run_t *run)
{
    effects_program_t *p=*rmgui__native_effect_state(g,0);
    rmgui__gpu_store_view_t source,mask;
    if (!rmgui__gpu_store_view(g->store,run->key.source,&source) ||
        !rmgui__gpu_store_view(g->store,run->key.mask,&mask)) return;
    float vertex[4]={(float)pass->width,(float)pass->height,
        sg_query_features().origin_top_left ? -1.0f : 1.0f,0};
    float fragment[12]={(float)source.allocated_width,(float)source.allocated_height,
        (float)source.width,(float)source.height,
        (float)mask.allocated_width,(float)mask.allocated_height,(float)mask.width,(float)mask.height,
        (float)source.v_up,(float)mask.v_up,0,0};
    sg_apply_pipeline(p->pipelines[run->key.blend]);
    sg_apply_uniforms(0,&(sg_range){vertex,sizeof vertex});
    sg_apply_uniforms(1,&(sg_range){fragment,sizeof fragment});
    sg_apply_bindings(&(sg_bindings){.vertex_buffers={p->corners,g->instance_buffer},
        .vertex_buffer_offsets[1]=(int)(run->first*sizeof(rmgui__native_instance_t)),
        .views={source.view,mask.view},.samplers={p->nearest,
            run->key.mask_sampler==RMGUI_NATIVE_LINEAR ? p->linear : p->nearest}});
    sg_draw(0,6,(int)run->count);
    ++g->pending_stats.pipeline_changes; ++g->pending_stats.binding_changes;
    ++g->pending_stats.draws;
}
