/*
 * rmgui_showcase_input.c — pointer and keyboard dispatch: hit testing, focus,
 * activation and drags. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <string.h>

/* ------------------------------------------------------------------ input */

/*
 * Hit testing walks the published snapshot in reverse paint order and uses the
 * library's own contour (rmgui_layout_contains), so the surface never keeps a
 * second idea of where a node is. Overlay paths are painted last, so an open
 * popup is hit before the row that anchors it.
 */
int interactive_at(int x, int y)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t i;

    if (snapshot == NULL)
        return -1;
    for (i = snapshot->paint_count; i-- > 0;) {
        size_t index = snapshot->paint_order[i];
        int interactive;
        switch (g.roles[index].role) {
        case ROLE_PAGE_TAB:
        case ROLE_TOGGLE:
        case ROLE_GROUP_TAB:
        case ROLE_FIELD_STEP:
        case ROLE_VAR_TRACK:
        case ROLE_VAR_STEP:
        case ROLE_VAR_CYCLE:
        case ROLE_VAR_VALUE:
        case ROLE_RESET:
        case ROLE_EXPORT:
            interactive = 1;
            break;
        case ROLE_SPECIMEN: {
            int slot = g.roles[index].specimen;
            if (slot < 0) {
                interactive = 0;
                break;
            }
            switch (g.specimen_meta[slot].purpose) {
            case SPEC_LIVE:
            case SPEC_OPTION:
            case SPEC_LIST_ROW:
            case SPEC_RADIO:
            case SPEC_PANEL_TAB:
                interactive = 1;
                break;
            default:
                interactive = 0;
                break;
            }
            break;
        }
        default:
            interactive = 0;
            break;
        }
        if (!interactive)
            continue;
        if (rmgui_layout_contains(&snapshot->nodes[index], x, y))
            return (int)index;
    }
    return -1;
}

/* The entry the focus is on, or NULL: the live text field, or the inspector
 * value being typed. One focus, one caret, one authority. */
static rmgui_field_t *focused_entry(void)
{
    int focus = focused_node();
    if (focus < 0)
        return NULL;
    if (g.live_specimen >= 0 && focus == (int)g.specimen_nodes[g.live_specimen] &&
        g.specimens[g.live_specimen].style_specimen &&
        g.specimens[g.live_specimen].class_id == RMGUI_STYLE_CLASS_FIELD)
        return &g.field_entry;
    if (g.roles[focus].role == ROLE_VAR_VALUE &&
        g.value_row == g.roles[focus].variable)
        return &g.value_entry;
    return NULL;
}

/*
 * Focus owns the entries: a value row being typed commits when the focus
 * leaves it, and the row the focus lands on starts
 * editing. Called after every focus change, from one place.
 */
static void sync_entry_focus(void)
{
    int focus = focused_node();
    int row = focus >= 0 && g.roles[focus].role == ROLE_VAR_VALUE
                  ? g.roles[focus].variable : -1;
    if (g.value_row >= 0 && g.value_row != row) {
        commit_value_edit(1);
        g.value_row = -1;
    }
    if (row >= 0 && g.value_row != row)
        begin_value_edit(row);
    g.entry_focus_id = focus >= 0 ? g.kernel.nodes[focus].id : 0;
    g.caret_epoch = g.caret_frame;
}

static void set_focus(int index)
{
    if (index >= 0 && g.kernel.nodes[index].focusable)
        (void)rmgui_focus_set(&g.kernel, (size_t)index);
    sync_entry_focus();
}

/* The live slider's value from a pointer x, through the same inverse the
 * inspector's tracks use: the thumb centre travels the track. */
static void drag_live_slider(int x)
{
    const rmgui_specimen_t *spec;
    rmgui_style_resolved_t rs;
    const rmgui_style_snapshot_t *style = rmgui_style_current();
    rmgui_rect_t top;
    int track_x;
    int track_w;
    long offset;
    int value;

    if (g.live_specimen < 0 || style == NULL)
        return;
    spec = &g.specimens[g.live_specimen];
    if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_SLIDER, spec->states,
                         SHEET_FONT_PX, SHEET_SCALE, &rs) != 0)
        return;
    top = top_half(spec->rect);
    track_x = top.x + rs.thumb_w / 2;
    track_w = top.w - rs.thumb_w;
    if (track_w <= 0)
        return;
    offset = (long)x - track_x;
    if (offset < 0)
        offset = 0;
    if (offset > track_w)
        offset = track_w;
    value = (int)((offset * SLIDER_MAX + track_w / 2) / track_w);
    if (value == g.live_value)
        return;
    g.live_value = value;
    emit_value("change", "value=%d of %d", g.live_value, SLIDER_MAX);
}

/* What the live element does when it is activated, on top of the selection
 * toggle every live element shares: this is where the page's elements EMIT. */
static void activate_live(void)
{
    const rmgui_specimen_t *spec = &g.specimens[g.live_specimen];
    switch (spec->class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        ++g.activations;
        emit_value("activate", "count=%d", g.activations);
        g.live_selected = !g.live_selected;
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        g.dropdown_open = !g.dropdown_open;
        g.structure_dirty = 1;
        emit_value("change", "open=%d", g.dropdown_open);
        g.live_selected = !g.live_selected;
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        g.live_checked = !g.live_checked;
        emit_value("change", "checked=%d", g.live_checked);
        g.live_selected = !g.live_selected;
        break;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
        /* The close face is a rect the chrome catalog produced, not a node:
         * a click inside it is the window's control, not the cell's
         * selection. */
        if (g.frame_chrome_valid &&
            rect_contains(g.frame_chrome.close_button, g.pointer_x,
                          g.pointer_y)) {
            emit_value("activate", "control=close");
            break;
        }
        if (g.frame_chrome_valid &&
            rect_contains(g.frame_chrome.minimize_button, g.pointer_x,
                          g.pointer_y)) {
            emit_value("activate", "control=minimize");
            break;
        }
        g.live_selected = !g.live_selected;
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
    case RMGUI_STYLE_CLASS_FIELD:
    case RMGUI_STYLE_CLASS_TAB:
    case RMGUI_STYLE_CLASS_LIST_ROW:
    default:
        g.live_selected = !g.live_selected;
        break;
    }
}

static void activate(int index)
{
    if (index < 0)
        return;
    switch (g.roles[index].role) {
    case ROLE_PAGE_TAB:
        (void)rmgui_showcase_select_page(g.roles[index].page);
        break;
    case ROLE_TOGGLE:
        g.live_disabled = !g.live_disabled;
        break;
    case ROLE_SPECIMEN: {
        int slot = g.roles[index].specimen;
        int which = g.specimen_meta[slot].index;
        switch (g.specimen_meta[slot].purpose) {
        case SPEC_LIVE:
            activate_live();
            break;
        case SPEC_OPTION:
            g.dropdown_selected = which;
            g.dropdown_open = 0;
            g.structure_dirty = 1;
            emit_value("change", "selected=%d label=\"%s\"", which,
                       DROPDOWN_LABELS[which]);
            break;
        case SPEC_LIST_ROW:
            g.list_selected = which;
            emit_value("change", "row=%d label=\"%s\"", which,
                       LIST_LABELS[which]);
            break;
        case SPEC_RADIO:
            g.live_density = which;
            emit_value("change", "group=density value=\"%s\"",
                       DENSITY_LABELS[which]);
            break;
        case SPEC_PANEL_TAB: {
            uint64_t focus = 0;
            if (rmgui_tab_select(&g.panel_tabs, (size_t)which, 0, 0,
                                       &focus) == 0)
                emit_value("change", "selected=%d label=\"%s\"", which,
                           PANEL_LABELS[which]);
            break;
        }
        default:
            break;
        }
        break;
    }
    case ROLE_GROUP_TAB:
        (void)rmgui_showcase_select_group(g.roles[index].page);
        break;
    case ROLE_FIELD_STEP:
        (void)rmgui_showcase_select_field_page(g.field_page +
                                               g.roles[index].channel);
        break;
    case ROLE_VAR_STEP: {
        int variable = g.roles[index].variable;
        (void)rmgui_showcase_variable_set(
            variable, 0, g.variables[variable].value + g.roles[index].channel);
        break;
    }
    case ROLE_VAR_CYCLE: {
        int variable = g.roles[index].variable;
        (void)rmgui_showcase_variable_set(
            variable, 0,
            (g.variables[variable].value + 1) % (int)RMGUI_STYLE_TEXT_COUNT);
        break;
    }
    case ROLE_VAR_VALUE:
        /* Focus started the edit; activating it again only re-selects the
         * text, which is what clicking a focused field does. */
        if (g.value_row == g.roles[index].variable)
            rmgui_field_select_all(&g.value_entry);
        break;
    case ROLE_RESET:
        (void)rmgui_showcase_reset();
        break;
    case ROLE_EXPORT:
        (void)rmgui_showcase_export();
        break;
    case ROLE_NONE:
    default:
        break;
    }
}

/* Dragging a track is the same edit as a scripted set: while the pointer owns
 * a track, every move writes the value its x maps to and installs it, so the
 * specimens follow the pointer within the same frame. */
static void drag_track(int index, int x)
{
    const node_role_t *role = &g.roles[index];
    if (role->role != ROLE_VAR_TRACK)
        return;
    (void)rmgui_showcase_variable_set(
        role->variable, role->channel,
        value_from_track(&g.variables[role->variable], role->channel, x));
}

static int live_slider_node(int index)
{
    int slot;
    if (index < 0 || g.roles[index].role != ROLE_SPECIMEN)
        return 0;
    slot = g.roles[index].specimen;
    return slot >= 0 && g.specimen_meta[slot].purpose == SPEC_LIVE &&
           g.specimens[slot].style_specimen &&
           g.specimens[slot].class_id == RMGUI_STYLE_CLASS_SLIDER;
}

void rmgui_showcase_pointer_move(int x, int y)
{
    if (!g.ready)
        return;
    g.pointer_x = x;
    g.pointer_y = y;
    g.pointer_inside = x >= 0 && y >= 0 && x < g.fb.width && y < g.fb.height;
    if (g.press_node >= 0 && g.roles[g.press_node].role == ROLE_VAR_TRACK) {
        drag_track(g.press_node, x);
        return;
    }
    if (g.press_node >= 0 && live_slider_node(g.press_node)) {
        drag_live_slider(x);
        return;
    }
    g.hover_node = g.pointer_inside ? interactive_at(x, y) : -1;
}

void rmgui_showcase_pointer_button(int x, int y, int down)
{
    int hit;
    if (!g.ready)
        return;
    if (!down && g.press_node >= 0 &&
        g.roles[g.press_node].role == ROLE_VAR_TRACK) {
        /* The drag installed every value the pointer passed through, so the
         * release only ends it — re-writing the same value here would count a
         * second edit for one gesture. */
        g.press_node = -1;
        g.pointer_down = 0;
        rmgui_showcase_pointer_move(x, y);
        return;
    }
    rmgui_showcase_pointer_move(x, y);
    hit = g.hover_node;
    if (down) {
        g.press_node = hit;
        g.pointer_down = 1;
        if (hit >= 0 && g.roles[hit].role == ROLE_VAR_TRACK)
            drag_track(hit, x);
        else if (live_slider_node(hit))
            drag_live_slider(x);
        return;
    }
    g.pointer_down = 0;
    if (hit >= 0 && hit == g.press_node) {
        /*
         * Focus follows the completed click, not the press: pressing a
         * control is a gesture that can still be abandoned, and the state
         * label must report HOVER+PRESSED while it is in flight rather than
         * claiming the focus too early.
         */
        set_focus(hit);
        activate(hit);
    }
    g.press_node = -1;
}

void rmgui_showcase_pointer_leave(void)
{
    if (!g.ready)
        return;
    g.pointer_inside = 0;
    g.pointer_down = 0;
    g.hover_node = -1;
    g.press_node = -1;
}

static void field_changed(void)
{
    emit_value("change", "text=\"%s\"", g.field_text);
}

void rmgui_showcase_key(int key)
{
    rmgui_field_t *entry = focused_entry();
    uint64_t focus = 0;
    size_t target = 0;

    if (!g.ready)
        return;
    switch (key) {
    case RMGUI_KEY_TAB:
    case RMGUI_KEY_SHIFT_TAB:
        if (rmgui_focus_traverse(&g.kernel, g.page_root,
                              key == RMGUI_KEY_TAB ? 1 : -1, &target) == 0) {
            (void)rmgui_focus_set(&g.kernel, target);
            sync_entry_focus();
        }
        break;
    case RMGUI_KEY_LEFT:
    case RMGUI_KEY_RIGHT:
        /* A focused entry owns the motion keys; with no caret on the page
         * they are the page strip's. */
        if (entry != NULL) {
            rmgui_field_move(entry, key == RMGUI_KEY_RIGHT ? 1 : -1, 0);
            g.caret_epoch = g.caret_frame;
            break;
        }
        if (rmgui_tab_navigate(&g.tabs,
                                     key == RMGUI_KEY_RIGHT ? 1 : -1, 0, 0,
                                     &focus) == 0)
            (void)rmgui_showcase_select_page((int)g.tabs.selected);
        break;
    case RMGUI_KEY_HOME:
    case RMGUI_KEY_END:
        if (entry != NULL) {
            rmgui_field_move(entry, 0, key == RMGUI_KEY_HOME ? -1 : 1);
            g.caret_epoch = g.caret_frame;
            break;
        }
        if (rmgui_tab_navigate(&g.tabs, 0,
                                     key == RMGUI_KEY_HOME ? 1 : -1, 0,
                                     &focus) == 0)
            (void)rmgui_showcase_select_page((int)g.tabs.selected);
        break;
    case RMGUI_KEY_SPACE:
        if (entry != NULL) {
            if (rmgui_field_insert(entry, " ", 1u) == 1 &&
                entry == &g.field_entry)
                field_changed();
            g.caret_epoch = g.caret_frame;
            break;
        }
        activate(focused_node());
        break;
    case RMGUI_KEY_ENTER:
        if (entry == &g.value_entry) {
            commit_value_edit(1);
            break;
        }
        if (entry == &g.field_entry) {
            emit_value("submit", "text=\"%s\"", g.field_text);
            break;
        }
        activate(focused_node());
        break;
    case RMGUI_KEY_BACKSPACE:
        if (entry != NULL && rmgui_field_backspace(entry) == 1 &&
            entry == &g.field_entry)
            field_changed();
        g.caret_epoch = g.caret_frame;
        break;
    case RMGUI_KEY_DELETE:
        if (entry != NULL) {
            size_t start = 0;
            size_t end = 0;
            int changed;
            if (rmgui_field_selection(entry, &start, &end)) {
                changed = rmgui_field_delete_selection(entry) == 1;
            } else {
                rmgui_field_move(entry, 1, 0);
                changed = rmgui_field_backspace(entry) == 1;
            }
            if (changed && entry == &g.field_entry)
                field_changed();
            g.caret_epoch = g.caret_frame;
        }
        break;
    case RMGUI_KEY_ESCAPE:
        /* A half-typed value reverts; a field only drops its selection. */
        if (entry == &g.value_entry)
            commit_value_edit(0);
        else if (entry != NULL)
            rmgui_field_select_none(entry);
        break;
    default:
        break;
    }
}

void rmgui_showcase_text(const char *utf8)
{
    rmgui_field_t *entry;
    size_t length;

    if (!g.ready || utf8 == NULL)
        return;
    entry = focused_entry();
    length = strlen(utf8);
    if (entry == NULL || length == 0)
        return;
    if (rmgui_field_insert(entry, utf8, length) == 1 &&
        entry == &g.field_entry)
        field_changed();
    g.caret_epoch = g.caret_frame;
}
