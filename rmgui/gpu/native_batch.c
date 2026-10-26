#include "native_frame.h"

static int equal_key(const rmgui__native_run_key_t *a,
    const rmgui__native_run_key_t *b)
{
    return a->program==b->program && a->blend==b->blend && a->target==b->target &&
        a->source==b->source && a->mask==b->mask && a->sampler==b->sampler &&
        a->mask_sampler==b->mask_sampler && a->alpha==b->alpha;
}

rmgui_replay_result_t rmgui__native_batch_append(rmgui__native_context_t *c,
    const rmgui__native_run_key_t *key, size_t first, size_t count, uint32_t classes)
{
    rmgui__native_writer_t *w=c->writer;
    if (!count) return RMGUI_REPLAY_OK;
    if (w->counting) return RMGUI_REPLAY_OK;
    rmgui__native_run_t *last=w->run_count ? &w->runs[w->run_count-1] : NULL;
    if (last && w->pass_count) {
        const rmgui__native_pass_t *pass=&w->passes[w->pass_count-1];
        if (pass->first_run+pass->run_count==w->run_count) last=NULL;
    }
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
