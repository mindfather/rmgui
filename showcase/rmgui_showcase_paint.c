/*
 * rmgui_showcase_paint.c — painting the arranged tree with the library's own
 * painters. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* Detents of the lower slider specimen, in the slider's own value domain. */
static const int DETENTS[] = {SLIDER_MAX / 4, 3 * SLIDER_MAX / 4};

/* --------------------------------------------------------------- painting */

/* A field's text metrics: the record's size in the page's font, at least
 * one row. */
rmgui_field_metrics_t entry_metrics(const rmgui_style_resolved_t *rs)
{
    rmgui_field_metrics_t metrics;
    int line_height = rmgui_font_line_height(rs->font_px);
    memset(&metrics, 0, sizeof metrics);
    metrics.font = &g.font;
    metrics.font_px = rs->font_px;
    metrics.line_height = line_height > 0 ? line_height : 1;
    metrics.min_rows = 1;
    return metrics;
}

/*
 * Bring a field's retained layout up to the arranged node: its content box is
 * the node's rect less the field face's inset, so a field whose padding grew
 * is a SMALLER content box inside the same element, never a text origin
 * outside it. The layout re-wraps only what changed; the painter, the input
 * function and the ENTRY receipt all read this one record.
 */
int entry_layout(const rmgui_layout_snapshot_node_t *node,
                 const rmgui_style_resolved_t *rs, const rmgui_field_t *entry,
                 rmgui_field_layout_t *layout)
{
    rmgui_field_metrics_t metrics = entry_metrics(rs);
    rmgui_rect_t content = rmgui_paint_content_box(
        node->rect, rmgui_paint_face_inset(RMGUI_STYLE_CLASS_FIELD, rs));
    if (entry->text == NULL)
        return -1;
    return rmgui_field_layout(entry, &metrics, content, layout);
}

static int caret_is_visible(void)
{
    return ((g.caret_frame - g.caret_epoch) / CARET_HALF_PERIOD) % 2u == 0u;
}

/* One editable field, painted by the library over its retained layout: the
 * face, the rows, the selection, the caret and, when the rows outgrow the
 * box, the scrollbar in the gutter the layout reserved. */
static void paint_entry(const rmgui_layout_snapshot_node_t *node,
                        const rmgui_style_resolved_t *rs,
                        const rmgui_field_t *entry,
                        rmgui_field_layout_t *layout, int focused)
{
    if (entry_layout(node, rs, entry, layout) != 0) {
        rmgui_paint_box(&g.fb, node->rect, rs);
        return;
    }
    rmgui_field_paint(&g.fb, &g.font, rs, node->rect, node->clip, entry, layout,
                      focused && caret_is_visible() ? RMGUI_FIELD_CARET_SHOWN
                                                    : RMGUI_FIELD_CARET_HIDDEN);
}

/* The text node `index` borrows, or "". */
static const char *node_text(size_t index)
{
    rmgui_layout_node_t node;
    if (rmgui_layout_node_get(&g.kernel, index, &node) != 0 || node.text == NULL)
        return "";
    return node.text;
}

static void paint_style_specimen(int slot, const rmgui_specimen_t *spec,
                                 const rmgui_style_resolved_t *rs,
                                 const rmgui_layout_snapshot_node_t *node)
{
    rmgui_fb_t *fb = &g.fb;
    rmgui_rect_t r = spec->rect;
    const char *text = g.specimen_text[slot];
    spec_purpose_t purpose = g.specimen_meta[slot].purpose;

    switch (spec->class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        rmgui_button_paint(fb, &g.font, rs, r, node->clip, text);
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        rmgui_dropdown_paint(fb, &g.font, rs, r, node->clip,
                             DROPDOWN_LABELS[g.dropdown.selected]);
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        /* One slider painted twice over the same value: plain above, with
         * detent notches below. */
        rmgui_slider_paint(fb, rs, top_half(r), node->clip, &g.slider, NULL, 0);
        rmgui_slider_paint(fb, rs, bottom_half(r), node->clip, &g.slider,
                           DETENTS, sizeof DETENTS / sizeof DETENTS[0]);
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        rmgui_choice_paint(fb, &g.font, rs, r, node->clip,
                           purpose == SPEC_RADIO ? RMGUI_CHOICE_KIND_RADIO
                                                 : RMGUI_CHOICE_KIND_CHECK,
                           text);
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        rmgui_list_row_paint(fb, &g.font, rs, r, node->clip, text);
        break;
    case RMGUI_STYLE_CLASS_FIELD:
        paint_entry(node, rs, &g.field_entry, &g.field_layout,
                    (g.field_entry.states & RMGUI_STYLE_STATE_FOCUSED) != 0);
        break;
    case RMGUI_STYLE_CLASS_CONTEXT_MENU: {
        /* Each action in its own state set: Copy carries the live set, the
         * others what the menu element reports for them (Paste DISABLED). */
        rmgui_style_resolved_t menu;
        rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT];
        int action;
        if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_STATE_NORMAL,
                    &menu) != 0)
            break;
        for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action) {
            if (action == RMGUI_CONTEXT_MENU_ACTION_COPY)
                actions[action] = *rs;
            else if (resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU,
                             rmgui_context_menu_states(
                                 &g.menu, (rmgui_context_menu_action_t)action),
                             &actions[action]) != 0)
                actions[action] = menu;
        }
        rmgui_context_menu_paint(fb, &g.font, &menu, actions, r, node->clip);
        break;
    }
    case RMGUI_STYLE_CLASS_TAB:
        rmgui_tab_paint(fb, &g.font, rs, r, node->clip, text);
        break;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME:
    default:
        if (g.frame_chrome_valid)
            rmgui_window_frame_paint(fb, &g.font, rs, &g.frame_chrome, node->clip,
                                     "Example window");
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
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) == 0) {
            rs.pad_x = DEMO_BUTTON_PAD_X;
            rs.pad_y = DEMO_BUTTON_PAD_Y;
            rmgui_button_paint(&g.fb, &g.font, &rs, spec->rect, node->clip,
                               node_text(cell));
        }
        return;
    }
    if (resolve(RMGUI_STYLE_CLASS_FIELD, RMGUI_STYLE_STATE_NORMAL, &box) != 0)
        return;
    rmgui_paint_box(&g.fb, spec->rect, &box);
    switch (demo->id) {
    case DEMO_PARAGRAPH:
        if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &rs) == 0)
            rmgui_paint_paragraph(&g.fb, &g.font, node, node_text(cell), rs.font_px,
                                  rs.text);
        break;
    case DEMO_SELECTABLE:
        if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &rs) == 0)
            rmgui_list_row_paint(&g.fb, &g.font, &rs, content, node->clip,
                                 node_text(cell));
        break;
    case DEMO_IMAGE_CONTAIN:
    case DEMO_IMAGE_INTEGER: {
        /* The kernel fitted the rect; the host only moves pixels into it. A
         * partially clipped fit is skipped rather than blitted outside the
         * box the kernel gave it: rmgui_fb_blit_* clip to the surface, not to a
         * node's clip rect. */
        rmgui_rect_t image = node->image_rect;
        if (image.w <= 0 || image.h <= 0 || !rect_inside(image, node->clip))
            break;
        if (demo->id == DEMO_IMAGE_INTEGER && node->image_scale > 0)
            rmgui_fb_blit_scaled(&g.fb, &g.pattern, image.x, image.y,
                                 node->image_scale);
        else
            rmgui_fb_blit_stretch(&g.fb, &g.pattern, image);
        break;
    }
    case DEMO_GRAPHIC: {
        static const char note[] = "runtime-typed: no library painter";
        rmgui_paint_text(&g.fb, &g.font, content, node->clip, content.x,
                         content.y, note, sizeof note - 1u, SHEET_FONT_PX,
                         style->colors.text_dim);
        break;
    }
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
        rmgui_draw_fill_rect(&g.fb, node->rect, (rmgui_color_t){150, 36, 44, 255});
    (void)snprintf(first, sizeof first,
                   "style generation %llu — %d edit%s — sheet %dx%d; page "
                   "tabs and arrow keys change page, %s",
                   (unsigned long long)g.style_generation, g.edits,
                   g.edits == 1 ? "" : "s", g.fb.width, g.fb.height,
                   playground_active()
                       ? "the inspector edits the schema live"
                       : "this page has no template to edit");
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                           node->rect.y, first, strlen(first), SHEET_FONT_PX,
                           style->colors.text_dim);
    if (g.export_status[0] != '\0')
        rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                               node->rect.y + line_h, g.export_status, strlen(g.export_status),
                               SHEET_FONT_PX, style->colors.text);
    if (g.diagnostic[0] != '\0') {
        (void)snprintf(refused, sizeof refused, "refused: %s", g.diagnostic);
        rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                               node->rect.y + 2 * line_h, refused, strlen(refused),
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
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                           node->rect.y, name, strlen(name), SHEET_FONT_PX,
                           style->colors.text);
}

static void paint_emit_band(const rmgui_layout_snapshot_node_t *node,
                            const rmgui_style_snapshot_t *style)
{
    int line_h = rmgui_font_line_height(SHEET_FONT_PX);
    int i;
    char line[RMGUI_SHOWCASE_LINE_CAP];

    if (g.emission_count == 0) {
        static const char none[] =
            "emitted values: none yet — drive the element above and its "
            "events land here";
        rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                         node->rect.y, none, sizeof none - 1u, SHEET_FONT_PX,
                         style->colors.text_dim);
        return;
    }
    for (i = 0; i < g.emission_count && i < EMIT_LINES; ++i) {
        /* Explicit precisions: the two fields are fixed-size buffers, and
         * saying so keeps the line's worst case provable at the call. */
        (void)snprintf(line, sizeof line, "%s %.23s %.95s",
                       i == 0 ? "->" : "  ", g.emissions[i].event,
                       g.emissions[i].value);
        rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                               node->rect.y + i * line_h, line, strlen(line),
                               SHEET_FONT_PX,
                               i == 0 ? style->colors.text
                                      : style->colors.text_dim);
    }
}

/* A host control's state set: the host tracks its pointer and reads the
 * kernel's focus. */
static rmgui_style_states_t host_states(size_t index)
{
    return (rmgui_style_states_t)(
        (g.press_node == (int)index ? RMGUI_STYLE_STATE_PRESSED : 0u) |
        (g.hover_node == (int)index ? RMGUI_STYLE_STATE_HOVER : 0u) |
        (focused_node() == (int)index ? RMGUI_STYLE_STATE_FOCUSED : 0u));
}

void paint(const rmgui_style_snapshot_t *style)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_color_t bg = backdrop(style);
    rmgui_rect_t none = {0, 0, 0, 0};
    rmgui_rect_t page_strip = none;
    rmgui_rect_t page_selected = none;
    rmgui_rect_t tab_strip = none;
    rmgui_rect_t tab_selected = none;
    rmgui_rect_t group_strip = none;
    rmgui_rect_t group_selected = none;
    size_t i;

    rmgui_fb_clear(&g.fb, bg);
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
        case ROLE_PAGE_TAB:
            if (role->page == g.page)
                page_selected = node->rect;
            if (resolve(RMGUI_STYLE_CLASS_TAB,
                        rmgui_tab_states(&g.tabs, (size_t)role->page), &rs) != 0)
                break;
            rmgui_tab_paint(&g.fb, &g.font, &rs, node->rect, node->clip,
                            page_label_of(role->page));
            break;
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
            if (resolve(spec->class_id, spec->states, &rs) != 0)
                break;
            paint_style_specimen(slot, spec, &rs, node);
            break;
        }
        case ROLE_TOGGLE:
            if (resolve(RMGUI_STYLE_CLASS_BUTTON,
                        (rmgui_style_states_t)(host_states(index) |
                                               (g.live_disabled
                                                    ? RMGUI_STYLE_STATE_SELECTED
                                                    : 0u)),
                        &rs) != 0)
                break;
            rmgui_button_paint(&g.fb, &g.font, &rs, node->rect, node->clip,
                               g.live_disabled ? "DISABLED: on"
                                               : "DISABLED: off");
            break;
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
                                   : node_text(index);
            /* The kernel's own fit: the wrapped lines it measured, or the
             * measured prefix plus an ellipsis. This is the one place bounded
             * text becomes pixels. */
            rmgui_paint_paragraph(&g.fb, &g.font, node, text, SHEET_FONT_PX, color);
            break;
        }
        case ROLE_PANEL:
            if (resolve(RMGUI_STYLE_CLASS_FIELD, RMGUI_STYLE_STATE_NORMAL,
                        &rs) != 0)
                break;
            rmgui_paint_box(&g.fb, node->rect, &rs);
            {
                char line[RMGUI_SHOWCASE_LABEL_CAP];
                size_t selected = g.panel_tabs.selected < (size_t)PANEL_TABS
                                      ? g.panel_tabs.selected : 0;
                (void)snprintf(line, sizeof line, "panel of the \"%s\" tab",
                               PANEL_LABELS[selected]);
                rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip,
                                 node->rect.x + rs.pad_x + rs.border_w,
                                 node->rect.y + rs.pad_y + rs.border_w, line, strlen(line),
                                 rs.font_px, style->colors.text);
            }
            break;
        case ROLE_DEMO_BUTTON:
            if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL,
                        &rs) != 0)
                break;
            rs.pad_x = DEMO_CHILD_PAD_X;
            rs.pad_y = DEMO_CHILD_PAD_Y;
            rmgui_button_paint(&g.fb, &g.font, &rs, intersect(node->rect, node->clip),
                               node->clip, node_text(index));
            break;
        case ROLE_DEMO_BOX: {
            /* On THIS page the node is the authority for its own box: these
             * cells demonstrate layout, so their padding is declared per
             * demonstration rather than taken from a class template. The
             * face is handed the padding the kernel measured, so the label
             * cannot sit outside the content box of its own element. */
            rmgui_layout_node_t declared = node_declared(index);
            if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL,
                        &rs) != 0)
                break;
            rs.pad_x = declared.pad_l;
            rs.pad_y = declared.pad_t;
            rmgui_list_row_paint(&g.fb, &g.font, &rs, intersect(node->rect, node->clip),
                                 node->clip,
                                 declared.text != NULL ? declared.text : "");
            break;
        }
        case ROLE_SCROLLBAR: {
            const rmgui_specimen_t *spec =
                role->specimen >= 0 ? &g.specimens[role->specimen] : NULL;
            const rmgui_scroll_t *scroll =
                rmgui_layout_scroll_state(&g.kernel, (uint16_t)role->slot);
            if (spec != NULL)
                paint_kernel_specimen(role->specimen, spec, style, node);
            if (scroll != NULL)
                rmgui_scroll_paint(&g.fb, scroll, node->clip);
            break;
        }
        case ROLE_GROUP_TAB:
            if (role->page == g.group)
                group_selected = node->rect;
            if (resolve(RMGUI_STYLE_CLASS_TAB,
                        rmgui_tab_states(&g.group_tabs, (size_t)role->page),
                        &rs) != 0)
                break;
            rmgui_tab_paint(&g.fb, &g.font, &rs, node->rect, node->clip,
                            group_label_of(role->page));
            break;
        case ROLE_FIELD_STEP:
        case ROLE_VAR_STEP:
        case ROLE_VAR_CYCLE:
        case ROLE_RESET:
        case ROLE_EXPORT: {
            /* Every inspector action is a BUTTON specimen too: editing the
             * button template restyles the controls that edit it, which is
             * the most direct demonstration the page can give. */
            const char *text;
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
            if (resolve(RMGUI_STYLE_CLASS_BUTTON, host_states(index), &rs) != 0)
                break;
            rmgui_button_paint(&g.fb, &g.font, &rs, node->rect, node->clip, text);
            break;
        }
        case ROLE_VAR_TRACK: {
            /* The control is the library's slider over the field's range,
             * resolved from the installed declaration: the SLIDER template
             * styles the very widgets that edit it. */
            const rmgui_variable_t *var = &g.variables[role->variable];
            int color = var->kind == RMGUI_VAR_COLOR;
            rmgui_slider_t track;
            if (rmgui_slider_init(&track, color ? 0 : var->minimum,
                                  color ? 255 : var->maximum,
                                  color ? var->rgba[role->channel]
                                        : var->value) != 0)
                break;
            if (resolve(RMGUI_STYLE_CLASS_SLIDER,
                        (rmgui_style_states_t)(host_states(index) &
                                               ~(unsigned)RMGUI_STYLE_STATE_FOCUSED),
                        &rs) != 0)
                break;
            rmgui_slider_paint(&g.fb, &rs, node->rect, node->clip, &track,
                               NULL, 0);
            break;
        }
        case ROLE_VAR_VALUE: {
            const rmgui_variable_t *var = &g.variables[role->variable];
            char text[VALUE_TEXT_CAP];
            /*
             * At rest a label; focused, a real text field with a caret and a
             * selection, painted by the library over the entry's retained
             * layout. The hex spelling is what an operator types.
             */
            if (g.value_row == role->variable) {
                if (resolve(RMGUI_STYLE_CLASS_FIELD,
                            (rmgui_style_states_t)(g.value_entry.states |
                                                   RMGUI_STYLE_STATE_FOCUSED),
                            &rs) != 0)
                    break;
                paint_entry(node, &rs, &g.value_entry, &g.value_layout, 1);
                break;
            }
            format_variable_value(var, text, sizeof text);
            rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                             node->rect.y +
                                 (node->rect.h -
                                  rmgui_font_line_height(SHEET_FONT_PX)) / 2,
                             text, strlen(text), SHEET_FONT_PX, style->colors.text);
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
        if (resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &rs) == 0) {
            if (page_strip.w > 0)
                rmgui_tab_paint_shelf(&g.fb, &rs, page_strip, page_strip,
                                      page_selected);
            if (tab_strip.w > 0)
                rmgui_tab_paint_shelf(&g.fb, &rs, tab_strip, tab_strip,
                                      tab_selected);
            if (group_strip.w > 0)
                rmgui_tab_paint_shelf(&g.fb, &rs, group_strip, group_strip,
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
    static const rmgui_color_t BARS[8] = {
        {192, 192, 192, 255}, {192, 192, 32, 255}, {32, 192, 192, 255},
        {32, 192, 32, 255},   {192, 32, 192, 255}, {192, 32, 32, 255},
        {32, 32, 192, 255},   {24, 24, 24, 255}};
    int bars = (int)(sizeof BARS / sizeof BARS[0]);
    int i;

    rmgui_fb_clear(&g.pattern, (rmgui_color_t){12, 14, 18, 255});
    for (i = 0; i < bars; ++i) {
        int x = i * IMAGE_W / bars;
        int w = (i + 1) * IMAGE_W / bars - x;
        rmgui_draw_fill_rect(&g.pattern, (rmgui_rect_t){x, 0, w, IMAGE_H * 3 / 4},
                             BARS[i]);
    }
    /* A quarter-height ramp under the bars, and a border that makes a
     * non-integer resample visible. */
    for (i = 0; i < IMAGE_W; ++i) {
        uint8_t level = (uint8_t)(i * 255 / (IMAGE_W - 1));
        rmgui_draw_fill_rect(&g.pattern,
                             (rmgui_rect_t){i, IMAGE_H * 3 / 4, 1, IMAGE_H / 4},
                             (rmgui_color_t){level, level, level, 255});
    }
    rmgui_draw_rect(&g.pattern, (rmgui_rect_t){0, 0, IMAGE_W, IMAGE_H},
                    (rmgui_color_t){255, 255, 255, 255});
}
