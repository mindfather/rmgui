/*
 * tests/conformance/checks_basic.c — the T1 sheet walk and the basic-control
 * pixel checks of the RMGui conformance harness (contract in internal.h).
 *
 * Responsibility: rmgui_conf_test_check_cells() walks the whole specimen
 * sheet (every library class x every state SET), asserts the resolved record
 * against the independent declared() oracle role by role
 * (check_resolution), and dispatches the per-class pixel checks; it owns the
 * checks for the simple controls (BUTTON with its box model and centred
 * label, DROPDOWN, LIST_ROW, FIELD, TAB) and the pressed-label shift rule
 * (rmgui_conf_test_check_press_shift). The composite-widget checks it
 * dispatches to live in checks_frame.c.
 *
 * State owner: none — every expectation goes through the fixture primitives
 * and increments the family counters owned by fixture.c.
 *
 * Dependencies: the declared() oracle (declared.c), sheet geometry and the
 * composite color helpers (fixture.c, sheet.c), font.h metrics,
 * internal.h. Test-only: the product never includes or links this unit.
 */
#include "rmgui/rmgui.h"

#include <stdio.h>

#include "rmgui/style_schema.h"
#include "rmgui/font.h"

/* Family fixture contract: geometry, oracle, counters and assertions. */
#include "internal.h"

/*
 * The record itself, role by role. Every class is checked against every role,
 * including the WINDOW_FRAME ones: a class that leaks a frame color into a
 * record it has no business publishing is red here.
 */
static int check_resolution(const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                            const char *class_name, const char *state_name)
{
    int fail = 0;

#define ROLE(NAME)                                                            \
    (fail += rmgui_conf_test_expect_color_eq(rs->NAME, d->NAME, class_name, state_name, #NAME))
    ROLE(face);
    ROLE(border);
    ROLE(text);
    ROLE(focus);
    ROLE(fill);
    ROLE(thumb);
    ROLE(notch);
    ROLE(surface);
    ROLE(separator);
    ROLE(frame_outer);
    ROLE(frame_inner);
    ROLE(title_edge);
    ROLE(title_top);
    ROLE(title_bot);
    ROLE(bevel_light);
    ROLE(bevel_dark);
    ROLE(button_face);
    ROLE(tab_face);
    ROLE(taskbar_hi);
    ROLE(taskbar_top);
    ROLE(taskbar_mid);
    ROLE(taskbar_bot);
    ROLE(text_dim);
    ROLE(text_edge);
    ROLE(desktop);
#undef ROLE
    return fail;
}

/*
 * BUTTON's DISABLED tint is handled by the tinted() helper in fixture.c; the
 * check here reads every expectation through it.
 */
static int check_button(const rmgui_fb_t *fb, rmgui_rect_t r,
                        const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                        rmgui_style_states_t st, const char *state_name)
{
    int fail = 0;
    rmgui_rect_t content;
    rmgui_rect_t block;
    rmgui_rect_t margin;
    rmgui_color_t raw_face = rmgui_draw_blend(rmgui_conf_test_background(), d->face);
    rmgui_color_t face = rmgui_conf_test_tinted(raw_face, d, st);
    rmgui_color_t border = rmgui_conf_test_tinted(rmgui_draw_blend(raw_face, d->border), d, st);
    rmgui_color_t ink = rmgui_conf_test_tinted(
        rmgui_conf_test_label_ink(raw_face, d->text, rs->font_px), d, st);
    int line_height = rmgui_font_line_height(rs->font_px);
    int text_w = rmgui_font_measure(&rmgui_conf_font, SPECIMEN_TEXT,
                                    sizeof SPECIMEN_TEXT - 1u, rs->font_px);

    /*
     * The box model of §2.1: the one-pixel stroke is reserved OUTSIDE the
     * padding (HTML `border` outside `padding`), and the label is centred in
     * the content box that leaves -- horizontally per line, vertically as a
     * block, one pixel lower while PRESSED.
     */
    content.x = r.x + rs->pad_x + 1;
    content.y = r.y + rs->pad_y + 1;
    content.w = r.w - 2 * (rs->pad_x + 1);
    content.h = r.h - 2 * (rs->pad_y + 1);
    block.x = content.x + (content.w - text_w) / 2;
    block.y = content.y + (content.h - line_height) / 2 +
              ((st & RMGUI_STYLE_STATE_PRESSED) != 0);
    block.w = text_w;
    block.h = line_height;

    fail += rmgui_conf_test_expect_px(fb, r.x + r.w - 2, r.y + r.h - 2, face, "T1", "BUTTON",
                      state_name, "face");
    fail += rmgui_conf_test_expect_px(fb, r.x, r.y + r.h / 2, border, "T1", "BUTTON",
                      state_name, "border (left edge)");
    fail += rmgui_conf_test_expect_px(fb, r.x + r.w - 1, r.y + r.h / 2, border, "T1", "BUTTON",
                      state_name, "border (right edge)");
    /*
     * A declaration may hide its own label: an OPAQUE disabled tint paints
     * over the ink, and then "where is the label" has no declared answer --
     * the fixture declares exactly that (disabled=text-dim, alpha 255). The
     * label assertions therefore run when, and only when, the declaration
     * makes the ink distinguishable from the face it sits on.
     */
    if (!rmgui_conf_test_same_color_rgb(ink, face)) {
        fail += rmgui_conf_test_expect_present(fb, block, ink, "T1", "BUTTON", state_name,
                               "label ink centred in the content box");
        /*
         * Centring is the assertion, not the presence: a label drawn at the
         * padding corner leaves ink in the margins a centred block never
         * touches. One pixel of slack on each side absorbs the odd-width
         * rounding the painter and rmgui_font_measure can disagree about.
         */
        margin.x = content.x;
        margin.y = content.y;
        margin.w = block.x - content.x - 1;
        margin.h = content.h;
        fail += rmgui_conf_test_expect_absent(fb, margin, ink, "T1", "BUTTON", state_name,
                              "no label ink left of the centred block");
        margin.x = block.x + block.w + 1;
        margin.w = content.x + content.w - margin.x;
        fail += rmgui_conf_test_expect_absent(fb, margin, ink, "T1", "BUTTON", state_name,
                              "no label ink right of the centred block");
        margin.x = content.x;
        margin.w = content.w;
        margin.h = block.y - content.y - 1;
        fail += rmgui_conf_test_expect_absent(fb, margin, ink, "T1", "BUTTON", state_name,
                              "no label ink above the centred block");
        margin.y = block.y + block.h + 1;
        margin.h = content.y + content.h - margin.y;
        fail += rmgui_conf_test_expect_absent(fb, margin, ink, "T1", "BUTTON", state_name,
                              "no label ink below the centred block");
    }
    return fail;
}

static int check_dropdown(const rmgui_fb_t *fb, rmgui_rect_t r,
                          const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                          const rmgui_style_snapshot_t *s, const char *state_name)
{
    int fail = 0;
    rmgui_rect_t band;
    rmgui_color_t face = rmgui_draw_blend(rmgui_conf_test_background(), d->face);
    int cx;
    int cy;

    fail += rmgui_conf_test_expect_px(fb, r.x + r.w - 2, r.y + r.h - 2, face, "T1", "DROPDOWN",
                      state_name, "face");
    fail += rmgui_conf_test_expect_px(fb, r.x, r.y + r.h / 2, rmgui_draw_blend(face, d->border), "T1",
                      "DROPDOWN", state_name, "border (left edge)");
    band.x = r.x + rs->pad_x;
    band.y = r.y + (r.h - rs->line_height) / 2;
    band.w = r.w - 2 * rs->pad_x - s->dropdown.chevron_w;
    band.h = rs->line_height;
    fail += rmgui_conf_test_expect_present(fb, band,
                           rmgui_conf_test_label_ink(face, d->text, rs->font_px),
                           "T1", "DROPDOWN",
                           state_name,
                           "label ink inside the chevron reservation");
    cx = r.x + r.w - rs->pad_x - 3;
    cy = r.y + r.h / 2 - 1;
    band.x = cx - 4;
    band.y = cy - 3;
    band.w = 9;
    band.h = 7;
    fail += rmgui_conf_test_expect_present(fb, band, rmgui_draw_blend(face, d->focus), "T1", "DROPDOWN",
                           state_name, "chevron in the record's focus color");
    return fail;
}

static int check_list_row(const rmgui_fb_t *fb, rmgui_rect_t r,
                          const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                          const char *state_name)
{
    int fail = 0;
    rmgui_rect_t band;
    rmgui_color_t face = rmgui_draw_blend(rmgui_conf_test_background(), d->face);

    fail += rmgui_conf_test_expect_px(fb, r.x + r.w - 2, r.y + r.h - 2, face, "T1", "LIST_ROW",
                      state_name, "face");
    fail += rmgui_conf_test_expect_px(fb, r.x, r.y + r.h / 2, rmgui_draw_blend(face, d->border), "T1",
                      "LIST_ROW", state_name, "border");
    band.x = r.x + rs->pad_x;
    band.y = r.y + rs->pad_y;
    band.w = r.w - 2 * rs->pad_x;
    band.h = rmgui_font_line_height(rs->font_px);
    fail += rmgui_conf_test_expect_present(fb, band,
                           rmgui_conf_test_label_ink(face, d->text, rs->font_px),
                           "T1", "LIST_ROW",
                           state_name, "label ink at (pad_x, pad_y)");
    return fail;
}

static int check_field(const rmgui_fb_t *fb, rmgui_rect_t r,
                       const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                       const char *state_name)
{
    rmgui_rect_t band = rmgui_paint_content_box(
        r, rmgui_paint_face_inset(RMGUI_STYLE_CLASS_FIELD, rs));
    int fail = 0;
    rmgui_color_t face = rmgui_draw_blend(rmgui_conf_test_background(), d->face);

    fail += rmgui_conf_test_expect_px(fb, r.x + r.w / 2, r.y + r.h / 2, face, "T1",
                      "FIELD", state_name, "surface");
    /* The field face strokes exactly border_w nested rings: the innermost
     * ring pixel is border, the next pixel inward is the surface. A painter
     * that drew one ring regardless of the declaration fails here. */
    fail += rmgui_conf_test_expect_px(fb, r.x + rs->border_w - 1, r.y + r.h / 2,
                      rmgui_draw_blend(face, d->border), "T1", "FIELD", state_name,
                      "innermost border ring at border_w");
    fail += rmgui_conf_test_expect_px(fb, r.x + rs->border_w, r.y + r.h / 2, face, "T1",
                      "FIELD", state_name,
                      "surface immediately inside border_w");
    /* The specimen text is the field's first row, at its content origin. */
    band.h = rs->line_height;
    fail += rmgui_conf_test_expect_present(fb, band,
                           rmgui_conf_test_label_ink(face, d->text, rs->font_px),
                           "T1", "FIELD", state_name,
                           "text ink in the first content row");
    return fail;
}

static int check_tab(const rmgui_fb_t *fb, rmgui_rect_t r,
                     const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                     rmgui_style_states_t st, const char *state_name)
{
    int fail = 0;
    int selected = (st & RMGUI_STYLE_STATE_SELECTED) != 0;
    int probe_x = r.x + r.w - rs->border_w - 2;
    rmgui_rect_t band;
    rmgui_color_t face = rmgui_draw_blend(rmgui_conf_test_background(), d->face);
    /* The tab's edge IS the record's border role: FOCUSED strokes `focus`
     * whatever the face is, which is how SELECTED|FOCUSED reads as both. */
    rmgui_color_t edge = rmgui_draw_blend(face, d->border);

    fail += rmgui_conf_test_expect_px(fb, r.x + r.w / 2, r.y, edge, "T1", "TAB", state_name,
                      "top edge (focus color when focused)");
    fail += rmgui_conf_test_expect_px(fb, r.x, r.y + r.h / 2, edge, "T1", "TAB", state_name,
                      "left edge");
    fail += rmgui_conf_test_expect_px(fb, r.x + r.w - 1, r.y + r.h / 2, edge, "T1", "TAB",
                      state_name, "right edge");
    fail += rmgui_conf_test_expect_px(fb, probe_x, r.y + rs->border_w - 1, edge, "T1", "TAB",
                      state_name, "top edge is border_w thick");
    fail += rmgui_conf_test_expect_px(fb, probe_x, r.y + rs->border_w, face, "T1", "TAB",
                      state_name, "face immediately inside border_w");
    fail += rmgui_conf_test_expect_px(fb, r.x + r.w / 2, r.y + r.h - 1,
                      selected ? face : edge, "T1", "TAB", state_name,
                      selected ? "selected tab notches into the panel"
                               : "unselected tab closes its bottom edge");
    band.x = r.x + rs->pad_x;
    band.y = r.y + rs->pad_y;
    band.w = r.w - 2 * rs->pad_x;
    band.h = rmgui_font_line_height(rs->font_px);
    fail += rmgui_conf_test_expect_present(fb, band,
                           rmgui_conf_test_label_ink(face, d->text, rs->font_px),
                           "T1", "TAB",
                           state_name, "label ink at (pad_x, pad_y)");
    return fail;
}

int rmgui_conf_test_check_cells(const rmgui_fb_t *fb, const rmgui_style_snapshot_t *s)
{
    size_t i;
    rmgui_style_states_t st;
    int fail = 0;

    for (i = 0; i < sizeof rmgui_conf_test_classes / sizeof rmgui_conf_test_classes[0]; ++i) {
        if (!rmgui_conf_test_classes[i].library)
            continue;
        for (st = 0; st < STATE_SET_COUNT; ++st) {
            rmgui_style_resolved_t rs;
            rmgui_conf_test_declared_t d;
            rmgui_conf_test_state_name_t name = rmgui_conf_test_state_name(st);
            rmgui_rect_t r = rmgui_conf_test_cell_rect(rmgui_conf_test_classes[i].class_id, st);

            if (rmgui_style_resolve(s, rmgui_conf_test_classes[i].class_id, st, SHEET_FONT_PX,
                                 SHEET_SCALE, &rs) != 0) {
                fprintf(stderr,
                        "rmgui-conformance: FAIL -- T1 %s/%s did not "
                        "resolve\n",
                        rmgui_conf_test_classes[i].name, name.text);
                ++fail;
                continue;
            }
            ++rmgui_conf_test_checks;
            if (rs.states != st) {
                fprintf(stderr,
                        "rmgui-conformance: FAIL -- T1 %s/%s: the record was "
                        "resolved for state set %u, not the one asked for "
                        "(%u)\n",
                        rmgui_conf_test_classes[i].name, name.text, rs.states, st);
                ++fail;
            }
            rmgui_conf_test_declared(s, rmgui_conf_test_classes[i].class_id, st, &d);
            fail += check_resolution(&rs, &d, rmgui_conf_test_classes[i].name, name.text);
            if (rs.min_h > CELL_H)
                fail += rmgui_conf_test_expect_eq_int(CELL_H, rs.min_h, "T1", rmgui_conf_test_classes[i].name,
                                      name.text,
                                      "specimen cell is smaller than the "
                                      "declared minimum height");
            switch (rmgui_conf_test_classes[i].class_id) {
            case RMGUI_STYLE_CLASS_BUTTON:
                fail += check_button(fb, r, &rs, &d, st, name.text);
                break;
            case RMGUI_STYLE_CLASS_DROPDOWN:
                fail += check_dropdown(fb, r, &rs, &d, s, name.text);
                break;
            case RMGUI_STYLE_CLASS_SLIDER:
                fail += rmgui_conf_test_check_slider(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_RADIO:
                fail += rmgui_conf_test_check_radio(fb, r, &rs, &d, st, name.text);
                break;
            case RMGUI_STYLE_CLASS_LIST_ROW:
                fail += check_list_row(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_FIELD:
                fail += check_field(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_TAB:
                fail += check_tab(fb, r, &rs, &d, st, name.text);
                break;
            case RMGUI_STYLE_CLASS_WINDOW_FRAME:
                fail += rmgui_conf_test_check_window_frame(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_CONTEXT_MENU:
                fail += rmgui_conf_test_check_context_menu(fb, r, &rs, &d, name.text);
                break;
            default:
                break;
            }
        }
    }
    return fail;
}

/*
 * The pressed label shift is a painter rule (button.h, rmgui_button_paint), not a declared
 * metric, so it is checked as a rule: the label's topmost inked row in the
 * PRESSED cell sits exactly one pixel below the NORMAL cell's. The two cells
 * declare different faces, so each one's ink is derived from its own.
 */
static int first_ink_row(const rmgui_fb_t *fb, rmgui_rect_t band,
                         rmgui_color_t ink, int *out_row)
{
    int x;
    int y;

    for (y = band.y; y < band.y + band.h; ++y) {
        if (y < 0 || y >= fb->height)
            continue;
        for (x = band.x; x < band.x + band.w; ++x) {
            if (x < 0 || x >= fb->width)
                continue;
            if (rmgui_conf_test_same_rgb(rmgui_conf_test_px(fb, x, y), ink)) {
                *out_row = y;
                return 0;
            }
        }
    }
    return -1;
}

/* The cell interior: everything the painter may ink, stroke excluded. */
static rmgui_rect_t interior(rmgui_rect_t r)
{
    r.x += 1;
    r.y += 1;
    r.w -= 2;
    r.h -= 2;
    return r;
}

int rmgui_conf_test_check_press_shift(const rmgui_fb_t *fb,
                             const rmgui_style_snapshot_t *s)
{
    rmgui_rect_t r_normal = rmgui_conf_test_cell_rect(RMGUI_STYLE_CLASS_BUTTON,
                                   RMGUI_STYLE_STATE_NORMAL);
    rmgui_rect_t r_pressed = rmgui_conf_test_cell_rect(RMGUI_STYLE_CLASS_BUTTON,
                                    RMGUI_STYLE_STATE_PRESSED);
    rmgui_conf_test_declared_t normal;
    rmgui_conf_test_declared_t pressed;
    rmgui_style_resolved_t rs_normal;
    rmgui_style_resolved_t rs_pressed;
    int row_normal = 0;
    int row_pressed = 0;

    if (rmgui_style_resolve(s, RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL,
                            SHEET_FONT_PX, SHEET_SCALE, &rs_normal) != 0 ||
        rmgui_style_resolve(s, RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_PRESSED,
                            SHEET_FONT_PX, SHEET_SCALE, &rs_pressed) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T1 BUTTON NORMAL/PRESSED "
                        "did not resolve for the press shift\n");
        return 1;
    }
    rmgui_conf_test_declared(s, RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &normal);
    rmgui_conf_test_declared(s, RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_PRESSED, &pressed);
    if (first_ink_row(fb, interior(r_normal),
                      rmgui_conf_test_label_ink(
                          rmgui_draw_blend(rmgui_conf_test_background(), normal.face),
                          normal.text, rs_normal.font_px),
                      &row_normal) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T1 BUTTON/NORMAL label "
                        "has no ink to measure the press shift against\n");
        return 1;
    }
    if (first_ink_row(fb, interior(r_pressed),
                      rmgui_conf_test_label_ink(
                          rmgui_draw_blend(rmgui_conf_test_background(), pressed.face),
                          pressed.text, rs_pressed.font_px),
                      &row_pressed) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T1 BUTTON/PRESSED label "
                        "has no ink\n");
        return 1;
    }
    return rmgui_conf_test_expect_eq_int(row_pressed - r_pressed.y - (row_normal - r_normal.y),
                         1, "T1", "BUTTON", "PRESSED",
                         "label shifts one pixel down while pressed");
}
