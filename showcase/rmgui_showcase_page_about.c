/*
 * rmgui_showcase_page_about.c — the ABOUT exhibit page: the linked archive's
 * version and ABI beside the headers', the builtin declaration, the style
 * schema's census and sections, the vocabulary sizes and every public value
 * macro. Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Every row is a ROLE_EXHIBIT text node this file paints. A row records the
 * identifiers it names only when it is painted whole (visible, not clipped,
 * not cut to an ellipsis), so the exhibit record never claims a row nobody
 * could read. Calls are recorded where they run (SHOW), at build.
 */
#include "rmgui_showcase_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* What painting a row whole records. */
typedef enum {
    ROW_HEADING,    /* nothing: a panel heading */
    ROW_READOUT,    /* nothing: the calls it reports were recorded at build */
    ROW_LIMIT,      /* LIMITS[arg] */
    ROW_VOCABULARY, /* VOCABULARY[arg] */
    ROW_FIELD_KIND, /* the rmgui_style_field_kind_t arg */
    ROW_SPRING,     /* named spring preset */
    ROW_SECTION     /* the rmgui_style_section_t arg, and the class `served` */
} row_kind_t;

/* Cells are the rows in build order; containers take ids above them. */
#define ABOUT_CELLS 128u
#define PANEL_GAP 16
#define LIMIT_COLUMNS 3

#define SECTION_PREFIX (sizeof "RMGUI_STYLE_SECTION_" - 1u)
#define CLASS_PREFIX (sizeof "RMGUI_STYLE_CLASS_" - 1u)

/* The enum sizes: each is the count of its type's constants. */
static const limit_t VOCABULARY[] = {
    LIMIT(RMGUI_STYLE_CLASS_COUNT), LIMIT(RMGUI_STYLE_SECTION_COUNT),
    LIMIT(RMGUI_STYLE_TEXT_COUNT), LIMIT(RMGUI_STYLE_SPRING_COUNT),
    LIMIT(RMGUI_LAYOUT_NODE_KIND_COUNT), LIMIT(RMGUI_SKIN_TARGET_COUNT),
    LIMIT(RMGUI_SKIN_PART_COUNT), LIMIT(RMGUI_STYLE_ROLE_COUNT)};

static struct {
    row_kind_t kind;
    int arg;
    int served; /* ROW_SECTION: the class it styles, -1 for a token group */
} rows[ABOUT_CELLS];
static unsigned row_count;
static unsigned box_count;

/* One text row under `parent`, formatted into a text slot. A heading opens
 * a panel, so it keeps a panel's distance from whatever is above it. */
static int add_row(int parent, row_kind_t kind, int arg, int served,
                   const char *fmt, ...)
{
    char line[RMGUI_SHOWCASE_LINE_CAP];
    rmgui_layout_node_t node;
    va_list args;
    int slot = -1;
    const char *text;

    if (row_count >= ABOUT_CELLS)
        return -1;
    va_start(args, fmt);
    (void)vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    text = text_slot(&slot, "%s", line);
    if (slot < 0)
        return -1;
    node = node_new(node_id(TAG_EXHIBIT, row_count), RMGUI_LAYOUT_NODE_KIND_TEXT);
    node.text = text;
    /* The dense three-column limit table fits its full rows in the sheet. */
    node.font_px = body_px() - dpx(kind == ROW_LIMIT ? 3 : 2);
    /* ELLIPSIS publishes the truncation verdict the painter checks. */
    node.overflow = RMGUI_LAYOUT_OVERFLOW_ELLIPSIS;
    node.min_w = 0;
    if (kind == ROW_HEADING)
        node.mar_t = dpx(ROW_GAP);
    if (exhibit_node(&node, parent, (int)row_count, NULL) != 0)
        return -1;
    rows[row_count].kind = kind;
    rows[row_count].arg = arg;
    rows[row_count].served = served;
    ++row_count;
    return 0;
}

/* A container: an HBOX of panel columns or one VBOX column of rows. */
static int add_box(int parent, rmgui_layout_node_kind_t kind, int gap,
                   unsigned flex, size_t *out_index)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, ABOUT_CELLS + box_count++), kind);
    node.gap = gap;
    node.flex = flex;
    node.min_w = 0;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    return node_append(&node, parent, out_index);
}

static int add_columns(int parent, size_t *columns, size_t count)
{
    size_t band = 0;
    size_t i;
    if (add_box(parent, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(PANEL_GAP), 0, &band) != 0)
        return -1;
    for (i = 0; i < count; ++i) {
        if (add_box((int)band, RMGUI_LAYOUT_NODE_KIND_VBOX, 0, 1, &columns[i]) != 0)
            return -1;
    }
    return 0;
}

static int add_version(int column)
{
    const char *version = SHOW(rmgui_version)();
    int abi = SHOW(rmgui_abi_version)();
    int string_match = strcmp(version, RMGUI_VERSION_STRING) == 0;
    int abi_match = abi == RMGUI_ABI_VERSION;

    return add_row(column, ROW_HEADING, 0, -1,
                   "Version: linked archive beside the headers") ||
           add_row(column, ROW_READOUT, 0, -1,
                   "rmgui_version() \"%s\" %s RMGUI_VERSION_STRING", version,
                   string_match ? "==" : "!=") ||
           add_row(column, ROW_READOUT, 0, -1,
                   "rmgui_abi_version() %d %s RMGUI_ABI_VERSION", abi,
                   abi_match ? "==" : "!=") ||
           add_row(column, ROW_READOUT, 0, -1, "match=%d",
                   string_match && abi_match)
               ? -1
               : 0;
}

static int add_builtin(int column)
{
    const rmgui_style_snapshot_t *builtin = SHOW(rmgui_style_builtin)();
    static char document[RMGUI_STYLE_MAX_BYTES];
    static rmgui_style_snapshot_t decoded;
    rmgui_color_t comment;
    char error[RMGUI_STYLE_ERROR_CAP];
    int valid = SHOW(rmgui_style_validate)(builtin, error, sizeof error);
    size_t bytes = SHOW(rmgui_style_encode_kdl)(builtin, NULL, 0);
    int decoded_ok;
    size_t palette_bytes = SHOW(rmgui_style_palette_encode_kdl)(&g.assets.palette, NULL, 0);
    int syntax_ok = SHOW(rmgui_style_palette_syntax)(
        &g.assets.palette, RMGUI_STYLE_SYNTAX_COMMENT, &comment);

    (void)rmgui_style_encode_kdl(builtin, document, sizeof document);
    decoded_ok = SHOW(rmgui_style_decode_kdl)(document, bytes, &decoded, error, sizeof error);

    return add_row(column, ROW_HEADING, 0, -1,
                   "Builtin declaration: rmgui_style_builtin()") ||
           add_row(column, ROW_READOUT, 0, -1, "validate -> %d%s%s", valid,
                   valid == 0 ? "" : ": ", valid == 0 ? "" : error) ||
           add_row(column, ROW_READOUT, 0, -1, "KDL encode %zu bytes; decode -> %d",
                   bytes, decoded_ok) ||
           add_row(column, ROW_READOUT, 0, -1, "Palette encode %zu bytes; comment %u,%u,%u (%d)",
                   palette_bytes, comment.r, comment.g, comment.b, syntax_ok) ||
           add_row(column, ROW_READOUT, 0, -1, "RESET source is the starting preset: %s",
                   memcmp(&g.baseline, preset_declaration(), sizeof g.baseline) == 0
                       ? "yes"
                       : "no")
               ? -1
               : 0;
}

static int add_vocabulary(int column)
{
    size_t i;
    if (add_row(column, ROW_HEADING, 0, -1, "Vocabulary sizes") != 0)
        return -1;
    for (i = 0; i < NAMES_COUNT(VOCABULARY); ++i) {
        if (add_row(column, ROW_VOCABULARY, (int)i, -1, "%s = %lld",
                    VOCABULARY[i].name, VOCABULARY[i].value) != 0)
            return -1;
    }
    return 0;
}

/* The census tallies every schema row; `sections` receives the per-section
 * counts for the sections panel's cross-check. */
static int add_census(int column, size_t sections[RMGUI_STYLE_SECTION_COUNT])
{
    size_t total = SHOW(rmgui_style_schema_field_count)();
    size_t kinds[NAMES_COUNT(STYLE_FIELD_KIND_NAMES)] = {0};
    size_t literal = 0;
    size_t palette = 0;
    size_t i;

    for (i = 0; i < total; ++i) {
        const rmgui_style_field_t *row = SHOW(rmgui_style_schema_field)(i);
        if (row == NULL)
            return -1;
        if (row->kind < NAMES_COUNT(kinds))
            ++kinds[row->kind];
        if (row->section < RMGUI_STYLE_SECTION_COUNT)
            ++sections[row->section];
        literal += (row->flags & RMGUI_STYLE_FIELD_LITERAL) != 0;
        palette += (row->flags & RMGUI_STYLE_FIELD_PALETTE) != 0;
    }
    if (add_row(column, ROW_HEADING, 0, -1,
                "Schema census: %zu rows by schema_field(i)", total) != 0)
        return -1;
    for (i = 0; i < NAMES_COUNT(kinds); ++i) {
        int kind = STYLE_FIELD_KIND_NAMES[i].value;
        if (add_row(column, ROW_FIELD_KIND, kind, -1, "%s: %zu",
                    STYLE_FIELD_KIND_NAMES[i].name, kinds[i]) != 0)
            return -1;
    }
    return add_row(column, ROW_READOUT, 0, -1, "flag LITERAL: %zu rows",
                   literal) ||
           add_row(column, ROW_READOUT, 0, -1, "flag PALETTE: %zu rows",
                   palette)
               ? -1
               : 0;
}

/* The class whose template is `section`, -1 for a token group. */
static int class_served(rmgui_style_section_t section)
{
    int c;
    for (c = 0; c < RMGUI_STYLE_CLASS_COUNT; ++c) {
        if (SHOW(rmgui_style_schema_class_section)((rmgui_style_class_t)c) ==
            section)
            return c;
    }
    return -1;
}

static int add_sections(int column,
                        const size_t census[RMGUI_STYLE_SECTION_COUNT])
{
    size_t i;
    if (add_row(column, ROW_HEADING, 0, -1,
                "Sections: KDL name, rows, class styled") != 0)
        return -1;
    for (i = 0; i < NAMES_COUNT(STYLE_SECTION_NAMES); ++i) {
        rmgui_style_section_t section =
            (rmgui_style_section_t)STYLE_SECTION_NAMES[i].value;
        size_t count = 0;
        int served = class_served(section);
        (void)SHOW(rmgui_style_schema_section_fields)(section, &count);
        if (add_row(column, ROW_SECTION, (int)section, served, "%s \"%s\" %zu%s %s",
                    name_tail(STYLE_SECTION_NAMES[i].name, SECTION_PREFIX),
                    SHOW(rmgui_style_schema_section_name)(section), count,
                    count == census[section] ? "" : " (census differs)",
                    served < 0
                        ? (section == RMGUI_STYLE_SECTION_DESKTOP ? "desktop" : "shared")
                        : name_tail(name_of(STYLE_CLASS_NAMES,
                                            NAMES_COUNT(STYLE_CLASS_NAMES), served),
                                    CLASS_PREFIX)) != 0)
            return -1;
    }
    return 0;
}

/* Paint each named spring preset, not just the number of presets. */
static int add_springs(int column)
{
    size_t i;
    if (add_row(column, ROW_HEADING, 0, -1, "Motion spring presets") != 0)
        return -1;
    for (i = 0; i < NAMES_COUNT(STYLE_SPRING_NAMES); ++i)
        if (add_row(column, ROW_SPRING, STYLE_SPRING_NAMES[i].value, -1,
                    "%s", STYLE_SPRING_NAMES[i].name) != 0)
            return -1;
    return 0;
}

/* Every value macro, name order, split top to bottom over the columns. */
static int add_limits(int about)
{
    size_t columns[LIMIT_COLUMNS];
    size_t per_column = (LIMIT_ROWS + LIMIT_COLUMNS - 1) / LIMIT_COLUMNS;
    size_t i;

    if (add_row(about, ROW_HEADING, 0, -1,
                "Limits: every public value macro, printed from the macro "
                "itself (%d)",
                LIMIT_ROWS) != 0 ||
        add_columns(about, columns, LIMIT_COLUMNS) != 0)
        return -1;
    for (i = 0; i < LIMIT_ROWS; ++i) {
        int column = (int)columns[i / per_column];
        int added = LIMITS[i].text != NULL
                        ? add_row(column, ROW_LIMIT, (int)i, -1, "%s = \"%s\"",
                                  LIMITS[i].name, LIMITS[i].text)
                        : add_row(column, ROW_LIMIT, (int)i, -1, "%s = %lld",
                                  LIMITS[i].name, LIMITS[i].value);
        if (added != 0)
            return -1;
    }
    return 0;
}

static int build_about(int parent)
{
    size_t about = 0;
    size_t panels[3];
    size_t census[RMGUI_STYLE_SECTION_COUNT] = {0};

    row_count = 0;
    box_count = 0;
    if (add_box(parent, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(ROW_GAP), 0, &about) != 0 ||
        add_columns((int)about, panels, 3) != 0 ||
        add_version((int)panels[0]) != 0 ||
        add_builtin((int)panels[0]) != 0 ||
        add_vocabulary((int)panels[1]) != 0 ||
        add_census((int)panels[1], census) != 0 ||
        add_sections((int)panels[2], census) != 0 ||
        add_springs((int)panels[0]) != 0)
        return -1;
    return add_limits((int)about);
}

/* What row `cell` names, recorded once it has been painted whole. */
static void record_row(unsigned cell)
{
    switch (rows[cell].kind) {
    case ROW_LIMIT:
        (void)exhibit(LIMITS[rows[cell].arg].name);
        break;
    case ROW_VOCABULARY:
        (void)exhibit(VOCABULARY[rows[cell].arg].name);
        if (strcmp(VOCABULARY[rows[cell].arg].name, "RMGUI_SKIN_PART_COUNT") == 0) {
            int part;
            for (part = RMGUI_SKIN_PART_SHADOW; part < RMGUI_SKIN_PART_COUNT; ++part)
                (void)named(SKIN_PART_NAMES, RMGUI_SKIN_PART_COUNT, part);
        }
        break;
    case ROW_FIELD_KIND:
        (void)named(STYLE_FIELD_KIND_NAMES, NAMES_COUNT(STYLE_FIELD_KIND_NAMES),
                    rows[cell].arg);
        break;
    case ROW_SPRING:
        (void)named(STYLE_SPRING_NAMES, NAMES_COUNT(STYLE_SPRING_NAMES),
                    rows[cell].arg);
        break;
    case ROW_SECTION:
        (void)named(STYLE_SECTION_NAMES, NAMES_COUNT(STYLE_SECTION_NAMES),
                    rows[cell].arg);
        if (rows[cell].served >= 0)
            (void)named(STYLE_CLASS_NAMES, NAMES_COUNT(STYLE_CLASS_NAMES),
                        rows[cell].served);
        break;
    case ROW_HEADING:
    case ROW_READOUT:
    default:
        break;
    }
}

static void paint_about(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                        int cell)
{
    rmgui_layout_node_t declared = node_declared(index);

    if (cell < 0 || (unsigned)cell >= row_count || declared.text == NULL)
        return;
    showcase_rmgui_paint_paragraph(target, prepare, &g.font, node, declared.text, declared.font_px,
                          rows[cell].kind == ROW_HEADING ? g.style.colors.text_muted
                                                         : g.style.colors.text);
    if (node->visible && !node->clipped && !node->text_truncated &&
        !node->text_ellipsis)
        record_row((unsigned)cell);
}

const page_hooks_t ABOUT_PAGE = {build_about, paint_about, NULL, NULL, NULL, NULL, NULL,
                                 NULL};
