#ifndef RMGUI_SHOWCASE_SKINS_H
#define RMGUI_SHOWCASE_SKINS_H

#include <rmgui/rmgui.h>

/* Install an indexed global skin without changing layout or scheme.
 * Role-derived material atlases rebuild transactionally on palette changes. */
int install_skin(int skin);
/* Prepare imported declarations and their snapshot atomically. Missing external
 * sheets stay declared and unbound until registered. Return 0/-1. */
int skins_import_candidate(const rmgui_style_snapshot_t *candidate,
                           const rmgui_skin_set_t *declarations);
/* Unbind the host before releasing every owned global atlas. */
void skins_shutdown(void);

#endif
