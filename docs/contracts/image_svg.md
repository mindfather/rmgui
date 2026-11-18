# image_svg.h contracts

Static, memory-only SVG geometry with explicit caller-owned workspaces.

## `rmgui_svg_issue_t`

Diagnostic flags are combinable. Unsupported features are warnings only in
permissive parsing; malformed XML, invalid values and broken references refuse.

## `rmgui_svg_diagnostic_t`

First issue's byte offset and static message; count includes all issues found.
Diagnostics, unlike the document/destination, are updated on refusal.

## `rmgui_svg_t`

Immutable parsed document. Source bytes and aligned node storage remain
borrowed and immutable until its last paint. Initialize only through parse.

## `rmgui_svg_parse`

Parse bounded UTF-8 XML without allocation, external entities or file I/O.
storage must have max_align_t alignment. Capacity is bytes, not node count;
zero capacity permits a sizing refusal, reported as STORAGE. Unknown elements,
attributes, units and unsupported SVG features are diagnosed; strict != 0
refuses them, otherwise their containing unsupported element is skipped.
Returns 0/-1; *out is unchanged on refusal. Workspace contents are unspecified.
Presentation attributes and inline style are supported, not CSS stylesheets.
Node/value syntax is validated before success; geometry range and paint
workspace requirements are checked again at the requested render extent.

## `rmgui_svg_paint_to`

Paint geometry at viewport, preserving the viewBox aspect ratio with centred
meet alignment. Workspace is max_align_t-aligned, borrowed only for this call,
disjoint from document, target storage and pixels; it never grows or allocates.
Solids emit path commands; gradients and isolated opacity groups emit coverage
samples, never a scaled source bitmap. RECORD snapshots all emitted values.
Returns 0/-1; CPU pixels and logical RECORD counts remain unchanged on refusal.
Capacity failures can be retried with a larger workspace.

## `rmgui_svg_decode_into`

Rasterize from geometry into an existing caller-sized positive RGBA8 buffer.
Its prior pixels are replaced by transparent-background artwork on success.
The same workspace/alignment/refusal rules as paint_to apply.

## `rmgui_image_decode_svg`

Registry-compatible strict decode at the intrinsic ceil(width/height) extent.
Allocates pixels and temporary parse/paint workspaces; success transfers only
pixels (rmgui_fb_free). Limits and failure-atomic output match image.h.

## `rmgui_image_codec_svg`

Immutable descriptor; registration is explicit and caller-owned.
