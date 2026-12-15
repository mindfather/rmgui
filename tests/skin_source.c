#include <rmgui/rmgui.h>
#include "skin_source.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define CHECK(x) do { if (!(x)) fail(#x, __LINE__); } while (0)

static const char *provider, *stage;
static char error[RMGUI_STYLE_ERROR_CAP];

static _Noreturn void fail(const char *what, int line)
{
    fprintf(stderr, "package-skins: %s: %s: line %d: %s\n", provider, stage, line, what);
    exit(1);
}

static FILE *open_file(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) perror(path);
    CHECK(file != NULL);
    return file;
}

static char *read_file(const char *path, size_t *size, long limit)
{
    FILE *file = open_file(path);
    CHECK(fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    CHECK(length > 0 && length <= limit);
    CHECK(fseek(file, 0, SEEK_SET) == 0);
    *size = (size_t)length;
    char *text = malloc(*size);
    CHECK(text != NULL && fread(text, 1, *size, file) == *size);
    CHECK(fclose(file) == 0);
    return text;
}

static char *read_kdl(const char *path, size_t *size)
{
    return read_file(path, size, (long)RMGUI_STYLE_DEFAULT_MAX_BYTES);
}

static int same_color(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static int same_rect(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static void compare_styles(const rmgui_style_snapshot_t *a, const rmgui_style_snapshot_t *b)
{
    CHECK(a->scheme == b->scheme);
    for (size_t i = 0; i < rmgui_style_schema_field_count(); ++i) {
        const rmgui_style_field_t *field = rmgui_style_schema_field(i);
        CHECK(rmgui_style_field_reference(a, field) == rmgui_style_field_reference(b, field));
        if (field->kind == RMGUI_STYLE_FIELD_KIND_COLOR)
            CHECK(same_color(rmgui_style_field_color(a, field), rmgui_style_field_color(b, field)));
        else
            CHECK(rmgui_style_field_int(a, field) == rmgui_style_field_int(b, field));
    }
}

static rmgui_style_snapshot_t read_style(const char *name)
{
    char path[80];
    (void)snprintf(path, sizeof path, "skins/%s/%s", provider, name);
    size_t size;
    char *text = read_kdl(path, &size);
    rmgui_style_snapshot_t style;
    if (rmgui_style_decode_kdl(text, size, RMGUI_STYLE_DEFAULT_MAX_BYTES,
            &style, error, sizeof error) != 0) fail(error, __LINE__);
    free(text);
    return style;
}

typedef struct {
    rmgui_skin_t *entries;
    char *names;
    rmgui_skin_set_t set;
    rmgui_style_snapshot_t style;
} recipes_t;

static recipes_t decode_recipes(const char *text, size_t size, size_t expected_count)
{
    recipes_t recipes;
    recipes.entries = malloc(expected_count * sizeof *recipes.entries);
    recipes.names = malloc(size);
    CHECK(recipes.entries != NULL && recipes.names != NULL);
    if (rmgui_style_decode_with_assets_kdl(text, size, RMGUI_STYLE_DEFAULT_MAX_BYTES,
            NULL, &recipes.style, NULL, recipes.entries, expected_count, recipes.names, size,
            &recipes.set, error, sizeof error) != 0) fail(error, __LINE__);
    CHECK(recipes.set.count == expected_count);
    return recipes;
}

static recipes_t read_recipes(const char *path, size_t count)
{
    size_t size;
    char *text = read_kdl(path, &size);
    recipes_t recipes = decode_recipes(text, size, count);
    free(text);
    return recipes;
}

static recipes_t roundtrip_recipes(const rmgui_style_snapshot_t *style,
    const rmgui_skin_set_t *set)
{
    size_t size = rmgui_style_encode_with_assets_kdl(style, NULL, set, NULL, 0);
    CHECK(size > 0 && size <= RMGUI_STYLE_DEFAULT_MAX_BYTES);
    char *text = malloc(size + 1);
    CHECK(text != NULL && rmgui_style_encode_with_assets_kdl(style, NULL, set, text, size + 1) == size);
    recipes_t recipes = decode_recipes(text, size, set->count);
    free(text);
    return recipes;
}

static void free_recipes(recipes_t *recipes)
{
    free(recipes->names);
    free(recipes->entries);
}

static void compare_declarations(const rmgui_skin_t *a, const rmgui_skin_t *b)
{
    CHECK(strcmp(a->sheet, b->sheet) == 0 && same_rect(a->source, b->source));
    CHECK(a->tier_percent == b->tier_percent && a->target == b->target &&
        a->part == b->part && a->states == b->states);
    CHECK(a->mode == b->mode && a->left == b->left && a->top == b->top &&
        a->right == b->right && a->bottom == b->bottom);
    CHECK(a->tile_edges == b->tile_edges && a->tile_center == b->tile_center &&
        a->skip_center == b->skip_center && a->tint_kind == b->tint_kind);
    if (a->tint_kind == RMGUI_SKIN_TINT_LITERAL) CHECK(same_color(a->tint, b->tint));
    if (a->tint_kind >= RMGUI_SKIN_TINT_ROLE) CHECK(a->tint_role == b->tint_role);
    if (a->tint_kind >= RMGUI_SKIN_TINT_ROLE_RAMP) CHECK(a->tint.r == b->tint.r);
    if (a->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL) CHECK(a->tint.g == b->tint.g);
}

static void compare_sets(const rmgui_skin_set_t *a, const rmgui_skin_set_t *b)
{
    CHECK(a->count == b->count && a->count > 0);
    for (size_t i = 0; i < a->count; ++i)
        compare_declarations(&a->entries[i], &b->entries[i]);
}

static size_t sheet_bytes(const rmgui_fb_t *sheet)
{
    CHECK(sheet != NULL && sheet->pixels != NULL && sheet->width > 0 && sheet->height > 0);
    return (size_t)sheet->width * (size_t)sheet->height * RMGUI_FB_BYTES_PER_PIXEL;
}

static const uint8_t *row_pixels(const rmgui_skin_bound_t *entry, int y)
{
    rmgui_rect_t rect = entry->declaration->source;
    return entry->sheet->pixels +
        ((size_t)(rect.y + y) * (size_t)entry->sheet->width + (size_t)rect.x) *
        RMGUI_FB_BYTES_PER_PIXEL;
}

static int same_pixels(const rmgui_skin_bound_t *a, const rmgui_skin_bound_t *b)
{
    rmgui_rect_t x = a->declaration->source, y = b->declaration->source;
    if (x.w != y.w || x.h != y.h) return 0;
    for (int row = 0; row < x.h; ++row)
        if (memcmp(row_pixels(a, row), row_pixels(b, row),
                (size_t)x.w * RMGUI_FB_BYTES_PER_PIXEL) != 0) return 0;
    return 1;
}

static void compare_bindings(const rmgui_skin_binding_t *a, const rmgui_skin_binding_t *b,
    size_t tint_index, const rmgui_skin_t *tinted)
{
    CHECK(a->count == b->count && a->count > 0);
    for (size_t i = 0; i < a->count; ++i) {
        const rmgui_skin_bound_t *x = &a->entries[i], *y = &b->entries[i];
        compare_declarations(x->declaration, i == tint_index ? tinted : y->declaration);
        CHECK(x->sheet != NULL && x->sheet->pixels != NULL &&
            x->sheet->width == y->sheet->width && x->sheet->height == y->sheet->height);
        CHECK(x->declaration->source.x >= 0 && x->declaration->source.y >= 0 &&
            x->declaration->source.w <= x->sheet->width - x->declaration->source.x &&
            x->declaration->source.h <= x->sheet->height - x->declaration->source.y);
        if (x->sheet != y->sheet) CHECK(same_pixels(x, y));
    }
}

typedef struct {
    rmgui_style_class_t class_id;
    rmgui_skin_target_t target;
    rmgui_skin_part_t part;
    rmgui_style_states_t states;
} sample_t;

#define SAMPLE(widget, part, states) \
    {RMGUI_STYLE_CLASS_##widget, RMGUI_SKIN_TARGET_##widget, RMGUI_SKIN_PART_##part, states}
static const sample_t samples[] = {
    SAMPLE(BUTTON, FACE, RMGUI_STYLE_STATE_NORMAL),
    SAMPLE(BUTTON, FACE, RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_FOCUSED),
    SAMPLE(BUTTON, FACE, RMGUI_STYLE_STATE_DISABLED),
    SAMPLE(DROPDOWN, FACE, RMGUI_STYLE_STATE_NORMAL),
    SAMPLE(DROPDOWN, FACE, RMGUI_STYLE_STATE_HOVER),
    SAMPLE(DROPDOWN, FACE, RMGUI_STYLE_STATE_DISABLED),
    SAMPLE(SLIDER, THUMB, RMGUI_STYLE_STATE_PRESSED),
    SAMPLE(CHOICE, INDICATOR, RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_HOVER),
    SAMPLE(SCROLLBAR, THUMB, RMGUI_STYLE_STATE_PRESSED),
    SAMPLE(SCROLLBAR, ARROW_DOWN, RMGUI_STYLE_STATE_DISABLED),
    SAMPLE(TAB, FACE, RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_PRESSED),
    SAMPLE(WINDOW, TITLE, RMGUI_STYLE_STATE_INACTIVE),
    SAMPLE(WINDOW, CLOSE, RMGUI_STYLE_STATE_HOVER),
    SAMPLE(WINDOW, RESTORE, RMGUI_STYLE_STATE_PRESSED | RMGUI_STYLE_STATE_INACTIVE),
    SAMPLE(PROGRESS, STRIPES, RMGUI_STYLE_STATE_NORMAL)
};

static size_t part_index(const rmgui_skin_binding_t *binding, sample_t sample, int tier)
{
    for (size_t i = 0; i < binding->count; ++i) {
        const rmgui_skin_t *d = binding->entries[i].declaration;
        if (d->tier_percent == tier && d->target == sample.target && d->part == sample.part &&
            d->states == sample.states) return i;
    }
    fail("missing sampled part/state/tier", __LINE__);
}

static rmgui_style_resolved_t resolve(const rmgui_style_snapshot_t *style,
    const rmgui_skin_binding_t *binding, sample_t sample, int scale)
{
    rmgui_style_resolved_t rs;
    CHECK(rmgui_style_resolve_with_skins(style, binding, sample.class_id, sample.states,
        16, scale, &rs) == 0);
    return rs;
}

static void compare_metrics(const rmgui_style_resolved_t *a, const rmgui_style_resolved_t *b)
{
#define METRIC(m) CHECK(a->m == b->m)
    METRIC(min_width); METRIC(min_height); METRIC(padding_x); METRIC(padding_y);
    METRIC(font_px); METRIC(line_height); METRIC(text_style); METRIC(gap);
    METRIC(chevron_width); METRIC(track_height); METRIC(thumb_width); METRIC(border_width);
    METRIC(corner_radius); METRIC(title_height); METRIC(title_extra_height);
    METRIC(title_button_size); METRIC(title_button_gap); METRIC(inner_border_inset);
    METRIC(controls_side); METRIC(controls_order); METRIC(title_alignment);
    METRIC(close_size); METRIC(minimize_size); METRIC(maximize_size);
    METRIC(min_thumb_length); METRIC(arrow_size); METRIC(indicator_size);
    METRIC(min_thickness); METRIC(chunk_length); METRIC(chunk_gap);
#undef METRIC
}

static void compare_resolved_parts(const rmgui_style_resolved_t *a,
    const rmgui_style_resolved_t *b, sample_t sample)
{
    rmgui_recipe_step_t x, y;
    CHECK(rmgui_skin_recipe(a, sample.target, sample.part, sample.states, -5, 7, &x) == 0);
    CHECK(rmgui_skin_recipe(b, sample.target, sample.part, sample.states, -5, 7, &y) == 0);
    CHECK(x.op == y.op && same_rect(x.source, y.source) &&
        x.image_scale == y.image_scale && x.shade_count == y.shade_count);
    CHECK(x.patch.insets.left == y.patch.insets.left && x.patch.insets.top == y.patch.insets.top &&
        x.patch.insets.right == y.patch.insets.right && x.patch.insets.bottom == y.patch.insets.bottom &&
        x.patch.tile_edges == y.patch.tile_edges && x.patch.tile_center == y.patch.tile_center &&
        x.patch.skip_center == y.patch.skip_center);
    for (int i = 0; i < x.shade_count; ++i)
        CHECK(same_color(x.color[i].literal, y.color[i].literal));
}

static rmgui_fb_t actual, expected;
static const rmgui_rect_t full = {0, 0, 176, 96};
static const rmgui_rect_t normal = {9, 7, 151, 71};

static void paint(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs, sample_t sample,
    rmgui_rect_t dst, rmgui_rect_t clip)
{
    rmgui_fb_clear(fb, (rmgui_color_t){31, 73, 113, 181});
    if (sample.target == RMGUI_SKIN_TARGET_DROPDOWN) {
        /* The widget paints the chevron in Lion's trailing well. Painting only
         * its skin part would miss a lost well after KDL decode or rebind. */
        rmgui_dropdown_paint(fb, NULL, rs, dst, clip, NULL);
    } else {
        CHECK(rmgui_skin_paint(fb, rs, sample.target, sample.part, sample.states,
            dst, clip, -5, 7) == 1);
    }
}

static void compare_paints(const rmgui_style_snapshot_t *style,
    const rmgui_skin_binding_t *a, const rmgui_skin_binding_t *b, sample_t sample, int scale)
{
    static const rmgui_rect_t boxes[] = {{9, 7, 151, 71}, {9, 7, 11, 9}};
    static const rmgui_rect_t clips[] = {{47, 19, 103, 53}, {12, 8, 5, 5}};
    rmgui_style_resolved_t x = resolve(style, a, sample, scale), y = resolve(style, b, sample, scale);
    compare_metrics(&x, &y);
    compare_resolved_parts(&x, &y, sample);
    if (sample.target == RMGUI_SKIN_TARGET_DROPDOWN) {
        rmgui_size_t u = rmgui_dropdown_measure(NULL, &x, NULL, 0);
        rmgui_size_t v = rmgui_dropdown_measure(NULL, &y, NULL, 0);
        CHECK(u.w == v.w && u.h == v.h);
    }
    for (size_t i = 0; i < COUNT(boxes); ++i) {
        for (int clipped = 0; clipped <= 1; ++clipped) {
            rmgui_rect_t clip = clipped ? clips[i] : full;
            paint(&actual, &x, sample, boxes[i], clip);
            paint(&expected, &y, sample, boxes[i], clip);
            CHECK(memcmp(actual.pixels, expected.pixels, sheet_bytes(&actual)) == 0);
        }
    }
}

static rmgui_skin_builtin_t *builtin(const rmgui_style_snapshot_t *style, int scale)
{
    rmgui_skin_builtin_t *reference = rmgui_skin_builtin_create_scaled(provider, style, scale,
        error, sizeof error);
    if (!reference) fail(error, __LINE__);
    return reference;
}

static sk_source_t *compare_generated(const rmgui_style_snapshot_t *style, int scale,
    const rmgui_skin_builtin_t *reference)
{
    sk_source_t *source = sk_source_create(style, scale, error, sizeof error);
    if (!source) fail(error, __LINE__);
    const rmgui_skin_binding_t *binding = rmgui_skin_builtin_binding(reference);
    compare_sets(&source->set, rmgui_skin_builtin_declarations(reference));
    compare_bindings(&source->binding, binding, SIZE_MAX, NULL);
    for (size_t i = 0; i < COUNT(samples); ++i)
        compare_paints(style, &source->binding, binding, samples[i], scale);
    (void)part_index(&source->binding, samples[0], scale);
    return source;
}

static void bind_recipes(sk_source_t *source, const rmgui_skin_set_t *set)
{
    if (sk_source_bind(source, set, error, sizeof error) != 0) fail(error, __LINE__);
}

static recipes_t check_rebind(sk_source_t *source, const rmgui_style_snapshot_t *style,
    const rmgui_skin_builtin_t *reference)
{
    const rmgui_skin_set_t *declarations = rmgui_skin_builtin_declarations(reference);
    const rmgui_skin_binding_t *binding = rmgui_skin_builtin_binding(reference);
    char path[80];
    (void)snprintf(path, sizeof path, "skins/%s/recipes.kdl", provider);
    stage = "shipped recipes and initial rebind";
    recipes_t original = read_recipes(path, declarations->count);
    compare_styles(&original.style, style);
    compare_sets(&original.set, declarations);
    bind_recipes(source, &original.set);
    compare_bindings(&source->binding, binding, SIZE_MAX, NULL);
    compare_sets(&source->set, declarations);
    for (size_t i = 0; i < COUNT(samples); ++i)
        compare_paints(style, &source->binding, binding, samples[i], 100);

    stage = "edited tint rebind";
    sample_t sample = samples[0];
    size_t index = part_index(binding, sample, 100);
    rmgui_skin_t edit = declarations->entries[index];
    edit.tint_kind = RMGUI_SKIN_TINT_LITERAL;
    edit.tint = (rmgui_color_t){49, 211, 109, 127};
    rmgui_skin_t *candidate = malloc(declarations->count * sizeof *candidate);
    CHECK(candidate != NULL);
    memcpy(candidate, original.entries, declarations->count * sizeof *candidate);
    candidate[index].tint_kind = edit.tint_kind;
    candidate[index].tint = edit.tint;
    rmgui_skin_set_t changes = {candidate, declarations->count};
    recipes_t edited = roundtrip_recipes(&original.style, &changes);
    bind_recipes(source, &edited.set);
    compare_sets(&source->set, declarations);
    compare_bindings(&source->binding, binding, index, &edit);
    rmgui_skin_bound_t edited_part = {&edit, binding->entries[index].sheet};
    rmgui_skin_binding_t expected_edit = {&edited_part, 1};
    compare_paints(style, &source->binding, &expected_edit, sample, 100);
    rmgui_style_resolved_t plain = resolve(style, binding, sample, 100);
    rmgui_style_resolved_t tinted = resolve(style, &source->binding, sample, 100);
    paint(&actual, &tinted, sample, normal, full);
    paint(&expected, &plain, sample, normal, full);
    CHECK(memcmp(actual.pixels, expected.pixels, sheet_bytes(&actual)) != 0);

    stage = "rejected sheet leaves the edited binding active";
    /* A late failure detects a binder that starts replacing live entries
     * before discovering a missing sheet. Do not edit borrowed active storage. */
    memcpy(candidate, original.entries, declarations->count * sizeof *candidate);
    candidate[declarations->count - 1].sheet = "missing-exported-sheet";
    recipes_t invalid = roundtrip_recipes(&original.style, &changes);
    error[0] = '\0';
    CHECK(sk_source_bind(source, &invalid.set, error, sizeof error) != 0 && error[0] != '\0');
    compare_sets(&source->set, declarations);
    compare_bindings(&source->binding, binding, index, &edit);
    compare_paints(style, &source->binding, &expected_edit, sample, 100);
    free_recipes(&invalid);
    free(candidate);
    free_recipes(&original);
    return edited;
}

static void check_palette(const rmgui_style_snapshot_t *light, const sk_source_t *base,
    int accent, int scale)
{
    const int is_lion = strcmp(provider, "lion") == 0;
    const int is_remix = strcmp(provider, "remix") == 0;
    static const sample_t accent_samples[] = {
        SAMPLE(SLIDER, FILL, 0), SAMPLE(TAB, FACE, RMGUI_STYLE_STATE_SELECTED), SAMPLE(WINDOW, TITLE, 0)
    };
    static const sample_t panel_samples[] = {
        SAMPLE(BUTTON, FACE, 0), SAMPLE(BUTTON, FACE, RMGUI_STYLE_STATE_DISABLED), SAMPLE(CONTEXT_MENU, FACE, 0)
    };
    size_t variant = is_remix ? 0 : is_lion ? 1 : 2;
    sample_t sample = accent ? accent_samples[variant] : panel_samples[variant];
    rmgui_style_snapshot_t edited = *light;
    rmgui_color_t *role = accent ? &edited.colors.accent : &edited.colors.panel;
    role->r ^= 127;
    role->g ^= 63;
    role->b ^= 191;
    role->a ^= 127;
    rmgui_skin_builtin_t *reference = builtin(&edited, scale);
    sk_source_t *changed = compare_generated(&edited, scale, reference);
    const rmgui_skin_bound_t *a = &base->binding.entries[part_index(&base->binding, sample, 100)];
    const rmgui_skin_bound_t *b = &changed->binding.entries[part_index(&changed->binding, sample, 100)];
    const rmgui_skin_t *d = b->declaration;
    CHECK(d->tint_kind == RMGUI_SKIN_TINT_NONE ||
        (d->tint_kind == RMGUI_SKIN_TINT_LITERAL && same_color(d->tint, (rmgui_color_t){255, 255, 255, 255})));
    CHECK(!same_pixels(a, b));

    /* Hold the runtime role lookup constant: this change must come from new
     * texels. Changing lookup on the same baked pixels must not tint them again. */
    rmgui_style_resolved_t before = resolve(light, &base->binding, sample, 100);
    rmgui_style_resolved_t after = resolve(light, &changed->binding, sample, 100);
    paint(&actual, &before, sample, normal, full);
    paint(&expected, &after, sample, normal, full);
    CHECK(memcmp(actual.pixels, expected.pixels, sheet_bytes(&actual)) != 0);
    after = resolve(&edited, &changed->binding, sample, 100);
    paint(&actual, &after, sample, normal, full);
    CHECK(memcmp(actual.pixels, expected.pixels, sheet_bytes(&actual)) == 0);
    sk_source_destroy(changed);
    rmgui_skin_builtin_destroy(reference);
}
#undef SAMPLE

static void check_bake(const rmgui_style_snapshot_t *style, int scale)
{
    rmgui_skin_builtin_t *reference = builtin(style, scale);
    const rmgui_skin_set_t *set = rmgui_skin_builtin_declarations(reference);
    const rmgui_skin_binding_t *binding = rmgui_skin_builtin_binding(reference);
    recipes_t baked = read_recipes("baked/recipes.kdl", set->count);
    compare_styles(&baked.style, style);
    compare_sets(&baked.set, set);
    for (size_t i = 0; i < binding->count; ++i) {
        const rmgui_skin_bound_t *entry = &binding->entries[i];
        size_t j;
        for (j = 0; j < i; ++j)
            if (strcmp(binding->entries[j].declaration->sheet, entry->declaration->sheet) == 0) break;
        if (j != i) continue;
        char path[80];
        (void)snprintf(path, sizeof path, "baked/%s.rgba", entry->declaration->sheet);
        FILE *file = open_file(path);
        size_t size = sheet_bytes(entry->sheet);
        for (size_t offset = 0; offset < size;) {
            uint8_t bytes[4096];
            size_t length = size - offset < sizeof bytes ? size - offset : sizeof bytes;
            CHECK(fread(bytes, 1, length, file) == length);
            CHECK(memcmp(bytes, entry->sheet->pixels + offset, length) == 0);
            offset += length;
        }
        CHECK(fgetc(file) == EOF && !ferror(file));
        CHECK(fclose(file) == 0);
    }
    free_recipes(&baked);

    /* The same files as data: recipes, the manifest bake printed, raw sheets. */
    stage = "standalone bake loaded as a skin pack";
    rmgui_skin_sheet_t rows[3];
    rmgui_skin_pack_bytes_t bytes[3];
    size_t recipes_size, manifest_size;
    char *recipes = read_kdl("baked/recipes.kdl", &recipes_size);
    char *manifest = read_kdl("sheets.kdl", &manifest_size);
    CHECK(rmgui_skin_builtin_sheets(reference, rows, COUNT(rows)) == COUNT(rows));
    for (size_t i = 0; i < COUNT(rows); ++i) {
        char path[80];
        size_t size;
        (void)snprintf(path, sizeof path, "baked/%s.rgba", rows[i].name);
        bytes[i] = (rmgui_skin_pack_bytes_t){rows[i].name, read_file(path, &size, LONG_MAX), size};
    }
    rmgui_skin_pack_t *pack = rmgui_skin_pack_load(recipes, recipes_size, manifest, manifest_size,
        0, bytes, COUNT(bytes), error, sizeof error);
    if (!pack) fail(error, __LINE__);
    compare_styles(rmgui_skin_pack_style(pack), style);
    compare_bindings(rmgui_skin_pack_binding(pack), binding, SIZE_MAX, NULL);
    for (size_t i = 0; i < COUNT(samples); ++i)
        compare_paints(style, rmgui_skin_pack_binding(pack), binding, samples[i], scale);
    rmgui_skin_pack_destroy(pack);
    for (size_t i = 0; i < COUNT(bytes); ++i) free((void *)bytes[i].bytes);
    free(manifest);
    free(recipes);
    rmgui_skin_builtin_destroy(reference);
}

int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    provider = argv[1];
    stage = "standalone input";
    char *end;
    long bake_scale = strtol(argv[2], &end, 10);
    CHECK(*end == '\0' && bake_scale > 125 && bake_scale < 150);
    const int fractional = (int)bake_scale;
    CHECK(strcmp(sk_artwork.name, provider) == 0);
    rmgui_style_snapshot_t light = read_style("light.kdl"), dark = read_style("dark.kdl");
    CHECK(!same_color(light.colors.background, dark.colors.background));
    CHECK(rmgui_fb_alloc(&actual, full.w, full.h) == 0);
    CHECK(rmgui_fb_alloc(&expected, full.w, full.h) == 0);

    stage = "light, nominal native tier";
    rmgui_skin_builtin_t *reference = builtin(&light, 100);
    sk_source_t *source = compare_generated(&light, 100, reference);
    stage = "independent accent edit, fractional native tier";
    check_palette(&light, source, 1, fractional);
    stage = "independent panel edit";
    check_palette(&light, source, 0, 100);
    recipes_t active = check_rebind(source, &light, reference);
    sk_source_destroy(source);
    free_recipes(&active);
    rmgui_skin_builtin_destroy(reference);

    stage = "dark, native tier boundaries";
    const int scales[] = {50, 125, 175, 400};
    for (size_t i = 0; i < COUNT(scales); ++i) {
        reference = builtin(&dark, scales[i]);
        source = compare_generated(&dark, scales[i], reference);
        sk_source_destroy(source);
        rmgui_skin_builtin_destroy(reference);
    }
    stage = "standalone bake of dark style, fractional native tier";
    check_bake(&dark, fractional);

    rmgui_fb_free(&expected);
    rmgui_fb_free(&actual);
    printf("package-skins: %s: light 100, dark 50/125/175/400, accent %d, panel 100, "
           "%zu states, KDL edits, CLI sheet and skin pack load parity PASS\n", provider, fractional, COUNT(samples));
    return 0;
}
