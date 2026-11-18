#include "style_json.h"
#include "style_internal.h"
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define JSON_NAME_CAP 256u
#define JSON_ROW_CAP (sizeof(((rmgui_style_snapshot_t *)0)->token_ref))
typedef struct {
    const char *text;
    size_t length, pos;
    char *error;
    size_t error_cap;
    int failed;
} json_reader;
typedef struct { char *out; size_t capacity, length; int failed; } json_writer;
static int json_fail(json_reader *r, const char *message)
{
    size_t i, line = 1, column = 1;
    if (!r->failed && r->error != NULL && r->error_cap != 0) {
        for (i = 0; i < r->pos && i < r->length; ++i) {
            if (r->text[i] == '\n') { ++line; column = 1; } else ++column;
        }
        (void)snprintf(r->error, r->error_cap, "line %zu, column %zu: %s", line, column, message);
    }
    r->failed = 1;
    return -1;
}
static int json_begin(json_reader *r, const char *text, size_t length,
                      size_t max_bytes, char *error, size_t error_cap)
{
    *r = (json_reader){text, length, 0, error, error_cap, 0};
    if (error != NULL && error_cap != 0) error[0] = '\0';
    if (text == NULL) return json_fail(r, "NULL input");
    if (length > (max_bytes != 0 ? max_bytes : RMGUI_STYLE_DEFAULT_MAX_BYTES))
        return json_fail(r, "input exceeds byte limit");
    return 0;
}
static void json_space(json_reader *r)
{
    while (r->pos < r->length) {
        char c = r->text[r->pos];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
        ++r->pos;
    }
}
static int json_take(json_reader *r, char c)
{
    json_space(r);
    if (r->pos == r->length || r->text[r->pos] != c)
        return json_fail(r, "unexpected JSON token");
    ++r->pos;
    return 0;
}
static int json_hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static int json_hex4(json_reader *r, uint32_t *value)
{
    unsigned i;
    *value = 0;
    for (i = 0; i < 4; ++i) {
        int n;
        if (r->pos == r->length || (n = json_hex(r->text[r->pos])) < 0)
            return json_fail(r, "invalid Unicode escape");
        *value = (*value << 4) | (unsigned)n;
        ++r->pos;
    }
    return 0;
}
static int json_string_scan(json_reader *r, char *out, size_t capacity,
                            const char *expected, int *matches)
{
    size_t used = 0;
    int equal = 1;
    if (json_take(r, '"') != 0) return -1;
    while (r->pos < r->length) {
        uint32_t cp = (unsigned char)r->text[r->pos++];
        unsigned count = 0, i;
        unsigned char bytes[4];
        if (cp == '"') {
            if (out != NULL) out[used] = '\0';
            if (matches != NULL) *matches = equal && expected != NULL && *expected == '\0';
            return 0;
        }
        if (cp < 0x20u) return json_fail(r, "unescaped string control character");
        if (cp == '\\') {
            char c;
            if (r->pos == r->length) return json_fail(r, "unfinished escape");
            c = r->text[r->pos++];
            switch (c) {
            case '"': case '\\': case '/': cp = (unsigned char)c; break;
            case 'b': cp = 8; break; case 'f': cp = 12; break;
            case 'n': cp = 10; break; case 'r': cp = 13; break; case 't': cp = 9; break;
            case 'u':
                if (json_hex4(r, &cp) != 0) return -1;
                if (cp >= 0xd800u && cp <= 0xdbffu) {
                    uint32_t low;
                    if (r->length - r->pos < 2 || r->text[r->pos] != '\\' || r->text[r->pos + 1] != 'u')
                        return json_fail(r, "missing low surrogate");
                    r->pos += 2;
                    if (json_hex4(r, &low) != 0) return -1;
                    if (low < 0xdc00u || low > 0xdfffu) return json_fail(r, "invalid low surrogate");
                    cp = 0x10000u + ((cp - 0xd800u) << 10) + low - 0xdc00u;
                } else if (cp >= 0xdc00u && cp <= 0xdfffu) return json_fail(r, "unpaired low surrogate");
                break;
            default: return json_fail(r, "invalid string escape");
            }
        } else if (cp >= 0x80u) {
            uint32_t minimum;
            if (cp >= 0xc2u && cp <= 0xdfu) { count = 1; cp &= 0x1fu; minimum = 0x80u; }
            else if (cp >= 0xe0u && cp <= 0xefu) { count = 2; cp &= 0x0fu; minimum = 0x800u; }
            else if (cp >= 0xf0u && cp <= 0xf4u) { count = 3; cp &= 7u; minimum = 0x10000u; }
            else return json_fail(r, "invalid UTF-8 lead byte");
            for (i = 0; i < count; ++i) {
                unsigned char c;
                if (r->pos == r->length) return json_fail(r, "unfinished UTF-8 sequence");
                c = (unsigned char)r->text[r->pos++];
                if ((c & 0xc0u) != 0x80u) return json_fail(r, "invalid UTF-8 continuation");
                cp = (cp << 6) | (c & 0x3fu);
            }
            if (cp < minimum || cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu))
                return json_fail(r, "invalid UTF-8 code point");
        }
        /* Schema and registry identifiers cannot contain embedded NUL. */
        if (cp == 0) return json_fail(r, "NUL is not an identifier character");
        if (cp < 0x80u) { bytes[0] = (unsigned char)cp; count = 1; }
        else if (cp < 0x800u) { bytes[0] = (unsigned char)(0xc0u | (cp >> 6)); bytes[1] = (unsigned char)(0x80u | (cp & 63u)); count = 2; }
        else if (cp < 0x10000u) { bytes[0] = (unsigned char)(0xe0u | (cp >> 12)); bytes[1] = (unsigned char)(0x80u | ((cp >> 6) & 63u)); bytes[2] = (unsigned char)(0x80u | (cp & 63u)); count = 3; }
        else { bytes[0] = (unsigned char)(0xf0u | (cp >> 18)); bytes[1] = (unsigned char)(0x80u | ((cp >> 12) & 63u)); bytes[2] = (unsigned char)(0x80u | ((cp >> 6) & 63u)); bytes[3] = (unsigned char)(0x80u | (cp & 63u)); count = 4; }
        if (out != NULL && (used >= capacity || count >= capacity - used))
            return json_fail(r, "identifier too long");
        for (i = 0; i < count; ++i) {
            if (out != NULL) out[used++] = (char)bytes[i];
            if (expected != NULL) {
                if ((unsigned char)*expected != bytes[i]) equal = 0;
                if (*expected != '\0') ++expected;
            }
        }
    }
    return json_fail(r, "unfinished string");
}
static int json_string(json_reader *r, char *out, size_t capacity)
{
    return json_string_scan(r, out, capacity, NULL, NULL);
}
static int json_string_matches(const json_reader *r, size_t start, const char *name)
{
    json_reader scan = *r;
    int matches = 0;
    scan.pos = start;
    if (json_string_scan(&scan, NULL, 0, name, &matches) != 0) return 0;
    return matches;
}
static int json_member_span(json_reader *r, int *first, size_t *start)
{
    json_space(r);
    if (r->pos < r->length && r->text[r->pos] == '}') { ++r->pos; return 0; }
    if (!*first && json_take(r, ',') != 0) return -1;
    *first = 0; *start = r->pos;
    if (json_string_scan(r, NULL, 0, NULL, NULL) != 0 || json_take(r, ':') != 0) return -1;
    return 1;
}
static int json_digit(char c) { return c >= '0' && c <= '9'; }
static int json_number(json_reader *r, int *out)
{
    size_t start, mantissa_end, end, i, fraction = 0, significant = 0, zeros = 0;
    int negative = 0, exponent_negative = 0;
    int64_t exponent = 0, scale, digits;
    uint64_t value = 0, limit;
    json_space(r); start = r->pos;
    if (r->pos < r->length && r->text[r->pos] == '-') { negative = 1; ++r->pos; }
    if (r->pos == r->length || !json_digit(r->text[r->pos])) return json_fail(r, "expected number");
    if (r->text[r->pos] == '0') ++r->pos;
    else while (r->pos < r->length && json_digit(r->text[r->pos])) ++r->pos;
    if (r->pos < r->length && r->text[r->pos] == '.') {
        size_t begin = ++r->pos;
        while (r->pos < r->length && json_digit(r->text[r->pos])) ++r->pos;
        fraction = r->pos - begin;
        if (fraction == 0) return json_fail(r, "missing fraction digits");
    }
    mantissa_end = r->pos;
    if (r->pos < r->length && (r->text[r->pos] == 'e' || r->text[r->pos] == 'E')) {
        ++r->pos;
        if (r->pos < r->length && (r->text[r->pos] == '+' || r->text[r->pos] == '-')) exponent_negative = r->text[r->pos++] == '-';
        end = r->pos;
        while (r->pos < r->length && json_digit(r->text[r->pos])) {
            if (exponent < 1000000000) exponent = exponent * 10 + r->text[r->pos] - '0';
            ++r->pos;
        }
        if (end == r->pos) return json_fail(r, "missing exponent digits");
    }
    if (r->pos < r->length && r->text[r->pos] != ',' && r->text[r->pos] != '}' && r->text[r->pos] != ']' &&
        r->text[r->pos] != ' ' && r->text[r->pos] != '\t' && r->text[r->pos] != '\r' && r->text[r->pos] != '\n')
        return json_fail(r, "invalid number grammar");
    for (i = start + (size_t)negative; i < mantissa_end; ++i) {
        char c = r->text[i];
        if (c == '.') continue;
        if (significant == 0 && c == '0') continue;
        ++significant;
        zeros = c == '0' ? zeros + 1 : 0;
    }
    if (significant == 0) { *out = 0; return 0; }
    if (fraction > INT_MAX || significant > INT_MAX || zeros > INT_MAX) return json_fail(r, "number out of range");
    if (exponent_negative) exponent = -exponent;
    scale = exponent - (int64_t)fraction;
    if (scale < -(int64_t)zeros) return json_fail(r, "number must be integral");
    digits = (int64_t)significant + scale;
    if (digits > 10) return json_fail(r, "integer out of range");
    significant = 0;
    for (i = start + (size_t)negative; i < mantissa_end; ++i) {
        char c = r->text[i];
        if (c == '.' || (significant == 0 && c == '0')) continue;
        ++significant;
        if (scale < 0 && significant > (size_t)digits) continue;
        value = value * 10u + (unsigned)(c - '0');
    }
    while (scale > 0) { value *= 10u; --scale; }
    limit = negative ? (uint64_t)INT_MAX + 1u : (uint64_t)INT_MAX;
    if (value > limit) return json_fail(r, "integer out of range");
    *out = negative ? (value == (uint64_t)INT_MAX + 1u ? INT_MIN : -(int)value) : (int)value;
    return 0;
}
/* Returns 1 for a member, 0 for end, -1 for error. */
static int json_member(json_reader *r, int *first, char *key)
{
    json_space(r);
    if (r->pos < r->length && r->text[r->pos] == '}') { ++r->pos; return 0; }
    if (!*first && json_take(r, ',') != 0) return -1;
    *first = 0;
    if (json_string(r, key, JSON_NAME_CAP) != 0 || json_take(r, ':') != 0) return -1;
    return 1;
}
static int json_color(json_reader *r, rmgui_color_t *out)
{
    int values[4];
    unsigned i;
    if (json_take(r, '[') != 0) return -1;
    for (i = 0; i < 4; ++i) {
        if (i != 0 && json_take(r, ',') != 0) return -1;
        if (json_number(r, &values[i]) != 0) return -1;
        if (values[i] < 0 || values[i] > 255) return json_fail(r, "RGBA component out of range");
    }
    if (json_take(r, ']') != 0) return -1;
    *out = (rmgui_color_t){(uint8_t)values[0], (uint8_t)values[1], (uint8_t)values[2], (uint8_t)values[3]};
    return 0;
}
static int json_end(json_reader *r)
{
    json_space(r);
    return r->pos == r->length ? 0 : json_fail(r, "trailing input");
}
static const size_t role_offsets[RMGUI_STYLE_ROLE_COUNT] = {
    offsetof(rmgui_style_colors_t, background), offsetof(rmgui_style_colors_t, panel), offsetof(rmgui_style_colors_t, raised),
    offsetof(rmgui_style_colors_t, hover), offsetof(rmgui_style_colors_t, pressed), offsetof(rmgui_style_colors_t, text),
    offsetof(rmgui_style_colors_t, text_muted), offsetof(rmgui_style_colors_t, border), offsetof(rmgui_style_colors_t, border_strong),
    offsetof(rmgui_style_colors_t, accent), offsetof(rmgui_style_colors_t, focus)
};
static int name_index(const char *name, const char *const *names, size_t count)
{
    size_t i;
    for (i = 0; i < count; ++i) if (strcmp(name, names[i]) == 0) return (int)i;
    return -1;
}
int rmgui_style_palette_decode_json(const char *text, size_t length, size_t max_bytes,
    rmgui_style_palette_t *out, char *error, size_t error_cap)
{
    json_reader r;
    rmgui_style_palette_t p;
    unsigned seen = 0;
    int first = 1, next;
    char key[JSON_NAME_CAP];
    memset(&p, 0, sizeof p);
    if (json_begin(&r, text, length, max_bytes, error, error_cap) != 0) return -1;
    if (out == NULL) return json_fail(&r, "NULL palette output");
    if (json_take(&r, '{') != 0) return -1;
    while ((next = json_member(&r, &first, key)) > 0) {
        unsigned bit;
        if (strcmp(key, "schema") == 0) bit = 1;
        else if (strcmp(key, "palette") == 0) bit = 2;
        else if (strcmp(key, "roles") == 0) bit = 4;
        else if (strcmp(key, "syntax") == 0) bit = 8;
        else return json_fail(&r, "unknown palette key");
        if ((seen & bit) != 0) return json_fail(&r, "duplicate palette key");
        seen |= bit;
        if (bit == 1) {
            int schema;
            if (json_number(&r, &schema) != 0) return -1;
            if (schema != 3) return json_fail(&r, "expected schema 3");
        } else {
            unsigned members = 0;
            int child_first = 1, child;
            if (json_take(&r, '{') != 0) return -1;
            while ((child = json_member(&r, &child_first, key)) > 0) {
                int index;
                rmgui_color_t color;
                if (bit == 2) {
                    index = strlen(key) == 6 && strncmp(key, "base0", 5) == 0 ? json_hex(key[5]) : -1;
                    if (index >= 0 && key[5] >= 'A' && key[5] <= 'F') index = -1;
                } else index = name_index(key, bit == 4 ? rmgui__style_role_names : rmgui__style_syntax_names,
                                          bit == 4 ? RMGUI_STYLE_ROLE_COUNT : RMGUI_STYLE_SYNTAX_COUNT);
                if (index < 0 || (bit == 8 && index == 0)) return json_fail(&r, "unknown palette member");
                if ((members & (1u << (unsigned)index)) != 0) return json_fail(&r, "duplicate palette member");
                members |= 1u << (unsigned)index;
                if (json_color(&r, &color) != 0) return -1;
                if (bit == 2) p.base[index] = color;
                else if (bit == 4) memcpy((unsigned char *)&p.roles + role_offsets[index], &color, sizeof color);
                else p.syntax[index] = color;
            }
            if (child < 0) return -1;
            if (bit == 2 && members != 0xffffu) return json_fail(&r, "all sixteen palette slots are required");
            if (bit == 4) p.role_mask = (uint16_t)members;
            if (bit == 8) p.syntax_mask = (uint16_t)members;
        }
    }
    if (next < 0 || json_end(&r) != 0) return -1;
    if ((seen & 3u) != 3u) return json_fail(&r, "schema and palette are required");
    *out = p;
    return 0;
}
static void json_put(json_writer *w, const char *text)
{
    size_t n = strlen(text), available = 0;
    if (w->length > SIZE_MAX - n) { w->failed = 1; return; }
    if (w->out != NULL && w->capacity > w->length) available = w->capacity - w->length - 1;
    if (available > n) available = n;
    if (available != 0) memcpy(w->out + w->length, text, available);
    w->length += n;
    if (w->out != NULL && w->capacity != 0) w->out[w->length < w->capacity ? w->length : w->capacity - 1] = '\0';
}
static void json_printf(json_writer *w, const char *format, ...)
{
    char text[96];
    int n;
    va_list args;
    va_start(args, format); n = vsnprintf(text, sizeof text, format, args); va_end(args);
    if (n < 0 || (size_t)n >= sizeof text) { w->failed = 1; return; }
    json_put(w, text);
}
static void json_quote(json_writer *w, const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    json_put(w, "\"");
    for (; *p != 0; ++p) {
        if (*p == '"' || *p == '\\') json_printf(w, "\\%c", *p);
        else if (*p < 32) json_printf(w, "\\u%04x", (unsigned)*p);
        else { char c[2] = {(char)*p, '\0'}; json_put(w, c); }
    }
    json_put(w, "\"");
}
static void json_write_color(json_writer *w, rmgui_color_t color)
{
    json_printf(w, "[%u,%u,%u,%u]", (unsigned)color.r, (unsigned)color.g, (unsigned)color.b, (unsigned)color.a);
}
static size_t json_result(json_writer *w)
{
    if (w->failed) { if (w->out != NULL && w->capacity != 0) w->out[0] = '\0'; return 0; }
    return w->length;
}
size_t rmgui_style_palette_encode_json(const rmgui_style_palette_t *palette, char *out, size_t capacity)
{
    json_writer w = {out, capacity, 0, 0};
    size_t i;
    if (out != NULL && capacity != 0) out[0] = '\0';
    if (!rmgui__style_palette_valid(palette)) return 0;
    json_put(&w, "{\"schema\":3,\"palette\":{");
    for (i = 0; i < 16; ++i) {
        json_printf(&w, "%s\"base%02x\":", i != 0 ? "," : "", (unsigned)i);
        json_write_color(&w, palette->base[i]);
    }
    json_put(&w, "},\"roles\":{");
    {
        int first = 1;
        for (i = 0; i < RMGUI_STYLE_ROLE_COUNT; ++i) if ((palette->role_mask & (1u << i)) != 0) {
            rmgui_color_t color;
            if (!first) json_put(&w, ",");
            first = 0; json_quote(&w, rmgui__style_role_names[i]); json_put(&w, ":");
            memcpy(&color, (const unsigned char *)&palette->roles + role_offsets[i], sizeof color);
            json_write_color(&w, color);
        }
    }
    json_put(&w, "},\"syntax\":{");
    {
        int first = 1;
        for (i = 1; i < RMGUI_STYLE_SYNTAX_COUNT; ++i) if ((palette->syntax_mask & (1u << i)) != 0) {
            if (!first) json_put(&w, ",");
            first = 0; json_quote(&w, rmgui__style_syntax_names[i]); json_put(&w, ":"); json_write_color(&w, palette->syntax[i]);
        }
    }
    json_put(&w, "}}");
    return json_result(&w);
}

typedef struct {
    json_reader *reader;
    rmgui_style_snapshot_t snapshot;
    unsigned char seen[JSON_ROW_CAP];
    uint16_t references[JSON_ROW_CAP];
    const rmgui_style_palette_t *palette;
    rmgui_style_palette_refs_t refs;
    rmgui_style_ext_t *ext;
} style_json;
static size_t row_index(const rmgui_style_field_t *row)
{
    const rmgui_style_field_t *first = rmgui_style_schema_field(0);
    return row != NULL ? (size_t)(row - first) : JSON_ROW_CAP;
}
static int json_value(json_reader *r, const rmgui_style_field_t *row,
                      rmgui_style_value_t *value, char *name)
{
    memset(value, 0, sizeof *value);
    json_space(r);
    if (r->pos < r->length && r->text[r->pos] == '[') {
        value->kind = RMGUI_STYLE_VALUE_COLOR;
        return json_color(r, &value->color);
    }
    if (r->pos < r->length && r->text[r->pos] == '"') {
        if (json_string(r, name, JSON_NAME_CAP) != 0) return -1;
        value->name = name;
        if (name[0] == '$') {
            value->kind = RMGUI_STYLE_VALUE_REFERENCE;
            value->reference = rmgui_style_schema_path(name + 1);
            if (value->reference == NULL) return json_fail(r, "unknown token reference");
        } else if (row != NULL && row->kind == RMGUI_STYLE_FIELD_KIND_TEXT_STYLE)
            value->kind = RMGUI_STYLE_VALUE_TEXT_STYLE;
        else if (row != NULL && row->kind == RMGUI_STYLE_FIELD_KIND_SPRING)
            value->kind = RMGUI_STYLE_VALUE_SPRING;
        else return json_fail(r, "unexpected named value");
        return 0;
    }
    value->kind = RMGUI_STYLE_VALUE_INT;
    return json_number(r, &value->integer);
}
static int palette_binding(style_json *s, const char *name, size_t role,
                            rmgui_style_value_t *value)
{
    rmgui_style_palette_ref_t ref = {RMGUI_STYLE_PALETTE_LITERAL, 0};
    json_reader *r = s->reader;
    if (s->palette == NULL) return json_fail(r, "palette reference requires palette input");
    if (strlen(name) == 7 && strncmp(name, "$base0", 6) == 0) {
        int slot = json_hex(name[6]);
        if (slot < 0 || (name[6] >= 'A' && name[6] <= 'F')) return json_fail(r, "invalid palette slot");
        ref.kind = RMGUI_STYLE_PALETTE_SLOT; ref.slot = (uint8_t)slot;
        value->color = s->palette->base[slot];
    } else if (strncmp(name, "$role.", 6) == 0 && strcmp(name + 6, rmgui__style_role_names[role]) == 0) {
        ref.kind = RMGUI_STYLE_PALETTE_ROLE;
        value->color = rmgui__style_palette_role(s->palette, role);
    } else return json_fail(r, "invalid palette reference");
    value->kind = RMGUI_STYLE_VALUE_COLOR;
    s->refs.roles[role] = ref;
    return 0;
}
static int json_section(style_json *s, rmgui_style_section_t section)
{
    json_reader *r = s->reader;
    int first = 1, next;
    char key[JSON_NAME_CAP], name[JSON_NAME_CAP];
    const char *section_name = rmgui_style_schema_section_name(section);
    if (json_take(r, '{') != 0) return -1;
    while ((next = json_member(r, &first, key)) > 0) {
        const rmgui_style_field_t *row = rmgui_style_schema_find(section_name, key);
        size_t index = row_index(row);
        rmgui_style_value_t value;
        if (row == NULL || index >= JSON_ROW_CAP) return json_fail(r, "unknown style property");
        if (s->seen[index]) return json_fail(r, "duplicate style property");
        s->seen[index] = 1;
        json_space(r);
        if (section == RMGUI_STYLE_SECTION_COLORS && r->pos < r->length && r->text[r->pos] == '"') {
            int role = name_index(key, rmgui__style_role_names, RMGUI_STYLE_ROLE_COUNT);
            memset(&value, 0, sizeof value);
            if (json_string(r, name, sizeof name) != 0) return -1;
            if (role < 0 || palette_binding(s, name, (size_t)role, &value) != 0) return -1;
        } else if (json_value(r, row, &value, name) != 0) return -1;
        if (value.kind == RMGUI_STYLE_VALUE_REFERENCE)
            s->references[index] = (uint16_t)(row_index(value.reference) + 1u);
        else if (rmgui_style_value_set(&s->snapshot, row, &value, NULL, 0) != 0)
            return json_fail(r, "invalid style value or range");
    }
    return next < 0 ? -1 : 0;
}
/* Registry counts are caller-sized. Compare earlier keys without allocating a
 * duplicate table; already-parsed values need only lexical skipping. */
static int json_unique(json_reader *r, size_t object_start, size_t key_end, const char *key)
{
    json_reader scan = *r;
    unsigned depth = 0;
    int is_key = 1;
    int matches;
    scan.pos = object_start;
    while (scan.pos < key_end) {
        char c = scan.text[scan.pos];
        if (c == '"') {
            if (json_string_scan(&scan, NULL, 0, key, &matches) != 0) return -1;
            if (depth == 0 && is_key) {
                if (json_take(&scan, ':') != 0) return -1;
                if (scan.pos < key_end && matches) return json_fail(r, "duplicate extension key");
                is_key = 0;
            }
        } else {
            ++scan.pos;
            if (c == '{' || c == '[') ++depth;
            else if (c == '}' || c == ']') { if (depth != 0) --depth; }
            else if (c == ',' && depth == 0) is_key = 1;
        }
    }
    return 0;
}
static const char *const state_names[RMGUI_STYLE_STATE_FLAG_COUNT] = {
    "hover", "pressed", "focused", "disabled", "selected", "default", "inactive"
};
static const rmgui_style_states_t state_values[RMGUI_STYLE_STATE_FLAG_COUNT] = {
    RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED, RMGUI_STYLE_STATE_FOCUSED,
    RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_DEFAULT,
    RMGUI_STYLE_STATE_INACTIVE
};
static int json_ext_properties(style_json *s, const char *class_name,
    size_t class_id, rmgui_style_states_t state)
{
    json_reader *r = s->reader;
    size_t start, key_start;
    int first = 1, next;
    char name[JSON_NAME_CAP];
    if (json_take(r, '{') != 0) return -1;
    start = r->pos;
    while ((next = json_member_span(r, &first, &key_start)) > 0) {
        const rmgui_style_ext_class_t *class_info = rmgui_style_ext_class(s->ext, class_id);
        const rmgui_style_ext_property_t *property = NULL;
        rmgui_style_ext_value_t value;
        size_t i;
        for (i = 0; i < class_info->property_count; ++i) {
            const rmgui_style_ext_property_t *candidate = rmgui_style_ext_property(s->ext, class_id, i);
            if (json_string_matches(r, key_start, candidate->name)) { property = candidate; break; }
        }
        if (property == NULL) return json_fail(r, "unknown extension property");
        if (json_unique(r, start, r->pos, property->name) != 0) return -1;
        memset(&value, 0, sizeof value);
        value.kind = property->kind;
        json_space(r);
        if (r->pos < r->length && r->text[r->pos] == '"') {
            if (property->kind == RMGUI_STYLE_EXT_ENUM) {
                size_t value_start = r->pos;
                if (json_string_scan(r, NULL, 0, NULL, NULL) != 0) return -1;
                for (i = 0; i < property->enum_count; ++i)
                    if (json_string_matches(r, value_start, property->enum_names[i])) break;
                if (i == property->enum_count || i > INT_MAX) return json_fail(r, "unknown extension enum name");
                value.integer = (int)i;
            } else {
                if (json_string(r, name, sizeof name) != 0) return -1;
                if (name[0] != '$') return json_fail(r, "expected extension reference");
                value.kind = RMGUI_STYLE_EXT_REFERENCE;
                value.reference = rmgui_style_schema_path(name + 1);
                if (value.reference == NULL) return json_fail(r, "unknown extension reference");
            }
        } else if (property->kind == RMGUI_STYLE_EXT_COLOR) {
            if (json_color(r, &value.color) != 0) return -1;
        } else {
            if (property->kind == RMGUI_STYLE_EXT_ENUM || property->kind == RMGUI_STYLE_EXT_REFERENCE)
                return json_fail(r, "extension value requires a name");
            if (json_number(r, &value.integer) != 0) return -1;
        }
        if (rmgui_style_ext_author(s->ext, class_name, property->name, state, &value) != 0)
            return json_fail(r, "invalid extension value or range");
    }
    return next < 0 ? -1 : 0;
}
static int json_extensions(style_json *s)
{
    json_reader *r = s->reader;
    size_t start, key_start;
    int first = 1, next;
    char key[JSON_NAME_CAP];
    if (s->ext == NULL) return json_fail(r, "extension input requires extension registry");
    if (json_take(r, '{') != 0) return -1;
    start = r->pos;
    while ((next = json_member_span(r, &first, &key_start)) > 0) {
        const rmgui_style_ext_class_t *class_info = NULL;
        const char *class_name;
        size_t class_id, i;
        unsigned seen = 0;
        int child_first = 1, child;
        for (i = 0; i < s->ext->class_count; ++i)
            if (json_string_matches(r, key_start, s->ext->classes[i].name)) {
                class_info = &s->ext->classes[i]; break;
            }
        if (class_info == NULL) return json_fail(r, "unknown extension class");
        class_name = class_info->name;
        if (json_unique(r, start, r->pos, class_name) != 0) return -1;
        class_id = RMGUI_STYLE_CLASS_COUNT + (size_t)(class_info - s->ext->classes);
        if (json_take(r, '{') != 0) return -1;
        while ((child = json_member(r, &child_first, key)) > 0) {
            unsigned bit;
            if (strcmp(key, "values") == 0) bit = 1;
            else if (strcmp(key, "states") == 0) bit = 2;
            else return json_fail(r, "unknown extension class key");
            if ((seen & bit) != 0) return json_fail(r, "duplicate extension class key");
            seen |= bit;
            if (bit == 1) {
                if (json_ext_properties(s, class_name, class_id, 0) != 0) return -1;
            } else {
                unsigned states = 0;
                int state_first = 1, state_next;
                if (json_take(r, '{') != 0) return -1;
                while ((state_next = json_member(r, &state_first, key)) > 0) {
                    int index = name_index(key, state_names, RMGUI_STYLE_STATE_FLAG_COUNT);
                    if (index < 0) return json_fail(r, "unknown extension state");
                    if ((states & (1u << (unsigned)index)) != 0) return json_fail(r, "duplicate extension state");
                    states |= 1u << (unsigned)index;
                    if (json_ext_properties(s, class_name, class_id, state_values[index]) != 0) return -1;
                }
                if (state_next < 0) return -1;
            }
        }
        if (child < 0) return -1;
    }
    return next < 0 ? -1 : 0;
}
static int decode_style(const char *text, size_t length, size_t max_bytes,
    const rmgui_style_palette_t *palette, rmgui_style_snapshot_t *out,
    rmgui_style_palette_refs_t *refs_out, rmgui_style_ext_t *ext,
    rmgui_style_ext_t *scratch, char *error, size_t error_cap)
{
    json_reader r;
    style_json s;
    char key[JSON_NAME_CAP], scheme[JSON_NAME_CAP] = "default";
    unsigned seen = 0;
    int first = 1, next;
    size_t i;
    rmgui_style_value_t color_values[RMGUI_STYLE_ROLE_COUNT];
    if (json_begin(&r, text, length, max_bytes, error, error_cap) != 0) return -1;
    if (out == NULL || (palette != NULL && !rmgui__style_palette_valid(palette)))
        return json_fail(&r, "invalid style output or palette");
    if (rmgui_style_schema_field_count() > JSON_ROW_CAP) return json_fail(&r, "schema exceeds codec row capacity");
    if (ext != NULL && (scratch == NULL || scratch == ext || rmgui_style_ext_copy(scratch, ext) != 0))
        return json_fail(&r, "invalid extension scratch storage");
    memset(&s, 0, sizeof s);
    s.reader = &r; s.snapshot = *rmgui_style_builtin(); s.palette = palette; s.ext = ext != NULL ? scratch : NULL;
    if (json_take(&r, '{') != 0) return -1;
    while ((next = json_member(&r, &first, key)) > 0) {
        unsigned bit;
        rmgui_style_section_t section = RMGUI_STYLE_SECTION_COUNT;
        if (strcmp(key, "schema") == 0) bit = 1;
        else if (strcmp(key, "scheme") == 0) bit = 2;
        else if (strcmp(key, "templates") == 0) bit = 4;
        else if (strcmp(key, "classes") == 0) bit = 8;
        else {
            for (i = 0; i < RMGUI_STYLE_SECTION_COUNT; ++i)
                if ((i < RMGUI_STYLE_SECTION_BUTTON || i == RMGUI_STYLE_SECTION_DESKTOP) &&
                    strcmp(key, rmgui_style_schema_section_name((rmgui_style_section_t)i)) == 0)
                    section = (rmgui_style_section_t)i;
            if (section == RMGUI_STYLE_SECTION_COUNT) return json_fail(&r, "unknown style key");
            bit = 1u << (4u + (unsigned)section);
        }
        if ((seen & bit) != 0) return json_fail(&r, "duplicate style key");
        seen |= bit;
        if (bit == 1) {
            int schema;
            if (json_number(&r, &schema) != 0) return -1;
            if (schema != 3) return json_fail(&r, "expected schema 3");
        } else if (bit == 2) {
            if (json_string(&r, scheme, sizeof scheme) != 0) return -1;
        } else if (bit == 4) {
            unsigned templates = 0;
            int template_first = 1, template_next;
            if (json_take(&r, '{') != 0) return -1;
            while ((template_next = json_member(&r, &template_first, key)) > 0) {
                for (i = RMGUI_STYLE_SECTION_BUTTON; i < RMGUI_STYLE_SECTION_DESKTOP; ++i)
                    if (strcmp(key, rmgui_style_schema_section_name((rmgui_style_section_t)i)) == 0) break;
                if (i == RMGUI_STYLE_SECTION_DESKTOP) return json_fail(&r, "unknown template");
                if ((templates & (1u << i)) != 0) return json_fail(&r, "duplicate template");
                templates |= 1u << i;
                if (json_section(&s, (rmgui_style_section_t)i) != 0) return -1;
            }
            if (template_next < 0) return -1;
        } else if (bit == 8) {
            if (json_extensions(&s) != 0) return -1;
        } else if (json_section(&s, section) != 0) return -1;
    }
    if (next < 0 || json_end(&r) != 0) return -1;
    if ((seen & 1u) == 0) return json_fail(&r, "schema is required");
    /* Scheme application is independent of object member order. */
    for (i = 0; i < RMGUI_STYLE_ROLE_COUNT; ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_find("colors", rmgui__style_role_names[i]);
        if (rmgui_style_value_get(&s.snapshot, row, &color_values[i], NULL, 0) != 0)
            return json_fail(&r, "invalid color token");
    }
    if (strcmp(scheme, "user") == 0) {
        if (palette == NULL) return json_fail(&r, "user scheme requires palette input");
        for (i = 0; i < RMGUI_STYLE_ROLE_COUNT; ++i) {
            const rmgui_style_field_t *row = rmgui_style_schema_find("colors", rmgui__style_role_names[i]);
            rmgui_style_value_t value;
            memset(&value, 0, sizeof value); value.kind = RMGUI_STYLE_VALUE_COLOR; value.color = rmgui__style_palette_role(palette, i);
            if (rmgui_style_value_set(&s.snapshot, row, &value, NULL, 0) != 0) return json_fail(&r, "invalid user palette");
            if (!s.seen[row_index(row)]) s.refs.roles[i].kind = RMGUI_STYLE_PALETTE_ROLE;
        }
    } else {
        rmgui_style_value_t value;
        memset(&value, 0, sizeof value); value.kind = RMGUI_STYLE_VALUE_SCHEME; value.name = scheme;
        if (rmgui_style_value_set(&s.snapshot, NULL, &value, NULL, 0) != 0) return json_fail(&r, "unknown scheme name");
    }
    for (i = 0; i < RMGUI_STYLE_ROLE_COUNT; ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_find("colors", rmgui__style_role_names[i]);
        if (s.seen[row_index(row)] && rmgui_style_value_set(&s.snapshot, row, &color_values[i], NULL, 0) != 0)
            return json_fail(&r, "invalid color override");
        if (s.refs.roles[i].kind != RMGUI_STYLE_PALETTE_LITERAL) s.snapshot.scheme = RMGUI_STYLE_SCHEME_DEFAULT;
    }
    for (i = 0; i < rmgui_style_schema_field_count(); ++i)
        if (s.references[i] != 0) {
            rmgui_style_value_t value = {0};
            value.kind = RMGUI_STYLE_VALUE_REFERENCE;
            value.reference = rmgui_style_schema_field(s.references[i] - 1u);
            if (rmgui_style_value_set(&s.snapshot, rmgui_style_schema_field(i),
                                      &value, NULL, 0) != 0)
                return json_fail(&r, "invalid style token reference or range");
        }
    if (rmgui_style_validate(&s.snapshot, NULL, 0) != 0) return json_fail(&r, "invalid style invariants");
    if (ext != NULL && rmgui_style_ext_copy(ext, scratch) != 0) return json_fail(&r, "cannot commit extension storage");
    *out = s.snapshot;
    if (refs_out != NULL) *refs_out = s.refs;
    return 0;
}
int rmgui_style_decode_json(const char *text, size_t length, size_t max_bytes,
    rmgui_style_snapshot_t *out, char *error, size_t error_cap)
{
    return decode_style(text, length, max_bytes, NULL, out, NULL, NULL, NULL, error, error_cap);
}
int rmgui_style_decode_with_palette_json(const char *text, size_t length, size_t max_bytes,
    const rmgui_style_palette_t *palette, rmgui_style_snapshot_t *out,
    rmgui_style_palette_refs_t *refs_out, char *error, size_t error_cap)
{
    if (palette == NULL) {
        json_reader r;
        (void)json_begin(&r, text, length, max_bytes, error, error_cap);
        return json_fail(&r, "NULL palette input");
    }
    return decode_style(text, length, max_bytes, palette, out, refs_out, NULL, NULL, error, error_cap);
}
int rmgui_style_decode_with_ext_json(const char *text, size_t length, size_t max_bytes,
    rmgui_style_snapshot_t *out, rmgui_style_ext_t *ext, rmgui_style_ext_t *scratch,
    char *error, size_t error_cap)
{
    if (ext == NULL) {
        json_reader r;
        (void)json_begin(&r, text, length, max_bytes, error, error_cap);
        return json_fail(&r, "NULL extension registry");
    }
    return decode_style(text, length, max_bytes, NULL, out, NULL, ext, scratch, error, error_cap);
}

static void json_write_reference(json_writer *w, const rmgui_style_field_t *row)
{
    if (row == NULL) { w->failed = 1; return; }
    json_put(w, "\"$");
    json_put(w, rmgui_style_schema_section_name((rmgui_style_section_t)row->section));
    json_put(w, "."); json_put(w, rmgui_style_field_name(row)); json_put(w, "\"");
}
static void json_write_value(json_writer *w, const rmgui_style_value_t *value)
{
    switch (value->kind) {
    case RMGUI_STYLE_VALUE_INT: json_printf(w, "%d", value->integer); break;
    case RMGUI_STYLE_VALUE_COLOR: json_write_color(w, value->color); break;
    case RMGUI_STYLE_VALUE_REFERENCE: json_write_reference(w, value->reference); break;
    case RMGUI_STYLE_VALUE_TEXT_STYLE: case RMGUI_STYLE_VALUE_SPRING: case RMGUI_STYLE_VALUE_SCHEME:
        if (value->name == NULL) w->failed = 1; else json_quote(w, value->name);
        break;
    default: w->failed = 1; break;
    }
}
static void json_write_section(json_writer *w, const rmgui_style_snapshot_t *snapshot,
    rmgui_style_section_t section, const rmgui_style_palette_refs_t *refs)
{
    size_t count, i;
    const rmgui_style_field_t *rows = rmgui_style_schema_section_fields(section, &count);
    json_quote(w, rmgui_style_schema_section_name(section)); json_put(w, ":{");
    for (i = 0; i < count; ++i) {
        rmgui_style_value_t value;
        const char *name = rmgui_style_field_name(&rows[i]);
        if (i != 0) json_put(w, ",");
        json_quote(w, name); json_put(w, ":");
        if (refs != NULL && section == RMGUI_STYLE_SECTION_COLORS) {
            int role = name_index(name, rmgui__style_role_names, RMGUI_STYLE_ROLE_COUNT);
            if (role < 0) { w->failed = 1; return; }
            if (refs->roles[role].kind == RMGUI_STYLE_PALETTE_SLOT) {
                json_printf(w, "\"$base%02x\"", (unsigned)refs->roles[role].slot);
                continue;
            }
            if (refs->roles[role].kind == RMGUI_STYLE_PALETTE_ROLE) {
                json_put(w, "\"$role."); json_put(w, name); json_put(w, "\""); continue;
            }
        }
        if (rmgui_style_value_get(snapshot, &rows[i], &value, NULL, 0) != 0) { w->failed = 1; return; }
        json_write_value(w, &value);
    }
    json_put(w, "}");
}
static void json_write_ext_value(json_writer *w, const rmgui_style_ext_property_t *property,
    const rmgui_style_ext_value_t *value)
{
    switch (value->kind) {
    case RMGUI_STYLE_EXT_INT: case RMGUI_STYLE_EXT_LENGTH: json_printf(w, "%d", value->integer); break;
    case RMGUI_STYLE_EXT_COLOR: json_write_color(w, value->color); break;
    case RMGUI_STYLE_EXT_REFERENCE: json_write_reference(w, value->reference); break;
    case RMGUI_STYLE_EXT_ENUM:
        if (value->integer < 0 || (size_t)value->integer >= property->enum_count) w->failed = 1;
        else json_quote(w, property->enum_names[value->integer]);
        break;
    default: w->failed = 1; break;
    }
}
static int json_ext_valid_visit(void *user, size_t class_id, const char *class_name,
    const rmgui_style_ext_property_t *property, rmgui_style_states_t state,
    const rmgui_style_ext_value_t *value)
{
    (void)user; (void)class_id; (void)class_name; (void)property; (void)state; (void)value;
    return 0;
}
static void json_write_extensions(json_writer *w, const rmgui_style_ext_t *ext)
{
    size_t i, j, k;
    json_put(w, ",\"classes\":{");
    for (i = 0; i < ext->class_count; ++i) {
        const rmgui_style_ext_class_t *class_info = &ext->classes[i];
        int first_state = 1;
        if (i != 0) json_put(w, ",");
        json_quote(w, class_info->name); json_put(w, ":{\"values\":{");
        for (j = 0; j < class_info->property_count; ++j) {
            const rmgui_style_ext_slot_t *slot = &ext->properties[class_info->property_offset + j];
            if (j != 0) json_put(w, ",");
            json_quote(w, slot->property.name); json_put(w, ":");
            json_write_ext_value(w, &slot->property, &slot->values[0]);
        }
        json_put(w, "},\"states\":{");
        for (k = 0; k < RMGUI_STYLE_STATE_FLAG_COUNT; ++k) {
            int first_property = 1;
            for (j = 0; j < class_info->property_count; ++j) {
                const rmgui_style_ext_slot_t *slot = &ext->properties[class_info->property_offset + j];
                unsigned bit_index;
                if ((slot->states & state_values[k]) == 0) continue;
                if (first_property) {
                    if (!first_state) json_put(w, ",");
                    first_state = 0;
                    json_quote(w, state_names[k]); json_put(w, ":{");
                } else json_put(w, ",");
                first_property = 0;
                for (bit_index = 0; bit_index < RMGUI_STYLE_STATE_FLAG_COUNT; ++bit_index)
                    if (state_values[k] == (1u << bit_index)) break;
                json_quote(w, slot->property.name); json_put(w, ":");
                json_write_ext_value(w, &slot->property, &slot->values[bit_index + 1u]);
            }
            if (!first_property) json_put(w, "}");
        }
        json_put(w, "}}");
    }
    json_put(w, "}");
}
static size_t encode_style(const rmgui_style_snapshot_t *snapshot,
    const rmgui_style_palette_refs_t *refs, const rmgui_style_ext_t *ext,
    char *out, size_t capacity)
{
    json_writer w = {out, capacity, 0, 0};
    rmgui_style_value_t scheme;
    size_t i;
    if (out != NULL && capacity != 0) out[0] = '\0';
    if (rmgui_style_validate(snapshot, NULL, 0) != 0 ||
        (refs != NULL && !rmgui__style_palette_refs_valid(refs)) ||
        (ext != NULL && rmgui_style_ext_walk(ext, json_ext_valid_visit, NULL) != 0)) return 0;
    if (rmgui_style_value_get(snapshot, NULL, &scheme, NULL, 0) != 0) return 0;
    json_put(&w, "{\"schema\":3,\"scheme\":"); json_write_value(&w, &scheme);
    for (i = 0; i < RMGUI_STYLE_SECTION_BUTTON; ++i) {
        json_put(&w, ","); json_write_section(&w, snapshot, (rmgui_style_section_t)i, refs);
    }
    json_put(&w, ",\"templates\":{");
    for (i = RMGUI_STYLE_SECTION_BUTTON; i < RMGUI_STYLE_SECTION_DESKTOP; ++i) {
        if (i != RMGUI_STYLE_SECTION_BUTTON) json_put(&w, ",");
        json_write_section(&w, snapshot, (rmgui_style_section_t)i, refs);
    }
    json_put(&w, "},"); json_write_section(&w, snapshot, RMGUI_STYLE_SECTION_DESKTOP, refs);
    if (ext != NULL) json_write_extensions(&w, ext);
    json_put(&w, "}");
    return json_result(&w);
}
size_t rmgui_style_encode_json(const rmgui_style_snapshot_t *snapshot, char *out, size_t capacity)
{
    return encode_style(snapshot, NULL, NULL, out, capacity);
}
size_t rmgui_style_encode_with_palette_json(const rmgui_style_snapshot_t *snapshot,
    const rmgui_style_palette_refs_t *refs, char *out, size_t capacity)
{
    if (refs == NULL) { if (out != NULL && capacity != 0) out[0] = '\0'; return 0; }
    return encode_style(snapshot, refs, NULL, out, capacity);
}
size_t rmgui_style_encode_with_ext_json(const rmgui_style_snapshot_t *snapshot,
    const rmgui_style_ext_t *ext, char *out, size_t capacity)
{
    if (ext == NULL) { if (out != NULL && capacity != 0) out[0] = '\0'; return 0; }
    return encode_style(snapshot, NULL, ext, out, capacity);
}
