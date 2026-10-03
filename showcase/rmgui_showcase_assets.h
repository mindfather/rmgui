/*
 * rmgui_showcase_assets.h — the PNG files the IMAGES page decodes, embedded
 * in the executable (rmgui_showcase_assets.c). Part of the showcase host.
 */
#ifndef RMGUI_SHOWCASE_ASSETS_H
#define RMGUI_SHOWCASE_ASSETS_H

#include <stddef.h>

/* One embedded file: `length` bytes of a PNG, static for the program's life. */
typedef struct {
    const unsigned char *bytes;
    size_t length;
} showcase_asset_t;

/* The 96x72 RGB picture, the 64x64 RGBA icon, and the 72x288 sprite sheet
 * whose four 72x72 frames run REST, HOVER, PRESSED, DISABLED. */
extern const showcase_asset_t ASSET_PHOTO, ASSET_ICON, ASSET_SHEET;

#endif /* RMGUI_SHOWCASE_ASSETS_H */
