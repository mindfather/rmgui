/*
 * rmgui_showcase_input.c — routing: pointer, wheel and keyboard events become
 * rmgui_input_t events for the page's elements, whose input functions own
 * hover, press, focus, selection and values; the host keeps its own controls
 * (the DISABLED toggle, the top bar and the inspector), the SELECTED
 * demonstration bit and the focus policy, and records what the last element
 * made of its event for the status band. The Settings window's chrome sees
 * every pointer event first. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_topics.h"

#include <string.h>

/* ---------------------------------------------------------- hit testing */

/* Whether the live page routes events to its exhibit cells at all. */
static int exhibits_take_input(void)
{
    return PAGES[g.page].hooks->event != NULL;
}

/*
 * Hit testing walks the published snapshot in reverse paint order and uses the
 * library's own contour (rmgui_layout_contains), so the surface never keeps a
 * second idea of where a node is. Overlay paths are painted last, so an open
 * popup is hit before the row that anchors it. The Settings window is opaque:
 * a point inside it that none of its controls take reaches nothing beneath.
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
        case ROLE_BANK_TAB:
        case ROLE_STRIP_STEP:
        case ROLE_SETTINGS_BUTTON:
        case ROLE_TOGGLE:
        case ROLE_GROUP_TAB:
        case ROLE_VAR_TRACK:
        case ROLE_VAR_STEP:
        case ROLE_VAR_CYCLE:
        case ROLE_VAR_VALUE:
        case ROLE_RESET:
        case ROLE_EXPORT:
        case ROLE_IMPORT:
        case ROLE_REPORT:
        case ROLE_CHOICE:
        case ROLE_CHOICE_OPTION:
            interactive = 1;
            break;
        case ROLE_EXHIBIT:
            interactive = exhibits_take_input();
            break;
        case ROLE_SPECIMEN: {
            int slot = g.roles[index].specimen;
            interactive = slot >= 0 &&
                          g.specimen_meta[slot].purpose != SPEC_STATIC &&
                          g.specimen_meta[slot].purpose != SPEC_KERNEL;
            break;
        }
        case ROLE_SETTINGS:
            if (rmgui_layout_contains(&snapshot->nodes[index], x, y))
                return -1;
            continue;
        default:
            interactive = 0;
            break;
        }
        if (interactive && !g.roles[index].disabled &&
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
    case ROLE_BANK_TAB:
        return TARGET_BANK_STRIP;
    case ROLE_GROUP_TAB:
        return TARGET_GROUP_STRIP;
    case ROLE_EXHIBIT:
        return exhibits_take_input() ? TARGET_EXHIBIT : TARGET_NONE;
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
    case ROLE_CHOICE:
    case ROLE_CHOICE_OPTION:
        return (target_t)(TARGET_CHOICE + g.roles[index].cell);
    case ROLE_VAR_VALUE:
        return g.value_row == g.roles[index].variable ? TARGET_VALUE
                                                      : TARGET_HOST;
    case ROLE_STRIP_STEP:
    case ROLE_SETTINGS_BUTTON:
    case ROLE_TOGGLE:
    case ROLE_VAR_TRACK:
    case ROLE_VAR_STEP:
    case ROLE_VAR_CYCLE:
    case ROLE_RESET:
    case ROLE_EXPORT:
    case ROLE_IMPORT:
    case ROLE_REPORT:
        return TARGET_HOST;
    default:
        return TARGET_NONE;
    }
}

/* The exhibit cell node `index` is, by node id; 0 for any other node. */
static uint64_t exhibit_of(int index)
{
    if (index < 0 || target_of(index) != TARGET_EXHIBIT)
        return 0;
    return node_declared((size_t)index).id;
}

rmgui_rect_t node_rect(size_t index)
{
    const rmgui_layout_snapshot_node_t *node =
        rmgui_layout_snapshot_node(&g.kernel, index);
    rmgui_rect_t none = {0, 0, 0, 0};
    return node != NULL ? node->rect : none;
}

void part_rects(role_kind_t role, spec_purpose_t purpose, rmgui_rect_t *parts,
                size_t count)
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
        } else if (role == ROLE_PAGE_TAB) {
            part = r->page - bank_first(bank_of(g.page));
        } else {
            part = r->page;
        }
        if (part >= 0 && (size_t)part < count)
            parts[part] = snapshot->nodes[i].rect;
    }
}

rmgui_input_t pointer_event(rmgui_input_kind_t kind, int x, int y)
{
    rmgui_input_t in;
    memset(&in, 0, sizeof in);
    in.kind = kind;
    in.u.pointer.x = x;
    in.u.pointer.y = y;
    return in;
}

/* 1 when the live element is inside a published POPUP layer: its popup is
 * the element itself. */
static int live_is_popped(void)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    int index;
    int depth;
    size_t i;

    if (snapshot == NULL || live_class() != RMGUI_STYLE_CLASS_CONTEXT_MENU)
        return 0;
    index = (int)g.specimen_nodes[g.live_specimen];
    for (depth = 0; index >= 0 && depth <= RMGUI_SHOWCASE_NODE_CAPACITY; ++depth) {
        for (i = 0; i < snapshot->overlay_count; ++i) {
            if (snapshot->overlay_layers[i].node == (uint32_t)index &&
                snapshot->overlay_layers[i].mode == RMGUI_LAYOUT_OVERLAY_MODE_POPUP)
                return 1;
        }
        index = rmgui_layout_links(&g.kernel, (size_t)index).parent;
    }
    return 0;
}

/* The target whose popup is open: while published it sees every press, wheel
 * and key first. */
static target_t popup_target(void)
{
    int choice;

    if (g.dropdown.open || live_is_popped())
        return TARGET_LIVE;
    for (choice = 0; choice < CHOICE_COUNT; ++choice) {
        if (g.choice_dropdown[choice].open)
            return (target_t)(TARGET_CHOICE + choice);
    }
    return TARGET_NONE;
}

/* 1 when `target` is one of the Settings window's choice rows. */
static int is_choice(target_t target)
{
    return target >= TARGET_CHOICE && target <= TARGET_CHOICE_LAST;
}

static rmgui_input_t plain_event(rmgui_input_kind_t kind)
{
    rmgui_input_t in;
    memset(&in, 0, sizeof in);
    in.kind = kind;
    return in;
}

/* ------------------------------------------------------- the input line */

/* Set while the pointer is replayed against a rebuilt tree: that replay is
 * not input, so the input line does not record it. */
static int replaying;

void note_event(const rmgui_input_t *in)
{
    if (replaying)
        return;
    if (g.input.trail_frame != g.frame_serial) {
        g.input.trail_count = 0;
        g.input.trail_frame = g.frame_serial;
    }
    if (g.input.trail_count == 0 ||
        g.input.trail[g.input.trail_count - 1] != in->kind) {
        if (g.input.trail_count < (int)(sizeof g.input.trail /
                                        sizeof g.input.trail[0]))
            ++g.input.trail_count;
        g.input.trail[g.input.trail_count - 1] = in->kind;
    }
    g.input.seen = 1;
    g.input.kind = in->kind;
    if (in->kind == RMGUI_INPUT_KIND_KEY) {
        g.input.key = in->u.key.key;
        g.input.mods = in->u.key.mods;
    }
    g.input.notches_x = in->kind == RMGUI_INPUT_KIND_WHEEL
                            ? in->u.wheel.notches_x : 0;
    g.input.notches_y = in->kind == RMGUI_INPUT_KIND_WHEEL
                            ? in->u.wheel.notches_y : 0;
    g.input.text_bytes = in->kind == RMGUI_INPUT_KIND_TEXT ? in->u.text.length
                                                           : 0u;
    g.input.element = NULL;
    g.input.reported = 0;
}

void note_result(const char *element, rmgui_input_result_t r)
{
    if (replaying)
        return;
    g.input.element = element;
    g.input.reported = 1;
    g.input.result = r;
}

/* ------------------------------------------------------------- delivery */

/*
 * LEFT on the page strip's first tab and RIGHT on its last step into the
 * neighbouring bank, so the keyboard walks every page in order and wraps from
 * the last page to the first. 1, with *r the strip's CHANGE, when `in` was
 * such a step; 0 leaves it to the strip.
 */
static int step_across_banks(const rmgui_input_t *in, rmgui_input_result_t *r)
{
    int step;
    int page;

    if (in->kind != RMGUI_INPUT_KIND_KEY)
        return 0;
    if (in->u.key.key == RMGUI_INPUT_KEY_LEFT && g.tabs.selected == 0)
        step = -1;
    else if (in->u.key.key == RMGUI_INPUT_KEY_RIGHT &&
             g.tabs.selected + 1u == g.tabs.count)
        step = 1;
    else
        return 0;
    page = (g.page + step + RMGUI_SHOWCASE_PAGE_COUNT) % RMGUI_SHOWCASE_PAGE_COUNT;
    if (bank_of(page) == bank_of(g.page))
        return 0;
    memset(r, 0, sizeof *r);
    r->consumed = 1;
    if (rmgui_showcase_select_page(page) != 0)
        return 1;
    r->kind = RMGUI_INPUT_RESULT_CHANGE;
    r->value = page - bank_first(bank_of(page));
    r->repaint = 1;
    return 1;
}

/* One event to the exhibit cell whose node id is `cell_id`, through the
 * page's event hook. */
static rmgui_input_result_t deliver_exhibit(uint64_t cell_id,
                                            const rmgui_input_t *in)
{
    rmgui_input_result_t r;
    size_t index = 0;

    memset(&r, 0, sizeof r);
    if (!exhibits_take_input() ||
        rmgui_layout_find(&g.kernel, cell_id, &index) != 0 ||
        g.roles[index].role != ROLE_EXHIBIT)
        return r;
    r.consumed = PAGES[g.page].hooks->event(index, g.roles[index].cell, in) != 0;
    return r;
}

/* One event to one target's element (an exhibit target is the cell whose
 * node id is `cell_id`), and the page's response to it. */
static rmgui_input_result_t deliver(target_t target, uint64_t cell_id,
                                    const rmgui_input_t *in)
{
    rmgui_rect_t parts[SHOWCASE_TAB_CAPACITY];
    rmgui_input_result_t r;

    memset(&r, 0, sizeof r);
    /* A target whose element is not on the surface receives nothing. */
    if (target == TARGET_NONE || target == TARGET_HOST ||
        (target == TARGET_VALUE &&
         (g.value_row < 0 || g.value_row >= g.variable_count)) ||
        (target == TARGET_GROUP_STRIP && !playground_active()) ||
        (is_choice(target) && !settings_is_open()))
        return r;
    note_event(in);
    if (is_choice(target))
        return settings_choice_deliver((settings_choice_t)(target - TARGET_CHOICE),
                                       in);
    switch (target) {
    case TARGET_LIVE:
    case TARGET_PANEL_STRIP:
    case TARGET_DENSITY:
    case TARGET_LIST:
        return class_deliver(target, in);
    case TARGET_EXHIBIT:
        return deliver_exhibit(cell_id, in);
    case TARGET_PAGE_STRIP:
        if (step_across_banks(in, &r)) {
            note_result("page-strip", r);
            break;
        }
        part_rects(ROLE_PAGE_TAB, SPEC_STATIC, parts, SHOWCASE_TAB_CAPACITY);
        r = SHOW(rmgui_tab_input)(&g.tabs, &parts[g.tabs.first_visible], in);
        note_result("page-strip", r);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            (void)rmgui_showcase_select_page(bank_first(bank_of(g.page)) + r.value);
        break;
    case TARGET_BANK_STRIP:
        part_rects(ROLE_BANK_TAB, SPEC_STATIC, parts, BANK_COUNT);
        r = rmgui_tab_input(&g.bank_tabs, &parts[g.bank_tabs.first_visible], in);
        note_result("bank-strip", r);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            (void)rmgui_showcase_select_page(bank_first((bank_t)r.value));
        break;
    case TARGET_GROUP_STRIP:
        part_rects(ROLE_GROUP_TAB, SPEC_STATIC, parts, SHOWCASE_TAB_CAPACITY);
        r = rmgui_tab_input(&g.group_tabs, parts, in);
        note_result("group-strip", r);
        if (r.kind == RMGUI_INPUT_RESULT_CHANGE)
            (void)rmgui_showcase_select_group(r.value);
        break;
    case TARGET_VALUE:
        r = SHOW(rmgui_field_input)(&g.value_entry, &g.value_layout,
                                    node_rect(g.variable_values[g.value_row]), in);
        note_result("value-entry", r);
        if (r.kind == RMGUI_INPUT_RESULT_SUBMIT)
            commit_value_edit(1);
        else if (r.kind == RMGUI_INPUT_RESULT_CANCEL)
            commit_value_edit(0);
        if (r.consumed && in->kind != RMGUI_INPUT_KIND_POINTER_MOVE)
            g.caret_epoch_ms = g.clock_ms;
        break;
    case TARGET_NONE:
    case TARGET_HOST:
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
static void sync_focus(void)
{
    int focus = focused_node();
    int row = focus >= 0 && g.roles[focus].role == ROLE_VAR_VALUE
                  ? g.roles[focus].variable : -1;
    target_t target;
    uint64_t cell_id;
    rmgui_input_t in;

    if (g.value_row >= 0 && g.value_row != row) {
        commit_value_edit(1);
        g.value_row = -1;
    }
    if (row >= 0 && g.value_row != row)
        begin_value_edit(row);
    target = target_of(focus);
    cell_id = exhibit_of(focus);
    if (target == TARGET_HOST)
        target = TARGET_NONE;
    if (target != g.focus_target || cell_id != g.focus_exhibit) {
        in = plain_event(RMGUI_INPUT_KIND_FOCUS_OUT);
        (void)deliver(g.focus_target, g.focus_exhibit, &in);
        in = plain_event(RMGUI_INPUT_KIND_FOCUS_IN);
        (void)deliver(target, cell_id, &in);
        g.focus_target = target;
        g.focus_exhibit = cell_id;
        g.caret_epoch_ms = g.clock_ms;
    }
}

/*
 * Focus follows a completed primary click: the focusable node it completed
 * on (`index`) takes it; any other click (index -1, a node that takes no
 * focus, or one an open popup's scope refuses) clears it, together with the
 * ids that would carry it across the next rebuild.
 */
static void click_focus(int index)
{
    if (index < 0 || SHOW(rmgui_focus_set)(&g.kernel, (size_t)index) != 0) {
        (void)SHOW(rmgui_focus_clear)(&g.kernel);
        g.focus_id = 0;
        g.focus_invoker = 0;
        g.focus_in_settings = 0;
    }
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
    case ROLE_BANK_TAB:
        (void)rmgui_showcase_select_page(bank_first((bank_t)g.roles[index].page));
        break;
    case ROLE_STRIP_STEP:
        (void)rmgui_showcase_select_page(
            (g.page + g.roles[index].channel + RMGUI_SHOWCASE_PAGE_COUNT) %
            RMGUI_SHOWCASE_PAGE_COUNT);
        break;
    case ROLE_SETTINGS_BUTTON:
        settings_toggle();
        break;
    case ROLE_GROUP_TAB:
        (void)rmgui_showcase_select_group(g.roles[index].page);
        break;
    case ROLE_TOGGLE:
        g.live_disabled = !g.live_disabled;
        apply_live_disabled();
        break;
    case ROLE_SPECIMEN:
        class_activate(g.roles[index].specimen);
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
            (g.variables[variable].value + 1) %
                (g.variables[variable].kind == RMGUI_VAR_SPRING
                     ? (int)RMGUI_STYLE_SPRING_COUNT : (int)RMGUI_STYLE_TEXT_COUNT));
        break;
    }
    case ROLE_RESET:
        (void)rmgui_showcase_reset();
        break;
    case ROLE_EXPORT:
        (void)rmgui_showcase_export();
        break;
    case ROLE_IMPORT:
        ++g.import_serial;
        break;
    case ROLE_REPORT:
        (void)rmgui_showcase_report(1);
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
 * toggles, on every page whose element does not own a selection. A DISABLED
 * live element is never activated, so nothing toggles. */
static void toggle_live_selected(void)
{
    if (live_class() != RMGUI_STYLE_CLASS_CHOICE && !g.live_disabled)
        g.live_selected = !g.live_selected;
}

/* --------------------------------------------------------------- pointer */

/* Pointer ownership after a move: the element holding a press sees every
 * move, the element under the pointer sees it too, and the one the pointer
 * left hears LEAVE unless it is the one holding the press. A pointer the
 * Settings window's chrome took (`covered`) is over no page element. */
static void route_move(int x, int y, int covered)
{
    rmgui_input_t in = pointer_event(RMGUI_INPUT_KIND_POINTER_MOVE, x, y);
    int hit = g.pointer_inside && !covered ? interactive_at(x, y) : -1;
    target_t target = target_of(hit);
    uint64_t cell_id = exhibit_of(hit);

    g.hover_node = hit;
    if (g.press_target != TARGET_NONE)
        (void)deliver(g.press_target, g.press_exhibit, &in);
    if (target != g.hover_target || cell_id != g.hover_exhibit) {
        if (g.hover_target != g.press_target ||
            g.hover_exhibit != g.press_exhibit) {
            rmgui_input_t leave = plain_event(RMGUI_INPUT_KIND_POINTER_LEAVE);
            (void)deliver(g.hover_target, g.hover_exhibit, &leave);
        }
        g.hover_target = target;
        g.hover_exhibit = cell_id;
    }
    if (target != g.press_target || cell_id != g.press_exhibit)
        (void)deliver(target, cell_id, &in);
}

/* ------------------------------------------------------------ panning */

/* The panes the page offered this frame (valid while offer_serial is the
 * current g.frame_serial), and the pan the middle button holds: the kernel
 * SCROLL node by id, or an offered pane (node_id 0), with the pointer and
 * both offsets at the press. */
static struct {
    size_t node;
    rmgui_scroll_t *scroll;
} offers[PAN_OFFER_CAP];
static size_t offer_count;
static unsigned offer_serial;
static struct {
    int held;
    uint64_t node_id;
    rmgui_scroll_t *pane;
    int x, y, offset_x, offset_y;
} pan;

static uint64_t selector_focus_id;

/* Cancellation reaches the mounted child while its node ids still resolve. */
static void cancel_topic_cell(const topic_views_t *views, const page_hooks_t *active,
                              uint64_t id, rmgui_input_kind_t kind)
{
    size_t index;
    rmgui_input_t in = plain_event(kind);

    if (active == NULL || active->event == NULL || id == 0 ||
        rmgui_layout_find(&g.kernel, id, &index) != 0 ||
        g.roles[index].role != ROLE_EXHIBIT ||
        node_declared(index).id == node_id(views->tag,
                                         (unsigned)g.roles[index].cell))
        return;
    (void)active->event(index, g.roles[index].cell, &in);
}

int topic_views_event(topic_views_t *views, int cell, const rmgui_input_t *in,
                      const page_hooks_t *active)
{
    unsigned i = (unsigned)cell - TOPIC_VIEW_CELL_BASE;
    rmgui_input_result_t r;
    rmgui_input_t leave = plain_event(RMGUI_INPUT_KIND_POINTER_LEAVE);

    if (views == NULL || i >= views->count || i >= TOPIC_VIEW_MAX)
        return 0;
    if (in == NULL || (views->built & (1u << i)) == 0)
        return 0;
    r = SHOW(rmgui_button_input)(&views->buttons[i], node_rect(views->nodes[i]), in);
    note_result("page-view", r);
    if (r.kind != RMGUI_INPUT_RESULT_ACTIVATE || i == views->selected)
        return r.consumed;

    cancel_topic_cell(views, active, g.focus_exhibit, RMGUI_INPUT_KIND_FOCUS_OUT);
    cancel_topic_cell(views, active, g.press_exhibit, RMGUI_INPUT_KIND_POINTER_LEAVE);
    if (g.hover_exhibit != g.press_exhibit)
        cancel_topic_cell(views, active, g.hover_exhibit, RMGUI_INPUT_KIND_POINTER_LEAVE);
    /* Submit remains mounted, but a held pointer cannot cross a tree rebuild. */
    if (g.press_target != TARGET_EXHIBIT)
        (void)deliver(g.press_target, 0, &leave);
    if (active != NULL && active->leave != NULL)
        active->leave();
    views->selected = i;
    memset(views->buttons, 0, sizeof views->buttons);
    g.pointer_down = 0;
    g.hover_node = g.press_node = -1;
    g.hover_target = g.press_target = g.focus_target = TARGET_NONE;
    g.hover_exhibit = g.press_exhibit = g.focus_exhibit = 0;
    g.focus_invoker = 0;
    g.focus_in_settings = 0;
    memset(&pan, 0, sizeof pan);
    offer_count = 0;
    selector_focus_id = node_id(views->tag, TOPIC_VIEW_CELL_BASE + i);
    g.focus_id = selector_focus_id;
    /* A departing modal can refuse focus until the new tree is published. */
    (void)SHOW(rmgui_focus_set)(&g.kernel, views->nodes[i]);
    g.structure_dirty = 1;
    damage_full();
    note_result("page-view", r);
    return 1;
}

int pan_offer(size_t index, rmgui_scroll_t *scroll)
{
    if (offer_serial != g.frame_serial) {
        offer_serial = g.frame_serial;
        offer_count = 0;
    }
    if (offer_count >= PAN_OFFER_CAP)
        return -1;
    offers[offer_count].node = index;
    offers[offer_count].scroll = scroll;
    ++offer_count;
    return 0;
}

/* The pane offered this frame for node `index`, or NULL. */
static rmgui_scroll_t *offered_at(size_t index)
{
    size_t i;
    if (offer_serial != g.frame_serial)
        return NULL;
    for (i = 0; i < offer_count; ++i) {
        if (offers[i].node == index)
            return offers[i].scroll;
    }
    return NULL;
}

/* 1 when `scroll` is still offered this frame. */
static int is_offered(const rmgui_scroll_t *scroll)
{
    size_t i;
    if (offer_serial != g.frame_serial)
        return 0;
    for (i = 0; i < offer_count; ++i) {
        if (offers[i].scroll == scroll)
            return 1;
    }
    return 0;
}

/* The kernel's scroll state of node `index`; NULL for a node without one. */
static rmgui_scroll_t *kernel_scroll(size_t index)
{
    uint32_t handle = node_declared(index).scroll;
    return handle != 0 ? rmgui_layout_scroll_state(&g.kernel, handle) : NULL;
}

static int can_scroll(const rmgui_scroll_t *s)
{
    return s != NULL && (rmgui_scroll_max_offset(s, RMGUI_SCROLL_AXES_X) > 0 ||
                         rmgui_scroll_max_offset(s, RMGUI_SCROLL_AXES_Y) > 0);
}

/* Grabs the scrollable nearest the frontmost published node under (x, y):
 * that node or its nearest ancestor with an offered pane or a kernel scroll
 * state that has room to scroll. 1 when the pan now holds one. */
static int pan_grab(int x, int y)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t i;
    int index;

    if (snapshot == NULL)
        return 0;
    for (i = snapshot->paint_count; i-- > 0;) {
        if (rmgui_layout_contains(&snapshot->nodes[snapshot->paint_order[i]], x, y))
            break;
    }
    if (i >= snapshot->paint_count)
        return 0;
    for (index = (int)snapshot->paint_order[i]; index >= 0;
         index = rmgui_layout_links(&g.kernel, (size_t)index).parent) {
        rmgui_scroll_t *pane = offered_at((size_t)index);
        rmgui_scroll_t *s = pane != NULL ? pane : kernel_scroll((size_t)index);
        if (!can_scroll(s))
            continue;
        pan.held = 1;
        pan.node_id = pane != NULL ? 0u : snapshot->nodes[index].id;
        pan.pane = pane;
        pan.x = x;
        pan.y = y;
        pan.offset_x = s->offset_x;
        pan.offset_y = s->offset_y;
        return 1;
    }
    return 0;
}

/* The held pan's scroll state, re-found now (a rebuild renumbers nodes);
 * NULL once its node left the tree or its pane is no longer offered. */
static rmgui_scroll_t *pan_scroll(void)
{
    size_t index;
    if (pan.node_id == 0)
        return is_offered(pan.pane) ? pan.pane : NULL;
    if (rmgui_layout_find(&g.kernel, pan.node_id, &index) != 0)
        return NULL;
    return kernel_scroll(index);
}

/* One axis follows the pointer: its offset at the press minus `travel`,
 * clamped to [0, max]. */
static void pan_axis(rmgui_scroll_t *s, rmgui_scroll_axes_t axis, int from,
                     int64_t travel)
{
    int64_t target = (int64_t)from - travel;
    int max = rmgui_scroll_max_offset(s, axis);
    (void)rmgui_scroll_set_offset(s, axis,
                                  (int)(target < 0 ? 0 : target > max ? max : target));
}

/* A move while the middle button holds a pan drags its content; 1 when it
 * did (the move then reaches no element). A pan whose scrollable is gone
 * is let go. */
static int pan_move(int x, int y)
{
    rmgui_scroll_t *s;
    if (!pan.held)
        return 0;
    s = pan_scroll();
    if (s == NULL) {
        pan.held = 0;
        return 0;
    }
    pan_axis(s, RMGUI_SCROLL_AXES_X, pan.offset_x, (int64_t)x - pan.x);
    pan_axis(s, RMGUI_SCROLL_AXES_Y, pan.offset_y, (int64_t)y - pan.y);
    return 1;
}

/* ------------------------------------------------------------- damage */

static int pointer_paints_at(int x, int y);

static int live_or_none(target_t target)
{
    return target == TARGET_NONE || target == TARGET_LIVE;
}

/*
 * Nonzero when the state now only routes to callers whose damage is
 * tracked: the live class, the desktop or the Widgets page. Settings and
 * the page strips still use conservative invalidation.
 */
static int input_narrow(int x, int y)
{
    int focus = focused_node();
    if ((desktop_is_taskbar() || (page_is_class(g.page) &&
        page_class(g.page) == RMGUI_STYLE_CLASS_WINDOW)) &&
        !settings_is_shown() && !pan.held &&
        (focus < 0 || (g.roles[focus].role == ROLE_EXHIBIT && g.roles[focus].cell == 1000)) &&
        (g.focus_target == TARGET_NONE ||
            (g.focus_target == TARGET_EXHIBIT && g.focus_exhibit == node_id(TAG_EXHIBIT, 1000))) &&
        (g.hover_target == TARGET_NONE ||
            (g.hover_target == TARGET_EXHIBIT && g.hover_exhibit == node_id(TAG_EXHIBIT, 1000))) &&
        (g.press_target == TARGET_NONE ||
            (g.press_target == TARGET_EXHIBIT && g.press_exhibit == node_id(TAG_EXHIBIT, 1000))))
        return 2;


    if (PAGES[g.page].hooks == &WIDGETS_PAGE && !settings_is_shown() && !pan.held &&
        (focus < 0 || g.roles[focus].role == ROLE_EXHIBIT) &&
        (g.hover_target == TARGET_NONE || g.hover_target == TARGET_EXHIBIT) &&
        (g.press_target == TARGET_NONE || g.press_target == TARGET_EXHIBIT) &&
        (g.focus_target == TARGET_NONE || g.focus_target == TARGET_EXHIBIT))
        return 3;
    return !settings_is_shown() && !pan.held && live_or_none(g.hover_target) &&
           live_or_none(g.press_target) && live_or_none(g.focus_target) &&
           (focus < 0 || is_live_node(focus)) && g.hover_exhibit == 0 &&
           g.press_exhibit == 0 && g.focus_exhibit == 0 && !pointer_paints_at(x, y);
}

/* After an input event whose state before it was `narrow` (input_narrow):
 * the whole sheet unless the state after it is narrow too. */
static void input_damage(int narrow)
{
    if (!narrow || narrow != input_narrow(g.pointer_x, g.pointer_y))
        damage_full();
}

void rmgui_showcase_pointer_middle(int x, int y, int down)
{
    if (!g.ready)
        return;
    damage_full();
    rmgui_showcase_pointer_move(x, y);
    if (!down) {
        pan.held = 0;
        return;
    }
    if (!pan.held && !g.pointer_down)
        (void)pan_grab(x, y);
}

static void pointer_move(int x, int y)
{
    rmgui_input_t in = pointer_event(RMGUI_INPUT_KIND_POINTER_MOVE, x, y);

    if (!g.ready)
        return;
    g.pointer_x = x;
    g.pointer_y = y;
    g.pointer_inside = x >= 0 && y >= 0 && x < g.fb.width && y < g.fb.height;
    if (pan_move(x, y))
        return;
    if (g.press_node >= 0 && g.roles[g.press_node].role == ROLE_VAR_TRACK) {
        drag_track(g.press_node, x);
        return;
    }
    route_move(x, y, settings_pointer(&in));
}

/* ------------------------------------------------------- quiet moves */

/*
 * Every field of g a pointer move reaching no Settings window, no exhibit
 * cell and no held press can write: the pointer's routing, the input line,
 * each element a move is delivered to, and what a delivery's result would
 * change (a rebuild, a page, an emission, a focus, an edit, a copy). The
 * pointer position itself is judged by pointer_paints_at.
 */
#define MOVE_WRITES(X)                                                           \
    X(input) X(pointer_inside) X(pointer_down) X(hover_node) X(press_node)       \
    X(hover_target) X(press_target) X(focus_target) X(hover_exhibit)             \
    X(press_exhibit) X(focus_exhibit) X(structure_dirty) X(page) X(tabs)         \
    X(bank_tabs) X(group_tabs) X(panel_tabs) X(live_selected) X(live_disabled)   \
    X(choice_dropdown) X(button) X(slider) X(check) X(density) X(dropdown)       \
    X(list) X(live_tab) X(menu) X(frame) X(activations) X(field_text)            \
    X(field_entry) X(field_layout) X(field_glyphs) X(field_glyph_mode)           \
    X(value_text) X(value_entry) X(value_layout) X(value_row) X(focus_id)        \
    X(caret_epoch_ms) X(emissions) X(emission_count) X(edits)                    \
    X(style_generation) X(export_serial) X(import_serial) X(clipboard_serial)
#define MOVE_BYTES(field) +sizeof g.field
#define MOVE_COPY(field)                                                         \
    memcpy(out + at, &g.field, sizeof g.field);                                  \
    at += sizeof g.field;

enum { MOVE_STATE_BYTES = 0 MOVE_WRITES(MOVE_BYTES) };
static unsigned char move_before[MOVE_STATE_BYTES];
static unsigned char move_after[MOVE_STATE_BYTES];

static void move_state(unsigned char *out)
{
    size_t at = 0;
    MOVE_WRITES(MOVE_COPY)
}

/*
 * 1 when a painter of the live page reads the pointer position at (x, y):
 * the KERNEL probe and the OVERLAY hit-test line print it wherever it is,
 * and so does a page that paints its own cursor (the TARGET crosshair while
 * targeting is armed); the WINDOW desktop's cursor, the BACKDROPS glow and
 * the CHARTS crosshair and flame highlight follow it inside their exhibit
 * cells, so any exhibit rect counts.
 */
static int pointer_paints_at(int x, int y)
{
    const char *label = page_label_of(g.page);
    const rmgui_layout_snapshot_t *snapshot;
    size_t i;

    if (strcmp(label, "KERNEL") == 0 || strcmp(label, "OVERLAY") == 0 ||
        rmgui_showcase_cursor_hidden())
        return 1;
    if (!backdrops_scenes_live() && strcmp(label, "CHARTS") != 0 &&
        !desktop_is_taskbar() &&
        !(page_is_class(g.page) && page_class(g.page) == RMGUI_STYLE_CLASS_WINDOW))
        return 0;
    snapshot = rmgui_layout_snapshot(&g.kernel);
    if (snapshot == NULL)
        return 1;
    for (i = 0; i < snapshot->node_count; ++i) {
        if (g.roles[i].role == ROLE_EXHIBIT && rect_contains(snapshot->nodes[i].rect, x, y))
            return 1;
    }
    return 0;
}

/* 1 when a move delivered to `target` writes only state MOVE_WRITES holds. */
static int target_is_plain(target_t target)
{
    switch (target) {
    case TARGET_NONE:
    case TARGET_HOST:
    case TARGET_PAGE_STRIP:
    case TARGET_BANK_STRIP:
    case TARGET_LIVE:
    case TARGET_PANEL_STRIP:
    case TARGET_DENSITY:
    case TARGET_LIST:
        return 1;
    default:
        return 0;
    }
}

/*
 * A move is quiet when nothing it can write changed and no painter reads
 * the pointer at either end: no press, pan or Settings window is involved
 * (their state lives outside g), the pointer stays on the target it was on,
 * and every MOVE_WRITES field is byte-identical. The input line's trail may
 * have been restarted for this frame with the same content; a quiet move
 * puts its frame mark back, so the trail of the next event is the one it
 * would get after a painted frame.
 */
int rmgui_showcase_pointer_move_repaints(int x, int y)
{
    int from_x = g.pointer_x;
    int from_y = g.pointer_y;
    unsigned trail_frame = g.input.trail_frame;
    unsigned moved_frame;

    if (!g.ready || g.pointer_down || g.press_target != TARGET_NONE || pan.held ||
        settings_is_shown() || !target_is_plain(g.hover_target) ||
        pointer_paints_at(from_x, from_y) || pointer_paints_at(x, y)) {
        rmgui_showcase_pointer_move(x, y);
        return 1;
    }
    move_state(move_before);
    rmgui_showcase_pointer_move(x, y);
    moved_frame = g.input.trail_frame;
    g.input.trail_frame = trail_frame;
    move_state(move_after);
    if (memcmp(move_before, move_after, sizeof move_before) == 0)
        return 0;
    g.input.trail_frame = moved_frame;
    return 1;
}

/* A press or release the Settings window's chrome took: no page element
 * holds the press. */
static void end_page_press(int down)
{
    g.pointer_down = down;
    g.press_node = -1;
    g.press_target = TARGET_NONE;
    g.press_exhibit = 0;
}

static void pointer_button(int x, int y, int down)
{
    rmgui_input_t in;
    rmgui_input_result_t r;
    int hit;
    target_t target;
    uint64_t cell_id;

    if (!g.ready)
        return;
    if (!down && g.press_node >= 0 &&
        g.roles[g.press_node].role == ROLE_VAR_TRACK) {
        /* The drag installed every value the pointer passed through, so the
         * release only ends it — re-writing the same value here would count a
         * second edit for one gesture. A track takes no focus. */
        end_page_press(0);
        click_focus(-1);
        rmgui_showcase_pointer_move(x, y);
        return;
    }
    rmgui_showcase_pointer_move(x, y);
    in = pointer_event(down ? RMGUI_INPUT_KIND_POINTER_PRESS
                            : RMGUI_INPUT_KIND_POINTER_RELEASE,
                       x, y);
    /* A page element holding the press owns its release wherever it lands:
     * the window owns only presses that began on its chrome, whose controls
     * take no focus. */
    if ((down || g.press_target == TARGET_NONE) && settings_pointer(&in)) {
        end_page_press(down);
        if (!down)
            click_focus(-1);
        return;
    }
    hit = g.hover_node;
    target = g.hover_target;
    cell_id = g.hover_exhibit;
    if (down) {
        /* An open popup sees every press first: one outside it closes it and
         * is then routed on to what is under the pointer. */
        if (popup_target() != TARGET_NONE && target != popup_target())
            (void)deliver(popup_target(), 0, &in);
        g.press_node = hit;
        g.press_target = target;
        g.press_exhibit = cell_id;
        g.pointer_down = 1;
        if (target == TARGET_HOST)
            drag_track(hit, x);
        else if (deliver(target, cell_id, &in).kind == RMGUI_INPUT_RESULT_REFUSED)
            anim_refuse(hit);
        /* A DISABLED live element holds no press: the release that follows
         * is a click on nothing, which neither focuses nor activates it. */
        if (target == TARGET_LIVE && g.live_disabled)
            end_page_press(1);
        return;
    }
    g.pointer_down = 0;
    memset(&r, 0, sizeof r);
    if (hit >= 0 && hit == g.press_node) {
        /*
         * Focus follows the completed click, not the press: pressing a
         * control is a gesture that can still be abandoned, and the state
         * label must report HOVER+PRESSED while it is in flight rather than
         * claiming the focus too early.
         */
        click_focus(hit);
        if (g.press_target == TARGET_HOST)
            activate_host(hit);
    } else {
        click_focus(-1);
    }
    if (g.press_target != TARGET_HOST)
        r = deliver(g.press_target, g.press_exhibit, &in);
    if (hit >= 0 && hit == g.press_node && is_live_node(hit) &&
        !(live_class() == RMGUI_STYLE_CLASS_WINDOW &&
          r.kind == RMGUI_INPUT_RESULT_ACTION))
        toggle_live_selected();
    g.press_node = -1;
    g.press_target = TARGET_NONE;
    g.press_exhibit = 0;
}

static void pointer_leave(void)
{
    rmgui_input_t in = plain_event(RMGUI_INPUT_KIND_POINTER_LEAVE);
    uint64_t hovered = g.hover_exhibit;
    uint64_t pressed = g.press_exhibit;
    target_t target;

    if (!g.ready)
        return;
    (void)settings_pointer(&in);
    g.pointer_inside = 0;
    pan.held = 0;
    if (docking_pointer_capture() && g.press_exhibit != 0) {
        /* A page element holding a press keeps it: the platform host's own
         * pointer capture keeps the moves and the release coming, and the
         * DOCKING canvas's drag ends there (or by Escape, or on page
         * leave), never by the pointer leaving the window. Only the hover
         * is forgotten. */
        g.hover_node = -1;
        g.hover_target = TARGET_NONE;
        g.hover_exhibit = 0;
        for (target = TARGET_LIVE; target < TARGET_EXHIBIT; ++target)
            (void)deliver(target, 0, &in);
        if (hovered != 0 && hovered != pressed)
            (void)deliver(TARGET_EXHIBIT, hovered, &in);
        return;
    }
    g.pointer_down = 0;
    g.hover_node = -1;
    g.press_node = -1;
    g.hover_target = g.press_target = TARGET_NONE;
    g.hover_exhibit = g.press_exhibit = 0;
    for (target = TARGET_LIVE; target < TARGET_EXHIBIT; ++target)
        (void)deliver(target, 0, &in);
    if (hovered != 0)
        (void)deliver(TARGET_EXHIBIT, hovered, &in);
    if (pressed != 0 && pressed != hovered)
        (void)deliver(TARGET_EXHIBIT, pressed, &in);
}

/*
 * A rebuilt tree has new indices. The elements hear whether they still hold
 * the focus (build_page re-found it by id), and pointer ownership is
 * recovered from the retained pointer position rather than dropped: opening
 * a popup must not make the element under the cursor forget it is hovered
 * (or pressed). Only a press a page element holds is recovered: one the
 * Settings window's chrome holds stays the window's wherever the pointer
 * is. Neither is input, so the input line records neither: after a click
 * opens the dropdown it still reports the click's OPEN.
 */
void input_rebuilt(void)
{
    replaying = 1;
    if (selector_focus_id != 0) {
        size_t index;
        if (rmgui_layout_find(&g.kernel, selector_focus_id, &index) == 0)
            (void)SHOW(rmgui_focus_set)(&g.kernel, index);
        selector_focus_id = 0;
    }
    sync_focus();
    g.hover_node = g.pointer_inside
                       ? interactive_at(g.pointer_x, g.pointer_y) : -1;
    g.press_node = g.pointer_down && g.press_target != TARGET_NONE
                       ? g.hover_node : -1;
    if (!g.pointer_down && g.pointer_inside)
        route_move(g.pointer_x, g.pointer_y, 0);
    replaying = 0;
}

void rmgui_showcase_wheel(int x, int y, int notches_x, int notches_y)
{
    rmgui_input_t in;
    int hit;
    target_t target;

    if (!g.ready)
        return;
    damage_full();
    memset(&in, 0, sizeof in);
    in.kind = RMGUI_INPUT_KIND_WHEEL;
    in.u.wheel.x = x;
    in.u.wheel.y = y;
    in.u.wheel.notches_x = notches_x;
    in.u.wheel.notches_y = notches_y;
    if (settings_pointer(&in))
        return;
    hit = interactive_at(x, y);
    target = target_of(hit);
    /* An open popup sees the wheel first, wherever the pointer is. */
    if (popup_target() != TARGET_NONE && target != popup_target() &&
        deliver(popup_target(), 0, &in).consumed)
        return;
    (void)deliver(target, exhibit_of(hit), &in);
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

/* TAB and SHIFT+TAB move the focus through the published tree: the page, then
 * any overlay layer that takes focus, wrapping. */
static void traverse(unsigned mods)
{
    rmgui_focus_direction_t direction = (mods & RMGUI_INPUT_MOD_SHIFT) != 0
                                            ? RMGUI_FOCUS_DIRECTION_PREVIOUS
                                            : RMGUI_FOCUS_DIRECTION_NEXT;
    size_t target = 0;
    if (settings_prepare_traversal() != 0)
        return;
    if (SHOW(rmgui_focus_traverse)(&g.kernel, g.root, direction, &target) != 0)
        return;
    g.input.traversed = 1;
    g.input.direction = direction;
    sync_focus();
}

static void key_press(int key, unsigned mods)
{
    static const rmgui_input_key_t KEYS[RMGUI_SHOWCASE_KEY_COUNT] = {
        RMGUI_INPUT_KEY_TAB,       RMGUI_INPUT_KEY_TAB,
        RMGUI_INPUT_KEY_LEFT,      RMGUI_INPUT_KEY_RIGHT,
        RMGUI_INPUT_KEY_HOME,      RMGUI_INPUT_KEY_END,
        RMGUI_INPUT_KEY_SPACE,     RMGUI_INPUT_KEY_ENTER,
        RMGUI_INPUT_KEY_BACKSPACE, RMGUI_INPUT_KEY_DELETE,
        RMGUI_INPUT_KEY_ESCAPE,    RMGUI_INPUT_KEY_UP,
        RMGUI_INPUT_KEY_DOWN,      RMGUI_INPUT_KEY_PAGE_UP,
        RMGUI_INPUT_KEY_PAGE_DOWN};
    rmgui_input_t in;
    rmgui_input_result_t r;
    int focus;

    if (!g.ready || key < 0 || key >= RMGUI_SHOWCASE_KEY_COUNT)
        return;
    mods &= RMGUI_INPUT_MOD_SHIFT | RMGUI_INPUT_MOD_CTRL;
    if (key == RMGUI_SHOWCASE_KEY_SHIFT_TAB)
        mods |= RMGUI_INPUT_MOD_SHIFT;
    in = key_event(KEYS[key], mods);
    /* A dock grab owns Escape even before the press becomes a completed
     * click (the canvas only takes focus on release). */
    if (in.u.key.key == RMGUI_INPUT_KEY_ESCAPE &&
        docking_pointer_capture() && g.press_target == TARGET_EXHIBIT) {
        (void)deliver(g.press_target, g.press_exhibit, &in);
        return;
    }
    /* An open popup sees every key first. */
    if (popup_target() != TARGET_NONE && g.focus_target != popup_target() &&
        deliver(popup_target(), 0, &in).consumed)
        return;
    r = deliver(g.focus_target, g.focus_exhibit, &in);
    focus = focused_node();
    /* SPACE and ENTER on the live element are its activation, which toggles
     * the demonstration bit whatever the element made of the key; the field
     * types the space and submits instead. */
    if ((in.u.key.key == RMGUI_INPUT_KEY_SPACE ||
         in.u.key.key == RMGUI_INPUT_KEY_ENTER) &&
        is_live_node(focus) && live_class() != RMGUI_STYLE_CLASS_TEXT_FIELD) {
        toggle_live_selected();
        return;
    }
    if (r.consumed)
        return;
    switch (in.u.key.key) {
    case RMGUI_INPUT_KEY_TAB:
        traverse(mods);
        break;
    case RMGUI_INPUT_KEY_LEFT:
    case RMGUI_INPUT_KEY_RIGHT:
    case RMGUI_INPUT_KEY_HOME:
    case RMGUI_INPUT_KEY_END:
        /* Motion the focused element did not use is the page strip's. */
        if (g.focus_target != TARGET_PAGE_STRIP)
            (void)deliver(TARGET_PAGE_STRIP, 0, &in);
        break;
    case RMGUI_INPUT_KEY_SPACE:
    case RMGUI_INPUT_KEY_ENTER:
        activate_host(focus);
        break;
    default:
        break;
    }
}

static void text_input(const char *utf8)
{
    rmgui_input_t in;

    if (!g.ready || utf8 == NULL || utf8[0] == '\0')
        return;
    if (g.focus_target != TARGET_VALUE && g.focus_target != TARGET_EXHIBIT &&
        !(g.focus_target == TARGET_LIVE &&
          live_class() == RMGUI_STYLE_CLASS_TEXT_FIELD))
        return;
    memset(&in, 0, sizeof in);
    in.kind = RMGUI_INPUT_KIND_TEXT;
    in.u.text.utf8 = utf8;
    in.u.text.length = strlen(utf8);
    (void)deliver(g.focus_target, g.focus_exhibit, &in);
}

int rmgui_showcase_paste_text(const char *text, size_t length)
{
    if (!g.ready || text == NULL)
        return -1;
    if (g.focus_target == TARGET_VALUE || g.focus_target == TARGET_EXHIBIT ||
        (g.focus_target == TARGET_LIVE &&
         live_class() == RMGUI_STYLE_CLASS_TEXT_FIELD)) {
        if (!style_text_decodes(text, length)) {
            rmgui_showcase_text(text);
            return 0;
        }
    }
    damage_full();
    return rmgui_showcase_install_text(text, length);
}

/* The public input entry points: each event, then the damage it asks for. */
void rmgui_showcase_pointer_move(int x, int y)
{
    int narrow;

    if (!g.ready)
        return;
    narrow = input_narrow(g.pointer_x, g.pointer_y);
    pointer_move(x, y);
    input_damage(narrow);
}

void rmgui_showcase_pointer_button(int x, int y, int down)
{
    int narrow;

    if (!g.ready)
        return;
    narrow = input_narrow(g.pointer_x, g.pointer_y);
    pointer_button(x, y, down);
    input_damage(narrow);
}

void rmgui_showcase_pointer_leave(void)
{
    int narrow;

    if (!g.ready)
        return;
    narrow = input_narrow(g.pointer_x, g.pointer_y);
    pointer_leave();
    input_damage(narrow);
}

void rmgui_showcase_key(int key, unsigned mods)
{
    int narrow;

    if (!g.ready)
        return;
    narrow = input_narrow(g.pointer_x, g.pointer_y);
    key_press(key, mods);
    input_damage(narrow);
}

void rmgui_showcase_character(uint32_t codepoint, unsigned mods)
{
    rmgui_input_t in;
    rmgui_input_result_t result;
    int narrow;
    if (!g.ready || codepoint > 0x10ffffu ||
        (codepoint >= 0xd800u && codepoint <= 0xdfffu)) return;
    narrow = input_narrow(g.pointer_x, g.pointer_y);
    in = key_event(RMGUI_INPUT_KEY_CHAR, mods & (RMGUI_INPUT_MOD_SHIFT |
        RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_ALT | RMGUI_INPUT_MOD_META));
    in.u.key.codepoint = codepoint;
    result = deliver(g.focus_target, g.focus_exhibit, &in);
    if (!result.consumed && (in.u.key.mods & RMGUI_INPUT_MOD_ALT) &&
        !settings_is_open() && exhibits_take_input()) {
        for (size_t i = 0; i < g.kernel.node_count; ++i) {
            const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&g.kernel, i);
            if (!node || g.roles[i].role != ROLE_EXHIBIT ||
                (g.focus_target == TARGET_EXHIBIT && node->id == g.focus_exhibit)) continue;
            if (deliver(TARGET_EXHIBIT, node->id, &in).consumed) break;
        }
    }
    input_damage(narrow);
}

void rmgui_showcase_text(const char *utf8)
{
    int narrow;

    if (!g.ready)
        return;
    narrow = input_narrow(g.pointer_x, g.pointer_y);
    text_input(utf8);
    input_damage(narrow);
}
