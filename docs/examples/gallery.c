#include "specimens/paint.h"

#include <rmgui/button.h>
#include <rmgui/chart_plot.h>
#include <rmgui/dock.h>
#include <rmgui/progress.h>
#include <rmgui/richtext.h>
#include <rmgui/rounded.h>
#include <rmgui/slider.h>
#include <rmgui/style_palette.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static void paint_panel(rmgui_fb_t *fb, rmgui_rect_t title,
                        rmgui_rect_t content, rmgui_rect_t fit, uint64_t id)
{
    const rmgui_color_t chrome = {67, 76, 94, 255};
    const rmgui_color_t left = {129, 161, 193, 255};
    const rmgui_color_t right = {94, 129, 172, 255};
    const rmgui_color_t gutter = {46, 52, 64, 255};
    rmgui_draw_fill_rect(fb, title, chrome);
    rmgui_draw_fill_rect(fb, content, gutter);
    rmgui_draw_fill_rect(fb, fit, id == 101 ? left : right);
}

static int draw_dock(rmgui_fb_t *fb, rmgui_rect_t viewport)
{
#include "layout.inc"
    return 0;
}

static int draw_rounded(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_rect_t rect,
                        rmgui_color_t color)
{
#include "rendering.inc"
    return 0;
}

#include "styling.inc"

static int load_file(const char *path, unsigned char **bytes, size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL)
        return -1;
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    int result = -1;
    if (size > 0 && fseek(file, 0, SEEK_SET) == 0) {
        *bytes = malloc((size_t)size);
        if (*bytes != NULL &&
            fread(*bytes, 1, (size_t)size, file) == (size_t)size)
            result = 0;
        *length = (size_t)size;
    }
    if (fclose(file) != 0)
        return -1;
    return result;
}

static int save(const rmgui_fb_t *fb, const char *path)
{
    FILE *file = fopen(path, "wb");
    if (file == NULL)
        return -1;
    size_t size = (size_t)fb->width * (size_t)fb->height * 4;
    size_t written = fwrite(fb->pixels, 1, size, file);
    return fclose(file) == 0 && written == size ? 0 : -1;
}

static int draw_mixer(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_font_t *font,
                      const rmgui_style_snapshot_t *theme,
                      const rmgui_style_resolved_t *slider_style,
                      const rmgui_style_resolved_t *meter_style,
                      rmgui_rect_t slider_box, rmgui_rect_t meter_box,
                      rmgui_rect_t reset_box, rmgui_slider_t *gain,
                      rmgui_progress_t *meter, rmgui_button_t *reset,
                      const rmgui_input_t *event)
{
#include "mixer.inc"
    return 0;
}

static int draw_telemetry(rmgui_fb_t *fb, rmgui_rect_t clip, rmgui_font_t *font,
                          const rmgui_style_resolved_t *chart_style,
                          rmgui_chart_series_t *history, uint32_t now_ms,
                          int32_t sample, rmgui_rect_t plot,
                          const rmgui_richtext_t *note, rmgui_rect_t note_box)
{
#include "telemetry.inc"
    return 0;
}

static rmgui_input_t mixer_event(unsigned frame)
{
    if (frame < 2 || frame >= 18)
        return (rmgui_input_t){.kind = RMGUI_INPUT_KIND_POINTER_LEAVE};
    rmgui_input_t event = {.kind = RMGUI_INPUT_KIND_POINTER_MOVE,
                           .u.pointer = {.x = 99, .y = 83}};
    if (frame <= 13) {
        if (frame == 3)
            event.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
        if (frame == 13)
            event.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
        if (frame > 3)
            event.u.pointer.x += (int)(frame - 3) * 20;
    } else {
        event.u.pointer.x = 411;
        if (frame == 16)
            event.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
        if (frame == 17)
            event.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    }
    return event;
}

static int capture_readme(rmgui_font_t fonts[SPECIMEN_FACE_COUNT],
                          const rmgui_style_snapshot_t *theme)
{
    enum { W = 480, H = 220, FRAMES = 24 };
    static uint8_t pixels[W * H * 4];
    rmgui_fb_t fb = {W, H, pixels};
    const rmgui_rect_t clip = {0, 0, W, H};
    const rmgui_color_t ink = {236, 239, 244, 255};
    const rmgui_color_t muted = {181, 196, 211, 255};
    rmgui_font_t *font = &fonts[SPECIMEN_REGULAR];
    rmgui_style_resolved_t slider_style, meter_style, chart_style;
    rmgui_slider_t gain;
    rmgui_button_t reset = {0};
    rmgui_progress_t meter;
    if (rmgui_style_resolve(theme, RMGUI_STYLE_CLASS_SLIDER, 0, 16, 100,
                            &slider_style) != 0 ||
        rmgui_style_resolve(theme, RMGUI_STYLE_CLASS_PROGRESS, 0, 16, 100,
                            &meter_style) != 0 ||
        rmgui_style_resolve(theme, RMGUI_STYLE_CLASS_CHART, 0, 13, 100,
                            &chart_style) != 0 ||
        rmgui_slider_init(&gain, 0, 100, 25) != 0 ||
        rmgui_progress_init(&meter, 100, 25, RMGUI_PROGRESS_DETERMINATE,
                            RMGUI_PROGRESS_HORIZONTAL, "Gain") != 0)
        return -1;

    char source[] = "# Live telemetry\n**Input level** · Last six seconds";
    char text[128];
    rmgui_richtext_span_t spans[16];
    rmgui_richtext_paragraph_t paragraphs[4];
    rmgui_richtext_line_t lines[4];
    rmgui_richtext_markdown_t parsed = {
        .text = text, .text_capacity = sizeof text,
        .spans = spans, .span_capacity = 16,
        .paragraphs = paragraphs, .paragraph_capacity = 4,
    };
    rmgui_richtext_layout_t layout = {.lines = lines, .capacity = 4};
    const rmgui_richtext_fonts_t faces = {
        .regular = font, .bold = &fonts[SPECIMEN_BOLD],
    };
    const rmgui_richtext_style_t style = {
        .font_px = 17, .line_gap = 6, .text = ink,
    };
    rmgui_richtext_t note;
    const rmgui_rect_t note_box = {24, 18, 432, 66};
    if (rmgui_richtext_markdown(source, sizeof source - 1, 17, &parsed) != 0 ||
        rmgui_richtext_layout(NULL, &parsed.document, &faces, &style,
                              note_box.w, &layout) != 0 ||
        rmgui_richtext_init(&note, &layout) != 0)
        return -1;

    rmgui_chart_sample_t slots[25];
    rmgui_chart_series_t history;
    const int32_t samples[] = {26, 44, 35, 72, 57, 81, 61, 38};
    rmgui_chart_series_init(&history, slots, 25);
    for (uint32_t i = 0; i < 24; ++i)
        if (rmgui_chart_series_push(&history, i * 250, samples[(i / 2) % 8]))
            return -1;

    for (unsigned i = 0; i < FRAMES; ++i) {
        char file[32], level[16];
        rmgui_input_t event = mixer_event(i);
        fb.height = 172;
        rmgui_fb_clear(&fb, (rmgui_color_t){29, 36, 49, 255});
        rmgui_font_draw(&fonts[SPECIMEN_BOLD], &fb, clip, 24, 18, "Mixer", 5,
                        24, ink);
        rmgui_font_draw(font, &fb, clip, 24, 56, "Gain", 4, 16, muted);
        if (draw_mixer(&fb, clip, font, theme, &slider_style, &meter_style,
                       (rmgui_rect_t){24, 72, 308, 22},
                       (rmgui_rect_t){24, 130, 432, 19},
                       (rmgui_rect_t){366, 66, 90, 34},
                       &gain, &meter, &reset, &event) != 0)
            return -1;
        int n = snprintf(level, sizeof level, "Output  %" PRId64 "%%",
                         gain.value);
        rmgui_font_draw(font, &fb, clip, 24, 106, level, (size_t)n, 16, muted);
        snprintf(file, sizeof file, "mixer-%02u.rgba", i);
        if (save(&fb, file) != 0)
            return -1;

        fb.height = H;
        rmgui_fb_clear(&fb, (rmgui_color_t){29, 36, 49, 255});
        if (draw_telemetry(&fb, clip, font, &chart_style, &history,
                           (24 + i) * 250, samples[((24 + i) / 2) % 8],
                           (rmgui_rect_t){24, 82, 432, 114}, &note,
                           note_box) != 0)
            return -1;
        snprintf(file, sizeof file, "telemetry-%02u.rgba", i);
        if (save(&fb, file) != 0)
            return -1;
    }
    return 0;
}

static int capture(rmgui_font_t fonts[SPECIMEN_FACE_COUNT],
                   const char *markdown, size_t markdown_len)
{
    static uint8_t pixels[SPECIMEN_WIDTH * SPECIMEN_ARTICLE * 4];
    rmgui_fb_t fb = {.pixels = pixels};
    const rmgui_color_t background = {29, 36, 49, 255};
    const char *const names[SPECIMEN_COUNT] = {
        [SPECIMEN_BUTTON] = "button.rgba", [SPECIMEN_SLIDER] = "slider.rgba",
        [SPECIMEN_CHART] = "chart.rgba", [SPECIMEN_RICH_TEXT] = "rich-text.rgba",
    };
    rmgui_style_snapshot_t theme;
    specimen_widgets_t widgets;
    if (specimen_theme_init(&theme) != 0 || specimen_widgets_init(&widgets) != 0)
        return -1;
    widgets.article.markdown = markdown;
    widgets.article.markdown_len = markdown_len;
    widgets.button.states = RMGUI_STYLE_STATE_HOVER;
    for (enum specimen_id id = SPECIMEN_BUTTON; id < SPECIMEN_COUNT; ++id)
        if (specimen_paint(id, &fb, &theme, fonts, &widgets) != 0 ||
            save(&fb, names[id]) != 0)
            return -1;

    rmgui_rect_t clip = {0, 0, SPECIMEN_WIDTH, SPECIMEN_LARGE};
    fb.height = SPECIMEN_LARGE;
    rmgui_fb_clear(&fb, background);
    if (draw_dock(&fb, (rmgui_rect_t){14, 12, 392, 132}) != 0 ||
        save(&fb, "dock-layout.rgba") != 0)
        return -1;

    fb.height = clip.h = SPECIMEN_SMALL;
    rmgui_fb_clear(&fb, background);
    if (draw_rounded(&fb, clip, (rmgui_rect_t){120, 16, 180, 72},
                     theme.colors.accent) != 0 ||
        save(&fb, "rounded-face.rgba") != 0)
        return -1;

    if (authored_palette(&theme) != 0)
        return -1;
    rmgui_fb_clear(&fb, (rmgui_color_t){46, 52, 64, 255});
    const rmgui_color_t text_color = {236, 239, 244, 255};
    rmgui_draw_fill_rect(&fb, (rmgui_rect_t){12, 12, 192, 48}, theme.colors.accent);
    rmgui_font_draw(&fonts[SPECIMEN_REGULAR], &fb, clip, 12, 67,
                    "Accent #40A0E0", 14, 16, text_color);
    rmgui_draw_fill_rect(&fb, (rmgui_rect_t){216, 12, 192, 48},
                         theme.colors.background);
    rmgui_font_draw(&fonts[SPECIMEN_REGULAR], &fb, clip, 216, 67,
                    "Background #181C24", 18, 16, text_color);
    if (save(&fb, "palette.rgba") != 0)
        return -1;
    return capture_readme(fonts, &theme);
}

int main(int argc, char **argv)
{
    if (argc != SPECIMEN_FACE_COUNT + 2) {
        fputs("Usage: gallery REGULAR_TTF BOLD_TTF ITALIC_TTF MONO_TTF ARTICLE.md\n", stderr);
        return 1;
    }
    rmgui_font_t fonts[SPECIMEN_FACE_COUNT] = {0};
    unsigned char *font_bytes[SPECIMEN_FACE_COUNT] = {0};
    unsigned char *article = NULL;
    size_t length;
    int status = 1;
    for (int i = 0; i < SPECIMEN_FACE_COUNT; ++i) {
        if (load_file(argv[i + 1], &font_bytes[i], &length) != 0 ||
            rmgui_font_init(&fonts[i], font_bytes[i], length) != 0) {
            fprintf(stderr, "Could not load %s\n", argv[i + 1]);
            goto done;
        }
    }
    if (load_file(argv[SPECIMEN_FACE_COUNT + 1], &article, &length) != 0) {
        fprintf(stderr, "Could not load %s\n", argv[SPECIMEN_FACE_COUNT + 1]);
        goto done;
    }
    status = capture(fonts, (const char *)article, length) != 0;
    if (status)
        fputs("Could not render the example gallery\n", stderr);
done:
    free(article);
    for (int i = 0; i < SPECIMEN_FACE_COUNT; ++i) {
        rmgui_font_fini(&fonts[i]);
        free(font_bytes[i]);
    }
    return status;
}
