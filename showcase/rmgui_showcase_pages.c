/*
 * rmgui_showcase_pages.c — the class pages' retained tree: the page strip,
 * the live element and its per-class extras, the emit band, and build_page.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

const char *const DROPDOWN_LABELS[DROPDOWN_OPTIONS] = {
    "Nearest neighbour", "Bilinear", "Bicubic", "Lanczos (widest option)"};
const char *const LIST_LABELS[LIST_ROWS] = {
    "replay-0001.json", "replay-0002.json", "replay-0003.json"};
const char *const PANEL_LABELS[PANEL_TABS] = {"Overview", "Metrics",
                                              "Notes"};
const char *const DENSITY_LABELS[RADIO_OPTIONS] = {"Compact",
                                                   "Comfortable"};

/* ------------------------------------------------------------ the pages */

static int add_page_strip(int parent)
{
    rmgui_layout_node_t strip = node_new(node_id(TAG_STRIP, 0), RMGUI_LAYOUT_NODE_KIND_HBOX);
    size_t strip_index = 0;
    int page;
    const rmgui_style_snapshot_t *style = rmgui_style_current();

    strip.gap = style->tab.gap;
    strip.preferred_h = TAB_H;
    if (node_append(&strip, parent, &strip_index) != 0)
        return -1;
    g.roles[strip_index].role = ROLE_PAGE_STRIP;
    for (page = 0; page < RMGUI_SHOWCASE_PAGE_COUNT; ++page) {
        rmgui_layout_node_t tab = node_new(node_id(TAG_TAB, (unsigned)page),
                                 RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
        size_t index = 0;
        tab.preferred_w = TAB_W;
        tab.preferred_h = TAB_H;
        tab.focusable = 1;
        if (node_append(&tab, (int)strip_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_PAGE_TAB;
        g.roles[index].page = page;
    }
    return 0;
}

/*
 * One specimen declaration: the node the kernel arranges plus what the
 * specimen IS, which decides its state set and its painter.
 *
 * There is no `pad_x`/`pad_y` here on purpose. A specimen's padding is not a
 * per-call-site choice: it is the content inset of the FACE that paints it,
 * which rmgui_paint_face_inset states once, and add_specimen declares it on
 * the node. That is what makes the kernel's content box the box the painter
 * draws into, and what makes the kernel's own `intrinsic + padding` the
 * element's size — so padding grows the element instead of pushing its
 * content out of it.
 */
typedef struct {
    rmgui_style_class_t class_id;
    spec_purpose_t purpose;
    int index;
    const char *text;
    rmgui_layout_node_kind_t kind;
    int preferred_w, preferred_h, min_w, min_h, flex;
    int focusable;
    int max_w;
    rmgui_layout_overflow_t overflow;
} specimen_decl_t;

static int add_specimen(int parent, const specimen_decl_t *decl,
                        size_t *out_index)
{
    rmgui_layout_node_t cell;
    rmgui_specimen_t *spec;
    rmgui_style_resolved_t rs;
    rmgui_paint_inset_t inset;
    size_t index = 0;
    int slot = g.specimen_count;

    if (slot >= RMGUI_SHOWCASE_MAX_SPECIMENS)
        return -1;
    /* The padding of the face that paints this specimen, resolved from the
     * INSTALLED declaration: a re-install re-declares the tree, so an edited
     * pad_x reaches the kernel's measure here and grows the element. */
    if (rmgui_style_resolve(rmgui_style_current(), decl->class_id,
                         RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX, SHEET_SCALE,
                         &rs) != 0)
        return -1;
    inset = rmgui_paint_face_inset(decl->class_id, &rs);
    cell = node_new(node_id(TAG_CELL, (unsigned)slot), decl->kind);
    cell.preferred_w = decl->preferred_w;
    cell.preferred_h = decl->preferred_h;
    cell.min_w = decl->min_w;
    cell.min_h = decl->min_h;
    cell.flex = (unsigned)decl->flex;
    cell.pad_l = cell.pad_r = inset.x;
    cell.pad_t = cell.pad_b = inset.y;
    cell.focusable = decl->focusable ? 1u : 0u;
    cell.overflow = decl->overflow;
    cell.font_px = SHEET_FONT_PX;
    cell.text = decl->text;
    if (decl->max_w > 0) {
        cell.max_bound = RMGUI_LAYOUT_BOUND_W;
        cell.max_w = decl->max_w;
    }
    if (node_append(&cell, parent, &index) != 0)
        return -1;

    spec = &g.specimens[slot];
    memset(spec, 0, sizeof *spec);
    spec->page = g.page;
    spec->style_specimen = 1;
    spec->class_id = decl->class_id;
    spec->live = decl->purpose == SPEC_LIVE;
    spec->exposure = CLASSES[decl->class_id].exposure;
    spec->library_painter = CLASSES[decl->class_id].library_painter;
    (void)snprintf(spec->label, sizeof spec->label, "%s %s",
                   CLASSES[decl->class_id].name,
                   exposure_name(CLASSES[decl->class_id].exposure));
    (void)snprintf(spec->owner, sizeof spec->owner, "%s",
                   CLASSES[decl->class_id].owner);
    (void)snprintf(g.specimen_text[slot], sizeof g.specimen_text[0], "%s",
                   decl->text != NULL ? decl->text : "");
    g.specimen_nodes[slot] = index;
    g.specimen_meta[slot].purpose = decl->purpose;
    g.specimen_meta[slot].index = decl->index;
    g.roles[index].role = ROLE_SPECIMEN;
    g.roles[index].specimen = slot;
    if (decl->purpose == SPEC_LIVE)
        g.live_specimen = slot;
    ++g.specimen_count;
    if (out_index != NULL)
        *out_index = index;
    return 0;
}

/* The width of the widest state-set name, so the label beside the live
 * element never truncates whatever combination it has to report. */
static int state_label_width(void)
{
    char name[8u * RMGUI_STYLE_STATE_FLAG_COUNT + 8u];
    (void)rmgui_style_states_name((rmgui_style_states_t)RMGUI_STYLE_STATE_ALL, name,
                               sizeof name);
    return rmgui_font_measure(name, SHEET_FONT_PX) + 8;
}

/* The live element of one page, with the state-set label and the DISABLED
 * toggle beside it. */
static int add_live_row(int parent, const specimen_decl_t *live)
{
    rmgui_layout_node_t row = node_new(node_id(TAG_ROW, 0), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t label = node_new(node_id(TAG_LABEL, 1u), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t toggle = node_new(node_id(TAG_TOGGLE, 0), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    size_t row_index = 0;
    size_t index = 0;

    row.gap = MARGIN;
    row.align = RMGUI_LAYOUT_ALIGN_CENTER;
    if (node_append(&row, parent, &row_index) != 0)
        return -1;
    if (add_specimen((int)row_index, live, NULL) != 0)
        return -1;
    label.preferred_w = state_label_width();
    label.preferred_h = rmgui_font_line_height(SHEET_FONT_PX);
    if (node_append(&label, (int)row_index, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_STATE_LABEL;
    toggle.preferred_w = TOGGLE_W;
    toggle.preferred_h = TOGGLE_H;
    toggle.focusable = 1;
    if (node_append(&toggle, (int)row_index, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_TOGGLE;
    return 0;
}

static int add_emit_band(int parent)
{
    rmgui_layout_node_t band = node_new(node_id(TAG_EMIT, 0), RMGUI_LAYOUT_NODE_KIND_FIXED);
    size_t index = 0;
    band.preferred_h = EMIT_LINES * rmgui_font_line_height(SHEET_FONT_PX) + 4;
    if (node_append(&band, parent, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_EMIT;
    return 0;
}

/*
 * The longest option decides the closed row's minimum width. The
 * minimum is an OUTER width, so it is the widest label plus the chevron the
 * face reserves beside it plus that face's own content inset — never a
 * hand-added `2 * pad_x + 2`, which is the sort of caller compensation that
 * disagrees with the painter the moment either number moves.
 */
static int dropdown_min_width(const rmgui_style_resolved_t *rs,
                              const rmgui_style_snapshot_t *style)
{
    rmgui_paint_inset_t inset =
        rmgui_paint_face_inset(RMGUI_STYLE_CLASS_DROPDOWN, rs);
    int widest = 0;
    int i;
    for (i = 0; i < DROPDOWN_OPTIONS; ++i) {
        int width = rmgui_font_measure(DROPDOWN_LABELS[i], rs->font_px);
        if (width > widest)
            widest = width;
    }
    return widest + style->dropdown.chevron_w + 2 * inset.x;
}

static int add_dropdown_extras(int parent, const rmgui_style_snapshot_t *style)
{
    rmgui_layout_node_t box = node_new(node_id(TAG_PANEL, 1u), RMGUI_LAYOUT_NODE_KIND_VBOX);
    size_t box_index = 0;
    rmgui_style_resolved_t rs;
    int i;

    if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_LIST_ROW,
                         RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX, SHEET_SCALE,
                         &rs) != 0)
        return -1;
    if (add_paragraph(parent,
                      text_slot(NULL,
                                "LIST_ROW lives here because a dropdown "
                                "option IS a list row: the same "
                                "class paints the popup above and the list "
                                "below, and each row takes its own state "
                                "set."),
                      -1, 1, 0, 0) != 0)
        return -1;
    box.gap = 2;
    box.align = RMGUI_LAYOUT_ALIGN_START;
    if (node_append(&box, parent, &box_index) != 0)
        return -1;
    for (i = 0; i < LIST_ROWS; ++i) {
        specimen_decl_t decl;
        memset(&decl, 0, sizeof decl);
        decl.class_id = RMGUI_STYLE_CLASS_LIST_ROW;
        decl.purpose = SPEC_LIST_ROW;
        decl.index = i;
        decl.text = LIST_LABELS[i];
        decl.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        decl.preferred_h = rs.min_h;
        decl.min_w = 220;
        decl.focusable = 1;
        if (add_specimen((int)box_index, &decl, NULL) != 0)
            return -1;
    }
    return 0;
}

/*
 * The open popup: an overlay child of the page's LAYER root, anchored below
 * the closed row exactly as the kernel's own overlay contract places it.
 * Its rows are LIST_ROW specimens with their own state sets.
 */
static int add_dropdown_popup(int layer, size_t anchor_node,
                              const rmgui_style_snapshot_t *style)
{
    rmgui_layout_overlay_t overlay;
    rmgui_layout_node_t popup;
    uint16_t handle = 0;
    size_t popup_index = 0;
    rmgui_style_resolved_t rs;
    int i;

    if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_LIST_ROW,
                         RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX, SHEET_SCALE,
                         &rs) != 0)
        return -1;
    memset(&overlay, 0, sizeof overlay);
    overlay.id = node_id(TAG_OVERLAY, 0);
    overlay.anchor_id = g.kernel.nodes[anchor_node].id;
    overlay.mode = RMGUI_LAYOUT_OVERLAY_MODE_POPUP;
    overlay.placement = RMGUI_LAYOUT_PLACE_BELOW;
    if (rmgui_layout_overlay_declare(&g.kernel, &overlay, &handle) != 0)
        return -1;
    popup = node_new(overlay.id, RMGUI_LAYOUT_NODE_KIND_VBOX);
    popup.overlay = handle;
    popup.preferred_w = g.kernel.nodes[anchor_node].min_w;
    popup.preferred_h = DROPDOWN_OPTIONS * rs.min_h + 2;
    popup.pad_l = popup.pad_t = popup.pad_r = popup.pad_b = 1;
    popup.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&popup, layer, &popup_index) != 0)
        return -1;
    for (i = 0; i < DROPDOWN_OPTIONS; ++i) {
        specimen_decl_t decl;
        memset(&decl, 0, sizeof decl);
        decl.class_id = RMGUI_STYLE_CLASS_LIST_ROW;
        decl.purpose = SPEC_OPTION;
        decl.index = i;
        decl.text = DROPDOWN_LABELS[i];
        decl.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        decl.preferred_h = rs.min_h;
        if (add_specimen((int)popup_index, &decl, NULL) != 0)
            return -1;
    }
    return 0;
}

static int add_radio_extras(int parent, const rmgui_style_resolved_t *rs)
{
    rmgui_layout_node_t row = node_new(node_id(TAG_ROW, 2u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    size_t row_index = 0;
    int i;

    if (add_paragraph(parent,
                      text_slot(NULL,
                                "A two-radio group: selecting one clears its "
                                "sibling and the group emits its value. The "
                                "cell height is intrinsic and its minimum "
                                "comes from the declaration, so the "
                                "indicator can never be clamped by a fixed "
                                "row."),
                      -1, 1, 0, 0) != 0)
        return -1;
    row.gap = MARGIN;
    row.align = RMGUI_LAYOUT_ALIGN_CENTER;
    if (node_append(&row, parent, &row_index) != 0)
        return -1;
    for (i = 0; i < RADIO_OPTIONS; ++i) {
        specimen_decl_t decl;
        memset(&decl, 0, sizeof decl);
        decl.class_id = RMGUI_STYLE_CLASS_RADIO;
        decl.purpose = SPEC_RADIO;
        decl.index = i;
        decl.text = DENSITY_LABELS[i];
        decl.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        decl.preferred_w = rs->indicator_size + 12 +
                           rmgui_font_measure(DENSITY_LABELS[i], rs->font_px);
        decl.min_h = rs->min_h;
        decl.focusable = 1;
        if (add_specimen((int)row_index, &decl, NULL) != 0)
            return -1;
    }
    return 0;
}

static int add_tab_extras(int parent, const rmgui_style_resolved_t *rs)
{
    rmgui_layout_node_t strip = node_new(node_id(TAG_STRIP, 2u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t panel = node_new(node_id(TAG_PANEL, 2u), RMGUI_LAYOUT_NODE_KIND_FIXED);
    size_t strip_index = 0;
    size_t index = 0;
    int i;

    if (add_paragraph(parent,
                      text_slot(NULL,
                                "Three tabs over one panel, selected by "
                                "click or by Left/Right through "
                                "uk_content_tabs: the shelf "
                                "rule under the strip and the selected tab's "
                                "missing bottom edge are what make a row of "
                                "tabs read as tabs."),
                      -1, 1, 0, 0) != 0)
        return -1;
    strip.gap = rs->gap;
    strip.preferred_h = rs->min_h;
    if (node_append(&strip, parent, &strip_index) != 0)
        return -1;
    g.roles[strip_index].role = ROLE_TAB_STRIP;
    for (i = 0; i < PANEL_TABS; ++i) {
        specimen_decl_t decl;
        memset(&decl, 0, sizeof decl);
        decl.class_id = RMGUI_STYLE_CLASS_TAB;
        decl.purpose = SPEC_PANEL_TAB;
        decl.index = i;
        decl.text = PANEL_LABELS[i];
        decl.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        /* No width is declared: the label is the content, and the kernel
         * adds the tab face's padding around it. Hand-adding
         * `2 * pad_x + 2` here is what used to make the element's size and
         * the painter's content box two different statements of one box. */
        decl.preferred_h = rs->min_h;
        decl.focusable = 1;
        if (add_specimen((int)strip_index, &decl, NULL) != 0)
            return -1;
    }
    panel.preferred_h = 2 * rmgui_font_line_height(SHEET_FONT_PX) + 12;
    if (node_append(&panel, parent, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_PANEL;
    return 0;
}

static int add_page_body(int sheet, const rmgui_style_snapshot_t *style)
{
    int page = g.page;
    rmgui_style_class_t class_id = page_class(page);
    rmgui_style_resolved_t rs;
    specimen_decl_t live;
    size_t live_node = 0;

    if (rmgui_style_resolve(style, class_id, RMGUI_STYLE_STATE_NORMAL,
                         SHEET_FONT_PX, SHEET_SCALE, &rs) != 0)
        return -1;
    memset(&live, 0, sizeof live);
    live.class_id = class_id;
    live.purpose = SPEC_LIVE;
    live.focusable = 1;
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        /* Intrinsic on both axes: add_specimen declares the button face's
         * content inset (the declaration's padding plus the one-pixel
         * stroke) as the node's padding, so pad 0 hugs the text
         * and a larger pad GROWS the element around it. */
        live.kind = RMGUI_LAYOUT_NODE_KIND_BUTTON;
        live.text = "Submit";
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        live.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live.text = DROPDOWN_LABELS[g.dropdown_selected];
        live.preferred_h = rs.min_h;
        live.min_w = dropdown_min_width(&rs, style);
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        live.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live.preferred_w = 260;
        live.preferred_h = 2 * (rs.thumb_w + 6);
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        live.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live.text = "Enabled";
        live.preferred_w = rs.indicator_size + 12 +
                           rmgui_font_measure("Enabled", rs.font_px);
        live.min_h = rs.min_h;
        break;
    case RMGUI_STYLE_CLASS_FIELD:
        live.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live.preferred_w = 260;
        /* One text line inside the field face's own content inset. */
        live.preferred_h = rs.line_height +
                           2 * rmgui_paint_face_inset(RMGUI_STYLE_CLASS_FIELD,
                                                    &rs).y;
        break;
    case RMGUI_STYLE_CLASS_TAB:
        live.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live.text = "Live tab";
        /* Intrinsic width: the label plus the tab face's padding, added by
         * the kernel rather than by this call site. */
        live.preferred_h = rs.min_h;
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        live.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live.text = "Copy";
        rmgui_context_menu_measure(&rs, &live.preferred_w,
                                       &live.preferred_h);
        break;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
    default:
        /* Flexible, so the window re-places with the sheet instead of being
         * a fixed cell the viewport can outgrow. */
        live.kind = RMGUI_LAYOUT_NODE_KIND_FIXED;
        live.text = "Example window";
        live.preferred_h = FRAME_CELL_H;
        live.min_w = 240;
        live.flex = 1;
        break;
    }
    if (add_live_row(sheet, &live) != 0)
        return -1;
    live_node = g.specimen_nodes[g.live_specimen];
    if (add_emit_band(sheet) != 0)
        return -1;

    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON: {
        specimen_decl_t wrap;
        if (add_paragraph(sheet,
                          text_slot(NULL,
                                    "A second button with max_w = %d and "
                                    "RMGUI_LAYOUT_OVERFLOW_WRAP: content that would "
                                    "breach the maximum wraps inside it, "
                                    "and the painter draws the "
                                    "lines the kernel measured.",
                                    WRAP_BUTTON_MAX_W),
                          -1, 1, 0, 0) != 0)
            return -1;
        memset(&wrap, 0, sizeof wrap);
        wrap.class_id = RMGUI_STYLE_CLASS_BUTTON;
        wrap.purpose = SPEC_STATIC;
        wrap.kind = RMGUI_LAYOUT_NODE_KIND_BUTTON;
        wrap.text = "Wrap when the maximum width is breached";
        wrap.max_w = WRAP_BUTTON_MAX_W;
        wrap.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
        return add_specimen(sheet, &wrap, NULL);
    }
    case RMGUI_STYLE_CLASS_DROPDOWN:
        if (add_dropdown_extras(sheet, style) != 0)
            return -1;
        if (g.dropdown_open &&
            add_dropdown_popup((int)g.root, live_node, style) != 0)
            return -1;
        return 0;
    case RMGUI_STYLE_CLASS_SLIDER:
        return add_paragraph(sheet,
                             text_slot(NULL,
                                       "Press and drag the cell: the integer "
                                       "slider above takes 0..%d and the "
                                       "range slider below shows the same "
                                       "value as a fraction, with two "
                                       "detents. Every change is emitted.",
                                       SLIDER_MAX),
                             -1, 1, 0, 0);
    case RMGUI_STYLE_CLASS_RADIO:
        return add_radio_extras(sheet, &rs);
    case RMGUI_STYLE_CLASS_FIELD:
        return add_paragraph(sheet,
                             text_slot(NULL,
                                       "A live text field bound to a %d-byte "
                                       "buffer through rmgui_field_bind: "
                                       "click or Tab to focus it, type, and "
                                       "Enter submits. FIELD is the framed "
                                       "surface every text input wears — it "
                                       "previews nothing.",
                                       (int)FIELD_TEXT_CAP - 1),
                             -1, 1, 0, 0);
    case RMGUI_STYLE_CLASS_TAB:
        return add_tab_extras(sheet, &rs);
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        return add_paragraph(
            sheet,
            text_slot(NULL,
                      "The RMGui context-menu element owns Cut, Copy, Paste "
                      "and Select all in that order. The live state set is "
                      "applied to Copy; Paste is disabled to demonstrate the "
                      "same combinable state model."),
            -1, 1, 0, 0);
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
    default:
        return add_paragraph(sheet,
                             text_slot(NULL,
                                       "One window declared through "
                                       "rmgui_window_frame_metrics and "
                                       "rmgui_window_frame_catalog, painted by "
                                       "rmgui_window_frame_paint: "
                                       "hover or focus it for the active "
                                       "title, and clicking the close face "
                                       "emits its control."),
                             -1, 1, 0, 0);
    }
}

int build_page(void)
{
    rmgui_layout_node_t root;
    rmgui_layout_node_t page_node;
    rmgui_layout_node_t body;
    rmgui_layout_node_t sheet;
    rmgui_layout_node_t status;
    const rmgui_style_snapshot_t *style = rmgui_style_current();
    size_t page_index = 0;
    size_t body_index = 0;
    size_t sheet_index = 0;
    size_t index = 0;
    int page = g.page;

    if (style == NULL)
        return -1;
    /* Focus is retained by node ID across a rebuild: opening a popup or
     * resizing the sheet must not silently drop the caret. */
    {
        int focused = focused_node();
        g.focus_id = focused >= 0 ? g.kernel.nodes[focused].id : 0;
    }
    if (rmgui_layout_nodes_reset(&g.kernel, g.slot) != 0)
        return -1;
    g.text_count = 0;
    g.specimen_count = 0;
    g.variable_count = 0;
    g.inspector_node = 0;
    g.probe_count = 0;
    g.demo_serial = 0;
    g.live_specimen = -1;
    g.hover_node = -1;
    g.press_node = -1;

    /*
     * The root is a LAYER on every page, not only when a popup is open: the
     * dropdown's popup is an overlay child of it (the same mechanism the
     * kernel page demonstrates), and a root that changed kind when a menu
     * opened would re-measure everything underneath it.
     */
    root = node_new(node_id(TAG_ROOT, 0), RMGUI_LAYOUT_NODE_KIND_LAYER);
    if (node_append(&root, -1, &g.root) != 0)
        return -1;
    page_node = node_new(node_id(TAG_PAGE, 0), RMGUI_LAYOUT_NODE_KIND_VBOX);
    page_node.pad_l = page_node.pad_t = MARGIN;
    page_node.pad_r = page_node.pad_b = MARGIN;
    page_node.gap = ROW_GAP;
    page_node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    page_node.align_h = RMGUI_LAYOUT_ALIGN_STRETCH;
    page_node.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&page_node, (int)g.root, &page_index) != 0)
        return -1;
    g.page_root = page_index;

    if (add_page_strip((int)page_index) != 0)
        return -1;
    if (add_paragraph((int)page_index,
                      text_slot(NULL,
                                "RMGui tester — page %d/%d: %s. One live "
                                "element per page, painted by "
                                "rmgui/ui_widget.c from a record "
                                "rmgui_style_resolve resolved for the state SET "
                                "the label beside it reports. The sheet "
                                "re-places at every window size.",
                                page + 1, RMGUI_SHOWCASE_PAGE_COUNT,
                                page_label_of(page)),
                      -1, 0, 0, 0) != 0)
        return -1;

    /* The live element and the inspector are siblings: one HBOX, so a
     * variable edit and the element it restyles are on screen together. */
    body = node_new(node_id(TAG_BODY, 0), RMGUI_LAYOUT_NODE_KIND_HBOX);
    body.gap = MARGIN;
    /* The body takes what the strip, the heading and the status band leave,
     * so the page fills the window it was given at every size. */
    body.flex = 1;
    body.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&body, (int)page_index, &body_index) != 0)
        return -1;

    sheet = node_new(node_id(TAG_ROWS, 0), RMGUI_LAYOUT_NODE_KIND_VBOX);
    sheet.gap = ROW_GAP;
    sheet.flex = 2;
    sheet.min_w = 0;
    sheet.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&sheet, (int)body_index, &sheet_index) != 0)
        return -1;
    g.roles[sheet_index].role = ROLE_SHEET;

    if (page_is_kernel(page)) {
        if (add_kernel_body((int)sheet_index) != 0)
            return -1;
    } else {
        if (add_page_body((int)sheet_index, style) != 0)
            return -1;
        if (add_inspector((int)body_index) != 0)
            return -1;
    }

    /*
     * The status line is painted by the host, not carried as node text: its
     * content changes with every install and every export, and a retained
     * text node would need the tree rebuilt to say so. Keeping it host-
     * painted is what lets an edit restyle the sheet without touching the
     * arranged tree at all.
     */
    status = node_new(node_id(TAG_STATUS, 0), RMGUI_LAYOUT_NODE_KIND_FIXED);
    status.preferred_h = STATUS_H;
    if (node_append(&status, (int)page_index, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_STATUS;
    g.structure_dirty = 0;
    g.rebuilt = 1;
    return 0;
}
