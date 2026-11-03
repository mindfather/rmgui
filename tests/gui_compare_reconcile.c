#include "gui_compare_reconcile.h"
#include "gui_compare_lifecycle.h"

#include <limits.h>
#include <string.h>

_Static_assert(sizeof(gui_reconcile_storage) <= 2u * 1024u * 1024u,
    "reconciliation storage exceeds 2MiB");

static const gui_record_family order[] = {
    GUI_RECORD_M, GUI_RECORD_E, GUI_RECORD_A, GUI_RECORD_F,
    GUI_RECORD_C, GUI_RECORD_P, GUI_RECORD_L, GUI_RECORD_V
};
static const uint16_t limits[] = {2048,8192,8192,128,5,84,64,128};
static const size_t file_limits[] = {
    409600,786432,2228224,262144,20480,16384,16384,32768
};

static gui_reconcile_result argument(void)
{
    gui_reconcile_result r = {GUI_RECONCILE_ARGUMENT, GUI_RECONCILE_UNFINISHED,
        GUI_RECORD_M, 0, 0, {GUI_RECORD_OK,0,0,UINT_MAX}};
    return r;
}

static int rejected(const gui_reconcile_storage *s)
{
    return s->control.result.code != GUI_RECONCILE_OK &&
        s->control.result.code != GUI_RECONCILE_CONSISTENT;
}

static gui_reconcile_result reject(gui_reconcile_storage *s,
    gui_reconcile_code code, unsigned related)
{
    if (!rejected(s)) {
        s->control.result.code = code;
        s->control.result.closure = GUI_RECONCILE_UNFINISHED;
        s->control.result.related_id = (uint16_t)related;
    }
    return s->control.result;
}

static uint64_t number(const gui_reconcile_storage *s, gui_record_m_key key)
{
    return s->metadata[key].value.number;
}

static gui_lifecycle_spec spec(const gui_reconcile_storage *s)
{
    gui_lifecycle_spec v = {(gui_lifecycle_cohort)s->control.cohort,
        (gui_fixture_scene)s->control.scene, (gui_lifecycle_dpr)s->control.dpr};
    return v;
}

static int lifetime(const gui_reconcile_storage *s, uint64_t n)
{
    return n >= number(s,GUI_RECORD_M_START_NS) && n <= number(s,GUI_RECORD_M_END_NS);
}

static int actual(const gui_reconcile_storage *s, gui_record_o64 n)
{
    return !n.present || lifetime(s,n.value);
}

static int ordered(gui_record_o64 a, gui_record_o64 b)
{
    return !a.present || !b.present || a.value <= b.value;
}

static int within(uint64_t post, uint64_t end, uint64_t duration)
{
    return end >= post && end - post <= duration;
}

static int same_optional(gui_record_o8 value, int expected)
{
    return expected < 0 ? !value.present :
        value.present && value.value == (unsigned)expected;
}

static int utf8(const unsigned char *p, size_t length)
{
    size_t i = 0;
    while (i < length) {
        unsigned a = p[i], count;
        if (a < 0x80) { ++i; continue; }
        if (a >= 0xc2 && a <= 0xdf) count = 2;
        else if (a >= 0xe0 && a <= 0xef) count = 3;
        else if (a >= 0xf0 && a <= 0xf4) count = 4;
        else return 0;
        if (length - i < count) return 0;
        for (unsigned j = 1; j < count; ++j)
            if ((p[i+j] & 0xc0) != 0x80) return 0;
        if ((a == 0xe0 && p[i+1] < 0xa0) || (a == 0xed && p[i+1] >= 0xa0) ||
            (a == 0xf0 && p[i+1] < 0x90) || (a == 0xf4 && p[i+1] >= 0x90)) return 0;
        i += count;
    }
    return 1;
}

static gui_reconcile_code metadata_strings(gui_reconcile_storage *s)
{
    for (unsigned base = 49; base < 84; base += 5) {
        size_t used = 0;
        int optional = base == GUI_RECORD_M_TIMER_EXTENSION_BYTES;
        int present = !optional || s->metadata[base].value.optional_number.present;
        uint64_t length = optional ? (present ?
            s->metadata[base].value.optional_number.value : 0) : number(s,(gui_record_m_key)base);
        for (unsigned j = 1; j <= 4; ++j) {
            const gui_record_m *m = &s->metadata[base+j];
            const gui_record_bytes40 *b;
            if (optional) {
                if (m->value.optional_chunk.present != present) return GUI_RECONCILE_IDENTITY;
                if (!present) continue;
                b = &m->value.optional_chunk.value;
            } else b = &m->value.chunk;
            if (b->length > 40 || b->length > length-used ||
                b->length > sizeof s->string-used)
                return GUI_RECONCILE_IDENTITY;
            memcpy(s->string + used,b->data,b->length);
            used += b->length;
        }
        if (used != length || (present && !utf8(s->string,used)))
            return GUI_RECONCILE_IDENTITY;
    }
    return GUI_RECONCILE_OK;
}

static gui_reconcile_code metadata_end(gui_reconcile_storage *s)
{
    static const char libraries[6][3] = {
        {'R','Q','I'},{'Q','I','R'},{'I','R','Q'},
        {'R','I','Q'},{'I','Q','R'},{'Q','R','I'}
    };
    static const char scenes[] = {'C','D','W'};
    gui_reconcile_control *c = &s->control;
    if (c->counts[GUI_RECORD_M] != 84) return GUI_RECONCILE_INCOMPLETE;
    unsigned id = (unsigned)number(s,GUI_RECORD_M_PROCESS_ID), context;
    char cohort = s->metadata[GUI_RECORD_M_COHORT].value.literal;
    char library = s->metadata[GUI_RECORD_M_LIBRARY].value.literal;
    gui_record_o64 block = s->metadata[GUI_RECORD_M_BLOCK].value.optional_number;
    if (cohort == 'P') {
        unsigned b = id / 18;
        if (id >= 216 || !block.present || block.value != b+1 ||
            library != libraries[b%6][id%3]) return GUI_RECONCILE_IDENTITY;
        context = ((id%18)/3 + b%6)%6;
        c->cohort = GUI_LIFECYCLE_ORDINARY;
    } else {
        if (id < 216 || block.present || library != "RQI"[(id-216)%3])
            return GUI_RECONCILE_IDENTITY;
        context = (id-216)/3;
        c->cohort = GUI_LIFECYCLE_QUALIFICATION;
    }
    if (s->metadata[GUI_RECORD_M_SCENE].value.literal != scenes[context/2] ||
        number(s,GUI_RECORD_M_DPR256) != (context%2+1)*256 ||
        number(s,GUI_RECORD_M_PRESENT_MODE) != (unsigned)(library == 'Q'))
        return GUI_RECONCILE_IDENTITY;
    if (c->cohort == GUI_LIFECYCLE_ORDINARY && number(s,GUI_RECORD_M_GPU_QUERY_MODE))
        return GUI_RECONCILE_IDENTITY;
    c->scene = (uint8_t)(context/2); c->dpr = (uint8_t)(context%2+1);
    if (s->metadata[GUI_RECORD_M_TICK_TID].value.optional_number.present !=
        (c->scene == GUI_FIXTURE_DENSE)) return GUI_RECONCILE_IDENTITY;
    if (number(s,GUI_RECORD_M_START_NS) > number(s,GUI_RECORD_M_END_NS) ||
        !lifetime(s,number(s,GUI_RECORD_M_CONTEXT_VERIFIED_NS))) return GUI_RECONCILE_CLOCK;
    if (!s->metadata[GUI_RECORD_M_EXIT_STATUS].value.optional_number.present)
        return GUI_RECONCILE_INCOMPLETE;
    c->failed = (uint8_t)(number(s,GUI_RECORD_M_STOP_REASON) != 0 ||
        s->metadata[GUI_RECORD_M_EXIT_STATUS].value.optional_number.value != 0);
    gui_lifecycle_spec v = spec(s);
    gui_lifecycle_census census;
    if (gui_lifecycle_counts(&v,&census) != GUI_FIXTURE_OK) return GUI_RECONCILE_IDENTITY;
    c->planned_events = (uint16_t)census.events;
    c->scheduled_checkpoints = (uint16_t)census.checkpoints;
    c->planned_epochs = (uint16_t)census.epochs;
    return metadata_strings(s);
}

static gui_reconcile_code event_row(gui_reconcile_storage *s, const gui_record_e *e)
{
    gui_reconcile_control *c = &s->control;
    if (e->event_id != c->counts[GUI_RECORD_E]+1) return GUI_RECONCILE_IDENTITY;
    if (e->event_id <= c->planned_events) {
        gui_lifecycle_spec v = spec(s);
        gui_lifecycle_event source;
        if (gui_lifecycle_event_at(&v,e->event_id-1,&source) != GUI_FIXTURE_OK ||
            e->kind != source.kind_code || !same_optional(e->epoch,source.epoch_index) ||
            e->primary != (source.active.role == GUI_FIXTURE_PRIMARY))
            return GUI_RECONCILE_IDENTITY;
    } else if (!c->failed || e->event_id != c->planned_events+1 || e->kind != 14 ||
        e->epoch.present || e->primary) return GUI_RECONCILE_IDENTITY;
    if (!actual(s,e->post_ns) || !actual(s,e->flush_ns) || !actual(s,e->receipt_ns) ||
        !actual(s,e->applied_ns) || !actual(s,e->complete_ns) ||
        !ordered(e->post_ns,e->flush_ns) || !ordered(e->post_ns,e->receipt_ns) ||
        !ordered(e->post_ns,e->applied_ns) || !ordered(e->receipt_ns,e->applied_ns) ||
        !ordered(e->applied_ns,e->complete_ns)) return GUI_RECONCILE_CLOCK;
    if (e->generation.present && e->generation.value > number(s,GUI_RECORD_M_FINAL_GENERATION))
        return GUI_RECONCILE_ASSOCIATION;
    if (e->applied_frontier.present && e->applied_frontier.value >
        number(s,GUI_RECORD_M_EVENT_ROWS)) return GUI_RECONCILE_REFERENCE;
    if (e->superseded_by.present && (e->disposition != 5 ||
        e->superseded_by.value <= e->event_id || e->superseded_by.value > c->planned_events))
        return GUI_RECONCILE_ASSOCIATION;
    if (e->disposition == 4 || e->disposition == 5 || e->disposition == 7) {
        if (!e->receipt_ns.present) return GUI_RECONCILE_ASSOCIATION;
        if (e->kind != 7 && e->kind != 8 && !e->flush_ns.present)
            return GUI_RECONCILE_ASSOCIATION;
        uint64_t end = e->disposition == 7 ? e->applied_ns.value : e->complete_ns.value;
        if (!e->post_ns.present || !within(e->post_ns.value,end,UINT64_C(2000000000)))
            return GUI_RECONCILE_CLOCK;
        if (e->stop_reason) return GUI_RECONCILE_FAILURE_EVIDENCE;
    }
    s->events[c->counts[GUI_RECORD_E]] = *e;
    s->receipts[c->counts[GUI_RECORD_E]].matched_count = 0;
    s->receipts[c->counts[GUI_RECORD_E]].earliest_receipt.present = 0;
    return GUI_RECONCILE_OK;
}

static gui_reconcile_code receipt_row(gui_reconcile_storage *s, const gui_record_a *a)
{
    if (a->raw_receipt_sequence != s->control.counts[GUI_RECORD_A]+1)
        return GUI_RECONCILE_IDENTITY;
    if (!lifetime(s,a->receipt_ns)) return GUI_RECONCILE_CLOCK;
    if (!s->control.failed && a->disposition == 3) return GUI_RECONCILE_FAILURE_EVIDENCE;
    if (!a->event_id) return GUI_RECONCILE_OK;
    if (a->event_id > s->control.counts[GUI_RECORD_E]) return GUI_RECONCILE_REFERENCE;
    const gui_record_e *e = &s->events[a->event_id-1];
    if (!e->post_ns.present || a->receipt_ns < e->post_ns.value) return GUI_RECONCILE_CLOCK;
    if (a->action_index) {
        if (a->event_id > s->control.planned_events) {
            if (a->action_index > 3) return GUI_RECONCILE_REFERENCE;
        } else {
            gui_lifecycle_spec v = spec(s);
            gui_fixture_action action;
            if (gui_lifecycle_action_at(&v,a->event_id-1,a->action_index-1,&action) !=
                GUI_FIXTURE_OK) return GUI_RECONCILE_REFERENCE;
        }
    }
    gui_reconcile_receipts *r = &s->receipts[a->event_id-1];
    ++r->matched_count;
    if (!r->earliest_receipt.present || a->receipt_ns < r->earliest_receipt.value) {
        r->earliest_receipt.present = 1; r->earliest_receipt.value = a->receipt_ns;
    }
    return GUI_RECONCILE_OK;
}

static gui_reconcile_code receipt_end(gui_reconcile_storage *s)
{
    for (unsigned i = 0; i < s->control.counts[GUI_RECORD_E]; ++i) {
        const gui_record_e *e = &s->events[i];
        const gui_reconcile_receipts *r = &s->receipts[i];
        if (e->callback_count != r->matched_count || e->receipt_ns.present !=
            r->earliest_receipt.present || (e->receipt_ns.present &&
            e->receipt_ns.value != r->earliest_receipt.value)) return GUI_RECONCILE_ASSOCIATION;
    }
    return GUI_RECONCILE_OK;
}

static gui_reconcile_code frame_row(gui_reconcile_storage *s, const gui_record_f *f)
{
    gui_reconcile_control *c = &s->control;
    if (f->frame_id != c->counts[GUI_RECORD_F]+1) return GUI_RECONCILE_IDENTITY;
    if (f->frontier > c->counts[GUI_RECORD_E]) return GUI_RECONCILE_REFERENCE;
    if (f->generation > number(s,GUI_RECORD_M_FINAL_GENERATION)) return GUI_RECONCILE_ASSOCIATION;
    if (c->counts[GUI_RECORD_F]) {
        const gui_record_f *prev = &s->frames[c->counts[GUI_RECORD_F]-1];
        if (f->generation < prev->generation || f->frontier < prev->frontier ||
            (f->generation == prev->generation && f->state_digest != prev->state_digest))
            return GUI_RECONCILE_ASSOCIATION;
        if (!ordered(prev->sync_ns,f->sync_ns)) return GUI_RECONCILE_CLOCK;
    }
    while (c->prefix < f->frontier) {
        gui_record_o64 applied = s->events[c->prefix++].applied_ns;
        if (applied.present && (!c->prefix_application.present ||
            applied.value > c->prefix_application.value)) c->prefix_application = applied;
    }
    if (c->prefix_application.present &&
        ((!f->sync_ns.present && f->status == 2) || (f->sync_ns.present &&
        c->prefix_application.value > f->sync_ns.value) || (f->complete_ns.present &&
        c->prefix_application.value > f->complete_ns.value))) return GUI_RECONCILE_CLOCK;
    const gui_record_o64 clocks[] = {f->sync_ns,f->record_end_ns,f->present_call_ns,
        f->present_return_ns,f->fence_ns,f->wait_begin_ns,f->complete_ns};
    gui_record_o64 prior = {0,0};
    for (unsigned i = 0; i < sizeof clocks/sizeof clocks[0]; ++i) {
        if (!actual(s,clocks[i]) || !ordered(prior,clocks[i])) return GUI_RECONCILE_CLOCK;
        if (clocks[i].present) prior = clocks[i];
    }
    if (!actual(s,f->present_queue_ns) || !actual(s,f->last_unsignaled_ns) ||
        !ordered(f->wait_begin_ns,f->last_unsignaled_ns) ||
        !ordered(f->last_unsignaled_ns,f->complete_ns)) return GUI_RECONCILE_CLOCK;
    int qt = s->metadata[GUI_RECORD_M_LIBRARY].value.literal == 'Q';
    if (f->status == 2) {
        if (qt ? (f->present_call_ns.present || f->present_return_ns.present ||
            !f->present_queue_ns.present) :
            (!f->present_call_ns.present || !f->present_return_ns.present))
            return GUI_RECONCILE_ASSOCIATION;
        if (qt && (!ordered(f->record_end_ns,f->present_queue_ns) ||
            !ordered(f->present_queue_ns,f->fence_ns))) return GUI_RECONCILE_CLOCK;
    }
    if (f->gpu_status >= 2 && (c->cohort != GUI_LIFECYCLE_QUALIFICATION ||
        !number(s,GUI_RECORD_M_GPU_QUERY_MODE))) return GUI_RECONCILE_ASSOCIATION;
    if (f->gpu_status == 3 && !number(s,GUI_RECORD_M_GPU_QUERY_SCOPE))
        return GUI_RECONCILE_ASSOCIATION;
    s->frames[c->counts[GUI_RECORD_F]] = *f;
    return GUI_RECONCILE_OK;
}

static gui_reconcile_code event_frames(gui_reconcile_storage *s)
{
    for (unsigned i = 0; i < s->control.counts[GUI_RECORD_E]; ++i) {
        const gui_record_e *e = &s->events[i];
        if (e->frame_id.present) {
            if (e->frame_id.value > s->control.counts[GUI_RECORD_F]) return GUI_RECONCILE_REFERENCE;
            const gui_record_f *f = &s->frames[e->frame_id.value-1];
            if ((e->complete_ns.present && (!f->complete_ns.present ||
                e->complete_ns.value != f->complete_ns.value)) ||
                (e->generation.present && e->generation.value != f->generation) ||
                (e->state_digest.present && e->state_digest.value != f->state_digest))
                return GUI_RECONCILE_ASSOCIATION;
            if (e->disposition == 4 || e->disposition == 5) {
                if (f->status != 2 || !f->sync_ns.present || !e->applied_ns.present ||
                    e->applied_ns.value > f->sync_ns.value) return GUI_RECONCILE_CLOCK;
                if (e->epoch.present && (f->dpr256 != s->control.dpr*256u ||
                    f->width != 1180u*s->control.dpr || f->height != 760u*s->control.dpr))
                    return GUI_RECONCILE_ASSOCIATION;
                unsigned endpoint = i+1;
                for (unsigned steps = 0; steps < s->control.counts[GUI_RECORD_E]; ++steps) {
                    const gui_record_e *next = &s->events[endpoint-1];
                    if ((!next->primary && e->primary) || next->epoch.present != e->epoch.present ||
                        (e->epoch.present && next->epoch.value != e->epoch.value))
                        return GUI_RECONCILE_ASSOCIATION;
                    if (!next->applied_ns.present || next->applied_ns.value > f->sync_ns.value)
                        return GUI_RECONCILE_CLOCK;
                    if (next->disposition != 5) {
                        if (next->disposition != 4 || !next->frame_id.present ||
                            next->frame_id.value != f->frame_id || f->frontier < endpoint)
                            return GUI_RECONCILE_ASSOCIATION;
                        break;
                    }
                    if (!next->superseded_by.present || next->superseded_by.value <= endpoint ||
                        next->superseded_by.value > s->control.planned_events)
                        return GUI_RECONCILE_ASSOCIATION;
                    endpoint = next->superseded_by.value;
                }
            }
        }
        if (!s->control.failed && e->disposition != 4 && e->disposition != 5 &&
            e->disposition != 7) return GUI_RECONCILE_FAILURE_EVIDENCE;
        if (!s->control.failed && e->stop_reason) return GUI_RECONCILE_FAILURE_EVIDENCE;
    }
    return GUI_RECONCILE_OK;
}

static gui_reconcile_code recovery_deadline(const gui_reconcile_storage *s,
    const gui_lifecycle_checkpoint *source, const gui_record_c *r)
{
    if (source->trigger != GUI_LIFECYCLE_RECOVERY) return GUI_RECONCILE_OK;
    gui_lifecycle_spec v = spec(s);
    gui_lifecycle_census census;
    if (gui_lifecycle_counts(&v,&census) != GUI_FIXTURE_OK) return GUI_RECONCILE_IDENTITY;
    for (size_t i = 0; i < census.faults; ++i) {
        gui_lifecycle_fault_case fault;
        if (gui_lifecycle_fault_at(&v,i,&fault) != GUI_FIXTURE_OK) return GUI_RECONCILE_IDENTITY;
        if (fault.fault != source->fault || !fault.first_event_id) continue;
        const gui_record_e *first = &s->events[fault.first_event_id-1];
        uint64_t endpoint = r->observed_ns;
        if (r->frame_id.present) {
            const gui_record_f *frame = &s->frames[r->frame_id.value-1];
            if (frame->status != 2) return GUI_RECONCILE_OK;
            if (frame->complete_ns.value > endpoint) endpoint = frame->complete_ns.value;
        } else if (s->events[r->event_id-1].disposition != 7) return GUI_RECONCILE_OK;
        if (!first->post_ns.present || !within(first->post_ns.value,endpoint,fault.timeout_ns))
            return GUI_RECONCILE_CLOCK;
    }
    return GUI_RECONCILE_OK;
}

static gui_reconcile_code checkpoint_row(gui_reconcile_storage *s, const gui_record_c *r)
{
    gui_reconcile_control *c = &s->control;
    unsigned n = c->counts[GUI_RECORD_C];
    if ((n && r->checkpoint_id <= s->checkpoints[n-1].checkpoint_id) ||
        r->event_id > c->counts[GUI_RECORD_E]) return GUI_RECONCILE_REFERENCE;
    gui_lifecycle_spec v = spec(s);
    gui_lifecycle_checkpoint source;
    if (r->checkpoint_id <= c->scheduled_checkpoints) {
        if (c->reserve_seen || r->checkpoint_id != c->checkpoint_prefix+1 ||
            gui_lifecycle_checkpoint_at(&v,r->checkpoint_id-1,&source) != GUI_FIXTURE_OK)
            return GUI_RECONCILE_IDENTITY;
        ++c->checkpoint_prefix;
    } else {
        if (!c->failed || r->checkpoint_id > c->scheduled_checkpoints+2)
            return GUI_RECONCILE_IDENTITY;
        size_t cancellation = c->counts[GUI_RECORD_E] > c->planned_events ? c->planned_events+1u : 0;
        if ((cancellation && r->event_id != cancellation) ||
            gui_lifecycle_reserve_at(&v,(size_t)r->checkpoint_id-c->scheduled_checkpoints-1,
                cancellation ? 0 : r->event_id,cancellation,&source) != GUI_FIXTURE_OK)
            return GUI_RECONCILE_REFERENCE;
        c->reserve_seen = 1;
    }
    if (r->event_id != source.event_id || r->reason != source.reason ||
        !same_optional(r->epoch,source.epoch_index) ||
        r->state.scene != s->metadata[GUI_RECORD_M_SCENE].value.literal)
        return GUI_RECONCILE_IDENTITY;
    if (!lifetime(s,r->observed_ns)) return GUI_RECONCILE_CLOCK;
    if (r->generation > number(s,GUI_RECORD_M_FINAL_GENERATION)) return GUI_RECONCILE_ASSOCIATION;
    gui_record_result encoded = gui_record_state_encode(&r->state,s->payload,sizeof s->payload);
    if (encoded.code != GUI_RECORD_OK) return GUI_RECONCILE_CODEC;
    uint64_t digest = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < encoded.bytes; ++i)
        digest = (digest ^ (unsigned char)s->payload[i]) * UINT64_C(1099511628211);
    if (digest != r->state_digest) return GUI_RECONCILE_ASSOCIATION;
    if ((source.trigger == GUI_LIFECYCLE_APPLIED || source.trigger == GUI_LIFECYCLE_LIVE) &&
        r->event_id) {
        gui_record_o64 applied = s->events[r->event_id-1].applied_ns;
        if (!applied.present || r->observed_ns < applied.value) return GUI_RECONCILE_CLOCK;
    }
    if ((source.trigger == GUI_LIFECYCLE_APPLIED || source.trigger == GUI_LIFECYCLE_LIVE) &&
        source.before_event_id && source.before_event_id <= c->counts[GUI_RECORD_E]) {
        gui_record_o64 applied = s->events[source.before_event_id-1].applied_ns;
        if (applied.present && r->observed_ns > applied.value) return GUI_RECONCILE_CLOCK;
    }
    if (r->frame_id.present) {
        if (r->frame_id.value > c->counts[GUI_RECORD_F]) return GUI_RECONCILE_REFERENCE;
        const gui_record_f *f = &s->frames[r->frame_id.value-1];
        if (f->generation != r->generation || f->state_digest != r->state_digest)
            return GUI_RECONCILE_ASSOCIATION;
        if (!c->failed && f->status != 2) return GUI_RECONCILE_FAILURE_EVIDENCE;
        if (r->reason == 3 || r->reason == 4) {
            if (!r->event_id) return GUI_RECONCILE_REFERENCE;
            const gui_record_e *e = &s->events[r->event_id-1];
            if (e->kind != 8 || f->dpr256 != c->dpr*256u ||
                f->width != (r->reason == 3 ? 1280u : 1180u)*c->dpr ||
                f->height != (r->reason == 3 ? 820u : 760u)*c->dpr)
                return GUI_RECONCILE_ASSOCIATION;
            if (f->status == 2 && (!e->post_ns.present || !f->complete_ns.present ||
                !e->applied_ns.present || !f->sync_ns.present || e->applied_ns.value > f->sync_ns.value ||
                !within(e->post_ns.value,f->complete_ns.value,UINT64_C(2000000000))))
                return GUI_RECONCILE_CLOCK;
        }
    } else if (!c->failed && (source.trigger == GUI_LIFECYCLE_FRAME ||
        source.trigger == GUI_LIFECYCLE_NATIVE_FRAME ||
        (source.trigger == GUI_LIFECYCLE_RECOVERY && source.fault != GUI_LIFECYCLE_MISSING_INPUT)))
        return GUI_RECONCILE_ASSOCIATION;
    gui_reconcile_code deadline = recovery_deadline(s,&source,r);
    if (deadline != GUI_RECONCILE_OK) return deadline;
    s->checkpoints[n] = *r;
    return GUI_RECONCILE_OK;
}

static int delta_compatible(gui_record_o64 a, gui_record_o64 b)
{
    return a.present && b.present && a.value <= b.value;
}

static int perf_compatible(gui_record_o64 raw0, gui_record_o64 raw1,
    gui_record_o64 enabled0, gui_record_o64 enabled1,
    gui_record_o64 running0, gui_record_o64 running1, unsigned status)
{
    if (status != 0 && status != 1 && status != 5) return 1;
    if (running0.present && enabled0.present && running0.value > enabled0.value) return 0;
    if (running1.present && enabled1.present && running1.value > enabled1.value) return 0;
    int all = raw0.present && raw1.present && enabled0.present && enabled1.present &&
        running0.present && running1.present;
    if (!all) return status == 0;
    if (!delta_compatible(raw0,raw1) || !delta_compatible(enabled0,enabled1) ||
        !delta_compatible(running0,running1)) return 0;
    uint64_t enabled = enabled1.value-enabled0.value, running = running1.value-running0.value;
    if (!running && raw1.value > raw0.value) return 0;
    if (status == 0) return running == 0;
    return running && running <= enabled && (status == 1 ? running == enabled : running < enabled);
}

static gui_reconcile_code epoch_row(gui_reconcile_storage *s, const gui_record_p *p)
{
    gui_reconcile_control *c = &s->control;
    if (p->epoch != c->counts[GUI_RECORD_P] || p->epoch >= c->planned_epochs ||
        p->kind != (p->epoch != 0)) return GUI_RECONCILE_IDENTITY;
    if (!c->failed && p->stop_reason) return GUI_RECONCILE_FAILURE_EVIDENCE;
    if (p->planned_end_ns < p->planned_begin_ns ||
        p->planned_end_ns-p->planned_begin_ns != UINT64_C(10000000000)) return GUI_RECONCILE_CLOCK;
    const gui_record_o64 clocks[] = {p->begin_ns,p->cpu_begin_read_ns,p->ru_begin_read_ns,
        p->cycles_begin_read_ns,p->instructions_begin_read_ns,p->end_ns,
        p->cpu_end_read_ns,p->ru_end_read_ns,p->cycles_end_read_ns,p->instructions_end_read_ns};
    gui_record_o64 prior = {0,0};
    for (unsigned i = 0; i < sizeof clocks/sizeof clocks[0]; ++i) {
        if (!actual(s,clocks[i]) || !ordered(prior,clocks[i])) return GUI_RECONCILE_CLOCK;
        if (clocks[i].present) prior = clocks[i];
    }
    if (p->epoch && !ordered(s->epochs[p->epoch-1].end_ns,p->begin_ns)) return GUI_RECONCILE_CLOCK;
    if (p->cpu_status == 1 && !delta_compatible(p->cpu_begin_ns,p->cpu_end_ns))
        return GUI_RECONCILE_ACCOUNTING;
    if (p->ru_status == 1 && (!p->begin_ns.present || !p->end_ns.present ||
        !delta_compatible(p->user_begin_ns,p->user_end_ns) ||
        !delta_compatible(p->system_begin_ns,p->system_end_ns) ||
        !delta_compatible(p->minflt_begin,p->minflt_end) ||
        !delta_compatible(p->majflt_begin,p->majflt_end) ||
        !delta_compatible(p->nvcsw_begin,p->nvcsw_end) ||
        !delta_compatible(p->nivcsw_begin,p->nivcsw_end))) return GUI_RECONCILE_ACCOUNTING;
    if (!perf_compatible(p->cycles_begin_raw,p->cycles_end_raw,p->cycles_begin_enabled_ns,
        p->cycles_end_enabled_ns,p->cycles_begin_running_ns,p->cycles_end_running_ns,p->cycles_status) ||
        !perf_compatible(p->instructions_begin_raw,p->instructions_end_raw,
        p->instructions_begin_enabled_ns,p->instructions_end_enabled_ns,
        p->instructions_begin_running_ns,p->instructions_end_running_ns,p->instructions_status))
        return GUI_RECONCILE_ACCOUNTING;
    if (p->exclude_kernel != number(s,GUI_RECORD_M_PERF_EXCLUDE_KERNEL) ||
        p->exclude_hv != number(s,GUI_RECORD_M_PERF_EXCLUDE_HV)) return GUI_RECONCILE_ACCOUNTING;
    if ((p->cycles_status == 1 || p->cycles_status == 5 || p->instructions_status == 1 ||
        p->instructions_status == 5) && (!p->perf_scope ||
        !number(s,GUI_RECORD_M_PERF_INHERIT) || !number(s,GUI_RECORD_M_PERF_INHERIT_THREAD) ||
        !s->metadata[GUI_RECORD_M_PERF_COVERAGE_ID].value.optional_number.present))
        return GUI_RECONCILE_ACCOUNTING;
    uint64_t events = 0,primary = 0,applied = 0,superseded = 0,completed = 0,late = 0,receipts = 0;
    int mandatory_failure = p->cpu_status != 1 || p->ru_status != 1 || p->stop_reason != 0;
    gui_lifecycle_spec v = spec(s);
    for (unsigned i = 0; i < c->planned_events; ++i) {
        const gui_record_e *e = &s->events[i];
        if (!e->epoch.present || e->epoch.value != p->epoch) continue;
        ++events; primary += e->primary; applied += e->applied_ns.present;
        superseded += e->disposition == 5;
        completed += e->disposition == 4 || e->disposition == 5;
        receipts += s->receipts[i].matched_count;
        late += e->post_ns.present && e->post_ns.value > e->scheduled_ns &&
            e->post_ns.value-e->scheduled_ns > UINT64_C(2000000);
        mandatory_failure |= (e->disposition != 4 && e->disposition != 5 && e->disposition != 7) ||
            e->stop_reason != 0;
        gui_lifecycle_event source;
        if (gui_lifecycle_event_at(&v,i,&source) != GUI_FIXTURE_OK) return GUI_RECONCILE_IDENTITY;
        if (source.origin == GUI_LIFECYCLE_ACTIVE &&
            (source.active.offset_ns > UINT64_MAX-p->planned_begin_ns ||
            e->scheduled_ns != p->planned_begin_ns+source.active.offset_ns)) return GUI_RECONCILE_CLOCK;
    }
    if (p->event_count != events || p->primary_count != primary || p->applied_count != applied ||
        p->superseded_count != superseded || p->completed_count != completed ||
        p->late_post_count != late || p->receipt_count < receipts ||
        p->receipt_count > c->counts[GUI_RECORD_A]) return GUI_RECONCILE_ACCOUNTING;
    if (p->eligibility == 1 && (mandatory_failure || late)) return GUI_RECONCILE_FAILURE_EVIDENCE;
    s->epochs[c->counts[GUI_RECORD_P]] = *p;
    return GUI_RECONCILE_OK;
}

static gui_reconcile_code error_row(gui_reconcile_storage *s, const gui_record_l *l)
{
    unsigned count = s->control.counts[GUI_RECORD_L];
    if (count && l->sequence <= s->errors[count-1].sequence) return GUI_RECONCILE_IDENTITY;
    if (!lifetime(s,l->observed_ns)) return GUI_RECONCILE_CLOCK;
    if ((l->epoch.present && l->epoch.value >= s->control.counts[GUI_RECORD_P]) ||
        (l->event_id.present && l->event_id.value > s->control.counts[GUI_RECORD_E]) ||
        (l->frame_id.present && l->frame_id.value > s->control.counts[GUI_RECORD_F]))
        return GUI_RECONCILE_REFERENCE;
    if (l->sequence == 64 && (l->code != 5 || l->severity != 2)) return GUI_RECONCILE_FAILURE_EVIDENCE;
    if (l->severity == 2 && l->code >= 1 && l->code <= 9) {
        if (l->epoch.present && s->epochs[l->epoch.value].eligibility == 1)
            return GUI_RECONCILE_FAILURE_EVIDENCE;
        if (l->event_id.present && l->event_id.value) {
            unsigned disposition = s->events[l->event_id.value-1].disposition;
            if (disposition == 4 || disposition == 5 || disposition == 7)
                return GUI_RECONCILE_FAILURE_EVIDENCE;
        }
        if (l->frame_id.present && s->frames[l->frame_id.value-1].status == 2)
            return GUI_RECONCILE_FAILURE_EVIDENCE;
        if (!s->control.failed && !l->epoch.present && !l->event_id.present && !l->frame_id.present)
            return GUI_RECONCILE_FAILURE_EVIDENCE;
    }
    s->errors[count] = *l;
    return GUI_RECONCILE_OK;
}

static int same_boundary(const gui_record_v *a, const gui_record_v *b)
{
    return a->epoch.present == b->epoch.present && (!a->epoch.present || a->epoch.value == b->epoch.value) &&
        a->edge == b->edge && a->scope == b->scope && a->tid.present == b->tid.present &&
        (!a->tid.present || a->tid.value == b->tid.value);
}

static gui_reconcile_code environment_row(gui_reconcile_storage *s, const gui_record_v *v)
{
    unsigned count = s->control.counts[GUI_RECORD_V];
    static const uint8_t units[] = {0,1,4,2,5,3,3,4,0};
    if ((count && v->sample_id <= s->environment[count-1].sample_id) ||
        v->unit != units[v->metric]) return GUI_RECONCILE_IDENTITY;
    if (!lifetime(s,v->sample_ns)) return GUI_RECONCILE_CLOCK;
    if (v->epoch.present) {
        if (v->epoch.value >= s->control.counts[GUI_RECORD_P] || v->edge == 2)
            return GUI_RECONCILE_REFERENCE;
        const gui_record_p *p = &s->epochs[v->epoch.value];
        if ((v->edge == 0 && p->begin_ns.present && v->sample_ns < p->begin_ns.value) ||
            (v->edge == 1 && p->end_ns.present && v->sample_ns < p->end_ns.value))
            return GUI_RECONCILE_CLOCK;
    } else if (v->edge != 2) return GUI_RECONCILE_REFERENCE;
    unsigned boundary_count = 1;
    for (unsigned i = 0; i < count; ++i) {
        const gui_record_v *prior = &s->environment[i];
        if (v->epoch.present == prior->epoch.present && (!v->epoch.present ||
            (v->epoch.value == prior->epoch.value && v->edge == prior->edge))) ++boundary_count;
        if (same_boundary(v,prior) && v->metric == prior->metric && v->source_id == prior->source_id)
            return GUI_RECONCILE_IDENTITY;
        if (!same_boundary(v,prior)) continue;
        const gui_record_v *enabled = v->metric == 8 ? v : (prior->metric == 8 ? prior : NULL);
        const gui_record_v *wait = v->metric == 5 ? v : (prior->metric == 5 ? prior : NULL);
        if (enabled && wait && ((enabled->status == 1 && enabled->value.present &&
            enabled->value.value == 0) || enabled->status == 4) && wait->status == 1)
            return GUI_RECONCILE_ACCOUNTING;
    }
    if (boundary_count > (v->epoch.present ? 12u : 8u)) return GUI_RECONCILE_CAPACITY;
    s->environment[count] = *v;
    return GUI_RECONCILE_OK;
}

gui_reconcile_result gui_reconcile_begin(gui_reconcile_storage *s)
{
    if (!s) return argument();
    memset(&s->control,0,sizeof s->control);
    s->control.result = argument();
    s->control.result.code = GUI_RECONCILE_OK;
    return s->control.result;
}

gui_reconcile_result gui_reconcile_file_begin(gui_reconcile_storage *s, gui_record_family family)
{
    if (!s) return argument();
    if (rejected(s)) return s->control.result;
    if (s->control.finished || s->control.open || s->control.next_file >= 8 ||
        family != order[s->control.next_file]) return reject(s,GUI_RECONCILE_SEQUENCE,0);
    s->control.open = 1; s->control.file_bytes = 0;
    s->control.result.family = family; s->control.result.row = 0;
    return s->control.result;
}

gui_reconcile_result gui_reconcile_row(gui_reconcile_storage *s, const char *row, size_t length)
{
    if (!s) return argument();
    if (rejected(s)) return s->control.result;
    if (!s->control.open || s->control.finished) return reject(s,GUI_RECONCILE_SEQUENCE,0);
    if (!row) return reject(s,GUI_RECONCILE_ARGUMENT,0);
    gui_record_family family = order[s->control.next_file];
    unsigned count = s->control.counts[family];
    s->control.result.row = (uint16_t)(count+1);
    if (count >= limits[family] || length > file_limits[family]-s->control.file_bytes ||
        length > 3772416u-s->control.bytes) return reject(s,GUI_RECONCILE_CAPACITY,0);
    s->control.result.codec = gui_record_decode(family,row,length,&s->decoded);
    if (s->control.result.codec.code != GUI_RECORD_OK) return reject(s,GUI_RECONCILE_CODEC,0);
    gui_reconcile_code code;
    switch (family) {
    case GUI_RECORD_M:
        if (s->decoded.value.m.key != (gui_record_m_key)count) code = GUI_RECONCILE_IDENTITY;
        else { s->metadata[count] = s->decoded.value.m; code = GUI_RECONCILE_OK; }
        break;
    case GUI_RECORD_E: code = event_row(s,&s->decoded.value.e); break;
    case GUI_RECORD_A: code = receipt_row(s,&s->decoded.value.a); break;
    case GUI_RECORD_F: code = frame_row(s,&s->decoded.value.f); break;
    case GUI_RECORD_C: code = checkpoint_row(s,&s->decoded.value.c); break;
    case GUI_RECORD_P: code = epoch_row(s,&s->decoded.value.p); break;
    case GUI_RECORD_L: code = error_row(s,&s->decoded.value.l); break;
    case GUI_RECORD_V: code = environment_row(s,&s->decoded.value.v); break;
    default: code = GUI_RECONCILE_ARGUMENT; break;
    }
    if (code != GUI_RECONCILE_OK) {
        unsigned related = 0;
        switch (family) {
        case GUI_RECORD_E:
            if (s->decoded.value.e.superseded_by.present) related = s->decoded.value.e.superseded_by.value;
            else if (s->decoded.value.e.frame_id.present) related = s->decoded.value.e.frame_id.value;
            break;
        case GUI_RECORD_A: related = s->decoded.value.a.event_id; break;
        case GUI_RECORD_F: related = s->decoded.value.f.frontier; break;
        case GUI_RECORD_C: related = s->decoded.value.c.event_id; break;
        case GUI_RECORD_L:
            if (s->decoded.value.l.event_id.present) related = s->decoded.value.l.event_id.value;
            else if (s->decoded.value.l.frame_id.present) related = s->decoded.value.l.frame_id.value;
            break;
        case GUI_RECORD_V:
            if (s->decoded.value.v.epoch.present) related = s->decoded.value.v.epoch.value;
            break;
        default: break;
        }
        return reject(s,code,related);
    }
    ++s->control.counts[family];
    s->control.file_bytes += length; s->control.bytes += length;
    return s->control.result;
}

gui_reconcile_result gui_reconcile_file_end(gui_reconcile_storage *s)
{
    if (!s) return argument();
    if (rejected(s)) return s->control.result;
    if (!s->control.open || s->control.finished) return reject(s,GUI_RECONCILE_SEQUENCE,0);
    gui_record_family family = order[s->control.next_file];
    gui_reconcile_code code = GUI_RECONCILE_OK;
    if (family == GUI_RECORD_M) code = metadata_end(s);
    else if (family == GUI_RECORD_E && (s->control.counts[family] < s->control.planned_events ||
        s->control.counts[family] > s->control.planned_events+s->control.failed)) code = GUI_RECONCILE_INCOMPLETE;
    else if (family == GUI_RECORD_A) code = receipt_end(s);
    else if (family == GUI_RECORD_F) code = event_frames(s);
    else if (family == GUI_RECORD_C && !s->control.failed &&
        s->control.checkpoint_prefix != s->control.scheduled_checkpoints) code = GUI_RECONCILE_INCOMPLETE;
    else if (family == GUI_RECORD_P && !s->control.failed &&
        s->control.counts[family] != s->control.planned_epochs) code = GUI_RECONCILE_INCOMPLETE;
    if (code != GUI_RECONCILE_OK) return reject(s,code,0);
    if (family != GUI_RECORD_M) {
        static const gui_record_m_key keys[] = {GUI_RECORD_M_EVENT_ROWS,GUI_RECORD_M_RECEIPT_ROWS,
            GUI_RECORD_M_FRAME_ROWS,GUI_RECORD_M_CHECKPOINT_ROWS,GUI_RECORD_M_EPOCH_ROWS,
            GUI_RECORD_M_FORMAT,GUI_RECORD_M_ERROR_ROWS,GUI_RECORD_M_ENVIRONMENT_ROWS};
        if (s->control.counts[family] != number(s,keys[family])) return reject(s,GUI_RECONCILE_INCOMPLETE,0);
    }
    s->control.open = 0; ++s->control.next_file;
    return s->control.result;
}

gui_reconcile_result gui_reconcile_finish(gui_reconcile_storage *s)
{
    if (!s) return argument();
    if (rejected(s)) return s->control.result;
    if (s->control.finished || s->control.open) return reject(s,GUI_RECONCILE_SEQUENCE,0);
    if (s->control.next_file != 8) return reject(s,GUI_RECONCILE_INCOMPLETE,0);
    s->control.finished = 1;
    s->control.result.code = GUI_RECONCILE_CONSISTENT;
    s->control.result.closure = s->control.failed ? GUI_RECONCILE_RETAINED_FAILED_PROCESS :
        GUI_RECONCILE_COMPLETE_SOURCE_RECORDS;
    return s->control.result;
}
