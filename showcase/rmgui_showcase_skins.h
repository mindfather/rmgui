#ifndef RMGUI_SHOWCASE_SKINS_H
#define RMGUI_SHOWCASE_SKINS_H

#include <rmgui/rmgui.h>

#define SK_LOOKS 2

typedef struct {
    const char *name, *token, *tint_name[2];
    rmgui_color_t ink, muted, dim, mark, focus, accent[2];
    rmgui_color_t top, mid, bottom, edge, lit, shade;
    rmgui_color_t well_top, well_bottom, row;
    rmgui_color_t stripe_a, stripe_b, weave;
    int gloss, brush, hover_tone, select_tone;
} sk_look_t;

/* The exhibit's two authored palettes; independent of the global styles. */
extern const sk_look_t LOOKS[SK_LOOKS];

/* Allocate the exhibit's sheets and decode their common declarations. On
 * failure release any allocated sheets before returning -1 with diagnostic. */
int skins_exhibit_create(rmgui_fb_t sheets[SK_LOOKS], rmgui_skin_t *scratch,
                          rmgui_skin_set_t *set);
/* bevel-classic: Square two-edge 2px raised/sunken bevels. */
/* flat-hairline: Square 1px outlines and uniform flat interiors. */
/* pixel-retro: Hard stair corners, dither, chunky outlines, segmented fills. */
/* experience: Luna rounded-top frame, bottom-lit controls, segmented fills. */
/* lion: Aqua gel pills, sharp specular bands, traffic discs, pinstripes. */
/* Install an indexed global style, or remove declarations for zero, without
 * changing layout or the scheme. Identity caption/progress tints are fixed.
 * Atlases are lazy and unreferenced atlases are retired on successful switch. */
int install_skin(int skin);
/* Rebind imported built-in sheet names, generating missing sheets on demand;
 * return the matching selection index, or zero for other declarations. */
int skins_import_selection(void);
/* Unbind the host before releasing every owned global atlas. */
void skins_shutdown(void);

#endif
