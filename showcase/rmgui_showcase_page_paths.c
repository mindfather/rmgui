/* Caller-owned paths, live stroke geometry, and allocation-free fill exhibits. */
#include "rmgui_showcase_topics.h"
#include <rmgui/path.h>
#include <rmgui/gradient.h>
#include <rmgui/image_fill.h>
#include <rmgui/rounded.h>

#include <limits.h>
#include <stdio.h>
#include <string.h>

enum {
    CELL_CAP, CELL_JOIN, CELL_DASH, CELL_WIDTH, CELL_RULE, CELL_RADIUS,
    CELL_ASYMMETRIC, CELL_GLOW, CONTROL_COUNT,
    CELL_CANVAS = 16, CELL_BUILDERS, CELL_CONIC, CELL_TILE, CELL_NINE,
    CELL_CORNERS, CELL_VIEWPORT = 32
};
enum { FLAT_CAPACITY = 8192, GEOMETRY_CAPACITY = 262144 };
static const char *const controls[CONTROL_COUNT] = {
    "path-cap", "path-join", "path-dash", "path-width", "path-fill-rule",
    "path-radius", "path-corners", "path-glow"
};
static const char *const titles[] = {
    "Drag the gold quadratic control point",
    "Builders / winding holes",
    "Conic / drag changes angle",
    "Filtered repeating tile",
    "Filtered nine-patch",
    "Corners / side borders"
};
static const named_t caps[] = {
    NAMED(RMGUI_PATH_CAP_BUTT), NAMED(RMGUI_PATH_CAP_ROUND),
    NAMED(RMGUI_PATH_CAP_SQUARE)
};
static const named_t joins[] = {
    NAMED(RMGUI_PATH_JOIN_MITER), NAMED(RMGUI_PATH_JOIN_ROUND),
    NAMED(RMGUI_PATH_JOIN_BEVEL)
};
static const named_t verbs[] = {
    NAMED(RMGUI_PATH_MOVE), NAMED(RMGUI_PATH_LINE), NAMED(RMGUI_PATH_QUAD),
    NAMED(RMGUI_PATH_CUBIC), NAMED(RMGUI_PATH_ARC), NAMED(RMGUI_PATH_CLOSE)
};
static const named_t record_ops[] = {
    NAMED(RMGUI_CMD_PATH_FILL), NAMED(RMGUI_CMD_PATH_STROKE),
    NAMED(RMGUI_CMD_CONIC_GRADIENT), NAMED(RMGUI_CMD_TILE_FILTERED),
    NAMED(RMGUI_CMD_NINE_FILTERED), NAMED(RMGUI_CMD_FILL_ROUNDED_CORNERS),
    NAMED(RMGUI_CMD_RECT_BORDER)
};
static const int widths[] = {1, 3, 6, 10};
static const int corner_sizes[] = {0, 8, 18, 28};
static const rmgui_gradient_stop_t wheel[] = {
    {0, {239, 102, 90, 255}}, {16384, {245, 199, 83, 255}},
    {32768, {54, 190, 177, 255}}, {49152, {120, 105, 229, 255}},
    {65535, {239, 102, 90, 255}}
};
static const rmgui_color_t ink = {71, 203, 212, 220};
static const rmgui_color_t gold = {255, 196, 76, 255};
static const rmgui_color_t white = {255, 255, 255, 255};
static rmgui_draw_vertex_t flattened[FLAT_CAPACITY];
static rmgui_draw_vertex_t geometry[GEOMETRY_CAPACITY];
static rmgui_draw_crossing_t crossings[GEOMETRY_CAPACITY];
static rmgui_path_command_t path_commands[96];
static rmgui_draw_point_t path_points[192];
static rmgui_path_scratch_t scratch = {
    flattened, FLAT_CAPACITY, geometry, GEOMETRY_CAPACITY,
    crossings, GEOMETRY_CAPACITY
};
static unsigned char tile_pixels[12 * 12 * RMGUI_FB_BYTES_PER_PIXEL];
static rmgui_fb_t tile = {12, 12, tile_pixels};
static struct {
    rmgui_button_t buttons[CONTROL_COUNT];
    size_t nodes[CONTROL_COUNT], canvas_node, viewport_node;
    uint32_t viewport_scroll;
    unsigned cap, join, dash, width, radius;
    int even_odd, control_x, control_y, dragging, entered, symmetric, no_glow;
} paths = {.control_x = 280, .control_y = 130, .width = 2, .radius = 3};

static int32_t q16(int pixels)
{
    int64_t value = (int64_t)pixels * 65536;
    return (int32_t)(value < INT32_MIN ? INT32_MIN :
                     value > INT32_MAX ? INT32_MAX : value);
}

static rmgui_draw_point_t point(int x, int y)
{
    return (rmgui_draw_point_t){q16(x), q16(y)};
}

/* Fractions keep the handle stable across scrolling, resizing and DPI changes. */
static rmgui_draw_point_t at(rmgui_rect_t r, int x, int y)
{
    return point(r.x + (int)((int64_t)r.w * x / 1000),
                 r.y + (int)((int64_t)r.h * y / 1000));
}

static rmgui_rect_t plot_rect(rmgui_rect_t r)
{
    return (rmgui_rect_t){r.x + dpx(16), r.y + dpx(38),
        r.w - dpx(32), r.h - dpx(128)};
}

static rmgui_rect_t handle_rect(rmgui_rect_t r)
{
    rmgui_draw_point_t p = at(plot_rect(r), paths.control_x, paths.control_y);
    int radius = dpx(10);
    return (rmgui_rect_t){p.x_q16 / 65536 - radius, p.y_q16 / 65536 - radius,
                          2 * radius + 1, 2 * radius + 1};
}

static rmgui_draw_fill_rule_t fill_rule(void)
{
    return paths.even_odd ? SHOW(RMGUI_DRAW_FILL_EVEN_ODD) :
                            SHOW(RMGUI_DRAW_FILL_NONZERO);
}

static rmgui_path_stroke_t stroke_style(unsigned cap, unsigned join, int dashed)
{
    static int32_t dashes[3];
    dashes[0] = dpx_q16(12 * 65536);
    dashes[1] = dpx_q16(7 * 65536);
    dashes[2] = dpx_q16(3 * 65536);
    return (rmgui_path_stroke_t){
        .width_q16 = dpx_q16(widths[paths.width] * 65536),
        .miter_limit_q16 = 4 * 65536,
        .cap = (rmgui_path_cap_t)caps[cap].value,
        .join = (rmgui_path_join_t)joins[join].value,
        .dashes_q16 = dashed ? dashes : NULL,
        .dash_count = dashed == 2 ? 3 : dashed ? 2 : 0,
        .dash_offset_q16 = -dpx_q16(3 * 65536)
    };
}

static const char *control_label(int cell, char *buffer, size_t capacity)
{
    static const char *const dash_labels[] = {"solid", "12 / 7", "12 / 7 / 3 (odd)"};
    if (cell == CELL_CAP)
        (void)snprintf(buffer, capacity, "Cap: %s", name_tail(caps[paths.cap].name, 15));
    else if (cell == CELL_JOIN)
        (void)snprintf(buffer, capacity, "Join: %s", name_tail(joins[paths.join].name, 16));
    else if (cell == CELL_DASH)
        (void)snprintf(buffer, capacity, "Dash: %s", dash_labels[paths.dash]);
    else if (cell == CELL_WIDTH)
        (void)snprintf(buffer, capacity, "Width: %d px", widths[paths.width]);
    else if (cell == CELL_RULE)
        (void)snprintf(buffer, capacity, "Fill: %s", paths.even_odd ? "EVEN_ODD" : "NONZERO");
    else if (cell == CELL_RADIUS)
        (void)snprintf(buffer, capacity, "Radius: %d px", corner_sizes[paths.radius]);
    else if (cell == CELL_ASYMMETRIC)
        (void)snprintf(buffer, capacity, "Corners: %s", paths.symmetric ? "equal" : "mixed");
    else
        (void)snprintf(buffer, capacity, "Glow: %s", paths.no_glow ? "off" : "on");
    return buffer;
}

static void make_tile(void)
{
    for (int y = 0; y < 12; ++y) {
        for (int x = 0; x < 12; ++x) {
            size_t offset = ((size_t)y * 12 + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL;
            rmgui_color_t c = x < 3 || y < 3 || x >= 9 || y >= 9 ? gold :
                ((x / 2 + y / 2) & 1) ? (rmgui_color_t){37, 145, 159, 255} :
                                       (rmgui_color_t){28, 65, 108, 255};
            tile_pixels[offset] = c.r;
            tile_pixels[offset + 1] = c.g;
            tile_pixels[offset + 2] = c.b;
            tile_pixels[offset + 3] = c.a;
        }
    }
}

static int build(int parent)
{
    rmgui_layout_node_t row = node_new(node_id(TAG_EXHIBIT, 96), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t viewport = node_new(node_id(TAG_EXHIBIT, CELL_VIEWPORT),
                                            RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_scroll_t scroll = {0};
    size_t controls_node, content;
    make_tile();
    paths.dragging = 0;
    paths.entered = 1;
    if (add_paragraph(parent,
        "Drag the gold handle; cycle stroke and corners; scroll for fills.",
        -1, 1, 0, 0) != 0)
        return -1;
    row.gap = dpx(ROW_GAP);
    row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&row, parent, &controls_node) != 0)
        return -1;
    for (int i = 0; i < CONTROL_COUNT; ++i) {
        rmgui_layout_node_t button = node_new(node_id(TAG_EXHIBIT, (unsigned)i),
                                               RMGUI_LAYOUT_NODE_KIND_BUTTON);
        button.preferred_w = dpx(i == CELL_DASH ? 218 : 160);
        button.preferred_h = dpx(34);
        button.focusable = 1;
        if (exhibit_node(&button, (int)controls_node, i, &paths.nodes[i]) != 0)
            return -1;
    }
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &paths.viewport_scroll) != 0)
        return -1;
    viewport.scroll = paths.viewport_scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&viewport, parent, CELL_VIEWPORT, &paths.viewport_node) != 0)
        return -1;
    row.id = node_id(TAG_EXHIBIT, 97);
    row.align = RMGUI_LAYOUT_ALIGN_START;
    row.gap = dpx(MARGIN);
    if (node_append(&row, (int)paths.viewport_node, &content) != 0)
        return -1;
    for (int cell = CELL_CANVAS; cell <= CELL_CORNERS; ++cell) {
        rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, (unsigned)cell),
                                             RMGUI_LAYOUT_NODE_KIND_FIXED);
        node.preferred_w = dpx(cell == CELL_CANVAS ? 550 : 260);
        node.preferred_h = dpx(cell <= CELL_BUILDERS ? 360 : 210);
        node.focusable = cell == CELL_CANVAS;
        if (exhibit_node(&node, (int)content, cell,
                         cell == CELL_CANVAS ? &paths.canvas_node : NULL) != 0)
            return -1;
    }
    return 0;
}

static void text(rmgui_target_t *target, int prepare, rmgui_rect_t r,
                 rmgui_rect_t clip, int y, const char *label)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, r, clip, r.x + dpx(8), y,
                              label, strlen(label), body_px(), g.style.colors.text);
}

static void record_caption(rmgui_target_t *target, int prepare, rmgui_rect_t r,
                           rmgui_rect_t clip, int y, int first, int count)
{
    shown_line_t line = {0};
    shown_line_printf(&line, "IR: ");
    for (int i = first; i < first + count; ++i) {
        if (i != first) shown_line_printf(&line, " / ");
        shown_line_name(&line, record_ops, NAMES_COUNT(record_ops),
                        record_ops[i].value, 10);
    }
    shown_line_paint(target, prepare, &line, r, clip, r.x + dpx(8), y,
                      g.style.colors.text);
}

static int fill_path(rmgui_target_t *target, rmgui_rect_t clip,
                     const rmgui_path_t *path, rmgui_color_t color, int direct)
{
    if (direct && target->kind == RMGUI_TARGET_CPU)
        return SHOW(rmgui_path_fill)(target->destination.cpu, clip, path, fill_rule(),
                                     color, RMGUI_DRAW_MODE_OVER, &scratch);
    return SHOW(rmgui_path_fill_to)(target, clip, path, fill_rule(), color,
                                    RMGUI_DRAW_MODE_OVER, &scratch);
}

static int stroke_path(rmgui_target_t *target, rmgui_rect_t clip,
                       const rmgui_path_t *path, const rmgui_path_stroke_t *stroke,
                       rmgui_color_t color, int direct)
{
    if (direct && target->kind == RMGUI_TARGET_CPU)
        return SHOW(rmgui_path_stroke)(target->destination.cpu, clip, path, stroke,
                                       color, RMGUI_DRAW_MODE_OVER, &scratch);
    return SHOW(rmgui_path_stroke_to)(target, clip, path, stroke, color,
                                      RMGUI_DRAW_MODE_OVER, &scratch);
}

static int paint_canvas(rmgui_target_t *target, rmgui_rect_t clip, rmgui_rect_t plot)
{
    rmgui_path_t path = {path_commands, 96, 0, path_points, 192, 0};
    rmgui_path_stroke_t stroke = stroke_style(paths.cap, paths.join, (int)paths.dash);
    if (SHOW(rmgui_path_move_to)(&path, at(plot, 80, 700)) != 0 ||
        SHOW(rmgui_path_quad_to)(&path, at(plot, paths.control_x, paths.control_y),
                                at(plot, 460, 430)) != 0 ||
        SHOW(rmgui_path_cubic_to)(&path, at(plot, 650, 0), at(plot, 960, 1000),
                                  at(plot, 850, 580)) != 0 ||
        SHOW(rmgui_path_arc_to)(&path, at(plot, 550, 850), q16(plot.w / 5),
                                q16(plot.h / 3), 8192, 1) != 0 ||
        SHOW(rmgui_path_line_to)(&path, at(plot, 80, 700)) != 0 ||
        SHOW(rmgui_path_close)(&path) != 0 ||
        SHOW(rmgui_path_ellipse)(&path, at(plot, 560, 600), q16(plot.w / 11),
                                 q16(plot.h / 9)) != 0 ||
        fill_path(target, clip, &path, (rmgui_color_t){54, 152, 181, 125}, 1) != 0 ||
        stroke_path(target, clip, &path, &stroke, ink, 0) != 0)
        return -1;
    return 0;
}

static int paint_builders(rmgui_target_t *target, rmgui_rect_t clip, rmgui_rect_t plot)
{
    rmgui_path_t path = {path_commands, 96, 0, path_points, 192, 0};
    rmgui_path_stroke_t stroke = stroke_style(paths.cap, paths.join, 0);
    if (SHOW(rmgui_path_rect)(&path, at(plot, 70, 50), q16(plot.w * 8 / 10),
                              q16(plot.h * 8 / 10)) != 0 ||
        SHOW(rmgui_path_rounded_rect)(&path, at(plot, 180, 160), q16(plot.w * 6 / 10),
                                     q16(plot.h * 6 / 10), q16(dpx(corner_sizes[paths.radius]))) != 0 ||
        SHOW(rmgui_path_ellipse)(&path, at(plot, 480, 460), q16(plot.w / 5),
                                 q16(plot.h / 5)) != 0 ||
        fill_path(target, clip, &path, (rmgui_color_t){116, 115, 219, 190}, 0) != 0 ||
        stroke_path(target, clip, &path, &stroke, gold, 1) != 0)
        return -1;
    return 0;
}

static int paint_stroke_samples(rmgui_target_t *target, rmgui_rect_t clip,
                                rmgui_rect_t r)
{
    for (unsigned i = 0; i < 3; ++i) {
        rmgui_path_command_t commands[3];
        rmgui_draw_point_t points[3];
        rmgui_path_t path = {commands, 3, 0, points, 3, 0};
        rmgui_rect_t sample = {r.x + (int)i * r.w / 3, r.y, r.w / 3, r.h};
        rmgui_path_stroke_t stroke = stroke_style(i, i, (int)paths.dash);
        /* Each enum is shown by the corresponding geometry, not a name-only receipt. */
        (void)named(caps, NAMES_COUNT(caps), caps[i].value);
        (void)named(joins, NAMES_COUNT(joins), joins[i].value);
        if (SHOW(rmgui_path_move_to)(&path, at(sample, 150, 800)) != 0 ||
            SHOW(rmgui_path_line_to)(&path, at(sample, 500, 150)) != 0 ||
            SHOW(rmgui_path_line_to)(&path, at(sample, 850, 800)) != 0 ||
            stroke_path(target, clip, &path, &stroke, gold, 0) != 0)
            return -1;
    }
    return 0;
}

/* Two equally wound diamonds make NONZERO and EVEN_ODD visibly distinct. */
static int paint_contour_badge(rmgui_target_t *target, rmgui_rect_t clip,
                               rmgui_rect_t dst, int direct, int even_odd)
{
    rmgui_rect_t badge = {dst.x + dpx(6), dst.y + dpx(6), dpx(32), dpx(32)};
    rmgui_draw_vertex_t vertices[] = {
        {at(badge, 500, 0), 1}, {at(badge, 1000, 500), 0},
        {at(badge, 500, 1000), 0}, {at(badge, 0, 500), 0},
        {at(badge, 500, 250), 1}, {at(badge, 750, 500), 0},
        {at(badge, 500, 750), 0}, {at(badge, 250, 500), 0}
    };
    rmgui_draw_crossing_t intersections[8];
    rmgui_draw_fill_rule_t rule = even_odd ? SHOW(RMGUI_DRAW_FILL_EVEN_ODD) :
                                           SHOW(RMGUI_DRAW_FILL_NONZERO);
    if (direct)
        return SHOW(rmgui_draw_aa_contours)(target->destination.cpu, clip,
            vertices, 8, rule, white, RMGUI_DRAW_MODE_OVER, intersections, 8);
    return SHOW(rmgui_draw_aa_contours_to)(target, clip, vertices, 8, rule,
        white, RMGUI_DRAW_MODE_OVER, intersections, 8);
}

static int paint_fill_pair(rmgui_target_t *target, rmgui_rect_t clip,
                           rmgui_rect_t r, int cell)
{
    const rmgui_nine_patch_t patch = {{3, 3, 3, 3}, 0, 1, 0};
    const rmgui_rect_t source = {0, 0, 12, 12};
    int radius = dpx(corner_sizes[paths.radius]);
    const rmgui_corner_radii_t radii = paths.symmetric ?
        (rmgui_corner_radii_t){radius, radius, radius, radius} :
        (rmgui_corner_radii_t){radius, radius / 8, radius * 2 / 3, radius / 3};
    const rmgui_insets_t widths = {dpx(3), dpx(7), dpx(10), dpx(4)};
    for (int i = 0; i < 2; ++i) {
        rmgui_rect_t dst = {r.x + i * (r.w / 2 + dpx(3)), r.y,
                            r.w / 2 - dpx(3), r.h};
        int direct = i == 0 && target->kind == RMGUI_TARGET_CPU;
        int result;
        if (cell == CELL_CONIC) {
            rmgui_draw_point_t centre = at(dst, 500, 500);
            int32_t angle = (int32_t)((int64_t)paths.control_x * 65536 / 1000);
            result = direct ?
                SHOW(rmgui_gradient_conic)(target->destination.cpu, clip, dst, centre,
                    angle, wheel, 5, RMGUI_DRAW_MODE_OVER) :
                SHOW(rmgui_gradient_conic_to)(target, clip, dst, centre,
                    angle, wheel, 5, RMGUI_DRAW_MODE_OVER);
            if (result == 0)
                result = paint_contour_badge(target, clip, dst, direct, i);
        } else if (cell == CELL_TILE) {
            result = direct ?
                SHOW(rmgui_draw_tile_filtered)(target->destination.cpu, clip, dst,
                    &tile, source, dst.x - dpx(3), dst.y - dpx(5),
                    g.scale_percent, white) :
                SHOW(rmgui_draw_tile_filtered_to)(target, clip, dst,
                    &tile, source, dst.x - dpx(3), dst.y - dpx(5),
                    g.scale_percent, white);
        } else if (cell == CELL_NINE) {
            result = direct ?
                SHOW(rmgui_draw_nine_patch_filtered)(target->destination.cpu, clip,
                    dst, &tile, source, &patch, g.scale_percent, white) :
                SHOW(rmgui_draw_nine_patch_filtered_to)(target, clip,
                    dst, &tile, source, &patch, g.scale_percent, white);
        } else {
            rmgui_rect_t inside;
            if (!paths.no_glow && SHOW(rmgui_draw_glow_rounded_to)(target, clip,
                dst, radii, dpx(8), gold, RMGUI_DRAW_MODE_ADD) != 0)
                return -1;
            result = direct ?
                SHOW(rmgui_draw_fill_rounded_corners)(target->destination.cpu, clip,
                    dst, radii, ink, RMGUI_DRAW_MODE_OVER) :
                SHOW(rmgui_draw_fill_rounded_corners_to)(target, clip,
                    dst, radii, ink, RMGUI_DRAW_MODE_OVER);
            if (result == 0)
                result = SHOW(rmgui_draw_stroke_rounded_to)(target, clip, dst,
                    radii, dpx_q16(2 * 65536), gold, RMGUI_DRAW_MODE_OVER);
            if (result == 0)
                result = SHOW(rmgui_rect_inset)(dst,
                    (rmgui_insets_t){dpx(32), dpx(12), dpx(12), dpx(12)}, &inside);
            if (result == 0)
                result = direct ?
                    SHOW(rmgui_draw_border_rect)(target->destination.cpu, clip,
                        inside, widths, gold, RMGUI_DRAW_MODE_OVER) :
                    SHOW(rmgui_draw_border_rect_to)(target, clip,
                        inside, widths, gold, RMGUI_DRAW_MODE_OVER);
        }
        if (result != 0)
            return -1;
    }
    return 0;
}

static void paint(rmgui_target_t *target, int prepare, size_t index,
                  const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_rect_t r = node->rect, clip = rmgui_rect_intersect(r, node->clip);
    (void)index;
    if (!node->visible)
        return;
    if (cell == CELL_VIEWPORT) {
        paint_scroll_default(target, prepare,
            rmgui_layout_scroll_state(&g.kernel, paths.viewport_scroll), node->clip, &g.style);
        return;
    }
    if (cell >= 0 && cell < CONTROL_COUNT) {
        rmgui_style_resolved_t rs;
        char label[64];
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, paths.buttons[cell].states, &rs) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, r, clip,
                                        control_label(cell, label, sizeof label));
        return;
    }
    if (cell < CELL_CANVAS || cell > CELL_CORNERS)
        return;
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD,
        RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
        r, clip) != 1)
        showcase_rmgui_draw_fill_rect(target, prepare, clip, g.style.colors.background);
    text(target, prepare, r, clip, r.y + dpx(8), titles[cell - CELL_CANVAS]);
    if (cell <= CELL_BUILDERS) {
        rmgui_rect_t plot = plot_rect(r);
        int result = 0;
        if (!prepare && plot.w > 0 && plot.h > 0) {
            rmgui_rect_t local = show_local_rect(target, plot);
            rmgui_rect_t local_clip = show_scope_clip(target, clip);
            result = cell == CELL_CANVAS ? paint_canvas(target, local_clip, local) :
                                           paint_builders(target, local_clip, local);
        }
        if (cell == CELL_CANVAS) {
            rmgui_draw_point_t control = at(plot, paths.control_x, paths.control_y);
            showcase_rmgui_draw_aa_line(target, prepare, clip, at(plot, 80, 700),
                control, dpx_q16(65536), RMGUI_DRAW_CAP_ROUND,
                g.style.colors.border, RMGUI_DRAW_MODE_OVER);
            showcase_rmgui_draw_aa_line(target, prepare, clip, control, at(plot, 460, 430),
                dpx_q16(65536), RMGUI_DRAW_CAP_ROUND,
                g.style.colors.border, RMGUI_DRAW_MODE_OVER);
            showcase_rmgui_draw_aa_disc(target, prepare, clip, control, dpx_q16(6 * 65536),
                                       gold, RMGUI_DRAW_MODE_OVER);
            shown_line_t line = {0};
            for (size_t i = 0; i < NAMES_COUNT(verbs); ++i) {
                rmgui_path_verb_t verb = (rmgui_path_verb_t)verbs[i].value;
                if (i != 0) shown_line_printf(&line, " / ");
                shown_line_name(&line, verbs, NAMES_COUNT(verbs), verb, 11);
            }
            shown_line_paint(target, prepare, &line, r, clip, r.x + dpx(8),
                              r.y + r.h - dpx(84), g.style.colors.text);
            rmgui_rect_t samples = {r.x + dpx(12), r.y + r.h - dpx(58),
                                     r.w - dpx(24), dpx(26)};
            if (!prepare && paint_stroke_samples(target, show_scope_clip(target, clip),
                                                  show_local_rect(target, samples)) != 0)
                result = -1;
            text(target, prepare, r, clip, r.y + r.h - dpx(26),
                 "BUTT / MITER       ROUND / ROUND       SQUARE / BEVEL");
        } else {
            text(target, prepare, r, clip, r.y + r.h - dpx(77), "rect / rounded_rect / ellipse");
            text(target, prepare, r, clip, r.y + r.h - dpx(54),
                 paths.even_odd ? "EVEN_ODD: alternating holes" : "NONZERO: same-winding union");
            record_caption(target, prepare, r, clip, r.y + r.h - dpx(31), 0, 2);
        }
        if (result != 0)
            note_diagnostic("paths playground: path storage or geometry refused");
    } else {
        rmgui_rect_t swatch = {r.x + dpx(10), r.y + dpx(40),
                                r.w - dpx(20), r.h - dpx(cell == CELL_CORNERS ? 126 : 102)};
        if (!prepare && paint_fill_pair(target, show_scope_clip(target, clip),
                                        show_local_rect(target, swatch), cell) != 0) {
            char diagnostic[96];
            (void)snprintf(diagnostic, sizeof diagnostic, "paths playground: %s refused",
                titles[cell - CELL_CANVAS]);
            note_diagnostic(diagnostic);
        }
        if (cell == CELL_CORNERS)
            record_caption(target, prepare, r, clip, r.y + r.h - dpx(76), 5, 1);
        record_caption(target, prepare, r, clip, r.y + r.h - dpx(52),
                       cell == CELL_CORNERS ? 6 : cell - CELL_CANVAS, 1);
        text(target, prepare, r, clip, r.y + r.h - dpx(28), "direct          target / recorded");
    }
}

static void move_control(rmgui_rect_t rect, int x, int y)
{
    rmgui_rect_t plot = plot_rect(rect);
    int64_t nx = plot.w > 0 ? ((int64_t)x - plot.x) * 1000 / plot.w : 0;
    int64_t ny = plot.h > 0 ? ((int64_t)y - plot.y) * 1000 / plot.h : 0;
    paths.control_x = (int)(nx < 0 ? 0 : nx > 1000 ? 1000 : nx);
    paths.control_y = (int)(ny < 0 ? 0 : ny > 1000 ? 1000 : ny);
}

static int event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t result = {0};
    if (!paths.entered || in == NULL)
        return 0;
    if (cell == CELL_VIEWPORT || in->kind == RMGUI_INPUT_KIND_WHEEL) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, paths.viewport_scroll), in);
        note_result("paths-scroll", result);
        return result.consumed;
    }
    if (cell >= 0 && cell < CONTROL_COUNT) {
        result = rmgui_button_input(&paths.buttons[cell], node_rect(index), in);
        note_result(controls[cell], result);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            if (cell == CELL_CAP) paths.cap = (paths.cap + 1) % 3;
            else if (cell == CELL_JOIN) paths.join = (paths.join + 1) % 3;
            else if (cell == CELL_DASH) paths.dash = (paths.dash + 1) % 3;
            else if (cell == CELL_WIDTH) paths.width = (paths.width + 1) % 4;
            else if (cell == CELL_RULE) paths.even_odd = !paths.even_odd;
            else if (cell == CELL_RADIUS) paths.radius = (paths.radius + 1) % NAMES_COUNT(corner_sizes);
            else if (cell == CELL_ASYMMETRIC) paths.symmetric = !paths.symmetric;
            else paths.no_glow = !paths.no_glow;
            emit_value("paths", "cap=%s join=%s dash=%u width=%d fill=%s",
                caps[paths.cap].name, joins[paths.join].name, paths.dash,
                widths[paths.width], paths.even_odd ? "EVEN_ODD" : "NONZERO");
            emit_value("paths-corners", "radius=%d corners=%s glow=%d",
                corner_sizes[paths.radius], paths.symmetric ? "equal" : "mixed", !paths.no_glow);
        }
        return result.consumed;
    }
    if (cell != CELL_CANVAS)
        return 0;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        if (!rect_contains(handle_rect(node_rect(index)), in->u.pointer.x, in->u.pointer.y))
            return 0;
        paths.dragging = 1;
        result.consumed = 1;
        break;
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        if (!paths.dragging)
            return 0;
        move_control(node_rect(index), in->u.pointer.x, in->u.pointer.y);
        paths.dragging = in->kind != RMGUI_INPUT_KIND_POINTER_RELEASE;
        result.kind = RMGUI_INPUT_RESULT_CHANGE;
        result.consumed = 1;
        result.value = paths.control_x;
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        paths.dragging = 0;
        break;
    case RMGUI_INPUT_KIND_KEY:
        if (in->u.key.key == RMGUI_INPUT_KEY_LEFT) paths.control_x -= 20;
        else if (in->u.key.key == RMGUI_INPUT_KEY_RIGHT) paths.control_x += 20;
        else if (in->u.key.key == RMGUI_INPUT_KEY_UP) paths.control_y -= 20;
        else if (in->u.key.key == RMGUI_INPUT_KEY_DOWN) paths.control_y += 20;
        else if (in->u.key.key == RMGUI_INPUT_KEY_ESCAPE) paths.dragging = 0;
        else return 0;
        if (paths.control_x < 0) paths.control_x = 0;
        if (paths.control_x > 1000) paths.control_x = 1000;
        if (paths.control_y < 0) paths.control_y = 0;
        if (paths.control_y > 1000) paths.control_y = 1000;
        result.kind = RMGUI_INPUT_RESULT_CHANGE;
        result.consumed = 1;
        result.value = paths.control_x;
        break;
    default:
        return 0;
    }
    note_result("path-control", result);
    return result.consumed;
}

static int hotspot(const char *name,size_t index,int handle)
{
    const rmgui_layout_snapshot_node_t *node=rmgui_layout_snapshot_node(&g.kernel,index);
    if(node==NULL || !node->visible)return 0;
    rmgui_rect_t rect=rmgui_rect_intersect(handle?handle_rect(node->rect):node->rect,node->clip);
    if(rect.w<=0 || rect.h<=0)return 0;
    return push_hotspot(name,name,g.page,rect);
}

static int hotspots(void)
{
    for(int i=0;i<CONTROL_COUNT;++i)
        if(hotspot(controls[i],paths.nodes[i],0)!=0)return -1;
    if(hotspot("path-control",paths.canvas_node,1)!=0 ||
        hotspot("paths-canvas",paths.canvas_node,0)!=0 ||
        hotspot("paths-scroll",paths.viewport_node,0)!=0)return -1;
    return 0;
}

static void leave(void)
{
    rmgui_scroll_t *scroll = paths.entered ?
        rmgui_layout_scroll_state(&g.kernel, paths.viewport_scroll) : NULL;
    if (scroll != NULL)
        scroll->vertical.dragging = 0;
    memset(paths.buttons, 0, sizeof paths.buttons);
    paths.dragging = paths.entered = 0;
}

const page_hooks_t PATHS_TOPIC = {build, paint, event, hotspots, leave, NULL, NULL, NULL};
