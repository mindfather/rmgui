#include "draw_target.h"
#include "target_composite.h"
#include "target_layer.h"
#include "target_effects.h"
#include "target_clip.h"
#include "target_shade.h"
#include "target_native_geometry.h"
#include "target_native_effects_internal.h"
#include "target_contours.h"
#include "target_hsv.h"
#include "fb_internal.h"

#include <string.h>

/* Blends captured coverage through font_draw.c's CPU glyph kernel. */
void rmgui__target_replay_glyph(rmgui_fb_t *, rmgui_rect_t, int, int,
    const unsigned char *, int, int, rmgui_color_t);
int rmgui__layer_shadow(rmgui_layer_t *,rmgui_fb_t *,rmgui_rect_t,rmgui_rect_t,
    const rmgui_layer_transform_t *,const rmgui_layer_shadow_t *);
int rmgui__layer_composite_valid(const rmgui_layer_t *,const rmgui_fb_t *,const rmgui_fb_t *,
    rmgui_rect_t,const rmgui_layer_transform_t *,const rmgui_layer_shadow_t *);
int rmgui__target_effect_valid(const rmgui_draw_stream_t *,const rmgui_draw_command_t *);
int rmgui__target_effect_replay(const rmgui_draw_stream_t *,const rmgui_draw_command_t *,rmgui_fb_t *);

static int span(const rmgui_draw_stream_t *s,size_t offset,size_t bytes)
{
    return offset <= s->payload_bytes && bytes <= s->payload_bytes-offset;
}

static int source_kind(const rmgui_draw_stream_t *s,uint32_t id)
{
    return id < s->resource_count &&
        (s->resources[id].kind == RMGUI_RESOURCE_PINNED_RGBA ||
         s->resources[id].kind == RMGUI_RESOURCE_SNAPSHOT_RGBA ||
         s->resources[id].kind == RMGUI_RESOURCE_CAPTURE_RGBA);
}

static int substream_command(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c)
{
    return c->op == RMGUI_CMD_LAYER || c->op == RMGUI_CMD_LAYER_SHADOW ||
        ((c->op == RMGUI_CMD_COMPOSITE || c->op == RMGUI_CMD_IMAGE_BLUR) &&
         c->resource < s->resource_count &&
         s->resources[c->resource].kind == RMGUI_RESOURCE_SUBSTREAM);
}

static const rmgui_fb_t *source(const rmgui_draw_stream_t *,uint32_t,rmgui_fb_t *);

static int array_span(const rmgui_draw_stream_t *s,size_t offset,size_t count,
    size_t element_size,size_t alignment)
{
    return count<=SIZE_MAX/element_size && span(s,offset,count*element_size) &&
        ((uintptr_t)(s->payload+offset)&(alignment-1))==0;
}

static int layer_valid(const rmgui_draw_stream_t *s,const rmgui_draw_command_t *c)
{
    if (c->resource >= s->resource_count ||
        s->resources[c->resource].kind != RMGUI_RESOURCE_SUBSTREAM)
        return 0;
    const rmgui_draw_resource_t *r=&s->resources[c->resource];
    rmgui_target_array_args_t a;
    memcpy(&a,c->data,sizeof a);
    size_t bytes = c->op == RMGUI_CMD_LAYER_SHADOW ?
        sizeof(rmgui_target_layer_shadow_args_t) : sizeof(rmgui_target_layer_args_t);
    if (!array_span(s,a.offset,1,bytes,_Alignof(rmgui_target_layer_args_t)) ||
        r->borrowed == NULL || r->width < c->rect.w || r->height < c->rect.h)
        return 0;
    if (c->flags==1 &&
        ((const rmgui_draw_stream_t *)r->borrowed)->command_count!=0)
        return 0;
    rmgui_target_layer_shadow_args_t p = {0};
    memcpy(&p,s->payload+a.offset,bytes);
    unsigned char pixel=0,mask_pixel=0;
    rmgui_fb_t src={r->width,r->height,&pixel},dst={0};
    rmgui_layer_t layer={0};
    layer.mask=(rmgui_fb_t){64,64,&mask_pixel};
    layer.max_blur_px=c->op==RMGUI_CMD_LAYER_SHADOW ? p.shadow.blur_px : 0;
    p.transform.opacity=0;
    return rmgui__layer_composite_valid(&layer,&dst,&src,c->rect,&p.transform,
        c->op==RMGUI_CMD_LAYER_SHADOW ? &p.shadow : NULL);
}

/* A non-empty, aligned placement array in payload naming inked GLYPH
 * resources, each placed inside the command rect. */
static int glyph_run_valid(const rmgui_draw_stream_t *s,const rmgui_draw_command_t *c,
    const rmgui_target_array_args_t *a)
{
    if (a->count<=0 || !array_span(s,a->offset,(size_t)a->count,sizeof(rmgui_target_glyph_t),
            _Alignof(rmgui_target_glyph_t))) return 0;
    const rmgui_target_glyph_t *run=(const void *)(s->payload+a->offset);
    int64_t right=(int64_t)c->rect.x+c->rect.w,bottom=(int64_t)c->rect.y+c->rect.h;
    for (int i=0;i<a->count;++i) {
        if (run[i].resource>=s->resource_count) return 0;
        const rmgui_draw_resource_t *r=&s->resources[run[i].resource];
        if (r->kind!=RMGUI_RESOURCE_GLYPH || r->width<=0 || r->height<=0 ||
            run[i].x<c->rect.x || run[i].y<c->rect.y ||
            run[i].x+(int64_t)r->width>right || run[i].y+(int64_t)r->height>bottom) return 0;
    }
    return 1;
}

static int command_valid(const rmgui_draw_stream_t *s,const rmgui_draw_command_t *c)
{
    rmgui_target_array_args_t array;
    rmgui_target_blit_args_t blit;
    memcpy(&array,c->data,sizeof array);
    memcpy(&blit,c->data,sizeof blit);
    if (c->op==RMGUI_CMD_RECT && c->flags==RMGUI__RECT_HSV) {
        rmgui_target_basic_args_t args;
        memcpy(&args,c->data,sizeof args);
        return c->rect.w>1 && c->rect.w==c->rect.h &&
            (unsigned)args.values[0]<3600;
    }
    if (c->op<RMGUI_CMD_GRADIENT_LINEAR && c->op!=RMGUI_CMD_AA_DISC &&
        c->op!=RMGUI_CMD_AA_RING && c->op!=RMGUI_CMD_AA_LINE &&
        c->op!=RMGUI_CMD_AA_POLYGON && c->op!=RMGUI_CMD_ROUNDED && c->flags!=0)
        return 0;
    switch ((rmgui_target_op_t)c->op) {
    case RMGUI_CMD_REPLACE: case RMGUI_CMD_RECT: case RMGUI_CMD_PIXEL:
    case RMGUI_CMD_HLINE: case RMGUI_CMD_VLINE: case RMGUI_CMD_OUTLINE:
    case RMGUI_CMD_LINE:
        return 1;
    case RMGUI_CMD_ROUNDED:
        return c->flags == RMGUI_ANTIALIAS_ON || c->flags == RMGUI_ANTIALIAS_OFF;
    case RMGUI_CMD_AA_DISC: case RMGUI_CMD_AA_RING: case RMGUI_CMD_AA_ELLIPSE:
        return c->flags <= 1;
    case RMGUI_CMD_AA_LINE:
        return c->flags <= 3;
    case RMGUI_CMD_VGRAD:
        return array.count > 0 && array_span(s,array.offset,(size_t)array.count,
            sizeof(rmgui_draw_vgrad_stop_t),_Alignof(rmgui_draw_vgrad_stop_t));
    case RMGUI_CMD_AA_POLYGON:
        return array.count >= 3 && c->flags <= 1 && array_span(s,array.offset,
            (size_t)array.count,sizeof(rmgui_draw_point_t),_Alignof(rmgui_draw_point_t));
    case RMGUI_CMD_PATH_FILL: case RMGUI_CMD_PATH_STROKE:
        return rmgui__target_contours_valid(s,c);
    case RMGUI_CMD_BLIT: case RMGUI_CMD_BLIT_SCALED: case RMGUI_CMD_BLIT_STRETCH:
    case RMGUI_CMD_BLIT_FILTERED:
        return source_kind(s,c->resource);
    case RMGUI_CMD_BLIT_MASKED:
        return source_kind(s,c->resource) && array_span(s,blit.extra,1,
            sizeof(rmgui_target_mask_args_t),_Alignof(rmgui_target_mask_args_t));
    case RMGUI_CMD_BLIT_SHAPED:
        return source_kind(s,c->resource) && blit.extra < s->resource_count &&
            s->resources[blit.extra].kind==RMGUI_RESOURCE_PINNED_MASK;
    case RMGUI_CMD_NINE: case RMGUI_CMD_NINE_FILTERED: {
        if (c->flags!=0 || !source_kind(s,c->resource) || !array_span(s,blit.extra,1,
            sizeof(rmgui_target_nine_args_t),_Alignof(rmgui_target_nine_args_t))) return 0;
        rmgui_target_nine_args_t p;
        memcpy(&p,s->payload+blit.extra,sizeof p);
        rmgui_fb_t empty={0},view;
        return (c->op==RMGUI_CMD_NINE_FILTERED ? rmgui_draw_nine_patch_filtered :
            rmgui_draw_nine_patch)(&empty,c->clip,c->rect,
            source(s,c->resource,&view),blit.src,&p.patch,p.scale,blit.tint)==0;
    }
    case RMGUI_CMD_TILE: case RMGUI_CMD_TILE_FILTERED: {
        if (c->flags!=0 || !source_kind(s,c->resource) || !array_span(s,blit.extra,1,
            sizeof(rmgui_target_tile_args_t),_Alignof(rmgui_target_tile_args_t))) return 0;
        rmgui_target_tile_args_t p;
        memcpy(&p,s->payload+blit.extra,sizeof p);
        rmgui_fb_t empty={0},view;
        return (c->op==RMGUI_CMD_TILE_FILTERED ? rmgui_draw_tile_filtered :
            rmgui_draw_tile)(&empty,c->clip,c->rect,source(s,c->resource,&view),
            blit.src,p.origin_x,p.origin_y,p.scale,blit.tint)==0;
    }
    case RMGUI_CMD_GLYPH:
        return c->resource < s->resource_count && s->resources[c->resource].kind==RMGUI_RESOURCE_GLYPH;
    case RMGUI_CMD_GLYPH_RUN:
        return c->flags==0 && glyph_run_valid(s,c,&array);
    case RMGUI_CMD_LAYER: case RMGUI_CMD_LAYER_SHADOW:
        return c->flags<=(c->op==RMGUI_CMD_LAYER_SHADOW ? 1 : 0) && layer_valid(s,c);
    case RMGUI_CMD_COMPOSITE: {
        int stream_source = c->resource < s->resource_count &&
            s->resources[c->resource].kind == RMGUI_RESOURCE_SUBSTREAM;
        if ((!source_kind(s,c->resource) && !stream_source) ||
            !array_span(s,blit.extra,1,sizeof(rmgui_target_composite_args_t),
                _Alignof(rmgui_target_composite_args_t))) return 0;
        rmgui_target_composite_args_t p;
        memcpy(&p,s->payload+blit.extra,sizeof p);
        return p.shape_resource==UINT32_MAX ||
            (p.shape_resource<s->resource_count &&
             s->resources[p.shape_resource].kind==RMGUI_RESOURCE_PINNED_MASK);
    }
    case RMGUI_CMD_IMAGE_BLUR: case RMGUI_CMD_BACKDROP_BLUR:
        return rmgui__target_blur_valid(s,c);
    case RMGUI_CMD_FRAME_SHADOW:
        return c->flags==0 && array_span(s,array.offset,1,
            sizeof(rmgui_target_shadow_args_t),_Alignof(rmgui_target_shadow_args_t));
    case RMGUI_CMD_CAPTURE:
        return c->flags==0 && c->resource<s->resource_count &&
            s->resources[c->resource].kind==RMGUI_RESOURCE_CAPTURE_RGBA &&
            c->rect.w==s->resources[c->resource].width &&
            c->rect.h==s->resources[c->resource].height;
    case RMGUI_CMD_NINE_SHADE: case RMGUI_CMD_TILE_SHADE:
        return rmgui__target_shade_valid(s,c);
    default:
        return rmgui__target_effect_valid(s,c);
    }
    return 0;
}

int rmgui__target_replay_valid(const rmgui_draw_stream_t *s)
{
    for (size_t i=0;i<s->command_count;++i) {
        const rmgui_draw_command_t *c=&s->commands[i];
        if (!command_valid(s,c)) return 0;
        if (c->op==RMGUI_CMD_CAPTURE &&
            s->resources[c->resource].offset!=i) return 0;
        if (c->resource<s->resource_count &&
            s->resources[c->resource].kind==RMGUI_RESOURCE_CAPTURE_RGBA &&
            c->op!=RMGUI_CMD_CAPTURE && s->resources[c->resource].offset!=SIZE_MAX &&
            s->resources[c->resource].offset>=i)
            return 0;
    }
    for (size_t i=0;i<s->resource_count;++i)
        if (s->resources[i].kind==RMGUI_RESOURCE_SUBSTREAM &&
            !rmgui__target_replay_valid(s->resources[i].borrowed)) return 0;
    return 1;
}

size_t rmgui__target_replay_scratch(const rmgui_draw_stream_t *s)
{
    size_t need=0;
    for (size_t i=0;i<s->command_count;++i) {
        const rmgui_draw_command_t *c=&s->commands[i];
        size_t work=(c->op == RMGUI_CMD_IMAGE_BLUR || c->op == RMGUI_CMD_BACKDROP_BLUR) ?
            rmgui__target_blur_scratch(s,c) : 0;
        if (c->op == RMGUI_CMD_PATH_FILL || c->op == RMGUI_CMD_PATH_STROKE)
            work=rmgui__target_contours_scratch(c);
        if (work == SIZE_MAX) return SIZE_MAX;
        if (work > need) need=work;
        if (!substream_command(s,c)) continue;
        const rmgui_draw_resource_t *r=&s->resources[c->resource];
        if (r->width<0 || r->height<0 ||
            (r->width!=0 && (size_t)r->height>SIZE_MAX/(size_t)r->width/4))
            return SIZE_MAX;
        size_t bytes=c->op==RMGUI_CMD_LAYER_SHADOW && c->flags==1 ?
            0 : (size_t)r->width*(size_t)r->height*4;
        if (c->op==RMGUI_CMD_LAYER_SHADOW) {
            if (bytes>SIZE_MAX-64*64*4) return SIZE_MAX;
            bytes+=64*64*4;
        }
        size_t nested=rmgui__target_replay_scratch(r->borrowed);
        if (work > nested) nested=work;
        if (nested==SIZE_MAX || nested>SIZE_MAX-bytes) return SIZE_MAX;
        if (bytes+nested>need) need=bytes+nested;
    }
    return need;
}

static const rmgui_fb_t *source(const rmgui_draw_stream_t *s,uint32_t id,rmgui_fb_t *view)
{
    const rmgui_draw_resource_t *r=&s->resources[id];
    if (r->kind==RMGUI_RESOURCE_PINNED_RGBA || r->kind==RMGUI_RESOURCE_CAPTURE_RGBA)
        return r->borrowed;
    *view=(rmgui_fb_t){r->width,r->height,s->payload+r->offset};
    return view;
}

static int overlaps(const void *a,size_t an,const void *b,size_t bn)
{
    if (a==NULL || b==NULL || an==0 || bn==0) return 0;
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return x<=y ? y-x<an : x-y<bn;
}

static int aliases_stream(const rmgui_draw_stream_t *s,const void *p,size_t bytes,
    const rmgui_draw_resource_t *ignore)
{
    if (overlaps(p,bytes,s,sizeof *s) ||
        overlaps(p,bytes,s->commands,s->command_capacity*sizeof *s->commands) ||
        overlaps(p,bytes,s->payload,s->payload_capacity) ||
        overlaps(p,bytes,s->resources,s->resource_capacity*sizeof *s->resources))
        return 1;
    for (size_t i=0;i<s->resource_count;++i) {
        const rmgui_draw_resource_t *r=&s->resources[i];
        if (r->kind==RMGUI_RESOURCE_SUBSTREAM) {
            if (aliases_stream(r->borrowed,p,bytes,ignore)) return 1;
        } else if (r->kind==RMGUI_RESOURCE_PINNED_RGBA ||
                   r->kind==RMGUI_RESOURCE_CAPTURE_RGBA) {
            const rmgui_fb_t *fb=r->borrowed;
            int imported=ignore!=NULL && r->kind==RMGUI_RESOURCE_CAPTURE_RGBA &&
                r->offset==SIZE_MAX && r->borrowed==ignore->borrowed;
            if (overlaps(p,bytes,fb,sizeof *fb) ||
                (r!=ignore && !imported && overlaps(p,bytes,fb->pixels,r->bytes))) return 1;
        } else if (r->kind==RMGUI_RESOURCE_PINNED_MASK) {
            const rmgui_mask_t *mask=r->borrowed;
            if (overlaps(p,bytes,mask,sizeof *mask) ||
                overlaps(p,bytes,mask->coverage,r->bytes)) return 1;
        }
    }
    return 0;
}

static int captures_safe(const rmgui_draw_stream_t *root,
    const rmgui_draw_stream_t *s,const rmgui_fb_t *destination)
{
    for (size_t i=0;i<s->resource_count;++i) {
        const rmgui_draw_resource_t *r=&s->resources[i];
        if (r->kind==RMGUI_RESOURCE_CAPTURE_RGBA && r->offset!=SIZE_MAX) {
            const rmgui_fb_t *fb=r->borrowed;
            if (aliases_stream(root,fb->pixels,r->bytes,r) ||
                overlaps(fb->pixels,r->bytes,destination,sizeof *destination))
                return 0;
        } else if (r->kind==RMGUI_RESOURCE_SUBSTREAM &&
            !captures_safe(root,r->borrowed,destination)) return 0;
    }
    return 1;
}

/* Prevalidated streams need disjoint destination/layer scratch and must not
 * trigger an image-fill alias refusal after a prefix has already replayed. */
static int replay_ready(const rmgui_draw_stream_t *s,const rmgui_fb_t *dst,
    void *scratch,size_t available)
{
    if (dst==NULL || dst->width<0 || dst->height<0 ||
        (dst->width!=0 && (size_t)dst->height>SIZE_MAX/(size_t)dst->width/4))
        return 0;
    if (dst->width!=s->width || dst->height!=s->height)
        return 0;
    size_t destination_bytes=(size_t)dst->width*(size_t)dst->height*4;
    if ((destination_bytes!=0 && dst->pixels==NULL) ||
        overlaps(dst->pixels,destination_bytes,scratch,available) ||
        overlaps(dst->pixels,destination_bytes,dst,sizeof *dst) ||
        overlaps(scratch,available,dst,sizeof *dst) ||
        aliases_stream(s,dst->pixels,destination_bytes,NULL) ||
        aliases_stream(s,scratch,available,NULL))
        return 0;
    for (size_t i=0;i<s->command_count;++i) {
        const rmgui_draw_command_t *c=&s->commands[i];
        if (c->op==RMGUI_CMD_NINE || c->op==RMGUI_CMD_TILE ||
            c->op==RMGUI_CMD_NINE_SHADE || c->op==RMGUI_CMD_TILE_SHADE ||
            c->op==RMGUI_CMD_NINE_FILTERED || c->op==RMGUI_CMD_TILE_FILTERED) {
            rmgui_fb_t view;
            const rmgui_fb_t *src=source(s,c->resource,&view);
            if (dst==src || (dst->pixels!=NULL && dst->pixels==src->pixels))
                return 0;
        } else if (substream_command(s,c)) {
            const rmgui_draw_resource_t *r=&s->resources[c->resource];
            size_t bytes=c->op==RMGUI_CMD_LAYER_SHADOW && c->flags==1 ?
                0 : (size_t)r->width*(size_t)r->height*4;
            if (c->op==RMGUI_CMD_LAYER_SHADOW) bytes+=64*64*4;
            if (bytes>available || (bytes!=0 && scratch==NULL)) return 0;
            if (c->op==RMGUI_CMD_LAYER_SHADOW && c->flags==1) continue;
            rmgui_fb_t child={r->width,r->height,scratch};
            void *nested=scratch==NULL ? NULL : (unsigned char *)scratch+bytes;
            if (!replay_ready(r->borrowed,&child,nested,available-bytes)) return 0;
        }
    }
    return 1;
}

int rmgui__target_replay_ready(const rmgui_draw_stream_t *s,const rmgui_fb_t *dst,
    void *scratch,size_t available)
{
    return captures_safe(s,s,dst) && replay_ready(s,dst,scratch,available);
}

int rmgui__target_replay_stream(const rmgui_draw_stream_t *s,rmgui_fb_t *dst,
    void *scratch,size_t capacity);

static int replay(const rmgui_draw_stream_t *s,const rmgui_draw_command_t *c,
    rmgui_fb_t *dst,void *scratch,size_t capacity)
{
    if (((c->op==RMGUI_CMD_RECT && c->flags==RMGUI__RECT_HSV) ||
         c->clip.x!=0 || c->clip.y!=0 || c->clip.w!=dst->width ||
         c->clip.h!=dst->height) && rmgui__target_clip_replay(s,c,dst))
        return 0;
    rmgui_target_basic_args_t a;
    rmgui_target_array_args_t array;
    rmgui_target_aa_args_t aa;
    rmgui_target_blit_args_t b;
    memcpy(&a,c->data,sizeof a);
    memcpy(&array,c->data,sizeof array);
    memcpy(&aa,c->data,sizeof aa);
    memcpy(&b,c->data,sizeof b);
    rmgui_rect_t r=c->rect;
    rmgui_draw_mode_t mode=(rmgui_draw_mode_t)(c->flags&1);
    rmgui_fb_t view;
    const rmgui_fb_t *src=NULL;
    if ((c->op>=RMGUI_CMD_BLIT && c->op<=RMGUI_CMD_TILE) ||
        c->op==RMGUI_CMD_NINE_FILTERED || c->op==RMGUI_CMD_TILE_FILTERED ||
        (c->op==RMGUI_CMD_COMPOSITE && !substream_command(s,c)))
        src=source(s,c->resource,&view);
    switch ((rmgui_target_op_t)c->op) {
    case RMGUI_CMD_IMAGE_BLUR: case RMGUI_CMD_BACKDROP_BLUR:
        return rmgui__target_blur_replay(s,c,dst,scratch,capacity);
    case RMGUI_CMD_PATH_FILL: case RMGUI_CMD_PATH_STROKE:
        return rmgui__target_contours_replay(s,c,dst,scratch,capacity);
    case RMGUI_CMD_REPLACE: rmgui_fb_fill_rect(dst,r,a.color); break;
    case RMGUI_CMD_RECT: rmgui_draw_fill_rect(dst,r,a.color); break;
    case RMGUI_CMD_PIXEL: rmgui_draw_pixel(dst,r.x,r.y,a.color); break;
    case RMGUI_CMD_HLINE: rmgui_draw_hline(dst,r.x,r.y,r.w,a.color); break;
    case RMGUI_CMD_VLINE: rmgui_draw_vline(dst,r.x,r.y,r.w,a.color); break;
    case RMGUI_CMD_OUTLINE: rmgui_draw_rect(dst,r,a.color); break;
    case RMGUI_CMD_ROUNDED:
        rmgui__target_rounded_clip(dst,(rmgui_rect_t){0,0,dst->width,dst->height},
            r,a.values[0],a.color,c->flags);
        break;
    case RMGUI_CMD_LINE: rmgui_draw_line(dst,r.x,r.y,r.w,r.h,a.color); break;
    case RMGUI_CMD_VGRAD:
        rmgui_draw_vgrad(dst,r,(const rmgui_draw_vgrad_stop_t *)(const void *)(s->payload+array.offset),array.count); break;
    case RMGUI_CMD_COMPOSITE: {
        if (substream_command(s,c)) {
            const rmgui_draw_resource_t *child=&s->resources[c->resource];
            size_t bytes=(size_t)child->width*(size_t)child->height*4;
            if (bytes>capacity || (bytes!=0 && scratch==NULL)) return -1;
            view=(rmgui_fb_t){child->width,child->height,scratch};
            if (bytes!=0) memset(scratch,0,bytes);
            void *nested=scratch==NULL ? NULL : (unsigned char *)scratch+bytes;
            if (rmgui__target_replay_stream(child->borrowed,&view,
                    nested,capacity-bytes)!=0) return -1;
            src=&view;
        }
        rmgui_target_composite_args_t p;
        memcpy(&p,s->payload+b.extra,sizeof p);
        const rmgui_mask_t *shape=p.shape_resource==UINT32_MAX ? NULL :
            s->resources[p.shape_resource].borrowed;
        rmgui__fb_composite(dst,src,b.src,r,c->clip,p.mask,p.radius,shape,
                            p.shape_rect,p.nearest,b.tint);
        break;
    }
    case RMGUI_CMD_AA_DISC: rmgui_draw_aa_disc(dst,c->clip,aa.from,aa.width,aa.color,mode); break;
    case RMGUI_CMD_AA_RING: rmgui_draw_aa_ring(dst,c->clip,aa.from,aa.width,aa.to.x_q16,aa.color,mode); break;
    case RMGUI_CMD_AA_ELLIPSE:
        rmgui_draw_aa_ellipse(dst,c->clip,aa.from,aa.to.x_q16,aa.to.y_q16,aa.color,mode); break;
    case RMGUI_CMD_AA_LINE:
        rmgui_draw_aa_line(dst,c->clip,aa.from,aa.to,aa.width,(rmgui_draw_cap_t)((c->flags>>1)&1),aa.color,mode); break;
    case RMGUI_CMD_AA_POLYGON:
        rmgui_draw_aa_polygon(dst,c->clip,(const rmgui_draw_point_t *)(const void *)(s->payload+array.offset),array.count,array.color,mode); break;
    case RMGUI_CMD_BLIT: rmgui_fb_blit(dst,src,r.x,r.y); break;
    case RMGUI_CMD_BLIT_SCALED: rmgui_fb_blit_scaled(dst,src,r.x,r.y,(int)b.extra); break;
    case RMGUI_CMD_BLIT_STRETCH: rmgui_fb_blit_stretch(dst,src,r); break;
    case RMGUI_CMD_BLIT_FILTERED: rmgui_fb_blit_filtered(dst,src,b.src,r,c->clip); break;
    case RMGUI_CMD_BLIT_MASKED: {
        rmgui_target_mask_args_t p;
        memcpy(&p,s->payload+b.extra,sizeof p);
        rmgui_fb_blit_masked(dst,src,b.src,r,c->clip,p.mask,p.radius,b.tint); break;
    }
    case RMGUI_CMD_BLIT_SHAPED:
        rmgui_fb_blit_shaped(dst,src,b.src,r,c->clip,s->resources[b.extra].borrowed,b.tint); break;
    case RMGUI_CMD_NINE: case RMGUI_CMD_NINE_FILTERED: {
        rmgui_target_nine_args_t p;
        memcpy(&p,s->payload+b.extra,sizeof p);
        if ((c->op==RMGUI_CMD_NINE_FILTERED ? rmgui_draw_nine_patch_filtered :
            rmgui_draw_nine_patch)(dst,c->clip,r,src,b.src,&p.patch,p.scale,b.tint)!=0) return -1;
        break;
    }
    case RMGUI_CMD_TILE: case RMGUI_CMD_TILE_FILTERED: {
        rmgui_target_tile_args_t p;
        memcpy(&p,s->payload+b.extra,sizeof p);
        if ((c->op==RMGUI_CMD_TILE_FILTERED ? rmgui_draw_tile_filtered :
            rmgui_draw_tile)(dst,c->clip,r,src,b.src,p.origin_x,p.origin_y,p.scale,b.tint)!=0) return -1;
        break;
    }
    case RMGUI_CMD_GLYPH: {
        const rmgui_draw_resource_t *g=&s->resources[c->resource];
        rmgui__target_replay_glyph(dst,c->clip,r.x,r.y,s->payload+g->offset,g->width,g->height,a.color); break;
    }
    case RMGUI_CMD_GLYPH_RUN: {
        const rmgui_target_glyph_t *run=(const void *)(s->payload+array.offset);
        for (int i=0;i<array.count;++i) {
            const rmgui_draw_resource_t *g=&s->resources[run[i].resource];
            rmgui__target_replay_glyph(dst,c->clip,run[i].x,run[i].y,s->payload+g->offset,
                g->width,g->height,array.color);
        }
        break;
    }
    case RMGUI_CMD_LAYER: case RMGUI_CMD_LAYER_SHADOW: {
        const rmgui_draw_resource_t *g=&s->resources[c->resource];
        if (c->flags==1) {
            if (capacity<64*64*4 || scratch==NULL) return -1;
            rmgui_target_layer_shadow_args_t p;
            memcpy(&p,s->payload+array.offset,sizeof p);
            rmgui_layer_t layer={0};
            layer.mask=(rmgui_fb_t){64,64,scratch};
            layer.max_blur_px=p.shadow.blur_px;
            return rmgui__layer_shadow(&layer,dst,r,c->clip,&p.transform,&p.shadow);
        }
        size_t bytes=(size_t)g->width*(size_t)g->height*4;
        size_t mask_bytes=c->op==RMGUI_CMD_LAYER_SHADOW ? 64*64*4 : 0;
        if (bytes>capacity || mask_bytes>capacity-bytes || scratch==NULL) return -1;
        rmgui_fb_t surface={g->width,g->height,scratch};
        memset(scratch,0,bytes);
        if (rmgui__target_replay_stream(g->borrowed,&surface,
            (unsigned char *)scratch+bytes+mask_bytes,capacity-bytes-mask_bytes)!=0)
            return -1;
        rmgui_target_layer_shadow_args_t p={0};
        memcpy(&p,s->payload+array.offset,c->op==RMGUI_CMD_LAYER_SHADOW ?
            sizeof p : sizeof(rmgui_target_layer_args_t));
        rmgui_layer_t layer={0};
        if (mask_bytes!=0)
            layer.mask=(rmgui_fb_t){64,64,(unsigned char *)scratch+bytes};
        layer.max_blur_px=c->op==RMGUI_CMD_LAYER_SHADOW ? p.shadow.blur_px : 0;
        if (rmgui_layer_composite(&layer,dst,&surface,r,c->clip,&p.transform,
            c->op==RMGUI_CMD_LAYER_SHADOW ? &p.shadow : NULL)!=0) return -1;
        break;
    }
    case RMGUI_CMD_FRAME_SHADOW: {
        rmgui_target_shadow_args_t p;
        memcpy(&p,s->payload+array.offset,sizeof p);
        rmgui_target_t target=rmgui_target_cpu(dst);
        rmgui_draw_frame_shadow_to(&target,r,c->clip,p.radius,p.blur,p.color);
        break;
    }
    case RMGUI_CMD_CAPTURE: {
        rmgui_target_t target=rmgui_target_cpu(dst);
        rmgui_capture_to(&target,r,(rmgui_fb_t *)(void *)s->resources[c->resource].borrowed);
        break;
    }
    case RMGUI_CMD_NINE_SHADE: case RMGUI_CMD_TILE_SHADE:
        return rmgui__target_shade_replay(s,c,dst);
    default:
        return rmgui__target_effect_replay(s,c,dst);
    }
    return 0;
}

int rmgui__target_replay_stream(const rmgui_draw_stream_t *s,rmgui_fb_t *dst,
    void *scratch,size_t capacity)
{
    for (size_t i=0;i<s->command_count;++i)
        if (replay(s,&s->commands[i],dst,scratch,capacity)!=0) return -1;
    return 0;
}
