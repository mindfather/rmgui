/* kernel.c - the layout kernel's contracts: building, arrangement,
 * incremental re-arrangement, scroll viewports, overlays, focus, stack depth,
 * and the window_frame chrome catalog. */
#include "rmgui/rmgui.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* This consumer chooses its own record and scratch capacities. */
enum { TEST_NODES = 512, TEST_SCROLLS = 32 };
static RMGUI_LAYOUT_STORAGE(storage, TEST_NODES, 64, TEST_SCROLLS, 32, 32768, 32768, 128);
static rmgui_layout_t g_k;
static unsigned g_measures;
static uintptr_t g_stack_top;
static size_t g_stack_depth;

/* Fixed-pitch fake font: every byte is px/2+1 wide, a line is px+2 tall;
 * max_w > 0 wraps into ceil(w / max_w) lines. */
static int fake_measure(const void *ud, const char *text, int px, int max_w, int *w, int *h)
{
#if defined(__GNUC__) && !defined(__wasm__)
    /* ASan may move automatic objects to a fake stack; measure real frames. */
    uintptr_t here = (uintptr_t)__builtin_frame_address(0);
#else
    char marker;
    uintptr_t here = (uintptr_t)&marker;
#endif
    size_t depth = !g_stack_top ? 0 :
        (size_t)(g_stack_top > here ? g_stack_top - here : here - g_stack_top);
    int width = (int)strlen(text) * (px / 2 + 1), lines = 1;
    (void)ud;
    if (depth > g_stack_depth)
        g_stack_depth = depth;
    g_measures++;
    if (max_w > 0 && width > max_w) {
        lines = (width + max_w - 1) / max_w;
        width = max_w;
    }
    *w = width;
    *h = lines * (px + 2);
    return 0;
}

static rmgui_layout_node_t decl(uint64_t id, rmgui_layout_node_kind_t kind)
{
    rmgui_layout_node_t n;
    memset(&n, 0, sizeof n);
    n.id = id;
    n.kind = kind;
    return n;
}

static rmgui_layout_node_t fixed(uint64_t id, int w, int h)
{
    rmgui_layout_node_t n = decl(id, RMGUI_LAYOUT_NODE_KIND_FIXED);
    n.preferred_w = w;
    n.preferred_h = h;
    return n;
}

static size_t add(int parent, const rmgui_layout_node_t *n)
{
    size_t index = 9999;
    if (parent < 0)
        assert(rmgui_layout_add_root(&g_k, n, &index) == 0);
    else
        assert(rmgui_layout_add_child(&g_k, (size_t)parent, n, &index) == 0);
    return index;
}

static rmgui_rect_t rect_of(size_t index)
{
    const rmgui_layout_snapshot_node_t *s = rmgui_layout_snapshot_node(&g_k, index);
    assert(s != NULL);
    return s->rect;
}

static int damage_has_pixel(const rmgui_layout_t *k, int x, int y)
{
    for (size_t i = 0; i < k->damage_count; ++i) {
        rmgui_rect_t hit = rmgui_rect_intersect(k->damage[i], (rmgui_rect_t){x, y, 1, 1});
        if (hit.w && hit.h)
            return 1;
    }
    return 0;
}

static int rect_is(rmgui_rect_t r, int x, int y, int w, int h);

static void fresh(void)
{
    assert(rmgui_layout_init(&g_k, &storage.storage) == 0);
    rmgui_layout_set_text_measure(&g_k, fake_measure, NULL);
    g_measures = 0;
}

static void test_layout_determinism_and_hit(void)
{
    rmgui_layout_node_t n;
    const rmgui_layout_snapshot_t *s;
    rmgui_layout_snapshot_t first;
    rmgui_layout_snapshot_node_t first_nodes[3];
    uint32_t first_paint[3];
    size_t root, a, b, hit;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_HBOX);
    n.pad_l = n.pad_r = 3; n.pad_t = n.pad_b = 2; n.gap = 5;
    n.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    root = add(-1, &n);
    n = fixed(2, 20, 10); a = add((int)root, &n);
    n = fixed(3, 30, 10); b = add((int)root, &n);
    assert(root == 0 && a == 1 && b == 2);
    assert(rmgui_layout_snapshot(&g_k) == NULL);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){7, 9, 101, 30}) == 0);
    assert(rect_is(rect_of(root), 7, 9, 101, 30));
    assert(rect_is(rect_of(a), 10, 11, 20, 26));
    assert(rect_is(rect_of(b), 35, 11, 30, 26));
    s = rmgui_layout_snapshot(&g_k);
    assert(s->node_count == 3 && s->paint_count == 3 && s->root == root);
    first = *s;
    memcpy(first_nodes, s->nodes, sizeof first_nodes);
    memcpy(first_paint, s->paint_order, sizeof first_paint);
    /* Nothing changed: no new generation, identical publication. */
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){7, 9, 101, 30}) == 0);
    assert(rmgui_layout_snapshot(&g_k)->generation == first.generation);
    assert(memcmp(rmgui_layout_snapshot(&g_k)->nodes, first_nodes,
                  sizeof first_nodes) == 0);
    assert(memcmp(rmgui_layout_snapshot(&g_k)->paint_order, first_paint, sizeof first_paint) == 0);
    /* A new box publishes a new generation. */
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){7, 9, 111, 30}) == 0);
    assert(rmgui_layout_snapshot(&g_k)->generation == first.generation + 1);
    assert(rect_is(rect_of(b), 35, 11, 30, 26));
    assert(rmgui_layout_hit_test(&g_k, 36, 12, &hit) == 0 && hit == b);
    assert(rmgui_layout_hit_test(&g_k, 8, 10, &hit) == 0 && hit == root);
    assert(rmgui_layout_hit_test(&g_k, 500, 10, &hit) == -1);
}

static void test_build_refusals(void)
{
    rmgui_layout_node_t n, got;
    rmgui_layout_links_t links;
    rmgui_layout_grid_t grid;
    uint32_t handle;
    size_t root, leaf, scroll, index, i;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_VBOX);
    root = add(-1, &n);
    n = fixed(2, 5, 5); n.mar_l = -3; n.text = "t"; n.corner_radius = 99;
    leaf = add((int)root, &n);
    assert(rmgui_layout_node_get(&g_k, leaf, &got) == 0);
    assert(got.id == 2 && got.preferred_w == 5 && got.mar_l == -3 && got.corner_radius == 64);
    links = rmgui_layout_links(&g_k, leaf);
    assert(links.parent == (int)root && links.first_child == -1 && links.next_sibling == -1);
    assert(rmgui_layout_find(&g_k, 2, &index) == 0 && index == leaf);
    assert(rmgui_layout_find(&g_k, 77, &index) == -1);

    n = fixed(3, 1, 1);
    assert(rmgui_layout_add_child(&g_k, leaf, &n, &index) == -1);     /* leaf parent */
    n = fixed(2, 1, 1);
    assert(rmgui_layout_add_child(&g_k, root, &n, &index) == -1);     /* duplicate id */
    n = fixed(0, 1, 1);
    assert(rmgui_layout_add_child(&g_k, root, &n, &index) == -1);     /* id 0 */
    n = fixed(3, 1, 1); n.pad_l = INT16_MAX + 1;
    assert(rmgui_layout_add_child(&g_k, root, &n, &index) == -1);     /* inset range */
    n = decl(3, RMGUI_LAYOUT_NODE_KIND_GRID);
    assert(rmgui_layout_add_child(&g_k, root, &n, &index) == -1);     /* grid without handle */
    assert(rmgui_layout_node_get(&g_k, 2, &got) == -1);              /* nothing was added */
    assert(rmgui_layout_find(&g_k, 3, &index) == -1);

    memset(&grid, 0, sizeof grid);
    grid.column_count = 1;
    const rmgui_layout_grid_column_t invalid_column = {RMGUI_LAYOUT_GRID_COLUMN_KIND_FLEXIBLE, -1};
    grid.columns = &invalid_column;
    assert(rmgui_layout_grid_declare(&g_k, &grid, &handle) == -1);

    n = decl(3, RMGUI_LAYOUT_NODE_KIND_SCROLL);
    scroll = add((int)root, &n);
    n = fixed(4, 1, 1);
    add((int)scroll, &n);
    n = fixed(5, 1, 1);
    assert(rmgui_layout_add_child(&g_k, scroll, &n, &index) == -1);   /* second scroll child */

    n = fixed(2, 9, 9);
    assert(rmgui_layout_update(&g_k, leaf, &n) == 0);
    assert(rmgui_layout_node_get(&g_k, leaf, &got) == 0 && got.preferred_w == 9);
    n.kind = RMGUI_LAYOUT_NODE_KIND_SPACER;
    assert(rmgui_layout_update(&g_k, leaf, &n) == -1);                /* kind is fixed */
    n = fixed(5, 9, 9);
    assert(rmgui_layout_update(&g_k, leaf, &n) == -1);                /* id is fixed */

    rmgui_layout_reset(&g_k);                                          /* node cap + id index */
    for (i = 0; i < TEST_NODES; ++i) {
        n = fixed((uint64_t)(i * 7919u + 1u), 1, 1);
        assert(rmgui_layout_add_root(&g_k, &n, &index) == 0 && index == i);
    }
    n = fixed(UINT64_MAX, 1, 1);
    assert(rmgui_layout_add_root(&g_k, &n, &index) == -1);
    for (i = 0; i < TEST_NODES; ++i)
        assert(rmgui_layout_find(&g_k, (uint64_t)(i * 7919u + 1u), &index) == 0 && index == i);
}

/* Scroll content: VBOX of `rows` 20-px FIXED rows under a SCROLL node that
 * takes the rest of a VBOX root. Returns the first row's index. */
static size_t scroll_fixture(rmgui_scroll_visibility_t bar, uint32_t *handle, size_t *view,
                             int rows)
{
    rmgui_layout_node_t n;
    rmgui_scroll_t sd;
    size_t root, content, first = 0;
    int i;
    fresh();
    memset(&sd, 0, sizeof sd);
    sd.axes = RMGUI_SCROLL_AXES_Y;
    sd.scrollbar = bar;
    assert(rmgui_layout_scroll_declare(&g_k, 42, &sd, handle) == 0);
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    root = add(-1, &n);
    n = fixed(2, 0, 10);
    add((int)root, &n);
    n = decl(3, RMGUI_LAYOUT_NODE_KIND_SCROLL);
    n.flex = 1;
    n.scroll = *handle;
    *view = add((int)root, &n);
    n = decl(4, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    content = add((int)*view, &n);
    for (i = 0; i < rows; ++i) {
        size_t r;
        n = fixed(10 + (uint64_t)i, 0, 20);
        r = add((int)content, &n);
        if (i == 0)
            first = r;
    }
    return first;
}

/* An offset change re-arranges the viewport although no declaration and no
 * ancestor changed. */
static void test_scroll_offset_rearranges(void)
{
    uint32_t handle;
    size_t view, row = scroll_fixture(RMGUI_SCROLL_VISIBILITY_AUTOMATIC, &handle, &view, 10);
    rmgui_scroll_t *s;
    uint64_t generation;
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 100, 110}) == 0);
    assert(rect_of(row).y == 10);
    assert(rmgui_layout_snapshot_node(&g_k, row)->visible);
    generation = rmgui_layout_snapshot(&g_k)->generation;
    s = rmgui_layout_scroll_state(&g_k, handle);
    assert(s != NULL && s->content_h == 200 && s->viewport_h == 100);
    s->offset_y = 40;
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 100, 110}) == 0);
    assert(rmgui_layout_snapshot(&g_k)->generation == generation + 1);
    assert(rect_of(row).y == 10 - 40);
    assert(rect_is(rect_of(view), 0, 10, 100, 100));
    assert(!rmgui_layout_snapshot_node(&g_k, row)->visible);
    /* The cover of a scrolled row may extend above the viewport, but
     * cannot reach the unchanged header pixel beyond the content width. */
    assert(!damage_has_pixel(&g_k, 99, 1));
    s->offset_y = 1000;                                                /* clamped */
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 100, 110}) == 0);
    assert(s->offset_y == 100 && rect_of(row).y == 10 - 100);
}

/* A hidden scrollbar hides the bar, not the scrolling. */
static void test_scroll_hidden_bar_keeps_offset(void)
{
    uint32_t handle;
    size_t view, row = scroll_fixture(RMGUI_SCROLL_VISIBILITY_HIDDEN, &handle, &view, 10);
    rmgui_scroll_t *s;
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 100, 110}) == 0);
    s = rmgui_layout_scroll_state(&g_k, handle);
    s->offset_y = 40;
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 100, 110}) == 0);
    assert(s->offset_y == 40 && rect_of(row).y == 10 - 40);
    assert(s->viewport_w == 100 && s->vertical.track.w == 0);
    assert(rect_of(row).w == 100);
}

/* Content whose height depends on width is measured at the width it is
 * arranged at (after the vertical bar), so its bottom stays reachable. */
static void test_scroll_content_measured_after_bar(void)
{
    static const char text[] =
        "0123456789012345678901234567890123456789012345678901234567890123456789"
        "012345678901234567890123456789";
    rmgui_layout_node_t n;
    rmgui_scroll_t sd, *s;
    uint32_t handle;
    size_t view, leaf;
    rmgui_rect_t r;
    fresh();
    memset(&sd, 0, sizeof sd);
    sd.axes = RMGUI_SCROLL_AXES_Y;
    sd.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
    assert(rmgui_layout_scroll_declare(&g_k, 7, &sd, &handle) == 0);
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_SCROLL);
    n.scroll = handle;
    view = add(-1, &n);
    n = decl(2, RMGUI_LAYOUT_NODE_KIND_TEXT);
    n.text = text; n.font_px = 12; n.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    leaf = add((int)view, &n);
    assert(rmgui_layout_arrange(&g_k, view, (rmgui_rect_t){0, 0, 140, 50}) == 0);
    s = rmgui_layout_scroll_state(&g_k, handle);
    assert(s->viewport_w == 140 - RMGUI_SCROLL_BAR_WIDTH);
    r = rect_of(leaf);
    assert(r.w == 126 && r.h == 6 * 14 && s->content_h == r.h);
    assert(rmgui_layout_snapshot_node(&g_k, leaf)->flow_w == 126);
    s->offset_y = INT_MAX;
    assert(rmgui_layout_arrange(&g_k, view, (rmgui_rect_t){0, 0, 140, 50}) == 0);
    r = rect_of(leaf);
    assert(s->offset_y == 84 - 50 && r.y + r.h == 50);
}

/* A scroll node whose content is hidden lays out an empty viewport: no
 * content, offsets 0, no bar or thumb left over from the last content. */
static void test_scroll_hidden_content_empties_viewport(void)
{
    uint32_t handle;
    size_t view, content;
    rmgui_layout_node_t n;
    rmgui_scroll_t *s;
    const rmgui_layout_snapshot_node_t *out;
    scroll_fixture(RMGUI_SCROLL_VISIBILITY_AUTOMATIC, &handle, &view, 10);
    assert(rmgui_layout_find(&g_k, 4, &content) == 0);
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 100, 110}) == 0);
    s = rmgui_layout_scroll_state(&g_k, handle);
    s->offset_y = 40;
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 100, 110}) == 0);
    assert(s->offset_y == 40 && s->vertical.track.w > 0 &&
           s->vertical.thumb.h > 0);
    n = decl(4, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    n.hidden = 1;
    assert(rmgui_layout_update(&g_k, content, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 100, 110}) == 0);
    assert(s->content_w == 0 && s->content_h == 0);
    assert(s->viewport_w == 100 && s->viewport_h == 100);
    assert(s->offset_x == 0 && s->offset_y == 0);
    assert(s->vertical.track.w == 0 && s->vertical.track.h == 0 &&
           s->vertical.thumb.w == 0 && s->vertical.thumb.h == 0 &&
           s->horizontal.track.w == 0 && s->horizontal.thumb.w == 0);
    out = rmgui_layout_snapshot_node(&g_k, view);
    assert(out->content_h == 0 && out->viewport_w == 100 && out->viewport_h == 100);
}

/* 60 bytes at font_px 12: 420 px on one line under fake_measure. */
static const char g_long_line[] =
    "012345678901234567890123456789012345678901234567890123456789";

/* A SCROLL root on `axes` whose content is either a WRAP text leaf or an
 * HBOX of two flex children: that text (its basis is its natural width)
 * and a basis-0 spacer. Returns the content node. */
static size_t scroll_x_fixture(rmgui_scroll_axes_t axes, int flex_row, uint32_t *handle)
{
    rmgui_layout_node_t n;
    rmgui_scroll_t sd;
    size_t view, content = 0;
    fresh();
    memset(&sd, 0, sizeof sd);
    sd.axes = axes;
    sd.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    assert(rmgui_layout_scroll_declare(&g_k, 11, &sd, handle) == 0);
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_SCROLL);
    n.scroll = *handle;
    n.overflow = axes == RMGUI_SCROLL_AXES_X ? RMGUI_LAYOUT_OVERFLOW_SCROLL_X
                                             : RMGUI_LAYOUT_OVERFLOW_SCROLL_BOTH;
    view = add(-1, &n);
    if (flex_row) {
        n = decl(3, RMGUI_LAYOUT_NODE_KIND_HBOX);
        content = add((int)view, &n);
    }
    n = decl(2, RMGUI_LAYOUT_NODE_KIND_TEXT);
    n.text = g_long_line; n.font_px = 12; n.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (!flex_row)
        return add((int)view, &n);
    n.flex = 1;
    add((int)content, &n);
    n = decl(4, RMGUI_LAYOUT_NODE_KIND_SPACER);
    n.flex = 1;
    add((int)content, &n);
    return content;
}

/* A horizontal gutter is real geometry and a pointer capture changes the
 * content displacement, not just the painted thumb. */
static void test_scroll_x_bar_drag(void)
{
    uint32_t handle;
    size_t content = scroll_x_fixture(RMGUI_SCROLL_AXES_X, 0, &handle);
    rmgui_scroll_t *s;
    rmgui_input_t input = {0};
    rmgui_input_result_t result;
    int start;
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){5, 0, 200, 100}) == 0);
    s = rmgui_layout_scroll_state(&g_k, handle);
    assert(rect_is(s->horizontal.track, 5, 86, 200, 14));
    assert(s->horizontal.thumb.x == 5 && s->horizontal.thumb.w > 0 &&
           s->horizontal.thumb.w < 200);
    assert(s->vertical.track.w == 0 && s->viewport_h == 86);
    start = s->horizontal.thumb.x + s->horizontal.thumb.w / 2;
    input.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    input.u.pointer.x = start;
    input.u.pointer.y = 92;
    result = rmgui_scroll_input(s, &input);
    assert(result.consumed && result.captured && s->horizontal.dragging);
    input.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
    input.u.pointer.x = start + 50;
    result = rmgui_scroll_input(s, &input);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE && result.repaint &&
           s->offset_x > 0 && s->offset_y == 0 &&
           s->horizontal.thumb.x > 5);
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){5, 0, 200, 100}) == 0);
    assert(rect_of(content).x == 5 - s->offset_x);
    input.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_scroll_input(s, &input).consumed && !s->horizontal.dragging);
}

static void test_scroll_thumb_preserves_offset(void)
{
    static const int cases[][2] = {
        {7704, 7303}, {7704, 5000}, {1000, 1}, {1000, 599},
        {7704, 0}, {7704, 7304}
    };
    rmgui_scroll_t s;
    rmgui_input_t input = {0};
    rmgui_input_result_t result;
    size_t i;
    int start;

    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        s = (rmgui_scroll_t){.axes = RMGUI_SCROLL_AXES_Y,
                            .scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS,
                            .scale_percent = 100};
        rmgui_scroll_layout(&s, 100, cases[i][0], (rmgui_rect_t){0, 0, 100, 400});
        assert(rmgui_scroll_set_offset(&s, RMGUI_SCROLL_AXES_Y, cases[i][1]) ==
               (cases[i][1] != 0));
        input.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
        input.u.pointer.x = s.vertical.thumb.x + 3;
        input.u.pointer.y = s.vertical.thumb.y + s.vertical.thumb.h / 2;
        result = rmgui_scroll_input(&s, &input);
        assert(s.offset_y == cases[i][1] && result.consumed && result.captured);
        input.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
        result = rmgui_scroll_input(&s, &input);
        assert(s.offset_y == cases[i][1] && result.kind != RMGUI_INPUT_RESULT_CHANGE);
        input.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
        assert(rmgui_scroll_input(&s, &input).consumed && !s.vertical.dragging);
    }

    rmgui_scroll_layout(&s, 100, 7704, (rmgui_rect_t){0, 0, 100, 400});
    assert(rmgui_scroll_set_offset(&s, RMGUI_SCROLL_AXES_Y, 3000));
    start = s.vertical.thumb.y;
    input.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    input.u.pointer.x = s.vertical.thumb.x + 3;
    input.u.pointer.y = start + s.vertical.thumb.h / 2;
    result = rmgui_scroll_input(&s, &input);
    assert(s.offset_y == 3000 && result.consumed && result.captured);
    input.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
    input.u.pointer.y += 50;
    result = rmgui_scroll_input(&s, &input);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE &&
           s.offset_y > 3000 && s.vertical.thumb.y > start);
    input.u.pointer.y = s.vertical.track.y + s.vertical.track.h + 10000;
    result = rmgui_scroll_input(&s, &input);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE &&
           s.offset_y == rmgui_scroll_max_offset(&s, RMGUI_SCROLL_AXES_Y));
    input.u.pointer.y = s.vertical.track.y - 10000;
    result = rmgui_scroll_input(&s, &input);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE && s.offset_y == 0);
    input.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_scroll_input(&s, &input).consumed && !s.vertical.dragging);

    input.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    input.u.pointer.y = s.vertical.thumb.y + s.vertical.thumb.h + 20;
    result = rmgui_scroll_input(&s, &input);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE && s.offset_y > 0 &&
           result.consumed && result.captured && s.vertical.dragging);
    input.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_scroll_input(&s, &input).consumed && !s.vertical.dragging);

    s = (rmgui_scroll_t){.axes = RMGUI_SCROLL_AXES_Y,
                        .scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS,
                        .scale_percent = 400};
    rmgui_scroll_layout(&s, 100, 70, (rmgui_rect_t){0, 0, 100, 60});
    assert(s.vertical.track.h == 60 && s.vertical.thumb.h == s.vertical.track.h &&
           rmgui_scroll_max_offset(&s, RMGUI_SCROLL_AXES_Y) == 10);
    assert(rmgui_scroll_set_offset(&s, RMGUI_SCROLL_AXES_Y, 5));
    input.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    input.u.pointer.x = s.vertical.thumb.x + 3;
    input.u.pointer.y = s.vertical.thumb.y + s.vertical.thumb.h / 2;
    result = rmgui_scroll_input(&s, &input);
    assert(s.offset_y == 5 && result.consumed && result.captured);
    input.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
    input.u.pointer.y += 50;
    result = rmgui_scroll_input(&s, &input);
    assert(s.offset_y == 5 && result.kind != RMGUI_INPUT_RESULT_CHANGE);
    input.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_scroll_input(&s, &input).consumed && !s.vertical.dragging);
}

/* Height-sensitive content must be measured again with the horizontal
 * gutter reserved; the published non-scrolling y extent then fits. */
static void test_scroll_x_gutter_remeasures_y(void)
{
    rmgui_layout_node_t n;
    rmgui_scroll_t sd = {0}, *s;
    uint32_t handle;
    size_t view, image;
    fresh();
    sd.axes = RMGUI_SCROLL_AXES_X;
    sd.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    assert(rmgui_layout_scroll_declare(&g_k, 12, &sd, &handle) == 0);
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_SCROLL);
    n.scroll = handle;
    n.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_X;
    view = add(-1, &n);
    n = decl(2, RMGUI_LAYOUT_NODE_KIND_GRAPHIC);
    n.image_w = 300; n.image_h = 100;
    image = add((int)view, &n);
    assert(rmgui_layout_arrange(&g_k, view, (rmgui_rect_t){0, 0, 100, 100}) == 0);
    s = rmgui_layout_scroll_state(&g_k, handle);
    assert(s->horizontal.track.h == 14 && s->viewport_h == 86);
    assert(s->content_h == 86 && s->content_h <= s->viewport_h);
    assert(s->content_w == 258 && rect_of(image).w == 258);
    assert(rect_of(image).h == 86);
    assert(rmgui_layout_snapshot_node(&g_k, view)->content_h == 86);
    scroll_x_fixture(RMGUI_SCROLL_AXES_X, 0, &handle);
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 100, 10}) == 0);
    s = rmgui_layout_scroll_state(&g_k, handle);
    assert(s->horizontal.track.h == 10 && s->viewport_h == 0);
    assert(s->content_h == 0 && s->content_h <= s->viewport_h);
}

/* Digest from the pre-change default painter on an offset vertical track,
 * including all untouched transparent pixels. Also check that a SCROLLBAR
 * record carrying the old effective track, outline and thumb colours paints
 * scheme colours at distinct track, border and thumb pixels. */
static void test_scroll_painter_compatibility(void)
{
    rmgui_fb_t fb = {0};
    rmgui_scroll_t s = {0};
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_style_resolved_t rs;
    uint64_t digest = UINT64_C(14695981039346656037);
    size_t i;
    const size_t edge = (size_t)(9 * 64 + 29) * 4;
    const size_t track = (size_t)(9 * 64 + 30) * 4;
    const size_t thumb = (size_t)(9 * 64 + 31) * 4;
    s.axes = RMGUI_SCROLL_AXES_Y;
    s.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
    s.scale_percent = 100;
    assert(rmgui_fb_alloc(&fb, 64, 72) == 0);
    rmgui_scroll_layout(&s, 40, 128, (rmgui_rect_t){3, 4, 40, 64});
    rmgui_scroll_paint(&fb, &s, (rmgui_rect_t){0, 0, 64, 72});
    for (i = 0; i < 64u * 72u * 4u; ++i) {
        digest ^= fb.pixels[i];
        digest *= UINT64_C(1099511628211);
    }
    assert(digest == UINT64_C(0xc6f7640b730e06dd));
    assert(rmgui_style_scheme_apply(&style, RMGUI_STYLE_SCHEME_SOLARIZED_LIGHT) == 0);
    assert(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_SCROLLBAR, 0, 14, 100, &rs) == 0);
    rs.background = style.colors.panel;
    rs.border = style.colors.border;
    rs.thumb = rs.thumb_hover = rs.thumb_pressed = rs.thumb_disabled =
        style.colors.border_strong;
    rmgui_fb_clear(&fb, (rmgui_color_t){0});
    rmgui_scroll_paint_styled(&fb, &s, (rmgui_rect_t){0, 0, 64, 72}, &rs);
    assert(memcmp(fb.pixels + edge, &style.colors.border, 4) == 0);
    assert(memcmp(fb.pixels + track, &style.colors.panel, 4) == 0);
    assert(memcmp(fb.pixels + thumb, &style.colors.border_strong, 4) == 0);
    rmgui_fb_free(&fb);
}

/* A declaration carries its borrowed style and DISABLED state into the
 * kernel's scroll state; anything else is refused with the state intact. */
static void test_scroll_declaration_style_states(void)
{
    rmgui_scroll_t sd = {0};
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_style_snapshot_t invalid = style;
    uint32_t handle, again;
    fresh();
    sd.axes = RMGUI_SCROLL_AXES_Y;
    sd.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
    sd.style = &style;
    sd.states = RMGUI_STYLE_STATE_DISABLED;
    assert(rmgui_layout_scroll_declare(&g_k, 21, &sd, &handle) == 0);
    assert(rmgui_layout_scroll_state(&g_k, handle)->style == &style);
    assert(rmgui_layout_scroll_state(&g_k, handle)->states == RMGUI_STYLE_STATE_DISABLED);
    rmgui_layout_scroll_state(&g_k, handle)->offset_y = 17;
    sd.states = RMGUI_STYLE_STATE_HOVER;
    assert(rmgui_layout_scroll_declare(&g_k, 21, &sd, &again) == -1);
    assert(rmgui_layout_scroll_state(&g_k, handle)->states == RMGUI_STYLE_STATE_DISABLED);
    sd.states = RMGUI_STYLE_STATE_DISABLED;
    invalid.token_ref[sizeof invalid.token_ref - 1u] = 1u;
    sd.style = &invalid;
    assert(rmgui_layout_scroll_declare(&g_k, 21, &sd, &again) == -1);
    assert(rmgui_layout_scroll_state(&g_k, handle)->style == &style);
    sd.style = NULL;
    sd.states = 0;
    assert(rmgui_layout_scroll_declare(&g_k, 21, &sd, &again) == 0 && again == handle);
    assert(rmgui_layout_scroll_state(&g_k, handle)->style == NULL);
    assert(rmgui_layout_scroll_state(&g_k, handle)->states == 0);
    assert(rmgui_layout_scroll_state(&g_k, handle)->offset_y == 17);
}

/* On a scrolling x axis the content keeps its natural width: it overflows a
 * narrow viewport and pans to its right edge, and a wider viewport stretches
 * it without shrinking it below that width. */
static void test_scroll_x_content_keeps_natural_width(void)
{
    static const rmgui_scroll_axes_t axes[] = { RMGUI_SCROLL_AXES_X, RMGUI_SCROLL_AXES_BOTH };
    size_t a;
    int flex_row;
    for (a = 0; a < sizeof axes / sizeof axes[0]; ++a) {
        for (flex_row = 0; flex_row < 2; ++flex_row) {
            uint32_t handle;
            size_t content = scroll_x_fixture(axes[a], flex_row, &handle);
            rmgui_scroll_t *s;
            rmgui_rect_t r;
            assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){5, 0, 200, 100}) == 0);
            s = rmgui_layout_scroll_state(&g_k, handle);
            assert(s->viewport_w == 200 && s->content_w == 420);
            s->offset_x = INT_MAX;
            assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){5, 0, 200, 100}) == 0);
            r = rect_of(content);
            assert(s->offset_x == 420 - 200);
            assert(r.x == 5 - s->offset_x && r.w == 420);
            assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){5, 0, 600, 100}) == 0);
            r = rect_of(content);
            assert(s->content_w == 420 && s->viewport_w == 600 && s->offset_x == 0);
            assert(r.x == 5 && r.w == 600);
        }
    }
}

/* A preferred-size change or hiding reflows the siblings. */
static void test_resize_and_hide_reflow(void)
{
    rmgui_layout_node_t n;
    size_t root, a, b;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_HBOX);
    root = add(-1, &n);
    n = fixed(2, 50, 10); a = add((int)root, &n);
    n = fixed(3, 50, 10); b = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 20}) == 0);
    assert(rect_of(b).x == 50);
    n = fixed(2, 80, 10);
    assert(rmgui_layout_update(&g_k, a, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 20}) == 0);
    assert(rect_of(a).w == 80 && rect_of(b).x == 80);
    n.hidden = 1;
    assert(rmgui_layout_update(&g_k, a, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 20}) == 0);
    assert(rect_of(b).x == 0);
    assert(!rmgui_layout_snapshot_node(&g_k, a)->visible);
    assert(rmgui_layout_snapshot(&g_k)->paint_count == 2);
    n.hidden = 0;
    assert(rmgui_layout_update(&g_k, a, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 20}) == 0);
    assert(rect_of(b).x == 80 && rmgui_layout_snapshot_node(&g_k, a)->visible);
}

/* Full uint32_t flex weights use wide shares without an artificial cap. */
static void test_flex_extremes(void)
{
    rmgui_layout_node_t n;
    size_t root, a, b;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_HBOX);
    root = add(-1, &n);
    n = decl(2, RMGUI_LAYOUT_NODE_KIND_SPACER); n.flex = UINT32_MAX;
    a = add((int)root, &n);
    n = decl(3, RMGUI_LAYOUT_NODE_KIND_SPACER); n.flex = 1;
    b = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 3000000, 10}) == 0);
    /* Fractional pixels go to flexible children in declaration order. */
    assert(rect_of(a).w == 3000000 && rect_of(b).x == 3000000 && rect_of(b).w == 0);
}

static void test_wrap_client_space_between(void)
{
    static const rmgui_layout_overflow_t modes[] = {
        RMGUI_LAYOUT_OVERFLOW_CLIP, RMGUI_LAYOUT_OVERFLOW_WRAP
    };
    for (size_t i = 0; i < sizeof modes / sizeof modes[0]; ++i) {
        rmgui_layout_node_t n;
        size_t root, a, b;
        fresh();
        n = decl(1, RMGUI_LAYOUT_NODE_KIND_HBOX);
        n.overflow = modes[i]; n.main_align = RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN;
        n.gap = 4;
        root = add(-1, &n);
        n = fixed(2, 312, 22); a = add((int)root, &n);
        n = fixed(3, 302, 22); b = add((int)root, &n);
        assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 624, 22}) == 0);
        assert(rect_is(rect_of(a), 0, 0, 312, 22));
        assert(rect_is(rect_of(b), 322, 0, 302, 22));
    }
}

static void test_wrap_main_align(void)
{
    static const struct {
        rmgui_layout_main_align_t align;
        int x[3];
    } cases[] = {
        {RMGUI_LAYOUT_MAIN_ALIGN_START, {0, 14, 38}},
        {RMGUI_LAYOUT_MAIN_ALIGN_CENTER, {16, 30, 54}},
        {RMGUI_LAYOUT_MAIN_ALIGN_END, {33, 47, 71}},
        {RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN, {0, 31, 71}},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        rmgui_layout_node_t n;
        size_t root, children[3];
        fresh();
        n = decl(1, RMGUI_LAYOUT_NODE_KIND_HBOX);
        n.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP; n.main_align = cases[i].align;
        n.gap = 4; n.pad_l = 3; n.pad_r = 5;
        root = add(-1, &n);
        for (int j = 0; j < 3; ++j) {
            n = fixed(2 + (uint64_t)j, 10 * (j + 1), 10);
            children[j] = add((int)root, &n);
        }
        assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){7, 9, 109, 20}) == 0);
        for (int j = 0; j < 3; ++j)
            assert(rect_is(rect_of(children[j]), 10 + cases[i].x[j], 9, 10 * (j + 1), 10));
    }
}

static void test_wrap_lines_and_cross_align(void)
{
    static const struct {
        rmgui_layout_main_align_t align;
        int x[3];
    } cases[] = {
        {RMGUI_LAYOUT_MAIN_ALIGN_START, {0, 44, 0}},
        {RMGUI_LAYOUT_MAIN_ALIGN_CENTER, {8, 52, 20}},
        {RMGUI_LAYOUT_MAIN_ALIGN_END, {17, 61, 41}},
        {RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN, {0, 61, 0}},
    };
    static const rmgui_layout_align_t cross[] = {
        RMGUI_LAYOUT_ALIGN_START, RMGUI_LAYOUT_ALIGN_CENTER,
        RMGUI_LAYOUT_ALIGN_END, RMGUI_LAYOUT_ALIGN_STRETCH
    };
    static const int y[] = {0, 5, 10, 0};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        for (size_t j = 0; j < sizeof cross / sizeof cross[0]; ++j) {
            rmgui_layout_node_t n;
            size_t root, a, b, c;
            fresh();
            n = decl(1, RMGUI_LAYOUT_NODE_KIND_HBOX);
            n.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP; n.main_align = cases[i].align;
            n.align = cross[j]; n.gap = 4; n.pad_l = 3; n.pad_t = 5;
            root = add(-1, &n);
            n = fixed(2, 40, 10); a = add((int)root, &n);
            n = fixed(3, 40, 20); b = add((int)root, &n);
            n = fixed(4, 60, 12); c = add((int)root, &n);
            assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){7, 9, 104, 80}) == 0);
            assert(rect_is(rect_of(a), 10 + cases[i].x[0], 14 + y[j], 40,
                           cross[j] == RMGUI_LAYOUT_ALIGN_STRETCH ? 20 : 10));
            assert(rect_is(rect_of(b), 10 + cases[i].x[1], 14, 40, 20));
            assert(rect_is(rect_of(c), 10 + cases[i].x[2], 38, 60, 12));
        }
    }
}

static void test_wrap_flex_margins_and_hidden(void)
{
    rmgui_layout_node_t n;
    size_t root, a, b, c, hidden;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_HBOX);
    n.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP; n.main_align = RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN;
    n.gap = 4;
    root = add(-1, &n);
    n = fixed(2, 20, 10); n.flex = UINT32_MAX; n.mar_l = 3; n.mar_r = 7;
    n.mar_t = 2; n.mar_b = 3; a = add((int)root, &n);
    n = fixed(3, 100, 100); n.hidden = 1; hidden = add((int)root, &n);
    n = fixed(4, 30, 15); n.flex = 1; n.mar_l = 4; n.mar_r = 6;
    b = add((int)root, &n);
    n = fixed(5, 60, 12); n.flex = 1; c = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 101, 60}) == 0);
    assert(rect_is(rect_of(a), 3, 2, 20, 10));
    assert(rect_is(rect_of(b), 65, 0, 30, 15));
    assert(rect_is(rect_of(c), 0, 19, 60, 12));
    assert(!rmgui_layout_snapshot_node(&g_k, hidden)->visible);
    assert(rmgui_layout_snapshot(&g_k)->paint_count == 4);
}

static void test_wrap_empty_and_exact_fit(void)
{
    rmgui_layout_node_t n;
    size_t root, a, b;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_HBOX);
    n.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP; n.main_align = RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN;
    n.gap = 4;
    root = add(-1, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 64, 30}) == 0);
    n = fixed(2, 30, 10); a = add((int)root, &n);
    n = fixed(3, 30, 10); b = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 64, 30}) == 0);
    assert(rect_is(rect_of(a), 0, 0, 30, 10));
    assert(rect_is(rect_of(b), 34, 0, 30, 10));
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 29, 30}) == 0);
    assert(rect_is(rect_of(a), 0, 0, 29, 10));
    assert(rect_is(rect_of(b), 0, 14, 29, 10));
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, INT_MAX, 30}) == 0);
    assert(rect_is(rect_of(a), 0, 0, 30, 10));
    assert(rect_is(rect_of(b), INT_MAX - 30, 0, 30, 10));
}

/* Each node is measured once per constraint: an 8-deep chain costs one text
 * callback on the first arrangement and none when nothing changed. */
static void test_measure_cache(void)
{
    rmgui_layout_node_t n;
    size_t parent = 0, leaf;
    int d;
    fresh();
    for (d = 0; d < 8; ++d) {
        n = decl(1 + (uint64_t)d, RMGUI_LAYOUT_NODE_KIND_VBOX);
        n.align = RMGUI_LAYOUT_ALIGN_STRETCH;
        parent = d == 0 ? add(-1, &n) : add((int)parent, &n);
    }
    n = decl(100, RMGUI_LAYOUT_NODE_KIND_TEXT);
    n.text = "label"; n.font_px = 12;
    leaf = add((int)parent, &n);
    g_measures = 0;
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    assert(g_measures == 1);
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    assert(g_measures == 1);
    n.text = "longer label";                                          /* rewritten text */
    assert(rmgui_layout_update(&g_k, leaf, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    assert(g_measures == 2 && rect_of(leaf).w == 200);
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 300, 100}) == 0);       /* new box, same size */
    assert(g_measures == 2 && rect_of(leaf).w == 300);
}

typedef struct { int advance, line_h, ellipsis_w; } test_face_t;
static const test_face_t g_face_narrow = {4, 10, 4};
static const test_face_t g_face_wide = {8, 14, 10};
static const test_face_t g_face_default = {6, 12, 6};

/* Independent fixed-pitch faces; U+2026 is one glyph, not three bytes. */
static int face_measure(const void *ud, const char *text, int px, int max_w, int *w, int *h)
{
    const test_face_t *face = ud ? ud : &g_face_default;
    int width = strcmp(text, "\xe2\x80\xa6") == 0
        ? face->ellipsis_w : (int)strlen(text) * face->advance;
    int lines = 1;
    assert(px == 12);
    ++g_measures;
    if (max_w > 0 && width > max_w) {
        lines = (width + max_w - 1) / max_w;
        width = max_w;
    }
    *w = width;
    *h = lines * face->line_h;
    return 0;
}

static void test_node_text_faces_natural(void)
{
    static const rmgui_layout_node_kind_t kinds[] = {
        RMGUI_LAYOUT_NODE_KIND_TEXT, RMGUI_LAYOUT_NODE_KIND_BUTTON,
        RMGUI_LAYOUT_NODE_KIND_SELECTABLE
    };
    rmgui_layout_node_t n, got;
    size_t root, branch, narrow, wide, fallback;
    size_t i;
    for (i = 0; i < sizeof kinds / sizeof kinds[0]; ++i) {
        fresh();
        rmgui_layout_set_text_measure(&g_k, face_measure, &g_face_default);
        n = decl(1, RMGUI_LAYOUT_NODE_KIND_HBOX); root = add(-1, &n);
        n = decl(2, RMGUI_LAYOUT_NODE_KIND_VBOX); branch = add((int)root, &n);
        n = decl(3, kinds[i]); n.text = "abcdef"; n.font_px = 12;
        n.text_measure_userdata = &g_face_narrow; narrow = add((int)branch, &n);
        n.id = 4; n.text_measure_userdata = &g_face_wide; wide = add((int)root, &n);
        n.id = 5; n.text_measure_userdata = NULL; fallback = add((int)root, &n);
        assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 100}) == 0);
        assert(rect_is(rect_of(narrow), 0, 0, 24, 10));
        assert(rect_is(rect_of(branch), 0, 0, 24, 10));
        assert(rect_is(rect_of(wide), 24, 0, 48, 14));
        assert(rect_is(rect_of(fallback), 72, 0, 36, 12));
        assert(g_measures == 3);
        assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 100}) == 0);
        assert(g_measures == 3);
        assert(rmgui_layout_node_get(&g_k, narrow, &got) == 0);
        assert(got.text_measure_userdata == &g_face_narrow && got.text == n.text);
        got.text_measure_userdata = &g_face_wide;
        assert(rmgui_layout_update(&g_k, narrow, &got) == 0);
        assert(rmgui_layout_node_get(&g_k, narrow, &n) == 0);
        assert(n.text_measure_userdata == &g_face_wide);
        assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 100}) == 0);
        assert(g_measures == 4);
        assert(rect_is(rect_of(branch), 0, 0, 48, 14));
        assert(rect_is(rect_of(narrow), 0, 0, 48, 14));
        assert(rect_of(wide).x == 48 && rect_of(fallback).x == 96);
        n.text_measure_userdata = NULL;
        assert(rmgui_layout_update(&g_k, narrow, &n) == 0);
        assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 100}) == 0);
        assert(rect_is(rect_of(branch), 0, 0, 36, 12));
        assert(rect_of(wide).x == 36 && rect_of(fallback).x == 84);
        assert(rmgui_layout_node_get(&g_k, narrow, &got) == 0);
        assert(got.text_measure_userdata == NULL);
        rmgui_layout_set_text_measure(&g_k, face_measure, &g_face_narrow);
        assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 100}) == 0);
        assert(rect_of(narrow).w == 24 && rect_of(wide).w == 48);
        assert(rect_of(fallback).w == 24);
    }
}

/* NULL text still has the callback's line height; this also exercises updates
 * without the unconditional non-NULL-text invalidation path. */
static void test_node_text_face_empty_update(void)
{
    rmgui_layout_node_t n;
    size_t root, branch, leaf, sibling;
    fresh();
    rmgui_layout_set_text_measure(&g_k, face_measure, NULL);
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_VBOX); root = add(-1, &n);
    n.id = 2; branch = add((int)root, &n);
    n = decl(3, RMGUI_LAYOUT_NODE_KIND_TEXT); n.font_px = 12;
    leaf = add((int)branch, &n);
    n = fixed(4, 10, 5); sibling = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 100, 100}) == 0);
    assert(rect_of(branch).h == 12 && rect_of(sibling).y == 12);
    assert(g_measures == 1);
    assert(rmgui_layout_node_get(&g_k, leaf, &n) == 0);
    assert(n.text == NULL && n.text_measure_userdata == NULL);
    n.text_measure_userdata = &g_face_wide;
    assert(rmgui_layout_update(&g_k, leaf, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 100, 100}) == 0);
    assert(g_measures == 2);
    assert(rect_of(leaf).h == 14 && rect_of(branch).h == 14);
    assert(rect_of(sibling).y == 14);
    n.text_measure_userdata = NULL;
    assert(rmgui_layout_update(&g_k, leaf, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 100, 100}) == 0);
    assert(rect_of(branch).h == 12 && rect_of(sibling).y == 12);
}

static void test_node_text_faces_wrap(void)
{
    rmgui_layout_node_t n;
    size_t root, branch, narrow, wide, fallback;
    fresh();
    rmgui_layout_set_text_measure(&g_k, face_measure, &g_face_default);
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_VBOX); root = add(-1, &n);
    n.id = 2; branch = add((int)root, &n);
    n = decl(3, RMGUI_LAYOUT_NODE_KIND_TEXT); n.text = "abcdef"; n.font_px = 12;
    n.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP; n.text_align = RMGUI_LAYOUT_ALIGN_END;
    n.text_measure_userdata = &g_face_narrow; narrow = add((int)branch, &n);
    n.id = 4; n.text_measure_userdata = &g_face_wide; wide = add((int)root, &n);
    n.id = 5; n.text_measure_userdata = NULL; fallback = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 24, 100}) == 0);
    assert(rect_is(rect_of(narrow), 0, 0, 24, 10));
    assert(rect_is(rect_of(wide), 0, 10, 24, 28));
    assert(rect_is(rect_of(fallback), 0, 38, 24, 24));
    assert(rmgui_layout_snapshot_node(&g_k, narrow)->flow_w == 24);
    assert(rmgui_layout_snapshot_node(&g_k, wide)->flow_w == 24);
    assert(rmgui_layout_node_get(&g_k, narrow, &n) == 0);
    n.text_measure_userdata = &g_face_wide;
    assert(rmgui_layout_update(&g_k, narrow, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 24, 100}) == 0);
    assert(rect_of(branch).h == 28 && rect_of(narrow).h == 28);
    assert(rect_of(wide).y == 28 && rect_of(fallback).y == 56);
}

static void test_node_text_faces_ellipsis(void)
{
    rmgui_layout_node_t n;
    const rmgui_layout_snapshot_node_t *s;
    size_t root, narrow, wide, fallback;
    fresh();
    rmgui_layout_set_text_measure(&g_k, face_measure, &g_face_default);
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_VBOX); root = add(-1, &n);
    n = decl(2, RMGUI_LAYOUT_NODE_KIND_TEXT); n.text = "abcdefghij"; n.font_px = 12;
    n.preferred_w = 30; n.overflow = RMGUI_LAYOUT_OVERFLOW_ELLIPSIS;
    n.text_align = RMGUI_LAYOUT_ALIGN_END;
    n.text_measure_userdata = &g_face_narrow; narrow = add((int)root, &n);
    n.id = 3; n.text_measure_userdata = &g_face_wide; wide = add((int)root, &n);
    n.id = 4; n.text_measure_userdata = NULL; fallback = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 30, 100}) == 0);
    s = rmgui_layout_snapshot_node(&g_k, narrow);
    assert(s->rect.h == 10 && s->text_bytes == 6 && s->text_x == 2);
    assert(s->text_ellipsis && s->text_truncated);
    s = rmgui_layout_snapshot_node(&g_k, wide);
    assert(s->rect.h == 14 && s->text_bytes == 2 && s->text_x == 4);
    assert(s->text_ellipsis && s->text_truncated);
    s = rmgui_layout_snapshot_node(&g_k, fallback);
    assert(s->rect.h == 12 && s->text_bytes == 4 && s->text_x == 0);
    assert(s->text_ellipsis && s->text_truncated);
    assert(rmgui_layout_node_get(&g_k, narrow, &n) == 0);
    n.text_measure_userdata = &g_face_wide;
    assert(rmgui_layout_update(&g_k, narrow, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 30, 100}) == 0);
    s = rmgui_layout_snapshot_node(&g_k, narrow);
    assert(s->rect.h == 14 && s->text_bytes == 2 && s->text_x == 4);
    assert(s->text_ellipsis && s->text_truncated);
    assert(rect_of(wide).y == 14 && rect_of(fallback).y == 28);
}

/* Arranges with the stack origin in this frame; called through a volatile
 * pointer so no compiler folds it into a caller with large locals. */
static int arrange_from_here(size_t root, int w, int h)
{
#if !defined(__GNUC__) || defined(__wasm__)
    char base;
#endif
    int rc;
#if defined(__GNUC__) && !defined(__wasm__)
    g_stack_top = (uintptr_t)__builtin_frame_address(0);
#else
    g_stack_top = (uintptr_t)&base;
#endif
    g_stack_depth = 0;
    rc = rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, w, h});
    g_stack_top = 0;
    return rc;
}
static int (*volatile g_arrange_from_here)(size_t, int, int) = arrange_from_here;

/* Depth 31 with an ELLIPSIS leaf stays inside a 64 KiB stack (the wasm
 * default), measured from the caller to the text callback. */
static void test_stack_depth(int wrap)
{
    rmgui_layout_node_t n;
    size_t parent = 0, leaf;
    int d;
    fresh();
    for (d = 0; d < 31; ++d) {
        n = decl(1 + (uint64_t)d, wrap ? RMGUI_LAYOUT_NODE_KIND_HBOX : RMGUI_LAYOUT_NODE_KIND_VBOX);
        n.overflow = wrap ? RMGUI_LAYOUT_OVERFLOW_WRAP : RMGUI_LAYOUT_OVERFLOW_CLIP;
        n.main_align = RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN;
        n.align = RMGUI_LAYOUT_ALIGN_STRETCH;
        parent = d == 0 ? add(-1, &n) : add((int)parent, &n);
    }
    n = decl(100, RMGUI_LAYOUT_NODE_KIND_TEXT);
    n.text = "a label long enough to need an ellipsis at sixty pixels";
    n.font_px = 12; n.overflow = RMGUI_LAYOUT_OVERFLOW_ELLIPSIS;
    leaf = add((int)parent, &n);
    assert(g_arrange_from_here(0, 60, 40) == 0);
    printf("layout kernel: depth-31 %sellipsis arrange stack %zu bytes (budget 65536)\n",
           wrap ? "wrap " : "", g_stack_depth);
    assert(g_stack_depth > 0 && g_stack_depth < 65536);
    /* Five 7-px bytes plus the 3-byte ellipsis fit 60 px. */
    assert(rmgui_layout_snapshot_node(&g_k, leaf)->text_bytes == 5);
    assert(rmgui_layout_snapshot_node(&g_k, leaf)->text_ellipsis);
    assert(rmgui_layout_snapshot_node(&g_k, leaf)->text_truncated);
}

static void test_focus_traversal(void)
{
    rmgui_layout_node_t n;
    size_t root, a, b, c, got;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_VBOX);
    root = add(-1, &n);
    n = fixed(2, 10, 10); n.focusable = 1; a = add((int)root, &n);
    n = fixed(3, 10, 10); b = add((int)root, &n);
    n = fixed(4, 10, 10); n.focusable = 1; c = add((int)root, &n);
    (void)b;
    assert(rmgui_focus_traverse(&g_k, root, RMGUI_FOCUS_DIRECTION_NEXT, &got) == -1);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 50, 50}) == 0);
    assert(rmgui_focus_node(&g_k, &got) == -1);
    assert(rmgui_focus_traverse(&g_k, root, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_traverse(&g_k, root, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == c);
    assert(rmgui_focus_traverse(&g_k, root, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_traverse(&g_k, root, RMGUI_FOCUS_DIRECTION_PREVIOUS, &got) == 0 && got == c);
    assert(rmgui_focus_node(&g_k, &got) == 0 && got == c);
    assert(rmgui_focus_set(&g_k, b) == -1);                            /* not focusable */
    assert(rmgui_focus_set(&g_k, a) == 0 && rmgui_focus_node(&g_k, &got) == 0 && got == a);
    /* Cleared, nothing is focused and traversal restarts at the first node
     * (from a it would reach c). */
    assert(rmgui_focus_clear(&g_k) == 0 && rmgui_focus_node(&g_k, &got) == -1);
    assert(rmgui_focus_clear(&g_k) == 0 && rmgui_focus_node(&g_k, &got) == -1);
    assert(rmgui_focus_traverse(&g_k, root, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_clear(NULL) == -1);
}

/* A popup anchored below a node is placed there (RMGUI_LAYOUT_OVERLAY_GAP
 * under it), owns hit testing and focus, and paints after the base tree. */
static void test_overlay_popup(void)
{
    rmgui_layout_overlay_t o;
    rmgui_layout_node_t n;
    const rmgui_layout_snapshot_t *s;
    uint32_t handle;
    size_t layer, page, anchor, popup, item, got;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER);
    n.align_h = n.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    layer = add(-1, &n);
    n = decl(2, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.align_h = n.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    page = add((int)layer, &n);
    n = fixed(3, 40, 20); n.focusable = 1; anchor = add((int)page, &n);
    memset(&o, 0, sizeof o);
    o.anchor_id = 3;
    o.mode = RMGUI_LAYOUT_OVERLAY_MODE_POPUP;
    o.placement = RMGUI_LAYOUT_PLACE_BELOW;
    assert(rmgui_layout_overlay_declare(&g_k, &o, &handle) == 0);
    n = decl(4, RMGUI_LAYOUT_NODE_KIND_VBOX); n.overlay = handle;
    assert(rmgui_layout_add_child(&g_k, page, &n, &popup) == -1);     /* not under a LAYER */
    popup = add((int)layer, &n);
    n = fixed(5, 30, 15); n.focusable = 1; item = add((int)popup, &n);
    assert(rmgui_layout_arrange(&g_k, layer, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    assert(rect_is(rect_of(popup), 0, 24, 30, 15));
    s = rmgui_layout_snapshot(&g_k);
    assert(s->overlay_count == 1 && s->overlay_layers[0].node == popup &&
           s->overlay_layers[0].id == 4 && s->overlay_layers[0].invoker_id == 3);
    assert(s->paint_order[s->paint_count - 1] == item);
    assert(rmgui_layout_hit_test(&g_k, 5, 25, &got) == 0 && got == item);
    assert(rmgui_layout_hit_test(&g_k, 5, 5, &got) == -1);            /* outside the popup */
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == item);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == item);
    assert(rmgui_focus_set(&g_k, anchor) == -1);                       /* outside the scope */
    n = decl(4, RMGUI_LAYOUT_NODE_KIND_VBOX); n.overlay = handle; n.hidden = 1;
    assert(rmgui_layout_update(&g_k, popup, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, layer, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    assert(rmgui_layout_snapshot(&g_k)->overlay_count == 0);
    assert(rmgui_layout_hit_test(&g_k, 5, 5, &got) == 0 && got == anchor);
}

/* Each anchored placement leaves RMGUI_LAYOUT_OVERLAY_GAP (4 px) between the
 * anchor edge and the overlay, also after a flip, and the flip test counts
 * the gap; the clamp into the layer eats the gap only when neither side has
 * room. A 30x15 overlay against a 40-wide anchor in a 200x100 layer. */
static void test_overlay_gap(void)
{
    static const struct {
        rmgui_layout_place_t place;
        int ax, ay, ah; /* anchor position and height */
        int x, y;       /* the overlay's arranged top-left */
    } cases[] = {
        {RMGUI_LAYOUT_PLACE_BELOW, 80, 40, 20, 80, 64},
        {RMGUI_LAYOUT_PLACE_ABOVE, 80, 40, 20, 80, 21},
        {RMGUI_LAYOUT_PLACE_AFTER, 80, 40, 20, 124, 40},
        {RMGUI_LAYOUT_PLACE_BEFORE, 80, 40, 20, 46, 40},
        {RMGUI_LAYOUT_PLACE_BELOW, 80, 70, 20, 80, 51},   /* flipped above */
        {RMGUI_LAYOUT_PLACE_BELOW, 80, 65, 20, 80, 46},   /* flipped: only the gap overflows */
        {RMGUI_LAYOUT_PLACE_ABOVE, 80, 10, 20, 80, 34},   /* flipped below */
        {RMGUI_LAYOUT_PLACE_ABOVE, 80, 17, 20, 80, 41},   /* flipped: only the gap overflows */
        {RMGUI_LAYOUT_PLACE_AFTER, 150, 40, 20, 116, 40}, /* flipped before */
        {RMGUI_LAYOUT_PLACE_BEFORE, 20, 40, 20, 64, 40},  /* flipped after */
        {RMGUI_LAYOUT_PLACE_BELOW, 80, 5, 90, 80, 0},     /* no room either side: clamped */
    };
    size_t anchors[sizeof cases / sizeof cases[0]];
    size_t overlays[sizeof cases / sizeof cases[0]];
    rmgui_layout_overlay_t o;
    rmgui_layout_node_t n;
    size_t layer, i;
    uint32_t handle;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER);
    n.align_h = n.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    layer = add(-1, &n);
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        n = fixed(10 + i, 40, cases[i].ah);
        n.mar_l = cases[i].ax; n.mar_t = cases[i].ay;
        anchors[i] = add((int)layer, &n);
        memset(&o, 0, sizeof o);
        o.anchor_id = 10 + i;
        o.mode = RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP;
        o.placement = cases[i].place;
        assert(rmgui_layout_overlay_declare(&g_k, &o, &handle) == 0);
        n = fixed(40 + i, 30, 15); n.overlay = handle;
        overlays[i] = add((int)layer, &n);
    }
    assert(rmgui_layout_arrange(&g_k, layer, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        assert(rect_is(rect_of(anchors[i]), cases[i].ax, cases[i].ay, 40, cases[i].ah));
        assert(rect_is(rect_of(overlays[i]), cases[i].x, cases[i].y, 30, 15));
    }
}

/* CORNER_AT_POINTER puts the corner that fits at the pointer, per axis, and
 * clamps only an axis with room on neither side; AT_POINTER keeps the
 * top-left at the pointer and clamps. A 200x100 layer at (10, 20). */
static void test_overlay_corner(void)
{
    static const struct {
        rmgui_layout_place_t place;
        int px, py; /* the pointer */
        int w, h;   /* the overlay's size */
        int x, y;   /* its arranged top-left */
    } cases[] = {
        {RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER, 60, 50, 60, 40, 60, 50},    /* top-left */
        {RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER, 180, 50, 60, 40, 120, 50},  /* top-right */
        {RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER, 60, 100, 60, 40, 60, 60},   /* bottom-left */
        {RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER, 180, 100, 60, 40, 120, 60}, /* bottom-right */
        {RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER, 150, 80, 60, 40, 150, 80},  /* ends on the edges */
        {RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER, 151, 81, 60, 40, 91, 41},   /* one past: flipped */
        {RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER, 130, 80, 120, 60, 10, 20},  /* flipped onto the edges */
        {RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER, 110, 70, 150, 70, 60, 50},  /* neither side: clamped */
        {RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER, 110, 100, 150, 30, 60, 70}, /* x clamped, y flipped */
        {RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER, 110, 70, 250, 120, 10, 20}, /* larger than the layer */
        {RMGUI_LAYOUT_PLACE_AT_POINTER, 60, 50, 60, 40, 60, 50},
        {RMGUI_LAYOUT_PLACE_AT_POINTER, 180, 100, 60, 40, 150, 80},        /* clamped, not flipped */
    };
    size_t overlays[sizeof cases / sizeof cases[0]];
    rmgui_layout_overlay_t o;
    rmgui_layout_node_t n;
    size_t layer, anchor, i;
    uint32_t handle;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER);
    n.align_h = n.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    layer = add(-1, &n);
    n = fixed(2, 40, 20);
    anchor = add((int)layer, &n);
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        memset(&o, 0, sizeof o);
        o.anchor_id = i % 2 ? 2 : 0; /* the anchor is ignored */
        o.mode = RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP;
        o.placement = cases[i].place;
        o.pointer_x = cases[i].px;
        o.pointer_y = cases[i].py;
        assert(rmgui_layout_overlay_declare(&g_k, &o, &handle) == 0);
        n = fixed(10 + i, cases[i].w, cases[i].h); n.overlay = handle;
        overlays[i] = add((int)layer, &n);
    }
    assert(rmgui_layout_arrange(&g_k, layer, (rmgui_rect_t){10, 20, 200, 100}) == 0);
    assert(rect_is(rect_of(anchor), 10, 20, 40, 20));
    for (i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        rmgui_rect_t r = rect_of(overlays[i]);
        assert(r.x == cases[i].x && r.y == cases[i].y);
    }
    memset(&o, 0, sizeof o);
    o.placement = (rmgui_layout_place_t)(RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER + 1);
    assert(rmgui_layout_overlay_declare(&g_k, &o, NULL) == -1);
}

/* The overlay declared as `mode`, anchor 0, placed AT_POINTER at (x, y). */
static uint32_t overlay_at(rmgui_layout_overlay_mode_t mode, int x, int y)
{
    rmgui_layout_overlay_t o;
    uint32_t handle = 0;
    memset(&o, 0, sizeof o);
    o.mode = mode;
    o.placement = RMGUI_LAYOUT_PLACE_AT_POINTER;
    o.pointer_x = x;
    o.pointer_y = y;
    assert(rmgui_layout_overlay_declare(&g_k, &o, &handle) == 0);
    return handle;
}

/* A MODELESS layer shares hit testing and focus with the root (tried first,
 * traversed after it) until a POPUP takes the scope. */
static void test_modeless_overlay(void)
{
    rmgui_layout_overlay_t o;
    rmgui_layout_node_t n;
    const rmgui_layout_snapshot_t *s;
    size_t layer, body, a, window, b, popup, c, got;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER);
    n.align_h = n.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    layer = add(-1, &n);
    n = decl(2, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.align_h = n.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    body = add((int)layer, &n);
    n = fixed(3, 40, 20); n.focusable = 1; a = add((int)body, &n);
    n = decl(4, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.overlay = overlay_at(RMGUI_LAYOUT_OVERLAY_MODE_MODELESS, 100, 40);
    n.preferred_w = 60; n.preferred_h = 40;
    window = add((int)layer, &n);
    n = fixed(5, 30, 15); n.focusable = 1; b = add((int)window, &n);
    assert(rmgui_layout_arrange(&g_k, layer, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    s = rmgui_layout_snapshot(&g_k);
    assert(s->overlay_count == 1 && s->overlay_layers[0].node == window &&
           s->overlay_layers[0].mode == RMGUI_LAYOUT_OVERLAY_MODE_MODELESS);
    assert(rect_is(rect_of(window), 100, 40, 60, 40) && rect_is(rect_of(b), 100, 40, 30, 15));
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == b);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_PREVIOUS, &got) == 0 && got == b);
    assert(rmgui_focus_traverse(&g_k, body, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_traverse(&g_k, body, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_set(&g_k, b) == 0 && rmgui_focus_node(&g_k, &got) == 0 && got == b);
    assert(rmgui_layout_hit_test(&g_k, 105, 45, &got) == 0 && got == b);
    assert(rmgui_layout_hit_test(&g_k, 5, 5, &got) == 0 && got == a);
    assert(rmgui_layout_hit_test(&g_k, 140, 70, &got) == 0 && got == window); /* over the body */
    assert(rmgui_layout_hit_test(&g_k, 90, 70, &got) == 0 && got == body);

    n = decl(6, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.overlay = overlay_at(RMGUI_LAYOUT_OVERLAY_MODE_POPUP, 0, 0);
    popup = add((int)layer, &n);
    n = fixed(7, 20, 10); n.focusable = 1; c = add((int)popup, &n);
    assert(rmgui_layout_arrange(&g_k, layer, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == c);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == c);
    assert(rmgui_focus_set(&g_k, b) == -1);
    assert(rmgui_layout_hit_test(&g_k, 105, 45, &got) == -1);
    memset(&o, 0, sizeof o);
    o.mode = (rmgui_layout_overlay_mode_t)(RMGUI_LAYOUT_OVERLAY_MODE_MODELESS + 1);
    assert(rmgui_layout_overlay_declare(&g_k, &o, NULL) == -1);
}

/* A MODELESS layer inside a TOOLTIP layer's tree takes neither input nor
 * focus: only chains of MODELESS overlays up to the root join it. */
static void test_modeless_under_tooltip(void)
{
    rmgui_layout_node_t n;
    size_t layer, body, a, tip, inner, d, got;
    rmgui_rect_t r;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER);
    n.align_h = n.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    layer = add(-1, &n);
    n = decl(2, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.align_h = n.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    body = add((int)layer, &n);
    n = fixed(3, 40, 20); n.focusable = 1; a = add((int)body, &n);
    n = decl(4, RMGUI_LAYOUT_NODE_KIND_LAYER);
    n.overlay = overlay_at(RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP, 50, 20);
    n.preferred_w = 100; n.preferred_h = 60;
    tip = add((int)layer, &n);
    n = decl(5, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.overlay = overlay_at(RMGUI_LAYOUT_OVERLAY_MODE_MODELESS, 10, 10);
    inner = add((int)tip, &n);
    n = fixed(6, 30, 15); n.focusable = 1; d = add((int)inner, &n);
    assert(rmgui_layout_arrange(&g_k, layer, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    assert(rmgui_layout_snapshot(&g_k)->overlay_count == 2);
    r = rect_of(d);
    assert(rmgui_layout_snapshot_node(&g_k, d)->visible && !rmgui_layout_snapshot_node(&g_k, d)->clipped);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_set(&g_k, d) == -1);
    assert(rmgui_layout_hit_test(&g_k, r.x + 1, r.y + 1, &got) == 0 && got == body);
}

/* Two overlapping MODELESS layers: the later-declared one is in front, so it
 * takes a hit in the overlap, and traversal walks the root, then the layers
 * in declaration order. */
static void test_modeless_z_order(void)
{
    rmgui_layout_node_t n;
    size_t layer, body, a, back, b, front, c, got;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER);
    n.align_h = n.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    layer = add(-1, &n);
    n = decl(2, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.align_h = n.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    body = add((int)layer, &n);
    n = fixed(3, 20, 10); n.focusable = 1; a = add((int)body, &n);
    n = decl(4, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.overlay = overlay_at(RMGUI_LAYOUT_OVERLAY_MODE_MODELESS, 40, 20);
    back = add((int)layer, &n);
    n = fixed(5, 60, 40); n.focusable = 1; b = add((int)back, &n);
    n = decl(6, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.overlay = overlay_at(RMGUI_LAYOUT_OVERLAY_MODE_MODELESS, 70, 30);
    front = add((int)layer, &n);
    n = fixed(7, 60, 40); n.focusable = 1; c = add((int)front, &n);
    assert(rmgui_layout_arrange(&g_k, layer, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    assert(rect_is(rect_of(b), 40, 20, 60, 40) && rect_is(rect_of(c), 70, 30, 60, 40));
    assert(rmgui_layout_hit_test(&g_k, 80, 40, &got) == 0 && got == c);
    assert(rmgui_layout_hit_test(&g_k, 50, 25, &got) == 0 && got == b);
    assert(rmgui_layout_hit_test(&g_k, 5, 5, &got) == 0 && got == a);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == b);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == c);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_NEXT, &got) == 0 && got == a);
    assert(rmgui_focus_traverse(&g_k, layer, RMGUI_FOCUS_DIRECTION_PREVIOUS, &got) == 0 && got == c);
}

/* A refused arrangement leaves the published generation untouched. */
static void test_refused_arrangement_keeps_snapshot(void)
{
    rmgui_layout_node_t n;
    const rmgui_layout_snapshot_t *s;
    uint64_t generation;
    size_t root, box;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_VBOX);
    n.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    root = add(-1, &n);
    n = decl(2, RMGUI_LAYOUT_NODE_KIND_HBOX); n.overflow = RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS;
    box = add((int)root, &n);
    n = fixed(3, 50, 10);
    add((int)box, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 60, 20}) == 0);
    s = rmgui_layout_snapshot(&g_k);
    generation = s->generation;
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 40, 20}) == -1);
    assert(rmgui_layout_snapshot(&g_k) == s && s->generation == generation);
    assert(rect_is(rect_of(box), 0, 0, 60, 10));
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 60, 20}) == 0);
    assert(rmgui_layout_snapshot(&g_k)->generation == generation + 1);
}

/* Nodes outside the arranged root publish only their id. */
static void test_root_switch(void)
{
    rmgui_layout_node_t n;
    size_t one, two;
    fresh();
    n = fixed(1, 10, 10); one = add(-1, &n);
    n = fixed(2, 10, 10); two = add(-1, &n);
    assert(rmgui_layout_arrange(&g_k, one, (rmgui_rect_t){0, 0, 10, 10}) == 0);
    assert(rmgui_layout_snapshot_node(&g_k, one)->visible);
    assert(!rmgui_layout_snapshot_node(&g_k, two)->visible);
    assert(rmgui_layout_arrange(&g_k, two, (rmgui_rect_t){0, 0, 10, 10}) == 0);
    assert(!rmgui_layout_snapshot_node(&g_k, one)->visible);
    assert(rmgui_layout_snapshot_node(&g_k, one)->id == 1);
    assert(rmgui_layout_snapshot_node(&g_k, two)->visible);
}

/* Scroll offsets survive a reset under their key; a full table evicts keys
 * not redeclared since the reset. */
static void test_scroll_keys(void)
{
    rmgui_scroll_t sd;
    uint32_t handle, again;
    uint64_t key;
    fresh();
    memset(&sd, 0, sizeof sd);
    sd.axes = RMGUI_SCROLL_AXES_Y;
    for (key = 1; key <= TEST_SCROLLS; ++key)
        assert(rmgui_layout_scroll_declare(&g_k, key, &sd, &handle) == 0);
    assert(rmgui_layout_scroll_declare(&g_k, 1000, &sd, &handle) == -1);
    assert(rmgui_layout_scroll_declare(&g_k, 5, &sd, &handle) == 0);
    rmgui_layout_scroll_state(&g_k, handle)->offset_y = 33;
    rmgui_layout_reset(&g_k);
    assert(rmgui_layout_scroll_state(&g_k, handle) == NULL);
    assert(rmgui_layout_scroll_declare(&g_k, 5, &sd, &again) == 0 && again == handle);
    assert(rmgui_layout_scroll_state(&g_k, again)->offset_y == 33);
    assert(rmgui_layout_scroll_declare(&g_k, 1000, &sd, &handle) == 0 && handle != again);
    assert(rmgui_layout_scroll_state(&g_k, handle)->offset_y == 0);
}

static int rect_is(rmgui_rect_t r, int x, int y, int w, int h) {
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

static void chrome_fixture(rmgui_window_frame_decl_t *d) {
    static rmgui_window_frame_window_decl_t windows[4];
    memset(d, 0, sizeof(*d));
    memset(windows, 0, sizeof windows);
    d->windows = windows;
    d->desktop = (rmgui_rect_t){0, 0, 1280, 800};
    d->metrics.border_width = 2;
    d->metrics.inner_border_inset = 1;
    d->metrics.title_height = 21;
    d->metrics.content_top = 23;
    d->metrics.title_button_width = 15;
    d->metrics.title_button_height = 15;
    d->metrics.title_button_margin_right = 5;
    d->metrics.title_button_top = 5;
    d->metrics.title_button_bevel_width = 1;
    d->metrics.card_close_margin_right_pct = 1;
    d->metrics.card_close_size_pct = 6;
    d->metrics.resize_corner_size = 12;
    d->metrics.resize_edge_width = 8;
    d->metrics.title_label_top = 5;
    d->metrics.close_gap = d->metrics.minimize_gap = d->metrics.maximize_gap = -1;
    d->metrics.font_height = 14;
    d->metrics.taskbar_top = 0;
    d->metrics.taskbar_height = 16;
    d->metrics.taskbar_buttons_left = 24;
    d->metrics.taskbar_button_gap = 2;
    d->metrics.taskbar_button_padding_x = 4;
    d->metrics.clock_min_width = 72;
    d->metrics.clock_margin_right = 10;
    d->metrics.clock_label_width = 56;
    d->metrics.start_orb = (rmgui_rect_t){6, 1, 14, 14};
    d->metrics.cursor_width = 12;
    d->metrics.cursor_height = 18;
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
    d->windows[0].flags = RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |
                          RMGUI_WINDOW_FRAME_RESIZABLE;
    d->windows[1] = d->windows[0];
    d->windows[1].frame = (rmgui_rect_t){992, 16, 280, 761};
    d->windows[1].title_label_w = 70;
    d->windows[1].taskbar_desired_w = 60;
}

static void test_chrome_catalog(void) {
    rmgui_window_frame_decl_t d;
    rmgui_window_frame_catalog_t c = {
        .windows = (rmgui_window_frame_window_t[4]){0}, .window_capacity = 4,
        .taskbar_cells = (rmgui_rect_t[4]){{0}},
        .taskbar_labels = (rmgui_rect_t[4]){{0}},
        .taskbar_separators = (rmgui_rect_t[4]){{0}}, .taskbar_capacity = 4,
        .tray_cells = (rmgui_rect_t[4]){{0}}, .tray_capacity = 4
    };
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

    d.windows[1].kind = RMGUI_WINDOW_FRAME_KIND_CARD;
    d.windows[1].flags = RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_RESIZABLE;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(rect_is(c.windows[1].frame, 992, 16, 280, 761));
    assert(rect_is(c.windows[1].frame_inner, 992, 16, 280, 761));
    assert(rect_is(c.windows[1].content, 992, 16, 280, 761));
    /* The close hit is a percent of this card's actual pixels and remains
     * inside its 3%..11% authored height band. */
    assert(rect_is(c.windows[1].close_button, 1223, 46, 46, 46));
    assert(c.windows[1].close_button.y >= 16 + (3 * 761 + 50) / 100);
    assert(c.windows[1].close_button.y + c.windows[1].close_button.h <=
           16 + (11 * 761 + 50) / 100);
    assert(rect_is(c.windows[1].close_face, 1223, 46, 46, 46));
    assert(c.windows[1].drag_handle.x + c.windows[1].drag_handle.w <=
           c.windows[1].close_button.x);
    assert(c.windows[1].card_radius == 12);
    assert(c.windows[1].min_frame_w == 320);
    assert(c.windows[1].min_frame_h == 240);
    d.windows[1].kind = RMGUI_WINDOW_FRAME_KIND_STANDARD;
    d.windows[1].flags = d.windows[0].flags;

    /* Width pressure uses the shell's deterministic left-to-right
     * proportional shrink while the clock cell remains immovable. */
    d.windows[0].taskbar_desired_w = 1000;
    d.windows[1].taskbar_desired_w = 600;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(rect_is(c.taskbar_cells[0], 24, 0, 785, 16));
    assert(rect_is(c.taskbar_cells[1], 811, 0, 385, 16));
    assert(c.taskbar_cells[1].x + c.taskbar_cells[1].w +
               d.metrics.taskbar_button_gap == c.clock_cell.x);
    assert(c.clock_cell.x == 1198 && c.clock_cell.w == 72);

    /* A saturated middle cell: the cells before it receive the earlier
     * ceiling division. */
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
               d.metrics.taskbar_button_gap == c.clock_cell.x);

    /* No band: a desktop of windows alone arranges, with every taskbar
     * rect empty and the windows where they were declared. */
    chrome_fixture(&d);
    d.metrics.taskbar_height = 0;
    d.metrics.start_orb = (rmgui_rect_t){0, 0, 0, 0};
    d.taskbar_count = 0;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(c.window_count == 2 && c.taskbar_count == 0);
    assert(c.taskbar.h == 0 && c.clock_cell.h == 0 && c.clock_label.h == 0 &&
           c.start_orb.w == 0 && c.start_orb.h == 0);
    assert(rect_is(c.windows[0].frame, 8, 16, 964, 761));
    chrome_fixture(&d);

    /* Failed declarations are transactional: no partial catalog escapes. */
    memset(&c, 0xA5, sizeof(c));
    before = c;
    d.metrics.title_button_width = 0;
    assert(rmgui_window_frame_catalog(&d, &c) == -1);
    assert(memcmp(&c, &before, sizeof(c)) == 0);
    chrome_fixture(&d);
    d.desktop.x = INT_MAX;
    d.desktop.w = 1;
    assert(rmgui_window_frame_catalog(&d, &c) == -1);
    assert(memcmp(&c, &before, sizeof(c)) == 0);
    assert(rmgui_window_frame_catalog(NULL, &c) == -1);
}

static int rect_empty(rmgui_rect_t r) {
    return r.w <= 0 || r.h <= 0;
}

/* Caption flags: present controls, side and order, capability and state
 * validation. A refused declaration leaves the catalog untouched. */
static void test_chrome_flags(void) {
    const unsigned all = RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |
                         RMGUI_WINDOW_FRAME_RESIZABLE | RMGUI_WINDOW_FRAME_MAXIMIZABLE;
    rmgui_window_frame_decl_t d;
    rmgui_window_frame_catalog_t c = {
        .windows = (rmgui_window_frame_window_t[4]){0}, .window_capacity = 4,
        .taskbar_cells = (rmgui_rect_t[4]){{0}},
        .taskbar_labels = (rmgui_rect_t[4]){{0}},
        .taskbar_separators = (rmgui_rect_t[4]){{0}}, .taskbar_capacity = 4,
        .tray_cells = (rmgui_rect_t[4]){{0}}, .tray_capacity = 4
    }, before;
    chrome_fixture(&d);
    d.metrics.title_button_gap = 3;
    d.windows[0].flags = (uint8_t)all;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(rect_is(c.windows[0].close_button, 952, 21, 15, 15));
    assert(rect_is(c.windows[0].minimize_button, 934, 21, 15, 15));
    assert(rect_is(c.windows[0].maximize_button, 916, 21, 15, 15));
    assert(rect_is(c.windows[0].control_group, 916, 21, 51, 15));
    assert(c.windows[0].maximized == 0 && c.windows[0].flags == all);
    assert(!rect_empty(c.windows[0].resize_rb));

    d.metrics.controls_side = 1;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(rect_is(c.windows[0].close_button, 13, 21, 15, 15));
    assert(rect_is(c.windows[0].minimize_button, 31, 21, 15, 15));
    assert(rect_is(c.windows[0].maximize_button, 49, 21, 15, 15));
    d.metrics.controls_side = 0;

    d.metrics.controls_order = 1;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(rect_is(c.windows[0].close_button, 952, 21, 15, 15));
    assert(rect_is(c.windows[0].maximize_button, 934, 21, 15, 15));
    assert(rect_is(c.windows[0].minimize_button, 916, 21, 15, 15));
    d.metrics.controls_order = 0;

    /* Omitted controls are removed before gaps are counted. */
    d.windows[0].flags = RMGUI_WINDOW_FRAME_MINIMIZE | RMGUI_WINDOW_FRAME_RESIZABLE;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(rect_empty(c.windows[0].close_button) && rect_empty(c.windows[0].maximize_button));
    assert(rect_is(c.windows[0].minimize_button, 952, 21, 15, 15));

    /* MAXIMIZABLE without RESIZABLE stays visible and has no resize bands. */
    d.windows[0].flags = RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |
                         RMGUI_WINDOW_FRAME_MAXIMIZABLE;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(!rect_empty(c.windows[0].maximize_button));
    assert(rect_empty(c.windows[0].resize_rb) && rect_empty(c.windows[0].resize_l));

    /* Maximized windows keep their frame, expose RESTORE in MAXIMIZE's slot
     * and have no resize bands. */
    d.windows[0].flags = (uint8_t)all;
    d.windows[0].maximized = 1;
    assert(rmgui_window_frame_catalog(&d, &c) == 0);
    assert(c.windows[0].maximized == 1 && !rect_empty(c.windows[0].maximize_button));
    assert(rect_empty(c.windows[0].resize_rb) && rect_empty(c.windows[0].resize_t));

    memset(&c, 0xA5, sizeof c);
    before = c;
    d.windows[0].flags = 0x10u | RMGUI_WINDOW_FRAME_CLOSE;
    d.windows[0].maximized = 0;
    assert(rmgui_window_frame_catalog(&d, &c) == -1);
    assert(memcmp(&c, &before, sizeof c) == 0);
    d.windows[0].flags = RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |
                         RMGUI_WINDOW_FRAME_RESIZABLE;
    d.windows[0].maximized = 1;
    assert(rmgui_window_frame_catalog(&d, &c) == -1);
    assert(memcmp(&c, &before, sizeof c) == 0);
    d.windows[0].flags = (uint8_t)all;
    d.windows[0].maximized = 2;
    assert(rmgui_window_frame_catalog(&d, &c) == -1);
    assert(memcmp(&c, &before, sizeof c) == 0);
    d.windows[0].maximized = 0;
    d.windows[1].kind = RMGUI_WINDOW_FRAME_KIND_CARD;
    d.windows[1].flags = RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MAXIMIZABLE |
                         RMGUI_WINDOW_FRAME_RESIZABLE;
    assert(rmgui_window_frame_catalog(&d, &c) == -1);
    assert(memcmp(&c, &before, sizeof c) == 0);
}

/* Rect-only hit testing returns the hex button at (0,0), hiding the root
 * or earlier sibling. Reading the live declaration instead of the snapshot
 * also changes the hit before the replacement shape is published. */
static void test_shape_hits_and_update(void)
{
    const rmgui_draw_point_t hex[] = {
        {10 * 65536, 0}, {30 * 65536, 0}, {40 * 65536, 20 * 65536},
        {30 * 65536, 40 * 65536}, {10 * 65536, 40 * 65536}, {0, 20 * 65536}
    };
    rmgui_mask_t mask = {0, 0, NULL}, solid = {0, 0, NULL};
    rmgui_layout_node_t n, got;
    rmgui_layout_snapshot_node_t previous;
    size_t root, button, beneath, hit;
    uint64_t generation;
    assert(rmgui_mask_alloc(&mask, 40, 40) == 0);
    assert(rmgui_mask_polygon(&mask, hex, 6) == 0);
    assert(rmgui_mask_alloc(&solid, 1, 1) == 0);
    solid.coverage[0] = 255;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER); root = add(-1, &n);
    n = fixed(2, 40, 40); n.kind = RMGUI_LAYOUT_NODE_KIND_BUTTON; n.shape = &mask;
    button = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 80, 80}) == 0);
    assert(rmgui_layout_hit_test(&g_k, 20, 20, &hit) == 0 && hit == button);
    assert(rmgui_layout_hit_test(&g_k, 0, 0, &hit) == 0 && hit == root);
    assert(rmgui_layout_contains(rmgui_layout_snapshot_node(&g_k, button), 20, 1));
    assert(!rmgui_layout_contains(rmgui_layout_snapshot_node(&g_k, button), 0, 39));
    assert(rmgui_layout_node_get(&g_k, button, &got) == 0 && got.shape == &mask);
    previous = *rmgui_layout_snapshot_node(&g_k, button);
    generation = rmgui_layout_snapshot(&g_k)->generation;
    n.shape = &solid;
    assert(rmgui_layout_update(&g_k, button, &n) == 0);
    assert(rmgui_layout_node_get(&g_k, button, &got) == 0 && got.shape == &solid);
    assert(rmgui_layout_hit_test(&g_k, 0, 0, &hit) == 0 && hit == root);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 80, 80}) == 0);
    assert(rmgui_layout_snapshot(&g_k)->generation == generation + 1);
    assert(rmgui_layout_hit_test(&g_k, 0, 0, &hit) == 0 && hit == button);
    assert(!rmgui_layout_contains(&previous, 0, 0));
    /* Removing a shape restores every ordinary rectangular hit. */
    n.shape = NULL;
    assert(rmgui_layout_update(&g_k, button, &n) == 0);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 80, 80}) == 0);
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x)
            assert(rmgui_layout_hit_test(&g_k, x, y, &hit) == 0 && hit == button);
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER); root = add(-1, &n);
    n = fixed(2, 40, 40); beneath = add((int)root, &n);
    n = fixed(3, 40, 40); n.kind = RMGUI_LAYOUT_NODE_KIND_BUTTON; n.shape = &mask;
    button = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 80, 80}) == 0);
    assert(rmgui_layout_hit_test(&g_k, 20, 20, &hit) == 0 && hit == button);
    assert(rmgui_layout_hit_test(&g_k, 0, 0, &hit) == 0 && hit == beneath);
    fresh();
    rmgui_mask_free(&solid);
    rmgui_mask_free(&mask);
}

/* Treating shape as a replacement rather than an intersection accepts
 * rounded corners or pixels outside the inherited clip. */
static void test_shape_radius_and_clip(void)
{
    rmgui_mask_t mask = {0, 0, NULL};
    rmgui_layout_node_t n;
    size_t root, button, hit;
    const rmgui_layout_snapshot_node_t *out;
    assert(rmgui_mask_alloc(&mask, 3, 1) == 0);
    mask.coverage[0] = 255; mask.coverage[1] = 0; mask.coverage[2] = 255;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER); root = add(-1, &n);
    n = fixed(2, 60, 40); n.kind = RMGUI_LAYOUT_NODE_KIND_BUTTON;
    n.min_w = 60; n.corner_radius = 12; n.shape = &mask;
    button = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 40, 40}) == 0);
    out = rmgui_layout_snapshot_node(&g_k, button);
    assert(out->rect.w == 60 && out->clip.w == 40);
    assert(!rmgui_layout_contains(out, 0, 0));   /* shape accepts, radius rejects */
    assert(rmgui_layout_contains(out, 10, 20));
    assert(!rmgui_layout_contains(out, 35, 20)); /* radius accepts, shape rejects */
    assert(rmgui_layout_hit_test(&g_k, 0, 0, &hit) == 0 && hit == root);
    assert(rmgui_layout_hit_test(&g_k, 10, 20, &hit) == 0 && hit == button);
    assert(rmgui_layout_hit_test(&g_k, 35, 20, &hit) == 0 && hit == root);
    /* The last mask pixel accepts, but a hit still cannot escape clip. */
    assert(!rmgui_layout_contains(out, 50, 20));
    assert(rmgui_layout_hit_test(&g_k, 50, 20, &hit) == -1);
    fresh();
    rmgui_mask_free(&mask);
}

/* A shaped front MODELESS child rejects its corner so a back overlay wins;
 * a rect-only implementation wrongly returns the front child there. POPUP
 * retains its input scope instead of leaking hits into the root tree. */
static void test_shape_overlay_precedence(void)
{
    rmgui_mask_t shape = {0, 0, NULL};
    rmgui_layout_node_t n;
    size_t root, body, back, front, hit;
    assert(rmgui_mask_alloc(&shape, 20, 20) == 0);
    assert(rmgui_mask_ellipse(&shape) == 0);
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER); root = add(-1, &n);
    n = fixed(2, 60, 60); body = add((int)root, &n);
    n = fixed(3, 20, 20);
    n.overlay = overlay_at(RMGUI_LAYOUT_OVERLAY_MODE_MODELESS, 0, 0);
    back = add((int)root, &n);
    n = fixed(4, 20, 20); n.kind = RMGUI_LAYOUT_NODE_KIND_BUTTON; n.shape = &shape;
    n.overlay = overlay_at(RMGUI_LAYOUT_OVERLAY_MODE_MODELESS, 0, 0);
    front = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 80, 80}) == 0);
    assert(rmgui_layout_hit_test(&g_k, 10, 10, &hit) == 0 && hit == front);
    assert(rmgui_layout_hit_test(&g_k, 0, 0, &hit) == 0 && hit == back);
    assert(rmgui_layout_hit_test(&g_k, 30, 30, &hit) == 0 && hit == body);
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER); root = add(-1, &n);
    n = fixed(2, 60, 60); add((int)root, &n);
    n = fixed(3, 20, 20); n.shape = &shape;
    n.overlay = overlay_at(RMGUI_LAYOUT_OVERLAY_MODE_POPUP, 0, 0);
    front = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 80, 80}) == 0);
    assert(rmgui_layout_hit_test(&g_k, 10, 10, &hit) == 0 && hit == front);
    assert(rmgui_layout_hit_test(&g_k, 0, 0, &hit) == -1);
    fresh();
    rmgui_mask_free(&shape);
}

/* A node's shadow is cast by the rounded rect it is hit and clipped as. A
 * kernel that publishes the declared shadow radius, here 40 or 0, rather
 * than the node's clamped corner_radius leaves square halos behind rounded
 * nodes; one that skips the clamp publishes 12 for a 10 x 10 node. */
static void test_visual_shadow_follows_corner_radius(void)
{
    rmgui_layout_node_t n;
    size_t root, wide, small, plain;
    const rmgui_layout_snapshot_t *s;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER); root = add(-1, &n);
    n = fixed(2, 60, 40); n.corner_radius = 12;
    n.visual.enabled = 1; n.visual.shadow.blur_px = 4; n.visual.shadow.offset_y = 3;
    n.visual.shadow.radii = rmgui_corner_radii_uniform(40); n.visual.shadow.color.a = 100;
    n.visual.shadow.mode = RMGUI_DRAW_MODE_OVER;
    n.visual.transform = (rmgui_layer_transform_t)RMGUI_LAYER_IDENTITY;
    wide = add((int)root, &n);
    n = fixed(3, 10, 10); n.corner_radius = 12;
    n.visual.enabled = 1; n.visual.shadow.blur_px = 4; n.visual.shadow.color.a = 100;
    n.visual.shadow.mode = RMGUI_DRAW_MODE_OVER;
    n.visual.transform = (rmgui_layer_transform_t)RMGUI_LAYER_IDENTITY;
    small = add((int)root, &n);
    n = fixed(4, 20, 20);
    n.visual.enabled = 1; n.visual.shadow.blur_px = 4; n.visual.shadow.color.a = 100;
    n.visual.shadow.radii = rmgui_corner_radii_uniform(6); n.visual.shadow.mode = RMGUI_DRAW_MODE_OVER;
    n.visual.transform = (rmgui_layer_transform_t)RMGUI_LAYER_IDENTITY;
    plain = add((int)root, &n);
    assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 100}) == 0);
    s = rmgui_layout_snapshot(&g_k);
    assert(s->nodes[wide].corner_radius == 12 && s->nodes[small].corner_radius == 5);
    const size_t nodes[] = {wide, small, plain};
    const int radii[] = {12, 5, 0};
    for (size_t i = 0; i < 3; ++i) {
        const rmgui_corner_radii_t r = s->nodes[nodes[i]].visual.shadow.radii;
        assert(r.top_left == radii[i] && r.top_right == radii[i] &&
               r.bottom_right == radii[i] && r.bottom_left == radii[i]);
    }
    assert(s->nodes[wide].visual.shadow.offset_y == 3 && s->nodes[wide].visual.shadow.blur_px == 4);
    assert(rmgui_layout_node_get(&g_k, wide, &n) == 0);
    int *declared[] = {&n.visual.shadow.radii.top_left, &n.visual.shadow.radii.top_right,
                      &n.visual.shadow.radii.bottom_right, &n.visual.shadow.radii.bottom_left};
    for (size_t i = 0; i < 4; ++i) {
        const uint64_t generation = rmgui_layout_snapshot(&g_k)->generation;
        ++*declared[i];
        assert(rmgui_layout_set_visual(&g_k, wide, &n.visual) == 0);
        assert(rmgui_layout_arrange(&g_k, root, (rmgui_rect_t){0, 0, 200, 100}) == 0);
        assert(rmgui_layout_snapshot(&g_k)->generation > generation);
        const rmgui_corner_radii_t r = rmgui_layout_snapshot_node(&g_k, wide)->visual.shadow.radii;
        assert(r.top_left == 12 && r.top_right == 12 && r.bottom_right == 12 && r.bottom_left == 12);
    }
    fresh();
}

/* A three-node fixture needs only a few KiB, not a library-wide arena. */
static void test_caller_storage_and_refusal(void)
{
    RMGUI_LAYOUT_STORAGE(small, 3, 1, 1, 1, 128, 32, 4);
    rmgui_layout_t k, before;
    rmgui_layout_storage_t bad = small.storage;
    rmgui_layout_node_t n = decl(1, RMGUI_LAYOUT_NODE_KIND_VBOX), got;
    rmgui_layout_grid_column_t column = {RMGUI_LAYOUT_GRID_COLUMN_KIND_FIXED, 10};
    rmgui_layout_grid_t grid = {&column, 1, 0, 0};
    rmgui_scroll_t scroll = {0};
    rmgui_layout_overlay_t overlay = {0};
    size_t root, index = 12345;
    uint32_t handle = UINT32_MAX;
    assert(sizeof small < 8192);
    assert(rmgui_layout_init(&k, &small.storage) == 0);
    before = k;
    bad.damage_capacity = 0;
    assert(rmgui_layout_init(&k, &bad) == -1 && memcmp(&k, &before, sizeof k) == 0);
    assert(rmgui_layout_add_root(&k, &n, &root) == 0);
    for (size_t i = 1; i < 3; ++i) {
        n = fixed(i + 1, 10, 10);
        assert(rmgui_layout_add_child(&k, root, &n, &index) == 0);
    }
    assert(rmgui_layout_arrange(&k, root, (rmgui_rect_t){0, 0, 40, 40}) == 0);
    rmgui_layout_snapshot_node_t saved_nodes[3];
    uint32_t saved_paint[3];
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&k);
    uint64_t generation = snapshot->generation;
    memcpy(saved_nodes, snapshot->nodes, sizeof saved_nodes);
    memcpy(saved_paint, snapshot->paint_order, sizeof saved_paint);
    index = 12345;
    n = fixed(4, 10, 10);
    assert(rmgui_layout_add_child(&k, root, &n, &index) == -1 && index == 12345);
    assert(rmgui_layout_find(&k, 4, &index) == -1 && index == 12345);
    memset(&got, 0x5a, sizeof got);
    n = got;
    assert(rmgui_layout_node_get(&k, 3, &got) == -1 && memcmp(&got, &n, sizeof got) == 0);
    assert(rmgui_layout_grid_declare(&k, &grid, &handle) == 0);
    handle = UINT32_MAX;
    assert(rmgui_layout_grid_declare(&k, &grid, &handle) == -1 && handle == UINT32_MAX);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    assert(rmgui_layout_scroll_declare(&k, 1, &scroll, &handle) == 0);
    handle = UINT32_MAX;
    assert(rmgui_layout_scroll_declare(&k, 2, &scroll, &handle) == -1 && handle == UINT32_MAX);
    assert(rmgui_layout_overlay_declare(&k, &overlay, &handle) == 0);
    handle = UINT32_MAX;
    assert(rmgui_layout_overlay_declare(&k, &overlay, &handle) == -1 && handle == UINT32_MAX);
    assert(rmgui_layout_snapshot(&k) == snapshot && snapshot->generation == generation);
    assert(memcmp(snapshot->nodes, saved_nodes, sizeof saved_nodes) == 0);
    assert(memcmp(snapshot->paint_order, saved_paint, sizeof saved_paint) == 0);
}

/* Heap-backed caller arrays support a broad flat tree well above 16-bit-era
 * consumer limits; neither the kernel nor arrangement allocates them. */
static void test_twenty_thousand_nodes(void)
{
    const size_t count = 20000;
    rmgui_layout_storage_t heap = {0};
    rmgui_layout_t k;
    rmgui_layout_node_t n = decl(1, RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_rect_t damage[32];
    size_t root, index = 0;
    heap.node_capacity = count;
    heap.nodes = calloc(count, sizeof *heap.nodes);
    heap.id_index = calloc(2 * count, sizeof *heap.id_index);
    heap.changed = calloc(count, sizeof *heap.changed);
    heap.work_capacity = 16 * count;
    heap.work = calloc(heap.work_capacity, sizeof *heap.work);
    heap.damage = damage;
    heap.damage_capacity = sizeof damage / sizeof damage[0];
    for (unsigned i = 0; i < 2; ++i) {
        heap.snapshots[i].nodes = calloc(count, sizeof *heap.snapshots[i].nodes);
        heap.snapshots[i].paint_order = calloc(count, sizeof *heap.snapshots[i].paint_order);
        assert(heap.snapshots[i].nodes && heap.snapshots[i].paint_order);
    }
    assert(heap.nodes && heap.id_index && heap.changed && heap.work);
    assert(rmgui_layout_init(&k, &heap) == 0);
    assert(rmgui_layout_add_root(&k, &n, &root) == 0);
    for (size_t i = 1; i < count; ++i) {
        n = fixed(i + 1, 1, 1);
        assert(rmgui_layout_add_child(&k, root, &n, &index) == 0 && index == i);
    }
    n = fixed(count + 1, 1, 1);
    index = SIZE_MAX;
    assert(rmgui_layout_add_child(&k, root, &n, &index) == -1 && index == SIZE_MAX);
    assert(rmgui_layout_arrange(&k, root, (rmgui_rect_t){0, 0, 32, 24000}) == 0);
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&k);
    assert(snapshot->node_count == count && snapshot->paint_count == count);
    assert(snapshot->nodes[count - 1].rect.y == (int)count - 2);
    assert(rmgui_layout_find(&k, count, &index) == 0 && index == count - 1);
    assert(rmgui_layout_arrange(&k, root, (rmgui_rect_t){0, 0, 32, 24000}) == 0);
    assert(k.damage_count == 0 && !k.damage_collapsed);
    for (unsigned i = 0; i < 2; ++i) {
        free(heap.snapshots[i].nodes);
        free(heap.snapshots[i].paint_order);
    }
    free(heap.work);
    free(heap.changed);
    free(heap.id_index);
    free(heap.nodes);
}

static void paint_damage_fixture(rmgui_fb_t *fb, const rmgui_layout_snapshot_t *snapshot,
                                 rmgui_rect_t clip)
{
    rmgui_draw_fill_rect(fb, clip, (rmgui_color_t){11, 17, 23, 255});
    for (size_t i = 1; i < snapshot->paint_count; ++i) {
        const rmgui_layout_snapshot_node_t *node = &snapshot->nodes[snapshot->paint_order[i]];
        rmgui_rect_t rect = rmgui_rect_intersect(clip, rmgui_rect_intersect(node->rect, node->clip));
        rmgui_draw_fill_rect(fb, rect,
            (rmgui_color_t){(uint8_t)(node->id * 41), (uint8_t)(node->text_bytes * 19), 127, 255});
    }
}

static void check_damage_pixels(rmgui_layout_t *k, size_t root, rmgui_fb_t *incremental,
                                rmgui_fb_t *full)
{
    const rmgui_rect_t box = {0, 0, 64, 64};
    assert(rmgui_layout_arrange(k, root, box) == 0);
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(k);
    for (size_t i = 0; i < k->damage_count; ++i)
        paint_damage_fixture(incremental, snapshot, rmgui_rect_intersect(box, k->damage[i]));
    paint_damage_fixture(full, snapshot, box);
    assert(memcmp(incremental->pixels, full->pixels, 64 * 64 * 4) == 0);
}

static void test_setters_and_damage(void)
{
    RMGUI_LAYOUT_STORAGE(local, 3, 0, 0, 0, 128, 64, 1);
    rmgui_layout_t k;
    unsigned char incremental_pixels[64 * 64 * 4] = {0}, full_pixels[64 * 64 * 4] = {0};
    rmgui_fb_t incremental = {64, 64, incremental_pixels}, full = {64, 64, full_pixels};
    rmgui_layout_node_t n = decl(1, RMGUI_LAYOUT_NODE_KIND_VBOX), before, after;
    rmgui_layout_visual_t visual = {0};
    char text[] = "one";
    size_t root, a, b;
    assert(rmgui_layout_init(&k, &local.storage) == 0);
    rmgui_layout_set_text_measure(&k, fake_measure, NULL);
    assert(rmgui_layout_add_root(&k, &n, &root) == 0);
    n = fixed(2, 20, 12);
    n.kind = RMGUI_LAYOUT_NODE_KIND_TEXT; n.text = text; n.font_px = 8;
    assert(rmgui_layout_add_child(&k, root, &n, &a) == 0);
    n = fixed(3, 24, 10);
    assert(rmgui_layout_add_child(&k, root, &n, &b) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(k.damage_count == 0 && !k.damage_collapsed);
    assert(rmgui_layout_node_get(&k, a, &before) == 0);
    assert(rmgui_layout_set_text(&k, 3, "bad") == -1);
    assert(rmgui_layout_set_hidden(&k, 3, 1) == -1);
    assert(rmgui_layout_set_preferred_size(&k, a, -1, 10) == -1);
    assert(rmgui_layout_set_min_size(&k, a, -1, 10) == -1);
    assert(rmgui_layout_set_max_size(&k, a, 10, 10, 4) == -1);
    assert(rmgui_layout_set_padding(&k, a, INT16_MAX + 1, 0, 0, 0) == -1);
    assert(rmgui_layout_set_margin(&k, a, INT16_MAX + 1, 0, 0, 0) == -1);
    assert(rmgui_layout_set_flex(&k, 3, 1) == -1);
    visual.enabled = 1; visual.shadow.blur_px = -1;
    assert(rmgui_layout_set_visual(&k, a, &visual) == -1);
    assert(rmgui_layout_node_get(&k, a, &after) == 0);
    assert(memcmp(&before, &after, sizeof before) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(k.damage_count == 0);
    text[0] = 't';
    assert(rmgui_layout_set_text(&k, a, text) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(k.damage_count > 0);
    assert(rmgui_layout_set_preferred_size(&k, a, 31, 14) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(rmgui_layout_set_min_size(&k, a, 30, 15) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(rmgui_layout_set_max_size(&k, a, 32, 18, RMGUI_LAYOUT_BOUND_W | RMGUI_LAYOUT_BOUND_H) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(rmgui_layout_set_padding(&k, a, 1, 2, 3, 4) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(rmgui_layout_set_margin(&k, a, 2, 1, 0, 1) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(rmgui_layout_set_flex(&k, b, UINT32_MAX) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    memset(&visual, 0, sizeof visual);
    visual.enabled = 1;
    visual.transform = (rmgui_layer_transform_t)RMGUI_LAYER_IDENTITY;
    assert(rmgui_layout_set_visual(&k, a, &visual) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(rmgui_layout_set_hidden(&k, a, 1) == 0);
    assert(rmgui_layout_set_preferred_size(&k, b, 12, 8) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(k.damage_count == 1 && k.damage_collapsed);
    assert(rmgui_layout_set_hidden(&k, a, 0) == 0);
    check_damage_pixels(&k, root, &incremental, &full);
    check_damage_pixels(&k, root, &incremental, &full);
    assert(k.damage_count == 0 && !k.damage_collapsed);
}

static void test_damage_paint_membership(void)
{
    unsigned char incremental_pixels[64 * 64 * 4] = {0}, full_pixels[64 * 64 * 4] = {0};
    rmgui_fb_t incremental = {64, 64, incremental_pixels}, full = {64, 64, full_pixels};
    rmgui_layout_node_t n;
    rmgui_layout_visual_t raised = {0};
    size_t root, branch, child, overlay;
    fresh();
    n = decl(1, RMGUI_LAYOUT_NODE_KIND_LAYER); root = add(-1, &n);
    n = fixed(2, 8, 8); n.kind = RMGUI_LAYOUT_NODE_KIND_LAYER;
    n.mar_l = n.mar_t = 12;
    n.overflow = RMGUI_LAYOUT_OVERFLOW_ASSERT_FITS;
    branch = add((int)root, &n);
    n = fixed(3, 8, 8); n.mar_l = 12; n.mar_r = -20;
    child = add((int)branch, &n);
    n = fixed(4, 8, 8); n.mar_l = 28; n.mar_t = 12; add((int)root, &n);
    n = fixed(5, 8, 8); n.mar_l = n.mar_t = 48; add((int)root, &n);
    n = fixed(6, 8, 8); n.overlay = overlay_at(RMGUI_LAYOUT_OVERLAY_MODE_MODELESS, 12, 36);
    n.visual.enabled = 1;
    n.visual.transform = (rmgui_layer_transform_t)RMGUI_LAYER_IDENTITY;
    n.visual.shadow.color.a = 100;
    n.visual.shadow.offset_y = 4;
    n.visual.shadow.blur_px = 4;
    n.visual.shadow.mode = RMGUI_DRAW_MODE_OVER;
    overlay = add((int)root, &n);
    check_damage_pixels(&g_k, root, &incremental, &full);

    /* Zero width culls the branch from paint order even though its
     * overflowing child keeps both its box and its visible flag. */
    assert(rmgui_layout_set_preferred_size(&g_k, branch, 0, 8) == 0);
    check_damage_pixels(&g_k, root, &incremental, &full);
    assert(!rmgui_layout_snapshot_node(&g_k, branch)->visible);
    assert(rmgui_layout_snapshot_node(&g_k, child)->visible && rect_is(rect_of(child), 24, 12, 8, 8));
    assert(!damage_has_pixel(&g_k, 49, 49));
    assert(rmgui_layout_set_preferred_size(&g_k, branch, 8, 8) == 0);
    check_damage_pixels(&g_k, root, &incremental, &full);
    assert(!damage_has_pixel(&g_k, 49, 49));

    /* The raised branch's child changes overlap outside the branch's box. */
    raised.raise = 1;
    assert(rmgui_layout_set_visual(&g_k, branch, &raised) == 0);
    check_damage_pixels(&g_k, root, &incremental, &full);

    n.hidden = 1;
    assert(rmgui_layout_update(&g_k, overlay, &n) == 0);
    check_damage_pixels(&g_k, root, &incremental, &full);
    assert(rmgui_layout_snapshot(&g_k)->overlay_count == 0);
    assert(damage_has_pixel(&g_k, 16, 45) && !damage_has_pixel(&g_k, 49, 49));
    assert(rmgui_layout_set_hidden(&g_k, overlay, 0) == 0);
    check_damage_pixels(&g_k, root, &incremental, &full);
    assert(rmgui_layout_snapshot(&g_k)->overlay_count == 1);
    assert(damage_has_pixel(&g_k, 16, 45) && !damage_has_pixel(&g_k, 49, 49));
}

static void test_work_exhaustion_preserves_publication(void)
{
    RMGUI_LAYOUT_STORAGE(local, 1, 0, 0, 0, 3, 0, 2);
    rmgui_layout_t k;
    rmgui_layout_node_t node = fixed(1, 10, 10);
    size_t root;
    assert(rmgui_layout_init(&k, &local.storage) == 0);
    assert(rmgui_layout_add_root(&k, &node, &root) == 0);
    assert(rmgui_layout_arrange(&k, root, (rmgui_rect_t){0, 0, 20, 20}) == 0);
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&k);
    rmgui_layout_snapshot_node_t saved = snapshot->nodes[0];
    uint32_t paint = snapshot->paint_order[0];
    uint64_t generation = snapshot->generation;
    rmgui_layout_visual_t raised = {0};
    raised.raise = 1;
    assert(rmgui_layout_set_visual(&k, root, &raised) == 0);
    k.work_capacity = 1;
    assert(rmgui_layout_arrange(&k, root, (rmgui_rect_t){1, 1, 20, 20}) == -1);
    assert(rmgui_layout_snapshot(&k) == snapshot && snapshot->generation == generation);
    assert(memcmp(snapshot->nodes, &saved, sizeof saved) == 0);
    assert(snapshot->paint_order[0] == paint && snapshot->paint_count == 1);
    k.work_capacity = 3;
    assert(rmgui_layout_arrange(&k, root, (rmgui_rect_t){1, 1, 20, 20}) == 0);
}

static void test_caller_sized_depth(void)
{
    rmgui_layout_node_t node;
    size_t parent = 0, leaf;
    fresh();
    for (size_t i = 0; i < 96; ++i) {
        node = decl(i + 1, RMGUI_LAYOUT_NODE_KIND_VBOX);
        parent = i ? add((int)parent, &node) : add(-1, &node);
    }
    node = fixed(100, 7, 9);
    leaf = add((int)parent, &node);
    assert(rmgui_layout_arrange(&g_k, 0, (rmgui_rect_t){0, 0, 32, 32}) == 0);
    assert(rect_is(rect_of(leaf), 0, 0, 7, 9));
}

static uint64_t digest_word(uint64_t hash, uint64_t value)
{
    for (unsigned i = 0; i < 8; ++i) {
        hash ^= (unsigned char)(value >> (8 * i));
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static uint64_t digest_rect(uint64_t hash, rmgui_rect_t rect)
{
    hash = digest_word(hash, (uint32_t)rect.x);
    hash = digest_word(hash, (uint32_t)rect.y);
    hash = digest_word(hash, (uint32_t)rect.w);
    return digest_word(hash, (uint32_t)rect.h);
}

static uint64_t digest_snapshot(uint64_t hash)
{
    const rmgui_layout_snapshot_t *s = rmgui_layout_snapshot(&g_k);
    assert(s != NULL);
    hash = digest_word(hash, s->node_count);
    hash = digest_rect(hash, s->bounds);
    for (size_t i = 0; i < s->node_count; ++i) {
        const rmgui_layout_snapshot_node_t *n = &s->nodes[i];
        hash = digest_word(hash, n->id);
        hash = digest_rect(hash, n->rect);
        hash = digest_rect(hash, n->clip);
        hash = digest_rect(hash, n->image_rect);
        hash = digest_rect(hash, n->visual_bounds);
        hash = digest_word(hash, (uint32_t)n->text_x);
        hash = digest_word(hash, (uint32_t)n->text_y);
        hash = digest_word(hash, n->text_bytes);
        hash = digest_word(hash, n->visible);
    }
    for (size_t i = 0; i < s->paint_count; ++i)
        hash = digest_word(hash, s->paint_order[i]);
    return hash;
}

static void layout_digest(void)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    test_layout_determinism_and_hit();
    hash = digest_snapshot(hash);
    test_scroll_offset_rearranges();
    hash = digest_snapshot(hash);
    test_resize_and_hide_reflow();
    hash = digest_snapshot(hash);
    test_node_text_faces_natural();
    hash = digest_snapshot(hash);
    printf("%016llx\n", (unsigned long long)hash);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) {
        layout_digest();
        return 0;
    }
    test_caller_storage_and_refusal();
    test_work_exhaustion_preserves_publication();
    test_caller_sized_depth();
    test_twenty_thousand_nodes();
    test_setters_and_damage();
    test_damage_paint_membership();
    test_layout_determinism_and_hit();
    test_build_refusals();
    test_scroll_offset_rearranges();
    test_scroll_hidden_bar_keeps_offset();
    test_scroll_content_measured_after_bar();
    test_scroll_hidden_content_empties_viewport();
    test_scroll_x_content_keeps_natural_width();
    test_scroll_x_bar_drag();
    test_scroll_thumb_preserves_offset();
    test_scroll_x_gutter_remeasures_y();
    test_scroll_painter_compatibility();
    test_scroll_declaration_style_states();
    test_resize_and_hide_reflow();
    test_flex_extremes();
    test_wrap_client_space_between();
    test_wrap_main_align();
    test_wrap_lines_and_cross_align();
    test_wrap_flex_margins_and_hidden();
    test_wrap_empty_and_exact_fit();
    test_measure_cache();
    test_node_text_faces_natural();
    test_node_text_face_empty_update();
    test_node_text_faces_wrap();
    test_node_text_faces_ellipsis();
    test_stack_depth(0);
    test_stack_depth(1);
    test_focus_traversal();
    test_overlay_popup();
    test_overlay_gap();
    test_overlay_corner();
    test_modeless_overlay();
    test_modeless_under_tooltip();
    test_modeless_z_order();
    test_refused_arrangement_keeps_snapshot();
    test_root_switch();
    test_scroll_keys();
    test_chrome_catalog();
    test_chrome_flags();
    test_shape_hits_and_update();
    test_shape_radius_and_clip();
    test_shape_overlay_precedence();
    test_visual_shadow_follows_corner_radius();
    puts("layout kernel: all tests passed");
    return 0;
}
