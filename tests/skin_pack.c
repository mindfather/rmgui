#include <rmgui/rmgui.h>

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "skin-pack: FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define WIDTH 96
#define HEIGHT 80
#define FRAME_BYTES ((size_t)WIDTH * HEIGHT * 4)

static const char *const names[] = {"experience", "lion", "flat-hairline", "remix"};
static const int scales[] = {100, 50, 137, 175, 400};
static void *blocks[256];
static size_t allocation_calls, fail_at = SIZE_MAX, live_blocks;
static uint32_t digest = 2166136261u;
static unsigned char actual_pixels[FRAME_BYTES], expected_pixels[FRAME_BYTES];
static rmgui_fb_t actual = {WIDTH, HEIGHT, actual_pixels};
static rmgui_fb_t expected = {WIDTH, HEIGHT, expected_pixels};
static const rmgui_rect_t all = {0, 0, WIDTH, HEIGHT};
static char error[RMGUI_STYLE_ERROR_CAP];

void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);

static int block_index(void *pointer)
{
    if (pointer != NULL)
        for (size_t i = 0; i < COUNT(blocks); ++i)
            if (blocks[i] == pointer) return (int)i;
    return -1;
}

static void track(void *pointer)
{
    if (pointer == NULL) return;
    for (size_t i = 0; i < COUNT(blocks); ++i)
        if (blocks[i] == NULL) {
            blocks[i] = pointer;
            ++live_blocks;
            return;
        }
    CHECK(0 && "allocation tracking capacity");
}

static void untrack(int index)
{
    if (index < 0) return;
    blocks[index] = NULL;
    --live_blocks;
}

void *__wrap_malloc(size_t bytes)
{
    if (++allocation_calls == fail_at) return NULL;
    void *pointer = __real_malloc(bytes);
    track(pointer);
    return pointer;
}

void *__wrap_calloc(size_t count, size_t bytes)
{
    if (++allocation_calls == fail_at) return NULL;
    void *pointer = __real_calloc(count, bytes);
    track(pointer);
    return pointer;
}

void *__wrap_realloc(void *pointer, size_t bytes)
{
    int index = block_index(pointer);
    if (++allocation_calls == fail_at) return NULL;
    void *result = __real_realloc(pointer, bytes);
    if (result != NULL || bytes == 0) untrack(index);
    track(result);
    return result;
}

void __wrap_free(void *pointer)
{
    untrack(block_index(pointer));
    __real_free(pointer);
}

/* FNV-1a over little-endian 32-bit words, then the tail bytes. */
static uint32_t hash_bytes(uint32_t hash, const void *bytes, size_t length)
{
    const unsigned char *p = bytes;
    size_t i = 0;
    for (; i + 4 <= length; i += 4)
        hash = (hash ^ ((uint32_t)p[i] | (uint32_t)p[i + 1] << 8 |
            (uint32_t)p[i + 2] << 16 | (uint32_t)p[i + 3] << 24)) * 16777619u;
    for (; i < length; ++i) hash = (hash ^ p[i]) * 16777619u;
    return hash;
}

static void *copy(const void *bytes, size_t size)
{
    void *out = malloc(size ? size : 1);
    CHECK(out != NULL);
    memcpy(out, bytes, size);
    return out;
}

/* A pack as it would arrive from storage: owned texts and owned sheet bytes. */
typedef struct {
    char *recipes, *manifest;
    size_t recipes_length, manifest_length;
    rmgui_skin_sheet_t sheets[RMGUI_SKIN_MAX_SHEETS];
    rmgui_skin_pack_bytes_t bytes[RMGUI_SKIN_MAX_SHEETS];
    size_t count;
} pack_data_t;

static size_t sheet_bytes(const rmgui_skin_sheet_t *sheet)
{
    return (size_t)sheet->width * (size_t)sheet->height * 4u;
}

static char *encode_recipes(const rmgui_style_snapshot_t *style, const rmgui_skin_set_t *set,
    size_t *length)
{
    size_t size = rmgui_style_encode_with_assets_kdl(style, NULL, set, NULL, 0);
    CHECK(size > 0 && size <= RMGUI_STYLE_DEFAULT_MAX_BYTES);
    char *text = malloc(size + 1);
    CHECK(text != NULL && rmgui_style_encode_with_assets_kdl(style, NULL, set, text, size + 1) == size);
    *length = size;
    return text;
}

static char *encode_manifest(const rmgui_skin_sheet_t *sheets, size_t count, size_t *length)
{
    size_t size = rmgui_skin_pack_encode_sheets_kdl(sheets, count, NULL, 0);
    CHECK(size > 0);
    char *text = malloc(size + 1);
    CHECK(text != NULL && rmgui_skin_pack_encode_sheets_kdl(sheets, count, text, size + 1) == size);
    *length = size;
    return text;
}

/* Built-in recipes are schema-4 objects, without skin rows, within 80 columns. */
static void check_readable(const char *text, size_t length)
{
    size_t column = 0;
    CHECK(strncmp(text, "schema 4\n", 9) == 0 && strstr(text, "\n    skin ") == NULL);
    for (size_t i = 0; i < length; ++i) {
        column = text[i] == '\n' ? 0 : column + 1;
        CHECK(column <= 80);
    }
}

static pack_data_t export_pack(const rmgui_skin_builtin_t *owner, const rmgui_style_snapshot_t *style)
{
    pack_data_t data = {0};
    data.recipes = encode_recipes(style, rmgui_skin_builtin_declarations(owner), &data.recipes_length);
    check_readable(data.recipes, data.recipes_length);
    data.count = rmgui_skin_builtin_sheets(owner, data.sheets, COUNT(data.sheets));
    CHECK(data.count == 3);
    data.manifest = encode_manifest(data.sheets, data.count, &data.manifest_length);
    for (size_t i = 0; i < data.count; ++i) {
        size_t size = sheet_bytes(&data.sheets[i]);
        data.bytes[i] = (rmgui_skin_pack_bytes_t){data.sheets[i].name,
            copy(data.sheets[i].pixels, size), size};
    }
    return data;
}

static void free_pack_data(pack_data_t *data)
{
    for (size_t i = 0; i < data->count; ++i) free((void *)data->bytes[i].bytes);
    free(data->recipes);
    free(data->manifest);
}

static rmgui_skin_pack_t *load(const pack_data_t *data)
{
    rmgui_skin_pack_t *pack = rmgui_skin_pack_load(data->recipes, data->recipes_length,
        data->manifest, data->manifest_length, 0, data->bytes, data->count, error, sizeof error);
    if (pack == NULL) fprintf(stderr, "skin-pack: load refused: %s\n", error);
    CHECK(pack != NULL && error[0] == '\0');
    return pack;
}

static rmgui_style_class_t class_for(unsigned target)
{
    static const rmgui_style_class_t classes[RMGUI_SKIN_TARGET_COUNT] = {
        RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_DROPDOWN,
        RMGUI_STYLE_CLASS_SLIDER, RMGUI_STYLE_CLASS_CHOICE,
        RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_CLASS_TEXT_FIELD,
        RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_CLASS_WINDOW,
        RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_CLASS_PROGRESS,
        RMGUI_STYLE_CLASS_SCROLLBAR, RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_CLASS_WINDOW
    };
    CHECK(target < RMGUI_SKIN_TARGET_COUNT);
    return classes[target];
}

static void ground(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            unsigned char *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
            p[0] = (unsigned char)(17 + x * 3);
            p[1] = (unsigned char)(29 + y * 5);
            p[2] = (unsigned char)(x + y * 7);
            p[3] = (unsigned char)(90 + (x + y) % 160);
        }
}

static int paint(rmgui_fb_t *fb, const rmgui_style_snapshot_t *style,
    const rmgui_skin_binding_t *binding, const rmgui_skin_t *entry, int scale)
{
    rmgui_style_resolved_t resolved;
    CHECK(rmgui_style_resolve_with_skins(style, binding, class_for(entry->target),
        entry->states, 16, scale, &resolved) == 0);
    ground(fb);
    return rmgui_skin_paint(fb, &resolved, (rmgui_skin_target_t)entry->target,
        (rmgui_skin_part_t)entry->part, entry->states, (rmgui_rect_t){3, 5, 89, 69}, all, -7, 11);
}

static int same_declaration(const rmgui_skin_t *a, const rmgui_skin_t *b)
{
    return strcmp(a->sheet, b->sheet) == 0 &&
        a->source.x == b->source.x && a->source.y == b->source.y &&
        a->source.w == b->source.w && a->source.h == b->source.h &&
        a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom &&
        a->tier_percent == b->tier_percent && a->target == b->target && a->part == b->part &&
        a->states == b->states && a->mode == b->mode && a->tile_edges == b->tile_edges &&
        a->tile_center == b->tile_center && a->skip_center == b->skip_center &&
        a->tint_kind == b->tint_kind && a->tint_role == b->tint_role &&
        memcmp(&a->tint, &b->tint, sizeof a->tint) == 0;
}

/* The pack must reproduce the built-in exactly: declarations, sheet
 * texels, the canonical documents and every part painted at its tier and at
 * the export scale. */
static void check_parity(const char *name, const rmgui_style_snapshot_t *style, int scale)
{
    rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create_scaled(name, style, scale, error, sizeof error);
    CHECK(owner != NULL);
    pack_data_t data = export_pack(owner, style);
    digest = hash_bytes(digest, data.recipes, data.recipes_length);
    digest = hash_bytes(digest, data.manifest, data.manifest_length);
    for (size_t i = 0; i < data.count; ++i)
        digest = hash_bytes(digest, data.bytes[i].bytes, data.bytes[i].size);

    size_t before = allocation_calls;
    rmgui_skin_pack_t *pack = load(&data);
    CHECK(allocation_calls == before + 1);

    const rmgui_skin_set_t *set = rmgui_skin_pack_declarations(pack);
    const rmgui_skin_binding_t *binding = rmgui_skin_pack_binding(pack);
    const rmgui_skin_binding_t *reference = rmgui_skin_builtin_binding(owner);
    const rmgui_style_snapshot_t *pack_style = rmgui_skin_pack_style(pack);
    CHECK(set->count > 0 && set->count == reference->count && binding->count == set->count);
    for (size_t i = 0; i < set->count; ++i) {
        const rmgui_skin_bound_t *x = &binding->entries[i], *y = &reference->entries[i];
        CHECK(x->declaration == &set->entries[i]);
        CHECK(same_declaration(x->declaration, y->declaration));
        CHECK(x->sheet->width == y->sheet->width && x->sheet->height == y->sheet->height);
        CHECK(x->sheet->pixels != y->sheet->pixels);
    }

    size_t length;
    char *text = encode_recipes(pack_style, set, &length);
    CHECK(length == data.recipes_length && memcmp(text, data.recipes, length) == 0);
    free(text);
    rmgui_skin_sheet_t rows[RMGUI_SKIN_MAX_SHEETS];
    CHECK(rmgui_skin_pack_sheets(pack, rows, COUNT(rows)) == data.count);
    for (size_t i = 0; i < data.count; ++i) {
        CHECK(strcmp(rows[i].name, data.sheets[i].name) == 0);
        CHECK(rows[i].pixels == data.bytes[i].bytes);
    }
    text = encode_manifest(rows, data.count, &length);
    CHECK(length == data.manifest_length && memcmp(text, data.manifest, length) == 0);
    free(text);

    /* Every part at its own tier; every fourth also resampled to the export scale. */
    for (size_t i = 0; i < reference->count; ++i) {
        const rmgui_skin_t *entry = reference->entries[i].declaration;
        int paint_scales[2] = {entry->tier_percent, scale};
        for (size_t s = 0; s < (entry->tier_percent == scale || i % 4 ? 1u : 2u); ++s) {
            int a = paint(&expected, style, reference, entry, paint_scales[s]);
            int b = paint(&actual, pack_style, binding, entry, paint_scales[s]);
            CHECK(a == b && memcmp(actual_pixels, expected_pixels, FRAME_BYTES) == 0);
        }
    }
    rmgui_skin_pack_destroy(pack);
    free_pack_data(&data);
    rmgui_skin_builtin_destroy(owner);
}

static void parity(void)
{
    /* Each built-in at every scale with the default roles; with its light
     * scheme at the nominal and a fractional native tier. */
    for (size_t style_index = 0; style_index < 2; ++style_index)
        for (size_t i = 0; i < COUNT(names); ++i) {
            rmgui_style_snapshot_t style = *rmgui_style_builtin();
            if (style_index)
                CHECK(rmgui_style_scheme_apply(&style, i == 1 ? RMGUI_STYLE_SCHEME_AQUA :
                    RMGUI_STYLE_SCHEME_AERO) == 0);
            for (size_t s = 0; s < (style_index ? 3u : COUNT(scales)); s += style_index ? 2u : 1u)
                check_parity(names[i], &style, scales[s]);
        }
}

static void expect_refused(const char *recipes, size_t recipes_length,
    const char *manifest, size_t manifest_length, size_t max_bytes,
    const rmgui_skin_pack_bytes_t *bytes, size_t count, const char *needle)
{
    size_t blocks_before = live_blocks;
    memset(error, 0x5a, sizeof error);
    CHECK(rmgui_skin_pack_load(recipes, recipes_length, manifest, manifest_length, max_bytes,
        bytes, count, error, sizeof error) == NULL);
    CHECK(memchr(error, '\0', sizeof error) != NULL && error[0] != '\0');
    if (strstr(error, needle) == NULL)
        fprintf(stderr, "skin-pack: expected \"%s\" in \"%s\"\n", needle, error);
    CHECK(strstr(error, needle) != NULL);
    CHECK(live_blocks == blocks_before);
}

static void refuse_manifest(const pack_data_t *data, const char *manifest, const char *needle)
{
    expect_refused(data->recipes, data->recipes_length, manifest, strlen(manifest), 0,
        data->bytes, data->count, needle);
}

static void refuse_bytes(const pack_data_t *data, const rmgui_skin_pack_bytes_t *bytes,
    size_t count, const char *needle)
{
    expect_refused(data->recipes, data->recipes_length, data->manifest,
        data->manifest_length, 0, bytes, count, needle);
}

/* The exported manifest with row `index` replaced by `row`. */
static const char *row_manifest(const pack_data_t *data, size_t index, const char *row)
{
    static char text[4096];
    size_t at = (size_t)snprintf(text, sizeof text, "schema 3\n");
    for (size_t i = 0; i < data->count; ++i) {
        const rmgui_skin_sheet_t *s = &data->sheets[i];
        if (i == index) at += (size_t)snprintf(text + at, sizeof text - at, "%s\n", row);
        else at += (size_t)snprintf(text + at, sizeof text - at,
            "sheet \"%s\" tier=%d width=%d height=%d bytes=%zu\n",
            s->name, s->tier_percent, s->width, s->height, sheet_bytes(s));
        CHECK(at < sizeof text);
    }
    return text;
}

/* Row 1 of the manifest with its fields set; INT_MIN keeps the exported value. */
static const char *with_row(const pack_data_t *data, const char *name, int tier, int width,
    int height, long long bytes, const char *extra)
{
    const rmgui_skin_sheet_t *s = &data->sheets[1];
    char row[512];
    if (tier == INT_MIN) tier = s->tier_percent;
    if (width == INT_MIN) width = s->width;
    if (height == INT_MIN) height = s->height;
    if (bytes == LLONG_MIN) bytes = (long long)width * height * 4;
    (void)snprintf(row, sizeof row, "sheet %s tier=%d width=%d height=%d bytes=%lld%s",
        name, tier, width, height, bytes, extra);
    return row_manifest(data, 1, row);
}

#define K INT_MIN
#define KB LLONG_MIN
static void refusals(void)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create("lion", &style, error, sizeof error);
    CHECK(owner != NULL);
    pack_data_t data = export_pack(owner, &style);
    const rmgui_skin_sheet_t *s = &data.sheets[1];
    rmgui_skin_pack_bytes_t bytes[RMGUI_SKIN_MAX_SHEETS + 1];
    char text[8192];
    size_t at, length;
    CHECK(strcmp(s->name, "lion-150") == 0);

    /* The documents. */
    expect_refused(NULL, 0, data.manifest, data.manifest_length, 0, data.bytes, 3,
        "recipes: missing or oversized");
    expect_refused(data.recipes, data.recipes_length, NULL, 0, 0, data.bytes, 3,
        "sheets: missing or oversized");
    expect_refused(data.recipes, data.recipes_length, data.manifest, data.manifest_length,
        data.recipes_length - 1, data.bytes, 3, "recipes: missing or oversized");
    expect_refused(data.recipes, data.recipes_length / 2, data.manifest,
        data.manifest_length, 0, data.bytes, 3, "recipes: line ");
    char *plain = encode_recipes(&style, NULL, &length);
    char *padded = malloc(length + 9);
    CHECK(padded != NULL);
    memcpy(padded, "schema 3\n", 9);
    memset(padded + 9, '\n', length);
    expect_refused(plain, length, padded, length + 9, length, NULL, 0, "sheets: missing or oversized");
    free(padded);
    free(plain);
    refuse_manifest(&data, "", "sheets: missing or mismatched schema");
    refuse_manifest(&data, data.manifest + strlen("schema 3\n"), "sheets: missing or mismatched schema");
    (void)snprintf(text, sizeof text, "schema 2\n%s", data.manifest + strlen("schema 3\n"));
    refuse_manifest(&data, text, "sheets: missing or mismatched schema");

    /* Rows. */
    (void)snprintf(text, sizeof text, "sheet \"lion-150\" tier=%d width=%d height=%d",
        s->tier_percent, s->width, s->height);
    refuse_manifest(&data, row_manifest(&data, 1, text), "incomplete sheet row");
    refuse_manifest(&data, with_row(&data, "\"lion-150\"", K, K, K, KB, " tier=150"), "duplicate declaration");
    refuse_manifest(&data, with_row(&data, "\"lion-150\"", K, K, K, KB, " depth=1"), "property not permitted here");
    (void)snprintf(text, sizeof text, "sheet \"lion-150\" tier=\"150\" width=%d height=%d bytes=%zu",
        s->width, s->height, sheet_bytes(s));
    refuse_manifest(&data, row_manifest(&data, 1, text), "sheet tier requires an integer");
    static const char *const bad_names[] = {"\"Lion-150\"", "\"1ion\"", "\"\"", "\"li on\"", "\"lion_150\""};
    for (size_t i = 0; i < COUNT(bad_names); ++i)
        refuse_manifest(&data, with_row(&data, bad_names[i], K, K, K, KB, ""), "invalid sheet identifier");
    refuse_manifest(&data, with_row(&data, "150", K, K, K, KB, ""), "sheet requires one name");
    refuse_manifest(&data, with_row(&data, "\"lion-150\" \"b\"", K, K, K, KB, ""), "sheet requires one name");
    static const int bad_geometry[][3] = {
        {49, K, K}, {401, K, K}, {-1, K, K}, {K, 0, K}, {K, 4097, K}, {K, K, 0}, {K, K, 4097}, {K, -2, -2}
    };
    for (size_t i = 0; i < COUNT(bad_geometry); ++i)
        refuse_manifest(&data, with_row(&data, "\"lion-150\"", bad_geometry[i][0], bad_geometry[i][1],
            bad_geometry[i][2], KB, ""), "invalid sheet tier, size or byte count");
    for (int delta = -4; delta <= 4; delta += 8)
        refuse_manifest(&data, with_row(&data, "\"lion-150\"", K, K, K,
            (long long)sheet_bytes(s) + delta, ""), "invalid sheet tier, size or byte count");
    refuse_manifest(&data, with_row(&data, "\"lion\"", K, K, K, KB, ""), "duplicate sheet lion");
    refuse_manifest(&data, with_row(&data, "\"lion-150\"", K, K, K, KB, " { child 1 }"), "sheet rows take no children");
    refuse_manifest(&data, row_manifest(&data, 1, "scheme \"aqua\""), "unknown manifest node scheme");
    at = (size_t)snprintf(text, sizeof text, "schema 3\n");
    for (int i = 0; i <= RMGUI_SKIN_MAX_SHEETS; ++i)
        at += (size_t)snprintf(text + at, sizeof text - at, "sheet \"s%d\" tier=100 width=1 height=1 bytes=4\n", i);
    CHECK(at < sizeof text);
    refuse_manifest(&data, text, "too many sheets");

    /* Rows against declarations. */
    refuse_manifest(&data, with_row(&data, "\"lion-150\"", 151, K, K, KB, ""),
        "declaration tier differs from sheet lion-150");
    memcpy(bytes, data.bytes, sizeof data.bytes[0] * data.count);
    bytes[1].name = "lion-151";
    const char *renamed = with_row(&data, "\"lion-151\"", K, K, K, KB, "");
    expect_refused(data.recipes, data.recipes_length, renamed, strlen(renamed), 0, bytes, 3,
        "declaration names a sheet missing from the manifest lion-150");
    memcpy(bytes, data.bytes, sizeof data.bytes[0] * data.count);
    bytes[1].size -= (size_t)s->width * 4u;
    const char *shorter = with_row(&data, "\"lion-150\"", K, K, s->height - 1, KB, "");
    expect_refused(data.recipes, data.recipes_length, shorter, strlen(shorter), 0, bytes, 3,
        "skin source exceeds sheet bounds");

    /* Byte strings. */
    refuse_bytes(&data, data.bytes, 2, "sheet byte strings do not match the manifest");
    memcpy(bytes, data.bytes, sizeof data.bytes[0] * data.count);
    bytes[3] = bytes[0];
    refuse_bytes(&data, bytes, 4, "sheet byte strings do not match the manifest");
    refuse_bytes(&data, NULL, 3, "missing sheet byte strings");
    memcpy(bytes, data.bytes, sizeof data.bytes[0] * data.count);
    bytes[2].name = NULL;
    refuse_bytes(&data, bytes, 3, "missing byte string for sheet lion-200");
    memcpy(bytes, data.bytes, sizeof data.bytes[0] * data.count);
    bytes[2].name = bytes[0].name;
    refuse_bytes(&data, bytes, 3, "duplicate byte string for sheet lion");
    for (int delta = -1; delta <= 1; delta += 2) {
        memcpy(bytes, data.bytes, sizeof data.bytes[0] * data.count);
        bytes[1].size = delta < 0 ? bytes[1].size - 1 : bytes[1].size + 1;
        refuse_bytes(&data, bytes, 3, "byte string size differs from manifest for sheet lion-150");
    }
    memcpy(bytes, data.bytes, sizeof data.bytes[0] * data.count);
    bytes[0].bytes = NULL;
    refuse_bytes(&data, bytes, 3, "byte string size differs from manifest for sheet lion");

    /* Bounded diagnostics: never past the capacity, always terminated. */
    for (size_t capacity = 0; capacity <= 24; ++capacity) {
        char small[32];
        memset(small, 0x5a, sizeof small);
        CHECK(rmgui_skin_pack_load(data.recipes, data.recipes_length, "schema 2\n", 9, 0,
            data.bytes, 3, small + 1, capacity) == NULL);
        CHECK((unsigned char)small[0] == 0x5a && (unsigned char)small[capacity + 1] == 0x5a);
        if (capacity) CHECK(memchr(small + 1, '\0', capacity) != NULL);
        if (capacity > 1) CHECK(small[1] == 's');
    }
    CHECK(rmgui_skin_pack_load(NULL, 0, NULL, 0, 0, NULL, 0, NULL, 0) == NULL);

    /* The one allocation fails cleanly; the caller's bytes are untouched. */
    uint32_t before = hash_bytes(2166136261u, data.bytes[0].bytes, data.bytes[0].size);
    fail_at = allocation_calls + 1;
    refuse_bytes(&data, data.bytes, 3, "skin pack allocation failed");
    fail_at = SIZE_MAX;
    CHECK(hash_bytes(2166136261u, data.bytes[0].bytes, data.bytes[0].size) == before);
    rmgui_skin_pack_destroy(load(&data));

    free_pack_data(&data);
    rmgui_skin_builtin_destroy(owner);
}
#undef K
#undef KB

static void edges(void)
{
    rmgui_skin_sheet_t rows[4] = {
        {"a", 100, 1, 1, NULL}, {"b-2", 400, 4096, 4096, NULL}, {"c", 50, 7, 3, NULL}, {0}
    };
    char text[256];
    static const char expected_text[] =
        "schema 3\n"
        "sheet \"a\" tier=100 width=1 height=1 bytes=4\n"
        "sheet \"b-2\" tier=400 width=4096 height=4096 bytes=67108864\n"
        "sheet \"c\" tier=50 width=7 height=3 bytes=84\n";
    CHECK(rmgui_skin_pack_encode_sheets_kdl(rows, 3, text, sizeof text) == strlen(expected_text));
    CHECK(strcmp(text, expected_text) == 0);
    CHECK(rmgui_skin_pack_encode_sheets_kdl(rows, 3, text, 12) == strlen(expected_text));
    CHECK(strcmp(text, "schema 3\nsh") == 0);
    CHECK(rmgui_skin_pack_encode_sheets_kdl(rows, 0, text, sizeof text) == 9 && strcmp(text, "schema 3\n") == 0);
    static const rmgui_skin_sheet_t invalid[] = {
        {NULL, 100, 1, 1, NULL}, {"A", 100, 1, 1, NULL}, {"a b", 100, 1, 1, NULL},
        {"9", 100, 1, 1, NULL}, {"e", 49, 1, 1, NULL}, {"e", 401, 1, 1, NULL},
        {"e", 100, 0, 1, NULL}, {"e", 100, 1, 4097, NULL}, {"d", 100, 1, 1, NULL}
    };
    for (size_t i = 0; i < COUNT(invalid); ++i) {
        rows[3] = invalid[i];
        memset(text, 'x', sizeof text);
        size_t size = rmgui_skin_pack_encode_sheets_kdl(rows, 4, text, sizeof text);
        /* Only the last row is valid: it is distinct from the others. */
        CHECK(i + 1 == COUNT(invalid) ? size > 0 : size == 0 && text[0] == '\0');
    }
    rows[3] = rows[0];
    CHECK(rmgui_skin_pack_encode_sheets_kdl(rows, 4, text, sizeof text) == 0);
    CHECK(rmgui_skin_pack_encode_sheets_kdl(NULL, 1, text, sizeof text) == 0);
    rmgui_skin_sheet_t many[RMGUI_SKIN_MAX_SHEETS + 1];
    char many_names[RMGUI_SKIN_MAX_SHEETS + 1][8];
    for (size_t i = 0; i < COUNT(many); ++i) {
        (void)snprintf(many_names[i], sizeof many_names[i], "s%zu", i);
        many[i] = (rmgui_skin_sheet_t){many_names[i], 100, 1, 1, NULL};
    }
    CHECK(rmgui_skin_pack_encode_sheets_kdl(many, RMGUI_SKIN_MAX_SHEETS, NULL, 0) > 0);
    CHECK(rmgui_skin_pack_encode_sheets_kdl(many, RMGUI_SKIN_MAX_SHEETS + 1, NULL, 0) == 0);

    size_t before = allocation_calls;
    CHECK(rmgui_skin_pack_style(NULL) == NULL && rmgui_skin_pack_declarations(NULL) == NULL);
    CHECK(rmgui_skin_pack_binding(NULL) == NULL && rmgui_skin_pack_sheets(NULL, rows, 4) == 0);
    CHECK(rmgui_skin_builtin_sheets(NULL, rows, 4) == 0);
    rmgui_skin_pack_destroy(NULL);
    CHECK(allocation_calls == before);

    /* Built-in rows: tier order, the declarations' names, the bound sheets. */
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create_scaled("remix", &style, 137, error, sizeof error);
    CHECK(owner != NULL);
    rows[0].name = "unchanged";
    CHECK(rmgui_skin_builtin_sheets(owner, NULL, 4) == 3 && rmgui_skin_builtin_sheets(owner, rows, 0) == 3);
    CHECK(strcmp(rows[0].name, "unchanged") == 0);
    CHECK(rmgui_skin_builtin_sheets(owner, rows, 1) == 3 && strcmp(rows[0].name, "remix") == 0);
    CHECK(rmgui_skin_builtin_sheets(owner, rows + 1, 3) == 3);
    CHECK(rows[1].tier_percent == 100 && rows[2].tier_percent == 137 && rows[3].tier_percent == 200);
    CHECK(strcmp(rows[1].name, "remix") == 0 && strcmp(rows[2].name, "remix-150") == 0 &&
        strcmp(rows[3].name, "remix-200") == 0);
    const rmgui_skin_binding_t *binding = rmgui_skin_builtin_binding(owner);
    for (size_t i = 0; i < binding->count; ++i) {
        const rmgui_skin_bound_t *entry = &binding->entries[i];
        size_t j = 1;
        while (j < 4 && strcmp(rows[j].name, entry->declaration->sheet) != 0) ++j;
        CHECK(j < 4 && rows[j].pixels == entry->sheet->pixels &&
            rows[j].tier_percent == entry->declaration->tier_percent);
        CHECK(rows[j].width == entry->sheet->width && rows[j].height == entry->sheet->height);
    }

    /* A style without skins and an empty manifest is a valid, empty pack. */
    size_t length;
    char *recipes = encode_recipes(&style, NULL, &length);
    rmgui_skin_pack_t *pack = rmgui_skin_pack_load(recipes, length, "schema 3\n", 9, 0, NULL, 0,
        error, sizeof error);
    CHECK(pack != NULL && rmgui_skin_pack_declarations(pack)->count == 0 &&
        rmgui_skin_pack_binding(pack)->count == 0 && rmgui_skin_pack_sheets(pack, NULL, 0) == 0);
    rmgui_skin_pack_destroy(pack);
    free(recipes);
    rmgui_skin_builtin_destroy(owner);
}

static uint32_t rng = 0x2545f491u;

static uint32_t next(void)
{
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

static void mutate(char *text, size_t *length, size_t capacity)
{
    static const char alphabet[] = "0123456789-\"= \n{};/abelrsty";
    size_t at = *length ? next() % *length : 0;
    switch (next() % 6) {
    case 0: case 1: /* Keep the grammar, change a number. */
        for (size_t i = 0; i < *length; ++i) {
            size_t p = (at + i) % *length;
            if (text[p] >= '0' && text[p] <= '9') { text[p] = (char)('0' + next() % 10); return; }
        }
        return;
    case 2:
        if (*length) text[at] = alphabet[next() % (sizeof alphabet - 1)];
        return;
    case 3:
        if (*length) { memmove(text + at, text + at + 1, *length - at - 1); --*length; }
        return;
    case 4:
        if (*length < capacity) {
            memmove(text + at + 1, text + at, *length - at);
            text[at] = alphabet[next() % (sizeof alphabet - 1)];
            ++*length;
        }
        return;
    default:
        *length = at;
        return;
    }
}

/* Whatever is accepted must be internally consistent and paintable. */
static void check_accepted(const rmgui_skin_pack_t *pack, const rmgui_skin_pack_bytes_t *bytes, size_t count)
{
    const rmgui_skin_set_t *set = rmgui_skin_pack_declarations(pack);
    const rmgui_skin_binding_t *binding = rmgui_skin_pack_binding(pack);
    rmgui_skin_sheet_t rows[RMGUI_SKIN_MAX_SHEETS];
    size_t sheets = rmgui_skin_pack_sheets(pack, rows, COUNT(rows));
    CHECK(sheets == count && binding->count == set->count);
    for (size_t i = 0; i < binding->count; ++i) {
        const rmgui_skin_bound_t *entry = &binding->entries[i];
        const rmgui_skin_t *d = entry->declaration;
        size_t j = 0;
        while (j < sheets && rows[j].pixels != entry->sheet->pixels) ++j;
        CHECK(j < sheets && strcmp(rows[j].name, d->sheet) == 0 && rows[j].tier_percent == d->tier_percent);
        CHECK(d->source.x + d->source.w <= entry->sheet->width && d->source.y + d->source.h <= entry->sheet->height);
        size_t k = 0;
        while (k < count && bytes[k].bytes != rows[j].pixels) ++k;
        CHECK(k < count && bytes[k].size == sheet_bytes(&rows[j]));
    }
    if (binding->count) {
        const rmgui_skin_t *first = binding->entries[0].declaration;
        const rmgui_skin_t *last = binding->entries[binding->count - 1].declaration;
        (void)paint(&actual, rmgui_skin_pack_style(pack), binding, first, first->tier_percent);
        (void)paint(&actual, rmgui_skin_pack_style(pack), binding, last, 400);
    }
}

static void mutations(int cases)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create("experience", &style, error, sizeof error);
    CHECK(owner != NULL);
    pack_data_t data = export_pack(owner, &style);
    char *recipes = malloc(data.recipes_length + 64), *manifest = malloc(data.manifest_length + 64);
    CHECK(recipes != NULL && manifest != NULL);
    size_t blocks_before = live_blocks, accepted = 0;
    for (int i = 0; i < cases; ++i) {
        size_t recipes_length = data.recipes_length, manifest_length = data.manifest_length, count = data.count;
        rmgui_skin_pack_bytes_t bytes[RMGUI_SKIN_MAX_SHEETS];
        memcpy(recipes, data.recipes, recipes_length);
        memcpy(manifest, data.manifest, manifest_length);
        memcpy(bytes, data.bytes, sizeof bytes[0] * count);
        for (uint32_t edits = 1 + next() % 3; edits; --edits) {
            uint32_t where = next() % 10;
            if (where < 5) mutate(manifest, &manifest_length, data.manifest_length + 64);
            else if (where < 9) mutate(recipes, &recipes_length, data.recipes_length + 64);
            else {
                uint32_t kind = next(), index = next() % count, value = next();
                if (kind & 1) bytes[index].size += (size_t)(value % 9) - 4;
                else bytes[index].name = data.sheets[value % count].name;
            }
        }
        rmgui_skin_pack_t *pack = rmgui_skin_pack_load(recipes, recipes_length, manifest,
            manifest_length, 0, bytes, count, error, sizeof error);
        if (pack != NULL) {
            check_accepted(pack, bytes, count);
            rmgui_skin_pack_destroy(pack);
            ++accepted;
        } else {
            CHECK(error[0] != '\0');
        }
    }
    CHECK(live_blocks == blocks_before && accepted > 0 && accepted < (size_t)cases);
    uint32_t accepted_cases = (uint32_t)accepted;
    digest = hash_bytes(digest, &accepted_cases, sizeof accepted_cases);
    free(recipes);
    free(manifest);
    free_pack_data(&data);
    rmgui_skin_builtin_destroy(owner);
}

int main(void)
{
    size_t initial_blocks = live_blocks;
    edges();
    refusals();
    parity();
    mutations(1000);
    CHECK(live_blocks == initial_blocks);
    printf("skin-pack: export/load parity for 4 built-ins at 50-400%%, canonical re-export, "
           "refusals, one allocation and mutation bounds PASS digest=%08x\n", digest);
    return 0;
}
