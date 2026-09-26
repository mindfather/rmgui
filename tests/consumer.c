/*
 * A consumer that knows only the installed umbrella header and the link
 * contract `librmgui.a libckdl.a -lm`: the archive reports the version and
 * ABI generation of the headers it was staged with, the style engine keeps
 * its declaration contract (decode rejects unknown keys and out-of-range
 * values without touching the destination; a valid negative typography
 * delta resolves), every built-in colour scheme keeps its contract (see
 * check_schemes), and every framebuffer and draw primitive refuses a NULL
 * framebuffer without writing anything.
 */
#include "rmgui/rmgui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* Decoding `text` fails, names the failure, and leaves `*out` unchanged. */
static void expect_rejected(const char *text, const char *what)
{
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    rmgui_style_snapshot_t out;
    rmgui_style_snapshot_t sentinel;
    int rc;
    memset(&sentinel, 0x5a, sizeof sentinel);
    out = sentinel;
    rc = rmgui_style_decode_kdl(text, strlen(text), &out, error, sizeof error);
    expect(rc == -1 && error[0] != '\0' &&
               memcmp(&out, &sentinel, sizeof out) == 0,
           what, error);
}

/* Decoding `text` fails with an error that contains `needle`. */
static void expect_rejected_naming(const char *text, const char *needle,
                                   const char *what)
{
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    rmgui_style_snapshot_t out = *rmgui_style_builtin();
    expect(rmgui_style_decode_kdl(text, strlen(text), &out, error,
                                  sizeof error) == -1 &&
               strstr(error, needle) != NULL,
           what, error);
}

/* ------------------------------------------------------------ schemes */

/* WCAG 2.x relative luminance of an opaque sRGB colour. */
static double luminance(rmgui_color_t c)
{
    const uint8_t rgb[3] = {c.r, c.g, c.b};
    double linear[3];
    int i;
    for (i = 0; i < 3; ++i) {
        double v = rgb[i] / 255.0;
        linear[i] = v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4);
    }
    return 0.2126 * linear[0] + 0.7152 * linear[1] + 0.0722 * linear[2];
}

/* WCAG 2.x contrast ratio, 1..21. */
static double contrast(rmgui_color_t a, rmgui_color_t b)
{
    double la = luminance(a);
    double lb = luminance(b);
    return la > lb ? (la + 0.05) / (lb + 0.05) : (lb + 0.05) / (la + 0.05);
}

/*
 * Thresholds: text on the face it is painted on meets WCAG 2.x SC 1.4.3
 * (4.5:1, normal-size text: every painter here draws body-size text), and a
 * focus stroke meets SC 1.4.11 non-text contrast (3:1) against the face it
 * outlines, the adjacent colour a keyboard user must tell it from.
 */
#define TEXT_CONTRAST 4.5
#define FOCUS_CONTRAST 3.0

typedef struct {
    int failures;
    char first[RMGUI_STYLE_ERROR_CAP];
} legibility_t;

static void judge(legibility_t *v, double ratio, double minimum,
                  const char *what, rmgui_style_class_t class_id,
                  rmgui_style_states_t states)
{
    if (ratio >= minimum)
        return;
    if (v->failures++ == 0)
        (void)snprintf(v->first, sizeof v->first,
                       "%s class %d states %u: %.2f < %.1f", what, (int)class_id,
                       states, ratio, minimum);
}

/* The classes whose FOCUSED state strokes the focus colour. */
static int strokes_focus(rmgui_style_class_t class_id)
{
    return class_id != RMGUI_STYLE_CLASS_WINDOW_FRAME &&
           class_id != RMGUI_STYLE_CLASS_CONTEXT_MENU;
}

/*
 * Every class at every state set without DISABLED: the resolved text on the
 * resolved face, and (where FOCUSED strokes it) the focus stroke on the
 * face. `derived` adds what the builtin does not promise: a focused BUTTON
 * that shows it (the builtin's button focus is its border by design), the
 * dim text on the ground, the card caption on the control face, and the
 * window chrome's text on every ground it is painted over.
 */
static legibility_t legibility(const rmgui_style_snapshot_t *s, int derived)
{
    legibility_t v;
    int c;
    rmgui_style_states_t states;
    memset(&v, 0, sizeof v);
    for (c = 0; c < (int)RMGUI_STYLE_CLASS_COUNT; ++c) {
        rmgui_style_class_t class_id = (rmgui_style_class_t)c;
        for (states = 0; states <= RMGUI_STYLE_STATE_ALL; ++states) {
            rmgui_style_resolved_t rs;
            if ((states & RMGUI_STYLE_STATE_DISABLED) != 0u)
                continue;
            if (rmgui_style_resolve(s, class_id, states, 14, 100, &rs) != 0) {
                judge(&v, 0.0, 1.0, "resolve", class_id, states);
                continue;
            }
            judge(&v, contrast(rs.text, rs.face), TEXT_CONTRAST, "text/face",
                  class_id, states);
            if ((states & RMGUI_STYLE_STATE_FOCUSED) != 0u &&
                strokes_focus(class_id) &&
                (derived || class_id != RMGUI_STYLE_CLASS_BUTTON))
                judge(&v, contrast(rs.border, rs.face), FOCUS_CONTRAST,
                      "focus/face", class_id, states);
            if (derived && class_id == RMGUI_STYLE_CLASS_WINDOW_FRAME) {
                judge(&v, contrast(rs.text, rs.fill), TEXT_CONTRAST,
                      "title text/title_bot", class_id, states);
                judge(&v, contrast(rs.text, rs.tab_face), TEXT_CONTRAST,
                      "taskbar text/tab_face", class_id, states);
                judge(&v, contrast(rs.text, rs.taskbar_top), TEXT_CONTRAST,
                      "clock/taskbar_top", class_id, states);
                judge(&v, contrast(rs.text, rs.taskbar_mid), TEXT_CONTRAST,
                      "clock/taskbar_mid", class_id, states);
                judge(&v, contrast(rs.text, rs.taskbar_bot), TEXT_CONTRAST,
                      "clock/taskbar_bot", class_id, states);
                judge(&v, contrast(s->colors.text, rs.button_face),
                      TEXT_CONTRAST, "card caption/control_face", class_id,
                      states);
            }
        }
    }
    if (derived)
        judge(&v, contrast(s->colors.text_dim, s->colors.surface),
              TEXT_CONTRAST, "text_dim/surface", RMGUI_STYLE_CLASS_COUNT, 0u);
    return v;
}

/* A copy of the builtin with `scheme` applied. */
static rmgui_style_snapshot_t schemed(rmgui_style_scheme_t scheme)
{
    rmgui_style_snapshot_t s = *rmgui_style_builtin();
    expect(rmgui_style_scheme_apply(&s, scheme) == 0, "a scheme applies",
           rmgui_style_scheme_name(scheme));
    return s;
}

/* Sets every COLOR row named `field` (in any section) to `color`. */
static void set_rows(rmgui_style_snapshot_t *s, const char *field,
                     rmgui_color_t color)
{
    size_t i;
    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR &&
            strcmp(rmgui_style_field_name(row), field) == 0)
            (void)rmgui_style_field_set_color(s, row, color);
    }
}

/* Names: total over the enum, distinct kebab spellings, NULL outside it. */
static void check_scheme_names(void)
{
    int a;
    int b;
    for (a = 0; a < (int)RMGUI_STYLE_SCHEME_COUNT; ++a) {
        const char *name = rmgui_style_scheme_name((rmgui_style_scheme_t)a);
        expect(name != NULL && name[0] != '\0' &&
                   strspn(name, "abcdefghijklmnopqrstuvwxyz-") == strlen(name),
               "every scheme has a lower-case kebab name", name ? name : "NULL");
        for (b = 0; name != NULL && b < a; ++b)
            expect(strcmp(name, rmgui_style_scheme_name((rmgui_style_scheme_t)b)) != 0,
                   "scheme names are distinct", name);
    }
    expect(strcmp(rmgui_style_scheme_name(RMGUI_STYLE_SCHEME_DEFAULT), "default") == 0 &&
               strcmp(rmgui_style_scheme_name(RMGUI_STYLE_SCHEME_GRUVBOX_DARK),
                      "gruvbox-dark") == 0,
           "scheme names are the documented spellings", "");
    expect(rmgui_style_scheme_name(RMGUI_STYLE_SCHEME_COUNT) == NULL &&
               rmgui_style_scheme_name((rmgui_style_scheme_t)-1) == NULL,
           "a scheme outside the enum has no name", "");
}

/* Refusals leave the snapshot untouched; DEFAULT is the builtin exactly. */
static void check_scheme_apply(void)
{
    const rmgui_style_snapshot_t *builtin = rmgui_style_builtin();
    rmgui_style_snapshot_t s = *builtin;
    rmgui_style_snapshot_t before;
    rmgui_style_snapshot_t pure = schemed(RMGUI_STYLE_SCHEME_NORD);
    size_t i;

    expect(rmgui_style_scheme_apply(NULL, RMGUI_STYLE_SCHEME_NORD) == -1,
           "apply refuses a NULL snapshot", "");
    before = s;
    expect(rmgui_style_scheme_apply(&s, RMGUI_STYLE_SCHEME_COUNT) == -1 &&
               rmgui_style_scheme_apply(&s, (rmgui_style_scheme_t)-1) == -1 &&
               memcmp(&s, &before, sizeof s) == 0,
           "apply refuses an out-of-range scheme and leaves the snapshot", "");
    expect(rmgui_style_scheme_apply(&s, RMGUI_STYLE_SCHEME_DEFAULT) == 0 &&
               memcmp(&s, builtin, sizeof s) == 0,
           "DEFAULT leaves a copy of the builtin byte-identical", "");
    expect(rmgui_style_scheme_apply(&s, RMGUI_STYLE_SCHEME_DRACULA) == 0 &&
               memcmp(&s, builtin, sizeof s) != 0 &&
               rmgui_style_scheme_apply(&s, RMGUI_STYLE_SCHEME_DEFAULT) == 0 &&
               memcmp(&s, builtin, sizeof s) == 0,
           "DEFAULT restores every colour another scheme rewrote", "");

    /* Metrics and typography survive; every colour comes from the scheme. */
    s = *builtin;
    s.button.pad_x = 3;
    s.typography.body = 2;
    s.button.normal.r = 1;
    before = s;
    expect(rmgui_style_scheme_apply(&s, RMGUI_STYLE_SCHEME_NORD) == 0,
           "nord applies over an edited declaration", "");
    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        rmgui_color_t got = rmgui_style_field_color(&s, row);
        rmgui_color_t want = rmgui_style_field_color(&pure, row);
        if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR)
            expect(memcmp(&got, &want, sizeof got) == 0,
                   "apply rewrites every colour field",
                   rmgui_style_field_name(row));
        else
            expect(rmgui_style_field_int(&s, row) ==
                       rmgui_style_field_int(&before, row),
                   "apply keeps every metric and text style",
                   rmgui_style_field_name(row));
    }
}

/*
 * Every scheme: valid, distinct from every other, derived completely (no
 * colour left transparent black but the palettes' transparent keys), and
 * legible.
 */
static void check_scheme_legibility(void)
{
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    int a;
    int b;
    size_t i;
    for (a = 0; a < (int)RMGUI_STYLE_SCHEME_COUNT; ++a) {
        rmgui_style_scheme_t scheme = (rmgui_style_scheme_t)a;
        const char *name = rmgui_style_scheme_name(scheme);
        rmgui_style_snapshot_t s = schemed(scheme);
        legibility_t v = legibility(&s, scheme != RMGUI_STYLE_SCHEME_DEFAULT);
        char detail[2 * RMGUI_STYLE_ERROR_CAP];
        expect(rmgui_style_validate(&s, error, sizeof error) == 0,
               "every scheme validates", error);
        (void)snprintf(detail, sizeof detail, "%s: %d failures, first %s", name,
                       v.failures, v.first);
        expect(v.failures == 0, "every scheme is legible", detail);
        for (b = 0; b < a; ++b) {
            rmgui_style_snapshot_t other = schemed((rmgui_style_scheme_t)b);
            expect(memcmp(&s, &other, sizeof s) != 0, "schemes are distinct", name);
        }
        for (i = 0; scheme != RMGUI_STYLE_SCHEME_DEFAULT &&
                    i < rmgui_style_schema_field_count();
             ++i) {
            const rmgui_style_field_t *row = rmgui_style_schema_field(i);
            const char *field = rmgui_style_field_name(row);
            rmgui_color_t c = rmgui_style_field_color(&s, row);
            if (row->kind != RMGUI_STYLE_FIELD_KIND_COLOR ||
                strcmp(field, "cursor_pal_0") == 0 || strcmp(field, "orb_pal_0") == 0)
                continue;
            expect(c.r != 0 || c.g != 0 || c.b != 0 || c.a != 0,
                   "the derivation writes every colour field", field);
        }
    }
}

/* The legibility check discriminates: a derivation that mapped text to the
 * ground, or focus to the face, is caught. */
static void check_legibility_discriminates(void)
{
    rmgui_style_snapshot_t s = schemed(RMGUI_STYLE_SCHEME_GRUVBOX_DARK);
    rmgui_style_snapshot_t broken = s;
    set_rows(&broken, "text", s.colors.surface);
    set_rows(&broken, "selected_text", s.colors.surface);
    expect(legibility(&broken, 1).failures > 0,
           "text mapped to the ground fails the contrast check", "");
    broken = s;
    set_rows(&broken, "focus", s.button.normal);
    expect(legibility(&broken, 1).failures > 0,
           "focus mapped to the face fails the focus check", "");
}

/* Decodes `text` into `*out`; 0 on success. */
static int decoded(const char *text, rmgui_style_snapshot_t *out)
{
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    int rc = rmgui_style_decode_kdl(text, strlen(text), out, error, sizeof error);
    expect(rc == 0, "a scheme declaration decodes", error);
    return rc;
}

/* The KDL `scheme` node: the base every declared field replaces, wherever
 * it stands, at most once, and only a known name. */
static void check_scheme_kdl(void)
{
    static char encoded[RMGUI_STYLE_MAX_BYTES];
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    rmgui_style_snapshot_t nord = schemed(RMGUI_STYLE_SCHEME_NORD);
    rmgui_style_snapshot_t want;
    rmgui_style_snapshot_t got;
    size_t bytes;

    if (decoded("schema 1\nscheme \"nord\"\n", &got) == 0)
        expect(memcmp(&got, &nord, sizeof got) == 0,
               "scheme \"nord\" decodes to the builtin with nord applied", "");
    if (decoded("schema 1\nscheme \"default\"\n", &got) == 0)
        expect(memcmp(&got, rmgui_style_builtin(), sizeof got) == 0,
               "scheme \"default\" decodes to the builtin", "");

    /* A field declared before the node still overrides the scheme. */
    want = nord;
    want.button.normal = (rmgui_color_t){1, 2, 3, 255};
    want.button.pad_x = 5;
    if (decoded("schema 1\ntemplate button {\n    normal 1 2 3 255\n"
                "    pad-x 5\n}\nscheme \"nord\"\n", &got) == 0)
        expect(memcmp(&got, &want, sizeof got) == 0,
               "a field declared before the scheme node overrides it", "");

    /* Token copies read the scheme's tokens, not the builtin's. */
    want = nord;
    want.colors.text = nord.colors.surface;
    if (decoded("schema 1\ntokens {\n    colors {\n        text \"surface\"\n"
                "    }\n}\nscheme \"nord\"\n", &got) == 0)
        expect(memcmp(&got, &want, sizeof got) == 0,
               "a token copy declared before the scheme reads the scheme", "");

    expect_rejected_naming("schema 1\nscheme \"gruvbox-darkk\"\n", "gruvbox-darkk",
                           "an unknown scheme is rejected by name");
    expect_rejected_naming("schema 1\nscheme \"Nord\"\n", "Nord",
                           "a scheme name that is no identifier is rejected by name");
    expect_rejected_naming("schema 1\nscheme \"nord\"\nscheme \"dracula\"\n",
                           "duplicate scheme node \"dracula\"",
                           "a second scheme node is rejected by name");
    expect_rejected("schema 1\nscheme 3\n", "a scheme node without a name is rejected");
    expect_rejected("schema 1\nscheme \"nord\" {\n    text 1\n}\n",
                    "a scheme node with children is rejected");

    /* The encoder writes every field, so a schemed declaration round-trips
     * without a scheme node. */
    bytes = rmgui_style_encode_kdl(&nord, encoded, sizeof encoded);
    expect(bytes > 0 && bytes < sizeof encoded &&
               rmgui_style_roundtrip_check(encoded, bytes, &nord, error,
                                           sizeof error) == 0,
           "a schemed declaration round-trips", error);
}

/* ------------------------------------------------------------- syntax */

/* A comment colour is non-text-sized emphasis a reader skims past: it meets
 * the WCAG 2.x large-text / non-text floor (3:1), every other role 4.5:1. */
#define COMMENT_CONTRAST 3.0

static int same_color(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

/*
 * The rule `c`, the colour of `role`, breaks against the snapshot of its
 * scheme, or NULL: each role opaque, PLAIN the text colour, every other
 * role but PUNCTUATION distinct from PLAIN, each legible on the surface.
 */
static const char *syntax_fault(int role, rmgui_color_t c,
                                const rmgui_style_snapshot_t *s)
{
    int plain = same_color(c, s->colors.text);
    double minimum = role == RMGUI_STYLE_SYNTAX_COMMENT ? COMMENT_CONTRAST
                                                        : TEXT_CONTRAST;
    if (c.a != 255)
        return "not opaque";
    if (role == RMGUI_STYLE_SYNTAX_PLAIN)
        return plain ? NULL : "PLAIN is not the text colour";
    if (plain && role != RMGUI_STYLE_SYNTAX_PUNCTUATION)
        return "the same as PLAIN";
    if (contrast(c, s->colors.surface) < minimum)
        return "below its contrast floor";
    return NULL;
}

/* Every role of `palette` judged by syntax_fault. */
static legibility_t syntax_legibility(const rmgui_color_t palette[],
                                      const rmgui_style_snapshot_t *s)
{
    legibility_t v;
    int role;
    memset(&v, 0, sizeof v);
    for (role = 0; role < (int)RMGUI_STYLE_SYNTAX_COUNT; ++role) {
        const char *fault = syntax_fault(role, palette[role], s);
        if (fault != NULL && v.failures++ == 0)
            (void)snprintf(v.first, sizeof v.first, "role %d %s: %.2f on the surface",
                           role, fault, contrast(palette[role], s->colors.surface));
    }
    return v;
}

/* Fills `palette` with every role of `scheme`; each lookup must succeed. */
static void syntax_palette(rmgui_style_scheme_t scheme, rmgui_color_t palette[])
{
    int role;
    for (role = 0; role < (int)RMGUI_STYLE_SYNTAX_COUNT; ++role) {
        palette[role] = (rmgui_color_t){255, 0, 255, 0};
        expect(rmgui_style_scheme_syntax(scheme, (rmgui_style_syntax_t)role,
                                         &palette[role]) == 0,
               "every scheme colours every syntax role",
               rmgui_style_scheme_name(scheme));
    }
}

/* Refusals: NULL, a scheme or a role outside its enum; `*out` untouched. */
static void check_syntax_refusals(void)
{
    const rmgui_color_t sentinel = {1, 2, 3, 4};
    rmgui_color_t c = sentinel;
    expect(rmgui_style_scheme_syntax(RMGUI_STYLE_SCHEME_NORD,
                                     RMGUI_STYLE_SYNTAX_KEYWORD, NULL) == -1,
           "syntax refuses a NULL out", "");
    expect(rmgui_style_scheme_syntax(RMGUI_STYLE_SCHEME_COUNT,
                                     RMGUI_STYLE_SYNTAX_KEYWORD, &c) == -1 &&
               rmgui_style_scheme_syntax((rmgui_style_scheme_t)-1,
                                         RMGUI_STYLE_SYNTAX_KEYWORD, &c) == -1 &&
               rmgui_style_scheme_syntax(RMGUI_STYLE_SCHEME_NORD,
                                         RMGUI_STYLE_SYNTAX_COUNT, &c) == -1 &&
               rmgui_style_scheme_syntax(RMGUI_STYLE_SCHEME_NORD,
                                         (rmgui_style_syntax_t)-1, &c) == -1 &&
               same_color(c, sentinel),
           "syntax refuses an out-of-range scheme or role and leaves *out", "");
}

/* Every scheme's palette keeps every rule on the surface the scheme paints. */
static void check_syntax_legibility(void)
{
    int a;
    for (a = 0; a < (int)RMGUI_STYLE_SCHEME_COUNT; ++a) {
        rmgui_style_scheme_t scheme = (rmgui_style_scheme_t)a;
        rmgui_style_snapshot_t s = schemed(scheme);
        rmgui_color_t palette[RMGUI_STYLE_SYNTAX_COUNT];
        legibility_t v;
        char detail[2 * RMGUI_STYLE_ERROR_CAP];
        syntax_palette(scheme, palette);
        v = syntax_legibility(palette, &s);
        (void)snprintf(detail, sizeof detail, "%s: %d failures, first %s",
                       rmgui_style_scheme_name(scheme), v.failures, v.first);
        expect(v.failures == 0, "every syntax palette is legible", detail);
    }
}

/* The palette check discriminates: a string painted in the ground, a keyword
 * indistinguishable from plain text, and a PLAIN that is not the text colour
 * are each caught. */
static void check_syntax_discriminates(void)
{
    rmgui_style_snapshot_t s = schemed(RMGUI_STYLE_SCHEME_DRACULA);
    rmgui_color_t palette[RMGUI_STYLE_SYNTAX_COUNT];
    rmgui_color_t broken[RMGUI_STYLE_SYNTAX_COUNT];
    syntax_palette(RMGUI_STYLE_SCHEME_DRACULA, palette);
    memcpy(broken, palette, sizeof broken);
    broken[RMGUI_STYLE_SYNTAX_STRING] = s.colors.surface;
    expect(syntax_legibility(broken, &s).failures > 0,
           "a string painted in the ground fails the syntax check", "");
    memcpy(broken, palette, sizeof broken);
    broken[RMGUI_STYLE_SYNTAX_KEYWORD] = s.colors.text;
    expect(syntax_legibility(broken, &s).failures > 0,
           "a keyword equal to PLAIN fails the syntax check", "");
    memcpy(broken, palette, sizeof broken);
    broken[RMGUI_STYLE_SYNTAX_PLAIN] = s.colors.text_dim;
    expect(syntax_legibility(broken, &s).failures > 0,
           "a PLAIN other than the text colour fails the syntax check", "");
}

static void check_schemes(void)
{
    check_scheme_names();
    check_scheme_apply();
    check_scheme_legibility();
    check_legibility_discriminates();
    check_scheme_kdl();
    check_syntax_refusals();
    check_syntax_legibility();
    check_syntax_discriminates();
}

/* Every draw.h primitive and fb.h function handed a NULL framebuffer (as
 * the target, or as either side of a blit) writes nothing and returns. */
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
        expect(0, "a 4x4 reference framebuffer allocates", "");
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
           "blits from a NULL source leave the destination unchanged", "");
    expect(rmgui_fb_alloc(NULL, 4, 4) == -1, "rmgui_fb_alloc refuses NULL", "");
    expect(rmgui_fb_resize(NULL, 4, 4) == -1, "rmgui_fb_resize refuses NULL", "");
    rmgui_fb_free(NULL);
    rmgui_fb_free(&ref);
}

int main(void)
{
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_style_resolved_t rs;

    expect(rmgui_abi_version() == RMGUI_ABI_VERSION,
           "archive ABI matches the headers", "");
    expect(strcmp(rmgui_version(), RMGUI_VERSION_STRING) == 0,
           "archive version matches the headers", rmgui_version());

    expect_rejected("schema 1\ntemplate button {\n    no-such-field 3\n}\n",
                    "an unknown template key is rejected");
    expect_rejected("schema 1\ntemplate button {\n    pad-x 1000\n}\n",
                    "a value outside its schema row is rejected");

    /* typography.button -2 is inside its row (-8..48): a 14 px button
     * resolves at 12 px. */
    style.typography.button = -2;
    expect(rmgui_style_validate(&style, error, sizeof error) == 0,
           "a negative typography delta validates", error);
    expect(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_BUTTON,
                               RMGUI_STYLE_STATE_NORMAL, 14, 100, &rs) == 0 &&
               rs.font_px == 12,
           "a negative typography delta resolves", "button at 14 px, delta -2");
    check_null_fb();
    check_schemes();

    if (failures != 0)
        return 1;
    printf("consumer: rmgui %s ABI %d via <rmgui/rmgui.h>; style contract "
           "PASS\n", rmgui_version(), rmgui_abi_version());
    return 0;
}
