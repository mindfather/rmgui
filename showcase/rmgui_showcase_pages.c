/*
 * rmgui_showcase_pages.c — the page frame every page shares: the top bar
 * (bank strip, the live bank's page strip, its steps, the Settings button),
 * the heading, the body the page's own builder fills, and the status band;
 * build_page assembles them.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <string.h>

/* The label the Settings button carries. */
static const char SETTINGS_LABEL[] = "Settings";

/*
 * How many page tabs the strip shows at once: every tab when their measured
 * widths fit `available`, else as many as fit beside the two step buttons.
 * The count is the largest k whose k WIDEST tabs fit, so whichever window of
 * k tabs the viewport shows around the selected page fits too.
 */
static size_t strip_capacity(const int *widths, int count, int available,
                             int gap, int step_w)
{
    int sorted[RMGUI_TAB_MAX];
    int total = 0;
    int i;
    int k;

    for (i = 0; i < count; ++i) {
        int j = i;
        total += widths[i] + (i > 0 ? gap : 0);
        /* Insertion into a descending order. */
        while (j > 0 && sorted[j - 1] < widths[i]) {
            sorted[j] = sorted[j - 1];
            --j;
        }
        sorted[j] = widths[i];
    }
    if (total <= available)
        return (size_t)count;
    available -= 2 * (step_w + gap);
    total = 0;
    for (k = 0; k < count; ++k) {
        total += sorted[k] + (k > 0 ? gap : 0);
        if (total > available)
            break;
    }
    return k > 0 ? (size_t)k : 1u;
}

/* One top-bar button: a BUTTON node at the measured size of `label`. */
static int add_bar_button(int parent, uint64_t id, const char *label,
                          int height, int focusable, size_t *out_index)
{
    rmgui_layout_node_t button = node_new(id, RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    button.preferred_w = SHOW(rmgui_button_measure)(&g.font, &rs, label, 0).w;
    button.preferred_h = height;
    button.focusable = focusable ? 1u : 0u;
    return node_append(&button, parent, out_index);
}

/*
 * The bank strip: one tab per bank at its measured width, the live page's
 * bank selected and its tab the strip's one focus stop. Its width is added
 * to *used.
 */
static int add_bank_strip(int parent, int height, int *used)
{
    rmgui_layout_node_t strip = node_new(node_id(TAG_STRIP, 3u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_style_resolved_t tab_rs;
    size_t strip_index = 0;
    size_t index = 0;
    int bank;

    if (resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &tab_rs) != 0)
        return -1;
    strip.gap = dpx(g.style.tab.gap);
    strip.preferred_h = height;
    if (node_append(&strip, parent, &strip_index) != 0)
        return -1;
    g.roles[strip_index].role = ROLE_BANK_STRIP;
    for (bank = 0; bank < BANK_COUNT; ++bank) {
        rmgui_layout_node_t tab = node_new(node_id(TAG_BANK_TAB, (unsigned)bank),
                                           RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
        tab.preferred_w = rmgui_tab_measure(&g.font, &tab_rs,
                                            bank_label((bank_t)bank)).w;
        tab.preferred_h = height;
        tab.focusable = (size_t)bank == g.bank_tabs.selected ? 1u : 0u;
        if (node_append(&tab, (int)strip_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_BANK_TAB;
        g.roles[index].page = bank;
        *used += tab.preferred_w + (bank > 0 ? strip.gap : 0);
    }
    return 0;
}

/*
 * The top bar: the bank strip, then the page strip of the live bank — every
 * tab at its measured width, paged by rmgui_tab_viewport when they do not all
 * fit, with a step button on each side while paged — and the Settings
 * button. Each strip's selected tab is its one focus stop; LEFT/RIGHT on a
 * strip change bank or page.
 */
static int add_top_bar(int parent)
{
    rmgui_layout_node_t bar = node_new(node_id(TAG_TOP_BAR, 0), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t strip = node_new(node_id(TAG_STRIP, 0), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_style_resolved_t tab_rs;
    rmgui_style_resolved_t button_rs;
    int widths[RMGUI_TAB_MAX];
    int first_page = bank_first(bank_of(g.page));
    int count = bank_size(bank_of(g.page));
    int height = dpx(TAB_H);
    int bank_w = 0;
    int settings_w;
    int step_w;
    int paged;
    size_t bar_index = 0;
    size_t strip_index = 0;
    size_t index = 0;
    size_t first;
    size_t last;
    size_t tab;

    if (resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &tab_rs) != 0 ||
        resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &button_rs) != 0)
        return -1;
    for (tab = 0; tab < (size_t)count; ++tab) {
        rmgui_size_t size = SHOW(rmgui_tab_measure)(
            &g.font, &tab_rs, page_label_of(first_page + (int)tab));
        widths[tab] = size.w;
        if (size.h > height)
            height = size.h;
    }

    bar.gap = dpx(MARGIN);
    bar.preferred_h = height;
    bar.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&bar, parent, &bar_index) != 0 ||
        add_bank_strip((int)bar_index, height, &bank_w) != 0)
        return -1;
    settings_w = rmgui_button_measure(&g.font, &button_rs, SETTINGS_LABEL, 0).w;
    step_w = rmgui_button_measure(&g.font, &button_rs, "<", 0).w;
    SHOW(rmgui_tab_viewport)(
        &g.tabs, strip_capacity(widths, count,
                                g.fb.width - 2 * dpx(MARGIN) - bank_w - dpx(MARGIN) -
                                    settings_w - dpx(MARGIN),
                                dpx(g.style.tab.gap), step_w));
    paged = g.tabs.visible_count < g.tabs.count;
    if (paged) {
        if (add_bar_button((int)bar_index, node_id(TAG_STRIP_STEP, 0), "<",
                           height, 0, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_STRIP_STEP;
        g.roles[index].channel = -1;
    }
    strip.gap = dpx(g.style.tab.gap);
    strip.preferred_h = height;
    strip.flex = 1;
    strip.min_w = 0;
    if (node_append(&strip, (int)bar_index, &strip_index) != 0)
        return -1;
    g.roles[strip_index].role = ROLE_PAGE_STRIP;
    first = g.tabs.first_visible;
    last = first + g.tabs.visible_count;
    for (tab = first; tab < last; ++tab) {
        int page = first_page + (int)tab;
        rmgui_layout_node_t node = node_new(node_id(TAG_TAB, (unsigned)page),
                                            RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
        node.preferred_w = widths[tab];
        node.preferred_h = height;
        node.focusable = tab == g.tabs.selected ? 1u : 0u;
        if (node_append(&node, (int)strip_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_PAGE_TAB;
        g.roles[index].page = page;
    }
    if (paged) {
        if (add_bar_button((int)bar_index, node_id(TAG_STRIP_STEP, 1u), ">",
                           height, 0, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_STRIP_STEP;
        g.roles[index].channel = 1;
    }
    if (add_bar_button((int)bar_index, node_id(TAG_SETTINGS_BUTTON, 0),
                       SETTINGS_LABEL, height, 1, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_SETTINGS_BUTTON;
    return 0;
}

/* The heading: which page this is and what its exhibits are painted from. */
static int add_heading(int parent, int page)
{
    const char *text;
    switch (PAGES[page].kind) {
    case PAGE_KIND_CLASS:
        text = text_slot(NULL,
                         "RMGui tester - page %d/%d: %s. One live "
                         "element per page, painted by "
                         "its rmgui/elements painter from a record "
                         "rmgui_style_resolve resolved for the state SET "
                         "the label beside it reports. The sheet "
                         "re-places at every window size.",
                         page + 1, RMGUI_SHOWCASE_PAGE_COUNT,
                         page_label_of(page));
        break;
    case PAGE_KIND_KERNEL:
        text = text_slot(NULL,
                         "RMGui tester - page %d/%d: %s. The layout kernel's "
                         "vocabulary, every rect read back from the "
                         "arrangement it produced.",
                         page + 1, RMGUI_SHOWCASE_PAGE_COUNT,
                         page_label_of(page));
        break;
    case PAGE_KIND_EXHIBIT:
    default:
        text = text_slot(NULL,
                         "RMGui tester - page %d/%d: %s. Every exhibit is "
                         "painted by the library call its caption names.",
                         page + 1, RMGUI_SHOWCASE_PAGE_COUNT,
                         page_label_of(page));
        break;
    }
    return add_paragraph(parent, text, -1, 0, 0, 0);
}

/* Whether node `index` of the current tree lies inside the Settings window. */
static int inside_settings(int index)
{
    int depth;
    for (depth = 0; index >= 0 && depth <= RMGUI_LAYOUT_MAX_DEPTH; ++depth) {
        if (g.roles[index].role == ROLE_SETTINGS)
            return 1;
        index = rmgui_layout_links(&g.kernel, (size_t)index).parent;
    }
    return 0;
}

/* The anchor id of the innermost published POPUP/MODAL layer holding node
 * `index`; 0 when none does. */
static uint64_t popup_invoker_of(int index)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    int depth;
    size_t i;
    if (snapshot == NULL)
        return 0;
    for (depth = 0; index >= 0 && depth <= RMGUI_LAYOUT_MAX_DEPTH; ++depth) {
        for (i = 0; i < snapshot->overlay_count; ++i) {
            const rmgui_layout_overlay_layer_t *layer = &snapshot->overlay_layers[i];
            if (layer->node == (uint16_t)index &&
                (layer->mode == RMGUI_LAYOUT_OVERLAY_MODE_POPUP ||
                 layer->mode == RMGUI_LAYOUT_OVERLAY_MODE_MODAL))
                return layer->invoker_id;
        }
        index = rmgui_layout_links(&g.kernel, (size_t)index).parent;
    }
    return 0;
}

/*
 * Focus is retained by node ID across a rebuild: resizing the sheet must not
 * silently drop the caret. Each strip's one focus stop is its SELECTED tab,
 * so a focused page or bank strip follows the selection to its new tab. An
 * open popup is an input scope of its own that holds no focusable node, so
 * opening one drops the focus.
 */
static void remember_focus(void)
{
    int focused = focused_node();
    g.focus_id = 0;
    g.focus_in_settings = 0;
    g.focus_invoker = 0;
    if (focused < 0 || g.dropdown.open)
        return;
    switch (g.roles[focused].role) {
    case ROLE_PAGE_TAB:
        g.focus_id = node_id(TAG_TAB, (unsigned)g.page);
        break;
    case ROLE_BANK_TAB:
        g.focus_id = node_id(TAG_BANK_TAB, (unsigned)bank_of(g.page));
        break;
    default:
        g.focus_id = node_declared((size_t)focused).id;
        break;
    }
    g.focus_in_settings = inside_settings(focused);
    g.focus_invoker = popup_invoker_of(focused);
}

/* The status band's width: the page's, inside its margins. */
static int status_band_w(void)
{
    return g.fb.width - 2 * dpx(MARGIN);
}

int build_page(void)
{
    rmgui_layout_node_t root;
    rmgui_layout_node_t page_node;
    rmgui_layout_node_t body;
    rmgui_layout_node_t sheet;
    rmgui_layout_node_t status;
    size_t page_index = 0;
    size_t body_index = 0;
    size_t sheet_index = 0;
    size_t index = 0;
    int page = g.page;

    remember_focus();
    SHOW(rmgui_layout_reset)(&g.kernel);
    if (SHOW(rmgui_layout_set_scale)(&g.kernel, g.scale_percent) != 0)
        return -1;
    g.text_count = 0;
    g.text_serial = 0;
    g.specimen_count = 0;
    g.variable_count = 0;
    g.inspector_node = 0;
    g.probe_count = 0;
    g.demo_serial = 0;
    g.live_specimen = -1;
    g.hover_node = -1;
    g.press_node = -1;

    /*
     * The root is a LAYER on every page, not only when a popup is open: the
     * Settings window and every popup are overlay children of it (the same
     * mechanism the kernel page demonstrates), and a root that changed kind
     * when a menu opened would re-measure everything underneath it.
     */
    root = node_new(node_id(TAG_ROOT, 0), RMGUI_LAYOUT_NODE_KIND_LAYER);
    if (node_append(&root, -1, &g.root) != 0)
        return -1;
    page_node = node_new(node_id(TAG_PAGE, 0), RMGUI_LAYOUT_NODE_KIND_VBOX);
    page_node.pad_l = page_node.pad_t = dpx(MARGIN);
    page_node.pad_r = page_node.pad_b = dpx(MARGIN);
    page_node.gap = dpx(ROW_GAP);
    page_node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    page_node.align_h = RMGUI_LAYOUT_ALIGN_STRETCH;
    page_node.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&page_node, (int)g.root, &page_index) != 0)
        return -1;
    g.page_root = page_index;
    /* Before the page body: the window's overlay layer is published below
     * every popup the page declares. */
    if (settings_build((int)g.root) != 0)
        return -1;

    if (add_top_bar((int)page_index) != 0 ||
        add_heading((int)page_index, page) != 0)
        return -1;

    body = node_new(node_id(TAG_BODY, 0), RMGUI_LAYOUT_NODE_KIND_HBOX);
    body.gap = dpx(MARGIN);
    /* The body takes what the top bar, the heading and the status band
     * leave, so the page fills the window it was given at every size. */
    body.flex = 1;
    body.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&body, (int)page_index, &body_index) != 0)
        return -1;

    sheet = node_new(node_id(TAG_ROWS, 0), RMGUI_LAYOUT_NODE_KIND_VBOX);
    sheet.gap = dpx(ROW_GAP);
    sheet.flex = 1;
    sheet.min_w = 0;
    sheet.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&sheet, (int)body_index, &sheet_index) != 0)
        return -1;
    g.roles[sheet_index].role = ROLE_SHEET;
    if (PAGES[page].hooks->build((int)sheet_index) != 0)
        return -1;

    /*
     * The status band is painted by the host, not carried as node text: its
     * content changes with every install, export and input event, and a
     * retained text node would need the tree rebuilt to say so. Keeping it
     * host-painted is what lets an edit restyle the sheet without touching
     * the arranged tree at all. Its height is taken here, at the page's inner
     * width, for the first line as it reads at this build.
     */
    status = node_new(node_id(TAG_STATUS, 0), RMGUI_LAYOUT_NODE_KIND_FIXED);
    status.preferred_h = status_band_h(status_band_w());
    if (node_append(&status, (int)page_index, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_STATUS;
    g.structure_dirty = 0;
    g.rebuilt = 1;
    return 0;
}

int status_band_stale(void)
{
    size_t index = 0;
    return rmgui_layout_find(&g.kernel, node_id(TAG_STATUS, 0), &index) == 0 &&
           node_declared(index).preferred_h != status_band_h(status_band_w());
}
