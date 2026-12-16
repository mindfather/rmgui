/* Caller-owned semantic records, snapshot queries and public element actions. */
#include "rmgui_showcase_internal.h"
#include <rmgui/a11y.h>

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static const rmgui_context_menu_item_t MENU_ITEMS[] = {
    {"Cut", RMGUI_CONTEXT_MENU_ACTION_CUT, 0, 0},
    {"Copy", RMGUI_CONTEXT_MENU_ACTION_COPY, 0, 0},
    {"Paste", RMGUI_CONTEXT_MENU_ACTION_PASTE, 0, 0},
    {"Select all", RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL, 0, 1}
};

enum { TARGET, ACTION, PERFORM, ROLE, STATE, LIVE, ORIENTATION, LINES, SNAPSHOT,
       CONTROL_COUNT, SAMPLE = 16, TREE = 64, VIEWPORT, BODY, GROUP, SUMMARY = 72 };
enum { ELEMENT_COUNT = RMGUI_A11Y_ELEMENT_MENUBAR + 1, TREE_CAPACITY = 64, TEXT_CAPACITY = 192 };
static const named_t roles[] = {
    NAMED(RMGUI_A11Y_ROLE_GENERIC), NAMED(RMGUI_A11Y_ROLE_BUTTON),
    NAMED(RMGUI_A11Y_ROLE_CHECKBOX), NAMED(RMGUI_A11Y_ROLE_RADIO),
    NAMED(RMGUI_A11Y_ROLE_SWITCH), NAMED(RMGUI_A11Y_ROLE_SLIDER),
    NAMED(RMGUI_A11Y_ROLE_SPINBUTTON), NAMED(RMGUI_A11Y_ROLE_TEXTBOX),
    NAMED(RMGUI_A11Y_ROLE_TEXT), NAMED(RMGUI_A11Y_ROLE_LABEL),
    NAMED(RMGUI_A11Y_ROLE_HEADING), NAMED(RMGUI_A11Y_ROLE_IMAGE),
    NAMED(RMGUI_A11Y_ROLE_LIST), NAMED(RMGUI_A11Y_ROLE_LISTITEM),
    NAMED(RMGUI_A11Y_ROLE_TABLE), NAMED(RMGUI_A11Y_ROLE_ROW),
    NAMED(RMGUI_A11Y_ROLE_CELL), NAMED(RMGUI_A11Y_ROLE_COLUMNHEADER),
    NAMED(RMGUI_A11Y_ROLE_TREE), NAMED(RMGUI_A11Y_ROLE_TREEITEM),
    NAMED(RMGUI_A11Y_ROLE_TAB), NAMED(RMGUI_A11Y_ROLE_TABLIST),
    NAMED(RMGUI_A11Y_ROLE_TABPANEL), NAMED(RMGUI_A11Y_ROLE_MENU),
    NAMED(RMGUI_A11Y_ROLE_MENUBAR), NAMED(RMGUI_A11Y_ROLE_MENUITEM),
    NAMED(RMGUI_A11Y_ROLE_TOOLBAR), NAMED(RMGUI_A11Y_ROLE_TOOLTIP),
    NAMED(RMGUI_A11Y_ROLE_PROGRESSBAR), NAMED(RMGUI_A11Y_ROLE_SCROLLBAR),
    NAMED(RMGUI_A11Y_ROLE_SEPARATOR), NAMED(RMGUI_A11Y_ROLE_GROUP),
    NAMED(RMGUI_A11Y_ROLE_DIALOG), NAMED(RMGUI_A11Y_ROLE_ALERT),
    NAMED(RMGUI_A11Y_ROLE_STATUS), NAMED(RMGUI_A11Y_ROLE_WINDOW),
    NAMED(RMGUI_A11Y_ROLE_LINK), NAMED(RMGUI_A11Y_ROLE_COMBOBOX),
    NAMED(RMGUI_A11Y_ROLE_OPTION), NAMED(RMGUI_A11Y_ROLE_GRID)
};
static const named_t states[] = {
    NAMED(RMGUI_A11Y_STATE_FOCUSABLE), NAMED(RMGUI_A11Y_STATE_FOCUSED),
    NAMED(RMGUI_A11Y_STATE_DISABLED), NAMED(RMGUI_A11Y_STATE_SELECTED),
    NAMED(RMGUI_A11Y_STATE_CHECKED), NAMED(RMGUI_A11Y_STATE_MIXED),
    NAMED(RMGUI_A11Y_STATE_EXPANDED), NAMED(RMGUI_A11Y_STATE_COLLAPSED),
    NAMED(RMGUI_A11Y_STATE_PRESSED), NAMED(RMGUI_A11Y_STATE_READONLY),
    NAMED(RMGUI_A11Y_STATE_REQUIRED), NAMED(RMGUI_A11Y_STATE_INVALID),
    NAMED(RMGUI_A11Y_STATE_BUSY), NAMED(RMGUI_A11Y_STATE_HIDDEN),
    NAMED(RMGUI_A11Y_STATE_MODAL), NAMED(RMGUI_A11Y_STATE_MULTILINE)
};
static const named_t orientations[] = {
    NAMED(RMGUI_A11Y_ORIENTATION_NONE), NAMED(RMGUI_A11Y_ORIENTATION_HORIZONTAL),
    NAMED(RMGUI_A11Y_ORIENTATION_VERTICAL)
};
static const named_t lives[] = {
    NAMED(RMGUI_A11Y_LIVE_OFF), NAMED(RMGUI_A11Y_LIVE_POLITE),
    NAMED(RMGUI_A11Y_LIVE_ASSERTIVE)
};
static const named_t actions[] = {
    NAMED(RMGUI_A11Y_ACTION_PRESS), NAMED(RMGUI_A11Y_ACTION_FOCUS),
    NAMED(RMGUI_A11Y_ACTION_INCREMENT), NAMED(RMGUI_A11Y_ACTION_DECREMENT),
    NAMED(RMGUI_A11Y_ACTION_SET_VALUE), NAMED(RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW),
    NAMED(RMGUI_A11Y_ACTION_SHOW_MENU), NAMED(RMGUI_A11Y_ACTION_EXPAND),
    NAMED(RMGUI_A11Y_ACTION_COLLAPSE), NAMED(RMGUI_A11Y_ACTION_SELECT),
    NAMED(RMGUI_A11Y_ACTION_ACTIVATE)
};
static const named_t elements[] = {
    NAMED(RMGUI_A11Y_ELEMENT_GENERIC), NAMED(RMGUI_A11Y_ELEMENT_BUTTON),
    NAMED(RMGUI_A11Y_ELEMENT_CHOICE), NAMED(RMGUI_A11Y_ELEMENT_SLIDER),
    NAMED(RMGUI_A11Y_ELEMENT_LIST_ROW), NAMED(RMGUI_A11Y_ELEMENT_DROPDOWN),
    NAMED(RMGUI_A11Y_ELEMENT_TAB), NAMED(RMGUI_A11Y_ELEMENT_FIELD),
    NAMED(RMGUI_A11Y_ELEMENT_PROGRESS), NAMED(RMGUI_A11Y_ELEMENT_CONTEXT_MENU),
    NAMED(RMGUI_A11Y_ELEMENT_SECTION), NAMED(RMGUI_A11Y_ELEMENT_WINDOW_FRAME),
    NAMED(RMGUI_A11Y_ELEMENT_MODEL_LIST), NAMED(RMGUI_A11Y_ELEMENT_TREE),
    NAMED(RMGUI_A11Y_ELEMENT_TABLE), NAMED(RMGUI_A11Y_ELEMENT_COMBO),
    NAMED(RMGUI_A11Y_ELEMENT_DATEPICKER), NAMED(RMGUI_A11Y_ELEMENT_COLORPICKER),
    NAMED(RMGUI_A11Y_ELEMENT_TOAST), NAMED(RMGUI_A11Y_ELEMENT_RICHTEXT),
    NAMED(RMGUI_A11Y_ELEMENT_SPLITTER), NAMED(RMGUI_A11Y_ELEMENT_TOGGLE),
    NAMED(RMGUI_A11Y_ELEMENT_SPINBOX), NAMED(RMGUI_A11Y_ELEMENT_TOOLBAR),
    NAMED(RMGUI_A11Y_ELEMENT_MENUBAR)
};
static const char *const control_names[] = {
    "a11y-target", "a11y-action", "a11y-perform", "a11y-role",
    "a11y-state", "a11y-live", "a11y-orientation", "a11y-lines", "a11y-snapshot"
};
static const char *const control_labels[] = {
    "Next target", "Next action", "Perform action", "Next role",
    "Next state", "Next live", "Next orientation", "Next text line", "Snapshot / specimens"
};
static const char *const sample_names[] = {
    "Semantic gallery", "Announce", "Include details", "Volume", "First row",
    "Options", "First tab", "UTF-8 editor", "Completion", "Copy command",
    "Details section", "Example window", "Indexed list row", "Lazy tree root", "Indexed table row",
    "Editable quest combo", "Calendar grid", "Hue slider", "Status notification", "Formatted help",
    "Pane divider", "Music switch", "Integer coins", "Action toolbar", "Main menus"
};
static const char *const sample_hotspots[] = {
    "a11y-generic", "a11y-button", "a11y-choice", "a11y-slider", "a11y-list",
    "a11y-dropdown", "a11y-tab", "a11y-field", "a11y-progress", "a11y-menu",
    "a11y-section", "a11y-window", "a11y-model-list", "a11y-model-tree", "a11y-model-table",
    "a11y-combo", "a11y-datepicker", "a11y-colorpicker", "a11y-toast", "a11y-richtext",
    "a11y-splitter", "a11y-toggle", "a11y-spinbox", "a11y-toolbar", "a11y-menubar"
};
static struct {
    int entered, rc, hit_x, hit_y, have_pointer, inspect;
    unsigned target, action, role, state, live, orientation, text_line, announcements;
    size_t controls[CONTROL_COUNT], nodes[ELEMENT_COUNT], group, viewport;
    uint32_t scroll;
    rmgui_button_t buttons[CONTROL_COUNT], button;
    rmgui_choice_view_t choice;
    uint8_t selected[1];
    rmgui_slider_t slider;
    rmgui_list_row_t list;
    rmgui_dropdown_t dropdown;
    rmgui_tab_t tab;
    rmgui_tab_item_t tab_items[1];
    uint64_t saved_focus[1];
    uint8_t disabled[1];
    rmgui_field_t field;
    rmgui_field_layout_t field_layout;
    rmgui_progress_t progress;
    rmgui_context_menu_t menu;
    rmgui_window_frame_view_t window;
    rmgui_model_t model;
    rmgui_model_view_t model_list;
    rmgui_tree_t model_tree;
    rmgui_table_t model_table;
    uint64_t model_ids[3];
    int model_width, model_minimum, model_maximum, model_expanded;
    rmgui_a11y_record_t records[ELEMENT_COUNT], control_records[CONTROL_COUNT], group_record;
    uint64_t relations[2];
    char text[TEXT_CAPACITY + 1], announcement[160], receipt[512];
} ap;

typedef struct {
    rmgui_a11y_node_t nodes[TREE_CAPACITY];
    size_t count;
    int refused;
} tree_store_t;

static tree_store_t captured_tree;
static rmgui_a11y_record_t captured_records[TREE_CAPACITY];
static char captured_values[TREE_CAPACITY][TEXT_CAPACITY + 1];
static int collect_node(const rmgui_a11y_node_t *node, void *user);

static uint64_t sample_id(unsigned sample)
{
    return node_id(TAG_EXHIBIT, SAMPLE + sample);
}

static int gallery_model_get(void *user, size_t row, size_t column, rmgui_model_row_t *out)
{
    rmgui_model_row_t item = {0};
    (void)user;
    if (row || column) return -1;
    item.id = 1; item.has_children = 1;
    item.pos_in_set = item.set_size = 1;
    item.expanded = (unsigned char)ap.model_expanded;
    item.text = "Caller-owned row"; item.length = strlen(item.text);
    *out = item;
    return 0;
}
static int gallery_model_find(void *user, uint64_t id, size_t *row)
{
    (void)user;
    *row = id == 1 ? 0 : RMGUI_MODEL_NO_ROW;
    return 0;
}
static int gallery_model_expand(void *user, uint64_t id, int expanded)
{
    (void)user;
    if (id != 1) return -1;
    int before = ap.model_expanded;
    ap.model_expanded = expanded;
    int rc = rmgui_model_rows_changed(&ap.model, 0, 1, RMGUI_MODEL_STATE);
    if (rc) ap.model_expanded = before;
    return rc;
}

static int enter_page(void)
{
    static const char initial[] = "Caf\xc3\xa9 d\xc3\xa9j\xc3\xa0 vu\nSelect UTF-8 bytes, not codepoints.\n";
    if (ap.entered)
        return 0;
    memset(&ap, 0, sizeof ap);
    memset(&captured_tree, 0, sizeof captured_tree);
    memcpy(ap.text, initial, sizeof initial);
    ap.field.multiline = 1;
    ap.field.hint = "UTF-8 editor";
    ap.window.title = sample_names[RMGUI_A11Y_ELEMENT_WINDOW_FRAME];
    ap.target = RMGUI_A11Y_ELEMENT_SLIDER;
    ap.action = RMGUI_A11Y_ACTION_INCREMENT;
    ap.live = RMGUI_A11Y_LIVE_POLITE;
    ap.tab_items[0] = (rmgui_tab_item_t){sample_id(RMGUI_A11Y_ELEMENT_TAB), sample_id(RMGUI_A11Y_ELEMENT_SECTION), 0};
    if (SHOW(rmgui_choice_view_init)(&ap.choice, RMGUI_CHOICE_KIND_CHECK, 1,
            ap.selected, sizeof ap.selected, &sample_names[RMGUI_A11Y_ELEMENT_CHOICE]) != 0 ||
        rmgui_slider_init(&ap.slider, 0, 100, 35) != 0 ||
        rmgui_list_row_init(&ap.list, 1, RMGUI_LIST_ROW_NONE) != 0 ||
        rmgui_dropdown_init(&ap.dropdown, 1, 1, 0) != 0 ||
        rmgui_tab_init(&ap.tab, ap.tab_items, 1, ap.saved_focus, ap.disabled, 1, 0) != 0 ||
        rmgui_field_bind(&ap.field, ap.text, TEXT_CAPACITY) != 0 ||
        rmgui_progress_init(&ap.progress, 100, 35, RMGUI_PROGRESS_DETERMINATE,
                            RMGUI_PROGRESS_HORIZONTAL, "Completion") != 0 ||
        rmgui_context_menu_init(&ap.menu, MENU_ITEMS, RMGUI_CONTEXT_MENU_ACTION_COUNT) != 0)
        return -1;
    static const char *const column_names[] = {"Name"};
    rmgui_table_columns_t columns = {&ap.model_width, &ap.model_minimum,
        &ap.model_maximum, column_names, NULL, 1};
    ap.model_width = 180; ap.model_minimum = 40; ap.model_maximum = 400;
    if (rmgui_model_init(&ap.model, NULL, 1, 28, gallery_model_get, gallery_model_find, NULL))
        return -1;
    ap.model.expand = gallery_model_expand;
    if (rmgui_model_view_init(&ap.model_list, &ap.model, RMGUI_MODEL_SELECT_SINGLE, ap.model_ids, 1) ||
        rmgui_tree_init(&ap.model_tree, &ap.model, 16, RMGUI_MODEL_SELECT_SINGLE, ap.model_ids + 1, 1) ||
        rmgui_table_init(&ap.model_table, &ap.model, &columns, 20,
            RMGUI_MODEL_SELECT_SINGLE, ap.model_ids + 2, 1)) return -1;
    if (widgets_gallery_init() != 0) return -1;
    if (controls_gallery_init() != 0) return -1;
    rmgui_field_select_all(&ap.field);
    (void)snprintf(ap.announcement, sizeof ap.announcement, "Ready. Announce or Perform action updates this live status.");
    ap.entered = 1;
    return 0;
}

static int refresh_records(void)
{
    rmgui_a11y_record_t *r = ap.records;
    memset(&r[0], 0, sizeof r[0]);
    r[0].role = (rmgui_a11y_role_t)roles[ap.role].value;
    r[0].name = sample_names[0];
    r[0].description = "Selectable semantic record; HIDDEN removes this subtree; FOCUSED comes from layout.";
    r[0].states = (uint32_t)states[ap.state].value;
    r[0].orientation = (rmgui_a11y_orientation_t)orientations[ap.orientation].value;
    r[0].live = (rmgui_a11y_live_t)lives[ap.live].value;
    r[0].value_text = "caller-defined integer units";
    r[0].has_numeric = 1;
    r[0].minimum = -10000000000LL;
    r[0].maximum = 10000000000LL;
    r[0].value = ap.slider.value;
    r[0].step = 1;
    r[0].level = 2;
    r[0].pos_in_set = 1;
    r[0].set_size = 12;
    ap.relations[0] = sample_id(RMGUI_A11Y_ELEMENT_FIELD);
    ap.relations[1] = sample_id(RMGUI_A11Y_ELEMENT_PROGRESS);
    r[0].labelled_by = (rmgui_a11y_ids_t){ap.relations, 1};
    r[0].controls = (rmgui_a11y_ids_t){ap.relations + 1, 1};
    r[0].owns = (rmgui_a11y_ids_t){ap.relations, 2};
    r[0].flows_to = (rmgui_a11y_ids_t){ap.relations, 2};
    r[0].active_descendant = ap.relations[0];
    if (SHOW(rmgui_a11y_from_button)(&ap.button, sample_names[1], &r[1]) != 0 ||
        SHOW(rmgui_a11y_from_choice)(&ap.choice.state, 0, ap.choice.labels[0], &r[2]) != 0 ||
        SHOW(rmgui_a11y_from_slider)(&ap.slider, sample_names[3], &r[3]) != 0 ||
        SHOW(rmgui_a11y_from_list_row)(&ap.list, 0, sample_names[4], &r[4]) != 0 ||
        SHOW(rmgui_a11y_from_dropdown)(&ap.dropdown, sample_names[5], &r[5]) != 0 ||
        SHOW(rmgui_a11y_from_tab)(&ap.tab, 0, sample_names[6], &r[6]) != 0 ||
        SHOW(rmgui_a11y_from_field)(&ap.field, sample_names[7], &r[7]) != 0 ||
        SHOW(rmgui_a11y_from_progress)(&ap.progress, NULL, &r[8]) != 0 ||
        SHOW(rmgui_a11y_from_context_menu)(&ap.menu, RMGUI_CONTEXT_MENU_ACTION_COPY, sample_names[9], &r[9]) != 0 ||
        SHOW(rmgui_a11y_from_section)(sample_names[10], &r[10]) != 0 ||
        SHOW(rmgui_a11y_from_window_frame)(&ap.window.state, ap.window.title, &r[11]) != 0 ||
        SHOW(rmgui_a11y_from_list_view)(&ap.model_list, 0, sample_names[12], &r[12]) != 0 ||
        SHOW(rmgui_a11y_from_tree)(&ap.model_tree, 0, sample_names[13], &r[13]) != 0 ||
        SHOW(rmgui_a11y_from_table)(&ap.model_table, 0, RMGUI_MODEL_NO_ROW, sample_names[14], &r[14]) != 0)
        return -1;
    for (unsigned i = RMGUI_A11Y_ELEMENT_COMBO; i <= RMGUI_A11Y_ELEMENT_RICHTEXT; ++i)
        if (widgets_gallery_record(i, sample_names[i], &r[i]) != 0) return -1;
    for (unsigned i = RMGUI_A11Y_ELEMENT_SPLITTER; i <= RMGUI_A11Y_ELEMENT_MENUBAR; ++i)
        if (controls_gallery_record(i, sample_names[i], &r[i]) != 0) return -1;
    r[10].role = RMGUI_A11Y_ROLE_STATUS;
    r[10].live = (rmgui_a11y_live_t)lives[ap.live].value;
    r[10].value_text = ap.announcement;
    for (unsigned i = 0; i < ELEMENT_COUNT; ++i)
        if (SHOW(rmgui_layout_set_a11y)(&g.kernel, ap.nodes[i], &r[i]) != 0)
            return -1;
    return 0;
}

static int add_cell(int parent, unsigned serial, int cell, int height, size_t *index)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, serial),
        cell == SAMPLE ? RMGUI_LAYOUT_NODE_KIND_VBOX : RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_h = cell == SAMPLE ? 0 : dpx(height);
    if (cell == SAMPLE) {
        node.pad_t = dpx(32);
        node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    }
    if (cell == SAMPLE + RMGUI_A11Y_ELEMENT_CONTEXT_MENU) {
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, 0, &style) != 0)
            return -1;
        node.preferred_h = rmgui_context_menu_measure(&ap.menu, &style).h;
    }
    node.focusable = cell != TREE && cell != VIEWPORT && cell != SUMMARY;
    return exhibit_node(&node, parent, cell, index);
}

static int build_page_a11y(int parent)
{
    rmgui_scroll_t scroll = {0};
    rmgui_layout_node_t node;
    size_t body, row;
    if (enter_page() != 0)
        return -1;
    if (add_paragraph(parent, "Operate the specimens or dispatch a host action; Snapshot reveals their live semantic tree.",
        -1, 1, 0, 0) != 0)
        return -1;
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    node = node_new(node_id(TAG_EXHIBIT, VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    if (rmgui_layout_scroll_declare(&g.kernel, node.id, &scroll, &ap.scroll) != 0)
        return -1;
    node.scroll = ap.scroll;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    node.flex = 1;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&node, parent, VIEWPORT, &ap.viewport) != 0)
        return -1;
    node = node_new(node_id(TAG_EXHIBIT, BODY), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    node.gap = dpx(6);
    if (node_append(&node, (int)ap.viewport, &body) != 0 ||
        add_paragraph((int)body, "Tab follows layout focus; hover tests semantic hits. "
            "Next target / action chooses intent; Perform changes the real specimen. "
            "Scroll for UTF-8 ranges, relations and snapshot nodes. No OS bridge is installed.", -1, 0, 0, 0) != 0)
        return -1;
    node = node_new(node_id(TAG_EXHIBIT, GROUP), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    node.gap = dpx(6);
    if (node_append(&node, (int)body, &row) != 0)
        return -1;
    for (unsigned i = 0; i < CONTROL_COUNT; ++i) {
        node = node_new(node_id(TAG_EXHIBIT, i), RMGUI_LAYOUT_NODE_KIND_BUTTON);
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, 0, &style) != 0)
            return -1;
        rmgui_size_t size = rmgui_button_measure(&g.font, &style, control_labels[i], 0);
        node.preferred_w = size.w;
        node.preferred_h = size.h;
        node.text = control_labels[i];
        node.font_px = body_px();
        node.pad_l = node.pad_r = dpx(8);
        node.pad_t = node.pad_b = dpx(5);
        node.focusable = 1;
        if (exhibit_node(&node, (int)row, (int)i, &ap.controls[i]) != 0 ||
            rmgui_a11y_from_button(&ap.buttons[i], control_labels[i], &ap.control_records[i]) != 0 ||
            rmgui_layout_set_a11y(&g.kernel, ap.controls[i], &ap.control_records[i]) != 0)
            return -1;
    }
    if (add_cell((int)body, SUMMARY, SUMMARY, 184, NULL) != 0 ||
        (ap.inspect && add_cell((int)body, TREE, TREE, 22 * (2 * TREE_CAPACITY + 24), NULL) != 0))
        return -1;
    node = node_new(node_id(TAG_EXHIBIT, GROUP + 1), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    node.gap = dpx(4);
    if (node_append(&node, (int)body, &ap.group) != 0 ||
        rmgui_a11y_from_section("Accessible specimen hierarchy", &ap.group_record) != 0 ||
        rmgui_layout_set_a11y(&g.kernel, ap.group, &ap.group_record) != 0)
        return -1;
    for (unsigned i = 0; i < ELEMENT_COUNT; ++i) {
        int sample_parent = i == RMGUI_A11Y_ELEMENT_BUTTON ?
            (int)ap.nodes[RMGUI_A11Y_ELEMENT_GENERIC] : (int)ap.group;
        int height = i == RMGUI_A11Y_ELEMENT_FIELD ? 110 :
            i == RMGUI_A11Y_ELEMENT_WINDOW_FRAME ? 150 : 32;
        if (add_cell(sample_parent, SAMPLE + i, SAMPLE + (int)i, height, &ap.nodes[i]) != 0)
            return -1;
    }
    if (refresh_records() != 0 ||
        (!ap.inspect && add_cell((int)body, TREE, TREE, 22 * (2 * TREE_CAPACITY + 24), NULL) != 0))
        return -1;
    return 0;
}

static void announce(const char *source, int rc, const rmgui_input_result_t *result)
{
    ++ap.announcements;
    (void)snprintf(ap.announcement, sizeof ap.announcement,
        "#%u %s: rc=%d result=%s value=%d consumed=%u", ap.announcements, source, rc,
        result ? name_tail(name_of(INPUT_RESULT_NAMES, NAMES_COUNT(INPUT_RESULT_NAMES),
            result->kind), sizeof "RMGUI_INPUT_RESULT_" - 1) : "unavailable",
        result ? (int)result->value : 0, result ? (unsigned)result->consumed : 0);
    emit_value("a11y-announcement", "%s live=%s", ap.announcement, lives[ap.live].name);
}

static int field_geometry(rmgui_style_resolved_t *style)
{
    const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&g.kernel, ap.nodes[RMGUI_A11Y_ELEMENT_FIELD]);
    return node && resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, ap.field.states, style) == 0 ?
        entry_layout(node, style, &ap.field, &ap.field_layout) : -1;
}

static int window_geometry(rmgui_rect_t box, rmgui_style_resolved_t *style,
                           rmgui_window_frame_window_t *window)
{
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, ap.window.state.states, style) != 0)
        return -1;
    return showcase_window_arrange(style, box, dpx(140), RMGUI_WINDOW_FRAME_CLOSE, 0, window);
}

static int perform_action(void)
{
    static rmgui_a11y_binding_t bindings[ELEMENT_COUNT];
    static rmgui_style_resolved_t slider_style, menu_style, field_style, window_style;
    rmgui_window_frame_window_t window = {0};
    rmgui_input_result_t result = {0};
    static rmgui_rect_t items[ELEMENT_COUNT];
    void *const objects[ELEMENT_COUNT] = {
        NULL, &ap.button, &ap.choice.state, &ap.slider, &ap.list, &ap.dropdown,
        &ap.tab, &ap.field, &ap.progress, &ap.menu, NULL, &ap.window.state,
        &ap.model_list, &ap.model_tree, &ap.model_table,
        widgets_gallery_object(RMGUI_A11Y_ELEMENT_COMBO),
        widgets_gallery_object(RMGUI_A11Y_ELEMENT_DATEPICKER),
        widgets_gallery_object(RMGUI_A11Y_ELEMENT_COLORPICKER),
        widgets_gallery_object(RMGUI_A11Y_ELEMENT_TOAST),
        widgets_gallery_object(RMGUI_A11Y_ELEMENT_RICHTEXT),
        controls_gallery_object(RMGUI_A11Y_ELEMENT_SPLITTER),
        controls_gallery_object(RMGUI_A11Y_ELEMENT_TOGGLE),
        controls_gallery_object(RMGUI_A11Y_ELEMENT_SPINBOX),
        controls_gallery_object(RMGUI_A11Y_ELEMENT_TOOLBAR),
        controls_gallery_object(RMGUI_A11Y_ELEMENT_MENUBAR)
    };
    static const char replacement[] = "Caf\xc3\xa9 d\xc3\xa9j\xc3\xa0 vu\nAccessibility action\n";
    rmgui_a11y_action_t action = {
        (rmgui_a11y_action_kind_t)actions[ap.action].value,
        ap.target == RMGUI_A11Y_ELEMENT_SLIDER ? 75 : 0,
        replacement, sizeof replacement - 1
    };
    memset(bindings, 0, sizeof bindings);
    ap.rc = -1;
    if (resolve(RMGUI_STYLE_CLASS_SLIDER, ap.slider.states, &slider_style) != 0 ||
        resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, 0, &menu_style) != 0 ||
        field_geometry(&field_style) != 0)
        return -1;
    if (window_geometry(node_rect(ap.nodes[RMGUI_A11Y_ELEMENT_WINDOW_FRAME]),
                        &window_style, &window) != 0)
        return -1;
    for (unsigned i = 0; i < ELEMENT_COUNT; ++i) {
        items[i] = node_rect(ap.nodes[i]);
        bindings[i].id = sample_id(i);
        bindings[i].kind = (rmgui_a11y_element_t)elements[i].value;
        bindings[i].element = objects[i];
        bindings[i].item = i == RMGUI_A11Y_ELEMENT_CONTEXT_MENU ? RMGUI_CONTEXT_MENU_ACTION_COPY : 0;
        bindings[i].rect = items[i];
        bindings[i].items = &items[i];
    }
    bindings[RMGUI_A11Y_ELEMENT_SLIDER].style = &slider_style;
    bindings[RMGUI_A11Y_ELEMENT_CONTEXT_MENU].style = &menu_style;
    bindings[RMGUI_A11Y_ELEMENT_FIELD].field_metrics = &ap.field_layout.metrics;
    bindings[RMGUI_A11Y_ELEMENT_FIELD].field_layout = &ap.field_layout;
    bindings[RMGUI_A11Y_ELEMENT_WINDOW_FRAME].item = RMGUI_WINDOW_FRAME_CONTROL_CLOSE;
    bindings[RMGUI_A11Y_ELEMENT_WINDOW_FRAME].window = &window;
    bindings[RMGUI_A11Y_ELEMENT_DATEPICKER].item = SIZE_MAX;
    bindings[RMGUI_A11Y_ELEMENT_RICHTEXT].item = SIZE_MAX;
    ap.rc = SHOW(rmgui_a11y_perform)(&g.kernel, bindings, ELEMENT_COUNT,
                                     sample_id(ap.target), &action, &result);
    note_result("a11y-perform", result);
    announce(name_tail(actions[ap.action].name, sizeof "RMGUI_A11Y_ACTION_" - 1), ap.rc, &result);
    return refresh_records();
}

static int page_event(size_t index, int cell, const rmgui_input_t *input)
{
    rmgui_input_result_t result = {0};
    rmgui_style_resolved_t style;
    if (input->kind == RMGUI_INPUT_KIND_POINTER_MOVE || input->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        ap.hit_x = input->u.pointer.x;
        ap.hit_y = input->u.pointer.y;
        ap.have_pointer = 1;
    }
    if (cell == VIEWPORT || input->kind == RMGUI_INPUT_KIND_WHEEL) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, ap.scroll), input);
    } else if (cell >= 0 && cell < CONTROL_COUNT) {
        result = rmgui_button_input(&ap.buttons[cell], node_rect(index), input);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            switch (cell) {
            case TARGET: ap.target = (ap.target + 1) % NAMES_COUNT(elements); break;
            case ACTION: ap.action = (ap.action + 1) % NAMES_COUNT(actions); break;
            case PERFORM:
                if (perform_action() != 0)
                    note_diagnostic("Accessibility action or metadata refresh refused");
                break;
            case ROLE: ap.role = (ap.role + 1) % NAMES_COUNT(roles); break;
            case STATE: ap.state = (ap.state + 1) % NAMES_COUNT(states); break;
            case LIVE: ap.live = (ap.live + 1) % NAMES_COUNT(lives); break;
            case ORIENTATION: ap.orientation = (ap.orientation + 1) % NAMES_COUNT(orientations); break;
            case LINES: ++ap.text_line; break;
            case SNAPSHOT:
                ap.inspect = !ap.inspect;
                if (ap.inspect) {
                    memset(&captured_tree, 0, sizeof captured_tree);
                    if (rmgui_a11y_walk(rmgui_layout_snapshot(&g.kernel), collect_node, &captured_tree) != 0)
                        note_diagnostic("Accessibility snapshot capture refused");
                    for (size_t i = 0; i < captured_tree.count; ++i) {
                        captured_records[i] = *captured_tree.nodes[i].record;
                        /* Names/descriptions and relation ids are immutable on
                         * this page; field and live-status values are not. */
                        if (captured_records[i].value_text) {
                            (void)snprintf(captured_values[i], sizeof captured_values[i],
                                "%s", captured_records[i].value_text);
                            captured_records[i].value_text = captured_values[i];
                        }
                        captured_tree.nodes[i].record = &captured_records[i];
                    }
                }
                (void)rmgui_scroll_set_offset(rmgui_layout_scroll_state(&g.kernel, ap.scroll),
                    RMGUI_SCROLL_AXES_Y, 0);
                g.structure_dirty = 1;
                break;
            default: break;
            }
        }
    } else if (cell >= SAMPLE && cell < SAMPLE + ELEMENT_COUNT) {
        unsigned sample = (unsigned)(cell - SAMPLE);
        rmgui_rect_t rect = node_rect(index);
        switch (sample) {
        case RMGUI_A11Y_ELEMENT_BUTTON:
            result = rmgui_button_input(&ap.button, rect, input);
            break;
        case RMGUI_A11Y_ELEMENT_CHOICE:
            result = SHOW(rmgui_choice_event)(&ap.choice, &rect, input);
            break;
        case RMGUI_A11Y_ELEMENT_SLIDER:
            if (resolve(RMGUI_STYLE_CLASS_SLIDER, ap.slider.states, &style) == 0)
                result = rmgui_slider_input(&ap.slider, &style, rect, input);
            break;
        case RMGUI_A11Y_ELEMENT_FIELD: {
            size_t selected = ap.field.caret > ap.field.anchor ?
                ap.field.caret - ap.field.anchor : ap.field.anchor - ap.field.caret;
            if (input->kind == RMGUI_INPUT_KIND_TEXT &&
                input->u.text.length > ap.field.capacity - ap.field.length + selected) {
                result.kind = RMGUI_INPUT_RESULT_REFUSED;
                result.consumed = 1;
            } else if (field_geometry(&style) == 0) {
                result = rmgui_field_input(&ap.field, &ap.field_layout, rect, input);
            }
            break;
        }
        case RMGUI_A11Y_ELEMENT_CONTEXT_MENU: {
            const rmgui_ui_t ui = {.theme = &g.style, .font_px = SHEET_FONT_PX,
                .scale_percent = g.scale_percent, .skins = assets_binding()};
            result = SHOW(rmgui_context_menu_event)(&ui, &ap.menu, rect, input);
            break;
        }
        case RMGUI_A11Y_ELEMENT_WINDOW_FRAME: {
            rmgui_window_frame_window_t window;
            if (window_geometry(rect, &style, &window) == 0)
                result = SHOW(rmgui_window_frame_event)(&ap.window, &window, input);
            break;
        }
        case RMGUI_A11Y_ELEMENT_SPLITTER:
        case RMGUI_A11Y_ELEMENT_TOGGLE:
        case RMGUI_A11Y_ELEMENT_SPINBOX:
        case RMGUI_A11Y_ELEMENT_TOOLBAR:
        case RMGUI_A11Y_ELEMENT_MENUBAR:
            result = controls_gallery_event(sample, rect, input);
            break;
        default:
            if (input->kind == RMGUI_INPUT_KIND_POINTER_RELEASE ||
                (input->kind == RMGUI_INPUT_KIND_KEY && input->u.key.key == RMGUI_INPUT_KEY_ENTER)) {
                ap.target = sample;
                result.consumed = 1;
            }
            break;
        }
        if (result.kind != RMGUI_INPUT_RESULT_NONE)
            announce(sample_names[sample], 0, &result);
    }
    if (refresh_records() != 0)
        note_diagnostic("Accessibility metadata refused; caller snapshot storage is required");
    note_result("accessibility", result);
    damage_full();
    return result.consumed;
}

static int collect_node(const rmgui_a11y_node_t *node, void *user)
{
    tree_store_t *store = user;
    if (store->count == TREE_CAPACITY) {
        store->refused = 1;
        return -1;
    }
    store->nodes[store->count++] = *node;
    return 0;
}

static void paint_line(rmgui_target_t *target, int prepare,
    const rmgui_layout_snapshot_node_t *node, int row, const char *text)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
        node->rect.x + dpx(4), node->rect.y + dpx(22 * row), text, strlen(text),
        body_px(), g.style.colors.text);
}

static void paint_named(rmgui_target_t *target, int prepare,
    const rmgui_layout_snapshot_node_t *node, int row, const char *label,
    const named_t *table, size_t count, int value, size_t prefix)
{
    shown_line_t line = {0};
    shown_line_printf(&line, "%s", label);
    shown_line_name(&line, table, count, value, prefix);
    shown_line_paint(target, prepare, &line, node->rect, node->clip,
        node->rect.x + dpx(4), node->rect.y + dpx(22 * row), g.style.colors.text);
}

static void paint_summary(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char text[160];
    paint_named(target, prepare, node, 0, "rmgui_a11y_element_t: ", elements, NAMES_COUNT(elements),
        elements[ap.target].value, sizeof "RMGUI_A11Y_ELEMENT_" - 1);
    paint_named(target, prepare, node, 1, "rmgui_a11y_action_kind_t: ", actions, NAMES_COUNT(actions),
        actions[ap.action].value, sizeof "RMGUI_A11Y_ACTION_" - 1);
    paint_named(target, prepare, node, 2, "rmgui_a11y_role_t: ", roles, NAMES_COUNT(roles),
        roles[ap.role].value, sizeof "RMGUI_A11Y_ROLE_" - 1);
    paint_named(target, prepare, node, 3, "rmgui_a11y_state_t: ", states, NAMES_COUNT(states),
        states[ap.state].value, sizeof "RMGUI_A11Y_STATE_" - 1);
    paint_named(target, prepare, node, 4, "rmgui_a11y_live_t: ", lives, NAMES_COUNT(lives),
        lives[ap.live].value, sizeof "RMGUI_A11Y_LIVE_" - 1);
    paint_named(target, prepare, node, 5, "rmgui_a11y_orientation_t: ", orientations, NAMES_COUNT(orientations),
        orientations[ap.orientation].value, sizeof "RMGUI_A11Y_ORIENTATION_" - 1);
    (void)snprintf(text, sizeof text, "%d roles; latest action rc=%d (1 unsupported, -1 invalid)",
        (int)SHOW(RMGUI_A11Y_ROLE_COUNT), ap.rc);
    paint_line(target, prepare, node, 6, text);
    paint_line(target, prepare, node, 7, ap.announcement);
}

static void paint_tree(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    static tree_store_t store;
    rmgui_a11y_visit_fn visitor = collect_node;
    rmgui_a11y_node_t focus, hit;
    rmgui_a11y_text_range_t range;
    rmgui_a11y_text_line_t text_line;
    rmgui_style_resolved_t style;
    char text[256];
    int row = 0;
    memset(&store, 0, sizeof store);
    paint_line(target, prepare, node, row++, "rmgui_a11y_binding_t routes ids to public element state and current geometry.");
    paint_line(target, prepare, node, row++, "rmgui_a11y_action_t carries intent, signed numeric value or borrowed UTF-8 text.");
    paint_line(target, prepare, node, row++, "rmgui_a11y_record_t: signed 64-bit caller units; relations use ordered rmgui_a11y_ids_t.");
    paint_line(target, prepare, node, row++, ap.records[0].value_text);
    paint_line(target, prepare, node, row++, "PRESS: button, choice, list row, dropdown, tab, menu item and window control.");
    paint_line(target, prepare, node, row++, "INCREMENT / DECREMENT: slider and progress. SET_VALUE: those plus field UTF-8.");
    paint_line(target, prepare, node, row++, "FOCUS / SCROLL_INTO_VIEW: layout. SHOW_MENU: dropdown. Unsupported returns 1.");
    (void)snprintf(text, sizeof text, "Gallery numeric=%" PRId64 " [%" PRId64 ", %" PRId64 "] step=%" PRId64,
        ap.records[0].value, ap.records[0].minimum, ap.records[0].maximum, ap.records[0].step);
    paint_line(target, prepare, node, row++, text);
    (void)snprintf(text, sizeof text, "level=%u position=%u/%u labelled_by=%zu controls=%zu owns=%zu flows_to=%zu active=%" PRIu64,
        ap.records[0].level, ap.records[0].pos_in_set, ap.records[0].set_size,
        ap.records[0].labelled_by.count, ap.records[0].controls.count, ap.records[0].owns.count,
        ap.records[0].flows_to.count, ap.records[0].active_descendant);
    paint_line(target, prepare, node, row++, text);
    (void)snprintf(text, sizeof text, "labelled_by=[%" PRIu64 "] controls=[%" PRIu64 "]",
        ap.records[0].labelled_by.ids[0], ap.records[0].controls.ids[0]);
    paint_line(target, prepare, node, row++, text);
    (void)snprintf(text, sizeof text, "owns / flows_to=[%" PRIu64 ", %" PRIu64 "] (ordered targets)",
        ap.records[0].owns.ids[0], ap.records[0].owns.ids[1]);
    paint_line(target, prepare, node, row++, text);
    paint_line(target, prepare, node, row++, ap.records[0].description);
    paint_line(target, prepare, node, row++, "Latest live announcement (host log, not an OS announcement):");
    paint_line(target, prepare, node, row++, ap.announcement);
    if (SHOW(rmgui_a11y_focus)(snapshot, &focus) == 0)
        (void)snprintf(text, sizeof text, "Layout focus: %s id=%" PRIu64, focus.record->name, focus.id);
    else
        (void)snprintf(text, sizeof text, "Layout focus: no included semantic focus");
    paint_line(target, prepare, node, row++, text);
    if (SHOW(rmgui_a11y_hit_test)(snapshot, ap.have_pointer ? ap.hit_x : node_rect(ap.nodes[3]).x,
            ap.have_pointer ? ap.hit_y : node_rect(ap.nodes[3]).y, &hit) == 0)
        (void)snprintf(text, sizeof text, "Pointer semantic hit: %s id=%" PRIu64, hit.record->name, hit.id);
    else
        (void)snprintf(text, sizeof text, "Pointer semantic hit: none (clipping and hidden subtrees apply)");
    paint_line(target, prepare, node, row++, text);
    if (field_geometry(&style) == 0 && SHOW(rmgui_a11y_text_range)(&ap.field, &ap.field_layout, &range) == 0) {
        size_t line = range.line_count ? ap.text_line % range.line_count : 0;
        (void)snprintf(text, sizeof text, "rmgui_a11y_text_range_t: %zu UTF-8 bytes; caret=%zu selection=[%zu,%zu) lines=%zu",
            range.length, range.caret, range.selection_start, range.selection_end, range.line_count);
        paint_line(target, prepare, node, row++, text);
        (void)snprintf(text, sizeof text, "Caret rectangle: %d,%d %dx%d; selection and line offsets are byte boundaries",
            range.caret_rect.x, range.caret_rect.y, range.caret_rect.w, range.caret_rect.h);
        paint_line(target, prepare, node, row++, text);
        if (SHOW(rmgui_a11y_text_line)(&ap.field, &ap.field_layout, line, &text_line) == 0) {
            (void)snprintf(text, sizeof text, "rmgui_a11y_text_line_t #%zu: [%zu,%zu) next=%zu visible=%u rect=%d,%d %dx%d",
                line, text_line.start, text_line.end, text_line.next, (unsigned)text_line.visible,
                text_line.rect.x, text_line.rect.y, text_line.rect.w, text_line.rect.h);
            paint_line(target, prepare, node, row++, text);
        } else {
            paint_line(target, prepare, node, row++, "Text line query refused; no fabricated boundaries.");
        }
    } else {
        paint_line(target, prepare, node, row++, "Text range refused: field layout must be current.");
    }
    paint_line(target, prepare, node, row++, ap.inspect ?
        "Captured visible semantic nodes (before opening inspector); indentation = depth." :
        "Live semantic nodes: indentation = depth; parent = annotated ancestor.");
    if (ap.inspect) {
        store = captured_tree;
    } else if (SHOW(rmgui_a11y_walk)(snapshot, visitor, &store) != 0 || store.refused) {
        paint_line(target, prepare, node, row++, "Tree refused: invalid snapshot or caller's 32-node storage exceeded.");
        return;
    }
    for (size_t i = 0; i < store.count; ++i) {
        const rmgui_a11y_node_t *item = &store.nodes[i];
        const rmgui_a11y_record_t *record = item->record;
        shown_line_t line = {0};
        shown_line_printf(&line, "%*s", (int)(item->depth * 2), "");
        shown_line_name(&line, roles, NAMES_COUNT(roles), record->role, sizeof "RMGUI_A11Y_ROLE_" - 1);
        shown_line_printf(&line, " %s value=%" PRId64 " states=0x%04x parent=%" PRIu64,
            record->name ? record->name : "", record->value, (unsigned)record->states, item->parent_id);
        shown_line_paint(target, prepare, &line, node->rect, node->clip, node->rect.x + dpx(4),
            node->rect.y + dpx(22 * row++), g.style.colors.text);
        (void)snprintf(text, sizeof text,
            "  id=%" PRIu64 " index=%zu paint=%zu depth=%zu rect=%d,%d %dx%d",
            item->id, item->index, item->paint_index, item->depth,
            item->rect.x, item->rect.y, item->rect.w, item->rect.h);
        paint_line(target, prepare, node, row++, text);
    }
}

static rmgui_ui_t specimen_ui(rmgui_target_t *target, rmgui_rect_t clip)
{
    return (rmgui_ui_t){
        .target = target, .font = &g.font, .clip = show_scope_clip(target, clip),
        .theme = &g.style, .font_px = SHEET_FONT_PX, .scale_percent = g.scale_percent,
        .skins = assets_binding()
    };
}

static void paint_field_specimen(rmgui_target_t *target, int prepare,
                                 const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t style;
    int focused = (ap.field.states & RMGUI_STYLE_STATE_FOCUSED) != 0;
    if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, ap.field.states, &style) != 0)
        return;
    if (g.skin != 0) {
        paint_entry(target, prepare, node, &style, &ap.field, &ap.field_layout, focused);
        return;
    }
    const rmgui_ui_t ui = specimen_ui(target, node->clip);
    const rmgui_layout_snapshot_node_t local = {.rect = show_local_rect(target, node->rect)};
    if (entry_layout(&local, &style, &ap.field, &ap.field_layout) != 0) {
        showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &style);
        return;
    }
    if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
        SHOW(rmgui_field_prepare)(&ui, &ap.field, &ap.field_layout) != 0) {
        rmgui_target_refuse(target, "field specimen preparation failed");
        return;
    }
    rmgui_field_caret_t caret = focused && caret_is_visible() ?
        RMGUI_FIELD_CARET_SHOWN : RMGUI_FIELD_CARET_HIDDEN;
    if (!prepare && SHOW(rmgui_field_draw)(&ui, &ap.field, &ap.field_layout, local.rect, caret) != 0)
        rmgui_target_refuse(target, "field specimen draw failed");
}

static void paint_window_specimen(rmgui_target_t *target, int prepare,
                                  const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t style;
    rmgui_window_frame_window_t window;
    if (window_geometry(node->rect, &style, &window) != 0)
        return;
    if (g.skin != 0) {
        showcase_rmgui_window_frame_paint(target, prepare, &g.font, &style, &window,
            node->clip, ap.window.title, &ap.window.state);
        return;
    }
    const rmgui_ui_t ui = specimen_ui(target, node->clip);
    rmgui_window_frame_window_t local;
    show_local_window(&local, target, &window);
    if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
        SHOW(rmgui_window_frame_prepare)(&ui, &ap.window, &local) != 0) {
        rmgui_target_refuse(target, "window specimen preparation failed");
        return;
    }
    if (!prepare && (SHOW(rmgui_window_frame_draw)(&ui, &ap.window, &local) != 0 ||
                     SHOW(rmgui_window_frame_draw_opening)(&ui, &ap.window, &local) != 0))
        rmgui_target_refuse(target, "window specimen draw failed");
}

static void page_paint(rmgui_target_t *target, int prepare, size_t index,
    const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t style;
    (void)index;
    if (cell == VIEWPORT) {
        paint_scroll_default(target, prepare,
            rmgui_layout_scroll_state(&g.kernel, ap.scroll), node->clip, &g.style);
        return;
    }
    if (cell == SUMMARY) {
        paint_summary(target, prepare, node);
        return;
    }
    if (cell == TREE) {
        paint_tree(target, prepare, node);
        return;
    }
    if (cell >= 0 && cell < CONTROL_COUNT) {
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, ap.buttons[cell].states, &style) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &style, node->rect, node->clip, control_labels[cell]);
        return;
    }
    if (cell < SAMPLE || cell >= SAMPLE + ELEMENT_COUNT)
        return;
    unsigned sample = (unsigned)(cell - SAMPLE);
    switch (sample) {
    case RMGUI_A11Y_ELEMENT_BUTTON:
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, ap.button.states, &style) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &style, node->rect, node->clip, sample_names[sample]);
        break;
    case RMGUI_A11Y_ELEMENT_CHOICE: {
        const rmgui_ui_t ui = {
            .target = target, .font = &g.font, .clip = show_scope_clip(target, node->clip),
            .theme = &g.style, .font_px = SHEET_FONT_PX, .scale_percent = g.scale_percent,
            .skins = assets_binding()
        };
        if (prepare || target->kind == RMGUI_TARGET_CPU) {
            if (SHOW(rmgui_choice_prepare)(&ui, &ap.choice, 0) != 0)
                break;
        }
        if (!prepare)
            (void)SHOW(rmgui_choice_draw)(&ui, &ap.choice, 0, show_local_rect(target, node->rect));
        break;
    }
    case RMGUI_A11Y_ELEMENT_SLIDER:
        if (resolve(RMGUI_STYLE_CLASS_SLIDER, ap.slider.states, &style) == 0)
            showcase_rmgui_slider_paint(target, prepare, &style, node->rect, node->clip, &ap.slider, NULL, 0);
        break;
    case RMGUI_A11Y_ELEMENT_FIELD:
        paint_field_specimen(target, prepare, node);
        break;
    case RMGUI_A11Y_ELEMENT_PROGRESS:
        if (resolve(RMGUI_STYLE_CLASS_PROGRESS, 0, &style) == 0)
            showcase_rmgui_progress_paint(target, prepare, &g.font, &style, node->rect, node->clip, &ap.progress, "Completion");
        break;
    case RMGUI_A11Y_ELEMENT_CONTEXT_MENU: {
        const rmgui_ui_t ui = specimen_ui(target, node->clip);
        if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
            SHOW(rmgui_context_menu_prepare)(&ui, &ap.menu) != 0) {
            rmgui_target_refuse(target, "menu specimen preparation failed");
            break;
        }
        if (!prepare && SHOW(rmgui_context_menu_draw)(&ui, &ap.menu,
                show_local_rect(target, node->rect)) != 0)
            rmgui_target_refuse(target, "menu specimen draw failed");
        break;
    }
    case RMGUI_A11Y_ELEMENT_WINDOW_FRAME:
        paint_window_specimen(target, prepare, node);
        break;
    case RMGUI_A11Y_ELEMENT_SPLITTER:
    case RMGUI_A11Y_ELEMENT_TOGGLE:
    case RMGUI_A11Y_ELEMENT_SPINBOX:
    case RMGUI_A11Y_ELEMENT_TOOLBAR:
    case RMGUI_A11Y_ELEMENT_MENUBAR:
        controls_gallery_paint(sample, target, prepare, node->rect, node->clip);
        break;
    default: {
        shown_line_t line = {0};
        shown_line_name(&line, elements, NAMES_COUNT(elements), elements[sample].value,
            sizeof "RMGUI_A11Y_ELEMENT_" - 1);
        shown_line_printf(&line, ": %s | ", sample_names[sample]);
        shown_line_name(&line, roles, NAMES_COUNT(roles), ap.records[sample].role, sizeof "RMGUI_A11Y_ROLE_" - 1);
        shown_line_printf(&line, " value=%" PRId64 " states=0x%04x%s", ap.records[sample].value,
            (unsigned)ap.records[sample].states,
            sample == RMGUI_A11Y_ELEMENT_DROPDOWN && ap.dropdown.open ? " menu open" : "");
        shown_line_paint(target, prepare, &line, node->rect, node->clip,
            node->rect.x + dpx(4), node->rect.y + dpx(4), g.style.colors.text);
        break;
    }
    }
}

static int page_hotspots(void)
{
    for (unsigned i = 0; i < CONTROL_COUNT; ++i)
        if (push_hotspot(control_names[i], control_labels[i], g.page, node_rect(ap.controls[i])) != 0)
            return -1;
    for (unsigned i = 0; i < ELEMENT_COUNT; ++i)
        if (push_hotspot(sample_hotspots[i], sample_names[i], g.page, node_rect(ap.nodes[i])) != 0)
            return -1;
    rmgui_style_resolved_t style;
    if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, ap.menu.states, &style) == 0 &&
        push_hotspot("a11y-menu-copy", "Copy menu command", g.page,
            rmgui_context_menu_action_rect(&ap.menu, &style,
                node_rect(ap.nodes[RMGUI_A11Y_ELEMENT_CONTEXT_MENU]),
                RMGUI_CONTEXT_MENU_ACTION_COPY)) != 0)
        return -1;
    rmgui_window_frame_window_t window;
    if (window_geometry(node_rect(ap.nodes[RMGUI_A11Y_ELEMENT_WINDOW_FRAME]),
                        &style, &window) == 0 &&
        push_hotspot("a11y-window-close", "Close specimen window", g.page, window.close_button) != 0)
        return -1;
    rmgui_a11y_text_range_t range;
    rmgui_a11y_node_t focus;
    size_t caret = 0, start = 0, end = 0;
    int text_rc = -1;
    static tree_store_t store;
    memset(&store, 0, sizeof store);
    int walk_rc = SHOW(rmgui_a11y_walk)(rmgui_layout_snapshot(&g.kernel), collect_node, &store);
    uint64_t focus_id = 0;
    if (field_geometry(&style) == 0)
        text_rc = rmgui_a11y_text_range(&ap.field, &ap.field_layout, &range);
    if (text_rc == 0) {
        caret = range.caret;
        start = range.selection_start;
        end = range.selection_end;
    }
    if (rmgui_a11y_focus(rmgui_layout_snapshot(&g.kernel), &focus) == 0)
        focus_id = focus.id;
    (void)snprintf(ap.receipt, sizeof ap.receipt,
        "target=%u action=%u rc=%d slider=%d checked=%u caret=%zu selection=%zu,%zu focus=%" PRIu64
        " role=%u state=%u live=%u orientation=%u announcements=%u text_rc=%d dropdown=%u tree=%zu walk_rc=%d",
        ap.target, ap.action, ap.rc, (int)ap.slider.value, (unsigned)ap.selected[0], caret, start, end,
        focus_id, ap.role, ap.state, ap.live, ap.orientation, ap.announcements, text_rc,
        (unsigned)ap.dropdown.open, store.count, walk_rc);
    if (push_hotspot("a11y-readout", ap.receipt, g.page, node_rect(ap.viewport)) != 0)
        return -1;
    static char captured_state[96];
    int64_t captured_slider = -1;
    for (size_t i = 0; i < captured_tree.count; ++i)
        if (captured_tree.nodes[i].id == sample_id(RMGUI_A11Y_ELEMENT_SLIDER))
            captured_slider = captured_tree.nodes[i].record->value;
    (void)snprintf(captured_state, sizeof captured_state, "inspect=%d captured=%zu slider=%" PRId64,
        ap.inspect, captured_tree.count, captured_slider);
    if (push_hotspot("a11y-snapshot-state", captured_state, g.page, node_rect(ap.viewport)) != 0)
        return -1;
    return push_hotspot("a11y-scroll", "Accessibility viewport", g.page, node_rect(ap.viewport));
}

static int page_command(int command)
{
    rmgui_style_resolved_t style;
    size_t focused;
    if (command != RMGUI_SHOWCASE_COMMAND_SELECT_ALL ||
        rmgui_focus_node(&g.kernel, &focused) != 0 ||
        focused != ap.nodes[RMGUI_A11Y_ELEMENT_FIELD])
        return 0;
    rmgui_field_select_all(&ap.field);
    if (field_geometry(&style) != 0 || refresh_records() != 0)
        note_diagnostic("Accessibility selection or metadata refresh refused");
    return 1;
}

static void page_leave(void)
{
    ap.entered = 0;
    widgets_gallery_leave();
}

const page_hooks_t A11Y_PAGE = {
    build_page_a11y, page_paint, page_event, page_hotspots, page_leave, NULL, NULL, page_command
};
