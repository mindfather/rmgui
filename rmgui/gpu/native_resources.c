#include "native_resources.h"
#include "mask.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static int outside(void)
{
    return sg_isvalid() && sg_query_pass_state() == SG_PASSSTATE_NONE;
}

static void destroy_texture(rmgui__gpu_texture_t *t)
{
    if (t->attachment.id) sg_destroy_view(t->attachment);
    if (t->view.id) sg_destroy_view(t->view);
    if (t->image.id) sg_destroy_image(t->image);
    memset(t, 0, sizeof *t);
}

static void atlas_restore(rmgui__gpu_store_t *g)
{
    if (!g->atlas_written) return;
    for (size_t i=0;i<g->upload_count;++i) {
        const rmgui__gpu_upload_t *u=&g->uploads[i];
        if (u->texture != 1) continue;
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data={g->rollback+u->offset,u->pitch*(size_t)u->height},
            .dst={.buffer=g->rollback_staging,.offset=u->offset} });
    }
    for (size_t i=0;i<g->upload_count;++i) {
        const rmgui__gpu_upload_t *u=&g->uploads[i];
        if (u->texture != 1) continue;
        sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
            .src={.buffer=g->rollback_staging,.offset=u->offset,.bytes_per_row=(int)u->pitch,
                .bytes_per_slice=(int)(u->pitch*(size_t)u->height)},
            .dst={.image=g->atlas.image,.x=u->x,.y=u->y},
            .size={.width=u->width,.height=u->height,.num_slices=1} });
    }
    g->atlas_written=0;
}

void rmgui__gpu_store_cancel(rmgui__gpu_store_t *g)
{
    if (!g || !g->begun) return;
    atlas_restore(g);
    rmgui__gpu_atlas_restore(g);
    g->texture_count=2;
    g->upload_used=g->upload_count=g->glyph_upload_bytes=0;
    g->image_upload_bytes=g->resident_hits=g->resident_misses=0;
    g->glyph_hits=g->glyph_misses=0;
    g->capacity=RMGUI_REPLAY_CAPACITY_NONE;
    for (size_t i=0;i<g->slot_count;++i) {
        g->slots[i].claim=0;
        g->slots[i].pending=NULL;
    }
    g->begun=0;
}

void rmgui__gpu_store_begin(rmgui__gpu_store_t *g)
{
    if (!g) return;
    rmgui__gpu_store_cancel(g);
    ++g->serial;
    g->begun=1;
}

void rmgui__gpu_store_release(rmgui__gpu_store_t *g)
{
    if (!g || !outside()) return;
    rmgui__gpu_store_cancel(g);
    for (size_t i=0;i<g->slot_count;++i) destroy_texture(&g->slots[i].texture);
    destroy_texture(&g->atlas);
    destroy_texture(&g->white);
    if (g->staging.id) sg_destroy_buffer(g->staging);
    if (g->rollback_staging.id) sg_destroy_buffer(g->rollback_staging);
    rmgui__gpu_atlas_destroy(g);
    free(g->textures); free(g->glyphs); free(g->resident_glyphs);
    free(g->upload); free(g->rollback); free(g->atlas_pixels);
    free(g->uploads); free(g->slots); free(g->shadow); free(g->representations);
    free(g);
}

static rmgui_replay_result_t make_texture(rmgui__gpu_texture_t *t, int attachment,
    const void *initial, size_t initial_bytes)
{
    sg_image_desc d = { .width = t->width, .height = t->height,
        .pixel_format = t->channels == 1 ? SG_PIXELFORMAT_R8 : SG_PIXELFORMAT_RGBA8,
        .sample_count = 1 };
    d.usage.color_attachment = attachment != 0;
    d.usage.copy_dst = !attachment && !initial;
    if (initial) d.data.mip_levels[0] = (sg_range){initial, initial_bytes};
    t->image = sg_make_image(&d);
    if (sg_query_image_state(t->image) != SG_RESOURCESTATE_VALID) return RMGUI_REPLAY_BACKEND;
    t->view = sg_make_view(&(sg_view_desc){ .texture.image = t->image });
    if (sg_query_view_state(t->view) != SG_RESOURCESTATE_VALID) return RMGUI_REPLAY_BACKEND;
    if (attachment) {
        t->attachment = sg_make_view(&(sg_view_desc){ .color_attachment.image = t->image });
        if (sg_query_view_state(t->attachment) != SG_RESOURCESTATE_VALID) return RMGUI_REPLAY_BACKEND;
    }
    t->allocated_width = t->width; t->allocated_height = t->height;
    t->allocated_channels = t->channels;
    return RMGUI_REPLAY_OK;
}

/* One slot class: caller tiers, or a single default tier when none are given. */
typedef struct {
    const rmgui_replay_pool_t *tiers;
    size_t count;
    rmgui_replay_pool_t fallback;
} pool_class_t;

static size_t class_tiers(const pool_class_t *c)
{
    return c->count ? c->count : 1;
}

static const rmgui_replay_pool_t *class_tier(const pool_class_t *c, size_t i)
{
    return c->count ? &c->tiers[i] : &c->fallback;
}

/* Accumulate slots and texels; ARGS for malformed tiers or size overflow. */
static rmgui_replay_result_t class_size(const pool_class_t *c, size_t *slots, size_t *texels)
{
    for (size_t i=0;i<class_tiers(c);++i) {
        const rmgui_replay_pool_t *t=class_tier(c,i);
        if (!t->count) continue;
        if (t->width<1 || t->height<1 || (size_t)t->width>SIZE_MAX/(size_t)t->height)
            return RMGUI_REPLAY_ARGS;
        size_t area=(size_t)t->width*(size_t)t->height;
        if (t->count>SIZE_MAX/8/sizeof(rmgui__gpu_pool_slot_t)-*slots ||
            area>(SIZE_MAX/8-*texels)/t->count) return RMGUI_REPLAY_ARGS;
        *slots+=t->count;
        *texels+=area*t->count;
    }
    return RMGUI_REPLAY_OK;
}

static int class_fits(const pool_class_t *c, int limit)
{
    for (size_t i=0;i<class_tiers(c);++i) {
        const rmgui_replay_pool_t *t=class_tier(c,i);
        if (t->count && (t->width>limit || t->height>limit)) return 0;
    }
    return 1;
}

/* Create a class's slots from *at; source slots take channels-wide shadow
 * storage from *shadow. Partial state stays releasable. */
static rmgui_replay_result_t class_create(rmgui__gpu_store_t *g, const pool_class_t *c,
    size_t *at, int channels, int attachment, size_t *shadow)
{
    for (size_t i=0;i<class_tiers(c);++i) {
        const rmgui_replay_pool_t *t=class_tier(c,i);
        for (size_t k=0;k<t->count;++k) {
            rmgui__gpu_pool_slot_t *v=&g->slots[(*at)++];
            v->texture=(rmgui__gpu_texture_t){.width=t->width,.height=t->height,.channels=channels};
            if (!attachment) {
                v->shadow=g->shadow+*shadow;
                *shadow+=(size_t)t->width*(size_t)t->height*(size_t)channels;
            }
            if (make_texture(&v->texture,attachment,NULL,0)!=RMGUI_REPLAY_OK)
                return RMGUI_REPLAY_BACKEND;
        }
    }
    return RMGUI_REPLAY_OK;
}

rmgui_replay_result_t rmgui__gpu_store_create(rmgui__gpu_store_t **out, const rmgui_replay_desc_t *d)
{
    if (!out || !d) return RMGUI_REPLAY_ARGS;
    int extent_default=!d->image_pool_count || !d->surface_pool_count || !d->root_width;
    if (!d->instances || !d->resources || !d->upload_bytes ||
        !d->glyphs || d->atlas_width < 3 || d->atlas_height < 3 ||
        d->resource_width < 0 || d->resource_height < 0 ||
        (extent_default && (d->resource_width < 1 || d->resource_height < 1)) ||
        d->root_width < 0 || d->root_height < 0 || !d->root_width != !d->root_height ||
        (d->image_pool_count && !d->image_pools) || (d->mask_pool_count && !d->mask_pools) ||
        (d->surface_pool_count && !d->surface_pools) ||
        d->glyphs > (size_t)INT_MAX / sizeof(rmgui__gpu_glyph_t) ||
        d->resources > (size_t)INT_MAX / sizeof(rmgui__gpu_texture_t) - 2 ||
        d->upload_bytes > INT_MAX) return RMGUI_REPLAY_ARGS;
    size_t images=d->image_resources ? d->image_resources : d->resources;
    if (images>d->resources ||
        images>(size_t)INT_MAX/sizeof(rmgui__gpu_texture_t)-2) return RMGUI_REPLAY_ARGS;
    if ((size_t)d->atlas_width > SIZE_MAX/(size_t)d->atlas_height)
        return RMGUI_REPLAY_ARGS;
    const pool_class_t classes[3]={
        {d->image_pools,d->image_pool_count,{d->resource_width,d->resource_height,images}},
        {d->mask_pools,d->mask_pool_count,{0,0,0}},
        {d->surface_pools,d->surface_pool_count,{d->resource_width,d->resource_height,images}}};
    size_t slots[3]={0,0,0}, texels[3]={0,0,0};
    for (int c=0;c<3;++c)
        if (class_size(&classes[c],&slots[c],&texels[c])!=RMGUI_REPLAY_OK) return RMGUI_REPLAY_ARGS;
    int root_width=d->root_width ? d->root_width : d->resource_width;
    int root_height=d->root_height ? d->root_height : d->resource_height;
    if (!outside()) return RMGUI_REPLAY_STATE;
    int limit=sg_query_limits().max_image_size_2d;
    if (d->atlas_width > limit || d->atlas_height > limit ||
        root_width > limit || root_height > limit ||
        !class_fits(&classes[0],limit) || !class_fits(&classes[1],limit) ||
        !class_fits(&classes[2],limit))
        return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    rmgui__gpu_store_t *g = calloc(1, sizeof *g);
    if (!g) return RMGUI_REPLAY_BACKEND;
    g->desc = *d;
    g->desc.image_pools = g->desc.mask_pools = g->desc.surface_pools = NULL;
    g->desc.image_pool_count = g->desc.mask_pool_count = g->desc.surface_pool_count = 0;
    g->desc.image_resources=images;
    g->textures = calloc(images + 2, sizeof *g->textures);
    size_t slot_count=slots[0]+slots[1]+slots[2], shadow_bytes=4*texels[0]+texels[1];
    g->slots=calloc(slot_count ? slot_count : 1,sizeof *g->slots);
    g->shadow=shadow_bytes ? malloc(shadow_bytes) : NULL;
    if (g->slots) g->slot_count=slot_count;
    g->mask_first=slots[0]; g->surface_first=slots[0]+slots[1];
    g->glyphs = calloc(d->glyphs, sizeof *g->glyphs);
    g->upload = malloc(d->upload_bytes);
    g->resident_glyphs = calloc(d->glyphs,sizeof *g->resident_glyphs);
    g->atlas_index = rmgui__gpu_atlas_create(d);
    g->atlas_pixels = calloc((size_t)d->atlas_width,(size_t)d->atlas_height);
    g->rollback = calloc(1,d->upload_bytes);
    g->uploads = calloc(d->resources, sizeof *g->uploads);
    g->representations=calloc(images+2,sizeof *g->representations);
    if (!g->textures || !g->glyphs || !g->upload || !g->uploads ||
        !g->resident_glyphs || !g->atlas_index || !g->slots ||
        (shadow_bytes && !g->shadow) || !g->atlas_pixels || !g->rollback ||
        !g->representations) goto fail;
    g->representations[1]=RMGUI_NATIVE_R8;
    g->texture_count = 2;
    g->white = (rmgui__gpu_texture_t){ .width = 1, .height = 1, .channels = 4 };
    static const unsigned char white[4] = {255,255,255,255};
    if (make_texture(&g->white, 0, white, sizeof white) != RMGUI_REPLAY_OK) goto fail;
    g->atlas = (rmgui__gpu_texture_t){ .width = d->atlas_width, .height = d->atlas_height, .channels = 1 };
    if (make_texture(&g->atlas, 0, NULL, 0) != RMGUI_REPLAY_OK) goto fail;
    g->textures[0] = g->white; g->textures[1] = g->atlas;
    size_t at=0, shadow=0;
    if (class_create(g,&classes[0],&at,4,0,&shadow) != RMGUI_REPLAY_OK ||
        class_create(g,&classes[1],&at,1,0,&shadow) != RMGUI_REPLAY_OK ||
        class_create(g,&classes[2],&at,4,1,&shadow) != RMGUI_REPLAY_OK) goto fail;
    g->staging = sg_make_buffer(&(sg_buffer_desc){ .size = d->upload_bytes,
        .usage = { .staging_buffer = true, .write_transient = true, .copy_src = true } });
    g->rollback_staging = sg_make_buffer(&(sg_buffer_desc){ .size = d->upload_bytes,
        .usage = { .staging_buffer = true, .write_transient = true, .copy_src = true } });
    if (sg_query_buffer_state(g->staging) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(g->rollback_staging) != SG_RESOURCESTATE_VALID) goto fail;
    *out = g;
    return RMGUI_REPLAY_OK;
fail:
    rmgui__gpu_store_release(g);
    return RMGUI_REPLAY_BACKEND;
}

static size_t grow_missing(const rmgui__gpu_store_t *g,size_t first,size_t end,
    const rmgui_replay_pool_t *tier)
{
    size_t have=0;
    for (size_t i=first;i<end;++i)
        if (g->slots[i].texture.allocated_width==tier->width &&
            g->slots[i].texture.allocated_height==tier->height) ++have;
    return tier->count>have ? tier->count-have : 0;
}

static rmgui_replay_result_t grow_class_size(const rmgui__gpu_store_t *g,
    const pool_class_t *c,size_t first,size_t end,size_t *slots,size_t *texels)
{
    for (size_t i=0;i<c->count;++i) {
        const rmgui_replay_pool_t *t=&c->tiers[i];
        if (!t->count) continue;
        for (size_t k=0;k<i;++k)
            if (c->tiers[k].count && c->tiers[k].width==t->width &&
                c->tiers[k].height==t->height) return RMGUI_REPLAY_ARGS;
        /* Validate even already-satisfied minima before counting additions. */
        pool_class_t one={NULL,0,*t};
        size_t n=0,area=0;
        if (class_size(&one,&n,&area)!=RMGUI_REPLAY_OK) return RMGUI_REPLAY_ARGS;
        one.fallback.count=grow_missing(g,first,end,t);
        if (class_size(&one,slots,texels)!=RMGUI_REPLAY_OK) return RMGUI_REPLAY_ARGS;
    }
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t grow_class_create(rmgui__gpu_store_t *next,
    const rmgui__gpu_store_t *g,const pool_class_t *c,size_t first,size_t end,size_t at,
    int channels,int attachment)
{
    for (size_t i=0;i<c->count;++i) {
        const rmgui_replay_pool_t *t=&c->tiers[i];
        size_t count=grow_missing(g,first,end,t);
        for (size_t k=0;k<count;++k) {
            rmgui__gpu_texture_t *texture=&next->slots[at++].texture;
            *texture=(rmgui__gpu_texture_t){.width=t->width,.height=t->height,.channels=channels};
            if (make_texture(texture,attachment,NULL,0)!=RMGUI_REPLAY_OK)
                return RMGUI_REPLAY_BACKEND;
        }
    }
    return RMGUI_REPLAY_OK;

}

rmgui_replay_result_t rmgui__gpu_store_grow_prepare(rmgui__gpu_store_t *g,
    const rmgui_replay_grow_desc_t *d, rmgui__gpu_store_growth_t *transaction)
{
    if (!g || !d || !transaction) return RMGUI_REPLAY_ARGS;
    if (!outside()) return RMGUI_REPLAY_STATE;
    if ((d->image_pool_count && !d->image_pools) ||
        (d->mask_pool_count && !d->mask_pools) ||
        (d->surface_pool_count && !d->surface_pools) ||
        d->root_width<0 || d->root_height<0 || d->upload_bytes>INT_MAX)
        return RMGUI_REPLAY_ARGS;
    const pool_class_t classes[3]={
        {d->image_pools,d->image_pool_count,{0,0,0}},
        {d->mask_pools,d->mask_pool_count,{0,0,0}},
        {d->surface_pools,d->surface_pool_count,{0,0,0}}};
    const size_t old[4]={0,g->mask_first,g->surface_first,g->slot_count};
    size_t added[3]={0,0,0},texels[3]={0,0,0},start[4]={0,0,0,0};
    for (int c=0;c<3;++c) {
        if (classes[c].count>SIZE_MAX/sizeof *classes[c].tiers) return RMGUI_REPLAY_ARGS;
        rmgui_replay_result_t result=grow_class_size(g,&classes[c],old[c],old[c+1],
            &added[c],&texels[c]);
        if (result!=RMGUI_REPLAY_OK) return result;
        size_t count=old[c+1]-old[c];
        if (added[c]>SIZE_MAX/sizeof *g->slots-count ||
            start[c]>SIZE_MAX/sizeof *g->slots-count-added[c]) return RMGUI_REPLAY_ARGS;
        start[c+1]=start[c]+count+added[c];
    }
    size_t bytes=d->upload_bytes>g->desc.upload_bytes ? d->upload_bytes : g->desc.upload_bytes;
    int limit=sg_query_limits().max_image_size_2d;
    for (int c=0;c<3;++c)
        if (!class_fits(&classes[c],limit)) return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    int slots_changed=start[3]!=g->slot_count;
    int staging_changed=bytes!=g->desc.upload_bytes;
    int shadow_changed=added[0]!=0 || added[1]!=0;
    rmgui__gpu_store_t next=*g;
    next.slots=NULL;
    if (shadow_changed) next.shadow=NULL;
    if (staging_changed) {
        next.upload=next.rollback=NULL;
        next.staging=next.rollback_staging=(sg_buffer){0};
    }
    rmgui_replay_result_t result=RMGUI_REPLAY_BACKEND;
    if (slots_changed) {
        next.slots=calloc(start[3],sizeof *next.slots);
        if (!next.slots) goto fail;
        for (int c=0;c<3;++c) {
            size_t count=old[c+1]-old[c];
            memcpy(next.slots+start[c],g->slots+old[c],count*sizeof *g->slots);
            if (grow_class_create(&next,g,&classes[c],old[c],old[c+1],start[c]+count,
                c==1 ? 1 : 4,c==2)!=RMGUI_REPLAY_OK) goto fail;
        }
        if (shadow_changed) {
            size_t shadow_bytes=4*texels[0]+texels[1];
            for (size_t i=0;i<g->surface_first;++i) {
                const rmgui__gpu_texture_t *t=&g->slots[i].texture;
                size_t n=(size_t)t->allocated_width*(size_t)t->allocated_height*
                    (size_t)t->allocated_channels;
                if (n>SIZE_MAX-shadow_bytes) {result=RMGUI_REPLAY_ARGS;goto fail;}
                shadow_bytes+=n;
            }
            next.shadow=malloc(shadow_bytes);
            if (!next.shadow) goto fail;
            size_t offset=0;
            for (size_t i=0;i<start[2];++i) {
                rmgui__gpu_pool_slot_t *slot=&next.slots[i];
                const rmgui__gpu_texture_t *t=&slot->texture;
                if (slot->content.channels)
                    memcpy(next.shadow+offset,slot->shadow,(size_t)slot->content.width*
                        (size_t)slot->content.height*(size_t)slot->content.channels);
                slot->shadow=next.shadow+offset;
                offset+=(size_t)t->allocated_width*(size_t)t->allocated_height*
                    (size_t)t->allocated_channels;
            }
        }
    }
    if (staging_changed) {
        next.upload=malloc(bytes);
        next.rollback=malloc(bytes);
        if (!next.upload || !next.rollback) goto fail;
        next.staging=sg_make_buffer(&(sg_buffer_desc){.size=bytes,
            .usage={.staging_buffer=true,.write_transient=true,.copy_src=true}});
        next.rollback_staging=sg_make_buffer(&(sg_buffer_desc){.size=bytes,
            .usage={.staging_buffer=true,.write_transient=true,.copy_src=true}});
        if (sg_query_buffer_state(next.staging)!=SG_RESOURCESTATE_VALID ||
            sg_query_buffer_state(next.rollback_staging)!=SG_RESOURCESTATE_VALID) goto fail;
    }
    transaction->next=next;
    transaction->next.mask_first=start[1];
    transaction->next.surface_first=start[2];
    transaction->next.slot_count=start[3];
    transaction->next.desc.upload_bytes=bytes;
    memcpy(transaction->old,old,sizeof old);
    memcpy(transaction->start,start,sizeof start);
    transaction->slots_changed=slots_changed;
    transaction->shadow_changed=shadow_changed;
    transaction->staging_changed=staging_changed;
    return RMGUI_REPLAY_OK;
fail:
    if (next.slots) {
        for (int c=0;c<3;++c)
            for (size_t i=start[c]+old[c+1]-old[c];i<start[c+1];++i)
                destroy_texture(&next.slots[i].texture);
        free(next.slots);
    }
    if (shadow_changed) free(next.shadow);
    if (staging_changed) {
        free(next.upload);free(next.rollback);
        if (next.staging.id) sg_destroy_buffer(next.staging);
        if (next.rollback_staging.id) sg_destroy_buffer(next.rollback_staging);
    }
    return result;
}

void rmgui__gpu_store_grow_finish(rmgui__gpu_store_t *g,
    rmgui__gpu_store_growth_t *transaction, int accept)
{
    if (!transaction) return;
    rmgui__gpu_store_t next=transaction->next;
    const size_t *old=transaction->old, *start=transaction->start;
    int slots_changed=transaction->slots_changed;
    int staging_changed=transaction->staging_changed;
    int shadow_changed=transaction->shadow_changed;
    if (accept) {
    if (slots_changed) {
        free(g->slots);g->slots=next.slots;
        g->mask_first=start[1];g->surface_first=start[2];g->slot_count=start[3];
    }
    if (shadow_changed) {free(g->shadow);g->shadow=next.shadow;}
    if (staging_changed) {
        sg_destroy_buffer(g->staging);sg_destroy_buffer(g->rollback_staging);
        free(g->upload);free(g->rollback);
        g->upload=next.upload;g->rollback=next.rollback;
        g->staging=next.staging;g->rollback_staging=next.rollback_staging;
        g->desc.upload_bytes=next.desc.upload_bytes;
    }
    } else {
    if (next.slots) {
        for (int c=0;c<3;++c)
            for (size_t i=start[c]+old[c+1]-old[c];i<start[c+1];++i)
                destroy_texture(&next.slots[i].texture);
        free(next.slots);
    }
    if (shadow_changed) free(next.shadow);
    if (staging_changed) {
        free(next.upload);free(next.rollback);
        if (next.staging.id) sg_destroy_buffer(next.staging);
        if (next.rollback_staging.id) sg_destroy_buffer(next.rollback_staging);
    }
    }
}

rmgui_replay_result_t rmgui__gpu_store_stage(rmgui__gpu_store_t *g, unsigned texture, int x, int y,
    int w, int h, int channels, const unsigned char *bytes)
{
    int expanded=channels==1 && g->textures[texture].allocated_channels==4;
    size_t pitch = (size_t)w * (size_t)(expanded ? 4 : channels);
    if (!sg_query_features().copy_buffer_to_image_relaxed_bytes_per_row)
        pitch = (pitch + 255) & ~(size_t)255;
    size_t at = (g->upload_used + 255) & ~(size_t)255;
    if (g->upload_count == g->desc.resources)
        return rmgui__gpu_store_capacity(g,RMGUI_REPLAY_CAPACITY_RESOURCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    if (at > g->desc.upload_bytes || (size_t)h > (g->desc.upload_bytes - at) / pitch)
        return rmgui__gpu_store_capacity(g,RMGUI_REPLAY_CAPACITY_UPLOAD,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    size_t n = pitch * (size_t)h, row_bytes=(size_t)w*(size_t)channels;
    if (!bytes || expanded) memset(g->upload + at, 0, n);
    for (int row = 0; bytes && row < h; ++row) {
        unsigned char *out=g->upload+at+(size_t)row*pitch;
        const unsigned char *in=bytes+(size_t)row*row_bytes;
        if (expanded) {
            for (int col=0;col<w;++col) out[(size_t)col*4]=in[col];
            continue;
        }
        memcpy(out,in,row_bytes);
        if (pitch>row_bytes) memset(out+row_bytes,0,pitch-row_bytes);
    }
    g->uploads[g->upload_count++] = (rmgui__gpu_upload_t){at,pitch,texture,x,y,w,h};
    g->upload_used = at + n;
    return RMGUI_REPLAY_OK;
}

static uint64_t slot_area(const rmgui__gpu_pool_slot_t *v)
{
    return (uint64_t)v->texture.allocated_width*(uint64_t)v->texture.allocated_height;
}

static int slot_free_fit(const rmgui__gpu_pool_slot_t *v, int width, int height)
{
    return !v->claim && v->texture.allocated_width>=width && v->texture.allocated_height>=height;
}

/* Least area of a free slot in [first,end) holding width x height, else UINT64_MAX. */
static uint64_t least_area(const rmgui__gpu_store_t *g, size_t first, size_t end,
    int width, int height)
{
    uint64_t least=UINT64_MAX;
    for (size_t i=first;i<end;++i)
        if (slot_free_fit(&g->slots[i],width,height) && slot_area(&g->slots[i])<least)
            least=slot_area(&g->slots[i]);
    return least;
}

/* First free least-area slot in [first,end) holding width x height, or NULL. */
static rmgui__gpu_pool_slot_t *least_fit(rmgui__gpu_store_t *g, size_t first, size_t end,
    int width, int height)
{
    uint64_t least=least_area(g,first,end,width,height);
    for (size_t i=first;i<end;++i)
        if (slot_free_fit(&g->slots[i],width,height) && slot_area(&g->slots[i])==least)
            return &g->slots[i];
    return NULL;
}

static int same_content(const rmgui__gpu_content_t *a, const rmgui__gpu_content_t *b)
{
    return a->channels && a->channels==b->channels && a->width==b->width &&
        a->height==b->height && a->hash==b->hash;
}

static int same_bytes(const unsigned char *a, const unsigned char *b, size_t n)
{
    return a==b || memcmp(a,b,n)==0;
}

static const unsigned char *source_bytes(const rmgui_draw_stream_t *s,
    const rmgui_draw_resource_t *r)
{
    if (r->kind==RMGUI_RESOURCE_PINNED_RGBA) return ((const rmgui_fb_t *)r->borrowed)->pixels;
    if (r->kind==RMGUI_RESOURCE_PINNED_MASK) return ((const rmgui_mask_t *)r->borrowed)->coverage;
    return s->payload+r->offset;
}

/* Bind a nonempty PINNED_RGBA, PINNED_MASK or SNAPSHOT_RGBA source to its class:
 * share an equal source bound this frame, reuse an equal resident least-area
 * slot, or stage the tight extent into the empty or least recently used one. */
static rmgui_replay_result_t bind_source(rmgui__gpu_store_t *g, const rmgui_draw_stream_t *s,
    const rmgui_draw_resource_t *r, unsigned *out)
{
    rmgui__gpu_content_t key={r->hash,r->width,r->height,r->kind==RMGUI_RESOURCE_PINNED_MASK ? 1 : 4};
    const unsigned char *bytes=source_bytes(s,r);
    size_t first=0, end=g->mask_first;
    if (key.channels==1 && g->mask_first<g->surface_first) {
        first=g->mask_first; end=g->surface_first;
    }
    for (size_t i=first;i<end;++i) {
        const rmgui__gpu_pool_slot_t *v=&g->slots[i];
        if (!v->claim) continue;
        if (v->pending ? same_content(&v->pending_content,&key) && same_bytes(v->pending,bytes,r->bytes) :
            same_content(&v->content,&key) && same_bytes(v->shadow,bytes,r->bytes)) {
            *out=v->claim;
            ++g->resident_hits;
            return RMGUI_REPLAY_OK;
        }
    }
    uint64_t least=least_area(g,first,end,key.width,key.height);
    rmgui__gpu_pool_slot_t *slot=NULL;
    int resident=0;
    for (size_t i=first;i<end && !resident;++i) {
        rmgui__gpu_pool_slot_t *v=&g->slots[i];
        if (!slot_free_fit(v,key.width,key.height) || slot_area(v)!=least) continue;
        resident=same_content(&v->content,&key) && same_bytes(v->shadow,bytes,r->bytes);
        if (resident || !slot ||
            (slot->content.channels && (!v->content.channels || v->used<slot->used))) slot=v;
    }
    if (!slot || g->texture_count == g->desc.image_resources + 2)
        return rmgui__gpu_store_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    unsigned id=(unsigned)g->texture_count++;
    rmgui__gpu_texture_t *tex=&g->textures[id];
    *tex=slot->texture;
    tex->width=key.width; tex->height=key.height; tex->channels=key.channels; tex->v_up=0;
    *out=id;
    g->representations[id]=key.channels==1 ? RMGUI_NATIVE_R8 : RMGUI_NATIVE_STRAIGHT_RGBA;
    slot->claim=id;
    slot->used=g->serial;
    if (resident) {
        ++g->resident_hits;
        return RMGUI_REPLAY_OK;
    }
    rmgui_replay_result_t result=rmgui__gpu_store_stage(g,id,0,0,key.width,key.height,
        key.channels,bytes);
    if (result!=RMGUI_REPLAY_OK) return result;
    const rmgui__gpu_upload_t *upload=&g->uploads[g->upload_count-1];
    g->image_upload_bytes+=upload->pitch*(size_t)upload->height;
    slot->pending=bytes;
    slot->pending_content=key;
    ++g->resident_misses;
    return RMGUI_REPLAY_OK;
}

rmgui_replay_result_t rmgui__gpu_store_upload(rmgui__gpu_store_t *g)
{
    if (!g) return RMGUI_REPLAY_ARGS;
    if (!outside()) return RMGUI_REPLAY_STATE;
    for (size_t i=0;i<g->upload_count;++i) {
        const rmgui__gpu_upload_t *u=&g->uploads[i];
        if (u->texture != 1) continue;
        memset(g->rollback+u->offset,0,u->pitch*(size_t)u->height);
        for (int y=0;y<u->height;++y)
            memcpy(g->rollback+u->offset+(size_t)y*u->pitch,
                g->atlas_pixels+(size_t)(u->y+y)*(size_t)g->desc.atlas_width+(size_t)u->x,
                (size_t)u->width);
        g->atlas_written=1;
    }
    if (g->upload_used) sg_write_buffer_transient(&(sg_write_buffer_desc){
        .src.data={g->upload,g->upload_used},.dst.buffer=g->staging });
    for (size_t i=0;i<g->upload_count;++i) {
        rmgui__gpu_upload_t *u=&g->uploads[i];
        sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
            .src={.buffer=g->staging,.offset=u->offset,.bytes_per_row=(int)u->pitch,
                .bytes_per_slice=(int)(u->pitch*(size_t)u->height)},
            .dst={.image=g->textures[u->texture].image,.x=u->x,.y=u->y},
            .size={.width=u->width,.height=u->height,.num_slices=1} });
    }
    for (size_t i=0;i<g->surface_first;++i) {
        rmgui__gpu_pool_slot_t *v=&g->slots[i];
        if (!v->pending) continue;
        memcpy(v->shadow,v->pending,(size_t)v->pending_content.width*
            (size_t)v->pending_content.height*(size_t)v->pending_content.channels);
        v->content=v->pending_content;
        ++v->content_version;
        v->pending=NULL;
    }
    return RMGUI_REPLAY_OK;
}

void rmgui__gpu_store_commit(rmgui__gpu_store_t *g)
{
    if (!g || !g->begun) return;
    for (size_t i=0;i<g->upload_count;++i) {
        const rmgui__gpu_upload_t *u=&g->uploads[i];
        if (u->texture != 1) continue;
        for (int y=0;y<u->height;++y)
            memcpy(g->atlas_pixels+(size_t)(u->y+y)*(size_t)g->desc.atlas_width+(size_t)u->x,
                g->upload+u->offset+(size_t)y*u->pitch,(size_t)u->width);
    }
    for (size_t i=0;i<g->desc.glyphs;++i) {
        if (g->glyphs[i].occupied==2) g->glyphs[i].occupied=1;
        g->resident_glyphs[i]=g->glyphs[i];
        g->resident_glyphs[i].pinned=0;
    }
    ++g->atlas_age;
    rmgui__gpu_atlas_commit(g);
    g->atlas_written=0;
}

rmgui_replay_result_t rmgui__gpu_store_bind(rmgui__gpu_store_t *g,
    const rmgui_draw_stream_t *s, const rmgui_draw_resource_t *r,
    rmgui__gpu_slot_id *out)
{
    if (!g || !s || !r || !out) return RMGUI_REPLAY_ARGS;
    if (r->kind==RMGUI_RESOURCE_GLYPH) return RMGUI_REPLAY_ARGS;
    if (r->kind!=RMGUI_RESOURCE_SUBSTREAM && !r->bytes) {
        *out=RMGUI_GPU_SLOT_WHITE;
        return RMGUI_REPLAY_OK;
    }
    if (r->kind==RMGUI_RESOURCE_PINNED_RGBA || r->kind==RMGUI_RESOURCE_PINNED_MASK ||
        r->kind==RMGUI_RESOURCE_SNAPSHOT_RGBA) return bind_source(g,s,r,out);
    if (r->kind!=RMGUI_RESOURCE_SUBSTREAM && r->kind!=RMGUI_RESOURCE_CAPTURE_RGBA)
        return RMGUI_REPLAY_INVALID;
    if (g->texture_count==g->desc.image_resources+2)
        return rmgui__gpu_store_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    rmgui__gpu_pool_slot_t *slot=least_fit(g,g->surface_first,g->slot_count,r->width,r->height);
    if (!slot)
        return rmgui__gpu_store_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    unsigned id=(unsigned)g->texture_count++;
    slot->claim=id;
    slot->used=g->serial;
    rmgui__gpu_texture_t *tex=&g->textures[id];
    *tex=slot->texture;
    tex->width=r->width; tex->height=r->height; tex->channels=4;
    tex->v_up=!sg_query_features().origin_top_left;
    g->representations[id]=RMGUI_NATIVE_PREMULTIPLIED_RGBA;
    *out=id;
    return RMGUI_REPLAY_OK;
}

rmgui_replay_result_t rmgui__gpu_store_external(rmgui__gpu_store_t *g,
    const rmgui_native_external_t *external, rmgui__gpu_slot_id *out)
{
    if (!g || !external || !out) return RMGUI_REPLAY_ARGS;
    const rmgui_replay_external_t *e=&external->binding;
    if (!e->source || e->width<=0 || e->height<=0 ||
        (external->representation!=RMGUI_NATIVE_STRAIGHT_RGBA &&
         external->representation!=RMGUI_NATIVE_PREMULTIPLIED_RGBA &&
         external->representation!=RMGUI_NATIVE_R8) ||
        sg_query_image_state(e->image)!=SG_RESOURCESTATE_VALID ||
        sg_query_view_state(e->view)!=SG_RESOURCESTATE_VALID) return RMGUI_REPLAY_INVALID;
    sg_image_desc image=sg_query_image_desc(e->image);
    sg_view_desc view=sg_query_view_desc(e->view);
    int channels=external->representation==RMGUI_NATIVE_R8 ? 1 : 4;
    if (image.width!=e->width || image.height!=e->height ||
        image.pixel_format!=(channels==1 ? SG_PIXELFORMAT_R8 : SG_PIXELFORMAT_RGBA8) ||
        image.sample_count!=1 || image.type!=SG_IMAGETYPE_2D || image.num_slices!=1 ||
        view.texture.image.id!=e->image.id || view.texture.mip_levels.base!=0 ||
        view.texture.mip_levels.count!=1 || view.texture.slices.base!=0 ||
        view.texture.slices.count!=1) return RMGUI_REPLAY_INVALID;
    if (g->texture_count==g->desc.image_resources+2)
        return rmgui__gpu_store_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    unsigned id=(unsigned)g->texture_count++;
    g->textures[id]=(rmgui__gpu_texture_t){.image=e->image,.view=e->view,
        .width=e->width,.height=e->height,.channels=channels,.v_up=e->v_up,
        .allocated_width=e->width,.allocated_height=e->height,.allocated_channels=channels};
    g->representations[id]=external->representation;
    *out=id;
    return RMGUI_REPLAY_OK;
}

int rmgui__gpu_store_view(const rmgui__gpu_store_t *g,
    rmgui__gpu_slot_id slot, rmgui__gpu_store_view_t *out)
{
    if (!g || !out || slot>=g->texture_count) return 0;
    const rmgui__gpu_texture_t *t=&g->textures[slot];
    *out=(rmgui__gpu_store_view_t){.image=t->image,.view=t->view,.attachment=t->attachment,
        .width=t->width,.height=t->height,.allocated_width=t->allocated_width,
        .allocated_height=t->allocated_height,.v_up=t->v_up,
        .representation=g->representations[slot]};
    return 1;
}

int rmgui__gpu_store_glyph_rect(const rmgui__gpu_store_t *g,
    unsigned placement, rmgui_rect_t *out)
{
    unsigned slot=placement&0x7fffffffu;
    if (!g || !out || !(placement&0x80000000u) || slot>=g->desc.glyphs ||
        !g->glyphs[slot].occupied) return 0;
    const rmgui__gpu_glyph_t *e=&g->glyphs[slot];
    *out=(rmgui_rect_t){e->x,e->y,e->width,e->height};
    return 1;
}

rmgui__gpu_store_stats_t rmgui__gpu_store_stats(const rmgui__gpu_store_t *g)
{
    if (!g) return (rmgui__gpu_store_stats_t){0};
    rmgui__gpu_store_stats_t stats={.bindings=g->texture_count-2,
        .upload_bytes=g->upload_used,.glyph_upload_bytes=g->glyph_upload_bytes,
        .image_upload_bytes=g->image_upload_bytes,.resident_hits=g->resident_hits,
        .resident_misses=g->resident_misses,.glyph_hits=g->glyph_hits,.glyph_misses=g->glyph_misses,
        .image_slots=g->mask_first,.mask_slots=g->surface_first-g->mask_first,
        .surface_slots=g->slot_count-g->surface_first,.capacity=g->capacity,
        .atlas_bytes=(size_t)g->desc.atlas_width*(size_t)g->desc.atlas_height,
        .image_bytes=4,.staging_bytes=2*g->desc.upload_bytes};
    for (size_t i=0;i<g->slot_count;++i) {
        const rmgui__gpu_texture_t *t=&g->slots[i].texture;
        stats.used_slots+=g->slots[i].claim!=0;
        size_t bytes=(size_t)t->allocated_width*(size_t)t->allocated_height*
            (size_t)t->allocated_channels;
        if (i<g->mask_first) stats.image_bytes+=bytes;
        else if (i<g->surface_first) stats.mask_bytes+=bytes;
        else stats.surface_bytes+=bytes;
    }
    stats.gpu_bytes=stats.atlas_bytes+stats.image_bytes+stats.mask_bytes+
        stats.surface_bytes+stats.staging_bytes;
    return stats;
}
