/* layout.c — layout kernel initialization and its text measurement seams. */
#include "layout_internal.h"

#include <string.h>

void rmgui_layout_init(rmgui_layout_t *k) {
    memset(k, 0, sizeof(*k));
    k->next_generation = 1;
    k->next_window_id = 1;
    k->recovery_shell_operable = 1;
}

void rmgui_layout_set_text_measure(rmgui_layout_t *k, rmgui_text_measure_fn callback,
                                void *ud) {
    if (!k) return;
    k->measure_text = callback;
    k->measure_text_ud = ud;
}

void rmgui_layout_set_text_prefix_measure(
    rmgui_layout_t *k, rmgui_text_prefix_fn callback) {
    if (!k) return;
    k->measure_text_prefix = callback;
}
