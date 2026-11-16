#include <rmgui/style_kdl.h>
/*
 * tests/conformance/completeness.c — completeness by enumeration in the
 * RMGui conformance harness (contract in internal.h).
 *
 * T2 mutates one painted colour per class; T9 round-trips the installed
 * declaration and independently changed class/desktop rows through schema 3.
 *
 * T9 decodes through the library's KDL codec (rmgui_style_roundtrip_check,
 * with the encoder), which is part of every link of this harness: the
 * consumer contract always links libckdl.a.
 *
 * State owner: none — the declaration under test is main's; every mutated
 * candidate is a local copy.
 *
 * Dependencies: the specimen table (sheet.c), the declaration validation
 * (fixture.c), internal.h. Test-only: the product never includes or links
 * this unit.
 */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rmgui/style_schema.h"

/* Family fixture contract: geometry, oracle, counters and assertions. */
#include "internal.h"

/* -------------------------------------------------------------------- T2 */

static void mutate_class_color(rmgui_style_snapshot_t *s, rmgui_style_class_t c)
{
    static const size_t offsets[RMGUI_STYLE_CLASS_COUNT] = {
        offsetof(rmgui_style_snapshot_t, button.background),
        offsetof(rmgui_style_snapshot_t, dropdown.background),
        offsetof(rmgui_style_snapshot_t, slider.track),
        offsetof(rmgui_style_snapshot_t, choice.indicator),
        offsetof(rmgui_style_snapshot_t, list_row.background),
        offsetof(rmgui_style_snapshot_t, text_field.background),
        offsetof(rmgui_style_snapshot_t, tab.background),
        offsetof(rmgui_style_snapshot_t, window.border),
        offsetof(rmgui_style_snapshot_t, context_menu.background),
        offsetof(rmgui_style_snapshot_t, chart.background),
        offsetof(rmgui_style_snapshot_t, progress.track),
        offsetof(rmgui_style_snapshot_t, scrollbar.track)
    };
    size_t i;
    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        if (row->offset == offsets[c] && row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
            rmgui_color_t color = rmgui_style_field_color(s, row);
            color.r ^= 0xffu;
            (void)rmgui_style_field_set_color(s, row, color);
            return;
        }
    }
}

int rmgui_conf_test_check_completeness(const rmgui_style_snapshot_t *s,
                                       rmgui_fb_t *sheet, rmgui_fb_t *scratch)
{
    size_t class_count = rmgui_conf_test_class_count();
    size_t i;
    size_t len = (size_t)sheet->width * (size_t)sheet->height *
                 (size_t)RMGUI_FB_BYTES_PER_PIXEL;
    int fail = 0;

    if (class_count != (size_t)RMGUI_STYLE_CLASS_COUNT) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- T2 class table has %zu rows but "
                "RMGUI_STYLE_CLASS_COUNT is %d: a style class was added without "
                "a specimen\n",
                class_count, (int)RMGUI_STYLE_CLASS_COUNT);
        return 1;
    }
    for (i = 0; i < class_count; ++i) {
        if (rmgui_conf_test_classes[i].class_id != (rmgui_style_class_t)i) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T2 class table row %zu is %s "
                    "(class %d), expected class %zu\n",
                    i, rmgui_conf_test_classes[i].name, (int)rmgui_conf_test_classes[i].class_id, i);
            return 1;
        }
    }
    if (rmgui_conf_test_render_sheet(sheet, s) != 0)
        return 1;
    for (i = 0; i < class_count; ++i) {
        rmgui_style_snapshot_t candidate = *s;

        if (!rmgui_conf_test_classes[i].library) {
            printf("rmgui-conformance: T2 %s has no library painter: %s\n",
                   rmgui_conf_test_classes[i].name, rmgui_conf_test_classes[i].owner);
            continue;
        }
        mutate_class_color(&candidate, rmgui_conf_test_classes[i].class_id);
        if (rmgui_conf_test_validate(&candidate, "T2 mutated declaration") != 0 ||
            rmgui_conf_test_render_sheet(scratch, &candidate) != 0)
            return fail + 1;
        ++rmgui_conf_test_checks;
        if (memcmp(sheet->pixels, scratch->pixels, len) == 0) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T2 style class %s has no "
                    "visible specimen: flipping its declared color changed "
                    "zero pixels on the sheet\n",
                    rmgui_conf_test_classes[i].name);
            ++fail;
        }
    }
    return fail;
}

/* The installed declaration checks full field identity; additional literal
 * mutations distinguish omitted encoder rows from builtin defaults. */
static int roundtrip_once(const rmgui_style_snapshot_t *style, const char *what)
{
    char error[RMGUI_STYLE_ERROR_CAP];
    char *text;
    size_t needed = rmgui_style_encode_kdl(style, NULL, 0);
    int fail = 0;

    if (needed == 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T9 %s encoded nothing\n",
                what);
        return 1;
    }
    text = (char *)malloc(needed + 1u);
    if (text == NULL) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T9 allocation\n");
        return 1;
    }
    if (rmgui_style_encode_kdl(style, text, needed + 1u) != needed) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- T9 %s: the second encode wrote a "
                "different length than the first reported\n", what);
        fail = 1;
    } else if (rmgui_style_roundtrip_check(text, needed, 0, style, error,
                                        sizeof error) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T9 %s: %s\n", what,
                error);
        fail = 1;
    } else {
        printf("rmgui-conformance: T9 %s round trips through %zu bytes of "
               "schema-3 KDL over %zu schema fields\n", what, needed,
               rmgui_style_schema_field_count());
    }
    free(text);
    return fail;
}

int rmgui_conf_test_check_roundtrip(const rmgui_style_snapshot_t *installed)
{
    rmgui_style_snapshot_t moved = *installed;
    const rmgui_style_field_t *row;
    size_t i;
    int fail = roundtrip_once(installed, "the installed declaration");

    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        row = rmgui_style_schema_field(i);
        if (row->offset == offsetof(rmgui_style_snapshot_t, button.background) ||
            row->offset == offsetof(rmgui_style_snapshot_t, desktop.taskbar_top) ||
            row->offset == offsetof(rmgui_style_snapshot_t, choice.text_disabled) ||
            row->offset == offsetof(rmgui_style_snapshot_t, progress.fill) ||
            row->offset == offsetof(rmgui_style_snapshot_t, scrollbar.grip) ||
            row->offset == offsetof(rmgui_style_snapshot_t, window.shadow) ||
            row->offset == offsetof(rmgui_style_snapshot_t, window.title_button_inactive)) {
            rmgui_color_t color = rmgui_style_field_color(&moved, row);
            color.r ^= 0x5au;
            (void)rmgui_style_field_set_color(&moved, row, color);
        } else if (row->offset == offsetof(rmgui_style_snapshot_t, progress.fill_mode)) {
            (void)rmgui_style_field_set_int(&moved, row, 2);
        } else if (row->offset == offsetof(rmgui_style_snapshot_t, progress.stripe_period_ms)) {
            (void)rmgui_style_field_set_int(&moved, row, 777);
        } else if (row->offset == offsetof(rmgui_style_snapshot_t, scrollbar.track_action)) {
            (void)rmgui_style_field_set_int(&moved, row, 1);
        } else if (row->offset == offsetof(rmgui_style_snapshot_t, scrollbar.step_size)) {
            (void)rmgui_style_field_set_int(&moved, row, 41);
        } else if (row->offset == offsetof(rmgui_style_snapshot_t, window.controls_order)) {
            (void)rmgui_style_field_set_int(&moved, row, 3);
        }
    }
    return fail + roundtrip_once(&moved, "independently changed class and desktop rows");
}
