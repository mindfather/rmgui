#include <rmgui/splitter.h>
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static rmgui_input_result_t key(rmgui_splitter_t *s, rmgui_rect_t rect, rmgui_input_key_t k)
{
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_KEY, .u.key = {.key = k}};
    return rmgui_splitter_input(s, rect, &in);
}

static void refusal(void)
{
    rmgui_splitter_pane_t panes[2] = {{10, 100, 40, 1}, {10, 100, 60, 1}};
    int sizes[2] = {40, 60}, work[2] = {71, 72};
    rmgui_splitter_t s, before;
    memset(&s, 0x5a, sizeof s); before = s;
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, panes, sizes, work, 2, 1, 2, 3, 4, 5) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0);
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, panes, sizes, sizes, 2, 2, 2, 3, 4, 5) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0);
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, panes, sizes, work, 2, 2, 2, 0, 4, 5) == -1);
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, panes, sizes, work, 2, 2, 2, 3, 4, 5) == 0);
    before = s;
    assert(rmgui_splitter_resize(&s, 21) == -1);
    assert(rmgui_splitter_resize(&s, 203) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0 && sizes[0] == 40 && sizes[1] == 60);
    assert(work[0] == 71 && work[1] == 72);
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_POINTER_PRESS, .u.pointer = {.x = 40, .y = 5}};
    rmgui_input_result_t result = rmgui_splitter_input(&s, (rmgui_rect_t){0, 0, 99, 20}, &in);
    assert(!result.consumed && memcmp(&s, &before, sizeof s) == 0);
    panes[0].preferred = 0;
    assert(rmgui_splitter_reset(&s, 102) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0);
}

static void setting(void)
{
    const rmgui_splitter_pane_t panes[3] = {{10, 100, 40, 1}, {10, 100, 60, 1}, {10, 100, 30, 0}};
    int sizes[3] = {40, 60, 30}, work[3] = {71, 72, 73};
    rmgui_splitter_t s, before;
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, panes, sizes, work, 3, 3, 2, 3, 4, 5) == 0);
    before = s;
    assert(rmgui_splitter_set(&s, 2, 40) == -1 && memcmp(&s, &before, sizeof s) == 0);
    assert(rmgui_splitter_set(&s, SIZE_MAX, 40) == -1 && memcmp(&s, &before, sizeof s) == 0);
    assert(rmgui_splitter_set(&s, 0, -1) == -1 && memcmp(&s, &before, sizeof s) == 0);
    assert(sizes[0] == 40 && sizes[1] == 60 && sizes[2] == 30);
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_POINTER_PRESS, .u.pointer = {.x = 40, .y = 5}};
    assert(rmgui_splitter_input(&s, (rmgui_rect_t){0, 0, 134, 20}, &in).captured);
    assert(rmgui_splitter_set(&s, 0, 40) == 0 && !s.capture && !(s.states & RMGUI_STYLE_STATE_PRESSED));
    assert(rmgui_splitter_set(&s, 0, 3) == 0 && sizes[0] == 0 && sizes[1] == 100);
    assert(rmgui_splitter_set(&s, 0, 7) == 0 && sizes[0] == 10 && sizes[1] == 90);
    assert(rmgui_splitter_set(&s, 0, 95) == 0 && sizes[0] == 90 && sizes[1] == 10);
    assert(rmgui_splitter_set(&s, 0, 96) == 0 && sizes[0] == 100 && sizes[1] == 0);
    assert(rmgui_splitter_set(&s, 0, INT_MAX) == 0 && sizes[0] == 100 && sizes[1] == 0);
    s.states |= RMGUI_STYLE_STATE_DISABLED;
    assert(rmgui_splitter_set(&s, 1, 25) == 0 && sizes[0] == 100 && sizes[1] == 20 && sizes[2] == 10);
    assert(s.active == 1 && (s.states & RMGUI_STYLE_STATE_DISABLED));
    assert(work[0] == 71 && work[1] == 72 && work[2] == 73);
}

static void proportional(void)
{
    rmgui_splitter_pane_t panes[3] = {{0, 100, 20, 0}, {0, 100, 30, 0}, {0, 100, 50, 0}};
    int sizes[3] = {20, 30, 50}, work[3];
    rmgui_splitter_t s;
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, panes, sizes, work, 3, 3, 2, 3, 4, 5) == 0);
    assert(rmgui_splitter_resize(&s, 104) == 0);
    assert(sizes[0] == 20 && sizes[1] == 30 && sizes[2] == 50);
    assert(rmgui_splitter_resize(&s, 105) == 0);
    assert(sizes[0] == 21 && sizes[1] == 30 && sizes[2] == 50);
    assert(rmgui_splitter_reset(&s, 254) == 0);
    assert(sizes[0] == 60 && sizes[1] == 90 && sizes[2] == 100);
    assert(rmgui_splitter_reset(&s, 104) == 0);
    assert(sizes[0] == 20 && sizes[1] == 30 && sizes[2] == 50);
    /* All-at-minimum gets equal weights; caps redistribute without pixel loops. */
    panes[0] = (rmgui_splitter_pane_t){10, 11, 10, 0};
    panes[1] = (rmgui_splitter_pane_t){10, 100, 10, 0};
    panes[2] = (rmgui_splitter_pane_t){10, 100, 10, 0};
    sizes[0] = sizes[1] = sizes[2] = 10;
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, panes, sizes, work, 3, 3, 2, 3, 4, 5) == 0);
    assert(rmgui_splitter_resize(&s, 94) == 0);
    assert(sizes[0] == 11 && sizes[1] == 40 && sizes[2] == 39);
    /* Large coordinates and products stay in integer range. */
    rmgui_splitter_pane_t big[2] = {{0, INT_MAX, 1, 0}, {0, INT_MAX, 1, 0}};
    int bs[2] = {1, 1}, bw[2];
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, big, bs, bw, 2, 2, 1, 1, 0, 1) == 0);
    assert(rmgui_splitter_resize(&s, INT_MAX) == 0);
    assert(bs[0] == (INT_MAX - 1) / 2 && bs[1] == (INT_MAX - 1) / 2);
    assert(rmgui_splitter_divider_rect(&s, (rmgui_rect_t){INT_MAX, 0, INT_MAX, 10}, 0, 0).w == 0);
}

static void interaction(void)
{
    const rmgui_splitter_pane_t panes[3] = {{10, 100, 40, 1}, {10, 100, 60, 1}, {10, 100, 30, 0}};
    int sizes[3] = {40, 60, 30}, work[3];
    rmgui_splitter_t s;
    rmgui_rect_t rect = {10, 20, 134, 30};
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, panes, sizes, work, 3, 3, 2, 3, 4, 5) == 0);
    rmgui_rect_t p = rmgui_splitter_pane_rect(&s, rect, 1);
    assert(p.x == 52 && p.y == 20 && p.w == 60 && p.h == 30);
    p = rmgui_splitter_divider_rect(&s, rect, 0, 1);
    assert(p.x == 47 && p.w == 8);
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_POINTER_PRESS, .u.pointer = {.x = 48, .y = 25}};
    rmgui_input_result_t r = rmgui_splitter_input(&s, rect, &in);
    assert(r.captured && r.consumed && r.cursor == RMGUI_CURSOR_RESIZE_EW);
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.x = 60;
    r = rmgui_splitter_input(&s, rect, &in);
    assert(r.kind == RMGUI_INPUT_RESULT_CHANGE && sizes[0] == 52 && sizes[1] == 48 && sizes[2] == 30);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(!rmgui_splitter_input(&s, rect, &in).captured);
    assert(key(&s, rect, RMGUI_INPUT_KEY_HOME).kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(sizes[0] == 0 && sizes[1] == 100);
    r = key(&s, rect, RMGUI_INPUT_KEY_HOME);
    assert(r.consumed && r.kind == RMGUI_INPUT_RESULT_NONE && sizes[0] == 0 && sizes[1] == 100);
    assert(rmgui_splitter_resize(&s, 124) == 0 && sizes[0] == 0);
    rect.w = 124;
    assert(rmgui_splitter_reset(&s, 134) == 0); rect.w = 134;
    assert(sizes[0] == 40 && sizes[1] == 60 && sizes[2] == 30);
    assert(key(&s, rect, RMGUI_INPUT_KEY_END).kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(sizes[0] == 100 && sizes[1] == 0);
    r = key(&s, rect, RMGUI_INPUT_KEY_END);
    assert(r.consumed && r.kind == RMGUI_INPUT_RESULT_NONE && sizes[0] == 100 && sizes[1] == 0);
    r = key(&s, rect, RMGUI_INPUT_KEY_RIGHT);
    assert(r.consumed && r.kind == RMGUI_INPUT_RESULT_NONE && sizes[0] == 100 && sizes[1] == 0);
    assert(key(&s, rect, RMGUI_INPUT_KEY_LEFT).kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(sizes[0] == 90 && sizes[1] == 10);
    assert(!key(&s, rect, RMGUI_INPUT_KEY_UP).consumed);
    in = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_POINTER_PRESS, .u.pointer = {.x = 100, .y = 25, .clicks = 2}};
    r = rmgui_splitter_input(&s, rect, &in);
    assert(r.kind == RMGUI_INPUT_RESULT_CHANGE && !r.captured && sizes[0] == 40 && sizes[1] == 60);
    /* Disabled is refused; no capture or size mutation. */
    s.states |= RMGUI_STYLE_STATE_DISABLED;
    in.u.pointer.x = 50; in.u.pointer.clicks = 1;
    r = rmgui_splitter_input(&s, rect, &in);
    assert(r.kind == RMGUI_INPUT_RESULT_REFUSED && r.consumed && !r.captured && sizes[0] == 40);
    s.states &= (unsigned char)~RMGUI_STYLE_STATE_DISABLED;
    in = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_TOUCH_DOWN, .u.touch = {.id = 17, .x = 50, .y = 25}};
    assert(rmgui_splitter_input(&s, rect, &in).captured);
    in.kind = RMGUI_INPUT_KIND_TOUCH_MOVE; in.u.touch.id = 18; in.u.touch.x = 80;
    assert(rmgui_splitter_input(&s, rect, &in).captured && sizes[0] == 40);
    in.u.touch.id = 17; in.u.touch.x = 13;
    assert(rmgui_splitter_input(&s, rect, &in).kind == RMGUI_INPUT_RESULT_CHANGE && sizes[0] == 0);
    in.kind = RMGUI_INPUT_KIND_TOUCH_CANCEL;
    assert(!rmgui_splitter_input(&s, rect, &in).captured);
    /* Nested state and axis are independent. */
    rmgui_splitter_t nested;
    int ns[2] = {40, 60}, nw[2];
    assert(rmgui_splitter_init(&nested, RMGUI_SPLITTER_VERTICAL, panes, ns, nw, 2, 2, 2, 3, 4, 5) == 0);
    rmgui_rect_t nr = {20, 30, 50, 102};
    assert(key(&nested, nr, RMGUI_INPUT_KEY_DOWN).kind == RMGUI_INPUT_RESULT_CHANGE && ns[0] == 45 && sizes[0] == 0);
    in = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_POINTER_MOVE, .u.pointer = {.x = 25, .y = 75}};
    assert(rmgui_splitter_input(&nested, nr, &in).cursor == RMGUI_CURSOR_RESIZE_NS);
}

static void layout(void)
{
    static RMGUI_LAYOUT_STORAGE(storage, 4, 0, 0, 0, 128, 0, 4);
    rmgui_layout_t kernel;
    const rmgui_splitter_pane_t config[3] = {{10, 100, 40, 1}, {10, 100, 60, 1}, {10, 100, 30, 0}};
    int sizes[3] = {0, 100, 30}, work[3];
    rmgui_splitter_t s;
    rmgui_layout_node_t root = {.id = 1}, panes[3] = {{.id = 2}, {.id = 3}, {.id = 4}};
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, config, sizes, work, 3, 3, 2, 3, 4, 5) == 0);
    rmgui_layout_node_t before = root;
    assert(rmgui_splitter_layout(&s, &root, panes, 2) == -1 && memcmp(&before, &root, sizeof root) == 0);
    assert(rmgui_splitter_layout(&s, &root, &root, 3) == -1);
    panes[0].kind = RMGUI_LAYOUT_NODE_KIND_BUTTON;
    assert(rmgui_splitter_layout(&s, &root, panes, 3) == -1 && memcmp(&before, &root, sizeof root) == 0);
    panes[0].kind = RMGUI_LAYOUT_NODE_KIND_FIXED;
    assert(rmgui_splitter_layout(&s, &root, panes, 3) == 0);
    assert(rmgui_layout_init(&kernel, &storage.storage) == 0);
    size_t ri, indices[3];
    assert(rmgui_layout_add_root(&kernel, &root, &ri) == 0);
    for (size_t i = 0; i < 3; ++i) assert(rmgui_layout_add_child(&kernel, ri, &panes[i], &indices[i]) == 0);
    rmgui_rect_t box = {10, 20, 134, 40};
    assert(rmgui_layout_arrange(&kernel, ri, box) == 0);
    for (size_t i = 0; i < 3; ++i) {
        const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&kernel, indices[i]);
        rmgui_rect_t expected = rmgui_splitter_pane_rect(&s, box, i);
        assert(node != NULL && memcmp(&node->rect, &expected, sizeof expected) == 0);
    }
}

static uint32_t paint(void)
{
    unsigned char direct[64 * 32 * 4], replay[sizeof direct], original[sizeof direct], scratch[64];
    rmgui_draw_command_t commands[32];
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 32};
    rmgui_fb_t a = {64, 32, direct}, b = {64, 32, replay};
    rmgui_target_t record = rmgui_target_record(&stream, 64, 32);
    rmgui_style_ext_resolved_property_t properties[] = {
        {.id = 0, .name = "line", .kind = RMGUI_STYLE_EXT_COLOR, .color = {240, 50, 80, 180}},
        {.id = 1, .name = "background", .kind = RMGUI_STYLE_EXT_COLOR, .color = {20, 60, 90, 120}},
        {.id = 2, .name = "focus", .kind = RMGUI_STYLE_EXT_COLOR, .color = {90, 200, 70, 160}}
    };
    rmgui_style_ext_resolved_t style = {.properties = properties, .count = 3, .capacity = 3};
    const rmgui_splitter_pane_t config[3] = {{1, 100, 20, 1}, {1, 100, 18, 1}, {1, 100, 20, 0}};
    int sizes[3] = {20, 18, 20}, work[3];
    rmgui_splitter_t s;
    assert(rmgui_splitter_init(&s, RMGUI_SPLITTER_HORIZONTAL, config, sizes, work, 3, 3, 3, 4, 2, 1) == 0);
    s.states = RMGUI_STYLE_STATE_FOCUSED;
    for (size_t i = 0; i < sizeof direct; ++i) direct[i] = (unsigned char)(i * 17 + i / 13);
    memcpy(replay, direct, sizeof direct); memcpy(original, direct, sizeof direct);
    rmgui_rect_t rect = {0, 0, 64, 32}, clip = {4, 3, 52, 22};
    rmgui_splitter_paint(&a, &style, rect, clip, &s);
    rmgui_splitter_paint_to(&record, &style, rect, clip, &s);
    s.axis = RMGUI_SPLITTER_VERTICAL;
    rmgui_rect_t vertical = {4, -32, 50, 64};
    rmgui_splitter_paint(&a, &style, vertical, clip, &s);
    rmgui_splitter_paint_to(&record, &style, vertical, clip, &s);
    assert(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream, &b, scratch, sizeof scratch) == RMGUI_TARGET_OK);
    assert(memcmp(direct, replay, sizeof direct) == 0 && memcmp(direct, original, sizeof direct) != 0);
    uint32_t hash = UINT32_C(2166136261);
    for (int y = 0; y < 32; ++y) for (int x = 0; x < 64; ++x) {
        size_t offset = (size_t)(y * 64 + x) * 4;
        if (x < 4 || x >= 56 || y < 3 || y >= 25) assert(memcmp(direct + offset, original + offset, 4) == 0);
        for (size_t c = 0; c < 4; ++c) hash = (hash ^ direct[offset + c]) * UINT32_C(16777619);
    }
    return hash;
}

int main(int argc, char **argv)
{
    refusal(); setting(); proportional(); interaction(); layout();
    uint32_t hash = paint();
    if (argc > 1 && strcmp(argv[1], "--digest") == 0) printf("digest=%08x\n", (unsigned)hash);
    else puts("splitter: PASS");
    return 0;
}
