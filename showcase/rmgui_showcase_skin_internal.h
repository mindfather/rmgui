#ifndef RMGUI_SHOWCASE_SKIN_INTERNAL_H
#define RMGUI_SHOWCASE_SKIN_INTERNAL_H

#include "rmgui_showcase_internal.h"

enum {
    SK_BEVEL = 1, SK_FLAT, SK_RETRO, SK_EXPERIENCE, SK_LION, SK_GLOBAL_COUNT
};
#define GH RMGUI_STYLE_STATE_HOVER
#define GP RMGUI_STYLE_STATE_PRESSED
#define GF RMGUI_STYLE_STATE_FOCUSED
#define GD RMGUI_STYLE_STATE_DISABLED
#define GS RMGUI_STYLE_STATE_SELECTED
#define GA RMGUI_STYLE_STATE_DEFAULT
#define GI RMGUI_STYLE_STATE_INACTIVE
#define G_ALL (GH | GP | GF | GD | GS | GA)

typedef struct {
    uint8_t width, height, radius, border, thumb, caption, tile;
    void (*paint)(int skin, rmgui_fb_t *fb, const rmgui_skin_t *entry);
    void (*configure)(rmgui_skin_t *entry, int *width, int *height, int *ix, int *iy);
} sk_global_style_t;

extern const sk_global_style_t sk_style_bevel_classic;
extern const sk_global_style_t sk_style_flat_hairline;
extern const sk_global_style_t sk_style_pixel_retro;
extern const sk_global_style_t sk_style_experience;
extern const sk_global_style_t sk_style_lion;

int sk_px(int logical, int tier);
int sk_clamp(int value, int lo, int hi);
void sk_put(rmgui_fb_t *fb, int x, int y, rmgui_color_t color);
rmgui_color_t sk_grey(int value, int alpha);
int sk_global_glyph(unsigned part);
int sk_global_arrow(unsigned part);
int sk_global_caption(unsigned part);
int sk_global_radius(int skin, const rmgui_skin_t *entry, int width, int height);
int sk_global_cover(int skin, int x, int y, int width, int height, int radius, int top_only);
/* Map black/white art to two active scheme roles; preserves source alpha. */
void sk_role_ramp(rmgui_skin_t *entry, unsigned low_role, unsigned high_role);
/* Three stops: shade/face/highlight. Edge roles are ordered by active luminance. */
void sk_role_bevel(rmgui_skin_t *entry, unsigned edge_a, unsigned face, unsigned edge_b);
void sk_global_draw_glyph(int skin, rmgui_fb_t *fb, const rmgui_skin_t *entry);
void sk_global_draw_arrow(int skin, rmgui_fb_t *fb, const rmgui_skin_t *entry);

#endif
