#include "gpu_replay_internal.h"
#include "mask.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* Validate payload layouts after bounds and resource ownership are checked. */
int rmgui__target_replay_valid(const rmgui_draw_stream_t *);

static int outside(void)
{
    return sg_isvalid() && sg_query_pass_state() == SG_PASSSTATE_NONE;
}

static void status_command(rmgui_replay_t *g, const rmgui_draw_stream_t *s, size_t i)
{
    g->status.opcode=s ? s->commands[i].op : RMGUI_CMD_COUNT;
    g->status.command_index=s ? i : SIZE_MAX;
    g->status_stream=NULL;
}

static void status_resource(rmgui_replay_t *g, const rmgui_draw_stream_t *s, size_t i)
{
    status_command(g,NULL,0);
    g->status_stream=s;
    g->status_resource=i;
}

static int command_uses_resource(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, size_t resource)
{
    switch (c->op) {
    case RMGUI_CMD_BLIT_SHAPED: {
        rmgui_target_blit_args_t a;
        memcpy(&a,c->data,sizeof a);
        if (a.extra==resource) return 1;
        break;
    }
    case RMGUI_CMD_BACKDROP_TILE: {
        rmgui_target_array_args_t a;
        rmgui_target_backdrop_tile_args_t p;
        memcpy(&a,c->data,sizeof a);
        if (s->payload && a.offset<=s->payload_bytes &&
            sizeof p<=s->payload_bytes-a.offset) {
            memcpy(&p,s->payload+a.offset,sizeof p);
            if (p.shape_resource==resource) return 1;
        }
        break;
    }
    case RMGUI_CMD_BLIT: case RMGUI_CMD_BLIT_SCALED: case RMGUI_CMD_BLIT_STRETCH:
    case RMGUI_CMD_BLIT_FILTERED: case RMGUI_CMD_BLIT_MASKED: case RMGUI_CMD_NINE:
    case RMGUI_CMD_TILE: case RMGUI_CMD_GLYPH: case RMGUI_CMD_LAYER:
    case RMGUI_CMD_COMPOSITE: case RMGUI_CMD_LAYER_SHADOW: case RMGUI_CMD_EMBOSS:
    case RMGUI_CMD_MASK_FILL: case RMGUI_CMD_CAPTURE: case RMGUI_CMD_NINE_SHADE:
    case RMGUI_CMD_TILE_SHADE:
        break;
    default: return 0;
    }
    return c->resource==resource;
}

static void status_finish(rmgui_replay_t *g, rmgui_replay_result_t result)
{
    const rmgui_draw_stream_t *s=g->status_stream;
    if (result!=RMGUI_REPLAY_OK && s && s->commands &&
        s->command_count<=s->command_capacity) {
        for (size_t i=0;i<s->command_count;++i) {
            if (!command_uses_resource(s,&s->commands[i],g->status_resource)) continue;
            status_command(g,s,i);
            break;
        }
    }
    g->status_stream=NULL;
    if (result==RMGUI_REPLAY_OK) status_command(g,NULL,0);
    g->status.result=result;
    g->status.instances=g->draw_count;
    g->status.resources=g->map_count;
    g->status.images=g->texture_count>2 ? g->texture_count-2 : 0;
    g->status.upload_bytes=g->upload_used;
}

static void release_stream(rmgui_draw_stream_t *s, unsigned depth)
{
    if (!s || depth == 32 || s->phase == 2) return;
    s->phase = 2;
    size_t n = s->resource_count < s->resource_capacity ? s->resource_count : s->resource_capacity;
    if (!s->resources) return;
    for (size_t i = 0; i < n; ++i) {
        rmgui_draw_resource_t *r = &s->resources[i];
        if (r->kind == RMGUI_RESOURCE_SUBSTREAM)
            release_stream((rmgui_draw_stream_t *)(void *)r->borrowed, depth + 1);
        memset(r, 0, sizeof *r);
    }
}

static void destroy_texture(replay_texture_t *t)
{
    if (t->attachment.id) sg_destroy_view(t->attachment);
    if (t->view.id) sg_destroy_view(t->view);
    if (t->image.id) sg_destroy_image(t->image);
    memset(t, 0, sizeof *t);
}

static void atlas_restore(rmgui_replay_t *g)
{
    if (!g->atlas_written) return;
    for (size_t i=0;i<g->upload_count;++i) {
        const replay_upload_t *u=&g->uploads[i];
        if (u->texture != 1) continue;
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data={g->rollback+u->offset,u->pitch*(size_t)u->height},
            .dst={.buffer=g->rollback_staging,.offset=u->offset} });
    }
    for (size_t i=0;i<g->upload_count;++i) {
        const replay_upload_t *u=&g->uploads[i];
        if (u->texture != 1) continue;
        sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
            .src={.buffer=g->rollback_staging,.offset=u->offset,.bytes_per_row=(int)u->pitch,
                .bytes_per_slice=(int)(u->pitch*(size_t)u->height)},
            .dst={.image=g->atlas.image,.x=u->x,.y=u->y},
            .size={.width=u->width,.height=u->height,.num_slices=1} });
    }
    g->atlas_written=0;
}

static rmgui_replay_result_t create_families(rmgui_replay_t *g)
{
    for (unsigned op=0;op<RMGUI_CMD_COUNT;++op) {
        const replay_op_hooks_t *hooks=rmgui__replay_op_table[op];
        if (!hooks) continue;
        unsigned first=0;
        while (first<op && rmgui__replay_op_table[first]!=hooks) ++first;
        if (first!=op) {
            g->family_state[op]=g->family_state[first];
            continue;
        }
        if (hooks->state_bytes) {
            g->family_state[op]=calloc(1,hooks->state_bytes);
            if (!g->family_state[op]) return RMGUI_REPLAY_BACKEND;
        }
        g->family_initialized[op]=1;
        if (hooks->create) {
            rmgui_replay_result_t result=hooks->create(g,g->family_state[op]);
            if (result!=RMGUI_REPLAY_OK) return result;
        }
    }
    return RMGUI_REPLAY_OK;
}

void rmgui_replay_cancel(rmgui_replay_t *g)
{
    if (!g || !outside()) return;
    for (unsigned op=0;op<RMGUI_CMD_COUNT;++op) {
        const replay_op_hooks_t *hooks=rmgui__replay_op_table[op];
        if (g->family_initialized[op] && hooks->cancel)
            hooks->cancel(g,g->family_state[op]);
    }
    atlas_restore(g);
    release_stream(g->stream, 0);
    g->stream = NULL;
    g->ready = 0;
    rmgui__replay_atlas_restore(g);
    g->draw_count = 0;
    g->texture_count = 2;
    g->upload_used = g->upload_count = g->glyph_upload_bytes = 0;
    g->layer_count = g->map_count = g->root_first = 0;
    g->pending_draws = g->pending_state_changes = 0;
    g->work_count = g->polygon_count = g->polygon_upload_bytes = 0;
    g->status_stream=NULL;
    g->image_upload_bytes = g->resident_hits = g->resident_misses = 0;
    for (size_t i=0;i<g->slot_count;++i) {
        g->slots[i].claim=0;
        g->slots[i].pending=NULL;
    }
}

void rmgui_replay_release(rmgui_replay_t *g)
{
    if (!g || !outside()) return;
    rmgui_replay_cancel(g);
    for (unsigned op=0;op<RMGUI_CMD_COUNT;++op) {
        const replay_op_hooks_t *hooks=rmgui__replay_op_table[op];
        if (!g->family_initialized[op]) continue;
        if (hooks->release) hooks->release(g,g->family_state[op]);
        free(g->family_state[op]);
    }
    for (size_t i=0;i<g->slot_count;++i) destroy_texture(&g->slots[i].texture);
    destroy_texture(&g->atlas);
    destroy_texture(&g->white);
    if (g->staging.id) sg_destroy_buffer(g->staging);
    if (g->rollback_staging.id) sg_destroy_buffer(g->rollback_staging);
    rmgui__replay_backend_destroy(g);
    free(g->uploads); free(g->layers); free(g->resource_map); free(g->upload);
    free(g->resident_glyphs); free(g->atlas_pixels); free(g->rollback);
    rmgui__replay_atlas_destroy(g);
    free(g->work); free(g->polygon_pixels);
    free(g->slots); free(g->shadow);
    free(g->glyphs); free(g->textures); free(g->vertices); free(g->draws); free(g);
}

static rmgui_replay_result_t make_texture(replay_texture_t *t, int attachment,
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
        if (t->count>SIZE_MAX/8/sizeof(replay_slot_t)-*slots ||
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
static rmgui_replay_result_t class_create(rmgui_replay_t *g, const pool_class_t *c,
    size_t *at, int channels, int attachment, size_t *shadow)
{
    for (size_t i=0;i<class_tiers(c);++i) {
        const rmgui_replay_pool_t *t=class_tier(c,i);
        for (size_t k=0;k<t->count;++k) {
            replay_slot_t *v=&g->slots[(*at)++];
            v->texture=(replay_texture_t){.width=t->width,.height=t->height,.channels=channels};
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

rmgui_replay_result_t rmgui_replay_create(rmgui_replay_t **out, const rmgui_replay_desc_t *d)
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
        d->glyphs > (size_t)INT_MAX / sizeof(replay_glyph_t) ||
        d->instances > (size_t)INT_MAX / sizeof(replay_draw_t) ||
        d->resources > (size_t)INT_MAX / sizeof(replay_texture_t) - 2 ||
        d->upload_bytes > INT_MAX) return RMGUI_REPLAY_ARGS;
    size_t images=d->image_resources ? d->image_resources : d->resources;
    if (images>d->resources ||
        images>(size_t)INT_MAX/sizeof(replay_texture_t)-2) return RMGUI_REPLAY_ARGS;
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
    rmgui_replay_t *g = calloc(1, sizeof *g);
    if (!g) return RMGUI_REPLAY_BACKEND;
    g->desc = *d;
    g->desc.image_pools = g->desc.mask_pools = g->desc.surface_pools = NULL;
    g->desc.image_pool_count = g->desc.mask_pool_count = g->desc.surface_pool_count = 0;
    g->status=(rmgui_replay_status_t){.result=RMGUI_REPLAY_ARGS,
        .opcode=RMGUI_CMD_COUNT,.command_index=SIZE_MAX};
    g->desc.image_resources=images;
    g->root_width=root_width; g->root_height=root_height;
    g->draws = calloc(d->instances, sizeof *g->draws);
    g->vertices = calloc(d->instances, sizeof *g->vertices);
    g->textures = calloc(images + 2, sizeof *g->textures);
    size_t slot_count=slots[0]+slots[1]+slots[2], shadow_bytes=4*texels[0]+texels[1];
    g->slots=calloc(slot_count ? slot_count : 1,sizeof *g->slots);
    g->shadow=shadow_bytes ? malloc(shadow_bytes) : NULL;
    if (g->slots) g->slot_count=slot_count;
    g->mask_first=slots[0]; g->surface_first=slots[0]+slots[1];
    g->glyphs = calloc(d->glyphs, sizeof *g->glyphs);
    g->upload = malloc(d->upload_bytes);
    g->resident_glyphs = calloc(d->glyphs,sizeof *g->resident_glyphs);
    g->atlas_index = rmgui__replay_atlas_create(d);
    g->atlas_pixels = calloc((size_t)d->atlas_width,(size_t)d->atlas_height);
    g->rollback = calloc(1,d->upload_bytes);
    g->resource_map = calloc(d->resources, sizeof *g->resource_map);
    g->layers = calloc(images, sizeof *g->layers);
    g->uploads = calloc(d->resources, sizeof *g->uploads);
    g->work = calloc(d->instances, sizeof *g->work);
    g->polygon_capacity = d->upload_bytes / sizeof(rmgui_draw_point_t) + 4 * d->instances;
    g->polygon_capacity = (g->polygon_capacity + 1023) / 1024 * 1024;
    if (g->polygon_capacity > (size_t)1 << 24) goto fail;
    g->polygon_pixels = calloc(g->polygon_capacity * 4, sizeof(float));
    if (!g->draws || !g->vertices || !g->textures || !g->glyphs || !g->upload ||
        !g->resource_map || !g->layers || !g->uploads || !g->resident_glyphs || !g->atlas_index ||
        !g->slots || (shadow_bytes && !g->shadow) ||
        !g->atlas_pixels || !g->rollback || !g->work || !g->polygon_pixels) goto fail;
    g->texture_count = 2;
    g->white = (replay_texture_t){ .width = 1, .height = 1, .channels = 4 };
    static const unsigned char white[4] = {255,255,255,255};
    if (make_texture(&g->white, 0, white, sizeof white) != RMGUI_REPLAY_OK) goto fail;
    g->atlas = (replay_texture_t){ .width = d->atlas_width, .height = d->atlas_height, .channels = 1 };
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
        sg_query_buffer_state(g->rollback_staging) != SG_RESOURCESTATE_VALID ||
        rmgui__replay_backend_create(g) != RMGUI_REPLAY_OK) goto fail;
    rmgui_replay_result_t result=create_families(g);
    if (result!=RMGUI_REPLAY_OK) {
        rmgui_replay_release(g);
        return result;
    }
    *out = g;
    return RMGUI_REPLAY_OK;
fail:
    rmgui_replay_release(g);
    return RMGUI_REPLAY_BACKEND;
}
static size_t grow_missing(const rmgui_replay_t *g,size_t first,size_t end,
    const rmgui_replay_pool_t *tier)
{
    size_t have=0;
    for (size_t i=first;i<end;++i)
        if (g->slots[i].texture.allocated_width==tier->width &&
            g->slots[i].texture.allocated_height==tier->height) ++have;
    return tier->count>have ? tier->count-have : 0;
}

static rmgui_replay_result_t grow_class_size(const rmgui_replay_t *g,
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

static rmgui_replay_result_t grow_class_create(rmgui_replay_t *next,
    const rmgui_replay_t *g,const pool_class_t *c,size_t first,size_t end,size_t at,
    int channels,int attachment)
{
    for (size_t i=0;i<c->count;++i) {
        const rmgui_replay_pool_t *t=&c->tiers[i];
        size_t count=grow_missing(g,first,end,t);
        for (size_t k=0;k<count;++k) {
            replay_texture_t *texture=&next->slots[at++].texture;
            *texture=(replay_texture_t){.width=t->width,.height=t->height,.channels=channels};
            if (make_texture(texture,attachment,NULL,0)!=RMGUI_REPLAY_OK)
                return RMGUI_REPLAY_BACKEND;
        }
    }
    return RMGUI_REPLAY_OK;
}

rmgui_replay_result_t rmgui_replay_grow(rmgui_replay_t *g,
    const rmgui_replay_grow_desc_t *d)
{
    if (!g || !d) return RMGUI_REPLAY_ARGS;
    if (!outside() || g->ready || g->stream ||
        (g->bound_once && g->bound_frame==sg_query_stats().prev_frame.frame_index))
        return RMGUI_REPLAY_STATE;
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
    int w=d->root_width>g->root_width ? d->root_width : g->root_width;
    int h=d->root_height>g->root_height ? d->root_height : g->root_height;
    if ((size_t)w>SIZE_MAX/8/(size_t)h) return RMGUI_REPLAY_ARGS;
    int limit=sg_query_limits().max_image_size_2d;
    if (w>limit || h>limit) return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    for (int c=0;c<3;++c)
        if (!class_fits(&classes[c],limit)) return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    int slots_changed=start[3]!=g->slot_count;
    int staging_changed=bytes!=g->desc.upload_bytes;
    int shadow_changed=added[0]!=0 || added[1]!=0;
    if (!slots_changed && !staging_changed && w==g->root_width && h==g->root_height)
        return RMGUI_REPLAY_OK;
    rmgui_replay_t next=*g;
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
                const replay_texture_t *t=&g->slots[i].texture;
                size_t n=(size_t)t->allocated_width*(size_t)t->allocated_height*
                    (size_t)t->allocated_channels;
                if (n>SIZE_MAX-shadow_bytes) {result=RMGUI_REPLAY_ARGS;goto fail;}
                shadow_bytes+=n;
            }
            next.shadow=malloc(shadow_bytes);
            if (!next.shadow) goto fail;
            size_t offset=0;
            for (size_t i=0;i<start[2];++i) {
                replay_slot_t *slot=&next.slots[i];
                const replay_texture_t *t=&slot->texture;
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
    const replay_op_hooks_t *destination=rmgui__replay_op_table[RMGUI_CMD_INVERT];
    if (destination && destination->grow_storage) {
        result=destination->grow_storage(g,w,h,bytes);
        if (result!=RMGUI_REPLAY_OK) goto fail;
    }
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
        g->desc.upload_bytes=bytes;
    }
    g->root_width=w;g->root_height=h;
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

static rmgui_replay_result_t validate(rmgui_replay_t *g, const rmgui_draw_stream_t *s,
    const rmgui_draw_stream_t **parents, unsigned depth)
{
    status_command(g,NULL,0);
    if (!s || depth == 32 || s->phase != 1 || s->status != RMGUI_TARGET_OK)
        return RMGUI_REPLAY_STATE;
    for (unsigned i = 0; i < depth; ++i) if (parents[i] == s) return RMGUI_REPLAY_INVALID;
    parents[depth] = s;
    if (s->command_count > s->command_capacity || s->payload_bytes > s->payload_capacity ||
        s->resource_count > s->resource_capacity ||
        (s->command_count && !s->commands) || (s->payload_bytes && !s->payload) ||
        (s->resource_count && !s->resources)) return RMGUI_REPLAY_INVALID;
    for (size_t i = 0; i < s->resource_count; ++i) {
        const rmgui_draw_resource_t *r = &s->resources[i];
        status_resource(g,s,i);
        if (r->width < 0 || r->height < 0 ||
            r->width > sg_query_limits().max_image_size_2d ||
            r->height > sg_query_limits().max_image_size_2d) return RMGUI_REPLAY_INVALID;
        if (r->kind == RMGUI_RESOURCE_SUBSTREAM) {
            const rmgui_draw_stream_t *child=r->borrowed;
            if (child && (child->width!=r->width || child->height!=r->height))
                return RMGUI_REPLAY_CHANGED;
            rmgui_replay_result_t v = validate(g,r->borrowed, parents, depth + 1);
            if (v != RMGUI_REPLAY_OK) return v;
            continue;
        }
        size_t channels = r->kind == RMGUI_RESOURCE_PINNED_RGBA ||
            r->kind == RMGUI_RESOURCE_SNAPSHOT_RGBA ||
            r->kind == RMGUI_RESOURCE_CAPTURE_RGBA ? 4 : 1;
        if ((r->height && (size_t)r->width > SIZE_MAX / (size_t)r->height / channels) ||
            r->bytes != (size_t)r->width * (size_t)r->height * channels)
            return RMGUI_REPLAY_INVALID;
        const unsigned char *bytes;
        switch (r->kind) {
        case RMGUI_RESOURCE_CAPTURE_RGBA: {
            const rmgui_fb_t *fb=r->borrowed;
            if (!fb || fb->width!=r->width || fb->height!=r->height ||
                (r->bytes && !fb->pixels)) return RMGUI_REPLAY_CHANGED;
            continue;
        }
        case RMGUI_RESOURCE_PINNED_RGBA: {
            const rmgui_fb_t *fb = r->borrowed;
            if (!fb || fb->width != r->width || fb->height != r->height || (r->bytes && !fb->pixels))
                return RMGUI_REPLAY_CHANGED;
            bytes = fb->pixels; break;
        }
        case RMGUI_RESOURCE_PINNED_MASK: {
            const rmgui_mask_t *m = r->borrowed;
            if (!m || m->width != r->width || m->height != r->height || (r->bytes && !m->coverage))
                return RMGUI_REPLAY_CHANGED;
            bytes = m->coverage; break;
        }
        case RMGUI_RESOURCE_SNAPSHOT_RGBA: case RMGUI_RESOURCE_GLYPH:
            if (r->offset > s->payload_bytes || r->bytes > s->payload_bytes - r->offset)
                return RMGUI_REPLAY_INVALID;
            if (r->kind == RMGUI_RESOURCE_GLYPH && (!r->identity || r->stride != r->width))
                return RMGUI_REPLAY_INVALID;
            continue;
        default: return RMGUI_REPLAY_INVALID;
        }
        if (rmgui__target_pinned_hash(bytes, r->bytes) != r->hash) return RMGUI_REPLAY_CHANGED;
    }
    status_command(g,NULL,0);
    return RMGUI_REPLAY_OK;
}

rmgui_replay_result_t rmgui__replay_stage(rmgui_replay_t *g, unsigned texture, int x, int y,
    int w, int h, int channels, const unsigned char *bytes)
{
    int expanded=channels==1 && g->textures[texture].allocated_channels==4;
    size_t pitch = (size_t)w * (size_t)(expanded ? 4 : channels);
    if (!sg_query_features().copy_buffer_to_image_relaxed_bytes_per_row)
        pitch = (pitch + 255) & ~(size_t)255;
    size_t at = (g->upload_used + 255) & ~(size_t)255;
    if (g->upload_count == g->desc.resources)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_RESOURCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    if (at > g->desc.upload_bytes || (size_t)h > (g->desc.upload_bytes - at) / pitch)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_UPLOAD,RMGUI_REPLAY_STORAGE_EXHAUSTED);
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
    g->uploads[g->upload_count++] = (replay_upload_t){at,pitch,texture,x,y,w,h};
    g->upload_used = at + n;
    return RMGUI_REPLAY_OK;
}

static uint64_t slot_area(const replay_slot_t *v)
{
    return (uint64_t)v->texture.allocated_width*(uint64_t)v->texture.allocated_height;
}

static int slot_free_fit(const replay_slot_t *v, int width, int height)
{
    return !v->claim && v->texture.allocated_width>=width && v->texture.allocated_height>=height;
}

/* Least area of a free slot in [first,end) holding width x height, else UINT64_MAX. */
static uint64_t least_area(const rmgui_replay_t *g, size_t first, size_t end,
    int width, int height)
{
    uint64_t least=UINT64_MAX;
    for (size_t i=first;i<end;++i)
        if (slot_free_fit(&g->slots[i],width,height) && slot_area(&g->slots[i])<least)
            least=slot_area(&g->slots[i]);
    return least;
}

/* First free least-area slot in [first,end) holding width x height, or NULL. */
static replay_slot_t *least_fit(rmgui_replay_t *g, size_t first, size_t end,
    int width, int height)
{
    uint64_t least=least_area(g,first,end,width,height);
    for (size_t i=first;i<end;++i)
        if (slot_free_fit(&g->slots[i],width,height) && slot_area(&g->slots[i])==least)
            return &g->slots[i];
    return NULL;
}

static int same_content(const replay_content_t *a, const replay_content_t *b)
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
static rmgui_replay_result_t bind_source(rmgui_replay_t *g, const rmgui_draw_stream_t *s,
    const rmgui_draw_resource_t *r, unsigned *out)
{
    replay_content_t key={r->hash,r->width,r->height,r->kind==RMGUI_RESOURCE_PINNED_MASK ? 1 : 4};
    const unsigned char *bytes=source_bytes(s,r);
    size_t first=0, end=g->mask_first;
    if (key.channels==1 && g->mask_first<g->surface_first) {
        first=g->mask_first; end=g->surface_first;
    }
    for (size_t i=first;i<end;++i) {
        const replay_slot_t *v=&g->slots[i];
        if (!v->claim) continue;
        if (v->pending ? same_content(&v->pending_content,&key) && same_bytes(v->pending,bytes,r->bytes) :
            same_content(&v->content,&key) && same_bytes(v->shadow,bytes,r->bytes)) {
            *out=v->claim;
            ++g->resident_hits;
            return RMGUI_REPLAY_OK;
        }
    }
    uint64_t least=least_area(g,first,end,key.width,key.height);
    replay_slot_t *slot=NULL;
    int resident=0;
    for (size_t i=first;i<end && !resident;++i) {
        replay_slot_t *v=&g->slots[i];
        if (!slot_free_fit(v,key.width,key.height) || slot_area(v)!=least) continue;
        resident=same_content(&v->content,&key) && same_bytes(v->shadow,bytes,r->bytes);
        if (resident || !slot ||
            (slot->content.channels && (!v->content.channels || v->used<slot->used))) slot=v;
    }
    if (!slot || g->texture_count == g->desc.image_resources + 2)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    unsigned id=(unsigned)g->texture_count++;
    replay_texture_t *tex=&g->textures[id];
    *tex=slot->texture;
    tex->width=key.width; tex->height=key.height; tex->channels=key.channels; tex->v_up=0;
    *out=id;
    slot->claim=id;
    slot->used=g->serial;
    if (resident) {
        ++g->resident_hits;
        return RMGUI_REPLAY_OK;
    }
    rmgui_replay_result_t result=rmgui__replay_stage(g,id,0,0,key.width,key.height,
        key.channels,bytes);
    if (result!=RMGUI_REPLAY_OK) return result;
    const replay_upload_t *upload=&g->uploads[g->upload_count-1];
    g->image_upload_bytes+=upload->pitch*(size_t)upload->height;
    slot->pending=bytes;
    slot->pending_content=key;
    ++g->resident_misses;
    return RMGUI_REPLAY_OK;
}

static int64_t floor_divide(int64_t a, int64_t b)
{
    int64_t q = a / b;
    return q - (a % b < 0);
}

static rmgui_replay_result_t encode_layer(rmgui_replay_t *g,
    const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c, unsigned texture)
{
    if (g->draw_count == g->desc.instances)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_INSTANCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    rmgui_target_array_args_t a;
    rmgui_target_layer_args_t args;
    memcpy(&a,c->data,sizeof a); memcpy(&args,s->payload+a.offset,sizeof args);
    const rmgui_layer_transform_t *t = &args.transform;
    int64_t cosine = rmgui_motion_sine((int32_t)(((uint32_t)t->rotation_turns_q16 + 16384u) & 65535u));
    int64_t sine = rmgui_motion_sine((int32_t)((uint32_t)t->rotation_turns_q16 & 65535u));
    int64_t ix = INT64_C(4294967296) / t->scale_x_q16;
    int64_t iy = INT64_C(4294967296) / t->scale_y_q16;
    float m00 = (float)floor_divide(cosine * ix,65536) / 65536.0f;
    float m01 = (float)floor_divide(sine * ix,65536) / 65536.0f;
    float m10 = (float)-floor_divide(sine * iy,65536) / 65536.0f;
    float m11 = (float)floor_divide(cosine * iy,65536) / 65536.0f;
    double sx = (double)c->rect.w * 0.5 + (double)t->pivot_x_q16 / 65536.0;
    double sy = (double)c->rect.h * 0.5 + (double)t->pivot_y_q16 / 65536.0;
    double dx = (double)c->rect.x + sx + (double)t->offset_x_q16 / 65536.0;
    double dy = (double)c->rect.y + sy + (double)t->offset_y_q16 / 65536.0;
    rmgui_rect_t bounds = rmgui_layer_bounds(c->rect,t,NULL,100);
    rmgui_rect_t clip=rmgui_rect_intersect(c->clip,g->damage);
    clip=rmgui_rect_intersect(clip,(rmgui_rect_t){0,0,g->width,g->height});
    rmgui_rect_t visible=rmgui_rect_intersect(clip,bounds);
    if (visible.w<=0 || visible.h<=0) return RMGUI_REPLAY_OK;
    replay_draw_t *d = &g->draws[g->draw_count++];
    memset(d,0,sizeof *d);
    d->vertex.rect[0]=(float)bounds.x; d->vertex.rect[1]=(float)bounds.y;
    d->vertex.rect[2]=(float)bounds.w; d->vertex.rect[3]=(float)bounds.h;
    for (int i=0;i<4;++i) d->vertex.color[i]=(float)t->opacity/255.0f;
    d->vertex.uv[2]=(float)c->rect.w; d->vertex.uv[3]=(float)c->rect.h;
    d->vertex.p0[0]=m00; d->vertex.p0[1]=m01; d->vertex.p0[2]=m10; d->vertex.p0[3]=m11;
    d->vertex.p1[0]=sx-m00*dx-m01*dy; d->vertex.p1[1]=sy-m10*dx-m11*dy;
    d->vertex.p1[2]=(float)c->rect.w; d->vertex.p1[3]=(float)c->rect.h;
    d->clip=clip; d->texture=texture; d->mask=UINT_MAX;
    d->blend=REPLAY_PREMULTIPLIED; d->kind=REPLAY_LAYER;
    d->linear=t->filter == RMGUI_LAYER_FILTER_BILINEAR;
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t preflight_hooks(rmgui_replay_t *g,
    const rmgui_draw_stream_t *s, unsigned depth)
{
    status_command(g,NULL,0);
    if (depth == RMGUI_TARGET_LAYER_DEPTH_MAX) return RMGUI_REPLAY_INVALID;
    if (!s || s->phase!=1 || s->status!=RMGUI_TARGET_OK) return RMGUI_REPLAY_STATE;
    if (s->command_count>s->command_capacity || s->resource_count>s->resource_capacity ||
        (s->command_count && !s->commands) || (s->resource_count && !s->resources))
        return RMGUI_REPLAY_INVALID;
    for (size_t i = 0; i < s->command_count; ++i) {
        unsigned op = s->commands[i].op;
        status_command(g,s,i);
        if (op >= RMGUI_CMD_COUNT) return RMGUI_REPLAY_INVALID;
        if (!rmgui__replay_op_table[op] || !rmgui__replay_op_table[op]->encode) {
            g->refused_operation = rmgui__replay_op_names[op];
            return RMGUI_REPLAY_REFUSED;
        }
        if (op==RMGUI_CMD_CAPTURE && !g->desc.readback) {
            const rmgui_draw_command_t *c=&s->commands[i];
            if (c->resource>=s->resource_count) return RMGUI_REPLAY_INVALID;
            const void *fb=s->resources[c->resource].borrowed;
            size_t j=0;
            while (j<g->frame.gpu_only_capture_count && g->frame.gpu_only_captures[j]!=fb) ++j;
            if (j==g->frame.gpu_only_capture_count) {
                g->refused_operation=rmgui__replay_op_names[op];
                return RMGUI_REPLAY_REFUSED;
            }
        }
        const replay_op_hooks_t *hooks=rmgui__replay_op_table[op];
        if ((hooks->flags & REPLAY_OP_DESTINATION_SNAPSHOT) ||
            ((hooks->flags & REPLAY_OP_EXACT_BLEND) && g->frame.exact_blend)) {
            if ((g->destination_hooks &&
                (g->destination_hooks->prepare_root!=hooks->prepare_root ||
                 g->destination_hooks->consume_root!=hooks->consume_root)) ||
                !hooks->prepare_root || !hooks->consume_root) {
                g->refused_operation=rmgui__replay_op_names[op];
                return RMGUI_REPLAY_REFUSED;
            }
            g->destination_hooks=hooks;
            if (!g->frame.initial.id && !g->frame.transparent_initial) {
                g->refused_operation=rmgui__replay_op_names[op];
                return RMGUI_REPLAY_REFUSED;
            }
        }
    }
    status_command(g,NULL,0);
    for (size_t i = 0; i < s->resource_count; ++i) {
        if (s->resources[i].kind != RMGUI_RESOURCE_SUBSTREAM) continue;
        rmgui_replay_result_t r = preflight_hooks(g,s->resources[i].borrowed,depth+1);
        if (r != RMGUI_REPLAY_OK) return r;
    }
    status_command(g,NULL,0);
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t core_encode(rmgui_replay_t *g,
    const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c, const unsigned *map)
{
    return c->op == RMGUI_CMD_LAYER ? encode_layer(g,s,c,map[c->resource]) :
        rmgui__replay_encode(g,s,c,map);
}

const replay_op_hooks_t rmgui__replay_core_hooks = { .encode = core_encode };

static rmgui_replay_result_t encode_stream(rmgui_replay_t *g,
    const rmgui_draw_stream_t *s, size_t *first, unsigned depth)
{
    if (depth == 32) return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    if (s->resource_count > g->desc.resources - g->map_count) {
        status_resource(g,s,g->desc.resources-g->map_count);
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_RESOURCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    }
    unsigned *map = g->resource_map + g->map_count;
    g->map_count += s->resource_count;
    for (size_t i=0;i<s->resource_count;++i) {
        const rmgui_draw_resource_t *r=&s->resources[i];
        status_resource(g,s,i);
        rmgui_replay_result_t result;
        if (r->kind != RMGUI_RESOURCE_SUBSTREAM && !r->bytes) {
            map[i] = r->kind == RMGUI_RESOURCE_GLYPH ? 0x80000000u : 0u;
            continue;
        }
        if (r->kind == RMGUI_RESOURCE_GLYPH) {
            result=rmgui__replay_atlas_glyph(g,s,r,&map[i]);
            if (result != RMGUI_REPLAY_OK) return result;
            continue;
        }
        if (r->kind==RMGUI_RESOURCE_SUBSTREAM) {
            int surface=0;
            for (size_t j=0;j<s->command_count;++j) {
                const rmgui_draw_command_t *c=&s->commands[j];
                if (c->resource==i && (c->op==RMGUI_CMD_LAYER || c->op==RMGUI_CMD_COMPOSITE ||
                    (c->op==RMGUI_CMD_LAYER_SHADOW && !(c->flags&1u)))) surface=1;
            }
            if (!surface) { map[i]=0; continue; }
        }
        const rmgui_replay_external_t *external=NULL;
        if (r->kind==RMGUI_RESOURCE_PINNED_RGBA) {
            for (size_t j=0;j<g->frame.external_resource_count;++j)
                if (g->frame.external_resources[j].source==r->borrowed)
                    external=&g->frame.external_resources[j];
        }
        if (!external && r->kind!=RMGUI_RESOURCE_SUBSTREAM &&
            r->kind!=RMGUI_RESOURCE_CAPTURE_RGBA) {
            result=bind_source(g,s,r,&map[i]);
            if (result != RMGUI_REPLAY_OK) return result;
            continue;
        }
        if (g->texture_count == g->desc.image_resources + 2)
            return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
        unsigned id=(unsigned)g->texture_count;
        replay_texture_t *tex=&g->textures[id];
        if (external) {
            ++g->texture_count;
            map[i]=id;
            *tex=(replay_texture_t){.image=external->image,.view=external->view,
                .width=r->width,.height=r->height,.channels=4,.v_up=external->v_up,
                .allocated_width=r->width,.allocated_height=r->height,.allocated_channels=4};
            continue;
        }
        replay_slot_t *slot=least_fit(g,g->surface_first,g->slot_count,r->width,r->height);
        if (!slot || (g->destination_hooks && r->kind==RMGUI_RESOURCE_SUBSTREAM &&
            (r->width>g->root_width || r->height>g->root_height)))
            return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
        ++g->texture_count;
        map[i]=id;
        slot->claim=id;
        slot->used=g->serial;
        *tex=slot->texture;
        tex->width = r->width; tex->height = r->height; tex->channels = 4;
        tex->v_up=!sg_query_features().origin_top_left;
        if (r->kind==RMGUI_RESOURCE_CAPTURE_RGBA) continue;
        size_t begin;
        int parent_width=g->width, parent_height=g->height;
        rmgui_rect_t parent_damage=g->damage;
        g->damage=(rmgui_rect_t){0,0,r->width,r->height};
        g->width=r->width; g->height=r->height;
        result=encode_stream(g,r->borrowed,&begin,depth+1);
        g->width=parent_width; g->height=parent_height;
        g->damage=parent_damage;
        if (result != RMGUI_REPLAY_OK) return result;
        status_resource(g,s,i);
        if (g->layer_count == g->desc.image_resources)
            return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
        g->layers[g->layer_count++]=(replay_layer_t){begin,g->draw_count-begin,id};
    }
    *first=g->draw_count;
    for (size_t i=0;i<s->command_count;++i) {
        const rmgui_draw_command_t *c=&s->commands[i];
        status_command(g,s,i);
        size_t begin = g->draw_count;
        const replay_op_hooks_t *hooks = rmgui__replay_op_table[c->op];
        if (hooks->prepare && g->work_count==g->desc.instances)
            return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_INSTANCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
        rmgui_rect_t damage=g->damage;
        g->damage=rmgui_rect_intersect(damage,c->clip);
        rmgui_replay_result_t result = hooks->preflight ?
            hooks->preflight(g,s,c,map) : RMGUI_REPLAY_OK;
        if (result == RMGUI_REPLAY_OK)
            result = hooks->encode(g,s,c,map);
        g->damage=damage;
        if (result != RMGUI_REPLAY_OK) {
            if (result == RMGUI_REPLAY_REFUSED && !g->refused_operation)
                g->refused_operation = rmgui__replay_op_names[c->op];
            return result;
        }
        for (size_t j = begin; j < g->draw_count; ++j) {
            g->draws[j].hooks = hooks;
            g->draws[j].opcode=c->op;
            g->draws[j].command_index=i;
        }
        if (hooks->prepare) g->work[g->work_count++] = (replay_work_t){s,c,map};
    }
    status_command(g,NULL,0);
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t upload_prepared(rmgui_replay_t *g)
{
    for (size_t i=0;i<g->upload_count;++i) {
        const replay_upload_t *u=&g->uploads[i];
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
    if (g->upload_used) {
        g->bound_once=1;
        g->bound_frame=sg_query_stats().prev_frame.frame_index;
    }
    for (size_t i=0;i<g->upload_count;++i) {
        replay_upload_t *u=&g->uploads[i];
        sg_copy_buffer_to_image(&(sg_copy_buffer_to_image_desc){
            .src={.buffer=g->staging,.offset=u->offset,.bytes_per_row=(int)u->pitch,
                .bytes_per_slice=(int)(u->pitch*(size_t)u->height)},
            .dst={.image=g->textures[u->texture].image,.x=u->x,.y=u->y},
            .size={.width=u->width,.height=u->height,.num_slices=1} });
    }
    for (size_t i=0;i<g->surface_first;++i) {
        replay_slot_t *v=&g->slots[i];
        if (!v->pending) continue;
        memcpy(v->shadow,v->pending,(size_t)v->pending_content.width*
            (size_t)v->pending_content.height*(size_t)v->pending_content.channels);
        v->content=v->pending_content;
        v->pending=NULL;
    }
    rmgui_replay_result_t r=rmgui__replay_backend_upload(g);
    if (r != RMGUI_REPLAY_OK) return r;
    if (g->draw_count) {
        g->bound_once=1;
        g->bound_frame=sg_query_stats().prev_frame.frame_index;
    }
    for (size_t i=0;i<g->work_count;++i) {
        const replay_work_t *w=&g->work[i];
        const replay_op_hooks_t *hooks=rmgui__replay_op_table[w->command->op];
        if (!hooks->prepare) continue;
        status_command(g,w->stream,(size_t)(w->command-w->stream->commands));
        r=hooks->prepare(g,w->stream,w->command,w->map);
        if (r != RMGUI_REPLAY_OK) return r;
    }
    status_command(g,NULL,0);
    for (size_t i=0;i<g->layer_count;++i) {
        replay_layer_t *l=&g->layers[i];
        replay_texture_t *t=&g->textures[l->texture];
        sg_begin_pass(&(sg_pass){.attachments.colors[0]=t->attachment,
            .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.store_action=SG_STOREACTION_STORE,
                .clear_value={0,0,0,0}}});
        rmgui__replay_backend_draw(g,l->first,l->count,t->width,t->height);
        sg_end_pass();
    }
    if (g->layer_count) {
        g->bound_once=1;
        g->bound_frame=sg_query_stats().prev_frame.frame_index;
    }
    return RMGUI_REPLAY_OK;
}

static int external_matches(const rmgui_replay_t *g,const rmgui_draw_stream_t *s,
    const rmgui_replay_external_t *e,size_t *cursor,int encoded,unsigned depth)
{
    if (!s || depth==32) return -1;
    size_t base=*cursor;
    if (encoded && (base>g->map_count || s->resource_count>g->map_count-base)) return -1;
    *cursor+=s->resource_count;
    int found=0;
    for (size_t i=0;i<s->resource_count;++i) {
        const rmgui_draw_resource_t *r=&s->resources[i];
        if (r->kind==RMGUI_RESOURCE_SUBSTREAM) {
            if (encoded && !g->resource_map[base+i]) continue;
            int child=external_matches(g,r->borrowed,e,cursor,encoded,depth+1);
            if (child<0) return -1;
            found|=child;
        } else if (r->kind==RMGUI_RESOURCE_PINNED_RGBA && r->borrowed==e->source) {
            const rmgui_fb_t *fb=r->borrowed;
            if (r->width!=e->width || r->height!=e->height ||
                fb->width!=e->width || fb->height!=e->height || !fb->pixels) return -1;
            if (encoded) {
                unsigned id=g->resource_map[base+i];
                if (id<2 || id>=g->texture_count) return -1;
                const replay_texture_t *t=&g->textures[id];
                if (t->image.id!=e->image.id || t->view.id!=e->view.id ||
                    t->v_up!=e->v_up) return -1;
            }
            found=1;
        }
    }
    return found;
}

static int status_source(rmgui_replay_t *g, const rmgui_draw_stream_t *s,
    const rmgui_fb_t *source, unsigned depth)
{
    if (!s || depth==32) return 0;
    for (size_t i=0;i<s->resource_count;++i) {
        const rmgui_draw_resource_t *r=&s->resources[i];
        if (r->kind==RMGUI_RESOURCE_PINNED_RGBA && r->borrowed==source) {
            status_resource(g,s,i);
            return 1;
        }
        if (r->kind==RMGUI_RESOURCE_SUBSTREAM &&
            status_source(g,r->borrowed,source,depth+1)) return 1;
    }
    return 0;
}

static rmgui_replay_result_t external_invalid(rmgui_replay_t *g,
    const rmgui_replay_external_t *e)
{
    if (!g->ready) {
        status_command(g,NULL,0);
        if (e->source) (void)status_source(g,g->stream,e->source,0);
    }
    return RMGUI_REPLAY_INVALID;
}

static rmgui_replay_result_t validate_external(rmgui_replay_t *g,int encoded)
{
    for (size_t i=0;i<g->frame.external_resource_count;++i) {
        const rmgui_replay_external_t *e=&g->frame.external_resources[i];
        if (!e->source || e->width<=0 || e->height<=0 ||
            sg_query_image_state(e->image)!=SG_RESOURCESTATE_VALID ||
            sg_query_view_state(e->view)!=SG_RESOURCESTATE_VALID)
            return external_invalid(g,e);
        sg_image_desc image=sg_query_image_desc(e->image);
        sg_view_desc view=sg_query_view_desc(e->view);
        if (image.width!=e->width || image.height!=e->height ||
            image.pixel_format!=SG_PIXELFORMAT_RGBA8 || image.sample_count!=1 ||
            image.type!=SG_IMAGETYPE_2D || image.num_slices!=1 ||
            view.texture.image.id!=e->image.id || view.texture.mip_levels.base!=0 ||
            view.texture.mip_levels.count!=1 || view.texture.slices.base!=0 ||
            view.texture.slices.count!=1) return external_invalid(g,e);
        for (size_t j=0;j<i;++j)
            if (g->frame.external_resources[j].source==e->source) return external_invalid(g,e);
        size_t cursor=0;
        if (external_matches(g,g->stream,e,&cursor,encoded,0)!=1)
            return external_invalid(g,e);
    }
    return RMGUI_REPLAY_OK;
}

rmgui_replay_result_t rmgui_replay_prepare(rmgui_replay_t *g,
    rmgui_draw_stream_t *s, const rmgui_replay_prepare_desc_t *frame)
{
    if (g) {
        g->status=(rmgui_replay_status_t){.result=RMGUI_REPLAY_ARGS,
            .opcode=RMGUI_CMD_COUNT,.command_index=SIZE_MAX};
        g->status_stream=NULL;
        g->refused_operation=NULL;
    }
    if (!g || !s || !frame || frame->width<=0 || frame->height<=0 ||
        frame->gpu_only_capture_count>g->desc.resources ||
        (frame->gpu_only_capture_count && !frame->gpu_only_captures) ||
        frame->external_resource_count>g->desc.resources ||
        (frame->external_resource_count && !frame->external_resources))
        return RMGUI_REPLAY_ARGS;
    int width=frame->width, height=frame->height;
    if (!outside() || g->ready) {
        g->status.result=RMGUI_REPLAY_STATE;
        return RMGUI_REPLAY_STATE;
    }
    if (g->bound_once && g->bound_frame == sg_query_stats().prev_frame.frame_index) {
        release_stream(s,0);
        g->status.result=RMGUI_REPLAY_STATE;
        return RMGUI_REPLAY_STATE;
    }
    rmgui_replay_cancel(g);
    ++g->serial;
    g->frame=*frame;
    g->destination_hooks=NULL;
    g->stream=s; g->width=width; g->height=height;
    g->damage=frame->damage ? *frame->damage : (rmgui_rect_t){0,0,width,height};
    status_command(g,NULL,0);
    const rmgui_draw_stream_t *parents[32];
    rmgui_replay_result_t r=preflight_hooks(g,s,0);
    if (r==RMGUI_REPLAY_OK) r=validate(g,s,parents,0);
    if (r==RMGUI_REPLAY_OK && (s->width != width || s->height != height))
        r=RMGUI_REPLAY_INVALID;
    if (r==RMGUI_REPLAY_OK && !rmgui__target_replay_valid(s)) r=RMGUI_REPLAY_INVALID;
    if (r==RMGUI_REPLAY_OK) r=validate_external(g,0);
    if (r==RMGUI_REPLAY_OK && g->destination_hooks) {
        if (width>g->root_width || height>g->root_height)
            r=rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
        if (r==RMGUI_REPLAY_OK && frame->initial.id) {
            sg_image_desc initial=sg_query_image_desc(frame->initial);
            sg_view_desc view=sg_query_view_desc(frame->initial_view);
            if (sg_query_image_state(frame->initial)!=SG_RESOURCESTATE_VALID ||
                initial.width!=width || initial.height!=height ||
                initial.pixel_format!=SG_PIXELFORMAT_RGBA8 || initial.sample_count!=1 ||
                sg_query_view_state(frame->initial_view)!=SG_RESOURCESTATE_VALID ||
                initial.type!=SG_IMAGETYPE_2D || initial.num_slices!=1 ||
                view.texture.image.id!=frame->initial.id ||
                view.texture.mip_levels.base!=0 || view.texture.slices.base!=0 ||
                view.texture.slices.count!=1)
                r=RMGUI_REPLAY_INVALID;
        }
    }
    if (r==RMGUI_REPLAY_OK) {
        rmgui_rect_t damage=g->damage;
        if (g->destination_hooks) g->damage=(rmgui_rect_t){0,0,width,height};
        rmgui__replay_atlas_pin(g,s);
        r=encode_stream(g,s,&g->root_first,0);
        g->damage=damage;
    }
    if (r==RMGUI_REPLAY_OK) r=validate_external(g,1);
    if (r==RMGUI_REPLAY_OK) r=upload_prepared(g);
    if (r==RMGUI_REPLAY_OK && g->destination_hooks)
        r=g->destination_hooks->prepare_root(g);
    status_finish(g,r);
    if (r!=RMGUI_REPLAY_OK) { rmgui_replay_cancel(g); return r; }
    g->bound_frame=sg_query_stats().prev_frame.frame_index;
    g->ready=1;
    return RMGUI_REPLAY_OK;
}

static void atlas_commit(rmgui_replay_t *g)
{
    for (size_t i=0;i<g->upload_count;++i) {
        const replay_upload_t *u=&g->uploads[i];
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
    rmgui__replay_atlas_commit(g);
    g->atlas_written=0;
}

rmgui_replay_result_t rmgui_replay_consume(rmgui_replay_t *g)
{
    if (!g || !g->ready || !sg_isvalid() || sg_query_pass_state()!=SG_PASSSTATE_RENDER)
        return RMGUI_REPLAY_STATE;
    if (g->bound_frame!=sg_query_stats().prev_frame.frame_index)
        return RMGUI_REPLAY_STATE;
    rmgui_replay_result_t external=validate_external(g,1);
    if (external!=RMGUI_REPLAY_OK) return external;
    if (g->destination_hooks) g->destination_hooks->consume_root(g);
    else rmgui__replay_backend_draw(g,g->root_first,g->draw_count-g->root_first,g->width,g->height);
    atlas_commit(g);
    g->stats.instances=g->draw_count;
    g->stats.upload_bytes=g->upload_used+g->draw_count*sizeof(replay_vertex_t)+g->polygon_upload_bytes;
    g->stats.resources=g->map_count; g->stats.glyph_upload_bytes=g->glyph_upload_bytes;
    g->stats.image_upload_bytes=g->image_upload_bytes;
    g->stats.resident_hits=g->resident_hits; g->stats.resident_misses=g->resident_misses;
    g->stats.draws+=g->pending_draws;
    g->stats.state_changes+=g->pending_state_changes;
    ++g->stats.submissions;
    g->bound_once=1; g->bound_frame=sg_query_stats().prev_frame.frame_index;
    release_stream(g->stream,0); g->stream=NULL; g->ready=0;
    return RMGUI_REPLAY_OK;
}

rmgui_replay_stats_t rmgui_replay_stats(const rmgui_replay_t *g)
{
    return g ? g->stats : (rmgui_replay_stats_t){0};
}

rmgui_replay_status_t rmgui_replay_status(const rmgui_replay_t *g)
{
    return g ? g->status : (rmgui_replay_status_t){.result=RMGUI_REPLAY_ARGS,
        .opcode=RMGUI_CMD_COUNT,.command_index=SIZE_MAX};
}

const char *rmgui_replay_refused_operation(const rmgui_replay_t *g)
{
    return g ? g->refused_operation : NULL;
}
