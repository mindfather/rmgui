#include "gui_compare_reconcile.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static gui_reconcile_storage storage;
static struct {
    gui_record_m m[84];
    gui_record_e e[2048];
    gui_record_a a[8192];
    gui_record_f f[8192];
    gui_record_c c[128];
    gui_record_p p[5];
    gui_record_l l[64];
    gui_record_v v[128];
    unsigned ne,na,nf,nc,np,nl,nv,scene,qualification,dpr;
    char library;
} data;
static unsigned checks, failures;
static const char *group;
static struct { gui_record_family family; unsigned row, field; const char *value; } corruption;
static unsigned emitted_row;
static const uint16_t event_counts[2][3] = {{435,106,1169},{467,106,1175}};
static const uint8_t checkpoint_counts[2][3] = {{112,13,118},{124,16,126}};
static const uint8_t epoch_counts[] = {3,2,5};
static const uint64_t digests[] = {UINT64_C(0x7959df7474ab9778),
    UINT64_C(0x592587dc4dc7a4ab),UINT64_C(0x04375437881385d6)};

static void expect(int value, const char *name)
{
    ++checks;
    if (!value) { ++failures; fprintf(stderr,"FAIL reconcile %s: %s\n",group,name); }
}

static gui_record_o64 o64(uint64_t n) { gui_record_o64 v = {1,n}; return v; }
static gui_record_o16 o16(unsigned n) { gui_record_o16 v = {1,(uint16_t)n}; return v; }
static gui_record_o8 o8(unsigned n) { gui_record_o8 v = {1,(uint8_t)n}; return v; }
static gui_record_oi32 oi32(int32_t n) { gui_record_oi32 v = {1,n}; return v; }
static uint64_t epoch_origin(unsigned epoch)
{
    return UINT64_C(1000000000) + epoch*UINT64_C(11000000000);
}

static void state(gui_record_state *s, unsigned scene)
{
    memset(s,0,sizeof *s);
    s->scene = "CDW"[scene];
    if (!scene) {
        gui_record_controls *c = &s->value.controls;
        c->text.present = 1; c->text.value.length = 2;
        c->text.value.data[0] = 'a'; c->text.value.data[1] = 'b';
        c->byte_len = c->caret_byte = c->anchor_byte = c->selection_lo_byte = c->selection_hi_byte = o16(2);
        c->focus = c->hover = c->pressed = c->capture = o8(0);
        c->activation_count.present = c->checkbox.present = 1;
        c->slider_q256 = c->pointer_x_q256 = c->pointer_y_q256 = oi32(0);
        c->buttons.present = c->mods.present = c->caret_visible.present = c->blink_enabled.present = 1;
    } else if (scene == 1) {
        gui_record_document *d = &s->value.document;
        d->offset_x_q256 = d->offset_y_q256 = d->content_height_q256 = oi32(0);
        d->viewport_rect.present = 1;
        d->focus = d->hover = d->capture = o8(0);
        d->pointer_x_q256 = d->pointer_y_q256 = oi32(0);
        d->buttons.present = d->mods.present = 1;
        d->first_visible_row = d->last_visible_row = o8(0);
    } else {
        gui_record_dense *w = &s->value.dense;
        w->rectangles_present = w->bottom_to_top_present = 1;
        for (unsigned i = 0; i < 24; ++i) {
            w->rectangles[i].x = (int32_t)i;
            w->rectangles[i].width = w->rectangles[i].height = 256;
            w->bottom_to_top[i] = (uint8_t)i;
        }
        w->step = o16(0); w->animating = o8(0);
        w->pointer_x_q256 = w->pointer_y_q256 = oi32(0);
        w->buttons.present = w->mods.present = 1;
    }
}

static void add_event(unsigned kind, int epoch, unsigned primary, uint64_t scheduled)
{
    unsigned id = ++data.ne;
    gui_record_e *e = &data.e[id-1];
    e->event_id = (uint16_t)id; e->kind = (uint8_t)kind;
    e->primary = (uint8_t)primary;
    if (epoch >= 0) e->epoch = o8((unsigned)epoch);
    e->scheduled_ns = scheduled; e->post_ns = o64(scheduled+10);
    if (kind != 7) e->flush_ns = o64(scheduled+40);
    e->receipt_ns = o64(scheduled+20); e->applied_ns = o64(scheduled+30);
    e->generation = o16(1); e->state_digest = o64(digests[data.scene]);
    e->applied_frontier = o16(id); e->callback_count = 1;
    e->disposition = primary || kind == 8 ? 4 : 7;
    if (e->disposition == 4) { e->frame_id = o16(id); e->complete_ns = o64(scheduled+90); }
    gui_record_a *a = &data.a[data.na++];
    a->event_id = (uint16_t)id; a->raw_receipt_sequence = (uint16_t)data.na;
    a->action_index = (uint8_t)(kind != 8); a->type = (uint8_t)(kind == 8 ? 11 : 15);
    a->receipt_ns = scheduled+20;
    gui_record_f *f = &data.f[data.nf++];
    f->frame_id = (uint16_t)id; f->generation = 1; f->frontier = (uint16_t)id;
    f->width = (uint16_t)((kind == 8 && id == event_counts[data.qualification][data.scene]-1u ?
        1280 : 1180)*data.dpr);
    f->height = (uint16_t)((kind == 8 && id == event_counts[data.qualification][data.scene]-1u ?
        820 : 760)*data.dpr);
    f->dpr256 = (uint16_t)(data.dpr*256);
    f->sync_ns = o64(scheduled+30); f->record_end_ns = o64(scheduled+50);
    if (data.library == 'Q') f->present_queue_ns = o64(scheduled+60);
    else { f->present_call_ns = o64(scheduled+60); f->present_return_ns = o64(scheduled+70); }
    f->fence_ns = o64(scheduled+80); f->wait_begin_ns = o64(scheduled+85);
    f->complete_ns = o64(scheduled+90); f->status = 2; f->context_matches = 1;
    f->state_digest = digests[data.scene];
}

static void active_events(void)
{
    static const unsigned hover_ms[] = {0,40,70,110,140,170,210,240,280,320,350,470,510,550,590,630,700,740,800,840};
    static const unsigned hover_kind[] = {1,2,3,1,2,3,1,2,1,1,3,4,5,4,5,1,1,1,4,5};
    static const unsigned hover_primary[] = {0,0,1,0,0,1,0,1,1,1,0,1,1,1,1,0,0,0,1,1};
    static const unsigned edit_ms[] = {0,20,40,80,120,160,180,200,220,240,260,280,300,320,360,380,400,500,540,640,760,800,840};
    static const unsigned edit_kind[] = {1,2,3,4,5,4,4,4,4,4,4,4,4,4,5,5,5,4,4,5,4,4,4};
    static const unsigned dense_ms[] = {0,40,80,250,500,540,580,800};
    static const unsigned dense_kind[] = {1,2,3,1,1,2,3,1};
    if (data.scene == 0) {
        for (unsigned cycle = 0; cycle < 10; ++cycle)
            for (unsigned j = 0; j < 20; ++j)
                add_event(hover_kind[j],1,hover_primary[j],epoch_origin(1)+(cycle*1000+hover_ms[j])*UINT64_C(1000000));
        for (unsigned cycle = 0; cycle < 10; ++cycle)
            for (unsigned j = 0; j < 23; ++j)
                add_event(edit_kind[j],2,j>=3,epoch_origin(2)+(cycle*1000+edit_ms[j])*UINT64_C(1000000));
        if (data.qualification) {
            for (unsigned j = 0; j < 24; ++j) {
                unsigned source = j < 19 ? j : (j == 19 ? 18 : j-1);
                add_event(edit_kind[source],-1,0,UINT64_C(35000000000)+j*UINT64_C(10000000));
            }
            for (unsigned j = 24; j < 32; ++j)
                add_event(j == 24 ? 5 : 4,-1,0,UINT64_C(35000000000)+j*UINT64_C(10000000));
        }
    } else if (data.scene == 1) {
        add_event(1,-1,0,UINT64_C(11500000000));
        for (unsigned j = 0; j < 100; ++j)
            add_event(6,1,1,epoch_origin(1)+(50+99*j)*UINT64_C(1000000));
    } else {
        for (unsigned cycle = 0; cycle < 10; ++cycle)
            for (unsigned j = 0; j < 8; ++j)
                add_event(dense_kind[j],1,j == 1 || j == 5,
                    epoch_origin(1)+(cycle*1000+dense_ms[j])*UINT64_C(1000000));
        for (unsigned epoch = 2; epoch <= 3; ++epoch)
            for (unsigned cycle = 0; cycle < 10; ++cycle)
                for (unsigned j = 0; j < 24; ++j) {
                    unsigned ms = j == 0 ? 0 : (j == 1 ? 20 : (j == 22 ? 460 : (j == 23 ? 500 : 40+20*(j-2))));
                    add_event(j == 1 ? 2 : (j == 22 ? 3 : 1),(int)epoch,j>=2 && j<=21,
                        epoch_origin(epoch)+(cycle*1000+ms)*UINT64_C(1000000));
                }
        if (data.qualification) {
            static const unsigned kinds[] = {1,2,1,1,3,1};
            for (unsigned j = 0; j < 6; ++j)
                add_event(kinds[j],-1,0,UINT64_C(44500000000)+j*UINT64_C(10000000));
        }
        static const unsigned prepare[] = {1,2,3,1};
        for (unsigned j = 0; j < 4; ++j)
            add_event(prepare[j],-1,0,UINT64_C(44700000000)+j*UINT64_C(10000000));
        for (unsigned j = 0; j < 600; ++j)
            add_event(7,4,1,epoch_origin(4)+(uint64_t)j*UINT64_C(1000000000)/60);
    }
}

static void checkpoint(unsigned anchor, int epoch, unsigned reason)
{
    gui_record_c *c = &data.c[data.nc++];
    memset(c,0,sizeof *c);
    c->checkpoint_id = (uint8_t)data.nc; c->event_id = (uint16_t)anchor;
    if (epoch >= 0) c->epoch = o8((unsigned)epoch);
    c->generation = 1; c->reason = (uint8_t)reason; c->state_digest = digests[data.scene];
    c->observed_ns = data.e[anchor-1].applied_ns.value;
    if (reason == 3 || reason == 4 || reason == 7) c->frame_id = o16(anchor);
    if (data.qualification && reason == 6 &&
        ((data.scene == 0 && data.nc >= 111 && data.nc <= 119 && data.nc%2) ||
        (data.scene == 1 && data.nc == 12) ||
        (data.scene == 2 && (data.nc == 104 || data.nc == 106 || data.nc == 108 || data.nc == 123))))
        c->frame_id = o16(anchor);
    state(&c->state,data.scene);
}

static void checkpoints(void)
{
    checkpoint(3,0,0); checkpoint(3,0,2); checkpoint(3,0,7);
    if (data.scene == 0) {
        static const unsigned hover[] = {6,9,11,13,23}, edit[] = {208,220,222,223,226};
        checkpoint(3,1,0);
        for (unsigned cycle = 0; cycle < 10; ++cycle)
            for (unsigned j = 0; j < 5; ++j) checkpoint(hover[j]+cycle*20,1,1);
        checkpoint(203,1,2); checkpoint(203,1,7); checkpoint(203,2,0);
        for (unsigned cycle = 0; cycle < 10; ++cycle)
            for (unsigned j = 0; j < 5; ++j) checkpoint(edit[j]+cycle*23,2,1);
        checkpoint(433,2,2); checkpoint(433,2,7);
        if (data.qualification) {
            static const unsigned anchors[] = {433,433,452,457,458,459,460,461,462,463,464,465};
            for (unsigned j = 0; j < 12; ++j) checkpoint(anchors[j],-1,j%2 ? 6 : 5);
        }
    } else if (data.scene == 1) {
        checkpoint(4,1,0);
        for (unsigned j = 1; j <= 4; ++j) checkpoint(4+25*j,1,1);
        checkpoint(104,1,2); checkpoint(104,1,7);
        if (data.qualification) {
            checkpoint(104,-1,5); checkpoint(104,-1,6); checkpoint(105,-1,5);
        }
    } else {
        static const unsigned starts[] = {4,84,324}, strides[] = {8,24,24};
        static const unsigned hover[] = {2,6,7}, motion[] = {1,11,22};
        for (unsigned section = 0; section < 3; ++section) {
            unsigned start = starts[section], stride = strides[section];
            checkpoint(start-1,(int)section+1,0);
            for (unsigned cycle = 0; cycle < 10; ++cycle)
                for (unsigned j = 0; j < 3; ++j)
                    checkpoint(start+stride*cycle+(section ? motion[j] : hover[j]),(int)section+1,1);
            checkpoint(start+10*stride-1,(int)section+1,2);
            checkpoint(start+10*stride-1,(int)section+1,7);
        }
        if (data.qualification) {
            static const unsigned anchors[] = {563,563,563,563,566,569};
            for (unsigned j = 0; j < 6; ++j) checkpoint(anchors[j],-1,j%2 ? 6 : 5);
        }
        unsigned start = data.qualification ? 574 : 568;
        checkpoint(start-1,4,0);
        for (unsigned j = 1; j <= 10; ++j) checkpoint(start-1+60*j,4,1);
        checkpoint(start+599,4,2); checkpoint(start+599,4,7);
        if (data.qualification) { checkpoint(1173,-1,5); checkpoint(1173,-1,6); }
    }
    checkpoint(data.ne-1,-1,3); checkpoint(data.ne,-1,4); checkpoint(data.ne,-1,6);
}

static void accounting(void)
{
    data.np = epoch_counts[data.scene];
    for (unsigned epoch = 0; epoch < data.np; ++epoch) {
        gui_record_p *p = &data.p[epoch];
        p->epoch = (uint8_t)epoch; p->kind = (uint8_t)(epoch != 0);
        p->planned_begin_ns = epoch_origin(epoch);
        p->planned_end_ns = p->planned_begin_ns+UINT64_C(10000000000);
        p->begin_ns = o64(p->planned_begin_ns); p->end_ns = o64(p->planned_end_ns);
        p->cpu_begin_read_ns = p->ru_begin_read_ns = p->begin_ns;
        p->cpu_end_read_ns = p->ru_end_read_ns = p->end_ns;
        p->cpu_begin_ns = p->user_begin_ns = p->system_begin_ns = o64(0);
        p->cpu_end_ns = p->user_end_ns = p->system_end_ns = o64(100);
        p->minflt_begin = p->majflt_begin = p->nvcsw_begin = p->nivcsw_begin = o64(0);
        p->minflt_end = p->majflt_end = p->nvcsw_end = p->nivcsw_end = o64(0);
        p->cpu_status = p->ru_status = p->eligibility = 1;
        for (unsigned i = 0; i < data.ne; ++i) {
            gui_record_e *e = &data.e[i];
            if (!e->epoch.present || e->epoch.value != epoch) continue;
            ++p->event_count; p->primary_count += e->primary;
            ++p->applied_count; ++p->receipt_count;
            p->completed_count += e->disposition == 4;
        }
    }
}

static void counts(void)
{
    data.m[GUI_RECORD_M_EVENT_ROWS].value.number = data.ne;
    data.m[GUI_RECORD_M_RECEIPT_ROWS].value.number = data.na;
    data.m[GUI_RECORD_M_FRAME_ROWS].value.number = data.nf;
    data.m[GUI_RECORD_M_CHECKPOINT_ROWS].value.number = data.nc;
    data.m[GUI_RECORD_M_EPOCH_ROWS].value.number = data.np;
    data.m[GUI_RECORD_M_ERROR_ROWS].value.number = data.nl;
    data.m[GUI_RECORD_M_ENVIRONMENT_ROWS].value.number = data.nv;
}

static void prepare(unsigned qualification, unsigned scene, unsigned dpr, char library)
{
    corruption.value = NULL;
    memset(&data,0,sizeof data);
    data.qualification = qualification; data.scene = scene; data.dpr = dpr; data.library = library;
    for (unsigned i = 0; i < 84; ++i) data.m[i].key = (gui_record_m_key)i;
    data.m[GUI_RECORD_M_FORMAT].value.number = 12401;
    data.m[GUI_RECORD_M_COHORT].value.literal = qualification ? 'D' : 'P';
    unsigned position = library == 'R' ? 0 : (library == 'Q' ? 1 : 2);
    data.m[GUI_RECORD_M_PROCESS_ID].value.number = (qualification ? 216u : 0u)+(scene*2+dpr-1)*3+position;
    if (!qualification) data.m[GUI_RECORD_M_BLOCK].value.optional_number = o64(1);
    data.m[GUI_RECORD_M_LIBRARY].value.literal = library;
    data.m[GUI_RECORD_M_SCENE].value.literal = "CDW"[scene];
    data.m[GUI_RECORD_M_DPR256].value.number = dpr*256;
    data.m[GUI_RECORD_M_PID].value.number = 100;
    data.m[GUI_RECORD_M_MAIN_TID].value.number = 100;
    data.m[GUI_RECORD_M_RENDER_TID].value.number = 100;
    data.m[GUI_RECORD_M_OBSERVER_TID].value.number = 101;
    if (scene == 2) data.m[GUI_RECORD_M_TICK_TID].value.optional_number = o64(102);
    data.m[GUI_RECORD_M_CLOCK_ID].value.number = 1;
    data.m[GUI_RECORD_M_CLOCKRES_NS].value.number = 1;
    data.m[GUI_RECORD_M_END_NS].value.number = UINT64_C(100000000000);
    data.m[GUI_RECORD_M_PRESENT_MODE].value.number = (unsigned)(library == 'Q');
    data.m[GUI_RECORD_M_EXIT_STATUS].value.optional_number = o64(0);
    data.m[GUI_RECORD_M_FINAL_GENERATION].value.number = 1;
    add_event(1,-1,0,100); add_event(2,-1,0,200); add_event(3,-1,0,300);
    active_events();
    add_event(8,-1,0,UINT64_C(80000000000)); add_event(8,-1,0,UINT64_C(81000000000));
    checkpoints(); accounting(); counts();
}

static gui_reconcile_result emit(gui_record *r)
{
    char row[4096];
    gui_record_result encoded = gui_record_encode(r,row,sizeof row);
    if (encoded.code != GUI_RECORD_OK) {
        fprintf(stderr,"fixture encoding %s family%d code%d field%u\n",group,(int)r->family,
            (int)encoded.code,encoded.field);
        ++failures;
        gui_reconcile_result bad = {GUI_RECONCILE_CODEC,GUI_RECONCILE_UNFINISHED,
            r->family,0,0,{GUI_RECORD_OK,0,0,0}};
        return bad;
    }
    if (corruption.value && r->family == corruption.family &&
        emitted_row == corruption.row) {
        size_t begin = 0, end, length = strlen(corruption.value);
        for (unsigned field = 0; field < corruption.field; ++field)
            while (begin < encoded.bytes && row[begin++] != '\t') { }
        end = begin;
        while (end < encoded.bytes && row[end] != '\t' && row[end] != '\n') ++end;
        if (encoded.bytes-(end-begin)+length > sizeof row) {
            ++failures;
            return gui_reconcile_finish(&storage);
        }
        memmove(row+begin+length,row+end,encoded.bytes-end);
        memcpy(row+begin,corruption.value,length);
        encoded.bytes = encoded.bytes-(end-begin)+length;
    }
    return gui_reconcile_row(&storage,row,encoded.bytes);
}

static gui_reconcile_result file(gui_record_family family)
{
    gui_reconcile_result result = gui_reconcile_file_begin(&storage,family);
    gui_record r;
    r.family = family;
    if (result.code != GUI_RECONCILE_OK) return result;
    unsigned n = 0;
    switch (family) {
    case GUI_RECORD_M: n = 84; break;
    case GUI_RECORD_E: n = data.ne; break;
    case GUI_RECORD_A: n = data.na; break;
    case GUI_RECORD_F: n = data.nf; break;
    case GUI_RECORD_C: n = data.nc; break;
    case GUI_RECORD_P: n = data.np; break;
    case GUI_RECORD_L: n = data.nl; break;
    case GUI_RECORD_V: n = data.nv; break;
    }
    for (unsigned i = 0; i < n; ++i) {
        emitted_row = i+1;
        switch (family) {
        case GUI_RECORD_M: r.value.m = data.m[i]; break;
        case GUI_RECORD_E: r.value.e = data.e[i]; break;
        case GUI_RECORD_A: r.value.a = data.a[i]; break;
        case GUI_RECORD_F: r.value.f = data.f[i]; break;
        case GUI_RECORD_C: r.value.c = data.c[i]; break;
        case GUI_RECORD_P: r.value.p = data.p[i]; break;
        case GUI_RECORD_L: r.value.l = data.l[i]; break;
        case GUI_RECORD_V: r.value.v = data.v[i]; break;
        }
        result = emit(&r);
        if (result.code != GUI_RECONCILE_OK) return result;
    }
    return gui_reconcile_file_end(&storage);
}

static gui_reconcile_result run(void)
{
    static const gui_record_family families[] = {GUI_RECORD_M,GUI_RECORD_E,GUI_RECORD_A,
        GUI_RECORD_F,GUI_RECORD_C,GUI_RECORD_P,GUI_RECORD_L,GUI_RECORD_V};
    gui_reconcile_result r = gui_reconcile_begin(&storage);
    for (unsigned i = 0; i < 8 && r.code == GUI_RECONCILE_OK; ++i) r = file(families[i]);
    if (r.code == GUI_RECONCILE_OK) r = gui_reconcile_finish(&storage);
    return r;
}

static void verdict(gui_reconcile_code code, const char *name)
{
    gui_reconcile_result r = run();
    if (r.code != code) fprintf(stderr,"verdict %s: got%d expected%d family%d row%u codec%d\n",
        name,(int)r.code,(int)code,(int)r.family,r.row,(int)r.codec.code);
    expect(r.code == code,name);
}

static void failed_prefix(unsigned checkpoints_retained, unsigned epochs_retained)
{
    data.m[GUI_RECORD_M_STOP_REASON].value.number = 8;
    data.m[GUI_RECORD_M_EXIT_STATUS].value.optional_number = o64(1);
    data.nc = checkpoints_retained; data.np = epochs_retained;
    for (unsigned i = 3; i < data.ne; ++i) {
        gui_record_e *e = &data.e[i];
        e->post_ns.present = e->flush_ns.present = e->receipt_ns.present = e->applied_ns.present = 0;
        e->frame_id.present = e->complete_ns.present = e->generation.present = e->state_digest.present = 0;
        e->applied_frontier.present = 0; e->callback_count = 0;
        e->disposition = 6; e->stop_reason = 8;
    }
    data.na = data.nf = 3;
    counts();
}

static void source_identities(void)
{
    group = "01-source-identities";
    for (unsigned q = 0; q < 2; ++q) for (unsigned scene = 0; scene < 3; ++scene)
        for (unsigned dpr = 1; dpr <= 2; ++dpr) for (unsigned lib = 0; lib < 3; ++lib) {
            prepare(q,scene,dpr,"RQI"[lib]);
            expect(data.ne == event_counts[q][scene] && data.nc == checkpoint_counts[q][scene] &&
                data.np == epoch_counts[scene],"independent fixed E/C/P totals");
            gui_reconcile_result r = run();
            expect(r.code == GUI_RECONCILE_CONSISTENT && r.closure == GUI_RECONCILE_COMPLETE_SOURCE_RECORDS,
                "36 full table templates");
        }
    prepare(0,0,1,'R'); data.e[5].primary = 0; data.e[5].disposition = 7;
    verdict(GUI_RECONCILE_IDENTITY,"prospective primary mutation");
    prepare(0,0,1,'R'); data.c[4].reason = 0;
    verdict(GUI_RECONCILE_IDENTITY,"scheduled reason mutation");
}

static void process_mapping(void)
{
    static const char orders[6][3] = {{'R','Q','I'},{'Q','I','R'},{'I','R','Q'},
        {'R','I','Q'},{'I','Q','R'},{'Q','R','I'}};
    group = "02-process-mapping";
    for (unsigned id = 0; id < 234; ++id) {
        unsigned block = id/18, context, position;
        char library;
        if (id < 216) { context = ((id%18)/3+block%6)%6; position = id%3; library = orders[block%6][position]; }
        else { context = (id-216)/3; position = (id-216)%3; library = "RQI"[position]; }
        prepare(id>=216,context/2,context%2+1,library);
        data.m[GUI_RECORD_M_PROCESS_ID].value.number = id;
        if (id < 216) data.m[GUI_RECORD_M_BLOCK].value.optional_number = o64(block+1);
        expect(gui_reconcile_begin(&storage).code == GUI_RECONCILE_OK && file(GUI_RECORD_M).code == GUI_RECONCILE_OK,
            "234 frozen mapping tuples");
    }
    for (unsigned mutation = 0; mutation < 5; ++mutation) {
        prepare(0,0,1,'R');
        switch (mutation) {
        case 0: data.m[GUI_RECORD_M_COHORT].value.literal = 'D'; break;
        case 1: data.m[GUI_RECORD_M_BLOCK].value.optional_number = o64(2); break;
        case 2: data.m[GUI_RECORD_M_LIBRARY].value.literal = 'I'; break;
        case 3: data.m[GUI_RECORD_M_SCENE].value.literal = 'D'; break;
        default: data.m[GUI_RECORD_M_DPR256].value.number = 512; break;
        }
        verdict(GUI_RECONCILE_IDENTITY,"separate tuple mutation");
    }
}

static void stream_lifecycle(void)
{
    group = "03-stream-lifecycle";
    expect(gui_reconcile_begin(NULL).code == GUI_RECONCILE_ARGUMENT,"null begin");
    expect(gui_reconcile_file_begin(NULL,GUI_RECORD_M).code == GUI_RECONCILE_ARGUMENT,"null file");
    expect(gui_reconcile_row(NULL,"x\n",2).code == GUI_RECONCILE_ARGUMENT,"null row owner");
    expect(gui_reconcile_file_end(NULL).code == GUI_RECONCILE_ARGUMENT,"null end");
    expect(gui_reconcile_finish(NULL).code == GUI_RECONCILE_ARGUMENT,"null finish");
    gui_reconcile_begin(&storage);
    gui_reconcile_result first = gui_reconcile_row(&storage,"x\n",2);
    expect(first.code == GUI_RECONCILE_SEQUENCE,"row outside file");
    expect(gui_reconcile_finish(&storage).code == first.code &&
        gui_reconcile_file_begin(&storage,GUI_RECORD_M).code == first.code,"first rejection sticky");
    gui_reconcile_begin(&storage);
    expect(gui_reconcile_finish(&storage).code == GUI_RECONCILE_INCOMPLETE,"premature finish");
    prepare(0,0,1,'R'); gui_reconcile_begin(&storage); file(GUI_RECORD_M);
    expect(gui_reconcile_file_begin(&storage,GUI_RECORD_A).code == GUI_RECONCILE_SEQUENCE,"omitted family");
    gui_reconcile_begin(&storage); file(GUI_RECORD_M);
    expect(gui_reconcile_file_begin(&storage,GUI_RECORD_M).code == GUI_RECONCILE_SEQUENCE,"repeated family");
    gui_reconcile_begin(&storage);
    expect(gui_reconcile_file_begin(&storage,GUI_RECORD_E).code == GUI_RECONCILE_SEQUENCE,"swapped family");
    gui_reconcile_begin(&storage); gui_reconcile_file_begin(&storage,GUI_RECORD_M);
    expect(gui_reconcile_row(&storage,NULL,0).code == GUI_RECONCILE_ARGUMENT,"null borrowed row sticky");
    prepare(0,0,1,'R'); verdict(GUI_RECONCILE_CONSISTENT,"begin resets sticky state");
    expect(gui_reconcile_finish(&storage).code == GUI_RECONCILE_SEQUENCE,"finish once");
}

static void metadata_assembly(void)
{
    group = "04-metadata-assembly";
    prepare(0,0,1,'R'); data.m[3].key = GUI_RECORD_M_BLOCK;
    verdict(GUI_RECONCILE_IDENTITY,"reordered key");
    prepare(0,0,1,'R'); data.m[49].value.number = 1;
    verdict(GUI_RECONCILE_IDENTITY,"declared string length mismatch");
    prepare(0,0,1,'R'); data.m[49].value.number = 2;
    data.m[50].value.chunk.length = data.m[51].value.chunk.length = 1;
    data.m[50].value.chunk.data[0] = 'a'; data.m[51].value.chunk.data[0] = 'b';
    verdict(GUI_RECONCILE_CONSISTENT,"process metadata permits short consecutive chunks");
    data.m[49].value.number = 3;
    verdict(GUI_RECONCILE_IDENTITY,"short chunks must match declared total");
    data.m[49].value.number = 2;
    data.m[52].value.chunk.length = 1; data.m[52].value.chunk.data[0] = 'c';
    verdict(GUI_RECONCILE_IDENTITY,"chunks after declared content must be empty");
    prepare(0,0,1,'R'); data.m[70].value.optional_chunk.present = 1;
    verdict(GUI_RECONCILE_IDENTITY,"inconsistent absent timer");
    prepare(0,0,1,'R');
    data.m[49].value.number = 41;
    data.m[50].value.chunk.length = 40;
    memset(data.m[50].value.chunk.data,'a',39); data.m[50].value.chunk.data[39] = 0xc3;
    data.m[51].value.chunk.length = 1; data.m[51].value.chunk.data[0] = 0xa9;
    verdict(GUI_RECONCILE_CONSISTENT,"UTF8 crosses chunk boundary");
    data.m[51].value.chunk.data[0] = 0xff;
    verdict(GUI_RECONCILE_IDENTITY,"whole-string UTF8 rejects");
    prepare(0,0,1,'R'); data.m[69].value.optional_number = o64(0);
    for (unsigned i = 70; i < 74; ++i) data.m[i].value.optional_chunk.present = 1;
    verdict(GUI_RECONCILE_CONSISTENT,"observed empty optional string");
    prepare(0,0,1,'R'); gui_reconcile_begin(&storage); gui_reconcile_file_begin(&storage,GUI_RECORD_M);
    gui_record r; r.family = GUI_RECORD_M;
    for (unsigned i = 0; i < 83; ++i) { r.value.m = data.m[i]; emit(&r); }
    expect(gui_reconcile_file_end(&storage).code == GUI_RECONCILE_INCOMPLETE,"missing M key");
}

static void action_association(void)
{
    group = "05-action-association";
    prepare(0,0,1,'R');
    expect(data.a[0].action_index == 1 && data.a[data.ne-1].action_index == 0,"independent helper0 wire1/native-size0");
    gui_record_a *a = &data.a[data.na++];
    memset(a,0,sizeof *a); a->type = 15; a->disposition = 2; a->receipt_ns = 0;
    a->raw_receipt_sequence = (uint16_t)data.na; counts();
    verdict(GUI_RECONCILE_CONSISTENT,"event0/action0 notification, actual zero");
    prepare(0,0,1,'R'); data.a[0].action_index = 2;
    verdict(GUI_RECONCILE_REFERENCE,"one-based action translation rejects index2 for one action");
    prepare(0,0,1,'R'); data.a[data.ne-1].action_index = 1;
    verdict(GUI_RECONCILE_REFERENCE,"native-size nonzero action rejected");
    prepare(0,0,1,'R'); data.a[0].event_id = 2048;
    verdict(GUI_RECONCILE_REFERENCE,"dangling event");
    prepare(0,0,1,'R'); ++data.e[0].callback_count;
    verdict(GUI_RECONCILE_ASSOCIATION,"all matched callback count");
    prepare(0,0,1,'R'); ++data.e[0].receipt_ns.value;
    verdict(GUI_RECONCILE_ASSOCIATION,"earliest receipt differs");
    prepare(0,0,1,'R');
    data.e[0].post_ns = data.e[0].receipt_ns = o64(0); data.a[0].receipt_ns = 0;
    verdict(GUI_RECONCILE_CONSISTENT,"present zero receipt survives");
}

static void cancellation(void)
{
    group = "06-cancellation";
    prepare(0,0,1,'R'); failed_prefix(3,1);
    gui_reconcile_result r = run();
    expect(r.code == GUI_RECONCILE_CONSISTENT && r.closure == GUI_RECONCILE_RETAINED_FAILED_PROCESS,
        "failed empty ledger without N+1");
    add_event(14,-1,0,400); data.e[data.ne-1].frame_id.present = 0;
    data.nf = 3; data.a[3] = data.a[data.na-1]; data.na = 4;
    data.a[3].raw_receipt_sequence = 4;
    data.e[data.ne-1].applied_frontier = o16(3);
    counts(); verdict(GUI_RECONCILE_CONSISTENT,"actual N+1 cleanup retained");
    checkpoint(data.ne,-1,5); data.c[data.nc-1].checkpoint_id = 113;
    checkpoint(data.ne,-1,6); data.c[data.nc-1].checkpoint_id = 114;
    counts(); verdict(GUI_RECONCILE_CONSISTENT,"cancellation plus genuine fixed failure and cleanup reserves");
    data.a[3].action_index = 4;
    verdict(GUI_RECONCILE_REFERENCE,"cancellation three-action ceiling");
    data.a[3].action_index = 1;
    data.m[GUI_RECORD_M_STOP_REASON].value.number = 0;
    data.m[GUI_RECORD_M_EXIT_STATUS].value.optional_number = o64(0);
    verdict(GUI_RECONCILE_IDENTITY,"successful closure cannot invent cancellation");
}

static void library_stages(void)
{
    group = "07-library-stages";
    for (unsigned lib = 0; lib < 3; ++lib) {
        prepare(0,0,1,"RQI"[lib]); verdict(GUI_RECONCILE_CONSISTENT,"completed native boundaries");
    }
    prepare(0,0,1,'Q'); data.f[0].present_call_ns = o64(160); data.f[0].present_return_ns = o64(170);
    verdict(GUI_RECONCILE_ASSOCIATION,"Qt cannot substitute swap pair");
    prepare(0,0,1,'Q'); data.f[0].present_queue_ns.present = 0;
    verdict(GUI_RECONCILE_ASSOCIATION,"Qt requires queue notification");
    prepare(0,0,1,'R'); corruption.family = GUI_RECORD_F; corruption.row = 1;
    corruption.field = 8; corruption.value = "175";
    verdict(GUI_RECONCILE_CODEC,"reversed swap rejects");
    prepare(0,0,1,'R'); corruption.family = GUI_RECORD_F; corruption.row = 1;
    corruption.field = 16; corruption.value = "0";
    verdict(GUI_RECONCILE_CODEC,"completed context0 rejects");
    prepare(0,0,1,'R'); data.m[GUI_RECORD_M_STOP_REASON].value.number = 4;
    data.f[0].status = 4; data.f[0].present_return_ns.present = 0;
    data.f[0].complete_ns.present = 0; data.f[0].context_matches = 0;
    verdict(GUI_RECONCILE_CONSISTENT,"failed partial swap stages retained");
    prepare(0,0,1,'R'); data.f[0].gpu_status = 3; data.f[0].optional_gpu_elapsed_ns = o64(17);
    verdict(GUI_RECONCILE_ASSOCIATION,"primary off metadata cannot claim valid GPU elapsed");
    prepare(0,0,1,'R'); data.m[GUI_RECORD_M_GPU_QUERY_MODE].value.number = 1;
    data.m[GUI_RECORD_M_GPU_QUERY_SCOPE].value.number = 1;
    verdict(GUI_RECONCILE_IDENTITY,"primary metadata cannot request GPU instrumentation");
    prepare(0,0,1,'R'); data.f[0].gpu_status = 2;
    verdict(GUI_RECONCILE_ASSOCIATION,"primary cannot retain a requested pending GPU query");
    prepare(1,0,1,'R'); data.m[GUI_RECORD_M_GPU_QUERY_MODE].value.number = 1;
    data.m[GUI_RECORD_M_GPU_QUERY_SCOPE].value.number = 1;
    data.f[0].gpu_status = 3; data.f[0].optional_gpu_elapsed_ns = o64(17);
    verdict(GUI_RECONCILE_CONSISTENT,"diagnostic enabled producer-frame elapsed is internally compatible");
    data.m[GUI_RECORD_M_GPU_QUERY_MODE].value.number = 0;
    verdict(GUI_RECONCILE_ASSOCIATION,"diagnostic valid elapsed cannot contradict off mode");
    data.m[GUI_RECORD_M_GPU_QUERY_MODE].value.number = 1;
    data.m[GUI_RECORD_M_GPU_QUERY_SCOPE].value.number = 0;
    verdict(GUI_RECONCILE_ASSOCIATION,"valid GPU elapsed requires recorded producer-frame scope");
    data.f[0].gpu_status = 4;
    verdict(GUI_RECONCILE_CONSISTENT,"diagnostic failed GPU acquisition retains partial elapsed and unavailable scope");
    data.m[GUI_RECORD_M_GPU_QUERY_MODE].value.number = 0;
    data.f[0].gpu_status = 1; data.f[0].optional_gpu_elapsed_ns.present = 0;
    verdict(GUI_RECONCILE_CONSISTENT,"diagnostic unsupported query needs no fabricated scope");
}

static void associations_timing(void)
{
    group = "08-associations-seven-timing-controls";
    prepare(0,0,1,'R'); ++data.e[5].complete_ns.value;
    verdict(GUI_RECONCILE_ASSOCIATION,"independent completion mismatch");
    prepare(0,0,1,'R'); data.e[5].generation.value = 0;
    verdict(GUI_RECONCILE_ASSOCIATION,"independent generation mismatch");
    prepare(0,0,1,'R'); ++data.e[5].state_digest.value;
    verdict(GUI_RECONCILE_ASSOCIATION,"independent digest mismatch");
    prepare(0,0,1,'R'); ++data.f[1].state_digest;
    verdict(GUI_RECONCILE_ASSOCIATION,"repeated generation immutable digest");
    prepare(0,0,1,'R');
    expect(data.e[5].applied_ns.value == data.f[5].sync_ns.value,"latch equality literal");
    verdict(GUI_RECONCILE_CONSISTENT,"application equal latch allowed");
    prepare(0,0,1,'R'); ++data.e[5].applied_ns.value;
    verdict(GUI_RECONCILE_CLOCK,"after latch before completion rejects");
    prepare(0,0,1,'R'); data.e[5].applied_ns.value = data.e[5].complete_ns.value+1;
    verdict(GUI_RECONCILE_CLOCK,"after completion rejects");
    prepare(0,0,1,'R');
    data.f[3].frontier = data.f[4].frontier = 3;
    data.e[3].applied_ns.value = data.f[5].sync_ns.value+1;
    verdict(GUI_RECONCILE_CLOCK,"late retained application in discharged prefix");
    prepare(0,0,1,'R'); --data.c[4].observed_ns;
    verdict(GUI_RECONCILE_CLOCK,"APPLIED before anchor rejects");
    prepare(0,0,1,'R');
    expect(data.c[4].observed_ns == data.e[5].applied_ns.value,"APPLIED equality literal");
    verdict(GUI_RECONCILE_CONSISTENT,"APPLIED equal anchor allowed");
    prepare(0,0,1,'R');
    data.c[55].observed_ns = data.e[203].applied_ns.value+1;
    expect(data.c[55].frame_id.present && data.c[55].frame_id.value == 203 &&
        data.c[55].generation == data.f[202].generation &&
        data.c[55].state_digest == data.f[202].state_digest,
        "late final-visible read retains original immutable frame identity");
    verdict(GUI_RECONCILE_CONSISTENT,"immutable FRAME read after next application is not live consumption evidence");
    prepare(0,0,1,'R');
    data.c[data.nc-3].observed_ns = data.e[data.ne-1].applied_ns.value+1;
    verdict(GUI_RECONCILE_CONSISTENT,"immutable NATIVE_FRAME read may follow later live application");
    prepare(0,2,1,'R');
    data.e[82].generation = o16(2); data.e[82].state_digest = o64(UINT64_C(0xa6f9ea01b55606f9));
    data.c[34].generation = 2; data.c[34].state_digest = UINT64_C(0xa6f9ea01b55606f9);
    data.c[34].state.value.dense.step = o16(1);
    data.c[35].frame_id = o16(81);
    data.c[35].observed_ns = data.e[80].applied_ns.value;
    data.m[GUI_RECORD_M_FINAL_GENERATION].value.number = 2;
    verdict(GUI_RECONCILE_CONSISTENT,"older immutable final-visible plus later live cleanup");
}

static void coalesce(unsigned original, unsigned descendant)
{
    gui_record_e *e = &data.e[original-1], *next = &data.e[descendant-1];
    e->disposition = 5; e->superseded_by = o16(descendant);
    e->frame_id = next->frame_id; e->complete_ns = next->complete_ns;
    if (e->epoch.present) ++data.p[e->epoch.value].superseded_count;
}

static void deadlines(void)
{
    group = "09-original-post-deadlines";
    prepare(0,0,1,'R');
    uint64_t exact = data.e[5].post_ns.value+UINT64_C(2000000000);
    data.e[5].complete_ns = data.f[5].complete_ns = o64(exact);
    verdict(GUI_RECONCILE_CONSISTENT,"exact two seconds");
    ++data.e[5].complete_ns.value; ++data.f[5].complete_ns.value;
    verdict(GUI_RECONCILE_CLOCK,"two seconds plus1ns");
    prepare(0,0,1,'R'); coalesce(6,9);
    data.e[5].post_ns.value = data.e[8].post_ns.value-UINT64_C(2000000001);
    verdict(GUI_RECONCILE_CLOCK,"successor timely but original post late");
    prepare(0,0,1,'R'); coalesce(6,9);
    verdict(GUI_RECONCILE_CONSISTENT,"compatible forward descendant");
    prepare(0,0,1,'R'); data.e[5].superseded_by = o16(5); data.e[5].disposition = 5;
    verdict(GUI_RECONCILE_ASSOCIATION,"backward supersession");
    prepare(0,0,1,'R');
    data.m[GUI_RECORD_M_END_NS].value.number = UINT64_MAX;
    data.e[5].post_ns = o64(UINT64_MAX-10);
    data.e[5].flush_ns = data.e[5].receipt_ns = data.e[5].applied_ns = o64(UINT64_MAX-5);
    data.e[5].complete_ns = o64(1);
    verdict(GUI_RECONCILE_CLOCK,"large U64 cannot wrap deadline");
    prepare(1,0,1,'R');
    data.e[433].post_ns.value -= UINT64_C(2000000000);
    data.e[433].flush_ns.value -= UINT64_C(2000000000);
    data.e[433].receipt_ns.value -= UINT64_C(2000000000);
    data.e[433].applied_ns.value -= UINT64_C(2000000000);
    data.a[433].receipt_ns -= UINT64_C(2000000000);
    gui_record_f *first = &data.f[433];
    first->sync_ns.value -= UINT64_C(2000000000); first->record_end_ns.value -= UINT64_C(2000000000);
    first->present_call_ns.value -= UINT64_C(2000000000); first->present_return_ns.value -= UINT64_C(2000000000);
    first->fence_ns.value -= UINT64_C(2000000000); first->wait_begin_ns.value -= UINT64_C(2000000000);
    first->complete_ns.value -= UINT64_C(2000000000);
    verdict(GUI_RECONCILE_CLOCK,"fault recovery cannot restart deadline at later successor");
}

static void digest_bytes(void)
{
    group = "10-independent-payload-digests";
    static const char *const payload[] = {
        "x6162|2|2|2|2|2|0|0|0|0|0|0|0|0|0|0|0|0|0",
        "0|0|0,0,0,0|0|0|0|0|0|0|0|0|0|0",
        "0,0,256,256;1,0,256,256;2,0,256,256;3,0,256,256;4,0,256,256;5,0,256,256;6,0,256,256;7,0,256,256;8,0,256,256;9,0,256,256;10,0,256,256;11,0,256,256;12,0,256,256;13,0,256,256;14,0,256,256;15,0,256,256;16,0,256,256;17,0,256,256;18,0,256,256;19,0,256,256;20,0,256,256;21,0,256,256;22,0,256,256;23,0,256,256|0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23|-|-|-|-|0|0|0|0|0|0"
    };
    for (unsigned scene = 0; scene < 3; ++scene) {
        prepare(0,scene,1,'R');
        uint64_t hash = UINT64_C(14695981039346656037);
        for (const unsigned char *p = (const unsigned char *)payload[scene]; *p; ++p)
            hash = (hash ^ *p)*UINT64_C(1099511628211);
        expect(hash == digests[scene],"fixed literal payload/hash pair");
        char bytes[995];
        gui_record_result encoded = gui_record_state_encode(&data.c[0].state,bytes,sizeof bytes);
        expect(encoded.code == GUI_RECORD_OK && encoded.bytes == strlen(payload[scene]) &&
            !memcmp(bytes,payload[scene],encoded.bytes),"typed state bytes equal independent literal");
        verdict(GUI_RECONCILE_CONSISTENT,"C/D/W independent digest");
    }
    prepare(0,0,1,'R'); data.c[0].state.value.controls.text.value.data[1] = 'c';
    verdict(GUI_RECONCILE_ASSOCIATION,"text changed with old hash");
    prepare(0,2,1,'R'); ++data.c[0].state.value.dense.rectangles[7].x;
    verdict(GUI_RECONCILE_ASSOCIATION,"non-top rectangle changed with old hash");
    prepare(0,2,1,'R'); data.c[0].state.value.dense.bottom_to_top[0] = 1;
    data.c[0].state.value.dense.bottom_to_top[1] = 0;
    verdict(GUI_RECONCILE_ASSOCIATION,"permutation changed with old hash");
    prepare(0,0,1,'R'); ++data.c[0].observed_ns;
    verdict(GUI_RECONCILE_CONSISTENT,"envelope not part of payload hash");
}

static void consumption_limitation(void)
{
    group = "11-native-consumption-limitation";
    prepare(0,0,1,'R');
    uint64_t origin = data.e[6].applied_ns.value;
    data.c[4].observed_ns = origin-10;
    expect(origin-20 < data.c[4].observed_ns && data.c[4].observed_ns < origin,
        "independent consumption100/read110/application120 ordering");
    verdict(GUI_RECONCILE_CONSISTENT,"native consumption earlier remains invisible");
    data.c[4].observed_ns = origin+1;
    verdict(GUI_RECONCILE_CLOCK,"read later than next application rejects necessary upper bound");
    prepare(0,0,1,'R'); --data.nc; counts();
    verdict(GUI_RECONCILE_INCOMPLETE,"missing scheduled checkpoint rejects complete closure");
}

static void reserve(unsigned id, unsigned anchor, unsigned reason)
{
    checkpoint(anchor,-1,reason);
    data.c[data.nc-1].checkpoint_id = (uint8_t)id;
}

static void closure(void)
{
    group = "12-failed-incomplete-closure";
    for (unsigned mask = 0; mask < 4; ++mask) {
        prepare(0,0,1,'R'); failed_prefix(3,1);
        data.m[GUI_RECORD_M_END_NS].value.number = UINT64_C(11000000000);
        if (mask&1) reserve(113,3,5);
        if (mask&2) reserve(114,3,6);
        counts();
        gui_reconcile_result r = run();
        expect(r.code == GUI_RECONCILE_CONSISTENT && r.closure == GUI_RECONCILE_RETAINED_FAILED_PROCESS,
            "observed scheduled prefix plus either/both/no fixed reserves");
    }
    prepare(0,0,1,'R'); failed_prefix(3,1); data.np = 2;
    gui_record_p *partial = &data.p[1];
    partial->end_ns.present = partial->cpu_end_read_ns.present = partial->cpu_end_ns.present = 0;
    partial->ru_end_read_ns.present = partial->user_end_ns.present = partial->system_end_ns.present = 0;
    partial->minflt_end.present = partial->majflt_end.present = 0;
    partial->nvcsw_end.present = partial->nivcsw_end.present = 0;
    partial->cpu_status = partial->ru_status = partial->eligibility = 2; partial->stop_reason = 8;
    partial->applied_count = partial->completed_count = partial->receipt_count = 0;
    counts(); verdict(GUI_RECONCILE_CONSISTENT,"reached failed P retains partial endpoints and planned E remainder");
    prepare(0,0,1,'R'); failed_prefix(3,1); data.c[1] = data.c[2]; data.nc = 2; counts();
    verdict(GUI_RECONCILE_IDENTITY,"scheduled prefix gap");
    prepare(0,0,1,'R'); failed_prefix(3,1); reserve(113,3,6); counts();
    verdict(GUI_RECONCILE_IDENTITY,"reserve reason substitution");
    prepare(0,0,1,'R'); failed_prefix(3,1); reserve(112,3,5); counts();
    verdict(GUI_RECONCILE_IDENTITY,"reserve renumbering");
    prepare(0,0,1,'R'); failed_prefix(3,1); reserve(113,2048,5);
    data.c[3].observed_ns = 400; counts();
    verdict(GUI_RECONCILE_REFERENCE,"dangling reserve anchor");
    prepare(0,0,1,'R'); failed_prefix(3,1);
    data.m[GUI_RECORD_M_STOP_REASON].value.number = 0;
    data.m[GUI_RECORD_M_EXIT_STATUS].value.optional_number = o64(0);
    verdict(GUI_RECONCILE_FAILURE_EVIDENCE,"failed remainder cannot relabel successful process");
    prepare(0,0,1,'R'); data.m[GUI_RECORD_M_EXIT_STATUS].value.optional_number.present = 0;
    verdict(GUI_RECONCILE_INCOMPLETE,"missing final exit");
    prepare(0,0,1,'R'); ++data.m[GUI_RECORD_M_EVENT_ROWS].value.number;
    verdict(GUI_RECONCILE_INCOMPLETE,"actual row count mismatch");
    gui_reconcile_begin(&storage); gui_reconcile_file_begin(&storage,GUI_RECORD_M);
    expect(gui_reconcile_row(&storage,"format\t12401",12).code == GUI_RECONCILE_CODEC,"truncated final LF");
    prepare(0,0,1,'R'); failed_prefix(3,1); data.p[0].epoch = 1;
    verdict(GUI_RECONCILE_IDENTITY,"reached P prefix cannot synthesize gap");
}

static void perf(gui_record_p *p, unsigned status, uint64_t growth, uint64_t enabled, uint64_t running)
{
    p->cycles_begin_read_ns = p->ru_begin_read_ns;
    p->cycles_end_read_ns = p->ru_end_read_ns;
    p->cycles_begin_raw = p->cycles_begin_enabled_ns = p->cycles_begin_running_ns = o64(0);
    p->cycles_end_raw = o64(growth); p->cycles_end_enabled_ns = o64(enabled);
    p->cycles_end_running_ns = o64(running); p->cycles_status = (uint8_t)status; p->perf_scope = 1;
    data.m[GUI_RECORD_M_PERF_INHERIT].value.number = 1;
    data.m[GUI_RECORD_M_PERF_INHERIT_THREAD].value.number = 1;
    data.m[GUI_RECORD_M_PERF_COVERAGE_ID].value.optional_number = o64(1);
}

static void accounting_compatibility(void)
{
    group = "13-accounting-compatibility";
    prepare(0,0,1,'R'); perf(&data.p[0],1,99,100,100);
    verdict(GUI_RECONCILE_CONSISTENT,"independent valid perf");
    prepare(0,0,1,'R'); perf(&data.p[0],5,99,100,50);
    verdict(GUI_RECONCILE_CONSISTENT,"multiplexed estimate");
    data.p[0].cycles_status = 1;
    verdict(GUI_RECONCILE_ACCOUNTING,"multiplexed tuple cannot assert valid");
    prepare(0,0,1,'R'); perf(&data.p[0],0,0,100,0);
    verdict(GUI_RECONCILE_CONSISTENT,"zero-running unavailable endpoints retained");
    prepare(0,0,1,'R'); perf(&data.p[0],0,99,100,100);
    verdict(GUI_RECONCILE_ACCOUNTING,"complete positive-running perf cannot assert unavailable");
    prepare(0,0,1,'R'); perf(&data.p[0],0,0,100,100);
    verdict(GUI_RECONCILE_ACCOUNTING,"positive running without count growth still cannot assert unavailable");
    for (unsigned endpoint = 0; endpoint < 3; ++endpoint) {
        prepare(0,0,1,'R'); perf(&data.p[0],0,0,100,0);
        if (endpoint == 0) data.p[0].cycles_begin_raw.value = 1;
        else if (endpoint == 1) data.p[0].cycles_begin_enabled_ns.value = 101;
        else {
            data.p[0].cycles_begin_enabled_ns.value = 1;
            data.p[0].cycles_begin_running_ns.value = 1;
        }
        verdict(GUI_RECONCILE_ACCOUNTING,"complete decreased perf endpoint cannot assert unavailable");
    }
    prepare(0,0,1,'R'); perf(&data.p[0],0,0,100,0);
    data.p[0].cycles_end_raw.value = 1;
    verdict(GUI_RECONCILE_ACCOUNTING,"zero running/count growth cannot be unavailable-no-work");
    data.p[0].cycles_status = 2;
    verdict(GUI_RECONCILE_CONSISTENT,"zero-running growth error retained");
    prepare(0,0,1,'R'); perf(&data.p[0],3,1,50,50);
    data.p[0].cycles_begin_raw.value = 10;
    verdict(GUI_RECONCILE_CONSISTENT,"reset retained without monotonicity fabrication");
    data.p[0].cycles_status = 1;
    verdict(GUI_RECONCILE_ACCOUNTING,"decreased tuple cannot assert valid");
    prepare(0,0,1,'R'); perf(&data.p[0],4,2,100,100);
    data.m[GUI_RECORD_M_PERF_COVERAGE_ID].value.optional_number.present = 0;
    verdict(GUI_RECONCILE_CONSISTENT,"coverage-unverified distinct");
    prepare(0,0,1,'R'); data.p[0].cycles_status = 2; data.p[0].cycles_errno = 13;
    verdict(GUI_RECONCILE_CONSISTENT,"optional perf denied does not invalidate mandatory CPU");
    data.nl = 1; data.l[0].sequence = 1; data.l[0].observed_ns = epoch_origin(0);
    data.l[0].epoch = o8(0); data.l[0].severity = 2; data.l[0].code = 10; data.l[0].error_number = 13;
    counts(); verdict(GUI_RECONCILE_CONSISTENT,"generic optional capability log cannot reclassify mandatory CPU");
    prepare(0,0,1,'R'); data.p[0].cpu_status = 2; data.p[0].cpu_end_ns.present = 0; data.p[0].eligibility = 2;
    verdict(GUI_RECONCILE_CONSISTENT,"missing mandatory CPU honestly ineligible");
    corruption.family = GUI_RECORD_P; corruption.row = 1;
    corruption.field = 60; corruption.value = "1";
    verdict(GUI_RECONCILE_CODEC,"missing mandatory CPU cannot assert eligible");
    prepare(0,0,1,'R'); data.p[0].cpu_status = 2;
    verdict(GUI_RECONCILE_FAILURE_EVIDENCE,"mandatory failure contradicts eligibility");
    prepare(0,0,1,'R'); data.p[1].primary_count = 109;
    verdict(GUI_RECONCILE_ACCOUNTING,"fixed epoch counts joined");
    prepare(0,0,1,'R'); ++data.e[3].scheduled_ns;
    verdict(GUI_RECONCILE_CLOCK,"retained ACTIVE origin exact offset");
    prepare(0,0,1,'R'); data.p[0].user_begin_ns.value = 1000;
    verdict(GUI_RECONCILE_ACCOUNTING,"fabricated valid rusage reset");
}

static void sample(unsigned metric, unsigned status, int present, int64_t value)
{
    gui_record_v *v = &data.v[data.nv++];
    memset(v,0,sizeof *v); v->sample_id = (uint8_t)data.nv;
    v->epoch = o8(0); v->edge = 0; v->sample_ns = epoch_origin(0);
    v->metric = (uint8_t)metric; v->source_id = (uint8_t)metric; v->status = (uint8_t)status;
    v->tid = o64(100); v->value.present = (uint8_t)present; v->value.value = value;
    v->unit = (uint8_t)(metric == 5 ? 3 : 0); counts();
}

static void logs_environment(void)
{
    group = "14-log-environment-necessary-checks";
    prepare(0,0,1,'R'); sample(8,1,1,0); sample(5,4,0,0);
    verdict(GUI_RECONCILE_CONSISTENT,"disabled wait unavailable not zero");
    data.v[1].status = 1; data.v[1].value.present = 1;
    verdict(GUI_RECONCILE_ACCOUNTING,"disabled scheduler cannot assert valid zero wait");
    prepare(0,0,1,'R'); sample(5,4,0,0); sample(8,1,1,0);
    verdict(GUI_RECONCILE_CONSISTENT,"disabled join independent of row order");
    prepare(0,0,1,'R'); sample(8,1,1,1); data.v[1] = data.v[0]; data.v[1].sample_id = 2;
    data.nv = 2; counts(); verdict(GUI_RECONCILE_IDENTITY,"duplicate source-edge identity");
    prepare(0,0,1,'R'); sample(8,1,1,1); data.v[0].unit = 3;
    verdict(GUI_RECONCILE_IDENTITY,"metric unit compatibility");
    prepare(0,0,1,'R'); sample(8,1,1,1); data.v[0].epoch = o8(4);
    verdict(GUI_RECONCILE_REFERENCE,"environment epoch reference");
    prepare(0,0,1,'R');
    verdict(GUI_RECONCILE_CONSISTENT,"omitted unknown source pairs cannot prove map coverage");
    prepare(0,0,1,'R');
    for (unsigned i = 0; i < 13; ++i) {
        sample(8,0,0,0); data.v[i].source_id = (uint8_t)(i+1);
    }
    verdict(GUI_RECONCILE_CAPACITY,"environment boundary ceiling12");
    prepare(0,0,1,'R');
    for (unsigned i = 0; i < 9; ++i) {
        sample(8,0,0,0); data.v[i].source_id = (uint8_t)(i+1);
        data.v[i].epoch.present = 0; data.v[i].edge = 2;
    }
    verdict(GUI_RECONCILE_CAPACITY,"environment lifecycle ceiling8");
    prepare(0,0,1,'R'); failed_prefix(3,1);
    data.nl = 64;
    for (unsigned i = 0; i < 64; ++i) { data.l[i].sequence = (uint8_t)(i+1); data.l[i].observed_ns = 500; }
    counts(); verdict(GUI_RECONCILE_FAILURE_EVIDENCE,"ordinary L64 forbidden");
    data.l[63].code = 5; data.l[63].severity = 2;
    verdict(GUI_RECONCILE_CONSISTENT,"L64 retained capacity failure");
    data.l[0].severity = 2; data.l[0].code = 2; data.l[0].epoch = o8(0);
    verdict(GUI_RECONCILE_FAILURE_EVIDENCE,"log contradicts corresponding eligible epoch");
    prepare(0,0,1,'R'); data.nl = 1; data.l[0].sequence = 1; data.l[0].observed_ns = 500;
    data.l[0].frame_id = o16(8192); counts();
    verdict(GUI_RECONCILE_REFERENCE,"log dangling frame");
}

static void bounds_absence(void)
{
    group = "15-attainable-bounds-absence";
    expect(sizeof(gui_reconcile_storage) <= 2097152u,"actual sizeof <=2MiB");
    prepare(0,0,1,'R');
    for (unsigned base = 49; base < 84; base += 5) {
        if (base == 69) continue;
        data.m[base].value.number = 160;
        for (unsigned j = 1; j <= 4; ++j) {
            data.m[base+j].value.chunk.length = 40; memset(data.m[base+j].value.chunk.data,'a',40);
        }
    }
    data.m[GUI_RECORD_M_PID].value.number = UINT64_MAX;
    data.m[GUI_RECORD_M_MAIN_TID].value.number = UINT64_MAX;
    data.m[GUI_RECORD_M_RENDER_TID].value.number = UINT64_MAX;
    verdict(GUI_RECONCILE_CONSISTENT,"legal metadata160 and U64 identity maxima");
    prepare(1,2,2,'Q');
    expect(data.ne == 1175 && data.nc == 126,"reachable source maxima not padded caps");
    verdict(GUI_RECONCILE_CONSISTENT,"attainable dense source boundary");
    prepare(0,0,1,'R'); data.e[0].changed.present = 0;
    data.e[0].changed.value = 255;
    verdict(GUI_RECONCILE_CONSISTENT,"ignored absent value not inspected");
    char row[4097]; memset(row,'1',sizeof row); row[sizeof row-1] = '\n';
    gui_reconcile_begin(&storage); gui_reconcile_file_begin(&storage,GUI_RECORD_M);
    expect(gui_reconcile_row(&storage,row,sizeof row).code == GUI_RECONCILE_CODEC,"malformed row over cap");
    expect(UINT64_C(2048)*200 + UINT64_C(8192)*96 + UINT64_C(8192)*272 +
        UINT64_C(128)*2048 + UINT64_C(5)*4096 + UINT64_C(16384) +
        UINT64_C(64)*256 + UINT64_C(128)*256 == UINT64_C(3772416),
        "independent conservative byte-ceiling arithmetic, not an attainable transcript");
    prepare(0,0,1,'R');
    for (unsigned i = data.na; i < 8192; ++i) {
        memset(&data.a[i],0,sizeof data.a[i]);
        data.a[i].raw_receipt_sequence = (uint16_t)(i+1);
        data.a[i].type = 15; data.a[i].disposition = 2;
    }
    data.na = 8192; counts();
    expect(gui_reconcile_begin(&storage).code == GUI_RECONCILE_OK &&
        file(GUI_RECORD_M).code == GUI_RECONCILE_OK && file(GUI_RECORD_E).code == GUI_RECONCILE_OK,
        "public receipt-capacity prerequisite files");
    gui_record record; record.family = GUI_RECORD_A; record.value.a = data.a[0];
    int all_admitted = gui_reconcile_file_begin(&storage,GUI_RECORD_A).code == GUI_RECONCILE_OK;
    for (unsigned i = 0; i < data.na && all_admitted; ++i) {
        record.value.a = data.a[i];
        all_admitted = emit(&record).code == GUI_RECONCILE_OK;
    }
    expect(all_admitted,"8192 actual receipt rows admitted through public API");
    expect(emit(&record).code == GUI_RECONCILE_CAPACITY,"public receipt row beyond count ceiling rejects");
    prepare(0,0,1,'R');
    for (unsigned i = data.nf; i < 8192; ++i) {
        data.f[i] = data.f[data.nf-1];
        data.f[i].frame_id = (uint16_t)(i+1);
    }
    data.nf = 8192; counts();
    expect(gui_reconcile_begin(&storage).code == GUI_RECONCILE_OK &&
        file(GUI_RECORD_M).code == GUI_RECONCILE_OK && file(GUI_RECORD_E).code == GUI_RECONCILE_OK &&
        file(GUI_RECORD_A).code == GUI_RECONCILE_OK,"public frame-capacity prerequisite files");
    record.family = GUI_RECORD_F; record.value.f = data.f[0];
    all_admitted = gui_reconcile_file_begin(&storage,GUI_RECORD_F).code == GUI_RECONCILE_OK;
    for (unsigned i = 0; i < data.nf && all_admitted; ++i) {
        record.value.f = data.f[i];
        all_admitted = emit(&record).code == GUI_RECONCILE_OK;
    }
    expect(all_admitted,"8192 actual frame rows admitted through public API");
    expect(emit(&record).code == GUI_RECONCILE_CAPACITY,"public frame row beyond count ceiling rejects");
    gui_record_state w; state(&w,2);
    for (unsigned i = 0; i < 24; ++i) {
        w.value.dense.rectangles[i].x = w.value.dense.rectangles[i].y = -8388608;
        w.value.dense.rectangles[i].width = w.value.dense.rectangles[i].height = -8388608;
    }
    w.value.dense.focus = w.value.dense.hover = w.value.dense.pressed = w.value.dense.capture = o8(24);
    w.value.dense.step = o16(65535); w.value.dense.animating = o8(1);
    w.value.dense.pointer_x_q256 = w.value.dense.pointer_y_q256 = oi32(-8388608);
    w.value.dense.buttons.value = w.value.dense.mods.value = UINT32_MAX;
    char payload[995];
    gui_record_result r = gui_record_state_encode(&w,payload,sizeof payload);
    expect(r.code == GUI_RECORD_OK && r.bytes == 985,"actual legal W payload maximum985, not reserve995");
    expect(gui_record_state_encode(&w,payload,984).code == GUI_RECORD_BUFFER,"legal payload exact storage boundary");
    printf("reconcile storage sizeof=%zu bytes\n",sizeof(gui_reconcile_storage));
}

static void oracle_separation(void)
{
    group = "16-internally-consistent-wrong-native-sources";
    static const unsigned char source_text[] = "native";
    prepare(0,0,1,'R');
    const gui_record_controls *claimed = &data.c[0].state.value.controls;
    expect(claimed->text.present && (claimed->text.value.length != sizeof source_text-1 ||
        memcmp(claimed->text.value.data,source_text,sizeof source_text-1) != 0),
        "fixed independent source-state witness differs from fixture-echo observation");
    expect(data.c[0].state_digest == UINT64_C(0x7959df7474ab9778) &&
        data.f[0].state_digest == data.c[0].state_digest,
        "submitted C/F share the claimed payload identity, not the distinct source witness");
    verdict(GUI_RECONCILE_CONSISTENT,"fixture-echo C/F cannot prove actual native source");
    prepare(0,0,1,'R');
    const gui_record_a source_cleanup = {16,6,5,UINT64_C(12510000045),
        {1,0},{1,0},0,0,4,17};
    memmove(&data.a[17],&data.a[16],(data.na-16)*sizeof data.a[0]);
    data.a[16] = source_cleanup; ++data.na;
    for (unsigned i = 17; i < data.na; ++i) data.a[i].raw_receipt_sequence = (uint16_t)(i+1);
    ++data.e[15].callback_count; ++data.p[1].receipt_count; counts();
    gui_record witness; witness.family = GUI_RECORD_A; witness.value.a = source_cleanup;
    char included_row[96], omitted_row[96];
    gui_record_result included = gui_record_encode(&witness,included_row,sizeof included_row);
    expect(included.code == GUI_RECORD_OK && data.na == 436 && data.e[15].callback_count == 2 &&
        data.p[1].receipt_count == 201,"cleanup control contains the independent source receipt");
    verdict(GUI_RECONCILE_CONSISTENT,"complete transcript retains actual cleanup source witness");
    memmove(&data.a[16],&data.a[17],(data.na-17)*sizeof data.a[0]);
    --data.na;
    for (unsigned i = 16; i < data.na; ++i) data.a[i].raw_receipt_sequence = (uint16_t)(i+1);
    --data.e[15].callback_count; --data.p[1].receipt_count; counts();
    witness.value.a = data.a[16];
    gui_record_result omitted = gui_record_encode(&witness,omitted_row,sizeof omitted_row);
    expect(included.code == GUI_RECORD_OK && omitted.code == GUI_RECORD_OK &&
        (included.bytes != omitted.bytes || memcmp(included_row,omitted_row,included.bytes) != 0) &&
        data.na == 435 && data.e[15].callback_count == 1 && data.p[1].receipt_count == 200 &&
        data.a[16].event_id == 17 && data.a[16].action_index == 1,
        "omitted-cleanup wire and adjusted counts differ from the submitted control");
    expect(source_cleanup.event_id == 16 && source_cleanup.action_index == 6 &&
        source_cleanup.receipt_ns == UINT64_C(12510000045) && source_cleanup.raw_receipt_sequence == 17,
        "independent actual-cleanup source witness remains unchanged after wire omission");
    verdict(GUI_RECONCILE_CONSISTENT,"omitted cleanup with adjusted counts cannot prove native completeness");
    prepare(0,0,1,'R'); coalesce(6,11);
    verdict(GUI_RECONCILE_CONSISTENT,"later compatible descendant cannot prove first eligible frame");
    prepare(0,0,1,'R');
    perf(&data.p[0],1,900,100,100);
    data.p[0].instructions_begin_read_ns = data.p[0].cycles_begin_read_ns;
    data.p[0].instructions_end_read_ns = data.p[0].cycles_end_read_ns;
    data.p[0].instructions_begin_raw = o64(0); data.p[0].instructions_end_raw = o64(123);
    data.p[0].instructions_begin_enabled_ns = data.p[0].instructions_begin_running_ns = o64(0);
    data.p[0].instructions_end_enabled_ns = data.p[0].instructions_end_running_ns = o64(100);
    data.p[0].instructions_status = 1;
    gui_record_o64 exchanged = data.p[0].cycles_end_raw;
    data.p[0].cycles_end_raw = data.p[0].instructions_end_raw;
    data.p[0].instructions_end_raw = exchanged;
    verdict(GUI_RECONCILE_CONSISTENT,"exchanged plausible raw perf tuples cannot prove source");
}

int main(void)
{
    source_identities(); process_mapping(); stream_lifecycle(); metadata_assembly();
    action_association(); cancellation(); library_stages(); associations_timing();
    deadlines(); digest_bytes(); consumption_limitation(); closure();
    accounting_compatibility(); logs_environment(); bounds_absence(); oracle_separation();
    printf("gui compare reconcile: %u checks, %u failures (internal consistency only)\n",checks,failures);
    return failures ? 1 : 0;
}
