# mesh_paint.h contracts

mesh_paint.h — allocation-free orthographic CPU cel rasterization.

## `rmgui_mesh_camera_t`

Orthographic camera: world-space eye/target/up and vertical view span.
Forward is target-eye; right=cross(forward,up). All fields must be finite;
scale is positive, eye!=target, and up is not parallel to forward.
No near-plane clipping: the complete referenced model, including hidden
nodes, must have finite depth strictly greater than zero.

## `rmgui_mesh_style_t`

Cel light points toward the light in world space. Normalized interpolated
normals select shadow for N.L &lt; threshold[0], base below threshold[1],
highlight otherwise. Each band's linear RGB is factor*band tint, clamped.
Optional rim adds rim_tint when 1-|N.V| &gt;= rim_threshold (0 disables rim).
Outline width is 0..4 device pixels; supersample is 1, 2 or 4 per axis.
start_orb is 0 for ordinary cel shading, 1 for radial rest or 2 for hovered.
Radial shading replaces material RGBA with opaque bands and two hard white
spots at linear intensity 0.78 (rest) or 1 (hover); no clouds are drawn.
Thresholds are ordered within [-1,1], band/rim RGB is finite nonnegative,
rim_threshold is in [0,1], and light is finite nonzero. Silhouette outlines
expand N pixels outwards; internal depth/material/normal lines are N pixels
total. The renderer uses binary32 operations, no fast-math; GPU comparisons
allow 1 channel LSB away from edges/band boundaries. Linear-&gt;sRGB uses
round(255*(12.92*x if x&lt;=0.0031308 else 1.055*x^(1/2.4)-0.055)), halves up.
Atlas RGB modulates linear material RGB after sRGB decoding; alpha is linear.
Opaque primitives write depth, then blend primitives draw back-to-front by
mean transformed indexed-vertex depth (triangle corners counted with
multiplicity), stable node/primitive order on equal depths.
Alpha-textured blend materials are decals: their borders do not seed internal
outline edges, preserving thin atlas glyphs at small device sizes.
Named BadgeDigitOnes/Tens textured blend quads use unlit white ink with a
two-atlas-texel cross dilation of alpha; this deterministic contrast treatment
preserves subpixel segments without changing shared atlas pixels or UVs.
Blend primitives do not write depth. All internal lighting, blending and
premultiplied box averaging use linear RGB; output is unpremultiplied and
sRGB encoded once, then straight-alpha composited over encoded fb contents.

## `rmgui_mesh_camera_default`

Return the preview camera near (3.1,2.8,8), target zero, +Y up, span 2.8.

## `rmgui_mesh_style_default`

Return three cel bands, a dark one-pixel outline and 2x2 supersampling.

## `rmgui_mesh_style_start_orb`

Return an opt-in CPU stand-in for the GPU cloud shader: three radial cel
bands from `#009000` to `#A6E400` and two hard white highlights, without clouds
or outlines. Nonzero hovered brightens the middle band and both highlights.
Material RGBA is replaced with opaque fill only at paint time; models and
instances remain unchanged.

## `rmgui_mesh_scratch_size`

Return complete caller scratch bytes for this model and dimensions, or zero
for invalid input/size_t overflow. Sampled width and height must fit int;
there is no library dimension budget. Scratch requires max_align_t alignment.
Callers impose hostile-work budgets before querying or painting.

## `rmgui_mesh_paint`

Paint into intersection(rect,clip,fb), leaving outside pixels unchanged.
Caller owns aligned scratch of the size query; it must not overlap model,
instance, or fb. No allocation. Complete preflight precedes any fb write;
invalid parameters/storage/limits return their mesh result unchanged.
World matrices must be finite, invertible and affine; singular scale returns
INVALID. Rect dimensions must be positive; an empty clip/fb is a no-op.
Transparent background preserves existing contents.

## `rmgui_mesh_paint_surface`

Render the same samples as rmgui_mesh_paint into straight RGBA instead
of compositing them. Uncovered pixels in rect intersect clip intersect fb
become transparent black; pixels outside remain unchanged. The resulting
immutable caller-owned surface may be composited 1:1 with straight OVER
to reproduce rmgui_mesh_paint exactly. Validation, scratch, bounds,
ownership and error semantics are identical to rmgui_mesh_paint.
