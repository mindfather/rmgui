#include "controls_test.h"
static void menubar_contract(void)
{
    const rmgui_context_menu_item_t first[] = {{"A", 101, 0, 0}, {"B", 102, 1, 0}};
    const rmgui_context_menu_item_t second[] = {{"C", 103, 0, 0}, {"D", 104, 0, 0}};
    const rmgui_menubar_item_t items[] = {
        {"File", first, 2, 60, 'f', 0}, {"Edit", second, 2, 60, 'e', 0},
        {"Off", first, 2, 60, 'o', 1}
    };
    rmgui_menubar_t s, before; rmgui_rect_t rects[3];
    rmgui_style_resolved_t style = popup_style();
    rmgui_rect_t popup = {0, 24, 100, 80};
    rmgui_input_t in = key(RMGUI_INPUT_KEY_CHAR);
    memset(&s, 0xA5, sizeof s); before = s;
    assert(rmgui_menubar_init(&s, items, 3, rects, 2) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0);
    assert(rmgui_menubar_init(&s, items, 3, rects, 3) == 0);
    assert(rmgui_menubar_layout(&s, (rmgui_rect_t){0, 0, 180, 24}) == 0);
    before = s;
    assert(rmgui_menubar_layout(&s, (rmgui_rect_t){0, 0, 179, 24}) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0);
    in.u.key.mods = RMGUI_INPUT_MOD_ALT; in.u.key.codepoint = 'F';
    assert(rmgui_menubar_input(&s, &style, popup, &in).kind == RMGUI_INPUT_RESULT_OPEN);
    assert(s.open == 0 && s.popup.focus == 0);
    in = key(RMGUI_INPUT_KEY_RIGHT);
    assert(rmgui_menubar_input(&s, &style, popup, &in).kind == RMGUI_INPUT_RESULT_OPEN);
    assert(s.open == 1);
    in = key(RMGUI_INPUT_KEY_DOWN);
    assert(rmgui_menubar_input(&s, &style, popup, &in).consumed && s.popup.focus == 1);
    in = key(RMGUI_INPUT_KEY_ENTER);
    rmgui_input_result_t r = rmgui_menubar_input(&s, &style, popup, &in);
    assert(r.kind == RMGUI_INPUT_RESULT_ACTION && r.value == 104 && s.open == SIZE_MAX);
    assert(rmgui_menubar_open(&s, 0) == 0);
    in = pointer(RMGUI_INPUT_KIND_POINTER_MOVE, 90, 12);
    assert(rmgui_menubar_input(&s, &style, popup, &in).kind == RMGUI_INPUT_RESULT_OPEN && s.open == 1);
    in = key(RMGUI_INPUT_KEY_ESCAPE);
    assert(rmgui_menubar_input(&s, &style, popup, &in).kind == RMGUI_INPUT_RESULT_CANCEL);
    assert(rmgui_menubar_open(&s, 2) == -1);
    scalar(r.value); scalar(s.focus); scalar(rects[2].x);
    assert(rmgui_menubar_open(&s, 1) == 0);
    s.states |= RMGUI_STYLE_STATE_DISABLED;
    in = key(RMGUI_INPUT_KEY_ENTER);
    r = rmgui_menubar_input(&s, &style, popup, &in);
    assert(r.repaint && !r.consumed && r.kind == RMGUI_INPUT_RESULT_NONE && s.open == SIZE_MAX);
    r = rmgui_menubar_input(&s, &style, popup, &in);
    assert(!r.repaint && !r.consumed && r.kind == RMGUI_INPUT_RESULT_NONE && s.open == SIZE_MAX);
}
int main(int argc, char **argv)
{
    menubar_contract();
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) printf("digest=%08x\n", digest);
    else puts("menubar: PASS");
    return 0;
}
