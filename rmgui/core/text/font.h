#ifndef RMGUI_FONT_H
#define RMGUI_FONT_H

#include "fb.h"
#include "geom.h"
#include <stddef.h>
#include <stdint.h>

#define RMGUI_FONT_BYTES                                                   \
    (sizeof(void *) == 8 ? (_Alignof(max_align_t) > 8 ? 25120u : 25112u)  \
                         : 20960u)

typedef union {
    max_align_t alignment;
    unsigned char bytes[RMGUI_FONT_BYTES];
} rmgui_font_t;

#define RMGUI_FONT_METRICS_PAIRS 1024u
#define RMGUI_FONT_METRICS_PROBES 16u
#define RMGUI_FONT_METRICS_TOKENS 256u
typedef struct rmgui_font_metrics {
    const rmgui_font_t *font;
    const rmgui_font_t *cached_font;
    const unsigned char *face_data;
    int font_px;
    struct { unsigned token; int next, advance; unsigned valid; }
        pairs[RMGUI_FONT_METRICS_PAIRS];
    struct { unsigned codepoint, token; }
        tokens[RMGUI_FONT_METRICS_TOKENS];
} rmgui_font_metrics_t;
void rmgui_font_metrics_init(rmgui_font_metrics_t *metrics,
                              const rmgui_font_t *font);
int rmgui_font_metrics_measure_layout(const void *metrics, const char *text,
    int font_px, int max_w, int *out_w, int *out_h);
int rmgui_font_metrics_measure_prefix(const void *metrics, const char *text,
    size_t length, size_t start, size_t end, int font_px, void *cursor,
    int *out_w, int *out_h);

typedef struct {
    int ascent;     /* ascender above baseline, positive font units */
    int descent;    /* descender below baseline, negative font units */
    int (*advance)(void *user, uint32_t codepoint);
    int (*kern)(void *user, uint32_t left_cp, uint32_t right_cp);
    int (*glyph_box)(void *user, uint32_t codepoint, int pixel_height,
                     int *x0, int *y0, int *x1, int *y1);
    int (*render)(void *user, uint32_t codepoint, int pixel_height,
                  unsigned char *out, int width, int height, int stride);
} rmgui_font_provider_t;

int rmgui_font_init(rmgui_font_t *font, const unsigned char *ttf,
                    size_t length);
int rmgui_font_init_provider(rmgui_font_t *font,
                             const rmgui_font_provider_t *provider,
                             void *user);
void rmgui_font_fini(rmgui_font_t *font);
uint64_t rmgui_font_dropped_glyphs(const rmgui_font_t *font);

typedef const rmgui_fb_t *(*rmgui_font_image_fn)(void *user, uint32_t codepoint, int font_px);
void rmgui_font_set_images(rmgui_font_t *font, rmgui_font_image_fn image, void *user);

int rmgui_font_covers(const rmgui_font_t *font, uint32_t codepoint, int font_px);

uint32_t rmgui_font_glyph_index(const rmgui_font_t *font, uint32_t codepoint);
int rmgui_font_vmetrics(const rmgui_font_t *font, int *ascent, int *descent,
                        int *line_gap);
float rmgui_font_scale_for_pixel_height(const rmgui_font_t *font,
                                        float pixel_height);
int rmgui_font_glyph_hmetrics(const rmgui_font_t *font, uint32_t glyph,
                              int *advance, int *left_bearing);
int rmgui_font_glyph_kern(const rmgui_font_t *font, uint32_t left,
                          uint32_t right);
int rmgui_font_glyph_box(const rmgui_font_t *font, uint32_t glyph, float scale,
                         int *x0, int *y0, int *x1, int *y1);
size_t rmgui_font_glyph_scratch_bytes(const rmgui_font_t *font, uint32_t glyph,
                                      float scale);
int rmgui_font_glyph_render(const rmgui_font_t *font, uint32_t glyph,
                            float scale, unsigned char *out, int width,
                            int height, int stride, void *scratch,
                            size_t scratch_bytes);

int rmgui_font_measure(const rmgui_font_t *font, const char *text,
                       size_t length, int font_px);
int rmgui_font_line_height(int font_px);
size_t rmgui_font_fit(const rmgui_font_t *font, const char *text,
                      size_t length, int font_px, int max_w);

int rmgui_font_measure_layout(const void *font, const char *text, int font_px,
                              int max_w, int *out_w, int *out_h);
int rmgui_font_measure_prefix(const void *font, const char *text,
                              size_t length, size_t start, size_t end,
                              int font_px, void *cursor, int *out_w,
                              int *out_h);

void rmgui_font_draw(rmgui_font_t *font, rmgui_fb_t *fb, rmgui_rect_t clip,
                     int x, int y, const char *text, size_t length,
                     int font_px, rmgui_color_t color);

void rmgui_font_draw_with_metrics(rmgui_font_t *font,
    rmgui_font_metrics_t *metrics, rmgui_fb_t *fb, rmgui_rect_t clip,
    int x, int y, const char *text, size_t length, int font_px,
    rmgui_color_t color);

#endif /* RMGUI_FONT_H */
