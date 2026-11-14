#include "native_frame.h"
#include "native_blur.h"

static int equal_key(const rmgui__native_run_key_t *a,
    const rmgui__native_run_key_t *b)
{
    return a->program==b->program && a->blend==b->blend && a->target==b->target &&
        a->source==b->source && a->mask==b->mask && a->sampler==b->sampler &&
        a->mask_sampler==b->mask_sampler && a->alpha==b->alpha;
}

/* Layer and shadow composites of equal-geometry surfaces share one draw: the
 * run records up to RMGUI_NATIVE_SURFACE_SOURCES sources and each instance
 * stores which of them it samples. */
static int surface_composite(const rmgui__native_writer_t *w,
    const rmgui__native_run_key_t *key,size_t first,size_t count)
{
    if (count!=1 || key->program!=RMGUI_NATIVE_PROGRAM_BLUR || key->mask!=RMGUI_GPU_SLOT_WHITE ||
        !w->instances || first>=w->instance_count) return 0;
    unsigned kind=w->instances[first].flags&RMGUI_NATIVE_KIND_MASK;
    return kind==RMGUI_NATIVE_SURFACE_AFFINE || kind==RMGUI_NATIVE_SURFACE_SHADOW;
}

static int equal_except_source(const rmgui__native_run_key_t *a,
    const rmgui__native_run_key_t *b)
{
    return a->program==b->program && a->blend==b->blend && a->target==b->target &&
        a->mask==b->mask && a->sampler==b->sampler &&
        a->mask_sampler==b->mask_sampler && a->alpha==b->alpha;
}

static int same_geometry(rmgui__gpu_store_t *store,rmgui__gpu_slot_id a,rmgui__gpu_slot_id b)
{
    rmgui__gpu_store_view_t va,vb;
    if (!rmgui__gpu_store_view(store,a,&va) || !rmgui__gpu_store_view(store,b,&vb)) return 0;
    return va.allocated_width==vb.allocated_width && va.allocated_height==vb.allocated_height &&
        va.width==vb.width && va.height==vb.height && va.v_up==vb.v_up &&
        va.representation==vb.representation;
}

/* Index of key->source in the run, adding it when the run has room and the
 * geometry matches; -1 when this composite needs a run of its own. */
static int surface_source(rmgui__gpu_store_t *store,rmgui__native_run_t *run,
    const rmgui__native_run_key_t *key)
{
    for (uint32_t i=0;i<run->source_count;++i) if (run->sources[i]==key->source) return (int)i;
    if (run->source_count==RMGUI_NATIVE_SURFACE_SOURCES ||
        !same_geometry(store,run->sources[0],key->source)) return -1;
    run->sources[run->source_count]=key->source;
    return (int)run->source_count++;
}

/* Carry only bounded OVER spans through the adjacent shader. Painter order,
 * per-instance clip/coverage and fixed-function blending stay unchanged; large
 * cheap spans keep the smaller shader instead of paying the carrier's fill cost. */
static int cheap_bridge(const rmgui__native_writer_t *w,size_t first,size_t count)
{
    if (!w->instances || count>256 || first>w->instance_count ||
        count>w->instance_count-first) return 0;
    float area=0;
    for (size_t i=first;i<first+count;++i) {
        const rmgui__native_instance_t *v=&w->instances[i];
        if ((v->flags&RMGUI_NATIVE_KIND_MASK)>RMGUI_NATIVE_QUAD_GLYPH) return 0;
        float left=v->rect[0]>v->clip[0] ? v->rect[0] : v->clip[0];
        float top=v->rect[1]>v->clip[1] ? v->rect[1] : v->clip[1];
        float right=v->rect[0]+v->rect[2],bottom=v->rect[1]+v->rect[3];
        if (right>v->clip[2]) right=v->clip[2];
        if (bottom>v->clip[3]) bottom=v->clip[3];
        if (right>left && bottom>top) area+=(right-left)*(bottom-top);
        if (area>65536.0f) return 0;
    }
    return 1;
}

static int carries_cheap(rmgui__native_program_t program)
{
    return program==RMGUI_NATIVE_PROGRAM_PAINT || program==RMGUI_NATIVE_PROGRAM_FIELD ||
        program==RMGUI_NATIVE_PROGRAM_GEOMETRY;
}

static void promote_cheap(rmgui__native_writer_t *w,size_t first,size_t count,
    rmgui__native_program_t program)
{
    for (size_t i=first;i<first+count;++i) {
        rmgui__native_instance_t *v=&w->instances[i];
        if (program==RMGUI_NATIVE_PROGRAM_PAINT) {
            v->p0[1]=v->p0[0];
            v->p0[0]=-(float)((v->flags&RMGUI_NATIVE_KIND_MASK)+1u);
        } else {
            v->flags=(v->flags&~255u)|((v->flags&255u)+8u);
            v->p1[2]=v->rect[2]; v->p1[3]=v->rect[3];
        }
    }
}

rmgui_native_result_t rmgui__native_batch_append(rmgui__native_context_t *c,
    const rmgui__native_run_key_t *key, size_t first, size_t count, uint32_t classes)
{
    rmgui__native_writer_t *w=c->writer;
    if (!count) return RMGUI_NATIVE_OK;
    if (w->counting) return RMGUI_NATIVE_OK;
    rmgui__native_run_t *last=w->run_count ? &w->runs[w->run_count-1] : NULL;
    if (w->run_count<=w->run_boundary) last=NULL;
    rmgui__native_run_key_t effective=*key;
    if (last && last->first+last->count==first &&
        last->key.target==key->target && last->key.blend==RMGUI_NATIVE_BLEND_OVER &&
        key->blend==RMGUI_NATIVE_BLEND_OVER) {
        if (last->key.program==RMGUI_NATIVE_PROGRAM_CHEAP && carries_cheap(key->program) &&
            cheap_bridge(w,last->first,last->count)) {
            promote_cheap(w,last->first,last->count,key->program);
            last->key=*key;
        } else if (carries_cheap(last->key.program) && key->program==RMGUI_NATIVE_PROGRAM_CHEAP &&
            cheap_bridge(w,first,count)) {
            promote_cheap(w,first,count,last->key.program);
            effective=last->key;
        }
    }
    key=&effective;
    if (last && last->source_count && last->first+last->count==first &&
        key->blend==RMGUI_NATIVE_BLEND_PREMULTIPLIED &&
        surface_composite(w,key,first,count) && equal_except_source(&last->key,key)) {
        int index=surface_source(c->store,last,key);
        if (index>=0) {
            w->instances[first].resource=(uint32_t)index;
            last->count+=count; last->class_mask|=classes;
            return RMGUI_NATIVE_OK;
        }
    }
    if (last && last->first+last->count==first && equal_key(&last->key,key)) {
        last->count+=count; last->class_mask|=classes;
        return RMGUI_NATIVE_OK;
    }
    if (last) {
        unsigned reason=last->key.target!=key->target ? 3 :
            last->key.program!=key->program ? 2 : last->key.blend!=key->blend ? 0 : 1;
        ++c->native->pending_stats.flushes[reason];
    }
    rmgui__native_run_t run={.key=*key,.first=first,.count=count,.class_mask=classes};
    if (surface_composite(w,key,first,count)) { run.source_count=1; run.sources[0]=key->source; }
    rmgui_native_result_t result=rmgui__native_write_run(w,&run);
    if (result!=RMGUI_NATIVE_OK) {
        ++c->native->pending_stats.flushes[4];
        c->native->status.capacity=RMGUI_NATIVE_CAPACITY_INSTANCES;
    }
    return result;
}
