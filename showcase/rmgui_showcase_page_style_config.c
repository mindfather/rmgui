/* The two editable front ends share one installed snapshot and badge registry. */
#include "rmgui_showcase_internal.h"
#include <rmgui/style_kdl.h>
#include <rmgui/style_json.h>
#include <rmgui/style_ext.h>
#include <stdio.h>
#include <string.h>

enum { KDL_PANE, JSON_PANE, APPLY_KDL, APPLY_JSON, BADGE, ACCENT, HOVER_TOGGLE, USER_SCHEME, BUDGET, CELL_COUNT, VIEWPORT = 16 };
#define CONFIG_BYTES RMGUI_FIELD_CAPACITY_MAX
static const char *const labels[CELL_COUNT] = {
    "style-kdl", "style-json", "style-apply-kdl", "style-apply-json",
    "style-badge", "style-accent", "style-badge-overlay", "style-user-scheme", "style-budget"
};
static const char *const shapes[] = {"round", "square"};
static const rmgui_style_ext_property_t badge_properties[] = {
    {"background", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"padding", RMGUI_STYLE_EXT_LENGTH, 0, 64, NULL, 0},
    {"count", RMGUI_STYLE_EXT_INT, 0, 999, NULL, 0},
    {"shape", RMGUI_STYLE_EXT_ENUM, 0, 1, shapes, 2},
    {"gap", RMGUI_STYLE_EXT_REFERENCE, 0, 64, NULL, 0}
};
static struct {
    int ready;
    char text[2][CONFIG_BYTES + 1], exported[2][CONFIG_BYTES + 1];
    char status[256];
    rmgui_field_t fields[2];
    rmgui_field_layout_t layouts[2];
    size_t font_id;
    unsigned font_generation;
    rmgui_button_t buttons[CELL_COUNT - APPLY_KDL];
    size_t nodes[CELL_COUNT], badge_id, rows, overlays, value_kinds[6];
    size_t viewport;
    uint32_t scroll;
    rmgui_style_ext_class_t classes[1], staged_classes[1];
    rmgui_style_ext_slot_t properties[5], staged_properties[5];
    rmgui_style_ext_t ext, staged;
    unsigned accent, hover_disabled, style_generation, small_budget;
    int decode_result;
} config;

static int count_row(void *user, const char *section, const char *name,
                      const rmgui_style_field_t *row, const rmgui_style_value_t *value)
{
    size_t *count = user;
    size_t kind;
    (void)section; (void)name;
    switch (value->kind) {
    case RMGUI_STYLE_VALUE_INT: kind = SHOW(RMGUI_STYLE_VALUE_INT); break;
    case RMGUI_STYLE_VALUE_COLOR: kind = SHOW(RMGUI_STYLE_VALUE_COLOR); break;
    case RMGUI_STYLE_VALUE_REFERENCE: kind = SHOW(RMGUI_STYLE_VALUE_REFERENCE); break;
    case RMGUI_STYLE_VALUE_TEXT_STYLE: kind = SHOW(RMGUI_STYLE_VALUE_TEXT_STYLE); break;
    case RMGUI_STYLE_VALUE_SPRING: kind = SHOW(RMGUI_STYLE_VALUE_SPRING); break;
    case RMGUI_STYLE_VALUE_SCHEME: kind = SHOW(RMGUI_STYLE_VALUE_SCHEME); break;
    default: return -1;
    }
    ++config.value_kinds[kind];
    if (row) ++*count;
    return 0;
}
static int count_overlay(void *user, size_t class_id, const char *class_name,
    const rmgui_style_ext_property_t *property, rmgui_style_states_t state,
    const rmgui_style_ext_value_t *value)
{
    size_t *count = user;
    (void)class_id; (void)class_name; (void)property; (void)value;
    if (state) ++*count;
    return 0;
}
static int synchronize(void)
{
    size_t lengths[2];
    if (SHOW(rmgui_style_ext_copy)(&config.staged, &config.ext) != 0) return -1;
    lengths[0] = SHOW(rmgui_style_encode_with_ext_kdl)(&g.style, &config.ext,
        config.exported[0], sizeof config.exported[0]);
    lengths[1] = SHOW(rmgui_style_encode_with_ext_json)(&g.style, &config.ext,
        config.exported[1], sizeof config.exported[1]);
    for (int i = 0; i < 2; ++i) {
        if (!lengths[i] || lengths[i] >= sizeof config.exported[i] ||
            rmgui_field_adopt(&config.fields[i], config.exported[i], lengths[i]) != 0)
            return -1;
    }
    config.rows = config.overlays = 0;
    memset(config.value_kinds, 0, sizeof config.value_kinds);
    if (SHOW(rmgui_style_walk)(&g.style, count_row, &config.rows,
                              config.status, sizeof config.status) != 0 ||
        SHOW(rmgui_style_ext_walk)(&config.ext, count_overlay, &config.overlays) != 0)
        return -1;
    config.style_generation = g.style_generation;
    return 0;
}
static int initialize(void)
{
    rmgui_style_ext_value_t defaults[5] = {
        {.kind = SHOW(RMGUI_STYLE_EXT_REFERENCE)},
        {.kind = SHOW(RMGUI_STYLE_EXT_LENGTH), .integer = 12},
        {.kind = SHOW(RMGUI_STYLE_EXT_INT), .integer = 7},
        {.kind = SHOW(RMGUI_STYLE_EXT_ENUM), .integer = 0},
        {.kind = SHOW(RMGUI_STYLE_EXT_REFERENCE)}
    };
    rmgui_style_ext_value_t hover = {.kind = SHOW(RMGUI_STYLE_EXT_REFERENCE)};
    rmgui_style_ext_value_t pressed = {.kind = SHOW(RMGUI_STYLE_EXT_COLOR)};
    if (config.ready) {
        if (config.style_generation != g.style_generation && synchronize() != 0) return -1;
        return 0;
    }
    defaults[0].reference = SHOW(rmgui_style_schema_path)("colors.accent");
    defaults[4].reference = SHOW(rmgui_style_schema_find)("spacing", "sm");
    hover.reference = rmgui_style_schema_path("colors.hover");
    pressed.color = g.style.colors.pressed;
    if (SHOW(rmgui_style_ext_init)(&config.ext, config.classes, 1, config.properties, 5) != 0 ||
        rmgui_style_ext_init(&config.staged, config.staged_classes, 1, config.staged_properties, 5) != 0 ||
        SHOW(rmgui_style_ext_register)(&config.ext, "badge", badge_properties,
                                      defaults, 5, &config.badge_id) != 0 ||
        SHOW(rmgui_style_ext_set)(&config.ext, config.badge_id, 0, RMGUI_STYLE_STATE_HOVER, &hover) != 0 ||
        SHOW(rmgui_style_ext_check_author)(&config.ext, "badge", "background", RMGUI_STYLE_STATE_PRESSED, &pressed) != 0 ||
        SHOW(rmgui_style_ext_author)(&config.ext, "badge", "background", RMGUI_STYLE_STATE_PRESSED, &pressed) != 0)
        return -1;
    for (int i = 0; i < 2; ++i) {
        if (rmgui_field_bind(&config.fields[i], config.text[i], CONFIG_BYTES) != 0) return -1;
        config.fields[i].multiline = 1;
    }
    if (synchronize() != 0) return -1;
    (void)snprintf(config.status, sizeof config.status,
        "One snapshot, %zu schema rows, %zu authored badge overlays. Edit either pane, then Apply.",
        config.rows, config.overlays);
    config.ready = 1;
    return 0;
}
static int add_cell(int parent, int cell, rmgui_layout_node_kind_t kind,
                     int width, int height)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, (unsigned)cell), kind);
    node.preferred_w = dpx(width);
    node.preferred_h = dpx(height);
    node.min_w = dpx(100);
    node.flex = 1;
    node.focusable = 1;
    return exhibit_node(&node, parent, cell, &config.nodes[cell]);
}
static int build(int parent)
{
    rmgui_layout_node_t row;
    size_t panes, actions, body;
    if (initialize() != 0) {
        note_diagnostic("style config: caller storage refused");
        return -1;
    }
    if (add_paragraph(parent,
        "Edit KDL or JSON, then Apply: both drive the live runtime badge and the page palette.",
        -1, 1, 0, 0) != 0)
        return -1;
    rmgui_scroll_t scroll = {0};
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    row = node_new(node_id(TAG_EXHIBIT, VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    if (rmgui_layout_scroll_declare(&g.kernel, row.id, &scroll, &config.scroll) != 0)
        return -1;
    row.scroll = config.scroll;
    row.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    row.flex = 1;
    row.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&row, parent, VIEWPORT, &config.viewport) != 0)
        return -1;
    row = node_new(node_id(TAG_EXHIBIT, 103), RMGUI_LAYOUT_NODE_KIND_VBOX);
    row.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    row.gap = dpx(8);
    if (node_append(&row, (int)config.viewport, &body) != 0)
        return -1;
    row = node_new(node_id(TAG_EXHIBIT, 100),
        g.fb.width < dpx(900) ? RMGUI_LAYOUT_NODE_KIND_VBOX : RMGUI_LAYOUT_NODE_KIND_HBOX);
    row.gap = dpx(12); row.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (add_paragraph((int)body, "KDL (left / first) and JSON (right / second) are editable exports. "
        "Try class badge count / padding / shape, then hover or hold the badge.", -1, 0, 0, 0) != 0 ||
        node_append(&row, (int)body, &panes) != 0 ||
        add_cell((int)panes, KDL_PANE, RMGUI_LAYOUT_NODE_KIND_SELECTABLE, 450, 180) != 0 ||
        add_cell((int)panes, JSON_PANE, RMGUI_LAYOUT_NODE_KIND_SELECTABLE, 450, 180) != 0)
        return -1;
    row = node_new(node_id(TAG_EXHIBIT, 101), RMGUI_LAYOUT_NODE_KIND_HBOX);
    row.gap = dpx(12); row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&row, (int)body, &actions) != 0 ||
        add_cell((int)actions, APPLY_KDL, RMGUI_LAYOUT_NODE_KIND_BUTTON, 160, 38) != 0 ||
        add_cell((int)actions, APPLY_JSON, RMGUI_LAYOUT_NODE_KIND_BUTTON, 160, 38) != 0 ||
        add_cell((int)actions, ACCENT, RMGUI_LAYOUT_NODE_KIND_BUTTON, 180, 38) != 0 ||
        add_cell((int)actions, BADGE, RMGUI_LAYOUT_NODE_KIND_BUTTON, 270, 70) != 0 ||
        add_cell((int)actions, HOVER_TOGGLE, RMGUI_LAYOUT_NODE_KIND_BUTTON, 180, 38) != 0 ||
        add_cell((int)actions, USER_SCHEME, RMGUI_LAYOUT_NODE_KIND_BUTTON, 180, 38) != 0 ||
        add_cell((int)actions, BUDGET, RMGUI_LAYOUT_NODE_KIND_BUTTON, 210, 38) != 0 ||
        add_paragraph((int)body, config.status, -1, 0, 0, 0) != 0)
        return -1;
    return 0;
}
static void label(rmgui_target_t *target, int prepare, rmgui_rect_t r,
                   rmgui_rect_t clip, const char *value, rmgui_color_t color)
{
    showcase_rmgui_font_draw(&g.font, target, prepare, rmgui_rect_intersect(r, clip),
        r.x + dpx(10), r.y + dpx(10), value, strlen(value), body_px(), color);
}
/* Match the plain field painter's retained rows, including partially clipped ones. */
static void prepare_editor(rmgui_target_t *target, const rmgui_field_t *field,
                           const rmgui_field_layout_t *layout)
{
    if (target->kind != RMGUI_TARGET_RECORD) return;
    unsigned end = (unsigned)layout->first + layout->visible;
    unsigned retained_end = (unsigned)layout->base + layout->count;
    int px = layout->metrics.font_px;
    const char *text = layout->text;
    if (end > retained_end) end = retained_end;
    for (unsigned i = layout->first; i < end; ++i) {
        const rmgui_field_row_t *row = &layout->row[i - layout->base];
        if (field->preedit_length != 0 && i == layout->caret_row) {
            uint32_t at = field->caret < row->end ? field->caret : row->end;
            if (rmgui_font_prepare_to(&g.font, target, text + row->start, at - row->start, px) != 0 ||
                rmgui_font_prepare_to(&g.font, target, field->preedit, field->preedit_length, px) != 0 ||
                rmgui_font_prepare_to(&g.font, target, text + at, row->end - at, px) != 0)
                return;
        } else if (row->end > row->start &&
                   rmgui_font_prepare_to(&g.font, target, text + row->start, row->end - row->start, px) != 0) {
            return;
        }
    }
}

static void paint_editor(rmgui_target_t *target, int prepare, size_t index,
                         const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t style;
    rmgui_field_t *field = &config.fields[cell];
    rmgui_field_layout_t *layout = &config.layouts[cell];
    size_t font_id = g.class_font[g.interface_class];
    if (config.font_generation != g.font_generation || config.font_id != font_id) {
        for (int i = 0; i < 2; ++i) rmgui_field_layout_invalidate(&config.layouts[i]);
        config.font_generation = g.font_generation;
        config.font_id = font_id;
    }
    if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, field->states, &style) != 0 ||
        entry_layout(node, &style, field, layout) != 0) return;
    if (prepare) {
        prepare_editor(target, field, layout);
        return;
    }
    ((void)SHOW(rmgui_field_paint), showcase_rmgui_field_paint)(target, 0, &g.font,
        &style, node->rect, node->clip, field, layout,
        focused_node() == (int)index && caret_is_visible() ? RMGUI_FIELD_CARET_SHOWN
                                                          : RMGUI_FIELD_CARET_HIDDEN);
}

static void paint(rmgui_target_t *target, int prepare, size_t index,
                   const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs;
    if (cell == VIEWPORT) {
        paint_scroll_default(target, prepare,
            rmgui_layout_scroll_state(&g.kernel, config.scroll), node->clip, &g.style);
        return;
    }
    if (cell < 0 || cell >= CELL_COUNT) return;
    if (cell < 2) {
        paint_editor(target, prepare, index, node, cell);
    } else if (cell == BADGE) {
        rmgui_style_ext_resolved_property_t properties[5];
        rmgui_style_ext_resolved_t resolved = {.properties = properties, .capacity = 5};
        const rmgui_style_ext_class_t *class_record =
            SHOW(rmgui_style_ext_class)(&config.ext, config.badge_id);
        const rmgui_style_ext_class_t *named_class =
            SHOW(rmgui_style_ext_find)(&config.ext, "badge");
        const rmgui_style_ext_property_t *count_property =
            SHOW(rmgui_style_ext_property)(&config.ext, config.badge_id, 2);
        const rmgui_style_ext_property_t *padding_property =
            SHOW(rmgui_style_ext_find_property)(&config.ext, config.badge_id, "padding");
        const rmgui_style_ext_resolved_property_t *background, *padding, *count, *shape, *gap;
        char text[96];
        rmgui_rect_t face = node->rect;
        if (SHOW(rmgui_style_resolve_class)(&g.style, &config.ext, config.badge_id,
                config.buttons[2].states, body_px(), g.scale_percent, &resolved) != 0) return;
        background = SHOW(rmgui_style_ext_get_name)(&resolved, "background");
        padding = SHOW(rmgui_style_ext_get)(&resolved, 1);
        count = rmgui_style_ext_get(&resolved, 2);
        shape = rmgui_style_ext_get(&resolved, 3);
        gap = rmgui_style_ext_get(&resolved, 4);
        if (!background || !padding || !count || !shape || !gap ||
            !class_record || named_class != class_record || !count_property || !padding_property) return;
        face = inset(face, padding->integer / 3);
        if (rect_inside(face, node->clip))
            showcase_rmgui_draw_fill_rounded(target, prepare, face,
                shape->integer == 0 ? dpx(12) : 0, background->color);
        else
            showcase_rmgui_draw_fill_rect(target, prepare,
                rmgui_rect_intersect(face, node->clip), background->color);
        rmgui_rect_t content = face;
        content.x += gap->integer;
        content.w -= gap->integer;
        (void)snprintf(text, sizeof text, "%s: %d / pad %d / %s",
            class_record->name, count->integer, padding->integer, shapes[shape->integer]);
        unsigned luminance = 299u * background->color.r + 587u * background->color.g + 114u * background->color.b;
        label(target, prepare, content, node->clip, text,
            luminance > 140000 ? (rmgui_color_t){20, 25, 30, 255} : (rmgui_color_t){250, 250, 250, 255});
    } else {
        static const char *const titles[] = {"Apply KDL", "Apply JSON", "", "Direct C accent",
                                             "Toggle badge hover", "Apply user scheme", "Decode budget"};
        int button = cell - APPLY_KDL;
        const char *title = cell == BUDGET ?
            (config.small_budget ? "Budget: 64 bytes" : "Budget: 65,534 bytes") : titles[button];
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, config.buttons[button].states, &rs) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip, title);
    }
}
static void apply(int pane)
{
    rmgui_style_snapshot_t candidate;
    size_t max_bytes = config.small_budget ? 64 : CONFIG_BYTES;
    int result = pane == KDL_PANE ?
        SHOW(rmgui_style_decode_with_ext_kdl)(config.fields[pane].text,
            config.fields[pane].length, max_bytes, &candidate, &config.ext,
            &config.staged, config.status, sizeof config.status) :
        SHOW(rmgui_style_decode_with_ext_json)(config.fields[pane].text,
            config.fields[pane].length, max_bytes, &candidate, &config.ext,
            &config.staged, config.status, sizeof config.status);
    config.decode_result = result;
    if (result == 0 && install_candidate(&candidate) == 0) {
        if (synchronize() != 0) {
            (void)snprintf(config.status, sizeof config.status, "Export exceeds caller pane storage");
        } else {
            (void)snprintf(config.status, sizeof config.status, "%s applied: same snapshot, %zu schema rows, badge class %zu",
                           pane ? "JSON" : "KDL", config.rows, config.badge_id);
        }
    }
    emit_value("style-config", "%s", config.status);
    g.structure_dirty = 1;
}
static void user_scheme(void)
{
    rmgui_style_palette_t palette, decoded;
    rmgui_style_palette_refs_t refs = {{{0}}}, restored_refs;
    rmgui_style_snapshot_t candidate, restored;
    size_t length;
    length = SHOW(rmgui_style_encode_json)(&g.style, config.exported[0], sizeof config.exported[0]);
    if (!length || length >= sizeof config.exported[0] ||
        SHOW(rmgui_style_decode_json)(config.exported[0], length, CONFIG_BYTES,
            &candidate, config.status, sizeof config.status) != 0 ||
        rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_DEFAULT, &palette) != 0) return;
    palette.roles = candidate.colors;
    palette.roles.background = (rmgui_color_t){22, 35, 48, 255};
    palette.roles.panel = (rmgui_color_t){31, 52, 66, 255};
    palette.roles.accent = (rmgui_color_t){242, 176, 71, 255};
    palette.roles.text = (rmgui_color_t){233, 241, 244, 255};
    palette.role_mask = (uint16_t)((1u << RMGUI_STYLE_ROLE_COUNT) - 1u);
    palette.syntax[RMGUI_STYLE_SYNTAX_KEYWORD] = palette.roles.accent;
    palette.syntax_mask |= (uint16_t)(1u << RMGUI_STYLE_SYNTAX_KEYWORD);
    length = SHOW(rmgui_style_palette_encode_json)(&palette, config.exported[0], sizeof config.exported[0]);
    if (!length || length >= sizeof config.exported[0] ||
        SHOW(rmgui_style_palette_decode_json)(config.exported[0], length, CONFIG_BYTES,
            &decoded, config.status, sizeof config.status) != 0) return;
    for (size_t i = 0; i < RMGUI_STYLE_ROLE_COUNT; ++i)
        refs.roles[i].kind = RMGUI_STYLE_PALETTE_ROLE;
    if (rmgui_style_palette_apply(&candidate, &decoded, &refs) != 0) return;
    length = SHOW(rmgui_style_encode_with_palette_json)(&candidate, &refs,
        config.exported[0], sizeof config.exported[0]);
    if (!length || length >= sizeof config.exported[0] ||
        SHOW(rmgui_style_decode_with_palette_json)(config.exported[0], length, CONFIG_BYTES,
            &decoded, &restored, &restored_refs, config.status, sizeof config.status) != 0 ||
        install_candidate(&restored) != 0 || synchronize() != 0) return;
    (void)snprintf(config.status, sizeof config.status, "User scheme: eleven role colours and syntax, authored at runtime through JSON");
    emit_value("style-config", "%s", config.status);
    g.structure_dirty = 1;
}
static int event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t result;
    if (cell == VIEWPORT || (in && in->kind == RMGUI_INPUT_KIND_WHEEL && cell >= CELL_COUNT)) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, config.scroll), in);
        return result.consumed;
    }
    if (cell < 0 || cell >= CELL_COUNT || !in) return 0;
    if (cell < 2) {
        result = rmgui_field_input(&config.fields[cell], &config.layouts[cell], node_rect(index), in);
    } else {
        int button = cell - APPLY_KDL;
        rmgui_style_states_t previous = config.buttons[button].states;
        result = rmgui_button_input(&config.buttons[button], node_rect(index), in);
        if (cell == BADGE && previous != config.buttons[button].states)
            emit_value("style-badge", "hover=%u pressed=%u",
                (config.buttons[button].states & RMGUI_STYLE_STATE_HOVER) != 0,
                (config.buttons[button].states & RMGUI_STYLE_STATE_PRESSED) != 0);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            if (cell == APPLY_KDL || cell == APPLY_JSON) apply(cell - APPLY_KDL);
            else if (cell == USER_SCHEME) user_scheme();
            else if (cell == BUDGET) {
                config.small_budget = !config.small_budget;
                (void)snprintf(config.status, sizeof config.status,
                    "Decode budget: %zu bytes. Apply either document; refusal keeps the live style.",
                    config.small_budget ? (size_t)64 : (size_t)CONFIG_BYTES);
                g.structure_dirty = 1;
            }
            else if (cell == HOVER_TOGGLE) {
                rmgui_style_ext_value_t hover = {.kind = RMGUI_STYLE_EXT_REFERENCE,
                    .reference = rmgui_style_schema_path("colors.hover")};
                int changed = config.hover_disabled ?
                    rmgui_style_ext_set(&config.ext, config.badge_id, 0, RMGUI_STYLE_STATE_HOVER, &hover) :
                    SHOW(rmgui_style_ext_unset)(&config.ext, config.badge_id, 0, RMGUI_STYLE_STATE_HOVER);
                if (changed == 0) {
                    config.hover_disabled = !config.hover_disabled;
                    if (synchronize() == 0)
                        (void)snprintf(config.status, sizeof config.status, "Badge hover overlay %s; inherited token remains live",
                            config.hover_disabled ? "removed" : "restored");
                    g.structure_dirty = 1;
                }
            }
            else if (cell == ACCENT) {
                rmgui_style_snapshot_t candidate = g.style;
                const rmgui_style_field_t *row = rmgui_style_schema_path("colors.accent");
                rmgui_style_value_t value;
                if (SHOW(rmgui_style_value_get)(&candidate, row, &value, config.status, sizeof config.status) == 0) {
                    value.color = (++config.accent & 1) ? (rmgui_color_t){227, 140, 55, 255} :
                                                        (rmgui_color_t){54, 181, 181, 255};
                    if (SHOW(rmgui_style_value_set)(&candidate, row, &value, config.status, sizeof config.status) == 0 &&
                        install_candidate(&candidate) == 0 && synchronize() == 0)
                        (void)snprintf(config.status, sizeof config.status, "Direct C changed colors.accent; both documents refreshed");
                    g.structure_dirty = 1;
                }
            }
        }
    }
    note_result(labels[cell], result);
    return result.consumed;
}
static int hotspots(void)
{
    static char badge[128], budget[96];
    rmgui_style_ext_resolved_property_t properties[5];
    rmgui_style_ext_resolved_t resolved = {.properties = properties, .capacity = 5};
    if (rmgui_style_resolve_class(&g.style, &config.ext, config.badge_id, 0,
            body_px(), g.scale_percent, &resolved) != 0)
        return -1;
    (void)snprintf(badge, sizeof badge, "count=%d padding=%d shape=%s gap=%d",
        properties[2].integer, properties[1].integer, shapes[properties[3].integer], properties[4].integer);
    (void)snprintf(budget, sizeof budget, "max_bytes=%zu rc=%d generation=%llu",
        config.small_budget ? (size_t)64 : (size_t)CONFIG_BYTES,
        config.decode_result, (unsigned long long)g.style_generation);
    for (int i = 0; i < CELL_COUNT; ++i)
        if (push_hotspot(labels[i], i == BADGE ? badge : i == BUDGET ? budget : labels[i],
                g.page, node_rect(config.nodes[i])) != 0) return -1;
    return push_hotspot("style-scroll", "Style config viewport", g.page, node_rect(config.viewport));
}
static void leave(void)
{
    for (int i = 0; i < 2; ++i) config.fields[i].states = 0;
    memset(config.buttons, 0, sizeof config.buttons);
}
static int command(int value)
{
    if (value != RMGUI_SHOWCASE_COMMAND_SELECT_ALL) return 0;
    for (int i = 0; i < 2; ++i)
        if (focused_node() == (int)config.nodes[i])
            return rmgui_field_command(&config.fields[i], RMGUI_FIELD_COMMAND_SELECT_ALL) == 0;
    return 0;
}
const page_hooks_t STYLE_CONFIG_PAGE = {build, paint, event, hotspots, leave, NULL, NULL, command};
