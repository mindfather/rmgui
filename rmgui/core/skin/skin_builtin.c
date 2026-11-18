#include "skin_builtin_internal.h"

#include <limits.h>
#include <stdlib.h>

struct rmgui_skin_builtin {
    rmgui_skin_t *declarations;
    rmgui_skin_bound_t *bound;
    char *names[SK_TIERS];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_fb_t storage;
    rmgui_fb_t sheets[SK_TIERS];
    int tiers[SK_TIERS];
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

/* A sheet is SK_GLOBAL_SHEET_W wide, twice that above 200 percent, so that
 * its height stays within the skin format's 4096 px at every native tier. */
static int sheet_width(int tier_percent)
{
    return tier_percent > 200 ? 2 * SK_GLOBAL_SHEET_W : SK_GLOBAL_SHEET_W;
}

static int prepare_sheets(rmgui_skin_builtin_t *owner, const char *name,
    rmgui_skin_image_t images[SK_TIERS])
{
    static const char *const suffixes[SK_TIERS] = {"", "-150", "-200"};
    struct { int x, y, row; } cursors[SK_TIERS] = {{0}};
    int heights[SK_TIERS], height = 0;
    size_t i;
    int t;
    for (t = 0; t < SK_TIERS; ++t) {
        size_t length = strlen(name) + strlen(suffixes[t]) + 1;
        owner->names[t] = malloc(length);
        if (!owner->names[t]) return -1;
        (void)snprintf(owner->names[t], length, "%s%s", name, suffixes[t]);
        images[t].name = owner->names[t];
    }
    for (i = 0; i < owner->set.count; ++i) {
        rmgui_skin_t *entry = &owner->declarations[i];
        int w = entry->source.w, h = entry->source.h;
        for (t = 0; t < SK_TIERS; ++t)
            if (entry->tier_percent == owner->tiers[t]) break;
        if (t == SK_TIERS || w <= 0 || h <= 0 || w > sheet_width(owner->tiers[t]))
            return -1;
        if (cursors[t].x > sheet_width(owner->tiers[t]) - w) {
            if (cursors[t].y >= INT_MAX - cursors[t].row) return -1;
            cursors[t].x = 0;
            cursors[t].y += cursors[t].row + 1;
            cursors[t].row = 0;
        }
        if (h > INT_MAX - cursors[t].y) return -1;
        entry->source.x = cursors[t].x;
        entry->source.y = cursors[t].y;
        cursors[t].x += w + 1;
        if (h > cursors[t].row) cursors[t].row = h;
        entry->sheet = owner->names[t];
    }
    for (t = 0; t < SK_TIERS; ++t) {
        int rows = sheet_width(owner->tiers[t]) / SK_GLOBAL_SHEET_W;
        heights[t] = cursors[t].y + cursors[t].row;
        if (!images[t].name || heights[t] <= 0 || heights[t] > (INT_MAX - height) / rows)
            return -1;
        height += heights[t] * rows;
    }
    if (rmgui_fb_alloc(&owner->storage, SK_GLOBAL_SHEET_W, height) != 0) return -1;
    height = 0;
    for (t = 0; t < SK_TIERS; ++t) {
        owner->sheets[t] = (rmgui_fb_t){sheet_width(owner->tiers[t]), heights[t],
            owner->storage.pixels + (size_t)height * SK_GLOBAL_SHEET_W * 4u};
        images[t].sheet = &owner->sheets[t];
        height += heights[t] * (sheet_width(owner->tiers[t]) / SK_GLOBAL_SHEET_W);
    }
    return 0;
}

static int tier_slot(const rmgui_skin_builtin_t *owner, int tier_percent)
{
    int t = 0;
    while (t < SK_TIERS - 1 && owner->tiers[t] != tier_percent) ++t;
    return t;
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
    rmgui_skin_builtin_t *owner = NULL;
    rmgui__skin_build_t context = {0};
    rmgui_skin_image_t images[SK_TIERS] = {{0}};
    size_t index, i, count;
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
    count = sk_global_count(builtin[index].kind);
    owner->declarations = calloc(count, sizeof *owner->declarations);
    owner->bound = calloc(count, sizeof *owner->bound);
    if (!owner->declarations || !owner->bound) goto fail;
    memcpy(owner->tiers, SK_TIER_PERCENT, sizeof owner->tiers);
    if (scale_percent >= SK_NATIVE_MIN_PERCENT && scale_percent <= SK_NATIVE_MAX_PERCENT)
        owner->tiers[scale_percent < 125 ? 0 : scale_percent < 175 ? 1 : 2] = scale_percent;
    if (sk_global_set(&builtin[index].style->geometry, builtin[index].name,
        builtin[index].kind, owner->tiers, owner->declarations, count, &owner->set, &height) != 0 ||
        prepare_sheets(owner, builtin[index].name, images) != 0) goto fail;
    if (builtin[index].kind == SK_EXPERIENCE) {
        context.scratch = malloc((size_t)sk_px(96, owner->tiers[SK_TIERS - 1]) *
            (size_t)sk_px(72, owner->tiers[SK_TIERS - 1]) * 4u);
        if (!context.scratch) goto fail;
    }
    for (i = 0; i < owner->set.count; ++i) {
        int t = tier_slot(owner, owner->declarations[i].tier_percent);
        if (builtin[index].style->paint(&context, builtin[index].kind,
            &owner->sheets[t], &owner->declarations[i]) != 0) goto fail;
    }
    if (rmgui_skin_bind(&owner->set, images, SK_TIERS, owner->bound,
        count, &owner->binding, error, error_cap) != 0) goto fail;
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
    rmgui_fb_free(&provider->storage);
    free(provider->declarations);
    free(provider->bound);
    for (int t = 0; t < SK_TIERS; ++t) free(provider->names[t]);
    free(provider);
}
