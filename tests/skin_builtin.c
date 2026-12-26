#include <rmgui/rmgui.h>
#include "skin_source.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "skin-builtin: FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define WIDTH 96
#define HEIGHT 80
#define FRAME_BYTES ((size_t)WIDTH * HEIGHT * 4)

static const char *const names[] = {"experience", "lion", "flat-hairline", "remix"};
static const rmgui_style_scheme_t schemes[] = {
    RMGUI_STYLE_SCHEME_DEFAULT, RMGUI_STYLE_SCHEME_GRUVBOX_DARK,
    RMGUI_STYLE_SCHEME_SOLARIZED_LIGHT, RMGUI_STYLE_SCHEME_CATPPUCCIN_LATTE
};
static struct { void *pointer; size_t bytes; } blocks[512];
static size_t allocation_calls, fail_at = SIZE_MAX, live_bytes, live_blocks;
static uint32_t digest = 2166136261u;
static unsigned char actual_pixels[FRAME_BYTES], expected_pixels[FRAME_BYTES];
static rmgui_fb_t actual = {WIDTH, HEIGHT, actual_pixels};
static rmgui_fb_t expected = {WIDTH, HEIGHT, expected_pixels};
static const rmgui_rect_t all = {0, 0, WIDTH, HEIGHT};
static rmgui_draw_command_t commands[128];
static rmgui_draw_resource_t resources[16];
static union { max_align_t alignment; unsigned char bytes[32768]; } payload;

void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
void __real_free(void *);

static int block_index(void *pointer)
{
    if (pointer != NULL)
        for (size_t i = 0; i < sizeof blocks / sizeof blocks[0]; ++i)
            if (blocks[i].pointer == pointer) return (int)i;
    return -1;
}

static void untrack(int index)
{
    if (index < 0) return;
    live_bytes -= blocks[index].bytes;
    --live_blocks;
    blocks[index].pointer = NULL;
}

static void track(void *pointer, size_t bytes)
{
    if (pointer == NULL) return;
    for (size_t i = 0; i < sizeof blocks / sizeof blocks[0]; ++i)
        if (blocks[i].pointer == NULL) {
            blocks[i].pointer = pointer;
            blocks[i].bytes = bytes;
            live_bytes += bytes;
            ++live_blocks;
            return;
        }
    CHECK(0 && "allocation tracking capacity");
}

void *__wrap_malloc(size_t bytes)
{
    void *pointer;
    if (++allocation_calls == fail_at) return NULL;
    pointer = __real_malloc(bytes);
    track(pointer, bytes);
    return pointer;
}

void *__wrap_calloc(size_t count, size_t bytes)
{
    void *pointer;
    if (++allocation_calls == fail_at) return NULL;
    pointer = __real_calloc(count, bytes);
    track(pointer, count * bytes);
    return pointer;
}

void *__wrap_realloc(void *pointer, size_t bytes)
{
    int index = block_index(pointer);
    void *result;
    if (++allocation_calls == fail_at) return NULL;
    result = __real_realloc(pointer, bytes);
    if (result != NULL || bytes == 0) untrack(index);
    track(result, bytes);
    return result;
}

void __wrap_free(void *pointer)
{
    untrack(block_index(pointer));
    __real_free(pointer);
}

static uint32_t hash_bytes(uint32_t hash, const void *bytes, size_t length)
{
    const unsigned char *p = bytes;
    for (size_t i = 0; i < length; ++i) hash = (hash ^ p[i]) * 16777619u;
    return hash;
}

static int first_sheet(const rmgui_skin_binding_t *binding, size_t index)
{
    for (size_t i = 0; i < index; ++i)
        if (binding->entries[i].sheet == binding->entries[index].sheet) return 0;
    return 1;
}

static uint32_t binding_hash(const rmgui_skin_binding_t *binding)
{
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < binding->count; ++i) {
        const rmgui_fb_t *sheet = binding->entries[i].sheet;
        CHECK(sheet != NULL && sheet->width > 0 && sheet->height > 0 && sheet->pixels != NULL);
        if (first_sheet(binding, i))
            hash = hash_bytes(hash, sheet->pixels, (size_t)sheet->width * (size_t)sheet->height * 4);
    }
    return hash;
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

static rmgui_color_t *role_color(rmgui_style_colors_t *colors, unsigned role)
{
    switch (role) {
    case RMGUI_STYLE_ROLE_BACKGROUND: return &colors->background;
    case RMGUI_STYLE_ROLE_PANEL: return &colors->panel;
    case RMGUI_STYLE_ROLE_RAISED: return &colors->raised;
    case RMGUI_STYLE_ROLE_HOVER: return &colors->hover;
    case RMGUI_STYLE_ROLE_PRESSED: return &colors->pressed;
    case RMGUI_STYLE_ROLE_TEXT: return &colors->text;
    case RMGUI_STYLE_ROLE_TEXT_MUTED: return &colors->text_muted;
    case RMGUI_STYLE_ROLE_BORDER: return &colors->border;
    case RMGUI_STYLE_ROLE_BORDER_STRONG: return &colors->border_strong;
    case RMGUI_STYLE_ROLE_ACCENT: return &colors->accent;
    case RMGUI_STYLE_ROLE_FOCUS: return &colors->focus;
    default: CHECK(0 && "invalid role"); return NULL;
    }
}

static rmgui_color_t role_value(const rmgui_style_snapshot_t *snapshot, unsigned role)
{
    rmgui_style_colors_t colors = snapshot->colors;
    return *role_color(&colors, role);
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

static rmgui_style_resolved_t resolve(const rmgui_style_snapshot_t *snapshot,
    const rmgui_skin_binding_t *binding, const rmgui_skin_t *entry, int scale)
{
    rmgui_style_resolved_t resolved;
    CHECK(rmgui_style_resolve_with_skins(snapshot, binding, class_for(entry->target),
        entry->states, 16, scale, &resolved) == 0);
    CHECK(resolved.skin == binding && resolved.skin_colors != NULL);
    CHECK(memcmp(resolved.skin_colors, &snapshot->colors, sizeof snapshot->colors) == 0);
    return resolved;
}

static uint32_t painted_hash(const rmgui_style_snapshot_t *snapshot,
    const rmgui_skin_binding_t *binding)
{
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < binding->count; ++i) {
        const rmgui_skin_t *entry = binding->entries[i].declaration;
        rmgui_style_resolved_t resolved;
        if (entry->tier_percent != 100) continue;
        resolved = resolve(snapshot, binding, entry, 100);
        ground(&actual);
        CHECK(rmgui_skin_paint(&actual, &resolved, (rmgui_skin_target_t)entry->target,
            (rmgui_skin_part_t)entry->part, entry->states, (rmgui_rect_t){3, 5, 89, 69}, all, -7, 11) == 1);
        hash = hash_bytes(hash, actual.pixels, FRAME_BYTES);
    }
    return hash;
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

static void equal_owners(const rmgui_skin_builtin_t *a, const rmgui_skin_builtin_t *b)
{
    const rmgui_skin_set_t *set = rmgui_skin_builtin_declarations(a);
    const rmgui_skin_binding_t *left = rmgui_skin_builtin_binding(a);
    const rmgui_skin_binding_t *right = rmgui_skin_builtin_binding(b);
    CHECK(set != NULL && left != NULL && right != NULL);
    CHECK(set->count > 0);
    CHECK(set->count == left->count && left->count == right->count);
    for (size_t i = 0; i < left->count; ++i) {
        const rmgui_skin_bound_t *x = &left->entries[i], *y = &right->entries[i];
        CHECK(same_declaration(&set->entries[i], x->declaration));
        CHECK(same_declaration(x->declaration, y->declaration));
        CHECK(x->sheet->width == y->sheet->width && x->sheet->height == y->sheet->height);
        if (first_sheet(left, i)) {
            size_t bytes = (size_t)x->sheet->width * (size_t)x->sheet->height * 4;
            CHECK(memcmp(x->sheet->pixels, y->sheet->pixels, bytes) == 0);
            digest = hash_bytes(digest, x->sheet->pixels, bytes);
        }
    }
}

static void invalid_inputs(void)
{
    static const char *const invalid_names[] = {NULL, "", "none", "Experience", "flat", "pixel-retro", "experience ", "unknown"};
    rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
    size_t before = allocation_calls;
    CHECK(rmgui_skin_builtin_count() == 4);
    for (size_t i = 0; i < 4; ++i) {
        CHECK(strcmp(rmgui_skin_builtin_name(i), names[i]) == 0);
        CHECK(rmgui_skin_builtin_name(i) == rmgui_skin_builtin_name(i));
    }
    CHECK(rmgui_skin_builtin_name(4) == NULL && rmgui_skin_builtin_name(SIZE_MAX) == NULL);
    CHECK(rmgui_skin_builtin_declarations(NULL) == NULL && rmgui_skin_builtin_binding(NULL) == NULL);
    rmgui_skin_builtin_destroy(NULL);
    CHECK(allocation_calls == before);
    for (size_t i = 0; i < sizeof invalid_names / sizeof invalid_names[0]; ++i)
        for (size_t capacity = 0; capacity <= 12; ++capacity) {
            char error[16];
            memset(error, 0x5a, sizeof error);
            CHECK(rmgui_skin_builtin_create(invalid_names[i], &snapshot, error + 1, capacity) == NULL);
            CHECK((unsigned char)error[0] == 0x5a);
            CHECK((unsigned char)error[capacity + 1] == 0x5a);
            if (capacity != 0) CHECK(memchr(error + 1, '\0', capacity) != NULL);
            if (capacity > 1) CHECK(error[1] != '\0');
        }
    CHECK(rmgui_skin_builtin_create("lion", NULL, NULL, 0) == NULL);
    CHECK(rmgui_skin_builtin_create("lion", NULL, NULL, 17) == NULL);
    snapshot.scheme = RMGUI_STYLE_SCHEME_COUNT;
    CHECK(rmgui_style_validate(&snapshot, NULL, 0) == -1);
    CHECK(rmgui_skin_builtin_create("lion", &snapshot, NULL, 0) == NULL);
    snapshot = *rmgui_style_builtin();
    snapshot.spacing.xs = -1;
    CHECK(rmgui_style_validate(&snapshot, NULL, 0) == -1);
    CHECK(rmgui_skin_builtin_create("remix", &snapshot, NULL, 0) == NULL);
    snapshot = *rmgui_style_builtin();
    snapshot.spacing.xs = 64;
    snapshot.spacing.sm = 0;
    CHECK(rmgui_style_validate(&snapshot, NULL, 0) == -1);
    CHECK(rmgui_skin_builtin_create("experience", &snapshot, NULL, 0) == NULL);
    CHECK(allocation_calls == before);
}

static void caller_lifetime_and_determinism(void)
{
    for (size_t name = 0; name < 4; ++name)
        for (size_t scheme = 0; scheme < sizeof schemes / sizeof schemes[0]; ++scheme) {
            rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
            rmgui_style_snapshot_t *input = malloc(sizeof *input);
            char *name_input = malloc(strlen(names[name]) + 1);
            rmgui_skin_builtin_t *owner, *other;
            char error[RMGUI_STYLE_ERROR_CAP];
            uint32_t before;
            CHECK(input != NULL && name_input != NULL);
            CHECK(rmgui_style_scheme_apply(&snapshot, schemes[scheme]) == 0);
            *input = snapshot;
            strcpy(name_input, names[name]);
            memset(error, 0x5a, sizeof error);
            owner = rmgui_skin_builtin_create(name_input, input, error, sizeof error);
            CHECK(owner != NULL && error[0] == '\0');
            memset(input, 0xa5, sizeof *input);
            memset(name_input, 0xa5, strlen(names[name]) + 1);
            free(input);
            free(name_input);
            before = painted_hash(&snapshot, rmgui_skin_builtin_binding(owner));
            other = rmgui_skin_builtin_create(names[name], &snapshot, NULL, 0);
            CHECK(other != NULL && other != owner);
            equal_owners(owner, other);
            CHECK(painted_hash(&snapshot, rmgui_skin_builtin_binding(other)) == before);
            rmgui_skin_builtin_destroy(owner);
            CHECK(painted_hash(&snapshot, rmgui_skin_builtin_binding(other)) == before);
            rmgui_skin_builtin_destroy(other);
        }
}

static rmgui_color_t interpolate(rmgui_color_t a, rmgui_color_t b, unsigned value, unsigned denominator)
{
    return (rmgui_color_t){
        (uint8_t)((a.r * (denominator - value) + b.r * value + denominator / 2) / denominator),
        (uint8_t)((a.g * (denominator - value) + b.g * value + denominator / 2) / denominator),
        (uint8_t)((a.b * (denominator - value) + b.b * value + denominator / 2) / denominator),
        (uint8_t)((a.a * (denominator - value) + b.a * value + denominator / 2) / denominator)
    };
}

static unsigned lightness(rmgui_color_t color)
{
    return 54u * color.r * color.r + 183u * color.g * color.g + 19u * color.b * color.b;
}

static rmgui_color_t tinted(const unsigned char *source, const rmgui_skin_t *entry,
    const rmgui_style_snapshot_t *snapshot)
{
    rmgui_color_t color = {255, 255, 255, 255};
    if (entry->tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP || entry->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL) {
        unsigned value = (54u * source[0] + 183u * source[1] + 19u * source[2]) / 256;
        rmgui_color_t low = role_value(snapshot, entry->tint.r);
        rmgui_color_t high = role_value(snapshot, entry->tint_role);
        if (entry->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL) {
            rmgui_color_t face = high;
            high = role_value(snapshot, entry->tint.g);
            if (lightness(low) > lightness(high)) { rmgui_color_t swap = low; low = high; high = swap; }
            color = value <= 128 ? interpolate(low, face, value, 128) : interpolate(face, high, value - 128, 127);
        } else color = interpolate(low, high, value, 255);
        color.a = (uint8_t)((color.a * source[3] + 127) / 255);
        return color;
    }
    if (entry->tint_kind == RMGUI_SKIN_TINT_LITERAL) color = entry->tint;
    if (entry->tint_kind == RMGUI_SKIN_TINT_ROLE) color = role_value(snapshot, entry->tint_role);
    return (rmgui_color_t){(uint8_t)((source[0] * color.r + 127) / 255),
        (uint8_t)((source[1] * color.g + 127) / 255),
        (uint8_t)((source[2] * color.b + 127) / 255),
        (uint8_t)((source[3] * color.a + 127) / 255)};
}

static void primitive_oracle(const rmgui_skin_bound_t *bound, const rmgui_style_snapshot_t *snapshot,
    rmgui_fb_t *scratch, int scale, rmgui_rect_t destination, rmgui_rect_t clip, int ox, int oy)
{
    const rmgui_skin_t *entry = bound->declaration;
    rmgui_rect_t source = {0, 0, entry->source.w, entry->source.h};
    rmgui_color_t white = {255, 255, 255, 255};
    int relative = (scale * 100 + entry->tier_percent / 2) / entry->tier_percent;
    scratch->width = source.w;
    scratch->height = source.h;
    for (int y = 0; y < source.h; ++y)
        for (int x = 0; x < source.w; ++x) {
            const unsigned char *p = bound->sheet->pixels +
                ((size_t)(entry->source.y + y) * (size_t)bound->sheet->width + (size_t)(entry->source.x + x)) * 4;
            rmgui_color_t color = tinted(p, entry, snapshot);
            memcpy(scratch->pixels + ((size_t)y * (size_t)source.w + (size_t)x) * 4, &color, 4);
        }
    if (entry->mode == RMGUI_SKIN_TILE) {
        CHECK(rmgui_draw_tile(&expected, clip, destination, scratch, source, ox, oy, relative, white) == 0);
    } else {
        rmgui_nine_patch_t patch = {{entry->left, entry->top, entry->right, entry->bottom},
            entry->tile_edges, entry->tile_center, entry->skip_center};
        CHECK(rmgui_draw_nine_patch(&expected, clip, destination, scratch, source, &patch, relative, white) == 0);
    }
}

static rmgui_draw_stream_t new_stream(void)
{
    return (rmgui_draw_stream_t){.commands = commands, .command_capacity = sizeof commands / sizeof commands[0],
        .resources = resources, .resource_capacity = sizeof resources / sizeof resources[0],
        .payload = payload.bytes, .payload_capacity = sizeof payload.bytes};
}

static void tiers_tints_and_record(void)
{
    static const int scales[] = {100, 150, 200, 300};
    rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
    unsigned seen_tiers = 0, seen_tints = 0;
    int native_disagreements = 0;
    for (size_t name = 0; name < 4; ++name) {
        rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create(names[name], &snapshot, NULL, 0);
        const rmgui_skin_binding_t *binding;
        rmgui_fb_t scratch = {0};
        size_t max_pixels = 0, before;
        uint32_t immutable;
        CHECK(owner != NULL);
        binding = rmgui_skin_builtin_binding(owner);
        for (size_t i = 0; i < binding->count; ++i) {
            const rmgui_skin_t *entry = binding->entries[i].declaration;
            size_t pixels = (size_t)entry->source.w * (size_t)entry->source.h;
            if (max_pixels < pixels) max_pixels = pixels;
            CHECK(entry->tier_percent == 100 || entry->tier_percent == 150 || entry->tier_percent == 200);
            seen_tiers |= entry->tier_percent == 100 ? 1u : entry->tier_percent == 150 ? 2u : 4u;
        }
        scratch.pixels = malloc(max_pixels * 4);
        CHECK(scratch.pixels != NULL);
        immutable = binding_hash(binding);
        before = allocation_calls;
        for (size_t i = 0; i < binding->count; ++i) {
            const rmgui_skin_t *entry = binding->entries[i].declaration;
            rmgui_skin_binding_t single = {&binding->entries[i], 1};
            if (entry->tier_percent != 100) continue;
            for (size_t tier = 0; tier < sizeof scales / sizeof scales[0]; ++tier) {
                const rmgui_skin_bound_t *chosen = NULL;
                rmgui_style_resolved_t resolved = resolve(&snapshot, binding, entry, scales[tier]);
                for (size_t j = i; j < binding->count; ++j) {
                    const rmgui_skin_t *candidate = binding->entries[j].declaration;
                    if (candidate->target != entry->target || candidate->part != entry->part || candidate->states != entry->states) break;
                    if (candidate->tier_percent == (scales[tier] > 200 ? 200 : scales[tier])) chosen = &binding->entries[j];
                }
                CHECK(chosen != NULL);
                seen_tints |= 1u << chosen->declaration->tint_kind;
                for (int scene = 0; scene < 3; ++scene) {
                    rmgui_rect_t destination = scene == 2 ? (rmgui_rect_t){9, 11, 2, 1} : (rmgui_rect_t){-3, 5, 93, 69};
                    rmgui_rect_t clip = scene == 1 ? (rmgui_rect_t){7, 9, 73, 53} : all;
                    rmgui_draw_stream_t stream = new_stream();
                    rmgui_target_t target = rmgui_target_record(&stream, WIDTH, HEIGHT);
                    ground(&actual); ground(&expected);
                    CHECK(rmgui_skin_paint(&actual, &resolved, (rmgui_skin_target_t)entry->target,
                        (rmgui_skin_part_t)entry->part, entry->states, destination, clip, -7, 11) == 1);
                    primitive_oracle(chosen, &snapshot, &scratch, scales[tier], destination, clip, -7, 11);
                    CHECK(memcmp(actual.pixels, expected.pixels, FRAME_BYTES) == 0);
                    CHECK(rmgui_skin_paint_to(&target, &resolved, (rmgui_skin_target_t)entry->target,
                        (rmgui_skin_part_t)entry->part, entry->states, destination, clip, -7, 11) == 1);
                    CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
                    ground(&expected);
                    CHECK(rmgui_target_submit(&stream, &expected, NULL, 0) == RMGUI_TARGET_OK);
                    CHECK(memcmp(actual.pixels, expected.pixels, FRAME_BYTES) == 0);
                    for (size_t j = 0; j < sizeof resources / sizeof resources[0]; ++j)
                        CHECK(resources[j].borrowed == NULL);
                    rmgui_target_discard(&stream);
                    digest = hash_bytes(digest, actual.pixels, FRAME_BYTES);
                }
                if (scales[tier] == 200) {
                    rmgui_style_resolved_t wrong = resolve(&snapshot, &single, entry, 200);
                    ground(&actual); ground(&expected);
                    CHECK(rmgui_skin_paint(&actual, &resolved, (rmgui_skin_target_t)entry->target,
                        (rmgui_skin_part_t)entry->part, entry->states, all, all, 0, 0) == 1);
                    CHECK(rmgui_skin_paint(&expected, &wrong, (rmgui_skin_target_t)entry->target,
                        (rmgui_skin_part_t)entry->part, entry->states, all, all, 0, 0) == 1);
                    native_disagreements += memcmp(actual.pixels, expected.pixels, FRAME_BYTES) != 0;
                }
            }
        }
        CHECK(allocation_calls == before);
        CHECK(binding_hash(binding) == immutable);
        CHECK(rmgui_skin_builtin_binding(owner) == binding);
        free(scratch.pixels);
        printf("skin-builtin: inventory name=%s entries=%zu\n", names[name], binding->count);
        rmgui_skin_builtin_destroy(owner);
    }
    CHECK(seen_tiers == 7 && native_disagreements > 0);
    CHECK(seen_tints == (1u << (RMGUI_SKIN_TINT_ROLE_BEVEL + 1)) - 1u);
}


typedef struct {
    const char *name;
    unsigned role, target, part, states;
} role_dependency_t;

#define DEP(name, role, target, part, states) \
    {name, RMGUI_STYLE_ROLE_##role, RMGUI_SKIN_TARGET_##target, RMGUI_SKIN_PART_##part, states}
static const role_dependency_t baked_dependencies[] = {
    DEP("experience", BACKGROUND, CONTEXT_MENU, FACE, 0),
    DEP("experience", PANEL, CONTEXT_MENU, FACE, 0),
    DEP("experience", RAISED, BUTTON, FACE, RMGUI_STYLE_STATE_DISABLED),
    DEP("experience", TEXT, SCROLLBAR, ARROW_UP, 0),
    DEP("experience", TEXT_MUTED, SCROLLBAR, ARROW_UP, RMGUI_STYLE_STATE_DISABLED),
    DEP("experience", BORDER, CONTEXT_MENU, FACE, 0),
    DEP("experience", BORDER_STRONG, WINDOW, SHADOW, 0),
    DEP("experience", ACCENT, WINDOW, TITLE, 0),
    DEP("experience", FOCUS, BUTTON, FACE, RMGUI_STYLE_STATE_FOCUSED),
    DEP("lion", BACKGROUND, WINDOW, CARD, 0),
    DEP("lion", PANEL, BUTTON, FACE, RMGUI_STYLE_STATE_DISABLED),
    DEP("lion", RAISED, WINDOW, TITLE, 0),
    DEP("lion", TEXT, BUTTON, FACE, 0),
    DEP("lion", TEXT_MUTED, PROGRESS, STRIPES, RMGUI_STYLE_STATE_DISABLED),
    DEP("lion", BORDER, WINDOW, TITLE, 0),
    DEP("lion", BORDER_STRONG, WINDOW, CLOSE, RMGUI_STYLE_STATE_PRESSED),
    DEP("lion", ACCENT, TAB, FACE, RMGUI_STYLE_STATE_SELECTED),
    DEP("lion", FOCUS, LIST_ROW, FACE, RMGUI_STYLE_STATE_SELECTED),
    DEP("remix", BACKGROUND, LIST_ROW, FACE, RMGUI_STYLE_STATE_SELECTED),
    DEP("remix", PANEL, BUTTON, FACE, 0),
    DEP("remix", RAISED, BUTTON, FACE, RMGUI_STYLE_STATE_DISABLED),
    DEP("remix", TEXT, BUTTON, FACE, 0),
    DEP("remix", BORDER, BUTTON, FACE, 0),
    DEP("remix", BORDER_STRONG, BUTTON, FACE, RMGUI_STYLE_STATE_PRESSED),
    DEP("remix", ACCENT, SLIDER, FILL, 0)
};
static const role_dependency_t runtime_dependencies[] = {
    DEP("flat-hairline", BACKGROUND, WINDOW, BODY, 0),
    DEP("flat-hairline", PANEL, BUTTON, FACE, RMGUI_STYLE_STATE_DISABLED),
    DEP("flat-hairline", RAISED, BUTTON, FACE, 0),
    DEP("flat-hairline", HOVER, BUTTON, FACE, RMGUI_STYLE_STATE_HOVER),
    DEP("flat-hairline", PRESSED, BUTTON, FACE, RMGUI_STYLE_STATE_PRESSED),
    DEP("flat-hairline", TEXT, WINDOW, CLOSE_GLYPH, 0),
    DEP("flat-hairline", TEXT_MUTED, WINDOW, CLOSE_GLYPH, RMGUI_STYLE_STATE_DISABLED),
    DEP("flat-hairline", BORDER, BUTTON, FACE, 0),
    DEP("flat-hairline", BORDER_STRONG, PANEL, FACE, 0),
    DEP("flat-hairline", ACCENT, SLIDER, FILL, 0),
    DEP("lion", FOCUS, TEXT_FIELD, FACE, RMGUI_STYLE_STATE_FOCUSED)
};
#undef DEP

static const role_dependency_t *dependency(const role_dependency_t *table, size_t count,
    const char *name, unsigned role)
{
    for (size_t i = 0; i < count; ++i)
        if (table[i].role == role && strcmp(table[i].name, name) == 0) return &table[i];
    return NULL;
}

static const rmgui_skin_bound_t *dependency_part(const rmgui_skin_binding_t *binding,
    const role_dependency_t *dep, unsigned tier)
{
    for (size_t i = 0; i < binding->count; ++i) {
        const rmgui_skin_t *entry = binding->entries[i].declaration;
        if (entry->target == dep->target && entry->part == dep->part &&
            entry->states == dep->states && entry->tier_percent == tier)
            return &binding->entries[i];
    }
    CHECK(0 && "missing role-dependent artwork");
    return NULL;
}

static int source_equal(const rmgui_skin_bound_t *a, const rmgui_skin_bound_t *b)
{
    rmgui_rect_t x = a->declaration->source, y = b->declaration->source;
    if (x.w != y.w || x.h != y.h) return 0;
    for (int row = 0; row < x.h; ++row) {
        const uint8_t *left = a->sheet->pixels +
            ((size_t)(x.y + row) * (size_t)a->sheet->width + (size_t)x.x) * 4;
        const uint8_t *right = b->sheet->pixels +
            ((size_t)(y.y + row) * (size_t)b->sheet->width + (size_t)y.x) * 4;
        if (memcmp(left, right, (size_t)x.w * 4) != 0) return 0;
    }
    return 1;
}

static void source_texel_parity(void)
{
    static const sk_provider_t *const styles[] = {
        &rmgui__skin_experience, &rmgui__skin_lion,
        &rmgui__skin_flat_hairline, &rmgui__skin_remix
    };
    static const int kinds[] = {SK_EXPERIENCE, SK_LION, SK_FLAT, SK_REMIX};
    static const int scales[] = {100, 125};
    for (size_t name = 0; name < sizeof names / sizeof names[0]; ++name)
        for (size_t scheme = 0; scheme < 2 * sizeof schemes / sizeof schemes[0]; ++scheme) {
            int scale = scales[scheme % 2];
            int tiers[SK_TIERS] = {100, scale == 100 ? 150 : scale, 200};
            rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
            size_t declaration_capacity = sk_global_count(kinds[name]);
            rmgui_skin_t *declarations = calloc(declaration_capacity, sizeof *declarations);
            rmgui_skin_set_t set;
            rmgui_fb_t atlas = {0};
            rmgui__skin_build_t context = {0};
            rmgui_skin_builtin_t *owner;
            const rmgui_skin_binding_t *binding;
            int height;
            CHECK(declarations != NULL);
            CHECK(rmgui_style_scheme_apply(&snapshot, schemes[scheme / 2]) == 0);
            context.palette = sk_palette_roles(&snapshot);
            if (kinds[name] == SK_EXPERIENCE) {
                context.scratch = malloc(192u * 144u * 4u);
                CHECK(context.scratch != NULL);
            }
            CHECK(sk_global_set(&styles[name]->geometry, names[name], kinds[name],
                tiers, declarations, declaration_capacity, &set, &height) == 0);
            CHECK(rmgui_fb_alloc(&atlas, SK_GLOBAL_SHEET_W, height) == 0);
            for (size_t i = 0; i < set.count; ++i)
                CHECK(styles[name]->paint(&context, kinds[name], &atlas, &declarations[i]) == 0);
            owner = scale == 100 ? rmgui_skin_builtin_create(names[name], &snapshot, NULL, 0) :
                rmgui_skin_builtin_create_scaled(names[name], &snapshot, scale, NULL, 0);
            CHECK(owner != NULL);
            binding = rmgui_skin_builtin_binding(owner);
            CHECK(binding->count == set.count);
            for (size_t i = 0; i < set.count; ++i) {
                const rmgui_skin_bound_t *bound = &binding->entries[i];
                const rmgui_skin_t *entry = bound->declaration;
                rmgui_skin_bound_t reference = {&declarations[i], &atlas};
                rmgui_skin_t metadata = declarations[i];
                CHECK(entry->source.x >= 0 && entry->source.y >= 0);
                CHECK(entry->source.w > 0 && entry->source.h > 0);
                CHECK(entry->source.x <= bound->sheet->width - entry->source.w);
                CHECK(entry->source.y <= bound->sheet->height - entry->source.h);
                CHECK(source_equal(&reference, bound));
                metadata.sheet = entry->sheet;
                metadata.source.x = entry->source.x;
                metadata.source.y = entry->source.y;
                CHECK(same_declaration(&metadata, entry));
            }
            rmgui_skin_builtin_destroy(owner);
            rmgui_fb_free(&atlas);
            free(context.scratch);
            free(declarations);
        }
}

static void paint_dependency(rmgui_fb_t *fb, const rmgui_style_snapshot_t *snapshot,
    const rmgui_skin_bound_t *bound)
{
    const rmgui_skin_t *entry = bound->declaration;
    rmgui_skin_binding_t binding = {bound, 1};
    rmgui_style_resolved_t resolved = resolve(snapshot, &binding, entry, entry->tier_percent);
    ground(fb);
    CHECK(rmgui_skin_paint(fb, &resolved, (rmgui_skin_target_t)entry->target,
        (rmgui_skin_part_t)entry->part, entry->states, all, all, 0, 0) == 1);
}

static int paint_differs(const rmgui_style_snapshot_t *left, const rmgui_skin_bound_t *a,
    const rmgui_style_snapshot_t *right, const rmgui_skin_bound_t *b)
{
    paint_dependency(&actual, left, a);
    paint_dependency(&expected, right, b);
    return memcmp(actual.pixels, expected.pixels, FRAME_BYTES) != 0;
}

static int baked_role_changed(const rmgui_style_snapshot_t *held_snapshot,
    const rmgui_skin_bound_t *before, const rmgui_skin_bound_t *after)
{
    int changed_source = !source_equal(before, after);
    int changed_paint = paint_differs(held_snapshot, before, held_snapshot, after);
    return changed_source && changed_paint;
}

static void require_dependency(int condition, const role_dependency_t *dep,
    unsigned tier, const char *kind)
{
    if (!condition)
        fprintf(stderr, "skin-builtin: %s dependency skin=%s role=%u target=%u part=%u states=%u tier=%u\n",
            kind, dep->name, dep->role, dep->target, dep->part, dep->states, tier);
    CHECK(condition);
}

static void check_baked_dependency(const role_dependency_t *dep,
    const rmgui_style_snapshot_t *held_snapshot, const rmgui_skin_binding_t *before,
    const rmgui_skin_binding_t *after)
{
    static const unsigned tiers[] = {100, 150, 200};
    for (size_t tier = 0; tier < sizeof tiers / sizeof tiers[0]; ++tier) {
        const rmgui_skin_bound_t *a = dependency_part(before, dep, tiers[tier]);
        const rmgui_skin_bound_t *b = dependency_part(after, dep, tiers[tier]);
        rmgui_skin_bound_t stale = {b->declaration, a->sheet};
        const rmgui_skin_t *entry = b->declaration;
        CHECK(same_declaration(a->declaration, entry));
        CHECK(entry->tint_kind == RMGUI_SKIN_TINT_NONE ||
            (entry->tint_kind == RMGUI_SKIN_TINT_LITERAL && entry->tint.r == 255 &&
             entry->tint.g == 255 && entry->tint.b == 255 && entry->tint.a == 255));
        require_dependency(baked_role_changed(held_snapshot, a, b), dep, tiers[tier], "baked");
        require_dependency(!baked_role_changed(held_snapshot, a, &stale),
            dep, tiers[tier], "negative stale-source");
    }
    printf("skin-builtin: NEGATIVE skin=%s role=%u stale-source=rejected resolver=constant\n",
        dep->name, dep->role);
}

static void check_runtime_dependency(const role_dependency_t *dep,
    const rmgui_style_snapshot_t *original, const rmgui_style_snapshot_t *edited,
    const rmgui_skin_binding_t *before, const rmgui_skin_binding_t *after)
{
    static const unsigned tiers[] = {100, 150, 200};
    for (size_t tier = 0; tier < sizeof tiers / sizeof tiers[0]; ++tier) {
        const rmgui_skin_bound_t *a = dependency_part(before, dep, tiers[tier]);
        const rmgui_skin_bound_t *b = dependency_part(after, dep, tiers[tier]);
        CHECK(same_declaration(a->declaration, b->declaration));
        CHECK(b->declaration->tint_kind == RMGUI_SKIN_TINT_ROLE ||
            b->declaration->tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP ||
            b->declaration->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL);
        require_dependency(source_equal(a, b), dep, tiers[tier], "runtime source");
        require_dependency(!paint_differs(original, a, original, b),
            dep, tiers[tier], "runtime constant resolver");
        require_dependency(paint_differs(original, a, edited, b),
            dep, tiers[tier], "runtime recolour");
    }
}

static void independent_role_edits(void)
{
    for (size_t name = 0; name < 4; ++name) {
        rmgui_style_snapshot_t original = *rmgui_style_builtin();
        rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create(names[name], &original, NULL, 0);
        const rmgui_skin_binding_t *binding;
        uint32_t original_hash, original_atlas;
        CHECK(owner != NULL);
        binding = rmgui_skin_builtin_binding(owner);
        original_hash = painted_hash(&original, binding);
        original_atlas = binding_hash(binding);
        for (unsigned role = 0; role < RMGUI_STYLE_ROLE_COUNT; ++role) {
            rmgui_style_snapshot_t edited = original;
            rmgui_color_t *color = role_color(&edited.colors, role);
            rmgui_skin_builtin_t *replacement;
            const rmgui_skin_binding_t *updated;
            const role_dependency_t *baked = dependency(baked_dependencies,
                sizeof baked_dependencies / sizeof baked_dependencies[0], names[name], role);
            const role_dependency_t *runtime = dependency(runtime_dependencies,
                sizeof runtime_dependencies / sizeof runtime_dependencies[0], names[name], role);
            color->r ^= 127; color->g ^= 63; color->b ^= 191;
            CHECK(rmgui_style_validate(&edited, NULL, 0) == 0);
            replacement = rmgui_skin_builtin_create(names[name], &edited, NULL, 0);
            CHECK(replacement != NULL);
            updated = rmgui_skin_builtin_binding(replacement);
            if (baked) check_baked_dependency(baked, &original, binding, updated);
            else equal_owners(owner, replacement);
            if (runtime) check_runtime_dependency(runtime, &original, &edited, binding, updated);
            CHECK(painted_hash(&original, binding) == original_hash);
            CHECK(binding_hash(binding) == original_atlas);
            rmgui_skin_builtin_destroy(replacement);
        }
        {
            rmgui_style_snapshot_t metric = original;
            rmgui_skin_builtin_t *replacement;
            ++metric.font_size_delta.control;
            CHECK(rmgui_style_validate(&metric, NULL, 0) == 0);
            replacement = rmgui_skin_builtin_create(names[name], &metric, NULL, 0);
            CHECK(replacement != NULL);
            equal_owners(owner, replacement);
            rmgui_skin_builtin_destroy(replacement);
        }
        rmgui_skin_builtin_destroy(owner);
    }
}

static void allocation_failure_cleanup(void)
{
    rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
    for (size_t name = 0; name < 4; ++name) {
        rmgui_skin_builtin_t *published = rmgui_skin_builtin_create(names[name], &snapshot, NULL, 0);
        const rmgui_skin_binding_t *binding;
        rmgui_skin_builtin_t *probe;
        size_t start, calls, bytes, count;
        uint32_t hash;
        CHECK(published != NULL);
        binding = rmgui_skin_builtin_binding(published);
        hash = painted_hash(&snapshot, binding);
        start = allocation_calls;
        probe = rmgui_skin_builtin_create(names[name], &snapshot, NULL, 0);
        calls = allocation_calls - start;
        CHECK(probe != NULL && calls > 0);
        rmgui_skin_builtin_destroy(probe);
        bytes = live_bytes; count = live_blocks;
        for (size_t failure = 1; failure <= calls; ++failure) {
            char error[12];
            memset(error, 0x5a, sizeof error);
            fail_at = allocation_calls + failure;
            probe = rmgui_skin_builtin_create(names[name], &snapshot, error + 1, sizeof error - 2);
            fail_at = SIZE_MAX;
            CHECK(probe == NULL);
            CHECK(error[0] == 0x5a && error[sizeof error - 1] == 0x5a);
            CHECK(error[1] != '\0' && memchr(error + 1, '\0', sizeof error - 2) != NULL);
            CHECK(live_bytes == bytes && live_blocks == count);
            CHECK(rmgui_skin_builtin_binding(published) == binding);
            CHECK(painted_hash(&snapshot, binding) == hash);
        }
        rmgui_skin_builtin_destroy(published);
    }
}

static void steady_frames_and_retirement(void)
{
    rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
    rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create("experience", &snapshot, NULL, 0);
    rmgui_skin_cache_t *cache = rmgui_skin_cache_create(1024u * 1024u);
    const rmgui_skin_binding_t *binding;
    const rmgui_skin_t *entry;
    size_t before;
    CHECK(owner != NULL && cache != NULL);
    binding = rmgui_skin_builtin_binding(owner);
    entry = binding->entries[0].declaration;
    before = allocation_calls;
    for (int frame = 0; frame < 12; ++frame) {
        rmgui_style_resolved_t resolved = resolve(&snapshot, binding, entry, frame % 2 ? 300 : 200);
        rmgui_draw_stream_t stream = new_stream();
        rmgui_target_t target = rmgui_target_record(&stream, WIDTH, HEIGHT);
        rmgui_skin_cache_t *previous = rmgui_skin_cache_scope(cache);
        CHECK(previous == NULL);
        ground(&actual); ground(&expected);
        CHECK(rmgui_skin_paint(&actual, &resolved, (rmgui_skin_target_t)entry->target,
            (rmgui_skin_part_t)entry->part, entry->states, all, all, 0, 0) == 1);
        CHECK(rmgui_skin_cache_scope(previous) == cache);
        CHECK(rmgui_skin_paint_to(&target, &resolved, (rmgui_skin_target_t)entry->target,
            (rmgui_skin_part_t)entry->part, entry->states, all, all, 0, 0) == 1);
        if (frame % 2) rmgui_target_discard(&stream);
        else {
            CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
            CHECK(rmgui_target_submit(&stream, &expected, NULL, 0) == RMGUI_TARGET_OK);
            CHECK(memcmp(actual.pixels, expected.pixels, FRAME_BYTES) == 0);
            rmgui_target_discard(&stream);
        }
        for (size_t i = 0; i < sizeof resources / sizeof resources[0]; ++i)
            CHECK(resources[i].borrowed == NULL);
        CHECK(rmgui_skin_builtin_binding(owner) == binding);
        CHECK(rmgui_skin_builtin_declarations(owner)->count == binding->count);
    }
    CHECK(allocation_calls == before);
    rmgui_skin_cache_clear(cache);
    rmgui_skin_builtin_destroy(owner);
    rmgui_skin_cache_destroy(cache);
}

/*
 * A skin created for a scale in 50..400 holds a tier of exactly that scale, and
 * the frame rmgui_window_frame_arrange lays out at that scale is painted
 * with no transparent pixel in its border ring (the border_width band inside
 * the corner circle of the resolved radius, widened by one pixel of
 * anti-aliasing), under an opaque and a translucent scheme. Scales between
 * the sampled ones share their tier's arithmetic; the sample is dense enough
 * that an off-by-one in a tier's rounding shows.
 */
static void native_frame_rings(void)
{
    static const rmgui_style_scheme_t native_schemes[] = {
        RMGUI_STYLE_SCHEME_DEFAULT, RMGUI_STYLE_SCHEME_AERO
    };
    enum { FRAME_W = 360, FRAME_H = 240 };
    for (size_t name = 0; name < sizeof names / sizeof names[0]; ++name)
        for (size_t scheme = 0; scheme < 2; ++scheme)
            for (int scale = 50; scale <= 400; scale += 7) {
                rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
                rmgui_skin_builtin_t *owner;
                rmgui_style_resolved_t resolved;
                rmgui_window_frame_window_t window;
                rmgui_fb_t fb = {0};
                const rmgui_skin_bound_t *face;
                char error[128];
                CHECK(rmgui_style_scheme_apply(&snapshot, native_schemes[scheme]) == 0);
                owner = rmgui_skin_builtin_create_scaled(names[name], &snapshot, scale,
                                                         error, sizeof error);
                if (owner == NULL) {
                    fprintf(stderr, "skin-builtin: %s at %d%%: %s\n", names[name], scale, error);
                    CHECK(owner != NULL);
                }
                CHECK(rmgui_style_resolve_with_skins(&snapshot, rmgui_skin_builtin_binding(owner),
                    RMGUI_STYLE_CLASS_WINDOW, 0, 12, scale, &resolved) == 0);
                face = NULL;
                for (size_t i = 0; i < rmgui_skin_builtin_binding(owner)->count; ++i) {
                    const rmgui_skin_t *d = rmgui_skin_builtin_binding(owner)->entries[i].declaration;
                    if (d->target == RMGUI_SKIN_TARGET_WINDOW && d->part == RMGUI_SKIN_PART_FACE &&
                        d->states == 0 && d->tier_percent == scale)
                        face = &rmgui_skin_builtin_binding(owner)->entries[i];
                }
                CHECK(face != NULL);
                CHECK(rmgui_window_frame_arrange(&resolved, (rmgui_rect_t){0, 0, FRAME_W, FRAME_H}, 40,
                    RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |
                    RMGUI_WINDOW_FRAME_RESIZABLE, 0, &window) == 0);
                CHECK(rmgui_fb_alloc(&fb, FRAME_W, FRAME_H) == 0);
                rmgui_fb_clear(&fb, (rmgui_color_t){0, 0, 0, 0});
                rmgui_window_frame_paint(&fb, NULL, &resolved, &window,
                    (rmgui_rect_t){0, 0, FRAME_W, FRAME_H}, NULL, NULL);
                for (int y = 0; y < FRAME_H; ++y)
                    for (int x = 0; x < FRAME_W; ++x) {
                        int dx = x < FRAME_W - 1 - x ? x : FRAME_W - 1 - x;
                        int dy = y < FRAME_H - 1 - y ? y : FRAME_H - 1 - y;
                        long radius = resolved.corner_radius + 1, a = radius - dx, c = radius - dy;
                        if (dx >= resolved.border_width && dy >= resolved.border_width) continue;
                        if (dx < radius && dy < radius && a * a + c * c > radius * radius) continue;
                        if (fb.pixels[((size_t)y * FRAME_W + (size_t)x) * 4 + 3] == 0) {
                            fprintf(stderr, "skin-builtin: %s scheme %zu at %d%%: transparent ring pixel %d,%d\n",
                                    names[name], scheme, scale, x, y);
                            CHECK(0);
                        }
                    }
                rmgui_fb_free(&fb);
                rmgui_skin_builtin_destroy(owner);
            }
}

/*
 * A window that is not the active one shows its Lion caption controls as
 * the DISABLED light gray face under every scheme and tier, apart from the
 * hover and press feedback on that gray; the active face stays coloured.
 */
static void lion_inactive_captions(void)
{
    static const rmgui_skin_part_t parts[] = {
        RMGUI_SKIN_PART_CLOSE, RMGUI_SKIN_PART_MINIMIZE,
        RMGUI_SKIN_PART_MAXIMIZE, RMGUI_SKIN_PART_RESTORE
    };
    static const int tiers[] = {100, 150, 200};
    for (size_t scheme = 0; scheme < sizeof schemes / sizeof schemes[0]; ++scheme)
        for (size_t tier = 0; tier < sizeof tiers / sizeof tiers[0]; ++tier) {
            rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
            rmgui_skin_builtin_t *owner;
            rmgui_style_resolved_t resolved;
            int size = 14 * tiers[tier] / 100;
            rmgui_rect_t face = {0, 0, size, size};
            unsigned char pixels[4][32 * 32 * 4];
            rmgui_fb_t fbs[4];
            CHECK(rmgui_style_scheme_apply(&snapshot, schemes[scheme]) == 0);
            owner = rmgui_skin_builtin_create_scaled("lion", &snapshot, tiers[tier], NULL, 0);
            CHECK(owner != NULL);
            CHECK(rmgui_style_resolve_with_skins(&snapshot, rmgui_skin_builtin_binding(owner),
                RMGUI_STYLE_CLASS_WINDOW, 0, 12, tiers[tier], &resolved) == 0);
            for (size_t part = 0; part < sizeof parts / sizeof parts[0]; ++part) {
                static const unsigned states[4] = {
                    0, RMGUI_STYLE_STATE_INACTIVE, RMGUI_STYLE_STATE_DISABLED,
                    RMGUI_STYLE_STATE_INACTIVE | RMGUI_STYLE_STATE_HOVER
                };
                for (int i = 0; i < 4; ++i) {
                    memset(pixels[i], 0, sizeof pixels[i]);
                    fbs[i] = (rmgui_fb_t){size, size, pixels[i]};
                    CHECK(rmgui_skin_paint(&fbs[i], &resolved, RMGUI_SKIN_TARGET_WINDOW,
                        parts[part], states[i], face, face, 0, 0) == 1);
                }
                CHECK(memcmp(pixels[1], pixels[2], (size_t)size * size * 4) == 0);
                CHECK(memcmp(pixels[1], pixels[0], (size_t)size * size * 4) != 0);
                CHECK(memcmp(pixels[3], pixels[1], (size_t)size * size * 4) != 0);
            }
            rmgui_skin_builtin_destroy(owner);
        }
}

/*
 * Focus recolours Lion's art and never reshapes it: each FOCUSED face, track,
 * fill, thumb and indicator keeps its unfocused silhouette, alpha for alpha,
 * under every scheme and tier. Catches focus art that cuts the outline, such
 * as a halo drawn only where its rings meet the corners.
 */
static void lion_focus_keeps_silhouette(void)
{
    static const struct { rmgui_skin_target_t target; rmgui_skin_part_t part; } parts[] = {
        {RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_DROPDOWN, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_TEXT_FIELD, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_PROGRESS, RMGUI_SKIN_PART_TRACK},
        {RMGUI_SKIN_TARGET_PROGRESS, RMGUI_SKIN_PART_FILL},
        {RMGUI_SKIN_TARGET_SLIDER, RMGUI_SKIN_PART_THUMB},
        {RMGUI_SKIN_TARGET_CHOICE, RMGUI_SKIN_PART_INDICATOR},
        {RMGUI_SKIN_TARGET_CHOICE, RMGUI_SKIN_PART_RADIO_INDICATOR}
    };
    static const int tiers[] = {100, 150, 200};
    static unsigned char pixels[2][80 * 44 * 4];
    for (size_t scheme = 0; scheme < sizeof schemes / sizeof schemes[0]; ++scheme)
        for (size_t tier = 0; tier < sizeof tiers / sizeof tiers[0]; ++tier) {
            rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
            rmgui_skin_builtin_t *owner;
            rmgui_style_resolved_t resolved;
            rmgui_rect_t face = {0, 0, 40 * tiers[tier] / 100, 22 * tiers[tier] / 100};
            size_t count = (size_t)face.w * (size_t)face.h;
            CHECK(rmgui_style_scheme_apply(&snapshot, schemes[scheme]) == 0);
            owner = rmgui_skin_builtin_create_scaled("lion", &snapshot, tiers[tier], NULL, 0);
            CHECK(owner != NULL);
            CHECK(rmgui_style_resolve_with_skins(&snapshot, rmgui_skin_builtin_binding(owner),
                RMGUI_STYLE_CLASS_WINDOW, 0, 12, tiers[tier], &resolved) == 0);
            for (size_t part = 0; part < sizeof parts / sizeof parts[0]; ++part) {
                for (int focused = 0; focused < 2; ++focused) {
                    rmgui_fb_t fb = {face.w, face.h, pixels[focused]};
                    memset(pixels[focused], 0, count * 4);
                    CHECK(rmgui_skin_paint(&fb, &resolved, parts[part].target, parts[part].part,
                        focused ? RMGUI_STYLE_STATE_FOCUSED : 0, face, face, 0, 0) == 1);
                }
                CHECK(memcmp(pixels[0], pixels[1], count * 4) != 0);
                for (size_t i = 0; i < count; ++i)
                    CHECK(pixels[0][i * 4 + 3] == pixels[1][i * 4 + 3]);
            }
            rmgui_skin_builtin_destroy(owner);
        }
}

/* Flat-hairline's progress track and fill are one even bar at every scale,
 * the same in every column: no rounded centre stretched into steps. */
static void even_progress_bars(void)
{
    static const int scales[] = {50, 100, 150, 175, 200, 250, 300, 400};
    static const rmgui_skin_part_t parts[] = {RMGUI_SKIN_PART_TRACK, RMGUI_SKIN_PART_FILL};
    for (size_t scale = 0; scale < sizeof scales / sizeof scales[0]; ++scale) {
        rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
        int s = scales[scale];
        rmgui_rect_t bar = {4, 4, 88, 14 * s / 100};
        rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create_scaled("flat-hairline", &snapshot, s, NULL, 0);
        rmgui_style_resolved_t resolved;
        CHECK(owner != NULL && bar.y + bar.h <= HEIGHT);
        CHECK(rmgui_style_resolve_with_skins(&snapshot, rmgui_skin_builtin_binding(owner),
            RMGUI_STYLE_CLASS_PROGRESS, 0, 16, s, &resolved) == 0);
        for (size_t part = 0; part < sizeof parts / sizeof parts[0]; ++part) {
            int first = -1, columns = 0;
            memset(actual_pixels, 0, sizeof actual_pixels);
            CHECK(rmgui_skin_paint(&actual, &resolved, RMGUI_SKIN_TARGET_PROGRESS, parts[part],
                0, bar, all, 0, 0) == 1);
            for (int x = 0; x < WIDTH; ++x) {
                int ink = 0;
                for (int y = 0; y < HEIGHT && !ink; ++y)
                    ink = actual_pixels[((size_t)y * WIDTH + (size_t)x) * 4 + 3] != 0;
                if (!ink) continue;
                if (first < 0) first = x;
                for (int y = 0; y < HEIGHT; ++y)
                    if (memcmp(actual_pixels + ((size_t)y * WIDTH + (size_t)x) * 4,
                               actual_pixels + ((size_t)y * WIDTH + (size_t)first) * 4, 4) != 0) {
                        fprintf(stderr, "skin-builtin: flat-hairline at %d%%: progress part %d column %d differs from %d\n",
                                s, parts[part], x, first);
                        CHECK(0);
                    }
                ++columns;
            }
            CHECK(columns > 0);
        }
        rmgui_skin_builtin_destroy(owner);
    }
}

/*
 * Every nine-patch declaration of every built-in skin has a centre to
 * stretch at every scale: where rounding left none, a destination wider than
 * the source had a column or row nothing painted. Lion's scrollbar thumb is
 * then checked as painted: the track is painted first, so an unpainted column
 * shows as the track's colour; the thumb is one even surface along its
 * length, with no bands where a texture was stretched, and a continuous ramp
 * across it with no hard step through the middle.
 */
static void scroll_thumb_art(void)
{
    static const int scales[] = {50, 75, 100, 110, 125, 150, 175, 200, 250, 300, 400};
    for (size_t scale = 0; scale < sizeof scales / sizeof scales[0]; ++scale)
        for (size_t name = 0; name < sizeof names / sizeof names[0]; ++name) {
            rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
            rmgui_skin_builtin_t *owner;
            rmgui_style_resolved_t resolved;
            rmgui_scroll_t bar = {0};
            rmgui_fb_t with_thumb = {0}, track_only = {0};
            rmgui_rect_t thumb;
            int s = scales[scale], border = (s + 50) / 100, width = RMGUI_SCROLL_BAR_WIDTH * s / 100;
            int height = 200 * s / 100, middle;
            CHECK(rmgui_style_scheme_apply(&snapshot, RMGUI_STYLE_SCHEME_AQUA) == 0);
            owner = rmgui_skin_builtin_create_scaled(names[name], &snapshot, s, NULL, 0);
            CHECK(owner != NULL);
            for (size_t i = 0; i < rmgui_skin_builtin_binding(owner)->count; ++i) {
                const rmgui_skin_t *d = rmgui_skin_builtin_binding(owner)->entries[i].declaration;
                if (d->mode == RMGUI_SKIN_TILE || d->skip_center || d->tier_percent != s) continue;
                if (d->source.w - d->left - d->right < 1 || d->source.h - d->top - d->bottom < 1) {
                    fprintf(stderr, "skin-builtin: %s at %d%%: target %d part %d states %d has no centre\n",
                            names[name], s, d->target, d->part, d->states);
                    CHECK(0);
                }
            }
            if (strcmp(names[name], "lion") != 0) {
                rmgui_skin_builtin_destroy(owner);
                continue;
            }
            CHECK(rmgui_style_resolve_with_skins(&snapshot, rmgui_skin_builtin_binding(owner),
                RMGUI_STYLE_CLASS_SCROLLBAR, 0, 16, s, &resolved) == 0);
            bar.axes = RMGUI_SCROLL_AXES_Y;
            bar.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
            bar.scale_percent = s;
            bar.style = &snapshot;
            rmgui_scroll_layout(&bar, 10, 3 * height, (rmgui_rect_t){0, 0, width, height});
            thumb = bar.vertical.thumb;
            CHECK(thumb.w == width && thumb.h > 8 * border);
            CHECK(rmgui_fb_alloc(&with_thumb, width, height) == 0);
            CHECK(rmgui_fb_alloc(&track_only, width, height) == 0);
            rmgui_scroll_paint_styled(&with_thumb, &bar, (rmgui_rect_t){0, 0, width, height}, &resolved);
            bar.vertical.thumb.w = 0;
            rmgui_scroll_paint_styled(&track_only, &bar, (rmgui_rect_t){0, 0, width, height}, &resolved);
            middle = thumb.y + thumb.h / 2;
            for (int x = 0; x < width; ++x) {
                const uint8_t *at = with_thumb.pixels + ((size_t)middle * width + (size_t)x) * 4;
                const uint8_t *under = track_only.pixels + ((size_t)middle * width + (size_t)x) * 4;
                if (x > border && x < width - 1 - border && memcmp(at, under, 4) == 0) {
                    fprintf(stderr, "skin-builtin: %s at %d%%: thumb column %d is unpainted\n", names[name], s, x);
                    CHECK(0);
                }
                for (int y = thumb.y + thumb.h / 4; y < thumb.y + 3 * thumb.h / 4; ++y) {
                    if (memcmp(with_thumb.pixels + ((size_t)y * width + (size_t)x) * 4, at, 4) != 0) {
                        fprintf(stderr, "skin-builtin: %s at %d%%: thumb column %d varies along the bar (row %d)\n",
                                names[name], s, x, y);
                        CHECK(0);
                    }
                }
            }
            /* Past the border and its rim light no neighbouring columns of the middle
             * may differ by more than a gradient. */
            if (s >= 100)
                for (int x = border + 3; x < width - border - 2; ++x)
                    for (int c = 0; c < 3; ++c) {
                        int a = with_thumb.pixels[((size_t)middle * width + (size_t)x) * 4 + (size_t)c];
                        int b = with_thumb.pixels[((size_t)middle * width + (size_t)x - 1) * 4 + (size_t)c];
                        if ((a > b ? a - b : b - a) > 24) {
                            fprintf(stderr, "skin-builtin: lion at %d%%: hard step at column %d\n", s, x);
                            CHECK(0);
                        }
                    }
            rmgui_fb_free(&with_thumb);
            rmgui_fb_free(&track_only);
            rmgui_skin_builtin_destroy(owner);
        }
}

static int mark_ink_y(rmgui_rect_t mark, int x)
{
    unsigned weight = 0, moment = 0;
    for (int y = 0; y < mark.h; ++y) {
        unsigned a = actual.pixels[((size_t)(mark.y + y) * WIDTH + mark.x + x) * 4u + 3u];
        weight += a;
        moment += a * (unsigned)y;
    }
    CHECK(weight >= 128);
    return (int)((moment + weight / 2) / weight);
}

static void selected_choice_marks(void)
{
    static const int scales[] = {100, 137, 200};
    static const rmgui_style_scheme_t palettes[] = {RMGUI_STYLE_SCHEME_AERO, RMGUI_STYLE_SCHEME_AQUA};
    static const rmgui_style_states_t selected_states[] = {GS, GS | GH, GS | GP, GS | GD};
    const rmgui_rect_t row = {8, 9, 70, 58};
    for (size_t name = 0; name < 2; ++name)
        for (size_t tier = 0; tier < sizeof scales / sizeof scales[0]; ++tier) {
            rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
            int scale = scales[tier];
            CHECK(rmgui_style_scheme_apply(&snapshot, palettes[name]) == 0);
            rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create_scaled(names[name], &snapshot, scale, NULL, 0);
            CHECK(owner != NULL);
            const rmgui_skin_binding_t *binding = rmgui_skin_builtin_binding(owner);
            for (int radio = 0; radio <= 1; ++radio) {
                rmgui_skin_part_t mark = radio ? RMGUI_SKIN_PART_RADIO_MARK : RMGUI_SKIN_PART_CHECK_MARK;
                rmgui_skin_part_t face = radio ? RMGUI_SKIN_PART_RADIO_INDICATOR : RMGUI_SKIN_PART_INDICATOR;
                rmgui_choice_kind_t kind = radio ? RMGUI_CHOICE_KIND_RADIO : RMGUI_CHOICE_KIND_CHECK;
                for (size_t state = 0; state < sizeof selected_states / sizeof selected_states[0]; ++state) {
                    rmgui_style_states_t states = selected_states[state];
                    rmgui_style_resolved_t resolved;
                    CHECK(rmgui_style_resolve_with_skins(&snapshot, binding,
                        RMGUI_STYLE_CLASS_CHOICE, states, 16, scale, &resolved) == 0);
                    rmgui_rect_t box = rmgui_choice_indicator_rect(&resolved, scale, row);
                    rmgui_fb_clear(&actual, (rmgui_color_t){0});
                    CHECK(rmgui_skin_paint(&actual, &resolved, RMGUI_SKIN_TARGET_CHOICE,
                        mark, states, box, all, 0, 0) == 1);
                    int antialiased = 0;
                    for (int y = 0; y < box.h; ++y)
                        for (int x = 0; x < box.w; ++x) {
                            size_t at = ((size_t)(box.y + y) * WIDTH + box.x + x) * 4u;
                            unsigned a = actual.pixels[at + 3];
                            antialiased += a > 0 && a < 255;
                            if (radio) {
                                size_t opposite = ((size_t)(box.y + y) * WIDTH +
                                    box.x + box.w - 1 - x) * 4u;
                                CHECK(abs((int)a - (int)actual.pixels[opposite + 3]) <= 1);
                            }
                        }
                    CHECK(antialiased > 0);
                    if (radio) {
                        size_t middle = ((size_t)(box.y + box.h / 2) * WIDTH + box.x + box.w / 2) * 4u;
                        CHECK(actual.pixels[middle + 3] == 255);
                        if (name == 1 && states == GS) {
                            size_t shine = middle - (size_t)(box.h / 8) * WIDTH * 4u;
                            CHECK(actual.pixels[middle + 2] > actual.pixels[middle]);
                            CHECK(actual.pixels[shine + 1] > actual.pixels[middle + 1]);
                        }
                    } else {
                        int left = mark_ink_y(box, box.w * 27 / 100);
                        int elbow = mark_ink_y(box, box.w * 43 / 100);
                        int right = mark_ink_y(box, box.w * 67 / 100);
                        CHECK(elbow > left && left > right);
                    }

                    ground(&expected); ground(&actual);
                    CHECK(rmgui_skin_paint(&expected, &resolved, RMGUI_SKIN_TARGET_CHOICE,
                        face, states, box, all, 0, 0) == 1);
                    CHECK(rmgui_skin_paint(&expected, &resolved, RMGUI_SKIN_TARGET_CHOICE,
                        mark, states, box, all, 0, 0) == 1);
                    rmgui_choice_paint(&actual, NULL, &resolved, scale, row, all, kind, NULL);
                    CHECK(memcmp(actual.pixels, expected.pixels, FRAME_BYTES) == 0);
                    rmgui_draw_stream_t stream = new_stream();
                    rmgui_target_t record = rmgui_target_record(&stream, WIDTH, HEIGHT);
                    rmgui_choice_paint_to(&record, NULL, &resolved, scale, row, all, kind, NULL);
                    CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
                    ground(&expected);
                    CHECK(rmgui_target_submit(&stream, &expected, NULL, 0) == RMGUI_TARGET_OK);
                    CHECK(memcmp(actual.pixels, expected.pixels, FRAME_BYTES) == 0);
                }
            }
            rmgui_skin_builtin_destroy(owner);
        }
}

static void stepper_glyph(rmgui_rect_t box, const rmgui_style_resolved_t *rs,
                          rmgui_skin_part_t part, rmgui_style_states_t states)
{
    int x0 = box.w, x1 = -1, y0 = box.h, y1 = -1, aa = 0;
    rmgui_fb_clear(&actual, (rmgui_color_t){0});
    CHECK(rmgui_skin_paint(&actual, rs, RMGUI_SKIN_TARGET_SCROLLBAR,
        part, states, box, all, 0, 0) == 1);
    for (int y = 0; y < box.h; ++y) for (int x = 0; x < box.w; ++x) {
        unsigned a = actual.pixels[((size_t)(box.y + y) * WIDTH + box.x + x) * 4u + 3u];
        aa += a > 0 && a < 255;
        if (a < 64) continue;
        if (x < x0) x0 = x;
        if (x > x1) x1 = x;
        if (y < y0) y0 = y;
        if (y > y1) y1 = y;
    }
    CHECK(aa > 0 && x0 > 0 && y0 > 0 && x1 < box.w - 1 && y1 < box.h - 1);
    CHECK(abs(x0 + x1 + 1 - box.w) <= 1 && abs(y0 + y1 + 1 - box.h) <= 1);
    CHECK(x1 - x0 >= 2 && y1 - y0 >= 2);
}

static void directional_steppers(void)
{
    static const size_t themes[] = {0, 1, 3};
    static const int scales[] = {100, 125};
    static const rmgui_style_states_t states[] = {0, GH, GP, GD};
    const rmgui_rect_t viewport = {2, 3, WIDTH - 4, HEIGHT - 6};
    for (size_t theme = 0; theme < sizeof themes / sizeof themes[0]; ++theme)
        for (size_t tier = 0; tier < sizeof scales / sizeof scales[0]; ++tier) {
            rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
            snapshot.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_BOTH;
            snapshot.scrollbar.step_size = 20;
            int scale = scales[tier];
            rmgui_skin_builtin_t *owner = rmgui_skin_builtin_create_scaled(
                names[themes[theme]], &snapshot, scale, NULL, 0);
            rmgui_style_resolved_t rs;
            CHECK(owner != NULL);
            CHECK(rmgui_style_resolve_with_skins(&snapshot, rmgui_skin_builtin_binding(owner),
                RMGUI_STYLE_CLASS_SCROLLBAR, 0, 16, scale, &rs) == 0);
            rmgui_scroll_t scroll = {0};
            scroll.axes = RMGUI_SCROLL_AXES_BOTH;
            scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
            scroll.scale_percent = scale;
            scroll.style = &snapshot;
            rmgui_scroll_layout(&scroll, 300, 300, viewport);
            for (size_t i = 0; i < sizeof states / sizeof states[0]; ++i) {
                stepper_glyph(scroll.vertical.decrement, &rs, RMGUI_SKIN_PART_ARROW_UP, states[i]);
                stepper_glyph(scroll.vertical.increment, &rs, RMGUI_SKIN_PART_ARROW_DOWN, states[i]);
                stepper_glyph(scroll.horizontal.decrement, &rs, RMGUI_SKIN_PART_ARROW_LEFT, states[i]);
                stepper_glyph(scroll.horizontal.increment, &rs, RMGUI_SKIN_PART_ARROW_RIGHT, states[i]);
            }

            rmgui_input_t event = {.kind = RMGUI_INPUT_KIND_POINTER_PRESS};
            event.u.pointer.x = scroll.vertical.decrement.x + scroll.vertical.decrement.w / 2;
            event.u.pointer.y = scroll.vertical.decrement.y + scroll.vertical.decrement.h / 2;
            CHECK(rmgui_scroll_input(&scroll, &event).kind == RMGUI_INPUT_RESULT_REFUSED);
            CHECK(!rmgui_scroll_step(&scroll, 1000) && scroll.offset_y == 0);
            event.u.pointer.y = scroll.vertical.increment.y + scroll.vertical.increment.h / 2;
            CHECK(rmgui_scroll_input(&scroll, &event).kind == RMGUI_INPUT_RESULT_CHANGE);
            CHECK(scroll.offset_y == rs.step_size);
            ground(&actual); ground(&expected);
            rmgui_scroll_paint_styled(&actual, &scroll, all, &rs);
            rmgui_draw_stream_t stream = new_stream();
            rmgui_target_t record = rmgui_target_record(&stream, WIDTH, HEIGHT);
            rmgui_scroll_paint_styled_to(&record, &scroll, all, &rs);
            CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
            CHECK(rmgui_target_submit(&stream, &expected, NULL, 0) == RMGUI_TARGET_OK);
            CHECK(memcmp(actual.pixels, expected.pixels, FRAME_BYTES) == 0);
            event.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
            CHECK(rmgui_scroll_input(&scroll, &event).consumed);
            CHECK(!rmgui_scroll_step(&scroll, 1000) && scroll.offset_y == rs.step_size);
            rmgui_skin_builtin_destroy(owner);
        }
}

int main(void)
{
    size_t initial_bytes = live_bytes, initial_blocks = live_blocks;
    invalid_inputs();
    caller_lifetime_and_determinism();
    tiers_tints_and_record();
    source_texel_parity();
    independent_role_edits();
    allocation_failure_cleanup();
    native_frame_rings();
    steady_frames_and_retirement();
    lion_inactive_captions();
    lion_focus_keeps_silhouette();
    scroll_thumb_art();
    even_progress_bars();
    selected_choice_marks();
    directional_steppers();
    CHECK(live_bytes == initial_bytes && live_blocks == initial_blocks);
    printf("skin-builtin: public ownership, tiers, tint, roles, failure cleanup and allocation-free record parity PASS digest=%08x\n", digest);
    return 0;
}
