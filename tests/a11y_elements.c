/* Semantic element mapping and public-operation action routing contracts. */
#include "rmgui/a11y.h"
#include "rmgui/focus.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

static const rmgui_rect_t rows[] = {{0, 0, 80, 20}, {0, 20, 80, 20}, {0, 40, 80, 20}};
static const rmgui_tab_item_t identities[] = {{10, 20, 0}, {11, 21, 0}, {12, 22, 0}};

static uint32_t digest = 2166136261u;

static void digest_scalar(uint64_t value)
{
    unsigned i;
    for (i = 0; i < 8; ++i) {
        digest = (digest ^ (uint8_t)value) * 16777619u;
        value >>= 8;
    }
}

static void builders(void)
{
    rmgui_a11y_record_t out = {0}, before;
    rmgui_button_t button = {0};
    rmgui_choice_t choice;
    rmgui_slider_t slider;
    rmgui_list_row_t list;
    rmgui_dropdown_t dropdown;
    rmgui_tab_t tabs;
    rmgui_field_t field = {0};
    rmgui_progress_t progress;
    rmgui_context_menu_t menu;
    const rmgui_context_menu_item_t menu_items[] = {
        {"Cut", RMGUI_CONTEXT_MENU_ACTION_CUT, 0, 0},
        {"Copy", RMGUI_CONTEXT_MENU_ACTION_COPY, 1, 0},
        {"Paste", RMGUI_CONTEXT_MENU_ACTION_PASTE, 0, 0},
        {"Select all", RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL, 0, 1}
    };
    rmgui_window_frame_t window = {0};
    uint8_t selected[] = {0, 1, 0}, disabled[] = {0, 0, 1};
    uint64_t saved[3];
    char text[32] = "a\xC3\xA9";
    size_t i;

    button.states = RMGUI_STYLE_STATE_FOCUSED | RMGUI_STYLE_STATE_PRESSED |
                    RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_DISABLED;
    assert(rmgui_a11y_from_button(&button, "Run", &out) == 0);
    assert(out.role == RMGUI_A11Y_ROLE_BUTTON && strcmp(out.name, "Run") == 0);
    assert(out.states == (RMGUI_A11Y_STATE_FOCUSABLE | RMGUI_A11Y_STATE_FOCUSED |
           RMGUI_A11Y_STATE_PRESSED | RMGUI_A11Y_STATE_SELECTED | RMGUI_A11Y_STATE_DISABLED));
    assert(rmgui_choice_init(&choice, RMGUI_CHOICE_KIND_CHECK, 3, selected, 3) == 0);
    choice.states = RMGUI_STYLE_STATE_FOCUSED;
    for (i = 0; i < 3; ++i) {
        assert(rmgui_a11y_from_choice(&choice, i, NULL, &out) == 0);
        assert(out.role == RMGUI_A11Y_ROLE_CHECKBOX && out.name[0] == '\0');
        assert(out.pos_in_set == i + 1 && out.set_size == 3);
        assert(!!(out.states & RMGUI_A11Y_STATE_CHECKED) == (i == 1));
        assert(!!(out.states & RMGUI_A11Y_STATE_FOCUSED) == (i == 1));
        assert(!(out.states & RMGUI_A11Y_STATE_SELECTED));
        digest_scalar(out.role);
        digest_scalar(out.states);
        digest_scalar(out.pos_in_set);
    }
    assert(rmgui_choice_init(&choice, RMGUI_CHOICE_KIND_RADIO, 3, selected, 3) == 0);
    assert(rmgui_a11y_from_choice(&choice, 1, "Radio", &out) == 0);
    assert(out.role == RMGUI_A11Y_ROLE_RADIO && (out.states & RMGUI_A11Y_STATE_CHECKED));
    assert(rmgui_slider_init(&slider, INT_MIN, INT_MAX, INT_MIN) == 0);
    assert(rmgui_a11y_from_slider(&slider, NULL, &out) == 0);
    assert(out.role == RMGUI_A11Y_ROLE_SLIDER && out.has_numeric && out.step == 1);
    assert(out.minimum == INT_MIN && out.maximum == INT_MAX && out.value == INT_MIN);
    digest_scalar((uint64_t)out.value);
    digest_scalar((uint64_t)out.maximum);
    assert(out.orientation == RMGUI_A11Y_ORIENTATION_HORIZONTAL);
    assert(rmgui_list_row_init(&list, 3, 2) == 0);
    list.states = RMGUI_STYLE_STATE_FOCUSED;
    for (i = 0; i < 3; ++i) {
        assert(rmgui_a11y_from_list_row(&list, i, NULL, &out) == 0);
        assert(out.role == RMGUI_A11Y_ROLE_LISTITEM && out.pos_in_set == i + 1);
        assert(out.set_size == 3 && !!(out.states & RMGUI_A11Y_STATE_SELECTED) == (i == 2));
        assert(!!(out.states & RMGUI_A11Y_STATE_FOCUSED) == (i == 2));
        digest_scalar(out.states);
    }
    assert(rmgui_list_row_init(&list, 100000, 99999) == 0);
    assert(rmgui_a11y_from_list_row(&list, 99999, NULL, &out) == 0);
    assert(out.pos_in_set == 100000 && out.set_size == 100000);
    assert(rmgui_list_row_init(&list, 3, 2) == 0);
    assert(rmgui_dropdown_init(&dropdown, 3, 2, 2) == 0);
    assert(rmgui_a11y_from_dropdown(&dropdown, NULL, &out) == 0);
    assert(out.role == RMGUI_A11Y_ROLE_COMBOBOX && (out.states & RMGUI_A11Y_STATE_COLLAPSED));
    assert(out.has_numeric && out.value == 2 && out.maximum == 2 && out.pos_in_set == 3);
    assert(rmgui_dropdown_init(&dropdown, 100000, 20, 99999) == 0);
    assert(rmgui_a11y_from_dropdown(&dropdown, NULL, &out) == 0);
    assert(out.maximum == 99999 && out.pos_in_set == 100000);
    assert(rmgui_dropdown_init(&dropdown, 3, 2, 2) == 0);
    assert(rmgui_tab_init(&tabs, identities, 3, saved, disabled, 3, 1) == 0);
    tabs.states = RMGUI_STYLE_STATE_FOCUSED;
    for (i = 0; i < 3; ++i) {
        assert(rmgui_a11y_from_tab(&tabs, i, NULL, &out) == 0);
        assert(out.role == RMGUI_A11Y_ROLE_TAB && out.pos_in_set == i + 1 && out.set_size == 3);
        assert(!!(out.states & RMGUI_A11Y_STATE_SELECTED) == (i == 1));
        assert(!!(out.states & RMGUI_A11Y_STATE_DISABLED) == (i == 2));
        assert(out.controls.count == 1 && out.controls.ids[0] == identities[i].panel_id);
        digest_scalar(out.states);
        digest_scalar(out.controls.ids[0]);
    }
    field.hint = "Hint";
    field.multiline = 1;
    assert(rmgui_field_bind(&field, text, sizeof text - 1) == 0);
    assert(rmgui_a11y_from_field(&field, NULL, &out) == 0);
    assert(out.role == RMGUI_A11Y_ROLE_TEXTBOX && out.name == field.hint);
    assert(out.value_text == text && (out.states & RMGUI_A11Y_STATE_MULTILINE));
    assert(rmgui_a11y_from_field(&field, "Explicit", &out) == 0);
    assert(strcmp(out.name, "Explicit") == 0);
    assert(rmgui_progress_init(&progress, UINT32_MAX, UINT32_MAX,
               RMGUI_PROGRESS_DETERMINATE, RMGUI_PROGRESS_VERTICAL, "Work") == 0);
    assert(rmgui_a11y_from_progress(&progress, NULL, &out) == 0);
    assert(out.role == RMGUI_A11Y_ROLE_PROGRESSBAR && strcmp(out.name, "Work") == 0);
    assert(out.has_numeric && out.maximum == UINT32_MAX && out.value == UINT32_MAX);
    assert(out.orientation == RMGUI_A11Y_ORIENTATION_VERTICAL);
    assert(out.states == RMGUI_A11Y_STATE_READONLY);
    progress.mode = RMGUI_PROGRESS_INDETERMINATE;
    assert(rmgui_a11y_from_progress(&progress, "Override", &out) == 0);
    assert(!out.has_numeric && (out.states & RMGUI_A11Y_STATE_BUSY));
    assert(strcmp(out.name, "Override") == 0);
    assert(rmgui_context_menu_init(&menu, menu_items, RMGUI_CONTEXT_MENU_ACTION_COUNT) == 0);
    for (i = 0; i < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++i) {
        assert(rmgui_a11y_from_context_menu(&menu, i, NULL, &out) == 0);
        assert(out.role == RMGUI_A11Y_ROLE_MENUITEM && out.pos_in_set == i + 1);
        assert(out.set_size == menu.count && strcmp(out.name, menu_items[i].label) == 0);
        assert(!!(out.states & RMGUI_A11Y_STATE_DISABLED) == (i == RMGUI_CONTEXT_MENU_ACTION_COPY));
    }
    assert(rmgui_a11y_from_section(NULL, &out) == 0);
    assert(out.role == RMGUI_A11Y_ROLE_GROUP && out.states == 0 && out.name[0] == '\0');
    assert(rmgui_a11y_from_window_frame(&window, "Window", &out) == 0);
    assert(out.role == RMGUI_A11Y_ROLE_WINDOW && (out.states & RMGUI_A11Y_STATE_FOCUSABLE));

#define REFUSE(call) do { before = out; assert((call) == -1); \
    assert(memcmp(&out, &before, sizeof out) == 0); } while (0)
    REFUSE(rmgui_a11y_from_button(NULL, NULL, &out));
    REFUSE(rmgui_a11y_from_choice(NULL, 0, NULL, &out));
    REFUSE(rmgui_a11y_from_slider(NULL, NULL, &out));
    REFUSE(rmgui_a11y_from_list_row(NULL, 0, NULL, &out));
    REFUSE(rmgui_a11y_from_dropdown(NULL, NULL, &out));
    REFUSE(rmgui_a11y_from_tab(NULL, 0, NULL, &out));
    REFUSE(rmgui_a11y_from_field(NULL, NULL, &out));
    REFUSE(rmgui_a11y_from_progress(NULL, NULL, &out));
    REFUSE(rmgui_a11y_from_context_menu(NULL, 0, NULL, &out));
    REFUSE(rmgui_a11y_from_window_frame(NULL, NULL, &out));
    assert(rmgui_a11y_from_section(NULL, NULL) == -1);
    REFUSE(rmgui_a11y_from_choice(&choice, 3, NULL, &out));
    REFUSE(rmgui_a11y_from_list_row(&list, 3, NULL, &out));
    REFUSE(rmgui_a11y_from_tab(&tabs, 3, NULL, &out));
    REFUSE(rmgui_a11y_from_context_menu(&menu, RMGUI_CONTEXT_MENU_ACTION_COUNT, NULL, &out));
    selected[1] = 2;
    REFUSE(rmgui_a11y_from_choice(&choice, 1, NULL, &out));
    selected[1] = 1;
    slider.value = INT_MAX;
    slider.maximum = INT_MAX - 1;
    REFUSE(rmgui_a11y_from_slider(&slider, NULL, &out));
    list.focus = 3;
    REFUSE(rmgui_a11y_from_list_row(&list, 0, NULL, &out));
    dropdown.visible_rows = 4;
    REFUSE(rmgui_a11y_from_dropdown(&dropdown, NULL, &out));
    disabled[1] = 2;
    REFUSE(rmgui_a11y_from_tab(&tabs, 1, NULL, &out));
    field.caret = 2;
    REFUSE(rmgui_a11y_from_field(&field, NULL, &out));
    progress.maximum = 0;
    REFUSE(rmgui_a11y_from_progress(&progress, NULL, &out));
    menu.focus = RMGUI_CONTEXT_MENU_ACTION_COUNT;
    REFUSE(rmgui_a11y_from_context_menu(&menu, 0, NULL, &out));
    window.capture = 2;
    REFUSE(rmgui_a11y_from_window_frame(&window, NULL, &out));
#undef REFUSE
}

static rmgui_input_result_t act(rmgui_layout_t *layout, const rmgui_a11y_binding_t *b,
                                rmgui_a11y_action_kind_t kind, int64_t value,
                                const char *text, size_t length)
{
    rmgui_a11y_action_t action = {kind, value, text, length};
    rmgui_input_result_t out = {0};
    assert(rmgui_a11y_perform(layout, b, 1, b->id, &action, &out) == 0);
    digest_scalar(out.kind);
    digest_scalar((uint64_t)(int64_t)out.value);
    digest_scalar(out.consumed);
    digest_scalar(out.captured);
    digest_scalar(out.repaint);
    return out;
}

static void actions(void)
{
    rmgui_a11y_binding_t b = {0};
    rmgui_input_result_t out, before;
    rmgui_a11y_action_t action = {RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0};
    rmgui_button_t button = {0}, button_before;
    rmgui_choice_t choice;
    rmgui_slider_t slider, slider_before;
    rmgui_list_row_t list;
    rmgui_dropdown_t dropdown, dropdown_before;
    rmgui_tab_t tabs;
    rmgui_field_t field = {0}, field_before;
    rmgui_progress_t progress;
    rmgui_context_menu_t menu;
    rmgui_context_menu_item_t menu_items[] = {
        {"Cut", RMGUI_CONTEXT_MENU_ACTION_CUT, 0, 0},
        {"Copy", RMGUI_CONTEXT_MENU_ACTION_COPY, 0, 0},
        {"Paste", RMGUI_CONTEXT_MENU_ACTION_PASTE, 0, 0},
        {"Select all", RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL, 0, 1}
    };
    rmgui_window_frame_t window = {0};
    rmgui_window_frame_window_t arranged = {0};
    rmgui_style_resolved_t style = {0};
    uint8_t selected[] = {1, 0, 0}, disabled[] = {0, 0, 0};
    uint64_t saved[3];
    char text[16] = "old", text_before[16];
    rmgui_a11y_binding_t duplicates[2];

    b.id = 1;
    b.kind = RMGUI_A11Y_ELEMENT_BUTTON;
    b.element = &button;
    b.rect = rows[0];
    assert(act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0).kind == RMGUI_INPUT_RESULT_ACTIVATE);
    button.states = RMGUI_STYLE_STATE_DISABLED | RMGUI_STYLE_STATE_PRESSED;
    button.capture = 1;
    button_before = button;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_REFUSED && out.consumed && !out.captured);
    assert(memcmp(&button, &button_before, sizeof button) == 0);

    assert(rmgui_choice_init(&choice, RMGUI_CHOICE_KIND_CHECK, 3, selected, 3) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_CHOICE; b.element = &choice; b.item = 2; b.items = rows;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_CHANGE && out.value == 2 && selected[2] && selected[0]);
    selected[2] = 0;
    assert(rmgui_choice_init(&choice, RMGUI_CHOICE_KIND_RADIO, 3, selected, 3) == 0);
    out = act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0);
    assert(out.value == 2 && selected[2] && !selected[0] && choice.focus == 2);
    assert(rmgui_list_row_init(&list, 3, 0) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_LIST_ROW; b.element = &list; b.item = 1;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_CHANGE && out.value == 1 && list.selected == 1);
    assert(rmgui_tab_init(&tabs, identities, 3, saved, disabled, 3, 0) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_TAB; b.element = &tabs; b.item = 2;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_CHANGE && out.value == 2 && tabs.selected == 2);
    disabled[1] = 1;
    b.item = 1;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_REFUSED && tabs.selected == 2);

    assert(rmgui_slider_init(&slider, INT_MIN, INT_MAX, 0) == 0);
    slider.states = RMGUI_STYLE_STATE_FOCUSED | RMGUI_STYLE_STATE_PRESSED;
    slider.capture = 1;
    b.kind = RMGUI_A11Y_ELEMENT_SLIDER; b.element = &slider; b.style = &style;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_SET_VALUE, INT_MAX, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_CHANGE && out.value == INT_MAX && out.captured);
    assert(slider.capture == 1 && slider.states == (RMGUI_STYLE_STATE_FOCUSED | RMGUI_STYLE_STATE_PRESSED));
    assert(act(NULL, &b, RMGUI_A11Y_ACTION_INCREMENT, 0, NULL, 0).kind == RMGUI_INPUT_RESULT_NONE);
    assert(act(NULL, &b, RMGUI_A11Y_ACTION_DECREMENT, 0, NULL, 0).value == INT_MAX - 1);
    assert(act(NULL, &b, RMGUI_A11Y_ACTION_SET_VALUE, INT_MIN, NULL, 0).value == INT_MIN);
    assert(act(NULL, &b, RMGUI_A11Y_ACTION_DECREMENT, 0, NULL, 0).kind == RMGUI_INPUT_RESULT_NONE);
    slider_before = slider;
    action.kind = RMGUI_A11Y_ACTION_SET_VALUE; action.value = INT64_MAX;
    memset(&out, 0x5a, sizeof out); before = out;
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == -1);
    assert(memcmp(&out, &before, sizeof out) == 0 && memcmp(&slider, &slider_before, sizeof slider) == 0);
    action.value = INT64_MIN;
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == -1);

    assert(rmgui_progress_init(&progress, UINT32_MAX, 0, RMGUI_PROGRESS_DETERMINATE,
                              RMGUI_PROGRESS_HORIZONTAL, NULL) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_PROGRESS; b.element = &progress;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_SET_VALUE, UINT32_MAX, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_CHANGE && progress.value == UINT32_MAX);
    assert(act(NULL, &b, RMGUI_A11Y_ACTION_INCREMENT, 0, NULL, 0).kind == RMGUI_INPUT_RESULT_NONE);
    out = act(NULL, &b, RMGUI_A11Y_ACTION_DECREMENT, 0, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_CHANGE && progress.value == UINT32_MAX - 1u);
    action.value = -1;
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == -1);
    action.value = INT64_MAX;
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == -1);

    assert(rmgui_field_bind(&field, text, sizeof text - 1) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_FIELD; b.element = &field;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_SET_VALUE, 0, "\xC3\xA9", 2);
    assert(out.kind == RMGUI_INPUT_RESULT_CHANGE && strcmp(text, "\xC3\xA9") == 0);
    field_before = field; memcpy(text_before, text, sizeof text);
    action.text = "\xC3"; action.length = 1;
    before = out;
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == -1);
    assert(memcmp(&out, &before, sizeof out) == 0 && memcmp(&field, &field_before, sizeof field) == 0);
    assert(memcmp(text, text_before, sizeof text) == 0);
    action.text = "this does not fit"; action.length = strlen(action.text);
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == -1);
    assert(memcmp(text, text_before, sizeof text) == 0);

    assert(rmgui_dropdown_init(&dropdown, 3, 2, 0) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_DROPDOWN; b.element = &dropdown;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_SHOW_MENU, 0, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_OPEN && dropdown.open);
    assert(act(NULL, &b, RMGUI_A11Y_ACTION_SHOW_MENU, 0, NULL, 0).kind == RMGUI_INPUT_RESULT_NONE);
    out = act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_CHANGE && !dropdown.open);
    dropdown.states |= RMGUI_STYLE_STATE_DISABLED;
    dropdown_before = dropdown;
    assert(act(NULL, &b, RMGUI_A11Y_ACTION_SHOW_MENU, 0, NULL, 0).kind == RMGUI_INPUT_RESULT_REFUSED);
    assert(memcmp(&dropdown, &dropdown_before, sizeof dropdown) == 0);

    assert(rmgui_context_menu_init(&menu, menu_items, RMGUI_CONTEXT_MENU_ACTION_COUNT) == 0);
    style.border_width = 1; style.padding_y = 1; style.item_height = 20;
    b.kind = RMGUI_A11Y_ELEMENT_CONTEXT_MENU; b.element = &menu;
    b.rect = (rmgui_rect_t){0, 0, 100, 84}; b.item = RMGUI_CONTEXT_MENU_ACTION_PASTE;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_ACTION && out.value == RMGUI_CONTEXT_MENU_ACTION_PASTE);
    menu_items[RMGUI_CONTEXT_MENU_ACTION_PASTE].disabled = 1;
    assert(act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0).kind == RMGUI_INPUT_RESULT_REFUSED);
    arranged.flags = RMGUI_WINDOW_FRAME_CLOSE;
    arranged.close_button = (rmgui_rect_t){0, 0, 20, 20};
    b.kind = RMGUI_A11Y_ELEMENT_WINDOW_FRAME; b.element = &window;
    b.window = &arranged; b.item = RMGUI_WINDOW_FRAME_CONTROL_CLOSE;
    out = act(NULL, &b, RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0);
    assert(out.kind == RMGUI_INPUT_RESULT_ACTION && out.value == RMGUI_WINDOW_FRAME_CONTROL_CLOSE);

    b.kind = RMGUI_A11Y_ELEMENT_GENERIC; b.element = NULL;
    action = (rmgui_a11y_action_t){RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0};
    memset(&out, 0x3a, sizeof out); before = out;
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == 1);
    assert(memcmp(&out, &before, sizeof out) == 0);
    action.kind = RMGUI_A11Y_ACTION_SHOW_MENU;
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == 1);
    action.kind = RMGUI_A11Y_ACTION_SET_VALUE;
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == 1);
    assert(memcmp(&out, &before, sizeof out) == 0);
    action.kind = RMGUI_A11Y_ACTION_PRESS;
    assert(rmgui_a11y_perform(NULL, &b, 1, 2, &action, &out) == -1);
    assert(rmgui_a11y_perform(NULL, &b, 1, 0, &action, &out) == -1);
    action.kind = (rmgui_a11y_action_kind_t)-1;
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == -1);
    action.kind = RMGUI_A11Y_ACTION_PRESS;
    duplicates[0] = duplicates[1] = b;
    assert(rmgui_a11y_perform(NULL, duplicates, 2, 1, &action, &out) == -1);
    assert(memcmp(&out, &before, sizeof out) == 0);
    b.kind = RMGUI_A11Y_ELEMENT_CHOICE; b.element = &choice; b.items = NULL; b.item = 1;
    assert(rmgui_a11y_perform(NULL, &b, 1, 1, &action, &out) == -1);
    assert(!selected[1]);
}

static RMGUI_LAYOUT_STORAGE(storage, 8, 0, 1, 0, 128, 128, 8);
static rmgui_a11y_record_t banks[2][8];

static rmgui_layout_node_t node(uint64_t id, rmgui_layout_node_kind_t kind, int height)
{
    rmgui_layout_node_t out = {0};
    out.id = id;
    out.kind = kind;
    out.preferred_w = 30;
    out.preferred_h = height;
    return out;
}

static void focus_and_scroll(void)
{
    rmgui_layout_t layout;
    rmgui_layout_node_t declaration;
    rmgui_a11y_binding_t bindings[3] = {0};
    rmgui_button_t buttons[2] = {{0}, {0}};
    rmgui_a11y_action_t action = {RMGUI_A11Y_ACTION_FOCUS, 0, NULL, 0};
    rmgui_a11y_record_t semantic = {0};
    rmgui_input_result_t result, before;
    rmgui_scroll_t scroll = {0}, *state;
    uint32_t handle;
    size_t root, a, b, c, focused;

    storage.storage.a11y_records[0] = banks[0];
    storage.storage.a11y_records[1] = banks[1];
    assert(rmgui_layout_init(&layout, &storage.storage) == 0);
    declaration = node(100, RMGUI_LAYOUT_NODE_KIND_HBOX, 30);
    assert(rmgui_layout_add_root(&layout, &declaration, &root) == 0);
    declaration = node(1, RMGUI_LAYOUT_NODE_KIND_FIXED, 20); declaration.focusable = 1;
    assert(rmgui_layout_add_child(&layout, root, &declaration, &a) == 0);
    declaration.id = 2;
    assert(rmgui_layout_add_child(&layout, root, &declaration, &b) == 0);
    declaration.id = 3;
    assert(rmgui_layout_add_child(&layout, root, &declaration, &c) == 0);
    assert(rmgui_layout_arrange(&layout, root, (rmgui_rect_t){0, 0, 100, 30}) == 0);
    bindings[0].id = 1; bindings[0].kind = RMGUI_A11Y_ELEMENT_BUTTON; bindings[0].element = &buttons[0];
    bindings[1].id = 2; bindings[1].kind = RMGUI_A11Y_ELEMENT_BUTTON; bindings[1].element = &buttons[1];
    bindings[2].id = 3; bindings[2].kind = RMGUI_A11Y_ELEMENT_GENERIC;
    assert(rmgui_a11y_perform(&layout, bindings, 3, 1, &action, &result) == 0);
    assert(rmgui_focus_node(&layout, &focused) == 0 && focused == a);
    assert(buttons[0].states & RMGUI_STYLE_STATE_FOCUSED);
    assert(rmgui_a11y_perform(&layout, bindings, 3, 2, &action, &result) == 0);
    assert(!(buttons[0].states & RMGUI_STYLE_STATE_FOCUSED));
    assert(buttons[1].states & RMGUI_STYLE_STATE_FOCUSED);
    assert(rmgui_a11y_perform(&layout, bindings, 3, 3, &action, &result) == 0);
    assert(rmgui_focus_node(&layout, &focused) == 0 && focused == c);
    assert(!(buttons[1].states & RMGUI_STYLE_STATE_FOCUSED));
    before = result;
    rmgui_choice_t choice;
    uint8_t checked[] = {1, 0};
    rmgui_a11y_binding_t grouped = {.id = 1, .kind = RMGUI_A11Y_ELEMENT_CHOICE,
        .element = &choice, .item = 1, .items = rows};
    assert(rmgui_choice_init(&choice, RMGUI_CHOICE_KIND_CHECK, 2, checked, 2) == 0);
    assert(rmgui_a11y_perform(&layout, &grouped, 1, 1, &action, &result) == 1);
    assert(memcmp(&result, &before, sizeof result) == 0);
    assert(rmgui_focus_node(&layout, &focused) == 0 && focused == c && choice.focus == 0);
    assert(rmgui_a11y_perform(NULL, bindings, 3, 1, &action, &result) == -1);
    assert(memcmp(&result, &before, sizeof result) == 0);
    bindings[0].id = 100;
    assert(rmgui_a11y_perform(&layout, bindings, 3, 100, &action, &result) == -1);
    assert(memcmp(&result, &before, sizeof result) == 0);
    assert(rmgui_focus_node(&layout, &focused) == 0 && focused == c);
    assert(buttons[0].states == 0);
    bindings[0].id = 1;
    semantic.role = RMGUI_A11Y_ROLE_BUTTON; semantic.states = RMGUI_A11Y_STATE_DISABLED;
    assert(rmgui_layout_set_a11y(&layout, a, &semantic) == 0);
    assert(rmgui_layout_arrange(&layout, root, (rmgui_rect_t){0, 0, 100, 30}) == 0);
    action.kind = RMGUI_A11Y_ACTION_PRESS;
    assert(rmgui_a11y_perform(&layout, bindings, 3, 1, &action, &result) == 0);
    assert(result.kind == RMGUI_INPUT_RESULT_REFUSED && buttons[0].states == 0);

    assert(rmgui_layout_init(&layout, &storage.storage) == 0);
    scroll.key = 99; scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_HIDDEN; scroll.scale_percent = 100;
    assert(rmgui_layout_scroll_declare(&layout, 99, &scroll, &handle) == 0);
    declaration = node(100, RMGUI_LAYOUT_NODE_KIND_SCROLL, 30); declaration.scroll = handle;
    assert(rmgui_layout_add_root(&layout, &declaration, &root) == 0);
    declaration = node(101, RMGUI_LAYOUT_NODE_KIND_VBOX, 0);
    assert(rmgui_layout_add_child(&layout, root, &declaration, &a) == 0);
    declaration = node(102, RMGUI_LAYOUT_NODE_KIND_FIXED, 80);
    assert(rmgui_layout_add_child(&layout, a, &declaration, &b) == 0);
    declaration = node(3, RMGUI_LAYOUT_NODE_KIND_FIXED, 20);
    assert(rmgui_layout_add_child(&layout, a, &declaration, &c) == 0);
    assert(rmgui_layout_arrange(&layout, root, (rmgui_rect_t){0, 0, 30, 30}) == 0);
    state = rmgui_layout_scroll_state(&layout, handle);
    assert(state != NULL && state->offset_y == 0);
    result = act(&layout, &bindings[2], RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW, 0, NULL, 0);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE && state->offset_y == 70);
    assert(rmgui_layout_snapshot_node(&layout, c)->rect.y == 80);
    assert(act(&layout, &bindings[2], RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW, 0, NULL, 0).kind == RMGUI_INPUT_RESULT_NONE);
    assert(state->offset_y == 70);
    state->states = RMGUI_STYLE_STATE_DISABLED;
    assert(act(&layout, &bindings[2], RMGUI_A11Y_ACTION_SCROLL_INTO_VIEW, 0, NULL, 0).kind == RMGUI_INPUT_RESULT_REFUSED);
    assert(state->offset_y == 70);
    digest_scalar((uint64_t)state->offset_y);
}

static void context_model(void)
{
    rmgui_context_menu_item_t items[300];
    rmgui_context_menu_t menu;
    rmgui_a11y_record_t out = {0}, before;
    rmgui_a11y_binding_t binding = {0};
    rmgui_a11y_action_t action = {RMGUI_A11Y_ACTION_PRESS, 0, NULL, 0};
    rmgui_input_result_t result;
    rmgui_style_resolved_t style = {0};
    size_t i;
    for (i = 0; i < 300; ++i)
        items[i] = (rmgui_context_menu_item_t){"Custom command", -17, 0, 0};
    items[299].separator_before = 1;
    assert(rmgui_context_menu_init(&menu, items, 300) == 0);
    menu.focus = 299;
    assert(rmgui_a11y_from_context_menu(&menu, 299, NULL, &out) == 0);
    assert(out.set_size == 300 && out.pos_in_set == 300 &&
           strcmp(out.name, "Custom command") == 0 &&
           (out.states & RMGUI_A11Y_STATE_FOCUSED));
    assert(rmgui_a11y_from_context_menu(&menu, 299, "Override", &out) == 0);
    assert(strcmp(out.name, "Override") == 0);
    before = out;
    items[299].disabled = 2;
    assert(rmgui_a11y_from_context_menu(&menu, 0, NULL, &out) == -1);
    assert(memcmp(&out, &before, sizeof out) == 0);
    items[299].disabled = 0;
    style.item_height = 10;
    style.separator_gap = 4;
    binding.id = 1;
    binding.kind = RMGUI_A11Y_ELEMENT_CONTEXT_MENU;
    binding.element = &menu;
    binding.style = &style;
    binding.rect = (rmgui_rect_t){0, 0, 100, 3004};
    binding.item = 299;
    assert(rmgui_a11y_perform(NULL, &binding, 1, 1, &action, &result) == 0);
    assert(result.kind == RMGUI_INPUT_RESULT_ACTION && result.value == -17);
    items[299].disabled = 1;
    assert(rmgui_a11y_perform(NULL, &binding, 1, 1, &action, &result) == 0);
    assert(result.kind == RMGUI_INPUT_RESULT_REFUSED);
}

int main(int argc, char **argv)
{
    builders();
    actions();
    focus_and_scroll();
    context_model();
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        printf("digest=%08x\n", (unsigned)digest);
    else
        puts("a11y element contracts passed");
    return 0;
}
