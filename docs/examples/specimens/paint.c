#include "paint.h"

#include <rmgui/style_palette.h>

const rmgui_rect_t specimen_button_box = {126, 30, 168, 44};
const rmgui_rect_t specimen_slider_box = {40, 39, 340, 26};
const rmgui_rect_t specimen_chart_box = {28, 12, 364, 132};
const rmgui_rect_t specimen_rich_box = {24, 14, 372, SPECIMEN_ARTICLE - 28};
const rmgui_rect_t specimen_rich_viewport = {
    24, 14, 372 - RMGUI_SCROLL_BAR_WIDTH, SPECIMEN_ARTICLE - 28,
};
const rmgui_chart_view_t specimen_chart_view = {.v0 = 0, .v1 = 100, .t1 = 6000};

int specimen_widgets_init(specimen_widgets_t *widgets)
{
    *widgets = (specimen_widgets_t){.chart_index = -1};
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
    const rmgui_style_resolved_t *chart_style, rmgui_font_t *font,
    specimen_widgets_t *widgets)
{
    rmgui_chart_series_t *series = &widgets->series;
    rmgui_chart_sample_t *slots = widgets->samples;
    const rmgui_chart_view_t *view = &specimen_chart_view;
#include "chart.inc"
    return 0;
}

static int draw_rich_text(rmgui_fb_t *fb, rmgui_rect_t box, rmgui_rect_t clip,
    const char *markdown, size_t markdown_len,
    rmgui_richtext_markdown_t *parsed, const rmgui_richtext_fonts_t *fonts,
    const rmgui_richtext_style_t *style, rmgui_richtext_layout_t *layout,
    rmgui_richtext_t *rich)
{
#include "rich-text.inc"
    return 0;
}

static int paint_article(rmgui_fb_t *fb, rmgui_rect_t clip,
                         rmgui_font_t fonts[SPECIMEN_FACE_COUNT],
                         specimen_article_t *article)
{
    if (!article->view.layout) {
        article->parsed = (rmgui_richtext_markdown_t){
            .text = article->text, .text_capacity = sizeof article->text,
            .spans = article->spans,
            .span_capacity = sizeof article->spans / sizeof *article->spans,
            .paragraphs = article->paragraphs,
            .paragraph_capacity = sizeof article->paragraphs / sizeof *article->paragraphs,
        };
        article->layout = (rmgui_richtext_layout_t){
            .lines = article->lines,
            .capacity = sizeof article->lines / sizeof *article->lines,
        };
    }
    const rmgui_richtext_fonts_t faces = {
        .regular = &fonts[SPECIMEN_REGULAR], .bold = &fonts[SPECIMEN_BOLD],
        .italic = &fonts[SPECIMEN_ITALIC], .mono = &fonts[SPECIMEN_MONO],
    };
    const rmgui_richtext_style_t style = {
        .font_px = 15, .line_gap = 5,
        .text = {236, 239, 244, 255}, .link = {136, 192, 208, 255},
        .selection = {67, 89, 121, 255},
    };
    int first = !article->view.layout;
    if (draw_rich_text(fb, specimen_rich_viewport, clip,
                       article->markdown, article->markdown_len, &article->parsed,
                       &faces, &style, &article->layout, &article->view))
        return -1;
    if (first) {
        article->scroll = (rmgui_scroll_t){
            .axes = RMGUI_SCROLL_AXES_Y, .scrollbar = RMGUI_SCROLL_VISIBILITY_ALWAYS,
            .scale_percent = 100,
        };
        rmgui_scroll_layout(&article->scroll, article->layout.width,
                            article->layout.height, specimen_rich_box);
    }
    rmgui_scroll_paint(fb, &article->scroll, clip);
    return 0;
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
    fb->height = id == SPECIMEN_RICH_TEXT ? SPECIMEN_ARTICLE :
        id == SPECIMEN_CHART ? SPECIMEN_LARGE : SPECIMEN_SMALL;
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
        if (draw_chart(fb, specimen_chart_box, clip, &chart_style,
                       &fonts[SPECIMEN_REGULAR], widgets) != 0)
            return -1;
        if (widgets->chart_index >= 0)
            rmgui_chart_crosshair_paint(fb, specimen_chart_box, clip,
                &specimen_chart_view, &chart_style, &widgets->series,
                (size_t)widgets->chart_index, &fonts[SPECIMEN_REGULAR], 13);
        return 0;
    }
    case SPECIMEN_RICH_TEXT:
        return paint_article(fb, clip, fonts, &widgets->article);
    case SPECIMEN_COUNT:
        break;
    }
    return -1;
}
