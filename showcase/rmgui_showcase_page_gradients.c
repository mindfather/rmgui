/* Multi-stop linear, glossy-cap and radial gradient exhibits. */
#include "rmgui_showcase_topics.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static const char *const labels[5] = {
    "Horizontal / multi-stop", "Diagonal / reversed axis", "Alpha-stop glossy cap",
    "Radial / elliptical gel", "ADD / overlapping glow"
};
static const rmgui_gradient_stop_t spectrum[] = {
    {0, {34, 69, 180, 255}}, {19000, {42, 195, 205, 255}},
    {43000, {183, 65, 200, 255}}, {65535, {247, 153, 66, 255}}
};
static const rmgui_gradient_stop_t glossy[] = {
    {0, {255, 255, 255, 210}}, {21000, {235, 250, 255, 100}},
    {33000, {255, 0, 0, 0}}, {65535, {255, 0, 0, 0}}
};
static const rmgui_gradient_stop_t gel[] = {
    {0, {220, 250, 255, 235}}, {23000, {95, 200, 255, 160}},
    {65535, {0, 0, 0, 0}}
};
static const rmgui_gradient_stop_t glow[] = {
    {0, {60, 130, 255, 220}}, {27000, {65, 115, 255, 100}},
    {65535, {255, 0, 0, 0}}
};
static uint16_t viewport_scroll;
static size_t viewport_node;

static int32_t q16(int px)
{
    int64_t value = (int64_t)px * 65536;
    if (value < INT32_MIN) return INT32_MIN;
    if (value > INT32_MAX) return INT32_MAX;
    return (int32_t)value;
}

static rmgui_draw_point_t point(int x, int y)
{
    return (rmgui_draw_point_t){q16(x), q16(y)};
}

static int build(int parent)
{
    rmgui_layout_node_t viewport = node_new(node_id(TAG_TOPIC_GRADIENTS, 16),
                                             RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_layout_node_t row = node_new(node_id(TAG_TOPIC_GRADIENTS, 17),
                                        RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_scroll_t scroll = {0};
    size_t row_index;
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &viewport_scroll) != 0)
        return -1;
    viewport.scroll = viewport_scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    row.gap = dpx(ROW_GAP);
    row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    row.align = RMGUI_LAYOUT_ALIGN_START;
    if (add_paragraph(parent,
        "Pixel-centre sampling; premultiplied stop interpolation, then OVER or ADD. "
        "Transparent red endpoints leave no red fringe. Readouts sample the framebuffer.",
        -1, 1, 0, 0) != 0 ||
        exhibit_node(&viewport, parent, 16, &viewport_node) != 0 ||
        node_append(&row, (int)viewport_node, &row_index) != 0)
        return -1;
    for (int i = 0; i < 5; ++i) {
        rmgui_layout_node_t cell = node_new(node_id(TAG_TOPIC_GRADIENTS, (unsigned)i),
                                             RMGUI_LAYOUT_NODE_KIND_FIXED);
        cell.preferred_w = dpx(262);
        cell.preferred_h = dpx(190);
        if (exhibit_node(&cell, (int)row_index, i, NULL) != 0)
            return -1;
    }
    return 0;
}

static void text(rmgui_target_t *target, int prepare, rmgui_rect_t rect, rmgui_rect_t clip, int y, const char *label)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, rect, clip, rect.x + dpx(8), y,
                     label, strlen(label), body_px(), g.style.colors.text);
}

static int paint_swatch(rmgui_target_t *target, int prepare, rmgui_rect_t swatch,
    rmgui_rect_t clip, int cell)
{
    int result;
    if (cell < 3) {
        rmgui_draw_point_t a = point(swatch.x, swatch.y);
        rmgui_draw_point_t b = point(swatch.x + swatch.w, swatch.y);
        const rmgui_gradient_stop_t *stops = spectrum;
        if (cell == 1) {
            a = point(swatch.x + swatch.w, swatch.y);
            b = point(swatch.x, swatch.y + swatch.h);
        } else if (cell == 2) {
            b = point(swatch.x, swatch.y + swatch.h);
            stops = glossy;
        }
        return ((void)SHOW(rmgui_gradient_linear), showcase_rmgui_gradient_linear)(
            target, prepare, clip, swatch, a, b, stops, 4, RMGUI_DRAW_MODE_OVER);
    }
    rmgui_draw_point_t c = point(swatch.x + swatch.w / 3, swatch.y + swatch.h / 3);
    result = ((void)SHOW(rmgui_gradient_radial), showcase_rmgui_gradient_radial)(
        target, prepare, clip, swatch, c, q16(swatch.w * 2 / 3),
        q16(swatch.h * 2 / 3), cell == 3 ? gel : glow, 3,
        cell == 3 ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD);
    if (result == 0 && cell == 4) {
        c = point(swatch.x + swatch.w * 2 / 3, swatch.y + swatch.h * 2 / 3);
        result = ((void)SHOW(rmgui_gradient_radial), showcase_rmgui_gradient_radial)(
            target, prepare, clip, swatch, c, q16(swatch.w * 2 / 3),
            q16(swatch.h * 2 / 3), gel, 3, RMGUI_DRAW_MODE_ADD);
    }
    return result;
}

static void paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (!node->visible)
        return;
    if (cell == 16) {
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, viewport_scroll),
                             node->clip, &g.style);
        return;
    }
    if (cell < 0 || cell >= 5)
        return;
    rmgui_rect_t r = node->rect, clip = rmgui_rect_intersect(r, node->clip);
    rmgui_rect_t swatch = {r.x + dpx(8), r.y + dpx(32), r.w - dpx(16), dpx(112)};
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             r, clip) != 1)
        showcase_rmgui_draw_fill_rect(target, prepare, clip, g.style.colors.background);
    showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(swatch, clip),
                          (rmgui_color_t){24, 58, 116, 255});
    int result = paint_swatch(target, prepare, swatch, clip, cell);
    char line[96];
    int x = swatch.x + swatch.w / 2, y = swatch.y + swatch.h / 3;
    const rmgui_gradient_stop_t *stops = cell == 2 ? glossy :
                                         cell == 3 ? gel : cell == 4 ? glow : spectrum;
    rmgui_color_t mid = SHOW(rmgui_gradient_color)(stops, cell < 3 ? 4 : 3, 32768);
    text(target, prepare, r, clip, r.y + dpx(6), labels[cell]);
    if (result != 0) {
        (void)snprintf(line, sizeof line, "gradient refused");
    } else if (x >= 0 && x < g.fb.width && y >= 0 && y < g.fb.height &&
               x >= clip.x && (int64_t)x < (int64_t)clip.x + clip.w &&
               y >= clip.y && (int64_t)y < (int64_t)clip.y + clip.h) {
        unsigned char pixel[4] = {24, 58, 116, 255};
        rmgui_fb_t fixture = {1, 1, pixel};
        rmgui_target_t cpu = rmgui_target_cpu(&fixture);
        rmgui_rect_t local = {swatch.x - x, swatch.y - y, swatch.w, swatch.h};
        if (!prepare && target->kind == RMGUI_TARGET_CPU)
            memcpy(pixel, target->destination.cpu->pixels +
                ((size_t)y * (size_t)target->width + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL,
                sizeof pixel);
        else
            (void)paint_swatch(&cpu, 0, local, (rmgui_rect_t){0, 0, 1, 1}, cell);
        (void)snprintf(line, sizeof line, "RGBA %02x%02x%02x%02x stop.a=%u",
            (unsigned)pixel[0], (unsigned)pixel[1], (unsigned)pixel[2],
            (unsigned)pixel[3], (unsigned)mid.a);
    } else {
        (void)snprintf(line, sizeof line, "sample outside clip");
    }
    text(target, prepare, r, clip, r.y + dpx(151), line);
}

const page_hooks_t GRADIENTS_TOPIC = {build, paint, NULL, NULL, NULL, NULL, NULL, NULL};
