/*
 * rmgui_showcase_paint.c — painting the arranged tree with the library's own
 * painters. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_skin_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* --------------------------------------------------------------- painting */

void showcase_skin_panel_edges(rmgui_target_t *target, int prepare,
                               const rmgui_style_resolved_t *rs,
                               const rmgui_layout_snapshot_node_t *node)
{
    rmgui_rect_t rect = node->rect, clip = node->clip;
    rmgui_rect_t edges[4] = {
        {rect.x, rect.y, rect.w, RMGUI_PAINT_STROKE_PX},
        {rect.x, rect.y + rect.h - RMGUI_PAINT_STROKE_PX, rect.w, RMGUI_PAINT_STROKE_PX},
        {rect.x, rect.y, RMGUI_PAINT_STROKE_PX, rect.h},
        {rect.x + rect.w - RMGUI_PAINT_STROKE_PX, rect.y, RMGUI_PAINT_STROKE_PX, rect.h}
    };
    size_t i;
    for (i = 0; i < sizeof edges / sizeof edges[0]; ++i)
        (void)showcase_rmgui_skin_paint(target, prepare, rs, RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE,
                               rs->states, rect, rmgui_rect_intersect(edges[i], clip),
                               rs->skin_origin_x, rs->skin_origin_y);
}

/* A field's text metrics in the page's font: the class page's live field
 * grows from FIELD_MIN_ROWS to FIELD_MAX_ROWS rows with its text, every other
 * entry is one fixed row. */
rmgui_field_metrics_t entry_metrics(const rmgui_style_resolved_t *rs, const rmgui_field_t *entry)
{
    rmgui_field_metrics_t metrics;
    int line_height = rmgui_font_line_height(rs->font_px);
    memset(&metrics, 0, sizeof metrics);
    metrics.font = &g.font;
    metrics.font_px = rs->font_px;
    metrics.line_height = line_height > 0 ? line_height : 1;
    metrics.min_rows = entry == &g.field_entry ? FIELD_MIN_ROWS : 1;
    metrics.max_rows = entry == &g.field_entry ? FIELD_MAX_ROWS : 0;
    metrics.scale_percent = g.scale_percent;
    metrics.style = showcase_scroll_style(&g.style);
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
    rmgui_field_metrics_t metrics = entry_metrics(rs, entry);
    rmgui_rect_t content = rmgui_paint_content_box(
        node->rect, rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, rs));
    if (entry->text == NULL)
        return -1;
    return rmgui_field_layout(entry, &metrics, content, layout);
}

int caret_is_visible(void)
{
    return ((g.clock_ms - g.caret_epoch_ms) / CARET_HALF_PERIOD_MS) % 2u == 0u;
}

unsigned caret_wake(void)
{
    int live_field = live_class() == RMGUI_STYLE_CLASS_TEXT_FIELD &&
                     (g.field_entry.states & RMGUI_STYLE_STATE_FOCUSED) != 0;
    if (!live_field && g.value_row < 0)
        return 0;
    return CARET_HALF_PERIOD_MS -
           (g.clock_ms - g.caret_epoch_ms) % CARET_HALF_PERIOD_MS;
}

void paint_entry(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                 const rmgui_style_resolved_t *rs, const rmgui_field_t *entry,
                 rmgui_field_layout_t *layout, int focused)
{
    if (entry_layout(node, rs, entry, layout) != 0) {
        showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, rs);
        return;
    }
    ((void)SHOW(rmgui_field_paint), showcase_rmgui_field_paint)(target, prepare, &g.font, rs, node->rect, node->clip, entry, layout,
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

static void paint_kernel_specimen(rmgui_target_t *target, int prepare, int slot, const rmgui_specimen_t *spec,
                                  const rmgui_style_snapshot_t *style,
                                  const rmgui_layout_snapshot_node_t *node)
{
    const kernel_demo_t *demo = &KERNEL_DEMOS[g.specimen_meta[slot].index];
    size_t cell = g.specimen_nodes[slot];
    rmgui_style_resolved_t box;
    rmgui_style_resolved_t rs;
    rmgui_rect_t content = inset(spec->rect, dpx(KERNEL_PAD));

    if (demo->kind == RMGUI_LAYOUT_NODE_KIND_BUTTON) {
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) == 0) {
            rs.padding_x = dpx(DEMO_BUTTON_PAD_X);
            rs.padding_y = dpx(DEMO_BUTTON_PAD_Y);
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, spec->rect, node->clip,
                               node_text(cell));
        }
        return;
    }
    if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL, &box) != 0)
        return;
    ((void)SHOW(rmgui_paint_skin_box), showcase_rmgui_paint_skin_box)(target, prepare, spec->rect, node->clip,
                                                                     RMGUI_SKIN_TARGET_TEXT_FIELD, &box);
    switch (demo->id) {
    case DEMO_PARAGRAPH:
        if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &rs) == 0)
            showcase_rmgui_paint_paragraph(target, prepare, &g.font, node, node_text(cell), rs.font_px,
                                  rs.text);
        break;
    case DEMO_SELECTABLE:
        if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &rs) == 0)
            showcase_rmgui_list_row_paint(target, prepare, &g.font, &rs, content, node->clip,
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
            showcase_rmgui_fb_blit_scaled(target, prepare, &g.pattern, image.x, image.y,
                                 node->image_scale);
        else
            showcase_rmgui_fb_blit_stretch(target, prepare, &g.pattern, image);
        break;
    }
    case DEMO_GRAPHIC: {
        static const char note[] = "runtime-typed: no library painter";
        showcase_rmgui_paint_text(target, prepare, &g.font, content, node->clip, content.x,
                         content.y, note, sizeof note - 1u, body_px(),
                         style->colors.text_muted);
        break;
    }
    default:
        break;
    }
}

/* ------------------------------------------------------ lines of names */

void shown_line_printf(shown_line_t *line, const char *fmt, ...)
{
    va_list args;
    int wrote;

    if (line->used >= sizeof line->text)
        return;
    va_start(args, fmt);
    wrote = vsnprintf(line->text + line->used, sizeof line->text - line->used,
                      fmt, args);
    va_end(args);
    if (wrote > 0)
        line->used += (size_t)wrote;
}

void shown_line_name(shown_line_t *line, const named_t *table, size_t count,
                     int value, size_t prefix)
{
    const char *name = name_of(table, count, value);
    size_t start = line->used;

    shown_line_printf(line, "%s", name_tail(name, prefix));
    if (name[0] == '?' || line->used >= sizeof line->text ||
        line->name_count >= SHOWN_LINE_NAMES)
        return;
    line->names[line->name_count].start = start;
    line->names[line->name_count].end = line->used;
    line->names[line->name_count].identifier = name;
    ++line->name_count;
}

void shown_line_paint(rmgui_target_t *target, int prepare, const shown_line_t *line, rmgui_rect_t r,
                      rmgui_rect_t clip, int x, int y, rmgui_color_t color)
{
    rmgui_rect_t visible = rmgui_rect_intersect(
        rmgui_rect_intersect(r, clip),
        (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
    size_t length = line->used < sizeof line->text ? line->used
                                                   : sizeof line->text - 1u;
    int i;

    showcase_rmgui_paint_text(target, prepare, &g.font, r, clip, x, y, line->text, length,
                     body_px(), color);
    if (y < visible.y || (int64_t)y + rmgui_font_line_height(body_px()) >
                             (int64_t)visible.y + visible.h)
        return;
    for (i = 0; i < line->name_count; ++i) {
        int64_t left = (int64_t)x + rmgui_font_measure(&g.font, line->text,
                                                       line->names[i].start,
                                                       body_px());
        int64_t right = (int64_t)x + rmgui_font_measure(&g.font, line->text,
                                                        line->names[i].end,
                                                        body_px());
        if (left >= visible.x && right > left &&
            right <= (int64_t)visible.x + visible.w)
            (void)exhibit(line->names[i].identifier);
    }
}

/*
 * The input line: which node holds the focus and the direction of the last
 * Tab traversal; the kinds of every event an element received in the last
 * frame that had input, in order (the key, notches and bytes are the last
 * event's of that kind); and what the last element reported. Every name is
 * read back through the name tables from the record that was delivered or
 * returned, so the painted line exhibits the input vocabulary as it is
 * exercised.
 */
static void format_input_line(shown_line_t *out)
{
    size_t focus = 0;
    size_t bit;
    int i;

    if (SHOW(rmgui_focus_node)(&g.kernel, &focus) == 0)
        shown_line_printf(out, "focus=node %zu", focus);
    else
        shown_line_printf(out, "focus=none");
    if (g.input.traversed) {
        shown_line_printf(out, " (last Tab ");
        shown_line_name(out, FOCUS_DIRECTION_NAMES,
                        NAMES_COUNT(FOCUS_DIRECTION_NAMES),
                        (int)g.input.direction,
                        sizeof "RMGUI_FOCUS_DIRECTION_" - 1u);
        shown_line_printf(out, ")");
    }
    if (!g.input.seen) {
        shown_line_printf(out,
                          " | input: none yet - point, click, wheel, type or Tab");
        return;
    }
    shown_line_printf(out, " | input:");
    for (i = 0; i < g.input.trail_count; ++i) {
        rmgui_input_kind_t kind = g.input.trail[i];
        shown_line_printf(out, "%s ", i > 0 ? " >" : "");
        shown_line_name(out, INPUT_KIND_NAMES, NAMES_COUNT(INPUT_KIND_NAMES),
                        (int)kind, sizeof "RMGUI_INPUT_KIND_" - 1u);
        if (kind == RMGUI_INPUT_KIND_KEY) {
            shown_line_printf(out, " ");
            shown_line_name(out, INPUT_KEY_NAMES, NAMES_COUNT(INPUT_KEY_NAMES),
                            (int)g.input.key, sizeof "RMGUI_INPUT_KEY_" - 1u);
            for (bit = 0; bit < NAMES_COUNT(INPUT_MOD_NAMES); ++bit) {
                if ((g.input.mods & (unsigned)INPUT_MOD_NAMES[bit].value) == 0)
                    continue;
                shown_line_printf(out, "+");
                shown_line_name(out, INPUT_MOD_NAMES,
                                NAMES_COUNT(INPUT_MOD_NAMES),
                                INPUT_MOD_NAMES[bit].value,
                                sizeof "RMGUI_INPUT_MOD_" - 1u);
            }
        } else if (kind == RMGUI_INPUT_KIND_WHEEL) {
            shown_line_printf(out, " notches=%d,%d",
                              g.input.notches_x, g.input.notches_y);
        } else if (kind == RMGUI_INPUT_KIND_TEXT) {
            shown_line_printf(out, " bytes=%zu", g.input.text_bytes);
        }
    }
    shown_line_printf(out, " -> %s: ",
                      g.input.element != NULL ? g.input.element : "-");
    if (g.input.reported)
        shown_line_name(out, INPUT_RESULT_NAMES, NAMES_COUNT(INPUT_RESULT_NAMES),
                        (int)g.input.result.kind,
                        sizeof "RMGUI_INPUT_RESULT_" - 1u);
    else
        shown_line_printf(out, "-");
    shown_line_printf(out, " value=%d",
                      g.input.reported ? g.input.result.value : 0);
}

/* Rec. 709 luma of `c`, scaled: orders two colours by lightness. */
static uint32_t luma(rmgui_color_t c)
{
    return 2126u * c.r + 7152u * c.g + 722u * c.b;
}

/* The status band's first line: the installed declaration's generation,
 * the edit count, the sheet size, and the last export verdict (a hint before
 * any). */
static void format_status(char *line, size_t cap)
{
    (void)snprintf(line, cap, "style generation %llu - %d edit%s - sheet %dx%d - %s",
                   (unsigned long long)g.style_generation, g.edits,
                   g.edits == 1 ? "" : "s", g.fb.width, g.fb.height,
                   g.export_status[0] != '\0'
                       ? g.export_status
                       : "page tabs and arrow keys change page; Settings "
                         "edits the schema live");
}

/* Rows the band keeps under the first line: the refused install while there
 * is one, and the input line. */
static int status_tail_rows(void)
{
    return g.diagnostic[0] != '\0' ? 2 : 1;
}

int status_band_h(int width)
{
    char line[RMGUI_SHOWCASE_LINE_CAP];
    int line_h = rmgui_font_line_height(body_px());
    int w = 0;
    int h = line_h;
    int needed;

    format_status(line, sizeof line);
    if (rmgui_font_measure_layout(&g.font, line, body_px(), width, &w, &h) != 0)
        h = line_h;
    needed = dpx(STATUS_H) - 3 * line_h + (h / line_h + status_tail_rows()) * line_h;
    return needed > dpx(STATUS_H) ? needed : dpx(STATUS_H);
}

/* The default scrollbar look of this sheet: the builtin SCROLLBAR geometry
 * (the metrics of a scroll whose `style` is NULL) with the track, outline and
 * thumb in the panel, border and border_strong tokens of `style`, which is
 * how every scroll pane has painted since the colour-only painter. */
void paint_scroll_default(rmgui_target_t *target, int prepare, const rmgui_scroll_t *scroll, rmgui_rect_t clip,
                          const rmgui_style_snapshot_t *style)
{
    rmgui_style_resolved_t rs;
    rmgui_style_resolved_t installed;

    if (scroll == NULL ||
        rmgui_style_resolve(showcase_scroll_style(NULL), RMGUI_STYLE_CLASS_SCROLLBAR,
                            RMGUI_STYLE_STATE_NORMAL, SHEET_FONT_PX,
                            g.scale_percent, &rs) != 0)
        return;
    rs.background = style->colors.panel;
    rs.border = style->colors.border;
    rs.thumb = rs.thumb_hover = rs.thumb_pressed = rs.thumb_disabled =
        style->colors.border_strong;
    if (resolve(RMGUI_STYLE_CLASS_SCROLLBAR, RMGUI_STYLE_STATE_NORMAL, &installed) == 0) {
        rs.skin = installed.skin;
        rs.skin_colors = installed.skin_colors;
        rs.skin_origin_x = installed.skin_origin_x;
        rs.skin_origin_y = installed.skin_origin_y;
    }
    ((void)SHOW(rmgui_scroll_paint_styled), showcase_rmgui_scroll_paint_styled)(target, prepare, scroll, clip, &rs);
}

/* The status band's text follows the scheme. Unskinned error frames retain
 * their diagnostic fill; skinned errors use the scheme's pressed surface. */
static void paint_status(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                         const rmgui_style_snapshot_t *style)
{
    int line_h = rmgui_font_line_height(body_px());
    int rows = (node->rect.h - (dpx(STATUS_H) - 3 * line_h)) / line_h;
    int head_rows = rows - status_tail_rows();
    int input_y = node->rect.y + (rows - 1) * line_h;
    int loud = g.diagnostic[0] != '\0' ||
               (g.export_status[0] != '\0' && !g.export_ok);
    rmgui_color_t text = style->colors.text;
    rmgui_color_t dim = style->colors.text_muted;
    char line[RMGUI_SHOWCASE_LINE_CAP];
    shown_line_t input_line;
    rmgui_text_line_t row;
    size_t length;
    size_t offset = 0;
    int y = node->rect.y;

    if (loud) {
        if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                                 RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                                 node->rect, node->clip) != 1)
            showcase_rmgui_draw_fill_rect(target, prepare,
                                 rmgui_rect_intersect(node->rect, node->clip),
                                 g.skin != 0 ? style->colors.pressed :
                                     (rmgui_color_t){150, 36, 44, 255});
        if (g.skin == 0 && luma(backdrop(style)) > luma(text)) {
            text = backdrop(style);
            dim = text;
        }
    }
    format_status(line, sizeof line);
    length = strlen(line);
    /* The last head row takes the rest of the line, clipped: the band is
     * rebuilt taller whenever the line needs more rows (status_band_h). */
    for (; head_rows > 1 && offset < length; --head_rows, y += line_h) {
        if (rmgui_text_flow_line_prefix(line, length, offset, body_px(),
                                        node->rect.w, rmgui_font_measure_layout,
                                        rmgui_font_measure_prefix, &g.font,
                                        NULL, 0, &row) != 0)
            break;
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                         y, line + offset, row.end - offset, body_px(), dim);
        offset = row.next;
    }
    if (offset < length)
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                         y, line + offset, length - offset, body_px(), dim);
    if (g.diagnostic[0] != '\0') {
        (void)snprintf(line, sizeof line, "refused: %s", g.diagnostic);
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                         input_y - line_h, line, strlen(line), body_px(),
                         text);
    }
    memset(&input_line, 0, sizeof input_line);
    format_input_line(&input_line);
    shown_line_paint(target, prepare, &input_line, node->rect, node->clip, node->rect.x, input_y,
                     text);
}

/* The live element's current state SET, spelled by the library's own namer:
 * the label to the right of the element. */
static void paint_state_label(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                              const rmgui_style_snapshot_t *style)
{
    char name[8u * RMGUI_STYLE_STATE_FLAG_COUNT + 8u];
    (void)rmgui_style_states_name(live_states(), name, sizeof name);
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                           node->rect.y, name, strlen(name), body_px(),
                           style->colors.text);
}

static void paint_emit_band(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                            const rmgui_style_snapshot_t *style)
{
    int line_h = rmgui_font_line_height(body_px());
    int i;
    char line[RMGUI_SHOWCASE_LINE_CAP];

    if (g.emission_count == 0) {
        static const char none[] =
            "emitted values: none yet - drive the element above and its "
            "events land here";
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                         node->rect.y, none, sizeof none - 1u, body_px(),
                         style->colors.text_muted);
        return;
    }
    for (i = 0; i < g.emission_count && i < EMIT_LINES; ++i) {
        /* Explicit precisions: the two fields are fixed-size buffers, and
         * saying so keeps the line's worst case provable at the call. */
        (void)snprintf(line, sizeof line, "%s %.23s %.95s",
                       i == 0 ? "->" : "  ", g.emissions[i].event,
                       g.emissions[i].value);
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                               node->rect.y + i * line_h, line, strlen(line),
                               body_px(),
                               i == 0 ? style->colors.text
                                      : style->colors.text_muted);
    }
}

/* A host control's state set: the host tracks its pointer and reads the
 * kernel's focus. */
static rmgui_style_states_t host_states(size_t index)
{
    return (rmgui_style_states_t)(
        (g.press_node == (int)index ? RMGUI_STYLE_STATE_PRESSED : 0u) |
        (g.hover_node == (int)index ? RMGUI_STYLE_STATE_HOVER : 0u) |
        (focused_node() == (int)index ? RMGUI_STYLE_STATE_FOCUSED : 0u) |
        (g.roles[index].disabled ? RMGUI_STYLE_STATE_DISABLED : 0u));
}

static rmgui_rect_t joined_strip(const rmgui_layout_snapshot_t *snapshot,
                                 role_kind_t strip_role, rmgui_rect_t strip)
{
    role_kind_t tab_role = strip_role == ROLE_BANK_STRIP ? ROLE_BANK_TAB :
                          strip_role == ROLE_PAGE_STRIP ? ROLE_PAGE_TAB : ROLE_GROUP_TAB;
    int left = strip.x + strip.w, right = strip.x;
    size_t i;
    for (i = 0; i < snapshot->node_count; ++i) {
        const rmgui_layout_snapshot_node_t *node = &snapshot->nodes[i];
        if (g.roles[i].role != tab_role || !node->visible || node->rect.w <= 0)
            continue;
        rmgui_rect_t clip = node_clip(i);
        if (clip.w <= 0 || clip.h <= 0)
            continue;
        if (node->rect.x < left) left = node->rect.x;
        if (node->rect.x + node->rect.w > right) right = node->rect.x + node->rect.w;
    }
    return (rmgui_rect_t){left, strip.y, right > left ? right - left : 0, strip.h};
}

/* A tab strip whose shelf is still to be painted, and its selected tab. */
typedef struct {
    rmgui_rect_t strip;
    rmgui_rect_t selected;
} shelf_t;

enum { SHELF_BANK, SHELF_PAGE, SHELF_GROUP, SHELF_COUNT };

/*
 * The pending shelves, on top of the tab faces of their strips: a row of tabs
 * reads as tabs because one rule runs along the strip's bottom edge and stops
 * under the selected tab, whose own bottom edge the tab painter omitted.
 */
static void paint_shelves(rmgui_target_t *target, int prepare, shelf_t *shelves, size_t count)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t none = {0, 0, 0, 0};
    size_t i;
    int resolved = resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &rs) == 0;

    for (i = 0; i < count; ++i) {
        if (resolved && !showcase_tabs_segmented(&rs) && shelves[i].strip.w > 0)
            showcase_rmgui_tab_paint_shelf(target, prepare, &rs, shelves[i].strip,
                                  rmgui_rect_intersect(shelves[i].strip, g.paint_damage),
                                  shelves[i].selected);
        shelves[i].strip = none;
        shelves[i].selected = none;
    }
}

/* 1 when paint-order node `index` is the root of an overlay's tree. */
static int starts_overlay(const rmgui_layout_snapshot_t *snapshot, size_t index)
{
    size_t i;
    for (i = 0; i < snapshot->overlay_count; ++i)
        if (snapshot->overlay_layers[i].node == index)
            return 1;
    return 0;
}

/* Notes node `index`'s part in the pending shelves: a strip's rect, the
 * selected tab of its strip. */
static void record_shelf(const node_role_t *role, const rmgui_layout_snapshot_node_t *node,
                         shelf_t *shelves)
{
    switch (role->role) {
    case ROLE_BANK_STRIP:
        shelves[SHELF_BANK].strip = node->rect;
        break;
    case ROLE_PAGE_STRIP:
        shelves[SHELF_PAGE].strip = node->rect;
        break;
    case ROLE_GROUP_STRIP:
        shelves[SHELF_GROUP].strip = node->rect;
        break;
    case ROLE_BANK_TAB:
        if (role->page == (int)bank_of(g.page))
            shelves[SHELF_BANK].selected = node->rect;
        break;
    case ROLE_PAGE_TAB:
        if (role->page == g.page)
            shelves[SHELF_PAGE].selected = node->rect;
        break;
    case ROLE_GROUP_TAB:
        if (role->page == g.group)
            shelves[SHELF_GROUP].selected = node->rect;
        break;
    default:
        break;
    }
}

/* While a paint repaints part of the sheet: every published clip before it
 * was narrowed to the damage. */
static rmgui_rect_t arranged_clips[RMGUI_SHOWCASE_NODE_CAPACITY];
static int clips_narrowed;

rmgui_rect_t node_clip(size_t index)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_rect_t none = {0, 0, 0, 0};

    if (snapshot == NULL || index >= snapshot->node_count)
        return none;
    return clips_narrowed ? arranged_clips[index] : snapshot->nodes[index].clip;
}

/* Narrows (`narrow` 1) every published clip to `damage`, or puts the
 * arranged clips back (0). The snapshot is the kernel's own storage, which
 * only rmgui_layout_arrange rewrites. */
static void narrow_clips(const rmgui_layout_snapshot_t *published, rmgui_rect_t damage,
                         int narrow)
{
    rmgui_layout_snapshot_t *snapshot = (rmgui_layout_snapshot_t *)published;
    size_t i;

    for (i = 0; i < snapshot->node_count && i < RMGUI_SHOWCASE_NODE_CAPACITY; ++i) {
        if (narrow) {
            arranged_clips[i] = snapshot->nodes[i].clip;
            snapshot->nodes[i].clip = rmgui_rect_intersect(arranged_clips[i], damage);
        } else {
            snapshot->nodes[i].clip = arranged_clips[i];
        }
    }
    clips_narrowed = narrow;
}

static void paint_backdrop(rmgui_target_t *target, int prepare,
                            const rmgui_style_snapshot_t *style,
                            rmgui_rect_t sheet, rmgui_rect_t damage, int narrow)
{
    rmgui_style_resolved_t rs;
    int resolved = resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) == 0;
    if (!resolved || !SHOW(rmgui_skin_is_opaque)(&rs, RMGUI_SKIN_TARGET_BACKDROP,
        RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL)) {
        if (narrow) showcase_rmgui_fb_fill_rect(target, prepare, damage, backdrop(style));
        else showcase_rmgui_fb_clear(target, prepare, backdrop(style));
    }
    if (resolved)
        (void)showcase_rmgui_skin_paint(target, prepare, &rs, RMGUI_SKIN_TARGET_BACKDROP,
            RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL, sheet, damage,
            rs.skin_origin_x, rs.skin_origin_y);
}

/* A section's face, the zellige over the face's whole background, then its
 * title. Kept out of line: inlined into paint_nodes it takes the frame past
 * the 4096-byte wasm limit. */
__attribute__((noinline))
static void paint_section(rmgui_target_t *target, int prepare,
                          const rmgui_layout_snapshot_node_t *node,
                          const node_role_t *role, rmgui_style_resolved_t *rs)
{
    const rmgui_fb_t *tile;
    const rmgui_mask_nine_t *ground;
    if (inspector_section_style(rs) != 0)
        return;
    rmgui_section_title_t align = inspector_section_align();
    ((void)SHOW(rmgui_section_paint), showcase_rmgui_section_paint)(
        target, prepare, NULL, rs, node->rect, node->clip, NULL,
        align);
    tile = inspector_section_tile(rs);
    ground = inspector_section_ground(rs);
    if (tile != NULL && ground != NULL)
        ((void)SHOW(rmgui_backdrop_tile_nine), showcase_rmgui_backdrop_tile_nine)(
            target, prepare, node->rect, node->clip, tile, 0, 0, ground,
            RMGUI_DRAW_MODE_OVER);
    if (prepare) {
        const rmgui_ui_t ui = {
            .target = target, .font = &g.font, .theme = &g.style,
            .font_px = SHEET_FONT_PX, .scale_percent = g.scale_percent
        };
        const rmgui_section_t section = {.title = role->title, .align = align};
        if (SHOW(rmgui_section_prepare)(&ui, &section) != 0)
            rmgui_target_refuse(target, "inspector section title");
    } else {
        ((void)SHOW(rmgui_section_paint_title), showcase_rmgui_section_paint_title)(
            target, 0, &g.font, rs, node->rect, node->clip, role->title, align);
    }
}

/*
 * Paints the arranged tree over `damage` (the whole sheet, or a part of
 * it): clears it, then paints every node in paint order with its clip
 * narrowed to it. A node whose narrowed clip is empty is not painted; its
 * shelf and its visual are still recorded.
 */
static void paint_nodes(rmgui_target_t *target, int prepare, const rmgui_style_snapshot_t *style, rmgui_rect_t damage)
{
    static const node_role_t unpainted; /* ROLE_NONE */
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_rect_t sheet = {0, 0, g.fb.width, g.fb.height};
    int narrow = !rect_inside(sheet, damage);
    shelf_t shelves[SHELF_COUNT];
    size_t i;

    taskbar_mesh_frame_begin();
    memset(shelves, 0, sizeof shelves);
    paint_backdrop(target, prepare, style, sheet, damage, narrow);
    if (snapshot == NULL)
        return;
    g.paint_damage = narrow ? damage : sheet;
    anim_sync();
    if (narrow)
        narrow_clips(snapshot, damage, 1);
    for (i = 0; i < snapshot->paint_count; ++i) {
        if (target->kind == RMGUI_TARGET_RECORD &&
            target->destination.record->status != RMGUI_TARGET_OK)
            break;
        size_t index = snapshot->paint_order[i];
        const rmgui_layout_snapshot_node_t *node = &snapshot->nodes[index];
        const node_role_t *role =
            node->clip.w > 0 && node->clip.h > 0 ? &g.roles[index] : &unpainted;
        rmgui_style_resolved_t rs;

        /* A strip's shelf belongs to its own layer: it is painted before
         * the next overlay's tree, which may cover it, and inside the
         * Settings window's motion group when the strip is the window's. */
        if (starts_overlay(snapshot, index)) {
            paint_shelves(target, prepare, shelves, SHELF_COUNT);
            anim_group_end(target, prepare);
        }
        anim_paint_begin(target, prepare, index, node);
        record_shelf(&g.roles[index], node, shelves);
        switch (role->role) {
        case ROLE_BANK_STRIP:
        case ROLE_PAGE_STRIP:
        case ROLE_GROUP_STRIP:
            if (resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &rs) == 0 &&
                showcase_tabs_segmented(&rs))
                showcase_rmgui_tab_paint_shelf(target, prepare, &rs,
                    joined_strip(snapshot, role->role, node->rect), node->clip,
                    (rmgui_rect_t){0, 0, 0, 0});
            break;
        case ROLE_BANK_TAB:
            if (resolve(RMGUI_STYLE_CLASS_TAB,
                        rmgui_tab_states(&g.bank_tabs, (size_t)role->page), &rs) != 0)
                break;
            showcase_rmgui_tab_paint_segment(target, prepare, &g.font, &rs, node->rect, node->clip,
                bank_label((bank_t)role->page), showcase_tab_segment(&g.bank_tabs, (size_t)role->page));
            break;
        case ROLE_PAGE_TAB:
            if (resolve(RMGUI_STYLE_CLASS_TAB,
                        rmgui_tab_states(&g.tabs,
                                         (size_t)(role->page -
                                                  bank_first(bank_of(g.page)))),
                        &rs) != 0)
                break;
            showcase_rmgui_tab_paint_segment(target, prepare, &g.font, &rs, node->rect, node->clip,
                page_label_of(role->page), showcase_tab_segment(&g.tabs,
                    (size_t)(role->page - bank_first(bank_of(g.page)))));
            break;
        case ROLE_STRIP_STEP:
        case ROLE_SETTINGS_BUTTON: {
            rmgui_style_states_t states = host_states(index);
            if (role->role == ROLE_SETTINGS_BUTTON && settings_is_shown())
                states = (rmgui_style_states_t)(states | RMGUI_STYLE_STATE_SELECTED);
            if (resolve(RMGUI_STYLE_CLASS_BUTTON, states, &rs) != 0)
                break;
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip,
                               role->role == ROLE_SETTINGS_BUTTON
                                   ? "Settings"
                                   : role->channel < 0 ? "<" : ">");
            break;
        }
        case ROLE_EXHIBIT:
            if (PAGES[g.page].hooks->paint != NULL)
                PAGES[g.page].hooks->paint(target, prepare, index, node, role->cell);
            break;
        case ROLE_SETTINGS:
            settings_paint(target, prepare, index, node);
            break;
        case ROLE_CHOICE:
        case ROLE_CHOICE_OPTION:
            settings_choice_paint(target, prepare, role, node);
            break;
        case ROLE_SPECIMEN: {
            int slot = role->specimen;
            const rmgui_specimen_t *spec;
            if (slot < 0)
                break;
            spec = &g.specimens[slot];
            if (spec->kernel_specimen) {
                paint_kernel_specimen(target, prepare, slot, spec, style, node);
                break;
            }
            if (resolve(spec->class_id, spec->states, &rs) != 0)
                break;
            class_paint_specimen(target, prepare, slot, spec, &rs, node);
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
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip,
                               g.live_disabled ? "DISABLED: on"
                                               : "DISABLED: off");
            break;
        case ROLE_STATE_LABEL:
            paint_state_label(target, prepare, node, style);
            break;
        case ROLE_EMIT:
            paint_emit_band(target, prepare, node, style);
            break;
        case ROLE_TEXT: {
            rmgui_color_t color =
                role->dim ? style->colors.text_muted : style->colors.text;
            const char *text = role->slot >= 0 && role->slot < g.text_count
                                   ? g.text[role->slot]
                                   : node_text(index);
            /* The kernel's own fit: the wrapped lines it measured, or the
             * measured prefix plus an ellipsis. This is the one place bounded
             * text becomes pixels. */
            showcase_rmgui_paint_paragraph(target, prepare, &g.font, node, text, body_px(), color);
            break;
        }
        case ROLE_PANEL:
            class_paint_panel(target, prepare, node, style);
            break;
        case ROLE_DEMO_BUTTON:
            if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL,
                        &rs) != 0)
                break;
            rs.padding_x = dpx(DEMO_CHILD_PAD_X);
            rs.padding_y = dpx(DEMO_CHILD_PAD_Y);
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip,
                               node_text(index));
            break;
        case ROLE_DEMO_BOX: {
            /* On THIS page the node is the authority for its own box: these
             * cells demonstrate layout, so their padding is declared per
             * demonstration rather than taken from a class template. The
             * face is handed the padding the kernel measured, so the label
             * cannot sit outside the content box of its own element. */
            rmgui_layout_node_t declared = node_declared(index);
            if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL,
                        &rs) != 0)
                break;
            rs.padding_x = declared.pad_l;
            rs.padding_y = declared.pad_t;
            showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, &rs);
            showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
                                     node->rect.x + rs.padding_x,
                                     node->rect.y + rs.padding_y,
                                     declared.text != NULL ? declared.text : "",
                                     declared.text != NULL ? strlen(declared.text) : 0,
                                     rs.font_px, rs.text);
            break;
        }
        case ROLE_SCROLLBAR: {
            const rmgui_specimen_t *spec =
                role->specimen >= 0 ? &g.specimens[role->specimen] : NULL;
            const rmgui_scroll_t *scroll =
                rmgui_layout_scroll_state(&g.kernel, (uint16_t)role->slot);
            if (spec != NULL)
                paint_kernel_specimen(target, prepare, role->specimen, spec, style, node);
            if (scroll != NULL)
                paint_scroll_default(target, prepare, scroll, node->clip, style);
            break;
        }
        case ROLE_GROUP_TAB:
            if (resolve(RMGUI_STYLE_CLASS_TAB,
                        rmgui_tab_states(&g.group_tabs, (size_t)role->page),
                        &rs) != 0)
                break;
            showcase_rmgui_tab_paint_segment(target, prepare, &g.font, &rs, node->rect, node->clip,
                group_label_of(role->page), showcase_tab_segment(&g.group_tabs, (size_t)role->page));
            break;
        case ROLE_VAR_STEP:
        case ROLE_VAR_CYCLE:
        case ROLE_RESET:
        case ROLE_EXPORT:
        case ROLE_REPORT:
        case ROLE_IMPORT: {
            /* Every inspector action is a BUTTON specimen too: editing the
             * button template restyles the controls that edit it, which is
             * the most direct demonstration the page can give. */
            const char *text;
            char cycle_text[RMGUI_SHOWCASE_LABEL_CAP];
            if (role->role == ROLE_VAR_STEP)
                text = role->channel < 0 ? "-" : "+";
            else if (role->role == ROLE_VAR_CYCLE) {
                format_variable_value(&g.variables[role->variable],
                                      cycle_text, sizeof cycle_text);
                text = cycle_text;
            } else if (role->role == ROLE_RESET)
                text = "RESET";
            else if (role->role == ROLE_IMPORT)
                text = "IMPORT KDL";
            else if (role->role == ROLE_REPORT)
                text = "COPY REPORT";
            else
                text = "EXPORT KDL";
            if (resolve(RMGUI_STYLE_CLASS_BUTTON, host_states(index), &rs) != 0)
                break;
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip, text);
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
            showcase_rmgui_slider_paint(target, prepare, &rs, node->rect, node->clip, &track,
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
                if (resolve(RMGUI_STYLE_CLASS_TEXT_FIELD,
                            (rmgui_style_states_t)(g.value_entry.states |
                                                   RMGUI_STYLE_STATE_FOCUSED),
                            &rs) != 0)
                    break;
                paint_entry(target, prepare, node, &rs, &g.value_entry, &g.value_layout, 1);
                break;
            }
            format_variable_value(var, text, sizeof text);
            showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                             node->rect.y +
                                 (node->rect.h -
                                  rmgui_font_line_height(body_px())) / 2,
                             text, strlen(text), body_px(),
                             role->disabled ? style->colors.text_muted
                                            : style->colors.text);
            break;
        }
        case ROLE_SECTION:
            paint_section(target, prepare, node, role, &rs);
            break;
        case ROLE_STATUS:
            paint_status(target, prepare, node, style);
            break;
        case ROLE_NONE:
        default:
            break;
        }
        anim_paint_end(target, prepare);
        anim_glows_under(target, prepare, index);
    }
    paint_shelves(target, prepare, shelves, SHELF_COUNT);
    anim_group_end(target, prepare);
    if (narrow)
        narrow_clips(snapshot, damage, 0);
    g.paint_damage = sheet;
}

/* ----------------------------------------------------------------- damage */

void damage_full(void)
{
    g.damage_full = 1;
}

/* Live element records, separate from host routing and the status/emission
 * lines: moving between unrelated cells must not repaint the specimen. */
#define LIVE_KEYS(X)                                                            \
    X(live_selected) X(button) X(slider) X(check) X(density) X(dropdown) X(list)  \
    X(live_tab) X(menu) X(frame) X(field_text) X(field_entry) X(field_layout)     \
    X(field_glyph_mode) X(activations)
#define EMIT_KEYS(X) X(emissions) X(emission_count)
/* The other records painters read that change outside an input event the
 * frame hears of (rmgui_showcase_vars.c, _settings.c, _receipts.c write
 * them): a change of any repaints the whole sheet. */
#define FULL_KEYS(X)                                                             \
    X(page) X(group) X(scale_percent) X(style_generation) X(edits)               \
    X(export_serial) X(import_serial) X(interface_class) X(class_font)           \
    X(diagnostic) X(export_status) X(live_disabled) X(live_specimen)             \
    X(value_row) X(value_text) X(value_entry) X(value_layout) X(tabs)            \
    X(bank_tabs) X(group_tabs) X(panel_tabs)
#define KEY_BYTES(field) +sizeof g.field
#define KEY_COPY(field)                                                          \
    memcpy(out + at, &g.field, sizeof g.field);                                  \
    at += sizeof g.field;

enum {
    LIVE_KEY_BYTES = 0 LIVE_KEYS(KEY_BYTES),
    FULL_KEY_BYTES = 0 FULL_KEYS(KEY_BYTES),
    EMIT_KEY_BYTES = 0 EMIT_KEYS(KEY_BYTES)
};

/* The keys the last paint read (`was`) and the keys of the frame under way. */
static unsigned char live_was[LIVE_KEY_BYTES], live_now[LIVE_KEY_BYTES];
static unsigned char full_was[FULL_KEY_BYTES], full_now[FULL_KEY_BYTES];
static unsigned char emit_was[EMIT_KEY_BYTES], emit_now[EMIT_KEY_BYTES];
static uint32_t text_now[RMGUI_SHOWCASE_NODE_CAPACITY];
static uint32_t arranged_now;
/* The live field's glyph motion the last paint read: the TEXT_FIELD page's
 * clock moves it, and only the live field paints it. */
static rmgui_field_glyphs_t glyphs_was;
static uint32_t input_key_was, input_key_now;
static int hover_node_was = -1, press_node_was = -1, focus_node_was = -1;
static rmgui_rect_t live_shadow_was, live_shadow_now;
static int slider_was, slider_now;
static rmgui_style_states_t states_was, states_now;

static uint32_t input_paint_key(void)
{
    shown_line_t line;
    uint32_t key = 2166136261u;
    memset(&line, 0, sizeof line);
    format_input_line(&line);
    for (size_t i = 0; line.text[i] != '\0'; ++i)
        key = (key ^ (unsigned char)line.text[i]) * 16777619u;
    return key;
}


static void live_keys(unsigned char *out)
{
    size_t at = 0;
    LIVE_KEYS(KEY_COPY)
}

static void full_keys(unsigned char *out)
{
    size_t at = 0;
    FULL_KEYS(KEY_COPY)
}

static void emit_keys(unsigned char *out)
{
    size_t at = 0;
    EMIT_KEYS(KEY_COPY)
}

/* 32-bit FNV-1a steps over whole values. */
static uint32_t mix(uint32_t h, uint32_t v)
{
    return (h ^ v) * 16777619u;
}

static uint32_t mix_rect(uint32_t h, rmgui_rect_t r)
{
    return mix(mix(mix(mix(h, (uint32_t)r.x), (uint32_t)r.y), (uint32_t)r.w), (uint32_t)r.h);
}

/* The arrangement's key: every published node's id, rects, text fit and
 * visibility, the paint order and the overlays. */
static uint32_t arranged_key(const rmgui_layout_snapshot_t *s)
{
    uint32_t h = 2166136261u;
    size_t i;

    h = mix(mix(mix(h, (uint32_t)s->node_count), (uint32_t)s->paint_count),
            (uint32_t)s->overlay_count);
    for (i = 0; i < s->paint_count; ++i)
        h = mix(h, s->paint_order[i]);
    for (i = 0; i < s->overlay_count; ++i)
        h = mix(mix(h, s->overlay_layers[i].node), (uint32_t)s->overlay_layers[i].mode);
    for (i = 0; i < s->node_count; ++i) {
        const rmgui_layout_snapshot_node_t *n = &s->nodes[i];
        h = mix(mix(h, (uint32_t)n->id), (uint32_t)(n->id >> 32));
        h = mix_rect(mix_rect(mix_rect(h, n->rect), n->clip), n->image_rect);
        h = mix(mix(mix(h, (uint32_t)n->text_x), (uint32_t)n->text_y), n->text_bytes);
        h = mix(mix(h, (uint32_t)n->flow_w),
                (uint32_t)n->visible | (uint32_t)n->text_ellipsis << 8 |
                    (uint32_t)n->clipped << 16);
    }
    return h;
}

/* ROLE_TEXT node `index`'s key: the text and palette it paints. */
static uint32_t text_key(size_t index)
{
    const node_role_t *role = &g.roles[index];
    const char *text = role->slot >= 0 && role->slot < g.text_count ? g.text[role->slot]
                                                                      : node_text(index);
    uint32_t h = mix(2166136261u, (uint32_t)role->dim);

    while (*text != '\0')
        h = mix(h, (unsigned char)*text++);
    return h;
}

static int rect_empty_of(rmgui_rect_t r)
{
    return r.w <= 0 || r.h <= 0;
}

static rmgui_rect_t join(rmgui_rect_t a, rmgui_rect_t b)
{
    int right, bottom;

    if (a.w <= 0 || a.h <= 0)
        return b;
    if (b.w <= 0 || b.h <= 0)
        return a;
    right = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    bottom = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    a.x = a.x < b.x ? a.x : b.x;
    a.y = a.y < b.y ? a.y : b.y;
    a.w = right - a.x;
    a.h = bottom - a.y;
    return a;
}
enum { DAMAGE_REGIONS = 8 };
typedef struct {
    rmgui_rect_t bounds, regions[DAMAGE_REGIONS];
    size_t count;
    int collapsed;
} damage_set_t;

static damage_set_t requested_damage;
static rmgui_rect_t frame_regions[DAMAGE_REGIONS];
static size_t frame_region_count;

static int64_t damage_area(rmgui_rect_t r)
{
    return (int64_t)r.w * r.h;
}

/* Always merge overlaps so no pixel is replayed twice. Merge disjoint
 * rects only when doing so adds at most 256 pixels and 12.5% extra area. */
static void damage_add(damage_set_t *set, rmgui_rect_t rect)
{
    if (rect_empty_of(rect))
        return;
    set->bounds = join(set->bounds, rect);
    if (set->collapsed)
        return;
    for (size_t i = 0; i < set->count;) {
        rmgui_rect_t old = set->regions[i];
        rmgui_rect_t merged = join(rect, old);
        if (rect_empty_of(rmgui_rect_intersect(rect, old))) {
            int64_t area = damage_area(rect) + damage_area(old);
            int64_t extra = damage_area(merged) - area;
            if (extra > 256 || extra > area / 8) {
                ++i;
                continue;
            }
        }
        rect = merged;
        set->regions[i] = set->regions[--set->count];
        i = 0;
    }
    if (set->count == DAMAGE_REGIONS) {
        set->collapsed = 1;
        set->count = 0;
    } else {
        set->regions[set->count++] = rect;
    }
}

void damage_rect(rmgui_rect_t rect)
{
    damage_add(&requested_damage,
               rmgui_rect_intersect(rect, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height}));
}

size_t show_damage_regions(rmgui_rect_t bounds, const rmgui_rect_t **regions)
{
    rmgui_rect_t frame = g.frame_damage;
    size_t count = g.ready && bounds.x == frame.x && bounds.y == frame.y &&
                   bounds.w == frame.w && bounds.h == frame.h ? frame_region_count : 0;
    if (regions != NULL)
        *regions = count != 0 ? frame_regions : NULL;
    return count;
}

/* The sheet pixels node `index` paints: its rect inside its arranged clip. */
static rmgui_rect_t painted_rect(const rmgui_layout_snapshot_t *s, size_t index)
{
    return rmgui_rect_intersect(s->nodes[index].rect, s->nodes[index].clip);
}

/* Host-state faces read indices directly, so both ends of each change are
 * sources even if the routed target had no input record. */
static void damage_host_node(const rmgui_layout_snapshot_t *s, damage_set_t *set,
                             int index, int focus)
{
    if (index < 0 || (size_t)index >= s->node_count)
        return;
    switch (g.roles[index].role) {
    case ROLE_STRIP_STEP:
    case ROLE_SETTINGS_BUTTON:
    case ROLE_TOGGLE:
    case ROLE_VAR_STEP:
    case ROLE_VAR_CYCLE:
    case ROLE_VAR_TRACK:
    case ROLE_RESET:
    case ROLE_EXPORT:
    case ROLE_REPORT:
    case ROLE_IMPORT:
        break;
    default:
        if (!focus || !desktop_is_taskbar() || desktop_clip_safe((size_t)index))
            return;
        break;
    }
    damage_add(set, painted_rect(s, (size_t)index));
}

/* 1 when node `index`'s painters decide what to draw from its clip (an
 * outline, an image or a shape drawn only whole, a name exhibited only
 * when shown whole), so a paint that cuts it must repaint all of it. */
static int paints_whole(size_t index)
{
    switch (g.roles[index].role) {
    case ROLE_SPECIMEN:
        return 1;
    case ROLE_EXHIBIT:
        return !desktop_clip_safe(index) &&
               !(PAGES[g.page].hooks == &WIDGETS_PAGE &&
                 widgets_clip_safe(g.roles[index].cell));
    case ROLE_SETTINGS:
    case ROLE_CHOICE:
    case ROLE_CHOICE_OPTION:
        return 1;
    default:
        return 0;
    }
}

/* Joins into *damage every node that paints whole it meets but does not
 * hold; 1 when it grew. */
static int grow_uncut(const rmgui_layout_snapshot_t *s, rmgui_rect_t *damage)
{
    if (rect_empty_of(*damage))
        return 0;
    int grew = 0;
    size_t i;

    for (i = 0; i < s->paint_count; ++i) {
        size_t index = s->paint_order[i];
        rmgui_rect_t r = painted_rect(s, index);
        if (paints_whole(index) && r.w > 0 && r.h > 0 &&
            !rect_empty_of(rmgui_rect_intersect(r, *damage)) && !rect_inside(r, *damage)) {
            *damage = join(*damage, r);
            grew = 1;
        }
    }
    return grew;
}

static rmgui_rect_t live_shadow_bounds(const rmgui_layout_snapshot_t *s)
{
    rmgui_style_resolved_t rs;
    if (g.skin != 0 && g.frame_chrome_valid && live_class() == RMGUI_STYLE_CLASS_WINDOW) {
        size_t index = g.specimen_nodes[g.live_specimen];
        if (index < s->node_count && s->nodes[index].visible &&
            resolve(RMGUI_STYLE_CLASS_WINDOW, g.specimens[g.live_specimen].states, &rs) == 0)
            return rmgui_rect_intersect(rmgui_window_frame_shadow_bounds(&rs, &g.frame_chrome),
                                        s->nodes[index].clip);
    }
    return (rmgui_rect_t){0};
}

static void damage_keys(const rmgui_layout_snapshot_t *s)
{
    live_keys(live_now);
    full_keys(full_now);
    emit_keys(emit_now);
    input_key_now = input_paint_key();
    arranged_now = arranged_key(s);
    live_shadow_now = live_shadow_bounds(s);
    states_now = g.live_specimen >= 0 ? live_states() : RMGUI_STYLE_STATE_NORMAL;
    slider_now = live_class() == RMGUI_STYLE_CLASS_SLIDER ? slider_shown().value : 0;
    for (size_t i = 0; i < s->node_count; ++i)
        text_now[i] = g.roles[i].role == ROLE_TEXT ? text_key(i) : 0u;
}

/* Close each region over painters that need their whole extent. Merging
 * grown regions can cover another such painter, so revisit after growth. */
static int grow_regions(const rmgui_layout_snapshot_t *s, damage_set_t *set)
{
    damage_set_t grown = {0};
    int changed;
    do {
        changed = 0;
        grown.count = 0;
        grown.bounds = (rmgui_rect_t){0};
        for (size_t i = 0; i < set->count; ++i) {
            rmgui_rect_t r = set->regions[i];
            while (grow_uncut(s, &r))
                changed = 1;
            /* Desktop glass can read its neighbours. Use the established
             * bounding repaint and its readback halo for those frames. */
            if (!rect_inside(desktop_damage_clip(r), r) ||
                !rect_inside(desktop_damage_work(r), r))
                return 0;
            damage_add(&grown, r);
        }
        *set = grown;
    } while (changed);
    return 1;
}

/* 1 for a whole-sheet repaint; otherwise the closed damage set (which
 * may be empty or may have collapsed to its single bounding rect). */
static int damage_read(const rmgui_layout_snapshot_t *s, damage_set_t *set, int recording)
{
    rmgui_rect_t sheet = {0, 0, g.fb.width, g.fb.height};
    rmgui_rect_t before;
    int focus = focused_node();
    int live, glyphs, caret, field, field_blink, field_readout, exhibits, input, emits, visuals;

    damage_keys(s);
    if (g.damage_full || !g.painted || g.rebuilt ||
        arranged_now != g.arranged_key || memcmp(full_now, full_was, sizeof full_now) != 0)
        return 1;
    for (size_t i = 0; i < s->node_count; ++i)
        if (text_now[i] != g.text_keys[i])
            return 1;

    *set = requested_damage;
    live = memcmp(live_now, live_was, sizeof live_now) != 0 ||
           slider_now != slider_was || states_now != states_was;
    field = live_class() == RMGUI_STYLE_CLASS_TEXT_FIELD;
    glyphs = field && memcmp(&g.field_glyphs, &glyphs_was, sizeof glyphs_was) != 0;
    caret = caret_is_visible() != g.painted_caret;
    field_blink = caret && field && (g.field_entry.states & RMGUI_STYLE_STATE_FOCUSED) != 0;
    field_readout = field_blink || (glyphs && g.field_glyphs.count != glyphs_was.count);
    exhibits = live && !desktop_is_taskbar();
    input = input_key_now != input_key_was;
    emits = memcmp(emit_now, emit_was, sizeof emit_now) != 0;

    if (g.hover_node != hover_node_was) {
        damage_host_node(s, set, hover_node_was, 0);
        damage_host_node(s, set, g.hover_node, 0);
    }
    if (g.press_node != press_node_was) {
        damage_host_node(s, set, press_node_was, 0);
        damage_host_node(s, set, g.press_node, 0);
    }
    if (focus != focus_node_was) {
        damage_host_node(s, set, focus_node_was, 1);
        damage_host_node(s, set, focus, 1);
    }
    if ((live || glyphs || field_blink) && g.live_specimen >= 0) {
        size_t index = g.specimen_nodes[g.live_specimen];
        if (index < s->node_count)
            damage_add(set, painted_rect(s, index));
    }
    if (live) {
        damage_add(set, live_shadow_was);
        damage_add(set, live_shadow_now);
    }
    if (caret && g.value_row >= 0) {
        size_t index = g.variable_values[g.value_row];
        if (index < s->node_count)
            damage_add(set, painted_rect(s, index));
    }
    if (input || emits || states_was != states_now || exhibits || field_readout) {
        for (size_t i = 0; i < s->node_count; ++i) {
            const node_role_t *role = &g.roles[i];
            if ((role->role == ROLE_STATUS && input) ||
                (role->role == ROLE_EMIT && emits) ||
                (role->role == ROLE_STATE_LABEL && states_was != states_now) ||
                (role->role == ROLE_EXHIBIT &&
                 ((exhibits && !desktop_clip_safe(i)) ||
                  (field_readout && role->cell == CLASS_READOUT_CELL))))
                damage_add(set, painted_rect(s, i));
        }
    }
    if (s->overlay_count > 0 && !rect_empty_of(set->bounds))
        return 1;
    if (anim_damage_ahead(&set->bounds, &visuals) < 0)
        return 1;
    if (set->count > 1 && (!visuals || recording)) {
        rmgui_rect_t predicted = set->bounds;
        if (!grow_regions(s, set)) {
            set->count = 0;
        } else if (!visuals) {
            return rect_inside(sheet, set->bounds) && set->count == 1;
        } else {
            /* A stationary glow is not damage. The presenter records just
             * once; keep scissors if no region cuts a transformed element.
             * A visual change detected after recording drops the scissors. */
            for (size_t i = 0; i < set->count; ++i)
                if (!anim_damage_whole(set->regions[i])) {
                    set->count = 0;
                    break;
                }
        }
        set->bounds = join(predicted, set->bounds);
    } else {
        set->count = 0;
    }

    /* Animation tracking needs one traversal, backdrop readback one halo. */
    set->bounds = desktop_damage_clip(set->bounds);
    do {
        before = set->bounds;
        (void)grow_uncut(s, &set->bounds);
        if (visuals && anim_damage_ahead(&set->bounds, NULL) < 0)
            return 1;
    } while (!rect_inside(set->bounds, before) && !rect_empty_of(set->bounds));
    set->bounds = rmgui_rect_intersect(set->bounds, sheet);
    return rect_inside(sheet, set->bounds);
}

/* The keys of the frame under way become the ones the last paint read. */
static void damage_settle(const rmgui_layout_snapshot_t *s)
{
    live_keys(live_was);
    memcpy(full_was, full_now, sizeof full_was);
    memcpy(emit_was, emit_now, sizeof emit_was);
    input_key_was = input_key_now;
    memcpy(&glyphs_was, &g.field_glyphs, sizeof glyphs_was);
    memcpy(g.text_keys, text_now, s->node_count * sizeof text_now[0]);
    hover_node_was = g.hover_node;
    press_node_was = g.press_node;
    slider_was = slider_now;
    states_was = states_now;
    live_shadow_was = live_shadow_now;
    focus_node_was = focused_node();
    g.arranged_key = arranged_now;
    g.painted_caret = caret_is_visible();
    g.painted = 1;
    g.damage_full = 0;
    requested_damage = (damage_set_t){0};
}

static rmgui_draw_stream_t *presenter_stream;
/* The presenter keeps its last output (rmgui_showcase_presenter_retained),
 * and the region the current stream repaints: the sheet, or one frame's
 * damage over that output. */
static int presenter_retained;
static rmgui_rect_t presenter_region;

static void paint_record_region(rmgui_target_t *target, rmgui_rect_t damage);

void showcase_retire_sources(void)
{
    if (presenter_stream) rmgui_target_discard(presenter_stream);
    skins_cache_clear();
}

void rmgui_showcase_record_presenter(rmgui_draw_stream_t *stream)
{
    if (presenter_stream != NULL)
        rmgui_target_discard(presenter_stream);
    presenter_stream = stream;
    presenter_retained = 0;
    damage_full();
}

void rmgui_showcase_presenter_retained(int retained)
{
    presenter_retained = retained != 0;
}

int rmgui_showcase_presenter_covers(rmgui_rect_t damage)
{
    rmgui_rect_t sheet = {0, 0, g.fb.width, g.fb.height};
    return rect_inside(sheet, presenter_region) ||
           (damage.w > 0 && damage.h > 0 && rect_inside(damage, presenter_region));
}

static void record_presenter_frame(rmgui_rect_t region)
{
    rmgui_target_t target;
    rmgui_target_discard(presenter_stream);
    target = rmgui_target_record(presenter_stream, g.fb.width, g.fb.height);
    presenter_region = region;
    if (showcase_target_prepare_region(&target, region) == 0)
        paint_record_region(&target, region);
    (void)rmgui_target_finish(presenter_stream);
}

void rmgui_showcase_presenter_record_whole(void)
{
    if (presenter_stream != NULL)
        record_presenter_frame((rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
}

void paint_whole(const rmgui_style_snapshot_t *style)
{
    rmgui_target_t cpu_target = rmgui_target_cpu(&g.fb);
    rmgui_target_t *target = &cpu_target;
    int prepare = 0;

    rmgui_rect_t anim;

    if (presenter_stream != NULL)
        record_presenter_frame((rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
    else
        paint_nodes(target, prepare, style, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
    anim_frame_done();
    (void)anim_damage_take(&anim);
    ++g.paint_generation;
}

static void publish_damage(rmgui_rect_t damage, const damage_set_t *set)
{
    frame_region_count = 0;
    if (set != NULL && set->count > 1 && rect_empty_of(g.presented)) {
        frame_region_count = set->count;
        memcpy(frame_regions, set->regions, set->count * sizeof frame_regions[0]);
    }
    g.frame_damage = damage;
    g.presented = join(g.presented, damage);
}

static int repaint_cpu(rmgui_target_t *target, const rmgui_style_snapshot_t *style,
                       rmgui_rect_t rect)
{
    rmgui_rect_t work = desktop_damage_begin(rect);
    if (rect_empty_of(work))
        return -1;
    paint_nodes(target, 0, style, work);
    desktop_damage_end(rect, work);
    return 0;
}

void paint_frame(const rmgui_style_snapshot_t *style)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_rect_t sheet = {0, 0, g.fb.width, g.fb.height};
    damage_set_t damage = {0};
    rmgui_rect_t anim;
    int whole, meshes;

    if (snapshot == NULL) {
        paint_whole(style);
        publish_damage(sheet, NULL);
        return;
    }
    anim_sync();
    whole = damage_read(snapshot, &damage, presenter_stream != NULL);
    if (!whole && rect_empty_of(damage.bounds)) {
        damage_settle(snapshot);
        publish_damage(damage.bounds, NULL);
        return;
    }
    meshes = rmgui_showcase_mesh_item_count() > 0;
    if (presenter_stream != NULL) {
        /* Record once. The bounding record is also sufficient for an
         * output pass scissored to the individual damage regions. */
        int partial = !whole && !meshes && presenter_retained &&
                      rect_empty_of(g.presented);
        record_presenter_frame(partial ? damage.bounds : sheet);
        anim_frame_done();
        int taken = anim_damage_take(&anim);
        if (!whole && (taken < 0 || (taken > 0 && !rect_inside(anim, damage.bounds)) ||
                       !anim_damage_whole(damage.bounds))) {
            if (partial) {
                record_presenter_frame(sheet);
                anim_frame_done();
                (void)anim_damage_take(&anim);
            }
            whole = 1;
        }
        if (taken != 0 || meshes || rmgui_showcase_mesh_item_count() > 0)
            damage.count = 0;
        ++g.paint_generation;
    } else {
        whole |= meshes;
        if (!whole) {
            rmgui_target_t target = rmgui_target_cpu(&g.fb);
            if (damage.count > 1) {
                for (size_t i = 0; i < damage.count; ++i)
                    if (repaint_cpu(&target, style, damage.regions[i]) != 0) {
                        whole = 1;
                        break;
                    }
            } else {
                whole = repaint_cpu(&target, style, damage.bounds) != 0;
            }
            anim_frame_done();
            int taken = anim_damage_take(&anim);
            whole = whole || taken < 0 ||
                    (taken > 0 && (damage.count > 1 || !rect_inside(anim, damage.bounds))) ||
                    !anim_damage_whole(damage.bounds);
        }
        if (whole)
            paint_whole(style);
        else
            ++g.paint_generation;
    }
    damage_settle(snapshot);
    publish_damage(whole ? sheet : damage.bounds, whole ? NULL : &damage);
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

/* The region a record of `damage` repaints: the sheet, or the damage with
 * the glass halo its repaint reads (desktop_damage_work). */
static rmgui_rect_t record_work(rmgui_rect_t damage)
{
    rmgui_rect_t sheet = {0, 0, g.fb.width, g.fb.height};
    return rect_inside(sheet, damage) ? sheet : desktop_damage_work(damage);
}

int showcase_target_prepare_region(rmgui_target_t *target, rmgui_rect_t damage)
{
    rmgui_rect_t saved;
    if (!g.ready || target == NULL || target->kind != RMGUI_TARGET_RECORD ||
        target->width != g.fb.width || target->height != g.fb.height)
        return -1;
    show_scope_reset(target);
    saved = g.paint_damage;
    paint_nodes(target, 1, &g.style, record_work(damage));
    g.paint_damage = saved;
    return target->destination.record->status == RMGUI_TARGET_OK ? 0 : -1;
}

int rmgui_showcase_target_prepare(rmgui_target_t *target)
{
    return showcase_target_prepare_region(target, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
}

static void paint_record_region(rmgui_target_t *target, rmgui_rect_t damage)
{
    rmgui_rect_t saved = g.paint_damage;
    rmgui__skin_stamp_lookup_t previous = rmgui__skin_stamp_scope(skins_record_stamp);
    paint_nodes(target, 0, &g.style, record_work(damage));
    (void)rmgui__skin_stamp_scope(previous);
    g.paint_damage = saved;
}

void showcase_target_record_region(rmgui_target_t *target, rmgui_rect_t damage)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    if (snapshot != NULL)
        damage_keys(snapshot);
    paint_record_region(target, damage);
}

void showcase_target_record(rmgui_target_t *target)
{
    showcase_target_record_region(target, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
}

int showcase_target_submit(rmgui_target_t *target, void *scratch, size_t capacity)
{
    rmgui_draw_stream_t *stream = target->destination.record;
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_rect_t anim;
    if (rmgui_target_finish(stream) != RMGUI_TARGET_OK ||
        rmgui_target_submit(stream, &g.fb, scratch, capacity) != RMGUI_TARGET_OK)
        return -1;
    anim_frame_done();
    (void)anim_damage_take(&anim);
    if (snapshot != NULL)
        damage_settle(snapshot);
    ++g.paint_generation;
    publish_damage((rmgui_rect_t){0, 0, g.fb.width, g.fb.height}, NULL);
    return 0;
}

int rmgui_showcase_target_frame(rmgui_target_t *target, void *scratch, size_t capacity)
{
    if (!g.ready || target == NULL || target->kind != RMGUI_TARGET_RECORD ||
        target->width != g.fb.width || target->height != g.fb.height)
        return -1;
    showcase_target_record(target);
    return showcase_target_submit(target, scratch, capacity);
}

uint64_t rmgui_showcase_paint_generation(void)
{
    return g.paint_generation;
}

