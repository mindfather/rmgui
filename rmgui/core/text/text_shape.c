#include "text_shape_internal.h"
#include "fallback_internal.h"
#include "text.h"
#include <limits.h>
#include <string.h>

static uint32_t decode(const unsigned char *s, size_t length, size_t *span)
{
    uint32_t cp;
    size_t n;
    unsigned lo = 128, hi = 191;
    *span = 1;
    if (s[0] < 128) return s[0];
    if (s[0] >= 194 && s[0] <= 223) { cp = s[0] & 31u; n = 2; }
    else if (s[0] >= 224 && s[0] <= 239) {
        cp = s[0] & 15u; n = 3;
        if (s[0] == 224) lo = 160;
        if (s[0] == 237) hi = 159;
    } else if (s[0] >= 240 && s[0] <= 244) {
        cp = s[0] & 7u; n = 4;
        if (s[0] == 240) lo = 144;
        if (s[0] == 244) hi = 143;
    } else return 0xfffd;
    for (size_t i = 1; i < n; ++i) {
        if (i >= length || s[i] < (i == 1 ? lo : 128) || s[i] > (i == 1 ? hi : 191)) return 0xfffd;
        cp = cp * 64u + (s[i] & 63u);
        *span = i + 1;
    }
    return cp;
}
static int combining(uint32_t cp)
{
    return (cp >= 0x300 && cp <= 0x36f) || (cp >= 0x590 && cp <= 0x5bd) ||
        cp == 0x5bf || (cp >= 0x5c1 && cp <= 0x5c2) ||
        (cp >= 0x610 && cp <= 0x61a) || (cp >= 0x64b && cp <= 0x65f) ||
        (cp >= 0xfe00 && cp <= 0xfe0f) || (cp >= 0xe0100 && cp <= 0xe01ef) ||
        (cp >= 0x1f3fb && cp <= 0x1f3ff) || cp == 0x200d;
}
static int paragraph_break(uint32_t cp)
{
    return cp == 10 || cp == 13 || (cp >= 0x1c && cp <= 0x1e) ||
        cp == 0x85 || cp == 0x2029;
}
static int invisible(uint32_t cp)
{
    return (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069) ||
        cp == 0x200e || cp == 0x200f || cp == 0x61c || paragraph_break(cp);
}
static size_t index_at(const rmgui_text_shape_storage_t *s, size_t n, size_t byte)
{
    size_t lo = 0, hi = n;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (s->offsets[mid] < byte) lo = mid + 1; else hi = mid;
    }
    return lo;
}
typedef struct {
    const char *text;
    size_t count;
    int px;
    const rmgui_text_options_t *options;
    rmgui__text_style_at_fn style_at;
    const void *style_user;
    size_t used, line;
    int y;
} shape_context_t;

static void reverse_glyphs(rmgui_text_glyph_t *glyphs, size_t first, size_t last)
{
    while (first < last && first < --last) {
        rmgui_text_glyph_t temporary = glyphs[first];
        glyphs[first++] = glyphs[last];
        glyphs[last] = temporary;
    }
}
/* L2 reverses cluster groups, preserving glyph order within each cluster. */
static int shape_line(shape_context_t *c, size_t begin, size_t end, int commit, int *width)
{
    rmgui_text_shape_storage_t *s = c->options->storage;
    size_t first = index_at(s, c->count, begin), last = index_at(s, c->count, end);
    size_t used = 0;
    int64_t total = 0;
    uint8_t base = 0;
    if (first < last) base = s->bidi[first].level & 1u;
    /* The resolved paragraph level is saved in link only after resolution. */
    if (first < c->count) base = (uint8_t)s->bidi[first].link;
    if (rmgui_bidi_reorder(s->bidi + first, s->levels + first, last - first,
        base, s->visual, s->capacity) != 0) return -1;
    for (size_t i = first; i < last;) {
        if (invisible(s->codepoints[i])) { ++i; continue; }
        size_t j = i + 1, n;
        const rmgui_font_t *font = s->fonts[i];
        rmgui__text_run_style_t style = c->style_at ? c->style_at(c->style_user, s->offsets[i]) :
            (rmgui__text_run_style_t){font, end, c->px, 0};
        if (style.inline_width) {
            if (!s->glyph_capacity) return -1;
            s->shaped[0] = (rmgui_shaped_glyph_t){.advance_x = style.inline_width,
                .end = s->offsets[j] - s->offsets[i]};
            n = 1;
        } else {
            while (j < last && s->offsets[j] < style.end && s->fonts[j] == font &&
                s->bidi[j].line_level == s->bidi[i].line_level && !invisible(s->codepoints[j])) ++j;
            rmgui_shaper_run_t run = {c->text + s->offsets[i], s->offsets[j] - s->offsets[i],
                font, style.px, c->options->script,
                (s->bidi[i].line_level & 1u) ? RMGUI_SHAPER_RTL : RMGUI_SHAPER_LTR, c->options->language};
            if (rmgui_shaper_shape(c->options->shaper, &run, s->shaped, s->glyph_capacity,
                s->scratch, s->glyph_capacity, &n) != 0) return -1;
        }
        if (n > s->glyph_capacity - used ||
            (commit && n > s->glyph_capacity - c->used - used)) return -1;
        for (size_t k = 0; k < n; ++k) {
            rmgui_shaped_glyph_t g = s->shaped[k];
            g.cluster += s->offsets[i]; g.end += s->offsets[i];
            total += g.advance_x;
            if (total > INT_MAX) return -1;
            if (commit) {
                s->glyphs[c->used + used + k] = (rmgui_text_glyph_t){g, font, 0, c->y, c->line, s->bidi[i].line_level};
            }
        }
        used += n;
        i = j;
    }
    if (commit) {
        rmgui_text_glyph_t *glyphs = s->glyphs + c->used;
        unsigned maximum = 0;
        for (size_t k = 0; k < used; ++k)
            if (glyphs[k].level > maximum) maximum = glyphs[k].level;
        for (unsigned level = maximum; level > 0; --level) {
            size_t k = 0;
            while (k < used) {
                while (k < used && glyphs[k].level < level) ++k;
                size_t start = k;
                while (k < used && glyphs[k].level >= level) ++k;
                reverse_glyphs(glyphs, start, k);
                while (start < k) {
                    size_t end_group = start + 1;
                    while (end_group < k && glyphs[end_group].glyph.cluster ==
                        glyphs[start].glyph.cluster) ++end_group;
                    reverse_glyphs(glyphs, start, end_group);
                    start = end_group;
                }
            }
        }
        int x = 0;
        for (size_t k = 0; k < used; ++k) {
            s->glyphs[c->used + k].x = x;
            x += s->glyphs[c->used + k].glyph.advance_x;
        }
        c->used += used;
    }
    *width = (int)total;
    return 0;
}
static int prefix_measure(const void *ud, const char *text, size_t length,
    size_t start, size_t end, int px, void *cursor, int *width, int *height)
{
    shape_context_t *c = (shape_context_t *)ud;
    (void)text; (void)length; (void)px; (void)cursor;
    if (shape_line(c, start, end, 0, width) != 0) return -1;
    *height = rmgui_font_line_height(c->px);
    return 0;
}
static int styled_fonts(const rmgui_text_options_t *options, rmgui__text_style_at_fn style_at,
    const void *user, size_t clusters)
{
    rmgui_text_shape_storage_t *s = options->storage;
    const rmgui_fallback_request_t *fallback = options->fallback;
    const rmgui_font_t *previous = NULL;
    rmgui__text_run_style_t style = {0};
    if (fallback) {
        if (fallback->font_count && !fallback->fonts) return -1;
        for (size_t i = 0; i < fallback->font_count; ++i)
            if (!fallback->fonts[i]) return -1;
    }
    for (size_t i = 0; i < clusters; ++i) {
        size_t start = s->clusters[i], end = s->clusters[i + 1];
        if (s->offsets[start] >= style.end) {
            style = style_at(user, s->offsets[start]);
            previous = fallback ? fallback->preferred_font : NULL;
        }
        const rmgui_font_t *font = style.font;
        if (fallback && !style.inline_width && !invisible(s->codepoints[start]) &&
            !rmgui__fallback_covers(font, s->codepoints + start, end - start, style.px)) {
            font = rmgui__fallback_choose(fallback, previous,
                s->codepoints + start, end - start, style.px);
            if (!font) return -1;
        }
        for (size_t j = start; j < end; ++j) s->fonts[j] = font;
        previous = font;
    }
    return 0;
}

int rmgui__text_shape_styled(const rmgui_font_t *font, const char *text, size_t length,
    int font_px, int max_w, const rmgui_text_options_t *options,
    rmgui__text_style_at_fn style_at, const void *style_user, rmgui_text_shaped_t *out)
{
    rmgui_text_shape_storage_t *s;
    size_t n = 0, clusters = 0, runs = 0, at = 0;
    size_t style_end = 0;
    int widest = 0, line_height;
    if (!font || !text || !options || !(s = options->storage) || !out || font_px < 1 ||
        font_px > INT_MAX - 2 || max_w < 0 || !s->offsets || !s->clusters ||
        !s->codepoints || !s->levels || !s->bidi || !s->visual || !s->fonts ||
        !s->runs || !s->shaped || !s->scratch || !s->glyphs || !s->lines ||
        s->capacity == SIZE_MAX || s->glyph_capacity > SIZE_MAX / sizeof *s->glyphs ||
        s->line_capacity > SIZE_MAX / sizeof *s->lines) return -1;
    while (at < length) {
        size_t span;
        int starts_style = style_at && at == style_end;
        if (starts_style) {
            rmgui__text_run_style_t style = style_at(style_user, at);
            if (style.end <= at || style.px < 1 || style.px > INT_MAX - 2) return -1;
            style_end = style.end;
        }
        if (n == s->capacity) return -1;
        s->offsets[n] = at;
        s->codepoints[n] = decode((const unsigned char *)text + at, length - at, &span);
        if (!n || starts_style || (!combining(s->codepoints[n]) && s->codepoints[n - 1] != 0x200d))
            s->clusters[clusters++] = n;
        ++n; at += span;
    }
    s->offsets[n] = length; s->clusters[clusters] = n;
    for (size_t first = 0; first < n;) {
        size_t last = first;
        uint8_t base;
        while (last < n && !paragraph_break(s->codepoints[last])) ++last;
        if (last < n) ++last;
        if (rmgui_bidi_resolve(s->codepoints + first, last - first, options->paragraph,
            s->bidi + first, s->capacity - first, s->levels + first,
            s->capacity - first, &base) != 0) return -1;
        /* link is no longer needed after resolution, and stores paragraph base. */
        for (size_t i = first; i < last; ++i) s->bidi[i].link = base;
        first = last;
    }
    /* Coverage follows L4 glyph selection, not the unmirrored source scalar. */
    for (size_t i = 0; i < n; ++i)
        if (s->levels[i] & 1u) s->codepoints[i] = rmgui_bidi_mirror(s->codepoints[i]);
    if (style_at) {
        if (styled_fonts(options, style_at, style_user, clusters) != 0) return -1;
    } else if (options->fallback) {
        if (rmgui_fallback_resolve(options->fallback, s->codepoints, n, s->clusters,
            clusters, font_px, s->fonts, s->capacity, s->runs, s->capacity, &runs) != 0) return -1;
    } else for (size_t i = 0; i < n; ++i) s->fonts[i] = font;
    shape_context_t c = {.text = text, .count = n, .px = font_px, .options = options,
        .style_at = style_at, .style_user = style_user};
    line_height = font_px + 2;
    at = 0;
    do {
        rmgui_text_line_t line;
        size_t first_glyph = c.used;
        size_t paragraph_end = index_at(s, n, at);
        while (paragraph_end < n && !paragraph_break(s->codepoints[paragraph_end])) ++paragraph_end;
        int width;
        if (c.line == s->line_capacity ||
            rmgui_text_flow_line_prefix(text, s->offsets[paragraph_end], at, font_px, max_w, NULL,
                prefix_measure, &c, NULL, 0, &line) != 0 ||
            shape_line(&c, at, line.end, 1, &width) != 0) return -1;
        if (line.next == s->offsets[paragraph_end] && paragraph_end < n) {
            size_t next = paragraph_end + 1;
            if (s->codepoints[paragraph_end] == 13 && next < n && s->codepoints[next] == 10) ++next;
            line.next = s->offsets[next];
        }
        s->lines[c.line] = (rmgui_text_shaped_line_t){at, line.end, line.next,
            first_glyph, c.used - first_glyph, width, c.y};
        if (width > widest) widest = width;
        ++c.line;
        if (c.y > INT_MAX - line_height) return -1;
        c.y += line_height;
        if (line.next == length && (style_at || !n || !paragraph_break(s->codepoints[n - 1]) || at == length)) break;
        if (line.next <= at && at < length) return -1;
        at = line.next;
    } while (at <= length);
    *out = (rmgui_text_shaped_t){text, length, s->glyphs, c.used, s->lines,
        c.line, widest, c.y, font_px};
    return 0;
}

int rmgui_text_shape(const rmgui_font_t *font, const char *text, size_t length,
    int font_px, int max_w, const rmgui_text_options_t *options, rmgui_text_shaped_t *out)
{
    return rmgui__text_shape_styled(font, text, length, font_px, max_w, options, NULL, NULL, out);
}
