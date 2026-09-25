/*
 * rmgui_conformance/main.c — RMGui library conformance, product excluded;
 * the entry point and check orchestration of the rmgui_conformance family
 * (fixture.c, declared.c, sheet.c, checks_basic.c, checks_frame.c,
 * vocabulary.c, completeness.c; shared contract in internal.h).
 *
 * Checks T1, T2, T3, T5, T9 and T10 over the state SET vocabulary. The
 * harness links the library archive and nothing else: it drives the
 * library's element painters directly over a specimen sheet, one cell per
 * (class, state set), so "does the library render what the declaration
 * says" is answerable without a product paint path.
 *
 * Checks:
 *   T1  per class × state SET pixel conformance: every subset of the five
 *       flags (32 rows) against every class (9 columns), face/border/text/
 *       focus/fill/thumb/notch plus the border_w and track_h thicknesses, the
 *       centred button label and its box model, and the arranged window
 *       frame. The rows come from RMGUI_STYLE_STATE_FLAG_COUNT, so a
 *       sixth flag widens the sheet without a code change here.
 *   T2  completeness by mutation: flip one declared color per class, require
 *       >= 1 changed pixel on the sheet. The class table's length is asserted
 *       against RMGUI_STYLE_CLASS_COUNT, so a class added to style.h without a
 *       specimen here is red by construction, and a dropped painter arm is red
 *       because its class stops responding to its own declaration.
 *   T3  per-field mutation: every color field of every library class template,
 *       flipped, must change pixels in the state set that consumes it — and
 *       must change nothing when the field is host-owned (the row then names
 *       who consumes it). Row counts are asserted against the templates'
 *       color blocks, so a new color field is red until it has a row.
 *   T9  encoder round trip: decode(encode(s)) == s for the installed
 *       declaration and for one with every schema field moved off its
 *       builtin default.
 *   T5  determinism: the sheet is rendered twice into fresh framebuffers and
 *       must be byte-identical; --sheet writes the raster so the gate script
 *       can hash it and compare runs, processes and targets (T6 parity).
 *
 * This unit owns the declaration under test (the builtin, or the one
 * --style decodes) and passes it to every check; the counters and the
 * assertion primitives live in fixture.c. The checks run in the order T1,
 * T2, T3, T10, T9, T5 with the receipt main prints.
 */
#include "rmgui/rmgui.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rmgui/style_schema.h"
#include "rmgui/font.h"

/* Family fixture contract: geometry, oracle, counters and assertions. */
#include "internal.h"

rmgui_font_t rmgui_conf_font;

/* The whole file at `path` in a malloc'd buffer (*length bytes), or NULL.
 * The library never reads files: the harness hands the font bytes to
 * rmgui_font_init and the style text to rmgui_style_decode_kdl. The wasm
 * lane runs under NODERAWFS, so the same path reaches the same file natively
 * and under node. */
static unsigned char *rmgui_conf_load_file(const char *path, size_t *length)
{
    FILE *fp = fopen(path, "rb");
    unsigned char *data;
    long end;
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) != 0 || (end = ftell(fp)) <= 0 ||
        fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)end);
    if (data == NULL) {
        fclose(fp);
        return NULL;
    }
    if (fread(data, 1, (size_t)end, fp) != (size_t)end) {
        free(data);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *length = (size_t)end;
    return data;
}

static void usage(void)
{
    fprintf(stderr,
            "usage: rmgui-conformance --font <font.ttf> [--sheet <path>] "
            "[--samples] [--style <style.kdl>]\n");
}

int main(int argc, char **argv)
{
    const char *font_path = NULL;
    const char *sheet_path = NULL;
    const char *style_path = NULL;
    const char *declaration = "builtin";
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_fb_t sheet = {0};
    rmgui_fb_t scratch = {0};
    rmgui_fb_t again = {0};
    int fail = 0;
    int i;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--font") == 0 && i + 1 < argc) {
            font_path = argv[++i];
        } else if (strcmp(argv[i], "--sheet") == 0 && i + 1 < argc) {
            sheet_path = argv[++i];
        } else if (strcmp(argv[i], "--samples") == 0) {
            rmgui_conf_test_emit_samples = 1;
        } else if (strcmp(argv[i], "--style") == 0 && i + 1 < argc) {
            style_path = argv[++i];
        } else {
            usage();
            return 2;
        }
    }
    if (font_path == NULL) {
        usage();
        return 2;
    }

    size_t font_length = 0;
    unsigned char *font_bytes = rmgui_conf_load_file(font_path, &font_length);
    if (font_bytes == NULL) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- no UI font: could not load %s, "
                "so no painter can produce label ink\n", font_path);
        return 1;
    }
    if (rmgui_font_init(&rmgui_conf_font, font_bytes, font_length) != 0) {
        free(font_bytes);
        fprintf(stderr,
                "rmgui-conformance: FAIL -- no UI font: the bytes of %s were "
                "rejected by rmgui_font_init, so no painter can produce label "
                "ink\n", font_path);
        return 1;
    }
    /* The font borrows the bytes: they stay allocated until process exit,
     * never freed here. */
    if (style_path != NULL) {
        char error[RMGUI_STYLE_ERROR_CAP] = "cannot read KDL style file";
        size_t style_length = 0;
        unsigned char *text = rmgui_conf_load_file(style_path, &style_length);
        int loaded = text != NULL &&
                     rmgui_style_decode_kdl((const char *)text, style_length,
                                            &style, error, sizeof error) == 0;
        free(text);
        if (!loaded) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- could not decode %s: %s\n",
                    style_path, error);
            return 1;
        }
        declaration = style_path;
    }

    if (rmgui_fb_alloc(&sheet, rmgui_conf_test_sheet_width(), rmgui_conf_test_sheet_height()) != 0 ||
        rmgui_fb_alloc(&scratch, rmgui_conf_test_sheet_width(), rmgui_conf_test_sheet_height()) != 0 ||
        rmgui_fb_alloc(&again, rmgui_conf_test_sheet_width(), rmgui_conf_test_sheet_height()) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- sheet allocation\n");
        return 1;
    }

    printf("rmgui-conformance: target=%s declaration=%s schema=%u sheet=%dx%d "
           "classes=%zu state_sets=%u\n",
#ifdef __EMSCRIPTEN__
           "wasm",
#else
           "native",
#endif
           declaration, RMGUI_STYLE_SCHEMA_VERSION, sheet.width,
           sheet.height, rmgui_conf_test_library_classes(), STATE_SET_COUNT);

    if (rmgui_conf_test_render_sheet(&sheet, &style) != 0) {
        rmgui_fb_free(&sheet);
        rmgui_fb_free(&scratch);
        rmgui_fb_free(&again);
        return 1;
    }
    fail += rmgui_conf_test_check_cells(&sheet, &style);
    fail += rmgui_conf_test_check_press_shift(&sheet, &style);
    printf("rmgui-conformance: T1 %d declaration-derived pixel checks over "
           "%zu classes x %u state sets\n",
           rmgui_conf_test_checks, rmgui_conf_test_library_classes(), STATE_SET_COUNT);

    fail += rmgui_conf_test_check_completeness(&style, &sheet, &scratch);
    printf("rmgui-conformance: T2 %d classes mutated\n",
           (int)rmgui_conf_test_class_count());

    fail += rmgui_conf_test_check_fields(&style);
    printf("rmgui-conformance: T3 %d declared color fields mutated in their "
           "consuming state\n",
           (int)rmgui_conf_test_field_row_count());

    fail += rmgui_conf_test_check_focus_unnotable(&style,
                                  strcmp(declaration, "builtin") == 0);
    printf("rmgui-conformance: T10 FOCUSED resolves as an attribute over %u "
           "state sets; this declaration's focus stroke is %s\n",
           STATE_SET_COUNT,
           memcmp(&style.button.focus, &style.button.border,
                  sizeof style.button.focus) == 0
               ? "unnotable (the ordinary border)"
               : "declared distinct from the border and honoured");

    fail += rmgui_conf_test_check_roundtrip(&style);

    fail += rmgui_conf_test_check_determinism(&style, &sheet, &again, sheet_path);

    rmgui_fb_free(&sheet);
    rmgui_fb_free(&scratch);
    rmgui_fb_free(&again);
    rmgui_font_fini(&rmgui_conf_font);

    if (fail != 0) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- %d check(s) failed against "
                "declaration %s\n",
                fail, declaration);
        return 1;
    }
    printf("rmgui-conformance: PASS declaration=%s checks=%d samples=%d\n",
           declaration, rmgui_conf_test_checks, rmgui_conf_test_samples);
    return 0;
}
