/* Dock membership, placement, rollback, drag and geometry contract. */
#include <rmgui/rmgui.h>

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static rmgui_dock_t d, before;
static int failures;
static const rmgui_rect_t FRAME = {40, 30, 250, 180};

static void check(int ok, const char *what)
{
    if (!ok) { fprintf(stderr, "FAIL dock: %s\n", what); ++failures; }
}

static rmgui_dock_window_t window(uint64_t id)
{
    rmgui_dock_window_t out = {0};
    check(rmgui_dock_window(&d, id, &out) == 0, "known window");
    return out;
}

static int same_model(void)
{
    /* A rejected operation changes neither structure nor drag token. */
    return memcmp(&d, &before, sizeof d) == 0;
}

static void layout(int w, int h)
{
    check(rmgui_dock_arrange(&d, (rmgui_rect_t){0, 0, w, h}, 24, 6,
                             (rmgui_size_t){80, 60}) == 0, "arrange");
}

static void placement_and_collapse(void)
{
    rmgui_dock_node_t n;
    int i;
    static const rmgui_dock_placement_t directions[] = {
        RMGUI_DOCK_LEFT, RMGUI_DOCK_RIGHT, RMGUI_DOCK_TOP, RMGUI_DOCK_BOTTOM};
    for (i = 0; i < 4; ++i) {
        rmgui_dock_init(&d);
        check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0, "empty root");
        check(rmgui_dock_add(&d, 2, 1, directions[i], 0, FRAME) == 0,
              "directional placement");
        layout(400, 300);
        check(rmgui_dock_node(&d, d.root, &n) == 0 && n.kind ==
              (i < 2 ? RMGUI_DOCK_SPLIT_H : RMGUI_DOCK_SPLIT_V), "split axis");
        check((i == 0 || i == 2 ? n.first : n.second) == window(2).group,
              "split side");
        check(window(1).content.w > 0 && window(2).content.h > 0,
              "both contents arranged");
        check(rmgui_dock_remove(&d, 2) == 0 && d.root == window(1).group &&
              rmgui_dock_node(&d, d.root, &n) == 0 && n.kind == RMGUI_DOCK_GROUP,
              "split collapses into sibling");
        check(rmgui_dock_remove(&d, 1) == 0 && d.root == RMGUI_DOCK_NONE,
              "last docked window empties root");
    }
    rmgui_dock_init(&d);
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0, "root");
    check(rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == 0, "right");
    check(rmgui_dock_add(&d, 3, 2, RMGUI_DOCK_BOTTOM, 0, FRAME) == 0, "nested");
    check(rmgui_dock_remove(&d, 2) == 0 && window(3).group != RMGUI_DOCK_NONE,
          "nested split collapse");
    check(rmgui_dock_remove(&d, 3) == 0 && d.root == window(1).group,
          "recursive collapse");
}

static void order_and_failure(void)
{
    rmgui_dock_node_t n;
    int i;
    rmgui_dock_init(&d);
    check(rmgui_dock_add(&d, 11, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0, "first tab");
    check(rmgui_dock_add(&d, 12, 11, RMGUI_DOCK_TAB, 1, FRAME) == 0, "second tab");
    check(rmgui_dock_add(&d, 13, 11, RMGUI_DOCK_TAB, 1, FRAME) == 0, "middle tab");
    check(rmgui_dock_node(&d, d.root, &n) == 0 && n.count == 3 &&
          n.ids[0] == 11 && n.ids[1] == 13 && n.ids[2] == 12 && n.active == 1,
          "insertion order and activation");
    check(rmgui_dock_move(&d, 13, 11, RMGUI_DOCK_TAB, 2, FRAME) == 0,
          "reorder same group");
    check(rmgui_dock_node(&d, d.root, &n) == 0 && n.ids[2] == 13 && n.active == 2,
          "reorder position");
    check(rmgui_dock_activate(&d, 12) == 0, "activate tab");
    check(rmgui_dock_remove(&d, 12) == 0 && window(13).active,
          "removing active chooses next tab");
    before = d;
    check(rmgui_dock_add(&d, 11, 0, RMGUI_DOCK_FLOAT, 0, FRAME) == -1 &&
          same_model(), "duplicate unchanged");
    before = d;
    check(rmgui_dock_move(&d, 13, 999, RMGUI_DOCK_TAB, 0, FRAME) == -1 &&
          same_model(), "missing destination unchanged");
    before = d;
    check(rmgui_dock_add(&d, 14, 11, RMGUI_DOCK_TAB, 3, FRAME) == -1 &&
          same_model(), "invalid insertion unchanged");
    before = d;
    check(rmgui_dock_add(&d, 14, 0, RMGUI_DOCK_FLOAT, 0,
                         (rmgui_rect_t){INT_MAX, 0, 2, 20}) == -1 &&
          same_model(), "invalid frame unchanged");
    before = d;
    check(rmgui_dock_add(&d, 14, 11, (rmgui_dock_placement_t)-1,
                         0, FRAME) == -1 && same_model(),
          "invalid placement unchanged");
    rmgui_dock_init(&d);
    for (i = 0; i < RMGUI_DOCK_MAX_WINDOWS; ++i)
        check(rmgui_dock_add(&d, (uint64_t)i + 1, i ? (uint64_t)i : 0,
              i ? RMGUI_DOCK_RIGHT : RMGUI_DOCK_TAB, 0, FRAME) == 0,
              "full split capacity");
    before = d;
    check(rmgui_dock_add(&d, 500, 1, RMGUI_DOCK_LEFT, 0, FRAME) == -1 &&
          same_model(), "full capacity unchanged");
    check(rmgui_dock_move(&d, 32, 1, RMGUI_DOCK_TAB, 0, FRAME) == 0,
          "move frees split/group slots");
}

static void drag_and_float(void)
{
    rmgui_dock_preview_t p;
    rmgui_dock_node_t n;
    rmgui_dock_init(&d);
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0, "root");
    check(rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == 0, "right");
    layout(400, 260);
    check(rmgui_dock_drag_begin(&d, 2) == 0, "drag begins");
    before = d;
    check(rmgui_dock_drag_hover(&d, window(1).tab.x + 20,
          window(1).tab.y + 5, &p) == 0 && p.placement == RMGUI_DOCK_TAB &&
          p.target == 1, "tab hover classifies");
    check(memcmp(d.nodes, before.nodes, sizeof d.nodes) == 0,
          "hover does not mutate tree");
    rmgui_dock_drag_cancel(&d);
    check(window(2).group != window(1).group &&
          rmgui_dock_node(&d, d.root, &n) == 0 && n.ratio == 500,
          "cancel retains membership and ratio");
    check(rmgui_dock_drag_begin(&d, 2) == 0 &&
          rmgui_dock_drag_hover(&d, window(1).tab.x + 20,
                                window(1).tab.y + 5, &p) == 0,
          "drag preview");
    check(rmgui_dock_activate(&d, 1) == 0, "activate current");
    check(rmgui_dock_remove(&d, 1) == 0, "mutation invalidates drag");
    before = d;
    check(rmgui_dock_drag_commit(&d) == -1 &&
          memcmp(d.nodes, before.nodes, sizeof d.nodes) == 0,
          "stale drag cannot commit");
    check(rmgui_dock_add(&d, 3, 0, RMGUI_DOCK_FLOAT, 0, FRAME) == 0,
          "floating membership");
    check(rmgui_dock_add(&d, 4, 3, RMGUI_DOCK_TAB, RMGUI_DOCK_NONE, FRAME) == 0 &&
          window(4).floating && window(3).group == window(4).group,
          "floating tab group");
    check(rmgui_dock_add(&d, 5, 0, RMGUI_DOCK_FLOAT, 0,
                         (rmgui_rect_t){10, 10, 140, 120}) == 0,
          "second floating group");
    check(rmgui_dock_raise(&d, 3) == 0 && window(3).z == window(4).z &&
          window(3).z > window(5).z,
          "floating group raises ahead of other floats");
    check(rmgui_dock_float_frame(&d, 4, (rmgui_rect_t){5, 6, 210, 160}) == 0 &&
          window(3).frame.x == 5, "floating frame move/resize");
    check(rmgui_dock_move(&d, 4, 2, RMGUI_DOCK_LEFT, 0, FRAME) == 0 &&
          !window(4).floating && window(3).floating, "redock one floating tab");
    check(rmgui_dock_move(&d, 3, 4, RMGUI_DOCK_TAB, RMGUI_DOCK_NONE, FRAME) == 0 &&
          !window(3).floating && window(3).group == window(4).group,
          "redock last float and collapse it");
    check(rmgui_dock_move(&d, 2, 0, RMGUI_DOCK_FLOAT, 0, FRAME) == 0 &&
          window(2).floating, "detach back to float");
    rmgui_dock_init(&d);
    check(rmgui_dock_add(&d, 7, 0, RMGUI_DOCK_FLOAT, 0, FRAME) == 0 &&
          d.root == RMGUI_DOCK_NONE, "floating-only root stays empty");
    layout(400, 260);
    check(rmgui_dock_drag_begin(&d, 7) == 0 &&
          rmgui_dock_drag_hover(&d, 395, 250, &p) == 0 &&
          p.placement == RMGUI_DOCK_TAB && p.target == 0 && p.index == 0 &&
          rmgui_dock_drag_commit(&d) == 0 &&
          !window(7).floating && d.root == window(7).group,
          "floating-only workspace redocks through blank viewport");
    rmgui_dock_init(&d);
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == 0,
          "preview fixture");
    layout(400, 260);
    check(rmgui_dock_node(&d, window(1).group, &n) == 0, "target group");
    check(rmgui_dock_drag_begin(&d, 2) == 0, "split preview starts");
    check(rmgui_dock_drag_hover(&d, n.content.x + 1, n.content.y + 1, &p) == 0 &&
          p.placement == RMGUI_DOCK_LEFT && p.rect.w == n.rect.w/2,
          "left preview");
    check(rmgui_dock_drag_hover(&d, n.content.x + n.content.w - 1,
                                n.content.y + 1, &p) == 0 &&
          p.placement == RMGUI_DOCK_RIGHT, "right preview");
    check(rmgui_dock_drag_hover(&d, n.content.x + n.content.w/2,
                                n.content.y + 1, &p) == 0 &&
          p.placement == RMGUI_DOCK_TOP, "top preview");
    check(rmgui_dock_drag_hover(&d, n.content.x + n.content.w/2,
                                n.rect.y + n.rect.h - 1, &p) == 0 &&
          p.placement == RMGUI_DOCK_BOTTOM, "bottom preview");
    check(rmgui_dock_drag_hover(&d, -200, -200, &p) == 0 &&
          p.placement == RMGUI_DOCK_FLOAT && p.rect.x == 0 && p.rect.y == 0 &&
          p.rect.w > 0 && p.rect.h > 0 &&
          p.rect.w <= d.viewport.w && p.rect.h <= d.viewport.h,
          "outside float preview is visible and source-sized");
    rmgui_dock_drag_cancel(&d);
    check(rmgui_dock_node(&d, window(2).group, &n) == 0,
          "source singleton group");
    check(rmgui_dock_drag_begin(&d, 2) == 0 &&
          rmgui_dock_drag_hover(&d, n.content.x + 1, n.content.y + 1, &p) == -1 &&
          rmgui_dock_drag_commit(&d) == -1 &&
          window(1).group != window(2).group,
          "self-singleton edge drop refuses before preview or mutation");
    check(rmgui_dock_node(&d, window(1).group, &n) == 0,
          "target group preserved");
    check(rmgui_dock_drag_begin(&d, 2) == 0 &&
          rmgui_dock_drag_hover(&d, n.strip.x + n.strip.w/2, n.strip.y+2, &p) == 0,
          "pre-resize preview");
    layout(401, 260);
    before = d;
    check(rmgui_dock_drag_commit(&d) == -1 &&
          memcmp(d.nodes, before.nodes, sizeof d.nodes) == 0,
          "viewport change invalidates old destination preview");
    layout(400, 260);
    check(rmgui_dock_drag_begin(&d, 2) == 0 &&
          rmgui_dock_drag_hover(&d, n.strip.x + n.strip.w/2, n.strip.y+2, &p) == 0 &&
          rmgui_dock_drag_commit(&d) == 0 &&
          window(1).group == window(2).group && window(2).active,
          "commit merges and activates tab");
}

static void geometry(void)
{
    rmgui_dock_node_t split, a, b;
    rmgui_dock_window_t w;
    rmgui_dock_init(&d);
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0, "root");
    check(rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == 0, "split");
    layout(400, 240);
    check(rmgui_dock_split_ratio(&d, d.root, 630) == 0,
          "set exact splitter ratio");
    before = d;
    check(rmgui_dock_split_ratio(&d, d.root, 1001) == -1 && same_model(),
          "invalid ratio leaves model untouched");
    check(rmgui_dock_split_ratio(&d, d.root, 500) == 0,
          "cancel restores exact saved ratio");
    check(rmgui_dock_resize_split(&d, d.root, 2) == 0, "resize left minimum");
    layout(400, 240);
    check(rmgui_dock_node(&d, d.root, &split) == 0 &&
          rmgui_dock_node(&d, split.first, &a) == 0 &&
          rmgui_dock_node(&d, split.second, &b) == 0 &&
          a.rect.w >= 80 && b.rect.w >= 80 &&
          a.rect.w + b.rect.w + split.splitter.w == 400,
          "split minimum and conservation");
    check(rmgui_dock_resize_split(&d, d.root, 399) == 0, "resize right minimum");
    layout(400, 240);
    check(rmgui_dock_node(&d, split.second, &b) == 0 && b.rect.w >= 80,
          "right minimum");
    layout(1, 2);
    check(rmgui_dock_node(&d, d.root, &split) == 0 &&
          rmgui_dock_node(&d, split.first, &a) == 0 &&
          rmgui_dock_node(&d, split.second, &b) == 0 &&
          a.rect.w >= 0 && b.rect.w >= 0 &&
          a.rect.w + b.rect.w + split.splitter.w == 1 &&
          a.content.h >= 0, "undersized viewport clips without negatives");
    layout(0, 0);
    w = window(1);
    check(w.tab.w == 0 && w.content.h == 0, "zero viewport");
    check(rmgui_dock_arrange(&d, (rmgui_rect_t){INT_MAX - 1000, INT_MAX - 800,
          1000, 800}, 24, 6, (rmgui_size_t){80,60}) == 0,
          "large origin without overflow");
    w = window(2);
    check(w.content.x >= INT_MAX - 1000 && w.content.w >= 0 &&
          (int64_t)w.content.x + w.content.w <= INT_MAX,
          "representable far edge");
    before = d;
    check(rmgui_dock_arrange(&d, (rmgui_rect_t){INT_MAX, 0, 3, 4},
          24, 6, (rmgui_size_t){80, 60}) == -1 && same_model(),
          "unrepresentable viewport unchanged");
    rmgui_dock_init(&d);
    check(rmgui_dock_add(&d, 5, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 6, 5, RMGUI_DOCK_BOTTOM, 0, FRAME) == 0,
          "vertical split");
    layout(220, 320);
    check(rmgui_dock_resize_split(&d, d.root, INT_MAX) == 0,
          "vertical splitter clamps at far edge");
    layout(220, 320);
    check(window(6).content.h >= 60, "bottom minimum content");
    layout(2, 1);
    check(window(5).tab.h >= 0 && window(6).content.h >= 0,
          "narrow vertical split remains nonnegative");
}

int main(int argc, char **argv)
{
    uint32_t h = 2166136261u;
    int i;
    placement_and_collapse();
    order_and_failure();
    drag_and_float();
    geometry();
    if (failures) return 1;
    for (i = 0; i < RMGUI_DOCK_MAX_NODES; ++i) {
        const rmgui_dock_node_t *n = &d.nodes[i];
        if (!n->used) continue;
        h = (h ^ n->kind) * 16777619u;
        h = (h ^ n->ratio) * 16777619u;
        h = (h ^ n->rect.w) * 16777619u;
        h = (h ^ n->content.h) * 16777619u;
    }
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        printf("digest=%08x\n", h);
    else printf("dock: all contracts hold\n");
    return 0;
}
