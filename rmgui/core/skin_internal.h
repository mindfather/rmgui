#ifndef RMGUI_SKIN_INTERNAL_H
#define RMGUI_SKIN_INTERNAL_H

#include "skin.h"

/* For role-ramped titles only, select scheme TEXT/BACKGROUND by contrast
 * against the center source sample. Other titles return resolved text. */
rmgui_color_t rmgui__skin_title_ink(const rmgui_style_resolved_t *rs);

#endif
