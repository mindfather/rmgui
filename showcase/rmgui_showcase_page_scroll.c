/*
 * rmgui_showcase_page_scroll.c — the SCROLL exhibit page: three kernel SCROLL
 * viewports (one per rmgui_scroll_axes_t, one per scrollbar visibility) and a
 * host-painted pane that owns its rmgui_scroll_t outright. Wheels, thumb and
 * track presses go to rmgui_scroll_input; a press on the content pans it by
 * writing the offsets, which is the host driving the kernel-held state.
 * Every caption is read back from the declaration and the live state, at
 * paint time. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* Page-local cell ids of the page's ROLE_EXHIBIT nodes. */
enum {
    CELL_READOUT,
    CELL_Y_CAPTION,
    CELL_Y,
    CELL_BOTH_CAPTION,
    CELL_BOTH,
    CELL_HOST_CAPTION,
    CELL_HOST,
    CELL_TOP,
    CELL_BOTTOM,
    CELL_X_CAPTION,
    CELL_X,
    CELL_COUNT
};

/* Content ids start past the cells: node_id(TAG_EXHIBIT, CONTENT_BASE + n). */
#define CONTENT_BASE 64u
#define CAPTION_LINES 5
#define READOUT_LINES 2
#define ROW_COUNT 20
#define ROW_H 28
#define CHIP_COUNT 14
#define CHIP_W 112
#define GRID_COLUMNS 6
#define GRID_ROWS 4
#define GRID_CELL_W 150
#define GRID_CELL_H 110
#define X_PANE_H 40
#define CONTENT_PAD 4
/* Tall enough that the proportional thumb falls under RMGUI_SCROLL_MIN_THUMB
 * at the default sheet, so the floor is what the viewer sees. */
#define HOST_LINES 500
#define HOST_PAD 4

/* One kernel viewport: how it is declared. The caption names what the
 * kernel holds, not these values. */
typedef struct {
    int cell;
    int caption;
    const char *hotspot;
    rmgui_layout_overflow_t overflow;
    rmgui_scroll_axes_t axes;
    rmgui_scroll_visibility_t scrollbar;
} pane_row_t;

static const pane_row_t PANES[] = {
    {CELL_Y, CELL_Y_CAPTION, "scroll-y", RMGUI_LAYOUT_OVERFLOW_SCROLL_Y,
     RMGUI_SCROLL_AXES_Y, RMGUI_SCROLL_VISIBILITY_AUTOMATIC},
    {CELL_BOTH, CELL_BOTH_CAPTION, "scroll-both", RMGUI_LAYOUT_OVERFLOW_SCROLL_BOTH,
     RMGUI_SCROLL_AXES_BOTH, RMGUI_SCROLL_VISIBILITY_ALWAYS},
    {CELL_X, CELL_X_CAPTION, "scroll-x", RMGUI_LAYOUT_OVERFLOW_SCROLL_X,
     RMGUI_SCROLL_AXES_X, RMGUI_SCROLL_VISIBILITY_HIDDEN}};
#define PANE_COUNT (sizeof PANES / sizeof PANES[0])

/* Node index of every cell in the current tree, and the content id counter. */
static size_t cell_nodes[CELL_COUNT];
static unsigned content_serial;

/* The host pane's scroll state: key 0, no kernel node behind it. It holds
 * device px, so leaving the page restores it to HOST_BOOT (at the top). */
#define HOST_BOOT                                                              \
    {0, RMGUI_SCROLL_AXES_Y, RMGUI_SCROLL_VISIBILITY_AUTOMATIC,                \
     RMGUI_SCROLL_BAR_WIDTH, 0, 0, 0, 0, 0, 0,                                  \
     0, 0, 0, 0, 0, 0, 0, 0, 0, 0}
static rmgui_scroll_t host = HOST_BOOT;

/* The Top/Bottom buttons' element states (index 0 Top, 1 Bottom). */
static rmgui_button_t buttons[2];

/* A content drag: the pane `cell` follows the pointer from where it was
 * pressed; cell < 0 while none is held. */
static struct {
    int cell;
    int x, y, offset_x, offset_y;
} pan = {-1, 0, 0, 0, 0};

/* The last wheel that moved a pane, for the notch readout. */
static struct {
    const char *pane; /* NULL: none yet */
    int notches;
    char axis;
    int before, after;
} last_wheel;

/* Per-frame hotspot labels: one per viewport plus the host pane. */
static char pane_labels[PANE_COUNT + 1][96];

static int line_height(void)
{
    return rmgui_font_line_height(body_px());
}

static const pane_row_t *pane_of(int cell)
{
    size_t i;
    for (i = 0; i < PANE_COUNT; ++i) {
        if (PANES[i].cell == cell)
            return &PANES[i];
    }
    return NULL;
}

static const char *pane_name(int cell)
{
    const pane_row_t *row = pane_of(cell);
    return row != NULL ? row->hotspot : "scroll-pane";
}

/* The live state behind pane `cell`: the kernel's for a viewport, the page's
 * own for the host pane; NULL when the viewport is not in the tree. */
static rmgui_scroll_t *state_of(int cell)
{
    if (cell == CELL_HOST)
        return &host;
    return SHOW(rmgui_layout_scroll_state)(&g.kernel,
                                           node_declared(cell_nodes[cell]).scroll);
}

/* Largest horizontal offset: the kernel publishes only the vertical one. */
static int max_offset_x(const rmgui_scroll_t *s)
{
    return s->content_w > s->viewport_w ? s->content_w - s->viewport_w : 0;
}

/* --------------------------------------------------------------- build */

static int add_cell(int parent, int cell, rmgui_layout_node_kind_t kind,
                    int preferred_h, unsigned flex)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, (unsigned)cell), kind);
    node.preferred_h = preferred_h;
    node.flex = flex;
    node.min_w = 0;
    node.min_h = 0;
    return exhibit_node(&node, parent, cell, &cell_nodes[cell]);
}

/*
 * A box. A viewport claims all the space it is offered, so a box holding one
 * cannot be sized by measurement: `grow` gives it a one-pixel basis on its
 * parent's main axis (`along_x` when the parent is an HBOX) and flex 1, so
 * it takes its share of what the parent has left.
 */
static int add_box(int parent, rmgui_layout_node_kind_t kind, int gap,
                   int grow, int along_x, size_t *out_index)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, CONTENT_BASE + content_serial++), kind);
    node.gap = gap;
    node.min_w = 0;
    node.min_h = 0;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (grow) {
        node.flex = 1;
        if (along_x)
            node.preferred_w = 1;
        else
            node.preferred_h = 1;
    }
    return node_append(&node, parent, out_index);
}

/* One scrolled item, painted by the host as a list row. */
static int add_item(int parent, int w, int h, const char *text)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, CONTENT_BASE + content_serial++),
                 RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
    size_t index = 0;
    node.text = text;
    node.font_px = body_px();
    node.preferred_w = w;
    node.preferred_h = h;
    node.pad_l = node.pad_r = dpx(DEMO_CHILD_PAD_X) + RMGUI_PAINT_STROKE_PX;
    node.pad_t = node.pad_b = dpx(DEMO_CHILD_PAD_Y) + RMGUI_PAINT_STROKE_PX;
    if (node_append(&node, parent, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_DEMO_BOX;
    return 0;
}

static int add_content(int pane, int cell)
{
    size_t box = 0;
    int i;

    switch (cell) {
    case CELL_Y:
        if (add_box(pane, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(2), 0, 0, &box) != 0)
            return -1;
        for (i = 0; i < ROW_COUNT; ++i) {
            if (add_item((int)box, 0, dpx(ROW_H),
                         text_slot(NULL, "row %02d of %d", i + 1, ROW_COUNT)) != 0)
                return -1;
        }
        return 0;
    case CELL_X:
        if (add_box(pane, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(ROW_GAP), 0, 0, &box) != 0)
            return -1;
        for (i = 0; i < CHIP_COUNT; ++i) {
            if (add_item((int)box, dpx(CHIP_W), dpx(ROW_H),
                         text_slot(NULL, "chip %02d", i + 1)) != 0)
                return -1;
        }
        return 0;
    case CELL_BOTH: {
        rmgui_layout_grid_t grid;
        rmgui_layout_node_t node =
            node_new(node_id(TAG_EXHIBIT, CONTENT_BASE + content_serial++),
                     RMGUI_LAYOUT_NODE_KIND_GRID);
        memset(&grid, 0, sizeof grid);
        grid.column_count = GRID_COLUMNS;
        for (i = 0; i < GRID_COLUMNS; ++i) {
            grid.columns[i].kind = RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED;
            grid.columns[i].value = dpx(GRID_CELL_W);
        }
        grid.column_gap = grid.row_gap = dpx(ROW_GAP);
        if (rmgui_layout_grid_declare(&g.kernel, &grid, &node.grid) != 0 ||
            node_append(&node, pane, &box) != 0)
            return -1;
        for (i = 0; i < GRID_COLUMNS * GRID_ROWS; ++i) {
            if (add_item((int)box, dpx(GRID_CELL_W), dpx(GRID_CELL_H),
                         text_slot(NULL, "row %d, column %d",
                                   i / GRID_COLUMNS + 1,
                                   i % GRID_COLUMNS + 1)) != 0)
                return -1;
        }
        return 0;
    }
    default:
        return -1;
    }
}

/* A kernel viewport: its scroll state keyed by the node id (so the offsets
 * survive every rebuild), the node carrying the handle, and its content. */
static int add_viewport(int parent, const pane_row_t *row)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)row->cell), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_scroll_t declaration;

    memset(&declaration, 0, sizeof declaration);
    declaration.axes = row->axes;
    declaration.scrollbar = row->scrollbar;
    declaration.thickness = RMGUI_SCROLL_BAR_WIDTH;
    if (SHOW(rmgui_layout_scroll_declare)(&g.kernel, node.id, &declaration,
                                          &node.scroll) != 0)
        return -1;
    node.overflow = row->overflow;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    node.min_w = 0;
    node.min_h = 0;
    if (row->cell == CELL_X) {
        node.preferred_h = dpx(X_PANE_H);
    } else {
        node.preferred_h = 1;
        node.flex = 1;
    }
    if (exhibit_node(&node, parent, row->cell, &cell_nodes[row->cell]) != 0)
        return -1;
    return add_content((int)cell_nodes[row->cell], row->cell);
}

static int add_button(int parent, int cell, const char *label)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, (unsigned)cell),
                                        RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    node.preferred_w = rmgui_button_measure(&g.font, &rs, label, 0).w;
    node.preferred_h = dpx(TAB_H);
    node.focusable = 1;
    return exhibit_node(&node, parent, cell, &cell_nodes[cell]);
}

/* A column: its caption above what the caller appends. `grow`: one of the
 * pane row's equal shares. */
static int add_column(int parent, int caption, int grow, size_t *out_index)
{
    if (add_box(parent, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(ROW_GAP), grow, 1, out_index) != 0)
        return -1;
    return add_cell((int)*out_index, caption, RMGUI_LAYOUT_NODE_KIND_FIXED,
                    CAPTION_LINES * line_height(), 0);
}

/* The readout, a row of three columns (Y, BOTH, host pane) taking what the
 * sheet leaves, and the full-width X column under it. */
static int build_scroll(int parent)
{
    size_t row = 0, column = 0, bar = 0;

    content_serial = 0;
    if (add_cell(parent, CELL_READOUT, RMGUI_LAYOUT_NODE_KIND_FIXED,
                 READOUT_LINES * line_height(), 0) != 0 ||
        add_box(parent, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN), 1, 0, &row) != 0)
        return -1;
    if (add_column((int)row, CELL_Y_CAPTION, 1, &column) != 0 ||
        add_viewport((int)column, &PANES[0]) != 0 ||
        add_column((int)row, CELL_BOTH_CAPTION, 1, &column) != 0 ||
        add_viewport((int)column, &PANES[1]) != 0 ||
        add_column((int)row, CELL_HOST_CAPTION, 1, &column) != 0 ||
        add_cell((int)column, CELL_HOST, RMGUI_LAYOUT_NODE_KIND_FIXED, 0, 1) != 0 ||
        add_box((int)column, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN), 0, 0, &bar) != 0 ||
        add_button((int)bar, CELL_TOP, "Top") != 0 ||
        add_button((int)bar, CELL_BOTTOM, "Bottom") != 0)
        return -1;
    if (add_column(parent, CELL_X_CAPTION, 0, &column) != 0 ||
        add_viewport((int)column, &PANES[2]) != 0)
        return -1;
    return 0;
}

/* --------------------------------------------------------------- paint */

static void paint_lines(const rmgui_layout_snapshot_node_t *node,
                        char lines[][RMGUI_SHOWCASE_LINE_CAP], int count)
{
    int line_h = line_height();
    int i;
    for (i = 0; i < count; ++i)
        rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                         node->rect.y + i * line_h, lines[i], strlen(lines[i]),
                         body_px(), i == 0 ? g.style.colors.text
                                               : g.style.colors.text_dim);
}

static void paint_readout(const rmgui_layout_snapshot_node_t *node)
{
    static char lines[READOUT_LINES][RMGUI_SHOWCASE_LINE_CAP];

    (void)snprintf(lines[0], sizeof lines[0],
                   "bar %d px (RMGUI_SCROLL_BAR_WIDTH), min thumb %d px "
                   "(RMGUI_SCROLL_MIN_THUMB), one notch = %d px "
                   "(RMGUI_SCROLL_WHEEL_STEP)",
                   SHOW(RMGUI_SCROLL_BAR_WIDTH), SHOW(RMGUI_SCROLL_MIN_THUMB),
                   SHOW(RMGUI_SCROLL_WHEEL_STEP));
    if (last_wheel.pane == NULL)
        (void)snprintf(lines[1], sizeof lines[1],
                       "last wheel: none yet. Wheel over a pane, drag its "
                       "thumb, press its track, or drag its content.");
    else
        (void)snprintf(lines[1], sizeof lines[1],
                       "last wheel: %s, %d notch%s moved %c %d -> %d = %d px "
                       "per notch (rmgui_scroll_input)",
                       last_wheel.pane, last_wheel.notches,
                       last_wheel.notches == 1 || last_wheel.notches == -1 ? "" : "es",
                       last_wheel.axis, last_wheel.before, last_wheel.after,
                       last_wheel.notches != 0
                           ? (last_wheel.after - last_wheel.before) / last_wheel.notches
                           : 0);
    paint_lines(node, lines, READOUT_LINES);
}

/* A viewport's caption: the node's overflow and the kernel-held axes,
 * visibility and offsets, all read back; for a pane that scrolls x, how x
 * moves, since the scrollbar is vertical only. */
static void paint_viewport_caption(const rmgui_layout_snapshot_node_t *node,
                                   const pane_row_t *row)
{
    static char lines[CAPTION_LINES][RMGUI_SHOWCASE_LINE_CAP];
    rmgui_layout_node_t declared = node_declared(cell_nodes[row->cell]);
    const rmgui_scroll_t *s = state_of(row->cell);

    if (s == NULL)
        return;
    (void)snprintf(lines[0], sizeof lines[0], "overflow %s",
                   named(OVERFLOW_NAMES, NAMES_COUNT(OVERFLOW_NAMES),
                         (int)declared.overflow));
    (void)snprintf(lines[1], sizeof lines[1], "axes %s",
                   named(SCROLL_AXES_NAMES, NAMES_COUNT(SCROLL_AXES_NAMES),
                         (int)s->axes));
    (void)snprintf(lines[2], sizeof lines[2], "bar %s (%s)",
                   named(SCROLL_VISIBILITY_NAMES,
                         NAMES_COUNT(SCROLL_VISIBILITY_NAMES), (int)s->scrollbar),
                   s->bar_w > 0 ? "shown" : "no bar");
    (void)snprintf(lines[3], sizeof lines[3], "offset %d,%d of max %d,%d",
                   s->offset_x, s->offset_y, max_offset_x(s),
                   SHOW(rmgui_scroll_max_offset)(s));
    (void)snprintf(lines[4], sizeof lines[4], "%s",
                   s->axes == RMGUI_SCROLL_AXES_Y
                       ? ""
                       : "no horizontal bar in ABI 2: drag to pan x");
    paint_lines(node, lines, CAPTION_LINES);
}

static void paint_host_caption(const rmgui_layout_snapshot_node_t *node)
{
    static char lines[CAPTION_LINES][RMGUI_SHOWCASE_LINE_CAP];
    int proportional =
        host.content_h > 0 ? (int)((long long)host.bar_h * host.viewport_h /
                                   host.content_h)
                           : 0;

    (void)snprintf(lines[0], sizeof lines[0], "host pane: key %llu, no kernel node",
                   (unsigned long long)host.key);
    (void)snprintf(lines[1], sizeof lines[1],
                   "%d lines, rmgui_scroll_layout every frame", HOST_LINES);
    (void)snprintf(lines[2], sizeof lines[2], "offset %d of max %d",
                   host.offset_y, SHOW(rmgui_scroll_max_offset)(&host));
    (void)snprintf(lines[3], sizeof lines[3],
                   "thumb %d px (proportional %d, floor %d)", host.thumb_h,
                   proportional, RMGUI_SCROLL_MIN_THUMB);
    paint_lines(node, lines, CAPTION_LINES);
}

static void paint_well(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t box;
    if (resolve(RMGUI_STYLE_CLASS_FIELD, RMGUI_STYLE_STATE_NORMAL, &box) == 0)
        rmgui_paint_box(&g.fb, rmgui_rect_intersect(node->rect, node->clip), &box);
}

/* The host pane's content: only the lines the viewport shows, each at its
 * content position less offset_y, clipped left of the bar. */
static void paint_host(const rmgui_layout_snapshot_node_t *node)
{
    int line_h = line_height();
    rmgui_rect_t view = node->rect;
    char text[64];
    int i;

    paint_well(node);
    view.w -= host.bar_w;
    view = rmgui_rect_intersect(view, node->clip);
    for (i = (host.offset_y - dpx(HOST_PAD)) / line_h; i < HOST_LINES; ++i) {
        int y = node->rect.y + dpx(HOST_PAD) + i * line_h - host.offset_y;
        if (i < 0)
            continue;
        if (y >= view.y + view.h)
            break;
        (void)snprintf(text, sizeof text, "host line %03d of %d", i + 1, HOST_LINES);
        rmgui_paint_text(&g.fb, &g.font, view, node->clip, view.x + dpx(HOST_PAD), y,
                         text, strlen(text), body_px(), g.style.colors.text);
    }
    SHOW(rmgui_scroll_paint)(&g.fb, &host, node->clip);
}

static void paint_button(const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs;
    const rmgui_button_t *b = &buttons[cell == CELL_BOTTOM];
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)b->states, &rs) == 0)
        rmgui_button_paint(&g.fb, &g.font, &rs, node->rect, node->clip,
                           cell == CELL_TOP ? "Top" : "Bottom");
}

static void paint_scroll(size_t index, const rmgui_layout_snapshot_node_t *node,
                         int cell)
{
    const pane_row_t *row;
    size_t i;

    (void)index;
    switch (cell) {
    case CELL_READOUT:
        paint_readout(node);
        return;
    case CELL_HOST_CAPTION:
        paint_host_caption(node);
        return;
    case CELL_HOST:
        paint_host(node);
        return;
    case CELL_TOP:
    case CELL_BOTTOM:
        paint_button(node, cell);
        return;
    default:
        break;
    }
    for (i = 0; i < PANE_COUNT; ++i) {
        if (PANES[i].caption == cell)
            paint_viewport_caption(node, &PANES[i]);
    }
    row = pane_of(cell);
    if (row != NULL) {
        const rmgui_scroll_t *s = state_of(cell);
        paint_well(node);
        if (s != NULL)
            SHOW(rmgui_scroll_paint)(&g.fb, s, node->clip);
    }
}

/* --------------------------------------------------------------- input */

/* A press the scrollbar did not take grabs the content: moves write the
 * offsets (the kernel clamps and re-arranges on the next frame). */
static int pan_content(int cell, rmgui_scroll_t *s, const rmgui_input_t *in)
{
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        pan.cell = cell;
        pan.x = in->u.pointer.x;
        pan.y = in->u.pointer.y;
        pan.offset_x = s->offset_x;
        pan.offset_y = s->offset_y;
        return 1;
    case RMGUI_INPUT_KIND_POINTER_MOVE: {
        int x;
        if (pan.cell != cell)
            return 0;
        if (s->axes != RMGUI_SCROLL_AXES_Y) {
            x = pan.offset_x - (in->u.pointer.x - pan.x);
            s->offset_x = x < 0 ? 0 : x > max_offset_x(s) ? max_offset_x(s) : x;
        }
        if (s->axes != RMGUI_SCROLL_AXES_X)
            (void)SHOW(rmgui_scroll_set_offset)(s, pan.offset_y -
                                                       (in->u.pointer.y - pan.y));
        return 1;
    }
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (pan.cell != cell)
            return 0;
        pan.cell = -1;
        return in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE;
    default:
        return 0;
    }
}

static int pane_event(int cell, const rmgui_input_t *in)
{
    rmgui_scroll_t *s = state_of(cell);
    rmgui_input_result_t r;
    int before_x, before_y;

    if (s == NULL)
        return 0;
    before_x = s->offset_x;
    before_y = s->offset_y;
    r = SHOW(rmgui_scroll_input)(s, in);
    note_result(pane_name(cell), r);
    if (in->kind == RMGUI_INPUT_KIND_WHEEL &&
        r.kind == RMGUI_INPUT_RESULT_CHANGE) {
        int along_x = s->axes == RMGUI_SCROLL_AXES_X;
        last_wheel.pane = pane_name(cell);
        last_wheel.notches = in->u.wheel.notches;
        last_wheel.axis = along_x ? 'X' : 'Y';
        last_wheel.before = along_x ? before_x : before_y;
        last_wheel.after = along_x ? s->offset_x : s->offset_y;
    }
    if (r.consumed || in->kind == RMGUI_INPUT_KIND_WHEEL)
        return r.consumed;
    return pan_content(cell, s, in);
}

static int button_event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_button_t *b = &buttons[cell == CELL_BOTTOM];
    rmgui_input_result_t r = rmgui_button_input(b, node_rect(index), in);

    note_result(cell == CELL_TOP ? "pane-top" : "pane-bottom", r);
    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        (void)SHOW(rmgui_scroll_set_offset)(
            &host, cell == CELL_TOP ? 0 : SHOW(rmgui_scroll_max_offset)(&host));
    return r.consumed;
}

static int scroll_event(size_t index, int cell, const rmgui_input_t *in)
{
    switch (cell) {
    case CELL_TOP:
    case CELL_BOTTOM:
        return button_event(index, cell, in);
    case CELL_Y:
    case CELL_BOTH:
    case CELL_X:
    case CELL_HOST:
        return pane_event(cell, in);
    default:
        return 0;
    }
}

/* ------------------------------------------------------------ hotspots */

static const char *state_label(char *out, size_t cap, const rmgui_scroll_t *s)
{
    (void)snprintf(out, cap, "axes=%s bar=%s offset=%d,%d max=%d,%d",
                   name_tail(name_of(SCROLL_AXES_NAMES,
                                     NAMES_COUNT(SCROLL_AXES_NAMES), (int)s->axes),
                             strlen("RMGUI_SCROLL_AXES_")),
                   name_tail(name_of(SCROLL_VISIBILITY_NAMES,
                                     NAMES_COUNT(SCROLL_VISIBILITY_NAMES),
                                     (int)s->scrollbar),
                             strlen("RMGUI_SCROLL_VISIBILITY_")),
                   s->offset_x, s->offset_y, max_offset_x(s),
                   rmgui_scroll_max_offset(s));
    return out;
}

/* One shown thumb; nothing for a pane without a bar (or not in the tree). */
static int push_thumb(const rmgui_scroll_t *s)
{
    rmgui_rect_t thumb;
    if (s == NULL || s->thumb_w <= 0 || s->thumb_h <= 0)
        return 0;
    thumb = (rmgui_rect_t){s->thumb_x, s->thumb_y, s->thumb_w, s->thumb_h};
    return push_hotspot("scroll-thumb", "", g.page, thumb);
}

/*
 * The first hook after arrange each frame, so the host pane is laid out here
 * from its arranged rect before anything reads its bar: the track is the
 * rect's right RMGUI_SCROLL_BAR_WIDTH pixels. Then the page's targets:
 * scroll-y, scroll-both, scroll-x and scroll-pane (labels carry the live
 * state), scroll-thumb for each shown thumb in the order Y, BOTH, host pane,
 * and pane-top, pane-bottom.
 */
static int scroll_hotspots(void)
{
    rmgui_rect_t r = node_rect(cell_nodes[CELL_HOST]);
    size_t i;

    SHOW(rmgui_scroll_layout)(&host, HOST_LINES * line_height() + 2 * dpx(HOST_PAD), r.h,
                              r.x + r.w - RMGUI_SCROLL_BAR_WIDTH, r.y, r.h);
    for (i = 0; i < PANE_COUNT; ++i) {
        const rmgui_scroll_t *s = state_of(PANES[i].cell);
        if (s == NULL ||
            push_hotspot(PANES[i].hotspot,
                         state_label(pane_labels[i], sizeof pane_labels[i], s),
                         g.page, node_rect(cell_nodes[PANES[i].cell])) != 0)
            return -1;
    }
    if (push_hotspot("scroll-pane",
                     state_label(pane_labels[PANE_COUNT],
                                 sizeof pane_labels[PANE_COUNT], &host),
                     g.page, r) != 0 ||
        push_thumb(state_of(CELL_Y)) != 0 || push_thumb(state_of(CELL_BOTH)) != 0 ||
        push_thumb(&host) != 0 ||
        push_hotspot("pane-top", "Top", g.page, node_rect(cell_nodes[CELL_TOP])) != 0 ||
        push_hotspot("pane-bottom", "Bottom", g.page,
                     node_rect(cell_nodes[CELL_BOTTOM])) != 0)
        return -1;
    return 0;
}

/* Leaving the page drops what only a pointer on it could end, and the
 * page's own device-px state (the host pane's offset and the wheel readout),
 * which would be stale at another UI scale. */
static void leave_scroll(void)
{
    static const rmgui_scroll_t host_boot = HOST_BOOT;
    memset(buttons, 0, sizeof buttons);
    pan.cell = -1;
    host = host_boot;
    memset(&last_wheel, 0, sizeof last_wheel);
}

const page_hooks_t SCROLL_PAGE = {build_scroll, paint_scroll, scroll_event,
                                  scroll_hotspots, leave_scroll, NULL, NULL, NULL};
