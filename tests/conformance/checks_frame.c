/*
 * tests/conformance/checks_frame.c — the composite-widget T1 pixel checks of
 * the RMGui conformance harness (contract in internal.h).
 *
 * Responsibility: the pixel forensics for the specimens a single expectation
 * cannot pin — SLIDER (two sliders in one cell: the declared thumb border,
 * the track_height thickness, the detent ticks), CHOICE (box and disc, the
 * SELECTED indicator), WINDOW (the arranged chrome, the title
 * gradient stops and the title ink over that gradient), and CONTEXT_MENU
 * (the measured box model, separator, per-action faces). Called only from
 * check_cells in checks_basic.c.
 *
 * State owner: none — every expectation goes through the fixture primitives
 * and increments the family counters owned by fixture.c.
 *
 * Dependencies: the declared() oracle (declared.c), the chrome arrangement
 * and rect halves (sheet.c), the compositing helpers (fixture.c), font.h,
 * internal.h. Test-only: the product never includes or links this unit.
 */
#include "rmgui/rmgui.h"

#include <stdio.h>

#include "rmgui/style_schema.h"
#include "rmgui/font.h"

/* Family fixture contract: geometry, oracle, counters and assertions. */
#include "internal.h"

int rmgui_conf_test_check_slider(const rmgui_fb_t *fb, rmgui_rect_t cell,
                        const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                        const char *state_name)
{
    int fail = 0;
    rmgui_rect_t r = rmgui_conf_test_top_half(cell);
    rmgui_rect_t detent = rmgui_conf_test_bottom_half(cell);
    rmgui_color_t bg = rmgui_conf_test_background();
    rmgui_color_t track = rmgui_draw_blend(bg, d->background);
    int track_x = r.x + rs->thumb_width / 2;
    int track_w = r.w - rs->thumb_width;
    int track_y = r.y + (r.h - rs->track_height) / 2;
    int thumb_x = track_x + track_w / 2;
    /* The thumb is taller than the track: its top row lies over the track
     * only when the declared track_height reaches it. */
    rmgui_color_t under_thumb =
        track_y <= r.y + 2 && r.y + 2 < track_y + rs->track_height ? track : bg;
    size_t i;

    /* Plain slider at 1 of 2: track, fill up to the value, thumb with the
     * declared border, and nothing above a track that is exactly
     * track_height tall. */
    fail += rmgui_conf_test_expect_px(fb, track_x + track_w - 2, track_y + rs->track_height / 2,
                      track, "T1", "SLIDER", state_name, "track");
    fail += rmgui_conf_test_expect_px(fb, track_x + 1, track_y + rs->track_height / 2,
                      rmgui_draw_blend(track, d->track_filled), "T1", "SLIDER", state_name,
                      "filled track");
    fail += rmgui_conf_test_expect_px(fb, track_x + track_w - 2, track_y - 1, bg, "T1",
                      "SLIDER", state_name,
                      "track height (row above the declared track_height)");
    fail += rmgui_conf_test_expect_px(fb, thumb_x, r.y + 2 + (r.h - 4) / 2,
                      rmgui_draw_blend(track, d->thumb), "T1", "SLIDER", state_name,
                      "thumb");
    fail += rmgui_conf_test_expect_px(fb, thumb_x - rs->thumb_width / 2, r.y + 2,
                      rmgui_draw_blend(rmgui_draw_blend(under_thumb, d->thumb), d->border), "T1",
                      "SLIDER", state_name, "thumb border");

    /* Detent slider: one tick per detent at the value's track column. */
    track_x = detent.x + rs->thumb_width / 2;
    track_w = detent.w - rs->thumb_width;
    track_y = detent.y + (detent.h - rs->track_height) / 2;
    for (i = 0; i < sizeof rmgui_conf_test_detents /
                        sizeof rmgui_conf_test_detents[0]; ++i) {
        int tick_x = track_x + (int)(rmgui_conf_test_detents[i] * track_w /
                                    DETENT_SLIDER_MAX);
        fail += rmgui_conf_test_expect_px(fb, tick_x, track_y - 2,
                          rmgui_draw_blend(bg, d->tick), "T1", "SLIDER",
                          state_name, i == 0 ? "detent tick (first detent)"
                                             : "detent tick (last detent)");
    }
    return fail;
}

int rmgui_conf_test_check_choice(const rmgui_fb_t *fb, rmgui_rect_t cell,
                       const rmgui_style_resolved_t *rs, const rmgui_conf_test_declared_t *d,
                       rmgui_style_states_t st, const char *state_name)
{
    int fail = 0;
    int selected = (st & RMGUI_STYLE_STATE_SELECTED) != 0;
    rmgui_rect_t box = rmgui_conf_test_left_half(cell);
    rmgui_rect_t disc = rmgui_conf_test_right_half(cell);
    rmgui_rect_t indicator;
    rmgui_rect_t band;
    rmgui_color_t bg = rmgui_conf_test_background();
    rmgui_color_t box_face = rmgui_draw_blend(bg, d->background);
    rmgui_color_t rim = rmgui_draw_blend(bg, d->border);
    rmgui_color_t disc_face = rmgui_draw_blend(rim, d->background);
    int size = rs->indicator_size;
    int x;
    int y;

    if (size > box.h - 4)
        size = box.h - 4;
    x = box.x + 2;
    y = box.y + (box.h - size) / 2;
    fail += rmgui_conf_test_expect_px(fb, x + 1, y + 1, box_face, "T1", "CHOICE", state_name,
                      "checkbox face");
    fail += rmgui_conf_test_expect_px(fb, x, y + size / 2, rmgui_draw_blend(box_face, d->border), "T1",
                      "CHOICE", state_name, "checkbox border");
    if (selected) {
        indicator.x = x;
        indicator.y = y;
        indicator.w = size;
        indicator.h = size;
        fail += rmgui_conf_test_expect_present(fb, indicator, rmgui_draw_blend(box_face, d->mark), "T1",
                               "CHOICE", state_name,
                               "checkbox tick (choice.mark)");
    }
    x = disc.x + 2;
    y = disc.y + (disc.h - size) / 2;
    fail += rmgui_conf_test_expect_px(fb, x + size / 2, y + size / 2,
                      selected ? rmgui_draw_blend(disc_face, d->mark) : disc_face, "T1",
                      "CHOICE", state_name,
                      selected ? "radio disc (selected)"
                               : "radio disc (face)");
    fail += rmgui_conf_test_expect_px(fb, x, y + size / 2, rim, "T1", "CHOICE", state_name,
                      "radio rim");
    band.x = x + size + 6;
    band.y = disc.y + (cell.h - rmgui_font_line_height(rs->font_px)) / 2;
    band.w = disc.x + disc.w - band.x;
    band.h = rmgui_font_line_height(rs->font_px);
    fail += rmgui_conf_test_expect_present(fb, band,
                           rmgui_conf_test_label_ink(bg, d->text, rs->font_px),
                           "T1", "CHOICE",
                           state_name, "label ink in the host palette color");
    return fail;
}

/*
 * The title label sits on the gradient, so the ink it must show is the
 * declared text's most covered pixel over the gradient row it lands on. The
 * row colors come from the library's own rmgui_draw_vgrad_color over the
 * three declared stops, not from a restatement of the ramp.
 */
static int check_frame_label(const rmgui_fb_t *fb, rmgui_rect_t label,
                             rmgui_rect_t title, const rmgui_conf_test_declared_t *d,
                             int font_px, const char *state_name)
{
    rmgui_draw_vgrad_stop_t bar[3];
    int y;
    int found = 0;

    ++rmgui_conf_test_checks;
    if (title.h <= 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T1 WINDOW/%s title "
                        "bar has no height\n", state_name);
        return 1;
    }
    bar[0] = (rmgui_draw_vgrad_stop_t){0, d->title_highlight};
    bar[1] = (rmgui_draw_vgrad_stop_t){1, d->title_top};
    bar[2] = (rmgui_draw_vgrad_stop_t){title.h - 1, d->title_bottom};
    for (y = label.y; !found && y < label.y + label.h; ++y) {
        rmgui_color_t under;
        rmgui_color_t ink;
        int row = y - title.y;
        int x;

        if (row < 0 || row >= title.h || y < 0 || y >= fb->height)
            continue;
        under = rmgui_draw_vgrad_color(bar, 3, row);
        under.a = 255u;
        ink = rmgui_conf_test_label_ink(under, d->text, font_px);
        for (x = label.x; x < label.x + label.w; ++x) {
            if (x < 0 || x >= fb->width)
                continue;
            if (rmgui_conf_test_same_rgb(rmgui_conf_test_px(fb, x, y), ink)) {
                rmgui_conf_test_sample("WINDOW", state_name, "title ink", x, y,
                       rmgui_conf_test_px(fb, x, y));
                found = 1;
                break;
            }
        }
    }
    if (found)
        return 0;
    fprintf(stderr,
            "rmgui-conformance: FAIL -- T1 WINDOW/%s title ink: no "
            "pixel of the declared rgb(%d,%d,%d) over the declared title "
            "gradient inside the label band (%d,%d %dx%d)\n",
            state_name, d->text.r, d->text.g, d->text.b, label.x, label.y,
            label.w, label.h);
    return 1;
}

int rmgui_conf_test_check_window_frame(const rmgui_fb_t *fb, rmgui_rect_t r,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_conf_test_declared_t *d, const char *state_name)
{
    rmgui_window_frame_window_t chrome;
    const rmgui_window_frame_window_t *w = &chrome;
    int fail = 0;

    ++rmgui_conf_test_checks;
    if (rmgui_conf_test_frame_chrome(r, rs, &chrome) != 0) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- T1 WINDOW/%s: the resolved "
                "record does not declare an arrangeable window (the chrome "
                "metrics it implies were refused by rmgui_window_frame_arrange)\n",
                state_name);
        return 1;
    }
    /*
     * rmgui_window_frame_paint writes opaque pixels in the record's colours,
     * so the declared rgb IS the expectation -- there is nothing to
     * composite.
     */
    fail += rmgui_conf_test_expect_px(fb, w->frame.x, w->frame.y + w->frame.h / 2,
                      d->border, "T1", "WINDOW", state_name,
                      "outer frame edge");
    fail += rmgui_conf_test_expect_px(fb, w->frame_inner.x,
                      w->frame_inner.y + w->frame_inner.h / 2, d->inner_border,
                      "T1", "WINDOW", state_name, "inner frame edge");
    fail += rmgui_conf_test_expect_px(fb, w->title.x + w->title.w / 2, w->title.y,
                      d->title_highlight, "T1", "WINDOW", state_name,
                      "title gradient stop 0 (title_edge)");
    fail += rmgui_conf_test_expect_px(fb, w->title.x + w->title.w / 2, w->title.y + 1,
                      d->title_top, "T1", "WINDOW", state_name,
                      "title gradient stop 1 (title_top)");
    fail += rmgui_conf_test_expect_px(fb, w->title.x + w->title.w / 2,
                      w->title.y + w->title.h - 1, d->title_bottom, "T1",
                      "WINDOW", state_name,
                      "title gradient last stop (title_bot)");
    fail += rmgui_conf_test_expect_px(fb, w->close_face.x, w->close_face.y,
                      d->title_button_painted, "T1", "WINDOW", state_name,
                      "close control face (title_button, or its DISABLED/INACTIVE role)");
    fail += rmgui_conf_test_expect_px(fb, w->close_button.x + w->close_button.w / 2,
                      w->close_button.y, d->bevel_light, "T1", "WINDOW",
                      state_name, "close control bevel (light edge)");
    fail += rmgui_conf_test_expect_px(fb, w->close_button.x + w->close_button.w / 2,
                      w->close_button.y + w->close_button.h - 1,
                      d->bevel_dark, "T1", "WINDOW", state_name,
                      "close control bevel (dark edge)");
    /* The close glyph is drawn opaque in the same text role the label uses,
     * so DISABLED is visible here without the gradient in the way. */
    fail += rmgui_conf_test_expect_present(fb, w->close_face, d->text, "T1", "WINDOW",
                           state_name, "close glyph ink");
    fail += check_frame_label(fb, w->title_label, w->title, d, rs->font_px,
                              state_name);
    return fail;
}

int rmgui_conf_test_check_context_menu(const rmgui_fb_t *fb, rmgui_rect_t r,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_conf_test_declared_t *d, const char *state_name)
{
    static const rmgui_context_menu_item_t items[] = {
        {"Cut", RMGUI_CONTEXT_MENU_ACTION_CUT, 0, 0},
        {"Copy", RMGUI_CONTEXT_MENU_ACTION_COPY, 0, 0},
        {"Paste", RMGUI_CONTEXT_MENU_ACTION_PASTE, 0, 0},
        {"Select all", RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL, 0, 1}
    };
    rmgui_context_menu_t model;
    if (rmgui_context_menu_init(&model, items, RMGUI_CONTEXT_MENU_ACTION_COUNT) != 0)
        return 1;
    rmgui_rect_t copy =
        rmgui_context_menu_action_rect(&model, rs, r, RMGUI_CONTEXT_MENU_ACTION_COPY);
    rmgui_rect_t select_all = rmgui_context_menu_action_rect(
        &model, rs, r, RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL);
    rmgui_rect_t label = copy;
    rmgui_color_t bg = rmgui_conf_test_background();
    rmgui_color_t surface = rmgui_draw_blend(bg, d->background);
    rmgui_color_t face = rmgui_draw_blend(surface, d->item_background);
    int fail = 0;
    rmgui_size_t menu = rmgui_context_menu_measure(&model, rs);
    int separator_y = select_all.y - (rs->separator_gap + 1) / 2;

    fail += rmgui_conf_test_expect_eq_int(menu.w,
                          rs->min_width + 2 * (rs->border_width + rs->padding_x), "T1",
                          "CONTEXT_MENU", state_name, "measured width");
    fail += rmgui_conf_test_expect_eq_int(menu.h,
                          2 * (rs->border_width + rs->padding_y) +
                              RMGUI_CONTEXT_MENU_ACTION_COUNT * rs->item_height +
                              rs->separator_gap,
                          "T1", "CONTEXT_MENU", state_name,
                          "measured height");
    fail += rmgui_conf_test_expect_px(fb, r.x + rs->border_width + 1,
                      r.y + rs->border_width + 1, surface, "T1",
                      "CONTEXT_MENU", state_name, "container surface");
    fail += rmgui_conf_test_expect_px(fb, r.x, r.y + r.h / 2,
                      rmgui_draw_blend(surface, d->border), "T1", "CONTEXT_MENU",
                      state_name, "outer border");
    fail += rmgui_conf_test_expect_px(fb, copy.x + copy.w - 2, copy.y + copy.h / 2,
                      face, "T1", "CONTEXT_MENU", state_name,
                      "COPY action face");
    fail += rmgui_conf_test_expect_px(fb, r.x + r.w / 2, separator_y,
                      rmgui_draw_blend(surface, d->separator), "T1", "CONTEXT_MENU",
                      state_name, "separator before SELECT ALL");
    {
        int action;
        for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action) {
            label = rmgui_context_menu_action_rect(
                &model, rs, r, (size_t)action);
            fail += rmgui_conf_test_expect_px(
                fb, label.x + label.w - 2, label.y + label.h / 2, face, "T1",
                "CONTEXT_MENU", state_name,
                rmgui_context_menu_action_label(
                    (rmgui_context_menu_action_t)action));
            label.x += rs->padding_x;
            label.y += 1;
            label.w -= rs->padding_x;
            label.h -= 2;
            fail += rmgui_conf_test_expect_not_solid(
                fb, label, face, "T1", "CONTEXT_MENU", state_name,
                rmgui_context_menu_action_label(
                    (rmgui_context_menu_action_t)action));
        }
    }
    if ((rs->states & RMGUI_STYLE_STATE_FOCUSED) != 0)
        fail += rmgui_conf_test_expect_px(fb, copy.x, copy.y + copy.h / 2,
                          rmgui_draw_blend(face, d->item_border_focused), "T1", "CONTEXT_MENU",
                          state_name, "focused COPY outline");
    return fail;
}
