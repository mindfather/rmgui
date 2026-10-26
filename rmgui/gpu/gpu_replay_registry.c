#include "gpu_replay_internal.h"
#include "gpu_replay_fx_backdrop.h"
extern const replay_op_hooks_t rmgui__replay_invert_hooks, rmgui__replay_capture_hooks;

extern const replay_op_hooks_t rmgui__replay_gradient_hooks;
extern const replay_op_hooks_t rmgui__replay_rounded_hooks;
extern const replay_op_hooks_t rmgui__replay_layer_shadow_hooks;

/* The only opcode-to-family registration table. NULL is an explicit refusal. */
const replay_op_hooks_t *const rmgui__replay_op_table[RMGUI_CMD_COUNT] = {
    [RMGUI_CMD_REPLACE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_RECT] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_PIXEL] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_HLINE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_VLINE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_OUTLINE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_ROUNDED] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_LINE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_VGRAD] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_AA_DISC] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_AA_RING] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_AA_LINE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_AA_POLYGON] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_BLIT] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_BLIT_SCALED] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_BLIT_STRETCH] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_BLIT_FILTERED] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_BLIT_MASKED] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_BLIT_SHAPED] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_NINE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_TILE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_GLYPH] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_LAYER] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_COMPOSITE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_INVERT] = &rmgui__replay_invert_hooks,
    [RMGUI_CMD_CAPTURE] = &rmgui__replay_capture_hooks,
    [RMGUI_CMD_GRADIENT_LINEAR] = &rmgui__replay_gradient_hooks,
    [RMGUI_CMD_GRADIENT_RADIAL] = &rmgui__replay_gradient_hooks,
    [RMGUI_CMD_STROKE_ROUNDED] = &rmgui__replay_rounded_hooks,
    [RMGUI_CMD_GLOW_ROUNDED] = &rmgui__replay_rounded_hooks,
    [RMGUI_CMD_FRAME_SHADOW] = &rmgui__replay_rounded_hooks,
    [RMGUI_CMD_LAYER_SHADOW] = &rmgui__replay_layer_shadow_hooks,
    [RMGUI_CMD_BACKDROP_RADIAL] = &rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_BACKDROP_NOISE] = &rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_BACKDROP_TILE] = &rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_EMBOSS] = &rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_PARTICLES] = &rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_MASK_FILL] = &rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_NINE_SHADE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_TILE_SHADE] = &rmgui__replay_core_hooks,
    [RMGUI_CMD_AA_ELLIPSE] = NULL,
    [RMGUI_CMD_IMAGE_BLUR] = NULL,
    [RMGUI_CMD_BACKDROP_BLUR] = NULL
};

const char *const rmgui__replay_op_names[RMGUI_CMD_COUNT] = {
    "REPLACE", "RECT", "PIXEL", "HLINE", "VLINE", "OUTLINE", "ROUNDED", "LINE",
    "VGRAD", "AA_DISC", "AA_RING", "AA_LINE", "AA_POLYGON", "BLIT", "BLIT_SCALED",
    "BLIT_STRETCH", "BLIT_FILTERED", "BLIT_MASKED", "BLIT_SHAPED", "NINE", "TILE",
    "GLYPH", "LAYER", "COMPOSITE", "GRADIENT_LINEAR", "GRADIENT_RADIAL",
    "STROKE_ROUNDED", "GLOW_ROUNDED", "FRAME_SHADOW", "LAYER_SHADOW",
    "BACKDROP_RADIAL", "BACKDROP_NOISE", "BACKDROP_TILE", "EMBOSS", "PARTICLES",
    "MASK_FILL", "INVERT", "CAPTURE", "NINE_SHADE", "TILE_SHADE", "AA_ELLIPSE",
    "IMAGE_BLUR", "BACKDROP_BLUR"
};
