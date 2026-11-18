# path.h contracts

Caller-owned Q16 paths and deterministic sample-coverage painting.

## `rmgui_path_verb_t`

Stored verbs. ARC flags are bit 0 large arc, bit 1 clockwise.

## `rmgui_path_command_t`

One verb, indexing the path's caller-owned Q16 point array. Rotation is
Q16 turns; positive rotation is clockwise in device coordinates.

## `rmgui_path_t`

Initialize counts to zero. Storage stays borrowed, never allocated or grown.
Builders return -1 without changing counts or existing elements on NULL,
exhausted storage, invalid arc arguments or a drawing verb before MOVE.
Counts and capacities are size_t; points are limited only by signed Q16.

## `rmgui_path_arc_to`

SVG endpoint arc: nonnegative radii, flags 0..3; zero radius is a line,
equal endpoints paint no arc. Radii enlarge as needed to reach the endpoint.
Refuses if enlarged radii or resulting vertices exceed signed Q16 range.

## `rmgui_path_rect`

Append closed shapes atomically. Nonpositive extents or ellipse radii
refuse. Rects use Q16 origin and extents. A rounded radius must be
nonnegative and clamps to half the smaller extent; zero gives square corners.

Caller-owned temporary vertices and intersections. Flattening uses a fixed
32-level subdivision stack, stopping when every control coordinate differs
from its chord's parameter-linear control by &lt;= 1/1024 pixel. Including
subdivision rounding, curve error is &lt;= 1/512 pixel before raster rounding.
Arc chord error is &lt;= 1/512 pixel, plus integer endpoint conversion error.
Vertices round to 1/256 pixel, halves up, exactly as draw_aa.

## `rmgui_path_scratch_t`

Scratch storage must not overlap its other arrays, the path or pixels.
No heap allocation occurs. Scratch is mutable and must not alias the path,
destination, stream storage, or itself. Each capacity is independently
caller selected; exhaustion refuses before destination pixels change.

## `rmgui_path_cap_t`

Caps and joins for the geometry of a stroked path.

## `rmgui_path_stroke_t`

Positive Q16 width and miter limit (ratio &gt;= 1). Dashes are nonnegative Q16
lengths; zero count or an all-zero sequence means solid. Zero painted
lengths produce round/square cap dots (square follows the path tangent);
butt caps paint nothing. An odd count repeats the sequence twice.
Offset is signed Q16 distance, wrapping the period; phase resets at MOVE.
The complete period (twice the sum for odd counts) must fit int64_t.

## `rmgui_path_fill`

Nonzero/even-odd AA fill; open subpaths close implicitly. Each contour's
boundary contributes no winding; other containing contours still fill.
Nonconvex and self-intersecting contours are valid.
Clip never rebases samples. Returns 0, or -1 without destination changes
for NULL, malformed paths, invalid mode/rule, or insufficient scratch.
Work is bounded by visible pixels, flattened geometry and its sorting.

## `rmgui_path_stroke`

Stroke produces consistently wound component contours then fills their
union once with nonzero winding, avoiding overdraw at joins/intersections.
Fill's refusal rules apply; invalid styles or geometry outside signed
Q16 range also return -1 before destination writes. Each intermediate
miter offset must fit UINT32_MAX Q16 units (the full coordinate span),
including before the miter-limit comparison.

## `rmgui_path_fill_to`

Target variants snapshot flattened geometry before returning. Scratch is
needed only during this call; replay intersections use submit scratch.
