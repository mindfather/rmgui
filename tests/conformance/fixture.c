/*
 * rmgui_conformance/fixture.c — the family fixture: state and assertion
 * primitives of the RMGui conformance harness (contract in internal.h).
 *
 * Responsibility: the family's only mutable state (the check/sample counters
 * and the --samples receipt switch, the reusable 1x1 compositing probe), the
 * sheet pixel/rect/color assertion primitives every check reads through, the
 * compositing oracle (rmgui_conf_test_over/background/tinted — expected
 * composites are produced by the library's own draw primitives, never by
 * restating draw.c's blend arithmetic), and the snapshot plumbing
 * (clone/install) the mutation checks share.
 *
 * State owner: the counters and rmgui_conf_test_probe defined here are the
 * one copy in the family — allocated in main, incremented by every
 * expectation, never re-sourced from any production counter.
 *
 * Dependencies: ui_widget.h (framebuffers, draw primitives), the style
 * schema for rmgui_style_current, internal.h. Test-only: the product never
 * includes or links this unit.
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

/*
 * A declaration is rgba, so a translucent declared color paints as its own
 * composite over whatever is already there. The expected composite is
 * produced by the library's own primitive on a 1x1 surface instead of by
 * restating draw.c's blend arithmetic here: opaque declarations come back
 * unchanged, translucent ones come back as the pixel the declaration asks
 * for. rmgui_conf_test_probe is allocated once in main.
 */
rmgui_fb_t rmgui_conf_test_probe;

rmgui_color_t rmgui_conf_test_over(rmgui_color_t under, rmgui_color_t top)
{
    rmgui_color_t out;

    rmgui_fb_clear(&rmgui_conf_test_probe, under.r, under.g, under.b, under.a);
    rmgui_draw_fill_rect(&rmgui_conf_test_probe, 0, 0, 1, 1, top.r, top.g, top.b, top.a);
    out.r = rmgui_conf_test_probe.pixels[0];
    out.g = rmgui_conf_test_probe.pixels[1];
    out.b = rmgui_conf_test_probe.pixels[2];
    out.a = rmgui_conf_test_probe.pixels[3];
    return out;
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
 * BUTTON's DISABLED tint is a translucent overlay the painter composites over
 * everything it drew (§1.3, §2.1), so under DISABLED every BUTTON expectation
 * -- face, stroke and label ink alike -- ends with it.
 */
rmgui_color_t rmgui_conf_test_tinted(rmgui_color_t under, const rmgui_conf_test_declared_t *d,
                               rmgui_style_states_t st)
{
    if ((st & RMGUI_STYLE_STATE_DISABLED) == 0 || d->fill.a == 0)
        return under;
    return rmgui_conf_test_over(under, d->fill);
}

/* -------------------------------------------------------------- snapshots */

rmgui_style_snapshot_t *rmgui_conf_test_clone_current(void)
{
    rmgui_style_snapshot_t *copy = malloc(sizeof *copy);
    if (copy != NULL)
        *copy = *rmgui_style_current();
    return copy;
}

int rmgui_conf_test_install(rmgui_style_snapshot_t *candidate, const char *what)
{
    char error[RMGUI_STYLE_ERROR_CAP];

    if (candidate == NULL) {
        fprintf(stderr, "rmgui-conformance: FAIL -- %s: out of memory\n",
                what);
        return -1;
    }
    if (rmgui_style_install(candidate, error, sizeof error) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- %s: install refused: %s\n",
                what, error);
        return -1;
    }
    return 0;
}
