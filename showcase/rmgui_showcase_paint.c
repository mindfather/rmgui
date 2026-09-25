/*
 * rmgui_showcase_paint.c — painting the arranged tree with the library's own
 * painters. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* Detents of the range-slider specimen, in its own value domain (the same two
 * tests/conformance uses, so the two sheets are comparable by eye). */
static const double DETENTS[] = {0.25, 0.75};

/* --------------------------------------------------------------- painting */

static rmgui_field_metrics_t entry_metrics(const rmgui_layout_snapshot_node_t *node,
                                            int font_px, int pad)
{
    rmgui_field_metrics_t metrics;
    int line_height = rmgui_font_line_height(font_px);
    int usable = node->rect.h - 2 * pad;
    int width = node->rect.w - 2 * pad;
    memset(&metrics, 0, sizeof metrics);
    metrics.font_px = font_px;
    metrics.line_height = line_height > 0 ? line_height : 1;
    metrics.content_w = width > 0 ? width : 0;
    metrics.min_lines = 1;
    metrics.max_lines = line_height > 0 && usable >= line_height
                            ? (unsigned)(usable / line_height) : 1u;
    if (metrics.max_lines == 0u)
        metrics.max_lines = 1u;
    metrics.measure = rmgui_font_measure_layout;
    metrics.prefix = rmgui_font_measure_prefix;
    return metrics;
}

static int caret_is_visible(void)
{
    return ((g.caret_frame - g.caret_epoch) / CARET_HALF_PERIOD) % 2u == 0u;
}

/* The ONE overflow pass for an editable field on this surface: the arranged
 * box's metrics plus the family's shared rule (rmgui_field_flow), which
 * flows the text at the full inner width and, when the rows outgrow the box,
 * reserves the RMGUI_SCROLL_BAR_WIDTH gutter its scrollbar occupies and flows
 * again. Narrowing can only add rows, so the decision is a pure function of
 * the text and cannot oscillate. Every consumer -- the painter below and the
 * ENTRY receipt -- comes through here, so none of them can report a wrap the
 * pixels did not have. */
int entry_pass(const rmgui_layout_snapshot_node_t *node,
               const rmgui_style_resolved_t *rs,
               const rmgui_field_t *entry, rmgui_rect_t *content,
               rmgui_field_metrics_t *metrics,
               rmgui_field_layout_t *flow)
{
    rmgui_paint_inset_t inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_FIELD, rs);

    *content = rmgui_paint_content_box(node->rect, inset);
    *metrics = entry_metrics(node, rs->font_px, inset.x);
    if (entry->text == NULL)
        return -1;
    return rmgui_field_flow(entry, NULL, 0, 0, metrics, flow);
}

/* The affordance's arrangement over that pass: the visible row box is the
 * text origin, the FULL inner width (the gutter the wrap reserved sits at its
 * right edge) and the rows the box shows. Empty unless the field overflows,
 * the only state that has a bar. */
int entry_bar(rmgui_rect_t content,
              const rmgui_field_metrics_t *metrics,
              const rmgui_field_layout_t *flow, rmgui_scroll_t *bar)
{
    return rmgui_field_scroll(
        (rmgui_rect_t){content.x, content.y, content.w,
                    (int)flow->visible * metrics->line_height},
        flow, metrics->line_height, bar);
}

/* One editable field, painted by the library from the entry authority's own
 * layout pass: the box, then the rows, the selection and the caret.
 *
 * The rows live in the field's own content box (its rect less the face's
 * inset) and are clipped to it, not merely to the band the node hangs in: a
 * field whose padding grew is a SMALLER content box inside the same element,
 * never a text origin outside it. */
static void paint_entry(const rmgui_layout_snapshot_node_t *node,
                        const rmgui_style_resolved_t *rs, rmgui_field_t *entry,
                        int focused)
{
    rmgui_rect_t content;
    rmgui_field_metrics_t metrics;
    rmgui_field_layout_t flow;
    rmgui_scroll_t bar;
    size_t start = 0;
    size_t end = 0;

    rmgui_paint_box(&g.fb, node->rect, rs);
    if (entry_pass(node, rs, entry, &content, &metrics, &flow) != 0)
        return;
    if (!rmgui_field_selection(entry, &start, &end))
        start = end = 0;
    rmgui_field_paint_text(&g.fb, content.x, content.y,
                         intersect(node->clip, content), entry->text,
                         &flow, metrics.line_height, rs->font_px, rs->text,
                         start, end, focused && caret_is_visible());
    /* A field whose rows outgrow its box also paints the affordance that says
     * so, in the gutter its own pass reserved: rows that scroll with nothing
     * on screen admitting the scroll exists would be a defect. The library's scrollbar
     * face takes no clip, so paint it only where the whole bar is inside this
     * node's: a partly clipped field loses the affordance instead of leaking
     * pixels past its box. */
    if (entry_bar(content, &metrics, &flow, &bar)) {
        rmgui_rect_t rect = {bar.bar_x, bar.bar_y, bar.bar_w, bar.bar_h};
        rmgui_rect_t visible = intersect(node->clip, rect);
        if (visible.w == rect.w && visible.h == rect.h)
            rmgui_scroll_paint(&g.fb, &bar);
    }
}

static const char *node_text(size_t index)
{
    const char *text = g.kernel.nodes[index].text;
    return text != NULL ? text : "";
}

static void paint_style_specimen(int slot, const rmgui_specimen_t *spec,
                                 const rmgui_style_resolved_t *rs,
                                 const rmgui_style_snapshot_t *style,
                                 const rmgui_layout_snapshot_node_t *node)
{
    rmgui_fb_t *fb = &g.fb;
    rmgui_rect_t r = spec->rect;
    const char *text = g.specimen_text[slot];
    spec_purpose_t purpose = g.specimen_meta[slot].purpose;

    switch (spec->class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        rmgui_button_paint(fb, r, node->clip, rs, text, rs->font_px, rs->pad_x,
                         rs->pad_y);
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        rmgui_dropdown_paint(fb, r, node->clip, rs,
                               DROPDOWN_LABELS[g.dropdown_selected], 1,
                               style->dropdown.chevron_w, rs->focus);
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        /* Both slider painters, because they are two painters: only the
         * integer one borders its thumb with `border`, only the range one
         * paints detent notches and a focus-coloured thumb border. */
        rmgui_slider_paint_int(fb, top_half(r), rs, g.live_value, SLIDER_MAX);
        rmgui_slider_paint(fb, bottom_half(r), rs,
                               (double)g.live_value / (double)SLIDER_MAX, 0.0,
                               1.0, DETENTS,
                               sizeof DETENTS / sizeof DETENTS[0]);
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        rmgui_choice_paint(fb, r, node->clip, rs, text, rs->font_px,
                         (r.h - rmgui_font_line_height(rs->font_px)) / 2,
                         purpose == SPEC_RADIO);
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        rmgui_list_row_paint(fb, r, node->clip, rs, text, rs->font_px);
        break;
    case RMGUI_STYLE_CLASS_FIELD:
        paint_entry(node, rs, &g.field_entry,
                    focused_node() == (int)g.specimen_nodes[slot]);
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU: {
        rmgui_style_resolved_t menu;
        rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT];
        int action;
        if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_CONTEXT_MENU,
                             RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX,
                             SHEET_SCALE, &menu) != 0)
            break;
        for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action)
            actions[action] = menu;
        actions[RMGUI_CONTEXT_MENU_ACTION_COPY] = *rs;
        if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_CONTEXT_MENU,
                             RMGUI_STYLE_STATE_DISABLED, SHEET_FONT_PX,
                             SHEET_SCALE,
                             &actions[RMGUI_CONTEXT_MENU_ACTION_PASTE]) != 0)
            break;
        rmgui_context_menu_paint(fb, r, node->clip, &menu, actions);
        break;
    }
    case RMGUI_STYLE_CLASS_TAB:
        rmgui_tab_paint(fb, r, node->clip, rs, text);
        break;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
    default:
        if (g.frame_chrome_valid)
            rmgui_window_frame_paint(fb, &g.frame_chrome, rs, "Example window",
                                   rs->font_px);
        break;
    }
}

static void paint_kernel_specimen(int slot, const rmgui_specimen_t *spec,
                                  const rmgui_style_snapshot_t *style,
                                  const rmgui_layout_snapshot_node_t *node)
{
    const kernel_demo_t *demo = &KERNEL_DEMOS[g.specimen_meta[slot].index];
    size_t cell = g.specimen_nodes[slot];
    rmgui_style_resolved_t box;
    rmgui_style_resolved_t rs;
    rmgui_rect_t content = inset(spec->rect, KERNEL_PAD);

    if (demo->kind == RMGUI_LAYOUT_NODE_KIND_BUTTON) {
        if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_BUTTON,
                             RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX,
                             SHEET_SCALE, &rs) == 0)
            rmgui_button_paint(&g.fb, spec->rect, node->clip, &rs,
                             node_text(cell), rs.font_px, DEMO_BUTTON_PAD_X,
                             DEMO_BUTTON_PAD_Y);
        return;
    }
    if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_FIELD, RMGUI_STYLE_STATE_NORMAL,
                         SHEET_FONT_PX, SHEET_SCALE, &box) != 0)
        return;
    rmgui_paint_box(&g.fb, spec->rect, &box);
    switch (demo->id) {
    case DEMO_PARAGRAPH:
        if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_LIST_ROW,
                             RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX,
                             SHEET_SCALE, &rs) == 0)
            rmgui_paint_paragraph(&g.fb, node, node_text(cell), rs.font_px,
                                rs.text);
        break;
    case DEMO_SELECTABLE:
        if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_LIST_ROW,
                             RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX,
                             SHEET_SCALE, &rs) == 0)
            rmgui_list_row_paint(&g.fb, content, node->clip, &rs,
                               node_text(cell), rs.font_px);
        break;
    case DEMO_IMAGE_CONTAIN:
    case DEMO_IMAGE_INTEGER: {
        /* The kernel fitted the rect; the host only moves pixels into it. A
         * partially clipped fit is skipped rather than blitted outside the
         * box the kernel gave it: fb_blit_* clip to the surface, not to a
         * node's clip rect. */
        rmgui_rect_t image = node->image_rect;
        if (image.w <= 0 || image.h <= 0 || !rect_inside(image, node->clip))
            break;
        if (demo->id == DEMO_IMAGE_INTEGER && node->image_scale > 0)
            rmgui_fb_blit_scaled(&g.fb, &g.pattern, image.x, image.y,
                           node->image_scale);
        else
            rmgui_fb_blit_stretch(&g.fb, &g.pattern, image.x, image.y, image.w,
                            image.h);
        break;
    }
    case DEMO_GRAPHIC:
        rmgui_paint_text(&g.fb, content, node->clip, content.x,
                               content.y, "runtime-typed: no library painter",
                               SHEET_FONT_PX, style->colors.text_dim);
        break;
    default:
        break;
    }
}

/*
 * The status band: which declaration is installed, how many edits produced
 * it, and the verdict of the last export. A failed round trip or a refused
 * install is filled with a loud host colour first — this band is the page's
 * own chrome, not a styled specimen, which is why it is the one rect painted
 * from a literal colour (the same licence rmgui_scroll_paint takes).
 */
static void paint_status(const rmgui_layout_snapshot_node_t *node,
                         const rmgui_style_snapshot_t *style)
{
    int line_h = rmgui_font_line_height(SHEET_FONT_PX);
    int loud = g.diagnostic[0] != '\0' ||
               (g.export_status[0] != '\0' && !g.export_ok);
    char first[RMGUI_SHOWCASE_LINE_CAP];
    char refused[RMGUI_SHOWCASE_LINE_CAP];

    if (loud)
        rmgui_draw_fill_rect(&g.fb, node->rect.x, node->rect.y, node->rect.w,
                       node->rect.h, 150, 36, 44, 255);
    (void)snprintf(first, sizeof first,
                   "style generation %llu — %d edit%s — sheet %dx%d; page "
                   "tabs and arrow keys change page, %s",
                   (unsigned long long)style->generation, g.edits,
                   g.edits == 1 ? "" : "s", g.fb.width, g.fb.height,
                   playground_active()
                       ? "the inspector edits the schema live"
                       : "this page has no template to edit");
    rmgui_paint_text(&g.fb, node->rect, node->clip, node->rect.x,
                           node->rect.y, first, SHEET_FONT_PX,
                           style->colors.text_dim);
    if (g.export_status[0] != '\0')
        rmgui_paint_text(&g.fb, node->rect, node->clip, node->rect.x,
                               node->rect.y + line_h, g.export_status,
                               SHEET_FONT_PX, style->colors.text);
    if (g.diagnostic[0] != '\0') {
        (void)snprintf(refused, sizeof refused, "refused: %s", g.diagnostic);
        rmgui_paint_text(&g.fb, node->rect, node->clip, node->rect.x,
                               node->rect.y + 2 * line_h, refused,
                               SHEET_FONT_PX, style->colors.text);
    }
}

/* The live element's current state SET, spelled by the library's own namer:
 * the label to the right of the element. */
static void paint_state_label(const rmgui_layout_snapshot_node_t *node,
                              const rmgui_style_snapshot_t *style)
{
    char name[8u * RMGUI_STYLE_STATE_FLAG_COUNT + 8u];
    (void)rmgui_style_states_name(live_states(), name, sizeof name);
    rmgui_paint_text(&g.fb, node->rect, node->clip, node->rect.x,
                           node->rect.y, name, SHEET_FONT_PX,
                           style->colors.text);
}

static void paint_emit_band(const rmgui_layout_snapshot_node_t *node,
                            const rmgui_style_snapshot_t *style)
{
    int line_h = rmgui_font_line_height(SHEET_FONT_PX);
    int i;
    char line[RMGUI_SHOWCASE_LINE_CAP];

    if (g.emission_count == 0) {
        rmgui_paint_text(&g.fb, node->rect, node->clip, node->rect.x,
                               node->rect.y,
                               "emitted values: none yet — drive the element "
                               "above and its events land here",
                               SHEET_FONT_PX, style->colors.text_dim);
        return;
    }
    for (i = 0; i < g.emission_count && i < EMIT_LINES; ++i) {
        /* Explicit precisions: the two fields are fixed-size buffers, and
         * saying so keeps the line's worst case provable at the call. */
        (void)snprintf(line, sizeof line, "%s %.23s %.95s",
                       i == 0 ? "->" : "  ", g.emissions[i].event,
                       g.emissions[i].value);
        rmgui_paint_text(&g.fb, node->rect, node->clip, node->rect.x,
                               node->rect.y + i * line_h, line,
                               SHEET_FONT_PX,
                               i == 0 ? style->colors.text
                                      : style->colors.text_dim);
    }
}

void paint(const rmgui_style_snapshot_t *style)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_color_t bg = backdrop(style);
    rmgui_rect_t page_strip;
    rmgui_rect_t page_selected;
    rmgui_rect_t tab_strip;
    rmgui_rect_t tab_selected;
    rmgui_rect_t group_strip;
    rmgui_rect_t group_selected;
    size_t i;

    memset(&page_strip, 0, sizeof page_strip);
    memset(&page_selected, 0, sizeof page_selected);
    memset(&tab_strip, 0, sizeof tab_strip);
    memset(&tab_selected, 0, sizeof tab_selected);
    memset(&group_strip, 0, sizeof group_strip);
    memset(&group_selected, 0, sizeof group_selected);

    rmgui_fb_clear(&g.fb, bg.r, bg.g, bg.b, bg.a);
    if (snapshot == NULL)
        return;
    for (i = 0; i < snapshot->paint_count; ++i) {
        size_t index = snapshot->paint_order[i];
        const node_role_t *role = &g.roles[index];
        const rmgui_layout_snapshot_node_t *node = &snapshot->nodes[index];
        rmgui_style_resolved_t rs;

        switch (role->role) {
        case ROLE_PAGE_STRIP:
            page_strip = node->rect;
            break;
        case ROLE_TAB_STRIP:
            tab_strip = node->rect;
            break;
        case ROLE_GROUP_STRIP:
            group_strip = node->rect;
            break;
        case ROLE_PAGE_TAB: {
            int selected = role->page == g.page;
            rmgui_style_states_t states =
                (rmgui_style_states_t)((selected ? RMGUI_STYLE_STATE_SELECTED : 0u) |
                (g.press_node == (int)index ? RMGUI_STYLE_STATE_PRESSED : 0u) |
                (g.hover_node == (int)index ? RMGUI_STYLE_STATE_HOVER : 0u) |
                (focused_node() == (int)index ? RMGUI_STYLE_STATE_FOCUSED : 0u));
            if (selected)
                page_selected = node->rect;
            if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_TAB, states,
                                 SHEET_FONT_PX, SHEET_SCALE, &rs) != 0)
                break;
            rmgui_tab_paint(&g.fb, node->rect, node->clip, &rs,
                          page_label_of(role->page));
            break;
        }
        case ROLE_SPECIMEN: {
            int slot = role->specimen;
            const rmgui_specimen_t *spec;
            if (slot < 0)
                break;
            spec = &g.specimens[slot];
            if (g.specimen_meta[slot].purpose == SPEC_PANEL_TAB &&
                (size_t)g.specimen_meta[slot].index == g.panel_tabs.selected)
                tab_selected = node->rect;
            if (spec->kernel_specimen) {
                paint_kernel_specimen(slot, spec, style, node);
                break;
            }
            if (rmgui_style_resolve(style, spec->class_id, spec->states,
                                 SHEET_FONT_PX, SHEET_SCALE, &rs) != 0)
                break;
            paint_style_specimen(slot, spec, &rs, style, node);
            break;
        }
        case ROLE_TOGGLE: {
            rmgui_style_states_t states =
                (rmgui_style_states_t)(
                (g.press_node == (int)index ? RMGUI_STYLE_STATE_PRESSED : 0u) |
                (g.live_disabled ? RMGUI_STYLE_STATE_SELECTED : 0u) |
                (g.hover_node == (int)index ? RMGUI_STYLE_STATE_HOVER : 0u) |
                (focused_node() == (int)index ? RMGUI_STYLE_STATE_FOCUSED : 0u));
            if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_BUTTON, states,
                                 SHEET_FONT_PX, SHEET_SCALE, &rs) != 0)
                break;
            rmgui_button_paint(&g.fb, node->rect, node->clip, &rs,
                             g.live_disabled ? "DISABLED: on"
                                             : "DISABLED: off",
                             rs.font_px, rs.pad_x, rs.pad_y);
            break;
        }
        case ROLE_STATE_LABEL:
            paint_state_label(node, style);
            break;
        case ROLE_EMIT:
            paint_emit_band(node, style);
            break;
        case ROLE_TEXT: {
            rmgui_color_t color =
                role->dim ? style->colors.text_dim : style->colors.text;
            const char *text = role->slot >= 0 && role->slot < g.text_count
                                   ? g.text[role->slot]
                                   : NULL;
            if (text == NULL)
                text = g.kernel.nodes[index].text;
            if (text == NULL)
                break;
            /* The kernel's own fit: the wrapped lines it measured, or the
             * measured prefix plus an ellipsis. This is the one place bounded
             * text becomes pixels. */
            rmgui_paint_paragraph(&g.fb, node, text, SHEET_FONT_PX, color);
            break;
        }
        case ROLE_PANEL:
            if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_FIELD,
                                 RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX,
                                 SHEET_SCALE, &rs) != 0)
                break;
            rmgui_paint_box(&g.fb, node->rect, &rs);
            {
                char line[RMGUI_SHOWCASE_LABEL_CAP];
                size_t selected = g.panel_tabs.selected < (size_t)PANEL_TABS
                                      ? g.panel_tabs.selected : 0;
                (void)snprintf(line, sizeof line, "panel of the \"%s\" tab",
                               PANEL_LABELS[selected]);
                rmgui_paint_text(&g.fb, node->rect, node->clip,
                                       node->rect.x + rs.pad_x + rs.border_w,
                                       node->rect.y + rs.pad_y + rs.border_w,
                                       line, rs.font_px, style->colors.text);
            }
            break;
        case ROLE_DEMO_BUTTON:
            if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_BUTTON,
                                 RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX,
                                 SHEET_SCALE, &rs) != 0)
                break;
            rmgui_button_paint(&g.fb, intersect(node->rect, node->clip),
                             node->clip, &rs, node_text(index), rs.font_px,
                             DEMO_CHILD_PAD_X, DEMO_CHILD_PAD_Y);
            break;
        case ROLE_DEMO_BOX:
            /* The library painters fill the rect they are given; clipping an
             * overflowing child to the viewport the kernel published is the
             * HOST's job, and the scroll row's content is exactly the case
             * that proves it (its declared height is three viewports).
             *
             * On THIS page the node is the authority for its own box: these
             * cells demonstrate layout, so their padding is declared per
             * demonstration rather than taken from a class template. The
             * face is handed the padding the kernel measured, so the label
             * cannot sit outside the content box of its own element. */
            if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_LIST_ROW,
                                 RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX,
                                 SHEET_SCALE, &rs) != 0)
                break;
            rs.pad_x = g.kernel.nodes[index].pad_l;
            rs.pad_y = g.kernel.nodes[index].pad_t;
            rmgui_list_row_paint(&g.fb, intersect(node->rect, node->clip),
                               node->clip, &rs, node_text(index), rs.font_px);
            break;
        case ROLE_SCROLLBAR: {
            const rmgui_specimen_t *spec =
                role->specimen >= 0 ? &g.specimens[role->specimen] : NULL;
            const rmgui_scroll_t *scroll =
                rmgui_layout_scroll_state(&g.kernel, (uint16_t)role->slot);
            if (spec != NULL)
                paint_kernel_specimen(role->specimen, spec, style, node);
            if (scroll != NULL)
                rmgui_scroll_paint(&g.fb, scroll);
            break;
        }
        case ROLE_GROUP_TAB: {
            int selected = role->page == g.group;
            rmgui_style_states_t states =
                (rmgui_style_states_t)((selected ? RMGUI_STYLE_STATE_SELECTED : 0u) |
                (g.press_node == (int)index ? RMGUI_STYLE_STATE_PRESSED : 0u) |
                (g.hover_node == (int)index ? RMGUI_STYLE_STATE_HOVER : 0u) |
                (focused_node() == (int)index ? RMGUI_STYLE_STATE_FOCUSED : 0u));
            if (selected)
                group_selected = node->rect;
            if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_TAB, states,
                                 SHEET_FONT_PX, SHEET_SCALE, &rs) != 0)
                break;
            rmgui_tab_paint(&g.fb, node->rect, node->clip, &rs,
                          group_label_of(role->page));
            break;
        }
        case ROLE_FIELD_STEP:
        case ROLE_VAR_STEP:
        case ROLE_VAR_CYCLE:
        case ROLE_RESET:
        case ROLE_EXPORT: {
            /* Every inspector action is a BUTTON specimen too: editing the
             * button template restyles the controls that edit it, which is
             * the most direct demonstration the page can give. */
            const char *text = "";
            rmgui_style_states_t states =
                (rmgui_style_states_t)(
                (g.press_node == (int)index ? RMGUI_STYLE_STATE_PRESSED : 0u) |
                (g.hover_node == (int)index ? RMGUI_STYLE_STATE_HOVER : 0u) |
                (focused_node() == (int)index ? RMGUI_STYLE_STATE_FOCUSED : 0u));
            if (role->role == ROLE_FIELD_STEP)
                text = role->channel < 0 ? "<" : ">";
            else if (role->role == ROLE_VAR_STEP)
                text = role->channel < 0 ? "-" : "+";
            else if (role->role == ROLE_VAR_CYCLE)
                text = text_style_name_of(g.variables[role->variable].value);
            else if (role->role == ROLE_RESET)
                text = "RESET";
            else
                text = "EXPORT KDL";
            if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_BUTTON, states,
                                 SHEET_FONT_PX, SHEET_SCALE, &rs) != 0)
                break;
            rmgui_button_paint(&g.fb, node->rect, node->clip, &rs, text,
                             rs.font_px, rs.pad_x, rs.pad_y);
            break;
        }
        case ROLE_VAR_TRACK: {
            const rmgui_variable_t *var = &g.variables[role->variable];
            int pressed = g.press_node == (int)index;
            double value = var->kind == RMGUI_VAR_COLOR
                               ? (double)var->rgba[role->channel]
                               : (double)var->value;
            double minimum = var->kind == RMGUI_VAR_COLOR
                                 ? 0.0 : (double)var->minimum;
            double maximum = var->kind == RMGUI_VAR_COLOR
                                 ? 255.0 : (double)var->maximum;
            /* The control is the library's own range slider, resolved from
             * the installed declaration: the SLIDER template styles the very
             * widgets that edit it. */
            if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_SLIDER,
                                 (rmgui_style_states_t)(
                                     (pressed ? RMGUI_STYLE_STATE_PRESSED : 0u) |
                                     (g.hover_node == (int)index
                                          ? RMGUI_STYLE_STATE_HOVER : 0u)),
                                 SHEET_FONT_PX, SHEET_SCALE, &rs) != 0)
                break;
            rmgui_slider_paint(&g.fb, node->rect, &rs, value, minimum,
                                   maximum, NULL, 0);
            break;
        }
        case ROLE_VAR_VALUE: {
            const rmgui_variable_t *var = &g.variables[role->variable];
            int editing = g.value_row == role->variable;
            char text[VALUE_TEXT_CAP];
            /*
             * At rest a label; focused, a real text field with a caret and a
             * selection, painted by the library over the entry authority's
             * layout. The hex spelling is what an operator types.
             */
            if (editing) {
                if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_FIELD,
                                     RMGUI_STYLE_STATE_FOCUSED, SHEET_FONT_PX,
                                     SHEET_SCALE, &rs) != 0)
                    break;
                paint_entry(node, &rs, &g.value_entry, 1);
                break;
            }
            format_variable_value(var, text, sizeof text);
            rmgui_paint_text(&g.fb, node->rect, node->clip,
                                   node->rect.x,
                                   node->rect.y +
                                       (node->rect.h -
                                        rmgui_font_line_height(SHEET_FONT_PX)) / 2,
                                   text, SHEET_FONT_PX, style->colors.text);
            break;
        }
        case ROLE_STATUS:
            paint_status(node, style);
            break;
        case ROLE_NONE:
        default:
            break;
        }
    }
    /*
     * The shelves last, on top of the tab faces: a row of tabs reads as tabs
     * because one rule runs along the strip's bottom edge and stops under the
     * selected tab, whose own bottom edge the tab painter omitted.
     */
    {
        rmgui_style_resolved_t rs;
        if (rmgui_style_resolve(style, RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL,
                             SHEET_FONT_PX, SHEET_SCALE, &rs) == 0) {
            if (page_strip.w > 0)
                rmgui_tab_paint_shelf(&g.fb, page_strip, page_strip, &rs,
                                    page_selected);
            if (tab_strip.w > 0)
                rmgui_tab_paint_shelf(&g.fb, tab_strip, tab_strip, &rs,
                                    tab_selected);
            if (group_strip.w > 0)
                rmgui_tab_paint_shelf(&g.fb, group_strip, group_strip, &rs,
                                    group_selected);
        }
    }
}

/*
 * The example graphic: a procedural test pattern, so the
 * page needs no image decoder and no asset to show the kernel's image fit —
 * colour bars with a one-pixel border, which makes both the fit and the
 * integer scale legible at a glance.
 */
void paint_pattern(void)
{
    static const unsigned char BARS[8][3] = {
        {192, 192, 192}, {192, 192, 32}, {32, 192, 192}, {32, 192, 32},
        {192, 32, 192},  {192, 32, 32},  {32, 32, 192},  {24, 24, 24}};
    int bars = (int)(sizeof BARS / sizeof BARS[0]);
    int i;

    rmgui_fb_clear(&g.pattern, 12, 14, 18, 255);
    for (i = 0; i < bars; ++i) {
        int x = i * IMAGE_W / bars;
        int w = (i + 1) * IMAGE_W / bars - x;
        rmgui_draw_fill_rect(&g.pattern, x, 0, w, IMAGE_H * 3 / 4, BARS[i][0],
                       BARS[i][1], BARS[i][2], 255);
    }
    /* A quarter-height ramp under the bars, and a border that makes a
     * non-integer resample visible. */
    for (i = 0; i < IMAGE_W; ++i) {
        unsigned char level = (unsigned char)(i * 255 / (IMAGE_W - 1));
        rmgui_draw_fill_rect(&g.pattern, i, IMAGE_H * 3 / 4, 1, IMAGE_H / 4, level,
                       level, level, 255);
    }
    rmgui_draw_rect(&g.pattern, 0, 0, IMAGE_W, IMAGE_H, 255, 255, 255, 255);
}
