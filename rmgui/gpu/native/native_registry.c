#include "native_internal.h"
#include "native_effects.h"

#define SOLID(name) { name, rmgui__native_solid_preflight, rmgui__native_solid_encode }
#define TEXT(name) { name, rmgui__native_text_preflight, rmgui__native_text_encode }
#define FIELD(name) { name, rmgui__native_gradient_preflight, rmgui__native_gradient_encode }
#define IMAGE(name) { name, rmgui__native_image_preflight, rmgui__native_image_encode }
#define GEOMETRY(name) { name, rmgui__native_geometry_preflight, rmgui__native_geometry_encode }
#define EFFECTS(name) { name, rmgui__native_effects_preflight, rmgui__native_effects_encode }
#define LAYER(name) { name, rmgui__native_layer_preflight, rmgui__native_layer_encode }
#define BLUR(name) { name, rmgui__native_blur_preflight, rmgui__native_blur_encode }
static rmgui_native_result_t unsupported(rmgui__native_context_t *context)
{
    (void)context;
    return RMGUI_NATIVE_REFUSED;
}
#define UNSUPPORTED(name) { name, unsupported, unsupported }
const rmgui__native_op_hooks_t rmgui__native_op_table[RMGUI_NATIVE_OPCODE_CAPACITY] = {
    SOLID("REPLACE"), SOLID("RECT"), SOLID("PIXEL"), SOLID("HLINE"),
    SOLID("VLINE"), SOLID("OUTLINE"), SOLID("ROUNDED"), GEOMETRY("LINE"),
    FIELD("VGRAD"), GEOMETRY("AA_DISC"), GEOMETRY("AA_RING"), GEOMETRY("AA_LINE"),
    GEOMETRY("AA_POLYGON"), IMAGE("BLIT"), IMAGE("BLIT_SCALED"),
    IMAGE("BLIT_STRETCH"), IMAGE("BLIT_FILTERED"), IMAGE("BLIT_MASKED"),
    IMAGE("BLIT_SHAPED"), IMAGE("NINE"), IMAGE("TILE"), TEXT("GLYPH"),
    LAYER("LAYER"), IMAGE("COMPOSITE"), FIELD("GRADIENT_LINEAR"),
    FIELD("GRADIENT_RADIAL"), GEOMETRY("STROKE_ROUNDED"), GEOMETRY("GLOW_ROUNDED"),
    BLUR("FRAME_SHADOW"), LAYER("LAYER_SHADOW"), FIELD("BACKDROP_RADIAL"),
    FIELD("BACKDROP_NOISE"), EFFECTS("BACKDROP_TILE"), EFFECTS("EMBOSS"),
    EFFECTS("PARTICLES"), EFFECTS("MASK_FILL"), SOLID("INVERT"),
    { "CAPTURE", rmgui__native_capture_preflight, rmgui__native_capture_encode },
    IMAGE("NINE_SHADE"), IMAGE("TILE_SHADE"), GEOMETRY("AA_ELLIPSE"),
    BLUR("IMAGE_BLUR"), BLUR("BACKDROP_BLUR"),
    UNSUPPORTED("PATH_FILL"), UNSUPPORTED("PATH_STROKE"),
    UNSUPPORTED("CONIC_GRADIENT"), UNSUPPORTED("FILL_ROUNDED_CORNERS"),
    UNSUPPORTED("RECT_BORDER"), UNSUPPORTED("NINE_FILTERED"),
    UNSUPPORTED("TILE_FILTERED"), TEXT("GLYPH_RUN")
};
#undef SOLID
#undef TEXT
#undef FIELD
#undef IMAGE
#undef GEOMETRY
#undef EFFECTS
#undef LAYER
#undef BLUR
#undef UNSUPPORTED
_Static_assert((unsigned)RMGUI_CMD_COUNT <= RMGUI_NATIVE_OPCODE_CAPACITY, "registry extension required");
