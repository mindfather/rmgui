# section.h contracts

section.h — the section element: a titled panel grouping host content.
It owns no state and no input: the host arranges its own controls in the
content box and paints them after the section.

## `rmgui_section_title_t`

Horizontal placement of the title in the section's title row.

## `rmgui_section_insets_t`

Distances from a section's outer edges to its content box, device px.

## `rmgui_section_parts_t`

An arranged section. `title` is the title's line box, empty without a
title; `content` is the box the host arranges its controls in. Both lie
inside the arranged rect.

## `rmgui_section_insets`

The insets of a section resolved by `rs` (any class the host resolves: the
element reads border_width, padding_x, padding_y and line_height): the
border plus the padding on every side, and on top one title line and one
more padding_y when `title` is a non-empty string. Negative record lengths
count as 0. NULL `rs` yields all zeros.

## `rmgui_section_measure`

The outer size of a section around a `content` box: the content plus the
insets, and never narrower than the title's single-line width in `font` at
rs-&gt;font_px plus the horizontal insets. Negative content extents count as
0; the result saturates at INT_MAX. NULL `rs` yields {0, 0}; NULL `font`
measures the title as 0 wide.

## `rmgui_section_arrange`

Arranges a section in `rect`. The content box is `rect` less the insets,
empty (never negative) when `rect` is smaller than them. The title's line
box sits one border and one padding_y below the top edge, as wide as the
title measures and no wider than the content box, at the content box's
left edge (START) or centred in it (CENTER). Returns 0, or -1 with `out`
unchanged for NULL `rs` or `out` or an `align` outside the enum.

## `rmgui_section_paint`

Paints the section's face over `rect` as rmgui_paint_box_clipped does
(PANEL/FACE for rs-&gt;states when a skin binds it, else rs-&gt;background under
border_width strokes of rs-&gt;border), then the title in `font` and rs-&gt;text
inside its arranged line box. Writes only pixels inside `rect`, `clip` and
the framebuffer; the content box holds face pixels only. NULL `fb` or `rs`
or an invalid `align` paints nothing; NULL `font` or no title paints the
face alone.

## `rmgui_section_paint_to`

Explicit section destination with identical face, title and clipping.
RECORD requires prepared title glyphs and latches bounded-storage failures.

## `rmgui_section_paint_title`

Paints the title alone, exactly the title pixels rmgui_section_paint
writes over its face: a host that lays its own backdrop over the face
paints the face (rmgui_section_paint with a NULL font, or
rmgui_paint_box_clipped), the backdrop, then this. Same refusals as
rmgui_section_paint; NULL `font` or no title paints nothing.

## `rmgui_section_paint_title_to`

Explicit destination for rmgui_section_paint_title.
