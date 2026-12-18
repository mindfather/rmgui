# paint.h contracts

paint.h — element-agnostic painters: the face box model (inset and
content box), the face box itself, clipped text and published paragraphs.
Every coordinate is a logical framebuffer pixel. Painters that draw text
take the font as the parameter after the framebuffer (see font.h).

## `rmgui_paint_inset_t`

The box model every face obeys. A face strokes itself inside the rect it
is given, so an element's content box is its rect inset by the declared
padding plus the stroke the class reserves:
  BUTTON        padding + RMGUI_PAINT_STROKE_PX
  TEXT_FIELD    padding + border_width
  CONTEXT_MENU  padding + border_width
  other classes padding (their stroke lies under the padding)
A host that declares exactly this inset as a node's padding makes the
kernel's content box the box the painter draws into.

## `RMGUI_PAINT_STROKE_PX`

Width in pixels of the one-pixel face stroke BUTTON reserves outside its
padding.

## `rmgui_paint_face_inset`

The content inset of `class_id`'s face for the resolved record `style`
(resolved for that class). Returns {0, 0} when `style` is NULL.

## `rmgui_paint_content_box`

`r` inset by `inset` on both axes; negative inset components count as 0.
The result always lies inside `r`: an inset wider than the rect yields an
empty box centred in it, never a negative extent.

## `rmgui_paint_box`

Paints PANEL/FACE for style-&gt;states when bound. Otherwise fills `r` with
`style->background` and strokes `style->border_width` nested one-pixel
rings of `style->border` inside it. Writes only pixels of `r` that lie in
the framebuffer. NULL `fb` or `style` paints nothing.

## `rmgui_paint_box_clipped`

rmgui_paint_box's pixels for `r`, written only where they lie inside
`clip`: the box keeps the place and size of `r`, so a box `clip` cuts
loses the rings and fill outside it rather than drawing them at the
clip's edge. With `clip` covering `r` the result equals
rmgui_paint_box(fb, r, style). NULL `fb` or `style`, or an empty overlap
of `r` and `clip`, paints nothing.

## `rmgui_paint_skin_box`

rmgui_paint_box_clipped with the FACE of `skin_target`, one of
rmgui_skin_target_t, in place of PANEL's: the face an element of that
target paints for style-&gt;states. Where no art is bound for that FACE, the
same fill and rings as rmgui_paint_box_clipped, so with
RMGUI_SKIN_TARGET_PANEL the two are the same painter. A host painting a
text field's face itself passes RMGUI_SKIN_TARGET_TEXT_FIELD and the
record resolved for RMGUI_STYLE_CLASS_TEXT_FIELD: the face
rmgui_field_paint draws under its text. NULL `fb` or `style`, or an empty
overlap of `r` and `clip`, paints nothing.

## `rmgui_paint_box_ground`

Replaces *ground (zero-initialized, or filled by an earlier call) with the
background of the box rmgui_paint_box paints for `style`: the shape a
backdrop laid over that box must keep to so that it reaches the border on
every side, follows rounded corners and leaves the border its colours.
- No PANEL/FACE bound: every band is style-&gt;border_width wide and holds
  no background.
- A bound nine-patch with an opaque centre: the bands are its insets at
  style's scale. A band pixel's coverage is 255 where the art, painted
  over black and over white alike, shows its centre colour, and falls
  linearly to 0 where the largest premultiplied channel difference from
  it reaches 32. A ring, a bevel, and whatever lies outside
  a rounded corner are therefore excluded; a pixel the border shares
  with the fill is covered in part. An edge is read once, across its
  band, and taken to hold along its length.
- Any other bound art: no bands; the whole box is background.
Allocates the masks and two renders the size of the bands. Returns 0, or
-1 leaving *ground the whole rect when `style` or `ground` is NULL or an
allocation fails.

## `rmgui_paint_text`

Draws the UTF-8 `text[0, length)` with its line box's top-left at (x, y)
in `color` at `font_px` through `font`, writing only pixels inside the
intersection of `r` and `clip`. NULL `fb`, `font` or `text`, or an empty
intersection, paints nothing.

## `rmgui_paint_paragraph`

Paints one TEXT node as the kernel published it through `font`, writing
only pixels inside the intersection of `node->rect` and `node->clip`:
  - `text_truncated`: the first `text_bytes` bytes of `text` as one line
    at (text_x, text_y), followed, when `text_ellipsis`, by U+2026 at
    the prefix's end (the two runs the kernel measured);
  - otherwise the retained `text_lines`, when supplied, or the lines
    rmgui_text_flow_line_prefix produces at the published `flow_w`
    (0: lines end only at newlines), one line height apart from text_y.
    Retained lines are never re-measured, including clipped-away rows.
    With the built-in font metrics measure provider, glyph placement
    shares node-&gt;text_metrics with measurement; cache collisions recompute
    exact advances. Painting owns that mutable context for the call.
`text` must be the node's NUL-terminated text, and `font` and `font_px`
the face and pixel size the kernel measured it with. There is no text
length cap. NULL `fb`, `font`, `node` or `text` paints nothing.

## `rmgui_paint_box_to`

Explicit destination versions preserve the corresponding framebuffer
painter's geometry and clipping. RECORD text requires prepared glyphs;
failures latch on the stream, without allocation or implicit preparation.

## `rmgui_paint_box_clipped_to`

Paint a box through clip, with the same target failure contract above.

## `rmgui_paint_skin_box_to`

Paint a box with `skin_target`'s face through clip, with the same target
failure contract above.

## `rmgui_paint_text_to`

Paint prepared text through rect intersect clip; no allocation in RECORD.

## `rmgui_paint_paragraph_to`

Paint the published paragraph; every emitted glyph must be prepared.
