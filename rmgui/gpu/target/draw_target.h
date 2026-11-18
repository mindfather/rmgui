/* Explicit, bounded paint destinations. CPU framebuffers retain their RGBA8 contract. */
#ifndef RMGUI_DRAW_TARGET_H
#define RMGUI_DRAW_TARGET_H

#include "draw.h"
#include "image_fill.h"
#include "layer.h"
#include "gradient.h"
#include "rounded.h"
#include "backdrop.h"
#include "emboss.h"
#include "particle.h"

/* Override explicitly for packaged builds; default preserves debug diagnostics. */
#ifndef RMGUI_VERIFY_PINNED_SOURCES
#ifdef NDEBUG
#define RMGUI_VERIFY_PINNED_SOURCES 0
#else
#define RMGUI_VERIFY_PINNED_SOURCES 1
#endif
#endif

/* First failure wins; finish reports it once, then returns STATE until discard. */
typedef enum {
    RMGUI_TARGET_OK, RMGUI_TARGET_CAPACITY, RMGUI_TARGET_REFUSED,
    RMGUI_TARGET_RESOURCE_CHANGED, RMGUI_TARGET_STATE, RMGUI_TARGET_INVALID
} rmgui_target_status_t;

/* Primitive argument semantics are exactly those of the named CPU function.
 * CPU replay must be byte-identical to the corresponding CPU painters for
 * the same initial destination, immutable sources, arguments and clipping.
 * Opcode values 0..23 and their command/payload layouts are fixed; extensions
 * append values without changing them. COUNT is not a replayable command.
 * REPLACE is verbatim RGBA; RECT/PIXEL/HLINE/VLINE/OUTLINE/LINE are straight
 * OVER; VGRAD is opaque replace. AA uses Q16 positions, 1/256-pixel rounding,
 * 16x16 sample coverage and OVER/ADD from draw.h. BLIT variants preserve
 * fb.h sampling, clipping, copy-versus-over and tint rules. NINE/TILE preserve
 * image_fill.h's integer sampling and straight OVER. GLYPH is cached A8 OVER.
 * LAYER is layer.h premultiplied OVER with the complete recorded transform.
 * Every rectangle is in destination device pixels; clipping never rebases it.
 */
typedef enum {
    RMGUI_CMD_REPLACE, RMGUI_CMD_RECT, RMGUI_CMD_PIXEL, RMGUI_CMD_HLINE,
    RMGUI_CMD_VLINE, RMGUI_CMD_OUTLINE, RMGUI_CMD_ROUNDED, RMGUI_CMD_LINE,
    RMGUI_CMD_VGRAD, RMGUI_CMD_AA_DISC, RMGUI_CMD_AA_RING, RMGUI_CMD_AA_LINE,
    RMGUI_CMD_AA_POLYGON, RMGUI_CMD_BLIT, RMGUI_CMD_BLIT_SCALED,
    RMGUI_CMD_BLIT_STRETCH, RMGUI_CMD_BLIT_FILTERED, RMGUI_CMD_BLIT_MASKED,
    RMGUI_CMD_BLIT_SHAPED, RMGUI_CMD_NINE, RMGUI_CMD_TILE, RMGUI_CMD_GLYPH,
    RMGUI_CMD_LAYER, RMGUI_CMD_COMPOSITE,
    RMGUI_CMD_GRADIENT_LINEAR = 24, RMGUI_CMD_GRADIENT_RADIAL,
    RMGUI_CMD_STROKE_ROUNDED, RMGUI_CMD_GLOW_ROUNDED,
    RMGUI_CMD_FRAME_SHADOW, RMGUI_CMD_LAYER_SHADOW,
    RMGUI_CMD_BACKDROP_RADIAL, RMGUI_CMD_BACKDROP_NOISE,
    RMGUI_CMD_BACKDROP_TILE, RMGUI_CMD_EMBOSS, RMGUI_CMD_PARTICLES,
    RMGUI_CMD_MASK_FILL, RMGUI_CMD_INVERT, RMGUI_CMD_CAPTURE,
    RMGUI_CMD_NINE_SHADE, RMGUI_CMD_TILE_SHADE,
    RMGUI_CMD_AA_ELLIPSE = 40,
    RMGUI_CMD_IMAGE_BLUR = 41, RMGUI_CMD_BACKDROP_BLUR = 42,
    RMGUI_CMD_PATH_FILL = 43, RMGUI_CMD_PATH_STROKE,
    RMGUI_CMD_CONIC_GRADIENT, RMGUI_CMD_FILL_ROUNDED_CORNERS,
    RMGUI_CMD_RECT_BORDER, RMGUI_CMD_NINE_FILTERED, RMGUI_CMD_TILE_FILTERED,
    RMGUI_CMD_COUNT
} rmgui_target_op_t;

/* Exactly 64 bytes. resource is a stream-local resource index; data contains
 * value arguments or a payload offset, never a borrowed scratch pointer.
 * flags holds AA blend mode in bit 0 and AA line cap in bit 1.
 */
typedef struct {
    uint16_t op, flags;
    uint32_t resource;
    rmgui_rect_t rect, clip;
    unsigned char data[24];
} rmgui_draw_command_t;

/* Resource ownership: PINNED_RGBA/MASK headers and bytes must stay immutable
 * and alive through submit/discard. SNAPSHOT and GLYPH bytes live in payload.
 * Glyph identity is (monotonic face generation, glyph index, pixel size),
 * captured once; a reused font address never aliases an earlier face.
 * SUBSTREAM and its caller-owned storage remain alive through parent submit.
 * Debug builds (without NDEBUG) hash pinned pixels to detect mutation. In
 * release builds rmgui__target_pinned_hash checks no pixels: this is a public
 * release contract, not merely an optimization. Freed storage is never valid.
 * Generation-stamped sources promise unchanged bytes for an unchanged stamp;
 * mutation without a generation bump is deliberately undetected in release.
 */
typedef enum {
    RMGUI_RESOURCE_PINNED_RGBA, RMGUI_RESOURCE_PINNED_MASK,
    RMGUI_RESOURCE_SNAPSHOT_RGBA, RMGUI_RESOURCE_GLYPH,
    RMGUI_RESOURCE_SUBSTREAM,
    RMGUI_RESOURCE_CAPTURE_RGBA
} rmgui_resource_kind_t;

/* Caller-owned stable source identity and revision. Both values must be nonzero.
 * Never reuse an identity/generation pair for different bytes or dimensions,
 * even after storage is freed. Advance generation before recording changed
 * pixels; use a fresh identity if generation would wrap. Keep the stamp and
 * source header immutable and alive through submit/discard.
 */
typedef struct {
    uint64_t identity, generation;
} rmgui_source_stamp_t;

struct rmgui_draw_stream;
/* Caller-owned resource entry; release clears every pointer on success/error.
 * identity is a face generation for GLYPH, original pixel-address bits for
 * PINNED_RGBA/MASK, and zero for snapshots/substreams. */
/* CAPTURE_RGBA with offset SIZE_MAX imports the identical framebuffer captured
 * by an ancestor before the command consuming this scope. The imported framebuffer
 * must have exactly one producing capture in the whole tree. Imports are read-only;
 * their producer and every intervening scope must remain alive through submit. */
typedef struct {
    rmgui_resource_kind_t kind;
    uint64_t identity;
    const void *borrowed;
    size_t offset, bytes;
    uint64_t hash;
    int width, height, stride;
    int glyph, pixel_size, xoff, yoff;
    const rmgui_source_stamp_t *stamp;
    uint64_t source_identity, generation;
} rmgui_draw_resource_t;

/* Caller supplies all storage before painting. No allocation or growth occurs.
 * On any failure no prefix may replay. finish seals; submit checks the entire
 * stream before drawing and consumes it. discard cancels resources and resets
 * storage for an explicit retry. No damage/generation counter is owned here.
 */
typedef struct rmgui_draw_stream {
    rmgui_draw_command_t *commands;
    size_t command_capacity, command_count;
    unsigned char *payload;
    size_t payload_capacity, payload_bytes;
    rmgui_draw_resource_t *resources;
    size_t resource_capacity, resource_count;
    size_t glyph_placements;
    rmgui_target_status_t status;
    const char *operation;
    unsigned phase;
    int width, height;
} rmgui_draw_stream_t;

/* Tagged destination: a record target has no framebuffer or pixel pointer. */
typedef struct {
    enum { RMGUI_TARGET_CPU, RMGUI_TARGET_RECORD } kind;
    int width, height;
    union { rmgui_fb_t *cpu; rmgui_draw_stream_t *record; } destination;
} rmgui_target_t;

/* Wrap a valid CPU framebuffer, preserving all existing primitive semantics. */
rmgui_target_t rmgui_target_cpu(rmgui_fb_t *fb);
/* Bind empty caller-owned bounded storage to an extent. Submit requires the
 * same destination dimensions; mismatches reject atomically with INVALID. */
rmgui_target_t rmgui_target_record(rmgui_draw_stream_t *stream, int width, int height);
/* Latch an explicit unsupported operation; CPU targets are unchanged.
 * operation must refer to static-lifetime text retained through discard. */
void rmgui_target_refuse(rmgui_target_t *target, const char *operation);
/* Seal once and report the first failure; error releases resources. */
rmgui_target_status_t rmgui_target_finish(rmgui_draw_stream_t *stream);
/* Cancel every resource and reset counts/status for explicit retry. */
void rmgui_target_discard(rmgui_draw_stream_t *stream);
/* Validate all resources, commands and replay destinations before any writes;
 * replay once and release resources. Invalid commands return INVALID.
 * scratch is caller-owned replay-only RGBA storage for nested layers; its
 * capacity must hold the sum of simultaneously active layer surface bytes
 * and 64*64*4 bytes for each simultaneously active shadowed scope.
 * It must not overlap destination pixels, immutable stream storage or pinned
 * sources. Destination overlap is rejected with INVALID before any writes.
 */
rmgui_target_status_t rmgui_target_submit(rmgui_draw_stream_t *stream,
    rmgui_fb_t *destination, void *scratch, size_t scratch_capacity);
/* Append a value command; returns NULL and latches capacity/state on failure. */
rmgui_draw_command_t *rmgui_target_command(rmgui_target_t *target, rmgui_target_op_t op);
/* Reserve aligned payload; SIZE_MAX on exhaustion. alignment is a power of 2. */
size_t rmgui_target_payload(rmgui_target_t *target, const void *bytes,
    size_t size, size_t alignment);
/* Pin a caller source, or snapshot transient RGBA bytes; UINT32_MAX on error. */
uint32_t rmgui_target_source(rmgui_target_t *target, const rmgui_fb_t *source, int snapshot);
/* Declare a generation-stamped pin before any painter first uses this source.
 * Existing *_to painters (including image/composite/mask/effects) reuse this
 * resource. Registration consumes one ordinary resource slot; no allocation.
 * NULL/zero stamps, conflicting re-registration, or registration after an
 * unstamped first use latch INVALID. Equal registration is idempotent.
 * Native residency retains the stamp only in the caller-configured bounded
 * image/mask slots; eviction causes one rehash/upload when next encountered.
 * NDEBUG native frames compare stamps without reading unchanged source bytes.
 * Debug frames retain full content checks, including unannounced mutations.
 */
uint32_t rmgui_target_source_stamped(rmgui_target_t *, const rmgui_fb_t *,
    const rmgui_source_stamp_t *);
uint32_t rmgui_target_mask_stamped(rmgui_target_t *, const rmgui_mask_t *,
    const rmgui_source_stamp_t *);
/* Capture unique strided A8 coverage immediately; no cache pointer is retained. */
uint32_t rmgui_target_glyph(rmgui_target_t *target, uint64_t face_generation, int glyph,
    int pixel_size, const unsigned char *coverage, int width, int height,
    int stride, int xoff, int yoff);

/* Verbatim clear over the target extent; failure latches for RECORD. */
void rmgui_fb_clear_to(rmgui_target_t *, rmgui_color_t);
/* Verbatim clipped fill, matching rmgui_fb_fill_rect. */
void rmgui_fb_fill_rect_to(rmgui_target_t *, rmgui_rect_t, rmgui_color_t);
/* Straight-over pixel, matching rmgui_draw_pixel. */
void rmgui_draw_pixel_to(rmgui_target_t *, int, int, rmgui_color_t);
/* Straight-over horizontal run, matching rmgui_draw_hline. */
void rmgui_draw_hline_to(rmgui_target_t *, int, int, int, rmgui_color_t);
/* Straight-over vertical run, matching rmgui_draw_vline. */
void rmgui_draw_vline_to(rmgui_target_t *, int, int, int, rmgui_color_t);
/* Straight-over outline with draw.h corner ownership. */
void rmgui_draw_rect_to(rmgui_target_t *, rmgui_rect_t, rmgui_color_t);
/* Straight-over clipped fill, matching rmgui_draw_fill_rect. */
void rmgui_draw_fill_rect_to(rmgui_target_t *, rmgui_rect_t, rmgui_color_t);
/* Integer-isqrt rounded fill, matching rmgui_draw_fill_rounded. */
void rmgui_draw_fill_rounded_to(rmgui_target_t *, rmgui_rect_t, int, rmgui_color_t);
/* Inclusive Bresenham line with draw.h half-toward-start rounding. */
void rmgui_draw_line_to(rmgui_target_t *, int, int, int, int, rmgui_color_t);
/* Opaque vertical gradient; RECORD snapshots the stop array before return. */
void rmgui_draw_vgrad_to(rmgui_target_t *, rmgui_rect_t, const rmgui_draw_vgrad_stop_t *, int);
/* Opaque raised bevel with draw.h edge ownership. */
void rmgui_draw_bevel_raised_to(rmgui_target_t *, rmgui_rect_t, rmgui_color_t, rmgui_color_t);
/* Opaque recessed bevel with draw.h edge ownership. */
void rmgui_draw_bevel_recessed_to(rmgui_target_t *, rmgui_rect_t, rmgui_color_t, rmgui_color_t);
/* Q16 disc, explicit clip and draw.h 16x16 coverage; OVER or ADD. */
void rmgui_draw_aa_disc_to(rmgui_target_t *, rmgui_rect_t, rmgui_draw_point_t, int32_t, rmgui_color_t, rmgui_draw_mode_t);
/* Q16 ring, explicit clip and draw.h 16x16 coverage; OVER or ADD. */
void rmgui_draw_aa_ring_to(rmgui_target_t *, rmgui_rect_t, rmgui_draw_point_t, int32_t, int32_t, rmgui_color_t, rmgui_draw_mode_t);
/* Q16 thick line with draw.h cap/coverage rules; OVER or ADD. */
void rmgui_draw_aa_line_to(rmgui_target_t *, rmgui_rect_t, rmgui_draw_point_t, rmgui_draw_point_t, int32_t, rmgui_draw_cap_t, rmgui_color_t, rmgui_draw_mode_t);
/* Q16 convex polygon; RECORD snapshots points before returning. */
void rmgui_draw_aa_polygon_to(rmgui_target_t *, rmgui_rect_t, const rmgui_draw_point_t *, int, rmgui_color_t, rmgui_draw_mode_t);
/* General contours; RECORD snapshots vertices, never caller intersections.
 * Submit scratch supplies intersections. Return 0 or -1, latching failures. */
int rmgui_draw_aa_contours_to(rmgui_target_t *, rmgui_rect_t,
    const rmgui_draw_vertex_t *, size_t, rmgui_draw_fill_rule_t,
    rmgui_color_t, rmgui_draw_mode_t, rmgui_draw_crossing_t *, size_t);
/* Verbatim copy; RECORD pins the source through submit/discard. */
void rmgui_fb_blit_to(rmgui_target_t *, const rmgui_fb_t *, int, int);
/* Integer magnified copy with fb.h sampling and source pinning. */
void rmgui_fb_blit_scaled_to(rmgui_target_t *, const rmgui_fb_t *, int, int, int);
/* Corner-anchored nearest copy with fb.h sampling and source pinning. */
void rmgui_fb_blit_stretch_to(rmgui_target_t *, const rmgui_fb_t *, rmgui_rect_t);
/* Filtered copy with fb.h alpha-weighted sampling and source pinning. */
void rmgui_fb_blit_filtered_to(rmgui_target_t *, const rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t, rmgui_rect_t);
/* Filtered tinted OVER through rounded coverage, matching fb.h. */
void rmgui_fb_blit_masked_to(rmgui_target_t *, const rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t, rmgui_rect_t, rmgui_rect_t, int, rmgui_color_t);
/* Filtered tinted OVER through an A8 shape; pins source and shape. */
void rmgui_fb_blit_shaped_to(rmgui_target_t *, const rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t, rmgui_rect_t, const rmgui_mask_t *, rmgui_color_t);
/* Nine-region OVER matching image_fill.h; snapshot patch, pin sheet.
 * Return 0 or -1; bounded-record failures also latch on the stream. */
int rmgui_draw_nine_patch_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t, const rmgui_fb_t *, rmgui_rect_t, const rmgui_nine_patch_t *, int, rmgui_color_t);
/* Repeated OVER matching image_fill.h; pin sheet. Return 0 or -1,
 * with bounded-record failures also latched on the stream. */
int rmgui_draw_tile_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t, const rmgui_fb_t *, rmgui_rect_t, int, int, int, rmgui_color_t);

/* Mask/radius payload for BLIT_MASKED; offsets are stream-relative. */
typedef struct { rmgui_rect_t mask; int radius; } rmgui_target_mask_args_t;
/* Nine-patch value payload with integer scale percent. */
typedef struct { rmgui_nine_patch_t patch; int scale; } rmgui_target_nine_args_t;
/* Tile value payload with surface-space origin and scale percent. */
typedef struct { int origin_x, origin_y, scale; } rmgui_target_tile_args_t;
/* Layer value payload preserves every transform component. */
typedef struct { rmgui_layer_transform_t transform; } rmgui_target_layer_args_t;

/* data is copied with memcpy into these layouts; no pointer casts or alignment
 * assumptions apply. rect carries requested destination geometry, not clipped
 * bounds. Basic.color is straight RGBA. PIXEL uses rect.x/y. HLINE and
 * VLINE both store origin in rect.x/y and length in rect.w (rect.h unused).
 * LINE uses rect x,y,w,h as x0,y0,x1,y1. ROUNDED uses values[0] as radius.
 * REPLACE/RECT/OUTLINE use rect unchanged. VGRAD/POLYGON use array
 * offset/count (stops or points); polygon also uses array.color and flags.
 * AA_DISC: from=centre,width=radius; AA_RING: from=centre,width=outer,
 * to.x_q16=inner; AA_LINE: from,to,width; AA_ELLIPSE: from=centre,
 * to={rx,ry},width=0. All AA use color, mode/cap flags.
 * BLIT/BLIT_SCALED use rect.x/y, scaled extra holds the signed scale bits.
 * STRETCH uses rect. FILTERED/MASKED/SHAPED/NINE/TILE use blit.src and clip.
 * MASKED extra is mask/radius payload offset, SHAPED extra is mask resource,
 * NINE/TILE extra is the corresponding payload offset; tint is straight RGBA.
 * GLYPH uses basic.color and rect.x/y as coverage origin.
 * LAYER uses array.offset for transform payload and SUBSTREAM resource.
 * COMPOSITE uses blit.extra for target_composite.h's value payload. Its
 * source is immutable RGBA or a sealed SUBSTREAM rendered on transparent
 * black; the latter is sampled as straight RGBA by the same image kernel.
 * Child reads are isolated and its storage remains acquired until consume.
 */
typedef struct { rmgui_color_t color; int values[5]; } rmgui_target_basic_args_t;
/* Array payload reference and optional polygon color. */
typedef struct { uint32_t offset; int count; rmgui_color_t color; } rmgui_target_array_args_t;
/* AA shape values in Q16 device pixels; see the command map above. */
typedef struct { rmgui_draw_point_t from, to; int32_t width; rmgui_color_t color; } rmgui_target_aa_args_t;
/* Source rectangle, tint and opcode-dependent extra value. */
typedef struct { rmgui_rect_t src; rmgui_color_t tint; uint32_t extra; } rmgui_target_blit_args_t;
/* PATH_FILL/PATH_STROKE share this data[24] layout. offset names count
 * aligned rmgui_draw_vertex_t values; rule is a rmgui_draw_fill_rule_t.
 * flags is OVER/ADD, resource is UINT32_MAX, clip never rebases geometry.
 * Replay needs count crossings plus alignment padding in submit scratch. */
typedef struct {
    uint32_t offset, rule;
    uint64_t count;
    rmgui_color_t color;
    uint32_t reserved; /* Must be zero. */
} rmgui_target_contour_args_t;

/* Maximum active layer scopes, including the root. Cycles and deeper trees
 * fail before any destination write. LAYER is a first-class scope: its
 * SUBSTREAM starts on transparent black, reads only its own destination and
 * explicit ancestor capture imports, then composites into its parent with
 * transform and opacity. The child remains sealed and immutable until parent
 * submit/discard; scopes may nest to this bound. */
#define RMGUI_TARGET_LAYER_DEPTH_MAX 32

/* Extension opcodes use array.offset for the corresponding value payload.
 * All typed payloads and arrays are aligned to _Alignof(the element type),
 * owned by the stream's caller, and checked completely before replay.
 * All offsets are bytes from payload; no payload contains a host pointer.
 * GRADIENT_LINEAR/RADIAL: gradient_args; flags bit 0 is OVER/ADD.
 * STROKE/GLOW_ROUNDED: rounded_args; flags bit 0 is OVER/ADD.
 * FRAME_SHADOW: shadow_args; rect is the inset/offset silhouette.
 * LAYER_SHADOW: layer_shadow_args and SUBSTREAM resource, with the same
 * scope semantics as LAYER; the shadow is composited below that scope.
 * Flag bit 0 denotes an empty child: only the shadow is evaluated, with no
 * child surface allocation or transparent-pixel composition. The empty
 * SUBSTREAM is still acquired, validated and released normally.
 * BACKDROP_RADIAL/NOISE: backdrop_args, palette_offset names 256 colors.
 * BACKDROP_TILE: backdrop_tile_args, RGBA resource; flags bit 0 OVER/ADD.
 * EMBOSS: emboss_args, resource is A8 mask.
 * PARTICLES: particles_args, pool_offset names count particle values.
 * MASK_FILL: basic.color, resource is A8 mask, rect is mask mapping.
 * INVERT: rect intersect clip, bitwise complement of RGB; alpha unchanged.
 * CAPTURE: rect is the source region; resource is a caller-owned writable
 * RGBA framebuffer of exactly rect.w by rect.h. Out-of-destination pixels
 * become transparent black. Capture is ordered and available only to later
 * commands and descendant scopes consumed by later commands; output must not
 * alias any storage, source or destination except explicit read-only imports.
 * Record-mode page diagnostics must evaluate isolated CPU fixtures, not read
 * an unfinished recorded frame.
 *
 * Destination reads: all OVER/ADD commands read the covered destination
 * (including backdrops, masks, emboss, particles, rounded strokes/glows,
 * gradients, images, glyphs and layer composites). INVERT and CAPTURE
 * explicitly read existing pixels. REPLACE, VGRAD and copy BLIT variants
 * replace without reading destination. A GPU backend must preserve stream
 * order and insert a destination-read barrier for INVERT/CAPTURE and any
 * blend or glass implementation that samples an attachment rather than
 * fixed-function blending. Glass/crack underlays are captured resources,
 * not implicit reads across scope boundaries. Arbitrary hosted GL callbacks
 * cannot be recorded; hosted mesh/orb surfaces must be supplied as immutable
 * RGBA resources and recorded with COMPOSITE.
 * Image-button frames, chart bars/legends and patterns decompose into these
 * primitives; they introduce no additional stream opcode.
 * NINE_SHADE/TILE_SHADE preserve image_fill.h sampling with a luminance ramp:
 * blit.src identifies the source region, blit.extra references shade_args,
 * resource pins the sheet. Two stops interpolate low/high; three interpolate
 * low/middle/high at luminance 0/128/255. These commands read destination
 * through straight OVER and preserve rect-relative sampling under clipping.
 * CONIC_GRADIENT uses gradient_args: from is centre, to.x_q16 is the
 * signed Q16-turn start angle, to.y_q16 is zero; stop count is positive.
 * FILL_ROUNDED_CORNERS uses rounded_args with value zero.
 * RECT_BORDER uses border_args. Both use flags OVER/ADD, no resource.
 * NINE_FILTERED/TILE_FILTERED use the identical blit and value layouts as
 * NINE/TILE, preserving alpha-weighted bilinear sampling under clipping.
 */

/* Linear endpoints or radial centre/from and Q16 radii/to; stops_offset
 * refers to count rmgui_gradient_stop_t values, count in 1..16. */
typedef struct {
    rmgui_draw_point_t from, to;
    uint32_t stops_offset;
    int count;
} rmgui_target_gradient_args_t;
/* Per-corner radii, stroke width_q16 or glow blur in value, straight color. */
typedef struct {
    rmgui_corner_radii_t radii;
    int32_t value;
    rmgui_color_t color;
} rmgui_target_rounded_args_t;
/* Checked independent border side widths; flags selects OVER/ADD. */
typedef struct {
    rmgui_insets_t widths;
    rmgui_color_t color;
} rmgui_target_border_args_t;
/* CPU window-frame silhouette, uniform radius and blur in device pixels. */
typedef struct { int radius, blur; rmgui_color_t color; } rmgui_target_shadow_args_t;
/* Full transformed scope and its deterministic rounded-rect shadow. */
typedef struct {
    rmgui_layer_transform_t transform;
    rmgui_layer_shadow_t shadow;
} rmgui_target_layer_shadow_args_t;
/* Radial uses x/y/radius; noise uses seed/cell_log2/offset_x/offset_y. */
typedef struct {
    uint32_t palette_offset, seed;
    int x, y, radius, cell_log2, offset_x, offset_y;
} rmgui_target_backdrop_args_t;
/* Repeated premultiplied tile offsets and optional A8 mask resource index. */
typedef struct {
    int offset_x, offset_y;
    uint32_t shape_resource;
} rmgui_target_backdrop_tile_args_t;
/* Relief mask values; resource carries the immutable coverage mask. */
typedef struct {
    int depth_px;
    rmgui_emboss_direction_t direction;
    rmgui_emboss_relief_t relief;
    rmgui_color_t light, dark;
} rmgui_target_emboss_args_t;
/* Immutable particle state snapshot, deterministic fade and streak length. */
typedef struct {
    uint32_t pool_offset, count;
    rmgui_motion_ease_t fade;
    uint16_t streak_ms;
} rmgui_target_particles_args_t;

/* Shaded nine-patch/tile parameters, copied by value. stops is 2 or 3;
 * nine-patch uses patch, tile uses origin_x/y; scale is integer percent. */
typedef struct {
    rmgui_nine_patch_t patch;
    int scale, origin_x, origin_y, stops;
    rmgui_color_t low, middle, high;
} rmgui_target_shade_args_t;

/* Return a matching captured glyph resource or UINT32_MAX; no allocation. */
uint32_t rmgui_target_find_glyph(const rmgui_target_t *, uint64_t, int, int);
/* Record a pinned caller-owned coverage mask; UINT32_MAX on exhaustion. */
uint32_t rmgui_target_mask(rmgui_target_t *, const rmgui_mask_t *);

/* Capture the current destination region into caller-owned RGBA output.
 * output dimensions must equal source extent and remain fixed through
 * submit/discard. RECORD performs no immediate pixel writes or reads;
 * capture executes in stream order during submit and may feed later image
 * commands. Invalid geometry/alias/storage latches INVALID atomically. */
void rmgui_capture_to(rmgui_target_t *, rmgui_rect_t source, rmgui_fb_t *output);

#endif
