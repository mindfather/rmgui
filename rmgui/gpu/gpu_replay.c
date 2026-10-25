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
    if (g->store->capacity!=RMGUI_REPLAY_CAPACITY_NONE) g->status.capacity=g->store->capacity;
    g->status.result=result;
    g->status.instances=g->draw_count;
    g->status.resources=g->map_count;
    g->status.images=g->store->texture_count>2 ? g->store->texture_count-2 : 0;
    g->status.upload_bytes=g->store->upload_used;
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
    rmgui__gpu_store_cancel(g->store);
    release_stream(g->stream, 0);
    g->stream = NULL;
    g->ready = 0;
    g->draw_count = 0;
    g->layer_count = g->map_count = g->root_first = 0;
    g->pending_draws = g->pending_state_changes = 0;
    g->work_count = g->polygon_count = g->polygon_upload_bytes = 0;
    g->status_stream=NULL;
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
    rmgui__gpu_store_release(g->store);
    rmgui__replay_backend_destroy(g);
    free(g->layers); free(g->resource_map);
    free(g->work); free(g->polygon_pixels);
    free(g->vertices); free(g->draws); free(g);
}

rmgui_replay_result_t rmgui_replay_create(rmgui_replay_t **out, const rmgui_replay_desc_t *d)
{
    if (!out || !d || !d->instances ||
        d->instances>(size_t)INT_MAX/sizeof(replay_draw_t)) return RMGUI_REPLAY_ARGS;
    rmgui__gpu_store_t *store=NULL;
    rmgui_replay_result_t result=rmgui__gpu_store_create(&store,d);
    if (result!=RMGUI_REPLAY_OK) return result;
    rmgui_replay_t *g=calloc(1,sizeof *g);
    if (!g) {rmgui__gpu_store_release(store);return RMGUI_REPLAY_BACKEND;}
    g->store=store;
    g->desc=store->desc;
    g->root_width=d->root_width ? d->root_width : d->resource_width;
    g->root_height=d->root_height ? d->root_height : d->resource_height;
    g->status=(rmgui_replay_status_t){.result=RMGUI_REPLAY_ARGS,
        .opcode=RMGUI_CMD_COUNT,.command_index=SIZE_MAX};
    g->draws=calloc(d->instances,sizeof *g->draws);
    g->vertices=calloc(d->instances,sizeof *g->vertices);
    g->resource_map=calloc(d->resources,sizeof *g->resource_map);
    g->layers=calloc(g->desc.image_resources,sizeof *g->layers);
    g->work=calloc(d->instances,sizeof *g->work);
    g->polygon_capacity=d->upload_bytes/sizeof(rmgui_draw_point_t)+4*d->instances;
    g->polygon_capacity=(g->polygon_capacity+1023)/1024*1024;
    if (g->polygon_capacity>(size_t)1<<24) goto fail;
    g->polygon_pixels=calloc(g->polygon_capacity*4,sizeof(float));
    if (!g->draws || !g->vertices || !g->resource_map || !g->layers ||
        !g->work || !g->polygon_pixels ||
        rmgui__replay_backend_create(g)!=RMGUI_REPLAY_OK) goto fail;
    result=create_families(g);
    if (result!=RMGUI_REPLAY_OK) {rmgui_replay_release(g);return result;}
    *out=g;
    return RMGUI_REPLAY_OK;
fail:
    rmgui_replay_release(g);
    return RMGUI_REPLAY_BACKEND;
}

rmgui_replay_result_t rmgui_replay_grow(rmgui_replay_t *g,
    const rmgui_replay_grow_desc_t *d)
{
    if (!g || !d) return RMGUI_REPLAY_ARGS;
    if (!outside() || g->ready || g->stream ||
        (g->bound_once && g->bound_frame==sg_query_stats().prev_frame.frame_index))
        return RMGUI_REPLAY_STATE;
    if (d->root_width<0 || d->root_height<0) return RMGUI_REPLAY_ARGS;
    int w=d->root_width>g->root_width ? d->root_width : g->root_width;
    int h=d->root_height>g->root_height ? d->root_height : g->root_height;
    if ((size_t)w>SIZE_MAX/8/(size_t)h) return RMGUI_REPLAY_ARGS;
    int limit=sg_query_limits().max_image_size_2d;
    if (w>limit || h>limit) return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    rmgui__gpu_store_growth_t growth;
    rmgui_replay_result_t result=rmgui__gpu_store_grow_prepare(g->store,d,&growth);
    if (result!=RMGUI_REPLAY_OK) return result;
    size_t bytes=d->upload_bytes>g->desc.upload_bytes ? d->upload_bytes : g->desc.upload_bytes;
    const replay_op_hooks_t *destination=rmgui__replay_op_table[RMGUI_CMD_INVERT];
    if (destination && destination->grow_storage)
        result=destination->grow_storage(g,w,h,bytes);
    rmgui__gpu_store_grow_finish(g->store,&growth,result==RMGUI_REPLAY_OK);
    if (result!=RMGUI_REPLAY_OK) return result;
    g->desc.upload_bytes=bytes;
    g->root_width=w;g->root_height=h;
    return RMGUI_REPLAY_OK;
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
            result=rmgui__gpu_store_glyph(g->store,s,r,&map[i]);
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
        if (!external && g->destination_hooks && r->kind==RMGUI_RESOURCE_SUBSTREAM &&
            (r->width>g->root_width || r->height>g->root_height))
            return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_IMAGES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
        if (external) {
            rmgui_native_external_t binding={*external,RMGUI_NATIVE_STRAIGHT_RGBA};
            result=rmgui__gpu_store_external(g->store,&binding,&map[i]);
        } else result=rmgui__gpu_store_bind(g->store,s,r,&map[i]);
        if (result!=RMGUI_REPLAY_OK) return result;
        unsigned id=map[i];
        if (r->kind!=RMGUI_RESOURCE_SUBSTREAM) continue;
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
    rmgui_replay_result_t r=rmgui__gpu_store_upload(g->store);
    if (g->store->upload_used) {
        g->bound_once=1;
        g->bound_frame=sg_query_stats().prev_frame.frame_index;
    }
    if (r!=RMGUI_REPLAY_OK) return r;
    r=rmgui__replay_backend_upload(g);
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
        rmgui__gpu_texture_t *t=&g->store->textures[l->texture];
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
                if (id<2 || id>=g->store->texture_count) return -1;
                const rmgui__gpu_texture_t *t=&g->store->textures[id];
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
    rmgui__gpu_store_begin(g->store);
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
        rmgui__gpu_store_pin(g->store,s);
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
    rmgui__gpu_store_commit(g->store);
    g->stats.instances=g->draw_count;
    g->stats.upload_bytes=g->store->upload_used+g->draw_count*sizeof(replay_vertex_t)+g->polygon_upload_bytes;
    g->stats.resources=g->map_count; g->stats.glyph_upload_bytes=g->store->glyph_upload_bytes;
    g->stats.image_upload_bytes=g->store->image_upload_bytes;
    g->stats.resident_hits=g->store->resident_hits; g->stats.resident_misses=g->store->resident_misses;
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
