/*
 * rmgui_showcase_classes.c — the class pages: one live element of each style
 * class with its state-set label, DISABLED toggle and emitted values, the
 * per-class extras that make the class testable (the dropdown's popup and a
 * list, the radio group, the tab strip over its panel, the field's sample
 * loader, the desktop preview), the readout panel that names what each
 * element measured, reported and was painted with, what the page does with
 * each input result, and the painters. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_topics.h"

#include <stdarg.h>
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
static const rmgui_context_menu_item_t MENU_ITEMS[] = {
    {"Cut", RMGUI_CONTEXT_MENU_ACTION_CUT, 0, 0},
    {"Copy", RMGUI_CONTEXT_MENU_ACTION_COPY, 0, 0},
    {"Paste", RMGUI_CONTEXT_MENU_ACTION_PASTE, 1, 0},
    {"Select all", RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL, 0, 1}
};

/* Exhibit cells of the class pages. The desktop preview's own cells start at
 * DESKTOP_CELL_FIRST (rmgui_showcase_desktop.c paints them). */
enum { CELL_ADOPT = 1, CELL_GLYPHS = 2, DESKTOP_CELL_FIRST = 1000 };

/* The panel strip's tabs and panels: tab i is node node_id(TAG_CELL,
 * PANEL_TAB_BASE + i), the panel it selects node_id(TAG_PANEL,
 * PANEL_TAB_BASE + i), which is also where ENTER sends the focus. Specimen
 * slots stay below RMGUI_SHOWCASE_MAX_SPECIMENS, so the ids never meet. */
#define PANEL_TAB_BASE 64u
typedef char rmgui_panel_ids_clear_specimen_slots[
    RMGUI_SHOWCASE_MAX_SPECIMENS <= (int)PANEL_TAB_BASE ? 1 : -1];

static const char WRAP_LABEL[] = "Wrap when the maximum width is breached";
static const char WINDOW_TITLE[] = "Example window";
/* What `Load sample` adopts: longer than one row of the field, so it wraps
 * and the field grows to the rows it takes. */
static const char FIELD_SAMPLE[] =
    "A sample longer than one row: it wraps, and the field grows.";
typedef char rmgui_field_sample_fits[
    sizeof FIELD_SAMPLE <= FIELD_TEXT_CAP ? 1 : -1];

/* The live field is a message composer: a hint while it is empty, an
 * emoji inserter and an attach button leading the text, and SEND trailing
 * it once there is text to send. */
static const char FIELD_HINT[] = "Type a message...";
static const char FIELD_SMILEY[] = ":) ";
enum { FIELD_ACTION_SMILEY, FIELD_ACTION_ATTACH, FIELD_ACTION_SEND, FIELD_ACTIONS };
static const rmgui_field_action_t FIELD_ACTION_ROWS[FIELD_ACTIONS] = {
    {":)", RMGUI_FIELD_SLOT_LEAD, 0},
    {"+", RMGUI_FIELD_SLOT_LEAD, 0},
    {"SEND", RMGUI_FIELD_SLOT_TRAIL, 1}};
static const rmgui_field_actions_t FIELD_ACTION_TABLE = {FIELD_ACTION_ROWS, FIELD_ACTIONS};

/*
 * Page-local state of the class exhibits. Nodes are indices of the current
 * tree (rewritten by every build); the rest is what the readouts report.
 */
static struct {
    rmgui_button_t adopt;         /* the FIELD page's `Load sample` button */
    rmgui_button_t glyphs;        /* the FIELD page's glyph-motion mode button */
    size_t adopt_node, glyphs_node, wrap_node, panel_strip_node;
    int window_minimized;         /* the live window shows its title bar only */
    int window_action;            /* last ACTION control, -1 none */
    int menu_action;              /* last picked action, -1 none */
    /* The CONTEXT_MENU page's live menu is either docked in the live row or,
     * after a right click, a POPUP layer placed at menu_x,menu_y (device
     * px). menu_return_focus is the node id that held the focus when it
     * opened (0: none). While menu_focus_pending, the next build hands the
     * focus to menu_focus (0: none) instead of keeping what held it. */
    int menu_open;
    int menu_x, menu_y;
    uint64_t menu_return_focus;
    int menu_focus_pending;
    uint64_t menu_focus;
    int tab_focus_mode;           /* last rmgui_tab_select mode, -1 none */
    uint64_t tab_focus_target;    /* where that select sent the focus */
    uint64_t enter_focus;         /* focus the next build hands to the panel */
    /* The live slider's painted value glides to g.slider.value after a key
     * or a track press, from glide_from (in value * GLIDE_Q) along `glide`;
     * a finished glide paints the value itself. */
    rmgui_motion_tween_t glide;
    int32_t glide_from;
} ex;

/* The glide's resolution (steps per slider value) and length. */
#define GLIDE_Q 1024
#define GLIDE_MS 140u

/* Where the live slider's thumb is painted, in value * GLIDE_Q. */
static int32_t glide_value(void)
{
    return SHOW(rmgui_motion_mix)(
        ex.glide_from, g.slider.value * GLIDE_Q,
        SHOW(rmgui_motion_ease)(ex.glide.ease, ex.glide.elapsed_ms, ex.glide.duration_ms));
}

rmgui_slider_t slider_shown(void)
{
    rmgui_slider_t shown = g.slider;
    shown.minimum = g.slider.minimum * GLIDE_Q;
    shown.maximum = g.slider.maximum * GLIDE_Q;
    shown.value = glide_value();
    return shown;
}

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
    case RMGUI_STYLE_CLASS_CHOICE:
        return &g.check.states;
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        return &g.field_entry.states;
    case RMGUI_STYLE_CLASS_TAB:
        return &g.live_tab.states;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        return &g.menu.states;
    case RMGUI_STYLE_CLASS_WINDOW:
        return &g.frame.states;
    case RMGUI_STYLE_CLASS_LIST_ROW:
    case RMGUI_STYLE_CLASS_COUNT:
    default:
        return NULL;
    }
}

/* The toggle also disables the DROPDOWN page's list, so LIST_ROW, which
 * has no page of its own, shows DISABLED too. */
void apply_live_disabled(void)
{
    uint8_t *states = live_element_states();
    unsigned bit = g.live_disabled ? RMGUI_STYLE_STATE_DISABLED : 0u;
    if (states == NULL)
        return;
    *states = (uint8_t)((*states & ~(unsigned)RMGUI_STYLE_STATE_DISABLED) | bit);
    if (states == &g.dropdown.states)
        g.list.state.states = (uint8_t)((g.list.state.states &
                                        ~(unsigned)RMGUI_STYLE_STATE_DISABLED) | bit);
}

/* The panel strip, keeping its selection: each tab names its own panel,
 * which is also the panel's first focus target. */
static int init_panel_tabs(void)
{
    static rmgui_tab_item_t items[PANEL_TABS];
    static uint64_t saved[PANEL_TABS];
    static uint8_t disabled[PANEL_TABS];
    size_t i;
    for (i = 0; i < PANEL_TABS; ++i) {
        items[i].tab_id = node_id(TAG_CELL, PANEL_TAB_BASE + (unsigned)i);
        items[i].panel_id = node_id(TAG_PANEL, PANEL_TAB_BASE + (unsigned)i);
        items[i].first_focus = items[i].panel_id;
    }
    return SHOW(rmgui_tab_init)(&g.panel_tabs, items, PANEL_TABS, saved, disabled, PANEL_TABS,
                                g.panel_tabs.selected < PANEL_TABS
                                    ? g.panel_tabs.selected : 0);
}

/* The elements a page shows start with no pointer, focus or press on them.
 * The values that outlive a page (slider value, radio choice, dropdown
 * option, list row, panel tab, field text, glyph-motion mode, activation
 * count) are kept; the checkbox and the dropdown's popup start unchecked and
 * closed, the window restored, and the field is bound afresh to its buffer
 * (caret at the end, no selection, no state, no glyph motion). */
void reset_live_elements(void)
{
    static uint8_t check_selected[1], density_selected[RADIO_OPTIONS];
    size_t density = g.density.selected && g.density.selected[1] ? 1u : 0u;
    check_selected[0] = 0;
    density_selected[0] = density == 0;
    density_selected[1] = density == 1;

    memset(&g.button, 0, sizeof g.button);
    memset(&g.frame, 0, sizeof g.frame);
    memset(&ex.adopt, 0, sizeof ex.adopt);
    memset(&ex.glyphs, 0, sizeof ex.glyphs);
    ex.window_minimized = 0;
    ex.window_action = -1;
    ex.menu_action = -1;
    ex.menu_open = 0;
    ex.menu_focus_pending = 0;
    ex.tab_focus_mode = -1;
    ex.tab_focus_target = 0;
    ex.enter_focus = 0;
    ex.glide = (rmgui_motion_tween_t){0, 0, RMGUI_MOTION_EASE_OUT_QUAD};
    (void)SHOW(rmgui_slider_init)(&g.slider, 0, SLIDER_MAX, g.slider.value);
    (void)SHOW(rmgui_choice_init)(&g.check, RMGUI_CHOICE_KIND_CHECK, 1, check_selected, 1);
    (void)SHOW(rmgui_choice_init)(&g.density, RMGUI_CHOICE_KIND_RADIO,
                                  RADIO_OPTIONS, density_selected, RADIO_OPTIONS);
    (void)SHOW(rmgui_dropdown_init)(&g.dropdown, DROPDOWN_OPTIONS,
                                    DROPDOWN_OPTIONS,
                                    g.dropdown.selected < DROPDOWN_OPTIONS
                                        ? g.dropdown.selected : 0);
    g.list.labels = LIST_LABELS;
    (void)SHOW(rmgui_list_row_init)(&g.list.state, LIST_ROWS,
                                    g.list.state.selected < LIST_ROWS ? g.list.state.selected : 0);
    (void)SHOW(rmgui_context_menu_init)(&g.menu, MENU_ITEMS,
                                        RMGUI_CONTEXT_MENU_ACTION_COUNT);
    (void)init_strip(&g.live_tab, TAG_CELL, 96u, 1, 0);
    (void)init_panel_tabs();
    (void)init_group_tabs();
    (void)SHOW(rmgui_field_bind)(&g.field_entry, g.field_text,
                                 sizeof g.field_text - 1u);
    g.field_entry.hint = FIELD_HINT;
    g.field_entry.multiline = 1;
    g.field_entry.actions = &FIELD_ACTION_TABLE;
    memset(&g.field_layout, 0, sizeof g.field_layout);
    memset(&g.field_glyphs, 0, sizeof g.field_glyphs);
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
 * There is no `padding_x`/`padding_y` here on purpose. A specimen's padding is not a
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
    uint64_t id; /* 0: node_id(TAG_CELL, slot) */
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
     * padding_x reaches the kernel's measure here and grows the element. */
    if (resolve(decl->class_id, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    inset = rmgui_paint_face_inset(decl->class_id, &rs);
    cell = node_new(decl->id != 0 ? decl->id : node_id(TAG_CELL, (unsigned)slot),
                    decl->kind);
    cell.preferred_w = decl->preferred_w;
    cell.preferred_h = decl->preferred_h;
    cell.min_w = decl->min_w;
    cell.min_h = decl->min_h;
    cell.flex = (unsigned)decl->flex;
    cell.pad_l = cell.pad_r = inset.x;
    cell.pad_t = cell.pad_b = inset.y;
    cell.focusable = decl->focusable ? 1u : 0u;
    cell.overflow = decl->overflow;
    cell.font_px = body_px();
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

/* The CHART class's static specimen on the CHARTS page (see
 * rmgui_showcase_internal.h): the class has no class page of its own, so
 * its page's build declares the specimen beside the readout. */
int add_chart_specimen(int parent, int w, int h)
{
    specimen_decl_t decl;

    memset(&decl, 0, sizeof decl);
    decl.class_id = RMGUI_STYLE_CLASS_CHART;
    decl.purpose = SPEC_STATIC;
    decl.kind = RMGUI_LAYOUT_NODE_KIND_FIXED;
    decl.preferred_w = w;
    decl.preferred_h = h;
    return add_specimen(parent, &decl, NULL) != 0 ? -1 : 0;
}

int add_painted_specimen(int parent, rmgui_layout_node_t *node, int cell,
                         rmgui_style_class_t class_id, size_t *out_index)
{
    rmgui_style_resolved_t rs;
    rmgui_paint_inset_t face;
    rmgui_specimen_t *spec;
    size_t index;
    int slot = g.specimen_count;

    if (slot >= RMGUI_SHOWCASE_MAX_SPECIMENS ||
        resolve(class_id, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    face = rmgui_paint_face_inset(class_id, &rs);
    node->pad_l = node->pad_r = face.x;
    node->pad_t = node->pad_b = face.y;
    if (exhibit_node(node, parent, cell, &index) != 0)
        return -1;
    spec = &g.specimens[slot];
    memset(spec, 0, sizeof *spec);
    spec->page = g.page;
    spec->style_specimen = 1;
    spec->class_id = class_id;
    spec->exposure = CLASSES[class_id].exposure;
    spec->library_painter = CLASSES[class_id].library_painter;
    (void)snprintf(spec->label, sizeof spec->label, "%s %s",
                   CLASSES[class_id].name, exposure_name(spec->exposure));
    (void)snprintf(spec->owner, sizeof spec->owner, "%s", CLASSES[class_id].owner);
    g.specimen_nodes[slot] = index;
    g.specimen_meta[slot].purpose = SPEC_STATIC;
    g.specimen_meta[slot].index = cell;
    ++g.specimen_count;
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
    return rmgui_font_measure(&g.font, name, strlen(name), body_px()) + dpx(8);
}

/* 1 while the CONTEXT_MENU page's live menu is open as a popup rather than
 * docked in its live row. */
static int menu_is_popped(void)
{
    return page_is_class(g.page) &&
           page_class(g.page) == RMGUI_STYLE_CLASS_CONTEXT_MENU && ex.menu_open;
}

/* The live element of one page, with the state-set label and the DISABLED
 * toggle beside it. A popped menu leaves an empty cell of its own size in
 * the row, so the row does not re-place while it is open. */
static int add_live_row(int parent, const specimen_decl_t *live)
{
    rmgui_layout_node_t row = node_new(node_id(TAG_ROW, 0), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t label = node_new(node_id(TAG_LABEL, 1u), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t toggle = node_new(node_id(TAG_TOGGLE, 0), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_layout_node_t dock = node_new(node_id(TAG_LABEL, 2u), RMGUI_LAYOUT_NODE_KIND_FIXED);
    size_t row_index = 0;
    size_t index = 0;

    row.gap = dpx(MARGIN);
    row.align = RMGUI_LAYOUT_ALIGN_CENTER;
    if (node_append(&row, parent, &row_index) != 0)
        return -1;
    dock.preferred_w = live->preferred_w;
    dock.preferred_h = live->preferred_h;
    if (menu_is_popped() ? node_append(&dock, (int)row_index, NULL) != 0
                         : add_specimen((int)row_index, live, NULL) != 0)
        return -1;
    label.preferred_w = state_label_width();
    label.preferred_h = rmgui_font_line_height(body_px());
    if (node_append(&label, (int)row_index, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_STATE_LABEL;
    toggle.preferred_w = dpx(TOGGLE_W);
    toggle.preferred_h = dpx(TOGGLE_H);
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
    band.preferred_h = EMIT_LINES * rmgui_font_line_height(body_px()) + dpx(4);
    if (node_append(&band, parent, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_EMIT;
    return 0;
}

/* A column of the WINDOW_FRAME page's readout-and-desktop row, laid out
 * like the sheet. Columns share one flex basis, so they split the width in
 * the ratio of their `flex` whatever their content's intrinsic width. */
static int add_column(int parent, unsigned serial, int flex, size_t *out_index)
{
    rmgui_layout_node_t column = node_new(node_id(TAG_PANEL, 8u + serial),
                                          RMGUI_LAYOUT_NODE_KIND_VBOX);
    column.gap = dpx(ROW_GAP);
    column.flex = flex;
    column.preferred_w = dpx(FLEX_BASIS_W);
    column.min_w = 0;
    column.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    return node_append(&column, parent, out_index);
}

/* Readout lines each class page paints below its three common lines (the
 * page's classes, the state legend, the live state-set name). */
static int readout_class_lines(rmgui_style_class_t class_id)
{
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
    case RMGUI_STYLE_CLASS_SLIDER:
    case RMGUI_STYLE_CLASS_CHOICE:
    case RMGUI_STYLE_CLASS_WINDOW:
        return 3;
    case RMGUI_STYLE_CLASS_DROPDOWN:
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
    case RMGUI_STYLE_CLASS_TAB:
        return 4;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        return 6;
    case RMGUI_STYLE_CLASS_LIST_ROW:
    case RMGUI_STYLE_CLASS_COUNT:
    default:
        return 0;
    }
}
#define READOUT_COMMON_LINES 3

/* The readout panel: a FIELD-faced box as tall as its lines. */
static int add_readout(int parent, rmgui_style_class_t class_id)
{
    rmgui_layout_node_t panel = node_new(node_id(TAG_EXHIBIT, CLASS_READOUT_CELL),
                                         RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_style_resolved_t rs;
    rmgui_paint_inset_t inset;

    if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, &rs);
    panel.preferred_h = (READOUT_COMMON_LINES + readout_class_lines(class_id)) *
                            rmgui_font_line_height(body_px()) +
                        2 * inset.y;
    return exhibit_node(&panel, parent, CLASS_READOUT_CELL, NULL);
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
    box.gap = dpx(2);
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
        /* Each row declared at the height the element measures its label. */
        decl.preferred_h =
            SHOW(rmgui_list_row_measure)(&g.font, &rs, LIST_LABELS[i]).h;
        decl.min_w = dpx(220);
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
    uint32_t handle = 0;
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
    popup.preferred_h = DROPDOWN_OPTIONS * rs.min_height + 2;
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
        decl.preferred_h = rs.min_height;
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
    row.gap = dpx(MARGIN);
    row.align = RMGUI_LAYOUT_ALIGN_CENTER;
    if (node_append(&row, parent, &row_index) != 0)
        return -1;
    for (i = 0; i < RADIO_OPTIONS; ++i) {
        specimen_decl_t decl;
        memset(&decl, 0, sizeof decl);
        decl.class_id = RMGUI_STYLE_CLASS_CHOICE;
        decl.purpose = SPEC_RADIO;
        decl.index = i;
        decl.text = DENSITY_LABELS[i];
        decl.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        decl.preferred_w =
            SHOW(rmgui_choice_measure)(&g.font, rs, g.scale_percent, DENSITY_LABELS[i]).w;
        decl.min_h = rs->min_height;
        decl.focusable = 1;
        if (add_specimen((int)row_index, &decl, NULL) != 0)
            return -1;
    }
    return 0;
}

static int add_tab_extras(int parent, const rmgui_style_resolved_t *rs)
{
    rmgui_layout_node_t strip = node_new(node_id(TAG_STRIP, 2u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t panel =
        node_new(SHOW(rmgui_tab_panel)(&g.panel_tabs), RMGUI_LAYOUT_NODE_KIND_FIXED);
    size_t strip_index = 0;
    size_t index = 0;
    int i;

    if (add_paragraph(parent,
                      text_slot(NULL,
                                "Three tabs over one panel, selected by "
                                "click (focus KEEP) or by Left/Right through "
                                "rmgui_tab_input; Enter on a tab selects it "
                                "with ENTER_PANEL and focus moves into its "
                                "panel. The shelf rule under the strip and "
                                "the selected tab's missing bottom edge make "
                                "a row of tabs read as tabs."),
                      -1, 1, 0, 0) != 0)
        return -1;
    strip.gap = rs->gap;
    strip.preferred_h = rs->min_height;
    if (node_append(&strip, parent, &strip_index) != 0)
        return -1;
    ex.panel_strip_node = strip_index;
    for (i = 0; i < PANEL_TABS; ++i) {
        specimen_decl_t decl;
        memset(&decl, 0, sizeof decl);
        decl.class_id = RMGUI_STYLE_CLASS_TAB;
        decl.purpose = SPEC_PANEL_TAB;
        decl.index = i;
        decl.id = g.panel_tabs.items[i].tab_id;
        decl.text = PANEL_LABELS[i];
        decl.kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        /* No width is declared: the label is the content, and the kernel
         * adds the tab face's padding around it. Hand-adding
         * `2 * padding_x + 2` here is what used to make the element's size and
         * the painter's content box two different statements of one box. */
        decl.preferred_h = rs->min_height;
        decl.focusable = 1;
        if (add_specimen((int)strip_index, &decl, NULL) != 0)
            return -1;
    }
    /* The selected tab's panel, and the first focus target of that tab. */
    panel.preferred_h = 2 * rmgui_font_line_height(body_px()) + dpx(12);
    panel.focusable = 1;
    if (node_append(&panel, parent, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_PANEL;
    /* Enter selected a tab with ENTER_PANEL: the focus lands in the panel
     * this build declared. */
    if (ex.enter_focus != 0) {
        g.focus_id = ex.enter_focus;
        ex.enter_focus = 0;
    }
    return 0;
}

/* The label of the FIELD page's glyph-motion button: the mode it shows. */
static const char *glyphs_label(void)
{
    return g.field_glyph_mode == RMGUI_FIELD_GLYPHS_LAND ? "Glyphs: land" : "Glyphs: wipe";
}

/* The FIELD page's buttons: `Load sample` adopts a text longer than a row;
 * `Glyphs` switches the live field's glyph motion between WIPE and LAND. */
static int add_field_buttons(int parent)
{
    rmgui_layout_node_t button = node_new(node_id(TAG_EXHIBIT, CELL_ADOPT),
                                          RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;
    rmgui_paint_inset_t inset;
    rmgui_layout_node_t row = node_new(node_id(TAG_ROW, 3u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    size_t row_index = 0;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_BUTTON, &rs);
    row.gap = dpx(MARGIN);
    row.align = RMGUI_LAYOUT_ALIGN_CENTER;
    if (node_append(&row, parent, &row_index) != 0)
        return -1;
    button.pad_l = button.pad_r = inset.x;
    button.pad_t = button.pad_b = inset.y;
    button.focusable = 1;
    button.font_px = body_px();
    button.text = "Load sample";
    if (exhibit_node(&button, (int)row_index, CELL_ADOPT, &ex.adopt_node) != 0)
        return -1;
    button.id = node_id(TAG_EXHIBIT, CELL_GLYPHS);
    button.text = glyphs_label();
    return exhibit_node(&button, (int)row_index, CELL_GLYPHS, &ex.glyphs_node);
}

/* The live element's declaration for the page's class. */
static int declare_live(rmgui_style_class_t class_id,
                        const rmgui_style_resolved_t *rs,
                        specimen_decl_t *live)
{
    memset(live, 0, sizeof *live);
    live->class_id = class_id;
    live->purpose = SPEC_LIVE;
    live->focusable = 1;
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        /* Intrinsic on both axes: add_specimen declares the button face's
         * content inset (the declaration's padding plus the one-pixel
         * stroke) as the node's padding, so pad 0 hugs the text
         * and a larger pad GROWS the element around it. */
        live->kind = RMGUI_LAYOUT_NODE_KIND_BUTTON;
        live->text = "Submit";
        return 0;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        live->kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live->text = DROPDOWN_LABELS[g.dropdown.selected];
        live->preferred_h = rs->min_height;
        live->min_w = SHOW(rmgui_dropdown_measure)(&g.font, rs, DROPDOWN_LABELS,
                                                   DROPDOWN_OPTIONS).w;
        return 0;
    case RMGUI_STYLE_CLASS_SLIDER: {
        /* Two sliders stacked, each at least the element's own minimum. */
        rmgui_size_t min = SHOW(rmgui_slider_measure)(rs);
        live->kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live->preferred_w = dpx(260);
        live->preferred_h = 2 * (rs->thumb_width + dpx(6));
        live->min_w = min.w;
        live->min_h = 2 * min.h;
        return 0;
    }
    case RMGUI_STYLE_CLASS_CHOICE:
        live->kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live->text = "Enabled";
        live->preferred_w = SHOW(rmgui_choice_measure)(
            &g.font, rs, g.scale_percent, live->text).w;
        live->min_h = rs->min_height;
        return 0;
    case RMGUI_STYLE_CLASS_TEXT_FIELD: {
        /* Its height follows the rows its text wrapped to in the layout
         * the last frame left: field_regrow rebuilds when that changes. */
        rmgui_field_metrics_t metrics = entry_metrics(rs, &g.field_entry);
        rmgui_size_t size = SHOW(rmgui_field_measure)(rs, &metrics, &g.field_entry,
                                                      &g.field_layout);
        live->kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live->preferred_w = dpx(260);
        live->min_w = size.w;
        live->preferred_h = size.h;
        return 0;
    }
    case RMGUI_STYLE_CLASS_TAB:
        live->kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live->text = "Live tab";
        /* Intrinsic width: the label plus the tab face's padding, added by
         * the kernel rather than by this call site. */
        live->preferred_h = rs->min_height;
        return 0;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU: {
        rmgui_size_t size = SHOW(rmgui_context_menu_measure)(&g.menu, rs);
        live->kind = RMGUI_LAYOUT_NODE_KIND_SELECTABLE;
        live->text = "Copy";
        live->preferred_w = size.w;
        live->preferred_h = size.h;
        return 0;
    }
    case RMGUI_STYLE_CLASS_WINDOW: {
        /* Flexible, so the window re-places with the sheet instead of being
         * a fixed cell the viewport can outgrow. Minimized, the cell holds
         * the smallest frame the chrome accepts: its title bar. */
        int title_w = rmgui_font_measure(&g.font, WINDOW_TITLE,
                                         sizeof WINDOW_TITLE - 1u, rs->font_px);
        rmgui_size_t none = {0, 0};
        live->kind = RMGUI_LAYOUT_NODE_KIND_FIXED;
        live->text = WINDOW_TITLE;
        live->preferred_h =
            ex.window_minimized
                ? showcase_window_measure(rs, title_w, none, FRAME_FLAGS_STANDARD).h +
                      dpx(8)
                : dpx(FRAME_CELL_H);
        live->min_w = dpx(240);
        live->flex = 1;
        return 0;
    }
    case RMGUI_STYLE_CLASS_LIST_ROW:
    case RMGUI_STYLE_CLASS_COUNT:
    default:
        return -1;
    }
}

/* What each class page shows under its live row and emitted values. */
static int add_class_extras(int parent, rmgui_style_class_t class_id,
                            const rmgui_style_resolved_t *rs, size_t live_node)
{
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON: {
        specimen_decl_t wrap;
        if (add_paragraph(parent,
                          text_slot(NULL,
                                    "A second button with max_w = %d and "
                                    "RMGUI_LAYOUT_OVERFLOW_WRAP: content that would "
                                    "breach the maximum wraps inside it, "
                                    "and the painter draws the "
                                    "lines the kernel measured. The "
                                    "readout sets rmgui_button_measure "
                                    "beside the arranged size.",
                                    dpx(WRAP_BUTTON_MAX_W)),
                          -1, 1, 0, 0) != 0)
            return -1;
        memset(&wrap, 0, sizeof wrap);
        wrap.class_id = RMGUI_STYLE_CLASS_BUTTON;
        wrap.purpose = SPEC_STATIC;
        wrap.kind = RMGUI_LAYOUT_NODE_KIND_BUTTON;
        wrap.text = WRAP_LABEL;
        wrap.max_w = dpx(WRAP_BUTTON_MAX_W);
        wrap.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
        return add_specimen(parent, &wrap, &ex.wrap_node);
    }
    case RMGUI_STYLE_CLASS_DROPDOWN:
        if (add_dropdown_extras(parent) != 0)
            return -1;
        if (g.dropdown.open &&
            add_dropdown_popup((int)g.root, live_node) != 0)
            return -1;
        return 0;
    case RMGUI_STYLE_CLASS_SLIDER:
        return add_paragraph(parent,
                             text_slot(NULL,
                                       "Press and drag the cell, or use the "
                                       "arrows, Page Up/Down, Home and End: "
                                       "the integer slider above takes 0..%d "
                                       "and the range slider below shows the "
                                       "same value with two detents; its "
                                       "thumb rect is outlined. Every change "
                                       "is emitted.",
                                       SLIDER_MAX),
                             -1, 1, 0, 0);
    case RMGUI_STYLE_CLASS_CHOICE:
        return add_radio_extras(parent, rs);
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        if (add_paragraph(parent,
                          text_slot(NULL,
                                    "A live message composer bound to a %d-byte "
                                    "buffer through rmgui_field_bind: the hint "
                                    "shows while it is empty, Enter breaks the "
                                    "line, Up/Down move between rows and the "
                                    "field grows to %d rows. :) inserts at the "
                                    "caret, + is an action, SEND appears with "
                                    "text and submits it. Load sample adopts "
                                    "a longer text. Typed glyphs wipe in or "
                                    "land (the Glyphs button); deleted ones "
                                    "wipe out.",
                                    (int)FIELD_TEXT_CAP - 1, FIELD_MAX_ROWS),
                          -1, 1, 0, 0) != 0)
            return -1;
        return add_field_buttons(parent);
    case RMGUI_STYLE_CLASS_TAB:
        return add_tab_extras(parent, rs);
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        if (add_paragraph(parent,
                          text_slot(NULL, "Right-click anywhere on this page: "
                                          "the menu opens at the pointer."),
                          -1, 0, 0, 0) != 0)
            return -1;
        return add_paragraph(
            parent,
            text_slot(NULL,
                      "Cut, Copy, Paste and Select all, in a POPUP layer "
                      "placed CORNER_AT_POINTER, the corner that fits at the "
                      "pointer: Up/Down "
                      "and Enter or a click pick, Escape or a click outside "
                      "close. Copy shows the live state set; Paste is "
                      "disabled."),
            -1, 1, 0, 0);
    case RMGUI_STYLE_CLASS_WINDOW:
        return add_paragraph(parent,
                             text_slot(NULL,
                                       "One window by "
                                       "rmgui_window_frame_arrange and "
                                       "rmgui_window_frame_paint: minimize "
                                       "collapses it to its title bar. "
                                       "Below, window frames by kind and "
                                       "control set: drag a title or an "
                                       "edge, a press raises, LEGACY, "
                                       "EXPERIENCE and LION pick the control "
                                       "layout, REOPEN restores closed and "
                                       "minimized windows."),
                             -1, 1, 0, 0);
    case RMGUI_STYLE_CLASS_LIST_ROW:
    case RMGUI_STYLE_CLASS_COUNT:
    default:
        return -1;
    }
}

/*
 * The popped live menu: a POPUP layer, an overlay child of the page's LAYER
 * root placed CORNER_AT_POINTER at the right click (the corner that fits
 * goes at the pointer; the kernel clamps it into the layer only when neither
 * side fits), holding the live specimen. The focus the open or the close
 * decided replaces the one remember_focus kept.
 */
static int add_menu_popup(const specimen_decl_t *live)
{
    rmgui_layout_overlay_t overlay;
    rmgui_layout_node_t popup = node_new(node_id(TAG_OVERLAY, 1u), RMGUI_LAYOUT_NODE_KIND_VBOX);
    uint32_t handle = 0;
    size_t popup_index = 0;
    size_t live_index = 0;

    memset(&overlay, 0, sizeof overlay);
    overlay.id = popup.id;
    overlay.mode = RMGUI_LAYOUT_OVERLAY_MODE_POPUP;
    overlay.placement = RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER;
    overlay.pointer_x = ex.menu_x;
    overlay.pointer_y = ex.menu_y;
    if (rmgui_layout_overlay_declare(&g.kernel, &overlay, &handle) != 0)
        return -1;
    popup.overlay = handle;
    popup.preferred_w = live->preferred_w;
    popup.preferred_h = live->preferred_h;
    if (node_append(&popup, (int)g.root, &popup_index) != 0 ||
        add_specimen((int)popup_index, live, &live_index) != 0)
        return -1;
    if (ex.menu_focus_pending)
        ex.menu_focus = node_declared(live_index).id;
    return 0;
}

/*
 * The live row and its emitted values, the class's extras, then the readout
 * panel; the WINDOW_FRAME page sets the readouts beside the desktop, which
 * takes two thirds of the width and the rest of the sheet's height.
 */
static int add_class_body(int sheet)
{
    rmgui_style_class_t class_id = page_class(g.page);
    rmgui_style_resolved_t rs;
    specimen_decl_t live;
    rmgui_layout_node_t lower = node_new(node_id(TAG_ROW, 4u),
                                         RMGUI_LAYOUT_NODE_KIND_HBOX);
    size_t lower_index = 0;
    size_t left = 0;
    size_t right = 0;

    if (resolve(class_id, RMGUI_STYLE_STATE_NORMAL, &rs) != 0 ||
        declare_live(class_id, &rs, &live) != 0 ||
        add_live_row(sheet, &live) != 0 || add_emit_band(sheet) != 0 ||
        add_class_extras(sheet, class_id, &rs,
                         g.live_specimen >= 0 ? g.specimen_nodes[g.live_specimen]
                                              : 0u) != 0 ||
        (menu_is_popped() && add_menu_popup(&live) != 0))
        return -1;
    if (ex.menu_focus_pending) {
        g.focus_id = ex.menu_focus;
        ex.menu_focus_pending = 0;
    }
    if (class_id != RMGUI_STYLE_CLASS_WINDOW)
        return add_readout(sheet, class_id);
    lower.gap = dpx(MARGIN);
    lower.flex = 1;
    lower.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&lower, sheet, &lower_index) != 0 ||
        add_column((int)lower_index, 0, 1, &left) != 0 ||
        add_readout((int)left, class_id) != 0 ||
        add_column((int)lower_index, 1, 2, &right) != 0)
        return -1;
    return desktop_build((int)left, (int)right);
}

/* ----------------------------------------------------------- delivery */

rmgui_style_class_t live_class(void)
{
    return g.live_specimen >= 0 ? g.specimens[g.live_specimen].class_id
                                : RMGUI_STYLE_CLASS_COUNT;
}

const char *live_field_text(void)
{
    static char line[2 * FIELD_TEXT_CAP];
    size_t in = 0, out = 0;

    for (; in < g.field_entry.length && g.field_text[in] != '\0'; ++in) {
        char c = g.field_text[in];
        if (c == '\n' || c == '\\') {
            line[out++] = '\\';
            c = c == '\n' ? 'n' : '\\';
        }
        line[out++] = c;
    }
    line[out] = '\0';
    return line;
}

/* Bring the live field's layout up to its arranged rect: 0 with the
 * resolved record, metrics and rect it used; -1 when no live field is laid
 * out. */
static int field_sync(rmgui_style_resolved_t *rs, rmgui_field_metrics_t *metrics,
                      rmgui_rect_t *rect)
{
    if (g.live_specimen < 0 || live_class() != RMGUI_STYLE_CLASS_TEXT_FIELD ||
        resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, live_states(), rs) != 0)
        return -1;
    *rect = node_rect(g.specimen_nodes[g.live_specimen]);
    *metrics = entry_metrics(rs, &g.field_entry);
    return SHOW(rmgui_field_layout)(&g.field_entry, metrics,
                                    rmgui_paint_content_box(
                                        *rect,
                                        rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, rs)),
                                    &g.field_layout);
}

/* After an edit of the live field: rebuild the tree when the height
 * rmgui_field_measure asks for is not the arranged one, so the node follows
 * the rows its text wraps to. */
static void field_regrow(void)
{
    rmgui_style_resolved_t rs;
    rmgui_field_metrics_t metrics;
    rmgui_rect_t rect;

    if (field_sync(&rs, &metrics, &rect) == 0 &&
        SHOW(rmgui_field_measure)(&rs, &metrics, &g.field_entry, &g.field_layout).h != rect.h)
        g.structure_dirty = 1;
}

static void field_changed(void)
{
    emit_value("change", "text=\"%s\"", live_field_text());
    field_regrow();
}

/* The composer's action `index`: SEND submits the text, :) inserts a smiley
 * at the caret (a change), + is emitted as the action it is. */
static void field_action(int index)
{
    switch (index) {
    case FIELD_ACTION_SEND:
        emit_value("submit", "text=\"%s\"", live_field_text());
        return;
    case FIELD_ACTION_SMILEY:
        if (SHOW(rmgui_field_insert)(&g.field_entry, FIELD_SMILEY, sizeof FIELD_SMILEY - 1u) > 0)
            field_changed();
        return;
    default:
        if (index >= 0 && index < FIELD_ACTIONS)
            emit_value("action", "value=%d label=\"%s\"", index, FIELD_ACTION_ROWS[index].label);
        return;
    }
}

static void damage_class_readout(void)
{
    size_t index;
    if (rmgui_layout_find(&g.kernel, node_id(TAG_EXHIBIT, CLASS_READOUT_CELL), &index) == 0)
        damage_rect(rmgui_rect_intersect(node_rect(index), node_clip(index)));
}

/* The live window's control ACTION: minimize collapses the window to its
 * title bar (a re-declared cell) or restores it; close is emitted. */
static void window_action(int control)
{
    if (ex.window_action != control) {
        ex.window_action = control;
        damage_class_readout();
    }
    if (control == RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE) {
        ex.window_minimized = !ex.window_minimized;
        g.structure_dirty = 1;
        emit_value("activate", "control=minimize minimized=%d",
                   ex.window_minimized);
    } else {
        emit_value("activate", "control=close");
    }
}

/* Closes the popped menu, which docks back in its row. A close the keyboard
 * or a pick made hands the focus back to what held it when the menu opened;
 * a press outside leaves the focus to the click it begins. */
static void close_menu(const rmgui_input_t *in)
{
    ex.menu_open = 0;
    ex.menu_focus_pending = in->kind != RMGUI_INPUT_KIND_POINTER_PRESS;
    ex.menu_focus = ex.menu_return_focus;
    g.structure_dirty = 1;
    emit_value("close", "at=%d,%d", ex.menu_x, ex.menu_y);
}

/* 1 when `in` dismisses a menu arranged at `rect`: Escape, or a press
 * outside it. A DISABLED menu reports neither, but a popped one must still
 * close. */
static int dismisses_menu(rmgui_rect_t rect, const rmgui_input_t *in)
{
    if (in->kind == RMGUI_INPUT_KIND_KEY)
        return in->u.key.key == RMGUI_INPUT_KEY_ESCAPE;
    return in->kind == RMGUI_INPUT_KIND_POINTER_PRESS &&
           !rect_contains(rect, in->u.pointer.x, in->u.pointer.y);
}

/* The live menu arranged at `rect`: a pick is emitted, and a pick or a
 * dismissal closes it when it is popped. Docked, it stays shown, so the
 * pointer resting on it hovers it again. */
static rmgui_input_result_t deliver_menu(rmgui_rect_t rect,
                                         const rmgui_input_t *in)
{
    rmgui_input_result_t r;
    rmgui_style_resolved_t rs;
    rmgui_input_t move;

    memset(&r, 0, sizeof r);
    if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return r;
    r = SHOW(rmgui_context_menu_input)(&g.menu, &rs, rect, in);
    if (r.kind == RMGUI_INPUT_RESULT_ACTION) {
        if (ex.menu_action != r.value) {
            ex.menu_action = r.value;
            damage_class_readout();
        }
        emit_value("activate", "action=%s",
                   SHOW(rmgui_context_menu_action_label)(
                       (rmgui_context_menu_action_t)r.value));
    }
    if (menu_is_popped()) {
        if (r.kind == RMGUI_INPUT_RESULT_ACTION || r.kind == RMGUI_INPUT_RESULT_CANCEL ||
            dismisses_menu(rect, in)) {
            if (in->kind == RMGUI_INPUT_KIND_KEY)
                r.consumed = 1;
            close_menu(in);
        }
        return r;
    }
    if (r.kind != RMGUI_INPUT_RESULT_ACTION && r.kind != RMGUI_INPUT_RESULT_CANCEL)
        return r;
    move = pointer_event(RMGUI_INPUT_KIND_POINTER_MOVE, g.pointer_x, g.pointer_y);
    if (g.pointer_inside)
        (void)rmgui_context_menu_input(&g.menu, &rs, rect, &move);
    return r;
}

/*
 * A right click on the CONTEXT_MENU page's body pops the live menu up at
 * (x, y), or moves it there when it is already open; one on the open menu
 * itself does nothing. The focus moves into the menu and returns to what
 * held it when the menu closes.
 */
static int class_context(int x, int y)
{
    int focused = focused_node();

    if (!page_is_class(g.page) || page_class(g.page) != RMGUI_STYLE_CLASS_CONTEXT_MENU)
        return 0;
    if (menu_is_popped() && g.live_specimen >= 0 &&
        rect_contains(g.specimens[g.live_specimen].rect, x, y))
        return 1;
    if (!menu_is_popped())
        ex.menu_return_focus = focused >= 0 ? node_declared((size_t)focused).id : 0u;
    ex.menu_open = 1;
    ex.menu_x = x;
    ex.menu_y = y;
    ex.menu_focus_pending = 1;
    g.structure_dirty = 1;
    emit_value("open", "at=%d,%d", x, y);
    return 1;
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
        r = SHOW(rmgui_button_input)(&g.button, rect, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            ++g.activations;
            emit_value("activate", "count=%d", g.activations);
        }
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        part_rects(ROLE_SPECIMEN, SPEC_OPTION, options, DROPDOWN_OPTIONS);
        r = SHOW(rmgui_dropdown_input)(&g.dropdown, rect,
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
    case RMGUI_STYLE_CLASS_SLIDER: {
        int32_t from = glide_value();
        if (resolve(RMGUI_STYLE_CLASS_SLIDER, live_states(), &rs) != 0)
            break;
        /* The whole cell: both painted halves share its x and width, which
         * is all the value mapping reads. */
        r = SHOW(rmgui_slider_input)(&g.slider, &rs, rect, in);
        if (r.kind != RMGUI_INPUT_RESULT_CHANGE)
            break;
        emit_value("change", "value=%d of %d", g.slider.value, SLIDER_MAX);
        /* A step or a jump glides; the captured drag stays under the
         * pointer. */
        ex.glide_from = from;
        ex.glide = (rmgui_motion_tween_t){
            0,
            in->kind == RMGUI_INPUT_KIND_KEY || in->kind == RMGUI_INPUT_KIND_POINTER_PRESS
                ? GLIDE_MS
                : 0u,
            RMGUI_MOTION_EASE_OUT_QUAD};
        break;
    }
    case RMGUI_STYLE_CLASS_CHOICE:
        r = SHOW(rmgui_choice_input)(&g.check, &rect, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "checked=%d", g.check.selected[0]);
        break;
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        r = SHOW(rmgui_field_glyphs_input)(&g.field_glyphs, &g.field_entry, &g.field_layout,
                                           rect, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            field_changed();
        else if (r.kind == RMGUI_INPUT_RESULT_SUBMIT)
            emit_value("submit", "text=\"%s\"", live_field_text());
        else if (r.kind == RMGUI_INPUT_RESULT_ACTION)
            field_action(r.value);
        if (r.consumed && in->kind != RMGUI_INPUT_KIND_POINTER_MOVE)
            g.caret_epoch_ms = g.clock_ms;
        break;
    case RMGUI_STYLE_CLASS_TAB:
        r = SHOW(rmgui_tab_input)(&g.live_tab, &rect, in);
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        r = deliver_menu(rect, in);
        break;
    case RMGUI_STYLE_CLASS_WINDOW:
        if (!g.frame_chrome_valid)
            break;
        r = SHOW(rmgui_window_frame_input)(&g.frame, &g.frame_chrome, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTION)
            window_action(r.value);
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
    case RMGUI_STYLE_CLASS_COUNT:
    default:
        break;
    }
    return r;
}

/*
 * Select panel tab `which` with focus mode `mode` (KEEP after a click, which
 * already focused the tab; ENTER_PANEL from the keyboard, which moves the
 * focus into the panel). The panel node carries the selected tab's panel
 * id, so the tree is rebuilt, and the focus lands where the select said.
 */
static void select_panel_tab(size_t which, rmgui_tab_focus_t mode)
{
    int focused = focused_node();
    uint64_t leaving = focused >= 0 ? node_declared((size_t)focused).id : 0;
    uint64_t target = 0;

    if (SHOW(rmgui_tab_select)(&g.panel_tabs, which, leaving, mode,
                               &target) != 0)
        return;
    ex.tab_focus_mode = (int)mode;
    ex.tab_focus_target = target;
    if (mode == RMGUI_TAB_FOCUS_ENTER_PANEL)
        ex.enter_focus = target;
    g.structure_dirty = 1;
}

/*
 * One event to a class-page element target, and the page's response to it;
 * the status input line hears what the element reported.
 */
rmgui_input_result_t class_deliver(target_t target, const rmgui_input_t *in)
{
    rmgui_rect_t parts[SHOWCASE_TAB_CAPACITY];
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
        r = SHOW(rmgui_tab_input)(&g.panel_tabs, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE) {
            select_panel_tab((size_t)r.value, RMGUI_TAB_FOCUS_KEEP);
            emit_value("change", "selected=%d label=\"%s\"", r.value,
                       PANEL_LABELS[r.value]);
        }
        element = "panel-strip";
        break;
    case TARGET_DENSITY:
        part_rects(ROLE_SPECIMEN, SPEC_RADIO, parts, RADIO_OPTIONS);
        r = SHOW(rmgui_choice_input)(&g.density, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "group=density value=\"%s\"",
                       DENSITY_LABELS[r.value]);
        element = "radio-group";
        break;
    case TARGET_LIST:
        part_rects(ROLE_SPECIMEN, SPEC_LIST_ROW, parts, LIST_ROWS);
        r = SHOW(rmgui_list_row_input)(&g.list.state, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "row=%d label=\"%s\"", r.value,
                       LIST_LABELS[r.value]);
        element = "list";
        break;
    case TARGET_NONE:
    case TARGET_PAGE_STRIP:
    case TARGET_BANK_STRIP:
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

/* A panel tab the keyboard activated (Enter or Space on the focused tab)
 * selects it and enters its panel. */
void class_activate(int slot)
{
    if (slot < 0 || g.specimen_meta[slot].purpose != SPEC_PANEL_TAB)
        return;
    select_panel_tab((size_t)g.specimen_meta[slot].index,
                     RMGUI_TAB_FOCUS_ENTER_PANEL);
    emit_value("change", "selected=%d label=\"%s\" focus=panel",
               g.specimen_meta[slot].index,
               PANEL_LABELS[g.specimen_meta[slot].index]);
}

/* The glyph-motion button: each activation switches the live field between
 * WIPE and LAND; the label names the mode, so the page is rebuilt. */
static int glyphs_event(size_t index, const rmgui_input_t *in)
{
    rmgui_input_result_t r = SHOW(rmgui_button_input)(&ex.glyphs, node_rect(index), in);

    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
        g.field_glyph_mode = g.field_glyph_mode == RMGUI_FIELD_GLYPHS_WIPE
                                 ? RMGUI_FIELD_GLYPHS_LAND
                                 : RMGUI_FIELD_GLYPHS_WIPE;
        g.structure_dirty = 1;
        emit_value("change", "glyphs=%s",
                   name_tail(named(FIELD_GLYPHS_MODE_NAMES, NAMES_COUNT(FIELD_GLYPHS_MODE_NAMES),
                                   (int)g.field_glyph_mode),
                             sizeof "RMGUI_FIELD_GLYPHS_" - 1u));
    }
    note_result("field-glyphs", r);
    return r.consumed;
}

/* Events aimed at the class pages' exhibit cells: the FIELD page's
 * `Load sample` and `Glyphs`, and the WINDOW page's desktop. */
static int class_event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t r;

    if (cell >= DESKTOP_CELL_FIRST)
        return desktop_event(index, in);
    if (cell == CELL_GLYPHS)
        return glyphs_event(index, in);
    if (cell != CELL_ADOPT)
        return 0;
    r = SHOW(rmgui_button_input)(&ex.adopt, node_rect(index), in);
    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE &&
        SHOW(rmgui_field_adopt)(&g.field_entry, FIELD_SAMPLE,
                                sizeof FIELD_SAMPLE - 1u) == 0) {
        SHOW(rmgui_field_select_all)(&g.field_entry);
        field_changed();
    }
    note_result("field-adopt", r);
    return r.consumed;
}

/* The class pages' named targets: `Load sample`, `Glyphs` and each existing
 * action of the live field, each context-menu action, the live window's two
 * controls (rects its chrome arrangement made) and the WINDOW page's
 * desktop. */
static int class_hotspots(void)
{
    static const char *const MENU_LABELS[RMGUI_CONTEXT_MENU_ACTION_COUNT] = {
        "cut", "copy", "paste", "select-all"};
    rmgui_style_resolved_t rs;
    rmgui_field_metrics_t metrics;
    rmgui_rect_t rect;
    int action;

    if (!page_is_class(g.page) || g.live_specimen < 0)
        return 0;
    switch (page_class(g.page)) {
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        if (push_hotspot("field-adopt", "Load sample", g.page, node_rect(ex.adopt_node)) != 0)
            return -1;
        if (push_hotspot("field-glyphs", glyphs_label(), g.page, node_rect(ex.glyphs_node)) != 0)
            return -1;
        if (field_sync(&rs, &metrics, &rect) != 0)
            return 0;
        for (action = 0; action < FIELD_ACTIONS; ++action)
            if (g.field_layout.action[action].w > 0 &&
                push_hotspot("field-action", FIELD_ACTION_ROWS[action].label, g.page,
                             g.field_layout.action[action]) != 0)
                return -1;
        return 0;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_STATE_NORMAL,
                    &rs) != 0)
            return -1;
        for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action)
            if (push_hotspot("menu-action", MENU_LABELS[action], g.page,
                             rmgui_context_menu_action_rect(
                                 &g.menu, &rs, g.specimens[g.live_specimen].rect,
                                 (size_t)action)) != 0)
                return -1;
        return 0;
    case RMGUI_STYLE_CLASS_WINDOW:
        if (desktop_hotspots() != 0)
            return -1;
        if (!g.frame_chrome_valid)
            return 0;
        if (push_hotspot("window-close", "close", g.page,
                         g.frame_chrome.close_button) != 0)
            return -1;
        return push_hotspot("window-minimize", "minimize", g.page,
                            g.frame_chrome.minimize_button);
    case RMGUI_STYLE_CLASS_BUTTON:
    case RMGUI_STYLE_CLASS_DROPDOWN:
    case RMGUI_STYLE_CLASS_SLIDER:
    case RMGUI_STYLE_CLASS_CHOICE:
    case RMGUI_STYLE_CLASS_TAB:
    case RMGUI_STYLE_CLASS_LIST_ROW:
    case RMGUI_STYLE_CLASS_COUNT:
    default:
        return 0;
    }
}

/* ----------------------------------------------------------- painting */

/* Detents of the lower slider specimen, in the slider's own value domain. */
static const int DETENTS[] = {SLIDER_MAX / 4, 3 * SLIDER_MAX / 4};

/* A one-pixel outline of `r`, drawn only when the whole ring is inside
 * `clip` (the draw primitives clip to the surface, not to a node). */
static void outline(rmgui_target_t *target, int prepare, rmgui_rect_t r,
                    rmgui_rect_t clip, rmgui_color_t color)
{
    if (r.w > 0 && r.h > 0 && rect_inside(r, clip))
        showcase_rmgui_draw_rect(target, prepare, r, color);
}

rmgui_field_caret_t live_field_caret(void)
{
    return (g.field_entry.states & RMGUI_STYLE_STATE_FOCUSED) != 0 &&
                   caret_is_visible()
               ? RMGUI_FIELD_CARET_SHOWN
               : RMGUI_FIELD_CARET_HIDDEN;
}

/* The live field over its retained layout, with the caret argument the
 * readout names. */
static void paint_live_field(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                             const rmgui_style_resolved_t *rs)
{
    rmgui_field_metrics_t metrics = entry_metrics(rs, &g.field_entry);
    rmgui_rect_t content = rmgui_paint_content_box(
        node->rect, rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, rs));

    if (g.field_entry.text == NULL ||
        SHOW(rmgui_field_layout)(&g.field_entry, &metrics, content,
                                 &g.field_layout) != 0) {
        showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, rs);
        return;
    }
    rmgui_field_caret_t caret = live_field_caret();
    ((void)SHOW(rmgui_field_glyphs_paint), showcase_rmgui_field_glyphs_paint)(target, prepare, &g.font, rs, node->rect, node->clip, &g.field_entry,
                                   &g.field_layout, caret, &g.field_glyphs,
                                   g.field_glyph_mode);
}

/* The live menu, each action in its own state set: Copy carries the live
 * set, the others what the menu element reports for them (Paste DISABLED).
 * Each action's rect is outlined two pixels inside it. */
static void paint_live_menu(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                            const rmgui_style_resolved_t *rs, rmgui_rect_t r)
{
    rmgui_style_resolved_t menu;
    rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT];
    int action;

    if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_STATE_NORMAL,
                &menu) != 0)
        return;
    for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action) {
        if (action == RMGUI_CONTEXT_MENU_ACTION_COPY)
            actions[action] = *rs;
        else if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU,
                         SHOW(rmgui_context_menu_states)(
                             &g.menu, (size_t)action),
                         &actions[action]) != 0)
            actions[action] = menu;
    }
    ((void)SHOW(rmgui_context_menu_paint), showcase_rmgui_context_menu_paint)(target, prepare, &g.font, &g.menu, &menu, actions, r,
                                   node->clip);
    for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action)
        outline(target, prepare, inset(SHOW(rmgui_context_menu_action_rect)(
                          &g.menu, &menu, r, (size_t)action),
                      dpx(2)),
                node->clip, (actions[action].states & RMGUI_STYLE_STATE_DISABLED) != 0
                    ? actions[action].text_disabled : g.style.colors.text_muted);
}

/* Frame, skinned body, then the rounded opening over it. Kept out of
 * class_paint_specimen: each wrapper's RECORD window copy would otherwise
 * share its frame. */
__attribute__((noinline))
static void paint_window_specimen(rmgui_target_t *target, int prepare,
                                  const rmgui_style_resolved_t *rs, rmgui_rect_t clip)
{
    if (!g.frame_chrome_valid)
        return;
    if (g.skin != 0)
        showcase_rmgui_window_frame_paint_shadow(target, prepare, rs, &g.frame_chrome, clip);
    ((void)SHOW(rmgui_window_frame_paint), showcase_rmgui_window_frame_paint)(target, prepare, &g.font, rs, &g.frame_chrome,
                                   clip, WINDOW_TITLE,
                                   g.skin != 0 ? &g.frame : NULL);
    if (g.skin != 0)
        (void)showcase_rmgui_skin_paint(target, prepare, rs, RMGUI_SKIN_TARGET_WINDOW,
            RMGUI_SKIN_PART_BODY, rs->states, g.frame_chrome.content, clip,
            rs->skin_origin_x, rs->skin_origin_y);
    ((void)SHOW(rmgui_window_frame_paint_opening), showcase_rmgui_window_frame_paint_opening)(
        target, prepare, rs, &g.frame_chrome, clip);
}

void class_paint_specimen(rmgui_target_t *target, int prepare, int slot, const rmgui_specimen_t *spec,
                          const rmgui_style_resolved_t *rs,
                          const rmgui_layout_snapshot_node_t *node)
{
    rmgui_fb_t *fb = &g.fb;


    rmgui_rect_t r = spec->rect;
    const char *text = g.specimen_text[slot];
    spec_purpose_t purpose = g.specimen_meta[slot].purpose;

    switch (spec->class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        ((void)SHOW(rmgui_button_paint), showcase_rmgui_button_paint)(target, prepare, &g.font, rs, r, node->clip, text);
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        ((void)SHOW(rmgui_dropdown_paint), showcase_rmgui_dropdown_paint)(target, prepare, &g.font, rs, r, node->clip,
                                   DROPDOWN_LABELS[g.dropdown.selected]);
        break;
    case RMGUI_STYLE_CLASS_SLIDER: {
        /* One slider painted twice over the same value: plain above, with
         * detent notches below, whose thumb rect is outlined. */
        rmgui_rect_t thumb;
        rmgui_slider_t shown = slider_shown();
        const int64_t detents[] = {DETENTS[0] * GLIDE_Q, DETENTS[1] * GLIDE_Q};
        ((void)SHOW(rmgui_slider_paint), showcase_rmgui_slider_paint)(target, prepare, rs, top_half(r), node->clip, &shown, NULL, 0);
        showcase_rmgui_slider_paint(target, prepare, rs, bottom_half(r), node->clip, &shown, detents,
                           sizeof detents / sizeof detents[0]);
        thumb = SHOW(rmgui_slider_thumb_rect)(&shown, rs, bottom_half(r));
        thumb.x -= 1;
        thumb.y -= 1;
        thumb.w += 2;
        thumb.h += 2;
        outline(target, prepare, thumb, node->clip, g.style.colors.text_muted);
        break;
    }
    case RMGUI_STYLE_CLASS_CHOICE:
        /* Painted with the kind of the element the specimen belongs to. */
        ((void)SHOW(rmgui_choice_paint), showcase_rmgui_choice_paint)(target, prepare, &g.font, rs, g.scale_percent, r, node->clip,
                                 (rmgui_choice_kind_t)(purpose == SPEC_RADIO
                                                           ? g.density.kind
                                                           : g.check.kind),
                                 text);
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        if (purpose == SPEC_LIST_ROW && g.skin == 0) {
            const rmgui_ui_t ui = {
                .target = target, .font = &g.font, .clip = show_scope_clip(target, node->clip),
                .theme = &g.style, .font_px = SHEET_FONT_PX, .scale_percent = g.scale_percent
            };
            size_t row = (size_t)g.specimen_meta[slot].index;
            if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
                SHOW(rmgui_list_row_prepare)(&ui, &g.list, row) != 0)
                break;
            if (!prepare)
                (void)SHOW(rmgui_list_row_draw)(&ui, &g.list, row, show_local_rect(target, r));
            break;
        }
        /* The skinned class specimens override the disabled ink after resolution;
         * dropdown options are popup rows, so they take the menu-item face. */
        if (purpose == SPEC_OPTION)
            showcase_rmgui_list_row_paint_menu(target, prepare, &g.font, rs, r, node->clip, text);
        else
            ((void)SHOW(rmgui_list_row_paint), showcase_rmgui_list_row_paint)(target, prepare, &g.font, rs, r, node->clip, text);
        break;
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        paint_live_field(target, prepare, node, rs);
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        paint_live_menu(target, prepare, node, rs, r);
        break;
    case RMGUI_STYLE_CLASS_TAB:
        if (purpose == SPEC_PANEL_TAB) {
            size_t item = (size_t)g.specimen_meta[slot].index;
            if (showcase_tabs_segmented(rs) && item == g.panel_tabs.first_visible) {
                rmgui_rect_t strip = node_rect(ex.panel_strip_node);
                rmgui_rect_t parts[PANEL_TABS];
                part_rects(ROLE_SPECIMEN, SPEC_PANEL_TAB, parts, PANEL_TABS);
                strip.x = parts[0].x;
                strip.w = parts[PANEL_TABS - 1].x + parts[PANEL_TABS - 1].w - strip.x;
                showcase_rmgui_tab_paint_shelf(target, prepare, rs, strip,
                    rmgui_rect_intersect(strip, g.paint_damage), (rmgui_rect_t){0,0,0,0});
            }
            showcase_rmgui_tab_paint_segment(target, prepare, &g.font, rs, r, node->clip, text,
                showcase_tab_segment(&g.panel_tabs, item));
        } else if (g.skin != 0) {
            showcase_rmgui_tab_paint_segment(target, prepare, &g.font, rs, r, node->clip, text,
                (rmgui_tab_segment_t)SHOW(RMGUI_TAB_SEGMENT_SINGLE));
        } else {
            ((void)SHOW(rmgui_tab_paint), showcase_rmgui_tab_paint)(target, prepare, &g.font, rs, r, node->clip, text);
        }
        break;
    case RMGUI_STYLE_CLASS_CHART:
        chart_specimen_paint(target, prepare, fb, rs, r, node->clip);
        break;
    case RMGUI_STYLE_CLASS_WINDOW:
    default:
        paint_window_specimen(target, prepare, rs, node->clip);
        break;
    }
}

/* The panel under the three-tab strip, naming the tab that selects it, its
 * panel id and where Enter sends the focus; then the strip's shelf, on top
 * of the tab faces painted before it. */
void class_paint_panel(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                       const rmgui_style_snapshot_t *style)
{
    rmgui_style_resolved_t rs;
    rmgui_style_resolved_t tab;
    rmgui_rect_t parts[PANEL_TABS];
    rmgui_rect_t strip = node_rect(ex.panel_strip_node);
    char line[RMGUI_SHOWCASE_LABEL_CAP];
    size_t selected = g.panel_tabs.selected < (size_t)PANEL_TABS
                          ? g.panel_tabs.selected : 0;
    int focus = focused_node();
    int line_h = rmgui_font_line_height(body_px());
    int focused = focus >= 0 &&
                  rmgui_layout_snapshot_node(&g.kernel, (size_t)focus) == node;

    if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD,
                focused ? RMGUI_STYLE_STATE_FOCUSED : RMGUI_STYLE_STATE_NORMAL,
                &rs) != 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &rs);
    (void)snprintf(line, sizeof line, "panel of the \"%s\" tab",
                   PANEL_LABELS[selected]);
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
                     node->rect.x + rs.padding_x + rs.border_width,
                     node->rect.y + rs.padding_y + rs.border_width, line, strlen(line),
                     rs.font_px, style->colors.text);
    (void)snprintf(line, sizeof line, "panel=%#llx enter=%#llx",
                   (unsigned long long)SHOW(rmgui_tab_panel)(&g.panel_tabs),
                   (unsigned long long)SHOW(rmgui_tab_enter)(&g.panel_tabs));
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
                     node->rect.x + rs.padding_x + rs.border_width,
                     node->rect.y + rs.padding_y + rs.border_width + line_h, line,
                     strlen(line), rs.font_px, style->colors.text_muted);
    if (strip.w <= 0 ||
        resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &tab) != 0)
        return;
    if (showcase_tabs_segmented(&tab))
        return;
    part_rects(ROLE_SPECIMEN, SPEC_PANEL_TAB, parts, PANEL_TABS);
    ((void)SHOW(rmgui_tab_paint_shelf), showcase_rmgui_tab_paint_shelf)(target, prepare, &tab, strip, rmgui_rect_intersect(strip, g.paint_damage),
                                parts[selected]);
}

/* ------------------------------------------------------------ readout */

/* Where the next readout line goes. */
typedef struct {
    const rmgui_layout_snapshot_node_t *node;
    int x, y, line_h;
} readout_t;

static void readout(rmgui_target_t *target, int prepare, readout_t *out, int dim, const char *fmt, ...)
{
    char line[RMGUI_SHOWCASE_LINE_CAP];
    va_list args;
    va_start(args, fmt);
    (void)vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    showcase_rmgui_paint_text(target, prepare, &g.font, out->node->rect, out->node->clip, out->x,
                     out->y, line, strlen(line), body_px(),
                     dim ? g.style.colors.text_muted : g.style.colors.text);
    out->y += out->line_h;
}

/* The page's classes, every state flag lit when the live set has it, and
 * the live set's name. */
static void readout_common(rmgui_target_t *target, int prepare, readout_t *out)
{
    static const char legend[] = "states:";
    const page_row_t *row = &PAGES[g.page];
    rmgui_style_states_t live = live_states();
    char names[8u * RMGUI_STYLE_STATE_FLAG_COUNT + 8u];
    size_t prefix = strlen("RMGUI_STYLE_STATE_");
    int x = out->x;
    size_t i;

    if (row->class_count > 1)
        readout(target, prepare, out, 0, "class %s + %s",
                named(STYLE_CLASS_NAMES, NAMES_COUNT(STYLE_CLASS_NAMES),
                      (int)row->classes[0]),
                named(STYLE_CLASS_NAMES, NAMES_COUNT(STYLE_CLASS_NAMES),
                      (int)row->classes[1]));
    else
        readout(target, prepare, out, 0, "class %s",
                named(STYLE_CLASS_NAMES, NAMES_COUNT(STYLE_CLASS_NAMES),
                      (int)row->classes[0]));
    showcase_rmgui_paint_text(target, prepare, &g.font, out->node->rect, out->node->clip, x,
                     out->y, legend, sizeof legend - 1u, body_px(),
                     g.style.colors.text_muted);
    x += rmgui_font_measure(&g.font, legend, sizeof legend - 1u,
                            body_px()) + dpx(8);
    for (i = 0; i < NAMES_COUNT(STYLE_STATE_NAMES); ++i) {
        const char *name = name_tail(
            named(STYLE_STATE_NAMES, NAMES_COUNT(STYLE_STATE_NAMES),
                  STYLE_STATE_NAMES[i].value),
            prefix);
        size_t length = strlen(name);
        int lit = (live & (rmgui_style_states_t)STYLE_STATE_NAMES[i].value) != 0;
        showcase_rmgui_paint_text(target, prepare, &g.font, out->node->rect, out->node->clip, x,
                         out->y, name, length, body_px(),
                         lit ? g.style.colors.text : g.style.colors.text_muted);
        x += rmgui_font_measure(&g.font, name, length, body_px()) + dpx(8);
    }
    out->y += out->line_h;
    (void)SHOW(rmgui_style_states_name)(live, names, sizeof names);
    readout(target, prepare, out, 0, "names=%s", names);
}

static rmgui_rect_t live_rect(void)
{
    return node_rect(g.specimen_nodes[g.live_specimen]);
}

static void readout_button(rmgui_target_t *target, int prepare, readout_t *out, const rmgui_style_resolved_t *rs)
{
    rmgui_paint_inset_t inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_BUTTON, rs);
    int wrap_max = dpx(WRAP_BUTTON_MAX_W) + 2 * inset.x;
    rmgui_size_t live = SHOW(rmgui_button_measure)(&g.font, rs, "Submit", 0);
    rmgui_size_t wrap = SHOW(rmgui_button_measure)(&g.font, rs, WRAP_LABEL,
                                                   wrap_max);
    rmgui_rect_t a = live_rect();
    rmgui_rect_t b = node_rect(ex.wrap_node);

    readout(target, prepare, out, 0, "measure(\"Submit\", 0) = %dx%d, arranged %dx%d", live.w,
            live.h, a.w, a.h);
    readout(target, prepare, out, 0, "measure(wrap label, %d) = %dx%d, arranged %dx%d",
            wrap_max, wrap.w, wrap.h, b.w, b.h);
    readout(target, prepare, out, 1, "activations=%d", g.activations);
}

static void readout_dropdown(rmgui_target_t *target, int prepare, readout_t *out, const rmgui_style_resolved_t *rs)
{
    rmgui_style_resolved_t row;
    rmgui_size_t size = SHOW(rmgui_dropdown_measure)(&g.font, rs,
                                                     DROPDOWN_LABELS,
                                                     DROPDOWN_OPTIONS);
    rmgui_size_t rows[LIST_ROWS];
    rmgui_rect_t a = live_rect();
    int i;

    readout(target, prepare, out, 0, "measure(%d labels) = %dx%d, arranged %dx%d",
            DROPDOWN_OPTIONS, size.w, size.h, a.w, a.h);
    if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &row) != 0)
        memset(&row, 0, sizeof row);
    for (i = 0; i < LIST_ROWS; ++i)
        rows[i] = SHOW(rmgui_list_row_measure)(&g.font, &row, LIST_LABELS[i]);
    readout(target, prepare, out, 0, "row measure = %dx%d, %dx%d, %dx%d (rows declared at h)",
            rows[0].w, rows[0].h, rows[1].w, rows[1].h, rows[2].w, rows[2].h);
    readout(target, prepare, out, 1, "selected=%d \"%s\" open=%d", (int)g.dropdown.selected,
            DROPDOWN_LABELS[g.dropdown.selected], (int)g.dropdown.open);
    readout(target, prepare, out, 1, "list row=%d", (int)g.list.state.selected);
}

__attribute__((noinline))
static void readout_slider(rmgui_target_t *target, int prepare, readout_t *out, const rmgui_style_resolved_t *rs)
{
    rmgui_size_t size = SHOW(rmgui_slider_measure)(rs);
    rmgui_rect_t a = live_rect();
    rmgui_style_resolved_t face;
    rmgui_rect_t thumb = {0};
    if (resolve(RMGUI_STYLE_CLASS_SLIDER, live_states(), &face) == 0) {
        rmgui_slider_t shown = slider_shown();
        thumb = SHOW(rmgui_slider_thumb_rect)(&shown, &face, bottom_half(a));
    }

    readout(target, prepare, out, 0, "measure = %dx%d, node %dx%d holds two", size.w, size.h,
            a.w, a.h);
    readout(target, prepare, out, 0, "thumb_rect (detent slider) = %d,%d,%d,%d",
            thumb.x, thumb.y, thumb.w, thumb.h);
    readout(target, prepare, out, 1, "value=%d of %d", g.slider.value, SLIDER_MAX);
}

static void readout_radio(rmgui_target_t *target, int prepare, readout_t *out, const rmgui_style_resolved_t *rs)
{
    rmgui_size_t size = SHOW(rmgui_choice_measure)(
        &g.font, rs, g.scale_percent, "Enabled");
    int i;

    readout(target, prepare, out, 0, "\"Enabled\" %s, measure %dx%d",
            named(CHOICE_KIND_NAMES, NAMES_COUNT(CHOICE_KIND_NAMES),
                  g.check.kind),
            size.w, size.h);
    for (i = 0; i < RADIO_OPTIONS; ++i) {
        size = SHOW(rmgui_choice_measure)(
            &g.font, rs, g.scale_percent, DENSITY_LABELS[i]);
        readout(target, prepare, out, 0, "\"%s\" %s, measure %dx%d", DENSITY_LABELS[i],
                named(CHOICE_KIND_NAMES, NAMES_COUNT(CHOICE_KIND_NAMES),
                      g.density.kind),
                size.w, size.h);
    }
}

__attribute__((noinline))
static void readout_field(rmgui_target_t *target, int prepare, readout_t *out, const rmgui_style_resolved_t *rs)
{
    rmgui_style_resolved_t face;
    rmgui_field_metrics_t metrics;
    rmgui_rect_t a = {0};
    int laid_out = field_sync(&face, &metrics, &a) == 0;
    metrics = entry_metrics(rs, &g.field_entry);
    rmgui_size_t size = SHOW(rmgui_field_measure)(rs, &metrics, &g.field_entry, &g.field_layout);
    size_t start = 0;
    size_t end = 0;

    readout(target, prepare, out, 0, "measure(rows %d..%d) = %dx%d, arranged %dx%d",
            metrics.min_rows, metrics.max_rows, size.w, size.h, a.w, a.h);
    readout(target, prepare, out, 0, "actions %s %s, %s %s, %s %s%s",
            FIELD_ACTION_ROWS[0].label,
            name_tail(named(FIELD_SLOT_NAMES, NAMES_COUNT(FIELD_SLOT_NAMES),
                            FIELD_ACTION_ROWS[0].slot),
                      sizeof "RMGUI_FIELD_SLOT_" - 1u),
            FIELD_ACTION_ROWS[1].label,
            name_tail(named(FIELD_SLOT_NAMES, NAMES_COUNT(FIELD_SLOT_NAMES),
                            FIELD_ACTION_ROWS[1].slot),
                      sizeof "RMGUI_FIELD_SLOT_" - 1u),
            FIELD_ACTION_ROWS[2].label,
            name_tail(named(FIELD_SLOT_NAMES, NAMES_COUNT(FIELD_SLOT_NAMES),
                            FIELD_ACTION_ROWS[2].slot),
                      sizeof "RMGUI_FIELD_SLOT_" - 1u),
            g.field_layout.action[FIELD_ACTION_SEND].w > 0 ? "" : " (with text)");
    readout(target, prepare, out, 0, "caret=%s, glyphs %s: %u of %d edits animating",
            laid_out
                ? named(FIELD_CARET_NAMES, NAMES_COUNT(FIELD_CARET_NAMES),
                        (int)live_field_caret())
                : "-",
            name_tail(named(FIELD_GLYPHS_MODE_NAMES, NAMES_COUNT(FIELD_GLYPHS_MODE_NAMES),
                            (int)g.field_glyph_mode),
                      sizeof "RMGUI_FIELD_GLYPHS_" - 1u),
            (unsigned)g.field_glyphs.count, RMGUI_FIELD_GLYPHS_CAP);
    if (SHOW(rmgui_field_selection)(&g.field_entry, &start, &end) == 0)
        readout(target, prepare, out, 0, "selection [%zu,%zu) caret=%u", start, end,
                (unsigned)g.field_entry.caret);
    else
        readout(target, prepare, out, 0, "selection none caret=%u",
                (unsigned)g.field_entry.caret);
    readout(target, prepare, out, 1, "length=%u rows=%u visible=%u first=%u",
            (unsigned)g.field_entry.length, (unsigned)g.field_layout.rows,
            (unsigned)g.field_layout.visible, (unsigned)g.field_layout.first);
}

static void readout_tab(rmgui_target_t *target, int prepare, readout_t *out, const rmgui_style_resolved_t *rs)
{
    rmgui_size_t live = SHOW(rmgui_tab_measure)(&g.font, rs, "Live tab");
    rmgui_size_t tabs[PANEL_TABS];
    rmgui_rect_t a = live_rect();
    int i;

    for (i = 0; i < PANEL_TABS; ++i)
        tabs[i] = SHOW(rmgui_tab_measure)(&g.font, rs, PANEL_LABELS[i]);
    readout(target, prepare, out, 0, "measure(\"Live tab\") = %dx%d, arranged %dx%d", live.w,
            live.h, a.w, a.h);
    readout(target, prepare, out, 0, "panel tabs measure %dx%d, %dx%d, %dx%d", tabs[0].w,
            tabs[0].h, tabs[1].w, tabs[1].h, tabs[2].w, tabs[2].h);
    if (ex.tab_focus_mode >= 0)
        readout(target, prepare, out, 0, "last select: focus mode=%s -> %#llx",
                named(TAB_FOCUS_NAMES, NAMES_COUNT(TAB_FOCUS_NAMES),
                      ex.tab_focus_mode),
                (unsigned long long)ex.tab_focus_target);
    else
        readout(target, prepare, out, 1, "last select: none yet");
    readout(target, prepare, out, 1, "selected=%d \"%s\"", (int)g.panel_tabs.selected,
            PANEL_LABELS[g.panel_tabs.selected < PANEL_TABS
                             ? g.panel_tabs.selected : 0]);
}

static void readout_window(rmgui_target_t *target, int prepare, readout_t *out)
{
    const char *none = "-";
    rmgui_rect_t f = g.frame_chrome.frame;

    readout(target, prepare, out, 0, "hover=%s",
            named(WINDOW_FRAME_CONTROL_NAMES,
                  NAMES_COUNT(WINDOW_FRAME_CONTROL_NAMES), g.frame.hover));
    readout(target, prepare, out, 0, "last action=%s",
            ex.window_action >= 0
                ? named(WINDOW_FRAME_CONTROL_NAMES,
                        NAMES_COUNT(WINDOW_FRAME_CONTROL_NAMES),
                        ex.window_action)
                : none);
    readout(target, prepare, out, 1, "minimized=%d frame=%d,%d,%d,%d", ex.window_minimized,
            f.x, f.y, f.w, f.h);
}

static void readout_menu(rmgui_target_t *target, int prepare, readout_t *out, const rmgui_style_resolved_t *rs)
{
    rmgui_size_t size = SHOW(rmgui_context_menu_measure)(&g.menu, rs);
    rmgui_rect_t menu = live_rect();
    int action;

    readout(target, prepare, out, 0, "%d actions (RMGUI_CONTEXT_MENU_ACTION_COUNT), measure %dx%d",
            (int)SHOW(RMGUI_CONTEXT_MENU_ACTION_COUNT), size.w, size.h);
    for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action) {
        rmgui_context_menu_action_t a = (rmgui_context_menu_action_t)action;
        rmgui_rect_t r = SHOW(rmgui_context_menu_action_rect)(&g.menu, rs, menu, (size_t)action);
        char states[8u * RMGUI_STYLE_STATE_FLAG_COUNT + 8u];
        (void)rmgui_style_states_name(SHOW(rmgui_context_menu_states)(&g.menu, a),
                                      states, sizeof states);
        readout(target, prepare, out, 0, "%s \"%s\" rect=%d,%d,%d,%d %s",
                named(CONTEXT_MENU_ACTION_NAMES,
                      NAMES_COUNT(CONTEXT_MENU_ACTION_NAMES), action),
                SHOW(rmgui_context_menu_action_label)(a), r.x, r.y, r.w, r.h,
                states);
    }
    readout(target, prepare, out, 1, "picked=%s, %s %d,%d",
            ex.menu_action >= 0
                ? named(CONTEXT_MENU_ACTION_NAMES,
                        NAMES_COUNT(CONTEXT_MENU_ACTION_NAMES), ex.menu_action)
                : "-",
            menu_is_popped() ? "popped up at" : "docked at", menu.x, menu.y);
}

static void paint_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_class_t class_id = page_class(g.page);
    rmgui_style_resolved_t box;
    rmgui_style_resolved_t rs;
    rmgui_paint_inset_t inset;
    readout_t out;

    if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL, &box) != 0 ||
        resolve(class_id, RMGUI_STYLE_STATE_NORMAL, &rs) != 0 ||
        g.live_specimen < 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &box);
    inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, &box);
    out.node = node;
    out.x = node->rect.x + inset.x;
    out.y = node->rect.y + inset.y;
    out.line_h = rmgui_font_line_height(body_px());
    readout_common(target, prepare, &out);
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        readout_button(target, prepare, &out, &rs);
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        readout_dropdown(target, prepare, &out, &rs);
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        readout_slider(target, prepare, &out, &rs);
        break;
    case RMGUI_STYLE_CLASS_CHOICE:
        readout_radio(target, prepare, &out, &rs);
        break;
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        readout_field(target, prepare, &out, &rs);
        break;
    case RMGUI_STYLE_CLASS_TAB:
        readout_tab(target, prepare, &out, &rs);
        break;
    case RMGUI_STYLE_CLASS_WINDOW:
        readout_window(target, prepare, &out);
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        readout_menu(target, prepare, &out, &rs);
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
    case RMGUI_STYLE_CLASS_COUNT:
    default:
        break;
    }
}

static void paint_adopt(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, ex.adopt.states, &rs) == 0)
        ((void)SHOW(rmgui_button_paint), showcase_rmgui_button_paint)(target, prepare, &g.font, &rs, node->rect, node->clip,
                                 "Load sample");
}

static void paint_glyphs_button(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, ex.glyphs.states, &rs) == 0)
        ((void)SHOW(rmgui_button_paint), showcase_rmgui_button_paint)(target, prepare, &g.font, &rs, node->rect, node->clip,
                                 glyphs_label());
}

static void class_paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                        int cell)
{
    if (cell >= DESKTOP_CELL_FIRST) {
        desktop_paint(target, prepare, index, node);
        return;
    }
    if (cell == CLASS_READOUT_CELL)
        paint_readout(target, prepare, node);
    else if (cell == CELL_ADOPT)
        paint_adopt(target, prepare, node);
    else if (cell == CELL_GLYPHS)
        paint_glyphs_button(target, prepare, node);
}

/* The class pages' clocks: the FIELD page's glyph motion and its scrollbar
 * arrow repeat, the SLIDER page's thumb glide and the WINDOW page's desktop
 * lifts age by `dt_ms` and wake the host every frame while they move. Other
 * class pages idle. */
static unsigned class_advance(uint16_t dt_ms)
{
    if (!page_is_class(g.page))
        return 0;
    switch (page_class(g.page)) {
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        (void)SHOW(rmgui_field_glyphs_step)(&g.field_glyphs, dt_ms);
        (void)SHOW(rmgui_field_step)(&g.field_entry, &g.field_layout, dt_ms);
        return SHOW(rmgui_field_glyphs_is_moving)(&g.field_glyphs) ||
               g.field_layout.bar.vertical.repeat_ms ? 1u : 0u;
    case RMGUI_STYLE_CLASS_SLIDER:
        (void)SHOW(rmgui_motion_tween_step)(&ex.glide, dt_ms);
        return ex.glide.elapsed_ms < ex.glide.duration_ms ? 1u : 0u;
    case RMGUI_STYLE_CLASS_WINDOW:
        return desktop_advance(dt_ms);
    default:
        return 0;
    }
}

/* The eight class pages share one body builder; their specimens are painted
 * and routed by the page frame, their exhibit cells by these hooks. */
const page_hooks_t CLASS_PAGE = {add_class_body, class_paint, class_event,
                                 class_hotspots, NULL, class_advance, class_context, NULL};

enum { BUTTON_STYLE, BUTTON_SHAPES, BUTTON_IMAGE, BUTTON_RELIEF };
static const char *const BUTTON_VIEWS[] = {"STYLE", "SHAPES", "IMAGE", "RELIEF"};
static topic_views_t button_views = {
    .labels = BUTTON_VIEWS, .count = NAMES_COUNT(BUTTON_VIEWS), .tag = TAG_BUTTON_VIEWS};

static const page_hooks_t *button_topic(void)
{
    switch (button_views.selected) {
    case BUTTON_SHAPES: return &SHAPES_TOPIC;
    case BUTTON_IMAGE: return &IMAGE_BUTTON_TOPIC;
    case BUTTON_RELIEF: return &RELIEF_BUTTON_TOPIC;
    default: return &CLASS_PAGE;
    }
}

static int build_button(int sheet)
{
    rmgui_style_resolved_t rs;
    specimen_decl_t live;
    const page_hooks_t *topic = button_topic();
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0 ||
        declare_live(RMGUI_STYLE_CLASS_BUTTON, &rs, &live) != 0 ||
        add_live_row(sheet, &live) != 0 || add_emit_band(sheet) != 0 ||
        topic_views_build(&button_views, sheet) != 0)
        return -1;
    if (button_views.selected != BUTTON_STYLE)
        return topic->build(sheet);
    if (add_class_extras(sheet, RMGUI_STYLE_CLASS_BUTTON, &rs,
                         g.specimen_nodes[g.live_specimen]) != 0)
        return -1;
    return add_readout(sheet, RMGUI_STYLE_CLASS_BUTTON);
}

static void paint_button(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    if (cell >= TOPIC_VIEW_CELL_BASE) {
        topic_views_paint(target, prepare, &button_views, node, cell);
        return;
    }
    if (button_topic()->paint != NULL)
        button_topic()->paint(target, prepare, index, node, cell);
}

static int event_button(size_t index, int cell, const rmgui_input_t *in)
{
    const page_hooks_t *topic = button_topic();
    if (cell >= TOPIC_VIEW_CELL_BASE)
        return topic_views_event(&button_views, cell, in, topic);
    return topic->event != NULL ? topic->event(index, cell, in) : 0;
}

static int hotspots_button(void)
{
    const page_hooks_t *topic = button_topic();
    if (topic_views_hotspots(&button_views) != 0)
        return -1;
    return topic->hotspots != NULL ? topic->hotspots() : 0;
}

static void leave_button(void)
{
    const page_hooks_t *topic = button_topic();
    if (topic->leave != NULL)
        topic->leave();
    topic_views_reset(&button_views, 0);
}

static unsigned advance_button(uint16_t dt_ms)
{
    const page_hooks_t *topic = button_topic();
    return topic->advance != NULL ? topic->advance(dt_ms) : 0;
}

static int context_button(int x, int y)
{
    const page_hooks_t *topic = button_topic();
    return topic->context != NULL ? topic->context(x, y) : 0;
}

static int command_button(int command)
{
    const page_hooks_t *topic = button_topic();
    return topic->command != NULL ? topic->command(command) : 0;
}

const char *button_view_label(void)
{
    return BUTTON_VIEWS[button_views.selected];
}

void button_view_reset(void)
{
    topic_views_reset(&button_views, 1);
}

const page_hooks_t BUTTON_PAGE = {build_button, paint_button, event_button,
                                 hotspots_button, leave_button, advance_button,
                                 context_button, command_button};
