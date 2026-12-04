/*
 * rmgui_showcase_page_draw.c — the DRAW page: a view strip over the BASICS
 * topic (every draw.h and fb.h primitive, rmgui_rect_intersect and the paint.h
 * face-box and text painters, each painted into a captioned canvas cell, and a
 * scope crosshair drawn with the anti-aliased shapes beside the same crosshair
 * hard-edged) and the GRADIENTS, STROKES and SKIN FILLS topics. BASICS's
 * scratch framebuffer lives as long as the topic does: allocated when it is
 * built with none, resized by its one button, freed when it is left.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_topics.h"

#include <string.h>

#define DRAW_COLUMNS 5
#define CELL_GAP 2
/* The grid's row gap. The three vertical gaps and the canvas margin leave the
 * grid within the sheet height under the view selector at 1180x760. */
#define GRID_ROW_GAP 2
/* The scratch framebuffer's two sizes, toggled by the Resize button. */
#define SCRATCH_SMALL_W 48
#define SCRATCH_SMALL_H 32
#define SCRATCH_LARGE_W 64
#define SCRATCH_LARGE_H 48
/* A canvas's drawing area holds the larger scratch magnified twice, at any
 * scale >= 100: dpx(INNER_H) >= INNER_H. CANVAS_MARGIN is the canvas's inset
 * around that area; CANVAS_PAD spaces the sub-rects painted inside it. */
#define CANVAS_PAD 4
#define CANVAS_MARGIN 2
#define INNER_H (2 * SCRATCH_LARGE_H)
/* The gradient row the vgrad cell marks and reads back, and the swatch's
 * extent above and below it. */
#define MARK_ROW (INNER_H / 3)
#define SWATCH_HALF 8
/* Node ids of the cells' groups and of the grid, above the cell ids. */
#define GROUP_ID_BASE 32u
#define GRID_ID 64u

/* One captioned cell per exhibit, in grid order (row-major). */
typedef enum {
    CELL_PIXEL,
    CELL_HATCH,
    CELL_RECT,
    CELL_ROUNDED,
    CELL_LINE,
    CELL_VGRAD,
    CELL_BLEND,
    CELL_BEVEL,
    CELL_INTERSECT,
    CELL_FACE_BOX,
    CELL_SCRATCH, /* readout and the Resize button: no canvas */
    CELL_BLIT,
    CELL_BLIT_SCALED,
    CELL_BLIT_STRETCH,
    CELL_TEXT_CLIP,
    CELL_AA_DISC,
    CELL_AA_RING,
    CELL_AA_LINE,
    CELL_AA_POLYGON,
    CELL_CROSSHAIR,
    CELL_COUNT
} draw_cell_t;

static const char *const CAPTIONS[CELL_COUNT] = {
    "rmgui_draw_pixel: 1 px and 4 px checkers",
    "rmgui_draw_hline, rmgui_draw_vline at a=160",
    "rmgui_draw_fill_rect a=128 and rmgui_draw_rect over stripes",
    NULL, /* caption(): the radii are printed at the sheet's scale */
    "rmgui_draw_line: shallow and steep fan",
    "rmgui_draw_vgrad, 3 stops; swatch: rmgui_draw_vgrad_color",
    "rmgui_draw_blend: under, top; blend computed (upper), painted (lower)",
    "rmgui_draw_bevel_raised, rmgui_draw_bevel_recessed",
    "rmgui_rect_intersect of two outlined rects",
    "rmgui_paint_box; rmgui_paint_face_inset rmgui_paint_content_box",
    "rmgui_fb_alloc on entry, rmgui_fb_resize, rmgui_fb_free on leave",
    "rmgui_fb_blit of the scratch 1:1",
    "rmgui_fb_blit_scaled k=2",
    "rmgui_fb_blit_stretch into the cell",
    "rmgui_paint_text: full clip, then a narrower clip",
    "rmgui_draw_aa_disc; one clipped",
    "rmgui_draw_aa_ring: 0.5 to 4 px",
    "rmgui_draw_aa_line: BUTT, ROUND",
    "rmgui_draw_aa_polygon: OVER, ADD",
    "crosshair: AA left, hard right",
};

static const char RESIZE_LABEL[] = "Resize scratch";
static const char CLIPPED_TEXT[] = "rmgui_paint_text clips here";

static const rmgui_color_t RED = {214, 64, 56, 255};
static const rmgui_color_t GREEN = {64, 176, 88, 255};
static const rmgui_color_t BLUE = {56, 104, 214, 255};
static const rmgui_color_t AMBER = {236, 176, 40, 255};
static const rmgui_color_t WHITE = {255, 255, 255, 255};
static const rmgui_color_t INK = {24, 28, 36, 255};

/* The gradient's colours, top to bottom: grad_stops() places them. */
static const rmgui_color_t GRAD_COLORS[3] = {
    {214, 64, 56, 255}, {236, 176, 40, 255}, {56, 104, 214, 255}};

/* The rounded cell's corner radii, left to right. */
static const int RADII[3] = {0, 6, 16};

/* The blend cell's two colours: an opaque ground and a half-covering top. */
static const rmgui_color_t BLEND_UNDER = {56, 104, 214, 255};
static const rmgui_color_t BLEND_TOP = {236, 176, 40, 128};

/* The intersect cell's two rects, relative to the drawing area; scaled(). */
static const rmgui_rect_t RECT_A = {8, 8, 72, 56};
static const rmgui_rect_t RECT_B = {44, 32, 80, 56};

/* The crosshair specimen, logical px: the red ring's outer and inner
 * radius, the red centre disc's radius, and the green bars' width and their
 * two segments' radial extents, notched where they cross the ring. */
#define CROSS_RING_OUTER 30
#define CROSS_RING_INNER 27
#define CROSS_DOT 3
#define CROSS_BAR_W 4
static const int CROSS_BARS[2][2] = {{8, 22}, {34, 44}};

/* One px in Q16. */
#define Q16_PX RMGUI_MOTION_ONE

/* Page-lifetime state: the scratch framebuffer and the Resize button. */
static rmgui_fb_t scratch;
static int scratch_large;
static rmgui_button_t resize_button;

static rmgui_rect_t offset(rmgui_rect_t r, rmgui_rect_t by)
{
    r.x += by.x;
    r.y += by.y;
    return r;
}

/* A logical rect in device px. */
static rmgui_rect_t scaled(rmgui_rect_t r)
{
    return (rmgui_rect_t){dpx(r.x), dpx(r.y), dpx(r.w), dpx(r.h)};
}

/* The gradient's stops over the drawing area's dpx(INNER_H) rows: the top,
 * middle and bottom row. */
static void grad_stops(rmgui_draw_vgrad_stop_t stops[3])
{
    int rows = dpx(INNER_H);
    stops[0].row = 0;
    stops[1].row = rows / 2;
    stops[2].row = rows - 1;
    stops[0].color = GRAD_COLORS[0];
    stops[1].color = GRAD_COLORS[1];
    stops[2].color = GRAD_COLORS[2];
}

static rmgui_color_t with_alpha(rmgui_color_t color, uint8_t alpha)
{
    color.a = alpha;
    return color;
}

/* The scratch contents, a function of its size alone: cleared, two filled
 * rects (one running off the surface) and a line whose two endpoints lie
 * off the surface, all clipped by the library, then a border. */
static void render_scratch(void)
{
    int w = scratch.width;
    int h = scratch.height;

    SHOW(rmgui_fb_clear)(&scratch, INK);
    SHOW(rmgui_fb_fill_rect)(&scratch, (rmgui_rect_t){2, 2, w / 2 - 2, h / 2 - 2},
                             RED);
    SHOW(rmgui_fb_fill_rect)(&scratch, (rmgui_rect_t){w / 2, h / 2, w, h}, BLUE);
    SHOW(rmgui_draw_line)(&scratch, -w, 2 * h, 2 * w, -h, AMBER);
    rmgui_draw_rect(&scratch, (rmgui_rect_t){0, 0, w, h}, WHITE);
}

static void resize_scratch(void)
{
    int large = !scratch_large;
    if (SHOW(rmgui_fb_resize)(&scratch, large ? SCRATCH_LARGE_W : SCRATCH_SMALL_W,
                              large ? SCRATCH_LARGE_H : SCRATCH_SMALL_H) != 0) {
        note_diagnostic("the scratch framebuffer refused the resize");
        return;
    }
    scratch_large = large;
    render_scratch();
    /* The readout names the size: the tree is rebuilt with the new text. */
    g.structure_dirty = 1;
}

/* The readout under a cell, or NULL: every value is computed by the call it
 * reports, the same call the cell's painter makes. */
static const char *readout(draw_cell_t cell)
{
    switch (cell) {
    case CELL_VGRAD: {
        rmgui_draw_vgrad_stop_t stops[3];
        rmgui_color_t c;
        grad_stops(stops);
        c = SHOW(rmgui_draw_vgrad_color)(stops, 3, dpx(MARK_ROW));
        return text_slot(NULL, "row %d = %u,%u,%u", dpx(MARK_ROW), c.r, c.g, c.b);
    }
    case CELL_BLEND: {
        rmgui_color_t c = SHOW(rmgui_draw_blend)(BLEND_UNDER, BLEND_TOP);
        return text_slot(NULL, "top a=%u over under = %u,%u,%u a=%u",
                         BLEND_TOP.a, c.r, c.g, c.b, c.a);
    }
    case CELL_INTERSECT: {
        rmgui_rect_t both = SHOW(rmgui_rect_intersect)(scaled(RECT_A), scaled(RECT_B));
        return text_slot(NULL, "intersection %d,%d %dx%d", both.x, both.y,
                         both.w, both.h);
    }
    case CELL_FACE_BOX: {
        rmgui_style_resolved_t rs;
        rmgui_paint_inset_t in;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
            return NULL;
        in = SHOW(rmgui_paint_face_inset)(RMGUI_STYLE_CLASS_BUTTON, &rs);
        return text_slot(NULL, "BUTTON inset %d,%d", in.x, in.y);
    }
    case CELL_SCRATCH:
        return text_slot(NULL,
                         "scratch %dx%d, %zu bytes: rmgui_fb_clear, "
                         "rmgui_fb_fill_rect, off-surface rmgui_draw_line",
                         scratch.width, scratch.height,
                         (size_t)scratch.width * (size_t)scratch.height *
                             RMGUI_FB_BYTES_PER_PIXEL);
    default:
        return NULL;
    }
}

/* The caption above a cell. */
static const char *caption(draw_cell_t cell)
{
    if (cell == CELL_ROUNDED)
        return text_slot(NULL, "rmgui_draw_fill_rounded radius %d, %d, %d",
                         dpx(RADII[0]), dpx(RADII[1]), dpx(RADII[2]));
    return text_slot(NULL, "%s", CAPTIONS[cell]);
}

/* The Resize button: a BUTTON the width of its cell. */
static int add_resize_button(int parent)
{
    rmgui_layout_node_t button =
        node_new(node_id(TAG_EXHIBIT, CELL_SCRATCH), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    button.preferred_w = SHOW(rmgui_button_measure)(&g.font, &rs, RESIZE_LABEL, 0).w;
    button.preferred_h = dpx(TOGGLE_H);
    button.focusable = 1;
    return exhibit_node(&button, parent, CELL_SCRATCH, NULL);
}

/* One cell: caption, then the canvas (or the scratch button), then the
 * readout when the cell has one. */
static int add_cell(int parent, draw_cell_t cell)
{
    rmgui_layout_node_t group =
        node_new(node_id(TAG_EXHIBIT, GROUP_ID_BASE + cell), RMGUI_LAYOUT_NODE_KIND_VBOX);
    size_t group_index = 0;
    const char *text;

    group.gap = dpx(CELL_GAP);
    group.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&group, parent, &group_index) != 0 ||
        add_paragraph((int)group_index, caption(cell), -1, 0, 0, 0) != 0)
        return -1;
    if (cell != CELL_SCRATCH) {
        rmgui_layout_node_t canvas =
            node_new(node_id(TAG_EXHIBIT, cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
        canvas.preferred_h = dpx(INNER_H) + 2 * dpx(CANVAS_MARGIN);
        if (exhibit_node(&canvas, (int)group_index, (int)cell, NULL) != 0)
            return -1;
    }
    text = readout(cell);
    if (text != NULL && add_paragraph((int)group_index, text, -1, 1, 0, 0) != 0)
        return -1;
    return cell == CELL_SCRATCH ? add_resize_button((int)group_index) : 0;
}

static int build_draw(int parent)
{
    rmgui_layout_node_t grid_node =
        node_new(node_id(TAG_EXHIBIT, GRID_ID), RMGUI_LAYOUT_NODE_KIND_GRID);
    rmgui_layout_grid_t grid;
    static const rmgui_layout_grid_column_t column = {RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE, 1};
    static rmgui_layout_grid_column_t columns[DRAW_COLUMNS];
    uint32_t handle = 0;
    size_t grid_index = 0;
    int i;

    if (scratch.pixels == NULL) {
        if (SHOW(rmgui_fb_alloc)(&scratch, SCRATCH_SMALL_W, SCRATCH_SMALL_H) != 0) {
            note_diagnostic("the scratch framebuffer could not be allocated");
            return -1;
        }
        scratch_large = 0;
        render_scratch();
    }

    memset(&grid, 0, sizeof grid);
    grid.column_count = DRAW_COLUMNS;
    grid.columns = columns;
    for (i = 0; i < DRAW_COLUMNS; ++i) {
        columns[i] = column;
    }
    grid.column_gap = dpx(MARGIN);
    grid.row_gap = dpx(GRID_ROW_GAP);
    if (rmgui_layout_grid_declare(&g.kernel, &grid, &handle) != 0) {
        note_diagnostic("the draw page's cell grid was refused");
        return -1;
    }
    grid_node.grid = handle;
    grid_node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&grid_node, parent, &grid_index) != 0)
        return -1;
    for (i = 0; i < CELL_COUNT; ++i)
        if (add_cell((int)grid_index, (draw_cell_t)i) != 0)
            return -1;
    return 0;
}

/* ------------------------------------------------------------ painters */

typedef union {
    rmgui_style_resolved_t style;
    rmgui_draw_vgrad_stop_t stops[3];
    rmgui_draw_point_t shape[6];
    rmgui_rect_t boxes[2];
} draw_paint_scratch_t;

/* A run contains only consecutive, same-colour authored pixels on one row;
 * disjoint one-pixel OVER writes have the same clip and blend as an HLINE. */
static void pixel_run(rmgui_target_t *target, int prepare, int x, int y,
                      int width, rmgui_color_t color)
{
    if (width == 1) showcase_rmgui_draw_pixel(target, prepare, x, y, color);
    else showcase_rmgui_draw_hline(target, prepare, x, y, width, color);
}

static void paint_pixels(rmgui_target_t *target, int prepare, rmgui_rect_t area, rmgui_color_t color)
{
    void (*pixel)(rmgui_target_t *, int, int, int, rmgui_color_t) =
        showcase_rmgui_draw_pixel;
    (void)SHOW(rmgui_draw_pixel);
    int x, y;
    if (show_is_native(target)) {
        if (prepare) return;
        for (y = 0; y < area.h; ++y) {
            int run = -1;
            for (x = 0; x <= area.w; ++x) {
                int size = x < area.w / 2 ? 1 : 4;
                int enabled = x < area.w && (((x / size) + (y / size)) & 1);
                if (enabled && run < 0) run = x;
                if (!enabled && run >= 0) {
                    pixel_run(target, prepare, area.x + run, area.y + y, x - run, color);
                    run = -1;
                }
            }
        }
        return;
    }

    for (y = 0; y < area.h; ++y)
        for (x = 0; x < area.w; ++x) {
            int size = x < area.w / 2 ? 1 : 4;
            if (((x / size) + (y / size)) & 1)
                pixel(target, prepare, area.x + x, area.y + y, color);
        }
}

static void paint_hatch(rmgui_target_t *target, int prepare, rmgui_rect_t area)
{
    int i, step = dpx(6);
    for (i = 0; i < area.h; i += step)
        ((void)SHOW(rmgui_draw_hline), showcase_rmgui_draw_hline)(target, prepare, area.x, area.y + i, area.w,
                               with_alpha(RED, 160));
    for (i = 0; i < area.w; i += step)
        ((void)SHOW(rmgui_draw_vline), showcase_rmgui_draw_vline)(target, prepare, area.x + i, area.y, area.h,
                               with_alpha(BLUE, 160));
}

static void paint_rects(rmgui_target_t *target, int prepare, rmgui_rect_t area,
                        rmgui_rect_t *box)
{
    *box = (rmgui_rect_t){area.x + area.w / 4, area.y + area.h / 4, area.w / 2,
                         area.h / 2};
    int i;

    for (i = 0; i * dpx(8) < area.w; ++i)
        ((void)SHOW(rmgui_draw_fill_rect), showcase_rmgui_draw_fill_rect)(target, prepare, (rmgui_rect_t){area.x + i * dpx(8), area.y, dpx(4), area.h},
            (i & 1) ? GREEN : AMBER);
    ((void)SHOW(rmgui_draw_fill_rect), showcase_rmgui_draw_fill_rect)(target, prepare, *box, with_alpha(BLUE, 128));
    ((void)SHOW(rmgui_draw_rect), showcase_rmgui_draw_rect)(target, prepare, *box, WHITE);
    ((void)SHOW(rmgui_draw_rect), showcase_rmgui_draw_rect)(target, prepare, area, RED);
}

/* Each shape under the target's antialias setting, on CPU and native alike:
 * the right rounded fill and every other blue fan line ON, the rest OFF. */
static void set_antialias(rmgui_target_t *target, rmgui_antialias_t antialias)
{
    (void)exhibit(antialias == RMGUI_ANTIALIAS_ON ? "RMGUI_ANTIALIAS_ON" : "RMGUI_ANTIALIAS_OFF");
    target->antialias = antialias;
}

static void paint_rounded(rmgui_target_t *target, int prepare, rmgui_rect_t area)
{
    int w = (area.w - 2 * dpx(CANVAS_PAD)) / 3;
    rmgui_antialias_t saved = target->antialias;
    int i;

    for (i = 0; i < 3; ++i) {
        set_antialias(target, i == 2 ? RMGUI_ANTIALIAS_ON : RMGUI_ANTIALIAS_OFF);
        ((void)SHOW(rmgui_draw_fill_rounded), showcase_rmgui_draw_fill_rounded)(target, prepare,
            (rmgui_rect_t){area.x + i * (w + dpx(CANVAS_PAD)), area.y, w, area.h},
            dpx(RADII[i]), i == 1 ? GREEN : BLUE);
    }
    target->antialias = saved;
}

static void paint_fan(rmgui_target_t *target, int prepare, rmgui_rect_t area)
{
    int x0 = area.x;
    int y0 = area.y + area.h - 1;
    rmgui_antialias_t saved = target->antialias;
    int i;

    for (i = 0; i <= 8; ++i) {
        set_antialias(target, RMGUI_ANTIALIAS_OFF);
        ((void)SHOW(rmgui_draw_line), showcase_rmgui_draw_line)(target, prepare, x0, y0, area.x + i * (area.w - 1) / 8, area.y,
                              RED);
        set_antialias(target, i & 1 ? RMGUI_ANTIALIAS_ON : RMGUI_ANTIALIAS_OFF);
        ((void)SHOW(rmgui_draw_line), showcase_rmgui_draw_line)(target, prepare, x0, y0, area.x + area.w - 1,
                              y0 - i * (area.h - 1) / 8, BLUE);
    }
    target->antialias = saved;
}

static void paint_vgrad(rmgui_target_t *target, int prepare, rmgui_rect_t area, rmgui_color_t ink,
                        rmgui_draw_vgrad_stop_t stops[3])
{
    rmgui_rect_t ramp = {area.x, area.y, area.w * 2 / 3, area.h};
    int mark = area.y + dpx(MARK_ROW);
    rmgui_rect_t swatch = {ramp.x + ramp.w + dpx(CANVAS_PAD), mark - dpx(SWATCH_HALF),
                           area.w - ramp.w - dpx(CANVAS_PAD), 2 * dpx(SWATCH_HALF) + 1};

    grad_stops(stops);
    ((void)SHOW(rmgui_draw_vgrad), showcase_rmgui_draw_vgrad)(target, prepare, ramp, stops, 3);
    showcase_rmgui_fb_fill_rect(target, prepare, swatch,
                       SHOW(rmgui_draw_vgrad_color)(stops, 3, dpx(MARK_ROW)));
    /* The marker: a 1 px tick from inside the ramp's right edge to the
     * swatch, on the row the swatch reports. */
    showcase_rmgui_draw_hline(target, prepare, ramp.x + ramp.w - dpx(6), mark, dpx(6) + dpx(CANVAS_PAD),
                     ink);
}

static void paint_blend(rmgui_target_t *target, int prepare, rmgui_rect_t area,
                        rmgui_rect_t *box)
{
    int w = (area.w - 2 * dpx(CANVAS_PAD)) / 3;

    *box = (rmgui_rect_t){area.x, area.y, w, area.h};
    showcase_rmgui_fb_fill_rect(target, prepare, *box, BLEND_UNDER);
    box->x += w + dpx(CANVAS_PAD);
    showcase_rmgui_fb_fill_rect(target, prepare, *box, with_alpha(BLEND_TOP, 255));
    /* Upper half: the colour rmgui_draw_blend computes; lower half: the top
     * blended over the ground by rmgui_draw_fill_rect. They are the same. */
    box->x += w + dpx(CANVAS_PAD);
    box->h = area.h / 2;
    showcase_rmgui_fb_fill_rect(target, prepare, *box, SHOW(rmgui_draw_blend)(BLEND_UNDER, BLEND_TOP));
    box->y = area.y + area.h / 2;
    box->h = area.h - area.h / 2;
    showcase_rmgui_fb_fill_rect(target, prepare, *box, BLEND_UNDER);
    showcase_rmgui_draw_fill_rect(target, prepare, *box, BLEND_TOP);
}

static void paint_bevels(rmgui_target_t *target, int prepare, rmgui_rect_t area,
                         rmgui_style_resolved_t *rs)
{
    int w = (area.w - dpx(CANVAS_PAD)) / 2;
    rmgui_rect_t raised = {area.x, area.y, w, area.h};
    rmgui_rect_t recessed = {area.x + w + dpx(CANVAS_PAD), area.y, w, area.h};

    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, rs) != 0)
        return;
    showcase_rmgui_fb_fill_rect(target, prepare, raised, rs->title_button);
    showcase_rmgui_fb_fill_rect(target, prepare, recessed, rs->title_button);
    /* Two nested rings each: the 2 px bevel of a classic control. */
    ((void)SHOW(rmgui_draw_bevel_raised), showcase_rmgui_draw_bevel_raised)(target, prepare, raised, rs->bevel_light, rs->bevel_dark);
    ((void)SHOW(rmgui_draw_bevel_raised), showcase_rmgui_draw_bevel_raised)(target, prepare, inset(raised, 1), rs->bevel_light,
                                  rs->bevel_dark);
    ((void)SHOW(rmgui_draw_bevel_recessed), showcase_rmgui_draw_bevel_recessed)(target, prepare, recessed, rs->bevel_light, rs->bevel_dark);
    ((void)SHOW(rmgui_draw_bevel_recessed), showcase_rmgui_draw_bevel_recessed)(target, prepare, inset(recessed, 1), rs->bevel_light,
                                    rs->bevel_dark);
}

static void paint_intersect(rmgui_target_t *target, int prepare, rmgui_rect_t area,
                            rmgui_rect_t boxes[2])
{
    boxes[0] = offset(scaled(RECT_A), area);
    boxes[1] = offset(scaled(RECT_B), area);

    showcase_rmgui_draw_fill_rect(target, prepare, SHOW(rmgui_rect_intersect)(boxes[0], boxes[1]),
                         with_alpha(AMBER, 176));
    showcase_rmgui_draw_rect(target, prepare, boxes[0], RED);
    showcase_rmgui_draw_rect(target, prepare, boxes[1], BLUE);
}

static void paint_face_box(rmgui_target_t *target, int prepare, rmgui_rect_t area, rmgui_color_t accent,
                           rmgui_style_resolved_t *rs)
{
    rmgui_rect_t box = inset(area, dpx(8));

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, rs) != 0)
        return;
    ((void)SHOW(rmgui_paint_box), showcase_rmgui_paint_box)(target, prepare, box, rs);
    showcase_rmgui_draw_rect(target, prepare,
                    SHOW(rmgui_paint_content_box)(
                        box, SHOW(rmgui_paint_face_inset)(RMGUI_STYLE_CLASS_BUTTON,
                                                          rs)),
                    accent);
}

/* The scratch at (x, y), at `scale`, when that lands inside `area`. */
static void paint_blit(rmgui_target_t *target, int prepare, rmgui_rect_t area, int scale)
{
    rmgui_rect_t dst = {area.x, area.y, scratch.width * scale,
                        scratch.height * scale};
    if (!rect_inside(dst, area))
        return;
    if (scale == 1)
        ((void)SHOW(rmgui_fb_blit), showcase_rmgui_fb_blit)(target, prepare, &scratch, dst.x, dst.y);
    else
        ((void)SHOW(rmgui_fb_blit_scaled), showcase_rmgui_fb_blit_scaled)(target, prepare, &scratch, dst.x, dst.y, scale);
}

static void paint_text_clip(rmgui_target_t *target, int prepare, rmgui_rect_t area, rmgui_color_t ink,
                            rmgui_color_t edge)
{
    int line_h = rmgui_font_line_height(body_px());
    rmgui_rect_t narrow = {area.x, area.y + line_h + dpx(8), area.w * 3 / 5,
                           line_h + dpx(8)};

    ((void)SHOW(rmgui_paint_text), showcase_rmgui_paint_text)(target, prepare, &g.font, area, area, area.x, area.y + dpx(4),
                           CLIPPED_TEXT, sizeof CLIPPED_TEXT - 1u, body_px(),
                           ink);
    ((void)SHOW(rmgui_paint_text), showcase_rmgui_paint_text)(target, prepare, &g.font, area, narrow, area.x, narrow.y + dpx(4),
                           CLIPPED_TEXT, sizeof CLIPPED_TEXT - 1u, body_px(),
                           ink);
    showcase_rmgui_draw_rect(target, prepare, narrow, edge);
}

/* The logical Q16 offset (x, y) from area's origin, in device Q16. */
static rmgui_draw_point_t at(rmgui_rect_t area, int32_t x_q16, int32_t y_q16)
{
    rmgui_draw_point_t p = {area.x * Q16_PX + dpx_q16(x_q16), area.y * Q16_PX + dpx_q16(y_q16)};
    return p;
}

/* Discs of radius 0.5 to 9 px, each centre a further third of a px off the
 * pixel grid, then a large disc clipped to the outlined rect below them. */
static void paint_aa_discs(rmgui_target_t *target, int prepare, rmgui_rect_t area)
{
    static const int32_t RADII_Q16[6] = {Q16_PX / 2, Q16_PX, 2 * Q16_PX, 7 * Q16_PX / 2,
                                         6 * Q16_PX, 9 * Q16_PX};
    rmgui_rect_t clip = {area.x + dpx(40), area.y + dpx(50), dpx(120), dpx(40)};
    int32_t x = 4 * Q16_PX;
    int i;

    for (i = 0; i < 6; ++i) {
        x += RADII_Q16[i];
        ((void)SHOW(rmgui_draw_aa_disc), showcase_rmgui_draw_aa_disc)(target, prepare, area, at(area, x + i * Q16_PX / 3, 20 * Q16_PX + i * Q16_PX / 3),
                                 dpx_q16(RADII_Q16[i]), i % 2 ? AMBER : RED, RMGUI_DRAW_MODE_OVER);
        x += RADII_Q16[i] + 6 * Q16_PX;
    }
    showcase_rmgui_draw_aa_disc(target, prepare, rmgui_rect_intersect(clip, area),
                       at(area, 70 * Q16_PX + Q16_PX / 3, 76 * Q16_PX), dpx_q16(24 * Q16_PX),
                       BLUE, RMGUI_DRAW_MODE_OVER);
    showcase_rmgui_draw_rect(target, prepare, clip, WHITE);
}

/* Concentric rings, band 0.5 px outermost to 4 px innermost, and a
 * translucent ring over them. */
static void paint_aa_rings(rmgui_target_t *target, int prepare, rmgui_rect_t area)
{
    static const int32_t BANDS_Q16[5] = {Q16_PX / 2, Q16_PX, 3 * Q16_PX / 2, 5 * Q16_PX / 2,
                                         4 * Q16_PX};
    int32_t outer = 44 * Q16_PX;
    int i;

    for (i = 0; i < 5; ++i) {
        ((void)SHOW(rmgui_draw_aa_ring), showcase_rmgui_draw_aa_ring)(target, prepare, area, at(area, 60 * Q16_PX, 47 * Q16_PX + Q16_PX / 2),
                                 dpx_q16(outer), dpx_q16(outer - BANDS_Q16[i]),
                                 i % 2 ? GREEN : WHITE, RMGUI_DRAW_MODE_OVER);
        outer -= BANDS_Q16[i] + 5 * Q16_PX;
    }
    showcase_rmgui_draw_aa_ring(target, prepare, area, at(area, 120 * Q16_PX + Q16_PX / 4, 47 * Q16_PX),
                       dpx_q16(34 * Q16_PX), dpx_q16(22 * Q16_PX), with_alpha(BLUE, 160),
                       RMGUI_DRAW_MODE_OVER);
}

/* Seven lines of widths 0.5 to 6.5 px, BUTT capped in the upper half and
 * ROUND capped in the lower. */
static void paint_aa_lines(rmgui_target_t *target, int prepare, rmgui_rect_t area)
{
    int i;

    for (i = 0; i < 7; ++i) {
        int32_t x = (10 + i * 28) * Q16_PX, w = dpx_q16(i * Q16_PX + Q16_PX / 2);
        ((void)SHOW(rmgui_draw_aa_line), showcase_rmgui_draw_aa_line)(target, prepare, area, at(area, x, 40 * Q16_PX),
                                 at(area, x + 14 * Q16_PX, 6 * Q16_PX), w,
                                 SHOW(RMGUI_DRAW_CAP_BUTT), RED, RMGUI_DRAW_MODE_OVER);
        showcase_rmgui_draw_aa_line(target, prepare, area, at(area, x, 56 * Q16_PX),
                           at(area, x + 14 * Q16_PX, 90 * Q16_PX), w,
                           SHOW(RMGUI_DRAW_CAP_ROUND), BLUE, RMGUI_DRAW_MODE_OVER);
    }
}

/* A triangle and a hexagon OVER; three overlapping lights in ADD. */
static void paint_aa_polygons(rmgui_target_t *target, int prepare, rmgui_rect_t area,
                              rmgui_draw_point_t shape[6])
{
    /* A hexagon about (64, 44) logical px, and the three lights' centres. */
    static const int HEX[6][2] = {{64, 20}, {84, 32}, {84, 56}, {64, 68}, {44, 56}, {44, 32}};
    static const int LIGHT_AT[3][2] = {{140, 34}, {128, 56}, {152, 56}};
    static const rmgui_color_t LIGHTS[3] = {{255, 60, 40, 200}, {60, 255, 80, 200},
                                            {60, 100, 255, 200}};
    int i, l;

    shape[0] = at(area, 4 * Q16_PX, 88 * Q16_PX);
    shape[1] = at(area, 20 * Q16_PX + Q16_PX / 3, 6 * Q16_PX);
    shape[2] = at(area, 38 * Q16_PX, 80 * Q16_PX);
    ((void)SHOW(rmgui_draw_aa_polygon), showcase_rmgui_draw_aa_polygon)(target, prepare, area, shape, 3, AMBER, RMGUI_DRAW_MODE_OVER);
    for (i = 0; i < 6; ++i)
        shape[i] = at(area, HEX[i][0] * Q16_PX + Q16_PX / 2, (HEX[i][1] + 4) * Q16_PX);
    showcase_rmgui_draw_aa_polygon(target, prepare, area, shape, 6, GREEN, RMGUI_DRAW_MODE_OVER);
    for (l = 0; l < 3; ++l) {
        for (i = 0; i < 6; ++i)
            shape[i] = at(area, (LIGHT_AT[l][0] * 4 + (HEX[i][0] - 64) * 3) * Q16_PX / 4,
                          (LIGHT_AT[l][1] * 4 + (HEX[i][1] - 44) * 3) * Q16_PX / 4);
        showcase_rmgui_draw_aa_polygon(target, prepare, area, shape, 6, LIGHTS[l], RMGUI_DRAW_MODE_ADD);
    }
}

/* `c` moved by the logical px (dx, dy) times `length`, in device Q16. */
static rmgui_draw_point_t along(rmgui_draw_point_t c, int dx, int dy, int length)
{
    int32_t d = dpx_q16(length * Q16_PX);
    rmgui_draw_point_t p = {c.x_q16 + dx * d, c.y_q16 + dy * d};
    return p;
}

/* The crosshair about the device Q16 point `c` with the anti-aliased
 * shapes, clipped to `clip`. */
static void crosshair_aa(rmgui_target_t *target, int prepare, rmgui_rect_t clip, rmgui_draw_point_t c)
{
    int d, s;

    showcase_rmgui_draw_aa_ring(target, prepare, clip, c, dpx_q16(CROSS_RING_OUTER * Q16_PX),
                       dpx_q16(CROSS_RING_INNER * Q16_PX), RED, RMGUI_DRAW_MODE_OVER);
    showcase_rmgui_draw_aa_disc(target, prepare, clip, c, dpx_q16(CROSS_DOT * Q16_PX), RED, RMGUI_DRAW_MODE_OVER);
    for (d = 0; d < 4; ++d)
        for (s = 0; s < 2; ++s) {
            int dx = d == 0 ? 1 : d == 1 ? -1 : 0, dy = d == 2 ? 1 : d == 3 ? -1 : 0;
            showcase_rmgui_draw_aa_line(target, prepare, clip, along(c, dx, dy, CROSS_BARS[s][0]),
                               along(c, dx, dy, CROSS_BARS[s][1]),
                               dpx_q16(CROSS_BAR_W * Q16_PX), RMGUI_DRAW_CAP_BUTT, GREEN,
                               RMGUI_DRAW_MODE_OVER);
        }
}

/* The same crosshair hard-edged, about the device pixel corner (cx, cy):
 * a rounded fill, the ring's pixels by their centres, rect bars. */
static void crosshair_hard(rmgui_target_t *target, int prepare, int cx, int cy)
{
    int outer = dpx(CROSS_RING_OUTER), inner = dpx(CROSS_RING_INNER), dot = dpx(CROSS_DOT);
    int bar = dpx(CROSS_BAR_W);
    int x, y, s;

    if (show_is_native(target)) {
        if (!prepare) for (y = -outer; y < outer; ++y) {
            int run = -outer - 1;
            for (x = -outer; x <= outer; ++x) {
                int64_t r2 = (int64_t)(2 * x + 1) * (2 * x + 1) + (int64_t)(2 * y + 1) * (2 * y + 1);
                int enabled = x < outer && r2 < 4 * (int64_t)outer * outer &&
                    r2 >= 4 * (int64_t)inner * inner;
                if (enabled && run < -outer) run = x;
                if (!enabled && run >= -outer) {
                    pixel_run(target, prepare, cx + run, cy + y, x - run, RED);
                    run = -outer - 1;
                }
            }
        }
    } else {
        for (y = -outer; y < outer; ++y)
            for (x = -outer; x < outer; ++x) {
                int64_t r2 = (int64_t)(2 * x + 1) * (2 * x + 1) + (int64_t)(2 * y + 1) * (2 * y + 1);
                if (r2 < 4 * (int64_t)outer * outer && r2 >= 4 * (int64_t)inner * inner)
                    showcase_rmgui_draw_pixel(target, prepare, cx + x, cy + y, RED);
            }
    }
    showcase_rmgui_draw_fill_rounded(target, prepare, (rmgui_rect_t){cx - dot, cy - dot, 2 * dot, 2 * dot}, dot,
                            RED);
    for (s = 0; s < 2; ++s) {
        int near = dpx(CROSS_BARS[s][0]), len = dpx(CROSS_BARS[s][1]) - near;
        showcase_rmgui_draw_fill_rect(target, prepare, (rmgui_rect_t){cx + near, cy - bar / 2, len, bar}, GREEN);
        showcase_rmgui_draw_fill_rect(target, prepare, (rmgui_rect_t){cx - near - len, cy - bar / 2, len, bar}, GREEN);
        showcase_rmgui_draw_fill_rect(target, prepare, (rmgui_rect_t){cx - bar / 2, cy + near, bar, len}, GREEN);
        showcase_rmgui_draw_fill_rect(target, prepare, (rmgui_rect_t){cx - bar / 2, cy - near - len, bar, len}, GREEN);
    }
}

/* The scope crosshair twice about the same pixel corner of each half:
 * anti-aliased in the left half, hard-edged in the right. */
static void paint_crosshair(rmgui_target_t *target, int prepare, rmgui_rect_t area)
{
    int half = area.w / 2;
    rmgui_rect_t left = {area.x, area.y, half, area.h};
    int cy = area.y + dpx(INNER_H / 2);
    rmgui_draw_point_t c = {(area.x + half / 2) * Q16_PX, cy * Q16_PX};

    crosshair_aa(target, prepare, left, c);
    crosshair_hard(target, prepare, area.x + half + half / 2, cy);
}

static void paint_draw(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                       int cell)
{
    const rmgui_style_colors_t *colors = &g.style.colors;
    rmgui_rect_t area;
    draw_paint_scratch_t paint_scratch;

    (void)index;
    if (cell == CELL_SCRATCH) {
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, resize_button.states, &paint_scratch.style) == 0)
            ((void)SHOW(rmgui_button_paint), showcase_rmgui_button_paint)(target, prepare, &g.font, &paint_scratch.style, node->rect, node->clip,
                                     RESIZE_LABEL);
        return;
    }
    /* The primitives clip to the surface, not to a node: a canvas the kernel
     * clipped is left blank rather than painted outside its box. */
    if (!rect_inside(node->rect, node->clip))
        return;
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             node->rect, node->clip) != 1)
        showcase_rmgui_draw_rect(target, prepare, node->rect, colors->border);
    area = inset(node->rect, dpx(CANVAS_MARGIN));
    switch ((draw_cell_t)cell) {
    case CELL_PIXEL:
        paint_pixels(target, prepare, area, colors->text);
        break;
    case CELL_HATCH:
        paint_hatch(target, prepare, area);
        break;
    case CELL_RECT:
        paint_rects(target, prepare, area, &paint_scratch.boxes[0]);
        break;
    case CELL_ROUNDED:
        paint_rounded(target, prepare, area);
        break;
    case CELL_LINE:
        paint_fan(target, prepare, area);
        break;
    case CELL_VGRAD:
        paint_vgrad(target, prepare, area, colors->text, paint_scratch.stops);
        break;
    case CELL_BLEND:
        paint_blend(target, prepare, area, &paint_scratch.boxes[0]);
        break;
    case CELL_BEVEL:
        paint_bevels(target, prepare, area, &paint_scratch.style);
        break;
    case CELL_INTERSECT:
        paint_intersect(target, prepare, area, paint_scratch.boxes);
        break;
    case CELL_FACE_BOX:
        paint_face_box(target, prepare, area, colors->text, &paint_scratch.style);
        break;
    case CELL_BLIT:
        paint_blit(target, prepare, area, 1);
        break;
    case CELL_BLIT_SCALED:
        paint_blit(target, prepare, area, 2);
        break;
    case CELL_BLIT_STRETCH:
        ((void)SHOW(rmgui_fb_blit_stretch), showcase_rmgui_fb_blit_stretch)(target, prepare, &scratch, area);
        break;
    case CELL_TEXT_CLIP:
        paint_text_clip(target, prepare, area, colors->text, colors->text_muted);
        break;
    case CELL_AA_DISC:
        paint_aa_discs(target, prepare, area);
        break;
    case CELL_AA_RING:
        paint_aa_rings(target, prepare, area);
        break;
    case CELL_AA_LINE:
        paint_aa_lines(target, prepare, area);
        break;
    case CELL_AA_POLYGON:
        paint_aa_polygons(target, prepare, area, paint_scratch.shape);
        break;
    case CELL_CROSSHAIR:
        paint_crosshair(target, prepare, area);
        break;
    case CELL_SCRATCH:
    case CELL_COUNT:
    default:
        break;
    }
}

/* ------------------------------------------------------ input, lifetime */

static int event_draw(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t r;

    if (cell != CELL_SCRATCH)
        return 0;
    r = SHOW(rmgui_button_input)(&resize_button, node_rect(index), in);
    note_result("draw-resize", r);
    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        resize_scratch();
    return r.consumed;
}

static int hotspots_draw(void)
{
    size_t index = 0;
    if (rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, CELL_SCRATCH), &index) != 0)
        return 0;
    return push_hotspot("draw-resize", RESIZE_LABEL, g.page, node_rect(index));
}

static void leave_draw(void)
{
    SHOW(rmgui_fb_free)(&scratch);
    scratch_large = 0;
    memset(&resize_button, 0, sizeof resize_button);
}

static const page_hooks_t BASICS_TOPIC = {build_draw, paint_draw, event_draw, hotspots_draw,
                                          leave_draw, NULL, NULL, NULL};

enum { DRAW_BASICS, DRAW_GRADIENTS, DRAW_STROKES, DRAW_SKINFILL, DRAW_PATHS, DRAW_VIEW_COUNT };
static const char *const DRAW_VIEW_LABELS[DRAW_VIEW_COUNT] = {
    "BASICS", "GRADIENTS", "STROKES", "SKIN FILLS", "PATHS"};
static topic_views_t draw_views = {
    .labels = DRAW_VIEW_LABELS, .count = DRAW_VIEW_COUNT, .tag = TAG_DRAW_VIEWS};

static const page_hooks_t *draw_topic(void)
{
    switch (draw_views.selected) {
    case DRAW_GRADIENTS:
        return &GRADIENTS_TOPIC;
    case DRAW_STROKES:
        return &STROKES_TOPIC;
    case DRAW_SKINFILL:
        return &SKINFILL_TOPIC;
    case DRAW_PATHS:
        return &PATHS_TOPIC;
    default:
        return &BASICS_TOPIC;
    }
}

static int build_draw_page(int parent)
{
    if (topic_views_build(&draw_views, parent) != 0)
        return -1;
    return draw_topic()->build(parent);
}

static void paint_draw_page(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                            int cell)
{
    if (cell >= TOPIC_VIEW_CELL_BASE) {
        topic_views_paint(target, prepare, &draw_views, node, cell);
        return;
    }
    draw_topic()->paint(target, prepare, index, node, cell);
}

static int event_draw_page(size_t index, int cell, const rmgui_input_t *in)
{
    const page_hooks_t *topic = draw_topic();
    if (cell >= TOPIC_VIEW_CELL_BASE)
        return topic_views_event(&draw_views, cell, in, topic);
    return topic->event != NULL ? topic->event(index, cell, in) : 0;
}

static int hotspots_draw_page(void)
{
    const page_hooks_t *topic = draw_topic();
    if (topic_views_hotspots(&draw_views) != 0)
        return -1;
    return topic->hotspots != NULL ? topic->hotspots() : 0;
}

static void leave_draw_page(void)
{
    const page_hooks_t *topic = draw_topic();
    if (topic->leave != NULL)
        topic->leave();
    topic_views_reset(&draw_views, 0);
}

static unsigned advance_draw_page(uint16_t dt_ms)
{
    const page_hooks_t *topic = draw_topic();
    return topic->advance != NULL ? topic->advance(dt_ms) : 0u;
}

static int context_draw_page(int x, int y)
{
    const page_hooks_t *topic = draw_topic();
    return topic->context != NULL ? topic->context(x, y) : 0;
}

static int command_draw_page(int command)
{
    const page_hooks_t *topic = draw_topic();
    return topic->command != NULL ? topic->command(command) : 0;
}

/* The selected DRAW view; selection survives device-scale rebuilds. */
const char *draw_view_label(void)
{
    return DRAW_VIEW_LABELS[draw_views.selected];
}

/* Reset DRAW's view for a new top-level navigation. */
void draw_view_reset(void)
{
    topic_views_reset(&draw_views, 1);
}

const page_hooks_t DRAW_PAGE = {
    build_draw_page, paint_draw_page, event_draw_page, hotspots_draw_page,
    leave_draw_page, advance_draw_page, context_draw_page, command_draw_page};
