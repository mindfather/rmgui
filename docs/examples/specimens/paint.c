#include "paint.h"

#include <rmgui/chart_plot.h>
#include <rmgui/richtext.h>
#include <rmgui/style_palette.h>

const rmgui_rect_t specimen_button_box = {126, 30, 168, 44};
const rmgui_rect_t specimen_slider_box = {40, 39, 340, 26};

int specimen_widgets_init(specimen_widgets_t *widgets)
{
    widgets->button = (rmgui_button_t){0};
    return rmgui_slider_init(&widgets->slider, 0, 100, 65);
}

static int draw_button(rmgui_fb_t *fb, rmgui_rect_t box, rmgui_rect_t clip,
    const rmgui_style_snapshot_t *theme, rmgui_font_t *font,
    rmgui_button_t *button, const rmgui_input_t *event)
{
#include "button.inc"
}

static int draw_slider(rmgui_fb_t *fb, rmgui_rect_t box, rmgui_rect_t clip,
    const rmgui_style_snapshot_t *theme, const rmgui_slider_t *slider)
{
#include "slider.inc"
    return 0;
}

static int draw_chart(rmgui_fb_t *fb, rmgui_rect_t box, rmgui_rect_t clip,
    const rmgui_style_resolved_t *chart_style, rmgui_font_t *font)
{
#include "chart.inc"
    return 0;
}

static int draw_rich_text(rmgui_fb_t *fb, rmgui_rect_t box, rmgui_rect_t clip,
    rmgui_richtext_markdown_t *parsed, const rmgui_richtext_fonts_t *fonts,
    const rmgui_richtext_style_t *style, rmgui_richtext_layout_t *layout)
{
#include "rich-text.inc"
    return 0;
}

static int paint_rich_text(rmgui_fb_t *fb, rmgui_rect_t clip,
                           rmgui_font_t fonts[SPECIMEN_FACE_COUNT])
{
    char text[128];
    rmgui_richtext_span_t spans[16];
    rmgui_richtext_paragraph_t paragraphs[8];
    rmgui_richtext_line_t lines[8];
    rmgui_richtext_markdown_t parsed = {
        .text = text, .text_capacity = sizeof text,
        .spans = spans, .span_capacity = 16,
        .paragraphs = paragraphs, .paragraph_capacity = 8,
    };
    rmgui_richtext_layout_t layout = {.lines = lines, .capacity = 8};
    const rmgui_richtext_fonts_t faces = {
        .regular = &fonts[SPECIMEN_REGULAR], .bold = &fonts[SPECIMEN_BOLD],
        .italic = &fonts[SPECIMEN_ITALIC], .mono = &fonts[SPECIMEN_MONO],
    };
    const rmgui_richtext_style_t style = {
        .font_px = 17, .line_gap = 6,
        .text = {236, 239, 244, 255}, .link = {136, 192, 208, 255},
    };
    return draw_rich_text(fb, (rmgui_rect_t){32, 18, 356, 120}, clip, &parsed,
                          &faces, &style, &layout);
}

int specimen_theme_init(rmgui_style_snapshot_t *theme)
{
    *theme = *rmgui_style_builtin();
    return rmgui_style_scheme_apply(theme, RMGUI_STYLE_SCHEME_NORD);
}

int specimen_paint(enum specimen_id id, rmgui_fb_t *fb,
    const rmgui_style_snapshot_t *theme, rmgui_font_t fonts[SPECIMEN_FACE_COUNT],
    specimen_widgets_t *widgets)
{
    if ((unsigned)id >= SPECIMEN_COUNT)
        return -1;
    fb->width = SPECIMEN_WIDTH;
    fb->height = id == SPECIMEN_BUTTON || id == SPECIMEN_SLIDER
        ? SPECIMEN_SMALL : SPECIMEN_LARGE;
    const rmgui_rect_t clip = {0, 0, fb->width, fb->height};
    rmgui_fb_clear(fb, (rmgui_color_t){29, 36, 49, 255});

    switch (id) {
    case SPECIMEN_BUTTON:
        return draw_button(fb, specimen_button_box, clip, theme, &fonts[SPECIMEN_REGULAR],
                           &widgets->button, NULL);
    case SPECIMEN_SLIDER:
        return draw_slider(fb, specimen_slider_box, clip, theme, &widgets->slider);
    case SPECIMEN_CHART: {
        rmgui_style_resolved_t chart_style;
        if (rmgui_style_resolve(theme, RMGUI_STYLE_CLASS_CHART, 0, 13, 100,
                                &chart_style) != 0)
            return -1;
        return draw_chart(fb, (rmgui_rect_t){28, 12, 364, 132}, clip,
                          &chart_style, &fonts[SPECIMEN_REGULAR]);
    }
    case SPECIMEN_RICH_TEXT:
        return paint_rich_text(fb, clip, fonts);
    case SPECIMEN_COUNT:
        break;
    }
    return -1;
}
