/*
 * rmgui_showcase.c — one LIVE element of every RMGui class, painted by the
 * library's own painters from a SET of style states the pointer and the
 * keyboard own, the layout vocabulary the kernel arranges, and an exhibit of
 * every other part of the public surface.
 *
 * Structure:
 *   - the page list is a TABLE: a class page hosts the classes whose
 *     behaviour is coupled (DROPDOWN hosts LIST_ROW, because a dropdown
 *     option IS a list row), then the kernel's layout vocabulary, then the
 *     exhibit pages. Every class appears on exactly one page, which the gate
 *     asserts from the receipt;
 *   - a class page is one live element, a label showing the SET of states it
 *     is currently in, a DISABLED toggle, the values the element emits, and
 *     the per-class extras that make the class testable (the dropdown's
 *     popup and a list, the radio group, the tab strip over its panel);
 *   - every cell carries an exposure verdict (public / host-only /
 *     kernel-only). The page labels the vocabulary; it never exposes it;
 *   - the style inspector lives in a floating Settings window above the
 *     page, opened from the top bar.
 *
 * State selection is the HOST's job, exactly as the element headers say: the painters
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
 * declaration, input applied so far, showcase clock), which is what makes the
 * native/wasm parity comparison byte-exact. The clock moves only through
 * rmgui_showcase_advance, whose steps the host supplies; the caret blinks on
 * it.
 *
 * This unit holds the page table, the state record, the tree utilities and
 * the lifecycle; rmgui_showcase_internal.h names the units beside it.
 */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_topics.h"

#define PARAGRAPH_LINES 32768u
static rmgui_text_line_t paragraph_lines[2][PARAGRAPH_LINES];
static size_t paragraph_line_count;
static rmgui_font_metrics_t layout_metrics;

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const class_row_t CLASSES[RMGUI_STYLE_CLASS_COUNT] = {
    {RMGUI_STYLE_CLASS_BUTTON, "BUTTON", "button", RMGUI_EXPOSURE_PUBLIC, 1, ""},
    {RMGUI_STYLE_CLASS_DROPDOWN, "DROPDOWN", "", RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_SLIDER, "SLIDER", "slider", RMGUI_EXPOSURE_PUBLIC, 1, ""},
    {RMGUI_STYLE_CLASS_CHOICE, "CHOICE", "radio", RMGUI_EXPOSURE_PUBLIC, 1, ""},
    {RMGUI_STYLE_CLASS_LIST_ROW, "LIST_ROW", "", RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_TEXT_FIELD, "TEXT_FIELD", "", RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_TAB, "TAB", "", RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_WINDOW, "WINDOW", "",
     RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "CONTEXT_MENU", "",
     RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_CHART, "CHART", "", RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_PROGRESS, "PROGRESS", "",
     RMGUI_EXPOSURE_HOST_ONLY, 1, ""},
    {RMGUI_STYLE_CLASS_SCROLLBAR, "SCROLLBAR", "",
     RMGUI_EXPOSURE_HOST_ONLY, 1, ""}
};

/* The kernel page's body and its pointer-probe painter are
 * rmgui_showcase_kernel.c's; the page frame paints and routes its specimens
 * like a class page's. */
const page_hooks_t KERNEL_PAGE = {add_kernel_body, kernel_paint, NULL, NULL, NULL,
                                  NULL, NULL, NULL};

const page_row_t PAGES[] = {
    {"BUTTON", 1, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_CLASS, BANK_ELEMENTS, &BUTTON_PAGE},
    {"DROPDOWN", 2, {RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_CLASS_LIST_ROW}, 0,
     PAGE_KIND_CLASS, BANK_ELEMENTS, &CLASS_PAGE},
    {"SLIDER", 1, {RMGUI_STYLE_CLASS_SLIDER, RMGUI_STYLE_CLASS_SLIDER}, 0,
     PAGE_KIND_CLASS, BANK_ELEMENTS, &CLASS_PAGE},
    {"CHOICE", 1, {RMGUI_STYLE_CLASS_CHOICE, RMGUI_STYLE_CLASS_CHOICE}, 0,
     PAGE_KIND_CLASS, BANK_ELEMENTS, &CLASS_PAGE},
    {"TEXT_FIELD", 1, {RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_CLASS_TEXT_FIELD}, 0,
     PAGE_KIND_CLASS, BANK_ELEMENTS, &CLASS_PAGE},
    {"TAB", 1, {RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_CLASS_TAB}, 0,
     PAGE_KIND_CLASS, BANK_ELEMENTS, &CLASS_PAGE},
    {"WINDOW", 1,
     {RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_CLASS_WINDOW}, 0,
     PAGE_KIND_CLASS, BANK_ELEMENTS, &CLASS_PAGE},
    {"CONTEXT_MENU", 1,
     {RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_CLASS_CONTEXT_MENU}, 0,
     PAGE_KIND_CLASS, BANK_ELEMENTS, &CLASS_PAGE},
    {"CHARTS", 1, {RMGUI_STYLE_CLASS_CHART, RMGUI_STYLE_CLASS_CHART}, 0,
     PAGE_KIND_EXHIBIT, BANK_ELEMENTS, &CHARTS_PAGE},
    {"DOCKING", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_ELEMENTS, &DOCKING_PAGE},
    {"IMAGES", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_ELEMENTS, &IMAGES_PAGE},
    {"SCROLL", 1, {RMGUI_STYLE_CLASS_SCROLLBAR, RMGUI_STYLE_CLASS_SCROLLBAR}, 0,
     PAGE_KIND_EXHIBIT, BANK_ELEMENTS, &SCROLL_PAGE},
    {"OVERLAY", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_ELEMENTS, &OVERLAY_PAGE},
    {"PROGRESS", 1, {RMGUI_STYLE_CLASS_PROGRESS, RMGUI_STYLE_CLASS_PROGRESS}, 0,
     PAGE_KIND_EXHIBIT, BANK_ELEMENTS, &PROGRESS_PAGE},
    {"SKINS", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_ELEMENTS, &SKINS_PAGE},
    {"KERNEL", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 1,
     PAGE_KIND_KERNEL, BANK_LIBRARY, &KERNEL_PAGE},
    {"DRAW", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &DRAW_PAGE},
    {"TEXT", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &TEXT_PAGE},
    {"LAYOUT", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &LAYOUT_PAGE},
    {"MOTION", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &MOTION_PAGE},
    {"EFFECTS", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &EFFECTS_PAGE},
    {"BACKDROPS", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &BACKDROPS_PAGE},
    {"ABOUT", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &ABOUT_PAGE},
    {"Desktop Environment", 1, {RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_CLASS_WINDOW}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &TASKBAR_PAGE},
    {"INPUT", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &INPUT_PAGE},
    {"Image formats", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &IMAGE_FORMATS_PAGE},
    {"Layout storage / damage", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &LAYOUT_STORAGE_PAGE},
    {"Style config", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &STYLE_CONFIG_PAGE},
    {"Accessibility", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &A11Y_PAGE},
    {"Motion tracks", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &TRACKS_PAGE},
    {"Widgets", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &WIDGETS_PAGE},
    {"SHAPING", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &SHAPING_PAGE},
    {"Models", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &MODELS_PAGE},
    {"Controls", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &CONTROLS_PAGE},
    {"Authored examples", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &EXAMPLES_PAGE},
    {"Recipes", 0, {RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_CLASS_BUTTON}, 0,
     PAGE_KIND_EXHIBIT, BANK_LIBRARY, &RECIPES_PAGE}
};
/* The header's page count IS this table's length. */
typedef char rmgui_page_table_matches_header[
    (sizeof PAGES / sizeof PAGES[0]) == (size_t)RMGUI_SHOWCASE_PAGE_COUNT
        ? 1 : -1];

/* The page's state record; its type is in rmgui_showcase_internal.h. */
struct showcase_state g;
static RMGUI_LAYOUT_STORAGE(layout_storage, RMGUI_SHOWCASE_NODE_CAPACITY,
    SHOWCASE_GRID_CAPACITY, SHOWCASE_SCROLL_CAPACITY, SHOWCASE_OVERLAY_CAPACITY,
    32768, 65536, 128);
static rmgui_a11y_record_t a11y_records[2][RMGUI_SHOWCASE_NODE_CAPACITY];

/* ------------------------------------------------------------- utilities */

uint64_t node_id(unsigned tag, unsigned index)
{
    return ((uint64_t)0x524d47u << 40) | ((uint64_t)tag << 20) |
           (uint64_t)index;
}

void node_init(rmgui_layout_node_t *node, uint64_t id, rmgui_layout_node_kind_t kind)
{
    memset(node, 0, sizeof *node);
    node->id = id;
    node->kind = kind;
}

rmgui_layout_node_t node_new(uint64_t id, rmgui_layout_node_kind_t kind)
{
    rmgui_layout_node_t node;
    node_init(&node, id, kind);
    return node;
}

/* Append `node` as the last child of `parent` (-1 for the root). */
int node_append(const rmgui_layout_node_t *node, int parent, size_t *out_index)
{
    size_t index = 0;
    rmgui_layout_node_t retained = *node;
    if (g.kernel.node_count == 0)
        paragraph_line_count = 0;
    if (node->text && node->overflow == RMGUI_LAYOUT_OVERFLOW_WRAP &&
        (node->kind == RMGUI_LAYOUT_NODE_KIND_TEXT ||
         node->kind == RMGUI_LAYOUT_NODE_KIND_BUTTON ||
         node->kind == RMGUI_LAYOUT_NODE_KIND_SELECTABLE)) {
        size_t capacity = strlen(node->text) + 1;
        if (capacity > PARAGRAPH_LINES - paragraph_line_count)
            return -1;
        retained.text_lines[0] = paragraph_lines[0] + paragraph_line_count;
        retained.text_lines[1] = paragraph_lines[1] + paragraph_line_count;
        retained.text_line_capacity = capacity;
        paragraph_line_count += capacity;
        node = &retained;
    }
    if ((parent < 0 ? rmgui_layout_add_root(&g.kernel, node, &index)
                    : rmgui_layout_add_child(&g.kernel, (size_t)parent, node,
                                             &index)) != 0)
        return -1;
    memset(&g.roles[index], 0, sizeof g.roles[index]);
    g.roles[index].specimen = -1;
    if (out_index != NULL)
        *out_index = index;
    return 0;
}

int exhibit_node(const rmgui_layout_node_t *node, int parent, int cell,
                 size_t *out_index)
{
    size_t index = 0;
    if (node_append(node, parent, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_EXHIBIT;
    g.roles[index].cell = cell;
    if (out_index != NULL)
        *out_index = index;
    return 0;
}

/* Node `index`'s current declaration; all-zero for an index the kernel does
 * not hold. */
rmgui_layout_node_t node_declared(size_t index)
{
    rmgui_layout_node_t node;
    if (rmgui_layout_node_get(&g.kernel, index, &node) != 0)
        memset(&node, 0, sizeof node);
    return node;
}

int focused_node(void)
{
    size_t index = 0;
    return rmgui_focus_node(&g.kernel, &index) == 0 ? (int)index : -1;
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

/* Text node ids are node_id(TAG_LABEL, TEXT_ID_BASE + g.text_serial);
 * TAG_LABEL indices below it are fixed ids. */
#define TEXT_ID_BASE 64u

/*
 * Prose: bounded by the kernel, never by this file. A paragraph wraps at the
 * width it was given and rmgui_paint_paragraph paints the lines the
 * kernel measured, so the two agree by construction. `max_w` bounds the
 * measure where the node must not widen its own column.
 */
int add_paragraph(int parent, const char *text, int slot, int dim,
                  int max_w, int flex)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_LABEL, TEXT_ID_BASE + g.text_serial++),
                              RMGUI_LAYOUT_NODE_KIND_TEXT);
    size_t index = 0;
    node.text = text;
    node.font_px = body_px();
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
    rmgui_layout_node_t node = node_new(node_id(TAG_LABEL, TEXT_ID_BASE + g.text_serial++),
                              RMGUI_LAYOUT_NODE_KIND_TEXT);
    size_t index = 0;
    node.text = text;
    node.font_px = body_px();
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
 * is its own composite over this surface's backdrop, derived by the
 * library's own blend rather than restated here.
 */
uint32_t composite(rmgui_color_t under, rmgui_color_t top)
{
    return packed(rmgui_draw_blend(under, top));
}

rmgui_color_t backdrop(const rmgui_style_snapshot_t *style)
{
    rmgui_color_t color = style->colors.background;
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

int rect_inside(rmgui_rect_t inner, rmgui_rect_t outer)
{
    rmgui_rect_t both = rmgui_rect_intersect(inner, outer);
    return both.x == inner.x && both.y == inner.y && both.w == inner.w &&
           both.h == inner.h;
}

int rect_contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

int rescale_px(int device, int from_percent, int to_percent)
{
    int64_t magnitude = (device < 0 ? -(int64_t)device : (int64_t)device) * to_percent;
    int64_t rescaled = (magnitude + from_percent / 2) / from_percent;
    if (rescaled > INT_MAX)
        rescaled = INT_MAX;
    return device < 0 ? -(int)rescaled : (int)rescaled;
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

int page_is_class(int page)
{
    return page >= 0 && page < RMGUI_SHOWCASE_PAGE_COUNT &&
           PAGES[page].kind == PAGE_KIND_CLASS;
}

rmgui_style_class_t page_class(int page)
{
    return PAGES[page].classes[0];
}

static const struct {
    int first, count;
    const char *label;
} BANKS[BANK_COUNT] = {
    {0, BANK_ELEMENTS_PAGE_COUNT, "ELEMENTS"},
    {BANK_ELEMENTS_PAGE_COUNT,
     RMGUI_SHOWCASE_PAGE_COUNT - BANK_ELEMENTS_PAGE_COUNT, "LIBRARY"}
};

bank_t bank_of(int page)
{
    return PAGES[page].bank;
}

int bank_first(bank_t bank)
{
    return (unsigned)bank < BANK_COUNT ? BANKS[bank].first : 0;
}

int bank_size(bank_t bank)
{
    return (unsigned)bank < BANK_COUNT ? BANKS[bank].count : 0;
}

const char *bank_label(bank_t bank)
{
    return (unsigned)bank < BANK_COUNT ? BANKS[bank].label : "";
}

/* The inspector edits while the Settings window shows it, on every page. */
int playground_active(void)
{
    return settings_is_open();
}

/* The shared tokens, the templates of the classes a class page hosts, and
 * INTERFACE. */
int group_count_of(int page)
{
    if (page < 0 || page >= RMGUI_SHOWCASE_PAGE_COUNT)
        return 0;
    return interface_group(page) + 1;
}

const rmgui_style_snapshot_t *showcase_scroll_style(const rmgui_style_snapshot_t *style)
{
    const char *skin = rmgui_showcase_skin_name(g.skin);
    if (style == &g.scroll_styles[0])
        style = NULL;
    else if (style == &g.scroll_styles[1])
        style = &g.style;
    if (skin == NULL || strcmp(skin, "lion") != 0 ||
        (style != NULL && style != &g.style && style != rmgui_style_builtin()))
        return style != NULL ? style : rmgui_style_builtin();
    if (g.scroll_style_generation != g.style_generation) {
        size_t i;
        g.scroll_styles[0] = *rmgui_style_builtin();
        g.scroll_styles[1] = g.style;
        for (i = 0; i < 2; ++i) {
            g.scroll_styles[i].scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_END;
            g.scroll_styles[i].scrollbar.track_action = RMGUI_SCROLL_TRACK_JUMP;
        }
        g.scroll_style_generation = g.style_generation;
    }
    return &g.scroll_styles[style == &g.style];
}

/* The record of `class_id` in `states`, from the host's declaration at the
 * sheet's one font size and scale. While a skin binding is published
 * (assets_bind) the record carries it, and the element painters consult it;
 * otherwise it is plain resolution. */
int resolve(rmgui_style_class_t class_id, rmgui_style_states_t states,
            rmgui_style_resolved_t *out)
{
    int result;
    const rmgui_style_snapshot_t *style = class_id == RMGUI_STYLE_CLASS_SCROLLBAR ?
        showcase_scroll_style(&g.style) : &g.style;
    if (g.assets.bound)
        result = SHOW(rmgui_style_resolve_with_skins)(
            style, &g.assets.binding, class_id, states, SHEET_FONT_PX,
            g.scale_percent, out);
    else
        result = SHOW(rmgui_style_resolve)(style, class_id, states, SHEET_FONT_PX,
                                          g.scale_percent, out);
    if (result == 0 && g.skin != 0) {
        if (class_id == RMGUI_STYLE_CLASS_WINDOW)
            showcase_window_style(out);
        if (class_id == RMGUI_STYLE_CLASS_TAB && showcase_tabs_segmented(out)) {
            out->gap = 0;
            out->min_height = dpx(18);
        }
        out->text_disabled = g.style.colors.text_muted;
        if (class_id == RMGUI_STYLE_CLASS_TAB && (states & RMGUI_STYLE_STATE_SELECTED))
            out->text = g.style.colors.accent;
        if (states & RMGUI_STYLE_STATE_DISABLED) {
            out->text = out->text_disabled;
            out->chevron = out->text_disabled;
            out->mark = out->text_disabled;
        }
    }
    return result;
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

static int scale_valid(int scale_percent)
{
    return scale_percent >= SCALE_MIN_PERCENT && scale_percent <= SCALE_MAX_PERCENT;
}

static const char size_refusal[] = "requested device sheet ";

/* Positive requested device extents above the supported sheet are refused
 * before touching either the framebuffer or the current UI scale. */
static int sheet_size_valid(int width, int height)
{
    char message[RMGUI_SHOWCASE_MESSAGE_CAP];
    if (width <= SHEET_MAX_W && height <= SHEET_MAX_H)
        return 1;
    (void)snprintf(message, sizeof message,
                   "%s%dx%d exceeds maximum %dx%d",
                   size_refusal, width, height, SHEET_MAX_W, SHEET_MAX_H);
    note_diagnostic(message);
    return 0;
}

/* `value` device px as a sheet extent at `scale_percent`: `logical_default`
 * scaled when value <= 0, else clamped to `logical_min` scaled and rounded up.
 * The upper bound is checked by sheet_size_valid before this conversion. */
static int clamp_size(int value, int logical_min, int logical_default,
                      int scale_percent)
{
    int min = (int)(((int64_t)logical_min * scale_percent + 99) / 100);
    if (value <= 0)
        return (int)(((int64_t)logical_default * scale_percent + 50) / 100);
    return value < min ? min : value;
}

static int sheet_w(int width, int scale_percent)
{
    return clamp_size(width, SHEET_MIN_W, SHEET_DEFAULT_W, scale_percent);
}

static int sheet_h(int height, int scale_percent)
{
    return clamp_size(height, SHEET_MIN_H, SHEET_DEFAULT_H, scale_percent);
}

int init_strip(rmgui_tab_t *strip, unsigned tag, unsigned base, size_t count,
               size_t selected)
{
    static rmgui_tab_item_t storage[5][SHOWCASE_TAB_CAPACITY];
    static uint64_t saved[5][SHOWCASE_TAB_CAPACITY];
    static uint8_t disabled[5][SHOWCASE_TAB_CAPACITY];
    size_t slot = strip == &g.bank_tabs ? 1 : strip == &g.group_tabs ? 2 :
                  strip == &g.live_tab ? 3 :
                  strip == &g.tabs || tag == TAG_TAB ?
                  (g.tabs.items == storage[0] ? 4 : 0) : 5;
    rmgui_tab_item_t *items;
    size_t i;
    if (slot == 5 || count > SHOWCASE_TAB_CAPACITY) return -1;
    items = storage[slot];
    memset(disabled[slot], 0, sizeof disabled[slot]);
    for (i = 0; i < count; ++i) {
        items[i].tab_id = node_id(tag, base + (unsigned)i);
        items[i].panel_id = node_id(TAG_PANEL, base + (unsigned)i);
        items[i].first_focus = 0;
    }
    return SHOW(rmgui_tab_init)(strip, items, count, saved[slot],
                                 disabled[slot], SHOWCASE_TAB_CAPACITY, selected);
}

/* The inspector's group strip over the current page's groups. */
int init_group_tabs(void)
{
    int groups = group_count_of(g.page);
    if (groups <= 0)
        return 0;
    return init_strip(&g.group_tabs, TAG_GROUP_TAB, 0, (size_t)groups,
                      g.group >= 0 && g.group < groups ? (size_t)g.group : 0);
}

/*
 * The font table: every font the showcase loads, by kebab name and readable
 * name, with the repository path of each variant it carries. The Makefile's
 * SHOWCASE_FACES links each such file into the program as read-only data
 * (embedded_file_*), which is where the bytes come from on every target. A
 * NULL bold or italic resolves to the regular file. `generic` is the class
 * the font takes at boot; a class no row claims takes row 0.
 */
static const struct {
    const char *name;
    const char *label;
    const char *file[FONT_VARIANT_COUNT];
    font_class_t generic;
} FONTS[] = {
    {"noto-sans", "Noto Sans",
     {"assets/fonts/NotoSans-Regular.ttf", "assets/fonts/NotoSans-Bold.ttf",
      "assets/fonts/NotoSans-Italic.ttf"},
     FONT_CLASS_SANS_SERIF},
    {"noto-serif", "Noto Serif",
     {"assets/fonts/NotoSerif-Regular.ttf", NULL,
      "assets/fonts/NotoSerif-Italic.ttf"},
     FONT_CLASS_SERIF},
    {"noto-sans-mono", "Noto Sans Mono",
     {"assets/fonts/NotoSansMono-Regular.ttf",
      "assets/fonts/NotoSansMono-Bold.ttf", NULL},
     FONT_CLASS_MONO},
};
#define FONT_COUNT (sizeof FONTS / sizeof FONTS[0])

_Static_assert(FONT_COUNT <= CHOICE_OPTIONS_MAX && FONT_COUNT <= UINT8_MAX,
               "the font table outgrows its dropdowns or g.class_font");

static const char *const CLASS_NAMES[FONT_CLASS_COUNT] = {
    [FONT_CLASS_MONO] = "mono",
    [FONT_CLASS_SANS_SERIF] = "sans-serif",
    [FONT_CLASS_SERIF] = "serif",
};

static const char *const VARIANT_NAMES[FONT_VARIANT_COUNT] = {
    [FONT_VARIANT_REGULAR] = "regular",
    [FONT_VARIANT_BOLD] = "bold",
    [FONT_VARIANT_ITALIC] = "italic",
};

size_t font_count(void)
{
    return FONT_COUNT;
}

const char *font_label(size_t font)
{
    return font < FONT_COUNT ? FONTS[font].label : "";
}

const char *rmgui_showcase_font_name(int font)
{
    return font >= 0 && (size_t)font < FONT_COUNT ? FONTS[font].name : NULL;
}

const char *rmgui_showcase_font_class_name(int font_class)
{
    return font_class >= 0 && font_class < FONT_CLASS_COUNT
               ? CLASS_NAMES[font_class]
               : NULL;
}

/* The variant whose file `variant` of `font` loads: itself when the font
 * carries it, regular otherwise. */
static font_variant_t resolved_variant(size_t font, font_variant_t variant)
{
    return FONTS[font].file[variant] != NULL ? variant : FONT_VARIANT_REGULAR;
}

/* The diagnostic "<what> <subject>". */
static void note_font_failure(const char *what, const char *subject)
{
    char message[RMGUI_SHOWCASE_MESSAGE_CAP];
    (void)snprintf(message, sizeof message, "%s %s", what, subject);
    note_diagnostic(message);
}

/* The files tools/bin2c.c linked in (Makefile SHOWCASE_FACES): index i is
 * embedded_file_paths[i], whose embedded_file_lengths[i] bytes are
 * embedded_file_bytes[i], static and never written. */
extern const char *const embedded_file_paths[];
extern const unsigned char *const embedded_file_bytes[];
extern const size_t embedded_file_lengths[];
extern const size_t embedded_file_count;

/* class_font_bytes of font table row `font`, which is in range: the
 * embedded file its variant names, or NULL with the diagnostic naming the
 * path when no file of that path was linked in. */
static const unsigned char *font_bytes(size_t font, font_variant_t variant,
                                       size_t *length)
{
    const char *path = FONTS[font].file[resolved_variant(font, variant)];
    size_t i;

    for (i = 0; i < embedded_file_count; ++i) {
        if (strcmp(embedded_file_paths[i], path) == 0) {
            *length = embedded_file_lengths[i];
            return embedded_file_bytes[i];
        }
    }
    note_font_failure("not embedded:", path);
    return NULL;
}

const unsigned char *class_font_bytes(font_class_t cls, font_variant_t variant,
                                      size_t *length)
{
    return font_bytes(g.class_font[cls], variant, length);
}

/*
 * The regular variant of `font` installed into g.font, which must hold no
 * font; g.font borrows font_bytes. The files are the repository's own trusted
 * fonts, which rmgui_font_init's contract requires. Returns 0 when g.font
 * holds the font; -1 with the diagnostic set and g.font still holding none
 * otherwise.
 */
static int load_font(size_t font)
{
    size_t length = 0;
    const unsigned char *bytes = font_bytes(font, FONT_VARIANT_REGULAR, &length);

    if (bytes == NULL)
        return -1;
    if (rmgui_font_init(&g.font, bytes, length) != 0) {
        note_font_failure("rmgui_font_init refused",
                          FONTS[font].file[FONT_VARIANT_REGULAR]);
        return -1;
    }
    rmgui_font_metrics_init(&layout_metrics, &g.font);
    return 0;
}

/* Each class takes the first font whose generic class it is, else row 0. */
static void assign_generic_fonts(void)
{
    int cls;
    for (cls = 0; cls < FONT_CLASS_COUNT; ++cls) {
        size_t font = 0;
        while (font < FONT_COUNT && FONTS[font].generic != (font_class_t)cls)
            ++font;
        g.class_font[cls] = (uint8_t)(font < FONT_COUNT ? font : 0);
    }
}

/*
 * The font is initialized in place, so every borrower of &g.font (the page
 * kernel's and the probe kernels' text measure, field metrics) stays valid.
 * What they measured with the previous font is retaken: the tree is rebuilt,
 * the specimen window chrome re-arranged, and both field layouts re-wrapped
 * (their metrics compare the font by address, which did not change).
 */
int install_fonts(font_class_t interface,
                  const uint8_t assignment[FONT_CLASS_COUNT])
{
    size_t from = g.class_font[g.interface_class];
    size_t to = assignment[interface];
    size_t length = 0;
    int choice;

    damage_full();
    if (to != from) {
        if (font_bytes(to, FONT_VARIANT_REGULAR, &length) == NULL)
            return -1;
        rmgui_font_fini(&g.font);
        if (load_font(to) != 0) {
            if (load_font(from) != 0)
                g.ready = 0;
            return -1;
        }
        desktop_clients_invalidate();
        g.frame_chrome_valid = 0;
        memset(&g.field_layout, 0, sizeof g.field_layout);
        memset(&g.value_layout, 0, sizeof g.value_layout);
    }
    if (memcmp(g.class_font, assignment, sizeof g.class_font) != 0) {
        memcpy(g.class_font, assignment, sizeof g.class_font);
        ++g.font_generation;
    }
    g.interface_class = interface;
    note_diagnostic("");
    g.structure_dirty = 1;
    for (choice = CHOICE_INTERFACE_FONT; choice <= CHOICE_MONO_FONT; ++choice)
        settings_choice_sync((settings_choice_t)choice);
    return 0;
}

/* The index `name` spells among name_of(0), name_of(1), ... up to its first
 * NULL; -1 with the diagnostic "<what> <name>" when none does. */
static int index_named(const char *name, const char *(*name_of)(int),
                       const char *what)
{
    const char *candidate;
    int i;

    for (i = 0; (candidate = name_of(i)) != NULL; ++i) {
        if (strcmp(name, candidate) == 0)
            return i;
    }
    note_font_failure(what, name);
    return -1;
}

int rmgui_showcase_select_interface_font(const char *font_class)
{
    int cls;

    if (!g.ready || font_class == NULL)
        return -1;
    cls = index_named(font_class, rmgui_showcase_font_class_name,
                      "no such font class");
    if (cls < 0 || install_fonts((font_class_t)cls, g.class_font) != 0)
        return -1;
    return rmgui_showcase_frame();
}

int rmgui_showcase_assign_font(const char *font_class, const char *font)
{
    uint8_t assignment[FONT_CLASS_COUNT];
    int cls;
    int row;

    if (!g.ready || font_class == NULL || font == NULL)
        return -1;
    cls = index_named(font_class, rmgui_showcase_font_class_name,
                      "no such font class");
    if (cls < 0)
        return -1;
    row = index_named(font, rmgui_showcase_font_name, "no such font");
    if (row < 0)
        return -1;
    memcpy(assignment, g.class_font, sizeof assignment);
    assignment[cls] = (uint8_t)row;
    if (install_fonts(g.interface_class, assignment) != 0)
        return -1;
    return rmgui_showcase_frame();
}

const char *rmgui_showcase_font_line(void)
{
    (void)snprintf(g.line, sizeof g.line,
                   "interface=%s sans-serif=%s serif=%s mono=%s",
                   CLASS_NAMES[g.interface_class],
                   FONTS[g.class_font[FONT_CLASS_SANS_SERIF]].name,
                   FONTS[g.class_font[FONT_CLASS_SERIF]].name,
                   FONTS[g.class_font[FONT_CLASS_MONO]].name);
    return g.line;
}

/* Append to g.line, whose first *used bytes are written; stops at its end. */
static void line_append(size_t *used, const char *fmt, ...)
{
    va_list args;
    int wrote;

    if (*used >= sizeof g.line)
        return;
    va_start(args, fmt);
    wrote = vsnprintf(g.line + *used, sizeof g.line - *used, fmt, args);
    va_end(args);
    if (wrote > 0)
        *used += (size_t)wrote;
}

/* What follows the last '/' of `path`. */
static const char *file_name(const char *path)
{
    const char *slash = strrchr(path, '/');
    return slash != NULL ? slash + 1 : path;
}

const char *rmgui_showcase_font_class_line(int font_class)
{
    size_t font;
    size_t used = 0;
    int fallbacks = 0;
    int variant;

    if (font_class < 0 || font_class >= FONT_CLASS_COUNT)
        return NULL;
    font = g.class_font[font_class];
    line_append(&used, "class=%s font=%s", CLASS_NAMES[font_class],
                FONTS[font].name);
    for (variant = 0; variant < FONT_VARIANT_COUNT; ++variant)
        line_append(&used, " %s=%s", VARIANT_NAMES[variant],
                    file_name(FONTS[font].file[resolved_variant(
                        font, (font_variant_t)variant)]));
    line_append(&used, " fallback=");
    for (variant = 0; variant < FONT_VARIANT_COUNT; ++variant) {
        if (FONTS[font].file[variant] == NULL)
            line_append(&used, "%s%s", fallbacks++ > 0 ? "," : "",
                        VARIANT_NAMES[variant]);
    }
    if (fallbacks == 0)
        line_append(&used, "none");
    return g.line;
}

int rmgui_showcase_init(int width, int height, int scale_percent)
{
    int w;
    int h;
    int choice;

    if (!scale_valid(scale_percent) || !sheet_size_valid(width, height))
        return -1;
    w = sheet_w(width, scale_percent);
    h = sheet_h(height, scale_percent);
    if (g.ready)
        rmgui_showcase_shutdown();
    memset(&g, 0, sizeof g);
    anim_reset();
    g.scale_percent = scale_percent;
    exhibit_reset();
    if (assets_reset() != 0)
        return -1;
    /* The font takes caller-supplied bytes: this host installs its interface
     * font (from the embedded files) before any layout or paint. */
    assign_generic_fonts();
    g.interface_class = FONT_CLASS_SANS_SERIF;
    if (load_font(g.class_font[g.interface_class]) != 0)
        return -1;
    if (rmgui_fb_alloc(&g.fb, w, h) != 0 ||
        rmgui_fb_alloc(&g.pattern, IMAGE_W, IMAGE_H) != 0)
        return -1;
    g.fb_capacity = (size_t)w * (size_t)h * RMGUI_FB_BYTES_PER_PIXEL;
    paint_pattern();
    layout_storage.storage.a11y_records[0] = a11y_records[0];
    layout_storage.storage.a11y_records[1] = a11y_records[1];
    if (rmgui_layout_init(&g.kernel, &layout_storage.storage) != 0)
        return -1;
    rmgui_layout_set_text_measure(&g.kernel, rmgui_font_metrics_measure_layout,
                                   &layout_metrics);
    /* The declaration the page boots with, which is also what RESET
     * restores. */
    if (install_preset() != 0)
        return -1;
    g.page = 0;
    showcase_view_reset(g.page);
    g.group = 1; /* the live page's own template, not the shared tokens */
    g.hover_node = -1;
    g.press_node = -1;
    g.live_specimen = -1;
    g.value_row = -1;
    g.slider.value = SLIDER_MAX / 2;
    /* The live field's buffer is host storage the element edits: the page
     * never writes those bytes itself. reset_live_elements binds it. */
    (void)snprintf(g.field_text, sizeof g.field_text, "%s", "type here");
    if (init_strip(&g.bank_tabs, TAG_BANK_TAB, 0, BANK_COUNT, BANK_ELEMENTS) != 0 ||
        init_strip(&g.tabs, TAG_TAB, 0, (size_t)bank_size(BANK_ELEMENTS), 0) != 0)
        return -1;
    reset_live_elements();
    for (choice = 0; choice < CHOICE_COUNT; ++choice)
        settings_choice_reset((settings_choice_t)choice);
    g.structure_dirty = 1;
    g.ready = 1;
    return rmgui_showcase_frame();
}

void rmgui_showcase_shutdown(void)
{
    skins_cache_clear();
    if (g.ready && PAGES[g.page].hooks->leave != NULL)
        PAGES[g.page].hooks->leave();
    desktop_reset();
    shapes_shutdown();
    images_release();
    image_formats_release();
    taskbar_shutdown();
    skins_shutdown();
    rmgui_font_fini(&g.font);
    rmgui_fb_free(&g.fb);
    rmgui_fb_free(&g.pattern);
    rmgui_fb_free(&g.section_tile);
    rmgui_mask_nine_free(&g.section_ground);
    anim_reset();
    memset(&g, 0, sizeof g);
}

/* A scale change re-enters the page; same-scale resizes retain backing
 * capacity and rebuild the tree for the new intrinsic measurements. A
 * refused resize keeps the current sheet.
 */
int rmgui_showcase_resize(int width, int height, int scale_percent)
{
    int w;
    int h;
    int scale_changed;

    if (!g.ready || !scale_valid(scale_percent) ||
        !sheet_size_valid(width, height))
        return -1;
    w = sheet_w(width, scale_percent);
    h = sheet_h(height, scale_percent);
    scale_changed = scale_percent != g.scale_percent;
    if (w == g.fb.width && h == g.fb.height && !scale_changed) {
        if (strncmp(g.diagnostic, size_refusal, sizeof size_refusal - 1) == 0)
            note_diagnostic("");
        return 0;
    }
    {
        size_t bytes = (size_t)w * (size_t)h * RMGUI_FB_BYTES_PER_PIXEL;
        if (bytes > g.fb_capacity) {
            size_t limit = (size_t)SHEET_MAX_W * SHEET_MAX_H * RMGUI_FB_BYTES_PER_PIXEL;
            size_t capacity = g.fb_capacity + g.fb_capacity / 2;
            uint8_t *pixels;
            if (capacity < bytes) capacity = bytes;
            if (capacity > limit) capacity = limit;
            pixels = realloc(g.fb.pixels, capacity);
            if (pixels == NULL) return -1;
            g.fb.pixels = pixels;
            g.fb_capacity = capacity;
        }
        g.fb.width = w;
        g.fb.height = h;
    }
    if (strncmp(g.diagnostic, size_refusal, sizeof size_refusal - 1) == 0)
        note_diagnostic("");
    if (scale_changed) {
        settings_rescale(g.scale_percent, scale_percent);
        g.pointer_x = rescale_px(g.pointer_x, g.scale_percent, scale_percent);
        g.pointer_y = rescale_px(g.pointer_y, g.scale_percent, scale_percent);
        skins_cache_clear();
        if (PAGES[g.page].hooks->leave != NULL)
            PAGES[g.page].hooks->leave();
        g.scale_percent = scale_percent;
        skins_rescale();
        g.frame_chrome_valid = 0;
    }
    settings_clamp(w, h);
    g.structure_dirty = 1;
    damage_full();
    return rmgui_showcase_frame();
}

const char *rmgui_showcase_scale_line(void)
{
    if (!g.ready)
        return "";
    (void)snprintf(g.line, sizeof g.line, "percent=%d logical=%dx%d min=%dx%d",
                   g.scale_percent,
                   (int)((int64_t)g.fb.width * 100 / g.scale_percent),
                   (int)((int64_t)g.fb.height * 100 / g.scale_percent),
                   sheet_w(1, g.scale_percent), sheet_h(1, g.scale_percent));
    return g.line;
}

unsigned rmgui_showcase_import_serial(void)
{
    return g.import_serial;
}

int rmgui_showcase_context_click(int x, int y)
{
    const rmgui_layout_snapshot_t *s = rmgui_layout_snapshot(&g.kernel);
    size_t body = 0;
    size_t i;

    if (!g.ready || s == NULL || PAGES[g.page].hooks->context == NULL ||
        rmgui_layout_find(&g.kernel, node_id(TAG_BODY, 0), &body) != 0 ||
        body >= s->node_count || !rmgui_layout_contains(&s->nodes[body], x, y))
        return 0;
    /* The Settings window is opaque to a right click as to every other. */
    for (i = 0; i < s->paint_count; ++i) {
        size_t index = s->paint_order[i];
        if (g.roles[index].role == ROLE_SETTINGS &&
            rmgui_layout_contains(&s->nodes[index], x, y))
            return 0;
    }
    damage_full();
    return PAGES[g.page].hooks->context(x, y) == 1;
}

int rmgui_showcase_command(int command)
{
    if (!g.ready || command < 0 || command >= RMGUI_SHOWCASE_COMMAND_COUNT ||
        PAGES[g.page].hooks->command == NULL)
        return 0;
    damage_full();
    return PAGES[g.page].hooks->command(command) == 1;
}

void rmgui_showcase_pointer_mods(unsigned mods)
{
    unsigned previous = g.pointer_mods;
    g.pointer_mods = mods & (RMGUI_INPUT_MOD_SHIFT | RMGUI_INPUT_MOD_CTRL);
    if ((previous & RMGUI_INPUT_MOD_CTRL) != 0 &&
        (g.pointer_mods & RMGUI_INPUT_MOD_CTRL) == 0 &&
        docking_pointer_capture())
        rmgui_showcase_pointer_move(g.pointer_x, g.pointer_y);
}

int showcase_copy(const char *text, size_t length)
{
    if (text == NULL || length >= sizeof g.clipboard)
        return -1;
    memcpy(g.clipboard, text, length);
    g.clipboard[length] = '\0';
    g.clipboard_bytes = length;
    ++g.clipboard_serial;
    return 0;
}

const char *rmgui_showcase_clipboard(void)
{
    return g.clipboard;
}

unsigned rmgui_showcase_clipboard_serial(void)
{
    return g.clipboard_serial;
}

const char *rmgui_showcase_clipboard_line(void)
{
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < g.clipboard_bytes; ++i)
        hash = (hash ^ (unsigned char)g.clipboard[i]) * 16777619u;
    (void)snprintf(g.line, sizeof g.line, "serial=%u bytes=%zu fnv=%08x",
                   g.clipboard_serial, g.clipboard_bytes, (unsigned)hash);
    return g.line;
}

/*
 * Focus is retained across a rebuild by node id: build_page recorded the id,
 * and the arranged tree is where the index for it exists. When that node is
 * gone, focus falls back to the node that anchored the popup or modal that
 * held it (the layer closed), then to the Settings button if the window held
 * it (the window was closed or minimized under it), else to the page's first
 * focusable node.
 */
static void restore_focus(void)
{
    size_t index = 0;
    if (g.focus_id == 0 || rmgui_focus_node(&g.kernel, &index) == 0)
        return;
    if (rmgui_layout_find(&g.kernel, g.focus_id, &index) == 0 &&
        SHOW(rmgui_focus_set)(&g.kernel, index) == 0)
        return;
    if (g.focus_invoker != 0 &&
        rmgui_layout_find(&g.kernel, g.focus_invoker, &index) == 0 &&
        SHOW(rmgui_focus_set)(&g.kernel, index) == 0)
        return;
    if (g.focus_in_settings &&
        rmgui_layout_find(&g.kernel, node_id(TAG_SETTINGS_BUTTON, 0), &index) == 0 &&
        SHOW(rmgui_focus_set)(&g.kernel, index) == 0)
        return;
    (void)rmgui_focus_traverse(&g.kernel, g.root, RMGUI_FOCUS_DIRECTION_NEXT,
                               NULL);
}

int rmgui_showcase_frame(void)
{
    rmgui_skin_cache_t *previous;
    if (!g.ready)
        return -1;
    g.rebuilt = 0;
    if (!g.structure_dirty && status_band_stale())
        g.structure_dirty = 1;
    if (g.structure_dirty && build_page() != 0)
        return -1;
    {
        size_t i;
        for (i = 0; i < g.kernel.scroll_count; ++i) {
            rmgui_scroll_t *scroll = rmgui_layout_scroll_state(&g.kernel, (uint32_t)(i + 1));
            if (scroll != NULL)
                scroll->style = showcase_scroll_style(scroll->style);
        }
    }
    if (rmgui_layout_arrange(&g.kernel, g.root,
                             (rmgui_rect_t){0, 0, g.fb.width, g.fb.height}) != 0)
        return -1;
    {
        const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
        g.node_count = snapshot != NULL ? (int)snapshot->node_count : 0;
    }
    if (g.rebuilt) {
        /* A rebuilt tree has new indices: focus is re-found by id, then the
         * elements and the pointer catch up with the new tree. */
        restore_focus();
        input_rebuilt();
    }
    /* Keyboard traversal lands on a row the viewport shows whole; the list
     * then scrolls its neighbours into view, so the next step finds them
     * unclipped. */
    if (settings_reveal_focus() &&
        rmgui_layout_arrange(&g.kernel, g.root,
                             (rmgui_rect_t){0, 0, g.fb.width, g.fb.height}) != 0)
        return -1;
    if (desktop_prepare() != 0)
        return -1;
    ++g.frame_serial;
    refresh_specimens(&g.style);
    refresh_variables(&g.style);
    refresh_variable_geometry();
    refresh_bands();
    if (collect_hotspots() != 0)
        return -1;
    previous = skins_cache_begin();
    paint_frame(&g.style);
    (void)SHOW(rmgui_skin_cache_scope)(previous);
    if (g.frame_damage.w > 0 && g.frame_damage.h > 0)
        taskbar_mesh_frame_end();
    return 0;
}

int rmgui_showcase_damage(int *x, int *y, int *w, int *h)
{
    rmgui_rect_t r = g.presented;

    g.presented = (rmgui_rect_t){0, 0, 0, 0};
    if (!g.ready || r.w <= 0 || r.h <= 0)
        return 0;
    if (x != NULL)
        *x = r.x;
    if (y != NULL)
        *y = r.y;
    if (w != NULL)
        *w = r.w;
    if (h != NULL)
        *h = r.h;
    return 1;
}

int rmgui_showcase_repaint(void)
{
    rmgui_skin_cache_t *previous;
    if (!g.ready)
        return -1;
    previous = skins_cache_begin();
    desktop_clients_uncached(1);
    paint_whole(&g.style);
    desktop_clients_uncached(0);
    (void)SHOW(rmgui_skin_cache_scope)(previous);
    taskbar_mesh_frame_end();
    return 0;
}

/* The earlier of two wakes, 0 standing for "never". */
static unsigned earlier_wake(unsigned a, unsigned b)
{
    if (a == 0)
        return b;
    if (b == 0)
        return a;
    return a < b ? a : b;
}

unsigned rmgui_showcase_advance(uint32_t dt_ms)
{
    unsigned (*step)(uint16_t) = NULL;
    unsigned page_wake = 0;
    unsigned anim_wake = 0;
    unsigned moving;
    uint32_t left = dt_ms;

    if (!g.ready)
        return 0;
    step = PAGES[g.page].hooks->advance;
    moving = step != NULL ? step(0) : 0u;
    /* The hooks take at most UINT16_MAX ms per call: dt_ms / UINT16_MAX + 1
     * turns at most. */
    do {
        uint16_t chunk = left > UINT16_MAX ? (uint16_t)UINT16_MAX : (uint16_t)left;
        g.clock_ms += chunk;
        left -= chunk;
        page_wake = step != NULL ? step(chunk) : 0u;
        moving |= page_wake;
        anim_wake = anim_advance(chunk);
    } while (left > 0);
    /* A page that moved before or during the steps may paint anything; the
     * TEXT_FIELD page's clock moves only the live field's glyphs, which the
     * frame reads back (g.field_glyphs). */
    /* Exhibit painters own their clock-dependent records, including readouts
     * that can change without requesting another animation wake. */
    if ((dt_ms != 0 && !page_is_class(g.page) &&
         PAGES[g.page].hooks != &TASKBAR_PAGE) ||
        (step != NULL && moving != 0 &&
         !desktop_period_active() && PAGES[g.page].hooks != &TASKBAR_PAGE &&
         !(page_is_class(g.page) && page_class(g.page) == RMGUI_STYLE_CLASS_TEXT_FIELD)))
        damage_full();
    return earlier_wake(earlier_wake(page_wake, anim_wake), caret_wake());
}

void rmgui_showcase_seed(uint32_t seed)
{
    if (g.ready) {
        g.seed = seed;
        damage_full();
    }
}

const char *rmgui_showcase_clock_line(void)
{
    unsigned wake = rmgui_showcase_advance(0);
    (void)snprintf(g.line, sizeof g.line, "clock=%lu wake=%u seed=%lu",
                   (unsigned long)g.clock_ms, wake, (unsigned long)g.seed);
    return g.line;
}
