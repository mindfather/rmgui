#include "native_internal.h"
#include "native_effects.h"
#include "mask.h"
#include "target_source_internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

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
    w->compact_count=0;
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
rmgui_native_result_t rmgui__native_write_instances(rmgui__native_writer_t *w,
    size_t count,rmgui__native_instance_t **out)
{
    if (!w || !out) return RMGUI_NATIVE_ARGS;
    size_t first;
    rmgui_native_result_t result=reserve(w->instance_capacity,&w->instance_count,count,&first);
    if (result==RMGUI_NATIVE_OK)
        *out=w->counting ? NULL : rmgui__native_data(w,rmgui__native_offset(w,first));
    return result;
}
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
    if (result==RMGUI_NATIVE_OK && !w->counting) {
        w->runs[first]=*run;
        w->runs[first].instance_offset=rmgui__native_offset(w,run->first);
        if (rmgui__native_compact(run->key.program)) w->compact_count+=run->count;
    }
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
static int add_bytes(size_t *sum, size_t count, size_t stride)
{
    if (count && stride>(SIZE_MAX-*sum)/count) return 0;
    *sum+=count*stride;
    return 1;
}

static rmgui_native_result_t storage_layout(const rmgui_native_desc_t *d,
    const rmgui_native_profile_t *profile, size_t limit, rmgui__native_storage_layout_t *out)
{
    if (!d || !out || !capacities_valid(d)) return RMGUI_NATIVE_ARGS;
    rmgui__gpu_store_layout_t pools;
    rmgui_native_result_t result=rmgui__gpu_store_layout(&d->storage,limit,&pools);
    if (result!=RMGUI_NATIVE_OK) return result;
    rmgui__native_storage_layout_t l={0};
    l.parameter_rows=(d->parameters+RMGUI_NATIVE_PARAMETER_WIDTH-1)/RMGUI_NATIVE_PARAMETER_WIDTH;
    if (limit<RMGUI_NATIVE_RAMP_WIDTH || l.parameter_rows>limit)
        return RMGUI_NATIVE_STORAGE_EXHAUSTED;
    l.ramp_rows=d->parameters/2+1;
    if (l.ramp_rows>limit) l.ramp_rows=limit;
    if (d->storage.gradient_ramp_rows && l.ramp_rows>d->storage.gradient_ramp_rows)
        l.ramp_rows=d->storage.gradient_ramp_rows;
    l.root_width=pools.root_width; l.root_height=pools.root_height;
    l.instance_bytes=d->storage.instances*sizeof(rmgui__native_instance_t);
    l.vertex_bytes=d->vertices*sizeof(rmgui__native_vertex_t);
    l.index_bytes=d->indices*sizeof(uint32_t);
    l.parameter_buffer_bytes=d->parameters*4*sizeof(float);
    l.profile=profile ? *profile : (rmgui_native_profile_t){
        .retained_vertex_bytes=l.instance_bytes,
        .retained_index_bytes=l.index_bytes<4096 ? l.index_bytes : 4096};
    if (l.profile.retained_vertex_bytes>INT_MAX || l.profile.retained_vertex_bytes%4 ||
        l.profile.retained_index_bytes>INT_MAX || l.profile.retained_index_bytes%4)
        return RMGUI_NATIVE_ARGS;
    l.image_staging_bytes=l.profile.nearest_only ? 0 : pools.image_staging_bytes;
    if (!add_bytes(&l.parameter_bytes,l.parameter_rows,RMGUI_NATIVE_PARAMETER_WIDTH*4*sizeof(float)) ||
        !add_bytes(&l.ramp_bytes,l.ramp_rows,RMGUI_NATIVE_RAMP_WIDTH*4))
        return RMGUI_NATIVE_ARGS;
    l.gpu_bytes[1]=4;
    size_t *geometry=&l.gpu_bytes[7];
    size_t root_bytes=0;
    if (!add_bytes(&root_bytes,(size_t)l.root_width,(size_t)l.root_height) ||
        root_bytes>SIZE_MAX/4) return RMGUI_NATIVE_ARGS;
    root_bytes*=4;
    if (!add_bytes(&l.gpu_bytes[0],(size_t)d->storage.atlas_width,(size_t)d->storage.atlas_height) ||
        !add_bytes(&l.gpu_bytes[1],pools.texels[0],l.profile.nearest_only ? 4 : 12) ||
        !add_bytes(&l.gpu_bytes[2],pools.texels[1],1) ||
        !add_bytes(&l.gpu_bytes[5],pools.texels[2],4) ||
        !add_bytes(geometry,l.instance_bytes,1) ||
        !add_bytes(geometry,l.profile.retained_vertex_bytes,1) ||
        !add_bytes(geometry,l.profile.retained_index_bytes,1) ||
        !add_bytes(geometry,l.vertex_bytes,1) ||
        !add_bytes(geometry,l.index_bytes,1) ||
        !add_bytes(geometry,l.parameter_buffer_bytes,1) ||
        !add_bytes(geometry,d->storage.upload_bytes,2) ||
        !add_bytes(geometry,l.image_staging_bytes,1) ||
        !add_bytes(geometry,l.parameter_bytes,1) ||
        !add_bytes(geometry,l.ramp_bytes,2) ||
        !add_bytes(geometry,root_bytes,1) ||
        !add_bytes(geometry,1,sizeof(rmgui__native_instance_t)) ||
        !add_bytes(geometry,RMGUI_NATIVE_CORNER_BUFFERS,RMGUI_NATIVE_CORNER_BYTES))
        return RMGUI_NATIVE_ARGS;
    size_t total=0;
    for (unsigned i=0;i<RMGUI_NATIVE_MEMORY_CLASSES;++i)
        if (!add_bytes(&total,l.gpu_bytes[i],1)) return RMGUI_NATIVE_ARGS;
    *out=l;
    return RMGUI_NATIVE_OK;
}

rmgui_native_result_t rmgui_native_storage_bytes(const rmgui_native_desc_t *desc,
    size_t max_image_size_2d, size_t out_bytes[RMGUI_NATIVE_MEMORY_CLASSES])
{
    return rmgui_native_storage_bytes_profile(desc,NULL,max_image_size_2d,out_bytes);
}

rmgui_native_result_t rmgui_native_storage_bytes_profile(const rmgui_native_desc_t *desc,
    const rmgui_native_profile_t *profile, size_t max_image_size_2d,
    size_t out_bytes[RMGUI_NATIVE_MEMORY_CLASSES])
{
    if (!out_bytes) return RMGUI_NATIVE_ARGS;
    rmgui__native_storage_layout_t layout;
    rmgui_native_result_t result=storage_layout(desc,profile,max_image_size_2d,&layout);
    if (result==RMGUI_NATIVE_OK) memcpy(out_bytes,layout.gpu_bytes,sizeof layout.gpu_bytes);
    return result;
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
    const rmgui__native_storage_layout_t *l=&g->storage_layout;
    /* Index storage must stay separate on WebGL2. */
    if (l->profile.retained_vertex_bytes) {
        g->instance_retained=sg_make_buffer(&(sg_buffer_desc){
            .size=l->profile.retained_vertex_bytes,.usage={.vertex_buffer=true,.copy_dst=true}});
        if (sg_query_buffer_state(g->instance_retained)!=SG_RESOURCESTATE_VALID)
            return RMGUI_NATIVE_BACKEND;
    }
    if (l->profile.retained_index_bytes) {
        g->index_retained=sg_make_buffer(&(sg_buffer_desc){
            .size=l->profile.retained_index_bytes,.usage={.index_buffer=true,.copy_dst=true}});
        if (sg_query_buffer_state(g->index_retained)!=SG_RESOURCESTATE_VALID)
            return RMGUI_NATIVE_BACKEND;
    }
    g->instance_transient=sg_make_buffer(&(sg_buffer_desc){
        .size=l->instance_bytes,
        .usage={.vertex_buffer=true,.write_transient=true,.copy_src=true}});
    g->instance_buffer=g->instance_transient;
    g->vertex_buffer=sg_make_buffer(&(sg_buffer_desc){
        .size=l->vertex_bytes,
        .usage={.vertex_buffer=true,.write_transient=true,.copy_src=true}});
    g->index_buffer=sg_make_buffer(&(sg_buffer_desc){
        .size=l->index_bytes,
        .usage={.index_buffer=true,.write_transient=true,.copy_src=true}});
    g->parameter_buffer=sg_make_buffer(&(sg_buffer_desc){
        .size=l->parameter_buffer_bytes,
        .usage={.staging_buffer=true,.copy_src=true,.write_transient=true}});
    return sg_query_buffer_state(g->instance_buffer)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(g->vertex_buffer)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(g->index_buffer)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(g->parameter_buffer)==SG_RESOURCESTATE_VALID ?
        RMGUI_NATIVE_OK : RMGUI_NATIVE_BACKEND;
}

rmgui_native_result_t rmgui_native_create(rmgui_native_t **out,
    const rmgui_native_desc_t *desc)
{
    return rmgui_native_create_profile(out,desc,NULL);
}

rmgui_native_result_t rmgui_native_create_profile(rmgui_native_t **out,
    const rmgui_native_desc_t *desc, const rmgui_native_profile_t *profile)
{
    if (!out || !desc || !capacities_valid(desc)) return RMGUI_NATIVE_ARGS;
    if (!outside()) return RMGUI_NATIVE_STATE;
    rmgui__native_storage_layout_t layout;
    rmgui_native_result_t result=storage_layout(desc,profile,
        (size_t)sg_query_limits().max_image_size_2d,&layout);
    if (result!=RMGUI_NATIVE_OK) return result;
    rmgui_native_t *g=calloc(1,sizeof *g);
    if (!g) return RMGUI_NATIVE_BACKEND;
    g->desc=*desc;
    g->storage_layout=layout;
    g->status=initial_status();
    result=rmgui__gpu_store_create(&g->store,&desc->storage);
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
    if (g->index_retained.id) sg_destroy_buffer(g->index_retained);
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
    return !bytes || rmgui__target_pinned_hash(r,bytes,&g->store->hashed_bytes)==r->hash;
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
    /* Only flat, dependency-free plans are cached. Reuse their successful
     * capacity preflight, not bindings: those still have to be resolved and
     * checked against the plan before any encoded data can be reused. */
    const rmgui__native_plan_key_t *plan=&g->plan_key;
    int counted=!depth && g->plan_valid && !g->frame.initial.id &&
        !g->frame.initial_view.id && !g->frame.external_resource_count &&
        !g->frame.gpu_only_capture_count && plan->width==s->width && plan->height==s->height &&
        plan->transparent_initial==g->frame.transparent_initial &&
        plan->commands==guard->commands && plan->payload==guard->payload &&
        plan->resources==guard->resources &&
        plan->damage.x==g->damage.x && plan->damage.y==g->damage.y &&
        plan->damage.w==g->damage.w && plan->damage.h==g->damage.h;
    for (size_t i=0;i<s->resource_count;++i) {
        g->resource_map[first+i]=RMGUI_GPU_SLOT_INVALID;
        const rmgui_draw_resource_t *r=&s->resources[i];
        if (r->kind==RMGUI_RESOURCE_CAPTURE_RGBA || r->kind==RMGUI_RESOURCE_SUBSTREAM ||
            ((r->kind==RMGUI_RESOURCE_PINNED_RGBA || r->kind==RMGUI_RESOURCE_PINNED_MASK) &&
             !r->stamp)) counted=0;
        if (s->resources[i].kind==RMGUI_RESOURCE_CAPTURE_RGBA &&
            s->resources[i].offset==SIZE_MAX) guard->capture_dependent=1;
    }
    if (counted) {
        guard->subtree_end=g->stream_guard_count;
        memcpy(g->pending_stats.commands,g->plan_stats.commands,sizeof g->pending_stats.commands);
        return RMGUI_NATIVE_OK;
    }
    for (size_t i=0;i<s->command_count;++i) {
        const rmgui_draw_command_t *command=&s->commands[i];
        g->status.opcode=command->op; g->status.command_index=i;
        if (command->op>=RMGUI_CMD_COUNT || command->op>=RMGUI_NATIVE_OPCODE_CAPACITY)
            return RMGUI_NATIVE_INVALID;
        const rmgui__native_op_hooks_t *hooks=&rmgui__native_op_table[command->op];
        if (hooks->preflight==NULL || hooks->encode==NULL)
            return RMGUI_NATIVE_REFUSED;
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
    /* Keep the full demand with the plan, even if its first prepare is
     * cancelled and the next identical frame can skip counting. */
    if (!depth) {
        g->demand=(rmgui_native_high_water_t){.instances=g->writer.instance_count,
            .vertices=g->writer.vertex_count,.indices=g->writer.index_count,
            .parameters=g->writer.parameter_count,.runs=g->writer.run_count,
            .passes=g->writer.pass_count,.dependencies=g->writer.dependency_count};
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

static int has_resource(const rmgui_draw_stream_t *s,
    rmgui_resource_kind_t kind, const void *source)
{
    for (size_t i=0;i<s->resource_count;++i) {
        const rmgui_draw_resource_t *r=&s->resources[i];
        if (r->kind==kind && r->borrowed==source) return 1;
        if (r->kind==RMGUI_RESOURCE_SUBSTREAM && has_resource(r->borrowed,kind,source))
            return 1;
    }
    return 0;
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
            !has_resource(g->stream,RMGUI_RESOURCE_PINNED_RGBA,e->binding.source))
            return RMGUI_NATIVE_INVALID;
        for (size_t j=0;j<i;++j)
            if (f->external_resources[j].binding.source==e->binding.source)
                return RMGUI_NATIVE_INVALID;
    }
    for (size_t i=0;i<f->gpu_only_capture_count;++i) {
        const rmgui_fb_t *output=f->gpu_only_captures[i];
        if (!output || !has_resource(g->stream,RMGUI_RESOURCE_CAPTURE_RGBA,output))
            return RMGUI_NATIVE_INVALID;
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

static void resource_stats(rmgui_native_t *g, size_t pixels)
{
    const rmgui__gpu_store_t *store=g->store;
    rmgui_native_stats_t *s=&g->pending_stats;
    s->hashed_bytes=store->hashed_bytes; s->compared_bytes=store->compared_bytes;
    s->glyph_hits=store->glyph_hits; s->glyph_misses=store->glyph_misses;
    s->image_hits=store->resident_hits; s->image_misses=store->resident_misses;
    s->glyph_upload_bytes=store->glyph_upload_bytes;
    s->image_upload_bytes+=store->image_upload_bytes;
    s->staging_upload_bytes+=store->upload_used;
    s->pool_slots=store->slot_count;
    s->pool_slots_used=store->used_slots;
    memcpy(s->gpu_bytes,g->storage_layout.gpu_bytes,sizeof s->gpu_bytes);
    rmgui__native_effects_resource_stats(g);
    for (unsigned i=0;i<RMGUI_NATIVE_MEMORY_CLASSES;++i)
        s->peak_gpu_bytes[i]=s->gpu_bytes[i]>g->stats.peak_gpu_bytes[i] ?
            s->gpu_bytes[i] : g->stats.peak_gpu_bytes[i];
    s->damage_pixels=pixels;
    s->dependency_pixels+=s->damage_pixels;
}

static void record_demand(rmgui_native_t *g)
{
    rmgui_native_high_water_t *peak=&g->high_water;
    const rmgui__native_writer_t *w=&g->writer;
#define PEAK(field, value) do { \
    size_t n=(value); \
    if (g->demand.field>n) n=g->demand.field; \
    if (n>peak->field) peak->field=n; \
} while (0)
    PEAK(instances,w->instance_count);
    PEAK(vertices,w->vertex_count);
    PEAK(indices,w->index_count);
    PEAK(parameters,w->parameter_count);
    PEAK(runs,w->run_count);
    PEAK(passes,w->pass_count);
    PEAK(dependencies,w->dependency_count);
    PEAK(resources,g->map_count);
    PEAK(image_resources,g->store->texture_count-2);
    PEAK(upload_bytes,g->store->upload_used);
    if (g->plan_valid) {
        PEAK(retained_vertex_bytes,rmgui__native_instance_bytes(w)+w->vertex_count*sizeof *w->vertices);
        PEAK(retained_index_bytes,w->index_count*sizeof *w->indices);
    }
#undef PEAK
}

rmgui_native_high_water_t rmgui_native_high_water(const rmgui_native_t *g)
{
    return g ? g->high_water : (rmgui_native_high_water_t){0};
}

static rmgui_native_result_t consume(rmgui_native_t *g, const sg_pass *output,
    const rmgui_rect_t *regions, size_t count)
{
    if (!g || !g->ready || !sg_isvalid() ||
        sg_query_pass_state()!=(output ? SG_PASSSTATE_NONE : SG_PASSSTATE_RENDER) ||
        g->bound_frame!=sg_query_stats().prev_frame.frame_index) return RMGUI_NATIVE_STATE;
    size_t pixels=count ? 0 : damaged_pixels(g);
    if (count && (!regions || count>8 || output->action.colors[0].load_action!=SG_LOADACTION_LOAD))
        return RMGUI_NATIVE_ARGS;
    for (size_t i=0;i<count;++i) {
        rmgui_rect_t r=regions[i],d=g->damage;
        if (r.w<=0 || r.h<=0 || r.x<d.x || r.y<d.y ||
            (int64_t)r.x+r.w>d.x+d.w || (int64_t)r.y+r.h>d.y+d.h)
            return RMGUI_NATIVE_ARGS;
        for (size_t j=0;j<i;++j) {
            rmgui_rect_t overlap=rmgui_rect_intersect(r,regions[j]);
            if (overlap.w>0 && overlap.h>0) return RMGUI_NATIVE_ARGS;
        }
        pixels+=(size_t)r.w*r.h;
    }
    if (!streams_unchanged(g)) return RMGUI_NATIVE_CHANGED;
    rmgui_native_result_t result=validate_bindings(g);
    if (result!=RMGUI_NATIVE_OK) return result;
    rmgui__native_frame_consume(g,output,regions,count);
    rmgui__gpu_store_commit(g->store);
    rmgui__native_effects_publish(g);
    resource_stats(g,pixels);
    record_demand(g);
    g->pending_stats.submissions=g->stats.submissions+1;
    g->pending_stats.draws+=g->stats.draws;
    g->stats=g->pending_stats;
    memset(g->stream_guards,0,g->stream_guard_count*sizeof *g->stream_guards);
    g->stream_guard_count=0;
    release_stream(g->stream,0); g->stream=NULL; g->ready=0;
    g->bound_once=1; g->bound_frame=sg_query_stats().prev_frame.frame_index;
    return RMGUI_NATIVE_OK;
}
rmgui_native_result_t rmgui_native_consume(rmgui_native_t *g)
{
    return consume(g,NULL,NULL,0);
}

rmgui_native_result_t rmgui_native_begin_and_consume(rmgui_native_t *g,
    const sg_pass *output, const rmgui_rect_t *regions, size_t region_count)
{
    if (!output || output->compute) return RMGUI_NATIVE_ARGS;
    return consume(g,output,regions,region_count);
}


rmgui_native_stats_t rmgui_native_stats(const rmgui_native_t *g)
{
    return g ? g->stats : (rmgui_native_stats_t){0};
}

rmgui_native_status_t rmgui_native_status(const rmgui_native_t *g)
{
    return g ? g->status : initial_status();
}
