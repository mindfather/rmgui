#include "native_image.h"
#include "target_composite.h"
#include "native_blur.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "native_programs_glsl410_300es.h"
#include "native_programs_glsl330.h"

static void rect(float out[4], rmgui_rect_t r)
{ out[0]=(float)r.x; out[1]=(float)r.y; out[2]=(float)r.w; out[3]=(float)r.h; }
static uint32_t packed(rmgui_color_t c)
{ return c.r|((uint32_t)c.g<<8)|((uint32_t)c.b<<16)|((uint32_t)c.a<<24); }
static int payload(const rmgui_draw_stream_t *s, size_t at, void *out, size_t n)
{
    if (at>s->payload_bytes || n>s->payload_bytes-at) return 0;
    memcpy(out,s->payload+at,n); return 1;
}
static int precise(rmgui_rect_t r)
{
    const int64_t b=1<<23;
    return r.x>=-b && r.y>=-b && r.w>=0 && r.h>=0 &&
        (int64_t)r.x+r.w<=b && (int64_t)r.y+r.h<=b;
}

static rmgui_native_result_t image(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    rmgui_target_blit_args_t a;
    memcpy(&a,cmd->data,sizeof a);
    if (cmd->resource>=c->stream->resource_count) return RMGUI_NATIVE_INVALID;
    const rmgui_draw_resource_t *source=&c->stream->resources[cmd->resource];
    rmgui_rect_t dst=cmd->rect,clip=cmd->clip;
    float p[RMGUI_NATIVE_IMAGE_ROWS][4]={{0}};
    rmgui_color_t tint=a.tint;
    unsigned op=cmd->op;
    uint32_t mask=UINT32_MAX;
    int copy=op<=RMGUI_CMD_BLIT_FILTERED;
    int filtered=op>=RMGUI_CMD_BLIT_FILTERED && op<=RMGUI_CMD_BLIT_SHAPED;
    if (op<=RMGUI_CMD_BLIT_STRETCH) {
        a.src=(rmgui_rect_t){0,0,source->width,source->height};
        tint=(rmgui_color_t){255,255,255,255};
        if (op!=RMGUI_CMD_BLIT_STRETCH) {
            int scale=1;
            if (op==RMGUI_CMD_BLIT_SCALED) memcpy(&scale,&a.extra,sizeof scale);
            if (scale<=0) return RMGUI_NATIVE_REFUSED;
            if ((int64_t)source->width*scale>INT_MAX || (int64_t)source->height*scale>INT_MAX)
                return RMGUI_NATIVE_REFUSED;
            dst.w=source->width*scale; dst.h=source->height*scale;
        } else p[0][0]=1;
    }
    if (op==RMGUI_CMD_BLIT_FILTERED) tint=(rmgui_color_t){255,255,255,255};
    rmgui_rect_t rounded=dst,shape=dst;
    int radius=0;
    if (op==RMGUI_CMD_BLIT_MASKED) {
        rmgui_target_mask_args_t m;
        if (!payload(c->stream,a.extra,&m,sizeof m)) return RMGUI_NATIVE_INVALID;
        rounded=m.mask; radius=m.radius;
    } else if (op==RMGUI_CMD_BLIT_SHAPED) mask=a.extra;
    else if (op==RMGUI_CMD_COMPOSITE) {
        rmgui_target_composite_args_t m;
        if (!payload(c->stream,a.extra,&m,sizeof m)) return RMGUI_NATIVE_INVALID;
        rounded=m.mask; shape=m.shape_rect; radius=m.radius;
        mask=m.shape_resource; filtered=!m.nearest;
    }
    if (mask!=UINT32_MAX && (mask>=c->stream->resource_count ||
        c->stream->resources[mask].kind!=RMGUI_RESOURCE_PINNED_MASK)) return RMGUI_NATIVE_INVALID;
    if (dst.w<=0 || dst.h<=0 || source->width<=0 || source->height<=0) return RMGUI_NATIVE_OK;
    if (!precise(dst) || !precise(a.src) || !precise(rounded) ||
        (mask!=UINT32_MAX && !precise(shape))) return RMGUI_NATIVE_REFUSED;
    if (a.src.w<=0 || a.src.h<=0 || a.src.x<0 || a.src.y<0 ||
        (int64_t)a.src.x+a.src.w>source->width || (int64_t)a.src.y+a.src.h>source->height)
        return RMGUI_NATIVE_REFUSED;
    int scope_source=source->kind==RMGUI_RESOURCE_SUBSTREAM ||
        source->kind==RMGUI_RESOURCE_CAPTURE_RGBA;
    int external=0;
    if (filtered && c->native && source->kind==RMGUI_RESOURCE_PINNED_RGBA)
        for (size_t i=0;i<c->native->frame.external_resource_count;++i)
            if (source->borrowed==c->native->frame.external_resources[i].binding.source) {
                external=1;
                break;
            }
    if (filtered && !scope_source && !external && c->native &&
        c->native->storage_layout.profile.nearest_only) return RMGUI_NATIVE_REFUSED;
    if (c->region) {
        rmgui_rect_t visible=rmgui_rect_intersect(dst,*c->region);
        visible=rmgui_rect_intersect(visible,clip);
        visible=rmgui_rect_intersect(visible,rounded);
        if (mask!=UINT32_MAX) visible=rmgui_rect_intersect(visible,shape);
        if (visible.w<=0 || visible.h<=0) {
            ++c->native->pending_stats.culled_commands;
            return RMGUI_NATIVE_OK;
        }
    }
    int reduce_external=filtered && (scope_source || external) &&
        ((int64_t)a.src.w>2*(int64_t)dst.w || (int64_t)a.src.h>2*(int64_t)dst.h);
    if (op==RMGUI_CMD_NINE || op==RMGUI_CMD_TILE || op==RMGUI_CMD_NINE_SHADE || op==RMGUI_CMD_TILE_SHADE) {
        rmgui_native_result_t r=rmgui__native_sprites_parameters(c,&a,p);
        if (r!=RMGUI_NATIVE_OK) return r;
    } else if (filtered) p[0][0]=2;
    /* A plain stretched nine-patch is nine stretch cells: the nine shader's
     * per-pixel cell search and tiling arithmetic run for no pixel that a
     * constant-extent stretch does not already produce with the same
     * mapping, at roughly half the per-pixel cost on the Intel UHD P630. */
    struct { rmgui_rect_t dst,src; } cells[9];
    size_t cell_count=1;
    int split=0;
    if (op==RMGUI_CMD_NINE && p[6][1]==0.0f && p[6][2]==0.0f) {
        split=1; cell_count=0;
        int64_t dx[4]={dst.x,dst.x+(int)p[4][0],(int64_t)dst.x+dst.w-(int)p[4][2],(int64_t)dst.x+dst.w};
        int64_t dy[4]={dst.y,dst.y+(int)p[4][1],(int64_t)dst.y+dst.h-(int)p[4][3],(int64_t)dst.y+dst.h};
        int sw[3]={(int)p[3][0],a.src.w-(int)p[3][0]-(int)p[3][2],(int)p[3][2]};
        int sh[3]={(int)p[3][1],a.src.h-(int)p[3][1]-(int)p[3][3],(int)p[3][3]};
        int sx[3]={a.src.x,a.src.x+(int)p[3][0],a.src.x+a.src.w-(int)p[3][2]};
        int sy[3]={a.src.y,a.src.y+(int)p[3][1],a.src.y+a.src.h-(int)p[3][3]};
        for (int j=0;j<3;++j) for (int i=0;i<3;++i) {
            if (dx[i+1]<=dx[i] || dy[j+1]<=dy[j] || sw[i]<=0 || sh[j]<=0) continue;
            if (rmgui__native_outside(c,dx[i],dy[j],dx[i+1],dy[j+1])) continue;
            cells[cell_count].dst=(rmgui_rect_t){(int)dx[i],(int)dy[j],
                (int)(dx[i+1]-dx[i]),(int)(dy[j+1]-dy[j])};
            cells[cell_count++].src=(rmgui_rect_t){sx[i],sy[j],sw[i],sh[j]};
        }
        p[0][0]=1;
    }
    if (cell_count==0) return RMGUI_NATIVE_OK;
    rect(p[1],rounded); rect(p[2],shape);
    float limit=(float)(rounded.w<rounded.h ? rounded.w : rounded.h)*0.5f;
    p[0][1]=radius>0 ? ((float)radius<limit ? (float)radius : limit) : 0;
    p[0][2]=mask!=UINT32_MAX ? 1.0f : 0.0f;
    clip=rmgui_rect_intersect(clip,rounded);
    if (mask!=UINT32_MAX) clip=rmgui_rect_intersect(clip,shape);
    clip=rmgui_rect_intersect(clip,(rmgui_rect_t){0,0,c->width,c->height});
    if (rmgui_rect_intersect(dst,clip).w<=0 || rmgui_rect_intersect(dst,clip).h<=0)
        return RMGUI_NATIVE_OK;
    rmgui__gpu_slot_id reduced=RMGUI_GPU_SLOT_INVALID;
    if (reduce_external) {
        rmgui__gpu_slot_id original=c->writer->counting ? RMGUI_GPU_SLOT_WHITE :
            c->resource_map[cmd->resource];
        rmgui_rect_t reduced_rect;
        rmgui_native_result_t result=scope_source ?
            rmgui__native_blur_minify_as(c,original,a.src,dst.w,dst.h,
                RMGUI_NATIVE_STRAIGHT_RGBA,&reduced,&reduced_rect) :
            rmgui__native_blur_minify(c,original,a.src,dst.w,dst.h,&reduced,&reduced_rect);
        if (result!=RMGUI_NATIVE_OK) return result;
        a.src=reduced_rect;
    }
    rmgui__native_writer_t *w=c->writer;
    size_t base=w->parameter_count,first=w->instance_count;
    size_t parameter_rows=split ?
        RMGUI_NATIVE_BLIT_ROWS :
        op==RMGUI_CMD_NINE_SHADE || op==RMGUI_CMD_TILE_SHADE ?
        RMGUI_NATIVE_IMAGE_ROWS : op==RMGUI_CMD_NINE || op==RMGUI_CMD_TILE ?
        RMGUI_NATIVE_SPRITE_ROWS : RMGUI_NATIVE_BLIT_ROWS;
    float (*rows)[4]=NULL;
    int wide=a.src.x>UINT16_MAX-a.src.w || a.src.y>UINT16_MAX-a.src.h;
    rmgui_native_result_t r=rmgui__native_write_parameters(w,parameter_rows+(wide ? cell_count : 0),&rows);
    if (r!=RMGUI_NATIVE_OK) return r;
    if (rows) memcpy(rows,p,parameter_rows*sizeof *rows);
    rmgui__native_instance_t *v=NULL;
    r=rmgui__native_write_instances(w,cell_count,&v);
    if (r!=RMGUI_NATIVE_OK) return r;
    rmgui__native_run_key_t key={.program=RMGUI_NATIVE_PROGRAM_PAINT,
        .blend=copy ? RMGUI_NATIVE_BLEND_REPLACE : RMGUI_NATIVE_BLEND_OVER,
        .target=c->target,.source=RMGUI_GPU_SLOT_WHITE,.mask=RMGUI_GPU_SLOT_WHITE,
        .sampler=filtered ? RMGUI_NATIVE_LINEAR : RMGUI_NATIVE_NEAREST,
        .mask_sampler=RMGUI_NATIVE_NEAREST,.alpha=RMGUI_NATIVE_STRAIGHT_RGBA};
    if (!w->counting && c->resource_map) {
        key.source=reduced!=RMGUI_GPU_SLOT_INVALID ? reduced : c->resource_map[cmd->resource];
        if (mask!=UINT32_MAX) key.mask=c->resource_map[mask];
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(c->store,key.source,&view)) return RMGUI_NATIVE_INVALID;
        key.alpha=scope_source && reduced==RMGUI_GPU_SLOT_INVALID ?
            RMGUI_NATIVE_STRAIGHT_RGBA : view.representation;
    }
    rmgui__native_quad_t *q=(void *)v;
    for (size_t k=0;q && k<cell_count;++k) {
        rmgui_rect_t src=split ? cells[k].src : a.src;
        rect(q[k].rect,split ? cells[k].dst : dst);
        rect(q[k].clip,clip);
        q[k].clip[2]+=q[k].clip[0]; q[k].clip[3]+=q[k].clip[1];
        q[k].tint=packed(tint);
        q[k].flags=RMGUI_NATIVE_PAINT_IMAGE|(uint32_t)base;
        if (wide) {
            q[k].flags|=RMGUI_NATIVE_PAINT_WIDE;
            q[k].texels[0]=(uint32_t)(base+parameter_rows+k);
            q[k].texels[1]=0;
            rect(rows[parameter_rows+k],src);
        } else {
            q[k].texels[0]=(uint32_t)src.x|((uint32_t)src.w<<16);
            q[k].texels[1]=(uint32_t)src.y|((uint32_t)src.h<<16);
        }
    }
    return rmgui__native_batch_append(c,&key,first,cell_count,1u<<1);
}
rmgui_native_result_t rmgui__native_image_preflight(rmgui__native_context_t *c) { return image(c); }
rmgui_native_result_t rmgui__native_image_encode(rmgui__native_context_t *c) { return image(c); }

typedef struct {
    sg_image image;
    sg_view view;
    uint64_t version, serial;
    size_t staging_offset, next_upload;
    int valid;
} paint_source;
/* shaders/pipelines index: filtered | multi-source << 1. */
typedef struct {
    sg_shader shaders[4];
    sg_buffer corners,staging;
    sg_sampler nearest,linear;
    sg_pipeline pipelines[4][5];
    paint_source *sources;
    unsigned char *bytes;
    size_t bytes_capacity;
} paint_program;

static sg_pipeline_desc paint_pipeline(sg_shader shader,unsigned blend)
{
    sg_pipeline_desc p={.shader=shader,.sample_count=1,.depth.pixel_format=SG_PIXELFORMAT_NONE,
        .primitive_type=SG_PRIMITIVETYPE_TRIANGLE_STRIP,
        .layout={.buffers={[0]={.stride=2*sizeof(float)},[1]={.stride=sizeof(rmgui__native_quad_t),.step_func=SG_VERTEXSTEP_PER_INSTANCE}},
        .attrs={
            [0]={.buffer_index=0,.format=SG_VERTEXFORMAT_FLOAT2},
            [1]={.buffer_index=1,.offset=offsetof(rmgui__native_quad_t,rect),.format=SG_VERTEXFORMAT_FLOAT4},
            [2]={.buffer_index=1,.offset=offsetof(rmgui__native_quad_t,clip),.format=SG_VERTEXFORMAT_FLOAT4},
            [3]={.buffer_index=1,.offset=offsetof(rmgui__native_quad_t,texels),.format=SG_VERTEXFORMAT_UINT2},
            [4]={.buffer_index=1,.offset=offsetof(rmgui__native_quad_t,tint),.format=SG_VERTEXFORMAT_UBYTE4N},
            [5]={.buffer_index=1,.offset=offsetof(rmgui__native_quad_t,flags),.format=SG_VERTEXFORMAT_UINT}}},
        .colors[0]={.pixel_format=SG_PIXELFORMAT_RGBA8,.blend={.enabled=blend!=RMGUI_NATIVE_BLEND_REPLACE,
            .src_factor_rgb=blend==RMGUI_NATIVE_BLEND_PREMULTIPLIED ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_SRC_ALPHA,
            .dst_factor_rgb=blend==RMGUI_NATIVE_BLEND_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .src_factor_alpha=SG_BLENDFACTOR_ONE,.dst_factor_alpha=blend==RMGUI_NATIVE_BLEND_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}}};
    return p;
}

rmgui_native_result_t rmgui__native_paint_program_create(rmgui_native_t *g)
{
    paint_program *b=calloc(1,sizeof *b);
    if (!b) return RMGUI_NATIVE_BACKEND;
    g->family_state[1]=b;
    if (g->storage_layout.image_staging_bytes) {
        b->sources=calloc(g->store->mask_first,sizeof *b->sources);
        if (!b->sources) return RMGUI_NATIVE_BACKEND;
    }
    for (unsigned variant=0;variant<4;++variant) {
        unsigned filtered=variant&1u,multi=variant>>1;
        const sg_shader_desc *d=multi ? (filtered ?
            rmgui_native410_paint_filtered_multi_shader_desc(sg_query_backend()) :
            rmgui_native410_paint_nearest_multi_shader_desc(sg_query_backend())) : filtered ?
            rmgui_native410_paint_filtered_shader_desc(sg_query_backend()) :
            rmgui_native410_paint_nearest_shader_desc(sg_query_backend());
        if (!d) return RMGUI_NATIVE_BACKEND;
        sg_shader_desc shader=*d;
        if (sg_query_backend()==SG_BACKEND_GLCORE) {
            shader.vertex_func.source=multi ?
                (const char *)rmgui_native410_native_image_multi_vs_source_glsl330 :
                (const char *)rmgui_native410_native_image_vs_source_glsl330;
            shader.fragment_func.source=multi ? (filtered ?
                (const char *)rmgui_native410_native_image_filtered_multi_fs_source_glsl330 :
                (const char *)rmgui_native410_native_image_nearest_multi_fs_source_glsl330) : filtered ?
                (const char *)rmgui_native410_native_image_filtered_fs_source_glsl330 :
                (const char *)rmgui_native410_native_image_nearest_fs_source_glsl330;
        }
        b->shaders[variant]=sg_make_shader(&shader);
        if (sg_query_shader_state(b->shaders[variant])!=SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
    }
    static const float corners[]={0,0,1,0,0,1,1,1};
    b->corners=sg_make_buffer(&(sg_buffer_desc){.data={corners,sizeof corners}});
    b->nearest=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_NEAREST,.mag_filter=SG_FILTER_NEAREST,
        .wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    b->linear=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_LINEAR,.mag_filter=SG_FILTER_LINEAR,
        .wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    size_t staging_bytes=0;
    for (size_t i=0;b->sources && i<g->store->mask_first;++i) {
        rmgui__gpu_texture_t *t=&g->store->slots[i].texture;
        int w=t->allocated_width,h=t->allocated_height;
        size_t pitch=((size_t)w*8+255)&~(size_t)255;
        size_t bytes=pitch*(size_t)h;
        if (bytes>b->bytes_capacity) b->bytes_capacity=bytes;
        b->sources[i].staging_offset=staging_bytes;
        staging_bytes+=bytes;
        b->sources[i].image=sg_make_image(&(sg_image_desc){.width=t->allocated_width,.height=t->allocated_height,
            .pixel_format=SG_PIXELFORMAT_RGBA16F,.usage.copy_dst=true});
        b->sources[i].view=sg_make_view(&(sg_view_desc){.texture.image=b->sources[i].image});
        if (sg_query_view_state(b->sources[i].view)!=SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
    }
    if (b->bytes_capacity) {
        b->bytes=malloc(b->bytes_capacity);
        b->staging=sg_make_buffer(&(sg_buffer_desc){.size=g->storage_layout.image_staging_bytes,
            .usage={.staging_buffer=true,.copy_src=true,.write_transient=true}});
        if (!b->bytes || sg_query_buffer_state(b->staging)!=SG_RESOURCESTATE_VALID)
            return RMGUI_NATIVE_BACKEND;
    }
    /* Image draws record only REPLACE and OVER (image() picks the blend), and
     * only those runs merge sources: the multi-source variants exist for
     * those two blends alone. */
    for (unsigned variant=0;variant<4;++variant) for (unsigned i=0;i<5;++i) {
        if (variant>>1 && i!=RMGUI_NATIVE_BLEND_REPLACE && i!=RMGUI_NATIVE_BLEND_OVER) continue;
        sg_pipeline_desc p=paint_pipeline(b->shaders[variant],i);
        b->pipelines[variant][i]=sg_make_pipeline(&p);
        if (sg_query_pipeline_state(b->pipelines[variant][i])!=SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
    }
    return sg_query_sampler_state(b->nearest)==SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(b->linear)==SG_RESOURCESTATE_VALID ? RMGUI_NATIVE_OK : RMGUI_NATIVE_BACKEND;
}

void rmgui__native_paint_program_release(rmgui_native_t *g)
{
    paint_program *b=g->family_state[1];
    if (!b) return;
    for (size_t i=0;b->sources && i<g->store->mask_first;++i) {
        if (b->sources[i].view.id) sg_destroy_view(b->sources[i].view);
        if (b->sources[i].image.id) sg_destroy_image(b->sources[i].image);
    }
    for (unsigned variant=0;variant<4;++variant) for (unsigned i=0;i<5;++i)
        if (b->pipelines[variant][i].id) sg_destroy_pipeline(b->pipelines[variant][i]);
    if (b->nearest.id) sg_destroy_sampler(b->nearest);
    if (b->linear.id) sg_destroy_sampler(b->linear);
    if (b->corners.id) sg_destroy_buffer(b->corners);
    if (b->staging.id) sg_destroy_buffer(b->staging);
    for (unsigned variant=0;variant<4;++variant)
        if (b->shaders[variant].id) sg_destroy_shader(b->shaders[variant]);
    free(b->bytes); free(b->sources); free(b); g->family_state[1]=NULL;
}

static uint16_t half(float x)
{
    uint32_t bits; memcpy(&bits,&x,sizeof bits);
    if (x==0) return 0;
    int exponent=(int)((bits>>23)&255)-127+15;
    uint32_t mantissa=(bits&0x7fffff)|0x800000;
    if (exponent<=0) return exponent < -10 ? 0 : (uint16_t)((mantissa+(1u<<(13-exponent)))>>(14-exponent));
    return (uint16_t)(((uint32_t)exponent<<10)+((bits&0x7fffff)+4096)/8192);
}

int rmgui__native_paint_pool_slot(const rmgui__gpu_store_t *store,rmgui__gpu_slot_id source)
{
    if (source<2 || source>=store->texture_count) return -1;
    size_t slot=store->texture_slots[source];
    return slot<store->mask_first ? (int)slot : -1;
}

/* Filtered sampling clamps to logical texel centres. Keep one replicated
 * neighbour at a padded edge for normalized-coordinate rounding. */
static void filtered_extent(const rmgui__gpu_pool_slot_t *s,int *w,int *h)
{
    *w=s->content.width+(s->content.width<s->texture.allocated_width);
    *h=s->content.height+(s->content.height<s->texture.allocated_height);
}

static void premultiply(rmgui_native_t *g,size_t slot)
{
    paint_program *b=g->family_state[1];
    rmgui__gpu_pool_slot_t *s=&g->store->slots[slot];
    paint_source *cached=&b->sources[slot];
    int w,h;
    filtered_extent(s,&w,&h);
    size_t pitch=((size_t)w*8+255)&~(size_t)255;
    size_t size=pitch*(size_t)h;
    for (int y=0;y<s->content.height;++y) {
        uint16_t *row=(void *)(b->bytes+(size_t)y*pitch);
        const unsigned char *p=s->shadow+(size_t)y*s->content.width*4;
        for (int x=0;x<s->content.width;++x,p+=4) {
            float alpha=p[3]/255.0f;
            for (int ch=0;ch<3;++ch) row[4*x+ch]=half((p[ch]/255.0f)*alpha);
            row[4*x+3]=half(alpha);
        }
        if (w>s->content.width) memcpy(row+4*(w-1),row+4*(w-2),8);
        size_t used=(size_t)w*8;
        if (used<pitch) memset((unsigned char *)row+used,0,pitch-used);
    }
    if (h>s->content.height)
        memcpy(b->bytes+(size_t)(h-1)*pitch,b->bytes+(size_t)(h-2)*pitch,pitch);
    sg_write_buffer_transient(&(sg_write_buffer_desc){.src.data={b->bytes,size},
        .dst={.buffer=b->staging,.offset=cached->staging_offset}});
    cached->valid=1; cached->version=s->content_version;
    g->pending_stats.image_upload_bytes+=size; g->pending_stats.staging_upload_bytes+=size;
}

static void copy_source(rmgui_native_t *g,size_t slot)
{
    paint_program *b=g->family_state[1];
    paint_source *cached=&b->sources[slot];
    int w,h;
    filtered_extent(&g->store->slots[slot],&w,&h);
    size_t pitch=((size_t)w*8+255)&~(size_t)255;
    sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
        .src={.buffer=b->staging,.offset=cached->staging_offset,.bytes_per_row=(int)pitch,
            .bytes_per_slice=(int)(pitch*(size_t)h)},
        .dst.image=cached->image,.size={.width=w,.height=h,.num_slices=1}});
}

rmgui_native_result_t rmgui__native_paint_program_upload(rmgui_native_t *g)
{
    paint_program *b=g->family_state[1];
    if (!b->sources) return RMGUI_NATIVE_OK;
    size_t first=SIZE_MAX;
    for (size_t i=0;i<g->writer.run_count;++i) {
        const rmgui__native_run_t *run=&g->writer.runs[i];
        if (run->key.program!=RMGUI_NATIVE_PROGRAM_PAINT || run->key.sampler==RMGUI_NATIVE_NEAREST) continue;
        for (uint32_t k=0;k<(run->source_count ? run->source_count : 1u);++k) {
            int slot=rmgui__native_paint_pool_slot(g->store,run->source_count ? run->sources[k] : run->key.source);
            if (slot<0) continue;
            paint_source *cached=&b->sources[slot];
            rmgui__gpu_pool_slot_t *source=&g->store->slots[slot];
            if (cached->valid && cached->serial==g->store->serial) continue;
            if (!cached->valid || cached->version!=source->content_version) {
                premultiply(g,(size_t)slot);
                cached->next_upload=first;
                first=(size_t)slot;
            }
            cached->serial=g->store->serial;
        }
    }
    /* Finish every transient write before the first copy reads staging. */
    for (size_t slot=first;slot!=SIZE_MAX;slot=b->sources[slot].next_upload)
        copy_source(g,slot);
    return RMGUI_NATIVE_OK;
}

/* The source a filtered paint samples, its premultiplied copy for pool
 * images, and whether that view holds premultiplied RGBA. */
static int paint_view(rmgui_native_t *g,const rmgui__native_run_t *run,rmgui__gpu_slot_id id,
    rmgui__gpu_store_view_t *source,sg_view *view,float *representation)
{
    paint_program *b=g->family_state[1];
    if (!rmgui__gpu_store_view(g->store,id,source)) return 0;
    *view=source->view;
    *representation=run->key.alpha==RMGUI_NATIVE_PREMULTIPLIED_RGBA ? 1.0f : 0.0f;
    if (run->key.sampler!=RMGUI_NATIVE_NEAREST) {
        int slot=rmgui__native_paint_pool_slot(g->store,id);
        if (slot>=0) { *view=b->sources[slot].view; *representation=1; }
    }
    return 1;
}

void rmgui__native_paint_program_draw(rmgui_native_t *g,const rmgui__native_pass_t *pass,
    const rmgui__native_run_t *run,rmgui__native_paint_draw_state_t *state)
{
    paint_program *b=g->family_state[1];
    rmgui__gpu_store_view_t source,mask,atlas;
    sg_view view;
    float representation;
    if (!paint_view(g,run,run->key.source,&source,&view,&representation) ||
        !rmgui__gpu_store_view(g->store,run->key.mask,&mask) ||
        !rmgui__gpu_store_view(g->store,RMGUI_GPU_SLOT_GLYPH,&atlas)) return;
    int filtered=run->key.sampler!=RMGUI_NATIVE_NEAREST;
    int multi=run->source_count>1;
    float vertex[4]={(float)pass->width,(float)pass->height,sg_query_features().origin_top_left ? -1.0f : 1.0f,RMGUI_NATIVE_PARAMETER_WIDTH};
    float fragment[12+8*RMGUI_NATIVE_PAINT_SOURCES]={0};
    size_t fragment_size=16*sizeof(float);
    sg_bindings bindings={.vertex_buffers={b->corners,g->instance_buffer},
        .vertex_buffer_offsets[1]=run->instance_offset,
        .views={[0]=atlas.view,[1]=view,[2]=mask.view,[3]=g->parameter_view,[4]=source.view},
        .samplers={[0]=b->linear,[1]=filtered && representation>0 ? b->linear : b->nearest,[2]=b->nearest,[3]=b->nearest,[4]=b->nearest}};
    if (!multi) {
        const float single[16]={(float)source.allocated_width,(float)source.allocated_height,(float)source.width,(float)source.height,
            (float)mask.allocated_width,(float)mask.allocated_height,(float)mask.width,(float)mask.height,
            RMGUI_NATIVE_PARAMETER_WIDTH,representation,source.v_up ? 1.0f : 0.0f,mask.v_up ? 1.0f : 0.0f,
            (float)atlas.allocated_width,(float)atlas.allocated_height,0,0};
        memcpy(fragment,single,sizeof single);
    } else {
        /* Views 5..7 carry run sources 1.. and 8..10 their straight originals;
         * unused slots repeat source 0. Every source has its own extent and
         * settings row after the mask, shared settings and atlas rows. */
        const float shared[12]={(float)mask.allocated_width,(float)mask.allocated_height,(float)mask.width,(float)mask.height,
            RMGUI_NATIVE_PARAMETER_WIDTH,0,0,mask.v_up ? 1.0f : 0.0f,
            (float)atlas.allocated_width,(float)atlas.allocated_height,0,0};
        memcpy(fragment,shared,sizeof shared);
        fragment_size=sizeof fragment;
        for (unsigned i=0;i<RMGUI_NATIVE_PAINT_SOURCES;++i) {
            rmgui__gpu_store_view_t other=source;
            sg_view other_view=view;
            float other_representation=representation;
            if (i && i<run->source_count &&
                !paint_view(g,run,run->sources[i],&other,&other_view,&other_representation)) return;
            if (i) { bindings.views[4+i]=other_view; bindings.views[7+i]=other.view; }
            float *extent=fragment+12+i*4,*settings=fragment+12+4*RMGUI_NATIVE_PAINT_SOURCES+i*4;
            extent[0]=(float)other.allocated_width; extent[1]=(float)other.allocated_height;
            extent[2]=(float)other.width; extent[3]=(float)other.height;
            settings[1]=other_representation; settings[2]=other.v_up ? 1.0f : 0.0f;
        }
    }
    int pipeline=(multi*2+filtered)*5+(int)run->key.blend;
    int changed=state->pipeline!=pipeline;
    if (changed) {
        sg_apply_pipeline(b->pipelines[multi*2+filtered][run->key.blend]);
        sg_apply_uniforms(0,&(sg_range){vertex,sizeof vertex});
        ++g->pending_stats.pipeline_changes;
    }
    if (changed || rmgui__gpu_compare(g->store,state->fragment,fragment,fragment_size)) {
        sg_apply_uniforms(1,&(sg_range){fragment,fragment_size});
        memcpy(state->fragment,fragment,fragment_size);
    }
    state->pipeline=pipeline;
    sg_apply_bindings(&bindings); sg_draw(0,4,(int)run->count);
    ++g->pending_stats.binding_changes; ++g->pending_stats.draws;
}
