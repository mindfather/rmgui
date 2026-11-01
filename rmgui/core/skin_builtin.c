#include "skin_builtin_internal.h"

#include <stdlib.h>

struct rmgui_skin_builtin {
    rmgui_skin_t declarations[RMGUI_SKIN_MAX_ENTRIES];
    rmgui_skin_bound_t bound[RMGUI_SKIN_MAX_ENTRIES];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_fb_t sheet;
};

static const struct {
    const char *name;
    int kind;
    const rmgui__skin_style_t *style;
} builtin[] = {
    {"experience", SK_EXPERIENCE, &rmgui__skin_experience},
    {"lion", SK_LION, &rmgui__skin_lion},
    {"flat-hairline", SK_FLAT, &rmgui__skin_flat_hairline},
    {"remix", SK_REMIX, &rmgui__skin_remix}
};

size_t rmgui_skin_builtin_count(void)
{
    return sizeof builtin / sizeof builtin[0];
}

const char *rmgui_skin_builtin_name(size_t index)
{
    return index < rmgui_skin_builtin_count() ? builtin[index].name : NULL;
}

int rmgui__skin_material(rmgui_fb_t *fb, rmgui_rect_t rect,
    const sk_material_palette_t *palette, const sk_material_spec_t *spec,
    sk_material_id_t id)
{
    return sk_art_material(fb, rect, palette, spec, id);
}

rmgui_skin_builtin_t *rmgui_skin_builtin_create(const char *name,
    const rmgui_style_snapshot_t *snapshot, char *error, size_t error_cap)
{
    rmgui_skin_builtin_t *owner = NULL;
    rmgui__skin_build_t context = {0};
    rmgui_skin_image_t image;
    size_t index, i;
    int height;
    if (error && error_cap) error[0] = '\0';
    for (index = 0; index < rmgui_skin_builtin_count(); ++index)
        if (name && strcmp(name, builtin[index].name) == 0) break;
    if (index == rmgui_skin_builtin_count()) {
        if (error && error_cap) (void)snprintf(error, error_cap, "unknown built-in skin");
        return NULL;
    }
    if (!snapshot) {
        if (error && error_cap) (void)snprintf(error, error_cap, "missing style snapshot");
        return NULL;
    }
    if (rmgui_style_validate(snapshot, error, error_cap) != 0) return NULL;
    context.palette = sk_palette_roles(snapshot);
    owner = calloc(1, sizeof *owner);
    if (!owner) goto fail;
    if (sk_global_set(&builtin[index].style->geometry, builtin[index].name,
        builtin[index].kind, owner->declarations, &owner->set, &height) != 0 ||
        rmgui_fb_alloc(&owner->sheet, SK_GLOBAL_SHEET_W, height) != 0) goto fail;
    memset(owner->sheet.pixels, 0,
        (size_t)owner->sheet.width * (size_t)owner->sheet.height * 4u);
    if (builtin[index].kind == SK_EXPERIENCE) {
        context.scratch = malloc(192u * 144u * 4u);
        if (!context.scratch) goto fail;
    }
    for (i = 0; i < owner->set.count; ++i)
        if (builtin[index].style->paint(&context, builtin[index].kind,
            &owner->sheet, &owner->declarations[i]) != 0) goto fail;
    image = (rmgui_skin_image_t){builtin[index].name, &owner->sheet};
    if (rmgui_skin_bind(&owner->set, &image, 1, owner->bound,
        RMGUI_SKIN_MAX_ENTRIES, &owner->binding, error, error_cap) != 0) goto fail;
    free(context.scratch);
    return owner;
fail:
    free(context.scratch);
    rmgui_skin_builtin_destroy(owner);
    if (error && error_cap && !error[0])
        (void)snprintf(error, error_cap, "built-in skin preparation failed");
    return NULL;
}

const rmgui_skin_set_t *rmgui_skin_builtin_declarations(const rmgui_skin_builtin_t *provider)
{
    return provider ? &provider->set : NULL;
}

const rmgui_skin_binding_t *rmgui_skin_builtin_binding(const rmgui_skin_builtin_t *provider)
{
    return provider ? &provider->binding : NULL;
}

void rmgui_skin_builtin_destroy(rmgui_skin_builtin_t *provider)
{
    if (!provider) return;
    rmgui_fb_free(&provider->sheet);
    free(provider);
}
