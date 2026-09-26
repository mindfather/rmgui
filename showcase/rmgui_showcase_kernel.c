/*
 * rmgui_showcase_kernel.c — the kernel-vocabulary page: the layout
 * demonstrations and the KERNEL receipt lines that publish their arranged
 * geometry. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* The justify demonstration: four rows this tall, this far apart. */
#define JUSTIFY_ROW_H 18
#define JUSTIFY_GAP 2

const kernel_demo_t KERNEL_DEMOS[] = {
    {DEMO_FLEX, "flex", RMGUI_LAYOUT_NODE_KIND_HBOX, 32, "flex 1:2:1 + gap",
     "HBOX flex 1:2:1 with a gap - flex-grow by weight: the middle child "
     "takes twice the leftover, and the three widths plus the two gaps are "
     "exactly the content box"},
    {DEMO_JUSTIFY, "justify", RMGUI_LAYOUT_NODE_KIND_VBOX, 0,
     "main_align, one row per policy",
     "main_align (CSS justify-content) START, CENTER, END, SPACE_BETWEEN: "
     "four rows of the same three children, one per policy"},
    {DEMO_ALIGN, "align", RMGUI_LAYOUT_NODE_KIND_HBOX, 66,
     "align, one column per policy",
     "align (CSS align-items) START, CENTER, END, STRETCH: four columns of "
     "two children with different intrinsic widths"},
    {DEMO_WRAP, "wrap", RMGUI_LAYOUT_NODE_KIND_HBOX, 0, "row wrap: resize and count rows",
     "RMGUI_LAYOUT_OVERFLOW_WRAP on a row (CSS flex-wrap): eight children re-flow into "
     "more rows as the sheet narrows - resize the window and count them"},
    {DEMO_MAX_WIDTH, "max-width", RMGUI_LAYOUT_NODE_KIND_BUTTON, 0,
     "max_w + wrap",
     "max_w with WRAP on a BUTTON: content that would breach the maximum "
     "wraps inside it instead of overflowing"},
    {DEMO_COLUMN, "column", RMGUI_LAYOUT_NODE_KIND_VBOX, 62, "intrinsic sizes",
     "VBOX: children stacked on the main axis at their intrinsic sizes"},
    {DEMO_GRID, "grid", RMGUI_LAYOUT_NODE_KIND_GRID, 0, "intrinsic + flexible column",
     "GRID: one intrinsic and one flexible column filled row-major, so "
     "labels of different lengths still line up"},
    {DEMO_SCROLL, "scroll", RMGUI_LAYOUT_NODE_KIND_SCROLL, 44, "viewport + bar",
     "SCROLL: a viewport with a retained offset over content three viewports "
     "tall; the bar is rmgui_scroll_paint"},
    {DEMO_LAYER, "layer", RMGUI_LAYOUT_NODE_KIND_LAYER, 44, "an aligned child",
     "LAYER: a child placed inside the layer box by its own align_h and "
     "align_v, stacked over the children before it"},
    {DEMO_PARAGRAPH, "paragraph", RMGUI_LAYOUT_NODE_KIND_TEXT, 0, "measured and wrapped",
     "TEXT: the kernel measures and wraps the paragraph, rmgui_paint_paragraph "
     "paints the lines that measurement produced"},
    {DEMO_IMAGE_CONTAIN, "image-contain", RMGUI_LAYOUT_NODE_KIND_IMAGE, 60,
     "contain, keeps 4:3",
     "IMAGE RMGUI_LAYOUT_IMAGE_FIT_CONTAIN: the kernel fits a 64x48 procedural test "
     "pattern into the cell, keeping 4:3"},
    {DEMO_IMAGE_INTEGER, "image-integer-scale", RMGUI_LAYOUT_NODE_KIND_IMAGE, 60,
     "integer scale, no resample",
     "IMAGE RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE: the same pattern at the largest integer "
     "multiple that fits, so no pixel is resampled"},
    {DEMO_FIXED_LEAF, "fixed", RMGUI_LAYOUT_NODE_KIND_FIXED, 28, "a declared-size leaf",
     "FIXED: a leaf of declared size the kernel places but never measures; "
     "no authored spelling"},
    {DEMO_SELECTABLE, "selectable", RMGUI_LAYOUT_NODE_KIND_SELECTABLE, 28,
     "a trusted row",
     "SELECTABLE: a trusted selectable row; no authored spelling"},
    {DEMO_SPACER, "spacer", RMGUI_LAYOUT_NODE_KIND_SPACER, 22, "paints nothing",
     "SPACER: occupies space and paints nothing, by design"},
    {DEMO_GRAPHIC, "graphic", RMGUI_LAYOUT_NODE_KIND_GRAPHIC, 26,
     "runtime-typed, no painter",
     "GRAPHIC: a runtime-typed graphic, so there is no library painter "
     "for it here"}
};
#define KERNEL_DEMO_COUNT ((int)(sizeof KERNEL_DEMOS / sizeof KERNEL_DEMOS[0]))

/* Content of the layout demonstrations. Static strings: a node borrows its
 * text through the next arrange, and the paint path reads it back off the
 * node instead of keeping a second copy. */
static const char *const DEMO_CHILDREN[8] = {
    "one", "two", "three", "four", "five", "six", "seven", "eight"};
static const char *const ALIGN_NAMES[4] = {"start", "center", "end",
                                           "stretch"};
static const char *const JUSTIFY_NAMES[4] = {"start", "center", "end",
                                             "space-between"};

/* The display spelling of a vocabulary value read back from a declaration:
 * its public name less `prefix`, recorded as exhibited. */
static const char *shown(const named_t *table, size_t count, int value,
                         size_t prefix)
{
    return name_tail(named(table, count, value), prefix);
}

#define KIND_PREFIX (sizeof "RMGUI_LAYOUT_NODE_KIND_" - 1u)

static int add_probe(int demo, const char *name, size_t node)
{
    if (g.probe_count >= MAX_KERNEL_PROBES)
        return -1;
    g.probes[g.probe_count].demo = demo;
    (void)snprintf(g.probes[g.probe_count].probe,
                   sizeof g.probes[g.probe_count].probe, "%s", name);
    g.probes[g.probe_count].node = node;
    ++g.probe_count;
    return 0;
}

/* A layout demonstration's child: a real element, because an empty box
 * demonstrates nothing. */
static int add_demo_child(int parent, const char *text, int preferred_w,
                          int preferred_h, int flex, role_kind_t role,
                          size_t *out_index)
{
    /* Ids come off one running counter: a per-demo arithmetic scheme collides
     * the moment two demonstrations have different child counts, and the
     * kernel refuses a duplicate id (as it should). */
    rmgui_layout_node_t child = node_new(node_id(TAG_DEMO, g.demo_serial++),
                               role == ROLE_DEMO_BUTTON ? RMGUI_LAYOUT_NODE_KIND_BUTTON
                                                        : RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
    size_t index = 0;
    child.text = text;
    child.font_px = body_px();
    child.preferred_w = preferred_w;
    child.preferred_h = preferred_h;
    child.flex = (unsigned)flex;
    /* The painted pads plus the face's stroke: the kernel then measures the
     * same content box the painter draws into. */
    child.pad_l = child.pad_r = dpx(DEMO_CHILD_PAD_X) + RMGUI_PAINT_STROKE_PX;
    child.pad_t = child.pad_b = dpx(DEMO_CHILD_PAD_Y) + RMGUI_PAINT_STROKE_PX;
    if (node_append(&child, parent, &index) != 0)
        return -1;
    g.roles[index].role = role;
    if (out_index != NULL)
        *out_index = index;
    return 0;
}

/* The DEMO_GRID cell's two-column grid: an intrinsic column beside a
 * flexible one. Declared before the cell, which carries the handle. */
static int declare_cell_grid(rmgui_layout_node_t *cell)
{
    rmgui_layout_grid_t grid;
    memset(&grid, 0, sizeof grid);
    grid.column_count = 2;
    grid.columns[0].kind = RMGUI_LAYOUT_GRID_COLUMN_KIND_INTRINSIC;
    grid.columns[1].kind = RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE;
    grid.columns[1].value = 1;
    grid.column_gap = dpx(MARGIN);
    grid.row_gap = dpx(2);
    return rmgui_layout_grid_declare(&g.kernel, &grid, &cell->grid);
}

/* The DEMO_SCROLL cell's vertical scroll state, with its bar always shown. */
static int declare_cell_scroll(rmgui_layout_node_t *cell)
{
    rmgui_scroll_t scroll;
    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
    scroll.thickness = RMGUI_SCROLL_BAR_WIDTH;
    cell->overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    return rmgui_layout_scroll_declare(&g.kernel, node_id(TAG_INNER, 200u),
                                       &scroll, &cell->scroll);
}

static int add_kernel_demo(int parent, int demo_index)
{
    const kernel_demo_t *demo = &KERNEL_DEMOS[demo_index];
    rmgui_layout_node_t group = node_new(node_id(TAG_ROW, (unsigned)demo_index),
                               RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_layout_node_t cell;
    size_t group_index = 0;
    size_t cell_index = 0;
    int slot = g.specimen_count;
    int caption_slot = -1;
    const char *caption;
    int i;

    if (slot >= RMGUI_SHOWCASE_MAX_SPECIMENS)
        return -1;
    group.gap = dpx(2);
    group.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&group, parent, &group_index) != 0)
        return -1;
    /* The caption names the kind the kernel holds for the cell, so its text
     * is written once the cell is declared; the node borrows the slot until
     * the next arrange, which reads the final spelling. */
    caption = text_slot(&caption_slot, "%s", demo->caption);
    if (caption_slot < 0 ||
        add_paragraph((int)group_index, caption, caption_slot, 0, 0, 0) != 0)
        return -1;

    cell = node_new(node_id(TAG_CELL, 128u + (unsigned)demo_index),
                    demo->kind);
    cell.preferred_h = dpx(demo->height);
    cell.pad_l = cell.pad_t = cell.pad_r = cell.pad_b = dpx(KERNEL_PAD);
    cell.gap = dpx(MARGIN);
    cell.font_px = body_px();
    switch (demo->id) {
    case DEMO_WRAP:
        cell.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
        break;
    case DEMO_PARAGRAPH:
        cell.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
        cell.text =
            "A paragraph the kernel measures and wraps at the width it was "
            "given: rmgui_paint_paragraph paints exactly the lines that "
            "measurement produced, so text can never run past the box that "
            "bounds it.";
        break;
    case DEMO_MAX_WIDTH:
        cell.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
        cell.max_bound = RMGUI_LAYOUT_BOUND_W;
        cell.max_w = dpx(WRAP_BUTTON_MAX_W);
        cell.text = "Wrap when the maximum width is breached";
        /* The pads the button painter is handed, plus its stroke: the label
         * wraps at the width the kernel measured, not two pixels wider. */
        cell.pad_l = cell.pad_r = dpx(DEMO_BUTTON_PAD_X) + RMGUI_PAINT_STROKE_PX;
        cell.pad_t = cell.pad_b = dpx(DEMO_BUTTON_PAD_Y) + RMGUI_PAINT_STROKE_PX;
        break;
    case DEMO_ALIGN:
        cell.align = RMGUI_LAYOUT_ALIGN_START;
        break;
    case DEMO_JUSTIFY:
        /* The rows, their gaps and the pads, summed from the scaled parts
         * so rounding never clips the last row, plus 2 px to spare. */
        cell.gap = dpx(JUSTIFY_GAP);
        cell.preferred_h = 4 * dpx(JUSTIFY_ROW_H) + 3 * dpx(JUSTIFY_GAP) +
                           2 * dpx(KERNEL_PAD) + dpx(2);
        /* The four rows must FILL the cell, or every main_align policy has no
         * leftover to place and they all look alike. */
        cell.align = RMGUI_LAYOUT_ALIGN_STRETCH;
        break;
    case DEMO_IMAGE_CONTAIN:
    case DEMO_IMAGE_INTEGER:
        cell.image_w = IMAGE_W;
        cell.image_h = IMAGE_H;
        cell.image_max_scale = 4;
        cell.image_fit = demo->id == DEMO_IMAGE_CONTAIN
                             ? RMGUI_LAYOUT_IMAGE_FIT_CONTAIN : RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE;
        break;
    case DEMO_SELECTABLE:
        cell.text = "a trusted selectable row";
        break;
    case DEMO_GRID:
        if (declare_cell_grid(&cell) != 0)
            return -1;
        break;
    case DEMO_SCROLL:
        if (declare_cell_scroll(&cell) != 0)
            return -1;
        break;
    default:
        break;
    }
    if (node_append(&cell, (int)group_index, &cell_index) != 0)
        return -1;
    (void)snprintf(g.text[caption_slot], sizeof g.text[caption_slot], "%s: %s",
                   shown(NODE_KIND_NAMES, NAMES_COUNT(NODE_KIND_NAMES),
                         (int)node_declared(cell_index).kind, KIND_PREFIX),
                   demo->caption);

    /* The cell is a specimen too: its frame is painted from the declaration,
     * so the sample-point comparison covers the kernel page as well. */
    {
        rmgui_specimen_t *spec = &g.specimens[slot];
        memset(spec, 0, sizeof *spec);
        spec->page = g.page;
        spec->kernel_specimen = 1;
        spec->kind = demo->kind;
        spec->exposure = KIND_ROWS[demo->kind].exposure;
        spec->library_painter = 1;
        (void)snprintf(spec->label, sizeof spec->label, "%s %s", demo->name,
                       exposure_name(KIND_ROWS[demo->kind].exposure));
        (void)snprintf(spec->owner, sizeof spec->owner, "%s", demo->label);
        (void)snprintf(g.specimen_text[slot], sizeof g.specimen_text[0], "%s",
                       demo->name);
        g.specimen_nodes[slot] = cell_index;
        g.specimen_meta[slot].purpose = SPEC_KERNEL;
        g.specimen_meta[slot].index = demo_index;
        g.roles[cell_index].role = ROLE_SPECIMEN;
        g.roles[cell_index].specimen = slot;
        ++g.specimen_count;
    }
    if (add_probe(demo_index, "cell", cell_index) != 0)
        return -1;

    switch (demo->id) {
    case DEMO_FLEX: {
        static const int WEIGHTS[3] = {1, 2, 1};
        static const char *const LABELS[3] = {"flex 1", "flex 2", "flex 1"};
        /*
         * One common basis for the three children, declared rather than
         * inherited from their text: flex-grow distributes the LEFTOVER, so
         * with three different intrinsic widths the arranged widths are not
         * in the weight ratio and nothing about the ratio is checkable. With
         * an equal basis the receipt's `basis=` plus the arranged widths pin
         * the distribution exactly.
         */
        for (i = 0; i < 3; ++i) {
            size_t child = 0;
            char name[PROBE_NAME_CAP];
            if (add_demo_child((int)cell_index, LABELS[i], dpx(FLEX_BASIS_W), 0,
                               WEIGHTS[i], ROLE_DEMO_BUTTON, &child) != 0)
                return -1;
            (void)snprintf(name, sizeof name, "child%d", i);
            if (add_probe(demo_index, name, child) != 0)
                return -1;
        }
        return 0;
    }
    case DEMO_JUSTIFY: {
        static const rmgui_layout_main_align_t POLICIES[4] = {
            RMGUI_LAYOUT_MAIN_ALIGN_START, RMGUI_LAYOUT_MAIN_ALIGN_CENTER, RMGUI_LAYOUT_MAIN_ALIGN_END,
            RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN};
        for (i = 0; i < 4; ++i) {
            rmgui_layout_node_t row = node_new(node_id(TAG_INNER,
                                             (unsigned)(demo_index * 16 + i)),
                                     RMGUI_LAYOUT_NODE_KIND_HBOX);
            size_t row_index = 0;
            int child_index;
            row.main_align = POLICIES[i];
            row.gap = dpx(4);
            row.preferred_h = dpx(JUSTIFY_ROW_H);
            if (node_append(&row, (int)cell_index, &row_index) != 0)
                return -1;
            /* The first child is the row's caption: the policy the kernel
             * holds for the row, at its intrinsic width. */
            for (child_index = 0; child_index < 3; ++child_index) {
                size_t child = 0;
                char name[PROBE_NAME_CAP];
                const char *text =
                    child_index == 0
                        ? shown(MAIN_ALIGN_NAMES, NAMES_COUNT(MAIN_ALIGN_NAMES),
                                (int)node_declared(row_index).main_align,
                                sizeof "RMGUI_LAYOUT_MAIN_ALIGN_" - 1u)
                        : DEMO_CHILDREN[child_index];
                if (add_demo_child((int)row_index, text,
                                   child_index == 0 ? 0 : dpx(44), dpx(16), 0,
                                   ROLE_DEMO_BOX, &child) != 0)
                    return -1;
                if (child_index == 1)
                    continue;
                (void)snprintf(name, sizeof name, "%s.%s", JUSTIFY_NAMES[i],
                               child_index == 0 ? "first" : "last");
                if (add_probe(demo_index, name, child) != 0)
                    return -1;
            }
        }
        return 0;
    }
    case DEMO_ALIGN: {
        static const rmgui_layout_align_t POLICIES[4] = {
            RMGUI_LAYOUT_ALIGN_START, RMGUI_LAYOUT_ALIGN_CENTER, RMGUI_LAYOUT_ALIGN_END, RMGUI_LAYOUT_ALIGN_STRETCH};
        for (i = 0; i < 4; ++i) {
            rmgui_layout_node_t column = node_new(
                node_id(TAG_INNER, 64u + (unsigned)(demo_index * 16 + i)),
                RMGUI_LAYOUT_NODE_KIND_VBOX);
            size_t column_index = 0;
            int child_index;
            char name[PROBE_NAME_CAP];
            column.align = POLICIES[i];
            column.gap = dpx(2);
            column.flex = 1;
            if (node_append(&column, (int)cell_index, &column_index) != 0)
                return -1;
            /* A wide child named after the column's policy as the kernel
             * holds it, over a thin one, so the policy shows in the gap. */
            for (child_index = 0; child_index < 2; ++child_index) {
                size_t child = 0;
                const char *text =
                    child_index == 0
                        ? shown(LAYOUT_ALIGN_NAMES, NAMES_COUNT(LAYOUT_ALIGN_NAMES),
                                (int)node_declared(column_index).align,
                                sizeof "RMGUI_LAYOUT_ALIGN_" - 1u)
                        : "x";
                if (add_demo_child((int)column_index, text, 0, dpx(20), 0,
                                   ROLE_DEMO_BOX, &child) != 0)
                    return -1;
                (void)snprintf(name, sizeof name, "%s.child%d",
                               ALIGN_NAMES[i], child_index);
                if (add_probe(demo_index, name, child) != 0)
                    return -1;
            }
            (void)snprintf(name, sizeof name, "%s.column", ALIGN_NAMES[i]);
            if (add_probe(demo_index, name, column_index) != 0)
                return -1;
        }
        return 0;
    }
    case DEMO_WRAP: {
        for (i = 0; i < 8; ++i) {
            size_t child = 0;
            char name[PROBE_NAME_CAP];
            if (add_demo_child((int)cell_index, DEMO_CHILDREN[i], dpx(128), dpx(20),
                               0, ROLE_DEMO_BOX, &child) != 0)
                return -1;
            (void)snprintf(name, sizeof name, "child%d", i);
            if (add_probe(demo_index, name, child) != 0)
                return -1;
        }
        return 0;
    }
    case DEMO_COLUMN: {
        for (i = 0; i < 3; ++i) {
            size_t child = 0;
            char name[PROBE_NAME_CAP];
            if (add_demo_child((int)cell_index, DEMO_CHILDREN[i], 0, 0, 0,
                               ROLE_DEMO_BUTTON, &child) != 0)
                return -1;
            (void)snprintf(name, sizeof name, "child%d", i);
            if (add_probe(demo_index, name, child) != 0)
                return -1;
        }
        return 0;
    }
    case DEMO_GRID: {
        static const char *const CELLS[4] = {
            "left", "a much longer right cell", "second row", "and its cell"};
        for (i = 0; i < 4; ++i) {
            size_t child = 0;
            char name[PROBE_NAME_CAP];
            if (add_demo_child((int)cell_index, CELLS[i], 0, dpx(20), 0,
                               ROLE_DEMO_BOX, &child) != 0)
                return -1;
            (void)snprintf(name, sizeof name, "cell%d", i);
            if (add_probe(demo_index, name, child) != 0)
                return -1;
        }
        return 0;
    }
    case DEMO_SCROLL: {
        size_t child = 0;
        /* Taller than the viewport, so the retained offset and the bar have
         * something to describe. */
        if (add_demo_child((int)cell_index,
                           "content three viewports tall", 0,
                           3 * dpx(KERNEL_CELL_H), 0, ROLE_DEMO_BOX, &child) != 0)
            return -1;
        g.roles[cell_index].role = ROLE_SCROLLBAR;
        g.roles[cell_index].specimen = slot;
        g.roles[cell_index].slot = (int)node_declared(cell_index).scroll;
        return add_probe(demo_index, "child0", child);
    }
    case DEMO_LAYER: {
        /* A plain layer child placed by its own align_h/align_v. Overlays are
         * the OVERLAY page's subject: one declared here would be published
         * above the Settings window, and a POPUP one would become the scope
         * of hit testing and focus for the whole page. */
        rmgui_layout_node_t child = node_new(node_id(TAG_INNER, 210u),
                                             RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
        size_t index = 0;
        child.text = "an aligned child";
        child.font_px = body_px();
        child.preferred_w = dpx(148);
        child.preferred_h = dpx(20);
        child.align_h = RMGUI_LAYOUT_ALIGN_END;
        child.align_v = RMGUI_LAYOUT_ALIGN_START;
        child.pad_l = child.pad_r = dpx(6);
        if (node_append(&child, (int)cell_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_DEMO_BOX;
        return add_probe(demo_index, "child0", index);
    }
    case DEMO_FIXED_LEAF:
    case DEMO_PARAGRAPH:
    case DEMO_IMAGE_CONTAIN:
    case DEMO_IMAGE_INTEGER:
    case DEMO_MAX_WIDTH:
    case DEMO_SELECTABLE:
    case DEMO_SPACER:
    case DEMO_GRAPHIC:
    default:
        return 0;
    }
}

/* ------------------------------------------------------ the pointer probe */

/* What the kernel reports under the retained pointer. */
typedef struct {
    int inside;        /* the pointer is over the sheet */
    int hit;           /* rmgui_layout_hit_test found a node */
    size_t index;
    uint64_t id;
    rmgui_layout_node_kind_t kind;
    int contains;      /* rmgui_layout_contains of that node at the pointer */
    int in_settings;   /* the node lies in the Settings window's tree */
} pointer_probe_t;

/* 1 when node `index` is the Settings window node or lies under it. */
static int in_settings_window(size_t index)
{
    int node = (int)index;
    int depth;
    for (depth = 0; node >= 0 && depth <= RMGUI_LAYOUT_MAX_DEPTH; ++depth) {
        if (g.roles[node].role == ROLE_SETTINGS)
            return 1;
        node = rmgui_layout_links(&g.kernel, (size_t)node).parent;
    }
    return 0;
}

static pointer_probe_t probe_pointer(void)
{
    pointer_probe_t probe;
    const rmgui_layout_snapshot_node_t *node;

    memset(&probe, 0, sizeof probe);
    probe.inside = g.pointer_inside;
    if (!probe.inside ||
        SHOW(rmgui_layout_hit_test)(&g.kernel, g.pointer_x, g.pointer_y,
                                    &probe.index) != 0)
        return probe;
    node = rmgui_layout_snapshot_node(&g.kernel, probe.index);
    if (node == NULL)
        return probe;
    probe.hit = 1;
    probe.id = node->id;
    probe.kind = node_declared(probe.index).kind;
    probe.contains =
        SHOW(rmgui_layout_contains)(node, g.pointer_x, g.pointer_y);
    probe.in_settings = in_settings_window(probe.index);
    return probe;
}

/* The probe's readout cell: two lines under the demonstrations. */
static int add_pointer_probe(int sheet)
{
    rmgui_layout_node_t cell = node_new(node_id(TAG_EXHIBIT, 0u),
                                        RMGUI_LAYOUT_NODE_KIND_FIXED);
    cell.preferred_h = 2 * rmgui_font_line_height(body_px()) + 2 * dpx(KERNEL_PAD);
    return exhibit_node(&cell, sheet, 0, NULL);
}

/*
 * The kernel page's paint hook: the pointer probe, recomputed every frame
 * from the retained pointer, so the readout follows the pointer without a
 * rebuild.
 */
void kernel_paint(size_t index, const rmgui_layout_snapshot_node_t *node,
                  int cell)
{
    pointer_probe_t probe = probe_pointer();
    char line[RMGUI_SHOWCASE_LINE_CAP];
    rmgui_rect_t box = inset(node->rect, dpx(KERNEL_PAD));
    int line_h = rmgui_font_line_height(body_px());
    const char *second;

    (void)index;
    (void)cell;
    if (!probe.inside)
        (void)snprintf(line, sizeof line,
                       "pointer probe: move the pointer over the page");
    else if (!probe.hit)
        (void)snprintf(line, sizeof line,
                       "pointer %d,%d: rmgui_layout_hit_test -> -1, nothing "
                       "under it", g.pointer_x, g.pointer_y);
    else
        (void)snprintf(line, sizeof line,
                       "pointer %d,%d: rmgui_layout_hit_test -> node %zu (%s, "
                       "id 0x%llx), rmgui_layout_contains = %d",
                       g.pointer_x, g.pointer_y, probe.index,
                       shown(NODE_KIND_NAMES, NAMES_COUNT(NODE_KIND_NAMES),
                             (int)probe.kind, KIND_PREFIX),
                       (unsigned long long)probe.id, probe.contains);
    second = !probe.hit ? "the frontmost node under the pointer, from the "
                          "published generation"
             : probe.in_settings
                 ? "in the Settings window: its MODELESS layer is hit "
                   "before the page under it"
                 : "in the page tree: an open Settings window's MODELESS "
                   "layer would be tried first";
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, box.x, box.y,
                     line, strlen(line), body_px(), g.style.colors.text);
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, box.x,
                     box.y + line_h, second, strlen(second), body_px(),
                     g.style.colors.text_muted);
}

/* The pointer probe's receipt line: what the readout shows. */
static const char *pointer_probe_line(int index)
{
    pointer_probe_t probe = probe_pointer();
    (void)snprintf(g.line, sizeof g.line,
                   "index=%d row=%s demo=pointer probe=hit_test at=%d,%d "
                   "inside=%d hit=%d node=%zu id=0x%llx contains=%d "
                   "settings=%d",
                   index, probe.hit ? KIND_ROWS[probe.kind].name : "-",
                   g.pointer_x, g.pointer_y, probe.inside, probe.hit,
                   probe.index, (unsigned long long)probe.id, probe.contains,
                   probe.in_settings);
    return g.line;
}

int add_kernel_body(int sheet)
{
    rmgui_layout_node_t viewport = node_new(node_id(TAG_ROWS, 2u), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_layout_node_t grid_node = node_new(node_id(TAG_ROWS, 1u), RMGUI_LAYOUT_NODE_KIND_GRID);
    rmgui_layout_grid_t grid;
    rmgui_scroll_t scroll;
    uint16_t handle = 0;
    uint16_t scroll_handle = 0;
    size_t viewport_index = 0;
    size_t grid_index = 0;
    int i;

    /* Three columns of demonstrations, which is the kernel's own GRID doing
     * the work: sixteen layouts do not fit one under another, and two columns
     * ran the last four rows off the bottom of a 760 px sheet. */
    memset(&grid, 0, sizeof grid);
    grid.column_count = 3;
    grid.columns[0].kind = RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE;
    grid.columns[0].value = 1;
    grid.columns[1].kind = RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE;
    grid.columns[1].value = 1;
    grid.columns[2].kind = RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE;
    grid.columns[2].value = 1;
    grid.column_gap = dpx(MARGIN);
    grid.row_gap = dpx(ROW_GAP);
    if (rmgui_layout_grid_declare(&g.kernel, &grid, &handle) != 0) {
        note_diagnostic("the kernel page's column grid was refused");
        return -1;
    }
    /*
     * The grid lives in a SCROLL viewport, because sixteen demonstrations are
     * taller than a small window and a page that paints past its own box is
     * exactly text leaving its box. Overflow is clipped by the kernel
     * and reported by the bar, never painted over the status band.
     */
    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    scroll.thickness = RMGUI_SCROLL_BAR_WIDTH;
    if (rmgui_layout_scroll_declare(&g.kernel, node_id(TAG_ROWS, 2u), &scroll,
                          &scroll_handle) != 0) {
        note_diagnostic("the kernel page's scroll viewport was refused");
        return -1;
    }
    viewport.scroll = scroll_handle;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.min_h = 0;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&viewport, sheet, &viewport_index) != 0)
        return -1;
    g.roles[viewport_index].role = ROLE_SCROLLBAR;
    g.roles[viewport_index].specimen = -1;
    g.roles[viewport_index].slot = (int)scroll_handle;
    grid_node.grid = handle;
    if (node_append(&grid_node, (int)viewport_index, &grid_index) != 0)
        return -1;
    for (i = 0; i < KERNEL_DEMO_COUNT; ++i) {
        if (add_kernel_demo((int)grid_index, i) == 0)
            continue;
        /* Which layout ran out of nodes, probes or side tables: a page that
         * cannot be built says which row it choked on rather than reporting
         * "out of range" to the operator. */
        {
            char message[RMGUI_SHOWCASE_MESSAGE_CAP];
            (void)snprintf(message, sizeof message,
                           "the kernel page could not declare the \"%s\" "
                           "layout (node, probe or side-table cap)",
                           KERNEL_DEMOS[i].name);
            note_diagnostic(message);
        }
        return -1;
    }
    return add_pointer_probe(sheet);
}

int rmgui_showcase_kernel_count(void)
{
    if (!g.ready || g.page != RMGUI_SHOWCASE_KERNEL_PAGE)
        return 0;
    /* The layout probes, then the pointer probe. */
    return g.probe_count + 1;
}

/*
 * One probed node of one layout demonstration, as ARRANGED. Flex
 * distribution, justification, alignment, wrap row count and image fit are
 * all read off these rects: the gate never reads back the declaration that
 * asked for them.
 */
const char *rmgui_showcase_kernel_line(int index)
{
    const rmgui_layout_snapshot_node_t *node;
    rmgui_layout_node_t declared;
    const kernel_demo_t *demo;
    rmgui_rect_t content;
    int used;

    if (!g.ready || g.page != RMGUI_SHOWCASE_KERNEL_PAGE || index < 0 ||
        index > g.probe_count) {
        g.line[0] = '\0';
        return g.line;
    }
    if (index == g.probe_count)
        return pointer_probe_line(index);
    demo = &KERNEL_DEMOS[g.probes[index].demo];
    node = rmgui_layout_snapshot_node(&g.kernel, g.probes[index].node);
    if (node == NULL) {
        g.line[0] = '\0';
        return g.line;
    }
    /* The content box: the rect the children were distributed inside, which
     * is what a flex or justify assertion measures against. */
    declared = node_declared(g.probes[index].node);
    content.x = node->rect.x + declared.pad_l;
    content.y = node->rect.y + declared.pad_t;
    content.w = node->rect.w - declared.pad_l - declared.pad_r;
    content.h = node->rect.h - declared.pad_t - declared.pad_b;
    used = snprintf(g.line, sizeof g.line,
                    "index=%d row=%s demo=%s probe=%s rect=%d,%d,%d,%d "
                    "content=%d,%d,%d,%d gap=%d basis=%d",
                    index, KIND_ROWS[demo->kind].name, demo->name,
                    g.probes[index].probe, node->rect.x, node->rect.y,
                    node->rect.w, node->rect.h, content.x, content.y,
                    content.w, content.h, declared.gap,
                    declared.preferred_w);
    /* The fitted rect, whenever the kernel produced one: CONTAIN publishes a
     * rect with no integer scale, INTEGER_SCALE publishes both. */
    if (used > 0 && (size_t)used < sizeof g.line && node->image_rect.w > 0)
        used += snprintf(g.line + used, sizeof g.line - (size_t)used,
                         " image=%d,%d,%d,%d scale=%d", node->image_rect.x,
                         node->image_rect.y, node->image_rect.w,
                         node->image_rect.h, node->image_scale);
    if (used > 0 && (size_t)used < sizeof g.line)
        (void)snprintf(g.line + used, sizeof g.line - (size_t)used,
                       " truncated=%u flow=%d visible=%u",
                       node->text_truncated, node->flow_w,
                       node->visible);
    return g.line;
}
