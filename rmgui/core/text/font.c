/* font.c — the installed face: stb_truetype (compiled here, private to the
 * archive), installation and the per-slot shaping table. */
#include <stdlib.h>
#include <string.h>

/* Must precede the first stb include (inside font_internal.h): the whole
 * stb implementation below gets internal linkage, so no stbtt_ symbol
 * leaves this unit or the archive. */
#define STBTT_STATIC
#include "font_internal.h"
#include "font_cache_internal.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

float rmgui__font_face_scale(const rmgui_font_face_t *face, float pixel_height)
{
    if (face->is_provider) {
        int span = face->ascent - face->descent;
        return span > 0 ? pixel_height / (float)span : 0.0f;
    }
    return stbtt_ScaleForPixelHeight(&face->backend.font, pixel_height);
}

int rmgui__font_face_kern(const rmgui_font_face_t *face, int glyph,
                          int next_glyph)
{
    if (face->is_provider) {
        if (face->backend.ext.ops->kern == NULL)
            return 0;
        return face->backend.ext.ops->kern(face->backend.ext.user,
                                           (uint32_t)glyph, (uint32_t)next_glyph);
    }
    return stbtt_GetGlyphKernAdvance(&face->backend.font, glyph, next_glyph);
}

static int scaled_box(int left, int bottom, int right, int top, float scale,
                       int *x0, int *y0, int *x1, int *y1)
{
    float bounds[4] = {left * scale + 0.0f, -top * scale + 0.0f,
                       right * scale + 0.0f, -bottom * scale + 0.0f};
    for (unsigned i = 0; i < 4; ++i)
        if (!((double)bounds[i] >= (double)INT_MIN &&
              (double)bounds[i] <= (double)INT_MAX))
            return 0;
    *x0 = STBTT_ifloor(bounds[0]);
    *y0 = STBTT_ifloor(bounds[1]);
    *x1 = STBTT_iceil(bounds[2]);
    *y1 = STBTT_iceil(bounds[3]);
    return 1;
}

int rmgui__font_face_glyph_box(const rmgui_font_face_t *face, int glyph,
                               float scale, int *x0, int *y0, int *x1,
                               int *y1)
{
    if (face->is_provider) {
        int px = rmgui__font_round_float((float)(face->ascent - face->descent) * scale);
        if (px < 1) px = 1;
        return face->backend.ext.ops->glyph_box(face->backend.ext.user,
                                                (uint32_t)glyph, px, x0, y0, x1, y1);
    }
    int left, bottom, right, top;
    if (!stbtt_GetGlyphBox(&face->backend.font, glyph, &left, &bottom, &right, &top)) {
        *x0 = *y0 = *x1 = *y1 = 0;
        return 1;
    }
    return scaled_box(left, bottom, right, top, scale, x0, y0, x1, y1);
}

int rmgui__font_face_repertoire_box(const rmgui_font_face_t *face,
                                    float scale, int *x0, int *y0, int *x1,
                                    int *y1)
{
    if (face->box_x1 < face->box_x0) {
        *x0 = *y0 = *x1 = *y1 = 0;
        return 1;
    }
    return scaled_box(face->box_x0, face->box_y0, face->box_x1, face->box_y1,
                       scale, x0, y0, x1, y1);
}

int rmgui__font_face_render(const rmgui_font_face_t *face,
                            unsigned char *out, int width, int height,
                            int stride, float scale, int glyph)
{
    if (face->is_provider) {
        int px = rmgui__font_round_float((float)(face->ascent - face->descent) * scale);
        if (px < 1) px = 1;
        return face->backend.ext.ops->render(face->backend.ext.user,
                                             (uint32_t)glyph, px,
                                             out, width, height, stride);
    }
    int x0, y0, x1, y1;
    if (!rmgui__font_face_glyph_box(face, glyph, scale, &x0, &y0, &x1, &y1))
        return 0;
    stbtt_MakeGlyphBitmap(&face->backend.font, out, width, height, stride, scale,
                          scale, glyph);
    return 1;
}

static unsigned slot_codepoint(unsigned slot)
{
    if (slot < RMGUI_FONT_SLOT_LATIN)
        return 0x20u + slot;
    if (slot < RMGUI_FONT_SLOT_DASH)
        return 0x80u + (slot - RMGUI_FONT_SLOT_LATIN);
    if (slot < RMGUI_FONT_SLOT_QUOTE)
        return 0x2010u + (slot - RMGUI_FONT_SLOT_DASH);
    if (slot < RMGUI_FONT_SLOT_BULLET)
        return 0x2018u + (slot - RMGUI_FONT_SLOT_QUOTE);
    if (slot == RMGUI_FONT_SLOT_BULLET)
        return 0x2022u;
    if (slot == RMGUI_FONT_SLOT_ELLIPSIS)
        return 0x2026u;
    return RMGUI_FONT_REPLACEMENT;
}

static int16_t glyph_advance(const stbtt_fontinfo *font, int glyph)
{
    int advance = 0;
    stbtt_GetGlyphHMetrics(font, glyph, &advance, NULL);
    return (int16_t)advance;
}

unsigned rmgui__font_face_token(const rmgui_font_face_t *face,
                                unsigned codepoint)
{
    if (face->is_provider) {
        if (codepoint < 0x20u || codepoint > 0xFFFFu)
            return RMGUI_FONT_SLOT_OTHER;
        return RMGUI_FONT_GLYPH_TOKEN + codepoint;
    }
    int glyph = stbtt_FindGlyphIndex(&face->backend.font, (int)codepoint);
    return glyph ? RMGUI_FONT_GLYPH_TOKEN + (unsigned)glyph :
                   RMGUI_FONT_SLOT_OTHER;
}

int rmgui__font_face_advance(const rmgui_font_face_t *face, unsigned token)
{
    if (face->is_provider) {
        uint32_t cp = (uint32_t)(token - RMGUI_FONT_GLYPH_TOKEN);
        int adv = face->backend.ext.ops->advance(face->backend.ext.user, cp);
        return adv > 0 ? adv : (int)face->tofu_advance;
    }
    return glyph_advance(&face->backend.font, (int)(token - RMGUI_FONT_GLYPH_TOKEN));
}

static void face_include_glyph(rmgui_font_face_t *face, int glyph)
{
    int x0, y0, x1, y1;
    if (glyph == 0 ||
        !stbtt_GetGlyphBox(&face->backend.font, glyph, &x0, &y0, &x1, &y1))
        return;
    if (face->box_x1 < face->box_x0) {
        face->box_x0 = x0, face->box_y0 = y0;
        face->box_x1 = x1, face->box_y1 = y1;
        return;
    }
    face->box_x0 = x0 < face->box_x0 ? x0 : face->box_x0;
    face->box_y0 = y0 < face->box_y0 ? y0 : face->box_y0;
    face->box_x1 = x1 > face->box_x1 ? x1 : face->box_x1;
    face->box_y1 = y1 > face->box_y1 ? y1 : face->box_y1;
}

/* Resolves every slot to the glyph it draws (the requested glyph, else the
 * face's U+FFFD, else 0 for the tofu box) and its advance, and records the
 * union of the drawn glyphs' boxes. */
static void face_resolve_slots(rmgui_font_face_t *face)
{
    const stbtt_fontinfo *font = &face->backend.font;
    int replacement = stbtt_FindGlyphIndex(font, (int)RMGUI_FONT_REPLACEMENT);
    face->tofu_advance =
        glyph_advance(font, stbtt_FindGlyphIndex(font, (int)'?'));
    face->box_x0 = face->box_y0 = 0;
    face->box_x1 = face->box_y1 = -1;
    for (unsigned slot = 0; slot < RMGUI_FONT_SLOTS; ++slot) {
        int glyph = slot == RMGUI_FONT_SLOT_OTHER ? 0 :
            stbtt_FindGlyphIndex(font, (int)slot_codepoint(slot));
        if (glyph == 0)
            glyph = replacement;
        rmgui_font_slot_t *entry = &face->slots[slot];
        entry->glyph = (uint16_t)glyph;
        entry->advance = glyph ? glyph_advance(font, glyph) : face->tofu_advance;
        entry->kerns = 0;
        face_include_glyph(face, glyph);
    }
    static const unsigned ranges[][2] = {
        {0x2190u, 0x21ffu}, {0x2300u, 0x23ffu},
        {0x2600u, 0x27bfu}, {0x2b00u, 0x2bffu},
        {0x1f000u, 0x1faffu}
    };
    for (unsigned r = 0; r < sizeof ranges / sizeof ranges[0]; ++r)
        for (unsigned cp = ranges[r][0]; cp <= ranges[r][1]; ++cp)
            face_include_glyph(face, stbtt_FindGlyphIndex(font, (int)cp));
}

/* 0 only when stbtt_GetGlyphKernAdvance(glyph, any) is 0: the face has
 * neither kerning table, or its GPOS (which stb_truetype then consults
 * alone) covers `glyph` in no pair-adjustment subtable. Walks the GPOS
 * header exactly as stb_truetype's own kerning lookup does. */
static int glyph_may_kern(const stbtt_fontinfo *font, int glyph)
{
    if (!font->gpos)
        return font->kern != 0;
    stbtt_uint8 *gpos = font->data + font->gpos;
    if (ttUSHORT(gpos) != 1 || ttUSHORT(gpos + 2) != 0)
        return 0;
    stbtt_uint8 *lookups = gpos + ttUSHORT(gpos + 8);
    for (int i = 0, count = ttUSHORT(lookups); i < count; ++i) {
        stbtt_uint8 *lookup = lookups + ttUSHORT(lookups + 2 + 2 * i);
        if (ttUSHORT(lookup) != 2)
            continue;
        for (int s = 0, subtables = ttUSHORT(lookup + 4); s < subtables; ++s) {
            stbtt_uint8 *table = lookup + ttUSHORT(lookup + 6 + 2 * s);
            if (stbtt__GetCoverageIndex(table + ttUSHORT(table + 2), glyph) != -1)
                return 1;
        }
    }
    return 0;
}

/* Records which ASCII pairs kern by a nonzero amount, and their amounts in
 * ascii_kern while it has room, so ASCII text queries the face for neither.
 * Slots whose `kerns` is 0 start no kerning pair. */
static void face_rank_kerning(rmgui_font_face_t *face)
{
    unsigned used = 0;
    for (unsigned slot = 0; slot < RMGUI_FONT_SLOT_LATIN; ++slot) {
        uint32_t *row = face->ascii_pairs[slot];
        uint16_t *base = face->ascii_kern_base[slot];
        unsigned start = used, fits = 1;
        for (unsigned next = 0; next < RMGUI_FONT_SLOT_LATIN; ++next) {
            if ((next & 31u) == 0)
                base[next >> 5] = (uint16_t)used;
            int kern = face->slots[slot].kerns && face->slots[next].glyph != 0
                ? rmgui__font_face_kern(face, face->slots[slot].glyph, face->slots[next].glyph)
                : 0;
            if (kern == 0)
                continue;
            row[next >> 5] |= 1u << (next & 31u);
            if (used < RMGUI_FONT_ASCII_KERNS && kern >= INT16_MIN && kern <= INT16_MAX)
                face->ascii_kern[used++] = (int16_t)kern;
            else
                fits = 0;
        }
        if (!fits) {
            used = start;
            for (unsigned word = 0; word < (RMGUI_FONT_SLOT_LATIN + 31u) / 32u; ++word)
                base[word] = RMGUI_FONT_KERN_QUERY;
        }
    }
}

/* Marks the slots whose glyph may kern before another, so shaping queries
 * kerning only where it can be nonzero. */
static void face_mark_kerning(rmgui_font_face_t *face)
{
    for (unsigned slot = 0; slot < RMGUI_FONT_SLOTS; ++slot) {
        rmgui_font_slot_t *entry = &face->slots[slot];
        entry->kerns = entry->glyph != 0 &&
                       glyph_may_kern(&face->backend.font, entry->glyph);
    }
    face_rank_kerning(face);
}

/* The glyph cache's empty state is all-zero, so zero-filling the storage
 * and then writing the face yields a fresh font. */
int rmgui_font_init(rmgui_font_t *font, const unsigned char *ttf,
                    size_t length)
{
    if (font == NULL || ttf == NULL || length == 0 ||
        length > RMGUI_FONT_FACE_MAX_BYTES)
        return -1;
    int offset = stbtt_GetFontOffsetForIndex((unsigned char *)ttf, 0);
    stbtt_fontinfo info;
    if (offset < 0 || !stbtt_InitFont(&info, (unsigned char *)ttf, offset))
        return -1;
    memset(font, 0, sizeof *font);
    rmgui_font_face_t *face = (rmgui_font_face_t *)(void *)font->bytes;
    face->backend.font = info;
    face->is_provider = 0;
    stbtt_GetFontVMetrics(&face->backend.font, &face->ascent, &face->descent, NULL);
    face_resolve_slots(face);
    face_mark_kerning(face);
    return 0;
}

int rmgui_font_init_provider(rmgui_font_t *font,
                             const rmgui_font_provider_t *provider,
                             void *user)
{
    if (font == NULL || provider == NULL || provider->advance == NULL ||
        provider->glyph_box == NULL || provider->render == NULL ||
        provider->ascent <= provider->descent)
        return -1;
    memset(font, 0, sizeof *font);
    rmgui_font_face_t *face = (rmgui_font_face_t *)(void *)font->bytes;
    face->backend.ext.ops = provider;
    face->backend.ext.user = user;
    face->is_provider = 1;
    face->ascent = provider->ascent;
    face->descent = provider->descent;
    int span = face->ascent - face->descent;
    int qadv = provider->advance(user, (uint32_t)'?');
    if (qadv <= 0) qadv = span / 2;
    if (qadv > INT16_MAX) qadv = INT16_MAX;
    face->tofu_advance = (int16_t)qadv;
    face->box_x0 = -(span / 4);
    face->box_x1 = (span * 3) / 2;
    face->box_y0 = face->descent - (span / 5);
    face->box_y1 = face->ascent + (span / 5);
    for (unsigned slot = 0; slot < RMGUI_FONT_SLOTS; ++slot) {
        rmgui_font_slot_t *entry = &face->slots[slot];
        if (slot == RMGUI_FONT_SLOT_OTHER) {
            entry->glyph = 0;
            entry->advance = face->tofu_advance;
            entry->kerns = 0;
            continue;
        }
        unsigned cp = slot_codepoint(slot);
        int adv = provider->advance(user, cp);
        if (adv <= 0) adv = qadv;
        if (adv > INT16_MAX) adv = INT16_MAX;
        entry->glyph = (uint16_t)cp;
        entry->advance = (int16_t)adv;
        entry->kerns = provider->kern != NULL ? 1u : 0u;
    }
    face_rank_kerning(face);
    return 0;
}

void rmgui_font_set_images(rmgui_font_t *font, rmgui_font_image_fn image, void *user)
{
    font_state_t *state;
    if (font == NULL)
        return;
    state = (font_state_t *)(void *)font->bytes;
    state->image = image;
    state->image_user = user;
}

int rmgui_font_covers(const rmgui_font_t *font, uint32_t cp, int font_px)
{
    const font_state_t *state;
    if (!font || font_px < 1 || cp > 0x10ffffu ||
        (cp >= 0xd800u && cp <= 0xdfffu)) return 0;
    state = (const font_state_t *)(const void *)font->bytes;
    if (!rmgui__font_has_face(&state->face)) return 0;
    if (cp == 9 || cp == 10 || cp == 13 || cp == 0x200du ||
        cp == 0x200eu || cp == 0x200fu || cp == 0x61cu ||
        cp == 0x85u || cp == 0x2029u || (cp >= 0x1cu && cp <= 0x1eu) ||
        (cp >= 0xfe00u && cp <= 0xfe0fu) || (cp >= 0xe0100u && cp <= 0xe01efu) ||
        (cp >= 0x202au && cp <= 0x202eu) || (cp >= 0x2066u && cp <= 0x2069u)) return 1;
    if (cp > 127 && state->image && state->image(state->image_user, cp, font_px)) return 1;
    if (state->face.is_provider) {
        return cp >= 0x20u && cp <= 0xFFFFu &&
               state->face.backend.ext.ops->advance(state->face.backend.ext.user, cp) > 0;
    }
    return stbtt_FindGlyphIndex(&state->face.backend.font, (int)cp) != 0;
}

uint64_t rmgui_font_dropped_glyphs(const rmgui_font_t *font)
{
    if (font == NULL)
        return 0;
    return ((const font_state_t *)(const void *)font->bytes)->cache.dropped;
}

void rmgui_font_fini(rmgui_font_t *font)
{
    if (font == NULL)
        return;
    glyph_cache_t *cache = &((font_state_t *)(void *)font->bytes)->cache;
    if (cache->glyphs != NULL)
        for (int i = 0; i < GLYPHS_MAX; ++i)
            free(cache->glyphs[i].standalone);
    free(cache->glyphs);
    for (int i = 0; i < cache->page_count; ++i)
        free(cache->pages[i]);
    memset(font, 0, sizeof *font);
}
