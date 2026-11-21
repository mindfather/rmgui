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
 * The live element's state SET: HOVER, PRESSED and FOCUSED are what the
 * element's own input function tracked, DISABLED is the host's toggle
 * written into the element, and SELECTED is the host's demonstration bit a
 * completed click toggles — except on the CHOICE page, whose checkbox owns
 * its selection. The live tab is a strip of one, which is always its own
 * selection, so its SELECTED is the host's bit too.
 */
rmgui_style_states_t live_states(void)
{
    rmgui_style_states_t selected =
        g.live_selected ? RMGUI_STYLE_STATE_SELECTED : 0u;
    if (g.live_specimen < 0)
        return RMGUI_STYLE_STATE_NORMAL;
    switch (g.specimens[g.live_specimen].class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        return g.button.states | selected;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        return g.dropdown.states | selected;
    case RMGUI_STYLE_CLASS_SLIDER:
        return g.slider.states | selected;
    case RMGUI_STYLE_CLASS_CHOICE:
        return SHOW(rmgui_choice_states)(&g.check, 0);
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        return g.field_entry.states | selected;
    case RMGUI_STYLE_CLASS_TAB:
        return (SHOW(rmgui_tab_states)(&g.live_tab, 0) &
                ~(rmgui_style_states_t)RMGUI_STYLE_STATE_SELECTED) |
               selected;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU:
        return SHOW(rmgui_context_menu_states)(&g.menu,
                                               RMGUI_CONTEXT_MENU_ACTION_COPY) |
               (g.menu.states & RMGUI_STYLE_STATE_FOCUSED) | selected;
    case RMGUI_STYLE_CLASS_WINDOW:
        if (g.skin != 0 && settings_is_open())
            return (g.frame.states & (rmgui_style_states_t)~RMGUI_STYLE_STATE_FOCUSED) |
                   selected | RMGUI_STYLE_STATE_INACTIVE;
        return g.frame.states | selected;
    case RMGUI_STYLE_CLASS_LIST_ROW:
    case RMGUI_STYLE_CLASS_COUNT:
    default:
        return selected;
    }
}

/* A part's state set, from the element the part belongs to. */
static rmgui_style_states_t specimen_states(int slot)
{
    size_t index = (size_t)g.specimen_meta[slot].index;

    switch (g.specimen_meta[slot].purpose) {
    case SPEC_LIVE:
        return live_states();
    case SPEC_OPTION:
        return SHOW(rmgui_dropdown_option_states)(&g.dropdown, index);
    case SPEC_LIST_ROW:
        return SHOW(rmgui_list_row_states)(&g.list.state, index);
    case SPEC_RADIO:
        return rmgui_choice_states(&g.density, index);
    case SPEC_PANEL_TAB:
        return rmgui_tab_states(&g.panel_tabs, index);
    case SPEC_STATIC:
    case SPEC_KERNEL:
    default:
        return RMGUI_STYLE_STATE_NORMAL;
    }
}

/* The Copy action of the live context menu: the part its state set is
 * applied to, and so where a driver points at the live element. */
rmgui_rect_t menu_live_rect(void)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t none = {0, 0, 0, 0};
    if (g.live_specimen < 0 ||
        resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return none;
    return rmgui_context_menu_action_rect(&g.menu, &rs, g.specimens[g.live_specimen].rect,
                                          RMGUI_CONTEXT_MENU_ACTION_COPY);
}

/* ----------------------------------------------------- the CHART specimen */

/*
 * The CHART class's specimen: a mini plot of five fixed samples over a
 * mini pair of ungrouped bars, both painted by the chart painters. The
 * published sample points come from the same geometry: a pixel of the
 * plot line's flat first segment (the 1 px stroke, rs->series[0]) and the
 * centre of the second bar's body (the face, rs->series[1]).
 */
#define SPEC_CHART_N 5
#define SPEC_CHART_BARS_MAX 12
static const int32_t SPEC_CHART_VALUES[SPEC_CHART_N] = {25, 25, 40, 20, 10};
static const int32_t SPEC_CHART_BARS[2] = {10, 4};
/* The fit of the five samples over their 1000 ms steps. */
static const rmgui_chart_view_t SPEC_CHART_VIEW = {10, 40, 0, 4000};

/* The mini plot's and the bars' rects inside the specimen's rect, from
 * the resolved chart padding: the plot takes the top three fifths of the
 * content, the bars the rest, one dpx(4) gap between. */
static void chart_specimen_rects(rmgui_rect_t r, const rmgui_style_resolved_t *rs,
                                 rmgui_rect_t *plot, rmgui_rect_t *bars)
{
    int px = rs->padding_x > 0 ? rs->padding_x : 0;
    int py = rs->padding_y > 0 ? rs->padding_y : 0;
    rmgui_rect_t cx = {r.x + px, r.y + py, r.w - 2 * px, r.h - 2 * py};
    int plot_h;

    if (cx.w < 0)
        cx.w = 0;
    if (cx.h < 0)
        cx.h = 0;
    plot_h = (cx.h - dpx(4)) * 3 / 5;
    if (plot_h < 0)
        plot_h = 0;
    plot->x = cx.x;
    plot->y = cx.y;
    plot->w = cx.w;
    plot->h = plot_h;
    bars->x = cx.x;
    bars->y = cx.y + plot_h + dpx(4);
    bars->w = cx.w;
    bars->h = cx.h - plot_h - dpx(4);
    if (bars->h < 0)
        bars->h = 0;
}

/* The sample points the specimen publishes (see the fixture comment). */
static void chart_specimen_points(rmgui_rect_t r, const rmgui_style_resolved_t *rs,
                                  int *stroke_x, int *stroke_y, int *face_x,
                                  int *face_y)
{
    rmgui_rect_t plot, bars, bp;
    int px = rs->padding_x > 0 ? rs->padding_x : 0;
    int py = rs->padding_y > 0 ? rs->padding_y : 0;
    int col_w, inset, max, bx0, bx1, h;

    chart_specimen_rects(r, rs, &plot, &bars);
    /* The line's first segment is flat (samples 0 and 1 share the value
     * 25): its row, a pixel inside the run. */
    *stroke_x = plot.x + plot.w / 8;
    *stroke_y = plot.y + (SPEC_CHART_VIEW.v1 - SPEC_CHART_VALUES[0]) * plot.h /
                          (SPEC_CHART_VIEW.v1 - SPEC_CHART_VIEW.v0);
    bp.x = bars.x + px;
    bp.y = bars.y + py;
    bp.w = bars.w - 2 * px;
    bp.h = bars.h - 2 * py;
    if (bp.w < 0)
        bp.w = 0;
    if (bp.h < 0)
        bp.h = 0;
    col_w = bp.w - bp.w / 2;
    inset = px / 2;
    max = (col_w - 1) / 2;
    if (inset > max)
        inset = max;
    if (inset < 0)
        inset = 0;
    bx0 = bp.x + bp.w / 2 + inset;
    bx1 = bp.x + bp.w - inset;
    h = (int)(4 * (int64_t)bp.h / SPEC_CHART_BARS_MAX);
    *face_x = bx0 + (bx1 > bx0 ? bx1 - bx0 : 0) / 2;
    *face_y = bp.y + bp.h - h + h / 2;
}

void chart_specimen_paint(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                          rmgui_rect_t r, rmgui_rect_t clip)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    rmgui_chart_series_t s;
    rmgui_chart_sample_t slots[SPEC_CHART_N];
    rmgui_rect_t plot, bars;
    size_t i;

    showcase_rmgui_paint_box_clipped(target, prepare, r, clip, rs);
    chart_specimen_rects(r, rs, &plot, &bars);
    SHOW(rmgui_chart_series_init)(&s, slots, SPEC_CHART_N);
    for (i = 0; i < SPEC_CHART_N; ++i)
        (void)rmgui_chart_series_push(&s, (uint32_t)(i * 1000),
                                      SPEC_CHART_VALUES[i]);
    ((void)SHOW(rmgui_chart_plot_samples), showcase_rmgui_chart_plot_samples)(target, prepare, plot, clip, &SPEC_CHART_VIEW, rs, &s, 0,
                                   RMGUI_CHART_PLOT_LINE);
    ((void)SHOW(rmgui_chart_bars_paint), showcase_rmgui_chart_bars_paint)(target, prepare, bars, clip, rs, SPEC_CHART_BARS, 1, 2,
                                 SPEC_CHART_BARS_MAX, 0);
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
    spec->sample_rgb = composite(bg, rs->background);
    spec->edge_x = r.x;
    spec->edge_y = r.y + r.h / 2;
    spec->edge_rgb = composite(rmgui_draw_blend(bg, rs->background), rs->border);

    if (spec->kernel_specimen) {
        rmgui_style_resolved_t box;
        const kernel_demo_t *demo =
            &KERNEL_DEMOS[g.specimen_meta[slot].index];
        if (demo->kind == RMGUI_LAYOUT_NODE_KIND_BUTTON)
            /* The max-width row is a real BUTTON painted by the button
             * painter, so the default face/stroke pair is already right. */
            return;
        /* Every other layout demonstration's frame is a TEXT_FIELD box
         * painted by rmgui_paint_box; its border ring is outside the
         * arranged child and the scrollbar inside the viewport. */
        if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL,
                    &box) != 0) {
            spec->sample_rgb = packed(bg);
            spec->edge_rgb = packed(bg);
            return;
        }
        spec->sample_x = r.x;
        spec->sample_y = r.y + r.h / 2;
        spec->sample_rgb = composite(rmgui_draw_blend(bg, box.background),
                                     box.border);
        spec->edge_x = r.x + r.w - 1;
        spec->edge_y = r.y + r.h / 2;
        spec->edge_rgb = spec->sample_rgb;
        return;
    }
    switch (spec->class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        /*
         * Under DISABLED the button painter composites the disabled overlay
         * over its face before the stroke, so the face sample carries it and
         * the stroke, painted over it, is the border over the tinted face.
         * Deriving it here rather than pinning a literal is what keeps the
         * comparison a test of the declaration instead of a snapshot of it.
         */
        if ((spec->states & RMGUI_STYLE_STATE_DISABLED) != 0) {
            rmgui_color_t face = rmgui_draw_blend(rmgui_draw_blend(bg, rs->background),
                                                  rs->overlay_disabled);
            spec->sample_rgb = packed(face);
            spec->edge_rgb = composite(face, rs->border);
        }
        return;
    case RMGUI_STYLE_CLASS_DROPDOWN:
    case RMGUI_STYLE_CLASS_LIST_ROW:
        return;
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        spec->sample_x = r.x + r.w - 1 - rs->border_width;
        spec->sample_y = r.y + r.h - 1 - rs->border_width;
        spec->sample_rgb = composite(bg, rs->background);
        spec->edge_x = r.x + rs->border_width - 1;
        spec->edge_y = r.y + r.h / 2;
        spec->edge_rgb = composite(bg, rs->border);
        return;
    case RMGUI_STYLE_CLASS_TAB: {
        int border = rs->border_width;
        spec->sample_x = r.x + r.w - border - 2;
        spec->sample_y = r.y + border;
        spec->sample_rgb = composite(bg, rs->background);
        /* The tab's own top edge, which the resolver strokes with `focus`
         * under FOCUSED. */
        spec->edge_x = r.x + r.w / 2;
        spec->edge_y = r.y;
        spec->edge_rgb = composite(bg, rs->border);
        return;
    }
    case RMGUI_STYLE_CLASS_SLIDER: {
        rmgui_rect_t top = top_half(r);
        rmgui_slider_t shown = slider_shown();
        int track_x = top.x + rs->thumb_width / 2;
        int track_w = top.w - rs->thumb_width;
        int track_y = top.y + (top.h - rs->track_height) / 2;
        spec->sample_x = track_x + track_w - 2;
        spec->sample_y = track_y + rs->track_height / 2;
        spec->sample_rgb = composite(bg, rs->background);
        /* The integer slider's thumb, whose colour the set moves: the thumb
         * travels, so its centre is derived from the painted value the same
         * way the painter derives it. */
        spec->edge_x = track_x + (track_w > 0 ? (int)((int64_t)shown.value * track_w /
                                                     shown.maximum)
                                              : 0);
        spec->edge_y = top.y + top.h / 2;
        spec->edge_rgb = composite(bg, rs->thumb);
        return;
    }
    case RMGUI_STYLE_CLASS_CHOICE: {
        int size = rs->indicator_size;
        int radio = g.specimen_meta[slot].purpose == SPEC_RADIO;
        int rim = dpx(1) > 0 ? dpx(1) : 1;
        int x;
        int y;
        if (size > r.h - dpx(4))
            size = r.h - dpx(4);
        x = r.x + dpx(2);
        y = r.y + (r.h - size) / 2;
        spec->sample_x = x + size / 2;
        spec->sample_y = y + rim + 1;
        spec->sample_rgb = composite(bg, rs->background);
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
            &g.menu, rs, r, RMGUI_CONTEXT_MENU_ACTION_COPY);
        rmgui_color_t surface = rmgui_draw_blend(bg, rs->background);
        spec->sample_x = copy.x + copy.w - 2;
        spec->sample_y = copy.y + copy.h / 2;
        spec->sample_rgb = composite(surface, rs->item_background);
        spec->edge_x = r.x;
        spec->edge_y = r.y + r.h / 2;
        spec->edge_rgb = composite(surface, rs->border);
        return;
    }
    case RMGUI_STYLE_CLASS_CHART: {
        int stroke_x, stroke_y, face_x, face_y;
        chart_specimen_points(r, rs, &stroke_x, &stroke_y, &face_x, &face_y);
        spec->sample_x = face_x;
        spec->sample_y = face_y;
        spec->sample_rgb = composite(bg, rs->series[1]);
        spec->edge_x = stroke_x;
        spec->edge_y = stroke_y;
        spec->edge_rgb = composite(rmgui_draw_blend(bg, rs->background),
                                   rs->series[0]);
        return;
    }
    case RMGUI_STYLE_CLASS_PROGRESS:
        spec->sample_x = r.x + rs->border_width + 1;
        spec->sample_y = r.y + r.h / 2;
        spec->sample_rgb = composite(bg, rs->background);
        spec->edge_rgb = rs->border_width > 0
                             ? composite(rmgui_draw_blend(bg, rs->background),
                                          rs->border) : spec->sample_rgb;
        return;
    case RMGUI_STYLE_CLASS_SCROLLBAR:
        scrollbar_specimen_sample(spec, rs);
        return;
    case RMGUI_STYLE_CLASS_WINDOW:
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
        spec->edge_rgb = packed(rs->border);
        return;
    }
}

/* The live window's chrome, through the library's own arrangement, taken
 * again only when its cell or the declaration changed. */
static void refresh_frame_chrome(const rmgui_style_resolved_t *rs,
                                 rmgui_rect_t cell)
{
    static const char title[] = "Example window";

    if (g.frame_chrome_valid && g.frame_generation == g.style_generation &&
        g.frame_skin == g.skin &&
        memcmp(&g.frame_cell, &cell, sizeof cell) == 0)
        return;
    g.frame_cell = cell;
    g.frame_generation = g.style_generation;
    g.frame_skin = g.skin;
    g.frame_chrome_valid =
        cell.w > dpx(16) && cell.h > dpx(16) &&
        showcase_window_arrange(rs, inset(cell, dpx(4)),
                                         rmgui_font_measure(&g.font, title,
                                                            sizeof title - 1u,
                                                            rs->font_px),
                                         RMGUI_WINDOW_FRAME_CLOSE |
                                             RMGUI_WINDOW_FRAME_MINIMIZE |
                                             RMGUI_WINDOW_FRAME_RESIZABLE, 0,
                                         &g.frame_chrome) == 0;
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
        if (resolve(spec->kernel_specimen ? RMGUI_STYLE_CLASS_BUTTON
                                          : spec->class_id,
                    spec->states, &rs) != 0)
            continue;
        if (spec->style_specimen &&
            spec->class_id == RMGUI_STYLE_CLASS_WINDOW)
            refresh_frame_chrome(&rs, spec->rect);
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
        if (label != NULL) {
            var->label_rect = label->rect;
            var->truncated = label->text_truncated ? 1 : 0;
        }
        if (node != NULL)
            var->controls_rect = node->rect;
        if (node != NULL && label != NULL)
            var->rect = (rmgui_rect_t){label->rect.x, node->rect.y,
                node->rect.x + node->rect.w - label->rect.x, node->rect.h};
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
 */
int push_hotspot(const char *kind, const char *label, int page,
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
        case ROLE_BANK_TAB:
            /* `page` is the bank this tab selects, like a group tab's. */
            kind = "bank-tab";
            page = role->page;
            label = bank_label((bank_t)role->page);
            break;
        case ROLE_STRIP_STEP:
            kind = role->channel < 0 ? "strip-prev" : "strip-next";
            page = g.page;
            label = page_label_of(g.page);
            break;
        case ROLE_SETTINGS_BUTTON:
            kind = "settings";
            page = g.page;
            label = page_label_of(g.page);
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
             * group's, not the sheet page's; INTERFACE, which holds no
             * schema group, has a name of its own. */
            kind = role->page == interface_group(g.page) ? "interface-tab"
                                                         : "group-tab";
            page = role->page;
            label = group_label_of(role->page);
            break;
        case ROLE_VAR_VALUE:
            /* The typed-value entry of one control row: the gate clicks it by
             * name and then types into it, which is the only way to prove the
             * parse path through the surface's own interaction. A row the
             * inspector's list has scrolled (partly) out of view is no
             * target: a click at its rect lands on something else. */
            if (!snapshot->nodes[i].visible || snapshot->nodes[i].clipped)
                continue;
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
        case ROLE_IMPORT:
            if (!snapshot->nodes[i].visible || snapshot->nodes[i].clipped)
                continue;
            kind = "import";
            page = g.page;
            label = "IMPORT KDL";
            break;
        case ROLE_REPORT:
            kind = "report";
            page = g.page;
            label = "COPY REPORT";
            break;
        default:
            continue;
        }
        {
            rmgui_rect_t rect = snapshot->nodes[i].rect;
            /* The context menu's live state set is its Copy action's, so
             * that is where a driver points at the live element. */
            if (role->role == ROLE_SPECIMEN &&
                g.specimen_meta[role->specimen].purpose == SPEC_LIVE &&
                g.specimens[role->specimen].class_id ==
                    RMGUI_STYLE_CLASS_CONTEXT_MENU)
                rect = menu_live_rect();
            if (push_hotspot(kind, label != NULL ? label : page_label_of(page),
                             page, rect) != 0)
                return -1;
        }
    }
    /* The page's own named targets, then the Settings window's. */
    if (PAGES[g.page].hooks->hotspots != NULL &&
        PAGES[g.page].hooks->hotspots() != 0)
        return -1;
    return settings_hotspots();
}
