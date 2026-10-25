/* Page-local selectors share button rendering, not child-topic ownership. */
#include "rmgui_showcase_topics.h"

#include <string.h>

int topic_views_build(topic_views_t *views, int parent)
{
    rmgui_layout_node_t row;
    rmgui_style_resolved_t normal, selected;
    size_t row_index;
    unsigned i;

    if (views == NULL || views->labels == NULL || views->count == 0 ||
        views->count > TOPIC_VIEW_MAX || views->selected >= views->count)
        return -1;
    views->built = 0;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &normal) != 0 ||
        resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_SELECTED, &selected) != 0)
        return -1;
    row = node_new(node_id(views->tag, TOPIC_VIEW_CELL_BASE + TOPIC_VIEW_MAX),
                   RMGUI_LAYOUT_NODE_KIND_HBOX);
    row.gap = dpx(ROW_GAP);
    row.align = RMGUI_LAYOUT_ALIGN_CENTER;
    row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&row, parent, &row_index) != 0)
        return -1;
    for (i = 0; i < views->count; ++i) {
        rmgui_layout_node_t button =
            node_new(node_id(views->tag, TOPIC_VIEW_CELL_BASE + i),
                     RMGUI_LAYOUT_NODE_KIND_BUTTON);
        rmgui_size_t a, b;
        a = SHOW(rmgui_button_measure)(&g.font, &normal, views->labels[i], 0);
        b = rmgui_button_measure(&g.font, &selected, views->labels[i], 0);
        button.preferred_w = a.w > b.w ? a.w : b.w;
        button.preferred_h = a.h > b.h ? a.h : b.h;
        if (button.preferred_h < dpx(TOGGLE_H))
            button.preferred_h = dpx(TOGGLE_H);
        button.focusable = 1;
        if (node_append(&button, (int)row_index, &views->nodes[i]) != 0)
            return -1;
        g.roles[views->nodes[i]].role = ROLE_EXHIBIT;
        g.roles[views->nodes[i]].cell = TOPIC_VIEW_CELL_BASE + (int)i;
        views->built |= 1u << i;
    }
    return 0;
}

void topic_views_paint(rmgui_target_t *target, int prepare, topic_views_t *views, const rmgui_layout_snapshot_node_t *node, int cell)
{
    unsigned i = (unsigned)cell - TOPIC_VIEW_CELL_BASE;
    rmgui_style_states_t states;
    rmgui_style_resolved_t rs;

    if (views == NULL || node == NULL || i >= views->count || i >= TOPIC_VIEW_MAX ||
        (views->built & (1u << i)) == 0)
        return;
    states = views->buttons[i].states;
    if (i == views->selected)
        states = (rmgui_style_states_t)(states | RMGUI_STYLE_STATE_SELECTED);
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, states, &rs) == 0)
        ((void)SHOW(rmgui_button_paint), showcase_rmgui_button_paint)(target, prepare, &g.font, &rs, node->rect, node->clip, views->labels[i]);
}

int topic_views_hotspots(const topic_views_t *views)
{
    unsigned i;

    if (views == NULL || views->count > TOPIC_VIEW_MAX)
        return -1;
    for (i = 0; i < views->count; ++i) {
        const rmgui_layout_snapshot_node_t *node;
        if ((views->built & (1u << i)) == 0)
            continue;
        node = rmgui_layout_snapshot_node(&g.kernel, views->nodes[i]);
        if (node != NULL && node->visible &&
            push_hotspot("page-view", views->labels[i], g.page,
                         rmgui_rect_intersect(node->rect, node->clip)) != 0)
            return -1;
    }
    return 0;
}

void topic_views_reset(topic_views_t *views, int reset)
{
    unsigned i;

    if (views == NULL)
        return;
    for (i = 0; i < TOPIC_VIEW_MAX; ++i) {
        uint8_t focused = reset ? 0 : (uint8_t)(views->buttons[i].states &
                                               RMGUI_STYLE_STATE_FOCUSED);
        memset(&views->buttons[i], 0, sizeof views->buttons[i]);
        views->buttons[i].states = focused;
    }
    memset(views->nodes, 0, sizeof views->nodes);
    views->built = 0;
    if (reset)
        views->selected = 0;
}

const char *showcase_view_label(int page)
{
    const char *label = page_label_of(page);

    if (strcmp(label, "BUTTON") == 0)
        return button_view_label();
    if (strcmp(label, "DRAW") == 0)
        return draw_view_label();
    if (strcmp(label, "TEXT") == 0)
        return text_view_label();
    if (strcmp(label, "EFFECTS") == 0)
        return effects_view_label();
    if (strcmp(label, "BACKDROPS") == 0)
        return backdrops_view_label();
    return "";
}

void showcase_view_reset(int page)
{
    const char *label = page_label_of(page);

    if (strcmp(label, "BUTTON") == 0)
        button_view_reset();
    else if (strcmp(label, "DRAW") == 0)
        draw_view_reset();
    else if (strcmp(label, "TEXT") == 0)
        text_view_reset();
    else if (strcmp(label, "EFFECTS") == 0)
        effects_view_reset();
    else if (strcmp(label, "BACKDROPS") == 0)
        backdrops_view_reset();
}
