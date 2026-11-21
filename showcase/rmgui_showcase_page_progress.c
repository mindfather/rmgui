/*
 * rmgui_showcase_page_progress.c — loading contexts and a fill-mode matrix.
 * The host clock drives activity, stripes and a determinate loading loop.
 * Reduce motion freezes values and phases and removes the page's wake.
 * The declared horizontal empty specimen remains static at every clock.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

#define FILL_ROWS 4 /* SMOOTH, SEGMENTED, BARBERSHOP, then the declared mode */
#define H_COLUMNS 4 /* 0%, 50%, 100%, indeterminate */
#define V_COLUMNS 2 /* 50%, indeterminate */
#define H_BARS (FILL_ROWS * H_COLUMNS)
#define V_BARS (FILL_ROWS * V_COLUMNS)
#define BAR_LIVE (H_BARS + V_BARS)
#define BAR_COUNT (BAR_LIVE + 1)
#define BUTTON_COUNT 4
#define LABEL_W 176
#define BUTTON_W 150
#define READOUT_LINES 4
#define LIVE_START_PERCENT 30
#define LIVE_SMALL_MAX 100u
#define LIVE_LARGE_MAX 1000u
#define LIVE_TICK_MS 80u
#define LIVE_WIDTH 432
#define BAR_BUSY (H_COLUMNS - 1)
#define BAR_SPEC ((FILL_ROWS - 1) * H_COLUMNS)
#define CONTAINER_BASE 64u

/* Page-local cell ids of the page's ROLE_EXHIBIT nodes. */
enum {
    CELL_ANIMATE,
    CELL_REDUCE,
    CELL_VALUE,
    CELL_MAXIMUM,
    CELL_READOUT,
    CELL_BUSY_LABEL,
    CELL_HEADER,
    CELL_ROW_LABEL = CELL_HEADER + H_COLUMNS,
    CELL_V_CAPTION = CELL_ROW_LABEL + FILL_ROWS + 1,
    CELL_VIEWPORT,
    CELL_BAR,
    CELL_COUNT = CELL_BAR + BAR_COUNT
};

#define PREFIX_MODE (sizeof "RMGUI_PROGRESS_" - 1)
#define PREFIX_FILL (sizeof "RMGUI_PROGRESS_FILL_" - 1)

static const char *const BUTTON_NAMES[BUTTON_COUNT] = {
    "progress-animate", "progress-reduce", "progress-value", "progress-maximum"};
static const char *const ROW_TAGS[FILL_ROWS] = {"smooth", "segmented", "barbershop",
                                                "declared"};
static const rmgui_progress_fill_t ROW_FILLS[FILL_ROWS - 1] = {
    RMGUI_PROGRESS_FILL_SMOOTH, RMGUI_PROGRESS_FILL_SEGMENTED,
    RMGUI_PROGRESS_FILL_BARBERSHOP};
static const uint32_t H_PERCENT[H_COLUMNS - 1] = {0, 50, 100};

/* Page state: entered with the page, dropped when it is left. */
static struct {
    int entered;
    int animate;
    int reduced;       /* Reduce motion: mirrored into every bar's record */
    int large_maximum; /* the live bar's maximum is LIVE_LARGE_MAX */
    unsigned live_remainder_ms;
    uint32_t viewport_scroll;
    rmgui_progress_t bars[BAR_COUNT];
    rmgui_button_t buttons[BUTTON_COUNT];
    size_t nodes[CELL_COUNT];
    char names[BAR_COUNT][40];
} pr;

/* Hotspot labels, read by the host after the frame that wrote them. */
static char bar_labels[BAR_COUNT][256];
static char button_hotspots[BUTTON_COUNT][64];
static char readout_hotspot[256];
static char viewport_hotspot[128];

static int page_live(void)
{
    return g.ready && pr.entered && PAGES[g.page].hooks == &PROGRESS_PAGE;
}

static int line_height(void)
{
    return rmgui_font_line_height(body_px());
}

/* ------------------------------------------------------------ the bars */

static int bar_row(int bar)
{
    if (bar < H_BARS)
        return bar / H_COLUMNS;
    if (bar < BAR_LIVE)
        return (bar - H_BARS) / V_COLUMNS;
    return FILL_ROWS - 1;
}

static int bar_vertical(int bar)
{
    return bar >= H_BARS && bar < BAR_LIVE;
}

static int bar_indeterminate(int bar)
{
    if (bar < H_BARS)
        return bar % H_COLUMNS == H_COLUMNS - 1;
    if (bar < BAR_LIVE)
        return (bar - H_BARS) % V_COLUMNS == V_COLUMNS - 1;
    return 0;
}

static uint32_t bar_percent(int bar)
{
    if (bar_indeterminate(bar))
        return 0;
    if (bar == BAR_LIVE)
        return LIVE_START_PERCENT;
    if (bar_vertical(bar))
        return 50;
    return H_PERCENT[bar % H_COLUMNS];
}

/* The style the bar paints with: the installed PROGRESS declaration, with the
 * fill mode of the bar's row where the row fixes one. */
static int bar_style(int bar, rmgui_style_resolved_t *rs)
{
    int row = bar_row(bar);
    if (resolve(RMGUI_STYLE_CLASS_PROGRESS, RMGUI_STYLE_STATE_NORMAL, rs) != 0)
        return -1;
    if (row < FILL_ROWS - 1)
        rs->fill_mode = ROW_FILLS[row];
    return 0;
}

static int bar_moves(int bar, const rmgui_style_resolved_t *rs)
{
    return bar != BAR_SPEC && !pr.bars[bar].reduced_motion &&
           (bar == BAR_LIVE || bar_indeterminate(bar) ||
            rs->fill_mode == RMGUI_PROGRESS_FILL_BARBERSHOP);
}

static void bar_name(int bar)
{
    if (bar == BAR_LIVE)
        (void)snprintf(pr.names[bar], sizeof pr.names[bar], "live-h");
    else if (bar_indeterminate(bar))
        (void)snprintf(pr.names[bar], sizeof pr.names[bar], "%s-%c-ind",
                       ROW_TAGS[bar_row(bar)], bar_vertical(bar) ? 'v' : 'h');
    else
        (void)snprintf(pr.names[bar], sizeof pr.names[bar], "%s-%c-%u",
                       ROW_TAGS[bar_row(bar)], bar_vertical(bar) ? 'v' : 'h',
                       (unsigned)bar_percent(bar));
}

static int enter_progress(void)
{
    int bar;
    memset(&pr, 0, sizeof pr);
    pr.animate = 1;
    for (bar = 0; bar < BAR_COUNT; ++bar) {
        int indeterminate = bar_indeterminate(bar);
        bar_name(bar);
        if (SHOW(rmgui_progress_init)(
                &pr.bars[bar], bar == BAR_LIVE ? LIVE_SMALL_MAX : 100u,
                indeterminate ? 0u : bar_percent(bar),
                indeterminate ? RMGUI_PROGRESS_INDETERMINATE : RMGUI_PROGRESS_DETERMINATE,
                bar_vertical(bar) ? RMGUI_PROGRESS_VERTICAL : RMGUI_PROGRESS_HORIZONTAL,
                pr.names[bar]) != 0)
            return -1;
    }
    pr.entered = 1;
    return 0;
}

static void leave_progress(void)
{
    rmgui_scroll_t *scroll = pr.entered
                                ? rmgui_layout_scroll_state(&g.kernel, pr.viewport_scroll) : NULL;
    if (scroll != NULL) {
        scroll->vertical.dragging = 0;
        scroll->offset_y = 0;
    }
    memset(&pr, 0, sizeof pr);
}

/* Steps every bar by dt_ms of the showcase clock (g.clock_ms already includes
 * it). The wake is 1 only while Animate is on and some bar moves: reduced
 * motion, or no Animate, leaves the page idle. */
static unsigned advance_progress(uint16_t dt_ms)
{
    unsigned wake = 0;
    int bar;
    if (!page_live() || !pr.animate || pr.reduced)
        return 0;
    if (dt_ms != 0) {
        rmgui_progress_t *live = &pr.bars[BAR_LIVE];
        unsigned elapsed = pr.live_remainder_ms + dt_ms;
        uint32_t percent = (uint32_t)((uint64_t)live->value * 100u / live->maximum);
        pr.live_remainder_ms = elapsed % LIVE_TICK_MS;
        percent = (percent + elapsed / LIVE_TICK_MS) % 101u;
        (void)SHOW(rmgui_progress_set_value)(
            live, (uint32_t)((uint64_t)percent * live->maximum / 100u));
    }
    for (bar = 0; bar < BAR_COUNT; ++bar) {
        rmgui_style_resolved_t rs = {0};
        if (bar_style(bar, &rs) != 0)
            continue;
        if (bar == BAR_SPEC)
            continue;
        (void)SHOW(rmgui_progress_step)(&pr.bars[bar], &rs, dt_ms);
        if (bar_moves(bar, &rs))
            wake = 1;
    }
    return wake;
}

/* ----------------------------------------------------------- readouts */

/* The share of a determinate bar's range, as the accessibility query reports
 * it: (value - minimum) of (maximum - minimum). */
static unsigned access_percent(const rmgui_progress_accessibility_t *a)
{
    return (unsigned)((uint64_t)(a->value - a->minimum) * 100u / (a->maximum - a->minimum));
}

/* One bar as the accessibility query reports it: its name and value, never a
 * percentage for an indeterminate bar. */
static void access_line(shown_line_t *line, int bar)
{
    rmgui_progress_accessibility_t a = {0};
    if (SHOW(rmgui_progress_accessibility)(&pr.bars[bar], &a) != 0)
        shown_line_printf(line, "bar %d: no accessible state", bar);
    else if (a.indeterminate)
        shown_line_printf(line, "\"%s\": busy (indeterminate; value %u of %u kept)",
                          a.label, (unsigned)a.value, (unsigned)a.maximum);
    else
        shown_line_printf(line, "\"%s\": %u of %u (%u%%)", a.label, (unsigned)a.value,
                          (unsigned)a.maximum, access_percent(&a));
}

static void text_line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int y, shown_line_t *line,
                      rmgui_color_t color)
{
    shown_line_paint(target, prepare, line, node->rect, node->clip, node->rect.x, y, color);
}

static void paint_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                          shown_line_t *line, rmgui_style_resolved_t *rs)
{
    rmgui_size_t horizontal_min = {0}, vertical_min = {0}, horizontal = {0}, vertical = {0};
    int lh = line_height();
    int sample = H_COLUMNS - 1;

    memset(rs, 0, sizeof *rs);
    if (bar_style(BAR_LIVE, rs) != 0 ||
        SHOW(rmgui_progress_measure)(rs, RMGUI_PROGRESS_HORIZONTAL, &horizontal_min,
                                     &horizontal) != 0 ||
        rmgui_progress_measure(rs, RMGUI_PROGRESS_VERTICAL, &vertical_min, &vertical) != 0)
        return;
    memset(line, 0, sizeof *line);
    access_line(line, BAR_LIVE);
    shown_line_printf(line, "; ");
    shown_line_name(line, PROGRESS_MODE_NAMES, NAMES_COUNT(PROGRESS_MODE_NAMES),
                    pr.bars[BAR_LIVE].mode, PREFIX_MODE);
    text_line(target, prepare, node, node->rect.y, line, g.style.colors.text);
    memset(line, 0, sizeof *line);
    access_line(line, sample);
    shown_line_printf(line, "; ");
    shown_line_name(line, PROGRESS_MODE_NAMES, NAMES_COUNT(PROGRESS_MODE_NAMES),
                    pr.bars[sample].mode, PREFIX_MODE);
    text_line(target, prepare, node, node->rect.y + lh, line, g.style.colors.text_muted);
    memset(line, 0, sizeof *line);
    shown_line_printf(line, "scale %d%%: ", g.scale_percent);
    shown_line_name(line, PROGRESS_ORIENTATION_NAMES, NAMES_COUNT(PROGRESS_ORIENTATION_NAMES),
                    pr.bars[0].orientation, PREFIX_MODE);
    shown_line_printf(line, " min %dx%d preferred %dx%d, ", horizontal_min.w, horizontal_min.h,
                      horizontal.w, horizontal.h);
    shown_line_name(line, PROGRESS_ORIENTATION_NAMES, NAMES_COUNT(PROGRESS_ORIENTATION_NAMES),
                    pr.bars[H_BARS].orientation, PREFIX_MODE);
    shown_line_printf(line, " min %dx%d preferred %dx%d", vertical_min.w, vertical_min.h,
                      vertical.w, vertical.h);
    text_line(target, prepare, node, node->rect.y + 2 * lh, line, g.style.colors.text_muted);
    memset(line, 0, sizeof *line);
    shown_line_printf(line, "declared fill-mode ");
    shown_line_name(line, PROGRESS_FILL_NAMES, NAMES_COUNT(PROGRESS_FILL_NAMES),
                    rs->fill_mode, PREFIX_FILL);
    shown_line_printf(line, "; Animate %s, Reduce motion %s", pr.animate ? "on" : "off",
                      pr.reduced ? "on" : "off");
    text_line(target, prepare, node, node->rect.y + 3 * lh, line, g.style.colors.text_muted);
}

static void paint_header(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                         int column, shown_line_t *line)
{
    static const char *const captions[H_COLUMNS] = {"0%", "50%", "100%", "busy"};
    memset(line, 0, sizeof *line);
    shown_line_printf(line, "%s", captions[column]);
    text_line(target, prepare, node, node->rect.y, line, g.style.colors.text_muted);
}

static void paint_row_label(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                            int row, shown_line_t *line, rmgui_style_resolved_t *rs)
{
    int first = row * H_COLUMNS;
    int y = node->rect.y + (node->rect.h - line_height()) / 2;

    memset(rs, 0, sizeof *rs);
    memset(line, 0, sizeof *line);
    if (row == FILL_ROWS) {
        shown_line_printf(line, "Loading assets...");
    } else {
        if (bar_style(first, rs) != 0)
            return;
        if (row == FILL_ROWS - 1)
            shown_line_printf(line, "declared: ");
        shown_line_name(line, PROGRESS_FILL_NAMES, NAMES_COUNT(PROGRESS_FILL_NAMES),
                        rs->fill_mode, PREFIX_FILL);
    }
    text_line(target, prepare, node, y, line, g.style.colors.text);
}

static void paint_caption(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                          shown_line_t *line)
{
    static const char *const lines[2] = {"Upload buffer: 50%",
                                         "then busy meters"};
    int i;
    for (i = 0; i < 2; ++i) {
        memset(line, 0, sizeof *line);
        shown_line_printf(line, "%s", lines[i]);
        text_line(target, prepare, node, node->rect.y + i * line_height(), line, g.style.colors.text_muted);
    }
}

static void paint_bar(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                      int bar, rmgui_style_resolved_t *rs)
{
    rmgui_progress_accessibility_t a = {0};
    char text[16];

    text[0] = '\0';
    if ((bar == BAR_LIVE ||
         (bar_row(bar) == FILL_ROWS - 1 && !bar_vertical(bar))) &&
        rmgui_progress_accessibility(&pr.bars[bar], &a) == 0 && !a.indeterminate)
        (void)snprintf(text, sizeof text, "%u%%", access_percent(&a));
    if (bar == BAR_LIVE) {
        const rmgui_ui_t ui = {
            .target = target, .font = &g.font, .clip = show_scope_clip(target, node->clip),
            .theme = &g.style, .font_px = SHEET_FONT_PX, .scale_percent = g.scale_percent,
            .skins = g.assets.bound ? &g.assets.binding : NULL
        };
        if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
            SHOW(rmgui_progress_prepare)(&ui, &pr.bars[bar], text) != 0)
            return;
        if (!prepare && SHOW(rmgui_progress_draw)(&ui, &pr.bars[bar],
                                                  show_local_rect(target, node->rect), text) != 0)
            return;
        return;
    }
    memset(rs, 0, sizeof *rs);
    if (bar_style(bar, rs) != 0)
        return;
    ((void)SHOW(rmgui_progress_paint), showcase_rmgui_progress_paint)(target, prepare, &g.font, rs, node->rect, node->clip, &pr.bars[bar],
                               text);
}

static void paint_button(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                         int cell, rmgui_style_resolved_t *rs)
{
    char label[40];
    const rmgui_progress_t *live = &pr.bars[BAR_LIVE];
    memset(rs, 0, sizeof *rs);

    switch (cell) {
    case CELL_ANIMATE:
        (void)snprintf(label, sizeof label, "Animate: %s", pr.animate ? "on" : "off");
        break;
    case CELL_REDUCE:
        (void)snprintf(label, sizeof label, "Reduce motion: %s", pr.reduced ? "on" : "off");
        break;
    case CELL_VALUE:
        (void)snprintf(label, sizeof label, "Value %u", (unsigned)live->value);
        break;
    default:
        (void)snprintf(label, sizeof label, "Maximum %u", (unsigned)live->maximum);
        break;
    }
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)pr.buttons[cell].states, rs) == 0)
        showcase_rmgui_button_paint(target, prepare, &g.font, rs, node->rect, node->clip, label);
}

static void paint_progress(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    shown_line_t line;
    rmgui_style_resolved_t rs;

    (void)index;
    if (!pr.entered || cell < 0 || cell >= CELL_COUNT)
        return;
    if (cell == CELL_VIEWPORT)
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, pr.viewport_scroll),
                             node->clip, &g.style);
    else if (cell >= CELL_BAR)
        paint_bar(target, prepare, node, cell - CELL_BAR, &rs);
    else if (cell <= CELL_MAXIMUM)
        paint_button(target, prepare, node, cell, &rs);
    else if (cell == CELL_READOUT)
        paint_readout(target, prepare, node, &line, &rs);
    else if (cell == CELL_BUSY_LABEL) {
        memset(&line, 0, sizeof line);
        shown_line_printf(&line, "Connecting...");
        text_line(target, prepare, node, node->rect.y, &line, g.style.colors.text_muted);
    } else if (cell < CELL_ROW_LABEL)
        paint_header(target, prepare, node, cell - CELL_HEADER, &line);
    else if (cell < CELL_V_CAPTION)
        paint_row_label(target, prepare, node, cell - CELL_ROW_LABEL, &line, &rs);
    else
        paint_caption(target, prepare, node, &line);
}

/* ----------------------------------------------------------------- build */

static int add_cell(int parent, int cell, int w, int h)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_w = w;
    node.preferred_h = h;
    if (cell == CELL_BAR + BAR_SPEC)
        return add_painted_specimen(parent, &node, cell, RMGUI_STYLE_CLASS_PROGRESS,
                                     &pr.nodes[cell]);
    return exhibit_node(&node, parent, cell, &pr.nodes[cell]);
}

static int add_spacer(int parent, unsigned serial, int w, int h)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + serial), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_w = w;
    node.preferred_h = h;
    return node_append(&node, parent, NULL);
}

static int add_button(int parent, int cell)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node.preferred_w = dpx(BUTTON_W);
    node.preferred_h = dpx(TOGGLE_H);
    node.focusable = 1;
    return exhibit_node(&node, parent, cell, &pr.nodes[cell]);
}

static int add_box(int parent, unsigned serial, rmgui_layout_node_kind_t kind,
                   rmgui_layout_align_t align, size_t *out_index)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + serial), kind);
    node.gap = kind == RMGUI_LAYOUT_NODE_KIND_HBOX ? dpx(MARGIN) : dpx(ROW_GAP);
    node.min_w = 0;
    node.align = align;
    return node_append(&node, parent, out_index);
}

/* One horizontal row: its label cell, then `count` bars from bar `first`. */
static int add_bar_row(int parent, unsigned serial, int label_cell, int first, int count,
                       rmgui_size_t size)
{
    size_t row = 0;
    int h = size.h > line_height() ? size.h : line_height();
    int i;
    if (add_box(parent, serial, RMGUI_LAYOUT_NODE_KIND_HBOX, RMGUI_LAYOUT_ALIGN_CENTER,
                &row) != 0 ||
        add_cell((int)row, label_cell, dpx(LABEL_W), h) != 0)
        return -1;
    for (i = 0; i < count; ++i)
        if (count > 1 && first + i == BAR_BUSY) {
            if (add_spacer((int)row, 21, size.w, size.h) != 0)
                return -1;
        } else if (add_cell((int)row, CELL_BAR + first + i, size.w, size.h) != 0)
            return -1;
    return 0;
}

static int build_horizontal(int parent, rmgui_size_t size, int available)
{
    size_t block = 0, header = 0;
    int row, column;
    rmgui_size_t loading = {dpx(LIVE_WIDTH), size.h > dpx(24) ? size.h : dpx(24)};
    rmgui_size_t busy = {dpx(LIVE_WIDTH), size.h > dpx(10) ? size.h - dpx(6) : size.h};
    int track_width = available - dpx(LABEL_W) - dpx(MARGIN);
    if (loading.w > track_width)
        loading.w = track_width;
    busy.w = loading.w;
    if (add_box(parent, 3, RMGUI_LAYOUT_NODE_KIND_VBOX, RMGUI_LAYOUT_ALIGN_START, &block) != 0 ||
        add_bar_row((int)block, 20, CELL_ROW_LABEL + FILL_ROWS, BAR_LIVE, 1, loading) != 0 ||
        add_bar_row((int)block, 22, CELL_BUSY_LABEL, BAR_BUSY, 1, busy) != 0 ||
        add_box((int)block, 4, RMGUI_LAYOUT_NODE_KIND_HBOX, RMGUI_LAYOUT_ALIGN_START,
                &header) != 0 ||
        add_spacer((int)header, 5, dpx(LABEL_W), line_height()) != 0)
        return -1;
    for (column = 0; column < H_COLUMNS; ++column)
        if (add_cell((int)header, CELL_HEADER + column, size.w, line_height()) != 0)
            return -1;
    for (row = 0; row < FILL_ROWS; ++row)
        if (add_bar_row((int)block, 10 + (unsigned)row, CELL_ROW_LABEL + row,
                        row * H_COLUMNS, H_COLUMNS, size) != 0)
            return -1;
    return 0;
}

static int build_vertical(int parent, rmgui_size_t size)
{
    size_t block = 0, row = 0;
    int bar;
    int width = V_BARS * size.w + (V_BARS - 1) * dpx(MARGIN);
    if (add_box(parent, 30, RMGUI_LAYOUT_NODE_KIND_VBOX, RMGUI_LAYOUT_ALIGN_START, &block) != 0 ||
        add_cell((int)block, CELL_V_CAPTION, width, 2 * line_height()) != 0 ||
        add_box((int)block, 31, RMGUI_LAYOUT_NODE_KIND_HBOX, RMGUI_LAYOUT_ALIGN_START,
                &row) != 0)
        return -1;
    for (bar = H_BARS; bar < BAR_LIVE; ++bar)
        if (add_cell((int)row, CELL_BAR + bar, size.w, size.h) != 0)
            return -1;
    return 0;
}

static int build_progress(int parent)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_size_t mn = {0}, horizontal = {0}, vertical = {0}, vertical_min = {0};
    rmgui_scroll_t scroll = {0};
    rmgui_layout_node_t viewport =
        node_new(node_id(TAG_EXHIBIT, CELL_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_layout_node_t body =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 2u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    size_t toolbar = 0, viewport_index = 0, body_index = 0;
    int cell, matrix_width;
    int available = g.fb.width - 2 * dpx(MARGIN) - dpx(RMGUI_SCROLL_BAR_WIDTH);

    if (!pr.entered && enter_progress() != 0)
        return -1;
    if (bar_style(0, &rs) != 0 ||
        SHOW(rmgui_progress_measure)(&rs, RMGUI_PROGRESS_HORIZONTAL, &mn, &horizontal) != 0 ||
        rmgui_progress_measure(&rs, RMGUI_PROGRESS_VERTICAL, &vertical_min, &vertical) != 0)
        return -1;
    matrix_width = (available - dpx(LABEL_W) - H_COLUMNS * dpx(MARGIN)) / H_COLUMNS;
    if (matrix_width < mn.w)
        matrix_width = mn.w;
    if (horizontal.w > matrix_width)
        horizontal.w = matrix_width;
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll,
                                    &pr.viewport_scroll) != 0)
        return -1;
    viewport.scroll = pr.viewport_scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.min_h = 0;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    body.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    body.preferred_w = available;
    body.min_w = 0;
    body.gap = dpx(MARGIN);
    body.align = RMGUI_LAYOUT_ALIGN_START;
    memset(pr.nodes, 0, sizeof pr.nodes);
    if (add_box(parent, 1, RMGUI_LAYOUT_NODE_KIND_HBOX, RMGUI_LAYOUT_ALIGN_START,
                &toolbar) != 0)
        return -1;
    for (cell = CELL_ANIMATE; cell <= CELL_MAXIMUM; ++cell)
        if (add_button((int)toolbar, cell) != 0)
            return -1;
    if (add_cell(parent, CELL_READOUT, 0, READOUT_LINES * line_height()) != 0 ||
        exhibit_node(&viewport, parent, CELL_VIEWPORT, &pr.nodes[CELL_VIEWPORT]) != 0)
        return -1;
    viewport_index = pr.nodes[CELL_VIEWPORT];
    if (node_append(&body, (int)viewport_index, &body_index) != 0 ||
        build_horizontal((int)body_index, horizontal, available) != 0 ||
        build_vertical((int)body_index, vertical) != 0)
        return -1;
    return 0;
}

/* ----------------------------------------------------------------- input */

static void apply_reduced(void)
{
    int bar;
    for (bar = 0; bar < BAR_COUNT; ++bar)
        pr.bars[bar].reduced_motion = (uint8_t)(pr.reduced != 0);
}

/* The live bar's value moves a tenth of its maximum, wrapping to 0 past it. */
static void next_value(void)
{
    rmgui_progress_t *live = &pr.bars[BAR_LIVE];
    uint32_t next = live->value + live->maximum / 10;
    if (next > live->maximum)
        next = 0;
    (void)SHOW(rmgui_progress_set_value)(live, next);
}

/* The live bar's maximum alternates, keeping its share of the range. */
static void toggle_maximum(void)
{
    rmgui_progress_t *live = &pr.bars[BAR_LIVE];
    uint32_t maximum = pr.large_maximum ? LIVE_SMALL_MAX : LIVE_LARGE_MAX;
    uint32_t value = (uint32_t)((uint64_t)live->value * maximum / live->maximum);
    if (SHOW(rmgui_progress_init)(live, maximum, value, RMGUI_PROGRESS_DETERMINATE,
                                  RMGUI_PROGRESS_HORIZONTAL, pr.names[BAR_LIVE]) != 0)
        return;
    live->reduced_motion = (uint8_t)(pr.reduced != 0);
    pr.large_maximum = !pr.large_maximum;
}

static void activate(int cell)
{
    switch (cell) {
    case CELL_ANIMATE:
        pr.animate = !pr.animate;
        break;
    case CELL_REDUCE:
        pr.reduced = !pr.reduced;
        apply_reduced();
        break;
    case CELL_VALUE:
        next_value();
        break;
    default:
        toggle_maximum();
        break;
    }
}

static int event_progress(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t r = {0};
    if (!pr.entered)
        return 0;
    if (in->kind == RMGUI_INPUT_KIND_WHEEL || cell == CELL_VIEWPORT) {
        r = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, pr.viewport_scroll), in);
        note_result("progress-viewport", r);
        return r.consumed;
    }
    if (cell < CELL_ANIMATE || cell > CELL_MAXIMUM)
        return 0;
    r = rmgui_button_input(&pr.buttons[cell], node_rect(index), in);
    note_result(BUTTON_NAMES[cell], r);
    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        activate(cell);
    return r.consumed;
}

/* ------------------------------------------------------------ hotspots */

static int push_cell(const char *kind, const char *label, int cell)
{
    rmgui_rect_t r = node_rect(pr.nodes[cell]);
    if (pr.nodes[cell] == 0 || r.w <= 0 || r.h <= 0)
        return 0;
    return push_hotspot(kind, label, g.page, r);
}

static void bar_hotspot(int bar)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_progress_accessibility_t a = {0};
    const rmgui_progress_t *p = &pr.bars[bar];
    const rmgui_layout_snapshot_node_t *node =
        rmgui_layout_snapshot_node(&g.kernel, pr.nodes[CELL_BAR + bar]);
    rmgui_rect_t visible = node != NULL
                               ? rmgui_rect_intersect(node->rect, node->clip)
                               : (rmgui_rect_t){0};

    bar_labels[bar][0] = '\0';
    if (bar_style(bar, &rs) != 0 || rmgui_progress_accessibility(p, &a) != 0)
        return;
    (void)snprintf(
        bar_labels[bar], sizeof bar_labels[bar],
        "bar name=%s fill=%s mode=%s orientation=%s min=%u max=%u now=%u "
        "indeterminate=%d phase=%u stripe=%u reduced=%d moves=%d visible=%d",
        a.label,
        name_tail(name_of(PROGRESS_FILL_NAMES, NAMES_COUNT(PROGRESS_FILL_NAMES), rs.fill_mode),
                  PREFIX_FILL),
        name_tail(name_of(PROGRESS_MODE_NAMES, NAMES_COUNT(PROGRESS_MODE_NAMES), p->mode),
                  PREFIX_MODE),
        name_tail(name_of(PROGRESS_ORIENTATION_NAMES, NAMES_COUNT(PROGRESS_ORIENTATION_NAMES),
                          p->orientation),
                  PREFIX_MODE),
        (unsigned)a.minimum, (unsigned)a.maximum, (unsigned)a.value, a.indeterminate,
        (unsigned)p->phase_ms, (unsigned)p->stripe_phase_ms, p->reduced_motion,
        bar_moves(bar, &rs), node != NULL && visible.w == node->rect.w &&
                                visible.h == node->rect.h && visible.w > 0 && visible.h > 0);
}

static int hotspots_progress(void)
{
    const rmgui_progress_t *live = &pr.bars[BAR_LIVE];
    int moving = 0;
    int bar;
    const rmgui_scroll_t *scroll = rmgui_layout_scroll_state(&g.kernel, pr.viewport_scroll);

    if (!pr.entered)
        return 0;
    if (scroll == NULL)
        return -1;
    (void)snprintf(viewport_hotspot, sizeof viewport_hotspot,
                   "offset=%d content=%d viewport=%d", scroll->offset_y,
                   scroll->content_h, scroll->viewport_h);
    if (push_cell("progress-viewport", viewport_hotspot, CELL_VIEWPORT) != 0)
        return -1;
    for (bar = 0; bar < BAR_COUNT; ++bar) {
        rmgui_style_resolved_t rs = {0};
        bar_hotspot(bar);
        if (bar_style(bar, &rs) == 0 && bar_moves(bar, &rs))
            ++moving;
        if (push_cell("progress-bar", bar_labels[bar], CELL_BAR + bar) != 0)
            return -1;
    }
    (void)snprintf(button_hotspots[CELL_ANIMATE], sizeof button_hotspots[0], "animate=%d",
                   pr.animate);
    (void)snprintf(button_hotspots[CELL_REDUCE], sizeof button_hotspots[0], "reduced=%d",
                   pr.reduced);
    (void)snprintf(button_hotspots[CELL_VALUE], sizeof button_hotspots[0], "live=%u/%u",
                   (unsigned)live->value, (unsigned)live->maximum);
    (void)snprintf(button_hotspots[CELL_MAXIMUM], sizeof button_hotspots[0], "maximum=%u",
                   (unsigned)live->maximum);
    for (bar = CELL_ANIMATE; bar <= CELL_MAXIMUM; ++bar)
        if (push_cell(BUTTON_NAMES[bar], button_hotspots[bar], bar) != 0)
            return -1;
    (void)snprintf(readout_hotspot, sizeof readout_hotspot,
                   "animate=%d reduced=%d bars=%d moving=%d scale=%d", pr.animate, pr.reduced,
                   BAR_COUNT, moving, g.scale_percent);
    return push_cell("progress-readout", readout_hotspot, CELL_READOUT);
}

const page_hooks_t PROGRESS_PAGE = {build_progress, paint_progress, event_progress,
                                    hotspots_progress, leave_progress, advance_progress,
                                    NULL, NULL};
