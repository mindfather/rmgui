#include "shaper.h"
#include "font_cache_internal.h"
#include "bidi.h"
#include <string.h>

static int valid_run(const rmgui_shaper_run_t *run)
{
    return run && run->text && run->font && run->font_px > 0 &&
        (run->direction == RMGUI_SHAPER_LTR || run->direction == RMGUI_SHAPER_RTL) &&
        rmgui__font_has_face(rmgui__font_face(run->font));
}

static uint32_t decode_scalar(const unsigned char *bytes, size_t length, uint8_t *span)
{
    uint32_t lead = bytes[0];
    if (lead < 128) { *span = 1; return lead; }
    /* The font decoder owns malformed UTF-8 span handling. Assemble the
     * scalar only when that span contains a complete sequence. */
    (void)rmgui__font_decode(bytes, length, span);
    if (*span == 2 && lead < 0xe0u) lead &= 0x1fu;
    else if (*span == 3 && lead < 0xf0u) lead &= 0x0fu;
    else if (*span == 4) lead &= 0x07u;
    else return RMGUI_FONT_REPLACEMENT;
    for (uint8_t j = 1; j < *span; ++j)
        lead = (lead << 6) | (bytes[j] & 0x3fu);
    return lead;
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
    (void)user;
    if (!count || !valid_run(run)) return -1;
    const unsigned char *bytes = (const unsigned char *)run->text;
    const size_t length = run->length;
    size_t needed = 0;
    if (!output || capacity < length) {
        for (size_t at = 0; at < length; ++needed) {
            uint8_t span;
            if (bytes[at] < 128) span = 1;
            else (void)rmgui__font_decode(bytes + at, length - at, &span);
            at += span;
        }
        if (!output) { *count = needed; return 0; }
        if (capacity < needed) return -1;
    }
    if (!length) { *count = 0; return 0; }

    /* Advance depends on the next token. Carry that token into the next
     * iteration instead of decoding and looking it up again. */
    const rmgui_font_face_t *face = rmgui__font_face(run->font);
    const int rtl = run->direction == RMGUI_SHAPER_RTL;
    rmgui_font_shaper_t cursor;
    rmgui__font_shaper_init(&cursor, face, run->text, 0, length,
        rmgui__font_face_scale(face, (float)run->font_px));
    cursor.advances = rmgui__font_advances(run->font, run->font_px);
    uint8_t span;
    uint32_t cp = decode_scalar(bytes, length, &span);
    if (rtl) cp = rmgui_bidi_mirror(cp);
    unsigned token = token_for(face, cp);
    size_t i = 0;
    for (size_t at = 0, end = span;;) {
        int next = -1;
        uint32_t next_cp = 0;
        if (end < length) {
            next_cp = decode_scalar(bytes + end, length - end, &span);
            if (rtl) next_cp = rmgui_bidi_mirror(next_cp);
            next = (int)token_for(face, next_cp);
        }
        unsigned glyph = token == RMGUI_FONT_ZERO_TOKEN ? 0 :
            token >= RMGUI_FONT_GLYPH_TOKEN ? token - RMGUI_FONT_GLYPH_TOKEN :
            (unsigned)face->slots[token].glyph;
        int advance = rmgui__font_shaper_advance_uncached(&cursor, token, next);
        output[i++] = (rmgui_shaped_glyph_t){glyph, cp, at, end, advance, 0, 0, 0};
        if (end == length) break;
        at = end;
        end += span;
        cp = next_cp;
        token = (unsigned)next;
    }
    *count = i;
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
        if (g->glyph >= rmgui__font_glyph_limit(rmgui__font_face(run->font)) ||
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
