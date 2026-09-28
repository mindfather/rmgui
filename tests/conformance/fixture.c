/*
 * tests/conformance/fixture.c — the family fixture: state and assertion
 * primitives of the RMGui conformance harness (contract in internal.h).
 *
 * Responsibility: the family's only mutable state (the check/sample counters
 * and the --samples receipt switch), the sheet pixel/rect/color assertion
 * primitives every check reads through, the compositing helpers
 * (background/tinted/label_ink; expected composites come from the library's
 * own rmgui_draw_blend and rmgui_font_draw, never from restating their
 * arithmetic), and the
 * declaration validation the mutation checks share.
 *
 * State owner: the counters defined here are the one copy in the family —
 * incremented by every expectation, never re-sourced from any production
 * counter.
 *
 * Dependencies: the installed rmgui headers, internal.h. Test-only: the
 * product never includes or links this unit.
 */
#include "rmgui/rmgui.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#include "rmgui/style_schema.h"

/* Family fixture contract: geometry, oracle, counters and assertions. */
#include "internal.h"

int rmgui_conf_test_checks;
int rmgui_conf_test_samples;
int rmgui_conf_test_emit_samples;

/* ---------------------------------------------------------------- pixels */

const uint8_t *rmgui_conf_test_px(const rmgui_fb_t *fb, int x, int y)
{
    return &fb->pixels[((size_t)y * (size_t)fb->width + (size_t)x) *
                       (size_t)RMGUI_FB_BYTES_PER_PIXEL];
}

int rmgui_conf_test_same_rgb(const uint8_t *p, rmgui_color_t c)
{
    return p[0] == c.r && p[1] == c.g && p[2] == c.b;
}

/* Two expectations compared the way the sheet can observe them: rgb only,
 * because a composited pixel carries no alpha of its own. */
int rmgui_conf_test_same_color_rgb(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

void rmgui_conf_test_sample(const char *class_name, const char *state_name,
                   const char *property, int x, int y, const uint8_t *p)
{
    ++rmgui_conf_test_samples;
    if (!rmgui_conf_test_emit_samples)
        return;
    /* The browser scenario (design §3.3) reads sample positions from this
     * receipt instead of hardcoding canvas coordinates. */
    printf("rmgui-conformance: SAMPLE class=%s state=%s prop=%s at=%d,%d "
           "rgb=%d,%d,%d\n",
           class_name, state_name, property, x, y, p[0], p[1], p[2]);
}

int rmgui_conf_test_expect_px(const rmgui_fb_t *fb, int x, int y, rmgui_color_t want,
                     const char *check, const char *class_name,
                     const char *state_name, const char *property)
{
    const uint8_t *p;

    ++rmgui_conf_test_checks;
    if (x < 0 || y < 0 || x >= fb->width || y >= fb->height) {
        fprintf(stderr,
                "rmgui-conformance: FAIL -- %s %s/%s %s: sample point (%d,%d) "
                "is outside the %dx%d sheet\n",
                check, class_name, state_name, property, x, y, fb->width,
                fb->height);
        return 1;
    }
    p = rmgui_conf_test_px(fb, x, y);
    rmgui_conf_test_sample(class_name, state_name, property, x, y, p);
    if (rmgui_conf_test_same_rgb(p, want))
        return 0;
    fprintf(stderr,
            "rmgui-conformance: FAIL -- %s %s/%s %s at (%d,%d): declared "
            "rgb(%d,%d,%d), painted rgb(%d,%d,%d)\n",
            check, class_name, state_name, property, x, y, want.r, want.g,
            want.b, p[0], p[1], p[2]);
    return 1;
}

/* Any pixel of the declared color inside the rect: used where the painted
 * shape (tick, chevron, glyph run) is the painter's own choice and only the
 * declared color is the declaration's. */
int rmgui_conf_test_expect_present(const rmgui_fb_t *fb, rmgui_rect_t r,
                          rmgui_color_t want, const char *check,
                          const char *class_name, const char *state_name,
                          const char *property)
{
    int x;
    int y;

    ++rmgui_conf_test_checks;
    for (y = r.y; y < r.y + r.h; ++y) {
        if (y < 0 || y >= fb->height)
            continue;
        for (x = r.x; x < r.x + r.w; ++x) {
            if (x < 0 || x >= fb->width)
                continue;
            if (rmgui_conf_test_same_rgb(rmgui_conf_test_px(fb, x, y), want)) {
                rmgui_conf_test_sample(class_name, state_name, property, x, y, rmgui_conf_test_px(fb, x, y));
                return 0;
            }
        }
    }
    fprintf(stderr,
            "rmgui-conformance: FAIL -- %s %s/%s %s: no pixel of declared "
            "rgb(%d,%d,%d) inside (%d,%d %dx%d)\n",
            check, class_name, state_name, property, want.r, want.g, want.b,
            r.x, r.y, r.w, r.h);
    return 1;
}

/* The complement: no pixel of the declared color anywhere in the rect. Used
 * where the DECLARATION says a region stays clear -- the margins a centred
 * label leaves empty, for instance. An empty rect asserts nothing. */
int rmgui_conf_test_expect_absent(const rmgui_fb_t *fb, rmgui_rect_t r,
                         rmgui_color_t unwanted, const char *check,
                         const char *class_name, const char *state_name,
                         const char *property)
{
    int x;
    int y;

    ++rmgui_conf_test_checks;
    for (y = r.y; y < r.y + r.h; ++y) {
        if (y < 0 || y >= fb->height)
            continue;
        for (x = r.x; x < r.x + r.w; ++x) {
            if (x < 0 || x >= fb->width)
                continue;
            if (!rmgui_conf_test_same_rgb(rmgui_conf_test_px(fb, x, y), unwanted))
                continue;
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- %s %s/%s %s: rgb(%d,%d,%d) "
                    "painted at (%d,%d), inside (%d,%d %dx%d) which the "
                    "declaration leaves clear\n",
                    check, class_name, state_name, property, unwanted.r,
                    unwanted.g, unwanted.b, x, y, r.x, r.y, r.w, r.h);
            return 1;
        }
    }
    return 0;
}
/* Text rasterization can cover no pixel at alpha 255 for a particular glyph
 * run. In that case presence means that the row is not still a solid face;
 * T3 independently mutates the declared text color and requires those pixels
 * to move, so this does not weaken color ownership. */
int rmgui_conf_test_expect_not_solid(const rmgui_fb_t *fb, rmgui_rect_t r,
                            rmgui_color_t solid, const char *check,
                            const char *class_name, const char *state_name,
                            const char *property)
{
    int x;
    int y;
    ++rmgui_conf_test_checks;
    for (y = r.y; y < r.y + r.h; ++y)
        for (x = r.x; x < r.x + r.w; ++x)
            if (x >= 0 && x < fb->width && y >= 0 && y < fb->height &&
                !rmgui_conf_test_same_rgb(rmgui_conf_test_px(fb, x, y), solid)) {
                rmgui_conf_test_sample(class_name, state_name, property, x, y, rmgui_conf_test_px(fb, x, y));
                return 0;
            }
    fprintf(stderr,
            "rmgui-conformance: FAIL -- %s %s/%s %s: row stayed solid "
            "rgb(%d,%d,%d) inside (%d,%d %dx%d)\n",
            check, class_name, state_name, property, solid.r, solid.g, solid.b,
            r.x, r.y, r.w, r.h);
    return 1;
}


int rmgui_conf_test_expect_eq_int(int actual, int want, const char *check,
                         const char *class_name, const char *state_name,
                         const char *property)
{
    ++rmgui_conf_test_checks;
    if (actual == want)
        return 0;
    fprintf(stderr,
            "rmgui-conformance: FAIL -- %s %s/%s %s: declared %d, observed "
            "%d\n",
            check, class_name, state_name, property, want, actual);
    return 1;
}

int rmgui_conf_test_expect_color_eq(rmgui_color_t resolved, rmgui_color_t declared,
                           const char *class_name, const char *state_name,
                           const char *role)
{
    ++rmgui_conf_test_checks;
    if (resolved.r == declared.r && resolved.g == declared.g &&
        resolved.b == declared.b && resolved.a == declared.a)
        return 0;
    fprintf(stderr,
            "rmgui-conformance: FAIL -- T1 %s/%s resolution: rmgui_style_resolve "
            "resolved %s to rgba(%d,%d,%d,%d) but the installed declaration "
            "assigns rgba(%d,%d,%d,%d) to this state\n",
            class_name, state_name, role, resolved.r, resolved.g, resolved.b,
            resolved.a, declared.r, declared.g, declared.b, declared.a);
    return 1;
}

rmgui_color_t rmgui_conf_test_background(void)
{
    rmgui_color_t bg;

    bg.r = BG_R;
    bg.g = BG_G;
    bg.b = BG_B;
    bg.a = BG_A;
    return bg;
}

/*
 * BUTTON's DISABLED overlay is composited over the face the painter drew,
 * before its stroke and label: under DISABLED the BUTTON face expectation
 * ends with it, and the stroke and label ink are expected over that face.
 */
rmgui_color_t rmgui_conf_test_tinted(rmgui_color_t under, const rmgui_conf_test_declared_t *d,
                               rmgui_style_states_t st)
{
    if ((st & RMGUI_STYLE_STATE_DISABLED) == 0 || d->overlay_disabled.a == 0)
        return under;
    return rmgui_draw_blend(under, d->overlay_disabled);
}

/*
 * Anti-aliased ink is the declared text colour only where a glyph covers a
 * whole pixel, which a face need not do at a given size, so the label ink a
 * check can demand is the MOST covered pixel's: SPECIMEN_TEXT drawn by
 * rmgui_font_draw in `text` over `under` at font_px, read where the same
 * draw in opaque white over opaque black is brightest (a pixel's red channel
 * there IS its coverage). Every label painter draws SPECIMEN_TEXT through
 * rmgui_font_draw at whole-pixel pen positions and glyph rasters do not
 * depend on the pen position, so a label painted in `text` over `under`
 * holds a pixel of exactly this colour. Exits the harness when the scratch
 * raster cannot be allocated.
 */
rmgui_color_t rmgui_conf_test_label_ink(rmgui_color_t under,
                                        rmgui_color_t text, int font_px)
{
    static const rmgui_color_t BLACK = {0, 0, 0, 255};
    static const rmgui_color_t WHITE = {255, 255, 255, 255};
    int text_w = rmgui_font_measure(&rmgui_conf_font, SPECIMEN_TEXT,
                                    sizeof SPECIMEN_TEXT - 1u, font_px);
    rmgui_fb_t scratch = {0};
    rmgui_rect_t all;
    rmgui_color_t ink;
    size_t i, count, peak = 0;

    if (rmgui_fb_alloc(&scratch, text_w + 2 * font_px,
                       rmgui_font_line_height(font_px)) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- no scratch raster for "
                        "the label's peak coverage\n");
        exit(1);
    }
    all = (rmgui_rect_t){0, 0, scratch.width, scratch.height};
    count = (size_t)scratch.width * (size_t)scratch.height;
    rmgui_fb_clear(&scratch, BLACK);
    rmgui_font_draw(&rmgui_conf_font, &scratch, all, font_px, 0,
                    SPECIMEN_TEXT, sizeof SPECIMEN_TEXT - 1u, font_px, WHITE);
    for (i = 1; i < count; ++i)
        if (scratch.pixels[i * RMGUI_FB_BYTES_PER_PIXEL] >
            scratch.pixels[peak * RMGUI_FB_BYTES_PER_PIXEL])
            peak = i;
    rmgui_fb_clear(&scratch, under);
    rmgui_font_draw(&rmgui_conf_font, &scratch, all, font_px, 0,
                    SPECIMEN_TEXT, sizeof SPECIMEN_TEXT - 1u, font_px, text);
    ink.r = scratch.pixels[peak * RMGUI_FB_BYTES_PER_PIXEL];
    ink.g = scratch.pixels[peak * RMGUI_FB_BYTES_PER_PIXEL + 1u];
    ink.b = scratch.pixels[peak * RMGUI_FB_BYTES_PER_PIXEL + 2u];
    ink.a = scratch.pixels[peak * RMGUI_FB_BYTES_PER_PIXEL + 3u];
    rmgui_fb_free(&scratch);
    return ink;
}

/* -------------------------------------------------------------- snapshots */

int rmgui_conf_test_validate(const rmgui_style_snapshot_t *candidate,
                             const char *what)
{
    char error[RMGUI_STYLE_ERROR_CAP];

    if (rmgui_style_validate(candidate, error, sizeof error) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- %s: refused: %s\n", what,
                error);
        return -1;
    }
    return 0;
}
