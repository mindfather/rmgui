#include "gui_compare_lifecycle.h"
#include <stdio.h>
#include <string.h>

static size_t checks,failures;
static void expect(int condition, const char *name)
{
    ++checks;
    if (!condition) { ++failures; fprintf(stderr,"FAIL gui compare lifecycle: %s\n",name); }
}

static int same_input(const gui_fixture_event *a, const gui_fixture_event *b)
{
    if (a->kind!=b->kind) return 0;
    switch (a->kind) {
    case GUI_FIXTURE_MOVE: case GUI_FIXTURE_PRESS: case GUI_FIXTURE_RELEASE:
        return a->input.pointer.x==b->input.pointer.x &&
            a->input.pointer.y==b->input.pointer.y &&
            a->input.pointer.held_left==b->input.pointer.held_left;
    case GUI_FIXTURE_KEYTAP:
        return a->input.keytap.key==b->input.keytap.key &&
            a->input.keytap.shift==b->input.keytap.shift;
    case GUI_FIXTURE_WHEEL:
        return a->input.wheel.notches==b->input.wheel.notches &&
            a->input.wheel.wire_q8==b->input.wheel.wire_q8;
    case GUI_FIXTURE_TICK: return a->input.tick==b->input.tick;
    }
    return 0;
}

static int same_action(const gui_fixture_action *a, const gui_fixture_action *b)
{
    if (a->kind!=b->kind) return 0;
    switch (a->kind) {
    case GUI_FIXTURE_ACTION_MOVE:
        return a->input.move.x==b->input.move.x && a->input.move.y==b->input.move.y;
    case GUI_FIXTURE_ACTION_BUTTON: return a->input.button_down==b->input.button_down;
    case GUI_FIXTURE_ACTION_KEY:
        return a->input.key.key==b->input.key.key && a->input.key.down==b->input.key.down;
    case GUI_FIXTURE_ACTION_MODIFIERS: return a->input.depressed_shift==b->input.depressed_shift;
    case GUI_FIXTURE_ACTION_WHEEL:
        return a->input.wheel.notches==b->input.wheel.notches &&
            a->input.wheel.wire_q8==b->input.wheel.wire_q8;
    case GUI_FIXTURE_ACTION_TICK: return a->input.tick==b->input.tick;
    }
    return 0;
}

static int primary(const gui_fixture_event *e)
{
    unsigned ms=(unsigned)(e->offset_ns/UINT64_C(1000000)%1000);
    switch (e->epoch) {
    case GUI_FIXTURE_CONTROLS_HOVER:
        return ms==70 || ms==170 || ms==240 || ms==280 || ms==320 ||
            ms==470 || ms==510 || ms==550 || ms==590 || ms==800 || ms==840;
    case GUI_FIXTURE_CONTROLS_EDIT: return e->kind==GUI_FIXTURE_KEYTAP;
    case GUI_FIXTURE_DOCUMENT_SCROLL: case GUI_FIXTURE_DENSE_ANIMATION: return 1;
    case GUI_FIXTURE_DENSE_HOVER: return ms==40 || ms==540;
    case GUI_FIXTURE_DENSE_DRAG: case GUI_FIXTURE_DENSE_RESIZE:
        return e->kind==GUI_FIXTURE_MOVE && e->input.pointer.held_left;
    case GUI_FIXTURE_IDLE: return 0;
    }
    return 0;
}

static void census_test(gui_lifecycle_spec s)
{
    static const size_t totals[2][3]={{435,106,1169},{467,106,1175}};
    static const size_t seats[2][3]={{853,104,567},{926,104,573}};
    static const size_t mods[2][3]={{160,0,0},{172,0,0}};
    static const size_t requests[2][3]={{1186,308,1134},{1274,308,1146}};
    static const size_t snapshots[2][3]={{112,13,118},{124,16,126}};
    static const size_t active[]={430,100,1160}, scored[]={310,100,1020};
    gui_lifecycle_census c;
    expect(gui_lifecycle_counts(&s,&c)==GUI_FIXTURE_OK,"valid fixed spec");
    size_t q=(size_t)s.cohort, scene=(size_t)s.scene;
    expect(c.events==totals[q][scene] && c.checkpoints==snapshots[q][scene],"external E/C census");
    expect(c.active_events==active[scene] && c.active_primary==scored[scene] &&
        c.active_routing==active[scene]-scored[scene],"unchanged ACTIVE populations");
    expect(c.conditional_cancellations==1 && c.conditional_checkpoints==2 &&
        c.events+1<=2048 && c.checkpoints+2<=128,"conditional rows fit without replacing snapshots");
    expect(c.event_limit==2048 && c.receipt_limit==8192 && c.frame_limit==8192 &&
        c.checkpoint_limit==128,"runtime failure ceilings, not fanout proof");
    size_t seat=0,mod=0,protocol=0,ticks=0,native=0,act=0,score=0,prep=0,fault=0;
    size_t next[8]={0},ordinal[8]={0};
    unsigned keys=0;
    int held=0,shift=0,x=0,y=0,last_epoch=0;
    for (size_t i=0;i<c.events;++i) {
        gui_lifecycle_event e;
        if (gui_lifecycle_event_at(&s,i,&e)!=GUI_FIXTURE_OK) {
            expect(0,"every scheduled event expands"); continue;
        }
        expect(e.event_id==i+1,"contiguous process-local order");
        if (e.origin==GUI_LIFECYCLE_ACTIVE) {
            gui_fixture_event ref;
            gui_fixture_epoch epoch=e.active.epoch;
            expect((int)epoch>=last_epoch,"ACTIVE epochs retain original order");
            last_epoch=(int)epoch;
            expect(e.active.index==next[epoch]++,"no ACTIVE input lost or duplicated");
            expect(gui_fixture_event_at(s.scene,epoch,e.active.index,&ref)==GUI_FIXTURE_OK &&
                same_input(&e.active,&ref) && e.active.offset_ns==ref.offset_ns,
                "original ACTIVE payload and absolute offset");
            int p=primary(&e.active);
            expect((e.active.role==GUI_FIXTURE_PRIMARY)==p,"prospective primary role independent of repaint");
            expect(e.active.primary_ordinal==(p?ordinal[epoch]++:SIZE_MAX),"original epoch primary ordinal");
            ++act; score+=(size_t)p;
        } else {
            expect(e.epoch_index==-1 && e.active.role==GUI_FIXTURE_ROUTING_ONLY &&
                e.active.primary_ordinal==SIZE_MAX && e.active.index==SIZE_MAX,
                "lifecycle cannot drift into primary denominator");
            if (e.origin==GUI_LIFECYCLE_FAULT_INPUT) ++fault;
            else if (e.kind_code!=8) ++prep;
        }
        if (e.kind_code==8) {
            expect(i>=c.events-2 && !held && !keys && !shift,"native directions follow all inputs");
            int outward=i==c.events-2;
            expect(e.origin==(outward?GUI_LIFECYCLE_OUTWARD:GUI_LIFECYCLE_RETURN) &&
                e.native_width==(outward?1280:1180) && e.native_height==(outward?820:760),
                "real native geometry intent, not fake pointer action");
            ++native;
        }
        size_t count=99;
        expect(gui_lifecycle_action_count(&s,i,&count)==GUI_FIXTURE_OK && count<=6,
            "bounded action expansion");
        expect((count==0)==(e.kind_code==8),"native size has no seat actions");
        for (size_t j=0;j<count;++j) {
            gui_fixture_action a;
            expect(gui_lifecycle_action_at(&s,i,j,&a)==GUI_FIXTURE_OK,"every action expands");
            if (e.origin==GUI_LIFECYCLE_ACTIVE) {
                gui_fixture_action ref;
                expect(gui_fixture_action_at(s.scene,e.active.epoch,e.active.index,j,&ref)==
                    GUI_FIXTURE_OK && same_action(&a,&ref),"ACTIVE low-level expansion unchanged");
            }
            switch (a.kind) {
            case GUI_FIXTURE_ACTION_MOVE:
                x=a.input.move.x; y=a.input.move.y; ++seat; protocol+=2; break;
            case GUI_FIXTURE_ACTION_BUTTON:
                expect(a.input.button_down!=held,"no duplicate orphan button transition");
                held=a.input.button_down; ++seat; protocol+=2; break;
            case GUI_FIXTURE_ACTION_KEY: {
                unsigned bit=1u<<a.input.key.key;
                expect(!!(keys&bit)!=a.input.key.down,"no lost or duplicate key transition");
                if (a.input.key.down) keys|=bit; else keys&=~bit;
                ++seat; ++protocol; break;
            }
            case GUI_FIXTURE_ACTION_MODIFIERS:
                expect(a.input.depressed_shift!=shift,"modifier transitions remain paired");
                shift=a.input.depressed_shift; ++mod; ++protocol; break;
            case GUI_FIXTURE_ACTION_WHEEL:
                expect(x==400 && y==300 && !held,"scroll preparation really places pointer");
                ++seat; protocol+=3; break;
            case GUI_FIXTURE_ACTION_TICK:
                expect(x==1170 && y==12 && !held,"animation arm leaves genuine blank pointer");
                ++ticks; break;
            }
        }
        expect(!keys && !shift,"each complete transaction releases keys/modifiers");
        if (e.kind_code>=1 && e.kind_code<=3)
            expect(x==e.active.input.pointer.x && y==e.active.input.pointer.y,
                "button coordinates cannot hide a pointer warp");
    }
    expect(seat==seats[q][scene] && mod==mods[q][scene] && protocol==requests[q][scene],
        "independently expanded nominal physical/modifier/protocol census");
    expect(seat==c.seat_actions && mod==c.modifier_requests && protocol==c.protocol_requests,
        "reported counts match consumer expansion");
    expect(native==2 && act==active[scene] && score==scored[scene] &&
        prep==c.preparation_events && fault==c.fault_input_events && ticks==c.native_ticks,
        "every event belongs to exactly one fixed population");
    expect(!held && !keys && !shift,"successful schedule needs no ceremonial release");
}

static size_t epoch_first(const gui_lifecycle_spec *s, gui_fixture_epoch epoch)
{
    gui_lifecycle_census c;
    expect(gui_lifecycle_counts(s,&c)==GUI_FIXTURE_OK,"reference census available");
    for (size_t i=0;i<c.events;++i) {
        gui_lifecycle_event e;
        if (gui_lifecycle_event_at(s,i,&e)==GUI_FIXTURE_OK &&
            e.origin==GUI_LIFECYCLE_ACTIVE && e.active.epoch==epoch) return i+1;
    }
    expect(0,"required ACTIVE epoch exists");
    return 0;
}

static size_t fault_first(const gui_lifecycle_spec *s, gui_lifecycle_fault fault)
{
    gui_lifecycle_census c;
    expect(gui_lifecycle_counts(s,&c)==GUI_FIXTURE_OK,"reference fault census");
    for (size_t i=0;i<c.events;++i) {
        gui_lifecycle_event e;
        if (gui_lifecycle_event_at(s,i,&e)==GUI_FIXTURE_OK && e.fault==fault) return i+1;
    }
    expect(0,"genuine fault inputs exist");
    return 0;
}

static void compare_checkpoint(const gui_lifecycle_spec *s, size_t *index,
    size_t event_id, int epoch_index, gui_fixture_epoch epoch, unsigned reason,
    gui_lifecycle_trigger trigger, gui_lifecycle_fault fault)
{
    gui_lifecycle_checkpoint c;
    expect(gui_lifecycle_checkpoint_at(s,*index,&c)==GUI_FIXTURE_OK,"complete ordered checkpoint census");
    expect(c.checkpoint_id==*index+1 && c.event_id==event_id && c.reason==reason &&
        c.epoch_index==epoch_index && c.epoch==epoch && c.trigger==trigger && c.fault==fault,
        "checkpoint trigger/epoch/stimulus/reason matches independent traversal");
    gui_lifecycle_census census;
    expect(gui_lifecycle_counts(s,&census)==GUI_FIXTURE_OK,"checkpoint reference count");
    size_t before=event_id==census.events?0:event_id+1;
    expect(c.before_event_id==before,"required observation precedes next mutating input");
    ++*index;
}

static int intermediate(const gui_fixture_event *e)
{
    unsigned ms=(unsigned)(e->offset_ns/UINT64_C(1000000)%1000);
    switch (e->epoch) {
    case GUI_FIXTURE_CONTROLS_HOVER:
        return ms==70 || ms==170 || ms==240 || ms==320 || ms==840;
    case GUI_FIXTURE_CONTROLS_EDIT:
        return ms==120 || ms==400 || ms==540 || ms==640 || ms==840;
    case GUI_FIXTURE_DOCUMENT_SCROLL: return (e->index+1)%25==0;
    case GUI_FIXTURE_DENSE_HOVER: return ms==80 || ms==580 || ms==800;
    case GUI_FIXTURE_DENSE_DRAG: case GUI_FIXTURE_DENSE_RESIZE:
        return ms==20 || ms==220 || ms==460;
    case GUI_FIXTURE_DENSE_ANIMATION: return e->input.tick%60==0;
    case GUI_FIXTURE_IDLE: return 0;
    }
    return 0;
}

static size_t reference_epoch(const gui_lifecycle_spec *s, size_t *index,
    gui_fixture_epoch epoch, int local)
{
    size_t total=0,scored=0,start=epoch_first(s,epoch);
    expect(gui_fixture_epoch_counts(s->scene,epoch,&total,&scored)==GUI_FIXTURE_OK,
        "independent ACTIVE reference length");
    compare_checkpoint(s,index,start-1,local,epoch,0,GUI_LIFECYCLE_BASELINE,GUI_LIFECYCLE_FAULT_NONE);
    for (size_t i=0;i<total;++i) {
        gui_fixture_event e;
        expect(gui_fixture_event_at(s->scene,epoch,i,&e)==GUI_FIXTURE_OK,"independent reference input");
        if (intermediate(&e)) compare_checkpoint(s,index,start+i,local,epoch,1,
            GUI_LIFECYCLE_APPLIED,GUI_LIFECYCLE_FAULT_NONE);
    }
    compare_checkpoint(s,index,start+total-1,local,epoch,2,GUI_LIFECYCLE_LIVE,GUI_LIFECYCLE_FAULT_NONE);
    compare_checkpoint(s,index,start+total-1,local,epoch,7,GUI_LIFECYCLE_FRAME,GUI_LIFECYCLE_FAULT_NONE);
    return start+total-1;
}

static void reference_fault(const gui_lifecycle_spec *s, size_t *index,
    gui_lifecycle_fault fault, size_t mutation, size_t recovery)
{
    compare_checkpoint(s,index,mutation,-1,GUI_FIXTURE_IDLE,5,
        GUI_LIFECYCLE_FAULT_SNAPSHOT,fault);
    compare_checkpoint(s,index,recovery,-1,GUI_FIXTURE_IDLE,6,GUI_LIFECYCLE_RECOVERY,fault);
}

static void checkpoint_test(gui_lifecycle_spec s)
{
    size_t index=0,last=3;
    int q=s.cohort==GUI_LIFECYCLE_QUALIFICATION;
    compare_checkpoint(&s,&index,3,0,GUI_FIXTURE_IDLE,0,GUI_LIFECYCLE_BASELINE,GUI_LIFECYCLE_FAULT_NONE);
    compare_checkpoint(&s,&index,3,0,GUI_FIXTURE_IDLE,2,GUI_LIFECYCLE_LIVE,GUI_LIFECYCLE_FAULT_NONE);
    compare_checkpoint(&s,&index,3,0,GUI_FIXTURE_IDLE,7,GUI_LIFECYCLE_FRAME,GUI_LIFECYCLE_FAULT_NONE);
    if (s.scene==GUI_FIXTURE_CONTROLS) {
        last=reference_epoch(&s,&index,GUI_FIXTURE_CONTROLS_HOVER,1);
        last=reference_epoch(&s,&index,GUI_FIXTURE_CONTROLS_EDIT,2);
        if (q) {
            reference_fault(&s,&index,GUI_LIFECYCLE_GLYPH,last,last);
            size_t first=fault_first(&s,GUI_LIFECYCLE_DROPPED_EDIT);
            reference_fault(&s,&index,GUI_LIFECYCLE_DROPPED_EDIT,first+18,first+23);
            static const gui_lifecycle_fault pairs[]={GUI_LIFECYCLE_SKIPPED_REDRAW,
                GUI_LIFECYCLE_EARLY_FENCE,GUI_LIFECYCLE_WRONG_GENERATION,GUI_LIFECYCLE_MISSING_INPUT};
            for (size_t i=0;i<4;++i) {
                first=fault_first(&s,pairs[i]);
                reference_fault(&s,&index,pairs[i],first,first+1);
            }
        }
    } else if (s.scene==GUI_FIXTURE_DOCUMENT) {
        last=reference_epoch(&s,&index,GUI_FIXTURE_DOCUMENT_SCROLL,1);
        if (q) reference_fault(&s,&index,GUI_LIFECYCLE_HALF_DENSITY,last,last);
    } else {
        last=reference_epoch(&s,&index,GUI_FIXTURE_DENSE_HOVER,1);
        last=reference_epoch(&s,&index,GUI_FIXTURE_DENSE_DRAG,2);
        last=reference_epoch(&s,&index,GUI_FIXTURE_DENSE_RESIZE,3);
        if (q) {
            reference_fault(&s,&index,GUI_LIFECYCLE_ALPHA,last,last);
            reference_fault(&s,&index,GUI_LIFECYCLE_SHADOW,last,last);
            size_t first=fault_first(&s,GUI_LIFECYCLE_DAMAGE);
            reference_fault(&s,&index,GUI_LIFECYCLE_DAMAGE,first+2,first+5);
        }
        last=reference_epoch(&s,&index,GUI_FIXTURE_DENSE_ANIMATION,4);
        if (q) reference_fault(&s,&index,GUI_LIFECYCLE_MARKER_AA,last,last);
    }
    gui_lifecycle_census c;
    expect(gui_lifecycle_counts(&s,&c)==GUI_FIXTURE_OK,"native checkpoint census");
    if (q && s.scene==GUI_FIXTURE_DOCUMENT) compare_checkpoint(&s,&index,c.events-1,-1,
        GUI_FIXTURE_IDLE,5,GUI_LIFECYCLE_FAULT_SNAPSHOT,GUI_LIFECYCLE_STALE_SIZE);
    compare_checkpoint(&s,&index,c.events-1,-1,GUI_FIXTURE_IDLE,3,GUI_LIFECYCLE_NATIVE_FRAME,
        q && s.scene==GUI_FIXTURE_DOCUMENT?GUI_LIFECYCLE_STALE_SIZE:GUI_LIFECYCLE_FAULT_NONE);
    compare_checkpoint(&s,&index,c.events,-1,GUI_FIXTURE_IDLE,4,
        GUI_LIFECYCLE_NATIVE_FRAME,GUI_LIFECYCLE_FAULT_NONE);
    compare_checkpoint(&s,&index,c.events,-1,GUI_FIXTURE_IDLE,6,
        GUI_LIFECYCLE_CLEANUP,GUI_LIFECYCLE_FAULT_NONE);
    expect(index==c.checkpoints,"no unnamed/lost/merged full observations");
}

typedef struct { char text[64]; size_t length,caret,anchor; } editor;

static void edit_key(editor *e, gui_fixture_key k, int shifted)
{
    size_t lo=e->caret<e->anchor?e->caret:e->anchor;
    size_t hi=e->caret>e->anchor?e->caret:e->anchor;
    if (k==GUI_FIXTURE_KEY_HOME || k==GUI_FIXTURE_KEY_END || k==GUI_FIXTURE_KEY_LEFT) {
        if (k==GUI_FIXTURE_KEY_HOME) e->caret=0;
        else if (k==GUI_FIXTURE_KEY_END) e->caret=e->length;
        else if (!shifted && hi>lo) e->caret=lo;
        else if (e->caret) --e->caret;
        if (!shifted) e->anchor=e->caret;
        return;
    }
    char ch=0;
    switch (k) {
    case GUI_FIXTURE_KEY_N: ch='n'; break;
    case GUI_FIXTURE_KEY_O: ch='o'; break;
    case GUI_FIXTURE_KEY_T: ch='t'; break;
    case GUI_FIXTURE_KEY_E: ch='e'; break;
    case GUI_FIXTURE_KEY_SPACE: ch=' '; break;
    case GUI_FIXTURE_KEY_0: ch='0'; break;
    case GUI_FIXTURE_KEY_1: ch='1'; break;
    case GUI_FIXTURE_KEY_2: ch='2'; break;
    case GUI_FIXTURE_KEY_3: ch='3'; break;
    case GUI_FIXTURE_KEY_9: ch='9'; break;
    default: break;
    }
    if (k==GUI_FIXTURE_KEY_BACKSPACE && hi==lo && lo) --lo;
    if (!ch && k!=GUI_FIXTURE_KEY_BACKSPACE) return;
    memmove(e->text+lo,e->text+hi,e->length-hi+1);
    e->length-=hi-lo; e->caret=lo; e->anchor=lo;
    if (ch) {
        expect(e->length+1<sizeof e->text,"bounded independent editor");
        memmove(e->text+lo+1,e->text+lo,e->length-lo+1);
        e->text[lo]=ch; ++e->length; ++e->caret; e->anchor=e->caret;
    }
}

static void edit_action(editor *e, const gui_fixture_action *a, int *modifiers,
    int skip_application)
{
    if (a->kind==GUI_FIXTURE_ACTION_MODIFIERS) {
        expect(a->input.depressed_shift==0 || a->input.depressed_shift==1,
            "actual modifier request has a fixed supported state");
        *modifiers=a->input.depressed_shift;
    } else if (a->kind==GUI_FIXTURE_ACTION_KEY && a->input.key.down &&
        a->input.key.key!=GUI_FIXTURE_KEY_SHIFT && !skip_application) {
        edit_key(e,a->input.key.key,*modifiers);
    }
}

static void consume_edit(const gui_lifecycle_spec *s, size_t event_index,
    size_t suppressed_action, editor *e)
{
    size_t count=0;
    int modifiers=0;
    expect(gui_lifecycle_action_count(s,event_index,&count)==GUI_FIXTURE_OK,
        "native-intent consumer reads actual transaction size");
    for (size_t j=0;j<count;++j) {
        gui_fixture_action a;
        expect(gui_lifecycle_action_at(s,event_index,j,&a)==GUI_FIXTURE_OK,
            "native-intent consumer reads expanded action");
        if (j!=suppressed_action) edit_action(e,&a,&modifiers,0);
    }
    expect(!modifiers,"actual expanded transaction cleans depressed modifiers");
}

static void restoration_test(gui_lifecycle_dpr dpr)
{
    gui_lifecycle_spec s={GUI_LIFECYCLE_QUALIFICATION,GUI_FIXTURE_CONTROLS,dpr};
    editor e={"note 0123",9,9,9};
    size_t start=fault_first(&s,GUI_LIFECYCLE_DROPPED_EDIT);
    size_t seat=0,mods=0,requests=0;
    unsigned expected_chars=0;
    gui_lifecycle_fault_case dropped;
    expect(gui_lifecycle_fault_at(&s,1,&dropped)==GUI_FIXTURE_OK &&
        dropped.mutation_event_id==start+18,"declared fault targets actual replay key9");
    for (size_t i=0;i<24;++i) {
        gui_lifecycle_event event;
        expect(gui_lifecycle_event_at(&s,start+i-1,&event)==GUI_FIXTURE_OK &&
            event.fault==GUI_LIFECYCLE_DROPPED_EDIT,"24 genuine dropped-edit input identities");
        size_t count=0;
        expect(gui_lifecycle_action_count(&s,start+i-1,&count)==GUI_FIXTURE_OK,"restoration source actions");
        int modifiers=0;
        for (size_t j=0;j<count;++j) {
            gui_fixture_action a;
            expect(gui_lifecycle_action_at(&s,start+i-1,j,&a)==GUI_FIXTURE_OK,"restoration action exists");
            if (a.kind==GUI_FIXTURE_ACTION_MODIFIERS) { ++mods; ++requests; }
            else { ++seat; requests+=a.kind==GUI_FIXTURE_ACTION_MOVE ||
                a.kind==GUI_FIXTURE_ACTION_BUTTON?2:1; }
            int skip=event.event_id==dropped.mutation_event_id && j==0;
            if (skip) expect(a.kind==GUI_FIXTURE_ACTION_KEY && a.input.key.down &&
                a.input.key.key==GUI_FIXTURE_KEY_9,"drop only declared actual key9 application");
            edit_action(&e,&a,&modifiers,skip);
            if (i>=5 && i<=13 && a.kind==GUI_FIXTURE_ACTION_KEY &&
                a.input.key.down && a.input.key.key!=GUI_FIXTURE_KEY_SHIFT) ++expected_chars;
        }
        expect(!modifiers,"restoration consumes explicit modifier cleanup");
        if (i==4) expect(e.caret==9 && e.anchor==0,"genuine Home/ShiftEnd selects original text");
        if (i==16) expect(e.caret==6 && e.anchor==9 && !strcmp(e.text,"note 0123"),
            "three ShiftLeft inputs select exact replay suffix");
        if (i==18) expect(!strcmp(e.text,"note 0") && e.caret==6 && e.anchor==6,
            "fault observation is real intermediate, not final-state echo");
        if (i==19) expect(!strcmp(e.text,"note 09") && e.caret==7 && e.anchor==7,
            "disabled fault accepts genuine repair key9");
    }
    expect(expected_chars==9 && seat==55 && mods==10 && requests==68,
        "complete replay, not shortened restoration shortcut");
    expect(!strcmp(e.text,"note 0123") && e.caret==9 && e.anchor==9,
        "24 inputs genuinely restore text/caret/anchor");
    start=fault_first(&s,GUI_LIFECYCLE_SKIPPED_REDRAW);
    for (size_t i=0;i<2;++i) {
        gui_lifecycle_event event;
        expect(gui_lifecycle_event_at(&s,start+i-1,&event)==GUI_FIXTURE_OK,"redraw probe input exists");
        consume_edit(&s,event.event_id-1,SIZE_MAX,&e);
        if (!i) expect(e.caret==8 && e.anchor==9,"retained-target fault changes live selection");
    }
    expect(!strcmp(e.text,"note 0123") && e.caret==9 && e.anchor==9,
        "End genuinely restores redraw probe without reset");
    for (size_t f=3;f<6;++f) {
        gui_lifecycle_fault_case fault;
        expect(gui_lifecycle_fault_at(&s,f,&fault)==GUI_FIXTURE_OK,"timing case exists");
        for (size_t i=0;i<2;++i) {
            gui_lifecycle_event event;
            expect(gui_lifecycle_event_at(&s,fault.first_event_id+i-1,&event)==GUI_FIXTURE_OK &&
                event.active.kind==GUI_FIXTURE_KEYTAP && !event.active.input.keytap.shift &&
                event.active.input.keytap.key==(i?GUI_FIXTURE_KEY_END:GUI_FIXTURE_KEY_HOME),
                "three independent actual Home/End fault pairs");
            if (f==5 && i==0) {
                gui_fixture_action a;
                expect(fault.suppress_action_index==0 && fault.suppress_request_index==0 &&
                    gui_lifecycle_action_at(&s,event.event_id-1,fault.suppress_action_index,&a)==
                    GUI_FIXTURE_OK && a.kind==GUI_FIXTURE_ACTION_KEY && a.input.key.down &&
                    a.input.key.key==GUI_FIXTURE_KEY_HOME,"suppression targets actual controller key-down, not A row");
            }
            consume_edit(&s,event.event_id-1,f==5 && i==0?
                fault.suppress_action_index:SIZE_MAX,&e);
            if (!i) expect(e.caret==(f==5?9u:0u),"omitted Home stays omitted");
        }
        expect(e.caret==9 && e.anchor==9 && !strcmp(e.text,"note 0123"),
            "subsequent End recovers, including native no-op after suppression");
        expect(fault.recovery_requires_frame==(f==5?0:1),"no invented recovery repaint for suppressed Home");
    }
}

static void damage_test(gui_lifecycle_dpr dpr)
{
    gui_lifecycle_spec s={GUI_LIFECYCLE_QUALIFICATION,GUI_FIXTURE_DENSE,dpr};
    size_t first=fault_first(&s,GUI_LIFECYCLE_DAMAGE);
    int x=0,y=0,press_x=0,press_y=0,held=0,frame_x=24,frame_y=32;
    for (size_t i=0;i<6;++i) {
        gui_lifecycle_event event;
        gui_fixture_action a;
        size_t count=0;
        expect(gui_lifecycle_event_at(&s,first+i-1,&event)==GUI_FIXTURE_OK &&
            event.origin==GUI_LIFECYCLE_FAULT_INPUT && event.fault==GUI_LIFECYCLE_DAMAGE,
            "six genuine damage inputs before animation");
        expect(gui_lifecycle_action_count(&s,first+i-1,&count)==GUI_FIXTURE_OK && count==1 &&
            gui_lifecycle_action_at(&s,first+i-1,0,&a)==GUI_FIXTURE_OK,
            "damage is six native pointer actions");
        if (a.kind==GUI_FIXTURE_ACTION_MOVE) {
            x=a.input.move.x; y=a.input.move.y;
            if (held) { frame_x=24+x-press_x; frame_y=32+y-press_y; }
        } else if (a.kind==GUI_FIXTURE_ACTION_BUTTON) {
            if (a.input.button_down) { press_x=x; press_y=y; }
            held=a.input.button_down;
        } else expect(0,"no damage geometry setter");
        expect(event.active.input.pointer.held_left==(i>=2 && i<=4),"held inverse motion intent");
        if (i==2) expect(frame_x==104 && frame_y==72 && held,"actual drag apex exposes old bounds");
        if (i==3) expect(frame_x==24 && frame_y==32 && held,"held inverse restores geometry before release");
    }
    expect(frame_x==24 && frame_y==32 && !held && x==1170 && y==12,
        "damage restoration has no fake bounds reset or missing blank move");
    size_t animation=epoch_first(&s,GUI_FIXTURE_DENSE_ANIMATION);
    expect(animation==first+10,"damage then four genuine Animate preparation inputs");
    for (size_t i=0;i<4;++i) {
        gui_lifecycle_event event;
        expect(gui_lifecycle_event_at(&s,animation-5+i,&event)==GUI_FIXTURE_OK &&
            event.origin==GUI_LIFECYCLE_ANIMATION_PREPARATION &&
            event.active.kind==(i==1?GUI_FIXTURE_PRESS:(i==2?GUI_FIXTURE_RELEASE:GUI_FIXTURE_MOVE)) &&
            event.active.input.pointer.x==(i==3?1170:1060) &&
            event.active.input.pointer.y==(i==3?12:16),"real Animate click, release, then blank");
    }
}

static void association_test(gui_lifecycle_spec s)
{
    static const size_t capture_ids[3][10]={{1,59,60,110,112,114,122},
        {1,6,11,13,14},{1,7,39,72,103,105,107,119,122,124}};
    gui_lifecycle_census c;
    expect(gui_lifecycle_counts(&s,&c)==GUI_FIXTURE_OK,"association census");
    size_t previous=0,normal=0,visual=0;
    for (size_t i=0;i<c.captures;++i) {
        gui_lifecycle_capture capture;
        gui_lifecycle_checkpoint cp;
        expect(gui_lifecycle_capture_at(&s,i,&capture)==GUI_FIXTURE_OK &&
            capture.capture_id==i+1 && capture.checkpoint_id==capture_ids[s.scene][i] &&
            capture.checkpoint_id>previous,"exact ordered capture/checkpoint association");
        previous=capture.checkpoint_id;
        expect(gui_lifecycle_checkpoint_at(&s,capture.checkpoint_id-1,&cp)==GUI_FIXTURE_OK,
            "capture refers to full actual snapshot identity");
        if (capture.label==GUI_LIFECYCLE_CAPTURE_FAULT) {
            ++visual;
            expect(cp.reason==5 && capture.fault==cp.fault,"fault capture is not recovery frame");
        } else { ++normal; expect(capture.fault==GUI_LIFECYCLE_FAULT_NONE,"normal capture is unmutated"); }
        expect(!!capture.arm_before_event_id+!!capture.arm_after_checkpoint+
            !!capture.arm_before_construction==1,
            "unambiguous prearm boundary before immutable frame latch");
        if (capture.arm_after_checkpoint) expect(capture.arm_after_checkpoint<capture.checkpoint_id,
            "paint/repaired-size capture arms after prior observation, never relabels it");
        else if (capture.arm_before_construction) expect(capture.label==GUI_LIFECYCLE_CAPTURE_INITIAL &&
            cp.checkpoint_id==1,"initial capture arms before first render without forced redraw");
        else expect(capture.arm_before_event_id==cp.event_id,"capture prearms actual named stimulus");
    }
    expect(normal==c.normal_captures && visual==c.captures-c.normal_captures,
        "closed normal/visual capture census");
    size_t last_recovery=0;
    for (size_t i=0;i<c.faults;++i) {
        gui_lifecycle_fault_case f;
        expect(gui_lifecycle_fault_at(&s,i,&f)==GUI_FIXTURE_OK,"every fixed fault case");
        expect(f.after_checkpoint>=last_recovery && f.fault_checkpoint==f.after_checkpoint+1 &&
            f.recovery_checkpoint==f.fault_checkpoint+1,"ordered separate fault/recovery observations");
        last_recovery=f.recovery_checkpoint;
        expect(f.timeout_ns==UINT64_C(2000000000),"original case cap includes fault and recovery");
        if (f.fault==GUI_LIFECYCLE_STALE_SIZE) {
            gui_lifecycle_checkpoint cp;
            expect(f.shares_outward_deadline && f.first_event_id==c.events-1 &&
                f.last_event_id==f.first_event_id && gui_lifecycle_checkpoint_at(&s,
                    f.recovery_checkpoint-1,&cp)==GUI_FIXTURE_OK && cp.reason==3,
                "stale-size repaired outward shares original native direction and clock");
        } else expect(!f.shares_outward_deadline,"no extra resize clock claimed");
        for (unsigned stage=0;stage<4;++stage) {
            gui_lifecycle_fault_boundary b;
            expect(gui_lifecycle_fault_stage_at(&s,f.fault,(gui_lifecycle_fault_stage)stage,&b)==
                GUI_FIXTURE_OK && b.fault==f.fault && (unsigned)b.stage==stage,
                "four finite diagnostic lifecycle obligations");
            if (stage==GUI_LIFECYCLE_FAULT_ENABLE) expect(b.after_checkpoint==f.after_checkpoint &&
                b.event_id==f.mutation_event_id,"source enable before actual target stimulus/paint");
            if (stage==GUI_LIFECYCLE_FAULT_OBSERVE) expect(b.checkpoint_id==f.fault_checkpoint,
                "observe fault before disabling mutation");
            if (stage==GUI_LIFECYCLE_FAULT_DISABLE) expect(b.after_checkpoint==f.fault_checkpoint &&
                b.event_id==(f.fault==GUI_LIFECYCLE_STALE_SIZE?0:
                    (f.mutation_event_id?f.mutation_event_id+1:0)),"disable before repair input/paint");
            if (stage==GUI_LIFECYCLE_FAULT_RECOVER) expect(b.checkpoint_id==f.recovery_checkpoint &&
                b.event_id==f.last_event_id,"recovery follows actual subsequent operation");
        }
    }
}

static void cancellation_test(gui_lifecycle_spec s)
{
    gui_lifecycle_census census;
    expect(gui_lifecycle_counts(&s,&census)==GUI_FIXTURE_OK,"conditional accounting census");
    gui_lifecycle_event planned[1175];
    if (census.events>sizeof planned/sizeof planned[0]) {
        expect(0,"bounded immutable source snapshot"); return;
    }
    for (size_t i=0;i<census.events;++i)
        expect(gui_lifecycle_event_at(&s,i,&planned[i])==GUI_FIXTURE_OK,
            "retain every planned descriptor before failure");
    gui_lifecycle_ledger states[]={
        {0,0,0},{0,1,0},{1u<<GUI_FIXTURE_KEY_HOME,0,0},
        {1u<<GUI_FIXTURE_KEY_SHIFT,0,0},{1u<<GUI_FIXTURE_KEY_SHIFT,0,1},
        {(1u<<GUI_FIXTURE_KEY_SHIFT)|(1u<<GUI_FIXTURE_KEY_LEFT),0,1},{0,0,1}
    };
    size_t stops[]={0,census.events/2,census.events};
    for (size_t context=0;context<3;++context) {
        for (size_t i=0;i<sizeof states/sizeof states[0];++i) {
            gui_lifecycle_cancellation c;
            gui_lifecycle_ledger ledger=states[i];
            expect(gui_lifecycle_cancel(&s,stops[context],&ledger,&c)==GUI_FIXTURE_OK &&
                c.event_id==(i?census.events+1:0) && c.kind_code==14,
                "nonempty cancellation has unique N+1 identity, empty has no E");
            size_t physical=0,requests=0;
            for (size_t a=0;a<c.action_count;++a) {
                gui_fixture_action action=c.actions[a];
                if (action.kind==GUI_FIXTURE_ACTION_KEY) {
                    unsigned bit=1u<<action.input.key.key;
                    expect(!action.input.key.down && (ledger.key_bits&bit),
                        "only actually held key released");
                    ledger.key_bits&=~bit; ++physical; ++requests;
                } else if (action.kind==GUI_FIXTURE_ACTION_BUTTON) {
                    expect(ledger.left_button && !action.input.button_down,
                        "only held button released");
                    ledger.left_button=0; ++physical; requests+=2;
                } else {
                    expect(action.kind==GUI_FIXTURE_ACTION_MODIFIERS && ledger.depressed_shift &&
                        !action.input.depressed_shift,"only depressed modifier state cleared");
                    ledger.depressed_shift=0; ++requests;
                }
            }
            expect(!ledger.key_bits && !ledger.left_button && !ledger.depressed_shift,
                "bounded cancellation drains real ledger");
            expect(c.action_count<=3 && physical==c.seat_actions && requests==c.protocol_requests &&
                physical<=2 && requests<=3,"conditional cancellation action/request ceilings");
            if (!i) expect(!c.event_id && !c.action_count && !physical && !requests,
                "empty ledger sends nothing and emits no cancellation row");
            else expect(c.event_id>census.events,"cleanup never aliases a planned ID");
            for (size_t reserve=0;reserve<2;++reserve) {
                gui_lifecycle_checkpoint cp;
                expect(gui_lifecycle_reserve_at(&s,reserve,stops[context],c.event_id,&cp)==
                    GUI_FIXTURE_OK && cp.checkpoint_id==census.checkpoints+reserve+1 &&
                    cp.event_id==(c.event_id?c.event_id:stops[context]) &&
                    cp.reason==(reserve?6u:5u) && !cp.before_event_id,
                    "conditional rows anchor real cleanup or stopped predecessor, including zero");
            }
        }
        for (size_t i=0;i<census.events;++i) {
            gui_lifecycle_event e;
            const gui_lifecycle_event *p=&planned[i];
            expect(gui_lifecycle_event_at(&s,i,&e)==GUI_FIXTURE_OK &&
                e.event_id==p->event_id && e.origin==p->origin && e.epoch_index==p->epoch_index &&
                e.kind_code==p->kind_code && e.fault==p->fault &&
                e.native_width==p->native_width && e.native_height==p->native_height &&
                e.active.scene==p->active.scene && e.active.epoch==p->active.epoch &&
                e.active.index==p->active.index && e.active.offset_ns==p->active.offset_ns &&
                e.active.role==p->active.role &&
                e.active.primary_ordinal==p->active.primary_ordinal &&
                (e.kind_code==8 || same_input(&e.active,&p->active)),
                "failure at zero/mid/N preserves all original scheduled descriptors");
        }
    }
}

#define UNCHANGED(call,code,value) do { \
    unsigned char saved[sizeof(value)]; memcpy(saved,&(value),sizeof(value)); \
    expect((call)==(code),"invalid boundary reports real failure"); \
    expect(!memcmp(saved,&(value),sizeof(value)),"failure leaves output unchanged"); \
} while (0)

static void rejection_test(void)
{
    gui_lifecycle_spec s={GUI_LIFECYCLE_QUALIFICATION,GUI_FIXTURE_CONTROLS,GUI_LIFECYCLE_DPR1};
    gui_lifecycle_census c; gui_lifecycle_event e; gui_fixture_action a;
    gui_lifecycle_checkpoint cp; gui_lifecycle_capture capture;
    gui_lifecycle_fault_case fault; gui_lifecycle_fault_boundary boundary;
    gui_lifecycle_cancellation cancel; size_t count=999;
    gui_lifecycle_ledger ledger={0,0,0};
    memset(&c,0xa5,sizeof c); memset(&e,0xa5,sizeof e); memset(&a,0xa5,sizeof a);
    memset(&cp,0xa5,sizeof cp); memset(&capture,0xa5,sizeof capture);
    memset(&fault,0xa5,sizeof fault); memset(&boundary,0xa5,sizeof boundary);
    memset(&cancel,0xa5,sizeof cancel);
    UNCHANGED(gui_lifecycle_counts(NULL,&c),GUI_FIXTURE_ARGUMENT,c);
    for (size_t field=0;field<3;++field) {
        gui_lifecycle_spec bad=s;
        if (!field) bad.cohort=(gui_lifecycle_cohort)-1;
        if (field==1) bad.scene=(gui_fixture_scene)99;
        if (field==2) bad.dpr=(gui_lifecycle_dpr)3;
        UNCHANGED(gui_lifecycle_counts(&bad,&c),GUI_FIXTURE_RANGE,c);
        UNCHANGED(gui_lifecycle_event_at(&bad,0,&e),GUI_FIXTURE_RANGE,e);
        UNCHANGED(gui_lifecycle_action_count(&bad,0,&count),GUI_FIXTURE_RANGE,count);
        UNCHANGED(gui_lifecycle_action_at(&bad,0,0,&a),GUI_FIXTURE_RANGE,a);
        UNCHANGED(gui_lifecycle_checkpoint_at(&bad,0,&cp),GUI_FIXTURE_RANGE,cp);
        UNCHANGED(gui_lifecycle_capture_at(&bad,0,&capture),GUI_FIXTURE_RANGE,capture);
        UNCHANGED(gui_lifecycle_fault_at(&bad,0,&fault),GUI_FIXTURE_RANGE,fault);
        UNCHANGED(gui_lifecycle_fault_stage_at(&bad,GUI_LIFECYCLE_GLYPH,
            GUI_LIFECYCLE_FAULT_ENABLE,&boundary),GUI_FIXTURE_RANGE,boundary);
        UNCHANGED(gui_lifecycle_cancel(&bad,0,&ledger,&cancel),GUI_FIXTURE_RANGE,cancel);
        UNCHANGED(gui_lifecycle_reserve_at(&bad,0,0,0,&cp),GUI_FIXTURE_RANGE,cp);
    }
    for (unsigned cohort=0;cohort<2;++cohort) for (unsigned scene=0;scene<3;++scene) {
        s.cohort=(gui_lifecycle_cohort)cohort; s.scene=(gui_fixture_scene)scene;
        expect(gui_lifecycle_counts(&s,&c)==GUI_FIXTURE_OK,"rejection boundary census");
        UNCHANGED(gui_lifecycle_event_at(&s,c.events,&e),GUI_FIXTURE_RANGE,e);
        UNCHANGED(gui_lifecycle_event_at(&s,SIZE_MAX,&e),GUI_FIXTURE_RANGE,e);
        UNCHANGED(gui_lifecycle_action_count(&s,c.events,&count),GUI_FIXTURE_RANGE,count);
        UNCHANGED(gui_lifecycle_checkpoint_at(&s,c.checkpoints,&cp),GUI_FIXTURE_RANGE,cp);
        UNCHANGED(gui_lifecycle_checkpoint_at(&s,SIZE_MAX,&cp),GUI_FIXTURE_RANGE,cp);
        UNCHANGED(gui_lifecycle_capture_at(&s,c.captures,&capture),GUI_FIXTURE_RANGE,capture);
        UNCHANGED(gui_lifecycle_fault_at(&s,c.faults,&fault),GUI_FIXTURE_RANGE,fault);
        UNCHANGED(gui_lifecycle_fault_stage_at(&s,(gui_lifecycle_fault)99,
            GUI_LIFECYCLE_FAULT_ENABLE,&boundary),GUI_FIXTURE_RANGE,boundary);
        UNCHANGED(gui_lifecycle_fault_stage_at(&s,GUI_LIFECYCLE_FAULT_NONE,
            GUI_LIFECYCLE_FAULT_ENABLE,&boundary),GUI_FIXTURE_RANGE,boundary);
        UNCHANGED(gui_lifecycle_cancel(&s,c.events+1,&ledger,&cancel),GUI_FIXTURE_RANGE,cancel);
        UNCHANGED(gui_lifecycle_reserve_at(&s,2,0,0,&cp),GUI_FIXTURE_RANGE,cp);
        UNCHANGED(gui_lifecycle_reserve_at(&s,0,c.events+1,0,&cp),GUI_FIXTURE_RANGE,cp);
        UNCHANGED(gui_lifecycle_reserve_at(&s,0,0,c.events+2,&cp),GUI_FIXTURE_RANGE,cp);
        for (size_t anchor=1;anchor<=c.events;++anchor)
            UNCHANGED(gui_lifecycle_reserve_at(&s,0,0,anchor,&cp),GUI_FIXTURE_RANGE,cp);
        for (size_t i=0;i<c.events;++i) {
            expect(gui_lifecycle_action_count(&s,i,&count)==GUI_FIXTURE_OK,"last action boundary census");
            UNCHANGED(gui_lifecycle_action_at(&s,i,count,&a),GUI_FIXTURE_RANGE,a);
        }
    }
    s.cohort=GUI_LIFECYCLE_QUALIFICATION; s.scene=GUI_FIXTURE_CONTROLS;
    UNCHANGED(gui_lifecycle_fault_stage_at(&s,GUI_LIFECYCLE_GLYPH,
        (gui_lifecycle_fault_stage)99,&boundary),GUI_FIXTURE_RANGE,boundary);
    gui_lifecycle_ledger invalid[]={
        {1u<<20,0,0},{3,0,0},{1u<<GUI_FIXTURE_KEY_HOME,1,0},
        {0,2,0},{0,0,2},{1u<<GUI_FIXTURE_KEY_HOME,0,1},
        {(1u<<GUI_FIXTURE_KEY_HOME)|(1u<<GUI_FIXTURE_KEY_SHIFT),0,0}
    };
    for (size_t i=0;i<sizeof invalid/sizeof invalid[0];++i)
        UNCHANGED(gui_lifecycle_cancel(&s,0,&invalid[i],&cancel),GUI_FIXTURE_RANGE,cancel);
    expect(gui_lifecycle_counts(&s,NULL)==GUI_FIXTURE_ARGUMENT,"null counts");
    expect(gui_lifecycle_event_at(&s,0,NULL)==GUI_FIXTURE_ARGUMENT,"null event");
    expect(gui_lifecycle_action_count(&s,0,NULL)==GUI_FIXTURE_ARGUMENT,"null action count");
    expect(gui_lifecycle_action_at(&s,0,0,NULL)==GUI_FIXTURE_ARGUMENT,"null action");
    expect(gui_lifecycle_checkpoint_at(&s,0,NULL)==GUI_FIXTURE_ARGUMENT,"null checkpoint");
    expect(gui_lifecycle_capture_at(&s,0,NULL)==GUI_FIXTURE_ARGUMENT,"null capture");
    expect(gui_lifecycle_fault_at(&s,0,NULL)==GUI_FIXTURE_ARGUMENT,"null fault");
    expect(gui_lifecycle_fault_stage_at(&s,GUI_LIFECYCLE_GLYPH,
        GUI_LIFECYCLE_FAULT_ENABLE,NULL)==GUI_FIXTURE_ARGUMENT,"null fault stage");
    expect(gui_lifecycle_reserve_at(&s,0,0,0,NULL)==GUI_FIXTURE_ARGUMENT,"null conditional row");
    UNCHANGED(gui_lifecycle_cancel(&s,0,NULL,&cancel),GUI_FIXTURE_ARGUMENT,cancel);
    expect(gui_lifecycle_cancel(&s,0,&ledger,NULL)==GUI_FIXTURE_ARGUMENT,"null cancellation");
}

int main(void)
{
    size_t ordinary_events=0,ordinary_primary=0,ordinary_routing=0;
    size_t diagnostic_events=0,diagnostic_faults=0,diagnostic_captures=0;
    size_t ordinary_epochs=0,diagnostic_epochs=0,ordinary_sizes=0,diagnostic_sizes=0;
    for (unsigned cohort=0;cohort<2;++cohort) for (unsigned scene=0;scene<3;++scene)
        for (unsigned dpr=1;dpr<=2;++dpr) {
            gui_lifecycle_spec s={(gui_lifecycle_cohort)cohort,(gui_fixture_scene)scene,
                (gui_lifecycle_dpr)dpr};
            census_test(s); checkpoint_test(s); association_test(s); cancellation_test(s);
            gui_lifecycle_census c;
            expect(gui_lifecycle_counts(&s,&c)==GUI_FIXTURE_OK,"matrix census");
            if (!cohort) {
                ordinary_events+=36*c.events; ordinary_primary+=36*c.active_primary;
                ordinary_routing+=36*c.active_routing;
                ordinary_epochs+=36*c.epochs; ordinary_sizes+=36*c.native_sizes;
            } else {
                diagnostic_events+=3*c.events; diagnostic_faults+=3*c.faults;
                diagnostic_captures+=3*c.captures;
                diagnostic_epochs+=3*c.epochs; diagnostic_sizes+=3*c.native_sizes;
            }
        }
    expect(ordinary_events==123120 && ordinary_primary==102960 && ordinary_routing==18720 &&
        ordinary_events-ordinary_primary-ordinary_routing==1440,"216-process source populations preserved");
    expect(diagnostic_events==10488 && diagnostic_faults==72 && diagnostic_captures==132,
        "18-process qualification census without new launches");
    expect(ordinary_epochs==720 && diagnostic_epochs==60 && ordinary_sizes==432 && diagnostic_sizes==36,
        "no extra ten-second epochs or native directions");
    restoration_test(GUI_LIFECYCLE_DPR1); restoration_test(GUI_LIFECYCLE_DPR2);
    damage_test(GUI_LIFECYCLE_DPR1); damage_test(GUI_LIFECYCLE_DPR2);
    rejection_test();
    printf("gui compare lifecycle: %zu checks, %zu failures\n",checks,failures);
    return failures?1:0;
}
