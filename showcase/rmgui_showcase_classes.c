/*
 * rmgui_showcase_classes.c — the class pages: one live element of each style
 * class with its state-set label, DISABLED toggle and emitted values, the
 * per-class extras that make the class testable (the dropdown's popup and a
 * list, the radio group, the tab strip over its panel), what the page does
 * with each of their input results, and their painters. Part of the showcase
 * host; see rmgui_showcase_internal.h.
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

/* ------------------------------------------------------ element state */

/* Where the host writes the live element's DISABLED bit: the `states` of
 * the element the current page shows. */
static uint8_t *live_element_states(void)
{
    if (!page_is_class(g.page))
        return NULL;
    switch (page_class(g.page)) {
    case RMGUI_STYLE_CLASS_BUTTON:
        return &g.button.states;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        return &g.dropdown.states;
    case RMGUI_STYLE_CLASS_SLIDER:
        return &g.slider.states;
    case RMGUI_STYLE_CLASS_RADIO:
        return &g.check.states;
    case RMGUI_STYLE_CLASS_FIELD:
        return &g.field_entry.states;
    case RMGUI_STYLE_CLASS_TAB:
        return &g.live_tab.states;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        return &g.menu.states;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
        return &g.frame.states;
    case RMGUI_STYLE_CLASS_LIST_ROW:
    case RMGUI_STYLE_CLASS_COUNT:
    default:
        return NULL;
    }
}

void apply_live_disabled(void)
{
    uint8_t *states = live_element_states();
    if (states == NULL)
        return;
    *states = (uint8_t)((*states & ~(unsigned)RMGUI_STYLE_STATE_DISABLED) |
                        (g.live_disabled ? RMGUI_STYLE_STATE_DISABLED : 0u));
}

/* The elements a page shows start with no pointer, focus or press on them.
 * The values that outlive a page (slider value, radio choice, dropdown
 * option, list row, panel tab, field text, activation count) are kept; the
 * checkbox and the dropdown's popup start unchecked and closed. */
void reset_live_elements(void)
{
    size_t density = (g.density.selected & 2u) != 0 ? 1u : 0u;
    rmgui_input_t in;

    memset(&g.button, 0, sizeof g.button);
    memset(&g.frame, 0, sizeof g.frame);
    (void)rmgui_slider_init(&g.slider, 0, SLIDER_MAX, g.slider.value);
    (void)rmgui_choice_init(&g.check, RMGUI_CHOICE_KIND_CHECK, 1, 0);
    (void)rmgui_choice_init(&g.density, RMGUI_CHOICE_KIND_RADIO, RADIO_OPTIONS,
                            1u << density);
    (void)rmgui_dropdown_init(&g.dropdown, DROPDOWN_OPTIONS, DROPDOWN_OPTIONS,
                              g.dropdown.selected < DROPDOWN_OPTIONS
                                  ? g.dropdown.selected : 0);
    (void)rmgui_list_row_init(&g.list, LIST_ROWS,
                              g.list.selected < LIST_ROWS ? g.list.selected
                                                          : 0);
    (void)rmgui_context_menu_init(&g.menu,
                                  1u << RMGUI_CONTEXT_MENU_ACTION_PASTE);
    (void)init_strip(&g.live_tab, TAG_CELL, 96u, 1, 0);
    (void)init_strip(&g.panel_tabs, TAG_CELL, 64u, PANEL_TABS,
                     g.panel_tabs.selected < PANEL_TABS
                         ? g.panel_tabs.selected : 0);
    (void)init_group_tabs();
    memset(&in, 0, sizeof in);
    in.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
    (void)rmgui_field_input(&g.field_entry, &g.field_layout, g.field_layout.content, &in);
    in.kind = RMGUI_INPUT_KIND_FOCUS_OUT;
    (void)rmgui_field_input(&g.field_entry, &g.field_layout, g.field_layout.content, &in);
    g.field_entry.states &= (uint8_t)~(unsigned)RMGUI_STYLE_STATE_DISABLED;
    g.hover_target = g.press_target = g.focus_target = TARGET_NONE;
    g.hover_exhibit = g.press_exhibit = g.focus_exhibit = 0;
    g.frame_chrome_valid = 0;
    apply_live_disabled();
}

/* ------------------------------------------------------------- the body */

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
    if (resolve(decl->class_id, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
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
    return rmgui_font_measure(&g.font, name, strlen(name), SHEET_FONT_PX) + 8;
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

static int add_dropdown_extras(int parent)
{
    rmgui_layout_node_t box = node_new(node_id(TAG_PANEL, 1u), RMGUI_LAYOUT_NODE_KIND_VBOX);
    size_t box_index = 0;
    rmgui_style_resolved_t rs;
    int i;

    if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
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
static int add_dropdown_popup(int layer, size_t anchor_node)
{
    rmgui_layout_overlay_t overlay;
    rmgui_layout_node_t popup;
    rmgui_layout_node_t anchor = node_declared(anchor_node);
    uint16_t handle = 0;
    size_t popup_index = 0;
    rmgui_style_resolved_t rs;
    int i;

    if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    memset(&overlay, 0, sizeof overlay);
    overlay.id = node_id(TAG_OVERLAY, 0);
    overlay.anchor_id = anchor.id;
    overlay.mode = RMGUI_LAYOUT_OVERLAY_MODE_POPUP;
    overlay.placement = RMGUI_LAYOUT_PLACE_BELOW;
    if (rmgui_layout_overlay_declare(&g.kernel, &overlay, &handle) != 0)
        return -1;
    popup = node_new(overlay.id, RMGUI_LAYOUT_NODE_KIND_VBOX);
    popup.overlay = handle;
    popup.preferred_w = anchor.min_w;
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
        decl.preferred_w = rmgui_choice_measure(&g.font, rs, DENSITY_LABELS[i]).w;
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
                                "rmgui_tab_input: the shelf "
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

static int add_class_body(int sheet)
{
    int page = g.page;
    rmgui_style_class_t class_id = page_class(page);
    rmgui_style_resolved_t rs;
    specimen_decl_t live;
    size_t live_node = 0;

    if (resolve(class_id, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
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
        live.text = DROPDOWN_LABELS[g.dropdown.selected];
        live.preferred_h = rs.min_h;
        live.min_w = rmgui_dropdown_measure(&g.font, &rs, DROPDOWN_LABELS,
                                            DROPDOWN_OPTIONS).w;
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        live.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live.preferred_w = 260;
        live.preferred_h = 2 * (rs.thumb_w + 6);
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        live.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live.text = "Enabled";
        live.preferred_w = rmgui_choice_measure(&g.font, &rs, live.text).w;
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
        {
            rmgui_size_t size = rmgui_context_menu_measure(&rs);
            live.preferred_w = size.w;
            live.preferred_h = size.h;
        }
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
        if (add_dropdown_extras(sheet) != 0)
            return -1;
        if (g.dropdown.open &&
            add_dropdown_popup((int)g.root, live_node) != 0)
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
                      "same combinable state model, and picking an action "
                      "emits it."),
            -1, 1, 0, 0);
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
    default:
        return add_paragraph(sheet,
                             text_slot(NULL,
                                       "One window arranged by "
                                       "rmgui_window_frame_arrange and "
                                       "painted by "
                                       "rmgui_window_frame_paint: "
                                       "hover or focus it for the active "
                                       "title, and clicking the close face "
                                       "emits its control."),
                             -1, 1, 0, 0);
    }
}

/* ----------------------------------------------------------- delivery */

rmgui_style_class_t live_class(void)
{
    return g.live_specimen >= 0 ? g.specimens[g.live_specimen].class_id
                                : RMGUI_STYLE_CLASS_COUNT;
}

static void field_changed(void)
{
    emit_value("change", "text=\"%s\"", g.field_text);
}

/* The live element's input function, and what the page does with each
 * result: this is where the page's elements EMIT. */
static rmgui_input_result_t deliver_live(const rmgui_input_t *in)
{
    rmgui_input_result_t r;
    rmgui_style_resolved_t rs;
    rmgui_rect_t rect;
    rmgui_rect_t options[DROPDOWN_OPTIONS];

    memset(&r, 0, sizeof r);
    if (g.live_specimen < 0)
        return r;
    rect = node_rect(g.specimen_nodes[g.live_specimen]);
    switch (live_class()) {
    case RMGUI_STYLE_CLASS_BUTTON:
        r = rmgui_button_input(&g.button, rect, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            ++g.activations;
            emit_value("activate", "count=%d", g.activations);
        }
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        part_rects(ROLE_SPECIMEN, SPEC_OPTION, options, DROPDOWN_OPTIONS);
        r = rmgui_dropdown_input(&g.dropdown, rect,
                                 g.dropdown.open ? options : NULL, in);
        if (r.kind == RMGUI_INPUT_RESULT_OPEN ||
            r.kind == RMGUI_INPUT_RESULT_CANCEL) {
            g.structure_dirty = 1;
            emit_value("change", "open=%d", g.dropdown.open);
        } else if (r.kind == RMGUI_INPUT_RESULT_CHANGE) {
            g.structure_dirty = 1;
            emit_value("change", "selected=%d label=\"%s\"", r.value,
                       DROPDOWN_LABELS[g.dropdown.selected]);
        }
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        if (resolve(RMGUI_STYLE_CLASS_SLIDER, live_states(), &rs) != 0)
            break;
        /* The whole cell: both painted halves share its x and width, which
         * is all the value mapping reads. */
        r = rmgui_slider_input(&g.slider, &rs, rect, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "value=%d of %d", g.slider.value,
                       SLIDER_MAX);
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        r = rmgui_choice_input(&g.check, &rect, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "checked=%d", g.check.selected & 1u);
        break;
    case RMGUI_STYLE_CLASS_FIELD:
        r = rmgui_field_input(&g.field_entry, &g.field_layout, rect, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            field_changed();
        else if (r.kind == RMGUI_INPUT_RESULT_SUBMIT)
            emit_value("submit", "text=\"%s\"", g.field_text);
        if (r.consumed && in->kind != RMGUI_INPUT_KIND_POINTER_MOVE)
            g.caret_epoch = g.caret_frame;
        break;
    case RMGUI_STYLE_CLASS_TAB:
        r = rmgui_tab_input(&g.live_tab, &rect, in);
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_STATE_NORMAL,
                    &rs) != 0)
            break;
        r = rmgui_context_menu_input(&g.menu, &rs, rect, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTION)
            emit_value("activate", "action=%s",
                       rmgui_context_menu_action_label(
                           (rmgui_context_menu_action_t)r.value));
        if (r.kind == RMGUI_INPUT_RESULT_ACTION ||
            r.kind == RMGUI_INPUT_RESULT_CANCEL) {
            /* The menu is a permanent specimen, not a popup the pick
             * closes: it stays shown, so the pointer resting on it hovers
             * it again. */
            rmgui_input_t move = pointer_event(RMGUI_INPUT_KIND_POINTER_MOVE,
                                               g.pointer_x, g.pointer_y);
            if (g.pointer_inside)
                (void)rmgui_context_menu_input(&g.menu, &rs, rect, &move);
        }
        break;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
        if (!g.frame_chrome_valid)
            break;
        r = rmgui_window_frame_input(&g.frame, &g.frame_chrome, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTION)
            emit_value("activate", "control=%s",
                       r.value == RMGUI_WINDOW_FRAME_CONTROL_CLOSE
                           ? "close" : "minimize");
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
    case RMGUI_STYLE_CLASS_COUNT:
    default:
        break;
    }
    return r;
}

/*
 * One event to a class-page element target, and the page's response to it;
 * the status input line hears what the element reported.
 */
rmgui_input_result_t class_deliver(target_t target, const rmgui_input_t *in)
{
    rmgui_rect_t parts[RMGUI_TAB_MAX];
    rmgui_input_result_t r;
    const char *element;

    memset(&r, 0, sizeof r);
    switch (target) {
    case TARGET_LIVE:
        r = deliver_live(in);
        element = live_class() < RMGUI_STYLE_CLASS_COUNT
                      ? CLASSES[live_class()].name : "live";
        break;
    case TARGET_PANEL_STRIP:
        part_rects(ROLE_SPECIMEN, SPEC_PANEL_TAB, parts, PANEL_TABS);
        r = rmgui_tab_input(&g.panel_tabs, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "selected=%d label=\"%s\"", r.value,
                       PANEL_LABELS[r.value]);
        element = "panel-strip";
        break;
    case TARGET_DENSITY:
        part_rects(ROLE_SPECIMEN, SPEC_RADIO, parts, RADIO_OPTIONS);
        r = rmgui_choice_input(&g.density, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "group=density value=\"%s\"",
                       DENSITY_LABELS[r.value]);
        element = "radio-group";
        break;
    case TARGET_LIST:
        part_rects(ROLE_SPECIMEN, SPEC_LIST_ROW, parts, LIST_ROWS);
        r = rmgui_list_row_input(&g.list, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "row=%d label=\"%s\"", r.value,
                       LIST_LABELS[r.value]);
        element = "list";
        break;
    case TARGET_NONE:
    case TARGET_PAGE_STRIP:
    case TARGET_GROUP_STRIP:
    case TARGET_VALUE:
    case TARGET_EXHIBIT:
    case TARGET_HOST:
    default:
        return r;
    }
    note_result(element, r);
    return r;
}

/* A panel tab the keyboard reached and activated selects it; the focus stays
 * on the strip. */
void class_activate(int slot)
{
    size_t which;
    uint64_t focus = 0;
    if (slot < 0 || g.specimen_meta[slot].purpose != SPEC_PANEL_TAB)
        return;
    which = (size_t)g.specimen_meta[slot].index;
    if (which != g.panel_tabs.selected &&
        rmgui_tab_select(&g.panel_tabs, which, 0, RMGUI_TAB_FOCUS_KEEP,
                         &focus) == 0)
        emit_value("change", "selected=%d label=\"%s\"", (int)which,
                   PANEL_LABELS[which]);
}

/* ----------------------------------------------------------- painting */

/* Detents of the lower slider specimen, in the slider's own value domain. */
static const int DETENTS[] = {SLIDER_MAX / 4, 3 * SLIDER_MAX / 4};

void class_paint_specimen(int slot, const rmgui_specimen_t *spec,
                          const rmgui_style_resolved_t *rs,
                          const rmgui_layout_snapshot_node_t *node)
{
    rmgui_fb_t *fb = &g.fb;
    rmgui_rect_t r = spec->rect;
    const char *text = g.specimen_text[slot];
    spec_purpose_t purpose = g.specimen_meta[slot].purpose;

    switch (spec->class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        rmgui_button_paint(fb, &g.font, rs, r, node->clip, text);
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        rmgui_dropdown_paint(fb, &g.font, rs, r, node->clip,
                             DROPDOWN_LABELS[g.dropdown.selected]);
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        /* One slider painted twice over the same value: plain above, with
         * detent notches below. */
        rmgui_slider_paint(fb, rs, top_half(r), node->clip, &g.slider, NULL, 0);
        rmgui_slider_paint(fb, rs, bottom_half(r), node->clip, &g.slider,
                           DETENTS, sizeof DETENTS / sizeof DETENTS[0]);
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        rmgui_choice_paint(fb, &g.font, rs, r, node->clip,
                           purpose == SPEC_RADIO ? RMGUI_CHOICE_KIND_RADIO
                                                 : RMGUI_CHOICE_KIND_CHECK,
                           text);
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        rmgui_list_row_paint(fb, &g.font, rs, r, node->clip, text);
        break;
    case RMGUI_STYLE_CLASS_FIELD:
        paint_entry(node, rs, &g.field_entry, &g.field_layout,
                    (g.field_entry.states & RMGUI_STYLE_STATE_FOCUSED) != 0);
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU: {
        /* Each action in its own state set: Copy carries the live set, the
         * others what the menu element reports for them (Paste DISABLED). */
        rmgui_style_resolved_t menu;
        rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT];
        int action;
        if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_STATE_NORMAL,
                    &menu) != 0)
            break;
        for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action) {
            if (action == RMGUI_CONTEXT_MENU_ACTION_COPY)
                actions[action] = *rs;
            else if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU,
                             rmgui_context_menu_states(
                                 &g.menu, (rmgui_context_menu_action_t)action),
                             &actions[action]) != 0)
                actions[action] = menu;
        }
        rmgui_context_menu_paint(fb, &g.font, &menu, actions, r, node->clip);
        break;
    }
    case RMGUI_STYLE_CLASS_TAB:
        rmgui_tab_paint(fb, &g.font, rs, r, node->clip, text);
        break;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
    default:
        if (g.frame_chrome_valid)
            rmgui_window_frame_paint(fb, &g.font, rs, &g.frame_chrome, node->clip,
                                     "Example window");
        break;
    }
}

/* The panel under the three-tab strip, naming the tab that selects it. */
void class_paint_panel(const rmgui_layout_snapshot_node_t *node,
                       const rmgui_style_snapshot_t *style)
{
    rmgui_style_resolved_t rs;
    char line[RMGUI_SHOWCASE_LABEL_CAP];
    size_t selected = g.panel_tabs.selected < (size_t)PANEL_TABS
                          ? g.panel_tabs.selected : 0;

    if (resolve(RMGUI_STYLE_CLASS_FIELD, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    rmgui_paint_box(&g.fb, node->rect, &rs);
    (void)snprintf(line, sizeof line, "panel of the \"%s\" tab",
                   PANEL_LABELS[selected]);
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip,
                     node->rect.x + rs.pad_x + rs.border_w,
                     node->rect.y + rs.pad_y + rs.border_w, line, strlen(line),
                     rs.font_px, style->colors.text);
}

/* The eight class pages share one body builder; their exhibits are the
 * specimens above, painted and routed by the page frame. */
const page_hooks_t CLASS_PAGE = {add_class_body, NULL, NULL, NULL, NULL};
