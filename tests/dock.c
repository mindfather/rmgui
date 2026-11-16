/* Dock membership, placement, rollback, drag and geometry contract. */
#include <rmgui/rmgui.h>

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { TEST_WINDOWS = 32, TEST_NODES = 63 };
static rmgui_dock_node_t node_storage[TEST_NODES];
static uint64_t id_storage[TEST_NODES * TEST_WINDOWS];
static rmgui_dock_aspect_t aspect_storage[TEST_WINDOWS];
static rmgui_dock_t d, before;
static rmgui_dock_node_t before_nodes[TEST_NODES];
static uint64_t before_ids[TEST_NODES * TEST_WINDOWS];
static rmgui_dock_aspect_t before_aspects[TEST_WINDOWS];

static void snapshot_model(void)
{
    before = d;
    memcpy(before_nodes, d.nodes, sizeof before_nodes);
    memcpy(before_ids, id_storage, sizeof before_ids);
    memcpy(before_aspects, d.aspects, sizeof before_aspects);
}

static int same_tree(void)
{
    return memcmp(d.nodes, before_nodes, sizeof before_nodes) == 0 &&
           memcmp(id_storage, before_ids, sizeof before_ids) == 0;
}
static int failures;

static void reset_dock(void)
{
    if (rmgui_dock_init(&d, node_storage, TEST_NODES, id_storage,
                         TEST_NODES * TEST_WINDOWS, aspect_storage,
                         TEST_WINDOWS) != 0) {
        fprintf(stderr, "FAIL dock: storage initialization\n");
        ++failures;
    }
}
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
    return memcmp(&d, &before, sizeof d) == 0 && same_tree() &&
           memcmp(d.aspects, before_aspects, sizeof before_aspects) == 0;
}

static void layout(int w, int h)
{
    check(rmgui_dock_arrange(&d, (rmgui_rect_t){0, 0, w, h}, 18, 24, 6,
                             (rmgui_size_t){80, 60}) == 0, "arrange");
}

static void placement_and_collapse(void)
{
    rmgui_dock_node_t n;
    int i;
    static const rmgui_dock_placement_t directions[] = {
        RMGUI_DOCK_LEFT, RMGUI_DOCK_RIGHT, RMGUI_DOCK_TOP, RMGUI_DOCK_BOTTOM};
    for (i = 0; i < 4; ++i) {
        reset_dock();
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
    reset_dock();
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
    reset_dock();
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
    snapshot_model();
    check(rmgui_dock_add(&d, 11, 0, RMGUI_DOCK_FLOAT, 0, FRAME) == -1 &&
          same_model(), "duplicate unchanged");
    snapshot_model();
    check(rmgui_dock_move(&d, 13, 999, RMGUI_DOCK_TAB, 0, FRAME) == -1 &&
          same_model(), "missing destination unchanged");
    snapshot_model();
    check(rmgui_dock_add(&d, 14, 11, RMGUI_DOCK_TAB, 3, FRAME) == -1 &&
          same_model(), "invalid insertion unchanged");
    snapshot_model();
    check(rmgui_dock_add(&d, 14, 0, RMGUI_DOCK_FLOAT, 0,
                         (rmgui_rect_t){INT_MAX, 0, 2, 20}) == -1 &&
          same_model(), "invalid frame unchanged");
    snapshot_model();
    check(rmgui_dock_add(&d, 14, 11, (rmgui_dock_placement_t)-1,
                         0, FRAME) == -1 && same_model(),
          "invalid placement unchanged");
    reset_dock();
    for (i = 0; i < TEST_WINDOWS; ++i)
        check(rmgui_dock_add(&d, (uint64_t)i + 1, i ? (uint64_t)i : 0,
              i ? RMGUI_DOCK_RIGHT : RMGUI_DOCK_TAB, 0, FRAME) == 0,
              "full split capacity");
    snapshot_model();
    check(rmgui_dock_add(&d, 500, 1, RMGUI_DOCK_LEFT, 0, FRAME) == -1 &&
          same_model(), "full capacity unchanged");
    check(rmgui_dock_move(&d, 32, 1, RMGUI_DOCK_TAB, 0, FRAME) == 0,
          "move frees split/group slots");
}

static void drag_and_float(void)
{
    rmgui_dock_preview_t p;
    rmgui_dock_node_t n;
    reset_dock();
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0, "root");
    check(rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == 0, "right");
    layout(400, 260);
    check(rmgui_dock_drag_begin(&d, 2) == 0, "drag begins");
    snapshot_model();
    check(rmgui_dock_drag_hover(&d, d.nodes[window(1).group].strip.x + 20,
          d.nodes[window(1).group].strip.y + 5, &p) == 0 && p.placement == RMGUI_DOCK_TAB &&
          p.target == 1, "tab hover classifies");
    check(same_tree(),
          "hover does not mutate tree");
    rmgui_dock_drag_cancel(&d);
    check(window(2).group != window(1).group &&
          rmgui_dock_node(&d, d.root, &n) == 0 && n.ratio == 500,
          "cancel retains membership and ratio");
    check(rmgui_dock_drag_begin(&d, 2) == 0 &&
          rmgui_dock_drag_hover(&d, d.nodes[window(1).group].strip.x + 20,
                                d.nodes[window(1).group].strip.y + 5, &p) == 0,
          "drag preview");
    check(rmgui_dock_activate(&d, 1) == 0, "activate current");
    check(rmgui_dock_remove(&d, 1) == 0, "mutation invalidates drag");
    snapshot_model();
    check(rmgui_dock_drag_commit(&d) == -1 &&
          same_tree(),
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
    reset_dock();
    check(rmgui_dock_add(&d, 7, 0, RMGUI_DOCK_FLOAT, 0, FRAME) == 0 &&
          d.root == RMGUI_DOCK_NONE, "floating-only root stays empty");
    layout(400, 260);
    check(rmgui_dock_drag_begin(&d, 7) == 0 &&
          rmgui_dock_drag_hover(&d, 395, 250, &p) == 0 &&
          p.placement == RMGUI_DOCK_TAB && p.target == 0 && p.index == 0 &&
          rmgui_dock_drag_commit(&d) == 0 &&
          !window(7).floating && d.root == window(7).group,
          "floating-only workspace redocks through blank viewport");
    reset_dock();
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
    snapshot_model();
    check(rmgui_dock_drag_commit(&d) == -1 &&
          same_tree(),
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
    reset_dock();
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0, "root");
    check(rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == 0, "split");
    layout(400, 240);
    check(rmgui_dock_split_ratio(&d, d.root, 630) == 0,
          "set exact splitter ratio");
    snapshot_model();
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
          1000, 800}, 18, 24, 6, (rmgui_size_t){80,60}) == 0,
          "large origin without overflow");
    w = window(2);
    check(w.content.x >= INT_MAX - 1000 && w.content.w >= 0 &&
          (int64_t)w.content.x + w.content.w <= INT_MAX,
          "representable far edge");
    snapshot_model();
    check(rmgui_dock_arrange(&d, (rmgui_rect_t){INT_MAX, 0, 3, 4},
          18, 24, 6, (rmgui_size_t){80, 60}) == -1 && same_model(),
          "unrepresentable viewport unchanged");
    reset_dock();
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

static void group_move(void)
{
    static const rmgui_dock_placement_t directions[] = {
        RMGUI_DOCK_LEFT, RMGUI_DOCK_RIGHT, RMGUI_DOCK_TOP, RMGUI_DOCK_BOTTOM};
    rmgui_dock_node_t g;
    int i;
    for (i = 0; i < 4; ++i) {
        reset_dock();
        check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0 &&
              rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
              rmgui_dock_add(&d, 3, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == 0 &&
              rmgui_dock_add(&d, 4, 3, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
              rmgui_dock_activate(&d, 1) == 0, "group split fixture");
        check(rmgui_dock_aspect(&d, 1, 3, 4) == 0 &&
              rmgui_dock_aspect(&d, 2, 1, 1) == 0, "mixed locks set");
        check(rmgui_dock_move_group(&d, 2, 3, directions[i],
                                    RMGUI_DOCK_NONE, FRAME) == 0,
              "split whole group in requested direction");
        check(window(1).group == window(2).group &&
              window(3).group == window(4).group &&
              window(1).group != window(3).group &&
              window(1).active && !window(2).active &&
              window(1).aspect_width == 3 && window(1).aspect_height == 4 &&
              window(2).aspect_width == 1 && window(2).aspect_height == 1 &&
              rmgui_dock_node(&d, window(1).group, &g) == 0 &&
              g.ids[0] == 1 && g.ids[1] == 2,
              "split retains order selection and inactive lock");
        check(rmgui_dock_move_group(&d, 2, 0, RMGUI_DOCK_FLOAT,
                                    RMGUI_DOCK_NONE, FRAME) == 0 &&
              window(1).floating && window(2).floating &&
              window(1).frame.w == FRAME.w, "float complete group");
        check(rmgui_dock_move_group(&d, 2, 3, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
              rmgui_dock_node(&d, window(3).group, &g) == 0 &&
              g.count == 4 && g.ids[0] == 3 && g.ids[1] == 1 &&
              g.ids[2] == 2 && g.ids[3] == 4 && g.active == 1 &&
              window(2).aspect_width == 1,
              "merge inserts ordered group and preserves source active");
        snapshot_model();
        check(rmgui_dock_move_group(&d, 2, 4, RMGUI_DOCK_TAB, 0, FRAME) == 0 &&
              same_model(), "self TAB leaves generation and model untouched");
        check(rmgui_dock_move_group(&d, 2, 4, RMGUI_DOCK_LEFT, 0, FRAME) == -1 &&
              same_model(), "self split refuses atomically");
        check(rmgui_dock_move_group(&d, 2, 4, RMGUI_DOCK_TAB, 5, FRAME) == -1 &&
              same_model(), "bad insertion refuses atomically");
        check(rmgui_dock_move_group(&d, 2, 99, RMGUI_DOCK_TAB, 0, FRAME) == -1 &&
              same_model(), "missing destination refuses atomically");
        check(rmgui_dock_move_group(&d, 2, 0, RMGUI_DOCK_FLOAT, 0,
                                    (rmgui_rect_t){INT_MAX, 0, 2, 5}) == -1 &&
              same_model(), "invalid float frame refuses atomically");
    }
    reset_dock();
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_FLOAT, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_TAB, 1, FRAME) == 0,
          "floating-only group fixture");
    check(rmgui_dock_move_group(&d, 2, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0 &&
          d.root == window(1).group && window(1).group == window(2).group &&
          !window(1).floating && window(1).frame.w == 0 && window(2).active,
          "blank root redocks entire group");
}

static void group_reparenting(void)
{
    rmgui_dock_node_t group, root;
    size_t collapsed, grand;
    reset_dock();
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
          rmgui_dock_add(&d, 3, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == 0 &&
          rmgui_dock_aspect(&d, 1, 3, 4) == 0 &&
          rmgui_dock_activate(&d, 1) == 0, "floating split fixture");
    check(rmgui_dock_move_group(&d, 2, 0, RMGUI_DOCK_FLOAT,
                                RMGUI_DOCK_NONE, FRAME) == 0 &&
          window(1).floating && window(2).floating &&
          d.root == window(3).group, "whole source group floats");
    check(rmgui_dock_move_group(&d, 2, 3, RMGUI_DOCK_TOP,
                                RMGUI_DOCK_NONE, FRAME) == 0 &&
          rmgui_dock_node(&d, d.root, &root) == 0 &&
          root.kind == RMGUI_DOCK_SPLIT_V &&
          root.first == window(1).group &&
          window(1).group == window(2).group &&
          window(1).active && !window(1).floating &&
          window(2).frame.w == 0 && window(1).aspect_width == 3 &&
          window(3).group == root.second,
          "floating whole group splits against docked target");

    reset_dock();
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
          rmgui_dock_add(&d, 3, 0, RMGUI_DOCK_FLOAT, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 4, 3, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
          rmgui_dock_aspect(&d, 2, 1, 1) == 0,
          "floating destination fixture");
    check(rmgui_dock_move_group(&d, 1, 3, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
          d.root == RMGUI_DOCK_NONE &&
          rmgui_dock_node(&d, window(3).group, &group) == 0 &&
          group.count == 4 && group.ids[0] == 3 &&
          group.ids[1] == 1 && group.ids[2] == 2 && group.ids[3] == 4 &&
          group.active == 2 && group.floating && group.frame.w == FRAME.w &&
          window(2).aspect_width == 1,
          "TAB merge into floating target preserves frame and source active");

    reset_dock();
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 3, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 4, 3, RMGUI_DOCK_BOTTOM, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 5, 4, RMGUI_DOCK_RIGHT, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 6, 4, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
          rmgui_dock_aspect(&d, 6, 1, 1) == 0,
          "nested group fixture");
    collapsed = d.nodes[window(4).group].parent;
    grand = d.nodes[collapsed].parent;
    check(collapsed != RMGUI_DOCK_NONE && grand != RMGUI_DOCK_NONE,
          "nested source has parent and grandparent");
    check(rmgui_dock_move_group(&d, 4, 1, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
          rmgui_dock_node(&d, window(1).group, &group) == 0 &&
          group.count == 3 && group.ids[0] == 1 &&
          group.ids[1] == 4 && group.ids[2] == 6 && group.active == 2 &&
          !d.nodes[collapsed].used &&
          d.nodes[window(5).group].parent == grand &&
          d.nodes[grand].used &&
          window(3).group != window(5).group &&
          window(6).aspect_width == 1 && window(6).active,
          "nested source collapse keeps sibling attached and merged IDs active");
}

static void aspect_fit(void)
{
    rmgui_rect_t result = {9, 9, 9, 9};
    const rmgui_rect_t client = {10, 20, 300, 160};
    rmgui_dock_node_t group;
    reset_dock();
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0,
          "aspect fixture");
    layout(300, 200);
    check(rmgui_dock_node(&d, window(1).group, &group) == 0 &&
          group.strip.h == 18 && group.content.y == 18 &&
          window(1).tab.w == 0, "singleton title only, no tab");
    check(rmgui_dock_aspect(&d, 1, 3, 4) == 0 &&
          rmgui_dock_content_fit(&d, 1, client, &result) == 0 &&
          result.x == 100 && result.y == 20 &&
          result.w == 120 && result.h == 160, "portrait uses client viewport");
    check(rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
          rmgui_dock_aspect(&d, 2, 1, 1) == 0, "mixed aspect group");
    layout(300, 200);
    check(rmgui_dock_node(&d, window(1).group, &group) == 0 &&
          group.strip.h == 24 && group.content.y == 24 &&
          window(1).tab.w == 150 && window(2).tab.w == 150,
          "multi group tab only, no title row");
    check(rmgui_dock_content_fit(&d, 2, client, &result) == 0 &&
          result.x == 80 && result.y == 20 &&
          result.w == 160 && result.h == 160, "square uses own lock");
    check(rmgui_dock_activate(&d, 1) == 0 &&
          window(2).aspect_width == 1 && window(2).aspect_height == 1 &&
          rmgui_dock_activate(&d, 2) == 0 &&
          window(1).aspect_width == 3 && window(1).aspect_height == 4,
          "inactive locks survive activation");
    check(rmgui_dock_content_fit(&d, 1, (rmgui_rect_t){5, 7, 1, 1}, &result) == 0 &&
          result.w == 0 && result.h == 0 && result.x == 5 && result.y == 7,
          "tiny viewport cannot distort portrait");
    check(rmgui_dock_content_fit(&d, 1, (rmgui_rect_t){5, 7, 0, 10}, &result) == 0 &&
          result.w == 0 && result.h == 0 && result.y == 12,
          "zero-width viewport centered empty");
    check(rmgui_dock_aspect(&d, 1, UINT32_C(4000000000), UINT32_C(3000000000)) == 0 &&
          rmgui_dock_content_fit(&d, 1, client, &result) == 0 &&
          result.w == 212 && result.h == 159 &&
          result.x == 54 && result.y == 20,
          "large rational reduces before fitting without overflow");
    check(rmgui_dock_aspect(&d, 1, 3, 4) == 0, "restore portrait");
    snapshot_model();
    check(rmgui_dock_aspect(&d, 1, 1, 0) == -1 && same_model() &&
          rmgui_dock_aspect(&d, 99, 1, 1) == -1 && same_model(),
          "invalid ratio and ID leave model unchanged");
    result = (rmgui_rect_t){-7, 9, 11, 13};
    check(rmgui_dock_content_fit(&d, 1,
          (rmgui_rect_t){INT_MAX, 0, 3, 4}, &result) == -1 &&
          result.x == -7 && result.y == 9 && result.w == 11 &&
          result.h == 13, "invalid client leaves output unchanged");
    check(rmgui_dock_move(&d, 1, 0, RMGUI_DOCK_FLOAT, 0, FRAME) == 0 &&
          window(1).floating && window(1).aspect_width == 3 &&
          window(2).aspect_width == 1, "individual float preserves both locks");
    check(rmgui_dock_move(&d, 1, 2, RMGUI_DOCK_TAB,
                          RMGUI_DOCK_NONE, FRAME) == 0 &&
          !window(1).floating && window(1).group == window(2).group &&
          window(1).aspect_height == 4 && window(2).aspect_height == 1,
          "individual redock preserves mixed locks");
    check(rmgui_dock_aspect(&d, 1, 0, 0) == 0 &&
          rmgui_dock_content_fit(&d, 1, client, &result) == 0 &&
          result.x == client.x && result.y == client.y &&
          result.w == client.w && result.h == client.h,
          "unlock restores full client viewport");
    check(rmgui_dock_remove(&d, 2) == 0, "remove square tab");
    layout(300, 200);
    check(window(1).tab.w == 0 &&
          rmgui_dock_node(&d, window(1).group, &group) == 0 &&
          group.strip.h == 18, "multi to single restores title");
    check(rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
          window(2).aspect_width == 0 && window(2).aspect_height == 0,
          "removed lock does not leak on reused ID");
}

static void group_drag(void)
{
    rmgui_dock_preview_t p;
    rmgui_dock_node_t source, dest;
    reset_dock();
    check(rmgui_dock_add(&d, 1, 0, RMGUI_DOCK_TAB, 0, FRAME) == 0 &&
          rmgui_dock_add(&d, 2, 1, RMGUI_DOCK_TAB, 1, FRAME) == 0 &&
          rmgui_dock_add(&d, 3, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == 0,
          "group drag fixture");
    layout(400, 260);
    check(rmgui_dock_node(&d, window(1).group, &source) == 0 &&
          rmgui_dock_node(&d, window(3).group, &dest) == 0, "group drag geometry");
    check(rmgui_dock_drag_begin_group(&d, 1) == 0 &&
          rmgui_dock_drag_hover(&d, source.content.x + 1,
                                source.content.y + 1, &p) == -1 &&
          rmgui_dock_drag_commit(&d) == -1 &&
          window(1).group == window(2).group, "group self split preview refuses");
    check(rmgui_dock_drag_begin_group(&d, 1) == 0 &&
          rmgui_dock_drag_hover(&d, dest.strip.x + 4,
                                dest.strip.y + 2, &p) == 0 &&
          p.placement == RMGUI_DOCK_TAB && p.target == 3,
          "group drag previews destination");
    check(rmgui_dock_aspect(&d, 2, 1, 1) == 0, "intervening aspect mutation");
    snapshot_model();
    check(rmgui_dock_drag_commit(&d) == -1 &&
          same_tree() &&
          d.generation == before.generation &&
          window(1).group != window(3).group,
          "stale group preview leaves membership unchanged");
    check(rmgui_dock_drag_begin_group(&d, 1) == 0 &&
          rmgui_dock_drag_hover(&d, dest.strip.x + 4,
                                dest.strip.y + 2, &p) == 0 &&
          rmgui_dock_drag_commit(&d) == 0 &&
          window(1).group == window(3).group &&
          window(2).group == window(3).group &&
          window(2).active && window(2).aspect_width == 1,
          "group drag commit merges both members and retains aspect");
    layout(400, 260);
    check(rmgui_dock_drag_begin_group(&d, 3) == 0 &&
          rmgui_dock_drag_hover(&d, -100, -100, &p) == 0 &&
          p.placement == RMGUI_DOCK_FLOAT &&
          rmgui_dock_drag_commit(&d) == 0 &&
          d.root == RMGUI_DOCK_NONE &&
          window(1).floating && window(2).floating &&
          window(3).floating && window(2).active,
          "whole-group drag floats all ordered tabs");
    layout(400, 260);
    check(rmgui_dock_drag_begin_group(&d, 3) == 0 &&
          rmgui_dock_drag_hover(&d, 395, 255, &p) == 0 &&
          p.target == 0 && p.placement == RMGUI_DOCK_TAB &&
          rmgui_dock_drag_commit(&d) == 0 &&
          d.root == window(1).group &&
          window(2).group == window(3).group &&
          !window(1).floating && window(2).active &&
          window(2).aspect_width == 1,
          "whole-group drag redocks into blank root");
}

static void large_capacity(void)
{
    static rmgui_dock_node_t nodes[1];
    static uint64_t ids[1000], saved_ids[1000];
    static rmgui_dock_aspect_t aspects[1000];
    rmgui_dock_t model, saved;
    check(rmgui_dock_init(&model, nodes, 1, ids, 999, aspects, 1000) == -1,
          "short caller ID storage refused");
    check(rmgui_dock_init(&model, nodes, 1, ids, 1000, aspects, 1000) == 0,
          "large caller storage initialized");
    for (size_t i = 0; i < 1000; ++i)
        check(rmgui_dock_add(&model, i + 1, i ? 1 : 0, RMGUI_DOCK_TAB,
                             RMGUI_DOCK_NONE, FRAME) == 0, "1000 windows");
    check(model.window_count == 1000 && nodes[model.root].count == 1000,
          "window and tab indices exceed byte ceiling");
    saved = model;
    memcpy(saved_ids, ids, sizeof ids);
    check(rmgui_dock_add(&model, 1001, 1, RMGUI_DOCK_TAB, RMGUI_DOCK_NONE,
                         FRAME) == -1 && memcmp(&model, &saved, sizeof model) == 0 &&
          memcmp(ids, saved_ids, sizeof ids) == 0, "exhaustion preserves storage");
    check(rmgui_dock_move(&model, 1000, 1, RMGUI_DOCK_RIGHT, 0, FRAME) == -1 &&
          memcmp(ids, saved_ids, sizeof ids) == 0, "node exhaustion preserves tabs");
}

int main(int argc, char **argv)
{
    uint32_t h = 2166136261u;
    int i;
    large_capacity();
    placement_and_collapse();
    order_and_failure();
    drag_and_float();
    geometry();
    group_move();
    group_reparenting();
    aspect_fit();
    group_drag();
    if (failures) return 1;
    for (i = 0; i < TEST_NODES; ++i) {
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
