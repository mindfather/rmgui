#ifndef RMGUI_SKIN_INTERNAL_H
#define RMGUI_SKIN_INTERNAL_H

#include "skin.h"

/* For role-ramped titles only, select scheme TEXT/BACKGROUND by contrast
 * against the center source sample. Other titles return resolved text. */
rmgui_color_t rmgui__skin_title_ink(const rmgui_style_resolved_t *rs);

/* Select readable scheme TEXT/BACKGROUND over a present part's tinted center
 * sample. Missing art, disabled ink and transparent/omitted centers retain
 * resolved text. A resolved ink with equal or better contrast is preserved. */
rmgui_color_t rmgui__skin_label_ink(const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part,
    rmgui_style_states_t states);

#endif
