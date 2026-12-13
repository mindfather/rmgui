#include <rmgui/style_kdl.h>
#include <rmgui/rmgui.h>
#include "skin_internal.h"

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
static const rmgui_context_menu_item_t menu_items[] = {
    {"Cut", RMGUI_CONTEXT_MENU_ACTION_CUT, 0, 0},
    {"Copy", RMGUI_CONTEXT_MENU_ACTION_COPY, 0, 0},
    {"Paste", RMGUI_CONTEXT_MENU_ACTION_PASTE, 0, 0},
    {"Select all", RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL, 0, 1}
};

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

static int same_declaration(const rmgui_skin_t *a, const rmgui_skin_t *b)
{
    rmgui_skin_t x=*a, y=*b;
    if (strcmp(x.sheet,y.sheet)!=0) return 0;
    y.sheet=x.sheet;
    return memcmp(&x,&y,sizeof x)==0;
}

static int decode(const char *text, rmgui_style_snapshot_t *style,
                  rmgui_skin_t *storage, size_t capacity, rmgui_skin_set_t *set)
{
    char error[RMGUI_STYLE_ERROR_CAP];
    static char names[2][RMGUI_STYLE_DEFAULT_MAX_BYTES];
    static unsigned half;
    half ^= 1u;
    int result = rmgui_style_decode_with_assets_kdl(text, strlen(text), 0, NULL,
                  style, NULL, storage, capacity, names[half], sizeof names[half], set, error, sizeof error);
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
    declarations[0].sheet = "synthetic";
    declarations[0].source = (rmgui_rect_t){0,0,3,3};
    declarations[0].tier_percent = 100;
    declarations[1] = declarations[0];
    memset(&before, 0x5a, sizeof before); out = before;
#define REFUSE(label) do { expect(rmgui_skin_bind(&set, images, 1, scratch, 2, &out, error, sizeof error) == -1, label); expect(memcmp(&out, &before, sizeof out) == 0 && error[0] != 0, "bind refusal transactional diagnostic"); } while (0)
    images[0].name = "absent"; REFUSE("name mismatch"); images[0] = image;
    images[0].name = "Upper_case"; REFUSE("strict sheet identifiers"); images[0] = image;
    declarations[0].source.x = 12; REFUSE("source OOB"); declarations[0].source.x = 0;
    declarations[0].left = 4; REFUSE("inset OOB"); declarations[0].left = 0;
    declarations[0].mode = 255; REFUSE("invalid mode");
    declarations[0].mode = RMGUI_SKIN_DROPDOWN_PATCH;
    declarations[0].right = 1; REFUSE("trailing well on non-dropdown");
    declarations[0].target = RMGUI_SKIN_TARGET_DROPDOWN;
    declarations[0].right = 0; REFUSE("missing trailing well");
    declarations[0] = declarations[1];
    declarations[0].tier_percent = 49; REFUSE("tier below 50"); declarations[0].tier_percent = 100;
    declarations[0].tier_percent = 401; REFUSE("tier above 400"); declarations[0].tier_percent = 100;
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
    {
        char name[257];
        rmgui_skin_image_t long_image = {name, &sheet};
        memset(name, 'a', sizeof name - 1); name[sizeof name - 1] = 0;
        declarations[0].sheet = name;
        expect(rmgui_skin_bind(&set, &long_image, 1, scratch, 2, &out, error,
            sizeof error) == 0, "borrowed names exceed the former name limit");
        before = out;
        declarations[0].sheet = NULL;
        expect(rmgui_skin_bind(&set, &long_image, 1, scratch, 2, &out, error,
            sizeof error) == -1 && memcmp(&out, &before, sizeof out) == 0,
            "NULL declaration name refuses without publishing");
    }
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
    rmgui_context_menu_t menu;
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
        expect(rmgui_context_menu_init(&menu, menu_items,
            RMGUI_CONTEXT_MENU_ACTION_COUNT) == 0, "menu fixture");
        for (i = 0; i < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++i) actions[i] = *rs;
        rmgui_context_menu_paint(fb, &font, &menu, rs, actions, rect, cut); break;
    }
}

static void painters(void)
{
    static const char *const targets[] = {"button face", "dropdown face", "slider thumb",
        "choice indicator", "choice radio-indicator", "list-row face", "tab face", "context-menu face"};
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
        }
        ground(&a); ground(&b);
        element(&a, &rs, kind); element(&b, &plain, kind);
        expect(equal(), "authored transparent part retains original text and selected marks"); hash(&a);
        expect(memcmp(&binding, &saved_binding, sizeof binding) == 0, "paint leaves published binding unchanged");
    }
    {
        rmgui_style_snapshot_t style;
        rmgui_style_resolved_t rs, actions[RMGUI_CONTEXT_MENU_ACTION_COUNT];
        rmgui_context_menu_t menu;
        int action;
        style = *rmgui_style_builtin();
        expect(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_CONTEXT_MENU,
            0, 14, 100, &rs) == 0, "none menu row resolve");
        rs.background.a = 0;
        rs.border_width = rs.separator_gap = rs.padding_y = 0;
        rs.item_height = 6;
        expect(rmgui_context_menu_init(&menu, menu_items,
            RMGUI_CONTEXT_MENU_ACTION_COUNT) == 0, "menu rows fixture");
        ground(&a); ground(&b);
        for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action) {
            rmgui_rect_t row = rmgui_context_menu_action_rect(&menu, &rs, rect,
                (size_t)action);
            actions[action] = rs;
            actions[action].item_background = (rmgui_color_t){
                (uint8_t)(30 + action * 20), 70, 120, 255};
            rmgui_draw_fill_rect(&b, rmgui_rect_intersect(row, cut),
                actions[action].item_background);
        }
        rmgui_context_menu_paint(&a, NULL, &menu, &rs, actions, rect, cut);
        expect(equal(), "none menu rows retain exact procedural background pixels");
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

static void directional_arrow_hooks(void)
{
    rmgui_skin_t storage[4];
    rmgui_skin_bound_t scratch[4];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    int scale, direction;
    expect(decode("schema 3\nskins {\n"
        "skin scrollbar arrow-up normal sheet=synthetic tier=100 { source 1 1 1 1; mode tile; }\n"
        "skin scrollbar arrow-down normal sheet=synthetic tier=100 { source 2 1 1 1; mode tile; }\n"
        "skin scrollbar arrow-left normal sheet=synthetic tier=100 { source 3 1 1 1; mode tile; }\n"
        "skin scrollbar arrow-right normal sheet=synthetic tier=100 { source 4 1 1 1; mode tile; }\n"
        "}\n", &style, storage, 4, &set) == 0, "directional arrow decode");
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 4, &binding, NULL, 0) == 0,
        "directional arrow bind");
    style.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_BOTH;
    for (scale = 100; scale <= 200; scale += 50) {
        rmgui_style_resolved_t rs, plain;
        rmgui_scroll_t scroll = {0};
        rmgui_rect_t arrows[4];
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_SCROLLBAR,
            0, 14, scale, &rs) == 0, "directional arrow resolve");
        scroll.style = &style; scroll.scale_percent = scale;
        scroll.axes = RMGUI_SCROLL_AXES_BOTH;
        scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
        rmgui_scroll_layout(&scroll, 500, 500, all);
        expect(rmgui_scroll_set_offset(&scroll, RMGUI_SCROLL_AXES_X, 50),
            "horizontal arrows away from endpoints");
        expect(rmgui_scroll_set_offset(&scroll, RMGUI_SCROLL_AXES_Y, 50),
            "vertical arrows away from endpoints");
        arrows[0] = scroll.vertical.decrement;
        arrows[1] = scroll.vertical.increment;
        arrows[2] = scroll.horizontal.decrement;
        arrows[3] = scroll.horizontal.increment;
        plain = rs; plain.skin = NULL; plain.skin_colors = NULL;
        plain.glyph.a = plain.glyph_disabled.a = 0;
        for (direction = 0; direction < 4; ++direction) {
            rmgui_rect_t clip = arrows[direction];
            expect(clip.w > 0 && clip.h > 0, "directional arrow fixture has geometry");
            ground(&a); ground(&b);
            rmgui_scroll_paint_styled(&a, &scroll, clip, &rs);
            rmgui_scroll_paint_styled(&b, &scroll, clip, &plain);
            expect(rmgui_draw_tile(&b, clip, clip, &sheet, storage[direction].source,
                0, 0, scale, white) == 0, "directional arrow glyph oracle");
            expect(equal(), "directional glyph replaces ink once, retaining face and border");
        }
        scroll.vertical.hover = RMGUI_SCROLL_PART_DECREMENT;
        plain = rs; plain.skin = NULL; plain.skin_colors = NULL;
        ground(&a); ground(&b);
        rmgui_scroll_paint_styled(&a, &scroll, arrows[0], &rs);
        rmgui_scroll_paint_styled(&b, &scroll, arrows[0], &plain);
        expect(equal(), "missing directional hover skin retains exact procedural glyph");
        {
            rmgui_skin_t legacy[3] = {storage[0], storage[1], storage[0]};
            rmgui_skin_bound_t legacy_bound[3];
            rmgui_skin_binding_t legacy_binding;
            rmgui_skin_set_t legacy_set = {legacy, 2};
            legacy[0].part = RMGUI_SKIN_PART_DECREMENT;
            legacy[1].part = RMGUI_SKIN_PART_INCREMENT;
            legacy[2].source = (rmgui_rect_t){4, 1, 1, 1};
            scroll.vertical.hover = RMGUI_SCROLL_PART_NONE;
            expect(rmgui_skin_bind(&legacy_set, &image, 1, legacy_bound, 3,
                &legacy_binding, NULL, 0) == 0, "combined arrow skin bind");
            rs.skin = &legacy_binding;
            for (direction = 0; direction < 4; ++direction) {
                rmgui_rect_t clip = arrows[direction];
                ground(&a); ground(&b);
                rmgui_scroll_paint_styled(&a, &scroll, clip, &rs);
                expect(rmgui_draw_tile(&b, clip, clip, &sheet, legacy[direction & 1].source,
                    0, 0, scale, white) == 0, "combined arrow primitive oracle");
                expect(equal(), "combined decrement/increment skins suppress procedural glyph overpaint");
            }
            legacy_set.count = 3;
            expect(rmgui_skin_bind(&legacy_set, &image, 1, legacy_bound, 3,
                &legacy_binding, NULL, 0) == 0, "combined arrow plus directional glyph bind");
            ground(&a); ground(&b);
            rmgui_scroll_paint_styled(&a, &scroll, arrows[0], &rs);
            expect(rmgui_draw_tile(&b, arrows[0], arrows[0], &sheet, legacy[0].source,
                0, 0, scale, white) == 0, "combined arrow layer oracle");
            expect(rmgui_draw_tile(&b, arrows[0], arrows[0], &sheet, legacy[2].source,
                0, 0, scale, white) == 0, "directional glyph overlay oracle");
            expect(equal(), "directional glyph still overlays a present combined arrow skin");
        }
    }
}

static void declaration_capacity(void)
{
    static const struct { uint8_t target, part; } tuples[] = {
        {RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_DROPDOWN, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_SLIDER, RMGUI_SKIN_PART_TRACK},
        {RMGUI_SKIN_TARGET_SLIDER, RMGUI_SKIN_PART_FILL},
        {RMGUI_SKIN_TARGET_SLIDER, RMGUI_SKIN_PART_THUMB},
        {RMGUI_SKIN_TARGET_CHOICE, RMGUI_SKIN_PART_INDICATOR},
        {RMGUI_SKIN_TARGET_CHOICE, RMGUI_SKIN_PART_RADIO_INDICATOR},
        {RMGUI_SKIN_TARGET_LIST_ROW, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_TEXT_FIELD, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_TAB, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_BODY},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_CARD},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_TITLE},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_CLOSE},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_MINIMIZE},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_MAXIMIZE},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_RESTORE},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_CLOSE_GLYPH},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_MINIMIZE_GLYPH},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_MAXIMIZE_GLYPH},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_RESTORE_GLYPH},
        {RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_SHADOW},
        {RMGUI_SKIN_TARGET_CONTEXT_MENU, RMGUI_SKIN_PART_FACE},
        {RMGUI_SKIN_TARGET_PROGRESS, RMGUI_SKIN_PART_TRACK},
        {RMGUI_SKIN_TARGET_PROGRESS, RMGUI_SKIN_PART_FILL},
        {RMGUI_SKIN_TARGET_PROGRESS, RMGUI_SKIN_PART_STRIPES},
        {RMGUI_SKIN_TARGET_SCROLLBAR, RMGUI_SKIN_PART_TRACK},
        {RMGUI_SKIN_TARGET_SCROLLBAR, RMGUI_SKIN_PART_THUMB},
        {RMGUI_SKIN_TARGET_SCROLLBAR, RMGUI_SKIN_PART_THUMB_HORIZONTAL},
        {RMGUI_SKIN_TARGET_SCROLLBAR, RMGUI_SKIN_PART_TRACK_HORIZONTAL}
    };
    enum { COUNT = 1302 };
    static rmgui_skin_t storage[COUNT];
    static rmgui_skin_bound_t scratch[COUNT];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding, saved;
    size_t tuple, count = 0;
    unsigned state, tier;
    for (tuple = 0; tuple < sizeof tuples / sizeof tuples[0]; ++tuple)
        for (state = 0; state < 14; ++state)
            for (tier = 100; tier <= 200; tier += 50) {
                rmgui_skin_t *skin = &storage[count++];
                unsigned interaction = state % 7;
                skin->sheet = "synthetic";
                skin->source = (rmgui_rect_t){0, 0, 1, 1};
                skin->tier_percent = (uint16_t)tier;
                skin->target = tuples[tuple].target;
                skin->part = tuples[tuple].part;
                skin->states = (uint8_t)((interaction ? 1u << (interaction - 1) : 0) |
                    (state >= 7 ? RMGUI_STYLE_STATE_INACTIVE : 0));
                skin->mode = RMGUI_SKIN_TILE;
            }
    expect(count == COUNT, "capacity fixture exceeds the former declaration limit");
    set = (rmgui_skin_set_t){storage, count};
    expect(rmgui_skin_bind(&set, &image, 1, scratch, count,
        &binding, NULL, 0) == 0, "declarations beyond the former limit bind");
    saved = binding;
    expect(rmgui_skin_bind(&set, &image, 1, scratch, count - 1,
        &binding, NULL, 0) == -1, "caller capacity is enforced");
    expect(binding.entries == saved.entries && binding.count == saved.count,
        "undersized caller leaves published binding unchanged");
    expect(rmgui_skin_bind(&set, &image, 1, NULL, count,
        &binding, NULL, 0) == -1, "NULL binding scratch is refused");
    expect(binding.entries == saved.entries && binding.count == saved.count,
        "NULL scratch leaves published binding unchanged");
}

static void independent_choice_indicators(void)
{
    rmgui_skin_t storage[2];
    rmgui_skin_bound_t scratch[2];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs, plain;
    rmgui_rect_t box;
    int radio;
    expect(decode("schema 3\nskins {\n"
        "skin choice indicator normal sheet=synthetic tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin choice radio-indicator normal sheet=synthetic tier=100 { source 2 0 1 1; mode tile; }\n"
        "}\n", &style, storage, 2, &set) == 0, "independent choice decode");
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 2, &binding, NULL, 0) == 0,
        "independent choice bind");
    expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_CHOICE,
        0, 14, 100, &rs) == 0, "independent choice resolve");
    box = rmgui_choice_indicator_rect(&rs, 100, rect);
    for (radio = 0; radio < 2; ++radio) {
        rmgui_choice_kind_t kind = radio ? RMGUI_CHOICE_KIND_RADIO : RMGUI_CHOICE_KIND_CHECK;
        ground(&a); ground(&b);
        rmgui_choice_paint(&a, NULL, &rs, 100, rect, cut, kind, NULL);
        expect(rmgui_draw_tile(&b, cut, box, &sheet, storage[radio].source,
            0, 0, 100, white) == 0, "independent choice primitive oracle");
        expect(equal(), "checkbox and radio consult distinct indicator artwork");
    }
    storage[1].source = (rmgui_rect_t){11, 11, 1, 1};
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 2, &binding, NULL, 0) == 0,
        "transparent independent radio bind");
    ground(&a); ground(&b);
    rmgui_choice_paint(&a, NULL, &rs, 100, rect, cut, RMGUI_CHOICE_KIND_RADIO, NULL);
    expect(equal(), "present transparent radio skin suppresses shared and procedural fallback");
    set.count = 1;
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 2, &binding, NULL, 0) == 0,
        "shared-only indicator skin bind");
    ground(&a); ground(&b);
    rmgui_choice_paint(&a, NULL, &rs, 100, rect, cut, RMGUI_CHOICE_KIND_RADIO, NULL);
    expect(rmgui_draw_tile(&b, cut, box, &sheet, storage[0].source,
        0, 0, 100, white) == 0, "shared radio indicator primitive oracle");
    expect(equal(), "radio retains authored shared indicator when independent part is absent");
    set.count = 0;
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 2, &binding, NULL, 0) == 0,
        "empty choice skin bind");
    plain = rs; plain.skin = NULL; plain.skin_colors = NULL;
    ground(&a); ground(&b);
    rmgui_choice_paint(&a, NULL, &rs, 100, rect, cut, RMGUI_CHOICE_KIND_RADIO, NULL);
    rmgui_choice_paint(&b, NULL, &plain, 100, rect, cut, RMGUI_CHOICE_KIND_RADIO, NULL);
    expect(equal(), "missing independent and shared skins retain complete procedural radio");
}

static void independent_choice_marks(void)
{
    static const char text[] = "schema 3\nskins {\n"
        "skin choice indicator normal sheet=marks tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin choice indicator selected sheet=marks tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin choice check-mark normal sheet=marks tier=100 { source 3 0 1 1; mode tile; }\n"
        "skin choice check-mark selected sheet=marks tier=100 { source 1 0 2 1; mode tile; }\n"
        "skin choice radio-mark normal sheet=marks tier=100 { source 1 0 1 1; mode tile; }\n"
        "skin choice radio-mark selected sheet=marks tier=100 { source 2 0 2 1; mode tile; }\n"
        "}\n";
    static const rmgui_style_states_t states[] = {
        RMGUI_STYLE_STATE_SELECTED, 0, RMGUI_STYLE_STATE_DISABLED | RMGUI_STYLE_STATE_SELECTED
    };
    uint8_t art[] = {29,43,67,255, 47,183,101,255, 0,0,0,0, 88,126,241,255};
    rmgui_fb_t marks = {4, 1, art};
    rmgui_skin_image_t marks_image = {"marks", &marks};
    rmgui_skin_t entries[6];
    rmgui_skin_bound_t bound[6];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_draw_command_t commands[128];
    rmgui_draw_resource_t resources[8];
    _Alignas(max_align_t) unsigned char payload[256];
    if (decode(text, &style, entries, 6, &set) != 0 ||
        rmgui_skin_bind(&set, &marks_image, 1, bound, 6, &binding, NULL, 0) != 0) {
        expect(0, "choice mark decode and bind");
        return;
    }
    for (size_t state = 0; state < sizeof states / sizeof states[0]; ++state) {
        rmgui_style_resolved_t rs;
        if (rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_CHOICE,
                states[state], 14, 100, &rs) != 0) {
            expect(0, "choice mark resolve");
            return;
        }
        rs.mark = (rmgui_color_t){238,17,174,255};
        rs.skin_origin_x = 3;
        rs.skin_origin_y = 5;
        rmgui_rect_t box = rmgui_choice_indicator_rect(&rs, 100, rect);
        rmgui_rect_t clip = {box.x + 1, box.y + 1, box.w, box.h};
        for (int radio = 0; radio < 2; ++radio) {
            rmgui_choice_kind_t kind = radio ? RMGUI_CHOICE_KIND_RADIO : RMGUI_CHOICE_KIND_CHECK;
            rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 128,
                .resources = resources, .resource_capacity = 8,
                .payload = payload, .payload_capacity = sizeof payload};
            rmgui_target_t record = rmgui_target_record(&stream, a.width, a.height);
            ground(&a); ground(&b);
            rmgui_choice_paint(&a, NULL, &rs, 100, rect, clip, kind, NULL);
            if (states[state] & RMGUI_STYLE_STATE_DISABLED) {
                rmgui_style_resolved_t plain = rs;
                plain.skin = NULL;
                rmgui_choice_paint(&b, NULL, &plain, 100, rect, clip, kind, NULL);
            } else {
                expect(rmgui_draw_tile(&b, clip, box, &marks, (rmgui_rect_t){0,0,1,1},
                    3, 5, 100, white) == 0, "choice indicator pixel oracle");
                if (states[state] & RMGUI_STYLE_STATE_SELECTED)
                    expect(rmgui_draw_tile(&b, clip, box, &marks, (rmgui_rect_t){1+radio,0,2,1},
                        3, 5, 100, white) == 0, "choice mark pixel oracle");
            }
            expect(equal(), "only selected choices paint independent, untinted art or the original fallback");
            ground(&b);
            rmgui_choice_paint_to(&record, NULL, &rs, 100, rect, clip, kind, NULL);
            expect(rmgui_target_finish(&stream) == RMGUI_TARGET_OK &&
                rmgui_target_submit(&stream, &b, NULL, 0) == RMGUI_TARGET_OK &&
                equal(), "choice marks and their fallback replay pixel-exactly");
        }
    }
}

static void chrome_hooks(void)
{
    rmgui_skin_t storage[2];
    rmgui_skin_bound_t scratch[2];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs, plain, actions[RMGUI_CONTEXT_MENU_ACTION_COUNT];
    rmgui_window_frame_window_t window = {0};
    rmgui_context_menu_t menu;
    rmgui_rect_t bounds, selected = {35, 11, 24, 16};
    size_t i;
    int clipped;
    expect(decode("schema 3\nskins {\n"
        "skin window shadow normal sheet=synthetic tier=100 { source 1 1 1 1; mode tile; }\n"
        "skin panel face normal sheet=synthetic tier=100 { source 1 1 1 1; mode tile; }\n"
        "}\n", &style, storage, 2, &set) == 0, "chrome hook decode");
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 2, &binding, NULL, 0) == 0,
        "chrome hook bind");
    expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_TEXT_FIELD,
        0, 14, 100, &rs) == 0, "panel hook resolve");
    for (clipped = 0; clipped < 2; ++clipped) {
        rmgui_rect_t clip = clipped ? cut : all;
        ground(&a); ground(&b);
        if (clipped) rmgui_paint_box_clipped(&a, rect, clip, &rs);
        else rmgui_paint_box(&a, rect, &rs);
        expect(rmgui_draw_tile(&b, clip, rect, &sheet, storage[1].source,
            0, 0, 100, white) == 0, "panel hook primitive oracle");
        expect(equal(), "panel hook replaces complete box, once");
    }
    rs.states = RMGUI_STYLE_STATE_HOVER;
    plain = rs; plain.skin = NULL; plain.skin_colors = NULL;
    ground(&a); ground(&b);
    rmgui_paint_box_clipped(&a, rect, cut, &rs);
    rmgui_paint_box_clipped(&b, rect, cut, &plain);
    expect(equal(), "missing panel state preserves complete box fallback");
    expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_TAB,
        0, 14, 100, &rs) == 0, "shelf hook resolve");
    rs.border_width = 2;
    ground(&a); ground(&b);
    rmgui_tab_paint_shelf(&a, &rs, (rmgui_rect_t){rect.x, rect.y, rect.w, 16}, cut, selected);
    expect(rmgui_draw_tile(&b, cut,
        (rmgui_rect_t){rect.x, rect.y + 14, selected.x - rect.x, 2},
        &sheet, storage[1].source, 0, 0, 100, white) == 0, "shelf left oracle");
    expect(rmgui_draw_tile(&b, cut,
        (rmgui_rect_t){selected.x + selected.w, rect.y + 14,
            rect.x + rect.w - selected.x - selected.w, 2},
        &sheet, storage[1].source, 0, 0, 100, white) == 0, "shelf right oracle");
    expect(equal(), "shelf skin preserves selected tab gap");
    expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_CONTEXT_MENU,
        0, 14, 100, &rs) == 0, "separator hook resolve");
    rs.background.a = rs.border.a = rs.item_background.a = 0;
    rs.item_height = 10; rs.separator_gap = 5; rs.padding_y = 0;
    expect(rmgui_context_menu_init(&menu, menu_items,
        RMGUI_CONTEXT_MENU_ACTION_COUNT) == 0, "menu separator fixture");
    for (i = 0; i < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++i) actions[i] = rs;
    bounds = rmgui_context_menu_action_rect(&menu, &rs, rect, RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL);
    ground(&a); ground(&b);
    rmgui_context_menu_paint(&a, NULL, &menu, &rs, actions, rect, cut);
    expect(rmgui_draw_tile(&b, cut, (rmgui_rect_t){rect.x + rs.border_width,
        bounds.y - 3, rect.w - 2 * rs.border_width, 1},
        &sheet, storage[1].source, 0, 0, 100, white) == 0, "separator primitive oracle");
    expect(equal(), "menu separator skin is clipped and independent of row faces");
    expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_WINDOW,
        0, 14, 100, &rs) == 0, "shadow hook resolve");
    rs.shadow = (rmgui_color_t){20, 30, 40, 128};
    rs.shadow_offset_x = 3; rs.shadow_offset_y = 4;
    rs.shadow_inset = 2; rs.shadow_blur = 5; rs.shadow_radius = 3;
    window.frame = rect;
    bounds = rmgui_window_frame_shadow_bounds(&rs, &window);
    ground(&a); ground(&b);
    rmgui_window_frame_paint_shadow(&a, &rs, &window, cut);
    expect(rmgui_draw_tile(&b, cut, bounds, &sheet, storage[0].source,
        0, 0, 100, white) == 0, "shadow primitive oracle");
    expect(equal(), "shadow skin replaces silhouette and glow without doublepaint");
    rs.states = RMGUI_STYLE_STATE_INACTIVE;
    plain = rs; plain.skin = NULL; plain.skin_colors = NULL;
    ground(&a); ground(&b);
    rmgui_window_frame_paint_shadow(&a, &rs, &window, cut);
    rmgui_window_frame_paint_shadow(&b, &plain, &window, cut);
    expect(equal(), "missing shadow state retains exact silhouette and glow fallback");
}

static void field_chrome_hooks(void)
{
    rmgui_skin_t storage[3];
    rmgui_skin_bound_t scratch[3];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs, plain;
    rmgui_field_t field = {0};
    rmgui_field_layout_t layout = {0};
    rmgui_field_action_t action = {"", RMGUI_FIELD_SLOT_TRAIL, 0};
    rmgui_field_actions_t actions = {&action, 1};
    rmgui_field_metrics_t metrics = {&font, 14, 16, 1, 100, 0, NULL};
    rmgui_input_t input = {0};
    rmgui_rect_t box = {10, 12, 90, 32}, clip;
    char text[64] = "a\nb\nc\nd\ne\nf\ng\nh";
    int pressed;
    expect(decode("schema 3\nskins {\n"
        "skin button face normal sheet=synthetic tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin button face pressed sheet=synthetic tier=100 { source 2 0 1 1; mode tile; }\n"
        "skin scrollbar track normal sheet=synthetic tier=100 { source 4 0 1 1; mode tile; }\n"
        "}\n", &style, storage, 3, &set) == 0, "field chrome decode");
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 3, &binding, NULL, 0) == 0,
        "field chrome bind");
    expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_TEXT_FIELD,
        0, 14, 100, &rs) == 0, "field chrome resolve");
    rs.background.a = rs.border.a = rs.text.a = rs.text_disabled.a = 0;
    field.multiline = 1; field.actions = &actions;
    expect(rmgui_field_bind(&field, text, sizeof text - 1) == 0, "field chrome bind text");
    expect(rmgui_field_layout(&field, &metrics, box, &layout) == 0,
        "field chrome layout");
    expect(layout.has_bar, "field chrome fixture contains embedded scrollbar");
    for (pressed = 0; pressed < 2; ++pressed) {
        clip = layout.action[0];
        if (pressed) {
            input.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
            input.u.pointer.x = clip.x + clip.w / 2;
            input.u.pointer.y = clip.y + clip.h / 2;
            expect(rmgui_field_input(&field, &layout, box, &input).captured,
                "field action press fixture");
        }
        ground(&a); ground(&b);
        rmgui_field_paint(&a, &font, &rs, box, clip, &field, &layout, RMGUI_FIELD_CARET_HIDDEN);
        expect(rmgui_draw_tile(&b, clip, clip, &sheet, storage[pressed].source,
            0, 0, 100, white) == 0, "field action primitive oracle");
        expect(equal(), "embedded field action consults independent normal/pressed button skin");
    }
    clip = layout.bar.vertical.track;
    expect(clip.w > 0 && clip.h > 0, "field scrollbar track fixture");
    ground(&a); ground(&b);
    rmgui_field_paint(&a, &font, &rs, box, clip, &field, &layout, RMGUI_FIELD_CARET_HIDDEN);
    expect(rmgui_draw_tile(&b, clip, clip, &sheet, storage[2].source,
        0, 0, 100, white) == 0, "field scrollbar primitive oracle");
    expect(equal(), "embedded field scrollbar retains parent skin binding");
    input.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    expect(rmgui_field_input(&field, &layout, box, &input).consumed,
        "field action release fixture");
    rs.states = RMGUI_STYLE_STATE_FOCUSED;
    plain = rs; plain.skin = NULL; plain.skin_colors = NULL;
    ground(&a); ground(&b);
    rmgui_field_paint(&a, &font, &rs, box, layout.action[0], &field, &layout, RMGUI_FIELD_CARET_HIDDEN);
    rmgui_field_paint(&b, &font, &plain, box, layout.action[0], &field, &layout, RMGUI_FIELD_CARET_HIDDEN);
    expect(equal(), "missing focused action skin retains complete field action fallback");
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
#define rmgui__style_slider_thumb_width counted_slider_thumb_width
#define rmgui_style_states_name counted_states_name
#define rmgui_draw_nine_patch counted_nine_patch
#define rmgui_draw_tile counted_tile
#define rmgui_draw_nine_patch_filtered counted_nine_patch_filtered
#define rmgui_draw_tile_filtered counted_tile_filtered
#define rmgui__draw_nine_patch_ramp counted_nine_patch_ramp
#define rmgui__draw_tile_ramp counted_tile_ramp
#define rmgui__draw_nine_patch_bevel counted_nine_patch_bevel
#define rmgui__draw_tile_bevel counted_tile_bevel
#define rmgui__skin_title_ink counted_skin_title_ink
#define rmgui__skin_label_ink counted_skin_label_ink
#define rmgui__skin_opaque_center counted_skin_opaque_center
#define rmgui__skin_bound counted_skin_bound
#define rmgui_skin_paint_to counted_skin_paint_to
#define rmgui__draw_nine_patch_ramp_to counted_nine_patch_ramp_to
#define rmgui__draw_tile_ramp_to counted_tile_ramp_to
#define rmgui__draw_nine_patch_bevel_to counted_nine_patch_bevel_to
#define rmgui__draw_tile_bevel_to counted_tile_bevel_to
#define rmgui_skin_is_opaque counted_skin_is_opaque
#define rmgui__fill_sprite counted_fill_sprite
#define rmgui_skin_cache_create counted_skin_cache_create
#define rmgui_skin_cache_destroy counted_skin_cache_destroy
#define rmgui_skin_cache_clear counted_skin_cache_clear
#define rmgui_skin_cache_scope counted_skin_cache_scope
#define rmgui__skin_stamp_scope counted_skin_stamp_scope
#define rmgui__skin_dropdown_well counted_skin_dropdown_well
#define rmgui__skin_dropdown_face_to counted_skin_dropdown_face_to
#define rmgui__skin_dropdown_well_ink counted_skin_dropdown_well_ink
#define rmgui_skin_recipe counted_skin_recipe
#include "../rmgui/core/style/style_resolve.c"
#include "../rmgui/core/image/image_fill.c"
#undef rmgui__fill_sprite
static size_t skin_fill_calls;
static int measured_fill_sprite(rmgui_fb_t *fb, const rmgui_fb_t *source,
    rmgui_rect_t rect, unsigned tile_axes, int scale,
    rmgui_color_t tint, const rmgui_color_t *low, const rmgui_color_t *middle,
    int origin_x, int origin_y)
{
    ++skin_fill_calls;
    return counted_fill_sprite(fb, source, rect, tile_axes, scale, tint, low, middle,
        origin_x, origin_y);
}
#define rmgui__fill_sprite measured_fill_sprite
#include "../rmgui/core/skin/skin.c"
#undef rmgui__skin_dropdown_face_to
#undef rmgui__skin_dropdown_well_ink
#undef rmgui__skin_dropdown_well
#undef rmgui_skin_paint_to
#undef rmgui__draw_nine_patch_ramp_to
#undef rmgui__draw_tile_ramp_to
#undef rmgui__draw_nine_patch_bevel_to
#undef rmgui__draw_tile_bevel_to
#undef rmgui_skin_is_opaque
#undef rmgui_skin_cache_scope
#undef rmgui__skin_stamp_scope
#undef rmgui_skin_cache_clear
#undef rmgui_skin_cache_destroy
#undef rmgui_skin_cache_create
#undef rmgui__fill_sprite
#undef rmgui__skin_title_ink
#undef rmgui__skin_label_ink
#undef rmgui__skin_opaque_center
#undef rmgui__skin_bound
#undef rmgui__draw_tile_bevel
#undef rmgui__draw_nine_patch_bevel
#undef rmgui__draw_tile_ramp
#undef rmgui__draw_nine_patch_ramp
#undef rmgui_draw_tile
#undef rmgui_draw_nine_patch
#undef rmgui_draw_tile_filtered
#undef rmgui_draw_nine_patch_filtered
#undef rmgui_style_resolve
#undef rmgui_style_states_name
#undef rmgui_style_resolve_desktop
#undef rmgui__style_slider_thumb_width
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
    storage[0].tint_kind = RMGUI_SKIN_TINT_ROLE_RAMP;
    storage[0].tint_role = RMGUI_STYLE_ROLE_ACCENT;
    storage[0].tint = (rmgui_color_t){RMGUI_STYLE_ROLE_PANEL, 0, 0, 255};
    expect(counted_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
        0, rect, cut, -3, 7) == 1, "role-ramp/allocation-free-tile");
    storage[0].mode = RMGUI_SKIN_NINE_PATCH;
    expect(counted_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
        0, rect, cut, 0, 0) == 1, "role-ramp/allocation-free-patch");
    storage[0].tint_kind = RMGUI_SKIN_TINT_ROLE_BEVEL;
    storage[0].tint.g = RMGUI_STYLE_ROLE_TEXT;
    expect(counted_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
        0, rect, cut, 0, 0) == 1, "role-bevel/allocation-free-patch");
    storage[0].mode = RMGUI_SKIN_TILE;
    expect(counted_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
        0, rect, cut, 0, 0) == 1, "role-bevel/allocation-free-tile");
    expect(allocator_calls == before, "bind/resolve/paint allocator counters unchanged");
}

static void title_ink_contract(void)
{
    static uint8_t white_pixel[] = {255,255,255,255};
    const rmgui_fb_t source = {1,1,white_pixel};
    const rmgui_skin_image_t image_entry = {"synthetic", &source};
    rmgui_skin_t storage[1];
    rmgui_skin_bound_t scratch[1];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs, plain;
    int reverse;
    expect(decode("schema 3\nskins {\nskin window title normal sheet=\"synthetic\" tier=100 {\nsource 0 0 1 1\nmode tile\ntint ramp pressed accent\n}\n}\n",
        &style, storage, 1, &set) == 0, "title-ink/decode");
    expect(rmgui_skin_bind(&set, &image_entry, 1, scratch, 1, &binding, NULL, 0) == 0,
        "title-ink/bind");
    for (reverse = 0; reverse < 2; ++reverse) {
        rmgui_color_t ink;
        style.colors.background = reverse ? (rmgui_color_t){245,245,245,255} : (rmgui_color_t){10,10,10,255};
        style.colors.text = reverse ? (rmgui_color_t){20,20,20,255} : (rmgui_color_t){240,240,240,255};
        style.colors.accent = reverse ? (rmgui_color_t){40,30,70,255} : (rmgui_color_t){180,220,240,255};
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_WINDOW,
            0, 14, 100, &rs) == 0 &&
            rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_WINDOW, 0, 14, 100, &plain) == 0,
            "title-ink/resolve");
        ink = rmgui__skin_title_ink(&rs);
        expect(memcmp(&ink, &style.colors.background, sizeof ink) == 0,
            "title-ink/picks-contrasting-scheme-role");
        expect(memcmp(&rs.text, &plain.text, sizeof rs.text) == 0,
            "title-ink/body-and-resolved-text-unchanged");
        rs.skin = NULL;
        ink = rmgui__skin_title_ink(&rs);
        expect(memcmp(&ink, &plain.text, sizeof ink) == 0, "title-ink/none-unchanged");
    }
}

static void role_bevel(void)
{
    static char encoded[16384];
    static uint8_t samples[] = {
        0,0,0,255, 64,64,64,128, 128,128,128,255, 192,192,192,255, 255,255,255,255
    };
    const rmgui_fb_t source = {5,1,samples};
    const rmgui_skin_image_t image_entry = {"synthetic", &source};
    rmgui_skin_t storage[1], decoded[1];
    rmgui_skin_bound_t scratch[1];
    rmgui_skin_set_t set, roundtrip;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style, copy;
    rmgui_style_resolved_t rs;
    int mode, reverse, i;
    expect(decode("schema 3\nskins {\nskin button face normal sheet=\"synthetic\" tier=100 {\nsource 0 0 5 1\nmode tile\ntint bevel background raised text\n}\n}\n",
        &style, storage, 1, &set) == 0, "role-bevel/decode");
    expect(rmgui_style_encode_with_assets_kdl(&style, NULL, &set, encoded, sizeof encoded) > 0 &&
        decode(encoded, &copy, decoded, 1, &roundtrip) == 0 &&
        same_declaration(storage, decoded), "role-bevel/canonical-roundtrip");
    for (mode = 0; mode < 2; ++mode) {
        storage[0].mode = mode ? RMGUI_SKIN_NINE_PATCH : RMGUI_SKIN_TILE;
        expect(rmgui_skin_bind(&set, &image_entry, 1, scratch, 1, &binding, NULL, 0) == 0,
            "role-bevel/bind");
        for (reverse = 0; reverse < 2; ++reverse) {
            rmgui_color_t low = {12,24,36,255}, face = {100,140,120,192}, high = {232,244,250,255};
            rmgui_rect_t dst = {0,0,5,1};
            style.colors.background = reverse ? high : low;
            style.colors.text = reverse ? low : high;
            style.colors.raised = face;
            expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
                0, 14, 100, &rs) == 0, "role-bevel/resolve");
            ground(&a); ground(&b);
            expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON,
                RMGUI_SKIN_PART_FACE, 0, dst, all, 0, 0) == 1, "role-bevel/paint");
            for (i = 0; i < 5; ++i) {
                unsigned v = samples[4*i], n = v <= 128 ? v : v-128;
                unsigned den = v <= 128 ? 128 : 127;
                rmgui_color_t l = v <= 128 ? low : face, h = v <= 128 ? face : high;
                rmgui_color_t c = {
                    (uint8_t)((l.r*(den-n)+h.r*n+den/2)/den),
                    (uint8_t)((l.g*(den-n)+h.g*n+den/2)/den),
                    (uint8_t)((l.b*(den-n)+h.b*n+den/2)/den),
                    (uint8_t)((l.a*(den-n)+h.a*n+den/2)/den)};
                c.a = (uint8_t)((c.a*samples[4*i+3]+127)/255);
                rmgui_draw_pixel(&b, i, 0, c);
            }
            expect(equal(), "role-bevel/shade-face-highlight-order-and-alpha");
        }
    }
    storage[0].tint.g = RMGUI_STYLE_ROLE_COUNT;
    expect(rmgui_skin_bind(&set, &image_entry, 1, scratch, 1, &binding, NULL, 0) == -1,
        "role-bevel/reject-invalid-third-role");
}

static void role_ramp(void)
{
    static char encoded[16384];
    rmgui_skin_t storage[1], decoded[1];
    rmgui_skin_bound_t scratch[1];
    rmgui_skin_set_t set, roundtrip;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style, copy;
    rmgui_style_resolved_t rs;
    int mode, scheme, x, y;
    expect(decode("schema 3\nskins {\nskin button face normal sheet=\"synthetic\" tier=100 {\nsource 0 0 12 12\nmode tile\ntint ramp panel accent\n}\n}\n",
        &style, storage, 1, &set) == 0, "role-ramp/decode");
    expect(storage[0].tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP &&
        storage[0].tint.r == RMGUI_STYLE_ROLE_PANEL &&
        storage[0].tint_role == RMGUI_STYLE_ROLE_ACCENT, "role-ramp/endpoint-identities");
    expect(rmgui_style_encode_with_assets_kdl(&style, NULL, &set, encoded, sizeof encoded) > 0 &&
        decode(encoded, &copy, decoded, 1, &roundtrip) == 0 &&
        same_declaration(storage, decoded), "role-ramp/canonical-roundtrip");
    for (mode = 0; mode < 2; ++mode) {
        storage[0].mode = mode ? RMGUI_SKIN_NINE_PATCH : RMGUI_SKIN_TILE;
        expect(rmgui_skin_bind(&set, &image, 1, scratch, 1, &binding, NULL, 0) == 0,
            "role-ramp/bind");
        for (scheme = 0; scheme < 3; ++scheme) {
            rmgui_color_t low = {20, 50, 180, 128}, high = {240, 170, 40, 255};
            rmgui_rect_t dst = {0, 0, 12, 12};
            if (scheme == 1) {
                low = (rmgui_color_t){210, 170, 40, 255};
                high = (rmgui_color_t){30, 70, 220, 0};
            } else if (scheme == 2) {
                low.a = high.a = 0;
            }
            style.colors.panel = low; style.colors.accent = high;
            expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
                0, 14, 100, &rs) == 0, "role-ramp/resolve");
            ground(&a); ground(&b);
            expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON,
                RMGUI_SKIN_PART_FACE, 0, dst, all, 0, 0) == 1, "role-ramp/paint");
            for (y = 0; y < 12; ++y) for (x = 0; x < 12; ++x) {
                const uint8_t *s = pixels + (y * 12 + x) * 4;
                unsigned v = (s[0] * 54u + s[1] * 183u + s[2] * 19u) / 256;
                rmgui_color_t c = {
                    (uint8_t)((low.r * (255 - v) + high.r * v + 127) / 255),
                    (uint8_t)((low.g * (255 - v) + high.g * v + 127) / 255),
                    (uint8_t)((low.b * (255 - v) + high.b * v + 127) / 255),
                    (uint8_t)((low.a * (255 - v) + high.a * v + 127) / 255)
                };
                c.a = (uint8_t)((c.a * s[3] + 127) / 255);
                rmgui_draw_pixel(&b, x, y, c);
            }
            expect(equal(), "role-ramp/luminance-alpha-and-endpoint-oracle");
        }
    }
    storage[0].tint.r = RMGUI_STYLE_ROLE_COUNT;
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 1, &binding, NULL, 0) == -1,
        "role-ramp/reject-invalid-low-role");
    storage[0].tint.r = RMGUI_STYLE_ROLE_PANEL;
    storage[0].tint_role = RMGUI_STYLE_ROLE_COUNT;
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 1, &binding, NULL, 0) == -1,
        "role-ramp/reject-invalid-high-role");
    storage[0].tint_role = RMGUI_STYLE_ROLE_ACCENT;
    storage[0].tint.g = 1;
    expect(rmgui_skin_bind(&set, &image, 1, scratch, 1, &binding, NULL, 0) == -1,
        "role-ramp/reject-noncanonical-metadata");
}

static void sprite_cache_contract(void)
{
    rmgui_skin_cache_t *cache = rmgui_skin_cache_create(48u * 1024u);
    rmgui_skin_cache_t *tiny = rmgui_skin_cache_create(1);
    rmgui_skin_t declaration = {0};
    rmgui_skin_set_t set = {&declaration, 1};
    rmgui_skin_bound_t bound;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs;
    expect(cache != NULL && tiny != NULL, "cache allocation");
    if (cache == NULL || tiny == NULL) goto done;
    expect(rmgui_skin_cache_create(0) == NULL &&
        rmgui_skin_cache_create(SIZE_MAX) == NULL, "cache allocation bounds");
    style = *rmgui_style_builtin();
    declaration.sheet = "synthetic";
    declaration.source = (rmgui_rect_t){0, 0, 12, 12};
    declaration.tier_percent = 100;
    declaration.target = RMGUI_SKIN_TARGET_BUTTON;
    declaration.part = RMGUI_SKIN_PART_FACE;
    for (int mode = 0; mode < 6; ++mode) {
        declaration.mode = mode == 5 ? RMGUI_SKIN_TILE : RMGUI_SKIN_NINE_PATCH;
        declaration.left = declaration.right = mode == 5 ? 0 : 2;
        declaration.top = declaration.bottom = mode == 5 ? 0 : 2;
        declaration.tile_edges = mode == 1;
        declaration.tile_center = mode == 2;
        declaration.skip_center = mode == 3;
        for (int tint = 0; tint < 5; ++tint) {
            declaration.tint_kind = (uint8_t)tint;
            declaration.tint_role = RMGUI_STYLE_ROLE_ACCENT;
            declaration.tint = tint == RMGUI_SKIN_TINT_ROLE_RAMP ?
                (rmgui_color_t){RMGUI_STYLE_ROLE_PANEL, 0, 0, 255} :
                tint == RMGUI_SKIN_TINT_ROLE_BEVEL ?
                (rmgui_color_t){RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_TEXT, 0, 255} :
                (rmgui_color_t){120, 220, 70, 183};
            expect(rmgui_skin_bind(&set, &image, 1, &bound, 1, &binding, NULL, 0) == 0,
                "cache bind");
            for (int i = 0; i < 90; ++i) {
                rmgui_rect_t dst = {i % 11 - 3, i % 13 - 4, 3 + i, 2 + i % 71};
                rmgui_rect_t clip = i % 2 ? cut : all;
                rmgui_skin_cache_t *previous;
                int ox = i % 9 - 4, oy = 3 - i % 7;
                style.colors.accent = (rmgui_color_t){(uint8_t)(60 + i % 3), 120, 220, 193};
                expect(rmgui_style_resolve_with_skins(&style, &binding,
                    RMGUI_STYLE_CLASS_BUTTON, 0, 14, 100 + i % 4 * 50, &rs) == 0,
                    "cache resolve");
                ground(&a); ground(&b);
                expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON,
                    RMGUI_SKIN_PART_FACE, 0, dst, clip, ox, oy) == 1, "cache reference");
                previous = rmgui_skin_cache_scope(i % 11 == 0 ? tiny : cache);
                expect(previous == NULL, "cache scope entry");
                expect(rmgui_skin_paint(&b, &rs, RMGUI_SKIN_TARGET_BUTTON,
                    RMGUI_SKIN_PART_FACE, 0, dst, clip, ox, oy) == 1, "cache miss paint");
                expect(equal(), "cache miss/eviction/oversize matches direct paint");
                ground(&b);
                expect(rmgui_skin_paint(&b, &rs, RMGUI_SKIN_TARGET_BUTTON,
                    RMGUI_SKIN_PART_FACE, 0, dst, clip, ox, oy) == 1, "cache hit paint");
                expect(equal(), "cache hit matches direct paint");
                (void)rmgui_skin_cache_scope(previous);
            }
        }
    }
    declaration.source = (rmgui_rect_t){0, 2, 12, 1};
    declaration.mode = RMGUI_SKIN_TILE;
    declaration.left = declaration.top = declaration.right = declaration.bottom = 0;
    declaration.tile_edges = declaration.tile_center = declaration.skip_center = 0;
    declaration.tint_kind = RMGUI_SKIN_TINT_NONE;
    expect(rmgui_skin_bind(&set, &image, 1, &bound, 1, &binding, NULL, 0) == 0,
        "opaque query bind");
    expect(rmgui_style_resolve_with_skins(&style, &binding,
        RMGUI_STYLE_CLASS_BUTTON, 0, 14, 100, &rs) == 0, "opaque query resolve");
    expect(rmgui_skin_is_opaque(&rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, 0) == 1, "opaque source covers destination");
    rmgui_skin_cache_clear(cache);
    expect(rmgui_skin_cache_scope(cache) == NULL, "periodic cache scope");
    for (int i = 0; i < 12; ++i) {
        rmgui_rect_t dst = {-i, -i, 120 + i, 96 + i};
        ground(&a); ground(&b);
        (void)rmgui_skin_cache_scope(NULL);
        expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE, 0, dst, all, dst.x, dst.y) == 1, "periodic reference");
        (void)rmgui_skin_cache_scope(cache);
        expect(rmgui_skin_paint(&b, &rs, RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE, 0, dst, all, dst.x, dst.y) == 1, "periodic cached paint");
        expect(equal(), "periodic clipped resizing matches reference");
    }
    {
        size_t entries = 0, bytes = 0;
        for (unsigned i = 0; i < SPRITE_CAP; ++i) {
            entries += cache->entries[i].bytes != 0;
            bytes += cache->entries[i].bytes;
        }
        expect(entries == 1 && bytes < 256, "tile cache stores one period across destination sizes");
    }
    for (int tiled = 0; tiled < 2; ++tiled) {
        size_t warm_expansions = 0;
        rmgui_skin_cache_clear(cache);
        declaration.mode = RMGUI_SKIN_NINE_PATCH;
        declaration.source = (rmgui_rect_t){0, 0, 12, 12};
        declaration.left = declaration.top = declaration.right = declaration.bottom = 2;
        declaration.tile_edges = declaration.tile_center = (uint8_t)tiled;
        expect(rmgui_skin_bind(&set, &image, 1, &bound, 1, &binding, NULL, 0) == 0,
            "resizing nine-patch bind");
        for (int i = 0; i < 18; ++i) {
            int step = i < 9 ? i : 17 - i;
            rmgui_rect_t dst = {-step, 2, 64 + step * 3, 50 + step};
            rmgui_rect_t clip = i == 0 ? all : cut;
            ground(&a); ground(&b);
            (void)rmgui_skin_cache_scope(NULL);
            expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON,
                RMGUI_SKIN_PART_FACE, 0, dst, clip, 0, 0) == 1, "resizing direct reference");
            (void)rmgui_skin_cache_scope(cache);
            expect(rmgui_skin_paint(&b, &rs, RMGUI_SKIN_TARGET_BUTTON,
                RMGUI_SKIN_PART_FACE, 0, dst, clip, 0, 0) == 1, "resizing cached paint");
            expect(equal(), "nine-patch resize sequence matches direct paint");
            if (i == 0) warm_expansions = skin_fill_calls;
            else expect(skin_fill_calls == warm_expansions,
                "stretching nine-patch interior does not expand unchanged bands");
        }
        rmgui_skin_cache_clear(cache);
        for (int i = 0; i < 4; ++i) {
            rmgui_rect_t dst = {0, 0, i & 1 ? 40 : 4, i & 2 ? 40 : 4};
            ground(&a); ground(&b);
            (void)rmgui_skin_cache_scope(NULL);
            expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON,
                RMGUI_SKIN_PART_FACE, 0, dst, all, 0, 0) == 1, "collapsed center reference");
            (void)rmgui_skin_cache_scope(cache);
            expect(rmgui_skin_paint(&b, &rs, RMGUI_SKIN_TARGET_BUTTON,
                RMGUI_SKIN_PART_FACE, 0, dst, all, 0, 0) == 1, "collapsed center cached paint");
            expect(equal(), "collapsed centers grow without missing cached bands");
        }
    }
    rmgui_skin_cache_clear(cache);
    declaration.mode = RMGUI_SKIN_NINE_PATCH;
    declaration.source = (rmgui_rect_t){0, 0, 12, 12};
    declaration.left = declaration.top = declaration.right = declaration.bottom = 2;
    declaration.skip_center = 1;
    expect(rmgui_skin_bind(&set, &image, 1, &bound, 1, &binding, NULL, 0) == 0,
        "sparse sprite bind");
    rmgui_rect_t sparse_dst = {3, 5, 80, 72};
    ground(&a); ground(&b);
    (void)rmgui_skin_cache_scope(NULL);
    expect(rmgui_skin_paint(&a, &rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, 0, sparse_dst, all, 0, 0) == 1, "sparse sprite reference");
    (void)rmgui_skin_cache_scope(cache);
    expect(rmgui_skin_paint(&b, &rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, 0, sparse_dst, all, 0, 0) == 1, "sparse sprite paint");
    expect(equal(), "packed sparse sprite preserves transparent and blended runs");
    {
        size_t bytes = 0;
        for (unsigned i = 0; i < SPRITE_CAP; ++i) bytes += cache->entries[i].bytes;
        expect(bytes > 0 && bytes < 12u * 1024u, "sparse sprites do not retain transparent centre pixels");
    }
    (void)rmgui_skin_cache_scope(NULL);
    declaration.mode = RMGUI_SKIN_TILE;
    declaration.source = (rmgui_rect_t){0, 2, 12, 1};
    declaration.left = declaration.top = declaration.right = declaration.bottom = 0;
    declaration.skip_center = 0;
    declaration.tint_kind = RMGUI_SKIN_TINT_LITERAL;
    declaration.tint.a = 128;
    expect(rmgui_skin_is_opaque(&rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, 0) == 0, "translucent tint needs underlay");
    declaration.tint_kind = RMGUI_SKIN_TINT_NONE;
    declaration.source.y = 1;
    expect(rmgui_skin_is_opaque(&rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, 0) == 0, "translucent source needs underlay");
    declaration.source.y = 2;
    declaration.mode = RMGUI_SKIN_NINE_PATCH;
    declaration.skip_center = 1;
    expect(rmgui_skin_is_opaque(&rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, 0) == 0, "skipped center needs underlay");
    expect(rmgui_skin_is_opaque(NULL, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, 0) == 0, "opaque query null refused");
    expect(rmgui_skin_cache_scope(cache) == NULL, "cache outer scope");
    expect(rmgui_skin_cache_scope(tiny) == cache, "cache nested scope");
    expect(rmgui_skin_cache_scope(cache) == tiny, "cache nested restore");
    expect(rmgui_skin_cache_scope(NULL) == cache, "cache outer restore");
    rmgui_skin_cache_clear(cache);
    rmgui_skin_cache_clear(NULL);
done:
    rmgui_skin_cache_destroy(cache);
    rmgui_skin_cache_destroy(tiny);
    rmgui_skin_cache_destroy(NULL);
}

static void ink_cache_sample(rmgui_skin_cache_t *cache,
                              const rmgui_style_resolved_t *rs, unsigned states, int change)
{
    rmgui_color_t expected, first, second;
    size_t fills, allocs;
    (void)counted_skin_cache_scope(NULL);
    expected = counted_skin_label_ink(rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, states);
    (void)counted_skin_cache_scope(cache);
    fills = skin_fill_calls; allocs = allocator_calls;
    first = counted_skin_label_ink(rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, states);
    if (skin_fill_calls == fills) fprintf(stderr, "ink key case=%d states=%u\n", change, states);
    expect(skin_fill_calls > fills, "changed ink key recomputes source samples");
    fills = skin_fill_calls;
    second = counted_skin_label_ink(rs, RMGUI_SKIN_TARGET_BUTTON,
        RMGUI_SKIN_PART_FACE, states);
    expect(skin_fill_calls == fills, "warm ink avoids source expansion");
    expect(allocator_calls == allocs, "ink cache does not allocate while painting");
    expect(memcmp(&expected, &first, sizeof first) == 0 &&
        memcmp(&expected, &second, sizeof second) == 0, "cached ink matches direct reference");
    (void)counted_skin_cache_scope(NULL);
}

static void ink_cache_contract(void)
{
    uint8_t data[8 * 8 * 4], other[sizeof data];
    rmgui_fb_t source = {8, 8, data};
    rmgui_skin_image_t local_image = {"ink", &source};
    rmgui_skin_t declaration = {0};
    rmgui_skin_set_t set = {&declaration, 1};
    rmgui_skin_bound_t bound;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_style_resolved_t rs;
    rmgui_skin_cache_t *cache = counted_skin_cache_create(1);
    expect(cache != NULL, "ink cache allocation");
    if (cache == NULL) return;
    memset(data, 255, sizeof data); memset(other, 255, sizeof other);
    declaration.sheet = "ink";
    declaration.target = RMGUI_SKIN_TARGET_BUTTON;
    declaration.part = RMGUI_SKIN_PART_FACE;
    declaration.tier_percent = 100;
    declaration.mode = RMGUI_SKIN_TILE;
    for (int change = 0; change < 19; ++change) {
        unsigned states = 0;
        counted_skin_cache_clear(cache);
        declaration.states = 0;
        source = (rmgui_fb_t){8, 8, data};
        declaration.source = (rmgui_rect_t){0, 0, 3, 3};
        declaration.tint_kind = change == 5 ? RMGUI_SKIN_TINT_ROLE :
            change == 6 || change == 7 ? RMGUI_SKIN_TINT_ROLE_RAMP :
            change >= 8 && change <= 10 ? RMGUI_SKIN_TINT_ROLE_BEVEL : RMGUI_SKIN_TINT_LITERAL;
        declaration.tint_role = RMGUI_STYLE_ROLE_ACCENT;
        declaration.tint = declaration.tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP ?
            (rmgui_color_t){RMGUI_STYLE_ROLE_PANEL, 0, 0, 255} :
            declaration.tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL ?
            (rmgui_color_t){RMGUI_STYLE_ROLE_BORDER, RMGUI_STYLE_ROLE_TEXT, 0, 255} : white;
        style = *rmgui_style_builtin();
        expect(counted_skin_bind(&set, &local_image, 1, &bound, 1, &binding, NULL, 0) == 0,
            "ink cache bind");
        expect(counted_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
            0, 14, 100, &rs) == 0, "ink cache resolve");
        ink_cache_sample(cache, &rs, states, change);
        switch (change) {
        case 0: rs.text.r ^= 1; break;
        case 1: style.colors.text.r ^= 1; break;
        case 2: style.colors.text_muted.r ^= 1; break;
        case 3: style.colors.background.r ^= 1; break;
        case 4: declaration.tint.r = 128; break;
        case 5: style.colors.accent.r ^= 1; break;
        case 6: style.colors.panel.r ^= 1; break;
        case 7: style.colors.accent.r ^= 1; break;
        case 8: style.colors.accent.r ^= 1; break;
        case 9: style.colors.border.r ^= 1; break;
        case 10: style.colors.text.r ^= 1; break;
        case 11: declaration.source.x = 1; break;
        case 12: declaration.source.w = 2; break;
        case 13: source.width = 7; break;
        case 14: source.height = 7; break;
        case 15: source.pixels = other; break;
        case 16:
            states = declaration.states = RMGUI_STYLE_STATE_DISABLED;
            break;
        case 17:
            declaration.tint_kind = RMGUI_SKIN_TINT_ROLE_RAMP;
            declaration.tint.r = RMGUI_STYLE_ROLE_PANEL;
            break;
        default:
            memset(data, 0, sizeof data);
            for (size_t i = 3; i < sizeof data; i += 4) data[i] = 255;
            counted_skin_cache_clear(cache);
            break;
        }
        ink_cache_sample(cache, &rs, states, change);
    }
    counted_skin_cache_destroy(cache);
}

static void sprite_slot_contract(void)
{
    uint8_t data[4] = {255, 255, 255, 255}, output[4] = {0};
    rmgui_fb_t source = {1, 1, data}, destination = {1, 1, output};
    rmgui_skin_image_t local_image = {"slots", &source};
    rmgui_skin_t declaration = {0};
    rmgui_skin_set_t set = {&declaration, 1};
    rmgui_skin_bound_t bound;
    rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_style_resolved_t rs;
    rmgui_skin_cache_t *cache = counted_skin_cache_create(2u * 1024u * 1024u);
    size_t fills = 0, allocs = 0;
    expect(cache != NULL, "inventory cache allocation");
    if (cache == NULL) return;
    declaration.sheet = "slots";
    declaration.target = RMGUI_SKIN_TARGET_BUTTON;
    declaration.part = RMGUI_SKIN_PART_FACE;
    declaration.tier_percent = 100;
    declaration.mode = RMGUI_SKIN_NINE_PATCH;
    declaration.source = (rmgui_rect_t){0, 0, 1, 1};
    expect(counted_skin_bind(&set, &local_image, 1, &bound, 1, &binding, NULL, 0) == 0,
        "inventory cache bind");
    expect(counted_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
        0, 14, 100, &rs) == 0, "inventory cache resolve");
    (void)counted_skin_cache_scope(cache);
    for (int pass = 0; pass < 2; ++pass) {
        for (int width = 1; width <= 400; ++width)
            expect(counted_skin_paint(&destination, &rs, RMGUI_SKIN_TARGET_BUTTON,
                RMGUI_SKIN_PART_FACE, 0, (rmgui_rect_t){0, 0, width, 1},
                (rmgui_rect_t){0, 0, 1, 1}, 0, 0) == 1, "inventory sprite paint");
        if (pass == 0) { fills = skin_fill_calls; allocs = allocator_calls; }
    }
    expect(skin_fill_calls == fills && allocator_calls == allocs,
        "400-sprite warm inventory neither thrashes slots nor allocates");
    (void)counted_skin_cache_scope(NULL);
    counted_skin_cache_destroy(cache);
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

static void opaque_center_contract(void)
{
    uint8_t data[4 * 4 * 4] = {0};
    rmgui_fb_t source = {4, 4, data};
    rmgui_skin_image_t image = {"center", &source};
    rmgui_skin_t declaration = {.source = {0, 0, 4, 4}, .left = 1, .right = 1,
        .top = 1, .bottom = 1, .tier_percent = 100, .target = RMGUI_SKIN_TARGET_WINDOW,
        .part = RMGUI_SKIN_PART_FACE, .mode = RMGUI_SKIN_NINE_PATCH,
        .tint_kind = RMGUI_SKIN_TINT_LITERAL, .tint = {255, 255, 255, 255}};
    rmgui_skin_set_t set = {&declaration, 1};
    rmgui_skin_bound_t bound;
    rmgui_skin_binding_t binding;
    rmgui_style_resolved_t rs;
    rmgui_rect_t center;
    declaration.sheet = "center";
    for (int y = 1; y < 3; ++y)
        for (int x = 1; x < 3; ++x) data[(y * 4 + x) * 4 + 3] = 255;
    expect(rmgui_skin_bind(&set, &image, 1, &bound, 1, &binding, NULL, 0) == 0,
        "opaque center bind");
    expect(rmgui_style_resolve_with_skins(rmgui_style_builtin(), &binding,
        RMGUI_STYLE_CLASS_WINDOW, 0, 14, 100, &rs) == 0, "opaque center resolve");
    center = rmgui__skin_opaque_center(&rs, RMGUI_SKIN_TARGET_WINDOW,
        RMGUI_SKIN_PART_FACE, 0, (rmgui_rect_t){10, 12, 20, 16});
    expect(center.x == 11 && center.y == 13 && center.w == 18 && center.h == 14,
        "opaque center excludes transparent borders");
    for (int variant = 0; variant < 4; ++variant) {
        declaration.tint.a = variant == 0 ? 254 : 255;
        declaration.skip_center = variant == 1;
        data[(1 * 4 + 1) * 4 + 3] = variant == 2 ? 254 : 255;
        center = rmgui__skin_opaque_center(&rs, RMGUI_SKIN_TARGET_WINDOW,
            RMGUI_SKIN_PART_FACE, 0, (rmgui_rect_t){0, 0, variant == 3 ? 1 : 20, 16});
        expect(center.w == 0 && center.h == 0, "unproven opaque centers remain visible");
    }
}

/* The background of a bound box: the art's insets as bands, the pixels of
 * its centre colour whole, a pixel within the contrast bound in part, and
 * the border ring and the transparent corner excluded. */
static void box_ground_contract(void)
{
    enum { N = 6 };
    static const uint8_t face[4] = {200, 210, 220, 255}, ring[4] = {40, 50, 60, 255};
    uint8_t data[N * N * 4] = {0};
    rmgui_fb_t source = {N, N, data};
    rmgui_skin_image_t image = {"ground", &source};
    rmgui_skin_t declaration = {.source = {0, 0, N, N}, .left = 2, .right = 2,
        .top = 2, .bottom = 2, .tier_percent = 100, .target = RMGUI_SKIN_TARGET_PANEL,
        .part = RMGUI_SKIN_PART_FACE, .mode = RMGUI_SKIN_NINE_PATCH,
        .tint_kind = RMGUI_SKIN_TINT_LITERAL, .tint = {255, 255, 255, 255}};
    rmgui_skin_set_t set = {&declaration, 1};
    rmgui_skin_bound_t bound;
    rmgui_skin_binding_t binding;
    rmgui_style_resolved_t rs, plain;
    rmgui_mask_nine_t nine = {0};
    declaration.sheet = "ground";
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x) {
            int rim = x == 0 || y == 0 || x == N - 1 || y == N - 1;
            int corner = (x == 0 || x == N - 1) && (y == 0 || y == N - 1);
            if (!corner) memcpy(&data[(y * N + x) * 4], rim ? ring : face, 4);
        }
    data[(1 * N + 1) * 4] = 184; /* 16 of the 32 allowed from the face's red */
    expect(rmgui_skin_bind(&set, &image, 1, &bound, 1, &binding, NULL, 0) == 0,
        "box ground bind");
    expect(rmgui_style_resolve_with_skins(rmgui_style_builtin(), &binding,
        RMGUI_STYLE_CLASS_TEXT_FIELD, 0, 14, 100, &rs) == 0, "box ground resolve");
    expect(rmgui_paint_box_ground(&rs, &nine) == 0, "bound box ground");
    expect(nine.left == 2 && nine.top == 2 && nine.right == 2 && nine.bottom == 2,
        "box ground bands are the art's insets");
    expect(nine.corner[0].width == 2 && nine.corner[0].height == 2 &&
        nine.corner[0].coverage[0] == 0 && nine.corner[0].coverage[1] == 0 &&
        nine.corner[0].coverage[2] == 0 && nine.corner[0].coverage[3] == 127,
        "box ground corner excludes transparency and ring, part-covers near-face");
    expect(nine.corner[3].coverage[0] == 255 && nine.corner[3].coverage[3] == 0,
        "box ground far corner keeps the face and excludes the transparent pixel");
    expect(nine.edge[0].width == 1 && nine.edge[0].height == 2 &&
        nine.edge[0].coverage[0] == 0 && nine.edge[0].coverage[1] == 255 &&
        nine.edge[3].width == 2 && nine.edge[3].height == 1 &&
        nine.edge[3].coverage[0] == 255 && nine.edge[3].coverage[1] == 0,
        "box ground edges exclude the ring and keep the face");
    data[(2 * N + 2) * 4 + 3] = 254;
    expect(rmgui_paint_box_ground(&rs, &nine) == 0 && nine.left == 0 && nine.top == 0 &&
        nine.corner[0].coverage == NULL && nine.edge[0].coverage == NULL,
        "a face without an opaque centre is whole background");
    data[(2 * N + 2) * 4 + 3] = 255;
    expect(rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_TEXT_FIELD, 0, 14,
        200, &plain) == 0 && plain.border_width > 0, "plain box resolve");
    expect(rmgui_paint_box_ground(&plain, &nine) == 0 && nine.left == plain.border_width &&
        nine.bottom == plain.border_width && nine.corner[0].coverage == NULL &&
        nine.edge[2].coverage == NULL,
        "an unbound box's ground stops at its border rings");
    expect(rmgui_paint_box_ground(NULL, &nine) == -1 && nine.left == 0 &&
        rmgui_paint_box_ground(&rs, NULL) == -1, "box ground refusals");
    rmgui_mask_nine_free(&nine);
}

int main(int argc, char **argv)
{
    int only_digest = argc == 3 && strcmp(argv[1], "--digest") == 0;
    if ((!only_digest && argc != 2) || setup(argv[argc-1]) != 0) return 2;
    matrix(); states_and_tiers(); fallback_and_transparency(); refusals(); tile_and_tint(); painters();
    allocation_contract();
    role_ramp();
    role_bevel();
    title_ink_contract();
    chrome_hooks();
    field_chrome_hooks();
    independent_choice_indicators();
    independent_choice_marks();
    declaration_capacity();
    directional_arrow_hooks();
    sprite_cache_contract();
    opaque_center_contract();
    box_ground_contract();
    ink_cache_contract();
    sprite_slot_contract();
    expect(memcmp(original, pixels, sizeof pixels) == 0, "borrowed source bytes never written");
    rmgui_fb_free(&a); rmgui_fb_free(&b); rmgui_font_fini(&font); free(font_bytes);
    if (failures != 0) return 1;
    if (only_digest) printf("digest=%08lx\n", (unsigned long)digest);
    else puts("skin: decode/bind/resolve/paint matrix, priority, tiers, fallback, alpha, anchoring and transactional refusals PASS");
    return 0;
}
