#include "text_shape.h"
#include <limits.h>
#include <stdint.h>

static int valid_text(const rmgui_text_shaped_t *t)
{
    return t && t->text && t->lines && t->line_count && t->font_px > 0 &&
        t->font_px <= INT_MAX - 2 && (!t->glyph_count || t->glyphs);
}
static size_t group_end(const rmgui_text_shaped_t *t, size_t i)
{
    size_t j = i + 1;
    while (j < t->glyph_count && t->glyphs[j].line == t->glyphs[i].line &&
        t->glyphs[j].glyph.cluster == t->glyphs[i].glyph.cluster) ++j;
    return j;
}
static int right_edge(const rmgui_text_shaped_t *t, size_t j)
{
    const rmgui_text_glyph_t *g = &t->glyphs[j - 1];
    return g->x + g->glyph.advance_x;
}
static void edge(const rmgui_text_glyph_t *g, int right, size_t *offset,
    rmgui_text_affinity_t *affinity)
{
    int end = right != (int)(g->level & 1u);
    *offset = end ? g->glyph.end : g->glyph.cluster;
    *affinity = end ? RMGUI_TEXT_AFFINITY_BEFORE : RMGUI_TEXT_AFFINITY_AFTER;
}
int rmgui_text_caret(const rmgui_text_shaped_t *t, size_t offset,
    rmgui_text_affinity_t affinity, int *x, int *y)
{
    int found = 0, result_x = 0, result_y = 0;
    if (!valid_text(t) || !x || !y || offset > t->length ||
        (affinity != RMGUI_TEXT_AFFINITY_AFTER && affinity != RMGUI_TEXT_AFFINITY_BEFORE)) return -1;
    for (size_t i = 0; i < t->glyph_count;) {
        const rmgui_text_glyph_t *g = &t->glyphs[i];
        size_t j = group_end(t, i);
        if (offset >= g->glyph.cluster && offset <= g->glyph.end) {
            int end = offset == g->glyph.end ||
                (offset > g->glyph.cluster && affinity == RMGUI_TEXT_AFFINITY_BEFORE);
            result_x = end != (int)(g->level & 1u) ? right_edge(t, j) : g->x;
            result_y = g->y;
            found = 1;
            if ((affinity == RMGUI_TEXT_AFFINITY_AFTER && offset < g->glyph.end) ||
                (affinity == RMGUI_TEXT_AFFINITY_BEFORE && offset > g->glyph.cluster)) break;
        }
        i = j;
    }
    if (!found) {
        for (size_t i = 0; i < t->line_count; ++i) {
            const rmgui_text_shaped_line_t *line = &t->lines[i];
            if (offset >= line->start && offset <= line->next) {
                result_x = offset == line->start ? 0 : line->width;
                result_y = line->y;
                if (offset < line->next || i + 1 == t->line_count) break;
            }
        }
    }
    *x = result_x; *y = result_y;
    return 0;
}
int rmgui_text_hit(const rmgui_text_shaped_t *t, int x, int y,
    size_t *offset, rmgui_text_affinity_t *affinity)
{
    size_t line = 0, best_offset;
    rmgui_text_affinity_t best_affinity = RMGUI_TEXT_AFFINITY_AFTER;
    int64_t best = INT64_MAX;
    if (!valid_text(t) || !offset || !affinity) return -1;
    for (size_t i = 1; i < t->line_count; ++i)
        if (y >= t->lines[i].y) line = i;
    best_offset = t->lines[line].start;
    int best_contains = 0;
    for (size_t i = t->lines[line].first; i < t->lines[line].first + t->lines[line].count;) {
        size_t j = group_end(t, i);
        int contains = x > t->glyphs[i].x && x < right_edge(t, j);
        for (int right = 0; right <= 1; ++right) {
            int64_t distance = (int64_t)x - (right ? right_edge(t, j) : t->glyphs[i].x);
            if (distance < 0) distance = -distance;
            if (distance < best || (distance == best && contains && !best_contains)) {
                best = distance; best_contains = contains;
                edge(&t->glyphs[i], right, &best_offset, &best_affinity);
            }
        }
        i = j;
    }
    *offset = best_offset; *affinity = best_affinity;
    return 0;
}
static size_t next_boundary(const char *text, size_t length, size_t at)
{
    const unsigned char *s = (const unsigned char *)text + at;
    size_t need, span = 1;
    unsigned lo = 128, hi = 191;
    if (at == length) return at;
    if (s[0] >= 194 && s[0] <= 223) need = 2;
    else if (s[0] >= 224 && s[0] <= 239) {
        need = 3;
        if (s[0] == 224) lo = 160;
        if (s[0] == 237) hi = 159;
    } else if (s[0] >= 240 && s[0] <= 244) {
        need = 4;
        if (s[0] == 240) lo = 144;
        if (s[0] == 244) hi = 143;
    } else return at + 1;
    while (span < need && span < length - at &&
        s[span] >= (span == 1 ? lo : 128) && s[span] <= (span == 1 ? hi : 191)) ++span;
    return at + span;
}
int rmgui_text_move(const rmgui_text_shaped_t *t, size_t offset,
    rmgui_text_affinity_t affinity, int direction, rmgui_text_caret_policy_t policy,
    size_t *out_offset, rmgui_text_affinity_t *out_affinity)
{
    int x, y, rtl = 0;
    size_t best_offset = offset;
    rmgui_text_affinity_t best_affinity = affinity;
    int64_t best = INT64_MAX;
    if (!out_offset || !out_affinity || (direction != -1 && direction != 1) ||
        policy < RMGUI_TEXT_CARET_AUTO || policy > RMGUI_TEXT_CARET_VISUAL ||
        rmgui_text_caret(t, offset, affinity, &x, &y) != 0) return -1;
    for (size_t i = 0; i < t->glyph_count; ++i) {
        const rmgui_text_glyph_t *g = &t->glyphs[i];
        if ((offset >= g->glyph.cluster && offset < g->glyph.end && affinity == RMGUI_TEXT_AFFINITY_AFTER) ||
            (offset > g->glyph.cluster && offset <= g->glyph.end && affinity == RMGUI_TEXT_AFFINITY_BEFORE)) {
            rtl = g->level & 1u; break;
        }
    }
    if (policy == RMGUI_TEXT_CARET_LOGICAL || (policy == RMGUI_TEXT_CARET_AUTO && !rtl)) {
        size_t at = 0, previous = 0;
        while (at < offset) { previous = at; at = next_boundary(t->text, t->length, at); }
        best_offset = direction < 0 ? previous : next_boundary(t->text, t->length, at);
        for (size_t i = 0; i < t->glyph_count; ++i) {
            const rmgui_shaped_glyph_t *g = &t->glyphs[i].glyph;
            if (best_offset > g->cluster && best_offset < g->end)
                best_offset = direction < 0 ? g->cluster : g->end;
        }
        if (best_offset != offset)
            best_affinity = direction < 0 ? RMGUI_TEXT_AFFINITY_AFTER : RMGUI_TEXT_AFFINITY_BEFORE;
    } else {
        for (size_t i = 0; i < t->glyph_count;) {
            size_t j = group_end(t, i);
            const rmgui_text_glyph_t *g = &t->glyphs[i];
            for (int right = 0; right <= 1; ++right) {
                int ex = right ? right_edge(t, j) : g->x;
                int64_t delta = ((int64_t)g->y - y) * ((int64_t)INT_MAX + 1) + ex - x;
                if (direction < 0) delta = -delta;
                if (delta > 0 && delta < best) {
                    best = delta; edge(g, right, &best_offset, &best_affinity);
                }
            }
            i = j;
        }
        for (size_t i = 0; i < t->line_count; ++i) {
            const rmgui_text_shaped_line_t *line = &t->lines[i];
            if (line->count != 0) continue;
            int64_t delta = ((int64_t)line->y - y) * ((int64_t)INT_MAX + 1) - x;
            if (direction < 0) delta = -delta;
            if (delta > 0 && delta < best) {
                best = delta; best_offset = line->start;
                best_affinity = RMGUI_TEXT_AFFINITY_AFTER;
            }
        }
    }
    *out_offset = best_offset; *out_affinity = best_affinity;
    return 0;
}
static size_t selection_pass(const rmgui_text_shaped_t *t, size_t start, size_t end,
    rmgui_rect_t *rects)
{
    size_t count = 0;
    rmgui_rect_t pending = {0, 0, 0, 0};
    for (size_t i = 0; i < t->glyph_count;) {
        const rmgui_text_glyph_t *g = &t->glyphs[i];
        size_t j = group_end(t, i);
        int selected = g->glyph.cluster < end && g->glyph.end > start;
        if (selected) {
            int right = right_edge(t, j);
            if (pending.w && pending.y == g->y && pending.x + pending.w == g->x)
                pending.w = right - pending.x;
            else {
                if (pending.w) { if (rects) rects[count] = pending; ++count; }
                pending = (rmgui_rect_t){g->x, g->y, right - g->x, t->font_px + 2};
            }
        } else if (pending.w) {
            if (rects) rects[count] = pending;
            ++count; pending.w = 0;
        }
        i = j;
    }
    if (pending.w) { if (rects) rects[count] = pending; ++count; }
    return count;
}
int rmgui_text_selection(const rmgui_text_shaped_t *t, size_t start, size_t end,
    rmgui_rect_t *rects, size_t capacity, size_t *count)
{
    size_t n;
    if (!valid_text(t) || !count || start > end || end > t->length) return -1;
    n = start == end ? 0 : selection_pass(t, start, end, NULL);
    if (rects && capacity < n) return -1;
    if (rects && n) selection_pass(t, start, end, rects);
    *count = n;
    return 0;
}
