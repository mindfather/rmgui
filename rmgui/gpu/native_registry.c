#include "native_internal.h"

/* Missing native families are declared capabilities, not no-op renderers.
 * Core records the command/opcode before calling this function and never
 * reaches encode/upload/consume for a refused stream. */
rmgui_replay_result_t rmgui__native_unimplemented(rmgui__native_context_t *context)
{
    (void)context;
    return RMGUI_REPLAY_REFUSED;
}

#define REFUSE(name) { name, rmgui__native_unimplemented, rmgui__native_unimplemented }
#define SOLID(name) { name, rmgui__native_solid_preflight, rmgui__native_solid_encode }
#define TEXT(name) { name, rmgui__native_text_preflight, rmgui__native_text_encode }
#define FIELD(name) { name, rmgui__native_gradient_preflight, rmgui__native_gradient_encode }
const rmgui__native_op_hooks_t rmgui__native_op_table[RMGUI_NATIVE_OPCODE_CAPACITY] = {
    SOLID("REPLACE"), SOLID("RECT"), SOLID("PIXEL"), SOLID("HLINE"),
    SOLID("VLINE"), SOLID("OUTLINE"), SOLID("ROUNDED"), REFUSE("LINE"),
    FIELD("VGRAD"), REFUSE("AA_DISC"), REFUSE("AA_RING"), REFUSE("AA_LINE"),
    REFUSE("AA_POLYGON"), REFUSE("BLIT"), REFUSE("BLIT_SCALED"),
    REFUSE("BLIT_STRETCH"), REFUSE("BLIT_FILTERED"), REFUSE("BLIT_MASKED"),
    REFUSE("BLIT_SHAPED"), REFUSE("NINE"), REFUSE("TILE"), TEXT("GLYPH"),
    REFUSE("LAYER"), REFUSE("COMPOSITE"), FIELD("GRADIENT_LINEAR"),
    FIELD("GRADIENT_RADIAL"), REFUSE("STROKE_ROUNDED"), REFUSE("GLOW_ROUNDED"),
    REFUSE("FRAME_SHADOW"), REFUSE("LAYER_SHADOW"), FIELD("BACKDROP_RADIAL"),
    FIELD("BACKDROP_NOISE"), REFUSE("BACKDROP_TILE"), REFUSE("EMBOSS"),
    REFUSE("PARTICLES"), REFUSE("MASK_FILL"), SOLID("INVERT"), REFUSE("CAPTURE"),
    REFUSE("NINE_SHADE"), REFUSE("TILE_SHADE"), REFUSE("AA_ELLIPSE"),
    REFUSE("IMAGE_BLUR"), REFUSE("BACKDROP_BLUR")
};
#undef REFUSE
#undef SOLID
#undef TEXT
#undef FIELD
_Static_assert((unsigned)RMGUI_CMD_COUNT <= RMGUI_NATIVE_OPCODE_CAPACITY, "registry extension required");
