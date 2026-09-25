/*
 * rmgui_conformance/checks_frame.c — the composite-widget T1 pixel checks of
 * the RMGui conformance harness (contract in internal.h).
 *
 * Responsibility: the pixel forensics for the specimens a single expectation
 * cannot pin — SLIDER (both painters in one cell: the declared thumb border,
 * the track_h thickness, the detent notches), RADIO (box and disc, the
 * SELECTED indicator), WINDOW_FRAME (the kernel-arranged chrome, the title
 * gradient stops and the title ink over that gradient), and CONTEXT_MENU
 * (the measured box model, separator, per-action faces). Called only from
 * check_cells in checks_basic.c.
 *
 * State owner: none — every expectation goes through the fixture primitives
 * and increments the family counters owned by fixture.c; the title-gradient
 * probe allocates and frees its own 1-pixel-wide column.
 *
 * Dependencies: the declared() oracle (declared.c), the chrome arrangement
 * and rect halves (sheet.c), the compositing helpers (fixture.c), uifont.h,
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
    rmgui_rect_t range = rmgui_conf_test_bottom_half(cell);
    rmgui_color_t bg = rmgui_conf_test_background();
    rmgui_color_t track = rmgui_conf_test_over(bg, d->face);
    int track_x = r.x + rs->thumb_w / 2;
    int track_w = r.w - rs->thumb_w;
    int track_y = r.y + (r.h - rs->track_h) / 2;
    int thumb_x = track_x + track_w / 2;
    /* The thumb is taller than the track: its top row lies over the track
     * only when the declared track_h reaches it. */
    rmgui_color_t under_thumb =
        track_y <= r.y + 2 && r.y + 2 < track_y + rs->track_h ? track : bg;
    int notch_x;

    /* Integer slider: track, fill up to the value, thumb with the declared
     * border, and nothing above a track that is exactly track_h tall. */
    fail += rmgui_conf_test_expect_px(fb, track_x + track_w - 2, track_y + rs->track_h / 2,
                      track, "T1", "SLIDER", state_name, "track");
    fail += rmgui_conf_test_expect_px(fb, track_x + 1, track_y + rs->track_h / 2,
                      rmgui_conf_test_over(track, d->fill), "T1", "SLIDER", state_name,
                      "filled track");
    fail += rmgui_conf_test_expect_px(fb, track_x + track_w - 2, track_y - 1, bg, "T1",
                      "SLIDER", state_name,
                      "track height (row above the declared track_h)");
    fail += rmgui_conf_test_expect_px(fb, thumb_x, r.y + 2 + (r.h - 4) / 2,
                      rmgui_conf_test_over(track, d->thumb), "T1", "SLIDER", state_name,
                      "thumb");
    fail += rmgui_conf_test_expect_px(fb, thumb_x - rs->thumb_w / 2, r.y + 2,
                      rmgui_conf_test_over(rmgui_conf_test_over(under_thumb, d->thumb), d->border), "T1",
                      "SLIDER", state_name, "thumb border");

    /* Range slider: detent notches and the focus-colored thumb border. */
    track_x = range.x + rs->thumb_w / 2;
    track_w = range.w - rs->thumb_w;
    track_y = range.y + (range.h - rs->track_h) / 2;
    under_thumb =
        track_y <= range.y + 2 && range.y + 2 < track_y + rs->track_h ? track
                                                                      : bg;
    notch_x = track_x + (int)(rmgui_conf_test_detents[0] * track_w + 0.5);
    fail += rmgui_conf_test_expect_px(fb, notch_x, track_y - 2, rmgui_conf_test_over(bg, d->notch), "T1",
                      "SLIDER", state_name, "detent notch (range slider)");
    thumb_x = track_x + (int)(0.5 * track_w + 0.5);
    fail += rmgui_conf_test_expect_px(fb, thumb_x - rs->thumb_w / 2, range.y + 2,
                      rmgui_conf_test_over(rmgui_conf_test_over(under_thumb, d->thumb), d->focus), "T1",
                      "SLIDER", state_name,
                      "focus-colored thumb border (range slider)");
    return fail;
}

int rmgui_conf_test_check_radio(const rmgui_fb_t *fb, rmgui_rect_t cell,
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
    rmgui_color_t box_face = rmgui_conf_test_over(bg, d->face);
    rmgui_color_t rim = rmgui_conf_test_over(bg, d->border);
    rmgui_color_t disc_face = rmgui_conf_test_over(rim, d->face);
    int size = rs->indicator_size;
    int x;
    int y;

    if (size > box.h - 4)
        size = box.h - 4;
    x = box.x + 2;
    y = box.y + (box.h - size) / 2;
    fail += rmgui_conf_test_expect_px(fb, x + 1, y + 1, box_face, "T1", "RADIO", state_name,
                      "checkbox face");
    fail += rmgui_conf_test_expect_px(fb, x, y + size / 2, rmgui_conf_test_over(box_face, d->border), "T1",
                      "RADIO", state_name, "checkbox border");
    if (selected) {
        indicator.x = x;
        indicator.y = y;
        indicator.w = size;
        indicator.h = size;
        fail += rmgui_conf_test_expect_present(fb, indicator, rmgui_conf_test_over(box_face, d->fill), "T1",
                               "RADIO", state_name,
                               "checkbox tick (radio.selected)");
    }
    x = disc.x + 2;
    y = disc.y + (disc.h - size) / 2;
    fail += rmgui_conf_test_expect_px(fb, x + size / 2, y + size / 2,
                      selected ? rmgui_conf_test_over(disc_face, d->fill) : disc_face, "T1",
                      "RADIO", state_name,
                      selected ? "radio disc (selected)"
                               : "radio disc (face)");
    fail += rmgui_conf_test_expect_px(fb, x, y + size / 2, rim, "T1", "RADIO", state_name,
                      "radio rim");
    band.x = x + size + 6;
    band.y = disc.y + (cell.h - rmgui_font_line_height(rs->font_px)) / 2;
    band.w = disc.x + disc.w - band.x;
    band.h = rmgui_font_line_height(rs->font_px);
    fail += rmgui_conf_test_expect_present(fb, band, rmgui_conf_test_over(bg, d->text), "T1", "RADIO",
                           state_name, "label ink in the host palette color");
    return fail;
}

/*
 * The title label sits on the gradient, so the ink it must show is the
 * declared text over the gradient row it lands on. The row colors are
 * produced by the library's own primitive from the three declared stops --
 * the same derivation as rmgui_conf_test_over(), not a restatement of draw.c's ramp.
 */
static int check_frame_label(const rmgui_fb_t *fb, rmgui_rect_t label,
                             rmgui_rect_t title, const rmgui_conf_test_declared_t *d,
                             const char *state_name)
{
    rmgui_fb_t column = {0};
    rmgui_draw_vgrad_stop_t bar[3];
    int y;
    int found = 0;

    ++rmgui_conf_test_checks;
    if (title.h <= 0 || rmgui_fb_alloc(&column, 1, title.h) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- T1 WINDOW_FRAME/%s title "
                        "gradient probe allocation\n", state_name);
        return 1;
    }
    bar[0] = rmgui_window_frame_vgrad_stop(0, d->title_edge);
    bar[1] = rmgui_window_frame_vgrad_stop(1, d->title_top);
    bar[2] = rmgui_window_frame_vgrad_stop(title.h - 1, d->title_bot);
    rmgui_draw_vgrad(&column, 0, 0, 1, title.h, bar, 3);
    for (y = label.y; !found && y < label.y + label.h; ++y) {
        rmgui_color_t under;
        rmgui_color_t ink;
        int row = y - title.y;
        int x;

        if (row < 0 || row >= title.h || y < 0 || y >= fb->height)
            continue;
        under.r = column.pixels[(size_t)row * RMGUI_FB_BYTES_PER_PIXEL + 0u];
        under.g = column.pixels[(size_t)row * RMGUI_FB_BYTES_PER_PIXEL + 1u];
        under.b = column.pixels[(size_t)row * RMGUI_FB_BYTES_PER_PIXEL + 2u];
        under.a = 255u;
        ink = rmgui_conf_test_over(under, d->text);
        for (x = label.x; x < label.x + label.w; ++x) {
            if (x < 0 || x >= fb->width)
                continue;
            if (rmgui_conf_test_same_rgb(rmgui_conf_test_px(fb, x, y), ink)) {
                rmgui_conf_test_sample("WINDOW_FRAME", state_name, "title ink", x, y,
                       rmgui_conf_test_px(fb, x, y));
                found = 1;
                break;
            }
        }
    }
    rmgui_fb_free(&column);
    if (found)
        return 0;
    fprintf(stderr,
            "rmgui-conformance: FAIL -- T1 WINDOW_FRAME/%s title ink: no "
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
    rmgui_window_frame_catalog_t chrome;
    const rmgui_window_frame_window_t *w;
    int fail = 0;

    ++rmgui_conf_test_checks;
    if (rmgui_conf_test_frame_chrome(r, rs, &chrome) != 0) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- T1 WINDOW_FRAME/%s: the resolved "
                "record does not declare an arrangeable window (the chrome "
                "metrics it publishes were refused by rmgui_window_frame_catalog)\n",
                state_name);
        return 1;
    }
    w = &chrome.windows[0];
    /*
     * The frame painter is the shell's, moved verbatim: rmgui_window_frame_paint
     * writes opaque pixels (it passes 255 for every frame color), so the
     * declared rgb IS the expectation -- there is nothing to composite.
     */
    fail += rmgui_conf_test_expect_px(fb, w->frame.x, w->frame.y + w->frame.h / 2,
                      d->frame_outer, "T1", "WINDOW_FRAME", state_name,
                      "outer frame edge");
    fail += rmgui_conf_test_expect_px(fb, w->frame_inner.x,
                      w->frame_inner.y + w->frame_inner.h / 2, d->frame_inner,
                      "T1", "WINDOW_FRAME", state_name, "inner frame edge");
    fail += rmgui_conf_test_expect_px(fb, w->title.x + w->title.w / 2, w->title.y,
                      d->title_edge, "T1", "WINDOW_FRAME", state_name,
                      "title gradient stop 0 (title_edge)");
    fail += rmgui_conf_test_expect_px(fb, w->title.x + w->title.w / 2, w->title.y + 1,
                      d->title_top, "T1", "WINDOW_FRAME", state_name,
                      "title gradient stop 1 (title_top)");
    fail += rmgui_conf_test_expect_px(fb, w->title.x + w->title.w / 2,
                      w->title.y + w->title.h - 1, d->title_bot, "T1",
                      "WINDOW_FRAME", state_name,
                      "title gradient last stop (title_bot)");
    fail += rmgui_conf_test_expect_px(fb, w->close_face.x, w->close_face.y, d->button_face,
                      "T1", "WINDOW_FRAME", state_name, "close control face");
    fail += rmgui_conf_test_expect_px(fb, w->close_button.x + w->close_button.w / 2,
                      w->close_button.y, d->bevel_light, "T1", "WINDOW_FRAME",
                      state_name, "close control bevel (light edge)");
    fail += rmgui_conf_test_expect_px(fb, w->close_button.x + w->close_button.w / 2,
                      w->close_button.y + w->close_button.h - 1,
                      d->bevel_dark, "T1", "WINDOW_FRAME", state_name,
                      "close control bevel (dark edge)");
    /* The close glyph is drawn opaque in the same text role the label uses,
     * so DISABLED is visible here without the gradient in the way. */
    fail += rmgui_conf_test_expect_present(fb, w->close_face, d->text, "T1", "WINDOW_FRAME",
                           state_name, "close glyph ink");
    fail += check_frame_label(fb, w->title_label, w->title, d, state_name);
    return fail;
}

int rmgui_conf_test_check_context_menu(const rmgui_fb_t *fb, rmgui_rect_t r,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_conf_test_declared_t *d, const char *state_name)
{
    rmgui_rect_t copy =
        rmgui_context_menu_action_rect(r, rs, RMGUI_CONTEXT_MENU_ACTION_COPY);
    rmgui_rect_t select_all = rmgui_context_menu_action_rect(
        r, rs, RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL);
    rmgui_rect_t label = copy;
    rmgui_color_t bg = rmgui_conf_test_background();
    rmgui_color_t surface = rmgui_conf_test_over(bg, d->surface);
    rmgui_color_t face = rmgui_conf_test_over(surface, d->face);
    int fail = 0;
    int menu_w = 0;
    int menu_h = 0;
    int separator_y = select_all.y - (rs->gap + 1) / 2;

    rmgui_context_menu_measure(rs, &menu_w, &menu_h);
    fail += rmgui_conf_test_expect_eq_int(menu_w,
                          rs->min_w + 2 * (rs->border_w + rs->pad_x), "T1",
                          "CONTEXT_MENU", state_name, "measured width");
    fail += rmgui_conf_test_expect_eq_int(menu_h,
                          2 * (rs->border_w + rs->pad_y) +
                              RMGUI_CONTEXT_MENU_ACTION_COUNT * rs->min_h +
                              rs->gap,
                          "T1", "CONTEXT_MENU", state_name,
                          "measured height");
    fail += rmgui_conf_test_expect_px(fb, r.x + rs->border_w + 1,
                      r.y + rs->border_w + 1, surface, "T1",
                      "CONTEXT_MENU", state_name, "container surface");
    fail += rmgui_conf_test_expect_px(fb, r.x, r.y + r.h / 2,
                      rmgui_conf_test_over(surface, d->border), "T1", "CONTEXT_MENU",
                      state_name, "outer border");
    fail += rmgui_conf_test_expect_px(fb, copy.x + copy.w - 2, copy.y + copy.h / 2,
                      face, "T1", "CONTEXT_MENU", state_name,
                      "COPY action face");
    fail += rmgui_conf_test_expect_px(fb, r.x + r.w / 2, separator_y,
                      rmgui_conf_test_over(surface, d->separator), "T1", "CONTEXT_MENU",
                      state_name, "separator before SELECT ALL");
    {
        int action;
        for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action) {
            label = rmgui_context_menu_action_rect(
                r, rs, (rmgui_context_menu_action_t)action);
            fail += rmgui_conf_test_expect_px(
                fb, label.x + label.w - 2, label.y + label.h / 2, face, "T1",
                "CONTEXT_MENU", state_name,
                rmgui_context_menu_action_label(
                    (rmgui_context_menu_action_t)action));
            label.x += rs->pad_x;
            label.y += 1;
            label.w -= rs->pad_x;
            label.h -= 2;
            fail += rmgui_conf_test_expect_not_solid(
                fb, label, face, "T1", "CONTEXT_MENU", state_name,
                rmgui_context_menu_action_label(
                    (rmgui_context_menu_action_t)action));
        }
    }
    if ((rs->states & RMGUI_STYLE_STATE_FOCUSED) != 0)
        fail += rmgui_conf_test_expect_px(fb, copy.x, copy.y + copy.h / 2,
                          rmgui_conf_test_over(face, d->focus), "T1", "CONTEXT_MENU",
                          state_name, "focused COPY outline");
    return fail;
}
