#ifndef RMGUI_A11Y_MODELS_INTERNAL_H
#define RMGUI_A11Y_MODELS_INTERNAL_H
#include "a11y.h"
/* Dispatch a validated, enabled virtual model binding; 1 means unsupported. */
int rmgui__a11y_model_action(const rmgui_a11y_binding_t *,
    const rmgui_a11y_action_t *, rmgui_input_result_t *);
#endif
