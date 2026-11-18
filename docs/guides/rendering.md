# Rendering and images

## Charts

Chart headers (`elements/chart_series.h`, `chart_axis.h`, `chart_bars.h`,
`chart_flame.h`, `chart_heat.h`, `chart_candles.h`, `chart_plot.h`,
`chart_spark.h`: series, axis, bars, flame, heat, candles, plot, spark)
include a caller-owned series ring with per-column downsampling and plot
painters that write only within the intersection of `clip` and `rect` and
allocate nothing.

CPU anti-aliased lines step their rectangle's exact integer edge bounds
between sample rows rather than solving every edge again per pixel row.
The fixed stack state allocates nothing and preserves the 16x16 strict
sample coverage, clipping, round-cap hull and blending rules byte-for-byte;
RECORD commands and native analytic lines are unchanged.

## Rounded geometry and shadows

A shadow follows the rounded rect of the face it is cast from. Share one
`rmgui_corner_radii_t` value between the face and `shadow.radii`; its fields
are `top_left`, `top_right`, `bottom_right`, `bottom_left`, in device pixels:

```c
rmgui_corner_radii_t radii = {12, 4, 16, 0};
shadow.radii = radii;
rmgui_draw_fill_rounded_corners(fb, clip, rect, radii, color, RMGUI_DRAW_MODE_OVER);
```

For motion-generated lift shadows and hover glows, pass that same value to
`rmgui_element_motion_visual(m, rs, radii, t, shadow)`, after the resolved
style and before the transform output. The radii already match the fill's
device pixels; motion does not scale them again. A casting layer requires
all four radii to be nonnegative; a non-casting shadow ignores them. Each
radius is clamped independently to `floor(min(w, h) / 2)`, so adjacent radii
sum to no more than their shared edge. Use the same values and face extent
for fill and shadow so their clamped geometry agrees. Positional shadow
initializers retain field order but nest the radii:
`{offset_x, offset_y, {tl, tr, br, bl}, blur_px, color, mode}`.

`rmgui_corner_radii_uniform(radius)` produces four equal radii. Built-in
button, dropdown, list-row, text-field, tab, window and context-menu faces
use the resolved `rs.corner_radius`, including the silhouette of bound skin
art from `rmgui_style_resolve_with_skins`; progress uses its authored radius.
Their motion callers can share `rmgui_corner_radii_uniform(rs.corner_radius)`.
Choice indicators are separate faces: a radio indicator uses half its width,
and a checkbox indicator is square. A layout node's snapshot likewise shares
its clamped uniform radius between painting, hit testing and shadowing.

Raster coverage has one deliberate distinction: `rmgui_draw_fill_rounded`
uses binary scanlines, while `rmgui_draw_fill_rounded_corners` antialiases its
edges. Uniform layer shadows preserve the legacy binary silhouette and
raster digests; asymmetric shadows use the exact antialiased silhouette of
`rmgui_draw_fill_rounded_corners`.

## Paths, fills and coverage

CPU linear gradients use exact quotient/remainder stepping for ordinary
axes, with the wide-integer path retained for extreme coordinates. Vertical
gradients evaluate colour once per row; equal-alpha segments use exact
32-bit reciprocal interpolation. Fractionally translated layers reuse
invariant filter fractions and omit identity horizontal interpolation.
These paths allocate no storage and preserve the existing integer rounding
and premultiplied painter order byte for byte.

`paths/path.h` builds Move/Line/Quad/Cubic/endpoint-Arc/Close commands into
caller-provided command and point arrays. Fill handles nonconvex and
self-intersecting contours with nonzero or even-odd winding; stroke supports
butt, round and square caps, miter/round/bevel joins, and signed-offset dash
arrays. Callers provide flattened-vertex, stroke-geometry and scanline-crossing
scratch. Crossing storage needs one `rmgui_draw_crossing_t` per vertex,
including its Y schedule and persistent crossing-order workspace; size it
with `sizeof`, not a fixed byte stride. Exhaustion refuses before pixels
change. Curves use deterministic
integer subdivision and the same Q8 rounding and 16×16 sample grid as
`draw_aa`; the [path contract](../contracts/path.md) specifies the flattening tolerance and Q16 range.
Target variants snapshot flattened geometry; submit scratch holds the
largest command's crossing array plus alignment padding. Native GPU
submission explicitly refuses these new operations rather than silently
substituting a different rasterizer.

Gradients accept any positive `int` stop count, including conic gradients
with clockwise Q16-turn rotation. Filtered tile and nine-patch painters
interpolate premultiplied RGBA before tinting, wrapping tiled axes and
clamping stretched axes. `rounded.h` provides AA independent-corner fills,
checked per-side rectangle insets and single-composite side borders.
The Paths showcase page exposes curve dragging, dash/cap/join and winding
controls alongside these fills. All these CPU painters are integer-only,
allocation-free and replay byte-identically through their target variants.

`core/mask.h` owns 8-bit coverage masks and provides rounded-rectangle,
ellipse, convex-polygon and framebuffer-alpha generators. A layout node's
optional `shape` intersects its rounded-rect and clip hit region; rejected
pixels fall through to earlier siblings or the enclosing input scope.
Masks are stretched by nearest-pixel mapping and hit at coverage 128 or
above. The kernel borrows the mask without copying: keep it allocated and
unmodified until every snapshot generation using it is no longer queried.

`rmgui_input_shape` filters pointer and wheel events before any element input call; use a rect enclosing all input regions for grouped elements. Sprite-sheet image buttons (`elements/image_button.h`) reuse button state and input, select REST/HOVER/PRESSED/DISABLED frames, composite filtered straight-alpha images, and derive a node's hit mask from the REST frame. They paint no label.

## Image formats

`core/image.h` decodes PNG bytes into allocated straight-alpha RGBA8.
`rmgui_image_codecs_t` borrows a caller-sized array of decoder descriptor
pointers; initialize it with `rmgui_image_codecs_init`, explicitly register
codecs with `rmgui_image_codecs_add`, and dispatch by magic using
`rmgui_image_decode`. The first matching codec owns the decode attempt;
failure does not fall through to another codec. There is no global registry.
PNG's descriptor belongs to `image`; `image_jpeg` and `image_webp` are separate
optional modules, linked only when their descriptors or direct decoders are
used. Decode success transfers ownership to the caller (`rmgui_fb_free`);
refusal leaves the output unchanged. Pass `rmgui_image_limits_t` on each
decode to set dimension and pixel-count safety bounds, or NULL for the
`RMGUI_IMAGE_LIMITS_DEFAULT` policy (16,384 pixels per side, 16,777,216 pixels).
These defaults may be raised; positive `int` dimensions, representable byte
counts and format-specific integer limits still apply. The limits do not
bound intermediate allocations or CPU work of crafted compressed streams.
The Image formats showcase registers PNG, JPEG and WebP in one local registry.
JPEG supports baseline/progressive scans and applies EXIF orientations 1–8;
alpha is 255. Malformed EXIF and color profiles are ignored. Its encoded length
and decoded RGBA byte count must fit stb's signed `int` representation.
WebP supports still VP8L and VP8 with optional ALPH. VP8L and alpha are exact;
lossy RGB uses centered bilinear chroma and integer BT.601, within 3 per channel
of libwebp's default fancy-upsampled output. Different YUV-to-RGB upsamplers
(including ffmpeg's default conversion) need not meet that RGB bound.
Animation is refused; ICC/EXIF/XMP do not modify pixels.
`rmgui_image_paint` composites that framebuffer using an IMAGE snapshot's
artwork placement and clips, with nearest-neighbour INTEGER_SCALE and
filtered other fits, tint, and the intersection of rounded corners with an
optional coverage shape. The showcase's IMAGES page displays embedded
procedural PNGs, all four fits, soft alpha and cut-outs, and transactional
decode refusals. BUTTON's IMAGE view demonstrates the interactive four-frame
image button whose transparent corners are not clickable.

## Meshes

`mesh/mesh.h` retains the ABI 5 fixed-record GLB API for small scenes.
`mesh_large.h` adds exact-sized owned geometry, 32-bit indices, at most 65,536
triangles, 131,072 exported vertices and 8 MiB of GLB input. Release loaded
large models with `rmgui_mesh_large_release`; their small caller-owned poses
borrow the live model and store only per-primitive UV offsets. Both APIs
support embedded Hover animation, visibility and notification badges.
`mesh_paint.h` and `mesh_large_paint.h` rasterize cel bands and device-pixel
outlines with caller-owned supersampling scratch; the large path also supports
repeating UVs and sRGB-correct base-level bilinear PNG sampling. GPU large-mesh
entry points share the ordinary textured-mesh renderer. Desktop Environment's Earth
jigsaw globe is the start button: Hover rotates it, and clicking reopens
closed windows. Its rest image is cached. The five embedded showcase GLBs
are not installed or packaged with the library.

## CPU and recording targets

`gpu/draw_target.h` provides explicit CPU and bounded record destinations.
The caller supplies command, payload and resource storage before painting;
each command is 64 bytes. Prepare every text/size combination with
`rmgui_font_prepare_to` before the first recorded command; preparation may
allocate in the CPU font cache, but recording and replay do not allocate.
Keep pinned image/mask headers and pixels immutable and alive through
submit/discard. Captured glyph coverage and value payloads belong to the
stream; sealed child streams and their storage remain alive and immutable
through parent submit/discard.

Retained image and mask owners can declare an explicit nonzero identity and
generation before the first `_to` painter uses each source in a stream:
`rmgui_target_source_stamped(&target, &image, &stamp)` or
`rmgui_target_mask_stamped(&target, &mask, &stamp)`, where `stamp` is a
caller-owned `rmgui_source_stamp_t`. Every existing image, composite, blit and
mask painter reuses that pin. Keep the stamp alive through submit/discard and
increment its generation before recording changed bytes; never reuse a pair
for different contents. Native storage retains stamps in its bounded image/mask
slots, so eviction explicitly causes a later rehash/upload, not stale output.
No new storage allocation or implicit registry is introduced.

`RMGUI_VERIFY_PINNED_SOURCES` defaults to 1 without `NDEBUG`, retaining full
per-frame mutation checks, and to 0 with `NDEBUG`. With verification disabled,
native stamped sources hash pixels only on a residency miss or generation
change, and compare stamps and headers otherwise. Mutation without a generation
bump is a caller contract violation and is deliberately undetected. This
header-only behavior of `rmgui__target_pinned_hash` is part of the release
contract. Compatibility pins retain their existing behavior. The current
package workflow does **not** define `NDEBUG`, so packages retain verification;
this change does not silently change that policy. A clean package build can
opt out using `make NATIVE_CC='cc -DRMGUI_VERIFY_PINNED_SOURCES=0' native`
(use the corresponding compiler variable for other targets), or by adding
`-DRMGUI_VERIFY_PINNED_SOURCES=0` to `RMGUI_CFLAGS` in `rmgui.mk`. Rebuild the
library, not just the consumer. `make check-source-generation` exercises both
default and `NDEBUG` native configurations on software GL.

`rmgui_target_finish` seals the stream and reports its first failure.
`rmgui_target_submit` validates the whole stream before writing pixels,
replays once into a CPU framebuffer and consumes the stream. Supply separate
caller-owned replay scratch for simultaneously active layer surfaces; it
must not overlap the destination, stream storage or pinned sources.
No failed prefix is drawn. Discard resets storage and releases resource
references for an explicit retry. Existing framebuffer APIs retain their
ABI and pixel semantics; `_to` painters add explicit destinations.
Recording does not implement raw hosted GL rendering or manage a host's
graphics context, passes or presentation.

## GPU presenters

`gpu/native_gpu.h` rasterizes sealed draw streams with the native float GPU
renderer and fixed create-time capacities, including image/layer pool extents.
Pass frame dimensions and optional damage through the prepare descriptor.
The host owns its sokol_gfx implementation, setup/shutdown, passes and commits;
call native APIs on that host's graphics thread and release before shutdown.
Create, prepare and cancel outside
passes; consume once inside a host RGBA8, no-depth, single-sample pass.
Keep the stream and its borrowed sources alive and immutable until consume
or cancel, commit before preparing again after uploads or offscreen draws,
and reapply the host's pipeline, bindings, uniforms, viewport and scissor
after consume. A failed prepare submits no consuming draw prefix and leaves
committed counters unchanged. Destination-snapshot streams require a borrowed
same-extent RGBA8 image/view or an explicit transparent initial state; they
prepare an offscreen root and replace damaged host pixels at consume. CPU-visible
captures require the host's synchronizing readback callback; an explicit
framebuffer-identity table opts individual captures into GPU-only output.
Native layer shadows and glows support only uniform corner radii.
Asymmetric radii are explicitly refused through the native renderer's
existing fallback contract; CPU rendering fully supports them.

`gpu/gpu_sokol.h` composites into a host-owned sokol_gfx render pass; it is a
compositor, not a GPU rasterizer. Painters still rasterize on the CPU into an
`rmgui_fb_t`; the backend uploads dirty rectangles of that framebuffer into a
retained GPU image and draws it, and any host-supplied texture view (for
example a premultiplied RGBA8 atlas rendered earlier in the frame), inside the
host's pass. The host owns its one sokol_gfx implementation, backend macro,
`sg_setup`/`sg_shutdown`, devices, contexts, swapchains, passes and `sg_commit`;
the library only references `sg_*` symbols (it never defines
them, never calls `sg_setup`, `sg_begin_pass`, `sg_end_pass` or `sg_commit`,
and reads nothing back), so a link that pulls the backend needs the host's
one sokol_gfx implementation, built from the pin recorded in `rmgui.target`.
Uploads run outside a pass, drawing runs between `rmgui_gpu_begin` and
`rmgui_gpu_end` inside one, and the host reapplies its own pipeline,
bindings, uniforms, viewport and scissor afterwards. Shaders are generated
from one source (`gpu/gpu_sokol.glsl`) by `tools/sokol-shaders.sh` into a
glsl430+300es variant (default) and a glsl410+300es variant (macos-arm64
default). Both also carry HLSL5/D3D11 and Metal macOS source payloads;
the host's sokol backend compiles them at runtime. Admission requires a
generated descriptor for the runtime backend and the required format capabilities.
GPU output matches the CPU composite within 1 LSB, not bit-exactly, so the
pixel-exact gates cover only the CPU path. Verified on software GL 4.5 core,
GLES 3.2 and WebGL2 (llvmpipe, SwiftShader). The native path's `gpu_bench` has
also run on hardware GLES 3.2: Intel UHD P630 (Mesa iris, TestLab) passes all
scenes, and AMD Radeon RX 7800 XT (Mesa radeonsi 26.1.8) passes all but an
intermittent single opaque-black pixel in the retained-damage cases, where
tiny opaque fills overlap inside one draw. That pixel differs between two
renders of the same frame in one process, and did not occur with
`AMD_DEBUG=nodcc` (0 of 60 runs against 9 of 60), which points at the
driver's colour compression rather than retained-damage logic. GL 4.1 has not
been run.

Native D3D11/Metal rendering and runtime shader compilation have not been
executed. Projection Y follows sokol's +Y-up clip space independently of
framebuffer/texture origin; borrowed textures retain the explicit `v_up`
storage-row contract. Native gates link a Windows PE image without executing
it and compile Metal objects only; Metal linking needs Darwin compiler-rt,
which the gate's toolchain does not provide.

`gpu/gpu_mesh.h` draws loaded fixed or large mesh models in the same host-owned
pass contract, outside the umbrella header. Create once per immutable model
outside a pass, then begin/draw/end inside a pass; model and instance storage remain
caller-owned. The host must provide a depth attachment and reapply its render
state afterwards. Cel lighting uses the CPU style's linear bands. An sRGB
attachment provides linear-light blending; RGBA8 encodes shader output before
fixed-function blending, so translucent overlaps differ from the CPU oracle.
GPU antialiasing follows the host attachment sample count, not the CPU style's
supersample field. Inverted-hull outlines expand the silhouette in device
pixels; they do not reproduce CPU screen-space internal depth/material edges.
The optional ABI 5 radial emerald style remains available independently of
the globe. `tools/sokol-shaders.sh` regenerates and `--check` verifies
all compositor, mesh and cloud headers with the same pinned compiler/language set.

`gpu/gpu_cloud_orb.h` remains an exported ABI 5 texture-free volume renderer;
the showcase start button does not use it. Its continuous motion has 2 s
acceleration and 0.5 s deceleration. Its 128-byte
params hold eight aligned vec4 values, with linear palette RGB and model-local
orthonormal camera axes. The host creates/destroys outside passes and draws
inside begin/end, after opaque content and before a transparent shell. Output
is straight linear RGBA; use an sRGB attachment or a linear intermediate and
perform output transfer once after compositing. No CPU cloud oracle exists.
`make check-gpu-cloud-orb`, `-gles3`, and `-webgl2` exercise the shader;
the matching `check-gpu-mesh` targets compare cel rendering with the CPU oracle.
