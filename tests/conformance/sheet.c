/*
 * rmgui_conformance/sheet.c — the specimen sheet of the RMGui conformance
 * harness (contract in internal.h).
 *
 * Responsibility: the specimen table (one row per rmgui_style_class_t, in class
 * order; completeness.c ties its length to RMGUI_STYLE_CLASS_COUNT), the sheet
 * geometry (columns are classes, rows are state SETS), the kernel-arranged
 * window-frame chrome, the per-cell paint dispatch over the extracted
 * painters, the whole-sheet and single-cell renderers, and the T5
 * determinism check (two fresh renders byte-identical; --sheet writes the
 * raster the gate script hashes across processes and targets).
 *
 * State owner: the const specimen table rmgui_conf_test_classes[] and the
 * const range-slider detents rmgui_conf_test_detents[] — the only family
 * definitions here; nothing mutable.
 *
 * Dependencies: ui_widget.h (painters, framebuffers), the style schema for
 * rmgui_style_resolve, uifont.h for label metrics, internal.h. Test-only: the
 * product never includes or links this unit.
 */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <string.h>

#include "rmgui/style_schema.h"
#include "rmgui/font.h"

/* Family fixture contract: geometry, oracle, counters and assertions. */
#include "internal.h"

/*
 * One row per rmgui_style_class_t; the length assertion in check_completeness()
 * ties this table to the enum.
 */
const rmgui_conf_test_class_entry_t rmgui_conf_test_classes[] = {
    {RMGUI_STYLE_CLASS_BUTTON, "BUTTON", 1, NULL},
    {RMGUI_STYLE_CLASS_DROPDOWN, "DROPDOWN", 1, NULL},
    {RMGUI_STYLE_CLASS_SLIDER, "SLIDER", 1, NULL},
    {RMGUI_STYLE_CLASS_RADIO, "RADIO", 1, NULL},
    {RMGUI_STYLE_CLASS_LIST_ROW, "LIST_ROW", 1, NULL},
    {RMGUI_STYLE_CLASS_FIELD, "FIELD", 1, NULL},
    {RMGUI_STYLE_CLASS_TAB, "TAB", 1, NULL},
    {RMGUI_STYLE_CLASS_WINDOW_FRAME, "WINDOW_FRAME", 1, NULL},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "CONTEXT_MENU", 1, NULL},
};

size_t rmgui_conf_test_class_count(void)
{
    return sizeof rmgui_conf_test_classes / sizeof rmgui_conf_test_classes[0];
}

/* Sheet columns are the library classes, in class order. */
size_t rmgui_conf_test_library_classes(void)
{
    size_t i;
    size_t count = 0;
    for (i = 0; i < sizeof rmgui_conf_test_classes / sizeof rmgui_conf_test_classes[0]; ++i)
        if (rmgui_conf_test_classes[i].library)
            ++count;
    return count;
}

int rmgui_conf_test_column_of(rmgui_style_class_t class_id)
{
    size_t i;
    int column = 0;
    for (i = 0; i < sizeof rmgui_conf_test_classes / sizeof rmgui_conf_test_classes[0]; ++i) {
        if (!rmgui_conf_test_classes[i].library)
            continue;
        if (rmgui_conf_test_classes[i].class_id == class_id)
            return column;
        ++column;
    }
    return -1;
}

const rmgui_conf_test_class_entry_t *rmgui_conf_test_entry_of(rmgui_style_class_t class_id)
{
    size_t i;
    for (i = 0; i < sizeof rmgui_conf_test_classes / sizeof rmgui_conf_test_classes[0]; ++i)
        if (rmgui_conf_test_classes[i].class_id == class_id)
            return &rmgui_conf_test_classes[i];
    return NULL;
}

rmgui_rect_t rmgui_conf_test_cell_rect(rmgui_style_class_t class_id, rmgui_style_states_t state)
{
    rmgui_rect_t r;
    r.x = GUTTER + rmgui_conf_test_column_of(class_id) * (CELL_W + GUTTER);
    r.y = GUTTER + (int)state * (CELL_H + GUTTER);
    r.w = CELL_W;
    r.h = CELL_H;
    return r;
}

int rmgui_conf_test_sheet_width(void)
{
    return GUTTER + (int)rmgui_conf_test_library_classes() * (CELL_W + GUTTER);
}

int rmgui_conf_test_sheet_height(void)
{
    return GUTTER + (int)STATE_SET_COUNT * (CELL_H + GUTTER);
}

/* ----------------------------------------------------------- the painters */

rmgui_rect_t rmgui_conf_test_top_half(rmgui_rect_t r)
{
    r.h /= 2;
    return r;
}

rmgui_rect_t rmgui_conf_test_bottom_half(rmgui_rect_t r)
{
    r.y += r.h / 2;
    r.h -= r.h / 2;
    return r;
}

rmgui_rect_t rmgui_conf_test_left_half(rmgui_rect_t r)
{
    r.w /= 2;
    return r;
}

rmgui_rect_t rmgui_conf_test_right_half(rmgui_rect_t r)
{
    r.x += r.w / 2;
    r.w -= r.w / 2;
    return r;
}

/* Detents of the range slider specimen, in its own value domain. */
const double rmgui_conf_test_detents[2] = {0.25, 0.75};

/*
 * The WINDOW_FRAME specimen: one window declared into its own cell and
 * arranged by the kernel exactly the way the shell arranges its windows
 * (wm.c:799-901 declares, rmgui_window_frame_catalog arranges, rmgui_window_frame_paint
 * paints). The cell is the desktop, the window fills it, and nothing else is
 * declared: the taskbar, tray and clock the catalog also arranges belong to
 * wm.c, which is what the host-owned T3 rows say.
 */
#define FRAME_TASKBAR_H 24
#define FRAME_CURSOR_W 12
#define FRAME_CURSOR_H 20

int rmgui_conf_test_frame_chrome(rmgui_rect_t r, const rmgui_style_resolved_t *rs,
                        rmgui_window_frame_catalog_t *out)
{
    rmgui_window_frame_decl_t declaration;

    memset(&declaration, 0, sizeof declaration);
    declaration.desktop = r;
    rmgui_window_frame_metrics(rs, FRAME_TASKBAR_H, 0, FRAME_CURSOR_W,
                             FRAME_CURSOR_H, &declaration.metrics);
    declaration.window_count = 1;
    declaration.taskbar_count = 0;
    declaration.cursor_x = r.x;
    declaration.cursor_y = r.y;
    declaration.windows[0].frame = r;
    declaration.windows[0].title_label_w =
        rmgui_font_measure(SPECIMEN_TEXT, rs->font_px);
    return rmgui_window_frame_catalog(&declaration, out);
}

static void paint_cell(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_style_class_t class_id,
                       const rmgui_style_resolved_t *rs,
                       const rmgui_style_snapshot_t *s)
{
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        rmgui_button_paint(fb, r, r, rs, SPECIMEN_TEXT, rs->font_px, rs->pad_x,
                         rs->pad_y);
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        rmgui_dropdown_paint(fb, r, r, rs, SPECIMEN_TEXT, 1,
                               s->dropdown.chevron_w, rs->focus);
        break;
    case RMGUI_STYLE_CLASS_SLIDER:
        /* Both slider painters live in one cell: the integer slider is the
         * only one that paints the declared border on the thumb, the range
         * slider the only one that paints detent notches and the focus-colored
         * thumb border (ui_widget.h:59-68). */
        rmgui_slider_paint_int(fb, rmgui_conf_test_top_half(r), rs, 1, 2);
        rmgui_slider_paint(fb, rmgui_conf_test_bottom_half(r), rs, 0.5, 0.0, 1.0, rmgui_conf_test_detents,
                               sizeof rmgui_conf_test_detents / sizeof rmgui_conf_test_detents[0]);
        break;
    case RMGUI_STYLE_CLASS_RADIO:
        rmgui_choice_paint(fb, rmgui_conf_test_left_half(r), r, rs, SPECIMEN_TEXT, rs->font_px,
                         (r.h - rmgui_font_line_height(rs->font_px)) / 2, 0);
        rmgui_choice_paint(fb, rmgui_conf_test_right_half(r), r, rs, SPECIMEN_TEXT, rs->font_px,
                         (r.h - rmgui_font_line_height(rs->font_px)) / 2, 1);
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        rmgui_list_row_paint(fb, r, r, rs, SPECIMEN_TEXT, rs->font_px);
        break;
    case RMGUI_STYLE_CLASS_FIELD:
        rmgui_paint_box(fb, r, rs);
        break;
    case RMGUI_STYLE_CLASS_TAB:
        rmgui_tab_paint(fb, r, r, rs, SPECIMEN_TEXT);
        break;
    case RMGUI_STYLE_CLASS_WINDOW_FRAME: {
        rmgui_window_frame_catalog_t chrome;
        if (rmgui_conf_test_frame_chrome(r, rs, &chrome) == 0)
            rmgui_window_frame_paint(fb, &chrome.windows[0], rs, SPECIMEN_TEXT,
                                   rs->font_px);
        break;
    }
    case RMGUI_STYLE_CLASS_CONTEXT_MENU: {
        rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT];
        size_t action;
        for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action)
            actions[action] = *rs;
        rmgui_context_menu_paint(fb, r, r, rs, actions);
        break;
    }
    default:
        break;
    }
}

/*
 * Render the whole specimen sheet from the installed declaration.
 */
int rmgui_conf_test_render_sheet(rmgui_fb_t *fb, const rmgui_style_snapshot_t *s)
{
    size_t i;
    rmgui_style_states_t st;

    rmgui_fb_clear(fb, BG_R, BG_G, BG_B, BG_A);
    for (i = 0; i < sizeof rmgui_conf_test_classes / sizeof rmgui_conf_test_classes[0]; ++i) {
        if (!rmgui_conf_test_classes[i].library)
            continue;
        for (st = 0; st < STATE_SET_COUNT; ++st) {
            rmgui_style_resolved_t rs;
            rmgui_rect_t r = rmgui_conf_test_cell_rect(rmgui_conf_test_classes[i].class_id, st);
            if (rmgui_style_resolve(s, rmgui_conf_test_classes[i].class_id, st, SHEET_FONT_PX,
                                 SHEET_SCALE, &rs) != 0) {
                fprintf(stderr,
                        "rmgui-conformance: FAIL -- %s/%s did not resolve\n",
                        rmgui_conf_test_classes[i].name, rmgui_conf_test_state_name(st).text);
                return -1;
            }
            paint_cell(fb, r, rmgui_conf_test_classes[i].class_id, &rs, s);
        }
    }
    return 0;
}

/*
 * One cell of the same sheet, painted into its own CELL_W x CELL_H surface at
 * the origin. T3 compares a single cell before and after a mutation, and a
 * 32 x 9 sheet is 288 cells: rendering only the cell under test is the same
 * comparison for a 250th of the work, which is what keeps the wasm parity arm
 * (T6, the same C under node) inside a sane runtime.
 */
int rmgui_conf_test_render_cell(rmgui_fb_t *fb, rmgui_style_class_t class_id,
                       rmgui_style_states_t st, const rmgui_style_snapshot_t *s)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t r;

    r.x = 0;
    r.y = 0;
    r.w = CELL_W;
    r.h = CELL_H;
    rmgui_fb_clear(fb, BG_R, BG_G, BG_B, BG_A);
    if (rmgui_style_resolve(s, class_id, st, SHEET_FONT_PX, SHEET_SCALE,
                         &rs) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- %s/%s did not resolve\n",
                rmgui_conf_test_entry_of(class_id)->name, rmgui_conf_test_state_name(st).text);
        return -1;
    }
    paint_cell(fb, r, class_id, &rs, s);
    return 0;
}

/* -------------------------------------------------------------------- T5 */

int rmgui_conf_test_check_determinism(rmgui_fb_t *a, rmgui_fb_t *b,
                             const char *sheet_path)
{
    size_t len = (size_t)a->width * (size_t)a->height *
                 (size_t)RMGUI_FB_BYTES_PER_PIXEL;

    if (rmgui_conf_test_render_sheet(a, rmgui_style_current()) != 0 ||
        rmgui_conf_test_render_sheet(b, rmgui_style_current()) != 0)
        return 1;
    ++rmgui_conf_test_checks;
    if (memcmp(a->pixels, b->pixels, len) != 0) {
        size_t i;
        for (i = 0; i < len; ++i) {
            if (a->pixels[i] != b->pixels[i])
                break;
        }
        fprintf(stderr,
                "rmgui-conformance: FAIL -- T5 two renders of the same "
                "declaration differ, first at byte %zu (%d vs %d)\n",
                i, a->pixels[i], b->pixels[i]);
        return 1;
    }
    if (sheet_path != NULL) {
        FILE *out = fopen(sheet_path, "wb");
        if (out == NULL || fwrite(a->pixels, 1, len, out) != len ||
            fclose(out) != 0) {
            if (out != NULL)
                (void)fclose(out);
            fprintf(stderr,
                    "rmgui-conformance: FAIL -- T5 could not write the sheet "
                    "raster to %s\n",
                    sheet_path);
            return 1;
        }
        printf("rmgui-conformance: T5 sheet raster %zu bytes -> %s\n", len,
               sheet_path);
    }
    return 0;
}
