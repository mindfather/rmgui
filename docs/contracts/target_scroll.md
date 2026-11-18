# target_scroll.h contracts

## `rmgui_scroll_paint_styled_to`

Explicit CPU/RECORD destinations preserve scroll.h painting, including
skins, arrows, grips and clipped rounded thumbs. RECORD emits bounded
primitive commands; a capacity failure rejects the whole stream.

## `rmgui_scroll_paint_to`

The legacy-colour counterpart preserves the same geometry and clipping.
