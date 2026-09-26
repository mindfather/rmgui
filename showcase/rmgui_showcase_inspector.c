/*
 * rmgui_showcase_inspector.c — the inspector column: group tabs, control
 * rows, the field-page budget, and group/field-page selection. Part of the
 * showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* One control node of a variable row. `kind` decides the painter; the role
 * decides what the pointer does with it. */
static int add_control(int parent, unsigned tag_index, rmgui_layout_node_kind_t kind,
                       int width, role_kind_t role, int variable, int channel,
                       size_t *out_index)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_VAR_CONTROL, tag_index), kind);
    size_t index = 0;
    node.preferred_w = width;
    node.preferred_h = dpx(VAR_ROW_H);
    /*
     * A draggable track is the row's elastic part: it grows into a wide
     * inspector and shrinks (never below a grabbable width) into a narrow
     * one, so the LABEL — which must never truncate — and the typed
     * value keep their intrinsic widths at every sheet size.
     */
    if (role == ROLE_VAR_TRACK) {
        node.flex = 1;
        node.min_w = dpx(VAR_TRACK_MIN_W);
    }
    node.focusable = role == ROLE_VAR_STEP || role == ROLE_VAR_CYCLE ||
                             role == ROLE_VAR_VALUE
                         ? 1u : 0u;
    if (node_append(&node, parent, &index) != 0)
        return -1;
    g.roles[index].role = role;
    g.roles[index].variable = variable;
    g.roles[index].channel = channel;
    if (out_index != NULL)
        *out_index = index;
    return 0;
}

/*
 * One schema row, one control row. The row's shape comes from the field's
 * kind: a metric gets a track plus single-unit steps, a colour gets one track
 * per RGBA channel, and a text style cycles the three declared names. Nothing
 * in here names a field.
 *
 * The label is the FIELD alone: the group header already names the
 * section, and the node is intrinsic so a long name widens the column instead
 * of being cut off. A row whose field moves nothing this page resolves is
 * painted dim and labelled `* name`: the control still edits the declaration
 * (and the export carries it), but the page refuses to imply otherwise.
 */
static int add_variable_row(int parent, int slot, const rmgui_style_field_t *row,
                            const rmgui_style_snapshot_t *style)
{
    rmgui_layout_node_t line = node_new(node_id(TAG_VAR_ROW, (unsigned)slot),
                              RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_variable_t *var = &g.variables[slot];
    size_t line_index = 0;
    size_t label_index = 0;
    size_t value_index = 0;
    unsigned base = (unsigned)slot * 8u;
    int label_slot = -1;
    int channel;
    const char *name = SHOW(rmgui_style_field_name)(row);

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
                   var->live ? "" : "* ", name);
    g.variable_rows[slot] = row;

    line.gap = dpx(VAR_GAP);
    line.preferred_h = dpx(VAR_ROW_H);
    line.align = RMGUI_LAYOUT_ALIGN_CENTER;
    if (node_append(&line, parent, &line_index) != 0)
        return -1;
    g.variable_nodes[slot] = line_index;

    if (var->live) {
        if (add_label((int)line_index, name, -1, 0, dpx(VAR_ROW_H),
                      &label_index) != 0)
            return -1;
    } else {
        const char *text = text_slot(&label_slot, "* %s", name);
        if (add_label((int)line_index, text, label_slot, 1, dpx(VAR_ROW_H),
                      &label_index) != 0)
            return -1;
    }
    g.variable_labels[slot] = label_index;

    switch (var->kind) {
    case RMGUI_VAR_COLOR:
        for (channel = 0; channel < RMGUI_SHOWCASE_MAX_CHANNELS; ++channel) {
            size_t track = 0;
            if (add_control((int)line_index, base + (unsigned)channel,
                            RMGUI_LAYOUT_NODE_KIND_FIXED, dpx(VAR_CHANNEL_W), ROLE_VAR_TRACK,
                            slot, channel, &track) != 0)
                return -1;
            g.variable_tracks[slot][channel] = track;
        }
        var->track_count = RMGUI_SHOWCASE_MAX_CHANNELS;
        break;
    case RMGUI_VAR_TEXT_STYLE:
        if (add_control((int)line_index, base + 5u, RMGUI_LAYOUT_NODE_KIND_BUTTON,
                        dpx(VAR_CYCLE_W), ROLE_VAR_CYCLE, slot, 0, NULL) != 0)
            return -1;
        var->track_count = 0;
        break;
    case RMGUI_VAR_INT:
    default: {
        size_t track = 0;
        if (add_control((int)line_index, base + 6u, RMGUI_LAYOUT_NODE_KIND_BUTTON,
                        dpx(VAR_STEP_W), ROLE_VAR_STEP, slot, -1, NULL) != 0 ||
            add_control((int)line_index, base + 0u, RMGUI_LAYOUT_NODE_KIND_FIXED,
                        dpx(VAR_METRIC_W), ROLE_VAR_TRACK, slot, 0, &track) != 0 ||
            add_control((int)line_index, base + 7u, RMGUI_LAYOUT_NODE_KIND_BUTTON,
                        dpx(VAR_STEP_W), ROLE_VAR_STEP, slot, 1, NULL) != 0)
            return -1;
        g.variable_tracks[slot][0] = track;
        var->track_count = 1;
        break;
    }
    }
    /* Node ids are (row, control) pairs: channels 0..3, the value entry 4,
     * the text-style cycle 5, the two metric steps 6 and 7. Distinct ids are
     * a kernel requirement, not a style. */
    if (add_control((int)line_index, base + 4u, RMGUI_LAYOUT_NODE_KIND_FIXED, dpx(VAR_VALUE_W),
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
static int inspector_min_w(size_t column_index)
{
    int row = rmgui_layout_links(&g.kernel, column_index).first_child;
    int widest = 0;
    for (; row >= 0; row = rmgui_layout_links(&g.kernel, (size_t)row).next_sibling) {
        rmgui_layout_node_t line = node_declared((size_t)row);
        int child = rmgui_layout_links(&g.kernel, (size_t)row).first_child;
        int total = line.pad_l + line.pad_r;
        int children = 0;
        if (line.kind != RMGUI_LAYOUT_NODE_KIND_HBOX)
            continue;
        for (; child >= 0;
             child = rmgui_layout_links(&g.kernel, (size_t)child).next_sibling) {
            rmgui_layout_node_t declared = node_declared((size_t)child);
            total += child_min_w(&declared);
            ++children;
        }
        if (children > 1)
            total += (children - 1) * line.gap;
        if (total > widest)
            widest = total;
    }
    return widest;
}

/*
 * The same minimum for a field whether or not it is on the visible page, at
 * its widest spelling (`* `-prefixed, as a row that moves nothing here is
 * labelled): the label, the controls its kind carries at their narrowest
 * (add_variable_row's switch, which this mirrors), the value readout, and a
 * gap between each. The row built from those nodes is still measured
 * directly (inspector_min_w), and the wider of the two wins, so a drift here
 * costs stability, never containment.
 */
static int row_min_w(const rmgui_style_field_t *row)
{
    char label[RMGUI_SHOWCASE_LINE_CAP];
    int controls;
    int children;
    (void)snprintf(label, sizeof label, "* %s", rmgui_style_field_name(row));
    switch (var_kind_of(row)) {
    case RMGUI_VAR_COLOR:
        controls = RMGUI_SHOWCASE_MAX_CHANNELS * dpx(VAR_TRACK_MIN_W);
        children = RMGUI_SHOWCASE_MAX_CHANNELS;
        break;
    case RMGUI_VAR_TEXT_STYLE:
        controls = dpx(VAR_CYCLE_W);
        children = 1;
        break;
    case RMGUI_VAR_INT:
    default:
        controls = 2 * dpx(VAR_STEP_W) + dpx(VAR_TRACK_MIN_W);
        children = 3;
        break;
    }
    return rmgui_font_measure(&g.font, label, strlen(label), body_px()) +
           controls + dpx(VAR_VALUE_W) + (children + 1) * dpx(VAR_GAP);
}

/*
 * The narrowest column that holds every row the inspector can show on any
 * page: every schema field at its widest spelling, the widest group strip
 * and the action row. The column's width is a property of the WINDOW, not of
 * the page or the field page it shows: a width that moved with either would
 * resize the window on a page switch and re-wrap the prose the row budget is
 * measured from.
 */
static int window_min_w(void)
{
    int widest = 2 * dpx(ACTION_W) + dpx(VAR_GAP);
    int groups = 1;
    int page;
    int section;
    for (page = 0; page < RMGUI_SHOWCASE_PAGE_COUNT; ++page) {
        if (group_count_of(page) > groups)
            groups = group_count_of(page);
    }
    if (groups * dpx(GROUP_TAB_W) + (groups - 1) * dpx(VAR_GAP) > widest)
        widest = groups * dpx(GROUP_TAB_W) + (groups - 1) * dpx(VAR_GAP);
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

/* The group line, spelled once for the column and for its minimum. */
#define GROUP_PROSE_FMT                                                       \
    "%s: %zu of %zu schema fields. SHARED is the typography deltas every "    \
    "class reads, the fallback palette, and the spacing spellings the KDL "   \
    "decoder accepts."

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
 * The lowest column, `width` wide, that shows the choice rows (colour scheme
 * and fonts), the group strip, both prose lines at their longest spelling for
 * any group (the widest group label, the whole schema's count), the
 * field-page steps, ONE control row and the actions. A window at this height
 * pages the schema one row at a time and still has every control inside it.
 */
static int window_min_h(int width)
{
    char text[RMGUI_SHOWCASE_LINE_CAP];
    const char *label = "SHARED";
    size_t fields = rmgui_style_schema_field_count();
    int label_w = rmgui_font_measure(&g.font, label, strlen(label), body_px());
    size_t i;
    int height;
    for (i = 0; i < RMGUI_STYLE_CLASS_COUNT; ++i) {
        int w = rmgui_font_measure(&g.font, CLASSES[i].name,
                                   strlen(CLASSES[i].name), body_px());
        if (w > label_w) {
            label_w = w;
            label = CLASSES[i].name;
        }
    }
    (void)snprintf(text, sizeof text, GROUP_PROSE_FMT, label, fields, fields);
    height = wrapped_h(text, width < dpx(INSPECTOR_TEXT_W) ? width : dpx(INSPECTOR_TEXT_W));
    (void)snprintf(text, sizeof text, PAGING_PROSE_FMT, fields, fields, fields,
                   (int)fields, (int)fields);
    height += wrapped_h(text, width);
    return height + settings_choices_h() + 2 * dpx(GROUP_TAB_H) + dpx(VAR_ROW_H) +
           dpx(ACTION_H) + 5 * dpx(VAR_GAP);
}

/* The last child `parent` holds, or `parent` itself when it has none. */
static size_t last_child(size_t parent)
{
    size_t last = parent;
    int child = rmgui_layout_links(&g.kernel, parent).first_child;
    for (; child >= 0;
         child = rmgui_layout_links(&g.kernel, (size_t)child).next_sibling)
        last = (size_t)child;
    return last;
}

/*
 * The inspector column the Settings window holds: the choice rows (the
 * Colour scheme that recolours the whole sheet, the Interface font class it
 * is set in, and the font each class is assigned), group tabs, the field page
 * it is showing, one control row per visible schema field, and the two
 * actions that make the page a playground rather than a viewer (RESET
 * reinstalls the loaded declaration, EXPORT writes the live one as KDL and
 * round-trips it).
 */
int add_inspector(int parent)
{
    const rmgui_style_snapshot_t *style = &g.style;
    const rmgui_style_field_t *fields[256];
    rmgui_layout_node_t column = node_new(node_id(TAG_INSPECTOR, 0), RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_layout_node_t strip = node_new(node_id(TAG_STRIP, 1u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t steps = node_new(node_id(TAG_ROW, 96u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t actions = node_new(node_id(TAG_ROW, 97u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    size_t column_index = 0;
    size_t strip_index = 0;
    size_t steps_index = 0;
    size_t actions_index = 0;
    size_t total;
    size_t first;
    size_t i;
    int group;
    int pages;
    int groups = group_count_of(g.page);

    total = group_fields(g.page, g.group, fields,
                         sizeof fields / sizeof fields[0]);
    g.group_field_count = (int)total;
    pages = field_page_count();
    if (g.field_page >= pages)
        g.field_page = pages - 1;
    if (g.field_page < 0)
        g.field_page = 0;
    first = (size_t)g.field_page * (size_t)rows_per_page();

    /*
     * The column fills the window's content: it takes the height the window
     * gives it (the row budget is measured from that height) and stretches
     * across its width. Its LABELS stay intrinsic, so the width a narrower
     * window takes away is track length, never a field name.
     *
     * `min_w` and `min_h` are filled in at the end of this function, once
     * the rows exist: they are what the window measures its own minimum
     * from, so a resize can never push a control out of the column, where
     * the kernel marks it `clipped` and the focus router refuses it.
     */
    column.gap = dpx(VAR_GAP);
    column.flex = 1;
    column.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&column, parent, &column_index) != 0)
        return -1;
    g.roles[column_index].role = ROLE_INSPECTOR;
    g.inspector_node = column_index;
    if (settings_choices_build((int)column_index) != 0)
        return -1;

    strip.gap = dpx(VAR_GAP);
    strip.preferred_h = dpx(GROUP_TAB_H);
    if (node_append(&strip, (int)column_index, &strip_index) != 0)
        return -1;
    g.roles[strip_index].role = ROLE_GROUP_STRIP;
    for (group = 0; group < groups; ++group) {
        rmgui_layout_node_t tab = node_new(node_id(TAG_GROUP_TAB, (unsigned)group),
                                 RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
        size_t index = 0;
        tab.preferred_w = dpx(GROUP_TAB_W);
        tab.preferred_h = dpx(GROUP_TAB_H);
        tab.focusable = 1;
        if (node_append(&tab, (int)strip_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_GROUP_TAB;
        g.roles[index].page = group;
    }
    if (add_paragraph((int)column_index,
                      text_slot(NULL, GROUP_PROSE_FMT, group_label_of(g.group),
                                total,
                                SHOW(rmgui_style_schema_field_count)()),
                      -1, 1, dpx(INSPECTOR_TEXT_W), 0) != 0)
        return -1;

    steps.gap = dpx(VAR_GAP);
    steps.preferred_h = dpx(GROUP_TAB_H);
    steps.align = RMGUI_LAYOUT_ALIGN_CENTER;
    if (node_append(&steps, (int)column_index, &steps_index) != 0)
        return -1;
    {
        rmgui_layout_node_t back = node_new(node_id(TAG_ACTION, 0), RMGUI_LAYOUT_NODE_KIND_BUTTON);
        rmgui_layout_node_t forward = node_new(node_id(TAG_ACTION, 1u), RMGUI_LAYOUT_NODE_KIND_BUTTON);
        size_t index = 0;
        back.preferred_w = dpx(PAGE_STEP_W);
        back.preferred_h = dpx(GROUP_TAB_H);
        back.focusable = 1;
        forward.preferred_w = dpx(PAGE_STEP_W);
        forward.preferred_h = dpx(GROUP_TAB_H);
        forward.focusable = 1;
        if (node_append(&back, (int)steps_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_FIELD_STEP;
        g.roles[index].channel = -1;
        if (node_append(&forward, (int)steps_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_FIELD_STEP;
        g.roles[index].channel = 1;
    }
    /*
     * Prose, not a name, and on its own line of the column: it wraps to the
     * inspector's width instead of being elided inside the 26 px step row.
     *
     * Its NODE is remembered because the row budget is measured from this
     * column: the digits this line prints move with the paging it describes,
     * so a budget that trusted its arranged height would depend on the field
     * page it is showing (and publish 4 pages on one and 5 on the next).
     * inspector_rows_that_fit() therefore reserves the height of the longest
     * spelling this sentence can ever take for the group, which is a
     * function of the group alone.
     */
    if (add_paragraph((int)column_index,
                      text_slot(NULL, PAGING_PROSE_FMT,
                                total == 0 ? 0 : first + 1u,
                                total == 0 ? 0
                                : (first + (size_t)rows_per_page() < total
                                       ? first + (size_t)rows_per_page()
                                       : total),
                                total, g.field_page + 1, pages),
                      -1, 1, 0, 0) != 0)
        return -1;
    g.paging_node = last_child(column_index);

    g.variable_count = 0;
    for (i = first;
         i < total && g.variable_count < rows_per_page(); ++i) {
        if (add_variable_row((int)column_index, g.variable_count, fields[i],
                             style) != 0)
            return -1;
        ++g.variable_count;
    }

    actions.gap = dpx(VAR_GAP);
    actions.preferred_h = dpx(ACTION_H);
    if (node_append(&actions, (int)column_index, &actions_index) != 0)
        return -1;
    {
        rmgui_layout_node_t reset = node_new(node_id(TAG_ACTION, 2u), RMGUI_LAYOUT_NODE_KIND_BUTTON);
        rmgui_layout_node_t export_button = node_new(node_id(TAG_ACTION, 3u),
                                           RMGUI_LAYOUT_NODE_KIND_BUTTON);
        size_t index = 0;
        reset.preferred_w = dpx(ACTION_W);
        reset.preferred_h = dpx(ACTION_H);
        reset.focusable = 1;
        export_button.preferred_w = dpx(ACTION_W);
        export_button.preferred_h = dpx(ACTION_H);
        export_button.focusable = 1;
        if (node_append(&reset, (int)actions_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_RESET;
        if (node_append(&export_button, (int)actions_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_EXPORT;
    }
    /*
     * The rows exist now, so the column can claim what they cannot give up —
     * the rows on THIS page, measured from the declaration, and every row
     * any page can show, so the window keeps one minimum across pages and
     * field pages — and the height of one field page of one row.
     */
    {
        int minimum = inspector_min_w(column_index);
        int window_minimum = window_min_w();
        rmgui_layout_node_t declared = node_declared(column_index);
        declared.min_w = window_minimum > minimum ? window_minimum : minimum;
        declared.min_h = window_min_h(declared.min_w);
        if (rmgui_layout_update(&g.kernel, column_index, &declared) != 0)
            return -1;
    }
    return 0;
}

/*
 * How many control rows the arranged inspector column can hold, from the
 * column the kernel just produced: its height less what its non-row children
 * (the choice rows, the group strip, the two prose lines, the field-page
 * steps and the action row) took, divided by a row plus its gap.
 *
 * This is the vertical half of the same property the column's `min_w` gives
 * horizontally. A row the column cannot hold is not shrunk — it is arranged
 * below the column's edge, where `clipped` makes it unfocusable, so its value
 * readout publishes a hotspot no pointer can use. Paging to what fits is the
 * only answer that keeps every row of every field page reachable at every
 * sheet height.
 */
int inspector_rows_that_fit(void)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    int child;
    int others = 0;
    int fixed = 0;
    int gap;
    int row_h = dpx(VAR_ROW_H);
    int budget;

    if (snapshot == NULL || g.inspector_node == 0 ||
        g.inspector_node >= snapshot->node_count)
        return rows_per_page();
    gap = node_declared(g.inspector_node).gap;
    if (g.variable_count > 0)
        row_h = snapshot->nodes[g.variable_nodes[0]].rect.h;
    if (row_h <= 0)
        row_h = dpx(VAR_ROW_H);
    for (child = rmgui_layout_links(&g.kernel, g.inspector_node).first_child;
         child >= 0;
         child = rmgui_layout_links(&g.kernel, (size_t)child).next_sibling) {
        int slot;
        int is_row = 0;
        int height = snapshot->nodes[child].rect.h;
        for (slot = 0; slot < g.variable_count; ++slot) {
            if (g.variable_nodes[slot] == (size_t)child)
                is_row = 1;
        }
        if (is_row)
            continue;
        if ((size_t)child == g.paging_node) {
            /* The longest spelling this line can take for the group: every
             * number it prints is bounded by the group's field count, and
             * the page count cannot exceed it either (one row per page). The
             * budget reserves that height, so it is a function of the group
             * and the sheet, never of the field page being shown. */
            char worst[RMGUI_SHOWCASE_LINE_CAP];
            size_t fields = (size_t)g.group_field_count;
            int worst_w = 0;
            int worst_h = 0;
            (void)snprintf(worst, sizeof worst, PAGING_PROSE_FMT, fields,
                           fields, fields, g.group_field_count,
                           g.group_field_count);
            if (rmgui_font_measure_layout(&g.font, worst, body_px(),
                                      snapshot->nodes[child].rect.w,
                                      &worst_w, &worst_h) == 0 &&
                worst_h > height)
                height = worst_h;
        }
        fixed += height;
        ++others;
    }
    budget = snapshot->nodes[g.inspector_node].rect.h - fixed -
             (others > 0 ? (others - 1) * gap : 0);
    return budget / (row_h + gap);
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
    g.field_page = 0;
    g.value_row = -1;
    g.structure_dirty = 1;
    return rmgui_showcase_frame();
}

int rmgui_showcase_field_page(void)
{
    return g.field_page;
}

int rmgui_showcase_field_page_count(void)
{
    return playground_active() ? field_page_count() : 0;
}

int rmgui_showcase_select_field_page(int field_page)
{
    int pages = rmgui_showcase_field_page_count();
    if (!g.ready)
        return -1;
    if (!playground_active()) {
        note_diagnostic("settings window is closed");
        return -1;
    }
    /* Wrap, so the two step controls reach every field without a dead end. */
    if (field_page < 0)
        field_page = pages - 1;
    if (field_page >= pages)
        field_page = 0;
    if (field_page == g.field_page)
        return 0;
    g.field_page = field_page;
    g.value_row = -1;
    g.structure_dirty = 1;
    return rmgui_showcase_frame();
}

int rmgui_showcase_group_field_count(void)
{
    return g.group_field_count;
}
