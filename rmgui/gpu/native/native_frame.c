#include "native_frame.h"
#include "native_effects.h"
#include "native_blur.h"
#include "native_solid.h"
#include "target_hsv.h"
#include <string.h>

static int64_t maximum(int64_t a, int64_t b) { return a>b ? a : b; }
static int64_t minimum(int64_t a, int64_t b) { return a<b ? a : b; }

static int solid_box(const rmgui__native_context_t *c, int64_t box[4], int64_t clip[4])
{
    const rmgui_draw_command_t *cmd=c->command;
    box[0]=cmd->rect.x; box[1]=cmd->rect.y;
    box[2]=cmd->rect.w; box[3]=cmd->rect.h;
    if (cmd->op==RMGUI_CMD_PIXEL) box[2]=box[3]=1;
    if (cmd->op==RMGUI_CMD_HLINE) box[3]=1;
    if (cmd->op==RMGUI_CMD_VLINE) { box[3]=box[2]; box[2]=1; }
    clip[0]=maximum(cmd->clip.x,0); clip[1]=maximum(cmd->clip.y,0);
    clip[2]=minimum((int64_t)cmd->clip.x+cmd->clip.w,c->width);
    clip[3]=minimum((int64_t)cmd->clip.y+cmd->clip.h,c->height);
    return box[2]>0 && box[3]>0 && clip[2]>clip[0] && clip[3]>clip[1] &&
        minimum(box[0]+box[2],clip[2])>maximum(box[0],clip[0]) &&
        minimum(box[1]+box[3],clip[3])>maximum(box[1],clip[1]) &&
        !rmgui__native_outside(c,maximum(box[0],clip[0]),maximum(box[1],clip[1]),
            minimum(box[0]+box[2],clip[2]),minimum(box[1]+box[3],clip[3]));
}

static rmgui_native_result_t solid(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    int hsv=cmd->op==RMGUI_CMD_RECT && cmd->flags==RMGUI__RECT_HSV;
    int smooth=cmd->op==RMGUI_CMD_ROUNDED && cmd->flags==RMGUI_ANTIALIAS_ON;
    int aliased=cmd->op==RMGUI_CMD_ROUNDED && cmd->flags==RMGUI_ANTIALIAS_OFF;
    if (cmd->flags && !hsv && !aliased) return RMGUI_NATIVE_REFUSED;
    int64_t box[4],clip[4];
    if (!solid_box(c,box,clip)) {
        if (!c->writer->counting) ++c->native->pending_stats.culled_commands;
        return RMGUI_NATIVE_OK;
    }
    uint32_t offset[2],extent;
    if (hsv) {
        /* Rasterize the clipped quad. The original sampling offset can be
         * much larger than the target; keep all of its bits in the instance. */
        extent=(uint32_t)box[2]-1;
        for (unsigned i=0;i<2;++i) {
            int64_t start=maximum(box[i],clip[i]);
            int64_t end=minimum(box[i]+box[i+2],clip[i+2]);
            offset[i]=(uint32_t)(start-box[i]);
            box[i]=start; box[i+2]=end-start;
        }
    }
    /* Device-local analytic coordinates must retain one-pixel precision. */
    for (unsigned i=0;i<4;++i)
        if (box[i]<-16777216 || box[i]>16777216) return RMGUI_NATIVE_REFUSED;
    if (box[0]+box[2]>16777216 || box[1]+box[3]>16777216)
        return RMGUI_NATIVE_REFUSED;
    int64_t pieces[4][4];
    size_t count=1;
    memcpy(pieces[0],box,sizeof box);
    if (c->command->op==RMGUI_CMD_OUTLINE) {
        if (box[2]>2 && box[3]>2) {
            count=4;
            pieces[0][3]=1;
            memcpy(pieces[1],box,sizeof box);
            pieces[1][1]+=box[3]-1; pieces[1][3]=1;
            pieces[2][0]=box[0]; pieces[2][1]=box[1]+1;
            pieces[2][2]=1; pieces[2][3]=box[3]-2;
            memcpy(pieces[3],pieces[2],sizeof pieces[2]);
            pieces[3][0]+=box[2]-1;
        }
        if (c->region) {
            clip[0]=maximum(clip[0],c->region->x);
            clip[1]=maximum(clip[1],c->region->y);
            clip[2]=minimum(clip[2],c->region->x+c->region->w);
            clip[3]=minimum(clip[3],c->region->y+c->region->h);
        }
        size_t visible=0;
        for (size_t i=0;i<count;++i) {
            if (minimum(pieces[i][0]+pieces[i][2],clip[2])<=maximum(pieces[i][0],clip[0]) ||
                minimum(pieces[i][1]+pieces[i][3],clip[3])<=maximum(pieces[i][1],clip[1]))
                continue;
            if (visible!=i) memcpy(pieces[visible],pieces[i],sizeof pieces[i]);
            ++visible;
        }
        count=visible;
        if (!count) {
            if (!c->writer->counting) ++c->native->pending_stats.culled_commands;
            return RMGUI_NATIVE_OK;
        }
    }
    rmgui_target_basic_args_t args;
    memcpy(&args,c->command->data,sizeof args);
    /* The legacy fill's integer radius clamp; aliased rows square it in 32
     * bits. The display AA contract clamps to half the shorter edge. */
    int64_t radius=minimum(maximum(0,args.values[0]),minimum(box[2],box[3])/2);
    if (cmd->op==RMGUI_CMD_ROUNDED && !smooth && radius>46340) return RMGUI_NATIVE_REFUSED;
    float smooth_radius=(float)maximum(0,args.values[0]);
    if (smooth_radius>(float)minimum(box[2],box[3])*0.5f)
        smooth_radius=(float)minimum(box[2],box[3])*0.5f;
    size_t first=c->writer->instance_count;
    rmgui__native_instance_t *v=NULL;
    rmgui_native_result_t result=rmgui__native_write_instances(c->writer,count,&v);
    if (result!=RMGUI_NATIVE_OK) {
        c->native->status.capacity=RMGUI_NATIVE_CAPACITY_INSTANCES;
        return result;
    }
    if (!v) return RMGUI_NATIVE_OK;
    unsigned kind=hsv ? RMGUI_NATIVE_QUAD_HSV :
        cmd->op!=RMGUI_CMD_ROUNDED ? RMGUI_NATIVE_QUAD_SOLID :
        smooth ? RMGUI_NATIVE_QUAD_ROUNDED : RMGUI_NATIVE_QUAD_ROUNDED_ALIASED;
    rmgui__native_blend_t blend=c->command->op==RMGUI_CMD_REPLACE ? RMGUI_NATIVE_BLEND_REPLACE :
        c->command->op==RMGUI_CMD_INVERT ? RMGUI_NATIVE_BLEND_INVERT : RMGUI_NATIVE_BLEND_OVER;
    if (blend==RMGUI_NATIVE_BLEND_REPLACE && args.color.a==255)
        blend=RMGUI_NATIVE_BLEND_OVER;
    uint32_t tint=hsv || cmd->op==RMGUI_CMD_INVERT ? UINT32_MAX :
        (uint32_t)args.color.r | (uint32_t)args.color.g<<8 |
        (uint32_t)args.color.b<<16 | (uint32_t)args.color.a<<24;
    rmgui__native_quad_t *q=(void *)v;
    if (!hsv) {
        float r=smooth ? smooth_radius : (float)radius;
        for (size_t j=0;j<count;++j) {
            for (unsigned i=0;i<4;++i) { q[j].rect[i]=(float)pieces[j][i]; q[j].clip[i]=(float)clip[i]; }
            q[j].tint=tint;
            q[j].flags=kind | (unsigned)blend<<RMGUI_NATIVE_BLEND_SHIFT;
            q[j].data[0]=r; q[j].data[1]=0;
        }
    } else {
        q->flags=kind | (unsigned)blend<<RMGUI_NATIVE_BLEND_SHIFT |
            (uint32_t)args.values[0]<<RMGUI_NATIVE_QUAD_EXTRA_SHIFT;
        q->tint=tint;
        for (unsigned i=0;i<4;++i) q->rect[i]=(float)box[i];
        for (unsigned i=0;i<2;++i) {
            q->clip[i]=(float)(offset[i]&65535u);
            q->clip[i+2]=(float)(offset[i]>>16);
        }
        q->data[0]=(float)(extent&65535u);
        q->data[1]=(float)(extent>>16);
    }
    rmgui__native_run_key_t key={.program=RMGUI_NATIVE_PROGRAM_CHEAP,.blend=blend,
        .target=c->target,.source=RMGUI_GPU_SLOT_WHITE,.mask=RMGUI_GPU_SLOT_WHITE,
        .sampler=RMGUI_NATIVE_NEAREST,.mask_sampler=RMGUI_NATIVE_NEAREST,
        .alpha=RMGUI_NATIVE_STRAIGHT_RGBA};
    return rmgui__native_batch_append(c,&key,first,count,1);
}

rmgui_native_result_t rmgui__native_solid_preflight(rmgui__native_context_t *c)
{
    return solid(c);
}
rmgui_native_result_t rmgui__native_solid_encode(rmgui__native_context_t *c)
{
    return solid(c);
}

/* Guards already fingerprint each immutable stream. Keep their integer fields
 * distinct in the key; fold descendants in painter/resource order. Captures
 * and externally supplied sources are deliberately never retained. */
static int child_key(rmgui_native_t *g, size_t index, rmgui__gpu_surface_key_t *key)
{
    rmgui__native_stream_guard_t *guard=&g->stream_guards[index];
    if (!g->store->desc.retained_surface_slots || guard->capture_dependent ||
        g->frame.external_resource_count || g->frame.gpu_only_capture_count) return 0;
    *key=(rmgui__gpu_surface_key_t){{1,(uint64_t)guard->header.width,
        (uint64_t)guard->header.height,guard->commands,guard->payload,guard->resources,0,0}};
    uint64_t descendants=UINT64_C(14695981039346656037);
    for (size_t i=index;i<guard->subtree_end;++i) {
        const rmgui__native_stream_guard_t *v=&g->stream_guards[i];
        for (size_t r=0;r<v->header.resource_count;++r) {
            const rmgui_draw_resource_t *source=&v->source->resources[r];
            if (source->kind==RMGUI_RESOURCE_CAPTURE_RGBA) return 0;
            /* Unstamped pins may change at the same address between submits. */
            if ((source->kind==RMGUI_RESOURCE_PINNED_RGBA ||
                 source->kind==RMGUI_RESOURCE_PINNED_MASK) && !source->stamp) return 0;
        }
        if (i==index) continue;
        uint64_t words[5]={v->commands,v->payload,v->resources,
            (uint64_t)v->header.width,(uint64_t)v->header.height};
        for (size_t k=0;k<5;++k) { descendants^=words[k]; descendants*=UINT64_C(1099511628211); }
    }
    key->word[6]=descendants; key->word[7]=guard->subtree_end-index;
    return 1;
}

static rmgui_native_result_t bind_resources(rmgui_native_t *g,
    size_t scope_index)
{
    rmgui__native_stream_guard_t *guard=&g->stream_guards[scope_index];
    const rmgui_draw_stream_t *stream=guard->source;
    size_t first=guard->map_first,child_index=scope_index+1;
    /* A sealed child may be referenced more than once. Only fold layers
     * when no command in this scope can read their isolated pixels. */
    int layers_only=child_index<guard->subtree_end;
    if (layers_only && (g->pending_stats.commands[RMGUI_CMD_COMPOSITE] ||
        g->pending_stats.commands[RMGUI_CMD_IMAGE_BLUR]))
        for (size_t i=0;i<stream->command_count;++i)
            if (rmgui__native_samples_child(stream->commands[i].op)) { layers_only=0; break; }
    for (size_t i=0;i<stream->resource_count;++i) {
        const rmgui_draw_resource_t *r=&stream->resources[i];
        rmgui__gpu_slot_id *slot=&g->resource_map[first+i];
        if (r->kind==RMGUI_RESOURCE_SUBSTREAM) {
            rmgui__native_stream_guard_t *child=&g->stream_guards[child_index];
            if (layers_only && rmgui__native_solid_layer(child->source)) {
                *slot=RMGUI_GPU_SLOT_WHITE;
                child->surface_reused=1;
                ++g->pending_stats.layers_reused;
                child_index=child->subtree_end;
                continue;
            }
            rmgui__gpu_surface_key_t key;
            int retain=child_key(g,child_index,&key);
            if (retain && rmgui__gpu_store_cached(g->store,&key,slot)) {
                child->surface_reused=1;
                ++g->pending_stats.layers_reused;
            } else {
                rmgui_native_result_t result=rmgui__gpu_store_bind(g->store,stream,r,slot,NULL);
                if (result!=RMGUI_NATIVE_OK) return result;
                if (retain) rmgui__gpu_store_retain(g->store,*slot,&key);
            }
            if (guard->capture_dependent)
                g->store->slots[g->store->texture_slots[*slot]].child_scope=(uint32_t)child_index;
            child_index=child->subtree_end;
            continue;
        }
        if (r->kind==RMGUI_RESOURCE_CAPTURE_RGBA && r->offset==SIZE_MAX) {
            int found=0;
            for (size_t j=0;j<g->stream_guard_count;++j) {
                const rmgui__native_stream_guard_t *guard=&g->stream_guards[j];
                const rmgui_draw_stream_t *owner=guard->source;
                for (size_t k=0;k<owner->resource_count;++k)
                    if (owner->resources[k].kind==RMGUI_RESOURCE_CAPTURE_RGBA &&
                        owner->resources[k].offset!=SIZE_MAX &&
                        owner->resources[k].borrowed==r->borrowed) {
                        if (found) return RMGUI_NATIVE_INVALID;
                        *slot=g->resource_map[guard->map_first+k];
                        found=1;
                    }
            }
            if (!found || *slot==RMGUI_GPU_SLOT_INVALID) return RMGUI_NATIVE_INVALID;
            continue;
        }
        rmgui_native_result_t result=RMGUI_NATIVE_OK;
        int external=0;
        for (size_t j=0;j<g->frame.external_resource_count;++j) {
            const rmgui_native_external_t *e=&g->frame.external_resources[j];
            if (r->kind==RMGUI_RESOURCE_PINNED_RGBA && r->borrowed==e->binding.source) {
                result=rmgui__gpu_store_external(g->store,e,slot);
                external=1; break;
            }
        }
        if (!external && r->kind==RMGUI_RESOURCE_GLYPH) {
            if (*slot!=RMGUI_GPU_SLOT_INVALID) ++g->store->glyph_hits;
            else result=rmgui__gpu_store_glyph(g->store,stream,r,slot);
        } else if (!external) result=rmgui__gpu_store_bind(g->store,stream,r,slot,NULL);
        if (result!=RMGUI_NATIVE_OK) return result;
    }
    child_index=scope_index+1;
    for (size_t i=0;i<stream->resource_count;++i) {
        if (stream->resources[i].kind!=RMGUI_RESOURCE_SUBSTREAM) continue;
        rmgui__native_stream_guard_t *child=&g->stream_guards[child_index];
        if (!child->surface_reused) {
            rmgui_native_result_t result=bind_resources(g,child_index);
            if (result!=RMGUI_NATIVE_OK) return result;
        }
        child_index=child->subtree_end;
    }
    return RMGUI_NATIVE_OK;
}

static rmgui_native_result_t encode_scope(rmgui_native_t *g,
    size_t scope_index, rmgui__gpu_slot_id target)
{
    rmgui__native_stream_guard_t *guard=&g->stream_guards[scope_index];
    if (guard->surface_reused) { guard->encoded=1; return RMGUI_NATIVE_OK; }
    const rmgui_draw_stream_t *stream=guard->source;
    rmgui__native_writer_t *w=&g->writer;
    size_t map_first=guard->map_first;
    uint32_t scope=(uint32_t)scope_index;
    guard->encoded=1;
    size_t child_index=scope_index+1;
    for (size_t i=0;i<stream->resource_count;++i) {
        if (stream->resources[i].kind!=RMGUI_RESOURCE_SUBSTREAM) continue;
        rmgui__native_stream_guard_t *child=&g->stream_guards[child_index];
        if (!child->capture_dependent) {
            rmgui_native_result_t result=encode_scope(g,child_index,
                g->resource_map[map_first+i]);
            if (result!=RMGUI_NATIVE_OK) return result;
        }
        child_index=child->subtree_end;
    }
    int root=target==rmgui__native_root_target(g) && scope==0;
    rmgui_rect_t region=scope==0 ? (target==RMGUI_GPU_SLOT_INVALID ? g->damage :
        rmgui__native_root_region(g)) : (rmgui_rect_t){0,0,stream->width,stream->height};
    const rmgui_rect_t *partial=region.w==stream->width && region.h==stream->height ?
        NULL : &region;
    rmgui__native_scope_enter(g,target,scope,stream->width,stream->height,region,
        target==RMGUI_GPU_SLOT_INVALID || (root && g->frame.initial_view.id));
    for (size_t i=0;i<stream->command_count;++i) {
        const rmgui_draw_command_t *cmd=&stream->commands[i];
        if (guard->capture_dependent && cmd->resource<stream->resource_count &&
            stream->resources[cmd->resource].kind==RMGUI_RESOURCE_SUBSTREAM &&
            g->resource_map[map_first+cmd->resource]!=RMGUI_GPU_SLOT_WHITE) {
            rmgui__gpu_slot_id slot=g->resource_map[map_first+cmd->resource];
            child_index=g->store->slots[g->store->texture_slots[slot]].child_scope;
            rmgui__native_stream_guard_t *child=&g->stream_guards[child_index];
            if (!child->encoded) {
                rmgui__native_context_t parent={.native=g,.store=g->store,.writer=w,
                    .stream=stream,.scope=scope,.target=target,
                    .width=stream->width,.height=stream->height};
                rmgui_native_result_t result=rmgui__native_scope_flush(&parent);
                if (result!=RMGUI_NATIVE_OK) {
                    rmgui__native_scope_leave(g);
                    return result;
                }
                rmgui__native_scope_leave(g);
                result=encode_scope(g,child_index,g->resource_map[map_first+cmd->resource]);
                if (result!=RMGUI_NATIVE_OK) return result;
                rmgui__native_scope_enter(g,target,scope,stream->width,stream->height,region,1);
            }
        }
        g->status.opcode=cmd->op; g->status.command_index=i;
        rmgui__native_context_t c={.native=g,.store=g->store,.writer=w,
            .stream=stream,.command=cmd,.resource_map=g->resource_map+map_first,
            .command_index=i,.scope=scope,.epoch=(uint32_t)i,.target=target,
            .width=stream->width,.height=stream->height,.region=partial};
        rmgui_native_result_t result=rmgui__native_op_table[cmd->op].encode(&c);
        if (result!=RMGUI_NATIVE_OK) {
            rmgui__native_scope_leave(g);
            return result;
        }
    }
    rmgui__native_context_t context={.native=g,.store=g->store,.writer=w,
        .stream=stream,.scope=scope,.target=target,.width=stream->width,.height=stream->height};
    rmgui_native_result_t result=rmgui__native_scope_flush(&context);
    rmgui__native_scope_leave(g);
    return result;
}

void rmgui__native_frame_offscreen(rmgui_native_t *g, sg_view attachment,
    const rmgui__native_pass_t *pass, const rmgui__native_run_t *run,
    void (*draw)(rmgui_native_t *, const rmgui__native_pass_t *, const rmgui__native_run_t *),
    size_t upload_bytes)
{
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_DONTCARE,.store_action=SG_STOREACTION_STORE}});
    sg_apply_viewport(0,0,pass->width,pass->height,true);
    sg_apply_scissor_rect(0,0,pass->width,pass->height,true);
    draw(g,pass,run);
    sg_end_pass();
    g->bound_once=1; g->bound_frame=sg_query_stats().prev_frame.frame_index;
    g->pending_stats.staging_upload_bytes+=upload_bytes;
    ++g->pending_stats.scissor_changes;
}

static int plan_key(rmgui_native_t *g, rmgui__native_plan_key_t *key)
{
    if (g->stream_guard_count!=1 || g->frame.initial.id || g->frame.initial_view.id ||
        g->frame.external_resource_count || g->frame.gpu_only_capture_count) return 0;
    const rmgui_draw_stream_t *s=g->stream;
    memset(key,0,sizeof *key);
    key->commands=g->stream_guards[0].commands;
    key->payload=g->stream_guards[0].payload;
    key->resources=g->stream_guards[0].resources;
    key->damage=g->damage;
    key->width=g->frame.width; key->height=g->frame.height;
    key->transparent_initial=g->frame.transparent_initial;
    uint64_t bindings=0;
    for (size_t i=0;i<s->resource_count;++i) {
        const rmgui_draw_resource_t *r=&s->resources[i];
        uint64_t words[12]={bindings,g->resource_map[i]};
        if (r->kind==RMGUI_RESOURCE_SUBSTREAM || r->kind==RMGUI_RESOURCE_CAPTURE_RGBA) return 0;
        if (r->kind==RMGUI_RESOURCE_GLYPH) {
            rmgui_rect_t rect={0};
            if (r->width && r->height &&
                !rmgui__gpu_store_glyph_rect(g->store,g->resource_map[i],&rect)) return 0;
            words[2]=(unsigned)rect.x; words[3]=(unsigned)rect.y;
            words[4]=(unsigned)rect.w; words[5]=(unsigned)rect.h;
        } else {
            rmgui__gpu_store_view_t view;
            if (!rmgui__gpu_store_view(g->store,g->resource_map[i],&view)) return 0;
            words[2]=view.image.id; words[3]=view.view.id;
            words[4]=(unsigned)view.width; words[5]=(unsigned)view.height;
            words[6]=(unsigned)view.allocated_width; words[7]=(unsigned)view.allocated_height;
            words[8]=(unsigned)view.v_up; words[9]=(unsigned)view.representation;
        }
        bindings=rmgui__gpu_hash(g->store,words,sizeof words);
    }
    key->bindings=bindings;
    return 1;
}

/* Inspect the first encoded draw, not the input command: it may have
 * been clipped, culled, or folded into another program by the batcher. */
static int background_clear(const rmgui__native_writer_t *w,
    const rmgui__native_pass_t *p, sg_color *color)
{
    if (!p->run_count || p->region.x || p->region.y ||
        p->region.w!=p->width || p->region.h!=p->height) return 0;
    const rmgui__native_run_t *run=&w->runs[p->first_run];
    if (run->key.program!=RMGUI_NATIVE_PROGRAM_CHEAP || run->key.blend!=RMGUI_NATIVE_BLEND_OVER)
        return 0;
    const rmgui__native_quad_t *q=rmgui__native_data(w,run->instance_offset);
    if ((q->flags&RMGUI_NATIVE_KIND_MASK)!=RMGUI_NATIVE_QUAD_SOLID || (q->tint>>24)!=255 ||
        q->rect[0]>0 || q->rect[1]>0 || q->rect[0]+q->rect[2]<p->width ||
        q->rect[1]+q->rect[3]<p->height || q->clip[0]>0 || q->clip[1]>0 ||
        q->clip[2]<p->width || q->clip[3]<p->height) return 0;
    *color=(sg_color){(q->tint&255)/255.0f,((q->tint>>8)&255)/255.0f,
        ((q->tint>>16)&255)/255.0f,1};
    return 1;
}

rmgui_native_result_t rmgui__native_frame_prepare(rmgui_native_t *g)
{
    rmgui__native_writer_t *w=&g->writer;
    int64_t left=minimum(maximum(g->damage.x,0),g->frame.width);
    int64_t top=minimum(maximum(g->damage.y,0),g->frame.height);
    int64_t right=minimum(maximum((int64_t)g->damage.x+g->damage.w,0),g->frame.width);
    int64_t bottom=minimum(maximum((int64_t)g->damage.y+g->damage.h,0),g->frame.height);
    g->damage=(rmgui_rect_t){(int)left,(int)top,
        (int)maximum(right-left,0),(int)maximum(bottom-top,0)};
    w->instance_count=w->vertex_count=w->index_count=w->parameter_count=0;
    w->compact_count=0;
    w->run_count=w->pass_count=w->dependency_count=0; w->counting=0;
    w->run_boundary=0;
    for (size_t i=0;i<g->stream_guard_count;++i) {
        const rmgui__native_stream_guard_t *guard=&g->stream_guards[i];
        rmgui__gpu_store_pin(g->store,guard->source,g->resource_map+guard->map_first);
    }
    rmgui_native_result_t result=bind_resources(g,0);
    if (result!=RMGUI_NATIVE_OK) return result;
    result=rmgui__native_root_plan(g);
    if (result!=RMGUI_NATIVE_OK) return result;
    rmgui__native_plan_key_t key={0};
    int cacheable=plan_key(g,&key);
    g->plan_reused=cacheable && g->plan_valid &&
        !rmgui__gpu_compare(g->store,&g->plan_key,&key,sizeof key);
    if (g->plan_reused) {
        g->writer=g->plan_writer;
        g->pending_stats=g->plan_stats;
        goto upload;
    }
    g->plan_valid=0;
    result=encode_scope(g,0,rmgui__native_root_target(g));
    if (result!=RMGUI_NATIVE_OK) return result;
    rmgui__gpu_slot_id root=rmgui__native_root_target(g);
    if (root!=RMGUI_GPU_SLOT_INVALID) {
        size_t first=w->run_count;
        rmgui__native_context_t context={.native=g,.store=g->store,.writer=w,
            .stream=g->stream,.target=RMGUI_GPU_SLOT_INVALID,
            .width=g->frame.width,.height=g->frame.height};
        rmgui_rect_t full={0,0,g->frame.width,g->frame.height};
        result=rmgui__native_surface_composite(&context,root,full,full,g->damage,
            (rmgui_color_t){255,255,255,255},RMGUI_NATIVE_BLEND_REPLACE);
        if (result!=RMGUI_NATIVE_OK) return result;
        rmgui__native_pass_t pass={.kind=RMGUI_NATIVE_PASS_UI,
            .target=RMGUI_GPU_SLOT_INVALID,.region=g->damage,.first_run=first,
            .run_count=w->run_count-first,.width=g->frame.width,.height=g->frame.height,.load=1};
        result=rmgui__native_write_pass(w,&pass);
        if (result!=RMGUI_NATIVE_OK) return result;
    }
    for (size_t i=0;i<w->run_count;++i)
        if ((w->runs[i].key.program!=RMGUI_NATIVE_PROGRAM_CHEAP &&
             w->runs[i].key.program!=RMGUI_NATIVE_PROGRAM_FIELD &&
             w->runs[i].key.program!=RMGUI_NATIVE_PROGRAM_PAINT &&
             w->runs[i].key.program!=RMGUI_NATIVE_PROGRAM_GEOMETRY &&
             w->runs[i].key.program!=RMGUI_NATIVE_PROGRAM_POLYGON &&
             w->runs[i].key.program!=RMGUI_NATIVE_PROGRAM_BLUR &&
             w->runs[i].key.program!=RMGUI_NATIVE_PROGRAM_EFFECTS) ||
            (unsigned)w->runs[i].key.blend>RMGUI_NATIVE_BLEND_INVERT)
            return RMGUI_NATIVE_REFUSED;
    for (size_t i=0;i<w->pass_count;++i) {
        const rmgui__native_pass_t *pass=&w->passes[i];
        if (pass->target==RMGUI_GPU_SLOT_INVALID) continue;
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(g->store,pass->target,&view) || !view.attachment.id)
            return RMGUI_NATIVE_BACKEND;
    }
    if (cacheable && w->pass_count==1 && !w->dependency_count &&
        w->passes[0].target==RMGUI_GPU_SLOT_INVALID) {
        g->plan_key=key;
        g->plan_writer=*w;
        g->plan_stats=g->pending_stats;
        g->plan_valid=1;
    }
upload:
    result=rmgui__gpu_store_upload(g->store);
    if (result!=RMGUI_NATIVE_OK) return result;
    if (g->store->upload_used) {
        g->bound_once=1; g->bound_frame=sg_query_stats().prev_frame.frame_index;
    }
    result=rmgui__native_backend_upload(g);
    if (result!=RMGUI_NATIVE_OK) return result;
    for (size_t i=0;i<w->pass_count;++i) {
        rmgui__native_pass_t *pass=&w->passes[i];
        if (pass->target==RMGUI_GPU_SLOT_INVALID) continue;
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(g->store,pass->target,&view) || !view.attachment.id)
            return RMGUI_NATIVE_BACKEND;
        sg_color clear={0};
        pass->clear_prefix=!pass->load && background_clear(w,pass,&clear);
        sg_begin_pass(&(sg_pass){.attachments.colors[0]=view.attachment,
            .action.colors[0]={.load_action=pass->load ? SG_LOADACTION_LOAD : SG_LOADACTION_CLEAR,
                .store_action=SG_STOREACTION_STORE,.clear_value=clear}});
        if (pass->dependency_count) {
            sg_apply_viewport(0,0,pass->width,pass->height,true);
            sg_apply_scissor_rect(pass->region.x,pass->region.y,pass->region.w,pass->region.h,true);
            ++g->pending_stats.scissor_changes;
            rmgui__native_blur_program_draw(g,pass);
        }
        else rmgui__native_backend_draw(g,pass);
        sg_end_pass();
        g->bound_once=1; g->bound_frame=sg_query_stats().prev_frame.frame_index;
        if (pass->kind==RMGUI_NATIVE_PASS_LAYER && !pass->load)
            ++g->pending_stats.layers_rendered;
    }
    result=rmgui__native_effects_readbacks(g);
    if (result!=RMGUI_NATIVE_OK) return result;
    rmgui__gpu_store_publish(g->store);
    g->pending_stats.instances=w->instance_count;
    g->pending_stats.runs=w->run_count;
    return RMGUI_NATIVE_OK;
}

void rmgui__native_frame_consume(rmgui_native_t *g, const sg_pass *output,
    const rmgui_rect_t *regions, size_t count)
{
    rmgui__native_writer_t *w=&g->writer;
    for (size_t i=0;i<w->pass_count;++i) {
        rmgui__native_pass_t *p=&w->passes[i];
        if (p->target!=RMGUI_GPU_SLOT_INVALID) continue;
        sg_color clear;
        p->clear_prefix=output && !count && background_clear(w,p,&clear);
        if (output) {
            if (p->clear_prefix) {
                sg_pass pass=*output;
                pass.action.colors[0].load_action=SG_LOADACTION_CLEAR;
                pass.action.colors[0].clear_value=clear;
                sg_begin_pass(&pass);
            } else sg_begin_pass(output);
            output=NULL;
        }
        if (!count) rmgui__native_backend_draw(g,p);
        else {
            rmgui__native_pass_t clipped=*p;
            for (size_t j=0;j<count;++j) {
                clipped.region=rmgui_rect_intersect(regions[j],p->region);
                rmgui__native_backend_draw(g,&clipped);
            }
        }
    }
    if (output) sg_begin_pass(output);
}
