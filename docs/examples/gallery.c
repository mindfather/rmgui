#include <rmgui/button.h>
#include <rmgui/chart_plot.h>
#include <rmgui/dock.h>
#include <rmgui/richtext.h>
#include <rmgui/rounded.h>
#include <rmgui/slider.h>
#include <rmgui/style_palette.h>
#include <stdio.h>
#include <stdlib.h>

static int draw_button(rmgui_fb_t *fb, rmgui_rect_t box, rmgui_rect_t clip,
    const rmgui_style_snapshot_t *theme, rmgui_font_t *font,
    rmgui_button_t *button, const rmgui_input_t *event)
{
#include "button.inc"
}

static int draw_slider(rmgui_fb_t *fb, rmgui_rect_t box, rmgui_rect_t clip,
    const rmgui_style_snapshot_t *theme)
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

struct font_asset {
    rmgui_font_t face;
    unsigned char *bytes;
};

static int load_font(struct font_asset *font, const char *path)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL)
        return -1;
    long size = fseek(file, 0, SEEK_END) == 0 ? ftell(file) : -1;
    int result = -1;
    if (size > 0 && fseek(file, 0, SEEK_SET) == 0) {
        font->bytes = malloc((size_t)size);
        if (font->bytes != NULL &&
            fread(font->bytes, 1, (size_t)size, file) == (size_t)size)
            result = rmgui_font_init(&font->face, font->bytes, (size_t)size);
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

static int capture(struct font_asset fonts[4])
{
    enum { W = 420, SMALL = 104, LARGE = 156 };
    static uint8_t pixels[W * LARGE * 4];
    rmgui_fb_t fb = {W, SMALL, pixels};
    rmgui_rect_t clip = {0, 0, W, SMALL};
    const rmgui_color_t background = {29, 36, 49, 255};
    rmgui_style_snapshot_t theme = *rmgui_style_builtin();
    if (rmgui_style_scheme_apply(&theme, RMGUI_STYLE_SCHEME_NORD) != 0)
        return -1;

    rmgui_button_t button = {0};
    rmgui_rect_t button_box = {126, 30, 168, 44};
    rmgui_input_t event = {.kind = RMGUI_INPUT_KIND_POINTER_MOVE,
                          .u.pointer = {.x = 210, .y = 52}};
    rmgui_fb_clear(&fb, background);
    if (draw_button(&fb, button_box, clip, &theme, &fonts[0].face, &button,
                    &event) != 0 || save(&fb, "button.rgba") != 0)
        return -1;

    rmgui_fb_clear(&fb, background);
    if (draw_slider(&fb, (rmgui_rect_t){40, 39, 340, 26}, clip, &theme) != 0 ||
        save(&fb, "slider.rgba") != 0)
        return -1;

    fb.height = clip.h = LARGE;
    rmgui_fb_clear(&fb, background);
    rmgui_style_resolved_t chart_style;
    if (rmgui_style_resolve(&theme, RMGUI_STYLE_CLASS_CHART, 0, 13, 100,
                            &chart_style) != 0 ||
        draw_chart(&fb, (rmgui_rect_t){28, 12, 364, 132}, clip, &chart_style,
                   &fonts[0].face) != 0 || save(&fb, "chart.rgba") != 0)
        return -1;

    rmgui_fb_clear(&fb, background);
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
        .regular = &fonts[0].face, .bold = &fonts[1].face,
        .italic = &fonts[2].face, .mono = &fonts[3].face,
    };
    const rmgui_richtext_style_t style = {
        .font_px = 17, .line_gap = 6,
        .text = {236, 239, 244, 255}, .link = {136, 192, 208, 255},
    };
    if (draw_rich_text(&fb, (rmgui_rect_t){32, 18, 356, 120}, clip, &parsed,
                       &faces, &style, &layout) != 0 ||
        save(&fb, "rich-text.rgba") != 0)
        return -1;

    rmgui_fb_clear(&fb, background);
    if (draw_dock(&fb, (rmgui_rect_t){14, 12, 392, 132}) != 0 ||
        save(&fb, "dock-layout.rgba") != 0)
        return -1;

    fb.height = clip.h = SMALL;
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
    rmgui_font_draw(&fonts[0].face, &fb, clip, 12, 67, "Accent #40A0E0", 14,
                   16, text_color);
    rmgui_draw_fill_rect(&fb, (rmgui_rect_t){216, 12, 192, 48},
                         theme.colors.background);
    rmgui_font_draw(&fonts[0].face, &fb, clip, 216, 67, "Background #181C24", 18,
                   16, text_color);
    if (save(&fb, "palette.rgba") != 0)
        return -1;
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 5) {
        fputs("Usage: gallery REGULAR_TTF BOLD_TTF ITALIC_TTF MONO_TTF\n", stderr);
        return 1;
    }
    struct font_asset fonts[4] = {0};
    int status = 1;
    for (int i = 0; i < 4; ++i) {
        if (load_font(&fonts[i], argv[i + 1]) != 0) {
            fprintf(stderr, "Could not load %s\n", argv[i + 1]);
            goto done;
        }
    }
    status = capture(fonts) != 0;
    if (status)
        fputs("Could not render the example gallery\n", stderr);
done:
    for (int i = 0; i < 4; ++i) {
        rmgui_font_fini(&fonts[i].face);
        free(fonts[i].bytes);
    }
    return status;
}
