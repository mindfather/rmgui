#ifndef RMGUI_STYLE_JSON_H
#define RMGUI_STYLE_JSON_H
#include "style.h"
#include "style_palette.h"
#include "style_ext.h"

int rmgui_style_decode_json(const char *text, size_t length, size_t max_bytes,
    rmgui_style_snapshot_t *out, char *error, size_t error_cap);
size_t rmgui_style_encode_json(const rmgui_style_snapshot_t *snapshot,
    char *out, size_t capacity);
int rmgui_style_palette_decode_json(const char *text, size_t length,
    size_t max_bytes, rmgui_style_palette_t *out, char *error, size_t error_cap);
size_t rmgui_style_palette_encode_json(const rmgui_style_palette_t *palette,
    char *out, size_t capacity);
int rmgui_style_decode_with_palette_json(const char *text, size_t length,
    size_t max_bytes, const rmgui_style_palette_t *palette,
    rmgui_style_snapshot_t *out, rmgui_style_palette_refs_t *refs_out,
    char *error, size_t error_cap);
size_t rmgui_style_encode_with_palette_json(const rmgui_style_snapshot_t *snapshot,
    const rmgui_style_palette_refs_t *refs, char *out, size_t capacity);
int rmgui_style_decode_with_ext_json(const char *text, size_t length,
    size_t max_bytes, rmgui_style_snapshot_t *out, rmgui_style_ext_t *ext,
    rmgui_style_ext_t *scratch, char *error, size_t error_cap);
size_t rmgui_style_encode_with_ext_json(const rmgui_style_snapshot_t *snapshot,
    const rmgui_style_ext_t *ext, char *out, size_t capacity);
#endif
