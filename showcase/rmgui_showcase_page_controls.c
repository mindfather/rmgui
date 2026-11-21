#include "rmgui_showcase_internal.h"
#include <rmgui/splitter.h>
#include <rmgui/toggle.h>
#include <rmgui/spinbox.h>
#include <rmgui/tooltip.h>
#include <rmgui/toolbar.h>
#include <rmgui/menubar.h>
#include <stdio.h>
#include <string.h>

enum { MENU, TABS, BOARD, TIP, POPUP, CATCHER, STATUS, VIEWPORT, CELL_COUNT };
enum { DEFAULT_DELAY_MS = 450 };
enum { SWITCH_STYLE, SPLIT_STYLE, NUMBER_STYLE, TIP_STYLE, BAR_STYLE, STYLE_COUNT };
/* The extension registry only authors overrides for these states. */
enum {
    CONTROL_STATES = RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED |
        RMGUI_STYLE_STATE_FOCUSED | RMGUI_STYLE_STATE_DISABLED | RMGUI_STYLE_STATE_SELECTED
};
static const char *const switch_names[] = {
    "Music", "Aim assist", "Mixed party", "Disabled", "Reduced motion"
};
static const char live_tool_label[] = "Live";
static const char tip_hint[] = "Pointer or focus; press / scroll / Escape cancels";
static const char *const tool_names[] = {
    "Play", "Snap", "", "Undo", "Redo", "Save", "Export", live_tool_label
};
static const rmgui_context_menu_item_t file_menu[] = {
    {"New session", 1, 0, 0}, {"Reset panes", 2, 0, 0},
    {"Balance panes", 8, 0, 0}, {"Quit (disabled)", 3, 1, 1}
};
static const rmgui_context_menu_item_t edit_menu[] = {
    {"Toggle music", 4, 0, 0}, {"Increment coins", 5, 0, 0}
};
static const rmgui_context_menu_item_t view_menu[] = {
    {"Reduce motion", 6, 0, 0}, {"Focus last tab", 7, 0, 0}, {"Tooltip side", 9, 0, 0}
};
static rmgui_menubar_item_t menus[] = {
    {"File (Alt+F)", file_menu, 4, 120, 'f', 0},
    {"Edit (Alt+E)", edit_menu, 2, 120, 'e', 0},
    {"View (Alt+V)", view_menu, 3, 120, 'v', 0}
};
static const named_t tooltip_sides[] = {
    NAMED(RMGUI_TOOLTIP_TOP), NAMED(RMGUI_TOOLTIP_BOTTOM),
    NAMED(RMGUI_TOOLTIP_LEFT), NAMED(RMGUI_TOOLTIP_RIGHT)
};
static const rmgui_style_ext_property_t switch_properties[] = {
    {"track-width", RMGUI_STYLE_EXT_LENGTH, 2, 1000, NULL, 0},
    {"track-height", RMGUI_STYLE_EXT_LENGTH, 2, 1000, NULL, 0},
    {"knob-inset", RMGUI_STYLE_EXT_LENGTH, 0, 100, NULL, 0},
    {"label-gap", RMGUI_STYLE_EXT_LENGTH, 0, 100, NULL, 0},
    {"font-px", RMGUI_STYLE_EXT_INT, 1, 1000, NULL, 0},
    {"transition-ms", RMGUI_STYLE_EXT_INT, 0, 10000, NULL, 0},
    {"off", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"on", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"mixed", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"knob", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"border", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"text", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"focus", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0}
};
static const rmgui_style_ext_property_t split_properties[] = {
    {"line", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"background", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"focus", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0}
};
static const rmgui_style_ext_property_t number_properties[] = {
    {"button-width", RMGUI_STYLE_EXT_LENGTH, 0, 100, NULL, 0},
    {"suffix-width", RMGUI_STYLE_EXT_LENGTH, 0, 100, NULL, 0},
    {"background", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"border", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"text", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0}
};
static const rmgui_style_ext_property_t tip_properties[] = {
    {"background", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"border", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"border-width", RMGUI_STYLE_EXT_LENGTH, 0, 10, NULL, 0}
};
static const rmgui_style_ext_property_t bar_properties[] = {
    {"background", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"border", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"text", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0}
};
enum {
    CONTROL_PROPERTIES = NAMES_COUNT(switch_properties) + NAMES_COUNT(split_properties) +
        NAMES_COUNT(number_properties) + NAMES_COUNT(tip_properties) + NAMES_COUNT(bar_properties)
};
static RMGUI_LAYOUT_STORAGE(control_tree, 32, 0, 0, 0, 512, 256, 4);
static struct {
    int ready, rc, focus, reduced, captured, last_command;
    int scale_applied; /* g.scale_percent the splitters' pixel metrics were last set for */
    size_t nodes[CELL_COUNT], ids[STYLE_COUNT], hovered;
    unsigned tip_side;
    rmgui_style_ext_t ext;
    rmgui_style_ext_class_t classes[STYLE_COUNT];
    rmgui_style_ext_slot_t properties[CONTROL_PROPERTIES];
    int style_scale;
    uint64_t style_generation;
    uint8_t ext_valid[CONTROL_STATES + 1][STYLE_COUNT], bar_valid[CONTROL_STATES + 1];
    rmgui_style_ext_resolved_property_t resolved_properties[CONTROL_STATES + 1][CONTROL_PROPERTIES];
    rmgui_style_resolved_t bars[CONTROL_STATES + 1];
    uint32_t scroll;
    rmgui_layout_t pane_kernel;
    rmgui_rect_t arranged_board;
    int arranged_sizes[4];
    rmgui_splitter_t split, nested;
    rmgui_splitter_pane_t pane_config[2], nested_config[2];
    int sizes[2], work[2], nested_sizes[2], nested_work[2];
    rmgui_toggle_view_t switches[5];
    rmgui_style_ext_resolved_t switch_styles[5];
    rmgui_spinbox_t numbers[2];
    rmgui_field_layout_t fields[2];
    char number_text[2][32];
    rmgui_slider_view_t delay;
    rmgui_toolbar_t toolbar;
    rmgui_toolbar_item_t tools[8];
    rmgui_rect_t tool_rects[8];
    rmgui_context_menu_item_t tool_menu[8];
    rmgui_menubar_t menubar;
    rmgui_rect_t menu_rects[3];
    rmgui_tab_t tabs;
    rmgui_tab_strip_t strip;
    rmgui_tab_item_t tab_items[40];
    uint64_t saved[40];
    uint8_t disabled[40], closable[40];
    char tab_text[40][16];
    const char *tab_labels[40];
    rmgui_rect_t tab_rects[40], close_rects[40];
    rmgui_context_menu_item_t tab_menu[40];
    rmgui_tooltip_group_t tips;
    rmgui_tooltip_view_t tip_views[80];
    rmgui_rect_t targets[80];
    size_t target_count;
    rmgui_rect_t board, left, right, upper, lower, switches_rect[5], numbers_rect[2], delay_rect;
    rmgui_rect_t popup_rect;
    rmgui_tooltip_placement_t tip_placement;
    char status[256], tooltip_text[160];
    rmgui_a11y_record_t records[12];
} controls;

static int register_styles(void)
{
    rmgui_style_ext_value_t values[13] = {0};
    const rmgui_style_ext_property_t *properties[] = {
        switch_properties, split_properties, number_properties, tip_properties, bar_properties
    };
    const size_t counts[] = {NAMES_COUNT(switch_properties), NAMES_COUNT(split_properties),
        NAMES_COUNT(number_properties), NAMES_COUNT(tip_properties), NAMES_COUNT(bar_properties)};
    const char *const names[] = {"control-switch", "control-splitter", "control-number", "control-tooltip", "control-bar"};
    if (rmgui_style_ext_init(&controls.ext, controls.classes, STYLE_COUNT,
            controls.properties, CONTROL_PROPERTIES) != 0) return -1;
    for (size_t c = 0; c < STYLE_COUNT; ++c) {
        for (size_t p = 0; p < counts[c]; ++p) {
            values[p] = (rmgui_style_ext_value_t){.kind = properties[c][p].kind};
            const char *name = properties[c][p].name;
            if (values[p].kind == RMGUI_STYLE_EXT_COLOR) {
                values[p].kind = RMGUI_STYLE_EXT_REFERENCE;
                const char *path = !strcmp(name, "text") ? "colors.text" :
                    (!strcmp(name, "knob") ? "colors.text" :
                    (!strcmp(name, "background") || !strcmp(name, "off") ? "colors.panel" : "colors.accent"));
                values[p].reference = rmgui_style_schema_path(path);
                if (!values[p].reference) return -1;
            } else if (!strcmp(name, "track-width")) values[p].integer = 48;
            else if (!strcmp(name, "track-height")) values[p].integer = 24;
            else if (!strcmp(name, "knob-inset")) values[p].integer = 3;
            else if (!strcmp(name, "label-gap")) values[p].integer = 10;
            else if (!strcmp(name, "font-px")) values[p].integer = body_px();
            else if (!strcmp(name, "transition-ms")) values[p].integer = 220;
            else if (!strcmp(name, "button-width")) values[p].integer = 26;
            else if (!strcmp(name, "suffix-width")) values[p].integer = 48;
            else values[p].integer = 1;
        }
        if (rmgui_style_ext_register(&controls.ext, names[c], properties[c], values,
                counts[c], &controls.ids[c]) != 0) return -1;
        for (size_t p = 0; p < counts[c]; ++p) {
            if (properties[c][p].kind != RMGUI_STYLE_EXT_COLOR) continue;
            rmgui_style_ext_value_t value = {.kind = RMGUI_STYLE_EXT_REFERENCE,
                .reference = rmgui_style_schema_path("colors.hover")};
            if ((!strcmp(properties[c][p].name, "background") ||
                    !strcmp(properties[c][p].name, "off")) &&
                rmgui_style_ext_set(&controls.ext, controls.ids[c], p,
                    RMGUI_STYLE_STATE_HOVER, &value) != 0) return -1;
            value.reference = rmgui_style_schema_path("colors.text_muted");
            if (!strcmp(properties[c][p].name, "text") &&
                rmgui_style_ext_set(&controls.ext, controls.ids[c], p,
                    RMGUI_STYLE_STATE_DISABLED, &value) != 0) return -1;
            value.reference = rmgui_style_schema_path("colors.accent");
            if (!strcmp(properties[c][p].name, "background") &&
                rmgui_style_ext_set(&controls.ext, controls.ids[c], p,
                    RMGUI_STYLE_STATE_SELECTED, &value) != 0) return -1;
            value.reference = rmgui_style_schema_path("colors.pressed");
            if (!strcmp(properties[c][p].name, "background") &&
                rmgui_style_ext_set(&controls.ext, controls.ids[c], p,
                    RMGUI_STYLE_STATE_PRESSED, &value) != 0) return -1;
            value.reference = rmgui_style_schema_path("colors.focus");
            if (!strcmp(properties[c][p].name, "border") &&
                rmgui_style_ext_set(&controls.ext, controls.ids[c], p,
                    RMGUI_STYLE_STATE_FOCUSED, &value) != 0) return -1;
        }
    }
    return 0;
}
static void invalidate_styles(void)
{
    memset(controls.ext_valid, 0, sizeof controls.ext_valid);
    memset(controls.bar_valid, 0, sizeof controls.bar_valid);
}

static int sync_styles(void)
{
    if (controls.style_scale == g.scale_percent && controls.style_generation == g.style_generation)
        return 0;
    if (controls.style_scale != g.scale_percent && register_styles() != 0) return -1;
    controls.style_scale = g.scale_percent;
    controls.style_generation = g.style_generation;
    invalidate_styles();
    return 0;
}

static int ext_style(size_t which, rmgui_style_states_t states,
    rmgui_style_ext_resolved_t *out)
{
    if ((states & ~RMGUI_STYLE_STATE_ALL) != 0 || sync_styles() != 0) return -1;
    states &= CONTROL_STATES;
    const rmgui_style_ext_class_t *record = &controls.classes[which];
    *out = (rmgui_style_ext_resolved_t){
        .properties = controls.resolved_properties[states] + record->property_offset,
        .capacity = record->property_count, .count = record->property_count,
        .class_id = controls.ids[which]
    };
    if (!controls.ext_valid[states][which]) {
        if (SHOW(rmgui_style_resolve_class)(&g.style, &controls.ext, controls.ids[which],
                states, body_px(), g.scale_percent, out) != 0) return -1;
        controls.ext_valid[states][which] = 1;
    }
    return 0;
}

static int bar_style(rmgui_style_states_t states, rmgui_style_resolved_t *out)
{
    if ((states & ~RMGUI_STYLE_STATE_ALL) != 0 || sync_styles() != 0) return -1;
    unsigned key = states & CONTROL_STATES;
    rmgui_style_resolved_t *style = &controls.bars[key];
    if (!controls.bar_valid[key]) {
        rmgui_style_ext_resolved_t ext;
        if (ext_style(BAR_STYLE, key, &ext) != 0) return -1;
        memset(style, 0, sizeof *style);
        style->font_px = body_px(); style->line_height = dpx(18);
        style->padding_x = dpx(7); style->padding_y = dpx(3); style->border_width = dpx(1);
        style->item_height = dpx(18); style->min_width = dpx(170); style->separator_gap = dpx(4);
        style->background = style->item_background = rmgui_style_ext_get_name(&ext, "background")->color;
        style->border = style->item_border_focused = style->separator = rmgui_style_ext_get_name(&ext, "border")->color;
        style->text = rmgui_style_ext_get_name(&ext, "text")->color;
        controls.bar_valid[key] = 1;
    }
    *out = *style;
    out->states = states;
    return 0;
}

static void custom_tool(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_resolved_t *style, rmgui_rect_t rect, rmgui_rect_t clip, void *user)
{
    (void)user;
    rmgui_paint_box_clipped_to(target, rect, clip, style);
    rmgui_paint_text_to(target, font, rect, clip, rect.x + style->padding_x,
        rect.y + (rect.h - style->line_height) / 2, live_tool_label,
        sizeof live_tool_label - 1, style->font_px, style->text);
}

static void rich_tip(rmgui_target_t *target, rmgui_rect_t content, rmgui_rect_t clip, void *user);

static int initialize(void)
{
    invalidate_styles();
    if (sync_styles() != 0) return -1;
    if (controls.ready) return 0;
    controls.sizes[0] = 320; controls.sizes[1] = 600;
    controls.nested_sizes[0] = 150; controls.nested_sizes[1] = 150;
    for (int i = 0; i < 2; ++i) {
        controls.pane_config[i] = (rmgui_splitter_pane_t){180, INT_MAX / 4, i ? 600 : 320, 1};
        controls.nested_config[i] = (rmgui_splitter_pane_t){50, INT_MAX / 4, 150, 1};
    }
    if (SHOW(rmgui_splitter_init)(&controls.split, SHOW(RMGUI_SPLITTER_HORIZONTAL),
            controls.pane_config, controls.sizes, controls.work, 2, 2, 8, 5, 20, 10) != 0 ||
        rmgui_splitter_init(&controls.nested, SHOW(RMGUI_SPLITTER_VERTICAL),
            controls.nested_config, controls.nested_sizes, controls.nested_work, 2, 2, 8, 5, 12, 10) != 0)
        return -1;
    for (int i = 0; i < 5; ++i) {
        controls.switches[i].label = switch_names[i];
        controls.switches[i].style = &controls.switch_styles[i];
        if (SHOW(rmgui_toggle_init)(&controls.switches[i].state, i == 2 ? SHOW(RMGUI_TOGGLE_MIXED) :
            i == 0 ? SHOW(RMGUI_TOGGLE_ON) : SHOW(RMGUI_TOGGLE_OFF), i == 2,
            i == 1 ? SHOW(RMGUI_TOGGLE_LABEL_LEFT) : SHOW(RMGUI_TOGGLE_LABEL_RIGHT)) != 0) return -1;
    }
    controls.switches[3].state.states = RMGUI_STYLE_STATE_DISABLED;
    rmgui_spinbox_config_t numeric = {0, 999, 1, 10, 400, 120, 1400, 30, 0};
    if (SHOW(rmgui_spinbox_init)(&controls.numbers[0], controls.number_text[0], 31, &numeric, 42) != 0)
        return -1;
    numeric.minimum = -10000; numeric.maximum = 10000; numeric.step = 25;
    numeric.page_step = 100; numeric.decimals = 2;
    if (rmgui_spinbox_init(&controls.numbers[1], controls.number_text[1], 31, &numeric, 125) != 0)
        return -1;
    controls.numbers[0].suffix = "coins"; controls.numbers[1].suffix = "m/s";
    for (int i = 0; i < 8; ++i) {
        controls.tools[i] = (rmgui_toolbar_item_t){tool_names[i], 80, i < 2 ? 1u : 0u,
            i == 1 ? SHOW(RMGUI_TOOLBAR_TOGGLE) : i == 2 ? SHOW(RMGUI_TOOLBAR_SEPARATOR) :
            i == 7 ? SHOW(RMGUI_TOOLBAR_CUSTOM) : SHOW(RMGUI_TOOLBAR_BUTTON), 0, 0,
            i == 7 ? custom_tool : NULL, NULL};
        if (i == 2) controls.tools[i].extent = 12;
    }
    if (SHOW(rmgui_toolbar_init)(&controls.toolbar, controls.tools, 8, controls.tool_rects,
            controls.tool_menu, 8, 0) != 0 ||
        SHOW(rmgui_menubar_init)(&controls.menubar, menus, 3, controls.menu_rects, 3) != 0 ||
        SHOW(rmgui_slider_view_init)(&controls.delay, 0, 1000, DEFAULT_DELAY_MS) != 0 ||
        SHOW(rmgui_tooltip_group_init)(&controls.tips, DEFAULT_DELAY_MS, 120, 600) != 0) return -1;
    for (size_t i = 0; i < NAMES_COUNT(controls.tip_views); ++i) {
        controls.tip_views[i].group = &controls.tips;
        controls.tip_views[i].content = rich_tip;
    }
    for (size_t i = 0; i < 40; ++i) {
        controls.tab_items[i] = (rmgui_tab_item_t){1000 + i, 2000 + i, 0};
        (void)snprintf(controls.tab_text[i], sizeof controls.tab_text[i], "Quest %02u", (unsigned)i + 1);
        controls.tab_labels[i] = controls.tab_text[i]; controls.closable[i] = 1;
    }
    if (rmgui_tab_init(&controls.tabs, controls.tab_items, 40, controls.saved,
            controls.disabled, 40, 0) != 0 ||
        SHOW(rmgui_tab_strip_init)(&controls.strip, &controls.tabs, controls.tab_labels,
            controls.closable, controls.tab_rects, controls.close_rects, controls.tab_menu,
            40, dpx(116), dpx(24)) != 0) return -1;
    controls.focus = 0; controls.hovered = SIZE_MAX; controls.ready = 1;
    controls.tip_side = 1;
    return 0;
}
static int add_target(rmgui_rect_t rect, const char *name)
{
    if (rect.w <= 0 || rect.h <= 0) return 0;
    if (controls.target_count == NAMES_COUNT(controls.tip_views)) return -1;
    controls.targets[controls.target_count] = rect;
    controls.tip_views[controls.target_count++].user = (void *)name;
    return 0;
}
static int arrange_control_tree(void)
{
    static rmgui_layout_node_t root, panes[2], nested, nested_panes[2], node;
    size_t root_index, pane_indices[2], toolbar_index, nested_index;
    int current[4] = {controls.sizes[0], controls.sizes[1],
        controls.nested_sizes[0], controls.nested_sizes[1]};
    if (memcmp(&controls.arranged_board, &controls.board, sizeof controls.board) == 0 &&
        memcmp(current, controls.arranged_sizes, sizeof current) == 0) return 0;
    memset(&root, 0, sizeof root); memset(panes, 0, sizeof panes);
    root.id = 1; panes[0].id = 2; panes[1].id = 3;
    panes[0].kind = RMGUI_LAYOUT_NODE_KIND_FIXED;
    panes[1].kind = RMGUI_LAYOUT_NODE_KIND_VBOX;
    if (rmgui_layout_init(&controls.pane_kernel, &control_tree.storage) != 0 ||
        SHOW(rmgui_splitter_layout)(&controls.split, &root, panes, 2) != 0 ||
        rmgui_layout_add_root(&controls.pane_kernel, &root, &root_index) != 0) return -1;
    for (size_t i = 0; i < 2; ++i)
        if (rmgui_layout_add_child(&controls.pane_kernel, root_index, &panes[i], &pane_indices[i]) != 0)
            return -1;
    if (controls.right.w > dpx(16)) {
        node = (rmgui_layout_node_t){.id = 4, .kind = RMGUI_LAYOUT_NODE_KIND_FIXED,
            .preferred_h = dpx(24)};
        if (rmgui_layout_add_child(&controls.pane_kernel, pane_indices[1], &node, NULL) != 0) return -1;
        node = (rmgui_layout_node_t){.id = 5, .kind = RMGUI_LAYOUT_NODE_KIND_HBOX,
            .preferred_h = dpx(30), .mar_l = dpx(8), .mar_r = dpx(8)};
        if (rmgui_layout_add_child(&controls.pane_kernel, pane_indices[1], &node, &toolbar_index) != 0) return -1;
        for (size_t i = 0; i < controls.toolbar.visible; ++i) {
            if (SHOW(rmgui_toolbar_node)(&controls.toolbar, i, 10 + i, &node) != 0 ||
                rmgui_layout_add_child(&controls.pane_kernel, toolbar_index, &node, NULL) != 0) return -1;
        }
        node = (rmgui_layout_node_t){.id = 6, .kind = RMGUI_LAYOUT_NODE_KIND_FIXED, .preferred_h = dpx(8)};
        if (rmgui_layout_add_child(&controls.pane_kernel, pane_indices[1], &node, NULL) != 0) return -1;
        memset(&nested, 0, sizeof nested); memset(nested_panes, 0, sizeof nested_panes);
        nested.id = 7; nested_panes[0].id = 8; nested_panes[1].id = 9;
        nested_panes[0].kind = nested_panes[1].kind = RMGUI_LAYOUT_NODE_KIND_FIXED;
        if (rmgui_splitter_layout(&controls.nested, &nested, nested_panes, 2) != 0 ||
            rmgui_layout_add_child(&controls.pane_kernel, pane_indices[1], &nested, &nested_index) != 0) return -1;
        for (size_t i = 0; i < 2; ++i)
            if (rmgui_layout_add_child(&controls.pane_kernel, nested_index, &nested_panes[i], NULL) != 0) return -1;
    }
    if (rmgui_layout_arrange(&controls.pane_kernel, root_index, controls.board) != 0) return -1;
    const rmgui_layout_snapshot_node_t *left = rmgui_layout_snapshot_node(&controls.pane_kernel, pane_indices[0]);
    const rmgui_layout_snapshot_node_t *right = rmgui_layout_snapshot_node(&controls.pane_kernel, pane_indices[1]);
    if (!left || !right) return -1;
    controls.left = left->rect; controls.right = right->rect;
    controls.arranged_board = controls.board;
    memcpy(controls.arranged_sizes, current, sizeof current);
    return 0;
}
/* The splitters' gutter, grab slop, snap, step and pane limits are device
 * pixels: rescale them, and the live pane sizes with them, when the UI scale
 * changes, so the dividers and their hit regions stay the same logical size. */
static void sync_splitter_scale(void)
{
    int old = controls.scale_applied ? controls.scale_applied : 100;
    if (old == g.scale_percent) return;
    for (int i = 0; i < 2; ++i) {
        controls.pane_config[i].minimum = dpx(180);
        controls.pane_config[i].preferred = dpx(i ? 600 : 320);
        controls.nested_config[i].minimum = dpx(50);
        controls.nested_config[i].preferred = dpx(150);
        controls.sizes[i] = (int)((int64_t)controls.sizes[i] * g.scale_percent / old);
        controls.nested_sizes[i] = (int)((int64_t)controls.nested_sizes[i] * g.scale_percent / old);
    }
    controls.split.gutter = dpx(2); controls.split.hit_slop = dpx(8);
    controls.split.snap = dpx(5); controls.split.step = dpx(20);
    controls.nested.gutter = dpx(2); controls.nested.hit_slop = dpx(8);
    controls.nested.snap = dpx(5); controls.nested.step = dpx(12);
    controls.scale_applied = g.scale_percent;
}
static int geometry(void)
{
    sync_splitter_scale();
    rmgui_rect_t board = node_rect(controls.nodes[BOARD]);
    if (board.w <= 0 || board.h <= 0) return -1;
    controls.board = board;
    if (controls.sizes[0] + controls.sizes[1] + controls.split.gutter != board.w &&
        SHOW(rmgui_splitter_resize)(&controls.split, board.w) != 0) return -1;
    controls.left = SHOW(rmgui_splitter_pane_rect)(&controls.split, board, 0);
    controls.right = rmgui_splitter_pane_rect(&controls.split, board, 1);
    rmgui_rect_t nested = controls.right;
    nested.y += dpx(62); nested.h -= dpx(62);
    if (nested.h < dpx(100)) return -1;
    if (controls.nested_sizes[0] + controls.nested_sizes[1] + controls.nested.gutter != nested.h &&
        rmgui_splitter_resize(&controls.nested, nested.h) != 0) return -1;
    controls.upper = rmgui_splitter_pane_rect(&controls.nested, nested, 0);
    controls.lower = rmgui_splitter_pane_rect(&controls.nested, nested, 1);
    for (int i = 0; i < 5; ++i)
        controls.switches_rect[i] = (rmgui_rect_t){board.x + dpx(12), board.y + dpx(32 + 36 * i),
            controls.left.w - dpx(24), dpx(30)};
    for (int i = 0; i < 2; ++i)
        controls.numbers_rect[i] = (rmgui_rect_t){board.x + dpx(12), board.y + dpx(248 + 50 * i),
            controls.left.w - dpx(24), dpx(32)};
    controls.delay_rect = (rmgui_rect_t){board.x + dpx(12), board.y + dpx(362),
        controls.left.w - dpx(24), dpx(28)};
    for (int i = 0; i < 8; ++i) controls.tools[i].extent = dpx(i == 2 ? 12 : 80);
    for (int i = 0; i < 3; ++i) menus[i].width = dpx(120);
    controls.strip.tab_width = dpx(116); controls.strip.button_width = dpx(24);
    rmgui_rect_t tool_rect = {controls.right.x + dpx(8), board.y + dpx(24),
        controls.right.w - dpx(16), dpx(30)};
    if (tool_rect.w > 0 &&
        memcmp(&tool_rect, &controls.toolbar.rect, sizeof tool_rect) != 0 &&
        SHOW(rmgui_toolbar_layout)(&controls.toolbar, tool_rect, dpx(26)) != 0) return -1;
    rmgui_rect_t tab_rect = node_rect(controls.nodes[TABS]);
    if (SHOW(rmgui_menubar_layout)(&controls.menubar, node_rect(controls.nodes[MENU])) != 0 ||
        (memcmp(&tab_rect, &controls.strip.bounds, sizeof tab_rect) != 0 &&
            SHOW(rmgui_tab_strip_layout)(&controls.strip, tab_rect) != 0)) return -1;
    if (arrange_control_tree() != 0) return -1;
    controls.target_count = 0;
    for (int i = 0; i < 5; ++i)
        if (add_target(controls.switches_rect[i], controls.switches[i].label) != 0) return -1;
    for (int i = 0; i < 2; ++i) if (add_target(controls.numbers_rect[i], i ? "Fixed-point speed: type, Enter commits; Escape reverts" : "Integer coins: hold steppers to accelerate") != 0) return -1;
    if (add_target(controls.delay_rect, "Tooltip delay in milliseconds") != 0) return -1;
    for (size_t i = 0; i < controls.toolbar.visible; ++i)
        if (add_target(controls.tool_rects[i], tool_names[i]) != 0) return -1;
    if (add_target(controls.toolbar.chevron, "Toolbar overflow commands") != 0) return -1;
    for (size_t i = 0; i < 3; ++i) if (add_target(controls.menu_rects[i], menus[i].label) != 0) return -1;
    for (size_t i = 0; i < controls.tabs.visible_count; ++i)
        if (add_target(controls.tab_rects[i], controls.tab_labels[controls.tabs.first_visible + i]) != 0) return -1;
    if (add_target(controls.strip.previous, "Scroll tabs left") != 0 ||
        add_target(controls.strip.next, "Scroll tabs right") != 0 ||
        add_target(controls.strip.list, "All quest tabs") != 0 ||
        add_target(rmgui_splitter_divider_rect(&controls.split, board, 0, 1), "Drag divider; double click resets; arrows resize; Home/End collapse") != 0 ||
        add_target(rmgui_splitter_divider_rect(&controls.nested, nested, 0, 1), "Nested vertical divider") != 0) return -1;
    return 0;
}

static rmgui_context_menu_t *active_menu(void)
{
    if (controls.menubar.open != SIZE_MAX) return &controls.menubar.popup;
    if (controls.toolbar.open) return &controls.toolbar.overflow;
    if (controls.strip.menu_open) return &controls.strip.menu;
    return NULL;
}
static rmgui_rect_t popup_anchor(void)
{
    if (controls.menubar.open != SIZE_MAX) return controls.menu_rects[controls.menubar.open];
    if (controls.toolbar.open) return controls.toolbar.chevron;
    return controls.strip.list;
}
static int add_overlay(int cell, rmgui_layout_overlay_mode_t mode,
    rmgui_rect_t rect, int stretch)
{
    rmgui_layout_node_t node = {0};
    rmgui_layout_overlay_t overlay = {0};
    uint32_t handle;
    node_init(&node, node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    overlay.mode = mode; overlay.placement = RMGUI_LAYOUT_PLACE_AT_POINTER;
    overlay.pointer_x = rect.x; overlay.pointer_y = rect.y;
    if (rmgui_layout_overlay_declare(&g.kernel, &overlay, &handle) != 0) return -1;
    node.overlay = handle; node.preferred_w = rect.w; node.preferred_h = rect.h;
    if (stretch) {
        node.align_h = node.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
        node.preferred_w = node.preferred_h = 0;
    }
    node.focusable = cell == POPUP;
    return exhibit_node(&node, (int)g.root, cell, &controls.nodes[cell]);
}
static int build_controls(int parent)
{
    rmgui_layout_node_t node;
    if (initialize() != 0 ||
        add_paragraph(parent, "Controls: drag the dividers; hover for help; type numbers; close and reorder 40 quest tabs.",
            -1, 1, 0, 0) != 0) return -1;
    rmgui_scroll_t scroll = {0};
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    node_init(&node, node_id(TAG_EXHIBIT, VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    if (rmgui_layout_scroll_declare(&g.kernel, node.id, &scroll, &controls.scroll) != 0) return -1;
    node.scroll = controls.scroll; node.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    node.flex = 1; node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&node, parent, VIEWPORT, &controls.nodes[VIEWPORT]) != 0) return -1;
    size_t body;
    node_init(&node, node_id(TAG_EXHIBIT, 100), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.gap = dpx(6); node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&node, (int)controls.nodes[VIEWPORT], &body) != 0) return -1;
    parent = (int)body;
    const int cells[] = {MENU, TABS, BOARD, STATUS};
    const int heights[] = {32, 34, 416, 54};
    for (size_t i = 0; i < 4; ++i) {
        node_init(&node, node_id(TAG_EXHIBIT, (unsigned)cells[i]), RMGUI_LAYOUT_NODE_KIND_FIXED);
        node.preferred_h = dpx(heights[i]);
        node.focusable = cells[i] != STATUS;
        if (exhibit_node(&node, parent, cells[i], &controls.nodes[cells[i]]) != 0) return -1;
    }
    rmgui_context_menu_t *menu = active_menu();
    if (menu) {
        rmgui_style_resolved_t style;
        if (bar_style(0, &style) != 0) return -1;
        style.font_px = dpx(12); style.line_height = dpx(15); style.item_height = dpx(16);
        rmgui_size_t size = rmgui_context_menu_measure(menu, &style);
        rmgui_rect_t anchor = popup_anchor();
        if (add_overlay(CATCHER, RMGUI_LAYOUT_OVERLAY_MODE_POPUP, (rmgui_rect_t){0}, 1) != 0 ||
            add_overlay(POPUP, RMGUI_LAYOUT_OVERLAY_MODE_POPUP,
                (rmgui_rect_t){anchor.x, anchor.y + anchor.h, size.w, size.h}, 0) != 0) return -1;
        g.focus_id = node_id(TAG_EXHIBIT, POPUP);
    } else if (controls.tips.visible && controls.hovered < controls.target_count) {
        rmgui_tooltip_placement_t placement;
        if (SHOW(rmgui_tooltip_place)(controls.targets[controls.hovered],
                (rmgui_rect_t){0, 0, g.fb.width, g.fb.height},
                (rmgui_size_t){dpx(320), dpx(68)},
                (rmgui_tooltip_side_t)tooltip_sides[controls.tip_side].value,
                dpx(6), dpx(5), dpx(8), &placement) != 0) return -1;
        controls.tip_placement = placement;
        if (add_overlay(TIP, RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP, placement.rect, 0) != 0) return -1;
        const rmgui_tooltip_view_t *tip = &controls.tip_views[controls.hovered];
        if (SHOW(rmgui_a11y_from_tooltip)(tip->group, &tip->state,
                tip->user, &controls.records[11]) != 0 ||
            rmgui_layout_set_a11y(&g.kernel, controls.nodes[TIP], &controls.records[11]) != 0) return -1;
    }
    return 0;
}
static int number_layout(int i, rmgui_style_ext_resolved_t *ext,
    rmgui_style_resolved_t *field)
{
    rmgui_field_metrics_t metrics = {.font = &g.font, .font_px = body_px(),
        .line_height = dpx(20), .min_rows = 1, .scale_percent = g.scale_percent, .style = &g.style};
    if (ext_style(NUMBER_STYLE, controls.numbers[i].field.states, ext) != 0 ||
        resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, controls.numbers[i].field.states, field) != 0) return -1;
    return SHOW(rmgui_spinbox_layout)(&controls.numbers[i], field, ext, &metrics,
        controls.numbers_rect[i], &controls.fields[i]);
}
static void apply_tab_event(rmgui_tab_event_t event)
{
    size_t n = controls.tabs.count, selected = controls.tabs.selected;
    if (event.kind == SHOW(RMGUI_TAB_EVENT_CLOSE) && n > 1) {
        size_t i = event.from;
        memmove(controls.tab_items + i, controls.tab_items + i + 1, (n - i - 1) * sizeof *controls.tab_items);
        memmove(controls.tab_labels + i, controls.tab_labels + i + 1, (n - i - 1) * sizeof *controls.tab_labels);
        if (selected > i || selected == n - 1) --selected;
        --n;
    } else if (event.kind == SHOW(RMGUI_TAB_EVENT_REORDER)) {
        size_t from = event.from, to = event.insertion;
        if (to > from) --to;
        rmgui_tab_item_t identity = controls.tab_items[from];
        const char *label = controls.tab_labels[from];
        if (to < from) {
            memmove(controls.tab_items + to + 1, controls.tab_items + to, (from - to) * sizeof identity);
            memmove(controls.tab_labels + to + 1, controls.tab_labels + to, (from - to) * sizeof label);
        } else {
            memmove(controls.tab_items + from, controls.tab_items + from + 1, (to - from) * sizeof identity);
            memmove(controls.tab_labels + from, controls.tab_labels + from + 1, (to - from) * sizeof label);
        }
        controls.tab_items[to] = identity; controls.tab_labels[to] = label;
        if (selected == from) selected = to;
        else if (from < selected && selected <= to) --selected;
        else if (to <= selected && selected < from) ++selected;
    } else return;
    controls.closable[0] = (uint8_t)(n > 1);
    controls.rc = rmgui_tab_init(&controls.tabs, controls.tab_items, n, controls.saved,
        controls.disabled, 40, selected);
    if (!controls.rc) controls.rc = rmgui_tab_strip_init(&controls.strip, &controls.tabs,
        controls.tab_labels, controls.closable, controls.tab_rects, controls.close_rects,
        controls.tab_menu, 40, dpx(116), dpx(24));
}
static void command(int value)
{
    controls.last_command = value;
    if (value == 1 || value == 2) {
        controls.rc = SHOW(rmgui_splitter_reset)(&controls.split, controls.board.w);
        if (!controls.rc) controls.rc = rmgui_splitter_reset(&controls.nested,
            controls.right.h - dpx(62));
        if (!controls.rc && value == 1) controls.rc = SHOW(rmgui_spinbox_set)(&controls.numbers[0], 42);
        if (!controls.rc && value == 1) controls.rc = rmgui_spinbox_set(&controls.numbers[1], 125);
        if (!controls.rc && value == 1 &&
            SHOW(rmgui_slider_view_set_value)(&controls.delay, DEFAULT_DELAY_MS))
            controls.tips.delay_ms = DEFAULT_DELAY_MS;
    } else if (value == 4) {
        controls.rc = SHOW(rmgui_toggle_set)(&controls.switches[0].state,
            controls.switches[0].state.value == RMGUI_TOGGLE_ON ? RMGUI_TOGGLE_OFF : RMGUI_TOGGLE_ON,
            220, controls.reduced);
    } else if (value == 5) controls.rc = SHOW(rmgui_spinbox_action)(&controls.numbers[0], 1, 0);
    else if (value == 6) {
        controls.reduced ^= 1;
        controls.rc = rmgui_toggle_set(&controls.switches[4].state,
            controls.reduced ? RMGUI_TOGGLE_ON : RMGUI_TOGGLE_OFF, 0, 1);
    } else if (value == 7) {
        controls.rc = rmgui_tab_select(&controls.tabs, controls.tabs.count - 1, 0, RMGUI_TAB_FOCUS_KEEP, NULL);
    } else if (value == 8) {
        controls.rc = SHOW(rmgui_splitter_set)(&controls.split, 0,
            (controls.board.w - controls.split.gutter) / 2);
    } else if (value == 9) {
        controls.tip_side = (controls.tip_side + 1u) % NAMES_COUNT(tooltip_sides);
    }
}
static int contains(rmgui_rect_t r, int x, int y)
{
    return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
        (int64_t)x < (int64_t)r.x + r.w && (int64_t)y < (int64_t)r.y + r.h;
}
static int controls_event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t r = {0};
    rmgui_style_resolved_t style;
    rmgui_style_ext_resolved_t ext;
    (void)index;
    if (geometry() != 0 || bar_style(0, &style) != 0) return 0;
    style.font_px = dpx(12); style.line_height = dpx(15); style.item_height = dpx(16);
    rmgui_rect_t popup = active_menu() ? node_rect(controls.nodes[POPUP]) : (rmgui_rect_t){0};
    int old_popup = active_menu() != NULL, old_tip = controls.tips.visible;
    for (size_t i = 0; i < controls.target_count; ++i) {
        rmgui_tooltip_view_t *tip = &controls.tip_views[i];
        rmgui_input_t tooltip_input = *in;
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN) {
            size_t focused = cell == BOARD && controls.focus < 8 ? (size_t)controls.focus : SIZE_MAX;
            tooltip_input.kind = i == focused ? RMGUI_INPUT_KIND_FOCUS_IN : RMGUI_INPUT_KIND_FOCUS_OUT;
        }
        (void)SHOW(rmgui_tooltip_input);
        if (SHOW(rmgui_tooltip_event)(tip, controls.targets[i], &tooltip_input) < 0)
            controls.rc = -1;
        if (SHOW(rmgui_tooltip_visible)(tip->group, &tip->state) ||
            tip->group->active == &tip->state) controls.hovered = i;
    }
    if (cell == VIEWPORT) {
        r = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, controls.scroll), in);
        note_result("controls-scroll", r);
        return r.consumed;
    }
    if ((in->kind == RMGUI_INPUT_KIND_FOCUS_OUT || in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE) &&
        active_menu() && cell != POPUP)
        return 0;
    if (cell == MENU || controls.menubar.open != SIZE_MAX ||
        (in->kind == RMGUI_INPUT_KIND_KEY && (in->u.key.mods & RMGUI_INPUT_MOD_ALT))) {
        r = SHOW(rmgui_menubar_input)(&controls.menubar, &style, popup, in);
        if (r.kind == RMGUI_INPUT_RESULT_OPEN && controls.menubar.open != SIZE_MAX)
            (void)SHOW(rmgui_menubar_open);
        if (r.kind == RMGUI_INPUT_RESULT_ACTION) command(r.value);
    } else if (cell == TABS || controls.strip.menu_open) {
        rmgui_tab_event_t event;
        controls.rc = SHOW(rmgui_tab_strip_input)(&controls.strip, popup, &style, in, &r, &event);
        if (!controls.rc && r.consumed &&
            (in->kind == RMGUI_INPUT_KIND_WHEEL ||
                (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS &&
                    (contains(controls.strip.previous, in->u.pointer.x, in->u.pointer.y) ||
                        contains(controls.strip.next, in->u.pointer.x, in->u.pointer.y)))))
            (void)SHOW(rmgui_tab_strip_scroll);
        if (!controls.rc && event.kind != SHOW(RMGUI_TAB_EVENT_NONE)) apply_tab_event(event);
    } else if (controls.toolbar.open) {
        r = SHOW(rmgui_toolbar_input)(&controls.toolbar, popup, &style, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTION) controls.last_command = 100 + r.value;
    } else if (cell == BOARD || cell == CATCHER || cell == POPUP) {
        if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
            int x = in->u.pointer.x, y = in->u.pointer.y;
            for (int i = 0; i < 5; ++i) if (contains(controls.switches_rect[i], x, y)) controls.focus = i;
            for (int i = 0; i < 2; ++i) if (contains(controls.numbers_rect[i], x, y)) controls.focus = 5 + i;
            if (contains(controls.delay_rect, x, y)) controls.focus = 7;
            if (contains(controls.toolbar.rect, x, y)) controls.focus = 8;
            if (contains(rmgui_splitter_divider_rect(&controls.split, controls.board, 0, 1), x, y))
                controls.focus = 9;
            rmgui_rect_t nested = controls.right; nested.y += dpx(62); nested.h -= dpx(62);
            if (contains(rmgui_splitter_divider_rect(&controls.nested, nested, 0, 1), x, y))
                controls.focus = 10;
        }
        int focus = controls.focus;
        if (focus < 5) {
            rmgui_toggle_view_t *toggle = &controls.switches[focus];
            if (ext_style(SWITCH_STYLE, toggle->state.states, &controls.switch_styles[focus]) == 0) {
                (void)SHOW(rmgui_toggle_input);
                r = SHOW(rmgui_toggle_event)(toggle, controls.switches_rect[focus], in, controls.reduced);
                controls.reduced = controls.switches[4].state.value == RMGUI_TOGGLE_ON;
            } else controls.rc = -1;
        } else if (focus < 7) {
            rmgui_style_resolved_t field;
            int i = focus - 5;
            if (number_layout(i, &ext, &field) == 0)
            {
                if (in->kind == RMGUI_INPUT_KIND_KEY && in->u.key.key == RMGUI_INPUT_KEY_ENTER)
                    (void)SHOW(rmgui_spinbox_commit);
                if (in->kind == RMGUI_INPUT_KIND_KEY && in->u.key.key == RMGUI_INPUT_KEY_ESCAPE)
                    (void)SHOW(rmgui_spinbox_revert);
                r = SHOW(rmgui_spinbox_input)(&controls.numbers[i], &controls.fields[i],
                    controls.numbers_rect[i], &ext, in);
            }
        } else if (focus == 7) {
            const rmgui_ui_t ui = {.theme = &g.style, .scale_percent = g.scale_percent};
            r = SHOW(rmgui_slider_event)(&ui, &controls.delay, controls.delay_rect, in);
            controls.tips.delay_ms = (uint32_t)controls.delay.state.value;
        } else if (focus == 8) {
            r = rmgui_toolbar_input(&controls.toolbar, popup, &style, in);
            if (r.kind == RMGUI_INPUT_RESULT_ACTION) controls.last_command = 100 + r.value;
        } else {
            rmgui_rect_t nested = controls.right; nested.y += dpx(62); nested.h -= dpx(62);
            r = SHOW(rmgui_splitter_input)(focus == 9 ? &controls.split : &controls.nested,
                focus == 9 ? controls.board : nested, in);
        }
    }
    if (!r.consumed && in->kind == RMGUI_INPUT_KIND_WHEEL)
        r = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, controls.scroll), in);
    if (old_popup != (active_menu() != NULL) || old_tip != controls.tips.visible ||
        r.kind == RMGUI_INPUT_RESULT_OPEN || r.kind == RMGUI_INPUT_RESULT_CANCEL)
        g.structure_dirty = 1;
    note_result("controls", r);
    return r.consumed;
}

static void label(rmgui_target_t *target, int prepare, rmgui_rect_t rect,
    rmgui_rect_t clip, int row, const char *text)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, rect, clip,
        rect.x + dpx(10), rect.y + dpx(6 + row * 22), text, strlen(text),
        body_px(), g.style.colors.text);
}
static int prepare_text(rmgui_target_t *target, const char *text, int px)
{
    return rmgui_font_prepare_to(&g.font, target, text, strlen(text), px);
}
static rmgui_ui_t control_ui(rmgui_target_t *target, rmgui_rect_t clip)
{
    return (rmgui_ui_t){.target = target, .font = &g.font, .clip = show_scope_clip(target, clip),
        .theme = &g.style, .font_px = SHEET_FONT_PX, .scale_percent = g.scale_percent,
        .skins = g.assets.bound ? &g.assets.binding : NULL};
}

static void rich_tip(rmgui_target_t *target, rmgui_rect_t content,
    rmgui_rect_t clip, void *user)
{
    const char *text = user;
    rmgui_paint_text_to(target, &g.font, content, clip, content.x, content.y,
        text, strlen(text), body_px(), g.style.colors.text);
    rmgui_paint_text_to(target, &g.font, content, clip, content.x, content.y + dpx(24),
        tip_hint, sizeof tip_hint - 1, dpx(12), g.style.colors.text_muted);
}
static void paint_menu(rmgui_target_t *target, int prepare,
    const rmgui_layout_snapshot_node_t *node)
{
    static rmgui_style_resolved_t styles[40];
    rmgui_style_resolved_t style;
    rmgui_context_menu_t *menu = active_menu();
    if (!menu || bar_style(0, &style) != 0) return;
    style.font_px = dpx(12); style.line_height = dpx(15); style.item_height = dpx(16);
    for (size_t i = 0; i < menu->count; ++i) {
        if (prepare) {
            if (prepare_text(target, menu->items[i].label, style.font_px) != 0) return;
        } else {
            if (bar_style(rmgui_context_menu_states(menu, i), &styles[i]) != 0) return;
            styles[i].font_px = style.font_px; styles[i].line_height = style.line_height;
            styles[i].item_height = style.item_height;
        }
    }
    if (!prepare) {
        (void)SHOW(rmgui_context_menu_paint);
        SHOW(rmgui_context_menu_paint_to)(target, &g.font, menu, &style, styles,
            show_local_rect(target, node->rect), show_scope_clip(target, node->clip));
    }
}
static void paint_toolbar(rmgui_target_t *target, int prepare, rmgui_rect_t clip)
{
    static rmgui_style_resolved_t styles[8];
    static rmgui_rect_t local_rects[8];
    rmgui_style_resolved_t style;
    const rmgui_ui_t ui = control_ui(target, clip);
    const rmgui_toolbar_styles_t presentation = {styles, &style};
    if (bar_style(0, &style) != 0) return;
    const rmgui_toolbar_t *toolbar = &controls.toolbar;
    int translate = !prepare && target->kind == RMGUI_TARGET_RECORD;
    for (size_t i = 0; i < controls.toolbar.visible; ++i) {
        rmgui_style_states_t state = controls.tools[i].checked ? RMGUI_STYLE_STATE_SELECTED : 0;
        if (controls.toolbar.focus == i && controls.focus == 8) state |= RMGUI_STYLE_STATE_FOCUSED;
        if (controls.toolbar.pressed == i) state |= RMGUI_STYLE_STATE_PRESSED;
        if (bar_style(state, &styles[i]) != 0) return;
        if (translate) local_rects[i] = show_local_rect(target, controls.tool_rects[i]);
    }
    if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
            SHOW(rmgui_toolbar_prepare)(&ui, toolbar, &presentation) != 0) {
        controls.rc = -1;
        return;
    }
    if (prepare) {
        for (size_t i = 0; i < toolbar->visible; ++i)
            if (toolbar->items[i].kind == RMGUI_TOOLBAR_CUSTOM &&
                prepare_text(target, toolbar->items[i].label, styles[i].font_px) != 0)
                controls.rc = -1;
        return;
    }
    rmgui_toolbar_t local;
    if (translate) {
        local = *toolbar;
        local.rects = local_rects;
        local.chevron = show_local_rect(target, local.chevron);
        toolbar = &local;
    }
    (void)SHOW(rmgui_toolbar_paint);
    (void)SHOW(rmgui_toolbar_paint_to);
    if (SHOW(rmgui_toolbar_draw)(&ui, toolbar, &presentation) != 0) controls.rc = -1;
}

static int tab_bar_style(void *context, rmgui_style_class_t class_id,
    rmgui_style_states_t states, rmgui_style_resolved_t *style)
{
    (void)context;
    (void)class_id;
    return bar_style(states, style);
}

static void paint_tabs(rmgui_target_t *target, int prepare,
    const rmgui_layout_snapshot_node_t *node)
{
    const rmgui_ui_t ui = control_ui(target, node->clip);
    const rmgui_tab_strip_t *strip = &controls.strip;
    if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
        SHOW(rmgui_tab_strip_prepare)(&ui, strip, tab_bar_style, NULL) != 0) {
        controls.rc = -1;
        return;
    }
    if (prepare) return;
    rmgui_tab_strip_t local;
    if (target->kind == RMGUI_TARGET_RECORD) {
        static rmgui_rect_t rects[40], closes[40];
        local = *strip;
        size_t first = controls.tabs.first_visible, count = controls.tabs.visible_count;
        for (size_t i = 0; i < count; ++i) {
            rects[i] = show_local_rect(target, controls.tab_rects[first + i]);
            closes[i] = show_local_rect(target, controls.close_rects[first + i]);
        }
        local.rects = rects; local.closes = closes;
        local.bounds = show_local_rect(target, local.bounds);
        local.previous = show_local_rect(target, local.previous);
        local.next = show_local_rect(target, local.next);
        local.list = show_local_rect(target, local.list);
        local.marker = show_local_rect(target, local.marker);
        strip = &local;
    }
    (void)SHOW(rmgui_tab_strip_paint);
    (void)SHOW(rmgui_tab_strip_paint_to);
    if (SHOW(rmgui_tab_strip_draw)(&ui, strip, tab_bar_style, NULL) != 0) controls.rc = -1;
}
static void paint_board(rmgui_target_t *target, int prepare,
    const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_ext_resolved_t ext;
    rmgui_rect_t clip = rmgui_rect_intersect(node->rect, node->clip);
    const rmgui_ui_t ui = control_ui(target, clip);
    showcase_rmgui_draw_fill_rect(target, prepare, clip, g.style.colors.panel);
    label(target, prepare, controls.left, clip, 0, "PLAYER OPTIONS");
    label(target, prepare, controls.right, clip, 0, "TOOLBAR / drag this pane narrower");
    for (int i = 0; i < 5; ++i) {
        const rmgui_toggle_view_t *toggle = &controls.switches[i];
        rmgui_style_ext_resolved_t *style = &controls.switch_styles[i];
        if (controls.switches_rect[i].w <= 0 ||
            ext_style(SWITCH_STYLE, toggle->state.states, style) != 0) continue;
        rmgui_size_t size = SHOW(rmgui_toggle_measure)(&g.font, style, toggle->label);
        rmgui_rect_t track = SHOW(rmgui_toggle_track_rect)(&toggle->state, style, controls.switches_rect[i]);
        rmgui_rect_t knob = SHOW(rmgui_toggle_knob_rect)(&toggle->state, style, controls.switches_rect[i]);
        (void)size; (void)knob;
        if (track.w <= 0) continue;
        if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
            SHOW(rmgui_toggle_prepare)(&ui, toggle) != 0) {
            controls.rc = -1;
            return;
        }
        if (!prepare) {
            (void)SHOW(rmgui_toggle_paint);
            (void)SHOW(rmgui_toggle_paint_to);
            if (SHOW(rmgui_toggle_draw)(&ui, toggle, show_local_rect(target, controls.switches_rect[i])) != 0)
                controls.rc = -1;
        }
    }
    for (int i = 0; i < 2; ++i) {
        rmgui_style_resolved_t field;
        if (controls.numbers_rect[i].w <= 0 || number_layout(i, &ext, &field) != 0) continue;
        if (SHOW(rmgui_spinbox_a11y)(&controls.numbers[i], i ? "Speed" : "Coins",
                &controls.records[i]) != 0) return;
        label(target, prepare, (rmgui_rect_t){controls.numbers_rect[i].x,
            controls.numbers_rect[i].y - dpx(22), controls.numbers_rect[i].w, dpx(22)}, clip,
            0, i ? "Fixed point / step 0.25 / -100..100" : "Integer / step 1 / 0..999 / hold");
        rmgui_spinbox_geometry_t parts;
        if (SHOW(rmgui_spinbox_geometry)(controls.numbers_rect[i], &ext, &parts) != 0) return;
        const rmgui_field_layout_t *layout = &controls.fields[i];
        if (!prepare && target->kind == RMGUI_TARGET_RECORD) {
            static rmgui_field_layout_t local;
            local = show_local_field(target, layout);
            layout = &local;
        }
        const rmgui_spinbox_presentation_t presentation = {&field, &ext, layout};
        if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
            SHOW(rmgui_spinbox_prepare)(&ui, &controls.numbers[i], &presentation) != 0) {
            controls.rc = -1;
            return;
        }
        if (!prepare) {
            (void)SHOW(rmgui_spinbox_paint);
            (void)SHOW(rmgui_spinbox_paint_to);
            if (SHOW(rmgui_spinbox_draw)(&ui, &controls.numbers[i], &presentation,
                    show_local_rect(target, controls.numbers_rect[i]), RMGUI_FIELD_CARET_SHOWN) != 0)
                controls.rc = -1;
        }
    }
    char delay[64];
    (void)snprintf(delay, sizeof delay, "Tooltip delay: %d ms", (int)controls.delay.state.value);
    label(target, prepare, (rmgui_rect_t){controls.delay_rect.x, controls.delay_rect.y - dpx(24),
        controls.delay_rect.w, dpx(24)}, clip, 0, delay);
    if (!prepare) {
        (void)SHOW(rmgui_slider_draw)(&ui, &controls.delay,
                                      show_local_rect(target, controls.delay_rect));
    }
    if (controls.right.w > dpx(30)) paint_toolbar(target, prepare, clip);
    showcase_rmgui_draw_rect(target, prepare, rmgui_rect_intersect(controls.upper, clip), g.style.colors.accent);
    showcase_rmgui_draw_rect(target, prepare, rmgui_rect_intersect(controls.lower, clip), g.style.colors.accent);
    label(target, prepare, controls.upper, clip, 0, "MISSION / nested pane");
    label(target, prepare, controls.upper, clip, 1, "Arrows resize; Home / End collapse.");
    label(target, prepare, controls.upper, clip, 2, "Double click a divider to reset.");
    label(target, prepare, controls.lower, clip, 0, "TELEMETRY / caller-owned state");
    char sizes[96];
    (void)snprintf(sizes, sizeof sizes, "%d + %d px; toolbar %zu / 8 visible",
        controls.sizes[0], controls.sizes[1], controls.toolbar.visible);
    label(target, prepare, controls.lower, clip, 1, sizes);
    if (!prepare && ext_style(SPLIT_STYLE, controls.split.states, &ext) == 0) {
        (void)SHOW(rmgui_splitter_paint);
        if (SHOW(rmgui_splitter_draw)(&ui, &controls.split, &ext, show_local_rect(target, controls.board)) != 0)
            controls.rc = -1;
        rmgui_rect_t nested = controls.right; nested.y += dpx(62); nested.h -= dpx(62);
        SHOW(rmgui_splitter_paint_to)(target, &ext, show_local_rect(target, nested), ui.clip,
            &controls.nested);
    }
}
static void controls_paint(rmgui_target_t *target, int prepare, size_t index,
    const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (geometry() != 0) { controls.rc = -1; return; }
    if (cell == MENU) {
        static rmgui_style_resolved_t styles[3];
        static rmgui_rect_t rects[3];
        const rmgui_ui_t ui = control_ui(target, node->clip);
        const rmgui_menubar_t *menubar = &controls.menubar;
        int translate = !prepare && target->kind == RMGUI_TARGET_RECORD;
        for (size_t i = 0; i < 3; ++i) {
            if (bar_style(controls.menubar.open == i ? RMGUI_STYLE_STATE_SELECTED : 0, &styles[i]) != 0) return;
            if (translate) rects[i] = show_local_rect(target, controls.menu_rects[i]);
        }
        if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
            SHOW(rmgui_menubar_prepare)(&ui, menubar, styles) != 0) {
            controls.rc = -1;
            return;
        }
        if (!prepare) {
            rmgui_menubar_t local;
            if (translate) {
                local = *menubar;
                local.rects = rects;
                menubar = &local;
            }
            (void)SHOW(rmgui_menubar_paint);
            (void)SHOW(rmgui_menubar_paint_to);
            if (SHOW(rmgui_menubar_draw)(&ui, menubar, styles) != 0) controls.rc = -1;
        }
    } else if (cell == TABS) paint_tabs(target, prepare, node);
    else if (cell == BOARD) paint_board(target, prepare, node);
    else if (cell == POPUP) paint_menu(target, prepare, node);
    else if (cell == STATUS) {
        (void)snprintf(controls.status, sizeof controls.status,
            "Tabs %zu / 40; active %zu; coins %d; speed %s; command %d; reduced motion %s",
            controls.tabs.count, controls.tabs.selected + 1, (int)controls.numbers[0].value,
            controls.numbers[1].field.text, controls.last_command, controls.reduced ? "on" : "off");
        label(target, prepare, node->rect, node->clip, 0, controls.status);
        (void)snprintf(controls.tooltip_text, sizeof controls.tooltip_text,
            "Tooltip placement: %s (View menu). Tabs: drag to reorder; x / middle click closes.",
            name_tail(named(tooltip_sides, NAMES_COUNT(tooltip_sides),
                tooltip_sides[controls.tip_side].value), sizeof "RMGUI_TOOLTIP_" - 1));
        label(target, prepare, node->rect, node->clip, 1, controls.tooltip_text);
    } else if (cell == VIEWPORT) {
        paint_scroll_default(target, prepare,
            rmgui_layout_scroll_state(&g.kernel, controls.scroll), node->clip, &g.style);
    } else if (cell == TIP && controls.hovered < controls.target_count) {
        rmgui_style_ext_resolved_t ext;
        const rmgui_tooltip_view_t *tip = &controls.tip_views[controls.hovered];
        if (prepare) {
            if (prepare_text(target, tip->user, body_px()) != 0 ||
                prepare_text(target, tip_hint, dpx(12)) != 0) return;
        } else if (ext_style(TIP_STYLE, 0, &ext) == 0) {
            const rmgui_ui_t ui = control_ui(target, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
            rmgui_tooltip_placement_t placement = controls.tip_placement;
            placement.rect = show_local_rect(target, placement.rect);
            placement.content = show_local_rect(target, placement.content);
            placement.arrow = show_local_rect(target, placement.arrow);
            (void)SHOW(rmgui_tooltip_paint);
            (void)SHOW(rmgui_tooltip_paint_to);
            if (SHOW(rmgui_tooltip_draw)(&ui, tip, &ext, &placement) != 0) controls.rc = -1;
        }
    }
}
static unsigned controls_advance(uint16_t dt)
{
    int visible = controls.tips.visible;
    int changed = SHOW(rmgui_tooltip_step)(&controls.tips, dt);
    for (int i = 0; i < 5; ++i)
        changed |= SHOW(rmgui_toggle_tick)(&controls.switches[i].state, dt, controls.reduced);
    for (int i = 0; i < 2; ++i) changed |= SHOW(rmgui_spinbox_step)(&controls.numbers[i], dt);
    if (visible != controls.tips.visible) g.structure_dirty = 1;
    return changed || controls.tips.active || controls.numbers[0].hold || controls.numbers[1].hold ? 1u : 0u;
}
static int controls_hotspots(void)
{
    static char state[256];
    if (geometry() != 0) return -1;
    (void)snprintf(state, sizeof state,
        "tabs=%zu selected=%zu toolbar=%zu music=%d reduced=%d coins=%d delay=%d tooltip=%u rc=%d",
        controls.tabs.count, controls.tabs.selected, controls.toolbar.visible,
        controls.switches[0].state.value, controls.reduced, (int)controls.numbers[0].value,
        (int)controls.delay.state.value, controls.tips.visible, controls.rc);
    if (push_hotspot("controls-state", state, g.page, controls.board) != 0) return -1;
    if (push_hotspot("controls-scroll", "Controls viewport", g.page, node_rect(controls.nodes[VIEWPORT])) != 0) return -1;
    const char *const switches[] = {"controls-music", "controls-aim", "controls-mixed", "controls-disabled", "controls-reduced"};
    for (size_t i = 0; i < 5; ++i)
        if (controls.switches_rect[i].w > 0 &&
            push_hotspot(switches[i], controls.switches[i].label, g.page, controls.switches_rect[i]) != 0) return -1;
    for (size_t i = 0; i < 2; ++i)
        if (controls.numbers_rect[i].w > 0 &&
            push_hotspot(i ? "controls-fixed" : "controls-integer", controls.numbers[i].field.text,
                g.page, controls.numbers_rect[i]) != 0) return -1;
    if ((controls.delay_rect.w > 0 &&
            push_hotspot("controls-delay", "Tooltip delay", g.page, controls.delay_rect) != 0) ||
        push_hotspot("controls-splitter", "Horizontal divider", g.page,
            SHOW(rmgui_splitter_divider_rect)(&controls.split, controls.board, 0, 1)) != 0 ||
        (controls.strip.next.w > 0 &&
            push_hotspot("controls-tab-next", "Scroll right", g.page, controls.strip.next) != 0) ||
        (controls.strip.list.w > 0 &&
            push_hotspot("controls-tab-list", "All quest tabs", g.page, controls.strip.list) != 0) ||
        (controls.right.w > dpx(16) && controls.toolbar.chevron.w > 0 &&
            push_hotspot("controls-toolbar-overflow", "Toolbar overflow", g.page, controls.toolbar.chevron) != 0)) return -1;
    rmgui_rect_t nested = controls.right; nested.y += dpx(62); nested.h -= dpx(62);
    rmgui_rect_t divider = rmgui_splitter_divider_rect(&controls.nested, nested, 0, 1);
    if (divider.w > 0 &&
        push_hotspot("controls-nested-splitter", "Vertical divider", g.page, divider) != 0) return -1;
    for (size_t i = 0; i < 3; ++i)
        if (push_hotspot("controls-menu", menus[i].label, g.page, controls.menu_rects[i]) != 0) return -1;
    if (controls.tabs.visible_count &&
        (push_hotspot("controls-tab-first", controls.tab_labels[controls.tabs.first_visible],
                g.page, controls.tab_rects[0]) != 0 ||
            (controls.close_rects[0].w > 0 &&
                push_hotspot("controls-tab-close", "Close first visible", g.page, controls.close_rects[0]) != 0))) return -1;
    rmgui_context_menu_t *menu = active_menu();
    if (menu) {
        rmgui_style_resolved_t style;
        if (bar_style(0, &style) != 0) return -1;
        style.item_height = dpx(16);
        for (size_t i = 0; i < menu->count; ++i)
            if (push_hotspot("controls-command", menu->items[i].label, g.page,
                rmgui_context_menu_action_rect(menu, &style, node_rect(controls.nodes[POPUP]), i)) != 0) return -1;
    }
    return 0;
}
static int controls_command(int action)
{
    if (controls.focus < 5 || controls.focus > 6) return 0;
    rmgui_field_t *field = &controls.numbers[controls.focus - 5].field;
    if (action == RMGUI_SHOWCASE_COMMAND_SELECT_ALL) {
        rmgui_field_select_all(field);
        return 1;
    }
    if (action == RMGUI_SHOWCASE_COMMAND_COPY) {
        size_t start = field->caret < field->anchor ? field->caret : field->anchor;
        size_t end = field->caret > field->anchor ? field->caret : field->anchor;
        return showcase_copy(field->text + start, end - start) == 0;
    }
    return 0;
}
static void controls_leave(void)
{
    controls.tips.active = NULL; controls.tips.visible = 0;
    controls.menubar.open = SIZE_MAX; controls.toolbar.open = controls.strip.menu_open = 0;
}
const page_hooks_t CONTROLS_PAGE = {
    build_controls, controls_paint, controls_event, controls_hotspots, controls_leave,
    controls_advance, NULL, controls_command
};

int controls_gallery_init(void) { return initialize(); }
void *controls_gallery_object(unsigned kind)
{
    switch (kind) {
    case RMGUI_A11Y_ELEMENT_SPLITTER: return &controls.split;
    case RMGUI_A11Y_ELEMENT_TOGGLE: return &controls.switches[0].state;
    case RMGUI_A11Y_ELEMENT_SPINBOX: return &controls.numbers[0];
    case RMGUI_A11Y_ELEMENT_TOOLBAR: return &controls.toolbar;
    case RMGUI_A11Y_ELEMENT_MENUBAR: return &controls.menubar;
    default: return NULL;
    }
}
int controls_gallery_record(unsigned kind, const char *name, rmgui_a11y_record_t *out)
{
    switch (kind) {
    case RMGUI_A11Y_ELEMENT_SPLITTER: return SHOW(rmgui_a11y_from_splitter)(&controls.split, 0, name, out);
    case RMGUI_A11Y_ELEMENT_TOGGLE: return SHOW(rmgui_a11y_from_toggle)(&controls.switches[0].state, name, out);
    case RMGUI_A11Y_ELEMENT_SPINBOX: return SHOW(rmgui_a11y_from_spinbox)(&controls.numbers[0], name, out);
    case RMGUI_A11Y_ELEMENT_TOOLBAR: return SHOW(rmgui_a11y_from_toolbar)(&controls.toolbar, 0, name, out);
    case RMGUI_A11Y_ELEMENT_MENUBAR: return SHOW(rmgui_a11y_from_menubar)(&controls.menubar, 0, name, out);
    default: return -1;
    }
}
static int gallery_geometry(unsigned kind, rmgui_rect_t rect)
{
    if (kind == RMGUI_A11Y_ELEMENT_SPLITTER) return rmgui_splitter_resize(&controls.split, rect.w);
    if (kind == RMGUI_A11Y_ELEMENT_TOOLBAR) return rmgui_toolbar_layout(&controls.toolbar, rect, dpx(26));
    if (kind == RMGUI_A11Y_ELEMENT_MENUBAR) {
        for (int i = 0; i < 3; ++i) menus[i].width = rect.w / 3;
        return rmgui_menubar_layout(&controls.menubar, rect);
    }
    return 0;
}
rmgui_input_result_t controls_gallery_event(unsigned kind, rmgui_rect_t rect,
    const rmgui_input_t *in)
{
    rmgui_input_result_t r = {0};
    rmgui_style_ext_resolved_t ext;
    if (gallery_geometry(kind, rect) != 0) return r;
    if (kind == RMGUI_A11Y_ELEMENT_SPLITTER) return rmgui_splitter_input(&controls.split, rect, in);
    if (kind == RMGUI_A11Y_ELEMENT_TOGGLE && ext_style(SWITCH_STYLE, controls.switches[0].state.states, &ext) == 0)
        return rmgui_toggle_input(&controls.switches[0].state, &ext, rect, in, controls.reduced);
    if (kind == RMGUI_A11Y_ELEMENT_SPINBOX) {
        rmgui_style_resolved_t field;
        rmgui_field_metrics_t metrics = {.font = &g.font, .font_px = body_px(),
            .line_height = dpx(20), .min_rows = 1, .scale_percent = g.scale_percent, .style = &g.style};
        if (ext_style(NUMBER_STYLE, controls.numbers[0].field.states, &ext) == 0 &&
            resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, controls.numbers[0].field.states, &field) == 0 &&
            rmgui_spinbox_layout(&controls.numbers[0], &field, &ext, &metrics, rect, &controls.fields[0]) == 0)
            return rmgui_spinbox_input(&controls.numbers[0], &controls.fields[0], rect, &ext, in);
    }
    if (kind == RMGUI_A11Y_ELEMENT_TOOLBAR) return rmgui_toolbar_input(&controls.toolbar, (rmgui_rect_t){0}, NULL, in);
    if (kind == RMGUI_A11Y_ELEMENT_MENUBAR) return rmgui_menubar_input(&controls.menubar, NULL, (rmgui_rect_t){0}, in);
    return r;
}
void controls_gallery_paint(unsigned kind, rmgui_target_t *target, int prepare,
    rmgui_rect_t rect, rmgui_rect_t clip)
{
    rmgui_style_ext_resolved_t ext;
    if (gallery_geometry(kind, rect) != 0) return;
    if (kind == RMGUI_A11Y_ELEMENT_SPLITTER) {
        if (!prepare && ext_style(SPLIT_STYLE, controls.split.states, &ext) == 0)
            rmgui_splitter_paint_to(target, &ext, show_local_rect(target, rect), show_scope_clip(target, clip), &controls.split);
    } else if (kind == RMGUI_A11Y_ELEMENT_TOGGLE) {
        const rmgui_toggle_view_t *toggle = &controls.switches[0];
        rmgui_style_ext_resolved_t *style = &controls.switch_styles[0];
        if (ext_style(SWITCH_STYLE, toggle->state.states, style) != 0) return;
        if (prepare) {
            const rmgui_ui_t ui = control_ui(target, clip);
            if (rmgui_toggle_prepare(&ui, toggle) != 0) controls.rc = -1;
        } else rmgui_toggle_paint_to(target, &g.font, style, show_local_rect(target, rect),
            show_scope_clip(target, clip), &toggle->state, toggle->label);
    } else if (kind == RMGUI_A11Y_ELEMENT_SPINBOX) {
        rmgui_style_resolved_t field;
        rmgui_field_metrics_t metrics = {.font = &g.font, .font_px = body_px(),
            .line_height = dpx(20), .min_rows = 1, .scale_percent = g.scale_percent, .style = &g.style};
        if (ext_style(NUMBER_STYLE, controls.numbers[0].field.states, &ext) != 0 ||
            resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, controls.numbers[0].field.states, &field) != 0 ||
            rmgui_spinbox_layout(&controls.numbers[0], &field, &ext, &metrics, rect, &controls.fields[0]) != 0) return;
        if (prepare) {
            if (prepare_text(target, controls.numbers[0].field.text, body_px()) != 0 ||
                prepare_text(target, "coins+-…", body_px()) != 0) controls.rc = -1;
        } else {
            static rmgui_field_layout_t local;
            local = show_local_field(target, &controls.fields[0]);
            rmgui_spinbox_paint_to(target, &g.font, &field, &ext, show_local_rect(target, rect),
                show_scope_clip(target, clip), &controls.numbers[0], &local, RMGUI_FIELD_CARET_SHOWN);
        }
    } else if (kind == RMGUI_A11Y_ELEMENT_TOOLBAR) paint_toolbar(target, prepare, clip);
    else if (kind == RMGUI_A11Y_ELEMENT_MENUBAR) {
        static rmgui_style_resolved_t styles[3];
        static rmgui_rect_t rects[3];
        rmgui_menubar_t local = controls.menubar;
        for (size_t i = 0; i < 3; ++i) {
            if (prepare) {
                if (prepare_text(target, menus[i].label, body_px()) != 0) return;
                continue;
            }
            if (bar_style(0, &styles[i]) != 0) return;
            rects[i] = show_local_rect(target, controls.menu_rects[i]);
        }
        local.rects = rects;
        if (!prepare) rmgui_menubar_paint_to(target, &g.font, &local, styles, show_scope_clip(target, clip));
    }
}
