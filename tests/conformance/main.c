/*
 * rmgui_conformance/main.c — RMGui library conformance, product excluded;
 * the entry point and check orchestration of the rmgui_conformance family
 * (fixture.c, declared.c, sheet.c, checks_basic.c, checks_frame.c,
 * vocabulary.c, completeness.c; shared contract in internal.h).
 *
 * docs/rmgui-conformance-design.md §3.1/§3.2 checks T1, T2, T3 and T5, over
 * the state SET vocabulary of docs/rmgui-tester-round2-design.md §1. The whole
 * point of this harness is what it does NOT link: no wm, no ui_panel_t, no
 * SDL, no libwebsockets, no client_link_objects.sh. It drives the extracted
 * src/rmgui/ui_widget.c and ui_widget_entry.c face family directly over a
 * specimen sheet, one cell per (class, state set), so "does the library render
 * what the declaration says" is answerable without a product paint path.
 *
 * Checks (design §3.2):
 *   T1  per class × state SET pixel conformance: every subset of the five
 *       flags (32 rows) against every class (9 columns), face/border/text/
 *       focus/fill/thumb/notch plus the border_w and track_h thicknesses, the
 *       centred button label and its box model, and the window frame the
 *       kernel arranges. The rows come from RMGUI_STYLE_STATE_FLAG_COUNT, so a
 *       sixth flag widens the sheet without a code change here.
 *   T2  completeness by mutation: flip one declared color per class, require
 *       >= 1 changed pixel on the sheet. The class table's length is asserted
 *       against RMGUI_STYLE_CLASS_COUNT, so a class added to ui_style.h without a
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
 * This unit owns no family state: the counters, the probe surface and the
 * assertion primitives live in fixture.c, and the checks run in the order
 * T1, T2, T3, T10, T9, T5 with the receipt main prints.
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

/* Test-owned adapter for the #782 bytes-in contract: the library never reads
 * files, so the harness reads the font named by --font and hands the bytes to
 * rmgui_font_init. The wasm lane runs under NODERAWFS, so the same path reaches
 * the same file natively and under node. */
static unsigned char *rmgui_conf_load_font(const char *path, size_t *length)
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
    unsigned char *font_bytes = rmgui_conf_load_font(font_path, &font_length);
    if (font_bytes == NULL) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- no UI font: could not load %s, "
                "so no painter can produce label ink\n", font_path);
        return 1;
    }
    if (!rmgui_font_init(font_bytes, font_length)) {
        free(font_bytes);
        fprintf(stderr,
                "rmgui-conformance: FAIL -- no UI font: the bytes of %s were "
                "rejected by rmgui_font_init, so no painter can produce label "
                "ink\n", font_path);
        return 1;
    }
    /* The bytes are borrowed for the service's lifetime (#782): they stay
     * allocated until process exit, never freed here. */
    if (style_path != NULL) {
        char error[RMGUI_STYLE_ERROR_CAP] = "cannot open KDL style file";
        rmgui_style_snapshot_t *snapshot = NULL;
        FILE *file = fopen(style_path, "rb");
        int loaded = file != NULL &&
                     rmgui_style_decode_kdl_file(file, &snapshot, error,
                                              sizeof error) == 0 &&
                     rmgui_style_install(snapshot, error, sizeof error) == 0;
        if (file != NULL)
            fclose(file);
        if (!loaded) {
            rmgui_style_release(snapshot);
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- could not install %s: %s\n",
                    style_path, error);
            return 1;
        }
        declaration = style_path;
    }

    if (rmgui_fb_alloc(&sheet, rmgui_conf_test_sheet_width(), rmgui_conf_test_sheet_height()) != 0 ||
        rmgui_fb_alloc(&scratch, rmgui_conf_test_sheet_width(), rmgui_conf_test_sheet_height()) != 0 ||
        rmgui_fb_alloc(&again, rmgui_conf_test_sheet_width(), rmgui_conf_test_sheet_height()) != 0 ||
        rmgui_fb_alloc(&rmgui_conf_test_probe, 1, 1) != 0) {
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
           declaration, rmgui_style_current()->schema_version, sheet.width,
           sheet.height, rmgui_conf_test_library_classes(), STATE_SET_COUNT);

    if (rmgui_conf_test_render_sheet(&sheet, rmgui_style_current()) != 0) {
        rmgui_fb_free(&sheet);
        rmgui_fb_free(&scratch);
        rmgui_fb_free(&again);
        return 1;
    }
    fail += rmgui_conf_test_check_cells(&sheet, rmgui_style_current());
    fail += rmgui_conf_test_check_press_shift(&sheet, rmgui_style_current());
    printf("rmgui-conformance: T1 %d declaration-derived pixel checks over "
           "%zu classes x %u state sets\n",
           rmgui_conf_test_checks, rmgui_conf_test_library_classes(), STATE_SET_COUNT);

    fail += rmgui_conf_test_check_completeness(&sheet, &scratch);
    printf("rmgui-conformance: T2 %d classes mutated\n",
           (int)rmgui_conf_test_class_count());

    fail += rmgui_conf_test_check_fields();
    printf("rmgui-conformance: T3 %d declared color fields mutated in their "
           "consuming state\n",
           (int)rmgui_conf_test_field_row_count());

    fail += rmgui_conf_test_check_focus_unnotable(rmgui_style_current(),
                                  strcmp(declaration, "builtin") == 0);
    printf("rmgui-conformance: T10 FOCUSED resolves as an attribute over %u "
           "state sets; this declaration's focus stroke is %s\n",
           STATE_SET_COUNT,
           memcmp(&rmgui_style_current()->button.focus,
                  &rmgui_style_current()->button.border,
                  sizeof rmgui_style_current()->button.focus) == 0
               ? "unnotable (the ordinary border)"
               : "declared distinct from the border and honoured");

    fail += rmgui_conf_test_check_roundtrip(rmgui_style_current());

    fail += rmgui_conf_test_check_determinism(&sheet, &again, sheet_path);

    rmgui_fb_free(&sheet);
    rmgui_fb_free(&scratch);
    rmgui_fb_free(&again);
    rmgui_fb_free(&rmgui_conf_test_probe);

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
