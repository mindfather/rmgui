/* uifont_text.c — uifont family text primitives (#782).
 *
 * Responsibility: the face-metric and repertoire policy shared by every
 * measurement and painting entry point — final-pixel size policy, line
 * height, scale rounding, the fixed repertoire/fallback order, strict UTF-8
 * decoding into (codepoint, span) and per-codepoint advances with kerning.
 * Stateless helpers only: all mutable state stays in the shared family state
 * (uifont.c) accessed through uifont_internal.h. */
#include "font_internal.h"

#include <limits.h>

int rmgui_font_line_height(int pixel_size)
{
    if (!rmgui__font_valid_size(pixel_size))
        return 0;
    return pixel_size > INT_MAX - 2 ? INT_MAX : pixel_size + 2;
}

float rmgui__font_scale(int final_pixel_size)
{
    return rmgui__font_face_scale((float)final_pixel_size);
}

int rmgui__font_round_float(float value)
{
    double widened = (double)value;
    if (widened >= (double)INT_MAX)
        return INT_MAX;
    if (widened <= (double)INT_MIN)
        return INT_MIN;
    return widened >= 0.0 ? (int)(widened + 0.5) :
                            (int)(widened - 0.5);
}
int rmgui__font_scaled_px(int pixel_size, double scale)
{
    double scaled;

    if (!rmgui__font_valid_size(pixel_size))
        return 0;
    if (!(scale > 0.0) || scale > (double)INT_MAX) {
        rmgui__font_diagnostic("invalid text scale", pixel_size);
        return 0;
    }
    if (scale == 1.0)
        return pixel_size;
    scaled = (double)pixel_size * scale;
    if (scaled > (double)INT_MAX - 0.5) {
        rmgui__font_diagnostic("scaled text size overflows", pixel_size);
        return 0;
    }
    if (scaled < 1.0)
        return 1;
    return (int)(scaled + 0.5);
}

int rmgui__font_repertoire_contains(unsigned int codepoint)
{
    return (codepoint >= RMGUI_FONT_ASCII_FIRST &&
            codepoint <= RMGUI_FONT_ASCII_LAST) ||
           (codepoint >= RMGUI_FONT_LATIN1_FIRST &&
            codepoint <= RMGUI_FONT_LATIN1_LAST) ||
           (codepoint >= RMGUI_FONT_LATIN_EXT_A_FIRST &&
            codepoint <= RMGUI_FONT_LATIN_EXT_A_LAST) ||
           codepoint == 0x2022u ||
           codepoint == RMGUI_FONT_REPLACEMENT;
}

unsigned int rmgui__font_face_codepoint(unsigned int codepoint)
{
    if (rmgui__font_repertoire_contains(codepoint) &&
        rmgui__font_face_glyph_index((int)codepoint) != 0)
        return codepoint;

    /* Bundled-face fallback order is deliberately fixed: the requested
     * glyph, then U+FFFD, then the rasterizer's deterministic tofu box.
     * mononoki currently has no U+FFFD, but keeping the middle step here
     * makes a future bundled-face update obey the same policy. */
    if (codepoint != RMGUI_FONT_REPLACEMENT &&
        rmgui__font_face_glyph_index((int)RMGUI_FONT_REPLACEMENT) != 0)
        return RMGUI_FONT_REPLACEMENT;
    return 0;
}

rmgui_font_decoded_t rmgui__font_decode(const unsigned char *text, size_t len)
{
    rmgui_font_decoded_t decoded = {RMGUI_FONT_REPLACEMENT, 1};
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

int rmgui__font_face_advance(unsigned int face_codepoint, int size)
{
    int advance_units = 0;
    int left_bearing = 0;
    if (face_codepoint == 0)
        face_codepoint = (unsigned int)'?';
    rmgui__font_face_hmetrics((int)face_codepoint, &advance_units, &left_bearing);
    (void)left_bearing;
    int advance = rmgui__font_round_float((float)advance_units * rmgui__font_scale(size));
    return advance > 0 ? advance : 1;
}

int rmgui__font_codepoint_advance(unsigned int codepoint, int size)
{
    if (!rmgui__font_valid_size(size) || !rmgui_font_is_ready())
        return 0;
    return rmgui__font_face_advance(rmgui__font_face_codepoint(codepoint), size);
}

int rmgui__font_pair_advance(unsigned int codepoint,
                        unsigned int next_codepoint, int has_next,
                        int size)
{
    unsigned int face_codepoint = rmgui__font_face_codepoint(codepoint);
    unsigned int face_next = has_next ?
                             rmgui__font_face_codepoint(next_codepoint) : 0;
    unsigned int metrics_codepoint =
        face_codepoint == 0 ? (unsigned int)'?' : face_codepoint;
    int advance_units = 0;
    int left_bearing = 0;
    rmgui__font_face_hmetrics((int)metrics_codepoint, &advance_units,
                         &left_bearing);
    (void)left_bearing;
    if (face_codepoint != 0 && face_next != 0)
        advance_units +=
            rmgui__font_face_kern_advance((int)face_codepoint, (int)face_next);
    int advance = rmgui__font_round_float((float)advance_units * rmgui__font_scale(size));
    return advance > 0 ? advance : 1;
}

int rmgui__font_advance_at(const unsigned char *bytes, size_t len,
                      rmgui_font_decoded_t current, int pixel_size)
{
    size_t remaining = len - current.span;
    if (remaining == 0)
        return rmgui__font_pair_advance(current.codepoint, 0, 0, pixel_size);
    rmgui_font_decoded_t next = rmgui__font_decode(bytes + current.span, remaining);
    return rmgui__font_pair_advance(current.codepoint, next.codepoint, 1,
                               pixel_size);
}
