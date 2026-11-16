/*
 * A consumer that ships its own stb_image implementation (every format,
 * default switches, external linkage) and also uses the library's PNG
 * decoder. The archive's copy of stb_image must be private: if librmgui.a
 * exported any stbi_ symbol this program would fail to link with duplicate
 * definitions (or silently bind one copy for both). Both copies must then
 * work side by side on the same bytes, and stay different copies: the
 * consumer's decodes a PPM, the archive's PNG-only decoder refuses it.
 *
 * usage: stb_image_provider
 */
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include "rmgui/rmgui.h"

#include <stdio.h>
#include <string.h>

/* A 2x2 RGBA PNG, alpha 0, 85, 170, 255, colours not scaled by alpha. */
static const uint8_t png_2x2[] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d,
    0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02,
    0x08, 0x06, 0x00, 0x00, 0x00, 0x72, 0xb6, 0x0d, 0x24, 0x00, 0x00, 0x00,
    0x19, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x63, 0x38, 0x91, 0x62, 0xc4,
    0x00, 0xc4, 0xa1, 0x8c, 0x5c, 0x1f, 0x9a, 0x56, 0x7d, 0x15, 0x6c, 0x08,
    0x05, 0x00, 0x3d, 0x7b, 0x07, 0x14, 0x1b, 0xdd, 0xcb, 0x60, 0x00, 0x00,
    0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
};

static const uint8_t rgba_2x2[] = {
    0xc8, 0x64, 0x32, 0x00, 0xc8, 0x64, 0x32, 0x55, 0x0a, 0xf0, 0x82, 0xaa,
    0xff, 0x01, 0x02, 0xff,
};

/* P6 2x1: red, blue. */
static const unsigned char ppm_2x1[] = {
    'P', '6', '\n', '2', ' ', '1', '\n', '2', '5', '5', '\n',
    255, 0, 0, 0, 0, 255};

int main(void)
{
    int width = 0, height = 0, channels = 0;
    unsigned char *own = stbi_load_from_memory(png_2x2, (int)sizeof png_2x2,
                                               &width, &height, &channels, 4);
    if (own == NULL || width != 2 || height != 2 ||
        memcmp(own, rgba_2x2, sizeof rgba_2x2) != 0) {
        printf("FAIL the consumer's own stb_image did not decode the PNG\n");
        return 1;
    }
    stbi_image_free(own);

    rmgui_fb_t fb = {0, 0, NULL};
    if (rmgui_image_decode_png(&fb, png_2x2, sizeof png_2x2, NULL) != 0 ||
        fb.width != 2 || fb.height != 2 ||
        memcmp(fb.pixels, rgba_2x2, sizeof rgba_2x2) != 0) {
        printf("FAIL rmgui_image_decode_png did not decode the PNG beside "
               "the consumer's stb_image\n");
        return 1;
    }
    rmgui_fb_free(&fb);

    own = stbi_load_from_memory(ppm_2x1, (int)sizeof ppm_2x1, &width, &height,
                                &channels, 4);
    if (own == NULL || width != 2 || height != 1 || own[0] != 255 ||
        own[2] != 0 || own[4] != 0 || own[6] != 255) {
        printf("FAIL the consumer's own stb_image did not decode the PPM\n");
        return 1;
    }
    stbi_image_free(own);
    if (rmgui_image_decode_png(&fb, ppm_2x1, sizeof ppm_2x1, NULL) != -1 ||
        fb.pixels != NULL) {
        printf("FAIL rmgui_image_decode_png accepted a PPM\n");
        return 1;
    }
    printf("stb_image_provider: consumer stb_image (all formats) and "
           "rmgui_image_decode_png (PNG only) coexist in one link PASS\n");
    return 0;
}
