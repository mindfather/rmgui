#ifndef RMGUI_SKIN_BUILTIN_INTERNAL_H
#define RMGUI_SKIN_BUILTIN_INTERNAL_H

#include "skin_builtin.h"
#include "skin_art_internal.h"

typedef struct {
    sk_material_palette_t palette;
    uint8_t *scratch;
} rmgui__skin_build_t;

typedef struct {
    sk_global_style_t geometry;
    int (*paint)(const rmgui__skin_build_t *, int, rmgui_fb_t *, const rmgui_skin_t *);
} rmgui__skin_style_t;

extern const rmgui__skin_style_t rmgui__skin_experience;
extern const rmgui__skin_style_t rmgui__skin_lion;
extern const rmgui__skin_style_t rmgui__skin_flat_hairline;
extern const rmgui__skin_style_t rmgui__skin_remix;

int rmgui__skin_material(rmgui_fb_t *, rmgui_rect_t,
    const sk_material_palette_t *, const sk_material_spec_t *, sk_material_id_t);

#define RMGUI__SKIN_MATERIAL(name, id) \
static inline int rmgui__skin_##name(rmgui_fb_t *fb, rmgui_rect_t rect, \
    const sk_material_palette_t *palette, const sk_material_spec_t *spec) \
{ return rmgui__skin_material(fb, rect, palette, spec, id); }
RMGUI__SKIN_MATERIAL(metal, SK_MATERIAL_METAL)
RMGUI__SKIN_MATERIAL(glass, SK_MATERIAL_GLASS)
RMGUI__SKIN_MATERIAL(gel, SK_MATERIAL_GEL)
RMGUI__SKIN_MATERIAL(pinstripe, SK_MATERIAL_PINSTRIPE)
RMGUI__SKIN_MATERIAL(aqua_capsule, SK_MATERIAL_AQUA_CAPSULE)
#undef RMGUI__SKIN_MATERIAL
#endif
