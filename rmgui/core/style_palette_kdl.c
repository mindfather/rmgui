/* Optional KDL adapter; palette data itself never depends on a codec. */
#include "style_kdl.h"
#include "style_internal.h"

int rmgui_style_palette_decode_kdl(const char *text, size_t length, size_t max_bytes,
                    rmgui_style_palette_t *out, char *error, size_t error_cap)
{
    return rmgui__style_palette_parse(text, length, max_bytes, out, error, error_cap);
}

size_t rmgui_style_palette_encode_kdl(const rmgui_style_palette_t *palette,
                    char *out, size_t capacity)
{
    return rmgui__style_palette_write(palette, out, capacity);
}
