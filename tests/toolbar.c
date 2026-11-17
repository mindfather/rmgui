#include "controls_test.h"
static void toolbar_contract(void)
{
    rmgui_toolbar_item_t items[] = {
        {"One", 40, 1, RMGUI_TOOLBAR_BUTTON, 0, 0, NULL, NULL},
        {"Two", 40, 1, RMGUI_TOOLBAR_TOGGLE, 0, 0, NULL, NULL},
        {"Disabled", 40, 2, RMGUI_TOOLBAR_BUTTON, 1, 0, NULL, NULL},
        {"Four", 40, 2, RMGUI_TOOLBAR_BUTTON, 0, 0, NULL, NULL}
    };
    rmgui_rect_t rects[4]; rmgui_context_menu_item_t model[4];
    rmgui_toolbar_t s, before;
    rmgui_style_resolved_t style = popup_style();
    rmgui_rect_t popup = {0, 30, 120, 100};
    rmgui_input_t in;
    memset(&s, 0xA5, sizeof s); before = s;
    assert(rmgui_toolbar_init(&s, items, 4, rects, model, 3, 0) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0);
    assert(rmgui_toolbar_init(&s, items, 4, rects, model, 4, 0) == 0);
    assert(rmgui_toolbar_layout(&s, (rmgui_rect_t){0, 0, 140, 24}, 20) == 0);
    assert(s.visible == 2 && s.chevron.x == 120 && s.overflow.count == 2);
    before = s;
    assert(rmgui_toolbar_layout(&s, (rmgui_rect_t){INT_MAX, 0, 100, 24}, 20) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0);
    in = key(RMGUI_INPUT_KEY_RIGHT);
    assert(rmgui_toolbar_input(&s, popup, &style, &in).consumed && s.focus == 1);
    in = key(RMGUI_INPUT_KEY_SPACE);
    assert(rmgui_toolbar_input(&s, popup, &style, &in).value == 1 && items[1].checked);
    in = key(RMGUI_INPUT_KEY_END);
    assert(rmgui_toolbar_input(&s, popup, &style, &in).consumed && s.focus == 1);
    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, 130, 12);
    assert(rmgui_toolbar_input(&s, popup, &style, &in).kind == RMGUI_INPUT_RESULT_OPEN);
    in = key(RMGUI_INPUT_KEY_DOWN);
    assert(rmgui_toolbar_input(&s, popup, &style, &in).consumed);
    assert(s.overflow.focus == 1);
    in = key(RMGUI_INPUT_KEY_ENTER);
    assert(rmgui_toolbar_input(&s, popup, &style, &in).value == 3 && !s.open);
    assert(rmgui_toolbar_layout(&s, (rmgui_rect_t){0, 0, 200, 24}, 20) == 0);
    assert(s.visible == 4 && !s.chevron.w);
    rmgui_layout_node_t node;
    assert(rmgui_toolbar_node(&s, 1, 1, &node) == 0 && node.preferred_w == 40);
    assert(rmgui_toolbar_node(&s, 4, 1, &node) == -1);
    scalar(s.visible); scalar(items[1].checked); scalar(s.focus);
    assert(rmgui_toolbar_init(&s, items, 4, rects, model, 4, 1) == 0);
    assert(rmgui_toolbar_layout(&s, (rmgui_rect_t){0, 0, 24, 140}, 20) == 0);
    assert(s.visible == 2 && rects[1].y == 40 && s.chevron.y == 120);
    in = key(RMGUI_INPUT_KEY_RIGHT);
    assert(rmgui_toolbar_input(&s, popup, &style, &in).kind == RMGUI_INPUT_RESULT_OPEN && s.open);
    items[2].kind = RMGUI_TOOLBAR_SEPARATOR; items[2].group = 1; items[2].extent = 10;
    items[3].group = 2;
    assert(rmgui_toolbar_init(&s, items, 4, rects, model, 4, 0) == 0);
    assert(rmgui_toolbar_layout(&s, (rmgui_rect_t){0, 0, 120, 24}, 20) == 0);
    assert(s.visible == 0 && s.overflow.count == 4);
}
int main(int argc, char **argv)
{
    toolbar_contract();
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) printf("digest=%08x\n", digest);
    else puts("toolbar: PASS");
    return 0;
}
