#include "gui_compare_record.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#ifdef GUI_RECORD_CONSUMER
/* Compile this branch separately as C11 and C++, linked with the C object. */
int main(void)
{
    gui_record r;
    gui_record_state s;
    gui_record_result result;
    char bytes[128];
    memset(&r, 0, sizeof r);
    memset(&s, 0, sizeof s);
    r.family = GUI_RECORD_M;
    r.value.m.key = GUI_RECORD_M_FORMAT;
    r.value.m.value.number = 12401;
    result = gui_record_encode(&r, bytes, sizeof bytes);
    assert(result.code == GUI_RECORD_OK && result.bytes == 13);
    assert(!memcmp(bytes, "format\t12401\n", 13));
    assert(gui_record_decode(GUI_RECORD_M, bytes, result.bytes, &r).code == GUI_RECORD_OK);
    s.scene = 'W';
    s.value.dense.focus.present = 1;
    result = gui_record_state_encode(&s, bytes, sizeof bytes);
    assert(result.code == GUI_RECORD_OK);
    assert(result.bytes == sizeof("-|-|0|-|-|-|-|-|-|-|-|-") - 1);
    assert(!memcmp(bytes, "-|-|0|-|-|-|-|-|-|-|-|-", result.bytes));
    result = gui_record_state_encode(&s, bytes, 0);
    assert(result.code == GUI_RECORD_BUFFER && !result.bytes && result.field == UINT_MAX && !result.offset);
    return 0;
}
#else

static const char *const gold[8] = {
    "1\t-\t01\t0\t0\t0\t0\t0\t0\t-\t-\t7\t0\t0000000000000000\t1\t-\t0\t0\t00\n",
    "2048\t31\t04\t18446744073709551615\t128512\t1\t4294967295\t2147483648\t1\t8192\n",
    "8192\t65535\t2048\t9999\t9999\t65535\t18446744073709551615\t18446744073709551615\t18446744073709551615\t18446744073709551615\t18446744073709551615\t18446744073709551615\t18446744073709551615\t18446744073709551615\t18446744073709551615\t2\t1\tffffffffffffffff\t18446744073709551615\t3\n",
    "1\t0\t0\t0\t-\t0\tC\t02\t0000000000000000\tx436166c3a9|5|5|3|3|5|4|0|0|0|7|1|6400|-128|256|0|0|1|0\n",
    "0\t1\t100\t200\t110\t210\t111\t10\t211\t20\t112\t212\t1\t2\t3\t4\t5\t6\t7\t8\t9\t10\t11\t12\t113\t213\t13\t23\t100\t200\t90\t190\t1\t0\t114\t214\t17\t27\t300\t400\t290\t390\t1\t0\t1\t1\t0\t19\t18\t17\t16\t15\t14\t13\t12\t11\t10\t9\t1\t1\t0\t00\n",
    "format\t12401\n",
    "1\t18446744073709551615\t2\t04\t-\t0\t-\t22\tx00090aff\n",
    "128\t-\t2\t18446744073709551615\t3\t01\t-\t-9223372036854775808\t1\t1\t0\t99\t18446744073709551615\n"
};
static const char controls_payload[] = "x436166c3a9|5|5|3|3|5|4|0|0|0|7|1|6400|-128|256|0|0|1|0";
static const char document_payload[] = "-2147483648|2147483647|-1,2,3,4|500|1|0|-|-6|7|8|9|10|119";
static const char dense_payload[] = "0,0,1,2;1,-1,2,3;2,-2,3,4;3,-3,4,5;4,-4,5,6;5,-5,6,7;6,-6,7,8;7,-7,8,9;8,-8,9,10;9,-9,10,11;10,-10,11,12;11,-11,12,13;12,-12,13,14;13,-13,14,15;14,-14,15,16;15,-15,16,17;16,-16,17,18;17,-17,18,19;18,-18,19,20;19,-19,20,21;20,-20,21,22;21,-21,22,23;22,-22,23,24;23,-23,24,25|7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,0,1,2,3,4,5,6|0|-|24|-|123|1|-128|256|3|4";
static const char document_row[] = "2\t-\t1\t2\t3\t4\tD\t07\t0000000000000005\t-2147483648|2147483647|-1,2,3,4|500|1|0|-|-6|7|8|9|10|119\n";
static const char dense_row[] = "3\t4\t5\t6\t7\t8\tW\t03\t0000000000000009\t0,0,1,2;1,-1,2,3;2,-2,3,4;3,-3,4,5;4,-4,5,6;5,-5,6,7;6,-6,7,8;7,-7,8,9;8,-8,9,10;9,-9,10,11;10,-10,11,12;11,-11,12,13;12,-12,13,14;13,-13,14,15;14,-14,15,16;15,-15,16,17;16,-16,17,18;17,-17,18,19;18,-18,19,20;19,-19,20,21;20,-20,21,22;21,-21,22,23;22,-22,23,24;23,-23,24,25|7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,0,1,2,3,4,5,6|0|-|24|-|123|1|-128|256|3|4\n";

#define SET(o,n) do { (o).present = 1; (o).value = (n); } while (0)
#define HAS(o,n) assert((o).present == 1 && (o).value == (n))

static gui_record_state controls_state(void)
{
    gui_record_state s;
    gui_record_controls *v;
    memset(&s, 0, sizeof s);
    s.scene = 'C'; v = &s.value.controls;
    v->text.present = 1; v->text.value.length = 5;
    memcpy(v->text.value.data, "Caf\xc3\xa9", 5);
    SET(v->byte_len,5);
    SET(v->caret_byte,5);
    SET(v->anchor_byte,3);
    SET(v->selection_lo_byte,3);
    SET(v->selection_hi_byte,5);
    SET(v->focus,4);
    SET(v->hover,0);
    SET(v->pressed,0);
    SET(v->capture,0);
    SET(v->activation_count,7);
    SET(v->checkbox,1);
    SET(v->slider_q256,6400);
    SET(v->pointer_x_q256,-128);
    SET(v->pointer_y_q256,256);
    SET(v->buttons,0);
    SET(v->mods,0);
    SET(v->caret_visible,1);
    SET(v->blink_enabled,0);
    return s;
}

static gui_record_state document_state(void)
{
    gui_record_state s;
    gui_record_document *v;
    memset(&s, 0, sizeof s); s.scene = 'D'; v = &s.value.document;
    SET(v->offset_x_q256,INT32_MIN); SET(v->offset_y_q256,INT32_MAX);
    v->viewport_rect.present = 1;
    v->viewport_rect.value.x = -1; v->viewport_rect.value.y = 2;
    v->viewport_rect.value.width = 3; v->viewport_rect.value.height = 4;
    SET(v->content_height_q256,500); SET(v->focus,1); SET(v->hover,0);
    SET(v->pointer_x_q256,-6); SET(v->pointer_y_q256,7);
    SET(v->buttons,8); SET(v->mods,9);
    SET(v->first_visible_row,10); SET(v->last_visible_row,119);
    return s;
}

static gui_record_state dense_state(void)
{
    gui_record_state s;
    gui_record_dense *v;
    unsigned i;
    memset(&s, 0, sizeof s); s.scene = 'W'; v = &s.value.dense;
    v->rectangles_present = v->bottom_to_top_present = 1;
    for (i = 0; i < 24; ++i) {
        v->rectangles[i].x = (int32_t)i; v->rectangles[i].y = -(int32_t)i;
        v->rectangles[i].width = (int32_t)i+1; v->rectangles[i].height = (int32_t)i+2;
        v->bottom_to_top[i] = (uint8_t)((i+7)%24);
    }
    SET(v->focus,0); SET(v->pressed,24); SET(v->step,123); SET(v->animating,1);
    SET(v->pointer_x_q256,-128); SET(v->pointer_y_q256,256);
    SET(v->buttons,3); SET(v->mods,4);
    return s;
}

static gui_record sample(gui_record_family family)
{
    gui_record r;
    memset(&r, 0, sizeof r); r.family = family;
    switch (family) {
    case GUI_RECORD_E:
        r.value.e.event_id = 1; r.value.e.kind = 1; r.value.e.disposition = 7;
        SET(r.value.e.post_ns,0); SET(r.value.e.flush_ns,0);
        SET(r.value.e.receipt_ns,0); SET(r.value.e.applied_ns,0);
        SET(r.value.e.generation,0); SET(r.value.e.state_digest,0);
        r.value.e.callback_count = 1;
        SET(r.value.e.changed,0); SET(r.value.e.applied_frontier,0); break;
    case GUI_RECORD_A:
        r.value.a.event_id = 2048; r.value.a.action_index = 31; r.value.a.type = 4;
        r.value.a.receipt_ns = UINT64_MAX;
        SET(r.value.a.payload0,128512); SET(r.value.a.payload1,1);
        r.value.a.mods = UINT32_MAX; r.value.a.flags = UINT32_C(2147483648);
        r.value.a.disposition = 1; r.value.a.raw_receipt_sequence = 8192; break;
    case GUI_RECORD_F:
        r.value.f.frame_id = 8192; r.value.f.generation = 65535; r.value.f.frontier = 2048;
        r.value.f.width = r.value.f.height = 9999; r.value.f.dpr256 = 65535;
        SET(r.value.f.sync_ns,UINT64_MAX);
        SET(r.value.f.record_end_ns,UINT64_MAX);
        SET(r.value.f.present_call_ns,UINT64_MAX);
        SET(r.value.f.present_return_ns,UINT64_MAX);
        SET(r.value.f.present_queue_ns,UINT64_MAX);
        SET(r.value.f.fence_ns,UINT64_MAX);
        SET(r.value.f.wait_begin_ns,UINT64_MAX);
        SET(r.value.f.last_unsignaled_ns,UINT64_MAX);
        SET(r.value.f.complete_ns,UINT64_MAX);
        r.value.f.status = 2; r.value.f.context_matches = 1;
        r.value.f.state_digest = UINT64_MAX;
        SET(r.value.f.optional_gpu_elapsed_ns,UINT64_MAX); r.value.f.gpu_status = 3; break;
    case GUI_RECORD_C:
        r.value.c.checkpoint_id = 1; SET(r.value.c.epoch,0); r.value.c.reason = 2;
        r.value.c.state = controls_state(); break;
    case GUI_RECORD_P:
        r.value.p.kind = 1; r.value.p.planned_begin_ns = 100; r.value.p.planned_end_ns = 200;
        SET(r.value.p.begin_ns,110);
        SET(r.value.p.end_ns,210);
        SET(r.value.p.cpu_begin_read_ns,111);
        SET(r.value.p.cpu_begin_ns,10);
        SET(r.value.p.cpu_end_read_ns,211);
        SET(r.value.p.cpu_end_ns,20);
        SET(r.value.p.ru_begin_read_ns,112);
        SET(r.value.p.ru_end_read_ns,212);
        SET(r.value.p.user_begin_ns,1);
        SET(r.value.p.user_end_ns,2);
        SET(r.value.p.system_begin_ns,3);
        SET(r.value.p.system_end_ns,4);
        SET(r.value.p.minflt_begin,5);
        SET(r.value.p.minflt_end,6);
        SET(r.value.p.majflt_begin,7);
        SET(r.value.p.majflt_end,8);
        SET(r.value.p.nvcsw_begin,9);
        SET(r.value.p.nvcsw_end,10);
        SET(r.value.p.nivcsw_begin,11);
        SET(r.value.p.nivcsw_end,12);
        SET(r.value.p.cycles_begin_read_ns,113);
        SET(r.value.p.cycles_end_read_ns,213);
        SET(r.value.p.cycles_begin_raw,13);
        SET(r.value.p.cycles_end_raw,23);
        SET(r.value.p.cycles_begin_enabled_ns,100);
        SET(r.value.p.cycles_end_enabled_ns,200);
        SET(r.value.p.cycles_begin_running_ns,90);
        SET(r.value.p.cycles_end_running_ns,190);
        SET(r.value.p.instructions_begin_read_ns,114);
        SET(r.value.p.instructions_end_read_ns,214);
        SET(r.value.p.instructions_begin_raw,17);
        SET(r.value.p.instructions_end_raw,27);
        SET(r.value.p.instructions_begin_enabled_ns,300);
        SET(r.value.p.instructions_end_enabled_ns,400);
        SET(r.value.p.instructions_begin_running_ns,290);
        SET(r.value.p.instructions_end_running_ns,390);
        r.value.p.cycles_status = r.value.p.instructions_status = 1;
        r.value.p.perf_scope = r.value.p.exclude_kernel = 1;
        r.value.p.receipt_count = 19;
        r.value.p.event_count = 18;
        r.value.p.primary_count = 17;
        r.value.p.applied_count = 16;
        r.value.p.superseded_count = 15;
        r.value.p.completed_count = 14;
        r.value.p.deadline_miss_count = 13;
        r.value.p.late_post_count = 12;
        r.value.p.frame_count = 11;
        r.value.p.present_count = 10;
        r.value.p.work_count = 9;
        r.value.p.cpu_status = r.value.p.ru_status = 1; break;
    case GUI_RECORD_M:
        r.value.m.key = GUI_RECORD_M_FORMAT; r.value.m.value.number = 12401; break;
    case GUI_RECORD_L:
        r.value.l.sequence = 1; r.value.l.observed_ns = UINT64_MAX;
        r.value.l.severity = 2; r.value.l.code = 4; SET(r.value.l.event_id,0);
        r.value.l.error_number = 22; r.value.l.detail.length = 4;
        memcpy(r.value.l.detail.data, "\x00\x09\x0a\xff", 4); break;
    case GUI_RECORD_V:
        r.value.v.sample_id = 128; r.value.v.edge = 2; r.value.v.sample_ns = UINT64_MAX;
        r.value.v.scope = 3; r.value.v.metric = 1; SET(r.value.v.value,INT64_MIN);
        r.value.v.unit = 1; r.value.v.status = 1; r.value.v.source_id = 99;
        SET(r.value.v.auxiliary,UINT64_MAX); break;
    }
    return r;
}

static void exact(const gui_record *r, const char *expected)
{
    char buffer[4098];
    size_t n = strlen(expected);
    gui_record_result result;
    memset(buffer, 0x5a, sizeof buffer);
    result = gui_record_encode(r, buffer+1, n);
    assert(result.code == GUI_RECORD_OK && result.bytes == n);
    assert(!memcmp(buffer+1, expected, n));
    assert(buffer[0] == 0x5a && buffer[n+1] == 0x5a);
}

static gui_record decoded(gui_record_family family, const char *text)
{
    gui_record r;
    gui_record_result result = gui_record_decode(family, text, strlen(text), &r);
    assert(result.code == GUI_RECORD_OK && result.bytes == strlen(text));
    assert(r.family == family);
    return r;
}

static void rejects(gui_record_family family, const char *text)
{
    gui_record r;
    gui_record_result result = gui_record_decode(family, text, strlen(text), &r);
    assert(result.code != GUI_RECORD_OK && result.bytes == 0);
}

/* Replace a public TSV column, never inspect production implementation helpers. */
static void replace_column(const char *row, unsigned column, const char *value, char *out)
{
    const char *begin = row, *end;
    unsigned i;
    size_t prefix;
    for (i = 0; i < column; ++i) { begin = strchr(begin, '\t'); assert(begin); ++begin; }
    end = begin;
    while (*end && *end != '\t' && *end != '\n') ++end;
    prefix = (size_t)(begin-row);
    memcpy(out, row, prefix); memcpy(out+prefix, value, strlen(value));
    strcpy(out+prefix+strlen(value), end);
}

static void reject_column(gui_record_family family, const char *row, unsigned column, const char *value)
{
    char buffer[8192];
    replace_column(row,column,value,buffer); rejects(family,buffer);
}

static void error_column(gui_record_family family, const char *row, unsigned column,
    const char *value, gui_record_code code)
{
    char b[8192];
    gui_record r;
    gui_record_result result;
    const char *p;
    size_t start;
    unsigned i;
    replace_column(row,column,value,b);
    result = gui_record_decode(family,b,strlen(b),&r);
    p = b;
    for (i = 0; i < column; ++i) { p = strchr(p,'\t'); assert(p); ++p; }
    start = (size_t)(p-b);
    assert(result.code == code && !result.bytes && result.field == column);
    assert(result.offset >= start && result.offset < start+strlen(value));
}

static void valid_encode(const gui_record *r)
{
    char b[4096];
    assert(gui_record_encode(r,b,sizeof b).code == GUI_RECORD_OK);
}

static void bad_encode(const gui_record *r)
{
    char b[4096];
    gui_record_result result = gui_record_encode(r,b,sizeof b);
    assert(result.code != GUI_RECORD_OK && !result.bytes);
}

static void payload_exact(const gui_record_state *s, const char *text)
{
    char b[2048]; size_t n = strlen(text);
    gui_record_result result;
    memset(b,0x5a,sizeof b);
    result = gui_record_state_encode(s,b+1,n);
    assert(result.code == GUI_RECORD_OK && result.bytes == n);
    assert(!memcmp(b+1,text,n) && b[0] == 0x5a && b[n+1] == 0x5a);
    assert(!memchr(b+1,'\t',n) && !memchr(b+1,'\n',n));
}

static void payload_bad(const gui_record_state *s, gui_record_code code)
{
    char b[2048];
    gui_record_result result = gui_record_state_encode(s,b,sizeof b);
    assert(result.code == code && !result.bytes && result.field == UINT_MAX && result.offset < sizeof b);
}

static void field_association_f(void)
{
    static const char text[] =
        "1\t2\t3\t4\t5\t256\t10\t20\t30\t40\t45\t50\t60\t70\t80\t2\t1\t0000000000000009\t90\t3\n";
    gui_record r = sample(GUI_RECORD_F), d = decoded(GUI_RECORD_F,text);
    r.value.f.frame_id = 1; r.value.f.generation = 2; r.value.f.frontier = 3;
    r.value.f.width = 4; r.value.f.height = 5; r.value.f.dpr256 = 256;
    SET(r.value.f.sync_ns,10); SET(r.value.f.record_end_ns,20);
    SET(r.value.f.present_call_ns,30); SET(r.value.f.present_return_ns,40);
    SET(r.value.f.present_queue_ns,45); SET(r.value.f.fence_ns,50);
    SET(r.value.f.wait_begin_ns,60); SET(r.value.f.last_unsignaled_ns,70);
    SET(r.value.f.complete_ns,80); r.value.f.state_digest = 9;
    SET(r.value.f.optional_gpu_elapsed_ns,90);
    exact(&r,text);
    assert(d.value.f.frame_id == 1 && d.value.f.generation == 2 && d.value.f.frontier == 3);
    assert(d.value.f.width == 4 && d.value.f.height == 5 && d.value.f.dpr256 == 256);
    HAS(d.value.f.sync_ns,10); HAS(d.value.f.record_end_ns,20);
    HAS(d.value.f.present_call_ns,30); HAS(d.value.f.present_return_ns,40);
    HAS(d.value.f.present_queue_ns,45); HAS(d.value.f.fence_ns,50);
    HAS(d.value.f.wait_begin_ns,60); HAS(d.value.f.last_unsignaled_ns,70);
    HAS(d.value.f.complete_ns,80); HAS(d.value.f.optional_gpu_elapsed_ns,90);
    assert(d.value.f.status == 2 && d.value.f.context_matches == 1);
    assert(d.value.f.state_digest == 9 && d.value.f.gpu_status == 3);
    r.value.f.present_return_ns.present = 0; r.value.f.status = 3;
    exact(&r,"1\t2\t3\t4\t5\t256\t10\t20\t30\t-\t45\t50\t60\t70\t80\t3\t1\t0000000000000009\t90\t3\n");
    d = decoded(GUI_RECORD_F,"1\t2\t3\t4\t5\t256\t-\t20\t30\t40\t45\t50\t-\t70\t80\t3\t1\t0000000000000009\t90\t3\n");
    assert(!d.value.f.sync_ns.present && !d.value.f.wait_begin_ns.present);
    HAS(d.value.f.record_end_ns,20); HAS(d.value.f.present_return_ns,40);
    HAS(d.value.f.present_queue_ns,45);
    {
        gui_record_o64 *times[9] = {
            &r.value.f.sync_ns, &r.value.f.record_end_ns,
            &r.value.f.present_call_ns, &r.value.f.present_return_ns,
            &r.value.f.present_queue_ns, &r.value.f.fence_ns,
            &r.value.f.wait_begin_ns, &r.value.f.last_unsignaled_ns, &r.value.f.complete_ns
        };
        char expected[512], incomplete[512];
        unsigned i;
        r.value.f.present_return_ns.present = 1;
        replace_column(text,15,"3",incomplete);
        for (i = 0; i < 9; ++i) {
            times[i]->present = 0;
            replace_column(incomplete,6+i,"-",expected);
            exact(&r,expected);
            d = decoded(GUI_RECORD_F,expected);
            times[i]->present = 1;
        }
    }
}

static void field_association_p(void)
{
    gui_record r = sample(GUI_RECORD_P), d = decoded(GUI_RECORD_P,gold[GUI_RECORD_P]);
    exact(&r,gold[GUI_RECORD_P]);
    assert(d.value.p.epoch == 0 && d.value.p.kind == 1);
    assert(d.value.p.planned_begin_ns == 100 && d.value.p.planned_end_ns == 200);
    HAS(d.value.p.begin_ns,110); HAS(d.value.p.end_ns,210);
    HAS(d.value.p.cpu_begin_read_ns,111); HAS(d.value.p.cpu_begin_ns,10);
    HAS(d.value.p.cpu_end_read_ns,211); HAS(d.value.p.cpu_end_ns,20);
    HAS(d.value.p.ru_begin_read_ns,112); HAS(d.value.p.ru_end_read_ns,212);
    HAS(d.value.p.user_begin_ns,1); HAS(d.value.p.user_end_ns,2);
    HAS(d.value.p.system_begin_ns,3); HAS(d.value.p.system_end_ns,4);
    HAS(d.value.p.minflt_begin,5); HAS(d.value.p.minflt_end,6);
    HAS(d.value.p.majflt_begin,7); HAS(d.value.p.majflt_end,8);
    HAS(d.value.p.nvcsw_begin,9); HAS(d.value.p.nvcsw_end,10);
    HAS(d.value.p.nivcsw_begin,11); HAS(d.value.p.nivcsw_end,12);
    HAS(d.value.p.cycles_begin_read_ns,113); HAS(d.value.p.cycles_end_read_ns,213);
    HAS(d.value.p.cycles_begin_raw,13); HAS(d.value.p.cycles_end_raw,23);
    HAS(d.value.p.cycles_begin_enabled_ns,100); HAS(d.value.p.cycles_end_enabled_ns,200);
    HAS(d.value.p.cycles_begin_running_ns,90); HAS(d.value.p.cycles_end_running_ns,190);
    assert(d.value.p.cycles_status == 1 && d.value.p.cycles_errno == 0);
    HAS(d.value.p.instructions_begin_read_ns,114); HAS(d.value.p.instructions_end_read_ns,214);
    HAS(d.value.p.instructions_begin_raw,17); HAS(d.value.p.instructions_end_raw,27);
    HAS(d.value.p.instructions_begin_enabled_ns,300); HAS(d.value.p.instructions_end_enabled_ns,400);
    HAS(d.value.p.instructions_begin_running_ns,290); HAS(d.value.p.instructions_end_running_ns,390);
    assert(d.value.p.instructions_status == 1 && d.value.p.instructions_errno == 0);
    assert(d.value.p.perf_scope == 1 && d.value.p.exclude_kernel == 1 && d.value.p.exclude_hv == 0);
    assert(d.value.p.receipt_count == 19 && d.value.p.event_count == 18);
    assert(d.value.p.primary_count == 17 && d.value.p.applied_count == 16);
    assert(d.value.p.superseded_count == 15 && d.value.p.completed_count == 14);
    assert(d.value.p.deadline_miss_count == 13 && d.value.p.late_post_count == 12);
    assert(d.value.p.frame_count == 11 && d.value.p.present_count == 10 && d.value.p.work_count == 9);
    assert(d.value.p.cpu_status == 1 && d.value.p.ru_status == 1);
    assert(d.value.p.eligibility == 0 && d.value.p.stop_reason == 0);
}

static void golden_e_a_f_c_p_m_l_v(void)
{
    unsigned i;
    gui_record d;
    for (i = 0; i < 8; ++i) {
        gui_record r = sample((gui_record_family)i);
        exact(&r,gold[i]); d = decoded((gui_record_family)i,gold[i]);
    }
    d = decoded(GUI_RECORD_E,gold[0]);
    assert(d.value.e.event_id == 1 && !d.value.e.epoch.present && d.value.e.kind == 1);
    assert(!d.value.e.primary && !d.value.e.scheduled_ns);
    HAS(d.value.e.post_ns,0); HAS(d.value.e.flush_ns,0);
    HAS(d.value.e.receipt_ns,0); HAS(d.value.e.applied_ns,0);
    assert(!d.value.e.frame_id.present && !d.value.e.complete_ns.present);
    assert(d.value.e.disposition == 7); HAS(d.value.e.generation,0);
    HAS(d.value.e.state_digest,0); assert(d.value.e.callback_count == 1);
    assert(!d.value.e.superseded_by.present); HAS(d.value.e.changed,0);
    HAS(d.value.e.applied_frontier,0); assert(d.value.e.stop_reason == 0);
    d = decoded(GUI_RECORD_A,gold[1]);
    assert(d.value.a.event_id == 2048 && d.value.a.action_index == 31 && d.value.a.type == 4);
    assert(d.value.a.receipt_ns == UINT64_MAX);
    HAS(d.value.a.payload0,128512); HAS(d.value.a.payload1,1);
    assert(d.value.a.mods == UINT32_MAX && d.value.a.flags == UINT32_C(2147483648));
    assert(d.value.a.disposition == 1 && d.value.a.raw_receipt_sequence == 8192);
    d = decoded(GUI_RECORD_C,gold[3]);
    assert(d.value.c.checkpoint_id == 1 && d.value.c.event_id == 0 && d.value.c.generation == 0);
    HAS(d.value.c.epoch,0); assert(!d.value.c.frame_id.present);
    assert(!d.value.c.observed_ns && d.value.c.reason == 2 && !d.value.c.state_digest);
    assert(d.value.c.state.scene == 'C' && d.value.c.state.value.controls.text.present);
    assert(d.value.c.state.value.controls.text.value.length == 5);
    assert(!memcmp(d.value.c.state.value.controls.text.value.data,"Caf\xc3\xa9",5));
    HAS(d.value.c.state.value.controls.byte_len,5);
    HAS(d.value.c.state.value.controls.caret_byte,5);
    HAS(d.value.c.state.value.controls.anchor_byte,3);
    HAS(d.value.c.state.value.controls.selection_lo_byte,3);
    HAS(d.value.c.state.value.controls.selection_hi_byte,5);
    HAS(d.value.c.state.value.controls.focus,4); HAS(d.value.c.state.value.controls.hover,0);
    HAS(d.value.c.state.value.controls.pressed,0); HAS(d.value.c.state.value.controls.capture,0);
    HAS(d.value.c.state.value.controls.activation_count,7);
    HAS(d.value.c.state.value.controls.checkbox,1); HAS(d.value.c.state.value.controls.slider_q256,6400);
    HAS(d.value.c.state.value.controls.pointer_x_q256,-128);
    HAS(d.value.c.state.value.controls.pointer_y_q256,256);
    HAS(d.value.c.state.value.controls.buttons,0); HAS(d.value.c.state.value.controls.mods,0);
    HAS(d.value.c.state.value.controls.caret_visible,1); HAS(d.value.c.state.value.controls.blink_enabled,0);
    d = decoded(GUI_RECORD_M,gold[5]);
    assert(d.value.m.key == GUI_RECORD_M_FORMAT && d.value.m.value.number == 12401);
    d = decoded(GUI_RECORD_L,gold[6]);
    assert(d.value.l.sequence == 1 && d.value.l.observed_ns == UINT64_MAX);
    assert(d.value.l.severity == 2 && d.value.l.code == 4 && !d.value.l.epoch.present);
    HAS(d.value.l.event_id,0); assert(!d.value.l.frame_id.present);
    assert(d.value.l.error_number == 22 && d.value.l.detail.length == 4);
    assert(!memcmp(d.value.l.detail.data,"\x00\x09\x0a\xff",4));
    d = decoded(GUI_RECORD_V,gold[7]);
    assert(d.value.v.sample_id == 128 && !d.value.v.epoch.present);
    assert(d.value.v.edge == 2 && d.value.v.sample_ns == UINT64_MAX);
    assert(d.value.v.scope == 3 && d.value.v.metric == 1 && !d.value.v.tid.present);
    HAS(d.value.v.value,INT64_MIN); HAS(d.value.v.auxiliary,UINT64_MAX);
    assert(d.value.v.unit == 1 && d.value.v.status == 1);
    assert(!d.value.v.error_number && d.value.v.source_id == 99);
    field_association_f(); field_association_p();
}

static void integer_limits(void)
{
    static const char *const invalid[] = { "18446744073709551616", "9999999999999999999999999999999999",
        "-1", "+1", "00", "01", "-0", " 1", "1 ", "1e2", "1z" };
    static const char *const signed_bad[] = { "-9223372036854775809", "9223372036854775808",
        "+1", "00", "01", "-0", "-01", " 0", "1e2" };
    unsigned i;
    gui_record r = sample(GUI_RECORD_V), d;
    char text[8192];
    SET(r.value.v.value,INT64_MAX); valid_encode(&r);
    replace_column(gold[7],7,"9223372036854775807",text);
    d = decoded(GUI_RECORD_V,text); HAS(d.value.v.value,INT64_MAX);
    replace_column(gold[7],7,"0",text); d = decoded(GUI_RECORD_V,text); HAS(d.value.v.value,0);
    for (i = 0; i < sizeof invalid/sizeof invalid[0]; ++i)
        error_column(GUI_RECORD_V,gold[7],3,invalid[i],i < 2 ? GUI_RECORD_RANGE : GUI_RECORD_SYNTAX);
    for (i = 0; i < sizeof signed_bad/sizeof signed_bad[0]; ++i)
        error_column(GUI_RECORD_V,gold[7],7,signed_bad[i],i < 2 ? GUI_RECORD_RANGE : GUI_RECORD_SYNTAX);
    error_column(GUI_RECORD_A,gold[1],6,"4294967296",GUI_RECORD_RANGE);
    error_column(GUI_RECORD_A,gold[1],4,"2147483648",GUI_RECORD_RANGE);
    error_column(GUI_RECORD_A,gold[1],4,"-2147483649",GUI_RECORD_RANGE);
    r = sample(GUI_RECORD_A); r.value.a.type = 5;
    SET(r.value.a.payload0,INT32_MIN); SET(r.value.a.payload1,INT32_MAX);
    exact(&r,"2048\t31\t05\t18446744073709551615\t-2147483648\t2147483647\t4294967295\t2147483648\t1\t8192\n");
    d = decoded(GUI_RECORD_A,"2048\t31\t05\t18446744073709551615\t-2147483648\t2147483647\t4294967295\t2147483648\t1\t8192\n");
    HAS(d.value.a.payload0,INT32_MIN); HAS(d.value.a.payload1,INT32_MAX);
}

static void literal_code_widths(void)
{
    gui_record r = sample(GUI_RECORD_E);
    char text[8192];
    unsigned i;
    for (i = 1; i <= 14; ++i) {
        r.value.e.kind = (uint8_t)i;
        if (i == 7) r.value.e.flush_ns.present = 0;
        valid_encode(&r);
    }
    r.value.e.stop_reason = 11; valid_encode(&r);
    reject_column(GUI_RECORD_E,gold[0],2,"1");
    reject_column(GUI_RECORD_E,gold[0],2,"001");
    reject_column(GUI_RECORD_E,gold[0],2,"00");
    reject_column(GUI_RECORD_E,gold[0],2,"15");
    reject_column(GUI_RECORD_E,gold[0],18,"0");
    reject_column(GUI_RECORD_E,gold[0],18,"000");
    reject_column(GUI_RECORD_E,gold[0],18,"12");
    reject_column(GUI_RECORD_A,gold[1],2,"4");
    reject_column(GUI_RECORD_A,gold[1],2,"17");
    replace_column(gold[1],2,"16",text); (void)decoded(GUI_RECORD_A,text);
    reject_column(GUI_RECORD_C,gold[3],7,"2");
    reject_column(GUI_RECORD_C,gold[3],7,"08");
    reject_column(GUI_RECORD_L,gold[6],3,"4");
    reject_column(GUI_RECORD_V,gold[7],5,"1");
    reject_column(GUI_RECORD_V,gold[7],5,"09");
    replace_column(gold[7],5,"08",text); (void)decoded(GUI_RECORD_V,text);
    reject_column(GUI_RECORD_M,gold[5],1,"012401");
}

static void presence_zero_empty(void)
{
    gui_record r = sample(GUI_RECORD_E), d;
    gui_record_state s;
    r.value.e.epoch.present = 0; r.value.e.epoch.value = 255;
    r.value.e.frame_id.value = 65535;
    r.value.e.complete_ns.value = UINT64_MAX;
    r.value.e.superseded_by.value = 65535;
    exact(&r,gold[0]);
    r = sample(GUI_RECORD_V); r.value.v.status = 0;
    r.value.v.value.present = 0; r.value.v.value.value = INT64_MIN;
    exact(&r,"128\t-\t2\t18446744073709551615\t3\t01\t-\t-\t1\t0\t0\t99\t18446744073709551615\n");
    SET(r.value.v.value,0);
    exact(&r,"128\t-\t2\t18446744073709551615\t3\t01\t-\t0\t1\t0\t0\t99\t18446744073709551615\n");
    memset(&s,0xff,sizeof s); s.scene = 'C';
    memset(&s.value.controls,0,sizeof s.value.controls);
    s.value.controls.text.value.length = 65535;
    s.value.controls.focus.value = 255;
    payload_exact(&s,"-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-");
    s.value.controls.text.present = 1; s.value.controls.text.value.length = 0;
    payload_exact(&s,"x|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-");
    memset(&s.value,0xff,sizeof s.value); s.scene = 'W';
    s.value.dense.rectangles_present = 0; s.value.dense.bottom_to_top_present = 0;
    s.value.dense.focus.present = s.value.dense.hover.present = 0;
    s.value.dense.pressed.present = s.value.dense.capture.present = 0;
    s.value.dense.step.present = s.value.dense.animating.present = 0;
    s.value.dense.pointer_x_q256.present = s.value.dense.pointer_y_q256.present = 0;
    s.value.dense.buttons.present = s.value.dense.mods.present = 0;
    payload_exact(&s,"-|-|-|-|-|-|-|-|-|-|-|-");
    SET(s.value.dense.focus,0);
    payload_exact(&s,"-|-|0|-|-|-|-|-|-|-|-|-");
    d = decoded(GUI_RECORD_C,"1\t-\t0\t0\t-\t0\tW\t02\t0000000000000000\t-|-|0|-|-|-|-|-|-|-|-|-\n");
    HAS(d.value.c.state.value.dense.focus,0);
    assert(!d.value.c.state.value.dense.hover.present);
    s = document_state();
    s.value.document.viewport_rect.present = 0;
    s.value.document.viewport_rect.value.x = INT32_MIN;
    s.value.document.viewport_rect.value.y = INT32_MAX;
    s.value.document.viewport_rect.value.width = INT32_MIN;
    s.value.document.viewport_rect.value.height = INT32_MAX;
    payload_exact(&s,"-2147483648|2147483647|-|500|1|0|-|-6|7|8|9|10|119");
}

static void row_framing(void)
{
    unsigned i;
    char b[8192];
    gui_record r;
    for (i = 0; i < 8; ++i) {
        size_t n = strlen(gold[i]), first = (size_t)(strchr(gold[i],'\t')-gold[i]);
        rejects((gui_record_family)i,""); rejects((gui_record_family)i,"\n");
        rejects((gui_record_family)i,"#comment\n"); rejects((gui_record_family)i,"header\tvalue\n");
        strcpy(b,gold[i]); b[n-1] = 0; rejects((gui_record_family)i,b);
        strcpy(b,gold[i]); strcat(b,"\n"); rejects((gui_record_family)i,b);
        strcpy(b,gold[i]); strcat(b,gold[i]); rejects((gui_record_family)i,b);
        strcpy(b,gold[i]); b[n-1] = '\r'; b[n] = '\n'; b[n+1] = 0; rejects((gui_record_family)i,b);
        strcpy(b,gold[i]); b[first] = 0; rejects((gui_record_family)i,b);
        strcpy(b,gold[i]); memmove(b+first+1,b+first,strlen(b+first)+1); b[first] = '\t';
        rejects((gui_record_family)i,b);
        strcpy(b,gold[i]); b[n-1] = '\t'; b[n] = '\n'; b[n+1] = 0; rejects((gui_record_family)i,b);
        strcpy(b,gold[i]); b[first+1] = '\t'; rejects((gui_record_family)i,b);
        strcpy(b,"\xef\xbb\xbf"); strcat(b,gold[i]); rejects((gui_record_family)i,b);
        strcpy(b,gold[i]); b[0] = 0;
        assert(gui_record_decode((gui_record_family)i,b,n,&r).code != GUI_RECORD_OK);
        assert(gui_record_decode((gui_record_family)i,gold[i],n/2,&r).code != GUI_RECORD_OK);
        rejects((gui_record_family)i,gold[i]+first+1);
    }
}

static void hex_domains(void)
{
    static const char zero32[] = "00000000000000000000000000000000";
    static const char ff64[] = "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff";
    gui_record r = sample(GUI_RECORD_M), d;
    char b[256], x[164];
    unsigned i;
    r.value.m.key = GUI_RECORD_M_RUN_ID;
    memset(r.value.m.value.h32,0,16);
    exact(&r,"run_id\t00000000000000000000000000000000\n");
    d = decoded(GUI_RECORD_M,"run_id\t00000000000000000000000000000000\n");
    for (i = 0; i < 16; ++i) assert(!d.value.m.value.h32[i]);
    r.value.m.key = GUI_RECORD_M_SOURCE_SHA256; memset(r.value.m.value.h64,255,32);
    exact(&r,"source_sha256\tffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\n");
    d = decoded(GUI_RECORD_M,"source_sha256\tffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\n");
    for (i = 0; i < 32; ++i) assert(d.value.m.value.h64[i] == 255);
    r.value.m.key = GUI_RECORD_M_EGL_DISPLAY; r.value.m.value.h16 = 0;
    exact(&r,"egl_display\t0000000000000000\n");
    r.value.m.value.h16 = UINT64_MAX; exact(&r,"egl_display\tffffffffffffffff\n");
    reject_column(GUI_RECORD_M,"run_id\t00000000000000000000000000000000\n",1,zero32+1);
    reject_column(GUI_RECORD_M,"source_sha256\tffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\n",1,ff64+1);
    reject_column(GUI_RECORD_E,gold[0],13,"000000000000000");
    reject_column(GUI_RECORD_E,gold[0],13,"00000000000000000");
    reject_column(GUI_RECORD_E,gold[0],13,"FFFFFFFFFFFFFFFF");
    reject_column(GUI_RECORD_E,gold[0],13,"000000000000000g");
    rejects(GUI_RECORD_M,"run_id\tFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF\n");
    rejects(GUI_RECORD_M,"source_sha256\tFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF\n");
    reject_column(GUI_RECORD_L,gold[6],8,"X00");
    reject_column(GUI_RECORD_L,gold[6],8,"x0");
    reject_column(GUI_RECORD_L,gold[6],8,"xGG");
    reject_column(GUI_RECORD_L,gold[6],8,"00");
    x[0] = 'x'; memset(x+1,'0',162); x[163] = 0;
    reject_column(GUI_RECORD_L,gold[6],8,x);
    strcpy(b,"1\t0\t0\t00\t-\t-\t-\t0\tx\n");
    d = decoded(GUI_RECORD_L,b); assert(!d.value.l.detail.length);
}

static void utf8(void)
{
    static const unsigned char valid[] = { 'A',0xc2,0xa2,0xe2,0x82,0xac,0xf0,0x9f,0x98,0x80,0xf4,0x8f,0xbf,0xbf };
    static const unsigned char bad[][4] = {
        {0xc0,0x80,0,0}, {0x80,0,0,0}, {0xe2,0x82,0,0}, {0xed,0xa0,0x80,0},
        {0xf4,0x90,0x80,0x80}, {0xf5,0x80,0x80,0x80}, {0xff,0,0,0}, {0xe0,0x80,0x80,0}
    };
    static const unsigned lengths[] = {2,1,2,3,4,4,1,3};
    gui_record_state s;
    unsigned i;
    memset(&s,0,sizeof s); s.scene = 'C'; s.value.controls.text.present = 1;
    memcpy(s.value.controls.text.value.data,valid,sizeof valid);
    s.value.controls.text.value.length = sizeof valid;
    payload_exact(&s,"x41c2a2e282acf09f9880f48fbfbf|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-");
    for (i = 0; i < sizeof lengths/sizeof lengths[0]; ++i) {
        memcpy(s.value.controls.text.value.data,bad[i],lengths[i]);
        s.value.controls.text.value.length = (uint16_t)lengths[i];
        payload_bad(&s,GUI_RECORD_UTF8);
    }
    for (i = 0xf5; i <= 0xff; ++i) {
        s.value.controls.text.value.data[0] = (unsigned char)i;
        s.value.controls.text.value.length = 1; payload_bad(&s,GUI_RECORD_UTF8);
    }
    reject_column(GUI_RECORD_C,gold[3],9,"xc080|2|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-");
}

static void controls_byte_indices(void)
{
    gui_record_state s = controls_state();
    gui_record r = sample(GUI_RECORD_C);
    payload_exact(&s,controls_payload);
    SET(s.value.controls.caret_byte,4); payload_bad(&s,GUI_RECORD_CONDITION);
    s = controls_state(); SET(s.value.controls.anchor_byte,4); payload_bad(&s,GUI_RECORD_CONDITION);
    s = controls_state(); SET(s.value.controls.selection_lo_byte,4); payload_bad(&s,GUI_RECORD_CONDITION);
    s = controls_state(); SET(s.value.controls.selection_hi_byte,4); payload_bad(&s,GUI_RECORD_CONDITION);
    s = controls_state(); SET(s.value.controls.caret_byte,6); payload_bad(&s,GUI_RECORD_CONDITION);
    s = controls_state(); SET(s.value.controls.byte_len,4); payload_bad(&s,GUI_RECORD_CONDITION);
    s = controls_state(); SET(s.value.controls.selection_lo_byte,5);
    SET(s.value.controls.selection_hi_byte,3); payload_bad(&s,GUI_RECORD_CONDITION);
    r.value.c.state.value.controls.focus.value = 0;
    exact(&r,"1\t0\t0\t0\t-\t0\tC\t02\t0000000000000000\tx436166c3a9|5|5|3|3|5|0|0|0|0|7|1|6400|-128|256|0|0|1|0\n");
}

static void q256_and_dpr(void)
{
    gui_record_state s;
    gui_record r = sample(GUI_RECORD_F);
    gui_record_oi32 *positions[3];
    int32_t *members[4];
    unsigned i, j;
    char b[2048];
    r.value.f.dpr256 = 1; valid_encode(&r);
    r.value.f.dpr256 = 65535; valid_encode(&r);
    r.value.f.dpr256 = 0; bad_encode(&r);
    s = controls_state();
    positions[0] = &s.value.controls.pointer_x_q256;
    positions[1] = &s.value.controls.pointer_y_q256;
    for (i = 0; i < 2; ++i) {
        SET(*positions[i],-8388608); assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
        SET(*positions[i],8388608); assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
        SET(*positions[i],8388609); payload_bad(&s,GUI_RECORD_RANGE);
        SET(*positions[i],-8388609); payload_bad(&s,GUI_RECORD_RANGE);
        SET(*positions[i],0);
    }
    s = document_state();
    positions[0] = &s.value.document.content_height_q256;
    positions[1] = &s.value.document.pointer_x_q256;
    positions[2] = &s.value.document.pointer_y_q256;
    for (i = 0; i < 3; ++i) {
        SET(*positions[i],-8388608); assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
        SET(*positions[i],8388608); assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
        SET(*positions[i],8388609); payload_bad(&s,GUI_RECORD_RANGE);
        SET(*positions[i],-8388609); payload_bad(&s,GUI_RECORD_RANGE);
        SET(*positions[i],0);
    }
    members[0] = &s.value.document.viewport_rect.value.x;
    members[1] = &s.value.document.viewport_rect.value.y;
    members[2] = &s.value.document.viewport_rect.value.width;
    members[3] = &s.value.document.viewport_rect.value.height;
    for (i = 0; i < 4; ++i) {
        *members[i] = -8388608; assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
        *members[i] = 8388608; assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
        *members[i] = -8388609; payload_bad(&s,GUI_RECORD_RANGE);
        *members[i] = 8388609; payload_bad(&s,GUI_RECORD_RANGE); *members[i] = 0;
    }
    SET(s.value.document.offset_x_q256,INT32_MIN);
    SET(s.value.document.offset_y_q256,INT32_MAX);
    assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
    s = dense_state();
    for (j = 0; j < 24; ++j) {
        members[0] = &s.value.dense.rectangles[j].x; members[1] = &s.value.dense.rectangles[j].y;
        members[2] = &s.value.dense.rectangles[j].width; members[3] = &s.value.dense.rectangles[j].height;
        for (i = 0; i < 4; ++i) {
            *members[i] = -8388608; assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
            *members[i] = 8388608; assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
            *members[i] = -8388609; payload_bad(&s,GUI_RECORD_RANGE);
            *members[i] = 8388609; payload_bad(&s,GUI_RECORD_RANGE); *members[i] = 0;
        }
    }
    positions[0] = &s.value.dense.pointer_x_q256; positions[1] = &s.value.dense.pointer_y_q256;
    for (i = 0; i < 2; ++i) {
        SET(*positions[i],-8388608); assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
        SET(*positions[i],8388608); assert(gui_record_state_encode(&s,b,sizeof b).code == GUI_RECORD_OK);
        SET(*positions[i],-8388609); payload_bad(&s,GUI_RECORD_RANGE);
        SET(*positions[i],8388609); payload_bad(&s,GUI_RECORD_RANGE); SET(*positions[i],0);
    }
}

static void a_payload_domains(void)
{
    gui_record r = sample(GUI_RECORD_A), d;
    unsigned i;
    static const int32_t scalars[] = {0,0xd7ff,0xe000,0x10ffff};
    static const int32_t not_scalars[] = {-1,0xd800,0xdfff,0x110000};
    for (i = 0; i < sizeof scalars/sizeof scalars[0]; ++i) {
        SET(r.value.a.payload0,scalars[i]); valid_encode(&r);
    }
    for (i = 0; i < sizeof not_scalars/sizeof not_scalars[0]; ++i) {
        SET(r.value.a.payload0,not_scalars[i]); bad_encode(&r);
    }
    r = sample(GUI_RECORD_A);
    for (i = 2; i <= 4; ++i) {
        r.value.a.type = (uint8_t)i;
        SET(r.value.a.payload0,0); SET(r.value.a.payload1,0); valid_encode(&r);
        SET(r.value.a.payload1,1); valid_encode(&r);
        SET(r.value.a.payload1,2); bad_encode(&r);
        SET(r.value.a.payload1,-1); bad_encode(&r);
    }
    for (i = 1; i <= 7; i += (i == 1 ? 5 : 1)) {
        r.value.a.type = (uint8_t)i;
        SET(r.value.a.payload0,-8388608); SET(r.value.a.payload1,8388608); valid_encode(&r);
        SET(r.value.a.payload0,-8388609); bad_encode(&r);
        SET(r.value.a.payload0,0); SET(r.value.a.payload1,8388609); bad_encode(&r);
    }
    for (i = 8; i <= 10; ++i) {
        r.value.a.type = (uint8_t)i;
        r.value.a.payload0.present = r.value.a.payload1.present = 0; valid_encode(&r);
        SET(r.value.a.payload0,0); bad_encode(&r);
        r.value.a.payload0.present = 0; SET(r.value.a.payload1,0); bad_encode(&r);
    }
    r = sample(GUI_RECORD_A); r.value.a.disposition = 4; valid_encode(&r);
    r.value.a.event_id = 0; r.value.a.action_index = 0; valid_encode(&r);
    r.value.a.disposition = 0; bad_encode(&r);
    r.value.a.disposition = 1; bad_encode(&r);
    r.value.a.disposition = 2; valid_encode(&r);
    r.value.a.disposition = 3; valid_encode(&r);
    r.value.a.action_index = 1; bad_encode(&r);
    r.value.a.action_index = 0; r.value.a.event_id = 1; bad_encode(&r);
    d = decoded(GUI_RECORD_A,"1\t1\t05\t0\t-1\t-2147483648\t4294967295\t0\t0\t1\n");
    HAS(d.value.a.payload0,-1); HAS(d.value.a.payload1,INT32_MIN);
    assert(d.value.a.mods == UINT32_MAX);
}

static void e_conditions(void)
{
    gui_record r = sample(GUI_RECORD_E);
    valid_encode(&r);
    r.value.e.primary = 1; bad_encode(&r);
    r.value.e.disposition = 5; bad_encode(&r);
    SET(r.value.e.superseded_by,2); SET(r.value.e.frame_id,1);
    SET(r.value.e.complete_ns,0); valid_encode(&r);
    r.value.e.primary = 0; bad_encode(&r);
    r.value.e.primary = 1; r.value.e.disposition = 4; valid_encode(&r);
    r.value.e.frame_id.present = 0; bad_encode(&r); SET(r.value.e.frame_id,1);
    r.value.e.complete_ns.present = 0; bad_encode(&r); SET(r.value.e.complete_ns,0);
    r.value.e.generation.present = 0; bad_encode(&r); SET(r.value.e.generation,0);
    r.value.e.state_digest.present = 0; bad_encode(&r); SET(r.value.e.state_digest,0);
    r.value.e.applied_ns.present = 0; bad_encode(&r);
    r = sample(GUI_RECORD_E); r.value.e.kind = 7; bad_encode(&r);
    r.value.e.flush_ns.present = 0; valid_encode(&r);
    r.value.e.post_ns.present = 0; bad_encode(&r);
    r.value.e.disposition = 6; valid_encode(&r);
    r.value.e.disposition = 0; valid_encode(&r);
    r = sample(GUI_RECORD_E); r.value.e.disposition = 3; bad_encode(&r);
    r.value.e.primary = 1; valid_encode(&r);
    SET(r.value.e.complete_ns,0); bad_encode(&r);
}

static void f_conditions(void)
{
    gui_record r = sample(GUI_RECORD_F);
    unsigned i;
    gui_record_o64 *required[5];
    r.value.f.present_call_ns.present = r.value.f.present_return_ns.present = 0;
    r.value.f.last_unsignaled_ns.present = 0; valid_encode(&r);
    r.value.f.present_queue_ns.present = 0; valid_encode(&r);
    required[0] = &r.value.f.sync_ns; required[1] = &r.value.f.record_end_ns;
    required[2] = &r.value.f.fence_ns; required[3] = &r.value.f.wait_begin_ns;
    required[4] = &r.value.f.complete_ns;
    for (i = 0; i < 5; ++i) {
        required[i]->present = 0; bad_encode(&r);
        SET(*required[i],0);
    }
    valid_encode(&r);
    r.value.f.context_matches = 0; bad_encode(&r); r.value.f.context_matches = 1;
    SET(r.value.f.sync_ns,1); bad_encode(&r); SET(r.value.f.sync_ns,0);
    SET(r.value.f.record_end_ns,1); bad_encode(&r); SET(r.value.f.record_end_ns,0);
    SET(r.value.f.fence_ns,1); bad_encode(&r); SET(r.value.f.fence_ns,0);
    SET(r.value.f.wait_begin_ns,1); bad_encode(&r); SET(r.value.f.wait_begin_ns,0);
    SET(r.value.f.last_unsignaled_ns,1); bad_encode(&r); r.value.f.last_unsignaled_ns.present = 0;
    SET(r.value.f.present_call_ns,0); bad_encode(&r);
    SET(r.value.f.present_return_ns,0); valid_encode(&r);
    SET(r.value.f.present_call_ns,1); bad_encode(&r); SET(r.value.f.present_call_ns,0);
    SET(r.value.f.present_return_ns,1); bad_encode(&r);
    r.value.f.status = 3; valid_encode(&r);
    r.value.f.present_call_ns.present = 0; valid_encode(&r);
    r.value.f.gpu_status = 0; bad_encode(&r);
    r.value.f.optional_gpu_elapsed_ns.present = 0; valid_encode(&r);
    r.value.f.gpu_status = 1; valid_encode(&r);
    r.value.f.gpu_status = 2; valid_encode(&r);
    r.value.f.gpu_status = 4; valid_encode(&r);
    SET(r.value.f.optional_gpu_elapsed_ns,7); valid_encode(&r);
    r.value.f.gpu_status = 3; valid_encode(&r);
    r.value.f.optional_gpu_elapsed_ns.present = 0; bad_encode(&r);
}

static void checkpoint_variant_shape(void)
{
    gui_record r = sample(GUI_RECORD_C);
    static const char *const bad_controls[] = {
        "-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-",
        "-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-",
        "-,-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-",
        "x;0|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-"
    };
    unsigned i;
    for (i = 0; i < sizeof bad_controls/sizeof bad_controls[0]; ++i)
        reject_column(GUI_RECORD_C,gold[3],9,bad_controls[i]);
    reject_column(GUI_RECORD_C,document_row,9,"-|-|-|-|-|-|-|-|-|-|-|-");
    reject_column(GUI_RECORD_C,document_row,9,"-|-|-|-|-|-|-|-|-|-|-|-|-|-");
    reject_column(GUI_RECORD_C,dense_row,9,"-|-|-|-|-|-|-|-|-|-|-");
    reject_column(GUI_RECORD_C,dense_row,9,"-|-|-|-|-|-|-|-|-|-|-|-|-");
    reject_column(GUI_RECORD_C,gold[3],6,"X");
    reject_column(GUI_RECORD_C,gold[3],6,"CC");
    r.value.c.reason = 7; bad_encode(&r);
    SET(r.value.c.frame_id,1); valid_encode(&r);
    r.value.c.reason = 3; valid_encode(&r);
    r.value.c.frame_id.present = 0; bad_encode(&r);
    r.value.c.reason = 4; bad_encode(&r);
    r.value.c.reason = 2; valid_encode(&r);
}

static void metadata_chunk_boundary(void)
{
    gui_record r = sample(GUI_RECORD_M), d;
    r.value.m.key = GUI_RECORD_M_GL_RENDERER_0;
    r.value.m.value.chunk.length = 40;
    memset(r.value.m.value.chunk.data,'a',39); r.value.m.value.chunk.data[39] = 0xc3;
    exact(&r,"gl_renderer.0\tx616161616161616161616161616161616161616161616161616161616161616161616161616161c3\n");
    d = decoded(GUI_RECORD_M,"gl_renderer.0\tx616161616161616161616161616161616161616161616161616161616161616161616161616161c3\n");
    assert(d.value.m.value.chunk.length == 40 && d.value.m.value.chunk.data[39] == 0xc3);
    r.value.m.key = GUI_RECORD_M_GL_RENDERER_1;
    r.value.m.value.chunk.length = 1; r.value.m.value.chunk.data[0] = 0xa9;
    exact(&r,"gl_renderer.1\txa9\n");
    d = decoded(GUI_RECORD_M,"gl_renderer.1\txa9\n");
    assert(d.value.m.value.chunk.length == 1 && d.value.m.value.chunk.data[0] == 0xa9);
}

static void accounting_presence_status(void)
{
    gui_record r = sample(GUI_RECORD_P), d;
    r.value.p.cycles_status = 5; valid_encode(&r);
    r.value.p.cycles_begin_raw.present = 0; bad_encode(&r);
    r.value.p.cycles_status = 0; valid_encode(&r);
    r.value.p.cycles_status = 3; SET(r.value.p.cycles_begin_raw,0); valid_encode(&r);
    r.value.p.instructions_status = 2; r.value.p.instructions_end_raw.present = 0; valid_encode(&r);
    r.value.p.instructions_status = 1; bad_encode(&r);
    r.value.p.instructions_status = 5; bad_encode(&r);
    SET(r.value.p.instructions_end_raw,0); valid_encode(&r);
    r.value.p.cpu_begin_ns.present = 0; bad_encode(&r);
    r.value.p.cpu_status = 2; bad_encode(&r);
    r.value.p.eligibility = 2; valid_encode(&r);
    r.value.p.ru_end_read_ns.present = 0; bad_encode(&r);
    r.value.p.ru_status = 2; valid_encode(&r);
    r.value.p.cpu_status = r.value.p.ru_status = 0; valid_encode(&r);
    r.value.p.cpu_status = 5; bad_encode(&r);
    r.value.p.cpu_status = 2; r.value.p.ru_status = 5; bad_encode(&r);
    d = decoded(GUI_RECORD_P,
        "0\t1\t100\t200\t110\t210\t111\t10\t211\t20\t112\t212\t1\t2\t3\t4\t5\t6\t7\t8\t9\t10\t11\t12\t113\t213\t0\t23\t100\t200\t90\t190\t3\t0\t114\t214\t17\t27\t300\t400\t290\t390\t1\t0\t1\t1\t0\t19\t18\t17\t16\t15\t14\t13\t12\t11\t10\t9\t1\t1\t0\t00\n");
    HAS(d.value.p.cycles_begin_raw,0); assert(d.value.p.cycles_status == 3);
}

static void environment_and_error_domains(void)
{
    gui_record r = sample(GUI_RECORD_V), d;
    char text[8192];
    SET(r.value.v.value,INT64_MAX); r.value.v.source_id = 1; valid_encode(&r);
    r.value.v.source_id = 0; bad_encode(&r); r.value.v.source_id = 100; bad_encode(&r);
    r.value.v.source_id = 99; r.value.v.sample_id = 0; bad_encode(&r);
    r.value.v.sample_id = 129; bad_encode(&r); r.value.v.sample_id = 128;
    r.value.v.value.present = 0; bad_encode(&r);
    r.value.v.status = 0; valid_encode(&r); SET(r.value.v.value,0); valid_encode(&r);
    r.value.v.status = 3; SET(r.value.v.auxiliary,42);
    exact(&r,"128\t-\t2\t18446744073709551615\t3\t01\t-\t0\t1\t3\t0\t99\t42\n");
    d = decoded(GUI_RECORD_V,"128\t-\t2\t18446744073709551615\t3\t01\t-\t0\t1\t3\t0\t99\t42\n");
    HAS(d.value.v.value,0); HAS(d.value.v.auxiliary,42);
    r.value.v.status = 2; valid_encode(&r);
    r.value.v.error_number = 2147483647; valid_encode(&r);
    r.value.v.error_number = UINT32_C(2147483648); bad_encode(&r);
    reject_column(GUI_RECORD_V,gold[7],10,"2147483648");
    replace_column(gold[7],10,"2147483647",text); (void)decoded(GUI_RECORD_V,text);
    r = sample(GUI_RECORD_L); r.value.l.sequence = 64; valid_encode(&r);
    r.value.l.sequence = 65; bad_encode(&r); r.value.l.sequence = 0; bad_encode(&r);
    r.value.l.sequence = 64; r.value.l.error_number = 2147483647;
    r.value.l.detail.length = 80; memset(r.value.l.detail.data,0xff,80); valid_encode(&r);
    r.value.l.detail.length = 81; bad_encode(&r);
    r.value.l.detail.length = 80; r.value.l.error_number = UINT32_C(2147483648); bad_encode(&r);
    reject_column(GUI_RECORD_L,gold[6],7,"2147483648");
}

static void buffer_contract(void)
{
    unsigned i;
    char b[4098];
    gui_record_result result;
    for (i = 0; i < 8; ++i) {
        gui_record r = sample((gui_record_family)i);
        size_t n = strlen(gold[i]);
        exact(&r,gold[i]);
        memset(b,0x5a,sizeof b);
        result = gui_record_encode(&r,b+1,n-1);
        assert(result.code == GUI_RECORD_BUFFER && !result.bytes && result.offset == n-1);
        assert(b[0] == 0x5a && b[n] == 0x5a);
        memset(b,0x5a,sizeof b);
        result = gui_record_encode(&r,b+1,0);
        assert(result.code == GUI_RECORD_BUFFER && !result.bytes && !result.offset);
        assert(b[0] == 0x5a && b[1] == 0x5a);
    }
    assert(gui_record_encode(NULL,b,sizeof b).code == GUI_RECORD_ARGUMENT);
    {
        gui_record r = sample(GUI_RECORD_E);
        assert(gui_record_encode(&r,NULL,0).code == GUI_RECORD_ARGUMENT);
    }
    assert(gui_record_decode(GUI_RECORD_E,NULL,0,NULL).code == GUI_RECORD_ARGUMENT);
}

static void state_payload_goldens(void)
{
    gui_record_state states[3];
    const char *payloads[3] = { controls_payload, document_payload, dense_payload };
    const char *rows[3] = { gold[3], document_row, dense_row };
    unsigned i, j;
    states[0] = controls_state(); states[1] = document_state(); states[2] = dense_state();
    for (i = 0; i < 3; ++i) {
        const char *column = rows[i];
        gui_record r = sample(GUI_RECORD_C), d = decoded(GUI_RECORD_C,rows[i]);
        for (j = 0; j < 9; ++j) { column = strchr(column,'\t'); assert(column); ++column; }
        assert(strlen(column) == strlen(payloads[i])+1);
        assert(!memcmp(column,payloads[i],strlen(payloads[i])) && column[strlen(payloads[i])] == '\n');
        payload_exact(&states[i],payloads[i]);
        payload_exact(&d.value.c.state,payloads[i]);
        r.value.c.state = states[i];
        r.value.c.checkpoint_id = 99; SET(r.value.c.epoch,4); r.value.c.event_id = 2048;
        r.value.c.generation = 65535; SET(r.value.c.frame_id,8192);
        r.value.c.observed_ns = UINT64_MAX; r.value.c.reason = 7; r.value.c.state_digest = UINT64_MAX;
        payload_exact(&r.value.c.state,payloads[i]);
    }
    {
        gui_record r = sample(GUI_RECORD_C), d = decoded(GUI_RECORD_C,document_row);
        r.value.c.checkpoint_id = 2; r.value.c.epoch.present = 0; r.value.c.event_id = 1;
        r.value.c.generation = 2; SET(r.value.c.frame_id,3); r.value.c.observed_ns = 4;
        r.value.c.reason = 7; r.value.c.state_digest = 5; r.value.c.state = document_state();
        exact(&r,document_row);
        HAS(d.value.c.state.value.document.offset_x_q256,INT32_MIN);
        HAS(d.value.c.state.value.document.offset_y_q256,INT32_MAX);
        assert(d.value.c.state.value.document.viewport_rect.present);
        assert(d.value.c.state.value.document.viewport_rect.value.x == -1);
        assert(d.value.c.state.value.document.viewport_rect.value.y == 2);
        assert(d.value.c.state.value.document.viewport_rect.value.width == 3);
        assert(d.value.c.state.value.document.viewport_rect.value.height == 4);
        HAS(d.value.c.state.value.document.content_height_q256,500);
        HAS(d.value.c.state.value.document.focus,1); HAS(d.value.c.state.value.document.hover,0);
        assert(!d.value.c.state.value.document.capture.present);
        HAS(d.value.c.state.value.document.pointer_x_q256,-6);
        HAS(d.value.c.state.value.document.pointer_y_q256,7);
        HAS(d.value.c.state.value.document.buttons,8); HAS(d.value.c.state.value.document.mods,9);
        HAS(d.value.c.state.value.document.first_visible_row,10);
        HAS(d.value.c.state.value.document.last_visible_row,119);
        d = decoded(GUI_RECORD_C,dense_row);
        r.value.c.checkpoint_id = 3; SET(r.value.c.epoch,4); r.value.c.event_id = 5;
        r.value.c.generation = 6; SET(r.value.c.frame_id,7); r.value.c.observed_ns = 8;
        r.value.c.reason = 3; r.value.c.state_digest = 9; r.value.c.state = dense_state();
        exact(&r,dense_row);
        assert(d.value.c.state.value.dense.rectangles_present && d.value.c.state.value.dense.bottom_to_top_present);
        for (j = 0; j < 24; ++j) {
            const gui_record_qrect *q = &d.value.c.state.value.dense.rectangles[j];
            assert(q->x == (int32_t)j && q->y == -(int32_t)j);
            assert(q->width == (int32_t)j+1 && q->height == (int32_t)j+2);
            assert(d.value.c.state.value.dense.bottom_to_top[j] == (j+7)%24);
        }
        HAS(d.value.c.state.value.dense.focus,0); HAS(d.value.c.state.value.dense.pressed,24);
        assert(!d.value.c.state.value.dense.hover.present && !d.value.c.state.value.dense.capture.present);
        HAS(d.value.c.state.value.dense.step,123); HAS(d.value.c.state.value.dense.animating,1);
        HAS(d.value.c.state.value.dense.pointer_x_q256,-128); HAS(d.value.c.state.value.dense.pointer_y_q256,256);
        HAS(d.value.c.state.value.dense.buttons,3); HAS(d.value.c.state.value.dense.mods,4);
    }
}

static void state_payload_errors(void)
{
    gui_record_state s[3];
    const char *payloads[] = { controls_payload, document_payload, dense_payload };
    char b[2048];
    unsigned i;
    s[0] = controls_state(); s[1] = document_state(); s[2] = dense_state();
    for (i = 0; i < 3; ++i) {
        size_t n = strlen(payloads[i]);
        gui_record_result result;
        payload_exact(&s[i],payloads[i]);
        memset(b,0x5a,sizeof b);
        result = gui_record_state_encode(&s[i],b+1,n-1);
        assert(result.code == GUI_RECORD_BUFFER && !result.bytes && result.field == UINT_MAX && result.offset == n-1);
        assert(b[0] == 0x5a && b[n] == 0x5a);
        result = gui_record_state_encode(&s[i],b+1,0);
        assert(result.code == GUI_RECORD_BUFFER && !result.bytes && result.field == UINT_MAX && result.offset == 0);
    }
    s[0].scene = 'X'; payload_bad(&s[0],GUI_RECORD_RANGE);
    s[0] = controls_state(); s[0].value.controls.focus.present = 2; payload_bad(&s[0],GUI_RECORD_RANGE);
    s[0] = controls_state(); s[0].value.controls.text.value.length = 256; payload_bad(&s[0],GUI_RECORD_RANGE);
    s[0] = controls_state(); s[0].value.controls.text.value.data[3] = 0xff;
    {
        gui_record r = sample(GUI_RECORD_C);
        gui_record_result a, z;
        a = gui_record_state_encode(&s[0],b,sizeof b);
        assert(a.code == GUI_RECORD_UTF8 && a.offset == 7 && a.field == UINT_MAX && !a.bytes);
        r.value.c.state = s[0]; z = gui_record_encode(&r,b,sizeof b);
        assert(z.code == GUI_RECORD_UTF8 && z.field == 9 && z.offset == 41 && !z.bytes);
    }
    s[0] = controls_state(); SET(s[0].value.controls.caret_byte,4); payload_bad(&s[0],GUI_RECORD_CONDITION);
    s[0] = controls_state(); SET(s[0].value.controls.byte_len,4); payload_bad(&s[0],GUI_RECORD_CONDITION);
    s[1] = document_state(); SET(s[1].value.document.pointer_x_q256,8388609); payload_bad(&s[1],GUI_RECORD_RANGE);
    s[2] = dense_state(); s[2].value.dense.bottom_to_top[23] = 7; payload_bad(&s[2],GUI_RECORD_CONDITION);
    s[2] = dense_state(); s[2].value.dense.bottom_to_top[23] = 24; payload_bad(&s[2],GUI_RECORD_RANGE);
    presence_zero_empty();
    assert(gui_record_state_encode(NULL,b,sizeof b).code == GUI_RECORD_ARGUMENT);
    assert(gui_record_state_encode(&s[1],NULL,0).code == GUI_RECORD_ARGUMENT);
}

static void controls_maximum(void)
{
    static const char maximum[] =
        "x6161616161616161616161616161616161616161616161616161616161616161616161616161616161616161616161616161"
        "6161616161616161616161616161616161616161616161616161616161616161616161616161616161616161616161616161"
        "6161616161616161616161616161616161616161616161616161616161616161616161616161616161616161616161616161"
        "6161616161616161616161616161616161616161616161616161616161616161616161616161616161616161616161616161"
        "6161616161616161616161616161616161616161616161616161616161616161616161616161616161616161616161616161"
        "6161616161"
        "|255|255|255|255|255|4|4|4|4|4294967295|1|-2147483648|-8388608|-8388608|4294967295|4294967295|1|1";
    gui_record_state s = controls_state();
    gui_record_controls *v = &s.value.controls;
    v->text.value.length = 255; memset(v->text.value.data,'a',255);
    SET(v->byte_len,255); SET(v->caret_byte,255); SET(v->anchor_byte,255);
    SET(v->selection_lo_byte,255); SET(v->selection_hi_byte,255);
    SET(v->focus,4); SET(v->hover,4); SET(v->pressed,4); SET(v->capture,4);
    SET(v->activation_count,UINT32_MAX); SET(v->checkbox,1); SET(v->slider_q256,INT32_MIN);
    SET(v->pointer_x_q256,-8388608); SET(v->pointer_y_q256,-8388608);
    SET(v->buttons,UINT32_MAX); SET(v->mods,UINT32_MAX); SET(v->caret_visible,1); SET(v->blink_enabled,1);
    assert(sizeof maximum-1 == 608);
    payload_exact(&s,maximum);
    v->text.value.length = 256; payload_bad(&s,GUI_RECORD_RANGE);
    {
        char payload[1024], row[2048];
        payload[0] = 'x'; memset(payload+1,'0',512);
        strcpy(payload+513,"|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-|-");
        replace_column(gold[3],9,payload,row);
        error_column(GUI_RECORD_C,row,9,payload,GUI_RECORD_RANGE);
    }
    presence_zero_empty();
}

static void document_maximum(void)
{
    gui_record_state s = document_state();
    gui_record_document *v = &s.value.document;
    static const char maximum[] =
        "-2147483648|-2147483648|-8388608,-8388608,-8388608,-8388608|-8388608|1|1|1|-8388608|-8388608|4294967295|4294967295|119|119";
    SET(v->offset_y_q256,INT32_MIN);
    v->viewport_rect.value.x = v->viewport_rect.value.y = -8388608;
    v->viewport_rect.value.width = v->viewport_rect.value.height = -8388608;
    SET(v->content_height_q256,-8388608); SET(v->hover,1); SET(v->capture,1);
    SET(v->pointer_x_q256,-8388608); SET(v->pointer_y_q256,-8388608);
    SET(v->buttons,UINT32_MAX); SET(v->mods,UINT32_MAX);
    SET(v->first_visible_row,119); SET(v->last_visible_row,119);
    assert(sizeof maximum-1 == 122); payload_exact(&s,maximum);
    v->first_visible_row.present = v->last_visible_row.present = 0;
    payload_exact(&s,"-2147483648|-2147483648|-8388608,-8388608,-8388608,-8388608|-8388608|1|1|1|-8388608|-8388608|4294967295|4294967295|-|-");
    SET(v->last_visible_row,120); payload_bad(&s,GUI_RECORD_RANGE);
}

static void dense_maximum(void)
{
    static const char maximum[] =
        "-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;"
        "-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;"
        "-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;"
        "-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;"
        "-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;"
        "-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608;-8388608,-8388608,-8388608,-8388608"
        "|0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23|24|24|24|24|65535|1|-8388608|-8388608|4294967295|4294967295";
    gui_record_state s = dense_state();
    gui_record_dense *v = &s.value.dense;
    char b[4096], payload[2048];
    unsigned i;
    for (i = 0; i < 24; ++i) {
        v->rectangles[i].x = v->rectangles[i].y = -8388608;
        v->rectangles[i].width = v->rectangles[i].height = -8388608;
        v->bottom_to_top[i] = (uint8_t)i;
    }
    SET(v->focus,24); SET(v->hover,24); SET(v->pressed,24); SET(v->capture,24);
    SET(v->step,65535); SET(v->animating,1);
    SET(v->pointer_x_q256,-8388608); SET(v->pointer_y_q256,-8388608);
    SET(v->buttons,UINT32_MAX); SET(v->mods,UINT32_MAX);
    assert(sizeof maximum-1 == 985); payload_exact(&s,maximum);
    v->bottom_to_top[23] = 22; payload_bad(&s,GUI_RECORD_CONDITION);
    v->bottom_to_top[23] = 24; payload_bad(&s,GUI_RECORD_RANGE);
    v->bottom_to_top[23] = 23; SET(v->focus,25); payload_bad(&s,GUI_RECORD_RANGE);
    reject_column(GUI_RECORD_C,dense_row,9,"-|-|-|-|-|-|65536|-|-|-|-|-");
    strcpy(payload,dense_payload);
    {
        char *last = strrchr(payload,';'), *end = strchr(payload,'|');
        assert(last && end); memmove(last,end,strlen(end)+1);
    }
    replace_column(dense_row,9,payload,b); rejects(GUI_RECORD_C,b);
    strcpy(payload,"0,0,0,0;"); strcat(payload,dense_payload);
    replace_column(dense_row,9,payload,b); rejects(GUI_RECORD_C,b);
    strcpy(payload,dense_payload); memmove(payload+1,payload+2,strlen(payload+2)+1);
    replace_column(dense_row,9,payload,b); rejects(GUI_RECORD_C,b);
    strcpy(payload,dense_payload);
    {
        char *end = strchr(payload,'|'); assert(end);
        memmove(end+1,end,strlen(end)+1); *end = ';';
    }
    replace_column(dense_row,9,payload,b); rejects(GUI_RECORD_C,b);
    reject_column(GUI_RECORD_C,dense_row,9,"-|0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22|0|-|24|-|123|1|-128|256|3|4");
    reject_column(GUI_RECORD_C,dense_row,9,"-|0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,0|0|-|24|-|123|1|-128|256|3|4");
    reject_column(GUI_RECORD_C,dense_row,9,"-|0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,22|0|-|24|-|123|1|-128|256|3|4");
    reject_column(GUI_RECORD_C,dense_row,9,"-|0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,24|0|-|24|-|123|1|-128|256|3|4");
}

static void metadata_key_domains(void)
{
    /* Independent literals and active-member witnesses, not a production schema. */
    static const struct { gui_record_m_key key; const char *row; char type; uint64_t value; } cases[] = {
        {GUI_RECORD_M_FORMAT,"format\t12401\n",'n',12401},
        {GUI_RECORD_M_RUN_ID,"run_id\t000102030405060708090a0b0c0d0e0f\n",'h',0},
        {GUI_RECORD_M_COHORT,"cohort\tD\n",'l','D'},
        {GUI_RECORD_M_PROCESS_ID,"process_id\t233\n",'n',233},
        {GUI_RECORD_M_BLOCK,"block\t12\n",'o',12},
        {GUI_RECORD_M_LIBRARY,"library\tQ\n",'l','Q'},
        {GUI_RECORD_M_SCENE,"scene\tW\n",'l','W'},
        {GUI_RECORD_M_DPR256,"dpr256\t65535\n",'n',65535},
        {GUI_RECORD_M_PID,"pid\t18446744073709551615\n",'n',UINT64_MAX},
        {GUI_RECORD_M_MAIN_TID,"main_tid\t18446744073709551615\n",'n',UINT64_MAX},
        {GUI_RECORD_M_RENDER_TID,"render_tid\t18446744073709551615\n",'n',UINT64_MAX},
        {GUI_RECORD_M_OBSERVER_TID,"observer_tid\t18446744073709551615\n",'n',UINT64_MAX},
        {GUI_RECORD_M_TICK_TID,"tick_tid\t18446744073709551615\n",'o',UINT64_MAX},
        {GUI_RECORD_M_CLOCK_ID,"clock_id\t1\n",'n',1},
        {GUI_RECORD_M_CLOCKRES_NS,"clockres_ns\t18446744073709551615\n",'n',UINT64_MAX},
        {GUI_RECORD_M_BOOT_ID,"boot_id\t000102030405060708090a0b0c0d0e0f\n",'h',0},
        {GUI_RECORD_M_CLOCKNS_DEV,"clockns_dev\t18446744073709551615\n",'n',UINT64_MAX},
        {GUI_RECORD_M_CLOCKNS_INO,"clockns_ino\t18446744073709551615\n",'n',UINT64_MAX},
        {GUI_RECORD_M_START_NS,"start_ns\t18446744073709551615\n",'n',UINT64_MAX},
        {GUI_RECORD_M_END_NS,"end_ns\t18446744073709551615\n",'n',UINT64_MAX},
        {GUI_RECORD_M_EGL_DISPLAY,"egl_display\tffffffffffffffff\n",'H',UINT64_MAX},
        {GUI_RECORD_M_EGL_CONTEXT,"egl_context\tffffffffffffffff\n",'H',UINT64_MAX},
        {GUI_RECORD_M_CONTEXT_LIFETIME,"context_lifetime\tffffffffffffffff\n",'H',UINT64_MAX},
        {GUI_RECORD_M_EGL_CONFIG_ID,"egl_config_id\t4294967295\n",'n',UINT32_MAX},
        {GUI_RECORD_M_CONTEXT_VERIFIED_NS,"context_verified_ns\t18446744073709551615\n",'n',UINT64_MAX},
        {GUI_RECORD_M_PRESENT_MODE,"present_mode\t1\n",'n',1},
        {GUI_RECORD_M_GPU_QUERY_MODE,"gpu_query_mode\t1\n",'n',1},
        {GUI_RECORD_M_GPU_QUERY_SCOPE,"gpu_query_scope\t1\n",'n',1},
        {GUI_RECORD_M_PERF_INHERIT,"perf_inherit\t1\n",'n',1},
        {GUI_RECORD_M_PERF_INHERIT_THREAD,"perf_inherit_thread\t1\n",'n',1},
        {GUI_RECORD_M_PERF_EXCLUDE_KERNEL,"perf_exclude_kernel\t1\n",'n',1},
        {GUI_RECORD_M_PERF_EXCLUDE_HV,"perf_exclude_hv\t1\n",'n',1},
        {GUI_RECORD_M_PERF_COVERAGE_ID,"perf_coverage_id\t99\n",'o',99},
        {GUI_RECORD_M_MANIFEST_SHA256,"manifest_sha256\t000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\n",'s',0},
        {GUI_RECORD_M_INPUT_SHA256,"input_sha256\t000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\n",'s',0},
        {GUI_RECORD_M_FONT_SHA256,"font_sha256\t000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\n",'s',0},
        {GUI_RECORD_M_FIXTURE_SHA256,"fixture_sha256\t000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\n",'s',0},
        {GUI_RECORD_M_RENDERER_SHA256,"renderer_sha256\t000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\n",'s',0},
        {GUI_RECORD_M_SOURCE_SHA256,"source_sha256\t000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f\n",'s',0},
        {GUI_RECORD_M_EVENT_ROWS,"event_rows\t2048\n",'n',2048},
        {GUI_RECORD_M_RECEIPT_ROWS,"receipt_rows\t8192\n",'n',8192},
        {GUI_RECORD_M_FRAME_ROWS,"frame_rows\t8192\n",'n',8192},
        {GUI_RECORD_M_CHECKPOINT_ROWS,"checkpoint_rows\t128\n",'n',128},
        {GUI_RECORD_M_EPOCH_ROWS,"epoch_rows\t5\n",'n',5},
        {GUI_RECORD_M_ENVIRONMENT_ROWS,"environment_rows\t128\n",'n',128},
        {GUI_RECORD_M_ERROR_ROWS,"error_rows\t64\n",'n',64},
        {GUI_RECORD_M_FINAL_GENERATION,"final_generation\t65535\n",'n',65535},
        {GUI_RECORD_M_EXIT_STATUS,"exit_status\t255\n",'o',255},
        {GUI_RECORD_M_STOP_REASON,"stop_reason\t11\n",'n',11},
        {GUI_RECORD_M_EGL_VERSION_BYTES,"egl_version_bytes\t160\n",'n',160},
        {GUI_RECORD_M_EGL_VERSION_0,"egl_version.0\tx00ff\n",'x',0},
        {GUI_RECORD_M_EGL_VERSION_1,"egl_version.1\tx00ff\n",'x',0},
        {GUI_RECORD_M_EGL_VERSION_2,"egl_version.2\tx00ff\n",'x',0},
        {GUI_RECORD_M_EGL_VERSION_3,"egl_version.3\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_VERSION_BYTES,"gl_version_bytes\t160\n",'n',160},
        {GUI_RECORD_M_GL_VERSION_0,"gl_version.0\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_VERSION_1,"gl_version.1\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_VERSION_2,"gl_version.2\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_VERSION_3,"gl_version.3\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_VENDOR_BYTES,"gl_vendor_bytes\t160\n",'n',160},
        {GUI_RECORD_M_GL_VENDOR_0,"gl_vendor.0\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_VENDOR_1,"gl_vendor.1\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_VENDOR_2,"gl_vendor.2\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_VENDOR_3,"gl_vendor.3\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_RENDERER_BYTES,"gl_renderer_bytes\t160\n",'n',160},
        {GUI_RECORD_M_GL_RENDERER_0,"gl_renderer.0\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_RENDERER_1,"gl_renderer.1\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_RENDERER_2,"gl_renderer.2\tx00ff\n",'x',0},
        {GUI_RECORD_M_GL_RENDERER_3,"gl_renderer.3\tx00ff\n",'x',0},
        {GUI_RECORD_M_TIMER_EXTENSION_BYTES,"timer_extension_bytes\t160\n",'o',160},
        {GUI_RECORD_M_TIMER_EXTENSION_0,"timer_extension.0\tx00ff\n",'X',0},
        {GUI_RECORD_M_TIMER_EXTENSION_1,"timer_extension.1\tx00ff\n",'X',0},
        {GUI_RECORD_M_TIMER_EXTENSION_2,"timer_extension.2\tx00ff\n",'X',0},
        {GUI_RECORD_M_TIMER_EXTENSION_3,"timer_extension.3\tx00ff\n",'X',0},
        {GUI_RECORD_M_CALLBACK_UNITS_BYTES,"callback_units_bytes\t160\n",'n',160},
        {GUI_RECORD_M_CALLBACK_UNITS_0,"callback_units.0\tx00ff\n",'x',0},
        {GUI_RECORD_M_CALLBACK_UNITS_1,"callback_units.1\tx00ff\n",'x',0},
        {GUI_RECORD_M_CALLBACK_UNITS_2,"callback_units.2\tx00ff\n",'x',0},
        {GUI_RECORD_M_CALLBACK_UNITS_3,"callback_units.3\tx00ff\n",'x',0},
        {GUI_RECORD_M_QUANTIZATION_BYTES,"quantization_bytes\t160\n",'n',160},
        {GUI_RECORD_M_QUANTIZATION_0,"quantization.0\tx00ff\n",'x',0},
        {GUI_RECORD_M_QUANTIZATION_1,"quantization.1\tx00ff\n",'x',0},
        {GUI_RECORD_M_QUANTIZATION_2,"quantization.2\tx00ff\n",'x',0},
        {GUI_RECORD_M_QUANTIZATION_3,"quantization.3\tx00ff\n",'x',0}
    };
    unsigned i, j;
    char b[256], value[32];
    assert(sizeof cases/sizeof cases[0] == 84);
    for (i = 0; i < 84; ++i) {
        gui_record r = sample(GUI_RECORD_M), d = decoded(GUI_RECORD_M,cases[i].row);
        assert((unsigned)cases[i].key == i && d.value.m.key == cases[i].key);
        r.value.m.key = cases[i].key;
        switch (cases[i].type) {
        case 'n': r.value.m.value.number = cases[i].value; assert(d.value.m.value.number == cases[i].value); break;
        case 'o': SET(r.value.m.value.optional_number,cases[i].value); HAS(d.value.m.value.optional_number,cases[i].value); break;
        case 'l': r.value.m.value.literal = (char)cases[i].value; assert(d.value.m.value.literal == (char)cases[i].value); break;
        case 'H': r.value.m.value.h16 = cases[i].value; assert(d.value.m.value.h16 == cases[i].value); break;
        case 'h': for (j = 0; j < 16; ++j) { r.value.m.value.h32[j] = (unsigned char)j; assert(d.value.m.value.h32[j] == j); } break;
        case 's': for (j = 0; j < 32; ++j) { r.value.m.value.h64[j] = (unsigned char)j; assert(d.value.m.value.h64[j] == j); } break;
        case 'x':
            r.value.m.value.chunk.length = 2; r.value.m.value.chunk.data[0] = 0; r.value.m.value.chunk.data[1] = 255;
            assert(d.value.m.value.chunk.length == 2 && !d.value.m.value.chunk.data[0] && d.value.m.value.chunk.data[1] == 255); break;
        case 'X':
            r.value.m.value.optional_chunk.present = 1; r.value.m.value.optional_chunk.value.length = 2;
            r.value.m.value.optional_chunk.value.data[0] = 0; r.value.m.value.optional_chunk.value.data[1] = 255;
            assert(d.value.m.value.optional_chunk.present && d.value.m.value.optional_chunk.value.length == 2);
            assert(!d.value.m.value.optional_chunk.value.data[0] && d.value.m.value.optional_chunk.value.data[1] == 255); break;
        default: assert(0);
        }
        exact(&r,cases[i].row);
        if (cases[i].type == 'n' || cases[i].type == 'o') {
            if (cases[i].value == UINT64_MAX) strcpy(value,"18446744073709551616");
            else (void)snprintf(value,sizeof value,"%llu",(unsigned long long)(cases[i].value+1));
            reject_column(GUI_RECORD_M,cases[i].row,1,value);
            reject_column(GUI_RECORD_M,cases[i].row,1,"x");
        } else reject_column(GUI_RECORD_M,cases[i].row,1,"0");
        if (cases[i].type == 'o' || cases[i].type == 'X') {
            replace_column(cases[i].row,1,"-",b);
            if (cases[i].type == 'o') {
                r.value.m.value.optional_number.present = 0;
                r.value.m.value.optional_number.value = UINT64_MAX;
            } else {
                r.value.m.value.optional_chunk.present = 0;
                r.value.m.value.optional_chunk.value.length = 65535;
            }
            exact(&r,b);
            d = decoded(GUI_RECORD_M,b);
            if (cases[i].type == 'o') assert(!d.value.m.value.optional_number.present);
            else assert(!d.value.m.value.optional_chunk.present);
        } else reject_column(GUI_RECORD_M,cases[i].row,1,"-");
    }
    rejects(GUI_RECORD_M,"unknown\t0\n"); rejects(GUI_RECORD_M,"seventh_sha256\t0\n");
    {
        gui_record r = sample(GUI_RECORD_M);
        r.value.m.key = (gui_record_m_key)84; bad_encode(&r);
        r.value.m.key = (gui_record_m_key)-1; bad_encode(&r);
        r.value.m.key = GUI_RECORD_M_GL_VERSION_0;
        r.value.m.value.chunk.length = 40; memset(r.value.m.value.chunk.data,255,40);
        exact(&r,"gl_version.0\txffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff\n");
        r.value.m.value.chunk.length = 41; bad_encode(&r);
    }
    rejects(GUI_RECORD_M,"format\t12400\n"); rejects(GUI_RECORD_M,"clock_id\t0\n");
    rejects(GUI_RECORD_M,"block\t0\n"); rejects(GUI_RECORD_M,"perf_coverage_id\t0\n");
    rejects(GUI_RECORD_M,"dpr256\t0\n"); rejects(GUI_RECORD_M,"cohort\tX\n");
    rejects(GUI_RECORD_M,"library\tX\n"); rejects(GUI_RECORD_M,"scene\tX\n");
}

static void family_caps(void)
{
    static const size_t caps[] = {200,96,272,2048,4096,128,256,256};
    char b[4098];
    gui_record r, d;
    gui_record_result result;
    unsigned i;
    for (i = 0; i < 8; ++i) {
        assert(gui_record_row_cap((gui_record_family)i) == caps[i]);
        memset(b,'0',caps[i]+1);
        result = gui_record_decode((gui_record_family)i,b,caps[i]+1,&d);
        assert(result.code == GUI_RECORD_ROW_LIMIT && !result.bytes && result.field == UINT_MAX);
    }
    assert(!gui_record_row_cap((gui_record_family)-1));
    assert(!gui_record_row_cap((gui_record_family)8));
    assert(strlen(gold[2]) == 265);
    r = sample(GUI_RECORD_F); exact(&r,gold[2]);
    result = gui_record_encode(&r,b,264); assert(result.code == GUI_RECORD_BUFFER && !result.bytes);
    memset(b,0x5a,sizeof b);
    result = gui_record_encode(&r,b,272);
    assert(result.code == GUI_RECORD_OK && result.bytes == 265 && b[265] == 0x5a);
    assert(!memcmp(b,gold[2],265));
    r = sample(GUI_RECORD_P);
    r.value.p.epoch = 4; r.value.p.planned_begin_ns = r.value.p.planned_end_ns = UINT64_MAX;
#define MAX(m) SET(r.value.p.m,UINT64_MAX)
    MAX(begin_ns); MAX(end_ns); MAX(cpu_begin_read_ns); MAX(cpu_begin_ns);
    MAX(cpu_end_read_ns); MAX(cpu_end_ns); MAX(ru_begin_read_ns); MAX(ru_end_read_ns);
    MAX(user_begin_ns); MAX(user_end_ns); MAX(system_begin_ns); MAX(system_end_ns);
    MAX(minflt_begin); MAX(minflt_end); MAX(majflt_begin); MAX(majflt_end);
    MAX(nvcsw_begin); MAX(nvcsw_end); MAX(nivcsw_begin); MAX(nivcsw_end);
    MAX(cycles_begin_read_ns); MAX(cycles_end_read_ns); MAX(cycles_begin_raw); MAX(cycles_end_raw);
    MAX(cycles_begin_enabled_ns); MAX(cycles_end_enabled_ns); MAX(cycles_begin_running_ns); MAX(cycles_end_running_ns);
    MAX(instructions_begin_read_ns); MAX(instructions_end_read_ns); MAX(instructions_begin_raw); MAX(instructions_end_raw);
    MAX(instructions_begin_enabled_ns); MAX(instructions_end_enabled_ns);
    MAX(instructions_begin_running_ns); MAX(instructions_end_running_ns);
#undef MAX
    r.value.p.cycles_errno = r.value.p.instructions_errno = 2147483647;
    r.value.p.cycles_status = r.value.p.instructions_status = 5;
    r.value.p.exclude_hv = 1;
    r.value.p.receipt_count = r.value.p.event_count = r.value.p.primary_count = UINT64_MAX;
    r.value.p.applied_count = r.value.p.superseded_count = r.value.p.completed_count = UINT64_MAX;
    r.value.p.deadline_miss_count = r.value.p.late_post_count = UINT64_MAX;
    r.value.p.frame_count = r.value.p.present_count = r.value.p.work_count = UINT64_MAX;
    r.value.p.cpu_status = r.value.p.ru_status = 4; r.value.p.eligibility = 2; r.value.p.stop_reason = 11;
    memset(b,0x5a,sizeof b);
    result = gui_record_encode(&r,b,4096);
    assert(result.code == GUI_RECORD_OK && result.bytes == 1074 && b[1074] == 0x5a);
    result = gui_record_decode(GUI_RECORD_P,b,1074,&d); assert(result.code == GUI_RECORD_OK);
    HAS(d.value.p.cpu_begin_ns,UINT64_MAX); HAS(d.value.p.cycles_begin_raw,UINT64_MAX);
    assert(d.value.p.work_count == UINT64_MAX && d.value.p.stop_reason == 11);
    field_association_p();
}

typedef void (*group_function)(void);
static const struct { const char *name; group_function run; } groups[] = {
    {"golden_e_a_f_c_p_m_l_v",golden_e_a_f_c_p_m_l_v},
    {"field_association_f",field_association_f},
    {"field_association_p",field_association_p},
    {"integer_limits",integer_limits},
    {"literal_code_widths",literal_code_widths},
    {"presence_zero_empty",presence_zero_empty},
    {"row_framing",row_framing},
    {"hex_domains",hex_domains},
    {"utf8",utf8},
    {"controls_byte_indices",controls_byte_indices},
    {"q256_and_dpr",q256_and_dpr},
    {"a_payload_domains",a_payload_domains},
    {"e_conditions",e_conditions},
    {"f_conditions",f_conditions},
    {"controls_maximum",controls_maximum},
    {"document_maximum",document_maximum},
    {"dense_maximum",dense_maximum},
    {"checkpoint_variant_shape",checkpoint_variant_shape},
    {"metadata_key_domains",metadata_key_domains},
    {"metadata_chunk_boundary",metadata_chunk_boundary},
    {"accounting_presence_status",accounting_presence_status},
    {"environment_and_error_domains",environment_and_error_domains},
    {"buffer_contract",buffer_contract},
    {"family_caps",family_caps},
    {"state_payload_goldens",state_payload_goldens},
    {"state_payload_errors",state_payload_errors}
};

int main(int argc, char **argv)
{
    size_t i;
    if (argc == 2 && !strcmp(argv[1],"--list")) {
        for (i = 0; i < sizeof groups/sizeof groups[0]; ++i) puts(groups[i].name);
        return 0;
    }
    if (argc > 2) return 2;
    for (i = 0; i < sizeof groups/sizeof groups[0]; ++i) {
        if (argc == 2 && strcmp(argv[1],groups[i].name)) continue;
        groups[i].run();
        printf("PASS %s\n",groups[i].name);
        if (argc == 2) return 0;
    }
    return argc == 2 ? 2 : 0;
}
#endif
