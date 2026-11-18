# target_effects.h contracts

## `rmgui_gradient_linear_to`

CPU gradient semantics; RECORD snapshots 1..16 ordered stops. Return 0 or
-1; invalid arguments and bounded-storage failures latch on RECORD.

## `rmgui_gradient_radial_to`

Elliptical CPU gradient semantics, positive Q16 radii; snapshots stops.
Return 0 or -1, latching failures on RECORD.

## `rmgui_gradient_conic_to`

Clockwise conic gradient; signed Q16 turns and any positive stop count.

## `rmgui_draw_fill_rounded_corners_to`

Independently rounded fill and checked independent-side border; snapshot
all values, preserve clip-relative sampling, return 0 or -1 atomically.

## `rmgui_draw_nine_patch_filtered_to`

Alpha-weighted bilinear fills. RECORD pins sheet and snapshots values.

## `rmgui_draw_stroke_rounded_to`

CPU rounded-stroke semantics and validation; return 0 or -1, latching
failures on RECORD. No allocation.

## `rmgui_draw_glow_rounded_to`

CPU rounded-glow semantics, any positive blur; return 0 or -1, latching
failures on RECORD. No allocation.

## `rmgui_backdrop_radial_to`

CPU radial backdrop semantics; RECORD copies all 256 palette entries.

## `rmgui_backdrop_noise_to`

CPU deterministic noise semantics; RECORD copies all palette entries.

## `rmgui_backdrop_tile_to`

CPU premultiplied repeating-tile semantics; RECORD pins the tile.

## `rmgui_backdrop_tile_shaped_to`

CPU shaped repeating-tile semantics; RECORD pins both tile and mask.

## `rmgui_backdrop_tile_nine_to`

CPU nine-slice repeating-tile semantics; RECORD pins the tile and the
shape's masks and records one clipped tile command per piece.

## `rmgui_draw_emboss_to`

CPU relief semantics; RECORD pins the immutable mask.

## `rmgui_particle_paint_to`

CPU deterministic particle painting; RECORD snapshots capacity slots.
No pool pointer or mutable simulation state is retained.

## `rmgui_mask_fill_to`

CPU nearest-mapped straight-over mask fill; RECORD pins the mask.

## `rmgui_invert_to`

Complement RGB in rect intersect clip intersect destination; keep alpha.
