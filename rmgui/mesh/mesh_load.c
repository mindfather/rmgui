/* mesh_load.c — bounded GLB parsing with transactional model ownership. */
#include "mesh_large.h"
#include "image.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define JSON_BYTES 131072u
#define JSON_TOKENS 16384u
#define JSON_DEPTH 32u
#define JSON_MEMBERS 256u
#define DATA_RECORDS 128u
#define PNG_BYTES 1048576u
#define PNG_DIMENSION 1024u
#define PNG_PIXELS 1048576u

_Static_assert(sizeof(float) == sizeof(uint32_t) && FLT_RADIX == 2 &&
               FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128, "mesh requires binary32");

typedef enum { J_OBJECT, J_ARRAY, J_STRING, J_NUMBER, J_TRUE, J_FALSE, J_NULL } json_kind;
typedef struct {
    size_t start, length;
    unsigned next, count;
    json_kind kind;
    double number;
} json_token;
typedef struct {
    size_t offset, length, stride;
    unsigned target;
} mesh_view;
typedef struct {
    size_t offset, stride, count;
    unsigned components, component, view;
} mesh_accessor;
typedef struct {
    rmgui_mesh_large_model_t model;
    int large;
    char json[JSON_BYTES + 1];
    json_token tokens[JSON_TOKENS];
    unsigned token_count;
    size_t cursor, json_length;
    rmgui_mesh_result_t error;
    const uint8_t *bin;
    size_t bin_length, buffer_length;
    mesh_view views[DATA_RECORDS];
    mesh_accessor accessors[DATA_RECORDS];
    unsigned view_count, accessor_count;
    unsigned mesh_primitives[RMGUI_MESH_MAX_PRIMITIVES];
} mesh_reader;

static uint32_t little32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t big32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 |
           (uint32_t)p[2] << 8 | p[3];
}

static int refuse(mesh_reader *r, rmgui_mesh_result_t error)
{
    if (r->error == RMGUI_MESH_OK)
        r->error = error;
    return 0;
}

static void whitespace(mesh_reader *r)
{
    while (r->cursor < r->json_length) {
        char c = r->json[r->cursor];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
            break;
        ++r->cursor;
    }
}

static int hex4(mesh_reader *r, unsigned *value)
{
    unsigned n = 0;
    if (r->json_length - r->cursor < 4)
        return refuse(r, RMGUI_MESH_INVALID);
    for (unsigned i = 0; i < 4; ++i) {
        unsigned c = (unsigned char)r->json[r->cursor++];
        unsigned digit;
        if (c >= '0' && c <= '9') digit = c - '0';
        else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
        else return refuse(r, RMGUI_MESH_INVALID);
        n = n * 16 + digit;
    }
    *value = n;
    return 1;
}

static void put_utf8(char *s, size_t *out, unsigned code)
{
    if (code < 0x80) s[(*out)++] = (char)code;
    else if (code < 0x800) {
        s[(*out)++] = (char)(0xc0 | (code >> 6));
        s[(*out)++] = (char)(0x80 | (code & 63));
    } else if (code < 0x10000) {
        s[(*out)++] = (char)(0xe0 | (code >> 12));
        s[(*out)++] = (char)(0x80 | ((code >> 6) & 63));
        s[(*out)++] = (char)(0x80 | (code & 63));
    } else {
        s[(*out)++] = (char)(0xf0 | (code >> 18));
        s[(*out)++] = (char)(0x80 | ((code >> 12) & 63));
        s[(*out)++] = (char)(0x80 | ((code >> 6) & 63));
        s[(*out)++] = (char)(0x80 | (code & 63));
    }
}

static int string_token(mesh_reader *r, unsigned id)
{
    json_token *t = &r->tokens[id];
    size_t out = ++r->cursor;
    t->start = out;
    t->kind = J_STRING;
    while (r->cursor < r->json_length) {
        unsigned c = (unsigned char)r->json[r->cursor++];
        if (c == '"') {
            t->length = out - t->start;
            return 1;
        }
        if (c < 32)
            return refuse(r, RMGUI_MESH_INVALID);
        if (c == '\\') {
            if (r->cursor == r->json_length)
                return refuse(r, RMGUI_MESH_INVALID);
            c = (unsigned char)r->json[r->cursor++];
            switch (c) {
            case '"': case '\\': case '/': break;
            case 'b': c = 8; break;
            case 'f': c = 12; break;
            case 'n': c = 10; break;
            case 'r': c = 13; break;
            case 't': c = 9; break;
            case 'u': {
                unsigned code, low;
                if (!hex4(r, &code)) return 0;
                if (code >= 0xd800 && code <= 0xdbff) {
                    if (r->json_length - r->cursor < 6 ||
                        r->json[r->cursor] != '\\' || r->json[r->cursor + 1] != 'u')
                        return refuse(r, RMGUI_MESH_INVALID);
                    r->cursor += 2;
                    if (!hex4(r, &low)) return 0;
                    if (low < 0xdc00 || low > 0xdfff)
                        return refuse(r, RMGUI_MESH_INVALID);
                    code = 0x10000 + ((code - 0xd800) << 10) + low - 0xdc00;
                } else if (code >= 0xdc00 && code <= 0xdfff)
                    return refuse(r, RMGUI_MESH_INVALID);
                put_utf8(r->json, &out, code);
                continue;
            }
            default: return refuse(r, RMGUI_MESH_INVALID);
            }
        } else if (c >= 128) {
            unsigned code, extra, minimum;
            if (c >= 0xc2 && c <= 0xdf) { code = c & 31; extra = 1; minimum = 0x80; }
            else if (c >= 0xe0 && c <= 0xef) { code = c & 15; extra = 2; minimum = 0x800; }
            else if (c >= 0xf0 && c <= 0xf4) { code = c & 7; extra = 3; minimum = 0x10000; }
            else return refuse(r, RMGUI_MESH_INVALID);
            if (r->json_length - r->cursor < extra)
                return refuse(r, RMGUI_MESH_INVALID);
            for (unsigned k = 0; k < extra; ++k) {
                unsigned b = (unsigned char)r->json[r->cursor++];
                if ((b & 0xc0) != 0x80) return refuse(r, RMGUI_MESH_INVALID);
                code = (code << 6) | (b & 63);
            }
            if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff))
                return refuse(r, RMGUI_MESH_INVALID);
            put_utf8(r->json, &out, code);
            continue;
        }
        r->json[out++] = (char)c;
    }
    return refuse(r, RMGUI_MESH_INVALID);
}

static int digit(char c) { return c >= '0' && c <= '9'; }

static int number_token(mesh_reader *r, unsigned id)
{
    size_t start = r->cursor, p = start;
    int negative = 0, exponent = 0, fraction = 0, exponent_negative = 0;
    long double value = 0;
    if (r->json[p] == '-') { negative = 1; ++p; }
    if (p == r->json_length || !digit(r->json[p]))
        return refuse(r, RMGUI_MESH_INVALID);
    if (r->json[p] == '0') ++p;
    else while (p < r->json_length && digit(r->json[p])) ++p;
    if (p < r->json_length && r->json[p] == '.') {
        ++p;
        size_t first = p;
        while (p < r->json_length && digit(r->json[p])) { ++fraction; ++p; }
        if (first == p) return refuse(r, RMGUI_MESH_INVALID);
    }
    size_t mantissa_end = p;
    if (p < r->json_length && (r->json[p] == 'e' || r->json[p] == 'E')) {
        ++p;
        if (p < r->json_length && (r->json[p] == '+' || r->json[p] == '-'))
            exponent_negative = r->json[p++] == '-';
        size_t first = p;
        while (p < r->json_length && digit(r->json[p])) {
            if (exponent < 10000) exponent = exponent * 10 + r->json[p] - '0';
            ++p;
        }
        if (first == p) return refuse(r, RMGUI_MESH_INVALID);
    }
    if (p - start > 128) return refuse(r, RMGUI_MESH_LIMIT);
    for (size_t k = start + (size_t)negative; k < mantissa_end; ++k)
        if (r->json[k] != '.') value = value * 10 + r->json[k] - '0';
    if (exponent_negative) exponent = -exponent;
    exponent -= fraction;
    if (value != 0 && exponent != 0) {
        if (exponent > 400) return refuse(r, RMGUI_MESH_INVALID);
        if (exponent < -400) value = 0;
        else value *= powl(10.0L, (long double)exponent);
    }
    if (negative) value = -value;
    if (!isfinite(value) || fabsl(value) > FLT_MAX)
        return refuse(r, RMGUI_MESH_INVALID);
    r->tokens[id].kind = J_NUMBER;
    r->tokens[id].number = (double)value;
    r->cursor = p;
    return 1;
}

static int same_string(const mesh_reader *r, unsigned a, unsigned b)
{
    const json_token *x = &r->tokens[a], *y = &r->tokens[b];
    return x->length == y->length &&
           memcmp(r->json + x->start, r->json + y->start, x->length) == 0;
}

static unsigned parse_value(mesh_reader *r, unsigned depth)
{
    whitespace(r);
    if (r->cursor == r->json_length) { refuse(r, RMGUI_MESH_INVALID); return 0; }
    if (r->token_count + 1 >= JSON_TOKENS) { refuse(r, RMGUI_MESH_LIMIT); return 0; }
    unsigned id = ++r->token_count;
    json_token *t = &r->tokens[id];
    char c = r->json[r->cursor];
    if (c == '{' || c == '[') {
        if (depth >= JSON_DEPTH) { refuse(r, RMGUI_MESH_LIMIT); return 0; }
        int object = c == '{';
        t->kind = object ? J_OBJECT : J_ARRAY;
        ++r->cursor;
        whitespace(r);
        char close = object ? '}' : ']';
        if (r->cursor < r->json_length && r->json[r->cursor] == close) ++r->cursor;
        else for (;;) {
            if (t->count == JSON_MEMBERS && object) { refuse(r, RMGUI_MESH_LIMIT); return 0; }
            unsigned key = 0;
            if (object) {
                if (r->cursor == r->json_length || r->json[r->cursor] != '"') {
                    refuse(r, RMGUI_MESH_INVALID); return 0;
                }
                key = parse_value(r, depth + 1);
                if (!key) return 0;
                for (unsigned prior = id + 1; prior < key; prior = r->tokens[prior + 1].next)
                    if (same_string(r, prior, key)) { refuse(r, RMGUI_MESH_INVALID); return 0; }
                whitespace(r);
                if (r->cursor == r->json_length || r->json[r->cursor++] != ':') {
                    refuse(r, RMGUI_MESH_INVALID); return 0;
                }
            }
            if (!parse_value(r, depth + 1)) return 0;
            ++t->count;
            whitespace(r);
            if (r->cursor == r->json_length) { refuse(r, RMGUI_MESH_INVALID); return 0; }
            c = r->json[r->cursor++];
            if (c == close) break;
            if (c != ',') { refuse(r, RMGUI_MESH_INVALID); return 0; }
            whitespace(r);
        }
    } else if (c == '"') {
        if (!string_token(r, id)) return 0;
    } else if (c == '-' || digit(c)) {
        if (!number_token(r, id)) return 0;
    } else {
        const char *literal;
        size_t length;
        if (c == 't') { literal = "true"; length = 4; t->kind = J_TRUE; }
        else if (c == 'f') { literal = "false"; length = 5; t->kind = J_FALSE; }
        else if (c == 'n') { literal = "null"; length = 4; t->kind = J_NULL; }
        else { refuse(r, RMGUI_MESH_INVALID); return 0; }
        if (r->json_length - r->cursor < length ||
            memcmp(r->json + r->cursor, literal, length) != 0) {
            refuse(r, RMGUI_MESH_INVALID); return 0;
        }
        r->cursor += length;
    }
    t->next = r->token_count + 1;
    return id;
}

static int text(const mesh_reader *r, unsigned id, const char *value)
{
    const json_token *t = &r->tokens[id];
    size_t length = strlen(value);
    return id && t->kind == J_STRING && t->length == length &&
           memcmp(r->json + t->start, value, length) == 0;
}

static unsigned member(const mesh_reader *r, unsigned object, const char *name)
{
    if (!object || r->tokens[object].kind != J_OBJECT) return 0;
    for (unsigned k = object + 1; k < r->tokens[object].next; k = r->tokens[k + 1].next)
        if (text(r, k, name)) return k + 1;
    return 0;
}

static int kind(mesh_reader *r, unsigned id, json_kind expected)
{
    return (id && r->tokens[id].kind == expected) || refuse(r, RMGUI_MESH_INVALID);
}

static int uint_value(mesh_reader *r, unsigned id, size_t *out)
{
    if (!kind(r, id, J_NUMBER)) return 0;
    double value = r->tokens[id].number;
    if (value < 0 || value > (r->large ? RMGUI_MESH_LARGE_MAX_BYTES : RMGUI_MESH_MAX_BYTES) ||
        floor(value) != value)
        return refuse(r, RMGUI_MESH_INVALID);
    *out = (size_t)value;
    return 1;
}

static int uint_member(mesh_reader *r, unsigned object, const char *name,
                       size_t fallback, size_t *out)
{
    unsigned id = member(r, object, name);
    if (!id) { *out = fallback; return 1; }
    return uint_value(r, id, out);
}

static int reference(mesh_reader *r, unsigned id, unsigned count, unsigned *out)
{
    size_t value;
    if (!uint_value(r, id, &value)) return 0;
    if (value >= count) return refuse(r, RMGUI_MESH_INVALID);
    *out = (unsigned)value;
    return 1;
}

static int array_count(mesh_reader *r, unsigned id, unsigned maximum, unsigned *out)
{
    if (!id) { *out = 0; return 1; }
    if (!kind(r, id, J_ARRAY)) return 0;
    if (r->tokens[id].count > maximum) return refuse(r, RMGUI_MESH_LIMIT);
    *out = r->tokens[id].count;
    return 1;
}

static unsigned element(const mesh_reader *r, unsigned array, unsigned index)
{
    if (!array || index >= r->tokens[array].count) return 0;
    unsigned id = array + 1;
    for (unsigned i = 0; i < index; ++i) id = r->tokens[id].next;
    return id;
}

static int floats(mesh_reader *r, unsigned array, float *out, unsigned count)
{
    if (!kind(r, array, J_ARRAY) || r->tokens[array].count != count)
        return refuse(r, RMGUI_MESH_INVALID);
    unsigned id = array + 1;
    for (unsigned i = 0; i < count; ++i, id = r->tokens[id].next) {
        if (!kind(r, id, J_NUMBER)) return 0;
        out[i] = (float)r->tokens[id].number;
        if (!isfinite(out[i])) return refuse(r, RMGUI_MESH_INVALID);
    }
    return 1;
}

static int normalized(mesh_reader *r, float *v, unsigned count)
{
    double squared = 0;
    for (unsigned i = 0; i < count; ++i) squared += (double)v[i] * v[i];
    if (!(squared > 0) || !isfinite(squared)) return refuse(r, RMGUI_MESH_INVALID);
    double length = sqrt(squared);
    for (unsigned i = 0; i < count; ++i) v[i] = (float)(v[i] / length);
    return 1;
}

static int name_copy(mesh_reader *r, unsigned id, char *out)
{
    if (!id) return 1;
    if (!kind(r, id, J_STRING)) return 0;
    const json_token *t = &r->tokens[id];
    if (t->length >= RMGUI_MESH_NAME_SIZE) return refuse(r, RMGUI_MESH_LIMIT);
    if (memchr(r->json + t->start, 0, t->length)) return refuse(r, RMGUI_MESH_INVALID);
    memcpy(out, r->json + t->start, t->length);
    out[t->length] = 0;
    return 1;
}

static int forbidden_features(mesh_reader *r)
{
    for (unsigned id = 1; id <= r->token_count; ++id) {
        if (r->tokens[id].kind != J_OBJECT) continue;
        for (unsigned key = id + 1; key < r->tokens[id].next; key = r->tokens[key + 1].next) {
            if (text(r, key, "uri") || text(r, key, "sparse"))
                return refuse(r, RMGUI_MESH_UNSUPPORTED);
        }
    }
    unsigned required = member(r, 1, "extensionsRequired");
    unsigned used = member(r, 1, "extensionsUsed");
    unsigned count;
    if (!array_count(r, required, JSON_MEMBERS, &count)) return 0;
    for (unsigned i = 0; i < count; ++i)
        if (!kind(r, element(r, required, i), J_STRING)) return 0;
    if (count) return refuse(r, RMGUI_MESH_UNSUPPORTED);
    if (!array_count(r, used, JSON_MEMBERS, &count)) return 0;
    for (unsigned i = 0; i < count; ++i)
        if (!kind(r, element(r, used, i), J_STRING)) return 0;
    unsigned skins = member(r, 1, "skins"), cameras = member(r, 1, "cameras");
    if (!array_count(r, skins, JSON_MEMBERS, &count)) return 0;
    if (count) return refuse(r, RMGUI_MESH_UNSUPPORTED);
    if (!array_count(r, cameras, JSON_MEMBERS, &count)) return 0;
    if (count) return refuse(r, RMGUI_MESH_UNSUPPORTED);
    return 1;
}

static int glb_chunks(mesh_reader *r, const uint8_t *bytes, size_t length)
{
    if (length < 20 || little32(bytes) != 0x46546c67u ||
        little32(bytes + 4) != 2 || little32(bytes + 8) != length)
        return refuse(r, RMGUI_MESH_INVALID);
    size_t offset = 12;
    unsigned chunks = 0;
    while (offset < length) {
        if (length - offset < 8) return refuse(r, RMGUI_MESH_INVALID);
        size_t size = little32(bytes + offset);
        uint32_t type = little32(bytes + offset + 4);
        offset += 8;
        if (size % 4 || size > length - offset) return refuse(r, RMGUI_MESH_INVALID);
        if (chunks == 0) {
            if (type != 0x4e4f534au || !size) return refuse(r, RMGUI_MESH_INVALID);
            if (size > JSON_BYTES) return refuse(r, RMGUI_MESH_LIMIT);
            memcpy(r->json, bytes + offset, size);
            r->json_length = size;
        } else if (type == 0x004e4942u) {
            if (r->bin || chunks != 1) return refuse(r, RMGUI_MESH_INVALID);
            r->bin = bytes + offset;
            r->bin_length = size;
        } else if (type == 0x4e4f534au) return refuse(r, RMGUI_MESH_INVALID);
        offset += size;
        ++chunks;
    }
    if (!parse_value(r, 0) || !kind(r, 1, J_OBJECT)) return 0;
    whitespace(r);
    if (r->cursor != r->json_length) return refuse(r, RMGUI_MESH_INVALID);
    unsigned asset = member(r, 1, "asset");
    if (!kind(r, asset, J_OBJECT)) return 0;
    if (!text(r, member(r, asset, "version"), "2.0"))
        return refuse(r, RMGUI_MESH_UNSUPPORTED);
    unsigned minimum = member(r, asset, "minVersion");
    if (minimum && !text(r, minimum, "2.0")) return refuse(r, RMGUI_MESH_UNSUPPORTED);
    return forbidden_features(r);
}

static int read_views(mesh_reader *r)
{
    unsigned buffers = member(r, 1, "buffers"), count;
    if (!array_count(r, buffers, 1, &count)) return 0;
    if (count != 1 || !r->bin) return refuse(r, RMGUI_MESH_INVALID);
    unsigned buffer = element(r, buffers, 0);
    if (!kind(r, buffer, J_OBJECT) ||
        !uint_value(r, member(r, buffer, "byteLength"), &r->buffer_length)) return 0;
    if (!r->buffer_length || r->buffer_length > r->bin_length ||
        r->bin_length - r->buffer_length > 3) return refuse(r, RMGUI_MESH_INVALID);
    for (size_t i = r->buffer_length; i < r->bin_length; ++i)
        if (r->bin[i] != 0) return refuse(r, RMGUI_MESH_INVALID);
    unsigned views = member(r, 1, "bufferViews");
    if (!array_count(r, views, DATA_RECORDS, &r->view_count)) return 0;
    for (unsigned i = 0; i < r->view_count; ++i) {
        unsigned object = element(r, views, i);
        mesh_view *v = &r->views[i];
        size_t buffer_index, target;
        if (!kind(r, object, J_OBJECT) ||
            !uint_value(r, member(r, object, "buffer"), &buffer_index) ||
            !uint_member(r, object, "byteOffset", 0, &v->offset) ||
            !uint_value(r, member(r, object, "byteLength"), &v->length) ||
            !uint_member(r, object, "byteStride", 0, &v->stride) ||
            !uint_member(r, object, "target", 0, &target)) return 0;
        if (buffer_index != 0 || !v->length || v->offset > r->buffer_length ||
            v->length > r->buffer_length - v->offset)
            return refuse(r, RMGUI_MESH_INVALID);
        if (v->stride && (v->stride < 4 || v->stride > 252 || v->stride % 4))
            return refuse(r, RMGUI_MESH_INVALID);
        if (target && target != 34962 && target != 34963)
            return refuse(r, RMGUI_MESH_INVALID);
        v->target = (unsigned)target;
    }
    return 1;
}

static int accessor_bounds(mesh_reader *r, unsigned object, mesh_accessor *a)
{
    size_t offset, component;
    if (!reference(r, member(r, object, "bufferView"), r->view_count, &a->view) ||
        !uint_member(r, object, "byteOffset", 0, &offset) ||
        !uint_value(r, member(r, object, "componentType"), &component) ||
        !uint_value(r, member(r, object, "count"), &a->count)) return 0;
    if (component != 5123 && component != 5126 && !(r->large && component == 5125))
        return refuse(r, RMGUI_MESH_UNSUPPORTED);
    a->component = (unsigned)component;
    unsigned type = member(r, object, "type");
    if (text(r, type, "SCALAR")) a->components = 1;
    else if (text(r, type, "VEC2")) a->components = 2;
    else if (text(r, type, "VEC3")) a->components = 3;
    else if (text(r, type, "VEC4")) a->components = 4;
    else return refuse(r, RMGUI_MESH_UNSUPPORTED);
    if ((component == 5123 || component == 5125) && a->components != 1)
        return refuse(r, RMGUI_MESH_UNSUPPORTED);
    unsigned norm = member(r, object, "normalized");
    if (norm && r->tokens[norm].kind != J_FALSE) {
        if (r->tokens[norm].kind != J_TRUE) return refuse(r, RMGUI_MESH_INVALID);
        return refuse(r, RMGUI_MESH_UNSUPPORTED);
    }
    mesh_view *v = &r->views[a->view];
    size_t width = component == 5123 ? 2 : 4;
    size_t size = width * a->components;
    a->stride = v->stride ? v->stride : size;
    if (!a->count || offset > v->length || size > v->length - offset ||
        a->stride < size || offset % width || (v->offset + offset) % width ||
        a->stride % width || (a->count - 1) > (v->length - offset - size) / a->stride)
        return refuse(r, RMGUI_MESH_INVALID);
    a->offset = v->offset + offset;
    for (unsigned bound = 0; bound < 2; ++bound) {
        unsigned id = member(r, object, bound ? "max" : "min");
        float values[4];
        if (id && !floats(r, id, values, a->components)) return 0;
        if (id && (component == 5123 || component == 5125))
            for (unsigned k = 0; k < a->components; ++k) {
                double value = r->tokens[element(r, id, k)].number;
                double maximum = component == 5123 ? 65535.0 : 4294967295.0;
                if (value < 0 || value > maximum || floor(value) != value)
                    return refuse(r, RMGUI_MESH_INVALID);
            }
    }
    unsigned lo = member(r, object, "min"), hi = member(r, object, "max");
    if (lo && hi)
        for (unsigned k = 0; k < a->components; ++k)
            if (r->tokens[element(r, lo, k)].number > r->tokens[element(r, hi, k)].number)
                return refuse(r, RMGUI_MESH_INVALID);
    return 1;
}

static int accessor_floats(mesh_reader *r, const mesh_accessor *a, size_t index, float *out)
{
    if (index >= a->count || a->component != 5126) return refuse(r, RMGUI_MESH_INVALID);
    const uint8_t *p = r->bin + a->offset + index * a->stride;
    for (unsigned k = 0; k < a->components; ++k) {
        uint32_t bits = little32(p + 4 * k);
        memcpy(&out[k], &bits, sizeof bits);
        if (!isfinite(out[k])) return refuse(r, RMGUI_MESH_INVALID);
    }
    return 1;
}

static unsigned accessor_index(const mesh_reader *r, const mesh_accessor *a, size_t index)
{
    const uint8_t *p = r->bin + a->offset + index * a->stride;
    return a->component == 5125 ? little32(p) : (unsigned)p[0] | (unsigned)p[1] << 8;
}

static int read_accessors(mesh_reader *r)
{
    unsigned array = member(r, 1, "accessors");
    if (!array_count(r, array, DATA_RECORDS, &r->accessor_count)) return 0;
    for (unsigned i = 0; i < r->accessor_count; ++i) {
        unsigned object = element(r, array, i);
        if (!kind(r, object, J_OBJECT) || !accessor_bounds(r, object, &r->accessors[i])) return 0;
        const mesh_accessor *a = &r->accessors[i];
        if (a->component == 5126) {
            float values[4];
            for (size_t j = 0; j < a->count; ++j)
                if (!accessor_floats(r, a, j, values)) return 0;
        }
    }
    return 1;
}

static int bounded_factor(mesh_reader *r, unsigned object, const char *name)
{
    unsigned id = member(r, object, name);
    if (!id) return 1;
    if (!kind(r, id, J_NUMBER)) return 0;
    return (r->tokens[id].number >= 0 && r->tokens[id].number <= 1) ||
           refuse(r, RMGUI_MESH_INVALID);
}

static int texture_extensions(mesh_reader *r, unsigned object)
{
    unsigned extensions = member(r, object, "extensions");
    if (!extensions) return 1;
    if (!kind(r, extensions, J_OBJECT)) return 0;
    for (unsigned id = extensions; id < r->tokens[extensions].next; ++id) {
        if (r->tokens[id].kind != J_OBJECT) continue;
        for (unsigned key = id + 1; key < r->tokens[id].next; key = r->tokens[key + 1].next) {
            const json_token *t = &r->tokens[key];
            if (t->length >= 7 && memcmp(r->json + t->start + t->length - 7, "Texture", 7) == 0)
                return refuse(r, RMGUI_MESH_UNSUPPORTED);
        }
    }
    return 1;
}

static int read_materials(mesh_reader *r)
{
    unsigned array = member(r, 1, "materials"), count;
    if (!array_count(r, array, RMGUI_MESH_MAX_MATERIALS, &count)) return 0;
    r->model.material_count = count;
    for (unsigned i = 0; i < count; ++i) {
        unsigned object = element(r, array, i);
        rmgui_mesh_material_t *m = &r->model.materials[i];
        if (!kind(r, object, J_OBJECT)) return 0;
        for (unsigned k = 0; k < 4; ++k) m->color[k] = 1;
        unsigned sided = member(r, object, "doubleSided");
        if (sided && r->tokens[sided].kind != J_TRUE && r->tokens[sided].kind != J_FALSE)
            return refuse(r, RMGUI_MESH_INVALID);
        m->double_sided = sided && r->tokens[sided].kind == J_TRUE;
        unsigned alpha = member(r, object, "alphaMode");
        if (alpha && !text(r, alpha, "OPAQUE") && !text(r, alpha, "BLEND"))
            return refuse(r, RMGUI_MESH_UNSUPPORTED);
        m->blend = text(r, alpha, "BLEND");
        if (!bounded_factor(r, object, "alphaCutoff")) return 0;
        if (member(r, object, "normalTexture") || member(r, object, "occlusionTexture") ||
            member(r, object, "emissiveTexture")) return refuse(r, RMGUI_MESH_UNSUPPORTED);
        unsigned emissive = member(r, object, "emissiveFactor");
        if (emissive) {
            float color[3];
            if (!floats(r, emissive, color, 3)) return 0;
            for (unsigned k = 0; k < 3; ++k)
                if (color[k] != 0) return refuse(r, RMGUI_MESH_UNSUPPORTED);
        }
        unsigned pbr = member(r, object, "pbrMetallicRoughness");
        if (pbr) {
            if (!kind(r, pbr, J_OBJECT)) return 0;
            unsigned factor = member(r, pbr, "baseColorFactor");
            if (factor && !floats(r, factor, m->color, 4)) return 0;
            for (unsigned k = 0; k < 4; ++k)
                if (m->color[k] < 0 || m->color[k] > 1) return refuse(r, RMGUI_MESH_INVALID);
            if (!bounded_factor(r, pbr, "metallicFactor") ||
                !bounded_factor(r, pbr, "roughnessFactor")) return 0;
            if (member(r, pbr, "metallicRoughnessTexture")) return refuse(r, RMGUI_MESH_UNSUPPORTED);
            unsigned texture = member(r, pbr, "baseColorTexture");
            if (texture) {
                size_t index, coordinates;
                if (!kind(r, texture, J_OBJECT) ||
                    !uint_value(r, member(r, texture, "index"), &index) ||
                    !uint_member(r, texture, "texCoord", 0, &coordinates)) return 0;
                if (index != 0) return refuse(r, RMGUI_MESH_INVALID);
                if (coordinates != 0 || member(r, texture, "extensions"))
                    return refuse(r, RMGUI_MESH_UNSUPPORTED);
                m->textured = 1;
            }
        }
        if (!texture_extensions(r, object)) return 0;
    }
    return 1;
}

static int png_bounds(mesh_reader *r, const uint8_t *bytes, size_t length)
{
    if (length > PNG_BYTES) return refuse(r, RMGUI_MESH_LIMIT);
    if (length < 33 || memcmp(bytes, "\x89PNG\r\n\x1a\n", 8) != 0 ||
        big32(bytes + 8) != 13 || memcmp(bytes + 12, "IHDR", 4) != 0)
        return refuse(r, RMGUI_MESH_INVALID);
    uint32_t width = big32(bytes + 16), height = big32(bytes + 20);
    if (!width || !height) return refuse(r, RMGUI_MESH_INVALID);
    if (width > PNG_DIMENSION || height > PNG_DIMENSION ||
        (uint64_t)width * height > PNG_PIXELS) return refuse(r, RMGUI_MESH_LIMIT);
    size_t offset = 8;
    unsigned chunks = 0, data = 0;
    while (offset < length) {
        if (length - offset < 12) return refuse(r, RMGUI_MESH_INVALID);
        size_t size = big32(bytes + offset);
        const uint8_t *type = bytes + offset + 4;
        if (size > length - offset - 12) return refuse(r, RMGUI_MESH_INVALID);
        if (memcmp(type, "IHDR", 4) == 0 && chunks != 0)
            return refuse(r, RMGUI_MESH_INVALID);
        if (memcmp(type, "IDAT", 4) == 0) ++data;
        if (memcmp(type, "IEND", 4) == 0)
            return (!size && data && offset + 12 == length) || refuse(r, RMGUI_MESH_INVALID);
        offset += size + 12;
        ++chunks;
    }
    return refuse(r, RMGUI_MESH_INVALID);
}

static int read_atlas(mesh_reader *r)
{
    unsigned images = member(r, 1, "images"), textures = member(r, 1, "textures");
    unsigned samplers = member(r, 1, "samplers"), image_count, texture_count, sampler_count;
    if (!array_count(r, images, 1, &image_count) || !array_count(r, textures, 1, &texture_count) ||
        !array_count(r, samplers, 1, &sampler_count)) return 0;
    int used = 0;
    for (unsigned i = 0; i < r->model.material_count; ++i)
        if (r->model.materials[i].textured) used = 1;
    if (used && !texture_count) return refuse(r, RMGUI_MESH_INVALID);
    if (!image_count && !texture_count && !sampler_count) return 1;
    if (!image_count || !texture_count) return refuse(r, RMGUI_MESH_INVALID);
    unsigned texture = element(r, textures, 0), source;
    if (!kind(r, texture, J_OBJECT) ||
        !reference(r, member(r, texture, "source"), image_count, &source)) return 0;
    if (member(r, texture, "extensions")) return refuse(r, RMGUI_MESH_UNSUPPORTED);
    unsigned sampler = member(r, texture, "sampler");
    if (used && !sampler) return refuse(r, RMGUI_MESH_UNSUPPORTED);
    if (sampler) {
        unsigned index;
        if (!reference(r, sampler, sampler_count, &index)) return 0;
    }
    if (sampler_count) {
        unsigned object = element(r, samplers, 0);
        size_t mag, min, s, t;
        if (!kind(r, object, J_OBJECT) || !uint_member(r, object, "magFilter", 9728, &mag) ||
            !uint_member(r, object, "minFilter", 9728, &min) ||
            !uint_member(r, object, "wrapS", 10497, &s) ||
            !uint_member(r, object, "wrapT", 10497, &t)) return 0;
        if (!r->large) {
            if (mag != 9728 || (min != 9728 && min != 9984) ||
                s != 33071 || t != 33071)
                return refuse(r, RMGUI_MESH_UNSUPPORTED);
        } else {
            if ((mag != 9728 && mag != 9729) ||
                (min != 9728 && min != 9729 && min != 9984 && min != 9985 &&
                 min != 9986 && min != 9987) ||
                (s != 33071 && s != 10497) || (t != 33071 && t != 10497))
                return refuse(r, RMGUI_MESH_UNSUPPORTED);
            r->model.atlas_repeat_u = s == 10497;
            r->model.atlas_repeat_v = t == 10497;
            r->model.atlas_linear = mag == 9729;
        }
    }
    unsigned image = element(r, images, 0), view;
    if (!kind(r, image, J_OBJECT)) return 0;
    if (!text(r, member(r, image, "mimeType"), "image/png"))
        return refuse(r, RMGUI_MESH_UNSUPPORTED);
    if (!reference(r, member(r, image, "bufferView"), r->view_count, &view)) return 0;
    const mesh_view *v = &r->views[view];
    if (v->stride || v->target) return refuse(r, RMGUI_MESH_INVALID);
    const uint8_t *bytes = r->bin + v->offset;
    if (!png_bounds(r, bytes, v->length)) return 0;
    /* The image API still requires trusted compressed PNG data: framing and
     * dimensions do not harden its decoder or bound crafted-stream work. */
    if (rmgui_image_decode_png(&r->model.atlas, bytes, v->length) != 0)
        return refuse(r, RMGUI_MESH_INVALID);
    return 1;
}

static int attribute(mesh_reader *r, unsigned object, const char *name,
                     unsigned components, const mesh_accessor **out)
{
    unsigned id = member(r, object, name), index;
    *out = NULL;
    if (!id) return 1;
    if (!reference(r, id, r->accessor_count, &index)) return 0;
    const mesh_accessor *a = &r->accessors[index];
    if (a->component != 5126 || a->components != components)
        return refuse(r, RMGUI_MESH_UNSUPPORTED);
    const mesh_view *v = &r->views[a->view];
    if ((v->target && v->target != 34962) || a->offset % 4 || a->stride % 4)
        return refuse(r, RMGUI_MESH_INVALID);
    *out = a;
    return 1;
}

static int primitive_vertices(mesh_reader *r, rmgui_mesh_primitive_t *p,
                              const mesh_accessor *position, const mesh_accessor *normal,
                              const mesh_accessor *uv, const mesh_accessor *indices, size_t count)
{
    size_t vertices = normal ? position->count : count;
    size_t limit = r->large ? RMGUI_MESH_LARGE_MAX_VERTICES : RMGUI_MESH_MAX_VERTICES;
    if (vertices > limit - r->model.vertex_count)
        return refuse(r, RMGUI_MESH_LIMIT);
    size_t vertex_count = r->model.vertex_count + vertices;
    size_t index_count = r->model.index_count + count;
    rmgui_mesh_vertex_t *new_vertices = realloc(r->model.vertices,
                                               vertex_count * sizeof *new_vertices);
    if (!new_vertices) return refuse(r, RMGUI_MESH_MEMORY);
    r->model.vertices = new_vertices;
    uint32_t *new_indices = realloc(r->model.indices, index_count * sizeof *new_indices);
    if (!new_indices) return refuse(r, RMGUI_MESH_MEMORY);
    r->model.indices = new_indices;
    memset(new_vertices + r->model.vertex_count, 0, vertices * sizeof *new_vertices);
    p->first_vertex = r->model.vertex_count;
    p->vertex_count = (uint32_t)vertices;
    p->first_index = r->model.index_count;
    p->index_count = (uint32_t)count;
    for (size_t i = 0; i < count; ++i) {
        unsigned index = indices ? accessor_index(r, indices, i) : (unsigned)i;
        if (index >= position->count) return refuse(r, RMGUI_MESH_INVALID);
        r->model.indices[p->first_index + i] = (uint32_t)(p->first_vertex + (normal ? index : i));
    }
    for (size_t i = 0; i < vertices; ++i) {
        size_t index = normal ? i : (indices ? accessor_index(r, indices, i) : i);
        rmgui_mesh_vertex_t *v = &r->model.vertices[p->first_vertex + i];
        if (!accessor_floats(r, position, index, v->position) ||
            (uv && !accessor_floats(r, uv, index, v->uv))) return 0;
        if (normal && (!accessor_floats(r, normal, index, v->normal) ||
                       !normalized(r, v->normal, 3))) return 0;
    }
    if (!normal) {
        for (size_t i = 0; i < vertices; i += 3) {
            rmgui_mesh_vertex_t *a = &r->model.vertices[p->first_vertex + i];
            double x[3], y[3], n[3], length;
            for (unsigned k = 0; k < 3; ++k) {
                x[k] = (double)a[1].position[k] - a[0].position[k];
                y[k] = (double)a[2].position[k] - a[0].position[k];
            }
            n[0] = x[1] * y[2] - x[2] * y[1];
            n[1] = x[2] * y[0] - x[0] * y[2];
            n[2] = x[0] * y[1] - x[1] * y[0];
            length = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            for (unsigned k = 0; k < 3; ++k)
                for (unsigned j = 0; j < 3; ++j)
                    a[j].normal[k] = length > 0 ? (float)(n[k] / length) : (k == 2 ? 1.0f : 0.0f);
        }
    }
    r->model.vertex_count += (uint32_t)vertices;
    r->model.index_count += (uint32_t)count;
    r->model.triangle_count += (uint32_t)(count / 3);
    return 1;
}

static int read_primitive(mesh_reader *r, unsigned object, unsigned mesh)
{
    if (!kind(r, object, J_OBJECT)) return 0;
    if (r->model.primitive_count == RMGUI_MESH_MAX_PRIMITIVES)
        return refuse(r, RMGUI_MESH_LIMIT);
    size_t mode;
    if (!uint_member(r, object, "mode", 4, &mode)) return 0;
    if (mode != 4 || member(r, object, "targets")) return refuse(r, RMGUI_MESH_UNSUPPORTED);
    unsigned attributes = member(r, object, "attributes");
    if (!kind(r, attributes, J_OBJECT)) return 0;
    for (unsigned key = attributes + 1; key < r->tokens[attributes].next; key = r->tokens[key + 1].next)
        if (!text(r, key, "POSITION") && !text(r, key, "NORMAL") && !text(r, key, "TEXCOORD_0"))
            return refuse(r, RMGUI_MESH_UNSUPPORTED);
    const mesh_accessor *position, *normal, *uv, *indices = NULL;
    if (!attribute(r, attributes, "POSITION", 3, &position) ||
        !attribute(r, attributes, "NORMAL", 3, &normal) ||
        !attribute(r, attributes, "TEXCOORD_0", 2, &uv)) return 0;
    if (!position || (normal && normal->count != position->count) ||
        (uv && uv->count != position->count)) return refuse(r, RMGUI_MESH_INVALID);
    unsigned index_id = member(r, object, "indices"), index;
    if (index_id) {
        if (!reference(r, index_id, r->accessor_count, &index)) return 0;
        indices = &r->accessors[index];
        if ((indices->component != 5123 && !(r->large && indices->component == 5125)) ||
            indices->components != 1)
            return refuse(r, RMGUI_MESH_UNSUPPORTED);
        const mesh_view *v = &r->views[indices->view];
        if (v->stride || (v->target && v->target != 34963)) return refuse(r, RMGUI_MESH_INVALID);
    }
    size_t count = indices ? indices->count : position->count;
    if (count % 3) return refuse(r, RMGUI_MESH_INVALID);
    size_t triangle_limit = r->large ? RMGUI_MESH_LARGE_MAX_TRIANGLES : RMGUI_MESH_MAX_TRIANGLES;
    if (count / 3 > triangle_limit - r->model.triangle_count)
        return refuse(r, RMGUI_MESH_LIMIT);
    rmgui_mesh_primitive_t *p = &r->model.primitives[r->model.primitive_count];
    p->mesh = (int)mesh;
    p->material = -1;
    unsigned material = member(r, object, "material");
    if (material) {
        if (!reference(r, material, r->model.material_count, &index)) return 0;
        p->material = (int)index;
        if (r->model.materials[index].textured && !uv) return refuse(r, RMGUI_MESH_INVALID);
    }
    if (!primitive_vertices(r, p, position, normal, uv, indices, count)) return 0;
    ++r->model.primitive_count;
    ++r->mesh_primitives[mesh];
    return 1;
}

static int read_meshes(mesh_reader *r)
{
    unsigned array = member(r, 1, "meshes"), count;
    if (!array_count(r, array, RMGUI_MESH_MAX_PRIMITIVES, &count)) return 0;
    r->model.mesh_count = count;
    for (unsigned i = 0; i < count; ++i) {
        unsigned object = element(r, array, i), primitives, primitive_count;
        if (!kind(r, object, J_OBJECT)) return 0;
        if (member(r, object, "weights")) return refuse(r, RMGUI_MESH_UNSUPPORTED);
        primitives = member(r, object, "primitives");
        if (!array_count(r, primitives, RMGUI_MESH_MAX_PRIMITIVES, &primitive_count)) return 0;
        if (!primitive_count) return refuse(r, RMGUI_MESH_INVALID);
        for (unsigned j = 0; j < primitive_count; ++j)
            if (!read_primitive(r, element(r, primitives, j), i)) return 0;
    }
    return 1;
}

static int read_nodes(mesh_reader *r)
{
    unsigned array = member(r, 1, "nodes"), count;
    if (!array_count(r, array, RMGUI_MESH_MAX_NODES, &count)) return 0;
    r->model.node_count = count;
    for (unsigned i = 0; i < count; ++i) {
        rmgui_mesh_node_t *n = &r->model.nodes[i];
        n->parent = n->mesh = -1;
        n->rotation[3] = 1;
        for (unsigned k = 0; k < 3; ++k) n->scale[k] = 1;
    }
    for (unsigned i = 0; i < count; ++i) {
        unsigned object = element(r, array, i), index;
        rmgui_mesh_node_t *n = &r->model.nodes[i];
        if (!kind(r, object, J_OBJECT)) return 0;
        if (member(r, object, "skin") || member(r, object, "matrix") ||
            member(r, object, "weights") || member(r, object, "camera"))
            return refuse(r, RMGUI_MESH_UNSUPPORTED);
        if (!name_copy(r, member(r, object, "name"), n->name)) return 0;
        unsigned mesh = member(r, object, "mesh");
        if (mesh) {
            if (!reference(r, mesh, r->model.mesh_count, &index)) return 0;
            n->mesh = (int)index;
        }
        unsigned translation = member(r, object, "translation");
        unsigned rotation = member(r, object, "rotation");
        unsigned scale = member(r, object, "scale");
        if ((translation && !floats(r, translation, n->translation, 3)) ||
            (rotation && !floats(r, rotation, n->rotation, 4)) ||
            (scale && !floats(r, scale, n->scale, 3)) || !normalized(r, n->rotation, 4)) return 0;
        unsigned children = member(r, object, "children"), child_count;
        if (!array_count(r, children, RMGUI_MESH_MAX_NODES, &child_count)) return 0;
        for (unsigned j = 0; j < child_count; ++j) {
            if (!reference(r, element(r, children, j), count, &index)) return 0;
            if (index == i || r->model.nodes[index].parent != -1)
                return refuse(r, RMGUI_MESH_INVALID);
            r->model.nodes[index].parent = (int)i;
        }
    }
    for (unsigned i = 0; i < count; ++i) {
        int node = (int)i;
        unsigned depth = 0;
        while (node >= 0) {
            if (++depth > RMGUI_MESH_MAX_NODES) return refuse(r, RMGUI_MESH_INVALID);
            node = r->model.nodes[node].parent;
        }
    }
    unsigned scenes = member(r, 1, "scenes"), scene_count;
    if (!array_count(r, scenes, 1, &scene_count)) return 0;
    if (scene_count != 1) return refuse(r, RMGUI_MESH_UNSUPPORTED);
    size_t scene_index;
    if (!uint_member(r, 1, "scene", 0, &scene_index)) return 0;
    if (scene_index != 0) return refuse(r, RMGUI_MESH_INVALID);
    unsigned scene = element(r, scenes, 0), roots, root_count;
    if (!kind(r, scene, J_OBJECT)) return 0;
    roots = member(r, scene, "nodes");
    if (!array_count(r, roots, RMGUI_MESH_MAX_NODES, &root_count)) return 0;
    uint8_t included[RMGUI_MESH_MAX_NODES] = {0};
    for (unsigned i = 0; i < root_count; ++i) {
        unsigned index;
        if (!reference(r, element(r, roots, i), count, &index)) return 0;
        if (included[index] || r->model.nodes[index].parent != -1)
            return refuse(r, RMGUI_MESH_INVALID);
        included[index] = 1;
    }
    for (unsigned i = 0; i < count; ++i) {
        int root = (int)i;
        for (unsigned depth = 0; depth < count && r->model.nodes[root].parent >= 0; ++depth)
            root = r->model.nodes[root].parent;
        if (!included[root]) return refuse(r, RMGUI_MESH_UNSUPPORTED);
        if (r->model.nodes[i].mesh >= 0)
            r->model.draw_count += r->mesh_primitives[r->model.nodes[i].mesh];
    }
    return 1;
}

static int badge_layout(mesh_reader *r)
{
    const rmgui_mesh_large_model_t *model = &r->model;
    for (uint32_t node = 0; node < model->node_count; ++node) {
        const rmgui_mesh_node_t *digit = &model->nodes[node];
        if (strcmp(digit->name, "BadgeDigitOnes") != 0 &&
            strcmp(digit->name, "BadgeDigitTens") != 0)
            continue;
        if (digit->mesh < 0) return refuse(r, RMGUI_MESH_UNSUPPORTED);
        for (uint32_t other = 0; other < model->node_count; ++other)
            if (other != node && model->nodes[other].mesh == digit->mesh)
                return refuse(r, RMGUI_MESH_UNSUPPORTED);
        for (uint32_t p = 0; p < model->primitive_count; ++p) {
            const rmgui_mesh_primitive_t *primitive = &model->primitives[p];
            if (primitive->mesh != digit->mesh) continue;
            float minimum = 1;
            for (uint32_t v = 0; v < primitive->vertex_count; ++v) {
                float u = model->vertices[primitive->first_vertex + v].uv[0];
                if (u < 0 || u > 1) return refuse(r, RMGUI_MESH_UNSUPPORTED);
                if (u < minimum) minimum = u;
            }
            int cell = (int)floorf(minimum * 10 + 0.00001f);
            if (cell > 9) return refuse(r, RMGUI_MESH_UNSUPPORTED);
            for (uint32_t v = 0; v < primitive->vertex_count; ++v) {
                float local = model->vertices[primitive->first_vertex + v].uv[0] * 10 - cell;
                if (local < -0.00001f || local > 1.00001f)
                    return refuse(r, RMGUI_MESH_UNSUPPORTED);
            }
        }
    }
    return 1;
}

static int animation_sampler(mesh_reader *r, unsigned object,
                              const mesh_accessor **input, const mesh_accessor **output, int *step)
{
    unsigned index;
    if (!kind(r, object, J_OBJECT) ||
        !reference(r, member(r, object, "input"), r->accessor_count, &index)) return 0;
    *input = &r->accessors[index];
    if (!reference(r, member(r, object, "output"), r->accessor_count, &index)) return 0;
    *output = &r->accessors[index];
    unsigned interpolation = member(r, object, "interpolation");
    if (interpolation && !text(r, interpolation, "LINEAR") && !text(r, interpolation, "STEP"))
        return refuse(r, RMGUI_MESH_UNSUPPORTED);
    *step = text(r, interpolation, "STEP");
    if ((*input)->component != 5126 || (*input)->components != 1 ||
        (*output)->component != 5126 || ((*output)->components != 3 && (*output)->components != 4))
        return refuse(r, RMGUI_MESH_UNSUPPORTED);
    if ((*input)->count > RMGUI_MESH_MAX_KEYS) return refuse(r, RMGUI_MESH_LIMIT);
    if ((*input)->count != (*output)->count || r->views[(*input)->view].target ||
        r->views[(*output)->view].target || r->views[(*input)->view].stride ||
        r->views[(*output)->view].stride) return refuse(r, RMGUI_MESH_INVALID);
    float prior = -1;
    for (size_t k = 0; k < (*input)->count; ++k) {
        float time;
        if (!accessor_floats(r, *input, k, &time)) return 0;
        if (time < 0 || (k && time <= prior)) return refuse(r, RMGUI_MESH_INVALID);
        prior = time;
    }
    return 1;
}

static int read_animation(mesh_reader *r)
{
    unsigned animations = member(r, 1, "animations"), animation_count;
    if (!array_count(r, animations, JSON_MEMBERS, &animation_count)) return 0;
    if (animation_count > 1) return refuse(r, RMGUI_MESH_UNSUPPORTED);
    if (!animation_count) return 1;
    unsigned animation = element(r, animations, 0);
    if (!kind(r, animation, J_OBJECT)) return 0;
    if (!text(r, member(r, animation, "name"), "Hover")) return refuse(r, RMGUI_MESH_UNSUPPORTED);
    unsigned samplers = member(r, animation, "samplers"), sampler_count;
    unsigned channels = member(r, animation, "channels"), channel_count;
    if (!array_count(r, samplers, RMGUI_MESH_MAX_CHANNELS, &sampler_count) ||
        !array_count(r, channels, RMGUI_MESH_MAX_CHANNELS, &channel_count)) return 0;
    if (!channel_count || !sampler_count) return refuse(r, RMGUI_MESH_INVALID);
    const mesh_accessor *inputs[RMGUI_MESH_MAX_CHANNELS];
    const mesh_accessor *outputs[RMGUI_MESH_MAX_CHANNELS];
    int steps[RMGUI_MESH_MAX_CHANNELS];
    for (unsigned i = 0; i < sampler_count; ++i)
        if (!animation_sampler(r, element(r, samplers, i), &inputs[i], &outputs[i], &steps[i]))
            return 0;
    for (unsigned i = 0; i < channel_count; ++i) {
        unsigned object = element(r, channels, i), sampler, node;
        if (!kind(r, object, J_OBJECT) ||
            !reference(r, member(r, object, "sampler"), sampler_count, &sampler)) return 0;
        unsigned target = member(r, object, "target");
        if (!kind(r, target, J_OBJECT)) return 0;
        if (member(r, target, "extensions")) return refuse(r, RMGUI_MESH_UNSUPPORTED);
        if (!reference(r, member(r, target, "node"), r->model.node_count, &node)) return 0;
        rmgui_mesh_channel_t *channel = &r->model.channels[i];
        unsigned path = member(r, target, "path");
        if (text(r, path, "translation")) channel->path = RMGUI_MESH_TRANSLATION;
        else if (text(r, path, "rotation")) channel->path = RMGUI_MESH_ROTATION;
        else if (text(r, path, "scale")) channel->path = RMGUI_MESH_SCALE;
        else return refuse(r, RMGUI_MESH_UNSUPPORTED);
        channel->node = (int)node;
        for (unsigned j = 0; j < i; ++j)
            if (r->model.channels[j].node == channel->node && r->model.channels[j].path == channel->path)
                return refuse(r, RMGUI_MESH_INVALID);
        const mesh_accessor *input = inputs[sampler], *output = outputs[sampler];
        channel->step = steps[sampler];
        unsigned components = channel->path == RMGUI_MESH_ROTATION ? 4 : 3;
        if (output->components != components) return refuse(r, RMGUI_MESH_INVALID);
        channel->key_count = (uint32_t)input->count;
        for (size_t k = 0; k < input->count; ++k) {
            if (!accessor_floats(r, input, k, &channel->times[k]) ||
                !accessor_floats(r, output, k, channel->values[k])) return 0;
            if (components == 4 && !normalized(r, channel->values[k], 4)) return 0;
        }
        float end = channel->times[channel->key_count - 1];
        if (end > r->model.duration) r->model.duration = end;
    }
    r->model.channel_count = channel_count;
    return 1;
}

static rmgui_mesh_result_t parse_model(const uint8_t *bytes, size_t length, int large,
                                      mesh_reader **out)
{
    if (!bytes) return RMGUI_MESH_ARGUMENT;
    if (length > (large ? RMGUI_MESH_LARGE_MAX_BYTES : RMGUI_MESH_MAX_BYTES))
        return RMGUI_MESH_LIMIT;
    mesh_reader *r = calloc(1, sizeof *r);
    if (!r) return RMGUI_MESH_MEMORY;
    r->large = large;
    if (!glb_chunks(r, bytes, length) || !read_views(r) || !read_accessors(r) ||
        !read_materials(r) || !read_meshes(r) || !read_nodes(r) || !badge_layout(r) ||
        !read_animation(r) || !read_atlas(r)) {
        rmgui_mesh_result_t error = r->error;
        rmgui_mesh_large_release(&r->model);
        free(r);
        return error;
    }
    *out = r;
    return RMGUI_MESH_OK;
}

/* Fully validate bytes and return the fixed caller model record size; retain
 * no allocations and leave model_bytes untouched on refusal. */
rmgui_mesh_result_t rmgui_mesh_measure(const uint8_t *bytes, size_t length, size_t *model_bytes)
{
    if (!model_bytes) return RMGUI_MESH_ARGUMENT;
    mesh_reader *r;
    rmgui_mesh_result_t result = parse_model(bytes, length, 0, &r);
    if (result != RMGUI_MESH_OK) return result;
    rmgui_mesh_large_release(&r->model);
    free(r);
    *model_bytes = sizeof(rmgui_mesh_model_t);
    return RMGUI_MESH_OK;
}

/* Load into unowned caller storage only after complete validation. Success
 * transfers atlas ownership; any error preserves every output byte. */
rmgui_mesh_result_t rmgui_mesh_load(rmgui_mesh_model_t *out, size_t storage_size,
                                    const uint8_t *bytes, size_t length)
{
    if (!out || !bytes) return RMGUI_MESH_ARGUMENT;
    if (storage_size < sizeof *out) return RMGUI_MESH_STORAGE;
    mesh_reader *r;
    rmgui_mesh_result_t result = parse_model(bytes, length, 0, &r);
    if (result != RMGUI_MESH_OK) return result;
    rmgui_mesh_model_t *model = out;
    memset(model, 0, sizeof *model);
    model->node_count = r->model.node_count;
    model->mesh_count = r->model.mesh_count;
    model->primitive_count = r->model.primitive_count;
    model->material_count = r->model.material_count;
    model->vertex_count = r->model.vertex_count;
    model->index_count = r->model.index_count;
    model->triangle_count = r->model.triangle_count;
    model->draw_count = r->model.draw_count;
    model->channel_count = r->model.channel_count;
    model->duration = r->model.duration;
    memcpy(model->vertices, r->model.vertices, model->vertex_count * sizeof model->vertices[0]);
    for (uint32_t i = 0; i < model->index_count; ++i)
        model->indices[i] = (uint16_t)r->model.indices[i];
    memcpy(model->primitives, r->model.primitives, sizeof model->primitives);
    memcpy(model->materials, r->model.materials, sizeof model->materials);
    memcpy(model->nodes, r->model.nodes, sizeof model->nodes);
    memcpy(model->channels, r->model.channels, sizeof model->channels);
    model->atlas = r->model.atlas;
    memset(&r->model.atlas, 0, sizeof r->model.atlas);
    rmgui_mesh_large_release(&r->model);
    free(r);
    return RMGUI_MESH_OK;
}

/* Free atlas pixels from a loaded or zero-initialized model and zero its
 * complete record. A NULL model has no effect. */
void rmgui_mesh_release(rmgui_mesh_model_t *model)
{
    if (!model) return;
    rmgui_fb_free(&model->atlas);
    memset(model, 0, sizeof *model);
}

rmgui_mesh_result_t rmgui_mesh_large_measure(const uint8_t *bytes, size_t length,
                                            size_t *model_bytes)
{
    if (!model_bytes) return RMGUI_MESH_ARGUMENT;
    mesh_reader *r;
    rmgui_mesh_result_t result = parse_model(bytes, length, 1, &r);
    if (result != RMGUI_MESH_OK) return result;
    rmgui_mesh_large_release(&r->model);
    free(r);
    *model_bytes = sizeof(rmgui_mesh_large_model_t);
    return RMGUI_MESH_OK;
}

rmgui_mesh_result_t rmgui_mesh_large_load(rmgui_mesh_large_model_t *out,
                                         const uint8_t *bytes, size_t length)
{
    if (!out || !bytes) return RMGUI_MESH_ARGUMENT;
    mesh_reader *r;
    rmgui_mesh_result_t result = parse_model(bytes, length, 1, &r);
    if (result != RMGUI_MESH_OK) return result;
    memcpy(out, &r->model, sizeof *out);
    free(r);
    return RMGUI_MESH_OK;
}

void rmgui_mesh_large_release(rmgui_mesh_large_model_t *model)
{
    if (!model) return;
    free(model->vertices);
    free(model->indices);
    rmgui_fb_free(&model->atlas);
    memset(model, 0, sizeof *model);
}
