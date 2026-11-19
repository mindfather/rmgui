#include "native_resources.h"
#include "mask.h"
#include "target_source_internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
static void surface_forget(rmgui__gpu_store_t *, size_t);

static void surface_push(rmgui__gpu_store_t *g, size_t i)
{
    rmgui__gpu_pool_slot_t *v=&g->slots[i];
    size_t first=g->surface_tiers[v->tier].free;
    v->free_prev=SIZE_MAX; v->free_next=first;
    if (first!=SIZE_MAX) g->slots[first].free_prev=i;
    g->surface_tiers[v->tier].free=i;
}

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
    g->hashed_bytes=g->compared_bytes=0;
    g->capacity=RMGUI_NATIVE_CAPACITY_NONE;
    for (size_t i=0;i<g->slot_count;++i) {
        g->slots[i].claim=0;
        g->slots[i].pending=NULL;
    }
    for (size_t t=0;t<g->surface_tier_count;++t) g->surface_tiers[t].free=SIZE_MAX;
    for (size_t i=g->surface_first;i<g->slot_count;++i)
        if (g->slots[i].retained==2) surface_forget(g,i);
    /* Retained free slots follow clean ones, in least-recently-used order. */
    for (size_t i=g->lru_last;i!=SIZE_MAX;i=g->slots[i].lru_prev) surface_push(g,i);
    for (size_t i=g->slot_count;i>g->surface_first;)
        if (!g->slots[--i].retained) surface_push(g,i);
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
    free(g->surface_tiers); free(g->texture_slots);
    free(g->surface_cache);
    free(g);
}

static rmgui_native_result_t make_texture(rmgui__gpu_texture_t *t, int attachment,
    const void *initial, size_t initial_bytes)
{
    sg_image_desc d = { .width = t->width, .height = t->height,
        .pixel_format = t->channels == 1 ? SG_PIXELFORMAT_R8 : SG_PIXELFORMAT_RGBA8,
        .sample_count = 1 };
    d.usage.color_attachment = attachment != 0;
    d.usage.copy_dst = !attachment && !initial;
    if (initial) d.data.mip_levels[0] = (sg_range){initial, initial_bytes};
    t->image = sg_make_image(&d);
    if (sg_query_image_state(t->image) != SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
    t->view = sg_make_view(&(sg_view_desc){ .texture.image = t->image });
    if (sg_query_view_state(t->view) != SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
    if (attachment) {
        t->attachment = sg_make_view(&(sg_view_desc){ .color_attachment.image = t->image });
        if (sg_query_view_state(t->attachment) != SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
    }
    t->allocated_width = t->width; t->allocated_height = t->height;
    t->allocated_channels = t->channels;
    return RMGUI_NATIVE_OK;
}

/* One slot class: caller tiers, or a single default tier when none are given. */
typedef struct {
    const rmgui_native_pool_t *tiers;
    size_t count;
    rmgui_native_pool_t fallback;
} pool_class_t;

static size_t class_tiers(const pool_class_t *c)
{
    return c->count ? c->count : 1;
}

static const rmgui_native_pool_t *class_tier(const pool_class_t *c, size_t i)
{
    return c->count ? &c->tiers[i] : &c->fallback;
}

/* Accumulate slots and texels; ARGS for malformed tiers or size overflow. */
static rmgui_native_result_t class_size(const pool_class_t *c, size_t *slots, size_t *texels)
{
    for (size_t i=0;i<class_tiers(c);++i) {
        const rmgui_native_pool_t *t=class_tier(c,i);
        if (!t->count) continue;
        if (t->width<1 || t->height<1 || (size_t)t->width>SIZE_MAX/(size_t)t->height)
            return RMGUI_NATIVE_ARGS;
        size_t area=(size_t)t->width*(size_t)t->height;
        if (t->count>SIZE_MAX/8/sizeof(rmgui__gpu_pool_slot_t)-*slots ||
            area>(SIZE_MAX/8-*texels)/t->count) return RMGUI_NATIVE_ARGS;
        *slots+=t->count;
        *texels+=area*t->count;
    }
    return RMGUI_NATIVE_OK;
}

static int class_fits(const pool_class_t *c, int limit)
{
    for (size_t i=0;i<class_tiers(c);++i) {
        const rmgui_native_pool_t *t=class_tier(c,i);
        if (t->count && (t->width>limit || t->height>limit)) return 0;
    }
    return 1;
}

/* Create a class's slots from *at; source slots take channels-wide shadow
 * storage from *shadow. Partial state stays releasable. */
static rmgui_native_result_t class_create(rmgui__gpu_store_t *g, const pool_class_t *c,
    size_t *at, int channels, int attachment, size_t *shadow)
{
    for (size_t i=0;i<class_tiers(c);++i) {
        const rmgui_native_pool_t *t=class_tier(c,i);
        for (size_t k=0;k<t->count;++k) {
            rmgui__gpu_pool_slot_t *v=&g->slots[(*at)++];
            v->texture=(rmgui__gpu_texture_t){.width=t->width,.height=t->height,.channels=channels};
            if (!attachment) {
                v->shadow=g->shadow+*shadow;
                *shadow+=(size_t)t->width*(size_t)t->height*(size_t)channels;
            }
            if (make_texture(&v->texture,attachment,NULL,0)!=RMGUI_NATIVE_OK)
                return RMGUI_NATIVE_BACKEND;
        }
    }
    return RMGUI_NATIVE_OK;
}

rmgui_native_result_t rmgui__gpu_store_layout(const rmgui_native_storage_desc_t *d,
    size_t limit, rmgui__gpu_store_layout_t *out)
{
    if (!d || !out || !limit || limit>(size_t)INT_MAX) return RMGUI_NATIVE_ARGS;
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
        d->upload_bytes > INT_MAX) return RMGUI_NATIVE_ARGS;
    size_t images=d->image_resources ? d->image_resources : d->resources;
    if (images>d->resources ||
        images>(size_t)INT_MAX/sizeof(rmgui__gpu_texture_t)-2) return RMGUI_NATIVE_ARGS;
    if ((size_t)d->atlas_width > SIZE_MAX/(size_t)d->atlas_height)
        return RMGUI_NATIVE_ARGS;
    const pool_class_t classes[3]={
        {d->image_pools,d->image_pool_count,{d->resource_width,d->resource_height,images}},
        {d->mask_pools,d->mask_pool_count,{0,0,0}},
        {d->surface_pools,d->surface_pool_count,{d->resource_width,d->resource_height,images}}};
    size_t slots[3]={0,0,0}, texels[3]={0,0,0};
    for (int c=0;c<3;++c)
        if (class_size(&classes[c],&slots[c],&texels[c])!=RMGUI_NATIVE_OK) return RMGUI_NATIVE_ARGS;
    if (d->retained_surface_slots>slots[2]) return RMGUI_NATIVE_ARGS;
    int root_width=d->root_width ? d->root_width : d->resource_width;
    int root_height=d->root_height ? d->root_height : d->resource_height;
    if ((size_t)d->atlas_width > limit || (size_t)d->atlas_height > limit ||
        (size_t)root_width > limit || (size_t)root_height > limit ||
        !class_fits(&classes[0],(int)limit) || !class_fits(&classes[1],(int)limit) ||
        !class_fits(&classes[2],(int)limit))
        return RMGUI_NATIVE_STORAGE_EXHAUSTED;
    size_t staging=0;
    for (size_t i=0;i<class_tiers(&classes[0]);++i) {
        const rmgui_native_pool_t *t=class_tier(&classes[0],i);
        if (!t->count) continue;
        if ((size_t)t->width>(SIZE_MAX-255)/8) return RMGUI_NATIVE_ARGS;
        size_t pitch=((size_t)t->width*8+255)&~(size_t)255;
        if ((size_t)t->height>SIZE_MAX/pitch) return RMGUI_NATIVE_ARGS;
        size_t bytes=pitch*(size_t)t->height;
        if (t->count>(SIZE_MAX-staging)/bytes) return RMGUI_NATIVE_ARGS;
        staging+=bytes*t->count;
    }
    *out=(rmgui__gpu_store_layout_t){.images=images,
        .slots={slots[0],slots[1],slots[2]},.texels={texels[0],texels[1],texels[2]},
        .image_staging_bytes=staging ? staging : 256,
        .root_width=root_width,.root_height=root_height};
    return RMGUI_NATIVE_OK;
}

rmgui_native_result_t rmgui__gpu_store_create(rmgui__gpu_store_t **out, const rmgui_native_storage_desc_t *d)
{
    if (!out || !d) return RMGUI_NATIVE_ARGS;
    if (!outside()) return RMGUI_NATIVE_STATE;
    rmgui__gpu_store_layout_t layout;
    rmgui_native_result_t result=rmgui__gpu_store_layout(d,
        (size_t)sg_query_limits().max_image_size_2d,&layout);
    if (result!=RMGUI_NATIVE_OK) return result;
    size_t images=layout.images;
    const size_t *slots=layout.slots, *texels=layout.texels;
    const pool_class_t classes[3]={
        {d->image_pools,d->image_pool_count,{d->resource_width,d->resource_height,images}},
        {d->mask_pools,d->mask_pool_count,{0,0,0}},
        {d->surface_pools,d->surface_pool_count,{d->resource_width,d->resource_height,images}}};
    rmgui__gpu_store_t *g = calloc(1, sizeof *g);
    if (!g) return RMGUI_NATIVE_BACKEND;
    g->desc = *d;
    g->desc.image_pools = g->desc.mask_pools = g->desc.surface_pools = NULL;
    g->desc.image_pool_count = g->desc.mask_pool_count = g->desc.surface_pool_count = 0;
    g->desc.image_resources=images;
    g->textures = calloc(images + 2, sizeof *g->textures);
    g->texture_slots=calloc(images+2,sizeof *g->texture_slots);
    g->surface_tier_count=class_tiers(&classes[2]);
    g->surface_tiers=calloc(g->surface_tier_count,sizeof *g->surface_tiers);
    g->lru_first=g->lru_last=SIZE_MAX;
    if (d->retained_surface_slots) {
        g->surface_cache_count=d->retained_surface_slots*2+1;
        g->surface_cache=malloc(g->surface_cache_count*sizeof *g->surface_cache);
        if (g->surface_cache)
            for (size_t i=0;i<g->surface_cache_count;++i) g->surface_cache[i]=SIZE_MAX;
    }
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
        !g->representations || !g->surface_tiers || !g->texture_slots ||
        (d->retained_surface_slots && !g->surface_cache)) goto fail;
    g->representations[1]=RMGUI_NATIVE_R8;
    g->texture_count = 2;
    g->white = (rmgui__gpu_texture_t){ .width = 1, .height = 1, .channels = 4 };
    static const unsigned char white[4] = {255,255,255,255};
    if (make_texture(&g->white, 0, white, sizeof white) != RMGUI_NATIVE_OK) goto fail;
    g->atlas = (rmgui__gpu_texture_t){ .width = d->atlas_width, .height = d->atlas_height, .channels = 1 };
    if (make_texture(&g->atlas, 0, NULL, 0) != RMGUI_NATIVE_OK) goto fail;
    g->textures[0] = g->white; g->textures[1] = g->atlas;
    size_t at=0, shadow=0;
    if (class_create(g,&classes[0],&at,4,0,&shadow) != RMGUI_NATIVE_OK ||
        class_create(g,&classes[1],&at,1,0,&shadow) != RMGUI_NATIVE_OK ||
        class_create(g,&classes[2],&at,4,1,&shadow) != RMGUI_NATIVE_OK) goto fail;
    at=g->surface_first;
    for (size_t t=0;t<g->surface_tier_count;++t) {
        const rmgui_native_pool_t *p=class_tier(&classes[2],t);
        g->surface_tiers[t]=(rmgui__gpu_surface_tier_t){p->width,p->height,at,p->count,SIZE_MAX};
        at+=p->count;
    }
    /* Stable area order preserves the least-area rule and caller tier ties. */
    for (size_t t=1;t<g->surface_tier_count;++t) {
        rmgui__gpu_surface_tier_t v=g->surface_tiers[t];
        size_t j=t;
        while (j && (uint64_t)g->surface_tiers[j-1].width*(uint64_t)g->surface_tiers[j-1].height>
            (uint64_t)v.width*(uint64_t)v.height) {
            g->surface_tiers[j]=g->surface_tiers[j-1]; --j;
        }
        g->surface_tiers[j]=v;
    }
    for (size_t t=0;t<g->surface_tier_count;++t) {
        rmgui__gpu_surface_tier_t *p=&g->surface_tiers[t];
        p->free=p->count ? p->first : SIZE_MAX;
        for (size_t i=p->first;i<p->first+p->count;++i) {
            g->slots[i].tier=t;
            g->slots[i].free_prev=i==p->first ? SIZE_MAX : i-1;
            g->slots[i].free_next=i+1==p->first+p->count ? SIZE_MAX : i+1;
        }
    }
    g->staging = sg_make_buffer(&(sg_buffer_desc){ .size = d->upload_bytes,
        .usage = { .staging_buffer = true, .write_transient = true, .copy_src = true } });
    g->rollback_staging = sg_make_buffer(&(sg_buffer_desc){ .size = d->upload_bytes,
        .usage = { .staging_buffer = true, .write_transient = true, .copy_src = true } });
    if (sg_query_buffer_state(g->staging) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(g->rollback_staging) != SG_RESOURCESTATE_VALID) goto fail;
    *out = g;
    return RMGUI_NATIVE_OK;
fail:
    rmgui__gpu_store_release(g);
    return RMGUI_NATIVE_BACKEND;
}


rmgui_native_result_t rmgui__gpu_store_stage(rmgui__gpu_store_t *g, unsigned texture, int x, int y,
    int w, int h, int channels, const unsigned char *bytes)
{
    int expanded=channels==1 && g->textures[texture].allocated_channels==4;
    size_t pitch = (size_t)w * (size_t)(expanded ? 4 : channels);
    if (!sg_query_features().copy_buffer_to_image_relaxed_bytes_per_row)
        pitch = (pitch + 255) & ~(size_t)255;
    size_t at = (g->upload_used + 255) & ~(size_t)255;
    if (g->upload_count == g->desc.resources)
        return rmgui__gpu_store_capacity(g,RMGUI_NATIVE_CAPACITY_RESOURCES,RMGUI_NATIVE_STORAGE_EXHAUSTED);
    if (at > g->desc.upload_bytes || (size_t)h > (g->desc.upload_bytes - at) / pitch)
        return rmgui__gpu_store_capacity(g,RMGUI_NATIVE_CAPACITY_UPLOAD,RMGUI_NATIVE_STORAGE_EXHAUSTED);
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
    return RMGUI_NATIVE_OK;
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

/* Surface free lists are rebuilt once per frame, never scanned per claim. */
static void surface_remove(rmgui__gpu_store_t *g, size_t i)
{
    rmgui__gpu_pool_slot_t *v=&g->slots[i];
    if (v->free_prev==SIZE_MAX) g->surface_tiers[v->tier].free=v->free_next;
    else g->slots[v->free_prev].free_next=v->free_next;
    if (v->free_next!=SIZE_MAX) g->slots[v->free_next].free_prev=v->free_prev;
    v->free_prev=v->free_next=SIZE_MAX;
}

void rmgui__gpu_store_unclaim(rmgui__gpu_store_t *g, rmgui__gpu_slot_id id)
{
    if (!g || id<2 || id>=g->texture_count) return;
    size_t i=g->texture_slots[id];
    if (i<g->surface_first || i>=g->slot_count || g->slots[i].claim!=id) return;
    g->slots[i].claim=0;
    surface_push(g,i);
}

static rmgui__gpu_pool_slot_t *surface_fit(rmgui__gpu_store_t *g, int width, int height)
{
    for (size_t t=0;t<g->surface_tier_count;++t) {
        rmgui__gpu_surface_tier_t *p=&g->surface_tiers[t];
        if (p->width<width || p->height<height || p->free==SIZE_MAX) continue;
        size_t i=p->free;
        surface_remove(g,i);
        surface_forget(g,i);
        return &g->slots[i];
    }
    return NULL;
}

static int same_content(const rmgui__gpu_content_t *a, const rmgui__gpu_content_t *b)
{
    return a->channels && a->channels==b->channels && a->width==b->width &&
        a->height==b->height && a->hash==b->hash;
}

static int same_bytes(rmgui__gpu_store_t *g,
    const unsigned char *a, const unsigned char *b, size_t n)
{
    return a==b || rmgui__gpu_compare(g,a,b,n)==0;
}

static int source_matches(rmgui__gpu_store_t *g, const rmgui__gpu_content_t *a,
    const rmgui__gpu_content_t *b, const unsigned char *stored,
    const unsigned char *bytes, size_t count, int stamp_only)
{
    if (stamp_only)
        return a->owned_source == b->owned_source &&
            a->source_identity == b->source_identity &&
            a->generation == b->generation && a->channels == b->channels &&
            a->width == b->width && a->height == b->height;
    return same_content(a,b) && same_bytes(g,stored,bytes,count);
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
static rmgui_native_result_t bind_source(rmgui__gpu_store_t *g, const rmgui_draw_stream_t *s,
    const rmgui_draw_resource_t *r, unsigned *out)
{
    rmgui__gpu_content_t key={.hash=r->hash,.width=r->width,.height=r->height,
        .channels=r->kind==RMGUI_RESOURCE_PINNED_MASK ? 1 : 4,
        .owned_source=rmgui__target_owned_source(r),
        .source_identity=r->source_identity,.generation=r->generation};
    int stamp_only=r->stamp && !rmgui__target_verify_pixels(r);
    const unsigned char *bytes=source_bytes(s,r);
    size_t first=0, end=g->mask_first;
    if (key.channels==1 && g->mask_first<g->surface_first) {
        first=g->mask_first; end=g->surface_first;
    }
    for (size_t i=first;i<end;++i) {
        const rmgui__gpu_pool_slot_t *v=&g->slots[i];
        if (!v->claim) continue;
        if (v->pending ? source_matches(g,&v->pending_content,&key,v->pending,bytes,r->bytes,stamp_only) :
            source_matches(g,&v->content,&key,v->shadow,bytes,r->bytes,stamp_only)) {
            *out=v->claim;
            ++g->resident_hits;
            return RMGUI_NATIVE_OK;
        }
    }
    uint64_t least=least_area(g,first,end,key.width,key.height);
    rmgui__gpu_pool_slot_t *slot=NULL;
    int resident=0;
    for (size_t i=first;i<end && !resident;++i) {
        rmgui__gpu_pool_slot_t *v=&g->slots[i];
        if (!slot_free_fit(v,key.width,key.height) || slot_area(v)!=least) continue;
        resident=source_matches(g,&v->content,&key,v->shadow,bytes,r->bytes,stamp_only);
        if (resident || !slot ||
            (slot->content.channels && (!v->content.channels || v->used<slot->used))) slot=v;
    }
    if (!slot || g->texture_count == g->desc.image_resources + 2)
        return rmgui__gpu_store_capacity(g,RMGUI_NATIVE_CAPACITY_IMAGES,RMGUI_NATIVE_STORAGE_EXHAUSTED);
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
        return RMGUI_NATIVE_OK;
    }
    if (stamp_only) key.hash=rmgui__gpu_hash(g,bytes,r->bytes);
    rmgui_native_result_t result=rmgui__gpu_store_stage(g,id,0,0,key.width,key.height,
        key.channels,bytes);
    if (result!=RMGUI_NATIVE_OK) return result;
    const rmgui__gpu_upload_t *upload=&g->uploads[g->upload_count-1];
    g->image_upload_bytes+=upload->pitch*(size_t)upload->height;
    slot->pending=bytes;
    slot->pending_content=key;
    ++g->resident_misses;
    return RMGUI_NATIVE_OK;
}

rmgui_native_result_t rmgui__gpu_store_upload(rmgui__gpu_store_t *g)
{
    if (!g) return RMGUI_NATIVE_ARGS;
    if (!outside()) return RMGUI_NATIVE_STATE;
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
    return RMGUI_NATIVE_OK;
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

rmgui_native_result_t rmgui__gpu_store_bind(rmgui__gpu_store_t *g,
    const rmgui_draw_stream_t *s, const rmgui_draw_resource_t *r,
    rmgui__gpu_slot_id *out, size_t *pool_index)
{
    if (!g || !s || !r || !out) return RMGUI_NATIVE_ARGS;
    if (r->kind==RMGUI_RESOURCE_GLYPH) return RMGUI_NATIVE_ARGS;
    if (r->kind!=RMGUI_RESOURCE_SUBSTREAM && !r->bytes) {
        *out=RMGUI_GPU_SLOT_WHITE;
        return RMGUI_NATIVE_OK;
    }
    if (r->kind==RMGUI_RESOURCE_PINNED_RGBA || r->kind==RMGUI_RESOURCE_PINNED_MASK ||
        r->kind==RMGUI_RESOURCE_SNAPSHOT_RGBA) return bind_source(g,s,r,out);
    if (r->kind!=RMGUI_RESOURCE_SUBSTREAM && r->kind!=RMGUI_RESOURCE_CAPTURE_RGBA)
        return RMGUI_NATIVE_INVALID;
    if (g->texture_count==g->desc.image_resources+2)
        return rmgui__gpu_store_capacity(g,RMGUI_NATIVE_CAPACITY_IMAGES,RMGUI_NATIVE_STORAGE_EXHAUSTED);
    rmgui__gpu_pool_slot_t *slot=surface_fit(g,r->width,r->height);
    if (!slot)
        return rmgui__gpu_store_capacity(g,RMGUI_NATIVE_CAPACITY_IMAGES,RMGUI_NATIVE_STORAGE_EXHAUSTED);
    unsigned id=(unsigned)g->texture_count++;
    slot->claim=id;
    size_t index=(size_t)(slot-g->slots);
    g->texture_slots[id]=index;
    if (pool_index) *pool_index=index;
    slot->used=g->serial;
    rmgui__gpu_texture_t *tex=&g->textures[id];
    *tex=slot->texture;
    tex->width=r->width; tex->height=r->height; tex->channels=4;
    tex->v_up=!sg_query_features().origin_top_left;
    g->representations[id]=RMGUI_NATIVE_PREMULTIPLIED_RGBA;
    *out=id;
    return RMGUI_NATIVE_OK;
}

static size_t surface_bucket(const rmgui__gpu_store_t *g, const rmgui__gpu_surface_key_t *key)
{
    uint64_t h=UINT64_C(14695981039346656037);
    for (size_t i=0;i<8;++i) { h^=key->word[i]; h*=UINT64_C(1099511628211); h^=h>>32; }
    return (size_t)(h%g->surface_cache_count);
}

static void surface_unlink(rmgui__gpu_store_t *g, size_t i)
{
    rmgui__gpu_pool_slot_t *v=&g->slots[i];
    if (v->lru_prev==SIZE_MAX) g->lru_first=v->lru_next;
    else g->slots[v->lru_prev].lru_next=v->lru_next;
    if (v->lru_next==SIZE_MAX) g->lru_last=v->lru_prev;
    else g->slots[v->lru_next].lru_prev=v->lru_prev;
}

static void surface_touch(rmgui__gpu_store_t *g, size_t i)
{
    rmgui__gpu_pool_slot_t *v=&g->slots[i];
    v->lru_prev=g->lru_last; v->lru_next=SIZE_MAX; v->used=g->serial;
    if (g->lru_last==SIZE_MAX) g->lru_first=i;
    else g->slots[g->lru_last].lru_next=i;
    g->lru_last=i;
}

static void surface_forget(rmgui__gpu_store_t *g, size_t i)
{
    rmgui__gpu_pool_slot_t *v=&g->slots[i];
    if (!v->retained) return;
    size_t *link=&g->surface_cache[surface_bucket(g,&v->retained_key)];
    while (*link!=i) link=&g->slots[*link].cache_next;
    *link=v->cache_next;
    surface_unlink(g,i);
    v->retained=0; --g->retained_count;
}

int rmgui__gpu_store_cached(rmgui__gpu_store_t *g, const rmgui__gpu_surface_key_t *key,
    rmgui__gpu_slot_id *out)
{
    if (!g->surface_cache_count) return 0;
    size_t i=g->surface_cache[surface_bucket(g,key)];
    for (;i!=SIZE_MAX;i=g->slots[i].cache_next) {
        rmgui__gpu_pool_slot_t *v=&g->slots[i];
        size_t k=0;
        while (k<8 && v->retained_key.word[k]==key->word[k]) ++k;
        if (k!=8) continue;
        if (!v->claim) {
            if (g->texture_count==g->desc.image_resources+2) return 0;
            surface_remove(g,i);
            unsigned id=(unsigned)g->texture_count++;
            v->claim=id; g->texture_slots[id]=i;
            g->textures[id]=v->texture;
            g->textures[id].width=(int)key->word[1];
            g->textures[id].height=(int)key->word[2];
            g->textures[id].v_up=!sg_query_features().origin_top_left;
            g->representations[id]=RMGUI_NATIVE_PREMULTIPLIED_RGBA;
        }
        surface_unlink(g,i); surface_touch(g,i);
        *out=v->claim;
        return 1;
    }
    return 0;
}

void rmgui__gpu_store_retain(rmgui__gpu_store_t *g, rmgui__gpu_slot_id id,
    const rmgui__gpu_surface_key_t *key)
{
    if (!g->desc.retained_surface_slots) return;
    size_t i=g->texture_slots[id];
    surface_forget(g,i);
    if (g->retained_count==g->desc.retained_surface_slots) surface_forget(g,g->lru_first);
    rmgui__gpu_pool_slot_t *v=&g->slots[i];
    size_t bucket=surface_bucket(g,key);
    v->retained_key=*key; v->retained=2;
    v->cache_next=g->surface_cache[bucket]; g->surface_cache[bucket]=i;
    ++g->retained_count; surface_touch(g,i);
}

void rmgui__gpu_store_publish(rmgui__gpu_store_t *g)
{
    for (size_t i=g->lru_first;i!=SIZE_MAX;i=g->slots[i].lru_next) g->slots[i].retained=1;
}

rmgui_native_result_t rmgui__gpu_store_external(rmgui__gpu_store_t *g,
    const rmgui_native_external_t *external, rmgui__gpu_slot_id *out)
{
    if (!g || !external || !out) return RMGUI_NATIVE_ARGS;
    const rmgui_native_external_binding_t *e=&external->binding;
    if (!e->source || e->width<=0 || e->height<=0 ||
        (external->representation!=RMGUI_NATIVE_STRAIGHT_RGBA &&
         external->representation!=RMGUI_NATIVE_PREMULTIPLIED_RGBA &&
         external->representation!=RMGUI_NATIVE_R8) ||
        sg_query_image_state(e->image)!=SG_RESOURCESTATE_VALID ||
        sg_query_view_state(e->view)!=SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_INVALID;
    sg_image_desc image=sg_query_image_desc(e->image);
    sg_view_desc view=sg_query_view_desc(e->view);
    int channels=external->representation==RMGUI_NATIVE_R8 ? 1 : 4;
    if (image.width!=e->width || image.height!=e->height ||
        image.pixel_format!=(channels==1 ? SG_PIXELFORMAT_R8 : SG_PIXELFORMAT_RGBA8) ||
        image.sample_count!=1 || image.type!=SG_IMAGETYPE_2D || image.num_slices!=1 ||
        view.texture.image.id!=e->image.id || view.texture.mip_levels.base!=0 ||
        view.texture.mip_levels.count!=1 || view.texture.slices.base!=0 ||
        view.texture.slices.count!=1) return RMGUI_NATIVE_INVALID;
    if (g->texture_count==g->desc.image_resources+2)
        return rmgui__gpu_store_capacity(g,RMGUI_NATIVE_CAPACITY_IMAGES,RMGUI_NATIVE_STORAGE_EXHAUSTED);
    unsigned id=(unsigned)g->texture_count++;
    g->textures[id]=(rmgui__gpu_texture_t){.image=e->image,.view=e->view,
        .width=e->width,.height=e->height,.channels=channels,.v_up=e->v_up,
        .allocated_width=e->width,.allocated_height=e->height,.allocated_channels=channels};
    g->representations[id]=external->representation;
    *out=id;
    return RMGUI_NATIVE_OK;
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
        .hashed_bytes=g->hashed_bytes,.compared_bytes=g->compared_bytes,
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
