#include "skin_builtin.h"
#include "skin_source.h"

static const sk_provider_t *const builtin[] = {
    &rmgui__skin_experience, &rmgui__skin_lion, &rmgui__skin_flat_hairline, &rmgui__skin_remix
};

size_t rmgui_skin_builtin_count(void)
{
    return sizeof builtin / sizeof builtin[0];
}

const char *rmgui_skin_builtin_name(size_t index)
{
    return index < rmgui_skin_builtin_count() ? builtin[index]->name : NULL;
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
    return rmgui_skin_builtin_create_scaled(name, snapshot, SK_TIER_PERCENT[0],
        error, error_cap);
}

rmgui_skin_builtin_t *rmgui_skin_builtin_create_scaled(const char *name,
    const rmgui_style_snapshot_t *snapshot, int scale_percent,
    char *error, size_t error_cap)
{
    for (size_t i = 0; name && i < rmgui_skin_builtin_count(); ++i)
        if (strcmp(name, builtin[i]->name) == 0)
            return sk_generate(builtin[i], snapshot, scale_percent, error, error_cap);
    if (error && error_cap) (void)snprintf(error, error_cap, "unknown built-in skin");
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

size_t rmgui_skin_builtin_sheets(const rmgui_skin_builtin_t *provider,
    rmgui_skin_sheet_t *out, size_t capacity)
{
    size_t i;
    if (!provider) return 0;
    for (i = 0; out && i < capacity && i < SK_TIERS; ++i)
        out[i] = (rmgui_skin_sheet_t){provider->names[i], provider->tiers[i],
            provider->sheets[i].width, provider->sheets[i].height, provider->sheets[i].pixels};
    return SK_TIERS;
}

void rmgui_skin_builtin_destroy(rmgui_skin_builtin_t *provider)
{
    sk_source_destroy(provider);
}
