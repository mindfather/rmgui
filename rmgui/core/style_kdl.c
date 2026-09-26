/*
 * Bounded schema-2 KDL frontend. Token groups and element templates are
 * top-level sections; template fields are flat. Desktop palettes contain
 * indexed RGBA entries. A second pass makes a scheme the base for every
 * declaration regardless of its location in the document.
 */
#include "style_internal.h"

#include <kdl/kdl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* Arguments belong to the innermost node. Only a first-position name
 * survives in its frame; every other position must be numeric. */
typedef struct {
    uint8_t kind;     /* style_value_kind_t: INTEGER or NAME */
    int16_t integer;
} kdl_argument_t;

typedef struct {
    char name[STYLE_NAME_CAP];
    char first_name[STYLE_NAME_CAP]; /* first argument when it is a name */
    uint16_t property_count;
    uint16_t child_count;
    uint8_t argument_count;
} kdl_frame_t;

typedef struct {
    style_decode_t *decode;
    const char *text;
    size_t length;
    size_t bytes;  /* consumed so far */
    size_t line;   /* line of the last byte handed to the parser */
    size_t depth;
    kdl_frame_t frames[STYLE_MAX_DEPTH];
    kdl_argument_t arguments[STYLE_MAX_ARGUMENTS];
} kdl_reader_t;

static size_t kdl_read(void *user_data, char *buffer, size_t capacity)
{
    kdl_reader_t *reader = (kdl_reader_t *)user_data;
    size_t got = reader->length - reader->bytes;
    size_t i;
    /* Small reads keep "near line N" close to the token that failed; ckdl
     * reports no location of its own. */
    if (capacity > 64u)
        capacity = 64u;
    if (got > capacity)
        got = capacity;
    memcpy(buffer, reader->text + reader->bytes, got);
    reader->bytes += got;
    for (i = 0; i < got; ++i)
        if (buffer[i] == '\n')
            ++reader->line;
    return got;
}

static int kdl_scalar(style_decode_t *decode, const kdl_value *input,
                      style_value_t *out)
{
    double number;
    if (input->type_annotation.len != 0)
        return rmgui__style_fail(decode, "KDL type annotations are not supported");
    memset(out, 0, sizeof *out);
    if (input->type == KDL_TYPE_STRING) {
        out->kind = STYLE_VALUE_NAME;
        if (rmgui__style_normalized_name(input->string.data, input->string.len,
                                         out->name) != 0)
            return rmgui__style_fail(decode, "KDL string \"%.*s\" is invalid or too long",
                                     (int)(input->string.len < 32u ? input->string.len : 32u),
                                     input->string.data);
        return 0;
    }
    if (input->type != KDL_TYPE_NUMBER)
        return rmgui__style_fail(decode, "KDL style values must be integers or strings");
    if (input->number.type == KDL_NUMBER_TYPE_INTEGER) {
        if (input->number.integer < -4096 || input->number.integer > 4096)
            return rmgui__style_fail(decode, "KDL integer is out of range");
        out->kind = STYLE_VALUE_INTEGER;
        out->integer = (int16_t)input->number.integer;
        return 0;
    }
    if (input->number.type != KDL_NUMBER_TYPE_FLOATING_POINT)
        return rmgui__style_fail(decode, "KDL encoded numbers are not supported");
    number = input->number.floating_point;
    if (!isfinite(number) || floor(number) != number ||
        number < -4096 || number > 4096)
        return rmgui__style_fail(decode, "KDL number is nonfinite or out of range");
    out->kind = STYLE_VALUE_INTEGER;
    out->integer = (int16_t)number;
    return 0;
}

/* The single argument of the innermost frame as a value. */
static int kdl_single(const kdl_reader_t *reader, const kdl_frame_t *frame,
                      style_value_t *out)
{
    if (frame->argument_count != 1)
        return -1;
    memset(out, 0, sizeof *out);
    out->kind = reader->arguments[0].kind;
    out->integer = reader->arguments[0].integer;
    if (out->kind == STYLE_VALUE_NAME)
        memcpy(out->name, frame->first_name, sizeof out->name);
    return 0;
}

/* A colour from the innermost frame's arguments `first..first+count-1`:
 * four RGBA integers, or one token name. */
static int kdl_color(kdl_reader_t *reader, const kdl_frame_t *frame,
                     size_t first, size_t count, style_value_t *out)
{
    size_t i;
    if (count == 1 && first == 0 &&
        reader->arguments[0].kind == STYLE_VALUE_NAME)
        return kdl_single(reader, frame, out);
    if (count != 4)
        return rmgui__style_fail(reader->decode,
                                 "KDL color requires four RGBA integers");
    for (i = first; i < first + 4u; ++i)
        if (reader->arguments[i].kind != STYLE_VALUE_INTEGER ||
            reader->arguments[i].integer < 0 ||
            reader->arguments[i].integer > 255)
            return rmgui__style_fail(reader->decode,
                                     "KDL RGBA component is out of range");
    memset(out, 0, sizeof *out);
    out->kind = STYLE_VALUE_COLOR;
    out->color.r = (uint8_t)reader->arguments[first].integer;
    out->color.g = (uint8_t)reader->arguments[first + 1u].integer;
    out->color.b = (uint8_t)reader->arguments[first + 2u].integer;
    out->color.a = (uint8_t)reader->arguments[first + 3u].integer;
    return 0;
}

static int is(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}
static const char *spelled(const char *name, char out[STYLE_NAME_CAP])
{
    size_t i;
    for (i = 0; name[i] != '\0' && i + 1u < STYLE_NAME_CAP; ++i)
        out[i] = name[i] == '_' ? '-' : name[i];
    out[i] = '\0';
    return out;
}

/* The three top-level token sections. */
static rmgui_style_section_t kdl_token_group(const char *name)
{
    if (is(name, "spacing"))
        return RMGUI_STYLE_SECTION_SPACING;
    if (is(name, "colors"))
        return RMGUI_STYLE_SECTION_COLORS;
    if (is(name, "font_size_delta"))
        return RMGUI_STYLE_SECTION_FONT_SIZE_DELTA;
    return RMGUI_STYLE_SECTION_COUNT;
}

static int kdl_section_value(style_decode_t *decode, rmgui_style_section_t section,
                             const char *field, const style_value_t *value)
{
    if (section == RMGUI_STYLE_SECTION_COUNT)
        return rmgui__style_fail(decode, "invalid KDL style hierarchy");
    return rmgui__style_decode_set(decode, section, field, value);
}

static int kdl_property(kdl_reader_t *reader, const char *field,
                        const style_value_t *value)
{
    rmgui_style_section_t section;
    char name[STYLE_NAME_CAP];
    if (reader->depth != 1)
        return rmgui__style_fail(reader->decode, "property %s is not valid here",
                                 spelled(field, name));
    section = kdl_token_group(reader->frames[0].name);
    if (section != RMGUI_STYLE_SECTION_SPACING &&
        section != RMGUI_STYLE_SECTION_FONT_SIZE_DELTA)
        return rmgui__style_fail(reader->decode, "property %s is not valid here",
                                 spelled(field, name));
    return kdl_section_value(reader->decode, section, field, value);
}

/* `scheme "<name>"`: one known name, at most once. The message spells the
 * name as the scheme table does ('-' where the normalizer wrote '_'). */
static int kdl_end_scheme(kdl_reader_t *reader, const kdl_frame_t *frame)
{
    style_decode_t *decode = reader->decode;
    char name[STYLE_NAME_CAP];
    rmgui_style_scheme_t scheme;
    if (frame->property_count != 0 || frame->child_count != 0 ||
        frame->argument_count != 1 ||
        reader->arguments[0].kind != STYLE_VALUE_NAME)
        return rmgui__style_fail(decode,
                                 "scheme node must be exactly scheme \"<name>\"");
    (void)spelled(frame->first_name, name);
    if (decode->scheme_seen)
        return rmgui__style_fail(decode, "duplicate scheme node \"%s\"", name);
    if (rmgui__style_scheme_find(frame->first_name, &scheme) != 0)
        return rmgui__style_fail(decode, "unknown style scheme \"%s\"", name);
    decode->scheme_seen = 1;
    decode->scheme = (uint8_t)scheme;
    return 0;
}

static int kdl_end_root(kdl_reader_t *reader, const kdl_frame_t *frame)
{
    style_decode_t *decode = reader->decode;
    char name[STYLE_NAME_CAP];
    if (is(frame->name, "schema")) {
        if (decode->schema_seen || frame->property_count != 0 ||
            frame->child_count != 0 || frame->argument_count != 1 ||
            reader->arguments[0].kind != STYLE_VALUE_INTEGER)
            return rmgui__style_fail(decode, "schema node must be exactly schema 2");
        if (reader->arguments[0].integer != (int)RMGUI_STYLE_SCHEMA_VERSION)
            return rmgui__style_fail(decode, "unknown style schema version %d",
                                     reader->arguments[0].integer);
        decode->schema_seen = 1;
        return 0;
    }
    if (is(frame->name, "scheme"))
        return kdl_end_scheme(reader, frame);
    if (kdl_token_group(frame->name) != RMGUI_STYLE_SECTION_COUNT ||
        rmgui__style_template_section(frame->name) != RMGUI_STYLE_SECTION_COUNT) {
        if (frame->argument_count != 0 ||
            (kdl_token_group(frame->name) == RMGUI_STYLE_SECTION_COLORS &&
             frame->property_count != 0) ||
            (rmgui__style_template_section(frame->name) != RMGUI_STYLE_SECTION_COUNT &&
             frame->property_count != 0))
            return rmgui__style_fail(decode, "%s takes no values",
                                     spelled(frame->name, name));
        return 0;
    }
    return rmgui__style_fail(decode, "unknown top-level KDL node %s",
                             spelled(frame->name, name));
}

static int kdl_end_token(kdl_reader_t *reader, const kdl_frame_t *frame,
                         rmgui_style_section_t group)
{
    style_value_t value;
    char name[STYLE_NAME_CAP];
    if (reader->depth != 2 || frame->property_count != 0 ||
        frame->child_count != 0)
        return rmgui__style_fail(reader->decode, "invalid token row %s",
                                 spelled(frame->name, name));
    if (group == RMGUI_STYLE_SECTION_COLORS) {
        if (kdl_color(reader, frame, 0, frame->argument_count, &value) != 0)
            return -1;
    } else if (kdl_single(reader, frame, &value) != 0) {
        return rmgui__style_fail(reader->decode, "%s requires one value",
                                 spelled(frame->name, name));
    }
    return kdl_section_value(reader->decode, group, frame->name, &value);
}

/* Only indexed children are legal inside a desktop palette. */
static size_t palette_entries(const char *name)
{
    return is(name, "cursor_palette") ? 4u :
           is(name, "start_orb_palette") ? 6u : 0u;
}

static int kdl_end_palette_entry(kdl_reader_t *reader, const kdl_frame_t *frame,
                                 const char *palette, size_t entries)
{
    char field[STYLE_NAME_CAP];
    style_value_t value;
    size_t index;
    if (frame->name[0] < '0' || frame->name[0] > '9' ||
        frame->name[1] != '\0')
        return rmgui__style_fail(reader->decode, "invalid palette entry %s",
                                 frame->name);
    index = (size_t)(frame->name[0] - '0');
    if (index >= entries || frame->property_count != 0 ||
        frame->child_count != 0 ||
        kdl_color(reader, frame, 0, frame->argument_count, &value) != 0)
        return rmgui__style_fail(reader->decode, "invalid palette entry %s",
                                 frame->name);
    {
        size_t length = strlen(palette);
        if (length > sizeof field - 3u)
            return rmgui__style_fail(reader->decode, "invalid palette %s", palette);
        memcpy(field, palette, length);
        field[length] = '_';
        field[length + 1u] = (char)('0' + index);
        field[length + 2u] = '\0';
    }
    return kdl_section_value(reader->decode, RMGUI_STYLE_SECTION_DESKTOP,
                             field, &value);
}

static int kdl_end_template(kdl_reader_t *reader, const kdl_frame_t *frame,
                            rmgui_style_section_t section)
{
    style_field_shape_t shape;
    style_value_t value;
    char name[STYLE_NAME_CAP];
    if (reader->depth == 2) {
        if (frame->property_count != 0)
            return rmgui__style_fail(reader->decode, "unknown template field %s",
                                     spelled(frame->name, name));
        if (section == RMGUI_STYLE_SECTION_DESKTOP &&
            palette_entries(frame->name) != 0u) {
            if (frame->argument_count != 0)
                return rmgui__style_fail(reader->decode,
                                         "%s requires indexed children",
                                         spelled(frame->name, name));
            return 0;
        }
        if (frame->child_count != 0)
            return rmgui__style_fail(reader->decode, "unknown template field %s",
                                     spelled(frame->name, name));
        shape = rmgui__style_field_shape(section, frame->name);
        if (shape == STYLE_FIELD_UNKNOWN ||
            (rmgui__style_schema_find(section, frame->name) != NULL &&
             (rmgui__style_schema_find(section, frame->name)->flags &
              RMGUI_STYLE_FIELD_PALETTE) != 0u))
            return rmgui__style_fail(reader->decode, "unknown template field %s",
                                     spelled(frame->name, name));
        if (shape == STYLE_FIELD_COLOR) {
            if (kdl_color(reader, frame, 0, frame->argument_count, &value) != 0)
                return -1;
        } else if (kdl_single(reader, frame, &value) != 0) {
            return rmgui__style_fail(reader->decode, "%s requires one value",
                                     spelled(frame->name, name));
        }
        return kdl_section_value(reader->decode, section, frame->name, &value);
    }
    if (reader->depth == 3 && section == RMGUI_STYLE_SECTION_DESKTOP &&
        palette_entries(reader->frames[1].name) != 0u)
        return kdl_end_palette_entry(reader, frame, reader->frames[1].name,
                                     palette_entries(reader->frames[1].name));
    return rmgui__style_fail(reader->decode, "style nesting is not valid");
}

/* Classify each completed node solely by its top-level section. */
static int kdl_end_node(kdl_reader_t *reader)
{
    const kdl_frame_t *frame = &reader->frames[reader->depth - 1u];
    rmgui_style_section_t group, section;
    if (reader->depth == 1)
        return kdl_end_root(reader, frame);
    group = kdl_token_group(reader->frames[0].name);
    if (group != RMGUI_STYLE_SECTION_COUNT)
        return kdl_end_token(reader, frame, group);
    section = rmgui__style_template_section(reader->frames[0].name);
    if (section != RMGUI_STYLE_SECTION_COUNT)
        return kdl_end_template(reader, frame, section);
    return rmgui__style_fail(reader->decode, "invalid KDL style hierarchy");
}

static int kdl_start_node(kdl_reader_t *reader, const kdl_event_data *event)
{
    style_decode_t *decode = reader->decode;
    kdl_frame_t *frame;
    if (reader->depth >= STYLE_MAX_DEPTH || ++decode->nodes > STYLE_MAX_NODES ||
        event->value.type_annotation.len != 0)
        return rmgui__style_fail(decode, "KDL node limit or name rejected");
    frame = &reader->frames[reader->depth];
    memset(frame, 0, sizeof *frame);
    if (rmgui__style_normalized_name(event->name.data, event->name.len,
                                     frame->name) != 0)
        return rmgui__style_fail(decode, "KDL node limit or name rejected");
    if (reader->depth != 0)
        ++reader->frames[reader->depth - 1u].child_count;
    ++reader->depth;
    return 0;
}

static int kdl_argument(kdl_reader_t *reader, const kdl_event_data *event)
{
    style_decode_t *decode = reader->decode;
    kdl_frame_t *frame;
    style_value_t value;
    if (reader->depth == 0 || ++decode->values > STYLE_MAX_VALUES)
        return rmgui__style_fail(decode, "KDL argument is outside a node");
    frame = &reader->frames[reader->depth - 1u];
    if (frame->argument_count >= STYLE_MAX_ARGUMENTS ||
        kdl_scalar(decode, &event->value, &value) != 0)
        return rmgui__style_fail(decode, "too many or invalid KDL arguments");
    if (frame->argument_count == 0 && value.kind == STYLE_VALUE_NAME)
        memcpy(frame->first_name, value.name, sizeof frame->first_name);
    reader->arguments[frame->argument_count].kind = value.kind;
    reader->arguments[frame->argument_count].integer = value.integer;
    ++frame->argument_count;
    return 0;
}

static int kdl_property_event(kdl_reader_t *reader, const kdl_event_data *event)
{
    style_decode_t *decode = reader->decode;
    char name[STYLE_NAME_CAP];
    style_value_t value;
    if (reader->depth == 0 || ++decode->values > STYLE_MAX_VALUES ||
        rmgui__style_normalized_name(event->name.data, event->name.len, name) != 0 ||
        kdl_scalar(decode, &event->value, &value) != 0)
        return rmgui__style_fail(decode, "invalid KDL property");
    ++reader->frames[reader->depth - 1u].property_count;
    return kdl_property(reader, name, &value);
}

static int kdl_dispatch(kdl_reader_t *reader, const kdl_event_data *event)
{
    switch (event->event) {
    case KDL_EVENT_START_NODE:
        return kdl_start_node(reader, event);
    case KDL_EVENT_ARGUMENT:
        return kdl_argument(reader, event);
    case KDL_EVENT_PROPERTY:
        return kdl_property_event(reader, event);
    case KDL_EVENT_END_NODE:
        if (reader->depth == 0 || kdl_end_node(reader) != 0)
            return rmgui__style_fail(reader->decode, "invalid KDL node");
        --reader->depth;
        return 0;
    case KDL_EVENT_PARSE_ERROR:
        return rmgui__style_fail(reader->decode, "parse error near line %u",
                                 (unsigned)reader->line);
    case KDL_EVENT_EOF:
    case KDL_EVENT_COMMENT:
        return 0;
    }
    return rmgui__style_fail(reader->decode, "unsupported KDL parser event");
}

/* Runs the parser to EOF or the first failure. The parser is created and
 * destroyed here, so every exit releases it. */
static int kdl_parse(kdl_reader_t *reader)
{
    kdl_parser *parser = kdl_create_stream_parser(kdl_read, reader,
                                                  KDL_READ_VERSION_2);
    int result = 0;
    if (parser == NULL)
        return rmgui__style_fail(reader->decode, "cannot allocate KDL parser");
    for (;;) {
        kdl_event_data *event = kdl_parser_next_event(parser);
        if (event == NULL) {
            result = rmgui__style_fail(reader->decode, "KDL parser failed");
            break;
        }
        if (event->event == KDL_EVENT_EOF)
            break;
        if (kdl_dispatch(reader, event) != 0) {
            result = -1;
            break;
        }
    }
    kdl_destroy_parser(parser);
    if (result == 0 && reader->depth != 0)
        result = rmgui__style_fail(reader->decode, "unterminated KDL node");
    return result;
}

/* One parser pass over the whole text into `decode`. */
static int kdl_pass(style_decode_t *decode, const char *text, size_t length)
{
    kdl_reader_t reader;
    memset(&reader, 0, sizeof reader);
    reader.decode = decode;
    reader.text = text;
    reader.length = length;
    reader.line = 1u;
    return kdl_parse(&reader);
}

/*
 * The first pass decodes over the builtin and finds the scheme node; a text
 * that names a scheme other than the builtin's is decoded again over that
 * scheme, so the scheme precedes every declared field (token copies
 * included) wherever the node stands. Both passes read the same bytes, so
 * the second meets exactly the grammar the first accepted.
 */
int rmgui_style_decode_kdl(const char *text, size_t length,
                           rmgui_style_snapshot_t *out,
                           char *error, size_t error_cap)
{
    style_decode_t decode;
    rmgui_style_scheme_t scheme;
    if (text == NULL || out == NULL) {
        rmgui__style_copy_error(error, error_cap, "no style text or destination");
        return -1;
    }
    rmgui__style_decode_begin(&decode, RMGUI_STYLE_SCHEME_DEFAULT, error,
                              error_cap);
    if (length > RMGUI_STYLE_MAX_BYTES)
        return rmgui__style_fail(&decode, "style text exceeds %u bytes",
                                 (unsigned)RMGUI_STYLE_MAX_BYTES);
    if (kdl_pass(&decode, text, length) != 0)
        return -1;
    scheme = (rmgui_style_scheme_t)decode.scheme;
    if (decode.scheme_seen && scheme != RMGUI_STYLE_SCHEME_DEFAULT) {
        rmgui__style_decode_begin(&decode, scheme, error, error_cap);
        if (kdl_pass(&decode, text, length) != 0)
            return -1;
    }
    if (rmgui__style_decode_finish(&decode) != 0)
        return -1;
    *out = decode.candidate;
    return 0;
}
