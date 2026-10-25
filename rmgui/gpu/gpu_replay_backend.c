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
/* The basic program shares the selected header's namespace. */
#if defined(ATTR_rmgui_replay410_replay_basic_corner)
#define REPLAY_BASIC_SHADER_DESC rmgui_replay410_replay_basic_shader_desc
#else
#define REPLAY_BASIC_SHADER_DESC rmgui_replay430_replay_basic_shader_desc
#endif

/* Pipeline index: program * 4 + blend. */
enum { PROGRAM_GENERAL, PROGRAM_BASIC, PROGRAM_COUNT };
/* Pixel budget of basic-capable members a general run may shade: beyond it
 * one extra draw costs less than shading them with the general program. */
enum { BASIC_PREFERRED_AREA = 4096 };
/* Uniform block bindings declared by gpu_replay.glsl. */
enum { VERTEX_PARAMS_SLOT = 0, FRAGMENT_PARAMS_SLOT = 1 };
/* Texture table entry of the glyph atlas, bound at view slot 3. */
enum { REPLAY_ATLAS_TEXTURE = 1, ATLAS_VIEW_SLOT = 3 };

typedef struct { float target[4]; } vertex_params_t;
typedef struct { float image_info[4], mask_info[4], atlas_info[4]; } fragment_params_t;

static const rmgui__gpu_texture_t *draw_texture(const rmgui_replay_t *r, unsigned index)
{
    return &r->store->textures[index];
}

static int backend_valid(const rmgui_replay_t *r)
{
    if (sg_query_shader_state(r->shader) != SG_RESOURCESTATE_VALID ||
        sg_query_shader_state(r->basic_shader) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(r->corners) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(r->quad_indices) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(r->instances) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(r->polygon_view) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(r->polygon_staging) != SG_RESOURCESTATE_VALID)
        return 0;
    for (int i = 0; i < 4 * PROGRAM_COUNT; ++i)
        if (sg_query_pipeline_state(r->pipelines[i]) != SG_RESOURCESTATE_VALID) return 0;
    for (int i = 0; i < 2; ++i)
        if (sg_query_sampler_state(r->samplers[i]) != SG_RESOURCESTATE_VALID) return 0;
    return 1;
}

void rmgui__replay_backend_destroy(rmgui_replay_t *r)
{
    if (!r) return;
    for (int i = 0; i < 4 * PROGRAM_COUNT; ++i)
        if (r->pipelines[i].id) sg_destroy_pipeline(r->pipelines[i]);
    for (int i = 0; i < 2; ++i)
        if (r->samplers[i].id) sg_destroy_sampler(r->samplers[i]);
    if (r->polygon_view.id) sg_destroy_view(r->polygon_view);
    if (r->polygon_image.id) sg_destroy_image(r->polygon_image);
    if (r->polygon_staging.id) sg_destroy_buffer(r->polygon_staging);
    if (r->instances.id) sg_destroy_buffer(r->instances);
    if (r->quad_indices.id) sg_destroy_buffer(r->quad_indices);
    if (r->corners.id) sg_destroy_buffer(r->corners);
    if (r->basic_shader.id) sg_destroy_shader(r->basic_shader);
    if (r->shader.id) sg_destroy_shader(r->shader);
    memset(r->pipelines,0,sizeof r->pipelines);
    memset(r->samplers,0,sizeof r->samplers);
    r->polygon_view=(sg_view){0}; r->polygon_image=(sg_image){0};
    r->polygon_staging=r->instances=r->quad_indices=r->corners=(sg_buffer){0};
    r->shader=r->basic_shader=(sg_shader){0};
}

static sg_pipeline_desc pipeline_desc(const rmgui_replay_t *r, int program, int blend)
{
    sg_pipeline_desc desc = {
        .shader=program==PROGRAM_BASIC ? r->basic_shader : r->shader,
        .layout={
            .buffers[0].stride=2*(int)sizeof(float),
            .buffers[1]={.stride=(int)sizeof(replay_vertex_t),
                .step_func=SG_VERTEXSTEP_PER_INSTANCE,.step_rate=1},
            .attrs={
                [0]={.buffer_index=0,.format=SG_VERTEXFORMAT_FLOAT2},
                [1]={.buffer_index=1,.offset=offsetof(replay_vertex_t,rect),.format=SG_VERTEXFORMAT_FLOAT4},
                [2]={.buffer_index=1,.offset=offsetof(replay_vertex_t,color),.format=SG_VERTEXFORMAT_FLOAT4},
                [3]={.buffer_index=1,.offset=offsetof(replay_vertex_t,uv),.format=SG_VERTEXFORMAT_FLOAT4}
            }
        },
        .index_type=SG_INDEXTYPE_UINT16,
        .depth.pixel_format=SG_PIXELFORMAT_NONE,.sample_count=1,
        .colors[0]={.pixel_format=SG_PIXELFORMAT_RGBA8,.blend={
            .enabled=blend!=REPLAY_REPLACE,
            .src_factor_rgb=blend==REPLAY_PREMULTIPLIED ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_SRC_ALPHA,
            .dst_factor_rgb=blend==REPLAY_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .src_factor_alpha=SG_BLENDFACTOR_ONE,
            .dst_factor_alpha=blend==REPLAY_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}},
        .label=program==PROGRAM_BASIC ? "rmgui-replay-basic" : "rmgui-replay"
    };
    sg_vertex_attr_state *a=desc.layout.attrs;
    if (program==PROGRAM_BASIC) {
        a[4]=(sg_vertex_attr_state){.buffer_index=1,.offset=offsetof(replay_vertex_t,config),.format=SG_VERTEXFORMAT_FLOAT4};
        a[5]=(sg_vertex_attr_state){.buffer_index=1,.offset=offsetof(replay_vertex_t,clip),.format=SG_VERTEXFORMAT_FLOAT4};
    } else {
        a[4]=(sg_vertex_attr_state){.buffer_index=1,.offset=offsetof(replay_vertex_t,p0),.format=SG_VERTEXFORMAT_FLOAT4};
        a[5]=(sg_vertex_attr_state){.buffer_index=1,.offset=offsetof(replay_vertex_t,p1),.format=SG_VERTEXFORMAT_FLOAT4};
        a[6]=(sg_vertex_attr_state){.buffer_index=1,.offset=offsetof(replay_vertex_t,p2),.format=SG_VERTEXFORMAT_FLOAT4};
        a[7]=(sg_vertex_attr_state){.buffer_index=1,.offset=offsetof(replay_vertex_t,config),.format=SG_VERTEXFORMAT_FLOAT4};
        a[8]=(sg_vertex_attr_state){.buffer_index=1,.offset=offsetof(replay_vertex_t,clip),.format=SG_VERTEXFORMAT_FLOAT4};
    }
    return desc;
}

rmgui_replay_result_t rmgui__replay_backend_create(rmgui_replay_t *r)
{
    /* Two triangles; fx families draw the six corners unindexed. */
    static const float corners[]={0,0,1,0,0,1,0,1,1,0,1,1};
    static const uint16_t quad[]={0,1,2,2,1,5};
    sg_limits limits=sg_query_limits();
    sg_pixelformat_info rgba=sg_query_pixelformat(SG_PIXELFORMAT_RGBA8);
    sg_pixelformat_info r8=sg_query_pixelformat(SG_PIXELFORMAT_R8);
    sg_pixelformat_info parameters=sg_query_pixelformat(SG_PIXELFORMAT_RGBA32F);
    int rows=(int)(r->polygon_capacity/1024);
    if (limits.max_vertex_attrs<9 || limits.max_texture_bindings_per_stage<ATLAS_VIEW_SLOT+1 ||
        limits.max_image_size_2d<1024 || rows>limits.max_image_size_2d ||
        !rgba.render || !rgba.blend || !rgba.sample || !rgba.filter ||
        !r8.sample || !r8.filter || !parameters.sample) return RMGUI_REPLAY_BACKEND;
    const sg_shader_desc *shader=RMGUI_GPU_REPLAY_SHADER_DESC(sg_query_backend());
    const sg_shader_desc *basic=REPLAY_BASIC_SHADER_DESC(sg_query_backend());
    if (!shader || !basic) return RMGUI_REPLAY_BACKEND;
    r->y_sign=sg_query_features().origin_top_left ? -1.0f : 1.0f;
    r->shader=sg_make_shader(shader);
    r->basic_shader=sg_make_shader(basic);
    r->corners=sg_make_buffer(&(sg_buffer_desc){.data={corners,sizeof corners}});
    r->quad_indices=sg_make_buffer(&(sg_buffer_desc){.usage.index_buffer=true,
        .data={quad,sizeof quad}});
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
    for (int program=0;program<PROGRAM_COUNT;++program)
        for (int blend=0;blend<4;++blend) {
            sg_pipeline_desc desc=pipeline_desc(r,program,blend);
            r->pipelines[program*4+blend]=sg_make_pipeline(&desc);
        }
    return backend_valid(r) ? RMGUI_REPLAY_OK : RMGUI_REPLAY_BACKEND;
}

static int texture_valid(const rmgui_replay_t *r, unsigned index)
{
    if (index>=r->store->texture_count) return 0;
    const rmgui__gpu_texture_t *t=draw_texture(r,index);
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

/* An opaque solid writes its color to every pixel of its visible rect under
 * REPLACE and straight OVER alike, without reading the destination. */
static int occluder(const replay_draw_t *d, int box[4])
{
    if (d->hooks || d->kind!=REPLAY_SOLID || d->mask!=UINT_MAX || d->vertex.color[3]!=1.0f ||
        (d->blend!=REPLAY_REPLACE && d->blend!=REPLAY_OVER))
        return 0;
    const float *q=d->vertex.rect;
    if (q[0]!=(float)(int)q[0] || q[1]!=(float)(int)q[1] ||
        q[2]!=(float)(int)q[2] || q[3]!=(float)(int)q[3]) return 0;
    int64_t x0=(int64_t)q[0], y0=(int64_t)q[1], x1=x0+(int64_t)q[2], y1=y0+(int64_t)q[3];
    if (x0<d->clip.x) x0=d->clip.x;
    if (y0<d->clip.y) y0=d->clip.y;
    if (x1>(int64_t)d->clip.x+d->clip.w) x1=(int64_t)d->clip.x+d->clip.w;
    if (y1>(int64_t)d->clip.y+d->clip.h) y1=(int64_t)d->clip.y+d->clip.h;
    if (x1-x0<64 || y1-y0<64) return 0;
    box[0]=(int)x0; box[1]=(int)y0; box[2]=(int)x1; box[3]=(int)y1;
    return 1;
}

/* Painter order inside one target: a draw whose self-clipped quad lies inside
 * the visible rect of a later opaque solid never shows, unless a hooked draw
 * between them reads the destination. Its instance gets an empty clip. The
 * backward scan keeps the OCCLUDERS largest occluders seen since the last hook. */
enum { OCCLUDERS = 8 };
static void cull_occluded(rmgui_replay_t *r, size_t first, size_t count)
{
    int boxes[OCCLUDERS][4];
    int64_t areas[OCCLUDERS];
    size_t held=0;
    for (size_t i=first+count;i-- > first;) {
        const replay_draw_t *d=&r->draws[i];
        if (d->hooks) { held=0; continue; }
        replay_vertex_t *v=&r->vertices[i];
        double x0=v->rect[0]>v->clip[0] ? v->rect[0] : v->clip[0];
        double y0=v->rect[1]>v->clip[1] ? v->rect[1] : v->clip[1];
        double x1=v->rect[0]+v->rect[2], y1=v->rect[1]+v->rect[3];
        if (x1>(double)v->clip[0]+v->clip[2]) x1=(double)v->clip[0]+v->clip[2];
        if (y1>(double)v->clip[1]+v->clip[3]) y1=(double)v->clip[1]+v->clip[3];
        for (size_t k=0;k<held;++k)
            if (x0>=boxes[k][0] && y0>=boxes[k][1] && x1<=boxes[k][2] && y1<=boxes[k][3]) {
                v->clip[2]=v->clip[3]=0;
                break;
            }
        int box[4];
        if (v->clip[2]==0 || !occluder(d,box)) continue;
        int64_t area=(int64_t)(box[2]-box[0])*(box[3]-box[1]);
        size_t slot=held;
        if (held==OCCLUDERS) {
            slot=0;
            for (size_t k=1;k<held;++k) if (areas[k]<areas[slot]) slot=k;
            if (areas[slot]>=area) continue;
        } else ++held;
        memcpy(boxes[slot],box,sizeof box);
        areas[slot]=area;
    }
}

rmgui_replay_result_t rmgui__replay_backend_upload(rmgui_replay_t *r)
{
    if (!backend_valid(r)) return RMGUI_REPLAY_BACKEND;
    /* Adjacent draws mostly repeat bindings: query each change only. */
    unsigned checked_texture=UINT_MAX, checked_mask=UINT_MAX;
    for (size_t i=0;i<r->draw_count;++i) {
        const replay_draw_t *d=&r->draws[i];
        if (d->hooks && d->hooks->consume) continue;
        if (d->kind>REPLAY_SHADE || d->blend>REPLAY_PREMULTIPLIED ||
            d->linear<0 || d->linear>1 || d->polygon_count<0 ||
            (d->kind==REPLAY_GLYPH && d->texture!=REPLAY_ATLAS_TEXTURE))
            return draw_failure(r,d,RMGUI_REPLAY_INVALID);
        if (d->texture!=checked_texture) {
            if (!texture_valid(r,d->texture)) return draw_failure(r,d,RMGUI_REPLAY_BACKEND);
            checked_texture=d->texture;
        }
        if (d->mask!=UINT_MAX && d->mask!=checked_mask) {
            if (!texture_valid(r,d->mask)) return draw_failure(r,d,RMGUI_REPLAY_BACKEND);
            checked_mask=d->mask;
        }
    }
    r->polygon_count=0;
    for (size_t i=0;i<r->draw_count;++i) {
        const replay_draw_t *d=&r->draws[i];
        replay_vertex_t *v=&r->vertices[i];
        *v=d->vertex;
        if (d->hooks && d->hooks->consume) continue;
        v->config[0]=(float)d->kind; v->config[1]=(float)d->polygon_count;
        v->config[2]=(float)d->linear; v->config[3]=0;
        v->clip[0]=(float)d->clip.x; v->clip[1]=(float)d->clip.y;
        v->clip[2]=(float)d->clip.w; v->clip[3]=(float)d->clip.h;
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
    for (size_t i=0;i<r->layer_count;++i) cull_occluded(r,r->layers[i].first,r->layers[i].count);
    cull_occluded(r,r->root_first,r->draw_count-r->root_first);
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

/* Kinds whose shading reads the image binding; glyphs read the atlas slot. */
static int samples_image(unsigned kind)
{
    return kind==REPLAY_TEXTURE || kind==REPLAY_LAYER || kind==REPLAY_SHADE;
}

static int basic_capable(unsigned kind)
{
    return kind==REPLAY_SOLID || kind==REPLAY_GLYPH;
}

/* Visible pixels of a draw: its rect clipped to its clip. */
static double visible_area(const replay_draw_t *d)
{
    double left=d->vertex.rect[0]>d->clip.x ? d->vertex.rect[0] : d->clip.x;
    double top=d->vertex.rect[1]>d->clip.y ? d->vertex.rect[1] : d->clip.y;
    double right=d->vertex.rect[0]+d->vertex.rect[2];
    double bottom=d->vertex.rect[1]+d->vertex.rect[3];
    if (right>(double)d->clip.x+d->clip.w) right=(double)d->clip.x+d->clip.w;
    if (bottom>(double)d->clip.y+d->clip.h) bottom=(double)d->clip.y+d->clip.h;
    return right>left && bottom>top ? (right-left)*(bottom-top) : 0.0;
}

/* Opaque solids and vertical gradients (alpha 1) write identical pixels
 * under REPLACE and straight OVER: either pipeline may draw them. */
static int blend_agnostic(const replay_draw_t *d)
{
    return (d->blend==REPLAY_REPLACE || d->blend==REPLAY_OVER) &&
        (d->kind==REPLAY_VGRAD || (d->kind==REPLAY_SOLID && d->vertex.color[3]==1.0f));
}

/* A run shares one pipeline, image and mask binding. Instances clip
 * themselves, so clip rectangles never break runs. UINT_MAX image means no
 * member samples yet; mask is decided by the first textured member; blend by
 * the first member that is not blend-agnostic. A general run carries less
 * than BASIC_PREFERRED_AREA pixels of basic-capable members, summed. */
typedef struct {
    unsigned blend, texture, mask;
    int members, blend_fixed, general, mask_set;
    double basic_area;
} run_t;

static void run_start(run_t *run, const replay_draw_t *d)
{
    *run=(run_t){.blend=d->blend,.texture=UINT_MAX,.mask=UINT_MAX};
}

static int run_blend(run_t *run, const replay_draw_t *d)
{
    int either=run->blend==REPLAY_REPLACE || run->blend==REPLAY_OVER;
    if (blend_agnostic(d)) return either;
    if (run->blend_fixed) return d->blend==run->blend;
    if (run->members && !(either && (d->blend==REPLAY_REPLACE || d->blend==REPLAY_OVER)))
        return 0;
    run->blend=d->blend; run->blend_fixed=1;
    return 1;
}

static int run_accepts(run_t *run, const replay_draw_t *d)
{
    if (d->hooks && d->hooks->consume) return 0;
    if (samples_image(d->kind) && run->texture!=UINT_MAX && run->texture!=d->texture)
        return 0;
    if (d->kind==REPLAY_TEXTURE && run->mask_set && run->mask!=d->mask) return 0;
    int basic=basic_capable(d->kind);
    double area=basic ? run->basic_area+visible_area(d) : run->basic_area;
    if ((run->general || !basic) && area>=BASIC_PREFERRED_AREA) return 0;
    run_t next=*run;
    if (!run_blend(&next,d)) return 0;
    *run=next;
    if (samples_image(d->kind)) run->texture=d->texture;
    if (d->kind==REPLAY_TEXTURE) { run->mask=d->mask; run->mask_set=1; }
    run->general|=!basic;
    run->basic_area=area;
    ++run->members;
    return 1;
}

static float flip_height(const rmgui__gpu_texture_t *t)
{
    return t->v_up ? (float)t->allocated_height : 0.0f;
}

static fragment_params_t fragment_params(const rmgui_replay_t *r, const run_t *run)
{
    const rmgui__gpu_texture_t *image=draw_texture(r,run->texture==UINT_MAX ? 0 : run->texture);
    const rmgui__gpu_texture_t *mask=draw_texture(r,run->mask==UINT_MAX ? 0 : run->mask);
    const rmgui__gpu_texture_t *atlas=draw_texture(r,REPLAY_ATLAS_TEXTURE);
    return (fragment_params_t){
        {(float)image->width,(float)image->height,flip_height(image),(float)run->blend},
        {(float)mask->width,(float)mask->height,flip_height(mask),
            run->mask!=UINT_MAX ? 1.0f : 0.0f},
        {(float)atlas->width,(float)atlas->height,flip_height(atlas),0.0f}};
}

void rmgui__replay_backend_draw(rmgui_replay_t *r, size_t first, size_t count,
    int width, int height)
{
    vertex_params_t vertex={{(float)width,(float)height,r->y_sign,0}};
    int target=0;
    unsigned pipeline=UINT_MAX;
    fragment_params_t applied={{0},{0},{0}};
    for (size_t i=first;i<first+count;) {
        const replay_draw_t *d=&r->draws[i];
        /* No sorting: only adjacent compatible commands merge. Attachment
         * reads use private consume callbacks, which are explicit barriers. */
        if (d->hooks && d->hooks->consume) {
            d->hooks->consume(r,i,1,width,height);
            target=0; pipeline=UINT_MAX;
            ++i; continue;
        }
        if (!target) {
            sg_apply_viewport(0,0,width,height,true);
            sg_apply_scissor_rect(0,0,width,height,true);
            target=1;
        }
        run_t run;
        run_start(&run,d);
        size_t end=i;
        while (end<first+count && run_accepts(&run,&r->draws[end])) ++end;
        /* All-agnostic runs skip destination reads. */
        if (!run.blend_fixed) run.blend=REPLAY_REPLACE;
        unsigned index=(run.general ? PROGRAM_GENERAL : PROGRAM_BASIC)*4u+run.blend;
        fragment_params_t fragment=fragment_params(r,&run);
        if (pipeline!=index) {
            sg_apply_pipeline(r->pipelines[index]);
            sg_apply_uniforms(VERTEX_PARAMS_SLOT,&(sg_range){&vertex,sizeof vertex});
            pipeline=index; ++r->pending_state_changes;
            memset(&applied,0xff,sizeof applied);
        }
        if (memcmp(&applied,&fragment,sizeof fragment)) {
            sg_apply_uniforms(FRAGMENT_PARAMS_SLOT,&(sg_range){&fragment,sizeof fragment});
            applied=fragment; ++r->pending_state_changes;
        }
        const rmgui__gpu_texture_t *image=draw_texture(r,run.texture==UINT_MAX ? 0 : run.texture);
        const rmgui__gpu_texture_t *mask=draw_texture(r,run.mask==UINT_MAX ? 0 : run.mask);
        sg_bindings bindings={
            .vertex_buffers={[0]=r->corners,[1]=r->instances},
            .vertex_buffer_offsets[1]=(int)(i*sizeof(replay_vertex_t)),
            .index_buffer=r->quad_indices,
            .views[ATLAS_VIEW_SLOT]=draw_texture(r,REPLAY_ATLAS_TEXTURE)->view,
            .samplers[ATLAS_VIEW_SLOT]=r->samplers[0]};
        if (run.general) {
            bindings.views[0]=image->view; bindings.views[1]=mask->view;
            bindings.views[2]=r->polygon_view;
            bindings.samplers[0]=bindings.samplers[1]=bindings.samplers[2]=r->samplers[0];
        }
        sg_apply_bindings(&bindings);
        sg_draw(0,6,(int)(end-i));
        ++r->pending_draws; ++r->pending_state_changes;
        i=end;
    }
}
