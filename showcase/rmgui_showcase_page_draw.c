/*
 * rmgui_showcase_page_draw.c — the DRAW exhibit page: every draw.h and fb.h
 * primitive, rmgui_rect_intersect and the paint.h face-box and text painters,
 * each painted into a captioned canvas cell. A scratch framebuffer lives as
 * long as the page does: allocated when the page is built with none, resized
 * by the page's one button, freed when the page is left.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <string.h>

#define DRAW_COLUMNS 5
#define CELL_GAP 4
/* The scratch framebuffer's two sizes, toggled by the Resize button. */
#define SCRATCH_SMALL_W 48
#define SCRATCH_SMALL_H 32
#define SCRATCH_LARGE_W 64
#define SCRATCH_LARGE_H 48
/* A canvas's drawing area holds the larger scratch magnified twice. */
#define CANVAS_PAD 4
#define INNER_H (2 * SCRATCH_LARGE_H)
#define CANVAS_H (INNER_H + 2 * CANVAS_PAD)
/* The gradient row the vgrad cell marks and reads back. */
#define MARK_ROW (INNER_H / 3)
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
    CELL_COUNT
} draw_cell_t;

static const char *const CAPTIONS[CELL_COUNT] = {
    "rmgui_draw_pixel: 1 px and 4 px checkers",
    "rmgui_draw_hline, rmgui_draw_vline at a=160",
    "rmgui_draw_fill_rect a=128 and rmgui_draw_rect over stripes",
    "rmgui_draw_fill_rounded radius 0, 6, 16",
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
};

static const char RESIZE_LABEL[] = "Resize scratch";
static const char CLIPPED_TEXT[] = "rmgui_paint_text clips here";

static const rmgui_color_t RED = {214, 64, 56, 255};
static const rmgui_color_t GREEN = {64, 176, 88, 255};
static const rmgui_color_t BLUE = {56, 104, 214, 255};
static const rmgui_color_t AMBER = {236, 176, 40, 255};
static const rmgui_color_t WHITE = {255, 255, 255, 255};
static const rmgui_color_t INK = {24, 28, 36, 255};

/* The gradient's stops, rows counted from the top of the drawing area. */
static const rmgui_draw_vgrad_stop_t GRAD_STOPS[3] = {
    {0, {214, 64, 56, 255}},
    {INNER_H / 2, {236, 176, 40, 255}},
    {INNER_H - 1, {56, 104, 214, 255}}};

/* The blend cell's two colours: an opaque ground and a half-covering top. */
static const rmgui_color_t BLEND_UNDER = {56, 104, 214, 255};
static const rmgui_color_t BLEND_TOP = {236, 176, 40, 128};

/* The intersect cell's two rects, relative to the drawing area. */
static const rmgui_rect_t RECT_A = {8, 8, 72, 56};
static const rmgui_rect_t RECT_B = {44, 32, 80, 56};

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
        rmgui_color_t c = SHOW(rmgui_draw_vgrad_color)(GRAD_STOPS, 3, MARK_ROW);
        return text_slot(NULL, "row %d = %u,%u,%u", MARK_ROW, c.r, c.g, c.b);
    }
    case CELL_BLEND: {
        rmgui_color_t c = SHOW(rmgui_draw_blend)(BLEND_UNDER, BLEND_TOP);
        return text_slot(NULL, "top a=%u over under = %u,%u,%u a=%u",
                         BLEND_TOP.a, c.r, c.g, c.b, c.a);
    }
    case CELL_INTERSECT: {
        rmgui_rect_t both = SHOW(rmgui_rect_intersect)(RECT_A, RECT_B);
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

/* The Resize button: a BUTTON the width of its cell. */
static int add_resize_button(int parent)
{
    rmgui_layout_node_t button =
        node_new(node_id(TAG_EXHIBIT, CELL_SCRATCH), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    button.preferred_w = SHOW(rmgui_button_measure)(&g.font, &rs, RESIZE_LABEL, 0).w;
    button.preferred_h = TOGGLE_H;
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

    group.gap = CELL_GAP;
    group.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&group, parent, &group_index) != 0 ||
        add_paragraph((int)group_index, text_slot(NULL, "%s", CAPTIONS[cell]),
                      -1, 0, 0, 0) != 0)
        return -1;
    if (cell != CELL_SCRATCH) {
        rmgui_layout_node_t canvas =
            node_new(node_id(TAG_EXHIBIT, cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
        canvas.preferred_h = CANVAS_H;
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
    uint16_t handle = 0;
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
    for (i = 0; i < DRAW_COLUMNS; ++i) {
        grid.columns[i].kind = RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE;
        grid.columns[i].value = 1;
    }
    grid.column_gap = MARGIN;
    grid.row_gap = ROW_GAP;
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

static void paint_pixels(rmgui_rect_t area, rmgui_color_t color)
{
    void (*pixel)(rmgui_fb_t *, int, int, rmgui_color_t) = SHOW(rmgui_draw_pixel);
    int x, y;

    for (y = 0; y < area.h; ++y)
        for (x = 0; x < area.w; ++x) {
            int size = x < area.w / 2 ? 1 : 4;
            if (((x / size) + (y / size)) & 1)
                pixel(&g.fb, area.x + x, area.y + y, color);
        }
}

static void paint_hatch(rmgui_rect_t area)
{
    int i;
    for (i = 0; i < area.h; i += 6)
        SHOW(rmgui_draw_hline)(&g.fb, area.x, area.y + i, area.w,
                               with_alpha(RED, 160));
    for (i = 0; i < area.w; i += 6)
        SHOW(rmgui_draw_vline)(&g.fb, area.x + i, area.y, area.h,
                               with_alpha(BLUE, 160));
}

static void paint_rects(rmgui_rect_t area)
{
    rmgui_rect_t box = {area.x + area.w / 4, area.y + area.h / 4, area.w / 2,
                        area.h / 2};
    int i;

    for (i = 0; i * 8 < area.w; ++i)
        SHOW(rmgui_draw_fill_rect)(&g.fb,
                                   (rmgui_rect_t){area.x + i * 8, area.y, 4, area.h},
                                   (i & 1) ? GREEN : AMBER);
    SHOW(rmgui_draw_fill_rect)(&g.fb, box, with_alpha(BLUE, 128));
    SHOW(rmgui_draw_rect)(&g.fb, box, WHITE);
    SHOW(rmgui_draw_rect)(&g.fb, area, RED);
}

static void paint_rounded(rmgui_rect_t area)
{
    static const int RADII[3] = {0, 6, 16};
    int w = (area.w - 2 * CANVAS_PAD) / 3;
    int i;

    for (i = 0; i < 3; ++i)
        SHOW(rmgui_draw_fill_rounded)(
            &g.fb, (rmgui_rect_t){area.x + i * (w + CANVAS_PAD), area.y, w, area.h},
            RADII[i], i == 1 ? GREEN : BLUE);
}

static void paint_fan(rmgui_rect_t area)
{
    int x0 = area.x;
    int y0 = area.y + area.h - 1;
    int i;

    for (i = 0; i <= 8; ++i) {
        SHOW(rmgui_draw_line)(&g.fb, x0, y0, area.x + i * (area.w - 1) / 8, area.y,
                              RED);
        SHOW(rmgui_draw_line)(&g.fb, x0, y0, area.x + area.w - 1,
                              y0 - i * (area.h - 1) / 8, BLUE);
    }
}

static void paint_vgrad(rmgui_rect_t area, rmgui_color_t ink)
{
    rmgui_rect_t ramp = {area.x, area.y, area.w * 2 / 3, area.h};
    rmgui_rect_t swatch = {ramp.x + ramp.w + CANVAS_PAD, area.y + MARK_ROW - 8,
                           area.w - ramp.w - CANVAS_PAD, 17};

    SHOW(rmgui_draw_vgrad)(&g.fb, ramp, GRAD_STOPS, 3);
    rmgui_fb_fill_rect(&g.fb, swatch,
                       SHOW(rmgui_draw_vgrad_color)(GRAD_STOPS, 3, MARK_ROW));
    /* The marker: a tick at the ramp's right edge on the row the swatch
     * reports. */
    rmgui_draw_hline(&g.fb, ramp.x + ramp.w - 6, area.y + MARK_ROW, 6 + CANVAS_PAD,
                     ink);
}

static void paint_blend(rmgui_rect_t area)
{
    int w = (area.w - 2 * CANVAS_PAD) / 3;
    rmgui_rect_t under = {area.x, area.y, w, area.h};
    rmgui_rect_t top = {under.x + w + CANVAS_PAD, area.y, w, area.h};
    rmgui_rect_t blended = {top.x + w + CANVAS_PAD, area.y, w, area.h / 2};
    rmgui_rect_t painted = {blended.x, area.y + area.h / 2, w,
                            area.h - area.h / 2};

    rmgui_fb_fill_rect(&g.fb, under, BLEND_UNDER);
    rmgui_fb_fill_rect(&g.fb, top, with_alpha(BLEND_TOP, 255));
    /* Upper half: the colour rmgui_draw_blend computes; lower half: the top
     * blended over the ground by rmgui_draw_fill_rect. They are the same. */
    rmgui_fb_fill_rect(&g.fb, blended, SHOW(rmgui_draw_blend)(BLEND_UNDER, BLEND_TOP));
    rmgui_fb_fill_rect(&g.fb, painted, BLEND_UNDER);
    rmgui_draw_fill_rect(&g.fb, painted, BLEND_TOP);
}

static void paint_bevels(rmgui_rect_t area)
{
    rmgui_style_resolved_t rs;
    int w = (area.w - CANVAS_PAD) / 2;
    rmgui_rect_t raised = {area.x, area.y, w, area.h};
    rmgui_rect_t recessed = {area.x + w + CANVAS_PAD, area.y, w, area.h};

    if (resolve(RMGUI_STYLE_CLASS_WINDOW_FRAME, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    rmgui_fb_fill_rect(&g.fb, raised, rs.button_face);
    rmgui_fb_fill_rect(&g.fb, recessed, rs.button_face);
    /* Two nested rings each: the 2 px bevel of a classic control. */
    SHOW(rmgui_draw_bevel_raised)(&g.fb, raised, rs.bevel_light, rs.bevel_dark);
    SHOW(rmgui_draw_bevel_raised)(&g.fb, inset(raised, 1), rs.bevel_light,
                                  rs.bevel_dark);
    SHOW(rmgui_draw_bevel_recessed)(&g.fb, recessed, rs.bevel_light, rs.bevel_dark);
    SHOW(rmgui_draw_bevel_recessed)(&g.fb, inset(recessed, 1), rs.bevel_light,
                                    rs.bevel_dark);
}

static void paint_intersect(rmgui_rect_t area)
{
    rmgui_rect_t a = offset(RECT_A, area);
    rmgui_rect_t b = offset(RECT_B, area);

    rmgui_draw_fill_rect(&g.fb, SHOW(rmgui_rect_intersect)(a, b),
                         with_alpha(AMBER, 176));
    rmgui_draw_rect(&g.fb, a, RED);
    rmgui_draw_rect(&g.fb, b, BLUE);
}

static void paint_face_box(rmgui_rect_t area, rmgui_color_t accent)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t box = inset(area, 8);

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    SHOW(rmgui_paint_box)(&g.fb, box, &rs);
    rmgui_draw_rect(&g.fb,
                    SHOW(rmgui_paint_content_box)(
                        box, SHOW(rmgui_paint_face_inset)(RMGUI_STYLE_CLASS_BUTTON,
                                                          &rs)),
                    accent);
}

/* The scratch at (x, y), at `scale`, when that lands inside `area`. */
static void paint_blit(rmgui_rect_t area, int scale)
{
    rmgui_rect_t dst = {area.x, area.y, scratch.width * scale,
                        scratch.height * scale};
    if (!rect_inside(dst, area))
        return;
    if (scale == 1)
        SHOW(rmgui_fb_blit)(&g.fb, &scratch, dst.x, dst.y);
    else
        SHOW(rmgui_fb_blit_scaled)(&g.fb, &scratch, dst.x, dst.y, scale);
}

static void paint_text_clip(rmgui_rect_t area, rmgui_color_t ink,
                            rmgui_color_t edge)
{
    int line_h = rmgui_font_line_height(SHEET_FONT_PX);
    rmgui_rect_t narrow = {area.x, area.y + line_h + 8, area.w * 3 / 5,
                           line_h + 8};

    SHOW(rmgui_paint_text)(&g.fb, &g.font, area, area, area.x, area.y + 4,
                           CLIPPED_TEXT, sizeof CLIPPED_TEXT - 1u, SHEET_FONT_PX,
                           ink);
    SHOW(rmgui_paint_text)(&g.fb, &g.font, area, narrow, area.x, narrow.y + 4,
                           CLIPPED_TEXT, sizeof CLIPPED_TEXT - 1u, SHEET_FONT_PX,
                           ink);
    rmgui_draw_rect(&g.fb, narrow, edge);
}

static void paint_draw(size_t index, const rmgui_layout_snapshot_node_t *node,
                       int cell)
{
    const rmgui_style_colors_t *colors = &g.style.colors;
    rmgui_rect_t area;

    (void)index;
    if (cell == CELL_SCRATCH) {
        rmgui_style_resolved_t rs;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, resize_button.states, &rs) == 0)
            SHOW(rmgui_button_paint)(&g.fb, &g.font, &rs, node->rect, node->clip,
                                     RESIZE_LABEL);
        return;
    }
    /* The primitives clip to the surface, not to a node: a canvas the kernel
     * clipped is left blank rather than painted outside its box. */
    if (!rect_inside(node->rect, node->clip))
        return;
    rmgui_draw_rect(&g.fb, node->rect, colors->border);
    area = inset(node->rect, CANVAS_PAD);
    switch ((draw_cell_t)cell) {
    case CELL_PIXEL:
        paint_pixels(area, colors->text);
        break;
    case CELL_HATCH:
        paint_hatch(area);
        break;
    case CELL_RECT:
        paint_rects(area);
        break;
    case CELL_ROUNDED:
        paint_rounded(area);
        break;
    case CELL_LINE:
        paint_fan(area);
        break;
    case CELL_VGRAD:
        paint_vgrad(area, colors->text);
        break;
    case CELL_BLEND:
        paint_blend(area);
        break;
    case CELL_BEVEL:
        paint_bevels(area);
        break;
    case CELL_INTERSECT:
        paint_intersect(area);
        break;
    case CELL_FACE_BOX:
        paint_face_box(area, colors->text);
        break;
    case CELL_BLIT:
        paint_blit(area, 1);
        break;
    case CELL_BLIT_SCALED:
        paint_blit(area, 2);
        break;
    case CELL_BLIT_STRETCH:
        SHOW(rmgui_fb_blit_stretch)(&g.fb, &scratch, area);
        break;
    case CELL_TEXT_CLIP:
        paint_text_clip(area, colors->text, colors->text_dim);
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

const page_hooks_t DRAW_PAGE = {build_draw, paint_draw, event_draw, hotspots_draw,
                                leave_draw, NULL};
