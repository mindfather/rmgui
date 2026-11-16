/* Caller-defined element capacities and type-width refusal contracts. */
#include <rmgui/choice.h>
#include <rmgui/tab.h>
#include <rmgui/list_row.h>
#include <rmgui/dropdown.h>
#include <rmgui/window_frame.h>
#include <rmgui/chart_flame.h>

#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static void strips_and_choices(void)
{
    static rmgui_tab_item_t items[500];
    static uint64_t saved[500];
    static uint8_t disabled[500], selected[500];
    static rmgui_rect_t rects[500];
    rmgui_tab_t tabs, before;
    rmgui_choice_t choices, choice_before;
    rmgui_input_t input = {0};
    rmgui_input_result_t result;
    for (size_t i = 0; i < 500; ++i) {
        items[i] = (rmgui_tab_item_t){i + 1, i + 1001, 0};
        rects[i] = (rmgui_rect_t){(int)i, 0, 1, 1};
    }
    assert(rmgui_tab_init(&tabs, items, 500, saved, disabled, 500, 499) == 0);
    rmgui_tab_viewport(&tabs, 5);
    assert(tabs.first_visible == 495 && tabs.visible_count == 5);
    assert(rmgui_tab_select(&tabs, 256, 100000, RMGUI_TAB_FOCUS_KEEP, NULL) == 0);
    assert(saved[499] == 100000 && tabs.selected == 256);
    before = tabs;
    saved[0] = 77;
    assert(rmgui_tab_init(&tabs, items, 500, saved, disabled, 499, 0) == -1);
    assert(memcmp(&tabs, &before, sizeof tabs) == 0 && saved[0] == 77);
    disabled[499] = 1;
    assert(rmgui_tab_select(&tabs, 499, 0, RMGUI_TAB_FOCUS_KEEP, NULL) == -1);
    assert(memcmp(&tabs, &before, sizeof tabs) == 0);

    selected[499] = 1;
    assert(rmgui_choice_init(&choices, RMGUI_CHOICE_KIND_RADIO, 500,
                              selected, 500) == 0);
    input.kind = RMGUI_INPUT_KIND_KEY;
    input.u.key.key = RMGUI_INPUT_KEY_DOWN;
    result = rmgui_choice_input(&choices, rects, &input);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE && result.value == 0);
    assert(selected[0] == 1 && selected[499] == 0);
    choice_before = choices;
    assert(rmgui_choice_init(&choices, RMGUI_CHOICE_KIND_RADIO, 500,
                              selected, 499) == -1);
    assert(memcmp(&choices, &choice_before, sizeof choices) == 0 && selected[0]);
    selected[10] = 1;
    assert(rmgui_choice_init(&choices, RMGUI_CHOICE_KIND_RADIO, 500,
                              selected, 500) == -1);
}

static void indexed_collections(void)
{
    static rmgui_rect_t rows[100000];
    rmgui_list_row_t list, before;
    rmgui_dropdown_t dropdown, dropdown_before;
    rmgui_input_t input = {0};
    rmgui_input_result_t result;
    assert(rmgui_list_row_init(&list, 100000, 99999) == 0);
    input.kind = RMGUI_INPUT_KIND_KEY;
    input.u.key.key = RMGUI_INPUT_KEY_HOME;
    result = rmgui_list_row_input(&list, rows, &input);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE && result.value == 0);
    input.u.key.key = RMGUI_INPUT_KEY_END;
    result = rmgui_list_row_input(&list, rows, &input);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE && result.value == 99999);
    before = list;
    assert(rmgui_list_row_init(&list, (size_t)INT_MAX + 1, 0) == -1);
    assert(memcmp(&list, &before, sizeof list) == 0);
    assert(rmgui_dropdown_init(&dropdown, 100000, 10, 99999) == 0);
    input.u.key.key = RMGUI_INPUT_KEY_ENTER;
    result = rmgui_dropdown_input(&dropdown, (rmgui_rect_t){0, 0, 10, 10}, NULL, &input);
    assert(result.kind == RMGUI_INPUT_RESULT_OPEN && dropdown.first_visible == 99990);
    result = rmgui_dropdown_input(&dropdown, (rmgui_rect_t){0, 0, 10, 10}, NULL, &input);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE && result.value == 99999);
    dropdown_before = dropdown;
    assert(rmgui_dropdown_init(&dropdown, (size_t)INT_MAX + 1, 10, 0) == -1);
    assert(memcmp(&dropdown, &dropdown_before, sizeof dropdown) == 0);
}

static void desktop_catalog(void)
{
    static rmgui_window_frame_window_decl_t windows[300];
    static rmgui_window_frame_window_t arranged[300];
    static rmgui_rect_t cells[300], labels[300], separators[300], tray[10];
    rmgui_window_frame_decl_t declaration = {0};
    rmgui_window_frame_catalog_t catalog = {
        .windows = arranged, .window_capacity = 300,
        .taskbar_cells = cells, .taskbar_labels = labels,
        .taskbar_separators = separators, .taskbar_capacity = 300,
        .tray_cells = tray, .tray_capacity = 10
    }, before;
    rmgui_window_frame_window_t last;
    declaration.desktop = (rmgui_rect_t){0, 0, 1000, 1000};
    declaration.windows = windows;
    declaration.window_count = declaration.taskbar_count = 300;
    declaration.metrics = (rmgui_window_frame_metrics_t){
        .border_width = 1, .inner_border_inset = 1,
        .title_height = 10, .content_top = 11,
        .title_button_width = 5, .title_button_height = 5,
        .title_button_margin_right = 1, .title_button_top = 1,
        .card_close_margin_right_pct = 1, .card_close_size_pct = 10,
        .resize_corner_size = 4, .resize_edge_width = 1,
        .title_label_top = 1, .font_height = 10,
        .cursor_width = 1, .cursor_height = 1,
        .taskbar_height = 10, .tray_count = 10, .tray_cell_width = 1
    };
    for (size_t i = 0; i < 300; ++i) {
        windows[i].frame = (rmgui_rect_t){0, 20, 100, 100};
        windows[i].flags = RMGUI_WINDOW_FRAME_CLOSE;
        windows[i].taskbar_desired_w = 1;
        windows[i].taskbar_min_w = 1;
    }
    assert(rmgui_window_frame_catalog(&declaration, &catalog) == 0);
    assert(catalog.window_count == 300 && catalog.tray_count == 10);
    last = arranged[299];
    catalog.window_capacity = 299;
    before = catalog;
    assert(rmgui_window_frame_catalog(&declaration, &catalog) == -1);
    assert(memcmp(&catalog, &before, sizeof catalog) == 0);
    assert(memcmp(&last, &arranged[299], sizeof last) == 0);
    catalog.window_capacity = 300;
    catalog.tray_capacity = 9;
    before = catalog;
    assert(rmgui_window_frame_catalog(&declaration, &catalog) == -1);
    assert(memcmp(&catalog, &before, sizeof catalog) == 0);
}

static void deep_flames(void)
{
    rmgui_chart_frame_t frames[128];
    rmgui_rect_t rect = {0, 0, 100, 128};
    size_t index = SIZE_MAX;
    for (size_t i = 0; i < 128; ++i)
        frames[i] = (rmgui_chart_frame_t){i ? (int32_t)i - 1 : -1, NULL, 0, 1};
    assert(rmgui_chart_flame_hit(&rect, frames, 128, 1, 50, 127, &index) == 0);
    assert(index == 127);
    frames[0].parent = 127;
    index = SIZE_MAX;
    assert(rmgui_chart_flame_hit(&rect, frames, 128, 1, 50, 127, &index) == -1);
    assert(index == SIZE_MAX);
    assert(rmgui_chart_flame_hit(&rect, frames, (size_t)INT32_MAX + 1,
                                  1, 50, 127, &index) == -1);
    assert(index == SIZE_MAX);
}

int main(int argc, char **argv)
{
    strips_and_choices();
    indexed_collections();
    desktop_catalog();
    deep_flames();
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        puts("digest=0e1eca9a");
    else
        puts("element capacity: all contracts hold");
    return 0;
}
