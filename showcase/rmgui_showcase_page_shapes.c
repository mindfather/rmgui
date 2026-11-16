/* Shaped BUTTON nodes, element input, and the kernel's published hit map. */
#include "rmgui_showcase_topics.h"

#include <stdio.h>
#include <string.h>

#define SHAPES 4
#define FACE_W 160
#define FACE_H 112
#define MASK_SCALE 4
#define GRID_W 8
#define GRID_H 6
#define GRID_CELLS (GRID_W * GRID_H)
enum { CELL_MODE = SHAPES, CELL_DISABLED, CELL_MAP = 16, CELL_VIEWPORT = 32,
       CONTAINERS = 64 };

static const char *const NAMES[SHAPES] = {"rounded", "ellipse", "hexagon", "star"};
static const char *const CAPTIONS[SHAPES] = {
    "rmgui_mask_rounded_rect\nrmgui_mask_fill",
    "rmgui_mask_ellipse\nrmgui_fb_blit_shaped",
    "rmgui_mask_polygon\nrmgui_mask_fill",
    "rmgui_mask_from_alpha\nrmgui_fb_blit_shaped"};
static struct {
    /* Immutable for the showcase lifetime, including old layout generations. */
    rmgui_mask_t masks[SHAPES];
    rmgui_fb_t scratch;
    rmgui_button_t buttons[SHAPES + 2];
    size_t nodes[SHAPES + 2];
    size_t viewport_node;
    uint32_t viewport_scroll;
    unsigned counters[SHAPES];
    int allocated, entered, rect_hits, disabled;
    char receipts[SHAPES][RMGUI_SHOWCASE_LINE_CAP];
} sh;

static rmgui_draw_point_t point(int x, int y)
{
    return (rmgui_draw_point_t){x * MASK_SCALE * 65536, y * MASK_SCALE * 65536};
}

static int make_star(rmgui_mask_t *mask)
{
    static const int inner[5][2] = {{63,40}, {97,40}, {111,65}, {80,82}, {49,65}};
    static const int outer[5][2] = {{80,4}, {152,42}, {125,108}, {35,108}, {8,42}};
    rmgui_draw_point_t pts[5];
    rmgui_mask_t core = {0};
    rmgui_fb_t fb = {0};
    rmgui_rect_t r = {0, 0, mask->width, mask->height};
    rmgui_color_t white = {255,255,255,255};
    int i, status = -1;

    if (SHOW(rmgui_mask_alloc)(&core, mask->width, mask->height) != 0)
        return -1;
    if (rmgui_fb_alloc(&fb, mask->width, mask->height) != 0)
        goto done;
    for (i = 0; i < 5; ++i)
        pts[i] = point(inner[i][0], inner[i][1]);
    if (SHOW(rmgui_mask_polygon)(&core, pts, 5) != 0)
        goto done;
    SHOW(rmgui_mask_fill)(&fb, r, r, &core, white);
    for (i = 0; i < 5; ++i) {
        pts[0] = point(80, 60);
        pts[1] = point(inner[i][0], inner[i][1]);
        pts[2] = point(outer[i][0], outer[i][1]);
        pts[3] = point(inner[(i + 1) % 5][0], inner[(i + 1) % 5][1]);
        rmgui_draw_aa_polygon(&fb, r, pts, 4, white, RMGUI_DRAW_MODE_OVER);
    }
    status = SHOW(rmgui_mask_from_alpha)(mask, &fb);
done:
    rmgui_fb_free(&fb);
    SHOW(rmgui_mask_free)(&core);
    return status;
}

void shapes_shutdown(void)
{
    int i;
    for (i = 0; i < SHAPES; ++i)
        SHOW(rmgui_mask_free)(&sh.masks[i]);
    rmgui_fb_free(&sh.scratch);
    memset(&sh, 0, sizeof sh);
}

static int allocate_masks(void)
{
    static const int hex[6][2] = {{40,0}, {120,0}, {160,56}, {120,112}, {40,112}, {0,56}};
    rmgui_draw_point_t pts[6];
    int i;
    if (sh.allocated)
        return 0;
    for (i = 0; i < SHAPES; ++i) {
        if (SHOW(rmgui_mask_alloc)(&sh.masks[i], FACE_W * (i == 0 ? 1 : MASK_SCALE),
                                  FACE_H * (i == 0 ? 1 : MASK_SCALE)) != 0)
            goto fail;
    }
    for (i = 0; i < 6; ++i)
        pts[i] = point(hex[i][0], hex[i][1]);
    if (SHOW(rmgui_mask_rounded_rect)(&sh.masks[0], 48) != 0 ||
        SHOW(rmgui_mask_ellipse)(&sh.masks[1]) != 0 ||
        SHOW(rmgui_mask_polygon)(&sh.masks[2], pts, 6) != 0 ||
        make_star(&sh.masks[3]) != 0)
        goto fail;
    sh.allocated = 1;
    return 0;
fail:
    shapes_shutdown();
    return -1;
}

static int button(int parent, int cell, const char *label)
{
    rmgui_layout_node_t n = node_new(node_id(TAG_TOPIC_SHAPES, (unsigned)cell),
                                    RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;
    rmgui_size_t size;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    size = rmgui_button_measure(&g.font, &rs, label, 0);
    n.preferred_w = cell < SHAPES ? dpx(FACE_W) : size.w;
    n.preferred_h = cell < SHAPES ? dpx(FACE_H) : size.h;
    n.focusable = 1;
    n.align_h = RMGUI_LAYOUT_ALIGN_CENTER;
    if (cell < SHAPES)
        n.shape = sh.rect_hits ? NULL : &sh.masks[cell];
    return exhibit_node(&n, parent, cell, &sh.nodes[cell]);
}

static int build_shapes(int parent)
{
    rmgui_layout_node_t row = node_new(node_id(TAG_TOPIC_SHAPES, CONTAINERS), RMGUI_LAYOUT_NODE_KIND_HBOX);
    size_t controls, faces;
    int i;
    if (allocate_masks() != 0 ||
        rmgui_fb_resize(&sh.scratch, dpx(FACE_W), dpx(FACE_H)) != 0)
        return -1;
    sh.entered = 1;
    if (add_paragraph(parent, "Every exhibit is painted by the library call its caption names. "
                      "Press and release inside the face to activate; drag through a transparent corner to cancel.",
                      -1, 1, 0, 0) != 0)
        return -1;
    row.gap = dpx(MARGIN);
    row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&row, parent, &controls) != 0 ||
        button((int)controls, CELL_MODE, "shape hits / rect hits") != 0 ||
        button((int)controls, CELL_DISABLED, "Disable shapes") != 0)
        return -1;
    row.id = node_id(TAG_TOPIC_SHAPES, CONTAINERS + 1);
    if (node_append(&row, parent, &faces) != 0)
        return -1;
    for (i = 0; i < SHAPES; ++i) {
        rmgui_layout_node_t col = node_new(node_id(TAG_TOPIC_SHAPES, CONTAINERS + 2u + (unsigned)i),
                                          RMGUI_LAYOUT_NODE_KIND_VBOX);
        rmgui_layout_node_t map = node_new(node_id(TAG_TOPIC_SHAPES, CELL_MAP + (unsigned)i),
                                          RMGUI_LAYOUT_NODE_KIND_FIXED);
        size_t column;
        col.preferred_w = dpx(260);
        col.gap = dpx(ROW_GAP);
        col.align = RMGUI_LAYOUT_ALIGN_CENTER;
        map.preferred_h = dpx(152);
        map.preferred_w = dpx(FACE_W);
        if (node_append(&col, (int)faces, &column) != 0 ||
            button((int)column, i, NAMES[i]) != 0 ||
            add_paragraph((int)column, CAPTIONS[i], -1, 1, dpx(260), 0) != 0 ||
            exhibit_node(&map, (int)column, CELL_MAP + i, NULL) != 0)
            return -1;
    }
    return add_paragraph(parent,
        "Hit map: accent = this BUTTON; muted = fall-through. Each cell samples rmgui_layout_hit_test. "
        "The toggle updates node.shape with rmgui_layout_update; painting keeps the same silhouette. "
        "rmgui_input_shape filters pointer input before rmgui_button_input. "
        "rmgui_mask_sample supplies coverage; rmgui_mask_hit compares it with RMGUI_MASK_HIT_MIN (128). "
        "rmgui_layout_contains checks the published node. rmgui_mask_alloc / rmgui_mask_free own the masks. "
        "Tab shows focus; Disable shapes shows refusal.",
        -1, 1, 0, 0);
}

static int build_shapes_topic(int parent)
{
    rmgui_layout_node_t viewport = node_new(node_id(TAG_TOPIC_SHAPES, CELL_VIEWPORT),
                                            RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_layout_node_t body = node_new(node_id(TAG_TOPIC_SHAPES, CONTAINERS - 1u),
                                        RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_scroll_t scroll = {0};
    size_t body_index;
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll,
                                    &sh.viewport_scroll) != 0)
        return -1;
    viewport.scroll = sh.viewport_scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    body.gap = dpx(ROW_GAP);
    body.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&viewport, parent, CELL_VIEWPORT, &sh.viewport_node) != 0 ||
        node_append(&body, (int)sh.viewport_node, &body_index) != 0)
        return -1;
    return build_shapes((int)body_index);
}

static void text(rmgui_target_t *target, int prepare, rmgui_rect_t r, rmgui_rect_t clip, int y, const char *label, rmgui_color_t color)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, r, clip, r.x, y, label, strlen(label), body_px(), color);
}

/* Both the raster and the receipt use the kernel query, never a mask verdict. */
static void hit_map(rmgui_target_t *target, int prepare, int cell, const rmgui_layout_snapshot_node_t *map, int paint)
{
    const rmgui_layout_snapshot_node_t *face = rmgui_layout_snapshot_node(&g.kernel, sh.nodes[cell]);
    char hits[GRID_CELLS + 1], mask[GRID_CELLS + 1], contains[GRID_CELLS + 1];
    int col, row, k = 0;
    rmgui_rect_t r;
    if (face == NULL)
        return;
    r = face->rect;
    for (row = 0; row < GRID_H; ++row) {
        for (col = 0; col < GRID_W; ++col) {
            int x = r.x + (2 * col + 1) * r.w / (2 * GRID_W);
            int y = r.y + (2 * row + 1) * r.h / (2 * GRID_H);
            size_t hit = 0;
            int verdict = rmgui_layout_hit_test(&g.kernel, x, y, &hit) == 0 && hit == sh.nodes[cell];
            hits[k] = (char)('0' + verdict);
            mask[k] = (char)('0' + SHOW(rmgui_mask_hit)(&sh.masks[cell], r, x, y));
            contains[k++] = (char)('0' + SHOW(rmgui_layout_contains)(face, x, y));
            if (paint) {
                rmgui_rect_t dot = {map->rect.x + col * dpx(20), map->rect.y + dpx(50) + row * dpx(16),
                                    dpx(17), dpx(13)};
                showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(dot, map->clip),
                    verdict ? g.style.colors.accent : g.style.colors.border);
            }
        }
    }
    hits[k] = mask[k] = contains[k] = '\0';
    (void)snprintf(sh.receipts[cell], sizeof sh.receipts[cell],
        "shape=%s mode=%s count=%u states=%u rect=%d,%d,%d,%d grid=%dx%d hits=%s mask=%s contains=%s coverage=%u threshold=%d",
        NAMES[cell], sh.rect_hits ? "rect" : "shape", sh.counters[cell], sh.buttons[cell].states,
        r.x, r.y, r.w, r.h, GRID_W, GRID_H, hits, mask, contains,
        (unsigned)SHOW(rmgui_mask_sample)(&sh.masks[cell], r, r.x + r.w / 2, r.y + r.h / 2),
        SHOW(RMGUI_MASK_HIT_MIN));
    if (paint) {
        char line[80];
        (void)snprintf(line, sizeof line, "activations: %u", sh.counters[cell]);
        text(target, prepare, map->rect, map->clip, map->rect.y, line, g.style.colors.text);
        (void)snprintf(line, sizeof line, "%s hits", sh.rect_hits ? "rectangle" : "shape");
        text(target, prepare, map->rect, map->clip, map->rect.y + dpx(24), line, g.style.colors.text_muted);
    }
}

static void paint_shapes(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t r = node->rect;
    (void)index;
    if (!node->visible)
        return;
    if (cell == CELL_VIEWPORT) {
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, sh.viewport_scroll),
                             node->clip, &g.style);
        return;
    }
    if (cell >= CELL_MAP && cell < CELL_MAP + SHAPES) {
        hit_map(target, prepare, cell - CELL_MAP, node, 1);
        return;
    }
    if (cell < 0 || cell > CELL_DISABLED ||
        resolve(RMGUI_STYLE_CLASS_BUTTON, sh.buttons[cell].states, &rs) != 0)
        return;
    if (cell >= SHAPES) {
        showcase_rmgui_button_paint(target, prepare, &g.font, &rs, r, node->clip,
            cell == CELL_MODE ? (sh.rect_hits ? "rect hits" : "shape hits") :
                               (sh.disabled ? "Enable shapes" : "Disable shapes"));
        return;
    }
    ((void)SHOW(rmgui_mask_fill), showcase_rmgui_mask_fill)(target, prepare, r, node->clip, &sh.masks[cell], rs.border);
    r = inset(r, dpx(2));
    if (cell == 1 || cell == 3) {
        if (prepare) {
            showcase_rmgui_button_paint(target, 1, &g.font, &rs, r, node->clip, NAMES[cell]);
        } else if (target->kind == RMGUI_TARGET_RECORD) {
            const rmgui_layer_transform_t identity = RMGUI_LAYER_IDENTITY;
            if (show_scope_surface_begin(target, r, node->clip, &identity, NULL) != 0)
                return;
            showcase_rmgui_button_paint(target, 0, &g.font, &rs, r, r, NAMES[cell]);
            show_scope_mask_end(target, &sh.masks[cell], (rmgui_color_t){255,255,255,255});
        } else {
            rmgui_rect_t src = {0, 0, r.w, r.h};
            rmgui_fb_clear(&sh.scratch, (rmgui_color_t){0,0,0,0});
            rmgui_button_paint(&sh.scratch, &g.font, &rs, src, src, NAMES[cell]);
            if (cell == 3) {
                rmgui_target_t source = rmgui_target_cpu(&sh.scratch);
                if (SHOW(rmgui_fb_composite_stream_to)(target, &source, src, r,
                        node->clip, r, 0, &sh.masks[cell], r, 0,
                        (rmgui_color_t){255,255,255,255}) != 0)
                    note_diagnostic("shaped button composite refused");
            } else {
                ((void)SHOW(rmgui_fb_blit_shaped), showcase_rmgui_fb_blit_shaped)(target, 0, &sh.scratch, src, r, node->clip,
                                          &sh.masks[cell], (rmgui_color_t){255,255,255,255});
            }
        }
    } else {
        int width = rmgui_font_measure(&g.font, NAMES[cell], strlen(NAMES[cell]), body_px());
        int height = rmgui_font_line_height(body_px());
        rmgui_rect_t label = {r.x + (r.w - width) / 2, r.y + (r.h - height) / 2, width, height};
        ((void)SHOW(rmgui_mask_fill), showcase_rmgui_mask_fill)(target, prepare, r, node->clip, &sh.masks[cell], rs.background);
        if (sh.disabled)
            ((void)SHOW(rmgui_mask_fill), showcase_rmgui_mask_fill)(target, prepare, r, node->clip, &sh.masks[cell], rs.overlay_disabled);
        text(target, prepare, label, node->clip, label.y, NAMES[cell], sh.disabled ? rs.text_disabled : rs.text);
    }
}

static int update_shapes(void)
{
    int i;
    for (i = 0; i < SHAPES; ++i) {
        rmgui_layout_node_t n = node_declared(sh.nodes[i]);
        n.shape = sh.rect_hits ? NULL : &sh.masks[i];
        if (rmgui_layout_update(&g.kernel, sh.nodes[i], &n) != 0) {
            note_diagnostic("shape hit-mode update refused");
            return -1;
        }
    }
    return 0;
}

static int event_shapes(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_t filtered;
    rmgui_input_result_t result;
    int i;
    if (in->kind == RMGUI_INPUT_KIND_WHEEL || cell == CELL_VIEWPORT) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, sh.viewport_scroll), in);
        note_result("shapes-scroll", result);
        return result.consumed;
    }
    if (cell < 0 || cell > CELL_DISABLED)
        return 0;
    SHOW(rmgui_input_shape)(cell < SHAPES && !sh.rect_hits ? &sh.masks[cell] : NULL,
                            node_rect(index), in, &filtered);
    result = rmgui_button_input(&sh.buttons[cell], node_rect(index), &filtered);
    note_result(cell < SHAPES ? NAMES[cell] : cell == CELL_MODE ? "hit-mode" : "shape-disabled", result);
    if (result.kind != RMGUI_INPUT_RESULT_ACTIVATE)
        return result.consumed;
    if (cell < SHAPES) {
        ++sh.counters[cell];
        emit_value("activate", "shape=%s count=%u", NAMES[cell], sh.counters[cell]);
    } else if (cell == CELL_MODE) {
        sh.rect_hits = !sh.rect_hits;
        if (update_shapes() != 0)
            sh.rect_hits = !sh.rect_hits;
    } else {
        sh.disabled = !sh.disabled;
        for (i = 0; i < SHAPES; ++i) {
            if (sh.disabled)
                sh.buttons[i].states |= RMGUI_STYLE_STATE_DISABLED;
            else
                sh.buttons[i].states &= (uint8_t)~RMGUI_STYLE_STATE_DISABLED;
        }
    }
    return 1;
}

static int hotspots_shapes(void)
{
    rmgui_target_t cpu_target = rmgui_target_cpu(&g.fb);
    rmgui_target_t *target = &cpu_target;
    int prepare = 0;

    int i;
    for (i = 0; i < SHAPES; ++i) {
        if (push_hotspot("shape", NAMES[i], g.page, node_rect(sh.nodes[i])) != 0)
            return -1;
        hit_map(target, prepare, i, NULL, 0);
    }
    if (push_hotspot("hit-mode", "hit-mode", g.page, node_rect(sh.nodes[CELL_MODE])) != 0 ||
        push_hotspot("shape-disabled", "shape-disabled", g.page, node_rect(sh.nodes[CELL_DISABLED])) != 0 ||
        push_hotspot("shapes-scroll", "shapes-scroll", g.page, node_rect(sh.viewport_node)) != 0)
        return -1;
    return 0;
}

static void leave_shapes(void)
{
    rmgui_scroll_t *scroll = sh.entered
                                ? rmgui_layout_scroll_state(&g.kernel, sh.viewport_scroll) : NULL;

    if (scroll != NULL) {
        scroll->vertical.dragging = 0;
        scroll->offset_y = 0;
    }

    rmgui_fb_free(&sh.scratch);
    memset(sh.buttons, 0, sizeof sh.buttons);
    memset(sh.counters, 0, sizeof sh.counters);
    sh.entered = sh.rect_hits = sh.disabled = 0;
}

int rmgui_showcase_shapes_count(void)
{
    return g.ready && sh.entered ? SHAPES : 0;
}

const char *rmgui_showcase_shapes_line(int index)
{
    return index >= 0 && index < rmgui_showcase_shapes_count() ? sh.receipts[index] : "";
}

const page_hooks_t SHAPES_TOPIC = {build_shapes_topic, paint_shapes, event_shapes,
                                  hotspots_shapes, leave_shapes, NULL, NULL, NULL};
