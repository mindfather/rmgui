/* font_text.c — line metrics. Decoding and shaping are the inline cursor
 * in font_internal.h. */
#include "font_internal.h"

int rmgui_font_line_height(int font_px)
{
    if (font_px < 1)
        return 0;
    return font_px > INT_MAX - 2 ? INT_MAX : font_px + 2;
}

int rmgui__font_tofu_advance(const rmgui_font_face_t *face, int font_px)
{
    float scale = rmgui__font_face_scale(face, (float)font_px);
    int advance =
        rmgui__font_round_float((float)face->tofu_advance * scale);
    return advance > 0 ? advance : 1;
}
