/*
 * rmgui_showcase_page_layout.c — the LAYOUT exhibit page: every overflow
 * policy, every image fit, every grid column kind and both maximum bounds on
 * the page's own kernel, a second (probe) kernel that refuses an ASSERT_FITS
 * arrangement, and a readout of the kernel's query API taken every frame.
 * Every caption names the value the kernel holds, read back after the node
 * was declared. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One box size for every demonstration, so the policies compare. */
#define BOX_W 150
#define BOX_H 72
#define BOX_PAD 4
#define IMAGE_BOX_W 136
#define IMAGE_BOX_H 64
#define GRID_FIXED_W 120
#define GRID_CELL_H 24
#define BOUND_MAX_W 200
#define BOUND_MAX_H 44
/* The Grow button widens the CLIP box by this much per click, up to
 * GROW_STEPS clicks, then starts over. */
#define GROW_PX 20
#define GROW_STEPS 3
/* Wide enough for the probe's sentence on one line. */
#define PROBE_WIDE_W 1000
#define API_LINES 4

/* Page-local cell ids (node_id(TAG_EXHIBIT, cell)); containers take ids
 * from CONTAINER_BASE up. */
enum {
    CELL_VIEWPORT = 1,
    CELL_GROW = 2,
    CELL_API = 3,
    CELL_ASSERT = 4,
    CELL_TEXT_BOX = 8,     /* + TEXT_POLICIES index */
    CELL_SCROLL = 16,      /* + SCROLL_DEMOS index */
    CELL_SCROLL_TEXT = 24, /* + SCROLL_DEMOS index */
    CELL_IMAGE = 32,       /* + IMAGE_FITS index */
    CELL_GRID = 40,        /* + column */
    CELL_BOUND = 48,       /* + BOUNDS index */
    CONTAINER_BASE = 256
};

static const char SENTENCE[] =
    "The same long sentence runs past the edge of every box it is given.";
static const char LONG_TEXT[] =
    "The same long sentence runs past the edge of every box it is given. "
    "A second one makes the content taller than the viewport, so the "
    "offset has somewhere to go.";

static const rmgui_layout_overflow_t TEXT_POLICIES[3] = {
    RMGUI_LAYOUT_OVERFLOW_CLIP, RMGUI_LAYOUT_OVERFLOW_WRAP,
    RMGUI_LAYOUT_OVERFLOW_ELLIPSIS};

/* A SCROLL node per scrolling policy. On a scrolling x axis the child keeps
 * its natural width, so SCROLL_X's WRAP sentence stays on one line and
 * overflows; SCROLL_BOTH's child is given twice the box width, so its
 * paragraph wraps there and overflows both axes. */
static const struct {
    rmgui_layout_overflow_t overflow;
    rmgui_scroll_axes_t axes;
    rmgui_layout_overflow_t child_overflow;
    const char *text;
    int child_w;
} SCROLL_DEMOS[3] = {
    {RMGUI_LAYOUT_OVERFLOW_SCROLL_X, RMGUI_SCROLL_AXES_X,
     RMGUI_LAYOUT_OVERFLOW_WRAP, SENTENCE, 0},
    {RMGUI_LAYOUT_OVERFLOW_SCROLL_Y, RMGUI_SCROLL_AXES_Y,
     RMGUI_LAYOUT_OVERFLOW_WRAP, LONG_TEXT, 0},
    {RMGUI_LAYOUT_OVERFLOW_SCROLL_BOTH, RMGUI_SCROLL_AXES_BOTH,
     RMGUI_LAYOUT_OVERFLOW_WRAP, LONG_TEXT, 2 * BOX_W}};

static const rmgui_layout_image_fit_t IMAGE_FITS[4] = {
    RMGUI_LAYOUT_IMAGE_FIT_CONTAIN, RMGUI_LAYOUT_IMAGE_FIT_STRETCH,
    RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE, RMGUI_LAYOUT_IMAGE_FIT_COVER};
/* Each IMAGE box's corner_radius, logical px: CONTAIN rounds its corners,
 * COVER asks for more than half its height, which the kernel clamps to a
 * pill. */
static const int IMAGE_RADII[4] = {12, 0, 0, 64};

static const rmgui_layout_grid_column_t GRID_COLUMNS[4] = {
    {RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED, GRID_FIXED_W},
    {RMGUI_LAYOUT_GRID_COLUMN_KIND_INTRINSIC, 0},
    {RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE, 1},
    {RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE, 2}};

/* The maximum-bound selectors are flags, not an enum: this page's own
 * spelling of the two. */
static const named_t BOUND_NAMES[2] = {NAMED(RMGUI_LAYOUT_BOUND_W),
                                       NAMED(RMGUI_LAYOUT_BOUND_H)};
static const struct {
    unsigned bound;
    int preferred_w;
} BOUNDS[2] = {{RMGUI_LAYOUT_BOUND_W, 0}, {RMGUI_LAYOUT_BOUND_H, BOX_W}};

#define OVERFLOW_PREFIX (sizeof "RMGUI_LAYOUT_OVERFLOW_" - 1u)
#define BOUND_PREFIX (sizeof "RMGUI_LAYOUT_" - 1u)

/*
 * Page state. Indices and handles are those of the last build. The probe
 * kernel is a whole rmgui_layout_t: heap storage that exists only while
 * build_layout runs (probe is NULL otherwise); the build keeps what the
 * page shows of it in the probe_* scalars.
 */
static struct {
    rmgui_layout_t *probe;
    size_t probe_text;
    int probe_wide, probe_boxed;
    uint64_t probe_generation, probe_generation_after;
    rmgui_button_t grow;
    int grow_steps;
    size_t clip_caption;
    int clip_caption_slot;
    uint16_t viewport_scroll;
    uint16_t scrolls[3];
    unsigned serial;
} page;

static uint64_t container_id(void)
{
    return node_id(TAG_EXHIBIT, CONTAINER_BASE + page.serial++);
}

static void box_node(rmgui_layout_node_t *node, int cell,
                     rmgui_layout_node_kind_t kind, int w, int h)
{
    node_init(node, node_id(TAG_EXHIBIT, (unsigned)cell), kind);
    node->preferred_w = w;
    node->preferred_h = h;
    node->pad_l = node->pad_t = node->pad_r = node->pad_b = dpx(BOX_PAD);
    node->font_px = body_px();
}

static int add_container(int parent, rmgui_layout_node_kind_t kind, int gap,
                         size_t *index, rmgui_layout_node_t *node)
{
    node_init(node, container_id(), kind);
    node->gap = gap;
    return node_append(node, parent, index);
}

/* A caption above a demonstration: an empty text slot now, spelled by the
 * caller once the demonstration is declared, so it names what the kernel
 * holds. The node borrows the slot until the next arrange. */
static int add_caption(int parent, int *slot, size_t *index)
{
    const char *text = text_slot(slot, "%s", "");
    if (*slot < 0)
        return -1;
    return add_label(parent, text, *slot, 0, 0, index);
}

static void spell(int slot, const char *text)
{
    (void)snprintf(g.text[slot], sizeof g.text[slot], "%s", text);
}

/* A column: the caption over one demonstration. */
static int add_column(int parent, size_t *column, int *slot,
                      size_t *caption, rmgui_layout_node_t *node)
{
    if (add_container(parent, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(2), column, node) != 0)
        return -1;
    return add_caption((int)*column, slot, caption);
}

/* ------------------------------------------------------ the probe kernel */

/*
 * The same ASSERT_FITS sentence arranged twice on a kernel of its own: into
 * a box it fits (published), then into a box it does not (refused, so the
 * published generation stays the first one). On the page's kernel the
 * refusal would take the whole frame down with it.
 */
static int run_probe(rmgui_layout_node_t *node)
{
    const rmgui_layout_snapshot_t *snapshot;
    size_t root_index = 0;

    SHOW(rmgui_layout_init)(page.probe);
    SHOW(rmgui_layout_set_text_measure)(page.probe, rmgui_font_measure_layout,
                                        &g.font);
    SHOW(rmgui_layout_set_text_prefix)(page.probe, rmgui_font_measure_prefix);
    /* STRETCH hands the sentence the root's width, which is what it must
     * fit; at its intrinsic width it would fit any box. */
    node_init(node, 1u, RMGUI_LAYOUT_NODE_KIND_VBOX);
    node->align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (SHOW(rmgui_layout_add_root)(page.probe, node, &root_index) != 0)
        return -1;
    node_init(node, 2u, RMGUI_LAYOUT_NODE_KIND_TEXT);
    node->text = SENTENCE;
    node->font_px = body_px();
    node->overflow = RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS;
    if (SHOW(rmgui_layout_add_child)(page.probe, root_index, node,
                                     &page.probe_text) != 0)
        return -1;
    page.probe_wide = SHOW(rmgui_layout_arrange)(
        page.probe, root_index,
        (rmgui_rect_t){0, 0, dpx(PROBE_WIDE_W), dpx(BOX_H)});
    snapshot = rmgui_layout_snapshot(page.probe);
    page.probe_generation = snapshot != NULL ? snapshot->generation : 0;
    page.probe_boxed = SHOW(rmgui_layout_arrange)(
        page.probe, root_index, (rmgui_rect_t){0, 0, dpx(BOX_W), dpx(BOX_H)});
    snapshot = rmgui_layout_snapshot(page.probe);
    page.probe_generation_after = snapshot != NULL ? snapshot->generation : 0;
    return 0;
}

/* ------------------------------------------------------------- overflow */

static void spell_text_caption(int slot, const rmgui_layout_node_t *box)
{
    const char *name = name_tail(named(OVERFLOW_NAMES, NAMES_COUNT(OVERFLOW_NAMES),
                                       (int)box->overflow),
                                 OVERFLOW_PREFIX);
    if (box->overflow == RMGUI_LAYOUT_OVERFLOW_CLIP)
        (void)snprintf(g.text[slot], sizeof g.text[slot], "%s, %d px", name,
                       box->preferred_w);
    else
        spell(slot, name);
}

static int add_text_box(int row, int i, rmgui_layout_node_t *node)
{
    size_t column = 0, caption = 0, index = 0;
    int slot = -1;

    if (add_column(row, &column, &slot, &caption, node) != 0)
        return -1;
    box_node(node, CELL_TEXT_BOX + i, RMGUI_LAYOUT_NODE_KIND_TEXT,
             dpx(BOX_W), dpx(BOX_H));
    node->text = SENTENCE;
    node->overflow = TEXT_POLICIES[i];
    if (node->overflow == RMGUI_LAYOUT_OVERFLOW_CLIP)
        node->preferred_w += dpx(GROW_PX) * page.grow_steps;
    if (exhibit_node(node, (int)column, CELL_TEXT_BOX + i, &index) != 0 ||
        SHOW(rmgui_layout_node_get)(&g.kernel, index, node) != 0)
        return -1;
    spell_text_caption(slot, node);
    if (node->overflow == RMGUI_LAYOUT_OVERFLOW_CLIP) {
        page.clip_caption = caption;
        page.clip_caption_slot = slot;
    }
    return 0;
}

/* ASSERT_FITS: the probe kernel's verdict, painted into a box the size of
 * the others; the caption reads the policy back off the probe kernel. */
static int add_assert_box(int row, rmgui_layout_node_t *node)
{
    size_t column = 0, caption = 0;
    int slot = -1;

    if (add_column(row, &column, &slot, &caption, node) != 0)
        return -1;
    box_node(node, CELL_ASSERT, RMGUI_LAYOUT_NODE_KIND_FIXED,
             dpx(BOX_W), dpx(BOX_H));
    if (exhibit_node(node, (int)column, CELL_ASSERT, NULL) != 0 ||
        SHOW(rmgui_layout_node_get)(page.probe, page.probe_text, node) != 0)
        return -1;
    spell(slot, name_tail(named(OVERFLOW_NAMES, NAMES_COUNT(OVERFLOW_NAMES),
                                (int)node->overflow),
                          OVERFLOW_PREFIX));
    return 0;
}

static int add_scroll_box(int row, int i, rmgui_layout_node_t *node)
{
    rmgui_scroll_t scroll;
    size_t column = 0, caption = 0, index = 0;
    int slot = -1;

    memset(&scroll, 0, sizeof scroll);
    scroll.axes = SCROLL_DEMOS[i].axes;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (add_column(row, &column, &slot, &caption, node) != 0)
        return -1;
    box_node(node, CELL_SCROLL + i, RMGUI_LAYOUT_NODE_KIND_SCROLL,
             dpx(BOX_W), dpx(BOX_H));
    if (rmgui_layout_scroll_declare(&g.kernel, node->id, &scroll,
                                    &page.scrolls[i]) != 0)
        return -1;
    node->pad_l = node->pad_t = node->pad_r = node->pad_b = 1;
    node->overflow = SCROLL_DEMOS[i].overflow;
    node->scroll = page.scrolls[i];
    node->align = RMGUI_LAYOUT_ALIGN_START;
    if (exhibit_node(node, (int)column, CELL_SCROLL + i, &index) != 0)
        return -1;
    box_node(node, CELL_SCROLL_TEXT + i, RMGUI_LAYOUT_NODE_KIND_TEXT,
             dpx(SCROLL_DEMOS[i].child_w), 0);
    node->text = SCROLL_DEMOS[i].text;
    node->overflow = SCROLL_DEMOS[i].child_overflow;
    if (exhibit_node(node, (int)index, CELL_SCROLL_TEXT + i, NULL) != 0)
        return -1;
    if (rmgui_layout_node_get(&g.kernel, index, node) != 0)
        memset(node, 0, sizeof *node);
    spell(slot, name_tail(named(OVERFLOW_NAMES, NAMES_COUNT(OVERFLOW_NAMES),
                                (int)node->overflow),
                          OVERFLOW_PREFIX));
    return 0;
}

static int add_overflow_section(int body, rmgui_layout_node_t *node)
{
    uint64_t row_id = container_id();
    size_t title = 0, row = 0;
    int i;

    if (add_container(body, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN), &title, node) != 0 ||
        add_paragraph((int)title,
                      text_slot(NULL, "%s",
                                "Overflow: one sentence per policy in boxes of "
                                "one size. Each caption is the policy the "
                                "kernel holds for its box."),
                      -1, 0, 0, 1) != 0)
        return -1;
    node_init(node, node_id(TAG_EXHIBIT, CELL_GROW), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node->text = "Grow the CLIP box";
    node->font_px = body_px();
    node->focusable = 1;
    node->pad_l = node->pad_r = dpx(DEMO_BUTTON_PAD_X) + RMGUI_PAINT_STROKE_PX;
    node->pad_t = node->pad_b = dpx(DEMO_BUTTON_PAD_Y) + RMGUI_PAINT_STROKE_PX;
    if (exhibit_node(node, (int)title, CELL_GROW, NULL) != 0)
        return -1;
    /* A wrapping row: at a narrow sheet the boxes re-flow, never shrink. */
    node_init(node, row_id, RMGUI_LAYOUT_NODE_KIND_HBOX);
    node->gap = dpx(MARGIN);
    node->overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(node, body, &row) != 0)
        return -1;
    for (i = 0; i < 3; ++i)
        if (add_text_box((int)row, i, node) != 0)
            return -1;
    if (add_assert_box((int)row, node) != 0)
        return -1;
    for (i = 0; i < 3; ++i)
        if (add_scroll_box((int)row, i, node) != 0)
            return -1;
    return 0;
}

/* ------------------------------------------------------------ image fit */

static int add_image_section(int body, rmgui_layout_node_t *node)
{
    size_t row = 0;
    int i;

    if (add_paragraph(body,
                      text_slot(NULL, "%s",
                                "Image fit: the 64x48 test pattern in four IMAGE "
                                "boxes of one size, captioned with the fit the "
                                "kernel holds. CONTAIN and COVER composite it "
                                "filtered inside the node's corner_radius "
                                "(rmgui_fb_blit_masked), STRETCH copies it "
                                "filtered (rmgui_fb_blit_filtered), "
                                "INTEGER_SCALE stays nearest-neighbour."),
                      -1, 0, 0, 0) != 0 ||
        add_container(body, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN), &row, node) != 0)
        return -1;
    for (i = 0; i < 4; ++i) {
        size_t column = 0, caption = 0, index = 0;
        int slot = -1;
        if (add_column((int)row, &column, &slot, &caption, node) != 0)
            return -1;
        box_node(node, CELL_IMAGE + i, RMGUI_LAYOUT_NODE_KIND_IMAGE,
                 dpx(IMAGE_BOX_W), dpx(IMAGE_BOX_H));
        node->image_w = IMAGE_W;
        node->image_h = IMAGE_H;
        node->image_max_scale = 4;
        node->image_fit = IMAGE_FITS[i];
        node->corner_radius = dpx(IMAGE_RADII[i]);
        if (exhibit_node(node, (int)column, CELL_IMAGE + i, &index) != 0)
            return -1;
        if (rmgui_layout_node_get(&g.kernel, index, node) != 0)
            memset(node, 0, sizeof *node);
        spell(slot, name_tail(named(IMAGE_FIT_NAMES, NAMES_COUNT(IMAGE_FIT_NAMES),
                                    (int)node->image_fit),
                              sizeof "RMGUI_LAYOUT_IMAGE_FIT_" - 1u));
    }
    return 0;
}

/* ------------------------------------------------------------ grid columns */

static int add_grid_section(int body, rmgui_layout_node_t *node)
{
    rmgui_layout_grid_t grid;
    size_t grid_index = 0;
    size_t i;

    node_init(node, container_id(), RMGUI_LAYOUT_NODE_KIND_GRID);
    memset(&grid, 0, sizeof grid);
    grid.column_count = 4;
    memcpy(grid.columns, GRID_COLUMNS, sizeof GRID_COLUMNS);
    for (i = 0; i < grid.column_count; ++i)
        if (grid.columns[i].kind == RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED)
            grid.columns[i].value = dpx(grid.columns[i].value);
    grid.column_gap = dpx(MARGIN);
    grid.row_gap = dpx(2);
    if (add_paragraph(body,
                      text_slot(NULL, "%s",
                                "Grid columns: one of each kind; each cell "
                                "paints the width the kernel arranged it at."),
                      -1, 0, 0, 0) != 0 ||
        SHOW(rmgui_layout_grid_declare)(&g.kernel, &grid, &node->grid) != 0 ||
        node_append(node, body, &grid_index) != 0)
        return -1;
    /* Row one: each column's kind, named from the declaration the kernel was
     * handed; row two: the cells whose arranged widths the page paints. */
    for (i = 0; i < grid.column_count; ++i) {
        const char *kind = name_tail(
            named(GRID_COLUMN_KIND_NAMES, NAMES_COUNT(GRID_COLUMN_KIND_NAMES),
                  (int)grid.columns[i].kind),
            sizeof "RMGUI_LAYOUT_GRID_COLUMN_KIND_" - 1u);
        const char *text =
            grid.columns[i].kind == RMGUI_LAYOUT_GRID_COLUMN_KIND_INTRINSIC
                ? text_slot(NULL, "%s", kind)
                : text_slot(NULL, "%s %d", kind, grid.columns[i].value);
        if (add_label((int)grid_index, text, -1, 0, 0, NULL) != 0)
            return -1;
    }
    for (i = 0; i < grid.column_count; ++i) {
        box_node(node, CELL_GRID + (int)i, RMGUI_LAYOUT_NODE_KIND_FIXED, 0,
                 dpx(GRID_CELL_H));
        if (exhibit_node(node, (int)grid_index, CELL_GRID + (int)i, NULL) != 0)
            return -1;
    }
    return 0;
}

/* ------------------------------------------------------------ max bounds */

static int add_bounds_section(int body, rmgui_layout_node_t *node)
{
    size_t row = 0;
    int i;

    if (add_paragraph(body,
                      text_slot(NULL, "%s",
                                "Maximum bounds: max_bound selects which of "
                                "max_w and max_h caps the box; the rest of the "
                                "sentence wraps or is clipped."),
                      -1, 0, 0, 0) != 0 ||
        add_container(body, RMGUI_LAYOUT_NODE_KIND_HBOX, 2 * dpx(MARGIN), &row, node) != 0)
        return -1;
    for (i = 0; i < 2; ++i) {
        size_t column = 0, caption = 0, index = 0;
        int slot = -1;
        if (add_column((int)row, &column, &slot, &caption, node) != 0)
            return -1;
        box_node(node, CELL_BOUND + i, RMGUI_LAYOUT_NODE_KIND_TEXT,
                 dpx(BOUNDS[i].preferred_w), 0);
        node->text = SENTENCE;
        node->overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
        node->max_bound = BOUNDS[i].bound;
        node->max_w = dpx(BOUND_MAX_W);
        node->max_h = dpx(BOUND_MAX_H);
        if (exhibit_node(node, (int)column, CELL_BOUND + i, &index) != 0)
            return -1;
        if (rmgui_layout_node_get(&g.kernel, index, node) != 0)
            memset(node, 0, sizeof *node);
        (void)snprintf(g.text[slot], sizeof g.text[slot], "%s, %s %d",
                       name_tail(named(BOUND_NAMES, NAMES_COUNT(BOUND_NAMES),
                                       (int)node->max_bound),
                                 BOUND_PREFIX),
                       node->max_bound == RMGUI_LAYOUT_BOUND_W ? "max_w" : "max_h",
                       node->max_bound == RMGUI_LAYOUT_BOUND_W ? node->max_w
                                                               : node->max_h);
    }
    return 0;
}

/* ------------------------------------------------------------- the page */

static int add_api_section(int body, rmgui_layout_node_t *node)
{
    if (add_paragraph(body,
                      text_slot(NULL, "%s",
                                "The kernel's query API, read every frame:"),
                      -1, 0, 0, 0) != 0)
        return -1;
    box_node(node, CELL_API, RMGUI_LAYOUT_NODE_KIND_FIXED, 0,
             API_LINES * rmgui_font_line_height(body_px()) + 2 * dpx(BOX_PAD));
    return exhibit_node(node, body, CELL_API, NULL);
}

/* The page's tree, with page.probe live (heap) throughout. */
static int build_body(int parent)
{
    rmgui_layout_node_t node;
    rmgui_scroll_t scroll;
    size_t viewport_index = 0, body = 0;

    if (run_probe(&node) != 0) {
        note_diagnostic("the LAYOUT page's probe kernel refused its tree");
        return -1;
    }
    /* The page scrolls rather than paint past the sheet at a small size. */
    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    node_init(&node, node_id(TAG_EXHIBIT, CELL_VIEWPORT),
              RMGUI_LAYOUT_NODE_KIND_SCROLL);
    if (rmgui_layout_scroll_declare(&g.kernel, node.id, &scroll,
                                    &page.viewport_scroll) != 0)
        return -1;
    node.scroll = page.viewport_scroll;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    node.flex = 1;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&node, parent, CELL_VIEWPORT, &viewport_index) != 0)
        return -1;
    node_init(&node, container_id(), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.gap = dpx(ROW_GAP);
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&node, (int)viewport_index, &body) != 0 ||
        add_overflow_section((int)body, &node) != 0 ||
        add_image_section((int)body, &node) != 0 ||
        add_grid_section((int)body, &node) != 0 ||
        add_bounds_section((int)body, &node) != 0 ||
        add_api_section((int)body, &node) != 0)
        return -1;
    return 0;
}

static int build_layout(int parent)
{
    int built;

    page.serial = 0;
    page.clip_caption_slot = -1;
    page.probe = malloc(sizeof *page.probe);
    if (page.probe == NULL) {
        note_diagnostic("the LAYOUT page's probe kernel could not be allocated");
        return -1;
    }
    built = build_body(parent);
    free(page.probe);
    page.probe = NULL;
    return built;
}

/* ---------------------------------------------------------------- input */

/* The Grow button's activation: the CLIP box widens in place through
 * rmgui_layout_update, and so does its caption's text behind the same
 * pointer. No rebuild: the next arrange re-measures what changed. */
static void grow_clip_box(void)
{
    rmgui_layout_node_t box, caption;
    size_t index = 0;

    page.grow_steps = (page.grow_steps + 1) % (GROW_STEPS + 1);
    if (SHOW(rmgui_layout_find)(&g.kernel, node_id(TAG_EXHIBIT, CELL_TEXT_BOX),
                                &index) != 0 ||
        SHOW(rmgui_layout_node_get)(&g.kernel, index, &box) != 0)
        return;
    box.preferred_w = dpx(BOX_W) + dpx(GROW_PX) * page.grow_steps;
    if (SHOW(rmgui_layout_update)(&g.kernel, index, &box) != 0) {
        note_diagnostic("the CLIP box refused its new width");
        return;
    }
    if (page.clip_caption_slot < 0 ||
        rmgui_layout_node_get(&g.kernel, page.clip_caption, &caption) != 0)
        return;
    spell_text_caption(page.clip_caption_slot, &box);
    if (SHOW(rmgui_layout_update)(&g.kernel, page.clip_caption, &caption) != 0)
        note_diagnostic("the CLIP caption refused its new text");
}

/* A wheel over a scroll box moves it; one it cannot move (or any other
 * wheel on the page) moves the page viewport. */
static int scroll_event(uint16_t handle, const rmgui_input_t *in)
{
    rmgui_input_result_t r =
        rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, handle), in);
    note_result("layout-scroll", r);
    return r.consumed;
}

static int layout_event(size_t index, int cell, const rmgui_input_t *in)
{
    int box = cell >= CELL_SCROLL && cell < CELL_SCROLL + 3 ? cell - CELL_SCROLL
              : cell >= CELL_SCROLL_TEXT && cell < CELL_SCROLL_TEXT + 3
                  ? cell - CELL_SCROLL_TEXT
                  : -1;

    if (cell == CELL_GROW) {
        rmgui_input_result_t r = rmgui_button_input(&page.grow, node_rect(index), in);
        note_result("layout-grow", r);
        if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE)
            grow_clip_box();
        return r.consumed;
    }
    if (in->kind == RMGUI_INPUT_KIND_WHEEL)
        return (box >= 0 && scroll_event(page.scrolls[box], in)) ||
               scroll_event(page.viewport_scroll, in);
    if (cell == CELL_VIEWPORT)
        return scroll_event(page.viewport_scroll, in);
    if (cell >= CELL_SCROLL && cell < CELL_SCROLL + 3)
        return scroll_event(page.scrolls[box], in);
    return 0;
}

/* layout-grow, then layout-scroll per scroll box in SCROLL_DEMOS order,
 * labelled with the kernel's content extent and largest offsets. */
static int layout_hotspots(void)
{
    static char labels[3][96];
    size_t index = 0;
    int i;
    if (rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, CELL_GROW), &index) != 0)
        return 0;
    if (push_hotspot("layout-grow", "Grow the CLIP box", g.page, node_rect(index)) != 0)
        return -1;
    for (i = 0; i < 3; ++i) {
        const rmgui_scroll_t *s = rmgui_layout_scroll_state(&g.kernel, page.scrolls[i]);
        if (s == NULL ||
            rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, CELL_SCROLL + (unsigned)i),
                              &index) != 0)
            continue;
        (void)snprintf(labels[i], sizeof labels[i], "axes=%s content=%dx%d max=%d,%d",
                       name_tail(named(SCROLL_AXES_NAMES, NAMES_COUNT(SCROLL_AXES_NAMES),
                                       (int)s->axes),
                                 strlen("RMGUI_SCROLL_AXES_")),
                       s->content_w, s->content_h,
                       rmgui_scroll_max_offset(s, RMGUI_SCROLL_AXES_X),
                       rmgui_scroll_max_offset(s, RMGUI_SCROLL_AXES_Y));
        if (push_hotspot("layout-scroll", labels[i], g.page, node_rect(index)) != 0)
            return -1;
    }
    return 0;
}

static void layout_leave(void)
{
    memset(&page.grow, 0, sizeof page.grow);
    page.grow_steps = 0;
}

/* ---------------------------------------------------------------- paint */

/* The test pattern resampled into `image`, only where `clip` shows it:
 * nearest-neighbour, the pattern's corners on the rect's corners. */
static void paint_pattern_into(rmgui_target_t *target, int prepare, rmgui_rect_t image, rmgui_rect_t clip)
{
    if (prepare) return;
    rmgui_rect_t visible = rmgui_rect_intersect(
        rmgui_rect_intersect(image, clip),
        (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
    if (image.w <= 0 || image.h <= 0 || g.pattern.pixels == NULL)
        return;
    for (int sy = 0; sy < g.pattern.height; ++sy) {
        int top = image.y + (int)(((int64_t)sy * image.h + g.pattern.height - 1) / g.pattern.height);
        int bottom = image.y + (int)(((int64_t)(sy + 1) * image.h + g.pattern.height - 1) / g.pattern.height);
        if (bottom <= visible.y || top >= visible.y + visible.h)
            continue;
        for (int sx = 0; sx < g.pattern.width; ++sx) {
            int left = image.x + (int)(((int64_t)sx * image.w + g.pattern.width - 1) / g.pattern.width);
            int right = image.x + (int)(((int64_t)(sx + 1) * image.w + g.pattern.width - 1) / g.pattern.width);
            rmgui_rect_t block = rmgui_rect_intersect(
                (rmgui_rect_t){left, top, right - left, bottom - top}, visible);
            const unsigned char *p = &g.pattern.pixels[
                ((size_t)sy * (size_t)g.pattern.width + (size_t)sx) * RMGUI_FB_BYTES_PER_PIXEL];
            if (block.w > 0 && block.h > 0)
                showcase_rmgui_fb_fill_rect(target, prepare, block,
                    (rmgui_color_t){p[0], p[1], p[2], p[3]});
        }
    }
}

/* IMAGE box `fit` (an IMAGE_FITS index) painted from what its node
 * publishes, in one library call for every fit but INTEGER_SCALE, whose
 * whole-number scale stays nearest-neighbour. CONTAIN and COVER composite
 * the pattern inside the visible artwork (image_rect within image_clip)
 * rounded by the node's corner_radius. */
static void paint_image(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int fit)
{
    const rmgui_rect_t source = {0, 0, g.pattern.width, g.pattern.height};
    const rmgui_color_t untinted = {255, 255, 255, 255};
    rmgui_rect_t clip = rmgui_rect_intersect(node->image_clip, node->clip);

    switch (IMAGE_FITS[fit]) {
    case RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE:
        paint_pattern_into(target, prepare, node->image_rect, clip);
        break;
    case RMGUI_LAYOUT_IMAGE_FIT_STRETCH:
        ((void)SHOW(rmgui_fb_blit_filtered), showcase_rmgui_fb_blit_filtered)(target, prepare, &g.pattern, source, node->image_rect, clip);
        break;
    case RMGUI_LAYOUT_IMAGE_FIT_CONTAIN:
    case RMGUI_LAYOUT_IMAGE_FIT_COVER:
        ((void)SHOW(rmgui_fb_blit_masked), showcase_rmgui_fb_blit_masked)(target, prepare, &g.pattern, source, node->image_rect, node->clip,
                                   rmgui_rect_intersect(node->image_rect, node->image_clip),
                                   node->corner_radius, untinted);
        break;
    }
}

static void paint_lines(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                        char lines[][RMGUI_SHOWCASE_LINE_CAP], int count)
{
    int line_h = rmgui_font_line_height(body_px());
    int i;
    for (i = 0; i < count; ++i)
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
                         node->rect.x + dpx(BOX_PAD),
                         node->rect.y + dpx(BOX_PAD) + i * line_h, lines[i],
                         strlen(lines[i]), body_px(),
                         i == 0 ? g.style.colors.text : g.style.colors.text_muted);
}

static void paint_assert(rmgui_target_t *target, int prepare,
                         const rmgui_layout_snapshot_node_t *node,
                         char lines[][RMGUI_SHOWCASE_LINE_CAP])
{
    (void)snprintf(lines[0], sizeof lines[0], "%d px wide: %d", dpx(PROBE_WIDE_W),
                   page.probe_wide);
    (void)snprintf(lines[1], sizeof lines[1], "%d px wide: %d", dpx(BOX_W),
                   page.probe_boxed);
    (void)snprintf(lines[2], sizeof lines[2], "generation %llu %s",
                   (unsigned long long)page.probe_generation_after,
                   page.probe_generation_after == page.probe_generation ? "kept"
                                                                        : "moved");
    paint_lines(target, prepare, node, lines, 3);
}

static rmgui_rect_t published_rect(size_t index)
{
    const rmgui_layout_snapshot_node_t *node =
        SHOW(rmgui_layout_snapshot_node)(&g.kernel, index);
    rmgui_rect_t none = {0, 0, 0, 0};
    return node != NULL ? node->rect : none;
}

/* The query API over the page's own kernel, as of this frame. */
static void paint_api(rmgui_target_t *target, int prepare,
                      const rmgui_layout_snapshot_node_t *node,
                      char lines[][RMGUI_SHOWCASE_LINE_CAP],
                      rmgui_layout_node_t *clip)
{
    const rmgui_layout_snapshot_t *snapshot = SHOW(rmgui_layout_snapshot)(&g.kernel);
    const rmgui_layout_snapshot_node_t *ellipsis = NULL;
    rmgui_layout_links_t links;
    rmgui_rect_t bound[2];
    size_t index = 0;
    int i;

    memset(lines, 0, API_LINES * sizeof lines[0]);
    if (SHOW(rmgui_layout_find)(&g.kernel, node_id(TAG_EXHIBIT, CELL_TEXT_BOX),
                                &index) == 0 &&
        SHOW(rmgui_layout_node_get)(&g.kernel, index, clip) == 0) {
        links = SHOW(rmgui_layout_links)(&g.kernel, index);
        (void)snprintf(lines[0], sizeof lines[0],
                       "find(CLIP box) -> node %zu; node_get: preferred_w %d, "
                       "overflow %s; links: parent %d, first_child %d, "
                       "next_sibling %d",
                       index, clip->preferred_w,
                       name_tail(named(OVERFLOW_NAMES, NAMES_COUNT(OVERFLOW_NAMES),
                                       (int)clip->overflow),
                                 OVERFLOW_PREFIX),
                       links.parent, links.first_child, links.next_sibling);
    }
    if (rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, CELL_TEXT_BOX + 2),
                          &index) == 0)
        ellipsis = SHOW(rmgui_layout_snapshot_node)(&g.kernel, index);
    if (snapshot != NULL && ellipsis != NULL)
        (void)snprintf(lines[1], sizeof lines[1],
                       "snapshot: generation %llu, %zu nodes; ELLIPSIS box: "
                       "text_bytes %u, text_ellipsis %u, rect %d,%d %dx%d",
                       (unsigned long long)snapshot->generation,
                       snapshot->node_count, ellipsis->text_bytes,
                       ellipsis->text_ellipsis, ellipsis->rect.x,
                       ellipsis->rect.y, ellipsis->rect.w, ellipsis->rect.h);
    (void)snprintf(lines[2], sizeof lines[2],
                   "probe kernel: arrange into %dx%d -> %d, generation %llu; "
                   "into %dx%d -> %d (refused), generation %llu kept",
                   dpx(PROBE_WIDE_W), dpx(BOX_H), page.probe_wide,
                   (unsigned long long)page.probe_generation, dpx(BOX_W), dpx(BOX_H),
                   page.probe_boxed,
                   (unsigned long long)page.probe_generation_after);
    for (i = 0; i < 2; ++i)
        bound[i] = rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, CELL_BOUND + (unsigned)i),
                                     &index) == 0
                       ? published_rect(index)
                       : (rmgui_rect_t){0, 0, 0, 0};
    (void)snprintf(lines[3], sizeof lines[3],
                   "bounds: max_w %d -> box %dx%d; max_h %d -> box %dx%d",
                   dpx(BOUND_MAX_W), bound[0].w, bound[0].h, dpx(BOUND_MAX_H),
                   bound[1].w, bound[1].h);
    paint_lines(target, prepare, node, lines, API_LINES);
}

static void layout_paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                         int cell)
{
    rmgui_style_resolved_t rs;
    rmgui_layout_node_t held;
    char lines[API_LINES][RMGUI_SHOWCASE_LINE_CAP];

    if (cell == CELL_VIEWPORT) {
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, page.viewport_scroll),
                             node->clip, &g.style);
        return;
    }
    if (cell == CELL_GROW) {
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, page.grow.states, &rs) != 0)
            return;
        rs.padding_x = dpx(DEMO_BUTTON_PAD_X);
        rs.padding_y = dpx(DEMO_BUTTON_PAD_Y);
        if (rmgui_layout_node_get(&g.kernel, index, &held) != 0)
            memset(&held, 0, sizeof held);
        showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip,
                           held.text);
        return;
    }
    if (cell >= CELL_SCROLL_TEXT && cell < CELL_SCROLL_TEXT + 3) {
        if (rmgui_layout_node_get(&g.kernel, index, &held) != 0)
            memset(&held, 0, sizeof held);
        showcase_rmgui_paint_paragraph(target, prepare, &g.font, node, held.text,
                              body_px(), g.style.colors.text);
        return;
    }
    if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &rs);
    if (cell >= CELL_SCROLL && cell < CELL_SCROLL + 3) {
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel,
                                                       page.scrolls[cell - CELL_SCROLL]),
                             node->clip, &g.style);
    } else if (cell >= CELL_IMAGE && cell < CELL_IMAGE + 4) {
        paint_image(target, prepare, node, cell - CELL_IMAGE);
    } else if (cell >= CELL_GRID && cell < CELL_GRID + 4) {
        (void)snprintf(lines[0], sizeof lines[0], "%d px", node->rect.w);
        paint_lines(target, prepare, node, lines, 1);
    } else if (cell == CELL_ASSERT) {
        paint_assert(target, prepare, node, lines);
    } else if (cell == CELL_API) {
        paint_api(target, prepare, node, lines, &held);
    } else {
        if (rmgui_layout_node_get(&g.kernel, index, &held) != 0)
            memset(&held, 0, sizeof held);
        showcase_rmgui_paint_paragraph(target, prepare, &g.font, node, held.text != NULL ? held.text : "",
                              body_px(), g.style.colors.text);
    }
}

const page_hooks_t LAYOUT_PAGE = {build_layout, layout_paint, layout_event,
                                  layout_hotspots, layout_leave, NULL, NULL, NULL};
