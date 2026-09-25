/*
 * rmgui_showcase_input.c — routing: pointer and keyboard events become
 * rmgui_input_t events for the page's elements, whose input functions own
 * hover, press, focus, selection and values; the host keeps its own controls
 * (the DISABLED toggle and the inspector), the SELECTED demonstration bit and
 * the focus policy. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <string.h>

/* ---------------------------------------------------------- hit testing */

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
            interactive = slot >= 0 &&
                          g.specimen_meta[slot].purpose != SPEC_STATIC &&
                          g.specimen_meta[slot].purpose != SPEC_KERNEL;
            break;
        }
        default:
            interactive = 0;
            break;
        }
        if (interactive &&
            rmgui_layout_contains(&snapshot->nodes[index], x, y))
            return (int)index;
    }
    return -1;
}

/* Who receives the events aimed at node `index`. */
static target_t target_of(int index)
{
    if (index < 0)
        return TARGET_NONE;
    switch (g.roles[index].role) {
    case ROLE_PAGE_TAB:
        return TARGET_PAGE_STRIP;
    case ROLE_GROUP_TAB:
        return TARGET_GROUP_STRIP;
    case ROLE_SPECIMEN: {
        int slot = g.roles[index].specimen;
        if (slot < 0)
            return TARGET_NONE;
        switch (g.specimen_meta[slot].purpose) {
        case SPEC_LIVE:
        case SPEC_OPTION:
            return TARGET_LIVE;
        case SPEC_LIST_ROW:
            return TARGET_LIST;
        case SPEC_RADIO:
            return TARGET_DENSITY;
        case SPEC_PANEL_TAB:
            return TARGET_PANEL_STRIP;
        case SPEC_STATIC:
        case SPEC_KERNEL:
        default:
            return TARGET_NONE;
        }
    }
    case ROLE_VAR_VALUE:
        return g.value_row == g.roles[index].variable ? TARGET_VALUE
                                                      : TARGET_HOST;
    case ROLE_TOGGLE:
    case ROLE_FIELD_STEP:
    case ROLE_VAR_TRACK:
    case ROLE_VAR_STEP:
    case ROLE_VAR_CYCLE:
    case ROLE_RESET:
    case ROLE_EXPORT:
        return TARGET_HOST;
    default:
        return TARGET_NONE;
    }
}

/* The arranged rect of node `index` in the published snapshot. */
static rmgui_rect_t node_rect(size_t index)
{
    const rmgui_layout_snapshot_node_t *node =
        rmgui_layout_snapshot_node(&g.kernel, index);
    rmgui_rect_t none = {0, 0, 0, 0};
    return node != NULL ? node->rect : none;
}

/*
 * The arranged rects of one multi-part element, part i at parts[i]: the nodes
 * of `role` (strip tabs, whose index is role.page) or the specimens of
 * `purpose` (whose index is the specimen's). Parts not on the page stay
 * empty, which no pointer is inside.
 */
static void part_rects(role_kind_t role, spec_purpose_t purpose,
                       rmgui_rect_t *parts, size_t count)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t i;

    memset(parts, 0, count * sizeof parts[0]);
    if (snapshot == NULL)
        return;
    for (i = 0; i < snapshot->node_count; ++i) {
        const node_role_t *r = &g.roles[i];
        int part = -1;
        if (r->role != role)
            continue;
        if (role == ROLE_SPECIMEN) {
            if (r->specimen < 0 || g.specimen_meta[r->specimen].purpose != purpose)
                continue;
            part = g.specimen_meta[r->specimen].index;
        } else {
            part = r->page;
        }
        if (part >= 0 && (size_t)part < count)
            parts[part] = snapshot->nodes[i].rect;
    }
}

static rmgui_input_t pointer_event(rmgui_input_kind_t kind, int x, int y)
{
    rmgui_input_t in;
    memset(&in, 0, sizeof in);
    in.kind = kind;
    in.u.pointer.x = x;
    in.u.pointer.y = y;
    return in;
}

static rmgui_input_t plain_event(rmgui_input_kind_t kind)
{
    rmgui_input_t in;
    memset(&in, 0, sizeof in);
    in.kind = kind;
    return in;
}

/* ------------------------------------------------------------- delivery */

static rmgui_style_class_t live_class(void)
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

/* One event to one target's element, and the page's response to it. */
static rmgui_input_result_t deliver(target_t target, const rmgui_input_t *in)
{
    rmgui_rect_t parts[RMGUI_TAB_MAX];
    rmgui_input_result_t r;

    memset(&r, 0, sizeof r);
    switch (target) {
    case TARGET_LIVE:
        return deliver_live(in);
    case TARGET_PAGE_STRIP:
        part_rects(ROLE_PAGE_TAB, SPEC_STATIC, parts,
                   RMGUI_SHOWCASE_PAGE_COUNT);
        r = rmgui_tab_input(&g.tabs, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            (void)rmgui_showcase_select_page(r.value);
        break;
    case TARGET_GROUP_STRIP:
        part_rects(ROLE_GROUP_TAB, SPEC_STATIC, parts, RMGUI_TAB_MAX);
        r = rmgui_tab_input(&g.group_tabs, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            (void)rmgui_showcase_select_group(r.value);
        break;
    case TARGET_PANEL_STRIP:
        part_rects(ROLE_SPECIMEN, SPEC_PANEL_TAB, parts, PANEL_TABS);
        r = rmgui_tab_input(&g.panel_tabs, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "selected=%d label=\"%s\"", r.value,
                       PANEL_LABELS[r.value]);
        break;
    case TARGET_DENSITY:
        part_rects(ROLE_SPECIMEN, SPEC_RADIO, parts, RADIO_OPTIONS);
        r = rmgui_choice_input(&g.density, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "group=density value=\"%s\"",
                       DENSITY_LABELS[r.value]);
        break;
    case TARGET_LIST:
        part_rects(ROLE_SPECIMEN, SPEC_LIST_ROW, parts, LIST_ROWS);
        r = rmgui_list_row_input(&g.list, parts, in);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            emit_value("change", "row=%d label=\"%s\"", r.value,
                       LIST_LABELS[r.value]);
        break;
    case TARGET_VALUE:
        if (g.value_row < 0 || g.value_row >= g.variable_count)
            break;
        r = rmgui_field_input(&g.value_entry, &g.value_layout,
                              node_rect(g.variable_values[g.value_row]), in);
        if (r.kind == RMGUI_INPUT_RESULT_SUBMIT)
            commit_value_edit(1);
        else if (r.kind == RMGUI_INPUT_RESULT_CANCEL)
            commit_value_edit(0);
        if (r.consumed && in->kind != RMGUI_INPUT_KIND_POINTER_MOVE)
            g.caret_epoch = g.caret_frame;
        break;
    case TARGET_HOST:
    case TARGET_NONE:
    default:
        break;
    }
    return r;
}

/* --------------------------------------------------------------- focus */

/*
 * Focus is the kernel's; the elements learn of it here. A value row the focus
 * leaves commits what was typed, the row it lands on starts editing, and the
 * element that lost the focus hears FOCUS_OUT before the one that gained it
 * hears FOCUS_IN. Host controls carry no element state: the host paints their
 * FOCUSED from the kernel directly.
 */
void sync_focus(void)
{
    int focus = focused_node();
    int row = focus >= 0 && g.roles[focus].role == ROLE_VAR_VALUE
                  ? g.roles[focus].variable : -1;
    target_t target;
    rmgui_input_t in;

    if (g.value_row >= 0 && g.value_row != row) {
        commit_value_edit(1);
        g.value_row = -1;
    }
    if (row >= 0 && g.value_row != row)
        begin_value_edit(row);
    target = target_of(focus);
    if (target == TARGET_HOST)
        target = TARGET_NONE;
    if (target != g.focus_target) {
        in = plain_event(RMGUI_INPUT_KIND_FOCUS_OUT);
        (void)deliver(g.focus_target, &in);
        in = plain_event(RMGUI_INPUT_KIND_FOCUS_IN);
        (void)deliver(target, &in);
        g.focus_target = target;
        g.caret_epoch = g.caret_frame;
    }
}

static void set_focus(int index)
{
    if (index >= 0)
        (void)rmgui_focus_set(&g.kernel, (size_t)index);
    sync_focus();
}

/* ------------------------------------------------------- host controls */

/* A completed click (or SPACE/ENTER) on one of the host's own controls, or on
 * a strip tab the keyboard reached, which selects it. */
static void activate_host(int index)
{
    if (index < 0)
        return;
    switch (g.roles[index].role) {
    case ROLE_PAGE_TAB:
        (void)rmgui_showcase_select_page(g.roles[index].page);
        break;
    case ROLE_GROUP_TAB:
        (void)rmgui_showcase_select_group(g.roles[index].page);
        break;
    case ROLE_TOGGLE:
        g.live_disabled = !g.live_disabled;
        apply_live_disabled();
        break;
    case ROLE_SPECIMEN: {
        int slot = g.roles[index].specimen;
        size_t which;
        uint64_t focus = 0;
        if (slot < 0 || g.specimen_meta[slot].purpose != SPEC_PANEL_TAB)
            break;
        which = (size_t)g.specimen_meta[slot].index;
        if (which != g.panel_tabs.selected &&
            rmgui_tab_select(&g.panel_tabs, which, 0, RMGUI_TAB_FOCUS_KEEP,
                             &focus) == 0)
            emit_value("change", "selected=%d label=\"%s\"", (int)which,
                       PANEL_LABELS[which]);
        break;
    }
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
    case ROLE_RESET:
        (void)rmgui_showcase_reset();
        break;
    case ROLE_EXPORT:
        (void)rmgui_showcase_export();
        break;
    case ROLE_VAR_VALUE:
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

static int is_live_node(int index)
{
    return index >= 0 && g.live_specimen >= 0 &&
           (size_t)index == g.specimen_nodes[g.live_specimen];
}

/* The SELECTED demonstration bit a completed activation of the live element
 * toggles, on every page whose element does not own a selection. */
static void toggle_live_selected(void)
{
    if (live_class() != RMGUI_STYLE_CLASS_RADIO)
        g.live_selected = !g.live_selected;
}

/* --------------------------------------------------------------- pointer */

/* Pointer ownership after a move: the element holding a press sees every
 * move, the element under the pointer sees it too, and the one the pointer
 * left hears LEAVE unless it is the one holding the press. */
static void route_move(int x, int y)
{
    rmgui_input_t in = pointer_event(RMGUI_INPUT_KIND_POINTER_MOVE, x, y);
    int hit = g.pointer_inside ? interactive_at(x, y) : -1;
    target_t target = target_of(hit);

    g.hover_node = hit;
    if (g.press_target != TARGET_NONE)
        (void)deliver(g.press_target, &in);
    if (target != g.hover_target) {
        if (g.hover_target != g.press_target) {
            rmgui_input_t leave = plain_event(RMGUI_INPUT_KIND_POINTER_LEAVE);
            (void)deliver(g.hover_target, &leave);
        }
        g.hover_target = target;
    }
    if (target != g.press_target)
        (void)deliver(target, &in);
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
    route_move(x, y);
}

void rmgui_showcase_pointer_button(int x, int y, int down)
{
    rmgui_input_t in;
    rmgui_input_result_t r;
    int hit;
    target_t target;

    if (!g.ready)
        return;
    if (!down && g.press_node >= 0 &&
        g.roles[g.press_node].role == ROLE_VAR_TRACK) {
        /* The drag installed every value the pointer passed through, so the
         * release only ends it — re-writing the same value here would count a
         * second edit for one gesture. */
        g.press_node = -1;
        g.press_target = TARGET_NONE;
        g.pointer_down = 0;
        rmgui_showcase_pointer_move(x, y);
        return;
    }
    rmgui_showcase_pointer_move(x, y);
    hit = g.hover_node;
    target = g.hover_target;
    if (down) {
        in = pointer_event(RMGUI_INPUT_KIND_POINTER_PRESS, x, y);
        /* An open popup sees every press first: one outside it closes it and
         * is then routed on to what is under the pointer. */
        if (g.dropdown.open && target != TARGET_LIVE)
            (void)deliver(TARGET_LIVE, &in);
        g.press_node = hit;
        g.press_target = target;
        g.pointer_down = 1;
        if (target == TARGET_HOST)
            drag_track(hit, x);
        else
            (void)deliver(target, &in);
        return;
    }
    g.pointer_down = 0;
    in = pointer_event(RMGUI_INPUT_KIND_POINTER_RELEASE, x, y);
    memset(&r, 0, sizeof r);
    if (hit >= 0 && hit == g.press_node) {
        /*
         * Focus follows the completed click, not the press: pressing a
         * control is a gesture that can still be abandoned, and the state
         * label must report HOVER+PRESSED while it is in flight rather than
         * claiming the focus too early. An open popup's scope refuses it.
         */
        set_focus(hit);
        if (g.press_target == TARGET_HOST)
            activate_host(hit);
    }
    if (g.press_target != TARGET_HOST)
        r = deliver(g.press_target, &in);
    if (hit >= 0 && hit == g.press_node && is_live_node(hit) &&
        !(live_class() == RMGUI_STYLE_CLASS_WINDOW_FRAME &&
          r.kind == RMGUI_INPUT_RESULT_ACTION))
        toggle_live_selected();
    g.press_node = -1;
    g.press_target = TARGET_NONE;
}

void rmgui_showcase_pointer_leave(void)
{
    rmgui_input_t in = plain_event(RMGUI_INPUT_KIND_POINTER_LEAVE);
    target_t target;

    if (!g.ready)
        return;
    g.pointer_inside = 0;
    g.pointer_down = 0;
    g.hover_node = -1;
    g.press_node = -1;
    g.hover_target = g.press_target = TARGET_NONE;
    for (target = TARGET_LIVE; target < TARGET_HOST; ++target)
        (void)deliver(target, &in);
}

/*
 * A rebuilt tree has new indices, so pointer ownership is recovered from the
 * retained pointer position rather than dropped: opening a popup must not
 * make the element under the cursor forget it is hovered (or pressed). The
 * elements keep their own states; the host's node indices are re-found.
 */
void pointer_rebuilt(void)
{
    g.hover_node = g.pointer_inside
                       ? interactive_at(g.pointer_x, g.pointer_y) : -1;
    g.press_node = g.pointer_down ? g.hover_node : -1;
    if (!g.pointer_down && g.pointer_inside)
        route_move(g.pointer_x, g.pointer_y);
}

/* ------------------------------------------------------------- keyboard */

static rmgui_input_t key_event(rmgui_input_key_t key, unsigned mods)
{
    rmgui_input_t in;
    memset(&in, 0, sizeof in);
    in.kind = RMGUI_INPUT_KIND_KEY;
    in.u.key.key = key;
    in.u.key.mods = mods;
    return in;
}

void rmgui_showcase_key(int key)
{
    static const rmgui_input_key_t KEYS[RMGUI_SHOWCASE_KEY_COUNT] = {
        RMGUI_INPUT_KEY_TAB,   RMGUI_INPUT_KEY_TAB,
        RMGUI_INPUT_KEY_LEFT,  RMGUI_INPUT_KEY_RIGHT,
        RMGUI_INPUT_KEY_HOME,  RMGUI_INPUT_KEY_END,
        RMGUI_INPUT_KEY_SPACE, RMGUI_INPUT_KEY_ENTER,
        RMGUI_INPUT_KEY_BACKSPACE, RMGUI_INPUT_KEY_DELETE,
        RMGUI_INPUT_KEY_ESCAPE};
    rmgui_input_t in;
    rmgui_input_result_t r;
    int focus;

    if (!g.ready || key < 0 || key >= RMGUI_SHOWCASE_KEY_COUNT)
        return;
    in = key_event(KEYS[key],
                   key == RMGUI_SHOWCASE_KEY_SHIFT_TAB ? RMGUI_INPUT_MOD_SHIFT
                                                       : 0u);
    /* An open popup sees every key first. */
    if (g.dropdown.open && g.focus_target != TARGET_LIVE &&
        deliver(TARGET_LIVE, &in).consumed)
        return;
    r = deliver(g.focus_target, &in);
    focus = focused_node();
    /* SPACE and ENTER on the live element are its activation, which toggles
     * the demonstration bit whatever the element made of the key; the field
     * types the space and submits instead. */
    if ((in.u.key.key == RMGUI_INPUT_KEY_SPACE ||
         in.u.key.key == RMGUI_INPUT_KEY_ENTER) &&
        is_live_node(focus) && live_class() != RMGUI_STYLE_CLASS_FIELD) {
        toggle_live_selected();
        return;
    }
    if (r.consumed)
        return;
    switch (in.u.key.key) {
    case RMGUI_INPUT_KEY_TAB: {
        size_t target = 0;
        if (rmgui_focus_traverse(&g.kernel, g.page_root,
                                 key == RMGUI_SHOWCASE_KEY_TAB
                                     ? RMGUI_FOCUS_DIRECTION_NEXT
                                     : RMGUI_FOCUS_DIRECTION_PREVIOUS,
                                 &target) == 0)
            sync_focus();
        break;
    }
    case RMGUI_INPUT_KEY_LEFT:
    case RMGUI_INPUT_KEY_RIGHT:
    case RMGUI_INPUT_KEY_HOME:
    case RMGUI_INPUT_KEY_END:
        /* Motion the focused element did not use is the page strip's. */
        if (g.focus_target != TARGET_PAGE_STRIP)
            (void)deliver(TARGET_PAGE_STRIP, &in);
        break;
    case RMGUI_INPUT_KEY_SPACE:
    case RMGUI_INPUT_KEY_ENTER:
        activate_host(focus);
        break;
    default:
        break;
    }
}

void rmgui_showcase_text(const char *utf8)
{
    rmgui_input_t in;

    if (!g.ready || utf8 == NULL || utf8[0] == '\0')
        return;
    if (g.focus_target != TARGET_VALUE &&
        !(g.focus_target == TARGET_LIVE &&
          live_class() == RMGUI_STYLE_CLASS_FIELD))
        return;
    memset(&in, 0, sizeof in);
    in.kind = RMGUI_INPUT_KIND_TEXT;
    in.u.text.utf8 = utf8;
    in.u.text.length = strlen(utf8);
    (void)deliver(g.focus_target, &in);
}
