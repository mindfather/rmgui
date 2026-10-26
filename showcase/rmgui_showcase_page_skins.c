/*
 * rmgui_showcase_page_skins.c — the SKINS exhibit page: the same widgets
 * painted twice by the library's own painters, left with no skin set and
 * right through bound skins. Entering the page generates two bitmap looks
 * (cool blue, warm brushed metal) in memory, declares their parts once at
 * tiers 100, 150 and 200 with rmgui_style_decode_with_assets_kdl, and binds
 * the one declaration set to each look's sheet with rmgui_skin_bind. The
 * bindings are page-local, independent of the global Settings skin. The
 * Palette button swaps the accent role the tinted parts multiply, over the
 * same artwork. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_skins.h"
#include "rmgui_showcase_chrome.h"

#include <stdio.h>
#include <string.h>

#define SK_TIERS 3
#define SK_SHEET "look"
#define SK_TITLE "Preview"
#define SK_COLUMN_MAX_W 420
#define SK_BOX_BASE 64u
#define SK_BUTTONS 4
#define SK_TABS 3
#define SK_CHOICES 4
#define SK_LIST_ROWS 5
#define SK_TIER_BUTTONS 3
#define SK_FRAME_FLAGS                                                     \
    (RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |              \
     RMGUI_WINDOW_FRAME_MAXIMIZABLE)

/* Page-local cell ids of the page's ROLE_EXHIBIT nodes. */
enum {
    SK_CELL_THEME,
    SK_CELL_PALETTE,
    SK_CELL_VIEWPORT,
    SK_CELL_PLAIN,
    SK_CELL_SKINNED,
    SK_CELL_ATLAS,
    SK_CELL_COUNT
};

/* ------------------------------------------------------------------ state */

static struct {
    int live;
    rmgui_fb_t sheet[SK_LOOKS];
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding[SK_LOOKS];
    rmgui_button_t buttons[2];
    size_t nodes[SK_CELL_COUNT];
    uint16_t scroll;
} skins;

/* The selected look and palette outlive the page's resources. */
static int sk_look, sk_palette;

static rmgui_skin_t sk_declarations[RMGUI_SKIN_MAX_ENTRIES];
static rmgui_skin_bound_t sk_bound[SK_LOOKS][RMGUI_SKIN_MAX_ENTRIES];
static rmgui_style_snapshot_t sk_plain, sk_themed;

static void sk_release(void)
{
    int i;
    for (i = 0; i < SK_LOOKS; ++i)
        rmgui_fb_free(&skins.sheet[i]);
    memset(&skins, 0, sizeof skins);
}

static int enter(void)
{
    static char error[RMGUI_STYLE_ERROR_CAP];
    rmgui_skin_image_t image;
    size_t i;
    int look;

    if (skins.live)
        return 0;
    if (strlen(SK_SHEET) >= SHOW(RMGUI_SKIN_NAME_CAP))
        return -1;
    if (skins_exhibit_create(skins.sheet, sk_declarations, &skins.set) != 0)
        return -1;
    for (look = 0; look < SK_LOOKS; ++look) {
        image.name = SK_SHEET;
        image.sheet = &skins.sheet[look];
        if (SHOW(rmgui_skin_bind)(&skins.set, &image, 1, sk_bound[look],
                                  SHOW(RMGUI_SKIN_MAX_ENTRIES),
                                  &skins.binding[look], error, sizeof error) != 0) {
            note_diagnostic(error);
            sk_release();
            return -1;
        }
    }
    for (i = 0; i < skins.set.count; ++i) {
        const rmgui_skin_t *e = &skins.set.entries[i];
        (void)named(SKIN_TARGET_NAMES, RMGUI_SKIN_TARGET_COUNT, e->target);
        (void)named(SKIN_PART_NAMES, RMGUI_SKIN_PART_COUNT, e->part);
        (void)named(SKIN_MODE_NAMES, 2, e->mode);
        (void)named(SKIN_TINT_NAMES, 5, e->tint_kind);
    }
    skins.live = 1;
    return 0;
}

static void leave(void)
{
    if (!skins.live)
        return;
    sk_release();
}

/* ----------------------------------------------------------------- styles */

/* The look's ink and accent over the host's own metrics; the skinned side
 * is this copy, the plain side the host's declaration unchanged. */
static void sk_prepare(void)
{
    const sk_look_t *l = &LOOKS[sk_look];
    const rmgui_style_field_t *fields;
    size_t count = 0, i;

    sk_plain = g.style;
    sk_plain.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_BOTH;
    sk_themed = g.style;
    sk_themed.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_BOTH;
    sk_themed.colors.text = l->ink;
    sk_themed.colors.text_muted = l->muted;
    sk_themed.colors.border = l->edge;
    sk_themed.colors.border_strong = l->dim;
    sk_themed.colors.accent = l->accent[sk_palette];
    sk_themed.colors.focus = l->focus;
    sk_themed.button.text = l->ink;
    sk_themed.dropdown.text = l->ink;
    sk_themed.list_row.text = l->ink;
    sk_themed.list_row.text_selected = l->mark;
    sk_themed.list_row.text_disabled = l->dim;
    sk_themed.tab.text = l->ink;
    sk_themed.choice.text = l->ink;
    sk_themed.choice.text_disabled = l->dim;
    fields = rmgui_style_schema_section_fields(RMGUI_STYLE_SECTION_CHOICE, &count);
    for (i = 0; i < count; ++i)
        if (strcmp(rmgui_style_field_name(&fields[i]), "mark") == 0) {
            (void)rmgui_style_field_set_color(&sk_themed, &fields[i], l->mark);
            break;
        }
    sk_themed.text_field.text = l->ink;
    sk_themed.text_field.text_disabled = l->dim;
    sk_themed.text_field.text_placeholder = l->muted;
    sk_themed.window.text = l->ink;
    sk_themed.window.text_disabled = l->dim;
    sk_themed.progress.text = l->ink;
}

/* One side of the comparison: skinned resolves with this page's binding of
 * the selected look, plain resolves with no skin set at all. */
static int sk_resolve(int skinned, rmgui_style_class_t class_id, unsigned states,
                      int scale_percent, rmgui_style_resolved_t *out)
{
    if (skinned)
        return SHOW(rmgui_style_resolve_with_skins)(
            &sk_themed, &skins.binding[sk_look], class_id,
            (rmgui_style_states_t)states, SHEET_FONT_PX, scale_percent, out);
    return SHOW(rmgui_style_resolve)(&sk_plain, class_id,
                                     (rmgui_style_states_t)states, SHEET_FONT_PX,
                                     scale_percent, out);
}

/* --------------------------------------------------------------- geometry */

static const char *const SK_BUTTON_LABELS[SK_BUTTONS] = {"Normal", "Hover", "Pressed",
                                                         "Disabled"};
static const char *const SK_TAB_LABELS[SK_TABS] = {"Alpha", "Beta", "Gamma"};
static const char *const SK_ROW_LABELS[SK_LIST_ROWS] = {"Row one", "Row two",
                                                        "Row three", "Row four",
                                                        "Row five"};
static const char *const SK_CHOICE_LABELS[SK_CHOICES] = {"Checked", "Unchecked",
                                                         "Radio on", "Radio off"};
static const char *const SK_TIER_LABELS[SK_TIER_BUTTONS] = {"100%", "150%", "200%"};
static const int SK_TIER_SCALES[SK_TIER_BUTTONS] = {100, 150, 200};

typedef struct {
    int btn_w[SK_BUTTONS], btn_h, field_h, dd_w, dd_h;
    int tab_w[SK_TABS], tab_h, row_h, choice_w, choice_h, slider_h, bar_h;
} sk_metrics_t;

/* One column's rects, relative to its top-left, at the live scale. */
typedef struct {
    int w, h, row_h, title_w, tier_label_y, tier_slot_w;
    rmgui_rect_t stage, frame;
    rmgui_rect_t button[SK_BUTTONS], field, dropdown;
    rmgui_rect_t tab[SK_TABS], tabs, panel, list, choice[SK_CHOICES];
    rmgui_rect_t slider, bar[2], tier[SK_TIER_BUTTONS];
} sk_geo_t;

static sk_geo_t sk_geo;
static int sk_org_x, sk_org_y;

static rmgui_rect_t sk_at(rmgui_rect_t r)
{
    r.x += sk_org_x;
    r.y += sk_org_y;
    return r;
}

static int sk_text_w(const char *text)
{
    return rmgui_font_measure(&g.font, text, strlen(text), body_px());
}

static int sk_measure(sk_metrics_t *m)
{
    static const char *const dropdown_labels[1] = {"Option"};
    rmgui_style_resolved_t rs = {0};
    rmgui_size_t size = {0};
    rmgui_paint_inset_t inset = {0};
    int i;

#define SK_METRIC(class_id)                                                    \
    rmgui_style_resolve(&g.style, class_id, 0, SHEET_FONT_PX, g.scale_percent, &rs)
    memset(m, 0, sizeof *m);
    if (SK_METRIC(RMGUI_STYLE_CLASS_BUTTON) != 0)
        return -1;
    m->btn_h = dpx(24);
    for (i = 0; i < SK_BUTTONS; ++i) {
        size = rmgui_button_measure(&g.font, &rs, SK_BUTTON_LABELS[i], 0);
        m->btn_w[i] = size.w;
        if (size.h > m->btn_h)
            m->btn_h = size.h;
    }
    if (SK_METRIC(RMGUI_STYLE_CLASS_TEXT_FIELD) != 0)
        return -1;
    inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, &rs);
    m->field_h = rs.line_height + 2 * inset.y;
    if (SK_METRIC(RMGUI_STYLE_CLASS_DROPDOWN) != 0)
        return -1;
    size = rmgui_dropdown_measure(&g.font, &rs, dropdown_labels, 1);
    m->dd_w = size.w;
    m->dd_h = size.h;
    if (SK_METRIC(RMGUI_STYLE_CLASS_TAB) != 0)
        return -1;
    for (i = 0; i < SK_TABS; ++i) {
        size = rmgui_tab_measure(&g.font, &rs, SK_TAB_LABELS[i]);
        m->tab_w[i] = size.w;
        if (size.h > m->tab_h)
            m->tab_h = size.h;
    }
    if (SK_METRIC(RMGUI_STYLE_CLASS_LIST_ROW) != 0)
        return -1;
    for (i = 0; i < SK_LIST_ROWS; ++i) {
        size = rmgui_list_row_measure(&g.font, &rs, SK_ROW_LABELS[i]);
        if (size.h > m->row_h)
            m->row_h = size.h;
    }
    if (SK_METRIC(RMGUI_STYLE_CLASS_CHOICE) != 0)
        return -1;
    for (i = 0; i < SK_CHOICES; ++i) {
        size = rmgui_choice_measure(&g.font, &rs, g.scale_percent, SK_CHOICE_LABELS[i]);
        if (size.w > m->choice_w)
            m->choice_w = size.w;
        if (size.h > m->choice_h)
            m->choice_h = size.h;
    }
    if (SK_METRIC(RMGUI_STYLE_CLASS_SLIDER) != 0)
        return -1;
    m->slider_h = rmgui_slider_measure(&rs).h;
    if (SK_METRIC(RMGUI_STYLE_CLASS_PROGRESS) != 0)
        return -1;
    {
        rmgui_size_t minimum = {0, 0}, preferred = {0, 0};
        if (rmgui_progress_measure(&rs, RMGUI_PROGRESS_HORIZONTAL, &minimum,
                                   &preferred) != 0)
            return -1;
        m->bar_h = preferred.h;
    }
#undef SK_METRIC
    return 0;
}

/* Arranges one column `w` wide: caption, stage, a window holding every
 * widget, then the tier row. Pure function of the width, the font and the
 * scale, so the build, the paint and the hotspots agree. */
static int sk_layout_column(int w)
{
    sk_metrics_t m = {0};
    rmgui_style_resolved_t rs = {0};
    rmgui_window_frame_window_t win;
    rmgui_size_t chrome = {0};
    int pad = dpx(MARGIN), gap = dpx(ROW_GAP);
    int lh = rmgui_font_line_height(body_px());
    int cx, cy, cw, x, y, i, row, dd, inner_h, list_w, right, bar_w, content_h;
    int slot = 0;

    memset(&sk_geo, 0, sizeof sk_geo);
    memset(&win, 0, sizeof win);
    if (sk_measure(&m) != 0 ||
        rmgui_style_resolve(&g.style, RMGUI_STYLE_CLASS_WINDOW, 0, SHEET_FONT_PX,
                            g.scale_percent, &rs) != 0)
        return -1;
    sk_geo.w = w;
    sk_geo.row_h = m.row_h;
    sk_geo.title_w = rmgui_font_measure(&g.font, SK_TITLE, strlen(SK_TITLE), rs.font_px);
    sk_geo.stage = (rmgui_rect_t){0, lh + gap, w, 0};
    sk_geo.frame = (rmgui_rect_t){pad, sk_geo.stage.y + pad, w - 2 * pad, dpx(400)};
    if (showcase_chrome_arrange(&rs,
            &(showcase_chrome_spec_t){SHOWCASE_CHROME_LEGACY, g.scale_percent, 0, 0, 0},
            sk_geo.frame, sk_geo.title_w, SK_FRAME_FLAGS, 0, &win, NULL) != 0)
        return -1;
    cx = win.content.x + pad;
    cy = win.content.y + pad;
    cw = win.content.w - 2 * pad;
    if (cw < dpx(120))
        return -1;

    x = cx;
    y = cy;
    for (i = 0; i < SK_BUTTONS; ++i) {
        if (x > cx && x + m.btn_w[i] > cx + cw) {
            x = cx;
            y += m.btn_h + gap;
        }
        sk_geo.button[i] = (rmgui_rect_t){x, y, m.btn_w[i], m.btn_h};
        x += m.btn_w[i] + gap;
    }
    y += m.btn_h + gap;

    row = m.field_h > m.dd_h ? m.field_h : m.dd_h;
    dd = m.dd_w > cw * 2 / 5 ? m.dd_w : cw * 2 / 5;
    sk_geo.field = (rmgui_rect_t){cx, y + (row - m.field_h) / 2, cw - dd - gap, m.field_h};
    sk_geo.dropdown = (rmgui_rect_t){cx + cw - dd, y + (row - m.dd_h) / 2, dd, m.dd_h};
    y += row + gap;

    x = cx;
    for (i = 0; i < SK_TABS; ++i) {
        sk_geo.tab[i] = (rmgui_rect_t){x, y, m.tab_w[i], m.tab_h};
        x += m.tab_w[i];
    }
    sk_geo.tabs = (rmgui_rect_t){cx, y, cw, m.tab_h};
    y += m.tab_h;

    inner_h = 3 * m.row_h > SK_CHOICES * m.choice_h ? 3 * m.row_h : SK_CHOICES * m.choice_h;
    list_w = cw - 3 * pad - m.choice_w;
    if (list_w < dpx(90))
        list_w = dpx(90);
    if (list_w > dpx(150))
        list_w = dpx(150);
    sk_geo.panel = (rmgui_rect_t){cx, y, cw, inner_h + 2 * pad};
    sk_geo.list = (rmgui_rect_t){cx + pad, y + pad, list_w, 3 * m.row_h};
    right = cx + pad + list_w + pad;
    for (i = 0; i < SK_CHOICES; ++i)
        sk_geo.choice[i] = (rmgui_rect_t){right, y + pad + i * m.choice_h,
                                          cx + cw - pad - right, m.choice_h};
    y += sk_geo.panel.h + gap;

    sk_geo.slider = (rmgui_rect_t){cx, y, cw, m.slider_h};
    y += m.slider_h + gap;
    bar_w = (cw - gap) / 2;
    sk_geo.bar[0] = (rmgui_rect_t){cx, y, bar_w, m.bar_h};
    sk_geo.bar[1] = (rmgui_rect_t){cx + bar_w + gap, y, cw - bar_w - gap, m.bar_h};
    y += m.bar_h;

    content_h = y + pad - win.content.y;
    chrome = showcase_chrome_measure(&rs,
        &(showcase_chrome_spec_t){SHOWCASE_CHROME_LEGACY, g.scale_percent, 0, 0, 0},
        sk_geo.title_w, (rmgui_size_t){1, content_h}, SK_FRAME_FLAGS);
    if (chrome.h <= 0)
        return -1;
    sk_geo.frame.h = chrome.h;
    sk_geo.stage.h = chrome.h + 2 * pad;

    for (i = 0; i < SK_TIER_BUTTONS; ++i) {
        int label_w = sk_text_w(SK_TIER_LABELS[i]) + dpx(4);
        if (label_w > slot)
            slot = label_w;
    }
    sk_geo.tier_slot_w = slot;
    y = sk_geo.stage.y + sk_geo.stage.h + gap;
    x = 0;
    for (i = 0; i < SK_TIER_BUTTONS; ++i) {
        int width = dpx(36) * SK_TIER_SCALES[i] / 100;
        int height = dpx(28) * SK_TIER_SCALES[i] / 100;
        int slot_w = width > slot ? width : slot;
        sk_geo.tier[i] = (rmgui_rect_t){x + (slot_w - width) / 2,
                                       y + dpx(56) - height, width, height};
        x += slot_w + gap;
    }
    sk_geo.tier_label_y = y + dpx(56) + dpx(2);
    sk_geo.h = sk_geo.tier_label_y + lh + gap;
    return 0;
}

/* The compact atlas of every declared part at tier 100. */
static int sk_atlas_per_row(int w)
{
    int per = (w + dpx(4)) / (dpx(26) + dpx(4));
    return per < 1 ? 1 : per;
}

static int sk_atlas_h(int w)
{
    int count = (int)(skins.set.count / SK_TIERS);
    int per = sk_atlas_per_row(w);
    int rows = (count + per - 1) / per;
    return rmgui_font_line_height(body_px()) + dpx(ROW_GAP) + rows * (dpx(22) + dpx(4));
}

/* ----------------------------------------------------------------- paint */

static void sk_label(rmgui_target_t *target, int prepare, rmgui_rect_t box, rmgui_rect_t clip, int x, const char *text)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, box, clip, x, box.y, text, strlen(text), body_px(),
                     g.style.colors.text);
}

static void sk_paint_stage(rmgui_target_t *target, int prepare, int skinned,
    rmgui_rect_t clip, rmgui_style_resolved_t *rs)
{
    rmgui_rect_t stage = sk_at(sk_geo.stage);

    if (sk_resolve(skinned, skinned ? RMGUI_STYLE_CLASS_WINDOW : RMGUI_STYLE_CLASS_TEXT_FIELD,
                   0, g.scale_percent, rs) != 0)
        return;
    if (skinned)
        (void)((void)SHOW(rmgui_skin_paint), showcase_rmgui_skin_paint)(target, prepare, rs, RMGUI_SKIN_TARGET_BACKDROP,
                                     RMGUI_SKIN_PART_FACE, 0, stage, clip, stage.x,
                                     stage.y);
    else
        showcase_rmgui_paint_box_clipped(target, prepare, stage, clip, rs);
}

static void sk_paint_window(rmgui_target_t *target, int prepare, int skinned, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_window_frame_window_t win;
    rmgui_window_frame_t self;
    rmgui_color_t fill = skinned ? LOOKS[sk_look].stripe_a : g.style.colors.background;

    memset(&win, 0, sizeof win);
    memset(&self, 0, sizeof self);
    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_WINDOW, 0, g.scale_percent, &rs) != 0 ||
        showcase_chrome_arrange(&rs,
            &(showcase_chrome_spec_t){SHOWCASE_CHROME_LEGACY, g.scale_percent, 0, 0, 0},
            sk_at(sk_geo.frame), sk_geo.title_w, SK_FRAME_FLAGS, 0, &win, NULL) != 0)
        return;
    fill.a = 255;
    showcase_rmgui_fb_fill_rect(target, prepare, rmgui_rect_intersect(win.frame, clip), fill);
    self.hover = RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE;
    self.group_hover = 1;
    ((void)SHOW(rmgui_window_frame_paint), showcase_rmgui_window_frame_paint)(target, prepare, &g.font, &rs, &win, clip, SK_TITLE, &self);
    if (skinned)
        (void)((void)SHOW(rmgui_skin_paint), showcase_rmgui_skin_paint)(target, prepare, &rs, RMGUI_SKIN_TARGET_WINDOW,
                                     RMGUI_SKIN_PART_BODY, 0, win.content, clip,
                                     win.content.x, win.content.y);
}

static void sk_paint_buttons(rmgui_target_t *target, int prepare, int skinned,
    rmgui_rect_t clip, rmgui_style_resolved_t *rs)
{
    static const unsigned states[SK_BUTTONS] = {
        0, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED, RMGUI_STYLE_STATE_DISABLED};
    int i;

    for (i = 0; i < SK_BUTTONS; ++i)
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_BUTTON, states[i], g.scale_percent,
                       rs) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, rs, sk_at(sk_geo.button[i]), clip,
                               SK_BUTTON_LABELS[i]);
}

static void sk_paint_form(rmgui_target_t *target, int prepare, int skinned, rmgui_rect_t clip)
{
    static rmgui_field_t field;
    static rmgui_field_layout_t layout;
    static char text[32];
    rmgui_style_resolved_t rs = {0};
    rmgui_rect_t box = sk_at(sk_geo.field);

    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_TEXT_FIELD, 0, g.scale_percent, &rs) == 0) {
        (void)snprintf(text, sizeof text, "%s", "Skin field");
        if (rmgui_field_bind(&field, text, sizeof text - 1) == 0) {
            rmgui_field_metrics_t metrics = {&g.font, rs.font_px, rs.line_height, 1,
                                             g.scale_percent, 1};
            if (rmgui_field_layout(&field, &metrics,
                                   rmgui_paint_content_box(
                                       box, rmgui_paint_face_inset(
                                                RMGUI_STYLE_CLASS_TEXT_FIELD, &rs)),
                                   &layout) == 0)
                showcase_rmgui_field_paint(target, prepare, &g.font, &rs, box, clip, &field, &layout,
                                  RMGUI_FIELD_CARET_HIDDEN);
        }
    }
    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_DROPDOWN, 0, g.scale_percent, &rs) == 0)
        showcase_rmgui_dropdown_paint(target, prepare, &g.font, &rs, sk_at(sk_geo.dropdown), clip, "Option");
}

static void sk_paint_tabs(rmgui_target_t *target, int prepare, int skinned, rmgui_rect_t clip)
{
    static const unsigned states[SK_TABS] = {0, RMGUI_STYLE_STATE_SELECTED,
                                             RMGUI_STYLE_STATE_HOVER};
    rmgui_style_resolved_t rs = {0};
    rmgui_rect_t panel = sk_at(sk_geo.panel);
    int i;

    if (skinned) {
        if (sk_resolve(1, RMGUI_STYLE_CLASS_TAB, 0, g.scale_percent, &rs) == 0)
            (void)((void)SHOW(rmgui_skin_paint), showcase_rmgui_skin_paint)(target, prepare, &rs, RMGUI_SKIN_TARGET_PANEL,
                                         RMGUI_SKIN_PART_FACE, 0, panel, clip, panel.x,
                                         panel.y);
    } else if (sk_resolve(0, RMGUI_STYLE_CLASS_TEXT_FIELD, 0, g.scale_percent, &rs) == 0) {
        showcase_rmgui_paint_box_clipped(target, prepare, panel, clip, &rs);
    }
    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_TAB, 0, g.scale_percent, &rs) == 0 &&
        showcase_tabs_segmented(&rs)) {
        rmgui_rect_t bar = sk_at(sk_geo.tabs);
        bar.w = sk_geo.tab[SK_TABS - 1].x + sk_geo.tab[SK_TABS - 1].w - sk_geo.tabs.x;
        showcase_rmgui_tab_paint_shelf(target, prepare, &rs, bar, clip, sk_at(sk_geo.tab[1]));
    }
    for (i = 0; i < SK_TABS; ++i)
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_TAB, states[i], g.scale_percent, &rs) == 0)
            showcase_rmgui_tab_paint_segment(target, prepare, &g.font, &rs, sk_at(sk_geo.tab[i]), clip,
                SK_TAB_LABELS[i], i == 0 ? RMGUI_TAB_SEGMENT_FIRST :
                i + 1 == SK_TABS ? RMGUI_TAB_SEGMENT_LAST : RMGUI_TAB_SEGMENT_MIDDLE);
    if (!skinned && sk_resolve(0, RMGUI_STYLE_CLASS_TAB, 0, g.scale_percent, &rs) == 0)
        showcase_rmgui_tab_paint_shelf(target, prepare, &rs, sk_at(sk_geo.tabs), clip, sk_at(sk_geo.tab[1]));
}

static void sk_paint_list(rmgui_target_t *target, int prepare, int skinned, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_scroll_t scroll;
    rmgui_rect_t outer = sk_at(sk_geo.list), view;
    int i;

    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS;
    scroll.scale_percent = g.scale_percent;
    scroll.style = skinned ? &sk_themed : &sk_plain;
    rmgui_scroll_layout(&scroll, outer.w, SK_LIST_ROWS * sk_geo.row_h, outer);
    (void)rmgui_scroll_set_offset(&scroll, RMGUI_SCROLL_AXES_Y, sk_geo.row_h);
    scroll.vertical.hover = (uint8_t)RMGUI_SCROLL_PART_THUMB;
    view = rmgui_rect_intersect((rmgui_rect_t){outer.x, outer.y, scroll.viewport_w,
                                               scroll.viewport_h}, clip);
    for (i = 0; i < SK_LIST_ROWS; ++i) {
        unsigned state = i == 2 ? RMGUI_STYLE_STATE_HOVER
                                : i == 3 ? RMGUI_STYLE_STATE_SELECTED : 0u;
        rmgui_rect_t row = {outer.x, outer.y + i * sk_geo.row_h - scroll.offset_y,
                            scroll.viewport_w, sk_geo.row_h};
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_LIST_ROW, state, g.scale_percent, &rs) == 0)
            showcase_rmgui_list_row_paint(target, prepare, &g.font, &rs, row, view, SK_ROW_LABELS[i]);
    }
    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_SCROLLBAR, 0, g.scale_percent, &rs) == 0)
        ((void)SHOW(rmgui_scroll_paint_styled), showcase_rmgui_scroll_paint_styled)(target, prepare, &scroll, clip, &rs);
}

static void sk_paint_choices(rmgui_target_t *target, int prepare, int skinned,
    rmgui_rect_t clip, rmgui_style_resolved_t *rs)
{
    static const unsigned states[SK_CHOICES] = {RMGUI_STYLE_STATE_SELECTED, 0,
                                                RMGUI_STYLE_STATE_SELECTED, 0};
    int i;

    for (i = 0; i < SK_CHOICES; ++i)
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_CHOICE, states[i], g.scale_percent,
                       rs) == 0)
            showcase_rmgui_choice_paint(target, prepare, &g.font, rs, g.scale_percent,
                               sk_at(sk_geo.choice[i]), clip,
                               i < 2 ? RMGUI_CHOICE_KIND_CHECK : RMGUI_CHOICE_KIND_RADIO,
                               SK_CHOICE_LABELS[i]);
}

static void sk_paint_meters(rmgui_target_t *target, int prepare, int skinned, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_slider_t slider;
    rmgui_progress_t bar;
    int i;

    memset(&slider, 0, sizeof slider);
    memset(&bar, 0, sizeof bar);
    if (sk_resolve(skinned, RMGUI_STYLE_CLASS_SLIDER, 0, g.scale_percent, &rs) == 0 &&
        rmgui_slider_init(&slider, 0, 100, 60) == 0)
        showcase_rmgui_slider_paint(target, prepare, &rs, sk_at(sk_geo.slider), clip, &slider, NULL, 0);
    for (i = 0; i < 2; ++i) {
        rmgui_rect_t rect = sk_at(sk_geo.bar[i]);
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_PROGRESS, 0, g.scale_percent, &rs) != 0 ||
            rmgui_progress_init(&bar, 100, i == 0 ? 62u : 38u, RMGUI_PROGRESS_DETERMINATE,
                                RMGUI_PROGRESS_HORIZONTAL, NULL) != 0)
            continue;
        rs.fill_mode = i == 0 ? RMGUI_PROGRESS_FILL_SMOOTH : RMGUI_PROGRESS_FILL_BARBERSHOP;
        rs.skin_origin_x = rect.x;
        rs.skin_origin_y = rect.y;
        bar.reduced_motion = 1;
        ((void)SHOW(rmgui_progress_paint), showcase_rmgui_progress_paint)(target, prepare, &g.font, &rs, rect, clip, &bar, NULL);
    }
}

static void sk_paint_tiers(rmgui_target_t *target, int prepare, int skinned,
    rmgui_rect_t clip, rmgui_style_resolved_t *rs)
{
    int i;

    for (i = 0; i < SK_TIER_BUTTONS; ++i) {
        rmgui_rect_t box = sk_at(sk_geo.tier[i]);
        rmgui_rect_t slot = {box.x + box.w / 2 - sk_geo.tier_slot_w / 2,
                             sk_org_y + sk_geo.tier_label_y, sk_geo.tier_slot_w,
                             rmgui_font_line_height(body_px())};
        if (sk_resolve(skinned, RMGUI_STYLE_CLASS_BUTTON, 0,
                       SK_TIER_SCALES[i] * g.scale_percent / 100, rs) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, rs, box, clip, "Go");
        sk_label(target, prepare, slot, clip, slot.x + (slot.w - sk_text_w(SK_TIER_LABELS[i])) / 2,
                 SK_TIER_LABELS[i]);
    }
}

static void sk_paint_column(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int skinned)
{
    rmgui_rect_t clip = node->clip, caption;
    rmgui_style_resolved_t rs = {0};
    char text[64];

    if (!node->visible || sk_layout_column(node->rect.w) != 0)
        return;
    sk_prepare();
    sk_org_x = node->rect.x;
    sk_org_y = node->rect.y;
    caption = sk_at((rmgui_rect_t){0, 0, sk_geo.w, rmgui_font_line_height(body_px())});
    if (skinned)
        (void)snprintf(text, sizeof text, "Skinned: %s, %s tint", LOOKS[sk_look].name,
                       LOOKS[sk_look].tint_name[sk_palette]);
    else
        (void)snprintf(text, sizeof text, "%s", "Procedural: no skins");
    sk_label(target, prepare, caption, clip, caption.x, text);
    sk_paint_stage(target, prepare, skinned, clip, &rs);
    sk_paint_window(target, prepare, skinned, clip);
    sk_paint_buttons(target, prepare, skinned, clip, &rs);
    sk_paint_form(target, prepare, skinned, clip);
    sk_paint_tabs(target, prepare, skinned, clip);
    sk_paint_list(target, prepare, skinned, clip);
    sk_paint_choices(target, prepare, skinned, clip, &rs);
    sk_paint_meters(target, prepare, skinned, clip);
    sk_paint_tiers(target, prepare, skinned, clip, &rs);
}

static void sk_paint_atlas(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs = {0};
    rmgui_rect_t clip = node->clip, caption = node->rect;
    int lh = rmgui_font_line_height(body_px());
    int sw = dpx(26), sh = dpx(22), gap = dpx(4);
    int per = sk_atlas_per_row(node->rect.w);
    rmgui_color_t chip = g.style.colors.panel;
    char text[96];
    int n = 0;
    size_t i;

    if (!node->visible)
        return;
    sk_prepare();
    caption.h = lh;
    (void)snprintf(text, sizeof text, "%u declared parts at tier 100, painted at %d%%",
                   (unsigned)(skins.set.count / SK_TIERS), g.scale_percent);
    sk_label(target, prepare, caption, clip, caption.x, text);
    chip.a = 255;
    if (sk_resolve(1, RMGUI_STYLE_CLASS_BUTTON, 0, g.scale_percent, &rs) != 0)
        return;
    for (i = 0; i < skins.set.count; ++i) {
        const rmgui_skin_t *e = &skins.set.entries[i];
        rmgui_rect_t swatch;
        if (e->tier_percent != 100)
            continue;
        swatch = (rmgui_rect_t){node->rect.x + (n % per) * (sw + gap),
                                node->rect.y + lh + dpx(ROW_GAP) + (n / per) * (sh + gap),
                                sw, sh};
        showcase_rmgui_fb_fill_rect(target, prepare, rmgui_rect_intersect(swatch, clip), chip);
        (void)((void)SHOW(rmgui_skin_paint), showcase_rmgui_skin_paint)(target, prepare, &rs, (rmgui_skin_target_t)e->target,
                                     (rmgui_skin_part_t)e->part, e->states, swatch, clip,
                                     swatch.x, swatch.y);
        ++n;
    }
}

static void sk_toggle_label(int cell, char *out, size_t cap)
{
    if (cell == SK_CELL_THEME)
        (void)snprintf(out, cap, "Look: %s", LOOKS[sk_look].name);
    else
        (void)snprintf(out, cap, "Palette: %s", LOOKS[sk_look].tint_name[sk_palette]);
}

static void sk_paint_toggle(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs = {0};
    char label[64];

    sk_toggle_label(cell, label, sizeof label);
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)skins.buttons[cell].states,
                &rs) == 0)
        showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip, label);
}

static void paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (!skins.live)
        return;
    switch (cell) {
    case SK_CELL_THEME:
    case SK_CELL_PALETTE:
        sk_paint_toggle(target, prepare, node, cell);
        break;
    case SK_CELL_VIEWPORT:
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, skins.scroll), node->clip,
                             &g.style);
        break;
    case SK_CELL_PLAIN:
        sk_paint_column(target, prepare, node, 0);
        break;
    case SK_CELL_SKINNED:
        sk_paint_column(target, prepare, node, 1);
        break;
    case SK_CELL_ATLAS:
        sk_paint_atlas(target, prepare, node);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ build */

/* The widest label either toggle can show, whatever the look or palette. */
static int sk_toggle_w(void)
{
    rmgui_style_resolved_t rs = {0};
    char label[64];
    int w = dpx(TOGGLE_W), i, j;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, 0, &rs) != 0)
        return w;
    for (i = 0; i < SK_LOOKS; ++i) {
        (void)snprintf(label, sizeof label, "Look: %s", LOOKS[i].name);
        if (rmgui_button_measure(&g.font, &rs, label, 0).w > w)
            w = rmgui_button_measure(&g.font, &rs, label, 0).w;
        for (j = 0; j < 2; ++j) {
            (void)snprintf(label, sizeof label, "Palette: %s", LOOKS[i].tint_name[j]);
            if (rmgui_button_measure(&g.font, &rs, label, 0).w > w)
                w = rmgui_button_measure(&g.font, &rs, label, 0).w;
        }
    }
    return w;
}

static int sk_add_box(rmgui_layout_node_t *node, int parent, unsigned serial,
    rmgui_layout_node_kind_t kind, rmgui_layout_align_t align, size_t *out_index)
{
    node_init(node, node_id(TAG_EXHIBIT, SK_BOX_BASE + serial), kind);
    node->gap = kind == RMGUI_LAYOUT_NODE_KIND_HBOX ? dpx(MARGIN) : dpx(ROW_GAP);
    node->min_w = 0;
    node->align = align;
    return node_append(node, parent, out_index);
}

static int sk_add_cell(rmgui_layout_node_t *node, int parent, int cell, int w, int h)
{
    node_init(node, node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node->preferred_w = w;
    node->preferred_h = h;
    return exhibit_node(node, parent, cell, &skins.nodes[cell]);
}

static int sk_add_toggle(rmgui_layout_node_t *node, int parent, int cell, int w)
{
    node_init(node, node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node->preferred_w = w;
    node->preferred_h = dpx(TOGGLE_H);
    node->focusable = 1;
    return exhibit_node(node, parent, cell, &skins.nodes[cell]);
}

static int sk_add_viewport(rmgui_layout_node_t *node, int parent, size_t *out_index)
{
    rmgui_scroll_t scroll;

    node_init(node, node_id(TAG_EXHIBIT, SK_CELL_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, node->id, &scroll, &skins.scroll) != 0)
        return -1;
    node->scroll = skins.scroll;
    node->overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    node->flex = 1;
    node->align = RMGUI_LAYOUT_ALIGN_STRETCH;
    return exhibit_node(node, parent, SK_CELL_VIEWPORT, out_index);
}

static int build(int parent)
{
    rmgui_layout_node_t row_node;
    size_t toolbar = 0, viewport = 0, content = 0, row = 0;
    int avail, column_w, cell;
    static char vocabulary[384];

    if (enter() != 0)
        return -1;
    memset(skins.nodes, 0, sizeof skins.nodes);
    avail = g.fb.width - 2 * dpx(MARGIN) - dpx(RMGUI_SCROLL_BAR_WIDTH);
    column_w = (avail - dpx(MARGIN)) / 2;
    if (column_w > dpx(SK_COLUMN_MAX_W))
        column_w = dpx(SK_COLUMN_MAX_W);
    if (sk_layout_column(column_w) != 0)
        return -1;
    if (add_paragraph(parent,
                      "The same widgets, painted without skins (left) and through bound "
                      "skins (right). The art is generated on entry; Palette swaps the "
                      "accent role over the same artwork.",
                      -1, 1, 0, 0) != 0 ||
        sk_add_box(&row_node, parent, 1, RMGUI_LAYOUT_NODE_KIND_HBOX, RMGUI_LAYOUT_ALIGN_START,
                   &toolbar) != 0)
        return -1;
    for (cell = SK_CELL_THEME; cell <= SK_CELL_PALETTE; ++cell)
        if (sk_add_toggle(&row_node, (int)toolbar, cell, sk_toggle_w()) != 0)
            return -1;
    if (sk_add_viewport(&row_node, parent, &viewport) != 0 ||
        sk_add_box(&row_node, (int)viewport, 2, RMGUI_LAYOUT_NODE_KIND_VBOX, RMGUI_LAYOUT_ALIGN_STRETCH,
                   &content) != 0)
        return -1;
    node_init(&row_node, node_id(TAG_EXHIBIT, SK_BOX_BASE + 3u), RMGUI_LAYOUT_NODE_KIND_HBOX);
    row_node.gap = dpx(MARGIN);
    row_node.min_w = 0;
    row_node.align = RMGUI_LAYOUT_ALIGN_START;
    row_node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&row_node, (int)content, &row) != 0 ||
        sk_add_cell(&row_node, (int)row, SK_CELL_PLAIN, column_w, sk_geo.h) != 0 ||
        sk_add_cell(&row_node, (int)row, SK_CELL_SKINNED, column_w, sk_geo.h) != 0 ||
        sk_add_cell(&row_node, (int)content, SK_CELL_ATLAS, 0, sk_atlas_h(avail)) != 0)
        return -1;
    (void)snprintf(vocabulary, sizeof vocabulary,
                   "WINDOW chrome bands: %s, %s. TAB exterior segments: %s, %s; "
                   "TRACK encloses the strip and FILL is its square middle.",
                   named(SKIN_PART_NAMES, RMGUI_SKIN_PART_COUNT, RMGUI_SKIN_PART_TOOLBAR),
                   named(SKIN_PART_NAMES, RMGUI_SKIN_PART_COUNT, RMGUI_SKIN_PART_STATUS),
                   named(SKIN_PART_NAMES, RMGUI_SKIN_PART_COUNT, RMGUI_SKIN_PART_TAB_SEGMENT_FIRST),
                   named(SKIN_PART_NAMES, RMGUI_SKIN_PART_COUNT, RMGUI_SKIN_PART_TAB_SEGMENT_LAST));
    if (add_paragraph((int)content, vocabulary, -1, 1, 0, 0) != 0)
        return -1;
    return 0;
}

/* ------------------------------------------------------------------ input */

static int event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t result;

    if (in->kind == RMGUI_INPUT_KIND_WHEEL || cell == SK_CELL_VIEWPORT) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, skins.scroll), in);
        note_result("skins-scroll", result);
        return result.consumed;
    }
    if (!skins.live || (cell != SK_CELL_THEME && cell != SK_CELL_PALETTE))
        return 0;
    result = rmgui_button_input(&skins.buttons[cell], node_rect(index), in);
    note_result(cell == SK_CELL_THEME ? "skins-theme" : "skins-palette", result);
    if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
        if (cell == SK_CELL_THEME)
            sk_look ^= 1;
        else
            sk_palette ^= 1;
    }
    return result.consumed;
}

/* -------------------------------------------------------------- hotspots */

#define SK_SAMPLES 4

/* A 3 px target on a point of one side's button face or progress fill: the
 * pixels a gate compares across looks and palettes. Only published while
 * the point is inside the scroll viewport. */
static int sk_push_sample(int side, int part, rmgui_rect_t at, char *label, size_t cap)
{
    static const char *const sides[2] = {"plain", "skinned"};
    static const char *const parts[2] = {"button", "fill"};
    int size = dpx(3);
    int x = at.x + (part == 0 ? dpx(5) : at.w * 3 / 10);
    int y = at.y + at.h / 2;
    rmgui_rect_t viewport = node_rect(skins.nodes[SK_CELL_VIEWPORT]);

    if (!rect_contains(viewport, x, y))
        return 0;
    (void)snprintf(label, cap, "side=%s part=%s", sides[side], parts[part]);
    return push_hotspot("skins-sample", label, g.page,
                        (rmgui_rect_t){x - size / 2, y - size / 2, size, size});
}

static int sk_push_samples(void)
{
    static char labels[SK_SAMPLES][48];
    int side;

    for (side = 0; side < 2; ++side) {
        rmgui_rect_t column = node_rect(skins.nodes[side == 0 ? SK_CELL_PLAIN : SK_CELL_SKINNED]);
        if (column.w <= 0 || sk_layout_column(column.w) != 0)
            continue;
        sk_org_x = column.x;
        sk_org_y = column.y;
        if (sk_push_sample(side, 0, sk_at(sk_geo.button[0]), labels[side * 2], sizeof labels[0]) != 0 ||
            sk_push_sample(side, 1, sk_at(sk_geo.bar[0]), labels[side * 2 + 1], sizeof labels[0]) != 0)
            return -1;
    }
    return 0;
}

static int hotspots(void)
{
    static char theme_label[96], palette_label[96];

    if (!skins.live || skins.nodes[SK_CELL_THEME] == 0)
        return 0;
    (void)snprintf(theme_label, sizeof theme_label, "theme=%d look=%s bound=%d entries=%lu",
                   sk_look, LOOKS[sk_look].token, skins.binding[sk_look].count != 0,
                   (unsigned long)skins.set.count);
    (void)snprintf(palette_label, sizeof palette_label,
                   "palette=%d bound=%d entries=%lu", sk_palette,
                   skins.binding[sk_look].count != 0, (unsigned long)skins.set.count);
    if (push_hotspot("skins-theme", theme_label, g.page, node_rect(skins.nodes[SK_CELL_THEME])) != 0 ||
        push_hotspot("skins-palette", palette_label, g.page,
                     node_rect(skins.nodes[SK_CELL_PALETTE])) != 0)
        return -1;
    return sk_push_samples();
}

const page_hooks_t SKINS_PAGE = {build, paint, event, hotspots, leave, NULL, NULL, NULL};
