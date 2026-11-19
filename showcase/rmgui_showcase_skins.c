#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_skins.h"
#include "rmgui_showcase_skin_internal.h"
#include "rmgui_showcase_desktop_art.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const showcase_skin_descriptor_t SHOWCASE_SKINS[] = {
    {"none", RMGUI_STYLE_SCHEME_COUNT},
    {"bevel-classic", RMGUI_STYLE_SCHEME_COUNT},
    {"flat-hairline", RMGUI_STYLE_SCHEME_COUNT},
    {"pixel-retro", RMGUI_STYLE_SCHEME_COUNT},
    {"experience", RMGUI_STYLE_SCHEME_AERO},
    {"lion", RMGUI_STYLE_SCHEME_AQUA},
    {"remix", RMGUI_STYLE_SCHEME_COUNT}
};
_Static_assert(SK_GLOBAL_COUNT == sizeof SHOWCASE_SKINS / sizeof SHOWCASE_SKINS[0],
               "skin descriptor count");

static rmgui_fb_t local_sheets[SK_GLOBAL_COUNT - 1];
static rmgui_skin_builtin_t *providers[SK_GLOBAL_COUNT - 1];
static sk_art_context_t contexts[SK_GLOBAL_COUNT - 1];
static rmgui_style_colors_t provider_colors[SK_GLOBAL_COUNT - 1];
static int provider_scales[SK_GLOBAL_COUNT - 1];
static rmgui_skin_cache_t *sprite_cache;
static struct {
    int active, palette;
    rmgui_skin_builtin_t *owner;
    rmgui_style_colors_t colors;
    rmgui_skin_binding_t binding;
} remix;

typedef struct {
    const rmgui_fb_t *sheet;
    rmgui_source_stamp_t stamp;
} skin_source_t;

/* Stamps survive source teardown; row zero is the preview's separate owner. */
static skin_source_t skin_sources[SK_GLOBAL_COUNT][SK_TIERS];

void showcase_advance_source_stamp(rmgui_source_stamp_t *stamp)
{
    static uint64_t next_identity = UINT64_C(0x524d534b00000001);
    if (stamp->generation == 0 || stamp->generation == UINT64_MAX) {
        if (next_identity == UINT64_C(0x524d534c00000000)) abort();
        stamp->identity = next_identity++;
        stamp->generation = 1;
    } else {
        ++stamp->generation;
    }
}

static void set_skin_source(skin_source_t *source, const rmgui_fb_t *sheet)
{
    if (sheet)
        showcase_advance_source_stamp(&source->stamp);
    source->sheet = sheet;
}

static void set_provider_sources(skin_source_t sources[SK_TIERS],
    const rmgui_skin_builtin_t *owner)
{
    const rmgui_skin_binding_t *binding = owner ? rmgui_skin_builtin_binding(owner) : NULL;
    const rmgui_fb_t *sheets[SK_TIERS] = {0};
    size_t count = 0;
    for (size_t i = 0; binding && i < binding->count && count < SK_TIERS; ++i) {
        const rmgui_fb_t *sheet = binding->entries[i].sheet;
        size_t j;
        for (j = 0; j < count && sheets[j] != sheet; ++j) {}
        if (j == count) sheets[count++] = sheet;
    }
    for (size_t i = 0; i < SK_TIERS; ++i)
        set_skin_source(&sources[i], sheets[i]);
}

const rmgui_source_stamp_t *skins_record_stamp(const rmgui_fb_t *sheet)
{
    for (int skin = 0; skin < SK_GLOBAL_COUNT; ++skin)
        for (size_t i = 0; i < SK_TIERS; ++i) {
            const skin_source_t *source = &skin_sources[skin][i];
            if (!source->sheet) break;
            if (source->sheet == sheet) return &source->stamp;
        }
    return NULL;
}

static const sk_global_style_t *local_style(int skin)
{
    return skin == SK_BEVEL ? &sk_style_bevel_classic :
        skin == SK_RETRO ? &sk_style_pixel_retro : NULL;
}

const sk_art_context_t *skins_art_context(int skin)
{
    return skin > 0 && skin < SK_GLOBAL_COUNT &&
        (providers[skin - 1] || local_sheets[skin - 1].pixels) ?
        &contexts[skin - 1] : NULL;
}

static int material_palette(const rmgui_style_snapshot_t *style,
    const rmgui_style_palette_t *decorative, sk_material_palette_t *out)
{
    rmgui_style_palette_t builtin;
    if (!style || !out || style->scheme >= RMGUI_STYLE_SCHEME_COUNT) return -1;
    if (!decorative) {
        if (rmgui_style_palette_builtin((rmgui_style_scheme_t)style->scheme, &builtin) != 0)
            return -1;
        decorative = &builtin;
    }
    *out = sk_palette_roles(style);
    out->decorative_string = decorative->base[11];
    out->decorative_number = decorative->base[9];
    return 0;
}

int sk_material_palette(const rmgui_style_snapshot_t *style, sk_material_palette_t *out)
{
    return material_palette(style,
        g.assets.palette_installed ? &g.assets.palette : NULL, out);
}

static int sk_cache_create(void)
{
    if (sprite_cache) return 0;
    sprite_cache = SHOW(rmgui_skin_cache_create)(16u * 1024u * 1024u);
    if (!sprite_cache) {
        note_diagnostic("the skin sprite cache could not be allocated");
        return -1;
    }
    return 0;
}

rmgui_skin_cache_t *skins_cache_begin(void)
{
    return SHOW(rmgui_skin_cache_scope)(g.assets.set.count || remix.active ? sprite_cache : NULL);
}

void skins_cache_clear(void)
{
    SHOW(rmgui_skin_cache_clear)(sprite_cache);
}

int rmgui_showcase_skin_count(void)
{
    return (int)(sizeof SHOWCASE_SKINS / sizeof SHOWCASE_SKINS[0]);
}

const char *rmgui_showcase_skin_name(int index)
{
    return index >= 0 && index < rmgui_showcase_skin_count() ? SHOWCASE_SKINS[index].name : NULL;
}

static const char *provider_name(int skin)
{
    size_t i, count = SHOW(rmgui_skin_builtin_count)();
    for (i = 0; i < count; ++i) {
        const char *name = SHOW(rmgui_skin_builtin_name)(i);
        if (!strcmp(name, SHOWCASE_SKINS[skin].name)) return name;
    }
    return NULL;
}

static int skin_index(const char *name)
{
    int skin;
    for (skin = 1; skin < SK_GLOBAL_COUNT; ++skin) {
        const char *base = SHOWCASE_SKINS[skin].name;
        size_t length = strlen(base);
        if (!strcmp(name, base)) return skin;
        if (provider_name(skin) && !strncmp(name, base, length) &&
            (!strcmp(name + length, "-150") || !strcmp(name + length, "-200")))
            return skin;
    }
    return 0;
}

static int referenced(const rmgui_skin_set_t *set, int skin)
{
    size_t i;
    for (i = 0; i < set->count; ++i)
        if (skin_index(set->entries[i].sheet) == skin) return 1;
    return 0;
}

/* The scale a provider is created at: scale itself when the provider
 * generates a native tier for it, else 100 for the plain 100/150/200 tiers. */
static int provider_scale(int scale)
{
    return scale < 50 || scale > 400 || scale == 150 || scale == 200 ? 100 : scale;
}

/* The provider scale whose artwork matches set's declarations of skin. */
static int declared_scale(const rmgui_skin_set_t *set, int skin)
{
    size_t i;
    for (i = 0; i < set->count; ++i)
        if (provider_scale(set->entries[i].tier_percent) != 100 &&
            skin_index(set->entries[i].sheet) == skin)
            return set->entries[i].tier_percent;
    return 100;
}

static int provider_images(const rmgui_skin_builtin_t *owner,
    rmgui_skin_image_t *images, size_t *count)
{
    const rmgui_skin_binding_t *binding = SHOW(rmgui_skin_builtin_binding)(owner);
    size_t i;
    for (i = 0; i < binding->count; ++i) {
        const rmgui_skin_bound_t *entry = &binding->entries[i];
        const char *name = entry->declaration->sheet;
        size_t image;
        for (image = 0; image < *count; ++image)
            if (!strcmp(images[image].name, name)) break;
        if (image != *count) {
            if (images[image].sheet != entry->sheet) return -1;
            continue;
        }
        if (*count == SHOWCASE_MAX_IMAGES) return -1;
        images[(*count)++] = (rmgui_skin_image_t){name, entry->sheet};
    }
    return 0;
}

/* All fallible construction/binding precedes shell preparation; its successful
 * replacement is the final fallible operation before this non-failing commit. */
static int prepare_set(rmgui_skin_set_t *set, const rmgui_style_snapshot_t *candidate,
    const rmgui_style_palette_t *decorative, int shell_skin, int selection,
    char *error, size_t error_cap)
{
    rmgui_skin_builtin_t *pending[SK_GLOBAL_COUNT - 1] = {0};
    rmgui_skin_builtin_t *chosen[SK_GLOBAL_COUNT - 1] = {0};
    rmgui_skin_builtin_t *preview_owner = NULL, *preview_source = NULL;
    rmgui_fb_t sheets[SK_GLOBAL_COUNT - 1] = {{0}};
    rmgui_skin_image_t images[SHOWCASE_MAX_IMAGES];
    rmgui_skin_binding_t binding = {0};
    sk_material_palette_t palette;
    rmgui_style_colors_t preview_colors = candidate->colors;
    rmgui_skin_t *scratch = NULL;
    unsigned half = g.assets.bound_half ^ 1u;
    unsigned stage = g.assets.declaration_half ^ 1u;
    size_t count = 0, i;
    int skin, complete = 1, scales[SK_GLOBAL_COUNT - 1] = {0};
    if (error && error_cap) error[0] = '\0';
    if (material_palette(candidate, decorative, &palette) != 0) goto fail;
    for (i = 0; i < g.assets.image_count; ++i)
        if (!skin_index(g.assets.images[i].name)) {
            if (count == SHOWCASE_MAX_IMAGES) goto fail;
            images[count++] = g.assets.images[i];
        }
    for (skin = 1; skin < SK_GLOBAL_COUNT; ++skin) {
        int index = skin - 1, height;
        const sk_global_style_t *local = local_style(skin);
        if (!(selection >= 0 ? selection == skin : referenced(set, skin))) continue;
        if (count == SHOWCASE_MAX_IMAGES) goto fail;
        if (local) {
            rmgui_skin_set_t built;
            if (selection >= 0 || !local_sheets[index].pixels) {
                if (selection < 0 && !scratch) {
                    scratch = malloc(SHOWCASE_SKIN_CAPACITY * sizeof *scratch);
                    if (!scratch) goto fail;
                }
                if (sk_global_set(local, SHOWCASE_SKINS[skin].name, skin, SK_TIER_PERCENT,
                    selection >= 0 ? g.assets.declarations[stage] : scratch,
                    SHOWCASE_SKIN_CAPACITY, &built, &height) != 0)
                    goto fail;
                if (selection >= 0) *set = built;
                if (!local_sheets[index].pixels) {
                    if (rmgui_fb_alloc(&sheets[index], SK_GLOBAL_SHEET_W, height) != 0) goto fail;
                    memset(sheets[index].pixels, 0,
                        (size_t)sheets[index].width * (size_t)sheets[index].height * 4u);
                    for (i = 0; i < built.count; ++i)
                        local->paint(skin, &sheets[index], &built.entries[i]);
                }
            }
            images[count++] = (rmgui_skin_image_t){SHOWCASE_SKINS[skin].name,
                sheets[index].pixels ? &sheets[index] : &local_sheets[index]};
        } else {
            scales[index] = selection >= 0 ? provider_scale(g.scale_percent) :
                declared_scale(set, skin);
            chosen[index] = providers[index];
            if (!chosen[index] || provider_scales[index] != scales[index] ||
                memcmp(&provider_colors[index], &candidate->colors, sizeof candidate->colors)) {
                pending[index] = SHOW(rmgui_skin_builtin_create_scaled)(provider_name(skin),
                    candidate, scales[index], error, error_cap);
                if (!pending[index]) goto fail;
                chosen[index] = pending[index];
            }
            if (selection >= 0) {
                const rmgui_skin_set_t *built = SHOW(rmgui_skin_builtin_declarations)(chosen[index]);
                if (built->count > SHOWCASE_SKIN_CAPACITY) goto fail;
                memcpy(g.assets.declarations[stage], built->entries,
                    built->count * sizeof built->entries[0]);
                *set = (rmgui_skin_set_t){g.assets.declarations[stage], built->count};
            }
            if (provider_images(chosen[index], images, &count) != 0) goto fail;
        }
    }
    if (selection >= 0) {
        size_t used = 0;
        for (i = 0; i < set->count; ++i) {
            rmgui_skin_t *entry = &g.assets.declarations[stage][i];
            size_t length = strlen(entry->sheet) + 1;
            if (length > sizeof g.assets.names[stage] - used) goto fail;
            memcpy(g.assets.names[stage] + used, entry->sheet, length);
            entry->sheet = g.assets.names[stage] + used;
            used += length;
        }
    }
    for (i = 0; i < set->count; ++i) {
        size_t image;
        for (image = 0; image < count; ++image)
            if (!strcmp(set->entries[i].sheet, images[image].name)) break;
        if (image == count) { complete = 0; break; }
    }
    if (complete && set->count && SHOW(rmgui_skin_bind)(set, images, count,
        g.assets.bound_entries[half], SHOWCASE_SKIN_CAPACITY, &binding, error, error_cap) != 0)
        goto fail;
    if (remix.active) {
        if (remix.palette) preview_colors.accent = remix.palette == 1 ?
            candidate->colors.focus : candidate->colors.text_muted;
        if (!remix.palette && chosen[SK_REMIX - 1] && scales[SK_REMIX - 1] == 100) {
            preview_source = chosen[SK_REMIX - 1];
        } else if (remix.owner && !memcmp(&remix.colors,
            &preview_colors, sizeof preview_colors)) {
            preview_source = remix.owner;
        } else {
            rmgui_style_snapshot_t *staged = NULL;
            if (remix.palette) {
                staged = malloc(sizeof *staged);
                if (!staged) goto fail;
                *staged = *candidate;
                staged->colors = preview_colors;
            }
            preview_owner = SHOW(rmgui_skin_builtin_create)("remix",
                staged ? staged : candidate, error, error_cap);
            free(staged);
            if (!preview_owner) goto fail;
            preview_source = preview_owner;
        }
    }
    if (shell_skin == SK_LION || shell_skin == SK_EXPERIENCE) {
        const desktop_art_t *art = desktop_art_current();
        if (art && desktop_art_prepare(shell_skin, &palette, art->scale_percent,
            art->wallpaper->width, art->wallpaper->height, error, error_cap) != 0) goto fail;
    }
    assets_unbind();
    if (shell_skin != SK_LION && shell_skin != SK_EXPERIENCE) desktop_art_shutdown();
    rmgui_skin_builtin_t *next_remix_owner =
        preview_source != chosen[SK_REMIX - 1] ? preview_source : NULL;
    if (remix.owner != next_remix_owner) {
        set_provider_sources(skin_sources[0], next_remix_owner);
        SHOW(rmgui_skin_builtin_destroy)(remix.owner);
        remix.owner = next_remix_owner;
    }
    remix.colors = preview_colors;
    remix.binding = preview_source ? *SHOW(rmgui_skin_builtin_binding)(preview_source) :
        (rmgui_skin_binding_t){0};
    for (skin = 1; skin < SK_GLOBAL_COUNT; ++skin) {
        int index = skin - 1;
        int keep = selection >= 0 ? selection == skin : referenced(set, skin);
        if (providers[index] != chosen[index]) {
            set_provider_sources(skin_sources[skin], chosen[index]);
            SHOW(rmgui_skin_builtin_destroy)(providers[index]);
            providers[index] = chosen[index];
        }
        if (sheets[index].pixels) {
            set_skin_source(&skin_sources[skin][0], &local_sheets[index]);
            rmgui_fb_free(&local_sheets[index]);
            local_sheets[index] = sheets[index];
        }
        if (!keep && local_sheets[index].pixels) {
            set_skin_source(&skin_sources[skin][0], NULL);
            rmgui_fb_free(&local_sheets[index]);
        }
        if (keep) {
            if (!contexts[index].generation ||
                memcmp(&contexts[index].palette, &palette, sizeof palette) || pending[index])
                ++contexts[index].generation;
            contexts[index].skin = skin;
            contexts[index].palette = palette;
            provider_colors[index] = candidate->colors;
            provider_scales[index] = scales[index];
        }
    }
    for (i = 0; i < count; ++i) {
        skin = skin_index(images[i].name);
        if (skin && local_style(skin)) images[i].sheet = &local_sheets[skin - 1];
    }
    for (i = 0; i < binding.count; ++i) {
        skin = skin_index(g.assets.bound_entries[half][i].declaration->sheet);
        if (skin && local_style(skin)) g.assets.bound_entries[half][i].sheet = &local_sheets[skin - 1];
    }
    memcpy(g.assets.images, images, count * sizeof images[0]);
    g.assets.image_count = count;
    g.assets.binding = binding;
    g.assets.bound_half = half;
    g.assets.bound = binding.count != 0;
    SHOW(rmgui_mask_nine_free)(&g.section_ground);
    g.section_ground_scale = 0;
    for (i = 0; i < set->count; ++i)
        (void)named(SKIN_TINT_NAMES, 5, set->entries[i].tint_kind);
    free(scratch);
    return 0;
fail:
    free(scratch);
    SHOW(rmgui_skin_builtin_destroy)(preview_owner);
    for (skin = 0; skin < SK_GLOBAL_COUNT - 1; ++skin) {
        SHOW(rmgui_skin_builtin_destroy)(pending[skin]);
        rmgui_fb_free(&sheets[skin]);
    }
    if (error && error_cap && !error[0])
        (void)snprintf(error, error_cap, "skin art preparation failed");
    return -1;
}

int skins_prepare_palette_candidate(const rmgui_style_snapshot_t *candidate,
    const rmgui_style_palette_t *palette, char *error, size_t error_cap)
{
    return prepare_set(&g.assets.set, candidate, palette, g.skin, -1, error, error_cap);
}

int skins_prepare_candidate(const rmgui_style_snapshot_t *candidate, char *error, size_t error_cap)
{
    return skins_prepare_palette_candidate(candidate,
        g.assets.palette_installed ? &g.assets.palette : NULL, error, error_cap);
}

int skins_remix_preview_begin(void)
{
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    if (remix.active) return 0;
    if (sk_cache_create() != 0) return -1;
    remix.active = 1;
    if (skins_prepare_candidate(&g.style, error, sizeof error) == 0) return 0;
    remix.active = 0;
    note_diagnostic(error);
    return -1;
}

void skins_remix_preview_end(void)
{
    showcase_retire_sources();
    remix.active = 0;
    remix.binding = (rmgui_skin_binding_t){0};
    set_provider_sources(skin_sources[0], NULL);
    SHOW(rmgui_skin_builtin_destroy)(remix.owner);
    remix.owner = NULL;
}

const rmgui_skin_binding_t *skins_remix_preview_binding(void)
{
    return remix.active ? &remix.binding : NULL;
}

const rmgui_style_colors_t *skins_remix_preview_colors(void)
{
    return remix.active ? &remix.colors : NULL;
}

const char *skins_remix_palette_name(void)
{
    static const char *const names[] = {"accent", "focus", "text-muted"};
    return names[remix.palette];
}

int skins_remix_palette_cycle(void)
{
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    int previous = remix.palette;
    remix.palette = (remix.palette + 1) % 3;
    if (skins_prepare_candidate(&g.style, error, sizeof error) == 0) return 0;
    remix.palette = previous;
    note_diagnostic(error);
    return -1;
}

int skins_select_candidate(int skin, const rmgui_style_snapshot_t *candidate)
{
    rmgui_skin_set_t set = {0};
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    if (skin < 0 || skin >= rmgui_showcase_skin_count() || !candidate ||
        SHOW(rmgui_style_validate)(candidate, error, sizeof error) != 0) {
        note_diagnostic(error[0] ? error : "no such skin");
        return -1;
    }
    if (skin && sk_cache_create() != 0) return -1;
    if (prepare_set(&set, candidate, g.assets.palette_installed ? &g.assets.palette : NULL,
        skin, skin, error, sizeof error) != 0) {
        note_diagnostic(error);
        return -1;
    }
    g.assets.set = set;
    g.assets.declaration_half ^= 1u;
    g.skin = skin;
    if (memcmp(&g.style, candidate, sizeof g.style)) ++g.style_generation;
    g.style = *candidate;
    g.structure_dirty = 1;
    if (!skin && !remix.active) {
        SHOW(rmgui_skin_cache_destroy)(sprite_cache);
        sprite_cache = NULL;
    }
    g.export_status[0] = '\0';
    g.export_bytes = 0;
    g.export_ok = 0;
    settings_choice_sync(CHOICE_SKIN);
    return 0;
}

int install_skin(int skin)
{
    return skins_select_candidate(skin, &g.style);
}

int rmgui_showcase_select_skin(const char *name)
{
    int skin;
    if (!g.ready || !name) return -1;
    for (skin = 0; skin < rmgui_showcase_skin_count(); ++skin)
        if (!strcmp(name, SHOWCASE_SKINS[skin].name)) break;
    if (settings_select_skin(skin) != 0) return -1;
    return rmgui_showcase_frame();
}

void skins_rescale(void)
{
    if (g.skin && provider_name(g.skin)) (void)install_skin(g.skin);
}

int skins_import_candidate(const rmgui_style_snapshot_t *candidate,
    const rmgui_skin_set_t *declarations)
{
    char error[RMGUI_STYLE_ERROR_CAP] = {0};
    rmgui_skin_set_t set = *declarations;
    int selected = 0, mixed = 0;
    size_t i;
    if (set.count && sk_cache_create() != 0) return -1;
    for (i = 0; i < set.count; ++i) {
        int current = skin_index(set.entries[i].sheet);
        if (!i) selected = current;
        else if (current != selected) mixed = 1;
    }
    if (prepare_set(&set, candidate, g.assets.palette_installed ? &g.assets.palette : NULL,
        mixed ? 0 : selected, -1, error, sizeof error) != 0) {
        note_diagnostic(error);
        return -1;
    }
    g.assets.set = set;
    g.skin = mixed ? 0 : selected;
    g.style = *candidate;
    ++g.style_generation;
    g.structure_dirty = 1;
    return 0;
}

void skins_shutdown(void)
{
    int i;
    assets_unbind();
    skins_remix_preview_end();
    SHOW(rmgui_skin_cache_destroy)(sprite_cache);
    sprite_cache = NULL;
    for (i = 0; i < SK_GLOBAL_COUNT - 1; ++i) {
        set_provider_sources(skin_sources[i + 1], NULL);
        SHOW(rmgui_skin_builtin_destroy)(providers[i]);
        providers[i] = NULL;
        rmgui_fb_free(&local_sheets[i]);
    }
    memset(contexts, 0, sizeof contexts);
    desktop_art_shutdown();
}
