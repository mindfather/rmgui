#ifndef RMGUI_SKIN_SOURCE_H
#define RMGUI_SKIN_SOURCE_H

/* Shared by the library and a single independently compiled artwork.c.
 * Only standard C and installed public RMGui headers are needed. */
#include "skin_art.h"
#include <limits.h>
#include <stdlib.h>

typedef struct {
    sk_material_palette_t palette;
    uint8_t *scratch;
} rmgui__skin_build_t;

typedef struct {
    const char *name;
    const char *sheets[SK_TIERS];
    int kind;
    sk_global_style_t geometry;
    int (*paint)(const rmgui__skin_build_t *, int, rmgui_fb_t *, const rmgui_skin_t *);
} sk_provider_t;

#define SK_SHEETS(id) id, {id, id "-150", id "-200"}

#ifdef RMGUI_SKIN_AUTHORING
/* Keep the editable artwork distinct from any linked reference provider. */
#define SK_ARTWORK(symbol) sk_artwork
extern const sk_provider_t sk_artwork;
#define SK_MATERIAL sk_art_material
#else
#define SK_ARTWORK(symbol) rmgui__skin_##symbol
extern const sk_provider_t rmgui__skin_experience;
extern const sk_provider_t rmgui__skin_lion;
extern const sk_provider_t rmgui__skin_flat_hairline;
extern const sk_provider_t rmgui__skin_remix;

int rmgui__skin_material(rmgui_fb_t *, rmgui_rect_t,
    const sk_material_palette_t *, const sk_material_spec_t *, sk_material_id_t);
#define SK_MATERIAL rmgui__skin_material
#endif

#define RMGUI__SKIN_MATERIAL(name, id) \
static inline int rmgui__skin_##name(rmgui_fb_t *fb, rmgui_rect_t rect, \
    const sk_material_palette_t *palette, const sk_material_spec_t *spec) \
{ return SK_MATERIAL(fb, rect, palette, spec, id); }
RMGUI__SKIN_MATERIAL(metal, SK_MATERIAL_METAL)
RMGUI__SKIN_MATERIAL(glass, SK_MATERIAL_GLASS)
RMGUI__SKIN_MATERIAL(gel, SK_MATERIAL_GEL)
RMGUI__SKIN_MATERIAL(pinstripe, SK_MATERIAL_PINSTRIPE)
RMGUI__SKIN_MATERIAL(aqua_capsule, SK_MATERIAL_AQUA_CAPSULE)
#undef RMGUI__SKIN_MATERIAL
#undef SK_MATERIAL

#ifdef RMGUI_SKIN_AUTHORING
typedef struct sk_source {
#else
typedef struct rmgui_skin_builtin {
#endif
    rmgui_skin_t *declarations;
    rmgui_skin_bound_t *bound;
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_fb_t storage;
    rmgui_fb_t sheets[SK_TIERS];
    int tiers[SK_TIERS];
    const char *const *names;
} sk_source_t;

/* A sheet is SK_GLOBAL_SHEET_W wide, twice that above 200 percent, so that
 * its height stays within the skin format's 4096 px at every native tier. */
static int sheet_width(int tier_percent)
{
    return tier_percent > 200 ? 2 * SK_GLOBAL_SHEET_W : SK_GLOBAL_SHEET_W;
}

static int prepare_sheets(sk_source_t *owner, const char *const names[SK_TIERS],
    rmgui_skin_image_t images[SK_TIERS])
{
    struct { int x, y, row; } cursors[SK_TIERS] = {{0}};
    int heights[SK_TIERS], height = 0;
    size_t i;
    int t;
    for (t = 0; t < SK_TIERS; ++t) images[t].name = names[t];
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
        entry->sheet = names[t];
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

static int tier_slot(const sk_source_t *owner, int tier_percent)
{
    int t = 0;
    while (t < SK_TIERS - 1 && owner->tiers[t] != tier_percent) ++t;
    return t;
}

static inline void sk_source_destroy(sk_source_t *provider)
{
    if (!provider) return;
    rmgui_fb_free(&provider->storage);
    free(provider->declarations);
    free(provider->bound);
    free(provider);
}

static inline sk_source_t *sk_generate(const sk_provider_t *art,
    const rmgui_style_snapshot_t *snapshot, int scale_percent, char *error, size_t error_cap)
{
    sk_source_t *owner;
    rmgui__skin_build_t context = {0};
    rmgui_skin_image_t images[SK_TIERS] = {{0}};
    size_t i, count;
    int height;
    if (error && error_cap) error[0] = '\0';
    if (!snapshot) {
        if (error && error_cap) (void)snprintf(error, error_cap, "missing style snapshot");
        return NULL;
    }
    if (rmgui_style_validate(snapshot, error, error_cap) != 0) return NULL;
    context.palette = sk_palette_roles(snapshot);
    owner = calloc(1, sizeof *owner);
    if (!owner) goto fail;
    count = sk_global_count(art->kind);
    owner->declarations = calloc(count, sizeof *owner->declarations);
    owner->bound = calloc(count, sizeof *owner->bound);
    if (!owner->declarations || !owner->bound) goto fail;
    memcpy(owner->tiers, SK_TIER_PERCENT, sizeof owner->tiers);
    owner->names = art->sheets;
    if (scale_percent >= SK_NATIVE_MIN_PERCENT && scale_percent <= SK_NATIVE_MAX_PERCENT)
        owner->tiers[scale_percent < 125 ? 0 : scale_percent < 175 ? 1 : 2] = scale_percent;
    if (sk_global_set(&art->geometry, art->name, art->kind, owner->tiers,
        owner->declarations, count, &owner->set, &height) != 0 ||
        prepare_sheets(owner, art->sheets, images) != 0) goto fail;
    if (art->kind == SK_EXPERIENCE) {
        context.scratch = malloc((size_t)sk_px(96, owner->tiers[SK_TIERS - 1]) *
            (size_t)sk_px(72, owner->tiers[SK_TIERS - 1]) * 4u);
        if (!context.scratch) goto fail;
    }
    for (i = 0; i < owner->set.count; ++i) {
        int t = tier_slot(owner, owner->declarations[i].tier_percent);
        if (art->paint(&context, art->kind,
            &owner->sheets[t], &owner->declarations[i]) != 0) goto fail;
    }
    if (rmgui_skin_bind(&owner->set, images, SK_TIERS, owner->bound,
        count, &owner->binding, error, error_cap) != 0) goto fail;
    free(context.scratch);
    return owner;
fail:
    free(context.scratch);
    sk_source_destroy(owner);
    if (error && error_cap && !error[0])
        (void)snprintf(error, error_cap, "built-in skin preparation failed");
    return NULL;
}

#ifdef RMGUI_SKIN_AUTHORING
static inline sk_source_t *sk_source_create(const rmgui_style_snapshot_t *style,
    int scale_percent, char *error, size_t cap)
{
    return sk_generate(&sk_artwork, style, scale_percent, error, cap);
}

/* Try edited mappings against already painted art. Never pass external
 * coordinates to the painters. Only retire the old binding on success. */
static inline int sk_source_bind(sk_source_t *source, const rmgui_skin_set_t *recipes,
    char *error, size_t cap)
{
    rmgui_skin_image_t images[SK_TIERS];
    rmgui_skin_binding_t binding;
    rmgui_skin_bound_t *scratch = NULL;
    if (recipes && recipes->count) {
        scratch = calloc(recipes->count, sizeof *scratch);
        if (!scratch) {
            if (error && cap) snprintf(error, cap, "skin binding allocation failed");
            return -1;
        }
    }
    for (int i = 0; i < SK_TIERS; ++i)
        images[i] = (rmgui_skin_image_t){sk_artwork.sheets[i], &source->sheets[i]};
    if (rmgui_skin_bind(recipes, images, SK_TIERS, scratch, recipes ? recipes->count : 0,
            &binding, error, cap) != 0) {
        free(scratch);
        return -1;
    }
    for (size_t i = 0; i < binding.count; ++i) {
        const rmgui_skin_bound_t *entry = &scratch[i];
        if (entry->declaration->tier_percent != source->tiers[entry->sheet - source->sheets]) {
            if (error && cap) snprintf(error, cap, "skin recipes do not match sheet tiers");
            free(scratch);
            return -1;
        }
    }
    free(source->bound);
    source->bound = scratch;
    source->binding = binding;
    return 0;
}
#endif
#endif
