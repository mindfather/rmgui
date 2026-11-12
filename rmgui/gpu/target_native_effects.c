#include "target_native_effects_internal.h"
#include "target_substream_internal.h"

#include <math.h>
#include <string.h>

int rmgui__target_replay_stream(const rmgui_draw_stream_t *,rmgui_fb_t *,void *,size_t);
size_t rmgui__target_replay_scratch(const rmgui_draw_stream_t *);

static int refuse(rmgui_target_t *t)
{
    rmgui_target_refuse(t,"blur arguments");
    return -1;
}

static int ranges_overlap(const void *a, size_t an, const void *b, size_t bn)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return an != 0 && bn != 0 && (x<=y ? y-x<an : x-y<bn);
}

static int record_blur(rmgui_target_t *t, const rmgui_composite_source_t *src,
    const rmgui_blur_desc_t *d)
{
    uint32_t shape=UINT32_MAX,source=UINT32_MAX;
    rmgui_draw_resource_t child={0};
    if (d->shape != NULL) {
        shape=rmgui_target_mask(t,d->shape);
        if (shape == UINT32_MAX) return -1;
    }
    if (src != NULL) {
        source=src->kind == RMGUI_COMPOSITE_IMAGE ?
            rmgui_target_source(t,src->value.image,0) :
            rmgui__target_substream(t,src->value.stream,&child);
        if (source == UINT32_MAX) return -1;
    }
    rmgui_target_blur_args_t args={d->mask,d->shape_rect,d->radius,shape,
        d->sigma,(uint32_t)ceil(3.0*(double)d->sigma)};
    size_t offset=rmgui_target_payload(t,&args,sizeof args,_Alignof(rmgui_target_blur_args_t));
    if (offset == SIZE_MAX) return -1;
    rmgui_draw_command_t *c=rmgui_target_command(t,
        src == NULL ? RMGUI_CMD_BACKDROP_BLUR : RMGUI_CMD_IMAGE_BLUR);
    if (c == NULL) return -1;
    if (src != NULL && src->kind == RMGUI_COMPOSITE_SUBSTREAM) {
        rmgui_draw_stream_t *stream=t->destination.record;
        stream->resources[stream->resource_count++]=child;
    }
    rmgui_target_blit_args_t data={d->source_rect,d->tint,(uint32_t)offset};
    c->resource=source;
    c->rect=d->rect;
    c->clip=d->clip;
    memcpy(c->data,&data,sizeof data);
    return 0;
}

int rmgui_image_blur_to(rmgui_target_t *t, const rmgui_composite_source_t *source,
    const rmgui_blur_desc_t *d, void *scratch, size_t capacity)
{
    if (t == NULL || source == NULL) return refuse(t);
    const rmgui_fb_t *image=NULL;
    int width,height;
    if (source->kind == RMGUI_COMPOSITE_IMAGE && source->value.image != NULL) {
        image=source->value.image;
        width=image->width;
        height=image->height;
    } else if (source->kind == RMGUI_COMPOSITE_SUBSTREAM && source->value.stream != NULL &&
        source->value.stream != t && source->value.stream->kind == t->kind) {
        width=source->value.stream->width;
        height=source->value.stream->height;
        if (t->kind == RMGUI_TARGET_CPU) image=source->value.stream->destination.cpu;
    } else return refuse(t);
    if (!rmgui__blur_valid(width,height,d)) return refuse(t);
    if (t->kind == RMGUI_TARGET_RECORD) return record_blur(t,source,d);
    if (t->kind != RMGUI_TARGET_CPU || image == NULL || t->destination.cpu == NULL)
        return refuse(t);
    rmgui_fb_t *dst=t->destination.cpu;
    if (image->width < 0 || image->height < 0 || dst->width < 0 || dst->height < 0 ||
        (image->width != 0 && (size_t)image->height > SIZE_MAX/(size_t)image->width/4) ||
        (dst->width != 0 && (size_t)dst->height > SIZE_MAX/(size_t)dst->width/4)) return -1;
    size_t sb=(size_t)image->width*(size_t)image->height*4;
    size_t db=(size_t)dst->width*(size_t)dst->height*4;
    if (ranges_overlap(image->pixels,sb,dst->pixels,db) ||
        ranges_overlap(scratch,capacity,t,sizeof *t) ||
        ranges_overlap(scratch,capacity,source,sizeof *source) ||
        ranges_overlap(dst->pixels,db,t,sizeof *t) ||
        ranges_overlap(dst->pixels,db,source,sizeof *source)) return -1;
    return rmgui__blur_cpu(dst,image,d,scratch,capacity);
}

int rmgui_backdrop_blur_to(rmgui_target_t *t, const rmgui_blur_desc_t *d,
    void *scratch, size_t capacity)
{
    if (t == NULL || !rmgui__blur_valid(t->width,t->height,d)) return refuse(t);
    if (t->kind == RMGUI_TARGET_RECORD) return record_blur(t,NULL,d);
    if (t->kind != RMGUI_TARGET_CPU || t->destination.cpu == NULL ||
        ranges_overlap(scratch,capacity,t,sizeof *t)) return -1;
    const rmgui_fb_t *dst=t->destination.cpu;
    if (dst->width >= 0 && dst->height >= 0 &&
        (dst->width == 0 || (size_t)dst->height <= SIZE_MAX/(size_t)dst->width/4) &&
        ranges_overlap(dst->pixels,(size_t)dst->width*(size_t)dst->height*4,t,sizeof *t)) return -1;
    return rmgui__blur_cpu(t->destination.cpu,t->destination.cpu,d,scratch,capacity);
}

static rmgui_blur_desc_t descriptor(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, rmgui_target_blur_args_t *p)
{
    rmgui_target_blit_args_t b;
    memcpy(&b,c->data,sizeof b);
    memcpy(p,s->payload+b.extra,sizeof *p);
    rmgui_blur_desc_t d={b.src,c->rect,c->clip,p->mask,p->shape_rect,p->sigma,p->radius,
        p->shape_resource == UINT32_MAX ? NULL : s->resources[p->shape_resource].borrowed,b.tint};
    return d;
}

int rmgui__target_blur_valid(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    rmgui_target_blit_args_t b;
    memcpy(&b,c->data,sizeof b);
    if (c->flags != 0 || b.extra > s->payload_bytes ||
        sizeof(rmgui_target_blur_args_t) > s->payload_bytes-b.extra ||
        ((uintptr_t)(s->payload+b.extra)%_Alignof(rmgui_target_blur_args_t)) != 0) return 0;
    rmgui_target_blur_args_t p;
    memcpy(&p,s->payload+b.extra,sizeof p);
    if (p.shape_resource != UINT32_MAX &&
        (p.shape_resource >= s->resource_count ||
         s->resources[p.shape_resource].kind != RMGUI_RESOURCE_PINNED_MASK)) return 0;
    int width=s->width,height=s->height;
    if (c->op == RMGUI_CMD_IMAGE_BLUR) {
        if (c->resource >= s->resource_count) return 0;
        const rmgui_draw_resource_t *r=&s->resources[c->resource];
        if (r->kind != RMGUI_RESOURCE_PINNED_RGBA && r->kind != RMGUI_RESOURCE_SNAPSHOT_RGBA &&
            r->kind != RMGUI_RESOURCE_CAPTURE_RGBA && r->kind != RMGUI_RESOURCE_SUBSTREAM) return 0;
        width=r->width;
        height=r->height;
    } else if (c->op != RMGUI_CMD_BACKDROP_BLUR || c->resource != UINT32_MAX) return 0;
    rmgui_blur_desc_t d=descriptor(s,c,&p);
    return rmgui__blur_valid(width,height,&d) && p.support == (uint32_t)ceil(3.0*(double)p.sigma);
}

size_t rmgui__target_blur_scratch(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    rmgui_target_blur_args_t p;
    rmgui_blur_desc_t d=descriptor(s,c,&p);
    return rmgui_blur_scratch_size(d.source_rect.w,d.source_rect.h,d.sigma);
}

int rmgui__target_blur_replay(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c,
    rmgui_fb_t *dst, void *scratch, size_t capacity)
{
    rmgui_target_blur_args_t p;
    rmgui_blur_desc_t d=descriptor(s,c,&p);
    if (c->op == RMGUI_CMD_BACKDROP_BLUR) return rmgui__blur_cpu(dst,dst,&d,scratch,capacity);
    const rmgui_draw_resource_t *r=&s->resources[c->resource];
    rmgui_fb_t view={r->width,r->height,NULL};
    const rmgui_fb_t *src=&view;
    if (r->kind == RMGUI_RESOURCE_SUBSTREAM) {
        size_t bytes=(size_t)r->width*(size_t)r->height*4;
        if (bytes > capacity || scratch == NULL) return -1;
        view.pixels=scratch;
        memset(scratch,0,bytes);
        scratch=(unsigned char *)scratch+bytes;
        capacity-=bytes;
        if (rmgui__target_replay_stream(r->borrowed,&view,scratch,capacity) != 0) return -1;
    } else if (r->kind == RMGUI_RESOURCE_PINNED_RGBA || r->kind == RMGUI_RESOURCE_CAPTURE_RGBA) {
        src=r->borrowed;
    } else {
        view.pixels=s->payload+r->offset;
    }
    return rmgui__blur_cpu(dst,src,&d,scratch,capacity);
}
