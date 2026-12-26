/*
 * rmgui_showcase_receipts.c — observation: the receipt lines a host reads
 * back, the exposure table, and the export. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_topics.h"

#include <stdio.h>
#include <string.h>

const kind_row_t KIND_ROWS[RMGUI_LAYOUT_NODE_KIND_COUNT] = {
    {RMGUI_LAYOUT_NODE_KIND_FIXED, "FIXED", "", RMGUI_EXPOSURE_KERNEL_ONLY},
    {RMGUI_LAYOUT_NODE_KIND_VBOX, "VBOX", "column", RMGUI_EXPOSURE_PUBLIC},
    {RMGUI_LAYOUT_NODE_KIND_HBOX, "HBOX", "row", RMGUI_EXPOSURE_PUBLIC},
    {RMGUI_LAYOUT_NODE_KIND_GRID, "GRID", "grid", RMGUI_EXPOSURE_PUBLIC},
    {RMGUI_LAYOUT_NODE_KIND_SCROLL, "SCROLL", "scroll", RMGUI_EXPOSURE_PUBLIC},
    {RMGUI_LAYOUT_NODE_KIND_LAYER, "LAYER", "overlay", RMGUI_EXPOSURE_PUBLIC},
    {RMGUI_LAYOUT_NODE_KIND_TEXT, "TEXT", "label", RMGUI_EXPOSURE_PUBLIC},
    {RMGUI_LAYOUT_NODE_KIND_IMAGE, "IMAGE", "image", RMGUI_EXPOSURE_PUBLIC},
    {RMGUI_LAYOUT_NODE_KIND_BUTTON, "BUTTON", "button", RMGUI_EXPOSURE_PUBLIC},
    {RMGUI_LAYOUT_NODE_KIND_SELECTABLE, "SELECTABLE", "", RMGUI_EXPOSURE_KERNEL_ONLY},
    {RMGUI_LAYOUT_NODE_KIND_SPACER, "SPACER", "", RMGUI_EXPOSURE_KERNEL_ONLY},
    {RMGUI_LAYOUT_NODE_KIND_GRAPHIC, "GRAPHIC", "graphic", RMGUI_EXPOSURE_PUBLIC}
};

/* ------------------------------------------------------------ observation */

const rmgui_fb_t *rmgui_showcase_framebuffer(void)
{
    return g.ready ? &g.fb : NULL;
}

int rmgui_showcase_width(void)
{
    return g.ready ? g.fb.width : 0;
}

int rmgui_showcase_height(void)
{
    return g.ready ? g.fb.height : 0;
}

uint8_t *rmgui_showcase_pixels(void)
{
    return g.ready ? g.fb.pixels : NULL;
}

uint32_t rmgui_showcase_pixel(int x, int y)
{
    const uint8_t *p;
    if (!g.ready || x < 0 || y < 0 || x >= g.fb.width || y >= g.fb.height)
        return 0xffffffffu;
    p = &g.fb.pixels[((size_t)y * (size_t)g.fb.width + (size_t)x) *
                     (size_t)RMGUI_FB_BYTES_PER_PIXEL];
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[2];
}

int rmgui_showcase_page_count(void)
{
    return RMGUI_SHOWCASE_PAGE_COUNT;
}

const char *rmgui_showcase_page_label(int page)
{
    return page_label_of(page);
}

int rmgui_showcase_page(void)
{
    return g.page;
}

/*
 * A page of the live bank is selected in the page strip; a page of the other
 * bank re-populates the page strip with that bank's pages (the strip keeps
 * its focus state) and selects the bank. A refusal changes nothing.
 */
int rmgui_showcase_select_page(int page)
{
    uint64_t focus = 0;
    bank_t bank;
    int first;

    if (!g.ready || page < 0 || page >= RMGUI_SHOWCASE_PAGE_COUNT)
        return -1;
    bank = bank_of(page);
    first = bank_first(bank);
    if (bank != bank_of(g.page)) {
        rmgui_tab_t strip;
        if (init_strip(&strip, TAG_TAB, (unsigned)first, (size_t)bank_size(bank),
                       (size_t)(page - first)) != 0 ||
            rmgui_tab_select(&g.bank_tabs, (size_t)bank, 0, RMGUI_TAB_FOCUS_KEEP,
                             &focus) != 0)
            return -1;
        strip.states = g.tabs.states;
        g.tabs = strip;
    } else if (rmgui_tab_select(&g.tabs, (size_t)(page - first), 0,
                                RMGUI_TAB_FOCUS_KEEP, &focus) != 0) {
        return -1;
    }
    if (page == g.page)
        return 0;
    skins_cache_clear();
    if (!showcase_report_running) {
        if (PAGES[g.page].hooks->leave != NULL)
            PAGES[g.page].hooks->leave();
        showcase_view_reset(page);
    }
    {
        /* The class group follows the page, so the inspector never shows
         * another page's template; INTERFACE stays open across pages. The
         * list starts at the top of the new tab. */
        int keep_interface = g.group == interface_group(g.page);
        g.page = page;
        g.group = keep_interface ? interface_group(page)
                  : PAGES[page].class_count > 0 ? 1 : GROUP_SHARED;
        g.inspector_scroll_top = 1;
    }
    if (!showcase_report_running) {
        g.live_selected = 0;
        g.live_disabled = 0;
        g.emission_count = 0;
        g.value_row = -1;
        reset_live_elements();
    }
    g.structure_dirty = 1;
    return rmgui_showcase_frame();
}

int rmgui_showcase_node_count(void)
{
    return g.node_count;
}

int rmgui_showcase_specimen_count(void)
{
    return g.specimen_count;
}

int rmgui_showcase_specimen(int index, rmgui_specimen_t *out)
{
    if (!g.ready || out == NULL || index < 0 || index >= g.specimen_count)
        return -1;
    *out = g.specimens[index];
    return 0;
}

int rmgui_showcase_live_specimen(void)
{
    return g.ready ? g.live_specimen : -1;
}

int rmgui_showcase_live_state(void)
{
    return g.ready && g.live_specimen >= 0
               ? (int)g.specimens[g.live_specimen].states
               : -1;
}

uint64_t rmgui_showcase_style_generation(void)
{
    return g.style_generation;
}

const char *rmgui_showcase_summary_line(void)
{
    const char *view = showcase_view_label(g.page);
    (void)snprintf(g.line, sizeof g.line,
                   "size=%dx%d pages=%d page=%d label=%s%s%s nodes=%d "
                   "specimens=%d node-cap=%d style-generation=%llu",
                   rmgui_showcase_width(), rmgui_showcase_height(),
                   RMGUI_SHOWCASE_PAGE_COUNT, g.page, page_label_of(g.page),
                   view[0] != '\0' ? " view=" : "", view,
                   g.node_count, g.specimen_count, (int)RMGUI_SHOWCASE_NODE_CAPACITY,
                   (unsigned long long)rmgui_showcase_style_generation());
    return g.line;
}

/*
 * The page table, published: which classes this page hosts and what kind of
 * page it is. The gate requires the union of the class lists to be every
 * rmgui_style_class_t exactly once, which is how "one page per class"
 * survives becoming "a page table".
 */
const char *rmgui_showcase_page_line(int page)
{
    static const char *const KINDS[] = {"class", "kernel", "exhibit"};
    int used;
    int i;

    if (page < 0 || page >= RMGUI_SHOWCASE_PAGE_COUNT) {
        g.line[0] = '\0';
        return g.line;
    }
    used = snprintf(g.line, sizeof g.line,
                    "page=%d label=%s active=%d kernel=%d classes=%d",
                    page, page_label_of(page), page == g.page,
                    (int)PAGES[page].kernel, (int)PAGES[page].class_count);
    for (i = 0; i < (int)PAGES[page].class_count && used > 0 &&
                (size_t)used < sizeof g.line;
         ++i)
        used += snprintf(g.line + used, sizeof g.line - (size_t)used,
                         " class%d=%s", i,
                         CLASSES[PAGES[page].classes[i]].name);
    if (used > 0 && (size_t)used < sizeof g.line)
        (void)snprintf(g.line + used, sizeof g.line - (size_t)used,
                       " kind=%s", KINDS[PAGES[page].kind]);
    return g.line;
}

/*
 * The box one specimen's CONTENT lives in, and the inset the face that
 * paints it uses to find that box. The operator's contract on this page is
 * about exactly these two numbers: the content box is the element's rect
 * inset by the padding the node declared (so growing a pad grows the
 * element and shrinks nothing but the content box), and the painter must
 * find the same box. A declaration that hand-adds padding into
 * `preferred_w` while the node declares none reports a content box the size
 * of the whole rect and a face inset that disagrees with it — which is the
 * shape of the defect, published rather than argued about.
 */
static int specimen_content_box(int index, rmgui_rect_t *content,
                                rmgui_paint_inset_t *face)
{
    const rmgui_specimen_t *spec = &g.specimens[index];
    rmgui_layout_node_t declared = node_declared(g.specimen_nodes[index]);
    rmgui_style_resolved_t rs;
    rmgui_paint_inset_t declared_inset;

    declared_inset.x = declared.pad_l;
    declared_inset.y = declared.pad_t;
    *content = rmgui_paint_content_box(spec->rect, declared_inset);
    *face = declared_inset;
    if (spec->kernel_specimen) {
        const kernel_demo_t *demo =
            &KERNEL_DEMOS[g.specimen_meta[index].index];
        if (demo->kind == RMGUI_LAYOUT_NODE_KIND_BUTTON) {
            face->x = dpx(DEMO_BUTTON_PAD_X) + RMGUI_PAINT_STROKE_PX;
            face->y = dpx(DEMO_BUTTON_PAD_Y) + RMGUI_PAINT_STROKE_PX;
        }
        return 0;
    }
    if (resolve(spec->class_id, spec->states, &rs) != 0)
        return -1;
    *face = rmgui_paint_face_inset(spec->class_id, &rs);
    return 0;
}

/*
 * One specimen: the class, the state SET it was resolved for, and TWO
 * declaration-derived sample points with the colour each must show — the face
 * and the stroke. A consumer compares `rgb` against `painted` (and `edge_rgb`
 * against `edge_painted`) instead of pinning either, so this line proves the
 * combination SELECTED+FOCUSED is really both: the face comes from the
 * selected role and the ring from the focus role, in one record.
 */
const char *rmgui_showcase_specimen_line(int index)
{
    const rmgui_specimen_t *spec;
    const rmgui_layout_snapshot_node_t *node;
    rmgui_rect_t content;
    rmgui_paint_inset_t face;
    uint32_t painted;
    uint32_t edge_painted;
    int sampled;
    int box_ok;
    rmgui_layout_node_t declared;
    char states[8u * RMGUI_STYLE_STATE_FLAG_COUNT + 8u];

    if (!g.ready || index < 0 || index >= g.specimen_count) {
        g.line[0] = '\0';
        return g.line;
    }
    spec = &g.specimens[index];
    painted = rmgui_showcase_pixel(spec->sample_x, spec->sample_y);
    edge_painted = rmgui_showcase_pixel(spec->edge_x, spec->edge_y);
    if (spec->kernel_specimen)
        (void)snprintf(states, sizeof states, "%s", "-");
    else
        (void)rmgui_style_states_name(spec->states, states, sizeof states);
    /*
     * `sampled` says whether the two comparisons mean anything: a specimen
     * scrolled out of its viewport is CLIPPED, and the pixel at its sample
     * point belongs to whatever the kernel let through, not to its painter.
     * A consumer compares rgb/painted on sampled rows and asserts nothing
     * about the rest — which is honest, and still catches a painter that
     * stopped painting, because a visible specimen never reports sampled=0.
     */
    node = rmgui_layout_snapshot_node(&g.kernel, g.specimen_nodes[index]);
    sampled = node != NULL && node->visible && !node->clipped &&
              rect_contains(node->clip, spec->sample_x, spec->sample_y) &&
              rect_contains(node->clip, spec->edge_x, spec->edge_y);
    /* `boxed` is the operator's contract, per specimen: the content box is
     * non-empty, lies inside the element's own rect, and is the box the face
     * that paints it insets to. */
    declared = node_declared(g.specimen_nodes[index]);
    box_ok = specimen_content_box(index, &content, &face) == 0 &&
             content.w > 0 && content.h > 0 &&
             content.x >= spec->rect.x && content.y >= spec->rect.y &&
             content.x + content.w <= spec->rect.x + spec->rect.w &&
             content.y + content.h <= spec->rect.y + spec->rect.h &&
             face.x == declared.pad_l && face.y == declared.pad_t;
    (void)snprintf(g.line, sizeof g.line,
                   "page=%d label=%s vocabulary=%s states=%u names=%s "
                   "rect=%d,%d,%d,%d content=%d,%d,%d,%d face=%d,%d "
                   "boxed=%d sample=%d,%d rgb=%u,%u,%u "
                   "painted=%u,%u,%u edge=%d,%d edge_rgb=%u,%u,%u "
                   "edge_painted=%u,%u,%u sampled=%d painter=%s exposure=%s "
                   "live=%d note=\"%s\"",
                   spec->page, page_label_of(spec->page),
                   spec->kernel_specimen ? KIND_ROWS[spec->kind].name
                                         : CLASSES[spec->class_id].name,
                   (unsigned)spec->states, states, spec->rect.x, spec->rect.y,
                   spec->rect.w, spec->rect.h,
                   content.x, content.y, content.w, content.h, face.x, face.y,
                   box_ok, spec->sample_x, spec->sample_y,
                   (unsigned)((spec->sample_rgb >> 16) & 0xffu),
                   (unsigned)((spec->sample_rgb >> 8) & 0xffu),
                   (unsigned)(spec->sample_rgb & 0xffu),
                   (unsigned)((painted >> 16) & 0xffu),
                   (unsigned)((painted >> 8) & 0xffu),
                   (unsigned)(painted & 0xffu), spec->edge_x, spec->edge_y,
                   (unsigned)((spec->edge_rgb >> 16) & 0xffu),
                   (unsigned)((spec->edge_rgb >> 8) & 0xffu),
                   (unsigned)(spec->edge_rgb & 0xffu),
                   (unsigned)((edge_painted >> 16) & 0xffu),
                   (unsigned)((edge_painted >> 8) & 0xffu),
                   (unsigned)(edge_painted & 0xffu), sampled,
                   spec->library_painter ? "library" : "shell",
                   exposure_name(spec->exposure), spec->live,
                   spec->owner[0] != '\0' ? spec->owner : spec->label);
    return g.line;
}

/*
 * The live editable specimen's overflow state, from the SAME retained layout
 * the painter read: the rows the text flowed to, the rows the box shows, the
 * width the wrap left once it reserved the gutter, the bar that gutter
 * carries -- and what is actually PAINTED in it. `face_px` counts the pixels
 * inside the bar's own rect still showing the field's face, so "the rows
 * scroll and nothing on screen says so" is a receipt a consumer can refuse
 * rather than a defect only a screenshot would catch. `text_rgb` and
 * `placeholder_rgb` are the inks the text and the empty field's hint paint
 * in, `glyphs` the glyph motion mode the painter is handed, `animating` the
 * edits still animating and `moving` rmgui_field_glyphs_is_moving of the
 * same record.
 */
const char *rmgui_showcase_entry_line(void)
{
    const rmgui_specimen_t *spec;
    const rmgui_layout_snapshot_node_t *node;
    const rmgui_field_layout_t *layout = &g.field_layout;
    const rmgui_scroll_t *bar = &g.field_layout.bar;
    rmgui_rect_t track;
    rmgui_rect_t sampled;
    rmgui_style_resolved_t rs;
    uint32_t face_rgb;
    int overflow;
    int face_px = 0;
    int ink_px = 0;
    int x;
    int y;

    spec = g.ready && g.live_specimen >= 0 ? &g.specimens[g.live_specimen]
                                           : NULL;
    node = spec != NULL && spec->style_specimen &&
                   spec->class_id == RMGUI_STYLE_CLASS_TEXT_FIELD
               ? rmgui_layout_snapshot_node(&g.kernel,
                                            g.specimen_nodes[g.live_specimen])
               : NULL;
    if (node == NULL ||
        resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, spec->states, &rs) != 0 ||
        entry_layout(node, &rs, &g.field_entry, &g.field_layout) != 0) {
        (void)snprintf(g.line, sizeof g.line, "page=%d label=%s present=0",
                       g.page, page_label_of(g.page));
        return g.line;
    }
    face_rgb = ((uint32_t)rs.background.r << 16) |
               ((uint32_t)rs.background.g << 8) |
               (uint32_t)rs.background.b;
    overflow = layout->has_bar;
    track = overflow ? bar->vertical.track : (rmgui_rect_t){0};
    sampled = rmgui_rect_intersect(
        rmgui_rect_intersect(track, node->rect), node->clip);
    sampled = rmgui_rect_intersect(
        sampled, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
    for (y = 0; y < sampled.h; ++y) {
        for (x = 0; x < sampled.w; ++x) {
            if (rmgui_showcase_pixel(sampled.x + x, sampled.y + y) ==
                face_rgb)
                ++face_px;
            else
                ++ink_px;
        }
    }
    (void)snprintf(g.line, sizeof g.line,
                   "page=%d label=%s present=1 rect=%d,%d,%d,%d "
                   "content=%d,%d,%d,%d inner_w=%d wrap_w=%d rows=%u "
                   "visible=%u first=%u overflow=%d bar=%d,%d,%d,%d "
                   "face_rgb=%u,%u,%u text_rgb=%u,%u,%u placeholder_rgb=%u,%u,%u "
                   "face_px=%d ink_px=%d glyphs=%s animating=%u "
                   "moving=%d caret=%s text=\"%s\"",
                   g.page, page_label_of(g.page), spec->rect.x, spec->rect.y,
                   spec->rect.w, spec->rect.h, layout->content.x,
                   layout->content.y, layout->content.w, layout->content.h,
                   layout->content.w, layout->wrap_w, (unsigned)layout->rows,
                   (unsigned)layout->visible, (unsigned)layout->first,
                   overflow, track.x, track.y, track.w, track.h,
                   (unsigned)rs.background.r,
                   (unsigned)rs.background.g, (unsigned)rs.background.b,
                   (unsigned)rs.text.r, (unsigned)rs.text.g, (unsigned)rs.text.b,
                   (unsigned)rs.text_placeholder.r, (unsigned)rs.text_placeholder.g,
                   (unsigned)rs.text_placeholder.b,
                   face_px, ink_px,
                   name_tail(name_of(FIELD_GLYPHS_MODE_NAMES,
                                     NAMES_COUNT(FIELD_GLYPHS_MODE_NAMES),
                                     (int)g.field_glyph_mode),
                             sizeof "RMGUI_FIELD_GLYPHS_" - 1u),
                   (unsigned)g.field_glyphs.count,
                   rmgui_field_glyphs_is_moving(&g.field_glyphs),
                   name_tail(name_of(FIELD_CARET_NAMES,
                                     NAMES_COUNT(FIELD_CARET_NAMES),
                                     (int)live_field_caret()),
                             sizeof "RMGUI_FIELD_CARET_" - 1u),
                   live_field_text());
    return g.line;
}

/* The live element's identity and its current SET, which is exactly what the
 * label beside it paints. */
const char *rmgui_showcase_live_line(void)
{
    char states[8u * RMGUI_STYLE_STATE_FLAG_COUNT + 8u];
    rmgui_style_states_t set = live_states();

    (void)rmgui_style_states_name(set, states, sizeof states);
    (void)snprintf(g.line, sizeof g.line,
                   "page=%d label=%s specimen=%d states=%u names=%s "
                   "value=%d checked=%d density=%d option=%d open=%d "
                   "row=%d text=\"%s\" activations=%d",
                   g.page, page_label_of(g.page), g.live_specimen,
                   (unsigned)set, states, (int)g.slider.value,
                   (int)g.check.selected[0],
                   g.density.selected[1] != 0 ? 1 : 0,
                   (int)g.dropdown.selected, (int)g.dropdown.open,
                   (int)g.list.state.selected, live_field_text(), g.activations);
    return g.line;
}

/*
 * Where the three bands ended up. The resize gate asserts on these rects:
 * a page that only scaled its canvas keeps them, a page that re-placed moves
 * them.
 */
const char *rmgui_showcase_layout_line(void)
{
    (void)snprintf(g.line, sizeof g.line,
                   "size=%dx%d sheet=%d,%d,%d,%d inspector=%d,%d,%d,%d "
                   "status=%d,%d,%d,%d margin=%d",
                   rmgui_showcase_width(), rmgui_showcase_height(),
                   g.sheet_rect.x, g.sheet_rect.y, g.sheet_rect.w,
                   g.sheet_rect.h, g.inspector_rect.x, g.inspector_rect.y,
                   g.inspector_rect.w, g.inspector_rect.h, g.status_rect.x,
                   g.status_rect.y, g.status_rect.w, g.status_rect.h, dpx(MARGIN));
    return g.line;
}

int rmgui_showcase_text_count(void)
{
    return g.ready ? g.text_node_count : 0;
}

/*
 * One text node, with the box that bounds it and the kernel's own verdicts:
 * `truncated` is the measurement pass's, `rows` is how many lines the wrap
 * produced. "No text leaves its box" is the assertion `rect` lies inside
 * `parent`; "no name truncates" is `truncated=0`.
 */
const char *rmgui_showcase_text_line(int index)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    const rmgui_layout_snapshot_node_t *node;
    const rmgui_layout_snapshot_node_t *parent;
    rmgui_layout_node_t declared;
    size_t node_index;
    int parent_index;
    int slot;

    if (!g.ready || snapshot == NULL || index < 0 ||
        index >= g.text_node_count) {
        g.line[0] = '\0';
        return g.line;
    }
    node_index = g.text_nodes[index];
    node = &snapshot->nodes[node_index];
    declared = node_declared(node_index);
    /* The snapshot is geometry only; the tree link and the borrowed text live
     * on the retained node the snapshot was produced from. */
    parent_index = rmgui_layout_links(&g.kernel, node_index).parent;
    parent = parent_index >= 0 && (size_t)parent_index < snapshot->node_count
                 ? &snapshot->nodes[parent_index] : node;
    slot = g.roles[node_index].slot;
    (void)snprintf(g.line, sizeof g.line,
                   "index=%d rect=%d,%d,%d,%d parent=%d,%d,%d,%d clip=%d,%d,"
                   "%d,%d inside=%d truncated=%u bytes=%zu ellipsis=%u "
                   "flow=%d text=\"%s\"",
                   index, node->rect.x, node->rect.y, node->rect.w,
                   node->rect.h, parent->rect.x, parent->rect.y,
                   parent->rect.w, parent->rect.h, node->clip.x, node->clip.y,
                   node->clip.w, node->clip.h,
                   rect_inside(node->rect, parent->rect),
                   node->text_truncated, node->text_bytes,
                   node->text_ellipsis, node->flow_w,
                   slot >= 0 && slot < g.text_count ? g.text[slot]
                       : (declared.text != NULL ? declared.text : ""));
    return g.line;
}

int rmgui_showcase_emit_count(void)
{
    return g.ready ? g.emission_count : 0;
}

const char *rmgui_showcase_emit_line(int index)
{
    if (!g.ready || index < 0 || index >= g.emission_count) {
        g.line[0] = '\0';
        return g.line;
    }
    (void)snprintf(g.line, sizeof g.line, "n=%d event=%s value=%s", index,
                   g.emissions[index].event, g.emissions[index].value);
    return g.line;
}

/* The receipt spelling of `value` in `table`: its name less `prefix`. */
static const char *short_name(const named_t *table, size_t count, int value,
                              size_t prefix)
{
    return name_tail(name_of(table, count, value), prefix);
}

const char *rmgui_showcase_input_line(void)
{
    const char *key = "-";
    const char *mods = "-";
    const char *result = "-";

    if (!g.input.seen) {
        (void)snprintf(g.line, sizeof g.line,
                       "event=- key=- mods=- target=- result=- value=0");
        return g.line;
    }
    if (g.input.kind == RMGUI_INPUT_KIND_KEY) {
        static const char *const combinations[16] = {
            "-", "SHIFT", "CTRL", "SHIFT+CTRL", "ALT", "SHIFT+ALT",
            "CTRL+ALT", "SHIFT+CTRL+ALT", "META", "SHIFT+META",
            "CTRL+META", "SHIFT+CTRL+META", "ALT+META", "SHIFT+ALT+META",
            "CTRL+ALT+META", "SHIFT+CTRL+ALT+META"
        };
        key = g.input.key == RMGUI_INPUT_KEY_CHAR ? "CHAR" :
            short_name(INPUT_KEY_NAMES, NAMES_COUNT(INPUT_KEY_NAMES),
                (int)g.input.key, sizeof "RMGUI_INPUT_KEY_" - 1u);
        mods = combinations[g.input.mods & (RMGUI_INPUT_MOD_SHIFT |
            RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_ALT | RMGUI_INPUT_MOD_META)];
    }
    if (g.input.reported)
        result = short_name(INPUT_RESULT_NAMES, NAMES_COUNT(INPUT_RESULT_NAMES),
                            (int)g.input.result.kind,
                            sizeof "RMGUI_INPUT_RESULT_" - 1u);
    (void)snprintf(g.line, sizeof g.line,
                   "event=%s key=%s mods=%s target=%s result=%s value=%d",
                   short_name(INPUT_KIND_NAMES, NAMES_COUNT(INPUT_KIND_NAMES),
                              (int)g.input.kind,
                              sizeof "RMGUI_INPUT_KIND_" - 1u),
                   key, mods,
                   g.input.element != NULL ? g.input.element : "-", result,
                   g.input.reported ? (int)g.input.result.value : 0);
    return g.line;
}

const char *rmgui_showcase_settings_line(void)
{
    return settings_line();
}

int rmgui_showcase_hotspot_count(void)
{
    return g.ready ? g.hotspot_count : 0;
}

const char *rmgui_showcase_hotspot_line(int index)
{
    rmgui_rect_t r;
    if (!g.ready || index < 0 || index >= g.hotspot_count) {
        g.line[0] = '\0';
        return g.line;
    }
    r = g.hotspots[index].rect;
    (void)snprintf(g.line, sizeof g.line,
                   "hotspot=%s page=%d label=\"%s\" rect=%d,%d,%d,%d "
                   "center=%d,%d",
                   g.hotspots[index].kind, g.hotspots[index].page,
                   g.hotspots[index].label, r.x, r.y, r.w, r.h,
                   r.x + r.w / 2, r.y + r.h / 2);
    return g.line;
}

int rmgui_showcase_exposure_count(void)
{
    return (int)RMGUI_STYLE_CLASS_COUNT + (int)RMGUI_LAYOUT_NODE_KIND_COUNT;
}

const char *rmgui_showcase_exposure_line(int index)
{
    if (index < 0 || index >= rmgui_showcase_exposure_count()) {
        g.line[0] = '\0';
        return g.line;
    }
    if (index < (int)RMGUI_STYLE_CLASS_COUNT) {
        const class_row_t *row = &CLASSES[index];
        (void)snprintf(g.line, sizeof g.line,
                       "vocabulary=style-class name=%s authored=%s "
                       "exposure=%s painter=%s",
                       row->name,
                       row->authored[0] != '\0' ? row->authored : "-",
                       exposure_name(row->exposure),
                       row->library_painter ? "library" : "shell");
    } else {
        const kind_row_t *row = &KIND_ROWS[index - RMGUI_STYLE_CLASS_COUNT];
        (void)snprintf(g.line, sizeof g.line,
                       "vocabulary=node-kind name=%s authored=%s "
                       "exposure=%s painter=library",
                       row->name,
                       row->authored[0] != '\0' ? row->authored : "-",
                       exposure_name(row->exposure));
    }
    return g.line;
}

/* Whether two declarations agree on scheme and on every schema row's
 * reference identity and effective value (the comparison
 * rmgui_style_roundtrip_check makes); 0 when they do, else -1 with the first
 * difference in `error`. */
static int declarations_differ(const rmgui_style_snapshot_t *a,
                               const rmgui_style_snapshot_t *b, char *error,
                               size_t error_cap)
{
    size_t i;

    if (a->scheme != b->scheme) {
        (void)snprintf(error, error_cap, "scheme differs");
        return -1;
    }
    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        int differs = rmgui_style_field_reference(a, row) !=
                      rmgui_style_field_reference(b, row);
        if (!differs && row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
            rmgui_color_t left = rmgui_style_field_color(a, row);
            rmgui_color_t right = rmgui_style_field_color(b, row);
            differs = memcmp(&left, &right, sizeof left) != 0;
        } else if (!differs) {
            differs = rmgui_style_field_int(a, row) !=
                      rmgui_style_field_int(b, row);
        }
        if (differs) {
            (void)snprintf(error, error_cap, "%s.%s differs",
                           rmgui_style_schema_section_name(
                               (rmgui_style_section_t)row->section),
                           rmgui_style_field_name(row));
            return -1;
        }
    }
    return 0;
}

/* 1 when two skin declarations agree in every member. */
static int skin_equal(const rmgui_skin_t *a, const rmgui_skin_t *b)
{
    return strcmp(a->sheet, b->sheet) == 0 && a->source.x == b->source.x &&
           a->source.y == b->source.y && a->source.w == b->source.w &&
           a->source.h == b->source.h && a->left == b->left &&
           a->top == b->top && a->right == b->right &&
           a->bottom == b->bottom && a->tier_percent == b->tier_percent &&
           a->target == b->target && a->part == b->part &&
           a->states == b->states && a->mode == b->mode &&
           a->tile_edges == b->tile_edges && a->tile_center == b->tile_center &&
           a->skip_center == b->skip_center && a->tint_kind == b->tint_kind &&
           a->tint_role == b->tint_role && a->tint.r == b->tint.r &&
           a->tint.g == b->tint.g && a->tint.b == b->tint.b &&
           a->tint.a == b->tint.a;
}

/* The asset-aware round trip: decode `text` against the active palette and
 * require the declaration, every role's identity (literal, slot or role) and
 * every skin declaration to come back as installed. The skins decode into the
 * half of the storage no published set borrows. 0, or -1 with `error`. */
static int assets_roundtrip_check(const char *text, size_t length, char *error,
                                  size_t error_cap)
{
    rmgui_style_snapshot_t decoded;
    rmgui_style_palette_refs_t refs;
    rmgui_skin_set_t set;
    char detail[RMGUI_STYLE_ERROR_CAP];
    size_t i;

    if (SHOW(rmgui_style_decode_with_assets_kdl)(
            text, length, 0, &g.assets.palette, &decoded, &refs,
            g.assets.declarations[g.assets.declaration_half ^ 1u],
            SHOWCASE_SKIN_CAPACITY,
            g.assets.names[g.assets.declaration_half ^ 1u],
            sizeof g.assets.names[0], &set, error, error_cap) != 0)
        return -1;
    if (declarations_differ(&g.style, &decoded, detail, sizeof detail) != 0) {
        (void)snprintf(error, error_cap, "round trip changed %.120s", detail);
        return -1;
    }
    for (i = 0; i < (size_t)RMGUI_STYLE_ROLE_COUNT; ++i) {
        if (refs.roles[i].kind != g.assets.refs.roles[i].kind ||
            refs.roles[i].slot != g.assets.refs.roles[i].slot) {
            (void)snprintf(error, error_cap,
                           "round trip changed the palette binding of role %zu",
                           i);
            return -1;
        }
    }
    if (set.count != g.assets.set.count) {
        (void)snprintf(error, error_cap,
                       "round trip changed the skin count from %zu to %zu",
                       g.assets.set.count, set.count);
        return -1;
    }
    for (i = 0; i < set.count; ++i) {
        if (!skin_equal(&set.entries[i], &g.assets.set.entries[i])) {
            (void)snprintf(error, error_cap,
                           "round trip changed skin declaration %zu", i);
            return -1;
        }
    }
    return 0;
}

/* Export only a declaration whose references, scheme and literals survive
 * decode(encode(style)) unchanged. A declaration with palette-bound
 * root colours or skins goes through the asset codec, which keeps them, and
 * its round trip must also return every role identity and skin declaration. */
int rmgui_showcase_export(void)
{
    const rmgui_style_snapshot_t *style = &g.style;
    int assets = assets_active();
    char error[RMGUI_STYLE_ERROR_CAP];
    size_t needed;
    unsigned schema = 0;
    int used;

    if (!g.ready)
        return -1;
    ++g.export_serial;
    g.export_ok = 0;
    g.export_bytes = 0;
    needed = assets ? SHOW(rmgui_style_encode_with_assets_kdl)(
                          style, &g.assets.refs, &g.assets.set, g.export_text,
                          sizeof g.export_text)
                    : SHOW(rmgui_style_encode_kdl)(style, g.export_text,
                                                   sizeof g.export_text);
    if (needed == 0 || needed >= sizeof g.export_text) {
        g.export_text[0] = '\0';
        (void)snprintf(g.export_status, sizeof g.export_status,
                       "EXPORT FAILED: the declaration needs %zu bytes and "
                       "the page holds %zu",
                       needed, (size_t)RMGUI_SHOWCASE_EXPORT_CAP);
        return -1;
    }
    error[0] = '\0';
    if ((assets ? assets_roundtrip_check(g.export_text, needed, error,
                                         sizeof error)
                : SHOW(rmgui_style_roundtrip_check)(g.export_text, needed, 0, style,
                                                    error, sizeof error)) != 0) {
        (void)snprintf(g.export_status, sizeof g.export_status,
                       "EXPORT FAILED: %s", error);
        return -1;
    }
    g.export_bytes = needed;
    g.export_ok = 1;
    /* Skin declarations need schema 4; other declarations stay schema 3. */
    (void)sscanf(g.export_text, "schema %u", &schema);
    used = snprintf(g.export_status, sizeof g.export_status,
                    "export OK: %zu bytes of schema-%u KDL, %zu fields, "
                    "decode(encode(style)) == style (references and scheme)",
                    needed, schema, rmgui_style_schema_field_count());
    if (assets && used > 0 && (size_t)used < sizeof g.export_status)
        (void)snprintf(g.export_status + used,
                       sizeof g.export_status - (size_t)used,
                       "; role refs %d, skins %zu",
                       assets_ref_count(&g.assets.refs), g.assets.set.count);
    return 0;
}

int rmgui_showcase_export_ok(void)
{
    return g.export_ok;
}

int rmgui_showcase_export_serial(void)
{
    return g.export_serial;
}

const char *rmgui_showcase_export_text(void)
{
    return g.export_ok ? g.export_text : "";
}

const char *rmgui_showcase_export_filename(void)
{
    /* The host names the file: the presentation shim only moves bytes. */
    return "style.kdl";
}

const char *rmgui_showcase_export_line(void)
{
    (void)snprintf(g.line, sizeof g.line,
                   "export serial=%d ok=%d bytes=%zu filename=%s status=\"%s\"",
                   g.export_serial, g.export_ok, g.export_bytes,
                   rmgui_showcase_export_filename(),
                   g.export_status[0] != '\0' ? g.export_status
                                              : "no export requested yet");
    return g.line;
}

const char *rmgui_showcase_palette_line(void)
{
    g.line[0] = '\0';
    if (!g.ready)
        return g.line;
    (void)snprintf(g.line, sizeof g.line,
                   "active=%d refs=%d skins=%zu bound=%d",
                   g.assets.palette_installed,
                   assets_ref_count(&g.assets.refs), g.assets.set.count,
                   g.assets.bound);
    return g.line;
}

const char *rmgui_showcase_role_line(int role)
{
    static const char *const KIND[] = {"literal", "slot", "role"};
    const rmgui_style_field_t *rows;
    rmgui_style_palette_ref_t ref;
    rmgui_color_t color;
    size_t count = 0;

    if (!g.ready || role < 0 || role >= (int)RMGUI_STYLE_ROLE_COUNT)
        return NULL;
    rows = rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_COLORS,
                                             &count);
    ref = g.assets.refs.roles[role];
    if (count != (size_t)RMGUI_STYLE_ROLE_COUNT ||
        ref.kind > (unsigned)RMGUI_STYLE_PALETTE_ROLE)
        return NULL;
    color = rmgui_style_field_color(&g.style, &rows[role]);
    (void)snprintf(g.line, sizeof g.line,
                   "%s kind=%s slot=%u rgba=%u,%u,%u,%u role-enum=%s kind-enum=%s",
                   rmgui_style_field_name(&rows[role]), KIND[ref.kind],
                   (unsigned)ref.slot, (unsigned)color.r, (unsigned)color.g,
                   (unsigned)color.b, (unsigned)color.a,
                   named(STYLE_COLOR_ROLE_NAMES, NAMES_COUNT(STYLE_COLOR_ROLE_NAMES), role),
                   named(STYLE_PALETTE_REF_KIND_NAMES,
                          NAMES_COUNT(STYLE_PALETTE_REF_KIND_NAMES), ref.kind));
    return g.line;
}

/* Control rows whose field moves no pixel of this sheet. */
static int declaration_only_count(void)
{
    int count = 0;
    int i;
    for (i = 0; i < g.variable_count; ++i)
        count += g.variables[i].live ? 0 : 1;
    return count;
}

const char *rmgui_showcase_playground_line(void)
{
    (void)snprintf(g.line, sizeof g.line,
                   "page=%d label=%s group=%d group-label=%s groups=%d "
                   "group-fields=%d controls=%d "
                   "declaration-only=%d schema-fields=%zu generation=%llu "
                   "edits=%d export-ok=%d diagnostic=\"%s\"",
                   g.page, page_label_of(g.page), g.group,
                   rmgui_showcase_group_label(g.group),
                   rmgui_showcase_group_count(), g.group_field_count,
                   g.variable_count, declaration_only_count(),
                   rmgui_style_schema_field_count(),
                   (unsigned long long)rmgui_showcase_style_generation(),
                   g.edits, g.export_ok, g.diagnostic);
    return g.line;
}

const char *rmgui_showcase_style_line(void)
{
    (void)snprintf(g.line, sizeof g.line, "scheme=%s modified=%d",
                   rmgui_style_scheme_name((rmgui_style_scheme_t)g.style.scheme),
                   scheme_modified());
    if (g.skin != 0) {
        size_t used = strlen(g.line);
        (void)snprintf(g.line + used, sizeof g.line - used, " skin=%s",
                       rmgui_showcase_skin_name(g.skin));
    }
    return g.line;
}

/*
 * One control row, with the geometry a driver clicks and the value the
 * installed declaration currently holds. `field` is what the row PAINTS (the
 * bare field name, without the `element_name.` prefix), `label` is its
 * identity; `truncated` is the kernel's verdict on the painted label, which
 * must stay 0.
 */
const char *rmgui_showcase_variable_line(int index)
{
    const rmgui_variable_t *var;
    const char *kind;
    int used;
    int channel;

    if (!g.ready || index < 0 || index >= g.variable_count) {
        g.line[0] = '\0';
        return g.line;
    }
    var = &g.variables[index];
    kind = var->kind == RMGUI_VAR_COLOR ? "color"
           : var->kind == RMGUI_VAR_TEXT_STYLE ? "text-style"
           : var->kind == RMGUI_VAR_SPRING ? "spring" : "int";
    if (var->kind == RMGUI_VAR_COLOR)
        used = snprintf(g.line, sizeof g.line,
                        "index=%d field=%s painted=%s kind=%s "
                        "rgba=%u,%u,%u,%u range=0,255 rect=%d,%d,%d,%d "
                        "label_rect=%d,%d,%d,%d truncated=%u "
                        "value_rect=%d,%d,%d,%d tracks=%d",
                        index, var->label, var->field, kind,
                        (unsigned)var->rgba[0], (unsigned)var->rgba[1],
                        (unsigned)var->rgba[2], (unsigned)var->rgba[3],
                        var->rect.x, var->rect.y, var->rect.w, var->rect.h,
                        var->label_rect.x, var->label_rect.y,
                        var->label_rect.w, var->label_rect.h,
                        (unsigned)var->truncated, var->value_rect.x,
                        var->value_rect.y, var->value_rect.w,
                        var->value_rect.h, var->track_count);
    else
        used = snprintf(g.line, sizeof g.line,
                        "index=%d field=%s painted=%s kind=%s value=%d "
                        "range=%d,%d rect=%d,%d,%d,%d "
                        "label_rect=%d,%d,%d,%d truncated=%u "
                        "value_rect=%d,%d,%d,%d tracks=%d",
                        index, var->label, var->field, kind, var->value,
                        var->minimum, var->maximum, var->rect.x, var->rect.y,
                        var->rect.w, var->rect.h, var->label_rect.x,
                        var->label_rect.y, var->label_rect.w,
                        var->label_rect.h, (unsigned)var->truncated,
                        var->value_rect.x, var->value_rect.y,
                        var->value_rect.w, var->value_rect.h,
                        var->track_count);
    for (channel = 0; channel < var->track_count && used > 0 &&
                      (size_t)used < sizeof g.line;
         ++channel) {
        rmgui_rect_t t = var->track[channel];
        used += snprintf(g.line + used, sizeof g.line - (size_t)used,
                         " track%d=%d,%d,%d,%d center%d=%d,%d", channel, t.x,
                         t.y, t.w, t.h, channel, t.x + t.w / 2,
                         t.y + t.h / 2);
    }
    /* A literal and a linked equal-valued field have distinct identities. */
    if (used > 0 && (size_t)used < sizeof g.line) {
        const rmgui_style_field_t *ref =
            SHOW(rmgui_style_field_reference)(&g.style, g.variable_rows[index]);
        (void)snprintf(g.line + used, sizeof g.line - (size_t)used,
                       " reference=%s live=%d consumer=\"%s\" section=%d "
                       "controls_rect=%d,%d,%d,%d enabled=%d",
                       ref != NULL ? rmgui_style_field_name(ref) : "-",
                       var->live, var->consumer, var->section,
                       var->controls_rect.x, var->controls_rect.y,
                       var->controls_rect.w, var->controls_rect.h, var->enabled);
    }
    return g.line;
}

int rmgui_showcase_section_count(void)
{
    return g.ready ? g.section_count : 0;
}

const char *rmgui_showcase_section_line(int index)
{
    rmgui_style_resolved_t rs;
    rmgui_section_parts_t parts;
    rmgui_section_title_t align = inspector_section_align();
    rmgui_rect_t rect;
    const char *title;
    char rows[32];

    g.line[0] = '\0';
    if (!g.ready || index < 0 || index >= g.section_count ||
        inspector_section_style(&rs) != 0)
        return g.line;
    rect = node_rect(g.sections[index].node);
    title = g.roles[g.sections[index].node].title;
    if (SHOW(rmgui_section_arrange)(&g.font, &rs, rect, title, align, &parts) != 0)
        return g.line;
    if (g.sections[index].row_count > 0)
        (void)snprintf(rows, sizeof rows, "%d-%d", g.sections[index].first_row,
                       g.sections[index].first_row + g.sections[index].row_count - 1);
    else
        (void)snprintf(rows, sizeof rows, "-");
    (void)snprintf(g.line, sizeof g.line,
                   "index=%d rows=%s rect=%d,%d,%d,%d title_rect=%d,%d,%d,%d "
                   "content=%d,%d,%d,%d align=%s titled=%d title=\"%s\"",
                   index, rows, rect.x, rect.y, rect.w, rect.h, parts.title.x,
                   parts.title.y, parts.title.w, parts.title.h, parts.content.x,
                   parts.content.y, parts.content.w, parts.content.h,
                   align == RMGUI_SECTION_TITLE_START ? "start" : "center",
                   title != NULL, title != NULL ? title : "");
    return g.line;
}
