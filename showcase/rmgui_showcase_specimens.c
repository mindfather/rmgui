/*
 * rmgui_showcase_specimens.c — specimen state sets and sample points, and the
 * geometry the receipts publish (bands, control rows, hotspots). Part of the
 * showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------- specimens */

/*
 * The live element's state SET: every flag is independent,
 * so SELECTED+FOCUSED is both, and the DISABLED toggle composes with whatever
 * else is true. This is the whole of the host's state decision.
 */
rmgui_style_states_t live_states(void)
{
    rmgui_style_states_t states = RMGUI_STYLE_STATE_NORMAL;
    int live_node;
    if (g.live_specimen < 0)
        return states;
    live_node = (int)g.specimen_nodes[g.live_specimen];
    if (g.hover_node == live_node) {
        states |= RMGUI_STYLE_STATE_HOVER;
        if (g.press_node == live_node)
            states |= RMGUI_STYLE_STATE_PRESSED;
    }
    if (focused_node() == live_node)
        states |= RMGUI_STYLE_STATE_FOCUSED;
    if (g.live_disabled)
        states |= RMGUI_STYLE_STATE_DISABLED;
    if (g.live_selected)
        states |= RMGUI_STYLE_STATE_SELECTED;
    return states;
}

static rmgui_style_states_t specimen_states(int slot)
{
    size_t node = g.specimen_nodes[slot];
    int hovered = g.hover_node == (int)node;
    int pressed = g.press_node == (int)node;
    int focused = focused_node() == (int)node;
    rmgui_style_states_t states = RMGUI_STYLE_STATE_NORMAL;

    switch (g.specimen_meta[slot].purpose) {
    case SPEC_LIVE:
        return live_states();
    case SPEC_OPTION:
        if (hovered)
            states |= RMGUI_STYLE_STATE_HOVER;
        if (pressed)
            states |= RMGUI_STYLE_STATE_PRESSED;
        if (g.specimen_meta[slot].index == g.dropdown_selected)
            states |= RMGUI_STYLE_STATE_SELECTED;
        return states;
    case SPEC_LIST_ROW:
        if (hovered)
            states |= RMGUI_STYLE_STATE_HOVER;
        if (focused)
            states |= RMGUI_STYLE_STATE_FOCUSED;
        if (g.specimen_meta[slot].index == g.list_selected)
            states |= RMGUI_STYLE_STATE_SELECTED;
        return states;
    case SPEC_RADIO:
        if (hovered)
            states |= RMGUI_STYLE_STATE_HOVER;
        if (pressed)
            states |= RMGUI_STYLE_STATE_PRESSED;
        if (focused)
            states |= RMGUI_STYLE_STATE_FOCUSED;
        if (g.specimen_meta[slot].index == g.live_density)
            states |= RMGUI_STYLE_STATE_SELECTED;
        return states;
    case SPEC_PANEL_TAB:
        if (hovered)
            states |= RMGUI_STYLE_STATE_HOVER;
        if (focused)
            states |= RMGUI_STYLE_STATE_FOCUSED;
        if ((size_t)g.specimen_meta[slot].index == g.panel_tabs.selected)
            states |= RMGUI_STYLE_STATE_SELECTED;
        return states;
    case SPEC_STATIC:
    case SPEC_KERNEL:
    default:
        return RMGUI_STYLE_STATE_NORMAL;
    }
}

/*
 * Where to sample the painted face and the painted STROKE of one specimen,
 * and what the installed declaration says must be at each point. Both are
 * derived from the resolved record exactly as tests/conformance/declared.c
 * derives its sample points, so a consumer of this receipt never hardcodes
 * a coordinate or a colour. The stroke point is what proves a state SET: the
 * face comes from `selected` while the edge comes from `focus`.
 */
static void specimen_sample(rmgui_specimen_t *spec, int slot,
                            const rmgui_style_resolved_t *rs,
                            const rmgui_style_snapshot_t *style)
{
    rmgui_rect_t r = spec->rect;
    rmgui_color_t bg = backdrop(style);

    /* Default: the face at the bottom-right inside corner, the stroke on the
     * left edge at mid height. Classes that paint differently override. */
    spec->sample_x = r.x + r.w - 2;
    spec->sample_y = r.y + r.h - 2;
    spec->sample_rgb = composite(bg, rs->face);
    spec->edge_x = r.x;
    spec->edge_y = r.y + r.h / 2;
    spec->edge_rgb = composite(composite_color(bg, rs->face), rs->border);

    if (spec->kernel_specimen) {
        rmgui_style_resolved_t box;
        const kernel_demo_t *demo =
            &KERNEL_DEMOS[g.specimen_meta[slot].index];
        if (demo->kind == RMGUI_LAYOUT_NODE_KIND_BUTTON)
            /* The max-width row is a real BUTTON painted by the button
             * painter, so the default face/stroke pair is already right. */
            return;
        /* Every other layout demonstration's frame is a FIELD box painted by
         * rmgui_paint_box, so its own border ring is the one pixel no arranged
         * child can reach — including the scroll row's clipped content and
         * the scrollbar the kernel places inside the viewport. */
        if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_FIELD,
                             RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX,
                             SHEET_SCALE, &box) != 0) {
            spec->sample_rgb = packed(bg);
            spec->edge_rgb = packed(bg);
            return;
        }
        spec->sample_x = r.x;
        spec->sample_y = r.y + r.h / 2;
        spec->sample_rgb = composite(composite_color(bg, box.face),
                                     box.border);
        spec->edge_x = r.x + r.w - 1;
        spec->edge_y = r.y + r.h / 2;
        spec->edge_rgb = spec->sample_rgb;
        return;
    }
    switch (spec->class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        /*
         * The button painter composites the disabled tint LAST, over face,
         * stroke and label alike (ui_widget.c's `fill` overlay), so the
         * expected colours carry the same overlay. Deriving it here rather
         * than pinning a literal is what keeps the comparison a test of the
         * declaration instead of a snapshot of it.
         */
        if ((spec->states & RMGUI_STYLE_STATE_DISABLED) != 0 && rs->fill.a != 0) {
            rmgui_color_t face = composite_color(bg, rs->face);
            rmgui_color_t edge = composite_color(face, rs->border);
            spec->sample_rgb = composite(face, rs->fill);
            spec->edge_rgb = composite(edge, rs->fill);
        }
        return;
    case RMGUI_STYLE_CLASS_DROPDOWN:
    case RMGUI_STYLE_CLASS_LIST_ROW:
        return;
    case RMGUI_STYLE_CLASS_FIELD:
        spec->sample_x = r.x + r.w - 1 - rs->border_w;
        spec->sample_y = r.y + r.h - 1 - rs->border_w;
        spec->sample_rgb = composite(bg, rs->face);
        spec->edge_x = r.x + rs->border_w - 1;
        spec->edge_y = r.y + r.h / 2;
        spec->edge_rgb = composite(bg, rs->border);
        return;
    case RMGUI_STYLE_CLASS_TAB: {
        int border = rs->border_w;
        spec->sample_x = r.x + r.w - border - 2;
        spec->sample_y = r.y + border;
        spec->sample_rgb = composite(bg, rs->face);
        /* The tab's own top edge, which the resolver strokes with `focus`
         * under FOCUSED. */
        spec->edge_x = r.x + r.w / 2;
        spec->edge_y = r.y;
        spec->edge_rgb = composite(bg, rs->border);
        return;
    }
    case RMGUI_STYLE_CLASS_SLIDER: {
        rmgui_rect_t top = top_half(r);
        int track_x = top.x + rs->thumb_w / 2;
        int track_w = top.w - rs->thumb_w;
        int track_y = top.y + (top.h - rs->track_h) / 2;
        spec->sample_x = track_x + track_w - 2;
        spec->sample_y = track_y + rs->track_h / 2;
        spec->sample_rgb = composite(bg, rs->face);
        /* The integer slider's thumb, whose colour the set moves: the thumb
         * travels, so its centre is derived from the value the same way the
         * painter derives it. */
        spec->edge_x = track_x +
                       (track_w > 0 ? (g.live_value * track_w) / SLIDER_MAX
                                    : 0);
        spec->edge_y = top.y + top.h / 2;
        spec->edge_rgb = composite(bg, rs->thumb);
        return;
    }
    case RMGUI_STYLE_CLASS_RADIO: {
        int size = rs->indicator_size;
        int radio = g.specimen_meta[slot].purpose == SPEC_RADIO;
        int x;
        int y;
        if (size > r.h - 4)
            size = r.h - 4;
        x = r.x + 2;
        y = r.y + (r.h - size) / 2;
        spec->sample_x = x + 1;
        spec->sample_y = y + 1;
        spec->sample_rgb = composite(bg, rs->face);
        /*
         * The indicator's own ring. A checkbox's is a rectangle, so its
         * top-left corner IS the stroke; a radio's is a disc, whose corner is
         * backdrop — its stroke is at the leftmost point of the circle. Two
         * painters, two sample points, same declaration.
         */
        spec->edge_x = x;
        spec->edge_y = radio ? y + size / 2 : y;
        spec->edge_rgb = composite(bg, rs->border);
        return;
    }
    case RMGUI_STYLE_CLASS_CONTEXT_MENU: {
        rmgui_rect_t copy = rmgui_context_menu_action_rect(
            r, rs, RMGUI_CONTEXT_MENU_ACTION_COPY);
        rmgui_color_t surface = composite_color(bg, rs->surface);
        spec->sample_x = copy.x + copy.w - 2;
        spec->sample_y = copy.y + copy.h / 2;
        spec->sample_rgb = composite(surface, rs->face);
        spec->edge_x = r.x;
        spec->edge_y = r.y + r.h / 2;
        spec->edge_rgb = composite(surface, rs->border);
        return;
    }
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
    default:
        if (!g.frame_chrome_valid) {
            spec->sample_rgb = packed(bg);
            spec->edge_rgb = packed(bg);
            return;
        }
        /* Row 1 of the title gradient is exactly `title_top` (rmgui_draw_vgrad
         * anchors its stops) and the frame's outer ring is opaque. Both
         * follow FOCUSED, which is how an active window reads as active. */
        spec->sample_x = g.frame_chrome.title.x + 2;
        spec->sample_y = g.frame_chrome.title.y + 1;
        spec->sample_rgb = packed(rs->title_top);
        spec->edge_x = g.frame_chrome.frame.x;
        spec->edge_y = g.frame_chrome.frame.y + g.frame_chrome.frame.h / 2;
        spec->edge_rgb = packed(rs->frame_outer);
        return;
    }
}

/* The one style -> chrome mapping, through the library's own helper: the page
 * declares a window and the kernel produces every rect of it. */
static int refresh_frame_chrome(const rmgui_style_resolved_t *rs, rmgui_rect_t cell)
{
    rmgui_window_frame_decl_t declaration;
    rmgui_window_frame_catalog_t catalog;

    g.frame_chrome_valid = 0;
    if (cell.w <= 16 || cell.h <= 16)
        return -1;
    memset(&declaration, 0, sizeof declaration);
    declaration.desktop = cell;
    /* The four metrics the host owns rather than the style: this page has no
     * taskbar, no clock and no cursor, so they are the minimum the chrome
     * contract accepts. */
    rmgui_window_frame_metrics(rs, 1, 0, 1, 1, &declaration.metrics);
    declaration.metrics.tray_count = 0;
    declaration.window_count = 1;
    declaration.taskbar_count = 0;
    declaration.windows[0].frame = inset(cell, 4);
    declaration.windows[0].title_label_w =
        rmgui_font_measure("Example window", rs->font_px);
    declaration.windows[0].chrome_kind = 0;
    if (rmgui_window_frame_catalog(&declaration, &catalog) != 0)
        return -1;
    g.frame_chrome = catalog.windows[0];
    g.frame_chrome_valid = 1;
    return 0;
}

void refresh_specimens(const rmgui_style_snapshot_t *style)
{
    int i;
    for (i = 0; i < g.specimen_count; ++i) {
        rmgui_specimen_t *spec = &g.specimens[i];
        const rmgui_layout_snapshot_node_t *node =
            rmgui_layout_snapshot_node(&g.kernel, g.specimen_nodes[i]);
        rmgui_style_resolved_t rs;

        if (node == NULL)
            continue;
        spec->rect = node->rect;
        spec->states = specimen_states(i);
        if (rmgui_style_resolve(style,
                             spec->kernel_specimen ? RMGUI_STYLE_CLASS_BUTTON
                                                   : spec->class_id,
                             spec->states, SHEET_FONT_PX, SHEET_SCALE,
                             &rs) != 0)
            continue;
        if (spec->style_specimen &&
            spec->class_id == RMGUI_STYLE_CLASS_WINDOW_FRAME)
            (void)refresh_frame_chrome(&rs, spec->rect);
        specimen_sample(spec, i, &rs, style);
    }
}

/* Where the inspector's rows, tracks and value entries ended up, from the
 * arranged snapshot: a driver clicks the coordinates the kernel published,
 * never coordinates this file guessed. */
void refresh_variable_geometry(void)
{
    int i;
    int channel;
    for (i = 0; i < g.variable_count; ++i) {
        rmgui_variable_t *var = &g.variables[i];
        const rmgui_layout_snapshot_node_t *node =
            rmgui_layout_snapshot_node(&g.kernel, g.variable_nodes[i]);
        const rmgui_layout_snapshot_node_t *label =
            rmgui_layout_snapshot_node(&g.kernel, g.variable_labels[i]);
        const rmgui_layout_snapshot_node_t *value =
            rmgui_layout_snapshot_node(&g.kernel, g.variable_values[i]);
        if (node != NULL)
            var->rect = node->rect;
        if (label != NULL) {
            var->label_rect = label->rect;
            var->truncated = label->text_truncated ? 1 : 0;
        }
        if (value != NULL)
            var->value_rect = value->rect;
        for (channel = 0; channel < var->track_count; ++channel) {
            const rmgui_layout_snapshot_node_t *track = rmgui_layout_snapshot_node(
                &g.kernel, g.variable_tracks[i][channel]);
            if (track != NULL)
                var->track[channel] = track->rect;
        }
    }
}

/* The three bands the layout receipt reports, and every text node the
 * truncation receipt reports, from the arranged snapshot. */
void refresh_bands(void)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t i;
    rmgui_rect_t zero;

    memset(&zero, 0, sizeof zero);
    g.sheet_rect = zero;
    g.inspector_rect = zero;
    g.status_rect = zero;
    g.text_node_count = 0;
    if (snapshot == NULL)
        return;
    for (i = 0; i < snapshot->node_count; ++i) {
        switch (g.roles[i].role) {
        case ROLE_SHEET:
            g.sheet_rect = snapshot->nodes[i].rect;
            break;
        case ROLE_INSPECTOR:
            g.inspector_rect = snapshot->nodes[i].rect;
            break;
        case ROLE_STATUS:
            g.status_rect = snapshot->nodes[i].rect;
            break;
        case ROLE_TEXT:
            if (g.text_node_count <
                (int)(sizeof g.text_nodes / sizeof g.text_nodes[0]))
                g.text_nodes[g.text_node_count++] = i;
            break;
        default:
            break;
        }
    }
}

/*
 * The interaction surface, published the same way the specimens are: from the
 * arranged snapshot, so a driver's click lands where the kernel put the node.
 *
 * Every interactive node is published or the frame is refused: a driver that
 * reads WHERE to click out of this receipt cannot tell a truncated list from
 * a page that has no such control, so silently dropping the tail would turn
 * "the control is unreachable" into "the gate clicked somewhere else".
 * Returns -1 with a diagnostic naming the overflow.
 */
static int push_hotspot(const char *kind, const char *label, int page,
                        rmgui_rect_t rect)
{
    if (g.hotspot_count >= RMGUI_SHOWCASE_MAX_HOTSPOTS) {
        char message[RMGUI_SHOWCASE_MESSAGE_CAP];
        (void)snprintf(message, sizeof message,
                       "page %s arranges more %s hotspots than "
                       "RMGUI_SHOWCASE_MAX_HOTSPOTS=%d holds",
                       page_label_of(g.page), kind,
                       (int)RMGUI_SHOWCASE_MAX_HOTSPOTS);
        note_diagnostic(message);
        return -1;
    }
    g.hotspots[g.hotspot_count].kind = kind;
    g.hotspots[g.hotspot_count].label = label;
    g.hotspots[g.hotspot_count].page = page;
    g.hotspots[g.hotspot_count].rect = rect;
    ++g.hotspot_count;
    return 0;
}

int collect_hotspots(void)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t i;

    g.hotspot_count = 0;
    if (snapshot == NULL)
        return 0;
    for (i = 0; i < snapshot->node_count; ++i) {
        const node_role_t *role = &g.roles[i];
        const char *kind = NULL;
        const char *label = NULL;
        int page = -1;
        switch (role->role) {
        case ROLE_PAGE_TAB:
            kind = "page-tab";
            page = role->page;
            label = page_label_of(role->page);
            break;
        case ROLE_TOGGLE:
            kind = "disabled-toggle";
            page = g.page;
            label = page_label_of(g.page);
            break;
        case ROLE_SPECIMEN: {
            int slot = role->specimen;
            if (slot < 0)
                continue;
            switch (g.specimen_meta[slot].purpose) {
            case SPEC_LIVE:
                kind = "live-specimen";
                break;
            case SPEC_OPTION:
                kind = "dropdown-option";
                break;
            case SPEC_LIST_ROW:
                kind = "list-row";
                break;
            case SPEC_RADIO:
                kind = "radio-option";
                break;
            case SPEC_PANEL_TAB:
                kind = "panel-tab";
                break;
            default:
                continue;
            }
            page = g.page;
            label = g.specimen_text[slot];
            break;
        }
        case ROLE_GROUP_TAB:
            /* `page` is the group this tab selects, so its label is the
             * group's, not the sheet page's. */
            kind = "group-tab";
            page = role->page;
            label = group_label_of(role->page);
            break;
        case ROLE_FIELD_STEP:
            kind = role->channel < 0 ? "field-page-prev" : "field-page-next";
            page = g.page;
            label = page_label_of(g.page);
            break;
        case ROLE_VAR_VALUE:
            /* The typed-value entry of one control row: the gate clicks it by
             * name and then types into it, which is the only way to prove the
             * parse path through the surface's own interaction. */
            kind = "var-value";
            page = g.page;
            label = g.variables[role->variable].field;
            break;
        case ROLE_RESET:
            kind = "reset";
            page = g.page;
            label = page_label_of(g.page);
            break;
        case ROLE_EXPORT:
            kind = "export";
            page = g.page;
            label = page_label_of(g.page);
            break;
        default:
            continue;
        }
        if (push_hotspot(kind, label != NULL ? label : page_label_of(page),
                         page, snapshot->nodes[i].rect) != 0)
            return -1;
    }
    /* The window's close face is inside the live cell, so it is a rect the
     * chrome catalog produced rather than a node of its own. */
    if (g.frame_chrome_valid && !page_is_kernel(g.page) &&
        page_class(g.page) == RMGUI_STYLE_CLASS_WINDOW_FRAME &&
        push_hotspot("window-close", "close", g.page,
                     g.frame_chrome.close_button) != 0)
        return -1;
    return 0;
}
