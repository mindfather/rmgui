/* font.c — the installed face: stb_truetype (compiled here, private to the
 * archive), installation and the per-slot shaping table. */
#include <string.h>

/* Must precede the first stb include (inside font_internal.h): the whole
 * stb implementation below gets internal linkage, so no stbtt_ symbol
 * leaves this unit or the archive. */
#define STBTT_STATIC
#include "font_internal.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

float rmgui__font_face_scale(const rmgui_font_face_t *face, float pixel_height)
{
    return stbtt_ScaleForPixelHeight(&face->font, pixel_height);
}

int rmgui__font_face_kern(const rmgui_font_face_t *face, int glyph,
                          int next_glyph)
{
    return stbtt_GetGlyphKernAdvance(&face->font, glyph, next_glyph);
}

void rmgui__font_face_glyph_box(const rmgui_font_face_t *face, int glyph,
                                float scale, int *x0, int *y0, int *x1,
                                int *y1)
{
    stbtt_GetGlyphBitmapBox(&face->font, glyph, scale, scale, x0, y0, x1, y1);
}

void rmgui__font_face_repertoire_box(const rmgui_font_face_t *face,
                                     float scale, int *x0, int *y0, int *x1,
                                     int *y1)
{
    if (face->box_x1 < face->box_x0) {
        *x0 = *y0 = *x1 = *y1 = 0;
        return;
    }
    *x0 = STBTT_ifloor(face->box_x0 * scale + 0.0f);
    *y0 = STBTT_ifloor(-face->box_y1 * scale + 0.0f);
    *x1 = STBTT_iceil(face->box_x1 * scale + 0.0f);
    *y1 = STBTT_iceil(-face->box_y0 * scale + 0.0f);
}

void rmgui__font_face_render(const rmgui_font_face_t *face,
                             unsigned char *out, int width, int height,
                             int stride, float scale, int glyph)
{
    stbtt_MakeGlyphBitmap(&face->font, out, width, height, stride, scale,
                          scale, glyph);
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

/* Resolves every slot to the glyph it draws (the requested glyph, else the
 * face's U+FFFD, else 0 for the tofu box) and its advance, and records the
 * union of the drawn glyphs' boxes. */
static void face_resolve_slots(rmgui_font_face_t *face)
{
    const stbtt_fontinfo *font = &face->font;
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
        int x0, y0, x1, y1;
        if (glyph == 0 || !stbtt_GetGlyphBox(font, glyph, &x0, &y0, &x1, &y1))
            continue;
        if (face->box_x1 < face->box_x0) {
            face->box_x0 = x0, face->box_y0 = y0;
            face->box_x1 = x1, face->box_y1 = y1;
            continue;
        }
        face->box_x0 = x0 < face->box_x0 ? x0 : face->box_x0;
        face->box_y0 = y0 < face->box_y0 ? y0 : face->box_y0;
        face->box_x1 = x1 > face->box_x1 ? x1 : face->box_x1;
        face->box_y1 = y1 > face->box_y1 ? y1 : face->box_y1;
    }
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

/* Marks the slots whose glyph may kern before another, so shaping queries
 * kerning only where it can be nonzero, and records which ASCII pairs kern
 * by a nonzero amount, so ASCII text queries only those. */
static void face_mark_kerning(rmgui_font_face_t *face)
{
    for (unsigned slot = 0; slot < RMGUI_FONT_SLOTS; ++slot) {
        rmgui_font_slot_t *entry = &face->slots[slot];
        entry->kerns = entry->glyph != 0 &&
                       glyph_may_kern(&face->font, entry->glyph);
    }
    for (unsigned slot = 0; slot < RMGUI_FONT_SLOT_LATIN; ++slot) {
        if (!face->slots[slot].kerns)
            continue;
        for (unsigned next = 0; next < RMGUI_FONT_SLOT_LATIN; ++next)
            if (face->slots[next].glyph != 0 &&
                rmgui__font_face_kern(face, face->slots[slot].glyph,
                                      face->slots[next].glyph) != 0)
                face->ascii_pairs[slot][next >> 5] |= 1u << (next & 31u);
    }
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
    face->font = info;
    stbtt_GetFontVMetrics(&face->font, &face->ascent, &face->descent, NULL);
    face_resolve_slots(face);
    face_mark_kerning(face);
    return 0;
}
