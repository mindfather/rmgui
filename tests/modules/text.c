/* A program that uses base and text only: measure a string in a face. */
#include <rmgui/font.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv)
{
    static rmgui_font_t font;
    unsigned char *bytes;
    size_t length;
    FILE *f;
    int width;

    if (argc != 2 || (f = fopen(argv[1], "rb")) == NULL)
        return 2;
    fseek(f, 0, SEEK_END);
    length = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    bytes = malloc(length);
    if (bytes == NULL || fread(bytes, 1, length, f) != length)
        return 2;
    fclose(f);
    if (rmgui_font_init(&font, bytes, length) != 0)
        return 1;
    width = rmgui_font_measure(&font, "Hello", 5, 16);
    rmgui_font_fini(&font);
    free(bytes);
    return width > 0 ? 0 : 1;
}
