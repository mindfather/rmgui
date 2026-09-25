/*
 * A consumer that ships its own stb_truetype implementation and also uses
 * the library's font service. The archive's copy of stb_truetype must be
 * private: if librmgui.a exported any stbtt_ symbol this program would fail
 * to link with duplicate definitions (or silently bind one copy for both).
 * Both copies must then work side by side on the same font bytes.
 *
 * It also holds the font service's contract checks: the glyph cache keeps
 * every glyph drawable under size churn, and wrapped measurement agrees
 * with the painters' line flow.
 *
 * usage: stb_provider <font.ttf>
 */
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

#include "rmgui/rmgui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *load(const char *path, size_t *length)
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
    if (data == NULL || fread(data, 1, (size_t)end, fp) != (size_t)end) {
        free(data);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *length = (size_t)end;
    return data;
}

#define PROBE_W 320
#define PROBE_H 40
#define PROBE_BYTES ((size_t)PROBE_W * PROBE_H * RMGUI_FB_BYTES_PER_PIXEL)

static void paint(rmgui_fb_t *fb, const char *text, int px)
{
    memset(fb->pixels, 0, PROBE_BYTES);
    rmgui_font_draw(fb, 1, 1, text, px, 255, 255, 255, 255);
}

/* Glyphs at many sizes, far more than the cache holds, must all stay
 * drawable: after the churn every probe string paints exactly as it did
 * into an empty cache, and no glyph was dropped. */
static int check_churn(void)
{
    static const char probe[] = "Wg@#Qy|}~ 0123 The quick brown fox";
    static unsigned char before[15][PROBE_BYTES];
    unsigned char pixels[PROBE_BYTES];
    rmgui_fb_t fb = {.width = PROBE_W, .height = PROBE_H, .pixels = pixels};
    char one[2] = {0, 0};
    unsigned seed = 12345u;
    int fail = 0;

    for (int px = 10; px <= 24; ++px) {
        paint(&fb, probe, px);
        memcpy(before[px - 10], pixels, PROBE_BYTES);
    }
    uint64_t diagnostics = rmgui_font_diagnostic_count();
    for (int i = 0; i < 100000; ++i) {
        seed = seed * 1103515245u + 12345u;
        one[0] = (char)(0x20 + (seed >> 8) % 95u);
        seed = seed * 1103515245u + 12345u;
        rmgui_font_draw(&fb, 0, 0, one, 10 + (int)((seed >> 8) % 15u),
                        255, 255, 255, 255);
    }
    for (int px = 10; px <= 24; ++px) {
        paint(&fb, probe, px);
        if (memcmp(before[px - 10], pixels, PROBE_BYTES) != 0) {
            printf("FAIL %d px text paints differently after cache churn\n", px);
            ++fail;
        }
    }
    if (rmgui_font_diagnostic_count() != diagnostics) {
        printf("FAIL cache churn dropped %llu glyph(s)\n",
               (unsigned long long)(rmgui_font_diagnostic_count() - diagnostics));
        ++fail;
    }
    return fail;
}

/* rmgui_font_measure_layout with a width sizes exactly the lines the
 * paragraph painter flows: breaks at spaces and tabs, trailing blanks
 * dropped, an over-wide word split at a codepoint boundary. */
static int check_wrap(void)
{
    static const char *texts[] = {
        "aaaa\tbbbbbbb", "aaaa  bbbb cc", "\xc3\xa9\xc3\xa9", "a\n\nb c d\n"
    };
    const int px = 12;
    int cell = rmgui_font_measure("a", px), fail = 0;

    for (size_t t = 0; t < sizeof texts / sizeof texts[0]; ++t) {
        for (int cells = 1; cells <= 8; ++cells) {
            const char *text = texts[t];
            size_t length = strlen(text), offset = 0;
            int max_w = cells * cell - 1, flow_w = 0, flow_h = 0, w, h;
            while (offset < length) {
                rmgui_text_line_t line;
                if (rmgui_text_flow_line_prefix(text, length, offset, px, max_w,
                        rmgui_font_measure_layout, rmgui_font_measure_prefix,
                        NULL, &line) != 0 || line.next <= offset)
                    break;
                flow_w = line.width > flow_w ? line.width : flow_w;
                flow_h += line.height;
                offset = line.next;
            }
            flow_w = flow_w < max_w ? flow_w : max_w;
            if (rmgui_font_measure_layout(NULL, text, px, max_w, &w, &h) != 0 ||
                w != flow_w || h != flow_h) {
                printf("FAIL text %zu at %d px wraps to %dx%d, painters flow %dx%d\n",
                       t, max_w, w, h, flow_w, flow_h);
                ++fail;
            }
        }
    }
    return fail;
}

int main(int argc, char **argv)
{
    stbtt_fontinfo own;
    size_t length = 0;
    unsigned char *bytes;
    int offset, own_advance = 0, own_bearing = 0, measured, fail;

    if (argc != 2) {
        printf("usage: stb_provider <font.ttf>\n");
        return 2;
    }
    /* Borrowed by the font service for the process lifetime; never freed. */
    bytes = load(argv[1], &length);
    if (bytes == NULL) {
        printf("FAIL cannot read %s\n", argv[1]);
        return 1;
    }
    offset = stbtt_GetFontOffsetForIndex(bytes, 0);
    if (offset < 0 || !stbtt_InitFont(&own, bytes, offset)) {
        printf("FAIL the consumer's own stb_truetype rejected %s\n", argv[1]);
        return 1;
    }
    stbtt_GetCodepointHMetrics(&own, 'M', &own_advance, &own_bearing);
    if (own_advance <= 0) {
        printf("FAIL the consumer's own stb_truetype measured no advance\n");
        return 1;
    }
    if (!rmgui_font_init(bytes, length)) {
        printf("FAIL rmgui_font_init rejected %s\n", argv[1]);
        return 1;
    }
    measured = rmgui_font_measure("MMMM", 16);
    if (measured <= 0) {
        printf("FAIL rmgui_font_measure returned %d beside a second stb\n", measured);
        return 1;
    }
    fail = check_churn() + check_wrap();
    if (fail != 0)
        return 1;
    printf("stb_provider: consumer stb (advance %d units) and rmgui font "
           "(\"MMMM\" = %d px) coexist in one link; glyph cache and wrap "
           "contracts PASS\n", own_advance, measured);
    return 0;
}
