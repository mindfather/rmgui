/*
 * rmgui_conformance/completeness.c — completeness by enumeration in the
 * RMGui conformance harness (contract in internal.h).
 *
 * Responsibility: T2 rmgui_conf_test_check_completeness() — the specimen
 * table is tied to RMGUI_STYLE_CLASS_COUNT and every library class must answer
 * its own declaration: flipping one declared color per class must change at
 * least one pixel of the sheet; and T9 rmgui_conf_test_check_roundtrip() —
 * decode(encode(s)) == s for the installed declaration and for one with
 * every schema field moved off its builtin default.
 *
 * T9 decodes through the library's KDL codec (rmgui_style_roundtrip_check over
 * rmgui/ui_style_kdl.c, with the encoder), which is part of every link of
 * this harness: the consumer contract always links libckdl.a.
 *
 * State owner: none — the snapshot plumbing (clone/install) belongs to
 * fixture.c; the baseline raster capture below is local to T2 and freed
 * before return.
 *
 * Dependencies: the specimen table (sheet.c), the snapshot plumbing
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

static uint8_t *capture(const rmgui_fb_t *fb, size_t *out_len)
{
    size_t len = (size_t)fb->width * (size_t)fb->height *
                 (size_t)RMGUI_FB_BYTES_PER_PIXEL;
    uint8_t *copy = malloc(len);

    if (copy != NULL)
        memcpy(copy, fb->pixels, len);
    if (out_len != NULL)
        *out_len = len;
    return copy;
}

static void mutate_class_color(rmgui_style_snapshot_t *s, rmgui_style_class_t c)
{
    switch (c) {
    case RMGUI_STYLE_CLASS_BUTTON:
        s->button.normal.r = (uint8_t)(s->button.normal.r ^ 0xffu);
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        s->dropdown.normal.r = (uint8_t)(s->dropdown.normal.r ^ 0xffu);
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        s->slider.track.r = (uint8_t)(s->slider.track.r ^ 0xffu);
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        s->radio.normal.r = (uint8_t)(s->radio.normal.r ^ 0xffu);
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        s->list_row.normal.r = (uint8_t)(s->list_row.normal.r ^ 0xffu);
        break;
    case RMGUI_STYLE_CLASS_FIELD:
        s->field.surface.r = (uint8_t)(s->field.surface.r ^ 0xffu);
        break;
    case RMGUI_STYLE_CLASS_TAB:
        s->tab.normal.r = (uint8_t)(s->tab.normal.r ^ 0xffu);
        break;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
        s->window_frame.frame_outer.r =
            (uint8_t)(s->window_frame.frame_outer.r ^ 0xffu);
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        s->context_menu.normal.r =
            (uint8_t)(s->context_menu.normal.r ^ 0xffu);
        break;
    default:
        break;
    }
}

int rmgui_conf_test_check_completeness(rmgui_fb_t *sheet, rmgui_fb_t *scratch)
{
    size_t class_count = rmgui_conf_test_class_count();
    size_t i;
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
    for (i = 0; i < class_count; ++i) {
        rmgui_style_snapshot_t base = *rmgui_style_current();
        rmgui_style_snapshot_t *candidate;
        uint8_t *baseline;
        size_t len;

        if (!rmgui_conf_test_classes[i].library) {
            printf("rmgui-conformance: T2 %s has no library painter: %s\n",
                   rmgui_conf_test_classes[i].name, rmgui_conf_test_classes[i].owner);
            continue;
        }
        if (rmgui_conf_test_render_sheet(sheet, rmgui_style_current()) != 0)
            return fail + 1;
        baseline = capture(sheet, &len);
        candidate = rmgui_conf_test_clone_current();
        if (baseline == NULL || candidate == NULL) {
            free(baseline);
            free(candidate);
            fprintf(stderr, "rmgui-conformance: FAIL -- T2 %s: out of "
                            "memory\n",
                    rmgui_conf_test_classes[i].name);
            return fail + 1;
        }
        mutate_class_color(candidate, rmgui_conf_test_classes[i].class_id);
        if (rmgui_conf_test_install(candidate, "T2 mutated declaration") != 0) {
            free(baseline);
            return fail + 1;
        }
        if (rmgui_conf_test_render_sheet(scratch, rmgui_style_current()) != 0) {
            free(baseline);
            return fail + 1;
        }
        ++rmgui_conf_test_checks;
        if (memcmp(baseline, scratch->pixels, len) == 0) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T2 style class %s has no "
                    "visible specimen: flipping its declared color changed "
                    "zero pixels on the sheet\n",
                    rmgui_conf_test_classes[i].name);
            ++fail;
        }
        free(baseline);
        candidate = malloc(sizeof *candidate);
        if (candidate != NULL)
            *candidate = base;
        if (rmgui_conf_test_install(candidate, "T2 declaration restore") != 0)
            return fail + 1;
    }
    return fail;
}

/*
 * T9 — the encoder round trip (design §3.2). The claim is decode(encode(s))
 * == s for EVERY schema field, so the check runs twice: once on the installed
 * declaration and once on a declaration in which every field has been moved
 * away from the builtin default. The perturbation is what gives the check
 * teeth: a field the encoder never wrote would decode back to the builtin
 * default, which is indistinguishable from a correct round trip while the
 * value still equals that default.
 *
 * RED: make the encoder skip a section (a field differs after the round trip
 * and the message names it); drop a row from RMGUI_STYLE_SCHEMA (the static
 * assertion in rmgui/ui_style_schema.c fails the build instead, because the
 * rows must account for every byte of the snapshot's declaration region).
 */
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
    } else if (rmgui_style_roundtrip_check(text, needed, style, error,
                                        sizeof error) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T9 %s: %s\n", what,
                error);
        fail = 1;
    } else {
        printf("rmgui-conformance: T9 %s round trips through %zu bytes of "
               "schema-1 KDL over %zu schema fields\n", what, needed,
               rmgui_style_schema_field_count());
    }
    free(text);
    return fail;
}

int rmgui_conf_test_check_roundtrip(const rmgui_style_snapshot_t *installed)
{
    rmgui_style_snapshot_t moved = *installed;
    char error[RMGUI_STYLE_ERROR_CAP];
    size_t i;
    int fail = roundtrip_once(installed, "the installed declaration");

    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
            rmgui_color_t color = rmgui_style_field_color(&moved, row);
            color.r = (unsigned char)(color.r ^ 0x5au);
            color.g = (unsigned char)(color.g ^ 0x33u);
            color.b = (unsigned char)(color.b ^ 0x0fu);
            color.a = (unsigned char)(color.a ^ 0x01u);
            rmgui_style_field_set_color(&moved, row, color);
        } else if (row->kind == RMGUI_STYLE_FIELD_KIND_TEXT_STYLE) {
            rmgui_style_field_set_int(&moved, row,
                                   (rmgui_style_field_int(&moved, row) + 1) %
                                       (int)RMGUI_STYLE_TEXT_COUNT);
        } else {
            int value = rmgui_style_field_int(&moved, row);
            rmgui_style_field_set_int(&moved, row,
                                   value == row->max ? value - 1 : value + 1);
        }
    }
    if (rmgui_style_validate(&moved, error, sizeof error) != 0) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- T9 the perturbed declaration is "
                "invalid, so it cannot test the round trip: %s\n", error);
        return fail + 1;
    }
    return fail + roundtrip_once(&moved, "every field moved off its default");
}
