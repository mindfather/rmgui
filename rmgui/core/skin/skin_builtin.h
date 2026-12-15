#ifndef RMGUI_SKIN_BUILTIN_H
#define RMGUI_SKIN_BUILTIN_H

#include "skin.h"

typedef struct rmgui_skin_builtin rmgui_skin_builtin_t;

size_t rmgui_skin_builtin_count(void);
const char *rmgui_skin_builtin_name(size_t index);
rmgui_skin_builtin_t *rmgui_skin_builtin_create(
    const char *name, const rmgui_style_snapshot_t *snapshot,
    char *error, size_t error_cap);
rmgui_skin_builtin_t *rmgui_skin_builtin_create_scaled(
    const char *name, const rmgui_style_snapshot_t *snapshot, int scale_percent,
    char *error, size_t error_cap);
const rmgui_skin_set_t *rmgui_skin_builtin_declarations(
    const rmgui_skin_builtin_t *provider);
const rmgui_skin_binding_t *rmgui_skin_builtin_binding(
    const rmgui_skin_builtin_t *provider);
size_t rmgui_skin_builtin_sheets(const rmgui_skin_builtin_t *provider,
    rmgui_skin_sheet_t *out, size_t capacity);
void rmgui_skin_builtin_destroy(rmgui_skin_builtin_t *provider);

#endif
