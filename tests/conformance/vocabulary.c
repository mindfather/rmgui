/*
 * rmgui_conformance/vocabulary.c — the per-field mutation vocabulary of the
 * RMGui conformance harness (contract in internal.h).
 *
 * Responsibility: the FIELDS table — every color field of every library class
 * template, the state SET that consumes it per the merge rule, and whether a
 * library painter is the consumer (host-owned rows name the product consumer
 * in prose and must change NOTHING here; the product is deliberately not
 * linked, which is the harness's product-exclusion contract) — plus the
 * checks that give the table teeth: T3 rmgui_conf_test_check_fields() (flip
 * every field: painted rows must move pixels in their consuming set AND
 * route into a declared role; host-owned rows must move nothing) and T10
 * rmgui_conf_test_check_focus_unnotable() (FOCUSED is an attribute: by
 * default it adds no look, and an explicitly declared focus stroke must
 * still be honoured).
 *
 * The state vocabulary itself is the library's own (RMGUI_STYLE_STATE_FLAG_COUNT,
 * rmgui_style_states_name), so the sheet and the T10 walk widen with the header
 * without a code change here.
 *
 * State owner: the const FIELDS and COLOR_COUNTS tables — nothing mutable.
 *
 * Dependencies: the declared() oracle (declared.c), the single-cell renderer
 * and entry_of (sheet.c), the snapshot plumbing (fixture.c), internal.h.
 * Test-only: the product never includes or links this unit.
 */
#include "rmgui/rmgui.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rmgui/style_schema.h"

/* Family fixture contract: geometry, oracle, counters and assertions. */
#include "internal.h"

/* -------------------------------------------------------------------- T3 */

/*
 * Every color field of every library class template, the state SET that
 * consumes it per the merge rule, and whether a library painter is the
 * consumer. COLOR_TAIL/COLOR_SPAN below assert the row count against the
 * template layout, so a color added to a template is red until it has a row
 * here.
 */
typedef struct {
    rmgui_style_class_t class_id;
    const char *field;
    size_t offset;
    rmgui_style_states_t state;
    int painted;       /* 1 = a library painter must change pixels */
    const char *owner; /* who consumes it when painted == 0 */
} field_row_t;

#define FIELD(CLASS, TEMPLATE, MEMBER)                                        \
    CLASS, #TEMPLATE "." #MEMBER,                                             \
        offsetof(rmgui_style_snapshot_t, TEMPLATE.MEMBER)

static const field_row_t FIELDS[] = {
    {FIELD(RMGUI_STYLE_CLASS_BUTTON, button, normal), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_BUTTON, button, hover), RMGUI_STYLE_STATE_HOVER, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_BUTTON, button, pressed), RMGUI_STYLE_STATE_PRESSED, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_BUTTON, button, text), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_BUTTON, button, disabled), RMGUI_STYLE_STATE_DISABLED,
     1, NULL}, /* the tint rmgui_button_paint composites last */
    {FIELD(RMGUI_STYLE_CLASS_BUTTON, button, border), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_BUTTON, button, focus), RMGUI_STYLE_STATE_FOCUSED, 1,
     NULL}, /* the resolver hands it to the painter as style->border */

    {FIELD(RMGUI_STYLE_CLASS_DROPDOWN, dropdown, normal), RMGUI_STYLE_STATE_NORMAL,
     1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_DROPDOWN, dropdown, hover), RMGUI_STYLE_STATE_HOVER, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_DROPDOWN, dropdown, text), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_DROPDOWN, dropdown, disabled),
     RMGUI_STYLE_STATE_DISABLED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_DROPDOWN, dropdown, border), RMGUI_STYLE_STATE_NORMAL,
     1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_DROPDOWN, dropdown, focus), RMGUI_STYLE_STATE_FOCUSED,
     1,
     NULL}, /* the sheet hands it to the painter as the chevron color */

    {FIELD(RMGUI_STYLE_CLASS_SLIDER, slider, track), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_SLIDER, slider, fill), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_SLIDER, slider, thumb), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_SLIDER, slider, thumb_pressed),
     RMGUI_STYLE_STATE_PRESSED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_SLIDER, slider, notch), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_SLIDER, slider, border), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_SLIDER, slider, focus), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},

    {FIELD(RMGUI_STYLE_CLASS_RADIO, radio, normal), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_RADIO, radio, hover), RMGUI_STYLE_STATE_HOVER, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_RADIO, radio, pressed), RMGUI_STYLE_STATE_PRESSED, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_RADIO, radio, selected), RMGUI_STYLE_STATE_SELECTED, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_RADIO, radio, border), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_RADIO, radio, focus), RMGUI_STYLE_STATE_FOCUSED, 1,
     NULL},

    {FIELD(RMGUI_STYLE_CLASS_LIST_ROW, list_row, normal), RMGUI_STYLE_STATE_NORMAL,
     1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_LIST_ROW, list_row, hover), RMGUI_STYLE_STATE_HOVER, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_LIST_ROW, list_row, selected),
     RMGUI_STYLE_STATE_SELECTED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_LIST_ROW, list_row, text), RMGUI_STYLE_STATE_NORMAL, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_LIST_ROW, list_row, selected_text),
     RMGUI_STYLE_STATE_SELECTED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_LIST_ROW, list_row, disabled),
     RMGUI_STYLE_STATE_DISABLED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_LIST_ROW, list_row, border), RMGUI_STYLE_STATE_NORMAL,
     1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_LIST_ROW, list_row, focus), RMGUI_STYLE_STATE_FOCUSED,
     1, NULL},

    {FIELD(RMGUI_STYLE_CLASS_FIELD, field, surface),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_FIELD, field, border),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_FIELD, field, focus),
     RMGUI_STYLE_STATE_FOCUSED, 1, NULL},

    {FIELD(RMGUI_STYLE_CLASS_TAB, tab, normal), RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_TAB, tab, hover), RMGUI_STYLE_STATE_HOVER, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_TAB, tab, pressed), RMGUI_STYLE_STATE_PRESSED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_TAB, tab, selected), RMGUI_STYLE_STATE_SELECTED, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_TAB, tab, text), RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_TAB, tab, disabled), RMGUI_STYLE_STATE_DISABLED, 1,
     NULL},
    {FIELD(RMGUI_STYLE_CLASS_TAB, tab, border), RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_TAB, tab, focus), RMGUI_STYLE_STATE_FOCUSED, 1, NULL},

    /*
     * WINDOW_FRAME. rmgui_window_frame_paint paints the frame, the title
     * gradient (the active triplet under FOCUSED, the inactive one without
     * it), the two control bevels, the control face and the title/close ink
     * (text_disabled under DISABLED). Everything the shell paints AROUND a
     * window -- taskbar, tab strip, desktop, text edge -- resolves into the
     * same record but belongs to the wm/ family, so those rows are host-owned and must
     * change nothing in this cell.
     */
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, taskbar_hi),
     RMGUI_STYLE_STATE_NORMAL, 0,
     "client/src/wm/wm_paint_overlays.c wm_paint_taskbar, proven by native.panes"},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, taskbar_top),
     RMGUI_STYLE_STATE_NORMAL, 0, "client/src/wm/wm_paint_overlays.c wm_paint_taskbar"},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, taskbar_mid),
     RMGUI_STYLE_STATE_NORMAL, 0, "client/src/wm/wm_paint_overlays.c wm_paint_taskbar"},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, taskbar_bot),
     RMGUI_STYLE_STATE_NORMAL, 0, "client/src/wm/wm_paint_overlays.c wm_paint_taskbar"},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, title_edge),
     RMGUI_STYLE_STATE_FOCUSED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, title_top),
     RMGUI_STYLE_STATE_FOCUSED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, title_bot),
     RMGUI_STYLE_STATE_FOCUSED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, title_edge_inactive),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, title_top_inactive),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, title_bot_inactive),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, frame_inner),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, frame_outer),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, bevel_light),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, bevel_dark),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, control_face),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, tab_face),
     RMGUI_STYLE_STATE_NORMAL, 0,
     "client/src/wm/wm_paint_overlays.c taskbar tabs; the record carries it, the frame painter "
     "never draws a tab"},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, tab_face_selected),
     RMGUI_STYLE_STATE_SELECTED, 0, "client/src/wm/wm_paint_overlays.c taskbar tabs"},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, text),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, text_disabled),
     RMGUI_STYLE_STATE_DISABLED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, text_edge),
     RMGUI_STYLE_STATE_NORMAL, 0,
     "client/src/wm/wm_paint_overlays.c taskbar label shadow; the frame painter draws no "
     "outlined text"},
    {FIELD(RMGUI_STYLE_CLASS_WINDOW_FRAME, window_frame, desktop),
     RMGUI_STYLE_STATE_NORMAL, 0, "client/src/wm/wm_paint.c wm_paint_desktop_fill"},

    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, surface),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, normal),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, hover),
     RMGUI_STYLE_STATE_HOVER, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, pressed),
     RMGUI_STYLE_STATE_PRESSED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, selected),
     RMGUI_STYLE_STATE_SELECTED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, text),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, selected_text),
     RMGUI_STYLE_STATE_SELECTED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, disabled),
     RMGUI_STYLE_STATE_DISABLED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, border),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, focus),
     RMGUI_STYLE_STATE_FOCUSED, 1, NULL},
    {FIELD(RMGUI_STYLE_CLASS_CONTEXT_MENU, context_menu, separator),
     RMGUI_STYLE_STATE_NORMAL, 1, NULL},
};

size_t rmgui_conf_test_field_row_count(void)
{
    return sizeof FIELDS / sizeof FIELDS[0];
}

/*
 * Colors are the trailing block of every library class template, so the count
 * of declared color fields is derivable from the layout instead of copied.
 * WINDOW_FRAME is the one template whose tail is not colors: its two uint8
 * palettes (cursor_pal, orb_pal) follow the colour block, so its count runs
 * from the first colour to the first palette instead of to the end.
 */
#define COLOR_TAIL(TYPE, FIRST)                                               \
    ((sizeof(TYPE) - offsetof(TYPE, FIRST)) / sizeof(rmgui_color_t))
#define COLOR_SPAN(TYPE, FIRST, PAST)                                         \
    ((offsetof(TYPE, PAST) - offsetof(TYPE, FIRST)) / sizeof(rmgui_color_t))

typedef struct {
    rmgui_style_class_t class_id;
    size_t declared_colors;
} class_color_count_t;

static const class_color_count_t COLOR_COUNTS[] = {
    {RMGUI_STYLE_CLASS_BUTTON, COLOR_TAIL(rmgui_button_style_t, normal)},
    {RMGUI_STYLE_CLASS_DROPDOWN,
     COLOR_TAIL(rmgui_dropdown_style_t, normal)},
    {RMGUI_STYLE_CLASS_SLIDER, COLOR_TAIL(rmgui_slider_style_t, track)},
    {RMGUI_STYLE_CLASS_RADIO, COLOR_TAIL(rmgui_choice_style_t, normal)},
    {RMGUI_STYLE_CLASS_LIST_ROW,
     COLOR_TAIL(rmgui_list_row_style_t, normal)},
    {RMGUI_STYLE_CLASS_FIELD,
     COLOR_TAIL(rmgui_field_style_t, surface)},
    {RMGUI_STYLE_CLASS_TAB, COLOR_TAIL(rmgui_tab_style_t, normal)},
    {RMGUI_STYLE_CLASS_WINDOW_FRAME,
     COLOR_SPAN(rmgui_window_frame_style_t, taskbar_hi, cursor_pal)},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU,
     COLOR_TAIL(rmgui_context_menu_style_t, surface)},
};

/* Two renders of the same cell, pixel for pixel. */
static int cell_changed(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    return memcmp(a->pixels, b->pixels,
                  (size_t)a->width * (size_t)a->height *
                      (size_t)RMGUI_FB_BYTES_PER_PIXEL) != 0;
}

int rmgui_conf_test_check_fields(void)
{
    size_t row_count = sizeof FIELDS / sizeof FIELDS[0];
    rmgui_fb_t base_cell = {0};
    rmgui_fb_t mutated_cell = {0};
    size_t i;
    int fail = 0;

    for (i = 0; i < sizeof COLOR_COUNTS / sizeof COLOR_COUNTS[0]; ++i) {
        size_t rows = 0;
        size_t j;
        for (j = 0; j < row_count; ++j)
            if (FIELDS[j].class_id == COLOR_COUNTS[i].class_id)
                ++rows;
        ++rmgui_conf_test_checks;
        if (rows != COLOR_COUNTS[i].declared_colors) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T3 %s declares %zu color "
                    "fields but the per-field table has %zu rows\n",
                    rmgui_conf_test_entry_of(COLOR_COUNTS[i].class_id)->name,
                    COLOR_COUNTS[i].declared_colors, rows);
            ++fail;
        }
    }
    if (fail != 0)
        return fail;

    if (rmgui_fb_alloc(&base_cell, CELL_W, CELL_H) != 0 ||
        rmgui_fb_alloc(&mutated_cell, CELL_W, CELL_H) != 0) {
        rmgui_fb_free(&base_cell);
        rmgui_fb_free(&mutated_cell);
        fprintf(stderr,
                "rmgui-conformance: FAIL -- T3 specimen cell allocation\n");
        return 1;
    }
    for (i = 0; i < row_count; ++i) {
        const field_row_t *row = &FIELDS[i];
        rmgui_style_snapshot_t base = *rmgui_style_current();
        rmgui_style_snapshot_t *candidate = rmgui_conf_test_clone_current();
        rmgui_color_t *field;
        rmgui_conf_test_declared_t before;
        rmgui_conf_test_declared_t after;
        int changed;

        if (candidate == NULL) {
            fprintf(stderr, "rmgui-conformance: FAIL -- T3 %s: out of "
                            "memory\n",
                    row->field);
            return fail + 1;
        }
        field = (rmgui_color_t *)((char *)candidate + row->offset);
        field->r = (uint8_t)(field->r ^ 0xffu);
        rmgui_conf_test_declared(&base, row->class_id, row->state, &before);
        rmgui_conf_test_declared(candidate, row->class_id, row->state, &after);
        if (rmgui_conf_test_render_cell(&base_cell, row->class_id, row->state, &base) != 0) {
            free(candidate);
            fail += 1;
            break;
        }
        if (rmgui_conf_test_install(candidate, "T3 mutated declaration") != 0) {
            fail += 1;
            break;
        }
        if (rmgui_conf_test_render_cell(&mutated_cell, row->class_id, row->state,
                        rmgui_style_current()) != 0) {
            fail += 1;
            break;
        }
        changed = cell_changed(&base_cell, &mutated_cell);
        ++rmgui_conf_test_checks;
        if (row->painted && !changed) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T3 %s: flipping it changed no "
                    "pixel of the %s/%s specimen, so no library painter "
                    "consumes the field the resolution rules assign to that "
                    "state\n",
                    row->field, rmgui_conf_test_entry_of(row->class_id)->name,
                    rmgui_conf_test_state_name(row->state).text);
            ++fail;
        } else if (!row->painted && changed) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T3 %s is recorded as "
                    "host-owned (%s) but the library painter now changes the "
                    "%s/%s specimen: flip the row to painted=1\n",
                    row->field, row->owner, rmgui_conf_test_entry_of(row->class_id)->name,
                    rmgui_conf_test_state_name(row->state).text);
            ++fail;
        }
        ++rmgui_conf_test_checks;
        if (row->painted &&
            memcmp(&before, &after, sizeof before) == 0) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T3 %s: the resolution rules "
                    "do not route it into any painted role of %s/%s, so the "
                    "row's state claim is wrong\n",
                    row->field, rmgui_conf_test_entry_of(row->class_id)->name,
                    rmgui_conf_test_state_name(row->state).text);
            ++fail;
        }
        candidate = malloc(sizeof *candidate);
        if (candidate != NULL)
            *candidate = base;
        if (rmgui_conf_test_install(candidate, "T3 declaration restore") != 0) {
            fail += 1;
            break;
        }
    }
    rmgui_fb_free(&base_cell);
    rmgui_fb_free(&mutated_cell);
    return fail;
}

/* -------------------------------------------------------------------- T10 */

/*
 * T10 — FOCUSED is an attribute, and by DEFAULT it is not a look.
 *
 * Operator ruling (2026-09-16): "I guess we can keep focused, but it
 * shouldn't by default have a notable style. 'focused' as a attribute
 * probably makes sense to allow keyboard control." Encoded literally, over
 * every state set the sheet paints:
 *
 *   - the builtin declaration must assign the button's `focus` the colour
 *     its `border` already has, so the default focus is unnotable;
 *   - under an unnotable declaration every set CONTAINING FOCUSED must
 *     resolve identically to the same set without it -- same face, same ink,
 *     same stroke, same metrics -- which is what "no notable style" means
 *     where it can be measured;
 *   - under a declaration that assigns a different focus colour (both
 *     fixtures do) the focused sets must DIFFER in their stroke, because the
 *     mechanism to style focus explicitly stays available.
 *
 * The flag itself is untouched: the resolved record still carries the set it
 * was resolved for, which is asserted here too, so trading the style for the
 * capability is red.
 */
int rmgui_conf_test_check_focus_unnotable(const rmgui_style_snapshot_t *s, int is_builtin)
{
    const int unnotable =
        memcmp(&s->button.focus, &s->button.border, sizeof s->button.focus) == 0;
    /* The builtin is REQUIRED to be unnotable, so it is held to the identity
     * half whatever it declares: a default that grew a focus treatment must
     * fail per set, not only on the colour comparison above. */
    const int expect_identical = unnotable || is_builtin;
    int fail = 0;
    unsigned st;

    if (is_builtin && !unnotable) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- T10 the builtin button declares a "
                "notable focus: focus rgba(%u,%u,%u,%u) against border "
                "rgba(%u,%u,%u,%u)\n",
                s->button.focus.r, s->button.focus.g, s->button.focus.b,
                s->button.focus.a, s->button.border.r, s->button.border.g,
                s->button.border.b, s->button.border.a);
        ++fail;
    }
    for (st = 0; st < STATE_SET_COUNT; ++st) {
        rmgui_style_resolved_t focused;
        rmgui_style_resolved_t plain;
        char name[8u * RMGUI_STYLE_STATE_FLAG_COUNT + 8u];
        if ((st & RMGUI_STYLE_STATE_FOCUSED) == 0u)
            continue;
        (void)rmgui_style_states_name((rmgui_style_states_t)st, name, sizeof name);
        if (rmgui_style_resolve(s, RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)st,
                             SHEET_FONT_PX, SHEET_SCALE, &focused) != 0 ||
            rmgui_style_resolve(s, RMGUI_STYLE_CLASS_BUTTON,
                             (rmgui_style_states_t)(st &
                                 ~(unsigned)RMGUI_STYLE_STATE_FOCUSED),
                             SHEET_FONT_PX, SHEET_SCALE, &plain) != 0) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T10 BUTTON/%s did not "
                    "resolve\n", name);
            ++fail;
            continue;
        }
        if (focused.states != (rmgui_style_states_t)st) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T10 BUTTON/%s resolved to the "
                    "set %u: the attribute must survive resolution\n",
                    name, (unsigned)focused.states);
            ++fail;
        }
        /* The set is the only field that may differ; compare the rest. */
        focused.states = plain.states;
        if (expect_identical) {
            if (memcmp(&focused, &plain, sizeof focused) != 0) {
                fprintf(stderr,
                        "rmgui-conformance: FAIL -- T10 BUTTON/%s resolves "
                        "differently from the same set without FOCUSED, but "
                        "the default focus must not be notable "
                        "(border rgba(%u,%u,%u,%u) vs rgba(%u,%u,%u,%u))\n",
                        name, focused.border.r, focused.border.g,
                        focused.border.b, focused.border.a, plain.border.r,
                        plain.border.g, plain.border.b, plain.border.a);
                ++fail;
            }
        } else if (memcmp(&focused.border, &plain.border,
                          sizeof focused.border) == 0) {
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T10 BUTTON/%s ignores the "
                    "focus stroke this declaration assigns: an explicit focus "
                    "treatment must still be honoured\n", name);
            ++fail;
        }
    }
    return fail;
}
