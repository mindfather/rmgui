#include "gpu_replay_internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifndef RMGUI_GPU_GRADIENT_SHADER_HEADER
#define RMGUI_GPU_GRADIENT_SHADER_HEADER "gpu_replay_fx_gradient_glsl430_300es.h"
#endif
#include RMGUI_GPU_GRADIENT_SHADER_HEADER

typedef struct {
    sg_shader shader;
    sg_pipeline pipelines[2];
    rmgui_gradient_gradient_fragment_t *records;
} gradient_state_t;

/* Both gradient opcodes share fixed create-time storage and GPU resources. */
extern const replay_op_hooks_t rmgui__replay_gradient_hooks;

static rmgui_replay_result_t gradient_refuse(rmgui_replay_t *g, unsigned op)
{
    g->refused_operation = op == RMGUI_CMD_GRADIENT_LINEAR ?
        "GRADIENT_LINEAR" : "GRADIENT_RADIAL";
    return RMGUI_REPLAY_REFUSED;
}

static int gradient_payload(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, rmgui_target_gradient_args_t *a)
{
    rmgui_target_array_args_t array;
    memcpy(&array,c->data,sizeof array);
    if (array.offset > s->payload_bytes ||
        sizeof *a > s->payload_bytes-array.offset || !s->payload) return 0;
    memcpy(a,s->payload+array.offset,sizeof *a);
    if (a->count < 1 || a->count > 16 || a->stops_offset > s->payload_bytes ||
        (size_t)a->count*sizeof(rmgui_gradient_stop_t) > s->payload_bytes-a->stops_offset ||
        c->flags > 1) return 0;
    uint16_t previous = 0;
    for (int i=0;i<a->count;++i) {
        rmgui_gradient_stop_t stop;
        memcpy(&stop,s->payload+a->stops_offset+(size_t)i*sizeof stop,sizeof stop);
        if (i && stop.pos < previous) return 0;
        previous=stop.pos;
    }
    if (c->op == RMGUI_CMD_GRADIENT_LINEAR)
        return a->from.x_q16 != a->to.x_q16 || a->from.y_q16 != a->to.y_q16;
    return c->op == RMGUI_CMD_GRADIENT_RADIAL && a->to.x_q16 > 0 && a->to.y_q16 > 0;
}

static rmgui_rect_t gradient_intersect(rmgui_rect_t a, rmgui_rect_t b)
{
    int64_t x = a.x > b.x ? a.x : b.x, y = a.y > b.y ? a.y : b.y;
    int64_t right = (int64_t)a.x+a.w, bottom = (int64_t)a.y+a.h;
    int64_t br = (int64_t)b.x+b.w, bb = (int64_t)b.y+b.h;
    if (br < right) right=br;
    if (bb < bottom) bottom=bb;
    if (a.w <= 0 || a.h <= 0 || b.w <= 0 || b.h <= 0 || right <= x || bottom <= y)
        return (rmgui_rect_t){0,0,0,0};
    return (rmgui_rect_t){(int)x,(int)y,(int)(right-x),(int)(bottom-y)};
}

static rmgui_rect_t gradient_bounds(rmgui_replay_t *g, const rmgui_draw_command_t *c)
{
    rmgui_rect_t box=gradient_intersect((rmgui_rect_t){0,0,g->width,g->height},c->rect);
    box=gradient_intersect(box,c->clip);
    return gradient_intersect(box,g->damage);
}

static rmgui_replay_result_t gradient_preflight(rmgui_replay_t *g,
    const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c, const unsigned *map)
{
    (void)map;
    rmgui_target_gradient_args_t a;
    if (!gradient_payload(s,c,&a)) return RMGUI_REPLAY_INVALID;
    if (g->width > 8388608 || g->height > 8388608) return gradient_refuse(g,c->op);
    gradient_state_t *state=rmgui__replay_family_state(g,c->op);
    if (!state || !state->records || sg_query_shader_state(state->shader) != SG_RESOURCESTATE_VALID)
        return RMGUI_REPLAY_BACKEND;
    for (int i=0;i<2;++i)
        if (sg_query_pipeline_state(state->pipelines[i]) != SG_RESOURCESTATE_VALID)
            return RMGUI_REPLAY_BACKEND;
    return RMGUI_REPLAY_OK;
}

static void gradient_bits(int *out, uint32_t value)
{
    _Static_assert(sizeof(int) == sizeof(uint32_t), "shader uniform word size");
    memcpy(out,&value,sizeof value);
}

static rmgui_replay_result_t gradient_encode(rmgui_replay_t *g,
    const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c, const unsigned *map)
{
    rmgui_replay_result_t result=gradient_preflight(g,s,c,map);
    if (result != RMGUI_REPLAY_OK) return result;
    rmgui_rect_t box=gradient_bounds(g,c);
    if (box.w <= 0 || box.h <= 0) return RMGUI_REPLAY_OK;
    if (g->draw_count >= g->desc.instances)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_INSTANCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    rmgui_target_gradient_args_t a;
    if (!gradient_payload(s,c,&a)) return RMGUI_REPLAY_INVALID;
    rmgui_gradient_gradient_fragment_t record={0};
    gradient_bits(&record.origin_bits[0],(uint32_t)a.from.x_q16);
    gradient_bits(&record.origin_bits[1],(uint32_t)a.from.y_q16);
    int radial=c->op == RMGUI_CMD_GRADIENT_RADIAL;
    int64_t dx=radial ? a.to.x_q16 : (int64_t)a.to.x_q16-a.from.x_q16;
    int64_t dy=radial ? a.to.y_q16 : (int64_t)a.to.y_q16-a.from.y_q16;
    gradient_bits(&record.delta_bits[0],(uint32_t)(dx < 0 ? -dx : dx));
    gradient_bits(&record.delta_bits[1],(uint32_t)(dy < 0 ? -dy : dy));
    record.delta_bits[2]=dx < 0; record.delta_bits[3]=dy < 0;
    record.options_bits[0]=radial; record.options_bits[1]=a.count;
    for (int i=0;i<a.count;++i) {
        rmgui_gradient_stop_t stop;
        memcpy(&stop,s->payload+a.stops_offset+(size_t)i*sizeof stop,sizeof stop);
        record.stop_bits[i][0]=stop.pos;
        gradient_bits(&record.stop_bits[i][1],(uint32_t)stop.color.r |
            ((uint32_t)stop.color.g << 8) | ((uint32_t)stop.color.b << 16) |
            ((uint32_t)stop.color.a << 24));
    }
    gradient_state_t *state=rmgui__replay_family_state(g,c->op);
    replay_draw_t draw={0};
    draw.clip=box; draw.blend=c->flags; draw.hooks=&rmgui__replay_gradient_hooks;
    draw.kind=c->op;
    draw.vertex.rect[0]=(float)box.x; draw.vertex.rect[1]=(float)box.y;
    draw.vertex.rect[2]=(float)box.w; draw.vertex.rect[3]=(float)box.h;
    state->records[g->draw_count]=record;
    g->draws[g->draw_count++]=draw;
    return RMGUI_REPLAY_OK;
}

static void gradient_consume(rmgui_replay_t *g, size_t first, size_t count,
    int width, int height)
{
    gradient_state_t *state=rmgui__replay_family_state(g,RMGUI_CMD_GRADIENT_LINEAR);
    sg_apply_viewport(0,0,width,height,true);
    for (size_t i=first;i<first+count;++i) {
        const replay_draw_t *draw=&g->draws[i];
        rmgui_gradient_gradient_vertex_t vertex={{(float)width,(float)height,g->y_sign,0},{0}};
        memcpy(vertex.bounds,draw->vertex.rect,sizeof vertex.bounds);
        sg_apply_pipeline(state->pipelines[draw->blend]);
        sg_apply_bindings(&(sg_bindings){.vertex_buffers[0]=g->corners});
        sg_apply_uniforms(UB_rmgui_gradient_gradient_vertex,&(sg_range){&vertex,sizeof vertex});
        sg_apply_uniforms(UB_rmgui_gradient_gradient_fragment,
            &(sg_range){&state->records[i],sizeof state->records[i]});
        sg_apply_scissor_rect(draw->clip.x,draw->clip.y,draw->clip.w,draw->clip.h,true);
        sg_draw(0,6,1);
        ++g->pending_draws; g->pending_state_changes+=3;
    }
}

static sg_pipeline_desc gradient_pipeline(sg_shader shader, int additive)
{
    return (sg_pipeline_desc){.shader=shader,
        .layout={.buffers[0].stride=2*(int)sizeof(float),
            .attrs[0]={.buffer_index=0,.format=SG_VERTEXFORMAT_FLOAT2}},
        .depth.pixel_format=SG_PIXELFORMAT_NONE,.sample_count=1,
        .colors[0]={.pixel_format=SG_PIXELFORMAT_RGBA8,.blend={.enabled=true,
            .src_factor_rgb=SG_BLENDFACTOR_SRC_ALPHA,
            .dst_factor_rgb=additive ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .src_factor_alpha=SG_BLENDFACTOR_ONE,
            .dst_factor_alpha=additive ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}},
        .label="rmgui-gradient"};
}

static rmgui_replay_result_t gradient_create(rmgui_replay_t *g, void *opaque)
{
    gradient_state_t *state=opaque;
    if (g->desc.instances > SIZE_MAX/sizeof *state->records) return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    state->records=calloc(g->desc.instances,sizeof *state->records);
    if (!state->records) return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    const sg_shader_desc *shader=rmgui_gradient_gradient_shader_desc(sg_query_backend());
    if (!shader) return RMGUI_REPLAY_BACKEND;
    state->shader=sg_make_shader(shader);
    for (int i=0;i<2;++i) {
        sg_pipeline_desc pipeline=gradient_pipeline(state->shader,i);
        state->pipelines[i]=sg_make_pipeline(&pipeline);
        if (sg_query_pipeline_state(state->pipelines[i]) != SG_RESOURCESTATE_VALID)
            return RMGUI_REPLAY_BACKEND;
    }
    return sg_query_shader_state(state->shader) == SG_RESOURCESTATE_VALID ?
        RMGUI_REPLAY_OK : RMGUI_REPLAY_BACKEND;
}

static void gradient_release(rmgui_replay_t *g, void *opaque)
{
    (void)g;
    gradient_state_t *state=opaque;
    for (int i=0;i<2;++i)
        if (state->pipelines[i].id) sg_destroy_pipeline(state->pipelines[i]);
    if (state->shader.id) sg_destroy_shader(state->shader);
    free(state->records);
    memset(state,0,sizeof *state);
}

/* Direct integer gradients; immutable per-draw uniforms preserve painter order. */
const replay_op_hooks_t rmgui__replay_gradient_hooks={
    .preflight=gradient_preflight,.encode=gradient_encode,.consume=gradient_consume,
    .state_bytes=sizeof(gradient_state_t),.create=gradient_create,.release=gradient_release
};
