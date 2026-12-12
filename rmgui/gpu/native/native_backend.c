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
    sg_image parameters;
    float (*parameter_shadow)[4];
    size_t parameter_count;
} native_backend_t;

static sg_pipeline_desc pipeline_desc(const native_backend_t *b, unsigned blend)
{
    sg_pipeline_desc p={.shader=b->shader,.sample_count=1,
        .primitive_type=SG_PRIMITIVETYPE_TRIANGLE_STRIP,
        .depth.pixel_format=SG_PIXELFORMAT_NONE,
        .layout={.buffers={ [0]={.stride=2*sizeof(float)},
            [1]={.stride=sizeof(rmgui__native_quad_t),.step_func=SG_VERTEXSTEP_PER_INSTANCE}},
            .attrs={
                [0]={.buffer_index=0,.format=SG_VERTEXFORMAT_FLOAT2},
                [1]={.buffer_index=1,.offset=offsetof(rmgui__native_quad_t,rect),.format=SG_VERTEXFORMAT_FLOAT4},
                [2]={.buffer_index=1,.offset=offsetof(rmgui__native_quad_t,clip),.format=SG_VERTEXFORMAT_FLOAT4},
                [3]={.buffer_index=1,.offset=offsetof(rmgui__native_quad_t,data),.format=SG_VERTEXFORMAT_FLOAT2},
                [4]={.buffer_index=1,.offset=offsetof(rmgui__native_quad_t,tint),.format=SG_VERTEXFORMAT_UBYTE4N},
                [5]={.buffer_index=1,.offset=offsetof(rmgui__native_quad_t,flags),.format=SG_VERTEXFORMAT_UINT}}},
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
    b->parameter_shadow=malloc(g->storage_layout.parameter_buffer_bytes);
    if (!b->parameter_shadow) return RMGUI_NATIVE_BACKEND;
    b->parameters=sg_make_image(&(sg_image_desc){.width=RMGUI_NATIVE_PARAMETER_WIDTH,
        .height=(int)g->storage_layout.parameter_rows,
        .pixel_format=SG_PIXELFORMAT_RGBA32F,.usage.copy_dst=true});
    g->parameter_view=sg_make_view(&(sg_view_desc){.texture.image=b->parameters});
    if (sg_query_view_state(g->parameter_view)!=SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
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
    static const float corners[]={0,0,1,0,0,1,1,1};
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
    if (g->parameter_view.id) sg_destroy_view(g->parameter_view);
    if (b->parameters.id) sg_destroy_image(b->parameters);
    free(b->parameter_shadow);
    for (unsigned i=0;i<5;++i) if (b->pipelines[i].id) sg_destroy_pipeline(b->pipelines[i]);
    if (b->atlas_sampler.id) sg_destroy_sampler(b->atlas_sampler);
    if (b->corners.id) sg_destroy_buffer(b->corners);
    if (b->shader.id) sg_destroy_shader(b->shader);
    free(b); g->backend_state=NULL;
}

/* Paint and field index identical float4 rows. Upload before any retained
 * field draw; blur-only frames consume their rows as uniforms instead. */
static void upload_parameters(rmgui_native_t *g)
{
    native_backend_t *b=g->backend_state;
    size_t count=g->writer.parameter_count, bytes=count*sizeof *g->writer.parameters;
    if (!count || (count==b->parameter_count &&
        !rmgui__gpu_compare(g->store,b->parameter_shadow,g->writer.parameters,bytes))) return;
    sg_write_buffer_transient(&(sg_write_buffer_desc){
        .src.data={g->writer.parameters,bytes},.dst.buffer=g->parameter_buffer});
    size_t width=RMGUI_NATIVE_PARAMETER_WIDTH, rows=count/width, rem=count%width;
    if (rows) sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
        .src={.buffer=g->parameter_buffer,.bytes_per_row=(int)width*16,.bytes_per_slice=(int)(rows*width*16)},
        .dst.image=b->parameters,.size={.width=(int)width,.height=(int)rows,.num_slices=1}});
    if (rem) sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
        .src={.buffer=g->parameter_buffer,.offset=rows*width*16,.bytes_per_row=(int)rem*16,.bytes_per_slice=(int)rem*16},
        .dst={.image=b->parameters,.y=(int)rows},.size={.width=(int)rem,.height=1,.num_slices=1}});
    g->pending_stats.staging_upload_bytes+=bytes;
    memcpy(b->parameter_shadow,g->writer.parameters,bytes);
    b->parameter_count=count;
}

rmgui_native_result_t rmgui__native_backend_upload(rmgui_native_t *g)
{
    int field=0, paint=0;
    for (size_t i=0;i<g->writer.run_count && !(field && paint);++i) {
        field|=g->writer.runs[i].key.program==RMGUI_NATIVE_PROGRAM_FIELD;
        paint|=g->writer.runs[i].key.program==RMGUI_NATIVE_PROGRAM_PAINT;
    }
    if (field || paint) upload_parameters(g);
    if (field) {
        rmgui_native_result_t result=rmgui__native_field_program_upload(g);
        if (result!=RMGUI_NATIVE_OK) return result;
    }
    const rmgui__native_writer_t *w=&g->writer;
    const rmgui_native_profile_t *p=&g->storage_layout.profile;
    size_t bytes=rmgui__native_instance_bytes(w);
    size_t vertices=w->vertex_count*sizeof *w->vertices;
    size_t indices=w->index_count*sizeof *w->indices;
    if (!g->plan_reused) g->plan_instances_valid=g->plan_polygons_valid=0;
    int retain=g->plan_reused && bytes<=p->retained_vertex_bytes;
    if (g->plan_polygons_valid) {
        ++g->pending_stats.retained_geometry_hits;
    } else if (vertices) {
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data={w->vertices,vertices},.dst.buffer=g->vertex_buffer});
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data={w->indices,indices},.dst.buffer=g->index_buffer});
        g->pending_stats.staging_upload_bytes+=vertices;
        g->pending_stats.index_upload_bytes=indices;
        if (retain && vertices<=p->retained_vertex_bytes-bytes && indices<=p->retained_index_bytes) {
            sg_copy_buffer_to_buffer(&(sg_copy_buffer_to_buffer_desc){
                .src.buffer=g->vertex_buffer,.dst={.buffer=g->instance_retained,.offset=bytes},
                .size=vertices});
            sg_copy_buffer_to_buffer(&(sg_copy_buffer_to_buffer_desc){
                .src.buffer=g->index_buffer,.dst.buffer=g->index_retained,.size=indices});
            g->plan_polygons_valid=1;
        }
    }
    if (bytes && !g->plan_instances_valid) {
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data={w->instances,bytes},.dst.buffer=g->instance_transient});
        if (retain) {
            sg_copy_buffer_to_buffer(&(sg_copy_buffer_to_buffer_desc){
                .src.buffer=g->instance_transient,.dst.buffer=g->instance_retained,.size=bytes});
            g->plan_instances_valid=1;
        }
        g->pending_stats.instance_upload_bytes=bytes;
    }
    if (g->pending_stats.instance_upload_bytes || g->pending_stats.index_upload_bytes) {
        g->bound_once=1; g->bound_frame=sg_query_stats().prev_frame.frame_index;
    }
    g->instance_buffer=retain ? g->instance_retained : g->instance_transient;
    return paint ? rmgui__native_paint_program_upload(g) : RMGUI_NATIVE_OK;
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
        int skip=pass->clear_prefix && i==pass->first_run;
        if (run->count==(size_t)skip) continue;
        int selected=(int)run->key.blend;
        if (pipeline!=selected) {
            pipeline=selected;
            sg_apply_pipeline(b->pipelines[pipeline]);
            sg_apply_uniforms(0,&(sg_range){vertex,sizeof vertex});
            sg_apply_uniforms(1,&(sg_range){fragment,sizeof fragment});
            ++g->pending_stats.pipeline_changes;
        }
        sg_bindings bindings={.vertex_buffers={b->corners,g->instance_buffer},
            .vertex_buffer_offsets[1]=run->instance_offset+skip*(int)sizeof(rmgui__native_quad_t),
            .views[0]=atlas.view,.samplers[0]=b->atlas_sampler};
        sg_apply_bindings(&bindings);
        ++g->pending_stats.binding_changes;
        sg_draw(0,4,(int)run->count-skip);
        ++g->pending_stats.draws;
    }
}
