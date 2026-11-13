#include "native_internal.h"
#include "native_effects.h"
#include "mask.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

uint64_t rmgui__target_pinned_hash(const void *, size_t);

static int outside(void)
{
    return sg_isvalid() && sg_query_pass_state() == SG_PASSSTATE_NONE;
}

static rmgui_native_status_t initial_status(void)
{
    return (rmgui_native_status_t){.result=RMGUI_NATIVE_ARGS,
        .opcode=RMGUI_CMD_COUNT,.command_index=SIZE_MAX};
}

static void release_stream(rmgui_draw_stream_t *s, unsigned depth)
{
    if (!s || depth == RMGUI_TARGET_LAYER_DEPTH_MAX || s->phase == 2) return;
    s->phase=2;
    if (!s->resources) return;
    size_t n=s->resource_count<s->resource_capacity ? s->resource_count : s->resource_capacity;
    for (size_t i=0;i<n;++i) {
        rmgui_draw_resource_t *r=&s->resources[i];
        if (r->kind == RMGUI_RESOURCE_SUBSTREAM)
            release_stream((rmgui_draw_stream_t *)(void *)r->borrowed,depth+1);
        memset(r,0,sizeof *r);
    }
}

static void reset_writer(rmgui__native_writer_t *w, int counting)
{
    w->instance_count=w->vertex_count=w->index_count=w->parameter_count=0;
    w->run_count=w->pass_count=w->dependency_count=0;
    w->run_boundary=0;
    w->counting=counting;
}

static rmgui_native_result_t reserve(size_t capacity, size_t *used,
    size_t count, size_t *first)
{
    if (*used>capacity || count>capacity-*used) return RMGUI_NATIVE_STORAGE_EXHAUSTED;
    *first=*used;
    *used+=count;
    return RMGUI_NATIVE_OK;
}

#define DEFINE_WRITER(name, type, field, count_field, capacity_field) \
    rmgui_native_result_t rmgui__native_write_##name(rmgui__native_writer_t *w, \
        size_t count, type **out) \
    { \
        if (!w || !out) return RMGUI_NATIVE_ARGS; \
        size_t first; \
        rmgui_native_result_t result=reserve(w->capacity_field,&w->count_field,count,&first); \
        if (result==RMGUI_NATIVE_OK) *out=w->counting ? NULL : w->field+first; \
        return result; \
    }
DEFINE_WRITER(instances,rmgui__native_instance_t,instances,instance_count,instance_capacity)
DEFINE_WRITER(vertices,rmgui__native_vertex_t,vertices,vertex_count,vertex_capacity)
DEFINE_WRITER(indices,uint32_t,indices,index_count,index_capacity)
#undef DEFINE_WRITER

rmgui_native_result_t rmgui__native_write_parameters(rmgui__native_writer_t *w,
    size_t count, float (**out)[4])
{
    if (!w || !out) return RMGUI_NATIVE_ARGS;
    size_t first;
    rmgui_native_result_t result=reserve(w->parameter_capacity,&w->parameter_count,count,&first);
    if (result==RMGUI_NATIVE_OK) *out=w->counting ? NULL : w->parameters+first;
    return result;
}

rmgui_native_result_t rmgui__native_write_run(rmgui__native_writer_t *w,
    const rmgui__native_run_t *run)
{
    if (!w || !run) return RMGUI_NATIVE_ARGS;
    size_t first;
    rmgui_native_result_t result=reserve(w->run_capacity,&w->run_count,1,&first);
    if (result==RMGUI_NATIVE_OK && !w->counting) w->runs[first]=*run;
    return result;
}

rmgui_native_result_t rmgui__native_write_pass(rmgui__native_writer_t *w,
    const rmgui__native_pass_t *pass)
{
    if (!w || !pass) return RMGUI_NATIVE_ARGS;
    size_t first;
    rmgui_native_result_t result=reserve(w->pass_capacity,&w->pass_count,1,&first);
    if (result==RMGUI_NATIVE_OK && !w->counting) w->passes[first]=*pass;
    if (result==RMGUI_NATIVE_OK) w->run_boundary=w->run_count;
    return result;
}

rmgui_native_result_t rmgui__native_enqueue_dependency(rmgui__native_context_t *c,
    const rmgui__native_dependency_t *dependency)
{
    if (!c || !c->writer || !dependency) return RMGUI_NATIVE_ARGS;
    if ((unsigned)dependency->kind>RMGUI_NATIVE_DEP_CPU_CAPTURE ||
        (unsigned)dependency->pass>RMGUI_NATIVE_PASS_CAPTURE ||
        dependency->source==dependency->destination || dependency->scope!=c->scope ||
        dependency->source_epoch>c->epoch) return RMGUI_NATIVE_INVALID;
    rmgui__native_writer_t *w=c->writer;
    size_t first;
    rmgui_native_result_t result=reserve(w->dependency_capacity,&w->dependency_count,1,&first);
    if (result==RMGUI_NATIVE_OK && !w->counting) w->dependencies[first]=*dependency;
    return result;
}

static int bounded(size_t count, size_t stride)
{
    return count && count<=(size_t)INT_MAX/stride;
}

static int capacities_valid(const rmgui_native_desc_t *d)
{
    return bounded(d->storage.instances,sizeof(rmgui__native_instance_t)) &&
        bounded(d->storage.resources,sizeof(rmgui__gpu_slot_id)) &&
        bounded(d->storage.resources+1,sizeof(rmgui__native_stream_guard_t)) &&
        bounded(d->vertices,sizeof(rmgui__native_vertex_t)) &&
        bounded(d->indices,sizeof(uint32_t)) && bounded(d->parameters,4*sizeof(float)) &&
        bounded(d->runs,sizeof(rmgui__native_run_t)) &&
        bounded(d->passes,sizeof(rmgui__native_pass_t)) &&
        bounded(d->dependencies,sizeof(rmgui__native_dependency_t)) &&
        d->storage.upload_bytes<=(size_t)INT_MAX &&
        (uint64_t)d->storage.instances*sizeof(rmgui__native_instance_t)+
        (uint64_t)d->vertices*sizeof(rmgui__native_vertex_t)+
        (uint64_t)d->indices*sizeof(uint32_t)+(uint64_t)d->parameters*4*sizeof(float)+
        2*(uint64_t)d->storage.upload_bytes<=SIZE_MAX;
}

static rmgui_native_result_t allocate_arrays(rmgui_native_t *g)
{
    rmgui__native_writer_t *w=&g->writer;
    const rmgui_native_desc_t *d=&g->desc;
    w->instance_capacity=d->storage.instances;
    w->vertex_capacity=d->vertices; w->index_capacity=d->indices;
    w->parameter_capacity=d->parameters; w->run_capacity=d->runs;
    w->pass_capacity=d->passes; w->dependency_capacity=d->dependencies;
    w->instances=calloc(w->instance_capacity,sizeof *w->instances);
    w->vertices=calloc(w->vertex_capacity,sizeof *w->vertices);
    w->indices=calloc(w->index_capacity,sizeof *w->indices);
    w->parameters=calloc(w->parameter_capacity,sizeof *w->parameters);
    w->runs=calloc(w->run_capacity,sizeof *w->runs);
    w->passes=calloc(w->pass_capacity,sizeof *w->passes);
    w->dependencies=calloc(w->dependency_capacity,sizeof *w->dependencies);
    g->resource_map=calloc(d->storage.resources,sizeof *g->resource_map);
    g->stream_guards=calloc(d->storage.resources+1,sizeof *g->stream_guards);
    return w->instances && w->vertices && w->indices && w->parameters && w->runs &&
        w->passes && w->dependencies && g->resource_map && g->stream_guards ?
        RMGUI_NATIVE_OK : RMGUI_NATIVE_BACKEND;
}

static rmgui_native_result_t create_buffers(rmgui_native_t *g)
{
    const rmgui__native_writer_t *w=&g->writer;
    g->instance_retained=sg_make_buffer(&(sg_buffer_desc){
        .size=w->instance_capacity*sizeof *w->instances,
        .usage={.vertex_buffer=true,.copy_dst=true}});
    g->instance_transient=sg_make_buffer(&(sg_buffer_desc){
        .size=w->instance_capacity*sizeof *w->instances,
        .usage={.vertex_buffer=true,.write_transient=true,.copy_src=true}});
    g->instance_buffer=g->instance_transient;
    g->vertex_buffer=sg_make_buffer(&(sg_buffer_desc){
        .size=w->vertex_capacity*sizeof *w->vertices,
        .usage={.vertex_buffer=true,.write_transient=true}});
    g->index_buffer=sg_make_buffer(&(sg_buffer_desc){
        .size=w->index_capacity*sizeof *w->indices,
        .usage={.index_buffer=true,.write_transient=true}});
    g->parameter_buffer=sg_make_buffer(&(sg_buffer_desc){
        .size=w->parameter_capacity*sizeof *w->parameters,
        .usage={.staging_buffer=true,.copy_src=true,.write_transient=true}});
    return sg_query_buffer_state(g->instance_buffer)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(g->instance_retained)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(g->vertex_buffer)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(g->index_buffer)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(g->parameter_buffer)==SG_RESOURCESTATE_VALID ?
        RMGUI_NATIVE_OK : RMGUI_NATIVE_BACKEND;
}

rmgui_native_result_t rmgui_native_create(rmgui_native_t **out,
    const rmgui_native_desc_t *desc)
{
    if (!out || !desc || !capacities_valid(desc)) return RMGUI_NATIVE_ARGS;
    if (!outside()) return RMGUI_NATIVE_STATE;
    rmgui_native_t *g=calloc(1,sizeof *g);
    if (!g) return RMGUI_NATIVE_BACKEND;
    g->desc=*desc;
    g->status=initial_status();
    rmgui_native_result_t result=rmgui__gpu_store_create(&g->store,&desc->storage);
    if (result==RMGUI_NATIVE_OK) result=allocate_arrays(g);
    if (result==RMGUI_NATIVE_OK) result=create_buffers(g);
    if (result==RMGUI_NATIVE_OK) result=rmgui__native_backend_create(g);
    if (result!=RMGUI_NATIVE_OK) { rmgui_native_release(g); return result; }
    g->desc.storage.image_pools=NULL;
    g->desc.storage.mask_pools=NULL;
    g->desc.storage.surface_pools=NULL;
    *out=g;
    return RMGUI_NATIVE_OK;
}

void rmgui_native_cancel(rmgui_native_t *g)
{
    if (!g || !outside()) return;
    rmgui__gpu_store_cancel(g->store);
    release_stream(g->stream,0);
    g->stream=NULL; g->ready=0; g->map_count=0;
    if (g->stream_guard_count)
        memset(g->stream_guards,0,g->stream_guard_count*sizeof *g->stream_guards);
    g->stream_guard_count=0;
    reset_writer(&g->writer,0);
    rmgui__native_effects_frame_begin(g);
    memset(&g->pending_stats,0,sizeof g->pending_stats);
}

void rmgui_native_release(rmgui_native_t *g)
{
    if (!g || !outside()) return;
    rmgui_native_cancel(g);
    rmgui__native_backend_release(g);
    if (g->instance_transient.id) sg_destroy_buffer(g->instance_transient);
    if (g->instance_retained.id) sg_destroy_buffer(g->instance_retained);
    if (g->vertex_buffer.id) sg_destroy_buffer(g->vertex_buffer);
    if (g->index_buffer.id) sg_destroy_buffer(g->index_buffer);
    if (g->parameter_buffer.id) sg_destroy_buffer(g->parameter_buffer);
    rmgui__gpu_store_release(g->store);
    free(g->writer.instances); free(g->writer.vertices); free(g->writer.indices);
    free(g->writer.parameters); free(g->writer.runs); free(g->writer.passes);
    free(g->writer.dependencies); free(g->resource_map); free(g->stream_guards); free(g);
}

static rmgui_native_result_t validate_stream(rmgui_native_t *g,
    const rmgui_draw_stream_t *s)
{
    rmgui_target_status_t status=rmgui__target_validate_stream_counted(s,&g->store->hashed_bytes);
    if (status==RMGUI_TARGET_RESOURCE_CHANGED) return RMGUI_NATIVE_CHANGED;
    if (status==RMGUI_TARGET_STATE) return RMGUI_NATIVE_STATE;
    if (status!=RMGUI_TARGET_OK || !rmgui__target_replay_valid(s)) return RMGUI_NATIVE_INVALID;
    return RMGUI_NATIVE_OK;
}

static void guard_stream(rmgui_native_t *g, const rmgui_draw_stream_t *s)
{
    rmgui__native_stream_guard_t *guard=&g->stream_guards[g->stream_guard_count++];
    guard->source=s;
    memcpy(&guard->header,s,sizeof *s);
    guard->commands=rmgui__gpu_hash(g->store,s->commands,s->command_count*sizeof *s->commands);
    guard->payload=rmgui__gpu_hash(g->store,s->payload,s->payload_bytes);
    guard->resources=rmgui__gpu_hash(g->store,s->resources,s->resource_count*sizeof *s->resources);
}

static int resource_unchanged(rmgui_native_t *g, const rmgui_draw_resource_t *r)
{
    const void *bytes=NULL;
    if (r->stamp && (r->stamp->identity!=r->source_identity ||
        r->stamp->generation!=r->generation)) return 0;
    if (r->kind==RMGUI_RESOURCE_PINNED_RGBA || r->kind==RMGUI_RESOURCE_CAPTURE_RGBA) {
        const rmgui_fb_t *fb=r->borrowed;
        if (fb->width!=r->width || fb->height!=r->height ||
            (uint64_t)(uintptr_t)fb->pixels!=r->identity) return 0;
        if (r->kind==RMGUI_RESOURCE_PINNED_RGBA) bytes=fb->pixels;
    } else if (r->kind==RMGUI_RESOURCE_PINNED_MASK) {
        const rmgui_mask_t *mask=r->borrowed;
        if (mask->width!=r->width || mask->height!=r->height ||
            (uint64_t)(uintptr_t)mask->coverage!=r->identity) return 0;
        bytes=mask->coverage;
    }
#if RMGUI_VERIFY_PINNED_SOURCES
    if (bytes) rmgui__gpu_count_bytes(&g->store->hashed_bytes,r->bytes);
#else
    (void)g;
#endif
    return !bytes || rmgui__target_pinned_hash(bytes,r->bytes)==r->hash;
}

static int streams_unchanged(rmgui_native_t *g)
{
    for (size_t i=0;i<g->stream_guard_count;++i) {
        const rmgui__native_stream_guard_t *guard=&g->stream_guards[i];
        const rmgui_draw_stream_t *s=guard->source;
        if (rmgui__gpu_compare(g->store,s,&guard->header,sizeof *s) ||
            rmgui__gpu_hash(g->store,s->resources,s->resource_count*sizeof *s->resources)!=guard->resources)
            return 0;
        if (rmgui__gpu_hash(g->store,s->commands,s->command_count*sizeof *s->commands)!=guard->commands ||
            rmgui__gpu_hash(g->store,s->payload,s->payload_bytes)!=guard->payload) return 0;
        for (size_t j=0;j<s->resource_count;++j)
            if (!resource_unchanged(g,&s->resources[j])) return 0;
    }
    return 1;
}

static rmgui_native_result_t preflight(rmgui_native_t *g,
    const rmgui_draw_stream_t *s, unsigned depth, uint32_t *next_scope)
{
    if (depth==RMGUI_TARGET_LAYER_DEPTH_MAX || *next_scope==UINT32_MAX ||
        s->command_count>UINT32_MAX) return RMGUI_NATIVE_INVALID;
    uint32_t scope=(*next_scope)++;
    if (s->resource_count>g->desc.storage.resources-g->map_count) {
        g->status.capacity=RMGUI_NATIVE_CAPACITY_RESOURCES;
        return RMGUI_NATIVE_STORAGE_EXHAUSTED;
    }
    size_t first=g->map_count;
    g->map_count+=s->resource_count;
    guard_stream(g,s);
    size_t guard_index=g->stream_guard_count-1;
    rmgui__native_stream_guard_t *guard=&g->stream_guards[guard_index];
    guard->map_first=first;
    guard->capture_dependent=guard->encoded=0;
    for (size_t i=0;i<s->resource_count;++i) {
        g->resource_map[first+i]=RMGUI_GPU_SLOT_INVALID;
        if (s->resources[i].kind==RMGUI_RESOURCE_CAPTURE_RGBA &&
            s->resources[i].offset==SIZE_MAX) guard->capture_dependent=1;
    }
    for (size_t i=0;i<s->command_count;++i) {
        const rmgui_draw_command_t *command=&s->commands[i];
        g->status.opcode=command->op; g->status.command_index=i;
        if (command->op>=RMGUI_CMD_COUNT || command->op>=RMGUI_NATIVE_OPCODE_CAPACITY)
            return RMGUI_NATIVE_INVALID;
        const rmgui__native_op_hooks_t *hooks=&rmgui__native_op_table[command->op];
        rmgui__native_context_t context={.native=g,.store=g->store,.writer=&g->writer,
            .stream=s,.command=command,.resource_map=g->resource_map+first,
            .command_index=i,.scope=scope,.epoch=(uint32_t)i,
            .target=RMGUI_GPU_SLOT_INVALID,.width=s->width,.height=s->height};
        rmgui_native_result_t result=hooks->preflight(&context);
        if (result!=RMGUI_NATIVE_OK) return result;
        ++g->pending_stats.commands[command->op];
    }
    for (size_t i=0;i<s->resource_count;++i) {
        if (s->resources[i].kind!=RMGUI_RESOURCE_SUBSTREAM) continue;
        size_t child_index=g->stream_guard_count;
        rmgui_native_result_t result=preflight(g,s->resources[i].borrowed,depth+1,next_scope);
        if (result!=RMGUI_NATIVE_OK) return result;
        if (g->stream_guards[child_index].capture_dependent)
            guard->capture_dependent=1;
    }
    guard->subtree_end=g->stream_guard_count;
    return RMGUI_NATIVE_OK;
}

static rmgui_native_result_t finish_status(rmgui_native_t *g, rmgui_native_result_t result)
{
    if (g->status.capacity==RMGUI_NATIVE_CAPACITY_NONE)
        g->status.capacity=g->store->capacity;
    g->status.result=result;
    g->status.instances=g->writer.instance_count;
    g->status.resources=g->map_count;
    g->status.images=g->store->texture_count>2 ? g->store->texture_count-2 : 0;
    g->status.upload_bytes=g->store->upload_used;
    if (result==RMGUI_NATIVE_OK) {
        g->status.opcode=RMGUI_CMD_COUNT;
        g->status.command_index=SIZE_MAX;
    }
    return result;
}

static size_t resource_matches(const rmgui_draw_stream_t *s,
    rmgui_resource_kind_t kind, const void *source)
{
    size_t count=0;
    for (size_t i=0;i<s->resource_count;++i) {
        const rmgui_draw_resource_t *r=&s->resources[i];
        if (r->kind==kind && r->borrowed==source) ++count;
        if (r->kind==RMGUI_RESOURCE_SUBSTREAM)
            count+=resource_matches(r->borrowed,kind,source);
    }
    return count;
}

static int sampled_image_valid(sg_image handle, sg_view sampled_view,
    int width, int height, sg_pixel_format format)
{
    if (width<1 || height<1 || sg_query_image_state(handle)!=SG_RESOURCESTATE_VALID ||
        sg_query_view_state(sampled_view)!=SG_RESOURCESTATE_VALID) return 0;
    sg_image_desc image=sg_query_image_desc(handle);
    sg_view_desc view=sg_query_view_desc(sampled_view);
    return image.width==width && image.height==height &&
        image.pixel_format==format && image.sample_count==1 &&
        image.type==SG_IMAGETYPE_2D && image.num_slices==1 &&
        view.texture.image.id==handle.id && view.texture.mip_levels.base==0 &&
        view.texture.mip_levels.count==1 && view.texture.slices.base==0 &&
        view.texture.slices.count==1;
}

static rmgui_native_result_t validate_bindings(const rmgui_native_t *g)
{
    const rmgui_native_prepare_desc_t *f=&g->frame;
    for (size_t i=0;i<f->external_resource_count;++i) {
        const rmgui_native_external_t *e=&f->external_resources[i];
        if ((unsigned)e->representation>RMGUI_NATIVE_R8 || !e->binding.source ||
            !e->binding.source->pixels || e->binding.source->width!=e->binding.width ||
            e->binding.source->height!=e->binding.height ||
            !sampled_image_valid(e->binding.image,e->binding.view,e->binding.width,
                e->binding.height,e->representation==RMGUI_NATIVE_R8 ?
                SG_PIXELFORMAT_R8 : SG_PIXELFORMAT_RGBA8) ||
            !resource_matches(g->stream,RMGUI_RESOURCE_PINNED_RGBA,e->binding.source))
            return RMGUI_NATIVE_INVALID;
        for (size_t j=0;j<i;++j)
            if (f->external_resources[j].binding.source==e->binding.source)
                return RMGUI_NATIVE_INVALID;
    }
    for (size_t i=0;i<f->gpu_only_capture_count;++i) {
        const rmgui_fb_t *output=f->gpu_only_captures[i];
        if (!output || !resource_matches(g->stream,RMGUI_RESOURCE_CAPTURE_RGBA,output))
            return RMGUI_NATIVE_INVALID;
        for (size_t j=0;j<i;++j)
            if (f->gpu_only_captures[j]==output) return RMGUI_NATIVE_INVALID;
    }
    if (f->initial.id || f->initial_view.id) {
        if (!sampled_image_valid(f->initial,f->initial_view,f->width,f->height,
            SG_PIXELFORMAT_RGBA8)) return RMGUI_NATIVE_INVALID;
    }
    return RMGUI_NATIVE_OK;
}

rmgui_native_result_t rmgui_native_prepare(rmgui_native_t *g,
    rmgui_draw_stream_t *stream, const rmgui_native_prepare_desc_t *frame)
{
    if (g) g->status=initial_status();
    if (!g || !stream || !frame || frame->width<=0 || frame->height<=0 ||
        (size_t)frame->width>SIZE_MAX/(size_t)frame->height ||
        frame->gpu_only_capture_count>g->desc.storage.resources ||
        (frame->gpu_only_capture_count && !frame->gpu_only_captures) ||
        frame->external_resource_count>g->desc.storage.resources ||
        (frame->external_resource_count && !frame->external_resources)) return RMGUI_NATIVE_ARGS;
    if (!outside() || g->ready) return finish_status(g,RMGUI_NATIVE_STATE);
    if (g->bound_once && g->bound_frame==sg_query_stats().prev_frame.frame_index) {
        release_stream(stream,0);
        return finish_status(g,RMGUI_NATIVE_STATE);
    }
    g->bound_once=0;
    rmgui_native_cancel(g);
    g->stream=stream; g->frame=*frame;
    g->damage=frame->damage ? *frame->damage : (rmgui_rect_t){0,0,frame->width,frame->height};
    rmgui__gpu_store_begin(g->store);
    rmgui__native_effects_frame_begin(g);
    rmgui__native_field_frame_begin(g);
    rmgui_native_result_t result=validate_stream(g,stream);
    if (result==RMGUI_NATIVE_OK && (stream->width!=frame->width || stream->height!=frame->height))
        result=RMGUI_NATIVE_INVALID;
    if (result==RMGUI_NATIVE_OK) result=validate_bindings(g);
    reset_writer(&g->writer,1);
    uint32_t next_scope=0;
    if (result==RMGUI_NATIVE_OK) result=preflight(g,stream,0,&next_scope);
    if (result==RMGUI_NATIVE_OK) result=rmgui__native_frame_prepare(g);
    finish_status(g,result);
    if (result!=RMGUI_NATIVE_OK) {
        g->plan_valid=0;
        rmgui_native_cancel(g);
        return result;
    }
    g->bound_frame=sg_query_stats().prev_frame.frame_index;
    g->ready=1;
    return RMGUI_NATIVE_OK;
}

static size_t damaged_pixels(const rmgui_native_t *g)
{
    int64_t left=g->damage.x>0 ? g->damage.x : 0;
    int64_t top=g->damage.y>0 ? g->damage.y : 0;
    int64_t right=(int64_t)g->damage.x+g->damage.w;
    int64_t bottom=(int64_t)g->damage.y+g->damage.h;
    if (right>g->frame.width) right=g->frame.width;
    if (bottom>g->frame.height) bottom=g->frame.height;
    if (right<=left || bottom<=top) return 0;
    return (size_t)(right-left)*(size_t)(bottom-top);
}

static void resource_stats(rmgui_native_t *g)
{
    rmgui__gpu_store_stats_t store=rmgui__gpu_store_stats(g->store);
    rmgui_native_stats_t *s=&g->pending_stats;
    s->hashed_bytes=store.hashed_bytes; s->compared_bytes=store.compared_bytes;
    s->glyph_hits=store.glyph_hits; s->glyph_misses=store.glyph_misses;
    s->image_hits=store.resident_hits; s->image_misses=store.resident_misses;
    s->glyph_upload_bytes=store.glyph_upload_bytes;
    s->image_upload_bytes+=store.image_upload_bytes;
    s->staging_upload_bytes+=store.upload_bytes;
    s->pool_slots=store.image_slots+store.mask_slots+store.surface_slots;
    s->pool_slots_used=store.used_slots;
    s->gpu_bytes[0]=store.atlas_bytes; s->gpu_bytes[1]+=store.image_bytes;
    s->gpu_bytes[2]=store.mask_bytes; s->gpu_bytes[5]=store.surface_bytes;
    s->gpu_bytes[7]+=store.staging_bytes+
        2*g->desc.storage.instances*sizeof(rmgui__native_instance_t)+
        g->desc.vertices*sizeof(rmgui__native_vertex_t)+
        g->desc.indices*sizeof(uint32_t)+(g->desc.parameters*4+12)*sizeof(float);
    rmgui__native_effects_resource_stats(g);
    for (unsigned i=0;i<RMGUI_NATIVE_MEMORY_CLASSES;++i)
        s->peak_gpu_bytes[i]=s->gpu_bytes[i]>g->stats.peak_gpu_bytes[i] ?
            s->gpu_bytes[i] : g->stats.peak_gpu_bytes[i];
    s->damage_pixels=damaged_pixels(g);
    s->dependency_pixels+=s->damage_pixels;
}

rmgui_native_result_t rmgui_native_consume(rmgui_native_t *g)
{
    if (!g || !g->ready || !sg_isvalid() || sg_query_pass_state()!=SG_PASSSTATE_RENDER ||
        g->bound_frame!=sg_query_stats().prev_frame.frame_index) return RMGUI_NATIVE_STATE;
    if (!streams_unchanged(g)) return RMGUI_NATIVE_CHANGED;
    rmgui_native_result_t result=validate_bindings(g);
    if (result!=RMGUI_NATIVE_OK) return result;
    rmgui__native_frame_consume(g);
    rmgui__gpu_store_commit(g->store);
    rmgui__native_effects_publish(g);
    resource_stats(g);
    g->pending_stats.submissions=g->stats.submissions+1;
    g->pending_stats.draws+=g->stats.draws;
    g->stats=g->pending_stats;
    memset(g->stream_guards,0,g->stream_guard_count*sizeof *g->stream_guards);
    g->stream_guard_count=0;
    release_stream(g->stream,0); g->stream=NULL; g->ready=0;
    g->bound_once=1; g->bound_frame=sg_query_stats().prev_frame.frame_index;
    return RMGUI_NATIVE_OK;
}

rmgui_native_stats_t rmgui_native_stats(const rmgui_native_t *g)
{
    return g ? g->stats : (rmgui_native_stats_t){0};
}

rmgui_native_status_t rmgui_native_status(const rmgui_native_t *g)
{
    return g ? g->status : initial_status();
}
