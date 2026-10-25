/* TASKBAR: caller-owned GLB poses, badge quads and CPU cel paint. */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_assets.h"
#include <rmgui/mesh.h>
#include <rmgui/mesh_paint.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ICONS = 5, CELL_PREVIEW = 5, CELL_INFO, CELL_BAR, CELL_SIZE, CELLS = CELL_SIZE + 3 };
static const char *const ICON_NAMES[ICONS] = {"start", "volume", "bell", "bug", "gear"};
static const char *const ICON_HOT[ICONS] = {"taskbar-start", "taskbar-volume", "taskbar-bell", "taskbar-bug", "taskbar-gear"};
static const char *const SIZE_NAMES[3] = {"32 px", "48 px", "64 px"};
static const int SIZES[3] = {32, 48, 64};
static const named_t RESULTS[] = {
    NAMED(RMGUI_MESH_OK), NAMED(RMGUI_MESH_INVALID), NAMED(RMGUI_MESH_UNSUPPORTED),
    NAMED(RMGUI_MESH_LIMIT), NAMED(RMGUI_MESH_ARGUMENT), NAMED(RMGUI_MESH_STORAGE), NAMED(RMGUI_MESH_MEMORY)};
static const named_t PATHS[] = {
    NAMED(RMGUI_MESH_TRANSLATION), NAMED(RMGUI_MESH_ROTATION), NAMED(RMGUI_MESH_SCALE)};
static const limit_t BUDGETS[] = {
    LIMIT(RMGUI_MESH_MAX_BYTES), LIMIT(RMGUI_MESH_MAX_NODES), LIMIT(RMGUI_MESH_MAX_PRIMITIVES),
    LIMIT(RMGUI_MESH_MAX_MATERIALS), LIMIT(RMGUI_MESH_MAX_TRIANGLES), LIMIT(RMGUI_MESH_MAX_VERTICES),
    LIMIT(RMGUI_MESH_MAX_CHANNELS), LIMIT(RMGUI_MESH_MAX_KEYS), LIMIT(RMGUI_MESH_NAME_SIZE), LIMIT(RMGUI_MESH_MAX_DIMENSION)};
static struct {
    rmgui_mesh_model_t models[ICONS];
    rmgui_mesh_instance_t poses[ICONS];
    rmgui_button_t buttons[ICONS];
    rmgui_choice_t size;
    void *scratch;
    size_t scratch_bytes, embedded_bytes;
    size_t nodes[CELLS];
    int loaded, selected, size_index, count, active;
    uint32_t started_ms;
    int paint_result;
} tb = {.size_index = 1, .count = 12, .active = -1};

static const rmgui_layout_snapshot_node_t *cell_node(int cell)
{
    return rmgui_layout_snapshot_node(&g.kernel, tb.nodes[cell]);
}

static int active_icon(void)
{
    int i;
    for (i = 0; i < ICONS; ++i)
        if (tb.buttons[i].states & RMGUI_STYLE_STATE_HOVER)
            return i;
    for (i = 0; i < ICONS; ++i)
        if (tb.buttons[i].states & RMGUI_STYLE_STATE_FOCUSED)
            return i;
    return -1;
}

static void update_active(void)
{
    int active = active_icon();
    if (active == tb.active)
        return;
    tb.active = active;
    tb.started_ms = g.clock_ms;
    if (active >= 0)
        tb.selected = active;
}

static void leave_taskbar(void)
{
    int i;
    for (i = 0; i < ICONS; ++i)
        SHOW(rmgui_mesh_release)(&tb.models[i]);
    free(tb.scratch);
    tb.scratch = NULL;
    tb.scratch_bytes = 0;
    tb.loaded = 0;
    tb.active = -1;
    memset(tb.buttons, 0, sizeof tb.buttons);
}


void taskbar_shutdown(void)
{
    leave_taskbar();
    memset(&tb, 0, sizeof tb);
    tb.size_index = 1;
    tb.count = 12;
    tb.active = -1;
}
static int load_models(void)
{
    int i;
    if (tb.loaded)
        return 0;
    tb.embedded_bytes = 0;
    for (i = 0; i < ICONS; ++i) {
        showcase_asset_t asset = showcase_mesh_asset((size_t)i);
        size_t measured = 0;
        SHOW(rmgui_mesh_release)(&tb.models[i]);
        if (SHOW(rmgui_mesh_measure)(asset.bytes, asset.length, &measured) != RMGUI_MESH_OK ||
            SHOW(rmgui_mesh_load)(&tb.models[i], measured, asset.bytes, asset.length) != RMGUI_MESH_OK ||
            SHOW(rmgui_mesh_instance_init)(&tb.poses[i], &tb.models[i]) != RMGUI_MESH_OK)
            goto fail;
        tb.embedded_bytes += asset.length;
    }
    {
        int badge = SHOW(rmgui_mesh_node_find)(&tb.models[2], "NotificationBadge");
        if (SHOW(rmgui_mesh_visible)(&tb.poses[2], badge, tb.count != 0) != RMGUI_MESH_OK ||
            SHOW(rmgui_mesh_badge)(&tb.poses[2], tb.count) != RMGUI_MESH_OK)
            goto fail;
    }
    tb.scratch_bytes = SHOW(rmgui_mesh_scratch_size)(dpx(256), dpx(256), 2);
    tb.scratch = malloc(tb.scratch_bytes);
    if (tb.scratch_bytes == 0 || tb.scratch == NULL)
        goto fail;
    if (rmgui_choice_init(&tb.size, RMGUI_CHOICE_KIND_RADIO, 3, 1u << tb.size_index) != 0)
        goto fail;
    tb.loaded = 1;
    return 0;
fail:
    leave_taskbar();
    note_diagnostic("TASKBAR could not load its embedded GLBs or allocate cel scratch");
    return -1;
}

static int append_cell(int parent, int cell, rmgui_layout_node_kind_t kind, int w, int h, int focusable)
{
    rmgui_layout_node_t n = node_new(node_id(TAG_EXHIBIT, (unsigned)cell), kind);
    n.preferred_w = dpx(w);
    n.preferred_h = dpx(h);
    n.min_w = 0;
    n.min_h = dpx(h);
    n.focusable = focusable;
    return exhibit_node(&n, parent, cell, &tb.nodes[cell]);
}

static int build_taskbar(int parent)
{
    size_t choices, preview, details;
    rmgui_layout_node_t row;
    int i, size = SIZES[tb.size_index];
    if (load_models() != 0)
        return -1;
    if (add_paragraph(parent, "CPU cel icons · hover or focus to animate · click bell +1, Shift-click or right-click -1 (0–99)", -1, 0, 0, 0) != 0)
        return -1;
    row = node_new(node_id(TAG_EXHIBIT, 100), RMGUI_LAYOUT_NODE_KIND_HBOX);
    row.gap = dpx(16);
    if (node_append(&row, parent, &preview) != 0 ||
        append_cell((int)preview, CELL_PREVIEW, RMGUI_LAYOUT_NODE_KIND_FIXED, 256, 256, 0) != 0)
        return -1;
    row = node_new(node_id(TAG_EXHIBIT, 101), RMGUI_LAYOUT_NODE_KIND_VBOX);
    row.gap = dpx(6);
    row.min_w = 0;
    row.flex = 1;
    if (node_append(&row, (int)preview, &details) != 0)
        return -1;
    row = node_new(node_id(TAG_EXHIBIT, 102), RMGUI_LAYOUT_NODE_KIND_HBOX);
    row.gap = dpx(12);
    if (node_append(&row, (int)details, &choices) != 0)
        return -1;
    for (i = 0; i < 3; ++i)
        if (append_cell((int)choices, CELL_SIZE + i, RMGUI_LAYOUT_NODE_KIND_FIXED, 100, 30, 1) != 0)
            return -1;
    if (append_cell((int)details, CELL_INFO, RMGUI_LAYOUT_NODE_KIND_FIXED, 700, 216, 0) != 0)
        return -1;
    row = node_new(node_id(TAG_EXHIBIT, CELL_BAR), RMGUI_LAYOUT_NODE_KIND_HBOX);
    row.preferred_h = row.min_h = dpx(size + 16);
    row.gap = dpx(8);
    row.pad_l = row.pad_r = row.pad_t = row.pad_b = dpx(8);
    if (exhibit_node(&row, parent, CELL_BAR, &tb.nodes[CELL_BAR]) != 0)
        return -1;
    for (i = 0; i < ICONS; ++i)
        if (append_cell((int)tb.nodes[CELL_BAR], i, RMGUI_LAYOUT_NODE_KIND_FIXED, size, size, 1) != 0)
            return -1;
    return 0;
}

static void paint_mesh(const rmgui_layout_snapshot_node_t *node, int icon)
{
    rmgui_mesh_camera_t camera = SHOW(rmgui_mesh_camera_default)();
    rmgui_mesh_style_t style = icon == 0 ? SHOW(rmgui_mesh_style_start_orb)(tb.active == 0) : SHOW(rmgui_mesh_style_default)();
    float seconds = icon == tb.active && icon >= 2 ? (float)(g.clock_ms - tb.started_ms) / 1000.0f : 0;
    tb.paint_result = SHOW(rmgui_mesh_sample)(&tb.poses[icon], seconds, 1);
    if (tb.paint_result == RMGUI_MESH_OK)
        tb.paint_result = SHOW(rmgui_mesh_paint)(&g.fb, node->rect, node->clip, &tb.poses[icon], &camera, &style, tb.scratch, tb.scratch_bytes);
    if (tb.paint_result != RMGUI_MESH_OK)
        note_diagnostic("TASKBAR cel painter refused its pose or scratch");
}

static void line(const rmgui_layout_snapshot_node_t *node, int row, const char *text)
{
    int height = rmgui_font_line_height(body_px());
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
        node->rect.y + row * height, text, strlen(text), body_px(), g.style.colors.text);
}

static void paint_info(const rmgui_layout_snapshot_node_t *node)
{
    char text[256];
    const rmgui_mesh_model_t *m = &tb.models[tb.selected];
    int i;
    (void)snprintf(text, sizeof text, "%s · 256 px preview · %d px strip · count %d", ICON_NAMES[tb.selected], SIZES[tb.size_index], tb.count);
    line(node, 0, text);
    (void)snprintf(text, sizeof text, "nodes %u · triangles %u · Hover %.1f s · %s", m->node_count, m->triangle_count, (double)m->duration, tb.active >= 2 ? "playing" : "rest");
    line(node, 1, text);
    (void)snprintf(text, sizeof text, "GLBs %zu bytes · scratch %zu bytes · caller-owned poses", tb.embedded_bytes, tb.scratch_bytes);
    line(node, 2, text);
    line(node, 3, "Emerald glass: CPU stand-in; no volumetric clouds.");
    for (i = 0; i < 10; i += 2) {
        const limit_t *a = &BUDGETS[i], *b = &BUDGETS[i + 1];
        (void)snprintf(text, sizeof text, "%s=%lld  %s=%lld", a->name + 11, a->value, b->name + 11, b->value);
        line(node, 4 + i / 2, text);
    }
    line(node, 9, "Paths: TRANSLATION / ROTATION / SCALE");
    line(node, 10, "Results: OK 0 · INVALID -1 · UNSUPPORTED -2 · LIMIT -3");
    line(node, 11, "ARGUMENT -4 · STORAGE -5 · MEMORY -6");
    if (rect_inside(node->rect, node->clip)) {
        for (i = 0; i < 10; ++i)
            exhibit(BUDGETS[i].name);
        for (i = 0; i < 3; ++i)
            (void)named(PATHS, NAMES_COUNT(PATHS), PATHS[i].value);
        for (i = 0; i < 7; ++i)
            (void)named(RESULTS, NAMES_COUNT(RESULTS), RESULTS[i].value);
    }
}

static void paint_taskbar(size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs;
    (void)index;
    update_active();
    if (cell == CELL_BAR) {
        rmgui_desktop_style_resolved_t desktop;
        if (rmgui_style_resolve_desktop(&g.style, g.scale_percent, &desktop) == 0) {
            rmgui_rect_t band = rmgui_rect_intersect(node->rect, node->clip);
            int skip = band.y - node->rect.y;
            rmgui_draw_vgrad_stop_t stops[4] = {
                { -skip, desktop.taskbar_highlight }, {1 - skip, desktop.taskbar_top},
                {node->rect.h / 2 - skip, desktop.taskbar_middle},
                {node->rect.h - 1 - skip, desktop.taskbar_bottom}};
            rmgui_draw_vgrad(&g.fb, band, stops, 4);
        }
    } else if (cell < ICONS) {
        rmgui_style_states_t states = tb.buttons[cell].states;
        if (cell == tb.selected)
            states |= RMGUI_STYLE_STATE_SELECTED;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, states, &rs) == 0)
            rmgui_button_paint(&g.fb, &g.font, &rs, node->rect, node->clip, "");
        paint_mesh(node, cell);
    } else if (cell == CELL_PREVIEW) {
        rmgui_draw_fill_rect(&g.fb, rmgui_rect_intersect(node->rect, node->clip), g.style.colors.panel);
        paint_mesh(node, tb.selected);
    } else if (cell == CELL_INFO) {
        paint_info(node);
    } else if (cell >= CELL_SIZE) {
        unsigned option = (unsigned)(cell - CELL_SIZE);
        if (resolve(RMGUI_STYLE_CLASS_CHOICE, rmgui_choice_states(&tb.size, option), &rs) == 0)
            rmgui_choice_paint(&g.fb, &g.font, &rs, g.scale_percent, node->rect, node->clip, RMGUI_CHOICE_KIND_RADIO, SIZE_NAMES[option]);
    }
}

static void change_count(int delta)
{
    int count = tb.count + delta;
    tb.count = count < 0 ? 0 : count > 99 ? 99 : count;
    if (SHOW(rmgui_mesh_badge)(&tb.poses[2], tb.count) != RMGUI_MESH_OK)
        note_diagnostic("TASKBAR badge nodes refused the notification count");
    emit_value("notifications", "%d", tb.count);
}

static int taskbar_event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t result;
    if (cell >= CELL_SIZE) {
        rmgui_rect_t options[3];
        int i;
        for (i = 0; i < 3; ++i)
            options[i] = cell_node(CELL_SIZE + i)->rect;
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN)
            tb.size.focus = (uint8_t)(cell - CELL_SIZE);
        result = rmgui_choice_input(&tb.size, options, in);
        if (result.kind == RMGUI_INPUT_RESULT_CHANGE) {
            tb.size_index = result.value;
            g.structure_dirty = 1;
            emit_value("icon-size", "%d", SIZES[tb.size_index]);
        }
        note_result("taskbar-size", result);
        return result.consumed;
    }
    if (cell >= ICONS)
        return 0;
    result = rmgui_button_input(&tb.buttons[cell], node_rect(index), in);
    note_result(ICON_HOT[cell], result);
    if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
        tb.selected = cell;
        if (cell == 2)
            change_count((in->kind == RMGUI_INPUT_KIND_KEY ? in->u.key.mods : g.pointer_mods) & RMGUI_INPUT_MOD_SHIFT ? -1 : 1);
    }
    update_active();
    return result.consumed;
}

static unsigned advance_taskbar(uint16_t dt_ms)
{
    (void)dt_ms;
    update_active();
    return tb.active >= 2 ? 1 : 0;
}

static int context_taskbar(int x, int y)
{
    const rmgui_layout_snapshot_node_t *bell = cell_node(2);
    if (!rmgui_layout_contains(bell, x, y))
        return 0;
    change_count(-1);
    return 1;
}

static int taskbar_hotspots(void)
{
    static char info[256];
    static const char *const size_hot[3] = {"taskbar-size-32", "taskbar-size-48", "taskbar-size-64"};
    int i;
    for (i = 0; i < ICONS; ++i)
        if (push_hotspot(ICON_HOT[i], ICON_NAMES[i], g.page, cell_node(i)->rect) != 0)
            return -1;
    for (i = 0; i < 3; ++i)
        if (push_hotspot(size_hot[i], SIZE_NAMES[i], g.page, cell_node(CELL_SIZE + i)->rect) != 0)
            return -1;
    (void)snprintf(info, sizeof info, "size=%d count=%d selected=%s active=%s elapsed=%llu result=%d bytes=%zu scratch=%zu", SIZES[tb.size_index], tb.count, ICON_NAMES[tb.selected], tb.active < 0 ? "none" : ICON_NAMES[tb.active], (unsigned long long)(tb.active < 0 ? 0 : g.clock_ms - tb.started_ms), tb.paint_result, tb.embedded_bytes, tb.scratch_bytes);
    return push_hotspot("taskbar-state", info, g.page, cell_node(CELL_PREVIEW)->rect);
}

const page_hooks_t TASKBAR_PAGE = {build_taskbar, paint_taskbar, taskbar_event, taskbar_hotspots, leave_taskbar, advance_taskbar, context_taskbar, NULL};
