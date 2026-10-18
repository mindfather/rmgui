#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

static struct {
    int live, palette;
    rmgui_fb_t sheet;
    rmgui_skin_t declarations[RMGUI_SKIN_MAX_ENTRIES];
    rmgui_skin_set_t previous, set;
    rmgui_button_t swap;
    rmgui_rect_t swap_rect;
    size_t swap_node;
    char swap_label[96];
    uint16_t scroll;
} skins;

static const char declaration[] =
    "schema 3\nskins {\n"
    "skin button face normal sheet=\"synthetic\" tier=100 {\nsource 0 0 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin button face normal sheet=\"synthetic\" tier=150 {\nsource 4 0 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin button face normal sheet=\"synthetic\" tier=200 {\nsource 8 0 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin button face hover sheet=\"synthetic\" tier=100 {\nsource 0 4 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin button face disabled sheet=\"synthetic\" tier=100 {\nsource 4 4 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin dropdown face normal sheet=\"synthetic\" tier=100 {\nsource 0 0 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin slider track normal sheet=\"synthetic\" tier=100 {\nsource 0 0 3 1\ninsets 1 0 1 0\nmode nine-patch\n}\n"
    "skin slider thumb normal sheet=\"synthetic\" tier=100 {\nsource 0 4 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin choice indicator selected sheet=\"synthetic\" tier=100 {\nsource 0 0 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin list-row face normal sheet=\"synthetic\" tier=100 {\nsource 4 0 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin text-field face normal sheet=\"synthetic\" tier=100 {\nsource 0 0 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin tab face selected sheet=\"synthetic\" tier=100 {\nsource 0 4 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin window body normal sheet=\"synthetic\" tier=100 {\nsource 0 8 1 4\nmode tile\n}\n"
    "skin window card normal sheet=\"synthetic\" tier=100 {\nsource 0 0 3 3\ninsets 1 1 1 1\nmode nine-patch\n}\n"
    "skin panel face normal sheet=\"synthetic\" tier=100 {\nsource 8 4 3 3\ninsets 1 1 1 1\nmode nine-patch\ntint accent\n}\n"
    "skin backdrop face normal sheet=\"synthetic\" tier=100 {\nsource 0 8 1 4\nmode tile\ntint 230 245 255 255\n}\n";

static int enter(void)
{
    static rmgui_style_snapshot_t decoded;
    static char error[RMGUI_STYLE_ERROR_CAP];
    static const char *const atlas[] = {
        "slider fill selected", "window face normal", "window title normal",
        "window close normal", "window minimize normal", "window maximize normal",
        "window restore normal", "window close-glyph normal", "window minimize-glyph normal",
        "window maximize-glyph normal", "window restore-glyph normal",
        "context-menu face normal", "progress track normal", "progress fill normal",
        "progress stripes normal", "scrollbar track normal", "scrollbar thumb normal",
        "scrollbar decrement normal", "scrollbar increment normal"
    };
    static char document[8192];
    size_t i, used;
    int x, y;
    if (skins.live) return 0;
    if (rmgui_fb_alloc(&skins.sheet, 12, 12) != 0) return -1;
    for (y = 0; y < 12; ++y) for (x = 0; x < 12; ++x) {
        uint8_t *p = skins.sheet.pixels + (y * 12 + x) * 4;
        int edge = x % 4 == 0 || x % 4 == 2 || y % 4 == 0 || y % 4 == 2;
        p[0] = (uint8_t)(x >= 8 ? 235 : x >= 4 ? 105 : 65);
        p[1] = (uint8_t)(edge ? 105 : 205);
        p[2] = (uint8_t)(y >= 4 ? 110 : 220);
        p[3] = 255;
        if (x >= 8 && y >= 4 && y < 7) p[0] = p[1] = p[2] = (uint8_t)(edge ? 150 : 255);
        if (y >= 8) p[0] = p[1] = p[2] = (uint8_t)(y % 2 ? 205 : 240);
    }
    used = (size_t)snprintf(document, sizeof document, "%s", declaration);
    for (i = 0; i < sizeof atlas / sizeof atlas[0]; ++i)
        used += (size_t)snprintf(document + used, sizeof document - used,
            "skin %s sheet=\"synthetic\" tier=100 {\nsource 0 8 1 4\nmode tile\n}\n", atlas[i]);
    (void)snprintf(document + used, sizeof document - used, "}\n");
    if (strlen("synthetic") >= SHOW(RMGUI_SKIN_NAME_CAP) ||
        SHOW(rmgui_style_decode_with_assets_kdl)(document, strlen(document),
        NULL, &decoded, NULL, skins.declarations, SHOW(RMGUI_SKIN_MAX_ENTRIES),
        &skins.set, error, sizeof error) != 0) {
        note_diagnostic(error); rmgui_fb_free(&skins.sheet); return -1;
    }
    skins.previous = g.assets.set;
    g.assets.set = skins.set;
    if (assets_image_add("synthetic", &skins.sheet) != 0 || assets_bind() != 0) {
        assets_unbind(); g.assets.set = skins.previous;
        rmgui_fb_free(&skins.sheet); return -1;
    }
    skins.live = 1;
    return 0;
}

static int build(int parent)
{
    rmgui_layout_node_t row, viewport;
    rmgui_scroll_t scroll = {0};
    size_t row_index, viewport_index;
    int i;
    if (enter() != 0) return -1;
    if (add_paragraph(parent, "Synthetic borrowed sheets; exact-state procedural fallback. Click the palette swatch to swap role tint without recolouring authored art.", -1, 1, 0, 0) != 0)
        return -1;
    viewport = node_new(node_id(TAG_EXHIBIT, 299), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &skins.scroll) != 0)
        return -1;
    viewport.scroll = skins.scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&viewport, parent, 9, &viewport_index) != 0) return -1;
    row = node_new(node_id(TAG_EXHIBIT, 300), RMGUI_LAYOUT_NODE_KIND_HBOX);
    row.gap = dpx(8); row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&row, (int)viewport_index, &row_index) != 0) return -1;
    for (i = 0; i < 9; ++i) {
        int cell_id = i == 0 ? 8 : i == 1 ? 7 : i - 2;
        rmgui_layout_node_t cell = node_new(node_id(TAG_EXHIBIT, 301u + (unsigned)i), RMGUI_LAYOUT_NODE_KIND_FIXED);
        cell.preferred_w = dpx(244); cell.preferred_h = dpx(148);
        cell.focusable = cell_id == 7;
        if (exhibit_node(&cell, (int)row_index, cell_id,
                         cell_id == 7 ? &skins.swap_node : NULL) != 0) return -1;
    }
    return 0;
}

static void label(rmgui_rect_t r, rmgui_rect_t clip, const char *text)
{
    rmgui_paint_text(&g.fb, &g.font, r, clip, r.x, r.y, text, strlen(text), body_px(), g.style.colors.text);
}

static rmgui_rect_t sample_box(rmgui_rect_t r)
{
    return (rmgui_rect_t){r.x + dpx(4), r.y + dpx(28),
                          r.w - dpx(8), dpx(28)};
}

static void paint(size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    static const char *const titles[] = {"Button normal / hover / disabled", "Missing hover: procedural", "Entry text remains", "Checkbox / radio marks remain", "Tab text / list-row / slider", "Body / card / anchored backdrop", "Tier 100 / 150 / 200 / 400", "Palette tint / untinted art", "Decoded target / part atlas"};
    rmgui_rect_t r = node->rect, clip = node->clip, box;
    rmgui_style_resolved_t rs;
    (void)index;
    if (cell == 9) {
        paint_scroll_default(rmgui_layout_scroll_state(&g.kernel, skins.scroll), clip, &g.style);
        return;
    }
    if (!node->visible || cell < 0 || cell >= 9) return;
    label(r, clip, titles[cell]);
    box = sample_box(r);
    if (cell == 0) {
        static const unsigned states[] = {0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_DISABLED};
        int i;
        for (i = 0; i < 3; ++i) {
            if (resolve(RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)states[i], &rs) == 0)
                rmgui_button_paint(&g.fb, &g.font, &rs, box, clip, i == 0 ? "Normal" : i == 1 ? "Hover" : "Disabled");
            box.y += dpx(34);
        }
    } else if (cell == 1) {
        if (resolve(RMGUI_STYLE_CLASS_DROPDOWN, 0, &rs) == 0)
            rmgui_dropdown_paint(&g.fb, &g.font, &rs, box, clip, "Normal skin");
        box.y += dpx(38);
        if (resolve(RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_STATE_HOVER, &rs) == 0)
            rmgui_dropdown_paint(&g.fb, &g.font, &rs, box, clip, "Hover procedural");
    } else if (cell == 2) {
        if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, 0, &rs) == 0) {
            static rmgui_field_t field;
            static rmgui_field_layout_t layout;
            static char text[32] = "Borrowed entry skin";
            if (rmgui_field_bind(&field, text, sizeof text - 1) == 0) {
                rmgui_field_metrics_t metrics = {&g.font, rs.font_px, rs.line_height, 1, g.scale_percent, 1};
                if (rmgui_field_layout(&field, &metrics, rmgui_paint_content_box(box,
                    rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, &rs)), &layout) == 0)
                    rmgui_field_paint(&g.fb, &g.font, &rs, box, clip, &field, &layout, RMGUI_FIELD_CARET_HIDDEN);
            }
        }
    } else if (cell == 3) {
        if (resolve(RMGUI_STYLE_CLASS_CHOICE, RMGUI_STYLE_STATE_SELECTED, &rs) == 0) {
            rmgui_choice_paint(&g.fb, &g.font, &rs, g.scale_percent, box, clip, RMGUI_CHOICE_KIND_CHECK, "Selected checkbox");
            box.y += dpx(40);
            rmgui_choice_paint(&g.fb, &g.font, &rs, g.scale_percent, box, clip, RMGUI_CHOICE_KIND_RADIO, "Selected radio");
        }
    } else if (cell == 4) {
        if (resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_SELECTED, &rs) == 0)
            rmgui_tab_paint(&g.fb, &g.font, &rs, box, clip, "Selected tab text");
        box.y += dpx(34);
        if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, 0, &rs) == 0)
            rmgui_list_row_paint(&g.fb, &g.font, &rs, box, clip, "List row target");
        box.y += dpx(34);
        if (resolve(RMGUI_STYLE_CLASS_SLIDER, 0, &rs) == 0) {
            rmgui_slider_t slider;
            if (rmgui_slider_init(&slider, 0, 100, 60) == 0)
                rmgui_slider_paint(&g.fb, &rs, box, clip, &slider, NULL, 0);
        }
    } else if (cell == 5) {
        box.h = dpx(104);
        if (resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &rs) == 0) {
            (void)SHOW(rmgui_skin_paint)(&g.fb, &rs, SHOW(RMGUI_SKIN_TARGET_BACKDROP), SHOW(RMGUI_SKIN_PART_FACE), 0, box, clip, r.x, r.y);
            box.x += dpx(12); box.y += dpx(8); box.w -= dpx(24); box.h -= dpx(16);
            (void)SHOW(rmgui_skin_paint)(&g.fb, &rs, SHOW(RMGUI_SKIN_TARGET_WINDOW), SHOW(RMGUI_SKIN_PART_BODY), 0, box, clip, r.x, r.y);
            box.x += dpx(20); box.y += dpx(20); box.w -= dpx(40); box.h -= dpx(40);
            (void)SHOW(rmgui_skin_paint)(&g.fb, &rs, RMGUI_SKIN_TARGET_WINDOW, SHOW(RMGUI_SKIN_PART_CARD), 0, box, clip, r.x, r.y);
        }
    } else if (cell == 6) {
        static const int scales[] = {100,150,200,400};
        int i;
        box.w = dpx(48); box.h = dpx(44);
        for (i = 0; i < 4; ++i) {
            if (SHOW(rmgui_style_resolve_with_skins)(&g.style, assets_binding(), RMGUI_STYLE_CLASS_BUTTON,
                0, SHEET_FONT_PX, scales[i], &rs) == 0)
                rmgui_button_paint(&g.fb, &g.font, &rs, box, clip, NULL);
            box.x += dpx(57);
        }
    } else if (cell == 7) {
        static rmgui_style_snapshot_t palette;
        palette = g.style;
        palette.colors.accent = skins.palette ? (rmgui_color_t){235,95,70,255} : (rmgui_color_t){55,155,235,255};
        if (SHOW(rmgui_style_resolve_with_skins)(&palette, assets_binding(), RMGUI_STYLE_CLASS_BUTTON,
            0, SHEET_FONT_PX, g.scale_percent, &rs) == 0) {
            (void)SHOW(rmgui_skin_paint)(&g.fb, &rs, SHOW(RMGUI_SKIN_TARGET_PANEL), RMGUI_SKIN_PART_FACE, 0, box, clip, 0, 0);
            box.y += dpx(40);
            rmgui_button_paint(&g.fb, &g.font, &rs, box, clip, "Untinted artwork");
        }
    } else if (resolve(RMGUI_STYLE_CLASS_BUTTON, 0, &rs) == 0) {
        size_t i;
        for (i = 0; i < skins.set.count; ++i) {
            const rmgui_skin_t *skin = &skins.set.entries[i];
            rmgui_rect_t swatch = {box.x + (int)(i % 9) * dpx(26),
                                  box.y + (int)(i / 9) * dpx(24), dpx(22), dpx(20)};
            (void)named(SKIN_TARGET_NAMES, RMGUI_SKIN_TARGET_COUNT, skin->target);
            (void)named(SKIN_PART_NAMES, RMGUI_SKIN_PART_COUNT, skin->part);
            (void)named(SKIN_MODE_NAMES, 2, skin->mode);
            (void)named(SKIN_TINT_NAMES, 3, skin->tint_kind);
            (void)SHOW(rmgui_skin_paint)(&g.fb, &rs, (rmgui_skin_target_t)skin->target,
                (rmgui_skin_part_t)skin->part, skin->states, swatch, clip, r.x, r.y);
        }
    }
}

static int event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t result;
    (void)index;
    if (in->kind == RMGUI_INPUT_KIND_WHEEL || cell == 9) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, skins.scroll), in);
        note_result("skins-scroll", result);
        return result.consumed;
    }
    if (cell != 7) return 0;
    result = rmgui_button_input(&skins.swap, skins.swap_rect, in);
    note_result("skins-palette", result);
    if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) skins.palette ^= 1;
    return result.consumed;
}

static int hotspots(void)
{
    skins.swap_rect = sample_box(node_rect(skins.swap_node));
    (void)snprintf(skins.swap_label, sizeof skins.swap_label,
        "palette=%d bound=%d entries=%lu", skins.palette,
        assets_binding() != NULL, (unsigned long)g.assets.set.count);
    return push_hotspot("skins-palette", skins.swap_label, g.page, skins.swap_rect);
}

static void leave(void)
{
    if (!skins.live) return;
    assets_unbind();
    if (g.assets.set.entries == skins.set.entries) g.assets.set = skins.previous;
    rmgui_fb_free(&skins.sheet);
    memset(&skins, 0, sizeof skins);
}

const page_hooks_t SKINS_PAGE = {build, paint, event, hotspots, leave, NULL, NULL, NULL};
