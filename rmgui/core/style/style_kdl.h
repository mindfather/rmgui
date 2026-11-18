#ifndef RMGUI_STYLE_KDL_H
#define RMGUI_STYLE_KDL_H

#include "style.h"
#include "style_palette.h"
#include "style_ext.h"

int rmgui_style_decode_kdl(const char *text, size_t length, size_t max_bytes,
                           rmgui_style_snapshot_t *out,
                           char *error, size_t error_cap);
size_t rmgui_style_encode_kdl(const rmgui_style_snapshot_t *snapshot,
                              char *out, size_t out_cap);
int rmgui_style_roundtrip_check(const char *text, size_t length, size_t max_bytes,
                                const rmgui_style_snapshot_t *expected,
                                char *error, size_t error_cap);
int rmgui_style_palette_decode_kdl(const char *text, size_t length, size_t max_bytes,
                    rmgui_style_palette_t *out, char *error, size_t error_cap);
size_t rmgui_style_palette_encode_kdl(const rmgui_style_palette_t *palette,
                    char *out, size_t capacity);
int rmgui_style_decode_with_ext_kdl(const char *text, size_t length,
                    size_t max_bytes, rmgui_style_snapshot_t *out,
                    rmgui_style_ext_t *ext, rmgui_style_ext_t *scratch,
                    char *error, size_t error_cap);
size_t rmgui_style_encode_with_ext_kdl(const rmgui_style_snapshot_t *snapshot,
                    const rmgui_style_ext_t *ext, char *out, size_t capacity);

#endif
