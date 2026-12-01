/*
 * The glyph-motion contract of field.h (rmgui_field_glyphs_* and the
 * animated label rmgui_label_glyphs_*), through the installed headers and
 * the link contract only. Each check names the invariant it holds and, in
 * its comment, the wrong implementation that breaks it. Edits go through
 * rmgui_field_glyphs_input exactly as a host sends them, label changes
 * through rmgui_label_glyphs_note; paints land on an opaque framebuffer
 * cleared before each one.
 *
 * usage: test-field_glyphs FONT            run every check; exit 1 on failure
 *        test-field_glyphs --digest FONT   print digest=<fnv-1a 32, 8 hex
 *                                          digits> of a fixed animated field
 *                                          scene and label_digest=<...> of a
 *                                          fixed animated label scene; the
 *                                          lines must be equal on every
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
 * At most one ghost animates: a second deletion 30 ms after the first
 * retires the first one's ghost and leaves its own, at age 0, under both
 * BACKSPACE and DELETE; an insertion animating beside them is untouched.
 * Catches a held BACKSPACE trailing a ghost per key repeat right of the
 * caret (before: two ghosts, 'c' and 'd').
 */
static void check_one_ghost(void)
{
    char detail[128];
    const rmgui_field_glyph_t *g = g_rig.glyphs.glyph;

    for (int forward = 0; forward < 2; ++forward) {
        rig_init(&g_rig, "abcd", ONE_ROW, 1);
        if (forward) {
            press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
            press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
        }
        press(&g_rig, forward ? RMGUI_INPUT_KEY_DELETE : RMGUI_INPUT_KEY_BACKSPACE, 0);
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, 30);
        press(&g_rig, forward ? RMGUI_INPUT_KEY_DELETE : RMGUI_INPUT_KEY_BACKSPACE, 0);
        (void)snprintf(detail, sizeof detail, "%s: count %u, '%.*s'@%u age %u",
                       forward ? "DELETE" : "BACKSPACE", (unsigned)g_rig.glyphs.count,
                       (int)g[0].ghost_length, g[0].ghost, (unsigned)g[0].at,
                       (unsigned)g[0].age_ms);
        expect(g_rig.glyphs.count == 1 && g[0].ghost_length == 1 &&
                   g[0].ghost[0] == (forward ? 'd' : 'c') && g[0].at == 2 && g[0].age_ms == 0,
               "a second deletion did not retire the first one's ghost", detail);
    }

    rig_init(&g_rig, "abcd", ONE_ROW, 1);
    press(&g_rig, RMGUI_INPUT_KEY_HOME, 0);
    type(&g_rig, "x");
    press(&g_rig, RMGUI_INPUT_KEY_END, 0);
    press(&g_rig, RMGUI_INPUT_KEY_BACKSPACE, 0);
    press(&g_rig, RMGUI_INPUT_KEY_BACKSPACE, 0);
    (void)snprintf(detail, sizeof detail, "count %u, [%u+%u] '%.*s'@%u",
                   (unsigned)g_rig.glyphs.count, (unsigned)g[0].at, (unsigned)g[0].length,
                   (int)g[1].ghost_length, g[1].ghost, (unsigned)g[1].at);
    expect(g_rig.glyphs.count == 2 && g[0].at == 0 && g[0].length == 1 &&
               g[1].ghost_length == 1 && g[1].ghost[0] == 'c' && g[1].at == 3,
           "two deletions beside an insertion kept two ghosts or retired the insertion", detail);
}

/* The column the caret paints at in `mode`: the one column where painting
 * it shown differs from painting it hidden, else -1. */
static int caret_column(rig_t *r, rmgui_field_glyphs_mode_t mode)
{
    int column = -1;

    paint_glyphs(r, &g_a, mode, RMGUI_FIELD_CARET_HIDDEN);
    paint_glyphs(r, &g_b, mode, RMGUI_FIELD_CARET_SHOWN);
    for (int x = 0; x < W; ++x) {
        if (differing(&g_a, &g_b, (rmgui_rect_t){x, 0, 1, H}) == 0) continue;
        if (column >= 0) return -1;
        column = x;
    }
    return column;
}

/*
 * The caret rides the right edge of a ghost it backspaced (here the second
 * of two backspaces 30 ms apart): at age 0 it paints at its column in the
 * text before the deletion, mid-collapse at the left edge of the text the
 * ghost still holds apart (where a selection starting at the ghost's byte
 * begins), and from RMGUI_FIELD_GLYPHS_ERASE_MS at its own column. A
 * forward DELETE's ghost lies right of the caret, which stays put. Both
 * modes. Catches a caret painted at its post-edit column while the deleted
 * glyph still shows right of it (before: the column at age 0 and
 * mid-collapse is the post-edit one), and a DELETE caret jumping right.
 */
static void check_caret_ride(void)
{
    char detail[160];

    for (int mode = RMGUI_FIELD_GLYPHS_WIPE; mode <= RMGUI_FIELD_GLYPHS_LAND; ++mode) {
        rmgui_field_glyphs_mode_t m = (rmgui_field_glyphs_mode_t)mode;
        const char *name = m == RMGUI_FIELD_GLYPHS_WIPE ? "WIPE" : "LAND";
        int before, at0, mid, edge, rest, own;

        rig_init(&g_rig, "abcdef", ONE_ROW, 1);
        press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
        press(&g_rig, RMGUI_INPUT_KEY_LEFT, 0);
        press(&g_rig, RMGUI_INPUT_KEY_BACKSPACE, 0);
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, 30);
        (void)caret_column(&g_rig, m);
        before = g_rig.layout.content.x + g_rig.layout.caret_x;
        press(&g_rig, RMGUI_INPUT_KEY_BACKSPACE, 0);
        at0 = caret_column(&g_rig, m);
        own = g_rig.layout.content.x + g_rig.layout.caret_x;
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, RMGUI_FIELD_GLYPHS_ERASE_MS / 3);
        mid = caret_column(&g_rig, m);
        g_twin = g_rig;
        g_twin.field.text = g_twin.text;
        g_twin.glyphs.text = g_twin.text;
        press(&g_twin, RMGUI_INPUT_KEY_RIGHT, RMGUI_INPUT_MOD_SHIFT);
        paint_glyphs(&g_rig, &g_a, m, RMGUI_FIELD_CARET_HIDDEN);
        paint_glyphs(&g_twin, &g_b, m, RMGUI_FIELD_CARET_HIDDEN);
        edge = -1;
        for (int x = 0; x < W && edge < 0; ++x)
            if (differing(&g_a, &g_b, (rmgui_rect_t){x, 0, 1, H}) > 0) edge = x;
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, RMGUI_FIELD_GLYPHS_ERASE_MS);
        rest = caret_column(&g_rig, m);
        (void)snprintf(detail, sizeof detail,
                       "%s: before %d, age 0 %d, age %d %d (selection edge %d), rest %d, own %d",
                       name, before, at0, RMGUI_FIELD_GLYPHS_ERASE_MS / 3, mid, edge, rest, own);
        expect(at0 == before && mid > own && mid < before && mid == edge && rest == own,
               "the caret does not ride a backspaced ghost's right edge", detail);

        rig_init(&g_rig, "abcdef", ONE_ROW, 1);
        press(&g_rig, RMGUI_INPUT_KEY_HOME, 0);
        press(&g_rig, RMGUI_INPUT_KEY_RIGHT, 0);
        press(&g_rig, RMGUI_INPUT_KEY_RIGHT, 0);
        before = caret_column(&g_rig, m);
        press(&g_rig, RMGUI_INPUT_KEY_DELETE, 0);
        (void)rmgui_field_glyphs_step(&g_rig.glyphs, RMGUI_FIELD_GLYPHS_ERASE_MS / 3);
        mid = caret_column(&g_rig, m);
        (void)snprintf(detail, sizeof detail, "%s: before %d, mid-collapse %d", name, before, mid);
        expect(mid == before, "a forward DELETE moves the caret off its column", detail);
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

/* A field and its outstanding glyph record can outlive the old 8-bit stamp.
 * Rebinding the same storage must also advance the full revision. */
static void check_revision_invalidation(void)
{
    static const char *const updates[] = {"ab\nce", "ab\ncd"};

    for (unsigned rebind = 0; rebind < 2; ++rebind) {
        const char *detail = rebind ? "255 adoptions and a rebind" : "256 adoptions";

        rig_init(&g_rig, "a\nbc", WRAPPED, 3);
        type(&g_rig, "d");
        for (unsigned i = 0; i < 256u - rebind; ++i)
            expect(rmgui_field_adopt(&g_rig.field, updates[i % 2], 5) == 0,
                   "the field refused a same-length replacement", detail);
        if (rebind)
            expect(rmgui_field_bind(&g_rig.field, g_rig.text, TEXT_CAP) == 0,
                   "the field refused to rebind its storage", detail);

        rig_init(&g_twin, updates[!rebind], WRAPPED, 3);
        paint_static(&g_twin, &g_a, RMGUI_FIELD_CARET_HIDDEN);
        paint_static(&g_rig, &g_b, RMGUI_FIELD_CARET_HIDDEN);
        expect(g_rig.layout.rows == 2 && g_rig.layout.row[0].end == 2 &&
                   g_rig.layout.row[1].start == 3 && same(&g_a, &g_b),
               "retained layout does not match a fresh layout with the moved newline", detail);
        paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
        expect(same(&g_a, &g_b), "an obsolete glyph record still animates replaced text", detail);

        type(&g_rig, "W");
        paint_glyphs(&g_rig, &g_b, RMGUI_FIELD_GLYPHS_WIPE, RMGUI_FIELD_CARET_HIDDEN);
        expect(same(&g_a, &g_b), "a new insertion does not animate after many adoptions", detail);
        paint_static(&g_rig, &g_b, RMGUI_FIELD_CARET_HIDDEN);
        expect(!same(&g_a, &g_b), "the new insertion did not change the committed text", detail);
    }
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

/* ------------------------------------------------------ animated label */

static const rmgui_color_t BLACK = {0, 0, 0, 255};
static const rmgui_color_t GREEN = {0, 255, 0, 255};
static const rmgui_color_t RED = {255, 0, 0, 255};
static const rmgui_color_t NONE = {0, 0, 0, 0};
static const rmgui_color_t INK = {230, 230, 210, 255};
static const rmgui_rect_t LABEL = {8, 6, 220, 68};
/* A flow width that wraps the long texts below. */
#define LABEL_WRAP 90

static rmgui_fb_t g_c;
static rmgui_label_glyphs_t g_label, g_label_twin, g_label_red, g_label_green;

static rmgui_label_text_t label_of(const char *text, const rmgui_label_run_t *runs,
                                   uint32_t run_count, rmgui_color_t color)
{
    rmgui_label_text_t label = {text, (uint32_t)strlen(text), runs, run_count, color};
    return label;
}

static void paint_label(rmgui_fb_t *fb, rmgui_color_t ground, const rmgui_label_text_t *label,
                        int wrap_w, const rmgui_label_glyphs_t *glyphs,
                        rmgui_field_glyphs_mode_t mode)
{
    rmgui_fb_fill_rect(fb, ALL, ground);
    rmgui_label_glyphs_paint(fb, &g_font, LABEL, ALL, PX, wrap_w, label, glyphs, mode);
}

/* The kernel's paragraph painter over a TEXT node at LABEL. */
static void paint_paragraph(rmgui_fb_t *fb, const char *text, int wrap_w, rmgui_color_t color)
{
    rmgui_layout_snapshot_node_t node;
    memset(&node, 0, sizeof node);
    node.rect = LABEL;
    node.clip = ALL;
    node.text_x = LABEL.x;
    node.text_y = LABEL.y;
    node.flow_w = wrap_w;
    clear(fb);
    rmgui_paint_paragraph(fb, &g_font, &node, text, PX, color);
}

/* A one-line styled label drawn run by run with rmgui_paint_text, each run
 * at the width of the text before it; `rest` colours bytes past the runs. */
static void paint_runs(rmgui_fb_t *fb, const char *text, const rmgui_label_run_t *runs,
                       unsigned run_count, rmgui_color_t rest)
{
    size_t at = 0, length = strlen(text);
    clear(fb);
    for (unsigned i = 0; i <= run_count && at < length; ++i) {
        size_t end = i < run_count ? at + runs[i].length : length;
        if (end > length)
            end = length;
        rmgui_paint_text(fb, &g_font, LABEL, ALL, LABEL.x + width_of(text, at), LABEL.y,
                         text + at, end - at, PX, i < run_count ? runs[i].color : rest);
        at = end;
    }
}

/*
 * At rest a label paints its static paint, byte for byte: one colour is
 * rmgui_paint_paragraph's paint (one line, newlines, wrapped, empty, a
 * trailing newline), styled runs are each run drawn at the width before it,
 * whether the record is NULL, zeroed, retired after an insertion at
 * RMGUI_FIELD_GLYPHS_DURATION_MS and after a deletion at
 * RMGUI_FIELD_GLYPHS_ERASE_MS (each still moving a millisecond earlier),
 * stale, or handed with an unknown mode. Catches a label painter that flows
 * rows unlike the paragraph painter, places runs by a different width,
 * retires early or never, or trusts a record of another text.
 */
static void check_label_rest(void)
{
    static const struct {
        const char *text;
        int wrap_w;
    } CASES[] = {{"Plain label", 0},
                 {"two\nlines", 0},
                 {"A label long enough to wrap at the flow width more than once", LABEL_WRAP},
                 {"", 0},
                 {"ends in a newline\n", LABEL_WRAP}};
    static const rmgui_label_run_t RUNS[] = {{5, {0, 255, 0, 255}}, {6, {255, 0, 0, 255}},
                                             {0, {0, 0, 255, 255}}, {3, {0, 255, 0, 255}}};
    rmgui_label_text_t before, after;
    char detail[96];

    memset(&g_label, 0, sizeof g_label);
    for (size_t i = 0; i < sizeof CASES / sizeof CASES[0]; ++i) {
        rmgui_label_text_t label = label_of(CASES[i].text, NULL, 0, INK);
        (void)snprintf(detail, sizeof detail, "\"%s\" wrap %d", CASES[i].text, CASES[i].wrap_w);
        paint_paragraph(&g_a, CASES[i].text, CASES[i].wrap_w, INK);
        paint_label(&g_b, CLEAR, &label, CASES[i].wrap_w, &g_label, RMGUI_FIELD_GLYPHS_WIPE);
        expect(same(&g_a, &g_b), "a zeroed label record paints unlike rmgui_paint_paragraph",
               detail);
        paint_label(&g_b, CLEAR, &label, CASES[i].wrap_w, NULL, RMGUI_FIELD_GLYPHS_LAND);
        expect(same(&g_a, &g_b), "a label without a record paints unlike rmgui_paint_paragraph",
               detail);
    }

    before = label_of("A label", NULL, 0, INK);
    after = label_of("A label long enough to wrap", NULL, 0, INK);
    expect(rmgui_label_glyphs_note(&g_label, &before, &after) == 0, "a label note was refused",
           "append");
    (void)rmgui_label_glyphs_step(&g_label, DURATION - 1);
    expect(rmgui_label_glyphs_is_moving(&g_label), "an insertion stopped before the duration",
           "append");
    (void)rmgui_label_glyphs_step(&g_label, 1);
    paint_paragraph(&g_a, after.text, LABEL_WRAP, INK);
    paint_label(&g_b, CLEAR, &after, LABEL_WRAP, &g_label, RMGUI_FIELD_GLYPHS_LAND);
    expect(!rmgui_label_glyphs_is_moving(&g_label) && same(&g_a, &g_b),
           "a label did not rest at its static paint at RMGUI_FIELD_GLYPHS_DURATION_MS",
           "append");

    before = after;
    after = label_of("A long enough to wrap", NULL, 0, INK);
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    (void)rmgui_label_glyphs_step(&g_label, RMGUI_FIELD_GLYPHS_ERASE_MS - 1);
    expect(rmgui_label_glyphs_is_moving(&g_label), "a deletion stopped before its duration",
           "delete");
    (void)rmgui_label_glyphs_step(&g_label, 1);
    paint_paragraph(&g_a, after.text, LABEL_WRAP, INK);
    paint_label(&g_b, CLEAR, &after, LABEL_WRAP, &g_label, RMGUI_FIELD_GLYPHS_WIPE);
    expect(!rmgui_label_glyphs_is_moving(&g_label) && same(&g_a, &g_b),
           "a label did not rest at its static paint at RMGUI_FIELD_GLYPHS_ERASE_MS", "delete");

    after = label_of("Hello there, you", RUNS, 4, INK);
    paint_runs(&g_a, after.text, RUNS, 4, INK);
    paint_label(&g_b, CLEAR, &after, 0, NULL, RMGUI_FIELD_GLYPHS_WIPE);
    expect(same(&g_a, &g_b), "a styled label paints unlike its runs drawn one by one", "runs");

    before = label_of("Hello", RUNS, 4, INK);
    memset(&g_label, 0, sizeof g_label);
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    before = label_of("Hello there, you all", RUNS, 4, INK);
    paint_label(&g_b, CLEAR, &before, 0, &g_label, RMGUI_FIELD_GLYPHS_LAND);
    paint_runs(&g_a, before.text, RUNS, 4, INK);
    expect(same(&g_a, &g_b), "a record of another text animated the label", "stale");
    paint_label(&g_b, CLEAR, &after, 0, &g_label, (rmgui_field_glyphs_mode_t)7);
    paint_runs(&g_a, after.text, RUNS, 4, INK);
    expect(same(&g_a, &g_b), "an unknown mode animated the label", "mode 7");
}

/* Count of pixels breaking the colour separation of frame `a` against the
 * red-only frame `red` and the green-only frame `green`: blue ink, red ink
 * where no red glyph drew, green ink where no green glyph drew. Adds the
 * red and green ink `a` shows to *reds and *greens. */
static int colour_breaks(const rmgui_fb_t *a, const rmgui_fb_t *red, const rmgui_fb_t *green,
                         long *reds, long *greens)
{
    int breaks = 0;
    for (size_t i = 0; i < (size_t)W * H * 4u; i += 4) {
        const uint8_t *p = a->pixels + i;
        breaks += p[2] != 0 || (p[0] != 0 && red->pixels[i] == 0) ||
                  (p[1] != 0 && green->pixels[i + 1] == 0);
        *reds += p[0] != 0;
        *greens += p[1] != 0;
    }
    return breaks;
}

/*
 * Styled runs keep their colours in every frame: a mixed red/green
 * insertion appended to green text, then the deletion of a mixed run, in
 * both modes, painted at every 60 Hz frame over black. Each frame is
 * checked against the same label with its green runs transparent and with
 * its red runs transparent: no blue ink, no red ink where no red glyph
 * drew, no green where no green drew. The first frame differs from the
 * label at rest (the motion is painted) and every frame shows both colours.
 * Catches moving glyphs drawn in one colour (the fallback, the first run's,
 * the insertion's first run's) and ghosts drawn in the new text's colours.
 */
static void check_label_colors(void)
{
    static const char *const TEXTS[] = {"Ann:", "Ann: Bob hi", "Ann: hi"};
    static const uint32_t LENGTHS[][3] = {{4, 0, 0}, {4, 4, 3}, {4, 3, 0}};
    static const uint32_t RUN_COUNTS[] = {1, 3, 2};
    /* Run colours: green, red, green; per variant (full, red only, green only). */
    rmgui_label_run_t runs[3][3][3];
    rmgui_label_text_t text[3][3];
    rmgui_label_glyphs_t *record[3] = {&g_label, &g_label_red, &g_label_green};
    char detail[96];

    for (int v = 0; v < 3; ++v)
        for (int t = 0; t < 3; ++t) {
            for (int r = 0; r < 3; ++r) {
                rmgui_color_t c = r == 1 ? RED : GREEN;
                if ((v == 1 && r != 1) || (v == 2 && r == 1))
                    c = NONE;
                runs[v][t][r].length = LENGTHS[t][r];
                runs[v][t][r].color = c;
            }
            text[v][t] = label_of(TEXTS[t], runs[v][t], RUN_COUNTS[t], (rmgui_color_t){0, 0, 255, 255});
        }
    for (int mode = RMGUI_FIELD_GLYPHS_WIPE; mode <= RMGUI_FIELD_GLYPHS_LAND; ++mode)
        for (int edit = 0; edit < 2; ++edit) {
            int life = edit == 0 ? DURATION : RMGUI_FIELD_GLYPHS_ERASE_MS;
            int breaks = 0, still = 1;
            long reds = 0, greens = 0;
            for (int v = 0; v < 3; ++v) {
                memset(record[v], 0, sizeof *record[v]);
                (void)rmgui_label_glyphs_note(record[v], &text[v][edit], &text[v][edit + 1]);
            }
            paint_label(&g_c, BLACK, &text[0][edit + 1], 0, NULL, RMGUI_FIELD_GLYPHS_WIPE);
            for (int age = 0; age < life; age += 16) {
                paint_label(&g_a, BLACK, &text[0][edit + 1], 0, record[0],
                            (rmgui_field_glyphs_mode_t)mode);
                if (age == 0)
                    still = same(&g_a, &g_c);
                paint_label(&g_b, BLACK, &text[1][edit + 1], 0, record[1],
                            (rmgui_field_glyphs_mode_t)mode);
                paint_label(&g_c, BLACK, &text[2][edit + 1], 0, record[2],
                            (rmgui_field_glyphs_mode_t)mode);
                breaks += colour_breaks(&g_a, &g_b, &g_c, &reds, &greens);
                for (int v = 0; v < 3; ++v)
                    (void)rmgui_label_glyphs_step(record[v], 16);
            }
            (void)snprintf(detail, sizeof detail, "mode %d %s: %d breaking px, red %ld green %ld",
                           mode, edit == 0 ? "insert" : "delete", breaks, reds, greens);
            expect(breaks == 0, "a moving glyph lost its run's colour", detail);
            expect(!still && reds > 0 && greens > 0, "the styled motion was not painted", detail);
        }
}

/*
 * Steps compose for a label as for a field: step(a) then step(b) leaves
 * the record (glyphs, ghost colours, count) and the paint step(a + b)
 * leaves, for splits inside and across both durations. Catches ages that
 * round per step and ghost colours that do not move with their slot.
 */
static void check_label_split(void)
{
    static const uint32_t SPLITS[][2] = {{17, 53}, {1, 138}, {70, 70}, {139, 1}, {0, 90}, {174, 1}};
    static const rmgui_label_run_t R1[] = {{4, {0, 255, 0, 255}}, {4, {255, 0, 0, 255}}};
    static const rmgui_label_run_t R2[] = {{4, {0, 255, 0, 255}}, {7, {255, 0, 0, 255}}};
    static const rmgui_label_run_t R3[] = {{4, {0, 255, 0, 255}}, {4, {255, 0, 0, 255}}};
    rmgui_label_text_t t1 = label_of("Ann: go", R1, 2, INK);
    rmgui_label_text_t t2 = label_of("Ann: go on", R2, 2, INK);
    rmgui_label_text_t t3 = label_of("Ann:  on", R3, 2, INK);
    char detail[96];

    for (size_t s = 0; s < sizeof SPLITS / sizeof SPLITS[0]; ++s) {
        memset(&g_label, 0, sizeof g_label);
        (void)rmgui_label_glyphs_note(&g_label, &t1, &t2);
        (void)rmgui_label_glyphs_step(&g_label, 25);
        (void)rmgui_label_glyphs_note(&g_label, &t2, &t3);
        g_label_twin = g_label;
        (void)rmgui_label_glyphs_step(&g_label, SPLITS[s][0]);
        (void)rmgui_label_glyphs_step(&g_label, SPLITS[s][1]);
        (void)rmgui_label_glyphs_step(&g_label_twin, SPLITS[s][0] + SPLITS[s][1]);
        paint_label(&g_a, CLEAR, &t3, 0, &g_label, RMGUI_FIELD_GLYPHS_WIPE);
        paint_label(&g_b, CLEAR, &t3, 0, &g_label_twin, RMGUI_FIELD_GLYPHS_WIPE);
        (void)snprintf(detail, sizeof detail, "%u+%u: counts %u and %u",
                       (unsigned)SPLITS[s][0], (unsigned)SPLITS[s][1],
                       (unsigned)g_label.count, (unsigned)g_label_twin.count);
        expect(g_label.count == g_label_twin.count &&
                   memcmp(g_label.glyph, g_label_twin.glyph,
                          g_label.count * sizeof g_label.glyph[0]) == 0 &&
                   memcmp(g_label.ghost_color, g_label_twin.ghost_color,
                          g_label.count * sizeof g_label.ghost_color[0]) == 0 &&
                   same(&g_a, &g_b),
               "split label steps do not compose", detail);
    }
    expect(rmgui_label_glyphs_step(&g_label, 0) == 0 && rmgui_label_glyphs_step(NULL, 5) == 0 &&
               !rmgui_label_glyphs_is_moving(NULL),
           "a label step reported a change with nothing to age", "dt 0, NULL");
    memset(&g_label, 0, sizeof g_label);
    (void)rmgui_label_glyphs_note(&g_label, &t1, &t2);
    expect(rmgui_label_glyphs_step(&g_label, UINT32_MAX) == 1 && g_label.count == 0 &&
               rmgui_label_glyphs_step(&g_label, 5) == 0,
           "a huge label step did not retire every edit", "dt UINT32_MAX");
}

/*
 * The record follows the text: one edit between the common prefix and
 * suffix, on codepoint boundaries; ghosts keep the colours `before` gave
 * each byte, also after an older ghost retires; RMGUI_FIELD_GLYPHS_CAP + 3
 * appends keep the newest RMGUI_FIELD_GLYPHS_CAP; a deletion over
 * RMGUI_FIELD_GLYPHS_GHOST_CAP bytes, or holding '\n', leaves no ghost; a
 * record of another length is discarded; bad texts are refused with the
 * record unchanged. A full record paints. Catches a diff that splits a
 * codepoint, ghost colours read from the new text or left behind when
 * slots move, an unbounded record, and an edit recorded against a stale
 * record.
 */
static void check_label_record(void)
{
    static const rmgui_label_run_t MIXED[] = {{5, {0, 255, 0, 255}}, {3, {255, 0, 0, 255}},
                                              {3, {0, 0, 255, 255}}};
    static const rmgui_label_run_t SPLIT_AB[] = {{2, {255, 0, 0, 255}}, {2, {0, 255, 0, 255}}};
    static const rmgui_label_run_t SPLIT_BCD[] = {{1, {255, 0, 0, 255}}, {2, {0, 255, 0, 255}}};
    static const rmgui_label_run_t SPLIT_BC[] = {{1, {255, 0, 0, 255}}, {1, {0, 255, 0, 255}}};
    char text[RMGUI_FIELD_GLYPHS_CAP + 8];
    char long_text[64];
    rmgui_label_text_t before, after;
    char detail[96];

    memset(&g_label, 0, sizeof g_label);
    before = label_of("hello world", NULL, 0, INK);
    after = label_of("hello big world", NULL, 0, INK);
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    (void)snprintf(detail, sizeof detail, "count %u at %u length %u", (unsigned)g_label.count,
                   (unsigned)g_label.glyph[0].at, (unsigned)g_label.glyph[0].length);
    expect(g_label.count == 1 && g_label.glyph[0].at == 6 && g_label.glyph[0].length == 4 &&
               g_label.length == 15,
           "an insertion was recorded off its bytes", detail);

    memset(&g_label, 0, sizeof g_label);
    before = label_of("caf\xc3\xa9!", NULL, 0, INK);
    after = label_of("caf\xc3\xa8!", NULL, 0, INK);
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    (void)snprintf(detail, sizeof detail, "count %u ghost at %u of %u", (unsigned)g_label.count,
                   (unsigned)g_label.glyph[0].at, (unsigned)g_label.glyph[0].ghost_length);
    expect(g_label.count == 2 && g_label.glyph[0].ghost_length == 2 && g_label.glyph[0].at == 5 &&
               g_label.glyph[1].at == 3 && g_label.glyph[1].length == 2,
           "a replacement split a codepoint", detail);

    memset(&g_label, 0, sizeof g_label);
    before = label_of("Ann: Bob hi", MIXED, 3, INK);
    after = label_of("Ann: hi", MIXED, 1, INK);
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    expect(g_label.count == 1 && g_label.glyph[0].ghost_length == 4 &&
               memcmp(g_label.glyph[0].ghost, "Bob ", 4) == 0 &&
               g_label.ghost_color[0][0].r == 255 && g_label.ghost_color[0][2].r == 255 &&
               g_label.ghost_color[0][3].b == 255 && g_label.ghost_color[0][3].r == 0,
           "a ghost did not keep the colours its bytes had", "Bob ");

    memset(&g_label, 0, sizeof g_label);
    before = label_of("abcd", SPLIT_AB, 2, INK);
    after = label_of("bcd", SPLIT_BCD, 2, INK);
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    (void)rmgui_label_glyphs_step(&g_label, 100);
    before = after;
    after = label_of("bc", SPLIT_BC, 2, INK);
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    (void)rmgui_label_glyphs_step(&g_label, 50);
    expect(g_label.count == 1 && g_label.glyph[0].ghost[0] == 'd' &&
               g_label.ghost_color[0][0].g == 255 && g_label.ghost_color[0][0].r == 0,
           "a ghost lost its colours when an older ghost retired", "d after a");

    memset(&g_label, 0, sizeof g_label);
    for (int i = 0; i < RMGUI_FIELD_GLYPHS_CAP + 3; ++i) {
        memset(text, 'a', (size_t)i + 1u);
        text[i + 1] = '\0';
        before = label_of(text, NULL, 0, INK);
        before.length = (uint32_t)i;
        after = label_of(text, NULL, 0, INK);
        expect(rmgui_label_glyphs_note(&g_label, &before, &after) == 0,
               "an in-place append was refused", "append");
        (void)rmgui_label_glyphs_step(&g_label, 1);
    }
    (void)snprintf(detail, sizeof detail, "count %u, oldest at %u", (unsigned)g_label.count,
                   (unsigned)g_label.glyph[0].at);
    expect(g_label.count == RMGUI_FIELD_GLYPHS_CAP && g_label.glyph[0].at == 3 &&
               g_label.glyph[RMGUI_FIELD_GLYPHS_CAP - 1].at == RMGUI_FIELD_GLYPHS_CAP + 2,
           "a full label record did not retire its oldest edits", detail);
    paint_label(&g_a, CLEAR, &after, 0, &g_label, RMGUI_FIELD_GLYPHS_LAND);
    paint_label(&g_b, CLEAR, &after, 0, NULL, RMGUI_FIELD_GLYPHS_LAND);
    expect(!same(&g_a, &g_b), "a full label record painted nothing", "cap");

    memset(long_text, 'x', sizeof long_text - 1u);
    long_text[sizeof long_text - 1u] = '\0';
    memset(&g_label, 0, sizeof g_label);
    before = label_of(long_text, NULL, 0, INK);
    after = label_of("x", NULL, 0, INK);
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    expect(g_label.count == 0, "a deletion over the ghost cap kept a ghost", "62 bytes");
    before = label_of("one\ntwo", NULL, 0, INK);
    after = label_of("onetwo", NULL, 0, INK);
    g_label.length = before.length;
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    expect(g_label.count == 0, "a deletion of a line break kept a ghost", "newline");

    before = label_of("ab", NULL, 0, INK);
    after = label_of("abc", NULL, 0, INK);
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    before = label_of("wxyz", NULL, 0, INK);
    after = label_of("wxyzv", NULL, 0, INK);
    (void)rmgui_label_glyphs_note(&g_label, &before, &after);
    expect(g_label.count == 1 && g_label.glyph[0].at == 4,
           "an edit kept a record of another text", "stale");

    g_label_twin = g_label;
    before = label_of("wxyzv", NULL, 0, INK);
    after = label_of("wxyzvu", NULL, 0, INK);
    before.text = NULL;
    expect(rmgui_label_glyphs_note(&g_label, &before, &after) == -1 &&
               rmgui_label_glyphs_note(NULL, &after, &after) == -1 &&
               rmgui_label_glyphs_note(&g_label, &after, NULL) == -1,
           "a bad label note was accepted", "NULL");
    before = label_of("wxyzv", NULL, 0, INK);
    after = label_of("wxyzvu", NULL, 1, INK);
    expect(rmgui_label_glyphs_note(&g_label, &before, &after) == -1,
           "a label note with NULL runs was accepted", "runs");
    expect(memcmp(&g_label, &g_label_twin, sizeof g_label) == 0,
           "a refused label note changed the record", "refusals");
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

/* A fixed label scene: a styled, wrapped insertion in each mode at 0, 40,
 * 80 and 160 ms, then the deletion of a styled span 40 ms old. */
static int print_label_digest(void)
{
    static const rmgui_label_run_t R1[] = {{4, {0, 255, 0, 255}}};
    static const rmgui_label_run_t R2[] = {{4, {0, 255, 0, 255}}, {12, {255, 80, 0, 255}},
                                           {9, {90, 160, 255, 255}}};
    static const rmgui_label_run_t R3[] = {{4, {0, 255, 0, 255}}, {6, {255, 80, 0, 255}},
                                           {9, {90, 160, 255, 255}}};
    rmgui_label_text_t t1 = label_of("Ann:", R1, 1, INK);
    rmgui_label_text_t t2 = label_of("Ann: lands in a wrapped label", R2, 3, INK);
    rmgui_label_text_t t3 = label_of("Ann: lands wrapped label", R3, 3, INK);

    fnv = 2166136261u;
    for (int mode = RMGUI_FIELD_GLYPHS_WIPE; mode <= RMGUI_FIELD_GLYPHS_LAND; ++mode) {
        memset(&g_label, 0, sizeof g_label);
        (void)rmgui_label_glyphs_note(&g_label, &t1, &t2);
        for (int age = 0; age <= 160; age += age < 80 ? 40 : 80) {
            paint_label(&g_a, CLEAR, &t2, LABEL_WRAP, &g_label, (rmgui_field_glyphs_mode_t)mode);
            hash_fb(&g_a);
            (void)rmgui_label_glyphs_step(&g_label, age < 80 ? 40 : 80);
        }
    }
    (void)rmgui_label_glyphs_note(&g_label, &t2, &t3);
    (void)rmgui_label_glyphs_step(&g_label, 40);
    paint_label(&g_a, CLEAR, &t3, LABEL_WRAP, &g_label, RMGUI_FIELD_GLYPHS_WIPE);
    hash_fb(&g_a);
    if (failures != 0)
        return 1;
    printf("label_digest=%08lx\n", (unsigned long)fnv);
    return 0;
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
    return print_label_digest();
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
    if (rmgui_fb_alloc(&g_a, W, H) != 0 || rmgui_fb_alloc(&g_b, W, H) != 0 ||
        rmgui_fb_alloc(&g_c, W, H) != 0) {
        printf("FAIL the test framebuffers could not be allocated\n");
        return -1;
    }
    return 0;
}

static void teardown(void)
{
    rmgui_fb_free(&g_a);
    rmgui_fb_free(&g_b);
    rmgui_fb_free(&g_c);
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
    check_one_ghost();
    check_caret_ride();
    check_bounds();
    check_line_break_ghost();
    check_split();
    check_wrapped();
    check_revision_invalidation();
    check_refusals();
    check_label_rest();
    check_label_colors();
    check_label_split();
    check_label_record();
    teardown();
    if (failures != 0)
        return 1;
    printf("field_glyphs: rest identity, wipe, land, ghosts, caret ride, record, bounds, line "
           "break and split contract PASS\n");
    printf("label_glyphs: rest identity, run colours, split and record contract PASS\n");
    return 0;
}
