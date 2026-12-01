/* Glyph motion records and row painting, shared by fields and labels. */
#include "glyph_motion_internal.h"

#include <string.h>

#include "target_font.h"

/* A forward walk over an ink's runs: bytes before `end` belong to the run
 * at `run` (run_count: past the runs, where end is UINT64_MAX). */
typedef struct {
    const rmgui__glyphs_ink_t *ink;
    uint32_t run;
    uint64_t end;
} ink_walk_t;

static void walk_start(ink_walk_t *w, const rmgui__glyphs_ink_t *ink, uint32_t at)
{
    w->ink = ink;
    w->run = 0;
    w->end = 0;
    if (ink->bytes != NULL) {
        w->end = (uint64_t)at + 1u;
        return;
    }
    while (w->run < ink->run_count && (w->end += ink->runs[w->run].length) <= at) ++w->run;
    if (w->run == ink->run_count) w->end = UINT64_MAX;
}

static void walk_next(ink_walk_t *w)
{
    const rmgui__glyphs_ink_t *ink = w->ink;

    if (ink->bytes != NULL) {
        ++w->end;
        return;
    }
    do ++w->run;
    while (w->run < ink->run_count && ink->runs[w->run].length == 0);
    w->end = w->run < ink->run_count ? w->end + ink->runs[w->run].length : UINT64_MAX;
}

static rmgui_color_t walk_color(const ink_walk_t *w)
{
    const rmgui__glyphs_ink_t *ink = w->ink;

    if (ink->bytes != NULL) return ink->bytes[w->end - 1u];
    return w->run < ink->run_count ? ink->runs[w->run].color : ink->color;
}

static void glyph_remove(const rmgui__glyphs_store_t *s, unsigned i)
{
    size_t after = *s->count - i - 1u;

    memmove(&s->glyph[i], &s->glyph[i + 1], after * sizeof s->glyph[0]);
    if (s->ghost_color != NULL)
        memmove(&s->ghost_color[i], &s->ghost_color[i + 1], after * sizeof s->ghost_color[0]);
    --*s->count;
}

/* Append `glyph`, retiring the oldest edit first when the record is full.
 * A ghost takes its byte colours from `ink` starting at `from`, when given. */
static void glyph_append(const rmgui__glyphs_store_t *s, const rmgui_field_glyph_t *glyph,
                         const rmgui__glyphs_ink_t *ink, uint32_t from)
{
    unsigned at;

    if (*s->count == RMGUI_FIELD_GLYPHS_CAP) {
        unsigned i, oldest = 0;
        for (i = 1; i < *s->count; ++i)
            if (s->glyph[i].age_ms > s->glyph[oldest].age_ms) oldest = i;
        glyph_remove(s, oldest);
    }
    at = *s->count;
    s->glyph[at] = *glyph;
    if (s->ghost_color != NULL) {
        memset(s->ghost_color[at], 0, sizeof s->ghost_color[at]);
        if (ink != NULL) {
            ink_walk_t w;
            walk_start(&w, ink, from);
            for (unsigned i = 0; i < glyph->ghost_length; ++i) {
                while (w.end <= from + i) walk_next(&w);
                s->ghost_color[at][i] = walk_color(&w);
            }
        }
    }
    ++*s->count;
}

/* Spans after the edit move with it; a span the edit reaches into is
 * retired. The removed bytes become the record's only ghost, retiring any
 * earlier one; when they leave none, an earlier ghost at `at` moves past
 * the inserted bytes. Removed bytes holding a '\n' leave no ghost: the
 * font would draw the line break as a glyph. */
int rmgui__glyphs_note(const rmgui__glyphs_store_t *s, uint32_t at, uint32_t removed,
                        const char *gone, const rmgui__glyphs_ink_t *gone_ink, uint32_t inserted)
{
    int ghost = removed > 0 && removed <= RMGUI_FIELD_GLYPHS_GHOST_CAP &&
                memchr(gone, '\n', removed) == NULL;
    rmgui_field_glyph_t glyph;
    unsigned i = 0;

    while (i < *s->count) {
        rmgui_field_glyph_t *r = &s->glyph[i];
        if (r->ghost_length > 0) {
            if (ghost || (r->at > at && r->at < at + removed)) {
                glyph_remove(s, i);
                continue;
            }
            if (r->at == at)
                r->at = at + inserted;
            else if (r->at > at)
                r->at = r->at - removed + inserted;
        } else if (r->at + r->length > at) {
            if (r->at < at + removed) {
                glyph_remove(s, i);
                continue;
            }
            r->at = r->at - removed + inserted;
        }
        ++i;
    }
    if (ghost) {
        memset(&glyph, 0, sizeof glyph);
        glyph.at = at + inserted;
        glyph.ghost_length = (uint8_t)removed;
        memcpy(glyph.ghost, gone, removed);
        glyph_append(s, &glyph, gone_ink, at);
    }
    if (inserted > 0) {
        memset(&glyph, 0, sizeof glyph);
        glyph.at = at;
        glyph.length = inserted;
        glyph_append(s, &glyph, NULL, 0);
    }
    return ghost;
}

/* Age every slot by `dt_ms`, retiring insertions at
 * RMGUI_FIELD_GLYPHS_DURATION_MS and deletions at RMGUI_FIELD_GLYPHS_ERASE_MS.
 * Returns 1 when the record changed. */
int rmgui__glyphs_age(const rmgui__glyphs_store_t *s, uint32_t dt_ms)
{
    unsigned i = 0;

    if (*s->count == 0 || dt_ms == 0) return 0;
    while (i < *s->count) {
        rmgui_field_glyph_t *r = &s->glyph[i];
        uint32_t life = r->ghost_length > 0 ? RMGUI_FIELD_GLYPHS_ERASE_MS
                                            : RMGUI_FIELD_GLYPHS_DURATION_MS;
        if (dt_ms >= life - r->age_ms) {
            glyph_remove(s, i);
            continue;
        }
        r->age_ms = (uint16_t)(r->age_ms + dt_ms);
        ++i;
    }
    return 1;
}

/* Glyph motion geometry, in Q16 fixed point (Q16 is 1). */
#define Q16 65536
/* Size a landing glyph starts at over its own, in percent. */
#define LAND_GROW_PCT 50
/* Breakpoints of one row: its two ends and two per recorded edit. */
#define ROW_POINTS (2 * RMGUI_FIELD_GLYPHS_CAP + 2)

_Static_assert(RMGUI_FIELD_GLYPHS_WIPE_MS <= RMGUI_FIELD_GLYPHS_DURATION_MS &&
                   RMGUI_FIELD_GLYPHS_LAND_MS <= RMGUI_FIELD_GLYPHS_DURATION_MS &&
                   RMGUI_FIELD_GLYPHS_ERASE_MS <= RMGUI_FIELD_GLYPHS_DURATION_MS &&
                   RMGUI_FIELD_GLYPHS_DURATION_MS <= UINT16_MAX,
               "an insertion is recorded until every mode has settled it; ages fit uint16_t");

/* Ease-out quad of an edit's age over `duration_ms`: 0 at the edit, Q16
 * from the duration on. */
static int32_t glyph_progress(uint16_t age_ms, int duration_ms)
{
    int64_t left;

    if (age_ms >= duration_ms) return Q16;
    left = Q16 - (int64_t)age_ms * Q16 / duration_ms;
    return (int32_t)(Q16 - ((left * left) >> 16));
}

/* Width a deleted span still occupies: its glyphs' width shrinking to 0. */
int rmgui__glyphs_gap(const rmgui_font_t *font, int font_px, const rmgui_field_glyph_t *glyph)
{
    int64_t width = rmgui_font_measure(font, glyph->ghost, glyph->ghost_length, font_px);
    return (int)((width * (Q16 - glyph_progress(glyph->age_ms, RMGUI_FIELD_GLYPHS_ERASE_MS)) +
                  Q16 / 2) >> 16);
}

static int same_color(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

/* Draw text[from, to) with its pen starting at (x, y): each longest span of
 * one colour of `ink` at x plus the width of the bytes before it. With
 * fade_den > 0 every colour's alpha is scaled by fade_num / fade_den
 * (rounded) and a span whose alpha scales to 0 is skipped. */
static void draw_inked(rmgui_target_t *fb, rmgui_font_t *font, rmgui_rect_t clip, int x, int y,
                       const char *text, uint32_t from, uint32_t to, int font_px,
                       const rmgui__glyphs_ink_t *ink, int64_t fade_num, int64_t fade_den)
{
    ink_walk_t w;
    uint32_t at = from;

    walk_start(&w, ink, from);
    while (at < to) {
        rmgui_color_t color = walk_color(&w);
        uint32_t end;
        while (w.end < to) {
            ink_walk_t next = w;
            walk_next(&next);
            if (!same_color(walk_color(&next), color)) break;
            w = next;
        }
        end = w.end < to ? (uint32_t)w.end : to;
        if (fade_den > 0) color.a = (uint8_t)((color.a * fade_num + fade_den / 2) / fade_den);
        if (fade_den <= 0 || color.a > 0)
            rmgui_font_draw_to(font, fb, clip,
                            at == from ? x : x + rmgui_font_measure(font, text + from, at - from,
                                                                     font_px),
                            y, text + at, end - at, font_px, color);
        at = end;
        walk_next(&w);
    }
}

void rmgui__glyphs_paint_text(const rmgui__glyphs_paint_t *p, uint32_t start, uint32_t end,
                               int x, int y)
{
    draw_inked(p->fb, p->font, p->clip, x, y, p->text, start, end, p->font_px, &p->ink, 0, 0);
}

/* WIPE's reveal of text[from, to), `width` wide at (x, y): an edge
 * `feather` px wide (half the font size) sweeps from x to x + width +
 * feather. Each column is drawn at the ink's alpha scaled by how far the
 * sweep has passed its centre, over `feather` px: nothing before the edge
 * reaches it, the ink's own alpha once the edge has passed it. */
static void paint_wipe(rmgui_target_t *fb, rmgui_font_t *font, const rmgui__glyphs_ink_t *ink,
                       rmgui_rect_t clip, int x, int y, int width, const char *text, uint32_t from,
                       uint32_t to, int font_px, uint16_t age_ms)
{
    int64_t feather = font_px / 2 > 1 ? font_px / 2 : 1;
    int64_t front = (width + feather) * (int64_t)glyph_progress(age_ms, RMGUI_FIELD_GLYPHS_WIPE_MS);
    int64_t lead = front - feather * Q16 - Q16 / 2;
    int solid = lead < 0 ? 0 : (int)(lead / Q16) + 1;
    int column;

    if (solid > width) solid = width;
    if (solid > 0) {
        rmgui_rect_t shown = {x, clip.y, solid, clip.h};
        draw_inked(fb, font, rmgui_rect_intersect(shown, clip), x, y, text, from, to, font_px, ink,
                   0, 0);
    }
    for (column = solid; column < width; ++column) {
        int64_t passed = front - ((int64_t)column * Q16 + Q16 / 2);
        rmgui_rect_t shown = {x + column, clip.y, 1, clip.h};
        if (passed <= 0) break;
        draw_inked(fb, font, rmgui_rect_intersect(shown, clip), x, y, text, from, to, font_px, ink,
                   passed, feather * Q16);
    }
}

/* Inserted bytes text[from, to), `width` wide at (x, y), at the stage of
 * an edit `age_ms` old: WIPE fades them in behind an edge moving right,
 * LAND draws them larger about their own centre. */
static void paint_insertion(rmgui_target_t *fb, rmgui_font_t *font, const rmgui__glyphs_ink_t *ink,
                            rmgui_rect_t clip, int x, int y, int width, const char *text,
                            uint32_t from, uint32_t to, int font_px, uint16_t age_ms,
                            rmgui_field_glyphs_mode_t mode)
{
    if (mode == RMGUI_FIELD_GLYPHS_WIPE) {
        paint_wipe(fb, font, ink, clip, x, y, width, text, from, to, font_px, age_ms);
    } else {
        int32_t progress = glyph_progress(age_ms, RMGUI_FIELD_GLYPHS_LAND_MS);
        int big = font_px + (int)(((int64_t)font_px * LAND_GROW_PCT * (Q16 - progress) / 100 +
                                   Q16 / 2) >> 16);
        int big_w = rmgui_font_measure(font, text + from, to - from, big);
        int lift = (rmgui_font_line_height(big) - rmgui_font_line_height(font_px)) / 2;
        draw_inked(fb, font, clip, x + (width - big_w) / 2, y - lift, text, from, to, big, ink, 0,
                   0);
    }
}

/* Sort the row's breakpoints and drop duplicates; returns how many remain. */
static unsigned sort_points(uint32_t *point, unsigned n)
{
    unsigned i, j, kept = 0;

    for (i = 1; i < n; ++i)
        for (j = i; j > 0 && point[j - 1] > point[j]; --j) {
            uint32_t swap = point[j];
            point[j] = point[j - 1];
            point[j - 1] = swap;
        }
    for (i = 0; i < n; ++i)
        if (kept == 0 || point[kept - 1] != point[i]) point[kept++] = point[i];
    return kept;
}

_Static_assert(RMGUI_FIELD_GLYPHS_CAP <= 32, "a row's ghosts fit one uint32_t mask");

/* Split the row at every edit boundary. Each ghost opens a gap of its
 * current width at its byte (or at the end of the row's ink if past it)
 * and draws its deleted glyphs inside that gap only. */
int rmgui__glyphs_paint_row(const rmgui__glyphs_paint_t *p, uint32_t start, uint32_t end,
                             uint32_t ghosts, int x, int y, int *shift_out)
{
    rmgui_text_prefix_cursor_t cursor;
    uint32_t point[ROW_POINTS];
    int x_of[ROW_POINTS];
    int shift = 0, height;
    unsigned n = 0, k, i;

    point[n++] = start;
    point[n++] = end;
    for (i = 0; i < p->count; ++i) {
        const rmgui_field_glyph_t *r = &p->glyph[i];
        if ((ghosts >> i) & 1u) {
            point[n++] = r->at < end ? r->at : end;
        } else if (r->length > 0 && r->at < end && r->at + r->length > start) {
            point[n++] = r->at > start ? r->at : start;
            point[n++] = r->at + r->length < end ? r->at + r->length : end;
        }
    }
    n = sort_points(point, n);
    memset(&cursor, 0, sizeof cursor);
    x_of[0] = 0;
    for (k = 1; k < n; ++k)
        if (rmgui_font_measure_prefix(p->font, p->text, p->length, start, point[k], p->font_px,
                                       cursor.bytes, &x_of[k], &height) != 0)
            return -1;
    for (k = 0; k < n; ++k) {
        for (i = 0; i < p->count; ++i) {
            const rmgui_field_glyph_t *r = &p->glyph[i];
            rmgui__glyphs_ink_t ink = {NULL, 0, p->ghost_color != NULL ? p->ghost_color[i] : NULL,
                                       p->ink.color};
            int at_x = x + x_of[k] + shift, gap;
            rmgui_rect_t inside;
            if (!((ghosts >> i) & 1u) || (r->at < end ? r->at : end) != point[k]) continue;
            gap = rmgui__glyphs_gap(p->font, p->font_px, r);
            inside = rmgui_rect_intersect((rmgui_rect_t){at_x, p->clip.y, gap, p->clip.h}, p->clip);
            draw_inked(p->fb, p->font, inside, at_x, y, r->ghost, 0, r->ghost_length, p->font_px,
                       &ink, 0, 0);
            shift += gap;
        }
        if (k + 1 == n) break;
        for (i = 0; i < p->count; ++i)
            if (p->glyph[i].length > 0 && p->glyph[i].at <= point[k] &&
                point[k + 1] <= p->glyph[i].at + p->glyph[i].length)
                break;
        if (i < p->count)
            paint_insertion(p->fb, p->font, &p->ink, p->clip, x + x_of[k] + shift, y,
                            x_of[k + 1] - x_of[k], p->text, point[k], point[k + 1], p->font_px,
                            p->glyph[i].age_ms, p->mode);
        else
            rmgui__glyphs_paint_text(p, point[k], point[k + 1], x + x_of[k] + shift, y);
    }
    if (shift_out != NULL) *shift_out = shift;
    return 0;
}
