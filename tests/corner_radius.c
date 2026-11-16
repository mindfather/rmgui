/*
 * rmgui_style_resolved_t.corner_radius is the corner radius of the silhouette
 * the class's painter draws, so a shadow, glow or cut-out that takes its
 * radius from the record that paints cannot disagree with the pixels. For each
 * builtin skin, class and scale the face is painted onto transparent pixels
 * and the outline of its top left corner is read (the transparent pixels
 * running in from the left edge of its first rows); the record's radius must
 * be within 1 px per 100% of scale of the radius whose anti-aliased circular
 * corner, the silhouette layer.h's shadows and rmgui_fb_blit_masked cast,
 * has the closest outline rows. The same radius must result from art whose
 * interior is translucent. The wrong
 * implementations: a radius of 0 (what a host gets by declaring none) is off
 * by the art's radius on every rounded face, and art radii left in tier px
 * are off by the scale ratio wherever the scale is not the tier's.
 */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 200
#define HEIGHT 200
#define MAX_RADIUS 48
#define OUTLINE_ROWS 4

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

typedef struct {
    rmgui_style_class_t class_id;
    rmgui_skin_target_t target;
    const char *name;
} face_t;

static const face_t FACES[] = {
    {RMGUI_STYLE_CLASS_BUTTON, RMGUI_SKIN_TARGET_BUTTON, "BUTTON"},
    {RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_SKIN_TARGET_DROPDOWN, "DROPDOWN"},
    {RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_SKIN_TARGET_LIST_ROW, "LIST_ROW"},
    {RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_TEXT_FIELD, "TEXT_FIELD"},
    {RMGUI_STYLE_CLASS_TAB, RMGUI_SKIN_TARGET_TAB, "TAB"},
    {RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_WINDOW, "WINDOW"},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_SKIN_TARGET_CONTEXT_MENU, "CONTEXT_MENU"},
};
static const char *const SKINS[] = {"experience", "lion", "flat-hairline", "remix"};
static const int SCALES[] = {75, 100, 125, 150, 200, 250, 300, 400};

/* The transparent pixels, alpha below 128, running in from the left edge of
 * each of the first OUTLINE_ROWS rows of `fb`. They hold the corner's outline
 * wherever the face's interior is translucent. */
static void corner_runs(const rmgui_fb_t *fb, int runs[OUTLINE_ROWS])
{
    int y;
    for (y = 0; y < OUTLINE_ROWS; ++y) {
        int run = 0;
        while (run < WIDTH / 2 &&
               fb->pixels[((size_t)y * WIDTH + (size_t)run) * 4 + 3] < 128)
            ++run;
        runs[y] = run;
    }
}

/* The radius range whose anti-aliased corner has outline rows closest to
 * `art`: [*lo, *hi]. */
static void closest_radii(const int art[OUTLINE_ROWS], int *lo, int *hi)
{
    static unsigned char pixels[WIDTH * HEIGHT * 4], white[WIDTH * HEIGHT * 4];
    rmgui_fb_t fb = {WIDTH, HEIGHT, pixels}, source = {WIDTH, HEIGHT, white};
    int radius, best = -1;
    memset(white, 255, sizeof white);
    *lo = *hi = 0;
    for (radius = 0; radius <= MAX_RADIUS; ++radius) {
        int runs[OUTLINE_ROWS], gap = 0, y;
        memset(pixels, 0, sizeof pixels);
        rmgui_fb_blit_masked(&fb, &source, (rmgui_rect_t){0, 0, WIDTH, HEIGHT},
                             (rmgui_rect_t){0, 0, WIDTH, HEIGHT},
                             (rmgui_rect_t){0, 0, WIDTH, HEIGHT},
                             (rmgui_rect_t){0, 0, WIDTH, HEIGHT}, radius,
                             (rmgui_color_t){255, 255, 255, 255});
        corner_runs(&fb, runs);
        for (y = 0; y < OUTLINE_ROWS; ++y)
            if (art[y] < WIDTH / 2) /* a row clear across is interior, not outline */
                gap += runs[y] < art[y] ? art[y] - runs[y] : runs[y] - art[y];
        if (best < 0 || gap < best) {
            best = gap;
            *lo = *hi = radius;
        } else if (gap == best) {
            *hi = radius;
        }
    }
}

static void check_face(const rmgui_skin_binding_t *binding, const char *skin, int scale,
                       const face_t *face, int *rounded)
{
    static unsigned char pixels[WIDTH * HEIGHT * 4];
    rmgui_fb_t fb = {WIDTH, HEIGHT, pixels};
    rmgui_style_resolved_t rs;
    char what[128];
    int lo, hi, painted, art[OUTLINE_ROWS], slack = scale / 100 > 1 ? scale / 100 : 1;
    (void)snprintf(what, sizeof what, "%s %s at %d%%", skin, face->name, scale);
    if (rmgui_style_resolve_with_skins(rmgui_style_builtin(), binding, face->class_id, 0, 14,
                                       scale, &rs) != 0) {
        expect(0, "resolve", what);
        return;
    }
    memset(pixels, 0, sizeof pixels);
    painted = rmgui_skin_paint(&fb, &rs, face->target, RMGUI_SKIN_PART_FACE, 0,
                               (rmgui_rect_t){0, 0, WIDTH, HEIGHT},
                               (rmgui_rect_t){0, 0, WIDTH, HEIGHT}, 0, 0);
    if (!painted) {
        expect(rs.corner_radius == 0, "a face with no art is square", what);
        return;
    }
    corner_runs(&fb, art);
    closest_radii(art, &lo, &hi);
    (void)snprintf(what, sizeof what, "%s %s at %d%%: radius %d, outline rows %d,%d,%d,%d is %d..%d",
                   skin, face->name, scale, rs.corner_radius, art[0], art[1], art[2], art[3], lo, hi);
    expect(rs.corner_radius >= lo - slack && rs.corner_radius <= hi + slack,
           "corner_radius matches the painted silhouette", what);
    if (rs.corner_radius > 0)
        *rounded += 1;
}

static void check_owner(rmgui_skin_builtin_t *owner, const char *skin, int scale, int *rounded)
{
    size_t face;
    for (face = 0; face < sizeof FACES / sizeof FACES[0]; ++face)
        check_face(rmgui_skin_builtin_binding(owner), skin, scale, &FACES[face], rounded);
    rmgui_skin_builtin_destroy(owner);
}

/* Skins generated at the resolved scale, and the fixed 100/150/200 tiers
 * resolved at scales between and above them, where painting resamples the
 * art and a radius left in tier px is wrong. */
static void check_skins(void)
{
    static const int RESAMPLED[] = {125, 250, 300, 400};
    size_t skin, scale;
    int rounded = 0;
    for (skin = 0; skin < sizeof SKINS / sizeof SKINS[0]; ++skin) {
        char error[128];
        for (scale = 0; scale < sizeof SCALES / sizeof SCALES[0]; ++scale) {
            rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create_scaled(
                SKINS[skin], rmgui_style_builtin(), SCALES[scale], error, sizeof error);
            if (owner == NULL)
                expect(0, "builtin skin creates", error);
            else
                check_owner(owner, SKINS[skin], SCALES[scale], &rounded);
        }
        for (scale = 0; scale < sizeof RESAMPLED / sizeof RESAMPLED[0]; ++scale) {
            rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create(
                SKINS[skin], rmgui_style_builtin(), error, sizeof error);
            if (owner == NULL)
                expect(0, "builtin skin creates", error);
            else
                check_owner(owner, SKINS[skin], RESAMPLED[scale], &rounded);
        }
    }
    expect(rounded >= 40, "rounded art was exercised", "fewer rounded faces than expected");
}

/* The radius is geometry, not colour: a translucent scheme's art, whose
 * interior does not close the outline, resolves the radius of the opaque
 * default's art at every native scale. */
static void check_scheme_invariance(void)
{
    static const int NATIVE[] = {75, 100, 125, 150, 200, 250, 300, 400};
    size_t skin, scale, face;
    for (skin = 0; skin < sizeof SKINS / sizeof SKINS[0]; ++skin)
        for (scale = 0; scale < sizeof NATIVE / sizeof NATIVE[0]; ++scale) {
            rmgui_style_snapshot_t translucent = *rmgui_style_builtin();
            char error[128], what[128];
            rmgui_skin_builtin_t *plain = rmgui_skin_builtin_create_scaled(
                SKINS[skin], rmgui_style_builtin(), NATIVE[scale], error, sizeof error);
            rmgui_skin_builtin_t *glass;
            expect(rmgui_style_scheme_apply(&translucent, RMGUI_STYLE_SCHEME_AERO) == 0,
                   "scheme applies", "aero");
            glass = rmgui_skin_builtin_create_scaled(SKINS[skin], &translucent, NATIVE[scale],
                                                     error, sizeof error);
            if (plain == NULL || glass == NULL) {
                expect(0, "builtin skin creates", error);
                rmgui_skin_builtin_destroy(plain);
                rmgui_skin_builtin_destroy(glass);
                continue;
            }
            for (face = 0; face < sizeof FACES / sizeof FACES[0]; ++face) {
                rmgui_style_resolved_t a, b;
                int difference;
                if (rmgui_style_resolve_with_skins(rmgui_style_builtin(),
                        rmgui_skin_builtin_binding(plain), FACES[face].class_id, 0, 14,
                        NATIVE[scale], &a) != 0 ||
                    rmgui_style_resolve_with_skins(&translucent,
                        rmgui_skin_builtin_binding(glass), FACES[face].class_id, 0, 14,
                        NATIVE[scale], &b) != 0) {
                    expect(0, "resolve", SKINS[skin]);
                    continue;
                }
                difference = a.corner_radius - b.corner_radius;
                (void)snprintf(what, sizeof what, "%s %s at %d%%: default %d, aero %d",
                               SKINS[skin], FACES[face].name, NATIVE[scale],
                               a.corner_radius, b.corner_radius);
                expect(difference >= -2 && difference <= 2,
                       "translucent art resolves the same radius", what);
            }
            rmgui_skin_builtin_destroy(plain);
            rmgui_skin_builtin_destroy(glass);
        }
}

static void check_plain(void)
{
    rmgui_style_resolved_t rs;
    expect(rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_BUTTON, 0, 14, 100, &rs) == 0 &&
               rs.corner_radius == 0,
           "a square face has radius 0", "BUTTON");
    expect(rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_PROGRESS, 0, 14, 200, &rs) == 0 &&
               rs.corner_radius == rs.radius,
           "PROGRESS without art takes its authored radius", "PROGRESS");
}

/* The chain a host uses: resolve with the bound skin, hold the hover level,
 * and read the glow. Its silhouette is the face's. */
static void check_visual(void)
{
    char error[128];
    rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create_scaled(
        "lion", rmgui_style_builtin(), 200, error, sizeof error);
    rmgui_style_resolved_t rs;
    rmgui_element_motion_t motion;
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    int step;
    if (owner == NULL ||
        rmgui_style_resolve_with_skins(rmgui_style_builtin(), rmgui_skin_builtin_binding(owner),
                                       RMGUI_STYLE_CLASS_BUTTON, 0, 14, 200, &rs) != 0) {
        expect(0, "lion BUTTON resolves", error);
        rmgui_skin_builtin_destroy(owner);
        return;
    }
    rmgui_element_motion_init(&motion, &rs.motion);
    (void)rmgui_element_motion_set_levels(&motion, RMGUI_ELEMENT_MOTION_HOVER);
    for (step = 0; step < 40; ++step)
        (void)rmgui_element_motion_step(&motion, &rs.motion, 16);
    expect((rmgui_element_motion_visual(&motion, &rs, rmgui_corner_radii_uniform(rs.corner_radius),
                                       &t, &shadow) &
            RMGUI_ELEMENT_MOTION_VISUAL_SHADOW) != 0 &&
               shadow.mode == RMGUI_DRAW_MODE_ADD && shadow.color.a > 0,
           "the hovered button casts a glow", "lion BUTTON");
    expect(rs.corner_radius >= 6 && shadow.radii.top_left == rs.corner_radius &&
               shadow.radii.top_right == rs.corner_radius &&
               shadow.radii.bottom_right == rs.corner_radius && shadow.radii.bottom_left == rs.corner_radius,
           "the glow takes the face's radius", "lion BUTTON at 200%");
    rmgui_skin_builtin_destroy(owner);
}

int main(void)
{
    check_skins();
    check_scheme_invariance();
    check_plain();
    check_visual();
    if (failures != 0)
        return 1;
    puts("corner_radius: resolved radius matches the painted silhouette PASS");
    return 0;
}
