#ifndef RMGUI_SKIN_PACK_H
#define RMGUI_SKIN_PACK_H

#include "skin.h"

typedef struct rmgui_skin_pack rmgui_skin_pack_t;
typedef struct {
    const char *name;
    const void *bytes;
    size_t size;
} rmgui_skin_pack_bytes_t;

size_t rmgui_skin_pack_encode_sheets_kdl(const rmgui_skin_sheet_t *sheets, size_t count,
    char *out, size_t capacity);
rmgui_skin_pack_t *rmgui_skin_pack_load(const char *recipes, size_t recipes_length,
    const char *sheets, size_t sheets_length, size_t max_bytes,
    const rmgui_skin_pack_bytes_t *bytes, size_t byte_count,
    char *error, size_t error_cap);
const rmgui_style_snapshot_t *rmgui_skin_pack_style(const rmgui_skin_pack_t *pack);
const rmgui_skin_set_t *rmgui_skin_pack_declarations(const rmgui_skin_pack_t *pack);
const rmgui_skin_binding_t *rmgui_skin_pack_binding(const rmgui_skin_pack_t *pack);
size_t rmgui_skin_pack_sheets(const rmgui_skin_pack_t *pack,
    rmgui_skin_sheet_t *out, size_t capacity);
void rmgui_skin_pack_destroy(rmgui_skin_pack_t *pack);

#endif
