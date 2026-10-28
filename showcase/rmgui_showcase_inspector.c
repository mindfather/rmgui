/*
 * rmgui_showcase_inspector.c — the inspector column: the group tabs, the
 * open tab's rows in one scrolled list, the actions, and group selection.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* One control node of a variable row. `kind` decides the painter; the role
 * decides what the pointer does with it. A track and a named value's cycle
 * are `elastic`: they fill what the fixed controls of their row leave. */
static int add_control(rmgui_layout_node_t *node, int parent, unsigned tag_index,
                       rmgui_layout_node_kind_t kind, int width, int elastic,
                       role_kind_t role, int variable, int channel, size_t *out_index)
{
    size_t index = 0;
    node_init(node, node_id(TAG_VAR_CONTROL, tag_index), kind);
    node->preferred_w = width;
    node->preferred_h = dpx(VAR_ROW_H);
    if (elastic) {
        node->flex = 1;
        node->min_w = width;
    }
    node->focusable = role == ROLE_VAR_STEP || role == ROLE_VAR_CYCLE ||
                              role == ROLE_VAR_VALUE
                          ? 1u : 0u;
    if (node_append(node, parent, &index) != 0)
        return -1;
    g.roles[index].role = role;
    g.roles[index].variable = variable;
    g.roles[index].channel = channel;
    if (out_index != NULL)
        *out_index = index;
    return 0;
}

static const char *field_caption(const rmgui_style_field_t *row)
{
    const char *name = rmgui_style_field_name(row);
    if ((rmgui_style_section_t)row->section == RMGUI_STYLE_SECTION_DESKTOP &&
        strncmp(name, "start-orb-palette-", sizeof "start-orb-palette-" - 1u) == 0) {
        static const char *const captions[] = {
            "tray-fallback-palette-1", "tray-fallback-palette-2", "tray-fallback-palette-3"};
        size_t digit = sizeof "start-orb-palette-" - 1u;
        if (name[digit] >= '1' && name[digit] <= '3')
            return captions[name[digit] - '1'];
    }
    return name;
}

/*
 * One schema row, one control row. The row's shape comes from the field's
 * kind: a metric gets a track plus single-unit steps, a colour gets one track
 * per RGBA channel, and text styles and spring presets cycle their three names.
 *
 * The row spaces its two children apart (RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN):
 * the label at the left, the controls at the right in a box VAR_CONTROLS_W
 * wide on every row, so every row's controls line up in one column.
 *
 * The label is the FIELD alone: the group header already names the
 * section, and the node is intrinsic so a long name widens the column instead
 * of being cut off. A row whose field moves nothing this page resolves is
 * painted dim and labelled `* name`: the control still edits the declaration
 * (and the export carries it), but the page refuses to imply otherwise.
 */
static int add_variable_row(rmgui_layout_node_t *node, int parent, int slot,
                            const rmgui_style_field_t *row,
                            const rmgui_style_snapshot_t *style)
{
    rmgui_variable_t *var = &g.variables[slot];
    size_t line_index = 0;
    size_t label_index = 0;
    size_t controls_index = 0;
    size_t value_index = 0;
    unsigned base = (unsigned)slot * 8u;
    int label_slot = -1;
    int channel;
    int box;
    const char *name = SHOW(rmgui_style_field_name)(row);
    const char *caption = field_caption(row);

    memset(var, 0, sizeof *var);
    var->kind = var_kind_of(row);
    var->minimum = row->min;
    var->maximum = row->max;
    (void)snprintf(var->label, sizeof var->label, "%s.%s",
                   SHOW(rmgui_style_schema_section_name)(
                       (rmgui_style_section_t)row->section),
                   name);
    var->live = style == NULL ? 1 : field_moves_a_pixel(style, row);
    var->consumer = var->live ? "" : consumer_of(row);
    (void)snprintf(var->field, sizeof var->field, "%s%s",
                   var->live ? "" : "* ", caption);
    g.variable_rows[slot] = row;

    node_init(node, node_id(TAG_VAR_ROW, (unsigned)slot), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node->gap = dpx(VAR_GAP);
    node->preferred_h = dpx(VAR_ROW_H);
    node->align = RMGUI_LAYOUT_ALIGN_CENTER;
    node->main_align = SHOW(RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN);
    if (node_append(node, parent, &line_index) != 0)
        return -1;
    g.variable_nodes[slot] = line_index;

    if (var->live) {
        if (add_label((int)line_index, caption, -1, 0, dpx(VAR_ROW_H),
                      &label_index) != 0)
            return -1;
    } else {
        const char *text = text_slot(&label_slot, "* %s", caption);
        if (add_label((int)line_index, text, label_slot, 1, dpx(VAR_ROW_H),
                      &label_index) != 0)
            return -1;
    }
    g.variable_labels[slot] = label_index;

    node_init(node, node_id(TAG_VAR_CONTROLS, (unsigned)slot),
              RMGUI_LAYOUT_NODE_KIND_HBOX);
    node->gap = dpx(VAR_GAP);
    node->preferred_w = node->min_w = dpx(VAR_CONTROLS_W);
    node->preferred_h = dpx(VAR_ROW_H);
    node->align = RMGUI_LAYOUT_ALIGN_CENTER;
    if (node_append(node, (int)line_index, &controls_index) != 0)
        return -1;
    box = (int)controls_index;

    switch (var->kind) {
    case RMGUI_VAR_COLOR:
        for (channel = 0; channel < RMGUI_SHOWCASE_MAX_CHANNELS; ++channel) {
            size_t track = 0;
            if (add_control(node, box, base + (unsigned)channel, RMGUI_LAYOUT_NODE_KIND_FIXED,
                            dpx(VAR_TRACK_MIN_W), 1, ROLE_VAR_TRACK, slot, channel,
                            &track) != 0)
                return -1;
            g.variable_tracks[slot][channel] = track;
        }
        var->track_count = RMGUI_SHOWCASE_MAX_CHANNELS;
        break;
    case RMGUI_VAR_SPRING:
    case RMGUI_VAR_TEXT_STYLE:
        if (add_control(node, box, base + 5u, RMGUI_LAYOUT_NODE_KIND_BUTTON,
                        dpx(VAR_TRACK_MIN_W), 1, ROLE_VAR_CYCLE, slot, 0, NULL) != 0)
            return -1;
        var->track_count = 0;
        break;
    case RMGUI_VAR_INT:
    default: {
        size_t track = 0;
        if (add_control(node, box, base + 6u, RMGUI_LAYOUT_NODE_KIND_BUTTON, dpx(VAR_STEP_W), 0,
                        ROLE_VAR_STEP, slot, -1, NULL) != 0 ||
            add_control(node, box, base + 0u, RMGUI_LAYOUT_NODE_KIND_FIXED, dpx(VAR_TRACK_MIN_W),
                        1, ROLE_VAR_TRACK, slot, 0, &track) != 0 ||
            add_control(node, box, base + 7u, RMGUI_LAYOUT_NODE_KIND_BUTTON, dpx(VAR_STEP_W), 0,
                        ROLE_VAR_STEP, slot, 1, NULL) != 0)
            return -1;
        g.variable_tracks[slot][0] = track;
        var->track_count = 1;
        break;
    }
    }
    /* Node ids are (row, control) pairs: channels 0..3, the value entry 4,
     * the named-value cycle 5, the two metric steps 6 and 7. Distinct ids are
     * a kernel requirement, not a style. */
    if (add_control(node, box, base + 4u, RMGUI_LAYOUT_NODE_KIND_FIXED, dpx(VAR_VALUE_W), 0,
                    ROLE_VAR_VALUE, slot, 0, &value_index) != 0)
        return -1;
    g.variable_values[slot] = value_index;
    return 0;
}

/*
 * The width one declared child cannot give up: a flexible child shrinks to
 * its own `min_w` and no further, a fixed one keeps what it asked for, and a
 * label that asked for nothing is worth what its text measures — the same
 * three answers the kernel's own measure/shrink pass gives, read off the
 * nodes this file just declared rather than restated from the constants.
 *
 * `min_w` and `preferred_w` are OUTER widths, the same box the kernel
 * clamps and arranges; only a measured label is CONTENT, so only that answer
 * gets the node's padding added to it. Adding the padding to all three was a
 * double count that made this minimum — and with it the inspector column —
 * two pads too wide per control.
 */
static int child_min_w(const rmgui_layout_node_t *child)
{
    int minimum = child->min_w;
    if (child->flex == 0) {
        int fixed = child->preferred_w;
        if (fixed == 0 && child->text != NULL &&
            child->overflow != RMGUI_LAYOUT_OVERFLOW_WRAP)
            fixed = rmgui_font_measure(&g.font, child->text,
                                       strlen(child->text), child->font_px) +
                    child->pad_l + child->pad_r;
        if (fixed > minimum)
            minimum = fixed;
    }
    return minimum + child->mar_l + child->mar_r;
}

/*
 * The narrowest the inspector can be arranged and still have every control
 * inside it: the widest of its rows, each measured as the sum of what its own
 * children cannot give up plus the gaps between them. A column narrower than
 * this does not shrink a row — it spills the row's tail (the value readout)
 * past its own edge, where `clipped` makes it unfocusable and unclickable.
 *
 * Reading the arranged declaration keeps this honest: add a control to a row,
 * or a row to the column, and the minimum follows it with nothing to update.
 */
static int inspector_min_w(rmgui_layout_node_t *node, size_t column_index)
{
    int row = rmgui_layout_links(&g.kernel, column_index).first_child;
    int widest = 0;
    for (; row >= 0; row = rmgui_layout_links(&g.kernel, (size_t)row).next_sibling) {
        int child = rmgui_layout_links(&g.kernel, (size_t)row).first_child;
        int total;
        int gap;
        int children = 0;
        if (rmgui_layout_node_get(&g.kernel, (size_t)row, node) != 0)
            memset(node, 0, sizeof *node);
        if (node->kind != RMGUI_LAYOUT_NODE_KIND_HBOX)
            continue;
        total = node->pad_l + node->pad_r;
        gap = node->gap;
        for (; child >= 0;
             child = rmgui_layout_links(&g.kernel, (size_t)child).next_sibling) {
            if (rmgui_layout_node_get(&g.kernel, (size_t)child, node) != 0)
                memset(node, 0, sizeof *node);
            total += child_min_w(node);
            ++children;
        }
        if (children > 1)
            total += (children - 1) * gap;
        if (total > widest)
            widest = total;
    }
    return widest;
}

/*
 * The same minimum for a field whether or not its tab is open, at its
 * widest spelling (`* `-prefixed, as a row that moves nothing here is
 * labelled): the label, a gap and the controls box add_variable_row gives
 * every row. The rows built from those nodes are still measured directly
 * (inspector_min_w), and the wider of the two wins, so a drift here costs
 * stability, never containment.
 */
static int row_min_w(const rmgui_style_field_t *row)
{
    char label[RMGUI_SHOWCASE_LINE_CAP];
    (void)snprintf(label, sizeof label, "* %s", field_caption(row));
    return rmgui_font_measure(&g.font, label, strlen(label), body_px()) + dpx(VAR_GAP) +
           dpx(VAR_CONTROLS_W);
}

/* The widest schema row any tab of any page can show. */
static int fields_min_w(void)
{
    int widest = 0;
    int section;
    for (section = 0; section < (int)RMGUI_STYLE_SECTION_COUNT; ++section) {
        size_t count = 0;
        const rmgui_style_field_t *rows = rmgui_style_schema_section_fields(
            (rmgui_style_section_t)section, &count);
        size_t i;
        for (i = 0; i < count; ++i) {
            int w = row_min_w(&rows[i]);
            if (w > widest)
                widest = w;
        }
    }
    return widest;
}

/* The group strip of `page`: every tab at its measured width. */
static int strip_w(const rmgui_style_resolved_t *tab_rs, int page)
{
    int groups = group_count_of(page);
    int w = (groups - 1) * dpx(VAR_GAP);
    int group;
    for (group = 0; group < groups; ++group)
        w += rmgui_tab_measure(&g.font, tab_rs, group_label_at(page, group)).w;
    return w;
}

/*
 * The narrowest column that holds what any tab of any page shows: the
 * widest group strip, the action row, and the widest list row (a schema
 * field or a choice row) beside the scrollbar gutter the list reserves. The
 * column's width is a property of the WINDOW, not of the page or the tab: a
 * width that moved with either would resize the window on a switch.
 */
static int window_min_w(const rmgui_style_resolved_t *tab_rs)
{
    int widest = 2 * dpx(ACTION_W) + dpx(VAR_GAP);
    int rows = fields_min_w();
    int page;
    if (settings_choices_w() > rows)
        rows = settings_choices_w();
    if (rows + RMGUI_SCROLL_BAR_WIDTH > widest)
        widest = rows + RMGUI_SCROLL_BAR_WIDTH;
    for (page = 0; page < RMGUI_SHOWCASE_PAGE_COUNT; ++page) {
        int w = strip_w(tab_rs, page);
        if (w > widest)
            widest = w;
    }
    return widest;
}

/* The group line of a schema tab, and the INTERFACE tab's. */
#define GROUP_PROSE_FMT                                                       \
    "%s: %zu of %zu schema fields. SHARED holds spacing, named colours and "  \
    "font-size deltas; WINDOW and DESKTOP declare separate chrome. "          \
    "Type a token name to link a row; drag, step or type a literal to unlink. " \
    "* marks fields this page does not paint."
#define INTERFACE_PROSE                                                       \
    "INTERFACE: the named colour scheme, the class the interface uses, and "  \
    "the font each class is assigned. CanvasImport and surface size are below."

/* Height of `text` wrapped at `width`; one line when it cannot be measured. */
static int wrapped_h(const char *text, int width)
{
    int w = 0;
    int h = 0;
    if (rmgui_font_measure_layout(&g.font, text, body_px(), width, &w, &h) != 0)
        return rmgui_font_line_height(body_px());
    return h;
}

/*
 * The tallest a tab's prose wraps to in a list `width` wide: the INTERFACE
 * line, and the group line under every group label with the whole schema's
 * count, which no group's own count is wider than.
 */
static int prose_max_h(int width)
{
    char text[RMGUI_SHOWCASE_LINE_CAP];
    size_t fields = rmgui_style_schema_field_count();
    int w = width < dpx(INSPECTOR_TEXT_W) ? width : dpx(INSPECTOR_TEXT_W);
    int tallest = wrapped_h(INTERFACE_PROSE, w);
    int i;
    for (i = -2; i < (int)RMGUI_STYLE_CLASS_COUNT; ++i) {
        int h;
        (void)snprintf(text, sizeof text, GROUP_PROSE_FMT,
                       i == -2 ? "DESKTOP" : i < 0 ? "SHARED"
                                                  : CLASSES[i].name,
                       fields, fields);
        h = wrapped_h(text, w);
        if (h > tallest)
            tallest = h;
    }
    return tallest;
}

/*
 * The lowest column `width` wide: the group strip, a list viewport holding
 * the tallest prose and INSPECTOR_MIN_ROWS rows of the tallest kind under
 * it, and the action row. At the top of any tab the first row then shows
 * whole, so keyboard traversal enters the list, and a window at this height
 * scrolls every row of every tab through that viewport.
 */
static int window_min_h(int width)
{
    int row_h = settings_choice_h() > dpx(VAR_ROW_H) ? settings_choice_h()
                                                     : dpx(VAR_ROW_H);
    return dpx(GROUP_TAB_H) + prose_max_h(width - RMGUI_SCROLL_BAR_WIDTH) +
           INSPECTOR_MIN_ROWS * (row_h + dpx(VAR_GAP)) + dpx(ACTION_H) +
           2 * dpx(VAR_GAP);
}

/* The group strip: one tab per group of the live page, each at its
 * measured width. */
static int add_group_strip(rmgui_layout_node_t *node, int column,
                           const rmgui_style_resolved_t *tab_rs)
{
    size_t strip_index = 0;
    int groups = group_count_of(g.page);
    int group;

    node_init(node, node_id(TAG_STRIP, 1u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node->gap = showcase_tabs_segmented(tab_rs) ? 0 : dpx(VAR_GAP);
    node->preferred_h = dpx(GROUP_TAB_H);
    if (node_append(node, column, &strip_index) != 0)
        return -1;
    g.roles[strip_index].role = ROLE_GROUP_STRIP;
    for (group = 0; group < groups; ++group) {
        size_t index = 0;
        node_init(node, node_id(TAG_GROUP_TAB, (unsigned)group),
                  RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
        node->preferred_w = rmgui_tab_measure(&g.font, tab_rs,
                                             group_label_at(g.page, group)).w;
        node->preferred_h = dpx(GROUP_TAB_H);
        node->focusable = 1;
        if (node_append(node, (int)strip_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_GROUP_TAB;
        g.roles[index].page = group;
    }
    return 0;
}

/*
 * The open tab's list: a SCROLL_Y viewport growing from a one-pixel basis
 * into the column's free height, its scroll state keyed by its node id (so
 * the offset survives every rebuild), over a column of the tab's prose and
 * a column of its rows, whose index is returned in *rows.
 */
static int add_list(rmgui_layout_node_t *node, int column, const char *prose,
                    size_t *rows)
{
    rmgui_scroll_t scroll;
    size_t list_index = 0;
    size_t content_index = 0;
    uint16_t handle = 0;

    node_init(node, node_id(TAG_INSPECTOR, 1u), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, node->id, &scroll, &handle) != 0)
        return -1;
    if (g.inspector_scroll_top) {
        rmgui_scroll_t *state = rmgui_layout_scroll_state(&g.kernel, handle);
        if (state == NULL)
            return -1;
        state->offset_y = 0;
        g.inspector_scroll_top = 0;
    }
    node->scroll = handle;
    node->overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    node->flex = 1;
    node->preferred_h = 1;
    node->align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(node, column, &list_index) != 0)
        return -1;
    g.roles[list_index].role = ROLE_SCROLLBAR;
    g.roles[list_index].specimen = -1;
    g.roles[list_index].slot = (int)handle;

    node_init(node, node_id(TAG_INSPECTOR, 2u), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node->gap = dpx(VAR_GAP);
    node->align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(node, (int)list_index, &content_index) != 0 ||
        add_paragraph((int)content_index, prose, -1, 1, dpx(INSPECTOR_TEXT_W), 0) != 0)
        return -1;
    node_init(node, node_id(TAG_INSPECTOR, 3u), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node->gap = dpx(VAR_GAP);
    node->align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(node, (int)content_index, rows) != 0)
        return -1;
    g.inspector_scroll_node = list_index;
    g.inspector_scroll = handle;
    g.inspector_rows = *rows;
    return 0;
}

/* An import request is an in-canvas action; the size is the host's current
 * device framebuffer and UI scale, recalculated when the tree rebuilds. */
static int add_interface_import(rmgui_layout_node_t *node, int rows)
{
    size_t index = 0;
    int slot = -1;
    const char *size = text_slot(&slot,
                                 "Device %dx%d  Logical %dx%d  Scale %d%%",
                                 g.fb.width, g.fb.height,
                                 (int)((int64_t)g.fb.width * 100 / g.scale_percent),
                                 (int)((int64_t)g.fb.height * 100 / g.scale_percent),
                                 g.scale_percent);
    node_init(node, node_id(TAG_ACTION, 4u), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node->preferred_w = dpx(ACTION_W);
    node->preferred_h = dpx(ACTION_H);
    node->focusable = 1;
    if (node_append(node, rows, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_IMPORT;
    if (add_label(rows, size, slot, 1, dpx(ACTION_H), NULL) != 0)
        return -1;
    node_init(node, node_id(TAG_ACTION, 5u), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node->preferred_w = dpx(ACTION_W);
    node->preferred_h = dpx(ACTION_H);
    node->focusable = 1;
    if (node_append(node, rows, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_REPORT;
    return 0;
}

/* RESET reinstalls the loaded declaration; EXPORT writes the live one as
 * KDL and round-trips it. */
static int add_actions(rmgui_layout_node_t *node, int column)
{
    size_t actions_index = 0;
    size_t index = 0;

    node_init(node, node_id(TAG_ROW, 97u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node->gap = dpx(VAR_GAP);
    node->preferred_h = dpx(ACTION_H);
    if (node_append(node, column, &actions_index) != 0)
        return -1;
    node_init(node, node_id(TAG_ACTION, 2u), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node->preferred_w = dpx(ACTION_W);
    node->preferred_h = dpx(ACTION_H);
    node->focusable = 1;
    if (node_append(node, (int)actions_index, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_RESET;
    node_init(node, node_id(TAG_ACTION, 3u), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node->preferred_w = dpx(ACTION_W);
    node->preferred_h = dpx(ACTION_H);
    node->focusable = 1;
    if (node_append(node, (int)actions_index, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_EXPORT;
    return 0;
}

/*
 * The inspector column the Settings window holds: the group tabs, the open
 * tab's rows in one scrolled list — one control row per schema field of the
 * group, or the INTERFACE tab's font and scheme choices, import request, and
 * current sheet size — and the fixed RESET and EXPORT actions.
 *
 * The column fills the window's content and the list takes the height the
 * strip and the actions leave. Its LABELS stay intrinsic, so the width a
 * narrower window takes away is track length, never a field name. `min_w`
 * and `min_h` are claimed once the rows exist: they are what the window
 * measures its own minimum from, so a resize can never push a control out
 * of the column sideways, and the list keeps INSPECTOR_MIN_ROWS rows in
 * view.
 */
int add_inspector(int parent)
{
    union {
        const rmgui_style_field_t *fields[RMGUI_SHOWCASE_MAX_VARIABLES];
        char message[RMGUI_SHOWCASE_MESSAGE_CAP];
    } storage;
    rmgui_layout_node_t node;
    rmgui_style_resolved_t tab_rs;
    size_t column_index = 0;
    size_t rows = 0;
    size_t total = group_fields(g.page, g.group, NULL, 0);
    int interface = g.group == interface_group(g.page);
    int minimum;
    size_t i;

    if (total > RMGUI_SHOWCASE_MAX_VARIABLES) {
        (void)snprintf(storage.message, sizeof storage.message,
                       "group %s has %zu schema fields, more than "
                       "RMGUI_SHOWCASE_MAX_VARIABLES=%d rows",
                       group_label_of(g.group), total,
                       (int)RMGUI_SHOWCASE_MAX_VARIABLES);
        note_diagnostic(storage.message);
        return -1;
    }
    (void)group_fields(g.page, g.group, storage.fields, RMGUI_SHOWCASE_MAX_VARIABLES);
    g.group_field_count = (int)total;
    if (resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &tab_rs) != 0)
        return -1;

    node_init(&node, node_id(TAG_INSPECTOR, 0), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.gap = dpx(VAR_GAP);
    node.flex = 1;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&node, parent, &column_index) != 0)
        return -1;
    g.roles[column_index].role = ROLE_INSPECTOR;
    g.inspector_node = column_index;
    if (add_group_strip(&node, (int)column_index, &tab_rs) != 0 ||
        add_list(&node, (int)column_index,
                 interface ? INTERFACE_PROSE
                           : text_slot(NULL, GROUP_PROSE_FMT,
                                       group_label_of(g.group), total,
                                       SHOW(rmgui_style_schema_field_count)()),
                 &rows) != 0)
        return -1;
    if (interface) {
        if (settings_choices_build((int)rows) != 0 ||
            add_interface_import(&node, (int)rows) != 0)
            return -1;
    } else {
        for (i = 0; i < total; ++i) {
            if (add_variable_row(&node, (int)rows, (int)i, storage.fields[i], &g.style) != 0)
                return -1;
            g.variable_count = (int)i + 1;
        }
    }
    if (add_actions(&node, (int)column_index) != 0)
        return -1;

    minimum = inspector_min_w(&node, rows) + RMGUI_SCROLL_BAR_WIDTH;
    if (rmgui_layout_node_get(&g.kernel, column_index, &node) != 0)
        return -1;
    node.min_w = window_min_w(&tab_rs);
    if (minimum > node.min_w)
        node.min_w = minimum;
    node.min_h = window_min_h(node.min_w);
    return rmgui_layout_update(&g.kernel, column_index, &node);
}

rmgui_scroll_t *inspector_scroll_state(void)
{
    if (g.inspector_scroll == 0)
        return NULL;
    return rmgui_layout_scroll_state(&g.kernel, g.inspector_scroll);
}

/* ------------------------------------------------------ the playground */

int rmgui_showcase_group_count(void)
{
    return playground_active() ? group_count_of(g.page) : 0;
}

const char *rmgui_showcase_group_label(int group)
{
    if (group < 0 || group >= group_count_of(g.page))
        return "";
    return group_label_of(group);
}

int rmgui_showcase_group(void)
{
    return g.group;
}

int rmgui_showcase_select_group(int group)
{
    uint64_t focus = 0;
    if (!g.ready)
        return -1;
    if (!playground_active()) {
        note_diagnostic("settings window is closed");
        return -1;
    }
    if (group < 0 || group >= group_count_of(g.page))
        return -1;
    if (group == g.group)
        return 0;
    if (rmgui_tab_select(&g.group_tabs, (size_t)group, 0, RMGUI_TAB_FOCUS_KEEP,
                         &focus) != 0)
        return -1;
    g.group = group;
    g.value_row = -1;
    g.inspector_scroll_top = 1;
    g.structure_dirty = 1;
    return rmgui_showcase_frame();
}

int rmgui_showcase_group_field_count(void)
{
    return g.group_field_count;
}
