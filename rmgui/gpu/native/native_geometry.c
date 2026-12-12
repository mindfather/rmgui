#include "native_frame.h"
#include "target_native_geometry.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "native_programs_glsl410_300es.h"
#include "native_programs_glsl330.h"

enum { GEOMETRY_DISC, GEOMETRY_RING, GEOMETRY_LINE, GEOMETRY_STROKE,
    GEOMETRY_GLOW, GEOMETRY_ELLIPSE, GEOMETRY_TRIANGLE, GEOMETRY_PIXEL_LINE,
    GEOMETRY_GLOW_LIMIT=8 };

static uint32_t color_bits(rmgui_color_t c)
{
    return (uint32_t)c.r | (uint32_t)c.g<<8 | (uint32_t)c.b<<16 | (uint32_t)c.a<<24;
}

static double q8(int32_t q)
{
    return floor(((double)q+128.0)/256.0)/256.0;
}

static rmgui__native_run_key_t geometry_key(const rmgui__native_context_t *c)
{
    return (rmgui__native_run_key_t){.program=RMGUI_NATIVE_PROGRAM_GEOMETRY,
        .blend=(c->command->flags&1) ? RMGUI_NATIVE_BLEND_ADD : RMGUI_NATIVE_BLEND_OVER,
        .target=c->target,.source=RMGUI_GPU_SLOT_WHITE,.mask=RMGUI_GPU_SLOT_WHITE,
        .alpha=RMGUI_NATIVE_STRAIGHT_RGBA};
}

/* Exact on the finite, never negative-zero bounds below, without libm. */
static double lesser(double a,double b) { return a<b ? a : b; }
static double greater(double a,double b) { return a>b ? a : b; }

static void clip_box(const rmgui__native_context_t *c,float clip[4])
{
    const rmgui_rect_t r=c->command->clip;
    clip[0]=(float)greater(r.x,0); clip[1]=(float)greater(r.y,0);
    clip[2]=(float)lesser((double)r.x+r.w,c->width);
    clip[3]=(float)lesser((double)r.y+r.h,c->height);
}

static rmgui_native_result_t instance(rmgui__native_context_t *c,
    rmgui__native_instance_t *value, const double box[4],rmgui_color_t color)
{
    clip_box(c,value->clip);
    if (!color.a || box[2]<=box[0] || box[3]<=box[1] ||
        lesser(box[2],value->clip[2])<=greater(box[0],value->clip[0]) ||
        lesser(box[3],value->clip[3])<=greater(box[1],value->clip[1])) return RMGUI_NATIVE_OK;
    if (rmgui__native_outside(c,greater(box[0],value->clip[0]),greater(box[1],value->clip[1]),
            lesser(box[2],value->clip[2]),lesser(box[3],value->clip[3]))) {
        ++c->native->pending_stats.culled_commands;
        return RMGUI_NATIVE_OK;
    }
    for (unsigned i=0;i<4;++i)
        if (fabs(box[i])>8388608.0) return RMGUI_NATIVE_REFUSED;
    size_t first=c->writer->instance_count;
    rmgui__native_instance_t *out=NULL;
    rmgui_native_result_t result=rmgui__native_write_instances(c->writer,1,&out);
    if (result!=RMGUI_NATIVE_OK) return result;
    if (out) {
        value->rect[0]=(float)greater(box[0],value->clip[0]);
        value->rect[1]=(float)greater(box[1],value->clip[1]);
        value->rect[2]=(float)(lesser(box[2],value->clip[2])-value->rect[0]);
        value->rect[3]=(float)(lesser(box[3],value->clip[3])-value->rect[1]);
        value->uv[0]-=value->rect[0]; value->uv[1]-=value->rect[1];
        if (value->flags==GEOMETRY_TRIANGLE) {
            value->uv[2]-=value->rect[0]; value->uv[3]-=value->rect[1];
            value->p0[0]-=value->rect[0]; value->p0[1]-=value->rect[1];
        }
        value->tint=color_bits(color);
        *out=*value;
    }
    rmgui__native_run_key_t key=geometry_key(c);
    if (c->command->op==RMGUI_CMD_LINE) key.blend=RMGUI_NATIVE_BLEND_OVER;
    return rmgui__native_batch_append(c,&key,first,1,1u<<4);
}

static void polygon_point(const rmgui_draw_point_t *p,int i,double out[2])
{
    out[0]=q8(p[i].x_q16); out[1]=q8(p[i].y_q16);
}

static int same_point(const rmgui_draw_point_t *p,size_t a,size_t b)
{
    return q8(p[a].x_q16)==q8(p[b].x_q16) && q8(p[a].y_q16)==q8(p[b].y_q16);
}

/* Each duplicate run is traversed once by the outer walk and once here. */
static size_t next_point(const rmgui_draw_point_t *p,size_t i,size_t end)
{
    size_t next=i+1;
    while (next<end && same_point(p,i,next)) ++next;
    return next==end ? 0 : next;
}

static rmgui_native_result_t polygon(rmgui__native_context_t *c)
{
    rmgui_target_array_args_t a;
    memcpy(&a,c->command->data,sizeof a);
    const rmgui_draw_point_t *p=(const void *)(c->stream->payload+a.offset);
    size_t end=(size_t)a.count,n=0;
    if (end<3 || !a.color.a) return RMGUI_NATIVE_OK;
    if (c->region) {
        /* The fringe miter is capped at four pixels. Preflight has already
         * validated convexity; reject before repeating the angle walk. */
        rmgui_rect_t r=rmgui_rect_intersect(*c->region,c->command->clip);
        unsigned outside=15;
        for (size_t i=0;outside && r.w>0 && r.h>0 && i<end;++i) {
            double x=q8(p[i].x_q16),y=q8(p[i].y_q16);
            outside&=(x+4<=r.x) | ((y+4<=r.y)<<1) |
                ((x-4>=r.x+r.w)<<2) | ((y-4>=r.y+r.h)<<3);
        }
        if (outside) {
            ++c->native->pending_stats.culled_commands;
            return RMGUI_NATIVE_OK;
        }
    }
    while (end>1 && same_point(p,0,end-1)) --end;
    double area=0,turn=0;
    int orientation=0;
    size_t previous_index=end-1;
    for (size_t i=0;i<end;++i) {
        if (i && same_point(p,i,i-1)) continue;
        ++n;
        double v[2],next[2],previous[2];
        polygon_point(p,(int)i,v); polygon_point(p,(int)next_point(p,i,end),next);
        polygon_point(p,(int)previous_index,previous);
        previous_index=i;
        double ex=next[0]-v[0],ey=next[1]-v[1];
        double fx=v[0]-previous[0],fy=v[1]-previous[1];
        double cross=fx*ey-fy*ex;
        if (cross!=0) {
            int sign=cross>0 ? 1 : -1;
            if (orientation && sign!=orientation) return RMGUI_NATIVE_REFUSED;
            orientation=sign;
        }
        area+=v[0]*next[1]-v[1]*next[0];
        turn+=atan2(cross,fx*ex+fy*ey);
    }
    if (n<3 || !orientation || area==0) return RMGUI_NATIVE_OK;
    if (fabs(fabs(turn)-6.283185307179586)>0.00001) return RMGUI_NATIVE_REFUSED;
    if (n==3) {
        rmgui__native_instance_t value={.flags=GEOMETRY_TRIANGLE};
        double box[4]={INFINITY,INFINITY,-INFINITY,-INFINITY};
        size_t vertex=0;
        for (size_t i=0;i<end;++i) {
            if (i && same_point(p,i,i-1)) continue;
            double point[2]; polygon_point(p,(int)i,point);
            for (unsigned axis=0;axis<2;++axis) {
                box[axis]=fmin(box[axis],point[axis]-1);
                box[axis+2]=fmax(box[axis+2],point[axis]+1);
                if (vertex<2) value.uv[2*vertex+axis]=(float)point[axis];
                else value.p0[axis]=(float)point[axis];
            }
            ++vertex;
        }
        return instance(c,&value,box,a.color);
    }
    if (n>(SIZE_MAX-6)/9 || n>UINT32_MAX/2) return RMGUI_NATIVE_STORAGE_EXHAUSTED;
    size_t first_vertex=c->writer->vertex_count,first_index=c->writer->index_count;
    size_t first_instance=c->writer->instance_count;
    if (first_vertex>UINT32_MAX-2*n) return RMGUI_NATIVE_STORAGE_EXHAUSTED;
    rmgui__native_vertex_t *vertices=NULL;
    uint32_t *indices=NULL;
    rmgui__native_instance_t *meta=NULL;
    rmgui_native_result_t result=rmgui__native_write_vertices(c->writer,2*n,&vertices);
    if (result==RMGUI_NATIVE_OK) result=rmgui__native_write_indices(c->writer,9*n-6,&indices);
    if (result==RMGUI_NATIVE_OK) result=rmgui__native_write_instances(c->writer,1,&meta);
    if (result!=RMGUI_NATIVE_OK) return result;
    if (!vertices) return RMGUI_NATIVE_OK;
    memset(meta,0,sizeof *meta); clip_box(c,meta->clip);
    uint32_t tint=color_bits(a.color);
    size_t vertex=0;
    previous_index=end-1;
    for (size_t i=0;i<end;++i) {
        if (i && same_point(p,i,i-1)) continue;
        double v[2],next[2],previous[2];
        polygon_point(p,(int)i,v); polygon_point(p,(int)next_point(p,i,end),next);
        polygon_point(p,(int)previous_index,previous);
        previous_index=i;
        double ex=next[0]-v[0],ey=next[1]-v[1],fx=v[0]-previous[0],fy=v[1]-previous[1];
        double el=hypot(ex,ey),fl=hypot(fx,fy);
        double nx=orientation*(ey/el+fy/fl),ny=-orientation*(ex/el+fx/fl);
        double denominator=nx*(orientation*ey/el)+ny*(-orientation*ex/el);
        double scale=denominator>0.000001 ? 0.5/denominator : 0;
        double miter=hypot(nx,ny)*scale;
        if (miter>4) scale*=4/miter;
        vertices[2*vertex]=(rmgui__native_vertex_t){(float)(v[0]-nx*scale),(float)(v[1]-ny*scale),1,tint};
        vertices[2*vertex+1]=(rmgui__native_vertex_t){(float)(v[0]+nx*scale),(float)(v[1]+ny*scale),0,tint};
        ++vertex;
    }
    size_t k=0;
    for (size_t i=1;i+1<n;++i) {
        indices[k++]=(uint32_t)first_vertex;
        indices[k++]=(uint32_t)(first_vertex+2*i);
        indices[k++]=(uint32_t)(first_vertex+2*(i+1));
    }
    for (size_t i=0;i<n;++i) {
        uint32_t v=(uint32_t)(first_vertex+2*i),next=(uint32_t)(first_vertex+2*((i+1)%n));
        indices[k++]=v; indices[k++]=v+1; indices[k++]=next;
        indices[k++]=next; indices[k++]=v+1; indices[k++]=next+1;
    }
    rmgui__native_run_t run={.key=geometry_key(c),.first=first_instance,.count=1,
        .first_index=first_index,.index_count=k,.class_mask=1u<<4};
    run.key.program=RMGUI_NATIVE_PROGRAM_POLYGON;
    c->native->pending_stats.triangles+=k/3;
    c->native->pending_stats.fringe_vertices+=n;
    return rmgui__native_write_run(c->writer,&run);
}

/* Legacy LINE: in the major-axis frame each inclusive endpoint column holds a
 * one-pixel minor-axis span centred on the segment, box-filtered across the
 * two rows it straddles. That is Bresenham's one pixel of ink per major step
 * with fractional minor coverage; endpoint columns lie on pixel centres, so
 * they are exactly one opaque pixel and shared endpoints of chained segments
 * overdraw idempotently. */
static rmgui_native_result_t pixel_line(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    rmgui_target_basic_args_t basic;
    memcpy(&basic,cmd->data,sizeof basic);
    if (cmd->rect.x==cmd->rect.w && cmd->rect.y==cmd->rect.h) {
        rmgui_draw_command_t pixel=*cmd;
        pixel.op=RMGUI_CMD_PIXEL; pixel.rect.w=pixel.rect.h=1;
        rmgui__native_context_t local=*c; local.command=&pixel;
        return rmgui__native_solid_encode(&local);
    }
    double from[2]={(double)cmd->rect.x+0.5,(double)cmd->rect.y+0.5};
    double to[2]={(double)cmd->rect.w+0.5,(double)cmd->rect.h+0.5};
    double centre[2]={(double)c->width*0.5,(double)c->height*0.5};
    int major=fabs(to[1]-from[1])>fabs(to[0]-from[0]);
    if (to[major]<from[major]) {
        for (unsigned axis=0;axis<2;++axis) { double t=from[axis]; from[axis]=to[axis]; to[axis]=t; }
    }
    double slope=(to[!major]-from[!major])/(to[major]-from[major]);
    double origin[2];
    origin[major]=fmax(from[major],fmin(to[major],centre[major]));
    origin[!major]=from[!major]+slope*(origin[major]-from[major]);
    rmgui__native_instance_t v={.flags=GEOMETRY_PIXEL_LINE};
    v.uv[0]=(float)origin[0]; v.uv[1]=(float)origin[1];
    v.uv[2]=(float)slope; v.uv[3]=(float)major;
    v.p0[0]=(float)(from[major]-origin[major]-0.5);
    v.p0[1]=(float)(to[major]-origin[major]+0.5);
    double box[4]={fmin(from[0],to[0])-1.5,fmin(from[1],to[1])-1.5,
        fmax(from[0],to[0])+1.5,fmax(from[1],to[1])+1.5};
    return instance(c,&v,box,basic.color);
}

static rmgui_native_result_t geometry(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    if (cmd->op==RMGUI_CMD_AA_POLYGON) return polygon(c);
    if (cmd->op==RMGUI_CMD_LINE) return pixel_line(c);
    rmgui_target_aa_args_t a;
    memcpy(&a,cmd->data,sizeof a);
    rmgui__native_instance_t v={0};
    double box[4],x=q8(a.from.x_q16),y=q8(a.from.y_q16),radius=q8(a.width);
    rmgui_color_t color=a.color;
    switch (cmd->op) {
    case RMGUI_CMD_AA_DISC: case RMGUI_CMD_AA_RING: case RMGUI_CMD_AA_ELLIPSE: {
        double ry=radius;
        v.flags=cmd->op==RMGUI_CMD_AA_DISC ? GEOMETRY_DISC : GEOMETRY_RING;
        v.p0[0]=(float)radius; v.p0[1]=(float)q8(a.to.x_q16);
        if (cmd->op==RMGUI_CMD_AA_ELLIPSE) {
            radius=q8(a.to.x_q16); ry=q8(a.to.y_q16);
            v.flags=GEOMETRY_ELLIPSE; v.p0[0]=(float)radius; v.p0[1]=(float)ry;
        }
        if (radius<=0 || ry<=0 || (v.flags==GEOMETRY_RING && v.p0[1]>=radius)) return RMGUI_NATIVE_OK;
        v.uv[0]=(float)x; v.uv[1]=(float)y;
        box[0]=x-radius-1; box[1]=y-ry-1; box[2]=x+radius+1; box[3]=y+ry+1;
        break;
    }
    case RMGUI_CMD_AA_LINE: {
        double tx=q8(a.to.x_q16),ty=q8(a.to.y_q16);
        radius=a.width>0 ? floor(((double)a.width+256.0)/512.0)/256.0 : 0;
        v.p0[1]=(cmd->flags>>1)&1;
        if (radius<=0 || (x==tx && y==ty && v.p0[1]==0)) return RMGUI_NATIVE_OK;
        v.flags=GEOMETRY_LINE; v.p0[0]=(float)radius;
        if (!c->writer->counting) { /* counting writes no instance */
            double length=hypot(tx-x,ty-y);
            double dx=length>0 ? (tx-x)/length : 0,dy=length>0 ? (ty-y)/length : 0;
            double t=fmax(0,fmin(length,((double)c->width*0.5-x)*dx+((double)c->height*0.5-y)*dy));
            v.uv[0]=(float)(x+t*dx); v.uv[1]=(float)(y+t*dy);
            v.uv[2]=(float)dx; v.uv[3]=(float)dy;
            v.p1[1]=(float)-t; v.p1[2]=(float)(length-t);
        }
        box[0]=lesser(x,tx)-radius-1; box[1]=lesser(y,ty)-radius-1;
        box[2]=greater(x,tx)+radius+1; box[3]=greater(y,ty)+radius+1;
        break;
    }
    case RMGUI_CMD_STROKE_ROUNDED: case RMGUI_CMD_GLOW_ROUNDED: {
        rmgui_target_array_args_t array;
        rmgui_target_rounded_args_t r;
        memcpy(&array,cmd->data,sizeof array); memcpy(&r,c->stream->payload+array.offset,sizeof r);
        if (cmd->op==RMGUI_CMD_GLOW_ROUNDED && r.value>GEOMETRY_GLOW_LIMIT)
            return c->writer->counting ? rmgui__native_blur_preflight(c) :
                rmgui__native_blur_encode(c);
        if (cmd->rect.w<=0 || cmd->rect.h<=0) return RMGUI_NATIVE_OK;
        double grow=cmd->op==RMGUI_CMD_GLOW_ROUNDED ? r.value : 1;
        box[0]=(double)cmd->rect.x-grow; box[1]=(double)cmd->rect.y-grow;
        box[2]=(double)cmd->rect.x+cmd->rect.w+grow; box[3]=(double)cmd->rect.y+cmd->rect.h+grow;
        v.uv[0]=(float)cmd->rect.x; v.uv[1]=(float)cmd->rect.y;
        v.uv[2]=(float)cmd->rect.w; v.uv[3]=(float)cmd->rect.h;
        double limit=(cmd->rect.w<cmd->rect.h ? cmd->rect.w : cmd->rect.h)/2;
        int radii[4]={r.radii.top_left,r.radii.top_right,r.radii.bottom_right,r.radii.bottom_left};
        for (unsigned i=0;i<4;++i) v.p0[i]=(float)fmax(0,fmin(radii[i],limit));
        v.flags=cmd->op==RMGUI_CMD_STROKE_ROUNDED ? GEOMETRY_STROKE : GEOMETRY_GLOW;
        v.p1[0]=(float)(v.flags==GEOMETRY_GLOW ? r.value : q8(r.value)); color=r.color;
        break;
    }
    default: return RMGUI_NATIVE_REFUSED;
    }
    return instance(c,&v,box,color);
}

rmgui_native_result_t rmgui__native_geometry_preflight(rmgui__native_context_t *c)
{
    return geometry(c);
}
rmgui_native_result_t rmgui__native_geometry_encode(rmgui__native_context_t *c)
{
    return geometry(c);
}

typedef struct {
    sg_shader shaders[2];
    sg_pipeline pipelines[2][2];
    sg_buffer corners;
    sg_sampler atlas_sampler;
} geometry_program_t;

static sg_pipeline_desc geometry_pipeline(sg_shader shader,int mesh,int add)
{
    sg_pipeline_desc p={.shader=shader,.sample_count=1,.depth.pixel_format=SG_PIXELFORMAT_NONE,
        .primitive_type=mesh ? SG_PRIMITIVETYPE_TRIANGLES : SG_PRIMITIVETYPE_TRIANGLE_STRIP,
        .index_type=mesh ? SG_INDEXTYPE_UINT32 : SG_INDEXTYPE_NONE,
        .colors[0]={.pixel_format=SG_PIXELFORMAT_RGBA8,.blend={.enabled=true,
            .src_factor_rgb=SG_BLENDFACTOR_SRC_ALPHA,
            .dst_factor_rgb=add ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .src_factor_alpha=SG_BLENDFACTOR_ONE,
            .dst_factor_alpha=add ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}}};
    if (mesh) {
        p.layout.buffers[0].stride=sizeof(rmgui__native_vertex_t);
        p.layout.attrs[0]=(sg_vertex_attr_state){.format=SG_VERTEXFORMAT_FLOAT2};
        p.layout.attrs[1]=(sg_vertex_attr_state){.offset=offsetof(rmgui__native_vertex_t,coverage),.format=SG_VERTEXFORMAT_FLOAT};
        p.layout.attrs[2]=(sg_vertex_attr_state){.offset=offsetof(rmgui__native_vertex_t,tint),.format=SG_VERTEXFORMAT_UBYTE4N};
    } else {
        p.layout.buffers[0].stride=2*sizeof(float);
        p.layout.buffers[1]=(sg_vertex_buffer_layout_state){.stride=sizeof(rmgui__native_instance_t),.step_func=SG_VERTEXSTEP_PER_INSTANCE};
        p.layout.attrs[0]=(sg_vertex_attr_state){.format=SG_VERTEXFORMAT_FLOAT2};
        const int offsets[]={offsetof(rmgui__native_instance_t,rect),offsetof(rmgui__native_instance_t,clip),
            offsetof(rmgui__native_instance_t,uv),offsetof(rmgui__native_instance_t,tint),
            offsetof(rmgui__native_instance_t,flags),offsetof(rmgui__native_instance_t,p0),offsetof(rmgui__native_instance_t,p1)};
        for (int i=0;i<7;++i) p.layout.attrs[i+1]=(sg_vertex_attr_state){.buffer_index=1,
            .offset=offsets[i],.format=i==3 ? SG_VERTEXFORMAT_UBYTE4N : i==4 ? SG_VERTEXFORMAT_UINT : SG_VERTEXFORMAT_FLOAT4};
    }
    return p;
}

rmgui_native_result_t rmgui__native_geometry_program_create(rmgui_native_t *g)
{
    geometry_program_t *p=calloc(1,sizeof *p);
    if (!p) return RMGUI_NATIVE_BACKEND;
    g->family_state[3]=p;
    const sg_shader_desc *descs[]={rmgui_native410_geometry_shader_desc(sg_query_backend()),rmgui_native410_polygon_shader_desc(sg_query_backend())};
    for (int mesh=0;mesh<2;++mesh) {
        if (!descs[mesh]) return RMGUI_NATIVE_BACKEND;
        sg_shader_desc shader=*descs[mesh];
        if (sg_query_backend()==SG_BACKEND_GLCORE) {
            shader.vertex_func.source=(const char *)(mesh ? rmgui_native410_native_polygon_vs_source_glsl330 : rmgui_native410_native_geometry_vs_source_glsl330);
            shader.fragment_func.source=(const char *)(mesh ? rmgui_native410_native_polygon_fs_source_glsl330 : rmgui_native410_native_geometry_fs_source_glsl330);
        }
        p->shaders[mesh]=sg_make_shader(&shader);
        if (sg_query_shader_state(p->shaders[mesh])!=SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
        for (int add=0;add<2;++add) {
            sg_pipeline_desc pipeline=geometry_pipeline(p->shaders[mesh],mesh,add);
            p->pipelines[mesh][add]=sg_make_pipeline(&pipeline);
            if (sg_query_pipeline_state(p->pipelines[mesh][add])!=SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
        }
    }
    static const float corners[]={0,0,1,0,0,1,1,1};
    p->corners=sg_make_buffer(&(sg_buffer_desc){.data={corners,sizeof corners}});
    p->atlas_sampler=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_LINEAR,
        .mag_filter=SG_FILTER_LINEAR,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    return sg_query_buffer_state(p->corners)==SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(p->atlas_sampler)==SG_RESOURCESTATE_VALID ? RMGUI_NATIVE_OK : RMGUI_NATIVE_BACKEND;
}

void rmgui__native_geometry_program_release(rmgui_native_t *g)
{
    geometry_program_t *p=g->family_state[3];
    if (!p) return;
    for (int mesh=0;mesh<2;++mesh) {
        for (int add=0;add<2;++add) if (p->pipelines[mesh][add].id) sg_destroy_pipeline(p->pipelines[mesh][add]);
        if (p->shaders[mesh].id) sg_destroy_shader(p->shaders[mesh]);
    }
    if (p->corners.id) sg_destroy_buffer(p->corners);
    if (p->atlas_sampler.id) sg_destroy_sampler(p->atlas_sampler);
    free(p); g->family_state[3]=NULL;
}

void rmgui__native_geometry_program_draw(rmgui_native_t *g,const rmgui__native_run_t *run,const rmgui__native_pass_t *pass)
{
    geometry_program_t *p=g->family_state[3];
    int mesh=run->index_count!=0,add=run->key.blend==RMGUI_NATIVE_BLEND_ADD;
    sg_apply_pipeline(p->pipelines[mesh][add]);
    float target[4]={(float)pass->width,(float)pass->height,sg_query_features().origin_top_left ? -1.0f : 1.0f,0};
    sg_apply_uniforms(0,&(sg_range){target,sizeof target});
    sg_bindings bindings={0};
    if (mesh) {
        if (g->plan_polygons_valid) {
            bindings.vertex_buffers[0]=g->instance_retained;
            bindings.vertex_buffer_offsets[0]=(int)rmgui__native_instance_bytes(&g->writer);
            bindings.index_buffer=g->index_retained;
        } else {
            bindings.vertex_buffers[0]=g->vertex_buffer;
            bindings.index_buffer=g->index_buffer;
        }
        sg_apply_uniforms(1,&(sg_range){rmgui__native_full(&g->writer,run)->clip,4*sizeof(float)});
    } else {
        rmgui__gpu_store_view_t atlas;
        if (!rmgui__gpu_store_view(g->store,RMGUI_GPU_SLOT_GLYPH,&atlas)) return;
        float extent[4]={(float)atlas.allocated_width,(float)atlas.allocated_height,0,0};
        sg_apply_uniforms(1,&(sg_range){extent,sizeof extent});
        bindings.views[0]=atlas.view; bindings.samplers[0]=p->atlas_sampler;
        bindings.vertex_buffers[0]=p->corners; bindings.vertex_buffers[1]=g->instance_buffer;
        bindings.vertex_buffer_offsets[1]=run->instance_offset;
    }
    sg_apply_bindings(&bindings);
    sg_draw(mesh ? (int)run->first_index : 0,mesh ? (int)run->index_count : 4,mesh ? 1 : (int)run->count);
    ++g->pending_stats.pipeline_changes; ++g->pending_stats.binding_changes; ++g->pending_stats.draws;
}
