/*
 * rmgui_showcase_page_scroll.c — the SCROLL exhibit page: four kernel SCROLL
 * viewports (X, Y, BOTH, and Y with its bar hidden) and a host-painted pane
 * that owns its rmgui_scroll_t outright. Wheels, thumb and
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
    CELL_HIDDEN_CAPTION,
    CELL_HIDDEN,
    CELL_PARTS_BOTH,
    CELL_PARTS_START,
    CELL_PARTS_END,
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
     RMGUI_SCROLL_AXES_X, RMGUI_SCROLL_VISIBILITY_AUTOMATIC},
    {CELL_HIDDEN, CELL_HIDDEN_CAPTION, "scroll-hidden", RMGUI_LAYOUT_OVERFLOW_SCROLL_Y,
     RMGUI_SCROLL_AXES_Y, RMGUI_SCROLL_VISIBILITY_HIDDEN}};
#define PANE_COUNT (sizeof PANES / sizeof PANES[0])

/* Node index of every cell in the current tree, and the content id counter. */
static size_t cell_nodes[CELL_COUNT];
static unsigned content_serial;

/* Host-owned state persists while the page is open. */
#define HOST_BOOT {.axes = RMGUI_SCROLL_AXES_Y,                              \
                   .scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC,           \
                   .scale_percent = 100}
static rmgui_scroll_t host = HOST_BOOT;

static rmgui_scroll_t parts[3];
static int parts_visible;
static rmgui_style_snapshot_t part_styles[3];
static const char *const part_names[3] = {"scroll-parts-both", "scroll-parts-start", "scroll-parts-end"};
static char part_labels[3][160];
static uint8_t skin_pixels[] = {45, 160, 195, 255, 85, 205, 220, 255};
static const rmgui_fb_t skin_sheet = {2, 1, skin_pixels};
static const rmgui_skin_t thumb_skin = {
    .sheet = "scroll-stripe", .source = {0, 0, 2, 1}, .tier_percent = 100,
    .target = RMGUI_SKIN_TARGET_SCROLLBAR, .part = RMGUI_SKIN_PART_THUMB,
    .mode = RMGUI_SKIN_TILE
};
static const rmgui_skin_bound_t thumb_bound = {&thumb_skin, &skin_sheet};
static const rmgui_skin_binding_t thumb_binding = {&thumb_bound, 1};

static void configure_parts(void)
{
    int layouts[3] = {SHOW(RMGUI_SCROLL_ARROWS_BOTH), SHOW(RMGUI_SCROLL_ARROWS_START),
                       SHOW(RMGUI_SCROLL_ARROWS_END)};
    for (int i = 0; i < 3; ++i) {
        part_styles[i] = g.style;
        part_styles[i].scrollbar.arrow_layout = (int16_t)layouts[i];
        part_styles[i].scrollbar.thumb_radius = 20;
        part_styles[i].scrollbar.grip_count = 3;
        part_styles[i].scrollbar.min_thumb_length = 42;
        part_styles[i].scrollbar.track_action = (int16_t)SHOW(RMGUI_SCROLL_TRACK_PAGE);
        parts[i].axes = RMGUI_SCROLL_AXES_X;
        parts[i].scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
        parts[i].scale_percent = g.scale_percent;
        parts[i].style = &part_styles[i];
    }
}

static const char *part_name(unsigned part)
{
    const named_t names[] = {
        {SHOW(RMGUI_SCROLL_PART_NONE), "none"},
        {SHOW(RMGUI_SCROLL_PART_TRACK_BEFORE), "before"},
        {SHOW(RMGUI_SCROLL_PART_TRACK_AFTER), "after"},
        {SHOW(RMGUI_SCROLL_PART_THUMB), "thumb"},
        {SHOW(RMGUI_SCROLL_PART_DECREMENT), "decrement"},
        {SHOW(RMGUI_SCROLL_PART_INCREMENT), "increment"}
    };
    return name_of(names, NAMES_COUNT(names), (int)part);
}

/* The Top/Bottom buttons' element states (index 0 Top, 1 Bottom). */
static rmgui_button_t buttons[2];

/* A content drag: the pane `cell` follows the pointer from where it was
 * pressed; cell < 0 while none is held. */
static struct {
    int cell;
    int x, y, offset_x, offset_y;
} pan = {-1, 0, 0, 0, 0};

/* The last wheel to move either axis, for the readout. */
static struct {
    const char *pane; /* NULL: none yet */
    int notches_x, notches_y;
    int before_x, before_y, after_x, after_y;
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
    if (cell >= CELL_PARTS_BOTH && cell <= CELL_PARTS_END)
        return &parts[cell - CELL_PARTS_BOTH];
    return SHOW(rmgui_layout_scroll_state)(&g.kernel,
                                           node_declared(cell_nodes[cell]).scroll);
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
    if (cell == CELL_HOST)
        return add_painted_specimen(parent, &node, cell, RMGUI_STYLE_CLASS_SCROLLBAR,
                                     &cell_nodes[cell]);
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
    case CELL_HIDDEN:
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
        static rmgui_layout_grid_column_t columns[GRID_COLUMNS];
        rmgui_layout_node_t node =
            node_new(node_id(TAG_EXHIBIT, CONTENT_BASE + content_serial++),
                     RMGUI_LAYOUT_NODE_KIND_GRID);
        memset(&grid, 0, sizeof grid);
        grid.column_count = GRID_COLUMNS;
        grid.columns = columns;
        for (i = 0; i < GRID_COLUMNS; ++i) {
            columns[i].kind = RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED;
            columns[i].value = dpx(GRID_CELL_W);
        }
        grid.column_gap = grid.row_gap = dpx(ROW_GAP);
        if (rmgui_layout_grid_declare(&g.kernel, &grid, &node.grid) != 0 ||
            node_append(&node, pane, &box) != 0)
            return -1;
        for (i = 0; i < GRID_COLUMNS * GRID_ROWS; ++i) {
            size_t cell = 0;
            int row = i / GRID_COLUMNS + 1, col = i % GRID_COLUMNS + 1;
            if (add_box((int)box, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(2),
                        0, 0, &cell) != 0 ||
                add_item((int)cell, dpx(GRID_CELL_W), dpx(ROW_H),
                         text_slot(NULL, "ROW %02d / COL %02d", row, col)) != 0 ||
                add_item((int)cell, dpx(GRID_CELL_W), dpx(ROW_H),
                         text_slot(NULL, "X %03d-%03d", (col - 1) * GRID_CELL_W,
                                   col * GRID_CELL_W)) != 0 ||
                add_item((int)cell, dpx(GRID_CELL_W), dpx(ROW_H),
                         text_slot(NULL, "Y %03d-%03d", (row - 1) * GRID_CELL_H,
                                   row * GRID_CELL_H)) != 0)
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
    declaration.scale_percent = g.scale_percent;
    declaration.style = &g.style;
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

/* The readout, a row of four columns (Y, BOTH, HIDDEN, host pane) taking
 * what the sheet leaves, and the full-width X column under it. */
static int build_scroll(int parent)
{
    size_t row = 0, column = 0, bar = 0;

    content_serial = 0;
    configure_parts();
    if (add_cell(parent, CELL_READOUT, RMGUI_LAYOUT_NODE_KIND_FIXED,
                 READOUT_LINES * line_height(), 0) != 0 ||
        add_box(parent, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN), 1, 0, &row) != 0)
        return -1;
    if (add_column((int)row, CELL_Y_CAPTION, 1, &column) != 0 ||
        add_viewport((int)column, &PANES[0]) != 0 ||
        add_column((int)row, CELL_BOTH_CAPTION, 1, &column) != 0 ||
        add_viewport((int)column, &PANES[1]) != 0 ||
        add_column((int)row, CELL_HIDDEN_CAPTION, 1, &column) != 0 ||
        add_viewport((int)column, &PANES[3]) != 0 ||
        add_column((int)row, CELL_HOST_CAPTION, 1, &column) != 0 ||
        add_cell((int)column, CELL_HOST, RMGUI_LAYOUT_NODE_KIND_FIXED, 0, 1) != 0 ||
        add_box((int)column, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN), 0, 0, &bar) != 0 ||
        add_button((int)bar, CELL_TOP, "Top") != 0 ||
        add_button((int)bar, CELL_BOTTOM, "Bottom") != 0)
        return -1;
    if (add_column(parent, CELL_X_CAPTION, 0, &column) != 0 ||
        add_viewport((int)column, &PANES[2]) != 0)
        return -1;
    if (!parts_visible) return 0;
    if (add_box(parent, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN), 0, 0, &row) != 0)
        return -1;
    for (int i = 0; i < 3; ++i) {
        rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, (unsigned)(CELL_PARTS_BOTH + i)),
                                            RMGUI_LAYOUT_NODE_KIND_FIXED);
        node.preferred_h = dpx(42);
        node.preferred_w = 1;
        node.flex = 1;
        node.min_w = node.min_h = 0;
        if (exhibit_node(&node, (int)row, CELL_PARTS_BOTH + i,
                          &cell_nodes[CELL_PARTS_BOTH + i]) != 0)
            return -1;
    }
    return 0;
}

/* --------------------------------------------------------------- paint */

static void paint_lines(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                        char lines[][RMGUI_SHOWCASE_LINE_CAP], int count)
{
    int line_h = line_height();
    int i;
    for (i = 0; i < count; ++i)
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                         node->rect.y + i * line_h, lines[i], strlen(lines[i]),
                         body_px(), i == 0 ? g.style.colors.text
                                               : g.style.colors.text_muted);
}

static void paint_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    static char lines[READOUT_LINES][RMGUI_SHOWCASE_LINE_CAP];
    const rmgui_style_snapshot_t *style = showcase_scroll_style(NULL);

    (void)snprintf(lines[0], sizeof lines[0],
                   "scale %d%%: bar %d px, min thumb %d px, wheel step %d px; %s / %s",
                   g.scale_percent, dpx(SHOW(RMGUI_SCROLL_BAR_WIDTH)),
                   dpx(SHOW(RMGUI_SCROLL_MIN_THUMB)), dpx(SHOW(RMGUI_SCROLL_WHEEL_STEP)),
                   style->scrollbar.arrow_layout == SHOW(RMGUI_SCROLL_ARROWS_NONE)
                       ? "no arrows" : "arrows",
                   style->scrollbar.track_action == SHOW(RMGUI_SCROLL_TRACK_JUMP)
                       ? "jump track" : "page track");
    if (last_wheel.pane == NULL)
        (void)snprintf(lines[1], sizeof lines[1],
                       "last wheel: none yet. Wheel over a pane, drag its "
                       "thumb, press its track, or drag its content. Click readout: parts.");
    else
        (void)snprintf(lines[1], sizeof lines[1],
                       "last wheel %s: detents x=%d y=%d; offsets x=%d->%d y=%d->%d",
                       last_wheel.pane, last_wheel.notches_x, last_wheel.notches_y,
                       last_wheel.before_x, last_wheel.after_x,
                       last_wheel.before_y, last_wheel.after_y);
    paint_lines(target, prepare, node, lines, READOUT_LINES);
}

/* A viewport's caption reads live offsets and the unchanged viewport rect
 * from the same state that lays out both scrollbars. */
static void paint_viewport_caption(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                                   const pane_row_t *row)
{
    static char lines[CAPTION_LINES][RMGUI_SHOWCASE_LINE_CAP];
    rmgui_layout_node_t declared = node_declared(cell_nodes[row->cell]);
    const rmgui_scroll_t *s = state_of(row->cell);

    if (s == NULL)
        return;
    (void)snprintf(lines[0], sizeof lines[0], "overflow %s",
                   name_tail(named(OVERFLOW_NAMES, NAMES_COUNT(OVERFLOW_NAMES),
                                   (int)declared.overflow),
                             strlen("RMGUI_LAYOUT_OVERFLOW_")));
    (void)snprintf(lines[1], sizeof lines[1], "axes %s; x:%s y:%s",
                   name_tail(named(SCROLL_AXES_NAMES, NAMES_COUNT(SCROLL_AXES_NAMES),
                                   (int)s->axes), strlen("RMGUI_SCROLL_AXES_")),
                   s->horizontal.track.w > 0 ? "yes" : "no",
                   s->vertical.track.h > 0 ? "yes" : "no");
    (void)snprintf(lines[2], sizeof lines[2], "bar %s",
                   name_tail(named(SCROLL_VISIBILITY_NAMES,
                                   NAMES_COUNT(SCROLL_VISIBILITY_NAMES), (int)s->scrollbar),
                             strlen("RMGUI_SCROLL_VISIBILITY_")));
    (void)snprintf(lines[3], sizeof lines[3], "offset %d/%d, %d/%d",
                   s->offset_x, SHOW(rmgui_scroll_max_offset)(s, RMGUI_SCROLL_AXES_X),
                   s->offset_y, SHOW(rmgui_scroll_max_offset)(s, RMGUI_SCROLL_AXES_Y));
    (void)snprintf(lines[4], sizeof lines[4], "view %dx%d",
                   s->viewport_w, s->viewport_h);
    paint_lines(target, prepare, node, lines, CAPTION_LINES);
}

static void paint_host_caption(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    static char lines[CAPTION_LINES][RMGUI_SHOWCASE_LINE_CAP];
    int proportional =
        host.content_h > 0 ? (int)((long long)host.vertical.track.h * host.viewport_h /
                                   host.content_h) : 0;

    (void)snprintf(lines[0], sizeof lines[0], "host key %llu (standalone)",
                   (unsigned long long)host.key);
    (void)snprintf(lines[1], sizeof lines[1], "%d lines; layout/frame", HOST_LINES);
    (void)snprintf(lines[2], sizeof lines[2], "y=%d/%d",
                   host.offset_y, SHOW(rmgui_scroll_max_offset)(&host, RMGUI_SCROLL_AXES_Y));
    (void)snprintf(lines[3], sizeof lines[3], "thumb %d raw%d min%d",
                   host.vertical.thumb.h, proportional, dpx(RMGUI_SCROLL_MIN_THUMB));
    (void)snprintf(lines[4], sizeof lines[4], "view %dx%d",
                   host.viewport_w, host.viewport_h);
    paint_lines(target, prepare, node, lines, CAPTION_LINES);
}

static void paint_well(rmgui_target_t *target, int prepare,
    const rmgui_layout_snapshot_node_t *node, rmgui_style_resolved_t *rs)
{
    if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL, rs) == 0)
        showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, rs);
}

/* The host pane's visible lines are clipped to the scroll model's viewport,
 * leaving the right gutter for the library's painted vertical control. */
static void paint_host(rmgui_target_t *target, int prepare,
    const rmgui_layout_snapshot_node_t *node, rmgui_style_resolved_t *rs)
{
    int line_h = line_height();
    rmgui_rect_t view = node->rect;
    char text[64];
    int i;

    paint_well(target, prepare, node, rs);
    view.w = host.viewport_w;
    view.h = host.viewport_h;
    view = rmgui_rect_intersect(view, node->clip);
    for (i = (host.offset_y - dpx(HOST_PAD)) / line_h; i < HOST_LINES; ++i) {
        int y = node->rect.y + dpx(HOST_PAD) + i * line_h - host.offset_y;
        if (i < 0)
            continue;
        if (y >= view.y + view.h)
            break;
        (void)snprintf(text, sizeof text, "host line %03d of %d", i + 1, HOST_LINES);
        showcase_rmgui_paint_text(target, prepare, &g.font, view, node->clip, view.x + dpx(HOST_PAD), y,
                         text, strlen(text), body_px(), g.style.colors.text);
    }
    if (!prepare) {
        const rmgui_ui_t ui = {
            .target = target, .clip = show_scope_clip(target, node->clip),
            .theme = host.style, .font_px = SHEET_FONT_PX,
            .scale_percent = host.scale_percent, .skins = assets_binding()
        };
        if (target->kind == RMGUI_TARGET_RECORD) {
            rmgui_scroll_t local = show_local_scroll(target, &host);
            (void)SHOW(rmgui_scroll_draw)(&ui, &local);
        } else {
            (void)SHOW(rmgui_scroll_draw)(&ui, &host);
        }
    }
}

void scrollbar_specimen_sample(rmgui_specimen_t *spec,
                                const rmgui_style_resolved_t *rs)
{
    rmgui_rect_t r = spec->rect;
    rmgui_style_resolved_t box;
    rmgui_color_t bg = backdrop(&g.style);
    rmgui_rect_t track;

    host.scale_percent = g.scale_percent;
    host.style = showcase_scroll_style(&g.style);
    rmgui_scroll_layout(&host, r.w,
                        HOST_LINES * line_height() + 2 * dpx(HOST_PAD), r);
    track = host.vertical.track;
    if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL, &box) == 0)
        bg = rmgui_draw_blend(bg, box.background);
    bg = rmgui_draw_blend(bg, rs->background);
    spec->sample_x = track.x + 1;
    spec->sample_y = track.y + track.h / 2;
    spec->sample_rgb = packed(bg);
    spec->edge_x = track.x;
    spec->edge_y = spec->sample_y;
    spec->edge_rgb = composite(bg, rs->border);
}

static void paint_button(rmgui_target_t *target, int prepare,
    const rmgui_layout_snapshot_node_t *node, int cell, rmgui_style_resolved_t *rs)
{
    const rmgui_button_t *b = &buttons[cell == CELL_BOTTOM];
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)b->states, rs) == 0)
        showcase_rmgui_button_paint(target, prepare, &g.font, rs, node->rect, node->clip,
                           cell == CELL_TOP ? "Top" : "Bottom");
}

static void paint_scroll(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                         int cell)
{
    const pane_row_t *row;
    rmgui_style_resolved_t rs;
    size_t i;

    (void)index;
    if (cell >= CELL_PARTS_BOTH && cell <= CELL_PARTS_END) {
        int p = cell - CELL_PARTS_BOTH;
        if (rmgui_style_resolve(&part_styles[p], RMGUI_STYLE_CLASS_SCROLLBAR,
            RMGUI_STYLE_STATE_NORMAL, body_px(), g.scale_percent, &rs) == 0) {
            if (p == 2) rs.skin = &thumb_binding;
            {
                rmgui_style_resolved_t installed;
                if (resolve(RMGUI_STYLE_CLASS_SCROLLBAR, RMGUI_STYLE_STATE_NORMAL, &installed) == 0 &&
                    installed.skin != NULL) {
                    rs.skin = installed.skin;
                    rs.skin_colors = installed.skin_colors;
                    rs.skin_origin_x = installed.skin_origin_x;
                    rs.skin_origin_y = installed.skin_origin_y;
                }
            }
            ((void)SHOW(rmgui_scroll_paint_styled), showcase_rmgui_scroll_paint_styled)(target, prepare, &parts[p], node->clip, &rs);
        }
        char label[96];
        (void)snprintf(label, sizeof label, "%s r%u x%d",
            p == 0 ? "BOTH pill/grips page" : p == 1 ? "START min42 repeat" : "END skin page",
            parts[p].horizontal.repeat_ms, parts[p].offset_x);
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
            node->rect.y, label, strlen(label), body_px(), g.style.colors.text);
        return;
    }
    switch (cell) {
    case CELL_READOUT:
        paint_readout(target, prepare, node);
        return;
    case CELL_HOST_CAPTION:
        paint_host_caption(target, prepare, node);
        return;
    case CELL_HOST:
        paint_host(target, prepare, node, &rs);
        return;
    case CELL_TOP:
    case CELL_BOTTOM:
        paint_button(target, prepare, node, cell, &rs);
        return;
    default:
        break;
    }
    for (i = 0; i < PANE_COUNT; ++i) {
        if (PANES[i].caption == cell)
            paint_viewport_caption(target, prepare, node, &PANES[i]);
    }
    row = pane_of(cell);
    if (row != NULL) {
        const rmgui_scroll_t *s = state_of(cell);
        paint_well(target, prepare, node, &rs);
        if (s != NULL) {
            if (resolve(RMGUI_STYLE_CLASS_SCROLLBAR, RMGUI_STYLE_STATE_NORMAL, &rs) == 0)
                ((void)SHOW(rmgui_scroll_paint_styled), showcase_rmgui_scroll_paint_styled)(target, prepare, s, node->clip, &rs);
        }
    }
}

/* --------------------------------------------------------------- input */

/* A press inside the viewport (never either gutter/corner) grabs the content. */
static int pan_content(int cell, rmgui_scroll_t *s, const rmgui_input_t *in)
{
    rmgui_rect_t box;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        box = node_rect(cell_nodes[cell]);
        if (in->u.pointer.x < box.x || in->u.pointer.y < box.y ||
            (int64_t)in->u.pointer.x >= (int64_t)box.x + s->viewport_w ||
            (int64_t)in->u.pointer.y >= (int64_t)box.y + s->viewport_h)
            return 0;
        pan.cell = cell;
        pan.x = in->u.pointer.x;
        pan.y = in->u.pointer.y;
        pan.offset_x = s->offset_x;
        pan.offset_y = s->offset_y;
        return 1;
    case RMGUI_INPUT_KIND_POINTER_MOVE:
        if (pan.cell != cell) return 0;
        if (s->axes != RMGUI_SCROLL_AXES_Y) {
            int64_t target = (int64_t)pan.offset_x - ((int64_t)in->u.pointer.x - pan.x);
            int max = SHOW(rmgui_scroll_max_offset)(s, RMGUI_SCROLL_AXES_X);
            (void)SHOW(rmgui_scroll_set_offset)(
                s, RMGUI_SCROLL_AXES_X, (int)(target < 0 ? 0 : target > max ? max : target));
        }
        if (s->axes != RMGUI_SCROLL_AXES_X) {
            int64_t target = (int64_t)pan.offset_y - ((int64_t)in->u.pointer.y - pan.y);
            int max = SHOW(rmgui_scroll_max_offset)(s, RMGUI_SCROLL_AXES_Y);
            (void)SHOW(rmgui_scroll_set_offset)(
                s, RMGUI_SCROLL_AXES_Y, (int)(target < 0 ? 0 : target > max ? max : target));
        }
        return 1;
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (pan.cell != cell) return 0;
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

    if (s == NULL) return 0;
    before_x = s->offset_x;
    before_y = s->offset_y;
    r = SHOW(rmgui_scroll_input)(s, in);
    note_result(pane_name(cell), r);
    if (in->kind == RMGUI_INPUT_KIND_WHEEL && r.kind == RMGUI_INPUT_RESULT_CHANGE) {
        last_wheel.pane = pane_name(cell);
        last_wheel.notches_x = in->u.wheel.notches_x;
        last_wheel.notches_y = in->u.wheel.notches_y;
        last_wheel.before_x = before_x;
        last_wheel.before_y = before_y;
        last_wheel.after_x = s->offset_x;
        last_wheel.after_y = s->offset_y;
    }
    if (r.consumed || in->kind == RMGUI_INPUT_KIND_WHEEL) return r.consumed;
    return pan_content(cell, s, in);
}

static int button_event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_button_t *b = &buttons[cell == CELL_BOTTOM];
    rmgui_input_result_t r = rmgui_button_input(b, node_rect(index), in);

    note_result(cell == CELL_TOP ? "pane-top" : "pane-bottom", r);
    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        (void)SHOW(rmgui_scroll_set_offset)(
            &host, RMGUI_SCROLL_AXES_Y,
            cell == CELL_TOP ? 0 : SHOW(rmgui_scroll_max_offset)(&host, RMGUI_SCROLL_AXES_Y));
    return r.consumed;
}

static int scroll_event(size_t index, int cell, const rmgui_input_t *in)
{
    switch (cell) {
    case CELL_READOUT:
        if (in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) {
            parts_visible = !parts_visible;
            memset(parts, 0, sizeof parts);
            g.structure_dirty = 1;
            damage_full();
            return 1;
        }
        return in->kind == RMGUI_INPUT_KIND_POINTER_PRESS;
    case CELL_TOP:
    case CELL_BOTTOM:
        return button_event(index, cell, in);
    case CELL_Y:
    case CELL_BOTH:
    case CELL_HIDDEN:
    case CELL_X:
    case CELL_HOST:
    case CELL_PARTS_BOTH:
    case CELL_PARTS_START:
    case CELL_PARTS_END:
        return pane_event(cell, in);
    default:
        return 0;
    }
}

/* ------------------------------------------------------------ hotspots */

static const char *state_label(char *out, size_t cap, const rmgui_scroll_t *s)
{
    (void)snprintf(out, cap, "axes=%s bar=%s offset=%d,%d max=%d,%d view=%dx%d",
                   name_tail(name_of(SCROLL_AXES_NAMES,
                                     NAMES_COUNT(SCROLL_AXES_NAMES), (int)s->axes),
                             strlen("RMGUI_SCROLL_AXES_")),
                   name_tail(name_of(SCROLL_VISIBILITY_NAMES,
                                     NAMES_COUNT(SCROLL_VISIBILITY_NAMES),
                                     (int)s->scrollbar),
                             strlen("RMGUI_SCROLL_VISIBILITY_")),
                   s->offset_x, s->offset_y,
                   rmgui_scroll_max_offset(s, RMGUI_SCROLL_AXES_X),
                   rmgui_scroll_max_offset(s, RMGUI_SCROLL_AXES_Y),
                   s->viewport_w, s->viewport_h);
    return out;
}

/* An independent target for each shown thumb. */
static int push_thumb(const rmgui_scroll_t *s, rmgui_scroll_axes_t axis)
{
    const rmgui_scroll_bar_t *bar;
    if (s == NULL) return 0;
    bar = axis == RMGUI_SCROLL_AXES_X ? &s->horizontal : &s->vertical;
    if (bar->thumb.w <= 0 || bar->thumb.h <= 0) return 0;
    return push_hotspot(axis == RMGUI_SCROLL_AXES_X ? "scroll-thumb-x" : "scroll-thumb-y",
                        "", g.page, bar->thumb);
}

/* After arrange, lay out the independent host pane against its full rect and
 * offer it to middle-button panning; then publish each viewport and actual
 * X/Y thumb independently. */
static int scroll_hotspots(void)
{
    rmgui_rect_t r = node_rect(cell_nodes[CELL_HOST]);
    size_t i;

    host.scale_percent = g.scale_percent;
    host.style = showcase_scroll_style(&g.style);
    configure_parts();
    if (push_hotspot("scroll-parts-toggle", "Show/hide scrollbar parts", g.page,
                      node_rect(cell_nodes[CELL_READOUT])) != 0)
        return -1;
    for (int p = 0; parts_visible && p < 3; ++p) {
        rmgui_rect_t box = node_rect(cell_nodes[CELL_PARTS_BOTH + p]);
        box.y += dpx(22);
        box.h -= dpx(22);
        SHOW(rmgui_scroll_layout)(&parts[p], dpx(1800), box.h, box);
        const rmgui_scroll_bar_t *bar = &parts[p].horizontal;
        (void)snprintf(part_labels[p], sizeof part_labels[p],
            "offset=%d repeat=%u pressed=%s hover=%s min=%d",
            parts[p].offset_x, bar->repeat_ms, part_name(bar->pressed),
            part_name(bar->hover), dpx(part_styles[p].scrollbar.min_thumb_length));
        if (push_hotspot(part_names[p], part_labels[p], g.page, box) != 0 ||
            push_hotspot("scroll-decrement", part_names[p], g.page, bar->decrement) != 0 ||
            push_hotspot("scroll-increment", part_names[p], g.page, bar->increment) != 0 ||
            push_hotspot("scroll-page-after", part_names[p], g.page,
                (rmgui_rect_t){bar->thumb.x + bar->thumb.w, bar->track.y,
                    bar->track.x + bar->track.w - bar->thumb.x - bar->thumb.w, bar->track.h}) != 0)
            return -1;
    }
    SHOW(rmgui_scroll_layout)(&host, r.w,
                              HOST_LINES * line_height() + 2 * dpx(HOST_PAD), r);
    for (i = 0; i < PANE_COUNT; ++i) {
        const rmgui_scroll_t *s = state_of(PANES[i].cell);
        if (s == NULL ||
            push_hotspot(PANES[i].hotspot,
                         state_label(pane_labels[i], sizeof pane_labels[i], s),
                         g.page, node_rect(cell_nodes[PANES[i].cell])) != 0)
            return -1;
    }
    if (pan_offer(cell_nodes[CELL_HOST], &host) != 0 ||
        push_hotspot("scroll-pane",
                     state_label(pane_labels[PANE_COUNT],
                                 sizeof pane_labels[PANE_COUNT], &host),
                     g.page, r) != 0 ||
        push_thumb(state_of(CELL_Y), RMGUI_SCROLL_AXES_Y) != 0 ||
        push_thumb(state_of(CELL_BOTH), RMGUI_SCROLL_AXES_X) != 0 ||
        push_thumb(state_of(CELL_BOTH), RMGUI_SCROLL_AXES_Y) != 0 ||
        push_thumb(state_of(CELL_X), RMGUI_SCROLL_AXES_X) != 0 ||
        push_thumb(&host, RMGUI_SCROLL_AXES_Y) != 0 ||
        push_hotspot("pane-top", "Top", g.page, node_rect(cell_nodes[CELL_TOP])) != 0 ||
        push_hotspot("pane-bottom", "Bottom", g.page,
                     node_rect(cell_nodes[CELL_BOTTOM])) != 0)
        return -1;
    /* Each viewport's caption, labelled with the viewport's hotspot kind. */
    for (i = 0; i < PANE_COUNT; ++i) {
        if (push_hotspot("scroll-caption", PANES[i].hotspot, g.page,
                         node_rect(cell_nodes[PANES[i].caption])) != 0)
            return -1;
    }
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
    memset(parts, 0, sizeof parts);
    parts_visible = 0;
}

static unsigned advance_scroll(uint16_t dt_ms)
{
    unsigned wake = 0;
    for (size_t i = 0; i < PANE_COUNT + 4; ++i) {
        rmgui_scroll_t *s = i < PANE_COUNT ? state_of(PANES[i].cell) :
            i == PANE_COUNT ? &host : &parts[i - PANE_COUNT - 1];
        if (s == NULL) continue;
        if (dt_ms && SHOW(rmgui_scroll_step)(s, dt_ms))
            damage_full();
        if ((s->horizontal.repeat_ms && s->horizontal.hover == s->horizontal.pressed) ||
            (s->vertical.repeat_ms && s->vertical.hover == s->vertical.pressed))
            wake = 1;
    }
    return wake;
}

const page_hooks_t SCROLL_PAGE = {build_scroll, paint_scroll, scroll_event,
                                  scroll_hotspots, leave_scroll, advance_scroll, NULL, NULL};
