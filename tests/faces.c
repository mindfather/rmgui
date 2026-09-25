/*
 * Standalone proof for the RMGui widget faces: the painters link and run
 * against the library archive through the installed headers alone, every
 * painted arm is reachable, and every face stays inside the rect it was
 * handed.
 *
 * The behavioural checks are arm presence (pressed vs released, checked vs
 * unchecked, selected vs unselected, chevron on vs off, detents vs none,
 * thumb vs gutter) because the extraction's only plausible bug class is a
 * dropped or mis-mapped arm.
 *
 * usage: faces <font.ttf>
 */
#include "rmgui/rmgui.h"
#include "rmgui/font.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FB_W 160
#define FB_H 64

static int failures;

/* Test-owned adapter for the #782 bytes-in contract: the library never reads
 * files, so the harness reads the font named on the command line and hands
 * the bytes to rmgui_font_init. The bytes are borrowed by the service for its
 * lifetime and are intentionally never freed. */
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
    rmgui_fb_clear(fb, 0, 0, 0, 255);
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
    if (rmgui_style_resolve(rmgui_style_current(), class_id, state, 14, 100,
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

int main(int argc, char **argv)
{
    rmgui_fb_t fb;
    uint8_t before[(size_t)FB_W * FB_H * RMGUI_FB_BYTES_PER_PIXEL];
    rmgui_style_resolved_t style;
    rmgui_style_resolved_t pressed_style;
    rmgui_color_t label = rmgui_style_current()->colors.text;
    size_t face_pixel;
    const double detents[] = {0.25, 0.5, 0.75};
    rmgui_scroll_t scroll;
    size_t font_length = 0;
    unsigned char *font_bytes;

    if (argc != 2) {
        printf("usage: faces <font.ttf>\n");
        return 2;
    }
    font_bytes = boundary_load_font(argv[1], &font_length);

    if (font_bytes == NULL || !rmgui_font_init(font_bytes, font_length)) {
        printf("FAIL uifont bytes: the installed font could not be loaded "
               "and installed\n");
        return 1;
    }

    if (rmgui_fb_alloc(&fb, FB_W, FB_H) != 0) {
        printf("FAIL rmgui_fb_alloc\n");
        return 1;
    }

    resolve(RMGUI_STYLE_CLASS_FIELD, RMGUI_STYLE_STATE_FOCUSED, &style);
    blank(&fb);
    rmgui_paint_box(&fb, WIDGET, &style);
    expect_contained(&fb, "box");

    resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &style);
    resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_PRESSED, &pressed_style);
    blank(&fb);
    rmgui_button_paint(&fb, WIDGET, WIDGET, &style, "Submit", 14, 8, 6);
    expect_contained(&fb, "button");
    snapshot(&fb, before);
    blank(&fb);
    rmgui_button_paint(&fb, WIDGET, WIDGET, &pressed_style, "Submit", 14, 8, 6);
    EXPECT(differs(&fb, before), "button pressed arm missing");
    /*
     * The DISABLED tint is a painted arm, not a host's overlay: the face
     * under the label must composite button.disabled over button.normal, so
     * a painter that ignores `fill` leaves the NORMAL pixels untouched.
     */
    {
        rmgui_style_resolved_t disabled_style;
        const uint8_t *pixel;
        rmgui_color_t face;
        rmgui_color_t tint;
        int expect_r;

        resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_DISABLED,
                &disabled_style);
        face = disabled_style.face;
        tint = disabled_style.fill;
        EXPECT(tint.a != 0 && tint.a != 255,
               "the builtin disabled tint is translucent");
        blank(&fb);
        rmgui_button_paint(&fb, WIDGET, WIDGET, &style, "Submit", 14, 8, 6);
        face_pixel = ((size_t)(WIDGET.y + 2) * (size_t)fb.width +
                      (size_t)(WIDGET.x + 2)) * 4u;
        pixel = &fb.pixels[face_pixel];
        EXPECT(pixel[0] == face.r && pixel[1] == face.g && pixel[2] == face.b,
               "the enabled face samples button.normal (got %u,%u,%u)",
               pixel[0], pixel[1], pixel[2]);
        blank(&fb);
        rmgui_button_paint(&fb, WIDGET, WIDGET, &disabled_style, "Submit", 14,
                         8, 6);
        expect_contained(&fb, "button disabled");
        pixel = &fb.pixels[face_pixel];
        expect_r = (int)face.r +
                   (((int)tint.r - (int)face.r) * (int)tint.a + 127) / 255;
        EXPECT(pixel[0] != face.r || pixel[1] != face.g || pixel[2] != face.b,
               "DISABLED painted no tint over the face");
        EXPECT(pixel[0] >= expect_r - 2 && pixel[0] <= expect_r + 2,
               "DISABLED face is the tint composited over the face "
               "(want ~%d, got %u)", expect_r, pixel[0]);
    }

    resolve(RMGUI_STYLE_CLASS_RADIO, RMGUI_STYLE_STATE_NORMAL, &style);
    resolve(RMGUI_STYLE_CLASS_RADIO, RMGUI_STYLE_STATE_SELECTED, &pressed_style);
    blank(&fb);
    rmgui_choice_paint(&fb, WIDGET, WIDGET, &style, "Enabled", 14, 6, 0);
    expect_contained(&fb, "checkbox");
    snapshot(&fb, before);
    blank(&fb);
    rmgui_choice_paint(&fb, WIDGET, WIDGET, &pressed_style, "Enabled", 14, 6,
                     0);
    EXPECT(differs(&fb, before), "checkbox check arm missing");
    expect_contained(&fb, "checkbox checked");
    snapshot(&fb, before);
    blank(&fb);
    rmgui_choice_paint(&fb, WIDGET, WIDGET, &style, "Enabled", 14, 6, 1);
    EXPECT(differs(&fb, before), "radio disc arm missing");
    expect_contained(&fb, "radio");
    snapshot(&fb, before);
    blank(&fb);
    rmgui_choice_paint(&fb, WIDGET, WIDGET, &pressed_style, "Enabled", 14, 6,
                     1);
    EXPECT(differs(&fb, before), "radio selected-dot arm missing");
    expect_contained(&fb, "radio checked");

    resolve(RMGUI_STYLE_CLASS_SLIDER, RMGUI_STYLE_STATE_NORMAL, &style);
    blank(&fb);
    rmgui_slider_paint_int(&fb, WIDGET, &style, 0, 10);
    expect_contained(&fb, "slider min");
    snapshot(&fb, before);
    blank(&fb);
    rmgui_slider_paint_int(&fb, WIDGET, &style, 10, 10);
    EXPECT(differs(&fb, before), "slider fill arm missing");
    expect_contained(&fb, "slider max");

    blank(&fb);
    rmgui_slider_paint(&fb, WIDGET, &style, 0.0, 0.0, 1.0, NULL, 0);
    expect_contained(&fb, "range slider min");
    snapshot(&fb, before);
    blank(&fb);
    rmgui_slider_paint(&fb, WIDGET, &style, 1.0, 0.0, 1.0, NULL, 0);
    EXPECT(differs(&fb, before), "range slider thumb travel arm missing");
    expect_contained(&fb, "range slider max");
    snapshot(&fb, before);
    blank(&fb);
    rmgui_slider_paint(&fb, WIDGET, &style, 1.0, 0.0, 1.0, detents,
                           sizeof detents / sizeof detents[0]);
    EXPECT(differs(&fb, before), "range slider detent arm missing");
    expect_contained(&fb, "range slider detents");

    resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &style);
    blank(&fb);
    rmgui_tab_paint(&fb, WIDGET, WIDGET, &style, "Elements");
    expect_contained(&fb, "tab");
    snapshot(&fb, before);
    blank(&fb);
    resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_SELECTED, &pressed_style);
    rmgui_tab_paint(&fb, WIDGET, WIDGET, &pressed_style, "Elements");
    EXPECT(differs(&fb, before), "tab selected bottom-edge arm missing");
    snapshot(&fb, before);
    blank(&fb);
    resolve(RMGUI_STYLE_CLASS_TAB,
            RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED,
            &pressed_style);
    rmgui_tab_paint(&fb, WIDGET, WIDGET, &pressed_style, "Elements");
    EXPECT(differs(&fb, before), "tab focus-edge arm missing");
    blank(&fb);
    rmgui_tab_paint_shelf(&fb, WIDGET, WIDGET, &style,
                        (rmgui_rect_t){WIDGET.x + 10, WIDGET.y, 20, WIDGET.h});
    expect_contained(&fb, "tab shelf");
    snapshot(&fb, before);
    blank(&fb);
    rmgui_tab_paint_shelf(&fb, WIDGET, WIDGET, &style,
                        (rmgui_rect_t){0, 0, 0, 0});
    EXPECT(differs(&fb, before),
           "tab shelf selection interruption arm missing");

    resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &style);
    blank(&fb);
    rmgui_list_row_paint(&fb, WIDGET, WIDGET, &style, "Row 01", 14);
    expect_contained(&fb, "list row");

    resolve(RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_STATE_NORMAL, &style);
    blank(&fb);
    rmgui_dropdown_paint(&fb, WIDGET, WIDGET, &style, "Option 01", 0, 0,
                           label);
    expect_contained(&fb, "dropdown option");
    snapshot(&fb, before);
    blank(&fb);
    rmgui_dropdown_paint(&fb, WIDGET, WIDGET, &style, "Option 01", 1, 12,
                           label);
    EXPECT(differs(&fb, before), "dropdown chevron arm missing");
    expect_contained(&fb, "dropdown closed row");

    memset(&scroll, 0, sizeof scroll);
    scroll.bar_x = WIDGET.x;
    scroll.bar_y = WIDGET.y;
    scroll.bar_w = 12;
    scroll.bar_h = WIDGET.h;
    blank(&fb);
    rmgui_scroll_paint(&fb, &scroll);
    expect_contained(&fb, "scrollbar gutter");
    snapshot(&fb, before);
    scroll.thumb_x = WIDGET.x;
    scroll.thumb_y = WIDGET.y + 4;
    scroll.thumb_w = 12;
    scroll.thumb_h = 16;
    blank(&fb);
    rmgui_scroll_paint(&fb, &scroll);
    EXPECT(differs(&fb, before), "scrollbar thumb arm missing");
    expect_contained(&fb, "scrollbar thumb");

    /* Text obeys the clip rect, not the widget rect: the host relies on it. */
    blank(&fb);
    rmgui_paint_text(&fb, WIDGET, WIDGET, WIDGET.x + 2, WIDGET.y + 2,
                           "Clipped text", 14, label);
    EXPECT(painted_inside(&fb, WIDGET) > 0, "text painted nothing");
    snapshot(&fb, before);
    blank(&fb);
    rmgui_paint_text(&fb, WIDGET,
                           (rmgui_rect_t){WIDGET.x, WIDGET.y, 0, 0},
                           WIDGET.x + 2, WIDGET.y + 2, "Clipped text", 14,
                           label);
    EXPECT(painted_inside(&fb, WIDGET) == 0, "empty clip still painted text");

    rmgui_fb_free(&fb);
    if (failures != 0) {
        printf("faces: %d FAILURE(S)\n", failures);
        return 1;
    }
    printf("faces: widget faces link standalone, every arm "
           "reachable, every face contained PASS\n");
    return 0;
}
