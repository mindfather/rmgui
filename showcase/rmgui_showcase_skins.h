#ifndef RMGUI_SHOWCASE_SKINS_H
#define RMGUI_SHOWCASE_SKINS_H

#include <rmgui/rmgui.h>

/* Install an indexed global skin without changing layout or scheme.
 * Role-derived material atlases rebuild transactionally on palette changes. */
int install_skin(int skin);
/* Rebind imported built-in sheet names, generating missing sheets on demand;
 * return the matching selection index, or zero for other declarations. */
int skins_import_selection(void);
/* Unbind the host before releasing every owned global atlas. */
void skins_shutdown(void);

#endif
