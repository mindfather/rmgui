/* ui_style_kdl.c — the KDL frontend: schema-1 declarations in, from a file
 * or from bytes in memory (#784).
 *
 * Responsibility: drive ckdl's stream parser over a style document, check
 * the node grammar (schema 1, token groups, templates, palettes) and hand
 * the resulting (key path, value) operations to the decode core. Every
 * diagnostic this unit emits names the token that failed; the acceptance
 * order and every error string are part of the frontend's contract and must
 * not change. rmgui_style_decode_kdl_file (an open stream) and
 * rmgui_style_decode_kdl_text (bytes) are its two public entries
 * (rmgui/ui_style.h); both decode, build and validate, never install.
 *
 * State/authority owner: none — parser, frames and decode state live on the
 * caller's stack or in a per-call allocation freed before return.
 *
 * Dependencies: ckdl (vendored), the decode core through
 * ui_style_decode_internal.h, and libc (docs/rmgui-conformance-design.md
 * §1.4).
 *
 * Boundary: library-side (rmgui). Product code reaches it only through the
 * two public entries; the style directory's discovery/hot-reload policy
 * stays in the product's src/ui_style_decode.c, which opens the file.
 *
 * Provenance: bodies moved byte-verbatim from client/src/ui_style_kdl.c
 * (#784); the two entries later shared decode_kdl_snapshot (#939).
 */
#include "style_internal.h"

#include <kdl/kdl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------- KDL frontend */

typedef struct {
    char name[RMGUI_STYLE_MAX_STRING + 1u];
    style_value_t arguments[24];
    size_t argument_count;
    size_t property_count;
    size_t child_count;
} style_kdl_frame_t;

typedef struct {
    FILE *file;      /* NULL when the source is bytes in memory */
    const char *text;
    size_t length;
    size_t bytes;
    size_t line;
    int too_large;
    int io_error;
} style_kdl_stream_t;

static size_t style_kdl_read(void *user_data, char *buffer, size_t capacity)
{
    style_kdl_stream_t *stream = (style_kdl_stream_t *)user_data;
    size_t remaining;
    size_t got;
    if (stream->too_large || stream->io_error)
        return 0;
    if (stream->bytes >= RMGUI_STYLE_MAX_BYTES) {
        if (stream->file != NULL) {
            int byte = fgetc(stream->file);
            if (byte != EOF)
                stream->too_large = 1;
            else if (ferror(stream->file))
                stream->io_error = 1;
        } else if (stream->bytes < stream->length) {
            stream->too_large = 1;
        }
        return 0;
    }
    /* Keep diagnostics close to the token that failed; ckdl has no location. */
    if (capacity > 64u)
        capacity = 64u;
    remaining = RMGUI_STYLE_MAX_BYTES - stream->bytes;
    if (capacity > remaining)
        capacity = remaining;
    if (stream->file != NULL) {
        got = fread(buffer, 1, capacity, stream->file);
        if (got < capacity && ferror(stream->file))
            stream->io_error = 1;
    } else {
        got = stream->length - stream->bytes;
        if (got > capacity)
            got = capacity;
        memcpy(buffer, stream->text + stream->bytes, got);
    }
    stream->bytes += got;
    for (size_t i = 0; i < got; ++i)
        if (buffer[i] == '\n')
            ++stream->line;
    return got;
}

static int kdl_scalar(const kdl_value *input, style_decode_t *decode,
                      style_value_t *out)
{
    double number;
    if (input->type_annotation.len != 0)
        return rmgui__style_fail(decode, "KDL type annotations are not supported");
    memset(out, 0, sizeof *out);
    if (input->type == KDL_TYPE_STRING) {
        out->kind = STYLE_VALUE_STRING;
        if (rmgui__style_normalized_name(input->string.data, input->string.len,
                                  out->string) != 0)
            return rmgui__style_fail(decode, "KDL string is invalid or too long");
        return 0;
    }
    if (input->type != KDL_TYPE_NUMBER)
        return rmgui__style_fail(decode, "KDL style values must be integers or strings");
    if (input->number.type == KDL_NUMBER_TYPE_INTEGER) {
        if (input->number.integer < -4096 || input->number.integer > 4096)
            return rmgui__style_fail(decode, "KDL integer is out of range");
        out->kind = STYLE_VALUE_INTEGER;
        out->integer = (int)input->number.integer;
        return 0;
    }
    if (input->number.type != KDL_NUMBER_TYPE_FLOATING_POINT)
        return rmgui__style_fail(decode, "KDL encoded numbers are not supported");
    number = input->number.floating_point;
    if (!isfinite(number) || floor(number) != number ||
        number < -4096 || number > 4096)
        return rmgui__style_fail(decode, "KDL number is nonfinite or out of range");
    out->kind = STYLE_VALUE_INTEGER;
    out->integer = (int)number;
    return 0;
}

static int kdl_color(const style_value_t *arguments, size_t count,
                     style_decode_t *decode, style_value_t *out)
{
    size_t i;
    if (count == 1 && arguments[0].kind == STYLE_VALUE_STRING) {
        *out = arguments[0];
        return 0;
    }
    if (count != 4)
        return rmgui__style_fail(decode, "KDL color requires four RGBA integers");
    for (i = 0; i < 4; ++i)
        if (arguments[i].kind != STYLE_VALUE_INTEGER ||
            arguments[i].integer < 0 || arguments[i].integer > 255)
            return rmgui__style_fail(decode, "KDL RGBA component is out of range");
    memset(out, 0, sizeof *out);
    out->kind = STYLE_VALUE_COLOR;
    out->color.r = (uint8_t)arguments[0].integer;
    out->color.g = (uint8_t)arguments[1].integer;
    out->color.b = (uint8_t)arguments[2].integer;
    out->color.a = (uint8_t)arguments[3].integer;
    return 0;
}

static const char *kdl_template_name(style_kdl_frame_t *frames, size_t depth)
{
    if (depth >= 2 && strcmp(frames[0].name, "templates") == 0)
        return frames[1].name;
    if (depth >= 1 && strcmp(frames[0].name, "template") == 0 &&
        frames[0].argument_count == 1 &&
        frames[0].arguments[0].kind == STYLE_VALUE_STRING)
        return frames[0].arguments[0].string;
    return NULL;
}

static int kdl_add_template_value(style_decode_t *decode,
                                  const char *name, const char *field,
                                  const style_value_t *value)
{
    char prefix[2u * (RMGUI_STYLE_MAX_STRING + 1u)];
    style_field_shape_t shape;
    if (!rmgui__style_template_valid(name))
        return rmgui__style_fail(decode, "unknown template %s", name);
    shape = rmgui__style_template_field_shape(name, field);
    if (shape == STYLE_FIELD_UNKNOWN)
        return rmgui__style_fail(decode, "unknown field %s.%s", name, field);
    (void)snprintf(prefix, sizeof prefix, "templates.%s", name);
    if (shape == STYLE_FIELD_PAD_SHORTHAND)
        return rmgui__style_add_path(decode, prefix, "pad_x", value) != 0 ||
                       rmgui__style_add_path(decode, prefix, "pad_y", value) != 0
                   ? -1 : 0;
    return rmgui__style_add_path(decode, prefix, field, value);
}

static int kdl_process_property(style_decode_t *decode,
                                style_kdl_frame_t *frames, size_t depth,
                                const char *field,
                                const style_value_t *value)
{
    const char *name;
    char prefix[2u * (RMGUI_STYLE_MAX_STRING + 1u)];
    if (depth == 2 && strcmp(frames[0].name, "tokens") == 0) {
        if (strcmp(frames[1].name, "spacing") == 0 ||
            strcmp(frames[1].name, "typography") == 0) {
            (void)snprintf(prefix, sizeof prefix, "tokens.%s",
                           frames[1].name);
            return rmgui__style_add_path(decode, prefix, field, value);
        }
        if (strcmp(frames[1].name, "colors") == 0)
            return rmgui__style_add_path(decode, "tokens.colors", field, value);
    }
    name = kdl_template_name(frames, depth);
    if (name != NULL) {
        int base = strcmp(frames[0].name, "templates") == 0 ? 2 : 1;
        if (depth == (size_t)base)
            return kdl_add_template_value(decode, name, field, value);
        if (depth == (size_t)(base + 1) &&
            strcmp(frames[base].name, "colors") == 0)
            return kdl_add_template_value(decode, name, field, value);
    }
    return rmgui__style_fail(decode, "property %s is not valid here", field);
}

static int kdl_process_leaf(style_decode_t *decode,
                            style_kdl_frame_t *frames, size_t depth)
{
    style_kdl_frame_t *frame = &frames[depth - 1u];
    style_kdl_frame_t *parent = depth > 1 ? &frames[depth - 2u] : NULL;
    const char *template_name;
    style_value_t value;
    char field[RMGUI_STYLE_MAX_STRING + 16u];
    int template_base;
    if (depth == 1) {
        if (strcmp(frame->name, "schema") == 0) {
            if (decode->schema_seen || frame->property_count != 0 ||
                frame->child_count != 0 || frame->argument_count != 1 ||
                frame->arguments[0].kind != STYLE_VALUE_INTEGER)
                return rmgui__style_fail(decode,
                                  "schema node must be exactly schema 1");
            if (frame->arguments[0].integer !=
                (int)RMGUI_STYLE_SCHEMA_VERSION)
                return rmgui__style_fail(decode, "unknown style schema version %d",
                                  frame->arguments[0].integer);
            decode->schema_seen = 1;
            return 0;
        }
        if (strcmp(frame->name, "tokens") == 0 ||
            strcmp(frame->name, "templates") == 0) {
            if (frame->argument_count != 0 || frame->property_count != 0)
                return rmgui__style_fail(decode, "%s takes no values", frame->name);
            return 0;
        }
        if (strcmp(frame->name, "template") == 0) {
            if (frame->argument_count != 1 ||
                frame->arguments[0].kind != STYLE_VALUE_STRING ||
                !rmgui__style_template_valid(frame->arguments[0].string))
                return rmgui__style_fail(decode, "template shorthand requires one name");
            return 0;
        }
        return rmgui__style_fail(decode, "unknown top-level KDL node %s", frame->name);
    }
    if (strcmp(frames[0].name, "tokens") == 0) {
        if (depth == 2 &&
            (strcmp(frame->name, "spacing") == 0 ||
             strcmp(frame->name, "colors") == 0 ||
             strcmp(frame->name, "typography") == 0)) {
            if (frame->argument_count != 0)
                return rmgui__style_fail(decode, "%s token group takes no arguments",
                                  frame->name);
            return 0;
        }
        if (depth == 3 && parent != NULL &&
            (strcmp(parent->name, "spacing") == 0 ||
             strcmp(parent->name, "typography") == 0)) {
            if (frame->argument_count != 1 || frame->property_count != 0 ||
                frame->child_count != 0)
                return rmgui__style_fail(decode, "%s requires one value", frame->name);
            (void)snprintf(field, sizeof field, "tokens.%s", parent->name);
            return rmgui__style_add_path(decode, field, frame->name,
                                  &frame->arguments[0]);
        }
        if (depth == 3 && parent != NULL &&
            strcmp(parent->name, "colors") == 0) {
            if (frame->property_count != 0 || frame->child_count != 0 ||
                kdl_color(frame->arguments, frame->argument_count,
                          decode, &value) != 0)
                return rmgui__style_fail(decode, "invalid token color %s", frame->name);
            return rmgui__style_add_path(decode, "tokens.colors", frame->name, &value);
        }
        return rmgui__style_fail(decode, "invalid node in tokens: %s", frame->name);
    }
    template_name = kdl_template_name(frames, depth);
    if (template_name == NULL)
        return rmgui__style_fail(decode, "invalid KDL style hierarchy");
    template_base = strcmp(frames[0].name, "templates") == 0 ? 2 : 1;
    if (depth == (size_t)template_base) {
        if (!rmgui__style_template_valid(template_name) ||
            frame->argument_count != 0)
            return rmgui__style_fail(decode, "invalid template %s", template_name);
        return 0;
    }
    if (depth == (size_t)(template_base + 1) &&
        (strcmp(frame->name, "colors") == 0 ||
         strcmp(frame->name, "cursor_pal") == 0 ||
         strcmp(frame->name, "orb_pal") == 0)) {
        size_t expected = strcmp(frame->name, "cursor_pal") == 0 ? 16u :
                          strcmp(frame->name, "orb_pal") == 0 ? 24u : 0u;
        size_t i;
        if (strcmp(frame->name, "colors") == 0) {
            if (frame->argument_count != 0)
                return rmgui__style_fail(decode, "colors takes no arguments");
            return 0;
        }
        if (frame->argument_count == 0)
            return 0;
        if (frame->argument_count != expected || frame->child_count != 0 ||
            frame->property_count != 0)
            return rmgui__style_fail(decode, "%s requires %u RGBA components",
                              frame->name, (unsigned)expected);
        for (i = 0; i < expected / 4u; ++i) {
            if (kdl_color(&frame->arguments[i * 4u], 4u,
                          decode, &value) != 0)
                return -1;
            (void)snprintf(field, sizeof field, "%s_%u", frame->name,
                           (unsigned)i);
            if (kdl_add_template_value(decode, template_name,
                                       field, &value) != 0)
                return -1;
        }
        return 0;
    }
    if (depth == (size_t)(template_base + 2) &&
        (strcmp(frames[template_base].name, "colors") == 0)) {
        if (frame->property_count != 0 || frame->child_count != 0 ||
            kdl_color(frame->arguments, frame->argument_count,
                      decode, &value) != 0)
            return rmgui__style_fail(decode, "invalid template color %s", frame->name);
        return kdl_add_template_value(decode, template_name,
                                      frame->name, &value);
    }
    if (depth == (size_t)(template_base + 2) &&
        (strcmp(frames[template_base].name, "cursor_pal") == 0 ||
         strcmp(frames[template_base].name, "orb_pal") == 0)) {
        int limit = frames[template_base].name[0] == 'c' ? 4 : 6;
        int index = -1;
        char *end = NULL;
        long parsed = strtol(frame->name, &end, 10);
        if (end != NULL && *end == '\0' && parsed >= 0 && parsed < limit)
            index = (int)parsed;
        if (index < 0 || frame->property_count != 0 ||
            frame->child_count != 0 ||
            kdl_color(frame->arguments, frame->argument_count,
                      decode, &value) != 0)
            return rmgui__style_fail(decode, "invalid palette entry %s", frame->name);
        (void)snprintf(field, sizeof field, "%s_%d",
                       frames[template_base].name, index);
        return kdl_add_template_value(decode, template_name, field, &value);
    }
    if (depth == (size_t)(template_base + 1)) {
        style_field_shape_t shape =
            rmgui__style_template_field_shape(template_name, frame->name);
        if (frame->property_count != 0 || frame->child_count != 0 ||
            shape == STYLE_FIELD_UNKNOWN)
            return rmgui__style_fail(decode, "unknown template field %s", frame->name);
        if (shape == STYLE_FIELD_COLOR) {
            if (kdl_color(frame->arguments, frame->argument_count,
                          decode, &value) != 0)
                return -1;
        } else {
            if (frame->argument_count != 1)
                return rmgui__style_fail(decode, "%s requires one value", frame->name);
            value = frame->arguments[0];
        }
        return kdl_add_template_value(decode, template_name,
                                      frame->name, &value);
    }
    return rmgui__style_fail(decode, "style nesting is not valid");
}

static int decode_kdl_stream(style_kdl_stream_t *stream,
                             style_decode_t *decode)
{
    style_kdl_frame_t frames[RMGUI_STYLE_MAX_DEPTH];
    size_t depth = 0;
    kdl_parser *parser;
    kdl_event_data *event;
    memset(frames, 0, sizeof frames);
    parser = kdl_create_stream_parser(style_kdl_read, stream,
                                      KDL_READ_VERSION_2);
    if (parser == NULL)
        return rmgui__style_fail(decode, "cannot allocate KDL parser");
    for (;;) {
        char name[RMGUI_STYLE_MAX_STRING + 1u];
        style_value_t value;
        event = kdl_parser_next_event(parser);
        if (event == NULL) {
            kdl_destroy_parser(parser);
            return rmgui__style_fail(decode, "KDL parser failed");
        }
        if (event->event == KDL_EVENT_EOF)
            break;
        if (event->event == KDL_EVENT_PARSE_ERROR) {
            size_t line = stream->line;
            kdl_destroy_parser(parser);
            return rmgui__style_fail(decode, "parse error near line %u",
                              (unsigned)line);
        }
        if (event->event == KDL_EVENT_START_NODE) {
            if (depth >= RMGUI_STYLE_MAX_DEPTH ||
                ++decode->nodes > RMGUI_STYLE_MAX_NODES ||
                rmgui__style_normalized_name(event->name.data, event->name.len,
                                      name) != 0 ||
                event->value.type_annotation.len != 0) {
                kdl_destroy_parser(parser);
                return rmgui__style_fail(decode, "KDL node limit or name rejected");
            }
            if (depth != 0)
                ++frames[depth - 1u].child_count;
            memset(&frames[depth], 0, sizeof frames[depth]);
            memcpy(frames[depth].name, name, strlen(name) + 1u);
            ++depth;
        } else if (event->event == KDL_EVENT_ARGUMENT) {
            style_kdl_frame_t *frame;
            if (depth == 0 || ++decode->values > RMGUI_STYLE_MAX_VALUES) {
                kdl_destroy_parser(parser);
                return rmgui__style_fail(decode, "KDL argument is outside a node");
            }
            frame = &frames[depth - 1u];
            if (frame->argument_count >=
                sizeof frame->arguments / sizeof frame->arguments[0] ||
                kdl_scalar(&event->value, decode, &value) != 0) {
                kdl_destroy_parser(parser);
                return rmgui__style_fail(decode, "too many or invalid KDL arguments");
            }
            frame->arguments[frame->argument_count++] = value;
        } else if (event->event == KDL_EVENT_PROPERTY) {
            style_kdl_frame_t *frame;
            if (depth == 0 || ++decode->values > RMGUI_STYLE_MAX_VALUES ||
                rmgui__style_normalized_name(event->name.data, event->name.len,
                                      name) != 0 ||
                kdl_scalar(&event->value, decode, &value) != 0) {
                kdl_destroy_parser(parser);
                return rmgui__style_fail(decode, "invalid KDL property");
            }
            frame = &frames[depth - 1u];
            ++frame->property_count;
            if (kdl_process_property(decode, frames, depth,
                                     name, &value) != 0) {
                kdl_destroy_parser(parser);
                return -1;
            }
        } else if (event->event == KDL_EVENT_END_NODE) {
            if (depth == 0 ||
                kdl_process_leaf(decode, frames, depth) != 0) {
                kdl_destroy_parser(parser);
                return rmgui__style_fail(decode, "invalid KDL node");
            }
            --depth;
        } else {
            kdl_destroy_parser(parser);
            return rmgui__style_fail(decode, "unsupported KDL parser event");
        }
    }
    kdl_destroy_parser(parser);
    if (depth != 0)
        return rmgui__style_fail(decode, "unterminated KDL node");
    if (stream->too_large)
        return rmgui__style_fail(decode, "style file exceeds %u bytes",
                          (unsigned)RMGUI_STYLE_MAX_BYTES);
    if (stream->io_error)
        return rmgui__style_fail(decode, "cannot read KDL style file");
    return 0;
}

/* decode + build + validate over a prepared stream; the text and file
 * entries differ only in how they fill the stream. */
static int decode_kdl_snapshot(style_kdl_stream_t *stream,
                               rmgui_style_snapshot_t **out,
                               char *error, size_t error_cap)
{
    style_decode_t *decode;
    rmgui_style_snapshot_t *snapshot = NULL;
    int result = -1;
    decode = (style_decode_t *)calloc(1, sizeof *decode);
    if (decode == NULL) {
        rmgui__style_copy_error(error, error_cap, "style decoder allocation failed");
        return -1;
    }
    if (decode_kdl_stream(stream, decode) == 0 &&
        rmgui__style_build_snapshot(decode, &snapshot) == 0 &&
        rmgui_style_validate(snapshot, decode->error,
                          sizeof decode->error) == 0) {
        result = 0;
        *out = snapshot;
    } else if (snapshot != NULL) {
        free(snapshot);
    }
    rmgui__style_copy_error(error, error_cap,
                     result == 0 ? ""
                     : decode->error[0] != '\0' ? decode->error
                                                : "style decode failed");
    free(decode);
    return result;
}

int rmgui_style_decode_kdl_file(FILE *file, rmgui_style_snapshot_t **out,
                             char *error, size_t error_cap)
{
    style_kdl_stream_t stream;
    if (out == NULL) {
        rmgui__style_copy_error(error, error_cap, "no destination for the snapshot");
        return -1;
    }
    *out = NULL;
    if (file == NULL) {
        rmgui__style_copy_error(error, error_cap, "cannot open KDL style file");
        return -1;
    }
    memset(&stream, 0, sizeof stream);
    stream.file = file;
    stream.line = 1u;
    return decode_kdl_snapshot(&stream, out, error, error_cap);
}

int rmgui_style_decode_kdl_text(const char *text, size_t length,
                             rmgui_style_snapshot_t **out,
                             char *error, size_t error_cap)
{
    style_kdl_stream_t stream;
    if (out == NULL) {
        rmgui__style_copy_error(error, error_cap, "no destination for the snapshot");
        return -1;
    }
    *out = NULL;
    if (text == NULL) {
        rmgui__style_copy_error(error, error_cap, "style text is empty");
        return -1;
    }
    memset(&stream, 0, sizeof stream);
    stream.text = text;
    stream.length = length;
    stream.line = 1u;
    return decode_kdl_snapshot(&stream, out, error, error_cap);
}
