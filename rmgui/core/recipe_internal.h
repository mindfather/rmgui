#ifndef RMGUI_RECIPE_INTERNAL_H
#define RMGUI_RECIPE_INTERNAL_H
#include "recipe.h"
const rmgui_recipe_t *rmgui__recipe_find(const rmgui_recipe_set_t *, unsigned,
    unsigned, rmgui_style_states_t);
rmgui_color_t rmgui__recipe_ink(const rmgui_recipe_t *,
    const rmgui_style_resolved_t *);
#endif
