#ifndef RMGUI_EXAMPLE_SPECIMENS_PAINT_H
#define RMGUI_EXAMPLE_SPECIMENS_PAINT_H

#include <rmgui/button.h>
#include <rmgui/chart_plot.h>
#include <rmgui/font.h>
#include <rmgui/richtext.h>
#include <rmgui/scroll.h>
#include <rmgui/style.h>
#include <rmgui/slider.h>

enum specimen_id {
    SPECIMEN_BUTTON,
    SPECIMEN_SLIDER,
    SPECIMEN_CHART,
    SPECIMEN_RICH_TEXT,
    SPECIMEN_COUNT,
};

enum specimen_face {
    SPECIMEN_REGULAR,
    SPECIMEN_BOLD,
    SPECIMEN_ITALIC,
    SPECIMEN_MONO,
    SPECIMEN_FACE_COUNT,
};

enum { SPECIMEN_WIDTH = 420, SPECIMEN_SMALL = 104, SPECIMEN_LARGE = 156 };

typedef struct {
    rmgui_richtext_t view;
    rmgui_richtext_layout_t layout;
    rmgui_richtext_markdown_t parsed;
    rmgui_scroll_t scroll;
    char text[768];
    rmgui_richtext_span_t spans[48];
    rmgui_richtext_paragraph_t paragraphs[20];
    rmgui_richtext_line_t lines[32];
} specimen_article_t;

typedef struct {
    rmgui_button_t button;
    rmgui_slider_t slider;
    rmgui_chart_series_t series;
    rmgui_chart_sample_t samples[7];
    int chart_index;  /* -1 before a sample is inspected */
    specimen_article_t article;
} specimen_widgets_t;

extern const rmgui_rect_t specimen_button_box, specimen_slider_box;
extern const rmgui_rect_t specimen_chart_box, specimen_rich_box;
extern const rmgui_rect_t specimen_rich_viewport;
extern const rmgui_chart_view_t specimen_chart_view;
int specimen_widgets_init(specimen_widgets_t *widgets);

/* Initialize the gallery's Nord snapshot. Returns 0 on success, -1 on failure. */
int specimen_theme_init(rmgui_style_snapshot_t *theme);

/* Set framebuffer dimensions and paint into its caller-owned RGBA8 storage.
 * Storage must hold SPECIMEN_WIDTH * SPECIMEN_LARGE * 4 bytes. Slider needs no
 * face, Button and Chart need regular, and Rich text needs all four faces.
 * Returns 0 on success, -1 if the specimen or its setup is invalid. */
int specimen_paint(enum specimen_id id, rmgui_fb_t *fb,
    const rmgui_style_snapshot_t *theme, rmgui_font_t fonts[SPECIMEN_FACE_COUNT],
    specimen_widgets_t *widgets);

#endif
