/*
 * A consumer that ships its own stb_truetype implementation and also uses
 * the library's font service. The archive's copy of stb_truetype must be
 * private: if librmgui.a exported any stbtt_ symbol this program would fail
 * to link with duplicate definitions (or silently bind one copy for both).
 * Both copies must then work side by side on the same font bytes.
 *
 * usage: stb_provider <font.ttf>
 */
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#include "rmgui/rmgui.h"

#include <stdio.h>
#include <stdlib.h>

static unsigned char *load(const char *path, size_t *length)
{
    FILE *fp = fopen(path, "rb");
    unsigned char *data;
    long end;
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) != 0 || (end = ftell(fp)) <= 0 ||
        fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)end);
    if (data == NULL || fread(data, 1, (size_t)end, fp) != (size_t)end) {
        free(data);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *length = (size_t)end;
    return data;
}

int main(int argc, char **argv)
{
    stbtt_fontinfo own;
    size_t length = 0;
    unsigned char *bytes;
    int offset, own_advance = 0, own_bearing = 0, measured;

    if (argc != 2) {
        printf("usage: stb_provider <font.ttf>\n");
        return 2;
    }
    /* Borrowed by uifont for the process lifetime; never freed. */
    bytes = load(argv[1], &length);
    if (bytes == NULL) {
        printf("FAIL cannot read %s\n", argv[1]);
        return 1;
    }
    offset = stbtt_GetFontOffsetForIndex(bytes, 0);
    if (offset < 0 || !stbtt_InitFont(&own, bytes, offset)) {
        printf("FAIL the consumer's own stb_truetype rejected %s\n", argv[1]);
        return 1;
    }
    stbtt_GetCodepointHMetrics(&own, 'M', &own_advance, &own_bearing);
    if (own_advance <= 0) {
        printf("FAIL the consumer's own stb_truetype measured no advance\n");
        return 1;
    }
    if (!rmgui_font_init(bytes, length)) {
        printf("FAIL rmgui_font_init rejected %s\n", argv[1]);
        return 1;
    }
    measured = rmgui_font_measure("MMMM", 16);
    if (measured <= 0) {
        printf("FAIL rmgui_font_measure returned %d beside a second stb\n", measured);
        return 1;
    }
    printf("stb_provider: consumer stb (advance %d units) and rmgui uifont "
           "(\"MMMM\" = %d px) coexist in one link PASS\n",
           own_advance, measured);
    return 0;
}
