/*
 * rmgui_showcase_vars.c — the style variables: which schema rows a group
 * shows, their live values, every edit through install_candidate, and typed
 * value entry. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_skin_internal.h"

#include <stdio.h>
#include <string.h>

/* -------------------------------------------------- the style variables */

/*
 * A group is a run of schema sections: the shared tokens (every page), or
 * the template of one class a class page hosts. Nothing here lists a field
 * name — the table does.
 */
static int desktop_group(int page)
{
    return (PAGES[page].kind == PAGE_KIND_CLASS &&
            PAGES[page].classes[0] == RMGUI_STYLE_CLASS_WINDOW) ||
                   PAGES[page].hooks == &TASKBAR_PAGE
               ? 1 + (int)PAGES[page].class_count : -1;
}

static size_t group_sections(int page, int group, rmgui_style_section_t out[3])
{
    if (page < 0 || page >= RMGUI_SHOWCASE_PAGE_COUNT)
        return 0;
    if (group == GROUP_SHARED) {
        out[0] = RMGUI_STYLE_SECTION_SPACING;
        out[1] = RMGUI_STYLE_SECTION_COLORS;
        out[2] = RMGUI_STYLE_SECTION_FONT_SIZE_DELTA;
        return 3;
    }
    if (group == desktop_group(page)) {
        out[0] = RMGUI_STYLE_SECTION_DESKTOP;
        return 1;
    }
    if (group < 1 || group > (int)PAGES[page].class_count)
        return 0;
    out[0] = SHOW(rmgui_style_schema_class_section)(PAGES[page].classes[group - 1]);
    return 1;
}

/* The eleven motion rows every class template declares. */
static int is_motion_row(const rmgui_style_field_t *row)
{
    static const char *const names[] = {
        "press-shake-amplitude", "press-shake-duration-ms",
        "refusal-shake-amplitude", "refusal-shake-duration-ms",
        "press-pop-scale-pct", "hover-glow-blur", "lift-scale-pct",
        "lift-shadow-blur", "spring-preset", "hover-glow", "lift-shadow"};
    const char *name = rmgui_style_field_name(row);
    size_t i;
    for (i = 0; i < sizeof names / sizeof names[0]; ++i)
        if (strcmp(name, names[i]) == 0)
            return 1;
    return 0;
}

/* Where a row's section sits among the sections of its schema section:
 * a token group is one section; a template is metrics, colours, motion. */
static int section_rank(const rmgui_style_field_t *row)
{
    switch ((rmgui_style_section_t)row->section) {
    case RMGUI_STYLE_SECTION_SPACING:
    case RMGUI_STYLE_SECTION_COLORS:
    case RMGUI_STYLE_SECTION_FONT_SIZE_DELTA:
        return 0;
    default:
        break;
    }
    if (is_motion_row(row))
        return 2;
    return (rmgui_style_field_kind_t)row->kind == RMGUI_STYLE_FIELD_KIND_COLOR ? 1 : 0;
}

const char *field_section_title(const rmgui_style_field_t *row)
{
    static const char *const ranks[] = {"Metrics", "Colours", "Motion"};
    switch ((rmgui_style_section_t)row->section) {
    case RMGUI_STYLE_SECTION_SPACING:
        return "Spacing";
    case RMGUI_STYLE_SECTION_COLORS:
        return "Named colours";
    case RMGUI_STYLE_SECTION_FONT_SIZE_DELTA:
        return "Font size deltas";
    default:
        return ranks[section_rank(row)];
    }
}

/* A dependent row and the integer row of its schema section whose 0 leaves
 * it nothing to change. */
static const struct {
    rmgui_style_section_t section;
    const char *controller, *dependent;
} DEPENDENTS[] = {
    {RMGUI_STYLE_SECTION_SCROLLBAR, "grip-count", "grip-length"},
    {RMGUI_STYLE_SECTION_SCROLLBAR, "grip-count", "grip-gap"},
    {RMGUI_STYLE_SECTION_SCROLLBAR, "grip-count", "grip"},
};

int field_is_enabled(const rmgui_style_snapshot_t *style,
                     const rmgui_style_field_t *row)
{
    const char *name = rmgui_style_field_name(row);
    size_t i;
    for (i = 0; i < sizeof DEPENDENTS / sizeof DEPENDENTS[0]; ++i) {
        size_t count = 0;
        const rmgui_style_field_t *rows;
        size_t j;
        if (DEPENDENTS[i].section != (rmgui_style_section_t)row->section ||
            strcmp(DEPENDENTS[i].dependent, name) != 0)
            continue;
        rows = rmgui_style_schema_section_fields(DEPENDENTS[i].section, &count);
        for (j = 0; j < count; ++j)
            if (strcmp(rmgui_style_field_name(&rows[j]), DEPENDENTS[i].controller) == 0)
                return rmgui_style_field_int(style, &rows[j]) != 0;
    }
    return 1;
}

/* The group's schema rows, bounded by `cap`: each schema section's rows
 * gathered by titled section (field_section_title), table order within. */
size_t group_fields(int page, int group,
                    const rmgui_style_field_t **out, size_t cap)
{
    rmgui_style_section_t sections[3];
    size_t section_count = group_sections(page, group, sections);
    size_t total = 0;
    size_t i;
    int rank;
    for (i = 0; i < section_count; ++i) {
        size_t count = 0;
        const rmgui_style_field_t *rows =
            SHOW(rmgui_style_schema_section_fields)(sections[i], &count);
        size_t j;
        for (rank = 0; rank < 3; ++rank) {
            for (j = 0; j < count; ++j) {
                if (section_rank(&rows[j]) != rank)
                    continue;
                /* No page paints the start-orb palette: the globe is a mesh. */
                if (sections[i] == RMGUI_STYLE_SECTION_DESKTOP &&
                    strncmp(rmgui_style_field_name(&rows[j]), "start-orb-palette-",
                            sizeof "start-orb-palette-" - 1u) == 0)
                    continue;
                if (out != NULL && total < cap)
                    out[total] = &rows[j];
                ++total;
            }
        }
    }
    return total;
}

int interface_group(int page)
{
    return 1 + (int)PAGES[page].class_count + (desktop_group(page) >= 0);
}

const char *group_label_at(int page, int group)
{
    if (page < 0 || page >= RMGUI_SHOWCASE_PAGE_COUNT)
        return "";
    if (group == GROUP_SHARED)
        return "SHARED";
    if (group == interface_group(page))
        return "INTERFACE";
    if (group == desktop_group(page))
        return "DESKTOP";
    if (group < 1 || group > (int)PAGES[page].class_count)
        return "";
    return CLASSES[PAGES[page].classes[group - 1]].name;
}

const char *group_label_of(int group)
{
    return playground_active() ? group_label_at(g.page, group) : "";
}

rmgui_var_kind_t var_kind_of(const rmgui_style_field_t *row)
{
    switch ((rmgui_style_field_kind_t)row->kind) {
    case RMGUI_STYLE_FIELD_KIND_COLOR:
        return RMGUI_VAR_COLOR;
    case RMGUI_STYLE_FIELD_KIND_TEXT_STYLE:
        return RMGUI_VAR_TEXT_STYLE;
    case RMGUI_STYLE_FIELD_KIND_SPRING:
        return RMGUI_VAR_SPRING;
    case RMGUI_STYLE_FIELD_KIND_INT:
    default:
        return RMGUI_VAR_INT;
    }
}

const char *text_style_name_of(int value)
{
    switch (value) {
    case RMGUI_STYLE_TEXT_HEADING:
        return "heading";
    case RMGUI_STYLE_TEXT_CONTROL:
        return "control";
    case RMGUI_STYLE_TEXT_BODY:
    default:
        return "body";
    }
}

static const char *spring_name_of(int value)
{
    static const char *const names[] = {"balanced", "springy", "soft"};
    return value >= 0 && value < (int)RMGUI_STYLE_SPRING_COUNT
               ? names[value] : "";
}

/* Compare the page's class records, its desktop record when present, and
 * backdrop/label colours after a one-row mutation. Rows with no visible
 * consumer stay editable and exportable but carry a declaration-only badge. */
int field_moves_a_pixel(const rmgui_style_snapshot_t *style,
                        const rmgui_style_field_t *row)
{
    rmgui_style_snapshot_t candidate;
    rmgui_style_resolved_t before;
    rmgui_style_resolved_t after;
    size_t class_index;
    rmgui_style_states_t states;

    candidate = *style;
    if ((rmgui_style_field_kind_t)row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
        rmgui_color_t color = rmgui_style_field_color(&candidate, row);
        color.r = (unsigned char)(255u - color.r);
        color.g = (unsigned char)(255u - color.g);
        color.b = (unsigned char)(255u - color.b);
        color.a = (unsigned char)(255u - color.a);
        (void)SHOW(rmgui_style_field_set_color)(&candidate, row, color);
    } else {
        int value = rmgui_style_field_int(&candidate, row);
        (void)SHOW(rmgui_style_field_set_int)(&candidate, row,
                                              value == row->max ? row->min
                                                                : row->max);
    }

    /* The chrome this file paints from the snapshot itself: the sheet
     * backdrop (paint()) and the two label colours (ROLE_TEXT, paint_status).
     */
    if (memcmp(&style->colors.background, &candidate.colors.background,
               sizeof style->colors.background) != 0 ||
        memcmp(&style->colors.text, &candidate.colors.text,
               sizeof style->colors.text) != 0 ||
        memcmp(&style->colors.text_muted, &candidate.colors.text_muted,
               sizeof style->colors.text_muted) != 0)
        return 1;
    if (desktop_group(g.page) >= 0) {
        rmgui_desktop_style_resolved_t shell_before, shell_after;
        if (rmgui_style_resolve_desktop(style, g.scale_percent,
                                        &shell_before) != 0 ||
            rmgui_style_resolve_desktop(&candidate, g.scale_percent,
                                        &shell_after) != 0)
            return 1;
        if (memcmp(&shell_before, &shell_after, sizeof shell_before) != 0)
            return 1;
    }

    for (class_index = 0; class_index < PAGES[g.page].class_count;
         ++class_index) {
        rmgui_style_class_t class_id = PAGES[g.page].classes[class_index];
        if (!CLASSES[class_id].library_painter)
            continue;
        for (states = 0; states <= (rmgui_style_states_t)RMGUI_STYLE_STATE_ALL;
             ++states) {
            int had = rmgui_style_resolve(style, class_id, states, SHEET_FONT_PX,
                                       g.scale_percent, &before);
            int has = rmgui_style_resolve(&candidate, class_id, states,
                                       SHEET_FONT_PX, g.scale_percent, &after);
            if (had != has)
                return 1;
            /* rmgui_style_resolve zeroes `out` first, so padding compares. */
            if (had == 0 && memcmp(&before, &after, sizeof before) != 0)
                return 1;
        }
    }
    return 0;
}

/*
 * Who reads a declaration-only row, for the badge beside it. A template row
 * of a class this page does not host names the page that paints it;
 * everything else is carried by the declaration and read by nobody this page
 * can show.
 */
const char *consumer_of(const rmgui_style_field_t *row)
{
    size_t i;
    if ((rmgui_style_section_t)row->section == RMGUI_STYLE_SECTION_DESKTOP)
        return "the WINDOW page paints the desktop shell";
    for (i = 0; i < RMGUI_STYLE_CLASS_COUNT; ++i) {
        if ((rmgui_style_section_t)row->section !=
            rmgui_style_schema_class_section(CLASSES[i].class_id))
            continue;
        if (CLASSES[i].owner[0] != '\0')
            return CLASSES[i].owner;
        return "another page of this sheet paints that class";
    }
    return "declaration only: no consumer on this page reads it";
}

/* The spelling an operator types, and the one the readout shows. */
void format_variable_value(const rmgui_variable_t *var, char *out,
                           size_t cap)
{
    int i;
    for (i = 0; i < g.variable_count; ++i) {
        if (var == &g.variables[i]) {
            const rmgui_style_field_t *ref =
                SHOW(rmgui_style_field_reference)(&g.style, g.variable_rows[i]);
            if (ref != NULL) {
                (void)snprintf(out, cap, "%s", rmgui_style_field_name(ref));
                return;
            }
            break;
        }
    }
    if (var->kind == RMGUI_VAR_COLOR)
        (void)snprintf(out, cap, "#%02x%02x%02x%02x", (unsigned)var->rgba[0],
                       (unsigned)var->rgba[1], (unsigned)var->rgba[2],
                       (unsigned)var->rgba[3]);
    else if (var->kind == RMGUI_VAR_TEXT_STYLE)
        (void)snprintf(out, cap, "%s", text_style_name_of(var->value));
    else if (var->kind == RMGUI_VAR_SPRING)
        (void)snprintf(out, cap, "%s", spring_name_of(var->value));
    else
        (void)snprintf(out, cap, "%d", var->value);
}

/* The live value of every visible control, re-read from the installed
 * declaration each frame: the snapshot is the state, the row is never a
 * cached copy of it. */
void refresh_variables(const rmgui_style_snapshot_t *style)
{
    int i;
    for (i = 0; i < g.variable_count; ++i) {
        const rmgui_style_field_t *row = g.variable_rows[i];
        rmgui_variable_t *var = &g.variables[i];
        if (var->kind == RMGUI_VAR_COLOR) {
            rmgui_color_t color = SHOW(rmgui_style_field_color)(style, row);
            var->rgba[0] = color.r;
            var->rgba[1] = color.g;
            var->rgba[2] = color.b;
            var->rgba[3] = color.a;
            var->value = 0;
        } else {
            var->value = SHOW(rmgui_style_field_int)(style, row);
        }
    }
}

void note_diagnostic(const char *message)
{
    (void)snprintf(g.diagnostic, sizeof g.diagnostic, "%s",
                   message != NULL ? message : "");
}

/*
 * The edit mechanism: copy the host's snapshot, write one field, install.
 * Installing is rmgui_style_validate then assignment, so a candidate the
 * schema allows but the validator refuses (spacing must stay ordered, a
 * positive metric must stay positive) leaves the previous generation in
 * place and lands as a diagnostic beside the control instead of as a broken
 * sheet.
 */
static int install_palette_candidate(const rmgui_style_snapshot_t *candidate,
    const rmgui_style_palette_t *palette)
{
    char error[RMGUI_STYLE_ERROR_CAP];
    if (SHOW(rmgui_style_validate)(candidate, error, sizeof error) != 0) {
        note_diagnostic(error[0] != '\0' ? error : "style was rejected");
        return -1;
    }
    if (skins_prepare_palette_candidate(candidate, palette, error, sizeof error) != 0) {
        note_diagnostic(error[0] != '\0' ? error : "skin art preparation failed");
        return -1;
    }
    g.style = *candidate;
    ++g.style_generation;
    /* Style metrics affect node geometry; a new declaration needs re-arrangement. */
    g.structure_dirty = 1;
    note_diagnostic("");
    return 0;
}

int install_candidate(const rmgui_style_snapshot_t *candidate)
{
    return install_palette_candidate(candidate,
        g.assets.palette_installed ? &g.assets.palette : NULL);
}

static void edit_landed(void)
{
    ++g.edits;
    /* The export is a statement about a declaration, so a new edit retires
     * the previous verdict rather than leaving a stale PASS on the page. */
    g.export_status[0] = '\0';
    g.export_bytes = 0;
    g.export_ok = 0;
}

/* The root colour role `row` is, in rmgui_style_color_role_t order (the
 * COLORS section lists the eleven roles in exactly that order), or -1 for
 * every other row. */
static int role_of_field(const rmgui_style_field_t *row)
{
    size_t count = 0;
    const rmgui_style_field_t *rows;

    if ((rmgui_style_section_t)row->section != RMGUI_STYLE_SECTION_COLORS)
        return -1;
    rows = SHOW(rmgui_style_schema_section_fields)(RMGUI_STYLE_SECTION_COLORS,
                                                   &count);
    if (count != (size_t)RMGUI_STYLE_ROLE_COUNT || row < rows ||
        (size_t)(row - rows) >= count)
        return -1;
    return (int)(row - rows);
}

/* A literal edit of a root colour ends its palette binding: the role keeps
 * the colour that was typed, not the slot or role it was resolved from. */
static void release_role_ref(const rmgui_style_field_t *row)
{
    int role = role_of_field(row);
    if (role >= 0)
        memset(&g.assets.refs.roles[role], 0, sizeof g.assets.refs.roles[role]);
}

static int edit_variable(int index, int channel, int value)
{
    const rmgui_style_field_t *row;
    rmgui_style_snapshot_t candidate;

    if (!g.ready || index < 0 || index >= g.variable_count)
        return -1;
    row = g.variable_rows[index];
    candidate = g.style;
    if (g.variables[index].kind == RMGUI_VAR_COLOR) {
        rmgui_color_t color = rmgui_style_field_color(&candidate, row);
        if (SHOW(rmgui_style_field_reference)(&candidate, row) != NULL &&
            SHOW(rmgui_style_field_set_reference)(&candidate, row, NULL) != 0)
            return -1;
        unsigned char component = (unsigned char)(value < 0 ? 0
                                  : value > 255 ? 255 : value);
        switch (channel) {
        case 0: color.r = component; break;
        case 1: color.g = component; break;
        case 2: color.b = component; break;
        case 3: color.a = component; break;
        default:
            return -1;
        }
        (void)SHOW(rmgui_style_field_set_color)(&candidate, row, color);
    } else {
        if (SHOW(rmgui_style_field_reference)(&candidate, row) != NULL &&
            SHOW(rmgui_style_field_set_reference)(&candidate, row, NULL) != 0)
            return -1;
        (void)SHOW(rmgui_style_field_set_int)(&candidate, row, value);
    }
    if (install_candidate(&candidate) != 0)
        return -1;
    release_role_ref(row);
    edit_landed();
    return 0;
}

/* A typed colour is ONE edit: all four channels are written into a single
 * candidate, the same way one drag gesture is one edit. */
static int edit_variable_color(int index, const unsigned char rgba[4])
{
    rmgui_style_snapshot_t candidate;
    rmgui_color_t color;

    if (!g.ready || index < 0 || index >= g.variable_count)
        return -1;
    candidate = g.style;
    if (SHOW(rmgui_style_field_reference)(&candidate, g.variable_rows[index]) != NULL &&
        SHOW(rmgui_style_field_set_reference)(&candidate, g.variable_rows[index],
                                        NULL) != 0)
        return -1;
    color.r = rgba[0];
    color.g = rgba[1];
    color.b = rgba[2];
    color.a = rgba[3];
    (void)SHOW(rmgui_style_field_set_color)(&candidate, g.variable_rows[index],
                                            color);
    if (install_candidate(&candidate) != 0)
        return -1;
    release_role_ref(g.variable_rows[index]);
    edit_landed();
    return 0;
}

/* Pointer x inside a track -> a value in the row's declared range. The track
 * is the library's own range slider, so the mapping is the painter's: the
 * thumb centre travels the track's width. */
int value_from_track(const rmgui_variable_t *var, int channel, int x)
{
    rmgui_rect_t track = var->track[channel];
    int minimum = var->kind == RMGUI_VAR_COLOR ? 0 : var->minimum;
    int maximum = var->kind == RMGUI_VAR_COLOR ? 255 : var->maximum;
    long span;
    long offset;
    if (track.w <= 1)
        return minimum;
    offset = (long)x - track.x;
    if (offset < 0)
        offset = 0;
    if (offset > track.w - 1)
        offset = track.w - 1;
    span = (long)maximum - minimum;
    return (int)(minimum + (offset * span + (track.w - 1) / 2) /
                               (track.w - 1));
}

/* ------------------------------------------------------ typed value entry */

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/*
 * The spellings a colour accepts: `#rrggbb`, `#rrggbbaa`, `rrggbb`,
 * `rrggbbaa`, `r g b`, `r g b a`, `r,g,b`, `r,g,b,a`. Anything else is a
 * parse failure, which reverts the entry and writes the diagnostic — the page
 * never installs a value it could not read.
 */
static int parse_color_text(const char *text, unsigned char out[4])
{
    const char *p = text;
    int digits[8];
    int count = 0;
    int numbers[4];
    int number_count = 0;

    while (*p == ' ')
        ++p;
    if (*p == '#')
        ++p;
    while (p[count] != '\0' && count < 8) {
        int digit = hex_digit(p[count]);
        if (digit < 0)
            break;
        digits[count] = digit;
        ++count;
    }
    if ((count == 6 || count == 8) && p[count] == '\0') {
        out[0] = (unsigned char)(digits[0] * 16 + digits[1]);
        out[1] = (unsigned char)(digits[2] * 16 + digits[3]);
        out[2] = (unsigned char)(digits[4] * 16 + digits[5]);
        out[3] = count == 8 ? (unsigned char)(digits[6] * 16 + digits[7])
                            : (unsigned char)255u;
        return 0;
    }
    while (*p != '\0' && number_count < 4) {
        int value = 0;
        int seen = 0;
        while (*p == ' ' || *p == ',')
            ++p;
        if (*p == '\0')
            break;
        while (*p >= '0' && *p <= '9') {
            value = value * 10 + (*p - '0');
            if (value > 255)
                return -1;
            ++p;
            seen = 1;
        }
        if (!seen)
            return -1;
        numbers[number_count++] = value;
    }
    while (*p == ' ' || *p == ',')
        ++p;
    if (*p != '\0' || number_count < 3)
        return -1;
    out[0] = (unsigned char)numbers[0];
    out[1] = (unsigned char)numbers[1];
    out[2] = (unsigned char)numbers[2];
    out[3] = number_count == 4 ? (unsigned char)numbers[3]
                               : (unsigned char)255u;
    return 0;
}

static int parse_int_text(const char *text, int *out)
{
    const char *p = text;
    int value = 0;
    int negative = 0;
    int seen = 0;

    while (*p == ' ')
        ++p;
    if (*p == '-') {
        negative = 1;
        ++p;
    }
    while (*p >= '0' && *p <= '9') {
        if (value > 100000)
            return -1;
        value = value * 10 + (*p - '0');
        ++p;
        seen = 1;
    }
    while (*p == ' ')
        ++p;
    if (!seen || *p != '\0')
        return -1;
    *out = negative ? -value : value;
    return 0;
}

static int parse_text_style(const char *text, int *out)
{
    int style;
    for (style = 0; style < (int)RMGUI_STYLE_TEXT_COUNT; ++style) {
        if (strcmp(text, text_style_name_of(style)) == 0) {
            *out = style;
            return 0;
        }
    }
    return -1;
}

/* A token name is an explicit link, never a colour copy or numeric edit. */
static int edit_variable_reference(int index, const char *name)
{
    const rmgui_style_field_t *target = g.variable_rows[index];
    rmgui_style_section_t section =
        target->kind == RMGUI_STYLE_FIELD_KIND_COLOR
            ? RMGUI_STYLE_SECTION_COLORS : RMGUI_STYLE_SECTION_SPACING;
    const rmgui_style_field_t *tokens;
    rmgui_style_snapshot_t candidate;
    size_t count = 0;
    size_t i;

    if (target->kind != RMGUI_STYLE_FIELD_KIND_COLOR &&
        target->kind != RMGUI_STYLE_FIELD_KIND_INT)
        return 0;
    tokens = rmgui_style_schema_section_fields(section, &count);
    for (i = 0; i < count; ++i) {
        if (strcmp(name, rmgui_style_field_name(&tokens[i])) != 0)
            continue;
        candidate = g.style;
        if (SHOW(rmgui_style_field_set_reference)(&candidate, target,
                                                   &tokens[i]) != 0) {
            note_diagnostic("that token cannot be linked to this field");
            return -1;
        }
        if (install_candidate(&candidate) != 0)
            return -1;
        edit_landed();
        return 1;
    }
    return 0;
}

static void load_value_entry(int row)
{
    format_variable_value(&g.variables[row], g.value_text,
                          sizeof g.value_text);
    memset(&g.value_layout, 0, sizeof g.value_layout);
    if (rmgui_field_bind(&g.value_entry, g.value_text,
                         sizeof g.value_text - 1u) == 0)
        rmgui_field_select_all(&g.value_entry);
}

void begin_value_edit(int row)
{
    if (row < 0 || row >= g.variable_count)
        return;
    g.value_row = row;
    g.caret_epoch_ms = g.clock_ms;
    load_value_entry(row);
}

/*
 * Commit what was typed: parse it, and only then edit the declaration through
 * the same entry point a dragged track uses, so a typed colour and a dragged
 * one are the same edit. A refusal (a parse failure, or a candidate the
 * validator rejects) leaves the installed generation alone and says why.
 */
void commit_value_edit(int commit)
{
    int row = g.value_row;
    char canonical[VALUE_TEXT_CAP];
    char message[RMGUI_SHOWCASE_MESSAGE_CAP];

    if (row < 0 || row >= g.variable_count) {
        g.value_row = -1;
        return;
    }
    if (!commit) {
        load_value_entry(row);
        return;
    }
    format_variable_value(&g.variables[row], canonical, sizeof canonical);
    if (strcmp(canonical, g.value_text) == 0)
        return; /* nothing was typed: not an edit */
    {
        int linked = edit_variable_reference(row, g.value_text);
        if (linked != 0) {
            refresh_variables(&g.style);
            load_value_entry(row);
            return;
        }
    }
    switch (g.variables[row].kind) {
    case RMGUI_VAR_COLOR: {
        unsigned char rgba[4];
        if (parse_color_text(g.value_text, rgba) != 0) {
            (void)snprintf(message, sizeof message,
                           "\"%s\" is not a colour: type #rrggbb, #rrggbbaa "
                           "or r,g,b,a",
                           g.value_text);
            note_diagnostic(message);
            load_value_entry(row);
            return;
        }
        (void)edit_variable_color(row, rgba);
        break;
    }
    case RMGUI_VAR_TEXT_STYLE: {
        int style = 0;
        if (parse_text_style(g.value_text, &style) != 0) {
            (void)snprintf(message, sizeof message,
                           "\"%s\" is not a text style: body, heading or "
                           "control",
                           g.value_text);
            note_diagnostic(message);
            load_value_entry(row);
            return;
        }
        (void)edit_variable(row, 0, style);
        break;
    }
    case RMGUI_VAR_SPRING: {
        int preset;
        for (preset = 0; preset < (int)RMGUI_STYLE_SPRING_COUNT; ++preset)
            if (strcmp(g.value_text, spring_name_of(preset)) == 0)
                break;
        if (preset == (int)RMGUI_STYLE_SPRING_COUNT) {
            note_diagnostic("spring preset must be balanced, springy or soft");
            load_value_entry(row);
            return;
        }
        (void)edit_variable(row, 0, preset);
        break;
    }
    case RMGUI_VAR_INT:
    default: {
        int value = 0;
        if (parse_int_text(g.value_text, &value) != 0) {
            (void)snprintf(message, sizeof message,
                           "\"%s\" is not a number in %d..%d", g.value_text,
                           g.variables[row].minimum,
                           g.variables[row].maximum);
            note_diagnostic(message);
            load_value_entry(row);
            return;
        }
        (void)edit_variable(row, 0, value);
        break;
    }
    }
    refresh_variables(&g.style);
    load_value_entry(row);
}

int rmgui_showcase_variable_count(void)
{
    return g.ready ? g.variable_count : 0;
}

int rmgui_showcase_variable(int index, rmgui_variable_t *out)
{
    if (!g.ready || out == NULL || index < 0 || index >= g.variable_count)
        return -1;
    *out = g.variables[index];
    return 0;
}

int rmgui_showcase_variable_set(int index, int channel, int value)
{
    if (g.ready && !playground_active()) {
        note_diagnostic("settings window is closed");
        return -1;
    }
    if (edit_variable(index, channel, value) != 0)
        return -1;
    /* Re-read immediately so a scripted sequence of sets sees the value it
     * just installed without waiting for the next frame. */
    refresh_variables(&g.style);
    return 0;
}

int rmgui_showcase_reset(void)
{
    if (!g.ready)
        return -1;
    if (install_candidate(&g.baseline) != 0)
        return -1;
    g.assets.refs = g.assets.baseline_refs;
    if (install_skin(0) != 0)
        return -1;
    g.edits = 0;
    g.export_status[0] = '\0';
    g.export_bytes = 0;
    g.export_ok = 0;
    return rmgui_showcase_frame();
}

/*
 * The playful preset: authored interaction motion on every interactive
 * class, its glows in the focus and accent tokens so a scheme recolours
 * them. Every field it does not name keeps the builtin's value.
 */
static const char PRESET_KDL[] =
    "schema 2\n"
    "button {\n"
    "    press-pop-scale-pct 106\n"
    "    hover-glow-blur 8\n"
    "    spring-preset springy\n"
    "    hover-glow focus\n"
    "}\n"
    "dropdown {\n"
    "    refusal-shake-amplitude 6\n"
    "    refusal-shake-duration-ms 360\n"
    "    press-pop-scale-pct 104\n"
    "    hover-glow-blur 6\n"
    "    hover-glow focus\n"
    "}\n"
    "slider {\n"
    "    press-pop-scale-pct 102\n"
    "    hover-glow-blur 0\n"
    "    hover-glow accent\n"
    "}\n"
    "choice {\n"
    "    refusal-shake-amplitude 6\n"
    "    refusal-shake-duration-ms 360\n"
    "    press-pop-scale-pct 110\n"
    "    hover-glow-blur 6\n"
    "    spring-preset springy\n"
    "    hover-glow accent\n"
    "}\n"
    "list-row {\n"
    "    press-pop-scale-pct 102\n"
    "    hover-glow-blur 4\n"
    "    hover-glow accent\n"
    "}\n"
    "text-field {\n"
    "    refusal-shake-amplitude 6\n"
    "    refusal-shake-duration-ms 360\n"
    "    hover-glow-blur 4\n"
    "    hover-glow focus\n"
    "}\n"
    "tab {\n"
    "    press-pop-scale-pct 104\n"
    "    hover-glow-blur 6\n"
    "    hover-glow accent\n"
    "}\n"
    "window {\n"
    "    lift-scale-pct 102\n"
    "    lift-shadow-blur 5\n"
    "    lift-shadow 0 0 0 110\n"
    "}\n";

static rmgui_style_snapshot_t preset;

int install_preset(void)
{
    char error[RMGUI_STYLE_ERROR_CAP];

    error[0] = '\0';
    if (rmgui_style_decode_kdl(PRESET_KDL, sizeof PRESET_KDL - 1u, 0, &preset, error,
                               sizeof error) != 0 ||
        rmgui_style_validate(&preset, error, sizeof error) != 0) {
        note_diagnostic(error[0] != '\0' ? error : "the preset declaration was rejected");
        return -1;
    }
    g.style = preset;
    g.scheme = (rmgui_style_scheme_t)g.style.scheme;
    g.style_generation = 1;
    g.baseline = g.style;
    return 0;
}

const rmgui_style_snapshot_t *preset_declaration(void)
{
    return &preset;
}

/*
 * A scheme changes named tokens, not authored template colours or motion.
 * RESET adopts that palette while preserving the baseline's other declarations.
 */
int install_scheme(rmgui_style_scheme_t scheme)
{
    rmgui_style_snapshot_t candidate = g.style;
    rmgui_style_snapshot_t baseline = g.baseline;

    if (SHOW(rmgui_style_scheme_apply)(&candidate, scheme) != 0 ||
        rmgui_style_scheme_apply(&baseline, scheme) != 0) {
        note_diagnostic("no such colour scheme");
        return -1;
    }
    if (install_candidate(&candidate) != 0)
        return -1;
    memset(&g.assets.refs, 0, sizeof g.assets.refs);
    memset(&g.assets.baseline_refs, 0, sizeof g.assets.baseline_refs);
    g.baseline = baseline;
    g.scheme = scheme;
    g.export_status[0] = '\0';
    g.export_bytes = 0;
    g.export_ok = 0;
    settings_choice_sync(CHOICE_SCHEME);
    refresh_variables(&g.style);
    return 0;
}

/* The selected metadata names the intended palette; modifications compare
 * only its eleven tokens, not coincidentally equal authored template literals. */
int scheme_modified(void)
{
    rmgui_style_snapshot_t palette = g.style;
    rmgui_style_scheme_t selected = (rmgui_style_scheme_t)g.style.scheme;
    const rmgui_style_field_t *tokens;
    size_t count = 0;
    size_t i;

    if (rmgui_style_scheme_apply(&palette, selected) != 0)
        return 1;
    tokens = rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_COLORS,
                                                &count);
    for (i = 0; i < count; ++i) {
        rmgui_color_t actual = rmgui_style_field_color(&g.style, &tokens[i]);
        rmgui_color_t expected = rmgui_style_field_color(&palette, &tokens[i]);
        if (memcmp(&actual, &expected, sizeof actual) != 0)
            return 1;
    }
    return 0;
}

int rmgui_showcase_select_scheme(const char *name)
{
    int scheme;

    if (!g.ready || name == NULL)
        return -1;
    for (scheme = 0; scheme < (int)RMGUI_STYLE_SCHEME_COUNT; ++scheme) {
        if (strcmp(name, rmgui_style_scheme_name((rmgui_style_scheme_t)scheme)) == 0)
            break;
    }
    if (scheme == (int)RMGUI_STYLE_SCHEME_COUNT) {
        note_diagnostic("no such colour scheme");
        return -1;
    }
    if (install_scheme((rmgui_style_scheme_t)scheme) != 0)
        return -1;
    return rmgui_showcase_frame();
}

int rmgui_showcase_install_text(const char *text, size_t length)
{
    rmgui_style_snapshot_t decoded;
    rmgui_style_palette_refs_t refs;
    rmgui_skin_set_t set;
    char error[RMGUI_STYLE_ERROR_CAP];
    unsigned stage;

    if (!g.ready)
        return -1;
    /* The document's skins decode into the half no published set borrows, so
     * a refused document never touches the installed one. */
    stage = g.assets.declaration_half ^ 1u;
    error[0] = '\0';
    if (SHOW(rmgui_style_decode_with_assets_kdl)(
            text, length, 0, &g.assets.palette, &decoded, &refs,
            g.assets.declarations[stage], SHOWCASE_SKIN_CAPACITY,
            g.assets.names[stage], sizeof g.assets.names[stage], &set, error,
            sizeof error) != 0) {
        note_diagnostic(error[0] != '\0' ? error : "style text was rejected");
        return -1;
    }
    if (skins_import_candidate(&decoded, &set) != 0)
        return -1;
    g.assets.refs = refs;
    g.assets.baseline_refs = refs;
    g.assets.declaration_half = stage;
    /* A loaded declaration is what RESET now restores: the page is playing
     * with this style, not with the one it happened to boot with. */
    g.baseline = g.style;
    g.scheme = (rmgui_style_scheme_t)g.style.scheme;
    settings_choice_reset(CHOICE_SCHEME);
    settings_choice_reset(CHOICE_SKIN);
    g.edits = 0;
    g.export_status[0] = '\0';
    g.export_bytes = 0;
    g.export_ok = 0;
    return rmgui_showcase_frame();
}

/* Re-evaluate the palette-bound root colours of `snapshot` against
 * `palette`; a snapshot with none is left exactly as it is (applying would
 * reset its scheme metadata). 0, or -1 with the diagnostic set. */
static int apply_palette(rmgui_style_snapshot_t *snapshot,
                         const rmgui_style_palette_t *palette,
                         const rmgui_style_palette_refs_t *refs)
{
    if (assets_ref_count(refs) == 0)
        return 0;
    if (SHOW(rmgui_style_palette_apply)(snapshot, palette, refs) != 0) {
        note_diagnostic("that palette cannot be applied to this declaration");
        return -1;
    }
    return 0;
}

/* The re-evaluated installed declaration and RESET source, staged in static
 * storage (two snapshots would overflow one frame) until both succeed. */
static rmgui_style_snapshot_t staged_style;
static rmgui_style_snapshot_t staged_baseline;

int style_text_decodes(const char *text, size_t length)
{
    rmgui_style_palette_refs_t refs;
    rmgui_skin_set_t set;
    char error[RMGUI_STYLE_ERROR_CAP];

    return g.ready &&
           rmgui_style_decode_with_assets_kdl(
               text, length, 0, &g.assets.palette, &staged_style, &refs,
               g.assets.declarations[g.assets.declaration_half ^ 1u],
               SHOWCASE_SKIN_CAPACITY,
               g.assets.names[g.assets.declaration_half ^ 1u],
               sizeof g.assets.names[0], &set, error, sizeof error) == 0;
}

int rmgui_showcase_install_palette_text(const char *text, size_t length)
{
    rmgui_style_palette_t palette;
    char error[RMGUI_STYLE_ERROR_CAP];

    if (!g.ready)
        return -1;
    error[0] = '\0';
    if (SHOW(rmgui_style_palette_decode_kdl)(text, length, 0, &palette, error,
                                             sizeof error) != 0) {
        note_diagnostic(error[0] != '\0' ? error : "palette text was rejected");
        return -1;
    }
    staged_style = g.style;
    staged_baseline = g.baseline;
    if (apply_palette(&staged_style, &palette, &g.assets.refs) != 0 ||
        apply_palette(&staged_baseline, &palette, &g.assets.baseline_refs) != 0 ||
        install_palette_candidate(&staged_style, &palette) != 0)
        return -1;
    g.baseline = staged_baseline;
    g.assets.palette = palette;
    g.assets.palette_installed = 1;
    g.scheme = (rmgui_style_scheme_t)g.style.scheme;
    g.export_status[0] = '\0';
    g.export_bytes = 0;
    g.export_ok = 0;
    settings_choice_sync(CHOICE_SCHEME);
    refresh_variables(&g.style);
    return rmgui_showcase_frame();
}

const char *rmgui_showcase_diagnostic(void)
{
    return g.diagnostic;
}

int rmgui_showcase_edit_count(void)
{
    return g.edits;
}

/* ------------------------------------------------------------- the sidecar */

int assets_reset(void)
{
    memset(&g.assets, 0, sizeof g.assets);
    return SHOW(rmgui_style_palette_builtin)(RMGUI_STYLE_SCHEME_DEFAULT,
                                             &g.assets.palette);
}

int assets_ref_count(const rmgui_style_palette_refs_t *refs)
{
    int role;
    int count = 0;

    for (role = 0; role < (int)RMGUI_STYLE_ROLE_COUNT; ++role)
        count += refs->roles[role].kind != RMGUI_STYLE_PALETTE_LITERAL;
    return count;
}

int assets_active(void)
{
    return assets_ref_count(&g.assets.refs) != 0 || g.assets.set.count != 0;
}

/* Sheet names are lowercase ASCII kebab-case without a length ceiling. */
static int sheet_name_valid(const char *name)
{
    size_t length = strlen(name);
    size_t i;

    if (length == 0 || name[0] < 'a' || name[0] > 'z')
        return 0;
    for (i = 1; i < length; ++i) {
        if (!((name[i] >= 'a' && name[i] <= 'z') ||
              (name[i] >= '0' && name[i] <= '9') || name[i] == '-'))
            return 0;
    }
    return 1;
}

int assets_image_add(const char *name, const rmgui_fb_t *sheet)
{
    showcase_assets_t *assets = &g.assets;
    size_t i;

    if (name == NULL || sheet == NULL || !sheet_name_valid(name))
        return -1;
    for (i = 0; i < assets->image_count; ++i) {
        if (strcmp(assets->images[i].name, name) == 0)
            break;
    }
    if (i == assets->image_count) {
        if (i == SHOWCASE_MAX_IMAGES)
            return -1;
        ++assets->image_count;
    }
    assets->images[i].name = name;
    assets->images[i].sheet = sheet;
    assets->bound = 0; /* a changed sheet table outdates the binding */
    return 0;
}

int assets_bind(void)
{
    showcase_assets_t *assets = &g.assets;
    unsigned half = assets->bound_half ^ 1u;
    char error[RMGUI_STYLE_ERROR_CAP];

    assets->bound = 0;
    if (assets->set.count == 0)
        return 0;
    error[0] = '\0';
    if (SHOW(rmgui_skin_bind)(&assets->set, assets->images,
                              assets->image_count, assets->bound_entries[half],
                              SHOWCASE_SKIN_CAPACITY, &assets->binding, error,
                              sizeof error) != 0) {
        note_diagnostic(error[0] != '\0' ? error
                                         : "skins could not be bound to sheets");
        return -1;
    }
    assets->bound_half = half;
    assets->bound = 1;
    return 0;
}

void assets_unbind(void)
{
    showcase_retire_sources();
    g.assets.bound = 0;
    g.assets.image_count = 0;
    memset(g.assets.images, 0, sizeof g.assets.images);
}

const rmgui_skin_binding_t *assets_binding(void)
{
    return g.assets.bound ? &g.assets.binding : NULL;
}
