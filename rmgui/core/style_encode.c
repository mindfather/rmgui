/* Canonical schema-3 writer and semantic round-trip comparison. */
#include "style_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* snprintf-shaped sink: length counts needed bytes, even if the buffer fills. */
typedef struct {
    char *out;
    size_t cap, length, nodes;
} sink_t;

static void sink_printf(sink_t *sink, const char *format, ...)
{
    va_list args;
    int written;
    int fits = sink->out != NULL && sink->length < sink->cap;
    va_start(args, format);
    written = vsnprintf(fits ? sink->out + sink->length : NULL,
                        fits ? sink->cap - sink->length : 0u, format, args);
    va_end(args);
    if (written > 0)
        sink->length += (size_t)written;
}

static const char *dashed(const char *normalized, char out[STYLE_NAME_CAP])
{
    size_t i;
    for (i = 0; i + 1u < STYLE_NAME_CAP && normalized[i] != '\0'; ++i)
        out[i] = normalized[i] == '_' ? '-' : normalized[i];
    out[i] = '\0';
    return out;
}

static void encode_value(sink_t *sink, const rmgui_style_snapshot_t *style,
                         const rmgui_style_field_t *row)
{
    const rmgui_style_field_t *ref = rmgui_style_field_reference(style, row);
    char name[STYLE_NAME_CAP];
    int value;
    if (ref != NULL) {
        sink_printf(sink, "%s", dashed(rmgui_style_field_name(ref), name));
        return;
    }
    if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
        rmgui_color_t color = rmgui_style_field_color(style, row);
        sink_printf(sink, "%u %u %u %u", (unsigned)color.r, (unsigned)color.g,
                    (unsigned)color.b, (unsigned)color.a);
        return;
    }
    value = rmgui_style_field_int(style, row);
    if (row->kind == RMGUI_STYLE_FIELD_KIND_TEXT_STYLE) {
        sink_printf(sink, "%s", value >= 0 && value < (int)RMGUI_STYLE_TEXT_COUNT
                                      ? rmgui__style_text_names[value] : "invalid");
    } else if (row->kind == RMGUI_STYLE_FIELD_KIND_SPRING) {
        sink_printf(sink, "%s", value >= 0 && value < (int)RMGUI_STYLE_SPRING_COUNT
                                      ? rmgui__style_spring_names[value] : "invalid");
    } else {
        sink_printf(sink, "%d", value);
    }
}

static int row_changed(const rmgui_style_snapshot_t *style,
                        const rmgui_style_snapshot_t *base,
                        const rmgui_style_field_t *row)
{
    const rmgui_style_field_t *ref;
    if (base == NULL)
        return 1;
    ref = rmgui_style_field_reference(style, row);
    if (ref != rmgui_style_field_reference(base, row))
        return 1;
    if (ref != NULL)
        return 0;
    if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
        rmgui_color_t a = rmgui_style_field_color(style, row);
        rmgui_color_t b = rmgui_style_field_color(base, row);
        return memcmp(&a, &b, sizeof a) != 0;
    }
    return rmgui_style_field_int(style, row) != rmgui_style_field_int(base, row);
}

static int section_changed(const rmgui_style_snapshot_t *style,
                            const rmgui_style_snapshot_t *base,
                            const rmgui_style_field_t *rows, size_t count)
{
    size_t i;
    for (i = 0; i < count; ++i)
        if (row_changed(style, base, &rows[i]))
            return 1;
    return 0;
}

static void encode_int_tokens(sink_t *sink, const rmgui_style_snapshot_t *style,
                              rmgui_style_section_t section,
                              const rmgui_style_snapshot_t *base)
{
    size_t i, count;
    char name[STYLE_NAME_CAP];
    const rmgui_style_field_t *rows =
        rmgui_style_schema_section_fields(section, &count);
    if (!section_changed(style, base, rows, count))
        return;
    ++sink->nodes;
    sink_printf(sink, "%s", rmgui_style_schema_section_name(section));
    for (i = 0; i < count; ++i)
        if (row_changed(style, base, &rows[i]))
            sink_printf(sink, " %s=%d",
                        dashed(rmgui_style_field_name(&rows[i]), name),
                        rmgui_style_field_int(style, &rows[i]));
    sink_printf(sink, "\n");
}

static void encode_colors(sink_t *sink, const rmgui_style_snapshot_t *style,
                          const rmgui_style_palette_refs_t *refs,
                          const rmgui_style_snapshot_t *base)
{
    size_t i, count;
    char name[STYLE_NAME_CAP];
    const rmgui_style_field_t *rows =
        rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_COLORS, &count);
    if (base != NULL && !section_changed(style, base, rows, count)) {
        for (i = 0; i < count; ++i)
            if (refs != NULL && refs->roles[i].kind != RMGUI_STYLE_PALETTE_LITERAL)
                break;
        if (i == count)
            return;
    }
    ++sink->nodes;
    sink_printf(sink, "colors {\n");
    for (i = 0; i < count; ++i) {
        if (!row_changed(style, base, &rows[i]) &&
            (refs == NULL || refs->roles[i].kind == RMGUI_STYLE_PALETTE_LITERAL))
            continue;
        ++sink->nodes;
        sink_printf(sink, "    %s ", dashed(rmgui_style_field_name(&rows[i]), name));
        if (refs != NULL && refs->roles[i].kind == RMGUI_STYLE_PALETTE_SLOT)
            sink_printf(sink, "base%02x", (unsigned)refs->roles[i].slot);
        else if (refs != NULL && refs->roles[i].kind == RMGUI_STYLE_PALETTE_ROLE)
            sink_printf(sink, "role-%s", rmgui__style_role_names[i]);
        else
            encode_value(sink, style, &rows[i]);
        sink_printf(sink, "\n");
    }
    sink_printf(sink, "}\n");
}

/* Indexed palette rows have dashed schema names ending in -0, -1, ... . */
static size_t encode_palette(sink_t *sink, const rmgui_style_snapshot_t *style,
                             const rmgui_style_field_t *rows, size_t count,
                             const rmgui_style_snapshot_t *base)
{
    const char *name = rmgui_style_field_name(rows);
    const char *tail = strrchr(name, '-');
    char stem[STYLE_NAME_CAP], spelled[STYLE_NAME_CAP];
    size_t i, group = 1, prefix = (size_t)(tail - name);
    while (group < count && (rows[group].flags & RMGUI_STYLE_FIELD_PALETTE) != 0u &&
           strncmp(rmgui_style_field_name(&rows[group]), name, prefix + 1u) == 0)
        ++group;
    if (!section_changed(style, base, rows, group))
        return group;
    memcpy(stem, name, prefix);
    stem[prefix] = '\0';
    ++sink->nodes;
    sink_printf(sink, "    %s {\n", dashed(stem, spelled));
    for (i = 0; i < group; ++i) {
        if (!row_changed(style, base, &rows[i]))
            continue;
        ++sink->nodes;
        sink_printf(sink, "        \"%u\" ", (unsigned)i);
        encode_value(sink, style, &rows[i]);
        sink_printf(sink, "\n");
    }
    sink_printf(sink, "    }\n");
    return group;
}

static void encode_template(sink_t *sink, const rmgui_style_snapshot_t *style,
                            rmgui_style_section_t section,
                            const rmgui_style_snapshot_t *base)
{
    size_t i, count;
    char spelled[STYLE_NAME_CAP];
    const rmgui_style_field_t *rows =
        rmgui_style_schema_section_fields(section, &count);
    if (!section_changed(style, base, rows, count))
        return;
    ++sink->nodes;
    sink_printf(sink, "\n%s {\n", rmgui_style_schema_section_name(section));
    for (i = 0; i < count; ++i) {
        if ((rows[i].flags & RMGUI_STYLE_FIELD_PALETTE) != 0u) {
            i += encode_palette(sink, style, rows + i, count - i, base) - 1u;
            continue;
        }
        if (!row_changed(style, base, &rows[i]))
            continue;
        ++sink->nodes;
        sink_printf(sink, "    %s ",
                    dashed(rmgui_style_field_name(&rows[i]), spelled));
        encode_value(sink, style, &rows[i]);
        sink_printf(sink, "\n");
    }
    sink_printf(sink, "}\n");
}

static void write_color(sink_t *sink, rmgui_color_t c)
{
    sink_printf(sink, "%u %u %u %u", (unsigned)c.r, (unsigned)c.g, (unsigned)c.b, (unsigned)c.a);
}
static void encode_skins(sink_t *sink, const rmgui_skin_set_t *set)
{
    size_t i;
    static const char *const states[] = {"disabled", "pressed", "hover", "selected", "focused", "default"};
    static const uint8_t bits[] = {RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_DEFAULT};
    ++sink->nodes;
    sink_printf(sink, "\nskins {\n");
    for (i = 0; i < set->count; ++i) {
        const rmgui_skin_t *s = &set->entries[i];
        const char *state = "normal";
        size_t j;
        for (j = 0; j < sizeof bits / sizeof bits[0]; ++j)
            if (s->states & bits[j]) state = states[j];
        if (s->states == RMGUI_STYLE_STATE_INACTIVE) state = "inactive";
        sink->nodes += 3;
        sink_printf(sink, "skin %s %s \"%s%s\" sheet=%s tier=%u {source %d %d %d %d;",
            rmgui__skin_target_names[s->target], rmgui__skin_part_names[s->part], state,
            (s->states & RMGUI_STYLE_STATE_INACTIVE) && s->states != RMGUI_STYLE_STATE_INACTIVE ? "+inactive" : "",
            s->sheet, (unsigned)s->tier_percent,
            s->source.x, s->source.y, s->source.w, s->source.h);
        if (s->mode == RMGUI_SKIN_NINE_PATCH) {
            if (s->left || s->top || s->right || s->bottom) {
                ++sink->nodes;
                sink_printf(sink, "insets %u %u %u %u;",
                    (unsigned)s->left, (unsigned)s->top, (unsigned)s->right, (unsigned)s->bottom);
            }
            sink_printf(sink, "mode nine-patch;");
            if (s->tile_edges) { ++sink->nodes; sink_printf(sink, "tile-edges 1;"); }
            if (s->tile_center) { ++sink->nodes; sink_printf(sink, "tile-center 1;"); }
            if (s->skip_center) { ++sink->nodes; sink_printf(sink, "skip-center 1;"); }
        } else {
            sink_printf(sink, "mode tile;");
        }
        if (s->tint_kind != RMGUI_SKIN_TINT_NONE) {
            ++sink->nodes;
            sink_printf(sink, "tint ");
            if (s->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL)
                sink_printf(sink, "bevel %s %s %s", rmgui__style_role_names[s->tint.r],
                            rmgui__style_role_names[s->tint_role], rmgui__style_role_names[s->tint.g]);
            else if (s->tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP)
                sink_printf(sink, "ramp %s %s", rmgui__style_role_names[s->tint.r],
                            rmgui__style_role_names[s->tint_role]);
            else if (s->tint_kind == RMGUI_SKIN_TINT_ROLE)
                sink_printf(sink, "%s", rmgui__style_role_names[s->tint_role]);
            else
                write_color(sink, s->tint);
            sink_printf(sink, ";");
        }
        sink_printf(sink, "}\n");
    }
    sink_printf(sink, "}\n");
}
size_t rmgui_style_encode_with_assets_kdl(const rmgui_style_snapshot_t *style,
                              const rmgui_style_palette_refs_t *refs,
                              const rmgui_skin_set_t *skins, char *out, size_t cap)
{
    sink_t sink = {out, cap, 0, 2};
    rmgui_style_snapshot_t baseline;
    const rmgui_style_snapshot_t *base = NULL;
    int section;
    if (out != NULL && cap != 0)
        out[0] = '\0';
    if (style == NULL || rmgui_style_validate(style, NULL, 0) != 0 ||
        (refs != NULL && !rmgui__style_palette_refs_valid(refs)) ||
        (skins != NULL && !rmgui__skin_set_valid(skins)))
        return 0;
    if (skins != NULL && skins->count != 0) {
        baseline = *rmgui_style_builtin();
        if (rmgui_style_scheme_apply(&baseline, (rmgui_style_scheme_t)style->scheme) != 0)
            return 0;
        base = &baseline;
    }
    sink_printf(&sink, "schema %u\nscheme \"%s\"\n\n",
                RMGUI_STYLE_SCHEMA_VERSION,
                rmgui_style_scheme_name((rmgui_style_scheme_t)style->scheme));
    encode_int_tokens(&sink, style, RMGUI_STYLE_SECTION_SPACING, base);
    encode_int_tokens(&sink, style, RMGUI_STYLE_SECTION_FONT_SIZE_DELTA, base);
    encode_colors(&sink, style, refs, base);
    for (section = (int)RMGUI_STYLE_SECTION_BUTTON;
         section < (int)RMGUI_STYLE_SECTION_COUNT; ++section)
        encode_template(&sink, style, (rmgui_style_section_t)section, base);
    if (skins != NULL) encode_skins(&sink, skins);
    if (sink.length > RMGUI_STYLE_MAX_BYTES || sink.nodes > STYLE_MAX_NODES) {
        if (out != NULL && cap != 0)
            out[0] = '\0';
        return 0;
    }
    return sink.length;
}

size_t rmgui_style_encode_kdl(const rmgui_style_snapshot_t *style, char *out, size_t cap)
{
    return rmgui_style_encode_with_assets_kdl(style, NULL, NULL, out, cap);
}

size_t rmgui__style_palette_write(const rmgui_style_palette_t *palette, char *out, size_t capacity)
{
    sink_t sink = {out, capacity, 0, 0};
    size_t i;
    if (out != NULL && capacity != 0) out[0] = 0;
    if (!rmgui__style_palette_valid(palette)) return 0;
    sink_printf(&sink, "schema 3\npalette {\n");
    for (i = 0; i < 16; ++i) {
        sink_printf(&sink, "    base%02x ", (unsigned)i);
        write_color(&sink, palette->base[i]);
        sink_printf(&sink, "\n");
    }
    if (palette->role_mask) {
        sink_printf(&sink, "    roles {\n");
        for (i = 0; i < RMGUI_STYLE_ROLE_COUNT; ++i) if (palette->role_mask & (1u << i)) {
            sink_printf(&sink, "        %s ", rmgui__style_role_names[i]);
            write_color(&sink, rmgui__style_palette_role(palette, i));
            sink_printf(&sink, "\n");
        }
        sink_printf(&sink, "    }\n");
    }
    if (palette->syntax_mask) {
        sink_printf(&sink, "    syntax {\n");
        for (i = 1; i < RMGUI_STYLE_SYNTAX_COUNT; ++i) if (palette->syntax_mask & (1u << i)) {
            sink_printf(&sink, "        %s ", rmgui__style_syntax_names[i]);
            write_color(&sink, palette->syntax[i]);
            sink_printf(&sink, "\n");
        }
        sink_printf(&sink, "    }\n");
    }
    sink_printf(&sink, "}\n");
    return sink.length;
}

/* Compare effective row values and reference identity, never stale literals
 * beneath live references. A scheme is snapshot state, not inferred RGBA. */
static long first_difference(const rmgui_style_snapshot_t *a,
                             const rmgui_style_snapshot_t *b,
                             char *out, size_t out_cap)
{
    size_t i;
    if (a->scheme != b->scheme) {
        rmgui__style_copy_error(out, out_cap, "scheme differs");
        return 0;
    }
    for (i = 0; i < (size_t)STYLE_ROW_COUNT; ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        const rmgui_style_field_t *left_ref = rmgui_style_field_reference(a, row);
        const rmgui_style_field_t *right_ref = rmgui_style_field_reference(b, row);
        int differs = left_ref != right_ref;
        if (!differs && row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
            rmgui_color_t left = rmgui_style_field_color(a, row);
            rmgui_color_t right = rmgui_style_field_color(b, row);
            differs = memcmp(&left, &right, sizeof left) != 0;
        } else if (!differs) {
            differs = rmgui_style_field_int(a, row) != rmgui_style_field_int(b, row);
        }
        if (differs) {
            if (out != NULL && out_cap != 0)
                (void)snprintf(out, out_cap, "%s.%s differs",
                               rmgui_style_schema_section_name(
                                   (rmgui_style_section_t)row->section),
                               rmgui_style_field_name(row));
            return (long)i;
        }
    }
    return -1;
}

int rmgui_style_roundtrip_check(const char *text, size_t length,
                                const rmgui_style_snapshot_t *expected,
                                char *error, size_t error_cap)
{
    rmgui_style_snapshot_t decoded;
    char detail[RMGUI_STYLE_ERROR_CAP];
    if (expected == NULL) {
        rmgui__style_copy_error(error, error_cap, "no expected declaration");
        return -1;
    }
    if (rmgui_style_decode_kdl(text, length, &decoded, error, error_cap) != 0)
        return -1;
    if (first_difference(expected, &decoded, detail, sizeof detail) >= 0) {
        if (error != NULL && error_cap != 0)
            (void)snprintf(error, error_cap, "round trip changed %s", detail);
        return -1;
    }
    rmgui__style_copy_error(error, error_cap, "");
    return 0;
}
