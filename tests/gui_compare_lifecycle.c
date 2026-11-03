#include "gui_compare_lifecycle.h"

static gui_fixture_status valid(const gui_lifecycle_spec *s)
{
    if (!s) return GUI_FIXTURE_ARGUMENT;
    if ((unsigned)s->cohort>GUI_LIFECYCLE_QUALIFICATION ||
        (unsigned)s->scene>GUI_FIXTURE_DENSE ||
        (s->dpr!=GUI_LIFECYCLE_DPR1 && s->dpr!=GUI_LIFECYCLE_DPR2))
        return GUI_FIXTURE_RANGE;
    return GUI_FIXTURE_OK;
}

gui_fixture_status gui_lifecycle_counts(const gui_lifecycle_spec *s,
    gui_lifecycle_census *out)
{
    static const size_t active[]={430,100,1160}, primary[]={310,100,1020};
    static const size_t prep[]={3,4,7}, epochs[]={3,2,5};
    static const size_t seat[]={853,104,567}, modifiers[]={160,0,0};
    static const size_t protocol[]={1186,308,1134}, checkpoints[]={112,13,118};
    static const size_t faults[]={6,2,4}, captures[]={7,5,10}, normal[]={4,3,6};
    gui_fixture_status status=valid(s);
    if (status!=GUI_FIXTURE_OK) return status;
    if (!out) return GUI_FIXTURE_ARGUMENT;
    size_t i=(size_t)s->scene;
    int q=s->cohort==GUI_LIFECYCLE_QUALIFICATION;
    gui_lifecycle_census c={0};
    c.active_events=active[i]; c.active_primary=primary[i];
    c.active_routing=c.active_events-c.active_primary;
    c.preparation_events=prep[i]; c.native_sizes=2; c.epochs=epochs[i];
    c.fault_input_events=q?(i==0?32:(i==2?6:0)):0;
    c.events=c.active_events+c.preparation_events+c.fault_input_events+2;
    c.seat_actions=seat[i]+(q?(i==0?73:(i==2?6:0)):0);
    c.modifier_requests=modifiers[i]+(q && i==0?12:0);
    c.protocol_requests=protocol[i]+(q?(i==0?88:(i==2?12:0)):0);
    c.native_ticks=i==2?600:0;
    c.checkpoints=checkpoints[i]+(q?(i==0?12:(i==1?3:8)):0);
    c.faults=q?faults[i]:0; c.captures=q?captures[i]:0;
    c.normal_captures=q?normal[i]:0;
    c.conditional_cancellations=1; c.conditional_checkpoints=2;
    c.cancellation_action_max=3; c.cancellation_seat_max=2;
    c.cancellation_request_max=3;
    c.event_limit=2048; c.receipt_limit=8192; c.frame_limit=8192;
    c.checkpoint_limit=128;
    *out=c;
    return GUI_FIXTURE_OK;
}

static void pointer(gui_fixture_event *e, gui_fixture_event_kind kind,
    int x, int y, int held)
{
    e->kind=kind; e->input.pointer.x=x; e->input.pointer.y=y;
    e->input.pointer.held_left=held;
}

static void key(gui_fixture_event *e, gui_fixture_key k, int shift)
{
    e->kind=GUI_FIXTURE_KEYTAP; e->input.keytap.key=k;
    e->input.keytap.shift=shift;
}

static unsigned kind_code(const gui_fixture_event *e)
{
    switch (e->kind) {
    case GUI_FIXTURE_MOVE: return 1;
    case GUI_FIXTURE_PRESS: return 2;
    case GUI_FIXTURE_RELEASE: return 3;
    case GUI_FIXTURE_KEYTAP: return e->input.keytap.shift?5:4;
    case GUI_FIXTURE_WHEEL: return 6;
    case GUI_FIXTURE_TICK: return 7;
    }
    return 0;
}

static gui_fixture_status active_event(gui_lifecycle_event *e,
    gui_fixture_epoch epoch, int epoch_index, size_t index)
{
    gui_fixture_status status=gui_fixture_event_at(e->active.scene,epoch,index,&e->active);
    if (status!=GUI_FIXTURE_OK) return status;
    e->origin=GUI_LIFECYCLE_ACTIVE; e->epoch_index=epoch_index;
    e->kind_code=kind_code(&e->active);
    return GUI_FIXTURE_OK;
}

static gui_fixture_status controls_event(size_t n, int q, gui_lifecycle_event *e)
{
    if (n<200) return active_event(e,GUI_FIXTURE_CONTROLS_HOVER,1,n);
    n-=200;
    if (n<230) return active_event(e,GUI_FIXTURE_CONTROLS_EDIT,2,n);
    n-=230;
    if (!q || n>=32) return GUI_FIXTURE_RANGE;
    e->origin=GUI_LIFECYCLE_FAULT_INPUT;
    if (n<24) {
        gui_fixture_event replay;
        size_t source=n<19?n:(n==19?18:n-1);
        gui_fixture_status status=gui_fixture_event_at(GUI_FIXTURE_CONTROLS,
            GUI_FIXTURE_CONTROLS_EDIT,source,&replay);
        if (status!=GUI_FIXTURE_OK) return status;
        e->active=replay; e->fault=GUI_LIFECYCLE_DROPPED_EDIT;
    } else if (n<26) {
        key(&e->active,n==24?GUI_FIXTURE_KEY_LEFT:GUI_FIXTURE_KEY_END,n==24);
        e->fault=GUI_LIFECYCLE_SKIPPED_REDRAW;
    } else {
        key(&e->active,n%2?GUI_FIXTURE_KEY_END:GUI_FIXTURE_KEY_HOME,0);
        e->fault=n<28?GUI_LIFECYCLE_EARLY_FENCE:
            (n<30?GUI_LIFECYCLE_WRONG_GENERATION:GUI_LIFECYCLE_MISSING_INPUT);
    }
    return GUI_FIXTURE_OK;
}

static gui_fixture_status dense_event(size_t n, int q, gui_lifecycle_event *e)
{
    if (n<80) return active_event(e,GUI_FIXTURE_DENSE_HOVER,1,n);
    n-=80;
    if (n<240) return active_event(e,GUI_FIXTURE_DENSE_DRAG,2,n);
    n-=240;
    if (n<240) return active_event(e,GUI_FIXTURE_DENSE_RESIZE,3,n);
    n-=240;
    if (q && n<6) {
        static const int x[]={64,64,144,64,64,1170}, y[]={42,42,82,42,42,12};
        gui_fixture_event_kind k=n==1?GUI_FIXTURE_PRESS:
            (n==4?GUI_FIXTURE_RELEASE:GUI_FIXTURE_MOVE);
        e->origin=GUI_LIFECYCLE_FAULT_INPUT; e->fault=GUI_LIFECYCLE_DAMAGE;
        pointer(&e->active,k,x[n],y[n],n>=2 && n<=4);
        return GUI_FIXTURE_OK;
    }
    if (q) n-=6;
    if (n<4) {
        e->origin=GUI_LIFECYCLE_ANIMATION_PREPARATION;
        pointer(&e->active,n==1?GUI_FIXTURE_PRESS:
            (n==2?GUI_FIXTURE_RELEASE:GUI_FIXTURE_MOVE),
            n==3?1170:1060,n==3?12:16,n==2);
        return GUI_FIXTURE_OK;
    }
    return active_event(e,GUI_FIXTURE_DENSE_ANIMATION,4,n-4);
}

gui_fixture_status gui_lifecycle_event_at(const gui_lifecycle_spec *s,
    size_t index, gui_lifecycle_event *out)
{
    gui_lifecycle_census c;
    gui_fixture_status status=gui_lifecycle_counts(s,&c);
    if (status!=GUI_FIXTURE_OK) return status;
    if (!out) return GUI_FIXTURE_ARGUMENT;
    if (index>=c.events) return GUI_FIXTURE_RANGE;
    gui_lifecycle_event e={0};
    e.event_id=index+1; e.epoch_index=-1; e.active.scene=s->scene;
    e.active.epoch=GUI_FIXTURE_IDLE; e.active.index=SIZE_MAX;
    e.active.primary_ordinal=SIZE_MAX;
    if (index<3) {
        e.origin=GUI_LIFECYCLE_ACTIVATION;
        pointer(&e.active,index==0?GUI_FIXTURE_MOVE:
            (index==1?GUI_FIXTURE_PRESS:GUI_FIXTURE_RELEASE),1170,12,index==2);
    } else if (index>=c.events-2) {
        int outward=index==c.events-2;
        const gui_fixture_common *common=gui_fixture_common_data();
        e.origin=outward?GUI_LIFECYCLE_OUTWARD:GUI_LIFECYCLE_RETURN;
        e.kind_code=8;
        e.native_width=outward?common->outward_client.w:common->client.w;
        e.native_height=outward?common->outward_client.h:common->client.h;
    } else {
        size_t n=index-3;
        int q=s->cohort==GUI_LIFECYCLE_QUALIFICATION;
        if (s->scene==GUI_FIXTURE_CONTROLS) status=controls_event(n,q,&e);
        else if (s->scene==GUI_FIXTURE_DOCUMENT) {
            if (!n) {
                e.origin=GUI_LIFECYCLE_DOCUMENT_PREPARATION;
                pointer(&e.active,GUI_FIXTURE_MOVE,400,300,0);
            } else status=active_event(&e,GUI_FIXTURE_DOCUMENT_SCROLL,1,n-1);
        } else status=dense_event(n,q,&e);
        if (status!=GUI_FIXTURE_OK) return status;
    }
    if (e.origin!=GUI_LIFECYCLE_ACTIVE) {
        e.active.epoch=GUI_FIXTURE_IDLE; e.active.index=SIZE_MAX;
        e.active.role=GUI_FIXTURE_ROUTING_ONLY; e.active.primary_ordinal=SIZE_MAX;
        e.active.offset_ns=0;
    }
    if (!e.kind_code) e.kind_code=kind_code(&e.active);
    *out=e;
    return GUI_FIXTURE_OK;
}

gui_fixture_status gui_lifecycle_action_count(const gui_lifecycle_spec *s,
    size_t index, size_t *out)
{
    if (!out) return GUI_FIXTURE_ARGUMENT;
    gui_lifecycle_event e;
    gui_fixture_status status=gui_lifecycle_event_at(s,index,&e);
    if (status!=GUI_FIXTURE_OK) return status;
    if (e.origin==GUI_LIFECYCLE_ACTIVE)
        return gui_fixture_action_count(s->scene,e.active.epoch,e.active.index,out);
    *out=e.kind_code==8?0:(e.active.kind==GUI_FIXTURE_KEYTAP?
        (e.active.input.keytap.shift?6:2):1);
    return GUI_FIXTURE_OK;
}

gui_fixture_status gui_lifecycle_action_at(const gui_lifecycle_spec *s,
    size_t index, size_t action_index, gui_fixture_action *out)
{
    if (!out) return GUI_FIXTURE_ARGUMENT;
    gui_lifecycle_event e;
    gui_fixture_status status=gui_lifecycle_event_at(s,index,&e);
    if (status!=GUI_FIXTURE_OK) return status;
    if (e.origin==GUI_LIFECYCLE_ACTIVE)
        return gui_fixture_action_at(s->scene,e.active.epoch,e.active.index,action_index,out);
    size_t count;
    status=gui_lifecycle_action_count(s,index,&count);
    if (status!=GUI_FIXTURE_OK) return status;
    if (action_index>=count) return GUI_FIXTURE_RANGE;
    gui_fixture_action a={0};
    switch (e.active.kind) {
    case GUI_FIXTURE_MOVE:
        a.kind=GUI_FIXTURE_ACTION_MOVE;
        a.input.move.x=e.active.input.pointer.x; a.input.move.y=e.active.input.pointer.y;
        break;
    case GUI_FIXTURE_PRESS: case GUI_FIXTURE_RELEASE:
        a.kind=GUI_FIXTURE_ACTION_BUTTON;
        a.input.button_down=e.active.kind==GUI_FIXTURE_PRESS;
        break;
    case GUI_FIXTURE_KEYTAP:
        if (e.active.input.keytap.shift && (action_index==1 || action_index==5)) {
            a.kind=GUI_FIXTURE_ACTION_MODIFIERS; a.input.depressed_shift=action_index==1;
        } else {
            a.kind=GUI_FIXTURE_ACTION_KEY;
            if (e.active.input.keytap.shift) {
                a.input.key.key=(action_index==0 || action_index==4)?
                    GUI_FIXTURE_KEY_SHIFT:e.active.input.keytap.key;
                a.input.key.down=action_index==0 || action_index==2;
            } else {
                a.input.key.key=e.active.input.keytap.key; a.input.key.down=action_index==0;
            }
        }
        break;
    case GUI_FIXTURE_WHEEL: case GUI_FIXTURE_TICK: return GUI_FIXTURE_RANGE;
    }
    *out=a;
    return GUI_FIXTURE_OK;
}

static gui_lifecycle_checkpoint checkpoint(size_t id, size_t event,
    int epoch_index, gui_fixture_epoch epoch, unsigned reason,
    gui_lifecycle_trigger trigger)
{
    gui_lifecycle_checkpoint c={0};
    c.checkpoint_id=id; c.event_id=event; c.before_event_id=event+1;
    c.epoch_index=epoch_index; c.epoch=epoch; c.reason=reason; c.trigger=trigger;
    return c;
}

static gui_lifecycle_checkpoint epoch_end(size_t id, size_t event,
    int epoch_index, gui_fixture_epoch epoch, int visible)
{
    return checkpoint(id,event,epoch_index,epoch,visible?7:2,
        visible?GUI_LIFECYCLE_FRAME:GUI_LIFECYCLE_LIVE);
}

static gui_lifecycle_checkpoint controls_checkpoint(size_t id)
{
    static const size_t hover[]={2,5,7,9,19}, edit[]={4,16,18,19,22};
    if (id==4) return checkpoint(id,3,1,GUI_FIXTURE_CONTROLS_HOVER,0,GUI_LIFECYCLE_BASELINE);
    if (id<=54) {
        size_t n=id-5;
        return checkpoint(id,4+20*(n/5)+hover[n%5],1,
            GUI_FIXTURE_CONTROLS_HOVER,1,GUI_LIFECYCLE_APPLIED);
    }
    if (id<=56) return epoch_end(id,203,1,GUI_FIXTURE_CONTROLS_HOVER,id==56);
    if (id==57) return checkpoint(id,203,2,GUI_FIXTURE_CONTROLS_EDIT,0,GUI_LIFECYCLE_BASELINE);
    if (id<=107) {
        size_t n=id-58;
        return checkpoint(id,204+23*(n/5)+edit[n%5],2,
            GUI_FIXTURE_CONTROLS_EDIT,1,GUI_LIFECYCLE_APPLIED);
    }
    return epoch_end(id,433,2,GUI_FIXTURE_CONTROLS_EDIT,id==109);
}

static gui_lifecycle_checkpoint document_checkpoint(size_t id)
{
    if (id==4) return checkpoint(id,4,1,GUI_FIXTURE_DOCUMENT_SCROLL,0,GUI_LIFECYCLE_BASELINE);
    if (id<=8) return checkpoint(id,4+25*(id-4),1,GUI_FIXTURE_DOCUMENT_SCROLL,
        1,GUI_LIFECYCLE_APPLIED);
    return epoch_end(id,104,1,GUI_FIXTURE_DOCUMENT_SCROLL,id==10);
}

static gui_lifecycle_checkpoint dense_checkpoint(size_t id, int q)
{
    static const size_t baseline[]={4,37,70}, end_live[]={35,68,101};
    static const size_t starts[]={4,84,324}, stride[]={8,24,24};
    static const size_t hover[]={2,6,7}, motion[]={1,11,22};
    static const gui_fixture_epoch epochs[]={GUI_FIXTURE_DENSE_HOVER,
        GUI_FIXTURE_DENSE_DRAG,GUI_FIXTURE_DENSE_RESIZE};
    if (id<=102) {
        size_t section=id<37?0:(id<70?1:2), base=baseline[section];
        size_t start=starts[section];
        if (id==base) return checkpoint(id,start-1,(int)section+1,epochs[section],
            0,GUI_LIFECYCLE_BASELINE);
        if (id>=end_live[section]) return epoch_end(id,start+10*stride[section]-1,
            (int)section+1,epochs[section],id==end_live[section]+1);
        size_t n=id-base-1;
        size_t offset=section?motion[n%3]:hover[n%3];
        return checkpoint(id,start+stride[section]*(n/3)+offset,(int)section+1,
            epochs[section],1,GUI_LIFECYCLE_APPLIED);
    }
    size_t base=q?109:103, start=q?574:568;
    if (id==base) return checkpoint(id,start-1,4,GUI_FIXTURE_DENSE_ANIMATION,
        0,GUI_LIFECYCLE_BASELINE);
    if (id<=base+10) return checkpoint(id,start-1+60*(id-base),4,
        GUI_FIXTURE_DENSE_ANIMATION,1,GUI_LIFECYCLE_APPLIED);
    return epoch_end(id,start+599,4,GUI_FIXTURE_DENSE_ANIMATION,id==base+12);
}

gui_fixture_status gui_lifecycle_fault_at(const gui_lifecycle_spec *s,
    size_t index, gui_lifecycle_fault_case *out)
{
    static const gui_lifecycle_fault controls[]={GUI_LIFECYCLE_GLYPH,
        GUI_LIFECYCLE_DROPPED_EDIT,GUI_LIFECYCLE_SKIPPED_REDRAW,
        GUI_LIFECYCLE_EARLY_FENCE,GUI_LIFECYCLE_WRONG_GENERATION,GUI_LIFECYCLE_MISSING_INPUT};
    static const gui_lifecycle_fault dense[]={GUI_LIFECYCLE_ALPHA,
        GUI_LIFECYCLE_SHADOW,GUI_LIFECYCLE_DAMAGE,GUI_LIFECYCLE_MARKER_AA};
    gui_lifecycle_census c;
    gui_fixture_status status=gui_lifecycle_counts(s,&c);
    if (status!=GUI_FIXTURE_OK) return status;
    if (!out) return GUI_FIXTURE_ARGUMENT;
    if (index>=c.faults) return GUI_FIXTURE_RANGE;
    gui_lifecycle_fault_case f={0};
    f.timeout_ns=UINT64_C(2000000000);
    f.suppress_action_index=SIZE_MAX; f.suppress_request_index=SIZE_MAX;
    f.recovery_requires_frame=1;
    if (s->scene==GUI_FIXTURE_CONTROLS) {
        f.fault=controls[index]; f.after_checkpoint=109+2*index;
        f.fault_checkpoint=110+2*index; f.recovery_checkpoint=111+2*index;
        if (index==1) {
            f.first_event_id=434; f.last_event_id=457; f.mutation_event_id=452;
        } else if (index>=2) {
            f.first_event_id=458+2*(index-2); f.last_event_id=f.first_event_id+1;
            f.mutation_event_id=f.first_event_id;
        }
        if (index==5) {
            f.suppress_action_index=0; f.suppress_request_index=0;
            f.recovery_requires_frame=0;
        }
    } else if (s->scene==GUI_FIXTURE_DOCUMENT) {
        f.fault=index?GUI_LIFECYCLE_STALE_SIZE:GUI_LIFECYCLE_HALF_DENSITY;
        f.after_checkpoint=index?12:10; f.fault_checkpoint=index?13:11;
        f.recovery_checkpoint=index?14:12;
        if (index) {
            f.first_event_id=105; f.last_event_id=105; f.mutation_event_id=105;
            f.shares_outward_deadline=1;
        }
    } else {
        f.fault=dense[index]; f.after_checkpoint=index==3?121:102+2*index;
        f.fault_checkpoint=index==3?122:103+2*index;
        f.recovery_checkpoint=f.fault_checkpoint+1;
        if (index==2) {
            f.first_event_id=564; f.last_event_id=569; f.mutation_event_id=566;
        }
    }
    *out=f;
    return GUI_FIXTURE_OK;
}

static gui_fixture_status find_fault(const gui_lifecycle_spec *s,
    gui_lifecycle_fault fault, gui_lifecycle_fault_case *out)
{
    gui_lifecycle_census c;
    gui_fixture_status status=gui_lifecycle_counts(s,&c);
    if (status!=GUI_FIXTURE_OK) return status;
    for (size_t i=0;i<c.faults;++i) {
        gui_lifecycle_fault_case f;
        status=gui_lifecycle_fault_at(s,i,&f);
        if (status!=GUI_FIXTURE_OK) return status;
        if (f.fault==fault) { *out=f; return GUI_FIXTURE_OK; }
    }
    return GUI_FIXTURE_RANGE;
}

gui_fixture_status gui_lifecycle_fault_stage_at(const gui_lifecycle_spec *s,
    gui_lifecycle_fault fault, gui_lifecycle_fault_stage stage,
    gui_lifecycle_fault_boundary *out)
{
    if (!out) return GUI_FIXTURE_ARGUMENT;
    gui_lifecycle_fault_case f;
    gui_fixture_status status=find_fault(s,fault,&f);
    if (status!=GUI_FIXTURE_OK) return status;
    if ((unsigned)stage>GUI_LIFECYCLE_FAULT_RECOVER) return GUI_FIXTURE_RANGE;
    gui_lifecycle_fault_boundary b={0}; b.stage=stage; b.fault=fault;
    if (stage==GUI_LIFECYCLE_FAULT_ENABLE) {
        b.after_checkpoint=f.after_checkpoint; b.event_id=f.mutation_event_id;
    } else if (stage==GUI_LIFECYCLE_FAULT_OBSERVE) {
        b.checkpoint_id=f.fault_checkpoint; b.event_id=f.mutation_event_id;
    } else if (stage==GUI_LIFECYCLE_FAULT_DISABLE) {
        b.after_checkpoint=f.fault_checkpoint;
        b.event_id=f.mutation_event_id?f.mutation_event_id+1:0;
        if (fault==GUI_LIFECYCLE_STALE_SIZE) b.event_id=0;
    } else {
        b.after_checkpoint=f.fault_checkpoint; b.checkpoint_id=f.recovery_checkpoint;
        b.event_id=f.last_event_id;
    }
    *out=b;
    return GUI_FIXTURE_OK;
}

static gui_fixture_status fault_checkpoint(const gui_lifecycle_spec *s,
    size_t id, gui_lifecycle_checkpoint *out)
{
    gui_lifecycle_census census;
    gui_fixture_status status=gui_lifecycle_counts(s,&census);
    if (status!=GUI_FIXTURE_OK) return status;
    for (size_t i=0;i<census.faults;++i) {
        gui_lifecycle_fault_case f;
        status=gui_lifecycle_fault_at(s,i,&f);
        if (status!=GUI_FIXTURE_OK) return status;
        if (id!=f.fault_checkpoint && id!=f.recovery_checkpoint) continue;
        int recovery=id==f.recovery_checkpoint;
        size_t event=recovery?f.last_event_id:f.mutation_event_id;
        if (!event) event=s->scene==GUI_FIXTURE_CONTROLS?433:
            (s->scene==GUI_FIXTURE_DOCUMENT?104:(i==3?1173:563));
        unsigned reason=recovery?6:5;
        gui_lifecycle_trigger trigger=recovery?GUI_LIFECYCLE_RECOVERY:GUI_LIFECYCLE_FAULT_SNAPSHOT;
        if (recovery && f.fault==GUI_LIFECYCLE_STALE_SIZE) {
            reason=3; trigger=GUI_LIFECYCLE_NATIVE_FRAME;
        }
        gui_lifecycle_checkpoint c=checkpoint(id,event,-1,GUI_FIXTURE_IDLE,reason,trigger);
        c.fault=f.fault;
        *out=c;
        return GUI_FIXTURE_OK;
    }
    return GUI_FIXTURE_RANGE;
}

gui_fixture_status gui_lifecycle_checkpoint_at(const gui_lifecycle_spec *s,
    size_t index, gui_lifecycle_checkpoint *out)
{
    gui_lifecycle_census census;
    gui_fixture_status status=gui_lifecycle_counts(s,&census);
    if (status!=GUI_FIXTURE_OK) return status;
    if (!out) return GUI_FIXTURE_ARGUMENT;
    if (index>=census.checkpoints) return GUI_FIXTURE_RANGE;
    size_t id=index+1;
    int q=s->cohort==GUI_LIFECYCLE_QUALIFICATION;
    gui_lifecycle_checkpoint c;
    if (id<=3) c=id==1?checkpoint(id,3,0,GUI_FIXTURE_IDLE,0,GUI_LIFECYCLE_BASELINE):
        epoch_end(id,3,0,GUI_FIXTURE_IDLE,id==3);
    else if (s->scene==GUI_FIXTURE_CONTROLS && id<=109) c=controls_checkpoint(id);
    else if (s->scene==GUI_FIXTURE_DOCUMENT && id<=10) c=document_checkpoint(id);
    else if (s->scene==GUI_FIXTURE_DENSE &&
        (id<=102 || (id>=(q?109u:103u) && id<=(q?121u:115u))))
        c=dense_checkpoint(id,q);
    else if (q && fault_checkpoint(s,id,&c)==GUI_FIXTURE_OK) { }
    else if (id==census.checkpoints) {
        c=checkpoint(id,census.events,-1,GUI_FIXTURE_IDLE,6,GUI_LIFECYCLE_CLEANUP);
        c.before_event_id=0;
    } else {
        int outward=id==census.checkpoints-2;
        c=checkpoint(id,census.events-(outward?1:0),-1,GUI_FIXTURE_IDLE,
            outward?3:4,GUI_LIFECYCLE_NATIVE_FRAME);
        if (!outward) c.before_event_id=0;
    }
    *out=c;
    return GUI_FIXTURE_OK;
}

gui_fixture_status gui_lifecycle_capture_at(const gui_lifecycle_spec *s,
    size_t index, gui_lifecycle_capture *out)
{
    static const size_t controls[]={1,59,60,110,112,114,122};
    static const size_t document[]={1,6,11,13,14};
    static const size_t dense[]={1,7,39,72,103,105,107,119,122,124};
    static const gui_lifecycle_capture_label c_labels[]={GUI_LIFECYCLE_CAPTURE_INITIAL,
        GUI_LIFECYCLE_CAPTURE_SELECTED123,GUI_LIFECYCLE_CAPTURE_NOTE09,
        GUI_LIFECYCLE_CAPTURE_FAULT,GUI_LIFECYCLE_CAPTURE_FAULT,
        GUI_LIFECYCLE_CAPTURE_FAULT,GUI_LIFECYCLE_CAPTURE_OUTWARD};
    static const gui_lifecycle_capture_label d_labels[]={GUI_LIFECYCLE_CAPTURE_INITIAL,
        GUI_LIFECYCLE_CAPTURE_OFFSET1500,GUI_LIFECYCLE_CAPTURE_FAULT,
        GUI_LIFECYCLE_CAPTURE_FAULT,GUI_LIFECYCLE_CAPTURE_OUTWARD};
    static const gui_lifecycle_capture_label w_labels[]={GUI_LIFECYCLE_CAPTURE_INITIAL,
        GUI_LIFECYCLE_CAPTURE_RAISED0,GUI_LIFECYCLE_CAPTURE_DRAG_APEX,
        GUI_LIFECYCLE_CAPTURE_RESIZE_APEX,GUI_LIFECYCLE_CAPTURE_FAULT,
        GUI_LIFECYCLE_CAPTURE_FAULT,GUI_LIFECYCLE_CAPTURE_FAULT,
        GUI_LIFECYCLE_CAPTURE_STEP600,GUI_LIFECYCLE_CAPTURE_FAULT,
        GUI_LIFECYCLE_CAPTURE_OUTWARD};
    gui_lifecycle_census census;
    gui_fixture_status status=gui_lifecycle_counts(s,&census);
    if (status!=GUI_FIXTURE_OK) return status;
    if (!out) return GUI_FIXTURE_ARGUMENT;
    if (index>=census.captures) return GUI_FIXTURE_RANGE;
    gui_lifecycle_capture c={0}; c.capture_id=index+1;
    c.checkpoint_id=s->scene==GUI_FIXTURE_CONTROLS?controls[index]:
        (s->scene==GUI_FIXTURE_DOCUMENT?document[index]:dense[index]);
    c.label=s->scene==GUI_FIXTURE_CONTROLS?c_labels[index]:
        (s->scene==GUI_FIXTURE_DOCUMENT?d_labels[index]:w_labels[index]);
    gui_lifecycle_checkpoint cp;
    status=gui_lifecycle_checkpoint_at(s,c.checkpoint_id-1,&cp);
    if (status!=GUI_FIXTURE_OK) return status;
    c.arm_before_event_id=cp.event_id;
    if (c.label==GUI_LIFECYCLE_CAPTURE_INITIAL) {
        c.arm_before_event_id=0; c.arm_before_construction=1;
    } else if (c.label==GUI_LIFECYCLE_CAPTURE_FAULT) {
        gui_lifecycle_fault_case f;
        status=find_fault(s,cp.fault,&f);
        if (status!=GUI_FIXTURE_OK) return status;
        c.fault=cp.fault;
        c.arm_before_event_id=f.mutation_event_id;
        if (!f.mutation_event_id) c.arm_after_checkpoint=f.after_checkpoint;
    } else if (cp.fault==GUI_LIFECYCLE_STALE_SIZE) {
        c.arm_before_event_id=0; c.arm_after_checkpoint=13;
    }
    *out=c;
    return GUI_FIXTURE_OK;
}

gui_fixture_status gui_lifecycle_reserve_at(const gui_lifecycle_spec *s,
    size_t index, size_t stopped_event_id, size_t cancellation_event_id,
    gui_lifecycle_checkpoint *out)
{
    gui_lifecycle_census census;
    gui_fixture_status status=gui_lifecycle_counts(s,&census);
    if (status!=GUI_FIXTURE_OK) return status;
    if (!out) return GUI_FIXTURE_ARGUMENT;
    if (index>=2 || stopped_event_id>census.events ||
        (cancellation_event_id!=0 && cancellation_event_id!=census.events+1))
        return GUI_FIXTURE_RANGE;
    gui_lifecycle_checkpoint c=checkpoint(census.checkpoints+index+1,
        cancellation_event_id?cancellation_event_id:stopped_event_id,
        -1,GUI_FIXTURE_IDLE,index?6:5,
        index?GUI_LIFECYCLE_CLEANUP:GUI_LIFECYCLE_FAILURE);
    c.before_event_id=0;
    *out=c;
    return GUI_FIXTURE_OK;
}

static void release_key(gui_lifecycle_cancellation *c, gui_fixture_key keycode)
{
    gui_fixture_action *a=&c->actions[c->action_count++];
    a->kind=GUI_FIXTURE_ACTION_KEY; a->input.key.key=keycode; a->input.key.down=0;
    ++c->seat_actions; ++c->protocol_requests;
}

gui_fixture_status gui_lifecycle_cancel(const gui_lifecycle_spec *s,
    size_t stopped_event_id, const gui_lifecycle_ledger *ledger,
    gui_lifecycle_cancellation *out)
{
    gui_lifecycle_census census;
    gui_fixture_status status=gui_lifecycle_counts(s,&census);
    if (status!=GUI_FIXTURE_OK) return status;
    if (!ledger || !out) return GUI_FIXTURE_ARGUMENT;
    unsigned shift=1u<<GUI_FIXTURE_KEY_SHIFT;
    unsigned allowed=(shift<<1)-1, other=ledger->key_bits&~shift;
    if (stopped_event_id>census.events || (ledger->key_bits&~allowed) ||
        (ledger->left_button!=0 && ledger->left_button!=1) ||
        (ledger->depressed_shift!=0 && ledger->depressed_shift!=1) ||
        (other && (other&(other-1))) ||
        (ledger->left_button && (ledger->key_bits || ledger->depressed_shift)) ||
        (other && (!!ledger->depressed_shift!=!!(ledger->key_bits&shift))))
        return GUI_FIXTURE_RANGE;
    gui_lifecycle_cancellation c={0}; c.kind_code=14;
    if (ledger->left_button) {
        c.actions[0].kind=GUI_FIXTURE_ACTION_BUTTON; c.actions[0].input.button_down=0;
        c.action_count=1; c.seat_actions=1; c.protocol_requests=2;
    } else {
        for (unsigned k=0;k<(unsigned)GUI_FIXTURE_KEY_SHIFT;++k)
            if (other&(1u<<k)) release_key(&c,(gui_fixture_key)k);
        if (ledger->key_bits&shift) release_key(&c,GUI_FIXTURE_KEY_SHIFT);
        if (ledger->depressed_shift) {
            c.actions[c.action_count].kind=GUI_FIXTURE_ACTION_MODIFIERS;
            c.actions[c.action_count++].input.depressed_shift=0;
            ++c.protocol_requests;
        }
    }
    if (c.action_count) c.event_id=census.events+1;
    *out=c;
    return GUI_FIXTURE_OK;
}
