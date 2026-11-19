/*
 * tests/conformance/sheet.c — the specimen sheet of the RMGui conformance
 * harness (contract in internal.h).
 *
 * Responsibility: the specimen table (one row per rmgui_style_class_t, in class
 * order; completeness.c ties its length to RMGUI_STYLE_CLASS_COUNT), the sheet
 * geometry (columns are classes, rows are state SETS), the arranged
 * window chrome, the per-cell paint dispatch over the library's
 * element painters, the whole-sheet and single-cell renderers, and the T5
 * determinism check (two fresh renders byte-identical; --sheet writes the
 * raster the gate script hashes across processes and targets).
 *
 * State owner: the const specimen table rmgui_conf_test_classes[] and the
 * const detent-slider detents rmgui_conf_test_detents[] — the only family
 * definitions here; nothing mutable.
 *
 * Dependencies: the installed rmgui headers (elements, style, font),
 * internal.h. Test-only: the product never includes or links this unit.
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
    {RMGUI_STYLE_CLASS_CHOICE, "CHOICE", 1, NULL},
    {RMGUI_STYLE_CLASS_LIST_ROW, "LIST_ROW", 1, NULL},
    {RMGUI_STYLE_CLASS_TEXT_FIELD, "TEXT_FIELD", 1, NULL},
    {RMGUI_STYLE_CLASS_TAB, "TAB", 1, NULL},
    {RMGUI_STYLE_CLASS_WINDOW, "WINDOW", 1, NULL},
    {RMGUI_STYLE_CLASS_CONTEXT_MENU, "CONTEXT_MENU", 1, NULL},
    {RMGUI_STYLE_CLASS_CHART, "CHART", 1, NULL},
    {RMGUI_STYLE_CLASS_PROGRESS, "PROGRESS", 1, NULL},
    {RMGUI_STYLE_CLASS_SCROLLBAR, "SCROLLBAR", 1, NULL},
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

/* Detents of the detent slider specimen, in its value domain. */
const int64_t rmgui_conf_test_detents[2] = {1, 3};

/* The WINDOW specimen: one window filling its cell, arranged by the
 * element with the specimen text as its measured title. */
int rmgui_conf_test_frame_chrome(rmgui_rect_t r, const rmgui_style_resolved_t *rs,
                                 rmgui_window_frame_window_t *out)
{
    return rmgui_window_frame_arrange(
        rs, r,
        rmgui_font_measure(&rmgui_conf_font, SPECIMEN_TEXT,
                           sizeof SPECIMEN_TEXT - 1u, rs->font_px),
        RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |
            RMGUI_WINDOW_FRAME_RESIZABLE,
        0, out);
}

/* The PROGRESS specimen's bars: 9 px in from the cell's left edge, an odd 161
 * px wide, one preferred thickness tall, 20 px apart. */
rmgui_rect_t rmgui_conf_test_progress_bar(rmgui_rect_t cell,
                                          const rmgui_style_resolved_t *rs, int lower)
{
    rmgui_rect_t bar;
    bar.x = cell.x + 9;
    bar.w = CELL_W - 19;
    bar.h = rs->preferred_thickness;
    bar.y = cell.y + 20 + (lower ? bar.h + 20 : 0);
    return bar;
}

/* The SCROLLBAR specimen's pane: 10 px in from the cell's top-left corner. */
void rmgui_conf_test_scroll_pane(rmgui_rect_t cell, rmgui_style_states_t st,
                                 rmgui_scroll_t *out)
{
    memset(out, 0, sizeof *out);
    out->axes = RMGUI_SCROLL_AXES_Y;
    out->scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
    out->scale_percent = SHEET_SCALE;
    out->states = st & RMGUI_STYLE_STATE_DISABLED;
    rmgui_scroll_layout(out, SCROLL_PANE_W, SCROLL_CONTENT_H,
                        (rmgui_rect_t){cell.x + 10, cell.y + 10, SCROLL_PANE_W,
                                       SCROLL_PANE_H});
    if ((st & RMGUI_STYLE_STATE_PRESSED) != 0) {
        out->vertical.hover = RMGUI_SCROLL_PART_THUMB;
        out->vertical.pressed = RMGUI_SCROLL_PART_THUMB;
    } else if ((st & RMGUI_STYLE_STATE_HOVER) != 0) {
        out->vertical.hover = RMGUI_SCROLL_PART_THUMB;
    }
}

/* One TEXT_FIELD in `r`: holding `initial` (at most SPECIMEN_TEXT long) and
 * hinting `hint`, laid out in the class's content box, caret hidden. A field
 * that cannot be bound or laid out paints its face alone, which the ink
 * checks report. */
static void paint_one_field(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                            const rmgui_style_resolved_t *rs, const char *initial,
                            const char *hint)
{
    char text[sizeof SPECIMEN_TEXT];
    rmgui_field_t field = {0};
    rmgui_field_layout_t layout = {0};
    const rmgui_field_metrics_t metrics = {
        &rmgui_conf_font, rs->font_px, rs->line_height, 1, 100, 0, NULL
    };
    rmgui_rect_t content = rmgui_paint_content_box(
        r, rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, rs));
    int laid_out;

    (void)snprintf(text, sizeof text, "%s", initial);
    field.hint = hint;
    laid_out = rmgui_field_bind(&field, text, sizeof text - 1u) == 0 &&
               rmgui_field_layout(&field, &metrics, content, &layout) == 0;
    rmgui_field_paint(fb, &rmgui_conf_font, rs, r, clip,
                      laid_out ? &field : NULL, &layout,
                      RMGUI_FIELD_CARET_HIDDEN);
}

/* The TEXT_FIELD specimen: the top half a field holding SPECIMEN_TEXT, the
 * bottom half an empty field hinting SPECIMEN_TEXT. */
static void paint_field(rmgui_fb_t *fb, rmgui_rect_t r,
                        const rmgui_style_resolved_t *rs)
{
    paint_one_field(fb, rmgui_conf_test_top_half(r), r, rs, SPECIMEN_TEXT, NULL);
    paint_one_field(fb, rmgui_conf_test_bottom_half(r), r, rs, "", SPECIMEN_TEXT);
}

static void paint_cell(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_style_class_t class_id,
                       const rmgui_style_resolved_t *rs)
{
    switch (class_id) {
    case RMGUI_STYLE_CLASS_BUTTON:
        rmgui_button_paint(fb, &rmgui_conf_font, rs, r, r, SPECIMEN_TEXT);
        break;
    case RMGUI_STYLE_CLASS_DROPDOWN:
        rmgui_dropdown_paint(fb, &rmgui_conf_font, rs, r, r, SPECIMEN_TEXT);
        break;
    case RMGUI_STYLE_CLASS_SLIDER: {
        /* Two sliders share the cell: the top one without detents at value
         * 1 of 2, the bottom one with detents. */
        const rmgui_slider_t plain = {0, 2, 1, 0, 0};
        const rmgui_slider_t detent = {0, DETENT_SLIDER_MAX,
                                       DETENT_SLIDER_VALUE, 0, 0};
        rmgui_slider_paint(fb, rs, rmgui_conf_test_top_half(r), r, &plain,
                           NULL, 0);
        rmgui_slider_paint(fb, rs, rmgui_conf_test_bottom_half(r), r, &detent,
                           rmgui_conf_test_detents,
                           sizeof rmgui_conf_test_detents /
                               sizeof rmgui_conf_test_detents[0]);
        break;
    }
    case RMGUI_STYLE_CLASS_CHOICE:
        rmgui_choice_paint(fb, &rmgui_conf_font, rs, 100,
                           rmgui_conf_test_left_half(r), r,
                           RMGUI_CHOICE_KIND_CHECK, SPECIMEN_TEXT);
        rmgui_choice_paint(fb, &rmgui_conf_font, rs, 100,
                           rmgui_conf_test_right_half(r), r,
                           RMGUI_CHOICE_KIND_RADIO, SPECIMEN_TEXT);
        break;
    case RMGUI_STYLE_CLASS_LIST_ROW:
        rmgui_list_row_paint(fb, &rmgui_conf_font, rs, r, r, SPECIMEN_TEXT);
        break;
    case RMGUI_STYLE_CLASS_TEXT_FIELD:
        paint_field(fb, r, rs);
        break;
    case RMGUI_STYLE_CLASS_TAB:
        rmgui_tab_paint(fb, &rmgui_conf_font, rs, r, r, SPECIMEN_TEXT);
        break;
    case RMGUI_STYLE_CLASS_WINDOW: {
        rmgui_window_frame_window_t chrome;
        if (rmgui_conf_test_frame_chrome(r, rs, &chrome) == 0)
            rmgui_window_frame_paint(fb, &rmgui_conf_font, rs, &chrome, r,
                                     SPECIMEN_TEXT, NULL);
        break;
    }
    case RMGUI_STYLE_CLASS_CONTEXT_MENU: {
        static const rmgui_context_menu_item_t items[] = {
            {"Cut", RMGUI_CONTEXT_MENU_ACTION_CUT, 0, 0},
            {"Copy", RMGUI_CONTEXT_MENU_ACTION_COPY, 0, 0},
            {"Paste", RMGUI_CONTEXT_MENU_ACTION_PASTE, 0, 0},
            {"Select all", RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL, 0, 1}
        };
        rmgui_context_menu_t menu;
        rmgui_style_resolved_t actions[RMGUI_CONTEXT_MENU_ACTION_COUNT];
        size_t action;
        if (rmgui_context_menu_init(&menu, items, RMGUI_CONTEXT_MENU_ACTION_COUNT) != 0)
            break;
        for (action = 0; action < RMGUI_CONTEXT_MENU_ACTION_COUNT; ++action)
            actions[action] = *rs;
        rmgui_context_menu_paint(fb, &rmgui_conf_font, &menu, rs, actions, r, r);
        break;
    }
    case RMGUI_STYLE_CLASS_CHART: {
        const rmgui_color_t stripes[11] = {
            rs->grid, rs->grid_strong, rs->crosshair,
            rs->series[0], rs->series[1], rs->series[2],
            rs->series[3], rs->series[4], rs->series[5],
            rs->up, rs->down
        };
        size_t i;
        rmgui_fb_fill_rect(fb, r, rs->background);
        for (i = 0; i < 11; ++i)
            rmgui_fb_fill_rect(fb,
                               (rmgui_rect_t){r.x + 8, r.y + 8 + (int)i * 11,
                                              r.w - 16, 7},
                               stripes[i]);
        rmgui_draw_rect(fb, r, rs->border);
        break;
    }
    case RMGUI_STYLE_CLASS_PROGRESS: {
        rmgui_progress_t half, empty;
        if (rmgui_progress_init(&half, PROGRESS_MAXIMUM, PROGRESS_HALF,
                                RMGUI_PROGRESS_DETERMINATE,
                                RMGUI_PROGRESS_HORIZONTAL, "half") == 0)
            rmgui_progress_paint(fb, &rmgui_conf_font, rs,
                                 rmgui_conf_test_progress_bar(r, rs, 0), r, &half, NULL);
        if (rmgui_progress_init(&empty, PROGRESS_MAXIMUM, 0,
                                RMGUI_PROGRESS_DETERMINATE,
                                RMGUI_PROGRESS_HORIZONTAL, "empty") == 0)
            rmgui_progress_paint(fb, &rmgui_conf_font, rs,
                                 rmgui_conf_test_progress_bar(r, rs, 1), r, &empty,
                                 SPECIMEN_TEXT);
        break;
    }
    case RMGUI_STYLE_CLASS_SCROLLBAR: {
        rmgui_scroll_t pane;
        rmgui_conf_test_scroll_pane(r, rs->states, &pane);
        rmgui_scroll_paint_styled(fb, &pane, r, rs);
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

    rmgui_fb_clear(fb, rmgui_conf_test_background());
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
            paint_cell(fb, r, rmgui_conf_test_classes[i].class_id, &rs);
        }
    }
    return 0;
}

/*
 * One cell of the same sheet, painted into its own CELL_W x CELL_H surface at
 * the origin. T3 compares a single cell before and after a mutation, and a
 * 128 x 12 sheet is 1536 cells: rendering only the cell under test is the
 * same comparison for a 1500th of the work, which is what keeps the wasm
 * parity arm (T6, the same C under node) inside a sane runtime.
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
    rmgui_fb_clear(fb, rmgui_conf_test_background());
    if (rmgui_style_resolve(s, class_id, st, SHEET_FONT_PX, SHEET_SCALE,
                         &rs) != 0) {
        fprintf(stderr, "rmgui-conformance: FAIL -- %s/%s did not resolve\n",
                rmgui_conf_test_entry_of(class_id)->name, rmgui_conf_test_state_name(st).text);
        return -1;
    }
    paint_cell(fb, r, class_id, &rs);
    return 0;
}

/* -------------------------------------------------------------------- T5 */

int rmgui_conf_test_check_determinism(const rmgui_style_snapshot_t *s,
                                      rmgui_fb_t *a, rmgui_fb_t *b,
                                      const char *sheet_path)
{
    size_t len = (size_t)a->width * (size_t)a->height *
                 (size_t)RMGUI_FB_BYTES_PER_PIXEL;

    if (rmgui_conf_test_render_sheet(a, s) != 0 ||
        rmgui_conf_test_render_sheet(b, s) != 0)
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
