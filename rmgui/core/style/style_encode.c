/* Canonical schema-3 writer and semantic round-trip comparison. */
#include "style_internal.h"
#include "style_kdl.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* snprintf-shaped sink: length counts needed bytes, even if the buffer fills. */
typedef struct {
    char *out;
    size_t cap, length;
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
    rmgui_style_value_t value;
    char name[STYLE_NAME_CAP];
    if (rmgui_style_value_get(style, row, &value, NULL, 0) != 0)
        return;
    switch (value.kind) {
    case RMGUI_STYLE_VALUE_REFERENCE:
        sink_printf(sink, "%s", dashed(rmgui_style_field_name(value.reference), name));
        break;
    case RMGUI_STYLE_VALUE_COLOR:
        sink_printf(sink, "%u %u %u %u", (unsigned)value.color.r,
                    (unsigned)value.color.g, (unsigned)value.color.b,
                    (unsigned)value.color.a);
        break;
    case RMGUI_STYLE_VALUE_TEXT_STYLE:
    case RMGUI_STYLE_VALUE_SPRING:
        sink_printf(sink, "%s", value.name);
        break;
    case RMGUI_STYLE_VALUE_INT:
        sink_printf(sink, "%d", value.integer);
        break;
    case RMGUI_STYLE_VALUE_SCHEME:
        break;
    }
}

static int row_changed(const rmgui_style_snapshot_t *style,
                        const rmgui_style_snapshot_t *base,
                        const rmgui_style_field_t *row)
{
    rmgui_style_value_t a, b;
    if (base == NULL)
        return 1;
    if (rmgui_style_value_get(style, row, &a, NULL, 0) != 0 ||
        rmgui_style_value_get(base, row, &b, NULL, 0) != 0 ||
        a.kind != b.kind)
        return 1;
    switch (a.kind) {
    case RMGUI_STYLE_VALUE_REFERENCE:
        return a.reference != b.reference;
    case RMGUI_STYLE_VALUE_COLOR:
        return memcmp(&a.color, &b.color, sizeof a.color) != 0;
    case RMGUI_STYLE_VALUE_TEXT_STYLE:
    case RMGUI_STYLE_VALUE_SPRING:
    case RMGUI_STYLE_VALUE_SCHEME:
        return strcmp(a.name, b.name) != 0;
    case RMGUI_STYLE_VALUE_INT:
        return a.integer != b.integer;
    }
    return 1;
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
    sink_printf(sink, "%s", rmgui_style_schema_section_name(section));
    for (i = 0; i < count; ++i)
        if (row_changed(style, base, &rows[i])) {
            sink_printf(sink, " %s=",
                        dashed(rmgui_style_field_name(&rows[i]), name));
            encode_value(sink, style, &rows[i]);
        }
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
    sink_printf(sink, "colors {\n");
    for (i = 0; i < count; ++i) {
        if (!row_changed(style, base, &rows[i]) &&
            (refs == NULL || refs->roles[i].kind == RMGUI_STYLE_PALETTE_LITERAL))
            continue;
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
    sink_printf(sink, "    %s {\n", dashed(stem, spelled));
    for (i = 0; i < group; ++i) {
        if (!row_changed(style, base, &rows[i]))
            continue;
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
    sink_printf(sink, "\n%s {\n", rmgui_style_schema_section_name(section));
    for (i = 0; i < count; ++i) {
        if ((rows[i].flags & RMGUI_STYLE_FIELD_PALETTE) != 0u) {
            i += encode_palette(sink, style, rows + i, count - i, base) - 1u;
            continue;
        }
        if (!row_changed(style, base, &rows[i]))
            continue;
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
/* Schema-4 skins: a sheets block, then one object per target holding one
 * per part, with one row per state and one source position per sheet.
 * A part that does not fit that shape stays as schema-3 skin rows. */
#define SKIN_COLUMNS (STYLE_MAX_ARGUMENTS / 2u)

typedef struct {
    const char *name;
    unsigned tier;
} skin_sheet_t;

/* One target/part: its state blocks, each a run of one state's declarations
 * by tier, and the part object each block is a row of (-1: skin rows). */
typedef struct {
    size_t first, end, start[15];
    unsigned blocks, objects;
    int object[14];
} skin_group_t;

/* One part object: blocks of the same sheets, draw, sizes and insets.
 * Insets are listed per sheet only when they fit one KDL node. */
typedef struct {
    unsigned columns, size_count, insets_count;
    uint8_t column[SKIN_COLUMNS];
    int size[2u * SKIN_COLUMNS], insets[4u * SKIN_COLUMNS];
    const rmgui_skin_t *tint;
} skin_object_t;

static int same_tint(const rmgui_skin_t *a, const rmgui_skin_t *b)
{
    if (a->tint_kind != b->tint_kind) return 0;
    switch (a->tint_kind) {
    case RMGUI_SKIN_TINT_NONE: return 1;
    case RMGUI_SKIN_TINT_LITERAL: return memcmp(&a->tint, &b->tint, sizeof a->tint) == 0;
    case RMGUI_SKIN_TINT_ROLE: return a->tint_role == b->tint_role;
    case RMGUI_SKIN_TINT_ROLE_RAMP: return a->tint_role == b->tint_role && a->tint.r == b->tint.r;
    default:
        return a->tint_role == b->tint_role && a->tint.r == b->tint.r && a->tint.g == b->tint.g;
    }
}

static void write_tint(sink_t *sink, const rmgui_skin_t *s)
{
    if (s->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL)
        sink_printf(sink, "bevel %s %s %s", rmgui__style_role_names[s->tint.r],
                    rmgui__style_role_names[s->tint_role], rmgui__style_role_names[s->tint.g]);
    else if (s->tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP)
        sink_printf(sink, "ramp %s %s", rmgui__style_role_names[s->tint.r],
                    rmgui__style_role_names[s->tint_role]);
    else if (s->tint_kind == RMGUI_SKIN_TINT_ROLE)
        sink_printf(sink, "%s", rmgui__style_role_names[s->tint_role]);
    else if (s->tint_kind == RMGUI_SKIN_TINT_LITERAL)
        write_color(sink, s->tint);
    else
        sink_printf(sink, "none");
}

/* Sheet names are bare identifiers unless they spell a KDL keyword. */
static void write_sheet(sink_t *sink, const char *name)
{
    static const char *const keywords[] = {"true", "false", "null", "inf", "nan"};
    size_t i;
    for (i = 0; i < sizeof keywords / sizeof keywords[0]; ++i)
        if (strcmp(name, keywords[i]) == 0) {
            sink_printf(sink, "\"%s\"", name);
            return;
        }
    sink_printf(sink, "%s", name);
}

static const char *state_name(uint8_t states, char out[24])
{
    static const char *const names[] = {"hover", "pressed", "focused", "disabled", "selected", "default"};
    unsigned interaction = states & ~RMGUI_STYLE_STATE_INACTIVE & 0xffu, i;
    const char *base = "normal";
    for (i = 0; i < sizeof names / sizeof names[0]; ++i)
        if (interaction == 1u << i) base = names[i];
    if (!(states & RMGUI_STYLE_STATE_INACTIVE)) return base;
    if (!interaction) return "inactive";
    (void)snprintf(out, 24, "%s+inactive", base);
    return out;
}

/* Each sheet once, with its first declaration's tier, by tier then name. */
static size_t skin_sheets(const rmgui_skin_set_t *set, skin_sheet_t *out)
{
    size_t i, j, n = 0;
    for (i = 0; i < set->count; ++i) {
        const rmgui_skin_t *s = &set->entries[i];
        for (j = 0; j < n && strcmp(out[j].name, s->sheet) != 0; ++j) {}
        if (j < n || n == RMGUI_SKIN_MAX_SHEETS) continue;
        for (j = n; j > 0 && (out[j - 1].tier > s->tier_percent ||
                              (out[j - 1].tier == s->tier_percent &&
                               strcmp(out[j - 1].name, s->sheet) > 0)); --j)
            out[j] = out[j - 1];
        out[j] = (skin_sheet_t){s->sheet, s->tier_percent};
        ++n;
    }
    return n;
}

static size_t sheet_index(const skin_sheet_t *sheets, size_t count, const rmgui_skin_t *s)
{
    size_t i = 0;
    while (i < count && strcmp(sheets[i].name, s->sheet) != 0) ++i;
    return i < count && sheets[i].tier == s->tier_percent ? i : count;
}

/* Insets the first column gives through scaling, or 0 when listed per sheet. */
static int insets_scale(const rmgui_skin_t *e, unsigned k)
{
    unsigned c, base = e[0].tier_percent;
    for (c = 1; c < k; ++c)
        if (e[c].left != rmgui__skin_scaled(e[0].left, e[c].tier_percent, base) ||
            e[c].top != rmgui__skin_scaled(e[0].top, e[c].tier_percent, base) ||
            e[c].right != rmgui__skin_scaled(e[0].right, e[c].tier_percent, base) ||
            e[c].bottom != rmgui__skin_scaled(e[0].bottom, e[c].tier_percent, base))
            return 0;
    return 1;
}

/* A state block can be a row: listed sheets, one draw and one tint. */
static int block_row(const rmgui_skin_t *e, unsigned k, const skin_sheet_t *sheets,
                     size_t sheet_count)
{
    unsigned c;
    if (k > SKIN_COLUMNS) return 0;
    for (c = 0; c < k; ++c)
        if (sheet_index(sheets, sheet_count, &e[c]) == sheet_count || e[c].mode != e[0].mode ||
            e[c].tile_edges != e[0].tile_edges || e[c].tile_center != e[0].tile_center ||
            e[c].skip_center != e[0].skip_center || !same_tint(&e[c], &e[0]))
            return 0;
    return 4u * k <= STYLE_MAX_ARGUMENTS || insets_scale(e, k);
}

/* Blocks share a part object when only positions and tint differ. */
static int same_shape(const rmgui_skin_t *a, const rmgui_skin_t *b, unsigned k)
{
    unsigned c;
    for (c = 0; c < k; ++c)
        if (strcmp(a[c].sheet, b[c].sheet) != 0 || a[c].tier_percent != b[c].tier_percent ||
            a[c].mode != b[c].mode || a[c].tile_edges != b[c].tile_edges ||
            a[c].tile_center != b[c].tile_center || a[c].skip_center != b[c].skip_center ||
            a[c].source.w != b[c].source.w || a[c].source.h != b[c].source.h ||
            a[c].left != b[c].left || a[c].top != b[c].top || a[c].right != b[c].right ||
            a[c].bottom != b[c].bottom)
            return 0;
    return 1;
}

static unsigned block_size(const skin_group_t *g, unsigned b)
{
    return (unsigned)(g->start[b + 1u] - g->start[b]);
}

/* Split the target/part at first into state blocks and part objects. */
static void skin_group(const rmgui_skin_set_t *set, const skin_sheet_t *sheets,
                       size_t sheet_count, size_t first, skin_group_t *g)
{
    const rmgui_skin_t *e = set->entries;
    size_t i;
    unsigned b, o;
    memset(g, 0, sizeof *g);
    g->first = first;
    for (i = first; i < set->count && e[i].target == e[first].target &&
                    e[i].part == e[first].part; ++i)
        if (i == first || e[i].states != e[i - 1].states) g->start[g->blocks++] = i;
    g->end = g->start[g->blocks] = i;
    for (b = 0; b < g->blocks; ++b) {
        const rmgui_skin_t *block = &e[g->start[b]];
        unsigned k = block_size(g, b);
        g->object[b] = -1;
        if (!block_row(block, k, sheets, sheet_count)) continue;
        for (o = 0; o < b && !(g->object[o] >= 0 && block_size(g, o) == k &&
                               same_shape(&e[g->start[o]], block, k)); ++o) {}
        g->object[b] = o < b ? g->object[o] : (int)g->objects++;
    }
}

/* The part object's sheets, size, insets and the tint most rows use. */
static void skin_object(const rmgui_skin_t *e, const skin_group_t *g, int object,
                        const skin_sheet_t *sheets, size_t sheet_count, skin_object_t *out)
{
    unsigned b, d, c, first = 0, best_votes = 0, any = 0, k, base;
    const rmgui_skin_t *a;
    memset(out, 0, sizeof *out);
    while (g->object[first] != object) ++first;
    a = &e[g->start[first]];
    k = out->columns = block_size(g, first);
    base = a->tier_percent;
    out->size_count = 2u;
    for (c = 0; c < k; ++c) {
        const rmgui_skin_t *s = &a[c];
        out->column[c] = (uint8_t)sheet_index(sheets, sheet_count, s);
        out->size[2u * c] = s->source.w;
        out->size[2u * c + 1u] = s->source.h;
        if (s->source.w != rmgui__skin_scaled(a->source.w, s->tier_percent, base) ||
            s->source.h != rmgui__skin_scaled(a->source.h, s->tier_percent, base))
            out->size_count = 2u * k;
        out->insets[4u * c] = s->left;
        out->insets[4u * c + 1u] = s->top;
        out->insets[4u * c + 2u] = s->right;
        out->insets[4u * c + 3u] = s->bottom;
        any |= (unsigned)s->left | s->top | s->right | s->bottom;
    }
    out->insets_count = !any ? 0u : !insets_scale(a, k) ? 4u * k :
        a->left == a->top && a->top == a->right && a->right == a->bottom ? 1u : 4u;
    out->tint = a;
    for (b = first; b < g->blocks; ++b) {
        unsigned votes = 0;
        if (g->object[b] != object) continue;
        for (d = first; d < g->blocks; ++d)
            votes += g->object[d] == object && same_tint(&e[g->start[b]], &e[g->start[d]]);
        if (votes > best_votes) { best_votes = votes; out->tint = &e[g->start[b]]; }
    }
}

static void pad(sink_t *sink, const char *text, unsigned width)
{
    sink_printf(sink, "%-*s", (int)width, text);
}

static void encode_skin_part(sink_t *sink, const rmgui_skin_t *e, const skin_group_t *g,
                             int object, const skin_sheet_t *sheets, size_t sheet_count)
{
    static const char *const modes[] = {"nine-patch", "tile", "dropdown-patch"};
    skin_object_t o;
    const rmgui_skin_t *a;
    unsigned b, k, c, label = 4, tint_label = 0, width[SKIN_COLUMNS];
    int all;
    char state[24], cell[32];
    skin_object(e, g, object, sheets, sheet_count, &o);
    k = o.columns;
    all = k == sheet_count;
    for (b = 0; g->object[b] != object; ++b) {}
    a = &e[g->start[b]];
    sink_printf(sink, "        %s {\n", rmgui__skin_part_names[a->part]);
    for (c = 0; c < k; ++c) all &= o.column[c] == c;
    if (!all) {
        sink_printf(sink, "            sheets");
        for (c = 0; c < k; ++c) {
            sink_printf(sink, " ");
            write_sheet(sink, sheets[o.column[c]].name);
        }
        sink_printf(sink, "\n");
    }
    sink_printf(sink, "            draw %s%s%s%s\n", modes[a->mode],
                a->tile_edges ? " tile-edges" : "", a->tile_center ? " tile-center" : "",
                a->skip_center ? " skip-center" : "");
    sink_printf(sink, "            size");
    for (c = 0; c < o.size_count; c += 2u)
        sink_printf(sink, "%s%d %d", c ? "  " : " ", o.size[c], o.size[c + 1u]);
    if (o.insets_count) {
        sink_printf(sink, "\n            insets");
        for (c = 0; c < o.insets_count; ++c)
            sink_printf(sink, "%s%d", c && c % 4u == 0 ? "  " : " ", o.insets[c]);
    }
    if (o.tint->tint_kind != RMGUI_SKIN_TINT_NONE) {
        sink_printf(sink, "\n            tint ");
        write_tint(sink, o.tint);
    }
    sink_printf(sink, "\n");
    for (c = 0; c < k; ++c)
        width[c] = (unsigned)snprintf(cell, sizeof cell, "%u%%", (unsigned)a[c].tier_percent);
    for (b = 0; b < g->blocks; ++b) {
        const rmgui_skin_t *row = &e[g->start[b]];
        unsigned n = (unsigned)strlen(state_name(row->states, state)) + 2u;
        if (g->object[b] != object) continue;
        if (n > label) label = n;
        if (!same_tint(row, o.tint) && n > tint_label) tint_label = n;
        for (c = 0; c < k; ++c) {
            unsigned w = (unsigned)snprintf(cell, sizeof cell, "%d %d",
                                            row[c].source.x, row[c].source.y);
            if (w > width[c]) width[c] = w;
        }
    }
    if (tint_label) {
        sink_printf(sink, "            tints {\n");
        for (b = 0; b < g->blocks; ++b) {
            const rmgui_skin_t *row = &e[g->start[b]];
            if (g->object[b] != object || same_tint(row, o.tint)) continue;
            sink_printf(sink, "                ");
            pad(sink, state_name(row->states, state), tint_label);
            write_tint(sink, row);
            sink_printf(sink, "\n");
        }
        sink_printf(sink, "            }\n");
    }
    sink_printf(sink, "\n            ");
    pad(sink, "//", label);
    for (c = 0; c < k; ++c) {
        (void)snprintf(cell, sizeof cell, "%u%%", (unsigned)a[c].tier_percent);
        if (c + 1u < k) pad(sink, cell, width[c] + 2u);
        else sink_printf(sink, "%s\n", cell);
    }
    for (b = 0; b < g->blocks; ++b) {
        const rmgui_skin_t *row = &e[g->start[b]];
        if (g->object[b] != object) continue;
        sink_printf(sink, "            ");
        pad(sink, state_name(row->states, state), label);
        for (c = 0; c < k; ++c) {
            (void)snprintf(cell, sizeof cell, "%d %d", row[c].source.x, row[c].source.y);
            if (c + 1u < k) pad(sink, cell, width[c] + 2u);
            else sink_printf(sink, "%s\n", cell);
        }
    }
    sink_printf(sink, "        }\n");
}

static void encode_skin_row(sink_t *sink, const rmgui_skin_t *s)
{
    char state[24];
    sink_printf(sink, "\n    skin %s %s %s sheet=", rmgui__skin_target_names[s->target],
                rmgui__skin_part_names[s->part], state_name(s->states, state));
    write_sheet(sink, s->sheet);
    sink_printf(sink, " tier=%u {\n        source %d %d %d %d\n", (unsigned)s->tier_percent,
                s->source.x, s->source.y, s->source.w, s->source.h);
    if (s->left || s->top || s->right || s->bottom)
        sink_printf(sink, "        insets %u %u %u %u\n", (unsigned)s->left, (unsigned)s->top,
                    (unsigned)s->right, (unsigned)s->bottom);
    sink_printf(sink, "        mode %s\n", s->mode == RMGUI_SKIN_TILE ? "tile" :
                s->mode == RMGUI_SKIN_DROPDOWN_PATCH ? "dropdown-patch" : "nine-patch");
    if (s->tile_edges) sink_printf(sink, "        tile-edges 1\n");
    if (s->tile_center) sink_printf(sink, "        tile-center 1\n");
    if (s->skip_center) sink_printf(sink, "        skip-center 1\n");
    if (s->tint_kind != RMGUI_SKIN_TINT_NONE) {
        sink_printf(sink, "        tint ");
        write_tint(sink, s);
        sink_printf(sink, "\n");
    }
    sink_printf(sink, "    }\n");
}

static void encode_skins(sink_t *sink, const rmgui_skin_set_t *set)
{
    skin_sheet_t sheets[RMGUI_SKIN_MAX_SHEETS];
    uint8_t used[RMGUI_SKIN_MAX_SHEETS] = {0};
    skin_group_t g;
    size_t sheet_count, i, j;
    int target = -1;
    sink_printf(sink, "\nskins {\n");
    if (set->count == 0) {
        sink_printf(sink, "}\n");
        return;
    }
    /* List only the sheets part objects use, so a document never needs
     * more name storage than its declarations' own names. Dropping an
     * unused sheet turns no row into a skin row. */
    sheet_count = skin_sheets(set, sheets);
    for (i = 0; i < set->count; i = g.end) {
        unsigned b, c;
        skin_group(set, sheets, sheet_count, i, &g);
        for (b = 0; b < g.blocks; ++b)
            for (c = 0; g.object[b] >= 0 && c < block_size(&g, b); ++c)
                used[sheet_index(sheets, sheet_count, &set->entries[g.start[b] + c])] = 1;
    }
    for (i = j = 0; i < sheet_count; ++i)
        if (used[i]) sheets[j++] = sheets[i];
    sheet_count = j;
    if (sheet_count) {
        sink_printf(sink, "    sheets {\n");
        for (i = 0; i < sheet_count; ++i) {
            sink_printf(sink, "        ");
            write_sheet(sink, sheets[i].name);
            sink_printf(sink, " tier=%u\n", sheets[i].tier);
        }
        sink_printf(sink, "    }\n");
    }
    for (i = 0; i < set->count; i = g.end) {
        int object;
        skin_group(set, sheets, sheet_count, i, &g);
        for (object = 0; object < (int)g.objects; ++object) {
            if (target != set->entries[i].target) {
                if (target >= 0) sink_printf(sink, "    }\n");
                target = set->entries[i].target;
                sink_printf(sink, "\n    %s {\n", rmgui__skin_target_names[target]);
            } else {
                sink_printf(sink, "\n");
            }
            encode_skin_part(sink, set->entries, &g, object, sheets, sheet_count);
        }
    }
    if (target >= 0) sink_printf(sink, "    }\n");
    for (i = 0; i < set->count; i = g.end) {
        unsigned b;
        skin_group(set, sheets, sheet_count, i, &g);
        for (b = 0; b < g.blocks; ++b)
            if (g.object[b] < 0)
                for (j = g.start[b]; j < g.start[b + 1u]; ++j)
                    encode_skin_row(sink, &set->entries[j]);
    }
    sink_printf(sink, "}\n");
}
static void sink_quoted(sink_t *sink, const char *text)
{
    const unsigned char *p = (const unsigned char *)text;
    sink_printf(sink, "\"");
    for (; *p != 0; ++p) {
        if (*p == '"' || *p == '\\')
            sink_printf(sink, "\\%c", (int)*p);
        else if (*p < 0x20u || *p == 0x7fu)
            sink_printf(sink, "\\u{%x}", (unsigned)*p);
        else
            sink_printf(sink, "%c", (int)*p);
    }
    sink_printf(sink, "\"");
}

static int encode_extension(void *user, size_t class_id,
                    const char *class_name,
                    const rmgui_style_ext_property_t *property,
                    rmgui_style_states_t state,
                    const rmgui_style_ext_value_t *value)
{
    static const char *const state_names[] = {
        "hover", "pressed", "focused", "disabled", "selected", "default", "inactive"
    };
    static const rmgui_style_states_t state_bits[] = {
        RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_DISABLED,
        RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_DEFAULT,
        RMGUI_STYLE_STATE_INACTIVE
    };
    sink_t *sink = user;
    size_t i;
    const char *indent = state != 0 ? "        " : "    ";
    (void)class_id;
    sink_printf(sink, "\nclass ");
    sink_quoted(sink, class_name);
    sink_printf(sink, " {\n");
    if (state != 0) {
        for (i = 0; i < sizeof state_bits / sizeof state_bits[0]; ++i)
            if (state == state_bits[i])
                break;
        if (i == sizeof state_bits / sizeof state_bits[0])
            return -1;
        sink_printf(sink, "    state %s {\n", state_names[i]);
    }
    sink_printf(sink, "%s", indent);
    sink_quoted(sink, property->name);
    sink_printf(sink, " ");
    switch (value->kind) {
    case RMGUI_STYLE_EXT_REFERENCE:
        sink_printf(sink, "\"%s.%s\"",
                    rmgui_style_schema_section_name(
                        (rmgui_style_section_t)value->reference->section),
                    rmgui_style_field_name(value->reference));
        break;
    case RMGUI_STYLE_EXT_COLOR:
        write_color(sink, value->color);
        break;
    case RMGUI_STYLE_EXT_ENUM:
        if (value->integer < 0 || (size_t)value->integer >= property->enum_count)
            return -1;
        sink_quoted(sink, property->enum_names[value->integer]);
        break;
    case RMGUI_STYLE_EXT_INT:
    case RMGUI_STYLE_EXT_LENGTH:
        sink_printf(sink, "%d", value->integer);
        break;
    }
    sink_printf(sink, "\n");
    if (state != 0)
        sink_printf(sink, "    }\n");
    sink_printf(sink, "}\n");
    return 0;
}

static size_t encode_kdl(const rmgui_style_snapshot_t *style,
                              const rmgui_style_palette_refs_t *refs,
                              const rmgui_skin_set_t *skins,
                              const rmgui_style_ext_t *ext, char *out, size_t cap)
{
    sink_t sink = {out, cap, 0};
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
                skins != NULL && skins->count != 0 ? RMGUI_STYLE_SCHEMA_VERSION : STYLE_PLAIN_SCHEMA,
                rmgui_style_scheme_name((rmgui_style_scheme_t)style->scheme));
    encode_int_tokens(&sink, style, RMGUI_STYLE_SECTION_SPACING, base);
    encode_int_tokens(&sink, style, RMGUI_STYLE_SECTION_FONT_SIZE_DELTA, base);
    encode_colors(&sink, style, refs, base);
    for (section = (int)RMGUI_STYLE_SECTION_BUTTON;
         section < (int)RMGUI_STYLE_SECTION_COUNT; ++section)
        encode_template(&sink, style, (rmgui_style_section_t)section, base);
    if (skins != NULL) encode_skins(&sink, skins);
    if (ext != NULL && rmgui_style_ext_walk(ext, encode_extension, &sink) != 0) {
        if (out != NULL && cap != 0)
            out[0] = '\0';
        return 0;
    }
    return sink.length;
}

size_t rmgui_style_encode_with_assets_kdl(const rmgui_style_snapshot_t *style,
                              const rmgui_style_palette_refs_t *refs,
                              const rmgui_skin_set_t *skins, char *out, size_t cap)
{
    return encode_kdl(style, refs, skins, NULL, out, cap);
}

size_t rmgui_style_encode_with_ext_kdl(const rmgui_style_snapshot_t *style,
                    const rmgui_style_ext_t *ext, char *out, size_t cap)
{
    if (ext == NULL) {
        if (out != NULL && cap != 0)
            out[0] = '\0';
        return 0;
    }
    return encode_kdl(style, NULL, NULL, ext, out, cap);
}

size_t rmgui_style_encode_kdl(const rmgui_style_snapshot_t *style, char *out, size_t cap)
{
    return rmgui_style_encode_with_assets_kdl(style, NULL, NULL, out, cap);
}

size_t rmgui__style_palette_write(const rmgui_style_palette_t *palette, char *out, size_t capacity)
{
    sink_t sink = {out, capacity, 0};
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

size_t rmgui__style_sheets_write(const rmgui_skin_sheet_t *sheets, size_t count,
                                 char *out, size_t capacity)
{
    sink_t sink = {out, capacity, 0};
    size_t i;
    if (out != NULL && capacity != 0) out[0] = '\0';
    if (!rmgui__skin_sheets_valid(sheets, count)) return 0;
    sink_printf(&sink, "schema 3\n");
    for (i = 0; i < count; ++i)
        sink_printf(&sink, "sheet \"%s\" tier=%d width=%d height=%d bytes=%d\n",
                    sheets[i].name, sheets[i].tier_percent, sheets[i].width,
                    sheets[i].height, sheets[i].width * sheets[i].height * 4);
    if (sink.length > RMGUI_STYLE_DEFAULT_MAX_BYTES) {
        if (out != NULL && capacity != 0) out[0] = '\0';
        return 0;
    }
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
        if (row_changed(a, b, row)) {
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

int rmgui_style_roundtrip_check(const char *text, size_t length, size_t max_bytes,
                                const rmgui_style_snapshot_t *expected,
                                char *error, size_t error_cap)
{
    rmgui_style_snapshot_t decoded;
    char detail[RMGUI_STYLE_ERROR_CAP];
    if (expected == NULL) {
        rmgui__style_copy_error(error, error_cap, "no expected declaration");
        return -1;
    }
    if (rmgui_style_decode_kdl(text, length, max_bytes, &decoded, error, error_cap) != 0)
        return -1;
    if (first_difference(expected, &decoded, detail, sizeof detail) >= 0) {
        if (error != NULL && error_cap != 0)
            (void)snprintf(error, error_cap, "round trip changed %s", detail);
        return -1;
    }
    rmgui__style_copy_error(error, error_cap, "");
    return 0;
}
