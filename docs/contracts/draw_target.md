# draw_target.h contracts

Explicit, bounded paint destinations. CPU framebuffers retain their RGBA8 contract.

Override explicitly for packaged builds; default preserves debug diagnostics.

## `rmgui_target_status_t`

First failure wins; finish reports it once, then returns STATE until discard.

## `rmgui_target_op_t`

Primitive argument semantics are exactly those of the named CPU function.
CPU replay must be byte-identical to the corresponding CPU painters for
the same initial destination, immutable sources, arguments and clipping.
Opcode values 0..23 and their command/payload layouts are fixed; extensions
append values without changing them. COUNT is not a replayable command.
REPLACE is verbatim RGBA; RECT/PIXEL/HLINE/VLINE/OUTLINE/LINE are straight
OVER; VGRAD is opaque replace. AA uses Q16 positions, 1/256-pixel rounding,
16x16 sample coverage and OVER/ADD from draw.h. BLIT variants preserve
fb.h sampling, clipping, copy-versus-over and tint rules. NINE/TILE preserve
image_fill.h's integer sampling and straight OVER. GLYPH is cached A8 OVER.
GLYPH_RUN is GLYPH for each of its placements in order: data is a
rmgui_target_array_args_t whose offset and count name a non-empty array of
rmgui_target_glyph_t in payload, all drawn in one color under the command
clip; resource is UINT32_MAX and rect contains every placement's coverage
box. Text painters record one run per draw call, starting another every 128
placements.
LAYER is layer.h premultiplied OVER with the complete recorded transform.
Every rectangle is in destination device pixels; clipping never rebases it.

## `rmgui_draw_command_t`

Exactly 64 bytes. resource is a stream-local resource index; data contains
value arguments or a payload offset, never a borrowed scratch pointer.
flags holds AA blend mode in bit 0 and AA line cap in bit 1. ROUNDED flags
hold the recording target's rmgui_antialias_t.
The color picker's internal SV rectangle variant records an opaque plane
and its hue; clipping preserves the original sampling coordinates.

## `rmgui_resource_kind_t`

Resource ownership: PINNED_RGBA/MASK headers and bytes must stay immutable
and alive through submit/discard. SNAPSHOT and GLYPH bytes live in payload.
Glyph identity is (monotonic face generation, glyph index, pixel size),
captured once; a reused font address never aliases an earlier face.
SUBSTREAM and its caller-owned storage remain alive through parent submit.
Debug builds (without NDEBUG) hash pinned pixels to detect mutation. In
release builds rmgui__target_pinned_hash checks no pixels: this is a public
release contract, not merely an optimization. Freed storage is never valid.
Generation-stamped sources promise unchanged bytes for an unchanged stamp;
mutation without a generation bump is deliberately undetected in release.

## `rmgui_target_glyph_t`

One GLYPH_RUN placement: a GLYPH resource index of the same stream, whose
coverage is at least one pixel in each dimension, and the destination
position of its top-left coverage pixel. Placements whose coverage misses
the command clip, and glyphs without coverage, are omitted by the recorder.

## `rmgui_source_stamp_t`

Caller-owned stable source identity and revision. Both values must be nonzero.
Never reuse an identity/generation pair for different bytes or dimensions,
even after storage is freed. Advance generation before recording changed
pixels; use a fresh identity if generation would wrap. Keep the stamp and
source header immutable and alive through submit/discard.

Caller-owned resource entry; release clears every pointer on success/error.
identity is a face generation for GLYPH, original pixel-address bits for
PINNED_RGBA/MASK, and zero for snapshots/substreams.

## `rmgui_draw_resource_t`

CAPTURE_RGBA with offset SIZE_MAX imports the identical framebuffer captured
by an ancestor before the command consuming this scope. The imported framebuffer
must have exactly one producing capture in the whole tree. Imports are read-only;
their producer and every intervening scope must remain alive through submit.

## `rmgui_draw_stream_t`

Caller supplies all storage before painting. No allocation or growth occurs.
On any failure no prefix may replay. finish seals; submit checks the entire
stream before drawing and consumes it. discard cancels resources and resets
storage for an explicit retry. No damage/generation counter is owned here.

## `rmgui_antialias_t`

Edge treatment of the shape calls that do not name it:
rmgui_draw_fill_rounded_to and rmgui_draw_line_to. ON, the zero value and
default, anti-aliases them; OFF keeps their legacy binary pixels. CPU replay
and the native renderer follow the recorded value, so both draw the same
shape. AA_* calls always anti-alias; axis-aligned fills and outlines are
unaffected.

## `rmgui_target_t`

Tagged destination: a record target has no framebuffer or pixel pointer.
antialias is the application's choice; constructors leave it ON. Targets the
application derives for nested content start ON unless it copies the value.

## `rmgui_target_cpu`

Wrap a valid CPU framebuffer. With antialias OFF every primitive keeps its
named CPU function's pixels; ON changes only the calls rmgui_antialias_t
lists.

## `rmgui_target_record`

Bind empty caller-owned bounded storage to an extent. Submit requires the
same destination dimensions; mismatches reject atomically with INVALID.

## `rmgui_target_refuse`

Latch an explicit unsupported operation; CPU targets are unchanged.
operation must refer to static-lifetime text retained through discard.

## `rmgui_target_finish`

Seal once and report the first failure; error releases resources.

## `rmgui_target_discard`

Cancel every resource and reset counts/status for explicit retry.

## `rmgui_target_submit`

Validate all resources, commands and replay destinations before any writes;
replay once and release resources. Invalid commands return INVALID.
scratch is caller-owned replay-only RGBA storage for nested layers; its
capacity must hold the sum of simultaneously active layer surface bytes
and 64*64*4 bytes for each simultaneously active shadowed scope.
It must not overlap destination pixels, immutable stream storage or pinned
sources. Destination overlap is rejected with INVALID before any writes.

## `rmgui_target_command`

Append a value command; returns NULL and latches capacity/state on failure.

## `rmgui_target_payload`

Reserve aligned payload; SIZE_MAX on exhaustion. alignment is a power of 2.

## `rmgui_target_source`

Pin a caller source, or snapshot transient RGBA bytes; UINT32_MAX on error.

## `rmgui_target_source_stamped`

Declare a generation-stamped pin before any painter first uses this source.
Existing *_to painters (including image/composite/mask/effects) reuse this
resource. Registration consumes one ordinary resource slot; no allocation.
NULL/zero stamps, conflicting re-registration, or registration after an
unstamped first use latch INVALID. Equal registration is idempotent.
Native residency retains the stamp only in the caller-configured bounded
image/mask slots; eviction causes one rehash/upload when next encountered.
NDEBUG native frames compare stamps without reading unchanged source bytes.
Debug frames retain full content checks, including unannounced mutations.

## `rmgui_target_glyph`

Capture unique strided A8 coverage immediately; no cache pointer is retained.

## `rmgui_fb_clear_to`

Verbatim clear over the target extent; failure latches for RECORD.

## `rmgui_fb_fill_rect_to`

Verbatim clipped fill, matching rmgui_fb_fill_rect.

## `rmgui_draw_pixel_to`

Straight-over pixel, matching rmgui_draw_pixel.

## `rmgui_draw_hline_to`

Straight-over horizontal run, matching rmgui_draw_hline.

## `rmgui_draw_vline_to`

Straight-over vertical run, matching rmgui_draw_vline.

## `rmgui_draw_rect_to`

Straight-over outline with draw.h corner ownership.

## `rmgui_draw_fill_rect_to`

Straight-over clipped fill, matching rmgui_draw_fill_rect.

## `rmgui_draw_fill_rounded_to`

Integer-isqrt rounded fill, matching rmgui_draw_fill_rounded, when the
target's antialias is OFF. ON is the display anti-aliased fill: the radius
clamps to half the shorter edge, each corner arc is centred radius + 1/2 px
inside its corner, and a pixel whose centre lies past the arc centre on both
axes covers clamp(1/2 - (distance - radius), 0, 1); other pixels are whole.
Native renders the same arcs with its quad-derivative ramp width, so the
renderers agree except on the one-pixel ramp. The native renderer refuses OFF
fills whose clamped radius exceeds 46340.

## `rmgui_draw_line_to`

Inclusive Bresenham line with draw.h half-toward-start rounding when the
target's antialias is OFF. ON records AA_LINE: one pixel wide, butt caps,
between pixel centres extended half a pixel at each end; a point covers its
pixel. Endpoints beyond +/-32766 keep the Bresenham line.

## `rmgui_draw_vgrad_to`

Opaque vertical gradient; RECORD snapshots the stop array before return.

## `rmgui_draw_bevel_raised_to`

Opaque raised bevel with draw.h edge ownership.

## `rmgui_draw_bevel_recessed_to`

Opaque recessed bevel with draw.h edge ownership.

## `rmgui_draw_aa_disc_to`

Q16 disc, explicit clip and draw.h 16x16 coverage; OVER or ADD.

## `rmgui_draw_aa_ring_to`

Q16 ring, explicit clip and draw.h 16x16 coverage; OVER or ADD.

## `rmgui_draw_aa_line_to`

Q16 thick line with draw.h cap/coverage rules; OVER or ADD.

## `rmgui_draw_aa_polygon_to`

Q16 convex polygon; RECORD snapshots points before returning.

## `rmgui_draw_aa_contours_to`

General contours; RECORD snapshots vertices, never caller intersections.
Submit scratch supplies intersections. Return 0 or -1, latching failures.

## `rmgui_fb_blit_to`

Verbatim copy; RECORD pins the source through submit/discard.

## `rmgui_fb_blit_scaled_to`

Integer magnified copy with fb.h sampling and source pinning.

## `rmgui_fb_blit_stretch_to`

Corner-anchored nearest copy with fb.h sampling and source pinning.

## `rmgui_fb_blit_filtered_to`

Filtered copy with fb.h alpha-weighted sampling and source pinning.

## `rmgui_fb_blit_masked_to`

Filtered tinted OVER through rounded coverage, matching fb.h.

## `rmgui_fb_blit_shaped_to`

Filtered tinted OVER through an A8 shape; pins source and shape.

## `rmgui_draw_nine_patch_to`

Nine-region OVER matching image_fill.h; snapshot patch, pin sheet.
Return 0 or -1; bounded-record failures also latch on the stream.

## `rmgui_draw_tile_to`

Repeated OVER matching image_fill.h; pin sheet. Return 0 or -1,
with bounded-record failures also latched on the stream.

## `rmgui_target_mask_args_t`

Mask/radius payload for BLIT_MASKED; offsets are stream-relative.

## `rmgui_target_nine_args_t`

Nine-patch value payload with integer scale percent.

## `rmgui_target_tile_args_t`

Tile value payload with surface-space origin and scale percent.

## `rmgui_target_layer_args_t`

Layer value payload preserves every transform component.

## `rmgui_target_basic_args_t`

data is copied with memcpy into these layouts; no pointer casts or alignment
assumptions apply. rect carries requested destination geometry, not clipped
bounds. Basic.color is straight RGBA. PIXEL uses rect.x/y. HLINE and
VLINE both store origin in rect.x/y and length in rect.w (rect.h unused).
LINE uses rect x,y,w,h as x0,y0,x1,y1. ROUNDED uses values[0] as radius.
REPLACE/RECT/OUTLINE use rect unchanged. VGRAD/POLYGON use array
offset/count (stops or points); polygon also uses array.color and flags.
AA_DISC: from=centre,width=radius; AA_RING: from=centre,width=outer,
to.x_q16=inner; AA_LINE: from,to,width; AA_ELLIPSE: from=centre,
to={rx,ry},width=0. All AA use color, mode/cap flags.
BLIT/BLIT_SCALED use rect.x/y, scaled extra holds the signed scale bits.
STRETCH uses rect. FILTERED/MASKED/SHAPED/NINE/TILE use blit.src and clip.
MASKED extra is mask/radius payload offset, SHAPED extra is mask resource,
NINE/TILE extra is the corresponding payload offset; tint is straight RGBA.
GLYPH uses basic.color and rect.x/y as coverage origin.
LAYER uses array.offset for transform payload and SUBSTREAM resource.
COMPOSITE uses blit.extra for target_composite.h's value payload. Its
source is immutable RGBA or a sealed SUBSTREAM rendered on transparent
black; the latter is sampled as straight RGBA by the same image kernel.
Child reads are isolated and its storage remains acquired until consume.

## `rmgui_target_array_args_t`

Array payload reference and optional polygon color.

## `rmgui_target_aa_args_t`

AA shape values in Q16 device pixels; see the command map above.

## `rmgui_target_blit_args_t`

Source rectangle, tint and opcode-dependent extra value.

## `rmgui_target_contour_args_t`

PATH_FILL/PATH_STROKE share this data[24] layout. offset names count
aligned rmgui_draw_vertex_t values; rule is a rmgui_draw_fill_rule_t.
flags is OVER/ADD, resource is UINT32_MAX, clip never rebases geometry.
Replay needs count crossings plus alignment padding in submit scratch.

## `rmgui_target_contour_args_t.reserved`

Must be zero.

## `RMGUI_TARGET_LAYER_DEPTH_MAX`

Maximum active layer scopes, including the root. Cycles and deeper trees
fail before any destination write. LAYER is a first-class scope: its
SUBSTREAM starts on transparent black, reads only its own destination and
explicit ancestor capture imports, then composites into its parent with
transform and opacity. The child remains sealed and immutable until parent
submit/discard; scopes may nest to this bound.

Extension opcodes use array.offset for the corresponding value payload.
All typed payloads and arrays are aligned to _Alignof(the element type),
owned by the stream's caller, and checked completely before replay.
All offsets are bytes from payload; no payload contains a host pointer.
GRADIENT_LINEAR/RADIAL: gradient_args; flags bit 0 is OVER/ADD.
STROKE/GLOW_ROUNDED: rounded_args; flags bit 0 is OVER/ADD.
FRAME_SHADOW: shadow_args; rect is the inset/offset silhouette.
LAYER_SHADOW: layer_shadow_args and SUBSTREAM resource, with the same
scope semantics as LAYER; the shadow is composited below that scope.
Flag bit 0 denotes an empty child: only the shadow is evaluated, with no
child surface allocation or transparent-pixel composition. The empty
SUBSTREAM is still acquired, validated and released normally.
BACKDROP_RADIAL/NOISE: backdrop_args, palette_offset names 256 colors.
BACKDROP_TILE: backdrop_tile_args, RGBA resource; flags bit 0 OVER/ADD.
EMBOSS: emboss_args, resource is A8 mask.
PARTICLES: particles_args, pool_offset names count particle values.
MASK_FILL: basic.color, resource is A8 mask, rect is mask mapping.
INVERT: rect intersect clip, bitwise complement of RGB; alpha unchanged.
CAPTURE: rect is the source region; resource is a caller-owned writable
RGBA framebuffer of exactly rect.w by rect.h. Out-of-destination pixels
become transparent black. Capture is ordered and available only to later
commands and descendant scopes consumed by later commands; output must not
alias any storage, source or destination except explicit read-only imports.
Record-mode page diagnostics must evaluate isolated CPU fixtures, not read
an unfinished recorded frame.

Destination reads: all OVER/ADD commands read the covered destination
(including backdrops, masks, emboss, particles, rounded strokes/glows,
gradients, images, glyphs and layer composites). INVERT and CAPTURE
explicitly read existing pixels. REPLACE, VGRAD and copy BLIT variants
replace without reading destination. A GPU backend must preserve stream
order and insert a destination-read barrier for INVERT/CAPTURE and any
blend or glass implementation that samples an attachment rather than
fixed-function blending. Glass/crack underlays are captured resources,
not implicit reads across scope boundaries. Arbitrary hosted GL callbacks
cannot be recorded; hosted mesh/orb surfaces must be supplied as immutable
RGBA resources and recorded with COMPOSITE.
Image-button frames, chart bars/legends and patterns decompose into these
primitives; they introduce no additional stream opcode.
NINE_SHADE/TILE_SHADE preserve image_fill.h sampling with a luminance ramp:
blit.src identifies the source region, blit.extra references shade_args,
resource pins the sheet. Two stops interpolate low/high; three interpolate
low/middle/high at luminance 0/128/255. These commands read destination
through straight OVER and preserve rect-relative sampling under clipping.
CONIC_GRADIENT uses gradient_args: from is centre, to.x_q16 is the
signed Q16-turn start angle, to.y_q16 is zero; stop count is positive.
FILL_ROUNDED_CORNERS uses rounded_args with value zero.
RECT_BORDER uses border_args. Both use flags OVER/ADD, no resource.
NINE_FILTERED/TILE_FILTERED use the identical blit and value layouts as
NINE/TILE, preserving alpha-weighted bilinear sampling under clipping.

## `rmgui_target_gradient_args_t`

Linear endpoints or radial centre/from and Q16 radii/to; stops_offset
refers to count rmgui_gradient_stop_t values, count in 1..16.

## `rmgui_target_rounded_args_t`

Per-corner radii, stroke width_q16 or glow blur in value, straight color.

## `rmgui_target_border_args_t`

Checked independent border side widths; flags selects OVER/ADD.

## `rmgui_target_shadow_args_t`

CPU window-frame silhouette, uniform radius and blur in device pixels.

## `rmgui_target_layer_shadow_args_t`

Full transformed scope and its deterministic rounded-rect shadow.

## `rmgui_target_backdrop_args_t`

Radial uses x/y/radius; noise uses seed/cell_log2/offset_x/offset_y.

## `rmgui_target_backdrop_tile_args_t`

Repeated premultiplied tile offsets and optional A8 mask resource index.

## `rmgui_target_emboss_args_t`

Relief mask values; resource carries the immutable coverage mask.

## `rmgui_target_particles_args_t`

Immutable particle state snapshot, deterministic fade and streak length.

## `rmgui_target_shade_args_t`

Shaded nine-patch/tile parameters, copied by value. stops is 2 or 3;
nine-patch uses patch, tile uses origin_x/y; scale is integer percent.

## `rmgui_target_find_glyph`

Return a matching captured glyph resource or UINT32_MAX; no allocation.

## `rmgui_target_mask`

Record a pinned caller-owned coverage mask; UINT32_MAX on exhaustion.

## `rmgui_capture_to`

Capture the current destination region into caller-owned RGBA output.
output dimensions must equal source extent and remain fixed through
submit/discard. RECORD performs no immediate pixel writes or reads;
capture executes in stream order during submit and may feed later image
commands. Invalid geometry/alias/storage latches INVALID atomically.
