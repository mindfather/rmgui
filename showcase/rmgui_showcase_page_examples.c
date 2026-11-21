#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

enum { EXAMPLE_NEXT, EXAMPLE_ACCENT, EXAMPLE_BACKGROUND, EXAMPLE_RESET,
       EXAMPLE_ACTION_COUNT, EXAMPLE_VIEWPORT, EXAMPLE_DATA };
static const char *const action_hotspots[EXAMPLE_ACTION_COUNT] = {
    "examples-next-scheme", "examples-edit-accent", "examples-edit-background", "examples-reset-copy"
};
static struct {
    rmgui_style_palette_t palette;
    rmgui_style_palette_refs_t refs;
    rmgui_style_snapshot_t snapshot;
    rmgui_button_view_t buttons[EXAMPLE_ACTION_COUNT];
    size_t actions[EXAMPLE_ACTION_COUNT], viewport, data;
    uint32_t scroll;
    rmgui_style_scheme_t scheme;
    int ready;
} examples = {.buttons = {
    [EXAMPLE_NEXT] = {.label = "Next scheme"},
    [EXAMPLE_ACCENT] = {.label = "Accent +32"},
    [EXAMPLE_BACKGROUND] = {.label = "Background +16"},
    [EXAMPLE_RESET] = {.label = "Reset copy"}
}};

static int apply_copy(void)
{
    return SHOW(rmgui_style_palette_apply)(&examples.snapshot, &examples.palette, &examples.refs);
}

static int load_scheme(rmgui_style_scheme_t scheme)
{
    if (SHOW(rmgui_style_palette_builtin)(scheme, &examples.palette) != 0)
        return -1;
    examples.scheme = scheme;
    return apply_copy();
}

static int build_examples(int parent)
{
    if (!examples.ready) {
        examples.snapshot = *rmgui_style_builtin();
        for (size_t i = 0; i < RMGUI_STYLE_ROLE_COUNT; ++i)
            examples.refs.roles[i].kind = SHOW(RMGUI_STYLE_PALETTE_ROLE);
        if (load_scheme(RMGUI_STYLE_SCHEME_DEFAULT) != 0) return -1;
        examples.ready = 1;
    }
    if (add_paragraph(parent, "Built-in schemes are ordinary palette data. Edit this caller-owned copy; "
            "the library's examples and the surrounding sheet remain unchanged.", -1, 0, 0, 0) != 0)
        return -1;
    size_t row;
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, 32), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node.gap = dpx(8);
    node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&node, parent, &row) != 0) return -1;
    for (int i = 0; i < EXAMPLE_ACTION_COUNT; ++i) {
        node = node_new(node_id(TAG_EXHIBIT, (unsigned)i), RMGUI_LAYOUT_NODE_KIND_BUTTON);
        node.text = examples.buttons[i].label;
        node.font_px = body_px();
        node.preferred_w = dpx(155);
        node.preferred_h = dpx(36);
        node.pad_l = node.pad_r = dpx(8);
        node.pad_t = node.pad_b = dpx(6);
        node.focusable = 1;
        if (exhibit_node(&node, (int)row, i, &examples.actions[i]) != 0) return -1;
    }
    rmgui_scroll_t scroll = {0};
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    node = node_new(node_id(TAG_EXHIBIT, EXAMPLE_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    if (rmgui_layout_scroll_declare(&g.kernel, node.id, &scroll, &examples.scroll) != 0)
        return -1;
    node.scroll = examples.scroll;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    node.flex = 1;
    if (exhibit_node(&node, parent, EXAMPLE_VIEWPORT, &examples.viewport) != 0) return -1;
    node = node_new(node_id(TAG_EXHIBIT, EXAMPLE_DATA), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_h = dpx(400);
    node.min_w = 0;
    return exhibit_node(&node, (int)examples.viewport, EXAMPLE_DATA, &examples.data);
}

static void paint_line(rmgui_target_t *target, int prepare,
                       const rmgui_layout_snapshot_node_t *node,
                       int x, int y, const char *text, rmgui_color_t color)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
        x, y, text, strlen(text), body_px(), color);
}

static void paint_data(rmgui_target_t *target, int prepare,
                       const rmgui_layout_snapshot_node_t *node)
{
    char text[128];
    int x = node->rect.x + dpx(8), y = node->rect.y + dpx(8);
    rmgui_rect_t ground = inset(node->rect, dpx(4));
    showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(ground, node->clip),
        examples.snapshot.colors.background);
    (void)snprintf(text, sizeof text, "%s: role mask 0x%03x, syntax mask 0x%03x",
        SHOW(rmgui_style_scheme_name)(examples.scheme),
        (unsigned)examples.palette.role_mask, (unsigned)examples.palette.syntax_mask);
    paint_line(target, prepare, node, x, y, text, examples.snapshot.colors.text);
    size_t count;
    const rmgui_style_field_t *roles = rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_COLORS, &count);
    int column_width = (node->rect.w - dpx(16)) / 2;
    for (size_t i = 0; i < count; ++i) {
        rmgui_color_t color = rmgui_style_field_color(&examples.snapshot, &roles[i]);
        int left = x + (int)(i / 6) * column_width;
        int top = y + dpx(32 + (int)(i % 6) * 28);
        rmgui_rect_t swatch = {left, top + dpx(3), dpx(16), dpx(16)};
        showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(swatch, node->clip), color);
        (void)snprintf(text, sizeof text, "%s #%02x%02x%02x", rmgui_style_field_name(&roles[i]),
            (unsigned)color.r, (unsigned)color.g, (unsigned)color.b);
        paint_line(target, prepare, node, left + dpx(24), top, text, examples.snapshot.colors.text);
    }
    paint_line(target, prepare, node, x, y + dpx(212),
        "Same authored syntax overlays:", examples.snapshot.colors.text);
    for (unsigned role = 0; role < RMGUI_STYLE_SYNTAX_COUNT; ++role) {
        rmgui_color_t color;
        if (SHOW(rmgui_style_palette_syntax)(&examples.palette, (rmgui_style_syntax_t)role, &color) != 0)
            return;
        paint_line(target, prepare, node, x + (int)(role % 3) * (column_width * 2 / 3),
            y + dpx(240 + (int)(role / 3) * 28),
            name_tail(name_of(STYLE_SYNTAX_NAMES, NAMES_COUNT(STYLE_SYNTAX_NAMES), (int)role),
                sizeof "RMGUI_STYLE_SYNTAX_" - 1), color);
    }
    rmgui_rect_t accent = {x, y + dpx(336), node->rect.w - dpx(24), dpx(32)};
    showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(accent, node->clip),
        examples.snapshot.colors.accent);
    paint_line(target, prepare, node, x, y + dpx(376),
        "palette_builtin -> edit copy -> palette_apply", examples.snapshot.colors.text);
}

static void paint_examples(rmgui_target_t *target, int prepare, size_t index,
                           const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (cell >= 0 && cell < EXAMPLE_ACTION_COUNT) {
        const rmgui_ui_t ui = {
            .target = target, .font = &g.font, .clip = show_scope_clip(target, node->clip),
            .theme = &g.style, .font_px = SHEET_FONT_PX, .scale_percent = g.scale_percent,
            .skins = g.assets.bound ? &g.assets.binding : NULL
        };
        if (prepare || target->kind == RMGUI_TARGET_CPU)
            if (SHOW(rmgui_button_prepare)(&ui, &examples.buttons[cell]) != 0)
                return;
        if (!prepare)
            (void)SHOW(rmgui_button_draw)(&ui, &examples.buttons[cell],
                                          show_local_rect(target, node->rect));
    } else if (cell == EXAMPLE_VIEWPORT) {
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, examples.scroll),
            node->clip, &g.style);
    } else if (cell == EXAMPLE_DATA) {
        paint_data(target, prepare, node);
    }
}

static int examples_event(size_t index, int cell, const rmgui_input_t *input)
{
    if (cell == EXAMPLE_VIEWPORT) {
        rmgui_input_result_t result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, examples.scroll), input);
        return result.consumed;
    }
    if (cell < 0 || cell >= EXAMPLE_ACTION_COUNT) return 0;
    rmgui_input_result_t result = SHOW(rmgui_button_event)(&examples.buttons[cell], node_rect(index), input);
    if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
        int status;
        if (cell == EXAMPLE_NEXT || cell == EXAMPLE_RESET) {
            rmgui_style_scheme_t scheme = cell == EXAMPLE_NEXT
                ? (rmgui_style_scheme_t)((examples.scheme + 1) % RMGUI_STYLE_SCHEME_COUNT) : examples.scheme;
            status = load_scheme(scheme);
        } else {
            rmgui_color_t *color = cell == EXAMPLE_ACCENT
                ? &examples.palette.roles.accent : &examples.palette.roles.background;
            unsigned step = cell == EXAMPLE_ACCENT ? 32u : 16u;
            color->r = (uint8_t)(color->r + step);
            color->g = (uint8_t)(color->g + step);
            color->b = (uint8_t)(color->b + step);
            status = apply_copy();
        }
        if (status != 0) note_diagnostic("Authored palette application refused.");
        emit_value("examples-palette", "scheme=%s accent=#%02x%02x%02x background=#%02x%02x%02x rc=%d",
            rmgui_style_scheme_name(examples.scheme), (unsigned)examples.snapshot.colors.accent.r,
            (unsigned)examples.snapshot.colors.accent.g, (unsigned)examples.snapshot.colors.accent.b,
            (unsigned)examples.snapshot.colors.background.r, (unsigned)examples.snapshot.colors.background.g,
            (unsigned)examples.snapshot.colors.background.b, status);
        damage_full();
    }
    note_result(action_hotspots[cell], result);
    return result.consumed;
}

static int examples_hotspots(void)
{
    for (int i = 0; i < EXAMPLE_ACTION_COUNT; ++i)
        if (push_hotspot(action_hotspots[i], action_hotspots[i], g.page, node_rect(examples.actions[i])) != 0)
            return -1;
    return push_hotspot("examples-palette-data", "examples-palette-data", g.page, node_rect(examples.data));
}

static void leave_examples(void)
{
    for (int i = 0; i < EXAMPLE_ACTION_COUNT; ++i)
        examples.buttons[i].state = (rmgui_button_t){0};
    examples.ready = 0;
}

const page_hooks_t EXAMPLES_PAGE = {
    build_examples, paint_examples, examples_event, examples_hotspots, leave_examples, NULL, NULL, NULL
};
