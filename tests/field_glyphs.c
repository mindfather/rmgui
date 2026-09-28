/*
 * The glyph-motion contract of field.h (rmgui_field_glyphs_*), through the
 * installed headers and the link contract only. Each check names the
 * invariant it holds and, in its comment, the wrong implementation that
 * breaks it. Edits go through rmgui_field_glyphs_input exactly as a host
 * sends them; paints land on an opaque framebuffer cleared before each one.
 *
 * usage: test-field_glyphs FONT            run every check; exit 1 on failure
 *        test-field_glyphs --digest FONT   print digest=<fnv-1a 32, 8 hex
 *                                          digits> of a fixed animated scene;
 *                                          the line must be equal on every
 *                                          target
 */
#include "rmgui/rmgui.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 240
#define H 80
#define PX 14
#define TEXT_CAP 64
#define DURATION RMGUI_FIELD_GLYPHS_DURATION_MS

static int failures;
static rmgui_font_t g_font;
static unsigned char *g_font_bytes;
static rmgui_style_resolved_t g_rs;
static rmgui_fb_t g_a, g_b;

static const rmgui_color_t CLEAR = {20, 24, 28, 255};
/* One row wide enough for every text below; three narrow wrapped rows. */
static const rmgui_rect_t ONE_ROW = {8, 8, 220, 24};
static const rmgui_rect_t WRAPPED = {8, 4, 56, 70};

/* One field as a host keeps it: storage, model, layout and glyph motion. */
typedef struct {
    char text[TEXT_CAP + 1];
    rmgui_field_t field;
    rmgui_field_layout_t layout;
    rmgui_field_glyphs_t glyphs;
    rmgui_field_metrics_t metrics;
    rmgui_rect_t rect, content;
} rig_t;

static rig_t g_rig, g_twin;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* The library never reads files: the test reads the font named on the
 * command line and hands the bytes to rmgui_font_init. */
static unsigned char *load_file(const char *path, size_t *length)
{
    FILE *fp = fopen(path, "rb");
    unsigned char *data = NULL;
    long end;
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) == 0 && (end = ftell(fp)) > 0 && fseek(fp, 0, SEEK_SET) == 0) {
        data = (unsigned char *)malloc((size_t)end);
        if (data != NULL && fread(data, 1, (size_t)end, fp) != (size_t)end) {
            free(data);
            data = NULL;
        }
        *length = (size_t)end;
    }
    if (fclose(fp) != 0) {
        free(data);
        return NULL;
    }
    return data;
}

static void rig_init(rig_t *r, const char *text, rmgui_rect_t rect, int min_rows)
{
    memset(r, 0, sizeof *r);
    (void)snprintf(r->text, sizeof r->text, "%s", text);
    r->rect = rect;
    r->content = rmgui_paint_content_box(rect, rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD,
                                                                      &g_rs));
    r->metrics.font = &g_font;
    r->metrics.font_px = PX;
    r->metrics.line_height = rmgui_font_line_height(PX);
    r->metrics.min_rows = min_rows;
    r->metrics.scale_percent = 100;
    if (rmgui_field_bind(&r->field, r->text, TEXT_CAP) != 0 ||
        rmgui_field_layout(&r->field, &r->metrics, r->content, &r->layout) != 0) {
        printf("FAIL the field rig did not bind and lay out\n");
        ++failures;
    }
}

static rmgui_input_result_t send(rig_t *r, const rmgui_input_t *in)
{
    return rmgui_field_glyphs_input(&r->glyphs, &r->field, &r->layout, r->rect, in);
}

static void type(rig_t *r, const char *utf8)
{
    rmgui_input_t in;
    memset(&in, 0, sizeof in);
    in.kind = RMGUI_INPUT_KIND_TEXT;
    in.u.text.utf8 = utf8;
    in.u.text.length = strlen(utf8);
    (void)send(r, &in);
}

static void press(rig_t *r, rmgui_input_key_t key, unsigned mods)
{
    rmgui_input_t in;
    memset(&in, 0, sizeof in);
    in.kind = RMGUI_INPUT_KIND_KEY;
    in.u.key.key = key;
    in.u.key.mods = mods;
    (void)send(r, &in);
}

static void clear(rmgui_fb_t *fb)
{
    rmgui_fb_fill_rect(fb, (rmgui_rect_t){0, 0, W, H}, CLEAR);
}

/* The field as rmgui_field_paint draws it. */
static void paint_static(rig_t *r, rmgui_fb_t *fb, rmgui_field_caret_t caret)
{
    clear(fb);
    (void)rmgui_field_layout(&r->field, &r->metrics, r->content, &r->layout);
    rmgui_field_paint(fb, &g_font, &g_rs, r->rect, r->rect, &r->field, &r->layout, caret);
}

static void paint_glyphs(rig_t *r, rmgui_fb_t *fb, rmgui_field_glyphs_mode_t mode,
                         rmgui_field_caret_t caret)
{
    clear(fb);
    (void)rmgui_field_layout(&r->field, &r->metrics, r->content, &r->layout);
    rmgui_field_glyphs_paint(fb, &g_font, &g_rs, r->rect, r->rect, &r->field, &r->layout, caret,
                             &r->glyphs, mode);
}

static int same(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    return memcmp(a->pixels, b->pixels, (size_t)W * H * 4u) == 0;
}

static const rmgui_rect_t ALL = {0, 0, W, H};

/* Pixels of `a` and `b` that differ inside `box` (clipped to the frame). */
static int differing(const rmgui_fb_t *a, const rmgui_fb_t *b, rmgui_rect_t box)
{
    int n = 0;
    box = rmgui_rect_intersect(box, ALL);
    for (int y = box.y; y < box.y + box.h; ++y)
        for (int x = box.x; x < box.x + box.w; ++x)
            n += memcmp(a->pixels + ((size_t)y * W + (size_t)x) * 4u,
                        b->pixels + ((size_t)y * W + (size_t)x) * 4u, 4) != 0;
    return n;
}

/* Rows (top, bottom exclusive) of the ink that differs from the face
 * colour inside `box`; top == bottom when there is none. */
static void ink_rows(const rmgui_fb_t *fb, rmgui_rect_t box, int *top, int *bottom)
{
    *top = *bottom = 0;
    for (int y = box.y; y < box.y + box.h; ++y)
        for (int x = box.x; x < box.x + box.w; ++x) {
            const uint8_t *p = fb->pixels + ((size_t)y * W + (size_t)x) * 4u;
            if (p[0] == g_rs.background.r && p[1] == g_rs.background.g &&
                p[2] == g_rs.background.b)
                continue;
            if (*top == *bottom)
                *top = y;
            *bottom = y + 1;
        }
}

/* Width of text[0, n) in the rig's font. */
static int width_of(const char *text, size_t n)
{
    return rmgui_font_measure(&g_font, text, n, PX);
}

/* ------------------------------------------------------------- checks */

/*
 * At rest the animated painter IS rmgui_field_paint, byte for byte: with a
 * zeroed record, once every edit has aged out, with a record made stale by
 * rmgui_field_adopt, with an unknown mode and with a NULL record. A
 * deletion retires at RMGUI_FIELD_GLYPHS_ERASE_MS, an insertion at
 * RMGUI_FIELD_GLYPHS_DURATION_MS, each not a millisecond earlier. Catches a
 * glyph path that repaints rows segmented (or leaves a gap) at rest, a step
 * that never retires or retires every edit at one age, and a paint that
 * trusts a stale record.
 */
static void check_rest_identity(void)
{
    char detail[96];
    rig_init(&g_rig, "Rest", ONE_ROW, 1);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_SHOWN);
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_LAND, RMGUI_FIELD_CARET_SHOWN);
    expect(same(&g_a, &g_b), "a zeroed glyph record paints unlike rmgui_field_paint", "zeroed");

    type(&g_rig, "abc");
    press(&g_rig, RMGUI_INPUT_KEY_HOME, 0);
    press(&g_rig, RMGUI_INPUT_KEY_DELETE, 0);
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, RMGUI_FIELD_GLYPHS_ERASE_MS - 1);
    (void)snprintf(detail, sizeof detail, "count %u at %d ms", (unsigned)g_rig.glyphs.count,
                   RMGUI_FIELD_GLYPHS_ERASE_MS - 1);
    expect(g_rig.glyphs.count == 2 && rmgui_field_glyphs_is_moving(&g_rig.glyphs),
           "an edit younger than its duration stopped animating", detail);
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, 1);
    (void)snprintf(detail, sizeof detail, "count %u, ghost %u at %d ms",
                   (unsigned)g_rig.glyphs.count, (unsigned)g_rig.glyphs.glyph[0].ghost_length,
                   RMGUI_FIELD_GLYPHS_ERASE_MS);
    expect(g_rig.glyphs.count == 1 && g_rig.glyphs.glyph[0].ghost_length == 0,
           "a deletion did not retire at RMGUI_FIELD_GLYPHS_ERASE_MS alone", detail);
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, DURATION - RMGUI_FIELD_GLYPHS_ERASE_MS - 1);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_SHOWN);
    (void)snprintf(detail, sizeof detail, "count %u at %d ms", (unsigned)g_rig.glyphs.count,
                   DURATION - 1);
    expect(g_rig.glyphs.count == 1 && rmgui_field_glyphs_is_moving(&g_rig.glyphs),
           "an insertion younger than the duration stopped animating", detail);
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, 1);
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_SHOWN);
    expect(g_rig.glyphs.count == 0 && !rmgui_field_glyphs_is_moving(&g_rig.glyphs) &&
               same(&g_a, &g_b),
           "edits aged to the duration still paint unlike rmgui_field_paint", "aged out");

    type(&g_rig, "xyz");
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, 30);
    paint_glyphs(&g_rig, &g_b, (rmgui_field_glyphs_mode_t)7, RMGUI_FIELD_CARET_HIDDEN);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
    expect(same(&g_a, &g_b), "an unknown mode animates", "mode 7");
    clear(&g_b);
    rmgui_field_glyphs_paint(&g_b, &g_font, &g_rs, g_rig.rect, g_rig.rect, &g_rig.field,
                             &g_rig.layout, RMGUI_FIELD_CARET_HIDDEN, NULL,
                             RMGUI_FIELD_GLYPHS_WIPE);
    expect(same(&g_a, &g_b), "a NULL record paints unlike rmgui_field_paint", "NULL");
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
    expect(!same(&g_a, &g_b), "a running insertion paints as if at rest", "xyz at 30 ms");
    (void)rmgui_field_adopt(&g_rig.field, "Adopted", 7);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
    expect(same(&g_a, &g_b), "a record made stale by rmgui_field_adopt still animates",
           "adopted");
    press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
    (void)snprintf(detail, sizeof detail, "count %u", (unsigned)g_rig.glyphs.count);
    expect(g_rig.glyphs.count == 0, "a stale record survives the next recording call", detail);
}

/*
 * WIPE: a typed glyph at age 0 paints what the field showed before it (it
 * is not revealed yet), then appears progressively (at least three distinct
 * stages, never further from the static paint than before) and ends on the
 * static paint. Catches a glyph drawn whole at once, an animation that
 * jumps, and one that runs backwards.
 */
static void check_wipe_in(void)
{
    char detail[128];
    int last = 1 << 30, stages = 0, previous = -1, monotone = 1;

    rig_init(&g_rig, "ab", ONE_ROW, 1);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
    type(&g_rig, "W");
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
    expect(same(&g_a, &g_b), "a glyph typed at age 0 is already visible under WIPE",
           "age 0 against the paint before the edit");
    for (int age = 0; age <= DURATION; age += 20) {
        int d;
        paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
        paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
        d = differing(&g_a, &g_b, ALL);
        monotone &= d <= last;
        stages += d != previous;
        last = previous = d;
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, 20);
    }
    (void)snprintf(detail, sizeof detail, "stages %d, monotone %d, final difference %d", stages,
                   monotone, last);
    expect(monotone && stages >= 4 && last == 0,
           "a wiped-in glyph does not converge progressively on the static paint", detail);
}

/* Per column of [x, x + w) (w <= TEXT_CAP), the summed channel distance
 * of `fb` from `base` over the field's content rows; returns the total. */
static long column_ink(const rmgui_fb_t *fb, const rmgui_fb_t *base, int x, int w, long *ink)
{
    long total = 0;
    for (int c = 0; c < w; ++c) {
        ink[c] = 0;
        for (int y = g_rig.content.y; y < g_rig.content.y + g_rig.content.h; ++y)
            for (int k = 0; k < 3; ++k) {
                size_t at = ((size_t)y * W + (size_t)(x + c)) * 4u + (size_t)k;
                ink[c] += labs((long)fb->pixels[at] - (long)base->pixels[at]);
            }
        total += ink[c];
    }
    return total;
}

/*
 * WIPE at 60 Hz: painted every 16 ms from the edit until
 * RMGUI_FIELD_GLYPHS_WIPE_MS, a typed glyph's ink (its distance from the
 * field before the edit) grows in at least eight distinct frames, the
 * first frame after the edit shows at most an eighth of its resting ink,
 * and some frame draws two or more of its columns partly (strictly between
 * none and all of their resting ink). Catches a reveal too short for
 * 60 Hz, an ease that shows much of the glyph at once, and a hard column
 * clip (every column all or nothing).
 */
static void check_wipe_soft(void)
{
    char detail[160];
    long rest[TEXT_CAP], ink[TEXT_CAP], rest_total, last = 0, first = 0;
    int x, w, frames = 0, partial = 0;

    rig_init(&g_rig, "ab", ONE_ROW, 1);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
    type(&g_rig, "W");
    x = g_rig.content.x + width_of("ab", 2);
    w = width_of("W", 1);
    if (w < 1 || w > TEXT_CAP) {
        expect(0, "the WIPE rig's glyph width is out of range", "W");
        return;
    }
    paint_static(&g_rig, &g_b, RMGUI_FIELD_CARET_HIDDEN);
    rest_total = column_ink(&g_b, &g_a, x, w, rest);
    for (int age = 0; age < RMGUI_FIELD_GLYPHS_WIPE_MS; age += 16) {
        long total;
        int now = 0;
        paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
        total = column_ink(&g_b, &g_a, x, w, ink);
        frames += total != last;
        if (age == 16) first = total;
        last = total;
        for (int c = 0; c < w; ++c) now += ink[c] > 0 && ink[c] < rest[c];
        if (now > partial) partial = now;
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, 16);
    }
    (void)snprintf(detail, sizeof detail,
                   "%d frames grew, %ld of %ld ink at 16 ms, at most %d partial columns of %d",
                   frames, first, rest_total, partial, w);
    expect(frames >= 8 && first * 8 <= rest_total && partial >= 2,
           "WIPE does not fade a glyph in over 60 Hz frames behind a soft edge", detail);
}

/*
 * LAND: a typed glyph starts taller than it rests, is still larger two
 * thirds into RMGUI_FIELD_GLYPHS_LAND_MS, and rests on the static paint at
 * RMGUI_FIELD_GLYPHS_LAND_MS while its edit is still recorded;
 * mid-animation it paints unlike WIPE. Catches LAND drawn at size, LAND
 * aliased to WIPE, a landing glyph that never settles or settles within a
 * few 60 Hz frames, and one that settles on the record's duration instead
 * of its own.
 */
static void check_land(void)
{
    char detail[128];
    rmgui_rect_t column;
    int top0, bottom0, top1, bottom1, late;

    rig_init(&g_rig, "ab", ONE_ROW, 1);
    type(&g_rig, "H");
    column = (rmgui_rect_t){g_rig.content.x + width_of("ab", 2) - 2, g_rig.content.y,
                            width_of("H", 1) + 6, g_rig.content.h};
    paint_glyphs(&g_rig, &g_a, RMGUI_FIELD_GLYPHS_LAND, RMGUI_FIELD_CARET_HIDDEN);
    ink_rows(&g_a, column, &top0, &bottom0);
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, 40);
    paint_glyphs(&g_rig, &g_a, RMGUI_FIELD_GLYPHS_LAND, RMGUI_FIELD_CARET_HIDDEN);
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
    expect(!same(&g_a, &g_b), "LAND paints like WIPE mid-animation", "age 40");
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, RMGUI_FIELD_GLYPHS_LAND_MS * 2 / 3 - 40);
    paint_glyphs(&g_rig, &g_a, RMGUI_FIELD_GLYPHS_LAND, RMGUI_FIELD_CARET_HIDDEN);
    paint_static(&g_rig, &g_b, RMGUI_FIELD_CARET_HIDDEN);
    late = differing(&g_a, &g_b, ALL);
    (void)rmgui_field_glyphs_step(&g_rig.glyphs,
                                  RMGUI_FIELD_GLYPHS_LAND_MS - RMGUI_FIELD_GLYPHS_LAND_MS * 2 / 3);
    paint_glyphs(&g_rig, &g_a, RMGUI_FIELD_GLYPHS_LAND, RMGUI_FIELD_CARET_HIDDEN);
    ink_rows(&g_a, column, &top1, &bottom1);
    (void)snprintf(detail, sizeof detail,
                   "ink rows %d..%d at age 0, %d..%d at rest; %d pixels off rest at %d ms", top0,
                   bottom0, top1, bottom1, late, RMGUI_FIELD_GLYPHS_LAND_MS * 2 / 3);
    expect(bottom1 > top1 && bottom0 - top0 > bottom1 - top1,
           "a landing glyph does not start taller than it rests", detail);
    expect(late > 0, "a landing glyph settles before two thirds of its duration", detail);
    expect(g_rig.glyphs.count == 1 && same(&g_a, &g_b),
           "a landed glyph does not rest at RMGUI_FIELD_GLYPHS_LAND_MS", detail);
}

/*
 * A backspace keeps the deleted glyph: at age 0 the field paints what it
 * showed before the deletion, the glyph then wipes out progressively, and
 * the field ends on the static paint of the shorter text. Catches a
 * deletion that vanishes at once, a ghost drawn at the wrong byte, and a
 * gap that never closes.
 */
static void check_wipe_out(void)
{
    char detail[128];
    int last = 1 << 30, stages = 0, previous = -1, monotone = 1;

    rig_init(&g_rig, "abcd", ONE_ROW, 1);
    press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
    press(&g_rig, RMGUI_INPUT_KEY_BACKSPACE, 0);
    for (int mode = RMGUI_FIELD_GLYPHS_WIPE; mode <= RMGUI_FIELD_GLYPHS_LAND; ++mode) {
        paint_glyphs(&g_rig, &g_b, (rmgui_field_glyphs_mode_t)mode, RMGUI_FIELD_CARET_HIDDEN);
        expect(same(&g_a, &g_b), "a deletion at age 0 does not paint the text before it",
               mode == RMGUI_FIELD_GLYPHS_WIPE ? "WIPE" : "LAND");
    }
    for (int age = 0; age <= DURATION; age += 20) {
        int d;
        paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
        paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
        d = differing(&g_a, &g_b, ALL);
        monotone &= d <= last;
        stages += d != previous;
        last = previous = d;
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, 20);
    }
    (void)snprintf(detail, sizeof detail, "stages %d, monotone %d, final difference %d", stages,
                   monotone, last);
    expect(monotone && stages >= 4 && last == 0,
           "a deleted glyph does not wipe out progressively onto the static paint", detail);
}

/*
 * The record follows the text: a multi-byte insertion in the middle spans
 * its bytes, later edits move it, an edit before everything moves all, a
 * paste is one span, and a selection replaced by typing leaves its deleted
 * bytes as a ghost right of the new glyph. Under WIPE a middle insertion
 * changes only the columns of its own glyph. Catches spans measured in
 * codepoints, spans that do not shift, a paste split per byte, and an
 * animation applied at the caret or text end instead of the edit.
 */
static void check_record(void)
{
    char detail[160];
    const rmgui_field_glyph_t *g = g_rig.glyphs.glyph;
    rmgui_rect_t outside;
    int left;

    rig_init(&g_rig, "abcd", ONE_ROW, 1);
    press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
    press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
    type(&g_rig, "\xc3\xa9"); /* U+00E9, two bytes, at byte 2 */
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, 50);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
    left = g_rig.content.x + width_of(g_rig.text, 2);
    outside = (rmgui_rect_t){0, 0, left - 1, H};
    (void)snprintf(detail, sizeof detail, "differing left of it %d, right of it %d",
                   differing(&g_a, &g_b, outside),
                   differing(&g_a, &g_b,
                             (rmgui_rect_t){left + width_of("\xc3\xa9", 2) + 1, 0, W, H}));
    expect(differing(&g_a, &g_b, outside) == 0 &&
               differing(&g_a, &g_b,
                         (rmgui_rect_t){left + width_of("\xc3\xa9", 2) + 1, 0, W, H}) == 0 &&
               !same(&g_a, &g_b),
           "a middle insertion animates pixels outside its own glyph", detail);
    type(&g_rig, "x");
    press(&g_rig, RMGUI_INPUT_KEY_HOME, 0);
    type(&g_rig, "z");
    (void)snprintf(detail, sizeof detail, "count %u, [%u+%u] [%u+%u] [%u+%u]",
                   (unsigned)g_rig.glyphs.count, (unsigned)g[0].at, (unsigned)g[0].length,
                   (unsigned)g[1].at, (unsigned)g[1].length, (unsigned)g[2].at,
                   (unsigned)g[2].length);
    expect(g_rig.glyphs.count == 3 && g[0].at == 3 && g[0].length == 2 && g[1].at == 5 &&
               g[1].length == 1 && g[2].at == 0 && g[2].length == 1 &&
               strcmp(g_rig.text, "zab\xc3\xa9xcd") == 0,
           "recorded spans do not follow later edits byte-exactly", detail);

    rig_init(&g_rig, "hello", ONE_ROW, 1);
    press(&g_rig, RMGUI_INPUT_KEY_HOME, 0);
    press(&g_rig, RMGUI_INPUT_KEY_RIGHT, 0);
    for (int i = 0; i < 3; ++i)
        press(&g_rig, RMGUI_INPUT_KEY_RIGHT, RMGUI_INPUT_MOD_SHIFT);
    type(&g_rig, "E");
    (void)snprintf(detail, sizeof detail, "count %u, ghost at %u '%.*s', insertion [%u+%u]",
                   (unsigned)g_rig.glyphs.count, (unsigned)g[0].at, (int)g[0].ghost_length,
                   g[0].ghost, (unsigned)g[1].at, (unsigned)g[1].length);
    expect(g_rig.glyphs.count == 2 && g[0].ghost_length == 3 && g[0].length == 0 &&
               memcmp(g[0].ghost, "ell", 3) == 0 && g[0].at == 2 && g[1].at == 1 &&
               g[1].length == 1 && g[1].ghost_length == 0,
           "a replaced selection is not a ghost right of its replacement", detail);

    rig_init(&g_rig, "", ONE_ROW, 1);
    type(&g_rig, "w\xc3\xb6rld");
    (void)snprintf(detail, sizeof detail, "count %u, [%u+%u]", (unsigned)g_rig.glyphs.count,
                   (unsigned)g[0].at, (unsigned)g[0].length);
    expect(g_rig.glyphs.count == 1 && g[0].at == 0 && g[0].length == 6,
           "a paste is not one span of its bytes", detail);
    press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
    press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
    type(&g_rig, "q");
    (void)snprintf(detail, sizeof detail, "count %u, [%u+%u]", (unsigned)g_rig.glyphs.count,
                   (unsigned)g[0].at, (unsigned)g[0].length);
    expect(g_rig.glyphs.count == 1 && g[0].at == 4 && g[0].length == 1,
           "typing inside an animating span does not retire it", detail);
}

/*
 * Successive deletions keep their ghosts in text order at one byte:
 * backspacing "cd" and forward-deleting "cd" both leave "c" left of "d".
 * Catches ghosts appended in edit order.
 */
static void check_ghost_order(void)
{
    char detail[96];
    const rmgui_field_glyph_t *g = g_rig.glyphs.glyph;

    for (int forward = 0; forward < 2; ++forward) {
        rig_init(&g_rig, "abcd", ONE_ROW, 1);
        if (forward) {
            press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
            press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
        }
        for (int i = 0; i < 2; ++i)
            press(&g_rig, forward ? RMGUI_INPUT_KEY_DELETE : RMGUI_INPUT_KEY_BACKSPACE, 0);
        (void)snprintf(detail, sizeof detail, "%s: count %u, '%.1s'@%u '%.1s'@%u",
                       forward ? "DELETE" : "BACKSPACE", (unsigned)g_rig.glyphs.count, g[0].ghost,
                       (unsigned)g[0].at, g[1].ghost, (unsigned)g[1].at);
        expect(g_rig.glyphs.count == 2 && g[0].ghost[0] == 'c' && g[1].ghost[0] == 'd' &&
                   g[0].at == 2 && g[1].at == 2,
               "two deletions at one byte do not keep their ghosts in text order", detail);
    }
}

/*
 * Bounds: a deletion longer than RMGUI_FIELD_GLYPHS_GHOST_CAP bytes records
 * no ghost and the field paints its static paint at once; a record full of
 * RMGUI_FIELD_GLYPHS_CAP edits retires the oldest for the next. Catches a
 * truncated ghost, an overflowing copy, and a full record that drops the
 * newest edit.
 */
static void check_bounds(void)
{
    char detail[96];
    char longer[RMGUI_FIELD_GLYPHS_GHOST_CAP + 3];
    unsigned oldest = 0;

    memset(longer, 'm', sizeof longer - 1);
    longer[sizeof longer - 1] = '\0';
    rig_init(&g_rig, longer, ONE_ROW, 1);
    press(&g_rig, RMGUI_INPUT_KEY_HOME, RMGUI_INPUT_MOD_SHIFT);
    press(&g_rig, RMGUI_INPUT_KEY_BACKSPACE, 0);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
    (void)snprintf(detail, sizeof detail, "count %u after a %u-byte deletion",
                   (unsigned)g_rig.glyphs.count, (unsigned)(sizeof longer - 1));
    expect(g_rig.glyphs.count == 0 && same(&g_a, &g_b),
           "a deletion beyond the ghost capacity still animates", detail);

    rig_init(&g_rig, "", ONE_ROW, 1);
    for (int i = 0; i <= RMGUI_FIELD_GLYPHS_CAP; ++i) {
        type(&g_rig, "k");
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, 1);
    }
    for (unsigned i = 0; i < g_rig.glyphs.count; ++i)
        oldest |= g_rig.glyphs.glyph[i].at == 0;
    (void)snprintf(detail, sizeof detail, "count %u, first edit kept %u",
                   (unsigned)g_rig.glyphs.count, oldest);
    expect(g_rig.glyphs.count == RMGUI_FIELD_GLYPHS_CAP && !oldest,
           "a full record does not retire its oldest edit", detail);
}

/*
 * A deletion that removes a line break records no ghost: the joined rows
 * paint as rmgui_field_paint of the shorter text at once. Covers a
 * backspace at a row start and a selection crossing the break. Catches a
 * '\n' kept in a ghost, which the font draws as a missing-glyph box.
 */
static void check_line_break_ghost(void)
{
    static const rmgui_rect_t LINES = {8, 4, 220, 70};
    char detail[128];

    rig_init(&g_rig, "ab\ncd", LINES, 2);
    press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
    press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
    press(&g_rig, RMGUI_INPUT_KEY_BACKSPACE, 0);
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, 20);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
    (void)snprintf(detail, sizeof detail, "text \"%s\", %d pixels differ at age 20", g_rig.text,
                   differing(&g_a, &g_b, ALL));
    expect(strcmp(g_rig.text, "abcd") == 0 && same(&g_a, &g_b),
           "a backspaced line break paints a ghost", detail);

    rig_init(&g_rig, "ab\ncd", LINES, 2);
    press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
    for (int i = 0; i < 3; ++i)
        press(&g_rig, RMGUI_INPUT_KEY_LEFT, RMGUI_INPUT_MOD_SHIFT);
    press(&g_rig, RMGUI_INPUT_KEY_BACKSPACE, 0);
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, 20);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_HIDDEN);
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
    (void)snprintf(detail, sizeof detail, "text \"%s\", %d pixels differ at age 20", g_rig.text,
                   differing(&g_a, &g_b, ALL));
    expect(strcmp(g_rig.text, "ad") == 0 && same(&g_a, &g_b),
           "a deleted selection across a line break paints a ghost", detail);
}

/*
 * Steps compose: step(a) then step(b) leaves the record and the paint that
 * step(a + b) leaves, for splits inside and across both durations, and a
 * huge step retires everything. step reports 0 with nothing animating or
 * dt 0. Catches ages that round per step, a retirement test off by one,
 * and an age that wraps.
 */
static void check_split(void)
{
    static const uint32_t SPLITS[][2] = {{17, 53},  {1, 138}, {70, 70},
                                         {139, 1},  {0, 90},  {174, 1}};
    char detail[96];

    for (size_t s = 0; s < sizeof SPLITS / sizeof SPLITS[0]; ++s) {
        rig_init(&g_rig, "split", ONE_ROW, 1);
        type(&g_rig, "ab");
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, 25);
        press(&g_rig, RMGUI_INPUT_KEY_HOME, 0);
        press(&g_rig, RMGUI_INPUT_KEY_DELETE, 0);
        g_twin = g_rig;
        g_twin.field.text = g_twin.text;
        g_twin.glyphs.text = g_twin.text;
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, SPLITS[s][0]);
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, SPLITS[s][1]);
        (void)rmgui_field_glyphs_step(&g_twin.glyphs, SPLITS[s][0] + SPLITS[s][1]);
        paint_glyphs(&g_rig, &g_a, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_SHOWN);
        paint_glyphs(&g_twin, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_SHOWN);
        (void)snprintf(detail, sizeof detail, "%u+%u: counts %u and %u",
                       (unsigned)SPLITS[s][0], (unsigned)SPLITS[s][1],
                       (unsigned)g_rig.glyphs.count, (unsigned)g_twin.glyphs.count);
        expect(g_rig.glyphs.count == g_twin.glyphs.count &&
                   memcmp(g_rig.glyphs.glyph, g_twin.glyphs.glyph,
                          g_rig.glyphs.count * sizeof g_rig.glyphs.glyph[0]) == 0 &&
                   same(&g_a, &g_b),
               "split steps do not compose", detail);
    }
    expect(rmgui_field_glyphs_step(&g_rig.glyphs, 0) == 0, "step(0) reported a change", "dt 0");
    type(&g_rig, "z");
    expect(rmgui_field_glyphs_step(&g_rig.glyphs, 1) == 1, "a step that aged an edit reported 0",
           "dt 1");
    expect(rmgui_field_glyphs_step(&g_rig.glyphs, UINT32_MAX) == 1 && g_rig.glyphs.count == 0,
           "a huge step did not retire every edit", "dt UINT32_MAX");
    expect(rmgui_field_glyphs_step(&g_rig.glyphs, 5) == 0 && rmgui_field_glyphs_step(NULL, 5) == 0,
           "a step with nothing animating reported a change", "empty");
}

/*
 * Wrapping: an insertion inside the middle row of a wrapped field animates
 * that row only; every other row paints exactly as rmgui_field_paint. The
 * caret stays where the layout put it. Catches glyph offsets taken from the
 * text start instead of the row start, and every row repainted.
 */
static void check_wrapped(void)
{
    char detail[128];
    int line_h = rmgui_font_line_height(PX), row_y;
    rmgui_rect_t above, below;

    rig_init(&g_rig, "alpha beta gamma delta epsilon", WRAPPED, 3);
    (void)snprintf(detail, sizeof detail, "rows %u, row 1 [%u, %u)", (unsigned)g_rig.layout.rows,
                   (unsigned)g_rig.layout.row[1].start, (unsigned)g_rig.layout.row[1].end);
    expect(g_rig.layout.rows >= 3, "the wrapped rig does not wrap to three rows", detail);
    press(&g_rig, RMGUI_INPUT_KEY_HOME, 0);
    for (unsigned i = 0; i < g_rig.layout.row[1].start + 2u; ++i)
        press(&g_rig, RMGUI_INPUT_KEY_RIGHT, 0);
    type(&g_rig, "X");
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, 40);
    paint_static(&g_rig, &g_a, RMGUI_FIELD_CARET_SHOWN);
    paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_SHOWN);
    row_y = g_rig.content.y + (int)(1 - g_rig.layout.first) * line_h;
    above = (rmgui_rect_t){0, 0, W, row_y};
    below = (rmgui_rect_t){0, row_y + line_h, W, H - row_y - line_h};
    (void)snprintf(detail, sizeof detail, "above %d, below %d, in the row %d",
                   differing(&g_a, &g_b, above), differing(&g_a, &g_b, below),
                   differing(&g_a, &g_b, (rmgui_rect_t){0, row_y, W, line_h}));
    expect(differing(&g_a, &g_b, above) == 0 && differing(&g_a, &g_b, below) == 0 &&
               differing(&g_a, &g_b, (rmgui_rect_t){0, row_y, W, line_h}) > 0,
           "an insertion in a wrapped row animates other rows", detail);
}

/* NULL arguments refuse: an all-zero result, the field unchanged. Catches a
 * recording input that edits without its record. */
static void check_refusals(void)
{
    rmgui_input_t in;
    rmgui_input_result_t r;

    rig_init(&g_rig, "keep", ONE_ROW, 1);
    memset(&in, 0, sizeof in);
    in.kind = RMGUI_INPUT_KIND_TEXT;
    in.u.text.utf8 = "x";
    in.u.text.length = 1;
    r = rmgui_field_glyphs_input(NULL, &g_rig.field, &g_rig.layout, g_rig.rect, &in);
    expect(r.kind == RMGUI_INPUT_RESULT_NONE && !r.consumed && strcmp(g_rig.text, "keep") == 0,
           "a NULL glyph record still edited the field", g_rig.text);
    r = rmgui_field_glyphs_input(&g_rig.glyphs, NULL, &g_rig.layout, g_rig.rect, &in);
    expect(r.kind == RMGUI_INPUT_RESULT_NONE && !r.consumed && g_rig.glyphs.count == 0,
           "a NULL field was recorded", "NULL self");
    expect(!rmgui_field_glyphs_is_moving(NULL), "a NULL record is moving", "NULL");
}

/* ------------------------------------------------------------ digest */

static uint32_t fnv = 2166136261u;

static void hash_fb(const rmgui_fb_t *fb)
{
    for (size_t i = 0; i < (size_t)W * H * 4u; ++i) {
        fnv ^= fb->pixels[i];
        fnv *= 16777619u;
    }
}

/* A fixed scene: "abc" typed at once in each mode at 0, 40 and 80 ms, and
 * a backspace 40 ms old. */
static int print_digest(void)
{
    for (int mode = RMGUI_FIELD_GLYPHS_WIPE; mode <= RMGUI_FIELD_GLYPHS_LAND; ++mode) {
        rig_init(&g_rig, "Type ", ONE_ROW, 1);
        type(&g_rig, "abc");
        for (int age = 0; age <= 80; age += 40) {
            paint_glyphs(&g_rig, &g_a, (rmgui_field_glyphs_mode_t)mode, RMGUI_FIELD_CARET_SHOWN);
            hash_fb(&g_a);
            (void)rmgui_field_glyphs_step(&g_rig.glyphs, 40);
        }
    }
    press(&g_rig, RMGUI_INPUT_KEY_BACKSPACE, 0);
    (void)rmgui_field_glyphs_step(&g_rig.glyphs, 40);
    paint_glyphs(&g_rig, &g_a, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_SHOWN);
    hash_fb(&g_a);
    if (failures != 0)
        return 1;
    printf("digest=%08lx\n", (unsigned long)fnv);
    return 0;
}

static int setup(const char *font_path)
{
    size_t length = 0;
    g_font_bytes = load_file(font_path, &length);
    if (g_font_bytes == NULL || rmgui_font_init(&g_font, g_font_bytes, length) != 0) {
        printf("FAIL font %s: not readable, or refused by rmgui_font_init\n", font_path);
        return -1;
    }
    if (rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_TEXT_FIELD,
                            RMGUI_STYLE_STATE_NORMAL, PX, 100, &g_rs) != 0) {
        printf("FAIL the TEXT_FIELD style did not resolve\n");
        return -1;
    }
    if (rmgui_fb_alloc(&g_a, W, H) != 0 || rmgui_fb_alloc(&g_b, W, H) != 0) {
        printf("FAIL the test framebuffers could not be allocated\n");
        return -1;
    }
    return 0;
}

static void teardown(void)
{
    rmgui_fb_free(&g_a);
    rmgui_fb_free(&g_b);
    rmgui_font_fini(&g_font);
    free(g_font_bytes);
}

int main(int argc, char **argv)
{
    int digest = argc == 3 && strcmp(argv[1], "--digest") == 0;
    int rc;
    if (!digest && argc != 2) {
        fprintf(stderr, "usage: test-field_glyphs [--digest] FONT\n");
        return 2;
    }
    if (setup(argv[argc - 1]) != 0) {
        teardown();
        return 1;
    }
    if (digest) {
        rc = print_digest();
        teardown();
        return rc;
    }
    check_rest_identity();
    check_wipe_in();
    check_wipe_soft();
    check_land();
    check_wipe_out();
    check_record();
    check_ghost_order();
    check_bounds();
    check_line_break_ghost();
    check_split();
    check_wrapped();
    check_refusals();
    teardown();
    if (failures != 0)
        return 1;
    printf("field_glyphs: rest identity, wipe, land, ghosts, record, bounds, line break and "
           "split contract PASS\n");
    return 0;
}
