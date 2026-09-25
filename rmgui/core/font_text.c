/* font_text.c — line metrics. Decoding and shaping are the inline cursor
 * in font_internal.h. */
#include "font_internal.h"

int rmgui_font_line_height(int pixel_size)
{
    if (!rmgui__font_valid_size(pixel_size))
        return 0;
    return pixel_size > INT_MAX - 2 ? INT_MAX : pixel_size + 2;
}

int rmgui__font_tofu_advance(int pixel_size)
{
    float scale = rmgui__font_face_scale((float)pixel_size);
    int advance =
        rmgui__font_round_float((float)rmgui__font_face.tofu_advance * scale);
    return advance > 0 ? advance : 1;
}
