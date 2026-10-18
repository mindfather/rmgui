#include "rmgui/rmgui.h"
#include "rmgui/style_schema.h"
#include "internal.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    rmgui_style_class_t class_id;
    const char *name;
    size_t offset;
    rmgui_style_states_t state;
} field_row_t;

/* One independently listed row per painted class colour. Motion colours are
 * resolved data, not paint by the element painters themselves. */
static const field_row_t FIELDS[] = {
    {RMGUI_STYLE_CLASS_BUTTON, "button.background", offsetof(rmgui_style_snapshot_t, button.background), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_BUTTON, "button.background_hover", offsetof(rmgui_style_snapshot_t, button.background_hover), RMGUI_STYLE_STATE_HOVER},
    {RMGUI_STYLE_CLASS_BUTTON, "button.background_pressed", offsetof(rmgui_style_snapshot_t, button.background_pressed), RMGUI_STYLE_STATE_PRESSED},
    {RMGUI_STYLE_CLASS_BUTTON, "button.text", offsetof(rmgui_style_snapshot_t, button.text), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_BUTTON, "button.overlay_disabled", offsetof(rmgui_style_snapshot_t, button.overlay_disabled), RMGUI_STYLE_STATE_DISABLED},
    {RMGUI_STYLE_CLASS_BUTTON, "button.border", offsetof(rmgui_style_snapshot_t, button.border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_BUTTON, "button.border_focused", offsetof(rmgui_style_snapshot_t, button.border_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_DROPDOWN, "dropdown.background", offsetof(rmgui_style_snapshot_t, dropdown.background), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_DROPDOWN, "dropdown.background_hover", offsetof(rmgui_style_snapshot_t, dropdown.background_hover), RMGUI_STYLE_STATE_HOVER},
    {RMGUI_STYLE_CLASS_DROPDOWN, "dropdown.text", offsetof(rmgui_style_snapshot_t, dropdown.text), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_DROPDOWN, "dropdown.background_disabled", offsetof(rmgui_style_snapshot_t, dropdown.background_disabled), RMGUI_STYLE_STATE_DISABLED},
    {RMGUI_STYLE_CLASS_DROPDOWN, "dropdown.border", offsetof(rmgui_style_snapshot_t, dropdown.border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_DROPDOWN, "dropdown.border_focused", offsetof(rmgui_style_snapshot_t, dropdown.border_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_DROPDOWN, "dropdown.chevron", offsetof(rmgui_style_snapshot_t, dropdown.chevron), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_SLIDER, "slider.track", offsetof(rmgui_style_snapshot_t, slider.track), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_SLIDER, "slider.track_filled", offsetof(rmgui_style_snapshot_t, slider.track_filled), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_SLIDER, "slider.thumb", offsetof(rmgui_style_snapshot_t, slider.thumb), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_SLIDER, "slider.thumb_pressed", offsetof(rmgui_style_snapshot_t, slider.thumb_pressed), RMGUI_STYLE_STATE_PRESSED},
    {RMGUI_STYLE_CLASS_SLIDER, "slider.tick", offsetof(rmgui_style_snapshot_t, slider.tick), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_SLIDER, "slider.thumb_border", offsetof(rmgui_style_snapshot_t, slider.thumb_border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_SLIDER, "slider.thumb_border_focused", offsetof(rmgui_style_snapshot_t, slider.thumb_border_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_CHOICE, "choice.indicator", offsetof(rmgui_style_snapshot_t, choice.indicator), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHOICE, "choice.indicator_hover", offsetof(rmgui_style_snapshot_t, choice.indicator_hover), RMGUI_STYLE_STATE_HOVER},
    {RMGUI_STYLE_CLASS_CHOICE, "choice.indicator_pressed", offsetof(rmgui_style_snapshot_t, choice.indicator_pressed), RMGUI_STYLE_STATE_PRESSED},
    {RMGUI_STYLE_CLASS_CHOICE, "choice.mark", offsetof(rmgui_style_snapshot_t, choice.mark), RMGUI_STYLE_STATE_SELECTED},
    {RMGUI_STYLE_CLASS_CHOICE, "choice.indicator_border", offsetof(rmgui_style_snapshot_t, choice.indicator_border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHOICE, "choice.indicator_border_focused", offsetof(rmgui_style_snapshot_t, choice.indicator_border_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_CHOICE, "choice.text", offsetof(rmgui_style_snapshot_t, choice.text), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHOICE, "choice.text_disabled", offsetof(rmgui_style_snapshot_t, choice.text_disabled), RMGUI_STYLE_STATE_DISABLED},
    {RMGUI_STYLE_CLASS_LIST_ROW, "list_row.background", offsetof(rmgui_style_snapshot_t, list_row.background), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_LIST_ROW, "list_row.background_hover", offsetof(rmgui_style_snapshot_t, list_row.background_hover), RMGUI_STYLE_STATE_HOVER},
    {RMGUI_STYLE_CLASS_LIST_ROW, "list_row.background_selected", offsetof(rmgui_style_snapshot_t, list_row.background_selected), RMGUI_STYLE_STATE_SELECTED},
    {RMGUI_STYLE_CLASS_LIST_ROW, "list_row.text", offsetof(rmgui_style_snapshot_t, list_row.text), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_LIST_ROW, "list_row.text_selected", offsetof(rmgui_style_snapshot_t, list_row.text_selected), RMGUI_STYLE_STATE_SELECTED},
    {RMGUI_STYLE_CLASS_LIST_ROW, "list_row.text_disabled", offsetof(rmgui_style_snapshot_t, list_row.text_disabled), RMGUI_STYLE_STATE_DISABLED},
    {RMGUI_STYLE_CLASS_LIST_ROW, "list_row.border", offsetof(rmgui_style_snapshot_t, list_row.border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_LIST_ROW, "list_row.border_focused", offsetof(rmgui_style_snapshot_t, list_row.border_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_TEXT_FIELD, "text_field.background", offsetof(rmgui_style_snapshot_t, text_field.background), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_TEXT_FIELD, "text_field.border", offsetof(rmgui_style_snapshot_t, text_field.border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_TEXT_FIELD, "text_field.border_focused", offsetof(rmgui_style_snapshot_t, text_field.border_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_TEXT_FIELD, "text_field.text", offsetof(rmgui_style_snapshot_t, text_field.text), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_TEXT_FIELD, "text_field.text_disabled", offsetof(rmgui_style_snapshot_t, text_field.text_disabled), RMGUI_STYLE_STATE_DISABLED},
    {RMGUI_STYLE_CLASS_TEXT_FIELD, "text_field.text_placeholder", offsetof(rmgui_style_snapshot_t, text_field.text_placeholder), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_TAB, "tab.background", offsetof(rmgui_style_snapshot_t, tab.background), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_TAB, "tab.background_hover", offsetof(rmgui_style_snapshot_t, tab.background_hover), RMGUI_STYLE_STATE_HOVER},
    {RMGUI_STYLE_CLASS_TAB, "tab.background_pressed", offsetof(rmgui_style_snapshot_t, tab.background_pressed), RMGUI_STYLE_STATE_PRESSED},
    {RMGUI_STYLE_CLASS_TAB, "tab.background_selected", offsetof(rmgui_style_snapshot_t, tab.background_selected), RMGUI_STYLE_STATE_SELECTED},
    {RMGUI_STYLE_CLASS_TAB, "tab.text", offsetof(rmgui_style_snapshot_t, tab.text), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_TAB, "tab.background_disabled", offsetof(rmgui_style_snapshot_t, tab.background_disabled), RMGUI_STYLE_STATE_DISABLED},
    {RMGUI_STYLE_CLASS_TAB, "tab.border", offsetof(rmgui_style_snapshot_t, tab.border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_TAB, "tab.border_focused", offsetof(rmgui_style_snapshot_t, tab.border_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_WINDOW, "window.title_highlight_focused", offsetof(rmgui_style_snapshot_t, window.title_highlight_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_WINDOW, "window.title_top_focused", offsetof(rmgui_style_snapshot_t, window.title_top_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_WINDOW, "window.title_bottom_focused", offsetof(rmgui_style_snapshot_t, window.title_bottom_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_WINDOW, "window.title_highlight", offsetof(rmgui_style_snapshot_t, window.title_highlight), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_WINDOW, "window.title_top", offsetof(rmgui_style_snapshot_t, window.title_top), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_WINDOW, "window.title_bottom", offsetof(rmgui_style_snapshot_t, window.title_bottom), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_WINDOW, "window.inner_border", offsetof(rmgui_style_snapshot_t, window.inner_border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_WINDOW, "window.border", offsetof(rmgui_style_snapshot_t, window.border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_WINDOW, "window.bevel_light", offsetof(rmgui_style_snapshot_t, window.bevel_light), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_WINDOW, "window.bevel_dark", offsetof(rmgui_style_snapshot_t, window.bevel_dark), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_WINDOW, "window.title_button", offsetof(rmgui_style_snapshot_t, window.title_button), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_WINDOW, "window.text", offsetof(rmgui_style_snapshot_t, window.text), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_WINDOW, "window.text_disabled", offsetof(rmgui_style_snapshot_t, window.text_disabled), RMGUI_STYLE_STATE_DISABLED},
    {RMGUI_STYLE_CLASS_WINDOW, "window.title_button_disabled", offsetof(rmgui_style_snapshot_t, window.title_button_disabled), RMGUI_STYLE_STATE_DISABLED},
    {RMGUI_STYLE_CLASS_WINDOW, "window.title_button_inactive", offsetof(rmgui_style_snapshot_t, window.title_button_inactive), RMGUI_STYLE_STATE_INACTIVE},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.background", offsetof(rmgui_style_snapshot_t, context_menu.background), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.item_background", offsetof(rmgui_style_snapshot_t, context_menu.item_background), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.item_background_hover", offsetof(rmgui_style_snapshot_t, context_menu.item_background_hover), RMGUI_STYLE_STATE_HOVER},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.item_background_pressed", offsetof(rmgui_style_snapshot_t, context_menu.item_background_pressed), RMGUI_STYLE_STATE_PRESSED},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.item_background_selected", offsetof(rmgui_style_snapshot_t, context_menu.item_background_selected), RMGUI_STYLE_STATE_SELECTED},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.text", offsetof(rmgui_style_snapshot_t, context_menu.text), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.text_selected", offsetof(rmgui_style_snapshot_t, context_menu.text_selected), RMGUI_STYLE_STATE_SELECTED},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.text_disabled", offsetof(rmgui_style_snapshot_t, context_menu.text_disabled), RMGUI_STYLE_STATE_DISABLED},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.border", offsetof(rmgui_style_snapshot_t, context_menu.border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.item_border_focused", offsetof(rmgui_style_snapshot_t, context_menu.item_border_focused), RMGUI_STYLE_STATE_FOCUSED},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "context_menu.separator", offsetof(rmgui_style_snapshot_t, context_menu.separator), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.background", offsetof(rmgui_style_snapshot_t, chart.background), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.grid", offsetof(rmgui_style_snapshot_t, chart.grid), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.grid_strong", offsetof(rmgui_style_snapshot_t, chart.grid_strong), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.border", offsetof(rmgui_style_snapshot_t, chart.border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.crosshair", offsetof(rmgui_style_snapshot_t, chart.crosshair), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.series[0]", offsetof(rmgui_style_snapshot_t, chart.series[0]), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.series[1]", offsetof(rmgui_style_snapshot_t, chart.series[1]), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.series[2]", offsetof(rmgui_style_snapshot_t, chart.series[2]), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.series[3]", offsetof(rmgui_style_snapshot_t, chart.series[3]), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.series[4]", offsetof(rmgui_style_snapshot_t, chart.series[4]), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.series[5]", offsetof(rmgui_style_snapshot_t, chart.series[5]), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.up", offsetof(rmgui_style_snapshot_t, chart.up), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_CHART, "chart.down", offsetof(rmgui_style_snapshot_t, chart.down), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_PROGRESS, "progress.track", offsetof(rmgui_style_snapshot_t, progress.track), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_PROGRESS, "progress.fill", offsetof(rmgui_style_snapshot_t, progress.fill), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_PROGRESS, "progress.fill_disabled", offsetof(rmgui_style_snapshot_t, progress.fill_disabled), RMGUI_STYLE_STATE_DISABLED},
    {RMGUI_STYLE_CLASS_PROGRESS, "progress.border", offsetof(rmgui_style_snapshot_t, progress.border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_PROGRESS, "progress.text", offsetof(rmgui_style_snapshot_t, progress.text), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_SCROLLBAR, "scrollbar.track", offsetof(rmgui_style_snapshot_t, scrollbar.track), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_SCROLLBAR, "scrollbar.border", offsetof(rmgui_style_snapshot_t, scrollbar.border), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_SCROLLBAR, "scrollbar.thumb", offsetof(rmgui_style_snapshot_t, scrollbar.thumb), RMGUI_STYLE_STATE_NORMAL},
    {RMGUI_STYLE_CLASS_SCROLLBAR, "scrollbar.thumb_hover", offsetof(rmgui_style_snapshot_t, scrollbar.thumb_hover), RMGUI_STYLE_STATE_HOVER},
    {RMGUI_STYLE_CLASS_SCROLLBAR, "scrollbar.thumb_pressed", offsetof(rmgui_style_snapshot_t, scrollbar.thumb_pressed), RMGUI_STYLE_STATE_PRESSED},
    {RMGUI_STYLE_CLASS_SCROLLBAR, "scrollbar.thumb_disabled", offsetof(rmgui_style_snapshot_t, scrollbar.thumb_disabled), RMGUI_STYLE_STATE_DISABLED},
 };

size_t rmgui_conf_test_field_row_count(void)
{
    return sizeof FIELDS / sizeof FIELDS[0];
}

static const rmgui_style_field_t *color_row(size_t offset)
{
    size_t i;
    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        if (row->offset == offset && row->kind == RMGUI_STYLE_FIELD_KIND_COLOR)
            return row;
    }
    return NULL;
}

/* Colour rows the static sheet cannot paint, so T3 does not list them: the
 * motion colours are resolved data; the window shadow and the per-control
 * hover and pressed faces belong to rmgui_window_frame_paint_shadow and to
 * per-control interaction (tests/window_frame_parts.c); SCROLLBAR arrow,
 * glyph and grip colours need declared arrows and grips, which the builtin
 * geometry the specimen pane uses has none of (tests/scroll_parts.c). */
static int painted_by_sheet(const char *name)
{
    static const char *const elsewhere[] = {
        "hover-glow", "lift-shadow", "shadow", "title-button-hover",
        "title-button-pressed", "arrow", "arrow-hover", "arrow-pressed",
        "arrow-disabled", "glyph", "glyph-disabled", "grip"
    };
    size_t i;
    for (i = 0; i < sizeof elsewhere / sizeof elsewhere[0]; ++i)
        if (strcmp(name, elsewhere[i]) == 0)
            return 0;
    return 1;
}

int rmgui_conf_test_check_fields(const rmgui_style_snapshot_t *s)
{
    static const size_t counts[RMGUI_STYLE_CLASS_COUNT] = {7, 7, 7, 8, 8, 6, 8, 15, 11, 13, 5, 6};
    rmgui_fb_t base = {0}, changed = {0};
    size_t i, j;
    int fail = 0;

    for (i = 0; i < RMGUI_STYLE_CLASS_COUNT; ++i) {
        size_t found = 0;
        size_t schema_colors = 0;
        size_t n;
        const rmgui_style_field_t *fields = rmgui_style_schema_section_fields(
            rmgui_style_schema_class_section((rmgui_style_class_t)i), &n);
        for (j = 0; j < n; ++j)
            schema_colors += fields[j].kind == RMGUI_STYLE_FIELD_KIND_COLOR &&
                             painted_by_sheet(rmgui_style_field_name(&fields[j]));
        for (j = 0; j < sizeof FIELDS / sizeof FIELDS[0]; ++j)
            found += FIELDS[j].class_id == (rmgui_style_class_t)i;
        ++rmgui_conf_test_checks;
        if (found != counts[i] || schema_colors != counts[i]) {
            fprintf(stderr, "T3 class %zu: %zu independently listed, %zu schema colours, expected %zu\n",
                    i, found, schema_colors, counts[i]);
            ++fail;
        }
    }
    if (fail != 0)
        return fail;
    if (rmgui_fb_alloc(&base, CELL_W, CELL_H) != 0 ||
        rmgui_fb_alloc(&changed, CELL_W, CELL_H) != 0) {
        rmgui_fb_free(&base);
        rmgui_fb_free(&changed);
        return 1;
    }
    for (i = 0; i < sizeof FIELDS / sizeof FIELDS[0]; ++i) {
        const field_row_t *entry = &FIELDS[i];
        const rmgui_style_field_t *field = color_row(entry->offset);
        rmgui_style_snapshot_t candidate = *s;
        rmgui_conf_test_declared_t before, after;
        rmgui_color_t color;
        if (field == NULL) {
            fprintf(stderr, "T3 no schema row for %s\n", entry->name);
            ++fail;
            continue;
        }
        color = rmgui_style_field_color(&candidate, field);
        color.r ^= 0xffu;
        if (!rmgui_style_field_set_color(&candidate, field, color) ||
            rmgui_conf_test_validate(&candidate, entry->name) != 0 ||
            rmgui_conf_test_render_cell(&base, entry->class_id, entry->state, s) != 0 ||
            rmgui_conf_test_render_cell(&changed, entry->class_id, entry->state, &candidate) != 0) {
            ++fail;
            continue;
        }
        rmgui_conf_test_declared(s, entry->class_id, entry->state, &before);
        rmgui_conf_test_declared(&candidate, entry->class_id, entry->state, &after);
        ++rmgui_conf_test_checks;
        if (memcmp(base.pixels, changed.pixels,
                   CELL_W * CELL_H * RMGUI_FB_BYTES_PER_PIXEL) == 0 ||
            memcmp(&before, &after, sizeof before) == 0) {
            fprintf(stderr, "T3 %s did not change its %s specimen and declaration\n",
                    entry->name, rmgui_conf_test_entry_of(entry->class_id)->name);
            ++fail;
        }
    }
    rmgui_fb_free(&base);
    rmgui_fb_free(&changed);
    return fail;
}

int rmgui_conf_test_check_desktop(const rmgui_style_snapshot_t *s)
{
    const rmgui_style_field_t *rows;
    rmgui_desktop_style_resolved_t original, altered;
    rmgui_fb_t base = {0}, changed = {0};
    size_t count, i;
    int fail = 0;

    rows = rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_DESKTOP, &count);
    if (rows == NULL || count != 30 ||
        rmgui_style_resolve_desktop(s, SHEET_SCALE, &original) != 0 ||
        rmgui_fb_alloc(&base, CELL_W, CELL_H) != 0 ||
        rmgui_fb_alloc(&changed, CELL_W, CELL_H) != 0) {
        rmgui_fb_free(&base);
        rmgui_fb_free(&changed);
        return 1;
    }
    for (i = 0; i < count; ++i) {
        const rmgui_style_field_t *row = &rows[i];
        const char *name = rmgui_style_field_name(row);
        rmgui_style_snapshot_t candidate = *s;
        if (strcmp(name, "cursor-palette-0") == 0 ||
            strcmp(name, "start-orb-palette-0") == 0)
            continue; /* reserved transparent sprite keys */
        if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
            rmgui_color_t color = rmgui_style_field_color(&candidate, row);
            color.r ^= 0x5au;
            (void)rmgui_style_field_set_color(&candidate, row, color);
        } else {
            int current = rmgui_style_field_int(&candidate, row);
            (void)rmgui_style_field_set_int(&candidate, row,
                                           current == row->max ? current - 1 : current + 1);
        }
        ++rmgui_conf_test_checks;
        if (rmgui_conf_test_validate(&candidate, name) != 0 ||
            rmgui_style_resolve_desktop(&candidate, SHEET_SCALE, &altered) != 0 ||
            rmgui_conf_test_render_cell(&base, RMGUI_STYLE_CLASS_WINDOW, 0, s) != 0 ||
            rmgui_conf_test_render_cell(&changed, RMGUI_STYLE_CLASS_WINDOW, 0,
                                        &candidate) != 0) {
            ++fail;
            continue;
        }
        if (memcmp(&original, &altered, sizeof original) == 0 ||
            memcmp(base.pixels, changed.pixels,
                   CELL_W * CELL_H * RMGUI_FB_BYTES_PER_PIXEL) != 0) {
            fprintf(stderr, "T3 desktop.%s must change desktop resolution, not window chrome\n",
                    name);
            ++fail;
        }
    }
    rmgui_fb_free(&base);
    rmgui_fb_free(&changed);
    return fail;
}

int rmgui_conf_test_check_focus_unnotable(const rmgui_style_snapshot_t *s)
{
    rmgui_style_resolved_t plain, focused;
    unsigned st;
    int fail = 0;
    int unnotable;
    if (rmgui_style_resolve(s, RMGUI_STYLE_CLASS_BUTTON, 0, SHEET_FONT_PX,
                            SHEET_SCALE, &plain) != 0 ||
        rmgui_style_resolve(s, RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_FOCUSED,
                            SHEET_FONT_PX, SHEET_SCALE, &focused) != 0)
        return 1;
    unnotable = memcmp(&plain.border, &focused.border, sizeof plain.border) == 0;
    for (st = 0; st < STATE_SET_COUNT; ++st) {
        if (!(st & RMGUI_STYLE_STATE_FOCUSED))
            continue;
        if (rmgui_style_resolve(s, RMGUI_STYLE_CLASS_BUTTON, st, SHEET_FONT_PX,
                                SHEET_SCALE, &focused) != 0 ||
            rmgui_style_resolve(s, RMGUI_STYLE_CLASS_BUTTON,
                                st & ~(unsigned)RMGUI_STYLE_STATE_FOCUSED,
                                SHEET_FONT_PX, SHEET_SCALE, &plain) != 0)
            return fail + 1;
        /* The declaration decides: border_focused equal to border (or an
         * equal reference) must change nothing but the recorded set; a
         * distinct authored stroke must show in the focused border. */
        ++rmgui_conf_test_checks;
        if (focused.states != st ||
            (!unnotable && memcmp(&focused.border, &plain.border,
                                  sizeof plain.border) == 0)) {
            fprintf(stderr, "T10 BUTTON/%u focused stroke violates the declaration\n", st);
            ++fail;
        }
        focused.states = plain.states;
        if (unnotable && memcmp(&focused, &plain, sizeof plain) != 0) {
            fprintf(stderr, "T10 BUTTON/%u focus changes more than the state set\n", st);
            ++fail;
        }
    }
    return fail;
}
