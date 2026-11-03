#include "gui_compare_record.h"

#include <limits.h>
#include <string.h>

/* A cursor owns no storage. A failed cursor never writes or advances again. */
typedef struct {
    const char *input;
    char *output;
    size_t length, capacity, pos, start;
    size_t fields[62];
    unsigned field;
    char separator;
    gui_record_result result;
} cursor;

typedef struct { const char *data; size_t length; } span;

static void fail_at(cursor *c, gui_record_code code, size_t offset)
{
    if (c->result.code == GUI_RECORD_OK) {
        c->result.code = code;
        c->result.offset = offset;
        c->result.field = c->field;
    }
}

static void mark(cursor *c)
{
    ++c->field;
    c->start = c->pos;
    if (c->field < 62) c->fields[c->field] = c->pos;
}

static void condition(cursor *c, int valid, unsigned field)
{
    if (!valid && c->result.code == GUI_RECORD_OK) {
        c->field = field;
        fail_at(c, GUI_RECORD_CONDITION, c->fields[field]);
    }
}

static void put(cursor *c, char ch)
{
    if (c->result.code != GUI_RECORD_OK) return;
    if (c->pos == c->capacity) {
        fail_at(c, GUI_RECORD_BUFFER, c->pos);
        return;
    }
    c->output[c->pos++] = ch;
}

static void finish(cursor *c)
{
    if (c->separator) put(c, c->separator);
}

static span take(cursor *c)
{
    span v = { NULL, 0 };
    size_t begin = c->pos;
    c->start = begin;
    if (c->result.code != GUI_RECORD_OK) return v;
    while (c->pos < c->length && c->input[c->pos] != c->separator) ++c->pos;
    v.data = c->input + begin;
    v.length = c->pos - begin;
    if (c->separator) {
        if (c->pos == c->length) fail_at(c, GUI_RECORD_SYNTAX, c->pos);
        else ++c->pos;
    }
    if (!v.length) fail_at(c, GUI_RECORD_SYNTAX, begin);
    return v;
}

static int absent(span v)
{
    return v.length == 1 && v.data[0] == '-';
}

static uint64_t decimal(cursor *c, span v, uint64_t limit, unsigned width)
{
    uint64_t n = 0;
    size_t i;
    if (c->result.code != GUI_RECORD_OK) return 0;
    if ((width && v.length != width) || (!width && v.length > 1 && v.data[0] == '0')) {
        fail_at(c, GUI_RECORD_SYNTAX, c->start);
        return 0;
    }
    for (i = 0; i < v.length; ++i) {
        unsigned digit = (unsigned char)v.data[i] - (unsigned)'0';
        if (digit > 9) { fail_at(c, GUI_RECORD_SYNTAX, c->start + i); return 0; }
        if (n > limit / 10 || (n == limit / 10 && digit > limit % 10)) {
            fail_at(c, GUI_RECORD_RANGE, c->start + i);
            return 0;
        }
        n = n * 10 + digit;
    }
    return n;
}

static void digits(cursor *c, uint64_t n, unsigned width)
{
    size_t begin = c->pos, end, i;
    do { put(c, (char)('0' + n % 10)); n /= 10; } while (n && c->result.code == GUI_RECORD_OK);
    while (c->result.code == GUI_RECORD_OK && c->pos - begin < width) put(c, '0');
    if (c->result.code != GUI_RECORD_OK) return;
    end = c->pos;
    for (i = 0; i < (end - begin) / 2; ++i) {
        char t = c->output[begin + i];
        c->output[begin + i] = c->output[end - i - 1];
        c->output[end - i - 1] = t;
    }
}

static uint64_t number(cursor *c, uint64_t value, uint64_t lo, uint64_t hi, unsigned width)
{
    c->start = c->pos;
    if (c->result.code != GUI_RECORD_OK) return 0;
    if (c->input) value = decimal(c, take(c), hi, width);
    if (value < lo || value > hi) fail_at(c, GUI_RECORD_RANGE, c->start);
    if (!c->input && c->result.code == GUI_RECORD_OK) { digits(c, value, width); finish(c); }
    return value;
}

static uint64_t optional_number(cursor *c, uint8_t *present, uint64_t value,
    uint64_t lo, uint64_t hi, unsigned width)
{
    span v;
    c->start = c->pos;
    if (c->result.code != GUI_RECORD_OK) return 0;
    if (c->input) {
        v = take(c);
        *present = (uint8_t)!absent(v);
        if (!*present) return 0;
        value = decimal(c, v, hi, width);
    } else {
        if (*present > 1) fail_at(c, GUI_RECORD_RANGE, c->start);
        if (!*present) { put(c, '-'); finish(c); return 0; }
    }
    if (value < lo || value > hi) fail_at(c, GUI_RECORD_RANGE, c->start);
    if (!c->input && c->result.code == GUI_RECORD_OK) { digits(c, value, width); finish(c); }
    return value;
}

static int64_t signed_number(cursor *c, uint8_t *present, int64_t value,
    int64_t lo, int64_t hi)
{
    span v;
    uint64_t magnitude;
    int negative;
    c->start = c->pos;
    if (c->result.code != GUI_RECORD_OK) return 0;
    if (c->input) {
        v = take(c);
        *present = (uint8_t)!absent(v);
        if (!*present) return 0;
        negative = v.data[0] == '-';
        if (negative) { ++v.data; --v.length; }
        if (!v.length) { fail_at(c, GUI_RECORD_SYNTAX, c->start); return 0; }
        if (negative) ++c->start;
        magnitude = decimal(c, v, negative ? (uint64_t)(-(lo + 1)) + 1 : (uint64_t)hi, 0);
        if (negative) --c->start;
        if (negative && !magnitude) fail_at(c, GUI_RECORD_SYNTAX, c->start);
        value = negative ? -(int64_t)(magnitude - (magnitude != 0)) - (magnitude != 0) : (int64_t)magnitude;
    } else {
        if (*present > 1) fail_at(c, GUI_RECORD_RANGE, c->start);
        if (!*present) { put(c, '-'); finish(c); return 0; }
    }
    if (value < lo || value > hi) fail_at(c, GUI_RECORD_RANGE, c->start);
    if (!c->input && c->result.code == GUI_RECORD_OK) {
        if (value < 0) put(c, '-');
        magnitude = value < 0 ? (uint64_t)(-(value + 1)) + 1 : (uint64_t)value;
        digits(c, magnitude, 0); finish(c);
    }
    return value;
}

static int nibble(unsigned char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -1;
}

static void hex_bytes(cursor *c, const unsigned char *src, unsigned char *dst, size_t n)
{
    static const char hex[] = "0123456789abcdef";
    span v;
    size_t i;
    c->start = c->pos;
    if (c->result.code != GUI_RECORD_OK) return;
    if (c->input) {
        v = take(c);
        if (v.length != n * 2) { fail_at(c, GUI_RECORD_SYNTAX, c->start); return; }
        for (i = 0; i < n; ++i) {
            int a = nibble((unsigned char)v.data[i * 2]);
            int b = nibble((unsigned char)v.data[i * 2 + 1]);
            if (a < 0 || b < 0) { fail_at(c, GUI_RECORD_SYNTAX, c->start + i * 2 + (a >= 0)); return; }
            dst[i] = (unsigned char)(a * 16 + b);
        }
    } else {
        for (i = 0; i < n; ++i) { put(c, hex[src[i] >> 4]); put(c, hex[src[i] & 15]); }
        finish(c);
    }
}

static uint64_t h16(cursor *c, uint8_t *present, uint64_t value, int optional)
{
    static const char hex[] = "0123456789abcdef";
    span v;
    size_t i;
    c->start = c->pos;
    if (c->result.code != GUI_RECORD_OK) return 0;
    if (c->input) {
        v = take(c);
        if (optional) { *present = (uint8_t)!absent(v); if (!*present) return 0; }
        if (v.length != 16) { fail_at(c, GUI_RECORD_SYNTAX, c->start); return 0; }
        value = 0;
        for (i = 0; i < 16; ++i) {
            int n = nibble((unsigned char)v.data[i]);
            if (n < 0) { fail_at(c, GUI_RECORD_SYNTAX, c->start + i); return 0; }
            value = (value << 4) | (unsigned)n;
        }
    } else {
        if (optional && *present > 1) fail_at(c, GUI_RECORD_RANGE, c->start);
        if (optional && !*present) { put(c, '-'); finish(c); return 0; }
        for (i = 0; i < 16; ++i) put(c, hex[(value >> (60 - i * 4)) & 15]);
        finish(c);
    }
    return value;
}

static void bytes(cursor *c, uint8_t *present, const unsigned char *src,
    unsigned char *dst, uint16_t *length, size_t maximum, int optional)
{
    static const char hex[] = "0123456789abcdef";
    span v;
    size_t i;
    c->start = c->pos;
    if (c->result.code != GUI_RECORD_OK) return;
    if (c->input) {
        v = take(c);
        if (optional) { *present = (uint8_t)!absent(v); if (!*present) return; }
        if (v.data[0] != 'x' || !(v.length & 1)) { fail_at(c, GUI_RECORD_SYNTAX, c->start); return; }
        if (v.length / 2 > maximum) { fail_at(c, GUI_RECORD_RANGE, c->start); return; }
        *length = (uint16_t)(v.length / 2);
        for (i = 0; i < *length; ++i) {
            int a = nibble((unsigned char)v.data[1 + i * 2]);
            int b = nibble((unsigned char)v.data[2 + i * 2]);
            if (a < 0 || b < 0) { fail_at(c, GUI_RECORD_SYNTAX, c->start + 1 + i * 2 + (a >= 0)); return; }
            dst[i] = (unsigned char)(a * 16 + b);
        }
    } else {
        if (optional && *present > 1) fail_at(c, GUI_RECORD_RANGE, c->start);
        if (optional && !*present) { put(c, '-'); finish(c); return; }
        if (*length > maximum) { fail_at(c, GUI_RECORD_RANGE, c->start); return; }
        put(c, 'x');
        for (i = 0; i < *length; ++i) { put(c, hex[src[i] >> 4]); put(c, hex[src[i] & 15]); }
        finish(c);
    }
}

static char literal(cursor *c, char value, const char *domain)
{
    span v;
    c->start = c->pos;
    if (c->result.code != GUI_RECORD_OK) return 0;
    if (c->input) {
        v = take(c);
        if (v.length != 1) { fail_at(c, GUI_RECORD_SYNTAX, c->start); return 0; }
        value = v.data[0];
    }
    if (!value || !strchr(domain, value)) fail_at(c, GUI_RECORD_RANGE, c->start);
    if (!c->input) { put(c, value); finish(c); }
    return value;
}

/* Return the first malformed decoded-byte index, or length for valid UTF8. */
static size_t utf8(const unsigned char *p, size_t length)
{
    size_t i = 0;
    while (i < length) {
        unsigned a = p[i], count, j;
        if (a < 0x80) { ++i; continue; }
        if (a >= 0xc2 && a <= 0xdf) count = 2;
        else if (a >= 0xe0 && a <= 0xef) count = 3;
        else if (a >= 0xf0 && a <= 0xf4) count = 4;
        else return i;
        if (length - i < count) return i;
        for (j = 1; j < count; ++j) if ((p[i+j] & 0xc0) != 0x80) return i+j;
        if ((a == 0xe0 && p[i+1] < 0xa0) || (a == 0xed && p[i+1] >= 0xa0) ||
            (a == 0xf0 && p[i+1] < 0x90) || (a == 0xf4 && p[i+1] >= 0x90)) return i;
        i += count;
    }
    return length;
}

#define VALUE(m) (c->input ? 0 : s->m)
#define N(m,t,lo,hi,w) do { uint64_t n_ = number(c, VALUE(m), lo, hi, w); if (c->input) d->m = (t)n_; } while (0)
#define O(m,t,lo,hi) do { uint8_t p_ = c->input ? 0 : s->m.present; uint64_t n_ = optional_number(c, &p_, c->input || !p_ ? 0 : s->m.value, lo, hi, 0); if (c->input) { d->m.present = p_; if (p_) d->m.value = (t)n_; } } while (0)
#define S(m,t,lo,hi) do { uint8_t p_ = c->input ? 0 : s->m.present; int64_t n_ = signed_number(c, &p_, c->input || !p_ ? 0 : s->m.value, lo, hi); if (c->input) { d->m.present = p_; if (p_) d->m.value = (t)n_; } } while (0)
#define H(m) do { uint8_t p_ = 1; uint64_t n_ = h16(c, &p_, VALUE(m), 0); if (c->input) d->m = n_; } while (0)
#define OH(m) do { uint8_t p_ = c->input ? 0 : s->m.present; uint64_t n_ = h16(c, &p_, c->input || !p_ ? 0 : s->m.value, 1); if (c->input) { d->m.present = p_; if (p_) d->m.value = n_; } } while (0)
#define B(m,max,opt) do { uint8_t p_ = 1; uint16_t n_ = (uint16_t)(c->input ? 0 : s->m.length); bytes(c, &p_, c->input ? NULL : s->m.data, c->input ? d->m.data : NULL, &n_, max, opt); if (c->input) d->m.length = n_; } while (0)
#define OB(m,max) do { uint8_t p_ = c->input ? 0 : s->m.present; uint16_t n_ = (uint16_t)(c->input || !p_ ? 0 : s->m.value.length); bytes(c, &p_, c->input || !p_ ? NULL : s->m.value.data, c->input ? d->m.value.data : NULL, &n_, max, 1); if (c->input) { d->m.present = p_; if (p_) d->m.value.length = n_; } } while (0)
#define LIT(m,domain) do { char v_ = literal(c, VALUE(m), domain); if (c->input) d->m = v_; } while (0)
#define FIELD(op) do { mark(c); op; } while (0)
#define LAST(op) do { mark(c); c->separator = '\n'; op; } while (0)
#define Q(m) S(m,int32_t,-8388608,8388608)
#define U64MAX UINT64_MAX

static void controls(cursor *c, const gui_record_controls *s, gui_record_controls *d)
{
    size_t offsets[19], bad;
    const gui_record_controls *v;
    const gui_record_o16 *positions[4];
    unsigned i;
    char end = c->separator;
#define PART(i,op) do { offsets[i] = c->pos; op; } while (0)
    c->separator = '|';
    PART(0, OB(text,255));
    PART(1, O(byte_len,uint16_t,0,255));
    PART(2, O(caret_byte,uint16_t,0,255));
    PART(3, O(anchor_byte,uint16_t,0,255));
    PART(4, O(selection_lo_byte,uint16_t,0,255));
    PART(5, O(selection_hi_byte,uint16_t,0,255));
    PART(6, O(focus,uint8_t,0,4));
    PART(7, O(hover,uint8_t,0,4));
    PART(8, O(pressed,uint8_t,0,4));
    PART(9, O(capture,uint8_t,0,4));
    PART(10, O(activation_count,uint32_t,0,UINT32_MAX));
    PART(11, O(checkbox,uint8_t,0,1));
    PART(12, S(slider_q256,int32_t,INT32_MIN,INT32_MAX));
    PART(13, Q(pointer_x_q256));
    PART(14, Q(pointer_y_q256));
    PART(15, O(buttons,uint32_t,0,UINT32_MAX));
    PART(16, O(mods,uint32_t,0,UINT32_MAX));
    PART(17, O(caret_visible,uint8_t,0,1));
    c->separator = end;
    PART(18, O(blink_enabled,uint8_t,0,1));
#undef PART
    if (c->result.code != GUI_RECORD_OK) return;
    v = c->input ? d : s;
    if (v->text.present) {
        bad = utf8(v->text.value.data, v->text.value.length);
        if (bad != v->text.value.length) {
            fail_at(c, GUI_RECORD_UTF8, offsets[0] + 1 + bad * 2);
            return;
        }
        if (v->byte_len.present && v->byte_len.value != v->text.value.length)
            fail_at(c, GUI_RECORD_CONDITION, offsets[1]);
        positions[0] = &v->caret_byte; positions[1] = &v->anchor_byte;
        positions[2] = &v->selection_lo_byte; positions[3] = &v->selection_hi_byte;
        for (i = 0; i < 4; ++i) {
            const gui_record_o16 *p = positions[i];
            if (p->present && (p->value > v->text.value.length ||
                (p->value < v->text.value.length && (v->text.value.data[p->value] & 0xc0) == 0x80)))
                fail_at(c, GUI_RECORD_CONDITION, offsets[i+2]);
        }
    }
    if (v->selection_lo_byte.present && v->selection_hi_byte.present &&
        v->selection_lo_byte.value > v->selection_hi_byte.value)
        fail_at(c, GUI_RECORD_CONDITION, offsets[4]);
}

static void rectangle(cursor *c, const gui_record_qrect *s, gui_record_qrect *d)
{
    char end = c->separator;
    uint8_t p = 1;
    int64_t value;
    c->separator = ',';
#define MEMBER(m) do { value = signed_number(c, &p, c->input ? 0 : s->m, -8388608, 8388608); if (!p) fail_at(c, GUI_RECORD_SYNTAX, c->start); if (c->input) d->m = (int32_t)value; } while (0)
    MEMBER(x); MEMBER(y); MEMBER(width);
    c->separator = end;
    MEMBER(height);
#undef MEMBER
}

/* Optional structured fields consume '-' as a whole, never a partial tuple. */
static int structured(cursor *c, uint8_t *present)
{
    c->start = c->pos;
    if (c->result.code != GUI_RECORD_OK) return 0;
    if (c->input) {
        if (c->pos < c->length && c->input[c->pos] == '-' &&
            (c->pos + 1 == c->length || c->input[c->pos+1] == c->separator)) {
            (void)take(c);
            *present = 0;
            return 0;
        }
        *present = 1;
    } else {
        if (*present > 1) fail_at(c, GUI_RECORD_RANGE, c->start);
        if (!*present) { put(c, '-'); finish(c); return 0; }
    }
    return c->result.code == GUI_RECORD_OK;
}

static void document(cursor *c, const gui_record_document *s, gui_record_document *d)
{
    char end = c->separator;
    uint8_t present;
    c->separator = '|';
    S(offset_x_q256,int32_t,INT32_MIN,INT32_MAX);
    S(offset_y_q256,int32_t,INT32_MIN,INT32_MAX);
    present = c->input ? 0 : s->viewport_rect.present;
    if (structured(c, &present))
        rectangle(c, c->input ? NULL : &s->viewport_rect.value, c->input ? &d->viewport_rect.value : NULL);
    if (c->input) d->viewport_rect.present = present;
    Q(content_height_q256);
    O(focus,uint8_t,0,1); O(hover,uint8_t,0,1); O(capture,uint8_t,0,1);
    Q(pointer_x_q256); Q(pointer_y_q256);
    O(buttons,uint32_t,0,UINT32_MAX); O(mods,uint32_t,0,UINT32_MAX);
    O(first_visible_row,uint8_t,0,119);
    c->separator = end;
    O(last_visible_row,uint8_t,0,119);
}

static void dense(cursor *c, const gui_record_dense *s, gui_record_dense *d)
{
    char end = c->separator;
    uint8_t present;
    uint32_t seen = 0;
    unsigned i;
    size_t at;
    c->separator = '|';
    present = c->input ? 0 : s->rectangles_present;
    if (structured(c, &present)) {
        for (i = 0; i < 24; ++i) {
            c->separator = i == 23 ? '|' : ';';
            rectangle(c, c->input ? NULL : &s->rectangles[i], c->input ? &d->rectangles[i] : NULL);
        }
    }
    if (c->input) d->rectangles_present = present;
    c->separator = '|';
    present = c->input ? 0 : s->bottom_to_top_present;
    if (structured(c, &present)) {
        for (i = 0; i < 24; ++i) {
            uint64_t id;
            at = c->pos;
            c->separator = i == 23 ? '|' : ',';
            id = number(c, c->input ? 0 : s->bottom_to_top[i], 0, 23, 0);
            if (c->result.code != GUI_RECORD_OK) break;
            if (seen & (UINT32_C(1) << id)) fail_at(c, GUI_RECORD_CONDITION, at);
            seen |= UINT32_C(1) << id;
            if (c->input) d->bottom_to_top[i] = (uint8_t)id;
        }
    }
    if (c->input) d->bottom_to_top_present = present;
    c->separator = '|';
    O(focus,uint8_t,0,24); O(hover,uint8_t,0,24);
    O(pressed,uint8_t,0,24); O(capture,uint8_t,0,24);
    O(step,uint16_t,0,65535); O(animating,uint8_t,0,1);
    Q(pointer_x_q256); Q(pointer_y_q256);
    O(buttons,uint32_t,0,UINT32_MAX);
    c->separator = end;
    O(mods,uint32_t,0,UINT32_MAX);
}

static void state(cursor *c, const gui_record_state *s, gui_record_state *d)
{
    char scene = c->input ? d->scene : s->scene;
    switch (scene) {
    case 'C': controls(c, c->input ? NULL : &s->value.controls, c->input ? &d->value.controls : NULL); break;
    case 'D': document(c, c->input ? NULL : &s->value.document, c->input ? &d->value.document : NULL); break;
    case 'W': dense(c, c->input ? NULL : &s->value.dense, c->input ? &d->value.dense : NULL); break;
    default: fail_at(c, GUI_RECORD_RANGE, c->pos); break;
    }
}

static void event(cursor *c, const gui_record_e *s, gui_record_e *d)
{
    const gui_record_e *v;
    FIELD(N(event_id,uint16_t,1,2048,0));
    FIELD(O(epoch,uint8_t,0,4));
    FIELD(N(kind,uint8_t,1,14,2));
    FIELD(N(primary,uint8_t,0,1,0));
    FIELD(N(scheduled_ns,uint64_t,0,U64MAX,0));
    FIELD(O(post_ns,uint64_t,0,U64MAX));
    FIELD(O(flush_ns,uint64_t,0,U64MAX));
    FIELD(O(receipt_ns,uint64_t,0,U64MAX));
    FIELD(O(applied_ns,uint64_t,0,U64MAX));
    FIELD(O(frame_id,uint16_t,1,8192));
    FIELD(O(complete_ns,uint64_t,0,U64MAX));
    FIELD(N(disposition,uint8_t,0,7,0));
    FIELD(O(generation,uint16_t,0,65535));
    FIELD(OH(state_digest));
    FIELD(N(callback_count,uint16_t,0,8192,0));
    FIELD(O(superseded_by,uint16_t,1,2048));
    FIELD(O(changed,uint8_t,0,1));
    FIELD(O(applied_frontier,uint16_t,0,2048));
    LAST(N(stop_reason,uint8_t,0,11,2));
    if (c->result.code != GUI_RECORD_OK) return;
    v = c->input ? d : s;
    condition(c, v->post_ns.present || v->disposition == 0 || v->disposition == 6, 5);
    condition(c, v->kind != 7 || !v->flush_ns.present, 6);
    condition(c, v->disposition != 3 || v->primary, 11);
    condition(c, v->disposition != 3 || !v->complete_ns.present, 10);
    condition(c, v->disposition != 5 || (v->primary && v->superseded_by.present), 15);
    condition(c, v->disposition != 7 || !v->primary, 11);
    if (v->disposition == 3 || v->disposition == 4 || v->disposition == 5 || v->disposition == 7) {
        condition(c, v->applied_ns.present, 8);
        condition(c, v->generation.present, 12);
        condition(c, v->state_digest.present, 13);
    }
    if (v->disposition == 4 || v->disposition == 5) {
        condition(c, v->frame_id.present, 9);
        condition(c, v->complete_ns.present, 10);
    }
}

static int scalar(int32_t value)
{
    return value >= 0 && value <= 0x10ffff && !(value >= 0xd800 && value <= 0xdfff);
}

static void receipt(cursor *c, const gui_record_a *s, gui_record_a *d)
{
    const gui_record_a *v;
    FIELD(N(event_id,uint16_t,0,2048,0));
    FIELD(N(action_index,uint8_t,0,31,0));
    FIELD(N(type,uint8_t,1,16,2));
    FIELD(N(receipt_ns,uint64_t,0,U64MAX,0));
    FIELD(S(payload0,int32_t,INT32_MIN,INT32_MAX));
    FIELD(S(payload1,int32_t,INT32_MIN,INT32_MAX));
    FIELD(N(mods,uint32_t,0,UINT32_MAX,0));
    FIELD(N(flags,uint32_t,0,UINT32_MAX,0));
    FIELD(N(disposition,uint8_t,0,4,0));
    LAST(N(raw_receipt_sequence,uint16_t,1,8192,0));
    if (c->result.code != GUI_RECORD_OK) return;
    v = c->input ? d : s;
    condition(c, v->event_id || (!v->action_index && v->disposition >= 2), 0);
    condition(c, (v->disposition != 2 && v->disposition != 3) || (!v->event_id && !v->action_index), 8);
    if (v->type >= 8 && v->type <= 10)
        condition(c, !v->payload0.present && !v->payload1.present, 4);
    if (v->type == 1 || v->type == 6 || v->type == 7) {
        condition(c, !v->payload0.present || (v->payload0.value >= -8388608 && v->payload0.value <= 8388608), 4);
        condition(c, !v->payload1.present || (v->payload1.value >= -8388608 && v->payload1.value <= 8388608), 5);
    }
    if (v->type >= 2 && v->type <= 4)
        condition(c, !v->payload1.present || (v->payload1.value >= 0 && v->payload1.value <= 1), 5);
    if (v->type == 4)
        condition(c, !v->payload0.present || scalar(v->payload0.value), 4);
}

static void frame(cursor *c, const gui_record_f *s, gui_record_f *d)
{
    const gui_record_f *v;
    FIELD(N(frame_id,uint16_t,1,8192,0));
    FIELD(N(generation,uint16_t,0,65535,0));
    FIELD(N(frontier,uint16_t,0,2048,0));
    FIELD(N(width,uint16_t,1,9999,0));
    FIELD(N(height,uint16_t,1,9999,0));
    FIELD(N(dpr256,uint16_t,1,65535,0));
    FIELD(O(sync_ns,uint64_t,0,U64MAX));
    FIELD(O(record_end_ns,uint64_t,0,U64MAX));
    FIELD(O(present_call_ns,uint64_t,0,U64MAX));
    FIELD(O(present_return_ns,uint64_t,0,U64MAX));
    FIELD(O(present_queue_ns,uint64_t,0,U64MAX));
    FIELD(O(fence_ns,uint64_t,0,U64MAX));
    FIELD(O(wait_begin_ns,uint64_t,0,U64MAX));
    FIELD(O(last_unsignaled_ns,uint64_t,0,U64MAX));
    FIELD(O(complete_ns,uint64_t,0,U64MAX));
    FIELD(N(status,uint8_t,0,7,0));
    FIELD(N(context_matches,uint8_t,0,1,0));
    FIELD(H(state_digest));
    FIELD(O(optional_gpu_elapsed_ns,uint64_t,0,U64MAX));
    LAST(N(gpu_status,uint8_t,0,4,0));
    if (c->result.code != GUI_RECORD_OK) return;
    v = c->input ? d : s;
    condition(c, v->gpu_status != 3 || v->optional_gpu_elapsed_ns.present, 18);
    condition(c, v->gpu_status > 1 || !v->optional_gpu_elapsed_ns.present, 18);
    if (v->status != 2) return;
    condition(c, v->sync_ns.present, 6);
    condition(c, v->record_end_ns.present, 7);
    condition(c, v->fence_ns.present, 11);
    condition(c, v->wait_begin_ns.present, 12);
    condition(c, v->complete_ns.present, 14);
    condition(c, v->context_matches == 1, 16);
    if (c->result.code != GUI_RECORD_OK) return;
    condition(c, v->sync_ns.value <= v->record_end_ns.value, 7);
    condition(c, v->record_end_ns.value <= v->fence_ns.value, 11);
    condition(c, v->fence_ns.value <= v->wait_begin_ns.value, 12);
    condition(c, v->wait_begin_ns.value <= v->complete_ns.value, 14);
    condition(c, !v->last_unsignaled_ns.present ||
        (v->wait_begin_ns.value <= v->last_unsignaled_ns.value && v->last_unsignaled_ns.value <= v->complete_ns.value), 13);
    condition(c, v->present_call_ns.present == v->present_return_ns.present, 8);
    if (v->present_call_ns.present && v->present_return_ns.present) {
        condition(c, v->record_end_ns.value <= v->present_call_ns.value, 8);
        condition(c, v->present_call_ns.value <= v->present_return_ns.value, 9);
        condition(c, v->present_return_ns.value <= v->fence_ns.value, 11);
    }
}

static void checkpoint(cursor *c, const gui_record_c *s, gui_record_c *d)
{
    const gui_record_c *v;
    FIELD(N(checkpoint_id,uint8_t,1,128,0));
    FIELD(O(epoch,uint8_t,0,4));
    FIELD(N(event_id,uint16_t,0,2048,0));
    FIELD(N(generation,uint16_t,0,65535,0));
    FIELD(O(frame_id,uint16_t,1,8192));
    FIELD(N(observed_ns,uint64_t,0,U64MAX,0));
    FIELD(LIT(state.scene,"CDW"));
    FIELD(N(reason,uint8_t,0,7,2));
    FIELD(H(state_digest));
    mark(c);
    c->separator = '\n';
    state(c, c->input ? NULL : &s->state, c->input ? &d->state : NULL);
    if (c->result.code != GUI_RECORD_OK) return;
    v = c->input ? d : s;
    condition(c, (v->reason != 3 && v->reason != 4 && v->reason != 7) || v->frame_id.present, 4);
}

static void accounting(cursor *c, const gui_record_p *s, gui_record_p *d)
{
    const gui_record_p *v;
    int cpu, ru, cycles, instructions;
    FIELD(N(epoch,uint8_t,0,4,0));
    FIELD(N(kind,uint8_t,0,1,0));
    FIELD(N(planned_begin_ns,uint64_t,0,U64MAX,0));
    FIELD(N(planned_end_ns,uint64_t,0,U64MAX,0));
    FIELD(O(begin_ns,uint64_t,0,U64MAX));
    FIELD(O(end_ns,uint64_t,0,U64MAX));
    FIELD(O(cpu_begin_read_ns,uint64_t,0,U64MAX));
    FIELD(O(cpu_begin_ns,uint64_t,0,U64MAX));
    FIELD(O(cpu_end_read_ns,uint64_t,0,U64MAX));
    FIELD(O(cpu_end_ns,uint64_t,0,U64MAX));
    FIELD(O(ru_begin_read_ns,uint64_t,0,U64MAX));
    FIELD(O(ru_end_read_ns,uint64_t,0,U64MAX));
    FIELD(O(user_begin_ns,uint64_t,0,U64MAX));
    FIELD(O(user_end_ns,uint64_t,0,U64MAX));
    FIELD(O(system_begin_ns,uint64_t,0,U64MAX));
    FIELD(O(system_end_ns,uint64_t,0,U64MAX));
    FIELD(O(minflt_begin,uint64_t,0,U64MAX));
    FIELD(O(minflt_end,uint64_t,0,U64MAX));
    FIELD(O(majflt_begin,uint64_t,0,U64MAX));
    FIELD(O(majflt_end,uint64_t,0,U64MAX));
    FIELD(O(nvcsw_begin,uint64_t,0,U64MAX));
    FIELD(O(nvcsw_end,uint64_t,0,U64MAX));
    FIELD(O(nivcsw_begin,uint64_t,0,U64MAX));
    FIELD(O(nivcsw_end,uint64_t,0,U64MAX));
    FIELD(O(cycles_begin_read_ns,uint64_t,0,U64MAX));
    FIELD(O(cycles_end_read_ns,uint64_t,0,U64MAX));
    FIELD(O(cycles_begin_raw,uint64_t,0,U64MAX));
    FIELD(O(cycles_end_raw,uint64_t,0,U64MAX));
    FIELD(O(cycles_begin_enabled_ns,uint64_t,0,U64MAX));
    FIELD(O(cycles_end_enabled_ns,uint64_t,0,U64MAX));
    FIELD(O(cycles_begin_running_ns,uint64_t,0,U64MAX));
    FIELD(O(cycles_end_running_ns,uint64_t,0,U64MAX));
    FIELD(N(cycles_status,uint8_t,0,5,0));
    FIELD(N(cycles_errno,uint32_t,0,2147483647,0));
    FIELD(O(instructions_begin_read_ns,uint64_t,0,U64MAX));
    FIELD(O(instructions_end_read_ns,uint64_t,0,U64MAX));
    FIELD(O(instructions_begin_raw,uint64_t,0,U64MAX));
    FIELD(O(instructions_end_raw,uint64_t,0,U64MAX));
    FIELD(O(instructions_begin_enabled_ns,uint64_t,0,U64MAX));
    FIELD(O(instructions_end_enabled_ns,uint64_t,0,U64MAX));
    FIELD(O(instructions_begin_running_ns,uint64_t,0,U64MAX));
    FIELD(O(instructions_end_running_ns,uint64_t,0,U64MAX));
    FIELD(N(instructions_status,uint8_t,0,5,0));
    FIELD(N(instructions_errno,uint32_t,0,2147483647,0));
    FIELD(N(perf_scope,uint8_t,0,1,0));
    FIELD(N(exclude_kernel,uint8_t,0,1,0));
    FIELD(N(exclude_hv,uint8_t,0,1,0));
    FIELD(N(receipt_count,uint64_t,0,U64MAX,0));
    FIELD(N(event_count,uint64_t,0,U64MAX,0));
    FIELD(N(primary_count,uint64_t,0,U64MAX,0));
    FIELD(N(applied_count,uint64_t,0,U64MAX,0));
    FIELD(N(superseded_count,uint64_t,0,U64MAX,0));
    FIELD(N(completed_count,uint64_t,0,U64MAX,0));
    FIELD(N(deadline_miss_count,uint64_t,0,U64MAX,0));
    FIELD(N(late_post_count,uint64_t,0,U64MAX,0));
    FIELD(N(frame_count,uint64_t,0,U64MAX,0));
    FIELD(N(present_count,uint64_t,0,U64MAX,0));
    FIELD(N(work_count,uint64_t,0,U64MAX,0));
    FIELD(N(cpu_status,uint8_t,0,4,0));
    FIELD(N(ru_status,uint8_t,0,4,0));
    FIELD(N(eligibility,uint8_t,0,2,0));
    LAST(N(stop_reason,uint8_t,0,11,2));
    if (c->result.code != GUI_RECORD_OK) return;
    v = c->input ? d : s;
    cpu = v->begin_ns.present && v->end_ns.present && v->cpu_begin_read_ns.present &&
        v->cpu_begin_ns.present && v->cpu_end_read_ns.present && v->cpu_end_ns.present;
    ru = v->ru_begin_read_ns.present && v->ru_end_read_ns.present &&
        v->user_begin_ns.present && v->user_end_ns.present &&
        v->system_begin_ns.present && v->system_end_ns.present &&
        v->minflt_begin.present && v->minflt_end.present &&
        v->majflt_begin.present && v->majflt_end.present &&
        v->nvcsw_begin.present && v->nvcsw_end.present &&
        v->nivcsw_begin.present && v->nivcsw_end.present;
    cycles = v->cycles_begin_read_ns.present && v->cycles_end_read_ns.present &&
        v->cycles_begin_raw.present && v->cycles_end_raw.present &&
        v->cycles_begin_enabled_ns.present && v->cycles_end_enabled_ns.present &&
        v->cycles_begin_running_ns.present && v->cycles_end_running_ns.present;
    instructions = v->instructions_begin_read_ns.present && v->instructions_end_read_ns.present &&
        v->instructions_begin_raw.present && v->instructions_end_raw.present &&
        v->instructions_begin_enabled_ns.present && v->instructions_end_enabled_ns.present &&
        v->instructions_begin_running_ns.present && v->instructions_end_running_ns.present;
    condition(c, cycles || (v->cycles_status != 1 && v->cycles_status != 5), 32);
    condition(c, instructions || (v->instructions_status != 1 && v->instructions_status != 5), 42);
    condition(c, cpu || (v->cpu_status != 1 && v->eligibility == 2), 58);
    condition(c, ru || (v->ru_status != 1 && v->eligibility == 2), 59);
}

static const char *const metadata_keys[84] = {
    "format", "run_id", "cohort", "process_id", "block", "library", "scene",
    "dpr256", "pid", "main_tid", "render_tid", "observer_tid", "tick_tid",
    "clock_id", "clockres_ns", "boot_id", "clockns_dev", "clockns_ino",
    "start_ns", "end_ns", "egl_display", "egl_context", "context_lifetime",
    "egl_config_id", "context_verified_ns", "present_mode", "gpu_query_mode",
    "gpu_query_scope", "perf_inherit", "perf_inherit_thread", "perf_exclude_kernel",
    "perf_exclude_hv", "perf_coverage_id", "manifest_sha256", "input_sha256",
    "font_sha256", "fixture_sha256", "renderer_sha256", "source_sha256",
    "event_rows", "receipt_rows", "frame_rows", "checkpoint_rows", "epoch_rows",
    "environment_rows", "error_rows", "final_generation", "exit_status", "stop_reason",
    "egl_version_bytes", "egl_version.0", "egl_version.1", "egl_version.2", "egl_version.3",
    "gl_version_bytes", "gl_version.0", "gl_version.1", "gl_version.2", "gl_version.3",
    "gl_vendor_bytes", "gl_vendor.0", "gl_vendor.1", "gl_vendor.2", "gl_vendor.3",
    "gl_renderer_bytes", "gl_renderer.0", "gl_renderer.1", "gl_renderer.2", "gl_renderer.3",
    "timer_extension_bytes", "timer_extension.0", "timer_extension.1", "timer_extension.2", "timer_extension.3",
    "callback_units_bytes", "callback_units.0", "callback_units.1", "callback_units.2", "callback_units.3",
    "quantization_bytes", "quantization.0", "quantization.1", "quantization.2", "quantization.3"
};

static void metadata(cursor *c, const gui_record_m *s, gui_record_m *d)
{
    gui_record_m_key key;
    uint64_t lo = 0, hi = U64MAX;
    unsigned width = 0;
    size_t i;
    span v;
    mark(c);
    if (c->input) {
        v = take(c);
        for (i = 0; i < 84; ++i)
            if (strlen(metadata_keys[i]) == v.length && !memcmp(metadata_keys[i], v.data, v.length)) break;
        if (i == 84) { fail_at(c, GUI_RECORD_RANGE, c->start); return; }
        d->key = (gui_record_m_key)i;
        key = d->key;
    } else {
        key = s->key;
        if ((unsigned)key >= 84) { fail_at(c, GUI_RECORD_RANGE, c->pos); return; }
        for (i = 0; metadata_keys[key][i]; ++i) put(c, metadata_keys[key][i]);
        finish(c);
    }
    mark(c);
    c->separator = '\n';
    switch (key) {
    case GUI_RECORD_M_RUN_ID: case GUI_RECORD_M_BOOT_ID:
        hex_bytes(c, c->input ? NULL : s->value.h32, c->input ? d->value.h32 : NULL, 16); return;
    case GUI_RECORD_M_MANIFEST_SHA256: case GUI_RECORD_M_INPUT_SHA256:
    case GUI_RECORD_M_FONT_SHA256: case GUI_RECORD_M_FIXTURE_SHA256:
    case GUI_RECORD_M_RENDERER_SHA256: case GUI_RECORD_M_SOURCE_SHA256:
        hex_bytes(c, c->input ? NULL : s->value.h64, c->input ? d->value.h64 : NULL, 32); return;
    case GUI_RECORD_M_EGL_DISPLAY: case GUI_RECORD_M_EGL_CONTEXT: case GUI_RECORD_M_CONTEXT_LIFETIME:
        H(value.h16); return;
    case GUI_RECORD_M_COHORT: LIT(value.literal,"PD"); return;
    case GUI_RECORD_M_LIBRARY: LIT(value.literal,"RQI"); return;
    case GUI_RECORD_M_SCENE: LIT(value.literal,"CDW"); return;
    case GUI_RECORD_M_BLOCK: O(value.optional_number,uint64_t,1,12); return;
    case GUI_RECORD_M_TICK_TID: O(value.optional_number,uint64_t,0,U64MAX); return;
    case GUI_RECORD_M_PERF_COVERAGE_ID: O(value.optional_number,uint64_t,1,99); return;
    case GUI_RECORD_M_EXIT_STATUS: O(value.optional_number,uint64_t,0,255); return;
    case GUI_RECORD_M_TIMER_EXTENSION_BYTES: O(value.optional_number,uint64_t,0,160); return;
    case GUI_RECORD_M_TIMER_EXTENSION_0: case GUI_RECORD_M_TIMER_EXTENSION_1:
    case GUI_RECORD_M_TIMER_EXTENSION_2: case GUI_RECORD_M_TIMER_EXTENSION_3:
        OB(value.optional_chunk,40); return;
    case GUI_RECORD_M_EGL_VERSION_0: case GUI_RECORD_M_EGL_VERSION_1:
    case GUI_RECORD_M_EGL_VERSION_2: case GUI_RECORD_M_EGL_VERSION_3:
    case GUI_RECORD_M_GL_VERSION_0: case GUI_RECORD_M_GL_VERSION_1:
    case GUI_RECORD_M_GL_VERSION_2: case GUI_RECORD_M_GL_VERSION_3:
    case GUI_RECORD_M_GL_VENDOR_0: case GUI_RECORD_M_GL_VENDOR_1:
    case GUI_RECORD_M_GL_VENDOR_2: case GUI_RECORD_M_GL_VENDOR_3:
    case GUI_RECORD_M_GL_RENDERER_0: case GUI_RECORD_M_GL_RENDERER_1:
    case GUI_RECORD_M_GL_RENDERER_2: case GUI_RECORD_M_GL_RENDERER_3:
    case GUI_RECORD_M_CALLBACK_UNITS_0: case GUI_RECORD_M_CALLBACK_UNITS_1:
    case GUI_RECORD_M_CALLBACK_UNITS_2: case GUI_RECORD_M_CALLBACK_UNITS_3:
    case GUI_RECORD_M_QUANTIZATION_0: case GUI_RECORD_M_QUANTIZATION_1:
    case GUI_RECORD_M_QUANTIZATION_2: case GUI_RECORD_M_QUANTIZATION_3:
        B(value.chunk,40,0); return;
    case GUI_RECORD_M_FORMAT: lo = hi = 12401; break;
    case GUI_RECORD_M_CLOCK_ID: lo = hi = 1; break;
    case GUI_RECORD_M_PROCESS_ID: hi = 233; break;
    case GUI_RECORD_M_DPR256: lo = 1; hi = 65535; break;
    case GUI_RECORD_M_EGL_CONFIG_ID: hi = UINT32_MAX; break;
    case GUI_RECORD_M_PRESENT_MODE: case GUI_RECORD_M_GPU_QUERY_MODE:
    case GUI_RECORD_M_GPU_QUERY_SCOPE: case GUI_RECORD_M_PERF_INHERIT:
    case GUI_RECORD_M_PERF_INHERIT_THREAD: case GUI_RECORD_M_PERF_EXCLUDE_KERNEL:
    case GUI_RECORD_M_PERF_EXCLUDE_HV: hi = 1; break;
    case GUI_RECORD_M_EVENT_ROWS: hi = 2048; break;
    case GUI_RECORD_M_RECEIPT_ROWS: case GUI_RECORD_M_FRAME_ROWS: hi = 8192; break;
    case GUI_RECORD_M_CHECKPOINT_ROWS: case GUI_RECORD_M_ENVIRONMENT_ROWS: hi = 128; break;
    case GUI_RECORD_M_EPOCH_ROWS: hi = 5; break;
    case GUI_RECORD_M_ERROR_ROWS: hi = 64; break;
    case GUI_RECORD_M_FINAL_GENERATION: hi = 65535; break;
    case GUI_RECORD_M_STOP_REASON: hi = 11; width = 2; break;
    case GUI_RECORD_M_EGL_VERSION_BYTES: case GUI_RECORD_M_GL_VERSION_BYTES:
    case GUI_RECORD_M_GL_VENDOR_BYTES: case GUI_RECORD_M_GL_RENDERER_BYTES:
    case GUI_RECORD_M_CALLBACK_UNITS_BYTES: case GUI_RECORD_M_QUANTIZATION_BYTES: hi = 160; break;
    case GUI_RECORD_M_PID: case GUI_RECORD_M_MAIN_TID: case GUI_RECORD_M_RENDER_TID:
    case GUI_RECORD_M_OBSERVER_TID: case GUI_RECORD_M_CLOCKRES_NS:
    case GUI_RECORD_M_CLOCKNS_DEV: case GUI_RECORD_M_CLOCKNS_INO:
    case GUI_RECORD_M_START_NS: case GUI_RECORD_M_END_NS: case GUI_RECORD_M_CONTEXT_VERIFIED_NS: break;
    default: fail_at(c, GUI_RECORD_RANGE, c->pos); return;
    }
    N(value.number,uint64_t,lo,hi,width);
}

static void error_row(cursor *c, const gui_record_l *s, gui_record_l *d)
{
    FIELD(N(sequence,uint8_t,1,64,0));
    FIELD(N(observed_ns,uint64_t,0,U64MAX,0));
    FIELD(N(severity,uint8_t,0,2,0));
    FIELD(N(code,uint8_t,0,11,2));
    FIELD(O(epoch,uint8_t,0,4));
    FIELD(O(event_id,uint16_t,0,2048));
    FIELD(O(frame_id,uint16_t,1,8192));
    FIELD(N(error_number,uint32_t,0,2147483647,0));
    LAST(B(detail,80,0));
}

static void environment(cursor *c, const gui_record_v *s, gui_record_v *d)
{
    const gui_record_v *v;
    FIELD(N(sample_id,uint8_t,1,128,0));
    FIELD(O(epoch,uint8_t,0,4));
    FIELD(N(edge,uint8_t,0,2,0));
    FIELD(N(sample_ns,uint64_t,0,U64MAX,0));
    FIELD(N(scope,uint8_t,0,3,0));
    FIELD(N(metric,uint8_t,1,8,2));
    FIELD(O(tid,uint64_t,0,U64MAX));
    FIELD(S(value,int64_t,INT64_MIN,INT64_MAX));
    FIELD(N(unit,uint8_t,0,5,0));
    FIELD(N(status,uint8_t,0,4,0));
    FIELD(N(error_number,uint32_t,0,2147483647,0));
    FIELD(N(source_id,uint8_t,1,99,0));
    LAST(O(auxiliary,uint64_t,0,U64MAX));
    if (c->result.code != GUI_RECORD_OK) return;
    v = c->input ? d : s;
    condition(c, v->status != 1 || v->value.present, 7);
}

size_t gui_record_row_cap(gui_record_family family)
{
    switch (family) {
    case GUI_RECORD_E: return 200;
    case GUI_RECORD_A: return 96;
    case GUI_RECORD_F: return 272;
    case GUI_RECORD_C: return 2048;
    case GUI_RECORD_P: return 4096;
    case GUI_RECORD_M: return 128;
    case GUI_RECORD_L: case GUI_RECORD_V: return 256;
    default: return 0;
    }
}

static unsigned field_count(gui_record_family family)
{
    switch (family) {
    case GUI_RECORD_E: return 19;
    case GUI_RECORD_A: return 10;
    case GUI_RECORD_F: return 20;
    case GUI_RECORD_C: return 10;
    case GUI_RECORD_P: return 62;
    case GUI_RECORD_M: return 2;
    case GUI_RECORD_L: return 9;
    case GUI_RECORD_V: return 13;
    default: return 0;
    }
}

static void row(cursor *c, gui_record_family family, const gui_record *s, gui_record *d)
{
    switch (family) {
    case GUI_RECORD_E: event(c, s ? &s->value.e : NULL, d ? &d->value.e : NULL); break;
    case GUI_RECORD_A: receipt(c, s ? &s->value.a : NULL, d ? &d->value.a : NULL); break;
    case GUI_RECORD_F: frame(c, s ? &s->value.f : NULL, d ? &d->value.f : NULL); break;
    case GUI_RECORD_C: checkpoint(c, s ? &s->value.c : NULL, d ? &d->value.c : NULL); break;
    case GUI_RECORD_P: accounting(c, s ? &s->value.p : NULL, d ? &d->value.p : NULL); break;
    case GUI_RECORD_M: metadata(c, s ? &s->value.m : NULL, d ? &d->value.m : NULL); break;
    case GUI_RECORD_L: error_row(c, s ? &s->value.l : NULL, d ? &d->value.l : NULL); break;
    case GUI_RECORD_V: environment(c, s ? &s->value.v : NULL, d ? &d->value.v : NULL); break;
    default: fail_at(c, GUI_RECORD_ARGUMENT, 0); break;
    }
}

static cursor new_cursor(void)
{
    cursor c;
    memset(&c, 0, sizeof c);
    c.field = UINT_MAX;
    c.result.field = UINT_MAX;
    c.separator = '\t';
    return c;
}

static gui_record_result result(cursor *c)
{
    if (c->result.code == GUI_RECORD_OK) c->result.bytes = c->pos;
    return c->result;
}

gui_record_result gui_record_encode(const gui_record *record, char *buffer, size_t capacity)
{
    cursor c = new_cursor();
    size_t cap;
    if (!record || !buffer || !(cap = gui_record_row_cap(record->family))) {
        fail_at(&c, GUI_RECORD_ARGUMENT, 0); return result(&c);
    }
    c.output = buffer;
    c.capacity = capacity < cap ? capacity : cap;
    row(&c, record->family, record, NULL);
    if (c.result.code == GUI_RECORD_BUFFER && capacity >= cap) c.result.code = GUI_RECORD_ROW_LIMIT;
    return result(&c);
}

gui_record_result gui_record_decode(gui_record_family family, const char *input,
    size_t length, gui_record *record)
{
    cursor c = new_cursor();
    size_t i, cap = gui_record_row_cap(family);
    unsigned fields = 1;
    if (!input || !record || !cap) { fail_at(&c, GUI_RECORD_ARGUMENT, 0); return result(&c); }
    if (length > cap) { fail_at(&c, GUI_RECORD_ROW_LIMIT, cap); return result(&c); }
    if (!length || input[length-1] != '\n') {
        fail_at(&c, GUI_RECORD_SYNTAX, length); return result(&c);
    }
    for (i = 0; i < length; ++i) {
        unsigned char ch = (unsigned char)input[i];
        if (!ch || ch == '\r' || (ch == '\n' && i != length-1) || ch >= 128) {
            fail_at(&c, GUI_RECORD_SYNTAX, i); return result(&c);
        }
        if (ch == '\t') ++fields;
    }
    if (fields != field_count(family)) { fail_at(&c, GUI_RECORD_FIELD_COUNT, 0); return result(&c); }
    c.input = input;
    c.length = length;
    record->family = family;
    row(&c, family, NULL, record);
    if (c.result.code == GUI_RECORD_OK && c.pos != length) fail_at(&c, GUI_RECORD_SYNTAX, c.pos);
    return result(&c);
}

gui_record_result gui_record_state_encode(const gui_record_state *value, char *buffer, size_t capacity)
{
    cursor c = new_cursor();
    if (!value || !buffer) { fail_at(&c, GUI_RECORD_ARGUMENT, 0); return result(&c); }
    c.output = buffer;
    c.capacity = capacity;
    c.separator = 0;
    state(&c, value, NULL);
    return result(&c);
}
