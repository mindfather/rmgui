#ifndef RMGUI_TARGET_NATIVE_EFFECTS_H
#define RMGUI_TARGET_NATIVE_EFFECTS_H

#include "draw_target.h"

/* An immutable image, or a same-kind isolated child target. RECORD acquires
 * and seals a child on success, with the lifetime/consumption rules of
 * rmgui_fb_composite_stream_to. CPU reads the child's framebuffer immediately.
 * Both image and child bytes are interpreted as straight RGBA, exactly as
 * COMPOSITE; accumulated child RGB is not implicitly unpremultiplied.
 * Exactly the member selected by kind must be non-NULL. */
typedef struct {
    enum { RMGUI_COMPOSITE_IMAGE, RMGUI_COMPOSITE_SUBSTREAM } kind;
    union { const rmgui_fb_t *image; rmgui_target_t *stream; } value;
} rmgui_composite_source_t;

/* Gaussian and final composite parameters. source_rect must be nonempty and
 * contained in the source (current isolated scope for backdrop). sigma is
 * finite, nonnegative device pixels; support is ceil(3*sigma). Sampling clamps
 * to source_rect, not the whole image. The normalized symmetric discrete
 * kernel exp(-k*k/(2*sigma*sigma)), -support<=k<=support, is applied horizontally
 * then vertically to encoded premultiplied RGB and alpha, without intermediate
 * byte quantization. Final straight RGBA bytes round half up; zero alpha has
 * zero RGB. sigma=0 copies source bytes, including hidden RGB, exactly.
 * Final output uses nearest floor(i*S/D) mapping, straight OVER and COMPOSITE's
 * tint, rounded mask and optional A8 shape rules, applied once after blur.
 * Thus sigma=0 is an exact kernel copy, not a replacement blend mode. Clip
 * never rebases mapping. rect/clip/mask/shape_rect extents must be nonnegative;
 * radius must be nonnegative. NULL shape means no A8 mask. */
typedef struct {
    rmgui_rect_t source_rect, rect, clip, mask, shape_rect;
    float sigma;
    int radius;
    const rmgui_mask_t *shape;
    rmgui_color_t tint;
} rmgui_blur_desc_t;

/* IMAGE_BLUR/BACKDROP_BLUR use existing blit.src/tint/extra and rect/clip.
 * extra points to this aligned value payload. resource is an immutable RGBA
 * or SUBSTREAM for IMAGE_BLUR, UINT32_MAX for BACKDROP_BLUR. shape_resource
 * UINT32_MAX means no mask, otherwise it indexes a pinned A8 resource.
 * support must equal ceil(3*sigma); flags must be zero. Command size is unchanged.
 * Exact GPU replay refuses these new opcodes before uploads/draws. */
typedef struct {
    rmgui_rect_t mask, shape_rect;
    int radius;
    uint32_t shape_resource;
    float sigma;
    uint32_t support;
} rmgui_target_blur_args_t;

/* Required CPU work bytes for a nonempty width*height ROI: sigma=0 needs 4*N;
 * otherwise N*(4+4*sizeof(double)) + sizeof(double)*(ceil(3*sigma)+1). SIZE_MAX
 * means invalid dimensions, sigma/support overflow or size overflow. No alignment required.
 * Scratch must be disjoint from destination/source pixels and headers, shape
 * bytes/header, descriptor and target. No allocation or retained scratch. */
size_t rmgui_blur_scratch_size(int width, int height, float sigma);

/* Blur an immutable image or isolated child, then composite. CPU uses caller
 * scratch; RECORD ignores scratch and acquires immutable resources instead.
 * Returns 0 on success, -1 on invalid input/capacity/record failure. A failure
 * never changes destination pixels; RECORD latches refusal/capacity and no
 * prefix can replay. A failed record may seal, but never acquires, a child.
 * Replay scratch needs child surface bytes plus the maximum (not sum) of
 * child nested scratch and blur work bytes; without a child, only blur work. */
int rmgui_image_blur_to(rmgui_target_t *target,
    const rmgui_composite_source_t *source, const rmgui_blur_desc_t *desc,
    void *scratch, size_t scratch_capacity);

/* Snapshot source_rect from the current destination at this painter-order
 * position, blur and composite. Never reads across an isolated scope. CPU
 * uses caller scratch; RECORD uses submit scratch. Return/failure, mapping,
 * mask and ownership rules are identical to rmgui_image_blur_to. */
int rmgui_backdrop_blur_to(rmgui_target_t *target,
    const rmgui_blur_desc_t *desc, void *scratch, size_t scratch_capacity);

/* Private descriptor validator: returns nonzero for contained ROI, supported
 * sigma and valid extents/mask header. Does not write or validate storage aliasing. */
int rmgui__blur_valid(int width, int height, const rmgui_blur_desc_t *desc);
/* Private allocation-free CPU oracle. Returns 0 on success, -1 before writes
 * on invalid descriptors, storage overlap or insufficient caller scratch. */
int rmgui__blur_cpu(rmgui_fb_t *destination, const rmgui_fb_t *source,
    const rmgui_blur_desc_t *desc, void *scratch, size_t capacity);
/* Private blur command validator; returns nonzero for valid payload/resources. */
int rmgui__target_blur_valid(const rmgui_draw_stream_t *, const rmgui_draw_command_t *);
/* Private work-byte requirement for a validated blur command; excludes child
 * surface/nested storage. Returns SIZE_MAX on overflow. */
size_t rmgui__target_blur_scratch(const rmgui_draw_stream_t *, const rmgui_draw_command_t *);
/* Private replay of a validated blur command with preflighted disjoint scratch.
 * Returns 0 on success, -1 on capacity or child replay failure. */
int rmgui__target_blur_replay(const rmgui_draw_stream_t *, const rmgui_draw_command_t *,
    rmgui_fb_t *, void *, size_t);

#endif
