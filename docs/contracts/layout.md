# layout.h contracts

layout.h — the retained layout kernel: a caller-owned tree of declared
nodes, incremental measure/arrange over it, and the published immutable
snapshot that painters, hit testing and focus read.

Threading: a kernel object is single-threaded and non-reentrant. No
function may be called on a kernel from another thread, or from inside the
kernel's own text-measure callback, while any call on that kernel is in
progress. Distinct kernel objects share no state and may be used
concurrently.

Storage: the small kernel borrows caller-owned arrays and never allocates.
Callers mutate declarations through the functions below. After successful
arrangement, damage[0..damage_count) are device-pixel repaint regions;
damage_collapsed reports union collapse on capacity overflow. Repaint
each region by replaying the complete scene clipped to that region,
including its background. Other kernel members are private.

## `RMGUI_LAYOUT_OVERLAY_GAP`

Base pixel gap between an anchored overlay and its anchor edge, scaled
by the kernel's geometry percent (see rmgui_layout_place_t).

## `rmgui_layout_overlay_mode_t`

A TOOLTIP layer paints but takes neither input nor focus. The frontmost
POPUP or MODAL layer is the scope of hit testing and focus traversal.
A MODELESS layer paints above the root tree and shares input and focus
with it: while no POPUP or MODAL layer is published, hit testing tries the
MODELESS layers frontmost first and then the root, focus traversal from the
published root visits the root's tree and then each MODELESS layer's tree
in z-order, and rmgui_focus_set accepts a node inside one. A MODELESS
layer takes part only when every overlay between it and the published
root is MODELESS too.

## `rmgui_layout_place_t`

Where an anchored overlay goes relative to its anchor's arranged rect.
BELOW, ABOVE, AFTER and BEFORE put the overlay RMGUI_LAYOUT_OVERLAY_GAP
pixels off the named anchor edge on the placement axis (BELOW and ABOVE
align left edges, AFTER and BEFORE top edges); an overlay that would then
leave the layer flips to the opposite edge, the same gap off it. The final
clamp into the layer reduces the gap only when the layer lacks the room.
AT_POINTER places the overlay's top-left at (pointer_x, pointer_y), and an
overlay without an anchor keeps its own alignment; neither has a gap.
CORNER_AT_POINTER puts a corner of the overlay at (pointer_x, pointer_y),
chosen per axis: the overlay extends right of and below the pointer when
it fits between the pointer and the layer's right (bottom) edge, else left
of (above) it when it fits between the layer's left (top) edge and the
pointer; only an axis with room on neither side is clamped into the
layer. It ignores the anchor and has no gap.

## `rmgui_layout_overlay_t`

An overlay declaration, attached to one child of a LAYER node through
rmgui_layout_node_t.overlay. anchor_id 0 keeps the child inside the layer
box under its own alignment; a non-zero anchor_id names an already-added
node against whose arranged rect the child is placed (flipping to the
opposite edge when it would leave the layer) and then clamped into the
layer. `id` is the published layer id; 0 publishes the node's id.
pointer_x/pointer_y are layer-space pixels, read only by AT_POINTER and
CORNER_AT_POINTER.

## `rmgui_layout_node_kind_t`

Node vocabulary. VBOX, HBOX, GRID, LAYER and SCROLL (exactly one child)
are containers; every other kind is a leaf that refuses children. FIXED
and SPACER take their declared size; TEXT, BUTTON and SELECTABLE measure
their text through the kernel's text-measure callback.

## `RMGUI_LAYOUT_BOUND_W`

Per-axis maximum-constraint selectors for rmgui_layout_node_t.max_bound.

## `rmgui_layout_align_t`

`align` is how a box or grid places its own children on the cross axis.
`align_h`/`align_v` are how a LAYER child places itself inside the layer
box.

## `rmgui_layout_main_align_t`

Main-axis placement of the pixels no child claimed. HBOX WRAP applies
this independently to each row, after margins and the declared gap:
START leaves the remainder at the end; CENTER puts floor(remainder / 2)
before the row; END puts it all before the row. SPACE_BETWEEN adds it to
the gaps, with indivisible pixels going to earlier gaps, so a row with
at least two children reaches both content edges. A single-child row
stays at the start for SPACE_BETWEEN. Wrapping preserves measured child
outer widths (including margins, clamped to the content width), without
flex grow/shrink; cross alignment remains relative to each row's height.

## `rmgui_layout_overflow_t`

Every combined spelling lowers to exactly one policy on each axis (x, y):
CLIP=(clip,clip), SCROLL_X=(scroll,clip), SCROLL_Y=(clip,scroll),
SCROLL_BOTH=(scroll,scroll), WRAP=(wrap,clip), ELLIPSIS=(ellipsis,clip),
ASSERT_FITS=(assert-fits,assert-fits). A scrolling axis reserves
RMGUI_SCROLL_BAR_WIDTH on the other axis; ASSERT_FITS refuses the
arrangement when the node's measurement exceeds its arranged box. A
SCROLL node's child is measured at its natural extent on each axis its
scroll state scrolls (no wrapping, flexible space at its basis) and within
the viewport on any other axis, and is arranged at the larger of that
extent and the viewport.

## `rmgui_layout_image_fit_t`

How an IMAGE's artwork fills its content box: CONTAIN fits the whole
image, COVER fills the box (the clip hides the excess), STRETCH ignores the
aspect, INTEGER_SCALE uses the largest whole-number scale that fits.

## `rmgui_layout_grid_column_kind_t`

Width policy of one grid column (see rmgui_layout_grid_column_t).

## `rmgui_layout_grid_column_t`

FIXED: nonnegative pixels. INTRINSIC: widest cell. FLEXIBLE: a
nonnegative weight (0 counts as 1). Column storage is borrowed and must
remain immutable until reset.

## `rmgui_layout_grid_t`

Grid declaration: children fill the borrowed columns row-major.

## `rmgui_layout_visual_t`

Optional visual effect for an arranged node. Zero-initialized means
identity, no shadow and ordinary sibling order. `raise` reorders its
whole subtree even when `enabled` is 0. When enabled, transform and
shadow must satisfy layer constraints at the kernel's scale. The shadow
follows the node's own corner_radius: every snapshot shadow radius is
that clamped radius whatever was declared, so a node is rounded, hit
and shadowed by one number. Visual geometry never changes layout or hit
testing.

## `rmgui_layout_node_t`

One node's declaration, copied by rmgui_layout_add_* / rmgui_layout_update.
Pixel fields are framebuffer pixels supplied by the caller unchanged;
geometry scale affects kernel-owned gutters and anchored overlay gaps.
Padding, gap and margins lie in [INT16_MIN, INT16_MAX]; font_px and
image_max_scale in [0, INT16_MAX]; sizes and image dimensions are
non-negative.

## `rmgui_layout_node_t.id`

Nonzero and unique among the kernel's nodes.

## `rmgui_layout_node_t.preferred_w`, `rmgui_layout_node_t.preferred_h`

0 on an axis requests the intrinsic measurement for that axis.

## `rmgui_layout_node_t.text`

Borrowed NUL-terminated text, read until replaced or reset.
`font_px` is passed unchanged to the text callback.

## `rmgui_layout_node_t.text_measure_userdata`

Optional override for both measurement and exact-prefix callbacks,
including wrapping, ellipsis and scratch prefixes. NULL selects the
binding's default userdata. With rmgui_layout_set_font_metrics the
override must be a mutable rmgui_font_metrics_t and also supplies this
node's paint cache. Other bindings use their explicitly supplied cache
independently of the override. Borrowed until replaced or reset; keep
any cache alive until snapshots using it are no longer consumed.
Except for provider-owned caches the userdata must stay immutable.
Changing the pointer invalidates this node and ancestor measurements.

## `rmgui_layout_node_t.text_lines`

Optional retained paragraph breaks. Both arrays have
text_line_capacity elements, are disjoint from each other and every
other node's arrays, and remain borrowed until all snapshots using
them expire. Leave both NULL and capacity 0 for legacy measurement.
With storage, wrapping uses the shared text line breaker and the
installed prefix provider. Exhaustion fails arrangement, never
truncates text. Two arrays preserve the published generation on a
failed arrangement. The host must not modify them while borrowed.

## `rmgui_layout_node_t.shape`

Optional additional hit shape, stretched over the arranged rect.
NULL preserves rounded-rect hits. Borrowed, never copied: the mask
must remain allocated and unmodified and outlive every snapshot
generation queried, including generations preceding an update.

## `rmgui_layout_node_t.max_w`, `rmgui_layout_node_t.max_h`

Upper bounds, enabled per axis by RMGUI_LAYOUT_BOUND_W/_H in
`max_bound`. For BUTTON they bound the content box (padding and any
scrollbar reserve are added outside); for every other kind the outer
box. INTEGER_SCALE images read them as a scale cap only.

## `rmgui_layout_node_t.flex`

Box main-axis grow/shrink weight; ignored by HBOX WRAP.
Arithmetic uses 64-bit intermediates.

## `rmgui_layout_node_t.grid`, `rmgui_layout_node_t.scroll`, `rmgui_layout_node_t.overlay`

1-based handles from rmgui_layout_grid_declare / _scroll_declare /
_overlay_declare; 0 declares none. GRID requires `grid`; only SCROLL
may carry `scroll`; `overlay` requires a LAYER parent. A scroll or
overlay handle binds to at most one node per reset.

## `rmgui_layout_node_t.fitted_anchor`

Nonzero: id of an earlier GRAPHIC sibling under a LAYER parent; the
node is placed against that graphic's fitted artwork rect, its top at
fitted_y/1000 of the artwork height (0..1000) and its right edge
fitted_right pixels (0..256) inside the artwork's right edge.

## `rmgui_layout_node_t.corner_radius`

Clamped to [0, 64] and to half the arranged extent.

## `rmgui_layout_node_t.a11y`

Optional borrowed semantic declaration, copied into caller-owned
snapshot record storage on arrange. See rmgui_layout_set_a11y.

## `rmgui_layout_links_t`

Tree links of one node; -1 where there is none.

## `rmgui_layout_snapshot_node_t`

One published node. Every field describes the latest successful
arrangement. A node that was not arranged (a hidden child, under a hidden
ancestor, or outside the arranged root) publishes only its id, with
visible 0 and every other field zero. An explicitly arranged hidden root
retains its geometry but has visible 0; its descendants are not arranged.

## `rmgui_layout_snapshot_node_t.shape`

Borrowed additional hit shape, stretched over rect; NULL means none.

## `rmgui_layout_snapshot_node_t.visual_bounds`

Bounds that painting through visual may cover; no extra clipping to
the node's arranged rect. Zero for nodes not arranged or hidden.

## `rmgui_layout_snapshot_node_t.image_rect`, `rmgui_layout_snapshot_node_t.image_clip`

IMAGE/GRAPHIC only: where the artwork lands and its clip.

## `rmgui_layout_snapshot_node_t.text_x`, `rmgui_layout_snapshot_node_t.text_y`

Text origin: the content box's left edge (offset by text_align) and top.

## `rmgui_layout_snapshot_node_t.flow_w`

Wrap-mode text leaves: the width the kernel wrapped the text at; 0
otherwise.

## `rmgui_layout_snapshot_node_t.text_lines`

Retained lines, or NULL without storage or a positive wrapping width;
valid for this snapshot's lifetime. When non-NULL, text_w/text_h are
the wrapped content extent, excluding padding and independent of
clipping/preferred node size.

## `rmgui_layout_snapshot_node_t.text_metrics`

Optional single-owner shaping cache supplied by the text binding, or
selected by rmgui_layout_set_font_metrics from the effective userdata.
Paragraph painting mutates the cache. A published node keeps its cache
pointer even if the binding changes or a subsequent arrangement fails;
keep the cache alive through painting every snapshot that borrows it.

## `rmgui_layout_snapshot_node_t.text_bytes`

Ellipsis text leaves: the fitted UTF-8 prefix length and whether
U+2026 follows it. Painters never re-fit.

## `rmgui_layout_snapshot_node_t.visible`

1 when the node is not hidden and rect meets clip.

## `rmgui_layout_snapshot_node_t.clipped`

1 when rect extends outside clip.

## `rmgui_layout_snapshot_node_t.overflow`

rmgui_layout_overflow_t

## `rmgui_layout_snapshot_node_t.parent`

Published tree parent index, or -1 for the arranged root.

## `rmgui_layout_snapshot_node_t.a11y`

NULL for unannotated/hidden nodes; immutable for snapshot lifetime.

## `rmgui_layout_overlay_layer_t`

One published overlay: `node` is its index, `parent_id` the id of the
overlay that contains its anchor (0 for none), `depth` its nesting depth.

## `rmgui_layout_snapshot_t`

One arrangement generation. paint_order lists visible node indices: the
root's tree first, then each overlay's tree in z-order. A node precedes
its descendants; raised sibling subtrees follow ordinary siblings within
the same scope. This does not change input priority.

## `rmgui_layout_entry_t`

---- private representation (members of rmgui_layout_t) -----------------

## `rmgui_layout_storage_t`

Caller-owned, disjoint arrays, borrowed for the kernel's lifetime.
Each snapshot needs node_capacity nodes and paint indices, and
overlay_capacity overlay layers. id_index needs 2 * node_capacity slots;
changed needs node_capacity slots for incremental snapshot publication.
Capacities cannot exceed INT32_MAX; zero capacities permit NULL arrays.
Work uses one slot per active measurement/arrangement frame, two slots
per child in each active box, column_count + child_count per active grid,
and three slots per active paint-order frame. Exhaustion refuses a pass
without replacing the published snapshot; declaration depth must fit work.
Text scratch must fit the longest remaining paragraph for fallback line
breaking, or the longest text to be fitted with fallback ellipsis, plus
the terminator.
Damage capacity must be at least one; overflow publishes its union in
damage[0] and sets damage_collapsed. No kernel operation allocates.

## `rmgui_layout_storage_t.a11y_records`

Optional independent banks, each node_capacity records. NULL/NULL
disables semantic attachment without changing other layout behavior.
Arrays must be disjoint and outlive the kernel and its snapshots.

## `RMGUI_LAYOUT_STORAGE`

Declares static or automatic caller storage; counts are constant
expressions. Use &amp;name.storage with rmgui_layout_init. Zero-sized record
classes reserve one unused C array element but expose zero capacity.

---- lifecycle -----------------------------------------------------------

## `rmgui_layout_init`

Borrows storage and empties k; geometry scale starts at 100 percent.
Returns -1 for NULL, missing arrays or invalid capacities; k unchanged.

## `rmgui_layout_set_scale`

Sets geometry scale (1..400 percent); -1 for invalid input, unchanged.
Invalidates cached measurements/arrangement when scale changes; the
published snapshot remains valid until the next arrangement.

## `rmgui_layout_text_binding_t`

Four values installed together: `measure`, optional `prefix`, default
`userdata`, and optional `metrics` for paragraph painting. The two
callbacks get the same effective userdata. They must agree on widths
and line heights. `measure` returns 0 with a non-negative size, `max_w`
0 meaning unconstrained and `max_w` &gt; 0 the width to wrap at; any other
return fails the arrangement. A NULL `measure` disables intrinsic text
measurement and prefix/cache use. A NULL `prefix` selects the scratch
fallback for retained paragraphs and ellipsis. An explicit `metrics`
cache applies independently of callback identity and node userdata.

## `rmgui_layout_set_text_binding`

Copies the binding values, borrowing its userdata and metrics cache.
NULL binding clears all four values; NULL `k` is ignored. Invalidates
cached measurements and arrangements once without editing the published
snapshot. Userdata is borrowed until replaced; metrics additionally
outlive every snapshot that uses them. Reinstall the binding if its
provider's measurements change without changing the userdata pointer.

## `rmgui_layout_set_font`

Installs the built-in font's measurement and exact prefix callbacks,
with `font` as the default userdata and no paint cache. A node may
override the default with another `rmgui_font_t`. This replaces passing
rmgui_font_measure_layout and a font to rmgui_layout_set_text_measure.

## `rmgui_layout_set_font_metrics`

Installs the built-in metrics measurement and exact prefix callbacks.
Both callbacks and snapshot painting use `metrics`, or the node's
explicit mutable metrics override. This replaces passing
rmgui_font_metrics_measure_layout and a cache to
rmgui_layout_set_text_measure. The same invalidation and borrowing
rules as rmgui_layout_set_text_binding apply to both font setters.

## `rmgui_layout_set_text_measure`

Installs a measure-only binding with default userdata `ud`, clearing
any prior prefix and cache. This works for any conforming callback,
including a built-in one, without selecting companion operations.
Retained wrapping and ellipsis use the scratch fallback. Use the font
setters for the built-in prefix/cache behavior or install them
explicitly with rmgui_layout_set_text_binding.

## `rmgui_layout_set_text_prefix`

Replaces only the prefix provider, keeping the active measure callback,
userdata and paint cache. The prefix provider must match the measure
callback and effective userdata. NULL restores the scratch fallback.
Invalidates measurements and arrangements; NULL `k` is ignored.

## `rmgui_layout_reset`

Drops every node, grid and overlay declaration and the focus. Scale, text
binding and scroll states survive. Scroll states remain keyed by their
state key; a key not redeclared after reset may be evicted when the table is full.
The published snapshot stays readable until the next arrangement.
NULL is ignored.

---- declaration -----------------------------------------------------------

## `rmgui_layout_add_root`

Adds `node` as a new root (depth 0). On 0, *index (if non-NULL) is its
index, which is also its snapshot index. -1: invalid declaration (including
an enabled visual with invalid layer transform/shadow at kernel scale), id
in use, handle already bound, or caller storage exhausted; the
kernel and the current published snapshot are unchanged.

## `rmgui_layout_add_child`

Adds `node` as the last child of container `parent`. Refused (-1, kernel
unchanged) as rmgui_layout_add_root, and when `parent` is out of range, a
leaf kind, a SCROLL that already has its child, or insufficient caller
traversal storage for the new depth.

## `rmgui_layout_update`

Replaces node `index`'s declaration; its id, kind, grid, scroll, overlay
and fitted_anchor must be unchanged. An enabled visual is validated at
the kernel's current scale. A non-NULL text always counts as changed, so
calling this is how a host reports rewritten text behind the same
pointer. -1: out of range or invalid; node and snapshot are unchanged.

## `rmgui_layout_set_text`

Field mutations preserve identity, links and all other declaration
fields. Invalid index, NULL kernel, invalid sizes/insets/visual return -1
without mutation. Success marks this node dirty, and invalidates only
its ancestor measurements when an intrinsic field changes. Text is
borrowed (NULL means empty) and always invalidates, including replacement
behind the same pointer. Hidden accepts only 0 or 1; sizes are nonnegative;
inset ranges and max-bound bits match the node declaration. Visual must
be non-NULL and obey the declaration's transform/shadow constraints.

## `rmgui_layout_set_a11y`

Attach borrowed semantic metadata, or detach with NULL. Source records
may be rewritten behind the same pointer only immediately before calling
this setter. Both caller a11y banks are required for non-NULL metadata.
Returns -1 for invalid index/record/storage, without mutation. Success
invalidates only semantic publication, not measurement or pixel damage.
FOCUSED is published from layout focus; node focusability is also exposed.
Call arrange after focus changes before consuming the semantic snapshot.

## `rmgui_layout_node_get`

Copies node `index`'s current declaration into *out (corner_radius as
clamped). -1: out of range or NULL; *out unchanged.

## `rmgui_layout_links`

Tree links of node `index`; all -1 when `index` is out of range.

## `rmgui_layout_find`

0 with *index set to the node whose id is `id`; -1 when there is none.
Expected constant time (hashed id index).

## `rmgui_layout_grid_declare`

Declares a grid; *handle is its 1-based handle, valid until reset. -1:
table full, no columns, a negative gap or column value.

## `rmgui_layout_scroll_declare`

Declares keyed scroll axes, visibility, borrowed style and host DISABLED
state. The kernel supplies scale; existing keys retain offsets/capture.
Style must outlive state use and validate; other state bits are invalid.
Styled re-declaration invalidates bound arrangement even at the same style
address. *handle is 1-based until reset. Returns -1 unchanged on invalid
fields or a table full of keys declared since the last reset.

## `rmgui_layout_scroll_state`

The live scroll state of `handle`, or NULL. The host may drive it
(offsets, drag state) between arrangements; the next rmgui_layout_arrange
notices offset, axes or scrollbar changes, clamps the offsets and
re-arranges the viewport. Other fields are rewritten by arrangement.

## `rmgui_layout_overlay_declare`

Declares an overlay; *handle is 1-based and valid until reset. -1: table
full or an invalid mode/placement. The anchor is resolved when the node
carrying the handle is added.

---- arrangement and queries -----------------------------------------------

## `rmgui_layout_arrange`

Measures and arranges the tree under `root` into `box`, re-running only
nodes whose declaration, scroll state, box or clip changed, and publishes
a new snapshot generation. When nothing changed since the last
publication for the same root and box it returns 0 without publishing.
Damage is empty on an unchanged pass; otherwise it covers previous and
new visual bounds for every changed node. Regions may overlap. Structural
changes or changed visibility/paint ordering may damage the whole scene.
-1: bad arguments, caller work/text/line storage exhausted, text-callback
failure, ASSERT_FITS violation, or an invisible overlay anchor. Snapshot
and damage outputs are unchanged on refusal; scroll metrics may reflect
the refused pass, and the next call arranges every node again.

## `rmgui_layout_snapshot`

The latest published generation, or NULL before the first. The pointer
and every node pointer below stay valid until the next
rmgui_layout_arrange on `k`.

## `rmgui_layout_snapshot_node`

Published node `index`, or NULL when out of the published range.

## `rmgui_layout_contains`

1 when (x, y) is inside a visible node's arranged rounded rect and clip,
and its optional stretched shape hits (coverage &gt;= RMGUI_MASK_HIT_MIN);
0 otherwise, including NULL node. Independent of visual transform and
raised paint ordering.

## `rmgui_layout_hit_test`

The frontmost arranged node under (x, y) in the published generation:
inside the frontmost non-tooltip overlay when one is open, else under the
snapshot root; later declared siblings win, independent of visual bounds
and raised paint ordering. 0 with *index set; -1 when nothing is hit.
