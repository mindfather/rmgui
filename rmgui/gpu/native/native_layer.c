#include "native_effects.h"
#include "native_blur.h"
#include "target_composite.h"
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const rmgui_fb_t *output;
    rmgui__gpu_slot_id source;
    size_t offset, bytes, command_index;
} native_capture;
typedef struct {
    void *part[3];
    rmgui__native_scope_state_t scopes[RMGUI_TARGET_LAYER_DEPTH_MAX];
    size_t depth, capture_count, capture_bytes, preflight_capture_bytes;
    size_t ordered_command;
    size_t next_blur_clip;
    native_capture *captures;
    rmgui_rect_t *capture_rois;
    unsigned char *capture_pixels;
    unsigned char *surface_class;
    rmgui__gpu_slot_id root;
    rmgui_rect_t root_region;
    uint32_t counting_target;
} native_effect_state;

static native_effect_state *state(rmgui_native_t *g)
{ return g->family_state[4]; }

void **rmgui__native_effect_state(rmgui_native_t *g, unsigned part)
{ return g && state(g) && part<3 ? &state(g)->part[part] : NULL; }

rmgui_native_result_t rmgui__native_effects_state_create(rmgui_native_t *g)
{
    native_effect_state *s=calloc(1,sizeof *s);
    if (!s) return RMGUI_NATIVE_BACKEND;
    g->family_state[4]=s;
    if (g->desc.storage.readback) {
        s->captures=calloc(g->desc.storage.resources,sizeof *s->captures);
        s->capture_pixels=malloc(g->desc.storage.upload_bytes);
    }
    s->surface_class=calloc(g->store->slot_count ? g->store->slot_count : 1,1);
    size_t surface_count=g->store->slot_count-g->store->surface_first;
    if (surface_count) s->capture_rois=calloc(surface_count,sizeof *s->capture_rois);
    size_t old=g->store->desc.image_resources;
    if (g->desc.dependencies>(SIZE_MAX-old-2)/3) return RMGUI_NATIVE_ARGS;
    size_t count=old+3*g->desc.dependencies+2;
    if (count>(size_t)INT_MAX/sizeof(rmgui__gpu_texture_t)) return RMGUI_NATIVE_ARGS;
    rmgui__gpu_texture_t *textures=calloc(count,sizeof *textures);
    rmgui_native_alpha_t *representations=calloc(count,sizeof *representations);
    size_t *texture_slots=calloc(count,sizeof *texture_slots);
    if ((g->desc.storage.readback && (!s->captures || !s->capture_pixels)) ||
        !s->surface_class || (surface_count && !s->capture_rois) ||
        !textures || !representations || !texture_slots) {
        free(textures); free(representations); free(texture_slots);
        return RMGUI_NATIVE_BACKEND;
    }
    memcpy(textures,g->store->textures,(old+2)*sizeof *textures);
    memcpy(representations,g->store->representations,(old+2)*sizeof *representations);
    memcpy(texture_slots,g->store->texture_slots,(old+2)*sizeof *texture_slots);
    free(g->store->textures); free(g->store->representations);
    free(g->store->texture_slots);
    g->store->textures=textures; g->store->representations=representations;
    g->store->texture_slots=texture_slots;
    g->store->desc.image_resources=count-2;
    return RMGUI_NATIVE_OK;
}

void rmgui__native_effects_state_release(rmgui_native_t *g)
{
    native_effect_state *s=state(g);
    if (!s) return;
    free(s->captures); free(s->capture_pixels); free(s->capture_rois); free(s->surface_class); free(s);
    g->family_state[4]=NULL;
}

void rmgui__native_effects_frame_begin(rmgui_native_t *g)
{
    native_effect_state *s=state(g);
    if (!s) return;
    s->depth=s->capture_count=s->capture_bytes=s->preflight_capture_bytes=0;
    s->counting_target=2; s->root=RMGUI_GPU_SLOT_INVALID;
    s->ordered_command=SIZE_MAX;
    s->next_blur_clip=SIZE_MAX;
    s->root_region=(rmgui_rect_t){0};
    if (s->surface_class) memset(s->surface_class,0,g->store->slot_count);
}

rmgui_native_result_t rmgui__native_effect_target(rmgui__native_context_t *c,
    int width, int height, rmgui__gpu_slot_id *out)
{
    if (width<1 || height<1 || !out) return RMGUI_NATIVE_INVALID;
    if (c->writer->counting) {
        *out=UINT32_MAX-state(c->native)->counting_target++;
        return RMGUI_NATIVE_OK;
    }
    rmgui_draw_resource_t resource={.kind=RMGUI_RESOURCE_SUBSTREAM,
        .width=width,.height=height};
    size_t index=SIZE_MAX;
    rmgui_native_result_t result=rmgui__gpu_store_bind(c->store,c->stream,&resource,out,&index);
    if (result==RMGUI_NATIVE_OK) state(c->native)->surface_class[index]=4;
    return result;
}

void rmgui__native_effect_target_release(rmgui__native_context_t *c,
    rmgui__gpu_slot_id target)
{
    if (c->writer->counting || target>=c->store->texture_count) return;
    rmgui__gpu_store_unclaim(c->store,target);
}

void rmgui__native_scope_enter(rmgui_native_t *g, rmgui__gpu_slot_id target,
    uint32_t scope, int width, int height, rmgui_rect_t region, int load)
{
    native_effect_state *s=state(g);
    if (s->depth>=RMGUI_TARGET_LAYER_DEPTH_MAX) return;
    s->scopes[s->depth++]=(rmgui__native_scope_state_t){.target=target,
        .first_run=g->writer.run_count,.scope=scope,.width=width,.height=height,
        .region=region,.load=load};
}
void rmgui__native_scope_leave(rmgui_native_t *g)
{ if (state(g)->depth) --state(g)->depth; }

rmgui_native_result_t rmgui__native_scope_flush(rmgui__native_context_t *c)
{
    if (c->writer->counting) return RMGUI_NATIVE_OK;
    native_effect_state *s=state(c->native);
    if (!s->depth) return RMGUI_NATIVE_STATE;
    rmgui__native_scope_state_t *scope=&s->scopes[s->depth-1];
    size_t count=c->writer->run_count-scope->first_run;
    if (!count && scope->load) return RMGUI_NATIVE_OK;
    rmgui__native_pass_t pass={.kind=scope->scope==0 ? RMGUI_NATIVE_PASS_UI : RMGUI_NATIVE_PASS_LAYER,
        .target=scope->target,.region=scope->region,.first_run=scope->first_run,
        .run_count=count,.scope=scope->scope,.width=scope->width,.height=scope->height,
        .load=scope->load};
    rmgui_native_result_t result=rmgui__native_write_pass(c->writer,&pass);
    if (result!=RMGUI_NATIVE_OK) return result;
    scope->first_run=c->writer->run_count; scope->load=1;
    ++c->native->pending_stats.flushes[3];
    return RMGUI_NATIVE_OK;
}

/* Both rectangles have already been clipped to the same logical surface. */
static void include_rect(rmgui_rect_t *dst,rmgui_rect_t r)
{
    if (r.w<=0 || r.h<=0) return;
    if (dst->w<=0 || dst->h<=0) { *dst=r; return; }
    int left=r.x<dst->x ? r.x : dst->x,top=r.y<dst->y ? r.y : dst->y;
    int right=r.x+r.w, bottom=r.y+r.h;
    if (dst->x+dst->w>right) right=dst->x+dst->w;
    if (dst->y+dst->h>bottom) bottom=dst->y+dst->h;
    *dst=(rmgui_rect_t){left,top,right-left,bottom-top};
}

static void root_include(native_effect_state *s,rmgui_rect_t r,int width,int height)
{
    include_rect(&s->root_region,rmgui_rect_intersect(r,(rmgui_rect_t){0,0,width,height}));
}

rmgui_native_result_t rmgui__native_effect_read(rmgui__native_context_t *c,
    rmgui_rect_t region)
{
    if (c->writer->counting && c->scope==0 && state(c->native)->ordered_command==SIZE_MAX)
        state(c->native)->ordered_command=c->command_index;
    rmgui_native_result_t result=rmgui__native_scope_flush(c);
    if (result==RMGUI_NATIVE_OK && c->writer->counting && c->scope==0)
        root_include(state(c->native),region,c->width,c->height);
    return result;
}

rmgui_native_result_t rmgui__native_effect_snapshot(rmgui__native_context_t *c,
    rmgui_rect_t region, rmgui__gpu_slot_id *out)
{
    rmgui_native_result_t result=rmgui__native_effect_read(c,region);
    if (result==RMGUI_NATIVE_OK)
        result=rmgui__native_effect_target(c,region.w,region.h,out);
    if (result==RMGUI_NATIVE_OK)
        result=rmgui__native_blur_copy(c,c->target,region,*out,region.w,region.h,1);
    if (result==RMGUI_NATIVE_OK && !c->writer->counting) {
        if (c->scope==0) ++c->native->pending_stats.root_copies;
        c->native->pending_stats.copied_pixels+=(size_t)region.w*(size_t)region.h;
        c->native->pending_stats.dependency_pixels+=(size_t)region.w*(size_t)region.h;
    }
    return result;
}

static int gpu_only(const rmgui_native_t *g, const rmgui_fb_t *output)
{
    for (size_t i=0;i<g->frame.gpu_only_capture_count;++i)
        if (g->frame.gpu_only_captures[i]==output) return 1;
    return 0;
}

static rmgui_rect_t *capture_roi(rmgui_native_t *g,rmgui__gpu_slot_id id)
{
    return &state(g)->capture_rois[g->store->texture_slots[id]-g->store->surface_first];
}

rmgui_native_result_t rmgui__native_capture_preflight(rmgui__native_context_t *c)
{
    if (c->command->rect.w==0 || c->command->rect.h==0) return RMGUI_NATIVE_OK;
    const rmgui_draw_resource_t *r=&c->stream->resources[c->command->resource];
    const rmgui_fb_t *output=r->borrowed;
    if (!gpu_only(c->native,output)) {
        if (!c->native->desc.storage.readback) return RMGUI_NATIVE_REFUSED;
        native_effect_state *s=state(c->native);
        size_t bytes=(size_t)output->width*(size_t)output->height*4;
        if (bytes>c->native->desc.storage.upload_bytes-s->preflight_capture_bytes) {
            c->native->status.capacity=RMGUI_NATIVE_CAPACITY_UPLOAD;
            return RMGUI_NATIVE_STORAGE_EXHAUSTED;
        }
        s->preflight_capture_bytes+=bytes;
    }
    rmgui__gpu_slot_id target;
    return rmgui__native_effect_snapshot(c,c->command->rect,&target);
}

rmgui_native_result_t rmgui__native_capture_encode(rmgui__native_context_t *c)
{
    if (c->command->rect.w==0 || c->command->rect.h==0) return RMGUI_NATIVE_OK;
    rmgui_native_t *g=c->native;
    rmgui__gpu_slot_id target=c->resource_map[c->command->resource];
    const rmgui_fb_t *output=c->stream->resources[c->command->resource].borrowed;
    int gpu=gpu_only(g,output);
    rmgui_rect_t clip=gpu ? *capture_roi(g,target) : (rmgui_rect_t){0,0,output->width,output->height};
    if (clip.w<=0 || clip.h<=0) return RMGUI_NATIVE_OK;
    rmgui_native_result_t result=rmgui__native_scope_flush(c);
    if (result==RMGUI_NATIVE_OK)
        result=rmgui__native_blur_copy_scissored(c,c->target,c->command->rect,target,
            output->width,output->height,1,clip);
    if (result!=RMGUI_NATIVE_OK) return result;
    native_effect_state *s=state(g);
    if (!gpu) {
        size_t bytes=(size_t)output->width*(size_t)output->height*4;
        if (s->capture_count==c->native->desc.storage.resources ||
            bytes>c->native->desc.storage.upload_bytes-s->capture_bytes)
            return RMGUI_NATIVE_STORAGE_EXHAUSTED;
        s->captures[s->capture_count++]=(native_capture){.output=output,.source=target,
            .offset=s->capture_bytes,.bytes=bytes,.command_index=c->command_index};
        s->capture_bytes+=bytes;
    }
    ++g->pending_stats.capture_copies;
    if (c->scope==0) ++g->pending_stats.root_copies;
    g->pending_stats.copied_pixels+=(size_t)clip.w*(size_t)clip.h;
    return RMGUI_NATIVE_OK;
}

rmgui_native_result_t rmgui__native_effects_readbacks(rmgui_native_t *g)
{
    native_effect_state *s=state(g);
    for (size_t i=0;i<s->capture_count;++i) {
        const native_capture *capture=&s->captures[i];
        g->status.opcode=RMGUI_CMD_CAPTURE;
        g->status.command_index=capture->command_index;
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(g->store,capture->source,&view)) return RMGUI_NATIVE_BACKEND;
        rmgui_native_result_t result=g->desc.storage.readback(g->desc.storage.readback_userdata,
            view.image,(rmgui_rect_t){0,0,capture->output->width,capture->output->height},
            s->capture_pixels+capture->offset,(size_t)capture->output->width*4);
        if (result!=RMGUI_NATIVE_OK) return result;
        ++g->pending_stats.readbacks; g->pending_stats.readback_bytes+=capture->bytes;
    }
    return RMGUI_NATIVE_OK;
}
void rmgui__native_effects_publish(rmgui_native_t *g)
{
    native_effect_state *s=state(g);
    for (size_t i=0;i<s->capture_count;++i)
        memcpy(s->captures[i].output->pixels,s->capture_pixels+s->captures[i].offset,s->captures[i].bytes);
}

rmgui__gpu_slot_id rmgui__native_root_target(rmgui_native_t *g)
{ return state(g)->root; }

rmgui_rect_t rmgui__native_root_region(rmgui_native_t *g)
{ return state(g)->root_region; }

/* The ordinary image shaders use left-edge integer coordinates for scaled
 * copies, endpoint-aligned coordinates for nearest stretches, and pixel
 * centers for bilinear. Bound the float modes on both sides of a texel
 * boundary, including the second explicit tap of the straight-alpha filter. */
static void capture_axis(int first,int count,int span,int origin,int extent,
    int filtered,int stretch,int *lo,int *size)
{
    int last=first+count-1,min_index,max_index;
    if (filtered) {
        double guard=8.0*FLT_EPSILON*(origin+extent);
        min_index=(int)floor((first+0.5)*extent/span-0.5-guard);
        max_index=(int)floor((last+0.5)*extent/span-0.5+guard)+1;
    } else if (stretch && span>1 && span!=extent) {
        double guard=8.0*FLT_EPSILON*extent;
        min_index=(int)floor((double)first*(extent-1)/(span-1)+0.5-guard);
        max_index=(int)floor((double)last*(extent-1)/(span-1)+0.5+guard);
    } else {
        min_index=(int)((int64_t)first*extent/span);
        max_index=(int)((int64_t)last*extent/span);
        if (stretch && span==1) min_index=max_index=0;
    }
    if (min_index<0) min_index=0;
    if (max_index>=extent) max_index=extent-1;
    *lo=origin+min_index;
    *size=max_index-min_index+1;
}

static rmgui_rect_t capture_image_roi(const rmgui__native_context_t *c,
    rmgui_rect_t full,rmgui_rect_t demand)
{
    const rmgui_draw_command_t *cmd=c->command;
    rmgui_target_blit_args_t a;
    memcpy(&a,cmd->data,sizeof a);
    rmgui_rect_t dst=cmd->rect,clip=rmgui_rect_intersect(cmd->clip,demand);
    int filtered=0,stretch=0;
    switch (cmd->op) {
    case RMGUI_CMD_BLIT: case RMGUI_CMD_BLIT_SCALED: {
        int scale=1;
        if (cmd->op==RMGUI_CMD_BLIT_SCALED) memcpy(&scale,&a.extra,sizeof scale);
        dst.w=full.w*scale; dst.h=full.h*scale;
        a.src=full;
        break;
    }
    case RMGUI_CMD_BLIT_STRETCH:
        stretch=1; a.src=full;
        break;
    case RMGUI_CMD_BLIT_FILTERED: case RMGUI_CMD_BLIT_SHAPED:
        filtered=1;
        break;
    case RMGUI_CMD_BLIT_MASKED: {
        rmgui_target_mask_args_t m;
        memcpy(&m,c->stream->payload+a.extra,sizeof m);
        clip=rmgui_rect_intersect(clip,m.mask);
        filtered=1;
        break;
    }
    case RMGUI_CMD_COMPOSITE: {
        rmgui_target_composite_args_t m;
        memcpy(&m,c->stream->payload+a.extra,sizeof m);
        clip=rmgui_rect_intersect(clip,m.mask);
        if (m.shape_resource!=UINT32_MAX) clip=rmgui_rect_intersect(clip,m.shape_rect);
        filtered=!m.nearest;
        break;
    }
    default:
        /* Tiling and other source mappings are not projected. */
        return full;
    }
    rmgui_rect_t visible=rmgui_rect_intersect(dst,clip);
    if (visible.w<=0 || visible.h<=0) return (rmgui_rect_t){0};
    /* The area-reduction pass reads the entire declared source rectangle. */
    if (filtered && ((int64_t)a.src.w>2*(int64_t)dst.w || (int64_t)a.src.h>2*(int64_t)dst.h))
        return a.src;
    /* A very wide offscreen quad can lose its half-pixel in local space. */
    if (dst.w>=(1<<23) || dst.h>=(1<<23)) return full;
    if (!filtered && !stretch && ((int64_t)a.src.w*dst.w>INT_MAX ||
        (int64_t)a.src.h*dst.h>INT_MAX)) return full;
    rmgui_rect_t read;
    capture_axis(visible.x-dst.x,visible.w,dst.w,a.src.x,a.src.w,filtered,stretch,&read.x,&read.w);
    capture_axis(visible.y-dst.y,visible.h,dst.h,a.src.y,a.src.h,filtered,stretch,&read.y,&read.h);
    return read;
}

/* Imported aliases are already resolved and share the producer's surface.
 * Do not project through child transforms or ordered subtree scheduling. */
static void capture_imports(rmgui_native_t *g)
{
    if (!g->stream_guards[0].capture_dependent) return;
    for (size_t i=1;i<g->stream_guard_count;++i) {
        const rmgui__native_stream_guard_t *guard=&g->stream_guards[i];
        for (size_t j=0;j<guard->source->resource_count;++j) {
            const rmgui_draw_resource_t *r=&guard->source->resources[j];
            if (r->kind==RMGUI_RESOURCE_CAPTURE_RGBA && r->offset==SIZE_MAX && r->bytes &&
                gpu_only(g,r->borrowed))
                *capture_roi(g,g->resource_map[guard->map_first+j])=(rmgui_rect_t){0,0,r->width,r->height};
        }
    }
}

/* Reverse painter order lets each capture contribute its demand only to
 * preceding writes. Later root reads (including CPU captures and backdrop
 * halos) can observe a capture consumer even when it lies outside damage. */
static rmgui_native_result_t capture_scope_plan(rmgui_native_t *g,size_t scope,int tail)
{
    native_effect_state *s=state(g);
    const rmgui__native_stream_guard_t *guard=&g->stream_guards[scope];
    const rmgui_draw_stream_t *stream=guard->source;
    rmgui__native_writer_t *w=&g->writer;
    size_t next=w->instance_capacity;
    rmgui__native_context_t c={.native=g,.stream=stream,.scope=(uint32_t)scope,
        .resource_map=g->resource_map+guard->map_first,.width=stream->width,.height=stream->height};
    rmgui_rect_t child_extent={0,0,c.width,c.height};
    const rmgui_rect_t *demand=scope==0 ? &s->root_region : &child_extent;
    for (size_t i=stream->command_count;i-- >0;) {
        const rmgui_draw_command_t *cmd=c.command=&stream->commands[i];
        rmgui_rect_t *roi=NULL,full={0};
        if (g->frame.gpu_only_capture_count && cmd->resource<stream->resource_count) {
            const rmgui_draw_resource_t *r=&stream->resources[cmd->resource];
            if (r->kind==RMGUI_RESOURCE_CAPTURE_RGBA && r->offset!=SIZE_MAX && r->bytes &&
                gpu_only(g,r->borrowed)) {
                roi=capture_roi(g,c.resource_map[cmd->resource]);
                full=(rmgui_rect_t){0,0,r->width,r->height};
            }
        }
        if (cmd->op==RMGUI_CMD_CAPTURE) {
            if (scope!=0) continue;
            rmgui_rect_t read=cmd->rect;
            if (roi) {
                if (roi->w<=0 || roi->h<=0) continue;
                read=(rmgui_rect_t){read.x+roi->x,read.y+roi->y,roi->w,roi->h};
            }
            if (read.w>0 && read.h>0) {
                root_include(s,read,c.width,c.height);
                s->ordered_command=i;
            }
            continue;
        }
        int need=roi && (roi->w!=full.w || roi->h!=full.h);
        int backdrop=cmd->op==RMGUI_CMD_BACKDROP_BLUR;
        if (backdrop || cmd->op==RMGUI_CMD_IMAGE_BLUR) {
            if (!tail && !need && (scope!=0 || !backdrop)) continue;
            rmgui_rect_t visible,read;
            int has_instance;
            rmgui_native_result_t result=rmgui__native_blur_root_roi(&c,*demand,&visible,&read,&has_instance);
            if (result!=RMGUI_NATIVE_OK) return result;
            if (tail && has_instance) {
                /* Preflight reserved one instance per candidate. Encode writes
                 * from the front and consumes these in painter order. */
                memcpy(&w->instances[--next],&visible,sizeof visible);
            }
            if (backdrop && scope==0 && read.w>0 && read.h>0) {
                root_include(s,read,c.width,c.height);
                s->ordered_command=i;
            } else if (!backdrop && need) include_rect(roi,read);
        } else if (need) include_rect(roi,capture_image_roi(&c,full,*demand));
    }
    if (tail) s->next_blur_clip=next;
    return RMGUI_NATIVE_OK;
}

static rmgui_native_result_t root_blur_plan(rmgui_native_t *g)
{
    native_effect_state *s=state(g);
    s->root_region=g->damage.w>0 && g->damage.h>0 ? g->damage : (rmgui_rect_t){0};
    int partial=g->damage.w!=g->frame.width || g->damage.h!=g->frame.height;
    int tail=partial && s->ordered_command!=SIZE_MAX;
    if (!tail && !g->frame.gpu_only_capture_count) return RMGUI_NATIVE_OK;
    if (tail) g->plan_valid=0;
    if (g->frame.gpu_only_capture_count) {
        size_t surface_count=g->store->slot_count-g->store->surface_first;
        if (surface_count) memset(s->capture_rois,0,surface_count*sizeof *s->capture_rois);
        capture_imports(g);
        for (size_t i=1;i<g->stream_guard_count;++i) {
            const rmgui_draw_stream_t *stream=g->stream_guards[i].source;
            for (size_t j=0;j<stream->resource_count;++j) {
                const rmgui_draw_resource_t *r=&stream->resources[j];
                if (r->kind==RMGUI_RESOURCE_CAPTURE_RGBA && r->offset!=SIZE_MAX && r->bytes &&
                    gpu_only(g,r->borrowed)) {
                    rmgui_native_result_t result=capture_scope_plan(g,i,0);
                    if (result!=RMGUI_NATIVE_OK) return result;
                    break;
                }
            }
        }
    }
    s->ordered_command=SIZE_MAX;
    return capture_scope_plan(g,0,tail);
}

rmgui_rect_t rmgui__native_effect_blur_clip(rmgui__native_context_t *c,rmgui_rect_t visible)
{
    if (c->writer->counting || c->scope!=0) return visible;
    if (c->target==RMGUI_GPU_SLOT_INVALID) return rmgui_rect_intersect(visible,c->native->damage);
    native_effect_state *s=state(c->native);
    if (s->next_blur_clip!=SIZE_MAX)
        memcpy(&visible,&c->writer->instances[s->next_blur_clip++],sizeof visible);
    return visible;
}

rmgui_native_result_t rmgui__native_root_plan(rmgui_native_t *g)
{
    if (state(g)->ordered_command==SIZE_MAX && !g->frame.gpu_only_capture_count)
        return RMGUI_NATIVE_OK;
    rmgui_native_result_t result=root_blur_plan(g);
    if (result!=RMGUI_NATIVE_OK) return result;
    size_t ordered=state(g)->ordered_command;
    if (ordered==SIZE_MAX) return RMGUI_NATIVE_OK;
    g->status.opcode=g->stream->commands[ordered].op;
    g->status.command_index=ordered;
    if (!g->frame.initial_view.id && !g->frame.transparent_initial) return RMGUI_NATIVE_REFUSED;
    rmgui_rect_t region=state(g)->root_region;
    g->pending_stats.dependency_pixels+=(size_t)region.w*(size_t)region.h;
    rmgui__native_context_t c={.native=g,.store=g->store,.writer=&g->writer,
        .stream=g->stream,.width=g->frame.width,.height=g->frame.height};
    result=rmgui__native_effect_target(&c,c.width,c.height,&state(g)->root);
    if (result==RMGUI_NATIVE_OK)
        state(g)->surface_class[g->store->texture_slots[state(g)->root]]=3;
    if (result!=RMGUI_NATIVE_OK || !g->frame.initial_view.id) return result;
    rmgui_fb_t source={c.width,c.height,NULL};
    rmgui_native_external_t external={.binding={.source=&source,.image=g->frame.initial,
        .view=g->frame.initial_view,.width=c.width,.height=c.height,.v_up=g->frame.initial_v_up},
        .representation=RMGUI_NATIVE_PREMULTIPLIED_RGBA};
    rmgui__gpu_slot_id initial;
    result=rmgui__gpu_store_external(g->store,&external,&initial);
    if (result!=RMGUI_NATIVE_OK) return result;
    return rmgui__native_blur_copy_scissored(&c,initial,(rmgui_rect_t){0,0,c.width,c.height},
        state(g)->root,c.width,c.height,1,region);
}

void rmgui__native_effects_resource_stats(rmgui_native_t *g)
{
    native_effect_state *s=state(g);
    g->pending_stats.gpu_bytes[3]=g->pending_stats.gpu_bytes[4]=g->pending_stats.gpu_bytes[5]=0;
    for (size_t i=g->store->surface_first;i<g->store->slot_count;++i) {
        const rmgui__gpu_pool_slot_t *slot=&g->store->slots[i];
        unsigned role=s->surface_class[i] ? s->surface_class[i] :
            slot->retained && slot->retained_key.word[0]==2 ? 4 : 5;
        const rmgui__gpu_texture_t *t=&slot->texture;
        g->pending_stats.gpu_bytes[role]+=(size_t)t->allocated_width*(size_t)t->allocated_height*4;
    }
}

static rmgui_native_result_t layer(rmgui__native_context_t *c)
{
    rmgui_target_array_args_t a;
    rmgui_target_layer_shadow_args_t args={0};
    memcpy(&a,c->command->data,sizeof a);
    size_t bytes=c->command->op==RMGUI_CMD_LAYER_SHADOW ? sizeof args : sizeof(rmgui_target_layer_args_t);
    if (a.offset>c->stream->payload_bytes || bytes>c->stream->payload_bytes-a.offset)
        return RMGUI_NATIVE_INVALID;
    memcpy(&args,c->stream->payload+a.offset,bytes);
    if (c->command->op==RMGUI_CMD_LAYER_SHADOW && args.shadow.color.a &&
        (args.shadow.radii.top_left!=args.shadow.radii.top_right ||
         args.shadow.radii.top_left!=args.shadow.radii.bottom_right ||
         args.shadow.radii.top_left!=args.shadow.radii.bottom_left))
        return RMGUI_NATIVE_REFUSED;
    if (!args.transform.opacity) return RMGUI_NATIVE_OK;
    rmgui__gpu_slot_id source=c->writer->counting ? RMGUI_GPU_SLOT_WHITE :
        c->resource_map[c->command->resource];
    rmgui_native_result_t result=RMGUI_NATIVE_OK;
    if (c->command->op==RMGUI_CMD_LAYER_SHADOW && args.shadow.color.a) {
        rmgui_rect_t silhouette={0,0,c->command->rect.w,c->command->rect.h},bounds;
        rmgui__gpu_slot_id shadow;
        result=rmgui__native_blur_layer_shadow(c,silhouette,args.shadow.radii.top_left,
            args.shadow.blur_px,args.shadow.mode==RMGUI_DRAW_MODE_ADD,&shadow,&bounds);
        if (result!=RMGUI_NATIVE_OK) return result;
        result=rmgui__native_surface_shadow(c,shadow,bounds,c->command->rect,c->command->clip,
            &args.transform,&args.shadow);
    }
    if (result!=RMGUI_NATIVE_OK || (c->command->flags&1)) return result;
    return rmgui__native_surface_affine(c,source,c->command->rect.w,c->command->rect.h,
        c->command->rect,c->command->clip,&args.transform);
}
rmgui_native_result_t rmgui__native_layer_preflight(rmgui__native_context_t *c)
{ return layer(c); }
rmgui_native_result_t rmgui__native_layer_encode(rmgui__native_context_t *c)
{ return layer(c); }
