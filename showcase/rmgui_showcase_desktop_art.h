#ifndef RMGUI_SHOWCASE_DESKTOP_ART_H
#define RMGUI_SHOWCASE_DESKTOP_ART_H

#include "rmgui_showcase_skin_internal.h"

/* Stable local identities shared by proxies, Dock, taskbar and menus. */
typedef enum {
    DESKTOP_ICON_FINDER, DESKTOP_ICON_DISK, DESKTOP_ICON_DOCUMENTS,
    DESKTOP_ICON_PICTURES, DESKTOP_ICON_MUSIC, DESKTOP_ICON_COMPUTER,
    DESKTOP_ICON_NETWORK, DESKTOP_ICON_MAIL, DESKTOP_ICON_BROWSER,
    DESKTOP_ICON_VOLUME, DESKTOP_ICON_NOTIFICATIONS, DESKTOP_ICON_DIAGNOSTICS,
    DESKTOP_ICON_SETTINGS, DESKTOP_ICON_USER, DESKTOP_ICON_TRASH,
    DESKTOP_ICON_COUNT
} desktop_icon_id_t;

/* Logical source sizes, painted independently at the selected device scale. */
typedef enum {
    DESKTOP_ICON_SIZE_16 = 16, DESKTOP_ICON_SIZE_24 = 24,
    DESKTOP_ICON_SIZE_32 = 32, DESKTOP_ICON_SIZE_48 = 48
} desktop_icon_size_t;
#define DESKTOP_ICON_SIZE_COUNT 4

typedef enum {
    DESKTOP_WALLPAPER_TIGER, DESKTOP_WALLPAPER_VISTA, DESKTOP_WALLPAPER_COUNT
} desktop_wallpaper_id_t;

typedef enum {
    DESKTOP_MASK_MAGNIFIER, DESKTOP_MASK_BACK, DESKTOP_MASK_FORWARD,
    DESKTOP_MASK_DISCLOSURE, DESKTOP_MASK_POWER, DESKTOP_MASK_COUNT
} desktop_mask_id_t;

/* Role-derived shell palette; content still uses exact BACKGROUND/TEXT. */
typedef enum {
    DESKTOP_CHROME_INK, DESKTOP_CHROME_INACTIVE_INK,
    DESKTOP_CHROME_LIGHT_INK, DESKTOP_CHROME_SHADOW,
    DESKTOP_CHROME_TOP, DESKTOP_CHROME_MIDDLE, DESKTOP_CHROME_BOTTOM,
    DESKTOP_CHROME_EDGE, DESKTOP_CHROME_HIGHLIGHT,
    DESKTOP_CHROME_NAV_TOP, DESKTOP_CHROME_NAV_MIDDLE, DESKTOP_CHROME_NAV_BOTTOM,
    DESKTOP_CHROME_ROLE_COUNT
} desktop_chrome_role_t;

/* One owned cache, borrowed read-only by a frame. All source rects are device
 * pixels in atlas; icon columns are 16/24/32/48, in that order. Wallpaper is
 * one fixed 2048x1024 procedural RGBA source (8 MiB), scaled by the consumer.
 * Icon and wallpaper colours derive from scheme roles and decorative Base16
 * hues. Miniature globe sources preserve the existing mesh identity; they are
 * cached presentations, not vector substitutes.
 * A successful prepare invalidates prior borrows only after recordings/native
 * image borrows and sprite-cache references have been retired. */
typedef struct {
    int skin, scale_percent;
    uint64_t generation;
    desktop_wallpaper_id_t wallpaper_id;
    const rmgui_fb_t *atlas;
    const rmgui_fb_t *wallpaper;
    rmgui_rect_t icons[DESKTOP_ICON_COUNT][DESKTOP_ICON_SIZE_COUNT];
    rmgui_rect_t masks[DESKTOP_MASK_COUNT][DESKTOP_ICON_SIZE_COUNT];
    rmgui_rect_t globe_menu, globe_orb; /* 16 and 36 logical px */
    rmgui_color_t chrome[DESKTOP_CHROME_ROLE_COUNT];
} desktop_art_t;

/* Prepare outside paint for SK_LION/SK_EXPERIENCE, positive scale and positive
 * desktop device dimensions and non-NULL role palette. Returns 0, or -1 with error and old cache intact.
 * Key is skin, scale and the complete role palette tuple; desktop dimensions
 * do not regenerate art. Wallpaper depends only on skin and palette.
 * Same key is allocation/generation-free. Build replacement before retirement;
 * consumers may not keep a borrow across successful key-changing prepare. */
int desktop_art_prepare(int skin, const sk_material_palette_t *palette,
                        int scale_percent, int desktop_width, int desktop_height,
                        char *error, size_t error_cap);
/* Borrow current cache, or NULL before successful preparation/after shutdown. */
const desktop_art_t *desktop_art_current(void);
/* Return source rect for a valid icon/size, or an empty rect for invalid input. */
rmgui_rect_t desktop_art_icon(const desktop_art_t *art, desktop_icon_id_t icon,
                              desktop_icon_size_t size);
/* Return cached mask source rect; invalid arguments produce an empty rect. */
rmgui_rect_t desktop_art_mask(const desktop_art_t *art, desktop_mask_id_t mask,
                              desktop_icon_size_t size);
/* Release all surfaces after consumer borrows are retired; repeatable. */
void desktop_art_shutdown(void);

/* Shared materials: any skin may select any generator. Period identity comes
 * from structure, never fixed RGB or a library per-skin exception. */
typedef enum {
    DESKTOP_MATERIAL_METAL, DESKTOP_MATERIAL_GLASS, DESKTOP_MATERIAL_GEL,
    DESKTOP_MATERIAL_PINSTRIPE, DESKTOP_MATERIAL_AQUA_CAPSULE,
    DESKTOP_MATERIAL_COUNT
} desktop_material_id_t;

#define DESKTOP_MATERIAL_CORNER_TL 0x01u
#define DESKTOP_MATERIAL_CORNER_TR 0x02u
#define DESKTOP_MATERIAL_CORNER_BL 0x04u
#define DESKTOP_MATERIAL_CORNER_BR 0x08u
#define DESKTOP_MATERIAL_CORNERS_ALL 0x0fu

/* Device-pixel geometry; scale_percent > 0, radius/border >= 0, pitch > 0.
 * phase is a common frame-local texture origin, shared by title/toolbar/status.
 * vertical selects the long axis of capsule/gel art. State selection affects
 * structure and role blends, never introduces an independent colour palette. */
typedef struct {
    int scale_percent, phase_x, phase_y;
    int radius_px, border_px, pitch_px;
    rmgui_style_states_t states;
    uint8_t rounded_corners, vertical;
} desktop_material_spec_t;

/* Bake into a contained, nonempty device-pixel dst of a mutable construction
 * surface. All arguments are required. Return 0, or -1 without modifying pixels
 * for invalid geometry/input. Deterministic, no allocation; all colours derive
 * from palette roles. Published atlases never call these during frame paint.
 * Use existing atlas/sprite cache only: key by material id, complete role tuple,
 * size, scale and structural parameters (including phase modulo pitch).
 * A changed scheme re-bakes once; steady frames only blit; first-switch native
 * budget <100 ms. These functions do not create a parallel cache. */
int desktop_material_metal(rmgui_fb_t *destination, rmgui_rect_t dst,
                            const sk_material_palette_t *palette,
                            const desktop_material_spec_t *spec);
int desktop_material_glass(rmgui_fb_t *destination, rmgui_rect_t dst,
                            const sk_material_palette_t *palette,
                            const desktop_material_spec_t *spec);
int desktop_material_gel(rmgui_fb_t *destination, rmgui_rect_t dst,
                          const sk_material_palette_t *palette,
                          const desktop_material_spec_t *spec);
int desktop_material_pinstripe(rmgui_fb_t *destination, rmgui_rect_t dst,
                                const sk_material_palette_t *palette,
                                const desktop_material_spec_t *spec);
int desktop_material_aqua_capsule(rmgui_fb_t *destination, rmgui_rect_t dst,
                                   const sk_material_palette_t *palette,
                                   const desktop_material_spec_t *spec);

_Static_assert(DESKTOP_ICON_SIZE_16 == 16 && DESKTOP_ICON_SIZE_24 == 24 &&
               DESKTOP_ICON_SIZE_32 == 32 && DESKTOP_ICON_SIZE_48 == 48,
               "desktop icon logical source sizes");

#endif
