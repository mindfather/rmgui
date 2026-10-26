#include "native_frame.h"

static int equal_key(const rmgui__native_run_key_t *a,
    const rmgui__native_run_key_t *b)
{
    return a->program==b->program && a->blend==b->blend && a->target==b->target &&
        a->source==b->source && a->mask==b->mask && a->sampler==b->sampler &&
        a->mask_sampler==b->mask_sampler && a->alpha==b->alpha;
}

static int cheap_bridge(const rmgui__native_writer_t *w,size_t first,size_t count)
{
    if (!w->instances || count>256 || first>w->instance_count ||
        count>w->instance_count-first) return 0;
    float area=0;
    for (size_t i=first;i<first+count;++i) {
        const rmgui__native_instance_t *v=&w->instances[i];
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

static void promote_cheap(rmgui__native_writer_t *w,size_t first,size_t count)
{
    for (size_t i=first;i<first+count;++i) {
        rmgui__native_instance_t *v=&w->instances[i];
        v->p0[1]=v->p0[0];
        v->p0[0]=-(float)((v->flags&RMGUI_NATIVE_KIND_MASK)+1u);
    }
}

rmgui_replay_result_t rmgui__native_batch_append(rmgui__native_context_t *c,
    const rmgui__native_run_key_t *key, size_t first, size_t count, uint32_t classes)
{
    rmgui__native_writer_t *w=c->writer;
    if (!count) return RMGUI_REPLAY_OK;
    if (w->counting) return RMGUI_REPLAY_OK;
    rmgui__native_run_t *last=w->run_count ? &w->runs[w->run_count-1] : NULL;
    if (w->run_count<=w->run_boundary) last=NULL;
    rmgui__native_run_key_t effective=*key;
    if (last && last->first+last->count==first &&
        last->key.target==key->target && last->key.blend==RMGUI_NATIVE_BLEND_OVER &&
        key->blend==RMGUI_NATIVE_BLEND_OVER) {
        if (last->key.program==RMGUI_NATIVE_PROGRAM_CHEAP && key->program==RMGUI_NATIVE_PROGRAM_PAINT &&
            cheap_bridge(w,last->first,last->count)) {
            promote_cheap(w,last->first,last->count);
            last->key=*key;
        } else if (last->key.program==RMGUI_NATIVE_PROGRAM_PAINT && key->program==RMGUI_NATIVE_PROGRAM_CHEAP &&
            cheap_bridge(w,first,count)) {
            promote_cheap(w,first,count);
            effective=last->key;
        }
    }
    key=&effective;
    if (last && last->first+last->count==first && equal_key(&last->key,key)) {
        last->count+=count; last->class_mask|=classes;
        return RMGUI_REPLAY_OK;
    }
    if (last) {
        unsigned reason=last->key.target!=key->target ? 3 :
            last->key.program!=key->program ? 2 : last->key.blend!=key->blend ? 0 : 1;
        ++c->native->pending_stats.flushes[reason];
    }
    rmgui__native_run_t run={.key=*key,.first=first,.count=count,.class_mask=classes};
    rmgui_replay_result_t result=rmgui__native_write_run(w,&run);
    if (result!=RMGUI_REPLAY_OK) {
        ++c->native->pending_stats.flushes[4];
        c->native->status.capacity=RMGUI_REPLAY_CAPACITY_INSTANCES;
    }
    return result;
}
