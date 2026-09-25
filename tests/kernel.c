#include "rmgui/rmgui.h"
#include <assert.h>
#include <stdio.h>
#include <limits.h>
#include <string.h>

static size_t load(rmgui_layout_t *k, const char *pkg, const char *kind) {
    const char *kinds[] = {kind}; size_t slot = 99;
    rmgui_package_manifest_t m = {pkg, "1.0.0", 1, kinds, 1, 0, 0};
    assert(rmgui_package_load(k, &m, &slot) == 0); return slot;
}

/*
 * #290 stack budget. rmgui_layout_arrange used to hold its rollback snapshot in two
 * locals (rmgui_layout_node_t[512] + rmgui_scroll_t[16] = 133 KB of frame), which is
 * more than the whole 64 KB stack an emscripten link hands the browser
 * client: every arranged frame wrote through the bottom of the stack and
 * the trap surfaced as "memory access out of bounds" inside the match
 * pump. Nothing about that is browser-specific except the stack size, so
 * the budget is asserted here, natively, from the deepest point of a real
 * arrange: the text-measure seam, which the kernel calls from inside
 * measure_text_leaf under arrange_node's recursion.
 */
#define ARRANGE_STACK_BUDGET 65536
static const char *g_arrange_stack_top;
static size_t g_arrange_stack_depth;

static int measure_stack_depth(void *ud, const char *text, int font_px,
                               int max_w, int *out_w, int *out_h) {
    char here;
    size_t depth = (size_t)(g_arrange_stack_top - &here);
    (void)ud; (void)max_w;
    if (depth > g_arrange_stack_depth) g_arrange_stack_depth = depth;
    *out_w = (int)strlen(text) * (font_px / 2 + 1);
    *out_h = font_px + 2;
    return 0;
}

static void test_arrange_stack_budget(void) {
    rmgui_layout_t k; rmgui_layout_node_t n; size_t slot, root, leaf; char base;
    rmgui_layout_init(&k); slot=load(&k,"org.test.stack","org.test.stack.window");
    rmgui_layout_set_text_measure(&k, measure_stack_depth, NULL);
    memset(&n,0,sizeof(n)); n.id=1; n.kind=RMGUI_LAYOUT_NODE_KIND_VBOX; n.first_child=1;
    n.next_sibling=-1; n.align=RMGUI_LAYOUT_ALIGN_STRETCH; n.overflow=RMGUI_LAYOUT_OVERFLOW_CLIP;
    assert(rmgui_layout_node_add(&k,slot,&n,&root)==0);
    memset(&n,0,sizeof(n)); n.id=2; n.kind=RMGUI_LAYOUT_NODE_KIND_TEXT; n.parent=0;
    n.first_child=-1; n.next_sibling=-1; n.text="arrange stack budget";
    n.font_px=12; n.overflow=RMGUI_LAYOUT_OVERFLOW_ELLIPSIS;
    assert(rmgui_layout_node_add(&k,slot,&n,&leaf)==0);
    g_arrange_stack_top = &base;
    g_arrange_stack_depth = 0;
    assert(rmgui_layout_arrange(&k,root,0,0,120,40)==0);
    assert(g_arrange_stack_depth > 0);
    printf("uk kernel: arrange stack depth %zu bytes (budget %d)\n",
           g_arrange_stack_depth, ARRANGE_STACK_BUDGET);
    assert(g_arrange_stack_depth < ARRANGE_STACK_BUDGET);
    rmgui_layout_set_text_measure(&k, NULL, NULL);
}

static void test_layout_determinism_and_hit(void) {
    rmgui_layout_t k; rmgui_layout_node_t n; rmgui_layout_node_t first[3]; size_t slot, root, a, b;
    rmgui_layout_init(&k); slot=load(&k,"org.test.layout","org.test.window");
    memset(&n,0,sizeof(n)); n.id=1; n.kind=RMGUI_LAYOUT_NODE_KIND_HBOX; n.first_child=1;
    n.next_sibling=-1; n.pad_l=3; n.pad_r=3; n.pad_t=2; n.pad_b=2; n.gap=5;
    n.align=RMGUI_LAYOUT_ALIGN_STRETCH; n.overflow=RMGUI_LAYOUT_OVERFLOW_CLIP;
    assert(rmgui_layout_node_add(&k,slot,&n,&root)==0);
    memset(&n,0,sizeof(n)); n.id=2; n.kind=RMGUI_LAYOUT_NODE_KIND_FIXED; n.parent=0; n.first_child=-1;
    n.next_sibling=2; n.preferred_w=20; n.preferred_h=10;
    assert(rmgui_layout_node_add(&k,slot,&n,&a)==0);
    n.id=3; n.next_sibling=-1; n.preferred_w=30;
    assert(rmgui_layout_node_add(&k,slot,&n,&b)==0);
    assert(root==0 && a==1 && b==2); assert(rmgui_layout_arrange(&k,root,7,9,101,30)==0);
    memcpy(first,k.nodes,sizeof(first));
    memset(&k.nodes[0].x,0,sizeof(int)*4); memset(&k.nodes[1].x,0,sizeof(int)*4); memset(&k.nodes[2].x,0,sizeof(int)*4);
    assert(rmgui_layout_arrange(&k,root,7,9,101,30)==0);
    assert(memcmp(first,k.nodes,sizeof(first))==0);
    assert(rmgui_layout_hit_test(&k,root,k.nodes[2].x,k.nodes[2].y)->id==3);
}

static void test_quota_recovery(void) {
    rmgui_layout_t k; size_t slot; rmgui_package_quota_t q={100001,0,0,0,0};
    rmgui_layout_init(&k); slot=load(&k,"org.test.quota","org.test.quota.window");
    assert(rmgui_package_charge(&k,slot,q)==-1); assert(k.packages[slot].state==RMGUI_PACKAGE_STATE_KILLED);
    assert(k.recovery_shell_operable==1);
}


static void test_registry_generation(void) {
    rmgui_layout_t k; size_t oldslot,newslot; uint64_t oldgen; rmgui_package_window_t *w;
    const char *kinds[]={"org.test.settings"};
    rmgui_package_manifest_t good={"org.test.operator","2.0.0",1,kinds,1,0,0};
    rmgui_package_manifest_t bad={"org.test.operator","2.0.0",99,kinds,1,0,0};
    rmgui_layout_init(&k); oldslot=load(&k,"org.test.operator","org.test.settings"); oldgen=k.packages[oldslot].generation;
    assert(rmgui_package_reload(&k,oldslot,&bad,&newslot)==-1); assert(k.packages[oldslot].state==RMGUI_PACKAGE_STATE_ACTIVE);
    assert(rmgui_package_reload(&k,oldslot,&good,&newslot)==0); assert(k.packages[newslot].generation>oldgen);
    assert(rmgui_package_window_create(&k,"org.test.settings",&w)==0); assert(w->provider_generation==oldgen);
    /* First registered generation owns the stable kind until old instances drain. */
    assert(rmgui_package_window_close(&k, w) == 0);
    assert(rmgui_package_unload(&k,oldslot)==0);
    assert(rmgui_package_window_create(&k,"org.test.settings",&w)==0); assert(w->provider_generation==k.packages[newslot].generation);
}

static void test_window_close_lifecycle(void) {
    rmgui_layout_t k;
    rmgui_layout_t foreign_kernel;
    rmgui_package_window_t *old_window;
    rmgui_package_window_t *reused;
    rmgui_package_window_t foreign;
    size_t old_slot;
    size_t new_slot;
    size_t retained_count;
    uint64_t old_id;
    uint64_t old_generation;
    const char *kinds[] = {"org.test.close.window"};
    rmgui_package_manifest_t next = {
        "org.test.close", "2.0.0", 1, kinds, 1, 0, 0
    };

    rmgui_layout_init(&k);
    rmgui_layout_init(&foreign_kernel);
    old_slot = load(&k, "org.test.close", kinds[0]);
    assert(rmgui_package_window_create(&k, kinds[0], &old_window) == 0);
    old_id = old_window->id;
    old_generation = old_window->provider_generation;
    retained_count = k.window_count;
    assert(k.packages[old_slot].used.windows == 1);

    foreign = *old_window;
    assert(rmgui_package_window_close(&k, &foreign) == -1);
    assert(rmgui_package_window_close(&foreign_kernel, old_window) == -1);
    assert(old_window->open && k.packages[old_slot].used.windows == 1);

    assert(rmgui_package_reload(&k, old_slot, &next, &new_slot) == 0);
    assert(k.packages[new_slot].generation != old_generation);
    assert(rmgui_package_window_close(&k, old_window) == 0);
    assert(!old_window->open && !old_window->recovery);
    assert(k.packages[old_slot].used.windows == 0);
    assert(k.packages[new_slot].used.windows == 0);
    assert(rmgui_package_window_close(&k, old_window) == -1);

    assert(rmgui_package_unload(&k, old_slot) == 0);
    assert(rmgui_package_window_create(&k, kinds[0], &reused) == 0);
    assert(reused == old_window);
    assert(reused->id != old_id && reused->open);
    assert(reused->provider_generation == k.packages[new_slot].generation);
    assert(k.window_count == retained_count);
    assert(k.packages[new_slot].used.windows == 1);
    assert(rmgui_package_window_close(&k, reused) == 0);
    assert(k.packages[new_slot].used.windows == 0);
}

static int rect_is(rmgui_rect_t r, int x, int y, int w, int h) {
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

static void chrome_fixture(rmgui_window_frame_decl_t *d) {
    memset(d, 0, sizeof(*d));
    d->desktop = (rmgui_rect_t){0, 0, 1280, 800};
    d->metrics.border = 2;
    d->metrics.frame_inner_inset = 1;
    d->metrics.title_h = 21;
    d->metrics.content_top = 23;
    d->metrics.close_w = 15;
    d->metrics.close_h = 15;
    d->metrics.close_right = 5;
    d->metrics.close_top = 5;
    d->metrics.close_face_inset = 1;
    d->metrics.card_margin = 8;
    d->metrics.card_close_hit = 32;
    d->metrics.card_close_face = 18;
    d->metrics.resize_grip = 12;
    d->metrics.resize_edge = 8;
    d->metrics.title_label_top = 5;
    d->metrics.font_h = 14;
    d->metrics.taskbar_y = 0;
    d->metrics.taskbar_h = 16;
    d->metrics.taskbar_first_x = 24;
    d->metrics.taskbar_gap = 2;
    d->metrics.taskbar_label_pad_x = 4;
    d->metrics.clock_w = 72;
    d->metrics.clock_right_pad = 10;
    d->metrics.clock_label_w = 56;
    d->metrics.start_orb = (rmgui_rect_t){6, 1, 14, 14};
    d->metrics.cursor_w = 12;
    d->metrics.cursor_h = 18;
    d->window_count = 2;
    d->taskbar_count = 2;
    d->cursor_x = 77;
    d->cursor_y = 88;
    d->windows[0].frame = (rmgui_rect_t){8, 16, 964, 761};
    d->windows[0].title_label_w = 28;
    d->windows[0].taskbar_desired_w = 38;
    d->windows[0].taskbar_min_w = 30;
    d->windows[0].min_content_w = 320;
    d->windows[0].min_content_h = 240;
    d->windows[1] = d->windows[0];
    d->windows[1].frame = (rmgui_rect_t){992, 16, 280, 761};
    d->windows[1].title_label_w = 70;
    d->windows[1].taskbar_desired_w = 60;
}

static void test_chrome_catalog(void) {
    rmgui_window_frame_decl_t d;
    rmgui_window_frame_catalog_t c;
    rmgui_window_frame_catalog_t before;
    chrome_fixture(&d);
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(c.window_count == 2 && c.taskbar_count == 2);
    assert(rect_is(c.desktop_fill, 0, 0, 1280, 800));
    assert(rect_is(c.taskbar, 0, 0, 1280, 16));
    assert(rect_is(c.start_orb, 6, 1, 14, 14));
    assert(rect_is(c.clock_cell, 1198, 0, 72, 16));
    assert(rect_is(c.clock_label, 1206, 1, 56, 14));
    assert(rect_is(c.clock_separator, 1196, 0, 2, 16));
    assert(rect_is(c.cursor, 77, 88, 12, 18));
    assert(rect_is(c.taskbar_cells[0], 24, 0, 38, 16));
    assert(rect_is(c.taskbar_labels[0], 28, 1, 30, 14));
    assert(rect_is(c.taskbar_separators[0], 62, 0, 2, 16));
    assert(rect_is(c.taskbar_cells[1], 64, 0, 60, 16));
    assert(rect_is(c.taskbar_labels[1], 68, 1, 52, 14));
    assert(rect_is(c.taskbar_separators[1], 124, 0, 2, 16));
    assert(rect_is(c.windows[0].frame, 8, 16, 964, 761));
    assert(rect_is(c.windows[0].frame_inner, 9, 17, 962, 759));
    assert(rect_is(c.windows[0].title, 10, 18, 960, 21));
    assert(rect_is(c.windows[0].drag_handle, 10, 18, 960, 21));
    assert(rect_is(c.windows[0].title_label, 476, 21, 28, 14));
    assert(rect_is(c.windows[0].content, 10, 39, 960, 736));
    assert(rect_is(c.windows[0].close_button, 952, 21, 15, 15));
    assert(rect_is(c.windows[0].close_face, 953, 22, 13, 13));
    assert(rect_is(c.windows[0].resize_lt, 8, 16, 12, 12));
    assert(rect_is(c.windows[0].resize_rt, 960, 16, 12, 12));
    assert(rect_is(c.windows[0].resize_lb, 8, 765, 12, 12));
    assert(rect_is(c.windows[0].resize_rb, 960, 765, 12, 12));
    assert(rect_is(c.windows[0].resize_l, 8, 16, 8, 761));
    assert(rect_is(c.windows[0].resize_t, 8, 16, 964, 8));
    assert(rect_is(c.windows[0].resize_r, 964, 16, 8, 761));
    assert(rect_is(c.windows[0].resize_b, 8, 769, 964, 8));
    assert(c.windows[0].min_frame_w == 324);
    assert(c.windows[0].min_frame_h == 265);

    d.windows[1].chrome_kind = 1;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(rect_is(c.windows[1].frame, 992, 16, 280, 761));
    assert(rect_is(c.windows[1].frame_inner, 992, 16, 280, 761));
    assert(rect_is(c.windows[1].content, 992, 16, 280, 761));
    /* Card controls stay in the authored title band, not a second fitted
     * page floating inside the retained content rectangle. */
    assert(c.windows[1].close_button.y >= 16 + 15 * 761 / 500);
    assert(c.windows[1].close_button.y + c.windows[1].close_button.h <=
           16 + (55 * 761 + 250) / 500);
    assert(c.windows[1].close_face.x >= c.windows[1].close_button.x);
    assert(c.windows[1].close_face.y >= c.windows[1].close_button.y);
    assert(c.windows[1].close_face.x + c.windows[1].close_face.w <=
           c.windows[1].close_button.x + c.windows[1].close_button.w);
    assert(c.windows[1].close_face.y + c.windows[1].close_face.h <=
           c.windows[1].close_button.y + c.windows[1].close_button.h);
    assert(c.windows[1].drag_handle.x + c.windows[1].drag_handle.w <=
           c.windows[1].close_button.x);
    assert(c.windows[1].card_radius == 12);
    assert(c.windows[1].min_frame_w == 320);
    assert(c.windows[1].min_frame_h == 240);
    d.windows[1].chrome_kind = 0;

    /* Width pressure uses the shell's deterministic left-to-right
     * proportional shrink while the clock cell remains immovable. */
    d.windows[0].taskbar_desired_w = 1000;
    d.windows[1].taskbar_desired_w = 600;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(rect_is(c.taskbar_cells[0], 24, 0, 785, 16));
    assert(rect_is(c.taskbar_cells[1], 811, 0, 385, 16));
    assert(c.taskbar_cells[1].x + c.taskbar_cells[1].w +
               d.metrics.taskbar_gap == c.clock_cell.x);
    assert(c.clock_cell.x == 1198 && c.clock_cell.w == 72);

    /* A saturated middle cell pins the historical remainder ownership:
     * cells before it receive the earlier ceiling division. */
    d.window_count = 3;
    d.taskbar_count = 3;
    d.windows[0].taskbar_desired_w = 1000;
    d.windows[1].taskbar_desired_w = 30;
    d.windows[2] = d.windows[1];
    d.windows[2].taskbar_desired_w = 600;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(rect_is(c.taskbar_cells[0], 24, 0, 846, 16));
    assert(rect_is(c.taskbar_cells[1], 872, 0, 30, 16));
    assert(rect_is(c.taskbar_cells[2], 904, 0, 292, 16));
    assert(c.taskbar_cells[2].x + c.taskbar_cells[2].w +
               d.metrics.taskbar_gap == c.clock_cell.x);

    /* Failed declarations are transactional: no partial catalog escapes. */
    memset(&c, 0xA5, sizeof(c));
    before = c;
    d.metrics.close_w = 0;
    assert(rmgui_window_frame_catalog(&d, &c) == -1);
    assert(memcmp(&c, &before, sizeof(c)) == 0);
    chrome_fixture(&d);
    d.desktop.x = INT_MAX;
    d.desktop.w = 1;
    assert(rmgui_window_frame_catalog(&d, &c) == -1);
    assert(memcmp(&c, &before, sizeof(c)) == 0);
    assert(rmgui_window_frame_catalog(NULL, &c) == -1);
}

static void test_manifest_window_constraints(void) {
    rmgui_layout_t k; size_t slot; rmgui_package_window_t *w;
    const char *kinds[] = {"org.test.constrained", "org.test.plain"};
    rmgui_package_manifest_window_t cons[] = {
        {.kind_id="org.test.constrained",
         .default_w=320,.default_h=200,.min_w=100,.min_h=50,
         .max_w=640,.max_h=480},
        {.kind_id="org.test.plain"},
    };
    rmgui_package_manifest_t good = {"org.test.operator", "1.0.0", 1, kinds, 2, cons, 2};
    rmgui_package_manifest_t bad; rmgui_package_window_kind_t before;
    rmgui_package_manifest_window_t c_partial[] = {
        {.kind_id="org.test.constrained",
         .default_w=320,.min_w=100,.min_h=50,.max_w=640,.max_h=480}};
    rmgui_package_manifest_window_t c_order[] = {
        {.kind_id="org.test.constrained",
         .default_w=100,.default_h=200,.min_w=320,.min_h=50,
         .max_w=640,.max_h=480}};
    rmgui_package_manifest_window_t c_unknown[] = {
        {.kind_id="org.test.nope",
         .default_w=320,.default_h=200,.min_w=100,.min_h=50,
         .max_w=640,.max_h=480}};
    rmgui_package_manifest_window_t c_dupe[] = {
        {.kind_id="org.test.constrained",
         .default_w=320,.default_h=200,.min_w=100,.min_h=50,
         .max_w=640,.max_h=480},
        {.kind_id="org.test.constrained",
         .default_w=400,.default_h=300,.min_w=200,.min_h=100,
         .max_w=800,.max_h=600},
    };

    rmgui_layout_init(&k);
    assert(rmgui_package_load(&k, &good, &slot) == 0);
    assert(k.kind_count == 2);
    /* Valid constraints propagate to the registered kind. */
    assert(k.kinds[0].default_w == 320 && k.kinds[0].default_h == 200);
    assert(k.kinds[0].min_w == 100 && k.kinds[0].min_h == 50);
    assert(k.kinds[0].max_w == 640 && k.kinds[0].max_h == 480);
    /* A zero constraint entry leaves the kind dimensions at zero. */
    assert(k.kinds[1].default_w == 0 && k.kinds[1].default_h == 0);
    assert(k.kinds[1].min_w == 0 && k.kinds[1].min_h == 0);
    assert(k.kinds[1].max_w == 0 && k.kinds[1].max_h == 0);
    /* Window geometry initializes from the matched kind's defaults. */
    assert(rmgui_package_window_create(&k, "org.test.constrained", &w) == 0);
    assert(w->w == 320 && w->h == 200 && w->x == 0 && w->y == 0);
    /* A kind with no default keeps the zero-value fallback. */
    assert(rmgui_package_window_create(&k, "org.test.plain", &w) == 0);
    assert(w->w == 0 && w->h == 0);

    /* Malformed constraints are rejected transactionally. */
    before = k.kinds[0];
    bad = good; bad.window_constraints = c_partial; bad.window_constraint_count = 1;
    assert(rmgui_package_load(&k, &bad, &slot) == -1);
    bad = good; bad.window_constraints = c_order; bad.window_constraint_count = 1;
    assert(rmgui_package_load(&k, &bad, &slot) == -1);
    bad = good; bad.window_constraints = c_unknown; bad.window_constraint_count = 1;
    assert(rmgui_package_load(&k, &bad, &slot) == -1);
    bad = good; bad.window_constraints = c_dupe; bad.window_constraint_count = 2;
    assert(rmgui_package_load(&k, &bad, &slot) == -1);
    /* No partial registration escapes a rejected manifest. */
    assert(k.kind_count == 2);
    assert(k.kinds[0].default_w == before.default_w &&
           k.kinds[0].default_h == before.default_h &&
           k.kinds[0].min_w == before.min_w && k.kinds[0].max_h == before.max_h);
    assert(rmgui_package_window_create(&k, "org.test.constrained", &w) == 0);
    assert(w->w == 320 && w->h == 200);
}

static void test_package_disable_enable_transaction(void) {
    rmgui_layout_t k;
    rmgui_package_window_t *first;
    rmgui_package_window_t *second;
    size_t slot = 99;
    uint64_t disabled_generation;
    const char *kinds[] = {"org.test.toggle.window"};
    const char *wrong_kinds[] = {"org.test.wrong.window"};
    const rmgui_package_manifest_window_t v1_window[] = {
        {.kind_id="org.test.toggle.window",
         .default_w=320,.default_h=200,.min_w=160,.min_h=100,
         .max_w=640,.max_h=400}
    };
    const rmgui_package_manifest_window_t v2_window[] = {
        {.kind_id="org.test.toggle.window",
         .default_w=480,.default_h=300,.min_w=240,.min_h=150,
         .max_w=960,.max_h=600}
    };
    rmgui_package_manifest_t v1 = {
        "org.test.toggle", "1.0.0", 1, kinds, 1, v1_window, 1
    };
    rmgui_package_manifest_t v2 = {
        "org.test.toggle", "2.0.0", 1, kinds, 1, v2_window, 1
    };
    rmgui_package_manifest_t wrong = {
        "org.test.other", "2.0.0", 1, wrong_kinds, 1, 0, 0
    };
    rmgui_layout_init(&k);
    assert(rmgui_package_load(&k, &v1, &slot) == 0);
    assert(rmgui_package_window_create(&k, kinds[0], &first) == 0);
    disabled_generation = k.packages[slot].generation;
    assert(rmgui_package_is_enabled(&k, slot));
    assert(rmgui_package_window_kind_is_enabled(&k, kinds[0]));

    assert(rmgui_package_disable(&k, slot) == 0);
    assert(rmgui_package_disable(&k, slot) == 0);
    assert(k.packages[slot].state == RMGUI_PACKAGE_STATE_DISABLED);
    assert(!first->open && first->recovery);
    assert(k.packages[slot].used.windows == 0);
    assert(!rmgui_package_is_enabled(&k, slot));
    assert(!rmgui_package_window_kind_is_enabled(&k, kinds[0]));
    assert(rmgui_package_window_create(&k, kinds[0], &second) == -1);
    assert(k.packages[slot].state == RMGUI_PACKAGE_STATE_DISABLED);

    /* A bad replacement cannot disturb the disabled provider. */
    assert(rmgui_package_enable(&k, slot, &wrong) == -1);
    assert(k.packages[slot].state == RMGUI_PACKAGE_STATE_DISABLED);
    assert(k.packages[slot].generation == disabled_generation);
    assert(k.kind_count == 1 && k.kinds[0].default_w == 320);

    assert(rmgui_package_enable(&k, slot, &v2) == 0);
    assert(k.packages[slot].state == RMGUI_PACKAGE_STATE_ACTIVE);
    assert(k.packages[slot].generation > disabled_generation);
    assert(k.kind_count == 1 && k.kinds[0].default_w == 480);
    assert(rmgui_package_is_enabled(&k, slot));
    assert(rmgui_package_window_kind_is_enabled(&k, kinds[0]));
    assert(rmgui_package_window_create(&k, kinds[0], &second) == 0);
    assert(second->w == 480 && second->h == 300);
}

int main(void) {
    test_layout_determinism_and_hit();
    test_quota_recovery();
    test_registry_generation();
    test_manifest_window_constraints();
    test_window_close_lifecycle();
    test_package_disable_enable_transaction();
    test_chrome_catalog();
    test_arrange_stack_budget();
    puts("uk kernel: all tests passed"); return 0;
}
