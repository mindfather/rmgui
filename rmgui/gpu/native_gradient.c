#include "native_frame.h"
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "native_programs_glsl410_300es.h"
#include "native_programs_glsl330.h"

#define FIELD_WIDTH 1024u
#define FIELD_KEY_BYTES 1024u
#define FIELD_STATE 2

typedef struct {
    unsigned char key[FIELD_KEY_BYTES];
    size_t key_size;
    unsigned pinned, dirty, opaque;
} field_cache_t;
typedef struct {
    rmgui__native_instance_t instance;
    unsigned char ramps[2][FIELD_KEY_BYTES];
    size_t ramp_sizes[2];
    uint64_t source_hash[2];
    uint64_t source_version[2];
    uint32_t source_extent[2][6];
    int width, height;
} field_retained_key_t;
typedef struct {
    sg_shader shader;
    sg_pipeline pipelines[3];
    sg_buffer corners, parameter_staging, ramp_staging;
    sg_image parameters, ramps;
    sg_view parameter_view, ramp_view;
    sg_sampler point, linear, atlas_sampler;
    float (*parameter_data)[4];
    unsigned char *ramp_data, *ramp_upload;
    field_cache_t *cache;
    size_t rows, parameter_rows, populated, next, parameter_count;
    sg_shader retained_shader;
    sg_pipeline retained_pipeline;
    sg_buffer retained_instances;
    sg_image retained_image;
    sg_view retained_view, retained_attachment;
    field_retained_key_t retained_key;
    size_t retained_run;
    int retained_width, retained_height, retained_seen, retained_valid;
} field_program_t;

static int64_t field_max(int64_t a,int64_t b) { return a>b ? a : b; }
static int64_t field_min(int64_t a,int64_t b) { return a<b ? a : b; }

static int field_box(const rmgui__native_context_t *c, int64_t box[4])
{
    const rmgui_draw_command_t *cmd=c->command;
    box[0]=field_max(field_max(cmd->rect.x,cmd->clip.x),0);
    box[1]=field_max(field_max(cmd->rect.y,cmd->clip.y),0);
    box[2]=field_min(field_min((int64_t)cmd->rect.x+cmd->rect.w,
        (int64_t)cmd->clip.x+cmd->clip.w),c->width);
    box[3]=field_min(field_min((int64_t)cmd->rect.y+cmd->rect.h,
        (int64_t)cmd->clip.y+cmd->clip.h),c->height);
    return cmd->rect.w>0 && cmd->rect.h>0 && cmd->clip.w>0 && cmd->clip.h>0 &&
        box[2]>box[0] && box[3]>box[1];
}

static void field_color(float *out,rmgui_color_t color,int opaque)
{
    float alpha=opaque ? 1.0f : color.a/255.0f;
    out[0]=color.r/255.0f*alpha; out[1]=color.g/255.0f*alpha;
    out[2]=color.b/255.0f*alpha; out[3]=alpha;
}

static void field_sample(const float (*stops)[4],int count,float position,float out[4])
{
    int i=0;
    while (i+1<count && stops[2*(i+1)][0]<=position) ++i;
    float fraction=0;
    if (position>stops[2*i][0] && i+1<count)
        fraction=(position-stops[2*i][0])/(stops[2*i+2][0]-stops[2*i][0]);
    for (unsigned channel=0;channel<4;++channel)
        out[channel]=stops[2*i+1][channel]*(1-fraction)+
            stops[2*(i+(i+1<count))+1][channel]*fraction;
}

static int field_ramp(rmgui__gpu_store_t *store, field_program_t *p,
    const void *key,size_t key_size,
    const float (*stops)[4],int count,const rmgui_color_t *palette)
{
    size_t chosen=p->rows;
    for (size_t i=0;i<p->populated;++i) {
        if (p->cache[i].key_size==key_size &&
            !rmgui__gpu_compare(store,p->cache[i].key,key,key_size)) {
            p->cache[i].pinned=1;
            return (int)i;
        }
    }
    if (p->populated<p->rows) chosen=p->populated++;
    else for (size_t i=0;i<p->rows;++i) {
        size_t slot=(p->next+i)%p->rows;
        if (!p->cache[slot].pinned) { chosen=slot; break; }
    }
    if (chosen==p->rows) return -1;
    field_cache_t *cache=&p->cache[chosen];
    memcpy(cache->key,key,key_size); cache->key_size=key_size; cache->pinned=1;
    p->next=(chosen+1)%p->rows;
    cache->opaque=1;
    for (unsigned x=0;x<FIELD_WIDTH;++x) {
        float color[4],position=(float)x/(FIELD_WIDTH-1);
        if (palette) {
            float at=position*255;
            unsigned a=(unsigned)at,b=a<255 ? a+1 : a;
            float left[4],right[4],f=at-a;
            field_color(left,palette[a],0); field_color(right,palette[b],0);
            for (unsigned c=0;c<4;++c) color[c]=left[c]*(1-f)+right[c]*f;
        } else field_sample(stops,count,position,color);
        for (unsigned c=0;c<4;++c)
            p->ramp_data[(chosen*FIELD_WIDTH+x)*4+c]=(unsigned char)floorf(color[c]*255+0.5f);
        if (p->ramp_data[(chosen*FIELD_WIDTH+x)*4+3]!=255) cache->opaque=0;
    }
    cache->dirty=1;
    return (int)chosen;
}

static rmgui_native_result_t field_encode(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    int64_t box[4];
    if (!field_box(c,box)) {
        if (!c->writer->counting) ++c->native->pending_stats.culled_commands;
        return RMGUI_NATIVE_OK;
    }
    if (box[2]>16777216 || box[3]>16777216) return RMGUI_NATIVE_REFUSED;
    int kind=cmd->op==RMGUI_CMD_VGRAD ? 0 : cmd->op==RMGUI_CMD_GRADIENT_LINEAR ? 1 :
        cmd->op==RMGUI_CMD_GRADIENT_RADIAL ? 2 : cmd->op==RMGUI_CMD_BACKDROP_RADIAL ? 3 : 4;
    if (cmd->flags>(kind==0 ? 0u : 1u)) return RMGUI_NATIVE_REFUSED;
    rmgui_target_array_args_t array;
    rmgui_target_gradient_args_t gradient={0};
    rmgui_target_backdrop_args_t backdrop={0};
    memcpy(&array,cmd->data,sizeof array);
    int count=0;
    if (kind==0) count=array.count;
    else if (kind<=2) {
        memcpy(&gradient,c->stream->payload+array.offset,sizeof gradient);
        count=gradient.count;
    } else memcpy(&backdrop,c->stream->payload+array.offset,sizeof backdrop);
    if (kind==0 && (count==2 || count==3)) {
        size_t first=c->writer->instance_count;
        rmgui__native_instance_t *v=NULL;
        rmgui_native_result_t result=rmgui__native_write_instances(c->writer,1,&v);
        if (result!=RMGUI_NATIVE_OK) return result;
        if (v) {
            *v=(rmgui__native_instance_t){.flags=RMGUI_NATIVE_QUAD_VGRAD,
                .resource=(uint32_t)count};
            v->rect[0]=(float)box[0]; v->rect[1]=(float)box[1];
            v->rect[2]=(float)(box[2]-box[0]); v->rect[3]=(float)(box[3]-box[1]);
            float *tuples[3]={v->p0,v->clip,v->uv};
            for (int i=0;i<count;++i) {
                rmgui_draw_vgrad_stop_t stop;
                memcpy(&stop,c->stream->payload+array.offset+(size_t)i*sizeof stop,sizeof stop);
                field_color(tuples[i],stop.color,1);
                tuples[i][3]=(float)((int64_t)stop.row+cmd->rect.y-box[1]);
            }
        }
        rmgui__native_run_key_t key={.program=RMGUI_NATIVE_PROGRAM_CHEAP,
            .blend=RMGUI_NATIVE_BLEND_OVER,.target=c->target,
            .source=RMGUI_GPU_SLOT_WHITE,.mask=RMGUI_GPU_SLOT_WHITE,
            .sampler=RMGUI_NATIVE_NEAREST,.mask_sampler=RMGUI_NATIVE_NEAREST,
            .alpha=RMGUI_NATIVE_STRAIGHT_RGBA};
        return rmgui__native_batch_append(c,&key,first,1,1u<<4);
    }
    size_t rows=count ? (size_t)count*2 : 2;
    field_program_t *program=c->native->family_state[FIELD_STATE];
    size_t parameter=c->writer->parameter_count,first=c->writer->instance_count;
    float (*stops)[4]=NULL;
    rmgui__native_instance_t *v=NULL;
    rmgui_native_result_t result=rmgui__native_write_parameters(c->writer,rows,&stops);
    if (result!=RMGUI_NATIVE_OK) return result;
    result=rmgui__native_write_instances(c->writer,1,&v);
    if (result!=RMGUI_NATIVE_OK || !v) return result;
    *v=(rmgui__native_instance_t){0};
    v->rect[0]=(float)box[0]; v->rect[1]=(float)box[1];
    v->rect[2]=(float)(box[2]-box[0]); v->rect[3]=(float)(box[3]-box[1]);
    v->resource=(uint32_t)parameter; v->p1[2]=(float)count; v->p1[3]=-1;
    int analytic=kind==0;
    for (int i=0;i<count;++i) {
        rmgui_color_t color;
        float position;
        if (kind==0) {
            rmgui_draw_vgrad_stop_t stop;
            memcpy(&stop,c->stream->payload+array.offset+(size_t)i*sizeof stop,sizeof stop);
            position=(float)((int64_t)stop.row+cmd->rect.y-box[1]); color=stop.color;
        } else {
            rmgui_gradient_stop_t stop;
            memcpy(&stop,c->stream->payload+gradient.stops_offset+(size_t)i*sizeof stop,sizeof stop);
            position=stop.pos/65535.0f; color=stop.color;
        }
        stops[2*i][0]=position;
        stops[2*i][1]=stops[2*i][2]=stops[2*i][3]=0;
        field_color(stops[2*i+1],color,kind==0);
        if (i && position-stops[2*i-2][0]<1.0f/(FIELD_WIDTH-1)) analytic=1;
    }
    if (kind==1) {
        double dx=((double)gradient.to.x_q16-gradient.from.x_q16)/65536;
        double dy=((double)gradient.to.y_q16-gradient.from.y_q16)/65536;
        double length=dx*dx+dy*dy;
        v->p0[0]=(float)(gradient.from.x_q16/65536.0-box[0]);
        v->p0[1]=(float)(gradient.from.y_q16/65536.0-box[1]);
        v->p0[2]=(float)(dx/length); v->p0[3]=(float)(dy/length);
    } else if (kind==2) {
        v->p0[0]=(float)(gradient.from.x_q16/65536.0-box[0]);
        v->p0[1]=(float)(gradient.from.y_q16/65536.0-box[1]);
        v->p0[2]=(float)(65536.0/gradient.to.x_q16);
        v->p0[3]=(float)(65536.0/gradient.to.y_q16);
    } else if (kind==3) {
        v->p0[0]=(float)((double)(box[0]-backdrop.x)/backdrop.radius);
        v->p0[1]=(float)((double)(box[1]-backdrop.y)/backdrop.radius);
        v->p0[2]=(float)(1.0/backdrop.radius);
    } else if (kind==4) {
        int64_t cell=INT64_C(1)<<backdrop.cell_log2;
        int64_t x=box[0]+backdrop.offset_x,y=box[1]+backdrop.offset_y;
        int64_t ix=x>=0 ? x/cell : -((-x+cell-1)/cell);
        int64_t iy=y>=0 ? y/cell : -((-y+cell-1)/cell);
        v->p0[0]=(float)(x-ix*cell); v->p0[1]=(float)(y-iy*cell);
        v->p0[2]=1.0f/(float)cell;
        v->p1[0]=(float)((uint32_t)ix&65535u); v->p1[1]=(float)((uint32_t)ix>>16);
        v->p1[2]=(float)((uint32_t)iy&65535u); v->p0[3]=(float)((uint32_t)iy>>16);
        v->parameter=backdrop.seed;
    }
    if (!analytic) {
        const rmgui_color_t *palette=NULL;
        rmgui_color_t palette_colors[256];
        unsigned char key[FIELD_KEY_BYTES];
        size_t key_size;
        if (kind>=3) {
            memcpy(key,c->stream->payload+backdrop.palette_offset,FIELD_KEY_BYTES);
            memcpy(palette_colors,key,sizeof palette_colors);
            palette=palette_colors;
            key_size=FIELD_KEY_BYTES;
        } else {
            key_size=rows*sizeof *stops;
            memcpy(key,stops,key_size);
        }
        int row=field_ramp(c->store,program,key,key_size,(const float (*)[4])stops,count,palette);
        if (row<0) {
            c->native->status.capacity=RMGUI_NATIVE_CAPACITY_INSTANCES;
            return RMGUI_NATIVE_STORAGE_EXHAUSTED;
        }
        v->p1[3]=(float)row;
        v->tint=program->cache[row].opaque;
    }
    rmgui__native_blend_t blend=kind==0 ? RMGUI_NATIVE_BLEND_REPLACE :
        cmd->flags ? RMGUI_NATIVE_BLEND_ADD : RMGUI_NATIVE_BLEND_OVER;
    v->flags=(unsigned)kind | (unsigned)blend<<RMGUI_NATIVE_BLEND_SHIFT;
    rmgui__native_run_key_t key={.program=RMGUI_NATIVE_PROGRAM_FIELD,.blend=blend,
        .target=c->target,.source=RMGUI_GPU_SLOT_WHITE,.mask=RMGUI_GPU_SLOT_WHITE,
        .sampler=RMGUI_NATIVE_LINEAR,.mask_sampler=RMGUI_NATIVE_NEAREST,
        .alpha=RMGUI_NATIVE_STRAIGHT_RGBA};
    rmgui__native_writer_t *w=c->writer;
    if (kind==3 && blend==RMGUI_NATIVE_BLEND_OVER && w->run_count>w->run_boundary && first) {
        rmgui__native_run_t *last=&w->runs[w->run_count-1];
        rmgui__native_instance_t *previous=&w->instances[first-1];
        if (last->key.program==key.program && last->key.target==key.target &&
            last->key.blend==key.blend && last->first+last->count==first &&
            previous->flags%256==3 && previous->tint &&
            !rmgui__gpu_compare(c->store,previous->rect,v->rect,sizeof v->rect)) {
            previous->flags=(previous->flags&~255u)|5u;
            memcpy(previous->clip,v->p0,sizeof previous->clip);
            previous->uv[0]=v->p1[3];
            --w->instance_count;
            return RMGUI_NATIVE_OK;
        }
    }
    return rmgui__native_batch_append(c,&key,first,1,1u<<4);
}

rmgui_native_result_t rmgui__native_gradient_preflight(rmgui__native_context_t *c)
{
    return field_encode(c);
}
rmgui_native_result_t rmgui__native_gradient_encode(rmgui__native_context_t *c)
{
    return field_encode(c);
}

rmgui_native_result_t rmgui__native_field_program_create(rmgui_native_t *g)
{
    field_program_t *p=calloc(1,sizeof *p);
    if (!p) return RMGUI_NATIVE_BACKEND;
    g->family_state[FIELD_STATE]=p;
    size_t limit=(size_t)sg_query_limits().max_image_size_2d;
    p->rows=g->desc.parameters/2+1;
    if (p->rows>limit) p->rows=limit;
    p->parameter_rows=(g->desc.parameters+255)/256;
    if (limit<FIELD_WIDTH || p->parameter_rows>limit || sg_query_limits().max_vertex_attrs<9)
        return RMGUI_NATIVE_BACKEND;
    p->cache=calloc(p->rows,sizeof *p->cache);
    p->ramp_data=calloc(p->rows,FIELD_WIDTH*4);
    p->ramp_upload=calloc(p->rows,FIELD_WIDTH*4);
    p->parameter_data=calloc(p->parameter_rows*256,sizeof *p->parameter_data);
    p->retained_width=g->desc.storage.root_width ? g->desc.storage.root_width :
        g->desc.storage.resource_width ? g->desc.storage.resource_width : 1;
    p->retained_height=g->desc.storage.root_height ? g->desc.storage.root_height :
        g->desc.storage.resource_height ? g->desc.storage.resource_height : 1;
    p->retained_run=SIZE_MAX;
    p->retained_image=sg_make_image(&(sg_image_desc){
        .width=p->retained_width,.height=p->retained_height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    p->retained_view=sg_make_view(&(sg_view_desc){.texture.image=p->retained_image});
    p->retained_attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=p->retained_image});
    p->retained_instances=sg_make_buffer(&(sg_buffer_desc){.size=sizeof(rmgui__native_instance_t),
        .usage={.vertex_buffer=true,.write_transient=true}});
    if (!p->cache || !p->ramp_data || !p->ramp_upload || !p->parameter_data) return RMGUI_NATIVE_BACKEND;
    const sg_shader_desc *reflection=rmgui_native410_field_shader_desc(sg_query_backend());
    if (!reflection) return RMGUI_NATIVE_BACKEND;
    sg_shader_desc shader=*reflection;
    if (sg_query_backend()==SG_BACKEND_GLCORE) {
        shader.vertex_func.source=(const char *)rmgui_native410_native_field_vs_source_glsl330;
        shader.fragment_func.source=(const char *)rmgui_native410_native_field_fs_source_glsl330;
    }
    p->shader=sg_make_shader(&shader);
    sg_shader_desc retained=*rmgui_native410_field_cached_shader_desc(sg_query_backend());
    if (sg_query_backend()==SG_BACKEND_GLCORE) {
        retained.vertex_func.source=(const char *)rmgui_native410_native_field_cached_vs_source_glsl330;
        retained.fragment_func.source=(const char *)rmgui_native410_native_field_cached_fs_source_glsl330;
    }
    p->retained_shader=sg_make_shader(&retained);
    static const float corners[]={0,0,1,0,0,1,0,1,1,0,1,1};
    p->corners=sg_make_buffer(&(sg_buffer_desc){.data={corners,sizeof corners}});
    p->parameter_staging=sg_make_buffer(&(sg_buffer_desc){
        .size=p->parameter_rows*256*sizeof *p->parameter_data,
        .usage={.staging_buffer=true,.write_transient=true,.copy_src=true}});
    p->ramp_staging=sg_make_buffer(&(sg_buffer_desc){.size=p->rows*FIELD_WIDTH*4,
        .usage={.staging_buffer=true,.write_transient=true,.copy_src=true}});
    p->parameters=sg_make_image(&(sg_image_desc){.width=256,.height=(int)p->parameter_rows,
        .pixel_format=SG_PIXELFORMAT_RGBA32F,.usage.copy_dst=true});
    p->ramps=sg_make_image(&(sg_image_desc){.width=FIELD_WIDTH,.height=(int)p->rows,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.copy_dst=true});
    p->parameter_view=sg_make_view(&(sg_view_desc){.texture.image=p->parameters});
    p->ramp_view=sg_make_view(&(sg_view_desc){.texture.image=p->ramps});
    p->point=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_NEAREST,
        .mag_filter=SG_FILTER_NEAREST,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    p->linear=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_LINEAR,
        .mag_filter=SG_FILTER_LINEAR,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    p->atlas_sampler=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_LINEAR,
        .mag_filter=SG_FILTER_LINEAR,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    for (unsigned blend=0;blend<3;++blend) {
        sg_pipeline_desc desc={.shader=p->shader,.sample_count=1,
            .depth.pixel_format=SG_PIXELFORMAT_NONE,
            .layout={.buffers={[0]={.stride=2*sizeof(float)},
                [1]={.stride=sizeof(rmgui__native_instance_t),.step_func=SG_VERTEXSTEP_PER_INSTANCE}},
                .attrs={[0]={.buffer_index=0,.format=SG_VERTEXFORMAT_FLOAT2},
                    [1]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,rect),.format=SG_VERTEXFORMAT_FLOAT4},
                    [2]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,flags),.format=SG_VERTEXFORMAT_UINT},
                    [3]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,p0),.format=SG_VERTEXFORMAT_FLOAT4},
                    [4]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,p1),.format=SG_VERTEXFORMAT_FLOAT4},
                    [5]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,resource),.format=SG_VERTEXFORMAT_UINT2},
                    [6]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,clip),.format=SG_VERTEXFORMAT_FLOAT4},
                    [7]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,uv),.format=SG_VERTEXFORMAT_FLOAT4},
                    [8]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,tint),.format=SG_VERTEXFORMAT_UBYTE4N}}},
            .colors[0]={.pixel_format=SG_PIXELFORMAT_RGBA8,.blend={.enabled=blend!=0,
                .src_factor_rgb=SG_BLENDFACTOR_SRC_ALPHA,
                .dst_factor_rgb=blend==RMGUI_NATIVE_BLEND_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                .src_factor_alpha=SG_BLENDFACTOR_ONE,
                .dst_factor_alpha=blend==RMGUI_NATIVE_BLEND_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}},
            .label="rmgui-native-field"};
        p->pipelines[blend]=sg_make_pipeline(&desc);
        if (sg_query_pipeline_state(p->pipelines[blend])!=SG_RESOURCESTATE_VALID)
            return RMGUI_NATIVE_BACKEND;
        if (blend==0) {
            desc.shader=p->retained_shader;
            for (unsigned i=2;i<9;++i) desc.layout.attrs[i]=(sg_vertex_attr_state){0};
            desc.label="rmgui-native-field-retained";
            p->retained_pipeline=sg_make_pipeline(&desc);
        }
    }
    if (sg_query_shader_state(p->retained_shader)!=SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(p->retained_pipeline)!=SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(p->retained_instances)!=SG_RESOURCESTATE_VALID ||
        sg_query_view_state(p->retained_view)!=SG_RESOURCESTATE_VALID ||
        sg_query_view_state(p->retained_attachment)!=SG_RESOURCESTATE_VALID)
        return RMGUI_NATIVE_BACKEND;
    return sg_query_shader_state(p->shader)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(p->corners)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(p->parameter_staging)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(p->ramp_staging)==SG_RESOURCESTATE_VALID &&
        sg_query_view_state(p->parameter_view)==SG_RESOURCESTATE_VALID &&
        sg_query_view_state(p->ramp_view)==SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(p->point)==SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(p->linear)==SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(p->atlas_sampler)==SG_RESOURCESTATE_VALID ? RMGUI_NATIVE_OK : RMGUI_NATIVE_BACKEND;
}

void rmgui__native_field_program_release(rmgui_native_t *g)
{
    field_program_t *p=g->family_state[FIELD_STATE];
    if (!p) return;
    for (unsigned i=0;i<3;++i) if (p->pipelines[i].id) sg_destroy_pipeline(p->pipelines[i]);
    if (p->retained_pipeline.id) sg_destroy_pipeline(p->retained_pipeline);
    if (p->retained_shader.id) sg_destroy_shader(p->retained_shader);
    if (p->retained_instances.id) sg_destroy_buffer(p->retained_instances);
    if (p->retained_view.id) sg_destroy_view(p->retained_view);
    if (p->retained_attachment.id) sg_destroy_view(p->retained_attachment);
    if (p->retained_image.id) sg_destroy_image(p->retained_image);
    if (p->parameter_view.id) sg_destroy_view(p->parameter_view);
    if (p->ramp_view.id) sg_destroy_view(p->ramp_view);
    if (p->parameters.id) sg_destroy_image(p->parameters);
    if (p->ramps.id) sg_destroy_image(p->ramps);
    if (p->point.id) sg_destroy_sampler(p->point);
    if (p->linear.id) sg_destroy_sampler(p->linear);
    if (p->atlas_sampler.id) sg_destroy_sampler(p->atlas_sampler);
    if (p->corners.id) sg_destroy_buffer(p->corners);
    if (p->parameter_staging.id) sg_destroy_buffer(p->parameter_staging);
    if (p->ramp_staging.id) sg_destroy_buffer(p->ramp_staging);
    if (p->shader.id) sg_destroy_shader(p->shader);
    free(p->parameter_data); free(p->ramp_data); free(p->ramp_upload); free(p->cache); free(p);
    g->family_state[FIELD_STATE]=NULL;
}

void rmgui__native_field_frame_begin(rmgui_native_t *g)
{
    field_program_t *p=g->family_state[FIELD_STATE];
    for (size_t i=0;i<p->populated;++i) p->cache[i].pinned=0;
}

static void field_draw(rmgui_native_t *,const rmgui__native_pass_t *,
    const rmgui__native_run_t *,sg_buffer,size_t);

static int field_retained_source(rmgui_native_t *g,rmgui__gpu_slot_id source,
    field_retained_key_t *key,unsigned index)
{
    if (source==RMGUI_GPU_SLOT_WHITE) return 1;
    for (size_t i=0;i<g->store->surface_first;++i) {
        const rmgui__gpu_pool_slot_t *slot=&g->store->slots[i];
        if (slot->claim!=source) continue;
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(g->store,source,&view)) return 0;
        key->source_hash[index]=slot->content.hash;
        key->source_version[index]=slot->content_version;
        uint32_t *extent=key->source_extent[index];
        extent[0]=view.image.id; extent[1]=(uint32_t)view.width;
        extent[2]=(uint32_t)view.height; extent[3]=(uint32_t)view.allocated_width;
        extent[4]=(uint32_t)view.allocated_height; extent[5]=(uint32_t)view.v_up;
        return 1;
    }
    return 0;
}

static int field_retained_key(rmgui_native_t *g,const rmgui__native_run_t *run,
    field_retained_key_t *key)
{
    field_program_t *p=g->family_state[FIELD_STATE];
    const rmgui__native_instance_t *instance=&g->writer.instances[run->first];
    unsigned kind=instance->flags&255u;
    if (run->count!=1 || run->key.blend!=RMGUI_NATIVE_BLEND_OVER ||
        kind<3 || kind>7 || !instance->tint ||
        instance->rect[2]>p->retained_width || instance->rect[3]>p->retained_height)
        return 0;
    memset(key,0,sizeof *key);
    key->instance=*instance; key->width=g->frame.width; key->height=g->frame.height;
    key->instance.resource=0;
    unsigned rows[2]={(unsigned)instance->p1[3],kind>=5 ? (unsigned)instance->uv[0] : 0};
    for (unsigned i=0;i<(kind>=5 ? 2u : 1u);++i) {
        const field_cache_t *ramp=&p->cache[rows[i]];
        key->ramp_sizes[i]=ramp->key_size;
        memcpy(key->ramps[i],ramp->key,ramp->key_size);
    }
    return field_retained_source(g,run->key.source,key,0) &&
        field_retained_source(g,run->key.mask,key,1);
}

static void field_retained_draw(rmgui_native_t *g,const rmgui__native_pass_t *pass,
    const rmgui__native_run_t *run)
{
    field_program_t *p=g->family_state[FIELD_STATE];
    field_draw(g,pass,run,p->retained_instances,0);
}

static void field_retain(rmgui_native_t *g)
{
    field_program_t *p=g->family_state[FIELD_STATE];
    p->retained_run=SIZE_MAX;
    size_t selected=SIZE_MAX;
    float area=0;
    field_retained_key_t key;
    for (size_t i=0;i<g->writer.run_count;++i) {
        const rmgui__native_run_t *run=&g->writer.runs[i];
        if (run->key.program!=RMGUI_NATIVE_PROGRAM_FIELD ||
            !field_retained_key(g,run,&key)) continue;
        const float *rect=g->writer.instances[run->first].rect;
        float candidate=rect[2]*rect[3];
        if (candidate>area) { area=candidate; selected=i; }
    }
    if (selected==SIZE_MAX) return;
    const rmgui__native_run_t *run=&g->writer.runs[selected];
    if (!field_retained_key(g,run,&key)) return;
    if (!p->retained_seen || rmgui__gpu_compare(g->store,&p->retained_key,&key,sizeof key)) {
        p->retained_key=key;
        p->retained_seen=1; p->retained_valid=0;
        return;
    }
    p->retained_run=selected;
    if (p->retained_valid) return;
    rmgui__native_instance_t instance=g->writer.instances[run->first];
    instance.rect[0]=instance.rect[1]=0;
    sg_write_buffer_transient(&(sg_write_buffer_desc){
        .src.data={&instance,sizeof instance},.dst.buffer=p->retained_instances});
    rmgui__native_pass_t pass={.width=(int)instance.rect[2],.height=(int)instance.rect[3]};
    rmgui__native_frame_offscreen(g,p->retained_attachment,&pass,run,
        field_retained_draw,sizeof instance);
    p->retained_valid=1;
}

rmgui_native_result_t rmgui__native_field_program_upload(rmgui_native_t *g)
{
    field_program_t *p=g->family_state[FIELD_STATE];
    p->retained_run=SIZE_MAX;
    int used=0;
    g->pending_stats.gpu_bytes[7]+=12*sizeof(float)+sizeof(rmgui__native_instance_t)+
        (size_t)p->retained_width*(size_t)p->retained_height*4+
        2*(p->parameter_rows*256*sizeof *p->parameter_data+p->rows*FIELD_WIDTH*4);
    for (size_t i=0;i<g->writer.run_count;++i)
        if (g->writer.runs[i].key.program==RMGUI_NATIVE_PROGRAM_FIELD) used=1;
    if (!used) return RMGUI_NATIVE_OK;
    size_t parameter_bytes=g->writer.parameter_count*sizeof *g->writer.parameters;
    size_t parameter_height=(g->writer.parameter_count+255)/256;
    if (parameter_bytes && (p->parameter_count!=g->writer.parameter_count ||
        rmgui__gpu_compare(g->store,p->parameter_data,g->writer.parameters,parameter_bytes))) {
        memcpy(p->parameter_data,g->writer.parameters,parameter_bytes);
        size_t bytes=parameter_height*256*sizeof *p->parameter_data;
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data={p->parameter_data,bytes},.dst.buffer=p->parameter_staging});
        sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
            .src={.buffer=p->parameter_staging,.bytes_per_row=4096,.bytes_per_slice=(int)bytes},
            .dst.image=p->parameters,.size={.width=256,.height=(int)parameter_height,.num_slices=1}});
        g->pending_stats.staging_upload_bytes+=bytes;
        p->parameter_count=g->writer.parameter_count;
    }
    size_t dirty=0;
    for (size_t i=0;i<p->populated;++i) if (p->cache[i].dirty)
        memcpy(p->ramp_upload+dirty++*FIELD_WIDTH*4,p->ramp_data+i*FIELD_WIDTH*4,FIELD_WIDTH*4);
    if (dirty) {
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data={p->ramp_upload,dirty*FIELD_WIDTH*4},.dst.buffer=p->ramp_staging});
        size_t offset=0;
        for (size_t i=0;i<p->populated;++i) if (p->cache[i].dirty) {
            sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
                .src={.buffer=p->ramp_staging,.offset=(int)(offset++*FIELD_WIDTH*4),
                    .bytes_per_row=FIELD_WIDTH*4,.bytes_per_slice=FIELD_WIDTH*4},
                .dst={.image=p->ramps,.y=(int)i},
                .size={.width=FIELD_WIDTH,.height=1,.num_slices=1}});
            p->cache[i].dirty=0;
        }
        g->pending_stats.staging_upload_bytes+=dirty*FIELD_WIDTH*4;
    }
    field_retain(g);
    return RMGUI_NATIVE_OK;
}

static void field_draw(rmgui_native_t *g,const rmgui__native_pass_t *pass,
    const rmgui__native_run_t *run,sg_buffer instances,size_t first)
{
    field_program_t *p=g->family_state[FIELD_STATE];
    float vertex[4]={(float)pass->width,(float)pass->height,
        sg_query_features().origin_top_left ? -1.0f : 1.0f,0};
    rmgui__gpu_store_view_t tile0,tile1,atlas;
    if (!rmgui__gpu_store_view(g->store,run->key.source,&tile0) ||
        !rmgui__gpu_store_view(g->store,run->key.mask,&tile1) ||
        !rmgui__gpu_store_view(g->store,RMGUI_GPU_SLOT_GLYPH,&atlas)) return;
    float fragment[16]={FIELD_WIDTH,(float)p->rows,(float)tile0.v_up,(float)tile1.v_up,
        (float)tile0.allocated_width,(float)tile0.allocated_height,(float)tile0.width,(float)tile0.height,
        (float)tile1.allocated_width,(float)tile1.allocated_height,(float)tile1.width,(float)tile1.height,
        (float)atlas.allocated_width,(float)atlas.allocated_height,0,0};
    sg_apply_pipeline(p->pipelines[run->key.blend]);
    sg_apply_uniforms(0,&(sg_range){vertex,sizeof vertex});
    sg_apply_uniforms(1,&(sg_range){fragment,sizeof fragment});
    sg_apply_bindings(&(sg_bindings){.vertex_buffers={p->corners,instances},
        .vertex_buffer_offsets[1]=(int)(first*sizeof(rmgui__native_instance_t)),
        .views={atlas.view,p->parameter_view,p->ramp_view,tile0.view,tile1.view},
        .samplers={p->atlas_sampler,p->point,p->linear}});
    sg_draw(0,6,(int)run->count);
    ++g->pending_stats.pipeline_changes; ++g->pending_stats.binding_changes;
    ++g->pending_stats.draws;
}

void rmgui__native_field_program_draw(rmgui_native_t *g,
    const rmgui__native_pass_t *pass,const rmgui__native_run_t *run)
{
    field_program_t *p=g->family_state[FIELD_STATE];
    if (p->retained_run!=(size_t)(run-g->writer.runs)) {
        field_draw(g,pass,run,g->instance_buffer,run->first);
        return;
    }
    float vertex[4]={(float)pass->width,(float)pass->height,
        sg_query_features().origin_top_left ? -1.0f : 1.0f,0};
    float fragment[4]={(float)p->retained_width,(float)p->retained_height,
        sg_query_features().origin_top_left ? 0.0f : 1.0f,0};
    sg_apply_pipeline(p->retained_pipeline);
    sg_apply_uniforms(0,&(sg_range){vertex,sizeof vertex});
    sg_apply_uniforms(1,&(sg_range){fragment,sizeof fragment});
    sg_apply_bindings(&(sg_bindings){.vertex_buffers={p->corners,g->instance_buffer},
        .vertex_buffer_offsets[1]=(int)(run->first*sizeof(rmgui__native_instance_t)),
        .views={p->retained_view},.samplers={p->point}});
    sg_draw(0,6,1);
    ++g->pending_stats.pipeline_changes; ++g->pending_stats.binding_changes;
    ++g->pending_stats.draws;
}
