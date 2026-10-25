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

/* The exhibit's two authored palettes; global skins use neutral versions. */
extern const sk_look_t LOOKS[SK_LOOKS];

/* Allocate the exhibit's sheets and decode their common declarations. On
 * failure release any allocated sheets before returning -1 with diagnostic. */
int skins_exhibit_create(rmgui_fb_t sheets[SK_LOOKS], rmgui_skin_t *scratch,
                          rmgui_skin_set_t *set);
/* Install the built-in skin indexed by the public name table, or remove
 * declarations for index zero. Preserve the style and registered sheets. */
int install_skin(int skin);
/* Rebind imported built-in sheet names, generating missing sheets on demand;
 * return the matching selection index, or zero for other declarations. */
int skins_import_selection(void);
/* Drop the host's binding before releasing its run-lifetime skin sheets. */
void skins_shutdown(void);

#endif
