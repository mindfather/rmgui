#include "controls_test.h"
#include <rmgui/target_font.h>
#include <stdlib.h>
static void tab_contract(void)
{
    rmgui_tab_t tabs; rmgui_tab_strip_t strip, before;
    rmgui_tab_item_t items[40]; uint64_t saved[40]; uint8_t disabled[40] = {0};
    uint8_t close[40]; const char *labels[40];
    rmgui_rect_t rects[40], closes[40]; rmgui_context_menu_item_t menu[40];
    rmgui_input_result_t r; rmgui_tab_event_t event;
    for (size_t i = 0; i < 40; ++i) {
        items[i] = (rmgui_tab_item_t){i + 1, i + 100, 0};
        labels[i] = "Tab"; close[i] = 1;
    }
    assert(rmgui_tab_init(&tabs, items, 40, saved, disabled, 40, 39) == 0);
    memset(&strip, 0xA5, sizeof strip); before = strip;
    assert(rmgui_tab_strip_init(&strip, &tabs, labels, close, rects, closes, menu, 39, 60, 20) == -1);
    assert(memcmp(&strip, &before, sizeof strip) == 0);
    assert(rmgui_tab_strip_init(&strip, &tabs, labels, close, rects, closes, menu, 40, 60, 20) == 0);
    assert(rmgui_tab_strip_layout(&strip, (rmgui_rect_t){0, 0, 300, 24}) == 0);
    assert(tabs.visible_count == 4 && tabs.first_visible == 36 && strip.list.x == 280);
    before = strip;
    assert(rmgui_tab_strip_layout(&strip, (rmgui_rect_t){0, 0, 119, 24}) == -1);
    assert(memcmp(&strip, &before, sizeof strip) == 0);
    assert(rmgui_tab_strip_scroll(&strip, -INT_MAX) == 0 && tabs.first_visible == 0);
    rmgui_input_t in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, 65, 12);
    assert(rmgui_tab_strip_input(&strip, (rmgui_rect_t){0}, NULL, &in, &r, &event) == 0);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_tab_strip_input(&strip, (rmgui_rect_t){0}, NULL, &in, &r, &event) == 0);
    assert(event.kind == RMGUI_TAB_EVENT_CLOSE && event.from == 0);
    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, 30, 12);
    assert(rmgui_tab_strip_input(&strip, (rmgui_rect_t){0}, NULL, &in, &r, &event) == 0);
    in = pointer(RMGUI_INPUT_KIND_POINTER_MOVE, 190, 12);
    assert(rmgui_tab_strip_input(&strip, (rmgui_rect_t){0}, NULL, &in, &r, &event) == 0);
    assert(strip.dragging && strip.marker.w == 2);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    assert(rmgui_tab_strip_input(&strip, (rmgui_rect_t){0}, NULL, &in, &r, &event) == 0);
    assert(event.kind == RMGUI_TAB_EVENT_REORDER && event.from == 0 && event.insertion == 3);
    scalar(event.kind); scalar(event.from); scalar(event.insertion);
    in = key(RMGUI_INPUT_KEY_HOME);
    assert(rmgui_tab_strip_input(&strip, (rmgui_rect_t){0}, NULL, &in, &r, &event) == 0);
    assert(tabs.selected == 0 && tabs.first_visible == 0);
    in.kind = RMGUI_INPUT_KIND_AUX_PRESS; in.u.aux.button = 2;
    in.u.aux.x = 30; in.u.aux.y = 12;
    assert(rmgui_tab_strip_input(&strip, (rmgui_rect_t){0}, NULL, &in, &r, &event) == 0);
    assert(event.kind == RMGUI_TAB_EVENT_CLOSE && event.from == 0);
}
static unsigned char a[320 * 100 * 4], b[sizeof a];
static rmgui_draw_command_t commands[256];
static rmgui_draw_resource_t resources[32];
static unsigned char payload[4096];
static void painter_parity(rmgui_font_t *font)
{
    rmgui_toolbar_t toolbar;
    rmgui_toolbar_item_t items[] = {
        {"One", 80, 0, RMGUI_TOOLBAR_BUTTON, 0, 0, NULL, NULL},
        {"Two", 80, 0, RMGUI_TOOLBAR_TOGGLE, 0, 1, NULL, NULL}
    };
    rmgui_rect_t rects[2]; rmgui_context_menu_item_t menu[2];
    rmgui_style_resolved_t styles[2] = {popup_style(), popup_style()};
    rmgui_fb_t cpu = {320, 100, a}, replay = {320, 100, b};
    rmgui_rect_t clip = {3, 2, 200, 40};
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 256,
        .resources = resources, .resource_capacity = 32, .payload = payload,
        .payload_capacity = sizeof payload};
    rmgui_target_t target = rmgui_target_record(&stream, 320, 100);
    static const char glyphs[] = "OneTwoFileAB<>vx…";
    assert(rmgui_font_prepare_to(font, &target, glyphs, sizeof glyphs - 1, 14) == 0);
    assert(rmgui_toolbar_init(&toolbar, items, 2, rects, menu, 2, 0) == 0);
    assert(rmgui_toolbar_layout(&toolbar, (rmgui_rect_t){0, 0, 160, 30}, 20) == 0);
    rmgui_toolbar_paint(&cpu, font, &toolbar, styles, styles, clip);
    rmgui_toolbar_paint_to(&target, font, &toolbar, styles, styles, clip);
    const rmgui_context_menu_item_t popup[] = {{"X", 3, 0, 0}};
    const rmgui_menubar_item_t top[] = {{"File", popup, 1, 80, 'f', 0}};
    rmgui_menubar_t bar;
    assert(rmgui_menubar_init(&bar, top, 1, rects, 2) == 0);
    assert(rmgui_menubar_layout(&bar, (rmgui_rect_t){0, 30, 160, 30}) == 0);
    rmgui_menubar_paint(&cpu, font, &bar, styles, clip);
    rmgui_menubar_paint_to(&target, font, &bar, styles, clip);
    rmgui_tab_t tabs;
    rmgui_tab_strip_t strip;
    const rmgui_tab_item_t identities[] = {{1, 3, 0}, {2, 4, 0}};
    const char *labels[] = {"A", "B"};
    uint64_t saved[2];
    uint8_t disabled[2] = {0}, closable[2] = {1, 1};
    rmgui_rect_t closes[2];
    assert(rmgui_tab_init(&tabs, identities, 2, saved, disabled, 2, 0) == 0);
    assert(rmgui_tab_strip_init(&strip, &tabs, labels, closable, rects, closes,
        menu, 2, 100, 20) == 0);
    assert(rmgui_tab_strip_layout(&strip, (rmgui_rect_t){0, 60, 160, 30}) == 0);
    strip.dragging = 1; strip.marker = (rmgui_rect_t){118, 60, 2, 30};
    rmgui_tab_strip_paint(&cpu, font, &strip, styles, styles, (rmgui_rect_t){3, 2, 200, 88});
    rmgui_tab_strip_paint_to(&target, font, &strip, styles, styles, (rmgui_rect_t){3, 2, 200, 88});
    assert(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream, &replay, NULL, 0) == RMGUI_TARGET_OK);
    assert(memcmp(a, b, sizeof a) == 0);
    for (size_t i = 0; i < sizeof a; ++i) digest = (digest ^ a[i]) * 16777619u;
}
static rmgui_input_result_t perform(rmgui_a11y_binding_t *b,
    rmgui_a11y_action_kind_t kind, int64_t value)
{
    rmgui_a11y_action_t action = {.kind = kind, .value = value};
    rmgui_input_result_t out;
    assert(rmgui_a11y_perform(NULL, b, 1, b->id, &action, &out) == 0);
    scalar(out.kind); scalar((uint64_t)(int64_t)out.value);
    return out;
}
static void control_accessibility(void)
{
    rmgui_a11y_record_t record, before;
    rmgui_a11y_binding_t b = {.id = 1};
    rmgui_toggle_t toggle;
    assert(rmgui_toggle_init(&toggle, RMGUI_TOGGLE_MIXED, 1, RMGUI_TOGGLE_LABEL_RIGHT) == 0);
    assert(rmgui_a11y_from_toggle(&toggle, "Switch", &record) == 0);
    assert(record.role == RMGUI_A11Y_ROLE_SWITCH && (record.states & RMGUI_A11Y_STATE_MIXED));
    b.kind = RMGUI_A11Y_ELEMENT_TOGGLE; b.element = &toggle;
    assert(perform(&b, RMGUI_A11Y_ACTION_SET_VALUE, RMGUI_TOGGLE_ON).kind == RMGUI_INPUT_RESULT_CHANGE);
    assert(toggle.value == RMGUI_TOGGLE_ON && toggle.position == 65535);
    assert(perform(&b, RMGUI_A11Y_ACTION_PRESS, 0).kind == RMGUI_INPUT_RESULT_CHANGE && toggle.value == RMGUI_TOGGLE_OFF);
    toggle.states |= RMGUI_STYLE_STATE_DISABLED;
    assert(perform(&b, RMGUI_A11Y_ACTION_PRESS, 0).kind == RMGUI_INPUT_RESULT_REFUSED && toggle.value == RMGUI_TOGGLE_OFF);
    before = record;
    assert(rmgui_a11y_from_toggle(NULL, NULL, &record) == -1 && memcmp(&before, &record, sizeof record) == 0);
    const rmgui_splitter_pane_t panes[] = {{10, 100, 30, 1}, {10, 100, 50, 1}};
    int sizes[] = {30, 50}, work[2];
    rmgui_splitter_t splitter;
    assert(rmgui_splitter_init(&splitter, RMGUI_SPLITTER_HORIZONTAL, panes, sizes, work, 2, 2, 4, 3, 5, 5) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_SPLITTER; b.element = &splitter;
    assert(rmgui_a11y_from_splitter(&splitter, 0, "Pane sizes", &record) == 0 &&
        record.role == RMGUI_A11Y_ROLE_SEPARATOR && record.has_numeric && record.value == 30);
    assert(perform(&b, RMGUI_A11Y_ACTION_SET_VALUE, 1000).kind == RMGUI_INPUT_RESULT_CHANGE && sizes[0] == 80 && sizes[1] == 0);
    assert(perform(&b, RMGUI_A11Y_ACTION_INCREMENT, 0).kind == RMGUI_INPUT_RESULT_NONE);
    rmgui_spinbox_t spinbox;
    char storage[16];
    rmgui_spinbox_config_t config = {-100, 100, 5, 20, 300, 80, 1000, 20, 1};
    assert(rmgui_spinbox_init(&spinbox, storage, 15, &config, 0) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_SPINBOX; b.element = &spinbox;
    assert(perform(&b, RMGUI_A11Y_ACTION_INCREMENT, 0).kind == RMGUI_INPUT_RESULT_CHANGE && spinbox.value == 5);
    assert(perform(&b, RMGUI_A11Y_ACTION_SET_VALUE, 29).kind == RMGUI_INPUT_RESULT_CHANGE && !strcmp(storage, "2.9"));
    assert(rmgui_a11y_from_spinbox(&spinbox, "Speed", &record) == 0 &&
        record.role == RMGUI_A11Y_ROLE_SPINBUTTON && record.step == 5 && record.minimum == -100 && record.maximum == 100);
    rmgui_toolbar_t toolbar;
    rmgui_toolbar_item_t tools[] = {
        {"Toggle", 40, 0, RMGUI_TOOLBAR_TOGGLE, 0, 0, NULL, NULL},
        {"Other", 40, 0, RMGUI_TOOLBAR_BUTTON, 0, 0, NULL, NULL}
    };
    rmgui_rect_t rects[2]; rmgui_context_menu_item_t overflow[2];
    assert(rmgui_toolbar_init(&toolbar, tools, 2, rects, overflow, 2, 0) == 0);
    assert(rmgui_toolbar_layout(&toolbar, (rmgui_rect_t){0, 0, 60, 24}, 20) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_TOOLBAR; b.element = &toolbar;
    assert(perform(&b, RMGUI_A11Y_ACTION_PRESS, 0).kind == RMGUI_INPUT_RESULT_ACTION && tools[0].checked);
    assert(rmgui_a11y_from_toolbar(&toolbar, SIZE_MAX, "Tools", &record) == 0 && record.role == RMGUI_A11Y_ROLE_TOOLBAR);
    assert(perform(&b, RMGUI_A11Y_ACTION_SHOW_MENU, 0).kind == RMGUI_INPUT_RESULT_OPEN && toolbar.open);
    const rmgui_context_menu_item_t commands_model[] = {{"Save", 7, 0, 0}};
    const rmgui_menubar_item_t top[] = {{"File", commands_model, 1, 80, 'f', 0}};
    rmgui_menubar_t menubar;
    assert(rmgui_menubar_init(&menubar, top, 1, rects, 2) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_MENUBAR; b.element = &menubar;
    assert(perform(&b, RMGUI_A11Y_ACTION_SHOW_MENU, 0).kind == RMGUI_INPUT_RESULT_OPEN && menubar.open == 0);
    assert(rmgui_a11y_from_menubar(&menubar, 0, NULL, &record) == 0 &&
        record.role == RMGUI_A11Y_ROLE_MENUITEM && (record.states & RMGUI_A11Y_STATE_EXPANDED));
    rmgui_tooltip_group_t group;
    rmgui_tooltip_t tip = {0};
    assert(rmgui_tooltip_group_init(&group, 50, 10, 20) == 0);
    assert(rmgui_a11y_from_tooltip(&group, &tip, "Help", &record) == 0 &&
        record.role == RMGUI_A11Y_ROLE_TOOLTIP && (record.states & RMGUI_A11Y_STATE_HIDDEN));
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_FOCUS_IN};
    assert(rmgui_tooltip_input(&group, &tip, (rmgui_rect_t){0, 0, 10, 10}, &in) == 1);
    assert(rmgui_tooltip_step(&group, 50) == 1);
    assert(rmgui_a11y_from_tooltip(&group, &tip, "Help", &record) == 0 && !record.states);
    scalar(record.role); scalar(record.states);
}
int main(int argc, char **argv)
{
    int only_digest = argc == 3 && strcmp(argv[1], "--digest") == 0;
    if ((!only_digest && argc != 2)) return 2;
    FILE *file = fopen(argv[argc - 1], "rb");
    assert(file && fseek(file, 0, SEEK_END) == 0);
    long length = ftell(file);
    assert(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    unsigned char *bytes = malloc((size_t)length);
    assert(bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    assert(fclose(file) == 0);
    rmgui_font_t font = {0};
    assert(rmgui_font_init(&font, bytes, (size_t)length) == 0);
    tab_contract(); painter_parity(&font); control_accessibility();
    rmgui_font_fini(&font); free(bytes);
    if (only_digest) printf("digest=%08x\n", digest);
    else puts("controls: tab close/reorder, accessibility actions and painter parity PASS");
    return 0;
}
