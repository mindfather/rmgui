/*
 * The KDL frontend: drives ckdl's event parser over schema-1 text, checks
 * the node grammar (schema 1, token groups, templates, palettes) and hands
 * each declared value to the decode core as it is read.
 *
 * Grammar:
 *   schema 1
 *   scheme "<scheme>"                             (optional, at most once)
 *   tokens { spacing xs=.. ; colors { name r g b a } ; typography body=.. }
 *   templates { <template> { field value ; colors { name r g b a } ; ... } }
 *   template "<template>" { ... }                 (shorthand, same body)
 * where a leaf may also be written as a property of its group
 * (`spacing xs=2`), a palette as one flat node of RGBA quadruples
 * (`orb-pal 0 0 0 0 11 61 22 255 ...`) or as indexed children
 * (`orb-pal { 0 0 0 0 0 }`), and a value as a token name. `<scheme>` is a
 * rmgui_style_scheme_name spelling; the scheme is the base every declared
 * field replaces, wherever the node stands, so a text naming one is read
 * twice: once to find the node, once over the scheme's base.
 *
 * Working memory is bounded and on the stack: STYLE_MAX_DEPTH frames and one
 * argument buffer for the innermost open node (KDL delivers a node's
 * arguments before its children, so an outer node's arguments are never
 * read after a child opens, except the template shorthand's name, which each
 * frame keeps).
 */
#include "style_internal.h"

#include <kdl/kdl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* An argument of the innermost open node: its kind and integer value. A
 * name argument keeps its text in the frame (first argument only; a name
 * anywhere else is never valid). */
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

/* The template section the open frames are inside, or COUNT for an unknown
 * template or a node outside any template. `*base` is the depth of the
 * template's own node (2 under `templates`, 1 for the shorthand, 0 outside
 * a template) and `*name` its spelling. */
static rmgui_style_section_t kdl_template(const kdl_reader_t *reader,
                                          size_t *base, const char **name)
{
    const kdl_frame_t *root = &reader->frames[0];
    *base = 0;
    *name = "";
    if (reader->depth >= 2 && is(root->name, "templates")) {
        *base = 2;
        *name = reader->frames[1].name;
    } else if (reader->depth >= 1 && is(root->name, "template") &&
               root->argument_count == 1 && root->first_name[0] != '\0') {
        *base = 1;
        *name = root->first_name;
    }
    return *base != 0 ? rmgui__style_template_section(*name)
                      : RMGUI_STYLE_SECTION_COUNT;
}

/* Section of a token group name, or COUNT. */
static rmgui_style_section_t kdl_token_group(const char *name)
{
    if (is(name, "spacing"))
        return RMGUI_STYLE_SECTION_TOKENS_SPACING;
    if (is(name, "colors"))
        return RMGUI_STYLE_SECTION_TOKENS_COLORS;
    if (is(name, "typography"))
        return RMGUI_STYLE_SECTION_TOKENS_TYPOGRAPHY;
    return RMGUI_STYLE_SECTION_COUNT;
}

static int kdl_template_value(style_decode_t *decode, rmgui_style_section_t section,
                              const char *field, const style_value_t *value)
{
    if (section == RMGUI_STYLE_SECTION_COUNT)
        return rmgui__style_fail(decode, "invalid KDL style hierarchy");
    if (rmgui__style_field_shape(section, field) == STYLE_FIELD_UNKNOWN)
        return rmgui__style_fail(decode, "unknown field %s.%s",
                                 rmgui_style_schema_section_name(section), field);
    return rmgui__style_decode_set(decode, section, field, value);
}

static int kdl_property(kdl_reader_t *reader, const char *field,
                        const style_value_t *value)
{
    style_decode_t *decode = reader->decode;
    const kdl_frame_t *frames = reader->frames;
    size_t depth = reader->depth;
    size_t base;
    const char *template_name;
    rmgui_style_section_t section;
    if (depth == 2 && is(frames[0].name, "tokens")) {
        section = kdl_token_group(frames[1].name);
        if (section != RMGUI_STYLE_SECTION_COUNT)
            return rmgui__style_decode_set(decode, section, field, value);
    }
    section = kdl_template(reader, &base, &template_name);
    if (section != RMGUI_STYLE_SECTION_COUNT &&
        (depth == base || (depth == base + 1u && is(frames[base].name, "colors"))))
        return kdl_template_value(decode, section, field, value);
    return rmgui__style_fail(decode, "property %s is not valid here", field);
}

/* `scheme "<name>"`: one known name, at most once. The message spells the
 * name as the scheme table does ('-' where the normalizer wrote '_'). */
static int kdl_end_scheme(kdl_reader_t *reader, const kdl_frame_t *frame)
{
    style_decode_t *decode = reader->decode;
    char spelled[STYLE_NAME_CAP];
    rmgui_style_scheme_t scheme;
    size_t i;
    if (frame->property_count != 0 || frame->child_count != 0 ||
        frame->argument_count != 1 ||
        reader->arguments[0].kind != STYLE_VALUE_NAME)
        return rmgui__style_fail(decode,
                                 "scheme node must be exactly scheme \"<name>\"");
    for (i = 0; i < sizeof spelled; ++i)
        spelled[i] = frame->first_name[i] == '_' ? '-' : frame->first_name[i];
    if (decode->scheme_seen)
        return rmgui__style_fail(decode, "duplicate scheme node \"%s\"", spelled);
    if (rmgui__style_scheme_find(frame->first_name, &scheme) != 0)
        return rmgui__style_fail(decode, "unknown style scheme \"%s\"", spelled);
    decode->scheme_seen = 1;
    decode->scheme = (uint8_t)scheme;
    return 0;
}

static int kdl_end_root(kdl_reader_t *reader, const kdl_frame_t *frame)
{
    style_decode_t *decode = reader->decode;
    if (is(frame->name, "schema")) {
        if (decode->schema_seen || frame->property_count != 0 ||
            frame->child_count != 0 || frame->argument_count != 1 ||
            reader->arguments[0].kind != STYLE_VALUE_INTEGER)
            return rmgui__style_fail(decode, "schema node must be exactly schema 1");
        if (reader->arguments[0].integer != (int)RMGUI_STYLE_SCHEMA_VERSION)
            return rmgui__style_fail(decode, "unknown style schema version %d",
                                     reader->arguments[0].integer);
        decode->schema_seen = 1;
        return 0;
    }
    if (is(frame->name, "scheme"))
        return kdl_end_scheme(reader, frame);
    if (is(frame->name, "tokens") || is(frame->name, "templates")) {
        if (frame->argument_count != 0 || frame->property_count != 0)
            return rmgui__style_fail(decode, "%s takes no values", frame->name);
        return 0;
    }
    if (is(frame->name, "template")) {
        if (frame->argument_count != 1 || frame->first_name[0] == '\0' ||
            rmgui__style_template_section(frame->first_name) ==
                RMGUI_STYLE_SECTION_COUNT)
            return rmgui__style_fail(decode, "template shorthand requires one name");
        return 0;
    }
    return rmgui__style_fail(decode, "unknown top-level KDL node %s", frame->name);
}

static int kdl_end_token(kdl_reader_t *reader, const kdl_frame_t *frame)
{
    style_decode_t *decode = reader->decode;
    const kdl_frame_t *parent = &reader->frames[reader->depth - 2u];
    rmgui_style_section_t group;
    style_value_t value;
    if (reader->depth == 2 &&
        kdl_token_group(frame->name) != RMGUI_STYLE_SECTION_COUNT) {
        if (frame->argument_count != 0)
            return rmgui__style_fail(decode, "%s token group takes no arguments",
                                     frame->name);
        return 0;
    }
    group = reader->depth == 3 ? kdl_token_group(parent->name)
                               : RMGUI_STYLE_SECTION_COUNT;
    if (group == RMGUI_STYLE_SECTION_TOKENS_COLORS) {
        if (frame->property_count != 0 || frame->child_count != 0 ||
            kdl_color(reader, frame, 0, frame->argument_count, &value) != 0)
            return rmgui__style_fail(decode, "invalid token color %s", frame->name);
        return rmgui__style_decode_set(decode, group, frame->name, &value);
    }
    if (group != RMGUI_STYLE_SECTION_COUNT) {
        if (frame->property_count != 0 || frame->child_count != 0 ||
            kdl_single(reader, frame, &value) != 0)
            return rmgui__style_fail(decode, "%s requires one value", frame->name);
        return rmgui__style_decode_set(decode, group, frame->name, &value);
    }
    return rmgui__style_fail(decode, "invalid node in tokens: %s", frame->name);
}

/* A palette node (`cursor-pal`, `orb-pal`) in its flat form: every entry's
 * four components as arguments of the one node. */
static int kdl_end_palette(kdl_reader_t *reader, const kdl_frame_t *frame,
                           rmgui_style_section_t section, size_t entries)
{
    style_decode_t *decode = reader->decode;
    char field[STYLE_NAME_CAP];
    style_value_t value;
    size_t i;
    if (frame->argument_count == 0)
        return 0; /* indexed children carried the entries */
    if (frame->argument_count != entries * 4u || frame->child_count != 0 ||
        frame->property_count != 0)
        return rmgui__style_fail(decode, "%s requires %u RGBA components",
                                 frame->name, (unsigned)(entries * 4u));
    for (i = 0; i < entries; ++i) {
        if (kdl_color(reader, frame, i * 4u, 4u, &value) != 0)
            return -1;
        (void)snprintf(field, sizeof field, "%s_%u", frame->name, (unsigned)i);
        if (kdl_template_value(decode, section, field, &value) != 0)
            return -1;
    }
    return 0;
}

/* One indexed palette entry (`orb-pal { 3 r g b a }`). */
static int kdl_end_palette_entry(kdl_reader_t *reader, const kdl_frame_t *frame,
                                 rmgui_style_section_t section,
                                 const char *palette, size_t entries)
{
    style_decode_t *decode = reader->decode;
    char field[STYLE_NAME_CAP];
    style_value_t value;
    size_t index = 0;
    const char *digit;
    for (digit = frame->name; *digit >= '0' && *digit <= '9' && index < entries;
         ++digit)
        index = index * 10u + (size_t)(*digit - '0');
    if (*digit != '\0')
        index = entries;
    if (index >= entries || frame->property_count != 0 ||
        frame->child_count != 0 ||
        kdl_color(reader, frame, 0, frame->argument_count, &value) != 0)
        return rmgui__style_fail(decode, "invalid palette entry %s", frame->name);
    (void)snprintf(field, sizeof field, "%s_%u", palette, (unsigned)index);
    return kdl_template_value(decode, section, field, &value);
}

static size_t palette_entries(const char *name)
{
    return is(name, "cursor_pal") ? 4u : is(name, "orb_pal") ? 6u : 0u;
}

static int kdl_end_template(kdl_reader_t *reader, const kdl_frame_t *frame)
{
    style_decode_t *decode = reader->decode;
    size_t base;
    const char *template_name;
    rmgui_style_section_t section = kdl_template(reader, &base, &template_name);
    style_value_t value;
    if (section == RMGUI_STYLE_SECTION_COUNT) {
        if (base != 0)
            return rmgui__style_fail(decode, "invalid template %s", template_name);
        return rmgui__style_fail(decode, "invalid KDL style hierarchy");
    }
    if (reader->depth == base) {
        if (frame->argument_count != 0)
            return rmgui__style_fail(decode, "invalid template %s", frame->name);
        return 0;
    }
    if (reader->depth == base + 1u) {
        style_field_shape_t shape;
        if (is(frame->name, "colors")) {
            if (frame->argument_count != 0)
                return rmgui__style_fail(decode, "colors takes no arguments");
            return 0;
        }
        if (palette_entries(frame->name) != 0)
            return kdl_end_palette(reader, frame, section,
                                   palette_entries(frame->name));
        shape = rmgui__style_field_shape(section, frame->name);
        if (frame->property_count != 0 || frame->child_count != 0 ||
            shape == STYLE_FIELD_UNKNOWN)
            return rmgui__style_fail(decode, "unknown template field %s", frame->name);
        if (shape == STYLE_FIELD_COLOR) {
            if (kdl_color(reader, frame, 0, frame->argument_count, &value) != 0)
                return -1;
        } else if (kdl_single(reader, frame, &value) != 0) {
            return rmgui__style_fail(decode, "%s requires one value", frame->name);
        }
        return kdl_template_value(decode, section, frame->name, &value);
    }
    if (reader->depth == base + 2u) {
        const char *group = reader->frames[base].name;
        if (is(group, "colors")) {
            if (frame->property_count != 0 || frame->child_count != 0 ||
                kdl_color(reader, frame, 0, frame->argument_count, &value) != 0)
                return rmgui__style_fail(decode, "invalid template color %s",
                                         frame->name);
            return kdl_template_value(decode, section, frame->name, &value);
        }
        if (palette_entries(group) != 0)
            return kdl_end_palette_entry(reader, frame, section, group,
                                         palette_entries(group));
    }
    return rmgui__style_fail(decode, "style nesting is not valid");
}

/* The innermost node closed: validate it against the grammar and apply
 * what it declares. */
static int kdl_end_node(kdl_reader_t *reader)
{
    const kdl_frame_t *frame = &reader->frames[reader->depth - 1u];
    if (reader->depth == 1)
        return kdl_end_root(reader, frame);
    if (is(reader->frames[0].name, "tokens"))
        return kdl_end_token(reader, frame);
    return kdl_end_template(reader, frame);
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
        break;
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
