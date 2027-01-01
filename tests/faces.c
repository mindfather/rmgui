/*
 * Standalone proof for the RMGui element faces and element input: the
 * painters and input functions link and run against the library archive
 * through the installed headers alone, every painted arm is reachable, every
 * face stays inside the rect it was handed, and the input contracts a host
 * cannot observe from pixels hold.
 *
 * The paint checks are arm presence (pressed vs released, checked vs
 * unchecked, selected vs unselected, detents vs none, thumb vs gutter)
 * because a dropped or mis-mapped arm is the plausible painter bug. The
 * input checks cover the edges a hand-written state machine gets wrong: the
 * slider's track ends, a dropdown closed by an outside press, a DISABLED
 * element staying silent, a tab or field disabled mid-press, tab HOME/END
 * skipping disabled tabs, a window drag stopping at its minimum and bounds,
 * a button acting on keys it was never given FOCUS_IN for, and an ellipsized
 * text leaf painting glyphs the font has. The blend checks hold translucent
 * fills and glyph draws over noise to the per-channel straight-over rule,
 * bit for bit, against a reference loop.
 *
 * usage: faces <font.ttf>
 */
#include "rmgui/rmgui.h"
#include "rmgui/font.h"
#include "rmgui/skin_builtin.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FB_W 160
#define FB_H 64

static int failures;
/* The one font every face is painted in. */
static rmgui_font_t g_font;

/* The library never reads files: the test reads the font named on the
 * command line and hands the bytes to rmgui_font_init. g_font borrows the
 * bytes, so they are intentionally never freed. */
static unsigned char *boundary_load_font(const char *path, size_t *length)
{
    FILE *fp = fopen(path, "rb");
    unsigned char *data;
    long end;
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) != 0 || (end = ftell(fp)) <= 0 ||
        fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)end);
    if (data == NULL) {
        fclose(fp);
        return NULL;
    }
    if (fread(data, 1, (size_t)end, fp) != (size_t)end) {
        free(data);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *length = (size_t)end;
    return data;
}

#define EXPECT(condition, ...)                                                \
    do {                                                                      \
        if (!(condition)) {                                                   \
            printf("FAIL %s:%d ", __FILE__, __LINE__);                        \
            printf(__VA_ARGS__);                                              \
            printf("\n");                                                     \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

static const rmgui_rect_t WIDGET = {20, 8, 100, 44};

static void blank(rmgui_fb_t *fb)
{
    rmgui_fb_clear(fb, (rmgui_color_t){0, 0, 0, 255});
}

static size_t painted_inside(const rmgui_fb_t *fb, rmgui_rect_t r)
{
    size_t count = 0;
    for (int y = r.y; y < r.y + r.h; ++y)
        for (int x = r.x; x < r.x + r.w; ++x) {
            const uint8_t *p = &fb->pixels[((size_t)y * fb->width + x) * 4u];
            if (p[0] || p[1] || p[2] || p[3] != 255)
                ++count;
        }
    return count;
}

static size_t painted_outside(const rmgui_fb_t *fb, rmgui_rect_t r)
{
    size_t count = 0;
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            const uint8_t *p = &fb->pixels[((size_t)y * fb->width + x) * 4u];
            int inside = x >= r.x && x < r.x + r.w && y >= r.y &&
                         y < r.y + r.h;
            if (inside)
                continue;
            if (p[0] || p[1] || p[2] || p[3] != 255)
                ++count;
        }
    return count;
}

static void snapshot(const rmgui_fb_t *fb, uint8_t *out)
{
    memcpy(out, fb->pixels,
           (size_t)fb->width * (size_t)fb->height * RMGUI_FB_BYTES_PER_PIXEL);
}

static int differs(const rmgui_fb_t *fb, const uint8_t *previous)
{
    return memcmp(fb->pixels, previous,
                  (size_t)fb->width * (size_t)fb->height *
                      RMGUI_FB_BYTES_PER_PIXEL) != 0;
}

static void resolve(rmgui_style_class_t class_id, rmgui_style_states_t state,
                    rmgui_style_resolved_t *out)
{
    if (rmgui_style_resolve(rmgui_style_builtin(), class_id, state, 14, 100,
                            out) != 0) {
        printf("FAIL resolve class=%d state=%d\n", (int)class_id, (int)state);
        ++failures;
        memset(out, 0, sizeof *out);
    }
}

static void expect_contained(rmgui_fb_t *fb, const char *name)
{
    EXPECT(painted_inside(fb, WIDGET) > 0, "%s painted nothing", name);
    EXPECT(painted_outside(fb, WIDGET) == 0,
           "%s painted %zu pixels outside its rect", name,
           painted_outside(fb, WIDGET));
}

static rmgui_input_t pointer(rmgui_input_kind_t kind, int x, int y)
{
    rmgui_input_t in;

    memset(&in, 0, sizeof in);
    in.kind = kind;
    in.u.pointer.x = x;
    in.u.pointer.y = y;
    return in;
}

static rmgui_input_t key(rmgui_input_key_t k)
{
    rmgui_input_t in;

    memset(&in, 0, sizeof in);
    in.kind = RMGUI_INPUT_KIND_KEY;
    in.u.key.key = k;
    return in;
}

static rmgui_input_t event(rmgui_input_kind_t kind)
{
    rmgui_input_t in;

    memset(&in, 0, sizeof in);
    in.kind = kind;
    return in;
}

/*
 * A box cut by its clip keeps its geometry: inside the clip every pixel is
 * the unclipped box's, outside nothing is written. Catches a painter that
 * draws the box at the clipped rect (its top ring lands on the clip edge,
 * where the unclipped box has fill) and one that ignores the clip.
 */
static void check_box_clipped(rmgui_fb_t *fb, uint8_t *before)
{
    const rmgui_rect_t clip = {WIDGET.x + 7, WIDGET.y + 9, WIDGET.w, WIDGET.h - 20};
    rmgui_style_resolved_t style;
    size_t outside = 0;
    size_t differ = 0;
    size_t inside = 0;

    resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_FOCUSED, &style);
    EXPECT(style.border_width > 0, "the TEXT_FIELD record strokes a border");
    blank(fb);
    rmgui_paint_box(fb, WIDGET, &style);
    snapshot(fb, before);
    blank(fb);
    rmgui_paint_box_clipped(fb, WIDGET, (rmgui_rect_t){0, 0, FB_W, FB_H}, &style);
    EXPECT(!differs(fb, before), "an uncut clipped box differs from rmgui_paint_box");
    blank(fb);
    rmgui_paint_box_clipped(fb, WIDGET, clip, &style);
    for (int y = 0; y < FB_H; ++y)
        for (int x = 0; x < FB_W; ++x) {
            size_t at = ((size_t)y * FB_W + (size_t)x) * 4u;
            int in = x >= clip.x && x < clip.x + clip.w && y >= clip.y &&
                     y < clip.y + clip.h;
            const uint8_t *p = &fb->pixels[at];
            if (!in && (p[0] || p[1] || p[2] || p[3] != 255))
                ++outside;
            if (in && memcmp(p, &before[at], 4) != 0)
                ++differ;
            inside += in;
        }
    EXPECT(inside > 0 && outside == 0, "the cut box wrote %zu pixels outside its clip",
           outside);
    EXPECT(differ == 0, "%zu pixels of the cut box are not the whole box's", differ);
    blank(fb);
    rmgui_paint_box_clipped(NULL, WIDGET, clip, &style);
    rmgui_paint_box_clipped(fb, WIDGET, clip, NULL);
    rmgui_paint_box_clipped(fb, WIDGET, (rmgui_rect_t){0, 0, 0, 0}, &style);
    EXPECT(painted_inside(fb, (rmgui_rect_t){0, 0, FB_W, FB_H}) == 0,
           "a NULL argument or an empty clip painted");
}

/*
 * The indicator rect is where rmgui_choice_paint draws the indicator: an
 * option painted without a label paints from the rect's top-left corner
 * and no further than its right and bottom edges (a radio's disc spans
 * 2 * (w / 2) + 1 columns, so it may take one more), at 100% and 200%, in
 * a full row and one short enough to shrink the indicator. Catches a rect
 * missing the inset, the vertical centring or the fit to a short row.
 */
static void check_choice_indicator(rmgui_fb_t *fb)
{
    rmgui_style_resolved_t style;
    rmgui_rect_t box;
    int kind, row, scale;

    resolve(RMGUI_STYLE_CLASS_CHOICE, RMGUI_STYLE_STATE_SELECTED, &style);
    for (kind = 0; kind < 2; ++kind)
        for (row = 0; row < 2; ++row)
            for (scale = 100; scale <= 200; scale += 100) {
                rmgui_rect_t r = row == 0 ? WIDGET
                                          : (rmgui_rect_t){20, 8, 100,
                                                           (style.indicator_size - 4) *
                                                               scale / 100};
                int left = FB_W, top = FB_H, right = -1, bottom = -1;
                int slack = kind == RMGUI_CHOICE_KIND_RADIO ? 1 : 0;
                box = rmgui_choice_indicator_rect(&style, scale, r);
                blank(fb);
                rmgui_choice_paint(fb, &g_font, &style, scale, r, r,
                                   (rmgui_choice_kind_t)kind, NULL);
                for (int y = 0; y < FB_H; ++y)
                    for (int x = 0; x < FB_W; ++x) {
                        const uint8_t *p = &fb->pixels[((size_t)y * FB_W + (size_t)x) * 4u];
                        if (!(p[0] || p[1] || p[2] || p[3] != 255))
                            continue;
                        left = x < left ? x : left;
                        top = y < top ? y : top;
                        right = x > right ? x : right;
                        bottom = y > bottom ? y : bottom;
                    }
                EXPECT(box.w == box.h && box.w > 0 && box.y >= r.y &&
                           box.y + box.h <= r.y + r.h,
                       "indicator %d,%d,%d,%d is not a square inside its row", box.x,
                       box.y, box.w, box.h);
                EXPECT(left == box.x && top == box.y &&
                           right >= box.x + box.w - 1 && right <= box.x + box.w - 1 + slack &&
                           bottom >= box.y + box.h - 1 &&
                           bottom <= box.y + box.h - 1 + slack,
                       "kind %d row %d scale %d: painted %d,%d..%d,%d for indicator "
                       "%d,%d,%d,%d",
                       kind, row, scale, left, top, right, bottom, box.x, box.y, box.w,
                       box.h);
            }
    box = rmgui_choice_indicator_rect(NULL, 100, WIDGET);
    EXPECT(box.w == 0 && box.h == 0, "NULL rs yields a non-zero indicator rect");
    box = rmgui_choice_indicator_rect(&style, 401, WIDGET);
    EXPECT(box.w == 0 && box.h == 0, "scale 401 yields a non-zero indicator rect");
}

static void check_paint(rmgui_fb_t *fb, uint8_t *before)
{
    rmgui_style_resolved_t style;
    rmgui_style_resolved_t pressed_style;
    rmgui_color_t label;
    size_t face_pixel;
    rmgui_slider_t slider;
    const int64_t detents[] = {25, 50, 75};
    rmgui_scroll_t scroll;

    resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_FOCUSED, &style);
    blank(fb);
    rmgui_paint_box(fb, WIDGET, &style);
    expect_contained(fb, "box");

    resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &style);
    resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_PRESSED, &pressed_style);
    blank(fb);
    rmgui_button_paint(fb, &g_font, &style, WIDGET, WIDGET, "Submit");
    expect_contained(fb, "button");
    snapshot(fb, before);
    blank(fb);
    rmgui_button_paint(fb, &g_font, &pressed_style, WIDGET, WIDGET, "Submit");
    EXPECT(differs(fb, before), "button pressed arm missing");
    /*
     * DISABLED overlay is painted by the button, not by a host: it
     * composites over its background, under the stroke and label.
     */
    {
        rmgui_style_resolved_t disabled_style;
        const uint8_t *pixel;
        rmgui_color_t face;
        rmgui_color_t tint;
        int expect_r;

        resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_DISABLED,
                &disabled_style);
        face = disabled_style.background;
        tint = disabled_style.overlay_disabled;
        EXPECT(tint.a != 0, "the builtin disabled overlay is painted");
        blank(fb);
        rmgui_button_paint(fb, &g_font, &style, WIDGET, WIDGET, "Submit");
        face_pixel = ((size_t)(WIDGET.y + 2) * (size_t)fb->width +
                      (size_t)(WIDGET.x + 2)) * 4u;
        pixel = &fb->pixels[face_pixel];
        EXPECT(pixel[0] == face.r && pixel[1] == face.g && pixel[2] == face.b,
               "the enabled face samples button.normal (got %u,%u,%u)",
               pixel[0], pixel[1], pixel[2]);
        blank(fb);
        rmgui_button_paint(fb, &g_font, &disabled_style, WIDGET, WIDGET, "Submit");
        expect_contained(fb, "button disabled");
        pixel = &fb->pixels[face_pixel];
        expect_r = (int)face.r +
                   (((int)tint.r - (int)face.r) * (int)tint.a + 127) / 255;
        EXPECT(pixel[0] != face.r || pixel[1] != face.g || pixel[2] != face.b,
               "DISABLED painted no tint over the face");
        EXPECT(pixel[0] >= expect_r - 2 && pixel[0] <= expect_r + 2,
               "DISABLED face is the tint composited over the face "
               "(want ~%d, got %u)", expect_r, pixel[0]);
    }

    resolve(RMGUI_STYLE_CLASS_CHOICE, RMGUI_STYLE_STATE_NORMAL, &style);
    resolve(RMGUI_STYLE_CLASS_CHOICE, RMGUI_STYLE_STATE_SELECTED, &pressed_style);
    blank(fb);
    rmgui_choice_paint(fb, &g_font, &style, 100, WIDGET, WIDGET, RMGUI_CHOICE_KIND_CHECK,
                       "Enabled");
    expect_contained(fb, "checkbox");
    snapshot(fb, before);
    blank(fb);
    rmgui_choice_paint(fb, &g_font, &pressed_style, 100, WIDGET, WIDGET,
                       RMGUI_CHOICE_KIND_CHECK, "Enabled");
    EXPECT(differs(fb, before), "checkbox check arm missing");
    expect_contained(fb, "checkbox checked");
    snapshot(fb, before);
    blank(fb);
    rmgui_choice_paint(fb, &g_font, &style, 100, WIDGET, WIDGET, RMGUI_CHOICE_KIND_RADIO,
                       "Enabled");
    EXPECT(differs(fb, before), "radio disc arm missing");
    expect_contained(fb, "radio");
    snapshot(fb, before);
    blank(fb);
    rmgui_choice_paint(fb, &g_font, &pressed_style, 100, WIDGET, WIDGET,
                       RMGUI_CHOICE_KIND_RADIO, "Enabled");
    EXPECT(differs(fb, before), "radio selected-dot arm missing");
    expect_contained(fb, "radio checked");

    resolve(RMGUI_STYLE_CLASS_SLIDER, RMGUI_STYLE_STATE_NORMAL, &style);
    EXPECT(rmgui_slider_init(&slider, 0, 100, 0) == 0, "slider init");
    blank(fb);
    rmgui_slider_paint(fb, &style, WIDGET, WIDGET, &slider, NULL, 0);
    expect_contained(fb, "slider min");
    snapshot(fb, before);
    slider.value = 100;
    blank(fb);
    rmgui_slider_paint(fb, &style, WIDGET, WIDGET, &slider, NULL, 0);
    EXPECT(differs(fb, before), "slider fill and thumb travel arm missing");
    expect_contained(fb, "slider max");
    snapshot(fb, before);
    blank(fb);
    rmgui_slider_paint(fb, &style, WIDGET, WIDGET, &slider, detents,
                       sizeof detents / sizeof detents[0]);
    EXPECT(differs(fb, before), "slider detent arm missing");
    expect_contained(fb, "slider detents");

    resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &style);
    blank(fb);
    rmgui_tab_paint(fb, &g_font, &style, WIDGET, WIDGET, "Elements");
    expect_contained(fb, "tab");
    snapshot(fb, before);
    blank(fb);
    resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_SELECTED, &pressed_style);
    rmgui_tab_paint(fb, &g_font, &pressed_style, WIDGET, WIDGET, "Elements");
    EXPECT(differs(fb, before), "tab selected bottom-edge arm missing");
    snapshot(fb, before);
    blank(fb);
    resolve(RMGUI_STYLE_CLASS_TAB,
            RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED,
            &pressed_style);
    rmgui_tab_paint(fb, &g_font, &pressed_style, WIDGET, WIDGET, "Elements");
    EXPECT(differs(fb, before), "tab focus-edge arm missing");
    blank(fb);
    rmgui_tab_paint_shelf(fb, &style, WIDGET, WIDGET,
                          (rmgui_rect_t){WIDGET.x + 10, WIDGET.y, 20, WIDGET.h});
    expect_contained(fb, "tab shelf");
    snapshot(fb, before);
    blank(fb);
    rmgui_tab_paint_shelf(fb, &style, WIDGET, WIDGET, (rmgui_rect_t){0, 0, 0, 0});
    EXPECT(differs(fb, before),
           "tab shelf selection interruption arm missing");

    resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &style);
    blank(fb);
    rmgui_list_row_paint(fb, &g_font, &style, WIDGET, WIDGET, "Row 01");
    expect_contained(fb, "list row");

    resolve(RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_STATE_NORMAL, &style);
    label = style.text;
    blank(fb);
    rmgui_dropdown_paint(fb, &g_font, &style, WIDGET, WIDGET, "Option 01");
    expect_contained(fb, "dropdown closed row");

    memset(&scroll, 0, sizeof scroll);
    scroll.vertical.track = (rmgui_rect_t){WIDGET.x, WIDGET.y, 12, WIDGET.h};
    blank(fb);
    rmgui_scroll_paint(fb, &scroll, WIDGET);
    expect_contained(fb, "scrollbar gutter");
    snapshot(fb, before);
    scroll.vertical.thumb = (rmgui_rect_t){WIDGET.x, WIDGET.y + 4, 12, 16};
    blank(fb);
    rmgui_scroll_paint(fb, &scroll, WIDGET);
    EXPECT(differs(fb, before), "scrollbar thumb arm missing");
    expect_contained(fb, "scrollbar thumb");

    /* Text obeys the clip rect, not the widget rect: the host relies on it. */
    blank(fb);
    rmgui_paint_text(fb, &g_font, WIDGET, WIDGET, WIDGET.x + 2, WIDGET.y + 2,
                     "Clipped text", 12, 14, label);
    EXPECT(painted_inside(fb, WIDGET) > 0, "text painted nothing");
    snapshot(fb, before);
    blank(fb);
    rmgui_paint_text(fb, &g_font, WIDGET, (rmgui_rect_t){WIDGET.x, WIDGET.y, 0, 0},
                     WIDGET.x + 2, WIDGET.y + 2, "Clipped text", 12, 14, label);
    EXPECT(painted_inside(fb, WIDGET) == 0, "empty clip still painted text");
    /* Text is length-bounded: the bytes past `length` are never drawn, so a
     * span of a longer string paints exactly what that span alone paints. */
    blank(fb);
    rmgui_paint_text(fb, &g_font, WIDGET, WIDGET, WIDGET.x + 2, WIDGET.y + 2,
                     "Clipped text", 7, 14, label);
    EXPECT(differs(fb, before), "length 7 painted the whole string");
    snapshot(fb, before);
    blank(fb);
    rmgui_paint_text(fb, &g_font, WIDGET, WIDGET, WIDGET.x + 2, WIDGET.y + 2,
                     "Clipped", 7, 14, label);
    EXPECT(!differs(fb, before), "a span painted differently from its bytes");
}

/*
 * The pointer reaches both ends of the value range at the slider's outer
 * pixels and clamps past them, and the thumb painted at either end stays
 * inside the slider's rect. A non-zero minimum and a range that does not
 * divide the track catch a mapping that drops `minimum` or rounds the last
 * column short of `maximum`.
 */
static void check_slider_ends(void)
{
    rmgui_style_resolved_t rs;
    rmgui_slider_t slider;
    rmgui_input_t in;
    rmgui_input_result_t r;
    rmgui_rect_t thumb;
    int y = WIDGET.y + WIDGET.h / 2;
    int last = WIDGET.x + WIDGET.w - 1;

    resolve(RMGUI_STYLE_CLASS_SLIDER, RMGUI_STYLE_STATE_NORMAL, &rs);
    EXPECT(rmgui_slider_init(&slider, -5, 37, 10) == 0, "slider init");

    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, WIDGET.x, y);
    r = rmgui_slider_input(&slider, &rs, WIDGET, &in);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_CHANGE && r.value == -5 &&
               slider.value == -5 && r.captured,
           "press on the slider's first pixel sets the minimum (kind %d, "
           "value %d)", (int)r.kind, (int)slider.value);
    in = pointer(RMGUI_INPUT_KIND_POINTER_MOVE, WIDGET.x - 40, y);
    r = rmgui_slider_input(&slider, &rs, WIDGET, &in);
    EXPECT(slider.value == -5 && r.kind == RMGUI_INPUT_RESULT_NONE,
           "dragging left of the track clamps at the minimum (value %d)",
           (int)slider.value);
    in = pointer(RMGUI_INPUT_KIND_POINTER_RELEASE, WIDGET.x - 40, y);
    r = rmgui_slider_input(&slider, &rs, WIDGET, &in);
    EXPECT(!r.captured && slider.capture == 0, "release ends the drag");
    thumb = rmgui_slider_thumb_rect(&slider, &rs, WIDGET);
    EXPECT(thumb.x >= WIDGET.x, "thumb at the minimum starts inside the rect "
           "(x %d)", thumb.x);

    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, last, y);
    r = rmgui_slider_input(&slider, &rs, WIDGET, &in);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_CHANGE && r.value == 37 &&
               slider.value == 37,
           "press on the slider's last pixel sets the maximum (kind %d, "
           "value %d)", (int)r.kind, (int)slider.value);
    in = pointer(RMGUI_INPUT_KIND_POINTER_MOVE, last + 40, y);
    r = rmgui_slider_input(&slider, &rs, WIDGET, &in);
    EXPECT(slider.value == 37 && r.kind == RMGUI_INPUT_RESULT_NONE,
           "dragging right of the track clamps at the maximum (value %d)",
           (int)slider.value);
    in = pointer(RMGUI_INPUT_KIND_POINTER_RELEASE, last + 40, y);
    rmgui_slider_input(&slider, &rs, WIDGET, &in);
    thumb = rmgui_slider_thumb_rect(&slider, &rs, WIDGET);
    EXPECT(thumb.x + thumb.w <= WIDGET.x + WIDGET.w,
           "thumb at the maximum ends inside the rect (%d > %d)",
           thumb.x + thumb.w, WIDGET.x + WIDGET.w);
}

/*
 * An open dropdown closes with CANCEL on a press outside its row and every
 * option, leaves the committed option alone, and does not consume the press
 * (the host routes it on to whatever lies under it).
 */
static void check_dropdown_outside_press(void)
{
    const rmgui_rect_t row = {WIDGET.x, WIDGET.y, WIDGET.w, 12};
    const rmgui_rect_t options[2] = {{WIDGET.x, WIDGET.y + 12, WIDGET.w, 12},
                                     {WIDGET.x, WIDGET.y + 24, WIDGET.w, 12}};
    rmgui_dropdown_t dd;
    rmgui_input_t in;
    rmgui_input_result_t r;

    EXPECT(rmgui_dropdown_init(&dd, 4, 2, 1) == 0, "dropdown init");
    in = key(RMGUI_INPUT_KEY_ENTER);
    r = rmgui_dropdown_input(&dd, row, options, &in);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_OPEN && dd.open == 1,
           "ENTER opens the dropdown (kind %d)", (int)r.kind);
    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, 2, 2);
    r = rmgui_dropdown_input(&dd, row, options, &in);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_CANCEL && dd.open == 0,
           "a press outside the open dropdown cancels it (kind %d, open %u)",
           (int)r.kind, dd.open);
    EXPECT(!r.consumed, "the cancelling outside press is left to the host");
    EXPECT(dd.selected == 1, "cancel keeps the committed option (%zu)",
           dd.selected);
}

/*
 * HOME and END select the first and last ENABLED tab: with the strip's end
 * tabs disabled, a selection that lands on index 0 or count - 1 is wrong.
 */
static void check_tab_home_end(void)
{
    const rmgui_tab_item_t items[4] = {
        {1, 101, 0}, {2, 102, 0}, {3, 103, 0}, {4, 104, 0}};
    const rmgui_rect_t tabs[4] = {{WIDGET.x, WIDGET.y, 20, 12},
                                  {WIDGET.x + 20, WIDGET.y, 20, 12},
                                  {WIDGET.x + 40, WIDGET.y, 20, 12},
                                  {WIDGET.x + 60, WIDGET.y, 20, 12}};
    rmgui_tab_t tab;
    rmgui_input_t in;
    rmgui_input_result_t r;

    EXPECT(rmgui_tab_init(&tab, items, 4, (uint64_t[4]){0},
                          (uint8_t[4]){1, 0, 0, 1}, 4, 1) == 0, "tab init");
    in = key(RMGUI_INPUT_KEY_END);
    r = rmgui_tab_input(&tab, tabs, &in);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_CHANGE && r.value == 2 &&
               tab.selected == 2,
           "END selects the last enabled tab (kind %d, selected %zu)",
           (int)r.kind, tab.selected);
    in = key(RMGUI_INPUT_KEY_HOME);
    r = rmgui_tab_input(&tab, tabs, &in);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_CHANGE && r.value == 1 &&
               tab.selected == 1,
           "HOME selects the first enabled tab (kind %d, selected %zu)",
           (int)r.kind, tab.selected);
}

/*
 * A tab the host disables between press and release is not selected by the
 * release, and never reports PRESSED while disabled.
 */
static void check_tab_disabled_mid_press(void)
{
    const rmgui_tab_item_t items[2] = {{1, 101, 0}, {2, 102, 0}};
    const rmgui_rect_t tabs[2] = {{WIDGET.x, WIDGET.y, 20, 12},
                                  {WIDGET.x + 20, WIDGET.y, 20, 12}};
    rmgui_tab_t tab;
    rmgui_input_t in;
    rmgui_input_result_t r;

    EXPECT(rmgui_tab_init(&tab, items, 2, (uint64_t[2]){0},
                          (uint8_t[2]){0}, 2, 0) == 0, "tab init");
    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, WIDGET.x + 25, WIDGET.y + 5);
    (void)rmgui_tab_input(&tab, tabs, &in);
    tab.disabled[1] = 1;
    EXPECT(!(rmgui_tab_states(&tab, 1) & RMGUI_STYLE_STATE_PRESSED),
           "a disabled tab reports PRESSED (states 0x%x)",
           (unsigned)rmgui_tab_states(&tab, 1));
    in = pointer(RMGUI_INPUT_KIND_POINTER_RELEASE, WIDGET.x + 25, WIDGET.y + 5);
    r = rmgui_tab_input(&tab, tabs, &in);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_NONE && tab.selected == 0,
           "release on a tab disabled mid-press selected it (kind %d, "
           "selected %zu)", (int)r.kind, tab.selected);
}

/*
 * A field the host disables mid-drag drops the drag: the next move neither
 * shows PRESSED nor moves the caret.
 */
static void check_field_disabled_mid_drag(void)
{
    static char text[64] = "hello world this is text";
    const rmgui_rect_t rect = {0, 0, 300, 24};
    const rmgui_rect_t content = {2, 2, 296, 20};
    const rmgui_field_metrics_t metrics = {&g_font, 14, 16, 1, 100, 0, NULL};
    rmgui_field_t field;
    rmgui_field_layout_t layout;
    rmgui_input_t in;
    uint32_t caret;

    memset(&field, 0, sizeof field);
    memset(&layout, 0, sizeof layout);
    EXPECT(rmgui_field_bind(&field, text, sizeof text - 1) == 0 &&
               rmgui_field_layout(&field, &metrics, content, &layout) == 0,
           "field setup");
    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, 10, 10);
    (void)rmgui_field_input(&field, &layout, rect, &in);
    caret = field.caret;
    field.states |= RMGUI_STYLE_STATE_DISABLED;
    in = pointer(RMGUI_INPUT_KIND_POINTER_MOVE, 200, 10);
    (void)rmgui_field_input(&field, &layout, rect, &in);
    EXPECT(!(field.states & RMGUI_STYLE_STATE_PRESSED),
           "a field disabled mid-drag shows PRESSED (states 0x%x)",
           (unsigned)field.states);
    EXPECT(field.caret == caret,
           "a field disabled mid-drag moved its caret %u -> %u",
           (unsigned)caret, (unsigned)field.caret);
}

static void check_field_bar_cancel(void)
{
    static char text[256] =
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16\n17\n18\n19\n";
    const rmgui_rect_t rect = {0, 0, 300, 64};
    const rmgui_rect_t content = {2, 2, 296, 60};
    const rmgui_field_metrics_t metrics = {&g_font, 14, 16, 1, 100, 0, NULL};
    int cancel;

    for (cancel = 0; cancel < 3; ++cancel) {
        rmgui_field_t field = {0};
        rmgui_field_layout_t layout = {0};
        rmgui_input_t in = {0};
        rmgui_rect_t thumb;
        field.multiline = 1;
        EXPECT(rmgui_field_bind(&field, text, sizeof text - 1) == 0,
               "multiline field bind");
        field.view_row = 0;
        field.view_explicit = 1;
        EXPECT(rmgui_field_layout(&field, &metrics, content, &layout) == 0 &&
                   layout.has_bar, "multiline field scrollbar setup");
        thumb = layout.bar.vertical.thumb;
        in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS,
                     thumb.x + thumb.w / 2, thumb.y + thumb.h / 2);
        (void)rmgui_field_input(&field, &layout, rect, &in);
        EXPECT(layout.bar.vertical.dragging &&
                   layout.bar.vertical.pressed == RMGUI_SCROLL_PART_THUMB,
               "field scrollbar starts captured");
        in.kind = cancel == 0 ? RMGUI_INPUT_KIND_POINTER_LEAVE :
                  cancel == 1 ? RMGUI_INPUT_KIND_FOCUS_OUT : RMGUI_INPUT_KIND_POINTER_MOVE;
        if (cancel == 2) field.states |= RMGUI_STYLE_STATE_DISABLED;
        (void)rmgui_field_input(&field, &layout, rect, &in);
        EXPECT(!layout.bar.vertical.dragging &&
                   layout.bar.vertical.pressed == RMGUI_SCROLL_PART_NONE &&
                   layout.bar.vertical.repeat_ms == 0,
               "field cancellation %d clears every scrollbar capture state", cancel);
        field.states &= (uint8_t)~RMGUI_STYLE_STATE_DISABLED;
        EXPECT(rmgui_field_layout(&field, &metrics, content, &layout) == 0,
               "retained field layout after cancellation");
        thumb = layout.bar.vertical.thumb;
        in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS,
                     thumb.x + thumb.w / 2, thumb.y + thumb.h / 2);
        (void)rmgui_field_input(&field, &layout, rect, &in);
        EXPECT(layout.bar.vertical.dragging, "fresh field scrollbar press %d captures", cancel);
        in.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
        in.u.pointer.y += 20;
        (void)rmgui_field_input(&field, &layout, rect, &in);
        EXPECT(field.view_row > 0, "fresh field scrollbar drag %d moves", cancel);
    }
}

/*
 * A field's embedded scrollbar follows the style in its metrics: arrows from
 * an installed snapshot are laid out, painted and worked (one row per press,
 * more per held repeat), and a style the metrics do not name leaves the bar
 * as the built-in's.
 */
static void check_field_bar_steppers(void)
{
    static char text[256] =
        "0\n1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12\n13\n14\n15\n16\n17\n18\n19\n";
    const rmgui_rect_t rect = {0, 0, 120, 64};
    const rmgui_rect_t content = {2, 2, 116, 60};
    rmgui_style_snapshot_t installed = *rmgui_style_builtin();
    rmgui_field_metrics_t plain = {&g_font, 14, 16, 1, 100, 0, NULL};
    rmgui_field_metrics_t steppers = plain;
    rmgui_field_t field = {0};
    rmgui_field_layout_t layout = {0};
    rmgui_rect_t increment, decrement;
    rmgui_input_t in;
    rmgui_style_resolved_t rs;
    static uint8_t with_arrows[(size_t)FB_W * FB_H * RMGUI_FB_BYTES_PER_PIXEL];
    static uint8_t without[(size_t)FB_W * FB_H * RMGUI_FB_BYTES_PER_PIXEL];
    rmgui_fb_t fb_with = {FB_W, FB_H, with_arrows}, fb_without = {FB_W, FB_H, without};
    size_t y, x, differing = 0;

    installed.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_BOTH;
    steppers.style = &installed;
    field.multiline = 1;
    EXPECT(rmgui_field_bind(&field, text, sizeof text - 1) == 0, "stepper field bind");
    field.view_row = 0;
    field.view_explicit = 1;
    EXPECT(rmgui_field_layout(&field, &plain, content, &layout) == 0 && layout.has_bar,
           "stepper field setup");
    EXPECT(layout.bar.vertical.decrement.w == 0 && layout.bar.vertical.increment.w == 0,
           "a field without a style lays out the built-in bar, no arrows");
    EXPECT(rmgui_field_layout(&field, &steppers, content, &layout) == 0 &&
               layout.bar.vertical.decrement.h > 0 && layout.bar.vertical.increment.h > 0,
           "a field whose metrics name a style with arrows lays them out");
    decrement = layout.bar.vertical.decrement;
    increment = layout.bar.vertical.increment;

    resolve(RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_STYLE_STATE_NORMAL, &rs);
    blank(&fb_with);
    blank(&fb_without);
    rmgui_field_paint(&fb_with, &g_font, &rs, rect, rect, &field, &layout, RMGUI_FIELD_CARET_HIDDEN);
    EXPECT(rmgui_field_layout(&field, &plain, content, &layout) == 0, "stepper field relayout");
    rmgui_field_paint(&fb_without, &g_font, &rs, rect, rect, &field, &layout, RMGUI_FIELD_CARET_HIDDEN);
    for (y = (size_t)decrement.y; y < (size_t)(decrement.y + decrement.h); ++y)
        for (x = (size_t)decrement.x; x < (size_t)(decrement.x + decrement.w); ++x)
            differing += memcmp(with_arrows + (y * FB_W + x) * RMGUI_FB_BYTES_PER_PIXEL,
                                without + (y * FB_W + x) * RMGUI_FB_BYTES_PER_PIXEL,
                                RMGUI_FB_BYTES_PER_PIXEL) != 0;
    EXPECT(differing > 0, "the field paints the arrow the style asks for");

    EXPECT(rmgui_field_layout(&field, &steppers, content, &layout) == 0, "stepper relayout");
    EXPECT(field.view_row == 0 && rmgui_field_step(&field, &layout, 500) == 0,
           "stepping a field with no held arrow moves nothing");
    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, increment.x + increment.w / 2,
                 increment.y + increment.h / 2);
    (void)rmgui_field_input(&field, &layout, rect, &in);
    EXPECT(field.capture == 2 && field.view_row == 1 && field.view_explicit,
           "pressing the increment arrow scrolls one row and captures (row %u)",
           (unsigned)field.view_row);
    EXPECT(rmgui_field_step(&field, &layout, 399) == 0 && field.view_row == 1,
           "no repeat before the style's delay");
    EXPECT(rmgui_field_step(&field, &layout, 1) == 1 && field.view_row == 2,
           "the first repeat moves one row (row %u)", (unsigned)field.view_row);
    EXPECT(rmgui_field_step(&field, &layout, 120) == 1 && field.view_row == 4,
           "two intervals caught up at once move two rows (row %u)", (unsigned)field.view_row);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    (void)rmgui_field_input(&field, &layout, rect, &in);
    EXPECT(field.capture == 0 && rmgui_field_step(&field, &layout, 500) == 0 && field.view_row == 4,
           "a released arrow stops repeating");
    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, decrement.x + decrement.w / 2,
                 decrement.y + decrement.h / 2);
    (void)rmgui_field_input(&field, &layout, rect, &in);
    EXPECT(field.view_row == 3, "pressing the decrement arrow scrolls one row up (row %u)",
           (unsigned)field.view_row);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    (void)rmgui_field_input(&field, &layout, rect, &in);
}

/* The flag set every pre-flags standard window had: close, minimize and
 * resize bands, never maximize. */
#define OLD_FRAME_FLAGS (RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE | \
                         RMGUI_WINDOW_FRAME_RESIZABLE)

/* The window frame painter handed a NULL record or window paints nothing. */
static void check_window_frame_refusals(rmgui_fb_t *fb, uint8_t *before)
{
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t window;

    resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs);
    memset(&window, 0, sizeof window);
    window.frame = WIDGET;
    blank(fb);
    snapshot(fb, before);
    rmgui_window_frame_paint(fb, &g_font, NULL, &window, WIDGET, "t", NULL);
    rmgui_window_frame_paint(fb, &g_font, &rs, NULL, WIDGET, "t", NULL);
    EXPECT(!differs(fb, before),
           "window frame painted with a NULL record or window");
}


static int rect_eq(rmgui_rect_t r, int x, int y, int w, int h)
{
    return r.x == x && r.y == y && r.w == w && r.h == h;
}

static int mid_x(rmgui_rect_t r) { return r.x + r.w / 2; }
static int mid_y(rmgui_rect_t r) { return r.y + r.h / 2; }

/* The drag fixture: one STANDARD window at {20, 20, 200, 120} inside
 * {0, 0, 400, 300}. */
typedef struct {
    rmgui_window_frame_window_t win;
    rmgui_window_frame_drag_t drag;
    rmgui_size_t min;
    rmgui_rect_t bounds, out;
} drag_fixture_t;

/* One pointer event at (x, y) through rmgui_window_frame_drag. */
static rmgui_input_result_t drag_event(drag_fixture_t *f, rmgui_input_kind_t kind, int x,
                                       int y)
{
    rmgui_input_t in = pointer(kind, x, y);
    return rmgui_window_frame_drag(&f->drag, &f->win, f->min, f->bounds, NULL, &in, &f->out);
}

/* A press at the centre of `grip`, then a MOVE by (dx, dy): the result of
 * that MOVE; the drag stays held. */
static rmgui_input_result_t drag_by(drag_fixture_t *f, rmgui_rect_t grip, int dx, int dy)
{
    rmgui_input_result_t r = drag_event(f, RMGUI_INPUT_KIND_POINTER_PRESS, mid_x(grip),
                                        mid_y(grip));
    EXPECT(r.consumed && r.captured && r.kind == RMGUI_INPUT_RESULT_NONE,
           "drag press at %d,%d not consumed and captured", mid_x(grip), mid_y(grip));
    return drag_event(f, RMGUI_INPUT_KIND_POINTER_MOVE, mid_x(grip) + dx, mid_y(grip) + dy);
}

static void drag_end(drag_fixture_t *f)
{
    rmgui_input_result_t r = drag_event(f, RMGUI_INPUT_KIND_POINTER_LEAVE, 0, 0);
    EXPECT(r.consumed && !r.captured, "LEAVE did not end the held drag");
}

/* rmgui_window_frame_part_at on the arranged drag fixture: every corner grip
 * at its outer pixel (the close control covers the top-right grip's
 * centre), every edge band, the title, both controls and the content at
 * their centres, and a point outside the frame. */
static void check_window_frame_parts(const rmgui_window_frame_window_t *w)
{
    const struct {
        int x, y;
        rmgui_window_frame_part_t part;
    } probes[] = {
        {w->resize_lt.x, w->resize_lt.y, RMGUI_WINDOW_FRAME_PART_RESIZE_LT},
        {w->resize_rt.x + w->resize_rt.w - 1, w->resize_rt.y,
         RMGUI_WINDOW_FRAME_PART_RESIZE_RT},
        {w->resize_lb.x, w->resize_lb.y + w->resize_lb.h - 1,
         RMGUI_WINDOW_FRAME_PART_RESIZE_LB},
        {w->resize_rb.x + w->resize_rb.w - 1, w->resize_rb.y + w->resize_rb.h - 1,
         RMGUI_WINDOW_FRAME_PART_RESIZE_RB},
        {mid_x(w->resize_l), mid_y(w->resize_l), RMGUI_WINDOW_FRAME_PART_RESIZE_L},
        {mid_x(w->resize_t), mid_y(w->resize_t), RMGUI_WINDOW_FRAME_PART_RESIZE_T},
        {mid_x(w->resize_r), mid_y(w->resize_r), RMGUI_WINDOW_FRAME_PART_RESIZE_R},
        {mid_x(w->resize_b), mid_y(w->resize_b), RMGUI_WINDOW_FRAME_PART_RESIZE_B},
        {mid_x(w->title), mid_y(w->title), RMGUI_WINDOW_FRAME_PART_MOVE},
        {mid_x(w->close_button), mid_y(w->close_button), RMGUI_WINDOW_FRAME_PART_NONE},
        {mid_x(w->minimize_button), mid_y(w->minimize_button), RMGUI_WINDOW_FRAME_PART_NONE},
        {mid_x(w->content), mid_y(w->content), RMGUI_WINDOW_FRAME_PART_NONE},
        {w->frame.x - 5, w->frame.y - 5, RMGUI_WINDOW_FRAME_PART_NONE},
    };
    size_t i;

    for (i = 0; i < sizeof probes / sizeof probes[0]; ++i) {
        rmgui_window_frame_part_t got =
            rmgui_window_frame_part_at(w, probes[i].x, probes[i].y);
        EXPECT(got == probes[i].part, "part_at probe %zu at %d,%d is %d, want %d", i,
               probes[i].x, probes[i].y, (int)got, (int)probes[i].part);
    }
    EXPECT(rmgui_window_frame_part_at(NULL, mid_x(w->title), mid_y(w->title)) ==
               RMGUI_WINDOW_FRAME_PART_NONE,
           "part_at NULL window");
}

/*
 * The drag moves the frame by the pointer's travel, resizes only the
 * grabbed edges, stops at the minimum size and at the bounds, and ends on
 * RELEASE or LEAVE.
 */
static void check_window_frame_drag(void)
{
    rmgui_style_resolved_t rs;
    drag_fixture_t f;
    rmgui_window_frame_window_t *w = &f.win;
    rmgui_rect_t frame = {20, 20, 200, 120};
    rmgui_input_result_t r;
    rmgui_input_t in;

    resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs);
    memset(&f, 0, sizeof f);
    EXPECT(rmgui_window_frame_arrange(&rs, frame, 40, OLD_FRAME_FLAGS, 0, &f.win) == 0,
           "drag fixture arranges");
    f.min = rmgui_window_frame_measure(&rs, 40, (rmgui_size_t){40, 20}, OLD_FRAME_FLAGS);
    f.bounds = (rmgui_rect_t){0, 0, 400, 300};
    EXPECT(f.min.w > 0 && f.min.w < frame.w && f.min.h > 0 && f.min.h < frame.h,
           "drag fixture minimum %dx%d", f.min.w, f.min.h);
    check_window_frame_parts(w);

    r = drag_by(&f, w->title, 30, 15);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_CHANGE && r.value == RMGUI_WINDOW_FRAME_PART_MOVE &&
               r.consumed && r.captured && rect_eq(f.out, 50, 35, 200, 120),
           "move by (30, 15): kind %d value %d frame %d,%d %dx%d", (int)r.kind, (int)r.value,
           f.out.x, f.out.y, f.out.w, f.out.h);
    r = drag_event(&f, RMGUI_INPUT_KIND_POINTER_MOVE, 5000, 5000);
    EXPECT(rect_eq(f.out, 200, 180, 200, 120), "move past bounds right/bottom: %d,%d",
           f.out.x, f.out.y);
    r = drag_event(&f, RMGUI_INPUT_KIND_POINTER_MOVE, -5000, -5000);
    EXPECT(rect_eq(f.out, 0, 0, 200, 120), "move past bounds left/top: %d,%d", f.out.x,
           f.out.y);
    r = drag_event(&f, RMGUI_INPUT_KIND_POINTER_RELEASE, mid_x(w->title), mid_y(w->title));
    EXPECT(r.kind == RMGUI_INPUT_RESULT_NONE && r.consumed && !r.captured &&
               rect_eq(f.out, 20, 20, 200, 120),
           "release at the grab point: kind %d captured %d", (int)r.kind, r.captured);
    r = drag_event(&f, RMGUI_INPUT_KIND_POINTER_MOVE, 300, 200);
    EXPECT(!r.consumed && r.kind == RMGUI_INPUT_RESULT_NONE, "MOVE after RELEASE consumed");

    r = drag_by(&f, w->resize_rb, -1000, -1000);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_CHANGE && r.value == RMGUI_WINDOW_FRAME_PART_RESIZE_RB &&
               rect_eq(f.out, 20, 20, f.min.w, f.min.h),
           "resize RB to nothing: frame %d,%d %dx%d, min %dx%d", f.out.x, f.out.y, f.out.w,
           f.out.h, f.min.w, f.min.h);
    drag_end(&f);
    r = drag_event(&f, RMGUI_INPUT_KIND_POINTER_MOVE, 300, 200);
    EXPECT(!r.consumed, "MOVE after LEAVE consumed");

    r = drag_by(&f, w->resize_lt, 10, 5);
    EXPECT(r.value == RMGUI_WINDOW_FRAME_PART_RESIZE_LT && rect_eq(f.out, 30, 25, 190, 115),
           "resize LT by (10, 5): frame %d,%d %dx%d", f.out.x, f.out.y, f.out.w, f.out.h);
    r = drag_event(&f, RMGUI_INPUT_KIND_POINTER_MOVE, -5000, -5000);
    EXPECT(rect_eq(f.out, 0, 0, 220, 140), "resize LT past bounds: frame %d,%d %dx%d",
           f.out.x, f.out.y, f.out.w, f.out.h);
    drag_end(&f);

    r = drag_by(&f, w->resize_r, 1000, 0);
    EXPECT(r.value == RMGUI_WINDOW_FRAME_PART_RESIZE_R && rect_eq(f.out, 20, 20, 380, 120),
           "resize R past bounds: frame %d,%d %dx%d", f.out.x, f.out.y, f.out.w, f.out.h);
    drag_end(&f);

    /* An edge already outside the bounds does not jump back to them. */
    f.bounds = (rmgui_rect_t){0, 0, 100, 100};
    r = drag_by(&f, w->resize_r, -5, 0);
    EXPECT(rect_eq(f.out, 20, 20, 195, 120), "resize R from outside bounds: frame %d,%d %dx%d",
           f.out.x, f.out.y, f.out.w, f.out.h);
    drag_end(&f);
    f.bounds = (rmgui_rect_t){0, 0, 400, 300};

    f.out = (rmgui_rect_t){1, 2, 3, 4};
    r = drag_event(&f, RMGUI_INPUT_KIND_POINTER_PRESS, mid_x(w->content), mid_y(w->content));
    EXPECT(!r.consumed && !r.captured && f.drag.part == RMGUI_WINDOW_FRAME_PART_NONE,
           "press on the content started a drag");
    r = drag_event(&f, RMGUI_INPUT_KIND_POINTER_MOVE, 300, 200);
    EXPECT(!r.consumed && rect_eq(f.out, 1, 2, 3, 4), "idle MOVE consumed or wrote the frame");

    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, mid_x(w->title), mid_y(w->title));
    r = rmgui_window_frame_drag(NULL, w, f.min, f.bounds, NULL, &in, &f.out);
    EXPECT(!r.consumed && r.kind == RMGUI_INPUT_RESULT_NONE, "NULL drag state accepted");
    r = rmgui_window_frame_drag(&f.drag, NULL, f.min, f.bounds, NULL, &in, &f.out);
    EXPECT(!r.consumed, "NULL window accepted");
    r = rmgui_window_frame_drag(&f.drag, w, f.min, f.bounds, NULL, NULL, &f.out);
    EXPECT(!r.consumed, "NULL event accepted");
    r = rmgui_window_frame_drag(&f.drag, w, f.min, f.bounds, NULL, &in, NULL);
    EXPECT(!r.consumed, "NULL out_frame accepted");
    r = rmgui_window_frame_drag(&f.drag, w, f.min, (rmgui_rect_t){0, 0, 0, 300},
                               NULL, &in, &f.out);
    EXPECT(!r.consumed, "empty bounds accepted");
    r = rmgui_window_frame_drag(&f.drag, w, f.min, (rmgui_rect_t){0, 0, 400, -1},
                               NULL, &in, &f.out);
    EXPECT(!r.consumed && f.drag.part == RMGUI_WINDOW_FRAME_PART_NONE,
           "negative bounds accepted");
}

static int rect_same(rmgui_rect_t a, rmgui_rect_t b)
{
    return rect_eq(a, b.x, b.y, b.w, b.h);
}

/* 1 when every row of `r` holds one colour: the pixel at the row's left end. */
static int rows_uniform(const rmgui_fb_t *fb, rmgui_rect_t r)
{
    for (int y = r.y; y < r.y + r.h; ++y) {
        const uint8_t *first = &fb->pixels[((size_t)y * fb->width + r.x) * 4u];
        for (int x = r.x; x < r.x + r.w; ++x)
            if (memcmp(&fb->pixels[((size_t)y * fb->width + x) * 4u], first, 4) != 0)
                return 0;
    }
    return 1;
}

/* Wider than the title bar of the control-mask fixture. */
static const char LONG_TITLE[] = "A window title wider than its bar";

/* A control or band that does not exist is an empty rectangle. */
static int rect_absent(rmgui_rect_t r)
{
    return r.w <= 0 || r.h <= 0;
}

/*
 * rmgui_window_frame_arrange with a control mask: an absent control is empty,
 * never hit and never painted; the minimize control takes an absent close
 * control's place; the title label reaches the outermost remaining control,
 * or the title bar's right edge with none, and carries title ink there; a
 * short title stays centred; every refusal leaves the window unchanged.
 */
static void check_window_frame_control_masks(rmgui_fb_t *fb, uint8_t *before)
{
    const rmgui_rect_t frame = {0, 0, 152, 60};
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t full, w, refused;
    rmgui_window_frame_t state;
    rmgui_input_t in;
    rmgui_input_result_t r;
    rmgui_rect_t freed;
    int title_w;

    resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs);
    title_w = rmgui_font_measure(&g_font, LONG_TITLE, sizeof LONG_TITLE - 1u, rs.font_px);
    EXPECT(rmgui_window_frame_arrange(&rs, frame, title_w, OLD_FRAME_FLAGS, 0, &full) == 0 &&
               full.title_label.x + full.title_label.w == full.minimize_button.x &&
               full.minimize_button.x < full.close_button.x &&
               rect_absent(full.maximize_button),
           "control-mask fixture: the long title is not cut at the minimize control");

    EXPECT(rmgui_window_frame_arrange(&rs, frame, title_w,
                                      RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_RESIZABLE,
                                      0, &w) == 0 &&
               rect_absent(w.minimize_button) && rect_absent(w.minimize_face) &&
               rect_same(w.close_button, full.close_button) &&
               w.title_label.x == full.title.x &&
               w.title_label.x + w.title_label.w == full.close_button.x,
           "minimize absent: label %d+%d, close at %d", w.title_label.x, w.title_label.w,
           w.close_button.x);

    EXPECT(rmgui_window_frame_arrange(&rs, frame, title_w,
                                      RMGUI_WINDOW_FRAME_MINIMIZE | RMGUI_WINDOW_FRAME_RESIZABLE,
                                      0, &w) == 0 &&
               rect_absent(w.close_button) && rect_absent(w.close_face) &&
               rect_same(w.minimize_button, full.close_button) &&
               rect_same(w.minimize_face, full.close_face) &&
               w.title_label.x + w.title_label.w == full.close_button.x,
           "close absent: minimize at %d, label %d+%d", w.minimize_button.x,
           w.title_label.x, w.title_label.w);

    EXPECT(rmgui_window_frame_arrange(&rs, frame, title_w, RMGUI_WINDOW_FRAME_RESIZABLE, 0,
                                      &w) == 0 &&
               rect_absent(w.close_button) && rect_absent(w.minimize_button) &&
               rect_absent(w.control_group) &&
               rect_eq(w.title_label, full.title.x, full.title_label.y, full.title.w,
                       full.title_label.h),
           "both absent: label %d,%d %dx%d, title bar %d+%d", w.title_label.x,
           w.title_label.y, w.title_label.w, w.title_label.h, full.title.x, full.title.w);

    EXPECT(rmgui_window_frame_part_at(&w, mid_x(full.close_button),
                                      mid_y(full.close_button)) == RMGUI_WINDOW_FRAME_PART_MOVE &&
               rmgui_window_frame_part_at(&w, mid_x(full.minimize_button),
                                          mid_y(full.minimize_button)) ==
                   RMGUI_WINDOW_FRAME_PART_MOVE,
           "an absent control's place is not the drag handle");
    memset(&state, 0, sizeof state);
    in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, mid_x(full.close_button),
                 mid_y(full.close_button));
    (void)rmgui_window_frame_input(&state, &w, &in);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    r = rmgui_window_frame_input(&state, &w, &in);
    EXPECT(r.kind != RMGUI_INPUT_RESULT_ACTION && state.hover == RMGUI_WINDOW_FRAME_CONTROL_NONE,
           "a click on an absent close control acted (kind %d value %d)", (int)r.kind, (int)r.value);

    /* The freed span, title bar rows only: gradient rows without a title,
     * title ink with one. */
    freed = (rmgui_rect_t){full.minimize_button.x, full.title.y,
                           full.close_button.x + full.close_button.w - full.minimize_button.x,
                           full.title.h};
    blank(fb);
    rmgui_window_frame_paint(fb, &g_font, &rs, &w, frame, NULL, NULL);
    EXPECT(rows_uniform(fb, freed) &&
               memcmp(&fb->pixels[0], &fb->pixels[(size_t)(frame.w / 2) * 4u], 4) == 0,
           "an absent control was painted");
    snapshot(fb, before);
    rmgui_window_frame_paint(fb, &g_font, &rs, &w, frame, LONG_TITLE, NULL);
    EXPECT(!rows_uniform(fb, freed) && differs(fb, before),
           "the title does not reach into the freed width");

    EXPECT(rmgui_window_frame_arrange(&rs, frame, 10, RMGUI_WINDOW_FRAME_MINIMIZE |
                                      RMGUI_WINDOW_FRAME_RESIZABLE, 0, &w) == 0 &&
               rect_eq(w.title_label, frame.x + (frame.w - 10) / 2, full.title_label.y, 10,
                       full.title_label.h),
           "a short title is not centred on the frame: %d,%d %dx%d", w.title_label.x,
           w.title_label.y, w.title_label.w, w.title_label.h);

    /* Every refusal leaves the destination untouched. */
    memset(&refused, 0x5a, sizeof refused);
    w = refused;
    EXPECT(rmgui_window_frame_arrange(NULL, frame, title_w, OLD_FRAME_FLAGS, 0, &w) == -1 &&
               rmgui_window_frame_arrange(&rs, frame, title_w, OLD_FRAME_FLAGS, 0, NULL) == -1 &&
               rmgui_window_frame_arrange(&rs, frame, -1, OLD_FRAME_FLAGS, 0, &w) == -1 &&
               rmgui_window_frame_arrange(&rs, frame, title_w,
                                          OLD_FRAME_FLAGS | 0x10u, 0, &w) == -1 &&
               rmgui_window_frame_arrange(&rs, frame, title_w, OLD_FRAME_FLAGS, 2, &w) == -1 &&
               rmgui_window_frame_arrange(&rs, frame, title_w, OLD_FRAME_FLAGS, 1, &w) == -1 &&
               rmgui_window_frame_arrange(&rs, frame, title_w,
                                          RMGUI_WINDOW_FRAME_CLOSE |
                                              RMGUI_WINDOW_FRAME_MAXIMIZABLE, 1, &w) == -1 &&
               memcmp(&w, &refused, sizeof w) == 0,
           "a refused arrange returned 0 or changed the window");

    /* Control 3 is MAXIMIZE now: valid, but absent from a window without the
     * capability; control 5 is past RESTORE and invalid. */
    memset(&state, 0, sizeof state);
    r = rmgui_window_frame_activate(&state, &full, RMGUI_WINDOW_FRAME_CONTROL_CLOSE);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_ACTION && r.value == RMGUI_WINDOW_FRAME_CONTROL_CLOSE,
           "activating a present close control did not act (kind %d value %d)", (int)r.kind,
           (int)r.value);
    r = rmgui_window_frame_activate(&state, &full, RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_NONE,
           "activating a maximize control the window lacks acted (kind %d)", (int)r.kind);
    r = rmgui_window_frame_activate(&state, &full, (rmgui_window_frame_control_t)5);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_NONE,
           "activating the invalid control 5 acted (kind %d)", (int)r.kind);
    r = rmgui_window_frame_activate(NULL, &full, RMGUI_WINDOW_FRAME_CONTROL_CLOSE);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_NONE, "activating through a NULL state acted");
}

/* A button acts on SPACE and ENTER it is given without ever having had
 * FOCUS_IN: the host decides focus, the element acts on every key. */
static void check_keys_without_focus_in(void)
{
    rmgui_button_t button;
    rmgui_input_t in;
    rmgui_input_result_t r;

    memset(&button, 0, sizeof button);
    in = key(RMGUI_INPUT_KEY_SPACE);
    r = rmgui_button_input(&button, WIDGET, &in);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_ACTIVATE && r.consumed,
           "SPACE without FOCUS_IN: kind %d consumed %d", (int)r.kind, r.consumed);
    in = key(RMGUI_INPUT_KEY_ENTER);
    r = rmgui_button_input(&button, WIDGET, &in);
    EXPECT(r.kind == RMGUI_INPUT_RESULT_ACTIVATE && r.consumed,
           "ENTER without FOCUS_IN: kind %d consumed %d", (int)r.kind, r.consumed);
    EXPECT((button.states & RMGUI_STYLE_STATE_FOCUSED) == 0,
           "keys set FOCUSED on a button never focused");
}

/*
 * A DISABLED element refuses a primary press inside without capturing it.
 * Focus, movement, release, keys and wheel still produce no action; no
 * selectable value changes across the same event script for every control.
 */
static void check_disabled_refusal(void)
{
    const int x = WIDGET.x + WIDGET.w / 2;
    const int y = WIDGET.y + 6;
    rmgui_input_t script[12];
    size_t n = 0;
    size_t i;
    rmgui_style_resolved_t slider_rs;
    rmgui_style_resolved_t menu_rs;
    rmgui_button_t button = {RMGUI_STYLE_STATE_DISABLED, 0};
    rmgui_slider_t slider;
    rmgui_choice_t choice;
    rmgui_list_row_t list;
    rmgui_dropdown_t dd;
    rmgui_tab_t tab;
    rmgui_context_menu_t menu;
    const rmgui_context_menu_item_t menu_items[] = {
        {"Cut", RMGUI_CONTEXT_MENU_ACTION_CUT, 0, 0},
        {"Copy", RMGUI_CONTEXT_MENU_ACTION_COPY, 0, 0},
        {"Paste", RMGUI_CONTEXT_MENU_ACTION_PASTE, 0, 0},
        {"Select all", RMGUI_CONTEXT_MENU_ACTION_SELECT_ALL, 0, 1}
    };
    const rmgui_tab_item_t items[2] = {{1, 101, 0}, {2, 102, 0}};
    const rmgui_rect_t halves[2] = {{WIDGET.x, WIDGET.y, WIDGET.w / 2, 12},
                                    {WIDGET.x + WIDGET.w / 2, WIDGET.y,
                                     WIDGET.w / 2, 12}};
    const rmgui_rect_t row = {WIDGET.x, WIDGET.y, WIDGET.w, 12};
    const rmgui_rect_t options[2] = {{WIDGET.x, WIDGET.y + 12, WIDGET.w, 12},
                                     {WIDGET.x, WIDGET.y + 24, WIDGET.w, 12}};
    const rmgui_input_key_t keys[] = {
        RMGUI_INPUT_KEY_SPACE, RMGUI_INPUT_KEY_ENTER, RMGUI_INPUT_KEY_RIGHT,
        RMGUI_INPUT_KEY_DOWN,  RMGUI_INPUT_KEY_END,   RMGUI_INPUT_KEY_HOME};

    script[n++] = event(RMGUI_INPUT_KIND_FOCUS_IN);
    script[n++] = pointer(RMGUI_INPUT_KIND_POINTER_MOVE, x, y);
    script[n++] = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, x, y);
    script[n++] = pointer(RMGUI_INPUT_KIND_POINTER_RELEASE, x, y);
    for (i = 0; i < sizeof keys / sizeof keys[0]; ++i)
        script[n++] = key(keys[i]);
    script[n] = event(RMGUI_INPUT_KIND_WHEEL);
    script[n].u.wheel.x = x;
    script[n].u.wheel.y = y;
    script[n++].u.wheel.notches_y = 1;

    resolve(RMGUI_STYLE_CLASS_SLIDER, RMGUI_STYLE_STATE_DISABLED, &slider_rs);
    resolve(RMGUI_STYLE_CLASS_CONTEXT_MENU, RMGUI_STYLE_STATE_DISABLED,
            &menu_rs);
    EXPECT(rmgui_slider_init(&slider, 0, 10, 5) == 0 &&
               rmgui_choice_init(&choice, RMGUI_CHOICE_KIND_RADIO, 2,
                                  (uint8_t[2]){1, 0}, 2) == 0 &&
               rmgui_list_row_init(&list, 2, 0) == 0 &&
               rmgui_dropdown_init(&dd, 2, 2, 0) == 0 &&
               rmgui_tab_init(&tab, items, 2, (uint64_t[2]){0},
                          (uint8_t[2]){0}, 2, 0) == 0 &&
               rmgui_context_menu_init(&menu, menu_items, RMGUI_CONTEXT_MENU_ACTION_COUNT) == 0,
           "disabled fixtures init");
    slider.states = RMGUI_STYLE_STATE_DISABLED;
    choice.states = RMGUI_STYLE_STATE_DISABLED;
    list.states = RMGUI_STYLE_STATE_DISABLED;
    dd.states = RMGUI_STYLE_STATE_DISABLED;
    tab.states = RMGUI_STYLE_STATE_DISABLED;
    menu.states = RMGUI_STYLE_STATE_DISABLED;

    for (i = 0; i < n; ++i) {
        const rmgui_input_t *in = &script[i];
        struct {
            const char *name;
            rmgui_input_result_t r;
        } got[] = {
            {"button", rmgui_button_input(&button, WIDGET, in)},
            {"slider", rmgui_slider_input(&slider, &slider_rs, WIDGET, in)},
            {"choice", rmgui_choice_input(&choice, halves, in)},
            {"list row", rmgui_list_row_input(&list, halves, in)},
            {"dropdown", rmgui_dropdown_input(&dd, row, options, in)},
            {"tab", rmgui_tab_input(&tab, halves, in)},
            {"context menu",
             rmgui_context_menu_input(&menu, &menu_rs, WIDGET, in)},
        };
        size_t e;

        for (e = 0; e < sizeof got / sizeof got[0]; ++e) {
            if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS)
                EXPECT(got[e].r.kind == RMGUI_INPUT_RESULT_REFUSED &&
                           got[e].r.consumed && !got[e].r.captured,
                       "DISABLED %s press: kind %d consumed %u captured %u",
                       got[e].name, (int)got[e].r.kind,
                       (unsigned)got[e].r.consumed, (unsigned)got[e].r.captured);
            else
                EXPECT(got[e].r.kind == RMGUI_INPUT_RESULT_NONE,
                       "DISABLED %s reported result %d for event %zu",
                       got[e].name, (int)got[e].r.kind, i);
        }
    }
    EXPECT(slider.value == 5, "DISABLED slider value moved to %d",
           (int)slider.value);
    EXPECT(choice.selected[0] == 1u, "DISABLED choice selection moved to %u",
           (unsigned)choice.selected[0]);
    EXPECT(list.selected == 0, "DISABLED list selection moved to %zu",
           list.selected);
    EXPECT(dd.selected == 0 && dd.open == 0,
           "DISABLED dropdown selected %zu open %u", dd.selected, dd.open);
    EXPECT(tab.selected == 0, "DISABLED tab selection moved to %zu",
           tab.selected);
}

/* xorshift32: the blend checks' deterministic noise. */
static uint32_t noise_next(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static void fill_noise(rmgui_fb_t *fb, uint32_t *state)
{
    size_t bytes = (size_t)fb->width * (size_t)fb->height *
                   RMGUI_FB_BYTES_PER_PIXEL;
    for (size_t i = 0; i < bytes; ++i)
        fb->pixels[i] = (uint8_t)(noise_next(state) >> 24);
}

/* The straight-over rule of draw.h on one pixel, one channel at a time:
 * round(n / 255) is (n + 127) / 255 because 255 is odd. */
static void reference_over(uint8_t *px, rmgui_color_t c)
{
    unsigned inverse = 255u - c.a;
    px[0] = (uint8_t)((c.a * c.r + inverse * px[0] + 127u) / 255u);
    px[1] = (uint8_t)((c.a * c.g + inverse * px[1] + 127u) / 255u);
    px[2] = (uint8_t)((c.a * c.b + inverse * px[2] + 127u) / 255u);
    px[3] = (uint8_t)(c.a + (inverse * px[3] + 127u) / 255u);
}

static const uint8_t *dropdown_pixel(const rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + ((size_t)y * fb->width + x) * RMGUI_FB_BYTES_PER_PIXEL;
}

static void check_dropdown_chevron(rmgui_fb_t *fb, uint8_t *before)
{
    const struct { int scale; rmgui_style_states_t states; } cases[] = {
        {100, RMGUI_STYLE_STATE_NORMAL},
        {125, RMGUI_STYLE_STATE_HOVER},
        {150, RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED},
        {150, RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED | RMGUI_STYLE_STATE_DISABLED}
    };
    const rmgui_color_t clear = {0};
    rmgui_style_snapshot_t theme = *rmgui_style_builtin();
    theme.colors.focus = (rmgui_color_t){210, 117, 56, 139};
    theme.colors.border_strong = (rmgui_color_t){102, 150, 231, 182};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        rmgui_style_resolved_t rs;
        const int scale = cases[i].scale;
        const rmgui_style_states_t states = cases[i].states;
        if (rmgui_style_resolve(&theme, RMGUI_STYLE_CLASS_DROPDOWN, states,
                                14, scale, &rs) != 0) {
            EXPECT(0, "dropdown resolve at %d%%, state %u", scale, (unsigned)states);
            continue;
        }
        rmgui_rect_t slot = rmgui_paint_content_box(WIDGET,
            rmgui_paint_face_inset(RMGUI_STYLE_CLASS_DROPDOWN, &rs));
        slot.x += slot.w - rs.chevron_width;
        slot.w = rs.chevron_width;
        const rmgui_color_t ink = states & RMGUI_STYLE_STATE_DISABLED
            ? theme.colors.border_strong : theme.colors.focus;
        rs.background.a = rs.border.a = 0;
        rmgui_fb_clear(fb, clear);
        rmgui_dropdown_paint(fb, NULL, &rs, WIDGET, WIDGET, NULL);

        int left = fb->width, right = -1, top = fb->height, bottom = -1;
        int partial = 0, wrong_ink = 0, asymmetric = 0, outside = 0, peak = 0;
        for (int y = 0; y < fb->height; ++y)
            for (int x = 0; x < fb->width; ++x) {
                const uint8_t *p = dropdown_pixel(fb, x, y);
                if (p[3] == 0)
                    continue;
                if (p[3] > peak) peak = p[3];
                if (x < slot.x || x >= slot.x + slot.w ||
                    y < slot.y || y >= slot.y + slot.h) {
                    ++outside;
                    continue;
                }
                int mirror = slot.x + slot.w - 1 - (x - slot.x);
                asymmetric += p[3] != dropdown_pixel(fb, mirror, y)[3];
                if (x < left) left = x;
                if (x > right) right = x;
                if (y < top) top = y;
                if (y > bottom) bottom = y;
                partial += p[3] < ink.a;
                uint8_t expected[4] = {0};
                reference_over(expected, (rmgui_color_t){ink.r, ink.g, ink.b, p[3]});
                wrong_ink += p[3] > ink.a || memcmp(p, expected, sizeof expected) != 0;
            }
        EXPECT(!outside && !asymmetric,
               "dropdown slot fit and symmetry at %d%%: %d outside, %d asymmetric",
               scale, outside, asymmetric);
        EXPECT(partial && !wrong_ink,
               "dropdown single-layer AA ink at %d%%, state %u: %d partial, %d wrong, peak %d",
               scale, (unsigned)states, partial, wrong_ink, peak);
        int width = right - left + 1;
        int joint = slot.x + slot.w / 2;
        EXPECT(left + right + 1 == 2 * slot.x + slot.w &&
               top + bottom + 1 == 2 * slot.y + slot.h &&
               2 * width >= slot.w && 2 * width <= slot.w + 3 &&
               top < bottom && !dropdown_pixel(fb, joint, top)[3] &&
               dropdown_pixel(fb, joint, bottom)[3],
               "dropdown measured downward chevron at %d%%: ink [%d,%d] to [%d,%d], slot %d,%d %dx%d",
               scale, left, top, right, bottom, slot.x, slot.y, slot.w, slot.h);
        snapshot(fb, before);

        rmgui_rect_t clip = {joint, slot.y + slot.h / 2 - 1, slot.x + slot.w - joint, 2};
        rmgui_fb_clear(fb, clear);
        rmgui_dropdown_paint(fb, NULL, &rs, WIDGET, clip, NULL);
        int wrong_clip = 0;
        for (int y = 0; y < fb->height; ++y)
            for (int x = 0; x < fb->width; ++x) {
                int inside = x >= clip.x && x < clip.x + clip.w &&
                             y >= clip.y && y < clip.y + clip.h;
                const uint8_t *expected = inside
                    ? before + ((size_t)y * fb->width + x) * RMGUI_FB_BYTES_PER_PIXEL
                    : (const uint8_t[4]){0};
                wrong_clip += memcmp(dropdown_pixel(fb, x, y), expected, 4) != 0;
            }
        EXPECT(!wrong_clip, "dropdown caller clip at %d%%", scale);

        uint8_t replay[(size_t)FB_W * FB_H * RMGUI_FB_BYTES_PER_PIXEL] = {0};
        rmgui_fb_t recorded = {FB_W, FB_H, replay};
        rmgui_draw_command_t commands[8];
        union { rmgui_draw_point_t align; uint8_t bytes[128]; } payload;
        rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 8,
            .payload = payload.bytes, .payload_capacity = sizeof payload.bytes};
        rmgui_target_t target = rmgui_target_record(&stream, FB_W, FB_H);
        rmgui_dropdown_paint_to(&target, NULL, &rs, WIDGET, clip, NULL);
        EXPECT(rmgui_target_submit(&stream, &recorded, NULL, 0) == RMGUI_TARGET_OK &&
               !differs(fb, replay), "dropdown recorded clip parity at %d%%", scale);
    }
}

static void paint_row(rmgui_fb_t *fb, const rmgui_skin_binding_t *skins,
                      rmgui_style_states_t states, int menu)
{
    rmgui_style_resolved_t rs;
    rmgui_target_t target = rmgui_target_cpu(fb);
    blank(fb);
    if (rmgui_style_resolve_with_skins(rmgui_style_builtin(), skins,
            RMGUI_STYLE_CLASS_LIST_ROW, states, 14, 100, &rs) != 0) {
        EXPECT(0, "LIST_ROW resolve with states %u", (unsigned)states);
        return;
    }
    if (menu)
        rmgui_list_row_paint_menu_to(&target, NULL, &rs, WIDGET, WIDGET, NULL);
    else
        rmgui_list_row_paint_to(&target, NULL, &rs, WIDGET, WIDGET, NULL);
}

/* As in Aqua, a Lion menu item under the pointer or keyboard takes the
 * selection highlight, while an in-window list row shows no hover face and a
 * disabled item none at all. Skins without the part paint menu rows as rows. */
static void check_menu_item_hover(rmgui_fb_t *fb, uint8_t *before)
{
    static uint8_t highlight[FB_W * FB_H * RMGUI_FB_BYTES_PER_PIXEL];
    static const rmgui_style_states_t lit[] = {
        RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_SELECTED,
        RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_HOVER};
    rmgui_skin_builtin_t *lion = rmgui_skin_builtin_create("lion", rmgui_style_builtin(), NULL, 0);
    rmgui_skin_builtin_t *experience =
        rmgui_skin_builtin_create("experience", rmgui_style_builtin(), NULL, 0);
    if (lion != NULL && experience != NULL) {
        const rmgui_skin_binding_t *aqua = rmgui_skin_builtin_binding(lion);
        const rmgui_skin_binding_t *xp = rmgui_skin_builtin_binding(experience);
        paint_row(fb, aqua, RMGUI_STYLE_STATE_SELECTED, 0);
        snapshot(fb, highlight);
        paint_row(fb, aqua, RMGUI_STYLE_STATE_NORMAL, 0);
        snapshot(fb, before);
        EXPECT(memcmp(before, highlight, sizeof highlight) != 0,
               "Lion selected row differs from the plain row");
        paint_row(fb, aqua, RMGUI_STYLE_STATE_HOVER, 0);
        EXPECT(!differs(fb, before), "Lion list row hover keeps the plain face");
        paint_row(fb, aqua, RMGUI_STYLE_STATE_NORMAL, 1);
        EXPECT(!differs(fb, before), "Lion idle menu item keeps the plain face");
        for (size_t i = 0; i < sizeof lit / sizeof lit[0]; ++i) {
            paint_row(fb, aqua, lit[i], 1);
            EXPECT(!differs(fb, highlight),
                   "Lion menu item states %u take the selection highlight", (unsigned)lit[i]);
        }
        paint_row(fb, aqua, RMGUI_STYLE_STATE_DISABLED, 0);
        snapshot(fb, before);
        paint_row(fb, aqua, RMGUI_STYLE_STATE_DISABLED | RMGUI_STYLE_STATE_HOVER, 1);
        EXPECT(!differs(fb, before), "disabled Lion menu item shows no highlight");
        paint_row(fb, xp, RMGUI_STYLE_STATE_HOVER, 0);
        snapshot(fb, before);
        paint_row(fb, xp, RMGUI_STYLE_STATE_HOVER, 1);
        EXPECT(!differs(fb, before), "Experience menu item falls back to its list row face");
    } else {
        EXPECT(0, "built-in Lion and Experience skins");
    }
    rmgui_skin_builtin_destroy(experience);
    rmgui_skin_builtin_destroy(lion);
}

/* A host painting a text field's face itself names its skin target and gets
 * the face rmgui_field_paint draws, not the panel art rmgui_paint_box draws
 * for the same record. */
static void check_lion_field_face(rmgui_fb_t *fb, uint8_t *before)
{
    rmgui_skin_builtin_t *lion = rmgui_skin_builtin_create("lion", rmgui_style_builtin(), NULL, 0);
    rmgui_style_resolved_t rs;
    if (lion == NULL || rmgui_style_resolve_with_skins(rmgui_style_builtin(),
            rmgui_skin_builtin_binding(lion), RMGUI_STYLE_CLASS_TEXT_FIELD,
            RMGUI_STYLE_STATE_FOCUSED, 14, 100, &rs) != 0) {
        EXPECT(0, "Lion text field resolve");
        rmgui_skin_builtin_destroy(lion);
        return;
    }
    blank(fb);
    rmgui_field_paint(fb, &g_font, &rs, WIDGET, WIDGET, NULL, NULL, RMGUI_FIELD_CARET_HIDDEN);
    snapshot(fb, before);
    blank(fb);
    rmgui_paint_skin_box(fb, WIDGET, WIDGET, RMGUI_SKIN_TARGET_TEXT_FIELD, &rs);
    EXPECT(!differs(fb, before), "the TEXT_FIELD skin box differs from the field's face");
    blank(fb);
    rmgui_paint_box_clipped(fb, WIDGET, WIDGET, &rs);
    EXPECT(differs(fb, before), "Lion's panel box paints the field's face");
    rmgui_skin_builtin_destroy(lion);
}

static void check_lion_dropdown_well(rmgui_fb_t *fb, uint8_t *before)
{
    const rmgui_style_snapshot_t *theme = rmgui_style_builtin();
    const struct { int tier, scale, width; } cases[] = {
        {100, 100, 124}, {100, 125, 124}, {125, 125, 124},
        {100, 136, 124}, {125, 125, 19},
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        int scale = cases[i].scale;
        rmgui_rect_t row = {15, 10, cases[i].width, 38};
        rmgui_skin_builtin_t *lion = rmgui_skin_builtin_create_scaled(
            "lion", theme, cases[i].tier, NULL, 0);
        rmgui_style_resolved_t rs;
        if (!lion || rmgui_style_resolve_with_skins(theme, rmgui_skin_builtin_binding(lion),
                RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_STATE_NORMAL, 14, scale, &rs) != 0) {
            EXPECT(0, "Lion dropdown resolve at %d%%", scale);
            rmgui_skin_builtin_destroy(lion);
            continue;
        }
        rmgui_color_t chevron = rs.chevron;
        rs.chevron.a = 0;
        blank(fb);
        rmgui_dropdown_paint(fb, NULL, &rs, row, row, NULL);
        snapshot(fb, before);
        int end = row.x + row.w, seam = row.x;
        /* Find the blue well on the rendered face, independently of layout. */
        for (; seam < end; ++seam) {
            const uint8_t *p = dropdown_pixel(fb, seam, row.y + row.h / 2);
            if (p[2] - p[0] > 60)
                break;
        }
        rs.chevron = chevron;
        blank(fb);
        rmgui_dropdown_paint(fb, NULL, &rs, row, row, NULL);
        int left = end, right = -1;
        for (int y = row.y; y < row.y + row.h; ++y)
            for (int x = row.x; x < end; ++x) {
                const uint8_t *p = dropdown_pixel(fb, x, y);
                if (memcmp(p, before + (p - fb->pixels), RMGUI_FB_BYTES_PER_PIXEL) == 0)
                    continue;
                if (x < left) left = x;
                if (x > right) right = x;
            }
        EXPECT(seam > row.x && seam < end && left >= seam && right < end &&
               left <= right && left + right + 1 == seam + end,
               "Lion dropdown %d%% width %d: chevron [%d,%d], authored cap [%d,%d)",
               scale, row.w, left, right, seam, end);

        if (i == 1 && seam > row.x && seam < end) {
            rmgui_draw_command_t commands[16];
            rmgui_draw_resource_t resources[1];
            union { rmgui_draw_point_t align; uint8_t bytes[256]; } payload;
            rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 16,
                .resources = resources, .resource_capacity = 1,
                .payload = payload.bytes, .payload_capacity = sizeof payload.bytes};
            rmgui_target_t record = rmgui_target_record(&stream, fb->width, fb->height);
            rmgui_rect_t clip = {seam + 2, row.y + 8, end - seam - 7, 18};
            rmgui_dropdown_paint_to(&record, NULL, &rs, row, clip, NULL);
            rmgui_fb_t replay;
            if (rmgui_fb_alloc(&replay, fb->width, fb->height) == 0) {
                blank(&replay);
                EXPECT(rmgui_target_submit(&stream, &replay, NULL, 0) == RMGUI_TARGET_OK,
                       "recorded Lion dropdown submits with its bound sheet");
                blank(fb);
                rmgui_dropdown_paint(fb, NULL, &rs, row, clip, NULL);
                EXPECT(!differs(fb, replay.pixels), "clipped Lion dropdown replay matches CPU");
                rmgui_fb_free(&replay);
            } else {
                EXPECT(0, "Lion dropdown replay framebuffer allocation");
            }

            const char *const labels[] = {"An overlong dropdown label must stay left of the blue well"};
            rs.chevron.a = 0;
            rs.chevron_width = 4;
            rs.padding_x = 1;
            int text_w = rmgui_font_measure(&g_font, labels[0], strlen(labels[0]), rs.font_px);
            EXPECT(rmgui_dropdown_measure(&g_font, &rs, labels, 1).w ==
                   text_w + rs.padding_x + end - seam,
                   "Lion dropdown measures to the cap, not the smaller chevron width");
            blank(fb);
            rmgui_dropdown_paint(fb, &g_font, &rs, row, row, labels[0]);
            int body = 0, well = 0;
            for (int y = row.y; y < row.y + row.h; ++y)
                for (int x = row.x; x < end; ++x) {
                    const uint8_t *p = dropdown_pixel(fb, x, y);
                    if (memcmp(p, before + (p - fb->pixels), RMGUI_FB_BYTES_PER_PIXEL) != 0) {
                        if (x < seam) ++body;
                        else ++well;
                    }
                }
            EXPECT(body > 0 && well == 0, "Lion dropdown label cannot enter the authored cap");
        }
        rmgui_skin_builtin_destroy(lion);
    }
}

static double dropdown_luminance(const uint8_t *p)
{
    double sum = 0, weight[3] = {0.2126, 0.7152, 0.0722};
    for (int i = 0; i < 3; ++i) {
        double v = p[i] / 255.0;
        sum += weight[i] * (v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4));
    }
    return sum;
}

/* The closed chevron is ink on the skin's own well: every built-in scheme paired
 * with Lion keeps it at least 3:1 against that well, at the tiers and scales a
 * display uses, instead of inheriting the accent the well is tinted from. */
static void check_lion_dropdown_chevron_contrast(rmgui_fb_t *fb, uint8_t *before)
{
    const struct { int tier, scale; } cases[] = {{100, 100}, {100, 125}, {125, 125}, {150, 150}};
    for (int scheme = 0; scheme < RMGUI_STYLE_SCHEME_COUNT; ++scheme) {
        rmgui_style_snapshot_t theme = *rmgui_style_builtin();
        EXPECT(rmgui_style_scheme_apply(&theme, (rmgui_style_scheme_t)scheme) == 0,
               "apply scheme %d", scheme);
        for (size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
            rmgui_skin_builtin_t *lion = rmgui_skin_builtin_create_scaled(
                "lion", &theme, cases[i].tier, NULL, 0);
            rmgui_style_resolved_t rs;
            rmgui_rect_t row = {15, 10, 124, 38};
            if (!lion || rmgui_style_resolve_with_skins(&theme, rmgui_skin_builtin_binding(lion),
                    RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_STATE_NORMAL, 14,
                    cases[i].scale, &rs) != 0) {
                EXPECT(0, "Lion dropdown resolve for scheme %d at %d%%", scheme, cases[i].scale);
                rmgui_skin_builtin_destroy(lion);
                continue;
            }
            rmgui_color_t chevron = rs.chevron;
            rs.chevron.a = 0;
            blank(fb);
            rmgui_dropdown_paint(fb, NULL, &rs, row, row, NULL);
            snapshot(fb, before);
            rs.chevron = chevron;
            blank(fb);
            rmgui_dropdown_paint(fb, NULL, &rs, row, row, NULL);
            double best = 1;
            for (int y = row.y; y < row.y + row.h; ++y)
                for (int x = row.x; x < row.x + row.w; ++x) {
                    const uint8_t *after = dropdown_pixel(fb, x, y);
                    const uint8_t *under = before + (after - fb->pixels);
                    if (memcmp(after, under, RMGUI_FB_BYTES_PER_PIXEL) == 0)
                        continue;
                    double a = dropdown_luminance(after), b = dropdown_luminance(under);
                    double c = (a > b ? a + 0.05 : b + 0.05) / (a > b ? b + 0.05 : a + 0.05);
                    if (c > best) best = c;
                }
            EXPECT(best >= 3.0, "Lion dropdown chevron, scheme %s at %d%%: contrast %.2f < 3",
                   rmgui_style_scheme_name((rmgui_style_scheme_t)scheme), cases[i].scale, best);
            rmgui_skin_builtin_destroy(lion);
        }
    }
}

/* The Remix selected tab opens at the bottom: its side borders run straight to
 * the seam and the bottom row between them is clear, so whatever the strip's
 * shelf gap leaves beneath shows through; unselected tabs keep a closed edge.
 * Every built-in scheme, at the tiers a display uses. */
static void check_remix_selected_tab_seam(rmgui_fb_t *fb)
{
    const int scales[] = {100, 125, 150, 200};
    for (int scheme = 0; scheme < RMGUI_STYLE_SCHEME_COUNT; ++scheme) {
        rmgui_style_snapshot_t theme = *rmgui_style_builtin();
        EXPECT(rmgui_style_scheme_apply(&theme, (rmgui_style_scheme_t)scheme) == 0,
               "apply scheme %d", scheme);
        for (size_t i = 0; i < sizeof scales / sizeof scales[0]; ++i) {
            rmgui_skin_builtin_t *remix = rmgui_skin_builtin_create_scaled(
                "remix", &theme, scales[i], NULL, 0);
            rmgui_style_resolved_t closed, open;
            if (!remix ||
                rmgui_style_resolve_with_skins(&theme, rmgui_skin_builtin_binding(remix),
                    RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, 14, scales[i], &closed) != 0 ||
                rmgui_style_resolve_with_skins(&theme, rmgui_skin_builtin_binding(remix),
                    RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_SELECTED, 14, scales[i], &open) != 0) {
                EXPECT(0, "Remix tab resolve for scheme %d at %d%%", scheme, scales[i]);
                rmgui_skin_builtin_destroy(remix);
                continue;
            }
            rmgui_rect_t tab = {10, 2, 100, 28 * scales[i] / 100};
            int bottom = tab.y + tab.h - 1, middle = tab.x + tab.w / 2;
            const uint8_t *seam, *side;
            blank(fb);
            rmgui_tab_paint(fb, NULL, &open, tab, tab, NULL);
            seam = dropdown_pixel(fb, middle, bottom);
            side = dropdown_pixel(fb, tab.x, bottom);
            EXPECT(seam[0] == 0 && seam[1] == 0 && seam[2] == 0,
                   "Remix selected tab, scheme %d at %d%%: bottom row interior is painted",
                   scheme, scales[i]);
            EXPECT(side[0] || side[1] || side[2],
                   "Remix selected tab, scheme %d at %d%%: side border stops short of the seam",
                   scheme, scales[i]);
            blank(fb);
            rmgui_tab_paint(fb, NULL, &closed, tab, tab, NULL);
            seam = dropdown_pixel(fb, middle, bottom);
            EXPECT(seam[0] || seam[1] || seam[2],
                   "Remix unselected tab, scheme %d at %d%%: bottom edge is open",
                   scheme, scales[i]);
            rmgui_skin_builtin_destroy(remix);
        }
    }
}

/* The first row the label inks in `tab`: the first that differs from the
 * same tab painted without one. */
static int tab_label_top(rmgui_fb_t *fb, uint8_t *before,
                         const rmgui_style_resolved_t *rs, rmgui_rect_t tab)
{
    size_t row = (size_t)FB_W * RMGUI_FB_BYTES_PER_PIXEL;
    blank(fb);
    rmgui_tab_paint(fb, &g_font, rs, tab, tab, NULL);
    snapshot(fb, before);
    blank(fb);
    rmgui_tab_paint(fb, &g_font, rs, tab, tab, "Elements");
    for (int y = 0; y < FB_H; ++y)
        if (memcmp(fb->pixels + (size_t)y * row, before + (size_t)y * row, row) != 0)
            return y;
    return -1;
}

/* A tab taller than its label and padding keeps the label in its middle; at
 * the height the padding gives, the label starts at the padding. */
static void check_tab_label_centred(rmgui_fb_t *fb, uint8_t *before)
{
    rmgui_style_resolved_t rs;
    resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &rs);
    rs.padding_y = 4;
    int natural = rs.line_height + 2 * rs.padding_y;
    rmgui_rect_t tab = {4, 2, 120, natural};
    int top = tab_label_top(fb, before, &rs, tab);
    int ink = top - tab.y - rs.padding_y;
    EXPECT(top >= 0 && ink >= 0 && ink < rs.line_height,
           "tab label inks row %d of a %d-row tab", top, natural);
    for (tab.h = natural + 1; tab.h <= 60; ++tab.h) {
        int want = tab.y + (tab.h - rs.line_height) / 2 + ink;
        top = tab_label_top(fb, before, &rs, tab);
        EXPECT(top == want, "tab label in a %d-row tab starts at row %d, not %d",
               tab.h, top, want);
    }
}

static void check_dropdown_label(rmgui_fb_t *fb, uint8_t *before)
{
    rmgui_style_resolved_t rs;
    const char *const labels[] = {"", "This dropdown label does not fit in the row", NULL};
    resolve(RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_STATE_NORMAL, &rs);
    int width = rmgui_font_measure(&g_font, labels[1], strlen(labels[1]), rs.font_px);
    rmgui_paint_inset_t inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_DROPDOWN, &rs);
    rmgui_size_t size = rmgui_dropdown_measure(&g_font, &rs, labels, 3);
    int height = rs.line_height + 2 * inset.y;
    EXPECT(size.w == width + rs.chevron_width + 2 * inset.x &&
           size.h == (height > rs.min_height ? height : rs.min_height),
           "dropdown measures the widest label plus the chevron slot");
    rmgui_rect_t label = rmgui_paint_content_box(WIDGET, inset);
    label.w -= rs.chevron_width;
    EXPECT(width > label.w, "dropdown label fixture requires ellipsis");
    rs.background.a = rs.border.a = rs.chevron.a = 0;
    blank(fb);
    rmgui_dropdown_paint(fb, &g_font, &rs, WIDGET, WIDGET, labels[1]);
    EXPECT(painted_inside(fb, label) > 0 && painted_outside(fb, label) == 0,
           "dropdown label ink is clipped before the chevron slot");

    rmgui_rect_t narrow = WIDGET;
    narrow.w = 2 * inset.x + 3;
    rmgui_rect_t slot = rmgui_paint_content_box(narrow, inset);
    rs.chevron.a = 255;
    blank(fb);
    rmgui_dropdown_paint(fb, NULL, &rs, narrow, narrow, NULL);
    snapshot(fb, before);
    EXPECT(painted_inside(fb, slot) > 0 && painted_outside(fb, slot) == 0,
           "dropdown chevron fits when the content is narrower than the slot");
    blank(fb);
    rmgui_dropdown_paint(fb, &g_font, &rs, narrow, narrow, labels[1]);
    EXPECT(!differs(fb, before), "dropdown paints no label when all content is the slot");
}

/* The half-open range [lo, lo + extent) clipped to [0, limit). */
static void clip_range(long long lo, long long extent, int limit,
                       int *first, int *end)
{
    long long hi = lo + extent;
    *first = (int)(lo < 0 ? 0 : lo > limit ? limit : lo);
    *end = (int)(hi < *first ? *first : hi > limit ? limit : hi);
}

/* 1 when rmgui_draw_fill_rect over noise leaves exactly reference_over on
 * every pixel of rect inside fb and every other pixel untouched. */
static int fill_matches(rmgui_fb_t *fb, uint8_t *expected, rmgui_rect_t rect,
                        rmgui_color_t color, uint32_t *state)
{
    int x0, x1, y0, y1;
    fill_noise(fb, state);
    snapshot(fb, expected);
    rmgui_draw_fill_rect(fb, rect, color);
    clip_range(rect.x, rect.w, fb->width, &x0, &x1);
    clip_range(rect.y, rect.h, fb->height, &y0, &y1);
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x)
            reference_over(&expected[((size_t)y * fb->width + x) * 4u], color);
    return !differs(fb, expected);
}

/*
 * Translucent fills match the per-channel straight-over rule bit for bit:
 * every boundary alpha over extreme sources, on rects of odd and even width
 * and start, one pixel, and cut by every edge, then random rects and colors.
 * A lane kernel whose rounding, carry or pixel pairing is off by one fails.
 */
static void check_fill_exact(rmgui_fb_t *fb, uint8_t *expected)
{
    static const rmgui_rect_t rects[] = {
        {0, 0, FB_W, FB_H}, {1, 1, 1, 1},   {3, 2, 2, 5},
        {5, 7, 7, 3},       {-3, -2, 10, 9}, {FB_W - 5, FB_H - 3, 12, 9},
        {-10, 5, FB_W + 20, 1}
    };
    static const uint8_t alphas[] = {0, 1, 2, 127, 128, 129, 254, 255};
    static const rmgui_color_t sources[] = {
        {0, 0, 0, 0}, {255, 255, 255, 0}, {255, 0, 255, 0}, {0, 255, 1, 0}
    };
    uint32_t state = 0x2545F491u;
    int mismatches = 0;
    for (size_t r = 0; r < sizeof rects / sizeof rects[0]; ++r)
        for (size_t a = 0; a < sizeof alphas; ++a)
            for (size_t s = 0; s < sizeof sources / sizeof sources[0]; ++s) {
                rmgui_color_t color = sources[s];
                color.a = alphas[a];
                if (!fill_matches(fb, expected, rects[r], color, &state) &&
                    mismatches++ == 0)
                    printf("FAIL fill rect %zu alpha %u source %zu differs "
                           "from the straight-over rule\n",
                           r, (unsigned)color.a, s);
            }
    for (int trial = 0; trial < 400; ++trial) {
        rmgui_rect_t rect = {
            (int)(noise_next(&state) % (FB_W + 16)) - 8,
            (int)(noise_next(&state) % (FB_H + 8)) - 4,
            (int)(noise_next(&state) % (FB_W + 8)),
            (int)(noise_next(&state) % (FB_H + 4))
        };
        uint32_t bits = noise_next(&state);
        rmgui_color_t color = {(uint8_t)bits, (uint8_t)(bits >> 8),
                               (uint8_t)(bits >> 16), (uint8_t)(bits >> 24)};
        if (!fill_matches(fb, expected, rect, color, &state) &&
            mismatches++ == 0)
            printf("FAIL fill trial %d {%d,%d,%d,%d} color %u,%u,%u,%u "
                   "differs from the straight-over rule\n", trial, rect.x,
                   rect.y, rect.w, rect.h, (unsigned)color.r,
                   (unsigned)color.g, (unsigned)color.b, (unsigned)color.a);
    }
    EXPECT(mismatches == 0, "%d translucent fills differ from the reference",
           mismatches);
}

#define TEXT_W 120
#define TEXT_H 72
#define TEXT_X 40
#define TEXT_Y 6

/*
 * rmgui_font_draw blends each pixel at alpha (coverage * color.a + 127) /
 * 255 by the straight-over rule. The coverage of one glyph is read back by
 * drawing it opaque white over transparent black, where every channel
 * becomes the coverage; the same glyph is then drawn in random colors over
 * noise at shifted pens and clips and compared with the reference. One
 * glyph per draw, so no two glyph boxes overlap.
 */
static void check_text_exact(void)
{
    static const char glyphs[] = "Wg@&Q%";
    static const int sizes[] = {9, 14, 23, 32};
    static const uint8_t alphas[] = {1, 2, 127, 128, 254, 255};
    static uint8_t coverage[TEXT_W * TEXT_H];
    static uint8_t expected[TEXT_W * TEXT_H * RMGUI_FB_BYTES_PER_PIXEL];
    const rmgui_rect_t whole = {0, 0, TEXT_W, TEXT_H};
    rmgui_fb_t fb;
    uint32_t state = 0x6A09E667u;
    int mismatches = 0, partial = 0, full = 0;
    if (rmgui_fb_alloc(&fb, TEXT_W, TEXT_H) != 0) {
        EXPECT(0, "rmgui_fb_alloc for the text blend check");
        return;
    }
    for (size_t g = 0; g + 1 < sizeof glyphs; ++g)
        for (size_t s = 0; s < sizeof sizes / sizeof sizes[0]; ++s) {
            rmgui_fb_clear(&fb, (rmgui_color_t){0, 0, 0, 0});
            rmgui_font_draw(&g_font, &fb, whole, TEXT_X, TEXT_Y, &glyphs[g],
                            1, sizes[s], (rmgui_color_t){255, 255, 255, 255});
            int border = 0, uneven = 0;
            for (int y = 0; y < TEXT_H; ++y)
                for (int x = 0; x < TEXT_W; ++x) {
                    const uint8_t *p =
                        &fb.pixels[((size_t)y * TEXT_W + x) * 4u];
                    coverage[y * TEXT_W + x] = p[0];
                    uneven += p[1] != p[0] || p[2] != p[0] || p[3] != p[0];
                    border += p[0] != 0 && (x == 0 || y == 0 ||
                                            x == TEXT_W - 1 ||
                                            y == TEXT_H - 1);
                    partial += p[0] != 0 && p[0] != 255;
                    full += p[0] == 255;
                }
            EXPECT(uneven == 0 && border == 0,
                   "glyph '%c' at %d px: %d uneven and %d border coverage "
                   "pixels", glyphs[g], sizes[s], uneven, border);
            for (int trial = 0; trial < 24; ++trial) {
                uint32_t bits = noise_next(&state);
                rmgui_color_t color = {
                    (uint8_t)bits, (uint8_t)(bits >> 8), (uint8_t)(bits >> 16),
                    trial < (int)sizeof alphas ? alphas[trial]
                                               : (uint8_t)(bits >> 24)};
                int dx = (int)(noise_next(&state) % (TEXT_W + 40)) - 60;
                int dy = (int)(noise_next(&state) % (TEXT_H + 20)) - 40;
                rmgui_rect_t clip = whole;
                if (trial % 3 == 2) {
                    clip.x = (int)(noise_next(&state) % TEXT_W) - 10;
                    clip.y = (int)(noise_next(&state) % TEXT_H) - 10;
                    clip.w = (int)(noise_next(&state) % TEXT_W);
                    clip.h = (int)(noise_next(&state) % TEXT_H);
                }
                int x0, x1, y0, y1;
                fill_noise(&fb, &state);
                snapshot(&fb, expected);
                rmgui_font_draw(&g_font, &fb, clip, TEXT_X + dx, TEXT_Y + dy,
                                &glyphs[g], 1, sizes[s], color);
                clip_range(clip.x, clip.w, TEXT_W, &x0, &x1);
                clip_range(clip.y, clip.h, TEXT_H, &y0, &y1);
                for (int y = y0; y < y1; ++y)
                    for (int x = x0; x < x1; ++x) {
                        int sx = x - dx, sy = y - dy;
                        if (sx < 0 || sy < 0 || sx >= TEXT_W || sy >= TEXT_H)
                            continue;
                        unsigned alpha =
                            (coverage[sy * TEXT_W + sx] * color.a + 127u) /
                            255u;
                        rmgui_color_t ink = {color.r, color.g, color.b,
                                             (uint8_t)alpha};
                        if (alpha != 0)
                            reference_over(
                                &expected[((size_t)y * TEXT_W + x) * 4u], ink);
                    }
                if (differs(&fb, expected) && mismatches++ == 0)
                    printf("FAIL glyph '%c' at %d px, pen %+d,%+d, color "
                           "%u,%u,%u,%u differs from the reference\n",
                           glyphs[g], sizes[s], dx, dy, (unsigned)color.r,
                           (unsigned)color.g, (unsigned)color.b,
                           (unsigned)color.a);
            }
        }
    EXPECT(partial > 0 && full > 0,
           "glyph coverage lacks a %s pixel", partial ? "full" : "partial");
    EXPECT(mismatches == 0, "%d glyph draws differ from the reference",
           mismatches);
    rmgui_fb_free(&fb);
}

int main(int argc, char **argv)
{
    rmgui_fb_t fb;
    static uint8_t before[(size_t)FB_W * FB_H * RMGUI_FB_BYTES_PER_PIXEL];
    size_t font_length = 0;
    unsigned char *font_bytes;

    if (argc != 2) {
        printf("usage: faces <font.ttf>\n");
        return 2;
    }
    font_bytes = boundary_load_font(argv[1], &font_length);

    if (font_bytes == NULL ||
        rmgui_font_init(&g_font, font_bytes, font_length) != 0) {
        printf("FAIL font bytes: the font could not be loaded and "
               "installed\n");
        return 1;
    }

    if (rmgui_fb_alloc(&fb, FB_W, FB_H) != 0) {
        printf("FAIL rmgui_fb_alloc\n");
        return 1;
    }

    check_paint(&fb, before);
    check_box_clipped(&fb, before);
    check_choice_indicator(&fb);
    check_slider_ends();
    check_dropdown_outside_press();
    check_dropdown_chevron(&fb, before);
    check_lion_dropdown_well(&fb, before);
    check_menu_item_hover(&fb, before);
    check_lion_field_face(&fb, before);
    check_lion_dropdown_chevron_contrast(&fb, before);
    check_remix_selected_tab_seam(&fb);
    check_tab_label_centred(&fb, before);
    check_dropdown_label(&fb, before);
    check_tab_home_end();
    check_tab_disabled_mid_press();
    check_field_disabled_mid_drag();
    check_field_bar_cancel();
    check_field_bar_steppers();
    check_window_frame_refusals(&fb, before);
    check_window_frame_drag();
    check_window_frame_control_masks(&fb, before);
    check_keys_without_focus_in();
    check_disabled_refusal();
    check_fill_exact(&fb, before);
    check_text_exact();

    rmgui_fb_free(&fb);
    rmgui_font_fini(&g_font);
    if (failures != 0) {
        printf("faces: %d FAILURE(S)\n", failures);
        return 1;
    }
    printf("faces: element faces link standalone, every arm reachable, every "
           "face contained, element input contracts hold, fills and text "
           "blend exactly PASS\n");
    return 0;
}
