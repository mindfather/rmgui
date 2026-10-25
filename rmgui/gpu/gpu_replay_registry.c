#include "gpu_replay_internal.h"

/* The only opcode-to-family registration table. NULL is an explicit refusal. */
const replay_op_hooks_t *const replay_op_table[RMGUI_CMD_COUNT] = {
    [RMGUI_CMD_REPLACE] = &replay_core_hooks,
    [RMGUI_CMD_RECT] = &replay_core_hooks,
    [RMGUI_CMD_PIXEL] = &replay_core_hooks,
    [RMGUI_CMD_HLINE] = &replay_core_hooks,
    [RMGUI_CMD_VLINE] = &replay_core_hooks,
    [RMGUI_CMD_OUTLINE] = &replay_core_hooks,
    [RMGUI_CMD_ROUNDED] = &replay_core_hooks,
    [RMGUI_CMD_LINE] = &replay_core_hooks,
    [RMGUI_CMD_VGRAD] = &replay_core_hooks,
    [RMGUI_CMD_AA_DISC] = &replay_core_hooks,
    [RMGUI_CMD_AA_RING] = &replay_core_hooks,
    [RMGUI_CMD_AA_LINE] = &replay_core_hooks,
    [RMGUI_CMD_AA_POLYGON] = &replay_core_hooks,
    [RMGUI_CMD_BLIT] = &replay_core_hooks,
    [RMGUI_CMD_BLIT_SCALED] = &replay_core_hooks,
    [RMGUI_CMD_BLIT_STRETCH] = &replay_core_hooks,
    [RMGUI_CMD_BLIT_FILTERED] = &replay_core_hooks,
    [RMGUI_CMD_BLIT_MASKED] = &replay_core_hooks,
    [RMGUI_CMD_BLIT_SHAPED] = &replay_core_hooks,
    [RMGUI_CMD_NINE] = &replay_core_hooks,
    [RMGUI_CMD_TILE] = &replay_core_hooks,
    [RMGUI_CMD_GLYPH] = &replay_core_hooks,
    [RMGUI_CMD_LAYER] = &replay_core_hooks,
    [RMGUI_CMD_COMPOSITE] = &replay_core_hooks,
    [RMGUI_CMD_NINE_SHADE] = &replay_core_hooks,
    [RMGUI_CMD_TILE_SHADE] = &replay_core_hooks
};

const char *const replay_op_names[RMGUI_CMD_COUNT] = {
    "REPLACE", "RECT", "PIXEL", "HLINE", "VLINE", "OUTLINE", "ROUNDED", "LINE",
    "VGRAD", "AA_DISC", "AA_RING", "AA_LINE", "AA_POLYGON", "BLIT", "BLIT_SCALED",
    "BLIT_STRETCH", "BLIT_FILTERED", "BLIT_MASKED", "BLIT_SHAPED", "NINE", "TILE",
    "GLYPH", "LAYER", "COMPOSITE", "GRADIENT_LINEAR", "GRADIENT_RADIAL",
    "STROKE_ROUNDED", "GLOW_ROUNDED", "FRAME_SHADOW", "LAYER_SHADOW",
    "BACKDROP_RADIAL", "BACKDROP_NOISE", "BACKDROP_TILE", "EMBOSS", "PARTICLES",
    "MASK_FILL", "INVERT", "CAPTURE", "NINE_SHADE", "TILE_SHADE"
};
