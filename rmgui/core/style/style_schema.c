/* Fixed read-only schema: row offsets, KDL spellings and contiguous sections. */
#include "style_schema.h"
#include "style_internal.h"
#include <string.h>

_Static_assert(RMGUI_STYLE_CLASS_COUNT == 12, "schema-3 has twelve classes");
_Static_assert(RMGUI_STYLE_SECTION_COUNT == 16, "schema-3 has sixteen sections");
_Static_assert(STYLE_ROW_COLORS_focus < UINT8_MAX,
               "token targets fit one-based uint8_t references");

#define NAME_MEMBER_INT(S,n,k,m,lo,hi,f) char S##_##n[sizeof k];
#define NAME_MEMBER_COLOR(S,n,k,m,f) char S##_##n[sizeof k];
#define NAME_MEMBER_TEXT(S,n,k,m) char S##_##n[sizeof k];
#define NAME_MEMBER_SPRING(S,n,k,m,lo,hi,f) char S##_##n[sizeof k];
#define NAME_MEMBERS(S) STYLE_ROWS_##S(S,NAME_MEMBER_INT,NAME_MEMBER_COLOR,NAME_MEMBER_TEXT,NAME_MEMBER_SPRING)
#define NAME_TEXT_INT(S,n,k,m,lo,hi,f) k,
#define NAME_TEXT_COLOR(S,n,k,m,f) k,
#define NAME_TEXT_TEXT(S,n,k,m) k,
#define NAME_TEXT_SPRING(S,n,k,m,lo,hi,f) k,
#define NAME_TEXTS(S) STYLE_ROWS_##S(S,NAME_TEXT_INT,NAME_TEXT_COLOR,NAME_TEXT_TEXT,NAME_TEXT_SPRING)
typedef struct { STYLE_SECTIONS(NAME_MEMBERS) } style_name_pool_t;
static const style_name_pool_t NAMES = { STYLE_SECTIONS(NAME_TEXTS) };
_Static_assert(sizeof(style_name_pool_t) <= UINT16_MAX, "name offsets fit uint16_t");

#define ROW_INT(S,n,k,m,lo,hi,f) {(uint16_t)offsetof(style_name_pool_t,S##_##n), (uint16_t)offsetof(rmgui_style_snapshot_t,m), (lo), (hi), RMGUI_STYLE_SECTION_##S, RMGUI_STYLE_FIELD_KIND_INT, (f)},
#define ROW_COLOR(S,n,k,m,f) {(uint16_t)offsetof(style_name_pool_t,S##_##n), (uint16_t)offsetof(rmgui_style_snapshot_t,m), 0, 255, RMGUI_STYLE_SECTION_##S, RMGUI_STYLE_FIELD_KIND_COLOR, (f)},
#define ROW_TEXT(S,n,k,m) {(uint16_t)offsetof(style_name_pool_t,S##_##n), (uint16_t)offsetof(rmgui_style_snapshot_t,m), 0, RMGUI_STYLE_TEXT_COUNT-1, RMGUI_STYLE_SECTION_##S, RMGUI_STYLE_FIELD_KIND_TEXT_STYLE, 0u},
#define ROW_SPRING(S,n,k,m,lo,hi,f) {(uint16_t)offsetof(style_name_pool_t,S##_##n), (uint16_t)offsetof(rmgui_style_snapshot_t,m), (lo), (hi), RMGUI_STYLE_SECTION_##S, RMGUI_STYLE_FIELD_KIND_SPRING, (f)},
#define ROWS(S) STYLE_ROWS_##S(S,ROW_INT,ROW_COLOR,ROW_TEXT,ROW_SPRING)
static const rmgui_style_field_t SCHEMA[STYLE_ROW_COUNT] = { STYLE_SECTIONS(ROWS) };
_Static_assert(sizeof(rmgui_style_snapshot_t) <= UINT16_MAX, "snapshot offsets fit uint16_t");
_Static_assert(sizeof(rmgui_color_t) == 4u, "palette entries are RGBA bytes");
#define BYTES_INT(S,n,k,m,lo,hi,f) +sizeof(((rmgui_style_snapshot_t *)0)->m)
#define BYTES_COLOR(S,n,k,m,f) +sizeof(((rmgui_style_snapshot_t *)0)->m)
#define BYTES_TEXT(S,n,k,m) +sizeof(((rmgui_style_snapshot_t *)0)->m)
#define BYTES_SPRING(S,n,k,m,lo,hi,f) +sizeof(((rmgui_style_snapshot_t *)0)->m)
#define BYTES(S) STYLE_ROWS_##S(S,BYTES_INT,BYTES_COLOR,BYTES_TEXT,BYTES_SPRING)
_Static_assert(0 STYLE_SECTIONS(BYTES) == offsetof(rmgui_style_snapshot_t,token_ref),
               "all declaration bytes must have exactly one row");
_Static_assert(offsetof(rmgui_style_snapshot_t,scheme) ==
               offsetof(rmgui_style_snapshot_t,token_ref) + 384,
               "all 384 reference slots precede scheme metadata");
#define WIDTH_INT(S,n,k,m,lo,hi,f) _Static_assert(sizeof(((rmgui_style_snapshot_t *)0)->m)==sizeof(int16_t), #m " must be int16_t");
#define WIDTH_COLOR(S,n,k,m,f) _Static_assert(sizeof(((rmgui_style_snapshot_t *)0)->m)==sizeof(rmgui_color_t), #m " must be RGBA");
#define WIDTH_TEXT(S,n,k,m) _Static_assert(sizeof(((rmgui_style_snapshot_t *)0)->m)==sizeof(int16_t), #m " must be int16_t");
#define WIDTH_SPRING(S,n,k,m,lo,hi,f) WIDTH_INT(S,n,k,m,lo,hi,f)
#define WIDTHS(S) STYLE_ROWS_##S(S,WIDTH_INT,WIDTH_COLOR,WIDTH_TEXT,WIDTH_SPRING)
STYLE_SECTIONS(WIDTHS)
#define ONE_INT(S,n,k,m,lo,hi,f) +1
#define ONE_COLOR(S,n,k,m,f) +1
#define ONE_TEXT(S,n,k,m) +1
#define ONE_SPRING(S,n,k,m,lo,hi,f) +1
#define SPAN(S) SPAN_FIRST_##S, SPAN_LAST_##S=SPAN_FIRST_##S+(0 STYLE_ROWS_##S(S,ONE_INT,ONE_COLOR,ONE_TEXT,ONE_SPRING))-1,
enum { STYLE_SECTIONS(SPAN) SPAN_END };
_Static_assert((int)SPAN_END == (int)STYLE_ROW_COUNT, "all rows included in spans");
#define SEQUENCE(S) SEQUENCE_##S,
enum { STYLE_SECTIONS(SEQUENCE) SEQUENCE_END };
#define ORDER(S) _Static_assert((int)SEQUENCE_##S==(int)RMGUI_STYLE_SECTION_##S, "section enum/table order");
STYLE_SECTIONS(ORDER)
_Static_assert((int)SEQUENCE_END==(int)RMGUI_STYLE_SECTION_COUNT, "every section listed");
typedef struct { const char *name; uint16_t first, count; } section_row_t;
#define SECTION_SPAN(S) (uint16_t)SPAN_FIRST_##S, (uint16_t)(SPAN_LAST_##S-SPAN_FIRST_##S+1)
static const section_row_t SECTIONS[RMGUI_STYLE_SECTION_COUNT] = {
    {"spacing", SECTION_SPAN(SPACING)},
    {"font-size-delta", SECTION_SPAN(FONT_SIZE_DELTA)},
    {"colors", SECTION_SPAN(COLORS)},
    {"button", SECTION_SPAN(BUTTON)},
    {"dropdown", SECTION_SPAN(DROPDOWN)},
    {"slider", SECTION_SPAN(SLIDER)},
    {"choice", SECTION_SPAN(CHOICE)},
    {"list-row", SECTION_SPAN(LIST_ROW)},
    {"text-field", SECTION_SPAN(TEXT_FIELD)},
    {"tab", SECTION_SPAN(TAB)},
    {"window", SECTION_SPAN(WINDOW)},
    {"context-menu", SECTION_SPAN(CONTEXT_MENU)},
    {"chart", SECTION_SPAN(CHART)},
    {"progress", SECTION_SPAN(PROGRESS)},
    {"scrollbar", SECTION_SPAN(SCROLLBAR)},
    {"desktop", SECTION_SPAN(DESKTOP)}
};
_Static_assert((int)RMGUI_STYLE_SECTION_SCROLLBAR-(int)RMGUI_STYLE_SECTION_BUTTON ==
               (int)RMGUI_STYLE_CLASS_SCROLLBAR-(int)RMGUI_STYLE_CLASS_BUTTON,
               "classes map to contiguous template sections");
const char rmgui__style_text_names[RMGUI_STYLE_TEXT_COUNT][8] = {
    "body", "heading", "control"
};
const char rmgui__style_spring_names[RMGUI_STYLE_SPRING_COUNT][9] = {
    "balanced", "springy", "soft"
};
size_t rmgui_style_schema_field_count(void) { return STYLE_ROW_COUNT; }
const rmgui_style_field_t *rmgui_style_schema_field(size_t index)
{ return index < STYLE_ROW_COUNT ? &SCHEMA[index] : NULL; }
const rmgui_style_field_t *rmgui_style_schema_section_fields(rmgui_style_section_t section, size_t *count)
{
    if ((unsigned)section >= RMGUI_STYLE_SECTION_COUNT) {
        if (count) *count = 0;
        return NULL;
    }
    if (count) *count = SECTIONS[section].count;
    return &SCHEMA[SECTIONS[section].first];
}
const char *rmgui_style_schema_section_name(rmgui_style_section_t section)
{ return (unsigned)section < RMGUI_STYLE_SECTION_COUNT ? SECTIONS[section].name : ""; }
rmgui_style_section_t rmgui_style_schema_class_section(rmgui_style_class_t class_id)
{
    return (unsigned)class_id < RMGUI_STYLE_CLASS_COUNT
        ? (rmgui_style_section_t)(RMGUI_STYLE_SECTION_BUTTON + class_id)
        : RMGUI_STYLE_SECTION_COUNT;
}
const rmgui_style_field_t *rmgui__style_schema_find(rmgui_style_section_t section, const char *name)
{
    const rmgui_style_field_t *rows;
    size_t count, i;
    rows = rmgui_style_schema_section_fields(section, &count);
    if (!rows || !name) return NULL;
    for (i=0;i<count;++i) {
        const char *spelling=rmgui_style_field_name(&rows[i]);
        size_t j=0;
        while (name[j] && spelling[j] &&
               (name[j]==spelling[j] || (name[j]=='_' && spelling[j]=='-'))) ++j;
        if (!name[j] && !spelling[j]) return &rows[i];
    }
    return NULL;
}
const char *rmgui_style_field_name(const rmgui_style_field_t *field)
{ return (const char *)(const void *)&NAMES + field->name_offset; }
static size_t row_index(const rmgui_style_field_t *field)
{ return (size_t)(field-SCHEMA); } /* field is a schema row (public precondition) */
int rmgui__style_schema2_row(const rmgui_style_field_t *field)
{
    size_t index;
    if (!field) return 0;
    index = row_index(field);
    return field->section != RMGUI_STYLE_SECTION_PROGRESS &&
           field->section != RMGUI_STYLE_SECTION_SCROLLBAR &&
           !(index >= STYLE_ROW_WINDOW_title_height &&
             index <= STYLE_ROW_WINDOW_title_button_inactive);
}
const rmgui_style_field_t *rmgui_style_field_reference(const rmgui_style_snapshot_t *style,
                                                       const rmgui_style_field_t *field)
{
    unsigned ref;
    if (!style || !field) return NULL;
    ref=style->token_ref[row_index(field)];
    return ref && ref <= STYLE_ROW_COUNT ? &SCHEMA[ref-1u] : NULL;
}
static int token_compatible(const rmgui_style_field_t *field,
                            const rmgui_style_field_t *token)
{
    if (field->section < RMGUI_STYLE_SECTION_BUTTON ||
        field->kind == RMGUI_STYLE_FIELD_KIND_TEXT_STYLE ||
        field->kind == RMGUI_STYLE_FIELD_KIND_SPRING) return 0;
    return field->kind == RMGUI_STYLE_FIELD_KIND_COLOR
        ? token->section == RMGUI_STYLE_SECTION_COLORS &&
          token->kind == RMGUI_STYLE_FIELD_KIND_COLOR
        : token->section == RMGUI_STYLE_SECTION_SPACING &&
          token->kind == RMGUI_STYLE_FIELD_KIND_INT &&
          !(field->flags & RMGUI_STYLE_FIELD_LITERAL);
}
static int literal_int(const rmgui_style_snapshot_t *style,
                       const rmgui_style_field_t *field)
{
    int16_t value;
    memcpy(&value,(const unsigned char *)style+field->offset,sizeof value);
    return value;
}
int rmgui_style_field_set_reference(rmgui_style_snapshot_t *style,
                                    const rmgui_style_field_t *field,
                                    const rmgui_style_field_t *token)
{
    if (!style || !field || field->section < RMGUI_STYLE_SECTION_BUTTON ||
        (field->kind != RMGUI_STYLE_FIELD_KIND_INT &&
         field->kind != RMGUI_STYLE_FIELD_KIND_COLOR))
        return -1;
    if (token) {
        int value;
        if (!token_compatible(field,token)) return -1;
        if (field->kind == RMGUI_STYLE_FIELD_KIND_INT) {
            value=literal_int(style,token);
            if (value < field->min || value > field->max) return -1;
        }
    }
    style->token_ref[row_index(field)] = token ? (uint8_t)(row_index(token)+1u) : 0;
    return 0;
}
int rmgui_style_field_int(const rmgui_style_snapshot_t *style,
                          const rmgui_style_field_t *field)
{
    const rmgui_style_field_t *token;
    if (!style || !field || field->kind == RMGUI_STYLE_FIELD_KIND_COLOR) return 0;
    token=rmgui_style_field_reference(style,field);
    return literal_int(style,token ? token : field);
}
void rmgui__style_field_store(rmgui_style_snapshot_t *style,
                              const rmgui_style_field_t *field, int value)
{
    int16_t stored=(int16_t)value;
    memcpy((unsigned char *)style+field->offset,&stored,sizeof stored);
}
int rmgui_style_field_set_int(rmgui_style_snapshot_t *style,
                              const rmgui_style_field_t *field, int value)
{
    int changed;
    if (!style || !field || field->kind == RMGUI_STYLE_FIELD_KIND_COLOR) return 0;
    if (value < field->min) value=field->min;
    if (value > field->max) value=field->max;
    changed=rmgui_style_field_int(style,field)!=value ||
            style->token_ref[row_index(field)]!=0;
    rmgui__style_field_store(style,field,value);
    style->token_ref[row_index(field)]=0;
    return changed;
}
rmgui_color_t rmgui_style_field_color(const rmgui_style_snapshot_t *style,
                                      const rmgui_style_field_t *field)
{
    rmgui_color_t color={0,0,0,0};
    const rmgui_style_field_t *token;
    if (!style || !field || field->kind != RMGUI_STYLE_FIELD_KIND_COLOR) return color;
    token=rmgui_style_field_reference(style,field);
    memcpy(&color,(const unsigned char *)style+(token ? token : field)->offset,sizeof color);
    return color;
}
int rmgui_style_field_set_color(rmgui_style_snapshot_t *style,
                                const rmgui_style_field_t *field,
                                rmgui_color_t color)
{
    unsigned char *at;
    int changed;
    if (!style || !field || field->kind != RMGUI_STYLE_FIELD_KIND_COLOR) return 0;
    {
        rmgui_color_t effective=rmgui_style_field_color(style,field);
        changed=memcmp(&effective,&color,sizeof color)!=0;
    }
    at=(unsigned char *)style+field->offset;
    changed = changed || style->token_ref[row_index(field)] != 0;
    memcpy(at,&color,sizeof color);
    style->token_ref[row_index(field)]=0;
    return changed;
}

static int name_equal(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && *b && (*a == *b || (*a == '_' && *b == '-'))) {
        ++a;
        ++b;
    }
    return !*a && !*b;
}

const rmgui_style_field_t *rmgui_style_schema_find(const char *section,
                                                  const char *name)
{
    size_t i;
    for (i = 0; i < RMGUI_STYLE_SECTION_COUNT; ++i)
        if (name_equal(section, SECTIONS[i].name))
            return rmgui__style_schema_find((rmgui_style_section_t)i, name);
    return NULL;
}

const rmgui_style_field_t *rmgui_style_schema_path(const char *path)
{
    const char *dot;
    size_t i, length;
    if (!path || !(dot = strchr(path, '.')) || strchr(dot + 1, '.')) return NULL;
    length = (size_t)(dot - path);
    for (i = 0; i < RMGUI_STYLE_SECTION_COUNT; ++i) {
        size_t j;
        const char *name = SECTIONS[i].name;
        if (strlen(name) != length) continue;
        for (j = 0; j < length; ++j)
            if (path[j] != name[j] && !(path[j] == '_' && name[j] == '-')) break;
        if (j == length)
            return rmgui__style_schema_find((rmgui_style_section_t)i, dot + 1);
    }
    return NULL;
}

static int valid_row(const rmgui_style_field_t *row)
{
    uintptr_t address = (uintptr_t)(const void *)row;
    uintptr_t first = (uintptr_t)(const void *)SCHEMA;
    return address >= first && address - first < sizeof SCHEMA &&
           (address - first) % sizeof SCHEMA[0] == 0;
}

static int value_error(char *error, size_t cap, const char *message)
{
    rmgui__style_copy_error(error, cap, message);
    return -1;
}

int rmgui_style_value_get(const rmgui_style_snapshot_t *snapshot,
                          const rmgui_style_field_t *row,
                          rmgui_style_value_t *out, char *error, size_t error_cap)
{
    rmgui_style_value_t value = {0};
    if (!snapshot || !out || (row && !valid_row(row)))
        return value_error(error, error_cap, "invalid style value arguments");
    if (!row) {
        value.kind = RMGUI_STYLE_VALUE_SCHEME;
        value.name = rmgui_style_scheme_name((rmgui_style_scheme_t)snapshot->scheme);
        if (!value.name) return value_error(error, error_cap, "invalid scheme");
    } else if ((value.reference = rmgui_style_field_reference(snapshot, row)) != NULL) {
        if (!token_compatible(row, value.reference) ||
            (row->kind == RMGUI_STYLE_FIELD_KIND_INT &&
             (literal_int(snapshot, value.reference) < row->min ||
              literal_int(snapshot, value.reference) > row->max)))
            return value_error(error, error_cap, "invalid style token reference");
        value.kind = RMGUI_STYLE_VALUE_REFERENCE;
    } else if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
        value.kind = RMGUI_STYLE_VALUE_COLOR;
        value.color = rmgui_style_field_color(snapshot, row);
    } else {
        value.integer = rmgui_style_field_int(snapshot, row);
        if (value.integer < row->min || value.integer > row->max)
            return value_error(error, error_cap, "style integer outside schema range");
        if (row->kind == RMGUI_STYLE_FIELD_KIND_TEXT_STYLE) {
            value.kind = RMGUI_STYLE_VALUE_TEXT_STYLE;
            value.name = rmgui__style_text_names[value.integer];
        } else if (row->kind == RMGUI_STYLE_FIELD_KIND_SPRING) {
            value.kind = RMGUI_STYLE_VALUE_SPRING;
            value.name = rmgui__style_spring_names[value.integer];
        } else value.kind = RMGUI_STYLE_VALUE_INT;
    }
    *out = value;
    rmgui__style_copy_error(error, error_cap, "");
    return 0;
}

int rmgui_style_value_set(rmgui_style_snapshot_t *snapshot,
                          const rmgui_style_field_t *row,
                          const rmgui_style_value_t *value,
                          char *error, size_t error_cap)
{
    int integer = 0;
    size_t i;
    if (!snapshot || !value || (row && !valid_row(row)))
        return value_error(error, error_cap, "invalid style value arguments");
    if (!row) {
        rmgui_style_scheme_t scheme;
        if (value->kind != RMGUI_STYLE_VALUE_SCHEME || !value->name)
            return value_error(error, error_cap, "expected scheme name");
        for (i = 0; i < RMGUI_STYLE_SCHEME_COUNT; ++i)
            if (name_equal(value->name, rmgui_style_scheme_name((rmgui_style_scheme_t)i))) break;
        scheme = (rmgui_style_scheme_t)i;
        if (i == RMGUI_STYLE_SCHEME_COUNT || rmgui_style_scheme_apply(snapshot, scheme) != 0)
            return value_error(error, error_cap, "unknown scheme name");
    } else if (value->kind == RMGUI_STYLE_VALUE_REFERENCE) {
        if (!valid_row(value->reference) ||
            rmgui_style_field_set_reference(snapshot, row, value->reference) != 0)
            return value_error(error, error_cap, "incompatible style token reference");
    } else if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
        if (value->kind != RMGUI_STYLE_VALUE_COLOR)
            return value_error(error, error_cap, "expected colour value");
        (void)rmgui_style_field_set_color(snapshot, row, value->color);
    } else {
        if (row->kind == RMGUI_STYLE_FIELD_KIND_TEXT_STYLE) {
            if (value->kind != RMGUI_STYLE_VALUE_TEXT_STYLE || !value->name)
                return value_error(error, error_cap, "expected text-style name");
            for (i = 0; i < RMGUI_STYLE_TEXT_COUNT; ++i)
                if (name_equal(value->name, rmgui__style_text_names[i])) break;
            if (i == RMGUI_STYLE_TEXT_COUNT)
                return value_error(error, error_cap, "unknown text-style name");
            integer = (int)i;
        } else if (row->kind == RMGUI_STYLE_FIELD_KIND_SPRING) {
            if (value->kind != RMGUI_STYLE_VALUE_SPRING || !value->name)
                return value_error(error, error_cap, "expected spring name");
            for (i = 0; i < RMGUI_STYLE_SPRING_COUNT; ++i)
                if (name_equal(value->name, rmgui__style_spring_names[i])) break;
            if (i == RMGUI_STYLE_SPRING_COUNT)
                return value_error(error, error_cap, "unknown spring name");
            integer = (int)i;
        } else {
            if (value->kind != RMGUI_STYLE_VALUE_INT)
                return value_error(error, error_cap, "expected integer value");
            integer = value->integer;
        }
        if (integer < row->min || integer > row->max)
            return value_error(error, error_cap, "style integer outside schema range; clamping refused");
        (void)rmgui_style_field_set_int(snapshot, row, integer);
    }
    rmgui__style_copy_error(error, error_cap, "");
    return 0;
}

int rmgui_style_walk(const rmgui_style_snapshot_t *snapshot,
                     rmgui_style_visit_fn visitor, void *user,
                     char *error, size_t error_cap)
{
    size_t i;
    rmgui_style_value_t value;
    if (!visitor || rmgui_style_validate(snapshot, error, error_cap) != 0)
        return value_error(error, error_cap, "invalid style walk arguments");
    if (rmgui_style_value_get(snapshot, NULL, &value, error, error_cap) != 0) return -1;
    if (visitor(user, "", "scheme", NULL, &value))
        return value_error(error, error_cap, "style visitor refused value");
    for (i = 0; i < STYLE_ROW_COUNT; ++i) {
        const rmgui_style_field_t *row = &SCHEMA[i];
        if (rmgui_style_value_get(snapshot, row, &value, error, error_cap) != 0) return -1;
        if (visitor(user, SECTIONS[row->section].name,
                    rmgui_style_field_name(row), row, &value))
            return value_error(error, error_cap, "style visitor refused value");
    }
    rmgui__style_copy_error(error, error_cap, "");
    return 0;
}
