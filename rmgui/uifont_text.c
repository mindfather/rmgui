/* uifont_text.c — uifont family text primitives (#782).
 *
 * Responsibility: the face-metric and repertoire policy shared by every
 * measurement and painting entry point — final-pixel size policy, line
 * height, scale rounding, the fixed repertoire/fallback order, strict UTF-8
 * decoding into (codepoint, span) and per-codepoint advances with kerning.
 * Stateless helpers only: all mutable state stays in the shared family state
 * (uifont.c) accessed through uifont_internal.h. */
#include "uifont_internal.h"

#include <limits.h>

int uifont_line_height(int pixel_size)
{
    if (!uifont_valid_size(pixel_size))
        return 0;
    return pixel_size > INT_MAX - 2 ? INT_MAX : pixel_size + 2;
}

float uifont_scale(int final_pixel_size)
{
    return stbtt_ScaleForPixelHeight(&g_uifont.font,
                                     (float)final_pixel_size);
}

int uifont_round_float(float value)
{
    double widened = (double)value;
    if (widened >= (double)INT_MAX)
        return INT_MAX;
    if (widened <= (double)INT_MIN)
        return INT_MIN;
    return widened >= 0.0 ? (int)(widened + 0.5) :
                            (int)(widened - 0.5);
}
int uifont_scaled_pixel_size(int pixel_size, double scale)
{
    double scaled;

    if (!uifont_valid_size(pixel_size))
        return 0;
    if (!(scale > 0.0) || scale > (double)INT_MAX) {
        uifont_diagnostic("invalid text scale", pixel_size);
        return 0;
    }
    if (scale == 1.0)
        return pixel_size;
    scaled = (double)pixel_size * scale;
    if (scaled > (double)INT_MAX - 0.5) {
        uifont_diagnostic("scaled text size overflows", pixel_size);
        return 0;
    }
    if (scaled < 1.0)
        return 1;
    return (int)(scaled + 0.5);
}

int uifont_repertoire_contains(unsigned int codepoint)
{
    return (codepoint >= UIFONT_ASCII_FIRST &&
            codepoint <= UIFONT_ASCII_LAST) ||
           (codepoint >= UIFONT_LATIN1_FIRST &&
            codepoint <= UIFONT_LATIN1_LAST) ||
           (codepoint >= UIFONT_LATIN_EXT_A_FIRST &&
            codepoint <= UIFONT_LATIN_EXT_A_LAST) ||
           codepoint == 0x2022u ||
           codepoint == UIFONT_REPLACEMENT;
}

unsigned int uifont_face_codepoint(unsigned int codepoint)
{
    if (uifont_repertoire_contains(codepoint) &&
        stbtt_FindGlyphIndex(&g_uifont.font, (int)codepoint) != 0)
        return codepoint;

    /* Bundled-face fallback order is deliberately fixed: the requested
     * glyph, then U+FFFD, then the rasterizer's deterministic tofu box.
     * mononoki currently has no U+FFFD, but keeping the middle step here
     * makes a future bundled-face update obey the same policy. */
    if (codepoint != UIFONT_REPLACEMENT &&
        stbtt_FindGlyphIndex(&g_uifont.font, (int)UIFONT_REPLACEMENT) != 0)
        return UIFONT_REPLACEMENT;
    return 0;
}

uifont_decoded_t uifont_decode(const unsigned char *text, size_t len)
{
    uifont_decoded_t decoded = {UIFONT_REPLACEMENT, 1};
    unsigned int lead = text[0];
    unsigned int codepoint = 0;
    size_t need = 0;
    unsigned int first_min = 0x80u;
    unsigned int first_max = 0xbfu;

    if (lead <= 0x7fu) {
        decoded.codepoint = lead;
        return decoded;
    }
    if (lead >= 0xc2u && lead <= 0xdfu) {
        codepoint = lead & 0x1fu;
        need = 2;
    } else if (lead >= 0xe0u && lead <= 0xefu) {
        codepoint = lead & 0x0fu;
        need = 3;
        if (lead == 0xe0u)
            first_min = 0xa0u;
        else if (lead == 0xedu)
            first_max = 0x9fu;
    } else if (lead >= 0xf0u && lead <= 0xf4u) {
        codepoint = lead & 0x07u;
        need = 4;
        if (lead == 0xf0u)
            first_min = 0x90u;
        else if (lead == 0xf4u)
            first_max = 0x8fu;
    } else {
        return decoded;
    }

    if (len < 2 || text[1] < first_min || text[1] > first_max)
        return decoded;
    codepoint = (codepoint << 6) | (text[1] & 0x3fu);
    decoded.span = 2;
    if (need == 2) {
        decoded.codepoint = codepoint;
        return decoded;
    }
    if (len < 3 || text[2] < 0x80u || text[2] > 0xbfu)
        return decoded;
    codepoint = (codepoint << 6) | (text[2] & 0x3fu);
    decoded.span = 3;
    if (need == 3) {
        decoded.codepoint = codepoint;
        return decoded;
    }
    if (len < 4 || text[3] < 0x80u || text[3] > 0xbfu)
        return decoded;
    decoded.codepoint = (codepoint << 6) | (text[3] & 0x3fu);
    decoded.span = 4;
    return decoded;
}

int uifont_face_advance(unsigned int face_codepoint, int size)
{
    int advance_units = 0;
    int left_bearing = 0;
    if (face_codepoint == 0)
        face_codepoint = (unsigned int)'?';
    stbtt_GetCodepointHMetrics(&g_uifont.font, (int)face_codepoint,
                               &advance_units, &left_bearing);
    (void)left_bearing;
    int advance = uifont_round_float((float)advance_units * uifont_scale(size));
    return advance > 0 ? advance : 1;
}

int uifont_codepoint_advance(unsigned int codepoint, int size)
{
    if (!uifont_valid_size(size) || !uifont_ready())
        return 0;
    return uifont_face_advance(uifont_face_codepoint(codepoint), size);
}

int uifont_pair_advance(unsigned int codepoint,
                        unsigned int next_codepoint, int has_next,
                        int size)
{
    unsigned int face_codepoint = uifont_face_codepoint(codepoint);
    unsigned int face_next = has_next ?
                             uifont_face_codepoint(next_codepoint) : 0;
    unsigned int metrics_codepoint =
        face_codepoint == 0 ? (unsigned int)'?' : face_codepoint;
    int advance_units = 0;
    int left_bearing = 0;
    stbtt_GetCodepointHMetrics(&g_uifont.font, (int)metrics_codepoint,
                               &advance_units, &left_bearing);
    (void)left_bearing;
    if (face_codepoint != 0 && face_next != 0)
        advance_units +=
            stbtt_GetCodepointKernAdvance(&g_uifont.font,
                                          (int)face_codepoint,
                                          (int)face_next);
    int advance = uifont_round_float((float)advance_units * uifont_scale(size));
    return advance > 0 ? advance : 1;
}

int uifont_advance_at(const unsigned char *bytes, size_t len,
                      uifont_decoded_t current, int pixel_size)
{
    size_t remaining = len - current.span;
    if (remaining == 0)
        return uifont_pair_advance(current.codepoint, 0, 0, pixel_size);
    uifont_decoded_t next = uifont_decode(bytes + current.span, remaining);
    return uifont_pair_advance(current.codepoint, next.codepoint, 1,
                               pixel_size);
}
