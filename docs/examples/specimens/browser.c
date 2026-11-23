#include "paint.h"

#include <stdlib.h>

static rmgui_font_t fonts[SPECIMEN_FACE_COUNT];
static rmgui_style_snapshot_t theme;
static specimen_widgets_t widgets;
static uint8_t pixels[SPECIMEN_WIDTH * SPECIMEN_ARTICLE * 4];

/* Install a face once. Its bytes must outlive the module. Returns 0 or -1. */
int specimen_web_font(unsigned face, const unsigned char *bytes, size_t len)
{
    if (face >= SPECIMEN_FACE_COUNT)
        return -1;
    return rmgui_font_init(&fonts[face], bytes, len);
}

static int init_widgets(void)
{
    static int ready;
    if (ready) return 0;
    if (specimen_theme_init(&theme) != 0 || specimen_widgets_init(&widgets) != 0)
        return -1;
    ready = 1;
    return 0;
}

/* As with fonts, the browser retains these bytes for the life of the module. */
int specimen_web_article(const char *markdown, size_t length)
{
    if (init_widgets() != 0) return -1;
    widgets.article.markdown = markdown;
    widgets.article.markdown_len = length;
    return 0;
}

/* Paint using the installed faces. Returns RGBA8 pixels valid until the next
 * paint, or NULL on failure or if the canvas dimensions do not match. */
const uint8_t *specimen_web_paint(enum specimen_id id, int width, int height)
{
    if (init_widgets() != 0) return NULL;
    rmgui_fb_t fb = {.pixels = pixels};
    if (specimen_paint(id, &fb, &theme, fonts, &widgets) != 0 ||
        width != fb.width || height != fb.height)
        return NULL;
    return pixels;
}

enum { CODE_GUTTER = 38, CODE_PAD = 4, CODE_FONT = 14, CODE_ROW = 22,
       CODE_MAX_BYTES = 8192, CODE_MAX_ROWS = 99 };

typedef struct {
    rmgui_richtext_document_t document;
    rmgui_richtext_layout_t layout;
    rmgui_richtext_t text;
    rmgui_scroll_t scroll;
    rmgui_style_resolved_t bar_style;
    int width, height, scale, gutter, padding;
    rmgui_richtext_span_t spans[];
} code_t;

static const rmgui_color_t code_ink[] = {
    {236, 239, 244, 255}, {198, 177, 240, 255}, {143, 205, 240, 255},
    {172, 219, 155, 255}, {168, 181, 197, 255},
};
static const rmgui_richtext_style_t code_style = {
    .font_px = 14,
    .text = {236, 239, 244, 255},
    .background = {29, 36, 49, 255},
    .selection = {61, 84, 122, 255},
};

/* The browser retains text for this view and supplies a temporary ink index
 * per UTF-8 byte. The layout borrows the text; spans coalesce identical ink. */
code_t *specimen_web_code_create(const char *text, const uint8_t *ink, size_t len)
{
    if (!len || len > CODE_MAX_BYTES)
        return NULL;
    size_t spans = 0, rows = 1;
    for (size_t i = 0; i < len; ++i) {
        if (ink[i] >= sizeof code_ink / sizeof *code_ink) return NULL;
        if (i == 0 || ink[i] != ink[i - 1]) ++spans;
        if (text[i] == '\n') ++rows;
    }
    if (rows > CODE_MAX_ROWS) return NULL;

    _Static_assert(_Alignof(rmgui_richtext_span_t) % _Alignof(rmgui_richtext_paragraph_t) == 0 &&
        _Alignof(rmgui_richtext_paragraph_t) % _Alignof(rmgui_richtext_line_t) == 0,
        "code layout storage alignment");
    code_t *code = malloc(sizeof *code + spans * sizeof *code->spans +
        rows * (sizeof(rmgui_richtext_paragraph_t) + sizeof(rmgui_richtext_line_t)));
    if (!code) return NULL;
    rmgui_richtext_paragraph_t *paragraphs = (void *)(code->spans + spans);
    rmgui_richtext_line_t *lines = (void *)(paragraphs + rows);
    size_t start = 0, row = 0;
    for (size_t i = 0; i < len; ++i) {
        if (text[i] == '\n') {
            paragraphs[row++] = (rmgui_richtext_paragraph_t){.start = start, .end = i + 1};
            start = i + 1;
        }
    }
    paragraphs[row] = (rmgui_richtext_paragraph_t){.start = start, .end = len};
    for (size_t a = 0, s = 0; a < len; ++s) {
        size_t b = a + 1;
        while (b < len && ink[a] == ink[b]) ++b;
        code->spans[s] = (rmgui_richtext_span_t){
            .start = a, .length = b - a, .flags = RMGUI_RICHTEXT_COLOR, .color = code_ink[ink[a]],
        };
        a = b;
    }
    code->document = (rmgui_richtext_document_t){
        .text = text, .length = len, .spans = code->spans, .span_count = spans,
        .paragraphs = paragraphs, .paragraph_count = rows,
    };
    code->layout = (rmgui_richtext_layout_t){.lines = lines, .capacity = rows};
    code->scroll = (rmgui_scroll_t){.axes = RMGUI_SCROLL_AXES_BOTH};
    code->width = code->height = code->scale = 0;
    return code;
}

static int code_px(int css_px, int scale)
{
    int px = (css_px * scale + 50) / 100;
    return px > 0 ? px : 1;
}

/* Reflow only when device pixels per CSS pixel change. The layout itself is
 * deliberately unwrapped; scroll geometry uses the actual longest row. */
int specimen_web_code_size(code_t *code, int width, int max_height, int scale)
{
    if (scale < 1 || scale > 1600 || width < 1 || max_height < 1) return 0;
    rmgui_scroll_t *scroll = &code->scroll;
    int padding = code_px(CODE_PAD, scale), gutter = code_px(CODE_GUTTER, scale);
    int content_w = scroll->content_w, content_h = scroll->content_h;
    if (scale != code->scale) {
        rmgui_richtext_style_t style = code_style;
        style.font_px = code_px(CODE_FONT, scale);
        style.line_gap = code_px(CODE_ROW, scale) - rmgui_font_line_height(style.font_px);
        if (style.line_gap < 0) style.line_gap = 0;
        const rmgui_richtext_fonts_t faces = {.regular = &fonts[SPECIMEN_MONO]};
        int unwrapped = (int)code->document.length * style.font_px + 1;
        if (rmgui_richtext_layout(NULL, &code->document, &faces, &style,
                unwrapped, &code->layout) != 0 ||
            code->layout.count != code->document.paragraph_count)
            return 0;
        if (!code->scale && rmgui_richtext_init(&code->text, &code->layout) != 0) return 0;
        int widest = 0;
        for (size_t i = 0; i < code->layout.count; ++i)
            if (code->layout.lines[i].width > widest) widest = code->layout.lines[i].width;
        content_w = gutter + widest + padding;
        content_h = code->layout.height + 2 * padding;
        if (code->scale) {
            scroll->offset_x = scroll->offset_x * scale / code->scale;
            scroll->offset_y = scroll->offset_y * scale / code->scale;
        }
        scroll->scale_percent = scale < 400 ? scale : 400;
        if (rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_SCROLLBAR,
                RMGUI_STYLE_STATE_NORMAL, CODE_FONT, scroll->scale_percent, &code->bar_style) != 0)
            return 0;
        code->bar_style.background = (rmgui_color_t){24, 30, 40, 255};
        code->bar_style.border = (rmgui_color_t){50, 61, 78, 255};
        code->bar_style.thumb = (rmgui_color_t){101, 118, 145, 255};
        code->bar_style.thumb_hover = (rmgui_color_t){132, 150, 173, 255};
        code->bar_style.thumb_pressed = (rmgui_color_t){151, 169, 193, 255};
        code->scale = scale;
        code->gutter = gutter;
        code->padding = padding;
    }
    int height = content_h < max_height ? content_h : max_height;
    if (content_w > width && height < max_height) {
        height += code_px(RMGUI_SCROLL_BAR_WIDTH, scroll->scale_percent);
        if (height > max_height) height = max_height;
    }
    if (height != code->height || width != code->width ||
        content_w != scroll->content_w || content_h != scroll->content_h) {
        rmgui_scroll_layout(scroll, content_w, content_h, (rmgui_rect_t){0, 0, width, height});
        code->height = height;
        code->width = width;
    }
    return height;
}

int specimen_web_code_vertical_bar(const code_t *code)
{
    return code->width - code->scroll.viewport_w;
}

static rmgui_rect_t code_box(const code_t *code)
{
    const rmgui_scroll_t *scroll = &code->scroll;
    return (rmgui_rect_t){code->gutter - scroll->offset_x, code->padding - scroll->offset_y,
                         scroll->content_w - code->gutter, code->layout.height};
}

static rmgui_rect_t code_caret(const code_t *code)
{
    const size_t caret = code->text.caret;
    const rmgui_richtext_line_t *line = code->layout.lines;
    const rmgui_richtext_line_t *end = line + code->layout.count;
    while (line + 1 < end && line[1].start <= caret) ++line;
    int x = line->width;
    if (caret < line->end) {
        size_t next = caret + 1, count;
        while (next < line->end && ((unsigned char)code->document.text[next] & 0xc0u) == 0x80u)
            ++next;
        rmgui_rect_t glyph;
        if (rmgui_a11y_richtext_selection(&code->text, caret, next, &glyph, 1, &count) == 0 && count)
            x = glyph.x;
    }
    return (rmgui_rect_t){code->gutter + x, code->padding + line->y,
                         code_px(1, code->scale), line->height};
}

/* One shared viewport surface. Never allocate a framebuffer for the
 * offscreen source or retain an RGBA copy per snippet in Wasm. */
const uint8_t *specimen_web_code_paint(const code_t *code)
{
    static uint8_t *surface;
    static size_t capacity;
    const int width = code->width, height = code->height;
    const size_t bytes = (size_t)width * height * 4;
    if (bytes > capacity) {
        uint8_t *next = realloc(surface, bytes);
        if (!next) return NULL;
        surface = next;
        capacity = bytes;
    }
    rmgui_fb_t fb = {.pixels = surface, .width = width, .height = height};
    const rmgui_scroll_t *scroll = &code->scroll;
    rmgui_rect_t viewport = {0, 0, scroll->viewport_w, scroll->viewport_h};
    rmgui_rect_t clip = rmgui_rect_intersect(viewport,
        (rmgui_rect_t){code->gutter, 0, viewport.w - code->gutter, viewport.h});
    const rmgui_rect_t box = code_box(code);
    rmgui_fb_clear(&fb, code_style.background);
    rmgui_richtext_paint(&fb, &code->text, box, clip, NULL, NULL);
    if (code->text.focused && code->text.anchor == code->text.caret) {
        rmgui_rect_t caret = code_caret(code);
        caret.x -= scroll->offset_x;
        caret.y -= scroll->offset_y;
        rmgui_fb_fill_rect(&fb, rmgui_rect_intersect(caret, clip), code_ink[0]);
    }
    rmgui_rect_t gutter = rmgui_rect_intersect(viewport, (rmgui_rect_t){0, 0, code->gutter, height});
    rmgui_fb_fill_rect(&fb, gutter, (rmgui_color_t){26, 33, 45, 255});
    gutter.x = gutter.w - 1;
    gutter.w = 1;
    if (gutter.x >= 0)
        rmgui_fb_fill_rect(&fb, gutter, code->bar_style.border);
    gutter = rmgui_rect_intersect(viewport, (rmgui_rect_t){0, 0, code->gutter - 1, height});
    rmgui_font_t *font = &fonts[SPECIMEN_MONO];
    const int font_px = code->layout.style.font_px, x = code_px(10, code->scale);
    for (size_t i = 0; i < code->layout.count; ++i) {
        const rmgui_richtext_line_t *line = code->layout.lines + i;
        int y = box.y + line->y;
        if (y + line->height <= 0) continue;
        if (y >= viewport.h) break;
        const size_t number = i + 1;
        char digits[] = {number < 10 ? ' ' : '0' + (char)(number / 10), '0' + (char)(number % 10)};
        rmgui_font_draw(font, &fb, gutter, x, y, digits, sizeof digits, font_px, code_ink[4]);
    }
    rmgui_scroll_paint_styled(&fb, scroll, (rmgui_rect_t){0, 0, width, height}, &code->bar_style);
    return surface;
}

const char *specimen_web_code_copy(const code_t *code, int all_if_empty)
{
    rmgui_richtext_t text = code->text;
    size_t length;
    if (all_if_empty && text.anchor == text.caret &&
        rmgui_richtext_select(&text, 0, code->document.length) != 0)
        return NULL;
    return rmgui_richtext_copy(&text, (char *)pixels, sizeof pixels, &length) == 0 && length
        ? (const char *)pixels : NULL;
}

static int chart_input(const rmgui_input_t *in)
{
    int before = widgets.chart_index;
    int index = before;
    int capture = 0;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
        in->kind == RMGUI_INPUT_KIND_POINTER_PRESS) {
        size_t hit;
        int y = in->u.pointer.y;
        if (y >= specimen_chart_box.y && y < specimen_chart_box.y + specimen_chart_box.h &&
            rmgui_chart_plot_hit(&specimen_chart_box, &specimen_chart_view,
                                 &widgets.series, in->u.pointer.x, &hit) == 0) {
            index = (int)hit;
            capture = in->kind == RMGUI_INPUT_KIND_POINTER_PRESS;
        }
    } else if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN && index < 0) {
        index = 0;
    } else if (in->kind == RMGUI_INPUT_KIND_KEY) {
        int last = (int)rmgui_chart_series_count(&widgets.series) - 1;
        switch (in->u.key.key) {
            case RMGUI_INPUT_KEY_LEFT:
            case RMGUI_INPUT_KEY_DOWN: index = index > 0 ? index - 1 : 0; break;
            case RMGUI_INPUT_KEY_RIGHT:
            case RMGUI_INPUT_KEY_UP: index = index < last ? index + 1 : last; break;
            case RMGUI_INPUT_KEY_HOME: index = 0; break;
            case RMGUI_INPUT_KEY_END: index = last; break;
            default: break;
        }
    }
    widgets.chart_index = index;
    return (index != before) | (capture << 2);
}

int specimen_web_chart_index(void)
{
    return widgets.chart_index;
}

int specimen_web_chart_value(void)
{
    uint32_t time;
    int32_t value;
    return rmgui_chart_series_at(&widgets.series, (size_t)widgets.chart_index, &time, &value)
        == 0 ? value : -1;
}

static rmgui_input_result_t article_input(specimen_article_t *article,
                                          const rmgui_input_t *in)
{
    rmgui_input_result_t bar = {0};
    if (!article->view.capture || in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE)
        bar = rmgui_scroll_input(&article->scroll, in);
    if (bar.consumed || bar.captured) {
        article->view.scroll_y = article->scroll.offset_y;
        return bar;
    }
    rmgui_input_result_t text =
        rmgui_richtext_input(&article->view, specimen_rich_viewport, in);
    if (article->scroll.offset_y != article->view.scroll_y)
        rmgui_scroll_set_offset(&article->scroll, RMGUI_SCROLL_AXES_Y,
                                article->view.scroll_y);
    text.repaint |= bar.repaint;
    return text;
}

/* 0–3 pointer, 4–5 focus, 6–15 navigation/activation keys. */
static int specimen_event(rmgui_input_t *in, unsigned action, int x, int y, unsigned mods)
{
    static const rmgui_input_kind_t kinds[] = {
        RMGUI_INPUT_KIND_POINTER_MOVE, RMGUI_INPUT_KIND_POINTER_PRESS,
        RMGUI_INPUT_KIND_POINTER_RELEASE, RMGUI_INPUT_KIND_POINTER_LEAVE,
        RMGUI_INPUT_KIND_FOCUS_IN, RMGUI_INPUT_KIND_FOCUS_OUT,
    };
    static const rmgui_input_key_t keys[] = {
        RMGUI_INPUT_KEY_ENTER, RMGUI_INPUT_KEY_SPACE, RMGUI_INPUT_KEY_LEFT,
        RMGUI_INPUT_KEY_RIGHT, RMGUI_INPUT_KEY_UP, RMGUI_INPUT_KEY_DOWN,
        RMGUI_INPUT_KEY_HOME, RMGUI_INPUT_KEY_END, RMGUI_INPUT_KEY_PAGE_UP,
        RMGUI_INPUT_KEY_PAGE_DOWN,
    };
    if (action < sizeof(kinds) / sizeof(*kinds)) {
        *in = (rmgui_input_t){.kind = kinds[action], .u.pointer = {
            .x = x, .y = y, .clicks = 1, .mods = mods}};
    } else {
        action -= sizeof(kinds) / sizeof(*kinds);
        if (action >= sizeof(keys) / sizeof(*keys)) return -1;
        *in = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_KEY, .u.key = {
            .key = keys[action], .mods = mods}};
    }
    return 0;
}

static int code_reveal(code_t *code)
{
    const rmgui_rect_t caret = code_caret(code);
    rmgui_scroll_t *scroll = &code->scroll;
    int x = scroll->offset_x, y = scroll->offset_y;
    if (caret.x - code->gutter < x) x = caret.x - code->gutter;
    else if (caret.x + caret.w > x + scroll->viewport_w)
        x = caret.x + caret.w - scroll->viewport_w;
    if (caret.y < y) y = caret.y;
    else if (caret.y + caret.h > y + scroll->viewport_h)
        y = caret.y + caret.h - scroll->viewport_h;
    int changed = rmgui_scroll_set_offset(scroll, RMGUI_SCROLL_AXES_X, x);
    return changed | rmgui_scroll_set_offset(scroll, RMGUI_SCROLL_AXES_Y, y);
}

/* Result bits: repaint, consumed, captured, over the text viewport. */
int specimen_web_code_input(code_t *code, unsigned action, int x, int y, unsigned mods)
{
    rmgui_input_t in;
    rmgui_scroll_t *scroll = &code->scroll;
    if (action == 16) {
        int changed = rmgui_scroll_set_offset(scroll, RMGUI_SCROLL_AXES_X, scroll->offset_x + x);
        changed |= rmgui_scroll_set_offset(scroll, RMGUI_SCROLL_AXES_Y, scroll->offset_y + y);
        return changed ? 3 : 0;
    }
    if (action == 17) {
        in = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_KEY, .u.key = {
            .key = RMGUI_INPUT_KEY_CHAR, .codepoint = 'a', .mods = mods}};
    } else if (specimen_event(&in, action, x, y, mods) != 0) {
        return 0;
    }
    const int over_text = x >= 0 && y >= 0 && x < scroll->viewport_w && y < scroll->viewport_h;
    int flags = over_text ? 8 : 0;
    if (action <= 3 && (!code->text.capture || action == 3)) {
        rmgui_input_result_t bar = rmgui_scroll_input(scroll, &in);
        flags |= bar.repaint | (bar.consumed << 1) | (bar.captured << 2);
        if (bar.consumed || bar.captured) return flags;
    }
    if (action == 5) {
        const rmgui_input_t leave = {.kind = RMGUI_INPUT_KIND_POINTER_LEAVE};
        flags |= rmgui_scroll_input(scroll, &leave).repaint;
    }
    if (action <= 2 && !code->text.capture && (action != 1 || !over_text)) return flags;
    if (code->text.capture && action == 0 && !over_text) {
        int dx = x < code->gutter ? x - code->gutter : x >= scroll->viewport_w ? x - scroll->viewport_w + 1 : 0;
        int dy = y < 0 ? y : y >= scroll->viewport_h ? y - scroll->viewport_h + 1 : 0;
        flags |= rmgui_scroll_set_offset(scroll, RMGUI_SCROLL_AXES_X, scroll->offset_x + dx);
        flags |= rmgui_scroll_set_offset(scroll, RMGUI_SCROLL_AXES_Y, scroll->offset_y + dy);
    }
    rmgui_rect_t box = code_box(code);
    if (action <= 2) {
        /* Hit testing uses the document origin; the line gutter is not text. */
        if (in.u.pointer.x < code->gutter) in.u.pointer.x = code->gutter;
        if (in.u.pointer.x >= box.x + box.w) in.u.pointer.x = box.x + box.w - 1;
        if (in.u.pointer.y < box.y) in.u.pointer.y = box.y;
        if (in.u.pointer.y >= box.y + box.h) in.u.pointer.y = box.y + box.h - 1;
    } else if (in.kind == RMGUI_INPUT_KIND_KEY) {
        box.h = scroll->viewport_h;
    }
    rmgui_input_result_t result = rmgui_richtext_input(&code->text, box, &in);
    code->text.scroll_y = 0; /* The host pans both axes with one scroll state. */
    if (action >= 8 && action <= 15 && result.consumed)
        flags |= code_reveal(code);
    return flags | result.repaint | (result.consumed << 1) | (result.captured << 2);
}

/* Action 16 scrolls vertically; x carries a signed pixel delta.
 * Result bits: repaint, activation, pointer capture, link hover. */
int specimen_web_input(enum specimen_id id, unsigned action, int x, int y, int shift)
{
    if (id == SPECIMEN_RICH_TEXT && action == 16) {
        specimen_article_t *article = &widgets.article;
        int changed = rmgui_scroll_set_offset(&article->scroll, RMGUI_SCROLL_AXES_Y,
                                             article->scroll.offset_y + x);
        article->view.scroll_y = article->scroll.offset_y;
        return changed;
    }
    rmgui_input_t in;
    if (specimen_event(&in, action, x, y, shift ? RMGUI_INPUT_MOD_SHIFT : 0) != 0)
        return -1;

    rmgui_input_result_t result;
    if (id == SPECIMEN_BUTTON) {
        result = rmgui_button_input(&widgets.button, specimen_button_box, &in);
    } else if (id == SPECIMEN_SLIDER) {
        rmgui_style_resolved_t style;
        if (rmgui_style_resolve(&theme, RMGUI_STYLE_CLASS_SLIDER, widgets.slider.states,
                                17, 100, &style) != 0) return -1;
        result = rmgui_slider_input(&widgets.slider, &style, specimen_slider_box, &in);
    } else if (id == SPECIMEN_CHART) {
        return chart_input(&in);
    } else if (id == SPECIMEN_RICH_TEXT) {
        result = article_input(&widgets.article, &in);
    } else {
        return -1;
    }
    return result.repaint | ((result.kind == RMGUI_INPUT_RESULT_ACTIVATE) << 1) |
           (result.captured << 2) | ((result.cursor == RMGUI_CURSOR_POINTER) << 3);
}

int specimen_web_slider_value(void)
{
    return (int)widgets.slider.value;
}
