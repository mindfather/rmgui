/*
 * tests/conformance/checks_basic.c — the T1 sheet walk and the basic-control
 * pixel checks of the RMGui conformance harness (contract in internal.h).
 *
 * Responsibility: rmgui_conf_test_check_cells() walks the whole specimen
 * sheet (every library class x every state SET), asserts the resolved record
 * against the independent declared() oracle role by role
 * (check_resolution), and dispatches the per-class pixel checks; it owns the
 * checks for the simple controls (BUTTON with its box model and centred
 * label, DROPDOWN, LIST_ROW, TEXT_FIELD, TAB) and the pressed-label shift rule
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
 * including the WINDOW ones: a class that leaks a frame color into a
 * record it has no business publishing is red here.
 */
static int check_resolution(const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                            const char *class_name, const char *state_name)
{
    int fail = 0;

#define ROLE(NAME)                                                            \
    (fail += rmgui_conf_test_expect_color_eq(rs->NAME, d->NAME, class_name, state_name, #NAME))
    ROLE(background);
    ROLE(border);
    ROLE(text);
    ROLE(text_disabled);
    ROLE(text_placeholder);
    ROLE(overlay_disabled);
    ROLE(track_filled);
    ROLE(thumb);
    ROLE(tick);
    ROLE(mark);
    ROLE(chevron);
    ROLE(item_background);
    ROLE(item_border_focused);
    ROLE(separator);
    ROLE(title_highlight);
    ROLE(title_top);
    ROLE(title_bottom);
    ROLE(inner_border);
    ROLE(bevel_light);
    ROLE(bevel_dark);
    ROLE(title_button);
    ROLE(title_button_hover);
    ROLE(title_button_pressed);
    ROLE(title_button_disabled);
    ROLE(title_button_inactive);
    ROLE(shadow);
    ROLE(fill);
    ROLE(thumb_hover);
    ROLE(thumb_pressed);
    ROLE(thumb_disabled);
    ROLE(arrow);
    ROLE(arrow_hover);
    ROLE(arrow_pressed);
    ROLE(arrow_disabled);
    ROLE(glyph);
    ROLE(glyph_disabled);
    ROLE(grip);
    ROLE(grid);
    ROLE(grid_strong);
    ROLE(crosshair);
    ROLE(up);
    ROLE(down);
    {
        size_t i;
        for (i = 0; i < 6; ++i)
            fail += rmgui_conf_test_expect_color_eq(
                rs->series[i], d->series[i], class_name, state_name, "series");
    }
#undef ROLE
    return fail;
}

/*
 * BUTTON's DISABLED overlay is composited over the face before the stroke
 * and label (the tinted() helper in fixture.c), so the stroke and label ink
 * are expected over the tinted face.
 */
static int check_button(const rmgui_fb_t *fb, rmgui_rect_t r,
                        const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                        rmgui_style_states_t st, const char *state_name)
{
    int fail = 0;
    rmgui_rect_t content;
    rmgui_rect_t block;
    rmgui_rect_t margin;
    rmgui_color_t face = rmgui_conf_test_tinted(
        rmgui_draw_blend(rmgui_conf_test_background(), d->background), d, st);
    rmgui_color_t border = rmgui_draw_blend(face, d->border);
    rmgui_color_t ink = rmgui_conf_test_label_ink(face, d->text, rs->font_px);
    int line_height = rmgui_font_line_height(rs->font_px);
    int text_w = rmgui_font_measure(&rmgui_conf_font, SPECIMEN_TEXT,
                                    sizeof SPECIMEN_TEXT - 1u, rs->font_px);

    /*
     * The box model of §2.1: the one-pixel stroke is reserved OUTSIDE the
     * padding (HTML `border` outside `padding`), and the label is centred in
     * the content box that leaves -- horizontally per line, vertically as a
     * block, one pixel lower while PRESSED.
     */
    content.x = r.x + rs->padding_x + 1;
    content.y = r.y + rs->padding_y + 1;
    content.w = r.w - 2 * (rs->padding_x + 1);
    content.h = r.h - 2 * (rs->padding_y + 1);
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
    /* A label in the face's own colour leaves no ink to find. */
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

/* The chevron may have no fully covered pixel. Validate the authored ink
 * at any coverage, without assuming a particular outline or sample point. */
static int check_chevron_ink(const rmgui_fb_t *fb, rmgui_rect_t slot,
                             rmgui_color_t face, rmgui_color_t ink,
                             const char *state_name)
{
    rmgui_color_t blends[256];
    int peak = 0, x_peak = 0, y_peak = 0, other = 0;
    for (unsigned a = 0; a <= ink.a; ++a) {
        rmgui_color_t sample = ink;
        sample.a = (uint8_t)a;
        blends[a] = rmgui_draw_blend(face, sample);
    }
    for (int y = slot.y; y < slot.y + slot.h; ++y)
        for (int x = slot.x; x < slot.x + slot.w; ++x) {
            const uint8_t *p = rmgui_conf_test_px(fb, x, y);
            if (rmgui_conf_test_same_rgb(p, face))
                continue;
            int a = ink.a;
            while (a > 0 && !rmgui_conf_test_same_rgb(p, blends[a]))
                --a;
            other += a == 0;
            if (a > peak) {
                peak = a;
                x_peak = x;
                y_peak = y;
            }
        }
    ++rmgui_conf_test_checks;
    if (other || (ink.a && (!peak || 2 * peak < ink.a))) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T1 DROPDOWN/%s chevron ink"
                " in (%d,%d %dx%d): peak alpha %d/%u, %d off-color pixels\n",
                state_name, slot.x, slot.y, slot.w, slot.h, peak, (unsigned)ink.a, other);
        return 1;
    }
    if (peak)
        rmgui_conf_test_sample("DROPDOWN", state_name, "chevron in its independently authored colour",
            x_peak, y_peak, rmgui_conf_test_px(fb, x_peak, y_peak));
    return 0;
}

static int check_dropdown(const rmgui_fb_t *fb, rmgui_rect_t r,
                          const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                          const char *state_name)
{
    int fail = 0;
    rmgui_rect_t band;
    rmgui_color_t face = rmgui_draw_blend(rmgui_conf_test_background(), d->background);

    fail += rmgui_conf_test_expect_px(fb, r.x + r.w - 2, r.y + r.h - 2, face, "T1", "DROPDOWN",
                      state_name, "face");
    fail += rmgui_conf_test_expect_px(fb, r.x, r.y + r.h / 2, rmgui_draw_blend(face, d->border), "T1",
                      "DROPDOWN", state_name, "border (left edge)");
    band.x = r.x + rs->padding_x;
    band.y = r.y + (r.h - rs->line_height) / 2;
    band.w = r.w - 2 * rs->padding_x - rs->chevron_width;
    band.h = rs->line_height;
    fail += rmgui_conf_test_expect_present(fb, band,
                           rmgui_conf_test_label_ink(face, d->text, rs->font_px),
                           "T1", "DROPDOWN",
                           state_name,
                           "label ink inside the chevron reservation");
    rmgui_rect_t slot = {band.x + band.w, r.y + rs->padding_y,
                        rs->chevron_width, r.h - 2 * rs->padding_y};
    fail += check_chevron_ink(fb, slot, face, d->chevron, state_name);
    return fail;
}

static int check_list_row(const rmgui_fb_t *fb, rmgui_rect_t r,
                          const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                          const char *state_name)
{
    int fail = 0;
    rmgui_rect_t band;
    rmgui_color_t face = rmgui_draw_blend(rmgui_conf_test_background(), d->background);

    fail += rmgui_conf_test_expect_px(fb, r.x + r.w - 2, r.y + r.h - 2, face, "T1", "LIST_ROW",
                      state_name, "face");
    fail += rmgui_conf_test_expect_px(fb, r.x, r.y + r.h / 2, rmgui_draw_blend(face, d->border), "T1",
                      "LIST_ROW", state_name, "border");
    band.x = r.x + rs->padding_x;
    band.y = r.y + rs->padding_y;
    band.w = r.w - 2 * rs->padding_x;
    band.h = rmgui_font_line_height(rs->font_px);
    fail += rmgui_conf_test_expect_present(fb, band,
                           rmgui_conf_test_label_ink(face, d->text, rs->font_px),
                           "T1", "LIST_ROW",
                           state_name, "label ink at (padding_x, padding_y)");
    return fail;
}

/* The top half holds SPECIMEN_TEXT, the bottom half is empty and shows its
 * hint (sheet.c paint_field). */
static int check_field(const rmgui_fb_t *fb, rmgui_rect_t r,
                       const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                       const char *state_name)
{
    rmgui_rect_t top = rmgui_conf_test_top_half(r);
    rmgui_rect_t band = rmgui_paint_content_box(
        top, rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, rs));
    rmgui_rect_t hint = rmgui_paint_content_box(
        rmgui_conf_test_bottom_half(r), rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, rs));
    int fail = 0;
    rmgui_color_t face = rmgui_draw_blend(rmgui_conf_test_background(), d->background);

    fail += rmgui_conf_test_expect_px(fb, top.x + top.w / 2, top.y + top.h / 2, face, "T1",
                      "TEXT_FIELD", state_name, "background");
    /* The field face strokes exactly border_width nested rings: the innermost
     * ring pixel is border, the next pixel inward is the background. A painter
     * that drew one ring regardless of the declaration fails here. */
    fail += rmgui_conf_test_expect_px(fb, top.x + rs->border_width - 1, top.y + top.h / 2,
                      rmgui_draw_blend(face, d->border), "T1", "TEXT_FIELD", state_name,
                      "innermost border ring at border_width");
    fail += rmgui_conf_test_expect_px(fb, top.x + rs->border_width, top.y + top.h / 2, face,
                      "T1", "TEXT_FIELD", state_name,
                      "background immediately inside border_width");
    /* The specimen text is the field's first row, at its content origin; the
     * empty field's hint takes the same place in the placeholder colour. */
    band.h = rs->line_height;
    fail += rmgui_conf_test_expect_present(fb, band,
                           rmgui_conf_test_label_ink(face, d->text, rs->font_px),
                           "T1", "TEXT_FIELD", state_name,
                           "text ink in the first content row");
    hint.h = rs->line_height;
    fail += rmgui_conf_test_expect_present(fb, hint,
                           rmgui_conf_test_label_ink(face, d->text_placeholder, rs->font_px),
                           "T1", "TEXT_FIELD", state_name,
                           "placeholder ink in the empty field's first content row");
    return fail;
}

static int check_tab(const rmgui_fb_t *fb, rmgui_rect_t r,
                     const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                     rmgui_style_states_t st, const char *state_name)
{
    int fail = 0;
    int selected = (st & RMGUI_STYLE_STATE_SELECTED) != 0;
    int probe_x = r.x + r.w - rs->border_width - 2;
    rmgui_rect_t band;
    rmgui_color_t face = rmgui_draw_blend(rmgui_conf_test_background(), d->background);
    /* The tab's edge IS the record's border role: FOCUSED strokes `border_focused`
     * whatever the face is, which is how SELECTED|FOCUSED reads as both. */
    rmgui_color_t edge = rmgui_draw_blend(face, d->border);

    fail += rmgui_conf_test_expect_px(fb, r.x + r.w / 2, r.y, edge, "T1", "TAB", state_name,
                      "top edge (border_focused when focused)");
    fail += rmgui_conf_test_expect_px(fb, r.x, r.y + r.h / 2, edge, "T1", "TAB", state_name,
                      "left edge");
    fail += rmgui_conf_test_expect_px(fb, r.x + r.w - 1, r.y + r.h / 2, edge, "T1", "TAB",
                      state_name, "right edge");
    fail += rmgui_conf_test_expect_px(fb, probe_x, r.y + rs->border_width - 1, edge, "T1", "TAB",
                      state_name, "top edge is border_width thick");
    fail += rmgui_conf_test_expect_px(fb, probe_x, r.y + rs->border_width, face, "T1", "TAB",
                      state_name, "face immediately inside border_width");
    fail += rmgui_conf_test_expect_px(fb, r.x + r.w / 2, r.y + r.h - 1,
                      selected ? face : edge, "T1", "TAB", state_name,
                      selected ? "selected tab notches into the panel"
                               : "unselected tab closes its bottom edge");
    band.x = r.x + rs->padding_x;
    band.h = rmgui_font_line_height(rs->font_px);
    band.y = r.y + (r.h - band.h) / 2;
    band.w = r.w - 2 * rs->padding_x;
    fail += rmgui_conf_test_expect_present(fb, band,
                           rmgui_conf_test_label_ink(face, d->text, rs->font_px),
                           "T1", "TAB",
                           state_name, "label ink at padding_x, centred vertically");
    return fail;
}

static int check_chart(const rmgui_fb_t *fb, rmgui_rect_t r,
                       const rmgui_conf_test_declared_t *d,
                       const char *state_name)
{
    const rmgui_color_t stripes[11] = {
        d->grid, d->grid_strong, d->crosshair,
        d->series[0], d->series[1], d->series[2],
        d->series[3], d->series[4], d->series[5],
        d->up, d->down
    };
    int fail = 0;
    size_t i;
    fail += rmgui_conf_test_expect_px(fb, r.x, r.y, d->border,
                                      "T1", "CHART", state_name, "border");
    fail += rmgui_conf_test_expect_px(fb, r.x + 4, r.y + 4, d->background,
                                      "T1", "CHART", state_name, "background");
    for (i = 0; i < 11; ++i)
        fail += rmgui_conf_test_expect_px(
            fb, r.x + 10, r.y + 9 + (int)i * 11, stripes[i],
            "T1", "CHART", state_name, "chart colour");
    return fail;
}

/*
 * PROGRESS: two bars in the cell (sheet.c). The upper is determinate at half:
 * its filled extent is floor(inner * HALF / MAXIMUM) device pixels from the
 * leading edge, over an odd inner extent so rounding would show; the lower is
 * empty and carries the specimen label over its bare track.
 */
static int check_progress(const rmgui_fb_t *fb, rmgui_rect_t r,
                          const rmgui_style_resolved_t *rs,
                          const rmgui_conf_test_declared_t *d, const char *state_name)
{
    const rmgui_rect_t upper = rmgui_conf_test_progress_bar(r, rs, 0);
    const rmgui_rect_t lower = rmgui_conf_test_progress_bar(r, rs, 1);
    const int inset = rs->border_width + rs->padding_x;
    const rmgui_rect_t inner = {upper.x + inset, upper.y + inset, upper.w - 2 * inset,
                                upper.h - 2 * inset};
    const rmgui_rect_t inner_lower = {lower.x + inset, lower.y + inset, lower.w - 2 * inset,
                                      lower.h - 2 * inset};
    const int filled = (int)((int64_t)inner.w * PROGRESS_HALF / PROGRESS_MAXIMUM);
    const int mid = inner.y + inner.h / 2;
    const int mid_lower = inner_lower.y + inner_lower.h / 2;
    const rmgui_color_t track = rmgui_draw_blend(rmgui_conf_test_background(), d->background);
    const rmgui_color_t fill = rmgui_draw_blend(track, d->fill);
    const rmgui_color_t edge = rmgui_draw_blend(track, d->border);
    const rmgui_color_t ink = rmgui_conf_test_label_ink(track, d->text, rs->font_px);
    int fail = 0;

    ++rmgui_conf_test_checks;
    if (inner.w <= 1 || filled <= 0 || filled >= inner.w || inner.h <= 0) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- T1 PROGRESS/%s: the specimen bar "
                "leaves an interior of %dx%d, so no fill boundary can be read\n",
                state_name, inner.w, inner.h);
        return 1;
    }
    fail += rmgui_conf_test_expect_eq_int(inner.w % 2, 1, "T1", "PROGRESS", state_name,
                                          "the specimen interior is an odd extent");
    fail += rmgui_conf_test_expect_px(fb, upper.x, upper.y + upper.h / 2, edge, "T1",
                                      "PROGRESS", state_name, "outline (left edge)");
    fail += rmgui_conf_test_expect_px(fb, upper.x + upper.w / 2, upper.y, edge, "T1",
                                      "PROGRESS", state_name, "outline (top edge)");
    fail += rmgui_conf_test_expect_px(fb, upper.x + upper.w - 1, upper.y + upper.h / 2, edge,
                                      "T1", "PROGRESS", state_name, "outline (right edge)");
    if (rs->padding_x > 0)
        fail += rmgui_conf_test_expect_px(fb, upper.x + rs->border_width, mid, track, "T1",
                                          "PROGRESS", state_name, "track in the padding");
    fail += rmgui_conf_test_expect_px(fb, inner.x, mid, fill, "T1", "PROGRESS",
                                      state_name, "fill at the leading edge");
    fail += rmgui_conf_test_expect_px(fb, inner.x + filled - 1, mid, fill, "T1", "PROGRESS",
                                      state_name, "last filled pixel is floor(inner * value / maximum)");
    fail += rmgui_conf_test_expect_px(fb, inner.x + filled, mid, track, "T1", "PROGRESS",
                                      state_name, "first unfilled pixel");
    fail += rmgui_conf_test_expect_px(fb, inner.x + inner.w - 1, mid, track, "T1",
                                      "PROGRESS", state_name, "track at the trailing edge");
    fail += rmgui_conf_test_expect_px(fb, inner.x + 3, inner.y, fill, "T1", "PROGRESS",
                                      state_name, "fill reaches the top of the interior");
    fail += rmgui_conf_test_expect_px(fb, inner.x + 3, inner.y + inner.h - 1, fill, "T1",
                                      "PROGRESS", state_name,
                                      "fill reaches the bottom of the interior");
    fail += rmgui_conf_test_expect_px(fb, upper.x - 1, upper.y + upper.h / 2,
                                      rmgui_conf_test_background(), "T1", "PROGRESS",
                                      state_name, "nothing left of the bar");
    fail += rmgui_conf_test_expect_px(fb, upper.x + upper.w, upper.y + upper.h / 2,
                                      rmgui_conf_test_background(), "T1", "PROGRESS",
                                      state_name, "nothing right of the bar");
    fail += rmgui_conf_test_expect_px(fb, upper.x + upper.w / 2, upper.y - 1,
                                      rmgui_conf_test_background(), "T1", "PROGRESS",
                                      state_name, "nothing above the bar");
    fail += rmgui_conf_test_expect_px(fb, inner_lower.x, mid_lower, track, "T1", "PROGRESS",
                                      state_name, "an empty bar has no fill at its leading edge");
    fail += rmgui_conf_test_expect_px(fb, inner_lower.x + inner_lower.w - 1, mid_lower, track,
                                      "T1", "PROGRESS", state_name,
                                      "an empty bar has no fill at its trailing edge");
    if (!rmgui_conf_test_same_color_rgb(ink, track))
        fail += rmgui_conf_test_expect_present(fb, lower, ink, "T1", "PROGRESS", state_name,
                                               "label ink over the empty bar's track");
    return fail;
}

/*
 * SCROLLBAR: one overflowing vertical pane (sheet.c) at offset 0. The lane is
 * the track colour inside a one-pixel outline, the thumb's ink starts two
 * pixels in from that outline and its colour is the whole-bar thumb role the
 * state set selects; the pane's content area is left alone.
 */
static int check_scrollbar(const rmgui_fb_t *fb, rmgui_rect_t r,
                           const rmgui_conf_test_declared_t *d,
                           rmgui_style_states_t st, const char *state_name)
{
    rmgui_scroll_t pane;
    rmgui_rect_t lane, thumb;
    rmgui_color_t track, edge, ink;
    int fail = 0;

    rmgui_conf_test_scroll_pane(r, st, &pane);
    lane = pane.vertical.track;
    thumb = pane.vertical.thumb;
    ++rmgui_conf_test_checks;
    if (lane.w <= 4 || thumb.h <= 2 || lane.h <= thumb.h + 4) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- T1 SCROLLBAR/%s: the overflowing "
                "pane has lane %dx%d and thumb %dx%d\n",
                state_name, lane.w, lane.h, thumb.w, thumb.h);
        return 1;
    }
    track = rmgui_draw_blend(rmgui_conf_test_background(), d->background);
    edge = rmgui_draw_blend(track, d->border);
    ink = rmgui_draw_blend(track, d->thumb);
    fail += rmgui_conf_test_expect_px(fb, lane.x + lane.w / 2, lane.y + lane.h - 3, track,
                                      "T1", "SCROLLBAR", state_name, "lane below the thumb");
    fail += rmgui_conf_test_expect_px(fb, lane.x, lane.y + lane.h - 3, edge, "T1",
                                      "SCROLLBAR", state_name, "outline (left edge)");
    fail += rmgui_conf_test_expect_px(fb, lane.x + lane.w / 2, lane.y, edge, "T1",
                                      "SCROLLBAR", state_name, "outline (top edge)");
    fail += rmgui_conf_test_expect_px(fb, thumb.x + 1, thumb.y + thumb.h / 2, track, "T1",
                                      "SCROLLBAR", state_name,
                                      "lane between the outline and the thumb ink");
    fail += rmgui_conf_test_expect_px(fb, thumb.x + thumb.w / 2, thumb.y + thumb.h / 2, ink,
                                      "T1", "SCROLLBAR", state_name,
                                      "thumb ink in the state's thumb colour");
    fail += rmgui_conf_test_expect_px(fb, lane.x - 1, lane.y + lane.h / 2,
                                      rmgui_conf_test_background(), "T1", "SCROLLBAR",
                                      state_name, "the pane's content area is untouched");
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
            if (rs.min_height > CELL_H)
                fail += rmgui_conf_test_expect_eq_int(CELL_H, rs.min_height, "T1", rmgui_conf_test_classes[i].name,
                                      name.text,
                                      "specimen cell is smaller than the "
                                      "declared minimum height");
            switch (rmgui_conf_test_classes[i].class_id) {
            case RMGUI_STYLE_CLASS_BUTTON:
                fail += check_button(fb, r, &rs, &d, st, name.text);
                break;
            case RMGUI_STYLE_CLASS_DROPDOWN:
                fail += check_dropdown(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_SLIDER:
                fail += rmgui_conf_test_check_slider(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_CHOICE:
                fail += rmgui_conf_test_check_choice(fb, r, &rs, &d, st, name.text);
                break;
            case RMGUI_STYLE_CLASS_LIST_ROW:
                fail += check_list_row(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_TEXT_FIELD:
                fail += check_field(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_TAB:
                fail += check_tab(fb, r, &rs, &d, st, name.text);
                break;
            case RMGUI_STYLE_CLASS_WINDOW:
                fail += rmgui_conf_test_check_window_frame(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_CONTEXT_MENU:
                fail += rmgui_conf_test_check_context_menu(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_CHART:
                fail += check_chart(fb, r, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_PROGRESS:
                fail += check_progress(fb, r, &rs, &d, name.text);
                break;
            case RMGUI_STYLE_CLASS_SCROLLBAR:
                fail += check_scrollbar(fb, r, &d, st, name.text);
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
                          rmgui_draw_blend(rmgui_conf_test_background(), normal.background),
                          normal.text, rs_normal.font_px),
                      &row_normal) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T1 BUTTON/NORMAL label "
                        "has no ink to measure the press shift against\n");
        return 1;
    }
    if (first_ink_row(fb, interior(r_pressed),
                      rmgui_conf_test_label_ink(
                          rmgui_draw_blend(rmgui_conf_test_background(), pressed.background),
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
