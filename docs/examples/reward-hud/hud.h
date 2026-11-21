#ifndef HUD_H
#define HUD_H

#include <rmgui/button.h>
#include <rmgui/focus.h>
#include <rmgui/recipe.h>
#include <rmgui/tracks.h>

#define HUD_N 3
#define HUD_NODES (HUD_N + 3)
#define HUD_PARTICLES 48
#define HUD_WIDTH 600
#define HUD_HEIGHT 300
#define HUD_MIN_WIDTH 490
#define HUD_MAX_WIDTH 960
#define HUD_MAX_HEIGHT 520

enum { HUD_CHARGE = RMGUI_TRACK_USER, HUD_ZOOM_0, HUD_SHIFT_0 = HUD_ZOOM_0 + HUD_N };
#define HUD_ZOOM(item) (HUD_ZOOM_0 + (item))
#define HUD_SHIFT(item) (HUD_SHIFT_0 + (item))

typedef struct {
    rmgui_layout_t layout;
    size_t root, row, cards[HUD_N], meter;
    rmgui_button_t buttons[HUD_N];
    int scale, theme, reduced, focus, window_focus, equipped, score, locked;
    rmgui_rect_t view, dirty;
    rmgui_tracks_t tracks;
    rmgui_track_t slots[HUD_N + 1];
    rmgui_track_event_t events[HUD_N + 1];
    size_t playing[HUD_N + 1];
    rmgui_motion_rng_t rng;
    rmgui_particle_t particles[HUD_PARTICLES];
    int particles_live;
    uint8_t next_burst_edge[HUD_N];
} hud_t;

typedef struct {
    const rmgui_recipe_t *card;
    rmgui_color_t backdrop, panel, rule, ink, muted, accent, warn;
} hud_face_t;

typedef struct {
    const char *label;
    int points, ms, amplitude;
} hud_item_t;

static inline rmgui_rect_t hud_rect(const hud_t *h, size_t node)
{
    return rmgui_layout_snapshot_node(&h->layout, node)->rect;
}

/* Shared paint and damage bounds for the confetti layer. */
static inline rmgui_rect_t hud_burst_rect(const hud_t *h)
{
    rmgui_rect_t row = hud_rect(h, h->row);
    int margin = 44 * h->scale;
    return (rmgui_rect_t){0, row.y - margin, h->view.w, row.h + 2 * margin};
}

extern const hud_face_t hud_faces[2];
extern const hud_item_t hud_items[HUD_N];

int hud_init(hud_t *hud, rmgui_layout_storage_t *storage, int scale,
             uint32_t seed);
int hud_resize(hud_t *hud, int width, int height);
int hud_input(hud_t *hud, rmgui_input_t event);
int hud_options(hud_t *hud, int theme, int reduced);
int hud_running(const hud_t *hud);
int hud_advance(hud_t *hud, uint32_t ms);
int hud_paint(const hud_t *hud, rmgui_fb_t *fb, rmgui_font_t *font,
              rmgui_rect_t clip);

int hud_replay(hud_t *hud, rmgui_font_t *font, const char *trace,
               const char *frames);
#ifdef HUD_WINDOW
int hud_window(hud_t *hud, rmgui_font_t *font);
#endif
#endif
