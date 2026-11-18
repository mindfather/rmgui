# target_native_geometry.h contracts

## `rmgui_draw_aa_ellipse`

Paint the strictly interior samples of an axis-aligned ellipse on fb.
Centre and radii are Q16 device pixels, rounded to Q8 halves up; coverage
uses draw.h's 16x16 sample centres and OVER/ADD blending. A radius rounding
to &lt;= 0, an unsupported mode or an empty clip paints nothing. No allocation.

## `rmgui_draw_aa_ellipse_to`

Paint the same ellipse to CPU, or append AA_ELLIPSE to a RECORD target.
Geometry, clipping and blending match rmgui_draw_aa_ellipse. RECORD copies
values inline without allocation; capacity/state errors latch on the stream.
NULL targets and unsupported modes are no-ops.
