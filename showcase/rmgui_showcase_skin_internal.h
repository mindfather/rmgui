#ifndef RMGUI_SHOWCASE_SKIN_INTERNAL_H
#define RMGUI_SHOWCASE_SKIN_INTERNAL_H

#include "rmgui_showcase_internal.h"

enum {
    SK_BEVEL = 1, SK_FLAT, SK_RETRO, SK_EXPERIENCE, SK_LION, SK_REMIX, SK_GLOBAL_COUNT
};
#define GH RMGUI_STYLE_STATE_HOVER
#define GP RMGUI_STYLE_STATE_PRESSED
#define GF RMGUI_STYLE_STATE_FOCUSED
#define GD RMGUI_STYLE_STATE_DISABLED
#define GS RMGUI_STYLE_STATE_SELECTED
#define GA RMGUI_STYLE_STATE_DEFAULT
#define GI RMGUI_STYLE_STATE_INACTIVE
#define G_ALL (GH | GP | GF | GD | GS | GA)

/* Material colours are derived only from scheme roles, never fixed RGB.
 * base/panel use PANEL, surface uses RAISED, shadow uses BORDER_STRONG;
 * foreground/muted use TEXT/TEXT_MUTED; decorative string/number hues use
 * the scheme's Base16 base0b/base09. Blends preserve these dependencies. */
typedef struct {
    rmgui_color_t base, surface, panel, border, shadow, background;
    rmgui_color_t foreground, muted, accent, focus;
    rmgui_color_t decorative_string, decorative_number;
} sk_material_palette_t;

typedef enum {
    SK_ART_CONTENT, SK_ART_MATERIAL, SK_ART_ROLE_ART
} sk_art_policy_t;

/* Immutable sheet key. All palette roles participate, not only ACCENT.
 * Borrowed only during construction; published pixels never mutate in place. */
typedef struct {
    int skin;
    sk_material_palette_t palette;
    uint64_t generation;
} sk_art_context_t;

/* Current sheet-construction context, or NULL outside a build. No allocation. */
const sk_art_context_t *sk_art_context_current(void);
/* Classify content versus role-derived material/art, without colour exemptions. */
sk_art_policy_t sk_art_policy(int skin, const rmgui_skin_t *entry);
/* Derive the complete material palette from a valid scheme snapshot.
 * Output is unchanged on invalid input; returns 0/-1. No allocation. */
int sk_material_palette(const rmgui_style_snapshot_t *style,
                         sk_material_palette_t *out);
/* Prepare and bind art for a validated candidate before publishing the style.
 * Rebuild once when a referenced role-derived palette tuple changes. Returns 0
 * or -1 with the prior style, bindings and sheets usable and error filled.
 * Success retires recording/native borrows and clears sprite caches before
 * releasing old sheets, then publishes generation. No mutation during paint. */
int skins_prepare_candidate(const rmgui_style_snapshot_t *candidate,
                            char *error, size_t error_cap);
/* Read-only published art key for skin, or NULL when no sheet is installed.
 * Borrow ends at successful candidate/skin installation or shutdown. */
const sk_art_context_t *skins_art_context(int skin);
/* Atomically install built-in declarations and their candidate scheme.
 * Success publishes the style and skin; failure preserves both. */
int skins_select_candidate(int skin, const rmgui_style_snapshot_t *candidate);
/* Bake the existing settled Earth mesh into a contained square atlas cell.
 * Cold preparation may allocate mesh scratch; paint never calls this. */
int taskbar_globe_bake(rmgui_fb_t *destination, rmgui_rect_t rect);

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
extern const sk_global_style_t sk_style_remix;

/* Borrow the global remix preview binding. Begin prepares the same declarations
 * and atlas as global selection; end retires the preview borrow. Returns 0/-1. */
int skins_remix_preview_begin(void);
void skins_remix_preview_end(void);
const rmgui_skin_binding_t *skins_remix_preview_binding(void);
/* Cycle accent/focus/text-muted from the active scheme for all remix art.
 * Failure preserves the palette and prior bindings. */
int skins_remix_palette_cycle(void);
const char *skins_remix_palette_name(void);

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
