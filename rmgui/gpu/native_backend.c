#include "native_frame.h"
#include "native_image.h"
#include "native_effects.h"
#include "native_blur.h"
#include <stddef.h>
#include <stdlib.h>
#include "native_programs_glsl410_300es.h"
#include "native_programs_glsl330.h"

typedef struct {
    sg_shader shader;
    sg_buffer corners;
    sg_sampler atlas_sampler;
    sg_pipeline pipelines[5];
} native_backend_t;

static sg_pipeline_desc pipeline_desc(const native_backend_t *b, unsigned blend)
{
    sg_pipeline_desc p={.shader=b->shader,.sample_count=1,
        .depth.pixel_format=SG_PIXELFORMAT_NONE,
        .layout={.buffers={ [0]={.stride=2*sizeof(float)},
            [1]={.stride=sizeof(rmgui__native_instance_t),.step_func=SG_VERTEXSTEP_PER_INSTANCE}},
            .attrs={
                [0]={.buffer_index=0,.format=SG_VERTEXFORMAT_FLOAT2},
                [1]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,rect),.format=SG_VERTEXFORMAT_FLOAT4},
                [2]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,clip),.format=SG_VERTEXFORMAT_FLOAT4},
                [3]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,uv),.format=SG_VERTEXFORMAT_FLOAT4},
                [4]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,tint),.format=SG_VERTEXFORMAT_UBYTE4N},
                [5]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,flags),.format=SG_VERTEXFORMAT_UINT},
                [6]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,p0),.format=SG_VERTEXFORMAT_FLOAT4},
                [7]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,p1),.format=SG_VERTEXFORMAT_FLOAT4},
                [8]={.buffer_index=1,.offset=offsetof(rmgui__native_instance_t,resource),.format=SG_VERTEXFORMAT_UINT2}}},
        .colors[0]={.pixel_format=SG_PIXELFORMAT_RGBA8,.blend={
            .enabled=blend!=RMGUI_NATIVE_BLEND_REPLACE,
            .src_factor_rgb=blend==RMGUI_NATIVE_BLEND_PREMULTIPLIED ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_SRC_ALPHA,
            .dst_factor_rgb=blend==RMGUI_NATIVE_BLEND_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .src_factor_alpha=SG_BLENDFACTOR_ONE,
            .dst_factor_alpha=blend==RMGUI_NATIVE_BLEND_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}},
        .label="rmgui-native-cheap"};
    if (blend==RMGUI_NATIVE_BLEND_INVERT) {
        p.colors[0].write_mask=SG_COLORMASK_RGB;
        p.colors[0].blend=(sg_blend_state){.enabled=true,
            .src_factor_rgb=SG_BLENDFACTOR_ONE_MINUS_DST_COLOR,.dst_factor_rgb=SG_BLENDFACTOR_ZERO,
            .src_factor_alpha=SG_BLENDFACTOR_ZERO,.dst_factor_alpha=SG_BLENDFACTOR_ONE};
    }
    return p;
}

rmgui_native_result_t rmgui__native_backend_create(rmgui_native_t *g)
{
    if (sg_query_limits().max_vertex_attrs<9) return RMGUI_NATIVE_BACKEND;
    native_backend_t *b=calloc(1,sizeof *b);
    if (!b) return RMGUI_NATIVE_BACKEND;
    g->backend_state=b;
    rmgui_native_result_t effects=rmgui__native_effects_state_create(g);
    if (effects!=RMGUI_NATIVE_OK) return effects;
    rmgui_native_result_t paint=rmgui__native_paint_program_create(g); if (paint!=RMGUI_NATIVE_OK) return paint;
    const sg_shader_desc *reflection=rmgui_native410_cheap_shader_desc(sg_query_backend());
    if (!reflection) return RMGUI_NATIVE_BACKEND;
    sg_shader_desc shader=*reflection;
    if (sg_query_backend()==SG_BACKEND_GLCORE) {
        shader.vertex_func.source=(const char *)rmgui_native410_native_quad_vs_source_glsl330;
        shader.fragment_func.source=(const char *)rmgui_native410_native_quad_fs_source_glsl330;
    }
    b->shader=sg_make_shader(&shader);
    static const float corners[]={0,0,1,0,0,1,0,1,1,0,1,1};
    b->corners=sg_make_buffer(&(sg_buffer_desc){.data={corners,sizeof corners}});
    b->atlas_sampler=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_LINEAR,
        .mag_filter=SG_FILTER_LINEAR,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    for (unsigned i=0;i<5;++i) {
        sg_pipeline_desc desc=pipeline_desc(b,i);
        b->pipelines[i]=sg_make_pipeline(&desc);
        if (sg_query_pipeline_state(b->pipelines[i])!=SG_RESOURCESTATE_VALID)
            return RMGUI_NATIVE_BACKEND;
    }
    if (rmgui__native_field_program_create(g)!=RMGUI_NATIVE_OK) return RMGUI_NATIVE_BACKEND;
    if (rmgui__native_geometry_program_create(g)!=RMGUI_NATIVE_OK) return RMGUI_NATIVE_BACKEND;
    if (rmgui__native_effects_program_create(g)!=RMGUI_NATIVE_OK) return RMGUI_NATIVE_BACKEND;
    if (rmgui__native_blur_program_create(g)!=RMGUI_NATIVE_OK) return RMGUI_NATIVE_BACKEND;
    return sg_query_shader_state(b->shader)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(b->corners)==SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(b->atlas_sampler)==SG_RESOURCESTATE_VALID ? RMGUI_NATIVE_OK : RMGUI_NATIVE_BACKEND;
}

void rmgui__native_backend_release(rmgui_native_t *g)
{
    if (g->family_state[4]) {
        rmgui__native_blur_program_release(g);
        rmgui__native_effects_program_release(g);
        rmgui__native_effects_state_release(g);
    }
    rmgui__native_geometry_program_release(g);
    native_backend_t *b=g->backend_state;
    if (!b) return;
    rmgui__native_field_program_release(g);
    rmgui__native_paint_program_release(g);
    for (unsigned i=0;i<5;++i) if (b->pipelines[i].id) sg_destroy_pipeline(b->pipelines[i]);
    if (b->atlas_sampler.id) sg_destroy_sampler(b->atlas_sampler);
    if (b->corners.id) sg_destroy_buffer(b->corners);
    if (b->shader.id) sg_destroy_shader(b->shader);
    free(b); g->backend_state=NULL;
}

rmgui_native_result_t rmgui__native_backend_upload(rmgui_native_t *g)
{
    rmgui_native_result_t result=rmgui__native_field_program_upload(g); if (result!=RMGUI_NATIVE_OK) return result;
    result=rmgui__native_effects_program_upload(g); if (result!=RMGUI_NATIVE_OK) return result;
    size_t vertex_bytes=g->writer.vertex_count*sizeof *g->writer.vertices;
    size_t index_bytes=g->writer.index_count*sizeof *g->writer.indices;
    if (vertex_bytes) sg_write_buffer_transient(&(sg_write_buffer_desc){.src.data={g->writer.vertices,vertex_bytes},.dst.buffer=g->vertex_buffer});
    if (index_bytes) sg_write_buffer_transient(&(sg_write_buffer_desc){.src.data={g->writer.indices,index_bytes},.dst.buffer=g->index_buffer});
    g->pending_stats.index_upload_bytes=index_bytes;
    if (!g->plan_reused) g->plan_instances_valid=0;
    g->instance_buffer=g->instance_transient;
    size_t bytes=g->writer.instance_count*sizeof *g->writer.instances;
    if (g->plan_reused && g->plan_instances_valid) bytes=0;
    if (bytes) {
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data={g->writer.instances,bytes},.dst.buffer=g->instance_transient});
        if (g->plan_reused) {
            sg_copy_buffer_to_buffer(&(sg_copy_buffer_to_buffer_desc){
                .src.buffer=g->instance_transient,.dst.buffer=g->instance_retained,.size=bytes});
            g->plan_instances_valid=1;
        }
        g->bound_once=1; g->bound_frame=sg_query_stats().prev_frame.frame_index;
    }
    if (g->plan_reused) g->instance_buffer=g->instance_retained;
    g->pending_stats.instance_upload_bytes=bytes;
    return rmgui__native_paint_program_upload(g);
}

void rmgui__native_backend_draw(rmgui_native_t *g, const rmgui__native_pass_t *pass)
{
    if (!pass->run_count || pass->region.w<=0 || pass->region.h<=0) return;
    native_backend_t *b=g->backend_state;
    rmgui__gpu_store_view_t atlas;
    if (!rmgui__gpu_store_view(g->store,RMGUI_GPU_SLOT_GLYPH,&atlas)) return;
    float vertex[4]={(float)pass->width,(float)pass->height,
        sg_query_features().origin_top_left ? -1.0f : 1.0f,0};
    float fragment[4]={(float)atlas.allocated_width,(float)atlas.allocated_height,0,0};
    sg_apply_viewport(0,0,pass->width,pass->height,true);
    sg_apply_scissor_rect(pass->region.x,pass->region.y,pass->region.w,pass->region.h,true);
    ++g->pending_stats.scissor_changes;
    int pipeline=-1;
    rmgui__native_paint_draw_state_t paint={.pipeline=-1};
    for (size_t i=pass->first_run;i<pass->first_run+pass->run_count;++i) {
        const rmgui__native_run_t *run=&g->writer.runs[i];
        if (run->key.program!=RMGUI_NATIVE_PROGRAM_PAINT) paint.pipeline=-1;
        if (run->key.program==RMGUI_NATIVE_PROGRAM_FIELD) { rmgui__native_field_program_draw(g,pass,run); pipeline=-1; continue; }
        if (run->key.program==RMGUI_NATIVE_PROGRAM_PAINT) {
            rmgui__native_paint_program_draw(g,pass,run,&paint); pipeline=-1; continue;
        }
        if (run->key.program==RMGUI_NATIVE_PROGRAM_GEOMETRY || run->key.program==RMGUI_NATIVE_PROGRAM_POLYGON) { rmgui__native_geometry_program_draw(g,run,pass); pipeline=-1; continue; }
        if (run->key.program==RMGUI_NATIVE_PROGRAM_EFFECTS) { rmgui__native_effects_program_draw(g,pass,run); pipeline=-1; continue; }
        if (run->key.program==RMGUI_NATIVE_PROGRAM_BLUR) { rmgui__native_blur_program_draw_run(g,pass,run); pipeline=-1; continue; }
        if (pipeline!=(int)run->key.blend) {
            pipeline=(int)run->key.blend;
            sg_apply_pipeline(b->pipelines[pipeline]);
            sg_apply_uniforms(0,&(sg_range){vertex,sizeof vertex});
            sg_apply_uniforms(1,&(sg_range){fragment,sizeof fragment});
            ++g->pending_stats.pipeline_changes;
        }
        sg_bindings bindings={.vertex_buffers={b->corners,g->instance_buffer},
            .vertex_buffer_offsets[1]=(int)(run->first*sizeof(rmgui__native_instance_t)),
            .views[0]=atlas.view,.samplers[0]=b->atlas_sampler};
        sg_apply_bindings(&bindings);
        ++g->pending_stats.binding_changes;
        sg_draw(0,6,(int)run->count);
        ++g->pending_stats.draws;
    }
}
