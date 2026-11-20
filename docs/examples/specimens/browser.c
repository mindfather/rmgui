#include "paint.h"

static rmgui_font_t fonts[SPECIMEN_FACE_COUNT];
static rmgui_style_snapshot_t theme;
static uint8_t pixels[SPECIMEN_WIDTH * SPECIMEN_LARGE * 4];

/* Install a face once. Its bytes must outlive the module. Returns 0 or -1. */
int specimen_web_font(unsigned face, const unsigned char *bytes, size_t len)
{
    if (face >= SPECIMEN_FACE_COUNT)
        return -1;
    return rmgui_font_init(&fonts[face], bytes, len);
}

/* Paint using the installed faces. Returns RGBA8 pixels valid until the next
 * paint, or NULL on failure or if the canvas dimensions do not match. */
const uint8_t *specimen_web_paint(enum specimen_id id, int width, int height)
{
    static int theme_ready;
    if (!theme_ready) {
        if (specimen_theme_init(&theme) != 0)
            return NULL;
        theme_ready = 1;
    }
    rmgui_fb_t fb = {.pixels = pixels};
    if (specimen_paint(id, &fb, &theme, fonts) != 0 ||
        width != fb.width || height != fb.height)
        return NULL;
    return pixels;
}
