#ifndef RMGUI_NATIVE_FRAME_H
#define RMGUI_NATIVE_FRAME_H
#include "native_internal.h"

/* Family encoders reserve instances, fill the common 96-byte records, then
 * append their contiguous prefix here. Only adjacent equal keys merge; clip
 * and tint/opacity live in instances. Preflight/encode issue no sg calls.
 * CHEAP kinds: SOLID=0, ROUNDED=2, GLYPH=3, VGRAD=4,
 * FRAME_SHADOW=5, HSV=6. rect is x,y,w,h; clip is device left,top,right,bottom
 * except for VGRAD. GLYPH uv is atlas x,y,w,h in texels; ROUNDED p0.x is
 * clamped radius. VGRAD p0/clip/uv are RGB,row tuples, resource is stop
 * count (2 or 3). FRAME_SHADOW p0 is frame rect, uv.x is uniform clamped
 * radius, resource is support. HSV p0 and uv store split 32-bit sampling
 * offsets and extent; resource stores hue. p1 and parameter are unused.
 * GLYPH destination and atlas-texel extents are equal, including the gutter.
 * Glyph coverage multiplies tint alpha and uses the frame's independent
 * linear R8 atlas binding at view slot 0.
 * New programs add their stage blocks to native_programs.glsl and create all
 * blend pipelines in backend_create, never during encode or consume. */
enum { RMGUI_NATIVE_QUAD_SOLID=0, RMGUI_NATIVE_QUAD_ROUNDED_ALIASED=1,
    RMGUI_NATIVE_QUAD_ROUNDED=2, RMGUI_NATIVE_QUAD_GLYPH=3, RMGUI_NATIVE_QUAD_VGRAD=4,
    RMGUI_NATIVE_QUAD_FRAME_SHADOW=5, RMGUI_NATIVE_QUAD_HSV=6 };
rmgui_native_result_t rmgui__native_batch_append(rmgui__native_context_t *,
    const rmgui__native_run_key_t *, size_t first, size_t count, uint32_t classes);
rmgui_native_result_t rmgui__native_backend_upload(rmgui_native_t *);
void rmgui__native_backend_draw(rmgui_native_t *, const rmgui__native_pass_t *);
/* Draw synchronously into a valid attachment at pass width/height, discarding
 * prior contents. Call outside a pass; draw must not begin/end passes.
 * Records the binding, full-pass scissor and caller's uploaded byte count. */
void rmgui__native_frame_offscreen(rmgui_native_t *, sg_view attachment,
    const rmgui__native_pass_t *, const rmgui__native_run_t *,
    void (*draw)(rmgui_native_t *, const rmgui__native_pass_t *, const rmgui__native_run_t *),
    size_t upload_bytes);
#endif
