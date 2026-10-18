#include <rmgui/rmgui.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static uint32_t digest = 2166136261u;
static rmgui_font_t font;
static unsigned char *font_bytes;
static rmgui_fb_t a, b;
static uint8_t pixels[12 * 12 * 4], original[sizeof pixels];
static const rmgui_fb_t sheet = {12, 12, pixels};
static const rmgui_skin_image_t image = {"synthetic", &sheet};
static const rmgui_rect_t all = {0, 0, 120, 96};
static const rmgui_rect_t rect = {9, 11, 89, 68};
static const rmgui_rect_t cut = {11, 13, 81, 59};
static const rmgui_color_t white = {255, 255, 255, 255};

static void expect(int condition, const char *message)
{
    if (!condition) { fprintf(stderr, "skin: FAIL %s\n", message); ++failures; }
}

static void hash(const rmgui_fb_t *fb)
{
    size_t i, count = (size_t)fb->width * (size_t)fb->height * 4;
    for (i = 0; i < count; ++i) { digest ^= fb->pixels[i]; digest *= 16777619u; }
}

static void ground(rmgui_fb_t *fb)
{
    int x, y;
    for (y = 0; y < fb->height; ++y)
        for (x = 0; x < fb->width; ++x) {
            uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
            p[0] = (uint8_t)(x * 3); p[1] = (uint8_t)(y * 5);
            p[2] = (uint8_t)(x + y); p[3] = (uint8_t)(128 + (x % 128));
        }
}

static int equal(void) { return memcmp(a.pixels, b.pixels, 120 * 96 * 4) == 0; }

static int decode(const char *text, rmgui_style_snapshot_t *style,
                  rmgui_skin_t *storage, size_t capacity, rmgui_skin_set_t *set)
{
    char error[RMGUI_STYLE_ERROR_CAP];
    int result = rmgui_style_decode_with_assets_kdl(text, strlen(text), NULL,
                  style, NULL, storage, capacity, set, error, sizeof error);
    if (result != 0) fprintf(stderr, "decode: %s\n", error);
    return result;
}

static void matrix(void)
{
    static const int scales[] = {100, 150, 200, 400};
    int shape, flags;
    size_t i;
    for (shape = 0; shape < 3; ++shape)
        for (flags = 0; flags < 4; ++flags) {
            char text[1600];
            rmgui_skin_t storage[3];
            rmgui_skin_bound_t scratch[3];
            rmgui_skin_set_t set;
            rmgui_skin_binding_t binding;
            rmgui_style_snapshot_t style;
            int top = shape == 1 ? 0 : 1, bottom = shape == 1 ? 0 : 1;
            int height = shape == 1 ? 1 : 3;
            int right = shape == 2 ? 2 : 1;
            if (shape == 2 && flags != 0) continue;
            (void)snprintf(text, sizeof text,
                "schema 3\nskins {\n"
                "skin button face normal sheet=\"synthetic\" tier=100 {\nsource 1 2 3 %d\ninsets 1 %d %d %d\nmode nine-patch\ntile-edges %d\ntile-center %d\nskip-center %d\n}\n"
                "skin button face normal sheet=\"synthetic\" tier=150 {\nsource 5 2 3 %d\ninsets 1 %d %d %d\nmode nine-patch\ntile-edges %d\ntile-center %d\nskip-center %d\n}\n"
                "skin button face normal sheet=\"synthetic\" tier=200 {\nsource 9 2 3 %d\ninsets 1 %d %d %d\nmode nine-patch\ntile-edges %d\ntile-center %d\nskip-center %d\n}\n}\n",
                height, top, right, bottom, flags == 1, flags == 2, flags == 3,
                height, top, right, bottom, flags == 1, flags == 2, flags == 3,
                height, top, right, bottom, flags == 1, flags == 2, flags == 3);
            if (decode(text, &style, storage, 3, &set) != 0) { ++failures; continue; }
            expect(rmgui_skin_bind(&set, &image, 1, scratch, 3, &binding, NULL, 0) == 0,
                   "matrix bind");
            for (i = 0; i < sizeof scales / sizeof scales[0]; ++i) {
                rmgui_style_resolved_t rs;
                size_t tier = i < 3 ? i : 2;
                int scene;
                rmgui_nine_patch_t patch = {{1, top, right, bottom},
                    (uint8_t)(flags == 1), (uint8_t)(flags == 2), (uint8_t)(flags == 3)};
                expect(rmgui_style_resolve_with_skins(&style, &binding,
                    RMGUI_STYLE_CLASS_BUTTON, 0, 14, scales[i], &rs) == 0, "matrix resolve");
                for (scene = 0; scene < 3; ++scene) {
                    rmgui_rect_t destination = scene == 2 ? (rmgui_rect_t){7,8,2,1} : rect;
                    rmgui_rect_t clip = scene == 1 ? cut : all;
                    ground(&a); ground(&b);
                    rmgui_button_paint(&a, &font, &rs, destination, clip, NULL);
                    expect(rmgui_draw_nine_patch(&b, clip, destination, &sheet, storage[tier].source,
                        &patch, scales[i] * 100 / storage[tier].tier_percent, white) == 0,
                        "matrix primitive oracle");
                    expect(equal(), "decode-bind-resolve-button full/clipped/tiny patch oracle");
                    hash(&a);
                }
            }
        }
}

static void states_and_tiers(void)
{
    static const char *const names[] = {"normal", "hover", "pressed", "disabled",
        "selected", "focused", "default", "inactive", "hover+inactive"};
    static const unsigned bits[] = {0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_FOCUSED,
        RMGUI_STYLE_STATE_DEFAULT, RMGUI_STYLE_STATE_INACTIVE,
        RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_INACTIVE};
    static const int scales[] = {100, 125, 150, 175, 200, 400};
    static const int sources[] = {0, 1, 1, 2, 2, 2};
    char text[4096];
    size_t used = (size_t)snprintf(text, sizeof text, "schema 3\nskins {\n");
    rmgui_skin_t storage[32];
    rmgui_skin_bound_t scratch[32];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs;
    size_t i;
    for (i = 0; i < sizeof names / sizeof names[0]; ++i)
        used += (size_t)snprintf(text + used, sizeof text - used,
            "skin button face %s sheet=\"synthetic\" tier=100 {\nsource %u 0 1 1\nmode tile\n}\n",
            names[i], (unsigned)i);
    (void)snprintf(text + used, sizeof text - used, "}\n");
    if (decode(text, &style, storage, 32, &set) != 0) { ++failures; return; }
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 32, &binding, NULL, 0) == 0, "state bind");
    for (i = 0; i < sizeof bits / sizeof bits[0]; ++i) {
        unsigned state = bits[i];
        if (i == 1) state |= RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED | RMGUI_STYLE_STATE_DEFAULT;
        if (i == 2) state |= RMGUI_STYLE_STATE_HOVER;
        if (i == 3) state |= RMGUI_STYLE_STATE_PRESSED | RMGUI_STYLE_STATE_HOVER;
        if (i == 4) state |= RMGUI_STYLE_STATE_FOCUSED | RMGUI_STYLE_STATE_DEFAULT;
        if (i == 5) state |= RMGUI_STYLE_STATE_DEFAULT;
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
                    (rmgui_style_states_t)state, 14, 100, &rs) == 0, "state resolve");
        ground(&a); ground(&b);
        rmgui_button_paint(&a, &font, &rs, rect, cut, NULL);
        expect(rmgui_draw_tile(&b, cut, rect, &sheet, (rmgui_rect_t){(int)i, 0, 1, 1},
                              0, 0, 100, white) == 0, "state oracle");
        expect(equal(), "exact state art and priority"); hash(&a);
    }
    expect(decode("schema 3\nskins {\n"
        "skin button face normal sheet=\"synthetic\" tier=100 {\nsource 0 0 1 1\nmode tile\n}\n"
        "skin button face normal sheet=\"synthetic\" tier=150 {\nsource 1 0 1 1\nmode tile\n}\n"
        "skin button face normal sheet=\"synthetic\" tier=200 {\nsource 2 0 1 1\nmode tile\n}\n}\n",
        &style, storage, 32, &set) == 0, "tier decode");
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 32, &binding, NULL, 0) == 0, "tier bind");
    for (i = 0; i < sizeof scales / sizeof scales[0]; ++i) {
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
                    0, 14, scales[i], &rs) == 0, "tier resolve");
        ground(&a); ground(&b);
        rmgui_button_paint(&a, &font, &rs, rect, all, NULL);
        expect(rmgui_draw_tile(&b, all, rect, &sheet,
            (rmgui_rect_t){sources[i], 0, 1, 1}, 0, 0, 100, white) == 0, "tier oracle");
        expect(equal(), "smallest tier at or above request else largest"); hash(&a);
    }
    set.entries = &storage[2]; set.count = 1;
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 32, &binding, NULL, 0) == 0, "single tier bind");
    expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
                0, 14, 100, &rs) == 0, "single tier resolve");
    ground(&a); ground(&b);
    rmgui_button_paint(&a, &font, &rs, rect, all, NULL);
    expect(rmgui_draw_tile(&b, all, rect, &sheet, storage[2].source, 0, 0, 50, white) == 0, "single tier oracle");
    expect(equal(), "only tier 200 serves scale 100");
}

static void fallback_and_transparency(void)
{
    rmgui_skin_t storage[2];
    rmgui_skin_bound_t scratch[2];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs, plain;
    expect(decode("schema 3\nskins {\nskin button face normal sheet=\"synthetic\" tier=100 {\nsource 0 0 1 1\nmode tile\n}\n}\n",
                  &style, storage, 2, &set) == 0, "partial decode");
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 2, &binding, NULL, 0) == 0, "partial bind");
    expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
        RMGUI_STYLE_STATE_HOVER, 14, 100, &rs) == 0, "partial resolve");
    expect(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_BUTTON,
        RMGUI_STYLE_STATE_HOVER, 14, 100, &plain) == 0, "plain hover resolve");
    ground(&a); ground(&b);
    rmgui_button_paint(&a, &font, &rs, rect, all, "hover");
    rmgui_button_paint(&b, &font, &plain, rect, all, "hover");
    expect(equal(), "missing hover is procedural hover, never normal artwork"); hash(&a);
    storage[0].source = (rmgui_rect_t){11, 11, 1, 1};
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 2, &binding, NULL, 0) == 0, "transparent bind");
    expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
        0, 14, 100, &rs) == 0, "transparent resolve");
    ground(&a); ground(&b);
    expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
        0, rect, all, 0, 0) == 1, "transparent authored skin present");
    rmgui_button_paint(&a, &font, &rs, rect, all, NULL);
    expect(equal(), "transparent skin suppresses procedural face");
    expect(rmgui_skin_paint(NULL, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
        0, rect, all, 0, 0) == 0, "null paint refusal");
    expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
        0, (rmgui_rect_t){0,0,0,0}, all, 0, 0) == 0, "empty paint refusal");
}

static void refusals(void)
{
    rmgui_skin_t declarations[2] = {0};
    rmgui_skin_bound_t scratch[2];
    rmgui_skin_set_t set = {declarations, 1};
    rmgui_skin_binding_t out, before;
    rmgui_skin_image_t images[2] = {image, image};
    rmgui_fb_t alias = {1, 1, pixels + 4};
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs, saved;
    char error[64];
    memcpy(declarations[0].sheet, "synthetic", sizeof "synthetic");
    declarations[0].source = (rmgui_rect_t){0,0,3,3};
    declarations[0].tier_percent = 100;
    declarations[1] = declarations[0];
    memset(&before, 0x5a, sizeof before); out = before;
#define REFUSE(label) do { expect(rmgui_skin_bind(&set, images, 1, scratch, 2, &out, error, sizeof error) == -1, label); expect(memcmp(&out, &before, sizeof out) == 0 && error[0] != 0, "bind refusal transactional diagnostic"); } while (0)
    images[0].name = "absent"; REFUSE("name mismatch"); images[0] = image;
    images[0].name = "Upper_case"; REFUSE("strict sheet identifiers"); images[0] = image;
    declarations[0].source.x = 12; REFUSE("source OOB"); declarations[0].source.x = 0;
    declarations[0].left = 4; REFUSE("inset OOB"); declarations[0].left = 0;
    declarations[0].mode = 2; REFUSE("invalid mode"); declarations[0].mode = 0;
    declarations[0].tier_percent = 125; REFUSE("invalid tier"); declarations[0].tier_percent = 100;
    declarations[0].states = RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_FOCUSED;
    REFUSE("unnormalized declaration state"); declarations[0].states = 0;
    declarations[0].left = 3; declarations[0].tile_center = 1;
    REFUSE("tiled zero-width middle"); declarations[0].left = 0; declarations[0].tile_center = 0;
    set.count = 2; REFUSE("duplicate tuple");
    declarations[0].tier_percent = 200; REFUSE("unsorted tuples");
    declarations[0].tier_percent = 100; set.count = 1;
    expect(rmgui_skin_bind(&set, images, 2, scratch, 2, &out, error, sizeof error) == -1 &&
           memcmp(&out, &before, sizeof out) == 0, "duplicate image names transactional");
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 0, &out, error, sizeof error) == -1 &&
           memcmp(&out, &before, sizeof out) == 0, "scratch capacity transactional");
    expect(rmgui_skin_bind(NULL, &image, 1, scratch, 2, &out, error, sizeof error) == -1 &&
           memcmp(&out, &before, sizeof out) == 0, "null set transactional");
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 2, &out, error, sizeof error) == 0, "valid refusal fixture");
    style = *rmgui_style_builtin();
    expect(rmgui_style_resolve_with_skins(&style, &out, RMGUI_STYLE_CLASS_BUTTON, 0, 14, 100, &rs) == 0, "alias resolve");
    expect(rmgui_skin_paint((rmgui_fb_t *)&sheet, &rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, 0, rect, all, 0, 0) == 0, "sheet destination alias refused");
    expect(rmgui_skin_paint(&alias, &rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, 0, rect, all, 0, 0) == 0, "partial pixel storage alias refused");
    memset(&saved, 0x5a, sizeof saved); rs = saved;
    expect(rmgui_style_resolve_with_skins(NULL, &out, RMGUI_STYLE_CLASS_BUTTON,
        0, 14, 100, &rs) == -1 && memcmp(&rs, &saved, sizeof rs) == 0, "resolve transactional");
#undef REFUSE
}

static void tile_and_tint(void)
{
    static const int scales[] = {100,125,150,200,400};
    static const unsigned alphas[] = {0,128,255};
    rmgui_skin_t storage[1];
    rmgui_skin_bound_t scratch[1];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs;
    size_t i, j;
    expect(decode("schema 3\nskins {\nskin button face normal sheet=\"synthetic\" tier=100 {\nsource 0 1 3 3\nmode tile\ntint accent\n}\n}\n",
        &style, storage, 1, &set) == 0, "tile role decode");
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 1, &binding, NULL, 0) == 0, "tile role bind");
    for (i = 0; i < sizeof scales / sizeof scales[0]; ++i) {
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
            0, 14, scales[i], &rs) == 0, "tile resolve");
        ground(&a); ground(&b);
        expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
            0, rect, cut, -7, 5) == 1, "anchored tile paint");
        expect(rmgui_skin_paint(&b, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
            0, (rmgui_rect_t){rect.x-3,rect.y-2,rect.w+8,rect.h+5}, cut, -7, 5) == 1, "moved tile paint");
        expect(equal(), "moved child overlap retains surface phase"); hash(&a);
        ground(&a); ground(&b);
        expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
            0, rect, cut, -6, 5) == 1, "animated tile paint");
        expect(rmgui_draw_tile(&b, cut, rect, &sheet, storage[0].source, -6, 5,
            scales[i], style.colors.accent) == 0, "animated tile oracle");
        expect(equal(), "animated device offset exact");
    }
    for (i = 0; i < 3; ++i) for (j = 0; j < 3; ++j) {
        rmgui_color_t tint = {70, 180, 230, (uint8_t)alphas[j]};
        storage[0].source = (rmgui_rect_t){(int)i, 1, 1, 1};
        style.colors.accent = tint;
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
            0, 14, 100, &rs) == 0, "tint resolve");
        ground(&a); ground(&b);
        rmgui_button_paint(&a, &font, &rs, rect, cut, NULL);
        expect(rmgui_draw_tile(&b, cut, rect, &sheet, storage[0].source, 0, 0, 100, tint) == 0, "tint scalar oracle");
        expect(equal(), "role/source alpha combinations"); hash(&a);
        storage[0].tint_kind = RMGUI_SKIN_TINT_LITERAL; storage[0].tint = tint;
        ground(&a); rmgui_button_paint(&a, &font, &rs, rect, cut, NULL);
        expect(equal(), "literal tint oracle");
        storage[0].tint_kind = RMGUI_SKIN_TINT_ROLE;
    }
    {
        rmgui_style_palette_t palette;
        rmgui_style_palette_refs_t refs = {0};
        refs.roles[RMGUI_STYLE_ROLE_ACCENT] = (rmgui_style_palette_ref_t){RMGUI_STYLE_PALETTE_ROLE, 0};
        storage[0].source = (rmgui_rect_t){2,0,1,1};
        for (i = 0; i < 2; ++i) {
            expect(rmgui_style_palette_builtin(i == 0 ? RMGUI_STYLE_SCHEME_DEFAULT : RMGUI_STYLE_SCHEME_NORD,
                &palette) == 0, "tint palette fixture");
            expect(rmgui_style_palette_apply(&style, &palette, &refs) == 0, "tint palette apply");
            expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
                0, 14, 100, &rs) == 0, "tint palette resolve");
            ground(&a); ground(&b);
            rmgui_button_paint(&a, &font, &rs, rect, cut, NULL);
            expect(rmgui_draw_tile(&b, cut, rect, &sheet, storage[0].source, 0, 0, 100,
                palette.roles.accent) == 0, "palette role tint oracle");
            expect(equal(), "role tint follows complete palette replacement"); hash(&a);
        }
    }
    storage[0].tint_kind = RMGUI_SKIN_TINT_NONE;
    ground(&a); rmgui_button_paint(&a, &font, &rs, rect, cut, NULL);
    style.colors.accent = (rmgui_color_t){230,10,20,255};
    expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
        0, 14, 100, &rs) == 0, "palette swap resolve");
    ground(&b); rmgui_button_paint(&b, &font, &rs, rect, cut, NULL);
    expect(equal(), "untinted semantic pixels unaffected by palette swap");
}

static void element(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs, int kind)
{
    rmgui_slider_t slider;
    rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT];
    int i;
    switch (kind) {
    case 0: rmgui_button_paint(fb, &font, rs, rect, cut, "Button"); break;
    case 1: rmgui_dropdown_paint(fb, &font, rs, rect, cut, "Dropdown"); break;
    case 2:
        expect(rmgui_slider_init(&slider, 0, 100, 40) == 0, "slider fixture");
        rmgui_slider_paint(fb, rs, rect, cut, &slider, NULL, 0); break;
    case 3:
    case 4:
        rmgui_choice_paint(fb, &font, rs, rs->scale_percent, rect, cut,
            kind == 3 ? RMGUI_CHOICE_KIND_CHECK : RMGUI_CHOICE_KIND_RADIO, "Selected");
        break;
    case 5: rmgui_list_row_paint(fb, &font, rs, rect, cut, "List row"); break;
    case 6: rmgui_tab_paint(fb, &font, rs, rect, cut, "Tab text"); break;
    case 7:
        for (i = 0; i < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++i) actions[i] = *rs;
        rmgui_context_menu_paint(fb, &font, rs, actions, rect, cut); break;
    }
}

static void painters(void)
{
    static const char *const targets[] = {"button face", "dropdown face", "slider thumb",
        "choice indicator", "choice indicator", "list-row face", "tab face", "context-menu face"};
    static const rmgui_style_class_t classes[] = {RMGUI_STYLE_CLASS_BUTTON,
        RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_CLASS_SLIDER, RMGUI_STYLE_CLASS_CHOICE,
        RMGUI_STYLE_CLASS_CHOICE, RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_CLASS_TAB,
        RMGUI_STYLE_CLASS_CONTEXT_MENU};
    int kind, scale;
    for (kind = 0; kind < 8; ++kind) for (scale = 100; scale <= 200; scale += 100) {
        char text[512];
        rmgui_skin_t storage[1];
        rmgui_skin_bound_t scratch[1];
        rmgui_skin_set_t set;
        rmgui_skin_binding_t binding, saved_binding;
        rmgui_style_snapshot_t style;
        rmgui_style_resolved_t rs, plain;
        rmgui_style_states_t states = RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_SELECTED;
        (void)snprintf(text, sizeof text,
            "schema 3\nskins {\nskin %s normal sheet=\"synthetic\" tier=100 {\nsource 0 0 3 3\nmode tile\n}\n}\n", targets[kind]);
        expect(decode(text, &style, storage, 1, &set) == 0, "painter decode");
        expect(rmgui_skin_bind(&set, &image, 1, scratch, 1, &binding, NULL, 0) == 0, "painter bind");
        saved_binding = binding;
        expect(rmgui_style_resolve_with_skins(&style, &binding, classes[kind],
            states, 14, scale, &rs) == 0, "painter resolve");
        expect(rmgui_style_resolve(&style, classes[kind], states, 14, scale, &plain) == 0, "painter plain resolve");
        ground(&a); ground(&b);
        element(&a, &rs, kind); element(&b, &plain, kind);
        expect(equal(), "every missing selected interaction paints full procedural branch"); hash(&a);
        storage[0].source = (rmgui_rect_t){11,11,1,1};
        storage[0].states = kind == 0 ? RMGUI_STYLE_STATE_DISABLED : RMGUI_STYLE_STATE_SELECTED;
        expect(rmgui_skin_bind(&set, &image, 1, scratch, 1, &binding, NULL, 0) == 0, "transparent part bind");
        states = storage[0].states;
        expect(rmgui_style_resolve_with_skins(&style, &binding, classes[kind],
            states, 14, scale, &rs) == 0, "transparent part resolve");
        expect(rmgui_style_resolve(&style, classes[kind], states, 14, scale, &plain) == 0, "transparent part plain");
        if (kind == 2) {
            plain.thumb = (rmgui_color_t){0,0,0,0};
            plain.border = (rmgui_color_t){0,0,0,0};
        } else {
            plain.background = plain.border = plain.overlay_disabled = (rmgui_color_t){0,0,0,0};
            if (kind == 7) plain.item_background = (rmgui_color_t){0,0,0,0};
        }
        ground(&a); ground(&b);
        element(&a, &rs, kind); element(&b, &plain, kind);
        expect(equal(), "authored transparent part retains original text and selected marks"); hash(&a);
        expect(memcmp(&binding, &saved_binding, sizeof binding) == 0, "paint leaves published binding unchanged");
    }
    {
        rmgui_skin_t storage[1];
        rmgui_skin_bound_t scratch[1];
        rmgui_skin_set_t set;
        rmgui_skin_binding_t binding;
        rmgui_style_snapshot_t style;
        rmgui_style_resolved_t rs;
        rmgui_slider_t slider;
        rmgui_rect_t track, fill, thumb;
        expect(decode("schema 3\nskins {\nskin slider track normal sheet=\"synthetic\" tier=100 {\nsource 0 0 1 1\nmode tile\n}\n}\n",
            &style, storage, 1, &set) == 0, "partial slider decode");
        expect(rmgui_skin_bind(&set, &image, 1, scratch, 1, &binding, NULL, 0) == 0, "partial slider bind");
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_SLIDER,
            0, 14, 100, &rs) == 0, "partial slider resolve");
        expect(rmgui_slider_init(&slider, 0, 100, 40) == 0, "partial slider init");
        track = (rmgui_rect_t){rect.x+rs.thumb_width/2,
            rect.y+(rect.h-rs.track_height)/2, rect.w-rs.thumb_width, rs.track_height};
        fill = track; fill.w = track.w * 40 / 100;
        thumb = rmgui_slider_thumb_rect(&slider, &rs, rect);
        ground(&a); ground(&b);
        rmgui_slider_paint(&a, &rs, rect, cut, &slider, NULL, 0);
        expect(rmgui_draw_tile(&b, cut, track, &sheet, storage[0].source, 0, 0, 100, white) == 0,
            "partial slider track oracle");
        rmgui_draw_fill_rect(&b, rmgui_rect_intersect(fill, cut), rs.track_filled);
        rmgui_draw_fill_rect(&b, rmgui_rect_intersect(thumb, cut), rs.thumb);
        rmgui_draw_fill_rect(&b, rmgui_rect_intersect((rmgui_rect_t){thumb.x,thumb.y,thumb.w,1}, cut), rs.border);
        rmgui_draw_fill_rect(&b, rmgui_rect_intersect((rmgui_rect_t){thumb.x,thumb.y+thumb.h-1,thumb.w,1}, cut), rs.border);
        rmgui_draw_fill_rect(&b, rmgui_rect_intersect((rmgui_rect_t){thumb.x,thumb.y+1,1,thumb.h-2}, cut), rs.border);
        rmgui_draw_fill_rect(&b, rmgui_rect_intersect((rmgui_rect_t){thumb.x+thumb.w-1,thumb.y+1,1,thumb.h-2}, cut), rs.border);
        expect(equal(), "missing fill preserves present track skin and full procedural fill/thumb"); hash(&a);
    }
}

/* The actual bind/resolve/fill implementations under translation-unit-local
 * allocation counters. Decoder and framebuffer/font setup are excluded. */
static size_t allocator_calls;
#define malloc(n) (++allocator_calls, malloc(n))
#define calloc(n,s) (++allocator_calls, calloc(n,s))
#define realloc(p,n) (++allocator_calls, realloc(p,n))
#define free(p) (++allocator_calls, free(p))
#define rmgui_skin_bind counted_skin_bind
#define rmgui_skin_paint counted_skin_paint
#define rmgui_style_resolve_with_skins counted_resolve_with_skins
#define rmgui_style_resolve counted_resolve
#define rmgui_style_resolve_desktop counted_resolve_desktop
#define rmgui_style_states_name counted_states_name
#define rmgui_draw_nine_patch counted_nine_patch
#define rmgui_draw_tile counted_tile
#include "../rmgui/core/style_resolve.c"
#include "../rmgui/core/image_fill.c"
#include "../rmgui/core/skin.c"
#undef rmgui_draw_tile
#undef rmgui_draw_nine_patch
#undef rmgui_style_resolve
#undef rmgui_style_states_name
#undef rmgui_style_resolve_desktop
#undef rmgui_style_resolve_with_skins
#undef rmgui_skin_paint
#undef rmgui_skin_bind
#undef free
#undef realloc
#undef calloc
#undef malloc

static void allocation_contract(void)
{
    rmgui_skin_t storage[1];
    rmgui_skin_bound_t scratch[1];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs;
    size_t before;
    expect(decode("schema 3\nskins {\nskin button face normal sheet=\"synthetic\" tier=100 {\nsource 0 0 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n}\n",
        &style, storage, 1, &set) == 0, "allocation fixture decode");
    before = allocator_calls;
    expect(counted_skin_bind(&set, &image, 1, scratch, 1, &binding, NULL, 0) == 0, "allocation bind");
    expect(counted_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
        0, 14, 100, &rs) == 0, "allocation resolve");
    expect(counted_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
        0, rect, cut, 0, 0) == 1, "allocation patch paint");
    storage[0].left = storage[0].top = storage[0].right = storage[0].bottom = 0;
    storage[0].mode = RMGUI_SKIN_TILE;
    expect(counted_skin_bind(&set, &image, 1, scratch, 1, &binding, NULL, 0) == 0, "allocation tile bind");
    expect(counted_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
        0, rect, cut, -3, 7) == 1, "allocation tile paint");
    expect(allocator_calls == before, "bind/resolve/paint allocator counters unchanged");
}

static int setup(const char *path)
{
    FILE *file = fopen(path, "rb");
    long length;
    int x, y;
    if (file == NULL) return -1;
    if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) <= 0 ||
        fseek(file, 0, SEEK_SET) != 0) { fclose(file); return -1; }
    font_bytes = malloc((size_t)length);
    if (font_bytes == NULL || fread(font_bytes, 1, (size_t)length, file) != (size_t)length) {
        fclose(file); return -1;
    }
    fclose(file);
    if (rmgui_font_init(&font, font_bytes, (size_t)length) != 0 ||
        rmgui_fb_alloc(&a, 120, 96) != 0 || rmgui_fb_alloc(&b, 120, 96) != 0) return -1;
    for (y = 0; y < 12; ++y) for (x = 0; x < 12; ++x) {
        uint8_t *p = pixels + (y * 12 + x) * 4;
        p[0] = (uint8_t)(20+x*17); p[1] = (uint8_t)(30+y*19);
        p[2] = (uint8_t)(240-x*11-y*3); p[3] = (uint8_t)(y == 1 ? (x%3 == 0 ? 0 : x%3 == 1 ? 128 : 255) : 255);
    }
    pixels[sizeof pixels-1] = 0;
    memcpy(original, pixels, sizeof pixels);
    return 0;
}

int main(int argc, char **argv)
{
    int only_digest = argc == 3 && strcmp(argv[1], "--digest") == 0;
    if ((!only_digest && argc != 2) || setup(argv[argc-1]) != 0) return 2;
    matrix(); states_and_tiers(); fallback_and_transparency(); refusals(); tile_and_tint(); painters();
    allocation_contract();
    expect(memcmp(original, pixels, sizeof pixels) == 0, "borrowed source bytes never written");
    rmgui_fb_free(&a); rmgui_fb_free(&b); rmgui_font_fini(&font); free(font_bytes);
    if (failures != 0) return 1;
    if (only_digest) printf("digest=%08lx\n", (unsigned long)digest);
    else puts("skin: decode/bind/resolve/paint matrix, priority, tiers, fallback, alpha, anchoring and transactional refusals PASS");
    return 0;
}
