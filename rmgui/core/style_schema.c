/*
 * The schema table as read-only data: rows, the name pool they index,
 * per-section spans, and the typed field accessors over caller snapshots.
 * Everything here is const and position-independent (no pointers in any
 * table), so it lives in rodata.
 */
#include "style_schema.h"

#include "style_internal.h"

#include <string.h>

/* ------------------------------------------------------------ name pool */

/* One char array per row, so offsetof gives each name's pool position. */
#define NAME_MEMBER_INT(S, name, member, lo, hi, flags) char S##_##name[sizeof #name];
#define NAME_MEMBER_COLOR(S, name, member, flags) char S##_##name[sizeof #name];
#define NAME_MEMBER_TEXT(S, member) char S##_text_style[sizeof "text_style"];
#define NAME_MEMBERS(S) STYLE_ROWS_##S(S, NAME_MEMBER_INT, NAME_MEMBER_COLOR, NAME_MEMBER_TEXT)

#define NAME_TEXT_INT(S, name, member, lo, hi, flags) #name,
#define NAME_TEXT_COLOR(S, name, member, flags) #name,
#define NAME_TEXT_TEXT(S, member) "text_style",
#define NAME_TEXTS(S) STYLE_ROWS_##S(S, NAME_TEXT_INT, NAME_TEXT_COLOR, NAME_TEXT_TEXT)

typedef struct {
    STYLE_SECTIONS(NAME_MEMBERS)
} style_name_pool_t;

static const style_name_pool_t NAMES = {STYLE_SECTIONS(NAME_TEXTS)};

_Static_assert(sizeof(style_name_pool_t) <= UINT16_MAX,
               "row name offsets are uint16_t");

/* ------------------------------------------------------------ the rows */

#define ROW_INT(S, name, member, lo, hi, row_flags)                           \
    {(uint16_t)offsetof(style_name_pool_t, S##_##name),                       \
     (uint16_t)offsetof(rmgui_style_snapshot_t, member), (int16_t)(lo),       \
     (int16_t)(hi), (uint8_t)RMGUI_STYLE_SECTION_##S,                         \
     (uint8_t)RMGUI_STYLE_FIELD_KIND_INT, (uint8_t)(row_flags)},
#define ROW_COLOR(S, name, member, row_flags)                                 \
    {(uint16_t)offsetof(style_name_pool_t, S##_##name),                       \
     (uint16_t)offsetof(rmgui_style_snapshot_t, member), 0, 255,              \
     (uint8_t)RMGUI_STYLE_SECTION_##S,                                        \
     (uint8_t)RMGUI_STYLE_FIELD_KIND_COLOR, (uint8_t)(row_flags)},
#define ROW_TEXT(S, member)                                                   \
    {(uint16_t)offsetof(style_name_pool_t, S##_text_style),                   \
     (uint16_t)offsetof(rmgui_style_snapshot_t, member), 0,                   \
     (int16_t)((int)RMGUI_STYLE_TEXT_COUNT - 1),                              \
     (uint8_t)RMGUI_STYLE_SECTION_##S,                                        \
     (uint8_t)RMGUI_STYLE_FIELD_KIND_TEXT_STYLE, 0u},
#define ROWS(S) STYLE_ROWS_##S(S, ROW_INT, ROW_COLOR, ROW_TEXT)

static const rmgui_style_field_t SCHEMA[STYLE_ROW_COUNT] = {STYLE_SECTIONS(ROWS)};

/*
 * Completeness: the rows account for every byte of the snapshot, so a
 * member without a row (or a row dropped) fails the build, and the snapshot
 * carries no padding.
 */
#define BYTES_INT(S, name, member, lo, hi, flags)                             \
    +sizeof(((rmgui_style_snapshot_t *)0)->member)
#define BYTES_COLOR(S, name, member, flags)                                   \
    +sizeof(((rmgui_style_snapshot_t *)0)->member)
#define BYTES_TEXT(S, member) +sizeof(((rmgui_style_snapshot_t *)0)->member)
#define BYTES(S) STYLE_ROWS_##S(S, BYTES_INT, BYTES_COLOR, BYTES_TEXT)

_Static_assert(0 STYLE_SECTIONS(BYTES) == sizeof(rmgui_style_snapshot_t),
               "the schema must declare every byte of rmgui_style_snapshot_t");

/* Storage widths are what the accessors below read and write. */
#define WIDTH_INT(S, name, member, lo, hi, flags)                             \
    _Static_assert(sizeof(((rmgui_style_snapshot_t *)0)->member) ==           \
                       sizeof(int16_t), #member " must be int16_t");
#define WIDTH_COLOR(S, name, member, flags)                                   \
    _Static_assert(sizeof(((rmgui_style_snapshot_t *)0)->member) ==           \
                       sizeof(rmgui_color_t), #member " must be 4 bytes");
#define WIDTH_TEXT(S, member)                                                 \
    _Static_assert(sizeof(((rmgui_style_snapshot_t *)0)->member) ==           \
                       sizeof(int16_t), #member " must be int16_t");
#define WIDTHS(S) STYLE_ROWS_##S(S, WIDTH_INT, WIDTH_COLOR, WIDTH_TEXT)
STYLE_SECTIONS(WIDTHS)
_Static_assert(sizeof(rmgui_color_t) == 4u,
               "palette rows alias uint8_t[4] with rmgui_color_t");

/* ------------------------------------------------------------ sections */

/* Each section's first and last row index, in table order. */
#define ONE_INT(S, name, member, lo, hi, flags) +1
#define ONE_COLOR(S, name, member, flags) +1
#define ONE_TEXT(S, member) +1
#define SPAN(S)                                                               \
    SPAN_FIRST_##S,                                                           \
    SPAN_LAST_##S = SPAN_FIRST_##S +                                          \
        (0 STYLE_ROWS_##S(S, ONE_INT, ONE_COLOR, ONE_TEXT)) - 1,
enum { STYLE_SECTIONS(SPAN) SPAN_END };
_Static_assert((int)SPAN_END == (int)STYLE_ROW_COUNT,
               "every row belongs to one section");

/* STYLE_SECTIONS lists sections in rmgui_style_section_t order. */
#define SEQUENCE(S) SEQUENCE_##S,
enum { STYLE_SECTIONS(SEQUENCE) SEQUENCE_END };
#define ORDER(S)                                                              \
    _Static_assert((int)SEQUENCE_##S == (int)RMGUI_STYLE_SECTION_##S,         \
                   "STYLE_SECTIONS follows rmgui_style_section_t");
STYLE_SECTIONS(ORDER)
_Static_assert((int)SEQUENCE_END == (int)RMGUI_STYLE_SECTION_COUNT,
               "STYLE_SECTIONS lists every section");

typedef struct {
    char name[20];  /* KDL spelling */
    uint8_t first;  /* first row index */
    uint8_t count;  /* rows */
} section_row_t;

_Static_assert(STYLE_ROW_COUNT <= UINT8_MAX, "section spans are uint8_t");

#define SECTION_SPAN(S)                                                       \
    (uint8_t)SPAN_FIRST_##S, (uint8_t)(SPAN_LAST_##S - SPAN_FIRST_##S + 1)
static const section_row_t SECTIONS[RMGUI_STYLE_SECTION_COUNT] = {
    {"tokens.spacing", SECTION_SPAN(TOKENS_SPACING)},
    {"tokens.colors", SECTION_SPAN(TOKENS_COLORS)},
    {"tokens.typography", SECTION_SPAN(TOKENS_TYPOGRAPHY)},
    {"button", SECTION_SPAN(BUTTON)},
    {"dropdown", SECTION_SPAN(DROPDOWN)},
    {"slider", SECTION_SPAN(SLIDER)},
    {"radio", SECTION_SPAN(RADIO)},
    {"list_row", SECTION_SPAN(LIST_ROW)},
    {"field", SECTION_SPAN(FIELD)},
    {"tab", SECTION_SPAN(TAB)},
    {"window_frame", SECTION_SPAN(WINDOW_FRAME)},
    {"context_menu", SECTION_SPAN(CONTEXT_MENU)}
};

/* The template sections follow the class enum's order. */
_Static_assert((int)RMGUI_STYLE_SECTION_CONTEXT_MENU -
                       (int)RMGUI_STYLE_SECTION_BUTTON ==
                   (int)RMGUI_STYLE_CLASS_CONTEXT_MENU -
                       (int)RMGUI_STYLE_CLASS_BUTTON,
               "one template section per style class, in class order");

const char rmgui__style_text_names[RMGUI_STYLE_TEXT_COUNT][8] = {
    "body", "heading", "button"
};

/* ------------------------------------------------------------ accessors */

size_t rmgui_style_schema_field_count(void)
{
    return (size_t)STYLE_ROW_COUNT;
}

const rmgui_style_field_t *rmgui_style_schema_field(size_t index)
{
    return index < (size_t)STYLE_ROW_COUNT ? &SCHEMA[index] : NULL;
}

const rmgui_style_field_t *rmgui_style_schema_section_fields(rmgui_style_section_t section,
                                                             size_t *count)
{
    if ((unsigned)section >= (unsigned)RMGUI_STYLE_SECTION_COUNT) {
        if (count != NULL)
            *count = 0;
        return NULL;
    }
    if (count != NULL)
        *count = SECTIONS[section].count;
    return &SCHEMA[SECTIONS[section].first];
}

const char *rmgui_style_schema_section_name(rmgui_style_section_t section)
{
    return (unsigned)section < (unsigned)RMGUI_STYLE_SECTION_COUNT
               ? SECTIONS[section].name : "";
}

rmgui_style_section_t rmgui_style_schema_class_section(rmgui_style_class_t class_id)
{
    if ((unsigned)class_id >= (unsigned)RMGUI_STYLE_CLASS_COUNT)
        return RMGUI_STYLE_SECTION_COUNT;
    return (rmgui_style_section_t)((int)RMGUI_STYLE_SECTION_BUTTON + (int)class_id);
}

const rmgui_style_field_t *rmgui__style_schema_find(rmgui_style_section_t section,
                                                    const char *name)
{
    size_t count;
    size_t i;
    const rmgui_style_field_t *rows =
        rmgui_style_schema_section_fields(section, &count);
    for (i = 0; i < count; ++i)
        if (strcmp(rmgui_style_field_name(&rows[i]), name) == 0)
            return &rows[i];
    return NULL;
}

const char *rmgui_style_field_name(const rmgui_style_field_t *field)
{
    return (const char *)(const void *)&NAMES + field->name_offset;
}

int rmgui_style_field_int(const rmgui_style_snapshot_t *style,
                          const rmgui_style_field_t *field)
{
    int16_t value;
    if (style == NULL || field == NULL ||
        field->kind == RMGUI_STYLE_FIELD_KIND_COLOR)
        return 0;
    memcpy(&value, (const unsigned char *)(const void *)style + field->offset,
           sizeof value);
    return value;
}

void rmgui__style_field_store(rmgui_style_snapshot_t *style,
                              const rmgui_style_field_t *field, int value)
{
    int16_t stored = (int16_t)value;
    memcpy((unsigned char *)(void *)style + field->offset, &stored,
           sizeof stored);
}

int rmgui_style_field_set_int(rmgui_style_snapshot_t *style,
                              const rmgui_style_field_t *field, int value)
{
    if (style == NULL || field == NULL ||
        field->kind == RMGUI_STYLE_FIELD_KIND_COLOR)
        return 0;
    if (value < field->min)
        value = field->min;
    if (value > field->max)
        value = field->max;
    if (rmgui_style_field_int(style, field) == value)
        return 0;
    rmgui__style_field_store(style, field, value);
    return 1;
}

rmgui_color_t rmgui_style_field_color(const rmgui_style_snapshot_t *style,
                                      const rmgui_style_field_t *field)
{
    rmgui_color_t color = {0, 0, 0, 0};
    if (style == NULL || field == NULL ||
        field->kind != RMGUI_STYLE_FIELD_KIND_COLOR)
        return color;
    memcpy(&color, (const unsigned char *)(const void *)style + field->offset,
           sizeof color);
    return color;
}

int rmgui_style_field_set_color(rmgui_style_snapshot_t *style,
                                const rmgui_style_field_t *field,
                                rmgui_color_t color)
{
    unsigned char *at;
    if (style == NULL || field == NULL ||
        field->kind != RMGUI_STYLE_FIELD_KIND_COLOR)
        return 0;
    at = (unsigned char *)(void *)style + field->offset;
    if (memcmp(at, &color, sizeof color) == 0)
        return 0;
    memcpy(at, &color, sizeof color);
    return 1;
}
