#include <rmgui/style_kdl.h>
#include "rmgui/rmgui.h"
#include "rmgui/style_schema.h"

#include <math.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static void expect(int condition, const char *what)
{
    if (!condition) {
        fprintf(stderr, "FAIL %s\n", what);
        ++failures;
    }
}

static int same_color(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static const rmgui_style_field_t *field(rmgui_style_section_t section,
                                        const char *name)
{
    const rmgui_style_field_t *rows;
    size_t n, i;
    rows = rmgui_style_schema_section_fields(section, &n);
    for (i = 0; i < n; ++i)
        if (strcmp(rmgui_style_field_name(&rows[i]), name) == 0)
            return &rows[i];
    return NULL;
}

static void rejects(const char *text, const char *what)
{
    rmgui_style_snapshot_t sentinel, out;
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    memset(&sentinel, 0x5a, sizeof sentinel);
    out = sentinel;
    expect(rmgui_style_decode_kdl(text, strlen(text), 0, &out, error, sizeof error) == -1 &&
           error[0] && memcmp(&sentinel, &out, sizeof out) == 0, what);
}

static void rejects_naming(const char *text, const char *needle, const char *what)
{
    rmgui_style_snapshot_t sentinel, out;
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    memset(&sentinel, 0x5a, sizeof sentinel);
    out = sentinel;
    expect(rmgui_style_decode_kdl(text, strlen(text), 0, &out, error, sizeof error) == -1 &&
           strstr(error, needle) != NULL && memcmp(&sentinel, &out, sizeof out) == 0,
           what);
}

static int accepts(const char *text, rmgui_style_snapshot_t *out)
{
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    if (rmgui_style_decode_kdl(text, strlen(text), 0, out, error, sizeof error) == 0)
        return 1;
    fprintf(stderr, "decode: %s\n", error);
    return 0;
}

static void check_rejections(void)
{
    char *oversize = (char *)malloc(RMGUI_STYLE_DEFAULT_MAX_BYTES + 2u);
    rejects("schema 0\n", "schema 0 is rejected transactionally");
    rejects("schema 1\n", "schema 1 is rejected transactionally");
    rejects("schema 4\n", "schema 4 is rejected transactionally");
    rejects("template button { pad 8 }\n", "old template wrapper rejected");
    rejects("schema 2\ntemplate button { background raised }\n", "old template wrapper rejected in schema 2");
    rejects("schema 2\ntokens { spacing xs=3 }\n", "old tokens wrapper rejected");
    rejects("schema 2\nbutton { colors text=text }\n", "old colors wrapper rejected");
    rejects("schema 2\nbutton { pad-x 8 }\n", "old metric alias rejected");
    rejects("schema 2\nbutton { text-style button }\n", "old text style rejected");
    rejects("schema 2\nwindow { cursor-palette { \"1\" 0 0 0 255 } }\n", "desktop palette under window rejected");
    rejects("schema 2\ndesktop { cursor-palette-1 1 2 3 255 }\n", "flat palette rejected");
    rejects("schema 2\nbutton { spring-preset elastic }\n", "unknown spring rejected");
    rejects("schema 2\nbutton { press-shake-amplitude 33 }\n", "amplitude outside range rejected");
    rejects("schema 2\nbutton { press-shake-amplitude 0 }\n", "zero amplitude with live duration rejected");
    rejects("schema 2\nbutton { press-shake-duration-ms 0 }\n", "zero duration with live amplitude rejected");
    rejects("schema 2\nscheme \"nord\"\nscheme \"dracula\"\n", "duplicate schemes rejected");
    rejects("schema 2\ndesktop { cursor-palette { \"4\" 0 0 0 255 } }\n", "invalid palette index rejected");
    rejects("schema 2\nbutton { background 256 2 3 255 }\n", "invalid RGBA rejected");
    rejects("scheme \"nord\"\n", "missing schema rejected");
    rejects("schema 3\ntemplate button { pad 8 }\n", "old template wrapper rejected in schema 3");
    rejects("schema 3\nbutton { pad-x 8 }\n", "old metric alias rejected in schema 3");
    rejects("schema 3\nbutton { background 256 2 3 255 }\n", "invalid RGBA rejected in schema 3");
    /* Schema-2 documents keep their grammar and cannot spell the schema-3 additions. */
    rejects("schema 2\nprogress { min-length 24 }\n", "schema 2 rejects the PROGRESS class");
    rejects("schema 2\nscrollbar { arrow-size 14 }\n", "schema 2 rejects the SCROLLBAR class");
    rejects("schema 2\nwindow { title-height 20 }\n", "schema 2 rejects a new WINDOW row");
    rejects("schema 2\nwindow { shadow 0 0 0 128 }\n", "schema 2 rejects the window shadow colour");
    rejects("schema 2\nskins { }\n", "schema 2 rejects the skins node");
    rejects("schema 2\ncolors { background base00 }\n", "schema 2 rejects palette slot references");
    rejects("schema 2\ncolors { panel role-panel }\n", "schema 2 rejects palette role references");
    /* The plain decoder cannot return slots, roles or skins, so it names the asset entry point. */
    rejects_naming("schema 3\ncolors { background base00 }\n",
                   "rmgui_style_decode_with_assets_kdl",
                   "plain decoder refuses a slot reference and names the asset decoder");
    rejects_naming("schema 3\ncolors { panel role-panel }\n",
                   "rmgui_style_decode_with_assets_kdl",
                   "plain decoder refuses a role reference and names the asset decoder");
    rejects_naming("schema 3\nskins { }\n", "rmgui_style_decode_with_assets_kdl",
                   "plain decoder refuses a skins node and names the asset decoder");
    /* Schema-3 additions outside their declared ranges. */
    rejects("schema 3\nprogress { min-length 0 }\n", "progress min-length below 1 rejected");
    rejects("schema 3\nprogress { min-length 1025 }\n", "progress min-length above 1024 rejected");
    rejects("schema 3\nprogress { fill-mode 3 }\n", "progress fill-mode above 2 rejected");
    rejects("schema 3\nprogress {\n preferred-length 8\n min-length 9\n}\n",
            "progress preferred length below its minimum rejected");
    rejects("schema 3\nscrollbar { arrow-layout 4 }\n", "scrollbar arrow-layout above 3 rejected");
    rejects("schema 3\nscrollbar { track-action 2 }\n", "scrollbar track-action above 1 rejected");
    rejects("schema 3\nwindow { title-height 129 }\n", "window title-height above 128 rejected");
    rejects("schema 3\nwindow { controls-order 6 }\n", "window controls-order above 5 rejected");
    rejects("schema 3\nwindow { close-gap -2 }\n", "window close-gap below -1 rejected");
    rejects("schema 3\nwindow { shadow-blur 17 }\n", "window shadow-blur above 16 rejected");
    if (oversize == NULL) {
        expect(0, "oversize fixture allocation");
        return;
    }
    memset(oversize, ' ', RMGUI_STYLE_DEFAULT_MAX_BYTES + 1u);
    memcpy(oversize, "schema 3\n", 9);
    oversize[RMGUI_STYLE_DEFAULT_MAX_BYTES + 1u] = '\0';
    rejects(oversize, "oversize KDL rejected transactionally");
    memcpy(oversize, "schema 2\n", 9);
    rejects(oversize, "oversize schema-2 KDL rejected transactionally");
    free(oversize);
}

/* Schema-2 input keeps its meaning, schema-3 input adds rows, every writer emits schema 3. */
static void check_schema_versions(void)
{
    static const char *const old_documents[] = {
        "schema 2\n",
        "schema 2\nscheme \"nord\"\n",
        "schema 2\ncolors { accent 1 2 3 255 }\nbutton { background raised }\n",
        "schema 2\nwindow {\n title-extra-height 9\n border-width 3\n}\n",
        "schema 2\ndesktop { taskbar-button-gap 6 }\n",
    };
    static const char *const new_documents[] = {
        "schema 3\n",
        "schema 3\nprogress {\n min-length 30\n fill-mode 2\n}\n",
        "schema 3\nscrollbar {\n arrow-layout 1\n track-action 1\n}\n",
        "schema 3\nwindow {\n title-height 32\n controls-side 1\n controls-order 5\n title-button-alignment 1\n shadow 0 0 0 96\n}\n",
    };
    static char encoded[RMGUI_STYLE_DEFAULT_MAX_BYTES];
    char error[RMGUI_STYLE_ERROR_CAP];
    size_t i;
    for (i = 0; i < sizeof old_documents / sizeof old_documents[0]; ++i) {
        rmgui_style_snapshot_t decoded, again;
        size_t length;
        expect(accepts(old_documents[i], &decoded), "a schema-2 document still decodes");
        length = rmgui_style_encode_kdl(&decoded, encoded, sizeof encoded);
        expect(length > 0 && strncmp(encoded, "schema 3\n", 9) == 0,
               "a decoded schema-2 document encodes as schema 3");
        expect(rmgui_style_decode_kdl(encoded, length, 0, &again, error, sizeof error) == 0 &&
               rmgui_style_roundtrip_check(encoded, length, 0, &decoded, error, sizeof error) == 0,
               "the schema-3 encoding of a schema-2 document round-trips");
    }
    for (i = 0; i < sizeof new_documents / sizeof new_documents[0]; ++i) {
        rmgui_style_snapshot_t decoded;
        size_t length;
        expect(accepts(new_documents[i], &decoded), "a schema-3 document decodes");
        length = rmgui_style_encode_kdl(&decoded, encoded, sizeof encoded);
        expect(length > 0 && rmgui_style_roundtrip_check(encoded, length, 0, &decoded, error,
                                                         sizeof error) == 0,
               "a schema-3 document round-trips through its encoding");
    }
    {
        rmgui_style_snapshot_t explicit_old, explicit_new;
        expect(accepts("schema 2\n", &explicit_old) && accepts("schema 3\n", &explicit_new) &&
               memcmp(&explicit_old, &explicit_new, sizeof explicit_old) == 0,
               "schema 2 alone and schema 3 alone decode to the same builtin declaration");
    }
    expect(RMGUI_STYLE_SCHEMA_VERSION == 3u, "the schema version written is 3");
}

static void check_schema(void)
{
    static const size_t spans[RMGUI_STYLE_SECTION_COUNT] =
        {5, 3, 11, 21, 23, 20, 20, 23, 19, 24, 60, 29, 27, 31, 35, 30};
    static const size_t added[RMGUI_STYLE_SECTION_COUNT] =
        {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 24, 0, 0, 31, 35, 0};
    size_t i, j, sum = 0, added_sum = 0;
    expect(rmgui_style_schema_field_count() == 381, "381 schema rows");
    expect(sizeof ((rmgui_style_snapshot_t *)0)->token_ref == 384,
           "384 token reference slots");
    expect(RMGUI_STYLE_CLASS_COUNT == 12 && RMGUI_STYLE_SECTION_COUNT == 16,
           "twelve classes in sixteen sections");
    expect((int)RMGUI_STYLE_CLASS_PROGRESS == (int)RMGUI_STYLE_CLASS_CHART + 1 &&
           (int)RMGUI_STYLE_CLASS_SCROLLBAR == (int)RMGUI_STYLE_CLASS_PROGRESS + 1 &&
           (int)RMGUI_STYLE_SECTION_PROGRESS == (int)RMGUI_STYLE_SECTION_CHART + 1 &&
           (int)RMGUI_STYLE_SECTION_SCROLLBAR == (int)RMGUI_STYLE_SECTION_PROGRESS + 1 &&
           (int)RMGUI_STYLE_SECTION_DESKTOP == (int)RMGUI_STYLE_SECTION_SCROLLBAR + 1,
           "PROGRESS and SCROLLBAR follow CHART, before DESKTOP");
    expect(RMGUI_STYLE_STATE_FLAG_COUNT == 7u &&
           RMGUI_STYLE_STATE_DEFAULT == (1u << 5) && RMGUI_STYLE_STATE_INACTIVE == (1u << 6),
           "DEFAULT and INACTIVE append to the state bit set");
    for (i = 0; i < RMGUI_STYLE_SECTION_COUNT; ++i) {
        size_t n;
        const rmgui_style_field_t *rows = rmgui_style_schema_section_fields(
            (rmgui_style_section_t)i, &n);
        expect(rows != NULL && n == spans[i], "independent section span");
        sum += n;
        added_sum += added[i];
        for (j = 0; j < n && rows != NULL; ++j)
            expect(rows[j].section == i &&
                   rows + j == rmgui_style_schema_field(sum - n + j),
                   "section rows are contiguous across row 255");
    }
    expect(sum == 381, "section spans cover entire table");
    expect(added_sum == 90 && 291 + added_sum == sum,
           "WINDOW 24, PROGRESS 31 and SCROLLBAR 35 rows were added to the 291");
    for (i = 0; i < RMGUI_STYLE_CLASS_COUNT; ++i)
        expect(rmgui_style_schema_class_section((rmgui_style_class_t)i) ==
               (rmgui_style_section_t)(RMGUI_STYLE_SECTION_BUTTON + i),
               "each class maps to one template section");
    expect(field(RMGUI_STYLE_SECTION_WINDOW, "taskbar-button-gap") == NULL &&
           field(RMGUI_STYLE_SECTION_DESKTOP, "taskbar-button-gap") != NULL &&
           field(RMGUI_STYLE_SECTION_WINDOW, "card-close-size-pct") != NULL &&
           field(RMGUI_STYLE_SECTION_CHOICE, "text-disabled") != NULL &&
           field(RMGUI_STYLE_SECTION_DROPDOWN, "chevron") != NULL,
           "window/desktop split and explicit painted roles");
    expect(field(RMGUI_STYLE_SECTION_BUTTON, "pad-x") == NULL &&
           field(RMGUI_STYLE_SECTION_WINDOW, "card-close-face") == NULL,
           "removed aliases have no schema row");
    expect(field(RMGUI_STYLE_SECTION_WINDOW, "title-height") != NULL &&
           field(RMGUI_STYLE_SECTION_WINDOW, "title-button-inactive") != NULL &&
           field(RMGUI_STYLE_SECTION_WINDOW, "title-button-alignment") != NULL &&
           field(RMGUI_STYLE_SECTION_PROGRESS, "fill-mode") != NULL &&
           field(RMGUI_STYLE_SECTION_SCROLLBAR, "track-action") != NULL,
           "the added rows are addressable by section and name");
    for (i = 0; i < RMGUI_STYLE_CLASS_COUNT; ++i) {
        size_t n;
        const rmgui_style_field_t *rows = rmgui_style_schema_section_fields(
            rmgui_style_schema_class_section((rmgui_style_class_t)i), &n);
        expect(rows != NULL && n >= 11 &&
               strcmp(rmgui_style_field_name(&rows[n - 1]), "lift-shadow") == 0 &&
               strcmp(rmgui_style_field_name(&rows[n - 2]), "hover-glow") == 0 &&
               strcmp(rmgui_style_field_name(&rows[n - 3]), "spring-preset") == 0,
               "every class section ends in its eleven motion rows");
    }
}

static void check_chart(void)
{
    static const char *const tokens[] = {
        "accent", "focus", "text", "hover", "pressed", "raised"
    };
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    const rmgui_style_field_t *series =
        field(RMGUI_STYLE_SECTION_CHART, "series-0");
    rmgui_style_resolved_t rs;
    char error[RMGUI_STYLE_ERROR_CAP];
    size_t i;
    expect(series != NULL, "chart series schema rows exist");
    if (series == NULL)
        return;
    for (i = 0; i < 6; ++i)
        expect(rmgui_style_field_reference(&style, series + i) ==
               field(RMGUI_STYLE_SECTION_COLORS, tokens[i]),
               "builtin chart series follows its palette token");
    expect(rmgui_style_validate(&style, error, sizeof error) == 0 &&
           rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_CHART, 0, 14, 150, &rs) == 0,
           "chart builtin validates and resolves");
    if (rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_CHART, 0, 14, 150, &rs) != 0)
        return;
    expect(rs.padding_x == 12 && rs.padding_y == 6 &&
           same_color(rs.background, style.colors.background) &&
           same_color(rs.grid, style.colors.raised) &&
           same_color(rs.grid_strong, style.colors.border) &&
           same_color(rs.crosshair, style.colors.focus),
           "chart metrics and roles resolve at UI scale");
    for (i = 0; i < 6; ++i)
        expect(same_color(rs.series[i],
                          rmgui_style_field_color(&style, field(RMGUI_STYLE_SECTION_COLORS, tokens[i]))),
               "chart series colours resolve in palette order");
    style.font_size_delta.heading = 3;
    style.chart.axis_text_style = RMGUI_STYLE_TEXT_HEADING;
    expect(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_CHART, 0, 14, 100, &rs) == 0 &&
           rs.font_px == 17, "chart axis typography uses named heading delta");
    expect(rmgui_style_scheme_apply(&style, RMGUI_STYLE_SCHEME_AQUA) == 0 &&
           rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_CHART, 0, 14, 100, &rs) == 0 &&
           rmgui_style_field_reference(&style, field(RMGUI_STYLE_SECTION_CHART, "grid")) ==
               field(RMGUI_STYLE_SECTION_COLORS, "raised") &&
           same_color(rs.grid, style.colors.raised) &&
           same_color(rs.grid_strong, style.colors.border) &&
           rs.grid.r > rs.grid_strong.r && rs.grid.r < rs.background.r,
           "light chart grid follows the quieter surface role");
    for (i = 0; i < RMGUI_STYLE_SCHEME_COUNT; ++i) {
        int background, grid, zero;
        expect(rmgui_style_scheme_apply(&style, (rmgui_style_scheme_t)i) == 0 &&
               rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_CHART, 0, 14, 100, &rs) == 0,
               "every scheme resolves chart colours");
        background = (54 * rs.background.r + 183 * rs.background.g + 19 * rs.background.b) / 256;
        grid = (54 * rs.grid.r + 183 * rs.grid.g + 19 * rs.grid.b) / 256;
        zero = (54 * rs.grid_strong.r + 183 * rs.grid_strong.g + 19 * rs.grid_strong.b) / 256;
        expect(abs(grid - background) > 0 &&
               abs(grid - background) < abs(zero - background),
               "every scheme keeps grid rules quieter than the zero line");
    }
}

static char *encoded(const rmgui_style_snapshot_t *s, size_t *length)
{
    char *buffer;
    *length = rmgui_style_encode_kdl(s, NULL, 0);
    buffer = (char *)malloc(*length + 1u);
    if (buffer == NULL || rmgui_style_encode_kdl(s, buffer, *length + 1u) != *length) {
        free(buffer);
        return NULL;
    }
    return buffer;
}

static void check_reference_identity(void)
{
    const rmgui_style_field_t *button = field(RMGUI_STYLE_SECTION_BUTTON, "background");
    const rmgui_style_field_t *raised = field(RMGUI_STYLE_SECTION_COLORS, "raised");
    const rmgui_style_field_t *padding = field(RMGUI_STYLE_SECTION_BUTTON, "padding-x");
    const rmgui_style_field_t *md = field(RMGUI_STYLE_SECTION_SPACING, "md");
    const rmgui_style_field_t *glow = field(RMGUI_STYLE_SECTION_BUTTON, "hover-glow");
    const rmgui_style_field_t *focus = field(RMGUI_STYLE_SECTION_COLORS, "focus");
    const rmgui_style_field_t *palette = field(RMGUI_STYLE_SECTION_DESKTOP, "cursor-palette-2");
    const rmgui_style_field_t *accent = field(RMGUI_STYLE_SECTION_COLORS, "accent");
    rmgui_style_snapshot_t literal = *rmgui_style_builtin(), linked, decoded;
    rmgui_style_resolved_t a, b;
    rmgui_color_t changed = {12, 220, 35, 255};
    char error[RMGUI_STYLE_ERROR_CAP];
    char *literal_text, *linked_text;
    size_t literal_len, linked_len;
    if (!button || !raised || !padding || !md || !glow || !focus ||
        !palette || !accent) {
        expect(0, "all reference rows and indexed palette exist");
        return;
    }
    (void)rmgui_style_field_set_color(&literal, button, rmgui_style_field_color(&literal, raised));
    (void)rmgui_style_field_set_color(&literal, palette,
                                     rmgui_style_field_color(&literal, accent));
    linked = literal;
    expect(rmgui_style_field_set_reference(&linked, button, raised) == 0 &&
           rmgui_style_field_set_reference(&linked, padding, md) == 0 &&
           rmgui_style_field_set_reference(&linked, glow, focus) == 0 &&
           rmgui_style_field_set_reference(&linked, palette, accent) == 0,
           "colour, metric and motion colours link to matching tokens");
    expect(rmgui_style_field_reference(&literal, button) == NULL &&
           rmgui_style_field_reference(&linked, button) == raised &&
           same_color(rmgui_style_field_color(&literal, button),
                      rmgui_style_field_color(&linked, button)),
           "equal effective colours retain distinct literal/reference identities");
    literal_text = encoded(&literal, &literal_len);
    linked_text = encoded(&linked, &linked_len);
    expect(literal_text != NULL && linked_text != NULL, "reference KDL allocation");
    if (literal_text && linked_text) {
        expect(literal_len != linked_len || strcmp(literal_text, linked_text) != 0,
               "equal RGBA encodes differently from named reference");
        expect(rmgui_style_decode_kdl(literal_text, literal_len, 0, &decoded, error,
                                      sizeof error) == 0 &&
               rmgui_style_field_reference(&decoded, button) == NULL,
               "literal remains literal through codec");
        expect(rmgui_style_decode_kdl(linked_text, linked_len, 0, &decoded, error,
                                      sizeof error) == 0 &&
               rmgui_style_field_reference(&decoded, button) == raised &&
               rmgui_style_field_reference(&decoded, padding) == md &&
               rmgui_style_field_reference(&decoded, glow) == focus &&
               rmgui_style_field_reference(&decoded, palette) == accent,
               "three reference kinds survive codec");
    }
    free(literal_text);
    free(linked_text);
    (void)rmgui_style_field_set_color(&linked, raised, changed);
    expect(rmgui_style_resolve(&linked, RMGUI_STYLE_CLASS_BUTTON, 0, 14, 100, &b) == 0 &&
           rmgui_style_resolve(&literal, RMGUI_STYLE_CLASS_BUTTON, 0, 14, 100, &a) == 0 &&
           same_color(b.background, changed) && !same_color(a.background, changed),
           "token mutation paints linked row but not literal override");
    {
        rmgui_desktop_style_resolved_t linked_desktop, literal_desktop;
        const rmgui_color_t new_accent = {201, 41, 91, 255};
        (void)rmgui_style_field_set_color(&linked, accent, new_accent);
        expect(rmgui_style_resolve_desktop(&linked, 100, &linked_desktop) == 0 &&
               rmgui_style_resolve_desktop(&literal, 100, &literal_desktop) == 0 &&
               memcmp(linked_desktop.cursor_palette[2], &new_accent, 4) == 0 &&
               memcmp(literal_desktop.cursor_palette[2], &new_accent, 4) != 0,
               "palette reference follows token while equal literal palette does not");
    }
    (void)rmgui_style_scheme_apply(&literal, RMGUI_STYLE_SCHEME_NORD);
    (void)rmgui_style_scheme_apply(&linked, RMGUI_STYLE_SCHEME_NORD);
    expect(rmgui_style_field_reference(&linked, button) == raised &&
           rmgui_style_field_reference(&literal, button) == NULL &&
           same_color(rmgui_style_field_color(&literal, button),
                      rmgui_style_field_color(rmgui_style_builtin(), raised)) &&
           !same_color(rmgui_style_field_color(&linked, button),
                       rmgui_style_field_color(&literal, button)),
           "scheme switch preserves literal override and changes linked colour");
    (void)rmgui_style_field_set_color(&linked, button,
                                     rmgui_style_field_color(&linked, button));
    expect(rmgui_style_field_reference(&linked, button) == NULL,
           "equal-effective-value literal assignment unlinks");
    (void)rmgui_style_field_set_int(&linked, padding,
                                   rmgui_style_field_int(&linked, padding));
    expect(rmgui_style_field_reference(&linked, padding) == NULL,
           "equal-effective-value metric assignment unlinks");
    expect(palette->kind == RMGUI_STYLE_FIELD_KIND_COLOR &&
           palette->section == RMGUI_STYLE_SECTION_DESKTOP,
           "indexed palette lives in desktop schema");
}

static double luminance(rmgui_color_t color)
{
    const unsigned char rgb[3] = {color.r, color.g, color.b};
    double linear[3];
    int i;
    for (i = 0; i < 3; ++i) {
        double v = rgb[i] / 255.0;
        linear[i] = v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
    }
    return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2];
}

static double contrast(rmgui_color_t a, rmgui_color_t b)
{
    double first = luminance(a), second = luminance(b);
    return first > second ? (first + 0.05) / (second + 0.05)
                          : (second + 0.05) / (first + 0.05);
}

static void check_palette_contrast(void)
{
    int scheme, role;
    for (scheme = 0; scheme < RMGUI_STYLE_SCHEME_COUNT; ++scheme) {
        rmgui_style_snapshot_t style = *rmgui_style_builtin();
        rmgui_style_resolved_t window;
        rmgui_desktop_style_resolved_t desktop;
        const char *name = rmgui_style_scheme_name((rmgui_style_scheme_t)scheme);
        expect(rmgui_style_scheme_apply(&style, (rmgui_style_scheme_t)scheme) == 0 &&
               rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_WINDOW, 0, 14, 100,
                                   &window) == 0 &&
               rmgui_style_resolve_desktop(&style, 100, &desktop) == 0,
               "scheme window and desktop colours resolve");
        if (contrast(window.text, window.title_top) < 4.5 ||
            contrast(window.text, window.title_bottom) < 4.5 ||
            (scheme != RMGUI_STYLE_SCHEME_DEFAULT &&
             (contrast(style.colors.text, desktop.taskbar_top) < 4.5 ||
              contrast(style.colors.text, desktop.taskbar_middle) < 4.5 ||
              contrast(style.colors.text, desktop.taskbar_bottom) < 4.5)))
            expect(0, name);
        for (role = 0; role < RMGUI_STYLE_SYNTAX_COUNT; ++role) {
            rmgui_color_t syntax;
            if (rmgui_style_scheme_syntax((rmgui_style_scheme_t)scheme,
                                          (rmgui_style_syntax_t)role, &syntax) != 0) {
                expect(0, "scheme syntax role resolves");
                continue;
            }
            expect(syntax.a == 255 &&
                   contrast(syntax, style.colors.background) >=
                       (role == RMGUI_STYLE_SYNTAX_COMMENT ? 3.0 : 4.5),
                   "syntax ink contrasts with scheme background");
            if (role == RMGUI_STYLE_SYNTAX_PLAIN)
                expect(same_color(syntax, style.colors.text),
                       "plain syntax equals current scheme text");
            else if (role != RMGUI_STYLE_SYNTAX_PUNCTUATION)
                expect(!same_color(syntax, style.colors.text),
                       "non-punctuation syntax role differs from plain text");
        }
    }
}

/* The ten builtin palettes carry the exact scheme overlays: applying one over
 * the builtin gives the scheme's own eleven colours, and its syntax overlay is
 * the scheme's own syntax colour, channel for channel. */
static void check_palette_overlays(void)
{
    int scheme, role;
    for (scheme = 0; scheme < RMGUI_STYLE_SCHEME_COUNT; ++scheme) {
        rmgui_style_palette_t palette;
        rmgui_style_snapshot_t by_scheme = *rmgui_style_builtin();
        rmgui_style_snapshot_t by_palette = *rmgui_style_builtin();
        rmgui_style_palette_refs_t refs;
        const rmgui_style_colors_t *a = &by_scheme.colors, *b;
        memset(&refs, 0, sizeof refs);
        for (role = 0; role < RMGUI_STYLE_ROLE_COUNT; ++role)
            refs.roles[role].kind = RMGUI_STYLE_PALETTE_ROLE;
        expect(rmgui_style_palette_builtin((rmgui_style_scheme_t)scheme, &palette) == 0 &&
               rmgui_style_scheme_apply(&by_scheme, (rmgui_style_scheme_t)scheme) == 0 &&
               rmgui_style_palette_apply(&by_palette, &palette, &refs) == 0,
               "builtin palette and scheme apply");
        b = &by_palette.colors;
        expect(palette.role_mask == (1u << RMGUI_STYLE_ROLE_COUNT) - 1u &&
               palette.syntax_mask == 0x1feu,
               "builtin palettes carry all eleven role and eight syntax overlays");
        expect(same_color(a->background, b->background) && same_color(a->panel, b->panel) &&
               same_color(a->raised, b->raised) && same_color(a->hover, b->hover) &&
               same_color(a->pressed, b->pressed) && same_color(a->text, b->text) &&
               same_color(a->text_muted, b->text_muted) && same_color(a->border, b->border) &&
               same_color(a->border_strong, b->border_strong) &&
               same_color(a->accent, b->accent) && same_color(a->focus, b->focus),
               "role overlays equal the scheme's eleven colours");
        for (role = 0; role < RMGUI_STYLE_SYNTAX_COUNT; ++role) {
            rmgui_color_t old_ink, new_ink;
            expect(rmgui_style_scheme_syntax((rmgui_style_scheme_t)scheme,
                                             (rmgui_style_syntax_t)role, &old_ink) == 0 &&
                   rmgui_style_palette_syntax(&palette, (rmgui_style_syntax_t)role,
                                              &new_ink) == 0 &&
                   same_color(old_ink, new_ink),
                   "syntax overlay equals the scheme's syntax colour");
        }
    }
}

static void check_scheme_precedence(void)
{
    const char *first = "schema 2\ncolors { accent 1 2 3 255 }\nscheme \"nord\"\n";
    const char *last = "schema 2\nscheme \"nord\"\ncolors { accent 1 2 3 255 }\n";
    char error[RMGUI_STYLE_ERROR_CAP];
    rmgui_style_snapshot_t a, b;
    int s;
    expect(rmgui_style_decode_kdl(first, strlen(first), 0, &a, error, sizeof error) == 0 &&
           rmgui_style_decode_kdl(last, strlen(last), 0, &b, error, sizeof error) == 0 &&
           memcmp(&a, &b, sizeof a) == 0 &&
           same_color(a.colors.accent, (rmgui_color_t){1, 2, 3, 255}) &&
           a.scheme == RMGUI_STYLE_SCHEME_NORD,
           "scheme ordering does not overwrite explicit token override");
    for (s = 0; s < RMGUI_STYLE_SCHEME_COUNT; ++s) {
        rmgui_style_snapshot_t style = *rmgui_style_builtin();
        rmgui_style_snapshot_t other = style;
        expect(rmgui_style_scheme_name((rmgui_style_scheme_t)s) != NULL &&
               rmgui_style_scheme_apply(&style, (rmgui_style_scheme_t)s) == 0 &&
               rmgui_style_validate(&style, error, sizeof error) == 0,
               "named scheme validates");
        if (s != RMGUI_STYLE_SCHEME_DEFAULT)
            expect(!same_color(style.colors.background, other.colors.background) ||
                   !same_color(style.colors.focus, other.colors.focus) ||
                   !same_color(style.colors.text, other.colors.text),
                   "scheme changes a palette colour");
    }
    {
        rmgui_style_snapshot_t style = *rmgui_style_builtin(), saved;
        const rmgui_style_field_t *button = field(RMGUI_STYLE_SECTION_BUTTON, "background");
        (void)rmgui_style_field_set_color(&style, button, (rmgui_color_t){7, 8, 9, 255});
        saved = style;
        expect(rmgui_style_scheme_apply(&style, RMGUI_STYLE_SCHEME_DRACULA) == 0 &&
               rmgui_style_scheme_apply(&style, RMGUI_STYLE_SCHEME_DEFAULT) == 0 &&
               same_color(rmgui_style_field_color(&style, button),
                          rmgui_style_field_color(&saved, button)),
               "DEFAULT restores palette without erasing authored literal");
    }
    {
        rmgui_style_snapshot_t style = *rmgui_style_builtin();
        rmgui_style_resolved_t window;
        rmgui_desktop_style_resolved_t desktop;
        const rmgui_style_field_t *title = field(RMGUI_STYLE_SECTION_WINDOW, "title-top");
        const rmgui_style_field_t *shell = field(RMGUI_STYLE_SECTION_DESKTOP, "background");
        const rmgui_style_field_t *panel = field(RMGUI_STYLE_SECTION_COLORS, "panel");
        const rmgui_style_field_t *background = field(RMGUI_STYLE_SECTION_COLORS, "background");
        const rmgui_color_t cyan = {4, 202, 207, 255};
        const rmgui_color_t pink = {223, 17, 131, 255};
        if (!title || !shell || !panel || !background) {
            expect(0, "window and desktop colour rows exist");
            return;
        }
        (void)rmgui_style_field_set_color(&style, panel, cyan);
        (void)rmgui_style_field_set_color(&style, background, pink);
        expect(rmgui_style_field_set_reference(&style, title, panel) == 0 &&
               rmgui_style_field_set_reference(&style, shell, background) == 0 &&
               rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_WINDOW, 0, 14, 100,
                                   &window) == 0 &&
               rmgui_style_resolve_desktop(&style, 100, &desktop) == 0 &&
               same_color(window.title_top, cyan) &&
               same_color(window.background, pink) &&
               same_color(desktop.background, pink),
               "window title reads panel while content and desktop read background");
    }
}

static void check_motion(void)
{
    static const char *names[] = {"button", "dropdown", "slider", "choice",
        "list-row", "text-field", "tab", "window", "context-menu", "chart",
        "progress", "scrollbar"};
    static const char *presets[] = {"balanced", "springy", "soft"};
    char text[8192], error[RMGUI_STYLE_ERROR_CAP];
    size_t used = (size_t)snprintf(text, sizeof text, "schema 3\n");
    int i, scale;
    rmgui_style_snapshot_t style;
    for (i = 0; i < RMGUI_STYLE_CLASS_COUNT; ++i) {
        int len = snprintf(text + used, sizeof text - used,
            "%s { press-shake-amplitude %d\n press-shake-duration-ms %d\n"
            " refusal-shake-amplitude %d\n refusal-shake-duration-ms %d\n"
            " press-pop-scale-pct 106\n hover-glow-blur 7\n hover-glow 15 25 35 255\n"
            " lift-scale-pct 109\n lift-shadow-blur 6\n spring-preset %s\n}\n",
            names[i], i + 1, 101 + i, i + 2, 201 + i, presets[i % 3]);
        if (len < 0 || (size_t)len >= sizeof text - used) {
            expect(0, "motion declaration fits buffer");
            return;
        }
        used += (size_t)len;
    }
    if (rmgui_style_decode_kdl(text, used, 0, &style, error, sizeof error) != 0) {
        fprintf(stderr, "motion decode: %s\n", error);
        expect(0, "distinct twelve-class motion declaration decodes");
        return;
    }
    for (i = 0; i < RMGUI_STYLE_CLASS_COUNT; ++i)
        for (scale = 100; scale <= 400; scale *= 2) {
            rmgui_style_resolved_t rs;
            expect(rmgui_style_resolve(&style, (rmgui_style_class_t)i, 0,
                                       14, scale, &rs) == 0 &&
                   rs.motion.press_shake_amplitude_px == (i + 1) * scale / 100 &&
                   rs.motion.refusal_shake_amplitude_px == (i + 2) * scale / 100 &&
                   rs.motion.press_shake_duration_ms == 101 + i &&
                   rs.motion.refusal_shake_duration_ms == 201 + i &&
                   rs.motion.hover_glow_blur_px == (7 * scale / 100) &&
                   rs.motion.press_pop_scale_q16 == (106 * 65536 + 50) / 100 &&
                   rs.motion.lift_scale_q16 == (109 * 65536 + 50) / 100 &&
                   same_color(rs.motion.hover_glow, (rmgui_color_t){15, 25, 35, 255}),
                   "authored class motion scales px, clamps blur, preserves time and fixed-point scale");
        }
    {
        rmgui_style_resolved_t springs[3];
        for (i = 0; i < 3; ++i)
            if (rmgui_style_resolve(&style, (rmgui_style_class_t)i, 0, 14,
                                    100, &springs[i]) != 0) {
                expect(0, "spring preset class resolves");
                return;
            }
        expect(springs[0].motion.spring_stiffness != springs[1].motion.spring_stiffness ||
               springs[0].motion.spring_damping != springs[1].motion.spring_damping,
               "springy differs from balanced");
        expect(springs[1].motion.spring_stiffness != springs[2].motion.spring_stiffness ||
               springs[1].motion.spring_damping != springs[2].motion.spring_damping,
               "soft differs from springy");
    }
}

static void check_card_percentages(void)
{
    const rmgui_style_snapshot_t *style = rmgui_style_builtin();
    rmgui_window_frame_window_decl_t windows[1] = {0};
    rmgui_window_frame_decl_t request = {.windows = windows};
    rmgui_window_frame_catalog_t catalog = {
        .windows = (rmgui_window_frame_window_t[1]){0}, .window_capacity = 1,
        .tray_cells = (rmgui_rect_t[3]){{0}}, .tray_capacity = 3
    }, sentinel;
    int scale;
    request.desktop = (rmgui_rect_t){0, 0, 2000, 1500};
    request.window_count = 1;
    request.windows[0].kind = RMGUI_WINDOW_FRAME_KIND_CARD;
    request.windows[0].flags = RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_RESIZABLE;
    request.windows[0].frame = (rmgui_rect_t){10, 10, 793, 500};
    for (scale = 100; scale <= 200; scale *= 2) {
        rmgui_style_resolved_t window;
        rmgui_desktop_style_resolved_t desktop;
        rmgui_window_frame_metrics_t metrics;
        rmgui_window_frame_window_t *card;
        int width = 793 * scale / 100, height = 500 * scale / 100;
        if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_WINDOW, 0, 14, scale,
                                &window) != 0 ||
            rmgui_style_resolve_desktop(style, scale, &desktop) != 0) {
            expect(0, "window and desktop resolve at both card scales");
            return;
        }
        rmgui_window_frame_metrics(&window, &desktop, 40, 40, 16, 16, &metrics);
        request.metrics = metrics;
        request.windows[0].frame.w = width;
        request.windows[0].frame.h = height;
        if (rmgui_window_frame_catalog(&request, &catalog) != 0) {
            expect(0, "card catalog arranges at both scales");
            return;
        }
        card = &catalog.windows[0];
        expect(metrics.card_close_margin_right_pct == 1 &&
               metrics.card_close_size_pct == 6 &&
               card->close_button.w == (height * 6 + 50) / 100 &&
               card->close_button.x == 10 + width - (width + 50) / 100 -
                                       (height * 6 + 50) / 100,
               "CARD percentages use actual rect pixels exactly once at 100/200%");
    }
    sentinel = catalog;
    request.windows[0].frame = (rmgui_rect_t){10, 10, 10, 500};
    expect(rmgui_window_frame_catalog(&request, &catalog) == -1 &&
           memcmp(&catalog, &sentinel, sizeof catalog) == 0,
           "skinny card refuses without altering destination");
    request.windows[0].frame = (rmgui_rect_t){INT_MAX - 10, 10, 793, 500};
    expect(rmgui_window_frame_catalog(&request, &catalog) == -1 &&
           memcmp(&catalog, &sentinel, sizeof catalog) == 0,
           "overflowing card refuses without altering destination");
}

static void check_null_fb(void)
{
    static const rmgui_draw_vgrad_stop_t stops[2] = {{0, {10, 20, 30, 255}},
                                                     {3, {200, 100, 50, 255}}};
    const rmgui_color_t ink = {255, 255, 255, 255};
    const rmgui_color_t dark = {0, 0, 0, 255};
    const rmgui_rect_t all = {0, 0, 4, 4};
    uint8_t pattern[4 * 4 * RMGUI_FB_BYTES_PER_PIXEL];
    rmgui_fb_t ref = {0, 0, NULL};
    size_t i;

    if (rmgui_fb_alloc(&ref, 4, 4) != 0) {
        expect(0, "a 4x4 reference framebuffer allocates");
        return;
    }
    for (i = 0; i < sizeof pattern; ++i)
        ref.pixels[i] = (uint8_t)(i * 7u + 3u);
    memcpy(pattern, ref.pixels, sizeof pattern);

    rmgui_draw_pixel(NULL, 1, 1, ink);
    rmgui_draw_hline(NULL, 0, 1, 4, ink);
    rmgui_draw_vline(NULL, 1, 0, 4, ink);
    rmgui_draw_rect(NULL, all, ink);
    rmgui_draw_fill_rect(NULL, all, ink);
    rmgui_draw_fill_rounded(NULL, all, 2, ink);
    rmgui_draw_line(NULL, 0, 0, 3, 3, ink);
    rmgui_draw_vgrad(NULL, all, stops, 2);
    rmgui_draw_bevel_raised(NULL, all, ink, dark);
    rmgui_draw_bevel_recessed(NULL, all, ink, dark);
    rmgui_fb_clear(NULL, ink);
    rmgui_fb_fill_rect(NULL, all, ink);
    rmgui_fb_blit(NULL, &ref, 0, 0);
    rmgui_fb_blit_scaled(NULL, &ref, 0, 0, 2);
    rmgui_fb_blit_stretch(NULL, &ref, all);
    rmgui_fb_blit(&ref, NULL, 0, 0);
    rmgui_fb_blit_scaled(&ref, NULL, 0, 0, 2);
    rmgui_fb_blit_stretch(&ref, NULL, all);
    expect(memcmp(ref.pixels, pattern, sizeof pattern) == 0,
           "blits from a NULL source leave the destination unchanged");
    expect(rmgui_fb_alloc(NULL, 4, 4) == -1, "rmgui_fb_alloc refuses NULL");
    expect(rmgui_fb_resize(NULL, 4, 4) == -1, "rmgui_fb_resize refuses NULL");
    rmgui_fb_free(NULL);
    rmgui_fb_free(&ref);
}

static int measure_face(const void *ud, const char *text, int px, int max_w, int *w, int *h)
{
    int width = (int)strlen(text) * *(const int *)ud;
    (void)px;
    *h = 10;
    if (max_w > 0 && width > max_w) {
        *h *= (width + max_w - 1) / max_w;
        width = max_w;
    }
    *w = width;
    return 0;
}

static void check_node_text_userdata(void)
{
    static rmgui_layout_t kernel;
    static RMGUI_LAYOUT_STORAGE(storage, 3, 0, 0, 0, 128, 64, 8);
    static const int narrow = 4, wide = 8, fallback = 6;
    rmgui_layout_node_t n = {0}, got;
    const rmgui_layout_snapshot_node_t *a, *b;
    size_t root = 0, first = 0, second = 0;
    expect(rmgui_layout_init(&kernel, &storage.storage) == 0, "caller storage accepted");
    rmgui_layout_set_text_measure(&kernel, measure_face, &fallback);
    n.id = 1; n.kind = RMGUI_LAYOUT_NODE_KIND_HBOX;
    expect(rmgui_layout_add_root(&kernel, &n, &root) == 0, "text face root declared");
    n.id = 2; n.kind = RMGUI_LAYOUT_NODE_KIND_TEXT;
    n.text = "same"; n.font_px = 12; n.text_measure_userdata = &narrow;
    expect(rmgui_layout_add_child(&kernel, root, &n, &first) == 0,
           "per-node text userdata accepted by installed archive");
    n.id = 3; n.text_measure_userdata = &wide;
    expect(rmgui_layout_add_child(&kernel, root, &n, &second) == 0,
           "second text face declared");
    expect(rmgui_layout_arrange(&kernel, root, (rmgui_rect_t){0, 0, 100, 30}) == 0,
           "mixed text faces arranged");
    a = rmgui_layout_snapshot_node(&kernel, first);
    b = rmgui_layout_snapshot_node(&kernel, second);
    expect(a && b && a->rect.w == 16 && b->rect.w == 32 && b->rect.x == 16,
           "identical text and size use distinct face metrics");
    expect(rmgui_layout_node_get(&kernel, first, &got) == 0 &&
           got.text_measure_userdata == &narrow, "text userdata roundtrip");
    n.id = 2; n.text_measure_userdata = NULL;
    expect(rmgui_layout_update(&kernel, first, &n) == 0, "text face override removed");
    expect(rmgui_layout_arrange(&kernel, root, (rmgui_rect_t){0, 0, 100, 30}) == 0,
           "text face pointer update arranged");
    a = rmgui_layout_snapshot_node(&kernel, first);
    b = rmgui_layout_snapshot_node(&kernel, second);
    expect(a && b && a->rect.w == 24 && b->rect.w == 32 && b->rect.x == 24,
           "NULL uses kernel userdata and invalidates ancestor arrangement");
}

int main(void)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_style_resolved_t rs;
    char error[RMGUI_STYLE_ERROR_CAP];
    expect(rmgui_abi_version() == RMGUI_ABI_VERSION, "archive ABI matches headers");
    expect(strcmp(rmgui_version(), RMGUI_VERSION_STRING) == 0,
           "archive version matches headers");
    expect(RMGUI_VERSION_MAJOR != 0 || RMGUI_VERSION_MINOR == RMGUI_ABI_VERSION,
           "MINOR tracks the ABI while MAJOR is 0");
    check_schema();
    check_schema_versions();
    check_chart();
    check_rejections();
    style.font_size_delta.control = -2;
    expect(rmgui_style_validate(&style, error, sizeof error) == 0 &&
           rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_BUTTON, 0, 14, 100, &rs) == 0 &&
           rs.font_px == 12, "negative font size delta resolves");
    check_reference_identity();
    check_scheme_precedence();
    check_palette_contrast();
    check_palette_overlays();
    check_motion();
    check_card_percentages();
    check_null_fb();
    check_node_text_userdata();
    if (failures)
        return 1;
    printf("consumer: rmgui %s ABI %d; schema-3 contract, schema-2 input PASS\n",
           rmgui_version(), rmgui_abi_version());
    return 0;
}
