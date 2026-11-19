#include "hud.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *read_font(const char *name, size_t *size)
{
    FILE *in = fopen(name, "rb");
    if (!in) return NULL;
    void *data = NULL;
    if (!fseek(in, 0, SEEK_END)) {
        long end = ftell(in);
        if (end > 0 && end <= 16 * 1024 * 1024 && !fseek(in, 0, SEEK_SET)) {
            *size = (size_t)end;
            data = malloc(*size);
            if (data && fread(data, 1, *size, in) != *size) {
                free(data);
                data = NULL;
            }
        }
    }
    fclose(in);
    return data;
}

int main(int argc, char **argv)
{
    int play = argc == 3 && !strcmp(argv[2], "--play");
    if (!play && argc != 5 && argc != 6) {
        fprintf(stderr, "Usage: %s FONT TRACE 1|2 SEED [EMPTY_FRAME_DIR]\n"
                        "       %s FONT --play  (SDL build)\n", argv[0], argv[0]);
        return 2;
    }
#ifndef HUD_WINDOW
    if (play) {
        fputs("Rebuild with --window for SDL playback.\n", stderr);
        return 2;
    }
#endif
    int scale = 1;
    unsigned long long seed = 7;
    if (!play) {
        errno = 0;
        char *end;
        seed = strtoull(argv[4], &end, 10);
        if (errno || !*argv[4] || strspn(argv[4], "0123456789") != strlen(argv[4]) ||
            *end || seed > UINT32_MAX || (strcmp(argv[3], "1") && strcmp(argv[3], "2"))) {
            fputs("Expected scale 1 or 2 and an unsigned 32-bit seed.\n", stderr);
            return 2;
        }
        scale = argv[3][0] - '0';
    }
    size_t size = 0;
    unsigned char *bytes = read_font(argv[1], &size);
    rmgui_font_t font = {0};
    if (!bytes || rmgui_font_init(&font, bytes, size)) {
        fprintf(stderr, "Cannot read a trusted TTF font: %s\n", argv[1]);
        free(bytes);
        return 1;
    }
    RMGUI_LAYOUT_STORAGE(storage, HUD_NODES, 0, 0, 0, 80, 0, 4);
    hud_t hud;
    int rc = hud_init(&hud, &storage.storage, scale, (uint32_t)seed);
    if (rc) fputs("Cannot initialize retained HUD state.\n", stderr);
#ifdef HUD_WINDOW
    else if (play) rc = hud_window(&hud, &font);
#endif
    else rc = hud_replay(&hud, &font, argv[2], argc == 6 ? argv[5] : NULL);
    rmgui_font_fini(&font);
    free(bytes);
    return rc ? 1 : 0;
}
