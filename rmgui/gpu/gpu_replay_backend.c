#include "gpu_replay_internal.h"
#include <limits.h>
#include <stddef.h>
#include <string.h>

#ifndef RMGUI_GPU_REPLAY_SHADER_HEADER
#define RMGUI_GPU_REPLAY_SHADER_HEADER "gpu_replay_glsl430_300es.h"
#endif
#include RMGUI_GPU_REPLAY_SHADER_HEADER
#ifndef RMGUI_GPU_REPLAY_SHADER_DESC
#define RMGUI_GPU_REPLAY_SHADER_DESC rmgui_replay430_replay_shader_desc
#endif

static const replay_texture_t *draw_texture(const rmgui_replay_t *r, unsigned index)
{
    return &r->textures[index];
}

static int backend_valid(const rmgui_replay_t *r)
{
    if (sg_query_shader_state(r->shader) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(r->corners) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(r->instances) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(r->polygon_view) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(r->polygon_staging) != SG_RESOURCESTATE_VALID)
        return 0;
    for (int i = 0; i < 4; ++i)
        if (sg_query_pipeline_state(r->pipelines[i]) != SG_RESOURCESTATE_VALID) return 0;
    for (int i = 0; i < 2; ++i)
        if (sg_query_sampler_state(r->samplers[i]) != SG_RESOURCESTATE_VALID) return 0;
    return 1;
}

void rmgui__replay_backend_destroy(rmgui_replay_t *r)
{
    if (!r) return;
    for (int i = 0; i < 4; ++i)
        if (r->pipelines[i].id) sg_destroy_pipeline(r->pipelines[i]);
    for (int i = 0; i < 2; ++i)
        if (r->samplers[i].id) sg_destroy_sampler(r->samplers[i]);
    if (r->polygon_view.id) sg_destroy_view(r->polygon_view);
    if (r->polygon_image.id) sg_destroy_image(r->polygon_image);
    if (r->polygon_staging.id) sg_destroy_buffer(r->polygon_staging);
    if (r->instances.id) sg_destroy_buffer(r->instances);
    if (r->corners.id) sg_destroy_buffer(r->corners);
    if (r->shader.id) sg_destroy_shader(r->shader);
    memset(r->pipelines,0,sizeof r->pipelines);
    memset(r->samplers,0,sizeof r->samplers);
    r->polygon_view=(sg_view){0}; r->polygon_image=(sg_image){0};
    r->polygon_staging=r->instances=r->corners=(sg_buffer){0};
    r->shader=(sg_shader){0};
}

static sg_pipeline_desc pipeline_desc(sg_shader shader, int blend)
{
    sg_pipeline_desc desc = {
        .shader=shader,
        .layout={
            .buffers[0].stride=2*(int)sizeof(float),
            .buffers[1]={.stride=(int)sizeof(replay_vertex_t),
                .step_func=SG_VERTEXSTEP_PER_INSTANCE,.step_rate=1},
            .attrs={
                [0]={.buffer_index=0,.format=SG_VERTEXFORMAT_FLOAT2},
                [1]={.buffer_index=1,.offset=offsetof(replay_vertex_t,rect),.format=SG_VERTEXFORMAT_FLOAT4},
                [2]={.buffer_index=1,.offset=offsetof(replay_vertex_t,color),.format=SG_VERTEXFORMAT_FLOAT4},
                [3]={.buffer_index=1,.offset=offsetof(replay_vertex_t,uv),.format=SG_VERTEXFORMAT_FLOAT4},
                [4]={.buffer_index=1,.offset=offsetof(replay_vertex_t,p0),.format=SG_VERTEXFORMAT_FLOAT4},
                [5]={.buffer_index=1,.offset=offsetof(replay_vertex_t,p1),.format=SG_VERTEXFORMAT_FLOAT4},
                [6]={.buffer_index=1,.offset=offsetof(replay_vertex_t,p2),.format=SG_VERTEXFORMAT_FLOAT4},
                [7]={.buffer_index=1,.offset=offsetof(replay_vertex_t,config),.format=SG_VERTEXFORMAT_FLOAT4},
                [8]={.buffer_index=1,.offset=offsetof(replay_vertex_t,image_info),.format=SG_VERTEXFORMAT_FLOAT4},
                [9]={.buffer_index=1,.offset=offsetof(replay_vertex_t,mask_info),.format=SG_VERTEXFORMAT_FLOAT4}
            }
        },
        .depth.pixel_format=SG_PIXELFORMAT_NONE,.sample_count=1,
        .colors[0]={.pixel_format=SG_PIXELFORMAT_RGBA8,.blend={
            .enabled=blend!=REPLAY_REPLACE,
            .src_factor_rgb=blend==REPLAY_PREMULTIPLIED ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_SRC_ALPHA,
            .dst_factor_rgb=blend==REPLAY_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .src_factor_alpha=SG_BLENDFACTOR_ONE,
            .dst_factor_alpha=blend==REPLAY_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}},
        .label="rmgui-replay"
    };
    return desc;
}

rmgui_replay_result_t rmgui__replay_backend_create(rmgui_replay_t *r)
{
    static const float corners[]={0,0,1,0,0,1,0,1,1,0,1,1};
    sg_limits limits=sg_query_limits();
    sg_pixelformat_info rgba=sg_query_pixelformat(SG_PIXELFORMAT_RGBA8);
    sg_pixelformat_info r8=sg_query_pixelformat(SG_PIXELFORMAT_R8);
    sg_pixelformat_info parameters=sg_query_pixelformat(SG_PIXELFORMAT_RGBA32F);
    int rows=(int)(r->polygon_capacity/1024);
    if (limits.max_vertex_attrs<10 || limits.max_texture_bindings_per_stage<3 ||
        limits.max_image_size_2d<1024 || rows>limits.max_image_size_2d ||
        !rgba.render || !rgba.blend || !rgba.sample || !rgba.filter ||
        !r8.sample || !r8.filter || !parameters.sample) return RMGUI_REPLAY_BACKEND;
    const sg_shader_desc *shader=RMGUI_GPU_REPLAY_SHADER_DESC(sg_query_backend());
    if (!shader) return RMGUI_REPLAY_BACKEND;
    r->y_sign=sg_query_features().origin_top_left ? -1.0f : 1.0f;
    r->shader=sg_make_shader(shader);
    r->corners=sg_make_buffer(&(sg_buffer_desc){.data={corners,sizeof corners}});
    /* sokol owns the backend frame ring behind this bounded transient buffer. */
    r->instances=sg_make_buffer(&(sg_buffer_desc){
        .size=r->desc.instances*sizeof(replay_vertex_t),
        .usage={.vertex_buffer=true,.write_transient=true}});
    r->polygon_image=sg_make_image(&(sg_image_desc){.width=1024,.height=rows,
        .pixel_format=SG_PIXELFORMAT_RGBA32F,.usage.copy_dst=true});
    r->polygon_view=sg_make_view(&(sg_view_desc){.texture.image=r->polygon_image});
    r->polygon_staging=sg_make_buffer(&(sg_buffer_desc){
        .size=r->polygon_capacity*4*sizeof(float),
        .usage={.staging_buffer=true,.write_transient=true,.copy_src=true}});
    for (int i=0;i<2;++i) r->samplers[i]=sg_make_sampler(&(sg_sampler_desc){
        .min_filter=i ? SG_FILTER_LINEAR : SG_FILTER_NEAREST,
        .mag_filter=i ? SG_FILTER_LINEAR : SG_FILTER_NEAREST,
        .wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    for (int i=0;i<4;++i) {
        sg_pipeline_desc desc=pipeline_desc(r->shader,i);
        r->pipelines[i]=sg_make_pipeline(&desc);
    }
    return backend_valid(r) ? RMGUI_REPLAY_OK : RMGUI_REPLAY_BACKEND;
}

static int texture_valid(const rmgui_replay_t *r, unsigned index)
{
    if (index>=r->texture_count) return 0;
    const replay_texture_t *t=draw_texture(r,index);
    return t->width>0 && t->height>0 &&
        sg_query_view_state(t->view)==SG_RESOURCESTATE_VALID &&
        sg_query_image_state(t->image)==SG_RESOURCESTATE_VALID;
}

static rmgui_replay_result_t draw_failure(rmgui_replay_t *r, const replay_draw_t *d,
    rmgui_replay_result_t result)
{
    r->status.opcode=d->opcode;
    r->status.command_index=d->command_index;
    return result;
}


rmgui_replay_result_t rmgui__replay_backend_upload(rmgui_replay_t *r)
{
    if (!backend_valid(r)) return RMGUI_REPLAY_BACKEND;
    for (size_t i=0;i<r->draw_count;++i) {
        const replay_draw_t *d=&r->draws[i];
        if (d->hooks && d->hooks->consume) continue;
        if (d->kind>REPLAY_SHADE || d->blend>REPLAY_PREMULTIPLIED ||
            d->linear<0 || d->linear>1 || d->polygon_count<0)
            return draw_failure(r,d,RMGUI_REPLAY_INVALID);
        if (!texture_valid(r,d->texture) ||
            (d->mask!=UINT_MAX && !texture_valid(r,d->mask)))
            return draw_failure(r,d,RMGUI_REPLAY_BACKEND);
    }
    r->polygon_count=0;
    for (size_t i=0;i<r->draw_count;++i) {
        const replay_draw_t *d=&r->draws[i];
        replay_vertex_t *v=&r->vertices[i];
        *v=d->vertex;
        if (d->hooks && d->hooks->consume) continue;
        const replay_texture_t *image=draw_texture(r,d->texture);
        const replay_texture_t *mask=draw_texture(r,d->mask==UINT_MAX ? 0 : d->mask);
        v->config[0]=(float)d->kind; v->config[1]=(float)d->polygon_count;
        v->config[2]=(float)d->linear; v->config[3]=0;
        v->image_info[0]=(float)image->width; v->image_info[1]=(float)image->height;
        v->image_info[2]=image->v_up ? (float)image->allocated_height : 0.0f;
        v->image_info[3]=(float)d->blend;
        v->mask_info[0]=(float)mask->width; v->mask_info[1]=(float)mask->height;
        v->mask_info[2]=mask->v_up ? (float)mask->allocated_height : 0.0f;
        v->mask_info[3]=d->mask!=UINT_MAX ? 1.0f : 0.0f;
        if (d->polygon_count) {
            size_t slot=r->polygon_count;
            if ((size_t)d->polygon_count > r->polygon_capacity-slot)
                return draw_failure(r,d,rmgui__replay_capacity(r,
                    RMGUI_REPLAY_CAPACITY_STAGING,RMGUI_REPLAY_STORAGE_EXHAUSTED));
            r->polygon_count+=(size_t)d->polygon_count;
            v->config[3]=(float)slot;
            float *pixels=r->polygon_pixels+slot*4;
            for (int j=0;j<d->polygon_count;++j) {
                if (d->polygon) {
                    rmgui_draw_point_t p;
                    memcpy(&p,d->polygon+(size_t)j*sizeof p,sizeof p);
                    int64_t x=(int64_t)p.x_q16+128,y=(int64_t)p.y_q16+128;
                    pixels[j*4]=(float)(x>=0 ? x/256 : -((-x+255)/256));
                    pixels[j*4+1]=(float)(y>=0 ? y/256 : -((-y+255)/256));
                } else {
                    pixels[j*4]=(float)d->corners[j*2];
                    pixels[j*4+1]=(float)d->corners[j*2+1];
                }
            }
            pixels[2]=(float)d->polygon_orientation;
        }
    }
    if (r->draw_count) sg_write_buffer_transient(&(sg_write_buffer_desc){
        .src.data={r->vertices,r->draw_count*sizeof *r->vertices},.dst.buffer=r->instances});
    if (r->polygon_count) {
        size_t rows=(r->polygon_count+1023)/1024;
        size_t columns=rows==1 ? r->polygon_count : 1024;
        r->polygon_upload_bytes=rows*columns*4*sizeof(float);
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data={r->polygon_pixels,r->polygon_upload_bytes},.dst.buffer=r->polygon_staging});
        sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
            .src={.buffer=r->polygon_staging,.bytes_per_row=(int)(columns*4*sizeof(float)),
                .bytes_per_slice=(int)r->polygon_upload_bytes},
            .dst.image=r->polygon_image,.size={.width=(int)columns,.height=(int)rows,.num_slices=1}});
    }
    return RMGUI_REPLAY_OK;
}

static int compatible(const replay_draw_t *a, const replay_draw_t *b)
{
    return a->hooks==b->hooks && a->blend==b->blend && a->texture==b->texture &&
        a->mask==b->mask && a->linear==b->linear &&
        a->clip.x==b->clip.x && a->clip.y==b->clip.y &&
        a->clip.w==b->clip.w && a->clip.h==b->clip.h;
}

void rmgui__replay_backend_draw(rmgui_replay_t *r, size_t first, size_t count,
    int width, int height)
{
    struct { float target[4]; } vertex={{(float)width,(float)height,r->y_sign,0}};
    sg_apply_viewport(0,0,width,height,true);
    int uniforms=0;
    unsigned pipeline=UINT_MAX;
    for (size_t i=first;i<first+count;) {
        const replay_draw_t *d=&r->draws[i];
        size_t end=i+1;
        /* No sorting: only adjacent compatible commands merge. Attachment
         * reads use private consume callbacks, which are explicit barriers. */
        if (d->hooks && d->hooks->consume) {
            d->hooks->consume(r,i,1,width,height);
            uniforms=0; pipeline=UINT_MAX;
            ++i; continue;
        }
        while (end<first+count && compatible(d,&r->draws[end])) ++end;
        if (pipeline!=d->blend) {
            sg_apply_pipeline(r->pipelines[d->blend]);
            pipeline=d->blend; ++r->pending_state_changes;
            uniforms=0;
        }
        if (!uniforms) {
            sg_apply_uniforms(0,&(sg_range){&vertex,sizeof vertex});
            uniforms=1;
        }
        const replay_texture_t *image=draw_texture(r,d->texture);
        const replay_texture_t *mask=draw_texture(r,d->mask==UINT_MAX ? 0 : d->mask);
        sg_apply_bindings(&(sg_bindings){
            .vertex_buffers={[0]=r->corners,[1]=r->instances},
            .vertex_buffer_offsets[1]=(int)(i*sizeof(replay_vertex_t)),
            .views={[0]=image->view,[1]=mask->view,[2]=r->polygon_view},
            .samplers={[0]=r->samplers[d->linear],
                [1]=r->samplers[0],[2]=r->samplers[0]}});
        sg_apply_scissor_rect(d->clip.x,d->clip.y,d->clip.w,d->clip.h,true);
        sg_draw(0,6,(int)(end-i));
        ++r->pending_draws; r->pending_state_changes+=2;
        i=end;
    }
}
