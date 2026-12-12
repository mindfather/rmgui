#ifndef RMGUI_NATIVE_FRAME_H
#define RMGUI_NATIVE_FRAME_H
#include "native_internal.h"

/* Family encoders reserve instances, fill 48-byte simple quads or 96-byte
 * general records, then append. Only adjacent equal keys merge; clip and
 * tint/opacity live in instances. Preflight/encode issue no sg calls.
 * For SOLID, ROUNDED and GLYPH, rect is x,y,w,h, clip is left,top,right,bottom
 * and data is radius or glyph atlas origin. The remaining kinds preclip rect.
 * VGRAD clip.xyz are local rows, clip.w and data.xy are exact RGB24 integers.
 * FRAME_SHADOW clip is the frame rect, data is radius and support. HSV clip
 * and data store split 32-bit offsets and extent. The upper 16 bits of flags
 * hold stop count or hue; CHEAP does not require a sampler index.
 * GLYPH destination and atlas-texel extents are equal, including the gutter.
 * Glyph coverage multiplies tint alpha and uses the frame's independent
 * linear R8 atlas binding at view slot 0.
 * New programs add their stage blocks to native_programs.glsl and create all
 * blend pipelines in backend_create, never during encode or consume. */
enum { RMGUI_NATIVE_QUAD_SOLID=0, RMGUI_NATIVE_QUAD_ROUNDED_ALIASED=1,
    RMGUI_NATIVE_QUAD_ROUNDED=2, RMGUI_NATIVE_QUAD_GLYPH=3, RMGUI_NATIVE_QUAD_VGRAD=4,
    RMGUI_NATIVE_QUAD_FRAME_SHADOW=5, RMGUI_NATIVE_QUAD_HSV=6 };

/* PAINT leaves carried CHEAP quads untouched. Image flags: tag, two-bit
 * source, wide-UV bit, and parameter row (capacity <= INT_MAX / 16). */
#define RMGUI_NATIVE_PAINT_IMAGE UINT32_C(0x80000000)
#define RMGUI_NATIVE_PAINT_WIDE UINT32_C(0x10000000)
enum { RMGUI_NATIVE_PAINT_SOURCE_SHIFT=29, RMGUI_NATIVE_PAINT_ROW_MASK=0x0fffffff };
_Static_assert(RMGUI_NATIVE_PAINT_SOURCES==4,"paint source index fits two bits");

static inline rmgui__native_instance_t rmgui__native_expand_quad(rmgui__native_quad_t q)
{
    rmgui__native_instance_t v={.flags=q.flags,.tint=q.tint};
    for (unsigned i=0;i<4;++i) { v.rect[i]=q.rect[i]; v.clip[i]=q.clip[i]; }
    if ((q.flags&RMGUI_NATIVE_KIND_MASK)==RMGUI_NATIVE_QUAD_GLYPH) {
        v.uv[0]=q.data[0]; v.uv[1]=q.data[1];
        v.uv[2]=q.rect[2]; v.uv[3]=q.rect[3];
        v.resource=RMGUI_GPU_SLOT_GLYPH;
    } else v.p0[0]=q.data[0];
    return v;
}

enum { RMGUI_NATIVE_QUAD_EXTRA_SHIFT=16 };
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
