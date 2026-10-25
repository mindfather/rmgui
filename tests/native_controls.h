#ifndef NATIVE_CONTROLS_H
#define NATIVE_CONTROLS_H
#include "native_fixtures.h"
/* Manufactured implementation faults, never transformations of gate results. */
typedef enum { NATIVE_SWAP_ORDER, NATIVE_WRONG_BLEND, NATIVE_NO_AA_DISC,
    NATIVE_NO_AA_RING, NATIVE_NO_AA_LINE, NATIVE_NO_AA_POLYGON,
    NATIVE_NO_AA_ROUNDED, NATIVE_REVERSE_GRADIENT, NATIVE_SHIFT_STOP,
    NATIVE_SHIFT_CLIP, NATIVE_SHIFT_UV, NATIVE_SHIFT_TILE,
    NATIVE_DROP_GLYPH, NATIVE_STALE_SLOT, NATIVE_WRONG_EPOCH,
    NATIVE_OMIT_APRON, NATIVE_OMIT_ISOLATION, NATIVE_OMIT_TEXTURE,
    NATIVE_FLIP_TEXTURE, NATIVE_CONTROL_COUNT } native_control;
/* Indexed fault names/target op classes. */
const char *native_control_name(native_control control);
native_class native_control_class(native_control control);
/* Render a fault into caller RGBA/A8 storage (at least fixture image size).
 * Returns zero if fault construction fails; no fixture bytes are changed. */
int native_control_apply(native_control control, const native_fixture *fixture,
    uint8_t *rgba, uint8_t *coverage);
/* Inject a declared bounded native stand-in into caller storage. */
void native_legal_standin(const native_fixture *fixture, uint8_t *rgba,
    uint8_t *coverage);
#endif
