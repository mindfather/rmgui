#include <rmgui/style_kdl.h>
#include <rmgui/rmgui.h>
#include "../rmgui/core/skin_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static int reporting;
static uint32_t digest = 2166136261u;
static rmgui_font_t font;
static unsigned char *font_bytes;
static rmgui_fb_t actual, expected;
static const rmgui_rect_t all = {0, 0, 240, 160};
static const rmgui_color_t paper = {255, 255, 255, 255};
static const rmgui_color_t ink = {0, 0, 0, 255};
static const rmgui_color_t accent = {0, 40, 100, 255};
static const rmgui_color_t focus = {180, 60, 0, 255};

static void expect(int ok, const char *message)
{
    if (!ok) { fprintf(stderr, "skin-fidelity: FAIL %s\n", message); ++failures; }
}
static int same(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}
static rmgui_color_t pixel(const rmgui_fb_t *fb, int x, int y)
{
    const unsigned char *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
    return (rmgui_color_t){p[0], p[1], p[2], p[3]};
}
static int equal(void)
{
    return memcmp(actual.pixels, expected.pixels, (size_t)all.w * (size_t)all.h * 4) == 0;
}
static void hash(void)
{
    size_t bytes = (size_t)all.w * (size_t)all.h * 4;
    for (size_t i = 0; i < bytes; ++i) { digest ^= actual.pixels[i]; digest *= 16777619u; }
}
static int decode(const char *text, rmgui_style_snapshot_t *style,
    rmgui_skin_t *entries, rmgui_skin_set_t *set)
{
    char error[RMGUI_STYLE_ERROR_CAP];
    static char names[2][RMGUI_STYLE_DEFAULT_MAX_BYTES];
    static unsigned half;
    half ^= 1u;
    int result = rmgui_style_decode_with_assets_kdl(text, strlen(text), 0, NULL, style,
        NULL, entries, 32, names[half], sizeof names[half], set, error, sizeof error);
    if (result != 0) fprintf(stderr, "skin-fidelity decode: %s\n", error);
    return result;
}
static void colors(rmgui_style_snapshot_t *style)
{
    style->colors.background = paper; style->colors.text = ink;
    style->colors.accent = accent; style->colors.focus = focus;
}
static void control(rmgui_target_t *target, int kind,
    const rmgui_style_resolved_t *rs, rmgui_rect_t rect)
{
    switch (kind) {
    case 0: rmgui_tab_paint_to(target, &font, rs, rect, all, "Selected"); break;
    case 1: rmgui_button_paint_to(target, &font, rs, rect, all, "Selected"); break;
    case 2: rmgui_list_row_paint_to(target, &font, rs, rect, all, "Selected"); break;
    default: rmgui_dropdown_paint_to(target, &font, rs, rect, all, "Selected"); break;
    }
}
static void labels(void)
{
    static const char text[] = "schema 3\nskins {\n"
        "skin button face selected sheet=art tier=100 { source 0 0 3 3; insets 1 1 1 1; mode nine-patch; tint accent; }\n"
        "skin dropdown face selected sheet=art tier=100 { source 0 0 3 3; insets 1 1 1 1; mode nine-patch; tint accent; }\n"
        "skin list-row face selected sheet=art tier=100 { source 0 0 3 3; insets 1 1 1 1; mode nine-patch; tint accent; }\n"
        "skin tab face selected sheet=art tier=100 { source 0 0 3 3; insets 1 1 1 1; mode nine-patch; tint accent; }\n}\n";
    static const rmgui_style_class_t classes[] = {RMGUI_STYLE_CLASS_TAB,
        RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_CLASS_DROPDOWN};
    unsigned char pixels[3 * 3 * 4];
    rmgui_fb_t sheet = {3, 3, pixels};
    rmgui_skin_image_t image = {"art", &sheet};
    rmgui_skin_t entries[32]; rmgui_skin_bound_t bound[32];
    rmgui_skin_set_t set; rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_rect_t rect = {8, 8, 200, 60};
    memset(pixels, 255, sizeof pixels);
    if (decode(text, &style, entries, &set) != 0) { ++failures; return; }
    colors(&style);
    expect(rmgui_skin_bind(&set, &image, 1, bound, 32, &binding, NULL, 0) == 0, "label bind");
    for (int scale = 100; scale <= 200; scale += 50) for (int kind = 0; kind < 4; ++kind) {
        rmgui_style_resolved_t rs, plain;
        rmgui_target_t a = rmgui_target_cpu(&actual), b = rmgui_target_cpu(&expected);
        expect(rmgui_style_resolve_with_skins(&style, &binding, classes[kind],
            RMGUI_STYLE_STATE_SELECTED, 14, scale, &rs) == 0, "label resolve");
        rs.text = rs.background = rs.border = accent;
        plain = rs; plain.skin = NULL; plain.skin_colors = NULL; plain.text = paper;
        rmgui_fb_clear(&actual, paper); rmgui_fb_clear(&expected, paper);
        control(&a, kind, &rs, rect); control(&b, kind, &plain, rect);
        expect(equal(), "tab/button/row/dropdown selected ink matches readable role oracle"); hash();
        rs.skin = NULL; rs.skin_colors = NULL; plain = rs;
        rmgui_fb_clear(&actual, paper); rmgui_fb_clear(&expected, paper);
        control(&a, kind, &rs, rect); control(&b, kind, &plain, rect);
        expect(equal(), "unskinned labels remain byte-identical");
    }
    {
        rmgui_style_resolved_t rs;
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
            RMGUI_STYLE_STATE_SELECTED, 14, 100, &rs) == 0, "material resolve");
        rs.text = accent;
        for (unsigned tint = RMGUI_SKIN_TINT_NONE; tint <= RMGUI_SKIN_TINT_ROLE_BEVEL; ++tint)
        for (int dark = 0; dark < 2; ++dark) {
            rmgui_skin_t *entry = &entries[0];
            style.colors.background = dark ? ink : paper;
            style.colors.text = dark ? paper : ink;
            entry->tint_kind = (uint8_t)tint;
            entry->tint = accent;
            entry->tint_role = RMGUI_STYLE_ROLE_ACCENT;
            if (tint == RMGUI_SKIN_TINT_ROLE_RAMP)
                entry->tint = (rmgui_color_t){RMGUI_STYLE_ROLE_BACKGROUND, 0, 0, 255};
            if (tint == RMGUI_SKIN_TINT_ROLE_BEVEL)
                entry->tint = (rmgui_color_t){RMGUI_STYLE_ROLE_ACCENT, RMGUI_STYLE_ROLE_ACCENT, 0, 255};
            expect(same(rmgui__skin_label_ink(&rs, RMGUI_SKIN_TARGET_BUTTON,
                RMGUI_SKIN_PART_FACE, rs.states), tint == RMGUI_SKIN_TINT_NONE ? ink : paper),
                "center ink accounts for each tint in light and dark role schemes");
        }
        rs.states |= RMGUI_STYLE_STATE_DISABLED;
        expect(same(rmgui__skin_label_ink(&rs, RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE, rs.states), rs.text), "disabled ink gate unchanged");
        rs.states = RMGUI_STYLE_STATE_SELECTED; rs.text.a = 0;
        expect(same(rmgui__skin_label_ink(&rs, RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE, rs.states), rs.text), "invisible ink gate unchanged");
        rs.text = accent; entries[0].skip_center = 1;
        expect(same(rmgui__skin_label_ink(&rs, RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE, rs.states), rs.text), "omitted center keeps resolved ink");
        entries[0].skip_center = 0; entries[0].left = 2;
        expect(same(rmgui__skin_label_ink(&rs, RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE, rs.states), rs.text), "absent source center keeps resolved ink");
        entries[0].left = 1;
        entries[0].skip_center = 0; pixels[(1 * 3 + 1) * 4 + 3] = 0;
        expect(same(rmgui__skin_label_ink(&rs, RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE, rs.states), rs.text), "transparent center keeps resolved ink");
    }
}
static double relative_luminance(rmgui_color_t color)
{
    double channels[3] = {color.r / 255.0, color.g / 255.0, color.b / 255.0};
    for (int i = 0; i < 3; ++i)
        channels[i] = channels[i] <= 0.04045 ? channels[i] / 12.92 :
            pow((channels[i] + 0.055) / 1.055, 2.4);
    return 0.2126 * channels[0] + 0.7152 * channels[1] + 0.0722 * channels[2];
}
static double label_contrast(rmgui_color_t color, rmgui_color_t face)
{
    double a, b = relative_luminance(face);
    color.a = (uint8_t)((color.a * 250u + 127) / 255);
    a = relative_luminance(rmgui_draw_blend(face, color));
    return a > b ? (a + 0.05) / (b + 0.05) : (b + 0.05) / (a + 0.05);
}
static rmgui_color_t mix_ink(rmgui_color_t muted, rmgui_color_t strong, unsigned amount)
{
    return (rmgui_color_t){
        (uint8_t)((muted.r * (255 - amount) + strong.r * amount + 127) / 255),
        (uint8_t)((muted.g * (255 - amount) + strong.g * amount + 127) / 255),
        (uint8_t)((muted.b * (255 - amount) + strong.b * amount + 127) / 255),
        (uint8_t)((muted.a * (255 - amount) + strong.a * amount + 127) / 255)};
}
static void disabled_labels(void)
{
    static const char text[] = "schema 3\nskins {\n"
        "skin button face normal sheet=art tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin button face disabled sheet=art tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin dropdown face normal sheet=art tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin dropdown face disabled sheet=art tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin list-row face normal sheet=art tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin list-row face disabled sheet=art tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin tab face normal sheet=art tier=100 { source 0 0 1 1; mode tile; }\n"
        "skin tab face disabled sheet=art tier=100 { source 0 0 1 1; mode tile; }\n}\n";
    static const rmgui_style_class_t classes[] = {RMGUI_STYLE_CLASS_TAB,
        RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_CLASS_DROPDOWN};
    static const rmgui_skin_target_t targets[] = {RMGUI_SKIN_TARGET_TAB,
        RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_TARGET_LIST_ROW, RMGUI_SKIN_TARGET_DROPDOWN};
    static const rmgui_color_t faces[] = {
        {38,120,208,255}, {225,234,243,255}, {238,238,238,255}, {40,40,45,255}};
    static const rmgui_color_t muted[] = {
        {135,135,135,255}, {195,205,215,255}, {208,208,208,255}, {70,70,75,255}};
    unsigned char pixels[4]; rmgui_fb_t sheet = {1, 1, pixels};
    rmgui_skin_image_t image = {"art", &sheet};
    rmgui_skin_t entries[32]; rmgui_skin_bound_t bound[32];
    rmgui_skin_set_t set; rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_rect_t rect = {8, 8, 200, 60};
    if (decode(text, &style, entries, &set) != 0) { ++failures; return; }
    expect(rmgui_skin_bind(&set, &image, 1, bound, 32, &binding, NULL, 0) == 0,
        "disabled-label bind");
    for (int material = 0; material < 4; ++material) {
        colors(&style);
        if (material == 3) { style.colors.text = paper; style.colors.background = ink; }
        style.colors.text_muted = muted[material];
        pixels[0] = faces[material].r; pixels[1] = faces[material].g;
        pixels[2] = faces[material].b; pixels[3] = 255;
        expect(label_contrast(muted[material], faces[material]) < 2.0,
            "disabled regression begins with unreadable muted role");
        for (int kind = 0; kind < 4; ++kind) for (int scale = 100; scale <= 200; scale += 50) {
            rmgui_style_resolved_t enabled, disabled, plain;
            rmgui_color_t on, off, minimal;
            double cr_on, cr_off;
            unsigned amount;
            rmgui_target_t a = rmgui_target_cpu(&actual), b = rmgui_target_cpu(&expected);
            expect(rmgui_style_resolve_with_skins(&style, &binding, classes[kind],
                0, 14, scale, &enabled) == 0, "enabled label resolve");
            expect(rmgui_style_resolve_with_skins(&style, &binding, classes[kind],
                RMGUI_STYLE_STATE_DISABLED, 14, scale, &disabled) == 0, "disabled label resolve");
            enabled.text = style.colors.text; disabled.text = muted[material];
            on = rmgui__skin_label_ink(&enabled, targets[kind], RMGUI_SKIN_PART_FACE, enabled.states);
            off = rmgui__skin_label_ink(&disabled, targets[kind], RMGUI_SKIN_PART_FACE, disabled.states);
            cr_on = label_contrast(on, faces[material]); cr_off = label_contrast(off, faces[material]);
            expect(cr_off >= 2.0, "disabled skinned labels reach WCAG 2:1 at glyph coverage 250");
            expect(cr_off < cr_on && cr_off <= 0.65 * cr_on && !same(on, off),
                "disabled skinned ink retains enabled-to-disabled fading order");
            minimal = muted[material];
            for (amount = 0; amount < 255; ++amount) {
                minimal = mix_ink(muted[material], on, amount);
                if (label_contrast(minimal, faces[material]) >= 2.0) break;
            }
            expect(amount < 255 && same(off, minimal), "disabled role mix is the first legible quantized blend");
            plain = disabled; plain.skin = NULL; plain.skin_colors = NULL;
            expect(same(rmgui__skin_label_ink(&plain, targets[kind], RMGUI_SKIN_PART_FACE,
                plain.states), muted[material]), "unskinned disabled ink is unchanged");
            plain.text = off; plain.background = plain.border = faces[material]; plain.overlay_disabled.a = 0;
            rmgui_fb_clear(&actual, paper); rmgui_fb_clear(&expected, paper);
            control(&a, kind, &disabled, rect); control(&b, kind, &plain, rect);
            expect(equal(), "real disabled tab/button/list/dropdown painters use legible role mix"); hash();
            if (reporting && kind == 1 && scale == 100)
                printf("disabled material=%d contrast=%.6f enabled=%.6f mix=%u\n", material, cr_off, cr_on, amount);
        }
    }
}

static void disabled_gradient_labels(void)
{
    static const char text[] = "schema 3\nskins {\n"
        "skin button face disabled sheet=art tier=100 { source 0 0 1 24; insets 0 3 0 3; mode nine-patch; }\n}\n";
    unsigned char pixels[24 * 4]; rmgui_fb_t sheet = {1, 24, pixels}, mask = {0};
    rmgui_skin_image_t image = {"art", &sheet};
    rmgui_skin_t entries[32]; rmgui_skin_bound_t bound[32];
    rmgui_skin_set_t set; rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_rect_t rect = {8, 8, 160, 48};
    if (decode(text, &style, entries, &set) != 0 ||
        rmgui_fb_alloc(&mask, all.w, all.h) != 0) { ++failures; return; }
    expect(rmgui_skin_bind(&set, &image, 1, bound, 32, &binding, NULL, 0) == 0,
        "disabled gradient bind");
    for (int dark = 0; dark < 2; ++dark) {
        rmgui_style_resolved_t rs, probe;
        double minimum = 100.0;
        unsigned samples = 0;
        colors(&style);
        style.colors.text_muted = (rmgui_color_t){190, 190, 190, 255};
        if (dark) {
            style.colors.text = paper; style.colors.background = ink;
            style.colors.text_muted = (rmgui_color_t){70, 70, 70, 255};
        }
        for (int y = 0; y < 24; ++y) {
            pixels[y * 4] = pixels[y * 4 + 1] = pixels[y * 4 + 2] =
                (unsigned char)((dark ? 32 : 220) + y);
            pixels[y * 4 + 3] = 255;
        }
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
            RMGUI_STYLE_STATE_DISABLED, 24, 100, &rs) == 0, "disabled gradient resolve");
        rs.text = style.colors.text_muted;
        rmgui_fb_clear(&actual, style.colors.background); rmgui_fb_clear(&expected, style.colors.background);
        rmgui_button_paint(&actual, &font, &rs, rect, all, "");
        rmgui_button_paint(&expected, &font, &rs, rect, all, "MMMM");
        probe = rs; probe.skin = NULL; probe.skin_colors = NULL;
        probe.background = probe.border = ink; probe.text = paper; probe.overlay_disabled.a = 0;
        rmgui_fb_clear(&mask, ink);
        rmgui_button_paint(&mask, &font, &probe, rect, all, "MMMM");
        for (int y = rect.y; y < rect.y + rect.h; ++y)
            for (int x = rect.x; x < rect.x + rect.w; ++x) {
                double a, b, contrast;
                if (pixel(&mask, x, y).r < 250) continue;
                ++samples;
                a = relative_luminance(pixel(&actual, x, y));
                b = relative_luminance(pixel(&expected, x, y));
                contrast = a > b ? (a + 0.05) / (b + 0.05) : (b + 0.05) / (a + 0.05);
                if (contrast < minimum) minimum = contrast;
            }
        expect(samples != 0 && minimum >= 2.0,
            "every dense disabled glyph pixel contrasts 2:1 against its actual gradient fill");
        if (reporting) printf("disabled gradient dark=%d minimum=%.6f samples=%u\n", dark, minimum, samples);
        hash();
    }
    rmgui_fb_free(&mask);
}

static void capsule_focus_caps(void)
{
    static const char text[] = "schema 3\nskins {\n"
        "skin button face selected sheet=art tier=100 { source 0 0 48 22; insets 11 10 11 10; mode nine-patch; }\n"
        "skin button face focused sheet=art tier=100 { source 48 0 48 22; insets 11 10 11 10; mode nine-patch; }\n}\n";
    unsigned char pixels[96 * 22 * 4];
    rmgui_fb_t sheet = {96, 22, pixels};
    rmgui_skin_image_t image = {"art", &sheet};
    rmgui_skin_t entries[32]; rmgui_skin_bound_t bound[32];
    rmgui_skin_set_t set; rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    for (int y = 0; y < 22; ++y) for (int x = 0; x < 96; ++x) {
        rmgui_color_t color = x < 48 ? accent :
            (x < 50 || x >= 94 || y < 2 || y >= 20) ? focus : paper;
        unsigned char *p = pixels + (y * 96 + x) * 4;
        p[0] = color.r; p[1] = color.g; p[2] = color.b; p[3] = color.a;
    }
    if (decode(text, &style, entries, &set) != 0) { ++failures; return; }
    colors(&style);
    expect(rmgui_skin_bind(&set, &image, 1, bound, 32, &binding, NULL, 0) == 0,
        "capsule-cap bind");
    for (int scale = 100; scale <= 200; scale += 50) {
        rmgui_style_resolved_t rs;
        rmgui_rect_t rect = {5, 5, 56 * scale / 100, 28 * scale / 100};
        unsigned preserved = 0, ring = 0;
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
            RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED, 14, scale, &rs) == 0,
            "capsule-cap resolve");
        rmgui_fb_clear(&actual, paper);
        expect(rmgui_skin_paint(&actual, &rs, RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE, rs.states, rect, all, 0, 0), "capsule-cap paint");
        for (int y = rect.y; y < rect.y + rect.h; ++y)
            for (int x = rect.x; x < rect.x + rect.w; ++x) {
                preserved += same(pixel(&actual, x, y), accent);
                ring += same(pixel(&actual, x, y), focus);
            }
        expect(preserved * 100 >= (unsigned)(rect.w * rect.h) * 75,
            "wide capsule caps preserve at least 75 percent selected face");
        if (reporting) printf("capsule-cap scale=%d selected=%u/%u focus=%u\n",
            scale, preserved, (unsigned)(rect.w * rect.h), ring);
        expect(ring > 0, "wide capsule caps retain visible authored focus perimeter");
        hash();
        {
            rmgui_draw_command_t commands[8]; rmgui_draw_resource_t resources[4];
            unsigned char payload[1024];
            rmgui_draw_stream_t stream = {.commands=commands, .command_capacity=8,
                .resources=resources, .resource_capacity=4,
                .payload=payload, .payload_capacity=sizeof payload};
            rmgui_target_t record = rmgui_target_record(&stream, all.w, all.h);
            rmgui_skin_cache_t *cache = rmgui_skin_cache_create(131072);
            rmgui_skin_cache_t *previous;
            rmgui_fb_clear(&expected, paper);
            expect(rmgui_skin_paint_to(&record, &rs, RMGUI_SKIN_TARGET_BUTTON,
                RMGUI_SKIN_PART_FACE, rs.states, rect, all, 0, 0), "capsule-cap record");
            expect(stream.command_count == 5 &&
                rmgui_target_finish(&stream) == RMGUI_TARGET_OK &&
                rmgui_target_submit(&stream, &expected, NULL, 0) == RMGUI_TARGET_OK,
                "capsule-cap records disjoint bounded perimeter commands");
            expect(equal(), "wide-cap direct and record/replay byte parity");
            expect(cache != NULL, "capsule-cap cache setup");
            previous = rmgui_skin_cache_scope(cache);
            for (int warm = 0; warm < 2; ++warm) {
                rmgui_fb_clear(&expected, paper);
                expect(rmgui_skin_paint(&expected, &rs, RMGUI_SKIN_TARGET_BUTTON,
                    RMGUI_SKIN_PART_FACE, rs.states, rect, all, 0, 0), "capsule-cap cached paint");
                expect(equal(), "wide-cap cold/warm cached and uncached byte parity");
            }
            (void)rmgui_skin_cache_scope(previous);
            rmgui_skin_cache_destroy(cache);
        }
    }
}

static void segmented_tab_focus(void)
{
    static const char text[] = "schema 3\nskins {\n"
        "skin tab fill selected sheet=art tier=100 { source 0 0 3 3; insets 1 1 1 1; mode nine-patch; tint accent; }\n"
        "skin tab fill focused sheet=art tier=100 { source 0 0 3 3; insets 1 1 1 1; mode nine-patch; tint focus; }\n}\n";
    unsigned char pixels[3 * 3 * 4];
    rmgui_fb_t sheet = {3, 3, pixels};
    rmgui_skin_image_t image = {"art", &sheet};
    rmgui_skin_t entries[32]; rmgui_skin_bound_t bound[32];
    rmgui_skin_set_t set; rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    memset(pixels, 255, sizeof pixels);
    if (decode(text, &style, entries, &set) != 0) { ++failures; return; }
    colors(&style);
    expect(rmgui_skin_bind(&set, &image, 1, bound, 32, &binding, NULL, 0) == 0,
        "segmented focused-tab bind");
    for (int scale = 100; scale <= 200; scale += 50) {
        rmgui_style_resolved_t rs;
        rmgui_rect_t rect = {5, 5, 67 * scale / 100, 18 * scale / 100};
        rmgui_target_t target = rmgui_target_cpu(&actual);
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_TAB,
            RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED |
            RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED, 14, scale, &rs) == 0,
            "segmented focused-tab resolve");
        rmgui_fb_clear(&actual, paper);
        rmgui_tab_paint_segment_to(&target, &font, &rs, rect, all, NULL,
            RMGUI_TAB_SEGMENT_MIDDLE);
        expect(same(pixel(&actual, rect.x + rect.w / 2, rect.y), accent) &&
            same(pixel(&actual, rect.x, rect.y + rect.h / 2), accent) &&
            same(pixel(&actual, rect.x + rect.w - 1 - rs.border_width, rect.y + rect.h / 2), accent),
            "segmented selected tab owns its coloured perimeter through focus/hover/press");
        expect(same(pixel(&actual, rect.x + rect.w / 2, rect.y + rect.h / 2), accent),
            "segmented focused tab retains selected fill");
        hash();
    }
}

static void focus_composition(void)
{
    static const char text[] = "schema 3\nskins {\n"
        "skin button face selected sheet=art tier=100 { source 0 0 3 3; insets 1 1 1 1; mode nine-patch; tint accent; }\n"
        "skin button face focused sheet=art tier=100 { source 0 0 3 3; insets 1 1 1 1; mode nine-patch; tint focus; }\n}\n";
    unsigned char pixels[3 * 3 * 4]; rmgui_fb_t sheet = {3, 3, pixels};
    rmgui_skin_image_t image = {"art", &sheet};
    rmgui_skin_t entries[32]; rmgui_skin_bound_t bound[32];
    rmgui_skin_set_t set; rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style;
    rmgui_skin_cache_t *cache = rmgui_skin_cache_create(32768);
    rmgui_skin_cache_t *previous;
    memset(pixels, 255, sizeof pixels);
    expect(cache != NULL, "focus cache setup");
    if (decode(text, &style, entries, &set) != 0) { ++failures; rmgui_skin_cache_destroy(cache); return; }
    colors(&style);
    expect(rmgui_skin_bind(&set, &image, 1, bound, 32, &binding, NULL, 0) == 0, "focus bind");
    for (int scale = 100; scale <= 200; scale += 50) for (int tiny = 0; tiny < 2; ++tiny) {
        rmgui_style_resolved_t rs;
        rmgui_rect_t rect = tiny ? (rmgui_rect_t){5, 5, 1, 1} : (rmgui_rect_t){5, 5, 100, 50};
        rmgui_style_states_t states = RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED;
        rmgui_draw_command_t commands[8]; rmgui_draw_resource_t resources[4];
        unsigned char payload[1024];
        rmgui_draw_stream_t stream = {.commands=commands, .command_capacity=8,
            .resources=resources, .resource_capacity=4, .payload=payload, .payload_capacity=sizeof payload};
        rmgui_target_t record = rmgui_target_record(&stream, all.w, all.h);
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
            states, 14, scale, &rs) == 0, "focus resolve");
        rmgui_fb_clear(&actual, paper); rmgui_fb_clear(&expected, paper);
        expect(rmgui_skin_paint(&actual,&rs,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,
            states,rect,all,0,0), "focus base paints");
        expect(same(pixel(&actual,rect.x,rect.y),focus), "selected focus retains authored border");
        if (!tiny) expect(same(pixel(&actual,rect.x+rect.w/2,rect.y+rect.h/2),accent), "focus overlay preserves selected center");
        expect(rmgui_skin_paint_to(&record,&rs,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,
            states,rect,all,0,0), "focus record paints");
        expect(stream.command_count == (tiny ? 2u : 5u),
            "focus composition records base then disjoint perimeter bands");
        expect(rmgui_target_finish(&stream) == RMGUI_TARGET_OK &&
            rmgui_target_submit(&stream,&expected,NULL,0) == RMGUI_TARGET_OK, "focus record submit");
        expect(equal(), "focus direct and record/replay byte parity"); hash();
        rmgui_fb_clear(&expected, paper);
        previous = rmgui_skin_cache_scope(cache);
        expect(rmgui_skin_paint(&expected,&rs,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,
            states,rect,all,0,0), "cached focus paints");
        (void)rmgui_skin_cache_scope(previous);
        expect(equal(), "focus cache and uncached byte parity");
        {
            rmgui_rect_t cut = {rect.x, rect.y, 1, rect.h};
            rmgui_fb_clear(&actual, paper); rmgui_fb_clear(&expected, paper);
            expect(rmgui_skin_paint(&actual,&rs,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,
                states,rect,cut,0,0), "clipped focus paints");
            expect(rmgui_skin_paint(&expected,&rs,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,
                RMGUI_STYLE_STATE_FOCUSED,rect,cut,0,0), "clipped focus oracle paints");
            expect(equal(), "focus clip preserves destination sampling");
        }
    }
    {
        rmgui_style_resolved_t rs;
        rmgui_rect_t rect = {5, 5, 100, 50};
        rmgui_style_states_t states = RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED;
        expect(rmgui_style_resolve_with_skins(&style, &binding, RMGUI_STYLE_CLASS_BUTTON,
            states, 14, 100, &rs) == 0, "focus absence resolve");
        for (int missing = 0; missing < 2; ++missing) {
            entries[0].mode = RMGUI_SKIN_TILE;
            binding.entries = bound + missing;
            binding.count = missing ? 1 : 2;
            rmgui_fb_clear(&actual, paper); rmgui_fb_clear(&expected, paper);
            expect(rmgui_skin_paint(&actual,&rs,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,
                states,rect,all,0,0), "selected face without focus frame paints");
            expect(rmgui_skin_paint(&expected,&rs,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,
                RMGUI_STYLE_STATE_SELECTED,rect,all,0,0), "selected-only oracle paints");
            expect(equal(), "tile or missing focused art preserves selected pixels");
        }
        expect(!rmgui_skin_paint(&actual,&rs,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,
            states | RMGUI_STYLE_STATE_DISABLED,rect,all,0,0) && equal(),
            "disabled suppresses composition and never inherits selected art");
        expect(!rmgui_skin_paint(&actual,&rs,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,
            states | RMGUI_STYLE_STATE_INACTIVE,rect,all,0,0) && equal(),
            "inactive composition never inherits active art");
    }
    rmgui_skin_cache_destroy(cache);
}
static void axes(void)
{
    static const char text[] = "schema 3\nskins {\n"
        "skin scrollbar track normal sheet=art tier=100 { source 0 0 3 3; mode nine-patch; insets 1 1 1 1; }\n"
        "skin scrollbar thumb normal sheet=art tier=100 { source 0 0 3 3; mode nine-patch; insets 1 1 1 1; }\n"
        "skin scrollbar thumb hover sheet=art tier=100 { source 0 0 3 3; mode nine-patch; insets 1 1 1 1; }\n"
        "skin scrollbar thumb-horizontal normal sheet=art tier=100 { source 3 0 3 3; mode nine-patch; insets 1 1 1 1; }\n"
        "skin scrollbar track-horizontal normal sheet=art tier=100 { source 3 0 3 3; mode nine-patch; insets 1 1 1 1; }\n}\n";
    unsigned char pixels[6 * 3 * 4]; rmgui_fb_t sheet = {6, 3, pixels};
    rmgui_skin_image_t image = {"art", &sheet};
    rmgui_skin_t entries[32], decoded[32]; rmgui_skin_bound_t bound[32];
    rmgui_skin_set_t set, roundtrip; rmgui_skin_binding_t binding;
    rmgui_style_snapshot_t style, copy;
    char encoded[8192];
    for (int y=0; y<3; ++y) for (int x=0; x<6; ++x) {
        unsigned char *p = pixels + (y*6+x)*4;
        p[0] = p[1] = p[2] = (unsigned char)(40 + 80 * (x < 3 ? x : y)); p[3] = 255;
    }
    if (decode(text,&style,entries,&set) != 0) { ++failures; return; }
    expect(rmgui_style_encode_with_assets_kdl(&style,NULL,&set,encoded,sizeof encoded) > 0 &&
        decode(encoded,&copy,decoded,&roundtrip) == 0 && roundtrip.count == set.count &&
        roundtrip.entries[0].target == set.entries[0].target, "horizontal vocabulary roundtrip");
    for (size_t i=0; i<set.count; ++i) {
        rmgui_skin_t original=entries[i], restored=decoded[i];
        expect(strcmp(original.sheet,restored.sheet)==0, "horizontal sheet name roundtrip");
        restored.sheet=original.sheet;
        expect(memcmp(&original,&restored,sizeof original)==0, "horizontal declaration roundtrip");
    }
    expect(rmgui_skin_bind(&set,&image,1,bound,32,&binding,NULL,0) == 0,"axis bind");
    for (int scale=100; scale<=200; scale+=50) {
        rmgui_style_resolved_t rs;
        rmgui_scroll_t scroll = {0};
        rmgui_draw_command_t commands[16]; rmgui_draw_resource_t resources[4];
        unsigned char payload[2048];
        rmgui_draw_stream_t stream = {.commands=commands,.command_capacity=16,
            .resources=resources,.resource_capacity=4,.payload=payload,.payload_capacity=sizeof payload};
        rmgui_target_t record = rmgui_target_record(&stream,all.w,all.h);
        expect(rmgui_style_resolve_with_skins(&style,&binding,RMGUI_STYLE_CLASS_SCROLLBAR,
            0,14,scale,&rs) == 0,"axis resolve");
        scroll.style=&style; scroll.scale_percent=scale;
        scroll.axes=RMGUI_SCROLL_AXES_BOTH; scroll.scrollbar=RMGUI_SCROLL_VISIBILITY_ALWAYS;
        rmgui_scroll_layout(&scroll,1000,1000,all);
        expect(rmgui_scroll_set_offset(&scroll,RMGUI_SCROLL_AXES_X,50),"axis x offset");
        expect(rmgui_scroll_set_offset(&scroll,RMGUI_SCROLL_AXES_Y,50),"axis y offset");
        for (int horizontal=0; horizontal<2; ++horizontal) for (int hover=0; hover<2; ++hover) {
            rmgui_rect_t rect = horizontal ? scroll.horizontal.thumb : scroll.vertical.thumb;
            rmgui_skin_part_t part = horizontal && !hover ? RMGUI_SKIN_PART_THUMB_HORIZONTAL : RMGUI_SKIN_PART_THUMB;
            rmgui_style_states_t state = hover ? RMGUI_STYLE_STATE_HOVER : 0;
            scroll.horizontal.hover = scroll.vertical.hover = hover ? RMGUI_SCROLL_PART_THUMB : RMGUI_SCROLL_PART_NONE;
            rmgui_fb_clear(&actual,paper); rmgui_fb_clear(&expected,paper);
            rmgui_scroll_paint_styled(&actual,&scroll,rect,&rs);
            expect(rmgui_skin_paint(&expected,&rs,RMGUI_SKIN_TARGET_SCROLLBAR,part,state,rect,rect,0,0),"axis oracle paints");
            expect(equal(),"horizontal override, vertical art and missing-state legacy fallback"); hash();
        }
        scroll.horizontal.hover=scroll.vertical.hover=RMGUI_SCROLL_PART_NONE;
        for (int horizontal=0; horizontal<2; ++horizontal) {
            rmgui_scroll_t tracks = scroll;
            rmgui_rect_t rect = horizontal ? scroll.horizontal.track : scroll.vertical.track;
            rmgui_skin_part_t part = horizontal ? RMGUI_SKIN_PART_TRACK_HORIZONTAL : RMGUI_SKIN_PART_TRACK;
            tracks.horizontal.thumb = tracks.vertical.thumb = (rmgui_rect_t){0};
            rmgui_fb_clear(&actual,paper); rmgui_fb_clear(&expected,paper);
            rmgui_scroll_paint_styled(&actual,&tracks,rect,&rs);
            expect(rmgui_skin_paint(&expected,&rs,RMGUI_SKIN_TARGET_SCROLLBAR,part,0,rect,rect,0,0),
                "track oracle paints");
            expect(equal(),"horizontal and vertical tracks select axis-specific art"); hash();
        }
        rmgui_fb_clear(&actual,paper); rmgui_fb_clear(&expected,paper);
        rmgui_scroll_paint_styled(&actual,&scroll,all,&rs);
        rmgui_scroll_paint_styled_to(&record,&scroll,all,&rs);
        expect(rmgui_target_finish(&stream) == RMGUI_TARGET_OK &&
            rmgui_target_submit(&stream,&expected,NULL,0) == RMGUI_TARGET_OK,"axis record submit");
        expect(equal(),"axis direct and record/replay byte parity");
    }
    entries[3].target = RMGUI_SKIN_TARGET_SLIDER;
    set = (rmgui_skin_set_t){&entries[3],1};
    expect(rmgui_skin_bind(&set,&image,1,bound,32,&binding,NULL,0) == -1,"horizontal parts reject non-scrollbar target");
}
static int setup(const char *path)
{
    FILE *file = fopen(path,"rb");
    long length;
    if (file == NULL) return -1;
    if (fseek(file,0,SEEK_END) != 0 || (length=ftell(file)) <= 0 || fseek(file,0,SEEK_SET) != 0) { fclose(file); return -1; }
    font_bytes=malloc((size_t)length);
    if (font_bytes == NULL || fread(font_bytes,1,(size_t)length,file) != (size_t)length) { fclose(file); return -1; }
    fclose(file);
    if (rmgui_font_init(&font,font_bytes,(size_t)length) != 0 ||
        rmgui_fb_alloc(&actual,all.w,all.h) != 0 || rmgui_fb_alloc(&expected,all.w,all.h) != 0) return -1;
    return 0;
}
int main(int argc, char **argv)
{
    int only_digest = argc == 3 && strcmp(argv[1],"--digest") == 0;
    if ((!only_digest && argc != 2) || setup(argv[argc-1]) != 0) return 2;
    reporting = !only_digest;
    labels(); disabled_labels(); disabled_gradient_labels(); focus_composition();
    capsule_focus_caps(); segmented_tab_focus(); axes();
    rmgui_fb_free(&actual); rmgui_fb_free(&expected); rmgui_font_fini(&font); free(font_bytes);
    if (failures != 0) return 1;
    if (only_digest) printf("digest=%08lx\n",(unsigned long)digest);
    else puts("skin-fidelity: readable labels, focus border composition, horizontal material overrides and CPU/record/cache parity PASS");
    return 0;
}
