#include "shaper.h"
#include "font_internal.h"
#include "bidi.h"
#include <string.h>

static int valid_run(const rmgui_shaper_run_t *run)
{
    return run && run->text && run->font && run->font_px > 0 &&
        (run->direction == RMGUI_SHAPER_LTR || run->direction == RMGUI_SHAPER_RTL) &&
        rmgui__font_has_face(rmgui__font_face(run->font));
}
static uint32_t codepoint(const char *text, size_t length)
{
    const unsigned char *s = (const unsigned char *)text;
    uint32_t cp;
    size_t n;
    if (!length) return 0xfffd;
    if (s[0] < 128) return s[0];
    if (s[0] >= 0xc2 && s[0] <= 0xdf) { cp = s[0] & 31u; n = 2; }
    else if (s[0] >= 0xe0 && s[0] <= 0xef) { cp = s[0] & 15u; n = 3; }
    else if (s[0] >= 0xf0 && s[0] <= 0xf4) { cp = s[0] & 7u; n = 4; }
    else return 0xfffd;
    if (length != n) return 0xfffd;
    for (size_t i = 1; i < n; ++i) cp = cp * 64u + (s[i] & 63u);
    return cp;
}
static unsigned token_for(const rmgui_font_face_t *face, uint32_t cp)
{
    if ((cp >= 0xfe00u && cp <= 0xfe0fu) || (cp >= 0xe0100u && cp <= 0xe01efu))
        return RMGUI_FONT_ZERO_TOKEN;
    unsigned token = rmgui__font_slot(cp);
    if ((token >= RMGUI_FONT_SLOTS && token != RMGUI_FONT_ZERO_TOKEN) ||
        token == RMGUI_FONT_SLOT_OTHER)
        token = rmgui__font_face_token(face, cp);
    return token;
}
int rmgui_shaper_simple(void *user, const rmgui_shaper_run_t *run,
    rmgui_shaped_glyph_t *output, size_t capacity, size_t *count)
{
    rmgui_font_shaper_t cursor;
    rmgui_font_step_t step;
    size_t needed = 0;
    const rmgui_font_face_t *face;
    (void)user;
    if (!count || !valid_run(run)) return -1;
    face = rmgui__font_face(run->font);
    rmgui__font_shaper_init(&cursor, face, run->text, 0, run->length,
        rmgui__font_face_scale(face, (float)run->font_px));
    while (rmgui__font_shaper_step(&cursor, &step)) ++needed;
    if (output && capacity < needed) return -1;
    if (output) {
        size_t i = 0;
        rmgui__font_shaper_init(&cursor, face, run->text, 0, run->length,
            rmgui__font_face_scale(face, (float)run->font_px));
        while (rmgui__font_shaper_step(&cursor, &step)) {
            uint32_t cp = codepoint(run->text + step.offset, step.next - step.offset);
            if (run->direction == RMGUI_SHAPER_RTL) cp = rmgui_bidi_mirror(cp);
            unsigned token = token_for(face, cp);
            int next = -1;
            if (step.next < run->length) {
                uint8_t span;
                (void)rmgui__font_decode((const unsigned char *)run->text + step.next,
                    run->length - step.next, &span);
                uint32_t next_cp = codepoint(run->text + step.next, span);
                if (run->direction == RMGUI_SHAPER_RTL) next_cp = rmgui_bidi_mirror(next_cp);
                next = (int)token_for(face, next_cp);
            }
            step.slot = token;
            step.advance = rmgui__font_shaper_advance_uncached(&cursor, token, next);
            unsigned glyph = step.slot == RMGUI_FONT_ZERO_TOKEN ? 0 :
                step.slot >= RMGUI_FONT_GLYPH_TOKEN ? step.slot - RMGUI_FONT_GLYPH_TOKEN :
                (unsigned)face->slots[step.slot].glyph;
            output[i++] = (rmgui_shaped_glyph_t){glyph, cp,
                step.offset, step.next, step.advance, 0, 0, 0};
        }
    }
    *count = needed;
    return 0;
}
static int boundary(const rmgui_shaper_run_t *run, size_t at, size_t *offset)
{
    if (at > run->length) return 0;
    while (*offset < at) {
        uint8_t span;
        (void)rmgui__font_decode((const unsigned char *)run->text + *offset,
            run->length - *offset, &span);
        *offset += span;
    }
    return *offset == at;
}
int rmgui_shaper_shape(const rmgui_shaper_t *shaper,
    const rmgui_shaper_run_t *run, rmgui_shaped_glyph_t *output, size_t capacity,
    rmgui_shaped_glyph_t *scratch, size_t scratch_capacity, size_t *count)
{
    rmgui_shaper_fn fn = shaper && shaper->shape ? shaper->shape : rmgui_shaper_simple;
    void *user = shaper ? shaper->user : NULL;
    size_t n = 0, actual = 0, cluster_cursor = 0, end_cursor = 0;
    if (!count || !valid_run(run) || fn(user, run, NULL, 0, &n) != 0) return -1;
    if (!output) { *count = n; return 0; }
    if (capacity < n || scratch_capacity < n || (n && (!scratch || scratch == output))) return -1;
    if (fn(user, run, scratch, scratch_capacity, &actual) != 0 || actual != n) return -1;
    for (size_t i = 0; i < n; ++i) {
        const rmgui_shaped_glyph_t *g = &scratch[i];
        if (g->glyph >= (uint32_t)rmgui__font_face(run->font)->font.numGlyphs ||
            g->codepoint > 0x10ffffu || (g->codepoint >= 0xd800u && g->codepoint <= 0xdfffu) ||
            g->advance_x < 0 || g->advance_y < 0 || g->cluster >= g->end ||
            !boundary(run, g->cluster, &cluster_cursor) || !boundary(run, g->end, &end_cursor) ||
            (i && (g->cluster < scratch[i - 1].cluster ||
             (g->cluster == scratch[i - 1].cluster && g->end != scratch[i - 1].end) ||
             (g->cluster != scratch[i - 1].cluster && g->cluster < scratch[i - 1].end)))) return -1;
    }
    if (n) memcpy(output, scratch, n * sizeof *output);
    *count = n;
    return 0;
}
