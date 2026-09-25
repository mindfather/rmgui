/*
 * rmgui_showcase.c — one LIVE element of every RMGui class, painted by the
 * library's own painters from a SET of style states the pointer and the
 * keyboard own, plus the layout vocabulary the kernel arranges.
 *
 * Structure:
 *   - the page list is a TABLE: a page hosts the classes whose behaviour is
 *     coupled (DROPDOWN hosts LIST_ROW, because a dropdown option IS a list
 *     row), and the last page is the kernel's layout vocabulary. Every class
 *     appears on exactly one page, which the gate asserts from the receipt;
 *   - a class page is one live element, a label showing the SET of states it
 *     is currently in, a DISABLED toggle, the values the element emits, and
 *     the per-class extras that make the class testable (the dropdown's
 *     popup and a list, the radio group, the tab strip over its panel);
 *   - every cell carries an exposure verdict (public / host-only /
 *     kernel-only). The page labels the vocabulary; it never exposes it.
 *
 * State selection is the HOST's job, exactly as ui_widget.h says: the painters
 * take a resolved record whose state SET this file decides (pointer
 * ownership, focus, selection, the disabled toggle) and rmgui_style_resolve
 * merges; nothing here knows which colour a state consumes.
 *
 * Nothing is sized by a constant a viewport can outgrow: the sheet is
 * re-arranged at whatever size the host last handed to
 * rmgui_showcase_resize(), so the page re-places instead of being clipped.
 * Text is bounded by the kernel — wrapped where it is prose, ellipsized where
 * it is a single-line readout, and intrinsic where it is a name that must
 * never truncate.
 *
 * Determinism: no wall clock, no random, no
 * uninitialised pixel — the sheet is a pure function of (sheet size, installed
 * declaration, input applied so far), which is what makes the native/wasm
 * parity comparison byte-exact. The caret blinks on the page's own frame
 * counter, which is part of that input history.
 *
 * This unit holds the page table, the state record, the tree utilities and
 * the lifecycle; rmgui_showcase_internal.h names the units beside it.
 */
#include "rmgui_showcase_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const class_row_t CLASSES[RMGUI_STYLE_CLASS_COUNT] = {
    {RMGUI_STYLE_CLASS_BUTTON, "BUTTON", "button", RMGUI_EXPOSURE_PUBLIC, 1, ""},
    {RMGUI_STYLE_CLASS_DROPDOWN, "DROPDOWN", "", RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_SLIDER, "SLIDER", "slider", RMGUI_EXPOSURE_PUBLIC, 1, ""},
    {RMGUI_STYLE_CLASS_RADIO, "RADIO", "radio", RMGUI_EXPOSURE_PUBLIC, 1, ""},
    {RMGUI_STYLE_CLASS_LIST_ROW, "LIST_ROW", "", RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_FIELD, "FIELD", "", RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_TAB, "TAB", "", RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_WINDOW_FRAME, "WINDOW_FRAME", "",
     RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "CONTEXT_MENU", "",
     RMGUI_EXPOSURE_HOST_ONLY, 1, ""}
};

const page_row_t PAGES[] = {
    {"BUTTON", 1, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0},
    {"DROPDOWN", 2, {RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_CLASS_LIST_ROW}, 0},
    {"SLIDER", 1, {RMGUI_STYLE_CLASS_SLIDER, RMGUI_STYLE_CLASS_SLIDER}, 0},
    {"RADIO", 1, {RMGUI_STYLE_CLASS_RADIO, RMGUI_STYLE_CLASS_RADIO}, 0},
    {"FIELD", 1, {RMGUI_STYLE_CLASS_FIELD, RMGUI_STYLE_CLASS_FIELD}, 0},
    {"TAB", 1, {RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_CLASS_TAB}, 0},
    {"WINDOW_FRAME", 1,
     {RMGUI_STYLE_CLASS_WINDOW_FRAME, RMGUI_STYLE_CLASS_WINDOW_FRAME}, 0},
    {"CONTEXT_MENU", 1,
     {RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_CLASS_CONTEXT_MENU}, 0},
    {"KERNEL", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 1}
};
/* The header's page count IS this table's length. */
typedef char rmgui_page_table_matches_header[
    (sizeof PAGES / sizeof PAGES[0]) == (size_t)RMGUI_SHOWCASE_PAGE_COUNT
        ? 1 : -1];

/* The page's state record; its type is in rmgui_showcase_internal.h. */
struct showcase_state g;

/* ------------------------------------------------------------- utilities */

uint64_t node_id(unsigned tag, unsigned index)
{
    return ((uint64_t)0x524d47u << 40) | ((uint64_t)tag << 20) |
           (uint64_t)index;
}

rmgui_layout_node_t node_new(uint64_t id, rmgui_layout_node_kind_t kind)
{
    rmgui_layout_node_t node;
    memset(&node, 0, sizeof node);
    node.id = id;
    node.kind = kind;
    node.parent = -1;
    node.first_child = -1;
    node.next_sibling = -1;
    return node;
}

/* Append `node` as the last child of `parent` (-1 for the root). */
int node_append(rmgui_layout_node_t *node, int parent, size_t *out_index)
{
    rmgui_layout_t *k = &g.kernel;
    size_t index = 0;
    node->parent = parent;
    if (rmgui_layout_node_add(k, g.slot, node, &index) != 0)
        return -1;
    if (parent >= 0) {
        int sibling = k->nodes[parent].first_child;
        if (sibling < 0) {
            k->nodes[parent].first_child = (int)index;
        } else {
            while (k->nodes[sibling].next_sibling >= 0)
                sibling = k->nodes[sibling].next_sibling;
            k->nodes[sibling].next_sibling = (int)index;
        }
    }
    memset(&g.roles[index], 0, sizeof g.roles[index]);
    g.roles[index].specimen = -1;
    if (out_index != NULL)
        *out_index = index;
    return 0;
}

/* The kernel publishes focus as a 1-based slot so that 0 means "no focus";
 * every consumer here wants a node index or -1. */
int focused_node(void)
{
    size_t focus = rmgui_focus_node(&g.kernel);
    return focus == 0 ? -1 : (int)focus - 1;
}

const char *text_slot(int *slot, const char *fmt, ...)
{
    va_list args;
    if (g.text_count >= MAX_TEXT_SLOTS) {
        if (slot != NULL)
            *slot = -1;
        return "";
    }
    va_start(args, fmt);
    (void)vsnprintf(g.text[g.text_count], sizeof g.text[0], fmt, args);
    va_end(args);
    if (slot != NULL)
        *slot = g.text_count;
    return g.text[g.text_count++];
}

/*
 * Prose: bounded by the kernel, never by this file. A paragraph wraps at the
 * width it was given and rmgui_paint_paragraph paints the lines the
 * kernel measured, so the two agree by construction. `max_w` bounds the
 * measure where the node must not widen its own column.
 */
int add_paragraph(int parent, const char *text, int slot, int dim,
                  int max_w, int flex)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_LABEL, 64u + (unsigned)g.text_count),
                              RMGUI_LAYOUT_NODE_KIND_TEXT);
    size_t index = 0;
    node.text = text;
    node.font_px = SHEET_FONT_PX;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    /* Intrinsic on the main axis and stretched on the cross axis: a heading
     * wraps to as many lines as it needs and NEVER absorbs the leftover
     * height that belongs to the page's body (flex on a VBOX child grows the
     * wrong axis). `min_w = 0` lets the wrap actually happen at 720 px. */
    node.min_w = 0;
    /* In a ROW the prose takes the leftover width and wraps into it; in a
     * COLUMN it is intrinsic (a flexed VBOX child would eat the body's
     * height). The caller knows which axis it is on. */
    node.flex = (unsigned)(flex > 0 ? flex : 0);
    if (max_w > 0) {
        node.max_bound = RMGUI_LAYOUT_BOUND_W;
        node.max_w = max_w;
    }
    if (node_append(&node, parent, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_TEXT;
    g.roles[index].slot = slot;
    g.roles[index].dim = dim;
    return 0;
}

/*
 * A single-line readout that must never truncate: intrinsic width, so the
 * column is as wide as its widest name. The ELLIPSIS policy is what
 * makes the kernel publish a truncation verdict at all, which is what the
 * gate asserts is 0 on every row of every group at every sheet size.
 */
int add_label(int parent, const char *text, int slot, int dim,
              int height, size_t *out_index)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_LABEL, 256u + (unsigned)g.text_count +
                                                     16u * (unsigned)parent),
                              RMGUI_LAYOUT_NODE_KIND_TEXT);
    size_t index = 0;
    node.text = text;
    node.font_px = SHEET_FONT_PX;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_ELLIPSIS;
    node.align_v = RMGUI_LAYOUT_ALIGN_CENTER;
    node.preferred_h = height;
    if (node_append(&node, parent, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_TEXT;
    g.roles[index].slot = slot;
    g.roles[index].dim = dim;
    if (out_index != NULL)
        *out_index = index;
    return 0;
}

const char *exposure_name(rmgui_exposure_t exposure)
{
    switch (exposure) {
    case RMGUI_EXPOSURE_PUBLIC:
        return "public";
    case RMGUI_EXPOSURE_HOST_ONLY:
        return "host-only";
    case RMGUI_EXPOSURE_KERNEL_ONLY:
    default:
        return "kernel-only";
    }
}

/*
 * A declaration is rgba, so the pixel a translucent declared colour produces
 * is its own composite over this surface's backdrop. The composite is produced
 * by the library's own primitive on a 1x1 surface rather than by restating
 * draw.c's blend arithmetic here (the idiom the conformance fixture
 * uses, tests/conformance/fixture.c).
 */
rmgui_color_t composite_color(rmgui_color_t under,
                                 rmgui_color_t top)
{
    rmgui_color_t out;
    rmgui_fb_clear(&g.probe, under.r, under.g, under.b, under.a);
    rmgui_draw_fill_rect(&g.probe, 0, 0, 1, 1, top.r, top.g, top.b, top.a);
    out.r = g.probe.pixels[0];
    out.g = g.probe.pixels[1];
    out.b = g.probe.pixels[2];
    out.a = g.probe.pixels[3];
    return out;
}

uint32_t composite(rmgui_color_t under, rmgui_color_t top)
{
    rmgui_color_t out = composite_color(under, top);
    return ((uint32_t)out.r << 16) | ((uint32_t)out.g << 8) | (uint32_t)out.b;
}

rmgui_color_t backdrop(const rmgui_style_snapshot_t *style)
{
    rmgui_color_t color = style->colors.surface;
    color.a = 255;
    return color;
}

uint32_t packed(rmgui_color_t color)
{
    return ((uint32_t)color.r << 16) | ((uint32_t)color.g << 8) |
           (uint32_t)color.b;
}

rmgui_rect_t inset(rmgui_rect_t r, int by)
{
    r.x += by;
    r.y += by;
    r.w -= 2 * by;
    r.h -= 2 * by;
    return r;
}

/* Half-open intersection, the same convention rmgui_rect_t uses everywhere. */
rmgui_rect_t intersect(rmgui_rect_t a, rmgui_rect_t b)
{
    int x0 = a.x > b.x ? a.x : b.x;
    int y0 = a.y > b.y ? a.y : b.y;
    int x1 = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
    rmgui_rect_t out;
    out.x = x0;
    out.y = y0;
    out.w = x1 > x0 ? x1 - x0 : 0;
    out.h = y1 > y0 ? y1 - y0 : 0;
    return out;
}

int rect_inside(rmgui_rect_t inner, rmgui_rect_t outer)
{
    rmgui_rect_t both = intersect(inner, outer);
    return both.x == inner.x && both.y == inner.y && both.w == inner.w &&
           both.h == inner.h;
}

int rect_contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

rmgui_rect_t top_half(rmgui_rect_t r)
{
    r.h /= 2;
    return r;
}

rmgui_rect_t bottom_half(rmgui_rect_t r)
{
    r.y += r.h / 2;
    r.h -= r.h / 2;
    return r;
}

const char *page_label_of(int page)
{
    if (page < 0 || page >= RMGUI_SHOWCASE_PAGE_COUNT)
        return "";
    return PAGES[page].name;
}

int page_is_kernel(int page)
{
    return page >= 0 && page < RMGUI_SHOWCASE_PAGE_COUNT && PAGES[page].kernel;
}

rmgui_style_class_t page_class(int page)
{
    return PAGES[page].classes[0];
}

int playground_active(void)
{
    return g.page >= 0 && g.page < RMGUI_SHOWCASE_PAGE_COUNT &&
           !PAGES[g.page].kernel;
}

int group_count_of(int page)
{
    if (page < 0 || page >= RMGUI_SHOWCASE_PAGE_COUNT || PAGES[page].kernel)
        return 0;
    return 1 + (int)PAGES[page].class_count;
}

/* ----------------------------------------------------- the emitted values */

/*
 * What the live elements emit, newest first. The vocabulary is
 * the authored surface's — activate, change, submit, context — so a consuming
 * program reading this page sees the events it would receive.
 */
void emit_value(const char *event, const char *fmt, ...)
{
    va_list args;
    int i;
    int last = (int)(sizeof g.emissions / sizeof g.emissions[0]) - 1;
    for (i = last; i > 0; --i)
        g.emissions[i] = g.emissions[i - 1];
    (void)snprintf(g.emissions[0].event, sizeof g.emissions[0].event, "%s",
                   event);
    va_start(args, fmt);
    (void)vsnprintf(g.emissions[0].value, sizeof g.emissions[0].value, fmt,
                    args);
    va_end(args);
    if (g.emission_count <= last)
        ++g.emission_count;
}

/* -------------------------------------------------------------- lifecycle */

static int clamp_size(int value, int min, int max, int fallback)
{
    if (value <= 0)
        return fallback;
    if (value < min)
        return min;
    return value > max ? max : value;
}

static int install_tabs(void)
{
    rmgui_tab_item_t items[RMGUI_SHOWCASE_PAGE_COUNT];
    rmgui_tab_item_t panels[PANEL_TABS];
    int page;
    int i;
    for (page = 0; page < RMGUI_SHOWCASE_PAGE_COUNT; ++page) {
        memset(&items[page], 0, sizeof items[page]);
        items[page].tab_id = node_id(TAG_TAB, (unsigned)page);
        items[page].panel_id = node_id(TAG_PANEL, (unsigned)page);
    }
    if (rmgui_tab_init(&g.tabs, items, RMGUI_SHOWCASE_PAGE_COUNT, 0) !=
        0)
        return -1;
    /* The TAB page's own strip is a second content-tabs group: three tabs
     * over one panel. */
    for (i = 0; i < PANEL_TABS; ++i) {
        memset(&panels[i], 0, sizeof panels[i]);
        panels[i].tab_id = node_id(TAG_CELL, 64u + (unsigned)i);
        panels[i].panel_id = node_id(TAG_PANEL, 64u + (unsigned)i);
    }
    return rmgui_tab_init(&g.panel_tabs, panels, PANEL_TABS, 0);
}

/*
 * Read the whole of RMGUI_SHOWCASE_FONT_PATH into a fresh allocation. Returns
 * the buffer and sets *length, or returns NULL with the diagnostic naming the
 * path and the step that failed.
 */
static unsigned char *read_font(size_t *length)
{
    FILE *in = fopen(RMGUI_SHOWCASE_FONT_PATH, "rb");
    unsigned char *data = NULL;
    long end = -1;

    if (in == NULL) {
        note_diagnostic("cannot open " RMGUI_SHOWCASE_FONT_PATH);
        return NULL;
    }
    if (fseek(in, 0, SEEK_END) == 0)
        end = ftell(in);
    if (end <= 0 || fseek(in, 0, SEEK_SET) != 0) {
        (void)fclose(in);
        note_diagnostic("cannot size " RMGUI_SHOWCASE_FONT_PATH);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)end);
    if (data == NULL || fread(data, 1, (size_t)end, in) != (size_t)end) {
        (void)fclose(in);
        free(data);
        note_diagnostic("cannot read " RMGUI_SHOWCASE_FONT_PATH);
        return NULL;
    }
    (void)fclose(in);
    *length = (size_t)end;
    return data;
}

/*
 * The face at RMGUI_SHOWCASE_FONT_PATH, read once into process-lifetime
 * memory and installed with rmgui_font_init, which borrows the bytes and accepts
 * the same buffer again as an idempotent re-initialization. The file is the
 * repository's own trusted font, which rmgui_font_init's contract requires;
 * nothing else is tried. Returns 0 when the font service is ready; -1 with
 * the diagnostic set otherwise.
 */
static int load_font(void)
{
    static unsigned char *bytes;
    static size_t length;

    if (bytes == NULL && (bytes = read_font(&length)) == NULL)
        return -1;
    if (!rmgui_font_init(bytes, length)) {
        note_diagnostic("rmgui_font_init refused " RMGUI_SHOWCASE_FONT_PATH);
        return -1;
    }
    return 0;
}

int rmgui_showcase_init(int width, int height)
{
    rmgui_package_manifest_t manifest;
    int w = clamp_size(width, SHEET_MIN_W, SHEET_MAX_W, SHEET_DEFAULT_W);
    int h = clamp_size(height, SHEET_MIN_H, SHEET_MAX_H, SHEET_DEFAULT_H);

    if (g.ready)
        rmgui_showcase_shutdown();
    memset(&g, 0, sizeof g);
    /* The font service takes caller-supplied bytes: this host reads its one
     * face (a real file natively, the embedded filesystem under wasm) before
     * any layout or paint. */
    if (load_font() != 0)
        return -1;
    if (rmgui_fb_alloc(&g.fb, w, h) != 0 || rmgui_fb_alloc(&g.probe, 1, 1) != 0 ||
        rmgui_fb_alloc(&g.pattern, IMAGE_W, IMAGE_H) != 0)
        return -1;
    paint_pattern();
    rmgui_layout_init(&g.kernel);
    rmgui_layout_set_text_measure(&g.kernel, rmgui_font_measure_layout, NULL);
    rmgui_layout_set_text_prefix_measure(&g.kernel, rmgui_font_measure_prefix);
    memset(&manifest, 0, sizeof manifest);
    manifest.package_id = "rmgui.showcase";
    manifest.version = "1.0.0";
    manifest.api_major = 1;
    if (rmgui_package_load(&g.kernel, &manifest, &g.slot) != 0)
        return -1;
    if (install_tabs() != 0)
        return -1;
    g.page = 0;
    g.group = 1; /* the live page's own template, not the shared tokens */
    g.field_page = 0;
    g.hover_node = -1;
    g.press_node = -1;
    g.live_specimen = -1;
    g.value_row = -1;
    g.live_value = SLIDER_MAX / 2;
    /* The first frame measures the real budget; this is where it starts. */
    g.rows_per_page = RMGUI_SHOWCASE_MAX_VARIABLES;
    g.structure_dirty = 1;
    g.ready = 1;
    /* The live field's buffer is host storage the entry authority adopts:
     * the page never writes those bytes itself. */
    (void)snprintf(g.field_text, sizeof g.field_text, "%s", "type here");
    rmgui_field_bind(&g.field_entry, g.field_text, sizeof g.field_text - 1u);
    /* The declaration the page loaded with, which is what RESET restores.
     * Copied by value: the installed snapshot itself is replaced by every
     * edit, so a pointer would follow the edits instead of outliving them. */
    {
        const rmgui_style_snapshot_t *installed = rmgui_style_current();
        if (installed == NULL)
            return -1;
        g.baseline = *installed;
    }
    return rmgui_showcase_frame();
}

void rmgui_showcase_shutdown(void)
{
    rmgui_fb_free(&g.fb);
    rmgui_fb_free(&g.probe);
    rmgui_fb_free(&g.pattern);
    memset(&g, 0, sizeof g);
}

/*
 * The host hands over the size it actually has,
 * and the page re-arranges at it. Nothing is cached across the change — the
 * tree is rebuilt so every intrinsic measurement is taken again at the new
 * width, which is what makes the layout reactive rather than scaled.
 */
int rmgui_showcase_resize(int width, int height)
{
    int w = clamp_size(width, SHEET_MIN_W, SHEET_MAX_W, SHEET_DEFAULT_W);
    int h = clamp_size(height, SHEET_MIN_H, SHEET_MAX_H, SHEET_DEFAULT_H);

    if (!g.ready)
        return -1;
    if (w == g.fb.width && h == g.fb.height)
        return 0;
    rmgui_fb_free(&g.fb);
    if (rmgui_fb_alloc(&g.fb, w, h) != 0)
        return -1;
    g.structure_dirty = 1;
    return rmgui_showcase_frame();
}

/* Focus is retained across a rebuild by node id: build_page recorded the id,
 * and the arranged tree is where the index for it exists. */
static void restore_focus(void)
{
    size_t i;
    if (g.focus_id == 0 || rmgui_focus_node(&g.kernel) != 0)
        return;
    for (i = 0; i < g.kernel.node_count; ++i) {
        if (g.kernel.nodes[i].id != g.focus_id)
            continue;
        (void)rmgui_focus_set(&g.kernel, i);
        return;
    }
}

int rmgui_showcase_frame(void)
{
    /* Re-read every frame: an in-page rmgui_style_install() (an edit, a reset,
     * an import) lands here, at a frame boundary, and every cell below
     * re-resolves from the new generation. */
    const rmgui_style_snapshot_t *style = rmgui_style_current();

    if (!g.ready || style == NULL)
        return -1;
    g.rebuilt = 0;
    if (g.structure_dirty && build_page() != 0)
        return -1;
    if (rmgui_layout_arrange(&g.kernel, g.root, 0, 0, g.fb.width, g.fb.height) != 0)
        return -1;
    /*
     * Page the field list to what the arranged column can hold, in both
     * directions: a shorter sheet gives rows back, a taller one takes them
     * again. The measurement is a function of the sheet and the group alone
     * (the paging line's height is reserved at its longest spelling), so one
     * re-arrange is the fixed point and the guard is a belt.
     */
    {
        int guard;
        for (guard = 0; guard < 4; ++guard) {
            int fits = inspector_rows_that_fit();
            if (fits > RMGUI_SHOWCASE_MAX_VARIABLES)
                fits = RMGUI_SHOWCASE_MAX_VARIABLES;
            if (fits < 1)
                fits = 1;
            if (fits == rows_per_page())
                break;
            g.rows_per_page = fits;
            g.structure_dirty = 1;
            if (build_page() != 0)
                return -1;
            if (rmgui_layout_arrange(&g.kernel, g.root, 0, 0, g.fb.width,
                           g.fb.height) != 0)
                return -1;
        }
    }
    {
        const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
        g.node_count = snapshot != NULL ? (int)snapshot->node_count : 0;
    }
    if (g.rebuilt) {
        /*
         * A rebuilt tree has new indices, so pointer ownership is recovered
         * from the retained pointer position rather than dropped: opening a
         * popup must not make the element under the cursor forget it is
         * hovered (or pressed).
         */
        restore_focus();
        g.hover_node = g.pointer_inside
                           ? interactive_at(g.pointer_x, g.pointer_y) : -1;
        g.press_node = g.pointer_down ? g.hover_node : -1;
    }
    ++g.caret_frame;
    refresh_specimens(style);
    refresh_variables(style);
    refresh_variable_geometry();
    refresh_bands();
    if (collect_hotspots() != 0)
        return -1;
    paint(style);
    return 0;
}
