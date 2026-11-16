/* Caller-sized storage, transactional exhaustion, setters and arranged damage. */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

enum { CAPACITY, APPEND, MUTATE, HIDE, TEXT, QUIET, COLLAPSE, CONTROL_COUNT, CANVAS = 32, VIEWPORT };
static const char *const captions[CONTROL_COUNT] = {
    "3 / 12 nodes", "Append", "Next setter", "Hide / show", "Rewrite text", "Unchanged pass", "Collapse damage"
};
static const char *const hotspot_names[CONTROL_COUNT] = {
    "storage-capacity", "storage-append", "storage-setter", "storage-hidden",
    "storage-text", "storage-unchanged", "storage-collapse"
};
static RMGUI_LAYOUT_STORAGE(compact, 3, 0, 0, 0, 128, 128, 1);
static RMGUI_LAYOUT_STORAGE(roomy, 12, 0, 0, 0, 512, 128, 16);
static struct {
    rmgui_layout_t kernel;
    rmgui_button_t buttons[CONTROL_COUNT];
    size_t controls[CONTROL_COUNT], root, specimen;
    size_t viewport;
    uint32_t scroll;
    unsigned setter, rewrites, collapses;
    int large, hidden, result, output_preserved;
    char text[32], action[64];
} storage_page;

static rmgui_rect_t probe_box(void)
{
    return (rmgui_rect_t){0, 0, dpx(340), dpx(140)};
}

static int arrange_probe(void)
{
    return SHOW(rmgui_layout_arrange)(&storage_page.kernel, storage_page.root, probe_box());
}

static int reset_probe(void)
{
    rmgui_layout_node_t node = {0};
    const rmgui_layout_storage_t *storage = storage_page.large ? &roomy.storage : &compact.storage;
    if (SHOW(rmgui_layout_init)(&storage_page.kernel, storage) != 0)
        return -1;
    rmgui_layout_set_text_measure(&storage_page.kernel, rmgui_font_measure_layout, &g.font);
    node.id = 1;
    node.kind = RMGUI_LAYOUT_NODE_KIND_VBOX;
    node.gap = dpx(8);
    if (rmgui_layout_add_root(&storage_page.kernel, &node, &storage_page.root) != 0)
        return -1;
    node.id = 2;
    node.kind = RMGUI_LAYOUT_NODE_KIND_TEXT;
    node.gap = 0;
    node.text = storage_page.text;
    node.font_px = body_px();
    node.preferred_w = dpx(96);
    node.preferred_h = dpx(30);
    if (rmgui_layout_add_child(&storage_page.kernel, storage_page.root, &node,
                               &storage_page.specimen) != 0)
        return -1;
    node.id = 3;
    node.kind = RMGUI_LAYOUT_NODE_KIND_FIXED;
    node.text = NULL;
    node.preferred_w = dpx(140);
    node.preferred_h = dpx(22);
    if (rmgui_layout_add_child(&storage_page.kernel, storage_page.root, &node, NULL) != 0)
        return -1;
    rmgui_layout_visual_t visual = {0};
    rmgui_layout_t *k = &storage_page.kernel;
    size_t index = storage_page.specimen;
    if (SHOW(rmgui_layout_set_text)(k, index, storage_page.text) != 0 ||
        SHOW(rmgui_layout_set_hidden)(k, index, 0) != 0 ||
        SHOW(rmgui_layout_set_preferred_size)(k, index, dpx(96), dpx(30)) != 0 ||
        SHOW(rmgui_layout_set_min_size)(k, index, 0, 0) != 0 ||
        SHOW(rmgui_layout_set_max_size)(k, index, 0, 0, 0) != 0 ||
        SHOW(rmgui_layout_set_padding)(k, index, 0, 0, 0, 0) != 0 ||
        SHOW(rmgui_layout_set_margin)(k, index, 0, 0, 0, 0) != 0 ||
        SHOW(rmgui_layout_set_flex)(k, index, 0) != 0 ||
        SHOW(rmgui_layout_set_visual)(k, index, &visual) != 0)
        return -1;
    storage_page.hidden = 0;
    storage_page.setter = 0;
    storage_page.result = 0;
    storage_page.output_preserved = 1;
    (void)snprintf(storage_page.action, sizeof storage_page.action, "fresh caller storage");
    return arrange_probe();
}

static int build_storage(int parent)
{
    size_t row, body;
    rmgui_layout_node_t node;
    (void)snprintf(storage_page.text, sizeof storage_page.text, "borrowed %u", storage_page.rewrites);
    if (reset_probe() != 0 ||
        add_paragraph(parent, "Append until storage is full; mutate the blue boxes and compare red damage outlines.",
            -1, 1, 0, 0) != 0)
        return -1;
    rmgui_scroll_t scroll = {0};
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    node_init(&node, node_id(TAG_EXHIBIT, VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    if (rmgui_layout_scroll_declare(&g.kernel, node.id, &scroll, &storage_page.scroll) != 0)
        return -1;
    node.scroll = storage_page.scroll;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    node.flex = 1;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&node, parent, VIEWPORT, &storage_page.viewport) != 0)
        return -1;
    node_init(&node, node_id(TAG_EXHIBIT, 101), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.gap = dpx(8);
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&node, (int)storage_page.viewport, &body) != 0 ||
        add_paragraph((int)body, "Switch 3 / 12 records to change caller capacity. Unchanged pass publishes no damage. "
            "Collapse damage changes two separated boxes: one damage slot becomes a union.", -1, 0, 0, 0) != 0)
        return -1;
    node_init(&node, node_id(TAG_EXHIBIT, 100), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    node.gap = dpx(6);
    if (node_append(&node, (int)body, &row) != 0)
        return -1;
    for (int i = 0; i < CONTROL_COUNT; ++i) {
        node_init(&node, node_id(TAG_EXHIBIT, (unsigned)i), RMGUI_LAYOUT_NODE_KIND_BUTTON);
        node.text = captions[i];
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, 0, &style) != 0)
            return -1;
        rmgui_size_t size = rmgui_button_measure(&g.font, &style, captions[i], 0);
        node.preferred_w = size.w;
        node.preferred_h = size.h;
        node.font_px = body_px();
        node.focusable = 1;
        node.pad_l = node.pad_r = dpx(DEMO_BUTTON_PAD_X);
        node.pad_t = node.pad_b = dpx(DEMO_BUTTON_PAD_Y);
        if (exhibit_node(&node, (int)row, i, &storage_page.controls[i]) != 0)
            return -1;
    }
    node_init(&node, node_id(TAG_EXHIBIT, CANVAS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_h = dpx(260);
    return exhibit_node(&node, (int)body, CANVAS, NULL);
}

static int next_setter(void)
{
    rmgui_layout_t *k = &storage_page.kernel;
    size_t index = storage_page.specimen;
    unsigned step = storage_page.setter++ % 7;
    static const char *const setters[] = {
        "preferred size", "minimum size", "maximum size", "padding", "margin", "flex", "visual raise"
    };
    (void)snprintf(storage_page.action, sizeof storage_page.action, "%s (%u / 7)", setters[step], step + 1);
    switch (step) {
    case 0: return SHOW(rmgui_layout_set_preferred_size)(k, index, dpx(164), dpx(34));
    case 1: return SHOW(rmgui_layout_set_min_size)(k, index, dpx(120), dpx(38));
    case 2: return SHOW(rmgui_layout_set_max_size)(k, index, dpx(148), dpx(44),
                                                  RMGUI_LAYOUT_BOUND_W | RMGUI_LAYOUT_BOUND_H);
    case 3: return SHOW(rmgui_layout_set_padding)(k, index, dpx(5), dpx(2), dpx(5), dpx(2));
    case 4: return SHOW(rmgui_layout_set_margin)(k, index, dpx(12), dpx(2), 0, dpx(2));
    case 5: return SHOW(rmgui_layout_set_flex)(k, index, UINT32_MAX);
    default: {
        rmgui_layout_visual_t visual = {0};
        visual.enabled = 1;
        visual.transform = (rmgui_layer_transform_t)RMGUI_LAYER_IDENTITY;
        visual.raise = 1;
        return SHOW(rmgui_layout_set_visual)(k, index, &visual);
    }
    }
}

static int storage_event(size_t index, int cell, const rmgui_input_t *input)
{
    rmgui_input_result_t result;
    if (cell == VIEWPORT) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, storage_page.scroll), input);
        return result.consumed;
    }
    if (cell < 0 || cell >= CONTROL_COUNT)
        return 0;
    result = rmgui_button_input(&storage_page.buttons[cell], node_rect(index), input);
    note_result(hotspot_names[cell], result);
    if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
        int rc = 0;
        switch (cell) {
        case CAPACITY:
            storage_page.large = !storage_page.large;
            rc = reset_probe();
            break;
        case APPEND: {
            rmgui_layout_node_t node = {0};
            size_t output = SIZE_MAX;
            node.id = storage_page.kernel.node_count + 1;
            node.kind = RMGUI_LAYOUT_NODE_KIND_FIXED;
            node.preferred_w = dpx(40 + 8 * (int)storage_page.kernel.node_count);
            node.preferred_h = dpx(8);
            rc = SHOW(rmgui_layout_add_child)(&storage_page.kernel, storage_page.root, &node, &output);
            storage_page.output_preserved = rc == 0 || output == SIZE_MAX;
            (void)snprintf(storage_page.action, sizeof storage_page.action, "append %s; output %s",
                rc == 0 ? "accepted" : "refused", storage_page.output_preserved ? "preserved" : "changed");
            break;
        }
        case MUTATE:
            rc = next_setter();
            break;
        case HIDE:
            storage_page.hidden = !storage_page.hidden;
            rc = SHOW(rmgui_layout_set_hidden)(&storage_page.kernel, storage_page.specimen, storage_page.hidden);
            (void)snprintf(storage_page.action, sizeof storage_page.action, "hidden = %d", storage_page.hidden);
            break;
        case TEXT:
            (void)snprintf(storage_page.text, sizeof storage_page.text, "borrowed %u", ++storage_page.rewrites);
            rc = SHOW(rmgui_layout_set_text)(&storage_page.kernel, storage_page.specimen, storage_page.text);
            (void)snprintf(storage_page.action, sizeof storage_page.action, "same borrowed pointer rewritten");
            break;
        case COLLAPSE:
            ++storage_page.collapses;
            rc = rmgui_layout_set_preferred_size(&storage_page.kernel, storage_page.specimen,
                dpx(storage_page.collapses & 1 ? 164 : 96), dpx(30));
            if (rc == 0)
                rc = rmgui_layout_set_preferred_size(&storage_page.kernel, storage_page.specimen + 1,
                    dpx(storage_page.collapses & 1 ? 200 : 140), dpx(22));
            (void)snprintf(storage_page.action, sizeof storage_page.action, "two separated width changes");
            break;
        default:
            (void)snprintf(storage_page.action, sizeof storage_page.action, "unchanged arrange: zero damage");
            break;
        }
        storage_page.result = rc;
        /* reset_probe already published the initial damage. */
        if (cell != CAPACITY && arrange_probe() != 0)
            note_diagnostic("layout storage exhibit refused arrangement");
    }
    return result.consumed;
}

static void line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                  int row, const char *text)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
        node->rect.x + dpx(6), node->rect.y + dpx(6 + 22 * row), text, strlen(text),
        body_px(), g.style.colors.text);
}

static void storage_paint(rmgui_target_t *target, int prepare, size_t index,
                           const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (cell == VIEWPORT) {
        paint_scroll_default(target, prepare,
            rmgui_layout_scroll_state(&g.kernel, storage_page.scroll), node->clip, &g.style);
        return;
    }
    if (cell >= 0 && cell < CONTROL_COUNT) {
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, storage_page.buttons[cell].states, &style) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &style, node->rect, node->clip, captions[cell]);
        return;
    }
    if (cell == CANVAS) {
        const rmgui_layout_t *k = &storage_page.kernel;
        const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(k);
        char text[160];
        rmgui_rect_t clip = rmgui_rect_intersect(node->rect, node->clip);
        int x = node->rect.x + dpx(6), y = node->rect.y + dpx(98);
        showcase_rmgui_draw_fill_rect(target, prepare, clip, g.style.colors.background);
        (void)snprintf(text, sizeof text, "%zu / %zu nodes; storage %zu bytes; rc %d",
            k->node_count, k->node_capacity, storage_page.large ? sizeof roomy : sizeof compact, storage_page.result);
        line(target, prepare, node, 0, text);
        (void)snprintf(text, sizeof text, "damage=%zu collapsed=%u generation=%llu", k->damage_count,
            k->damage_collapsed, (unsigned long long)(snapshot ? snapshot->generation : 0));
        line(target, prepare, node, 1, text);
        line(target, prepare, node, 2, storage_page.action);
        if (snapshot) {
            for (size_t i = 1; i < snapshot->paint_count; ++i) {
                const rmgui_layout_snapshot_node_t *item = &snapshot->nodes[snapshot->paint_order[i]];
                rmgui_rect_t rect = item->rect;
                rect.x += x; rect.y += y;
                showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(rect, clip),
                    (rmgui_color_t){(uint8_t)(item->id * 47), 110, 170, 255});
                if (item->id == 2)
                    showcase_rmgui_paint_text(target, prepare, &g.font, rect, clip, rect.x, rect.y,
                        storage_page.text, strlen(storage_page.text), body_px(), g.style.colors.text);
            }
        }
        for (size_t i = 0; i < k->damage_count; ++i) {
            rmgui_rect_t rect = k->damage[i];
            rect.x += x; rect.y += y;
            showcase_rmgui_draw_rect(target, prepare, rmgui_rect_intersect(rect, clip),
                (rmgui_color_t){240, 65, 60, 255});
        }
    }
}

static int storage_hotspots(void)
{
    static char state[256];
    (void)snprintf(state, sizeof state,
        "nodes=%zu capacity=%zu damage=%zu collapsed=%u rc=%d preserved=%d hidden=%d text=%s action=%s",
        storage_page.kernel.node_count, storage_page.kernel.node_capacity,
        storage_page.kernel.damage_count, storage_page.kernel.damage_collapsed,
        storage_page.result, storage_page.output_preserved, storage_page.hidden,
        storage_page.text, storage_page.action);
    if (push_hotspot("storage-state", state, g.page, node_rect(storage_page.viewport)) != 0)
        return -1;
    for (int i = 0; i < CONTROL_COUNT; ++i)
        if (push_hotspot(hotspot_names[i], captions[i], g.page, node_rect(storage_page.controls[i])) != 0)
            return -1;
    return push_hotspot("storage-scroll", "Layout storage viewport", g.page, node_rect(storage_page.viewport));
}

static void storage_leave(void)
{
    memset(storage_page.buttons, 0, sizeof storage_page.buttons);
}

const page_hooks_t LAYOUT_STORAGE_PAGE = {
    build_storage, storage_paint, storage_event, storage_hotspots, storage_leave, NULL, NULL, NULL
};
